#include "movealgo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "game/gamerules.h"
#include "settings.h"
#include "world/benchhooks.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace {

constexpr float Pi = 3.14159265358979323846f;

Vec3 flatUnit(Vec3 v, Vec3 fallback = {0.f, 0.f, 1.f}) {
  v.y = 0.f;
  const float len = v.length();
  if(!std::isfinite(len) || len < 1.e-4f)
    return fallback;
  return v / len;
  }

float angleDiffDeg(float a, float b) {
  float d = std::fmod(b - a + 540.f, 360.f) - 180.f;
  return d;
  }

} // namespace

void MoveAlgo::bufferTraversalJump() {
  if(!Settings::physicsFlags().traversal || !npc.isPlayer())
    return;
  traversal.jumpBuffer.press(npc.world().tickCount());
  }

bool MoveAlgo::hasBufferedTraversalJump() const {
  if(!Settings::physicsFlags().traversal || !npc.isPlayer())
    return false;
  return traversal.jumpBuffer.active(npc.world().tickCount());
  }

void MoveAlgo::bufferTraversalRoll() {
  if(!Settings::physicsFlags().traversal || !npc.isPlayer())
    return;
  traversal.rollBuffer.press(npc.world().tickCount());
  }

bool MoveAlgo::hasBufferedTraversalRoll() const {
  if(!Settings::physicsFlags().traversal || !npc.isPlayer())
    return false;
  return traversal.rollBuffer.active(npc.world().tickCount());
  }

float MoveAlgo::traversalPhase() const {
  if(!traversal.active)
    return 0.f;
  const float durMs = std::max(traversal.plan.durationSec * 1000.f, 150.f);
  return std::clamp(float(traversal.elapsedMs) / durMs, 0.f, 1.f);
  }

void MoveAlgo::cancelTraversal() {
  const bool wasActive = traversal.active;
  traversal.active      = false;
  traversal.hangStarted = false;
  traversal.elapsedMs   = 0;
  traversal.plan        = {};
  traversal.hands       = {};
  traversal.jumpBuffer.consume();
  traversal.rollBuffer.consume();
  if(wasActive)
    npc.stopTraversalXsomaClip(false);
  }

TraversalSignal::HandTargets MoveAlgo::traversalHandTargets() const {
  if(!traversal.active)
    return {};
  return traversal.hands;
  }

bool MoveAlgo::tryStartTraversal(bool running) {
  if(!Settings::physicsFlags().traversal || !npc.isPlayer() || !npc.isHuman())
    return false;
  if(traversal.active || npc.isDown() || npc.isLiveRagdollFall() ||
     npc.interactive() != nullptr || npc.usesSimplifiedMovement() ||
     !npc.physic.isEnabled())
    return false;
  if(flags == ClimbUp || flags == JumpUp || flags == InAir || flags == Falling ||
     flags == Slide || flags == InWater || flags == Swim || flags == Dive)
    return false;

  const uint64_t now = npc.world().tickCount();
  if(!traversal.jumpBuffer.active(now))
    return false;

  auto& w = npc.world();
  auto* phys = w.physic();
  if(phys == nullptr)
    return false;

  const auto& g = w.rules().guildVal();
  const auto gl = npc.guild();

  TraversalSignal::GuildLimits limits;
  limits.stepHeight      = std::max(30.f, float(g.step_height[gl]));
  limits.jumpLow         = float(g.jumplow_height[gl]);
  limits.jumpMid         = float(g.jumpmid_height[gl]);
  limits.jumpUp          = float(g.jumpup_height[gl]);
  limits.falldownHeight  = float(g.falldown_height[gl]);
  limits.slideAngleDeg   = g.slide_angle[gl] > 0 ? float(g.slide_angle[gl]) : 50.f;
  limits.climbHeadingDeg = g.climb_heading_angle[gl] > 0 ? float(g.climb_heading_angle[gl]) : 50.f;

  const float maxH = TraversalSignal::maxReachableHeight(limits);
  if(maxH <= limits.stepHeight)
    return false;

  const Vec3  pos0 = npc.physic.position();
  const float yaw  = npc.rotationRad();
  const Vec3  fwd  = {std::cos(yaw), 0.f, std::sin(yaw)};

  const float speedCmS = std::max({
      Vec3(virtualGroundVelocity.x, 0.f, virtualGroundVelocity.z).length(),
      reach.avgSpeed,
      running ? TraversalSignal::VaultMinSpeedCmS : 0.f
      });

  // Strict ray budget: <= 8 rays total, executed ONLY on jump press / 150 ms buffer.
  uint32_t rays = 0;
  TraversalSignal::Probe pr;
  const float frontRange = running ? 130.f : 95.f;

  // Front wall probe: waist (75 cm), upper rail (100 cm), low fence (50 cm), then tall ledge (145 cm).
  // Uses phys->ray (landscape/vob solid mask, never hits own ActiveBody/LivingBody/NPC).
  // Ray budget <= 8 in all paths: if 145 cm is needed, dY > VaultMaxHeightCm skips vault rays (4+1+1+1 = 7);
  // for <= 120 cm obstacles at most 3 front rays run (3+1+1+3 = 8).
  DynamicWorld::RayLandResult hit;
  constexpr float ProbeHeights[4] = {75.f, 100.f, 50.f, 145.f};
  for(float h : ProbeHeights) {
    const Vec3 rFrom = pos0 + Vec3(0.f, h, 0.f);
    hit = phys->ray(rFrom, rFrom + fwd * frontRange);
    ++rays;
    if(hit.hasCol && (hit.n.quadLength() < 1.e-4f || std::abs(hit.n.y) <= 0.65f))
      break;
    }
  if(!hit.hasCol || (hit.n.quadLength() >= 1.e-4f && std::abs(hit.n.y) > 0.65f)) {
    traversal.lastRays = rays;
    return false;
    }

  // DynamicWorld::toResult leaves hit.n == {0,0,0} for non-landscape vobs (tables, crates, fences).
  const Vec3 wallNormal = hit.n.quadLength() >= 1.e-4f ? hit.n : (fwd * -1.f);
  pr.hasFrontWall = true;
  pr.frontHit     = hit.v;
  pr.frontNormal  = wallNormal;

  const Vec3 approach = flatUnit(wallNormal * -1.f, fwd);

  // Cap topStartY below any indoor ceiling/overhang directly above the hero so downward
  // FrontLedge probes inside rooms/taverns/caves never start above the roof.
  float topStartY = pos0.y + maxH + 15.f;
  const auto ceilRay = phys->ray(pos0 + Vec3(0.f, 100.f, 0.f), Vec3(pos0.x, topStartY + 10.f, pos0.z));
  ++rays;
  if(ceilRay.hasCol)
    topStartY = std::min(topStartY, ceilRay.v.y - 12.f);

  // Downward FrontLedge probe just past the front face (+8 cm catches thin 12-15 cm fences too).
  const Vec3 ledgeXZ(hit.v.x + approach.x * 8.f, pos0.y, hit.v.z + approach.z * 8.f);
  const float downDist  = std::max(10.f, topStartY - (pos0.y + limits.stepHeight * 0.5f));
  const auto ledgeRay = phys->landRay(Vec3(ledgeXZ.x, topStartY, ledgeXZ.z), downDist);
  ++rays;
  if(!ledgeRay.hasCol) {
    traversal.lastRays = rays;
    return false;
    }

  pr.hasFrontLedge    = true;
  pr.frontLedge       = ledgeRay.v;
  pr.frontLedgeNormal = ledgeRay.n.quadLength() >= 1.e-4f ? ledgeRay.n : Vec3(0.f, 1.f, 0.f);

  const float dY = ledgeRay.v.y - pos0.y;
  if(dY <= limits.stepHeight || dY > maxH) {
    traversal.lastRays = rays;
    return false;
    }

  // Vault depth + BackFloor rays (ONLY when running and height is in Vault range 60..120 cm).
  if(running && speedCmS >= TraversalSignal::VaultMinSpeedCmS &&
     dY >= TraversalSignal::VaultMinHeightCm && dY <= TraversalSignal::VaultMaxHeightCm) {
    const float probeTopY = ledgeRay.v.y + 30.f;
    const float depthSpan = dY + 45.f;
    // Ray 4: check obstacle depth at +40 cm past front face.
    const auto d1 = phys->landRay(Vec3(hit.v.x + approach.x * 40.f, probeTopY, hit.v.z + approach.z * 40.f), depthSpan);
    ++rays;
    float foundDepth = 0.f;
    if(!d1.hasCol || d1.v.y < ledgeRay.v.y - 25.f) {
      foundDepth = 30.f;
      } else {
      // Ray 5: check obstacle depth at +72 cm past front face (VaultMaxDepthCm = 65 cm).
      const auto d2 = phys->landRay(Vec3(hit.v.x + approach.x * 72.f, probeTopY, hit.v.z + approach.z * 72.f), depthSpan);
      ++rays;
      if(!d2.hasCol || d2.v.y < ledgeRay.v.y - 25.f)
        foundDepth = 60.f;
      }

    if(foundDepth > 0.f && foundDepth <= TraversalSignal::VaultMaxDepthCm) {
      pr.hasBackLedge    = true;
      pr.obstacleDepthCm = foundDepth;
      // Ray 6: BackFloor landing probe past BackLedge.
      const float landDist = foundDepth + TraversalSignal::BackFloorOffsetCm;
      const Vec3  backProbe(hit.v.x + approach.x * landDist,
                            ledgeRay.v.y + 30.f,
                            hit.v.z + approach.z * landDist);
      const auto backRay = phys->landRay(backProbe, limits.falldownHeight + 100.f);
      ++rays;
      if(backRay.hasCol) {
        pr.hasBackFloor    = true;
        pr.backFloor       = backRay.v;
        pr.backFloorNormal = backRay.n.quadLength() >= 1.e-4f ? backRay.n : Vec3(0.f, 1.f, 0.f);
        DynamicWorld::CollisionTest info;
        const Vec3 apex(hit.v.x + approach.x * (foundDepth * 0.5f),
                        ledgeRay.v.y + TraversalSignal::VaultClearanceCm,
                        hit.v.z + approach.z * (foundDepth * 0.5f));
        const Vec3 startLift(pos0.x, ledgeRay.v.y + TraversalSignal::VaultClearanceCm, pos0.z);
        const bool clearUp   = npc.physic.testMove(startLift, pos0, info);
        const bool clearOver = clearUp && npc.physic.testMove(apex, startLift, info);
        const Vec3 landClear(backRay.v.x, backRay.v.y + 4.f, backRay.v.z);
        const bool clearDown = clearOver && npc.physic.testMove(landClear, Vec3(backRay.v.x, apex.y, backRay.v.z), info);
        pr.pathClear      = clearUp;
        pr.backFloorClear = clearDown;
        }
      }
    }

  // Mantle / Climb clearance & top surface support check (mirrors vanilla Npc::tryJump).
  if(!pr.backFloorClear) {
    const Vec3 standXZ(ledgeRay.v.x + approach.x * TraversalSignal::StandOffsetCm,
                       ledgeRay.v.y,
                       ledgeRay.v.z + approach.z * TraversalSignal::StandOffsetCm);
    // Ensure solid walkable top at final standPos.
    const auto topSupport = phys->landRay(Vec3(standXZ.x, ledgeRay.v.y + 35.f, standXZ.z), 80.f);
    ++rays;
    const bool  hasTopFloor = topSupport.hasCol && std::abs(topSupport.v.y - ledgeRay.v.y) <= 35.f;
    const float standY      = hasTopFloor ? (std::max(ledgeRay.v.y, topSupport.v.y) + 4.f) : (ledgeRay.v.y + 4.f);
    const Vec3  pos1(pos0.x, standY, pos0.z);
    const Vec3  pos2(standXZ.x, standY, standXZ.z);
    DynamicWorld::CollisionTest info;
    DynamicWorld::CollisionTest slideOut;
    const bool moveUpOk    = npc.physic.testMove(pos1, pos0, info);
    const bool moveTopOk   = moveUpOk && npc.physic.testMove(pos2, pos1, info);
    const bool noSlide     = moveTopOk && !testSlide(pos2, slideOut);
    pr.pathClear       = moveUpOk;
    pr.frontLedgeClear = hasTopFloor && moveTopOk && noSlide;
    }

  traversal.lastRays = rays;

  TraversalSignal::Input in;
  in.origin       = pos0;
  in.facing       = fwd;
  in.avgSpeedCmS  = speedCmS;
  in.running      = running;
  in.jumpBuffered = true;
  in.inWater      = isInWater() || isSwim() || isDive();
  in.inAir        = isInAir() || isFalling();
  in.sliding      = isSlide();
  in.guild        = limits;
  in.probe        = pr;

  const auto plan = TraversalSignal::select(in);
  if(!plan.active())
    return false;

  // Consume jump buffer and begin smooth Motion Warping traversal!
  traversal.jumpBuffer.consume();
  traversal.plan        = plan;
  traversal.hands       = {};
  traversal.active      = true;
  traversal.hangStarted = false;
  traversal.elapsedMs   = 0;

  if(virtualBodyOwned) {
    npc.physic.resetVirtual();
    virtualBodyOwned = false;
    }
  virtualMovementActive = false;
  virtualGroundVelocity = {};
  clearSpeed();

  npc.setPosition(pos0);
  npc.visual.setAnimRotate(npc, 0);

  // Stage 4 native X-SOMA clips (zero BIP01 dependency) with seamless AnimationSolver fallback.
  const char* customClip = TraversalSignal::clipName(plan);
  const bool xsomaClipOk = (customClip != nullptr) && npc.startTraversalXsomaClip(customClip);

  const Animation::Sequence* sq = nullptr;
  if(!xsomaClipOk && customClip != nullptr)
    sq = npc.visual.startAnimAndGet(customClip, now, true);
  if(sq == nullptr) {
    Npc::Anim fallback = Npc::Anim::JumpUpLow;
    if(plan.kind == TraversalSignal::Kind::MantleMid)
      fallback = Npc::Anim::JumpUpMid;
    else if(plan.kind == TraversalSignal::Kind::ClimbHigh)
      fallback = Npc::Anim::JumpUp;
    sq = npc.setAnimAngGet(fallback);
    }
  if(!xsomaClipOk && sq == nullptr) {
    cancelTraversal();
    return false;
    }

  climbStart  = now;
  climbPos0   = pos0;
  climbHeight = plan.endPos.y;
  setState(ClimbUp);

  if(Bench::isActive()) {
    const auto who = Bench::who(&npc);
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "traversal_start %.*s: kind %s h_cm %.1f depth_cm %.1f spd %.0f rays %u handMask %u dur %.2f xsoma %d",
                  int(who.size()), who.data(), TraversalSignal::kindName(plan.kind),
                  double(plan.obstacleHeightCm), double(plan.obstacleDepthCm),
                  double(speedCmS), unsigned(rays), unsigned(plan.handMask),
                  double(plan.durationSec), int(xsomaClipOk));
    Bench::note(buf);
    }
  return true;
  }

bool MoveAlgo::tryStartTraversalRoll(bool running) {
  if(!Settings::physicsFlags().traversal || !npc.isPlayer() || !npc.isHuman())
    return false;
  if(traversal.active || npc.isDown() || npc.isLiveRagdollFall() ||
     npc.weaponState() != WeaponState::NoWeapon ||
     npc.interactive() != nullptr || npc.usesSimplifiedMovement() ||
     !npc.physic.isEnabled())
    return false;
  if(flags == ClimbUp || flags == JumpUp || flags == InAir || flags == Falling ||
     flags == Slide || flags == InWater || flags == Swim || flags == Dive)
    return false;

  const uint64_t now = npc.world().tickCount();
  if(!traversal.rollBuffer.active(now))
    return false;

  const Vec3  pos0 = npc.physic.position();
  const float yaw  = npc.rotationRad();
  const Vec3  fwd  = {std::cos(yaw), 0.f, std::sin(yaw)};
  const auto  plan = TraversalSignal::makeRollForward(pos0, fwd, running);
  if(!plan.active())
    return false;

  traversal.rollBuffer.consume();
  traversal.plan        = plan;
  traversal.hands       = {};
  traversal.active      = true;
  traversal.hangStarted = false;
  traversal.elapsedMs   = 0;

  if(virtualBodyOwned) {
    npc.physic.resetVirtual();
    virtualBodyOwned = false;
    }
  virtualMovementActive = false;
  virtualGroundVelocity = {};
  clearSpeed();

  npc.setPosition(pos0);
  npc.visual.setAnimRotate(npc, 0);

  const char* customClip = TraversalSignal::clipName(plan);
  const bool xsomaClipOk = (customClip != nullptr) && npc.startTraversalXsomaClip(customClip);
  if(!xsomaClipOk) {
    const Animation::Sequence* sq = npc.visual.startAnimAndGet("T_ROLL_FORWARD", now, true);
    if(sq == nullptr)
      sq = npc.visual.startAnimAndGet("T_1HROLLF", now, true);
    if(sq == nullptr)
      npc.setAnim(Npc::Anim::Move);
    }

  climbStart  = now;
  climbPos0   = pos0;
  climbHeight = pos0.y;
  setState(ClimbUp);

  if(Bench::isActive()) {
    const auto who = Bench::who(&npc);
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "traversal_start %.*s: kind %s h_cm 0.0 depth_cm 0.0 spd %.0f rays 0 handMask 0 dur %.2f xsoma %d",
                  int(who.size()), who.data(), TraversalSignal::kindName(plan.kind),
                  double(TraversalSignal::RollDistanceCm / std::max(plan.durationSec, 0.1f)),
                  double(plan.durationSec), int(xsomaClipOk));
    Bench::note(buf);
    }
  return true;
  }

void MoveAlgo::tickTraversal(uint64_t dt) {
  if(!traversal.active)
    return;
  if(!Settings::physicsFlags().traversal || npc.isDown() || npc.isLiveRagdollFall() ||
     npc.interactive() != nullptr) {
    cancelTraversal();
    setState(Run);
    return;
    }

  const auto& plan = traversal.plan;
  const float durMs = std::max(plan.durationSec * 1000.f, 150.f);
  const float prevU = std::clamp(float(traversal.elapsedMs) / durMs, 0.f, 1.f);
  traversal.elapsedMs += dt;
  const float u     = std::clamp(float(traversal.elapsedMs) / durMs, 0.f, 1.f);

  // ClimbHigh switches from JumpUp into JumpHang (T_HANG_2_STAND) once hands reach the ledge.
  if(plan.needsJumpUp && !traversal.hangStarted && u >= 0.28f) {
    traversal.hangStarted = true;
    npc.setAnim(Npc::Anim::JumpHang);
    }

  // Gently align hero facing toward obstacle approach during early phase (not needed for RollForward).
  if(plan.kind != TraversalSignal::Kind::RollForward && u < 0.35f) {
    const float wantYawDeg = std::atan2(plan.approachDir.z, plan.approachDir.x) * (180.f / Pi);
    const float curYawDeg  = npc.rotation();
    const float diff       = angleDiffDeg(curYawDeg, wantYawDeg);
    const float k          = std::clamp(float(dt) / 90.f, 0.f, 1.f);
    npc.setDirection(curYawDeg + diff * k);
    }

  if(plan.kind == TraversalSignal::Kind::RollForward) {
    // Swept ground-conforming collision: never teleport through walls, stairs, or NPCs.
    const Vec3 prevTarget = TraversalSignal::warpPosition(plan, prevU);
    const Vec3 nextTarget = TraversalSignal::warpPosition(plan, u);
    Vec3 stepDelta = nextTarget - prevTarget;
    stepDelta.y = 0.f;
    if(stepDelta.quadLength() > 1.e-6f) {
      DynamicWorld::CollisionTest hitOut;
      if(!tryMove(stepDelta, hitOut)) {
        // Allow stepping smoothly up stairs/curbs within guild stepHeight.
        const float maxStep = std::max(30.f, float(npc.world().rules().guildVal().step_height[npc.guild()]));
        for(float lift = 12.f; lift <= maxStep; lift += 16.f) {
          if(tryMove(Vec3(stepDelta.x, lift, stepDelta.z), hitOut))
            break;
          }
        }
      }
    if(auto* phys = npc.world().physic()) {
      const float stepH = std::max(30.f, float(npc.world().rules().guildVal().step_height[npc.guild()]));
      const Vec3 cur = npc.physic.position();
      const auto floor = phys->landRay(cur + Vec3(0.f, stepH, 0.f), stepH * 2.f + 40.f);
      if(floor.hasCol && (floor.n.quadLength() < 1.e-4f || floor.n.y >= 0.5f)) {
        const float dY = floor.v.y - cur.y;
        if(dY <= stepH && dY >= -stepH * 1.5f)
          npc.setPosition(Vec3(cur.x, floor.v.y, cur.z));
        }
      }
    traversal.hands = {};
    } else {
    // Smooth C1 Motion Warping of root position (zero final teleport!).
    const Vec3 warped = TraversalSignal::warpPosition(plan, u);
    npc.setPosition(warped);

    // Update external FrontLedge hand support targets for Reach v2.
    const float yaw = npc.rotationRad();
    const Vec3  rightDir(-std::sin(yaw), 0.f, std::cos(yaw));
    traversal.hands = TraversalSignal::handTargets(plan, u, rightDir, 17.f);
    }

  if(u >= 1.f) {
    const bool isRoll   = (plan.kind == TraversalSignal::Kind::RollForward);
    const Vec3 finalPos = isRoll ? npc.physic.position() : plan.endPos;
    const bool exitRun  = plan.exitRunning;
    const auto kind     = plan.kind;
    if(!isRoll)
      npc.setPosition(finalPos);
    cancelTraversal();
    setState(Run);
    if(exitRun)
      npc.setAnim(Npc::Anim::Move);
    else
      npc.setAnim(Npc::Anim::Idle);
    if(Bench::isActive()) {
      const auto who = Bench::who(&npc);
      char buf[192];
      std::snprintf(buf, sizeof(buf),
                    "traversal_end %.*s: kind %s end (%.1f, %.1f, %.1f) run %d",
                    int(who.size()), who.data(), TraversalSignal::kindName(kind),
                    double(finalPos.x), double(finalPos.y), double(finalPos.z), int(exitRun));
      Bench::note(buf);
      }
    }
  }
