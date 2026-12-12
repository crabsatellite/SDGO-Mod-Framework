#include <windows.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "sdgo/sdgo_api.h"
#include "sdgo/recovered_errors.h"

namespace
{
    LONG WINAPI DummyClobberFilter(EXCEPTION_POINTERS*)
    {
        // If sdgo_core's SetUnhandledExceptionFilter protection fails, the test detects
        // this unexpected exit code (0x1337BEEF) instead of the crash exception code.
        TerminateProcess(GetCurrentProcess(), 0x1337BEEFu);
        return EXCEPTION_EXECUTE_HANDLER;
    }

    DWORD WINAPI CrashWorkerDelay(LPVOID param)
    {
        const DWORD delayMs = static_cast<DWORD>(reinterpret_cast<uintptr_t>(param));
        Sleep(delayMs);
        volatile int* bad = reinterpret_cast<volatile int*>(0x00000014u);
        *bad = 42;
        return 0;
    }
}

int wmain(int argc, wchar_t** argv)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

    std::wstring corePath;
    bool multiMode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"--multi") == 0)
            multiMode = true;
        else if (corePath.empty())
            corePath = argv[i];
    }
    if (corePath.empty()) {
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring dir(exe);
        dir = dir.substr(0, dir.find_last_of(L"\\/"));
        corePath = dir + L"\\sdgo\\core.dll";
    }

    HMODULE core = LoadLibraryW(corePath.c_str());
    if (!core) {
        std::fprintf(stderr, "LoadLibrary core.dll failed (%lu)\n", GetLastError());
        return 2;
    }

    using InitFn = int(__cdecl*)(const SdgoBoot*);
    auto init = reinterpret_cast<InitFn>(GetProcAddress(core, "SdgoCoreInit"));
    if (!init) {
        std::fprintf(stderr, "SdgoCoreInit missing\n");
        return 3;
    }

    SdgoBoot boot{};
    boot.size = sizeof(boot);
    boot.host_module = GetModuleHandleW(nullptr);
    boot.loader = "test_child";
    boot.process_initial_thread_id = GetCurrentThreadId();
    if (!init(&boot)) {
        std::fprintf(stderr, "SdgoCoreInit returned 0\n");
        return 4;
    }

    if (!multiMode) {
        const auto root = std::filesystem::path(corePath).parent_path();
        std::filesystem::create_directories(root / L"logs" / L"crashes");
        std::ofstream report(std::filesystem::path(sdgo::diagnostics::RecoveredPath(root.wstring())));
        report << "{\"record_id\":7654321}\n";
        if (!report) return 6;
    }
    // Simulate CRT / native game code trying to overwrite the unhandled exception filter.
    SetUnhandledExceptionFilter(&DummyClobberFilter);

    if (multiMode) {
        const DWORD delays[3] = {80, 150, 230};
        HANDLE threads[3]{};
        for (int i = 0; i < 3; ++i) {
            threads[i] = CreateThread(
                nullptr, 0, &CrashWorkerDelay,
                reinterpret_cast<LPVOID>(static_cast<uintptr_t>(delays[i])), 0, nullptr);
            if (!threads[i])
                return 5;
        }
        WaitForMultipleObjects(3, threads, TRUE, 10000);
        for (HANDLE h : threads)
            CloseHandle(h);
        return 0;
    }

    HANDLE thread = CreateThread(
        nullptr, 0, &CrashWorkerDelay,
        reinterpret_cast<LPVOID>(static_cast<uintptr_t>(120)), 0, nullptr);
    if (!thread)
        return 5;
    WaitForSingleObject(thread, 10000);
    CloseHandle(thread);
    return 0;
}
