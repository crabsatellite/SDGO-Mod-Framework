#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "sdgo/unit_script_vm.h"

namespace {

using namespace sdgo::unit_scripts;

struct MockBridge final : public ScriptHostBridge {
    std::uint64_t now = 1000;
    ScriptUnitSnapshot unit{};
    std::vector<ScriptActorSnapshot> enemies;
    std::vector<ScriptActorSnapshot> allies;
    std::vector<std::uint32_t> activeSkills;
    std::vector<std::string> logs;
    std::vector<std::uint32_t> requestedForms;
    std::vector<std::uint32_t> setHps;
    std::vector<std::uint32_t> healPercents;
    struct DmgCall { std::uint32_t target, amount, weapon; };
    std::vector<DmgCall> dealtDamages;
    struct FxCall { std::uint32_t target, weapon; };
    std::vector<FxCall> appliedEffects;
    struct ReloadCall { std::uint32_t slot; std::int32_t ammo, ticks; };
    std::vector<ReloadCall> reloadCalls;
    struct BlockCall { std::uint32_t slot; bool blocked; };
    std::vector<BlockCall> blockCalls;
    struct SigCall { std::uint8_t id, arg; std::uint32_t target; };
    std::vector<SigCall> signals;

    std::uint64_t NowMs() override { return now; }
    void Log(int /*level*/, const char* scriptId, const char* msg) override {
        logs.push_back(std::string(scriptId ? scriptId : "") + ":" + (msg ? msg : ""));
    }
    bool GetUnit(ScriptUnitSnapshot& out) override { out = unit; return true; }
    bool HasSkill(std::uint32_t skillId) override {
        for (std::uint32_t s : activeSkills) if (s == skillId) return true;
        return false;
    }
    void GetActors(bool isEnemy, float maxRadius, std::vector<ScriptActorSnapshot>& out) override {
        out.clear();
        const auto& src = isEnemy ? enemies : allies;
        for (const auto& a : src) {
            if (maxRadius <= 0.0f || !a.hasPosition || a.distance <= maxRadius) out.push_back(a);
        }
    }
    bool RequestForm(std::uint32_t targetUnitId) override { requestedForms.push_back(targetUnitId); return true; }
    bool SetHp(std::uint32_t newHp) override { setHps.push_back(newHp); return true; }
    bool HealPercent(std::uint32_t pct) override { healPercents.push_back(pct); return true; }
    bool DealDamage(std::uint32_t target, std::uint32_t amount, std::uint32_t weapon) override {
        dealtDamages.push_back({target, amount, weapon});
        return true;
    }
    bool ApplyEffect(std::uint32_t target, std::uint32_t weapon) override {
        appliedEffects.push_back({target, weapon});
        return true;
    }
    bool SetSlotReload(std::uint32_t slot, std::int32_t ammo, std::int32_t ticks) override {
        reloadCalls.push_back({slot, ammo, ticks});
        return true;
    }
    bool SetSlotBlocked(std::uint32_t slot, bool blocked) override {
        blockCalls.push_back({slot, blocked});
        return true;
    }
    bool SendSignal(std::uint8_t id, std::uint8_t arg, std::uint32_t target) override {
        signals.push_back({id, arg, target});
        return true;
    }
};

void TestFormatRoundTripAndValidation() {
    ScriptEntry e;
    e.scriptId = "demo.overdrive";
    e.sideFlags = kSideBoth;
    e.unitIds = {99001, 99002};
    e.auxWeaponIds = {88001, 88002};
    e.source = "return { on_spawn = function(ctx) ctx.state.ready = true end }";

    const auto raw = EncodeBundle({e}, 0x12345678u);
    ScriptBundle parsed;
    std::string err;
    assert(parsed.Parse(raw, err, 0x12345678u));
    assert(err.empty());
    assert(parsed.entries.size() == 1);
    assert(parsed.FindForUnit(99001, kSideClient) != nullptr);
    assert(parsed.FindForUnit(99002, kSideServer) != nullptr);
    assert(parsed.FindForUnit(99003, kSideServer) == nullptr);

    // Mismatched catalogHash fails closed
    assert(!parsed.Parse(raw, err, 0x99999999u));
    // Tampered payload fails hash check
    auto bad = raw;
    bad.back() ^= 0x55u;
    assert(!parsed.Parse(bad, err, 0x12345678u));
}

void TestSandboxBlocksDangerousGlobals() {
    ScriptEntry e;
    e.scriptId = "sandbox.check";
    e.sideFlags = kSideServer;
    e.unitIds = {99100};
    e.source = R"(
return {
    on_spawn = function(ctx)
        assert(io == nil, "io must not exist")
        assert(os == nil, "os must not exist")
        assert(package == nil, "package must not exist")
        assert(debug == nil, "debug must not exist")
        assert(dofile == nil, "dofile must not exist")
        assert(loadfile == nil, "loadfile must not exist")
        assert(load == nil, "load must not exist")
        assert(string.dump == nil, "string.dump must not exist")
        ctx.state.verified = true
        ctx:log("sandbox-ok")
    end
}
)";
    ScriptBundle bundle;
    std::string err;
    assert(bundle.Parse(EncodeBundle({e}), err));
    UnitScriptVm vm(kSideServer);
    assert(vm.LoadBundle(bundle, err));
    MockBridge bridge;
    vm.OnSpawn(1, 99100, bridge);
    const auto st = vm.ReadState();
    assert(st.runtime_errors == 0);
    assert(bridge.logs.size() == 1 && bridge.logs[0] == "sandbox.check:sandbox-ok");
}

void TestInstructionBudgetStopsInfiniteLoop() {
    ScriptEntry e;
    e.scriptId = "budget.loop";
    e.sideFlags = kSideServer;
    e.unitIds = {99200};
    e.source = "return { on_tick = function(ctx) while true do end end }";
    ScriptBundle bundle;
    std::string err;
    assert(bundle.Parse(EncodeBundle({e}), err));
    UnitScriptVm vm(kSideServer, kDefaultMaxMemoryBytes, 5000);
    assert(vm.LoadBundle(bundle, err));
    MockBridge bridge;
    vm.OnTick(7, 99200, 50, bridge);
    const auto st = vm.ReadState();
    assert(st.runtime_errors == 1);
    assert(st.budget_aborts == 1);
    assert(!bridge.logs.empty());
}

void TestLethalRescueAndDotAndTransformGate() {
    ScriptEntry e;
    e.scriptId = "combat.mechanics_demo";
    e.sideFlags = kSideServer;
    e.unitIds = {99301, 99302};
    e.auxWeaponIds = {88301, 88302};
    e.source = R"(
return {
    on_spawn = function(ctx)
        ctx.state.rescued = false
        ctx.state.burns = {}
    end,
    on_can_transform = function(ctx, ev)
        if ev.from_unit_id == 99301 and ev.is_manual then
            return false
        end
        return true
    end,
    on_damage_incoming = function(ctx, ev)
        local u = ctx:get_unit()
        if u.unit_id == 99301 and not ctx.state.rescued then
            if ev.hp - ev.damage <= math.floor(ev.max_hp * 0.2) then
                ctx.state.rescued = true
                ctx:request_form(99302)
                ctx:heal_percent(70)
                if ev.damage >= ev.hp then
                    return ev.hp - 1
                end
            end
        end
        return ev.damage
    end,
    on_hit_dealt = function(ctx, ev)
        if ev.weapon_id == 88301 then
            ctx.state.burns[ev.target_pilot_id] = {
                until_ms = ctx:now_ms() + 3000,
                next_ms = ctx:now_ms() + 1000,
                dmg = 200
            }
        end
    end,
    on_tick = function(ctx, dt)
        local now = ctx:now_ms()
        for pid, b in pairs(ctx.state.burns or {}) do
            if now >= b.next_ms then
                ctx:deal_damage(pid, b.dmg, 88301)
                ctx:apply_effect(pid, 88302)
                b.next_ms = b.next_ms + 1000
            end
            if now >= b.until_ms then
                ctx.state.burns[pid] = nil
            end
        end
    end
}
)";
    ScriptBundle bundle;
    std::string err;
    assert(bundle.Parse(EncodeBundle({e}), err));
    UnitScriptVm vm(kSideServer);
    assert(vm.LoadBundle(bundle, err));

    MockBridge bridge;
    bridge.unit.pilotId = 1001;
    bridge.unit.rootUnitId = 99301;
    bridge.unit.unitId = 99301;
    bridge.unit.hp = 1000;
    bridge.unit.maxHp = 10000;
    bridge.unit.alive = true;

    vm.OnSpawn(42, 99301, bridge);
    // Manual transform from 99301 is blocked; scripted is allowed
    assert(!vm.OnCanTransform(42, 99301, {99301, 99302, true}, bridge));
    assert(vm.OnCanTransform(42, 99301, {99301, 99302, false}, bridge));

    // Lethal incoming hit triggers rescue at 1 HP + form swap + 70% heal
    ScriptDamageIncomingEvent hit{};
    hit.attackerPilotId = 2002;
    hit.weaponId = 40001;
    hit.damage = 5000;
    hit.hp = 1000;
    hit.maxHp = 10000;
    const auto decision = vm.OnDamageIncoming(42, 99301, hit, bridge);
    assert(decision.modified);
    assert(decision.finalDamage == 999);
    assert(bridge.requestedForms.size() == 1 && bridge.requestedForms[0] == 99302);
    assert(bridge.healPercents.size() == 1 && bridge.healPercents[0] == 70);

    // Hit dealt schedules DoT ticks
    vm.OnHitDealt(42, 99302, {2002, 10001, 88301, 1400, 10000, 8600, false}, bridge);
    bridge.now = 2100;
    vm.OnTick(42, 99302, 50, bridge);
    assert(bridge.dealtDamages.size() == 1);
    assert(bridge.dealtDamages[0].target == 2002 && bridge.dealtDamages[0].amount == 200);
    assert(bridge.appliedEffects.size() == 1 && bridge.appliedEffects[0].weapon == 88302);
    assert(vm.ReadState().runtime_errors == 0);
}

void TestClientReloadLockAndSignal() {
    ScriptEntry e;
    e.scriptId = "client.reload_lock";
    e.sideFlags = kSideClient;
    e.unitIds = {99401, 99402};
    e.source = R"(
return {
    on_form_change = function(ctx, ev)
        if ev.from_unit_id == 99402 and ev.to_unit_id == 99401 then
            ctx.state.lock_until = ctx:now_ms() + 5000
            ctx:set_slot_blocked(3, true)
            ctx:set_slot_reload(3, 0, 300)
        end
    end,
    on_tick = function(ctx, dt)
        if ctx.state.lock_until and ctx:now_ms() >= ctx.state.lock_until then
            ctx.state.lock_until = nil
            ctx:set_slot_blocked(3, false)
        end
        local enemies = ctx:get_enemies(1500)
        if #enemies > 0 then
            ctx:send_signal(1, 0, enemies[1].pilot_id)
        end
    end
}
)";
    ScriptBundle bundle;
    std::string err;
    assert(bundle.Parse(EncodeBundle({e}), err));
    UnitScriptVm vm(kSideClient);
    assert(vm.LoadBundle(bundle, err));

    MockBridge bridge;
    bridge.unit.pilotId = 1001;
    bridge.unit.unitId = 99401;
    bridge.unit.localPlayer = true;
    ScriptActorSnapshot enemy{};
    enemy.pilotId = 2002;
    enemy.unitId = 10005;
    enemy.alive = true;
    enemy.hasPosition = true;
    enemy.distance = 850.0f;
    bridge.enemies.push_back(enemy);

    vm.OnFormChange(99, 99401, {99402, 99401}, bridge);
    assert(bridge.blockCalls.size() == 1 && bridge.blockCalls[0].slot == 3 && bridge.blockCalls[0].blocked);
    assert(bridge.reloadCalls.size() == 1 && bridge.reloadCalls[0].ammo == 0 && bridge.reloadCalls[0].ticks == 300);

    bridge.now = 7000;
    vm.OnTick(99, 99401, 50, bridge);
    assert(bridge.blockCalls.size() == 2 && !bridge.blockCalls[1].blocked);
    assert(bridge.signals.size() == 1 && bridge.signals[0].id == 1 && bridge.signals[0].target == 2002);
    assert(vm.ReadState().runtime_errors == 0);
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "--parse") == 0) {
        std::ifstream in(argv[2], std::ios::binary);
        if (!in) {
            std::fprintf(stderr, "unit_scripts_parse: cannot open %s\n", argv[2]);
            return 2;
        }
        std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(in)),
                                      std::istreambuf_iterator<char>());
        ScriptBundle bundle;
        std::string err;
        if (!bundle.Parse(raw, err, 0u)) {
            std::fprintf(stderr, "unit_scripts_parse: %s\n", err.c_str());
            return 3;
        }
        UnitScriptVm clientVm(kSideClient);
        if (!clientVm.LoadBundle(bundle, err)) {
            std::fprintf(stderr, "unit_scripts_parse(client): %s\n", err.c_str());
            return 4;
        }
        UnitScriptVm serverVm(kSideServer);
        if (!serverVm.LoadBundle(bundle, err)) {
            std::fprintf(stderr, "unit_scripts_parse(server): %s\n", err.c_str());
            return 5;
        }
        const auto cst = clientVm.ReadState();
        const auto sst = serverVm.ReadState();
        std::printf("unit_scripts_parse: %zu entries accepted (client=%u server=%u)\n",
                    bundle.entries.size(), cst.loaded_count, sst.loaded_count);
        return 0;
    }
    TestFormatRoundTripAndValidation();
    TestSandboxBlocksDangerousGlobals();
    TestInstructionBudgetStopsInfiniteLoop();
    TestLethalRescueAndDotAndTransformGate();
    TestClientReloadLockAndSignal();
    std::printf("unit_scripts_test: all checks passed\n");
    return 0;
}
