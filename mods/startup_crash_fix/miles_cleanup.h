#pragma once

#include <windows.h>
#include <psapi.h>

#include <cstring>

namespace sdgo::startup_crash_fix {

enum class MilesCleanup { Unsupported, Installed, ProtectionFailed };

inline MilesCleanup InstallMilesCleanup(HMODULE miles)
{
    // Miles 7.0s, PE identity 45249482-0008B000. The failure branch and its
    // return to common cleanup are verified independently of the game image.
    constexpr DWORD imageSize = 0x8B000;
    constexpr DWORD imageTimestamp = 0x45249482;
    constexpr DWORD cooperativeLevelFailed = 0x2CB91;
    constexpr DWORD failedInitCaller = 0x2D1F4;
    constexpr BYTE original[] = {0x8B, 0x07, 0x8B, 0x08, 0x50, 0xFF, 0x51, 0x08, 0xE8, 0xF2, 0x44, 0xFD, 0xFF};
    constexpr BYTE cleanupCall[] = {0x8B, 0xF7, 0xE8, 0xB5, 0xFC, 0xFF, 0xFF};
    constexpr BYTE skipEarlyRelease[] = {0xEB, 0x06};

    MODULEINFO info{};
    if (!miles || !K32GetModuleInformation(GetCurrentProcess(), miles, &info, sizeof(info)) ||
        info.SizeOfImage != imageSize)
        return MilesCleanup::Unsupported;
    auto* base = static_cast<BYTE*>(info.lpBaseOfDll);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) ||
        static_cast<DWORD>(dos->e_lfanew) > imageSize - sizeof(IMAGE_NT_HEADERS32))
        return MilesCleanup::Unsupported;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->FileHeader.TimeDateStamp != imageTimestamp)
        return MilesCleanup::Unsupported;

    BYTE* failure = base + cooperativeLevelFailed;
    if (std::memcmp(failure, original, sizeof(original)) != 0 ||
        std::memcmp(base + failedInitCaller, cleanupCall, sizeof(cleanupCall)) != 0)
        return MilesCleanup::Unsupported;

    // The common failure cleanup already owns the DirectSound reference.
    // Leave the failure and fallback logic intact and release that reference once.
    DWORD oldProtection;
    if (!VirtualProtect(failure, sizeof(skipEarlyRelease), PAGE_EXECUTE_READWRITE, &oldProtection))
        return MilesCleanup::ProtectionFailed;
    std::memcpy(failure, skipEarlyRelease, sizeof(skipEarlyRelease));
    FlushInstructionCache(GetCurrentProcess(), failure, sizeof(skipEarlyRelease));
    DWORD discarded;
    if (!VirtualProtect(failure, sizeof(skipEarlyRelease), oldProtection, &discarded))
        return MilesCleanup::ProtectionFailed;
    return MilesCleanup::Installed;
}

} // namespace sdgo::startup_crash_fix
