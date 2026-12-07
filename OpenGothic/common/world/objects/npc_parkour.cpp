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

inline float wrapAngleRad(float a) {
  while(a >  Pi) a -= 2.f * Pi;
  while(a < -Pi) a += 2.f * Pi;
  return a;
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

bool Npc::tryTriggerParkourManeuver(bool preferRoll) {
  if(!isParkourSkillpacksActive())
    return false;
  if(ragdoll->parkourInManeuver())
    return true;

  const auto pelvis = ragdoll->pelvisTransform();
  const Vec3 posCm(pelvis.at(3,0), pelvis.at(3,1), pelvis.at(3,2));
  const float rotRad = rotationRad();
  const float psi    = gothicRotRadToPolicyYaw(rotRad);
  const Vec3 fwdJolt(std::cos(rotRad), 0.f, std::sin(rotRad));

  auto* phys = owner.physic();
  float floorYCm = posCm.y - 88.f;
  if(phys != nullptr) {
    const auto fl = phys->landRay(posCm + Vec3(0.f, 40.f, 0.f), 250.f);
    if(fl.hasCol)
      floorYCm = fl.v.y;
    }

  const Parkour::Vec3f anchorPol = {posCm.z * 0.01f, -posCm.x * 0.01f, floorYCm * 0.01f};
  if(preferRoll) {
    const bool ok = ragdoll->requestParkourManeuver(Parkour::ManeuverKind::RollForward, 0.f, anchorPol, psi);
    Log::i("[parkour] trigger roll ok=", ok ? 1 : 0, " psi=", int(psi * 57.3f), " floor_cm=", int(floorYCm));
    return ok;
    }

  if(phys == nullptr)
    return false;

  // 4-height front wall probe (75 cm catches tabletops, 95/55/115 cm catches fences & crates).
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
  if(!foundWall) {
    Log::i("[parkour] jump probe: no obstacle ahead");
    return false;
    }

  // Sample obstacle top surface height just behind the front face and 75 cm deeper to distinguish fence vs ledge.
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

  const float desSpd = std::hypot(parkourDesiredVelX, parkourDesiredVelY);
  Parkour::ManeuverKind kind = Parkour::ManeuverKind::Table78Mantle;
  if(thinFence) {
    kind = (desSpd >= 1.8f) ? Parkour::ManeuverKind::Fence1Hand : Parkour::ManeuverKind::Fence2Hand;
    } else if(obsHeightM >= 0.92f) {
    kind = Parkour::ManeuverKind::Crate105Mantle;
    } else {
    kind = Parkour::ManeuverKind::Table78Mantle;
    }

  const Parkour::Vec3f obsAnchor = {edgePoint.z * 0.01f, -edgePoint.x * 0.01f, floorYCm * 0.01f};
  const bool ok = ragdoll->requestParkourManeuver(kind, obsHeightM, obsAnchor, psi);
  Log::i("[parkour] trigger kind=", int(kind), " h_cm=", int(obsHeightM * 100.f), " thin=", thinFence ? 1 : 0, " ok=", ok ? 1 : 0);
  return ok;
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
  if(!isPlayer() || !isHuman())
    return false;

  const bool wantActive =
    ParkourRuntime::isEnabled() &&
    ParkourRuntime::isAvailable() &&
    !isDead() && !isDown() && !isLiveRagdollFall() &&
    !isInWater() && !isSwim() && !isDive() &&
    interactive() == nullptr &&
    !usesSimplifiedMovement();

  if(!wantActive) {
    if(parkourActive)
      stopParkourSkillpacks(true);
    return false;
    }

  // If teleported (e.g. goto / zone jump) or snapped by a scripted face (>30 deg in a single tick),
  // cleanly release and re-spawn upright at the new location/orientation on the same tick.
  const float curPsi = gothicRotRadToPolicyYaw(rotationRad());
  if(parkourActive && ragdoll) {
    const auto pelv = ragdoll->pelvisTransform();
    const Vec3 pCm(pelv.at(3,0), pelv.at(3,1), pelv.at(3,2));
    const Vec3 npcPos = position();
    const float dx = npcPos.x - pCm.x;
    const float dy = (npcPos.y + 88.f) - pCm.y;
    const float dz = npcPos.z - pCm.z;
    const bool teleported = (dx * dx + dy * dy + dz * dz) > 150.f * 150.f;
    const bool snappedYaw = parkourHasDesiredYaw && std::abs(wrapAngleRad(curPsi - parkourDesiredYaw)) > 0.50f;
    if(teleported || snappedYaw) {
      stopParkourSkillpacks(false);
      }
    }

  if(!parkourActive) {
    living.reset();
    if(!createRagdoll())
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
      // while still capturing 50..135 cm tables, fences, and crates cleanly!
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
    const auto pelv = ragdoll->pelvisTransform();
    Log::i("[parkour] active skill-pack controller attached at pos=(",
           int(pelv.at(3,0)), ",", int(pelv.at(3,1)), ",", int(pelv.at(3,2)), ")");
    }

  if(!ragdoll || !ragdoll->hasParkourController()) {
    parkourActive = false;
    return false;
    }

  // Decay stale movement input if no PlayerControl update arrived recently.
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

  lastEventTime = now;
  visual.processLayers(owner);
  syncRagdoll();
  return true;
  }
