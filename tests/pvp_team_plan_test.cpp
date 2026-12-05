#include "sdgo/pvp_team_plan.h"
#include <cstdio>
using namespace sdgo::pvp_teams;
int failures=0;
void Check(bool value,const char* label) {if(!value){++failures;std::printf("FAIL %s\n",label);}}
int main() {
    std::array<uint32_t,kStorageSlots> slots{};
    slots[0]=31;slots[6]=0x80000001u;
    Check(SelectHumanHost(0x80000001u,31,slots)==31,
          "an AI MVP cannot replace the sole human room host");
    slots[0]=0;slots[11]=31;slots[1]=32;
    Check(SelectHumanHost(0x80000001u,31,slots)==31,
          "AI winner retains the previous human regardless of storage slot");
    Check(SelectHumanHost(32,31,slots)==32,
          "ordinary native transfer to an existing human keeps its original behavior");
    slots[11]=0;
    Check(SelectHumanHost(0x80000001u,31,slots)==32,
          "departed previous host falls back to a real remaining human");
    Check(SelectHumanHost(999,0x80000001u,slots)==32,
          "absent candidates and AI identities are not eligible for ownership");
    slots[1]=0;
    Check(SelectHumanHost(0x80000001u,31,slots)==0,
          "no humans means no invented or AI replacement host");
    for(int position=0;position<kStorageSlots;++position) {
        slots.fill(0x80000001u);slots[position]=31;
        Check(SelectHumanHost(0x80000001u,0,slots)==31,
              "every native room storage position can retain the real human host");
    }
    Room room;room.hostTeam=1;room.humans[1]=1;
    auto plan=Resolve({0,kFillRoom},room);
    Check(plan.error==Error::None && plan.allies==0 && plan.enemies==7,"one host versus seven AI within eight total slots");
    room.humans[1]=3;plan=Resolve({0,kFillRoom},room);
    Check(plan.error==Error::None && plan.enemies==5,"three manually allied humans versus five AI");
    room.humans[1]=4;plan=Resolve({0,kFillRoom},room);
    Check(plan.enemies==4 && !plan.allies,"four manually allied humans versus four AI");
    room.hostTeam=2;room.humans={0,0,3};plan=Resolve({0,5},room);
    Check(plan.error==Error::None && plan.allyTeam==2 && plan.enemyTeam==1 && plan.enemies==5,"host can choose either native side");
    room.humans={0,1,2};plan=Resolve({1,4},room);
    Check(plan.error==Error::None && plan.allies==1 && plan.enemies==4,"exact AI counts remain asymmetric with humans on both sides");
    Check(Resolve({2,4},room).error==Error::RoomFull,"oversubscribed exact counts are rejected, never silently clamped");
    room.hostTeam=1;room.humans={0,6,0};plan=Resolve({},room);
    Check(plan.error==Error::None && !plan.allies && plan.enemies==2,"automatic fill preserves an existing six-human team rather than demanding a balanced layout");
    room.hostTeam=0;Check(Resolve({},room).error==Error::MissingHost,"missing host cannot use a majority-team fallback");
    room.hostTeam=2;room.perTeamCapacity=6;
    Check(Resolve({0,kFillRoom},Room{8,6,1,{0,1,0},{}}).error==Error::TeamFull,"native side limit is explicit rather than hidden clipping");
    for(int capacity=2;capacity<=12;++capacity)for(int first=0;first<=capacity;++first)
      for(int second=0;first+second<=capacity;++second)for(uint8_t host:{uint8_t{1},uint8_t{2}}) {
        Room input{capacity,capacity,host,{0,first,second},{}};
        if(!input.humans[host])continue;
        for(int allies=0;allies<=capacity;++allies)for(int enemies=0;enemies<=capacity;++enemies) {
          auto result=Resolve({allies,enemies},input);
          if(result.error==Error::None)Check(result.allies==allies && result.enemies==enemies &&
             first+second+allies+enemies<=capacity,"every admitted exact plan preserves its counts and room capacity");
          else if(allies+enemies<=capacity-first-second && (input.humans[3-host]+enemies>0 || !allies))
             Check(false,"feasible exact native teams are not rejected");
        }
        auto fill=Resolve({0,kFillRoom},input);
        Check(fill.error==Error::None || (first+second==capacity && input.humans[3-host]==0),"enemy-only fill accepts all available native room places");
        if(fill.error==Error::None)Check(fill.allies==0 && fill.enemies==capacity-first-second,"enemy fill never adds an unwanted ally");
        const auto both=Resolve({},input);
        if(first+second<capacity || input.humans[3-host]>0)
            Check(both.error==Error::None && first+second+both.allies+both.enemies==capacity,
                "automatic room fill uses all vacancies even when humans chose an uneven layout");
      }
    const std::pair<int, int> uniformCases[] = {{1, 70}, {2, 70}, {3, 70}, {4, 70}, {5, 70}, {8, 70}};
    for (const auto& [humanCount, expectedTotal] : uniformCases) {
        std::array<int, 200> hostGroupCounts{}; // key = hostTeamCount (humans on host's side)
        int balanced4v4Masks = 0;
        std::array<bool, 256> seenMasks{};
        for (uint64_t idx = 0; idx < static_cast<uint64_t>(expectedTotal); ++idx) {
            const uint64_t threshold = ((~static_cast<uint64_t>(expectedTotal)) + 1u) % static_cast<uint64_t>(expectedTotal);
            std::array<uint8_t, kStorageSlots> out{};
            int draws = 0;
            const bool ok = SampleRandomHumanTeams(
                {kFillSide, kFillSide}, 8, 8, humanCount, 0,
                [&](uint64_t& word) {
                    if (draws++ == 0 && threshold > 0) { word = threshold - 1; return true; }
                    word = threshold + idx;
                    return true;
                },
                out);
            Check(ok, "SampleRandomHumanTeams must succeed for valid balanced random fill");
            int onHostSide = 0;
            uint32_t mask = 0;
            for (int i = 0; i < humanCount; ++i) {
                if (out[i] == out[0]) ++onHostSide;
                if (out[i] == 2) mask |= (1u << i);
            }
            ++hostGroupCounts[onHostSide];
            if (humanCount == 8 && onHostSide == 4) {
                if (!seenMasks[mask]) ++balanced4v4Masks;
                seenMasks[mask] = true;
            }
        }
        if (humanCount == 1) Check(hostGroupCounts[1] == 70, "H=1 sums to 70 (35 team1 + 35 team2)");
        if (humanCount == 2) Check(hostGroupCounts[2] == 30 && hostGroupCounts[1] == 40, "H=2 yields 30 together / 40 split");
        if (humanCount == 3) Check(hostGroupCounts[1] == 20 && hostGroupCounts[2] == 40 && hostGroupCounts[3] == 10,
                                   "H=3 yields exact 20 solo / 40 pair / 10 all-together");
        if (humanCount == 8) Check(hostGroupCounts[4] == 70 && balanced4v4Masks == 70,
                                   "H=8 yields exact 1/70 across all 70 balanced 4v4 masks");
    }
    {
        std::array<uint8_t, kStorageSlots> out{};
        int t1 = 0, t2 = 0;
        for (uint64_t idx = 0; idx < 70; ++idx) {
            const uint64_t threshold = ((~uint64_t{70}) + 1u) % 70u;
            Check(SampleRandomHumanTeams({kFillSide, kFillSide}, 8, 8, 1, 0,
                                         [&](uint64_t& w) { w = threshold + idx; return true; }, out),
                  "H=1 sampling succeeds");
            if (out[0] == 1) ++t1; else ++t2;
        }
        Check(t1 == 35 && t2 == 35, "H=1 exact 35/70 team 1 and 35/70 team 2");
        Check(!SampleRandomHumanTeams({kFillSide, kFillSide}, 8, 8, 9, 0, [](uint64_t&) { return true; }, out),
              "humanCount exceeding capacity is rejected");
    }
    std::printf("Native AI population policy: %d failures\n",failures);return failures?1:0;
}
