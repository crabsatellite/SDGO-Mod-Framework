#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "unit_scripts_runtime.h"
#include "combat_mechanics_runtime.h"
#include "conditional_form_runtime.h"
#include "stage_runtime.h"

namespace sdgo::unit_scripts_client {

namespace {

using namespace sdgo::unit_scripts;

// Pinned GOnline.exe (SHA256 e2dba73c...) live CUnit / CAttackFSM offsets.
constexpr std::uintptr_t kUnitSceneObjOffset = 0x0008;
constexpr std::uintptr_t kUnitModelOffset = 0x0034;
constexpr std::uintptr_t kUnitHpOffset = 0x0038;
constexpr std::uintptr_t kUnitMaxHpOffset = 0x003C;
constexpr std::uintptr_t kUnitRecordOffset = 0x09C4;
constexpr std::uintptr_t kUnitMoveOffset = 0x09C8;
constexpr std::uintptr_t kUnitAttackOffset = 0x09CC;
constexpr std::uintptr_t kUnitHurtStateOffset = 0x09D8;
constexpr std::uintptr_t kUnitSkill1Offset = 0x0ABC;
constexpr std::uintptr_t kUnitSkill2Offset = 0x0AC0;
constexpr std::uintptr_t kUnitAltBankFlagOffset = 0x0E34;
constexpr std::uintptr_t kUnitPilotSlotOffset = 0x2B68;
constexpr std::uintptr_t kUnitDeckBeginOffset = 0x2ED0;
constexpr std::uintptr_t kUnitDeckEndOffset = 0x2ED4;
constexpr std::uintptr_t kUnitDeckIndexOffset = 0x2EE0;
constexpr std::size_t kDeckEntrySize = 0x60C;
constexpr std::uintptr_t kUnitLocalFlagOffset = 0x31E9;
constexpr std::uintptr_t kUnitDeadByteOffset = 0x001C;
constexpr std::uintptr_t kUnitTeamOffset = 0x0020;
constexpr std::uintptr_t kModelNodeHiddenByteOffset = 0x0108;
constexpr std::uintptr_t kUnitRecordTransformOffset = 0x013C;
constexpr std::int32_t kHurtRespawn = 6;

constexpr std::uintptr_t kSceneObjFwdOffset = 0x006C;
constexpr std::uintptr_t kSceneObjPosOffset = 0x0088;

constexpr std::uintptr_t kFsmCurrentStateOffset = 0x0004;
constexpr std::uintptr_t kFsmPendingStateOffset = 0x0008;
constexpr std::uintptr_t kFsmSelectedSlotOffset = 0x0240;
constexpr std::uintptr_t kFsmSelectedWeaponOffset = 0x0248;
constexpr std::uintptr_t kAttackStdBankOffset = 0x024C;
constexpr std::uintptr_t kAttackAltBankOffset = 0x056C;
constexpr std::size_t kAttackSlotStride = 0x00C8;
constexpr std::uintptr_t kLiveSlotAmmoOffset = 0x0000;
constexpr std::uintptr_t kLiveSlotCooldownOffset = 0x0008;
constexpr std::uintptr_t kLiveSlotWeaponPtrOffset = 0x000C;

constexpr std::uintptr_t kSkillDefPtrOffset = 0x0008;
constexpr std::uintptr_t kSkillActiveByteOffset = 0x003C;

constexpr std::uint8_t kScriptSignalSlotMarker = 0xFEu;
constexpr ULONGLONG kTickMinIntervalMs = 33ull;
constexpr ULONGLONG kSignalMinIntervalMs = 35ull;

using NetSessionGetFn = void*(__cdecl*)();
using NetSendPacketFn = int(__thiscall*)(void* session, void* socketObj, const void* buf, int len, int flags);
using UnitListEnsureFn = void*(__cdecl*)();
using PilotIdLookupFn = std::uint32_t(__thiscall*)(void* playerMgr, std::uint32_t slotOrId);
using ModelFindNodeFn = void*(__thiscall*)(void* model, const void* msvc9Wstring);

struct Msvc9Wstring {
    union {
        wchar_t buf[8];
        wchar_t* ptr;
    } bx;
    std::uint32_t size;
    std::uint32_t res;
};

struct ClientActorTracker {
    std::uint32_t pilotId = 0;
    std::uint32_t rootUnitId = 0;
    std::uint32_t currentUnitId = 0;
    bool initialized = false;
    bool wasAlive = false;
    bool wasSpecialBusy = false;
    bool primedWeapons = false;
    ULONGLONG enteredFormMs = 0;
    ULONGLONG lastTickMs = 0;
    ULONGLONG lastSignalMs = 0;
    std::uint32_t lastWeaponIds[4]{};
    std::int32_t lastWeaponAmmo[4]{};
    bool blockedSlots[3]{};
};

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
bool g_enabled = false;
std::unique_ptr<UnitScriptVm> g_vm;
SRWLOCK g_lock = SRWLOCK_INIT;
std::unordered_map<std::uint8_t*, ClientActorTracker> g_actors;
std::vector<std::uint8_t*> g_observed;

NetSessionGetFn g_netSessionGet = nullptr;
NetSendPacketFn g_netSendPacket = nullptr;
UnitListEnsureFn g_unitListEnsure = nullptr;
PilotIdLookupFn g_pilotIdLookup = nullptr;
ModelFindNodeFn g_modelFindNode = nullptr;
thread_local bool g_inScriptRequestForm = false;

template <typename T>
T ReadAt(const void* base, std::uintptr_t offset) {
    T val{};
    std::memcpy(&val, static_cast<const std::uint8_t*>(base) + offset, sizeof(T));
    return val;
}

template <typename T>
void WriteAt(void* base, std::uintptr_t offset, T val) {
    std::memcpy(static_cast<std::uint8_t*>(base) + offset, &val, sizeof(T));
}

bool StateMatchesOffset(const std::uint8_t* fsm, std::uintptr_t statePtr, std::size_t off) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(fsm);
    return statePtr == base + off;
}

std::uint32_t ResolvePilotId(const std::uint8_t* unit) {
    if (!unit) return 0;
    __try {
        const std::uint32_t raw = ReadAt<std::uint32_t>(unit, kUnitPilotSlotOffset);
        if (g_unitListEnsure && g_pilotIdLookup) {
            void* pm = g_unitListEnsure();
            if (pm) {
                const std::uint32_t resolved = g_pilotIdLookup(pm, raw);
                if (resolved != 0) return resolved;
            }
        }
        return raw;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool TryReadSnapshot(const std::uint8_t* unit, ULONGLONG enteredFormMs, ScriptUnitSnapshot& out) {
    out = {};
    if (!unit) return false;
    __try {
        const auto* rec = ReadAt<const std::uint8_t*>(unit, kUnitRecordOffset);
        if (!rec) return false;
        out.unitId = ReadAt<std::uint32_t>(rec, 0);
        if (out.unitId == 0) return false;

        out.rootUnitId = out.unitId;
        const auto deckBegin = ReadAt<std::uintptr_t>(unit, kUnitDeckBeginOffset);
        const auto deckEnd = ReadAt<std::uintptr_t>(unit, kUnitDeckEndOffset);
        const auto deckIdx = ReadAt<std::int32_t>(unit, kUnitDeckIndexOffset);
        if (deckBegin && deckEnd > deckBegin && ((deckEnd - deckBegin) % kDeckEntrySize) == 0 && deckIdx >= 0) {
            const auto count = (deckEnd - deckBegin) / kDeckEntrySize;
            if (count <= 32 && static_cast<std::size_t>(deckIdx) < count) {
                const auto* deck = reinterpret_cast<const std::uint8_t*>(deckBegin + deckIdx * kDeckEntrySize);
                const auto* rootRec = ReadAt<const std::uint8_t*>(deck, 0);
                if (rootRec) {
                    const std::uint32_t rootId = ReadAt<std::uint32_t>(rootRec, 0);
                    if (rootId != 0) out.rootUnitId = rootId;
                }
            }
        }

        out.pilotId = ResolvePilotId(unit);
        const std::int32_t rawTeam = ReadAt<std::int32_t>(unit, kUnitTeamOffset);
        out.team = (rawTeam >= 0 && rawTeam <= 255) ? static_cast<std::uint8_t>(rawTeam) : 0u;
        out.hp = ReadAt<std::int32_t>(unit, kUnitHpOffset);
        out.maxHp = ReadAt<std::int32_t>(unit, kUnitMaxHpOffset);
        out.alive = ReadAt<std::uint8_t>(unit, kUnitDeadByteOffset) == 0 &&
                    out.hp > 0 &&
                    ReadAt<std::int32_t>(unit, kUnitHurtStateOffset) != kHurtRespawn;
        out.localPlayer = ReadAt<std::uint8_t>(unit, kUnitLocalFlagOffset) != 0;

        const ULONGLONG now = GetTickCount64();
        out.formElapsedMs = (enteredFormMs > 0 && now >= enteredFormMs)
                                ? static_cast<std::uint32_t>((std::min<ULONGLONG>)(now - enteredFormMs, 3600000ull))
                                : 0u;

        if (const auto* sceneObj = ReadAt<const std::uint8_t*>(unit, kUnitSceneObjOffset)) {
            const float x = ReadAt<float>(sceneObj, kSceneObjPosOffset);
            const float y = ReadAt<float>(sceneObj, kSceneObjPosOffset + 4);
            const float z = ReadAt<float>(sceneObj, kSceneObjPosOffset + 8);
            if (std::isfinite(x) && std::isfinite(y) && std::isfinite(z)) {
                out.x = x;
                out.y = y;
                out.z = z;
            }
            const float fx = ReadAt<float>(sceneObj, kSceneObjFwdOffset);
            const float fy = ReadAt<float>(sceneObj, kSceneObjFwdOffset + 4);
            const float fz = ReadAt<float>(sceneObj, kSceneObjFwdOffset + 8);
            if (std::isfinite(fx) && std::isfinite(fy) && std::isfinite(fz)) {
                out.fx = fx;
                out.fy = fy;
                out.fz = fz;
                out.yaw = std::atan2(fx, fz);
            }
        }

        if (const auto* fsm = ReadAt<const std::uint8_t*>(unit, kUnitAttackOffset)) {
            const std::int32_t sel = ReadAt<std::int32_t>(fsm, kFsmSelectedSlotOffset);
            if (sel >= 0 && sel < 4) out.weaponSlot = sel + 1;
            if (const auto* selWep = ReadAt<const std::uint8_t*>(fsm, kFsmSelectedWeaponOffset)) {
                out.weaponId = ReadAt<std::uint32_t>(selWep, 0);
            }
            const auto curState = ReadAt<std::uintptr_t>(fsm, kFsmCurrentStateOffset);
            const auto pendState = ReadAt<std::uintptr_t>(fsm, kFsmPendingStateOffset);
            const auto busy = [&](std::size_t off) {
                return StateMatchesOffset(fsm, curState, off) || StateMatchesOffset(fsm, pendState, off);
            };
            out.specialBusy = busy(0x098) || busy(0x0AC) || busy(0x0C0) || busy(0x0D4) ||
                              busy(0x0E8) || busy(0x0FC) || busy(0x1D8) || busy(0x1EC);
            out.meleeBusy = busy(0x048) || busy(0x05C) || busy(0x070) || busy(0x084) ||
                            busy(0x098) || busy(0x0E8) || busy(0x0FC) || busy(0x1D8) || busy(0x1EC);

            const std::uintptr_t bankOff =
                ReadAt<std::uint8_t>(unit, kUnitAltBankFlagOffset) != 0 ? kAttackAltBankOffset : kAttackStdBankOffset;
            for (std::size_t i = 0; i < 4; ++i) {
                const auto* slot = fsm + bankOff + i * kAttackSlotStride;
                const auto* wep = ReadAt<const std::uint8_t*>(slot, kLiveSlotWeaponPtrOffset);
                out.weaponIds[i] = wep ? ReadAt<std::uint32_t>(wep, 0) : 0;
                out.weaponAmmo[i] = static_cast<std::int32_t>(ReadAt<std::int16_t>(slot, kLiveSlotAmmoOffset));
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadSkillActive(const std::uint8_t* unit, std::uint32_t skillId) {
    if (!unit || skillId == 0) return false;
    __try {
        for (const std::uintptr_t off : {kUnitSkill1Offset, kUnitSkill2Offset}) {
            const auto* state = ReadAt<const std::uint8_t*>(unit, off);
            if (!state) continue;
            const auto* def = ReadAt<const std::uint8_t*>(state, kSkillDefPtrOffset);
            if (!def || ReadAt<std::uint32_t>(def, 0) != skillId) continue;
            return ReadAt<std::uint8_t>(state, kSkillActiveByteOffset) == 1;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplySlotReloadSeh(std::uint8_t* unit, std::uint32_t slot1Based, std::int32_t ammo, std::int32_t cooldownTicks) {
    if (!unit || slot1Based < 1 || slot1Based > 3) return false;
    __try {
        auto* fsm = ReadAt<std::uint8_t*>(unit, kUnitAttackOffset);
        if (!fsm) return false;
        const std::uintptr_t bankOff =
            ReadAt<std::uint8_t>(unit, kUnitAltBankFlagOffset) != 0 ? kAttackAltBankOffset : kAttackStdBankOffset;
        auto* slot = fsm + bankOff + static_cast<std::size_t>(slot1Based - 1) * kAttackSlotStride;
        WriteAt<std::int16_t>(slot, kLiveSlotAmmoOffset, static_cast<std::int16_t>(ammo));
        WriteAt<std::int16_t>(slot, kLiveSlotCooldownOffset, static_cast<std::int16_t>(cooldownTicks));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyNodeVisibilitySeh(std::uint8_t* unit, const char* nodeName, bool visible) {
    if (!unit || !g_modelFindNode || !nodeName || nodeName[0] == '\0') return false;
    wchar_t wbuf[32]{};
    const int converted = MultiByteToWideChar(CP_ACP, 0, nodeName, -1, wbuf, 32);
    if (converted <= 1) return false;
    const std::uint32_t len = static_cast<std::uint32_t>(converted - 1);
    Msvc9Wstring wstr{};
    if (len < 8) {
        std::memcpy(wstr.bx.buf, wbuf, (len + 1) * sizeof(wchar_t));
        wstr.res = 7;
    } else {
        wstr.bx.ptr = wbuf;
        wstr.res = len;
    }
    wstr.size = len;
    __try {
        void* modelPtr = ReadAt<void*>(unit, kUnitModelOffset);
        if (!modelPtr) return false;
        void* node = g_modelFindNode(modelPtr, &wstr);
        if (!node) return false;
        WriteAt<std::uint8_t>(node, kModelNodeHiddenByteOffset, visible ? 0u : 1u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SendClientSignalPacket(std::uint32_t senderPilotId, std::uint8_t signalId,
                            std::uint8_t arg, std::uint32_t targetPilotId) {
    if (!g_netSessionGet || !g_netSendPacket || senderPilotId == 0) return false;
    __try {
        void* session = g_netSessionGet();
        if (!session) return false;
        void* socketObj = ReadAt<void*>(session, 0x14);
        if (!socketObj) return false;

#pragma pack(push, 1)
        struct UnitScriptSignalPacket {
            std::uint16_t opcode = 0x0639;
            std::uint32_t zero = 0;
            std::uint32_t senderPilot = 0;
            std::uint32_t targetPilot = 0;
            std::uint8_t signalId = 0;
            std::uint8_t arg = 0;
            std::uint8_t marker = kScriptSignalSlotMarker;
        };
#pragma pack(pop)
        static_assert(sizeof(UnitScriptSignalPacket) == 0x11, "signal packet must be 17 bytes");

        UnitScriptSignalPacket pkt{};
        pkt.senderPilot = senderPilotId;
        pkt.targetPilot = targetPilotId;
        pkt.signalId = signalId;
        pkt.arg = arg;

        const std::int32_t count = ReadAt<std::int32_t>(session, 0x58);
        const std::int32_t bytes = ReadAt<std::int32_t>(session, 0x5C);
        WriteAt<std::int32_t>(session, 0x58, count + 1);
        WriteAt<std::int32_t>(session, 0x5C, bytes + static_cast<std::int32_t>(sizeof(pkt)));
        return g_netSendPacket(session, socketObj, &pkt, static_cast<int>(sizeof(pkt)), 0) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

class ClientScriptBridge final : public ScriptHostBridge {
public:
    ClientScriptBridge(std::uint8_t* unit, ClientActorTracker& tracker,
                       const ScriptUnitSnapshot& snap, const std::vector<std::uint8_t*>& observed)
        : unit_(unit), tracker_(tracker), snap_(snap), observed_(observed) {}

    std::uint64_t NowMs() override { return GetTickCount64(); }

    void Log(int level, const char* scriptId, const char* message) override {
        if (!g_api || !g_api->Log) return;
        const int sdgoLevel = (level >= 3) ? SDGO_LOG_ERROR : (level == 2 ? SDGO_LOG_WARN : SDGO_LOG_INFO);
        g_api->Log(g_mod, sdgoLevel, "unit_script[client:%s]: %s",
                   scriptId ? scriptId : "", message ? message : "");
    }

    bool GetUnit(ScriptUnitSnapshot& out) override {
        out = snap_;
        return true;
    }

    bool HasSkill(std::uint32_t skillId) override {
        return TryReadSkillActive(unit_, skillId);
    }

    void GetActors(bool enemies, float maxRadius, std::vector<ScriptActorSnapshot>& out) override {
        out.clear();
        if (!snap_.pilotId || snap_.team == 0) return;
        for (std::uint8_t* candidate : observed_) {
            if (!candidate || candidate == unit_) continue;
            ScriptUnitSnapshot other{};
            if (!TryReadSnapshot(candidate, 0, other) || !other.alive || !other.pilotId) continue;
            if (other.pilotId == snap_.pilotId || other.team == 0) continue;
            const bool isEnemy = (other.team != snap_.team);
            if (isEnemy != enemies) continue;
            const float dx = other.x - snap_.x;
            const float dy = other.y - snap_.y;
            const float dz = other.z - snap_.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!std::isfinite(dist)) continue;
            if (maxRadius > 0.0f && dist > maxRadius) continue;
            ScriptActorSnapshot row{};
            row.pilotId = other.pilotId;
            row.unitId = other.unitId;
            row.hp = other.hp;
            row.maxHp = other.maxHp;
            row.team = other.team;
            row.alive = other.alive;
            row.hasPosition = true;
            row.x = other.x;
            row.y = other.y;
            row.z = other.z;
            row.distance = dist;
            out.push_back(row);
        }
        std::sort(out.begin(), out.end(), [](const ScriptActorSnapshot& a, const ScriptActorSnapshot& b) {
            return a.distance < b.distance;
        });
    }

    bool RequestForm(std::uint32_t targetUnitId) override {
        if (!snap_.localPlayer || !targetUnitId || targetUnitId == snap_.unitId) return false;
        void* move = nullptr;
        std::uint32_t nativeTarget = 0;
        __try {
            move = ReadAt<void*>(unit_, kUnitMoveOffset);
            if (const auto* rec = ReadAt<const std::uint8_t*>(unit_, kUnitRecordOffset)) {
                nativeTarget = ReadAt<std::uint32_t>(rec, kUnitRecordTransformOffset);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
        if (!move) return false;
        const bool queued = conditional_forms::QueueScriptedTarget(move, targetUnitId);
        if (!queued && nativeTarget != targetUnitId) return false;
        const bool prevFlag = g_inScriptRequestForm;
        g_inScriptRequestForm = true;
        const bool ok = unit_stages::RequestNativeTransform(move);
        g_inScriptRequestForm = prevFlag;
        if (!ok && queued) {
            conditional_forms::Cancel(move);
        }
        if (g_api && g_mod) {
            g_api->Log(g_mod, SDGO_LOG_INFO, "unit-scripts client request_form: %lu -> %lu ok=%d",
                       static_cast<unsigned long>(snap_.unitId),
                       static_cast<unsigned long>(targetUnitId),
                       ok ? 1 : 0);
        }
        return ok;
    }

    bool SetSlotReload(std::uint32_t slot, std::int32_t ammo, std::int32_t cooldownTicks) override {
        if (!snap_.localPlayer) return false;
        return ApplySlotReloadSeh(unit_, slot, ammo, cooldownTicks);
    }

    bool SetSlotBlocked(std::uint32_t slot, bool blocked) override {
        if (slot < 1 || slot > 3) return false;
        tracker_.blockedSlots[slot - 1] = blocked;
        return true;
    }

    bool SetNodeVisible(const char* nodeName, bool visible) override {
        return ApplyNodeVisibilitySeh(unit_, nodeName, visible);
    }

    bool SendSignal(std::uint8_t signalId, std::uint8_t arg, std::uint32_t targetPilotId) override {
        if (!snap_.localPlayer || !snap_.pilotId) return false;
        const ULONGLONG now = GetTickCount64();
        if (tracker_.lastSignalMs != 0 && now >= tracker_.lastSignalMs &&
            (now - tracker_.lastSignalMs) < kSignalMinIntervalMs) {
            return false;
        }
        if (!SendClientSignalPacket(snap_.pilotId, signalId, arg, targetPilotId)) return false;
        tracker_.lastSignalMs = now;
        return true;
    }

private:
    std::uint8_t* unit_;
    ClientActorTracker& tracker_;
    const ScriptUnitSnapshot& snap_;
    const std::vector<std::uint8_t*>& observed_;
};

bool LoadOptionalBundle(const std::wstring& dir, std::uint32_t catalogHash,
                        ScriptBundle& merged, std::string& error) {
    if (dir.empty()) return true;
    const std::wstring path = dir + L"\\unit-scripts.bin";
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) return true;
    ScriptBundle part;
    if (!part.LoadFile(path, error, catalogHash)) return false;
    return merged.MergeFrom(part, error);
}

} // namespace

bool Attach(const SdgoApi* api, SdgoMod* mod,
            const std::wstring& primaryDir, std::uint32_t primaryCatalogHash,
            const std::wstring& presetDir, std::uint32_t presetCatalogHash) {
    g_api = api;
    g_mod = mod;
    g_enabled = false;
    g_vm.reset();
    if (!api || !mod) return true;

    ScriptBundle merged;
    std::string error;
    if (!LoadOptionalBundle(primaryDir, primaryCatalogHash, merged, error) ||
        !LoadOptionalBundle(presetDir, presetCatalogHash, merged, error)) {
        api->Log(mod, SDGO_LOG_ERROR, "unit-scripts client bundle rejected: %s", error.c_str());
        return false;
    }
    if (merged.Empty()) return true;

    auto vm = std::make_unique<UnitScriptVm>(kSideClient);
    if (!vm->LoadBundle(merged, error)) {
        api->Log(mod, SDGO_LOG_ERROR, "unit-scripts client VM initialization failed: %s", error.c_str());
        return false;
    }

    if (api->host_base) {
        g_netSessionGet = reinterpret_cast<NetSessionGetFn>(api->Symbol(mod, "unit_catalog.net_session_get"));
        g_netSendPacket = reinterpret_cast<NetSendPacketFn>(api->Symbol(mod, "unit_catalog.net_send_packet"));
        g_unitListEnsure = reinterpret_cast<UnitListEnsureFn>(api->Symbol(mod, "unit_catalog.unit_list_ensure"));
        g_pilotIdLookup = reinterpret_cast<PilotIdLookupFn>(api->Symbol(mod, "unit_catalog.pilot_id_lookup"));
        g_modelFindNode = reinterpret_cast<ModelFindNodeFn>(api->Symbol(mod, "unit_catalog.model_find_node"));
    }

    AcquireSRWLockExclusive(&g_lock);
    g_vm = std::move(vm);
    g_actors.clear();
    g_observed.clear();
    g_enabled = true;
    ReleaseSRWLockExclusive(&g_lock);

    combat_mechanics_client::ClientScriptHooks hooks{};
    hooks.observeUnit = &ObserveUnit;
    hooks.isSlotBlocked = &IsSlotBlocked;
    hooks.canTransform = &CanTransform;
    combat_mechanics_client::SetClientScriptHooks(hooks);

    const auto state = ReadState();
    api->Log(mod, SDGO_LOG_INFO, "unit-scripts client runtime active: %u bundle entries, %u client scripts loaded",
             state.script_count, state.loaded_count);
    return true;
}

bool Enabled() noexcept { return g_enabled; }

void ObserveUnit(std::uint8_t* unit) {
    if (!g_enabled || !unit) return;
    AcquireSRWLockExclusive(&g_lock);
    if (std::find(g_observed.begin(), g_observed.end(), unit) == g_observed.end()) {
        if (g_observed.size() >= 128) g_observed.erase(g_observed.begin());
        g_observed.push_back(unit);
    }
    ReleaseSRWLockExclusive(&g_lock);
}

void Tick(std::uint8_t* localUnit) {
    if (!g_enabled || !localUnit) return;
    AcquireSRWLockExclusive(&g_lock);
    if (!g_vm) {
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    auto& tracker = g_actors[localUnit];
    ScriptUnitSnapshot snap{};
    if (!TryReadSnapshot(localUnit, tracker.enteredFormMs, snap)) {
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    if (!g_vm->HasUnit(snap.unitId) && !g_vm->HasUnit(snap.rootUnitId)) {
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    const std::uint32_t scriptUnitId = g_vm->HasUnit(snap.unitId) ? snap.unitId : snap.rootUnitId;
    const auto actorKey = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(localUnit));
    const ULONGLONG now = GetTickCount64();
    const std::vector<std::uint8_t*> observedCopy = g_observed;
    ClientScriptBridge bridge(localUnit, tracker, snap, observedCopy);

    if (!tracker.initialized || (snap.alive && !tracker.wasAlive)) {
        tracker.initialized = true;
        tracker.wasAlive = snap.alive;
        tracker.pilotId = snap.pilotId;
        tracker.rootUnitId = snap.rootUnitId;
        tracker.currentUnitId = snap.unitId;
        tracker.enteredFormMs = now;
        tracker.lastTickMs = now;
        tracker.primedWeapons = false;
        tracker.wasSpecialBusy = snap.specialBusy;
        for (bool& b : tracker.blockedSlots) b = false;
        if (snap.alive) {
            if (g_api && g_mod) {
                g_api->Log(g_mod, SDGO_LOG_INFO, "unit-scripts client actor attached: root=%lu unit=%lu pilot=%lu",
                           static_cast<unsigned long>(snap.rootUnitId),
                           static_cast<unsigned long>(snap.unitId),
                           static_cast<unsigned long>(snap.pilotId));
            }
            g_vm->OnSpawn(actorKey, scriptUnitId, bridge);
        }
    } else if (tracker.wasAlive && !snap.alive) {
        tracker.wasAlive = false;
        tracker.primedWeapons = false;
        tracker.wasSpecialBusy = false;
        for (bool& b : tracker.blockedSlots) b = false;
        g_vm->OnDeath(actorKey, scriptUnitId, bridge);
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }

    if (snap.alive && tracker.currentUnitId != 0 && tracker.currentUnitId != snap.unitId) {
        const std::uint32_t prev = tracker.currentUnitId;
        tracker.currentUnitId = snap.unitId;
        tracker.enteredFormMs = now;
        tracker.primedWeapons = false;
        for (bool& b : tracker.blockedSlots) b = false;
        g_vm->OnFormChange(actorKey, scriptUnitId, {prev, snap.unitId}, bridge);
        if (g_api && g_mod) {
            g_api->Log(g_mod, SDGO_LOG_INFO, "unit-scripts client form change: %lu -> %lu",
                       static_cast<unsigned long>(prev), static_cast<unsigned long>(snap.unitId));
        }
    }

    if (snap.alive) {
        if (tracker.primedWeapons) {
            for (std::uint32_t i = 0; i < 3; ++i) {
                if (snap.weaponIds[i] != 0 &&
                    snap.weaponIds[i] == tracker.lastWeaponIds[i] &&
                    snap.weaponAmmo[i] >= 0 &&
                    snap.weaponAmmo[i] < tracker.lastWeaponAmmo[i]) {
                    ScriptWeaponFireEvent ev{};
                    ev.slot = i + 1;
                    ev.weaponId = snap.weaponIds[i];
                    ev.ammoBefore = tracker.lastWeaponAmmo[i];
                    ev.ammoAfter = snap.weaponAmmo[i];
                    g_vm->OnWeaponFire(actorKey, scriptUnitId, ev, bridge);
                }
            }
            if (snap.specialBusy && !tracker.wasSpecialBusy) {
                ScriptWeaponFireEvent ev{};
                ev.slot = 4;
                ev.weaponId = snap.weaponIds[3];
                ev.ammoBefore = 1;
                ev.ammoAfter = 0;
                g_vm->OnWeaponFire(actorKey, scriptUnitId, ev, bridge);
            }
        }
        for (std::size_t i = 0; i < 4; ++i) {
            tracker.lastWeaponIds[i] = snap.weaponIds[i];
            tracker.lastWeaponAmmo[i] = snap.weaponAmmo[i];
        }
        tracker.wasSpecialBusy = snap.specialBusy;
        tracker.primedWeapons = true;

        if (now >= tracker.lastTickMs && (now - tracker.lastTickMs) >= kTickMinIntervalMs) {
            const auto dtMs = static_cast<std::uint32_t>((std::min<ULONGLONG>)(now - tracker.lastTickMs, 1000ull));
            tracker.lastTickMs = now;
            g_vm->OnTick(actorKey, scriptUnitId, dtMs, bridge);
        }
    }

    ReleaseSRWLockExclusive(&g_lock);
}

void Forget(std::uint8_t* unit) {
    if (!g_enabled || !unit) return;
    SdgoUnitScriptsStateV1 stats{};
    bool hadActor = false;
    AcquireSRWLockExclusive(&g_lock);
    hadActor = g_actors.erase(unit) > 0;
    g_observed.erase(std::remove(g_observed.begin(), g_observed.end(), unit), g_observed.end());
    if (g_vm) {
        if (hadActor) stats = g_vm->ReadState();
        g_vm->ResetActor(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(unit)));
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (hadActor && g_api && g_mod) {
        g_api->Log(g_mod, SDGO_LOG_INFO,
                   "unit-scripts client actor released: calls=%llu actions=%llu errors=%llu budget_aborts=%llu",
                   static_cast<unsigned long long>(stats.callback_calls),
                   static_cast<unsigned long long>(stats.actions_executed),
                   static_cast<unsigned long long>(stats.runtime_errors),
                   static_cast<unsigned long long>(stats.budget_aborts));
    }
}

bool CanTransform(std::uint8_t* unit, std::uint32_t fromUnitId,
                  std::uint32_t toUnitId, bool isManual) {
    if (!g_enabled || !unit || !fromUnitId) return true;
    if (isManual && g_inScriptRequestForm) return true;
    AcquireSRWLockExclusive(&g_lock);
    if (!g_vm || !g_vm->HasUnit(fromUnitId)) {
        ReleaseSRWLockExclusive(&g_lock);
        return true;
    }
    auto& tracker = g_actors[unit];
    ScriptUnitSnapshot snap{};
    if (!TryReadSnapshot(unit, tracker.enteredFormMs, snap)) {
        ReleaseSRWLockExclusive(&g_lock);
        return true;
    }
    const auto actorKey = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(unit));
    const std::vector<std::uint8_t*> observedCopy = g_observed;
    ClientScriptBridge bridge(unit, tracker, snap, observedCopy);
    const bool allow = g_vm->OnCanTransform(actorKey, fromUnitId, {fromUnitId, toUnitId, isManual}, bridge);
    ReleaseSRWLockExclusive(&g_lock);
    return allow;
}

bool HasUnitScript(std::uint32_t rootUnitId, std::uint32_t currentUnitId) noexcept {
    if (!g_enabled) return false;
    AcquireSRWLockShared(&g_lock);
    const bool has = g_vm && (g_vm->HasUnit(currentUnitId) || g_vm->HasUnit(rootUnitId));
    ReleaseSRWLockShared(&g_lock);
    return has;
}

bool IsSlotBlocked(std::uint8_t* unit, std::uint32_t slotIndexZeroBased) {
    if (!g_enabled || !unit || slotIndexZeroBased >= 3) return false;
    AcquireSRWLockShared(&g_lock);
    const auto it = g_actors.find(unit);
    const bool blocked = (it != g_actors.end()) && it->second.blockedSlots[slotIndexZeroBased];
    ReleaseSRWLockShared(&g_lock);
    return blocked;
}

SdgoUnitScriptsStateV1 ReadState() noexcept {
    AcquireSRWLockShared(&g_lock);
    SdgoUnitScriptsStateV1 state{};
    if (g_vm) {
        state = g_vm->ReadState();
    } else {
        state.size = sizeof(state);
        state.version = 1u;
        state.side = kSideClient;
    }
    ReleaseSRWLockShared(&g_lock);
    return state;
}

} // namespace sdgo::unit_scripts_client

extern "C" __declspec(dllexport) int __cdecl SdgoReadUnitScriptsStateV1(SdgoUnitScriptsStateV1* output) {
    if (!output || output->size != sizeof(*output) || output->version != 1u) return 0;
    *output = sdgo::unit_scripts_client::ReadState();
    return 1;
}
