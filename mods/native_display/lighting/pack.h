#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace sdgo::graphics {
struct Pass {
    std::string name, entry = "main", input = "previous", auxiliary = "none", extra = "none";
    std::filesystem::path shader;
    unsigned scale = 100;
};
struct Pack {
    std::filesystem::path directory, sky, skyTexture;
    std::wstring title;
    std::vector<Pass> passes;
    float exposure = 1.05f, bloom = .24f, ao = .65f, sharpness = .25f;
    float saturation = 1.04f, contrast = 1.02f, fog = .12f;
    float sun[3] = { .45f, .38f, .81f };
    float cloudCover = .48f, cloudSpeed = .008f, skyExposure = 1.f, aoRadius = 24.f;
};
bool SafeName(const std::string& name);
bool LoadPack(const std::filesystem::path& packs, const std::string& name, Pack& out, std::string& error);
}
