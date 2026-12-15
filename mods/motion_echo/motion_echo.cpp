#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include "echo_rules.h"
#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "motion_echo requires x86 Win32 ABI");

using AppFn = uint8_t*(__cdecl*)();
using NodeWorldFn = const float*(__thiscall*)(void*);

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;

AppFn g_app = nullptr;
void** g_rendererSlot = nullptr;
void** g_documentSlot = nullptr;
void* g_modelVtable = nullptr;
void* g_modelObsVtable = nullptr;
void* g_rigidMeshVtable = nullptr;
NodeWorldFn g_nodeWorld = nullptr;
void* g_3dEndOrig = nullptr;

constexpr DWORD kDefaultMxcsr = 0x1F80u;
constexpr uint32_t kBattleAppState = 22u;
constexpr size_t kMaxScannedUnits = 128;
constexpr size_t kMaxNodesPerModel = 256;
constexpr size_t kMaxCachedMeshes = 128;
constexpr size_t kMaxGlobalGhosts = 64;

sdgo::motion_echo::EchoConfig g_config{};
void* g_lastDocument = nullptr;
bool g_firstGhostLogged = false;

struct EchoVertex {
    float x, y, z;
};
struct NativeVertex {
    float x, y, z, nx, ny, nz, u, v;
};
struct Group {
    uint32_t start, triangles, material;
};
static_assert(sizeof(NativeVertex) == 32 && sizeof(Group) == 12);
static_assert(sizeof(sdgo::motion_echo::MeshGroup) == sizeof(Group));

struct CachedMesh {
    const void* commonPtr = nullptr;
    uint32_t vertexCount = 0;
    uint32_t faceCount = 0;
    mutable uint64_t lastUsedSeq = 0;
    std::vector<EchoVertex> vertices;
    std::vector<uint16_t> indices;
};

struct GhostPart {
    std::shared_ptr<const CachedMesh> mesh;
    D3DMATRIX world{};
};

struct GhostSnapshot {
    uint32_t objectId = 0;
    uint64_t createdMs = 0;
    sdgo::motion_echo::EchoStyle style{};
    std::vector<GhostPart> parts;
};

struct ObservedUnitPod {
    uint32_t objectId = 0;
    sdgo::motion_echo::UnitEchoInput input{};
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    void* model = nullptr;
};

struct RigidNodePod {
    void* common = nullptr;
    const void* vertexData = nullptr;
    const void* indexData = nullptr;
    const void* groupData = nullptr;
    uint32_t vertexCount = 0;
    uint32_t faceCount = 0;
    uint32_t groupCount = 0;
    float world[16]{};
};

std::unordered_map<const void*, std::shared_ptr<const CachedMesh>> g_meshCache;
std::unordered_map<uint32_t, sdgo::motion_echo::UnitTrailState> g_trails;
std::vector<GhostSnapshot> g_ghosts;
uint64_t g_cacheSeq = 0;

template <typename T>
T ReadRaw(const void* base, uintptr_t offset) noexcept {
    T v{};
    std::memcpy(&v, static_cast<const uint8_t*>(base) + offset, sizeof(T));
    return v;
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

uint32_t ReadUnitActiveSkillId(const uint8_t* unit, uintptr_t slotOffset) noexcept {
    const uint8_t* skillState = ReadRaw<const uint8_t*>(unit, slotOffset);
    if (!skillState) return 0;
    if (ReadRaw<uint8_t>(skillState, 0x3C) != 1) return 0;
    const uint8_t* skillDef = ReadRaw<const uint8_t*>(skillState, 0x08);
    return skillDef ? ReadRaw<uint32_t>(skillDef, 0x00) : 0;
}

uint32_t ScanUnitsSeh(void* document, ObservedUnitPod* out, uint32_t capacity) noexcept {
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
                const int32_t hp = ReadRaw<int32_t>(candidate, 0x38);
                const int32_t hurtState = ReadRaw<int32_t>(candidate, 0x9D8);
                const bool alive = (dead == 0) && (hp > 0) && (hurtState != 6);
                void* model = ReadRaw<void*>(candidate, 0x34);
                const uint8_t* rec = ReadRaw<const uint8_t*>(candidate, 0x9C4);
                const uint32_t unitId = rec ? ReadRaw<uint32_t>(rec, 0x00) : 0;
                const uint8_t* sceneObj = ReadRaw<const uint8_t*>(candidate, 0x08);
                if (!model || unitId == 0 || !sceneObj) continue;

                ObservedUnitPod item{};
                item.objectId = objectId;
                item.input.unitId = unitId;
                item.input.alternateForm = ReadRaw<uint8_t>(candidate, 0xE34) != 0;
                item.input.isLocal = ReadRaw<uint8_t>(candidate, 0x31E9) != 0;
                item.input.alive = alive;
                item.input.activeSkillIds[0] = ReadUnitActiveSkillId(candidate, 0xABC);
                item.input.activeSkillIds[1] = ReadUnitActiveSkillId(candidate, 0xAC0);
                item.x = ReadRaw<float>(sceneObj, 0x88);
                item.y = ReadRaw<float>(sceneObj, 0x8C);
                item.z = ReadRaw<float>(sceneObj, 0x90);
                item.model = model;
                out[count++] = item;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return count;
    }
    return count;
}

uint32_t InspectModelRigidNodesSeh(void* model,
                                   RigidNodePod* outNodes,
                                   uint32_t capacity) noexcept {
    if (!model || !outNodes || capacity == 0 || !g_nodeWorld) return 0;
    uint32_t count = 0;
    __try {
        void* vt = ReadRaw<void*>(model, 0x00);
        if (vt != g_modelVtable && vt != g_modelObsVtable) return 0;
        if (ReadRaw<float>(model, 0xEC) <= 0.01f) return 0;
        const uintptr_t begin = ReadRaw<uintptr_t>(model, 0x124);
        const uintptr_t end = ReadRaw<uintptr_t>(model, 0x128);
        if (!begin || end < begin || ((end - begin) % sizeof(void*)) != 0) return 0;
        const size_t nNodes = (end - begin) / sizeof(void*);
        if (nNodes == 0 || nNodes > 4096) return 0;

        void* const* nodePtrs = reinterpret_cast<void* const*>(begin);
        for (size_t i = 0; i < nNodes && count < capacity; ++i) {
            void* node = nodePtrs[i];
            if (!node) continue;
            if (ReadRaw<void*>(node, 0x00) != g_rigidMeshVtable) continue;
            if (ReadRaw<uint8_t>(node, 0x108) != 0) continue;
            if (ReadRaw<void*>(node, 0x118) != model) continue;
            void* common = ReadRaw<void*>(node, 0x11C);
            if (!common) continue;
            if (ReadRaw<uint32_t>(common, 0x70) != 2) continue;

            const uint32_t vCount = ReadRaw<uint32_t>(common, 0xA4);
            const uint32_t fCount = ReadRaw<uint32_t>(common, 0xA8);
            const uint32_t gCount = ReadRaw<uint32_t>(common, 0x194);
            if (vCount == 0 || vCount > 65535 || fCount == 0 || fCount > 65535 ||
                gCount == 0 || gCount > 4096) {
                continue;
            }
            const void* vData = ReadRaw<const void*>(common, 0x34);
            const uint32_t vCap = ReadRaw<uint32_t>(common, 0x38);
            const void* iData = ReadRaw<const void*>(common, 0x58);
            const uint32_t iCap = ReadRaw<uint32_t>(common, 0x5C);
            const void* gData = ReadRaw<const void*>(common, 0x198);
            if (!vData || !iData || !gData || vCap < vCount || iCap < fCount * 3) continue;

            const float* worldSrc = g_nodeWorld(node);
            if (!worldSrc) continue;

            RigidNodePod pod{};
            pod.common = common;
            pod.vertexData = vData;
            pod.indexData = iData;
            pod.groupData = gData;
            pod.vertexCount = vCount;
            pod.faceCount = fCount;
            pod.groupCount = gCount;
            std::memcpy(pod.world, worldSrc, sizeof(pod.world));
            bool finite = true;
            for (float v : pod.world) {
                if (!std::isfinite(v)) {
                    finite = false;
                    break;
                }
            }
            if (!finite) continue;
            outNodes[count++] = pod;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return count;
    }
    return count;
}

bool CopyMeshBuffersSeh(const RigidNodePod& pod,
                        EchoVertex* outVerts,
                        uint16_t* outIndices,
                        uint32_t outCapacity,
                        uint32_t& outIndexCount) noexcept {
    outIndexCount = 0;
    __try {
        const auto* srcVerts = static_cast<const NativeVertex*>(pod.vertexData);
        for (uint32_t i = 0; i < pod.vertexCount; ++i) {
            const float x = srcVerts[i].x;
            const float y = srcVerts[i].y;
            const float z = srcVerts[i].z;
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
            outVerts[i] = {x, y, z};
        }

        const auto* srcIndices = static_cast<const uint16_t*>(pod.indexData);
        const auto* groups = static_cast<const sdgo::motion_echo::MeshGroup*>(pod.groupData);
        const uint32_t maxRawIndices = pod.faceCount * 3;
        return sdgo::motion_echo::ValidateAndCopyGroupIndices(
            srcIndices, maxRawIndices, pod.vertexCount,
            groups, pod.groupCount, outIndices, outCapacity, outIndexCount);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outIndexCount = 0;
        return false;
    }
}

std::shared_ptr<const CachedMesh> GetOrCacheMesh(const RigidNodePod& pod) {
    auto it = g_meshCache.find(pod.common);
    if (it != g_meshCache.end() &&
        it->second->vertexCount == pod.vertexCount &&
        it->second->faceCount == pod.faceCount) {
        it->second->lastUsedSeq = ++g_cacheSeq;
        return it->second;
    }

    auto mesh = std::make_shared<CachedMesh>();
    mesh->commonPtr = pod.common;
    mesh->vertexCount = pod.vertexCount;
    mesh->faceCount = pod.faceCount;
    mesh->lastUsedSeq = ++g_cacheSeq;
    mesh->vertices.resize(pod.vertexCount);
    const uint32_t maxIndices = pod.faceCount * 3;
    mesh->indices.resize(maxIndices);
    uint32_t actualIndices = 0;
    if (!CopyMeshBuffersSeh(pod, mesh->vertices.data(), mesh->indices.data(), maxIndices, actualIndices)) {
        return nullptr;
    }
    mesh->indices.resize(actualIndices);

    if (g_meshCache.size() >= kMaxCachedMeshes) {
        auto oldest = g_meshCache.begin();
        for (auto cur = g_meshCache.begin(); cur != g_meshCache.end(); ++cur) {
            if (cur->second->lastUsedSeq < oldest->second->lastUsedSeq) oldest = cur;
        }
        g_meshCache.erase(oldest);
    }
    g_meshCache[pod.common] = mesh;
    return mesh;
}

void ClearAllState() {
    g_ghosts.clear();
    g_trails.clear();
    g_meshCache.clear();
    g_lastDocument = nullptr;
}

void RenderActiveGhosts(IDirect3DDevice9* device,
                        const float view[16],
                        const float proj[16],
                        uint64_t nowMs) {
    if (!device || g_ghosts.empty()) return;

    IDirect3DStateBlock9* state = nullptr;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &state)) || !state) return;
    IDirect3DVertexBuffer9* savedVb = nullptr;
    UINT savedOff = 0, savedStride = 0;
    const bool hasStream = SUCCEEDED(device->GetStreamSource(0, &savedVb, &savedOff, &savedStride));

    D3DMATRIX viewM{}, projM{};
    std::memcpy(&viewM, view, sizeof(viewM));
    std::memcpy(&projM, proj, sizeof(projM));

    device->SetVertexShader(nullptr);
    device->SetPixelShader(nullptr);
    device->SetFVF(D3DFVF_XYZ);
    device->SetTexture(0, nullptr);
    device->SetTransform(D3DTS_VIEW, &viewM);
    device->SetTransform(D3DTS_PROJECTION, &projM);
    device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0x0Fu);
    device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TFACTOR);
    device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
    device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

    for (const auto& ghost : g_ghosts) {
        const uint64_t age = nowMs >= ghost.createdMs ? (nowMs - ghost.createdMs) : 0;
        const float alpha = sdgo::motion_echo::ComputeGhostAlpha(age, g_config, ghost.style.baseAlphaScale);
        if (alpha <= 0.004f) continue;
        const DWORD aByte = static_cast<DWORD>(std::lround(alpha * 255.0f)) & 0xFFu;
        device->SetRenderState(D3DRS_DESTBLEND, ghost.style.additive ? D3DBLEND_ONE : D3DBLEND_INVSRCALPHA);
        device->SetRenderState(D3DRS_TEXTUREFACTOR, (aByte << 24) | (ghost.style.rgb & 0x00FFFFFFu));

        for (const auto& part : ghost.parts) {
            if (!part.mesh || part.mesh->vertices.empty() || part.mesh->indices.size() < 3) continue;
            device->SetTransform(D3DTS_WORLD, &part.world);
            device->DrawIndexedPrimitiveUP(
                D3DPT_TRIANGLELIST,
                0,
                part.mesh->vertexCount,
                static_cast<UINT>(part.mesh->indices.size() / 3),
                part.mesh->indices.data(),
                D3DFMT_INDEX16,
                part.mesh->vertices.data(),
                sizeof(EchoVertex));
        }
    }

    state->Apply();
    state->Release();
    if (hasStream) {
        device->SetStreamSource(0, savedVb, savedOff, savedStride);
    }
    if (savedVb) savedVb->Release();
}

void __stdcall OnBattle3DSceneEnd() {
    const DWORD lastError = GetLastError();
    uint32_t appState = 0;
    void* document = nullptr;
    IDirect3DDevice9* device = nullptr;
    float view[16]{};
    float proj[16]{};

    if (!TryReadBattleContext(appState, document, device, view, proj)) {
        ClearAllState();
        SetLastError(lastError);
        return;
    }
    if (document != g_lastDocument) {
        ClearAllState();
        g_lastDocument = document;
    }

    const uint64_t nowMs = GetTickCount64();
    const uint64_t lifetime = static_cast<uint64_t>(std::clamp(g_config.lifetimeMs, 100, 800));
    g_ghosts.erase(
        std::remove_if(g_ghosts.begin(), g_ghosts.end(),
            [nowMs, lifetime](const GhostSnapshot& g) {
                return nowMs >= g.createdMs && (nowMs - g.createdMs) >= lifetime;
            }),
        g_ghosts.end());

    ObservedUnitPod units[kMaxScannedUnits]{};
    const uint32_t unitCount = ScanUnitsSeh(document, units, kMaxScannedUnits);

    for (auto it = g_trails.begin(); it != g_trails.end(); ) {
        const uint32_t oid = it->first;
        const bool seenNow = std::any_of(units, units + unitCount,
            [oid](const ObservedUnitPod& u) { return u.objectId == oid; });
        const bool hasGhost = std::any_of(g_ghosts.begin(), g_ghosts.end(),
            [oid](const GhostSnapshot& g) { return g.objectId == oid; });
        if (!seenNow && !hasGhost) {
            it = g_trails.erase(it);
        } else {
            ++it;
        }
    }

    RigidNodePod rigidNodes[kMaxNodesPerModel]{};
    for (uint32_t i = 0; i < unitCount; ++i) {
        const auto& u = units[i];
        auto& trail = g_trails[u.objectId];
        const auto style = sdgo::motion_echo::EvaluateEchoStyle(u.input, g_config);
        if (style.category == sdgo::motion_echo::EchoCategory::None) {
            trail.hasPosition = false;
            continue;
        }
        if (!trail.hasPosition) {
            trail.lastX = u.x;
            trail.lastY = u.y;
            trail.lastZ = u.z;
            trail.lastCaptureMs = nowMs;
            trail.hasPosition = true;
            continue;
        }
        if (!sdgo::motion_echo::ShouldCaptureGhost(trail, u.x, u.y, u.z, nowMs, g_config)) {
            continue;
        }

        const uint32_t partCount = InspectModelRigidNodesSeh(u.model, rigidNodes, kMaxNodesPerModel);
        if (partCount == 0) continue;

        GhostSnapshot snap{};
        snap.objectId = u.objectId;
        snap.createdMs = nowMs;
        snap.style = style;
        snap.parts.reserve(partCount);
        for (uint32_t p = 0; p < partCount; ++p) {
            auto mesh = GetOrCacheMesh(rigidNodes[p]);
            if (!mesh) continue;
            GhostPart part{};
            part.mesh = std::move(mesh);
            std::memcpy(&part.world, rigidNodes[p].world, sizeof(part.world));
            snap.parts.push_back(std::move(part));
        }
        if (snap.parts.empty()) continue;

        trail.lastX = u.x;
        trail.lastY = u.y;
        trail.lastZ = u.z;
        trail.lastCaptureMs = nowMs;

        // Enforce per-unit and global caps cleanly before pushing.
        size_t unitExisting = 0;
        for (const auto& existing : g_ghosts) {
            if (existing.objectId == u.objectId) ++unitExisting;
        }
        const size_t maxPerUnit = static_cast<size_t>(std::clamp(g_config.maxGhostsPerUnit, 1, 10));
        if (unitExisting >= maxPerUnit) {
            auto victim = std::find_if(g_ghosts.begin(), g_ghosts.end(),
                [&](const GhostSnapshot& existing) { return existing.objectId == u.objectId; });
            if (victim != g_ghosts.end()) g_ghosts.erase(victim);
        }
        if (g_ghosts.size() >= kMaxGlobalGhosts) {
            g_ghosts.erase(g_ghosts.begin());
        }
        g_ghosts.push_back(std::move(snap));

        if (!g_firstGhostLogged && g_api && g_api->Log) {
            g_firstGhostLogged = true;
            g_api->Log(g_mod, SDGO_LOG_INFO,
                "motion_echo: captured first afterimage unit=%u object=%u category=%u parts=%zu",
                u.input.unitId, u.objectId,
                static_cast<unsigned>(style.category),
                g_ghosts.back().parts.size());
        }
    }

    RenderActiveGhosts(device, view, proj, nowMs);
    SetLastError(lastError);
}

__declspec(naked) void Battle3DEndSite() {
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
        call OnBattle3DSceneEnd
        fxrstor [esp]
        mov esp, [esp + 0x200]
        popad
        popfd
        jmp dword ptr [g_3dEndOrig]
    }
}

} // namespace

SDGO_MOD_ENTRY {
    if (!api || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite) ||
        !api->Symbol || !api->HookSite || !api->Log) {
        return 0;
    }

    g_api = api;
    g_mod = mod;

    if (api->size >= offsetof(SdgoApi, SettingInt) + sizeof(api->SettingInt) && api->SettingInt) {
        g_config.maxGhostsPerUnit = std::clamp(api->SettingInt(mod, "MaxGhostsPerUnit", 5), 1, 10);
        g_config.lifetimeMs = std::clamp(api->SettingInt(mod, "LifetimeMs", 280), 100, 800);
        g_config.intervalMs = std::clamp(api->SettingInt(mod, "IntervalMs", 45), 16, 200);
        g_config.opacityPercent = std::clamp(api->SettingInt(mod, "Opacity", 55), 15, 95);
        g_config.enableTransAm = api->SettingInt(mod, "EnableTransAm", 1) != 0;
        g_config.enableMepe = api->SettingInt(mod, "EnableMepe", 1) != 0;
        g_config.enableHyperMode = api->SettingInt(mod, "EnableHyperMode", 1) != 0;
        g_config.enableWingsOfLight = api->SettingInt(mod, "EnableWingsOfLight", 1) != 0;
        g_config.enableLocalStealth = api->SettingInt(mod, "EnableLocalStealth", 1) != 0;
    }

    g_app = reinterpret_cast<AppFn>(api->Symbol(mod, "game.app"));
    g_rendererSlot = reinterpret_cast<void**>(api->Symbol(mod, "motion_echo.renderer"));
    g_documentSlot = reinterpret_cast<void**>(api->Symbol(mod, "motion_echo.document"));
    g_modelVtable = api->Symbol(mod, "motion_echo.model_vtable");
    g_modelObsVtable = api->Symbol(mod, "motion_echo.model_obs_vtable");
    g_rigidMeshVtable = api->Symbol(mod, "motion_echo.rigid_mesh_vtable");
    g_nodeWorld = reinterpret_cast<NodeWorldFn>(api->Symbol(mod, "motion_echo.node_world"));

    if (!g_app || !g_rendererSlot || !g_documentSlot ||
        !g_modelVtable || !g_modelObsVtable || !g_rigidMeshVtable || !g_nodeWorld) {
        api->Log(mod, SDGO_LOG_ERROR, "motion_echo: missing required host symbols");
        return 0;
    }

    if (!api->HookSite(mod, "motion_echo.battle_3d_end_site",
                       reinterpret_cast<void*>(&Battle3DEndSite), &g_3dEndOrig)) {
        api->Log(mod, SDGO_LOG_ERROR, "motion_echo: failed to hook battle_3d_end_site");
        return 0;
    }

    api->Log(mod, SDGO_LOG_INFO,
        "motion_echo active (ghosts=%d life=%dms interval=%dms opacity=%d%% transam=%u mepe=%u hyper=%u wol=%u stealth=%u)",
        g_config.maxGhostsPerUnit, g_config.lifetimeMs, g_config.intervalMs, g_config.opacityPercent,
        g_config.enableTransAm ? 1u : 0u,
        g_config.enableMepe ? 1u : 0u,
        g_config.enableHyperMode ? 1u : 0u,
        g_config.enableWingsOfLight ? 1u : 0u,
        g_config.enableLocalStealth ? 1u : 0u);
    return 1;
}
