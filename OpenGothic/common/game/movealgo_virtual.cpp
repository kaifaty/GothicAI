#include "movealgo_internal.h"
#include "physics/dynamicworld.h"

#include "settings.h"
#include "world/simhooks.h"

#include <cmath>

bool MoveAlgo::characterVirtualReady() {
  const bool liftOff = npc.bodyStateMasked()==BS_JUMP && npc.isFlyAnim();
  return useCharacterVirtual() && npc.interactive()==nullptr && !npc.spellFrozen() &&
         !npcVirtualMobTransition && !npc.isDown() && npc.physic.isEnabled() && !canFlyOverWater() &&
         (flags==Run || flags==Slide || flags==InWater) && !liftOff;
  }

bool MoveAlgo::useCharacterVirtual() {
  if(npc.usesSimplifiedMovement())
    return false;
  if(npc.isPlayer())
    return Settings::physicsFlags().characterVirtual;
  if(SimHooks::navDemosForceCharacterVirtual(npc) && npc.isHuman() && !npc.isDown())
    return true;
  const auto* hero = npc.world().player();
  const bool human = npc.isHuman();
  const bool enabled = human ? Settings::physicsFlags().npcCharacterVirtual :
                               Settings::physicsFlags().monsterCharacterVirtual &&
                               Settings::physicsFlags().allowsMonsterCharacterVirtual(npc.isDown(),canFlyOverWater());
  npcVirtualInRange = MeleeFighter::keepPhysics(enabled,!npc.isDown() && hero!=nullptr,
                                               npc.isMeleeFighter(),npcVirtualInRange,
                                               hero!=nullptr ? npc.qDistTo(*hero) : 0.f);
  return npcVirtualInRange;
  }

bool MoveAlgo::tickCharacterVirtual(uint64_t dt, const Tempest::Vec3& displacement, bool standing, bool meleeStep) {
  const auto origin = npc.position();
  auto& world = npc.world();
  const bool skipPlaced = Settings::physicsFlags().placedItems;
  const uint64_t itemsVer = world.itemsVersion();
  if(itemEnableVersion!=itemsVer || itemEnableSkipPlaced!=skipPlaced || itemEnableOrigin!=origin) {
    world.enableCharacterItems(origin,DynamicWorld::characterItemRange,skipPlaced);
    itemEnableVersion = world.itemsVersion();
    itemEnableSkipPlaced = skipPlaced;
    itemEnableOrigin = origin;
    }
  const auto& gm = guildMetrics();
  const float maxSlope = gm.maxSlope;
  const auto impulseGeneration=movementImpulseGeneration;
  const auto previousState=flags;
  const bool limitStairAdvance = !npc.isPlayer() && !npc.isHuman();
  virtualBodyOwned = true;
  const auto moved = npc.physic.moveVirtual(displacement,dt,gm.stepHeight,maxSlope,npc.physicsMass(),&npc,
                                           limitStairAdvance,limitStairAdvance,standing);
  if(preserveMovementImpulse(impulseGeneration,previousState,"virtual"))
    return true;
  if(moved.position!=npc.position())
    npc.setViewPosition(moved.position);
  virtualMovementActive = true;
  virtualGroundVelocity = moved.groundVelocity;
  tickBumpSignal(dt,origin,displacement,moved,meleeStep);

  auto collision = moved.collision;
  const bool faceTravel = limitStairAdvance && moved.steepContact && isForward(displacement) &&
                          !npc.isAttackAnim() && npc.bodyStateMasked()!=BS_HIT;
  const auto faceSteepTravel = [&] {
    if(!faceTravel || collision.npc!=nullptr || collision.preFall || dt==0)
      return;
    const auto travel = moved.position-origin;
    const float distance = std::hypot(travel.x,travel.z);
    if(distance<=.1f*float(dt))
      return; // Ignore slow contact recovery below 1 m/s.
    // Even a failed move may have slid sideways in Jolt. Face the accepted
    // travel so the next animation step no longer keeps driving into the bank.
    npc.setDirection(Tempest::Vec3(travel.x,0,travel.z));
    };
  if(!npc.isPlayer() && moved.blocked) {
    DynamicWorld::CollisionTest legacy;
    // Enrich only the AI notification, after Jolt has accepted the final origin.
    // In particular, doors need their Interactive pointer for PERC_MOVEMOB.
    // testMove restores the ellipsoid and leaves the native controller untouched.
    npc.physic.testMove(origin+displacement,origin,legacy);
    if(legacy.vob!=nullptr || legacy.npc!=nullptr || legacy.landCol) {
      if(legacy.normal!=Tempest::Vec3() && !(limitStairAdvance && moved.steepContact))
        collision.normal = legacy.normal;
      collision.vob = legacy.vob;
      if(collision.npc==nullptr) {
        collision.npc = legacy.npc;
        collision.npcCol = legacy.npcCol;
        }
      collision.landCol |= legacy.landCol;
      collision.preFall |= legacy.preFall;
      }
    }

  if(movementTrace!=nullptr) {
    const bool failed = !npc.isPlayer() && moved.blocked;
    DynamicWorld::CollisionTest contact;
    if(failed) {
      contact = collision;
      } else {
      contact.normal = moved.groundNormal;
      contact.landCol = moved.grounded || moved.steep;
      }
    movementTrace->collision(displacement,!failed,contact);
    }

  // Keep the native material/room cache and water state machine. Controller support is
  // authoritative for the feet: a moving body can be well above the landscape ray.
  bool validGround = false;
  const auto pos = npc.position();
  const auto ground = dropRay(pos,validGround);
  const auto water = waterRay(pos);
  const auto chest = waterDepthChest();
  const auto knee = waterDepthKnee();
  if(moved.grounded || moved.steep)
    cache.n = moved.groundNormal;

  if(collision.preFall) {
    // The common controller retained the supported origin. Match the legacy
    // fall rejection for both the hero and NPCs, including its AI notification.
    onMoveFailed(displacement,collision,dt);
    return false;
    }

  if(std::isfinite(water) && ground<water) {
    if(chestUnderWater(pos.y,chest,water) && npc.hasSwimAnimations()) {
      const bool splash = !moved.grounded || moved.velocity.y<-30.f;
      setState(Swim);
      if(splash)
        emitWaterSplash(water);
      return true;
      }
    if(ground+chest<water && !npc.hasSwimAnimations()) {
      npc.setPosition(origin);
      virtualMovementActive = false;
      virtualGroundVelocity = {};
      return false;
      }
    }

  if(moved.steep) {
    // The controller resolves steep contacts and gravity; MoveAlgo chooses the same slide
    // state and animation, without applying a second collision or floor correction.
    fallSpeed = moved.velocity*0.001f;
    fallCount = 0;
    setState(Slide);
    npc.setAnimRotate(0);
    npc.setAnim(slideDir() ? AnimationSolver::SlideA : AnimationSolver::SlideB);
    return true;
    }

  if(moved.grounded) {
    setState(pos.y+knee<=water && ground<water ? InWater : Run);
    clearSpeed();
    if(!npc.isPlayer() && moved.blocked) {
      // Jolt owns collision resolution; retain the existing AI response when a
      // wall or another actor prevents progress (bounce, climb, or mob perception).
      onMoveFailed(displacement,collision,dt);
      faceSteepTravel();
      return false;
      }
    faceSteepTravel();
    return true;
    }

  if(!npc.isPlayer() && !npc.isHuman() && npc.bodyStateMasked()==BS_HIT &&
     validGround && pos.y-ground<stepHeight()) {
    // Legacy grounded attacks retain their root until they leave the floor by
    // a full step. A wolf lunge can briefly detach native support while its
    // animation still owns both vertical and horizontal travel. Do not replace
    // the remaining attack root with the airborne velocity integrator early.
    setState(Run);
    clearSpeed();
    if(moved.blocked) {
      onMoveFailed(displacement,collision,dt);
      return false;
      }
    return true;
    }

  // Falling and landing remain on the old path. Hand over the actual world velocity,
  // including a departing support, at the exact current origin.
  fallSpeed = moved.velocity*0.001f;
  fallCount = 0;
  setState(InAir);
  npc.setAnimRotate(0);
  if(fallSpeed.y<-0.3f && npc.bodyStateMasked()!=BS_FALL)
    npc.setAnim(AnimationSolver::Fall);
  return true;
  }

bool MoveAlgo::preserveMovementImpulse(uint64_t generation,State previousState,std::string_view backend) {
  if(generation==movementImpulseGeneration)
    return false;
  // Moving the controller also tests live projectiles. Their callbacks can
  // launch this NPC before the move returns; its earlier ground result must
  // not clear that new velocity or replace the airborne state with Run.
  npc.setViewPosition(npc.physic.position());
  resetCharacterVirtual();
  if(Bench::isActive())
    Bench::movementImpulseHandoff(npc,backend,uint32_t(previousState),uint32_t(flags),spellVelocity());
  return true;
  }

void MoveAlgo::resetCharacterVirtual(bool mobTransition) {
  if(virtualBodyOwned) {
    npc.physic.resetVirtual();
    virtualBodyOwned = false;
    }
  virtualMovementActive = false;
  virtualGroundVelocity = {};
  virtualJumpVelocity = {};
  npcVirtualMobTransition |= mobTransition && !npc.isPlayer() &&
                            (npc.isHuman() || Settings::physicsFlags().monsterCharacterVirtual);
  }

void MoveAlgo::carryCharacterVirtual(uint64_t dt) {
  if(!virtualMovementActive || (flags!=Run && flags!=InWater))
    return;
  const auto moved = npc.physic.carryVirtual(dt,&npc);
  if(!moved.supportMoved)
    return;
  virtualGroundVelocity = moved.groundVelocity;
  npc.syncCharacterVirtualSupport(moved.position);
  }
