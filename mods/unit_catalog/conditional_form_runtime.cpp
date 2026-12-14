#include <windows.h>
#include <intrin.h>
#include <cstring>
#include <unordered_map>
#include "conditional_form_runtime.h"
#include "combat_mechanics_runtime.h"
#include "unit_scripts_runtime.h"

namespace sdgo::conditional_forms {
namespace {
using unit_forms::FormEvent;
using unit_forms::FormEventKind;
using NativeFind = void*(__thiscall*)(void*, std::uint32_t);
using NativeSend = void(__thiscall*)(void*, void*);

constexpr std::size_t kCurrentRecord = 0x9c4, kMovement = 0x9c8, kAttack = 0x9cc, kHurtState = 0x9d8;
constexpr std::size_t kMovementOwner = 0x21c, kAlternateBank = 0xe34;
constexpr std::size_t kAttackStandardBank = 0x24c, kAttackAlternateBank = 0x56c, kAttackSlotStride = 0xc8;
constexpr std::size_t kAttackSlotWeapon = 0x0c, kWeaponSlotCount = 3;
constexpr std::size_t kDeckBegin = 0x2ed0, kDeckEnd = 0x2ed4, kDeckIndex = 0x2ee0;
constexpr std::size_t kDeckEntrySize = 0x60c, kObjectId = 4, kPilotId = 0x2b68;
constexpr ULONGLONG kRequestLifetime = 10000, kWeaponEventLifetime = 8000;

const SdgoApi* api = nullptr;
SdgoMod* mod = nullptr;
const unit_forms::GraphBindings* graph = nullptr;
unit_form_chain::GridData grid = nullptr;
unit_form_chain::GridFind findRecord = nullptr;
void** manager = nullptr;
NativeFind findObject = nullptr;
NativeSend originalSend = nullptr;
bool enabled = false;

struct Actor {
    std::uint8_t* unit = nullptr;
    std::uint8_t* move = nullptr;
    const std::uint8_t* rootRecord = nullptr;
    const std::uint8_t* currentRecord = nullptr;
    std::uint32_t object = 0, pilot = 0, root = 0, current = 0;
    bool local = false;

    bool Matches(const Actor& other) const {
        return unit == other.unit && move == other.move && rootRecord == other.rootRecord &&
               currentRecord == other.currentRecord && object == other.object && pilot == other.pilot &&
               root == other.root && current == other.current && local == other.local;
    }
};

struct Transition {
    Actor actor;
    std::uint32_t target = 0;
    ULONGLONG since = 0;
    bool sent = false;
    bool acknowledged = false;
};

struct FormObservation {
    std::uint32_t object = 0, pilot = 0, root = 0, current = 0;
    ULONGLONG enteredMs = 0;
    ULONGLONG weaponObservedMs = 0;
    std::uint32_t weaponSlot = 0;
    std::uint32_t weaponIds[kWeaponSlotCount]{};
    std::int16_t ammo[kWeaponSlotCount]{-1, -1, -1};
    bool primed = false;
};

struct WeaponSnapshot {
    bool readable = false;
    bool respawning = false;
    std::uint32_t weaponIds[kWeaponSlotCount]{};
    std::int16_t ammo[kWeaponSlotCount]{-1, -1, -1};
};

SRWLOCK stateLock = SRWLOCK_INIT;
std::unordered_map<std::uint8_t*, Transition> transitions;
std::unordered_map<std::uint8_t*, FormObservation> observations;
thread_local Transition sending{};
void *controllerOriginal = nullptr, *controllerContinue = nullptr;
void *wireOriginal = nullptr, *wireContinue = nullptr;
void *noticeOriginal = nullptr, *noticeContinue = nullptr;
void *localOriginal = nullptr, *localContinue = nullptr;
void *remoteOriginal = nullptr, *remoteContinue = nullptr;
void *rejectOriginal = nullptr;
const std::uint32_t defaultMxcsr = 0x1f80;

template<class T>
T Read(const void* address, std::size_t offset) {
    T result;
    std::memcpy(&result, static_cast<const std::uint8_t*>(address) + offset, sizeof(result));
    return result;
}

std::uint8_t* Owner(void* movement) {
    __try {
        return movement ? Read<std::uint8_t*>(movement, kMovementOwner) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool ReadActor(std::uint8_t* unit, Actor& actor) {
    __try {
        if (!unit || !manager || !*manager || Read<std::int32_t>(unit, 0x38) <= 0) return false;
        const auto object = Read<std::uint32_t>(unit, kObjectId);
        const auto pilot = Read<std::uint32_t>(unit, kPilotId);
        const bool local = Read<void*>(*manager, 0x88) == unit && unit[0x31e9];
        if (!object || !pilot || (pilot & 0x80000000u) || findObject(*manager, object) != unit) return false;
        auto* move = Read<std::uint8_t*>(unit, kMovement);
        const auto* record = Read<const std::uint8_t*>(unit, kCurrentRecord);
        const auto begin = Read<std::uintptr_t>(unit, kDeckBegin);
        const auto end = Read<std::uintptr_t>(unit, kDeckEnd);
        const auto index = Read<std::int32_t>(unit, kDeckIndex);
        if (!move || Owner(move) != unit || !record || !begin || end <= begin ||
            (end - begin) % kDeckEntrySize || index < 0 ||
            static_cast<std::size_t>(index) >= (end - begin) / kDeckEntrySize ||
            (end - begin) / kDeckEntrySize > 32) return false;
        const auto* deck = reinterpret_cast<const std::uint8_t*>(begin + index * kDeckEntrySize);
        const auto* root = Read<const std::uint8_t*>(deck, 0);
        if (!root) return false;
        actor = {unit, move, root, record, object, pilot, Read<std::uint32_t>(root, 0),
                 Read<std::uint32_t>(record, 0), local};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

const std::uint8_t* Record(std::uint32_t id, int kind) {
    const std::uint8_t* record = nullptr;
    return findRecord(grid(), &record, id, kind, 0) ? record : nullptr;
}

bool Current(const Actor& actor) {
    return Record(actor.root, 2) == actor.rootRecord &&
           Record(actor.current, 2) == actor.currentRecord;
}

int OrdinarySkill(const Actor& actor, std::uint32_t skill, const void* expected) {
    __try {
        if (!expected) return -1;
        int observed = -1;
        for (const auto offset : {0xabcu, 0xac0u}) {
            const auto* state = Read<const std::uint8_t*>(actor.unit, offset);
            if (!state) continue;
            const auto* definition = Read<const std::uint8_t*>(state, 8);
            if (!definition || Read<std::uint32_t>(definition, 0) != skill) continue;
            if (definition != expected || state[0x3c] > 1 || observed != -1) return -1;
            observed = state[0x3c];
        }
        return observed;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

WeaponSnapshot ReadWeapons(const Actor& actor) {
    WeaponSnapshot snapshot;
    __try {
        if (!actor.unit) return snapshot;
        if (Read<std::uint32_t>(actor.unit, kHurtState) == 6) {
            snapshot.respawning = true;
            return snapshot;
        }
        const auto* attack = Read<const std::uint8_t*>(actor.unit, kAttack);
        if (!attack) return snapshot;
        const std::size_t bank = Read<std::uint8_t>(actor.unit, kAlternateBank) ? kAttackAlternateBank : kAttackStandardBank;
        for (std::size_t i = 0; i < kWeaponSlotCount; ++i) {
            const auto* slot = attack + bank + i * kAttackSlotStride;
            const auto* weapon = Read<const std::uint8_t*>(slot, kAttackSlotWeapon);
            snapshot.weaponIds[i] = weapon ? Read<std::uint32_t>(weapon, 0) : 0;
            snapshot.ammo[i] = Read<std::int16_t>(slot, 0);
        }
        snapshot.readable = true;
        return snapshot;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return WeaponSnapshot{};
    }
}

bool ObserveActor(const Actor& actor, ULONGLONG now, FormObservation& output) {
    const WeaponSnapshot weapons = ReadWeapons(actor);
    AcquireSRWLockExclusive(&stateLock);
    if (weapons.respawning) {
        observations.erase(actor.unit);
        ReleaseSRWLockExclusive(&stateLock);
        output = {};
        return false;
    }
    auto& entry = observations[actor.unit];
    if (entry.object != actor.object || entry.pilot != actor.pilot || entry.root != actor.root ||
        entry.current != actor.current || now < entry.enteredMs) {
        entry = {};
        entry.object = actor.object;
        entry.pilot = actor.pilot;
        entry.root = actor.root;
        entry.current = actor.current;
        entry.enteredMs = now;
    }
    if (entry.weaponSlot && (now < entry.weaponObservedMs || now - entry.weaponObservedMs > kWeaponEventLifetime)) {
        entry.weaponSlot = 0;
        entry.weaponObservedMs = 0;
    }
    if (weapons.readable) {
        for (std::size_t i = 0; i < kWeaponSlotCount; ++i) {
            if (entry.primed && entry.weaponIds[i] && entry.weaponIds[i] == weapons.weaponIds[i] &&
                weapons.ammo[i] >= 0 && weapons.ammo[i] < entry.ammo[i]) {
                entry.weaponSlot = static_cast<std::uint32_t>(i + 1);
                entry.weaponObservedMs = now;
            }
            entry.weaponIds[i] = weapons.weaponIds[i];
            entry.ammo[i] = weapons.ammo[i];
        }
        entry.primed = true;
    }
    output = entry;
    ReleaseSRWLockExclusive(&stateLock);
    return true;
}

std::uint32_t Selected(const Actor& actor, const FormObservation& observation, ULONGLONG now,
                       const std::vector<unit_forms::FormRoute>& routes, bool automatic) {
    std::uint32_t manual = 0, triggered = 0;
    for (const auto& route : routes) {
        if (route.from != actor.current) continue;
        const auto kind = route.event.kind;
        if (kind == FormEventKind::manual) {
            manual = route.to;
            continue;
        }
        bool matched = false;
        if (kind == FormEventKind::skill_active || kind == FormEventKind::skill_inactive) {
            const auto skill = route.event.value;
            const int wanted = kind == FormEventKind::skill_active ? 1 : 0;
            matched = OrdinarySkill(actor, skill, Record(skill, 13)) == wanted;
        } else if (kind == FormEventKind::weapon_use) {
            matched = observation.weaponSlot && observation.weaponSlot == route.event.value &&
                      now >= observation.weaponObservedMs &&
                      now - observation.weaponObservedMs <= kWeaponEventLifetime;
        } else if (kind == FormEventKind::elapsed_in_form) {
            matched = observation.enteredMs && now >= observation.enteredMs &&
                      now - observation.enteredMs >= route.event.value;
        }
        if (matched) {
            if (triggered && triggered != route.to) return 0;
            triggered = route.to;
        }
    }
    return automatic ? triggered : (triggered ? 0 : manual);
}

bool ADeclaredEdge(const Actor& actor, std::uint32_t target) {
    const auto* routes = graph->eventRoutes(actor.root);
    if (!routes || !Current(actor) || !Record(target, 2)) return false;
    for (const auto& route : *routes)
        if (route.from == actor.current && route.to == target) return true;
    return false;
}

bool Fresh(const Transition& transition, const Actor& actor) {
    return transition.actor.Matches(actor) && GetTickCount64() - transition.since <= kRequestLifetime;
}

Transition Lookup(const Actor& actor) {
    AcquireSRWLockShared(&stateLock);
    const auto found = transitions.find(actor.unit);
    const Transition result = found != transitions.end() && Fresh(found->second, actor)
        ? found->second : Transition{};
    ReleaseSRWLockShared(&stateLock);
    return result;
}

bool Save(const Transition& transition) {
    bool saved = false;
    AcquireSRWLockExclusive(&stateLock);
    try {
        transitions[transition.actor.unit] = transition;
        saved = true;
    } catch (...) {
        // Leave the native request and existing maps intact on allocation failure.
    }
    ReleaseSRWLockExclusive(&stateLock);
    return saved;
}

void __fastcall Send(void* move, void*, void* action) {
    if (!enabled) {
        originalSend(move, action);
        return;
    }
    const DWORD error = GetLastError();
    alignas(16) unsigned char fp[512];
    _fxsave(fp);
    Actor actor;
    const bool knownActor = ReadActor(Owner(move), actor) && actor.local;
    const bool managed = knownActor && graph->eventRoutes(actor.root);
    const auto pending = managed && Current(actor) ? Lookup(actor) : Transition{};
    const std::uint32_t nativeTarget =
        (knownActor && actor.currentRecord) ? Read<std::uint32_t>(actor.currentRecord, 0x13c) : 0;
    const std::uint32_t desiredReturn =
        knownActor ? sdgo::combat_mechanics_client::DesiredReturnForm(actor.unit, actor.current) : 0;
    const bool lockBlocked = knownActor && nativeTarget && desiredReturn != nativeTarget &&
        (sdgo::combat_mechanics_client::IsFormTransitionBlocked(actor.unit, actor.current, nativeTarget) ||
         (!pending.target && !sdgo::unit_scripts_client::CanTransform(actor.unit, actor.current, nativeTarget, true)));
    _fxrstor(fp);
    SetLastError(error);
    if (lockBlocked) return;
    if (managed && (!pending.target || pending.sent || pending.acknowledged) &&
        !(desiredReturn && desiredReturn == nativeTarget)) return;
    const auto previous = sending;
    sending = pending;
    __try {
        originalSend(move, action);
    } __finally {
        sending = previous;
    }
}

struct Registers {
    std::uint32_t edi, esi, ebp, savedEsp, ebx, edx, ecx, eax, flags;
};

int __cdecl RouteSite(Registers* registers, unsigned site) {
    const DWORD error = GetLastError();
    int accepted = 0;
    try {
        Actor actor;
        if (enabled && site < 2 && sending.target &&
            reinterpret_cast<void*>(registers->esi) == sending.actor.move) {
            if (site == 0) registers->ecx = sending.target;
            else {
                registers->ebx = sending.target;
                sending.sent = true;
                Save(sending);
            }
            accepted = 1;
        } else if (enabled && site == 2) {
            auto* unit = Read<std::uint8_t*>(reinterpret_cast<void*>(registers->ebp - 0x14), 0);
            const auto target = registers->edi;
            const auto* packet = reinterpret_cast<const std::uint8_t*>(registers->ebx);
            if (ReadActor(unit, actor) && packet && Read<std::uint16_t>(packet, 0) == 0x0a44 &&
                Read<std::uint32_t>(packet, 6) == actor.pilot && Read<std::uint32_t>(packet, 0xa) == target &&
                ADeclaredEdge(actor, target)) {
                const auto pending = Lookup(actor);
                if (!actor.local || (pending.sent && pending.target == target) ||
                    sdgo::unit_scripts_client::HasUnitScript(actor.root, actor.current)) {
                    accepted = Save({actor, target, GetTickCount64(), actor.local, true}) ? 1 : 0;
                    if (accepted) api->Log(mod, SDGO_LOG_INFO, "unit form confirmed: root=%u current=%u target=%u object=%u",
                             actor.root, actor.current, target, actor.object);
                }
            }
        } else if (enabled && site == 3) {
            auto* unit = reinterpret_cast<std::uint8_t*>(registers->esi);
            const auto target = AcknowledgedTarget(unit);
            accepted = target && target == registers->edx ? 1 : 0;
        } else if (enabled && site == 4) {
            if (ReadActor(Owner(reinterpret_cast<void*>(registers->esi)), actor) && !actor.local) {
                const auto transition = Lookup(actor);
                if (transition.acknowledged && Current(actor)) {
                    registers->ecx = transition.target;
                    accepted = 1;
                }
            }
        } else if (enabled && site == 5 && manager && *manager) {
            auto* unit = Read<std::uint8_t*>(*manager, 0x88);
            if (ReadActor(unit, actor) && actor.local) Cancel(actor.move);
        }
    } catch (...) {
        accepted = 0;
    }
    SetLastError(error);
    return accepted;
}

#define FORM_SITE(name, number, original, continuation) \
__declspec(naked) void name() { \
    __asm {pushfd} __asm {pushad} __asm {mov eax,esp} \
    __asm {sub esp,210h} __asm {and esp,0fffffff0h} __asm {mov [esp+200h],eax} \
    __asm {fxsave [esp]} __asm {fninit} __asm {ldmxcsr dword ptr [defaultMxcsr]} __asm {cld} \
    __asm {push number} __asm {push eax} __asm {call RouteSite} __asm {add esp,8} \
    __asm {test eax,eax} __asm {jz passthrough} \
    __asm {fxrstor [esp]} __asm {mov esp,[esp+200h]} __asm {popad} __asm {popfd} \
    __asm {jmp dword ptr [continuation]} \
    passthrough: \
    __asm {fxrstor [esp]} __asm {mov esp,[esp+200h]} __asm {popad} __asm {popfd} \
    __asm {jmp dword ptr [original]} \
}

FORM_SITE(ControllerTarget, 0, controllerOriginal, controllerContinue)
FORM_SITE(WireTarget, 1, wireOriginal, wireContinue)
FORM_SITE(NoticeTarget, 2, noticeOriginal, noticeContinue)
FORM_SITE(LocalTarget, 3, localOriginal, localContinue)
FORM_SITE(RemoteTarget, 4, remoteOriginal, remoteContinue)
FORM_SITE(Rejected, 5, rejectOriginal, rejectOriginal)
#undef FORM_SITE
}

bool Enabled() { return enabled; }

Admission Queue(void* controller, bool automatic) {
    if (!enabled) return Admission::unmanaged;
    Actor actor;
    if (!ReadActor(Owner(controller), actor) || !actor.local) return Admission::unmanaged;
    const auto* routes = graph->eventRoutes(actor.root);
    if (!routes) return Admission::unmanaged;
    if (!Current(actor) || Lookup(actor).target) return Admission::refused;
    const ULONGLONG now = GetTickCount64();
    FormObservation observation;
    if (!ObserveActor(actor, now, observation)) return Admission::refused;
    const auto target = Selected(actor, observation, now, *routes, automatic);
    if (!target || !Record(target, 2)) return Admission::refused;
    return Save({actor, target, now}) ? Admission::queued : Admission::refused;
}

bool QueueScriptedTarget(void* controller, std::uint32_t targetUnitId) {
    if (!enabled || !controller || !targetUnitId) return false;
    Actor actor;
    if (!ReadActor(Owner(controller), actor) || !actor.local) return false;
    if (!Current(actor) || Lookup(actor).target) return false;
    if (!ADeclaredEdge(actor, targetUnitId) || !Record(targetUnitId, 2)) return false;
    return Save({actor, targetUnitId, GetTickCount64()});
}

void Cancel(void* controller) {
    auto* unit = Owner(controller);
    AcquireSRWLockExclusive(&stateLock);
    const auto found = transitions.find(unit);
    if (found != transitions.end() && found->second.actor.move == controller && !found->second.acknowledged)
        transitions.erase(found);
    ReleaseSRWLockExclusive(&stateLock);
}

std::uint32_t AcknowledgedTarget(std::uint8_t* unit) {
    if (!enabled) return 0;
    Actor actor;
    if (!ReadActor(unit, actor)) return 0;
    const auto transition = Lookup(actor);
    return transition.acknowledged && Current(actor) ? transition.target : 0;
}

bool HasDeclaredRoute(const std::uint8_t* unit, std::uint32_t from, std::uint32_t to) {
    if (!enabled || !graph || !unit || !from || !to || from == to) return false;
    __try {
        const auto begin = Read<std::uintptr_t>(unit, kDeckBegin);
        const auto end = Read<std::uintptr_t>(unit, kDeckEnd);
        const auto index = Read<std::int32_t>(unit, kDeckIndex);
        if (!begin || end <= begin || (end - begin) % kDeckEntrySize || index < 0 ||
            static_cast<std::size_t>(index) >= (end - begin) / kDeckEntrySize ||
            (end - begin) / kDeckEntrySize > 32) return false;
        const auto* deck = reinterpret_cast<const std::uint8_t*>(begin + index * kDeckEntrySize);
        const auto* rootRecord = Read<const std::uint8_t*>(deck, 0);
        if (!rootRecord) return false;
        const auto* routes = graph->eventRoutes(Read<std::uint32_t>(rootRecord, 0));
        if (!routes) return false;
        for (const auto& route : *routes) {
            if (route.from == from && route.to == to) return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void Commit(std::uint8_t* unit, std::uint32_t target) {
    if (!enabled || !target) return;
    Actor actor;
    if (!ReadActor(unit, actor) || actor.current != target) return;
    Forget(unit);
    api->Log(mod, SDGO_LOG_INFO, "unit form committed: root=%u target=%u object=%u",
             actor.root, target, actor.object);
}

void Forget(std::uint8_t* unit) {
    if (!enabled) return;
    AcquireSRWLockExclusive(&stateLock);
    transitions.erase(unit);
    observations.erase(unit);
    ReleaseSRWLockExclusive(&stateLock);
}

bool Attach(const SdgoApi* host, SdgoMod* instance, const unit_forms::GraphBindings& bindings,
            unit_form_chain::GridData data, unit_form_chain::GridFind find) {
    if (!host->host_base || !host->host_key || std::strcmp(host->host_key, "GOnline-54BE1568-00C97000") ||
        host->size < offsetof(SdgoApi, HookSite) + sizeof(host->HookSite) || !host->HookSite) return false;
    api = host;
    mod = instance;
    graph = &bindings;
    grid = data;
    findRecord = find;
    manager = reinterpret_cast<void**>(api->Symbol(mod, "game.unit_manager"));
    findObject = reinterpret_cast<NativeFind>(api->Symbol(mod, "um.find_object"));
    if (!manager || !findObject) return false;
    struct Site {
        const char* name; std::uint32_t rva; void* handler; void** original;
        std::uint32_t next; void** continuation;
    };
    const Site sites[] = {
        {"unit_catalog.form_controller_target", 0x2d8d2c, reinterpret_cast<void*>(&ControllerTarget),
            &controllerOriginal, 0x2d8d32, &controllerContinue},
        {"unit_catalog.form_wire_target", 0x2d8d9f, reinterpret_cast<void*>(&WireTarget),
            &wireOriginal, 0x2d8da5, &wireContinue},
        {"unit_catalog.form_notice_target", 0xcfefb, reinterpret_cast<void*>(&NoticeTarget),
            &noticeOriginal, 0xcff4c, &noticeContinue},
        {"unit_catalog.form_local_target", 0x2894de, reinterpret_cast<void*>(&LocalTarget),
            &localOriginal, 0x2894e6, &localContinue},
        {"unit_catalog.form_remote_target", 0x2dbc04, reinterpret_cast<void*>(&RemoteTarget),
            &remoteOriginal, 0x2dbc0a, &remoteContinue},
        {"unit_catalog.form_request_rejected", 0xc684d, reinterpret_cast<void*>(&Rejected),
            &rejectOriginal, 0, nullptr},
    };
    auto* base = const_cast<std::uint8_t*>(static_cast<const std::uint8_t*>(host->host_base));
    for (const auto& site : sites) {
        if (api->Symbol(mod, site.name) != base + site.rva) return false;
        if (site.continuation) *site.continuation = base + site.next;
    }
    if (api->Symbol(mod, "unit_catalog.form_send") != base + 0x2d8cc0 ||
        !api->HookCode(mod, "unit_catalog.form_send", reinterpret_cast<void*>(&Send),
                       reinterpret_cast<void**>(&originalSend))) return false;
    for (const auto& site : sites)
        if (!api->HookSite(mod, site.name, site.handler, site.original)) return false;
    enabled = true;
    return true;
}
}
