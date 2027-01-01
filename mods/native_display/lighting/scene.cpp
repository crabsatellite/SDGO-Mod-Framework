#include "scene.h"
#include "world_device.h"
#include "../offscreen_msaa.h"
#include "pipeline.h"
#include "battlefield.h"
#include "casters.h"
#include "collapse.h"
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
Ambience ambience;
Battlefield battlefield;
OffscreenCasters casters;
Collapse collapse;
bool structures;
unsigned debrisPass;
void* nativeRenderer;
unsigned long long lastMoment;
sdgo::graphics::WorldDevice world;
bool hidden, searched;
bool damage;
unsigned limit, captured, interval;
int lastAcoustics=-1;
unsigned long long lastFrame;
bool active, seen, traced, sweep;
sdgo::graphics::Options initial;
unsigned traceFrames;
unsigned int segments;
std::filesystem::path output;

unsigned long long Clock() {
    LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart;
}

bool SampleTerrain(sdgo::graphics::TerrainKey& key) {
    __try {
        if (!document || !*document) return false;
        auto* terrain=*reinterpret_cast<BYTE**>(*document+0x82C0);
        if (!terrain) return false;
        auto heights=*reinterpret_cast<const float**>(terrain+0x10);
        auto w=*reinterpret_cast<UINT*>(terrain+0x24), h=*reinterpret_cast<UINT*>(terrain+0x28);
        if (!heights||!w||!h||w>4096||h>4096||*reinterpret_cast<UINT*>(terrain+0xd1ec)!=(w+1)*(h+1)-1)return false;
        key.width=w;key.height=h;key.grid=heights;
        const auto cells=*reinterpret_cast<const DWORD**>(terrain+0x18);
        const auto nx=*reinterpret_cast<UINT*>(terrain+0x64),nz=*reinterpret_cast<UINT*>(terrain+0x68);
        if (cells && nx && nz && nx<=4096 && nz<=4096) {
            for(unsigned j=1;j<16;j+=2)for(unsigned i=1;i<16;i+=2)key.flags+=cells[(j*nz/16)*nx+i*nx/16];
        }
        key.dx=*reinterpret_cast<float*>(terrain+0x3c);
        key.dz=*reinterpret_cast<float*>(terrain+0x44);
        int n=0;
        for(unsigned j=1;j<8;j+=2)for(unsigned i=1;i<8;i+=2)key.heights[n++]=heights[(j*h/8)*(w+1)+i*w/8];
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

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
    sdgo::graphics::TerrainKey key{};
    pipeline.Observe(space,SampleTerrain(key)?&key:nullptr);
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

unsigned long long collectTicks, gameTicks, shadingTicks, finishTicks, totalTicks, started;
HRESULT Submit(IDirect3DDevice9* d, const sdgo::graphics::DrawCall& call) {
    const auto t0=limit?Clock():0;
    // Later segments reuse the geometry for native depth-of-field and
    // distortion. Replaying those batches would double-count every caster.
    if (active && segments==1 && !pipeline.Rendered()) {
        if (!hidden) pipeline.Record(call);
        else { auto shade=call; shade.offscreen=true; pipeline.Record(shade); }
    }
    if (hidden) { if(limit)collectTicks+=Clock()-t0; return D3D_OK; }
    const auto t1=limit?Clock():0;
    const auto hr=call.Draw(d);
    if(limit){collectTicks+=t1-t0;gameTicks+=Clock()-t1;}
    return hr;
}
void __fastcall Begin(void* renderer, void*) {
    // The world, built-in post effects and HUD are separate BeginScene
    // pairs within one Present. Keep the world projection across those pairs.
    if (!active && !*menu) {
        segments = 0;
        active = true;
        searched = false;
        debrisPass = 0;
        nativeRenderer = renderer;
        started=Clock();
        traced = false;
        std::memcpy(&device, static_cast<const BYTE*>(renderer) + 8, sizeof(device));
        pipeline.Begin(device);
        world.Begin(renderer,device,Submit);
    }
    ++segments;
    TracePhase("begin");
    beginScene(renderer);
}
void __fastcall DrawList(void* list, void*) { opaqueScene(list); }
void __fastcall Opaque(void* manager, void*) {
    if (active) { Context("opaque"); if(pipeline.MarkScene())pipeline.Background(); }
    opaqueScene(manager);
    if (active && structures && debrisPass!=segments && pipeline.Playable()) {
        // Falling walls belong to every pass that shows the solid scene, and
        // time moves once per frame.
        if (!debrisPass) {
            const auto now=Clock(); LARGE_INTEGER rate; QueryPerformanceFrequency(&rate);
            sdgo::graphics::TerrainKey key{};
            collapse.Attach(nativeRenderer,device,SampleTerrain(key)?&key:nullptr,InSpace());
            collapse.Advance(lastMoment?float(double(now-lastMoment)/double(rate.QuadPart)):0.f);
            lastMoment=now;
        }
        debrisPass=segments;
        collapse.Draw();
    }
    if (!active || searched || segments!=1) return;
    const float* sun=pipeline.Caster();
    if (!sun) return;
    searched=true;
    D3DMATRIX view{};
    if (FAILED(device->GetTransform(D3DTS_VIEW,&view))) return;
    hidden=true;
    casters.Submit(document?*document:nullptr,view,sun,opaqueScene);
    hidden=false;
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
    if (active && screen) world.End();
    TracePhase(screen ? "hud" : "lens");
    const auto before=Clock();
    if (active && screen && damage && !pipeline.Rendered()) { if (structures) battlefield.Strike(collapse.TakeStrikes()); battlefield.Frame(document?*document:nullptr); }
    if (active && screen && pipeline.BeforeUI() && traceFrames < 3) {
        host->Log(owner,SDGO_LOG_INFO,"lighting HUD boundary frame=%llu segments=%u screen=%dx%d depth=%d",
                  pipeline.Frames(),segments,width,height,pipeline.DepthAvailable());
        ++traceFrames;
    }
    if (active) shadingTicks+=Clock()-before;
    beginUi(renderer, width, height, screen);
}
void Finish() {
    if (!active) return;
    const auto t=Clock();
    world.End();
    pipeline.End();
    if (pipeline.Rendered()) ambience.Tick(pipeline.Sound()); else ambience.Stop();
    if(limit) {
        finishTicks+=Clock()-t;
        totalTicks+=Clock()-started;
        if(pipeline.Frames()%90==0) {
            LARGE_INTEGER freq; QueryPerformanceFrequency(&freq);
            const double factor=1000./freq.QuadPart/90.;
            host->Log(owner,SDGO_LOG_INFO,"render timing ms collect %.2f native %.2f shade %.2f release %.2f total %.2f",collectTicks*factor,gameTicks*factor,shadingTicks*factor,finishTicks*factor,totalTicks*factor);
            collectTicks=gameTicks=shadingTicks=finishTicks=totalTicks=0;
        }
    }
    if (limit && pipeline.Frames()%600 == 0)
        host->Log(owner,SDGO_LOG_INFO,"lighting present frame=%llu segments=%u processed=%llu skies=%llu",
                  pipeline.Frames(),segments,pipeline.Processed(),pipeline.Skies());
    const auto& a=pipeline.Sound();
    const int acoustics=int(a.rainfall>0)+2*int(a.submerged>0)+4*int(a.wind>0);
    if (limit && pipeline.Rendered() && (pipeline.Frames()%12==0 || acoustics!=lastAcoustics)) {
        lastAcoustics=acoustics;
        host->Log(owner,SDGO_LOG_INFO,"environment mix t=%llu rain=%.3f shore=%.3f wind=%.3f speed=%.3f submerged=%.3f",
            GetTickCount64(),a.rainfall,a.shore,a.wind,a.speed,a.submerged);
    }
    if (captured < limit && pipeline.Rendered() && pipeline.Processed() > lastFrame + (sweep ? 360 : interval)) {
        lastFrame = pipeline.Processed();
        if (sweep) pipeline.Capture(output/(L"before-lighting-"+std::to_wstring(captured+1)+L".png"),true);
        if (pipeline.Capture(output / (L"frame-" + std::to_wstring(captured+1) + L".png"))) {
            ++captured;
            auto s=pipeline.Survey();
            host->Log(owner,SDGO_LOG_INFO,"draw summary all=%u meshes=%u programmable=%u skipped=%u fx=%u lights=%u water=%u material=%u shadow=%u samples=%u/%u/%u reflections=%u/%u shelter=%u/%u refined=%u ready=%u memory=%uMiB parts=%u wounded=%u marks=%u offscreen=%u faded=%u skips=%u",
                s.submitted,s.meshes,s.actorShaders,s.skipped,s.effects,s.nearLights,s.waterPlanes,s.materialDraws,s.shadowDraws,s.surfaceSamples,s.shadowSamples,s.waterSamples,s.mirrorDraws,s.mirrorSamples,s.shelterDraws,s.shelterSamples,s.refined,s.materialsReady,s.materialMiB,s.unitParts,s.wounded,battlefield.Wounds(),s.offscreen,s.faded,s.shadowSkips);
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
    if (structures) battlefield.Dust(collapse.TakeDust());
    battlefield.Emit();
    active = false;
}
void Lost() {
    world.End();
    ambience.Stop();
    lastAcoustics=-1;
    pipeline.Lost();
    battlefield.Reset();
    collapse.Lost();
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
    interval = std::clamp(api->SettingInt(mod,"LightingCaptureInterval",145),30,3600);
    output = base / L"captures";
    ambience.Configure(base.parent_path().parent_path().parent_path(),api->SettingInt(mod,"EnvironmentVolume",60));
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
    char materials[24]{};
    api->SettingString(mod,"Materials","off",materials,sizeof(materials));
    options.materials.enabled = !std::strcmp(materials,"high");
    options.materials.trace = limit>0;
    options.materials.root = base/L"materials";
    options.materials.budget = size_t(std::clamp(api->SettingInt(mod,"MaterialMemory",384),64,1536))<<20;
    initial = options;
    char wounds[16]{};
    api->SettingString(mod,"BattleDamage","off",wounds,sizeof(wounds));
    if (options.materials.enabled) {
        // Units also use finer panels than the scenery, so parts are always read.
        damage = battlefield.Install(api,mod,limit>0,!std::strcmp(wounds,"on"));
        if (damage) pipeline.SetParts([](const float* matrix, bool visible) { return battlefield.Find(matrix,visible); });
        else api->Log(mod,SDGO_LOG_WARN,"battle damage unavailable on this client");
    }
    if (!casters.Install(api,mod)) api->Log(mod,SDGO_LOG_WARN,"shadows of objects outside the view unavailable on this client");
    char buildings[16]{};
    api->SettingString(mod,"BuildingCollapse","off",buildings,sizeof(buildings));
    const bool fall=!std::strcmp(buildings,"on");
    if (fall || (damage && !std::strcmp(wounds,"on"))) {
        structures = collapse.Install(api,mod,limit>0,&world,reinterpret_cast<Collapse::DrawQueue>(&DrawList),document,fall);
        if (!structures) api->Log(mod,SDGO_LOG_WARN,"collapsing buildings unavailable on this client");
    }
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
