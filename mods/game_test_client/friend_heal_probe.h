#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "sdgo/game_test.h"
#include "sdgo/sdgo_api.h"
#include "scoreboard_actions.h"

namespace friends {

class FriendHealProbe {
public:
    enum Operation : uint32_t {
        kNone = 0,
        kHealWitness = 1,
        kCombatAssist = 2,
        kRepairAssist = 3,
    };

    bool Bind(const SdgoApi* api, SdgoMod* mod, ScoreboardActions* input) {
        api_ = api;
        mod_ = mod;
        input_ = input;
        if (!api_ || !mod_ || !input_) return false;
        unitManager_ = static_cast<void**>(api_->Symbol(mod_, "game.unit_manager"));
        objectIdFromPilot_ = reinterpret_cast<ObjectIdFromPilotFn>(api_->Symbol(mod_, "um.object_id_from_pilot"));
        findObject_ = reinterpret_cast<FindObjectFn>(api_->Symbol(mod_, "um.find_object"));
        moveInput_ = reinterpret_cast<InputBusinessFn>(api_->Symbol(mod_, "test.apsalus_move_input"));
        fireInput_ = reinterpret_cast<InputBusinessFn>(api_->Symbol(mod_, "test.apsalus_primary_input"));
        lockInput_ = reinterpret_cast<InputBusinessFn>(api_->Symbol(mod_, "test.player_secondary_input"));
        weaponInput_ = reinterpret_cast<WeaponInputFn>(api_->Symbol(mod_, "test.player_weapon_input"));
        transformRequest_ = reinterpret_cast<RequestFn>(api_->Symbol(mod_, "test.apsalus_transform_request"));
        lookAtPoint_ = reinterpret_cast<LookAtPointFn>(api_->Symbol(mod_, "test.unit_look_at_point"));
        return unitManager_ && objectIdFromPilot_ && findObject_ && moveInput_ &&
               fireInput_ && lockInput_ && weaponInput_ && transformRequest_ && lookAtPoint_;
    }

    int Execute(const SdgoGameTestContextV1* context, uint32_t op, uint32_t targetId, uint32_t param, const char* body) {
        if (!context || !input_ || !unitManager_ || !*unitManager_) return SDGO_GAME_TEST_FAIL;
        if (activeSequence_ != op || activeTarget_ != targetId) {
            Reset(op, targetId, param, body);
        }
        uint8_t* local = LocalPlayer();
        void* nativeInput = input_->NativeInput();
        if (!local || !nativeInput) return SDGO_GAME_TEST_WAIT;
        auto* move = ReadPtr(local, 0x9C8);
        auto* attack = ReadPtr(local, 0x9CC);
        if (!move || !attack) return SDGO_GAME_TEST_WAIT;
        const uint64_t now = GetTickCount64();

        if (op == kHealWitness) {
            const uint32_t formId = FormId(local);
            const int32_t hp = Hp(local);
            const int32_t maxHp = MaxHp(local);
            const uint32_t mode = MoveMode(move);
            if (!formId || maxHp <= 0) return SDGO_GAME_TEST_WAIT;
            if (lastLoggedHp_ != hp || lastLoggedForm_ != formId) {
                char msg[192];
                sprintf_s(msg, "heal witness state: form=%u mode=%u hp=%d/%d phase=%u",
                          formId, mode, hp, maxHp, phase_);
                context->Observe(msg);
                lastLoggedHp_ = hp;
                lastLoggedForm_ = formId;
            }
            if (phase_ == 0) {
                if (formId == witnessForms_[1] && mode == 0) {
                    ReleaseAll();
                    phase_ = 1;
                    lastActionAt_ = 0;
                    context->Observe("heal witness entered automatic second form");
                    return SDGO_GAME_TEST_WAIT;
                }
                if (formId == witnessForms_[2] && mode == 0) {
                    ReleaseAll();
                    phase_ = 2;
                    sawDamagedThird_ = (hp * 100 <= maxHp * 70);
                    return SDGO_GAME_TEST_WAIT;
                }
                // Walk gently toward an enemy pilot or combat center to enter engagement.
                if (uint8_t* enemy = FindEnemyNear(local)) {
                    AimAndApproach(local, move, attack, nativeInput, enemy, 320.0f, now, false);
                } else {
                    input_->HoldGameplay(0, true);
                    moveInput_(local, nativeInput);
                    TickFsm(move, local + 0xDC0);
                }
                return SDGO_GAME_TEST_WAIT;
            }
            if (phase_ == 1) {
                ReleaseAll();
                if (formId == witnessForms_[2] && mode == 0) {
                    phase_ = 2;
                    sawDamagedThird_ = (hp * 100 <= maxHp * 70);
                    context->Observe("heal witness entered third form and awaits ally repair");
                    return SDGO_GAME_TEST_WAIT;
                }
                if (formId == witnessForms_[1] && mode == 0 && now - lastActionAt_ >= 600) {
                    lastActionAt_ = now;
                    const unsigned issued = transformRequest_(move);
                    char msg[128];
                    sprintf_s(msg, "heal witness third-form request issued=%u hp=%d/%d", issued, hp, maxHp);
                    context->Observe(msg);
                }
                TickFsm(move, local + 0xDC0);
                return SDGO_GAME_TEST_WAIT;
            }
            ReleaseAll();
            TickFsm(move, local + 0xDC0);
            if (formId == witnessForms_[2] && hp > 0 && hp * 100 <= maxHp * 70) {
                sawDamagedThird_ = true;
            }
            if (sawDamagedThird_ && formId == witnessForms_[0] && mode == 0 && hp > 0 && hp * 100 > maxHp * 70) {
                char msg[160];
                sprintf_s(msg, "heal witness auto-returned to root=%u hp=%d/%d", formId, hp, maxHp);
                context->Observe(msg);
                context->Assert(1, "the live actor returned to its root form after durability rose above the skill threshold");
                activeSequence_ = kNone;
                return SDGO_GAME_TEST_PASS;
            }
            return SDGO_GAME_TEST_WAIT;
        }

        if (op == kCombatAssist) {
            uint8_t* target = PilotUnit(targetId);
            if (!target) return SDGO_GAME_TEST_WAIT;
            const int32_t targetHp = Hp(target);
            const int32_t targetMaxHp = MaxHp(target);
            const uint32_t threshold = combatThreshold_ ? combatThreshold_ : 60;
            if (targetMaxHp > 0 && targetHp > 0 && targetHp * 100 <= targetMaxHp * static_cast<int32_t>(threshold)) {
                ReleaseAll();
                char msg[160];
                sprintf_s(msg, "combat assist reached threshold: target=%u hp=%d/%d threshold=%u%%",
                          targetId, targetHp, targetMaxHp, threshold);
                context->Observe(msg);
                activeSequence_ = kNone;
                return SDGO_GAME_TEST_PASS;
            }
            if (targetHp > 0 && EnsureWeaponSlot(local, nativeInput, attack, static_cast<int>(param))) {
                AimAndApproach(local, move, attack, nativeInput, target, 420.0f, now, true);
            } else {
                ReleaseAll();
            }
            return SDGO_GAME_TEST_WAIT;
        }

        if (op == kRepairAssist) {
            uint8_t* ally = PilotUnit(targetId);
            if (!ally) return SDGO_GAME_TEST_WAIT;
            const uint32_t allyForm = FormId(ally);
            const int32_t allyHp = Hp(ally);
            const int32_t allyMaxHp = MaxHp(ally);
            if (lastLoggedHp_ != allyHp || lastLoggedForm_ != allyForm) {
                char msg[192];
                sprintf_s(msg, "repair assist ally=%u form=%u hp=%d/%d wait=%u done=%u",
                          targetId, allyForm, allyHp, allyMaxHp, repairWaitForm_, repairDoneForm_);
                context->Observe(msg);
                lastLoggedHp_ = allyHp;
                lastLoggedForm_ = allyForm;
            }
            if (allyForm == repairWaitForm_ && allyHp > 0 && allyMaxHp > 0 && allyHp * 100 <= allyMaxHp * 70) {
                repairActive_ = true;
            }
            if (repairActive_ && allyForm == repairDoneForm_ && allyHp > 0 && allyMaxHp > 0 && allyHp * 100 > allyMaxHp * 70) {
                ReleaseAll();
                char msg[160];
                sprintf_s(msg, "repair assist completed: ally=%u returned form=%u hp=%d/%d",
                          targetId, allyForm, allyHp, allyMaxHp);
                context->Observe(msg);
                context->Assert(1, "repair weapon raised the ally above threshold and the ally returned to root form");
                activeSequence_ = kNone;
                return SDGO_GAME_TEST_PASS;
            }
            if (!EnsureWeaponSlot(local, nativeInput, attack, static_cast<int>(param))) {
                return SDGO_GAME_TEST_WAIT;
            }
            const bool fireNow = repairActive_ && allyHp > 0 && (allyForm == repairWaitForm_ || allyHp * 100 <= allyMaxHp * 75);
            AimAndApproach(local, move, attack, nativeInput, ally, 320.0f, now, fireNow);
            return SDGO_GAME_TEST_WAIT;
        }

        return SDGO_GAME_TEST_FAIL;
    }

    void ReleaseAll() {
        if (!input_) return;
        for (const unsigned action : {0u, 9u, 10u, 14u, 15u, 16u}) input_->HoldGameplay(action, false);
    }

private:
    using ObjectIdFromPilotFn = uint32_t(__thiscall*)(void*, uint32_t);
    using FindObjectFn = uint8_t*(__thiscall*)(void*, uint32_t);
    using InputBusinessFn = void(__thiscall*)(uint8_t*, void*);
    using WeaponInputFn = void(__thiscall*)(uint8_t*, void*, int);
    using RequestFn = unsigned char(__thiscall*)(void*);
    using LookAtPointFn = void(__thiscall*)(uint8_t*, float, float, float, int);
    using NativeTickFn = void(__thiscall*)(uint8_t*, void*);

    void** unitManager_ = nullptr;
    const SdgoApi* api_ = nullptr;
    SdgoMod* mod_ = nullptr;
    ScoreboardActions* input_ = nullptr;
    ObjectIdFromPilotFn objectIdFromPilot_ = nullptr;
    FindObjectFn findObject_ = nullptr;
    InputBusinessFn moveInput_ = nullptr;
    InputBusinessFn fireInput_ = nullptr;
    InputBusinessFn lockInput_ = nullptr;
    WeaponInputFn weaponInput_ = nullptr;
    RequestFn transformRequest_ = nullptr;
    LookAtPointFn lookAtPoint_ = nullptr;

    uint32_t activeSequence_ = kNone;
    uint32_t activeTarget_ = 0;
    uint32_t phase_ = 0;
    uint32_t witnessForms_[3]{};
    uint32_t combatThreshold_ = 65;
    uint32_t repairWaitForm_ = 0;
    uint32_t repairDoneForm_ = 0;
    bool repairActive_ = false;
    bool sawDamagedThird_ = false;
    uint64_t lastActionAt_ = 0;
    uint64_t lastLookAt_ = 0;
    int32_t lastLoggedHp_ = -1;
    uint32_t lastLoggedForm_ = 0;

    static uint8_t* ReadPtr(const uint8_t* base, size_t offset) {
        __try {
            uint8_t* out = nullptr;
            std::memcpy(&out, base + offset, sizeof(out));
            return out;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }
    static uint32_t FormId(const uint8_t* unit) {
        const auto* spec = ReadPtr(unit, 0x9C4);
        if (!spec) return 0;
        __try {
            uint32_t id = 0;
            std::memcpy(&id, spec, sizeof(id));
            return id;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    static int32_t Hp(const uint8_t* unit) {
        __try {
            int32_t v = 0;
            std::memcpy(&v, unit + 0x38, sizeof(v));
            return v;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    static int32_t MaxHp(const uint8_t* unit) {
        __try {
            int32_t v = 0;
            std::memcpy(&v, unit + 0x3C, sizeof(v));
            return v;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    static uint32_t MoveMode(const uint8_t* move) {
        __try {
            uint32_t v = 0;
            std::memcpy(&v, move + 0x2C0, sizeof(v));
            return v;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return 999; }
    }
    static void TickFsm(uint8_t* fsm, void* controlContext) {
        if (!fsm) return;
        __try {
            auto** vtable = *reinterpret_cast<void***>(fsm);
            reinterpret_cast<NativeTickFn>(vtable[1])(fsm, controlContext);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    uint8_t* LocalPlayer() const {
        __try {
            auto* manager = static_cast<uint8_t*>(*unitManager_);
            if (!manager) return nullptr;
            auto* unit = ReadPtr(manager, 0x88);
            if (!unit || !unit[0x31E9]) return nullptr;
            uint32_t obj = 0;
            std::memcpy(&obj, unit + 4, sizeof(obj));
            return obj && findObject_(manager, obj) == unit ? unit : nullptr;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }

    uint8_t* PilotUnit(uint32_t pilot) const {
        __try {
            auto* manager = static_cast<uint8_t*>(*unitManager_);
            if (!manager || !pilot) return nullptr;
            const uint32_t obj = objectIdFromPilot_(manager, pilot);
            return obj ? findObject_(manager, obj) : nullptr;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }

    uint8_t* FindEnemyNear(uint8_t* local) const {
        __try {
            auto* manager = static_cast<uint8_t*>(*unitManager_);
            if (!manager) return nullptr;
            uint8_t localTeam = local[0x20];
            for (uint32_t p = 100; p <= 120; ++p) {
                uint8_t* cand = PilotUnit(p);
                if (cand && cand != local && cand[0x20] != localTeam && Hp(cand) > 0) return cand;
            }
            for (uint32_t p = 1; p <= 8; ++p) {
                uint32_t pilot = 0x80000000u + p;
                if (uint8_t* bot = PilotUnit(pilot)) {
                    if (bot != local && bot[0x20] != localTeam && Hp(bot) > 0) return bot;
                }
            }
            return nullptr;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }

    bool EnsureWeaponSlot(uint8_t* unit, void* nativeInput, uint8_t* attack, int slotIndex) {
        if (slotIndex < 0 || slotIndex > 2) return true;
        int32_t selected = -1;
        __try { std::memcpy(&selected, attack + 0x240, sizeof(selected)); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        if (selected == slotIndex) {
            input_->HoldGameplay(14u + static_cast<unsigned>(slotIndex), false);
            return true;
        }
        input_->HoldGameplay(14u + static_cast<unsigned>(slotIndex), false);
        input_->HoldGameplay(14u + static_cast<unsigned>(slotIndex), true);
        weaponInput_(unit, nativeInput, 0);
        TickFsm(attack, unit + 0xDC0);
        return false;
    }

    void AimAndApproach(uint8_t* unit, uint8_t* move, uint8_t* attack, void* nativeInput,
                        uint8_t* target, float keepDistance, uint64_t now, bool fire) {
        auto* selfNode = ReadPtr(unit, 8);
        auto* targetNode = ReadPtr(target, 8);
        if (!selfNode || !targetNode) return;
        float sx = 0, sz = 0, tx = 0, ty = 0, tz = 0;
        __try {
            std::memcpy(&sx, selfNode + 0x88, sizeof(sx));
            std::memcpy(&sz, selfNode + 0x90, sizeof(sz));
            std::memcpy(&tx, targetNode + 0x88, sizeof(tx));
            std::memcpy(&ty, targetNode + 0x8C, sizeof(ty));
            std::memcpy(&tz, targetNode + 0x90, sizeof(tz));
        } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
        if (now - lastLookAt_ >= 50) {
            lastLookAt_ = now;
            lookAtPoint_(unit, tx, ty + 6.0f, tz, 1);
        }
        const float dx = tx - sx, dz = tz - sz;
        const float dist = std::sqrt(dx * dx + dz * dz);
        input_->HoldGameplay(0, dist > keepDistance);
        const uint64_t cycle = now % 700;
        const bool pulseFire = fire && dist <= 1600.0f && cycle < 450;
        input_->HoldGameplay(9, pulseFire);
        input_->HoldGameplay(10, fire && dist <= 1400.0f && cycle >= 450 && cycle < 550);
        moveInput_(unit, nativeInput);
        fireInput_(unit, nativeInput);
        lockInput_(unit, nativeInput);
        TickFsm(move, unit + 0xDC0);
        TickFsm(attack, unit + 0xDC0);
    }

    void Reset(uint32_t op, uint32_t targetId, uint32_t param, const char* body) {
        (void)param;
        ReleaseAll();
        activeSequence_ = op;
        activeTarget_ = targetId;
        phase_ = 0;
        repairActive_ = false;
        sawDamagedThird_ = false;
        lastActionAt_ = 0;
        lastLookAt_ = 0;
        lastLoggedHp_ = -1;
        lastLoggedForm_ = 0;
        witnessForms_[0] = witnessForms_[1] = witnessForms_[2] = 0;
        combatThreshold_ = 65;
        repairWaitForm_ = 0;
        repairDoneForm_ = 0;
        if (body) {
            if (op == kHealWitness) {
                sscanf_s(body, "%u,%u,%u", &witnessForms_[0], &witnessForms_[1], &witnessForms_[2]);
            } else if (op == kCombatAssist) {
                unsigned v = 0;
                if (sscanf_s(body, "%u", &v) == 1 && v >= 10 && v <= 95) combatThreshold_ = v;
            } else if (op == kRepairAssist) {
                sscanf_s(body, "%u,%u", &repairWaitForm_, &repairDoneForm_);
            }
        }
    }
};

} // namespace friends
