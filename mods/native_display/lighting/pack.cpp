#include "pack.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

namespace fs = std::filesystem;
namespace sdgo::graphics {
namespace {
std::wstring Read(const fs::path& ini, const wchar_t* section, const wchar_t* key, const wchar_t* fallback = L"") {
    wchar_t text[2048] = {};
    GetPrivateProfileStringW(section, key, fallback, text, 2048, ini.c_str());
    return text;
}
std::string Ascii(const std::wstring& text) {
    std::string out;
    for (wchar_t c : text) { if (c > 127) return {}; out.push_back(static_cast<char>(c)); }
    return out;
}
bool Child(const fs::path& root, const std::wstring& relative, fs::path& result) {
    fs::path name(relative);
    if (relative.empty() || name.is_absolute() || name.has_root_path() || relative.find(L':') != std::wstring::npos) return false;
    for (const auto& part : name) if (part == L".." || part == L".") return false;
    std::error_code ec;
    const auto canonicalRoot = fs::canonical(root, ec); if (ec) return false;
    const auto candidate = fs::canonical(root / name, ec); if (ec || !fs::is_regular_file(candidate, ec)) return false;
    auto r = canonicalRoot.begin(), p = candidate.begin();
    for (; r != canonicalRoot.end(); ++r, ++p) if (p == candidate.end() || _wcsicmp(r->c_str(), p->c_str())) return false;
    if (p == candidate.end() || fs::file_size(candidate, ec) > 64 * 1024 * 1024 || ec) return false;
    result = candidate; return true;
}
bool Number(const fs::path& ini, const wchar_t* key, float& value, float low, float high) {
    const auto text = Read(ini, L"parameters", key);
    if (text.empty()) return true;
    wchar_t* end = nullptr; const float parsed = wcstof(text.c_str(), &end);
    if (end == text.c_str() || *end || !std::isfinite(parsed) || parsed < low || parsed > high) return false;
    value = parsed; return true;
}
}
bool SafeName(const std::string& name) {
    return !name.empty() && name.size() <= 64 && std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}
bool LoadPack(const fs::path& packs, const std::string& name, Pack& out, std::string& error) {
    error.clear(); Pack pack;
    auto fail = [&](const char* why) { error = why; return false; };
    if (!SafeName(name)) return fail("invalid pack directory name");
    fs::path manifest;
    if (!Child(packs, fs::path(name).wstring() + L"/pack.ini", manifest)) return fail("pack.ini missing or outside the packs directory");
    pack.directory = manifest.parent_path();
    if (Read(manifest, L"pack", L"format") != L"1") return fail("unsupported pack format");
    pack.title = Read(manifest, L"pack", L"title", L"Shader pack");
    const auto sky = Read(manifest, L"pack", L"sky");
    if (!sky.empty() && !Child(pack.directory, sky, pack.sky)) return fail("invalid sky shader");
    const auto texture = Read(manifest, L"pack", L"sky_texture");
    if (!texture.empty() && !Child(pack.directory, texture, pack.skyTexture)) return fail("invalid sky texture");
    std::wstring list = Read(manifest, L"pack", L"passes");
    std::set<std::string> available = {"scene", "none", "previous"};
    size_t start = 0;
    while (start < list.size()) {
        const size_t end = list.find(L',', start);
        auto token = list.substr(start, end == std::wstring::npos ? end : end - start);
        const auto first = token.find_first_not_of(L" \t"), last = token.find_last_not_of(L" \t");
        if (first == std::wstring::npos) return fail("empty pass name");
        token = token.substr(first, last - first + 1);
        Pass pass; pass.name = Ascii(token);
        if (!SafeName(pass.name) || available.count(pass.name) || pack.passes.size() >= 16) return fail("invalid, duplicate, reserved or excessive pass name");
        const auto section = L"pass." + token;
        if (!Child(pack.directory, Read(manifest, section.c_str(), L"shader"), pass.shader)) return fail("missing or external pass shader");
        pass.entry = Ascii(Read(manifest, section.c_str(), L"entry", L"main"));
        if (!SafeName(pass.entry)) return fail("invalid shader entry point");
        pass.input = Ascii(Read(manifest, section.c_str(), L"input", L"previous"));
        pass.auxiliary = Ascii(Read(manifest, section.c_str(), L"auxiliary", L"none"));
        pass.extra = Ascii(Read(manifest, section.c_str(), L"extra", L"none"));
        for (const auto* ref : {&pass.input, &pass.auxiliary, &pass.extra}) if (!available.count(*ref)) return fail("pass has a missing, forward or cyclic reference");
        const auto scale = Read(manifest, section.c_str(), L"scale", L"100");
        wchar_t* scaleEnd = nullptr; const auto parsed = wcstoul(scale.c_str(), &scaleEnd, 10);
        if (scaleEnd == scale.c_str() || *scaleEnd || parsed < 25 || parsed > 100) return fail("pass scale must be 25..100 percent");
        pass.scale = static_cast<unsigned>(parsed);
        pack.passes.push_back(std::move(pass)); available.insert(Ascii(token));
        if (end == std::wstring::npos) break;
        start = end + 1;
        if (start == list.size()) return fail("trailing empty pass");
    }
    if (pack.passes.empty() && pack.sky.empty()) return fail("pack contains no effects");
    if (!pack.passes.empty() && pack.passes.back().scale != 100) return fail("the final pass must use full resolution");
    struct Parameter { const wchar_t* key; float* destination; float low, high; };
    const Parameter parameters[] = {
        {L"exposure", &pack.exposure, .1f, 4.f}, {L"bloom", &pack.bloom, 0.f, 2.f},
        {L"ao", &pack.ao, 0.f, 2.f}, {L"sharpness", &pack.sharpness, 0.f, 1.f},
        {L"saturation", &pack.saturation, 0.f, 2.f}, {L"contrast", &pack.contrast, .5f, 2.f},
        {L"fog", &pack.fog, 0.f, 1.f}, {L"sun_x", &pack.sun[0], -1.f, 1.f},
        {L"sun_y", &pack.sun[1], -1.f, 1.f}, {L"sun_z", &pack.sun[2], -1.f, 1.f},
        {L"cloud_cover", &pack.cloudCover, 0.f, 1.f}, {L"cloud_speed", &pack.cloudSpeed, 0.f, .1f},
        {L"sky_exposure", &pack.skyExposure, .1f, 4.f}, {L"ao_radius", &pack.aoRadius, .1f, 200.f}
    };
    for (const auto& parameter : parameters) if (!Number(manifest, parameter.key, *parameter.destination, parameter.low, parameter.high)) return fail("invalid or non-finite pack parameter");
    const float sunLength = std::sqrt(pack.sun[0]*pack.sun[0] + pack.sun[1]*pack.sun[1] + pack.sun[2]*pack.sun[2]);
    if (sunLength < .01f) return fail("sun direction has zero length");
    for (auto& value : pack.sun) value /= sunLength;
    out = std::move(pack); return true;
}
}
