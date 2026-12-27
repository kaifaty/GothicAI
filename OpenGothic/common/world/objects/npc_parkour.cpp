#include "npc.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>

#include "game/parkourruntime.h"
#include "physics/dynamicworld.h"
#include "physics/parkour_skill_router.h"
#include "physics/physics_handoff.h"
#include "physics/ragdoll.h"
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
  return parkourActive && ragdoll != nullptr && ragdoll->parkourController() != nullptr;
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

  auto& pi = ensureParkourInput();
  pi.desiredVelX   = cy * vxLoc - sy * vyLoc;
  pi.desiredVelY   = sy * vxLoc + cy * vyLoc;
  pi.desiredYaw    = psi;
  pi.hasDesiredYaw = true;
  pi.lastInputTick = owner.tickCount();
  }

void Npc::setParkourSkillEnabled(uint8_t skillBit, bool enabled) {
  if(skillBit == 0 || skillBit >= 64)
    return;
  const uint64_t mask = uint64_t(1) << skillBit;
  const uint64_t cur  = parkourInput ? parkourInput->enabledSkills : 0x1ull;
  const uint64_t next = enabled ? (cur | mask) : (cur & ~mask);
  if(next != cur)
    ensureParkourInput().enabledSkills = next;
  if(ragdoll != nullptr) {
    if(auto* pk = ragdoll->parkourController())
      pk->setSkillEnabled(static_cast<Parkour::SkillBit>(skillBit), enabled);
    }
  }

bool Npc::isParkourSkillEnabled(uint8_t skillBit) const {
  const uint64_t mask = parkourInput ? parkourInput->enabledSkills : 0x1ull;
  return skillBit < 64 && ((mask >> skillBit) & 1ull) != 0ull;
  }

bool Npc::attachParkourSkillpacks(const Vec3* overrideVelocityCmS) {
  if(isParkourSkillpacksActive())
    return true;
  if(!isPlayer() || !isHuman() ||
     !ParkourRuntime::isEnabled() || !ParkourRuntime::isAvailable() ||
     isDead() || isDown() || isLiveRagdollFall() ||
     mvAlgo.isTraversalActive() || bodyStateMasked() == BS_CLIMB ||
     mvAlgo.isInAir() || mvAlgo.isFalling() ||
     mvAlgo.isJumpUp() || mvAlgo.isClimb() ||
     isInWater() || mvAlgo.isSwim() || mvAlgo.isDive() ||
     interactive() != nullptr || usesSimplifiedMovement() ||
     ragdoll != nullptr)
    return false;

  living.reset();
  if(!createRagdoll(overrideVelocityCmS))
    return false;

  const uint64_t enabledSkills = parkourInput ? parkourInput->enabledSkills : 0x1ull;
  auto router = ParkourRuntime::createRouter(enabledSkills);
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

  parkourActive = true;
  auto& pi = ensureParkourInput();
  pi.desiredVelX   = 0.f;
  pi.desiredVelY   = 0.f;
  pi.desiredYaw    = gothicRotRadToPolicyYaw(rotationRad());
  pi.hasDesiredYaw = true;
  pi.lastInputTick = owner.tickCount();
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

  const auto* pk = ragdoll->parkourController();
  const int activeMs = pk != nullptr ? int(pk->activeSeconds() * 1000.f) : 0;

  // Capture Layer 5 foot/pelvis kinematics BEFORE releasing ragdoll so Layer 2A MotionMatcher
  // can pick up the exact stride phase in a single pass (Step 3).
  PhysicsHandoffState handoff;
  const bool directToLayer2A = canHandoffPhysicsToMotionMatch();
  if(directToLayer2A) {
    if(const auto* skel = visual.visualSkeleton())
      handoff = PhysicsHandoffState::captureFromRagdoll(*ragdoll, *skel, at.y, rotationRad(), false);
    }

  setViewPosition(at);
  physic.setPosition(at);
  auto& objMat = ensureRagdollState().objectMatrix;
  objMat.identity();
  objMat.translate(x, y, z);
  objMat.rotateOY(90.f - angle);
  objMat.scale(sz[0], sz[1], sz[2]);
  visual.setObjMatrix(objMat, false);
  visual.pose().clearGaze();
  visual.pose().stopAllAnim();
  visual.startAnimAndGet("S_RUN", owner.tickCount(), true);
  if(handoff.valid && handoffPhysicsToMotionMatch(handoff, at.y)) {
    stopParkourSkillpacks(false);
    } else {
    stopParkourSkillpacks(blend);
    }
  if(ragdollState) {
    ragdollState->hasLastPosition = false;
    ragdollState->lastVelocity    = {};
    }
  mvAlgo.clearSpeed();
  durtyTranform = TR_Pos | TR_Rot | TR_Scale;
  Log::i("[parkour] hybrid exit to locomotion at pos=(",
         int(at.x), ",", int(at.y), ",", int(at.z), ") yaw=", int(angle),
         " active_ms=", activeMs, " layer2a=", int(handoff.valid && isMotionMatchActive()));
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

bool Npc::tickParkourSkillpacks(uint64_t dt) {
  // Variant I Layer 5: everyday locomotion/combat/traversal stays in Layers 1-4;
  // full Jolt physics + RL loco Push-Recovery activates on 90..450 N*s impulses and blends back.
  if(!parkourActive)
    return false;

  auto* pk = ragdoll != nullptr ? ragdoll->parkourController() : nullptr;
  const bool wantActive =
    isPlayer() && isHuman() &&
    ParkourRuntime::isEnabled() &&
    ParkourRuntime::isAvailable() &&
    !isDead() && !isDown() && !isLiveRagdollFall() &&
    !isInWater() && !mvAlgo.isSwim() && !mvAlgo.isDive() &&
    interactive() == nullptr &&
    !usesSimplifiedMovement();

  if(!wantActive) {
    if(pk != nullptr && pk->isUpright())
      exitParkourToLocomotion(true);
    else
      stopParkourSkillpacks(true);
    return false;
    }

  if(pk == nullptr) {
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

  // Feed current player WASD + facing yaw into Push-Recovery stabilization.
  const float curPsi = gothicRotRadToPolicyYaw(rotationRad());
  const uint64_t now = owner.tickCount();
  auto& pi = ensureParkourInput();
  Parkour::StepCommand cmd;
  if(now >= pi.lastInputTick && (now - pi.lastInputTick) <= 120) {
    cmd.desiredVelX   = pi.desiredVelX;
    cmd.desiredVelY   = pi.desiredVelY;
    cmd.desiredYaw    = pi.desiredYaw;
    cmd.hasDesiredYaw = pi.hasDesiredYaw;
    } else {
    cmd.desiredVelX   = 0.f;
    cmd.desiredVelY   = 0.f;
    cmd.desiredYaw    = curPsi;
    cmd.hasDesiredYaw = true;
    pi.desiredYaw     = curPsi;
    pi.hasDesiredYaw  = true;
    }
  pk->setCommand(cmd);

  // Seamless exit back to locomotion once balance settles (or failsafe recoverRagdoll if knocked down).
  if(!pk->inManeuver()) {
    const bool  hasMoveInput   = std::hypot(cmd.desiredVelX, cmd.desiredVelY) > 0.25f;
    const float needSettledSec = hasMoveInput ? 0.18f : 0.35f;
    if(pk->settledUprightSeconds() >= needSettledSec) {
      exitParkourToLocomotion(true);
      return false;
      }
    const float activeSec = pk->activeSeconds();
    if(activeSec >= 3.2f || (!pk->isUpright() && activeSec >= 1.6f)) {
      if(!pk->isUpright()) {
        Log::i("[parkour] push-recovery failsafe getup active_ms=", int(activeSec * 1000.f));
        ragdoll->detachParkourController();
        ragdoll->setAllowSleeping(true);
        parkourActive = false;
        highFallRagdoll = true;
        auto& hf = ensureRagdollState().highFall;
        hf = {};
        hf.startTick    = now;
        hf.landed       = true;
        hf.landTick     = now;
        hf.entryY       = position().y;
        hf.entryPelvisY = pCm.y;
        return tickHighFallRagdoll(dt);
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
