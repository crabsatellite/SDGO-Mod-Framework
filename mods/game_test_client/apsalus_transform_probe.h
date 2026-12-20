#pragma once
#include <cmath>
#include "scoreboard_actions.h"
#include "unit_transform_path.h"
#include "native_transform_packets.h"
#include "../battle_ai/native_capabilities.h"

// Opt-in native GameTest scenario, sealed in the copied observer manifest.
// Uses the normal, owned unit selected by
// --play-unit-uid and the original transform admission/request business.
// No keyboard, profile, inventory, model, FSM or server state is fabricated.
namespace apsalus_probe {
using LocalFind = unsigned char*(__thiscall*)(void*, unsigned);
inline unsigned char* LocalPlayer(void* manager,LocalFind find,bool requireControl) {
    __try {
        auto* unit=*reinterpret_cast<unsigned char**>(static_cast<unsigned char*>(manager)+0x88);
        return unit&&(!requireControl||unit[0x31e9])&&find(manager,*reinterpret_cast<unsigned*>(unit+4))==unit?unit:nullptr;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
using FormFrame = int(*)(const SdgoGameTestContextV1*, const unsigned char*, std::uint32_t);
inline int Poll(const SdgoGameTestContextV1* context, const SdgoApi* api, SdgoMod* mod,
                ScoreboardActions& input, FormFrame captureForm = nullptr) {
    static const bool legacy = api->SettingInt(mod, "ApsalusRoundtrip", 0) != 0;
    static const bool directed = api->SettingInt(mod, "UnitDirectedTransforms", 0) != 0;
    static const bool enabled = legacy || directed || api->SettingInt(mod, "UnitTransformRoundtrip", 0) != 0;
    if (!enabled) return SDGO_GAME_TEST_PASS;
    packetObserver.Observe(context);
    using Find = unsigned char*(__thiscall*)(void*, unsigned);
    using Request = unsigned char(__thiscall*)(void*);
    // Both original input consumers take the real InputSlotSystem on stack
    // and return with RET 4; their CUnit owner is ECX.
    using InputBusiness = void(__thiscall*)(unsigned char*, void*);
    using WeaponInput = void(__thiscall*)(unsigned char*, void*, int);
    using NativeTick = void(__thiscall*)(unsigned char*, void*);
    static auto manager = reinterpret_cast<void**>(api->Symbol(mod, "game.unit_manager"));
    static auto find = reinterpret_cast<Find>(api->Symbol(mod, "um.find_object"));
    static auto request = reinterpret_cast<Request>(api->Symbol(mod, "test.apsalus_transform_request"));
    static auto lockInput = reinterpret_cast<InputBusiness>(api->Symbol(mod, "test.player_secondary_input"));
    static const int automaticMask = directed ? api->SettingInt(mod, "UnitTransformAutomaticMask", 0) : 0;
    static const bool verifyRespawn = directed && api->SettingInt(mod, "UnitTransformRespawn", 0) == 1;
    static bool finalFormCaptured = false, deathObserved = false, recoveryObserved = false;
    static uint64_t finalFormAt = 0;
    if (verifyRespawn && !captureForm) {
        context->Assert(0, "transform respawn proof requires its native frame observer");
        return SDGO_GAME_TEST_FAIL;
    }
    static auto moveInput = reinterpret_cast<InputBusiness>(api->Symbol(mod, "test.apsalus_move_input"));
    static auto fireInput = reinterpret_cast<InputBusiness>(api->Symbol(mod, "test.apsalus_primary_input"));
    static auto weaponInput = reinterpret_cast<WeaponInput>(api->Symbol(mod, "test.player_weapon_input"));
    static unsigned issued = 0, completed = 0, initialId = 0, lastMode = ~0u, lastId = 0;
    static unsigned issuedBank = 0;
    static sdgo_test::transforms::Path path{};
    static bool expectsNotice = false;
    static bool awaitingAutomatic = false;
    static uint64_t automaticSampleAt = 0;
    static uint64_t issuedAt = 0;
    static uint64_t admissionAt = 0, lastRequestAt = 0, deniedObservationAt = 0;
    static unsigned controlsVerified = 0;
    static uint64_t controlAt = 0, settleAt = 0;
    static uint64_t fireAt = 0;
    static unsigned sampledWeapon = 0;
    static int initialAmmo = 0, previousAmmo = 0;
    static bool ammoSpent = false, weaponBound = false;
    static float baseline[3] = {};
    static bool moved = false, attacked = false;
    static uint32_t moveQueries = 0, fireQueries = 0;
    if (!manager || !find || !request || !moveInput || !fireInput || !weaponInput || !*manager) {
        context->Assert(0, "Apsalus probe requires verified native request and unit-manager bindings");
        return SDGO_GAME_TEST_FAIL;
    }
    const bool observeLifeEnd = verifyRespawn && finalFormCaptured && weaponBound && ammoSpent;
    if (observeLifeEnd && context->elapsed_ms - finalFormAt > 85000) {
        context->Assert(0, "the original battle did not complete the final-form death and respawn within the observation window");
        return SDGO_GAME_TEST_FAIL;
    }
    auto* unit = LocalPlayer(*manager, find, !observeLifeEnd);
    if (!unit) return SDGO_GAME_TEST_WAIT;
    const int liveHp = *reinterpret_cast<const int*>(unit+0x38);
    const auto hurtState = *reinterpret_cast<const std::uint32_t*>(unit+0x9d8);
    constexpr std::uint32_t kNativeRespawn = 6; // SyncUnitHurtState RESPAWN.
    if (deathObserved && hurtState == kNativeRespawn && !recoveryObserved) {
        recoveryObserved = true;
        context->Observe("the registered local actor entered the native RESPAWN controller");
    }
    if (liveHp <= 0) {
        if (observeLifeEnd) {
            if (!deathObserved) context->Observe("the live final-form actor reached native zero durability after firing");
            deathObserved = true;
            for (const unsigned action : {0u, 9u, 10u, 14u, 15u}) input.HoldGameplay(action, false);
            return SDGO_GAME_TEST_WAIT;
        }
        if (!initialId) return SDGO_GAME_TEST_WAIT;
        context->Assert(0,"the genuine player died before completing the transform path; dead-actor model swaps cannot prove a playable transform");
        return SDGO_GAME_TEST_FAIL;
    }
    if (deathObserved) {
        // Durability can briefly rise again before the server's respawn.
        // Wait for the original recovery controller and completed readiness.
        if (!recoveryObserved || hurtState == kNativeRespawn || !unit[0x31e9]) return SDGO_GAME_TEST_WAIT;
        const auto* definition = *reinterpret_cast<const unsigned char*const*>(unit + 0x9c4);
        const unsigned root = definition ? *reinterpret_cast<const unsigned*>(definition) : 0;
        if (root != path.ids[0] || liveHp != *reinterpret_cast<const int*>(unit+0x3c)) {
            char message[192];
            sprintf_s(message, "native recovery completed with form=%u expected=%u durability=%d/%d",
                      root, path.ids[0], liveHp, *reinterpret_cast<const int*>(unit+0x3c));
            context->Assert(0, message);
            return SDGO_GAME_TEST_FAIL;
        }
        context->Assert(1,"original respawn restored the ready root form and its full durability after death in the final form");
        return SDGO_GAME_TEST_PASS;
    }
    // Native unit command 0x1d reads unit[0x272] before calling 006D8B90.
    // unit+9CC is the attack FSM; the movement/transform FSM is unit+9C8.
    auto* move = *reinterpret_cast<unsigned char**>(unit + 0x9c8);
    auto* spec = *reinterpret_cast<unsigned char**>(unit + 0x9c4);
    if (!move || !spec || *reinterpret_cast<unsigned char**>(move + 0x21c) != unit) {
        static bool reported=false;
        if(!reported) {
            char message[160];sprintf_s(message,"apsalus native object readiness: unit=%p move=%p spec=%p owner=%p",unit,move,spec,move?*reinterpret_cast<void**>(move+0x21c):nullptr);
            context->Observe(message);reported=true;
        }
        if(context->elapsed_ms<10000)return SDGO_GAME_TEST_WAIT;
        context->Assert(0, "Apsalus probe observed the actual local movement-FSM owner");
        return SDGO_GAME_TEST_FAIL;
    }
    const auto id = *reinterpret_cast<unsigned*>(spec);
    if (observeLifeEnd && id != path.ids[path.steps]) {
        context->Assert(0, "the observed actor left the expected form before its death boundary");
        return SDGO_GAME_TEST_FAIL;
    }
    const auto mode = *reinterpret_cast<unsigned*>(move + 0x2c0);
    const auto handle = *reinterpret_cast<unsigned*>(move + 0x1ac);
    if (legacy && id != 24787 && id != 24788) {
        context->Assert(0, "Apsalus probe must start with a genuinely owned Apsalus III");
        return SDGO_GAME_TEST_FAIL;
    }
    if (!initialId) {
        using Grid=void*(__cdecl*)();using GridFind=bool(__thiscall*)(void*,const unsigned char**,unsigned,int,char);
        const auto grid=reinterpret_cast<Grid>(api->Symbol(mod,"grid.data"));
        const auto lookup=reinterpret_cast<GridFind>(api->Symbol(mod,"grid.find"));
        if(!grid||!lookup) {
            context->Assert(0,"selected actor has an actual native unit definition");return SDGO_GAME_TEST_FAIL;
        }
        const int configured=directed?api->SettingInt(mod,"UnitTransformSteps",3):2;
        unsigned initialTarget=0;std::memcpy(&initialTarget,spec+316,4);
        const bool self=initialTarget==id&&!directed&&!legacy;
        const char* error=nullptr;
        char expected[190]{};
        if (directed) api->SettingString(mod, "UnitTransformExpectedPath", "", expected, sizeof(expected));
        const auto readRecord = [&](unsigned identity) {
            const unsigned char* raw = nullptr;
            return lookup(grid(), &raw, identity, 2, 0) && raw
                ? sdgo_test::transforms::Record{raw, 4976} : sdgo_test::transforms::Record{};
        };
        expectsNotice = expected[0] != 0;
        const auto steps = static_cast<unsigned>(configured);
        const bool valid = expected[0]
            ? sdgo_test::transforms::BuildExpected(expected, id, steps, readRecord, path, error)
            : sdgo_test::transforms::Build(id, steps, !directed || legacy, readRecord, path, error, self);
        if (!valid) {
            context->Assert(0,error?error:"native transform path step count is outside 1..16");return SDGO_GAME_TEST_FAIL;
        }
        if (automaticMask < 0 || (automaticMask &&
            (!expectsNotice || !lockInput || (static_cast<unsigned>(automaticMask) >> path.steps)))) {
            context->Assert(0, "automatic native steps require a sealed path and original secondary input");
            return SDGO_GAME_TEST_FAIL;
        }
        initialId=id;
        for(unsigned i=0;i<path.steps;++i){char message[160];
            sprintf_s(message,"native transform path step=%u source=%u target=%u %s",i+1,path.ids[i],path.ids[i+1],
                      expected[0] ? "sealed-expectation" : "field=316");
            context->Observe(message);
        }
    }
    if(!path.contains(id)){
        context->Assert(0,"actor left the selected native record-derived transform path");return SDGO_GAME_TEST_FAIL;
    }
    if (lastMode != mode || lastId != id) {
        using Grid=void*(__cdecl*)();using GridFind=bool(__thiscall*)(void*,const unsigned char**,unsigned,int,char);
        const auto grid=reinterpret_cast<Grid>(api->Symbol(mod,"grid.data"));
        const auto lookup=reinterpret_cast<GridFind>(api->Symbol(mod,"grid.find"));
        const unsigned char* declared=nullptr;unsigned actorTarget=0,declaredTarget=0;
        std::memcpy(&actorTarget,spec+316,4);
        if(grid&&lookup&&lookup(grid(),&declared,id,2,0)&&declared)std::memcpy(&declaredTarget,declared+316,4);
        char message[288];
        sprintf_s(message, "apsalus native probe unit=%u bank=%u mode=%u handle=%u issued=%u completed=%u actor_target=%u grid_target=%u actor_spec=%p grid_spec=%p", id, unit[0xe34], mode, handle, issued, completed,actorTarget,declaredTarget,spec,declared);
        context->Observe(message); lastMode = mode; lastId = id;
    }
    if (completed > controlsVerified) {
        if (verifyRespawn && completed == path.steps && !finalFormCaptured) {
            const auto result = captureForm(context, unit, id);
            if (result != SDGO_GAME_TEST_PASS) return result;
            finalFormAt = context->elapsed_ms;
            finalFormCaptured = true;
        }
        // 00670E10 consumes held actions 0..3 as native movement commands;
        // 00672FD0 consumes action 9 in MouseLButtonControl. Supply mapped
        // inputs only: actual control, motion, attack and rendering run normally.
        auto* node = *reinterpret_cast<unsigned char**>(unit + 8);
        auto* attack = *reinterpret_cast<unsigned char**>(unit + 0x9cc);
        void* nativeInput = input.NativeInput();
        if (!node || !attack || !nativeInput) return SDGO_GAME_TEST_WAIT;
        const auto* position = reinterpret_cast<const float*>(node + 0x88);
        if (!controlAt) {
            for (unsigned i = 0; i < 3; ++i) baseline[i] = position[i];
            moved = attacked = false; controlAt = context->elapsed_ms;
            fireAt = 0; sampledWeapon = 0; ammoSpent = weaponBound = false;
            moveQueries = input.GameplayQueries(0); fireQueries = input.GameplayQueries(9);
        }
        battle_ai::native::Capabilities caps{};
        const unsigned expectedWeapon = *reinterpret_cast<unsigned*>(spec + 585);
        if (!battle_ai::native::ReadCapabilities(unit, caps) || caps.unitId != id ||
            caps.selectedSlot != 0 || !caps.weapons[0].valid || caps.weapons[0].id != expectedWeapon) {
            input.HoldGameplay(0, false); input.HoldGameplay(9, false);
            input.HoldGameplay(14, false); input.HoldGameplay(14, true);
            weaponInput(unit, nativeInput, 0);
            reinterpret_cast<NativeTick>((*reinterpret_cast<void***>(attack))[1])(attack, unit + 0xdc0);
            if (context->elapsed_ms - controlAt > 6000) {
                input.HoldGameplay(14, false);
                context->Assert(0,"after native R commit the original weapon-selection input did not bind the target form's weapon 1");
                return SDGO_GAME_TEST_FAIL;
            }
            return SDGO_GAME_TEST_WAIT;
        }
        input.HoldGameplay(14, false);
        const std::size_t bank = caps.alternate ? 0x56c : 0x24c;
        int16_t ammo = 0;
        if (!battle_ai::native::detail::Read(attack, bank, ammo)) return SDGO_GAME_TEST_WAIT;
        if (!weaponBound) {
            weaponBound = true; sampledWeapon = expectedWeapon; initialAmmo = previousAmmo = ammo;
            fireAt = context->elapsed_ms;
            char message[192];sprintf_s(message,"after R native weapon 1 bound: unit=%u bank=%u slot=0 weapon=%u ammo=%d",id,unsigned(caps.alternate),sampledWeapon,initialAmmo);
            context->Observe(message);
        }
        if (ammo < previousAmmo) {
            ammoSpent = true;
            char message[192];sprintf_s(message,"after R native weapon 1 ammunition consumed: unit=%u weapon=%u before=%d after=%d",id,sampledWeapon,previousAmmo,ammo);
            context->Observe(message);
        }
        previousAmmo = ammo;
        const uint64_t elapsed = context->elapsed_ms - fireAt;
        // Finish the stationary attack before giving movement input. Automatic
        // fixtures wait for natural combat first, so use shorter input leases
        // there and still require the same live attack, movement and ammo proof.
        const uint64_t movementStart = automaticMask ? 3600u : 10000u;
        const uint64_t movementEnd = movementStart + 1500u;
        input.HoldGameplay(0, elapsed >= movementStart && elapsed < movementEnd);
        input.HoldGameplay(9, elapsed < (automaticMask ? 3000u : 8000u));
        // A hidden client does not receive foreground keyboard polling. Drive
        // the same native keyboard/left-button consumers and the same FSM
        // dispatch used by CUnit's native command-0x1d path, on its real control
        // context (unit[0x370]). No position, state, eligibility or ammo write.
        moveInput(unit, nativeInput); fireInput(unit, nativeInput);
        auto dispatchMove = reinterpret_cast<NativeTick>((*reinterpret_cast<void***>(move))[1]);
        auto dispatchAttack = reinterpret_cast<NativeTick>((*reinterpret_cast<void***>(attack))[1]);
        dispatchMove(move, unit + 0xdc0);
        dispatchAttack(attack, unit + 0xdc0);
        const float dx=position[0]-baseline[0],dy=position[1]-baseline[1],dz=position[2]-baseline[2];
        moved = moved || (std::isfinite(dx+dy+dz) && dx*dx+dy*dy+dz*dz > 1.0f && input.GameplayQueries(0)>moveQueries);
        // The active native FSM state is at +4, with Wait at +20. Observe a
        // real attack state entered while the original fire consumer runs.
        const auto state = reinterpret_cast<uintptr_t>(*reinterpret_cast<void**>(attack + 4));
        const auto first = reinterpret_cast<uintptr_t>(attack + 0x20);
        attacked = attacked || (state > first && state < first+0x200 && input.GameplayQueries(9)>fireQueries);
        if (observeLifeEnd) {
            for (const unsigned action : {0u, 9u, 10u, 14u, 15u}) input.HoldGameplay(action, false);
            return SDGO_GAME_TEST_WAIT;
        }
        if (elapsed < movementEnd + 1000) return SDGO_GAME_TEST_WAIT;
        input.HoldGameplay(0, false); input.HoldGameplay(9, false);
        if (!moved || !attacked || (initialAmmo > 0 && !ammoSpent)) {
            char message[224];sprintf_s(message,"after R form %u native weapon 1: weapon=%u moved=%u attack_state=%u ammo_spent=%u initial_ammo=%d move_queries=%u fire_queries=%u",id,sampledWeapon,moved,attacked,ammoSpent,initialAmmo,input.GameplayQueries(0)-moveQueries,input.GameplayQueries(9)-fireQueries);
            context->Assert(0,message);return SDGO_GAME_TEST_FAIL;
        }
        context->Assert(1,"after native R commit, target-form weapon 1 was selected, fired through its original input/attack consumers with real ammunition where applicable, and movement remained usable");
        ++controlsVerified; controlAt=0; settleAt=context->elapsed_ms;
        return SDGO_GAME_TEST_WAIT;
    }
    if (issued > completed) {
        if (awaitingAutomatic && id == path.ids[completed]) {
            // Earn the ordinary skill through real ranged combat. The two
            // original consumers own targeting, aim and damage. Never call
            // the transform request for a declared automatic step.
            void* nativeInput = input.NativeInput();
            auto* attack = *reinterpret_cast<unsigned char**>(unit + 0x9cc);
            if (!nativeInput || !attack) return SDGO_GAME_TEST_WAIT;
            const auto elapsed = context->elapsed_ms - issuedAt;
            if (elapsed > 105000) {
                context->Assert(0, "the automatic transform did not commit under normal combat input");
                return SDGO_GAME_TEST_FAIL;
            }
            if (mode == 0) {
                // Some timed forms are triggered by a third-slot discharge.
                // Keep the normal selection, fire and acknowledgement paths.
                static const int triggerSlot = api->SettingInt(mod, "FirstAutomaticWeaponSlot", 2);
                if (triggerSlot < 1 || triggerSlot > 3) {
                    context->Assert(0, "automatic trigger must be an ordinary weapon slot");
                    return SDGO_GAME_TEST_FAIL;
                }
                const int rangedSlot = id == path.ids[0] ? triggerSlot - 1 : 1;
                battle_ai::native::Capabilities caps{};
                if (battle_ai::native::ReadCapabilities(unit, caps) && caps.selectedSlot != rangedSlot) {
                    input.HoldGameplay(14u + rangedSlot, false);
                    input.HoldGameplay(14u + rangedSlot, true);
                    weaponInput(unit, nativeInput, 0);
                } else {
                    input.HoldGameplay(14u + rangedSlot, false);
                }
                const bool firing = elapsed % 1400 >= 360 && elapsed % 1400 < 1170;
                input.HoldGameplay(0, elapsed % 4200 < 300);
                input.HoldGameplay(9, firing);
                input.HoldGameplay(10, elapsed % 1400 < 360);
                moveInput(unit, nativeInput);
                lockInput(unit, nativeInput);
                fireInput(unit, nativeInput);
            }
            reinterpret_cast<NativeTick>((*reinterpret_cast<void***>(move))[1])(move, unit + 0xdc0);
            reinterpret_cast<NativeTick>((*reinterpret_cast<void***>(attack))[1])(attack, unit + 0xdc0);
            if (!automaticSampleAt || context->elapsed_ms - automaticSampleAt >= 2500) {
                char sample[160];
                sprintf_s(sample, "automatic form wait unit=%u target=%u hp=%u/%u sp=%u", id,
                          path.ids[completed + 1], *reinterpret_cast<unsigned*>(unit+0x38),
                          *reinterpret_cast<unsigned*>(unit+0x3c), *reinterpret_cast<unsigned*>(unit+0xbc8));
                context->Observe(sample);
                automaticSampleAt = context->elapsed_ms;
            }
            return SDGO_GAME_TEST_WAIT;
        }
        if (awaitingAutomatic) for (const unsigned action : {0u, 9u, 10u, 14u, 15u, 16u}) input.HoldGameplay(action, false);
        // In the isolated input desktop, the accepted request can remain
        // queued behind a walking state after the preceding control test.
        // Continue the same original FSM dispatch used above; do not replace
        // state/queue pointers or resend an already admitted request.
        reinterpret_cast<NativeTick>((*reinterpret_cast<void***>(move))[1])(move,unit+0xdc0);
        if (mode == 0 && completed<path.steps && id == path.ids[completed+1] &&
            (path.ids[completed]!=path.ids[completed+1] || unit[0xe34]!=issuedBank)) {
            if (expectsNotice && !packetObserver.SawExpectedNotice()) {
                if (context->elapsed_ms - issuedAt <= (awaitingAutomatic ? 105000u : 3000u)) return SDGO_GAME_TEST_WAIT;
                context->Assert(0, "the new form became visible without its expected original server notice");
                return SDGO_GAME_TEST_FAIL;
            }
            ++completed;
            char message[192];sprintf_s(message,"native transform committed step=%u expected=%u actual=%u mode=%u bank=%u",completed,path.ids[completed],id,mode,unit[0xe34]);
            context->Observe(message);
            context->Assert(1, awaitingAutomatic ? "the automatic route committed without a test-issued transform request"
                                                : "original transform request committed its other form and released movement mode");
            awaitingAutomatic = false;
        } else if (context->elapsed_ms - issuedAt > (awaitingAutomatic ? 105000u : 3000u)) {
            char message[384];sprintf_s(message,"admitted native transform failed its record-derived commit after three seconds: expected=%u actual=%u mode=%u bank=%u controller_target=%u state_offset=%08X queued_offset=%08X",path.ids[completed+1],id,mode,unit[0xe34],*reinterpret_cast<unsigned*>(move+0x2b0),static_cast<unsigned>(*reinterpret_cast<uintptr_t*>(move+4)-reinterpret_cast<uintptr_t>(move)),static_cast<unsigned>(*reinterpret_cast<uintptr_t*>(move+8)-reinterpret_cast<uintptr_t>(move)));
            context->Assert(0,message);
            return SDGO_GAME_TEST_FAIL;
        }
        return SDGO_GAME_TEST_WAIT;
    }
    if (completed == path.steps && controlsVerified == path.steps) return SDGO_GAME_TEST_PASS;
    if (context->elapsed_ms > 500 && context->elapsed_ms-settleAt > 500 && mode == 0) {
        if(lastRequestAt&&context->elapsed_ms-lastRequestAt<500)return SDGO_GAME_TEST_WAIT;
        lastRequestAt=context->elapsed_ms;
        if(!admissionAt)admissionAt=context->elapsed_ms;
        const unsigned previousBank=unit[0xe34];
        if (expectsNotice) {
            std::uint32_t pilot = 0;
            std::memcpy(&pilot, unit + 0x2b68, sizeof(pilot));
            packetObserver.ExpectNotice(pilot, path.ids[completed + 1]);
        }
        if ((static_cast<unsigned>(automaticMask) & (1u << completed)) != 0) {
            ++issued;
            issuedAt = context->elapsed_ms;
            issuedBank = previousBank;
            awaitingAutomatic = true;
            automaticSampleAt = 0;
            return SDGO_GAME_TEST_WAIT;
        }
        const unsigned result = request(move);
        // AL is the native admission result. A denied local request has not
        // started a transformation; wait for normal reload/cooldown/eligibility
        // instead of treating that denial as an unfinished committed transform.
        if(!result){
            if(!deniedObservationAt||context->elapsed_ms-deniedObservationAt>=2000){
                const auto* action=*reinterpret_cast<const unsigned char**>(move+0x224);
                const auto* definition=*reinterpret_cast<const unsigned char**>(unit+0xab0);
                const unsigned condition=definition?definition[0x140]:0;
                short ammo=-1,maximum=-1;
                if(action&&(condition==2||condition==5)){
                    const unsigned offset=condition==2?0x3dc:0x6fc;
                    const auto* weapon=*reinterpret_cast<const unsigned char*const*>(action+offset+12);
                    std::memcpy(&ammo,action+offset,2);if(weapon)std::memcpy(&maximum,weapon+0x7c,2);
                }
                char message[224];sprintf_s(message,"native transform admission denied unit=%u condition=%u action_block=%u ammo=%d max=%d waited_ms=%llu",id,condition,action?action[0x9b2]:0,ammo,maximum,static_cast<unsigned long long>(context->elapsed_ms-admissionAt));
                context->Observe(message);deniedObservationAt=context->elapsed_ms;
            }
            if(context->elapsed_ms-admissionAt>20000){
                context->Assert(0,"native transform admission stayed denied after normal reload/cooldown waiting; eligibility was not overridden");return SDGO_GAME_TEST_FAIL;
            }
            return SDGO_GAME_TEST_WAIT;
        }
        admissionAt=deniedObservationAt=0;
        ++issued; issuedAt = context->elapsed_ms;issuedBank=previousBank;
        // Admission alone is insufficient. Require the actual form commit and
        // released movement state; never resend an admitted request each frame.
        char message[192];
        sprintf_s(message,"apsalus probe: original transform request issued, immediate return=%u; state=%08X queued=%08X target=%u local=%u hp=%u",result,static_cast<unsigned>(*reinterpret_cast<uintptr_t*>(move+4)-reinterpret_cast<uintptr_t>(move)),static_cast<unsigned>(*reinterpret_cast<uintptr_t*>(move+8)-reinterpret_cast<uintptr_t>(move)),*reinterpret_cast<unsigned*>(move+0x2b0),unit[0x2b65],*reinterpret_cast<unsigned*>(unit+0x38));
        context->Observe(message);
    }
    return SDGO_GAME_TEST_WAIT;
}
}
