#include "traversalsignal.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;

namespace {

constexpr float Pi = 3.14159265358979323846f;

float degToCos(float deg) {
  return std::cos(std::clamp(deg, 0.f, 89.f) * (Pi / 180.f));
  }

float smoothStep(float t) {
  const float x = std::clamp(t, 0.f, 1.f);
  return x * x * (3.f - 2.f * x);
  }

float smootherStep(float t) {
  const float x = std::clamp(t, 0.f, 1.f);
  return x * x * x * (x * (x * 6.f - 15.f) + 10.f);
  }

Vec3 flatUnit(Vec3 v, Vec3 fallback = {0.f, 0.f, 1.f}) {
  v.y = 0.f;
  const float len = v.length();
  if(!std::isfinite(len) || len < 1.e-4f)
    return fallback;
  return v / len;
  }

bool isFiniteVec(const Vec3& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  }

} // namespace

const char* TraversalSignal::kindName(Kind k) {
  switch(k) {
    case Kind::None:        return "none";
    case Kind::Vault:       return "vault";
    case Kind::MantleLow:   return "mantle_low";
    case Kind::MantleMid:   return "mantle_mid";
    case Kind::ClimbHigh:   return "climb_high";
    case Kind::RollForward: return "roll_forward";
    }
  return "none";
  }

const char* TraversalSignal::clipName(const Plan& plan) {
  switch(plan.kind) {
    case Kind::Vault:       return (plan.handMask & 1u) != 0u ? "T_VAULT_L" : "T_VAULT_R";
    case Kind::MantleLow:   return "T_MANTLE_LOW";
    case Kind::MantleMid:   return "T_MANTLE_MID";
    case Kind::RollForward: return "T_ROLL_FORWARD";
    case Kind::ClimbHigh:
    case Kind::None:        return nullptr;
    }
  return nullptr;
  }

TraversalSignal::Plan TraversalSignal::makeRollForward(const Vec3& origin, const Vec3& facing, bool running) {
  Plan out;
  if(!isFiniteVec(origin))
    return out;
  const Vec3 dir = flatUnit(facing);
  out.kind             = Kind::RollForward;
  out.startPos         = origin;
  out.frontLedge       = origin;
  out.frontLedgeNormal = {0.f, 1.f, 0.f};
  out.approachDir      = dir;
  out.endPos           = origin + dir * RollDistanceCm;
  out.obstacleHeightCm = 0.f;
  out.obstacleDepthCm  = 0.f;
  out.durationSec      = RollDurationSec;
  out.handIn           = 0.f;
  out.handOut          = 0.f;
  out.handMask         = 0u;
  out.exitRunning      = running;
  out.needsJumpUp      = false;
  return out;
  }

float TraversalSignal::maxReachableHeight(const GuildLimits& g) {
  if(g.jumpUp <= 0.f && g.jumpLow <= 0.f)
    return 0.f;
  return std::max(0.f, g.jumpUp) + std::max(0.f, g.jumpLow);
  }

TraversalSignal::Plan TraversalSignal::select(const Input& in) {
  Plan out;
  if(!in.jumpBuffered || in.inWater || in.inAir || in.sliding)
    return out;
  if(!in.probe.hasFrontLedge || !in.probe.pathClear)
    return out;
  if(!isFiniteVec(in.origin) || !isFiniteVec(in.probe.frontLedge))
    return out;

  const Vec3 fwd = flatUnit(in.facing);
  const float headingCos = degToCos(in.guild.climbHeadingDeg);
  const float slideCos   = degToCos(in.guild.slideAngleDeg);

  // Reject glancing approaches beyond climb_heading_angle (default 50 deg).
  if(in.probe.hasFrontWall && isFiniteVec(in.probe.frontNormal)) {
    const Vec3 wallInto = flatUnit(in.probe.frontNormal * -1.f, fwd);
    if(Vec3::dotProduct(fwd, wallInto) < headingCos)
      return out;
    }

  const float dY = in.probe.frontLedge.y - in.origin.y;
  const float maxH = maxReachableHeight(in.guild);
  // Hard reachability invariant: never below stepHeight, never above vanilla jumpUp + jumpLow.
  if(!std::isfinite(dY) || dY <= in.guild.stepHeight || dY > maxH)
    return out;

  const Vec3 approach = (in.probe.hasFrontWall && isFiniteVec(in.probe.frontNormal))
      ? flatUnit(in.probe.frontNormal * -1.f, fwd)
      : fwd;

  // 1. Running Speed / Safety Vault over thin 60..120 cm obstacles (<= 65 cm deep) with safe BackFloor.
  if(in.running &&
     in.avgSpeedCmS >= VaultMinSpeedCmS &&
     dY >= VaultMinHeightCm && dY <= VaultMaxHeightCm &&
     in.probe.hasBackLedge &&
     in.probe.obstacleDepthCm > 0.f && in.probe.obstacleDepthCm <= VaultMaxDepthCm &&
     in.probe.hasBackFloor && in.probe.backFloorClear &&
     isFiniteVec(in.probe.backFloor) &&
     in.probe.frontLedgeNormal.y >= 0.5f &&
     in.probe.backFloorNormal.y >= slideCos) {
    const float dropCm = in.probe.frontLedge.y - in.probe.backFloor.y;
    const float maxSafeDrop = std::max(0.f, in.guild.falldownHeight);
    if(std::isfinite(dropCm) && dropCm <= maxSafeDrop) {
      out.kind             = Kind::Vault;
      out.startPos         = in.origin;
      out.frontLedge       = in.probe.frontLedge;
      out.frontLedgeNormal = in.probe.frontLedgeNormal;
      out.approachDir      = approach;
      out.endPos           = in.probe.backFloor;
      out.obstacleHeightCm = dY;
      out.obstacleDepthCm  = in.probe.obstacleDepthCm;
      out.durationSec      = 0.62f;
      out.handIn           = 0.22f;
      out.handOut          = 0.56f;
      int handIdx          = in.preferredHand;
      if(handIdx != 0 && handIdx != 1) {
        // Choose support hand on the side angled slightly closer to the obstacle rail; default right (1).
        const float crossY = fwd.x * approach.z - fwd.z * approach.x;
        handIdx = crossY > 0.08f ? 0 : 1;
        }
      out.handMask    = uint8_t(handIdx == 0 ? 1u : 2u);
      out.exitRunning = true;
      out.needsJumpUp = false;
      return out;
      }
    }

  // 2. Mantle / Climb onto obstacle top: requires passable non-sliding top surface + capsule clearance.
  if(!in.probe.frontLedgeClear || in.probe.frontLedgeNormal.y < slideCos)
    return out;

  const Vec3 standPos(in.probe.frontLedge.x + approach.x * StandOffsetCm,
                      in.probe.frontLedge.y,
                      in.probe.frontLedge.z + approach.z * StandOffsetCm);

  out.startPos         = in.origin;
  out.frontLedge       = in.probe.frontLedge;
  out.frontLedgeNormal = in.probe.frontLedgeNormal;
  out.approachDir      = approach;
  out.endPos           = standPos;
  out.obstacleHeightCm = dY;
  out.obstacleDepthCm  = in.probe.obstacleDepthCm;

  // Preserve exact vanilla threshold split: jumpLow (105), min(jumpMid, jumpUp) (200), jumpUp + jumpLow (305).
  const float midCeiling = std::min(in.guild.jumpMid, in.guild.jumpUp);
  if(dY <= in.guild.jumpLow) {
    out.kind        = Kind::MantleLow;
    out.durationSec = in.running ? 0.56f : 0.64f;
    out.handIn      = 0.f;
    out.handOut     = 0.f;
    out.handMask    = 0u;
    out.exitRunning = in.running;
    out.needsJumpUp = false;
    return out;
    }

  if(dY <= midCeiling) {
    out.kind        = Kind::MantleMid;
    out.durationSec = in.running ? 0.82f : 0.92f;
    out.handIn      = 0.14f;
    out.handOut     = 0.68f;
    out.handMask    = 3u; // both hands on FrontLedge
    out.exitRunning = in.running;
    out.needsJumpUp = false;
    return out;
    }

  out.kind        = Kind::ClimbHigh;
  out.durationSec = 1.08f;
  out.handIn      = 0.12f;
  out.handOut     = 0.64f;
  out.handMask    = 3u; // both hands pull up on FrontLedge
  out.exitRunning = false;
  out.needsJumpUp = true;
  return out;
  }

Vec3 TraversalSignal::warpPosition(const Plan& plan, float u) {
  if(!plan.active())
    return plan.startPos;
  if(u <= 0.f)
    return plan.startPos;
  if(u >= 1.f)
    return plan.endPos;

  if(plan.kind == Kind::RollForward) {
    // Desired horizontal roll travel; MoveAlgo::tickTraversal applies incremental swept collision + ground conformance.
    const float t = smoothStep(u);
    return Vec3(plan.startPos.x + (plan.endPos.x - plan.startPos.x) * t,
                plan.startPos.y,
                plan.startPos.z + (plan.endPos.z - plan.startPos.z) * t);
    }

  if(plan.kind == Kind::Vault) {
    // Vault arc: smooth XZ glide across the obstacle while hips clear frontLedge + VaultClearanceCm at peak.
    const float peakU = 0.42f;
    const float peakY = std::max({plan.startPos.y, plan.endPos.y, plan.frontLedge.y}) + VaultClearanceCm;
    const float xzT   = smootherStep(u);
    Vec3 p;
    p.x = plan.startPos.x + (plan.endPos.x - plan.startPos.x) * xzT;
    p.z = plan.startPos.z + (plan.endPos.z - plan.startPos.z) * xzT;
    if(u <= peakU) {
      const float riseT = smoothStep(u / peakU);
      p.y = plan.startPos.y + (peakY - plan.startPos.y) * riseT;
      } else {
      const float fallT = smoothStep((u - peakU) / (1.f - peakU));
      p.y = peakY + (plan.endPos.y - peakY) * fallT;
      }
    return p;
    }

  // MantleLow / MantleMid / ClimbHigh:
  // Rise cleanly before stepping horizontally onto the top so the capsule never clips the front wall,
  // then glide forward to exact endPos with zero final teleport.
  const float liftEndU = plan.kind == Kind::MantleLow ? 0.58f
                       : plan.kind == Kind::MantleMid ? 0.64f
                                                      : 0.68f;
  const float stepStartU = liftEndU * 0.45f;
  const float yT  = smootherStep(u / liftEndU);
  const float xzT = smootherStep((u - stepStartU) / (1.f - stepStartU));

  // Keep a tiny horizontal approach (up to 15% of total XZ) during the lift, then complete the step-out.
  const float preApproach = 0.15f * smoothStep(u / liftEndU);
  const float horiz       = std::clamp(preApproach + (1.f - preApproach) * xzT, 0.f, 1.f);

  Vec3 p;
  p.x = plan.startPos.x + (plan.endPos.x - plan.startPos.x) * horiz;
  p.y = plan.startPos.y + (plan.endPos.y - plan.startPos.y) * yT;
  p.z = plan.startPos.z + (plan.endPos.z - plan.startPos.z) * horiz;
  return p;
  }

TraversalSignal::HandTargets TraversalSignal::handTargets(const Plan& plan, float u,
                                                          const Vec3& rightDir,
                                                          float shoulderHalfWidthCm) {
  HandTargets out;
  if(!plan.active() || plan.handMask == 0u || u < plan.handIn || u > plan.handOut)
    return out;

  const Vec3 right = flatUnit(rightDir, {1.f, 0.f, 0.f});
  const float halfW = std::clamp(shoulderHalfWidthCm, 6.f, 26.f);
  out.active = true;
  out.toward = flatUnit(plan.approachDir);

  if((plan.handMask & 3u) == 3u) {
    // Two-hand MantleMid / ClimbHigh support on FrontLedge.
    out.has[0]    = true;
    out.has[1]    = true;
    out.point[0]  = plan.frontLedge - right * halfW;
    out.point[1]  = plan.frontLedge + right * halfW;
    out.normal[0] = plan.frontLedgeNormal;
    out.normal[1] = plan.frontLedgeNormal;
    } else if((plan.handMask & 1u) != 0u) {
    // Single left-hand Vault support.
    out.has[0]    = true;
    out.point[0]  = plan.frontLedge - right * (halfW * 0.35f);
    out.normal[0] = plan.frontLedgeNormal;
    } else if((plan.handMask & 2u) != 0u) {
    // Single right-hand Vault support.
    out.has[1]    = true;
    out.point[1]  = plan.frontLedge + right * (halfW * 0.35f);
    out.normal[1] = plan.frontLedgeNormal;
    }
  return out;
  }
