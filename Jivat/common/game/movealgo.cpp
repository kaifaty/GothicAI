#include "movealgo_internal.h"
#include "game/gamerules.h"

#include "physics/dynamicworld.h"
#include "world/objects/interactive.h"
#include "settings.h"
#include "serialize.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <string>
#include <utility>

const float   MoveAlgo::closeToPointThreshold = 40;
const float   MoveAlgo::climbMove             = 55;
const float   MoveAlgo::gravity               = DynamicWorld::gravity;
const float   MoveAlgo::eps                   = 2.f;   // 2-santimeters
const int32_t MoveAlgo::flyOverWaterHint      = 999999;
const float   MoveAlgo::waterPadd             = 15;

MoveAlgo::MoveAlgo(Npc& unit)
  :npc(unit) {
  }

void MoveAlgo::load(Serialize &fin) {
  resetCharacterVirtual();
  bumpReach.reset();
  wallStopping = false;
  traversal.reset();
  npcVirtualInRange = false;
  npcVirtualMobTransition = false;
  fin.read(reinterpret_cast<uint32_t&>(flags));
  fin.read(mulSpeed,fallSpeed,fallCount,climbStart,climbPos0,climbHeight);
  fin.read(reinterpret_cast<uint8_t&>(jmp));

  std::string str;
  fin.read(str);
  portal       = npc.world().physic()->validateSectorName(str);
  fin.read(str);
  formerPortal = npc.world().physic()->validateSectorName(str);

  fin.read(diveStart);
  }

void MoveAlgo::save(Serialize &fout) const {
  fout.write(uint32_t(flags));
  fout.write(mulSpeed,fallSpeed,fallCount,climbStart,climbPos0,climbHeight);
  fout.write(uint8_t(jmp));

  fout.write(portal,formerPortal);
  fout.write(diveStart);
  }

void MoveAlgo::tickMobsi(uint64_t dt) {
  if(npc.interactive()->isStaticState())
    return;

  auto dp = npc.animMoveSpeed(dt);
  if(npc.interactive()->isLadder()) {
    auto mat = npc.interactive()->transform();
    mat.project(dp);
    dp -= npc.interactive()->position();
    } else {
    Tempest::Vec3 ret;
    applyRotation(ret,dp);
    dp = Tempest::Vec3(ret.x, 0, ret.z);
    }

  if(!npc.logicalPhysics() && npc.interactive()->isTrueDoor(npc)) {
    // some tight-door require collision-detection
    npc.tryMove(dp);
    } else {
    // but chair/bed do not :)
    auto pos = npc.position();
    npc.setPosition(pos+dp);
    }
  setState(Run);
  }

bool MoveAlgo::tryMove(float x, float y, float z) {
  DynamicWorld::CollisionTest out;
  return tryMove(x,y,z,out);
  }

bool MoveAlgo::tryMove(float x,float y,float z, DynamicWorld::CollisionTest& out) {
  return tryMove(Tempest::Vec3{x,y,z},out);
  }

bool MoveAlgo::tryMove(const Tempest::Vec3& dp, DynamicWorld::CollisionTest& out) {
  out.trackBodyImpact=Settings::physicsFlags().bodyImpactDamage && npc.hasBodyImpactSpellFlight() && (flags==InAir || flags==Falling);
  if(out.trackBodyImpact) {
    out.bodyImpactVelocity=fallSpeed;
    out.bodyImpactSpeed=0;
    }
  const bool accepted = npc.tryMove(dp,out,movePrefetch!=nullptr ? &movePrefetch->world : nullptr);
  if(out.trackBodyImpact && out.bodyImpactSpeed>0.f)
    npc.recordBodyImpact(out.bodyImpactSpeed,npc.bodyImpactCulprit(),"spell_capsule");
  if(movementTrace!=nullptr)
    movementTrace->collision(dp,accepted,out);
  return accepted;
  }

void MoveAlgo::tickJumpup(uint64_t dt) {
  auto pos   = npc.position();
  auto climb = npc.tryJump();

  if(climb.anim==Npc::Anim::JumpHang)
    climbHeight = pos.y;

  if(pos.y<climbHeight) {
    pos.y       += fallSpeed.y*float(dt);
    fallSpeed.y -= gravity*float(dt);

    pos.y = std::min(pos.y,climbHeight);
    if(!npc.tryTranslate(pos))
      climbHeight = pos.y;
    return;
    }

  Tempest::Vec3 p={}, v={0,0,climbMove};
  applyRotation(p,v);
  p = climbPos0;
  p.y = climbHeight;
  npc.tryTranslate(p);

  if(climb.anim==Npc::Anim::JumpHang) {
    startClimb(climb);
    } else {
    setState(InAir);
    clearSpeed();
    }
  }

void MoveAlgo::tickClimb(uint64_t dt) {
  if(isTraversalActive()) {
    tickTraversal(dt);
    return;
    }
  if(npc.bodyStateMasked()!=BS_CLIMB) {
    //NOTE: climb allows npc to violate collision detection, need to readjust
    npc.owner.rules().fixNpcPosition(npc, 0, 0);
    setState(Run);

    Tempest::Vec3 p={}, v={0,0,climbMove};
    applyRotation(p,v);
    p += climbPos0;
    p.y = climbHeight;
    if(!npc.tryTranslate(p)) {
      // npc.setPosition(Tempest::Vec3(climbPos0.x,climbHeight,climbPos0.z));
      npc.tryTranslate(Tempest::Vec3(climbPos0.x,climbHeight,climbPos0.z));
      npc.tryTranslate(p);
      }
    return;
    }

  auto dp  = animMoveSpeed(dt);
  auto pos = npc.position();

  if(pos.y<climbHeight) {
    pos.y += dp.y;
    pos.y = std::min(pos.y,climbHeight);
    // npc.tryTranslate(pos);
    npc.setPosition(pos);
    }

  pos.x += dp.x;
  pos.z += dp.z;
  // npc.tryTranslate(pos);
  npc.setPosition(pos);
  }

void MoveAlgo::tick(uint64_t dt, MvFlags moveFlg) {
  if(npc.usesSimplifiedMovement()) {
    // Detached native Mobsi ownership has finished before the graph resumes.
    if(npc.interactive()==nullptr)
      npcVirtualMobTransition=false;
    takeRagdollControl();
    if(npc.interactive()!=nullptr)
      tickMobsi(dt);
    else if(npc.logicalPhysics() && !npc.usesGraphMovement() && !npc.isDown()) {
      // Preserve the clip's clock, displacement and target clamp. An actor
      // with no collision cannot run a slide, step or floor query.
      auto delta=npcMoveSpeed(dt,moveFlg);
      delta.y=0.f;
      if(delta.quadLength()>0.f) {
        const auto pos=npc.position();
        if(const auto* opponent=npc.target();opponent && npc.isAttackAnim()) {
          // A lunge loses its controller on departure. Keep the two actors
          // apart so the attacker cannot cross the target before contact.
          auto to=opponent->position()-pos;
          to.y=0.f;
          const float distance=to.length();
          if(Tempest::Vec3::dotProduct(delta,to)>0.f) {
            const float gap=distance-.75f*npc.fightAlgo().baseDistance(npc,*opponent,npc.world().rules());
            delta*=std::clamp(gap/delta.length(),0.f,1.f);
            }
          }
        if(npc.go2.wp && moveFlg!=WaitMove) {
          const auto to=npc.go2.wp->groundPos-pos;
          const float length=std::hypot(to.x,to.z);
          if(length>0.f)
            delta.y=to.y*std::min(1.f,delta.length()/length);
          }
        npc.implSetPosition(pos+delta,true);
        }
      }
    return;
    }
  ++movementTraceSerial;
  MovementTrace trace(*this,dt,moveFlg);
  if(npc.isDown() && (flags==Swim || flags==Dive)) {
    // 'falling' to bottom of the lake
    setState(InAir);
    }

  if(npc.interactive()!=nullptr) {
    resetCharacterVirtual(true);
    tickMobsi(dt);
    return;
    }

  if(npcVirtualMobTransition) {
    const auto& pose = npc.visual.pose();
    // Detach can precede ToStand's last frame. Its root remains animation-owned,
    // just like the seated/bed/kettle clip, until normal standing or movement resumes.
    if(pose.isStanding() || (!pose.hasState(BS_MOBINTERACT) && !pose.hasState(BS_CLIMB)))
      npcVirtualMobTransition = false;
    }

  if(!implTick(dt,moveFlg))
    return;

  if(cache.sector!=nullptr && portal!=cache.sector) {
    formerPortal = portal;
    portal       = cache.sector;
    if(npc.isPlayer() && npc.bodyStateMasked()!=BS_SNEAK) {
      auto& w = npc.world();
      w.sendImmediatePerc(npc,npc,npc,PERC_ASSESSENTERROOM);
      }
    }
  }

void MoveAlgo::clearSpeed() {
  fallSpeed.x = 0;
  fallSpeed.y = 0;
  fallSpeed.z = 0;
  fallCount   = 0;
  virtualJumpVelocity = {};
  }

void MoveAlgo::takeRagdollControl() {
  cancelTraversal();
  // Native bodies replace this movement state machine, including airborne/climbing state.
  // Its stale InAir gate must not block queued script actions after the body settles.
  if(flags==Run && !virtualMovementActive && !virtualBodyOwned && fallCount==0.f &&
     fallSpeed==Tempest::Vec3() && virtualJumpVelocity==Tempest::Vec3() &&
     virtualGroundVelocity==Tempest::Vec3())
    return;
  clearSpeed();
  if(virtualBodyOwned) {
    npc.physic.resetVirtual();
    virtualBodyOwned = false;
    }
  virtualMovementActive = false;
  virtualGroundVelocity = {};
  flags = Run;
  }

void MoveAlgo::enterWaterSwim(float waterY) {
  cancelTraversal();
  clearSpeed();
  if(virtualBodyOwned) {
    npc.physic.resetVirtual();
    virtualBodyOwned = false;
    }
  virtualMovementActive = false;
  virtualGroundVelocity = {};
  setState(Swim);
  emitWaterSplash(waterY);
  }

bool MoveAlgo::addSpellImpulse(const Tempest::Vec3& impulseNs, float massKg, bool reaction) {
  if(npc.isDown() || npc.spellFrozen() || !std::isfinite(massKg) || massKg<=0.f ||
     !std::isfinite(impulseNs.x) || !std::isfinite(impulseNs.y) || !std::isfinite(impulseNs.z) ||
     (flags!=Run && flags!=Falling && flags!=InAir))
    return false;
  if(!npc.setInteraction(nullptr,true))
    return false;
  if(reaction) {
    npc.setAnimAngGet(Npc::Anim::FallDeepB);
    npc.setAnimRotate(0);
    }
  if(fallCount>0.f)
    fallSpeed /= fallCount;
  // N*s / kg gives m/s; the existing movement integrator uses cm/ms.
  fallSpeed += impulseNs*(0.1f/massKg);
  const float speed = fallSpeed.length();
  if(speed>2.f)
    fallSpeed *= 2.f/speed;
  fallCount = 0;
  setState(InAir);
  ++movementImpulseGeneration;
  return true;
  }

bool MoveAlgo::accessDamFly(float dx, float dz, char hitType) {
  if(flags!=Run && flags!=Falling && flags!=InAir)
    return false;

  const auto bs  = npc.bodyStateMasked();
  if(bs==BS_LIE || npc.isDead())
    return false;

  if(!npc.setInteraction(nullptr,true))
    return false;

  if(!npc.setAnimAngGet(hitType=='A' ? Npc::Anim::FallDeepA : Npc::Anim::FallDeepB))
    return false;

  npc.setAnimRotate(0);

  float len = std::sqrt(dx*dx+dz*dz);
  auto  vec = Tempest::Vec3(dx,len*0.5f,dz);
  vec = Tempest::Vec3::normalize(vec);

  fallSpeed = vec*0.75f;
  fallCount = 0;
  setState(InAir);
  ++movementImpulseGeneration;
  return true;
  }

void MoveAlgo::applyRotation(Tempest::Vec3& out, const Tempest::Vec3& dpos) const {
  float mul = mulSpeed;
  if(isDive()) {
    float rot = -npc.rotationYRad();
    float s   = std::sin(rot), c = std::cos(rot);

    out.y = -dpos.length()*s;
    mul   = c*mulSpeed;
    } else {
    out.y = dpos.y;
    }
  float rot = npc.rotationRad()+float(M_PI/2);
  applyRotation(out,dpos,rot);
  out.x *= -mul;
  out.z *= -mul;
  }

void MoveAlgo::applyRotation(Tempest::Vec3& out, const Tempest::Vec3& dpos, float rot) const {
  float s   = std::sin(rot), c = std::cos(rot);
  out.x = (dpos.x*c-dpos.z*s);
  out.z = (dpos.x*s+dpos.z*c);
  }

Tempest::Vec3 MoveAlgo::animMoveSpeed(uint64_t dt) const {
  auto dp = npc.animMoveSpeed(dt);
  if(dp==Tempest::Vec3())
    return dp;
  if(npc.hasStatusEffects())
    dp *= npc.world().statuses().modifiers(&npc).moveSpeedScale;
  Tempest::Vec3 ret;
  applyRotation(ret,dp);
  return ret;
  }

Tempest::Vec3 MoveAlgo::npcMoveSpeed(uint64_t dt, MvFlags moveFlg) {
  auto dp = animMoveSpeed(dt);
  if(moveFlg!=WaitMove) {
    if(npc.go2.npc)
      return go2NpcMoveSpeed(dp,*npc.go2.npc);

    if(npc.go2.wp)
      return go2WpMoveSpeed(dp,npc.go2.wp->position());

    if(npc.go2.flag!=Npc::GT_No)
      return go2WpMoveSpeed(dp,npc.go2.pos);
    }
  return dp;
  }

Tempest::Vec3 MoveAlgo::npcFallSpeed(uint64_t dt) {
  // falling
  if(0.f<fallCount) {
    fallSpeed/=fallCount;
    fallCount = 0.f;
    } else {
    fallSpeed += virtualJumpVelocity;
    }
  virtualJumpVelocity = {};
  return fallSpeed*float(dt);
  }

Tempest::Vec3 MoveAlgo::go2NpcMoveSpeed(const Tempest::Vec3& dp,const Npc& tg) {
  return go2WpMoveSpeed(dp,tg.position());
  }

Tempest::Vec3 MoveAlgo::go2WpMoveSpeed(Tempest::Vec3 dp, const Tempest::Vec3& to) {
  auto  d    = to-npc.position();
  float qLen = (d.x*d.x+d.z*d.z);

  const float qSpeed = dp.x*dp.x+dp.z*dp.z;
  if(qSpeed>0.01f){
    float k = std::sqrt(std::min(qLen,qSpeed)/qSpeed);
    dp.x*=k;
    dp.z*=k;
    }
  return dp;
  }

void MoveAlgo::emitWaterSplash(float y) {
  auto& world = npc.world();

  auto pos = npc.position();
  pos.y = y;

  Tempest::Matrix4x4 at;
  at.identity();
  at.translate(pos);

  Effect e(PfxEmitter(world,"PFX_WATERSPLASH"),"");
  e.setObjMatrix(at);
  e.setActive(true);
  world.runEffect(std::move(e));

  npc.emitSoundEffect("CS_INTRO_WATERSPLASH.WAV",2500,false);
  }

int32_t MoveAlgo::diveTime() const {
  if(!isDive())
    return 0;
  return int32_t(npc.world().tickCount() - diveStart);
  }

bool MoveAlgo::isClose(const Npc& npc, const Npc& p, float dist) {
  float len = npc.qDistTo(p);
  return (len<dist*dist);
  }

bool MoveAlgo::isClose(const Npc& npc, const WayPoint& p) {
  float dist = closeToPointThreshold;
  if(p.useCounter()>1)
    dist += 100; // needed for some peasants on Onars farm
  return isClose(npc,p,dist);
  }

bool MoveAlgo::isClose(const Npc& npc, const WayPoint& p, float dist) {
  auto  dp  = p.groundPos - npc.position();
  float len = dp.quadLength();
  return (len<dist*dist);
  }

bool MoveAlgo::isClose(const Npc& npc, const Tempest::Vec3& p, float dist) {
  auto  dp  = (p - npc.centerPosition());
  float len = dp.quadLength();
  // NOTE: extra check fo vertical only distances:
  //       some repair planks are too high (~5 meters) in the air
  return (len<dist*dist) || Tempest::Vec2(dp.x,dp.z).quadLength() < 1.f;
  }

bool MoveAlgo::startClimb(JumpStatus jump) {
  auto sq = npc.setAnimAngGet(jump.anim);
  if(sq==nullptr)
    return false;

  climbStart  = npc.world().tickCount();
  climbPos0   = npc.position();
  climbHeight = jump.height;

  const float dHeight = (jump.height-climbPos0.y);

  fallSpeed.x = 0.f;
  fallSpeed.y = dHeight/npc.animTime(sq);
  fallSpeed.z = 0.f;
  fallCount   = 0.f;
  virtualJumpVelocity = {};

  if(jump.anim==Npc::Anim::JumpUp && dHeight>0.f){
    setState(JumpUp);
    float t = std::sqrt(2.f*dHeight/gravity);
    fallSpeed.y = gravity*t;
    }
  else if(jump.anim==Npc::Anim::JumpUpMid ||
          jump.anim==Npc::Anim::JumpUpLow) {
    setState(ClimbUp);
    }
  else if(isJumpUp() && jump.anim==Npc::Anim::JumpHang) {
    setState(ClimbUp);
    }
  else {
    return false;
    }
  return true;
  }

void MoveAlgo::startDive() {
  if(!isSwim())
    return;

  if(npc.world().tickCount()-diveStart>1000) {
    setState(Dive);

    auto  pos   = npc.position();
    float pY    = pos.y;
    float chest = canFlyOverWater() ? 0 : waterDepthChest();
    auto  water = waterRay(pos);
    tryMove(0,water-chest-pY,0);
    }
  }

bool MoveAlgo::isFalling() const {
  return flags==Falling;
  }

bool MoveAlgo::isSlide() const {
  return flags==Slide;
  }

bool MoveAlgo::isInAir() const {
  return flags==InAir;
  }

bool MoveAlgo::isJumpUp() const {
  return flags==JumpUp;
  }

bool MoveAlgo::isClimb() const {
  return flags==ClimbUp;
  }

bool MoveAlgo::isInWater() const {
  return flags==InWater;
  }

bool MoveAlgo::isSwim() const {
  return flags==Swim;
  }

bool MoveAlgo::isDive() const {
  return flags==Dive;
  }

void MoveAlgo::setState(State f) {
  if(f==flags)
    return;

#ifndef NDEBUG
  assertStateChange(f);
#endif

  auto isFlyLike = [](State f) {
    return f==InAir || f==Falling || f==Slide || f==Jump || f==JumpUp || f==ClimbUp;
    };

  if(isFlyLike(flags) && !isFlyLike(f)) {
    clearSpeed();
    }

  if((f==Swim) && !(flags==Swim)) {
    auto ws = npc.weaponState();
    npc.setAnim(Npc::Anim::NoAnim);
    if(ws!=WeaponState::NoWeapon && ws!=WeaponState::Fist)
      npc.closeWeapon(true);
    npc.dropTorch(true);
    }

  if((f==Dive) && !(flags==Dive)) {
    npc.setDirectionY(-40);
    }
  if((f==Dive) != (flags==Dive)) {
    diveStart = npc.world().tickCount();
    }

  flags = f;
  if(f==InAir)
    npc.world().noteNpcRagdollPrepare(npc);
  }

void MoveAlgo::assertStateChange(State f) {
  const bool dead = npc.isDead();
  // release build quirks
  (void)f;
  (void)dead;
  // assert possible transitions
  switch(flags) {
    case Run:
      break;
    case InAir:
      assert(f==Run || f==Falling || f==InWater || f==Swim || f==Dive);
      break;
    case Falling:
      assert(f==Run || f==InAir || f==InWater || f==Swim || f==Dive);
      break;
    case Slide:
      break;
    case Jump:
      assert(f==Run || f==InAir || f==Falling || f==Swim || f==Dive);
      break;
    case JumpUp:
      assert(f==Run || f==InAir || f==ClimbUp);
      break;
    case ClimbUp:
      assert(f==Run || f==InAir);
      break;
    case InWater:
      assert(f==Run || f==InAir || f==Slide || f==Jump || f==JumpUp || f==Swim || f==Dive);
      break;
    case Swim:
      assert(f==Run || f==InAir || f==InWater || f==Dive);
      break;
    case Dive:
      assert(f==InAir || f==Swim || f==InWater);
      break;
    }

  // should be alive to transition into those states
  switch(f) {
    case Slide:
    case Jump:
    case JumpUp:
    case Swim:
    case Dive:
    case ClimbUp:
    case Falling:
      assert(!dead);
      break;
    case Run:
    case InAir:
    case InWater:
      break;
    }
  }

bool MoveAlgo::slideDir() const {
  float a = std::atan2(fallSpeed.x,fallSpeed.z);
  float b = npc.rotationRad();

  auto s = std::sin(a-b);
  return s>0;
  }

bool MoveAlgo::testMoveDirection(const Tempest::Vec3& dp, const Tempest::Vec3& dir) const {
  Tempest::Vec3 tr, tr2;
  applyRotation(tr,dir);
  tr2 = Tempest::Vec3::normalize(dp);
  return Tempest::Vec3::dotProduct(tr,tr2)>0.8f;
  }

bool MoveAlgo::isForward(const Tempest::Vec3& dp) const {
  return testMoveDirection(dp,{0,0, 1});
  }

bool MoveAlgo::isBackward(const Tempest::Vec3& dp) const {
  return testMoveDirection(dp,{0,0,-1});
  }
