#include "scene.h"
#include "../offscreen_msaa.h"
#include "pipeline.h"
#include <algorithm>
#include <cstring>

namespace native_display {
namespace {
using Method = void(__thiscall*)(void*);
using SkyMethod = void(__thiscall*)(void*, const D3DMATRIX*);
using UiMethod = void(__thiscall*)(void*, int, int, char);
Method beginScene, opaqueScene;
SkyMethod skyScene;
UiMethod beginUi;
const SdgoApi* host;
SdgoMod* owner;
const bool* menu;
BYTE** document;
IDirect3DDevice9* device;
sdgo::graphics::Pipeline pipeline;
unsigned limit, captured;
unsigned long long lastFrame;
bool active, seen, traced, sweep;
sdgo::graphics::Options initial;
unsigned traceFrames;
unsigned int segments;
std::filesystem::path output;

bool InSpace() {
    // Same CTerrain flags as the native battle navigation. The global field
    // is optional. Some maps mark only the playable cells in the attribute grid.
    __try {
        if (!document || !*document) return false;
        auto* t = *reinterpret_cast<BYTE**>(*document + 0x82C0);
        if (!t) return false;
        if (*reinterpret_cast<WORD*>(t + 4) >= 33 && t[0x138] == 1) return true;
        const auto* cells = *reinterpret_cast<DWORD**>(t + 0x18);
        const auto w = *reinterpret_cast<int*>(t + 0x64);
        const auto h = *reinterpret_cast<int*>(t + 0x68);
        if (!cells || w < 1 || h < 1 || w > 4096 || h > 4096) return false;
        unsigned space = 0;
        for (int y = 1; y < 16; y += 2)
            for (int x = 1; x < 16; x += 2)
                if (cells[(y*h/16)*w + x*w/16] & 0x400) ++space;
        return space >= 32;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void TracePhase(const char* stage) {
    if (!device || !limit || !active || pipeline.Frames()!=900) return;
    sdgo::graphics::Com<IDirect3DSurface9> color, depth;
    device->GetRenderTarget(0,&color);
    device->GetDepthStencilSurface(&depth);
    D3DSURFACE_DESC c{},d{}; D3DVIEWPORT9 v{};
    if (color) color->GetDesc(&c);
    if (depth) depth->GetDesc(&d);
    device->GetViewport(&v);
    D3DMATRIX proj{};
    device->GetTransform(D3DTS_PROJECTION,&proj);
    host->Log(owner,SDGO_LOG_INFO,"lighting phase %s pass=%u rt=%ux%u ds=%ux%u fmt=%08lx vp=%ux%u projection=%.5f,%.5f,%.2f readable=%d",
        stage,segments,c.Width,c.Height,d.Width,d.Height,DWORD(d.Format),v.Width,v.Height,
        proj.m[0][0],proj.m[2][2],proj.m[3][2],pipeline.Readable());
}
void Context(const char* stage) {
    TracePhase(stage);
    if (!device) return;
    const bool space = InSpace();
    pipeline.Observe(space);
    if (!seen || (limit && !traced && pipeline.Frames()%600 == 0)) {
        traced = true;
        DWORD fog = 0, ambient = 0;
        device->GetRenderState(D3DRS_FOGCOLOR, &fog);
        device->GetRenderState(D3DRS_AMBIENT, &ambient);
        D3DLIGHT9 light{};
        device->GetLight(0, &light);
        D3DVIEWPORT9 v{};
        device->GetViewport(&v);
        host->Log(owner, SDGO_LOG_INFO, "lighting %s frame=%llu space=%d fog=%08lx ambient=%08lx light=%d %.2f,%.2f,%.2f dir=%.2f,%.2f,%.2f viewport=%ux%u depth=%d",
            stage,pipeline.Frames(),space,fog,ambient,light.Type,light.Diffuse.r,light.Diffuse.g,light.Diffuse.b,
            light.Direction.x,light.Direction.y,light.Direction.z,v.Width,v.Height,pipeline.DepthAvailable());
        const auto& env = pipeline.Conditions();
        host->Log(owner, SDGO_LOG_INFO, "lighting environment hour=%d weather=%d clouds=%.2f haze=%.2f",
            int(env.hour), int(env.weather), env.cover, env.haze);
        seen = true;
    }
}

void __fastcall Begin(void* renderer, void*) {
    // The world, built-in post effects and HUD are separate BeginScene
    // pairs within one Present. Keep the world projection across those pairs.
    if (!active && !*menu) {
        segments = 0;
        active = true;
        traced = false;
        std::memcpy(&device, static_cast<const BYTE*>(renderer) + 8, sizeof(device));
        pipeline.Begin(device);
    }
    ++segments;
    TracePhase("begin");
    beginScene(renderer);
}
void __fastcall Opaque(void* manager, void*) {
    if (active) { Context("opaque"); pipeline.MarkScene(); }
    opaqueScene(manager);
}
void __fastcall Sky(void* sky, void*, const D3DMATRIX* matrix) {
    if (active) {
        Context("sky");
        // Render at the original sky stage. A native sky cube can write
        // depth, so drawing a second dome after it would fail the depth test.
        if (pipeline.Sky()) return;
    }
    skyScene(sky, matrix);
}
void __fastcall BeforeUI(void* renderer, void*, int width, int height, char screen) {
    TracePhase(screen ? "hud" : "lens");
    if (active && screen && pipeline.BeforeUI() && traceFrames < 3) {
        host->Log(owner,SDGO_LOG_INFO,"lighting HUD boundary frame=%llu segments=%u screen=%dx%d depth=%d",
                  pipeline.Frames(),segments,width,height,pipeline.DepthAvailable());
        ++traceFrames;
    }
    beginUi(renderer, width, height, screen);
}
void Finish() {
    if (!active) return;
    pipeline.End();
    if (limit && pipeline.Frames()%600 == 0)
        host->Log(owner,SDGO_LOG_INFO,"lighting present frame=%llu segments=%u processed=%llu skies=%llu",
                  pipeline.Frames(),segments,pipeline.Processed(),pipeline.Skies());
    if (captured < limit && pipeline.Rendered() && pipeline.Processed() > lastFrame + (sweep ? 360 : 145)) {
        lastFrame = pipeline.Processed();
        if (pipeline.Capture(output / (L"frame-" + std::to_wstring(captured+1) + L".png"))) {
            ++captured;
            const auto& env = pipeline.Conditions();
            host->Log(owner,SDGO_LOG_INFO,"lighting capture %u, frames=%llu processed=%llu skies=%llu hour=%d weather=%d space=%d readable=%d",
                captured,pipeline.Frames(),pipeline.Processed(),pipeline.Skies(),
                int(env.hour),int(env.weather),env.space,pipeline.Readable());
            if (sweep) {
                using namespace sdgo::graphics;
                // Only for an explicit developer capture series. Reset to the
                // configured scene after the last shot. Never touch gameplay.
                static constexpr Hour hours[] = {Hour::Dawn,Hour::Day,Hour::Dusk,Hour::Night,
                    Hour::Day,Hour::Day,Hour::Day,Hour::Night,Hour::Dawn,Hour::Dusk,Hour::Day};
                static constexpr Weather skies[] = {Weather::Clear,Weather::Clear,Weather::Clear,
                    Weather::Clear,Weather::Cloudy,Weather::Rain,Weather::Snow,Weather::Rain,
                    Weather::Fog,Weather::Cloudy,Weather::Fog};
                if (captured < limit && captured <= std::size(hours))
                    pipeline.SetClimate(hours[captured-1],skies[captured-1]);
                else pipeline.SetClimate(initial.hour,initial.weather);
            }
        }
    }
    active = false;
}
void Lost() {
    pipeline.Lost();
    device = nullptr;
    active = seen = false;
}
}

bool InstallLighting(const SdgoApi* api, SdgoMod* mod, const bool* menuState, bool singleSample) {
    char name[64]{};
    api->SettingString(mod, "Lighting", "off", name, sizeof(name));
    const int intensity = std::clamp(api->SettingInt(mod, "LightingIntensity", 100), 0, 100);
    if (!std::strcmp(name,"off") || !intensity) return true;
    host = api;
    owner = mod;
    menu = menuState;
    document = static_cast<BYTE**>(api->Symbol(mod,"game.document"));
    const std::filesystem::path base(api->ModDirectory(mod));
    sdgo::graphics::Pack pack;
    std::string error;
    if (!sdgo::graphics::LoadPack(base/L"packs", name, pack, error)) {
        api->Log(mod,SDGO_LOG_ERROR,"lighting disabled: %s",error.c_str());
        return true;
    }
    limit = std::clamp(api->SettingInt(mod,"LightingCaptures",0),0,12);
    output = base / L"captures";
    sdgo::graphics::Options options;
    using namespace sdgo::graphics;
    char time[24]{}, weather[24]{};
    api->SettingString(mod,"TimeOfDay","auto",time,sizeof(time));
    api->SettingString(mod,"Weather","auto",weather,sizeof(weather));
    const char* hours[] = {"auto","dawn","day","dusk","night"};
    const char* skies[] = {"auto","clear","cloudy","rain","snow","fog"};
    for (int i=0;i<5;++i) if (!strcmp(time,hours[i])) options.hour = Hour(i);
    for (int i=0;i<6;++i) if (!strcmp(weather,skies[i])) options.weather = Weather(i);
    options.depth = singleSample;
    options.intensity = intensity*.01f;
    initial = options;
    sweep = limit > 1 && api->SettingInt(mod,"LightingSweep",0) == 1;
    pipeline.Configure(std::move(pack),options,[](const std::string& message) {
        host->Log(owner,SDGO_LOG_INFO,"lighting: %s",message.c_str());
    });
    frameEvents = {[] { if (active) { TracePhase("depth clear"); pipeline.BeforeDepthClear(); TracePhase("cleared"); } },Finish,Lost};
    return api->HookCode(mod,"native_display.begin_scene",reinterpret_cast<void*>(&Begin),reinterpret_cast<void**>(&beginScene)) &&
        api->HookCode(mod,"native_display.opaque_scene",reinterpret_cast<void*>(&Opaque),reinterpret_cast<void**>(&opaqueScene)) &&
        api->HookCode(mod,"native_display.sky",reinterpret_cast<void*>(&Sky),reinterpret_cast<void**>(&skyScene)) &&
        api->HookCode(mod,"native_display.begin_ui",reinterpret_cast<void*>(&BeforeUI),reinterpret_cast<void**>(&beginUi));
}
}
