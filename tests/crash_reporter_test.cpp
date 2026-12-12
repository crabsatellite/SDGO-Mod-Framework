#include <windows.h>

#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "crash_reporter.h"
#include "crash_zip.h"

#define CHECK(expr)                                                                     \
    do {                                                                                \
        if (!(expr)) {                                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            std::exit(1);                                                               \
        }                                                                               \
    } while (0)

namespace fs = std::filesystem;

namespace
{
    uint16_t ReadU16(const uint8_t* p)
    {
        return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
    }

    uint32_t ReadU32(const uint8_t* p)
    {
        return static_cast<uint32_t>(p[0]) |
               (static_cast<uint32_t>(p[1]) << 8) |
               (static_cast<uint32_t>(p[2]) << 16) |
               (static_cast<uint32_t>(p[3]) << 24);
    }

    std::map<std::string, std::string> ReadStoredZip(const fs::path& zipPath)
    {
        std::ifstream in(zipPath, std::ios::binary);
        CHECK(in.good());
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(data.size() >= 22);

        // Locate EOCD signature 0x06054B50 from tail.
        size_t eocd = data.size() - 22;
        bool foundEocd = false;
        while (true) {
            if (ReadU32(&data[eocd]) == 0x06054B50u) {
                foundEocd = true;
                break;
            }
            if (eocd == 0 || data.size() - eocd > 65560)
                break;
            --eocd;
        }
        CHECK(foundEocd);

        const uint16_t entryCount = ReadU16(&data[eocd + 10]);
        const uint32_t cdOffset = ReadU32(&data[eocd + 16]);
        std::map<std::string, std::string> entries;
        size_t cursor = cdOffset;
        for (uint16_t i = 0; i < entryCount; ++i) {
            CHECK(cursor + 46 <= data.size());
            CHECK(ReadU32(&data[cursor]) == 0x02014B50u);
            const uint16_t method = ReadU16(&data[cursor + 10]);
            const uint32_t crc = ReadU32(&data[cursor + 16]);
            const uint32_t compSize = ReadU32(&data[cursor + 20]);
            const uint32_t uncompSize = ReadU32(&data[cursor + 24]);
            const uint16_t nameLen = ReadU16(&data[cursor + 28]);
            const uint16_t extraLen = ReadU16(&data[cursor + 30]);
            const uint16_t commentLen = ReadU16(&data[cursor + 32]);
            const uint32_t localOffset = ReadU32(&data[cursor + 42]);
            CHECK(method == 0);
            CHECK(compSize == uncompSize);
            std::string name(reinterpret_cast<const char*>(&data[cursor + 46]), nameLen);
            cursor += 46 + nameLen + extraLen + commentLen;

            CHECK(localOffset + 30 <= data.size());
            CHECK(ReadU32(&data[localOffset]) == 0x04034B50u);
            const uint16_t lNameLen = ReadU16(&data[localOffset + 26]);
            const uint16_t lExtraLen = ReadU16(&data[localOffset + 28]);
            const size_t dataStart = localOffset + 30 + lNameLen + lExtraLen;
            CHECK(dataStart + compSize <= data.size());
            const uint32_t actualCrc = sdgo::crash_zip::Crc32(&data[dataStart], compSize);
            CHECK(actualCrc == crc);
            entries[name] = std::string(reinterpret_cast<const char*>(&data[dataStart]), compSize);
        }
        return entries;
    }

    void TestSanitizer()
    {
        const std::wstring gameDir = L"E:\\Games\\TestClient";
        const std::string raw =
            "path=E:\\Games\\TestClient\\sdgo\\core.dll; "
            "user=C:\\Users\\AlicePrivate\\AppData\\Local\\test.txt; "
            "loop=127.0.0.1:5001; pub=203.0.113.55:8080; "
            "ver=1.16.77; auth password=MySecret99 token=TokValue123";
        const std::string clean = sdgo::crash::SanitizeText(raw, gameDir);
        CHECK(clean.find("E:\\Games\\TestClient") == std::string::npos);
        CHECK(clean.find("AlicePrivate") == std::string::npos);
        CHECK(clean.find("203.0.113.55") == std::string::npos);
        CHECK(clean.find("MySecret99") == std::string::npos);
        CHECK(clean.find("TokValue123") == std::string::npos);
        CHECK(clean.find("<GAME_DIR>") != std::string::npos);
        CHECK(clean.find("<USERPROFILE>") != std::string::npos);
        CHECK(clean.find("<IPv4>") != std::string::npos);
        CHECK(clean.find("127.0.0.1:5001") != std::string::npos);
        CHECK(clean.find("1.16.77") != std::string::npos);
        CHECK(clean.find("[REDACTED]") != std::string::npos);
    }

    void TestZipWriter(const fs::path& tempRoot)
    {
        const fs::path lockedFile = tempRoot / "open.log";
        HANDLE h = CreateFileW(
            lockedFile.c_str(), GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        CHECK(h != INVALID_HANDLE_VALUE);
        const char* logMsg = "line1\nline2\n";
        DWORD written = 0;
        CHECK(WriteFile(h, logMsg, static_cast<DWORD>(strlen(logMsg)), &written, nullptr));
        FlushFileBuffers(h);

        sdgo::crash_zip::ZipWriter zip;
        CHECK(zip.AddText("a/hello.txt", "world"));
        CHECK(zip.AddFile("logs/open.log", lockedFile));
        const fs::path outZip = tempRoot / "unit.zip";
        CHECK(zip.WriteArchive(outZip));
        CloseHandle(h);

        const auto entries = ReadStoredZip(outZip);
        CHECK(entries.size() == 2);
        CHECK(entries.at("a/hello.txt") == "world");
        CHECK(entries.at("logs/open.log") == "line1\nline2\n");
    }

    void WriteIni(const fs::path& path, const std::string& content)
    {
        fs::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
    }

    void TestChildProcessCrash(const fs::path& tempRoot, const fs::path& childExe, const fs::path& coreDll)
    {
        const fs::path hostDir = tempRoot / "host";
        fs::create_directories(hostDir / "sdgo" / "symbols");
        fs::copy_file(childExe, hostDir / "GOnlineTest.exe", fs::copy_options::overwrite_existing);
        fs::copy_file(coreDll, hostDir / "sdgo" / "core.dll", fs::copy_options::overwrite_existing);

        WriteIni(hostDir / "sdgo" / "sdgo.ini", "[core]\nlog_level=1\n[crash]\nenabled=1\ndialog=0\n");
        WriteIni(hostDir / "sdgo" / "mods" / "off_mod" / "mod.ini",
                 "[mod]\nid=off_mod\nname=OfficialTest\nversion=1.2.3\napi=1\nenabled=0\nhosts=*\n");
        WriteIni(hostDir / "sdgo" / "owner-mods" / "own_mod" / "mod.ini",
                 "[mod]\ndistribution=owner\nid=own_mod\nname=OwnerTest\nversion=0.4.0\napi=1\nenabled=0\nhosts=*\n");
        WriteIni(hostDir / "sdgo" / "local-mods" / "loc_mod" / "mod.ini",
                 "[mod]\nid=loc_mod\nname=LocalTest\nversion=0.9.1\napi=1\nenabled=0\nhosts=*\n");

        // Pre-seed a stale log with sensitive tokens/paths to confirm sanitization on logs/.
        fs::create_directories(hostDir / "sdgo" / "logs");
        WriteIni(hostDir / "sdgo" / "logs" / "sdgo.log",
                 "00:00:01.000 [info] core: password=SuperSecret123 user=C:\\Users\\TestVictim\\AppData ip=198.51.100.77\n");

        const std::wstring cmd = L"\"" + (hostDir / "GOnlineTest.exe").wstring() + L"\" \"" +
                                 (hostDir / "sdgo" / "core.dll").wstring() + L"\"";
        std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
        cmdBuf.push_back(L'\0');

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        CHECK(CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                             CREATE_NO_WINDOW, nullptr, hostDir.c_str(), &si, &pi));
        const DWORD waited = WaitForSingleObject(pi.hProcess, 20000);
        CHECK(waited == WAIT_OBJECT_0);
        DWORD exitCode = 0;
        CHECK(GetExitCodeProcess(pi.hProcess, &exitCode));
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CHECK(exitCode == EXCEPTION_ACCESS_VIOLATION);

        const fs::path crashDir = hostDir / "sdgo" / "logs" / "crashes";
        CHECK(fs::is_directory(crashDir));
        std::vector<fs::path> zips;
        for (const auto& entry : fs::directory_iterator(crashDir)) {
            if (entry.path().extension() == ".zip")
                zips.push_back(entry.path());
        }
        CHECK(zips.size() == 1);

        const auto entries = ReadStoredZip(zips.front());
        CHECK(entries.count("crash-summary.txt") == 1);
        CHECK(entries.count("crash-report.json") == 1);
        CHECK(entries.count("crash.dmp") == 1);
        CHECK(entries.count("logs/sdgo.log") == 1);
        CHECK(entries.count("logs/sdgo.prev.log") == 1);
        CHECK(entries.count("recovered-errors.jsonl") == 1);
        CHECK(entries.at("recovered-errors.jsonl").find("\"record_id\":7654321") != std::string::npos);

        const std::string& dmp = entries.at("crash.dmp");
        CHECK(dmp.size() > 64);
        CHECK(std::memcmp(dmp.data(), "MDMP", 4) == 0);

        const std::string& json = entries.at("crash-report.json");
        CHECK(json.find("\"network_upload\":false") != std::string::npos);
        CHECK(json.find("0xC0000005") != std::string::npos);
        CHECK(json.find("\"tier\":\"official\",\"id\":\"off_mod\"") != std::string::npos);
        CHECK(json.find("\"tier\":\"owner\",\"id\":\"own_mod\"") != std::string::npos);
        CHECK(json.find("\"tier\":\"local\",\"id\":\"loc_mod\"") != std::string::npos);
        CHECK(json.find("\"stack\":[{") != std::string::npos);

        const std::string& prevLog = entries.at("logs/sdgo.prev.log");
        CHECK(prevLog.find("SuperSecret123") == std::string::npos);
        CHECK(prevLog.find("TestVictim") == std::string::npos);
        CHECK(prevLog.find("198.51.100.77") == std::string::npos);
        CHECK(prevLog.find("[REDACTED]") != std::string::npos);
        CHECK(prevLog.find("<USERPROFILE>") != std::string::npos);
        CHECK(prevLog.find("<IPv4>") != std::string::npos);
    }

    void TestMultiThreadCrashHold(const fs::path& tempRoot, const fs::path& childExe, const fs::path& coreDll)
    {
        const fs::path hostDir = tempRoot / "host_multi";
        fs::create_directories(hostDir / "sdgo" / "symbols");
        fs::copy_file(childExe, hostDir / "GOnlineMulti.exe", fs::copy_options::overwrite_existing);
        fs::copy_file(coreDll, hostDir / "sdgo" / "core.dll", fs::copy_options::overwrite_existing);
        WriteIni(hostDir / "sdgo" / "sdgo.ini", "[core]\nlog_level=1\n[crash]\nenabled=1\ndialog=0\n");

        const std::wstring cmd = L"\"" + (hostDir / "GOnlineMulti.exe").wstring() + L"\" \"" +
                                 (hostDir / "sdgo" / "core.dll").wstring() + L"\" --multi";
        std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
        cmdBuf.push_back(L'\0');

        SetEnvironmentVariableW(L"SDGO_CRASH_FORCE_DIALOG", L"1");
        SetEnvironmentVariableW(L"SDGO_CRASH_AUTO_CLOSE_MS", L"650");
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        const ULONGLONG t0 = GetTickCount64();
        const BOOL launched = CreateProcessW(
            nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW, nullptr, hostDir.c_str(), &si, &pi);
        SetEnvironmentVariableW(L"SDGO_CRASH_FORCE_DIALOG", nullptr);
        SetEnvironmentVariableW(L"SDGO_CRASH_AUTO_CLOSE_MS", nullptr);
        CHECK(launched);

        const DWORD waited = WaitForSingleObject(pi.hProcess, 20000);
        const ULONGLONG elapsed = GetTickCount64() - t0;
        CHECK(waited == WAIT_OBJECT_0);
        DWORD exitCode = 0;
        CHECK(GetExitCodeProcess(pi.hProcess, &exitCode));
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CHECK(elapsed >= 500);
        CHECK(exitCode == EXCEPTION_ACCESS_VIOLATION);

        const fs::path crashDir = hostDir / "sdgo" / "logs" / "crashes";
        std::vector<fs::path> zips;
        for (const auto& entry : fs::directory_iterator(crashDir)) {
            if (entry.path().extension() == ".zip")
                zips.push_back(entry.path());
        }
        CHECK(zips.size() == 1);
        const auto entries = ReadStoredZip(zips.front());
        CHECK(entries.count("crash-summary.txt") == 1);
        CHECK(entries.count("crash-report.json") == 1);
        CHECK(entries.count("crash.dmp") == 1);
    }
}

int wmain(int argc, wchar_t** argv)
{
    CHECK(argc >= 3);
    const fs::path childExe(argv[1]);
    const fs::path coreDll(argv[2]);

    const fs::path tempRoot = fs::temp_directory_path() / ("sdgo_crash_test_" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    fs::create_directories(tempRoot);

    TestSanitizer();
    TestZipWriter(tempRoot);
    TestChildProcessCrash(tempRoot, childExe, coreDll);
    TestMultiThreadCrashHold(tempRoot, childExe, coreDll);

    fs::remove_all(tempRoot, ec);
    std::puts("crash_reporter_offline PASS");
    return 0;
}
