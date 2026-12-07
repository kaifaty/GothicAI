#include "npc.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>

#include "game/parkourruntime.h"
#include "physics/dynamicworld.h"
#include "physics/parkour_skill_router.h"
#include "world/world.h"

using namespace Tempest;

namespace {

constexpr float Pi = 3.14159265358979323846f;

// OpenGothic left-handed world (+X=right, +Y=up, +Z=forward): fwd_gothic = (cos(rotRad), 0, sin(rotRad)).
// Policy right-handed Z-up (+X=fwd, +Y=left, +Z=up): joltToPolicy(fwd) = (+sin(rotRad), -cos(rotRad), 0),
// so policy yaw psi satisfies cos(psi) = sin(rotRad), sin(psi) = -cos(rotRad) => psi = rotRad - Pi/2.
inline float gothicRotRadToPolicyYaw(float rotRad) {
  return rotRad - 0.5f * Pi;
  }

} // namespace

bool Npc::isParkourSkillpacksActive() const {
  return parkourActive && ragdoll != nullptr && ragdoll->hasParkourController();
  }

void Npc::setParkourControlInput(float forwardInput, float strafeInput, bool walkModeFlag, float facingRotRad) {
  const float psi = gothicRotRadToPolicyYaw(facingRotRad);
  const float cy  = std::cos(psi);
  const float sy  = std::sin(psi);

  const float maxSpeed = walkModeFlag ? 1.35f : 3.40f;
  const float len = std::hypot(forwardInput, strafeInput);
  float vxLoc = 0.f;
  float vyLoc = 0.f;
  if(len > 1.e-3f) {
    const float inv = std::min(1.f, len) / len;
    // Policy local frame: +X = forward, +Y = left (strafeInput > 0 is right in Gothic, so negate for +Y left).
    vxLoc = forwardInput * inv * maxSpeed;
    vyLoc = -strafeInput * inv * maxSpeed;
    }

  parkourDesiredVelX   = cy * vxLoc - sy * vyLoc;
  parkourDesiredVelY   = sy * vxLoc + cy * vyLoc;
  parkourDesiredYaw    = psi;
  parkourHasDesiredYaw = true;
  parkourLastInputTick = owner.tickCount();
  }

void Npc::setParkourSkillEnabled(uint8_t skillBit, bool enabled) {
  if(skillBit == 0 || skillBit >= 64)
    return;
  const uint64_t mask = uint64_t(1) << skillBit;
  if(enabled)
    parkourEnabledSkills |= mask;
  else
    parkourEnabledSkills &= ~mask;
  if(ragdoll && ragdoll->hasParkourController())
    ragdoll->setParkourSkillEnabled(static_cast<Parkour::SkillBit>(skillBit), enabled);
  }

bool Npc::isParkourSkillEnabled(uint8_t skillBit) const {
  return skillBit < 64 && ((parkourEnabledSkills >> skillBit) & 1ull) != 0ull;
  }

bool Npc::attachParkourSkillpacks(const Vec3* overrideVelocityCmS) {
  if(isParkourSkillpacksActive())
    return true;
  if(!isPlayer() || !isHuman() ||
     !ParkourRuntime::isEnabled() || !ParkourRuntime::isAvailable() ||
     isDead() || isDown() || isLiveRagdollFall() ||
     isInWater() || isSwim() || isDive() ||
     interactive() != nullptr || usesSimplifiedMovement() ||
     ragdoll != nullptr)
    return false;

  living.reset();
  if(!createRagdoll(overrideVelocityCmS))
    return false;

  auto router = ParkourRuntime::createRouter(parkourEnabledSkills);
  if(!router) {
    releaseRagdoll(false);
    return false;
    }

  World* wPtr = &owner;
  Parkour::SkillRouter::GroundHeightFn groundZ = [wPtr](float wxPol, float wyPol, float refZPol) -> float {
    auto* phys = wPtr != nullptr ? wPtr->physic() : nullptr;
    if(phys == nullptr)
      return refZPol - 0.88f;
    // Policy (wx, wy, refZ) -> OpenGothic left-handed (x = -wy, y = refZ, z = +wx) in centimetres.
    // Start ray +75 cm above pelvis (~165 cm above floor) so indoor ceilings (e.g. Coragon's tavern) are never hit
    // while still capturing 50..135 cm tables, fences, and crates cleanly.
    const float refYCm = refZPol * 100.f;
    const Vec3 from(-wyPol * 100.f, refYCm + 75.f, wxPol * 100.f);
    const auto hit = phys->landRay(from, 400.f);
    return hit.hasCol ? (hit.v.y * 0.01f) : (refZPol - 0.88f);
    };

  if(!ragdoll->attachParkourController(std::move(router), std::move(groundZ))) {
    releaseRagdoll(false);
    return false;
    }

  parkourActive        = true;
  parkourDesiredVelX   = 0.f;
  parkourDesiredVelY   = 0.f;
  parkourDesiredYaw    = gothicRotRadToPolicyYaw(rotationRad());
  parkourHasDesiredYaw = true;
  parkourLastInputTick = owner.tickCount();
  const auto pelv = ragdoll->pelvisTransform();
  Log::i("[parkour] hybrid attach at pos=(",
         int(pelv.at(3,0)), ",", int(pelv.at(3,1)), ",", int(pelv.at(3,2)), ")");
  return true;
  }

void Npc::exitParkourToLocomotion(bool blend) {
  if(!parkourActive)
    return;
  if(!ragdoll) {
    parkourActive = false;
    return;
    }

  const auto pelvis = ragdoll->pelvisTransform();
  Vec3 at(pelvis.at(3,0), pelvis.at(3,1), pelvis.at(3,2));
  if(auto* phys = owner.physic()) {
    const auto floor = phys->landRay(at + Vec3(0.f, 60.f, 0.f), 260.f);
    if(floor.hasCol && floor.n.y > 0.25f)
      at.y = floor.v.y;
    else
      at.y -= 88.f;
    } else {
    at.y -= 88.f;
    }

  const auto physicalRoot = ragdoll->rootTransform();
  const float fx = physicalRoot.at(2,0), fz = physicalRoot.at(2,2);
  if(fx * fx + fz * fz > 1e-6f)
    angle = 90.f - std::atan2(fx, fz) * 180.f / Pi;

  const int activeMs = int(ragdoll->parkourActiveSec() * 1000.f);
  setViewPosition(at);
  physic.setPosition(at);
  auto& objMat = ensureRagdollState().objectMatrix;
  objMat.identity();
  objMat.translate(x, y, z);
  objMat.rotateOY(90.f - angle);
  objMat.scale(sz[0], sz[1], sz[2]);
  visual.setObjMatrix(objMat, false);
  visual.pose().gazeIk().clear();
  visual.pose().stopAllAnim();
  visual.startAnimAndGet("S_RUN", owner.tickCount(), true);
  stopParkourSkillpacks(blend);
  ragdollHasLastPosition = false;
  ragdollLastVelocity    = {};
  mvAlgo.clearSpeed();
  durtyTranform = TR_Pos | TR_Rot | TR_Scale;
  Log::i("[parkour] hybrid exit to locomotion at pos=(",
         int(at.x), ",", int(at.y), ",", int(at.z), ") yaw=", int(angle), " active_ms=", activeMs);
  }

bool Npc::tryTriggerParkourManeuver(bool preferRoll) {
  if(isParkourSkillpacksActive() && ragdoll->parkourInManeuver())
    return true;
  if(!isPlayer() || !isHuman() ||
     !ParkourRuntime::isEnabled() || !ParkourRuntime::isAvailable() ||
     isDead() || isDown() || isLiveRagdollFall() ||
     isInWater() || isSwim() || isDive() ||
     interactive() != nullptr || usesSimplifiedMovement())
    return false;

  const uint8_t needSkill = preferRoll ? uint8_t(Parkour::SkillBit::Acrobatics) : uint8_t(Parkour::SkillBit::Climb);
  if(!isParkourSkillEnabled(needSkill))
    return false;

  const bool wasActive = isParkourSkillpacksActive();
  Vec3 posCm = position() + Vec3(0.f, 88.f, 0.f);
  if(wasActive) {
    const auto pelvis = ragdoll->pelvisTransform();
    posCm = Vec3(pelvis.at(3,0), pelvis.at(3,1), pelvis.at(3,2));
    }

  const float rotRad = rotationRad();
  const float psi    = gothicRotRadToPolicyYaw(rotRad);
  const Vec3 fwdJolt(std::cos(rotRad), 0.f, std::sin(rotRad));

  auto* phys = owner.physic();
  float floorYCm = wasActive ? (posCm.y - 88.f) : position().y;
  if(phys != nullptr) {
    const auto fl = phys->landRay(posCm + Vec3(0.f, 40.f, 0.f), 250.f);
    if(fl.hasCol)
      floorYCm = fl.v.y;
    }

  // Estimate live horizontal velocity from the skeletal character before spawning the physical rig.
  Vec3 liveVelCmS(0.f, 0.f, 0.f);
  const uint64_t now = owner.tickCount();
  if(!wasActive && ragdollHasLastPosition && now >= ragdollLastTick && now - ragdollLastTick <= 250) {
    liveVelCmS = ragdollLastVelocity;
    const Vec3 delta = position() - ragdollLastPosition;
    if(now > ragdollLastTick && delta.length() > 0.f)
      liveVelCmS = delta * (1000.f / float(now - ragdollLastTick));
    }
  const float liveFwdCmS = liveVelCmS.x * fwdJolt.x + liveVelCmS.z * fwdJolt.z;

  if(preferRoll) {
    const float launchFwdCmS = std::clamp(liveFwdCmS, 230.f, 360.f);
    const Vec3  initVelCmS   = fwdJolt * launchFwdCmS;
    if(!wasActive && !attachParkourSkillpacks(&initVelCmS))
      return false;
    const auto pelv = ragdoll->pelvisTransform();
    const Parkour::Vec3f anchorPol = {pelv.at(3,2) * 0.01f, -pelv.at(3,0) * 0.01f, floorYCm * 0.01f};
    const bool ok = ragdoll->requestParkourManeuver(Parkour::ManeuverKind::RollForward, 0.f, anchorPol, psi);
    Log::i("[parkour] trigger roll ok=", ok ? 1 : 0, " psi=", int(psi * 57.3f),
           " floor_cm=", int(floorYCm), " fwd_cm_s=", int(launchFwdCmS));
    if(!ok && !wasActive)
      stopParkourSkillpacks(false);
    return ok;
    }

  if(phys == nullptr)
    return false;

  // Probe ahead BEFORE attaching physics so plain Jump in open ground falls through untouched.
  DynamicWorld::RayLandResult hit;
  bool foundWall = false;
  for(float hCm : {75.f, 95.f, 55.f, 115.f}) {
    const Vec3 from = Vec3(posCm.x, floorYCm + hCm, posCm.z);
    hit = phys->ray(from, from + fwdJolt * 145.f);
    if(hit.hasCol) {
      foundWall = true;
      break;
      }
    }

  // Fallback downward surface probe 95 cm ahead catches pedestal tables whose edge sits between rays.
  Vec3 edgePoint = hit.v;
  if(!foundWall) {
    const auto topProbe = phys->landRay(Vec3(posCm.x, floorYCm + 175.f, posCm.z) + fwdJolt * 95.f, 220.f);
    if(topProbe.hasCol && (topProbe.v.y - floorYCm) >= 50.f && (topProbe.v.y - floorYCm) <= 135.f) {
      foundWall = true;
      edgePoint = posCm + fwdJolt * 65.f;
      }
    }
  if(!foundWall)
    return false;

  // Sample obstacle top surface height just behind the front face and 85 cm deeper to distinguish fence vs ledge.
  const Vec3 topNearFrom = Vec3(edgePoint.x, floorYCm + 175.f, edgePoint.z) + fwdJolt * 25.f;
  const auto topNear     = phys->landRay(topNearFrom, 220.f);
  if(!topNear.hasCol)
    return false;

  const float obsHeightM = (topNear.v.y - floorYCm) * 0.01f;
  if(obsHeightM < 0.50f || obsHeightM > 1.35f)
    return false;

  const Vec3 topFarFrom = Vec3(edgePoint.x, floorYCm + 175.f, edgePoint.z) + fwdJolt * 85.f;
  const auto topFar     = phys->landRay(topFarFrom, 220.f);
  const bool thinFence  = !topFar.hasCol || ((topFar.v.y - floorYCm) * 0.01f < obsHeightM - 0.35f);

  const float approachSpdMs = std::max(liveFwdCmS * 0.01f, std::hypot(parkourDesiredVelX, parkourDesiredVelY));
  Parkour::ManeuverKind kind = Parkour::ManeuverKind::Table78Mantle;
  if(thinFence) {
    kind = (approachSpdMs >= 1.8f) ? Parkour::ManeuverKind::Fence1Hand : Parkour::ManeuverKind::Fence2Hand;
    } else if(obsHeightM >= 0.92f) {
    kind = Parkour::ManeuverKind::Crate105Mantle;
    } else {
    kind = Parkour::ManeuverKind::Table78Mantle;
    }

  const float launchFwdCmS = std::clamp(liveFwdCmS, 240.f, 360.f);
  const Vec3  initVelCmS   = fwdJolt * launchFwdCmS;
  if(!wasActive && !attachParkourSkillpacks(&initVelCmS))
    return false;

  const Parkour::Vec3f obsAnchor = {edgePoint.z * 0.01f, -edgePoint.x * 0.01f, floorYCm * 0.01f};
  const bool ok = ragdoll->requestParkourManeuver(kind, obsHeightM, obsAnchor, psi);
  Log::i("[parkour] trigger kind=", int(kind), " h_cm=", int(obsHeightM * 100.f),
         " thin=", thinFence ? 1 : 0, " fwd_cm_s=", int(launchFwdCmS), " ok=", ok ? 1 : 0);
  if(!ok && !wasActive)
    stopParkourSkillpacks(false);
  return ok;
  }

bool Npc::triggerParkourPushRecovery(const Vec3& impulseNs) {
  if(!isParkourSkillEnabled(uint8_t(Parkour::SkillBit::Loco)))
    return false;
  if(!attachParkourSkillpacks(nullptr))
    return false;
  ragdoll->addImpulse(impulseNs, nullptr);
  Log::i("[parkour] trigger push-recovery impulse_ns=", int(std::hypot(impulseNs.x, impulseNs.z)));
  return true;
  }

void Npc::stopParkourSkillpacks(bool blend) {
  if(!parkourActive)
    return;
  parkourActive = false;
  if(ragdoll) {
    ragdoll->detachParkourController();
    releaseRagdoll(blend);
    }
  }

bool Npc::tickParkourSkillpacks(uint64_t /*dt*/) {
  // Hybrid Variant 1: everyday calm locomotion (stand/walk/run/stairs/combat) stays 100% native
  // full-skeleton animation + Motion Matching + FootIK + living Active Ragdoll v2.
  // Physical skill packs run on-demand during parkour maneuvers and push-recovery, then crossfade back.
  if(!parkourActive)
    return false;

  const bool wantActive =
    isPlayer() && isHuman() &&
    ParkourRuntime::isEnabled() &&
    ParkourRuntime::isAvailable() &&
    !isDead() && !isDown() && !isLiveRagdollFall() &&
    !isInWater() && !isSwim() && !isDive() &&
    interactive() == nullptr &&
    !usesSimplifiedMovement();

  if(!wantActive) {
    if(ragdoll && ragdoll->parkourIsUpright())
      exitParkourToLocomotion(true);
    else
      stopParkourSkillpacks(true);
    return false;
    }

  if(!ragdoll || !ragdoll->hasParkourController()) {
    parkourActive = false;
    return false;
    }

  // If teleported (e.g. goto / zone jump), cleanly release immediately.
  const auto pelv = ragdoll->pelvisTransform();
  const Vec3 pCm(pelv.at(3,0), pelv.at(3,1), pelv.at(3,2));
  const Vec3 npcPos = position();
  const float dx = npcPos.x - pCm.x;
  const float dy = (npcPos.y + 88.f) - pCm.y;
  const float dz = npcPos.z - pCm.z;
  if((dx * dx + dy * dy + dz * dz) > 150.f * 150.f) {
    stopParkourSkillpacks(false);
    return false;
    }

  // Feed current player WASD + facing yaw into the active maneuver / post-maneuver stabilization.
  const float curPsi = gothicRotRadToPolicyYaw(rotationRad());
  const uint64_t now = owner.tickCount();
  Parkour::StepCommand cmd;
  if(now >= parkourLastInputTick && (now - parkourLastInputTick) <= 120) {
    cmd.desiredVelX   = parkourDesiredVelX;
    cmd.desiredVelY   = parkourDesiredVelY;
    cmd.desiredYaw    = parkourDesiredYaw;
    cmd.hasDesiredYaw = parkourHasDesiredYaw;
    } else {
    cmd.desiredVelX   = 0.f;
    cmd.desiredVelY   = 0.f;
    cmd.desiredYaw    = curPsi;
    cmd.hasDesiredYaw = true;
    parkourDesiredYaw    = curPsi;
    parkourHasDesiredYaw = true;
    }
  ragdoll->setParkourCommand(cmd);

  // Seamless exit back to full-skeleton locomotion once maneuver completes and balance settles.
  if(!ragdoll->parkourInManeuver()) {
    const bool  hasMoveInput   = std::hypot(cmd.desiredVelX, cmd.desiredVelY) > 0.25f;
    const float needSettledSec = hasMoveInput ? 0.18f : 0.35f;
    if(ragdoll->parkourSettledUprightSec() >= needSettledSec) {
      exitParkourToLocomotion(true);
      return false;
      }
    const float activeSec = ragdoll->parkourActiveSec();
    if(activeSec >= 3.2f || (!ragdoll->parkourIsUpright() && activeSec >= 1.6f)) {
      if(!ragdoll->parkourIsUpright()) {
        Log::i("[parkour] hybrid failsafe getup active_ms=", int(activeSec * 1000.f));
        ragdoll->detachParkourController();
        parkourActive = false;
        recoverRagdoll(true);
        } else {
        exitParkourToLocomotion(true);
        }
      return false;
      }
    }

  lastEventTime = now;
  visual.processLayers(owner);
  syncRagdoll();
  return true;
  }
