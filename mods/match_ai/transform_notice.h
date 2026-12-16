#pragma once
#include <cstdint>

namespace match_ai::transform {
struct LocalActor {
    bool registered=false,network=false,roomMaster=false,observer=false;
    bool localControl=false,remoteCopy=true,masterNpc=false,transforming=false;
    std::uint32_t pilot=0,object=0,livePilot=0,liveObject=0;
    std::uint32_t lifeState=0,hurtState=0,latchedTarget=0;
};

// NTF_TRANSFORM_UNIT (0x0A44) is 19 packed bytes. Its byte14 is copied to
// native Msg1D+18 by 0x004CFE00. A value 1 asks the receiver to enter D4.
// An already-running local transition consumes its confirmation through the
// native local combat-event receiver. Note that neither native receiver
// (0x0068667E / 0x006894EC) gates replay==0 confirmations on hurtState 3/4/6:
// letting a replay==0 reply fall through to the generic NPC receiver while
// in D4 makes D4::Release swap the form and D4::Entry send another request,
// producing a 100Hz transform loop. Meanwhile, a server-forced replay==1
// transition (hurtState != 6) or deferred 0x31C4 completion (Msg1D+19 != 0)
// must also use the local combat-event receiver so move+0x2C0 is armed before
// D4::Entry. Keep unrepresented server events, native respawn (hurtState 6),
// and every other receiver on the original path.
inline bool OwnsLocalTransformActor(const LocalActor& actor,std::uint32_t pilot) noexcept {
    return actor.registered&&actor.network&&actor.roomMaster&&
        !actor.observer&&actor.localControl&&!actor.remoteCopy&&actor.masterNpc&&
        actor.object&&actor.object==actor.liveObject&&actor.pilot==pilot&&
        actor.pilot==actor.livePilot&&(pilot&0x80000000u)&&actor.lifeState;
}

inline bool ReusesLocalTransform(const LocalActor& actor,std::uint32_t pilot,
        std::uint32_t target,std::uint8_t replay) noexcept {
    return replay<=1&&target&&OwnsLocalTransformActor(actor,pilot)&&
        (replay==0||(actor.hurtState!=3&&actor.hurtState!=4&&actor.hurtState!=6))&&
        actor.transforming&&actor.latchedTarget==target;
}

inline bool UsesLocalForcedTransform(const LocalActor& actor,std::uint32_t pilot,
        std::uint32_t target,std::uint8_t replay) noexcept {
    return replay==1&&target&&OwnsLocalTransformActor(actor,pilot)&&
        actor.hurtState!=6&&!ReusesLocalTransform(actor,pilot,target,replay);
}
} // namespace match_ai::transform
