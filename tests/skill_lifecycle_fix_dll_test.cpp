#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "skill_lifecycle_fix DLL test requires x86");

unsigned g_checks = 0;
void Check(bool ok, const char* msg)
{
    ++g_checks;
    if (!ok)
        throw std::runtime_error(msg);
    std::printf("PASS %s\n", msg);
}

using CheckCondDetour = void(__fastcall*)(
    void*, void*, void*, std::uint8_t, std::uint8_t, std::uint8_t);

struct FakeSkillData {
    std::uint8_t pad[0x9B] = {};
    std::uint8_t conditionType = 1;
    std::int16_t hpThreshold = 50;
};
static_assert(offsetof(FakeSkillData, conditionType) == 0x9B);
static_assert(offsetof(FakeSkillData, hpThreshold) == 0x9C);

struct FakeSkill {
    void** vtable = nullptr;
    std::uint32_t pad0 = 0;
    FakeSkillData* data = nullptr;
    std::uint8_t pad1[0x3C - 0x0C] = {};
    std::uint8_t active = 0;
};
static_assert(offsetof(FakeSkill, data) == 0x08);
static_assert(offsetof(FakeSkill, active) == 0x3C);

struct FakeUnit {
    void** vtable = nullptr;
    std::uint8_t pad0[0x38 - 4] = {};
    std::int32_t hp = 1000;
    std::int32_t maxHp = 1000;
    bool isNpc = false;
};
static_assert(offsetof(FakeUnit, hp) == 0x38);
static_assert(offsetof(FakeUnit, maxHp) == 0x3C);

unsigned g_deactivateCalls = 0;
std::uint8_t g_lastDeactivateApply = 0;
unsigned g_origCheckCalls = 0;
CheckCondDetour g_hook = nullptr;

std::uint8_t __fastcall UnitIsKindOf(void* self, void*, std::uint32_t kind)
{
    const auto* u = static_cast<const FakeUnit*>(self);
    if (kind == 7)
        return 1;
    if (kind == 10)
        return u->isNpc ? 1u : 0u;
    return 0;
}

void __fastcall SkillDeactivate(void* self, void*, void*, std::uint8_t apply)
{
    ++g_deactivateCalls;
    g_lastDeactivateApply = apply;
    static_cast<FakeSkill*>(self)->active = 0;
}

void __fastcall OrigCheckCondition(
    void*, void*, void*, std::uint8_t, std::uint8_t, std::uint8_t)
{
    ++g_origCheckCalls;
}

void __cdecl LogStub(SdgoMod*, int, const char*, ...) {}

void* SymbolStub(SdgoMod*, const char* name)
{
    return !std::strcmp(name, "unit_catalog.stage_skill_update")
        ? reinterpret_cast<void*>(&OrigCheckCondition)
        : nullptr;
}

int HookCodeStub(SdgoMod*, const char* name, void* detour, void** original)
{
    if (std::strcmp(name, "unit_catalog.stage_skill_update") != 0)
        return 0;
    g_hook = reinterpret_cast<CheckCondDetour>(detour);
    *original = reinterpret_cast<void*>(&OrigCheckCondition);
    return 1;
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    try {
        if (argc != 2)
            throw std::runtime_error("pass skill_lifecycle_fix.dll");
        HMODULE dll = LoadLibraryW(argv[1]);
        Check(dll != nullptr, "skill_lifecycle_fix.dll loads");
        auto entry = reinterpret_cast<SdgoModLoadFn>(GetProcAddress(dll, "SdgoModLoad"));
        Check(entry != nullptr, "SdgoModLoad export present");

        SdgoApi api{};
        api.size = sizeof(api);
        api.version = SDGO_API_VERSION;
        api.Log = LogStub;
        api.Symbol = SymbolStub;
        api.HookCode = HookCodeStub;
        Check(entry(&api, reinterpret_cast<SdgoMod*>(1)) == 1 && g_hook,
              "skill_lifecycle_fix binds cleanly");

        std::array<void*, 4> unitVtbl = {};
        unitVtbl[1] = reinterpret_cast<void*>(&UnitIsKindOf);
        std::array<void*, 16> skillVtbl = {};
        skillVtbl[0x2C / sizeof(void*)] = reinterpret_cast<void*>(&SkillDeactivate);

        FakeSkillData data{};
        data.conditionType = 1;
        data.hpThreshold = 50;

        FakeSkill skill{};
        skill.vtable = skillVtbl.data();
        skill.data = &data;

        FakeUnit unit{};
        unit.vtable = unitVtbl.data();
        unit.maxHp = 1000;

        // 1. Active HP-gated passive deactivates when healed/respawned to 100% HP
        unit.hp = 1000;
        skill.active = 1;
        g_hook(&skill, nullptr, &unit, 1, 1, 0);
        Check(g_deactivateCalls == 1 && skill.active == 0 && g_origCheckCalls == 0,
              "active HP-gated passive deactivates above threshold");

        // 2. Active HP-gated passive stays active at or below threshold
        unit.hp = 500;
        skill.active = 1;
        g_hook(&skill, nullptr, &unit, 1, 1, 0);
        Check(g_deactivateCalls == 1 && skill.active == 1 && g_origCheckCalls == 1,
              "active HP-gated passive remains active at threshold");

        // 3. Dead (0-HP) unit deactivates active skill
        unit.hp = 0;
        skill.active = 1;
        g_hook(&skill, nullptr, &unit, 1, 1, 0);
        Check(g_deactivateCalls == 2 && skill.active == 0 && g_origCheckCalls == 1,
              "dead unit deactivates active passive regardless of awakeMode");

        // 4. Dead (0-HP) unit refuses to activate inactive HP passive
        unit.hp = 0;
        skill.active = 0;
        g_hook(&skill, nullptr, &unit, 1, 1, 0);
        Check(g_deactivateCalls == 2 && g_origCheckCalls == 1,
              "dead unit cannot activate inactive HP passive");

        // 5. Always-on / non-HP passive (condType=0) passes through untouched
        data.conditionType = 0;
        unit.hp = 1000;
        skill.active = 1;
        g_hook(&skill, nullptr, &unit, 1, 1, 0);
        Check(g_deactivateCalls == 2 && g_origCheckCalls == 2,
              "non-HP passive passes straight through");

        FreeLibrary(dll);
        std::printf("%u checks passed\n", g_checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
