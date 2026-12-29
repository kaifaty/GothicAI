#include "movealgo.h"

#include "physics/dynamicworld.h"
#include "world/objects/npc.h"
#include "world/objects/interactive.h"
#include "world/world.h"
#include "world/benchhooks.h"

#include <limits>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <string_view>

struct MoveAlgo::LegacyTickCtx final {
  uint64_t                    dt                = 0;
  BodyState                   bs                = BS_NONE;
  State                       state             = Run;
  uint64_t                    impulseGeneration = 0;
  bool                        liftOff           = false;
  bool                        virtualEnabled    = false;
  bool                        dead              = false;
  bool                        swim              = false;
  bool                        dive              = false;
  bool                        grav              = false;
  bool                        walk              = false;
  Tempest::Vec3               pos0              = {};
  Tempest::Vec3               dp                = {};
  Tempest::Vec3               waterCurrentDp    = {};
  DynamicWorld::CollisionTest info              = {};

  // Populated by sampleLegacySurfaceAndJump after movement.
  Tempest::Vec3               pos               = {};
  float                       stickThreshold    = 0.f;
  float                       chest             = 0.f;
  float                       knee              = 0.f;
  bool                        gValid            = false;
  float                       ground            = 0.f;
  Tempest::Vec3               normal            = {};
  float                       water             = 0.f;
  float                       dY                = 0.f;
  };

void MoveAlgo::applyWaterFlow(LegacyTickCtx& ctx) {
  if(ctx.dead || canFlyOverWater() || ctx.dt==0 || !(ctx.swim || ctx.dive || ctx.state==InWater || ctx.grav))
    return;

  const float chest = waterDepthChest();
  const bool  wet   = ctx.swim || ctx.dive || ctx.state==InWater;
  const float level = wet ? waterRay(ctx.pos0) : -std::numeric_limits<float>::infinity();
  const float immersed = ctx.state==InWater ? std::clamp(level-ctx.pos0.y,0.f,chest) : chest;
  const auto wFlow = npc.world().physic()->waterVelocityAt(ctx.pos0 + Tempest::Vec3(0, immersed, 0), level);
  const float visc = std::max(0.f, wFlow.viscosity);
  if(wet && visc > 1.f) {
    const float viscSpeedScale = std::max(0.2f, 1.f / (1.f + 0.35f * (visc - 1.f)));
    ctx.dp.x *= viscSpeedScale;
    ctx.dp.z *= viscSpeedScale;
    }
  if(wFlow.velocityMs.quadLength()<=1e-4f)
    return;

  if(ctx.swim || ctx.dive) {
    Tempest::Vec3 curr(wFlow.velocityMs.x, 0.f, wFlow.velocityMs.z);
    curr *= wFlow.npcScale;
    const float spd = curr.length();
    float cap=2.2f;
    // Leave the swimmer headway when actively paddling upstream.
    if(Tempest::Vec3::dotProduct(ctx.dp,curr)<0 && ctx.dt>0)
      cap=std::min(cap,std::max(.3f,ctx.dp.length()*7.5f/float(ctx.dt)));
    if(spd>cap)
      curr *= cap/spd;
    ctx.waterCurrentDp = curr * (float(ctx.dt)*0.1f);
    ctx.dp += ctx.waterCurrentDp;
    }
  else if(ctx.state==InWater) {
    Tempest::Vec3 curr(wFlow.velocityMs.x, 0.f, wFlow.velocityMs.z);
    curr *= wFlow.npcScale * 0.45f * (immersed/std::max(1.f,chest));
    const float spd = curr.length();
    if(spd>1.1f)
      curr *= 1.1f/spd;
    ctx.waterCurrentDp = curr * (float(ctx.dt)*0.1f);
    ctx.dp += ctx.waterCurrentDp;
    }
  else if(ctx.grav && wFlow.airDrag>0.f && wFlow.velocityMs.quadLength()>4.f) {
    const auto vTarget = wFlow.velocityMs * 0.1f; // m/s -> cm/ms
    const float k = std::clamp(wFlow.airDrag * float(ctx.dt) * 0.0004f, 0.f, 0.15f);
    fallSpeed += (vTarget - fallSpeed) * k;
    const float fSpd = fallSpeed.length();
    if(fSpd>2.f)
      fallSpeed *= 2.f/fSpd;
    ctx.dp = fallSpeed * float(ctx.dt);
    }
  }

void MoveAlgo::guardBowEdgeMove(const LegacyTickCtx& ctx) {
  const auto weapon = npc.weaponState();
  if(!npc.isPlayer() || npc.isDown() || (ctx.state!=Run && ctx.state!=Slide) || ctx.bs==BS_JUMP ||
     (weapon!=WeaponState::Bow && weapon!=WeaponState::CBow))
    return;
  // Apply the main branch's bow edge guard to the displacement accepted by
  // either controller, including a partial move and a sliding step.
  const auto  pos = npc.position();
  const float k   = edgeMoveFraction(ctx.pos0,pos);
  if(k<1.f) {
    npc.setPosition(ctx.pos0+(pos-ctx.pos0)*k);
    if(ctx.state==Slide)
      clearSpeed();
    // Keep the aim animation: onMoveFailed would switch it to Idle.
    }
  }

bool MoveAlgo::tickVirtualWalking(LegacyTickCtx& ctx, const Tempest::Vec3& assist) {
  // Monster attacks can put a deliberate vertical displacement in the root
  // (the wolf's T_FISTATTACKMOVE). Keep it, unlike ordinary walking bob.
  const bool attackRoot = !npc.isPlayer() && !npc.isHuman() && ctx.bs==BS_HIT;
  if(ctx.state!=Slide && !attackRoot)
    ctx.dp.y = 0.f; // walking root bob cannot detach the controller from its support
  const auto root = ctx.dp;
  ctx.dp += assist;
  // A body at rest passes only its stance's root sway: it must not slide
  // down a walkable slope (the controller's static friction).
  const auto ws = npc.weaponState();
  const bool ranged = ws==WeaponState::Bow || ws==WeaponState::CBow;
  const bool aimRest = !npc.visual.pose().aimWalk().isActive() &&
                       (ctx.bs==BS_AIMNEAR || ctx.bs==BS_AIMFAR || (ranged && ctx.bs==BS_HIT));
  const bool standing = (ctx.bs==BS_STAND || ctx.bs==BS_CASTING || aimRest) &&
                        assist==Tempest::Vec3() && ctx.waterCurrentDp==Tempest::Vec3() && ctx.state!=Slide;
  const auto assistOrigin = npc.position();
  const bool moved = tickCharacterVirtual(ctx.dt,wallStop(ctx.dp),standing,assist!=Tempest::Vec3());
  npc.noteMeleeStep(root,assist,npc.position()-assistOrigin,ctx.dt);
  if(ctx.impulseGeneration!=movementImpulseGeneration)
    return moved;
  guardBowEdgeMove(ctx);
  return moved;
  }

MoveAlgo::TickStep MoveAlgo::tryLegacyStationaryFastPath(const LegacyTickCtx& ctx) {
  if(ctx.state==Run && !ctx.dead && !ctx.virtualEnabled && !ctx.liftOff &&
     movementTrace==nullptr && !npc.isPlayer() && !npc.bodySuspended() &&
     !npc.societyWalkOwned() && !npc.ragdollQuestReturnState().armed &&
     npc.physic.hasBody()) {
    const auto pos1    = ctx.pos0 + ctx.dp;
    const auto physPos = npc.physic.position();
    constexpr float skipEps = 2.f; // DynamicWorld::NpcItem::tryMove legacy MC_Skip threshold
    if(std::fabs(pos1.x-physPos.x)<skipEps && std::fabs(pos1.y-physPos.y)<skipEps && std::fabs(pos1.z-physPos.z)<skipEps &&
       std::fabs(cache.x-pos1.x)<=eps && std::fabs(cache.y-pos1.y)<=eps && std::fabs(cache.z-pos1.z)<=eps &&
       std::fabs(cacheW.x-pos1.x)<=eps && std::fabs(cacheW.y-pos1.y)<=eps && std::fabs(cacheW.z-pos1.z)<=eps &&
       cache.hasCol && !std::isfinite(cacheW.wdepth) && !canFlyOverWater() &&
       cacheW.streamedEpoch==npc.world().physic()->streamedGeometryEpoch() &&
       cacheW.liveRevision==npc.world().physic()->waterRevision(pos1)) {
      const float ground = cache.v.y;
      if(ctx.dp==Tempest::Vec3() && ctx.pos0.y==ground)
        return TickStep::ReturnFalse;
      const float dY = pos1.y - ground;
      const float slideBegin = std::min(slideAngle(), 1.f);
      const float slideEnd   = slideAngle2();
      if(!(pos1.y>ground && dY>=stepHeight()) &&
         !(slideEnd<cache.n.y && cache.n.y<slideBegin) &&
         (pos1.y==ground || std::fabs(ground-physPos.y)<skipEps)) {
        const Tempest::Vec3 finalPos(pos1.x, ground, pos1.z);
        if(finalPos!=ctx.pos0)
          npc.setViewPosition(finalPos);
        return TickStep::ReturnTrue;
        }
      }
    }
  return TickStep::Continue;
  }

MoveAlgo::TickStep MoveAlgo::stepLegacyMove(LegacyTickCtx& ctx) {
  bool moved=tryMove(ctx.dp,ctx.info);
  if(!moved && (ctx.swim || ctx.dive) && ctx.waterCurrentDp.quadLength()>1e-6f) {
    // Current pushing into a cliff/rock slides smoothly instead of locking swim movement.
    Tempest::Vec3 slideDp = ctx.dp;
    if(ctx.info.normal.quadLength()>1e-4f) {
      const auto n = Tempest::Vec3::normalize(ctx.info.normal);
      const float into = Tempest::Vec3::dotProduct(slideDp, n);
      if(into<0.f)
        slideDp -= n * into;
      }
    if(slideDp.quadLength()>1e-6f)
      moved = tryMove(slideDp, ctx.info);
    if(!moved)
      moved = tryMove(ctx.dp - ctx.waterCurrentDp, ctx.info);
    }
  if(preserveMovementImpulse(ctx.impulseGeneration,ctx.state,"legacy"))
    return TickStep::ReturnTrue;
  if(!moved) {
    ctx.info.preFall = false;
    if(ctx.state==Slide) {
      onGravityFailed(ctx.info,ctx.dt);
      setState(InAir);
      }
    else if(ctx.grav) {
      onGravityFailed(ctx.info,ctx.dt);
      }
    else if(ctx.swim) {
      // Khorinis port hack
      /*
      for(int i=0; i<=50; i+=10) {
        if(tryMove(Tempest::Vec3(ctx.dp.x,ctx.dp.y+float(i),ctx.dp.z), ctx.info))
          break;
        if(i==50) {
          onMoveFailed(ctx.dp,ctx.info,ctx.dt);
          return TickStep::ReturnFalse;
          }
        }
      */
      onMoveFailed(ctx.dp,ctx.info,ctx.dt);
      return TickStep::ReturnFalse;
      }
    else {
      onMoveFailed(ctx.dp,ctx.info,ctx.dt);
      return TickStep::ReturnFalse;
      }
    }

  guardBowEdgeMove(ctx);

  // CV walking can reach a different takeoff pose beside world geometry.
  // Keep its floor guard through the legacy jump/fall handoff as well: reject
  // lateral travel into a bottomless region, while lower landing floors and
  // ordinary vertical flight retain the existing integrator.
  if(ctx.virtualEnabled && !npcVirtualMobTransition && !npc.isDown() && npc.physic.isEnabled() &&
     !ctx.swim && !ctx.dive && !canFlyOverWater()) {
    const auto pos = npc.position();
    if((pos.x!=ctx.pos0.x || pos.z!=ctx.pos0.z) &&
       !npc.physic.hasFloorBelow({pos.x,std::max(pos.y,ctx.pos0.y),pos.z})) {
      npc.setPosition(ctx.pos0);
      DynamicWorld::CollisionTest vertical;
      const bool movedVertical=tryMove({0,pos.y-ctx.pos0.y,0},vertical);
      if(preserveMovementImpulse(ctx.impulseGeneration,ctx.state,"legacy"))
        return TickStep::ReturnTrue;
      if(!movedVertical && ctx.grav)
        onGravityFailed(vertical,ctx.dt);
      fallSpeed.x = fallSpeed.z = 0.f;
      virtualJumpVelocity.x = virtualJumpVelocity.z = 0.f;
      // Do not return before vertical gravity/landing below: an inertial jump
      // must descend at the supported X/Z instead of freezing at the boundary.
      }
    }

  if(ctx.grav) {
    fallSpeed.y -= gravity*float(ctx.dt);
    }

  return TickStep::Continue;
  }

MoveAlgo::TickStep MoveAlgo::sampleLegacySurfaceAndJump(LegacyTickCtx& ctx) {
  //if(ctx.dp==Tempest::Vec3() && !ctx.grav && ctx.state!=Jump && ctx.state!=Slide)
  //  return TickStep::ReturnFalse;

  ctx.pos            = npc.position();
  ctx.stickThreshold = ctx.grav ? 0.f : stepHeight();
  ctx.chest          = waterDepthChest();
  ctx.knee           = waterDepthKnee();

  ctx.gValid  = false;
  ctx.ground  = dropRay  (ctx.pos, ctx.gValid);
  ctx.normal  = cache.n;
  ctx.water   = waterRay (ctx.pos);
  ctx.dY      = ctx.pos.y-ctx.ground;

  if(canFlyOverWater() && ctx.ground<ctx.water) {
    ctx.dY      = ctx.pos.y-ctx.water;
    // onGound = false;
    //NOTE: should disable slide
    }
  else if(std::isfinite(ctx.water) && ctx.ground+ctx.chest<ctx.water && npc.hasSwimAnimations() && !ctx.dead) {
    ctx.dY      = std::min((ctx.pos.y+ctx.chest)-ctx.water, ctx.stickThreshold);
    }

  if(ctx.dp==Tempest::Vec3() && ctx.pos.y==ctx.ground && ctx.state!=Jump && ctx.state!=Slide)
    return TickStep::ReturnFalse;

  // jump animation (lift off)
  if(ctx.bs==BS_JUMP && npc.isFlyAnim() && ctx.state!=InAir && ctx.state!=Jump && ctx.state!=JumpUp) {
    setState(Jump);
    return TickStep::ReturnTrue;
    }

  // jump animation
  if(ctx.state==Jump) {
    if(ctx.gValid && ctx.dY<0) {
      npc.tryMove(Tempest::Vec3(0,-ctx.dY,0));
      }

    if(npc.isJumpAnim()) {
      fallSpeed += ctx.dp;
      fallCount += float(ctx.dt);
      }
    else if(!ctx.dead) {
      setState(InAir);
      }
    return TickStep::ReturnTrue;
    }

  if(ctx.state==JumpUp) {
    const auto climb = npc.tryJump();
    if(climb.anim==Npc::Anim::JumpHang) {
      startClimb(climb);
      return TickStep::ReturnTrue;
      }
    }

  // blood-fly over water
  if(canFlyOverWater() && !ctx.dead && ctx.ground<ctx.water) {
    setState(Run);
    npc.tryTranslate(Tempest::Vec3(ctx.pos.x, ctx.water, ctx.pos.z));
    return TickStep::ReturnTrue;
    }

  npc.checkRagdollQuestHazard();
  return TickStep::Continue;
  }

MoveAlgo::TickStep MoveAlgo::resolveLegacyWater(LegacyTickCtx& ctx) {
  // water interaction
  if(!canFlyOverWater() && !ctx.dead && ctx.ground<ctx.water) {
    if(ctx.swim) {
      // note need to be carefull about non-planar water patches, near waterfalls
      const float wpos = std::max(ctx.water-ctx.chest, ctx.ground);
      npc.tryTranslate(Tempest::Vec3(ctx.pos.x, wpos, ctx.pos.z));
      }

    const float gpos = std::max(npc.position().y, ctx.ground);
    float surface=0;
    const bool inBasin=ctx.swim && npc.world().physic()->waveSurface({ctx.pos.x,ctx.water,ctx.pos.z},surface);
    if(gpos + 3.f*ctx.chest <= ctx.water) {
      // underwater walk bug-like case: can switch to dive here
      // setState(Dive);
      }
    else if(chestUnderWater(gpos,ctx.chest,ctx.water+(inBasin ? 6.f : 0.f)) && npc.hasSwimAnimations()) {
      if(npc.recoverSpellThrow())
        return TickStep::ReturnTrue;
      if(ctx.state!=Swim && ctx.state!=Dive) {
        const bool splash = ctx.grav || fallSpeed.quadLength() >= 1.f;
        setState(Swim);
        if(splash)
          emitWaterSplash(ctx.water);
        // if(!npc.hasSwimAnimations())
        //   npc.takeDrownDamage();
        return TickStep::ReturnTrue;
        }
      }
    else if(gpos + ctx.knee <= ctx.water && ctx.state!=InAir && ctx.state!=Slide && ctx.state!=Dive) {
      // swimming toward cliff-slide
      if(ctx.swim && testSlide(ctx.pos,ctx.normal,ctx.info)) {
        npc.setPosition(ctx.pos0);
        onMoveFailed(ctx.dp,ctx.info,ctx.dt);
        return TickStep::ReturnFalse;
        }
      if(ctx.state==Swim) {
        setState(Run);
        }
      }
    else if(ctx.state==InWater || ctx.state==Swim) {
      setState(Run);
      }
    }

  if(ctx.swim) {
    if(ctx.dead || !std::isfinite(ctx.water)) {
      setState(Run);
      }
    return TickStep::ReturnTrue;
    }

  if(ctx.dive) {
    if(ctx.pos.y+ctx.chest > ctx.water && std::isfinite(ctx.water)) {
      npc.tryTranslate(Tempest::Vec3(ctx.pos.x, ctx.water-ctx.chest, ctx.pos.z));
      if(npc.world().tickCount()-diveStart>2000) {
        setState(Swim);
        }
      }
    return TickStep::ReturnTrue;
    }

  return TickStep::Continue;
  }

MoveAlgo::TickStep MoveAlgo::resolveLegacyAirborne(LegacyTickCtx& ctx) {
  // A bottomless fall cannot reach the normal landing callback.
  if(!ctx.gValid && npc.needsRagdollQuestReturn() && npc.recoverSpellThrow())
    return TickStep::ReturnTrue;

  // above ground/void
  if(!ctx.gValid || (ctx.pos.y>ctx.ground && ctx.dY >= ctx.stickThreshold && ctx.state!=InWater)) {
    if(!ctx.gValid && ctx.swim) {
      // sea monster condition?
      }

    const bool lowHeight = (ctx.dY < falldownHeight()*0.75f);
    if((ctx.walk || ctx.swim) && !(lowHeight && !npc.isPlayer())) {
      npc.setPosition(ctx.pos0);

      ctx.info.normal  = ctx.dp;
      ctx.info.preFall = true;
      onMoveFailed(ctx.dp,ctx.info,ctx.dt);
      return TickStep::ReturnFalse;
      }
    if(!ctx.swim && !ctx.dive && !ctx.dead) {
      // fall animations
      const float h0 = falldownHeight();

      float fallTime = fallSpeed.y/gravity;
      float height   = 0.5f*std::abs(gravity)*fallTime*fallTime;

      if(height>h0) {
        if(npc.tryStartHighFallRagdoll(fallSpeed,height))
          return TickStep::ReturnTrue;
        npc.setAnim(AnimationSolver::FallDeep);
        npc.setAnimRotate(0);
        setState(Falling);
        }
      else if(fallSpeed.y<-0.3f && ctx.bs!=BS_JUMP && ctx.bs!=BS_FALL) {
        npc.setAnim(AnimationSolver::Fall);
        npc.setAnimRotate(0);
        setState(InAir);
        }
      else if(ctx.state==InWater) {
        npc.setAnimRotate(0);
        setState(Swim);
        }
      else {
        npc.setAnimRotate(0);
        setState(InAir);
        }
      }
    return TickStep::ReturnTrue;
    }

  return TickStep::Continue;
  }

bool MoveAlgo::resolveLegacyGround(LegacyTickCtx& ctx) {
  if(ctx.state==Slide && !npc.isDown()) {
    const auto norm = normalRay(ctx.pos);
    if(!testSlide(ctx.pos,norm,ctx.info)) {
      setState(Run);
      return true;
      }
    const auto tangent = Tempest::Vec3::crossProduct(norm, Tempest::Vec3(0,1,0));
    const auto slide   = Tempest::Vec3::crossProduct(norm, tangent);

    fallSpeed += slide*float(ctx.dt)*gravity;
    //fallCount  = 1;
    if(ctx.gValid && std::abs(ctx.dY)<ctx.stickThreshold) {
      // step up
      npc.tryMove(Tempest::Vec3(0,-ctx.dY,0));
      }

    npc.setAnimRotate(0);
    if(slideDir())
      npc.setAnim(AnimationSolver::SlideA); else
      npc.setAnim(AnimationSolver::SlideB);
    return true;
    }

  // no longer in air - ground code
  if(ctx.state==InAir || ctx.state==Falling) {
    // A protected return records the landing source before leaving this tick.
    // Attach its root to the detected floor first, as the normal path does below;
    // the fall step can otherwise leave that source below ground for one tick.
    if(npc.needsRagdollQuestReturn()) {
      npc.tryMove(Tempest::Vec3(0,-ctx.dY,0));
      if(preserveMovementImpulse(ctx.impulseGeneration,ctx.state,"legacy"))
        return true;
      }
    // Resolve the protected throw before landing damage can lose the NPC.
    if(npc.recoverSpellThrow())
      return true;
    // attach to ground
    npc.takeFallDamage(fallSpeed);
    setState(Run);
    }

  if(ctx.ground+ctx.chest < ctx.water && !npc.hasSwimAnimations()) {
    // no swim animations
    npc.setPosition(ctx.pos0);
    DynamicWorld::CollisionTest noSwimInfo;
    noSwimInfo.preFall = true;
    onMoveFailed(ctx.dp,noSwimInfo,ctx.dt);
    return false;
    }

  if(!ctx.dead && testSlide(ctx.pos,ctx.normal,ctx.info)) {
    if(ctx.state==InWater || ctx.state==Swim) {
      npc.setPosition(ctx.pos0);
      return false;
      }

    if(ctx.state!=InAir && Tempest::Vec3::dotProduct(ctx.normal,ctx.dp)<0.45f) {
      // same as wall
      npc.setPosition(ctx.pos0);
      ctx.info.preFall = false;
      onMoveFailed(ctx.dp,ctx.info,ctx.dt);
      return false;
      }
    if(ctx.state==InAir && ctx.ground>=ctx.pos.y) {
      // rough landing
      npc.tryMove(Tempest::Vec3(0,-ctx.dY,0));
      if(preserveMovementImpulse(ctx.impulseGeneration,ctx.state,"legacy"))
        return true;
      //npc.setAnim(AnimationSolver::Idle);
      npc.setAnim(AnimationSolver::SlideA);
      }
    if(ctx.walk) {
      npc.setPosition(ctx.pos0);

      ctx.info.normal  = ctx.dp;
      ctx.info.preFall = true;
      onMoveFailed(ctx.dp,ctx.info,ctx.dt);
      return false;
      }
    setState(Slide);
    return true;
    }

  if(ctx.gValid && ctx.dY <= ctx.stickThreshold && fallSpeed.y<=0.f) {
    const float gpos = std::max(npc.position().y, ctx.ground);
    if(gpos + ctx.knee <= ctx.water) {
      setState(InWater);
      } else {
      setState(Run);
      }
    if(ctx.ground==ctx.pos.y)
      return true;
    if(ctx.ground<=ctx.pos.y) {
      // step up
      // npc.setPosition(adjPos);
      npc.tryMove(Tempest::Vec3(0,-ctx.dY,0));
      return true;
      }
    if(ctx.ground>=ctx.pos.y) {
      // inside ground
      // npc.setPosition(adjPos);
      npc.tryMove(Tempest::Vec3(0,-ctx.dY,0));
      return true;
      }
    }

  // something went wrong - back to origin then
  // npc.setPosition(ctx.pos0);
  return true;
  }

bool MoveAlgo::implTick(uint64_t dt, MvFlags moveFlg) {
  const auto bs = npc.bodyStateMasked();
  const bool liftOff = bs==BS_JUMP && npc.isFlyAnim();
  const bool virtualEnabled = useCharacterVirtual();
  const bool virtualWalking = virtualEnabled && npc.interactive()==nullptr && !npc.spellFrozen() &&
                              !npcVirtualMobTransition && !npc.isDown() && npc.physic.isEnabled() &&
                              !canFlyOverWater() && (flags==Run || flags==Slide || flags==InWater) && !liftOff;
  if(!virtualWalking) {
    if(virtualMovementActive && flags==Run && liftOff)
      virtualJumpVelocity = virtualGroundVelocity*0.001f;
    if(virtualBodyOwned) {
      npc.physic.resetVirtual();
      virtualBodyOwned = false;
      }
    virtualMovementActive = false;
    virtualGroundVelocity = {};
    }

  if(flags==ClimbUp) {
    tickClimb(dt);
    return true;
    }
  if(flags==JumpUp) {
    tickJumpup(dt);
    return true;
    }

  LegacyTickCtx ctx;
  ctx.dt                = dt;
  ctx.bs                = bs;
  ctx.state             = flags;
  ctx.impulseGeneration = movementImpulseGeneration;
  ctx.liftOff           = liftOff;
  ctx.virtualEnabled    = virtualEnabled;
  ctx.dead              = npc.isDead();
  ctx.swim              = (ctx.state==Swim);
  ctx.dive              = (ctx.state==Dive);
  ctx.grav              = (ctx.state==InAir || ctx.state==Falling || ctx.state==JumpUp);
  ctx.pos0              = npc.position();
  const auto assist     = virtualWalking ? npc.meleeStep(dt) : Tempest::Vec3{};
  ctx.dp                = (!ctx.grav && ctx.state!=Slide) ? npcMoveSpeed(dt,moveFlg) : npcFallSpeed(dt);
  ctx.walk              = bool(npc.wlkMode & WalkBit::WM_Walk) && (ctx.state==Run);

  applyWaterFlow(ctx);

  if(virtualWalking)
    return tickVirtualWalking(ctx,assist);

  // Jump animation still owns its launch. Carry the support's velocity through its root motion,
  // then let the existing airborne integrator inherit the accumulated displacement.
  if(ctx.state==Jump || (ctx.state==Run && ctx.liftOff))
    ctx.dp += virtualJumpVelocity*float(ctx.dt);

  if(const auto step = tryLegacyStationaryFastPath(ctx); step!=TickStep::Continue)
    return step==TickStep::ReturnTrue;

  if(const auto step = stepLegacyMove(ctx); step!=TickStep::Continue)
    return step==TickStep::ReturnTrue;

  if(const auto step = sampleLegacySurfaceAndJump(ctx); step!=TickStep::Continue)
    return step==TickStep::ReturnTrue;

  if(const auto step = resolveLegacyWater(ctx); step!=TickStep::Continue)
    return step==TickStep::ReturnTrue;

  if(const auto step = resolveLegacyAirborne(ctx); step!=TickStep::Continue)
    return step==TickStep::ReturnTrue;

  return resolveLegacyGround(ctx);
  }

void MoveAlgo::onMoveFailed(const Tempest::Vec3& dp, const DynamicWorld::CollisionTest& info, uint64_t dt) {
  static float threshold = 0.4f;
  static float speed     = 360.f;

  if(dp==Tempest::Vec3())
    return;
  // A melee dodge that runs into a wall or a body is neither cut nor turned: the dodger just stops there
  if(npc.isMeleeDodging())
    return;

  const auto  ortho   = Tempest::Vec3::crossProduct(Tempest::Vec3::normalize(dp),Tempest::Vec3(0,1,0));
  const float stp     = speed*float(dt)/1000.f;
  const float val     = Tempest::Vec3::dotProduct(ortho,info.normal);
  const bool  forward = isForward(dp);
  const bool  bump    = checkLastBounce();

  if(info.vob!=nullptr && forward && npc.interactive()!=info.vob) {
    npc.setDetectedMob(info.vob);
    npc.perceptionProcess(npc,nullptr,0,PERC_MOVEMOB);
    if(npc.moveHint()==Npc::GT_No)
      return;
    }

  if(forward && !info.preFall && npc.currentTarget==info.npc && npc.bodyStateMasked()==BS_HIT) {
    // if charge attack run into npc, FAI should be reengaged
    // makes ai behaviour more consistent with vanilla, when fighting field-raiders
    Bench::monsterCharacterCollision(npc,info.npc);
    npc.implFaiWait(0);
    return;
    }

  if(npc.processPolicy()!=NpcProcessPolicy::Player && bump) {
    lastBounce = npc.world().tickCount();
    if(info.npc!=nullptr)
      lastBounce += 800; else
      lastBounce += 750;
    }

  if(std::abs(val)>=threshold && !info.preFall && bump) {
    static const int probeMode = [] {
      const auto* env = std::getenv("JIVAT_NPC_SIDE_PROBE_BLOCKS");
      const std::string_view mode = env!=nullptr ? env : "";
      return mode=="0" ? 0 : (mode=="1" ? 1 : 2);
      }();
    // emulate bouncing behaviour of original game
    struct SideAngle final {
      float angle, c, s;
      };
    static const std::array<SideAngle,14> sideAngles = [] {
      std::array<SideAngle,14> arr{};
      size_t idx = 0;
      for(int i=5; i<=35; i+=5) {
        for(float angle:{float(i),-float(i)}) {
          const float rot = float(angle*M_PI)/180.f;
          arr[idx++] = {angle,std::cos(rot),std::sin(rot)};
          }
        }
      return arr;
      }();
    // Both side probes take a world destination. Rotating a displacement
    // alone tests a path to the world origin, outside the streaming window.
    const auto start=npc.physic.position();
    int blockedStep = 0;
    for(const auto& sa:sideAngles) {
      const auto corr=start+Tempest::Vec3(dp.x*sa.c-dp.z*sa.s,0.f,dp.x*sa.s+dp.z*sa.c);
      DynamicWorld::CollisionTest probe;
      if(probeMode==2 ? npc.physic.testSideMove(corr,blockedStep) : npc.physic.testMove(corr,probe,probeMode==1)) {
        if(forward)
          npc.setDirection(npc.rotation()+sa.angle);
        return;
        }
      }
    }

  if(!forward)
    return;

  if(!info.preFall && npc.isAttackAnim())
    return;

  npc.setAnimRotate(0);
  if(val<-threshold) {
    npc.setDirection(npc.rotation()-stp);
    }
  else if(val>threshold) {
    npc.setDirection(npc.rotation()+stp);
    }
  else switch(npc.moveHint()) {
    case Npc::GT_No:
      npc.setAnim(Npc::Anim::Idle);
      break;
    case Npc::GT_NextFp:
      npc.clearGoTo();
      break;
    case Npc::GT_Item:
      npc.setDirection(npc.rotation()+stp);
      break;
    case Npc::GT_Enemy:
    case Npc::GT_EnemyG:
    case Npc::GT_Way:
    case Npc::GT_Point: {
      if(info.npc!=nullptr || info.preFall) {
        npc.setDirection(npc.rotation()+stp);
        } else {
        auto jc = npc.tryJump();
        if(jc.noClimb)
          npc.setDirection(npc.rotation()+stp); else
        if(!npc.startClimb(jc))
          npc.setDirection(npc.rotation()+stp);
        }
      break;
      }
    case Npc::GT_Flee:
      npc.setDirection(npc.rotation()+stp);
      break;
    }
  }

void MoveAlgo::onGravityFailed(const DynamicWorld::CollisionTest& info, uint64_t dt) {
  auto        norm      = info.normal;
  const float normXZ    = std::sqrt(norm.x*norm.x+norm.z*norm.z);
  const float normXZInv = std::sqrt(1.f - normXZ*normXZ);

  if(normXZ>0.001f && normXZ<std::fabs(norm.y) && normXZInv>0.001f) {
    norm.x = normXZInv*norm.x/normXZ;
    norm.z = normXZInv*norm.z/normXZ;
    norm.y = normXZ   *norm.y/normXZInv;
    }

  auto reflect = [](const Tempest::Vec3& I, const Tempest::Vec3& N) {
    return I - 2.f*Tempest::Vec3::dotProduct(N,I) * N;
    };

  assert(fallCount==0.f);
  if(true || Tempest::Vec3::dotProduct(fallSpeed,norm)<0.f) {
    //float len  = fallSpeed.length()/std::max(1.f,fallCount);
    if(Tempest::Vec2::dotProduct({fallSpeed.x, fallSpeed.z}, {norm.x, norm.z})<0.f) {
      fallSpeed = reflect(fallSpeed, norm)*0.75f;
      } else {
      fallSpeed = norm*fallSpeed.length();
      }
    fallCount  = 0;
    } else {
    fallSpeed += 10.f*norm*gravity*float(dt);
    }
  }
