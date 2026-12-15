#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "sdgo/sdgo_api.h"

namespace {

static_assert(sizeof(void*) == 4, "skill_lifecycle_fix requires x86 Win32 ABI");

using CheckConditionFn = void(__thiscall*)(
    void*, void*, std::uint8_t, std::uint8_t, std::uint8_t);
using PostTickFn = void(__cdecl*)(
    void* skill, void* unit, std::uint32_t applyEffects,
    std::uint32_t showVfx, std::uint32_t forceCheck);
using IsKindOfFn = std::uint8_t(__thiscall*)(void*, std::uint32_t);
using DeactivateFn = void(__thiscall*)(void*, void*, std::uint8_t);

constexpr std::size_t kSkillDataOffset = 0x08;
constexpr std::size_t kSkillActiveOffset = 0x3C;
constexpr std::size_t kSkillDataConditionTypeOffset = 0x9B;
constexpr std::size_t kSkillDataHpThresholdOffset = 0x9C;
constexpr std::size_t kUnitHpOffset = 0x38;
constexpr std::size_t kUnitMaxHpOffset = 0x3C;
constexpr std::size_t kUnitNpcRecordOffset = 0x320C;
constexpr std::size_t kUnitNpcRecordMaxHpOffset = 0xE5;
constexpr std::size_t kUnitDefOffset = 0x9C4;
constexpr std::size_t kUnitDefMaxHpOffset = 0x141;
constexpr std::uint32_t kKindUnit = 7u;
constexpr std::uint32_t kKindNpc = 10u;

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
CheckConditionFn g_originalCheckCondition = nullptr;
volatile LONG g_zeroHpDeactivations = 0;
volatile LONG g_hpThresholdDeactivations = 0;
constexpr LONG kMaxPostTickListeners = 8;
PostTickFn g_postTickListeners[kMaxPostTickListeners] = {};
volatile LONG g_postTickListenerCount = 0;
SRWLOCK g_postTickListenerLock = SRWLOCK_INIT;

template <class T>
T Read(const void* pointer, std::size_t offset = 0)
{
    T value{};
    std::memcpy(&value, static_cast<const std::uint8_t*>(pointer) + offset, sizeof(value));
    return value;
}

bool UnitIsKindOf(void* unit, std::uint32_t kind)
{
    void** vtable = Read<void**>(unit, 0);
    if (!vtable || !vtable[1])
        return false;
    auto fn = reinterpret_cast<IsKindOfFn>(vtable[1]);
    return fn(unit, kind) != 0;
}

void DeactivateSkill(void* skill, void* unit, std::uint8_t applyEffects)
{
    void** vtable = Read<void**>(skill, 0);
    if (!vtable || !vtable[0x2C / sizeof(void*)])
        return;
    auto fn = reinterpret_cast<DeactivateFn>(vtable[0x2C / sizeof(void*)]);
    fn(skill, unit, applyEffects);
}

std::int32_t ResolveMaxHp(void* unit)
{
    std::int32_t maxHp = Read<std::int32_t>(unit, kUnitMaxHpOffset);
    if (UnitIsKindOf(unit, kKindNpc)) {
        const auto* npcRecord = Read<const void*>(unit, kUnitNpcRecordOffset);
        if (npcRecord)
            maxHp = Read<std::int32_t>(npcRecord, kUnitNpcRecordMaxHpOffset);
        if (maxHp < 1) {
            const auto* unitDef = Read<const void*>(unit, kUnitDefOffset);
            if (unitDef)
                maxHp = Read<std::int32_t>(unitDef, kUnitDefMaxHpOffset);
        }
    }
    return maxHp;
}

enum class GuardDecision {
    Forward,
    HandledZeroHp,
    HandledHpThreshold
};

GuardDecision EvaluateSkillLifecycle(
    void* skill, void* unit, std::uint8_t applyEffects)
{
    if (!skill || !unit)
        return GuardDecision::Forward;
    __try {
        if (!UnitIsKindOf(unit, kKindUnit))
            return GuardDecision::Forward;

        const std::int32_t hp = Read<std::int32_t>(unit, kUnitHpOffset);
        const std::uint8_t active = Read<std::uint8_t>(skill, kSkillActiveOffset);

        // Fix (b): Clean up active skills on dead/zero-HP actors regardless of
        // awakeMode, and prevent 0-HP actors from activating HP-gated passives.
        if (hp <= 0) {
            if (active != 0) {
                DeactivateSkill(skill, unit, applyEffects);
                InterlockedIncrement(&g_zeroHpDeactivations);
            }
            return GuardDecision::HandledZeroHp;
        }

        // Fix (a): Native CheckCondition fast-exits when skill->active == 1,
        // leaving HP-threshold deactivation branches dead code after respawn or
        // healing back above the skill's HP% threshold.
        if (active == 1u) {
            const auto* data = Read<const void*>(skill, kSkillDataOffset);
            if (!data)
                return GuardDecision::Forward;
            const std::uint8_t condType =
                Read<std::uint8_t>(data, kSkillDataConditionTypeOffset);
            if (condType == 1u || condType == 2u) {
                const std::int32_t maxHp = ResolveMaxHp(unit);
                if (maxHp > 0) {
                    const std::int32_t threshold =
                        static_cast<std::int32_t>(
                            Read<std::int16_t>(data, kSkillDataHpThresholdOffset));
                    const std::int64_t percent =
                        (static_cast<std::int64_t>(hp) * 100LL) /
                        static_cast<std::int64_t>(maxHp);
                    if (percent > static_cast<std::int64_t>(threshold)) {
                        DeactivateSkill(skill, unit, 1u);
                        InterlockedIncrement(&g_hpThresholdDeactivations);
                        return GuardDecision::HandledHpThreshold;
                    }
                }
            }
        }
        return GuardDecision::Forward;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GuardDecision::Forward;
    }
}

void __fastcall HookCheckCondition(
    void* skill, void*, void* unit, std::uint8_t applyEffects,
    std::uint8_t showVfx, std::uint8_t forceCheck)
{
    const DWORD error = GetLastError();
    const auto decision = EvaluateSkillLifecycle(skill, unit, applyEffects);
    SetLastError(error);
    if (decision == GuardDecision::Forward)
        g_originalCheckCondition(skill, unit, applyEffects, showVfx, forceCheck);
    LONG listenerCount = InterlockedCompareExchange(&g_postTickListenerCount, 0, 0);
    if (listenerCount > kMaxPostTickListeners) listenerCount = kMaxPostTickListeners;
    for (LONG i = 0; i < listenerCount; ++i) {
        if (auto listener = g_postTickListeners[i]) {
            listener(skill, unit, applyEffects, showVfx, forceCheck);
        }
    }
}

} // namespace

extern "C" __declspec(dllexport) int __cdecl SdgoSkillLifecycleRegisterPostTickV1(
    PostTickFn listener)
{
    if (!listener || !g_originalCheckCondition)
        return 0;
    AcquireSRWLockExclusive(&g_postTickListenerLock);
    const LONG slot = g_postTickListenerCount;
    if (slot < 0 || slot >= kMaxPostTickListeners) {
        ReleaseSRWLockExclusive(&g_postTickListenerLock);
        return 0;
    }
    g_postTickListeners[slot] = listener;
    MemoryBarrier();
    InterlockedExchange(&g_postTickListenerCount, slot + 1);
    ReleaseSRWLockExclusive(&g_postTickListenerLock);
    return 1;
}

SDGO_MOD_ENTRY
{
    if (!api || !mod || api->version != SDGO_API_VERSION ||
        api->size < offsetof(SdgoApi, HookCode) + sizeof(api->HookCode) ||
        !api->Symbol || !api->HookCode || g_originalCheckCondition)
        return 0;

    g_api = api;
    g_mod = mod;
    if (!api->HookCode(
            mod, "unit_catalog.stage_skill_update",
            reinterpret_cast<void*>(&HookCheckCondition),
            reinterpret_cast<void**>(&g_originalCheckCondition)))
        return 0;

    if (api->Log) {
        api->Log(
            mod, SDGO_LOG_INFO,
            "HP-gated passive respawn/heal deactivation and zero-HP skill cleanup active");
    }
    return 1;
}
