#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace sdgo::crash
{
    struct CrashModInfo
    {
        std::string tier; // "official", "owner", "local"
        std::string id;
        std::string name;
        std::string version;
        std::string configRevision;
        std::wstring manifestPath;
        std::wstring dllPath;
        bool enabled = false;
        bool active = false;
        HMODULE moduleHandle = nullptr;
    };

    struct CrashConfig
    {
        std::wstring root;           // <gameDir>\sdgo
        std::wstring executablePath; // <gameDir>\GOnline.exe
        std::string hostKey;
        std::string frameworkVersion;
        bool isClientHost = false;
        bool gameTestMode = false;
        bool forceDialog = false;
    };

    void Install(const CrashConfig& config);
    void UpdateMods(const std::vector<CrashModInfo>& mods);
    std::string SanitizeText(const std::string& input, const std::wstring& gameDir);
}
