#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <new>
#include <windows.h>

static unsigned memoryQueries=0;
static SIZE_T WINAPI CountedVirtualQuery(LPCVOID address,PMEMORY_BASIC_INFORMATION info,SIZE_T size) {
    ++memoryQueries;return ::VirtualQuery(address,info,size);
}
#define VirtualQuery CountedVirtualQuery

#include "../mods/battle_ai/native_capabilities.h"
#include "../mods/battle_ai/difficulty.h"
#include "../mods/battle_ai/native_defence.h"
#include "../mods/battle_ai/native_protection.h"
#include "../mods/battle_ai/native_form_switch.h"
#undef VirtualQuery

namespace {

int failures = 0;

void Check(bool condition, const char* label) {
    std::printf("%s %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition) ++failures;
}

template <typename T>
void Put(std::uint8_t* base, std::size_t offset, T value) {
    std::memcpy(base + offset, &value, sizeof(value));
}

void PutPointer(std::uint8_t* base, std::size_t offset, std::uint8_t* value) {
    Put(base, offset, static_cast<std::uint32_t>(
        reinterpret_cast<std::uintptr_t>(value)));
}

void EncodeProtectedFloat(std::uint8_t* unit, std::size_t permutationOffset,
                          std::size_t storageOffset, std::size_t keyOffset,
                          float value) {
    constexpr std::uint8_t indices[4] = {15, 2, 11, 7};
    constexpr std::uint8_t key = 0xA6;
    std::uint8_t raw[4]{};
    std::memcpy(raw, &value, sizeof(raw));
    for (unsigned i = 0; i < 16; ++i)
        unit[storageOffset + i] = static_cast<std::uint8_t>(0x30 + i);
    for (unsigned i = 0; i < 4; ++i) {
        unit[permutationOffset + i] = indices[i];
        unit[storageOffset + indices[i]] = raw[i] ^ key;
    }
    unit[keyOffset] = key;
}

struct Fixture {
    std::uint8_t unit[0x3300]{};
    std::uint8_t definition[0x300]{};
    std::uint8_t fsm[0xC50]{};
    std::uint8_t weapons[3][0x700]{};
    std::uint8_t parked[0x300]{},movement[0x300]{},secondary[0x100]{},otherWeapon[0x700]{};

    void PrepareOtherForm() {
        PutPointer(unit,0xAB0,parked);PutPointer(unit,0x9C8,movement);
        PutPointer(movement,0x21C,unit);PutPointer(movement,0x224,fsm);
        PutPointer(movement,0x220,secondary);PutPointer(unit,0x9D4,secondary);
        PutPointer(secondary,4,secondary+0x20);fsm[0xB38]=1;
        PutPointer(movement,4,movement+0x20);
        Put(definition,0x13C,std::uint32_t(20002));
        Put(parked,0,std::uint32_t(20002));parked[0x140]=3;parked[0x247]=1;
        Put(parked,0x249,std::uint32_t(52001));
        std::memcpy(otherWeapon,weapons[1],sizeof(otherWeapon));Put(otherWeapon,0,std::uint32_t(52001));
        Put(fsm,0x56C,std::int16_t(3));PutPointer(fsm,0x56C+0xC,otherWeapon);
        Put(unit,0x38,std::int32_t(1000));Put(unit,0x3C,std::int32_t(1000));
    }

    Fixture() {
        PutPointer(unit, 0x9C4, definition);
        PutPointer(unit, 0x9CC, fsm);
        Put(definition, 0x000, std::uint32_t{10001});
        definition[0x247] = 3;
        definition[0x248] = 1;

        for (int slot = 0; slot < 3; ++slot) {
            const std::uint32_t id = static_cast<std::uint32_t>(41001 + slot);
            Put(definition, 0x249 + slot * 4, id);
            Put(weapons[slot], 0x00, id);
            weapons[slot][0x69] = 1;
            weapons[slot][0x6A] = slot == 0 ? 1 : (slot == 1 ? 2 : 3);
            weapons[slot][0x6B] = slot == 0 ? 1 : (slot == 1 ? 3 : 2);
            Put(weapons[slot], 0x6C, std::int32_t{1000 + slot * 100});
            Put(weapons[slot], 0x70,
                static_cast<std::int16_t>(slot == 2 ? 20 : 0));
            Put(weapons[slot], 0x72,
                static_cast<std::uint32_t>(slot == 0 ? 800 : 2800));
            Put(weapons[slot], 0x7C,
                static_cast<std::int16_t>(slot == 0 ? 0 : 10));
            Put(weapons[slot], 0x82,
                static_cast<std::int16_t>(slot == 2 ? 6 : 30));
            weapons[slot][0x8F] = 1;

            for (std::size_t bank : {std::size_t{0x24C}, std::size_t{0x56C}}) {
                const std::size_t state = bank + slot * 0xC8;
                Put(fsm, state, std::int16_t{10});
                Put(fsm, state + 8, std::int16_t{0});
                PutPointer(fsm, state + 0x0C, weapons[slot]);
            }
        }

        Put(fsm, 0x240, std::int32_t{0});
        PutPointer(fsm, 0x248, weapons[0]);
        Put(fsm, 0x004, static_cast<std::uint32_t>(
            reinterpret_cast<std::uintptr_t>(fsm + 0x20)));
        Put(unit, 0xCF0, std::int32_t{5});
        EncodeProtectedFloat(unit, 0xBCC, 0xBD0, 0xBE0, 120.0f);
        EncodeProtectedFloat(unit, 0xBE1, 0xBE5, 0xBF5, 60.0f);
    }
};

}  // namespace

int main() {
    static_assert(sizeof(void*) == 4, "GOnline capability fixture is Win32");
    auto stateRegion=VirtualAlloc(nullptr,sizeof(Fixture),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    Check(stateRegion!=nullptr,"state query fixture allocates one stable private region");
    if(stateRegion) {
        auto& forms=*new(stateRegion) Fixture;forms.PrepareOtherForm();
        memoryQueries=0;
        Check(!battle_ai::native::TransformOwnsMotor(forms.unit)&&memoryQueries==1,
              "standalone motor ownership reads validate their shared memory region once");
        memoryQueries=0;
        Check(battle_ai::native::ReadFormTransition(forms.unit).allowed&&memoryQueries==1,
              "standalone form admission validates its shared memory region once");
        memoryQueries=0;
        const bool inputAllowed=battle_ai::native::TransformInputAllowed(forms.movement,forms.fsm);
        // VirtualQuery describes the requested page and following pages. This
        // reader visits movement, then the two lower attack-controller pages.
        Check(inputAllowed&&memoryQueries==3,
              "standalone transform input reads validate each newly reached page range once");
        memoryQueries=0;
        const auto protection=battle_ai::native::ReadDamageProtection(forms.unit);
        Check(protection.known&&!protection.active&&memoryQueries==1,
              "standalone damage protection reads validate their shared memory region once");
        Check(battle_ai::native::detail::g_readableRegionCache==nullptr,
              "pure state readers restore their standalone memory scope");
        Put(forms.unit,0x9D8,std::uint32_t(2));
        Check(battle_ai::native::ReadDamageProtection(forms.unit).active,
              "later state reads observe protection changes without retaining snapshot values");
        battle_ai::native::detail::ReadableRegionCache parent{};
        {
            battle_ai::native::detail::ScopedReadableRegionCache scope(parent);
            Check(battle_ai::native::detail::Readable(forms.unit,sizeof(forms.unit)),
                  "caller validates the native state region before nested reads");
            memoryQueries=0;
            battle_ai::native::TransformOwnsMotor(forms.unit);
            battle_ai::native::ReadFormTransition(forms.unit);
            battle_ai::native::TransformInputAllowed(forms.movement,forms.fsm);
            battle_ai::native::ReadDamageProtection(forms.unit);
            Check(memoryQueries==0&&battle_ai::native::detail::g_readableRegionCache==&parent,
                  "nested pure state readers reuse and restore the caller memory scope");
        }
        DWORD prior=0;
        const bool inaccessible=VirtualProtect(stateRegion,sizeof(Fixture),PAGE_NOACCESS,&prior)!=0;
        Check(inaccessible&&!battle_ai::native::ReadFormTransition(forms.unit).known&&
                  !battle_ai::native::ReadDamageProtection(forms.unit).known,
              "standalone state readers revalidate page access on the next call");
        DWORD ignored=0;
        if(inaccessible)VirtualProtect(stateRegion,sizeof(Fixture),prior,&ignored);
        forms.~Fixture();VirtualFree(stateRegion,0,MEM_RELEASE);
    }
    {
        Fixture forms;forms.PrepareOtherForm();
        std::uint8_t unitBefore[sizeof(forms.unit)],fsmBefore[sizeof(forms.fsm)];
        std::memcpy(unitBefore,forms.unit,sizeof(unitBefore));std::memcpy(fsmBefore,forms.fsm,sizeof(fsmBefore));
        battle_ai::native::Capabilities current{},other{};
        Check(battle_ai::native::ReadCapabilities(forms.unit,current)&&current.weapons[0].kind==battle_ai::native::WeaponKind::Melee&&
              battle_ai::native::ReadOtherFormCapabilities(forms.unit,other)&&other.unitId==20002&&other.alternate&&
              other.selectedSlot==-1&&other.weapons[0].kind==battle_ai::native::WeaponKind::Hitscan&&other.weapons[0].ammoReady,
              "inactive form reads its own ranged weapon and real bank ammunition independently of the current melee slot");
        Check(std::memcmp(unitBefore,forms.unit,sizeof(unitBefore))==0&&std::memcmp(fsmBefore,forms.fsm,sizeof(fsmBefore))==0,
              "previewing another form never changes a live definition, form flag, binding or ammunition");
        Put(forms.fsm,0x56C,std::int16_t(0));
        Check(battle_ai::native::ReadOtherFormCapabilities(forms.unit,other)&&!other.weapons[0].ammoReady,
              "an empty inactive bank is observed empty instead of inventing a reload");
        auto transition=battle_ai::native::ReadFormTransition(forms.unit);
        Check(transition.known&&transition.available&&transition.allowed&&!transition.busy,
              "native unconditional transformation is available through a real parked peer definition");
        forms.definition[0x140]=3;
        Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,
              "a current automatic-only form cannot invent a physical return request");
        forms.definition[0x140]=0;Put(forms.definition,0x13C,std::uint32_t(0));
        Check(!battle_ai::native::ReadFormTransition(forms.unit).available&&
              !battle_ai::native::ReadOtherFormCapabilities(forms.unit,other),
              "a one-way target with no outgoing edge cannot return merely because its parked base form exists");
        Put(forms.definition,0x13C,std::uint32_t(20002));forms.fsm[0xB38]=0;
        Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,
              "the original attack-controller cancel window is required before transforming");
        forms.fsm[0xB38]=1;forms.unit[0xDCD]=1;
        Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,
              "a held ordinary attack obeys the original physical R input gate");
        forms.unit[0xDCD]=0;
        for(const auto offset:{0x34u,0x5Cu}) {
            PutPointer(forms.secondary,8,forms.secondary+offset);
            Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,
                  "a queued native secondary control state blocks a transform before respawn recovery commits");
        }
        Put(forms.secondary,8,std::uint32_t(0));
        for(const auto offset:{0x34u,0x98u,0xC0u,0x48u,0x5Cu}) {
            PutPointer(forms.fsm,8,forms.fsm+offset);
            Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,
                  "a queued native attack action preserves its transformation admission restriction");
        }
        PutPointer(forms.fsm,4,forms.fsm+0x5C);PutPointer(forms.fsm,8,forms.fsm+0x20);
        Check(battle_ai::native::ReadFormTransition(forms.unit).allowed,
              "input admission follows native pending-state precedence without rewriting action ownership");
        PutPointer(forms.fsm,4,forms.fsm+0x20);Put(forms.fsm,8,std::uint32_t(0));
        for(const auto offset:{0xFCu,0x110u}) {
            PutPointer(forms.movement,8,forms.movement+offset);
            Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,
                  "queued native hurt and get-up movement blocks a transformation request");
        }
        Put(forms.movement,8,std::uint32_t(0));
        Put(forms.unit,0x9D8,std::uint32_t(6));
        Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,
              "native respawn state blocks a transformation even when movement is briefly Neutral");
        Put(forms.unit,0x9D8,std::uint32_t(1));
        Check(battle_ai::native::ReadFormTransition(forms.unit).allowed,
              "the original respawn-to-normal receipt restores transformation admission without a timer fallback");
        PutPointer(forms.movement,8,forms.movement+0xD4);
        Check(battle_ai::native::TransformOwnsMotor(forms.unit)&&!battle_ai::native::ReadFormTransition(forms.unit).allowed,
              "a queued native transformation owns the motor before its Entry runs");
        Put(forms.movement,8,std::uint32_t(0));forms.parked[0x140]=1;
        Put(forms.unit,0x38,std::int32_t(400));
        Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,"native low-health transformation rejects the exact forty-percent boundary");
        Put(forms.unit,0x38,std::int32_t(399));
        Check(battle_ai::native::ReadFormTransition(forms.unit).allowed,"native low-health transformation admits a genuine value below forty percent");
        forms.parked[0x140]=2;
        Check(battle_ai::native::ReadFormTransition(forms.unit).allowed,"native standard-bank full-ammo transformation uses the third weapon counter");
        Put(forms.fsm,0x24C+2*0xC8,std::int16_t(3));forms.parked[0x140]=4;
        Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,"native ammo-count transformation rejects three rounds");
        Put(forms.fsm,0x24C+2*0xC8,std::int16_t(4));
        Check(battle_ai::native::ReadFormTransition(forms.unit).allowed,"native ammo-count transformation admits more than three rounds");
        forms.parked[0x140]=5;
        Check(battle_ai::native::ReadFormTransition(forms.unit).allowed,"native alternate-bank full-ammo restriction reads the independent bank");
        forms.parked[0x140]=6;Put(forms.fsm,0x56C+2*0xC8,std::int16_t(3));
        Check(!battle_ai::native::ReadFormTransition(forms.unit).allowed,"native alternate ammo-count restriction is preserved");
        Put(forms.fsm,0x56C+2*0xC8,std::int16_t(4));
        Check(battle_ai::native::ReadFormTransition(forms.unit).allowed,"native alternate ammo-count restriction admits its actual counter");
        Put(forms.parked,0,std::uint32_t(99999));
        Check(!battle_ai::native::ReadOtherFormCapabilities(forms.unit,other)&&!battle_ai::native::ReadFormTransition(forms.unit).available,
              "an unrelated parked definition cannot be used as a transform destination");
    }
    auto page = static_cast<std::uint8_t*>(
        VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Check(page != nullptr, "readable-region cache fixture allocates one private page");
    if (page) {
        battle_ai::native::detail::ReadableRegionCache cache{};
        DWORD oldProtect = 0;
        bool protectedPage = false;
        {
            battle_ai::native::detail::ScopedReadableRegionCache scope(cache);
            Check(battle_ai::native::detail::Readable(page, 16) &&
                      battle_ai::native::detail::Readable(page + 32, 16) &&
                      cache.virtualQueryCount == 1,
                  "one capability snapshot reuses its readable VirtualQuery region");
            protectedPage =
                VirtualProtect(page, 4096, PAGE_NOACCESS, &oldProtect) != 0;
            std::uint32_t value = 0;
            Check(protectedPage &&
                      battle_ai::native::detail::Readable(page, 16) &&
                      !battle_ai::native::detail::Copy(page, &value, sizeof(value)),
                  "cached region never bypasses the per-copy SEH guard");
        }
        Check(protectedPage &&
                  !battle_ai::native::detail::Readable(page, 16),
              "readable-region cache is discarded when the snapshot ends");
        DWORD ignored = 0;
        if (protectedPage)
            VirtualProtect(page, 4096, oldProtect, &ignored);
        VirtualFree(page, 0, MEM_RELEASE);
    }
    Fixture fixture;
    Check(battle_ai::RoomDifficulty(L"!ai")==-1&&battle_ai::RoomDifficulty(L"usual room")==-1,
          "unmarked room defers to the Medium default");
    Check(battle_ai::RoomDifficulty(L"!ai hard")==2&&battle_ai::RoomDifficulty(L"!AI3 Easy")==0,
          "room command accepts full difficulty names and existing bot counts");
    Check(battle_ai::RoomDifficulty(L"!ai e3 a1 medium")==1&&battle_ai::RoomDifficulty(L"!ai lv4 hard")==2,
          "difficulty remains separate from NPC pool level and team counts");
    Check(battle_ai::RoomDifficulty(L"!aimer hard")==-1&&battle_ai::RoomDifficulty(L"!ai harder")==-1,
          "partial command and partial difficulty tokens are rejected");
    battle_ai::native::Capabilities capabilities{};
    Put(fixture.unit,0x2B70,500.0f);Put(fixture.unit,0x2B74,500.0f);
    Put(fixture.definition,0x145,std::int32_t{500});fixture.definition[0x149]=1;fixture.definition[0x14E]=4;
    auto shield=battle_ai::native::ReadShield(fixture.unit);
    Check(battle_ai::native::ShieldCovers(shield,2)&&!battle_ai::native::ShieldCovers(shield,1),
          "live native back-shield mode is rear coverage, not an invented front shield");
    Put(fixture.unit,0x2B70,0.0f);shield=battle_ai::native::ReadShield(fixture.unit);
    Check(shield.known&&!shield.intact&&!battle_ai::native::ShieldCovers(shield,2),
          "zero shield HP removes rear shield protection immediately");
    Put(fixture.unit,0x2B70,500.0f);fixture.definition[0x14E]=6;
    Check(battle_ai::native::ShieldCovers(battle_ai::native::ReadShield(fixture.unit),1),
          "active weapon/form coverage is read afresh instead of cached by machine ID");
    fixture.definition[0x14E]=9;
    Check(!battle_ai::native::ReadShield(fixture.unit).known,"unknown shield coverage is rejected");
    fixture.definition[0x14E]=0;

    Check(battle_ai::native::ReadCapabilities(fixture.unit, capabilities),
          "reads a complete standard-bank capability snapshot");
    Check(!capabilities.alternate && capabilities.selectedSlot == 0,
          "selected weapon slot is native zero-based");
    PutPointer(fixture.fsm,4,fixture.fsm+0x5C);
    PutPointer(fixture.fsm,8,fixture.fsm+0x20);
    Check(battle_ai::native::ReadCapabilities(fixture.unit,capabilities)&&capabilities.meleeBusy&&
          !battle_ai::native::detail::Neutral(fixture.fsm),
          "pending neutral never hides an actual active melee state");
    PutPointer(fixture.fsm,4,fixture.fsm+0x20);
    PutPointer(fixture.fsm,8,fixture.fsm+0x48);
    Check(battle_ai::native::ReadCapabilities(fixture.unit,capabilities)&&capabilities.meleeBusy&&
          !battle_ai::native::detail::Neutral(fixture.fsm),
          "pending knife tracking is busy even before native Entry");
    Put(fixture.fsm,8,std::uint32_t{0});
    Check(battle_ai::native::detail::Neutral(fixture.fsm),"actual neutral with empty pending queue admits a new action");
    Check(std::fabs(capabilities.boostFraction - 0.5f) < 0.0001f,
          "boost decoder uses the full sixteen-byte protected storage");
    Check(capabilities.weapons[0].valid &&
              capabilities.weapons[0].ammoReady &&
              capabilities.weapons[0].ordinary &&
              capabilities.weapons[0].attackStyle == 1 &&
              capabilities.weapons[0].rangeType == 1 &&
              capabilities.weapons[0].kind ==
                  battle_ai::native::WeaponKind::Melee,
          "zero-ammo ordinary melee retains its native style and range type");
    Check(capabilities.weapons[1].kind ==
              battle_ai::native::WeaponKind::Hitscan,
          "zero-speed unscripted ranged weapon is immediate");
    Check(std::fabs(capabilities.weapons[2].cycleMs - 100.0f) < 0.001f &&
              std::fabs(capabilities.weapons[2].projectileSpeed - 1500.0f) <
                  0.001f,
          "cooldown and exact default projectile speed use sixty-Hz units");

    fixture.unit[0xE34] = 1;
    Put(fixture.fsm, 0x56C + 0xC8, std::int16_t{0});
    Put(fixture.fsm, 0x240, std::int32_t{1});
    PutPointer(fixture.fsm, 0x248, fixture.weapons[1]);
    Check(battle_ai::native::ReadCapabilities(fixture.unit, capabilities) &&
              capabilities.alternate &&
              !capabilities.weapons[1].ammoReady,
          "alternate bank supplies its own live ammo and readiness");

    fixture.unit[0xE34] = 0;
    Put(fixture.fsm, 0x240, std::int32_t{1});
    PutPointer(fixture.fsm, 0x248, fixture.weapons[0]);
    Check(!battle_ai::native::ReadCapabilities(fixture.unit, capabilities),
          "queued weapon change is rejected until native binding commits");
    PutPointer(fixture.fsm, 0x248, fixture.weapons[1]);
    Check(battle_ai::native::ReadCapabilities(fixture.unit, capabilities),
          "committed selected record is accepted");

    Put(fixture.weapons[2], 0x621, std::uint16_t{'X'});
    Check(battle_ai::native::ReadCapabilities(fixture.unit, capabilities) &&
              capabilities.weapons[2].kind ==
                  battle_ai::native::WeaponKind::Projectile &&
              capabilities.weapons[2].projectileSpeed == 0.0f,
          "scripted projectile stays usable without guessed lead speed");

    Put(fixture.weapons[2], 0x621, std::uint16_t{0});
    fixture.weapons[2][0x6A] = 4;
    Check(battle_ai::native::ReadCapabilities(fixture.unit, capabilities) &&
              capabilities.weapons[2].valid &&
              capabilities.weapons[2].ordinary &&
              capabilities.weapons[2].attackStyle == 1 &&
              capabilities.weapons[2].rangeType == 4 &&
              capabilities.weapons[2].kind ==
                  battle_ai::native::WeaponKind::Other,
          "ordinary funnel remains a valid opaque native weapon");

    Put(fixture.unit, 0xE34, std::uint8_t{0});
    Put(fixture.fsm, 0x240, std::int32_t{0});
    PutPointer(fixture.fsm, 0x248, fixture.weapons[0]);
    Put(fixture.weapons[0], 0x7A, std::uint8_t{0});
    Put(fixture.weapons[0], 0x94, 0.0f);
    Put(fixture.weapons[0], 0x98, 0.0f);
    Put(fixture.weapons[0], 0x9C, 0.0f);
    Put(fixture.weapons[0], 0x459, std::uint16_t{0});
    Put(fixture.weapons[0], 0x495, std::uint16_t{0});
    Check(battle_ai::native::ReadCapabilities(fixture.unit, capabilities) &&
              capabilities.weapons[0].hasTrackingDash &&
              std::fabs(capabilities.weapons[0].range - 800.0f) < 0.01f &&
              capabilities.weapons[0].strikeRange > 120.0f &&
              capabilities.weapons[0].strikeRange < 250.0f,
          "tracking melee preserves dash approach range while exposing local sphere strikeRange");
    Put(fixture.weapons[0], 0x7A, std::uint8_t{1});
    Put(fixture.weapons[0], 0x94, 60.0f);
    Put(fixture.weapons[0], 0x9C, 90.0f);
    Check(battle_ai::native::ReadCapabilities(fixture.unit, capabilities) &&
              !capabilities.weapons[0].hasTrackingDash &&
              std::fabs(capabilities.weapons[0].strikeRange - 205.0f) < 0.01f &&
              std::fabs(capabilities.weapons[0].range - 205.0f) < 0.01f,
          "no-tracking melee clamps weapon range to computed sphere reach");
    Put(fixture.weapons[0], 0x495, std::uint16_t{'W'});
    Check(battle_ai::native::ReadCapabilities(fixture.unit, capabilities) &&
              std::fabs(capabilities.weapons[0].range - 800.0f) < 0.01f &&
              std::fabs(capabilities.weapons[0].strikeRange - 800.0f) < 0.01f,
          "whip or bone-hitbox melee keeps its configured extended weapon range");
    Put(fixture.weapons[0], 0x495, std::uint16_t{0});
    Put(fixture.weapons[0], 0x7A, std::uint8_t{0});

    Fixture mapSpecial;
    for(std::size_t state:{std::size_t(0xE8),std::size_t(0xFC)})
        for(std::size_t field:{std::size_t(4),std::size_t(8)}) {
            PutPointer(mapSpecial.fsm,4,mapSpecial.fsm+0x20);Put(mapSpecial.fsm,8,std::uint32_t(0));
            PutPointer(mapSpecial.fsm,field,mapSpecial.fsm+state);
            Check(battle_ai::native::ReadCapabilities(mapSpecial.unit,capabilities)&&capabilities.specialBusy,
                  "native current/pending map-weapon strike and combo retain special ownership");
        }
    PutPointer(mapSpecial.fsm,4,mapSpecial.fsm+0x48);Put(mapSpecial.fsm,8,std::uint32_t(0));
    Check(battle_ai::native::ReadCapabilities(mapSpecial.unit,capabilities)&&!capabilities.specialBusy,
          "ordinary melee tracking is not relabeled as a committed special");
    Fixture protection;
    std::uint8_t movement[0x200]{};
    PutPointer(protection.unit,0x9C8,movement);Put(protection.unit,0x9D8,std::uint32_t{1});
    PutPointer(movement,4,movement+0xE8);
    auto damage=battle_ai::native::ReadDamageProtection(protection.unit);
    Check(damage.known&&!damage.active,"ordinary native Hurt remains damageable for combos");
    Put(protection.unit,0x9D8,std::uint32_t{2});PutPointer(movement,4,movement+0x20);
    damage=battle_ai::native::ReadDamageProtection(protection.unit);
    Check(damage.known&&damage.active,"authoritative knockdown remains protected after the local movement animation ends");
    Put(protection.unit,0x9D8,std::uint32_t{1});
    for(std::size_t stateOffset:{std::size_t(0xFC),std::size_t(0x110)}) for(std::size_t pointerOffset:{std::size_t(4),std::size_t(8)}) {
        PutPointer(movement,4,movement+0x20);Put(movement,8,std::uint32_t{0});PutPointer(movement,pointerOffset,movement+stateOffset);
        damage=battle_ai::native::ReadDamageProtection(protection.unit);
        Check(damage.known&&damage.active,"actual and pending knockdown/get-up states are protected at synchronization edges");
    }
    PutPointer(movement,4,movement+0x20);Put(movement,8,std::uint32_t{0});protection.unit[0xEB4]=1;
    Check(battle_ai::native::ReadDamageProtection(protection.unit).active,"native invul flag protects the target independently of hit-stun");
    protection.unit[0xEB4]=0;
    damage=battle_ai::native::ReadDamageProtection(protection.unit);
    Check(damage.known&&!damage.active,"protection expires on the first fully cleared native observation");
    PutPointer(protection.unit,0x9C8,reinterpret_cast<std::uint8_t*>(1));Put(protection.unit,0x9D8,std::uint32_t{2});
    damage=battle_ai::native::ReadDamageProtection(protection.unit);
    Check(damage.known&&damage.active,"unreadable movement data cannot erase authoritative knockdown protection");
    Put(protection.unit,0x9D8,std::uint32_t{1});
    Check(!battle_ai::native::ReadDamageProtection(protection.unit).known,"unknown movement protection fails without unsafe reads");
    std::printf("CAPABILITY CHECKS %s\n", failures ? "FAILED" : "PASSED");
    return failures ? 1 : 0;
}
