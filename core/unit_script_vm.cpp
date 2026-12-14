#include "sdgo/unit_script_vm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

namespace sdgo::unit_scripts {

namespace {

constexpr const char* kCtxMetaName = "sdgo.unit_script.ctx";
constexpr const char* kStateTableKey = "sdgo_unit_script_actor_states";
constexpr const char* kScriptTableKey = "sdgo_unit_script_modules";
constexpr const char* kActiveCallKey = "sdgo_unit_script_active_call";
constexpr int kMaxLogMessagesPerCallback = 8;

struct AllocatorState {
    std::size_t used = 0;
    std::size_t limit = kDefaultMaxMemoryBytes;
};

void* SandboxedAlloc(void* ud, void* ptr, std::size_t osize, std::size_t nsize) {
    auto* state = static_cast<AllocatorState*>(ud);
    if (!state) return nullptr;
    const std::size_t oldBytes = ptr ? osize : 0;
    if (nsize == 0) {
        if (ptr) {
            state->used = (state->used >= oldBytes) ? (state->used - oldBytes) : 0;
            std::free(ptr);
        }
        return nullptr;
    }
    if (nsize > oldBytes && (nsize - oldBytes) > (state->limit - state->used)) {
        return nullptr;
    }
    void* next = std::realloc(ptr, nsize);
    if (!next) return nullptr;
    state->used = state->used - oldBytes + nsize;
    return next;
}

struct ActiveCallContext {
    ScriptHostBridge* bridge = nullptr;
    const ScriptEntry* entry = nullptr;
    std::uint8_t sideMask = 0;
    std::uint64_t actorKey = 0;
    std::uint64_t* actionsExecuted = nullptr;
    bool* budgetExceeded = nullptr;
    int logsThisCall = 0;
};

void InstructionBudgetHook(lua_State* L, lua_Debug* /*ar*/) {
    lua_getfield(L, LUA_REGISTRYINDEX, kActiveCallKey);
    auto* active = static_cast<ActiveCallContext*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    if (active && active->budgetExceeded) {
        *active->budgetExceeded = true;
    }
    luaL_error(L, "unit script exceeded instruction budget");
}

ActiveCallContext* RequireActiveCall(lua_State* L) {
    luaL_checkudata(L, 1, kCtxMetaName);
    lua_getfield(L, LUA_REGISTRYINDEX, kActiveCallKey);
    auto* active = static_cast<ActiveCallContext*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    if (!active || !active->bridge || !active->entry) {
        luaL_error(L, "unit script context is no longer active");
    }
    return active;
}

int LuaCtxNowMs(lua_State* L) {
    auto* active = RequireActiveCall(L);
    lua_pushinteger(L, static_cast<lua_Integer>(active->bridge->NowMs()));
    return 1;
}

int LuaCtxSide(lua_State* L) {
    auto* active = RequireActiveCall(L);
    lua_pushstring(L, active->sideMask == kSideServer ? "server" : "client");
    return 1;
}

int LuaCtxLog(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const char* msg = luaL_checkstring(L, 2);
    if (active->logsThisCall < kMaxLogMessagesPerCallback) {
        ++active->logsThisCall;
        active->bridge->Log(1, active->entry->scriptId.c_str(), msg);
    }
    return 0;
}

int LuaCtxGetUnit(lua_State* L) {
    auto* active = RequireActiveCall(L);
    ScriptUnitSnapshot snap{};
    if (!active->bridge->GetUnit(snap)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 22);
    auto setInt = [L](const char* key, lua_Integer val) {
        lua_pushinteger(L, val);
        lua_setfield(L, -2, key);
    };
    auto setNum = [L](const char* key, lua_Number val) {
        lua_pushnumber(L, val);
        lua_setfield(L, -2, key);
    };
    auto setBool = [L](const char* key, bool val) {
        lua_pushboolean(L, val ? 1 : 0);
        lua_setfield(L, -2, key);
    };
    setInt("pilot_id", static_cast<lua_Integer>(snap.pilotId));
    setInt("root_unit_id", static_cast<lua_Integer>(snap.rootUnitId));
    setInt("unit_id", static_cast<lua_Integer>(snap.unitId));
    setInt("hp", static_cast<lua_Integer>(snap.hp));
    setInt("max_hp", static_cast<lua_Integer>(snap.maxHp));
    setInt("shield", static_cast<lua_Integer>(snap.shield));
    setInt("team", static_cast<lua_Integer>(snap.team));
    setBool("alive", snap.alive);
    setBool("local_player", snap.localPlayer);
    setBool("melee_busy", snap.meleeBusy);
    setBool("special_busy", snap.specialBusy);
    setInt("form_elapsed_ms", static_cast<lua_Integer>(snap.formElapsedMs));
    setInt("weapon_slot", static_cast<lua_Integer>(snap.weaponSlot));
    setInt("weapon_id", static_cast<lua_Integer>(snap.weaponId));
    setNum("x", snap.x);
    setNum("y", snap.y);
    setNum("z", snap.z);
    setNum("fx", snap.fx);
    setNum("fy", snap.fy);
    setNum("fz", snap.fz);
    setNum("yaw", snap.yaw);

    lua_createtable(L, 4, 0);
    for (int i = 0; i < 4; ++i) {
        lua_pushinteger(L, static_cast<lua_Integer>(snap.weaponIds[i]));
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "weapon_ids");

    lua_createtable(L, 4, 0);
    for (int i = 0; i < 4; ++i) {
        lua_pushinteger(L, static_cast<lua_Integer>(snap.weaponAmmo[i]));
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "weapon_ammo");
    return 1;
}

int LuaCtxHasSkill(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer skillId = luaL_checkinteger(L, 2);
    const bool ok = (skillId > 0) && active->bridge->HasSkill(static_cast<std::uint32_t>(skillId));
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int PushActorsImpl(lua_State* L, bool enemies) {
    auto* active = RequireActiveCall(L);
    float radius = 0.0f;
    if (lua_gettop(L) >= 2 && !lua_isnil(L, 2)) {
        const lua_Number r = luaL_checknumber(L, 2);
        if (std::isfinite(r) && r > 0.0) {
            radius = static_cast<float>(r);
        }
    }
    std::vector<ScriptActorSnapshot> actors;
    active->bridge->GetActors(enemies, radius, actors);
    lua_createtable(L, static_cast<int>(actors.size()), 0);
    for (std::size_t i = 0; i < actors.size(); ++i) {
        const auto& a = actors[i];
        lua_createtable(L, 0, 10);
        lua_pushinteger(L, static_cast<lua_Integer>(a.pilotId));
        lua_setfield(L, -2, "pilot_id");
        lua_pushinteger(L, static_cast<lua_Integer>(a.unitId));
        lua_setfield(L, -2, "unit_id");
        lua_pushinteger(L, static_cast<lua_Integer>(a.hp));
        lua_setfield(L, -2, "hp");
        lua_pushinteger(L, static_cast<lua_Integer>(a.maxHp));
        lua_setfield(L, -2, "max_hp");
        lua_pushinteger(L, static_cast<lua_Integer>(a.team));
        lua_setfield(L, -2, "team");
        lua_pushboolean(L, a.alive ? 1 : 0);
        lua_setfield(L, -2, "alive");
        if (a.hasPosition) {
            lua_pushnumber(L, a.x);
            lua_setfield(L, -2, "x");
            lua_pushnumber(L, a.y);
            lua_setfield(L, -2, "y");
            lua_pushnumber(L, a.z);
            lua_setfield(L, -2, "z");
            lua_pushnumber(L, a.distance);
            lua_setfield(L, -2, "distance");
        }
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

int LuaCtxGetEnemies(lua_State* L) { return PushActorsImpl(L, true); }
int LuaCtxGetAllies(lua_State* L) { return PushActorsImpl(L, false); }

int LuaCtxRequestForm(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer target = luaL_checkinteger(L, 2);
    bool ok = false;
    if (target > 0) {
        const auto uid = static_cast<std::uint32_t>(target);
        if (active->entry->HasUnitId(uid)) {
            ok = active->bridge->RequestForm(uid);
            if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxSetHp(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer hp = luaL_checkinteger(L, 2);
    bool ok = false;
    if (active->sideMask == kSideServer && hp > 0 && hp <= 1000000) {
        ok = active->bridge->SetHp(static_cast<std::uint32_t>(hp));
        if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxHealPercent(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer pct = luaL_checkinteger(L, 2);
    bool ok = false;
    if (active->sideMask == kSideServer && pct >= 1 && pct <= 100) {
        ok = active->bridge->HealPercent(static_cast<std::uint32_t>(pct));
        if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxDealDamage(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer targetPilot = luaL_checkinteger(L, 2);
    const lua_Integer amount = luaL_checkinteger(L, 3);
    const lua_Integer weaponId = luaL_checkinteger(L, 4);
    bool ok = false;
    if (active->sideMask == kSideServer && targetPilot != 0 && amount >= 1 && amount <= 20000 && weaponId > 0) {
        ok = active->bridge->DealDamage(
            static_cast<std::uint32_t>(targetPilot),
            static_cast<std::uint32_t>(amount),
            static_cast<std::uint32_t>(weaponId));
        if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxApplyEffect(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer targetPilot = luaL_checkinteger(L, 2);
    const lua_Integer carrierWeaponId = luaL_checkinteger(L, 3);
    bool ok = false;
    if (active->sideMask == kSideServer && targetPilot != 0 && carrierWeaponId > 0) {
        ok = active->bridge->ApplyEffect(
            static_cast<std::uint32_t>(targetPilot),
            static_cast<std::uint32_t>(carrierWeaponId));
        if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxSetSlotReload(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer slot = luaL_checkinteger(L, 2);
    const lua_Integer ammo = luaL_checkinteger(L, 3);
    const lua_Integer cooldownTicks = luaL_checkinteger(L, 4);
    bool ok = false;
    if (active->sideMask == kSideClient && slot >= 1 && slot <= 3 &&
        ammo >= 0 && ammo <= 32767 && cooldownTicks >= 0 && cooldownTicks <= 32767) {
        ok = active->bridge->SetSlotReload(
            static_cast<std::uint32_t>(slot),
            static_cast<std::int32_t>(ammo),
            static_cast<std::int32_t>(cooldownTicks));
        if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxSetSlotBlocked(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer slot = luaL_checkinteger(L, 2);
    const bool blocked = lua_toboolean(L, 3) != 0;
    bool ok = false;
    if (active->sideMask == kSideClient && slot >= 1 && slot <= 3) {
        ok = active->bridge->SetSlotBlocked(static_cast<std::uint32_t>(slot), blocked);
        if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxSetNodeVisible(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const char* name = luaL_checkstring(L, 2);
    const bool visible = lua_toboolean(L, 3) != 0;
    bool ok = false;
    if (active->sideMask == kSideClient && name && name[0] != '\0' && std::strlen(name) < 32) {
        ok = active->bridge->SetNodeVisible(name, visible);
        if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxSendSignal(lua_State* L) {
    auto* active = RequireActiveCall(L);
    const lua_Integer signalId = luaL_checkinteger(L, 2);
    const lua_Integer arg = luaL_optinteger(L, 3, 0);
    const lua_Integer targetPilot = luaL_optinteger(L, 4, 0);
    bool ok = false;
    if (active->sideMask == kSideClient &&
        signalId >= 0 && signalId <= 255 && arg >= 0 && arg <= 255) {
        ok = active->bridge->SendSignal(
            static_cast<std::uint8_t>(signalId),
            static_cast<std::uint8_t>(arg),
            static_cast<std::uint32_t>(targetPilot));
        if (ok && active->actionsExecuted) ++(*active->actionsExecuted);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaCtxIndex(lua_State* L) {
    const char* key = luaL_checkstring(L, 2);
    if (std::strcmp(key, "state") == 0) {
        auto* active = RequireActiveCall(L);
        lua_getfield(L, LUA_REGISTRYINDEX, kStateTableKey);
        const std::string actorId = std::to_string(active->actorKey);
        lua_getfield(L, -1, actorId.c_str());
        if (!lua_istable(L, -1)) {
            lua_pop(L, 1);
            lua_newtable(L);
            lua_pushvalue(L, -1);
            lua_setfield(L, -3, actorId.c_str());
        }
        lua_remove(L, -2);
        return 1;
    }
    lua_getmetatable(L, 1);
    lua_getfield(L, -1, "__methods");
    lua_pushvalue(L, 2);
    lua_rawget(L, -2);
    return 1;
}

void OpenSandboxedLibraries(lua_State* L) {
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    lua_pop(L, 1);
    // Strip all code-loading, GC-control, and stdout-print primitives from base.
    const char* blockedBase[] = {
        "dofile", "loadfile", "load", "loadstring", "collectgarbage", "print",
    };
    for (const char* name : blockedBase) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }

    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 1);

    // Strip string.dump to avoid bytecode inspection/reloading tricks.
    lua_getglobal(L, "string");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        lua_setfield(L, -2, "dump");
    }
    lua_pop(L, 1);

    // Prepare ctx metatable
    luaL_newmetatable(L, kCtxMetaName);
    lua_pushcfunction(L, &LuaCtxIndex);
    lua_setfield(L, -2, "__index");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");

    lua_newtable(L);
    const luaL_Reg methods[] = {
        {"now_ms", &LuaCtxNowMs},
        {"side", &LuaCtxSide},
        {"log", &LuaCtxLog},
        {"get_unit", &LuaCtxGetUnit},
        {"has_skill", &LuaCtxHasSkill},
        {"get_enemies", &LuaCtxGetEnemies},
        {"get_allies", &LuaCtxGetAllies},
        {"request_form", &LuaCtxRequestForm},
        {"set_hp", &LuaCtxSetHp},
        {"heal_percent", &LuaCtxHealPercent},
        {"deal_damage", &LuaCtxDealDamage},
        {"apply_effect", &LuaCtxApplyEffect},
        {"set_slot_reload", &LuaCtxSetSlotReload},
        {"set_slot_blocked", &LuaCtxSetSlotBlocked},
        {"set_node_visible", &LuaCtxSetNodeVisible},
        {"send_signal", &LuaCtxSendSignal},
        {nullptr, nullptr},
    };
    luaL_setfuncs(L, methods, 0);
    lua_setfield(L, -2, "__methods");
    lua_pop(L, 1);

    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, kStateTableKey);
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, kScriptTableKey);
}

} // namespace

struct UnitScriptVm::Impl {
    std::uint8_t sideMask = kSideClient;
    std::size_t maxMemoryBytes = kDefaultMaxMemoryBytes;
    int instructionBudget = kDefaultInstructionBudget;
    AllocatorState allocState{};
    lua_State* L = nullptr;
    ScriptBundle bundle;
    std::unordered_map<std::string, int> loadedScripts;
    std::unordered_set<std::uint64_t> activeActors;
    std::uint64_t callbackCalls = 0;
    std::uint64_t runtimeErrors = 0;
    std::uint64_t budgetAborts = 0;
    std::uint64_t actionsExecuted = 0;
    std::string lastError;

    ~Impl() {
        CloseLua();
    }

    void CloseLua() {
        if (L) {
            lua_close(L);
            L = nullptr;
        }
        allocState.used = 0;
        loadedScripts.clear();
        activeActors.clear();
    }

    bool InitLua(std::string& error) {
        CloseLua();
        allocState.used = 0;
        allocState.limit = maxMemoryBytes;
        L = lua_newstate(&SandboxedAlloc, &allocState);
        if (!L) {
            error = "failed to allocate sandboxed Lua VM";
            return false;
        }
        OpenSandboxedLibraries(L);
        return true;
    }

    void RecordError(const char* scriptId, const std::string& msg, ScriptHostBridge* bridge) {
        ++runtimeErrors;
        lastError = std::string(scriptId ? scriptId : "<unknown>") + ": " + msg;
        if (bridge) {
            bridge->Log(3, scriptId ? scriptId : "<unknown>", msg.c_str());
        }
    }

    template <typename PushArgs, typename HandleResult>
    void InvokeCallback(std::uint64_t actorKey, std::uint32_t unitId,
                        const char* callbackName, ScriptHostBridge& bridge,
                        PushArgs&& pushArgs, HandleResult&& handleResult) {
        if (!L) return;
        const ScriptEntry* entry = bundle.FindForUnit(unitId, sideMask);
        if (!entry) return;
        const auto modIt = loadedScripts.find(entry->scriptId);
        if (modIt == loadedScripts.end()) return;

        activeActors.insert(actorKey);
        const int baseTop = lua_gettop(L);

        lua_getfield(L, LUA_REGISTRYINDEX, kScriptTableKey);
        lua_getfield(L, -1, entry->scriptId.c_str());
        lua_remove(L, -2);
        if (!lua_istable(L, -1)) {
            lua_settop(L, baseTop);
            return;
        }
        lua_getfield(L, -1, callbackName);
        lua_remove(L, -2);
        if (!lua_isfunction(L, -1)) {
            lua_settop(L, baseTop);
            return;
        }

        // Push ctx userdata
        lua_newuserdatauv(L, sizeof(int), 0);
        luaL_getmetatable(L, kCtxMetaName);
        lua_setmetatable(L, -2);

        const int extraArgs = pushArgs(L);

        bool budgetHit = false;
        ActiveCallContext active{};
        active.bridge = &bridge;
        active.entry = entry;
        active.sideMask = sideMask;
        active.actorKey = actorKey;
        active.actionsExecuted = &actionsExecuted;
        active.budgetExceeded = &budgetHit;

        lua_pushlightuserdata(L, &active);
        lua_setfield(L, LUA_REGISTRYINDEX, kActiveCallKey);
        lua_sethook(L, &InstructionBudgetHook, LUA_MASKCOUNT, instructionBudget);

        ++callbackCalls;
        const int rc = lua_pcall(L, 1 + extraArgs, 1, 0);

        lua_sethook(L, nullptr, 0, 0);
        lua_pushnil(L);
        lua_setfield(L, LUA_REGISTRYINDEX, kActiveCallKey);

        if (rc != LUA_OK) {
            const char* errText = lua_tostring(L, -1);
            if (budgetHit) ++budgetAborts;
            RecordError(entry->scriptId.c_str(),
                        errText ? errText : "unknown script error", &bridge);
        } else {
            handleResult(L);
        }
        lua_settop(L, baseTop);
    }
};

UnitScriptVm::UnitScriptVm(std::uint8_t sideMask, std::size_t maxMemoryBytes, int instructionBudget)
    : impl_(std::make_unique<Impl>()) {
    impl_->sideMask = sideMask;
    impl_->maxMemoryBytes = maxMemoryBytes ? maxMemoryBytes : kDefaultMaxMemoryBytes;
    impl_->instructionBudget = instructionBudget > 0 ? instructionBudget : kDefaultInstructionBudget;
}

UnitScriptVm::~UnitScriptVm() = default;

void UnitScriptVm::Clear() {
    impl_->CloseLua();
    impl_->bundle.Clear();
    impl_->lastError.clear();
}

bool UnitScriptVm::LoadBundle(const ScriptBundle& bundle, std::string& error) {
    error.clear();
    Clear();
    impl_->bundle = bundle;

    bool anyForSide = false;
    for (const auto& entry : impl_->bundle.entries) {
        if (entry.SupportsSide(impl_->sideMask)) {
            anyForSide = true;
            break;
        }
    }
    if (!anyForSide) {
        return true;
    }
    if (!impl_->InitLua(error)) {
        impl_->lastError = error;
        return false;
    }

    lua_State* L = impl_->L;
    for (const auto& entry : impl_->bundle.entries) {
        if (!entry.SupportsSide(impl_->sideMask)) continue;
        const std::string chunkName = "@" + entry.scriptId;
        // Restrict to text chunks only ("t"): reject precompiled Lua bytecode.
        if (luaL_loadbufferx(L, entry.source.data(), entry.source.size(), chunkName.c_str(), "t") != LUA_OK) {
            const char* errText = lua_tostring(L, -1);
            error = "compile failed for " + entry.scriptId + ": " + (errText ? errText : "unknown error");
            impl_->lastError = error;
            impl_->CloseLua();
            return false;
        }
        bool budgetHit = false;
        ActiveCallContext loadCtx{};
        loadCtx.budgetExceeded = &budgetHit;
        lua_pushlightuserdata(L, &loadCtx);
        lua_setfield(L, LUA_REGISTRYINDEX, kActiveCallKey);
        lua_sethook(L, &InstructionBudgetHook, LUA_MASKCOUNT, impl_->instructionBudget);
        const int rc = lua_pcall(L, 0, 1, 0);
        lua_sethook(L, nullptr, 0, 0);
        lua_pushnil(L);
        lua_setfield(L, LUA_REGISTRYINDEX, kActiveCallKey);

        if (rc != LUA_OK) {
            const char* errText = lua_tostring(L, -1);
            if (budgetHit) ++impl_->budgetAborts;
            error = "load execution failed for " + entry.scriptId + ": " + (errText ? errText : "unknown error");
            impl_->lastError = error;
            impl_->CloseLua();
            return false;
        }
        if (!lua_istable(L, -1)) {
            error = "unit script " + entry.scriptId + " must return a handler table";
            impl_->lastError = error;
            impl_->CloseLua();
            return false;
        }
        lua_getfield(L, LUA_REGISTRYINDEX, kScriptTableKey);
        lua_pushvalue(L, -2);
        lua_setfield(L, -2, entry.scriptId.c_str());
        lua_pop(L, 2);
        impl_->loadedScripts[entry.scriptId] = 1;
    }
    return true;
}

bool UnitScriptVm::HasUnit(std::uint32_t unitId) const noexcept {
    return impl_->bundle.FindForUnit(unitId, impl_->sideMask) != nullptr;
}

const ScriptEntry* UnitScriptVm::FindEntry(std::uint32_t unitId) const noexcept {
    return impl_->bundle.FindForUnit(unitId, impl_->sideMask);
}

void UnitScriptVm::ResetActor(std::uint64_t actorKey) {
    impl_->activeActors.erase(actorKey);
    if (!impl_->L) return;
    lua_getfield(impl_->L, LUA_REGISTRYINDEX, kStateTableKey);
    const std::string actorId = std::to_string(actorKey);
    lua_pushnil(impl_->L);
    lua_setfield(impl_->L, -2, actorId.c_str());
    lua_pop(impl_->L, 1);
}

void UnitScriptVm::ClearAllActors() {
    impl_->activeActors.clear();
    if (!impl_->L) return;
    lua_newtable(impl_->L);
    lua_setfield(impl_->L, LUA_REGISTRYINDEX, kStateTableKey);
}

void UnitScriptVm::OnSpawn(std::uint64_t actorKey, std::uint32_t unitId, ScriptHostBridge& bridge) {
    impl_->InvokeCallback(actorKey, unitId, "on_spawn", bridge,
        [](lua_State*) { return 0; },
        [](lua_State*) {});
}

void UnitScriptVm::OnTick(std::uint64_t actorKey, std::uint32_t unitId, std::uint32_t dtMs, ScriptHostBridge& bridge) {
    impl_->InvokeCallback(actorKey, unitId, "on_tick", bridge,
        [dtMs](lua_State* L) {
            lua_pushinteger(L, static_cast<lua_Integer>(dtMs));
            return 1;
        },
        [](lua_State*) {});
}

void UnitScriptVm::OnWeaponFire(std::uint64_t actorKey, std::uint32_t unitId,
                                const ScriptWeaponFireEvent& ev, ScriptHostBridge& bridge) {
    impl_->InvokeCallback(actorKey, unitId, "on_weapon_fire", bridge,
        [&ev](lua_State* L) {
            lua_createtable(L, 0, 4);
            lua_pushinteger(L, static_cast<lua_Integer>(ev.slot));
            lua_setfield(L, -2, "slot");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.weaponId));
            lua_setfield(L, -2, "weapon_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.ammoBefore));
            lua_setfield(L, -2, "ammo_before");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.ammoAfter));
            lua_setfield(L, -2, "ammo_after");
            return 1;
        },
        [](lua_State*) {});
}

void UnitScriptVm::OnHitDealt(std::uint64_t actorKey, std::uint32_t unitId,
                              const ScriptHitDealtEvent& ev, ScriptHostBridge& bridge) {
    impl_->InvokeCallback(actorKey, unitId, "on_hit_dealt", bridge,
        [&ev](lua_State* L) {
            lua_createtable(L, 0, 7);
            lua_pushinteger(L, static_cast<lua_Integer>(ev.targetPilotId));
            lua_setfield(L, -2, "target_pilot_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.targetUnitId));
            lua_setfield(L, -2, "target_unit_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.weaponId));
            lua_setfield(L, -2, "weapon_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.damage));
            lua_setfield(L, -2, "damage");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.hpBefore));
            lua_setfield(L, -2, "hp_before");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.hpAfter));
            lua_setfield(L, -2, "hp_after");
            lua_pushboolean(L, ev.lethal ? 1 : 0);
            lua_setfield(L, -2, "lethal");
            return 1;
        },
        [](lua_State*) {});
}

ScriptDamageDecision UnitScriptVm::OnDamageIncoming(std::uint64_t actorKey, std::uint32_t unitId,
                                                    const ScriptDamageIncomingEvent& ev, ScriptHostBridge& bridge) {
    ScriptDamageDecision decision{};
    decision.finalDamage = ev.damage;
    impl_->InvokeCallback(actorKey, unitId, "on_damage_incoming", bridge,
        [&ev](lua_State* L) {
            lua_createtable(L, 0, 8);
            lua_pushinteger(L, static_cast<lua_Integer>(ev.attackerPilotId));
            lua_setfield(L, -2, "attacker_pilot_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.weaponId));
            lua_setfield(L, -2, "weapon_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.damage));
            lua_setfield(L, -2, "damage");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.rangeType));
            lua_setfield(L, -2, "range_type");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.hitType));
            lua_setfield(L, -2, "hit_type");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.hp));
            lua_setfield(L, -2, "hp");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.maxHp));
            lua_setfield(L, -2, "max_hp");
            lua_pushboolean(L, ev.instantKill ? 1 : 0);
            lua_setfield(L, -2, "instant_kill");
            return 1;
        },
        [&decision](lua_State* L) {
            if (lua_isnumber(L, -1)) {
                const lua_Number val = lua_tonumber(L, -1);
                if (std::isfinite(val)) {
                    const double clamped = std::clamp(val, 0.0, 1000000.0);
                    decision.modified = true;
                    decision.finalDamage = static_cast<std::uint32_t>(std::llround(clamped));
                }
            } else if (lua_istable(L, -1)) {
                lua_getfield(L, -1, "cancel");
                if (lua_toboolean(L, -1)) {
                    decision.modified = true;
                    decision.cancel = true;
                    decision.finalDamage = 0;
                }
                lua_pop(L, 1);
                if (!decision.cancel) {
                    lua_getfield(L, -1, "damage");
                    if (lua_isnumber(L, -1)) {
                        const lua_Number val = lua_tonumber(L, -1);
                        if (std::isfinite(val)) {
                            const double clamped = std::clamp(val, 0.0, 1000000.0);
                            decision.modified = true;
                            decision.finalDamage = static_cast<std::uint32_t>(std::llround(clamped));
                        }
                    }
                    lua_pop(L, 1);
                }
            }
        });
    return decision;
}

bool UnitScriptVm::OnCanTransform(std::uint64_t actorKey, std::uint32_t unitId,
                                  const ScriptTransformCheckEvent& ev, ScriptHostBridge& bridge) {
    bool allowed = true;
    impl_->InvokeCallback(actorKey, unitId, "on_can_transform", bridge,
        [&ev](lua_State* L) {
            lua_createtable(L, 0, 3);
            lua_pushinteger(L, static_cast<lua_Integer>(ev.fromUnitId));
            lua_setfield(L, -2, "from_unit_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.toUnitId));
            lua_setfield(L, -2, "to_unit_id");
            lua_pushboolean(L, ev.isManual ? 1 : 0);
            lua_setfield(L, -2, "is_manual");
            return 1;
        },
        [&allowed](lua_State* L) {
            if (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) {
                allowed = false;
            }
        });
    return allowed;
}

void UnitScriptVm::OnFormChange(std::uint64_t actorKey, std::uint32_t unitId,
                                const ScriptFormChangeEvent& ev, ScriptHostBridge& bridge) {
    impl_->InvokeCallback(actorKey, unitId, "on_form_change", bridge,
        [&ev](lua_State* L) {
            lua_createtable(L, 0, 2);
            lua_pushinteger(L, static_cast<lua_Integer>(ev.fromUnitId));
            lua_setfield(L, -2, "from_unit_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.toUnitId));
            lua_setfield(L, -2, "to_unit_id");
            return 1;
        },
        [](lua_State*) {});
}

void UnitScriptVm::OnClientSignal(std::uint64_t actorKey, std::uint32_t unitId,
                                  const ScriptClientSignalEvent& ev, ScriptHostBridge& bridge) {
    impl_->InvokeCallback(actorKey, unitId, "on_client_signal", bridge,
        [&ev](lua_State* L) {
            lua_createtable(L, 0, 3);
            lua_pushinteger(L, static_cast<lua_Integer>(ev.signalId));
            lua_setfield(L, -2, "signal_id");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.arg));
            lua_setfield(L, -2, "arg");
            lua_pushinteger(L, static_cast<lua_Integer>(ev.targetPilotId));
            lua_setfield(L, -2, "target_pilot_id");
            return 1;
        },
        [](lua_State*) {});
}

void UnitScriptVm::OnDeath(std::uint64_t actorKey, std::uint32_t unitId, ScriptHostBridge& bridge) {
    impl_->InvokeCallback(actorKey, unitId, "on_death", bridge,
        [](lua_State*) { return 0; },
        [](lua_State*) {});
}

SdgoUnitScriptsStateV1 UnitScriptVm::ReadState() const noexcept {
    SdgoUnitScriptsStateV1 out{};
    out.size = sizeof(out);
    out.version = 1u;
    out.installed = impl_->L != nullptr ? 1u : 0u;
    out.side = impl_->sideMask;
    out.script_count = static_cast<std::uint32_t>(impl_->bundle.entries.size());
    out.loaded_count = static_cast<std::uint32_t>(impl_->loadedScripts.size());
    out.active_actors = static_cast<std::uint32_t>(impl_->activeActors.size());
    out.callback_calls = impl_->callbackCalls;
    out.runtime_errors = impl_->runtimeErrors;
    out.budget_aborts = impl_->budgetAborts;
    out.actions_executed = impl_->actionsExecuted;
    if (!impl_->lastError.empty()) {
        const std::size_t n = (std::min)(impl_->lastError.size(), sizeof(out.last_error) - 1);
        std::memcpy(out.last_error, impl_->lastError.data(), n);
        out.last_error[n] = '\0';
    }
    return out;
}

} // namespace sdgo::unit_scripts
