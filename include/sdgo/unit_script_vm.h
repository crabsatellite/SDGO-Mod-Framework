#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sdgo/unit_scripts_format.h"

struct SdgoUnitScriptsStateV1 {
    std::uint32_t size;
    std::uint32_t version;
    std::uint32_t installed;
    std::uint32_t side; // 1 = client, 2 = server
    std::uint32_t script_count;
    std::uint32_t loaded_count;
    std::uint32_t active_actors;
    std::uint32_t reserved;
    std::uint64_t callback_calls;
    std::uint64_t runtime_errors;
    std::uint64_t budget_aborts;
    std::uint64_t actions_executed;
    char last_error[160];
};

namespace sdgo::unit_scripts {

constexpr std::size_t kDefaultMaxMemoryBytes = 2u * 1024u * 1024u;
constexpr int kDefaultInstructionBudget = 50000;

struct ScriptUnitSnapshot {
    std::uint32_t pilotId = 0;
    std::uint32_t rootUnitId = 0;
    std::uint32_t unitId = 0;
    std::int32_t hp = 0;
    std::int32_t maxHp = 0;
    std::int32_t shield = 0;
    std::uint8_t team = 0;
    bool alive = false;
    bool localPlayer = false;
    bool meleeBusy = false;
    bool specialBusy = false;
    std::uint32_t formElapsedMs = 0;
    std::int32_t weaponSlot = 0; // 1..4 (0 = unknown)
    std::uint32_t weaponId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float fx = 0.0f;
    float fy = 0.0f;
    float fz = 1.0f;
    float yaw = 0.0f;
    std::uint32_t weaponIds[4]{};
    std::int32_t weaponAmmo[4]{};
};

struct ScriptActorSnapshot {
    std::uint32_t pilotId = 0;
    std::uint32_t unitId = 0;
    std::int32_t hp = 0;
    std::int32_t maxHp = 0;
    std::uint8_t team = 0;
    bool alive = false;
    bool hasPosition = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float distance = 0.0f;
};

struct ScriptWeaponFireEvent {
    std::uint32_t slot = 0; // 1..4
    std::uint32_t weaponId = 0;
    std::int32_t ammoBefore = 0;
    std::int32_t ammoAfter = 0;
};

struct ScriptHitDealtEvent {
    std::uint32_t targetPilotId = 0;
    std::uint32_t targetUnitId = 0;
    std::uint32_t weaponId = 0;
    std::uint32_t damage = 0;
    std::uint32_t hpBefore = 0;
    std::uint32_t hpAfter = 0;
    bool lethal = false;
};

struct ScriptDamageIncomingEvent {
    std::uint32_t attackerPilotId = 0;
    std::uint32_t weaponId = 0;
    std::uint32_t damage = 0;
    std::uint8_t rangeType = 0;
    std::uint8_t hitType = 0;
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 0;
    bool instantKill = false;
};

struct ScriptDamageDecision {
    bool modified = false;
    bool cancel = false;
    std::uint32_t finalDamage = 0;
};

struct ScriptTransformCheckEvent {
    std::uint32_t fromUnitId = 0;
    std::uint32_t toUnitId = 0;
    bool isManual = true;
};

struct ScriptFormChangeEvent {
    std::uint32_t fromUnitId = 0;
    std::uint32_t toUnitId = 0;
};

struct ScriptClientSignalEvent {
    std::uint8_t signalId = 0;
    std::uint8_t arg = 0;
    std::uint32_t targetPilotId = 0;
};

class ScriptHostBridge {
public:
    virtual ~ScriptHostBridge() = default;

    virtual std::uint64_t NowMs() = 0;
    virtual void Log(int level, const char* scriptId, const char* message) = 0;
    virtual bool GetUnit(ScriptUnitSnapshot& out) = 0;
    virtual bool HasSkill(std::uint32_t skillId) = 0;
    virtual void GetActors(bool enemies, float maxRadius, std::vector<ScriptActorSnapshot>& out) = 0;
    virtual bool RequestForm(std::uint32_t targetUnitId) = 0;

    // Server-authoritative actions (default false on client)
    virtual bool SetHp(std::uint32_t newHp) { (void)newHp; return false; }
    virtual bool HealPercent(std::uint32_t percent) { (void)percent; return false; }
    virtual bool DealDamage(std::uint32_t targetPilotId, std::uint32_t amount, std::uint32_t weaponId) {
        (void)targetPilotId; (void)amount; (void)weaponId; return false;
    }
    virtual bool ApplyEffect(std::uint32_t targetPilotId, std::uint32_t carrierWeaponId) {
        (void)targetPilotId; (void)carrierWeaponId; return false;
    }

    // Client-side presentation / input / signal bridge actions (default false on server)
    virtual bool SetSlotReload(std::uint32_t slot, std::int32_t ammo, std::int32_t cooldownTicks) {
        (void)slot; (void)ammo; (void)cooldownTicks; return false;
    }
    virtual bool SetSlotBlocked(std::uint32_t slot, bool blocked) {
        (void)slot; (void)blocked; return false;
    }
    virtual bool SetNodeVisible(const char* nodeName, bool visible) {
        (void)nodeName; (void)visible; return false;
    }
    virtual bool SendSignal(std::uint8_t signalId, std::uint8_t arg, std::uint32_t targetPilotId) {
        (void)signalId; (void)arg; (void)targetPilotId; return false;
    }
};

class UnitScriptVm {
public:
    UnitScriptVm(std::uint8_t sideMask,
                 std::size_t maxMemoryBytes = kDefaultMaxMemoryBytes,
                 int instructionBudget = kDefaultInstructionBudget);
    ~UnitScriptVm();

    UnitScriptVm(const UnitScriptVm&) = delete;
    UnitScriptVm& operator=(const UnitScriptVm&) = delete;

    bool LoadBundle(const ScriptBundle& bundle, std::string& error);
    void Clear();

    bool HasUnit(std::uint32_t unitId) const noexcept;
    const ScriptEntry* FindEntry(std::uint32_t unitId) const noexcept;

    void ResetActor(std::uint64_t actorKey);
    void ClearAllActors();

    void OnSpawn(std::uint64_t actorKey, std::uint32_t unitId, ScriptHostBridge& bridge);
    void OnTick(std::uint64_t actorKey, std::uint32_t unitId, std::uint32_t dtMs, ScriptHostBridge& bridge);
    void OnWeaponFire(std::uint64_t actorKey, std::uint32_t unitId,
                      const ScriptWeaponFireEvent& ev, ScriptHostBridge& bridge);
    void OnHitDealt(std::uint64_t actorKey, std::uint32_t unitId,
                    const ScriptHitDealtEvent& ev, ScriptHostBridge& bridge);
    ScriptDamageDecision OnDamageIncoming(std::uint64_t actorKey, std::uint32_t unitId,
                                          const ScriptDamageIncomingEvent& ev, ScriptHostBridge& bridge);
    bool OnCanTransform(std::uint64_t actorKey, std::uint32_t unitId,
                        const ScriptTransformCheckEvent& ev, ScriptHostBridge& bridge);
    void OnFormChange(std::uint64_t actorKey, std::uint32_t unitId,
                      const ScriptFormChangeEvent& ev, ScriptHostBridge& bridge);
    void OnClientSignal(std::uint64_t actorKey, std::uint32_t unitId,
                        const ScriptClientSignalEvent& ev, ScriptHostBridge& bridge);
    void OnDeath(std::uint64_t actorKey, std::uint32_t unitId, ScriptHostBridge& bridge);

    SdgoUnitScriptsStateV1 ReadState() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sdgo::unit_scripts
