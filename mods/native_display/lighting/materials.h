#pragma once
#include <d3d9.h>
#include <windows.h>
#include <wrl/client.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

namespace sdgo::graphics {
// A material pack is a directory of ordinary DDS files named after the
// content of the game texture they refine:
//   <16 hex digits>.color.dds    BC1/BC3, same layout and alpha as the original
//   <16 hex digits>.surface.dds  BC3, A/G tangent normal x/y, R roughness, B metal
// The game's own textures and archives are never replaced. Only the lighting
// passes sample these files, so a missing or damaged one changes nothing.
struct Material {
    IDirect3DTexture9* color{};
    IDirect3DTexture9* surface{};
    UINT width{}, height{};
};
struct DdsImage {
    D3DFORMAT format{};
    UINT width{}, height{}, levels{};
    size_t offset{};
};
bool ParseDds(const BYTE* data, size_t size, DdsImage& out);
// FNV-1a over size, layout and the tightly packed top level.
std::uint64_t FingerprintPixels(UINT width, UINT height, D3DFORMAT format, const BYTE* bits, UINT pitch);

// Tiling micro relief for close views: R/G slope, B height, A wear.
bool CreateGrain(IDirect3DDevice9* device, IDirect3DTexture9** out);

class Materials {
    template<class T> using Ref = Microsoft::WRL::ComPtr<T>;
    struct Files { std::filesystem::path color, surface; size_t bytes{}; };
    struct Request;
    struct Entry {
        Ref<IDirect3DTexture9> color, surface;
        unsigned pending{}, lastFrame{};
        size_t bytes{};
        bool requested{};
    };
    struct Known { std::uint64_t key{}; UINT width{}, height{}; unsigned lastFrame{}; };
    std::unordered_map<std::uint64_t, Files> files_;
    std::unordered_map<std::uint64_t, Entry> entries_;
    std::unordered_map<IDirect3DBaseTexture9*, Known> known_;
    std::list<Request> requests_;
    std::function<void(const std::string&)> log_;
    size_t budget_{}, resident_{}, hashed_{};
    unsigned frame_{}, evicted_{};
    bool trace_{};
    void Upload(IDirect3DDevice9* device);
    void Queue(std::uint64_t key, const Files& files);
    void Evict(size_t incoming);
public:
    Materials();
    ~Materials();
    Materials(const Materials&) = delete;
    Materials& operator=(const Materials&) = delete;
    // Every subdirectory is one pack. The first name in order wins.
    void Open(const std::filesystem::path& root, size_t budget, bool trace, std::function<void(const std::string&)> log);
    void Begin(IDirect3DDevice9* device);
    // The texture must stay referenced by the caller while it is in use.
    Material Find(IDirect3DBaseTexture9* texture, bool unit = false);
    size_t Available() const { return files_.size(); }
    size_t Resident() const { return resident_; }
    unsigned Ready() const;
};
}
