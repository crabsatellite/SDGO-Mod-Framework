#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "damage_logic.h"
#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "damage_numbers requires x86 Win32 ABI");

struct Msvc9Wstring {
    union {
        wchar_t inlineText[8];
        const wchar_t* pointer;
    } data{};
    uint32_t length = 0;
    uint32_t capacity = 7;
};
static_assert(sizeof(Msvc9Wstring) == 24, "Unexpected MSVC9 wstring size");

using AppFn = uint8_t*(__cdecl*)();
using AllocFn = void*(__cdecl*)(size_t);
using TexConstructFn = void*(__thiscall*)(void*);
using TexLoadFn = uint8_t(__thiscall*)(void*, const Msvc9Wstring*, uint32_t, uint32_t, uint32_t, int32_t, int32_t, uint32_t);
using TexDeleteFn = void(__thiscall*)(void*, uint8_t);

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;

AppFn g_app = nullptr;
AllocFn g_alloc = nullptr;
TexConstructFn g_texConstruct = nullptr;
TexLoadFn g_texLoad = nullptr;
TexDeleteFn g_texDelete = nullptr;
void* g_texVtable = nullptr;
void** g_rendererSlot = nullptr;
void** g_documentSlot = nullptr;
void* g_hudEndOrig = nullptr;

constexpr DWORD kDefaultMxcsr = 0x1F80u;
constexpr uint32_t kBattleAppState = 22u;
constexpr size_t kMaxScannedUnits = 256;

sdgo::damage_numbers::DamageConfig g_config{};
sdgo::damage_numbers::DamageTracker g_tracker;
void* g_lastDocument = nullptr;
void* g_atlasObj = nullptr;
IDirect3DTexture9* g_atlasTex = nullptr;
IDirect3DDevice9* g_atlasDevice = nullptr;
bool g_atlasLoadFailed = false;
bool g_firstPopupLogged = false;

struct OverlayVertex {
    float x, y, z, rhw;
    DWORD color;
    float u, v;
};
constexpr DWORD kOverlayFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;

template <typename T>
T ReadRaw(const void* base, uintptr_t offset) noexcept {
    T v{};
    std::memcpy(&v, static_cast<const uint8_t*>(base) + offset, sizeof(T));
    return v;
}

bool SafeCopy(const void* src, void* dst, size_t bytes) noexcept {
    __try {
        if (!src || !dst) return false;
        std::memcpy(dst, src, bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadBattleContext(uint32_t& appState,
                          void*& document,
                          IDirect3DDevice9*& device,
                          float view[16],
                          float proj[16]) noexcept {
    appState = 0;
    document = nullptr;
    device = nullptr;
    __try {
        uint8_t* app = g_app ? g_app() : nullptr;
        if (!app) return false;
        appState = ReadRaw<uint32_t>(app, 0x4A0);
        if (appState != kBattleAppState) return false;
        document = g_documentSlot ? *g_documentSlot : nullptr;
        if (!document) return false;
        uint8_t* renderer = g_rendererSlot ? static_cast<uint8_t*>(*g_rendererSlot) : nullptr;
        if (!renderer) return false;
        device = ReadRaw<IDirect3DDevice9*>(renderer, 0x08);
        if (!device) return false;
        std::memcpy(view, renderer + 0x1E4, sizeof(float) * 16);
        std::memcpy(proj, renderer + 0x224, sizeof(float) * 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t ScanDocumentUnitsSeh(void* document,
                              sdgo::damage_numbers::UnitSample* out,
                              uint32_t capacity) noexcept {
    if (!document || !out || capacity == 0) return 0;
    uint32_t count = 0;
    __try {
        const uintptr_t offsets[3] = {0x48, 0x70, 0x7C};
        for (size_t k = 0; k < 3; ++k) {
            void** head = ReadRaw<void**>(document, offsets[k]);
            if (!head) continue;
            void** node = reinterpret_cast<void**>(head[0]);
            uint32_t guard = 0;
            while (node && node != head && guard++ < 1024 && count < capacity) {
                const uint8_t* candidate = static_cast<const uint8_t*>(node[2]);
                node = reinterpret_cast<void**>(node[0]);
                if (!candidate) continue;

                const uint32_t objectId = ReadRaw<uint32_t>(candidate, 0x04);
                if (objectId == 0) continue;
                bool dup = false;
                for (uint32_t i = 0; i < count; ++i) {
                    if (out[i].objectId == objectId) {
                        dup = true;
                        break;
                    }
                }
                if (dup) continue;

                const uint8_t dead = ReadRaw<uint8_t>(candidate, 0x1C);
                const int32_t team = ReadRaw<int32_t>(candidate, 0x20);
                const int32_t hp = ReadRaw<int32_t>(candidate, 0x38);
                const int32_t maxHp = ReadRaw<int32_t>(candidate, 0x3C);
                const int32_t hurtState = ReadRaw<int32_t>(candidate, 0x9D8);
                const uint8_t isLocal = ReadRaw<uint8_t>(candidate, 0x31E9);
                const uint8_t* sceneObj = ReadRaw<const uint8_t*>(candidate, 0x08);
                float x = 0.0f, y = 0.0f, z = 0.0f;
                if (sceneObj) {
                    x = ReadRaw<float>(sceneObj, 0x88);
                    y = ReadRaw<float>(sceneObj, 0x8C);
                    z = ReadRaw<float>(sceneObj, 0x90);
                }

                sdgo::damage_numbers::UnitSample s{};
                s.objectId = objectId;
                s.hp = hp;
                s.maxHp = maxHp;
                s.team = team;
                s.hurtState = hurtState;
                s.alive = (dead == 0) && (hp > 0);
                s.isLocal = (isLocal != 0);
                s.x = x;
                s.y = y;
                s.z = z;
                out[count++] = s;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return count;
    }
    return count;
}

bool TryConstructAndLoadAtlas(const wchar_t* path,
                              void*& outObj,
                              IDirect3DTexture9*& outTex) noexcept {
    outObj = nullptr;
    outTex = nullptr;
    __try {
        void* mem = g_alloc(0x54);
        if (!mem) return false;
        void* obj = g_texConstruct(mem);
        void* vt = nullptr;
        if (!obj || !SafeCopy(obj, &vt, sizeof(vt)) || vt != g_texVtable) {
            if (obj) g_texDelete(obj, 1);
            return false;
        }
        Msvc9Wstring name{};
        const uint32_t len = static_cast<uint32_t>(std::wcslen(path));
        name.length = len;
        if (len < 8) {
            std::memcpy(name.data.inlineText, path, (len + 1) * sizeof(wchar_t));
            name.capacity = 7;
        } else {
            name.data.pointer = path;
            name.capacity = len;
        }
        // Matches native txrs\1535.txr load call parameters: mip=1, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED.
        if (!g_texLoad(obj, &name, 1, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, -1, -1, 0xFFFF00FFu)) {
            g_texDelete(obj, 1);
            return false;
        }
        IDirect3DTexture9* tex = nullptr;
        if (!SafeCopy(static_cast<uint8_t*>(obj) + 0x14, &tex, sizeof(tex)) || !tex) {
            g_texDelete(obj, 1);
            return false;
        }
        outObj = obj;
        outTex = tex;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outObj = nullptr;
        outTex = nullptr;
        return false;
    }
}

IDirect3DTexture9* EnsureDigitAtlas(IDirect3DDevice9* device) {
    if (!device) return nullptr;
    if (g_atlasTex && g_atlasDevice == device) return g_atlasTex;
    if (g_atlasDevice != device) {
        if (g_atlasObj && g_texDelete) g_texDelete(g_atlasObj, 1);
        g_atlasObj = nullptr;
        g_atlasTex = nullptr;
        g_atlasDevice = device;
        g_atlasLoadFailed = false;
    }
    if (g_atlasLoadFailed) return nullptr;
    if (!TryConstructAndLoadAtlas(L"txrs\\1535.txr", g_atlasObj, g_atlasTex)) {
        g_atlasLoadFailed = true;
        if (g_api && g_api->Log) {
            g_api->Log(g_mod, SDGO_LOG_ERROR,
                "damage_numbers: failed to load native digit atlas txrs\\1535.txr");
        }
        return nullptr;
    }
    D3DSURFACE_DESC desc{};
    if (FAILED(g_atlasTex->GetLevelDesc(0, &desc)) || desc.Width < 512 || desc.Height < 256) {
        if (g_api && g_api->Log) {
            g_api->Log(g_mod, SDGO_LOG_ERROR,
                "damage_numbers: invalid txrs\\1535.txr dimensions (%ux%u)",
                desc.Width, desc.Height);
        }
        if (g_atlasObj && g_texDelete) g_texDelete(g_atlasObj, 1);
        g_atlasObj = nullptr;
        g_atlasTex = nullptr;
        g_atlasLoadFailed = true;
        return nullptr;
    }
    if (g_api && g_api->Log) {
        g_api->Log(g_mod, SDGO_LOG_INFO,
            "damage_numbers: loaded native digit atlas txrs\\1535.txr (%ux%u)",
            desc.Width, desc.Height);
    }
    return g_atlasTex;
}

void AppendDigitQuad(std::vector<OverlayVertex>& verts,
                     float x, float y, float w, float h,
                     const sdgo::damage_numbers::GlyphUv& uv,
                     DWORD color) {
    const float x0 = x - 0.5f;
    const float y0 = y - 0.5f;
    const float x1 = x0 + w;
    const float y1 = y0 + h;
    verts.push_back({x0, y0, 0.0f, 1.0f, color, uv.u0, uv.v0});
    verts.push_back({x1, y0, 0.0f, 1.0f, color, uv.u1, uv.v0});
    verts.push_back({x0, y1, 0.0f, 1.0f, color, uv.u0, uv.v1});
    verts.push_back({x1, y0, 0.0f, 1.0f, color, uv.u1, uv.v0});
    verts.push_back({x1, y1, 0.0f, 1.0f, color, uv.u1, uv.v1});
    verts.push_back({x0, y1, 0.0f, 1.0f, color, uv.u0, uv.v1});
}

void DrawOverlayVertices(IDirect3DDevice9* device,
                         IDirect3DTexture9* atlas,
                         const std::vector<OverlayVertex>& verts) {
    if (!device || !atlas || verts.empty()) return;

    IDirect3DStateBlock9* state = nullptr;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &state)) || !state) return;
    IDirect3DVertexBuffer9* savedVb = nullptr;
    UINT savedOff = 0, savedStride = 0;
    const bool hasStream = SUCCEEDED(device->GetStreamSource(0, &savedVb, &savedOff, &savedStride));

    device->SetVertexShader(nullptr);
    device->SetPixelShader(nullptr);
    device->SetFVF(kOverlayFvf);
    device->SetTexture(0, atlas);
    device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0x0Fu);
    device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    device->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    device->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);

    device->DrawPrimitiveUP(
        D3DPT_TRIANGLELIST,
        static_cast<UINT>(verts.size() / 3),
        verts.data(),
        sizeof(OverlayVertex));

    state->Apply();
    state->Release();
    if (hasStream) {
        device->SetStreamSource(0, savedVb, savedOff, savedStride);
    }
    if (savedVb) savedVb->Release();
}

void __stdcall RenderBattleDamageNumbers() {
    const DWORD lastError = GetLastError();
    uint32_t appState = 0;
    void* document = nullptr;
    IDirect3DDevice9* device = nullptr;
    float view[16]{};
    float proj[16]{};

    if (!TryReadBattleContext(appState, document, device, view, proj)) {
        g_tracker.Clear();
        g_lastDocument = nullptr;
        SetLastError(lastError);
        return;
    }
    if (document != g_lastDocument) {
        g_tracker.Clear();
        g_lastDocument = document;
    }

    D3DVIEWPORT9 vp{};
    if (FAILED(device->GetViewport(&vp)) || vp.Width < 16 || vp.Height < 16) {
        SetLastError(lastError);
        return;
    }

    sdgo::damage_numbers::UnitSample rawSamples[kMaxScannedUnits]{};
    const uint32_t scanned = ScanDocumentUnitsSeh(document, rawSamples, kMaxScannedUnits);
    std::vector<sdgo::damage_numbers::UnitSample> samples(rawSamples, rawSamples + scanned);

    const uint64_t nowMs = GetTickCount64();
    const size_t emitted = g_tracker.Update(samples, nowMs, g_config);
    if (emitted > 0 && !g_firstPopupLogged && !g_tracker.Popups().empty()) {
        g_firstPopupLogged = true;
        const auto& first = g_tracker.Popups().back();
        if (g_api && g_api->Log) {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                "damage_numbers: first popup emitted target=%u amount=%d kind=%u",
                first.targetId, first.amount, static_cast<unsigned>(first.kind));
        }
    }

    const auto& popups = g_tracker.Popups();
    if (!popups.empty()) {
        if (IDirect3DTexture9* atlas = EnsureDigitAtlas(device)) {
            const float hudScale = static_cast<float>(vp.Height) / 768.0f;
            std::vector<OverlayVertex> verts;
            verts.reserve(popups.size() * 6 * 12);

            for (const auto& popup : popups) {
                if (popup.amount <= 0) continue;
                float sx = 0.0f, sy = 0.0f;
                // Anchor slightly above the unit center in world space before projection.
                if (!sdgo::damage_numbers::ProjectWorldToScreen(
                        popup.worldX, popup.worldY + 42.0f, popup.worldZ,
                        view, proj,
                        static_cast<float>(vp.X), static_cast<float>(vp.Y),
                        static_cast<float>(vp.Width), static_cast<float>(vp.Height),
                        sx, sy)) {
                    continue;
                }

                const auto vis = sdgo::damage_numbers::EvaluatePopupVisual(popup, nowMs, g_config);
                if ((vis.argb >> 24) == 0) continue;

                char digits[16]{};
                const int len = std::snprintf(digits, sizeof(digits), "%d", popup.amount);
                if (len <= 0) continue;

                const float glyphH = 26.0f * hudScale * vis.scale;
                const float glyphW = glyphH * (26.0f / 25.0f);
                const float stepX = glyphW * 0.84f;
                const float totalW = stepX * static_cast<float>(len - 1) + glyphW;
                const float startX = sx + popup.jitterX * hudScale - totalW * 0.5f;
                const float drawY = sy - vis.risePx * hudScale - glyphH * 0.5f;
                const float shadowOffset = (std::max)(1.5f, 1.6f * hudScale);

                for (int i = 0; i < len; ++i) {
                    const int d = digits[i] - '0';
                    if (d < 0 || d > 9) continue;
                    const auto uv = sdgo::damage_numbers::DigitUv(d);
                    const float dx = startX + static_cast<float>(i) * stepX;
                    AppendDigitQuad(verts, dx + shadowOffset, drawY + shadowOffset, glyphW, glyphH, uv, vis.shadowArgb);
                    AppendDigitQuad(verts, dx, drawY, glyphW, glyphH, uv, vis.argb);
                }
            }
            if (!verts.empty()) {
                DrawOverlayVertices(device, atlas, verts);
            }
        }
    }

    SetLastError(lastError);
}

__declspec(naked) void BattleHudEndSite() {
    __asm {
        pushfd
        pushad
        mov eax, esp
        sub esp, 0x210
        and esp, 0xFFFFFFF0
        mov [esp + 0x200], eax
        fxsave [esp]
        fninit
        ldmxcsr dword ptr [kDefaultMxcsr]
        cld
        call RenderBattleDamageNumbers
        fxrstor [esp]
        mov esp, [esp + 0x200]
        popad
        popfd
        jmp dword ptr [g_hudEndOrig]
    }
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_DETACH && !reserved) {
        if (g_atlasObj && g_texDelete) {
            g_texDelete(g_atlasObj, 1);
            g_atlasObj = nullptr;
            g_atlasTex = nullptr;
            g_atlasDevice = nullptr;
        }
    }
    return TRUE;
}

SDGO_MOD_ENTRY {
    if (!api || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite) ||
        !api->Symbol || !api->HookSite || !api->Log) {
        return 0;
    }

    g_api = api;
    g_mod = mod;

    if (api->size >= offsetof(SdgoApi, SettingInt) + sizeof(api->SettingInt) && api->SettingInt) {
        g_config.scalePercent = std::clamp(api->SettingInt(mod, "Scale", 100), 50, 200);
        g_config.durationMs = std::clamp(api->SettingInt(mod, "DurationMs", 850), 300, 2500);
        g_config.showSelfDamage = api->SettingInt(mod, "ShowSelfDamage", 1) != 0;
        g_config.showAllyDamage = api->SettingInt(mod, "ShowAllyDamage", 0) != 0;
        g_config.showHealNumbers = api->SettingInt(mod, "ShowHealNumbers", 0) != 0;
        g_config.combineRapidMs = std::clamp(api->SettingInt(mod, "CombineRapidMs", 0), 0, 300);
    }

    g_app = reinterpret_cast<AppFn>(api->Symbol(mod, "game.app"));
    g_alloc = reinterpret_cast<AllocFn>(api->Symbol(mod, "crt.operator_new"));
    g_rendererSlot = reinterpret_cast<void**>(api->Symbol(mod, "damage_numbers.renderer"));
    g_documentSlot = reinterpret_cast<void**>(api->Symbol(mod, "damage_numbers.document"));
    g_texConstruct = reinterpret_cast<TexConstructFn>(api->Symbol(mod, "damage_numbers.texture_construct"));
    g_texLoad = reinterpret_cast<TexLoadFn>(api->Symbol(mod, "damage_numbers.texture_load"));
    g_texDelete = reinterpret_cast<TexDeleteFn>(api->Symbol(mod, "damage_numbers.texture_delete"));
    g_texVtable = api->Symbol(mod, "damage_numbers.texture_vtable");

    if (!g_app || !g_alloc || !g_rendererSlot || !g_documentSlot ||
        !g_texConstruct || !g_texLoad || !g_texDelete || !g_texVtable) {
        api->Log(mod, SDGO_LOG_ERROR, "damage_numbers: missing required host symbols");
        return 0;
    }

    if (!api->HookSite(mod, "damage_numbers.battle_hud_end_site",
                       reinterpret_cast<void*>(&BattleHudEndSite), &g_hudEndOrig)) {
        api->Log(mod, SDGO_LOG_ERROR, "damage_numbers: failed to hook battle_hud_end_site");
        return 0;
    }

    api->Log(mod, SDGO_LOG_INFO,
        "damage_numbers active (scale=%d%% duration=%dms self=%u ally=%u heal=%u combine=%dms)",
        g_config.scalePercent, g_config.durationMs,
        g_config.showSelfDamage ? 1u : 0u,
        g_config.showAllyDamage ? 1u : 0u,
        g_config.showHealNumbers ? 1u : 0u,
        g_config.combineRapidMs);
    return 1;
}
