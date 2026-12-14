#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "unit_scripts_host.h"
#include "combat_mechanics_gate.h"
#include "native_form_gate.h"
#include "sdgo/mission_ai_lifecycle.h"
#include "sdgo/native_unit_form_bank.h"

namespace unit_catalog_server {

namespace {

using namespace sdgo::unit_scripts;

constexpr std::size_t kRoomPilotsOffset = 0x3CE4;
constexpr std::size_t kPilotStride = 0x1F54;
constexpr std::size_t kPilotTeamOffset = 0x0004;
constexpr std::size_t kPilotSpOffset = 0x0005;
constexpr std::size_t kPilotStateOffset = 0x0009;
constexpr std::size_t kPilotFormOffset = 0x033C;
constexpr std::size_t kPilotUnitsOffset = 0x0340;
constexpr std::size_t kUnitStride = 0x0658;
constexpr std::size_t kUnitMaxHpOffset = 0x0004;
constexpr std::size_t kUnitHpOffset = 0x0034;
constexpr std::size_t kUnitSelectedSlotOffset = 0x003C;
constexpr std::size_t kUnitSelectedWeaponOffset = 0x0040;
constexpr std::size_t kUnitSkillLatchOffset = 0x0044;
constexpr std::size_t kUnitSkillDefOffset = 0x0048;
constexpr std::size_t kUnitActiveBankOffset = 0x0060;
constexpr std::size_t kUnitBankBaseOffset = 0x0064;
constexpr std::size_t kUnitBankStride = 0x02F0;
constexpr std::size_t kBankShieldOffset = 0x0004;
constexpr std::size_t kWeaponSpecialFeatureOffset = 0x0053;
constexpr std::uint32_t kHumanSlotLimit = 12;
constexpr std::uint32_t kTotalSlotLimit = 22;
constexpr std::uint8_t kScriptSignalSlotMarker = 0xFEu;
constexpr ULONGLONG kServerTickMinIntervalMs = 45ull;

using RoomTickFn = int(__thiscall*)(std::uint8_t* room, std::uint32_t nowSec);
using BattleEndFn = void(__thiscall*)(std::uint8_t* room, std::uint16_t a, std::uint16_t b, int nowSec);
using ReleasePilotsFn = void(__thiscall*)(std::uint8_t* room);
using BroadcastFn = int(__thiscall*)(std::uint8_t* room, std::uint8_t* packet, std::uint32_t len, std::uint32_t* sent);
using AcceptedDamageFn = std::uint32_t(__thiscall*)(
    std::uint8_t* room, std::uint32_t nowSec, std::uint32_t attackerSlot, std::uint8_t* attackerPilot,
    std::uint8_t* weaponDef, std::uint32_t targetState, std::uint32_t targetPilotId,
    std::uint32_t proposedDamage, std::uint16_t stun, std::uint8_t calcFlag,
    std::uint32_t extra, std::uint8_t part, std::uint32_t attackType);
using StealFunnelHandlerFn = int(__thiscall*)(void* proc, int socketIndex, const std::uint8_t* packet);
using PilotMapFindFn = int(__thiscall*)(void* map, const std::uint32_t* key, std::uint32_t* value);
using LockRoomFn = std::uint8_t*(__thiscall*)(void* proc, std::uint32_t roomIndex, std::uint16_t tag);
using UnlockRoomFn = void(__thiscall*)(void* proc, std::uint32_t roomIndex);
using WeaponFindFn = const void*(__thiscall*)(void* registry, std::uint32_t id);

struct DeferredAction {
    enum class Kind : std::uint8_t { SetHp, HealPercent, DealDamage, ApplyEffect, RequestForm };
    Kind kind = Kind::SetHp;
    std::uint32_t sourceSlot = 0;
    std::uint32_t sourcePilotId = 0;
    std::uint32_t targetPilotId = 0;
    std::uint32_t value = 0;
    std::uint32_t weaponId = 0;
};

struct ServerActorTracker {
    std::uint32_t pilotId = 0;
    std::uint32_t rootUnitId = 0;
    std::uint32_t currentUnitId = 0;
    bool initialized = false;
    bool wasAlive = false;
    ULONGLONG enteredFormMs = 0;
    ULONGLONG lastTickMs = 0;
};

struct RoomState {
    std::uint32_t lastNowSec = 0;
    std::unordered_map<std::uint32_t, ServerActorTracker> actors; // keyed by humanSlot 0..11
    std::vector<DeferredAction> deferred;
};

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
const sdgo::skill_identity::Lookup* g_skills = nullptr;
bool g_enabled = false;
std::unique_ptr<UnitScriptVm> g_vm;
SRWLOCK g_lock = SRWLOCK_INIT;
std::unordered_map<void*, RoomState> g_rooms;

void* g_waitRoomProc = nullptr;
void* g_weaponRegistry = nullptr;
WeaponFindFn g_weaponFind = nullptr;
const void* g_mapHash = nullptr;
const void* g_mapCompare = nullptr;

RoomTickFn g_roomTickOrig = nullptr;
BattleEndFn g_battleEndOrig = nullptr;
ReleasePilotsFn g_releasePilotsOrig = nullptr;
BroadcastFn g_broadcast = nullptr;
AcceptedDamageFn g_acceptedDamageOrig = nullptr;
StealFunnelHandlerFn g_stealFunnelOrig = nullptr;
PilotMapFindFn g_pilotMapFind = nullptr;
LockRoomFn g_lockRoom = nullptr;
UnlockRoomFn g_unlockRoom = nullptr;

thread_local bool g_inScriptDealDamage = false;

template <typename T>
bool SafeRead(const void* base, std::size_t off, T& out) noexcept {
    if (!base) return false;
    __try {
        std::memcpy(&out, static_cast<const std::uint8_t*>(base) + off, sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <typename T>
bool SafeWrite(void* base, std::size_t off, const T& val) noexcept {
    if (!base) return false;
    __try {
        std::memcpy(static_cast<std::uint8_t*>(base) + off, &val, sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::uint64_t MakeActorKey(const void* room, std::uint32_t slot, std::uint32_t pilotId) noexcept {
    const auto r = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(room));
    return (r << 32) ^ (static_cast<std::uint64_t>(slot) << 24) ^ static_cast<std::uint64_t>(pilotId);
}

bool WeaponRegistryReady() noexcept {
    if (!g_weaponRegistry || !g_weaponFind || !g_mapHash || !g_mapCompare) return false;
    const auto* map = static_cast<const std::uint8_t*>(g_weaponRegistry) + 0x18;
    std::uint32_t sizeField = 0, hashPtr = 0, cmpPtr = 0, buckets = 0, tablePtr = 0;
    return SafeRead(map, 0x08, sizeField) && sizeField == 4 &&
           SafeRead(map, 0x14, hashPtr) && hashPtr == reinterpret_cast<std::uintptr_t>(g_mapHash) &&
           SafeRead(map, 0x18, cmpPtr) && cmpPtr == reinterpret_cast<std::uintptr_t>(g_mapCompare) &&
           SafeRead(map, 0x1C, buckets) && buckets > 0 && buckets <= 1048576u &&
           SafeRead(map, 0x20, tablePtr) && tablePtr != 0;
}

const std::uint8_t* SafeFindWeapon(std::uint32_t weaponId) noexcept {
    if (!weaponId) return nullptr;
    __try {
        if (!WeaponRegistryReady()) return nullptr;
        const auto* rec = static_cast<const std::uint8_t*>(g_weaponFind(g_weaponRegistry, weaponId));
        if (!WeaponRegistryReady() || !rec) return nullptr;
        return sdgo::unit_forms::Read32(rec) == weaponId ? rec : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

struct LiveServerSlot {
    std::uint32_t slotIndex = 0;
    std::uint8_t* pilot = nullptr;
    std::uint8_t* unit = nullptr;
    std::uint8_t* bank = nullptr;
    std::uint32_t pilotId = 0;
    std::uint8_t team = 0;
    std::int32_t sp = 0;
    std::uint32_t pilotState = 0;
    std::uint32_t rootUnitId = 0;
    std::uint32_t activeUnitId = 0;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 0;
    std::uint32_t shield = 0;
    std::uint32_t selectedSlot = 0;
    std::uint32_t selectedWeapon = 0;
    std::uint32_t weaponIds[4]{};
};

bool ReadLiveServerSlot(std::uint8_t* room, std::uint32_t slotIndex, LiveServerSlot& out) noexcept {
    out = {};
    if (!room || slotIndex >= kTotalSlotLimit) return false;
    auto* pilot = room + kRoomPilotsOffset + static_cast<std::size_t>(slotIndex) * kPilotStride;
    std::uint32_t pilotId = 0;
    if (!SafeRead(pilot, 0, pilotId) || pilotId == 0) return false;
    std::uint8_t form = 0;
    if (!SafeRead(pilot, kPilotFormOffset, form) || form >= 4) return false;
    auto* unit = pilot + kPilotUnitsOffset + static_cast<std::size_t>(form) * kUnitStride;
    std::uint32_t rootId = 0, hp = 0, maxHp = 0, maxHpAlt = 0, activeBank = 0;
    if (!SafeRead(unit, 0, rootId) || rootId == 0 ||
        !SafeRead(unit, kUnitMaxHpOffset, maxHp) ||
        !SafeRead(unit, kUnitHpOffset, hp) ||
        !SafeRead(unit, kUnitActiveBankOffset, activeBank) || activeBank > 1) {
        return false;
    }
    if (maxHp == 0 && SafeRead(unit, 0x0038, maxHpAlt)) {
        maxHp = maxHpAlt;
    }
    auto* bank = unit + kUnitBankBaseOffset + static_cast<std::size_t>(activeBank) * kUnitBankStride;
    std::uint32_t activeId = 0, shield = 0;
    if (!SafeRead(bank, 0, activeId) || activeId == 0) return false;
    SafeRead(bank, kBankShieldOffset, shield);

    out.slotIndex = slotIndex;
    out.pilot = pilot;
    out.unit = unit;
    out.bank = bank;
    out.pilotId = pilotId;
    SafeRead(pilot, kPilotTeamOffset, out.team);
    SafeRead(pilot, kPilotSpOffset, out.sp);
    SafeRead(pilot, kPilotStateOffset, out.pilotState);
    out.rootUnitId = rootId;
    out.activeUnitId = activeId;
    out.hp = hp;
    out.maxHp = maxHp;
    out.shield = shield;
    SafeRead(unit, kUnitSelectedSlotOffset, out.selectedSlot);
    SafeRead(unit, kUnitSelectedWeaponOffset, out.selectedWeapon);
    for (std::size_t i = 0; i < 4; ++i) {
        std::uint8_t* wepPtr = nullptr;
        if (SafeRead(bank, 0x0C + i * 0x94, wepPtr) && wepPtr) {
            SafeRead(wepPtr, 0, out.weaponIds[i]);
        }
    }
    return true;
}

bool FindPilotInRoom(std::uint8_t* room, std::uint32_t pilotId, LiveServerSlot& out) noexcept {
    if (!room || !pilotId) return false;
    for (std::uint32_t s = 0; s < kTotalSlotLimit; ++s) {
        if (ReadLiveServerSlot(room, s, out) && out.pilotId == pilotId) return true;
    }
    return false;
}

bool ObserveServerSkill(const std::uint8_t* unit, std::uint32_t skillId) noexcept {
    if (!unit || !skillId || !g_skills) return false;
    const void* expected = g_skills->find(skillId);
    if (!expected) return false;
    __try {
        for (std::size_t i = 0; i < 4; ++i) {
            const auto* def = reinterpret_cast<const std::uint8_t*>(
                sdgo::unit_forms::Read32(unit + kUnitSkillDefOffset + i * 4));
            if (!def || sdgo::unit_forms::Read32(def) != skillId) continue;
            if (def != expected) return false;
            return unit[kUnitSkillLatchOffset + i] == 1;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::uint32_t PickNeutralWeaponId(const LiveServerSlot& slot) noexcept {
    for (std::uint32_t wid : slot.weaponIds) {
        if (!wid) continue;
        const auto* rec = SafeFindWeapon(wid);
        if (!rec) continue;
        std::uint32_t feat = 0;
        if (SafeRead(rec, kWeaponSpecialFeatureOffset, feat) && feat == 0) return wid;
    }
    for (std::uint32_t wid : slot.weaponIds) {
        if (wid && SafeFindWeapon(wid)) return wid;
    }
    return 0;
}

bool IsWeaponAuthorized(const ScriptEntry* entry, const LiveServerSlot& source, std::uint32_t weaponId) noexcept {
    if (!weaponId) return false;
    if (entry && entry->HasAuxWeapon(weaponId)) return true;
    for (std::uint32_t wid : source.weaponIds) {
        if (wid == weaponId) return true;
    }
    return false;
}

#pragma pack(push, 1)
struct BattleHitNotifyEntry {
    std::uint32_t targetPilotId = 0;
    std::uint32_t newHp = 0;
    std::uint32_t targetSp = 0;
    std::uint32_t shieldHp = 0;
    std::uint8_t pilotState = 1;
    std::uint8_t partIndex = 0;
};
struct BattleHitNotifyPacket {
    std::uint16_t opcode = 0x0779;
    std::uint32_t recipient = 0;
    std::uint32_t attackerPilotId = 0;
    std::uint8_t attackFlag = 0;
    std::int32_t attackerSp = 0;
    std::uint32_t weaponId = 0;
    std::uint32_t attackInfo = 0;
    std::uint8_t count = 0;
    BattleHitNotifyEntry entries[12]{};
};
struct BattleDeathNotifyEntry {
    std::uint32_t targetPilotId = 0;
    std::uint8_t partFlag = 0;
    std::int32_t killerSp = 0;
    std::uint8_t flag1 = 1;
    std::uint8_t flag2 = 0;
};
struct BattleDeathNotifyPacket {
    std::uint16_t opcode = 0x0570;
    std::uint32_t recipient = 0;
    std::uint32_t attackerPilotId = 0;
    std::uint8_t attackerModeFlag = 0;
    std::uint8_t count = 0;
    BattleDeathNotifyEntry entries[12]{};
};
#pragma pack(pop)
static_assert(sizeof(BattleHitNotifyPacket) == 0xF0, "0x0779 packet must be 0xF0 bytes");
static_assert(sizeof(BattleDeathNotifyPacket) == 0x90, "0x0570 packet must be 0x90 bytes");

bool BroadcastHitNotice(std::uint8_t* room, const LiveServerSlot& attacker,
                        const LiveServerSlot& target, std::uint32_t weaponId,
                        std::uint32_t hpToReport) noexcept {
    if (!g_broadcast || !room || !weaponId) return false;
    BattleHitNotifyPacket pkt{};
    pkt.attackerPilotId = attacker.pilotId;
    pkt.attackFlag = 0;
    pkt.attackerSp = attacker.sp;
    pkt.weaponId = weaponId;
    pkt.attackInfo = 0;
    pkt.count = 1;
    pkt.entries[0].targetPilotId = target.pilotId;
    pkt.entries[0].newHp = hpToReport;
    pkt.entries[0].targetSp = static_cast<std::uint32_t>(target.sp >= 0 ? target.sp : 0);
    pkt.entries[0].shieldHp = target.shield;
    pkt.entries[0].pilotState = static_cast<std::uint8_t>(target.pilotState ? target.pilotState : 1);
    pkt.entries[0].partIndex = 0;
    std::uint32_t recipients = 0;
    return g_broadcast(room, reinterpret_cast<std::uint8_t*>(&pkt), sizeof(pkt), &recipients) != 0;
}

bool BroadcastDeathNotice(std::uint8_t* room, const LiveServerSlot& attacker,
                          const LiveServerSlot& target) noexcept {
    if (!g_broadcast || !room) return false;
    BattleDeathNotifyPacket pkt{};
    pkt.attackerPilotId = attacker.pilotId;
    pkt.attackerModeFlag = 0;
    pkt.count = 1;
    pkt.entries[0].targetPilotId = target.pilotId;
    pkt.entries[0].partFlag = 0;
    pkt.entries[0].killerSp = attacker.sp;
    pkt.entries[0].flag1 = 1;
    pkt.entries[0].flag2 = 0;
    std::uint32_t recipients = 0;
    return g_broadcast(room, reinterpret_cast<std::uint8_t*>(&pkt), sizeof(pkt), &recipients) != 0;
}

void InvokeAcceptedDamageSeh(std::uint8_t* room, std::uint32_t nowSec,
                             std::uint32_t sourceSlot, std::uint8_t* sourcePilot,
                             const std::uint8_t* wepDef, std::uint32_t targetState,
                             std::uint32_t targetPilotId, std::uint32_t amount) noexcept {
    __try {
        g_acceptedDamageOrig(
            room, nowSec, sourceSlot, sourcePilot,
            const_cast<std::uint8_t*>(wepDef), targetState, targetPilotId,
            amount, 0, 1, 0, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void ExecuteDeferredActionsLocked(std::uint8_t* room, RoomState& roomState);

class ServerScriptBridge final : public ScriptHostBridge {
public:
    ServerScriptBridge(std::uint8_t* room, RoomState& roomState,
                       const LiveServerSlot& self, ULONGLONG enteredFormMs)
        : room_(room), roomState_(roomState), self_(self), enteredFormMs_(enteredFormMs) {}

    std::uint64_t NowMs() override { return GetTickCount64(); }

    void Log(int level, const char* scriptId, const char* message) override {
        if (!g_api || !g_api->Log) return;
        const int sdgoLevel = (level >= 3) ? SDGO_LOG_ERROR : (level == 2 ? SDGO_LOG_WARN : SDGO_LOG_INFO);
        g_api->Log(g_mod, sdgoLevel, "unit_script[server:%s]: %s",
                   scriptId ? scriptId : "", message ? message : "");
    }

    bool GetUnit(ScriptUnitSnapshot& out) override {
        out = {};
        out.pilotId = self_.pilotId;
        out.rootUnitId = self_.rootUnitId;
        out.unitId = self_.activeUnitId;
        out.hp = static_cast<std::int32_t>(self_.hp);
        out.maxHp = static_cast<std::int32_t>(self_.maxHp);
        out.shield = static_cast<std::int32_t>(self_.shield);
        out.team = self_.team;
        out.alive = self_.hp > 0;
        out.weaponSlot = static_cast<std::int32_t>(self_.selectedSlot + 1);
        out.weaponId = self_.selectedWeapon;
        const ULONGLONG now = GetTickCount64();
        out.formElapsedMs = (enteredFormMs_ > 0 && now >= enteredFormMs_)
                                ? static_cast<std::uint32_t>((std::min<ULONGLONG>)(now - enteredFormMs_, 3600000ull))
                                : 0u;
        for (std::size_t i = 0; i < 4; ++i) {
            out.weaponIds[i] = self_.weaponIds[i];
        }
        return true;
    }

    bool HasSkill(std::uint32_t skillId) override {
        return ObserveServerSkill(self_.unit, skillId);
    }

    void GetActors(bool enemies, float /*maxRadius*/, std::vector<ScriptActorSnapshot>& out) override {
        out.clear();
        for (std::uint32_t s = 0; s < kTotalSlotLimit; ++s) {
            LiveServerSlot other{};
            if (!ReadLiveServerSlot(room_, s, other) || other.hp == 0 || other.pilotId == self_.pilotId) continue;
            const bool isEnemy = (other.team != self_.team);
            if (isEnemy != enemies) continue;
            ScriptActorSnapshot row{};
            row.pilotId = other.pilotId;
            row.unitId = other.activeUnitId;
            row.hp = static_cast<std::int32_t>(other.hp);
            row.maxHp = static_cast<std::int32_t>(other.maxHp);
            row.team = other.team;
            row.alive = true;
            row.hasPosition = false;
            out.push_back(row);
        }
    }

    bool RequestForm(std::uint32_t targetUnitId) override {
        if (roomState_.deferred.size() >= 64) return false;
        roomState_.deferred.push_back({DeferredAction::Kind::RequestForm, self_.slotIndex, self_.pilotId, 0, targetUnitId, 0});
        return true;
    }

    bool SetHp(std::uint32_t newHp) override {
        if (roomState_.deferred.size() >= 64) return false;
        roomState_.deferred.push_back({DeferredAction::Kind::SetHp, self_.slotIndex, self_.pilotId, 0, newHp, 0});
        return true;
    }

    bool HealPercent(std::uint32_t percent) override {
        if (roomState_.deferred.size() >= 64) return false;
        roomState_.deferred.push_back({DeferredAction::Kind::HealPercent, self_.slotIndex, self_.pilotId, 0, percent, 0});
        return true;
    }

    bool DealDamage(std::uint32_t targetPilotId, std::uint32_t amount, std::uint32_t weaponId) override {
        if (roomState_.deferred.size() >= 64) return false;
        roomState_.deferred.push_back({DeferredAction::Kind::DealDamage, self_.slotIndex, self_.pilotId, targetPilotId, amount, weaponId});
        return true;
    }

    bool ApplyEffect(std::uint32_t targetPilotId, std::uint32_t carrierWeaponId) override {
        if (roomState_.deferred.size() >= 64) return false;
        roomState_.deferred.push_back({DeferredAction::Kind::ApplyEffect, self_.slotIndex, self_.pilotId, targetPilotId, 0, carrierWeaponId});
        return true;
    }

private:
    std::uint8_t* room_;
    RoomState& roomState_;
    const LiveServerSlot& self_;
    ULONGLONG enteredFormMs_;
};

void ExecuteDeferredActionsLocked(std::uint8_t* room, RoomState& roomState) {
    if (!room || roomState.deferred.empty()) return;
    for (int pass = 0; pass < 4 && !roomState.deferred.empty(); ++pass) {
        std::vector<DeferredAction> pending;
        pending.swap(roomState.deferred);

        for (const auto& act : pending) {
            LiveServerSlot source{};
            if (!ReadLiveServerSlot(room, act.sourceSlot, source) || source.pilotId != act.sourcePilotId) continue;
            const std::uint32_t scriptUid = g_vm && g_vm->HasUnit(source.activeUnitId)
                                                ? source.activeUnitId
                                                : source.rootUnitId;
            const ScriptEntry* entry = g_vm ? g_vm->FindEntry(scriptUid) : nullptr;
            if (!entry) continue;

            if (act.kind == DeferredAction::Kind::SetHp || act.kind == DeferredAction::Kind::HealPercent) {
                if (source.hp == 0 || source.maxHp == 0) continue;
                std::uint32_t targetHp = act.value;
                if (act.kind == DeferredAction::Kind::HealPercent) {
                    targetHp = (std::max)(1u, static_cast<std::uint32_t>(
                        (static_cast<std::uint64_t>(source.maxHp) * act.value) / 100ull));
                }
                targetHp = std::clamp(targetHp, 1u, source.maxHp);
                if (!SafeWrite(source.unit, kUnitHpOffset, targetHp)) continue;
                source.hp = targetHp;
                const std::uint32_t neutralWep = PickNeutralWeaponId(source);
                if (neutralWep) {
                    BroadcastHitNotice(room, source, source, neutralWep, targetHp);
                }
            } else if (act.kind == DeferredAction::Kind::ApplyEffect) {
                if (!IsWeaponAuthorized(entry, source, act.weaponId)) continue;
                if (!SafeFindWeapon(act.weaponId)) continue;
                LiveServerSlot target{};
                if (!FindPilotInRoom(room, act.targetPilotId, target) || target.hp == 0) continue;
                BroadcastHitNotice(room, source, target, act.weaponId, target.hp);
            } else if (act.kind == DeferredAction::Kind::DealDamage) {
                if (!g_acceptedDamageOrig || !IsWeaponAuthorized(entry, source, act.weaponId)) continue;
                const auto* wepDef = SafeFindWeapon(act.weaponId);
                if (!wepDef) continue;
                LiveServerSlot target{};
                if (!FindPilotInRoom(room, act.targetPilotId, target) || target.hp == 0) continue;
                if (target.pilotId == source.pilotId || target.team == source.team) continue;
                const std::uint32_t hpBefore = target.hp;
                g_inScriptDealDamage = true;
                InvokeAcceptedDamageSeh(
                    room, roomState.lastNowSec, source.slotIndex, source.pilot,
                    wepDef, target.pilotState, target.pilotId, act.value);
                g_inScriptDealDamage = false;

                LiveServerSlot targetAfter{};
                if (FindPilotInRoom(room, act.targetPilotId, targetAfter) && targetAfter.hp < hpBefore) {
                    BroadcastHitNotice(room, source, targetAfter, act.weaponId, targetAfter.hp);
                    if (targetAfter.hp == 0) {
                        BroadcastDeathNotice(room, source, targetAfter);
                    }
                }
            } else if (act.kind == DeferredAction::Kind::RequestForm) {
                if (source.hp == 0 || !entry->HasUnitId(act.value) || act.value == source.activeUnitId) continue;
                const std::uint32_t prevUnit = source.activeUnitId;
                if (ForceServerFormSwap(room, source.slotIndex, source.pilot, source.unit, act.value, g_broadcast)) {
                    if (g_api && g_mod) {
                        g_api->Log(g_mod, SDGO_LOG_INFO, "unit-scripts server forced form swap: pilot=%lu %lu -> %lu",
                                   static_cast<unsigned long>(source.pilotId),
                                   static_cast<unsigned long>(prevUnit),
                                   static_cast<unsigned long>(act.value));
                    }
                    auto& tracker = roomState.actors[source.slotIndex];
                    tracker.currentUnitId = act.value;
                    tracker.enteredFormMs = GetTickCount64();
                    LiveServerSlot updated{};
                    if (g_vm && ReadLiveServerSlot(room, source.slotIndex, updated)) {
                        const std::uint32_t nextScriptUid = g_vm->HasUnit(updated.activeUnitId)
                                                                ? updated.activeUnitId
                                                                : updated.rootUnitId;
                        const std::uint64_t key = MakeActorKey(room, updated.slotIndex, updated.pilotId);
                        ServerScriptBridge bridge(room, roomState, updated, tracker.enteredFormMs);
                        g_vm->OnFormChange(key, nextScriptUid, {prevUnit, act.value}, bridge);
                    }
                }
            }
        }
    }
}

void HandleRoomTick(std::uint8_t* room, std::uint32_t nowSec) {
    if (!g_enabled || !room) return;

    const DWORD savedErr = GetLastError();
    AcquireSRWLockExclusive(&g_lock);
    if (g_vm) {
        auto& rs = g_rooms[room];
        rs.lastNowSec = nowSec;
        ExecuteDeferredActionsLocked(room, rs);

        const ULONGLONG nowMs = GetTickCount64();
        for (std::uint32_t s = 0; s < kHumanSlotLimit; ++s) {
            LiveServerSlot slot{};
            if (!ReadLiveServerSlot(room, s, slot)) continue;
            if ((slot.pilotId & 0x80000000u) != 0) continue;
            const bool hasActive = g_vm->HasUnit(slot.activeUnitId);
            const bool hasRoot = g_vm->HasUnit(slot.rootUnitId);
            if (!hasActive && !hasRoot) continue;
            const std::uint32_t scriptUid = hasActive ? slot.activeUnitId : slot.rootUnitId;
            const std::uint64_t key = MakeActorKey(room, s, slot.pilotId);

            auto& tracker = rs.actors[s];
            const bool alive = slot.hp > 0;
            ServerScriptBridge bridge(room, rs, slot, tracker.enteredFormMs);

            if (!tracker.initialized || tracker.pilotId != slot.pilotId || (alive && !tracker.wasAlive)) {
                tracker.initialized = true;
                tracker.pilotId = slot.pilotId;
                tracker.rootUnitId = slot.rootUnitId;
                tracker.currentUnitId = slot.activeUnitId;
                tracker.wasAlive = alive;
                tracker.enteredFormMs = nowMs;
                tracker.lastTickMs = nowMs;
                if (alive) {
                    if (g_api && g_mod) {
                        g_api->Log(g_mod, SDGO_LOG_INFO,
                                   "unit-scripts server actor attached: slot=%u pilot=%lu root=%lu active=%lu",
                                   static_cast<unsigned>(s),
                                   static_cast<unsigned long>(slot.pilotId),
                                   static_cast<unsigned long>(slot.rootUnitId),
                                   static_cast<unsigned long>(slot.activeUnitId));
                    }
                    g_vm->OnSpawn(key, scriptUid, bridge);
                }
            } else if (tracker.wasAlive && !alive) {
                tracker.wasAlive = false;
                g_vm->OnDeath(key, scriptUid, bridge);
                continue;
            }

            if (alive && tracker.currentUnitId != 0 && tracker.currentUnitId != slot.activeUnitId) {
                const std::uint32_t prev = tracker.currentUnitId;
                tracker.currentUnitId = slot.activeUnitId;
                tracker.enteredFormMs = nowMs;
                g_vm->OnFormChange(key, scriptUid, {prev, slot.activeUnitId}, bridge);
            }

            if (alive && nowMs >= tracker.lastTickMs && (nowMs - tracker.lastTickMs) >= kServerTickMinIntervalMs) {
                const auto dtMs = static_cast<std::uint32_t>((std::min<ULONGLONG>)(nowMs - tracker.lastTickMs, 1000ull));
                tracker.lastTickMs = nowMs;
                g_vm->OnTick(key, scriptUid, dtMs, bridge);
            }
        }
        ExecuteDeferredActionsLocked(room, rs);
    }
    ReleaseSRWLockExclusive(&g_lock);
    SetLastError(savedErr);
}

int __fastcall RoomTickDetour(std::uint8_t* room, void*, std::uint32_t nowSec) {
    const int res = g_roomTickOrig(room, nowSec);
    HandleRoomTick(room, nowSec);
    return res;
}

void CleanupRoom(const void* room) {
    if (!g_enabled || !room) return;
    SdgoUnitScriptsStateV1 stats{};
    bool hadRoom = false;
    AcquireSRWLockExclusive(&g_lock);
    const auto it = g_rooms.find(const_cast<void*>(room));
    if (it != g_rooms.end()) {
        hadRoom = !it->second.actors.empty();
        if (g_vm) {
            if (hadRoom) stats = g_vm->ReadState();
            for (const auto& kv : it->second.actors) {
                g_vm->ResetActor(MakeActorKey(room, kv.first, kv.second.pilotId));
            }
        }
        g_rooms.erase(it);
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (hadRoom && g_api && g_mod) {
        g_api->Log(g_mod, SDGO_LOG_INFO,
                   "unit-scripts server room summary: calls=%llu actions=%llu errors=%llu budget_aborts=%llu",
                   static_cast<unsigned long long>(stats.callback_calls),
                   static_cast<unsigned long long>(stats.actions_executed),
                   static_cast<unsigned long long>(stats.runtime_errors),
                   static_cast<unsigned long long>(stats.budget_aborts));
    }
}

void __fastcall BattleEndDetour(std::uint8_t* room, void*, std::uint16_t a, std::uint16_t b, int nowSec) {
    CleanupRoom(room);
    g_battleEndOrig(room, a, b, nowSec);
}

void HandleAcceptedDamageAfter(
    std::uint8_t* room, std::uint32_t nowSec, std::uint32_t attackerSlot,
    std::uint8_t* attackerPilot, std::uint8_t* weaponDef,
    std::uint32_t targetPilotId, std::uint32_t hpBefore, std::uint32_t hpAfter) {
    if (!g_enabled || g_inScriptDealDamage || !room) {
        return;
    }
    // Drain any deferred actions queued during on_damage_incoming immediately
    // (before waiting for the next BattleServer room tick, even when the attacker
    // is an AI pilot or when incoming damage was cancelled).
    {
        const DWORD savedErr = GetLastError();
        AcquireSRWLockExclusive(&g_lock);
        auto it = g_rooms.find(room);
        if (it != g_rooms.end() && !it->second.deferred.empty()) {
            it->second.lastNowSec = nowSec;
            ExecuteDeferredActionsLocked(room, it->second);
        }
        ReleaseSRWLockExclusive(&g_lock);
        SetLastError(savedErr);
    }
    if (!attackerPilot || attackerSlot >= kHumanSlotLimit || targetPilotId == 0 || hpAfter >= hpBefore) {
        return;
    }
    LiveServerSlot attacker{};
    LiveServerSlot targetAfter{};
    if (!ReadLiveServerSlot(room, attackerSlot, attacker) ||
        !FindPilotInRoom(room, targetPilotId, targetAfter)) {
        return;
    }

    const DWORD savedErr = GetLastError();
    AcquireSRWLockExclusive(&g_lock);
    if (g_vm && (g_vm->HasUnit(attacker.activeUnitId) || g_vm->HasUnit(attacker.rootUnitId))) {
        auto& rs = g_rooms[room];
        rs.lastNowSec = nowSec;
        const std::uint32_t scriptUid = g_vm->HasUnit(attacker.activeUnitId)
                                            ? attacker.activeUnitId
                                            : attacker.rootUnitId;
        const std::uint64_t key = MakeActorKey(room, attackerSlot, attacker.pilotId);
        const auto& tracker = rs.actors[attackerSlot];
        ServerScriptBridge bridge(room, rs, attacker, tracker.enteredFormMs);

        std::uint32_t wepId = 0;
        if (weaponDef) SafeRead(weaponDef, 0, wepId);

        ScriptHitDealtEvent ev{};
        ev.targetPilotId = targetPilotId;
        ev.targetUnitId = targetAfter.activeUnitId;
        ev.weaponId = wepId;
        ev.damage = hpBefore - hpAfter;
        ev.hpBefore = hpBefore;
        ev.hpAfter = hpAfter;
        ev.lethal = (hpAfter == 0);
        g_vm->OnHitDealt(key, scriptUid, ev, bridge);
        ExecuteDeferredActionsLocked(room, rs);
    }
    ReleaseSRWLockExclusive(&g_lock);
    SetLastError(savedErr);
}

void __cdecl ObserverRoomTick(std::uint8_t* room, std::uint32_t nowSec) {
    HandleRoomTick(room, nowSec);
}

void __cdecl ObserverBattleEnd(std::uint8_t* room) {
    CleanupRoom(room);
}

void __cdecl ObserverAcceptedDamageAfter(
    std::uint8_t* room, std::uint32_t nowSec, std::uint32_t attackerSlot,
    std::uint8_t* attackerPilot, std::uint8_t* weaponDef, std::uint32_t targetPilotId,
    std::uint32_t hpBefore, std::uint32_t hpAfter) {
    HandleAcceptedDamageAfter(room, nowSec, attackerSlot, attackerPilot, weaponDef,
                              targetPilotId, hpBefore, hpAfter);
}

std::uint32_t __fastcall AcceptedDamageDetour(
    std::uint8_t* room, void*, std::uint32_t nowSec, std::uint32_t attackerSlot,
    std::uint8_t* attackerPilot, std::uint8_t* weaponDef, std::uint32_t targetState,
    std::uint32_t targetPilotId, std::uint32_t proposedDamage, std::uint16_t stun,
    std::uint8_t calcFlag, std::uint32_t extra, std::uint8_t part, std::uint32_t attackType) {

    LiveServerSlot targetBefore{};
    const bool trackHit = g_enabled && !g_inScriptDealDamage && room && attackerPilot &&
                          attackerSlot < kHumanSlotLimit && targetPilotId != 0 &&
                          FindPilotInRoom(room, targetPilotId, targetBefore);

    const std::uint32_t res = g_acceptedDamageOrig(
        room, nowSec, attackerSlot, attackerPilot, weaponDef, targetState,
        targetPilotId, proposedDamage, stun, calcFlag, extra, part, attackType);

    if (trackHit) {
        LiveServerSlot targetAfter{};
        if (FindPilotInRoom(room, targetPilotId, targetAfter)) {
            HandleAcceptedDamageAfter(room, nowSec, attackerSlot, attackerPilot, weaponDef,
                                      targetPilotId, targetBefore.hp, targetAfter.hp);
        }
    }
    return res;
}

int __fastcall StealFunnelDetour(void* proc, void*, int socketIndex, const std::uint8_t* packet) {
    if (!g_enabled || !packet) {
        return g_stealFunnelOrig(proc, socketIndex, packet);
    }
    std::uint16_t opcode = 0;
    std::uint8_t marker = 0;
    if (!SafeRead(packet, 0, opcode) || opcode != 0x0639 ||
        !SafeRead(packet, 0x10, marker) || marker != kScriptSignalSlotMarker) {
        return g_stealFunnelOrig(proc, socketIndex, packet);
    }
    if (!g_waitRoomProc || proc != g_waitRoomProc || !g_pilotMapFind || !g_lockRoom || !g_unlockRoom) {
        return 0;
    }
    std::uint32_t senderPilotId = 0, targetPilotId = 0;
    std::uint8_t signalId = 0, arg = 0;
    if (!SafeRead(packet, 0x06, senderPilotId) || !senderPilotId || (senderPilotId & 0x80000000u) ||
        !SafeRead(packet, 0x0A, targetPilotId) ||
        !SafeRead(packet, 0x0E, signalId) ||
        !SafeRead(packet, 0x0F, arg)) {
        return 0;
    }

    auto* procBytes = static_cast<std::uint8_t*>(proc);
    auto* mapMutex = reinterpret_cast<CRITICAL_SECTION*>(procBytes + 0x40);
    std::uint32_t roomIndex = 0;
    EnterCriticalSection(mapMutex);
    const int found = g_pilotMapFind(procBytes + 0x1C, &senderPilotId, &roomIndex);
    LeaveCriticalSection(mapMutex);
    if (!found || !roomIndex) return 0;

    std::uint8_t* room = g_lockRoom(proc, roomIndex, 0x0639);
    if (!room) return 0;

    std::uint32_t running = 0;
    if (SafeRead(room, 0x21, running) && running != 0) {
        LiveServerSlot sender{};
        if (FindPilotInRoom(room, senderPilotId, sender) && sender.slotIndex < kHumanSlotLimit) {
            AcquireSRWLockExclusive(&g_lock);
            if (g_vm && (g_vm->HasUnit(sender.activeUnitId) || g_vm->HasUnit(sender.rootUnitId))) {
                auto& rs = g_rooms[room];
                const std::uint32_t scriptUid = g_vm->HasUnit(sender.activeUnitId)
                                                    ? sender.activeUnitId
                                                    : sender.rootUnitId;
                const std::uint64_t key = MakeActorKey(room, sender.slotIndex, sender.pilotId);
                auto& tracker = rs.actors[sender.slotIndex];
                ServerScriptBridge bridge(room, rs, sender, tracker.enteredFormMs);
                g_vm->OnClientSignal(key, scriptUid, {signalId, arg, targetPilotId}, bridge);
                ExecuteDeferredActionsLocked(room, rs);
            }
            ReleaseSRWLockExclusive(&g_lock);
        }
    }
    g_unlockRoom(proc, roomIndex);
    return 0;
}

} // namespace

bool InstallUnitScriptsHost(const SdgoApi* api, SdgoMod* mod,
                            const std::wstring& authorityPath,
                            const sdgo::skill_identity::Lookup* skillLookup,
                            std::string& error) {
    g_api = api;
    g_mod = mod;
    g_skills = skillLookup;
    g_enabled = false;
    g_vm.reset();
    error.clear();

    const DWORD attrs = GetFileAttributesW(authorityPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) {
        return true;
    }

    ScriptBundle bundle;
    if (!bundle.LoadFile(authorityPath, error, 0)) return false;
    if (bundle.Empty()) return true;

    auto vm = std::make_unique<UnitScriptVm>(kSideServer);
    if (!vm->LoadBundle(bundle, error)) return false;

    if (!api || !api->host_base) {
        AcquireSRWLockExclusive(&g_lock);
        g_vm = std::move(vm);
        g_enabled = true;
        ReleaseSRWLockExclusive(&g_lock);
        return true;
    }

    g_waitRoomProc = api->Symbol(mod, "battle.waitroom_proc");
    g_weaponRegistry = api->Symbol(mod, "unit_form.weapon_registry");
    g_weaponFind = reinterpret_cast<WeaponFindFn>(api->Symbol(mod, "unit_form.find"));
    g_mapHash = api->Symbol(mod, "unit_form.hash");
    g_mapCompare = api->Symbol(mod, "unit_form.compare");
    g_broadcast = reinterpret_cast<BroadcastFn>(api->Symbol(mod, "battle.room_random_broadcast"));
    g_pilotMapFind = reinterpret_cast<PilotMapFindFn>(api->Symbol(mod, "items.pilot_map_find"));
    g_lockRoom = reinterpret_cast<LockRoomFn>(api->Symbol(mod, "items.lock_room"));
    g_unlockRoom = reinterpret_cast<UnlockRoomFn>(api->Symbol(mod, "items.unlock_room"));

    if (!g_waitRoomProc || !g_weaponRegistry || !g_weaponFind || !g_mapHash || !g_mapCompare ||
        !g_broadcast || !g_pilotMapFind || !g_lockRoom || !g_unlockRoom) {
        error = "required BattleServer symbols for unit-scripts host are unavailable";
        return false;
    }

    static const SdgoBattleServerObserverV1 kObserver = {
        sizeof(kObserver), 1, &ObserverRoomTick, &ObserverBattleEnd, &ObserverAcceptedDamageAfter};
    HMODULE pvp = sdgo::MissionSibling(api, mod, L"pvp_ai\\pvp_ai.dll");
    if (pvp) {
        g_acceptedDamageOrig = reinterpret_cast<AcceptedDamageFn>(api->Symbol(mod, "items.accepted_damage"));
        auto reg = reinterpret_cast<SdgoRegisterBattleServerObserverV1>(
            GetProcAddress(pvp, "SdgoPvpAiRegisterBattleObserverV1"));
        if (!g_acceptedDamageOrig || !reg || !reg(&kObserver)) {
            error = "matching pvp_ai battle observer bridge is required; update both Mods";
            return false;
        }
    } else if (!api->HookCode(mod, "battle.room_tick", reinterpret_cast<void*>(&RoomTickDetour),
                              reinterpret_cast<void**>(&g_roomTickOrig)) ||
               !api->HookCode(mod, "battle.end", reinterpret_cast<void*>(&BattleEndDetour),
                              reinterpret_cast<void**>(&g_battleEndOrig)) ||
               !api->HookCode(mod, "items.accepted_damage", reinterpret_cast<void*>(&AcceptedDamageDetour),
                              reinterpret_cast<void**>(&g_acceptedDamageOrig))) {
        error = "failed to install BattleServer unit-scripts lifecycle hooks";
        return false;
    }

    if (!api->HookCode(mod, "unit_catalog_server.steal_funnel_handler", reinterpret_cast<void*>(&StealFunnelDetour),
                       reinterpret_cast<void**>(&g_stealFunnelOrig))) {
        error = "failed to install BattleServer unit-scripts signal hook";
        return false;
    }

    AcquireSRWLockExclusive(&g_lock);
    g_vm = std::move(vm);
    g_rooms.clear();
    g_enabled = true;
    ReleaseSRWLockExclusive(&g_lock);

    SetServerScriptIncomingDamageHook(&EvaluateServerScriptIncomingDamage);

    const auto state = ReadServerUnitScriptsState();
    api->Log(mod, SDGO_LOG_INFO, "unit-scripts server runtime active: %u bundle entries, %u server scripts loaded",
             state.script_count, state.loaded_count);
    return true;
}

bool UnitScriptsEnabled() noexcept { return g_enabled; }

bool EvaluateServerScriptIncomingDamage(
    void* room, void* targetPilot, void* targetUnit, void* formBank,
    std::uint32_t attackerPilotId, std::uint32_t weaponId,
    std::uint8_t rangeType, std::uint8_t hitType,
    std::uint32_t hp, std::uint32_t maxHp, bool instantKill,
    std::uint32_t& inOutDamage, bool& outClearInstantKill) {

    outClearInstantKill = false;
    if (!g_enabled || !room || !targetPilot || !targetUnit || !formBank) return false;

    std::uint32_t pilotId = 0, rootUnitId = 0, activeUnitId = 0;
    if (!SafeRead(targetPilot, 0, pilotId) || (pilotId & 0x80000000u) ||
        !SafeRead(targetUnit, 0, rootUnitId) || !SafeRead(formBank, 0, activeUnitId)) {
        return false;
    }

    const auto firstPilot = reinterpret_cast<std::uintptr_t>(room) + kRoomPilotsOffset;
    const auto pilotAddr = reinterpret_cast<std::uintptr_t>(targetPilot);
    if (pilotAddr < firstPilot || (pilotAddr - firstPilot) % kPilotStride != 0) return false;
    const auto slotIndex = static_cast<std::uint32_t>((pilotAddr - firstPilot) / kPilotStride);
    if (slotIndex >= kHumanSlotLimit) return false;

    AcquireSRWLockExclusive(&g_lock);
    if (!g_vm || (!g_vm->HasUnit(activeUnitId) && !g_vm->HasUnit(rootUnitId))) {
        ReleaseSRWLockExclusive(&g_lock);
        return false;
    }
    LiveServerSlot self{};
    if (!ReadLiveServerSlot(static_cast<std::uint8_t*>(room), slotIndex, self)) {
        ReleaseSRWLockExclusive(&g_lock);
        return false;
    }
    auto& rs = g_rooms[room];
    const auto& tracker = rs.actors[slotIndex];
    const std::uint32_t scriptUid = g_vm->HasUnit(activeUnitId) ? activeUnitId : rootUnitId;
    const std::uint64_t key = MakeActorKey(room, slotIndex, pilotId);
    ServerScriptBridge bridge(static_cast<std::uint8_t*>(room), rs, self, tracker.enteredFormMs);

    ScriptDamageIncomingEvent ev{};
    ev.attackerPilotId = attackerPilotId;
    ev.weaponId = weaponId;
    ev.damage = inOutDamage;
    ev.rangeType = rangeType;
    ev.hitType = hitType;
    ev.hp = hp;
    ev.maxHp = maxHp;
    ev.instantKill = instantKill;

    const ScriptDamageDecision decision = g_vm->OnDamageIncoming(key, scriptUid, ev, bridge);
    ReleaseSRWLockExclusive(&g_lock);

    if (decision.cancel) {
        if (g_api && g_mod) {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "unit-scripts server damage override: pilot=%lu unit=%lu dmg=%u->0 cancel=1",
                       static_cast<unsigned long>(pilotId),
                       static_cast<unsigned long>(activeUnitId),
                       static_cast<unsigned>(inOutDamage));
        }
        inOutDamage = 0;
        outClearInstantKill = true;
        return true;
    }
    if (decision.modified) {
        if (g_api && g_mod) {
            g_api->Log(g_mod, SDGO_LOG_INFO,
                       "unit-scripts server damage override: pilot=%lu unit=%lu dmg=%u->%u cancel=0",
                       static_cast<unsigned long>(pilotId),
                       static_cast<unsigned long>(activeUnitId),
                       static_cast<unsigned>(inOutDamage),
                       static_cast<unsigned>(decision.finalDamage));
        }
        inOutDamage = decision.finalDamage;
        if (instantKill && decision.finalDamage < hp) {
            outClearInstantKill = true;
        }
        return true;
    }
    return false;
}

bool IsServerScriptTransformBlocked(
    const void* room, std::uint32_t humanIndex, const void* slot,
    std::uint32_t ownerId, std::uint32_t currentUnitId,
    std::uint32_t targetUnitId, bool isManual) {

    if (!g_enabled || !room || !slot || humanIndex >= kHumanSlotLimit || (ownerId & 0x80000000u)) {
        return false;
    }
    AcquireSRWLockExclusive(&g_lock);
    if (!g_vm || !g_vm->HasUnit(currentUnitId)) {
        ReleaseSRWLockExclusive(&g_lock);
        return false;
    }
    LiveServerSlot self{};
    if (!ReadLiveServerSlot(const_cast<std::uint8_t*>(static_cast<const std::uint8_t*>(room)), humanIndex, self)) {
        ReleaseSRWLockExclusive(&g_lock);
        return false;
    }
    auto& rs = g_rooms[const_cast<void*>(room)];
    const auto& tracker = rs.actors[humanIndex];
    const std::uint64_t key = MakeActorKey(room, humanIndex, ownerId);
    ServerScriptBridge bridge(const_cast<std::uint8_t*>(static_cast<const std::uint8_t*>(room)),
                              rs, self, tracker.enteredFormMs);
    const bool allow = g_vm->OnCanTransform(key, currentUnitId, {currentUnitId, targetUnitId, isManual}, bridge);
    ReleaseSRWLockExclusive(&g_lock);
    return !allow;
}

void NotifyServerScriptFormCommitted(
    void* room, std::uint32_t humanIndex, std::uint32_t rootUnitId,
    std::uint32_t fromUnitId, std::uint32_t toUnitId) {

    if (!g_enabled || !room || humanIndex >= kHumanSlotLimit) return;
    AcquireSRWLockExclusive(&g_lock);
    if (!g_vm || (!g_vm->HasUnit(toUnitId) && !g_vm->HasUnit(fromUnitId) && !g_vm->HasUnit(rootUnitId))) {
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    LiveServerSlot self{};
    if (!ReadLiveServerSlot(static_cast<std::uint8_t*>(room), humanIndex, self)) {
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    auto& rs = g_rooms[room];
    auto& tracker = rs.actors[humanIndex];
    tracker.currentUnitId = toUnitId;
    tracker.enteredFormMs = GetTickCount64();
    const std::uint32_t scriptUid = g_vm->HasUnit(toUnitId) ? toUnitId
                                    : (g_vm->HasUnit(fromUnitId) ? fromUnitId : rootUnitId);
    const std::uint64_t key = MakeActorKey(room, humanIndex, self.pilotId);
    ServerScriptBridge bridge(static_cast<std::uint8_t*>(room), rs, self, tracker.enteredFormMs);
    g_vm->OnFormChange(key, scriptUid, {fromUnitId, toUnitId}, bridge);
    ExecuteDeferredActionsLocked(static_cast<std::uint8_t*>(room), rs);
    ReleaseSRWLockExclusive(&g_lock);
}

void NotifyServerScriptRoomReleased(const void* room) {
    CleanupRoom(room);
}

SdgoUnitScriptsStateV1 ReadServerUnitScriptsState() noexcept {
    AcquireSRWLockShared(&g_lock);
    SdgoUnitScriptsStateV1 state{};
    if (g_vm) {
        state = g_vm->ReadState();
    } else {
        state.size = sizeof(state);
        state.version = 1u;
        state.side = kSideServer;
    }
    ReleaseSRWLockShared(&g_lock);
    return state;
}

} // namespace unit_catalog_server

extern "C" __declspec(dllexport) int __cdecl SdgoReadUnitScriptsStateV1(SdgoUnitScriptsStateV1* output) {
    if (!output || output->size != sizeof(*output) || output->version != 1u) return 0;
    *output = unit_catalog_server::ReadServerUnitScriptsState();
    return 1;
}
