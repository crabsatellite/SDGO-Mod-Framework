#include "pipeline.h"
#include <DirectXMath.h>
#include <d3dcompiler.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>

namespace sdgo::graphics {
namespace {
constexpr D3DFORMAT kIntz = static_cast<D3DFORMAT>(MAKEFOURCC('I','N','T','Z'));
using CompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
struct State {
    IDirect3DDevice9* device;
    Com<IDirect3DStateBlock9> block;
    Com<IDirect3DSurface9> depth;
    std::array<Com<IDirect3DSurface9>, 4> targets;
    D3DVIEWPORT9 viewport = {};
    bool valid = false;
    explicit State(IDirect3DDevice9* d) : device(d) {
        if (FAILED(d->CreateStateBlock(D3DSBT_ALL, &block)) || FAILED(block->Capture())) return;
        for (DWORD i = 0; i < targets.size(); ++i) d->GetRenderTarget(i, &targets[i]);
        d->GetDepthStencilSurface(&depth);
        valid = SUCCEEDED(d->GetViewport(&viewport)) && targets[0];
    }
    ~State() {
        if (!valid) return;
        for (DWORD i = 0; i < 16; ++i) device->SetTexture(i, nullptr);
        device->SetDepthStencilSurface(nullptr);
        // Clear secondary MRTs before changing RT0 dimensions.
        for (DWORD i = 1; i < targets.size(); ++i) device->SetRenderTarget(i, nullptr);
        device->SetRenderTarget(0, targets[0].Get());
        for (DWORD i = 1; i < targets.size(); ++i) if (targets[i]) device->SetRenderTarget(i, targets[i].Get());
        device->SetDepthStencilSurface(depth.Get());
        block->Apply();
        device->SetViewport(&viewport);
    }
};
bool Perspective(const D3DMATRIX& m) {
    return std::isfinite(m.m[0][0]) && std::isfinite(m.m[1][1]) && std::isfinite(m.m[2][2]) &&
        std::isfinite(m.m[3][2]) && std::abs(m.m[0][0]) > .001f && std::abs(m.m[1][1]) > .001f &&
        std::abs(m.m[3][3]) < .0001f && std::abs(m.m[2][3] - 1.f) < .001f && m.m[3][2] < 0.f;
}
bool LoadImage(IDirect3DDevice9* device, const std::filesystem::path& file, Com<IDirect3DTexture9>& texture) {
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Com<IWICImagingFactory> factory; Com<IWICBitmapDecoder> decoder; Com<IWICBitmapFrameDecode> frame;
    Com<IWICFormatConverter> converter;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        UINT w = 0, h = 0; D3DCAPS9 caps = {};
        device->GetDeviceCaps(&caps);
        if (SUCCEEDED(converter->GetSize(&w, &h)) && w && h && w <= 8192 && h <= 8192 && w <= caps.MaxTextureWidth && h <= caps.MaxTextureHeight &&
            SUCCEEDED(device->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr))) {
            D3DLOCKED_RECT locked = {};
            if (SUCCEEDED(texture->LockRect(0, &locked, nullptr, 0))) {
                ok = SUCCEEDED(converter->CopyPixels(nullptr, static_cast<UINT>(locked.Pitch), static_cast<UINT>(locked.Pitch) * h, static_cast<BYTE*>(locked.pBits)));
                texture->UnlockRect(0);
            }
        }
    }
    converter.Reset(); frame.Reset(); decoder.Reset(); factory.Reset();
    if (SUCCEEDED(apartment)) CoUninitialize();
    if (!ok) texture.Reset();
    return ok;
}
}
Pipeline::~Pipeline() { Lost(); if (compiler_) FreeLibrary(compiler_); }
bool Pipeline::Configure(Pack pack, Options options, Logger log) {
    Lost(); pack_ = std::move(pack); options_ = options; log_ = std::move(log);
    std::copy_n(pack_.sun,3,sun_);
    conditions_ = Classify(0,false,options.hour,options.weather);
    state_=pack_.directory.parent_path().parent_path().parent_path().parent_path()/L"local-state/lighting";
    index_.Load(state_/L"environment.bin");
    if (log_) log_("local scene entries="+std::to_string(index_.Size()));
    configured_ = true; failed_ = false; start_ = GetTickCount64(); return true;
}
void Pipeline::RestoreDepth() {
    if (device_ && depthAttached_) {
        Com<IDirect3DSurface9> current;
        device_->GetDepthStencilSurface(&current);
        if (current && (current.Get() == depthSurface_.Get() || current.Get() == paddedSurface_.Get()))
            device_->SetDepthStencilSurface(originalDepth_.Get());
    }
    depthAttached_ = false; originalDepth_.Reset();
}
void Pipeline::Lost() {
    RestoreDepth();
    world_.Reset(); terrain_=nullptr; lastTick_=0; sound_={};hasCamera_=false;
    climate_.Reset();key_.Reset();ground_={};observed_=0;steadyLamps_.Clear();
    profile_={};current_={};seed_=0;elapsed_=0;customImage_=0;diagnostic_=false;skyAttempted_=false;
    paddedSurface_.Reset(); paddedDepth_.Reset(); paddedWidth_ = paddedHeight_ = 0; padded_ = false;
    shaders_.clear(); targets_.clear(); scene_ = {}; history_={}; meter_={}; temporalReady_=false; wetness_=0;
    skyFront_={};skyBack_={};skyFrame_=0;compositeSky_.Reset();
    hemisphere_={};probeFrame_=0;
    noise_.Reset(); sky_.Reset(); skyTexture_.Reset(); depthSurface_.Reset(); depth_.Reset(); black_.Reset();
    initialized_ = false; opaqueSeen_ = false; sceneSeen_ = false; processedFrame_ = false; projectionValid_ = false; depthValid_ = false;
    width_ = height_ = 0; device_ = nullptr;
}
bool Pipeline::Compile(const std::filesystem::path& file, const char* entry, Com<IDirect3DPixelShader9>& shader) {
    std::error_code ec;
    if (std::filesystem::file_size(file, ec) > 1024 * 1024 || ec) return false;
    std::ifstream stream(file, std::ios::binary);
    if (!stream) return false;
    const std::string source((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    const auto compile = reinterpret_cast<CompileFn>(GetProcAddress(compiler_, "D3DCompile"));
    if (!compile) return false;
    Com<ID3DBlob> code, diagnostics;
    const HRESULT result = compile(source.data(), source.size(), file.filename().string().c_str(), nullptr, nullptr,
        entry, "ps_3_0", D3DCOMPILE_OPTIMIZATION_LEVEL1 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &diagnostics);
    if (FAILED(result)) {
        if (log_) log_("shader compile failed: " + file.filename().string() + ": " +
            (diagnostics ? std::string(static_cast<const char*>(diagnostics->GetBufferPointer()), diagnostics->GetBufferSize()) : std::to_string(result)));
        return false;
    }
    return SUCCEEDED(device_->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()), &shader));
}
bool Pipeline::MakeTarget(Target& target, UINT width, UINT height, D3DFORMAT format) {
    D3DSURFACE_DESC desc = {}; Com<IDirect3DSurface9> back;
    if (FAILED(device_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || FAILED(back->GetDesc(&desc))) return false;
    target.width = width; target.height = height;
    target.texture.Reset(); target.surface.Reset();
    return SUCCEEDED(device_->CreateTexture(width, height, 1, D3DUSAGE_RENDERTARGET, format == D3DFMT_UNKNOWN ? desc.Format : format, D3DPOOL_DEFAULT, &target.texture, nullptr)) &&
        SUCCEEDED(target.texture->GetSurfaceLevel(0, &target.surface));
}
bool Pipeline::EffectsTargets(UINT w,UINT h) {
    temporalReady_=false;
    for(size_t i=0;i+1<pack_.passes.size();++i) {
        const auto& pass=pack_.passes[i];
        const bool metering=pass.name=="meter";
        UINT x=metering?1:std::max(1U,w*pass.scale/100);
        UINT y=metering?1:std::max(1U,h*pass.scale/100);
        if(pass.name=="sky_irradiance") { x=3; y=2; }
        auto format=(pass.name=="occlusion" || pass.name=="grade")?D3DFMT_A8R8G8B8:D3DFMT_A16B16G16R16F;
        if(!MakeTarget(targets_[i],x,y,format))return false;
        if(metering && !MakeTarget(meter_,x,y,format))return false;
        if(pass.name=="temporal" && !MakeTarget(history_,x,y,format))return false;
    }
    return true;
}
static DirectX::XMMATRIX Matrix(const D3DMATRIX& m) {
    DirectX::XMFLOAT4X4 tmp;std::memcpy(&tmp,&m,sizeof(tmp));return DirectX::XMLoadFloat4x4(&tmp);
}
bool Pipeline::Initialize() {
    if (initialized_) return true;
    if (!configured_ || failed_ || !device_) return false;
    auto fail = [&](const char* message) { failed_ = true; if (log_) log_(message); return false; };
    D3DCAPS9 caps = {}; device_->GetDeviceCaps(&caps);
    if (caps.PixelShaderVersion < D3DPS_VERSION(3, 0)) return fail("Shader Model 3.0 unavailable; original graphics retained");
    if (!compiler_) {
        wchar_t system[MAX_PATH] = {};
        const UINT length = GetSystemDirectoryW(system, MAX_PATH);
        if (!length || length >= MAX_PATH - 24) return fail("system shader compiler path unavailable");
        compiler_ = LoadLibraryExW((std::wstring(system) + L"\\d3dcompiler_47.dll").c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
    if (!compiler_) return fail("Windows d3dcompiler_47.dll unavailable; original graphics retained");
    if (!pack_.sky.empty() && !Compile(pack_.sky, "main", sky_)) return fail("sky compilation failed; original graphics retained");
    if(sky_ && pack_.directory.filename()==L"cinematic-high" && pack_.skyTexture.empty()) {
        if(!Compile(pack_.sky,"Composite",compositeSky_)||
            !MakeTarget(skyFront_,std::max(1u,width_/2),std::max(1u,height_/2),D3DFMT_A16B16G16R16F)||
            !MakeTarget(skyBack_,skyFront_.width,skyFront_.height,D3DFMT_A16B16G16R16F)||
            !MakeTarget(hemisphere_,448,448,D3DFMT_A16B16G16R16F))
            return fail("volumetric sky buffers unavailable");
    }
    shaders_.resize(pack_.passes.size()); targets_.resize(pack_.passes.size());
    if (!MakeTarget(scene_, width_, height_)) return fail("scene texture allocation failed; original graphics retained");
    for (size_t i = 0; i < pack_.passes.size(); ++i) {
        if (!Compile(pack_.passes[i].shader, pack_.passes[i].entry.c_str(), shaders_[i])) return fail("pack compilation failed; original graphics retained");
    }
    if(!EffectsTargets(width_,height_))return fail("HDR effect texture allocation failed; original graphics retained");
    if (FAILED(device_->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &black_, nullptr))) return fail("fallback texture allocation failed");
    D3DLOCKED_RECT black = {};
    if (FAILED(black_->LockRect(0, &black, nullptr, 0))) return fail("fallback texture initialization failed");
    *static_cast<DWORD*>(black.pBits) = 0; black_->UnlockRect(0);
    if (!pack_.skyTexture.empty() && !LoadImage(device_, pack_.skyTexture, skyTexture_)) return fail("sky image decoding failed; original graphics retained");
    // Two decorrelated noise channels, with the next slice at (+37,+17).
    // The sampler wraps in both axes. No external sky or noise assets.
    if (FAILED(device_->CreateTexture(256,256,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&noise_,nullptr)))
        return fail("cloud texture unavailable");
    D3DLOCKED_RECT lock{};
    if (FAILED(noise_->LockRect(0,&lock,nullptr,0))) return fail("noise upload failed");
    auto hash = [](unsigned x, unsigned y) {
        unsigned v = (x & 255) + 256u*(y & 255) + 12345u;
        v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; v ^= v >> 16;
        return v;
    };
    for (unsigned y=0;y<256;++y) {
        auto* row = reinterpret_cast<DWORD*>(static_cast<BYTE*>(lock.pBits)+y*lock.Pitch);
        for (unsigned x=0;x<256;++x) {
            const unsigned a=hash(x,y), b=hash(x+37,y+17);
            row[x] = (a & 0xff0000ff) | ((a & 255)<<16) | ((b & 255)<<8);
        }
    }
    noise_->UnlockRect(0);
    if (options_.depth && SUCCEEDED(device_->CreateTexture(width_,height_,1,D3DUSAGE_DEPTHSTENCIL,
            kIntz,D3DPOOL_DEFAULT,&depth_,nullptr)))
        depth_->GetSurfaceLevel(0,&depthSurface_);
    if(!world_.Create(device_,compiler_,pack_.directory,width_,height_,log_,options_.materials) && log_)
        log_("geometry pass unsupported; retaining native scene and depth effects");
    initialized_ = true;
    if (log_) log_("pack ready: " + std::to_string(width_) + "x" + std::to_string(height_) + ", passes=" + std::to_string(shaders_.size()) +
        ", readable-depth=" + (depthSurface_ ? "yes" : "no (depth effects disabled)") + ", sky=" + (sky_ ? "yes" : "no"));
    return true;
}
void Pipeline::Begin(IDirect3DDevice9* device) {
    RestoreDepth();
    opaqueSeen_ = false; sceneSeen_ = false; processedFrame_ = false; projectionValid_ = false; depthValid_ = false; ++frames_;
    Com<IDirect3DSurface9> back; D3DSURFACE_DESC desc = {};
    if (!device || FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || FAILED(back->GetDesc(&desc))) return;
    if (device_ != device || width_ != desc.Width || height_ != desc.Height) { Lost(); failed_ = false; }
    device_ = device; width_ = desc.Width; height_ = desc.Height;
    if (!Initialize()) return;
    world_.Begin();
    const auto now=GetTickCount64();
    dt_=lastTick_?std::clamp((now-lastTick_)*.001f,.001f,.1f):.016f;
    lastTick_=now;
    if(!seed_){seed_=MixSeed(DWORD(now)^GetCurrentProcessId())|1u;}
    if(terrain_ && processed_)elapsed_+=dt_;
    // Some paths clear before BeginScene. Initialize only our own surface.
    if (AttachDepth() && FAILED(device_->Clear(0,nullptr,D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,0,1.f,0)))
        RestoreDepth();
}
bool Pipeline::AttachDepth() {
    if (!initialized_ || !depthSurface_ || !device_ || processedFrame_) return false;
    Com<IDirect3DSurface9> current, rt;
    D3DSURFACE_DESC ds{}, color{};
    if (FAILED(device_->GetDepthStencilSurface(&current)) || !current ||
        current.Get()==depthSurface_.Get() || current.Get()==paddedSurface_.Get() ||
        FAILED(current->GetDesc(&ds)) || ds.MultiSampleType!=D3DMULTISAMPLE_NONE ||
        FAILED(device_->GetRenderTarget(0,&rt)) || FAILED(rt->GetDesc(&color)) ||
        color.MultiSampleType!=D3DMULTISAMPLE_NONE ||
        color.Width<width_ || color.Height<height_ ||
        color.Width>2*width_ || color.Height>2*height_ ||
        ds.Width<color.Width || ds.Height<color.Height) return false;
    const bool padded = color.Width!=width_ || color.Height!=height_;
    RestoreDepth();
    if (padded && (paddedWidth_!=color.Width || paddedHeight_!=color.Height)) {
        paddedDepth_.Reset(); paddedSurface_.Reset();
        paddedWidth_=color.Width; paddedHeight_=color.Height;
        if (SUCCEEDED(device_->CreateTexture(paddedWidth_,paddedHeight_,1,D3DUSAGE_DEPTHSTENCIL,
                kIntz,D3DPOOL_DEFAULT,&paddedDepth_,nullptr))) paddedDepth_->GetSurfaceLevel(0,&paddedSurface_);
    }
    auto* replacement=padded?paddedSurface_.Get():depthSurface_.Get();
    if (!replacement || FAILED(device_->SetDepthStencilSurface(replacement))) return false;
    originalDepth_=current;
    padded_=padded;
    depthAttached_=true;
    return true;
}
void Pipeline::Observe(bool space,const TerrainKey* terrain) {
    if (!device_ || !initialized_ || processedFrame_) return;
    DWORD fog = 0;
    device_->GetRenderState(D3DRS_FOGCOLOR, &fog);
    // Effects and single objects change the fog and the key light for a
    // moment. The hour, the weather and every shadow would jump with them.
    const auto moment=GetTickCount64();
    const float elapsed=observed_?std::min((moment-observed_)*.001f,.1f):0.f;
    observed_=moment;
    if(terrain && (terrain->width!=ground_.width || terrain->height!=ground_.height || terrain->dx!=ground_.dx ||
        terrain->dz!=ground_.dz || std::memcmp(terrain->heights,ground_.heights,sizeof(ground_.heights)))) {
        ground_=*terrain;climate_.Reset();key_.Reset();
    }
    // Space or ground is a property of the map, so a change is a new scene.
    if(space!=inSpace_) { inSpace_=space;climate_.Reset();key_.Reset(); }
    fog=climate_.Update(fog,elapsed,.6f,[&](DWORD a,DWORD b) {
        const auto x=Classify(a,space,options_.hour,options_.weather),y=Classify(b,space,options_.hour,options_.weather);
        return x.hour==y.hour && x.weather==y.weather;
    });
    conditions_ = Classify(fog, space, options_.hour, options_.weather);
    lampCount_ = 0;
    for (DWORD i=0;i<8;++i) {
        D3DLIGHT9 light{};
        if (FAILED(device_->GetLight(i,&light))) continue;
        if (light.Type == D3DLIGHT_DIRECTIONAL && i == 0) {
            light.Direction=key_.Update(light.Direction,elapsed,.6f,[](const D3DVECTOR& a,const D3DVECTOR& b) {
                const float n=std::sqrt((a.x*a.x+a.y*a.y+a.z*a.z)*(b.x*b.x+b.y*b.y+b.z*b.z));
                return n>1e-6f && a.x*b.x+a.y*b.y+a.z*b.z>n*.99995f;
            });
            const auto match=terrain?index_.Find(*terrain,fog,light):nullptr;
            if (match!=terrain_ && match && log_)
                log_("terrain selected: lights="+std::to_string(match->lamps.size())+" water="+std::to_string(match->water.size())+" weather="+std::to_string(match->weather));
            if (match) {
                if(match!=terrain_){
                    elapsed_=0;temporalReady_=false;probeFrame_=skyFrame_=0;
                    const auto& rule=match->profile;
                    if(log_)log_("environment map="+std::to_string(rule.number)+" zone="+std::to_string(rule.zone)+
                        " sky="+std::to_string(rule.sky)+" weather="+std::to_string(rule.weather)+
                        " dynamic="+std::to_string(rule.dynamic)+" chance="+std::to_string(rule.chance));
                }
                terrain_=match;
                if (match->hasGround) world_.Terrain(*terrain);
            }
            if(terrain_){
                profile_=terrain_->profile;
                if(terrain_->weather==4 && !profile_.zone){profile_.zone=unsigned(Zone::Polar);profile_.flags|=8;}
                current_=Evaluate(profile_,fog,space,options_.hour,options_.weather,seed_,elapsed_,diagnostic_);
                conditions_=current_.air;
                SelectPanorama();
            }else{
                Profile fallback{};
                fallback.chance=0;
                current_=Evaluate(fallback,fog,space,options_.hour,options_.weather,seed_,elapsed_,diagnostic_);
                conditions_=current_.air;
            }
            const float sign=light.Direction.y<0.f?-1.f:1.f;
            const float x=light.Direction.x*sign, z=light.Direction.z*sign;
            const float len=std::sqrt(x*x+z*z);
            float y=std::clamp(std::abs(light.Direction.y),.15f,.93f);
            if (conditions_.hour == Hour::Dawn || conditions_.hour == Hour::Dusk) y=.19f;
            else if (conditions_.hour == Hour::Night) y=.40f;
            if (len > .001f && std::isfinite(len) && std::isfinite(y)) {
                const float scale=std::sqrt(1-y*y)/len;
                sun_[0]=x*scale; sun_[1]=y; sun_[2]=z*scale;
            }
        } else if (light.Type == D3DLIGHT_POINT && lampCount_<7 && light.Range>0 && std::isfinite(light.Range)) {
            BOOL enabled=FALSE;
            if (SUCCEEDED(device_->GetLightEnable(i,&enabled)) && enabled) lamps_[lampCount_++]=light;
        }
    }
}
void Pipeline::BeforeDepthClear() {
    // A post-effect clear starts a different pass. Preserve completed world
    // depth instead of erasing it when the native renderer clears its scratch RT.
    if (opaqueSeen_ && depthValid_) {
        RestoreDepth();
    } else {
        depthValid_ = false;
        AttachDepth();
    }
}
bool Pipeline::MarkScene(bool sky) {
    if (!initialized_ || processedFrame_ || !device_) return false;
    D3DMATRIX projection = {}, view = {}; D3DVIEWPORT9 viewport = {};
    Com<IDirect3DSurface9> rt, ds; D3DSURFACE_DESC desc = {};
    if (FAILED(device_->GetRenderTarget(0, &rt)) || FAILED(rt->GetDesc(&desc)) ||
        FAILED(device_->GetViewport(&viewport))) return false;
    if(viewport.X || viewport.Y || viewport.Width < 64 || viewport.Height < 64 || desc.Width < viewport.Width || desc.Height < viewport.Height) {
        if(log_ && !(diagnostics_&4u)) {diagnostics_|=4u;log_("scene target="+std::to_string(desc.Width)+"x"+std::to_string(desc.Height)+" viewport="+std::to_string(viewport.X)+","+std::to_string(viewport.Y)+","+std::to_string(viewport.Width)+"x"+std::to_string(viewport.Height)+" display="+std::to_string(width_)+"x"+std::to_string(height_));}
        return false;
    }
    if (SUCCEEDED(device_->GetTransform(D3DTS_PROJECTION, &projection)) && Perspective(projection) && SUCCEEDED(device_->GetTransform(D3DTS_VIEW, &view))) {
        // Native terrain uses two frusta. The distant backdrop starts
        // at 1000 world units and is cleared before the playable pass
        // (near plane 100). Retain the latter across post-processing.
        const float nearPlane = -projection.m[3][2]/projection.m[2][2];
        const bool playable = !sky && nearPlane>0.f && nearPlane<=200.f;
        if (playable) opaqueSeen_=true;
        projection_ = projection; view_ = view; projectionValid_ = true; sceneSeen_ = true;
        device_->GetDepthStencilSurface(&ds);
        const bool usable = ds && depthAttached_ && (ds.Get()==depthSurface_.Get() || ds.Get()==paddedSurface_.Get());
        if (playable) {
            depthValid_=usable;
            if (usable) padded_=ds.Get()==paddedSurface_.Get();
        }
        if (playable && log_ && !(diagnostics_&16u)) {
            diagnostics_|=16u;
            D3DSURFACE_DESC surface{};
            if (ds) ds->GetDesc(&surface);
            log_("world RT "+std::to_string(desc.Width)+"x"+std::to_string(desc.Height)+
                " DS "+std::to_string(surface.Width)+"x"+std::to_string(surface.Height)+
                " sampled="+std::to_string(usable));
        }
        return true;
    }
    if(log_ && !(diagnostics_&8u)) {diagnostics_|=8u;log_("scene projection unavailable/perspective mismatch: m11="+std::to_string(projection.m[0][0])+" m22="+std::to_string(projection.m[1][1])+" m33="+std::to_string(projection.m[2][2])+" m34="+std::to_string(projection.m[2][3])+" m43="+std::to_string(projection.m[3][2])+" m44="+std::to_string(projection.m[3][3]));}
    return false;
}
void Pipeline::Constants(UINT width, UINT height, UINT inputWidth, UINT inputHeight) {
    float c[31][4] = {};
    c[0][0] = 1.f / width; c[0][1] = 1.f / height; c[0][2] = static_cast<float>(width); c[0][3] = static_cast<float>(height);
    Com<IDirect3DSurface9> currentDepth; device_->GetDepthStencilSurface(&currentDepth);
    c[1][0] = static_cast<float>((GetTickCount64() - start_) % 3600000) * .001f;
    c[1][1] = static_cast<float>(frames_ % 65536); c[1][2] = depthValid_ ? 1.f : 0.f; c[1][3] = static_cast<float>(width_) / height_;
    c[2][0] = projection_.m[2][2]; c[2][1] = projection_.m[3][2]; c[2][2] = 1.f / projection_.m[0][0]; c[2][3] = 1.f / projection_.m[1][1];
    c[3][0] = pack_.exposure; c[3][1] = pack_.bloom; c[3][2] = pack_.ao; c[3][3] = pack_.sharpness;
    c[4][0] = pack_.saturation; c[4][1] = pack_.contrast; c[4][2] = options_.intensity; c[4][3] = pack_.fog;
    c[5][0] = 1.f / inputWidth; c[5][1] = 1.f / inputHeight; c[5][2] = static_cast<float>(inputWidth); c[5][3] = static_cast<float>(inputHeight);
    for (int i = 0; i < 3; ++i) c[6][i] = sun_[i];
    c[6][3] = std::clamp(conditions_.cover*profile_.clouds,0.f,1.f); c[7][0] = pack_.cloudSpeed*profile_.speed; c[7][1] = pack_.skyExposure; c[7][2] = skyTexture_ ? 1.f : 0.f;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) c[8+i][j] = view_.m[j][i];
    float sunView[3] = {};
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) sunView[i] += sun_[j] * c[8+i][j];
    if (sunView[2] > .05f) {
        c[11][0] = .5f + .5f * sunView[0] / (sunView[2] * c[2][2]);
        c[11][1] = .5f - .5f * sunView[1] / (sunView[2] * c[2][3]);
        c[11][2] = c[11][0] > -.2f && c[11][0] < 1.2f && c[11][1] > -.2f && c[11][1] < 1.2f ? 1.f : 0.f;
    }
    c[12][0] = pack_.aoRadius;
    c[12][1] = std::max(0.000001f, std::abs((1.f - c[2][0]) / c[2][1]));
    c[13][0] = float(conditions_.hour);
    c[13][1] = float(conditions_.weather);
    c[13][2] = conditions_.space ? 1.f : 0.f;
    c[13][3] = conditions_.haze;
    std::copy_n(conditions_.fog,3,c[14]);
    c[14][3] = float(lampCount_);
    for (int j=0;j<3;++j)
        for (int k=0;k<3;++k) c[15][j] += sun_[k]*view_.m[k][j];
    c[15][3] = current_.customPrecipitation ? 1.f : 0.f;
    c[30][0] = options_.hour == Hour::Auto ? 0.f : 1.f;
    for (int l=0;l<lampCount_;++l) {
        const auto& lamp=lamps_[l];
        for (int j=0;j<3;++j) c[16+2*l][j] = lamp.Position.x*view_.m[0][j] +
            lamp.Position.y*view_.m[1][j] + lamp.Position.z*view_.m[2][j] + view_.m[3][j];
        c[16+2*l][3] = 1.f/lamp.Range;
        c[17+2*l][0] = lamp.Diffuse.r; c[17+2*l][1] = lamp.Diffuse.g; c[17+2*l][2] = lamp.Diffuse.b;
    }
    c[30][1] = padded_ ? float(width_)/paddedWidth_ : 1.f;
    c[30][2] = padded_ ? float(height_)/paddedHeight_ : 1.f;
    device_->SetPixelShaderConstantF(0,c[0],31);
    const float controls[][4]={{profile_.sun,profile_.ambient,profile_.height,float(profile_.shadows)},
        {profile_.reflection,profile_.waves,profile_.wet,profile_.clouds},
        {current_.rain,current_.snow,current_.dust,current_.wind}};
    device_->SetPixelShaderConstantF(91,controls[0],3);
}
HRESULT Pipeline::Quad(IDirect3DPixelShader9* shader, UINT width, UINT height, float z) {
    struct Vertex { float x, y, z, rhw, u, v; };
    const float w = static_cast<float>(width) - .5f, h = static_cast<float>(height) - .5f;
    const Vertex vertices[] = {{-.5f,-.5f,z,1,0,0},{w,-.5f,z,1,1,0},{-.5f,h,z,1,0,1},{w,h,z,1,1,1}};
    const D3DVIEWPORT9 viewport = {0,0,width,height,0,1};
    device_->SetViewport(&viewport);
    device_->SetVertexShader(nullptr); device_->SetPixelShader(shader);
    device_->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    device_->SetRenderState(D3DRS_ZENABLE, z > 0.f ? D3DZB_TRUE : D3DZB_FALSE);
    device_->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    device_->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device_->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); device_->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device_->SetRenderState(D3DRS_STENCILENABLE, FALSE); device_->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    device_->SetRenderState(D3DRS_FOGENABLE, FALSE); device_->SetRenderState(D3DRS_LIGHTING, FALSE);
    device_->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); device_->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device_->SetRenderState(D3DRS_COLORWRITEENABLE, 15); device_->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    device_->SetRenderState(D3DRS_CLIPPLANEENABLE, 0); device_->SetRenderState(D3DRS_DEPTHBIAS, 0); device_->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
    for (DWORD i = 0; i < 5; ++i) {
        device_->SetSamplerState(i, D3DSAMP_MINFILTER, i == 2 ? D3DTEXF_POINT : D3DTEXF_LINEAR);
        device_->SetSamplerState(i, D3DSAMP_MAGFILTER, i == 2 ? D3DTEXF_POINT : D3DTEXF_LINEAR);
        device_->SetSamplerState(i, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        device_->SetSamplerState(i, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); device_->SetSamplerState(i, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        device_->SetSamplerState(i, D3DSAMP_SRGBTEXTURE, FALSE);
    }
    if (shader==sky_.Get()) {
        device_->SetSamplerState(1,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP);
        device_->SetSamplerState(1,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP);
    }
    if (z > 0.f && skyTexture_) device_->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
    return device_->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(Vertex));
}
void Pipeline::SelectPanorama() {
    if(!pack_.skyTexture.empty())return;
    const UINT source=profile_.sky==unsigned(SkyMode::Custom)?(profile_.flags&3):0;
    if(source==customImage_)return;
    skyTexture_.Reset();customImage_=source;probeFrame_=skyFrame_=0;
    if(!source)return;
    auto path=source==1 ? state_/L"sky.png" : pack_.directory.parent_path().parent_path()/L"sky.png";
    DWORD attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES || (attr&FILE_ATTRIBUTE_REPARSE_POINT) || !LoadImage(device_,path,skyTexture_)){
        if(log_)log_("panorama unavailable; using procedural sky");
    }else if(log_)log_("panorama loaded, layer="+std::to_string(source));
}

void Pipeline::Background() {
    // Some terrains skip the native sky call entirely. Render at the
    // opaque stage, depth-tested behind any existing backdrop geometry.
    if(!terrain_ || !profile_.MissingSky() || !profile_.CanSky() || conditions_.space ||
       skyFrame_==frames_ || !projectionValid_ || !opaqueSeen_)return;
    if(Sky() && !skyAttempted_){
        skyAttempted_=true;
        if(log_)log_("independent sky drew on map "+std::to_string(profile_.number));
    }
}

bool Pipeline::Sky() {
    if (!MarkScene(true)) return false;
    if (conditions_.space || !profile_.CanSky()) return false;
    if(skyFrame_ && skyFrame_==frames_)return true;
    if (!initialized_ || !options_.sky || !sky_ || !projectionValid_ || processedFrame_) return false;
    State saved(device_); if (!saved.valid || !saved.depth) return false;
    for (DWORD i = 1; i < 4; ++i) device_->SetRenderTarget(i, nullptr);
    const UINT skyWidth=saved.viewport.Width, skyHeight=saved.viewport.Height;
    Constants(skyWidth, skyHeight, skyWidth, skyHeight);
    device_->SetTexture(0, skyTexture_ ? skyTexture_.Get() : black_.Get());
    for (DWORD i = 1; i < 5; ++i) device_->SetTexture(i, nullptr);
    device_->SetTexture(1,noise_.Get());
    if(compositeSky_){
        using namespace DirectX;
        const bool reuse=skyFrame_+1==frames_ && skyFrame_ && skyHour_==conditions_.hour && skyWeather_==conditions_.weather;
        XMFLOAT4X4 prev;
        XMStoreFloat4x4(&prev,reuse?XMMatrixInverse(nullptr,Matrix(view_))*Matrix(skyView_)*Matrix(skyProjection_):XMMatrixIdentity());
        device_->SetPixelShaderConstantF(80,&prev._11,4);
        float params[]={reuse?1.f:0.f,dt_,0,0};device_->SetPixelShaderConstantF(84,params,1);
        if(FAILED(device_->SetDepthStencilSurface(nullptr)) ||
           FAILED(device_->SetRenderTarget(0,skyFront_.surface.Get())))return false;
        Constants(skyFront_.width,skyFront_.height,skyWidth,skyHeight);
        device_->SetTexture(3,reuse?skyBack_.texture.Get():black_.Get());
        if(FAILED(Quad(sky_.Get(),skyFront_.width,skyFront_.height)) ||
            FAILED(device_->SetRenderTarget(0,saved.targets[0].Get())) ||
            FAILED(device_->SetDepthStencilSurface(saved.depth.Get())))return false;
        skyView_=view_;skyProjection_=projection_;skyFrame_=frames_;
        skyHour_=conditions_.hour;skyWeather_=conditions_.weather;
        std::swap(skyFront_,skyBack_);
        device_->SetTexture(0,skyBack_.texture.Get());
        device_->SetTexture(3,nullptr);
    }
    const HRESULT result = Quad(compositeSky_?compositeSky_.Get():sky_.Get(), skyWidth, skyHeight, .9999999f);
    if (SUCCEEDED(result)) ++skies_;
    return SUCCEEDED(result);
}
Target* Pipeline::Resolve(const std::string& reference, size_t before) {
    if (reference == "scene" || (reference == "previous" && before == 0)) return &scene_;
    if (reference == "previous") return &targets_[before - 1];
    for (size_t i = 0; i < before; ++i) if (pack_.passes[i].name == reference) return &targets_[i];
    return nullptr;
}
bool Pipeline::BeforeUI() {
    if (!initialized_ || failed_ || !sceneSeen_ || processedFrame_ || shaders_.empty()) {
        if(skies_ && log_ && !(diagnostics_&1u)) {
            diagnostics_|=1u;
            log_("UI stage skipped: ready="+std::to_string(initialized_)+" failed="+std::to_string(failed_)+" scene="+std::to_string(sceneSeen_)+" processed="+std::to_string(processedFrame_));
        }
        return false;
    }
    Com<IDirect3DSurface9> rt, back, currentDepth;
    device_->GetRenderTarget(0, &rt); device_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
    D3DSURFACE_DESC color = {}, snapshot = {};
    D3DVIEWPORT9 viewport = {};
    if(!rt || FAILED(rt->GetDesc(&color)) || FAILED(device_->GetViewport(&viewport)) ||
        viewport.X || viewport.Y || viewport.Width < 64 || viewport.Height < 64 || color.Width < viewport.Width || color.Height < viewport.Height) {
        if(log_ && !(diagnostics_&2u)) {diagnostics_|=2u;log_("UI stage uses a partial target/viewport; effects postponed");}
        return false;
    }
    // Native post effects may keep a full-resolution offscreen target bound
    // through the HUD phase. Process that target in place, preserving its format.
    scene_.surface->GetDesc(&snapshot);
    const UINT outputWidth=viewport.Width, outputHeight=viewport.Height;
    if(snapshot.Format != color.Format || scene_.width!=outputWidth || scene_.height!=outputHeight) {
        if(!MakeTarget(scene_,outputWidth,outputHeight,color.Format)) return false;
        if(!EffectsTargets(outputWidth,outputHeight))return false;
    }
    device_->GetDepthStencilSurface(&currentDepth);
    const bool readable = Readable();
    State saved(device_); if (!saved.valid) return false;
    // D3D9 forbids StretchRect inside a BeginScene/EndScene pair. Close/reopen the
    // native scene before any sprite batch begins; the engine still ends one active scene.
    if (FAILED(device_->EndScene())) return false;
    const RECT sceneRect={0,0,static_cast<LONG>(outputWidth),static_cast<LONG>(outputHeight)};
    const HRESULT copy = device_->StretchRect(rt.Get(), &sceneRect, scene_.surface.Get(), nullptr, D3DTEXF_NONE);
    const HRESULT begin = device_->BeginScene();
    if (FAILED(copy) || FAILED(begin)) { if (log_) log_("scene snapshot failed; effects skipped"); return false; }
    device_->SetDepthStencilSurface(nullptr);
    for (DWORD i = 1; i < 4; ++i) device_->SetRenderTarget(i, nullptr);
    WorldFrame frame;
    frame.view=view_;frame.projection=projection_;frame.space=conditions_.space;frame.night=conditions_.hour==Hour::Night;
    std::copy_n(sun_,3,frame.sun);frame.dt=dt_;
    frame.seconds=float((GetTickCount64()-start_)%3600000)*.001f;
    frame.rain=current_.rain;
    frame.snow=current_.snow>.01f;
    frame.castShadows=profile_.shadows!=0;
    // The game enables lamps object by object, so the set changes at random.
    seenLamps_.clear();
    for(int i=0;i<lampCount_;++i) {
        const auto& m=lamps_[i];
        seenLamps_.push_back({{m.Position.x,m.Position.y,m.Position.z},m.Range,{m.Diffuse.r,m.Diffuse.g,m.Diffuse.b},1.f});
    }
    steadyLamps_.Update(seenLamps_,dt_);
    lampCount_=0;
    for(const auto& t:steadyLamps_.Tracks()) {
        if(lampCount_==7)break;
        auto& m=lamps_[lampCount_++];m={};
        m.Position={t.light.xyz[0],t.light.xyz[1],t.light.xyz[2]};m.Range=t.light.radius;
        m.Diffuse={t.light.rgb[0]*t.level,t.light.rgb[1]*t.level,t.light.rgb[2]*t.level,1};
    }
    lights_.clear();
    if(terrain_){frame.water=&terrain_->water;lights_=terrain_->lamps;}
    for(int i=0;i<lampCount_;++i){
        const auto& m=lamps_[i];
        lights_.push_back({{m.Position.x,m.Position.y,m.Position.z},m.Range,{m.Diffuse.r,m.Diffuse.g,m.Diffuse.b},1.f});
    }
    frame.lamps=&lights_;
    wetness_+=std::clamp(frame.rain-wetness_,-dt_*.21f,dt_*.65f);
    if (frame.space)wetness_=0;
    frame.wetness=wetness_;
    using namespace DirectX;
    XMFLOAT4X4 inverse;
    XMStoreFloat4x4(&inverse,XMMatrixInverse(nullptr,Matrix(view_)));
    const float cx=inverse._41,cy=inverse._42,cz=inverse._43;
    const float shift=std::hypot(cx-lastCamera_[0],cz-lastCamera_[2]);
    float speed=hasCamera_ && shift<500.f?std::clamp(shift/(dt_*1650.f),0.f,1.f):0.f;
    if(!hasCamera_ || shift>500.f || std::abs(cy-lastCamera_[1])>500.f)temporalReady_=false;
    hasCamera_=true;
    lastCamera_[0]=cx;lastCamera_[1]=cy;lastCamera_[2]=cz;
    float shore=0,submerged=0,immersion=0;
    if(frame.water && !frame.space) for(const auto& water:*frame.water) {
        const float dx=cx-water.x,dz=cz-water.z;
        const float x=std::max(0.f,std::abs(dx*water.dirZ-dz*water.dirX)-water.extentX);
        const float z=std::max(0.f,std::abs(dx*water.dirX+dz*water.dirZ)-water.extentZ);
        if(x==0 && z==0 && cy<water.level-1) {
            submerged=1;
            immersion=std::max(immersion,water.level-cy);
        }
        const float distance=std::hypot(x,z)+std::abs(cy-water.level)*.68f;
        shore=std::max(shore,1.f-std::min(1.f,distance/1250.f));
    }
    sound_={frame.rain*profile_.rainVolume,shore*profile_.waterVolume,current_.wind*profile_.windVolume,
            speed,submerged,0};
    if(frame.space || profile_.zone==unsigned(Zone::Indoor))sound_={};
    if(profile_.zone==unsigned(Zone::Submerged) && !frame.space){
        sound_.wind=0;sound_.rainfall=0;
    }
    frame.part=parts_;
    world_.Render(frame);
    device_->SetDepthStencilSurface(nullptr);
    for (DWORD i=1;i<4;++i) device_->SetRenderTarget(i,nullptr);
    float empty[4]={};device_->SetPixelShaderConstantF(36,empty,1);
    device_->SetPixelShaderConstantF(89,empty,1);
    // A world-oriented hemisphere keeps reflected clouds available beyond
    // the camera frustum and supplies diffuse sky irradiance on dry ground.
    bool probe=options_.sky && profile_.CanSky() && hemisphere_.texture && !frame.space && !submerged &&
               (skyFrame_==frames_ || wetness_>.01f || (frame.water && !frame.water->empty()));
    if (probe && (!probeFrame_ || frames_-probeFrame_>=7 ||
            probeHour_!=conditions_.hour || probeWeather_!=conditions_.weather)) {
        const float mode[]={0,dt_,1,0};
        device_->SetPixelShaderConstantF(84,mode,1);
        device_->SetTexture(0,skyTexture_?skyTexture_.Get():black_.Get());
        device_->SetTexture(1,noise_.Get());
        device_->SetTexture(3,black_.Get());
        device_->SetTexture(14,nullptr);
        Constants(hemisphere_.width,hemisphere_.height,1,1);
        probe=SUCCEEDED(device_->SetRenderTarget(0,hemisphere_.surface.Get())) &&
              SUCCEEDED(Quad(sky_.Get(),hemisphere_.width,hemisphere_.height));
        if(probe){probeFrame_=frames_;probeHour_=conditions_.hour;probeWeather_=conditions_.weather;}
    }
    if(FAILED(device_->SetRenderTarget(0,rt.Get())))return false;
    world_.Bind();
    const float weather[]={frame.rain*(1-submerged),wetness_,frame.dt,submerged};
    const bool dome=skyFrame_==frames_ && skyBack_.texture;
    const float skyResponse[]={dome?1.f:0.f,probe?1.f:0.f,immersion,
                                (dome && probe && pack_.passes.size()>2 && pack_.passes[1].name=="sky_irradiance")?1.f:0.f};
    device_->SetPixelShaderConstantF(39,skyResponse,1);
    // The native dust weather system also identifies porous ground on
    // imported terrains. Do not infer this from the selected hour or map id.
    const float ground[]={terrain_ && terrain_->weather==6 && !frame.space ? 1.f:0.f,0,0,0};
    device_->SetPixelShaderConstantF(90,ground,1);
    device_->SetTexture(13,dome?skyBack_.texture.Get():black_.Get());
    device_->SetTexture(14,probe?hemisphere_.texture.Get():black_.Get());
    for(DWORD slot=13;slot<=14;slot++){
        device_->SetSamplerState(slot,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
        device_->SetSamplerState(slot,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
        device_->SetSamplerState(slot,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
        device_->SetSamplerState(slot,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
        device_->SetSamplerState(slot,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
        device_->SetSamplerState(slot,D3DSAMP_SRGBTEXTURE,FALSE);
    }
    device_->SetPixelShaderConstantF(37,weather,1);
    using namespace DirectX;
    const auto previous=temporalReady_?XMMatrixInverse(nullptr,Matrix(view_))*Matrix(lastView_)*Matrix(lastProjection_):XMMatrixIdentity();
    XMFLOAT4X4 previousClip;XMStoreFloat4x4(&previousClip,previous);
    device_->SetPixelShaderConstantF(80,&previousClip._11,4);
    const float historyParams[]={temporalReady_?1.f:0.f,frame.dt,0,0};
    device_->SetPixelShaderConstantF(84,historyParams,1);
    device_->SetTexture(9,noise_.Get());
    device_->SetTexture(10,temporalReady_?meter_.texture.Get():black_.Get());
    device_->SetTexture(11,temporalReady_?history_.texture.Get():black_.Get());
    for(DWORD sampler=9;sampler<=11;++sampler) {
        device_->SetSamplerState(sampler,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
        device_->SetSamplerState(sampler,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
        device_->SetSamplerState(sampler,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
        device_->SetSamplerState(sampler,D3DSAMP_ADDRESSU,sampler==9?D3DTADDRESS_WRAP:D3DTADDRESS_CLAMP);
        device_->SetSamplerState(sampler,D3DSAMP_ADDRESSV,sampler==9?D3DTADDRESS_WRAP:D3DTADDRESS_CLAMP);
        device_->SetSamplerState(sampler,D3DSAMP_SRGBTEXTURE,FALSE);
    }
    Target* meterTarget=nullptr;
    Target* temporalTarget=nullptr;
    for (size_t i = 0; i < shaders_.size(); ++i) {
        for (DWORD slot = 0; slot < 5; ++slot) device_->SetTexture(slot, nullptr);
        const bool last = i + 1 == shaders_.size();
        Target* input = Resolve(pack_.passes[i].input, i);
        Target* aux = Resolve(pack_.passes[i].auxiliary, i);
        Target* extra = Resolve(pack_.passes[i].extra, i);
        const UINT w = last ? outputWidth : targets_[i].width, h = last ? outputHeight : targets_[i].height;
        if (FAILED(device_->SetRenderTarget(0, last ? rt.Get() : targets_[i].surface.Get()))) return false;
        if (meterTarget) device_->SetTexture(10,meterTarget->texture.Get());
        if (pack_.passes[i].name=="meter" && !last) meterTarget=&targets_[i];
        if (pack_.passes[i].name=="temporal" && !last) temporalTarget=&targets_[i];
        Constants(w, h, input ? input->width : 1, input ? input->height : 1);
        // Override the validity bit after unbinding the depth surface for sampling.
        float timing[] = {static_cast<float>((GetTickCount64()-start_)%3600000)*.001f, static_cast<float>(frames_%65536), readable ? 1.f : 0.f, static_cast<float>(width_)/height_};
        device_->SetPixelShaderConstantF(1, timing, 1);
        device_->SetTexture(0, input ? input->texture.Get() : black_.Get());
        // Relighting reads the native scene as its input. Its scene slot is
        // free for the unrefined colour the game itself lit.
        auto* reference = pack_.passes[i].name=="relight" ? world_.Reference() : nullptr;
        device_->SetTexture(1, reference ? reference : scene_.texture.Get()); device_->SetTexture(2, readable ? (padded_ ? paddedDepth_.Get() : depth_.Get()) : black_.Get());
        device_->SetTexture(3, aux ? aux->texture.Get() : black_.Get()); device_->SetTexture(4, extra ? extra->texture.Get() : black_.Get());
        if (FAILED(Quad(shaders_[i].Get(), w, h))) { failed_ = true; if (log_) log_("effect draw failed; pack disabled until device recreation"); return false; }
    }
    if(meterTarget && temporalTarget) {
        std::swap(*meterTarget,meter_);
        std::swap(*temporalTarget,history_);
        lastView_=view_;lastProjection_=projection_;
        temporalReady_=true;
    }
    processedFrame_ = true;
    ++processed_;
    if (processed_ == 1 && log_) log_("first scene processed before UI; depth=" + std::to_string(readable) +
        " skies=" + std::to_string(skies_) + " lamps=" + std::to_string(lampCount_));
    return true;
}
void Pipeline::End() { world_.Finish(); RestoreDepth(); }
bool Pipeline::Capture(const std::filesystem::path& file, bool beforeLighting) {
    if (!device_ || !initialized_) return false;
    Com<IDirect3DSurface9> back, read;
    D3DSURFACE_DESC desc = {}; D3DLOCKED_RECT locked = {};
    if (beforeLighting) back=scene_.surface;
    else if(FAILED(device_->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))) return false;
    if (!back || FAILED(back->GetDesc(&desc)) ||
        (desc.Format != D3DFMT_A8R8G8B8 && desc.Format != D3DFMT_X8R8G8B8) ||
        FAILED(device_->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&read,nullptr)) ||
        FAILED(device_->GetRenderTargetData(back.Get(),read.Get())) || FAILED(read->LockRect(&locked,nullptr,D3DLOCK_READONLY))) return false;
    std::vector<DWORD> pixels(static_cast<size_t>(desc.Width)*desc.Height);
    for (UINT y=0;y<desc.Height;++y) {
        const auto row=reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(locked.pBits)+y*locked.Pitch);
        for(UINT x=0;x<desc.Width;++x) pixels[static_cast<size_t>(y)*desc.Width+x]=row[x]|0xff000000;
    }
    read->UnlockRect();
    // Only diagnostics compare the actual linear colour before/after the
    // water pass. A nonempty mirror alone says nothing about visible pixels.
    if(!beforeLighting && log_ && processedFrame_ && pack_.passes.size()>6 &&
            pack_.passes[2].name=="relight" && pack_.passes[5].name=="water") {
        auto samples=[&](const Target& input) {
            std::vector<std::array<WORD,3>> rgb;
            Com<IDirect3DSurface9> copy;
            D3DSURFACE_DESC fmt{};
            if(!input.surface || FAILED(input.surface->GetDesc(&fmt)) || fmt.Format!=D3DFMT_A16B16G16R16F ||
               FAILED(device_->CreateOffscreenPlainSurface(fmt.Width,fmt.Height,fmt.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) ||
               FAILED(device_->GetRenderTargetData(input.surface.Get(),copy.Get())) ||
               FAILED(copy->LockRect(&locked,nullptr,D3DLOCK_READONLY)))return rgb;
            for(UINT y=0;y<fmt.Height;y+=8) {
                auto* row=reinterpret_cast<const WORD*>(static_cast<const BYTE*>(locked.pBits)+y*locked.Pitch);
                for(UINT x=0;x<fmt.Width;x+=8)rgb.push_back({row[x*4],row[x*4+1],row[x*4+2]});
            }
            copy->UnlockRect();
            return rgb;
        };
        const auto a=samples(targets_[2]),b=samples(targets_[5]);
        if(a.size()==b.size() && !a.empty()) {
            size_t changed=0;
            for(size_t i=0;i<a.size();++i)if(a[i]!=b[i])++changed;
            log_("water colour samples changed="+std::to_string(changed)+"/"+std::to_string(a.size()));
        }
    }
    // Count visible depth responses in the existing half-resolution AO pass.
    // Only diagnostic captures perform CPU readback.
    if (!beforeLighting && log_ && !targets_.empty() && targets_[0].surface && pack_.passes[0].name=="occlusion") {
        D3DSURFACE_DESC mask{};
        Com<IDirect3DSurface9> copy;
        if (SUCCEEDED(targets_[0].surface->GetDesc(&mask)) &&
            (mask.Format==D3DFMT_A8R8G8B8 || mask.Format==D3DFMT_X8R8G8B8) &&
            SUCCEEDED(device_->CreateOffscreenPlainSurface(mask.Width,mask.Height,mask.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) &&
            SUCCEEDED(device_->GetRenderTargetData(targets_[0].surface.Get(),copy.Get())) &&
            SUCCEEDED(copy->LockRect(&locked,nullptr,D3DLOCK_READONLY))) {
            unsigned geometry=0,shadow=0;
            for (UINT y=0;y<mask.Height;y+=4) {
                auto row=reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(locked.pBits)+y*locked.Pitch);
                for (UINT x=0;x<mask.Width;x+=4) {
                    const DWORD px=row[x];
                    if ((px&255)<126 || (px&255)>129) ++geometry;
                    if (((px>>8)&255)<250) ++shadow;
                }
            }
            copy->UnlockRect();
            log_("depth survey geometry="+std::to_string(geometry)+" shadow="+std::to_string(shadow));
        }
    }
    std::error_code ec; std::filesystem::create_directories(file.parent_path(),ec); if(ec) return false;
    const HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    Com<IWICImagingFactory> factory; Com<IWICStream> stream; Com<IWICBitmapEncoder> encoder; Com<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;
    const bool ok=SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(),GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(desc.Width,desc.Height)) &&
        SUCCEEDED(frame->SetPixelFormat(&format)) && IsEqualGUID(format,GUID_WICPixelFormat32bppBGRA) &&
        SUCCEEDED(frame->WritePixels(desc.Height,desc.Width*4,static_cast<UINT>(pixels.size()*4),reinterpret_cast<BYTE*>(pixels.data()))) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    frame.Reset(); encoder.Reset(); stream.Reset(); factory.Reset();
    if(SUCCEEDED(apartment)) CoUninitialize();
    return ok;
}
}
