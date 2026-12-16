#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "combat_mechanics_runtime.h"
#include "sdgo/unit_catalog_format.h"

namespace sdgo::combat_mechanics_client {

namespace {

using namespace sdgo::combat_mechanics;

using IdleUpdateFn = void(__thiscall*)(void* fsm, std::uint8_t* input);
using StartAttackFn = void(__thiscall*)(void* fsm);
using CreateFangFn = void(__thiscall*)(void* fsm, const char* nodeName);
using FangInitFn = int(__thiscall*)(void* fang, void* initData);
using FangDestroyFn = void*(__thiscall*)(void* fang);
using HasSkillFeatureFn = std::uint8_t(__thiscall*)(void* unit, std::uint8_t feature);
using NetSessionGetFn = void*(__cdecl*)();
using NetSendPacketFn = int(__thiscall*)(void* session, void* socketObj, const void* data, int size, int flags);
using UnitListEnsureFn = void*(__cdecl*)();
using UnitByPilotIdFn = void*(__thiscall*)(void* unitListMgr, std::uint32_t pilotId);
using PilotIdLookupFn = std::uint32_t(__thiscall*)(void* playerManager, std::uint32_t slotOrId);
using NtfStealFunnelFn = std::uint32_t(__thiscall*)(void* self, void* packet);
using UnitOnHitFn = int(__thiscall*)(void* unit, void* hitMsg);
using FormSendFn = void(__thiscall*)(void* move, void* action);
using AppFn = void*(__cdecl*)();
using AllocFn = void*(__cdecl*)(std::size_t bytes);
using EffectCtorFn = void*(__thiscall*)(void* effect);
using EffectLoadFn = std::uint8_t(__thiscall*)(void* effect, const void* wstringPath);
using EffectFlagFn = void(__thiscall*)(void* effect, std::uint8_t flag);
using ModelAttachToBoneFn = std::uint8_t(__thiscall*)(void* model, void* child, const void* wstringBone);
using SceneDetachParentFn = void(__thiscall*)(void* child);
using EffectScalarDtorFn = void(__thiscall*)(void* effect, std::uint8_t flags);
using SoundPlayDigitalFn = std::uint32_t(__thiscall*)(
    void* soundSys, const void* wstringPath, std::uint32_t handle, float vol, float pan, std::uint8_t isVoice);
using SoundStopDigitalFn = int(__thiscall*)(void* soundSys, std::uint32_t resId, std::uint32_t playId);
using QueryHitDamageFn = int(__thiscall*)(
    void* fsm, const void* weaponDef, void* targetUnit,
    std::uint32_t a3, std::uint32_t a4, std::uint32_t a5, std::uint32_t a6);
using IsShieldHitFn = std::uint8_t(__thiscall*)(void* fsmOrCaller, void* targetUnit, std::uint8_t hitType);
using ApplyBeamTargetHitFn = void(__thiscall*)(
    void* fsm, void* targetUnit, void* a2, void* a3,
    std::uint32_t a4, std::uint32_t a5, std::uint32_t a6,
    std::uint32_t a7, void* a8);

struct Msvc9Wstring {
    union {
        wchar_t buf[8];
        const wchar_t* ptr;
    } bx{};
    std::uint32_t size = 0;
    std::uint32_t res = 7;
};
static_assert(sizeof(Msvc9Wstring) == 24, "Unexpected MSVC9 wstring size");
using ModelFindNodeFn = void*(__thiscall*)(void* model, const Msvc9Wstring* name);

constexpr std::uintptr_t kFsmIdleStateOffset = 0x20;
constexpr std::uintptr_t kFsmStateOffset = 0x04;
constexpr std::uintptr_t kFsmSlotIndexOffset = 0x240;
constexpr std::uintptr_t kFsmWeaponPtrOffset = 0x248;
constexpr std::uintptr_t kFsmLiveSlotOffset = 0x954;
constexpr std::uintptr_t kFsmUnitOffset = 0xB2C;

constexpr std::uintptr_t kLiveSlotAmmoOffset = 0x00;
constexpr std::uintptr_t kLiveSlotWeaponPtrOffset = 0x0C;

constexpr std::uintptr_t kInputPressEdgeOffset = 0x0D;
constexpr std::uintptr_t kInputHeldOffset = 0x0E;
constexpr std::uintptr_t kInputRepeatOffset = 0x1B;

constexpr std::uintptr_t kUnitSceneObjOffset = 0x08;
constexpr std::uintptr_t kUnitDeadByteOffset = 0x1C;
constexpr std::uintptr_t kUnitModelOffset = 0x34;
constexpr std::uintptr_t kUnitHpOffset = 0x38;
constexpr std::uintptr_t kUnitMaxHpOffset = 0x3C;
constexpr std::uintptr_t kUnitRecordOffset = 0x9C4;
constexpr std::uintptr_t kUnitMoveOffset = 0x9C8;
constexpr std::uintptr_t kUnitAttackOffset = 0x9CC;
constexpr std::uintptr_t kUnitHurtStateOffset = 0x9D8;
constexpr std::uintptr_t kUnitSkill1Offset = 0xABC;
constexpr std::uintptr_t kUnitSkill2Offset = 0xAC0;
constexpr std::uintptr_t kUnitTeamOffset = 0xE34;
constexpr std::uintptr_t kUnitAltBankFlagOffset = 0xE34;
constexpr std::uintptr_t kUnitPilotSlotOffset = 0x2B68;
constexpr std::uintptr_t kUnitFangVecBeginOffset = 0x2D70;
constexpr std::uintptr_t kUnitFangVecEndOffset = 0x2D74;
constexpr std::uintptr_t kUnitLocalFlagOffset = 0x31E9;

constexpr std::uintptr_t kAttackStdBankOffset = 0x24C;
constexpr std::uintptr_t kAttackAltBankOffset = 0x56C;
constexpr std::uintptr_t kAttackSlotStride = 0xC8;

constexpr std::uintptr_t kUnitRecordTransformOffset = 0x13C;
constexpr std::uintptr_t kMoveOwnerOffset = 0x21C;

constexpr std::uintptr_t kSkillDefPtrOffset = 0x08;
constexpr std::uintptr_t kSkillActiveByteOffset = 0x3C;

constexpr std::uintptr_t kWeaponRangeTypeOffset = 0x6A;
constexpr std::uintptr_t kWeaponHitTypeOffset = 0x6B;
constexpr std::uintptr_t kWeaponDamageSizeOffset = 0x6C;
constexpr std::uintptr_t kWeaponBulletRemainOffset = 0x7C;

constexpr std::uintptr_t kHitMsgRangeTypeOffset = 0x19;
constexpr std::uintptr_t kHitMsgHitTypeOffset = 0x1A;
constexpr std::uintptr_t kHitMsgBeamPierceOffset = 0x20;

constexpr std::uintptr_t kEffectPosOffset = 0x88;
constexpr std::uintptr_t kEffectScaleOffset = 0x94;
constexpr std::uintptr_t kEffectDirtyByteOffset = 0xA0;
constexpr std::size_t kEffectObjectBytes = 0xB54;

constexpr std::uintptr_t kAppSoundSystemOffset = 0x78;
constexpr std::uintptr_t kSoundChannelBaseOffset = 0x28;
constexpr std::uintptr_t kSoundChannelStride = 0x28;
constexpr std::uintptr_t kSoundChannelResIdOffset = 0x08;
constexpr std::size_t kSoundChannelCount = 4;

constexpr std::uintptr_t kModelNodeHiddenByteOffset = 0x108;
constexpr ULONGLONG kAutoReturnCooldownMs = 350;

constexpr std::uintptr_t kSceneObjPosXOffset = 0x88;

constexpr std::uintptr_t kFangDeadByteOffset = 0x1C;
constexpr std::uintptr_t kFangWeaponOffset = 0x9C4;
constexpr std::uintptr_t kFangOwnerOffset = 0x9D8;
constexpr std::uintptr_t kFangTargetOffset = 0x9DC;
constexpr std::uintptr_t kFangIndexOffset = 0xD8C;
constexpr std::uintptr_t kFangSlotIndexOffset = 0xDE9;
constexpr std::uintptr_t kFangBankIndexOffset = 0xDEA;

constexpr std::int32_t kHurtRespawn = 6;
constexpr std::uint8_t kFeatureHijackFunnel = 39;
constexpr float kFeature39RadiusSq = 1200.0f * 1200.0f;

const SdgoApi* g_api = nullptr;
SdgoMod* g_mod = nullptr;
GridData g_gridData = nullptr;
GridFind g_gridFind = nullptr;
CombatMechanicsBundle g_bundle;
bool g_enabled = false;
bool g_hooksInstalled = false;
ClientScriptHooks g_scriptHooks{};

IdleUpdateFn g_idleUpdateOrig = nullptr;
void* g_attackStartOrig = nullptr;
CreateFangFn g_createFangOrig = nullptr;
FangInitFn g_fangInitOrig = nullptr;
FangDestroyFn g_fangDestroyOrig = nullptr;
HasSkillFeatureFn g_hasSkillFeature = nullptr;
NetSessionGetFn g_netSessionGet = nullptr;
NetSendPacketFn g_netSendPacket = nullptr;
UnitListEnsureFn g_unitListEnsure = nullptr;
UnitByPilotIdFn g_unitByPilotId = nullptr;
PilotIdLookupFn g_pilotIdLookup = nullptr;
NtfStealFunnelFn g_ntfStealFunnelOrig = nullptr;
UnitOnHitFn g_unitOnHitOrig = nullptr;
ModelFindNodeFn g_modelFindNode = nullptr;
FormSendFn g_formSendOrig = nullptr;
FormSendFn g_formSendSymbol = nullptr;
AppFn g_getApp = nullptr;
AllocFn g_opNew = nullptr;
EffectCtorFn g_effectCtor = nullptr;
EffectLoadFn g_effectLoad = nullptr;
EffectFlagFn g_effectSetLoop = nullptr;
EffectFlagFn g_effectSetPlay = nullptr;
ModelAttachToBoneFn g_modelAttachToBone = nullptr;
SceneDetachParentFn g_sceneDetachParent = nullptr;
const void* g_effectVtable = nullptr;
SoundPlayDigitalFn g_soundPlayDigital = nullptr;
SoundStopDigitalFn g_soundStopDigital = nullptr;
QueryHitDamageFn g_queryHitDamageOrig = nullptr;
IsShieldHitFn g_isShieldHitOrig = nullptr;
ApplyBeamTargetHitFn g_applyBeamHitOrig = nullptr;

void* g_ammoDecOrig[3]{};
void* g_ammoDecCont[3]{};
void* g_createFangIndexOrig = nullptr;
void* g_createFangIndexCont = nullptr;

SRWLOCK g_stateLock = SRWLOCK_INIT;
std::unordered_map<const void*, HoldChargeState> g_fsmStates;
std::unordered_map<const void*, std::uint32_t> g_pendingFangIndex;
std::set<std::uint8_t*> g_activeFangs;
std::set<std::uint8_t*> g_hijackRequested;
std::set<std::uint8_t*> g_observedUnits;
std::unordered_map<const void*, HpFormLockState> g_hpLockStates;
std::unordered_map<const void*, ULONGLONG> g_lastAutoReturnMs;
std::unordered_map<const void*, MantleClientState> g_mantleStates;
std::unordered_map<const SkillWeaponScaleRule*, std::unique_ptr<std::uint8_t[]>> g_scaledWeapons;
struct ChargeVisualRuntime {
    std::uint32_t slotIndex = 0;
    void* modelPtr = nullptr;
    void* effectObj = nullptr;
    std::uint32_t chargePlayId = 0;
    std::uint32_t readyPlayId = 0;
};

struct ActiveHitPierceContext {
    bool active = false;
    std::uint8_t beamPiercePercent = 0;
    bool pierceShield = false;
};

thread_local ActiveHitPierceContext tl_hitPierce{};

std::unordered_map<const SkillWeaponScaleRule*, const void*> g_scaleBaseWeapons;
std::unordered_map<const void*, ChargeVisualRuntime> g_chargeVisuals;
std::unordered_map<const void*, std::uint64_t> g_forgetGeneration;
std::uint64_t g_nextForgetGeneration = 1;

struct ScopedHitPierceContext {
    ActiveHitPierceContext prev;
    explicit ScopedHitPierceContext(const ActiveHitPierceContext& next) noexcept
        : prev(tl_hitPierce) {
        tl_hitPierce = next;
    }
    ~ScopedHitPierceContext() noexcept {
        tl_hitPierce = prev;
    }
};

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

bool TryReadActiveAttackSlot(const void* unit, std::uint32_t& outSlot) {
    outSlot = 0;
    if (!unit) return false;
    __try {
        const auto* attack = ReadAt<const void*>(unit, kUnitAttackOffset);
        if (!attack) return false;
        outSlot = ReadAt<std::uint32_t>(attack, kFsmSlotIndexOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void TryMergeHitMsgBeamPierce(void* hitMsg, std::uint8_t activeBeamPierce) {
    if (!hitMsg || activeBeamPierce == 0) return;
    __try {
        const std::uint8_t existing = ReadAt<std::uint8_t>(hitMsg, kHitMsgBeamPierceOffset);
        const std::uint8_t merged = ComputeEffectiveBeamPierce(existing, activeBeamPierce);
        if (merged != existing) {
            WriteAt<std::uint8_t>(hitMsg, kHitMsgBeamPierceOffset, merged);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void InitMsvc9Wstring(const char* ascii, wchar_t (&buf)[64], Msvc9Wstring& out) {
    out = {};
    if (!ascii || ascii[0] == '\0') return;
    const int converted = MultiByteToWideChar(CP_ACP, 0, ascii, -1, buf, 64);
    if (converted <= 1) return;
    const std::uint32_t len = static_cast<std::uint32_t>(converted - 1);
    if (len < 8) {
        std::memcpy(out.bx.buf, buf, (len + 1) * sizeof(wchar_t));
        out.res = 7;
    } else {
        out.bx.ptr = buf;
        out.res = len;
    }
    out.size = len;
}

void* CurrentSoundSystem() {
    if (!g_getApp) return nullptr;
    __try {
        auto* app = static_cast<const std::uint8_t*>(g_getApp());
        return app ? ReadAt<void*>(app, kAppSoundSystemOffset) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void StopSoundPlayId(std::uint32_t& playId) {
    if (playId == 0 || !g_soundStopDigital) {
        playId = 0;
        return;
    }
    void* soundSys = CurrentSoundSystem();
    if (soundSys) {
        __try {
            const auto* base = static_cast<const std::uint8_t*>(soundSys);
            for (std::size_t i = 0; i < kSoundChannelCount; ++i) {
                const auto* slot = base + kSoundChannelBaseOffset + i * kSoundChannelStride;
                if (ReadAt<std::uint32_t>(slot, 0) == playId) {
                    const std::uint32_t resId = ReadAt<std::uint32_t>(slot, kSoundChannelResIdOffset);
                    if (resId != 0) {
                        g_soundStopDigital(soundSys, resId, playId);
                    }
                    break;
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    playId = 0;
}

std::uint32_t PlaySoundPath(const char* path) {
    if (!path || path[0] == '\0' || !g_soundPlayDigital) return 0;
    void* soundSys = CurrentSoundSystem();
    if (!soundSys) return 0;
    wchar_t wbuf[64]{};
    Msvc9Wstring wstr{};
    InitMsvc9Wstring(path, wbuf, wstr);
    if (wstr.size == 0) return 0;
    __try {
        return g_soundPlayDigital(soundSys, &wstr, 0, 1.0f, 0.5f, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void DestroyMountedEffect(void*& effectObj) {
    if (!effectObj) return;
    void* fx = effectObj;
    effectObj = nullptr;
    __try {
        if (g_sceneDetachParent) {
            g_sceneDetachParent(fx);
        }
        const void* vtbl = ReadAt<const void*>(fx, 0);
        if (vtbl == g_effectVtable) {
            const auto* slots = static_cast<const void* const*>(vtbl);
            auto dtor = reinterpret_cast<EffectScalarDtorFn>(slots[0]);
            if (dtor) dtor(fx, 1);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void* SpawnMountedEffect(void* modelPtr, const char* effectPath, const char* mountNode, float scale) {
    if (!modelPtr || !effectPath || effectPath[0] == '\0' || !mountNode || mountNode[0] == '\0') {
        return nullptr;
    }
    if (!g_opNew || !g_effectCtor || !g_effectLoad || !g_effectSetLoop ||
        !g_effectSetPlay || !g_modelAttachToBone || !g_effectVtable) {
        return nullptr;
    }
    wchar_t wfxBuf[64]{};
    wchar_t wnodeBuf[64]{};
    Msvc9Wstring wfx{};
    Msvc9Wstring wnode{};
    InitMsvc9Wstring(effectPath, wfxBuf, wfx);
    InitMsvc9Wstring(mountNode, wnodeBuf, wnode);
    if (wfx.size == 0 || wnode.size == 0) return nullptr;

    void* fx = nullptr;
    __try {
        void* raw = g_opNew(kEffectObjectBytes);
        if (!raw) return nullptr;
        fx = g_effectCtor(raw);
        if (!fx) return nullptr;
        if (g_effectLoad(fx, &wfx) == 0) {
            DestroyMountedEffect(fx);
            return nullptr;
        }
        WriteAt<float>(fx, kEffectPosOffset, 0.0f);
        WriteAt<float>(fx, kEffectPosOffset + 4, 0.0f);
        WriteAt<float>(fx, kEffectPosOffset + 8, 0.0f);
        WriteAt<float>(fx, kEffectScaleOffset, scale);
        WriteAt<float>(fx, kEffectScaleOffset + 4, scale);
        WriteAt<float>(fx, kEffectScaleOffset + 8, scale);
        WriteAt<std::uint8_t>(fx, kEffectDirtyByteOffset, 1);
        g_effectSetLoop(fx, 1);
        g_effectSetPlay(fx, 1);
        if (g_modelAttachToBone(modelPtr, fx, &wnode) == 0) {
            DestroyMountedEffect(fx);
            return nullptr;
        }
        return fx;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        DestroyMountedEffect(fx);
        return nullptr;
    }
}

void CleanupChargeVisualState(ChargeVisualRuntime& vis) {
    DestroyMountedEffect(vis.effectObj);
    StopSoundPlayId(vis.chargePlayId);
    StopSoundPlayId(vis.readyPlayId);
    vis.modelPtr = nullptr;
}

void CleanupUnitChargeVisuals(const void* unit) {
    if (!unit) return;
    ChargeVisualRuntime detached{};
    bool had = false;
    AcquireSRWLockExclusive(&g_stateLock);
    auto it = g_chargeVisuals.find(unit);
    if (it != g_chargeVisuals.end()) {
        detached = it->second;
        g_chargeVisuals.erase(it);
        had = true;
    }
    ReleaseSRWLockExclusive(&g_stateLock);
    if (had) {
        CleanupChargeVisualState(detached);
    }
}

void ApplyChargeVisualDecision(const void* unit, std::uint32_t slotIndex,
                               const combat_mechanics::HoldChargeRule* rule,
                               const HoldTickDecision& decision) {
    if (!unit || !rule) return;
    if (!decision.visualStageChanged && !decision.playChargeSound &&
        !decision.playReadySound && !decision.stopChargeSounds) {
        return;
    }

    ChargeVisualRuntime prev{};
    void* oldEffectToDestroy = nullptr;
    bool hadPrev = false;
    std::uint64_t entryGen = 0;

    AcquireSRWLockExclusive(&g_stateLock);
    {
        auto genIt = g_forgetGeneration.find(unit);
        entryGen = (genIt != g_forgetGeneration.end()) ? genIt->second : 0;
    }
    auto it = g_chargeVisuals.find(unit);
    if (it != g_chargeVisuals.end()) {
        prev = it->second;
        hadPrev = true;
        if (decision.visualStage == ChargeVisualStage::None) {
            oldEffectToDestroy = it->second.effectObj;
            it->second.effectObj = nullptr;
            g_chargeVisuals.erase(it);
        } else if (decision.visualStageChanged) {
            oldEffectToDestroy = it->second.effectObj;
            it->second.effectObj = nullptr;
            prev.effectObj = nullptr;
        }
    }
    ReleaseSRWLockExclusive(&g_stateLock);

    if (decision.stopChargeSounds && hadPrev) {
        StopSoundPlayId(prev.chargePlayId);
        StopSoundPlayId(prev.readyPlayId);
        prev.chargePlayId = 0;
        prev.readyPlayId = 0;
    }
    if (decision.visualStage == ChargeVisualStage::None) {
        DestroyMountedEffect(oldEffectToDestroy);
        return;
    }

    if (decision.visualStageChanged) {
        DestroyMountedEffect(oldEffectToDestroy);
        if (decision.visualStage == ChargeVisualStage::Ready) {
            StopSoundPlayId(prev.chargePlayId);
            prev.chargePlayId = 0;
        }
    }

    if (decision.playChargeSound && rule->chargeSoundPath[0] != '\0') {
        StopSoundPlayId(prev.chargePlayId);
        prev.chargePlayId = PlaySoundPath(rule->chargeSoundPath);
    }
    if (decision.playReadySound && rule->readySoundPath[0] != '\0') {
        StopSoundPlayId(prev.readyPlayId);
        prev.readyPlayId = PlaySoundPath(rule->readySoundPath);
    }

    void* newEffect = nullptr;
    if (decision.visualStageChanged) {
        void* modelPtr = nullptr;
        __try {
            modelPtr = ReadAt<void*>(unit, kUnitModelOffset);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            modelPtr = nullptr;
        }
        const char* fxPath = (decision.visualStage == ChargeVisualStage::Ready)
            ? rule->readyEffectPath
            : rule->chargingEffectPath;
        if (modelPtr && fxPath && fxPath[0] != '\0' && rule->mountNodeName[0] != '\0') {
            newEffect = SpawnMountedEffect(modelPtr, fxPath, rule->mountNodeName, rule->chargeEffectScale);
            prev.effectObj = newEffect;
            prev.modelPtr = modelPtr;
            prev.slotIndex = slotIndex;
        }
    }

    void* displacedEffect = nullptr;
    bool forgotten = false;
    AcquireSRWLockExclusive(&g_stateLock);
    {
        auto genIt = g_forgetGeneration.find(unit);
        const std::uint64_t currentGen = (genIt != g_forgetGeneration.end()) ? genIt->second : 0;
        if (currentGen != entryGen) {
            forgotten = true;
        } else {
            auto curIt = g_chargeVisuals.find(unit);
            if (decision.visualStageChanged && curIt != g_chargeVisuals.end() &&
                curIt->second.effectObj && curIt->second.effectObj != prev.effectObj) {
                displacedEffect = curIt->second.effectObj;
            }
            g_chargeVisuals[unit] = prev;
        }
    }
    ReleaseSRWLockExclusive(&g_stateLock);

    if (displacedEffect) {
        DestroyMountedEffect(displacedEffect);
    }
    if (forgotten) {
        DestroyMountedEffect(newEffect);
        StopSoundPlayId(prev.chargePlayId);
        StopSoundPlayId(prev.readyPlayId);
    }
}

bool TryReadPosition(const void* actor, float outPos[3]) {
    if (!actor) return false;
    const auto* sceneObj = ReadAt<const void*>(actor, kUnitSceneObjOffset);
    if (!sceneObj) return false;
    outPos[0] = ReadAt<float>(sceneObj, kSceneObjPosXOffset);
    outPos[1] = ReadAt<float>(sceneObj, kSceneObjPosXOffset + 4);
    outPos[2] = ReadAt<float>(sceneObj, kSceneObjPosXOffset + 8);
    return std::isfinite(outPos[0]) && std::isfinite(outPos[1]) && std::isfinite(outPos[2]);
}

bool IsUnitAlive(const void* unit) {
    if (!unit) return false;
    __try {
        if (ReadAt<std::uint8_t>(unit, kUnitDeadByteOffset) != 0) return false;
        if (ReadAt<std::int32_t>(unit, kUnitHpOffset) <= 0) return false;
        if (ReadAt<std::int32_t>(unit, kUnitHurtStateOffset) == kHurtRespawn) return false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsBeamWeaponClient(std::uint8_t rangeType, std::uint8_t hitType) {
    return hitType == 3 && (rangeType == 2 || rangeType == 3 || rangeType == 4);
}

bool TryReadUnitSnapshot(const void* unit, std::uint32_t& unitId, std::int32_t& hp,
                         std::int32_t& maxHp, bool& alive, bool& local,
                         void*& modelPtr, void*& movePtr, std::uint32_t& nativeTarget) {
    unitId = 0;
    hp = 0;
    maxHp = 0;
    alive = false;
    local = false;
    modelPtr = nullptr;
    movePtr = nullptr;
    nativeTarget = 0;
    if (!unit) return false;
    __try {
        const auto* record = ReadAt<const void*>(unit, kUnitRecordOffset);
        unitId = record ? ReadAt<std::uint32_t>(record, 0) : 0;
        nativeTarget = record ? ReadAt<std::uint32_t>(record, kUnitRecordTransformOffset) : 0;
        hp = ReadAt<std::int32_t>(unit, kUnitHpOffset);
        maxHp = ReadAt<std::int32_t>(unit, kUnitMaxHpOffset);
        alive = ReadAt<std::uint8_t>(unit, kUnitDeadByteOffset) == 0 &&
                hp > 0 &&
                ReadAt<std::int32_t>(unit, kUnitHurtStateOffset) != kHurtRespawn;
        local = ReadAt<std::uint8_t>(unit, kUnitLocalFlagOffset) != 0;
        modelPtr = ReadAt<void*>(unit, kUnitModelOffset);
        movePtr = ReadAt<void*>(unit, kUnitMoveOffset);
        return unitId != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadFormSendOwner(void* move, std::uint8_t*& unit, std::uint32_t& currentId,
                          std::uint32_t& nativeTarget, bool& local) {
    unit = nullptr;
    currentId = 0;
    nativeTarget = 0;
    local = false;
    if (!move) return false;
    __try {
        unit = ReadAt<std::uint8_t*>(move, kMoveOwnerOffset);
        if (!unit) return false;
        local = ReadAt<std::uint8_t>(unit, kUnitLocalFlagOffset) != 0;
        const auto* record = ReadAt<const void*>(unit, kUnitRecordOffset);
        if (!record) return false;
        currentId = ReadAt<std::uint32_t>(record, 0);
        nativeTarget = ReadAt<std::uint32_t>(record, kUnitRecordTransformOffset);
        return currentId != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadHitTypes(const void* hitMsg, std::uint8_t& rangeType, std::uint8_t& hitType) {
    rangeType = 0;
    hitType = 0;
    if (!hitMsg) return false;
    __try {
        rangeType = ReadAt<std::uint8_t>(hitMsg, kHitMsgRangeTypeOffset);
        hitType = ReadAt<std::uint8_t>(hitMsg, kHitMsgHitTypeOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadSkillActive(const void* unit, std::uint32_t skillId, bool& active) {
    active = false;
    if (!unit || skillId == 0) return false;
    __try {
        for (const std::uintptr_t offset : {kUnitSkill1Offset, kUnitSkill2Offset}) {
            const auto* skillState = ReadAt<const std::uint8_t*>(unit, offset);
            if (!skillState) continue;
            const auto* skillDef = ReadAt<const std::uint8_t*>(skillState, kSkillDefPtrOffset);
            if (!skillDef || ReadAt<std::uint32_t>(skillDef, 0) != skillId) continue;
            active = ReadAt<std::uint8_t>(skillState, kSkillActiveByteOffset) == 1;
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TrySyncSlotWeaponScale(std::uint8_t* unit, const SkillWeaponScaleRule& rule,
                            const void* basePtr, const void* scaledPtr,
                            bool skillActive, std::int32_t hp, std::int32_t maxHp) {
    if (!unit || !basePtr || !scaledPtr || rule.slotIndex >= 3) return false;
    __try {
        auto* attack = ReadAt<std::uint8_t*>(unit, kUnitAttackOffset);
        if (!attack) return false;
        const std::uint16_t baseMaxAmmo = ReadAt<std::uint16_t>(basePtr, kWeaponBulletRemainOffset);
        const std::uintptr_t activeBankOff =
            ReadAt<std::uint8_t>(unit, kUnitAltBankFlagOffset) != 0
                ? kAttackAltBankOffset
                : kAttackStdBankOffset;
        const std::uint32_t activeSlotIdx = ReadAt<std::uint32_t>(attack, kFsmSlotIndexOffset);
        for (const std::uintptr_t bankOff : {kAttackStdBankOffset, kAttackAltBankOffset}) {
            auto* slotPtr = attack + bankOff + static_cast<std::size_t>(rule.slotIndex) * kAttackSlotStride;
            const void* curWeapon = ReadAt<const void*>(slotPtr, kLiveSlotWeaponPtrOffset);
            if (curWeapon != basePtr && curWeapon != scaledPtr) continue;
            const std::int16_t curAmmo = ReadAt<std::int16_t>(slotPtr, kLiveSlotAmmoOffset);
            const SkillScaleTransition t = ComputeSkillScaleAmmoTransition(
                rule, skillActive, hp, maxHp, curAmmo, baseMaxAmmo,
                curWeapon, basePtr, scaledPtr);
            if (t.swapWeapon && t.targetWeaponPtr) {
                WriteAt<const void*>(slotPtr, kLiveSlotWeaponPtrOffset, t.targetWeaponPtr);
                if (bankOff == activeBankOff && activeSlotIdx == rule.slotIndex) {
                    WriteAt<const void*>(attack, kFsmWeaponPtrOffset, t.targetWeaponPtr);
                }
            }
            if (t.updateAmmo) {
                WriteAt<std::int16_t>(slotPtr, kLiveSlotAmmoOffset, t.newAmmo);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ApplyNodeVisibilitySeh(void* modelPtr, const char* nodeName, bool hidden) {
    if (!modelPtr || !g_modelFindNode || !nodeName || nodeName[0] == '\0') return;
    wchar_t wbuf[32]{};
    const int converted = MultiByteToWideChar(CP_ACP, 0, nodeName, -1, wbuf, 32);
    if (converted <= 1) return;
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
        void* node = g_modelFindNode(modelPtr, &wstr);
        if (node) {
            WriteAt<std::uint8_t>(node, kModelNodeHiddenByteOffset, hidden ? 1 : 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SyncMantleNodes(void* modelPtr, const std::vector<const AbcMantleRule*>& rules, bool hidden) {
    if (!modelPtr || !g_modelFindNode) return;
    for (const auto* rule : rules) {
        if (rule) ApplyNodeVisibilitySeh(modelPtr, rule->cloakNodeName, hidden);
    }
}

const void* GetOrCreateScaledWeapon(const SkillWeaponScaleRule& rule, const void*& outBasePtr) {
    outBasePtr = nullptr;
    AcquireSRWLockShared(&g_stateLock);
    auto baseIt = g_scaleBaseWeapons.find(&rule);
    auto scaledIt = g_scaledWeapons.find(&rule);
    const void* cachedBase = (baseIt != g_scaleBaseWeapons.end()) ? baseIt->second : nullptr;
    const void* cachedScaled = (scaledIt != g_scaledWeapons.end()) ? scaledIt->second.get() : nullptr;
    ReleaseSRWLockShared(&g_stateLock);
    if (cachedBase && cachedScaled) {
        outBasePtr = cachedBase;
        return cachedScaled;
    }

    const void* lookedUpBase = nullptr;
    if (!g_gridData || !g_gridFind || rule.weaponId == 0) return nullptr;
    void* grid = g_gridData();
    if (!grid) return nullptr;
    const std::uint8_t* record = nullptr;
    if (!g_gridFind(grid, &record, rule.weaponId, static_cast<int>(sdgo::unit_catalog::kWeaponType), 0) ||
        !record || ReadAt<std::uint32_t>(record, 0) != rule.weaponId) {
        return nullptr;
    }
    lookedUpBase = record;

    AcquireSRWLockExclusive(&g_stateLock);
    if (g_scaledWeapons.find(&rule) == g_scaledWeapons.end()) {
        auto copy = std::make_unique<std::uint8_t[]>(sdgo::unit_catalog::kWeaponBytes);
        std::memcpy(copy.get(), lookedUpBase, sdgo::unit_catalog::kWeaponBytes);
        const std::uint32_t baseDamage = ReadAt<std::uint32_t>(copy.get(), kWeaponDamageSizeOffset);
        const std::uint16_t baseAmmo = ReadAt<std::uint16_t>(copy.get(), kWeaponBulletRemainOffset);
        WriteAt<std::uint32_t>(copy.get(), kWeaponDamageSizeOffset, baseDamage + rule.bonusDamage);
        WriteAt<std::uint16_t>(copy.get(), kWeaponBulletRemainOffset,
                               static_cast<std::uint16_t>(baseAmmo + rule.bonusAmmo));
        g_scaleBaseWeapons[&rule] = lookedUpBase;
        g_scaledWeapons[&rule] = std::move(copy);
    }
    outBasePtr = g_scaleBaseWeapons[&rule];
    const void* outScaled = g_scaledWeapons[&rule].get();
    ReleaseSRWLockExclusive(&g_stateLock);
    return outScaled;
}

void SyncObservedUnitMechanics(std::uint8_t* unit) {
    if (!unit) return;
    std::uint32_t unitId = 0;
    std::int32_t hp = 0;
    std::int32_t maxHp = 0;
    bool alive = false;
    bool local = false;
    void* modelPtr = nullptr;
    void* movePtr = nullptr;
    std::uint32_t nativeTarget = 0;
    if (!TryReadUnitSnapshot(unit, unitId, hp, maxHp, alive, local, modelPtr, movePtr, nativeTarget)) {
        return;
    }

    if (local && (!alive || !modelPtr)) {
        CleanupUnitChargeVisuals(unit);
    } else if (local && alive) {
        std::uint32_t activeSlot = 0;
        bool slotChanged = !TryReadActiveAttackSlot(unit, activeSlot);
        if (!slotChanged) {
            AcquireSRWLockShared(&g_stateLock);
            const auto vit = g_chargeVisuals.find(unit);
            if (vit != g_chargeVisuals.end() &&
                (vit->second.modelPtr != modelPtr || vit->second.slotIndex != activeSlot)) {
                slotChanged = true;
            }
            ReleaseSRWLockShared(&g_stateLock);
        }
        if (slotChanged) {
            CleanupUnitChargeVisuals(unit);
        }
    }

    if (const auto* lockRule = g_bundle.FindHpFormLock(unitId)) {
        AcquireSRWLockExclusive(&g_stateLock);
        HpFormLockState& lockState = g_hpLockStates[unit];
        StepHpFormLock(lockState, lockRule, alive, hp, maxHp);
        ReleaseSRWLockExclusive(&g_stateLock);
    }

    const auto mantleRules = g_bundle.FindAbcMantleRules(unitId);
    if (!mantleRules.empty()) {
        bool shouldSyncNodes = false;
        bool nodesHidden = false;
        AcquireSRWLockExclusive(&g_stateLock);
        MantleClientState& mantle = g_mantleStates[unit];
        const bool wasHidden = mantle.nodesHidden;
        ApplyMantleHitClient(mantle, mantleRules[0], hp, maxHp, alive, false, 0);
        if (modelPtr && (mantle.lastModelPtr != modelPtr || mantle.nodesHidden != wasHidden)) {
            mantle.lastModelPtr = modelPtr;
            shouldSyncNodes = true;
            nodesHidden = mantle.nodesHidden;
        }
        ReleaseSRWLockExclusive(&g_stateLock);
        if (shouldSyncNodes) {
            SyncMantleNodes(modelPtr, mantleRules, nodesHidden);
        }
    }

    if (alive && !g_bundle.skillWeaponScaleRules.empty()) {
        for (const auto& scaleRule : g_bundle.skillWeaponScaleRules) {
            if (scaleRule.unitId != unitId) continue;
            const void* basePtr = nullptr;
            const void* scaledPtr = GetOrCreateScaledWeapon(scaleRule, basePtr);
            if (!basePtr || !scaledPtr) continue;
            bool skillActive = false;
            TryReadSkillActive(unit, scaleRule.skillId, skillActive);
            TrySyncSlotWeaponScale(unit, scaleRule, basePtr, scaledPtr, skillActive, hp, maxHp);
        }
    }
}

int __fastcall UnitOnHitDetour(void* unit, void* /*edx*/, void* hitMsg) {
    std::uint8_t rangeType = 0;
    std::uint8_t hitType = 0;
    const bool hasMsg = TryReadHitTypes(hitMsg, rangeType, hitType);
    const std::uint8_t activeBeamPierce =
        (tl_hitPierce.active && hasMsg && hitType == 3) ? tl_hitPierce.beamPiercePercent : 0u;
    TryMergeHitMsgBeamPierce(hitMsg, activeBeamPierce);
    const int dmg = g_unitOnHitOrig(unit, hitMsg);

    std::uint32_t unitId = 0;
    std::int32_t hp = 0;
    std::int32_t maxHp = 0;
    bool alive = false;
    bool local = false;
    void* modelPtr = nullptr;
    void* movePtr = nullptr;
    std::uint32_t nativeTarget = 0;
    if (!TryReadUnitSnapshot(unit, unitId, hp, maxHp, alive, local, modelPtr, movePtr, nativeTarget)) {
        return dmg;
    }

    const auto mantleRules = g_bundle.FindAbcMantleRules(unitId);
    if (!mantleRules.empty() && hasMsg) {
        const std::uint32_t rawDmg = dmg > 0 ? static_cast<std::uint32_t>(dmg) : 0u;
        const bool isBeam = IsBeamWeaponClient(rangeType, hitType);
        bool shouldSyncNodes = false;
        bool nodesHidden = false;
        AcquireSRWLockExclusive(&g_stateLock);
        MantleClientState& state = g_mantleStates[unit];
        const bool wasHidden = state.nodesHidden;
        ApplyMantleHitClient(state, mantleRules[0], hp, maxHp, alive, isBeam, rawDmg, activeBeamPierce);
        if (modelPtr && (state.nodesHidden != wasHidden || state.lastModelPtr != modelPtr)) {
            state.lastModelPtr = modelPtr;
            shouldSyncNodes = true;
            nodesHidden = state.nodesHidden;
        }
        ReleaseSRWLockExclusive(&g_stateLock);
        if (shouldSyncNodes) {
            SyncMantleNodes(modelPtr, mantleRules, nodesHidden);
        }
    }
    return dmg;
}

ActiveHitPierceContext ResolveHitPierceContext(std::uint32_t attackerUnitId, std::uint32_t weaponId) {
    ActiveHitPierceContext ctx{};
    if (weaponId == 0) return ctx;
    const auto* rule = g_bundle.FindChargedPierce(attackerUnitId, weaponId);
    if (!rule) return ctx;
    ctx.active = true;
    ctx.beamPiercePercent = rule->chargedBeamPiercePercent;
    ctx.pierceShield = rule->chargedPierceShield != 0;
    return ctx;
}

std::uint32_t GetUnitId(const void* unit);

bool TryReadAttackerWeaponFromWeaponDef(const void* fsm, const void* weaponDef,
                                          std::uint32_t& outUnitId, std::uint32_t& outWeaponId) noexcept {
    if (!fsm || !weaponDef) return false;
    __try {
        const auto* attackerUnit = ReadAt<const void*>(fsm, kFsmUnitOffset);
        outUnitId = GetUnitId(attackerUnit);
        outWeaponId = ReadAt<std::uint32_t>(weaponDef, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outUnitId = 0;
        outWeaponId = 0;
        return false;
    }
}

bool TryReadAttackerWeaponFromFsm(const void* fsm,
                                  std::uint32_t& outUnitId, std::uint32_t& outWeaponId) noexcept {
    if (!fsm) return false;
    __try {
        const auto* attackerUnit = ReadAt<const void*>(fsm, kFsmUnitOffset);
        const auto* weaponDef = ReadAt<const void*>(fsm, kFsmWeaponPtrOffset);
        outUnitId = GetUnitId(attackerUnit);
        outWeaponId = weaponDef ? ReadAt<std::uint32_t>(weaponDef, 0) : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outUnitId = 0;
        outWeaponId = 0;
        return false;
    }
}

int __fastcall QueryHitDamageDetour(void* fsm, void* /*edx*/, const void* weaponDef, void* targetUnit,
                                    std::uint32_t a3, std::uint32_t a4, std::uint32_t a5, std::uint32_t a6) {
    ActiveHitPierceContext ctx{};
    std::uint32_t unitId = 0;
    std::uint32_t weaponId = 0;
    if (TryReadAttackerWeaponFromWeaponDef(fsm, weaponDef, unitId, weaponId)) {
        ctx = ResolveHitPierceContext(unitId, weaponId);
    }
    ScopedHitPierceContext pierceGuard(ctx);
    return g_queryHitDamageOrig(fsm, weaponDef, targetUnit, a3, a4, a5, a6);
}

std::uint8_t __fastcall IsShieldHitDetour(void* fsmOrCaller, void* /*edx*/, void* targetUnit, std::uint8_t hitType) {
    if (tl_hitPierce.active && tl_hitPierce.pierceShield) {
        return 0;
    }
    return g_isShieldHitOrig(fsmOrCaller, targetUnit, hitType);
}

void __fastcall ApplyBeamTargetHitDetour(void* fsm, void* /*edx*/, void* targetUnit, void* a2, void* a3,
                                         std::uint32_t a4, std::uint32_t a5, std::uint32_t a6,
                                         std::uint32_t a7, void* a8) {
    ActiveHitPierceContext ctx{};
    std::uint32_t unitId = 0;
    std::uint32_t weaponId = 0;
    if (TryReadAttackerWeaponFromFsm(fsm, unitId, weaponId)) {
        ctx = ResolveHitPierceContext(unitId, weaponId);
    }
    ScopedHitPierceContext pierceGuard(ctx);
    g_applyBeamHitOrig(fsm, targetUnit, a2, a3, a4, a5, a6, a7, a8);
}

void __fastcall FormSendDetour(void* move, void* /*edx*/, void* action) {
    std::uint8_t* unit = nullptr;
    std::uint32_t currentId = 0;
    std::uint32_t nativeTarget = 0;
    bool local = false;
    if (TryReadFormSendOwner(move, unit, currentId, nativeTarget, local) &&
        local && nativeTarget != 0 &&
        DesiredReturnForm(unit, currentId) != nativeTarget &&
        (IsFormTransitionBlocked(unit, currentId, nativeTarget) ||
         (g_scriptHooks.canTransform && !g_scriptHooks.canTransform(unit, currentId, nativeTarget, true)))) {
        return;
    }
    g_formSendOrig(move, action);
}

std::uint32_t GetUnitId(const void* unit) {
    if (!unit) return 0;
    const auto* record = ReadAt<const void*>(unit, kUnitRecordOffset);
    return record ? ReadAt<std::uint32_t>(record, 0) : 0;
}

const void* LookupWeaponRecord(std::uint32_t weaponId) {
    if (!g_gridData || !g_gridFind || weaponId == 0) return nullptr;
    void* grid = g_gridData();
    if (!grid) return nullptr;
    const std::uint8_t* record = nullptr;
    if (!g_gridFind(grid, &record, weaponId, static_cast<int>(sdgo::unit_catalog::kWeaponType), 0)) {
        return nullptr;
    }
    if (!record || ReadAt<std::uint32_t>(record, 0) != weaponId) return nullptr;
    return record;
}

std::uint32_t ResolvePilotId(const void* unit) {
    if (!unit) return 0;
    const std::uint32_t raw = ReadAt<std::uint32_t>(unit, kUnitPilotSlotOffset);
    if (g_unitListEnsure && g_pilotIdLookup) {
        void* pm = g_unitListEnsure();
        if (pm) {
            const std::uint32_t resolved = g_pilotIdLookup(pm, raw);
            if (resolved != 0) return resolved;
        }
    }
    return raw;
}

bool HasActiveFangInSlot(const void* unit, std::uint32_t slotIndex) {
    if (!unit) return false;
    const auto begin = ReadAt<std::uintptr_t>(unit, kUnitFangVecBeginOffset);
    const auto end = ReadAt<std::uintptr_t>(unit, kUnitFangVecEndOffset);
    if (!begin || end <= begin || ((end - begin) % sizeof(void*)) != 0) return false;
    const std::size_t count = (end - begin) / sizeof(void*);
    if (count > 64) return false;
    const auto* ptrs = reinterpret_cast<const std::uint8_t* const*>(begin);
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* fang = ptrs[i];
        if (!fang) continue;
        if (ReadAt<std::uint8_t>(fang, kFangDeadByteOffset) == 0 &&
            ReadAt<std::uint8_t>(fang, kFangSlotIndexOffset) == static_cast<std::uint8_t>(slotIndex)) {
            return true;
        }
    }
    return false;
}

bool HasSkillFeature39(void* unit) {
    if (!unit || !g_hasSkillFeature) return false;
    return g_hasSkillFeature(unit, kFeatureHijackFunnel) != 0;
}

void TrySendFangStealPacket(std::uint8_t* fang, std::uint8_t* stealerUnit, std::uint8_t* ownerUnit) {
    if (!g_netSessionGet || !g_netSendPacket) return;
    void* session = g_netSessionGet();
    if (!session) return;
    void* socketObj = ReadAt<void*>(session, 0x14);
    if (!socketObj) return;

    const std::uint32_t stealerPilot = ResolvePilotId(stealerUnit);
    const std::uint32_t ownerPilot = ResolvePilotId(ownerUnit);
    if (stealerPilot == 0 || ownerPilot == 0 || stealerPilot == ownerPilot) return;

#pragma pack(push, 1)
    struct ReqStealFunnelPacket {
        std::uint16_t opcode = 0x0639;
        std::uint32_t zero = 0;
        std::uint32_t stealerPilotId = 0;
        std::uint32_t originalOwnerPilotId = 0;
        std::uint8_t fangIndex = 0;
        std::uint8_t bankIndex = 0;
        std::uint8_t slotIndex = 0;
    };
#pragma pack(pop)
    static_assert(sizeof(ReqStealFunnelPacket) == 0x11, "Unexpected 0x0639 packet size");

    ReqStealFunnelPacket pkt{};
    pkt.stealerPilotId = stealerPilot;
    pkt.originalOwnerPilotId = ownerPilot;
    pkt.fangIndex = ReadAt<std::uint8_t>(fang, kFangIndexOffset);
    pkt.bankIndex = ReadAt<std::uint8_t>(fang, kFangBankIndexOffset);
    pkt.slotIndex = ReadAt<std::uint8_t>(fang, kFangSlotIndexOffset);

    const std::int32_t count = ReadAt<std::int32_t>(session, 0x58);
    const std::int32_t bytes = ReadAt<std::int32_t>(session, 0x5C);
    WriteAt<std::int32_t>(session, 0x58, count + 1);
    WriteAt<std::int32_t>(session, 0x5C, bytes + static_cast<std::int32_t>(sizeof(pkt)));
    g_netSendPacket(session, socketObj, &pkt, static_cast<int>(sizeof(pkt)), 0);
}

void __fastcall IdleUpdateDetour(void* fsm, void* /*edx*/, std::uint8_t* input) {
    if (!fsm || !input) {
        g_idleUpdateOrig(fsm, input);
        return;
    }

    auto* unit = ReadAt<std::uint8_t*>(fsm, kFsmUnitOffset);
    if (unit) {
        AcquireSRWLockExclusive(&g_stateLock);
        g_observedUnits.insert(unit);
        ReleaseSRWLockExclusive(&g_stateLock);
        if (g_scriptHooks.observeUnit) g_scriptHooks.observeUnit(unit);
        SyncObservedUnitMechanics(unit);
    }

    const bool localAlive = unit &&
        ReadAt<std::uint8_t>(unit, kUnitLocalFlagOffset) != 0 &&
        IsUnitAlive(unit);
    if (!localAlive) {
        AcquireSRWLockExclusive(&g_stateLock);
        g_fsmStates.erase(fsm);
        ReleaseSRWLockExclusive(&g_stateLock);
        if (unit) CleanupUnitChargeVisuals(unit);
        g_idleUpdateOrig(fsm, input);
        return;
    }

    const std::uint32_t unitId = GetUnitId(unit);
    const std::uint32_t slotIndex = ReadAt<std::uint32_t>(fsm, kFsmSlotIndexOffset);
    auto* liveSlot = ReadAt<std::uint8_t*>(fsm, kFsmLiveSlotOffset);
    const auto* rule = g_bundle.FindHoldCharge(unitId, slotIndex);
    if (!liveSlot || !rule) {
        AcquireSRWLockExclusive(&g_stateLock);
        g_fsmStates.erase(fsm);
        ReleaseSRWLockExclusive(&g_stateLock);
        CleanupUnitChargeVisuals(unit);
        g_idleUpdateOrig(fsm, input);
        return;
    }

    const bool fsmIdle =
        ReadAt<std::uintptr_t>(fsm, kFsmStateOffset) ==
        reinterpret_cast<std::uintptr_t>(fsm) + kFsmIdleStateOffset;
    const std::int16_t ammo = ReadAt<std::int16_t>(liveSlot, kLiveSlotAmmoOffset);
    const void* slotWeaponPtr = ReadAt<const void*>(liveSlot, kLiveSlotWeaponPtrOffset);
    const void* resolvedCharged =
        (rule->requiredHoldUpdates > 0) ? LookupWeaponRecord(rule->chargedWeaponId) : nullptr;
    const bool pressEdge = input[kInputPressEdgeOffset] != 0;
    const bool held = input[kInputHeldOffset] != 0;

    HoldTickDecision decision{};
    AcquireSRWLockExclusive(&g_stateLock);
    HoldChargeState& state = g_fsmStates[fsm];
    decision = StepHoldCharge(
        state, rule, unit, unitId, slotIndex, liveSlot,
        slotWeaponPtr, resolvedCharged, fsmIdle, ammo, pressEdge, held);
    ReleaseSRWLockExclusive(&g_stateLock);

    ApplyChargeVisualDecision(unit, slotIndex, rule, decision);

    if (decision.swapWeapon && decision.swapTargetPtr) {
        WriteAt<const void*>(fsm, kFsmWeaponPtrOffset, decision.swapTargetPtr);
        WriteAt<const void*>(liveSlot, kLiveSlotWeaponPtrOffset, decision.swapTargetPtr);
    }

    const std::uint8_t saved0d = input[kInputPressEdgeOffset];
    const std::uint8_t saved0e = input[kInputHeldOffset];
    const std::uint8_t saved1b = input[kInputRepeatOffset];

    if (decision.maskInput) {
        input[kInputPressEdgeOffset] = 0;
        input[kInputHeldOffset] = 0;
        input[kInputRepeatOffset] = 0;
    } else if (decision.forcePressEdge) {
        input[kInputPressEdgeOffset] = 1;
        input[kInputHeldOffset] = 0;
        input[kInputRepeatOffset] = 0;
    }

    g_idleUpdateOrig(fsm, input);

    if (decision.maskInput || decision.forcePressEdge) {
        input[kInputPressEdgeOffset] = saved0d;
        input[kInputHeldOffset] = saved0e;
        input[kInputRepeatOffset] = saved1b;
    }
}

bool __cdecl ShouldAllowAttackStart(void* fsm) {
    if (!fsm) return true;

    auto* unit = ReadAt<std::uint8_t*>(fsm, kFsmUnitOffset);
    if (unit && IsUnitAlive(unit)) {
        const std::uint32_t unitId = GetUnitId(unit);
        const std::uint32_t slotIndex = ReadAt<std::uint32_t>(fsm, kFsmSlotIndexOffset);
        const void* fsmWeapon = ReadAt<const void*>(fsm, kFsmWeaponPtrOffset);
        const std::uint32_t weaponId = fsmWeapon ? ReadAt<std::uint32_t>(fsmWeapon, 0) : 0;

        if (g_scriptHooks.isSlotBlocked && g_scriptHooks.isSlotBlocked(unit, slotIndex)) {
            return false;
        }
        if (const auto* fangRule = g_bundle.FindFangVolley(unitId, weaponId)) {
            if (fangRule->blockRelaunchWhileActive != 0 && HasActiveFangInSlot(unit, slotIndex)) {
                return false;
            }
        }

        const auto* holdRule = g_bundle.FindHoldCharge(unitId, slotIndex);
        AcquireSRWLockExclusive(&g_stateLock);
        HoldChargeState& state = g_fsmStates[fsm];
        state.volleySeq = 0;
        state.ammoDecrementsInCast = 0;
        state.activeSingleCartridgeBurst =
            holdRule && holdRule->singleCartridgeBurst != 0 &&
            (weaponId == holdRule->chargedWeaponId ||
             (holdRule->requiredHoldUpdates == 0 && weaponId == holdRule->baseWeaponId));
        if (state.phase == 2) {
            state.phase = 3;
            state.pendingUpdates = 0;
        }
        ReleaseSRWLockExclusive(&g_stateLock);
    }

    return true;
}

__declspec(naked) void AttackStartSite() {
    __asm {
        pushfd
        pushad
        push esi
        call ShouldAllowAttackStart
        add esp, 4
        test al, al
        popad
        jz abort_attack_start
        popfd
        jmp dword ptr [g_attackStartOrig]
    abort_attack_start:
        popfd
        pop esi
        pop ebx
        mov esp, ebp
        pop ebp
        ret
    }
}

bool __cdecl ShouldAllowAmmoDecrement(void* fsm) {
    if (!fsm) return true;
    auto* unit = ReadAt<const std::uint8_t*>(fsm, kFsmUnitOffset);
    if (!unit || ReadAt<std::uint8_t>(unit, kUnitLocalFlagOffset) == 0) return true;

    const std::uint32_t unitId = GetUnitId(unit);
    const std::uint32_t slotIndex = ReadAt<std::uint32_t>(fsm, kFsmSlotIndexOffset);
    const void* fsmWeapon = ReadAt<const void*>(fsm, kFsmWeaponPtrOffset);
    const std::uint32_t weaponId = fsmWeapon ? ReadAt<std::uint32_t>(fsmWeapon, 0) : 0;
    const auto* holdRule = g_bundle.FindHoldCharge(unitId, slotIndex);

    bool allow = true;
    AcquireSRWLockExclusive(&g_stateLock);
    auto it = g_fsmStates.find(fsm);
    if (it != g_fsmStates.end() && it->second.activeSingleCartridgeBurst) {
        if (it->second.ammoDecrementsInCast > 0) {
            allow = false;
        } else {
            ++it->second.ammoDecrementsInCast;
        }
    } else if (holdRule && holdRule->singleCartridgeBurst != 0 &&
               (weaponId == holdRule->chargedWeaponId ||
                (holdRule->requiredHoldUpdates == 0 && weaponId == holdRule->baseWeaponId))) {
        HoldChargeState& state = g_fsmStates[fsm];
        if (state.ammoDecrementsInCast > 0) {
            allow = false;
        } else {
            ++state.ammoDecrementsInCast;
        }
    }
    ReleaseSRWLockExclusive(&g_stateLock);
    return allow;
}

__declspec(naked) void AmmoDecSite0() {
    __asm {
        pushfd
        pushad
        push esi
        call ShouldAllowAmmoDecrement
        add esp, 4
        test al, al
        popad
        jz skip_dec0
        popfd
        jmp dword ptr [g_ammoDecOrig]
    skip_dec0:
        popfd
        mov eax, dword ptr [esi + 0x954]
        jmp dword ptr [g_ammoDecCont]
    }
}

__declspec(naked) void AmmoDecSite1() {
    __asm {
        pushfd
        pushad
        push esi
        call ShouldAllowAmmoDecrement
        add esp, 4
        test al, al
        popad
        jz skip_dec1
        popfd
        jmp dword ptr [g_ammoDecOrig + 4]
    skip_dec1:
        popfd
        mov eax, dword ptr [esi + 0x954]
        jmp dword ptr [g_ammoDecCont + 4]
    }
}

__declspec(naked) void AmmoDecSite2() {
    __asm {
        pushfd
        pushad
        push esi
        call ShouldAllowAmmoDecrement
        add esp, 4
        test al, al
        popad
        jz skip_dec2
        popfd
        jmp dword ptr [g_ammoDecOrig + 8]
    skip_dec2:
        popfd
        mov eax, dword ptr [esi + 0x954]
        jmp dword ptr [g_ammoDecCont + 8]
    }
}

void __fastcall CreateFangDetour(void* fsm, void* /*edx*/, const char* nodeName) {
    if (fsm) {
        auto* unit = ReadAt<const std::uint8_t*>(fsm, kFsmUnitOffset);
        const void* fsmWeapon = ReadAt<const void*>(fsm, kFsmWeaponPtrOffset);
        const std::uint32_t unitId = GetUnitId(unit);
        const std::uint32_t weaponId = fsmWeapon ? ReadAt<std::uint32_t>(fsmWeapon, 0) : 0;
        if (const auto* rule = g_bundle.FindFangVolley(unitId, weaponId)) {
            if (rule->volleyCount > 1) {
                AcquireSRWLockExclusive(&g_stateLock);
                HoldChargeState& state = g_fsmStates[fsm];
                const std::uint32_t idx = NextFangVolleyIndex(state, rule->volleyCount);
                g_pendingFangIndex[fsm] = idx;
                ReleaseSRWLockExclusive(&g_stateLock);
            }
        }
    }
    g_createFangOrig(fsm, nodeName);
    if (fsm) {
        AcquireSRWLockExclusive(&g_stateLock);
        g_pendingFangIndex.erase(fsm);
        ReleaseSRWLockExclusive(&g_stateLock);
    }
}

bool __cdecl TryOverrideCreateFangIndex(void* fsm, std::uint32_t* outIndex) {
    if (!fsm || !outIndex) return false;
    bool found = false;
    AcquireSRWLockExclusive(&g_stateLock);
    auto it = g_pendingFangIndex.find(fsm);
    if (it != g_pendingFangIndex.end()) {
        *outIndex = it->second;
        found = true;
    }
    ReleaseSRWLockExclusive(&g_stateLock);
    return found;
}

__declspec(naked) void CreateFangIndexSite() {
    __asm {
        push 0
        pushfd
        pushad
        lea eax, [esp + 36]
        push eax
        push esi
        call TryOverrideCreateFangIndex
        add esp, 8
        test al, al
        popad
        jz use_orig_idx
        popfd
        pop edi
        jmp dword ptr [g_createFangIndexCont]
    use_orig_idx:
        popfd
        add esp, 4
        jmp dword ptr [g_createFangIndexOrig]
    }
}

int __fastcall FangInitDetour(void* fang, void* /*edx*/, void* initData) {
    const int ok = g_fangInitOrig(fang, initData);
    if (ok && fang) {
        AcquireSRWLockExclusive(&g_stateLock);
        g_activeFangs.insert(static_cast<std::uint8_t*>(fang));
        ReleaseSRWLockExclusive(&g_stateLock);
    }
    return ok;
}

void* __fastcall FangDestroyDetour(void* fang, void* /*edx*/) {
    if (fang) {
        auto* ptr = static_cast<std::uint8_t*>(fang);
        AcquireSRWLockExclusive(&g_stateLock);
        g_activeFangs.erase(ptr);
        g_hijackRequested.erase(ptr);
        ReleaseSRWLockExclusive(&g_stateLock);
    }
    return g_fangDestroyOrig(fang);
}

std::uint32_t __fastcall NtfStealFunnelDetour(void* self, void* /*edx*/, void* packet) {
    const std::uint32_t res = g_ntfStealFunnelOrig(self, packet);
    if (!packet || !g_unitListEnsure || !g_unitByPilotId) return res;

    const auto* pkt = static_cast<const std::uint8_t*>(packet);
    const std::uint32_t ownerPilotId = ReadAt<std::uint32_t>(pkt, 10);
    const std::uint8_t fangIndex = pkt[0x0E];
    const std::uint8_t slotIndex = pkt[0x10];

    void* unitListMgr = g_unitListEnsure();
    auto* ownerUnit = unitListMgr
        ? static_cast<std::uint8_t*>(g_unitByPilotId(unitListMgr, ownerPilotId))
        : nullptr;
    if (!ownerUnit) return res;

    const std::uint32_t ownerUnitId = GetUnitId(ownerUnit);
    AcquireSRWLockExclusive(&g_stateLock);
    for (std::uint8_t* fang : g_activeFangs) {
        if (!fang || ReadAt<std::uint8_t>(fang, kFangDeadByteOffset) != 0) continue;
        if (ReadAt<const void*>(fang, kFangOwnerOffset) != ownerUnit) continue;
        if (ReadAt<std::uint8_t>(fang, kFangIndexOffset) != fangIndex ||
            ReadAt<std::uint8_t>(fang, kFangSlotIndexOffset) != slotIndex) {
            continue;
        }
        const void* weapon = ReadAt<const void*>(fang, kFangWeaponOffset);
        const std::uint32_t weaponId = weapon ? ReadAt<std::uint32_t>(weapon, 0) : 0;
        const auto* rule = g_bundle.FindFangVolley(ownerUnitId, weaponId);
        if (rule && rule->feature39Hijackable != 0) {
            // Visually reflect the Fang toward its original launcher; battle damage credit
            // continues to resolve server-side via funnelRecord[+0x14].
            WriteAt<std::uint8_t*>(fang, kFangTargetOffset, ownerUnit);
            g_hijackRequested.insert(fang);
        }
    }
    ReleaseSRWLockExclusive(&g_stateLock);
    return res;
}

bool LoadBundleFromDir(const std::wstring& dir, std::uint32_t catalogHash,
                       CombatMechanicsBundle& out, bool& loaded) {
    loaded = false;
    if (dir.empty()) return true;
    const std::wstring path = dir + L"\\combat-mechanics.bin";
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return true;

    std::string error;
    if (!out.Load(path, error, catalogHash)) {
        if (g_api && g_mod) {
            g_api->Log(g_mod, SDGO_LOG_ERROR, "combat-mechanics.bin refused: %s", error.c_str());
        }
        return false;
    }
    loaded = true;
    return true;
}

void AppendBundleRules(const CombatMechanicsBundle& src, CombatMechanicsBundle& dst) {
    dst.holdChargeRules.insert(dst.holdChargeRules.end(),
                               src.holdChargeRules.begin(), src.holdChargeRules.end());
    dst.fangVolleyRules.insert(dst.fangVolleyRules.end(),
                               src.fangVolleyRules.begin(), src.fangVolleyRules.end());
    dst.abcMantleRules.insert(dst.abcMantleRules.end(),
                              src.abcMantleRules.begin(), src.abcMantleRules.end());
    dst.hpFormLockRules.insert(dst.hpFormLockRules.end(),
                               src.hpFormLockRules.begin(), src.hpFormLockRules.end());
    dst.skillWeaponScaleRules.insert(dst.skillWeaponScaleRules.end(),
                                     src.skillWeaponScaleRules.begin(), src.skillWeaponScaleRules.end());
}

} // namespace

HoldTickDecision StepHoldCharge(
    HoldChargeState& state,
    const combat_mechanics::HoldChargeRule* rule,
    const void* unit,
    std::uint32_t unitId,
    std::uint32_t slotIndex,
    const void* liveSlotPtr,
    const void* currentSlotWeaponPtr,
    const void* resolvedChargedWeaponPtr,
    bool fsmIdle,
    std::int16_t ammo,
    bool pressEdge,
    bool held) {

    HoldTickDecision decision{};
    const auto clearVisualIfActive = [&]() {
        if (state.visualStage != ChargeVisualStage::None) {
            state.visualStage = ChargeVisualStage::None;
            decision.visualStageChanged = true;
            decision.visualStage = ChargeVisualStage::None;
            decision.stopChargeSounds = true;
        }
    };

    if (!rule || !unit || !liveSlotPtr ||
        state.unit != unit || state.unitId != unitId ||
        state.slotIndex != slotIndex || state.liveSlotPtr != liveSlotPtr) {
        clearVisualIfActive();
        state = {};
        if (!rule || !unit || !liveSlotPtr) return decision;
        state.unit = unit;
        state.unitId = unitId;
        state.slotIndex = slotIndex;
        state.liveSlotPtr = liveSlotPtr;
        state.baseWeaponPtr = currentSlotWeaponPtr;
        state.chargedWeaponPtr = resolvedChargedWeaponPtr;
    } else if (resolvedChargedWeaponPtr) {
        state.chargedWeaponPtr = resolvedChargedWeaponPtr;
    }

    if (rule->requiredHoldUpdates == 0) {
        if (state.phase == 0 && currentSlotWeaponPtr &&
            currentSlotWeaponPtr != state.chargedWeaponPtr) {
            state.baseWeaponPtr = currentSlotWeaponPtr;
        }
        return decision;
    }

    if (state.phase >= 2) {
        clearVisualIfActive();
        if (!fsmIdle) {
            state.phase = 3;
            decision.maskInput = true;
            return decision;
        }
        if (state.phase == 3 || ammo <= 0 || ++state.pendingUpdates >= 3) {
            if (state.baseWeaponPtr && currentSlotWeaponPtr != state.baseWeaponPtr) {
                decision.swapWeapon = true;
                decision.swapTargetPtr = state.baseWeaponPtr;
            }
            state.phase = 0;
            state.holdUpdates = 0;
            state.pendingUpdates = 0;
            state.lastSwapWeaponPtr = state.baseWeaponPtr;
            return decision;
        }
        decision.maskInput = true;
        return decision;
    }

    if (!fsmIdle || ammo <= 0) {
        clearVisualIfActive();
        if (state.phase == 1 && state.baseWeaponPtr && currentSlotWeaponPtr != state.baseWeaponPtr) {
            decision.swapWeapon = true;
            decision.swapTargetPtr = state.baseWeaponPtr;
        }
        state.phase = 0;
        state.holdUpdates = 0;
        return decision;
    }

    if (state.phase == 0 && currentSlotWeaponPtr &&
        currentSlotWeaponPtr != state.chargedWeaponPtr) {
        state.baseWeaponPtr = currentSlotWeaponPtr;
    }

    const bool activeHold = held || (state.phase == 0 && pressEdge);
    if (activeHold) {
        if (state.phase == 0) {
            state.phase = 1;
            state.holdUpdates = 0;
            state.visualStage = ChargeVisualStage::Charging;
            decision.visualStageChanged = true;
            decision.visualStage = ChargeVisualStage::Charging;
            decision.playChargeSound = true;
        }
        if (state.holdUpdates < rule->requiredHoldUpdates) {
            ++state.holdUpdates;
        }
        if (state.holdUpdates >= rule->requiredHoldUpdates &&
            state.visualStage != ChargeVisualStage::Ready) {
            state.visualStage = ChargeVisualStage::Ready;
            decision.visualStageChanged = true;
            decision.visualStage = ChargeVisualStage::Ready;
            decision.playReadySound = true;
        }
        decision.visualStage = state.visualStage;
        decision.maskInput = true;
        return decision;
    }

    if (state.phase == 1) {
        clearVisualIfActive();
        const bool chargeComplete =
            state.holdUpdates >= rule->requiredHoldUpdates && state.chargedWeaponPtr != nullptr;
        const void* target = chargeComplete ? state.chargedWeaponPtr : state.baseWeaponPtr;
        if (target && currentSlotWeaponPtr != target) {
            decision.swapWeapon = true;
            decision.swapTargetPtr = target;
        }
        state.lastSwapWeaponPtr = target;
        state.phase = 2;
        state.holdUpdates = 0;
        state.pendingUpdates = 0;
        decision.forcePressEdge = true;
        return decision;
    }

    return decision;
}

std::uint32_t NextFangVolleyIndex(HoldChargeState& state, std::uint32_t volleyCount) {
    if (volleyCount <= 1) return 0;
    const std::uint32_t idx = state.volleySeq % volleyCount;
    ++state.volleySeq;
    return idx;
}

void SetClientScriptHooks(const ClientScriptHooks& hooks) noexcept {
    g_scriptHooks = hooks;
}

bool Attach(const SdgoApi* api, SdgoMod* mod,
            const std::wstring& primaryDir, std::uint32_t primaryCatalogHash,
            const std::wstring& presetDir, std::uint32_t presetCatalogHash,
            GridData gridData, GridFind gridFind,
            bool hookFormSend) {
    g_api = api;
    g_mod = mod;
    g_gridData = gridData;
    g_gridFind = gridFind;
    g_enabled = false;
    g_hooksInstalled = false;
    g_bundle.Clear();

    CombatMechanicsBundle primaryBundle;
    CombatMechanicsBundle presetBundle;
    bool hasPrimary = false;
    bool hasPreset = false;
    if (!LoadBundleFromDir(primaryDir, primaryCatalogHash, primaryBundle, hasPrimary)) return false;
    if (!LoadBundleFromDir(presetDir, presetCatalogHash, presetBundle, hasPreset)) return false;

    if (hasPrimary) AppendBundleRules(primaryBundle, g_bundle);
    if (hasPreset) AppendBundleRules(presetBundle, g_bundle);

    const bool scriptsNeedHooks =
        g_scriptHooks.observeUnit != nullptr ||
        g_scriptHooks.isSlotBlocked != nullptr ||
        g_scriptHooks.canTransform != nullptr;
    if (g_bundle.Empty() && !scriptsNeedHooks) return true;
    g_enabled = true;

    if (!api || !api->host_base) return true;
    if (!api->HookSite || api->size < offsetof(SdgoApi, HookSite) + sizeof(api->HookSite)) {
        api->Log(mod, SDGO_LOG_ERROR, "combat mechanics requires SdgoApi::HookSite");
        return false;
    }

    g_hasSkillFeature = reinterpret_cast<HasSkillFeatureFn>(api->Symbol(mod, "unit_catalog.has_skill_feature"));
    g_netSessionGet = reinterpret_cast<NetSessionGetFn>(api->Symbol(mod, "unit_catalog.net_session_get"));
    g_netSendPacket = reinterpret_cast<NetSendPacketFn>(api->Symbol(mod, "unit_catalog.net_send_packet"));
    g_unitListEnsure = reinterpret_cast<UnitListEnsureFn>(api->Symbol(mod, "unit_catalog.unit_list_ensure"));
    g_unitByPilotId = reinterpret_cast<UnitByPilotIdFn>(api->Symbol(mod, "unit_catalog.unit_by_pilot_id"));
    g_pilotIdLookup = reinterpret_cast<PilotIdLookupFn>(api->Symbol(mod, "unit_catalog.pilot_id_lookup"));
    g_modelFindNode = reinterpret_cast<ModelFindNodeFn>(api->Symbol(mod, "unit_catalog.model_find_node"));
    g_formSendSymbol = reinterpret_cast<FormSendFn>(api->Symbol(mod, "unit_catalog.form_send"));
    g_getApp = reinterpret_cast<AppFn>(api->Symbol(mod, "game.app"));
    g_opNew = reinterpret_cast<AllocFn>(api->Symbol(mod, "crt.operator_new"));
    g_effectCtor = reinterpret_cast<EffectCtorFn>(api->Symbol(mod, "unit_catalog.effect_ctor"));
    g_effectLoad = reinterpret_cast<EffectLoadFn>(api->Symbol(mod, "unit_catalog.effect_load"));
    g_effectSetLoop = reinterpret_cast<EffectFlagFn>(api->Symbol(mod, "unit_catalog.effect_set_loop"));
    g_effectSetPlay = reinterpret_cast<EffectFlagFn>(api->Symbol(mod, "unit_catalog.effect_set_play"));
    g_modelAttachToBone = reinterpret_cast<ModelAttachToBoneFn>(api->Symbol(mod, "unit_catalog.model_attach_to_bone"));
    g_sceneDetachParent = reinterpret_cast<SceneDetachParentFn>(api->Symbol(mod, "unit_catalog.scene_object_detach_parent"));
    g_effectVtable = api->Symbol(mod, "unit_catalog.effect_vtable");
    g_soundPlayDigital = reinterpret_cast<SoundPlayDigitalFn>(api->Symbol(mod, "unit_catalog.sound_play_digital"));
    g_soundStopDigital = reinterpret_cast<SoundStopDigitalFn>(api->Symbol(mod, "unit_catalog.sound_stop_digital"));

    g_ammoDecCont[0] = api->Symbol(mod, "unit_catalog.ammo_dec_1_continue");
    g_ammoDecCont[1] = api->Symbol(mod, "unit_catalog.ammo_dec_2_continue");
    g_ammoDecCont[2] = api->Symbol(mod, "unit_catalog.ammo_dec_3_continue");
    g_createFangIndexCont = api->Symbol(mod, "unit_catalog.create_fang_index_continue");

    if (!g_hasSkillFeature || !g_netSessionGet || !g_netSendPacket ||
        !g_unitListEnsure || !g_unitByPilotId || !g_pilotIdLookup ||
        !g_modelFindNode || !g_formSendSymbol ||
        !g_getApp || !g_opNew || !g_effectCtor || !g_effectLoad ||
        !g_effectSetLoop || !g_effectSetPlay || !g_modelAttachToBone ||
        !g_sceneDetachParent || !g_effectVtable ||
        !g_soundPlayDigital || !g_soundStopDigital ||
        !g_ammoDecCont[0] || !g_ammoDecCont[1] || !g_ammoDecCont[2] ||
        !g_createFangIndexCont) {
        api->Log(mod, SDGO_LOG_ERROR, "combat mechanics required client symbols missing");
        return false;
    }

    bool ok =
        api->HookCode(mod, "unit_catalog.attack_idle_update",
                      reinterpret_cast<void*>(&IdleUpdateDetour),
                      reinterpret_cast<void**>(&g_idleUpdateOrig)) &&
        api->HookSite(mod, "unit_catalog.attack_start",
                      reinterpret_cast<void*>(&AttackStartSite), &g_attackStartOrig) &&
        api->HookSite(mod, "unit_catalog.ammo_dec_1",
                      reinterpret_cast<void*>(&AmmoDecSite0), &g_ammoDecOrig[0]) &&
        api->HookSite(mod, "unit_catalog.ammo_dec_2",
                      reinterpret_cast<void*>(&AmmoDecSite1), &g_ammoDecOrig[1]) &&
        api->HookSite(mod, "unit_catalog.ammo_dec_3",
                      reinterpret_cast<void*>(&AmmoDecSite2), &g_ammoDecOrig[2]) &&
        api->HookCode(mod, "unit_catalog.create_fang",
                      reinterpret_cast<void*>(&CreateFangDetour),
                      reinterpret_cast<void**>(&g_createFangOrig)) &&
        api->HookSite(mod, "unit_catalog.create_fang_index",
                      reinterpret_cast<void*>(&CreateFangIndexSite), &g_createFangIndexOrig) &&
        api->HookCode(mod, "unit_catalog.fang_init",
                      reinterpret_cast<void*>(&FangInitDetour),
                      reinterpret_cast<void**>(&g_fangInitOrig)) &&
        api->HookCode(mod, "unit_catalog.fang_destroy",
                      reinterpret_cast<void*>(&FangDestroyDetour),
                      reinterpret_cast<void**>(&g_fangDestroyOrig)) &&
        api->HookCode(mod, "unit_catalog.ntf_steal_funnel",
                      reinterpret_cast<void*>(&NtfStealFunnelDetour),
                      reinterpret_cast<void**>(&g_ntfStealFunnelOrig)) &&
        api->HookCode(mod, "unit_catalog.unit_on_hit",
                      reinterpret_cast<void*>(&UnitOnHitDetour),
                      reinterpret_cast<void**>(&g_unitOnHitOrig)) &&
        api->HookCode(mod, "unit_catalog.query_hit_damage",
                      reinterpret_cast<void*>(&QueryHitDamageDetour),
                      reinterpret_cast<void**>(&g_queryHitDamageOrig)) &&
        api->HookCode(mod, "unit_catalog.is_shield_hit",
                      reinterpret_cast<void*>(&IsShieldHitDetour),
                      reinterpret_cast<void**>(&g_isShieldHitOrig)) &&
        api->HookCode(mod, "unit_catalog.apply_beam_target_hit",
                      reinterpret_cast<void*>(&ApplyBeamTargetHitDetour),
                      reinterpret_cast<void**>(&g_applyBeamHitOrig));
    if (ok && hookFormSend && (!g_bundle.hpFormLockRules.empty() || scriptsNeedHooks)) {
        ok = api->HookCode(mod, "unit_catalog.form_send",
                           reinterpret_cast<void*>(&FormSendDetour),
                           reinterpret_cast<void**>(&g_formSendOrig));
    }
    if (!ok) {
        api->Log(mod, SDGO_LOG_ERROR, "combat mechanics client hooks failed to install");
        return false;
    }
    g_hooksInstalled = true;
    return true;
}

bool Enabled() {
    return g_enabled;
}

SkillScaleTransition ComputeSkillScaleAmmoTransition(
    const combat_mechanics::SkillWeaponScaleRule& rule,
    bool skillActive,
    std::int32_t hp,
    std::int32_t maxHp,
    std::int16_t currentAmmo,
    std::uint16_t baseMaxAmmo,
    const void* currentWeaponPtr,
    const void* baseWeaponPtr,
    const void* scaledWeaponPtr) {

    SkillScaleTransition out{};
    const bool hpQualified =
        hp > 0 &&
        (rule.minHpPercent == 0 ||
         (maxHp > 0 &&
          static_cast<std::uint64_t>(hp) * 100ull >=
              static_cast<std::uint64_t>(maxHp) * static_cast<std::uint64_t>(rule.minHpPercent)));
    out.active = skillActive && hpQualified;

    const std::int32_t scaledMax =
        static_cast<std::int32_t>(baseMaxAmmo) + static_cast<std::int32_t>(rule.bonusAmmo);
    if (out.active && scaledWeaponPtr != nullptr) {
        if (currentWeaponPtr != scaledWeaponPtr) {
            out.swapWeapon = true;
            out.targetWeaponPtr = scaledWeaponPtr;
            if (currentAmmo >= 0) {
                const std::int32_t boosted =
                    static_cast<std::int32_t>(currentAmmo) + static_cast<std::int32_t>(rule.bonusAmmo);
                out.newAmmo = static_cast<std::int16_t>((std::min)(scaledMax, boosted));
                out.updateAmmo = true;
            }
        }
        return out;
    }

    if (!out.active && baseWeaponPtr != nullptr && currentWeaponPtr != baseWeaponPtr) {
        out.swapWeapon = true;
        out.targetWeaponPtr = baseWeaponPtr;
        if (currentAmmo >= 0) {
            const std::int32_t restored = (std::min)(
                static_cast<std::int32_t>(baseMaxAmmo),
                (std::max)(0, static_cast<std::int32_t>(currentAmmo) - static_cast<std::int32_t>(rule.bonusAmmo)));
            out.newAmmo = static_cast<std::int16_t>(restored);
            out.updateAmmo = true;
        }
    }
    return out;
}

bool StepHpFormLock(
    HpFormLockState& state,
    const combat_mechanics::HpFormLockRule* rule,
    bool alive,
    std::int32_t hp,
    std::int32_t maxHp) {

    if (!rule || !alive || hp <= 0 || maxHp <= 0) {
        state = {};
        return false;
    }
    const bool lowHp =
        static_cast<std::uint64_t>(hp) * 100ull <=
        static_cast<std::uint64_t>(maxHp) * static_cast<std::uint64_t>(rule->thresholdPercent);
    state.wasAlive = true;
    if (rule->lockPerLife != 0) {
        if (lowHp) state.lockedThisLife = true;
    } else {
        state.lockedThisLife = lowHp;
    }
    return state.lockedThisLife;
}

bool IsHpFormTransitionBlocked(
    const combat_mechanics::HpFormLockRule* rule,
    const HpFormLockState& state,
    std::uint32_t currentUnitId,
    std::uint32_t targetUnitId) {

    return rule != nullptr &&
           state.lockedThisLife &&
           targetUnitId == rule->lowHpFormUnitId &&
           (currentUnitId == rule->rootUnitId || currentUnitId == rule->returnFormUnitId);
}

std::uint32_t DesiredHpFormReturnTarget(
    const combat_mechanics::HpFormLockRule* rule,
    const HpFormLockState& state,
    std::uint32_t currentUnitId) {

    if (rule && state.lockedThisLife && currentUnitId == rule->lowHpFormUnitId) {
        return rule->returnFormUnitId;
    }
    return 0;
}

std::uint8_t ComputeEffectiveBeamPierce(std::uint8_t existingPiercePercent,
                                       std::uint8_t rulePiercePercent) noexcept {
    const std::uint8_t cappedExisting = (std::min)(static_cast<std::uint8_t>(100u), existingPiercePercent);
    const std::uint8_t cappedRule = (std::min)(static_cast<std::uint8_t>(100u), rulePiercePercent);
    return (std::max)(cappedExisting, cappedRule);
}

std::uint32_t ApplyMantleHitClient(
    MantleClientState& state,
    const combat_mechanics::AbcMantleRule* rule,
    std::int32_t hp,
    std::int32_t maxHp,
    bool alive,
    bool isBeamWeapon,
    std::uint32_t damage,
    std::uint8_t beamPiercePercent) {

    if (!rule) return damage;
    const bool respawned =
        alive &&
        (!state.initialized || !state.wasAlive ||
         (maxHp > 0 && hp == maxHp && state.lastHp < maxHp));
    if (respawned) {
        state.remainingCapacity = rule->maxCapacity;
        state.nodesHidden = false;
        state.initialized = true;
    }
    state.wasAlive = alive;
    state.lastHp = hp;
    if (!alive || !isBeamWeapon || damage == 0 || state.remainingCapacity == 0) {
        return damage;
    }
    const std::uint8_t pierce = (std::min)(static_cast<std::uint8_t>(100u), beamPiercePercent);
    if (pierce == 100u) {
        return damage;
    }
    const std::uint32_t effectivePoolInput =
        (pierce == 0u)
            ? damage
            : static_cast<std::uint32_t>(
                  (static_cast<std::uint64_t>(damage) * static_cast<std::uint64_t>(100u - pierce) + 50ull) / 100ull);
    const std::uint32_t absorbed = (std::min)(state.remainingCapacity, effectivePoolInput);
    state.remainingCapacity -= absorbed;
    if (state.remainingCapacity == 0) {
        state.nodesHidden = true;
    }
    const double factor = std::clamp(static_cast<double>(rule->beamDamageFactor), 0.0, 10.0);
    const std::uint64_t scaledAbsorbed64 = static_cast<std::uint64_t>(
        (std::max<long long>)(0ll, std::llround(static_cast<double>(absorbed) * factor)));
    const std::uint64_t total64 = scaledAbsorbed64 + static_cast<std::uint64_t>(damage - absorbed);
    return static_cast<std::uint32_t>((std::min<std::uint64_t>)(total64, (std::numeric_limits<std::uint32_t>::max)()));
}

bool IsFormTransitionBlocked(const void* unit, std::uint32_t currentUnitId, std::uint32_t targetUnitId) {
    if (!g_enabled || !unit) return false;
    const auto* rule = g_bundle.FindHpFormLock(currentUnitId);
    if (!rule) return false;
    AcquireSRWLockShared(&g_stateLock);
    const auto it = g_hpLockStates.find(unit);
    const HpFormLockState state = (it != g_hpLockStates.end()) ? it->second : HpFormLockState{};
    ReleaseSRWLockShared(&g_stateLock);
    return IsHpFormTransitionBlocked(rule, state, currentUnitId, targetUnitId);
}

std::uint32_t DesiredReturnForm(const void* unit, std::uint32_t currentUnitId) {
    if (!g_enabled || !unit) return 0;
    const auto* rule = g_bundle.FindHpFormLock(currentUnitId);
    if (!rule) return 0;
    AcquireSRWLockShared(&g_stateLock);
    const auto it = g_hpLockStates.find(unit);
    const HpFormLockState state = (it != g_hpLockStates.end()) ? it->second : HpFormLockState{};
    ReleaseSRWLockShared(&g_stateLock);
    return DesiredHpFormReturnTarget(rule, state, currentUnitId);
}

void Tick() {
    if (!g_enabled || !g_hooksInstalled) return;

    std::vector<std::uint8_t*> unitsSnapshot;
    AcquireSRWLockShared(&g_stateLock);
    unitsSnapshot.assign(g_observedUnits.begin(), g_observedUnits.end());
    ReleaseSRWLockShared(&g_stateLock);

    std::vector<void*> autoReturnMoves;
    const ULONGLONG now = GetTickCount64();
    for (std::uint8_t* unit : unitsSnapshot) {
        SyncObservedUnitMechanics(unit);
        std::uint32_t unitId = 0;
        std::int32_t hp = 0;
        std::int32_t maxHp = 0;
        bool alive = false;
        bool local = false;
        void* modelPtr = nullptr;
        void* movePtr = nullptr;
        std::uint32_t nativeTarget = 0;
        if (!TryReadUnitSnapshot(unit, unitId, hp, maxHp, alive, local, modelPtr, movePtr, nativeTarget)) {
            continue;
        }
        if (local && alive && movePtr && nativeTarget != 0 &&
            DesiredReturnForm(unit, unitId) == nativeTarget) {
            bool sendNow = false;
            AcquireSRWLockExclusive(&g_stateLock);
            ULONGLONG& lastSent = g_lastAutoReturnMs[unit];
            if (lastSent == 0 || now - lastSent >= kAutoReturnCooldownMs) {
                lastSent = now;
                sendNow = true;
            }
            ReleaseSRWLockExclusive(&g_stateLock);
            if (sendNow) autoReturnMoves.push_back(movePtr);
        }
    }

    FormSendFn sendFn = g_formSendSymbol ? g_formSendSymbol : g_formSendOrig;
    if (sendFn) {
        for (void* movePtr : autoReturnMoves) {
            sendFn(movePtr, nullptr);
        }
    }

    if (g_bundle.fangVolleyRules.empty()) return;

    struct HijackCandidate {
        std::uint8_t* fang;
        std::uint8_t* stealer;
        std::uint8_t* owner;
    };
    std::vector<HijackCandidate> candidates;

    AcquireSRWLockExclusive(&g_stateLock);
    for (auto it = g_observedUnits.begin(); it != g_observedUnits.end();) {
        if (!IsUnitAlive(*it)) it = g_observedUnits.erase(it);
        else ++it;
    }
    for (std::uint8_t* fang : g_activeFangs) {
        if (!fang || g_hijackRequested.count(fang) != 0) continue;
        if (ReadAt<std::uint8_t>(fang, kFangDeadByteOffset) != 0) continue;
        auto* owner = ReadAt<std::uint8_t*>(fang, kFangOwnerOffset);
        if (!IsUnitAlive(owner)) continue;
        const std::uint32_t ownerUnitId = GetUnitId(owner);
        const void* weapon = ReadAt<const void*>(fang, kFangWeaponOffset);
        const std::uint32_t weaponId = weapon ? ReadAt<std::uint32_t>(weapon, 0) : 0;
        const auto* rule = g_bundle.FindFangVolley(ownerUnitId, weaponId);
        if (!rule || rule->feature39Hijackable == 0) continue;

        float fangPos[3]{};
        if (!TryReadPosition(fang, fangPos)) continue;

        const std::uint8_t ownerTeam = ReadAt<std::uint8_t>(owner, kUnitTeamOffset);
        std::uint8_t* bestStealer = nullptr;
        float bestDistSq = kFeature39RadiusSq;

        auto consider = [&](std::uint8_t* unit) {
            if (!unit || unit == owner || !IsUnitAlive(unit)) return;
            if (ReadAt<std::uint8_t>(unit, kUnitLocalFlagOffset) == 0) return;
            if (ReadAt<std::uint8_t>(unit, kUnitTeamOffset) == ownerTeam) return;
            if (!HasSkillFeature39(unit)) return;
            float unitPos[3]{};
            if (!TryReadPosition(unit, unitPos)) return;
            const float dx = fangPos[0] - unitPos[0];
            const float dy = fangPos[1] - unitPos[1];
            const float dz = fangPos[2] - unitPos[2];
            const float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq < bestDistSq) {
                bestDistSq = distSq;
                bestStealer = unit;
            }
        };

        auto* target = ReadAt<std::uint8_t*>(fang, kFangTargetOffset);
        consider(target);
        for (std::uint8_t* observed : g_observedUnits) {
            consider(observed);
        }
        if (bestStealer) {
            g_hijackRequested.insert(fang);
            candidates.push_back({fang, bestStealer, owner});
        }
    }
    ReleaseSRWLockExclusive(&g_stateLock);

    for (const auto& c : candidates) {
        TrySendFangStealPacket(c.fang, c.stealer, c.owner);
    }
}

void Forget(const void* unit) {
    if (!unit) return;
    ChargeVisualRuntime detached{};
    bool hadVisual = false;
    AcquireSRWLockExclusive(&g_stateLock);
    if (g_forgetGeneration.size() >= 1024 && g_observedUnits.empty()) {
        g_forgetGeneration.clear();
    }
    g_forgetGeneration[unit] = ++g_nextForgetGeneration;
    auto vit = g_chargeVisuals.find(unit);
    if (vit != g_chargeVisuals.end()) {
        detached = vit->second;
        g_chargeVisuals.erase(vit);
        hadVisual = true;
    }
    g_observedUnits.erase(static_cast<std::uint8_t*>(const_cast<void*>(unit)));
    g_hpLockStates.erase(unit);
    g_lastAutoReturnMs.erase(unit);
    g_mantleStates.erase(unit);
    for (auto it = g_fsmStates.begin(); it != g_fsmStates.end();) {
        if (it->second.unit == unit) it = g_fsmStates.erase(it);
        else ++it;
    }
    for (auto it = g_activeFangs.begin(); it != g_activeFangs.end();) {
        if (ReadAt<const void*>(*it, kFangOwnerOffset) == unit) {
            g_hijackRequested.erase(*it);
            it = g_activeFangs.erase(it);
        } else {
            ++it;
        }
    }
    ReleaseSRWLockExclusive(&g_stateLock);
    if (hadVisual) {
        CleanupChargeVisualState(detached);
    }
}

} // namespace sdgo::combat_mechanics_client
