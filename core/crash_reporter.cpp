#include "crash_reporter.h"

#include <windows.h>
#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "crash_zip.h"
#include "hooks.h"
#include "log.h"
#include "sdgo/sdgo_api.h"
#include "sdgo/recovered_errors.h"

namespace
{
    constexpr ULONG kMaxZipEntryLogBytes = 8u * 1024u * 1024u;
    constexpr int kDefaultMaxArchives = 20;

    // Minimal dbghelp declarations loaded dynamically from dbghelp.dll so
    // server and client hosts carry zero static dbghelp import requirements.
    using SymSetOptionsFn = DWORD(WINAPI*)(DWORD);
    using SymInitializeFn = BOOL(WINAPI*)(HANDLE, PCSTR, BOOL);
    using SymCleanupFn = BOOL(WINAPI*)(HANDLE);

#pragma pack(push, 4)
    struct Address64
    {
        DWORD64 Offset;
        WORD Segment;
        DWORD Mode;
    };

    struct KdHelp64
    {
        DWORD64 Thread;
        DWORD ThCallbackStack;
        DWORD ThCallbackBStore;
        DWORD NextCallback;
        DWORD FramePointer;
        DWORD64 KiCallUserMode;
        DWORD64 KeUserCallbackDispatcher;
        DWORD64 SystemRangeStart;
        DWORD64 KiUserExceptionDispatcher;
        DWORD64 StackBase;
        DWORD64 StackLimit;
        DWORD BuildVersion;
        DWORD RetpolineStubFunctionTableSize;
        DWORD64 RetpolineStubFunctionTable;
        DWORD RetpolineStubOffset;
        DWORD RetpolineStubSize;
        DWORD64 Reserved0[2];
    };

    struct StackFrame64
    {
        Address64 AddrPC;
        Address64 AddrReturn;
        Address64 AddrFrame;
        Address64 AddrStack;
        Address64 AddrBStore;
        PVOID FuncTableEntry;
        DWORD64 Params[4];
        BOOL Far;
        BOOL Virtual;
        DWORD64 Reserved[3];
        KdHelp64 KdHelp;
    };

    struct MinidumpExceptionInfo
    {
        DWORD ThreadId;
        EXCEPTION_POINTERS* ExceptionPointers;
        BOOL ClientPointers;
    };
#pragma pack(pop)

    using StackWalk64Fn = BOOL(WINAPI*)(
        DWORD, HANDLE, HANDLE, StackFrame64*, PVOID, PVOID, PVOID, PVOID, PVOID);
    using MiniDumpWriteDumpFn = BOOL(WINAPI*)(
        HANDLE, DWORD, HANDLE, DWORD, MinidumpExceptionInfo*, PVOID, PVOID);

    struct StackFrameInfo
    {
        DWORD64 address = 0;
        std::string moduleName;
        DWORD64 moduleOffset = 0;
    };

    struct CrashBundleSummary
    {
        std::wstring zipPath;
        std::string zipRelativeUtf8;
        std::string exceptionTitleUtf8;
        std::string registersTextUtf8;
        std::string summaryUtf8;
        std::vector<StackFrameInfo> frames;
    };

    SRWLOCK g_stateLock = SRWLOCK_INIT;
    sdgo::crash::CrashConfig g_config;
    std::vector<sdgo::crash::CrashModInfo> g_mods;
    bool g_installed = false;
    volatile LONG g_crashingThreadId = 0;
    using SetUnhandledExceptionFilterFn = LPTOP_LEVEL_EXCEPTION_FILTER(WINAPI*)(LPTOP_LEVEL_EXCEPTION_FILTER);
    SetUnhandledExceptionFilterFn g_origSetUnhandledExceptionFilter = nullptr;
    LPTOP_LEVEL_EXCEPTION_FILTER g_chainedFilter = nullptr;

    std::string WideToUtf8(const std::wstring& text)
    {
        if (text.empty())
            return {};
        const int needed = WideCharToMultiByte(
            CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        if (needed <= 0)
            return {};
        std::string out(static_cast<size_t>(needed), '\0');
        WideCharToMultiByte(
            CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), needed, nullptr, nullptr);
        return out;
    }

    std::wstring Utf8ToWide(const std::string& text)
    {
        if (text.empty())
            return {};
        const int needed = MultiByteToWideChar(
            CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        if (needed <= 0)
            return {};
        std::wstring out(static_cast<size_t>(needed), L'\0');
        MultiByteToWideChar(
            CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), needed);
        return out;
    }

    std::string EscapeJson(const std::string& text)
    {
        std::string out = "\"";
        char buf[16]{};
        for (unsigned char c : text) {
            if (c == '"' || c == '\\') {
                out.push_back('\\');
                out.push_back(static_cast<char>(c));
            } else if (c == '\n') {
                out += "\\n";
            } else if (c == '\r') {
                out += "\\r";
            } else if (c == '\t') {
                out += "\\t";
            } else if (c < 0x20u) {
                sprintf_s(buf, "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        out.push_back('"');
        return out;
    }

    void ReplaceAllCaseInsensitive(std::string& text, const std::string& needle, const std::string& replacement)
    {
        if (needle.empty() || text.size() < needle.size())
            return;
        auto toLower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
        std::string lowText = text;
        std::string lowNeedle = needle;
        std::transform(lowText.begin(), lowText.end(), lowText.begin(), toLower);
        std::transform(lowNeedle.begin(), lowNeedle.end(), lowNeedle.begin(), toLower);

        size_t pos = 0;
        while ((pos = lowText.find(lowNeedle, pos)) != std::string::npos) {
            text.replace(pos, needle.size(), replacement);
            lowText.replace(pos, needle.size(), replacement);
            pos += replacement.size();
        }
    }

    std::string DoubleBackslashes(const std::string& s)
    {
        std::string out;
        out.reserve(s.size() + 8);
        for (char c : s) {
            if (c == '\\')
                out += "\\\\";
            else
                out.push_back(c);
        }
        return out;
    }

    std::string ForwardSlashes(std::string s)
    {
        std::replace(s.begin(), s.end(), '\\', '/');
        return s;
    }

    void RedactUsersPaths(std::string& text)
    {
        auto toLower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
        for (const char* marker : {":\\users\\", ":\\\\users\\\\", ":/users/"}) {
            std::string low = text;
            std::transform(low.begin(), low.end(), low.begin(), toLower);
            const size_t markerLen = strlen(marker);
            size_t pos = 0;
            while ((pos = low.find(marker, pos)) != std::string::npos) {
                const size_t prefixStart = (pos > 0 && std::isalpha(static_cast<unsigned char>(low[pos - 1]))) ? pos - 1 : pos;
                size_t userStart = pos + markerLen;
                size_t userEnd = userStart;
                while (userEnd < text.size() &&
                       text[userEnd] != '\\' && text[userEnd] != '/' &&
                       text[userEnd] != '"' && text[userEnd] != '\r' && text[userEnd] != '\n') {
                    ++userEnd;
                }
                if (userEnd > userStart) {
                    const std::string rep = "<USERPROFILE>";
                    text.replace(prefixStart, userEnd - prefixStart, rep);
                    low = text;
                    std::transform(low.begin(), low.end(), low.begin(), toLower);
                    pos = prefixStart + rep.size();
                } else {
                    pos = userEnd;
                }
            }
        }
    }

    void RedactSecretKeys(std::string& text)
    {
        auto toLower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
        for (const char* key : {"password=", "passwd=", "pwd=", "token=", "secret="}) {
            std::string low = text;
            std::transform(low.begin(), low.end(), low.begin(), toLower);
            const size_t keyLen = strlen(key);
            size_t pos = 0;
            while ((pos = low.find(key, pos)) != std::string::npos) {
                if (pos > 0 && std::isalnum(static_cast<unsigned char>(low[pos - 1]))) {
                    pos += keyLen;
                    continue;
                }
                size_t valStart = pos + keyLen;
                size_t valEnd = valStart;
                while (valEnd < text.size() &&
                       text[valEnd] != '\r' && text[valEnd] != '\n' &&
                       text[valEnd] != ';' && text[valEnd] != '&' &&
                       text[valEnd] != ' ' && text[valEnd] != '\t') {
                    ++valEnd;
                }
                if (valEnd > valStart) {
                    const std::string rep = "[REDACTED]";
                    text.replace(valStart, valEnd - valStart, rep);
                    low = text;
                    std::transform(low.begin(), low.end(), low.begin(), toLower);
                    pos = valStart + rep.size();
                } else {
                    pos = valStart;
                }
            }
        }
    }

    void RedactExternalIpv4(std::string& text)
    {
        size_t i = 0;
        while (i < text.size()) {
            if (!std::isdigit(static_cast<unsigned char>(text[i]))) {
                ++i;
                continue;
            }
            if (i > 0 && (std::isalnum(static_cast<unsigned char>(text[i - 1])) || text[i - 1] == '.')) {
                while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])))
                    ++i;
                continue;
            }
            size_t cursor = i;
            unsigned octets[4]{};
            bool valid = true;
            for (int part = 0; part < 4; ++part) {
                unsigned val = 0;
                int digits = 0;
                while (cursor < text.size() && std::isdigit(static_cast<unsigned char>(text[cursor]))) {
                    val = val * 10u + static_cast<unsigned>(text[cursor] - '0');
                    ++cursor;
                    ++digits;
                    if (digits > 3) {
                        valid = false;
                        break;
                    }
                }
                if (!valid || digits == 0 || val > 255u) {
                    valid = false;
                    break;
                }
                octets[part] = val;
                if (part < 3) {
                    if (cursor >= text.size() || text[cursor] != '.') {
                        valid = false;
                        break;
                    }
                    ++cursor;
                }
            }
            if (valid && cursor < text.size() &&
                (std::isalnum(static_cast<unsigned char>(text[cursor])) || text[cursor] == '.')) {
                valid = false;
            }
            if (valid) {
                const bool keepLoopbackOrZero = (octets[0] == 127u) ||
                    (octets[0] == 0u && octets[1] == 0u && octets[2] == 0u && octets[3] == 0u);
                if (!keepLoopbackOrZero) {
                    const std::string rep = "<IPv4>";
                    text.replace(i, cursor - i, rep);
                    i += rep.size();
                    continue;
                }
                i = cursor;
            } else {
                while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])))
                    ++i;
            }
        }
    }

    const char* ExceptionName(DWORD code) noexcept
    {
        switch (code) {
        case EXCEPTION_ACCESS_VIOLATION: return "ACCESS_VIOLATION";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "ARRAY_BOUNDS_EXCEEDED";
        case EXCEPTION_BREAKPOINT: return "BREAKPOINT";
        case EXCEPTION_DATATYPE_MISALIGNMENT: return "DATATYPE_MISALIGNMENT";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "FLT_DIVIDE_BY_ZERO";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "ILLEGAL_INSTRUCTION";
        case EXCEPTION_IN_PAGE_ERROR: return "IN_PAGE_ERROR";
        case EXCEPTION_INT_DIVIDE_BY_ZERO: return "INT_DIVIDE_BY_ZERO";
        case EXCEPTION_INT_OVERFLOW: return "INT_OVERFLOW";
        case EXCEPTION_PRIV_INSTRUCTION: return "PRIV_INSTRUCTION";
        case EXCEPTION_STACK_OVERFLOW: return "STACK_OVERFLOW";
        case 0xE06D7363u: return "MSVC_CPP_EXCEPTION";
        default: return "UNHANDLED_EXCEPTION";
        }
    }

    std::string Sha256File(const std::wstring& path)
    {
        HANDLE file = CreateFileW(
            path.c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return {};

        BCRYPT_ALG_HANDLE alg = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;
        DWORD objLen = 0, cb = 0;
        std::vector<BYTE> obj;
        bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
                  BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0) >= 0;
        if (ok) {
            obj.resize(objLen);
            ok = BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0) >= 0;
        }
        BYTE buffer[16384]{};
        DWORD readBytes = 0;
        while (ok) {
            if (!ReadFile(file, buffer, sizeof(buffer), &readBytes, nullptr)) {
                ok = false;
                break;
            }
            if (readBytes == 0)
                break;
            ok = BCryptHashData(hash, buffer, readBytes, 0) >= 0;
        }
        BYTE digest[32]{};
        if (ok)
            ok = BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0;
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
        CloseHandle(file);
        if (!ok)
            return {};

        std::string hex;
        hex.reserve(64);
        char pair[3]{};
        for (BYTE b : digest) {
            sprintf_s(pair, "%02x", b);
            hex += pair;
        }
        return hex;
    }

    std::string ModuleNameFromAddress(DWORD64 address, DWORD64& outOffset)
    {
        outOffset = 0;
        if (!address)
            return "<unknown>";
        HMODULE mod = nullptr;
        const auto ptr = reinterpret_cast<LPCWSTR>(static_cast<uintptr_t>(address));
        if (!GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                ptr, &mod) || !mod) {
            return "<unknown>";
        }
        wchar_t path[MAX_PATH * 2]{};
        const DWORD len = GetModuleFileNameW(mod, path, _countof(path));
        if (!len)
            return "<unknown>";
        const auto base = reinterpret_cast<uintptr_t>(mod);
        if (address >= base)
            outOffset = address - base;
        const std::wstring wfull(path, len);
        const size_t slash = wfull.find_last_of(L"\\/");
        return WideToUtf8(slash == std::wstring::npos ? wfull : wfull.substr(slash + 1));
    }

    std::vector<StackFrameInfo> CaptureStack(EXCEPTION_POINTERS* pointers, HMODULE dbghelp)
    {
        std::vector<StackFrameInfo> frames;
        if (!pointers)
            return frames;

        if (dbghelp && pointers->ContextRecord) {
            auto symSetOptions = reinterpret_cast<SymSetOptionsFn>(GetProcAddress(dbghelp, "SymSetOptions"));
            auto symInitialize = reinterpret_cast<SymInitializeFn>(GetProcAddress(dbghelp, "SymInitialize"));
            auto symCleanup = reinterpret_cast<SymCleanupFn>(GetProcAddress(dbghelp, "SymCleanup"));
            auto stackWalk64 = reinterpret_cast<StackWalk64Fn>(GetProcAddress(dbghelp, "StackWalk64"));
            auto fta64 = GetProcAddress(dbghelp, "SymFunctionTableAccess64");
            auto mb64 = GetProcAddress(dbghelp, "SymGetModuleBase64");

            if (stackWalk64) {
                bool symInit = false;
                if (symSetOptions && symInitialize) {
                    symSetOptions(0x00000010u /*SYMOPT_LOAD_LINES*/ | 0x00000002u /*SYMOPT_UNDNAME*/);
                    symInit = symInitialize(GetCurrentProcess(), nullptr, TRUE) != FALSE;
                }

                CONTEXT ctx = *pointers->ContextRecord;
                StackFrame64 frame{};
#if defined(_M_IX86)
                constexpr DWORD machine = IMAGE_FILE_MACHINE_I386;
                frame.AddrPC.Offset = ctx.Eip;
                frame.AddrPC.Mode = 3; // AddrModeFlat
                frame.AddrFrame.Offset = ctx.Ebp;
                frame.AddrFrame.Mode = 3;
                frame.AddrStack.Offset = ctx.Esp;
                frame.AddrStack.Mode = 3;
#else
                constexpr DWORD machine = IMAGE_FILE_MACHINE_AMD64;
                frame.AddrPC.Offset = ctx.Rip;
                frame.AddrPC.Mode = 3;
                frame.AddrFrame.Offset = ctx.Rbp;
                frame.AddrFrame.Mode = 3;
                frame.AddrStack.Offset = ctx.Rsp;
                frame.AddrStack.Mode = 3;
#endif
                for (int i = 0; i < 48; ++i) {
                    if (!stackWalk64(
                            machine, GetCurrentProcess(), GetCurrentThread(),
                            &frame, &ctx, nullptr,
                            reinterpret_cast<PVOID>(fta64),
                            reinterpret_cast<PVOID>(mb64),
                            nullptr)) {
                        break;
                    }
                    if (frame.AddrPC.Offset == 0)
                        break;
                    StackFrameInfo info{};
                    info.address = frame.AddrPC.Offset;
                    info.moduleName = ModuleNameFromAddress(info.address, info.moduleOffset);
                    frames.push_back(std::move(info));
                }

                if (symInit && symCleanup)
                    symCleanup(GetCurrentProcess());
            }
        }

        if (frames.empty() && pointers->ExceptionRecord && pointers->ExceptionRecord->ExceptionAddress) {
            StackFrameInfo fault{};
            fault.address = reinterpret_cast<uintptr_t>(pointers->ExceptionRecord->ExceptionAddress);
            fault.moduleName = ModuleNameFromAddress(fault.address, fault.moduleOffset);
            frames.push_back(std::move(fault));

            PVOID rawTrace[32]{};
            const USHORT captured = RtlCaptureStackBackTrace(0, 32, rawTrace, nullptr);
            for (USHORT i = 0; i < captured; ++i) {
                StackFrameInfo info{};
                info.address = reinterpret_cast<uintptr_t>(rawTrace[i]);
                info.moduleName = ModuleNameFromAddress(info.address, info.moduleOffset);
                frames.push_back(std::move(info));
            }
        }
        return frames;
    }

    HMODULE LoadBestDbghelp()
    {
        if (HMODULE existing = GetModuleHandleW(L"dbghelp.dll"))
            return existing;
        wchar_t sysDir[MAX_PATH]{};
        const UINT len = GetSystemDirectoryW(sysDir, _countof(sysDir));
        if (len > 0 && len + 16 < _countof(sysDir)) {
            const std::wstring sysPath = std::wstring(sysDir, len) + L"\\dbghelp.dll";
            if (HMODULE sys = LoadLibraryW(sysPath.c_str()))
                return sys;
        }
        return LoadLibraryW(L"dbghelp.dll");
    }

    bool WriteMinidumpFile(const std::wstring& dumpPath, EXCEPTION_POINTERS* pointers, HMODULE dbghelp)
    {
        if (!dbghelp)
            return false;
        auto miniDumpWrite = reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(dbghelp, "MiniDumpWriteDump"));
        if (!miniDumpWrite)
            return false;

        HANDLE file = CreateFileW(
            dumpPath.c_str(), GENERIC_WRITE, 0, nullptr,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        MinidumpExceptionInfo mei{};
        mei.ThreadId = GetCurrentThreadId();
        mei.ExceptionPointers = pointers;
        mei.ClientPointers = FALSE;

        // 0x00000001 = MiniDumpWithDataSegs, 0x00000040 = MiniDumpWithIndirectlyReferencedMemory,
        // 0x00000010 = MiniDumpWithThreadInfo
        BOOL ok = miniDumpWrite(
            GetCurrentProcess(), GetCurrentProcessId(), file,
            0x00000001u | 0x00000040u, pointers ? &mei : nullptr, nullptr, nullptr);
        if (!ok) {
            SetFilePointer(file, 0, nullptr, FILE_BEGIN);
            SetEndOfFile(file);
            ok = miniDumpWrite(
                GetCurrentProcess(), GetCurrentProcessId(), file,
                0x00000010u, pointers ? &mei : nullptr, nullptr, nullptr);
        }
        FlushFileBuffers(file);
        CloseHandle(file);
        if (!ok) {
            DeleteFileW(dumpPath.c_str());
            return false;
        }
        return true;
    }

    void PruneOldArchives(const std::wstring& crashDir, int maxKeep)
    {
        if (maxKeep < 1)
            return;
        WIN32_FIND_DATAW fd{};
        HANDLE find = FindFirstFileW((crashDir + L"\\crash-*.zip").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE)
            return;
        std::vector<std::wstring> names;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                names.emplace_back(fd.cFileName);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
        if (static_cast<int>(names.size()) <= maxKeep)
            return;
        std::sort(names.begin(), names.end());
        const size_t deleteCount = names.size() - static_cast<size_t>(maxKeep);
        for (size_t i = 0; i < deleteCount; ++i)
            DeleteFileW((crashDir + L"\\" + names[i]).c_str());
    }

    std::wstring GameDirectoryFromConfig(const sdgo::crash::CrashConfig& cfg)
    {
        const size_t pos = cfg.root.find_last_of(L"\\/");
        return pos == std::wstring::npos ? cfg.root : cfg.root.substr(0, pos);
    }

    CrashBundleSummary BuildCrashArchive(EXCEPTION_POINTERS* pointers)
    {
        CrashBundleSummary result;

        sdgo::crash::CrashConfig cfg;
        std::vector<sdgo::crash::CrashModInfo> mods;
        AcquireSRWLockShared(&g_stateLock);
        cfg = g_config;
        mods = g_mods;
        ReleaseSRWLockShared(&g_stateLock);

        const std::wstring gameDir = GameDirectoryFromConfig(cfg);
        const DWORD pid = GetCurrentProcessId();
        const DWORD tid = GetCurrentThreadId();
        const EXCEPTION_RECORD* rec = pointers ? pointers->ExceptionRecord : nullptr;
        const DWORD excCode = rec ? rec->ExceptionCode : 0u;
        const DWORD64 excAddr = rec ? reinterpret_cast<uintptr_t>(rec->ExceptionAddress) : 0u;
        DWORD64 faultOffset = 0;
        const std::string faultModule = ModuleNameFromAddress(excAddr, faultOffset);

        SYSTEMTIME localTime{}, utcTime{};
        GetLocalTime(&localTime);
        GetSystemTime(&utcTime);
        char stamp[64]{}, isoLocal[64]{}, isoUtc[64]{};
        sprintf_s(stamp, "%04u%02u%02u-%02u%02u%02u",
                  localTime.wYear, localTime.wMonth, localTime.wDay,
                  localTime.wHour, localTime.wMinute, localTime.wSecond);
        sprintf_s(isoLocal, "%04u-%02u-%02uT%02u:%02u:%02u",
                  localTime.wYear, localTime.wMonth, localTime.wDay,
                  localTime.wHour, localTime.wMinute, localTime.wSecond);
        sprintf_s(isoUtc, "%04u-%02u-%02uT%02u:%02u:%02uZ",
                  utcTime.wYear, utcTime.wMonth, utcTime.wDay,
                  utcTime.wHour, utcTime.wMinute, utcTime.wSecond);

        char titleBuf[256]{};
        sprintf_s(titleBuf, "0x%08lX (%s) @ %s+0x%llX",
                  excCode, ExceptionName(excCode), faultModule.c_str(),
                  static_cast<unsigned long long>(faultOffset));
        result.exceptionTitleUtf8 = titleBuf;

        char regBuf[512]{};
#if defined(_M_IX86)
        if (pointers && pointers->ContextRecord) {
            const CONTEXT& c = *pointers->ContextRecord;
            sprintf_s(regBuf,
                      "EAX=%08lX  EBX=%08lX  ECX=%08lX  EDX=%08lX\r\n"
                      "ESI=%08lX  EDI=%08lX  EBP=%08lX  ESP=%08lX\r\n"
                      "EIP=%08lX  EFL=%08lX  PID=%lu  TID=%lu",
                      c.Eax, c.Ebx, c.Ecx, c.Edx,
                      c.Esi, c.Edi, c.Ebp, c.Esp,
                      c.Eip, c.EFlags, pid, tid);
        } else {
            sprintf_s(regBuf, "Registers unavailable  PID=%lu  TID=%lu", pid, tid);
        }
#else
        sprintf_s(regBuf, "PID=%lu  TID=%lu", pid, tid);
#endif
        result.registersTextUtf8 = regBuf;

        HMODULE dbghelp = LoadBestDbghelp();
        result.frames = CaptureStack(pointers, dbghelp);

        // Log concise sanitized crash event BEFORE flushing logs into archive.
        sdgo::log::Writef("crash", SDGO_LOG_ERROR, "unhandled exception %s (pid=%lu tid=%lu)",
                          titleBuf, pid, tid);
        sdgo::log::Flush();

        const std::wstring logsDir = cfg.root + L"\\logs";
        const std::wstring crashDir = logsDir + L"\\crashes";
        CreateDirectoryW(cfg.root.c_str(), nullptr);
        CreateDirectoryW(logsDir.c_str(), nullptr);
        CreateDirectoryW(crashDir.c_str(), nullptr);

        std::string safeHost = cfg.hostKey.empty() ? "unknown" : cfg.hostKey;
        for (char& ch : safeHost) {
            if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '-' && ch != '_')
                ch = '_';
        }
        char archiveNameBuf[160]{};
        sprintf_s(archiveNameBuf, "crash-%s-%s-pid%lu.zip", stamp, safeHost.c_str(), pid);
        const std::wstring archiveFileName = Utf8ToWide(archiveNameBuf);
        result.zipPath = crashDir + L"\\" + archiveFileName;
        result.zipRelativeUtf8 = std::string("sdgo\\logs\\crashes\\") + archiveNameBuf;

        // Build summary text & JSON
        std::string summary;
        summary.reserve(4096);
        summary += "=== SDGO Mod Framework Crash Report ===\r\n";
        summary += "Local Time : " + std::string(isoLocal) + "\r\n";
        summary += "UTC Time   : " + std::string(isoUtc) + "\r\n";
        summary += "Framework  : " + cfg.frameworkVersion + "\r\n";
        summary += "Host Key   : " + cfg.hostKey + "\r\n";
        summary += "Exception  : " + result.exceptionTitleUtf8 + "\r\n";
        if (rec && excCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2) {
            const ULONG_PTR op = rec->ExceptionInformation[0];
            const ULONG_PTR target = rec->ExceptionInformation[1];
            const char* opName = (op == 0) ? "read" : (op == 1) ? "write" : (op == 8) ? "execute" : "access";
            char avBuf[128]{};
            sprintf_s(avBuf, "AV Detail  : %s at 0x%08llX\r\n", opName, static_cast<unsigned long long>(target));
            summary += avBuf;
        }
        summary += "Archive    : " + result.zipRelativeUtf8 + "\r\n";
        summary += "\r\n[Registers]\r\n" + result.registersTextUtf8 + "\r\n";
        summary += "\r\n[Call Stack]\r\n";
        for (size_t i = 0; i < result.frames.size(); ++i) {
            char line[256]{};
            sprintf_s(line, "#%02u  %s+0x%llX  (0x%08llX)\r\n",
                      static_cast<unsigned>(i),
                      result.frames[i].moduleName.c_str(),
                      static_cast<unsigned long long>(result.frames[i].moduleOffset),
                      static_cast<unsigned long long>(result.frames[i].address));
            summary += line;
        }

        summary += "\r\n[Loaded Mods Inventory]\r\n";
        std::string modsJson = "[";
        bool firstMod = true;
        for (const auto& m : mods) {
            const std::string dllSha = Sha256File(m.dllPath);
            const HMODULE loaded = m.moduleHandle ? m.moduleHandle : GetModuleHandleW(m.dllPath.c_str());
            char modLine[384]{};
            sprintf_s(modLine, "- [%s] %s v%s | enabled=%d active=%d base=0x%08lX | sha256=%s\r\n",
                      m.tier.c_str(), m.id.c_str(), m.version.c_str(),
                      m.enabled ? 1 : 0, m.active ? 1 : 0,
                      static_cast<unsigned long>(reinterpret_cast<uintptr_t>(loaded)),
                      dllSha.empty() ? "-" : dllSha.substr(0, 16).c_str());
            summary += modLine;

            if (!firstMod)
                modsJson += ',';
            firstMod = false;
            char baseBuf[32]{};
            sprintf_s(baseBuf, "0x%08lX", static_cast<unsigned long>(reinterpret_cast<uintptr_t>(loaded)));
            modsJson += "{\"tier\":" + EscapeJson(m.tier)
                + ",\"id\":" + EscapeJson(m.id)
                + ",\"name\":" + EscapeJson(m.name)
                + ",\"version\":" + EscapeJson(m.version)
                + ",\"enabled\":" + (m.enabled ? "true" : "false")
                + ",\"active\":" + (m.active ? "true" : "false")
                + ",\"module_base\":" + EscapeJson(baseBuf)
                + ",\"configuration_sha256\":" + EscapeJson(m.configRevision)
                + ",\"dll_sha256\":" + EscapeJson(dllSha) + "}";
        }
        modsJson += "]";
        summary += "\r\nNotice: Saved locally only (no data was uploaded to any server).\r\n";

        result.summaryUtf8 = sdgo::crash::SanitizeText(summary, gameDir);

        std::string framesJson = "[";
        for (size_t i = 0; i < result.frames.size(); ++i) {
            if (i > 0)
                framesJson += ',';
            char offBuf[32]{}, addrBuf[32]{};
            sprintf_s(offBuf, "0x%llX", static_cast<unsigned long long>(result.frames[i].moduleOffset));
            sprintf_s(addrBuf, "0x%08llX", static_cast<unsigned long long>(result.frames[i].address));
            framesJson += "{\"index\":" + std::to_string(i)
                + ",\"module\":" + EscapeJson(result.frames[i].moduleName)
                + ",\"offset\":" + EscapeJson(offBuf)
                + ",\"address\":" + EscapeJson(addrBuf) + "}";
        }
        framesJson += "]";

        char excHex[16]{}, excAddrHex[24]{};
        sprintf_s(excHex, "0x%08lX", excCode);
        sprintf_s(excAddrHex, "0x%08llX", static_cast<unsigned long long>(excAddr));

        std::string reportJson = "{";
        reportJson += "\"schema_version\":1";
        reportJson += ",\"framework_version\":" + EscapeJson(cfg.frameworkVersion);
        reportJson += ",\"local_time\":" + EscapeJson(isoLocal);
        reportJson += ",\"utc_time\":" + EscapeJson(isoUtc);
        reportJson += ",\"host_key\":" + EscapeJson(cfg.hostKey);
        reportJson += ",\"executable\":" + EscapeJson(sdgo::crash::SanitizeText(WideToUtf8(cfg.executablePath), gameDir));
        reportJson += ",\"pid\":" + std::to_string(pid);
        reportJson += ",\"tid\":" + std::to_string(tid);
        reportJson += ",\"exception\":{\"code\":" + EscapeJson(excHex)
            + ",\"name\":" + EscapeJson(ExceptionName(excCode))
            + ",\"address\":" + EscapeJson(excAddrHex)
            + ",\"module\":" + EscapeJson(faultModule) + "}";
        reportJson += ",\"registers\":" + EscapeJson(result.registersTextUtf8);
        reportJson += ",\"stack\":" + framesJson;
        reportJson += ",\"mods\":" + modsJson;
        reportJson += ",\"network_upload\":false}\n";

        sdgo::crash_zip::ZipWriter zip;
        zip.AddText("crash-summary.txt", result.summaryUtf8);
        zip.AddText("crash-report.json", sdgo::crash::SanitizeText(reportJson, gameDir));
        const auto recovered = sdgo::diagnostics::RecoveredPath(cfg.root);
        if (!recovered.empty() && GetFileAttributesW(recovered.c_str()) != INVALID_FILE_ATTRIBUTES)
            zip.AddFile("recovered-errors.jsonl", recovered, kMaxZipEntryLogBytes);

        const std::wstring sdgoIni = cfg.root + L"\\sdgo.ini";
        const bool includeMinidump = GetPrivateProfileIntW(L"crash", L"include_minidump", 1, sdgoIni.c_str()) != 0;
        if (includeMinidump) {
            const std::wstring tempDump = crashDir + L"\\.crash-" + std::to_wstring(pid) + L".dmp.tmp";
            if (WriteMinidumpFile(tempDump, pointers, dbghelp)) {
                zip.AddFile("crash.dmp", tempDump, 64u * 1024u * 1024u);
                DeleteFileW(tempDump.c_str());
            }
        }

        const std::wstring runtimeReceipt = cfg.root + L"\\local-state\\runtime\\" + std::to_wstring(pid) + L".json";
        if (GetFileAttributesW(runtimeReceipt.c_str()) != INVALID_FILE_ATTRIBUTES) {
            zip.AddFile("runtime-status.json", runtimeReceipt, 1024u * 1024u);
        }

        for (const std::wstring& logPath : sdgo::log::GetSessionLogPaths()) {
            const size_t slash = logPath.find_last_of(L"\\/");
            const std::string base = WideToUtf8(slash == std::wstring::npos ? logPath : logPath.substr(slash + 1));
            HANDLE f = CreateFileW(logPath.c_str(), GENERIC_READ,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (f != INVALID_HANDLE_VALUE) {
                std::vector<char> buf(kMaxZipEntryLogBytes);
                LARGE_INTEGER sz{};
                if (GetFileSizeEx(f, &sz) && sz.QuadPart > 0) {
                    if (static_cast<uint64_t>(sz.QuadPart) > kMaxZipEntryLogBytes) {
                        LARGE_INTEGER off{};
                        off.QuadPart = static_cast<LONGLONG>(static_cast<uint64_t>(sz.QuadPart) - kMaxZipEntryLogBytes);
                        SetFilePointerEx(f, off, nullptr, FILE_BEGIN);
                    }
                    DWORD got = 0, total = 0;
                    while (total < kMaxZipEntryLogBytes &&
                           ReadFile(f, buf.data() + total, static_cast<DWORD>(kMaxZipEntryLogBytes - total), &got, nullptr) &&
                           got > 0) {
                        total += got;
                    }
                    std::string logText(buf.data(), total);
                    zip.AddText("logs/" + base, sdgo::crash::SanitizeText(logText, gameDir));
                }
                CloseHandle(f);
            }
        }

        zip.WriteArchive(result.zipPath);
        const int maxArchives = static_cast<int>(GetPrivateProfileIntW(L"crash", L"max_archives", kDefaultMaxArchives, sdgoIni.c_str()));
        PruneOldArchives(crashDir, maxArchives);
        return result;
    }

    // ---- S4.3-style Win32 Dialog (in-memory DLGTEMPLATE, zero .rc dependency) ----

    constexpr WORD kIdcHeader = 1001;
    constexpr WORD kIdcRegs = 1002;
    constexpr WORD kIdcStack = 1003;
    constexpr WORD kIdcSummary = 1004;
    constexpr WORD kIdcOpenDir = 1005;
    constexpr WORD kIdcCopy = 1006;
    constexpr WORD kIdcClose = IDOK;

    void PushU16(std::vector<uint8_t>& buf, WORD v)
    {
        buf.push_back(static_cast<BYTE>(v & 0xFF));
        buf.push_back(static_cast<BYTE>((v >> 8) & 0xFF));
    }

    void PushU32(std::vector<uint8_t>& buf, DWORD v)
    {
        PushU16(buf, static_cast<WORD>(v & 0xFFFF));
        PushU16(buf, static_cast<WORD>((v >> 16) & 0xFFFF));
    }

    void Align4(std::vector<uint8_t>& buf)
    {
        while (buf.size() % 4u != 0u)
            buf.push_back(0);
    }

    void PushWStr(std::vector<uint8_t>& buf, const wchar_t* s)
    {
        if (!s) {
            PushU16(buf, 0);
            return;
        }
        while (*s) {
            PushU16(buf, static_cast<WORD>(*s));
            ++s;
        }
        PushU16(buf, 0);
    }

    void AddControl(
        std::vector<uint8_t>& buf, DWORD style, DWORD exStyle,
        short x, short y, short cx, short cy, WORD id,
        const wchar_t* cls, const wchar_t* text)
    {
        Align4(buf);
        PushU32(buf, style | WS_CHILD | WS_VISIBLE);
        PushU32(buf, exStyle);
        PushU16(buf, static_cast<WORD>(x));
        PushU16(buf, static_cast<WORD>(y));
        PushU16(buf, static_cast<WORD>(cx));
        PushU16(buf, static_cast<WORD>(cy));
        PushU16(buf, id);
        PushWStr(buf, cls);
        PushWStr(buf, text);
        PushU16(buf, 0); // extra data
    }

    struct DialogPayload
    {
        const CrashBundleSummary* summary = nullptr;
        UINT autoCloseMs = 0;
        HFONT monoFont = nullptr;
    };

    void CopySummaryToClipboard(HWND hwnd, const std::string& utf8Text)
    {
        const std::wstring wtext = Utf8ToWide(utf8Text);
        if (wtext.empty() || !OpenClipboard(hwnd))
            return;
        EmptyClipboard();
        const size_t bytes = (wtext.size() + 1) * sizeof(wchar_t);
        HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (mem) {
            if (void* ptr = GlobalLock(mem)) {
                std::memcpy(ptr, wtext.data(), bytes);
                GlobalUnlock(mem);
                if (!SetClipboardData(CF_UNICODETEXT, mem))
                    GlobalFree(mem);
            } else {
                GlobalFree(mem);
            }
        }
        CloseClipboard();
    }

    INT_PTR CALLBACK CrashDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        auto* payload = reinterpret_cast<DialogPayload*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (msg) {
        case WM_INITDIALOG: {
            payload = reinterpret_cast<DialogPayload*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(payload));
            if (!payload || !payload->summary)
                return TRUE;

            const CrashBundleSummary& s = *payload->summary;
            payload->monoFont = CreateFontW(
                -12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
            if (payload->monoFont) {
                SendDlgItemMessageW(hwnd, kIdcRegs, WM_SETFONT, reinterpret_cast<WPARAM>(payload->monoFont), FALSE);
                SendDlgItemMessageW(hwnd, kIdcStack, WM_SETFONT, reinterpret_cast<WPARAM>(payload->monoFont), FALSE);
                SendDlgItemMessageW(hwnd, kIdcSummary, WM_SETFONT, reinterpret_cast<WPARAM>(payload->monoFont), FALSE);
            }

            const std::string header =
                "程序遇到未处理异常，已在本地生成离线崩溃诊断包（未上传任何网络数据）。\r\n"
                "异常: " + s.exceptionTitleUtf8 + "\r\n"
                "诊断包: " + s.zipRelativeUtf8;
            SetDlgItemTextW(hwnd, kIdcHeader, Utf8ToWide(header).c_str());
            SetDlgItemTextW(hwnd, kIdcRegs, Utf8ToWide(s.registersTextUtf8).c_str());
            SetDlgItemTextW(hwnd, kIdcSummary, Utf8ToWide(s.summaryUtf8).c_str());

            if (HWND list = GetDlgItem(hwnd, kIdcStack)) {
                SendMessageW(list, LVM_SETEXTENDEDLISTVIEWSTYLE,
                             LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES,
                             LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
                struct ColDef { const wchar_t* title; int width; } cols[] = {
                    {L"#", 36},
                    {L"模块 (Module)", 180},
                    {L"偏移 (RVA)", 125},
                    {L"指令地址 (Address)", 125},
                };
                for (int i = 0; i < 4; ++i) {
                    LVCOLUMNW col{};
                    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
                    col.cx = cols[i].width;
                    col.pszText = const_cast<LPWSTR>(cols[i].title);
                    col.iSubItem = i;
                    SendMessageW(list, LVM_INSERTCOLUMNW, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&col));
                }
                for (size_t i = 0; i < s.frames.size(); ++i) {
                    const StackFrameInfo& f = s.frames[i];
                    wchar_t idxBuf[16]{}, rvaBuf[32]{}, addrBuf[32]{};
                    swprintf_s(idxBuf, L"%u", static_cast<unsigned>(i));
                    swprintf_s(rvaBuf, L"+0x%llX", static_cast<unsigned long long>(f.moduleOffset));
                    swprintf_s(addrBuf, L"0x%08llX", static_cast<unsigned long long>(f.address));
                    const std::wstring modW = Utf8ToWide(f.moduleName);

                    LVITEMW item{};
                    item.mask = LVIF_TEXT;
                    item.iItem = static_cast<int>(i);
                    item.pszText = idxBuf;
                    const int row = static_cast<int>(SendMessageW(list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&item)));
                    if (row >= 0) {
                        LVITEMW sub{};
                        sub.iSubItem = 1;
                        sub.pszText = const_cast<LPWSTR>(modW.c_str());
                        SendMessageW(list, LVM_SETITEMTEXTW, static_cast<WPARAM>(row), reinterpret_cast<LPARAM>(&sub));
                        sub.iSubItem = 2;
                        sub.pszText = rvaBuf;
                        SendMessageW(list, LVM_SETITEMTEXTW, static_cast<WPARAM>(row), reinterpret_cast<LPARAM>(&sub));
                        sub.iSubItem = 3;
                        sub.pszText = addrBuf;
                        SendMessageW(list, LVM_SETITEMTEXTW, static_cast<WPARAM>(row), reinterpret_cast<LPARAM>(&sub));
                    }
                }
            }

            if (payload->autoCloseMs > 0)
                SetTimer(hwnd, 1, payload->autoCloseMs, nullptr);
            SetForegroundWindow(hwnd);
            return TRUE;
        }
        case WM_TIMER:
            if (wParam == 1) {
                KillTimer(hwnd, 1);
                EndDialog(hwnd, IDOK);
                return TRUE;
            }
            break;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
            case kIdcOpenDir:
                if (payload && payload->summary && !payload->summary->zipPath.empty()) {
                    const std::wstring args = L"/select,\"" + payload->summary->zipPath + L"\"";
                    ShellExecuteW(hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
                }
                return TRUE;
            case kIdcCopy:
                if (payload && payload->summary) {
                    CopySummaryToClipboard(hwnd, payload->summary->summaryUtf8);
                    SetDlgItemTextW(hwnd, kIdcCopy, L"已复制摘要");
                }
                return TRUE;
            case IDOK:
            case IDCANCEL:
                EndDialog(hwnd, LOWORD(wParam));
                return TRUE;
            }
            break;
        case WM_DESTROY:
            if (payload && payload->monoFont) {
                DeleteObject(payload->monoFont);
                payload->monoFont = nullptr;
            }
            break;
        }
        return FALSE;
    }

    BOOL CALLBACK MinimizeOwnGameWindow(HWND hwnd, LPARAM)
    {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == GetCurrentProcessId() && IsWindowVisible(hwnd))
            ShowWindow(hwnd, SW_SHOWMINNOACTIVE);
        return TRUE;
    }

    void ShowCrashDialog(const CrashBundleSummary& summary)
    {
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&icc);

        EnumWindows(&MinimizeOwnGameWindow, 0);

        std::vector<uint8_t> tmpl;
        tmpl.reserve(2048);
        PushU32(tmpl, DS_MODALFRAME | DS_CENTER | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE);
        PushU32(tmpl, 0);         // exStyle
        PushU16(tmpl, 7);         // control count
        PushU16(tmpl, 0);         // x
        PushU16(tmpl, 0);         // y
        PushU16(tmpl, 360);       // cx
        PushU16(tmpl, 272);       // cy
        PushU16(tmpl, 0);         // menu
        PushU16(tmpl, 0);         // class
        PushWStr(tmpl, L"SDGO 崩溃诊断报告");
        PushU16(tmpl, 9);         // font size
        PushWStr(tmpl, L"Microsoft YaHei UI");

        AddControl(tmpl, SS_LEFT, 0, 10, 8, 340, 32, kIdcHeader, L"STATIC", L"");
        AddControl(tmpl, ES_MULTILINE | ES_READONLY | WS_BORDER, 0, 10, 44, 340, 34, kIdcRegs, L"EDIT", L"");
        AddControl(tmpl, LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP, 0,
                   10, 84, 340, 92, kIdcStack, L"SysListView32", L"");
        AddControl(tmpl, ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_BORDER | WS_TABSTOP, 0,
                   10, 182, 340, 62, kIdcSummary, L"EDIT", L"");
        AddControl(tmpl, BS_PUSHBUTTON | WS_TABSTOP, 0, 10, 250, 96, 16, kIdcOpenDir, L"BUTTON", L"打开诊断目录");
        AddControl(tmpl, BS_PUSHBUTTON | WS_TABSTOP, 0, 112, 250, 84, 16, kIdcCopy, L"BUTTON", L"复制摘要");
        AddControl(tmpl, BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 264, 250, 86, 16, kIdcClose, L"BUTTON", L"关闭程序");

        DialogPayload payload;
        payload.summary = &summary;
        wchar_t autoMsBuf[32]{};
        if (GetEnvironmentVariableW(L"SDGO_CRASH_AUTO_CLOSE_MS", autoMsBuf, _countof(autoMsBuf)) > 0)
            payload.autoCloseMs = static_cast<UINT>(_wtoi(autoMsBuf));

        const INT_PTR dlgRet = DialogBoxIndirectParamW(
            nullptr, reinterpret_cast<LPCDLGTEMPLATEW>(tmpl.data()),
            nullptr, &CrashDialogProc, reinterpret_cast<LPARAM>(&payload));
        if (dlgRet == -1) {
            sdgo::log::Writef("crash", SDGO_LOG_WARN, "crash dialog failed (err=%lu)", GetLastError());
            sdgo::log::Flush();
        }
    }

    bool ShouldShowDialog(const sdgo::crash::CrashConfig& cfg)
    {
        if (cfg.forceDialog)
            return true;
        if (!cfg.isClientHost || cfg.gameTestMode)
            return false;
        const std::wstring sdgoIni = cfg.root + L"\\sdgo.ini";
        return GetPrivateProfileIntW(L"crash", L"dialog", 1, sdgoIni.c_str()) != 0;
    }

    LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* pointers)
    {
        const DWORD currentTid = GetCurrentThreadId();
        const DWORD ownerTid = static_cast<DWORD>(
            InterlockedCompareExchange(
                &g_crashingThreadId,
                static_cast<LONG>(currentTid),
                0));
        if (ownerTid != 0) {
            if (ownerTid != currentTid) {
                for (;;)
                    Sleep(60000);
            }
            const DWORD recCode = (pointers && pointers->ExceptionRecord)
                ? pointers->ExceptionRecord->ExceptionCode
                : 1u;
            TerminateProcess(GetCurrentProcess(), recCode);
            return EXCEPTION_EXECUTE_HANDLER;
        }

        sdgo::crash::CrashConfig cfg;
        AcquireSRWLockShared(&g_stateLock);
        cfg = g_config;
        ReleaseSRWLockShared(&g_stateLock);

        const std::wstring sdgoIni = cfg.root + L"\\sdgo.ini";
        const bool enabled = GetPrivateProfileIntW(L"crash", L"enabled", 1, sdgoIni.c_str()) != 0;
        if (enabled) {
            const CrashBundleSummary summary = BuildCrashArchive(pointers);
            if (ShouldShowDialog(cfg))
                ShowCrashDialog(summary);
        }

        const DWORD exitCode = (pointers && pointers->ExceptionRecord)
            ? pointers->ExceptionRecord->ExceptionCode
            : 1u;
        TerminateProcess(GetCurrentProcess(), exitCode);
        return EXCEPTION_EXECUTE_HANDLER;
    }

    LPTOP_LEVEL_EXCEPTION_FILTER WINAPI HookedSetUnhandledExceptionFilter(
        LPTOP_LEVEL_EXCEPTION_FILTER lpTopLevelExceptionFilter)
    {
        if (lpTopLevelExceptionFilter && lpTopLevelExceptionFilter != &OnUnhandledException) {
            LPTOP_LEVEL_EXCEPTION_FILTER prev = g_chainedFilter ? g_chainedFilter : lpTopLevelExceptionFilter;
            g_chainedFilter = lpTopLevelExceptionFilter;
            if (g_origSetUnhandledExceptionFilter)
                g_origSetUnhandledExceptionFilter(&OnUnhandledException);
            return prev;
        }
        return g_origSetUnhandledExceptionFilter
            ? g_origSetUnhandledExceptionFilter(&OnUnhandledException)
            : nullptr;
    }
}

namespace sdgo::crash
{
    std::string SanitizeText(const std::string& input, const std::wstring& gameDir)
    {
        std::string out = input;
        if (gameDir.size() >= 4) {
            const std::string utf8GameDir = WideToUtf8(gameDir);
            ReplaceAllCaseInsensitive(out, DoubleBackslashes(utf8GameDir), "<GAME_DIR>");
            ReplaceAllCaseInsensitive(out, ForwardSlashes(utf8GameDir), "<GAME_DIR>");
            ReplaceAllCaseInsensitive(out, utf8GameDir, "<GAME_DIR>");
        }
        wchar_t buf[MAX_PATH * 2]{};
        if (GetEnvironmentVariableW(L"USERPROFILE", buf, _countof(buf)) > 0 && buf[0]) {
            const std::string up = WideToUtf8(buf);
            ReplaceAllCaseInsensitive(out, DoubleBackslashes(up), "<USERPROFILE>");
            ReplaceAllCaseInsensitive(out, ForwardSlashes(up), "<USERPROFILE>");
            ReplaceAllCaseInsensitive(out, up, "<USERPROFILE>");
        }
        RedactUsersPaths(out);
        RedactSecretKeys(out);
        RedactExternalIpv4(out);
        return out;
    }

    void Install(const CrashConfig& config)
    {
        AcquireSRWLockExclusive(&g_stateLock);
        g_config = config;
        ReleaseSRWLockExclusive(&g_stateLock);

        if (g_installed) {
            SetUnhandledExceptionFilter(&OnUnhandledException);
            return;
        }
        g_installed = true;

        const std::wstring sdgoIni = config.root + L"\\sdgo.ini";
        if (GetPrivateProfileIntW(L"crash", L"enabled", 1, sdgoIni.c_str()) == 0)
            return;

        // Hook kernelbase (or kernel32 fallback) SetUnhandledExceptionFilter so later CRT/game
        // handler registrations do not silently overwrite sdgo_core's crash diagnostics.
        HMODULE sysMod = GetModuleHandleW(L"kernelbase.dll");
        void* target = sysMod ? reinterpret_cast<void*>(GetProcAddress(sysMod, "SetUnhandledExceptionFilter")) : nullptr;
        if (!target) {
            sysMod = GetModuleHandleW(L"kernel32.dll");
            target = sysMod ? reinterpret_cast<void*>(GetProcAddress(sysMod, "SetUnhandledExceptionFilter")) : nullptr;
        }
        if (target) {
            std::string error;
            if (sdgo::hooks::HookCode(
                    "core.crash", target,
                    reinterpret_cast<void*>(&HookedSetUnhandledExceptionFilter),
                    reinterpret_cast<void**>(&g_origSetUnhandledExceptionFilter),
                    error, false)) {
                sdgo::log::Writef("crash", SDGO_LOG_INFO, "installed persistent crash diagnostics filter");
            } else {
                sdgo::log::Writef("crash", SDGO_LOG_WARN, "crash filter hook fallback (%s)", error.c_str());
            }
        }
        SetUnhandledExceptionFilter(&OnUnhandledException);
    }

    void UpdateMods(const std::vector<CrashModInfo>& mods)
    {
        bool detectedGameTest = false;
        for (const auto& m : mods) {
            if (m.id == "game_test_client" && (m.enabled || m.active))
                detectedGameTest = true;
        }
        AcquireSRWLockExclusive(&g_stateLock);
        g_mods = mods;
        if (detectedGameTest)
            g_config.gameTestMode = true;
        ReleaseSRWLockExclusive(&g_stateLock);
    }
}
