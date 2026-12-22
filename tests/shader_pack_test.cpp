#include "pack.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace sdgo::graphics;
void Check(bool condition, const char* what) { if (!condition) throw std::runtime_error(what); }
int wmain(int argc, wchar_t** argv) {
    try {
        Check(argc == 2, "expected source packs directory");
        Pack pack; std::string error;
        Check(LoadPack(argv[1], "cinematic-high", pack, error), error.c_str());
        Check(pack.passes.size() == 15 && pack.passes[5].auxiliary=="emit_y" && pack.passes[2].extra=="sky_irradiance" && !pack.sky.empty(), "bundled graph incomplete");
        Check(!LoadPack(argv[1], "../cinematic-high", pack, error), "directory traversal accepted");
        Check(!LoadPack(argv[1], "C:pack", pack, error), "drive-relative path accepted");
        wchar_t temp[MAX_PATH] = {}; GetTempPathW(MAX_PATH, temp);
        const fs::path root = fs::path(temp) / (L"sdgo-shader-pack-test-" + std::to_wstring(GetCurrentProcessId()));
        fs::create_directories(root / L"fixture");
        struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
        std::ofstream(root / L"fixture/test.hlsl") << "float4 main(float2 uv:TEXCOORD0):COLOR0{return 1;}";
        auto load = [&](const std::string& text) {
            std::ofstream(root / L"fixture/pack.ini", std::ios::trunc) << text;
            WritePrivateProfileStringW(nullptr, nullptr, nullptr, (root / L"fixture/pack.ini").c_str());
            return LoadPack(root, "fixture", pack, error);
        };
        const std::string header = "[pack]\nformat=1\npasses=a,final\n[pass.a]\nshader=test.hlsl\nscale=50\n[pass.final]\nshader=test.hlsl\ninput=a\n";
        Check(load(header), "valid custom render graph rejected");
        Check(!load(header + "extra=missing\n"), "missing graph reference accepted");
        Check(!load("[pack]\nformat=1\npasses=a,final\n[pass.a]\nshader=test.hlsl\ninput=final\n[pass.final]\nshader=test.hlsl\n"), "forward/cyclic graph accepted");
        Check(!load(header + "scale=50\n"), "non-full-resolution final pass accepted");
        Check(!load(header + "[parameters]\nexposure=nan\n"), "non-finite value accepted");
        Check(!load(header + "[parameters]\nsun_x=0\nsun_y=0\nsun_z=0\n"), "zero sun direction accepted");
        std::ofstream(root / L"external.hlsl") << "external";
        Check(!load("[pack]\nformat=1\npasses=final\n[pass.final]\nshader=../external.hlsl\n"), "shader escape accepted");
        Check(!load("[pack]\nformat=2\nsky=test.hlsl\n"), "unknown pack version accepted");
        Check(load("[pack]\nformat=1\nsky=test.hlsl\n"), "sky-only custom pack rejected");
        Check(load(header + "[parameters]\nexposure=1.2\ncloud_speed=0.01\n"), "valid parameters rejected");
        Check(pack.exposure > 1.19f && pack.exposure < 1.21f, "parameter value not applied");
        std::cout << "Shader pack validation passed: bundled/custom graphs, paths, cycles, version, finite bounds and parameters.\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
