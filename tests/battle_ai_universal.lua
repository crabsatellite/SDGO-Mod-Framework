-- Capability-controller scenarios in real Lua 5.0. No game service or account.
local now,generation,observation=0,1,nil
local checks=0
local calls={}
UNIT_MOVE_DIR_FORWARD=1;UNIT_MOVE_DIR_LEFT=3;UNIT_MOVE_DIR_RIGHT=4;UNIT_MOVE_DIR_BACKWARD=2
UNIT_MOVE_EVENT_MOVE=2;UNIT_MOVE_EVENT_DASH=3
function SDGO_BattleAI_Now() return now end
function SDGO_BattleAI_RequestTransform() calls.transforms=(calls.transforms or 0)+1; if calls.transformQueued~=nil then return calls.transformQueued end; return 1 end
function SDGO_BattleAI_Authority() return 1 end
function SDGO_BattleAI_Generation() return generation end
function SDGO_BattleAI_Observe() return observation end
function SDGO_BattleAI_Native() calls.native=calls.native+1; return 123 end
function SDGO_BattleAI_SafeDirection(dir,distance,forward,backward,left,right)
  assert(distance>0 and forward==UNIT_MOVE_DIR_FORWARD and
    backward==UNIT_MOVE_DIR_BACKWARD and left==UNIT_MOVE_DIR_LEFT and
    right==UNIT_MOVE_DIR_RIGHT)
  calls.safeDirections=(calls.safeDirections or 0)+1
  if calls.safeDirectionResult~=nil then return calls.safeDirectionResult end
  return dir
end
function SDGO_BattleAI_SafeStep(dir,distance,forward,backward,left,right)
  return SDGO_BattleAI_SafeDirection(dir,distance,forward,backward,left,right),calls.safeStepDistance or distance
end
function SDGO_BattleAI_AimTarget(id) calls.aim=id end
function SDGO_BattleAI_DirectIntent(dir,mode,action)
  if action==2 then
    if calls.directAdmission~=nil then return calls.directAdmission end
    return 1
  end
  if action==0 then return calls.keepDirect or 0 end
  if action==1 then calls.recordDirect=(calls.recordDirect or 0)+1;return 1 end
  calls.clearDirect=(calls.clearDirect or 0)+1;return 0
end
function SDGO_BattleAI_Cadence(ms) calls.cadence=ms end
function SDGO_BattleAI_ReleaseHeldIntent()
  calls.releaseIntent=(calls.releaseIntent or 0)+1
  return 1
end
function SDGO_BattleAI_RecoveryMode(active) calls.recoveryMode=active end
function SDGO_BattleAI_MeleeGate(value,cancel)
  calls.meleeGate=value;calls.cancelTracking=cancel
end
function SDGO_BattleAI_Chance(percent) calls.rolls=(calls.rolls or 0)+1;return calls.roll or 0 end
function SDGO_BattleAI_Cover(id,x,y,z) calls.coverQueries=(calls.coverQueries or 0)+1;calls.coverX=x;return calls.coverCandidate end
function SDGO_BattleAI_CancelRoute(handoff)
  calls.cancelled=(calls.cancelled or 0)+1
  calls.lastHandoff=handoff
  if handoff~=1 then calls.routeStops=(calls.routeStops or 0)+1 end
  if not calls.staticRouteObservation then observation.routeActive=0 end
end
function SDGO_BattleAI_Route(id,force,x,y,z,allowRanged)
  calls.routes=calls.routes+1; calls.routeId=id;calls.force=force
  calls.routeX=x;calls.routeY=y;calls.routeZ=z
  calls.routeAllowRanged=allowRanged
  local result=calls.routeResult or 1
  if not calls.staticRouteObservation then observation.routeActive=result end
  return result
end
function SDGO_BattleAI_RouteMotion(mode) calls.routeMode=mode;return 1 end
function SDGO_BattleAI_EnableNavigationJump() calls.navigationJump=(calls.navigationJump or 0)+1;return 1 end
function SDGO_BattleAI_ExploreMap()
  calls.explores=(calls.explores or 0)+1
  return calls.exploreResult or 1
end
function SDGO_BattleAI_AdvancePoint(x,y,z,distance,allowRanged)
  calls.advances=(calls.advances or 0)+1
  calls.advanceX=x;calls.advanceY=y;calls.advanceZ=z
  calls.advanceDistance=distance;calls.advanceRanged=allowRanged
  local result=calls.advanceResult or 1
  if not calls.staticRouteObservation then observation.routeActive=result end
  return result
end
function SDGO_BattleAI_Log(text) calls.error=text end
function SDGO_BattleAI_Fault(text) calls.error=text end
local npc={}
function npc:GetID() return observation.id end
function npc:CheckHurt() return observation.hurt end
function npc:SetAttackTarget(id) calls.target=id end
function npc:SetAttackOnOff(on) calls.fire=on end
function npc:MoveStop() calls.stop=(calls.stop or 0)+1 end
function npc:SetMoveTargetPosRandom() calls.patrol=(calls.patrol or 0)+1 end
function npc:ChangeWeapon(slot) calls.switch=slot;calls.switches=(calls.switches or 0)+1 end
function npc:SetMoveTargetPos_Dir(dir,distance,facing,jump)
  assert(dir==facing and jump==false and distance>0)
  calls.moves=calls.moves+1;calls.direction=dir
end
function npc:SetMoveType(mode) calls.mode=mode;if mode==UNIT_MOVE_EVENT_DASH then calls.dashes=(calls.dashes or 0)+1 end end
function npc:SetJumpTime(seconds)
  calls.jumps=calls.jumps+1;calls.jumpSeconds=seconds
  if seconds>0 then calls.positiveJumps=(calls.positiveJumps or 0)+1 else calls.jumpCancels=(calls.jumpCancels or 0)+1 end
end
local function Target(id,hp,distance)
  return {id=id,hp=hp,alive=hp>0 and 1 or 0,distance=distance,enemy=1,attackable=1,visible=1,rangedFiring=0}
end
local function Weapon(slot,kind,range,damage,cycle)
  return {slot=slot,kind=kind,range=range,damage=damage,cycleMs=cycle,
    valid=1,ammoReady=1,ready=1,movingShot=1}
end
local function Reset(config)
  now=0;generation=generation+1;calls={native=0,moves=0,jumps=0,routes=0}
  observation={id=20,generation=generation,valid=1,hp=1000,unitId=999999,
    pos={x=0,y=0,z=0},goal={x=2000,y=0,z=0},moving=0,
    boostFraction=1,canJump=1,selectedSlot=1,hurt=0,meleeBusy=0,specialBusy=0,
    weapons={Weapon(0,'melee',250,2000,600),Weapon(1,'hitscan',1800,700,200)},
    targets={Target(1,1000,800),Target(2,200,1000)}}
  SDGO_BattleAI_TestConfig=config or {}
  if SDGO_BattleAI_TestConfig.Difficulty==nil then SDGO_BattleAI_TestConfig.Difficulty=2 end
  dofile('mods/battle_ai/universal_ai.lua')
end
local function Tick(time)
  now=time;SDGO_BattleAI_GenericUpdate(npc)
  assert(SDGO_BattleAI_Universal.faults==0,calls.error or 'controller fault')
end
local function Check(ok,text) assert(ok,text);checks=checks+1;print('PASS '..text) end
Reset()
local fallEscape=2
SDGO_BattleAI_FallEscape=function() return fallEscape end
Tick(0)
Check(calls.positiveJumps==1 and not calls.target,'an admitted fall escape issues one native boost pulse')
fallEscape=1;Tick(125)
Check(calls.positiveJumps==1 and not calls.target,'the brief escape does not retrigger thrust or overwrite its steering')
fallEscape=0;Tick(300)
Check(calls.target==2 and calls.fire==true,'fall escape hands targeting and ordinary fire back promptly')
SDGO_BattleAI_FallEscape=nil
Reset();Tick(0)
Check(calls.target==2,'focus lower remaining HP within comparable effective weapon range')
Reset();observation.targets[2].distance=5000;Tick(0)
Check(calls.target==1,'distant low-HP opponent outside actual weapon range does not draw chase')
Reset();observation.targets[2].visible=0;Tick(0)
Check(calls.target==1,'occluded low-HP opponent is excluded')
Reset();observation.targets[2].attackable=0;Tick(0)
Check(calls.target==1,'invulnerable low-HP opponent is excluded')
Reset();observation.targets[2].hp=2000;Tick(0)
observation.targets[2].hp=1;Tick(100)
Check(calls.target==2,'new lower-HP target replaces the old target without a hold timer')
Tick(700)
Check(calls.target==2,'lowest HP remains selected while it stays the best candidate')
observation.targets[2].hp=0;observation.targets[2].alive=0;Tick(800)
Check(calls.target==1,'death invalidates held target immediately')
for _,difficulty in ipairs({1,2}) do
  Reset({Difficulty=difficulty})
  observation.targets={Target(9,0,1000)}
  local zero=observation.targets[1]
  zero.alive=1;zero.maxHp=10000;zero.hurt=1;zero.damageProtected=1
  Tick(0)
  Check(calls.fire==false,'a zero-HP living unit retains native knockdown protection')
  zero.damageProtected=0;calls.fire=nil;Tick(100)
  Check(calls.target==9 and calls.aim==9 and calls.fire==true and zero.hp==0,
        'a recovered native-alive zero-HP opponent is attacked without clamping its HP')
  zero.hp=50;zero.alive=0;calls.fire=nil;Tick(200)
  Check(calls.fire==false and calls.aim==0,
        'a native death receipt excludes an opponent even when a positive HP sample remains')
end
Reset();observation.weapons[2].range=4000;observation.targets[1].distance=500
observation.targets[2].hp=2000;Tick(0)
observation.targets[2].hp=1;observation.targets[2].distance=2800;Tick(700)
Check(calls.target==1,'extreme distance gap does not pull an ongoing close engagement away')
Reset();observation.targets={Target(1,1000,100)};Tick(0)
Check(calls.switch==0 and calls.fire==true,'close opponent requests melee while the actually bound gun keeps firing')
observation.selectedSlot=0;Tick(100);Tick(300)
Check(calls.fire==true,'acknowledged melee weapon attacks without an added reaction window')
Reset();observation.selectedSlot=0;Tick(0);Tick(300)
Check(calls.switch==1 and calls.fire==false,'switch request is not treated as immediate native acknowledgement')
observation.selectedSlot=1;Tick(400);Tick(600)
Check(calls.fire==true and calls.cadence==0,'confirmed ranged weapon has no extra attack-intent interval')
Reset();observation.weapons[2].ammoReady=0
observation.weapons[3]=Weapon(2,'missile',2000,1000,600);Tick(0)
Check(calls.switch==2,'empty rifle switches to another usable weapon instead of firing empty slot')
Reset();for _,w in pairs(observation.weapons) do w.ammoReady=0 end;Tick(0)
Check(calls.fire==false and calls.aim==0,'no usable weapon does not fabricate ammo or hits')
Reset({ReactionMs=0});observation.targets[2].rangedFiring=1
Tick(0);local first=calls.direction;observation.pos={x=50,y=0,z=0};Tick(500)
Check(calls.jumps==1 and calls.direction~=first and calls.fire==true,'ranged exchange combines native hop with alternating lateral movement and fire')
observation.pos={x=100,y=0,z=0};Tick(1600)
Check(calls.jumps==2,'jump requests obey cooldown rather than per-frame refill')
Reset({ReactionMs=0});observation.boostFraction=0.1;observation.targets[2].rangedFiring=1;Tick(0)
Check(calls.jumps==0 and calls.mode==UNIT_MOVE_EVENT_MOVE,'low boost uses walking strafe without extra jump')
Reset({ReactionMs=0});observation.weapons[2].movingShot=0;observation.targets[2].rangedFiring=1;Tick(0)
Check(calls.jumps==0 and calls.moves==0 and calls.fire==true,'stationary-only weapon keeps native firing movement restriction')
Reset({ReactionMs=0,BurstMs=300,BurstPauseMs=200});Tick(0);Tick(300)
Check(calls.fire==true,'legacy burst configuration cannot create an intent pause')
Tick(500)
Check(calls.fire==true,'attack intent stays continuous across the old burst-pause boundary')
Reset();observation.targets={Target(1,1000,3000)};Tick(0)
observation.pos={x=0,y=0,z=25};Tick(100);observation.pos={x=0,y=0,z=100};Tick(800)
Check(calls.routes==2 and calls.fire==false,'out-of-range pursuit uses bounded navigation requests')
Reset();observation.targets={Target(1,1000,3000)};Tick(0);Tick(10)
observation.routeActive=0;Tick(20)
Check(calls.routes==2,'an interrupted native route is rebuilt immediately instead of retaining its old repath throttle')
Reset();calls.routeResult=0;observation.targets={Target(1,1000,3000)};Tick(0);Tick(100)
Check(calls.routes==1 and calls.aim==0 and (calls.advances or 0)==0,
      'failed route is temporarily excluded without another direct movement fallback')
Reset();observation.targets={Target(1,1000,3000)};Tick(0);Tick(10)
observation.targets[1].visible=0;observation.routeActive=0;calls.routeResult=0;Tick(100)
Check(SDGO_BattleAI_Universal.states[20].memory[1]==nil,
      'an unreachable last-seen point is discarded as soon as its native route fails')
Tick(101)
Check(calls.explores==1 and calls.fire==false and calls.native==1,
      'the next free decision searches public routes instead of retrying an unreachable memory until it expires')
Reset();calls.routeResult=2;calls.staticRouteObservation=true;observation.routeActive=0
observation.targets={Target(1,1000,3000)};Tick(0);Tick(100)
Check(calls.routes==1 and (calls.advances or 0)==0 and calls.native==1 and
      SDGO_BattleAI_Universal.states[20].movementIntent,
      'incremental native-geometry planning retains pursuit without switching to a direct or stock fallback')
Reset();observation.hurt=1;Tick(0)
Check(calls.fire==nil and not calls.stop and calls.routes==0 and calls.jumps==0,
      'hurt state drops policy ownership without replacing native attack or movement transitions')
Reset();observation.hp=0;Tick(0)
Check(calls.fire==nil and not calls.stop and calls.routes==0,'dead actor receives no attack or movement request')
Reset();observation.valid=0;observation.failure='missing current weapon binding'
SDGO_BattleAI_GenericUpdate(npc)
Check(calls.native==0 and calls.target==nil and calls.releaseIntent==1 and
      SDGO_BattleAI_Universal.faults==1 and string.find(calls.error,observation.failure,1,true),
      'unavailable observations report the exact fault without switching to the original brain')
Reset();Tick(0);Tick(100);Tick(200)
Check(calls.native==1,'stock initialization executes once per generation, not every frame')
generation=generation+1;observation.generation=generation;Tick(300)
Check(calls.native==2,'respawn reinitializes generic controller')
Reset();observation.unitId=123;Tick(0);local selected=calls.target
Reset();observation.unitId=987654;Tick(0)
Check(calls.target==selected,'arbitrary unit ID does not select a hardcoded AI archetype')
Reset();observation.meleeBusy=1;observation.selectedSlot=0;Tick(0)
Check(calls.switch==nil and calls.moves==0,'active melee combo is not interrupted by ranged preference')
Reset();observation.meleeBusy=1;observation.selectedSlot=0;observation.weapons={};Tick(0)
Check(calls.fire==nil and calls.moves==0 and not calls.releaseIntent,
      'an unclassified loadout cannot interrupt or move over an active native melee combo')
Reset({ReactionMs=0,BurstMs=100});observation.rangedBusy=1;observation.weapons[2].active=1
observation.weapons[2].ammoReady=0;observation.weapons[2].ready=0;Tick(0);Tick(1000)
Check(calls.switch==nil and calls.fire==true,'native charged/continuous ranged state retains held input after ammo consumption and burst expiry')
Reset();for _,target in pairs(observation.targets) do target.hp=0;target.alive=0 end
observation.rangedBusy=1;observation.weapons[2].active=1;Tick(0)
Check(calls.releaseIntent==1 and calls.fire==nil,
      'losing the last target during a ranged action releases held input without queuing Neutral')
Reset();for _,target in pairs(observation.targets) do target.hp=0;target.alive=0 end
observation.meleeBusy=1;observation.selectedSlot=0;observation.specialAcknowledged=1;observation.attackNeutral=0;Tick(0)
Check(not calls.releaseIntent and calls.fire==nil,
      'losing the last target cannot let a stale special receipt clear an ordinary melee combo')
Reset();observation.targets[2].groundPos={x=1000,y=0,z=10};Tick(0)
observation.targets[1].visible=0;observation.targets[2].visible=0
observation.targets[2].groundPos={x=3000,y=0,z=999};Tick(100)
Check(calls.routes==1 and calls.routeX==1000 and not calls.fire,'occluded known enemy is pursued through last visible position rather than live hidden position')
local priorPatrolMoves=calls.moves;local priorPatrolSafety=calls.safeDirections or 0;Tick(3000)
Check(calls.moves==priorPatrolMoves and calls.explores==1 and
      calls.routeMode==UNIT_MOVE_EVENT_DASH and calls.aim==0 and calls.fire==false and
      not calls.patrol,
      'expired target memory starts a public-map search rather than local sidestepping or hidden-position pursuit')
Reset();observation.targets={};Tick(0)
local beforeUnavailableNative=calls.native;local beforeUnavailableMoves=calls.moves
calls.safeDirectionResult=-1;observation.goal=observation.pos;Tick(1)
Check(calls.native==beforeUnavailableNative and calls.moves==beforeUnavailableMoves and
      calls.aim==0 and calls.fire==false and
      not calls.patrol,
      'an unavailable safe patrol never delegates to another brain or issues an unchecked move')
Reset();Tick(0);observation.alternate=1
for _,candidate in pairs(observation.targets) do candidate.hp=10000 end
observation.weapons[1]=Weapon(0,'projectile',1800,5000,200)
Tick(100)
Check(calls.switch==0,'form/bank change immediately reevaluates weapon data despite previous hold')
Reset();observation.targets={Target(1,1000,3000)};observation.moving=1;Tick(0)
for t=100,1500,100 do
  local phase=t;while phase>=400 do phase=phase-400 end
  observation.pos={x=0,y=(phase<=200 and phase or 400-phase)/10,z=0};Tick(t)
end
Check(calls.moves>0 and (calls.cancelled or 0)>0,'hopping against a wall triggers recovery and releases the previous navigation owner')
Reset({ReactionMs=0});observation.targets={Target(2,100,100)};observation.selectedSlot=0;observation.meleePressure=1;Tick(0)
Check(calls.switch==1 and calls.meleeGate==1 and calls.cancelTracking==1 and calls.fire==false,
      'melee pressure selects ranged and can release uncommitted knife tracking for a usable gun')
Reset({ReactionMs=0});observation.targets={Target(2,100,100)};observation.meleePressure=1;observation.weapons[2].ammoReady=0;Tick(0)
Check(calls.fire==false and calls.switch==0 and calls.cancelTracking==0 and calls.meleeGate==0,
      'an empty ranged loadout requests its usable melee weapon without cancelling native tracking')
observation.selectedSlot=0;Tick(1)
Check(calls.fire==true and calls.meleeGate==0,
      'native acknowledgement permits a legal melee attack when no ranged response is available')
Reset({ReactionMs=0});observation.defenceMoving=1;observation.selectedSlot=0
observation.meleeBusy=1;observation.meleeTracking=1;Tick(0)
Check(calls.cancelTracking==1 and calls.switch==nil,
      'crossfire retreat requests release of uncommitted knife tracking only after confirming a mobile gun')
observation.meleeBusy=0;observation.meleeTracking=0;Tick(1)
Check(calls.switch==1,'native tracking-to-Neutral acknowledgement permits the gun request on the next decision')
observation.selectedSlot=1;Tick(2)
Check(calls.fire==true,'confirmed gun acknowledgement resumes fire without an added policy delay')
Reset({ReactionMs=0});calls.staticRouteObservation=true;local t=observation.targets[2]
t.pos={x=1000,y=100,z=0};t.groundPos={x=1000,y=0,z=0};t.forward={x=1,y=0,z=0};t.hurt=1
observation.allies={{id=40,meleeSwinging=1,contactTarget=2,contactAt=0}};Tick(0)
Check(calls.routeX==650 and calls.fire==true,'ally delivered melee contact plus active victim hurt requests a rear route while continuing gunfire')
observation.routeActive=0;observation.moving=0;Tick(100)
Check(calls.routes==2 and SDGO_BattleAI_Universal.states[20].flanking and not calls.cancelled,
      'lost flank route is reacquired immediately instead of retaining a stale movement owner')
observation.routeActive=1;observation.pos={x=650,y=0,z=0};local flankCancels=calls.cancelled or 0;Tick(200)
Check(not SDGO_BattleAI_Universal.states[20].flanking and calls.cancelled>flankCancels,
      'arriving behind the caught target releases flank ownership for the next action')
Reset({ReactionMs=0});t=observation.targets[2]
t.pos={x=1000,y=100,z=0};t.groundPos={x=1000,y=0,z=0};t.forward={x=1,y=0,z=0};t.hurt=1
observation.allies={{id=40,meleeSwinging=1,contactTarget=2,contactAt=0}};Tick(0)
observation.routeActive=0;observation.moving=0;calls.routeResult=0;Tick(100)
Check(not SDGO_BattleAI_Universal.states[20].flanking and calls.fire==true,
      'failed flank reacquisition returns control to ordinary combat in the same decision')
Reset({ReactionMs=0});t=observation.targets[2]
t.pos={x=1000,y=100,z=0};t.groundPos={x=1000,y=0,z=0};t.forward={x=1,y=0,z=0}
observation.allies={{id=40,meleeSwinging=1,contactTarget=2,contactAt=0}};Tick(0)
Check(calls.routes==0,'ally sword intent without an actively hurt victim does not claim a catch')
local function SetupWeave()
  Reset({ReactionMs=0,WeaponHoldMs=0});calls.roll=1
  observation.targets={Target(2,100,100)};local victim=observation.targets[1]
  victim.hurt=1;victim.groundPos={x=100,y=0,z=0}
  observation.allies={{id=40,pos={x=500,y=0,z=0},rangedTarget=2,rangedAt=0}}
  observation.selectedSlot=0;observation.meleeBusy=1;observation.meleeSwinging=1
  observation.comboKnown=1;observation.comboIndex=1;observation.comboMax=3
  observation.contactTarget=2;observation.contactAt=0;observation.shots=0
  observation.contactCombo=1;observation.contactAction=77;observation.actionHandle=77
end
SetupWeave();Tick(0)
Check(calls.meleeGate==1 and calls.fire==false and SDGO_BattleAI_Universal.states[20].weave.stage=='release','supported caught penultimate melee releases continuation before the final knockdown')
observation.meleeBusy=0;observation.meleeSwinging=0;Tick(100)
Check(calls.switch==1 and calls.direction==UNIT_MOVE_DIR_BACKWARD,'weave waits for native melee exit then disengages and requests a gun')
observation.selectedSlot=1;Tick(200)
Check(calls.fire==true and SDGO_BattleAI_Universal.states[20].weave.stage=='shoot','weave fires after native weapon commit')
Tick(300)
Check(SDGO_BattleAI_Universal.states[20].weave.stage=='shoot','elapsed time without a primary fire receipt cannot complete the shooting phase')
observation.shots=1;Tick(400)
Check(calls.switch==0 and SDGO_BattleAI_Universal.states[20].weave.stage=='return','one actual configured primary fire resumes melee')
observation.selectedSlot=0;observation.meleeBusy=1;observation.meleeSwinging=1;observation.comboIndex=0;Tick(500)
observation.comboIndex=1;Tick(600)
Check(calls.meleeGate==0 and SDGO_BattleAI_Universal.states[20].weave.stage=='finish','second melee chain keeps its final strike instead of weaving forever')
SetupWeave();observation.allies[1].rangedTarget=999;Tick(0)
Check(SDGO_BattleAI_Universal.states[20].weave==nil,'unrelated allied fire cannot trigger supported melee weaving')
SetupWeave();observation.comboMax=1;observation.comboIndex=0;Tick(0)
Check(SDGO_BattleAI_Universal.states[20].weave==nil,'single-hit weapon has no penultimate segment to suppress')
SetupWeave();observation.contactTarget=0;Tick(0)
Check(SDGO_BattleAI_Universal.states[20].weave==nil,'a whiff without delivered contact never enters the catch weave')
SetupWeave();observation.contactCombo=0;Tick(0)
Check(SDGO_BattleAI_Universal.states[20].weave==nil,'a still-fresh previous slash cannot masquerade as penultimate contact')
SetupWeave();observation.contactAction=76;Tick(0)
Check(SDGO_BattleAI_Universal.states[20].weave==nil,'contact from another native action handle cannot release the current swing')
SetupWeave();calls.roll=0;Tick(0);observation.meleeBusy=0;observation.meleeSwinging=0;Tick(100)
observation.selectedSlot=1;observation.shots=1;Tick(200)
Check(SDGO_BattleAI_Universal.states[20].weave.stage=='shoot','two-shot weave requires the second distinct native primary fire')
observation.shots=2;Tick(300)
Check(SDGO_BattleAI_Universal.states[20].weave.stage=='return','second primary fire completes the two-shot weave')
SetupWeave();calls.roll=0;Tick(0);observation.meleeBusy=0;observation.meleeSwinging=0;Tick(100)
observation.selectedSlot=1;observation.shots=1;observation.weapons[2].ammoReady=0;observation.weapons[2].ready=0;Tick(200)
Check(calls.switch==0 and SDGO_BattleAI_Universal.states[20].weave.stage=='return',
      'one delivered weave shot returns to melee when no second ranged round is usable')
SetupWeave();calls.roll=0;Tick(0);observation.weapons[2].ammoReady=0;observation.weapons[2].ready=0
observation.meleeBusy=0;observation.meleeSwinging=0;Tick(100)
Check(calls.fire==true and SDGO_BattleAI_Universal.states[20].weave.stage=='return',
      'ranged loss before the first weave shot resumes melee without waiting for the weave timeout')
SetupWeave();observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
Tick(0);observation.meleeBusy=0;observation.meleeSwinging=0;Tick(100)
Check(calls.switch==1 and SDGO_BattleAI_Universal.states[20].weave.stage=='shoot',
      'full SP does not replace a supported melee weave with special capture and interrupt allied damage')
Reset({ReactionMs=0});calls.roll=1;t=observation.targets[2];t.pos={x=1000,y=100,z=0}
calls.coverCandidate={valid=1,hide={x=0,y=0,z=0},peek={x=70,y=0,z=0}};observation.shots=0;Tick(0)
Check(calls.routeX==70 and calls.fire==true,'selected cover opportunity moves to the sampled smallest fireable edge')
observation.pos={x=70,y=0,z=0};Tick(100)
Check(SDGO_BattleAI_Universal.states[20].cover.stage=='peek','cover does not retract merely because attack intent was requested')
observation.shots=1;observation.rangedBusy=1;observation.moveCancelOpen=0;observation.weapons[2].movingShot=0;Tick(200)
Check(calls.routeX==70 and calls.fire==true,'a native ranged action keeps held input while waiting for its legal retract window')
observation.moveCancelOpen=1;Tick(300)
Check(calls.routeX==0 and SDGO_BattleAI_Universal.states[20].cover.stage=='tuck','actual primary shot and legal cancel window retract to the covered anchor')
calls.routeResult=0;SDGO_BattleAI_Universal.states[20].cover.routeAt=400;Tick(400)
Check(SDGO_BattleAI_Universal.states[20].cover==nil,'failed cover retraction abandons the tactic instead of retaining a movement owner')
local failedRoutes=calls.routes;observation.rangedBusy=0;Tick(401)
Check(calls.routes==failedRoutes and calls.fire==true,'failed cover retraction does not stop and retry every observation')
Reset({ReactionMs=0});calls.roll=1;observation.targets={Target(2,200,1000)};t=observation.targets[1]
t.pos={x=1000,y=100,z=0};t.groundPos={x=1000,y=0,z=0}
calls.coverCandidate={valid=1,hide={x=0,y=0,z=0},peek={x=70,y=0,z=0}};Tick(0)
t.visible=0;Tick(100)
Check(SDGO_BattleAI_Universal.states[20].cover==nil and calls.routes==2 and calls.routeX==1000,
      'los loss while peeking releases cover immediately and resumes pursuit')
Reset({ReactionMs=0});t=observation.targets[2];t.pos={x=1000,y=100,z=0};calls.roll=0;Tick(0)
Tick(100)
Check((calls.coverQueries or 0)==0,'rejected cover opportunity performs no expensive geometry query or per-frame reroll')
Check(calls.rolls==1,'cover selection probability is rolled once per opportunity cooldown')
Reset({ReactionMs=0});observation.targets={Target(2,100,1000)};t=observation.targets[1]
t.pos={x=1000,y=100,z=0};t.groundPos={x=1000,y=0,z=0};Tick(0)
t.visible=0;t.pos={x=3000,y=100,z=0};calls.roll=1
calls.coverCandidate={valid=1,hide={x=0,y=0,z=0},peek={x=70,y=0,z=0}};Tick(1700)
Check((calls.coverQueries or 0)==0 and calls.routeX==1000 and calls.fire==false,
      'occluded remembered targets are pursued without starting a cover peek')
Reset({ReactionMs=0});t=observation.targets[2];t.meleeTracking=1;observation.weapons[2].movingShot=0;observation.shots=0;Tick(0)
observation.shots=1;observation.rangedBusy=1;observation.moveCancelOpen=0;Tick(100)
Check(calls.moves==0,'orbwalk cannot cancel an unopened native shooting animation')
observation.moveCancelOpen=1;Tick(200)
Check(calls.moves==1 and calls.releaseIntent==1 and calls.fire==true,
      'opened native animation gate takes one short step and safely releases future held pulses')
observation.rangedBusy=0;observation.weapons[2].ready=0;Tick(400)
Check(calls.fire==false,'orbwalking does not bypass the true weapon cooldown')
observation.weapons[2].ready=1;Tick(500)
Check(calls.fire==true,'orbwalking resumes firing when the weapon is natively ready')
Reset({ReactionMs=0});observation.targets[2].meleeApproaching=1;observation.shots=0;Tick(0)
observation.shots=1;observation.rangedBusy=1;observation.moveCancelOpen=1;Tick(100)
Check(calls.moves==1 and calls.fire==true,'a moving-shot weapon orbwalks against a closing melee loadout before its tracking dash starts')
Reset({Difficulty=1});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=0
observation.targets[2].selectedTarget=20;observation.targets[2].rangedFiring=1;observation.targets[2].hp=2000
SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==nil,'Medium cannot use the NPC unconditional SP override without the player resource gate')
observation.spReady=1;observation.hurt=1;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==nil,'Medium cannot launch a special while the player hurt gate forbids it')
observation.hurt=0;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==3 and calls.fire==true,'Medium requests the native special slot while its current gun keeps legal output')
now=100;observation.selectedSlot=3;observation.specialSelected=1;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.fire==true,'confirmed native special selection emits attack intent through the ordinary action path')
now=200;observation.spReady=0;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.releaseIntent==1 and calls.switch==1,
      'SP debit safely clears further special request pulses while native authorization is pending')
observation.specialBusy=1;SDGO_BattleAI_ProfileUpdate(npc);observation.specialBusy=0;now=1000;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1,'completed native special returns to the prior ordinary weapon')
Check(SDGO_BattleAI_Universal.profiles[20].special.returning,'special restore retains ownership until native weapon selection is acknowledged')
now=1100;observation.selectedSlot=0;observation.specialSelected=0;SDGO_BattleAI_ProfileUpdate(npc)
Check(SDGO_BattleAI_Universal.profiles[20].special==nil,'any committed ordinary slot immediately returns control without waiting for the previous slot')
observation.selectedSlot=1;now=1200;SDGO_BattleAI_ProfileUpdate(npc)
Check(SDGO_BattleAI_Universal.profiles[20].special==nil,'confirmed previous ordinary slot releases the special lease')
Reset({Difficulty=1});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
observation.targets[2].selectedTarget=20;observation.targets[2].rangedFiring=1;observation.targets[2].hp=2000
SDGO_BattleAI_ProfileUpdate(npc);observation.selectedSlot=3;observation.specialSelected=1;observation.targets[2].hp=0;observation.targets[2].alive=0
now=100;calls.fire=nil;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1 and calls.releaseIntent==1 and calls.fire==nil,
      'special target death clears its held request without queuing Neutral and returns to the prior ordinary weapon')
Reset({Difficulty=1});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
observation.targets[2].selectedTarget=20;observation.targets[2].rangedFiring=1;observation.targets[2].hp=2000
observation.hurt=1;observation.specialControlAllowed=1;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==3,'a native style-2-permitted hurt window may request a special without overriding forbidden states')
observation.selectedSlot=3;observation.specialSelected=1;observation.specialControlAllowed=0;now=100;calls.fire=nil
SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.releaseIntent==1 and calls.fire==nil,
      'a queued special loses only its held intent when a forbidden control state arrives')
Reset({Difficulty=1});observation.nativeTarget=1;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
observation.hurt=1;observation.meleeBusy=1;observation.specialControlAllowed=1;observation.meleeAttacker=2
SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==3 and calls.target==2 and SDGO_BattleAI_Universal.profiles[20].special.target==2,
      'a player-permitted hurt cancel requests special against the actual melee attacker instead of the old front target')
Reset({Difficulty=0});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==nil and calls.fire==nil,'Easy never adds special attack requests')
for _,difficulty in pairs({1,2}) do
  Reset({Difficulty=difficulty,GenericMode=0,DecisionMs=1000,ReactionMs=3000,
    TargetHoldMs=5000,WeaponHoldMs=5000,AttackIntervalMs=10000,BurstMs=1,BurstPauseMs=5000})
  Tick(0)
  Check(calls.fire==true and calls.cadence==0,'Medium/Hard first legal frame attacks despite legacy idle configuration: '..difficulty)
  Tick(1);Tick(2);Tick(3)
  Check(calls.fire==true and calls.native==1,'Medium/Hard does not reenter stock idle or burst pauses: '..difficulty)
  observation.targets[1].hp=1;Tick(4)
  Check(calls.target==1 and calls.fire==true,'Medium/Hard switches target and fires in the same decision: '..difficulty)
  observation.weapons[2].ready=0;observation.weapons[3]=Weapon(2,'projectile',2000,1,2000);Tick(5)
  Check(calls.switch==2 and not calls.fire,'a natively ready weapon beats a stronger cooling-down weapon immediately: '..difficulty)
  local before=calls.switches;Tick(6)
  Check(calls.switches==before+1,'uncommitted native weapon requests have no extra retry wait: '..difficulty)
  observation.selectedSlot=2;Tick(7)
  Check(calls.fire==true,'the first confirmed weapon frame fires without a reaction timer: '..difficulty)
  observation.hurt=1;calls.fire=nil;Tick(8)
  Check(calls.fire==nil,'native hurt owns attack input without a policy message: '..difficulty)
  observation.hurt=0;Tick(9)
  Check(calls.fire==true,'native hurt recovery resumes attack on its first legal frame: '..difficulty)
  SDGO_BattleAI_Universal.states[20].recoverUntil=10000;Tick(10)
  Check(calls.fire==true and SDGO_BattleAI_Universal.states[20].recoverUntil==nil,'an orphaned recovery timestamp without motor ownership is discarded: '..difficulty)
  observation.weapons[3].ready=0;Tick(11)
  Check(not calls.fire and calls.moves>0,'native weapon cooldown uses movement without inventing an attack: '..difficulty)
  Reset({Difficulty=difficulty});observation.targets={};observation.moving=1;Tick(0)
  Check(calls.moves==0 and calls.routes==0 and not calls.explores and
        calls.stop==1 and not calls.patrol,
        'no remaining opponent and no native objective stops in place: '..difficulty)
  observation.moving=0;Tick(1)
  Check(calls.stop==1 and calls.moves==0,
        'stationary no-opponent idle does not repeat native stop requests: '..difficulty)
  Reset({Difficulty=difficulty});observation.defenceMoving=1;Tick(0)
  Check(calls.fire==true and not calls.stop and not calls.cancelled,
        'ordinary firing never cancels the native front/rear escape route: '..difficulty)
end
Reset({Difficulty=1});calls.roll=1;observation.targets[2].rangedFiring=1
observation.targets[2].hurt=1;observation.targets[2].pos={x=1000,y=100,z=0}
calls.coverCandidate={valid=1,hide={x=0,y=0,z=0},peek={x=70,y=0,z=0}}
Tick(0)
Check(calls.fire==true and calls.moves==1 and calls.mode==UNIT_MOVE_EVENT_MOVE and calls.jumps==0 and
      not calls.coverQueries and not calls.rolls,
      'Medium uses continuous ground fire movement without Hard cover, boost, jump or probability tactics')
Reset({Difficulty=1});observation.rangedBusy=1;observation.routeActive=1;Tick(0)
Check(calls.fire==true and calls.moves==1 and calls.mode==UNIT_MOVE_EVENT_MOVE and calls.jumps==0 and
      calls.cancelled==1,'Medium moving-shot fire keeps a ground strafe during the active native ranged state')
Reset({Difficulty=1});observation.weapons[2].movingShot=0;Tick(0)
Check(calls.fire==true and calls.moves==0 and calls.stop==1,
      'Medium stationary-only weapon stops and fires instead of inheriting ground strafe')
Reset({Difficulty=1});observation.weapons[2].movingShot=0;observation.rangedBusy=1;Tick(0)
Check(calls.fire==true and calls.moves==0 and calls.stop==1,
      'Medium active stationary-only ranged state remains stopped while holding fire')
Reset();observation.targets[2].meleeApproaching=1;observation.weapons[2].movingShot=0;Tick(0)
observation.shots=1;observation.rangedBusy=1;observation.moveCancelOpen=1;Tick(1)
observation.rangedBusy=0;Tick(2)
Check(calls.fire==true and SDGO_BattleAI_Universal.states[20].orbUntil==nil,
      'stationary orbwalk fires on native readiness without waiting out its movement duration')
Reset({Difficulty=1});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
observation.targets[2].selectedTarget=20;observation.targets[2].rangedFiring=1;observation.targets[2].hp=2000
SDGO_BattleAI_ProfileUpdate(npc);observation.selectedSlot=3;observation.specialSelected=1
now=1;SDGO_BattleAI_ProfileUpdate(npc);now=2;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.fire==true,'a natively admitted special has no artificial 500ms request pause')
observation.specialBusy=1;now=3;SDGO_BattleAI_ProfileUpdate(npc)
observation.specialBusy=0;now=4;SDGO_BattleAI_ProfileUpdate(npc)
observation.selectedSlot=1;observation.specialSelected=0;now=5;SDGO_BattleAI_ProfileUpdate(npc)
now=6;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==3,'native completion and restored SP can immediately choose the next special without a four-second lock')
Reset();calls.routeResult=0;observation.targets={Target(2,100,3000)};Tick(0)
observation.targets[1].distance=800;Tick(1)
Check(calls.target==2 and calls.fire==true,'a now-fireable enemy immediately escapes an old failed-route exclusion')
Reset({Difficulty=1});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
observation.targets[2].selectedTarget=20;observation.targets[2].rangedFiring=1;observation.targets[2].hp=2000
SDGO_BattleAI_ProfileUpdate(npc);observation.selectedSlot=3;observation.specialSelected=1
now=1;SDGO_BattleAI_ProfileUpdate(npc);observation.spReady=0;observation.specialFinished=1
now=2;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1,'authoritative special completion restores the gun even when the brief busy state was between decision frames')
Reset({Difficulty=1});observation.weapons[2].movingShot=0;observation.id=30
local badNpc={}
for key,value in pairs(npc) do badNpc[key]=value end
function badNpc:GetID() return 30 end
function badNpc:MoveStop() error('isolated unit failure') end
for time=1,2 do now=time;SDGO_BattleAI_GenericUpdate(badNpc) end
Check(SDGO_BattleAI_Universal.faults==2 and SDGO_BattleAI_Universal.failures[30].count==2,
      'policy errors accumulate only against the failing NPC generation')
badNpc.MoveStop=npc.MoveStop;now=3;SDGO_BattleAI_GenericUpdate(badNpc)
Check(SDGO_BattleAI_Universal.failures[30]==nil,'a successful decision clears the NPC consecutive-error counter')
function badNpc:MoveStop() error('isolated unit failure') end
for time=4,6 do now=time;SDGO_BattleAI_GenericUpdate(badNpc) end
local faults=SDGO_BattleAI_Universal.faults;local nativeCalls=calls.native
now=7;SDGO_BattleAI_GenericUpdate(badNpc)
Check(SDGO_BattleAI_Universal.faults==faults+1 and calls.native==nativeCalls,
      'consecutive failures remain explicit and retry the enhanced policy instead of selecting the original brain')
faults=SDGO_BattleAI_Universal.faults
observation.id=20;now=8;SDGO_BattleAI_GenericUpdate(npc)
Check(calls.fire==true and SDGO_BattleAI_Universal.failures[20]==nil and SDGO_BattleAI_Universal.faults==faults,
      'one failing NPC does not disable another Medium or Hard unit')
generation=generation+1;observation.generation=generation;observation.id=30;now=9
SDGO_BattleAI_GenericUpdate(badNpc)
Check(SDGO_BattleAI_Universal.faults==faults+1 and SDGO_BattleAI_Universal.failures[30].generation==generation and
      SDGO_BattleAI_Universal.failures[30].count==1,'a new NPC generation starts independent policy diagnostics')
dofile('mods/battle_ai/universal_ai.lua')
Check(SDGO_BattleAI_Universal.faults==0 and next(SDGO_BattleAI_Universal.failures)==nil,
      'policy reload clears resolved diagnostics and retries the corrected policy')

for _,difficulty in pairs({1,2}) do
  Reset({Difficulty=difficulty});observation.defenceMoving=1;observation.routeActive=1
  for _,w in pairs(observation.weapons) do w.ammoReady=0 end
  local before=calls.routes;Tick(0)
  Check(not calls.fire and calls.routes==before and not calls.cancelled and observation.routeActive==1,
        'empty loadout preserves an ongoing defensive escape instead of replacing its path: '..difficulty)
end
Reset({Difficulty=1});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
Tick(0)
Check(not calls.switch and calls.fire==true,'Medium saves full SP when there is no actual pressure')
local function HardOpportunity()
  Reset({Difficulty=2});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
  observation.targets[1].hp=5000;observation.targets[2].hp=2000;observation.targets[2].hurt=1
end
HardOpportunity();Tick(0)
Check(calls.switch==3,'Hard confirms a controlled high-value opening for offensive special')
HardOpportunity();observation.targets[2].hp=1;Tick(0)
Check(not calls.switch and calls.fire==true,'Hard uses ordinary fire instead of wasting special on an estimated one-shot')
HardOpportunity();observation.allies={{id=40,contactTarget=2,contactAt=0,meleeSwinging=1}};Tick(0)
Check(not calls.switch and calls.fire==true,'Hard does not steal an allied melee catch with offensive special')
HardOpportunity();observation.targets[2].hurt=0;Tick(0)
Check(not calls.switch and calls.fire==true,'full SP alone is not an offensive special opportunity')
HardOpportunity();observation.defenceMoving=1;Tick(0)
Check(not calls.switch and calls.fire==true and not calls.cancelled,'non-emergency special does not cancel a crossfire escape')
local function DefensiveSpecial()
  Reset({Difficulty=1});observation.nativeTarget=2;observation.specialAvailable=1;observation.specialRange=1800;observation.spReady=1
  observation.targets[2].selectedTarget=20;observation.targets[2].rangedFiring=1;observation.targets[2].hp=2000
  SDGO_BattleAI_ProfileUpdate(npc);observation.selectedSlot=3;observation.specialSelected=1
end
DefensiveSpecial();observation.spReady=0;observation.specialAcknowledged=1;observation.specialAckSequence=1;now=1;calls.switch=nil
SDGO_BattleAI_ProfileUpdate(npc)
Check(not calls.switch and SDGO_BattleAI_Universal.profiles[20].special~=nil,
      'server-admitted special keeps ownership across a debit-before-busy observation gap')
observation.specialAcknowledged=0;now=2;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1,'unadmitted resource loss returns to normal weapons without a 2.2-second freeze')
DefensiveSpecial();observation.attackNeutral=1;now=1;SDGO_BattleAI_ProfileUpdate(npc)
now=201;calls.fire=nil;calls.switch=nil;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1 and calls.releaseIntent==1 and calls.fire==nil,
      'a selected but unadmitted neutral special yields ordinary control within 200ms')
observation.selectedSlot=1;observation.specialSelected=0;calls.fire=nil;Tick(202)
Check(calls.fire==true and SDGO_BattleAI_Universal.profiles[20].special==nil,
      'ordinary attack resumes on native weapon acknowledgement after rejected special admission')
calls.switch=nil;Tick(1200)
Check(calls.switch~=3 and SDGO_BattleAI_Universal.profiles[20].special==nil,
      'rejected special admission cannot immediately reacquire and starve ordinary combat')
Tick(1201)
Check(calls.switch==3 and SDGO_BattleAI_Universal.profiles[20].special~=nil,
      'an unadmitted special can retry after ordinary combat has had a full decision interval')
DefensiveSpecial();observation.attackNeutral=0;now=5000;calls.switch=nil;calls.fire=nil
SDGO_BattleAI_ProfileUpdate(npc)
Check(not calls.switch and calls.fire==true,
      'a current or queued native action is not cut by the unadmitted-neutral deadline')
observation.attackNeutral=1;now=5001;SDGO_BattleAI_ProfileUpdate(npc)
now=5200;calls.switch=nil;SDGO_BattleAI_ProfileUpdate(npc)
Check(not calls.switch,'native ownership hands off before the neutral admission interval begins')
now=5201;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1,'a newly neutral rejected request has a bounded admission interval')
DefensiveSpecial();observation.specialAcknowledged=1;observation.specialAckSequence=1
observation.attackNeutral=0;now=2201;calls.switch=nil;calls.fire=nil;SDGO_BattleAI_ProfileUpdate(npc)
Check(not calls.switch and calls.releaseIntent==1 and calls.fire==nil,
      'an admitted non-neutral native state clears only held intent and is never cut by the old elapsed-time watchdog')
observation.attackNeutral=1;now=5000;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1,
      'an acknowledged special with a lost finish packet restores its weapon on the exact native neutral gate')
DefensiveSpecial();observation.specialBusy=1;now=1;calls.fire=nil;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.releaseIntent==1 and calls.fire==nil and SDGO_BattleAI_Universal.profiles[20].special.active,
      'an admitted native special clears held slot-three intent without queuing Neutral while its animation owns completion')
observation.targets[2].hp=0;observation.targets[2].alive=0;calls.switch=nil;now=2;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.releaseIntent==2 and calls.fire==nil and not calls.switch,
      'a special miss or vanished target cannot cancel the still-busy native animation or keep attack held')
observation.specialBusy=0;now=3;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1,
      'the first non-busy frame after a missed native special restores an ordinary weapon without waiting for finish notice')
DefensiveSpecial();observation.specialBusy=1;now=1;SDGO_BattleAI_ProfileUpdate(npc)
observation.specialBusy=0;now=2;calls.switch=nil;SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1 and SDGO_BattleAI_Universal.profiles[20].special.returning,
      'a normally completed busy interval restores the prior weapon without requiring a finish packet')
observation.selectedSlot=1;observation.specialSelected=0;now=3;calls.fire=nil;Tick(3)
Check(calls.fire==true and SDGO_BattleAI_Universal.profiles[20].special==nil,
      'ordinary weapon acknowledgement resumes generic attack in the same decision')
DefensiveSpecial();observation.spReady=0;observation.specialAcknowledged=1;observation.specialAckSequence=1
observation.selectedSlot=1;observation.specialSelected=0;now=1;calls.fire=nil;Tick(1)
Check(calls.fire==true and SDGO_BattleAI_Universal.profiles[20].special==nil,
      'an admitted fast special already back on an ordinary slot cannot wait on a lost finish packet')
Reset({Difficulty=1});observation.specialBusy=1;observation.selectedSlot=3;observation.specialSelected=1
calls.fire=nil;Tick(0)
Check(calls.releaseIntent==1 and calls.fire==nil and SDGO_BattleAI_Universal.profiles[20].orphanSpecial,
      'an orphan native special without a Lua lease clears stale held intent without queuing Neutral')
observation.specialBusy=0;calls.switch=nil;Tick(1)
Check(calls.switch==1,
      'an orphan special leaving native busy requests an ordinary weapon in the first legal decision')
observation.selectedSlot=1;observation.specialSelected=0;calls.fire=nil;Tick(2)
Check(calls.fire==true,
      'an orphan special resumes ordinary attack immediately after native weapon acknowledgement')
Reset({Difficulty=1});observation.specialBusy=1;observation.selectedSlot=3;observation.specialSelected=1
Tick(0);observation.specialBusy=0;observation.selectedSlot=1;observation.specialSelected=0;calls.fire=nil;Tick(1)
Check(calls.fire==true,
      'an orphan special already restored by native code resumes generic attack in the same non-busy decision')
DefensiveSpecial();observation.specialBusy=1;now=1;SDGO_BattleAI_ProfileUpdate(npc)
observation.specialBusy=0;observation.specialFinished=1;observation.weapons={Weapon(0,'melee',250,2000,600)}
now=2;calls.switch=nil;SDGO_BattleAI_ProfileUpdate(npc)
Check(SDGO_BattleAI_Universal.profiles[20].special==nil and not calls.switch,
      'a transformed-away restoration slot releases the lease immediately')
DefensiveSpecial();observation.specialBusy=1;now=1;SDGO_BattleAI_ProfileUpdate(npc)
observation.specialBusy=0;observation.specialFinished=1;now=2;SDGO_BattleAI_ProfileUpdate(npc)
now=253;SDGO_BattleAI_ProfileUpdate(npc)
Check(SDGO_BattleAI_Universal.profiles[20].special==nil,
      'permanent native restoration rejection has a bounded handoff rather than an infinite lease')
SDGO_BattleAI_ProfilePreviousSlot=function() return 1 end
SDGO_BattleAI_BoundSlot=function() return 3,1,0 end
SDGO_BattleAI_ProfileLease=function(slot) calls.lease=slot end
calls.switch=nil;SDGO_BattleAI_ProfileRelease(npc)
Check(calls.lease==-1 and not calls.switch,'Easy handoff releases a previous slot missing from the committed form')
SDGO_BattleAI_ProfilePreviousSlot=nil;SDGO_BattleAI_BoundSlot=nil;SDGO_BattleAI_ProfileLease=nil

Reset();observation.weapons[3]=Weapon(2,'projectile',1800,5000,50);Tick(0)
Check(not calls.switch and calls.fire==true,'an in-hand ready finisher does not pay a switch cost for a larger theoretical DPS score')
Reset();observation.selectedSlot=2;observation.targets[1].hp=5000;observation.targets[2].hp=5000
observation.weapons[3]=Weapon(2,'hitscan',1800,700,200);Tick(0)
Check(not calls.switch and calls.fire==true,'equal-value ready weapons keep the committed slot rather than switching by slot number')
Reset();calls.roll=1;observation.targets[2].pos={x=1000,y=100,z=0};calls.coverCandidate={pending=1};Tick(0)
local rolls=calls.rolls;Tick(1)
Check(calls.fire==true and calls.coverQueries==2 and calls.rolls==rolls,
      'bounded pending cover search continues firing and does not reroll its opportunity each frame')
calls.coverCandidate={valid=1,hide={x=0,y=0,z=0},peek={x=70,y=0,z=0}};Tick(2)
Check(SDGO_BattleAI_Universal.states[20].cover and calls.routeX==70,
      'a completed incremental cover search hands over to its verified peek route')
Reset();calls.roll=1;observation.targets[2].pos={x=1000,y=100,z=0}
calls.coverCandidate={valid=1,hide={x=0,y=0,z=0},peek={x=70,y=0,z=0}};Tick(0)
observation.routeActive=0;calls.routeResult=0;Tick(1)
local peekFailures=calls.routes;Tick(2)
Check(SDGO_BattleAI_Universal.states[20].cover==nil and calls.routes==peekFailures and calls.fire==true,
      'a failed peek-route retry abandons the opportunity instead of stopping the motor on every frame')

Reset();Tick(0)
local memory=SDGO_BattleAI_Universal.states[20].memory[2]
observation.targets[2].temporary=true;Tick(1)
observation.targets[2].temporary=nil;observation.targets[2].hp=150;Tick(2)
Check(SDGO_BattleAI_Universal.states[20].memory[2]==memory and memory.hp==150 and memory.temporary==nil,
      'target memory reuses its table without retaining removed observation fields')

Reset({Difficulty=1});Tick(0);observation.moving=1;observation.routeActive=1;calls.staticRouteObservation=true
local priorMoves=calls.moves;Tick(1)
Check(calls.moves==priorMoves+1 and calls.cancelled>0,
      'Medium takes the motor back from an intervening pursuit route without waiting for its strafe timer')
Reset({Difficulty=2});observation.targets[2].rangedFiring=1;Tick(0)
observation.moving=1;observation.routeActive=1;calls.staticRouteObservation=true
priorMoves=calls.moves;Tick(1)
Check(calls.moves==priorMoves+1 and calls.cancelled>0,
      'Hard resumes direct evasion after cancelling an old pursuit route within the same strafe phase')

DefensiveSpecial();observation.specialAcknowledged=1;observation.specialAckSequence=1;observation.attackNeutral=1;now=1
SDGO_BattleAI_ProfileUpdate(npc);observation.selectedSlot=1;observation.specialSelected=0;now=2;SDGO_BattleAI_ProfileUpdate(npc)
observation.specialAcknowledged=0;observation.spReady=1;now=3;SDGO_BattleAI_ProfileUpdate(npc)
observation.selectedSlot=3;observation.specialSelected=1;now=4;calls.fire=nil
SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.fire==true,'a neutral-gated old cast cannot suppress admission input for a new cast')
HardOpportunity();Tick(0);observation.selectedSlot=3;observation.specialSelected=1
observation.allies={{id=40,contactTarget=2,contactAt=1,meleeSwinging=1}};calls.fire=nil;Tick(1)
Check(calls.switch==1 and calls.releaseIntent==1 and calls.fire==nil,
      'Hard safely clears an unadmitted offensive special when an ally catches the target during weapon selection')
HardOpportunity();Tick(0);observation.selectedSlot=3;observation.specialSelected=1;observation.targets[2].hp=1;calls.fire=nil;Tick(1)
Check(calls.switch==1 and calls.releaseIntent==1 and calls.fire==nil,
      'Hard safely rechecks ordinary finishing value before admitting its pending offensive special')
Reset();calls.roll=1;observation.targets[2].pos={x=1000,y=100,z=0}
calls.coverCandidate={valid=1,hide={x=0,y=0,z=0},peek={x=70,y=0,z=0}};Tick(0)
observation.pos={x=70,y=0,z=0};observation.shots=1;Tick(1)
observation.routeActive=0;observation.moving=0;calls.routeResult=0;Tick(2)
Check(SDGO_BattleAI_Universal.states[20].cover==nil and calls.fire==true,
      'a lost tuck route is rebuilt or abandoned immediately instead of waiting for its cover timeout')
Reset({Difficulty=1});local lease=1
SDGO_BattleAI_ProfilePreviousSlot=function() return lease end
SDGO_BattleAI_BoundSlot=function() return 3,7,0 end
SDGO_BattleAI_ProfileLease=function(slot) lease=slot end
now=0;SDGO_BattleAI_ProfileRelease(npc);now=251;SDGO_BattleAI_ProfileRelease(npc)
calls.fire=true;now=252;SDGO_BattleAI_ProfileRelease(npc)
Check(lease==-1 and calls.fire==true,'Easy or disable handoff cannot keep clearing attack after permanent restoration rejection')
SDGO_BattleAI_ProfilePreviousSlot=nil;SDGO_BattleAI_BoundSlot=nil;SDGO_BattleAI_ProfileLease=nil

for _,difficulty in pairs({1,2}) do
  Reset({Difficulty=difficulty});observation.moving=1;observation.targets[2].rangedFiring=1
  Tick(0)
  local up=true
  for time=100,400,100 do observation.pos={x=0,y=up and 20 or 0,z=0};up=not up;Tick(time) end
  local state=SDGO_BattleAI_Universal.states[20]
  Check(state.recovering and calls.recoveryMode==1 and calls.mode==UNIT_MOVE_EVENT_MOVE and calls.jumpSeconds==0,
        'ready ranged AI with no horizontal progress releases thrust and enters ground recovery: '..difficulty)
  Check(calls.fire==true,'legal moving-shot output continues during wall recovery: '..difficulty)
  local dashCount=calls.dashes or 0;local jumpCount=calls.positiveJumps or 0;local deadline=state.recoverUntil
  observation.moving=0;Tick(500)
  Check(state.recoverUntil==deadline and state.recovering and calls.recoveryMode==1 and
        (calls.dashes or 0)==dashCount and (calls.positiveJumps or 0)==jumpCount,
        'ready weapon and a cleared motor flag cannot preempt recovery with more dash or lift: '..difficulty)
  observation.goal=observation.pos;Tick(600)
  Check(not state.recovering and calls.recoveryMode==0,'arrival releases recovery motor ownership: '..difficulty)
end
Reset();observation.moving=1;observation.rangedBusy=1;observation.weapons[2].active=1
observation.weapons[2].ammoReady=0;observation.weapons[2].ready=0;Tick(0);Tick(1500)
Check(SDGO_BattleAI_Universal.states[20].recovering and calls.fire==true and calls.jumpSeconds==0,
      'active native moving-shot ranged state cannot bypass the wall watchdog')
Reset();observation.moving=1;observation.rangedBusy=1;observation.weapons[2].movingShot=0
observation.moveCancelOpen=0;Tick(0);Tick(1500)
Check(not SDGO_BattleAI_Universal.states[20].recovering and calls.fire==true and calls.recoveryMode~=1,
      'wall watchdog does not cancel a stationary-only native action before its legal window')
observation.moveCancelOpen=1;Tick(1501)
Check(SDGO_BattleAI_Universal.states[20].recovering and calls.recoveryMode==1,
      'the first legal movement-cancel window admits pending wall recovery')
for _,branch in pairs({'empty','switch','defence','flank'}) do
  Reset();observation.moving=1
  if branch=='empty' then for _,w in pairs(observation.weapons) do w.ammoReady=0 end
  elseif branch=='switch' then observation.selectedSlot=0
  elseif branch=='defence' then observation.defenceMoving=1;observation.routeActive=1
  else
    local target=observation.targets[2];target.pos={x=1000,y=100,z=0};target.groundPos={x=1000,y=0,z=0};target.forward={x=1,y=0,z=0};target.hurt=1
    observation.allies={{id=40,contactTarget=2,contactAt=0,meleeSwinging=1}}
  end
  Tick(0);Tick(1500)
  Check(SDGO_BattleAI_Universal.states[20].recovering and calls.recoveryMode==1 and calls.mode==UNIT_MOVE_EVENT_MOVE,
        'wall watchdog runs before the '..branch..' early-return movement branch')
end
Reset();observation.moving=1;Tick(0);Tick(1500)
local timed=SDGO_BattleAI_Universal.states[20];local expires=timed.recoverUntil
observation.pos={x=100,y=0,z=0}
Tick(expires+1)
Check(not timed.recovering and calls.recoveryMode==0,'recovery expiry cannot permanently monopolize movement')

Reset();observation.moving=1;Tick(0)
calls.safeDirectionResult=-1
local routesBeforeRejected=calls.routes
Tick(350)
local rejectedRecovery=SDGO_BattleAI_Universal.states[20]
Check(not rejectedRecovery.recovering and rejectedRecovery.recoverUntil==nil and
      calls.recoveryMode==0 and calls.routes>routesBeforeRejected,
      'collision-rejected recovery steps replan in the same decision without owning an idle motor lease')
Reset();observation.moving=1;Tick(0)
calls.safeDirectionResult=-1;calls.routeResult=0
Tick(350)
local rejectedDirections=calls.safeDirections
local failedRoutes=calls.routes
for frame=1,12 do Tick(350+frame*16) end
Check(calls.safeDirections==rejectedDirections and calls.routes==failedRoutes,
      'a rejected route and recovery step do not restart on every stationary frame')
Reset();observation.targets={Target(1,1000,3000)}
calls.routeResult=2;calls.staticRouteObservation=true;Tick(0)
observation.moving=0;observation.routeActive=0;observation.routePlanning=1
local pendingRoutes=calls.routes
local pendingCancels=calls.cancelled
Tick(1500);Tick(1600)
Check(calls.cancelled==pendingCancels and calls.routes==pendingRoutes,
      'an incremental geometry search keeps its frontier while no steering waypoint is available')
Tick(2250)
Check((calls.cancelled or 0)>(pendingCancels or 0) and (calls.safeDirections or 0)>0,
      'a search without a steering waypoint must not keep stationary pursuit from recovering')
Reset();observation.moving=1;Tick(0)
local stopsBeforeRecovery=calls.stop
Tick(200)
local boundedRecovery=SDGO_BattleAI_Universal.states[20]
Check(boundedRecovery.recovering and boundedRecovery.attempt==1,
      'a collision-accepted recovery step receives a native admission interval')
Check(calls.stop==stopsBeforeRecovery and (calls.cancelled or 0)>0,
      'a replacement recovery goal releases the owned route without queuing an additional native MoveStop')
local acceptedRecoveryMoves=calls.moves
Tick(699)
Check(boundedRecovery.recovering and calls.moves==acceptedRecoveryMoves,
      'an accepted recovery goal retains its native stop/start admission interval without being rewritten')
Tick(700)
Check(not boundedRecovery.recovering and boundedRecovery.routeRecoveryUntil~=nil and
      boundedRecovery.routeRecoveryUntil<1000,
      'an accepted step without displacement reaches a planned route within the one-second idle budget')
Reset();observation.moving=1;Tick(0);calls.safeStepDistance=60;Tick(200)
local shortRecovery=SDGO_BattleAI_Universal.states[20];local shortDeadline=shortRecovery.recoverUntil
observation.goal={x=60,y=0,z=0};Tick(216)
Check(shortRecovery.recovering and shortRecovery.recoverUntil==shortDeadline,
      'a native-active short recovery goal inside the ordinary arrival band is not mistaken for completed movement')

Reset();observation.targets={Target(2,200,1000)};observation.targets[1].hurt=1;Tick(0)
Check(calls.target==2 and calls.fire==true,
      'ordinary hit-stun remains a legal attack and combo target when native damage protection is absent')
Reset();observation.targets[2].damageProtected=1;Tick(0)
Check(calls.target==1 and calls.fire==true,
      'a protected low-HP target yields immediately to another legal enemy')
Reset();observation.targets={Target(2,200,1000)}
local protected=observation.targets[1];protected.damageProtected=1
protected.pos={x=1000,y=100,z=0};protected.groundPos={x=1000,y=0,z=0};Tick(0)
Check(calls.fire==false and calls.aim==2 and calls.target==2 and calls.moves>0 and
      calls.mode==UNIT_MOVE_EVENT_MOVE and (calls.positiveJumps or 0)==0,
      'a sole protected target is faced and circled on foot without invulnerable attack output')
Reset();observation.targets={Target(2,200,3000)}
protected=observation.targets[1];protected.damageProtected=1
protected.pos={x=3000,y=100,z=0};protected.groundPos={x=3000,y=0,z=0};Tick(0)
Check(calls.fire==false and calls.routes==1 and calls.routeX>1700 and calls.routeX<2000 and
      calls.mode==UNIT_MOVE_EVENT_MOVE and SDGO_BattleAI_Universal.states[20].movementIntent,
      'a distant protected target uses native walking navigation to a weapon-range staging point')
Reset();observation.targets={Target(2,200,100)}
protected=observation.targets[1];protected.damageProtected=1
protected.pos={x=100,y=100,z=0};protected.groundPos={x=100,y=0,z=0};Tick(0)
Check(calls.fire==false and calls.direction==UNIT_MOVE_DIR_BACKWARD and calls.mode==UNIT_MOVE_EVENT_MOVE,
      'a protected target inside the current weapon spacing causes a fuel-free walking retreat')
Check(calls.lastHandoff==1,'a checked replacement goal releases the old route without stopping the native motor')
local acceptedDirectMoves,acceptedDirectionQueries=calls.moves,calls.safeDirections
calls.keepDirect=1;Tick(16)
Check(calls.moves==acceptedDirectMoves and calls.safeDirections==acceptedDirectionQueries,
      'an active native relative segment keeps its progress instead of being rebuilt on every protected-target decision')
Reset();observation.targets={Target(2,200,100)};calls.directAdmission=0
protected=observation.targets[1];protected.damageProtected=1
protected.pos={x=100,y=100,z=0};protected.groundPos={x=100,y=0,z=0};Tick(0)
Check(calls.moves==0 and not calls.recordDirect and not calls.safeDirections,
      'native movement permission is checked before issuing any relative movement or replacing its motor transaction')
Reset();observation.targets={Target(2,200,100)}
protected=observation.targets[1];protected.damageProtected=1
protected.pos={x=100,y=100,z=0};protected.groundPos={x=100,y=0,z=0}
calls.safeDirectionResult=-1;Tick(0);Tick(450)
Check(not SDGO_BattleAI_Universal.states[20].recovering and calls.recoveryMode==0 and calls.moves==0 and calls.routes>0,
      'a protected-target step rejected by geometry replans without claiming a motor lease')
Tick(700);Tick(950)
Check(calls.routes>0 and calls.routeId==2 and calls.fire==false,
      'blocked protected-target positioning replans toward known terrain without shooting the invulnerable enemy')
Reset();observation.targets={Target(2,200,1000)};Tick(0)
observation.targets[1].damageProtected=1;observation.targets[1].visible=0;calls.fire=nil
priorPatrolMoves=calls.moves;priorPatrolSafety=calls.safeDirections or 0;Tick(1)
Check(SDGO_BattleAI_Universal.states[20].memory[2]==nil and calls.fire==false and calls.aim==0 and
      calls.moves==priorPatrolMoves and calls.explores==1 and
      not calls.patrol,
      'live protection clears stale memory and searches public routes without an invulnerable blind chase')
Reset();Tick(0)
observation.targets[2].damageProtected=1;observation.meleeBusy=1;observation.selectedSlot=0
calls.fire=nil;calls.meleeGate=nil;Tick(1)
Check(calls.target==1 and calls.fire==nil and not calls.releaseIntent and calls.meleeGate==1,
      'a protected held melee target suppresses continuation without forcing the current action through Neutral')
observation.meleeBusy=0;Tick(2)
Check(calls.meleeGate==0 and calls.switch==1,
      'protected-target melee suppression releases for the first legal post-animation weapon request')
observation.selectedSlot=1;Tick(3)
Check(calls.fire==true,'retargeted ranged fire starts on the first committed post-protection weapon frame')
Reset();observation.targets={Target(2,200,1000)};Tick(0)
observation.targets[1].damageProtected=1;observation.rangedBusy=1;observation.weapons[2].active=1
calls.fire=nil;Tick(1)
Check(calls.fire==nil and calls.releaseIntent==1 and calls.aim==2,
      'an active native ranged state clears held intent without queuing Neutral when its sole target is protected')
DefensiveSpecial();observation.targets[2].damageProtected=1;now=1;calls.switch=nil;calls.fire=nil
SDGO_BattleAI_ProfileUpdate(npc)
Check(calls.switch==1 and calls.releaseIntent==1 and calls.fire==nil,
      'a pending special safely returns to its ordinary weapon when native target protection begins')
Reset();observation.targets={Target(2,200,1000)}
protected=observation.targets[1];protected.damageProtected=1;protected.hurt=1
protected.pos={x=1000,y=100,z=0};protected.groundPos={x=1000,y=0,z=0};Tick(0)
protected.damageProtected=0;calls.fire=nil;Tick(1)
Check(calls.fire==true and calls.target==2,
      'protection expiry resumes attack immediately even while ordinary target hit-stun remains active')

for _,difficulty in pairs({1,2}) do
  Reset({Difficulty=difficulty});observation.moving=0;observation.targets[2].rangedFiring=1
  Tick(0)
  for time=100,400,100 do Tick(time) end
  Check(SDGO_BattleAI_Universal.states[20].recovering and calls.recoveryMode==1,
        'repeated policy movement without a native moving flag still accumulates horizontal stagnation: '..difficulty)
end

Reset();observation.targets[2].rangedFiring=1;Tick(0)
local previousBoosts=calls.dashes or 0;observation.moving=1;observation.boostFraction=0.1;Tick(1)
Check(calls.mode==UNIT_MOVE_EVENT_MOVE and calls.jumpSeconds==0 and (calls.dashes or 0)==previousBoosts,
      'fuel exhaustion releases held thrust and lift before the next lateral-switch timer')
Reset({Difficulty=1});observation.selectedSlot=0;observation.targets={Target(1,2000,900)}
Tick(0)
Check(calls.switch==1 and calls.routes>0 and calls.fire==false,
      'uncommitted ranged switch approaches an enemy instead of circling forever')
Reset({Difficulty=1});observation.weapons[3]=Weapon(2,'hitscan',1400,10,500)
observation.selectedSlot=2;observation.targets={Target(1,2000,900)}
Tick(0)
Check(calls.switch==1 and calls.fire==true,
      'a pending better weapon does not silence the currently bound legal gun')
local submitted=nil
SDGO_BattleAI_RequestWeapon=function(slot) submitted=slot;return 1 end
Tick(1)
Check(submitted==1 and calls.fire==true,'native request bridge keeps actual-slot firing while waiting for commit')
SDGO_BattleAI_RequestWeapon=nil

Reset({Difficulty=1});observation.meleeRole=1;observation.targets={Target(1,5000,900)}
observation.targets[1].pos={x=900,y=0,z=0};observation.targets[1].groundPos={x=900,y=0,z=0}
Tick(0)
Check(calls.fire==true and calls.advances==1 and calls.advanceX==900,
      'a melee-role unit closes from gun range while retaining legal ranged fire')
Reset({Difficulty=1});observation.meleeRole=1;observation.targets={Target(1,5000,200)}
Tick(0)
Check(calls.switch==0 and calls.fire==true,
      'a melee-role unit requests melee at a close opportunity while its bound gun remains legal')
Reset({Difficulty=1});observation.meleeRole=1;observation.targets={Target(1,5000,200)}
observation.rangedBusy=1;observation.weapons[2].active=1;observation.weapons[2].movingShot=0
Tick(0)
Check(calls.switch==nil and calls.fire==nil and calls.releaseIntent==1,
      'a melee-role opportunity stops future held pulses without interrupting a locked ranged action')
observation.rangedBusy=0;Tick(1)
Check(calls.switch==0,
      'a melee-role unit requests melee on the first decision after the ranged action finishes naturally')
Reset({Difficulty=1});observation.meleeRole=1;observation.targets={Target(1,5000,900)}
observation.targets[1].pos={x=900,y=0,z=0};observation.targets[1].groundPos={x=900,y=0,z=0}
observation.rangedBusy=1;observation.weapons[2].active=1;observation.weapons[2].movingShot=0
Tick(0)
Check(calls.fire==true and not calls.advances,
      'a stationary ranged action retains its native motor lock before melee-role closing resumes')
Reset({Difficulty=1});observation.meleeRole=1
observation.weapons[2].range=3500
observation.targets={Target(1,5000,300),Target(2,1,2500)}
Tick(0)
Check(calls.target==1,
      'a melee-role unit prefers the nearby engagement band before far low-HP focus fire')
Reset({Difficulty=1});observation.meleeRole=1;observation.selectedSlot=0
observation.targets={Target(1,5000,100)};observation.meleePressure=1
Tick(0)
Check(calls.switch==1 and calls.direction==UNIT_MOVE_DIR_BACKWARD and calls.fire==false,
      'melee pressure still forces a melee-role unit to disengage and request ranged fire')
Reset({Difficulty=1});observation.meleeRole=1;calls.advanceResult=0
observation.targets={Target(1,5000,900)}
observation.targets[1].pos={x=900,y=0,z=0};observation.targets[1].groundPos={x=900,y=0,z=0}
Tick(0)
Tick(100)
Check(calls.advances==1 and calls.target==1 and calls.fire==true and not calls.stop,
      'a failed melee advance is throttled without excluding an attackable target or repeatedly stopping its motor')
Tick(800)
Check(calls.advances==1 and SDGO_BattleAI_Universal.states[20].recovering and calls.moves>0 and calls.fire==true,
      'a failed melee advance starts bounded recovery while its legal gun keeps firing')
Reset({Difficulty=1});observation.meleeRole=1;observation.targets={Target(1,5000,200)}
observation.targets[1].rangedVisible=1;observation.targets[1].meleeVisible=0
Tick(0)
Check(calls.switch~=0 and calls.fire==true,
      'ranged line of sight alone cannot authorize a melee strike through its stricter collision path')
Reset({Difficulty=1});observation.meleeRole=1;observation.targets={Target(1,5000,200)}
observation.targets[1].rangedVisible=0;observation.targets[1].meleeVisible=1
Tick(0)
Check(calls.switch==0 and calls.fire==false,
      'melee line of sight alone selects melee without firing the bound gun through cover')
Reset({Difficulty=1});observation.rangedBusy=1;observation.weapons[2].active=1
observation.targets={Target(1,5000,200)}
observation.targets[1].rangedVisible=0;observation.targets[1].meleeVisible=1
Tick(0)
Check(calls.fire==nil and calls.releaseIntent==1 and calls.aim==0,
      'an active native ranged state safely releases held fire when only melee line of sight remains')
Reset({Difficulty=1});observation.targets={Target(1,5000,5000)}
observation.targets[1].rangedDistance=900;observation.targets[1].meleeDistance=5000
observation.targets[1].rangedVisible=1;observation.targets[1].meleeVisible=0
Tick(0)
Check(calls.target==1 and calls.fire==true,
      'typed ranged distance and line of sight allow legal output outside the navigation-map distance')
Reset();observation.targets[1].hp=0;observation.targets[1].alive=0
observation.targets[2].pos={x=1000,y=0,z=0};observation.targets[2].groundPos={x=1000,y=0,z=0}
Tick(0)
local heldState=SDGO_BattleAI_Universal.states[20]
heldState.weave={stage='shoot',target=2,started=0,shots=0,goal=1}
observation.targets[2].visible=0
observation.targets[2].pos={x=3000,y=0,z=0};observation.targets[2].groundPos={x=3000,y=0,z=0}
Tick(100)
Check(calls.routeX==1000 and calls.routeId==2,
      'a weave target that loses line of sight is pursued only at its frozen last-seen point')
Reset({Difficulty=1});observation.meleeRole=1;observation.targets={Target(1,5000,900)}
observation.targets[1].rangedDistance=900;observation.targets[1].meleeDistance=200
observation.targets[1].rangedVisible=1;observation.targets[1].meleeVisible=1
Tick(0)
Check(calls.switch==0 and calls.fire==true,
      'typed melee distance admits the close melee opportunity while the bound gun stays legal')
Reset({Difficulty=1});observation.meleeRole=1;observation.targets={Target(1,5000,900)}
observation.targets[1].pos={x=900,y=150,z=0};observation.targets[1].groundPos={x=5000,y=0,z=0}
Tick(0)
Check(calls.advances==1 and calls.advanceX==900,
      'melee fallback closes on a visible combat point instead of an out-of-map large-target root')
Reset({Difficulty=1});observation.targets={Target(1,5000,800)}
observation.weapons[2].cycleMs=0
observation.weapons[3]=Weapon(2,'projectile',1800,600,200)
Tick(0)
Check(calls.switch==2,
      'an unspecified zero native cycle does not masquerade as an impossibly fast ordinary weapon')
Reset({Difficulty=1});observation.weapons[1].range=250;observation.weapons[2].range=500
observation.weapons[4]=Weapon(3,'other',5000,999999,1)
Tick(0)
Check(calls.target==1 and calls.switch~=3,
      'the special or unknown fourth slot never expands ordinary range or competes in weapon selection')
Reset({Difficulty=1});observation.weapons={Weapon(2,'opaque',1800,700,200)}
observation.weapons[1].ordinary=1;observation.weapons[1].attackStyle=0;observation.selectedSlot=2
observation.targets={Target(1,5000,800)}
Tick(0)
Check(calls.target==1 and calls.fire==true,
      'an affirmatively classified opaque ordinary weapon remains usable on an unknown scripted unit')
Reset({Difficulty=1});observation.weapons={Weapon(2,'opaque',1800,700,200)}
observation.weapons[1].ordinary=1;observation.weapons[1].attackStyle=2;observation.selectedSlot=2
observation.targets={Target(1,5000,800)}
Tick(0)
Check(calls.fire==false and calls.aim==0,
      'attack-style two remains excluded even if an inconsistent opaque record claims ordinary')
for difficulty=1,2 do
  Reset({Difficulty=difficulty});observation.hurt=1;observation.routeActive=1
  for time=0,10 do Tick(time) end
  Check(calls.fire==nil and not calls.stop and not calls.releaseIntent,
        'native captured/hurt control receives no repeated attack-off or movement-stop requests: '..difficulty)
  observation.hurt=0;observation.routeActive=0;Tick(11)
  Check(calls.fire==true,
        'the first natively released victim decision resumes legal ordinary attack: '..difficulty)

end
for difficulty=1,2 do
  Reset({Difficulty=difficulty});observation.selectedSlot=0;observation.meleeRole=1
  observation.targets={Target(1,100,100),Target(2,5000,800)}
  observation.defenceMoving=1;observation.routeActive=1;calls.staticRouteObservation=true
  Tick(0)
  Check(calls.switch==1 and calls.meleeGate==1,
        'crossfire escape requests a ranged weapon instead of retaining the previous sword: '..difficulty)
  observation.selectedSlot=1;calls.fire=nil;Tick(1)
  Check(calls.fire==true and calls.aim==1 and observation.routeActive==1,
        'acknowledged mobile gun fires during the existing defensive retreat: '..difficulty)

  Reset({Difficulty=difficulty});observation.defenceMoving=1;observation.routeActive=1
  observation.targets={Target(1,5000,700)}
  observation.weapons[3]=Weapon(2,'hitscan',2200,4000,100);observation.weapons[3].movingShot=0
  Tick(0)
  Check(not calls.switch and calls.fire==true,
        'retreat keeps an immediately fireable mobile gun rather than swapping to a stronger fixed gun: '..difficulty)

  Reset({Difficulty=difficulty});observation.defenceMoving=1;observation.routeActive=1
  observation.targets={Target(1,1,200),Target(2,5000,900)}
  observation.targets[1].rangedVisible=0;observation.targets[1].meleeVisible=1
  observation.targets[2].rangedVisible=1;observation.targets[2].meleeVisible=0
  Tick(0)
  Check(calls.target==2 and calls.fire==true,
        'defensive ranged response selects the visible shootable enemy instead of a sword-only target: '..difficulty)

  Reset({Difficulty=difficulty});observation.meleeRole=1;observation.selectedSlot=0
  observation.targets={Target(1,5000,1200)};observation.targets[1].pos={x=1200,y=0,z=0}
  observation.moving=1;Tick(0)
  observation.defenceMoving=1;observation.routeActive=1;calls.switch=nil;calls.fire=nil;Tick(1500)
  Check(SDGO_BattleAI_Universal.states[20].recovering and calls.switch==1 and not calls.fire,
        'wall-recovery retreat requests its gun immediately but waits for the native binding: '..difficulty)
  observation.defenceMoving=0;observation.movementRecovery=1;calls.switch=nil;Tick(1501)
  Check(calls.switch==1,
        'recovery retries an uncommitted gun after native observation masks defensive movement: '..difficulty)
  observation.selectedSlot=1;calls.fire=nil;Tick(1502)
  Check(calls.fire==true and SDGO_BattleAI_Universal.states[20].recovering,
        'the acknowledged mobile gun fires while bounded wall recovery continues: '..difficulty)

  Reset({Difficulty=difficulty});observation.targets={Target(1,5000,12000)}
  observation.targets[1].groundPos={x=12000,y=0,z=0};Tick(0)
  Check(calls.target==1 and calls.routeId==1 and not calls.fire,
        'a distant visible opponent is pursued without firing beyond native weapon range: '..difficulty)

  Reset({Difficulty=difficulty});observation.selectedSlot=0;observation.meleeRole=1
  observation.targets={Target(1,5000,5000)}
  local seen=observation.targets[1]
  seen.pos={x=0,y=0,z=5000};seen.perceptionVisible=1;seen.rangedVisible=0;seen.meleeVisible=0
  Tick(0)
  Check(calls.target==1 and not calls.fire and (calls.routes>0 or (calls.advances or 0)>0),
        'body visibility acquires and pursues a distant enemy while the selected knife has no gun origin: '..difficulty)
  observation.selectedSlot=1;seen.distance=1200;seen.rangedVisible=1;Tick(1)
  Check(calls.fire==true,
        'a genuinely bound gun resumes firing from its own visible native origin: '..difficulty)

  Reset({Difficulty=difficulty});observation.selectedSlot=0;observation.meleeRole=1
  observation.weapons={Weapon(0,'melee',800,1000,600)}
  observation.targets={Target(1,5000,5000)}
  seen=observation.targets[1];seen.pos={x=0,y=0,z=5000}
  seen.perceptionVisible=1;seen.rangedVisible=0;seen.meleeVisible=0
  Tick(0)
  Check(calls.target==1 and not calls.fire and (calls.advances or 0)>0,
        'a melee-only loadout closes on a body-visible opponent without any ranged-origin dependency: '..difficulty)
end
for _,difficulty in pairs({1,2}) do
  Reset({Difficulty=difficulty});observation.selectedSlot=0;observation.meleeRole=1
  observation.weapons={Weapon(0,'melee',800,1000,600),Weapon(1,'melee',800,2000,600)}
  observation.targets={Target(1,5000,1800)};observation.targets[1].pos={x=0,y=0,z=1800}
  calls.routeResult=0;calls.advanceResult=0
  Tick(0);Tick(100)
  Check(calls.moves==0 and not calls.fire,'a rejected pursuit does not invent movement or an out-of-range hit: '..difficulty)
  Tick(200)
  Check(SDGO_BattleAI_Universal.states[20].recovering and calls.recoveryMode==1 and
        calls.moves>0 and calls.safeDirections>0 and calls.native==1,
        'failed navigation retains pursuit demand so bounded safe recovery can run without stock AI: '..difficulty)
end
for _,difficulty in pairs({1,2}) do
  Reset({Difficulty=difficulty});observation.selectedSlot=0;observation.meleeRole=1
  observation.weapons={Weapon(0,'melee',800,1000,600)}
  observation.targets={Target(1,5000,1800)};observation.targets[1].pos={x=0,y=0,z=1800}
  calls.routeResult=0;calls.advanceResult=0
  Tick(0);Tick(200)
  Check(SDGO_BattleAI_Universal.states[20].recovering and calls.moves>0 and calls.safeDirections>0,
        'a stationary rejected pursuit starts safe recovery before one second: '..difficulty)
  observation.moving=1
  local recoveryMoves,recoveryRoutes=calls.moves,calls.routes
  Tick(699)
  Check(calls.moves==recoveryMoves,
        'native locomotion admission is not restarted by a second recovery step: '..difficulty)
  Tick(700)
  Check(not SDGO_BattleAI_Universal.states[20].recovering and calls.routes>recoveryRoutes,
        'a recovery step with no displacement requests a planned route within the idle budget: '..difficulty)
end
for _,difficulty in pairs({1,2}) do
  Reset({Difficulty=difficulty});observation.selectedSlot=0;observation.meleeRole=1
  observation.weapons={Weapon(0,'melee',800,1000,600)}
  observation.targets={Target(1,5000,3000)};observation.targets[1].groundPos={x=0,y=0,z=3000}
  calls.advanceResult=0;calls.routeResult=2;calls.staticRouteObservation=true
  Tick(0)
  Check(calls.routes>0 and calls.native==1 and SDGO_BattleAI_Universal.states[20].movementIntent,
        'a body-blocked direct melee advance proceeds through incremental map navigation: '..difficulty)
end
Reset();observation.targets={Target(1,1000,3000)}
local shared=observation.targets[1];shared.visible=0;shared.teamVisible=1;shared.teamSource=40
shared.pos={x=3000,y=100,z=0};shared.groundPos={x=3000,y=0,z=0}
Tick(0)
Check(calls.target==1 and calls.routes>0 and calls.fire==false and calls.aim==0,
      'an ally sighting immediately starts pursuit without authorizing a shot through the observer wall')
shared.teamVisible=0;shared.groundPos={x=4500,y=0,z=0};shared.pos={x=4500,y=100,z=0}
observation.pos={x=50,y=0,z=0}
Tick(800)
Check(calls.routeX==3000 and calls.fire==false,
      'a lost ally sighting pursues the shared last-seen point rather than the hidden live position')
shared.visible=1;shared.rangedVisible=1;shared.distance=900;shared.rangedDistance=900
Tick(801)
Check(calls.fire==true,'own fresh weapon visibility admits fire after supporting an ally sighting')
Reset();observation.targets={Target(1,1000,3000)}
shared=observation.targets[1];shared.visible=0;shared.teamVisible=1;shared.teamSource=40;shared.attackable=0
shared.groundPos={x=3000,y=0,z=0};shared.pos={x=3000,y=100,z=0};Tick(0)
Check(calls.target==1 and calls.routes>0 and calls.fire==false,
      'a team-visible contact can be approached while the observer lacks native attack permission')
Reset({Difficulty=1});observation.moving=1;Tick(0)
for step=1,10 do observation.pos={x=step*5,y=0,z=0};Tick(step*100) end
Check(not SDGO_BattleAI_Universal.states[20].recovering,
      'small genuine horizontal steps do not trigger the stationary-controller watchdog')
Reset({Difficulty=1});observation.moving=1;observation.pos={x=0,y=500,z=0}
observation.targets={Target(1,1000,5000)};Tick(0)
for step=1,10 do observation.pos={x=0,y=500-step*50,z=0};Tick(step*100) end
Check(not SDGO_BattleAI_Universal.states[20].recovering,
      'a genuine vertical descent is route progress and does not restart horizontal recovery mid-fall')
Reset({Difficulty=1});observation.moving=1;observation.targets={Target(1,1000,5000)};Tick(0)
for step=1,20 do
  local phase=step;while phase>=10 do phase=phase-10 end
  local height=phase<=5 and phase*50 or (10-phase)*50
  observation.pos={x=0,y=height,z=0};Tick(step*100)
end
Check(SDGO_BattleAI_Universal.states[20].verticalLowY==0 and SDGO_BattleAI_Universal.states[20].verticalHighY==250 and
      SDGO_BattleAI_Universal.states[20].recoveryAt>0,
      'repeated vertical hopping at the same wall cannot refresh either height bound or defeat recovery')
Reset({Difficulty=1});observation.targets={Target(1,1000,5000)}
observation.targets[1].visible=0;Tick(0)
for step=1,25 do observation.pos={x=step*0.02,y=0,z=0};Tick(step*16) end
Check(SDGO_BattleAI_Universal.states[20].recovering,
      'sub-threshold collision jitter cannot accumulate into false movement and postpone wall recovery')
Reset({Difficulty=1});observation.moving=1;Tick(0)
observation.targets[1].hp=10;Tick(350)
Check(SDGO_BattleAI_Universal.states[20].recovering and calls.target==1 and calls.fire==true and
      SDGO_BattleAI_Universal.states[20].target==1,
      'wall recovery binds a newly selected visible opponent and retains legal fire during its movement')
Reset({Difficulty=1});Tick(0)
observation.nativeTarget=0;observation.attackNeutral=1;calls.target=nil;Tick(1)
Check(calls.target==2 and calls.fire==true,
      'an independently cleared native target is rebound without waiting for the policy opponent to change')
observation.attackNeutral=0;observation.rangedBusy=1;calls.target=nil;Tick(2)
Check(calls.target==nil,'target repair does not rewrite a committed native ranged action')
Reset({Difficulty=1});observation.targets={Target(1,1000,5000)}
observation.targets[1].visible=0;calls.safeDirectionResult=-1;Tick(0)
Tick(350);Tick(600);Tick(850)
Check(calls.explores>1 and calls.moves==0 and calls.recoveryMode==0 and
      not SDGO_BattleAI_Universal.states[20].recovering,
      'failed unseen-enemy side steps hand directly to map exploration without another motor lease')
local acceptedStops,acceptedExplorations=calls.stop,calls.explores
Tick(866)
Check(calls.stop==acceptedStops and calls.explores==acceptedExplorations and calls.recoveryMode==0,
      'a newly accepted map route survives the native movement-admission frames instead of being stopped again')
Reset({Difficulty=1});observation.forcedMoving=1;Tick(0)
Check(calls.native==0 and calls.moves==0 and calls.jumps==0 and calls.fire==true,
      'native map travel retains legal gun output without initialization, motor or jump replacement')
observation.forcedMoving=0;Tick(1)
Check(calls.native==1,'deferred one-time initialization runs after native map travel releases')
Reset({Difficulty=1});observation.transportMotorReserved=1;Tick(0)
Check(calls.native==0 and calls.moves==0 and calls.jumps==0 and calls.fire==true and
      (calls.cancelled or 0)==1,
      'a submitted map action survives ordinary combat cancellation while retaining legal gun output')
observation.transportMotorReserved=0;Tick(1)
Check(calls.native==1,'one-time initialization resumes after the submitted map action releases its motor lease')
Reset({Difficulty=1});observation.transportMotorReserved=1;observation.transportLanding=1
observation.weapons[2].movingShot=0;Tick(0)
Check(calls.fire==false and calls.moves==0 and calls.jumps==0,
      'landing continuation releases a stationary-only gun so its ordinary route motor can resume')
Reset();observation.targets={Target(1,1000,5000)};observation.targets[1].visible=0;Tick(0)
Check(calls.explores==1 and calls.moves==0 and calls.fire==false,
      'an unseen live enemy initiates public-map exploration rather than a local sidestep')
Check(calls.routeMode==UNIT_MOVE_EVENT_DASH,'unseen-enemy exploration requests native boost when fuel permits')
observation.moving=1;observation.routeActive=1
observation.targets[1].distance=1000;observation.targets[1].teamVisible=1
local explorationStops=calls.routeStops or 0
Tick(1)
Check(not SDGO_BattleAI_Universal.states[20].exploring and calls.target==1 and
      (calls.routeStops or 0)==explorationStops,
      'a shared contact replaces exploration without braking the safe native motor')
Reset({Difficulty=1});observation.targets={Target(1,1000,5000)};Tick(0)
observation.transportWaiting=1;Tick(200)
Check(not SDGO_BattleAI_Universal.states[20].recovering and calls.moves==0,
      'a bounded native map notice wait preserves its entrance goal without a recovery sidestep')
observation.transportWaiting=0;Tick(400)
Check(SDGO_BattleAI_Universal.states[20].recovering and calls.moves>0,
      'ending a native map notice wait immediately restores ordinary progress recovery')
observation.transportCompleted=0;Tick(401)
local transported=SDGO_BattleAI_Universal.states[20];transported.repathAt=10000
observation.transportCompleted=1;Tick(402)
Check(transported.repathAt<10000,'a native map arrival clears the old route throttle before the next pursuit')
Reset({Difficulty=1});observation.targets={Target(1,1000,5000)};Tick(0)
Check(calls.routes>0 and calls.routeMode==UNIT_MOVE_EVENT_DASH,
      'Medium pursuit can use native boost instead of always walking')
local pursuitRoutes=calls.routes
observation.boostFraction=0.1;observation.pos={x=1,y=0,z=0};Tick(100)
Check(calls.routeMode==UNIT_MOVE_EVENT_MOVE and calls.routes==pursuitRoutes,
      'fuel reserve changes route motion immediately without waiting for a repath')
Reset();observation.forcedMoving=1;Tick(0)
Check(calls.routeMode==nil,'server-owned map movement is not replaced by route locomotion')
Check(calls.navigationJump==nil,'native map travel also retains its jump-input permission gate')
Reset({Difficulty=1});observation.canJump=0;Tick(0)
Check(calls.navigationJump==1,'enhanced PvP initialization enables the native obstacle-height jump gate')
Tick(1);Check(calls.navigationJump==1,'native automatic jump permission is initialized once per life')
local function Gate()
  return {id=80,hp=1000,alive=1,maxHp=1000,enemy=1,attackable=1,visible=1,
    perceptionVisible=1,rangedVisible=1,meleeVisible=1,mapObstacle=1,
    distance=400,rangedDistance=400,meleeDistance=120,
    pos={x=0,y=100,z=400},groundPos={x=0,y=0,z=400}}
end
Reset();observation.targets={Target(1,5000,3000)};observation.targets[1].visible=0;observation.obstacle=Gate();Tick(0)
Check(calls.target==80 and calls.fire==true and not calls.explores,
      'a real route-blocking destroyable is attacked instead of searching behind the closed gate')
Reset();observation.targets={Target(1,5000,3000)};observation.targets[1].visible=0;observation.obstacle=Gate()
for _,weapon in pairs(observation.weapons) do weapon.ammoReady=0;weapon.active=0 end
Tick(0)
Check(calls.target~=80 and calls.fire==false and calls.explores==1,
      'an unarmed bot searches public routes instead of selecting a closed gate it cannot currently breach')
Reset({Difficulty=1});observation.weapons[2].movingShot=0;observation.moving=1
observation.targets={Target(1,5000,3000)};observation.targets[1].visible=0;observation.obstacle=Gate()
Tick(0);Tick(400)
Check(calls.target==80 and calls.fire==true and not SDGO_BattleAI_Universal.states[20].recovering and calls.recoveryMode==0,
      'a ready stationary-only breaching weapon keeps ordinary attack admission when a closed gate prevents progress')
Reset();observation.selectedSlot=0;observation.weapons={Weapon(0,'melee',250,500,600)}
observation.targets={Target(1,5000,3000)};observation.targets[1].visible=0;observation.obstacle=Gate();Tick(0)
Check(calls.target==80 and calls.fire==true and calls.switch~=3,
      'a melee-only loadout uses ordinary native melee against a blocking gate')
calls.meleeGate=1;observation.pos={x=0,y=0,z=1};Tick(10)
Check(calls.meleeGate==0 and calls.fire==true,
      'a retained blocking gate clears a previous melee-suppression lease before attacking')
Reset();observation.obstacle=Gate();Tick(0)
Check(calls.target==2 and calls.fire==true,
      'a gate does not pull fire away from an already shootable opponent')
Reset();observation.meleeBusy=1;observation.meleeTracking=1;observation.selectedSlot=0
observation.targets={Target(1,5000,3000)};observation.targets[1].visible=0;observation.obstacle=Gate();Tick(0)
Check(calls.meleeGate==1 and calls.cancelTracking==1 and calls.moves==0 and calls.fire==nil,
      'a blocked uncommitted knife chase releases through the native gate before retargeting the door')
observation.meleeBusy=0;observation.meleeTracking=0;Tick(10)
Check(calls.target==80 and calls.meleeGate==0,
      'the tracking-release lease is removed after Neutral so the new gate target can attack')
Reset();observation.targets={};observation.moving=1;Tick(0)
Check(calls.routes==0 and calls.explores==nil and calls.moves==0 and
      calls.stop==1 and calls.fire==false,
      'no opponent and no native objective stops movement and remains idle')
Reset({Difficulty=1});observation.targets={Target(1,5000,1000)}
observation.weapons[2].movingShot=0;observation.movementState=72
observation.movementPending=0;observation.moving=1;observation.routeActive=1;Tick(0)
Check(not calls.stop and not calls.routeStops and calls.fire==true,
      'a ready stationary gun retains native boost startup instead of chaining it immediately into boost end')
Tick(400);observation.movementState=92;Tick(500)
Check(not calls.stop and SDGO_BattleAI_Universal.states[20].stationaryBoostAnchor,
      'a steady boost without its first physical step retains the existing motor rather than inventing progress')
observation.pos={x=5,y=0,z=0};Tick(516)
Check(calls.stop and calls.fire==true and not SDGO_BattleAI_Universal.states[20].stationaryBoostAnchor,
      'the first actual boost step hands a stationary gun back to ordinary braking and fire')
Reset();observation.targets={Target(1,5000,1000)};observation.weapons[2].movingShot=0
observation.movementState=32;observation.movementPending=72;observation.moving=1;Tick(0)
Check(not calls.stop and calls.fire==true,
      'a queued boost start is preserved before its native Entry consumes the existing movement input')
Reset();observation.targets={Target(1,5000,1000)};observation.weapons[2].movingShot=0
observation.movementState=112;observation.moving=1;Tick(0)
Check(calls.stop and not SDGO_BattleAI_Universal.states[20].stationaryBoostAnchor,
      'native boost end keeps its normal stop path without an idle exemption')
Reset();observation.targets={};observation.movementState=72;observation.moving=1;Tick(0)
Check(calls.stop and calls.fire==false,'no remaining opponent still permits standby during boost startup')
for _,kind in ipairs({'hitscan','opaque'}) do
  Reset({Difficulty=1});observation.targets={Target(1,5000,1000)}
  local weapon=Weapon(2,kind,2400,500,300);weapon.ordinary=1;weapon.movingShot=1
  observation.weapons={weapon};observation.selectedSlot=2
  observation.movementState=72;observation.movementPending=0
  observation.moving=1;observation.routeActive=1;Tick(0)
  Check(calls.moves==0 and calls.routes==0 and not calls.stop and calls.fire==true,
        'a mobile '..kind..' gun preserves admitted boost startup before choosing another strafe')
  Tick(400);observation.movementState=92;Tick(500)
  Check(calls.moves==0 and SDGO_BattleAI_Universal.states[20].stationaryBoostAnchor,
        'a mobile '..kind..' gun waits for a physical boost step without crediting animation as movement')
  observation.pos={x=5,y=0,z=0};Tick(516)
  Check(calls.fire==true and not SDGO_BattleAI_Universal.states[20].stationaryBoostAnchor,
        'a mobile '..kind..' gun resumes ordinary moving-fire decisions after its first boost step')
end
local function RangedOther()
  return {unitId=999998,allowed=1,weapons={Weapon(0,'hitscan',2400,500,300)}}
end
for _,difficulty in ipairs({1,2}) do
  Reset({Difficulty=difficulty});observation.targets={Target(1,5000,100)}
  observation.unitId=13012;observation.weapons=RangedOther().weapons;observation.selectedSlot=0
  local knife=Weapon(0,'melee',250,1500,300)
  local dryGun=Weapon(1,'hitscan',2400,500,300);dryGun.ammoReady=0;dryGun.ready=0
  observation.otherForm={unitId=13011,allowed=1,weapons={knife,dryGun}}
  Tick(0)
  Check(calls.transforms==1,'a close target admits the stronger native melee form before testing dry-gun reversal')
  observation.unitId=13011;observation.alternate=1;observation.formRevision=1
  observation.weapons={knife,dryGun};observation.otherForm=RangedOther()
  Tick(100)
  calls.fire=nil;Tick(1101)
  Check(calls.transforms==1 and calls.fire==true,
        'an in-range loaded knife keeps attacking after form dwell even when that form has an empty rifle')
end
for _,difficulty in ipairs({1,2}) do
  Reset({Difficulty=difficulty});observation.targets={Target(1,5000,1000)}
  observation.weapons={Weapon(0,'melee',250,1200,600)};observation.selectedSlot=0
  observation.otherForm=RangedOther();Tick(0)
  Check(calls.transforms==1 and calls.fire==nil,
        'a distant opponent makes a melee-only form request its native ranged form')
  observation.transforming=1;observation.weapons=nil;observation.targets=nil
  local stops=calls.stop or 0;local cancelled=calls.cancelled or 0
  Tick(20)
  Check((calls.stop or 0)==stops and (calls.cancelled or 0)==cancelled and calls.fire==nil,
        'native transformation handoff tolerates an incomplete weapon sample without stopping either controller')
  observation.transforming=0;observation.unitId=999998;observation.alternate=1
  observation.formRevision=1;observation.weapons=RangedOther().weapons
  observation.targets={Target(1,5000,1000)};Tick(100)
  Check(calls.fire==true and calls.aim==1 and calls.switch~=1,
        'the committed ranged-only form immediately fires its actual slot instead of retaining the old knife role')
  observation.otherForm={unitId=999999,allowed=1,weapons={Weapon(0,'melee',250,5000,100)}}
  observation.targets[1].distance=100;Tick(200)
  Check(calls.transforms==1,'a new form has a bounded dwell instead of oscillating on the next decision')
end
Reset();observation.targets={Target(1,5000,1000)}
for _,w in pairs(observation.weapons) do w.ammoReady=0;w.ready=0 end
observation.otherForm=RangedOther();Tick(0)
Check(calls.transforms==1,'empty current-form weapons select another form with real ammunition')
for _,difficulty in ipairs({1,2}) do
  Reset({Difficulty=difficulty});observation.targets={Target(1,5000,1000)}
  observation.unitId=13012;observation.weapons=RangedOther().weapons;observation.selectedSlot=0
  observation.weapons[1].ammoReady=0;observation.weapons[1].ready=0
  local knife=Weapon(0,'melee',250,1500,300)
  local dryGun=Weapon(1,'hitscan',2400,500,300);dryGun.ammoReady=0;dryGun.ready=0
  observation.otherForm={unitId=13011,allowed=1,weapons={knife,dryGun}}
  Tick(0)
  Check(not calls.transforms and calls.routes>0,
        'an empty ranged form pursues instead of switching to an out-of-range knife and empty rifle')
  observation.targets[1].distance=100;Tick(16)
  Check(calls.transforms==1,
        'the same empty ranged form can select that loaded knife once its target actually enters melee range')
  Reset({Difficulty=difficulty});observation.targets={Target(1,5000,2000)}
  observation.unitId=13012;observation.weapons=RangedOther().weapons;observation.selectedSlot=0
  observation.weapons[1].ammoReady=0;observation.weapons[1].ready=0
  observation.otherForm={unitId=13011,allowed=1,weapons={Weapon(0,'melee',250,1500,300),Weapon(1,'hitscan',1200,500,300)}}
  Tick(0)
  Check(not calls.transforms and calls.routes>0,
        'a loaded but shorter ranged peer does not trigger a dry-gun reversal outside its own reach')
  observation.weapons[1].ammoReady=1;observation.weapons[1].ready=1;Tick(100)
  Check(not calls.transforms and calls.fire==true,
        'the retained ranged form resumes actual fire when its native ammunition becomes available')
end
Reset();observation.targets={Target(1,5000,1000)}
observation.weapons[2].ammoReady=0;observation.weapons[2].ready=0
observation.otherForm=RangedOther();Tick(0)
Check(calls.transforms==1,'an empty rifle selects a loaded ranged form even while an unlimited knife remains usable')
Reset();observation.targets={Target(1,5000,1000)}
observation.weapons={Weapon(0,'melee',250,1200,600)};observation.selectedSlot=0
observation.otherForm=RangedOther();observation.otherForm.weapons[1].ammoReady=0
Tick(0)
Check(not calls.transforms and calls.routes>0,'an empty other form does not replace a usable current melee weapon')
Reset();observation.targets={Target(1,5000,100)}
observation.weapons={Weapon(0,'hitscan',2000,300,500)};observation.selectedSlot=0
observation.otherForm={unitId=999998,allowed=1,weapons={Weapon(0,'melee',250,1500,300)}};Tick(0)
Check(calls.transforms==1,'a close engagement can select a substantially stronger ready melee form')
observation.unitId=999998;observation.alternate=1;observation.formRevision=1
observation.weapons={Weapon(0,'melee',250,1500,300),Weapon(1,'hitscan',2000,300,500)}
observation.weapons[2].ammoReady=0;observation.weapons[2].ready=0;observation.selectedSlot=0
observation.otherForm={unitId=999999,allowed=1,weapons={Weapon(0,'hitscan',2000,300,500)}}
Tick(100);Tick(1100)
Check(calls.transforms==1 and calls.fire==true,
      'an in-range melee form does not reverse into a loaded gun form after its dwell')
Reset();observation.targets={Target(1,100,100)}
observation.otherForm={unitId=999998,allowed=1,weapons={Weapon(0,'melee',250,5000,100)}};Tick(0)
Check(not calls.transforms and calls.fire==true,'an available lethal current weapon finishes its target without a needless transformation')
Reset({AutoTransform=0});observation.targets={Target(1,5000,1000)}
observation.weapons={Weapon(0,'melee',250,1200,600)};observation.otherForm=RangedOther();Tick(0)
Check(not calls.transforms,'the Manager automatic-transformation setting is respected')
for _,blocked in ipairs({'hurt','meleeBusy','rangedBusy','specialBusy','forcedMoving','transportMotorReserved'}) do
  Reset();observation.targets={Target(1,5000,1000)}
  observation.weapons={Weapon(0,'melee',250,1200,600)};observation.selectedSlot=0
  observation.otherForm=RangedOther();observation[blocked]=1;Tick(0)
  Check(not calls.transforms,'transformation preserves native action ownership: '..blocked)
end
Reset();observation.targets={Target(1,5000,1000)}
observation.weapons={Weapon(0,'melee',250,1200,600)};observation.selectedSlot=0
observation.otherForm=RangedOther();observation.otherForm.allowed=0;Tick(0)
Check(not calls.transforms and calls.routes>0,'a native transformation restriction retains normal pursuit')
Reset();observation.targets={Target(1,5000,1000)}
observation.weapons={Weapon(0,'melee',250,1200,600)};observation.selectedSlot=0
observation.otherForm=RangedOther();calls.transformQueued=0;Tick(0);Tick(100)
Check(calls.transforms==1 and calls.routes>0,'a rejected transform request keeps combat pursuit running with a bounded retry')
Tick(500)
Check(calls.transforms==2,'a rejected request can be retried without inventing a form acknowledgement')
Reset();observation.formRevision=1;Tick(0)
local formState=SDGO_BattleAI_Universal.states[20]
formState.meleeAdvanceTarget=55;formState.meleeAdvanceAt=9999;formState.recoverUntil=9999
formState.recovering=true;formState.requestedSlot=2;formState.repathAt=9999
observation.formRevision=2;observation.weapons={Weapon(0,'hitscan',2000,500,300)}
observation.selectedSlot=0;calls.switch=nil;Tick(100)
Check(formState.meleeAdvanceTarget==nil and not formState.recovering and
      formState.requestedSlot==nil and formState.meleeAdvanceAt==0 and calls.fire==true,
      'a committed weapon-layout revision clears stale knife pursuit, switch and recovery state before firing')
-- One loaded room policy must follow the current unit, not cache the last Ace.
local currentDifficulty=0
SDGO_BattleAI_Difficulty=function() return currentDifficulty end
Reset({Difficulty=0,GenericMode=1});Tick(0)
Check(calls.native==1 and calls.target==nil,
      'an ordinary Easy unit retains its native controller with an Ace-capable policy loaded')
currentDifficulty=2;Tick(100)
Check(calls.native==2 and calls.target==2 and calls.fire==true,
      'the next Hard-profile unit immediately uses enhanced AI without reloading the room policy')
currentDifficulty=0;Tick(200)
Check(calls.native==3,
      'an ordinary Easy unit after an Ace immediately returns to its own native controller')
SDGO_BattleAI_Difficulty=nil
UNIT_MOVE_EVENT_MOVE=1;UNIT_MOVE_EVENT_DASH=4
local enumOk,enumError=pcall(dofile,'mods/battle_ai/universal_ai.lua')
Check(not enumOk and string.find(tostring(enumError),'native locomotion enum mismatch'),
      'a mismatched native locomotion contract is rejected rather than silently issuing stop commands')
UNIT_MOVE_EVENT_MOVE=2;UNIT_MOVE_EVENT_DASH=3
Reset({ReactionMs=0});observation.targets={Target(2,100,100)};observation.selectedSlot=0
observation.meleeBusy=1;observation.meleeSwinging=1;observation.meleePressure=1;observation.defenceMoving=1
Tick(0)
Check(calls.meleeGate==0 and calls.cancelTracking==0,
      'meleePressure or defenceMoving never raises MeleeGate mid-swing when not weaving')
print(string.format('ALL %d UNIVERSAL CONTROLLER CHECKS PASSED (Lua 5.0)',checks))
