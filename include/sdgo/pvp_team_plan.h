#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace sdgo::pvp_teams {
// Counts always describe additional AI pilots, relative to the host's final
// team. Callers supply the humans after native assignment or cooperative grouping.
constexpr int kFillSide=-1;
constexpr int kFillRoom=-2;
constexpr int kStorageSlots=12;
enum class Error { None, InvalidCapacity, MissingHost, InvalidCount, RoomFull, TeamFull, EmptyOpponent };
struct Request {int allies=kFillSide,enemies=kFillSide;};
struct Room {
    int capacity=8;
    int perTeamCapacity=8;
    uint8_t hostTeam=0;
    std::array<int,3> humans{},ai{};
};
struct Plan {
    Error error=Error::None;
    uint8_t allyTeam=0,enemyTeam=0;
    int allies=0,enemies=0;
};
// Room ownership is separate from the MVP and result. Inputs are actual room
// slot identities; the caller still performs the native ownership transaction.
inline uint32_t SelectHumanHost(uint32_t nativeCandidate,uint32_t previousHost,
                               const std::array<uint32_t,kStorageSlots>& slots) {
    const auto humanPresent=[&](uint32_t pilot) {
        return pilot && !(pilot&0x80000000u) && std::find(slots.begin(),slots.end(),pilot)!=slots.end();
    };
    if(humanPresent(nativeCandidate))return nativeCandidate;
    if(humanPresent(previousHost))return previousHost;
    for(const auto pilot:slots)if(humanPresent(pilot))return pilot;
    return 0;
}
inline Plan Resolve(Request request,const Room& room) {
    Plan plan;
    if(room.capacity<2 || room.capacity>kStorageSlots || room.perTeamCapacity<1 ||
       room.perTeamCapacity>kStorageSlots) {plan.error=Error::InvalidCapacity;return plan;}
    if(room.hostTeam!=1 && room.hostTeam!=2) {plan.error=Error::MissingHost;return plan;}
    plan.allyTeam=room.hostTeam;plan.enemyTeam=static_cast<uint8_t>(3-room.hostTeam);
    int present[3]{};
    for(int side=1;side<=2;++side) {
        if(room.humans[side]<0 || room.ai[side]<0) {plan.error=Error::InvalidCount;return plan;}
        present[side]=room.humans[side]+room.ai[side];
        if(present[side]>room.perTeamCapacity) {plan.error=Error::TeamFull;return plan;}
    }
    const int free=room.capacity-present[1]-present[2];
    if(free<0) {plan.error=Error::RoomFull;return plan;}
    if(room.humans[plan.allyTeam]<1) {plan.error=Error::MissingHost;return plan;}
    const auto valid=[](int value){return value>=kFillRoom && value<=kStorageSlots;};
    if(!valid(request.allies) || !valid(request.enemies)) {plan.error=Error::InvalidCount;return plan;}
    if(request.allies==kFillRoom && request.enemies==kFillRoom)
        request={kFillSide,kFillSide};
    const int allyPresent=present[plan.allyTeam],enemyPresent=present[plan.enemyTeam];
    const int allyTarget=(room.capacity+1)/2;
    const int enemyTarget=room.capacity/2;
    plan.allies=request.allies>=0 ? request.allies:0;
    plan.enemies=request.enemies>=0 ? request.enemies:0;
    if(plan.allies+plan.enemies>free) {plan.error=Error::RoomFull;return plan;}
    int vacancies=free-plan.allies-plan.enemies;
    while(vacancies>0) {
        const bool allyFill=request.allies==kFillSide && allyPresent+plan.allies<allyTarget;
        const bool enemyFill=request.enemies==kFillSide && enemyPresent+plan.enemies<enemyTarget;
        if(!allyFill && !enemyFill)break;
        if(allyFill && (!enemyFill || allyPresent+plan.allies<=enemyPresent+plan.enemies))++plan.allies;
        else ++plan.enemies;
        --vacancies;
    }
    if(request.allies==kFillRoom)plan.allies=free-plan.enemies;
    if(request.enemies==kFillRoom)plan.enemies=free-plan.allies;
    if(allyPresent+plan.allies>room.perTeamCapacity || enemyPresent+plan.enemies>room.perTeamCapacity) {
        plan.error=Error::TeamFull;return plan;
    }
    if(enemyPresent+plan.enemies==0 && (request.allies!=0 || request.enemies!=0))plan.error=Error::EmptyOpponent;
    return plan;
}

inline uint64_t Binomial(int n,int k) {
    if(k<0 || k>n)return 0;
    if(k>n-k)k=n-k;
    uint64_t result=1;
    for(int i=1;i<=k;++i)result=result*static_cast<uint64_t>(n-k+i)/static_cast<uint64_t>(i);
    return result;
}

template<typename DrawFn>
inline bool SampleRandomHumanTeams(Request request,int capacity,int perTeamCapacity,int humanCount,int hostIndex,
                                   DrawFn&& drawRandom,std::array<uint8_t,kStorageSlots>& outTeams) {
    outTeams.fill(0);
    if(capacity<2 || capacity>kStorageSlots || perTeamCapacity<1 || perTeamCapacity>kStorageSlots)return false;
    if(humanCount<1 || humanCount>capacity || hostIndex<0 || hostIndex>=humanCount)return false;
    const uint32_t maskCount=1u<<humanCount;
    std::array<uint64_t,1u<<kStorageSlots> weights{};
    uint64_t totalWeight=0;
    const bool balancedFill=request.allies==kFillSide && request.enemies==kFillSide;
    const int allyTarget=(capacity+1)/2;
    const int enemyTarget=capacity/2;
    for(uint32_t mask=0;mask<maskCount;++mask) {
        int humans[3]{};
        for(int i=0;i<humanCount;++i)++humans[((mask>>i)&1u)?2:1];
        const uint8_t hostTeam=((mask>>hostIndex)&1u)?uint8_t{2}:uint8_t{1};
        const Room room{capacity,perTeamCapacity,hostTeam,{0,humans[1],humans[2]},{}};
        const Plan plan=Resolve(request,room);
        if(plan.error!=Error::None)continue;
        if(balancedFill) {
            const int target1=hostTeam==1 ? allyTarget:enemyTarget;
            const int target2=hostTeam==2 ? allyTarget:enemyTarget;
            const int ai1=plan.allyTeam==1 ? plan.allies:plan.enemies;
            const int ai2=plan.allyTeam==2 ? plan.allies:plan.enemies;
            if(humans[1]+ai1!=target1 || humans[2]+ai2!=target2)continue;
        }
        const int budget=plan.allies+plan.enemies;
        const int ai1=plan.allyTeam==1 ? plan.allies:plan.enemies;
        const uint64_t weight=Binomial(budget,ai1);
        weights[mask]=weight;
        totalWeight+=weight;
    }
    if(totalWeight==0)return false;
    const uint64_t threshold=((~totalWeight)+1u)%totalWeight;
    uint64_t word=0;
    do {
        if(!drawRandom(word))return false;
    } while(word<threshold);
    uint64_t pick=word%totalWeight;
    for(uint32_t mask=0;mask<maskCount;++mask) {
        if(weights[mask]==0)continue;
        if(pick<weights[mask]) {
            for(int i=0;i<humanCount;++i)outTeams[i]=((mask>>i)&1u)?uint8_t{2}:uint8_t{1};
            return true;
        }
        pick-=weights[mask];
    }
    return false;
}
} // namespace sdgo::pvp_teams
