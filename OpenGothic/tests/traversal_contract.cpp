#include "game/traversalsignal.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace Tempest;

namespace {

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: [traversal] %s\n", message);
  std::exit(EXIT_FAILURE);
  }

void near(float actual, float expected, float tol, const char* message) {
  if(std::isfinite(actual) && std::abs(actual - expected) <= tol)
    return;
  std::fprintf(stderr, "FAIL: [traversal] %s: %.5g vs %.5g (+/- %.5g)\n",
               message, double(actual), double(expected), double(tol));
  std::exit(EXIT_FAILURE);
  }

TraversalSignal::Input baseRunningFenceInput(float heightCm, float depthCm, float backFloorY) {
  TraversalSignal::Input in;
  in.origin       = {0.f, 0.f, 0.f};
  in.facing       = {0.f, 0.f, 1.f};
  in.avgSpeedCmS  = 280.f;
  in.running      = true;
  in.jumpBuffered = true;
  in.probe.hasFrontWall     = true;
  in.probe.frontHit         = {0.f, 70.f, 60.f};
  in.probe.frontNormal      = {0.f, 0.f, -1.f};
  in.probe.hasFrontLedge    = true;
  in.probe.frontLedge       = {0.f, heightCm, 70.f};
  in.probe.frontLedgeNormal = {0.f, 1.f, 0.f};
  in.probe.frontLedgeClear  = true;
  in.probe.hasBackLedge     = (depthCm > 0.f);
  in.probe.obstacleDepthCm  = depthCm;
  in.probe.hasBackFloor     = (depthCm > 0.f);
  in.probe.backFloor        = {0.f, backFloorY, 70.f + depthCm + TraversalSignal::BackFloorOffsetCm};
  in.probe.backFloorNormal  = {0.f, 1.f, 0.f};
  in.probe.backFloorClear   = (depthCm > 0.f);
  in.probe.pathClear        = true;
  return in;
  }

void testJumpBuffer() {
  TraversalSignal::JumpBuffer jb;
  require(!jb.active(1000), "unpressed jump buffer must be inactive");
  jb.press(1000);
  require(jb.active(1000), "jump buffer must be active at 0 ms");
  require(jb.active(1100), "jump buffer must be active at 100 ms");
  require(jb.active(1150), "jump buffer must be active at 150 ms boundary");
  require(!jb.active(1151), "jump buffer must expire at 151 ms");
  near(float(jb.ageMs(1090)), 90.f, 0.1f, "jump buffer ageMs");
  jb.consume();
  require(!jb.active(1050), "consumed jump buffer must be inactive");
  }

void testSelectionTableAndReachabilityInvariant() {
  // 1. Below stepHeight (60 cm) -> None (CharacterVirtual steps over).
  {
    auto in = baseRunningFenceInput(55.f, 35.f, 0.f);
    require(TraversalSignal::select(in).kind == TraversalSignal::Kind::None,
            "<= stepHeight (55 cm) must return None");
    }

  // 2. Running speed vault: 90 cm thin fence (35 cm deep) with safe BackFloor.
  {
    auto in = baseRunningFenceInput(90.f, 35.f, 0.f);
    const auto plan = TraversalSignal::select(in);
    require(plan.kind == TraversalSignal::Kind::Vault, "90 cm thin fence on run must choose Vault");
    require(plan.exitRunning, "Vault must exit into running");
    require(plan.handMask == 1u || plan.handMask == 2u, "Vault must use a single hand");
    require(!plan.needsJumpUp, "Vault must not require JumpUp");
    near(plan.endPos.y, 0.f, 1.e-3f, "Vault endPos.y must match BackFloor");
    near(plan.endPos.z, 150.f, 1.e-3f, "Vault endPos.z must match BackFloor");
    }

  // 3. Standing at the same 90 cm thin fence -> MantleLow (not Vault).
  {
    auto in = baseRunningFenceInput(90.f, 35.f, 0.f);
    in.running     = false;
    in.avgSpeedCmS = 0.f;
    const auto plan = TraversalSignal::select(in);
    require(plan.kind == TraversalSignal::Kind::MantleLow, "standing 90 cm obstacle must choose MantleLow");
    require(!plan.exitRunning, "standing MantleLow must not force running exit");
    }

  // 4. Thick 90 cm crate (depth = 85 cm > 65 cm) on run -> MantleLow with running exit.
  {
    auto in = baseRunningFenceInput(90.f, 85.f, 0.f);
    const auto plan = TraversalSignal::select(in);
    require(plan.kind == TraversalSignal::Kind::MantleLow, "thick 90 cm obstacle must choose MantleLow");
    require(plan.exitRunning, "running MantleLow must preserve running exit");
    near(plan.endPos.y, 90.f, 1.e-3f, "MantleLow endPos.y must equal FrontLedge.y");
    }

  // 5. Mid ledge (155 cm) on run -> MantleMid with 2 hands.
  {
    auto in = baseRunningFenceInput(155.f, 0.f, 0.f);
    const auto plan = TraversalSignal::select(in);
    require(plan.kind == TraversalSignal::Kind::MantleMid, "155 cm ledge must choose MantleMid");
    require(plan.handMask == 3u, "MantleMid must use both hands");
    require(plan.exitRunning, "running MantleMid must preserve running exit");
    require(!plan.needsJumpUp, "MantleMid must not require JumpUp");
    }

  // 6. High ledge (260 cm, <= jumpUp + jumpLow = 305 cm) -> ClimbHigh.
  {
    auto in = baseRunningFenceInput(260.f, 0.f, 0.f);
    const auto plan = TraversalSignal::select(in);
    require(plan.kind == TraversalSignal::Kind::ClimbHigh, "260 cm ledge must choose ClimbHigh");
    require(plan.handMask == 3u, "ClimbHigh must use both hands");
    require(plan.needsJumpUp, "ClimbHigh must set needsJumpUp");
    require(!plan.exitRunning, "ClimbHigh must exit to standing");
    }

  // 7. Hard vanilla reachability invariant: > jumpUp + jumpLow (306 cm) MUST return None!
  {
    auto in = baseRunningFenceInput(306.f, 0.f, 0.f);
    require(TraversalSignal::select(in).kind == TraversalSignal::Kind::None,
            "> jumpUp+jumpLow (306 cm) must NEVER be climbable");
    }

  // 8. Safety rejections: cliff behind fence (> 5 m drop), steep slope (> 50 deg), glancing approach (> 50 deg), ceiling.
  {
    // Drop of 550 cm behind fence -> refuse Vault! (Without clear top -> None).
    auto in = baseRunningFenceInput(90.f, 35.f, -460.f);
    in.probe.frontLedgeClear = false;
    require(TraversalSignal::select(in).kind == TraversalSignal::Kind::None,
            "Vault must reject > falldownHeight drop behind fence");

    // Steep top surface (> 50 deg slide angle, cos(55 deg) = 0.573).
    auto steep = baseRunningFenceInput(150.f, 0.f, 0.f);
    steep.probe.frontLedgeNormal = {0.f, 0.57f, -0.82f};
    require(TraversalSignal::select(steep).kind == TraversalSignal::Kind::None,
            "Mantle must reject top surface steeper than slide_angle (50 deg)");

    // Glancing approach (> 50 deg off wall normal, cos(60 deg) = 0.50).
    auto glance = baseRunningFenceInput(90.f, 35.f, 0.f);
    glance.facing = {0.866f, 0.f, 0.50f};
    require(TraversalSignal::select(glance).kind == TraversalSignal::Kind::None,
            "Traversal must reject approach > climb_heading_angle (50 deg)");

    // Low ceiling / blocked path.
    auto ceil = baseRunningFenceInput(150.f, 0.f, 0.f);
    ceil.probe.pathClear = false;
    require(TraversalSignal::select(ceil).kind == TraversalSignal::Kind::None,
            "Traversal must reject blocked ceiling/path");

    // In water / in air / sliding / no jump buffer.
    auto water = baseRunningFenceInput(90.f, 35.f, 0.f);
    water.inWater = true;
    require(TraversalSignal::select(water).kind == TraversalSignal::Kind::None, "inWater must reject traversal");
    auto air = baseRunningFenceInput(90.f, 35.f, 0.f);
    air.inAir = true;
    require(TraversalSignal::select(air).kind == TraversalSignal::Kind::None, "inAir must reject traversal");
    auto nobuf = baseRunningFenceInput(90.f, 35.f, 0.f);
    nobuf.jumpBuffered = false;
    require(TraversalSignal::select(nobuf).kind == TraversalSignal::Kind::None, "unbuffered jump must reject traversal");
    }
  }

void testMotionWarpingContinuityAndHandTargets() {
  const struct {
    float heightCm;
    float depthCm;
    TraversalSignal::Kind wantKind;
    } cases[] = {
      {90.f,  35.f, TraversalSignal::Kind::Vault},
      {90.f,  85.f, TraversalSignal::Kind::MantleLow},
      {155.f,  0.f, TraversalSignal::Kind::MantleMid},
      {260.f,  0.f, TraversalSignal::Kind::ClimbHigh},
    };

  for(const auto& c : cases) {
    auto in = baseRunningFenceInput(c.heightCm, c.depthCm, 0.f);
    const auto plan = TraversalSignal::select(in);
    require(plan.kind == c.wantKind, "warp test case kind mismatch");

    const Vec3 p0 = TraversalSignal::warpPosition(plan, 0.f);
    const Vec3 p1 = TraversalSignal::warpPosition(plan, 1.f);
    near((p0 - plan.startPos).length(), 0.f, 1.e-4f, "warpPosition(0) must equal startPos");
    near((p1 - plan.endPos).length(),   0.f, 1.e-4f, "warpPosition(1) must equal endPos");

    // Sample at 60 Hz across entire duration: check C1 smoothness (no jump/teleport) and peak clearance.
    const int steps = std::max(20, int(std::ceil(plan.durationSec * 60.f)));
    Vec3 prev = p0;
    float maxStepCm = 0.f;
    float maxY = p0.y;
    for(int s = 1; s <= steps; ++s) {
      const float u = float(s) / float(steps);
      const Vec3 cur = TraversalSignal::warpPosition(plan, u);
      require(std::isfinite(cur.x) && std::isfinite(cur.y) && std::isfinite(cur.z), "warped pos must stay finite");
      maxStepCm = std::max(maxStepCm, (cur - prev).length());
      maxY      = std::max(maxY, cur.y);
      prev      = cur;
      }
    std::printf("[traversal-stage3] %s (h=%.0f cm): dur=%.2fs maxStep60Hz=%.2f cm maxY=%.1f cm\n",
                TraversalSignal::kindName(plan.kind), double(c.heightCm),
                double(plan.durationSec), double(maxStepCm), double(maxY));
    require(maxStepCm < 16.f, "60 Hz Motion Warping step must stay smooth (no teleport)");
    if(c.wantKind == TraversalSignal::Kind::Vault)
      require(maxY >= plan.frontLedge.y + TraversalSignal::VaultClearanceCm - 0.5f,
              "Vault arc must clear top rail by VaultClearanceCm");

    // Hand target window & per-arm masks.
    const Vec3 rightDir(1.f, 0.f, 0.f);
    const auto before = TraversalSignal::handTargets(plan, 0.01f, rightDir);
    const auto after  = TraversalSignal::handTargets(plan, 0.99f, rightDir);
    require(!before.active && !after.active, "hand targets must be inactive outside [handIn, handOut]");

    if(c.wantKind == TraversalSignal::Kind::MantleLow) {
      const auto mid = TraversalSignal::handTargets(plan, 0.4f, rightDir);
      require(!mid.active, "MantleLow must not request hand targets");
      } else {
      const float midU = 0.5f * (plan.handIn + plan.handOut);
      const auto mid = TraversalSignal::handTargets(plan, midU, rightDir, 17.f);
      require(mid.active, "Vault/MantleMid/ClimbHigh must activate hand targets inside window");
      if(c.wantKind == TraversalSignal::Kind::Vault) {
        require(mid.has[0] != mid.has[1], "Vault must activate exactly one support hand");
        } else {
        require(mid.has[0] && mid.has[1], "MantleMid/ClimbHigh must activate both hands");
        near((mid.point[1] - mid.point[0]).length(), 34.f, 0.1f, "two-hand spread must equal 2*shoulderHalfWidth");
        }
      }
    }
  }

void testStage4RollForwardAndClipNames() {
  // Vault left/right, MantleLow, MantleMid clip names (X-SOMA native Stage 4).
  {
    auto inL = baseRunningFenceInput(90.f, 35.f, 0.f);
    inL.preferredHand = 0;
    const auto planL = TraversalSignal::select(inL);
    require(planL.kind == TraversalSignal::Kind::Vault && planL.handMask == 1u, "preferredHand=0 must pick left vault");
    require(TraversalSignal::clipName(planL) != nullptr && std::strcmp(TraversalSignal::clipName(planL), "T_VAULT_L") == 0,
            "left vault clipName must be T_VAULT_L");

    auto inR = baseRunningFenceInput(90.f, 35.f, 0.f);
    inR.preferredHand = 1;
    const auto planR = TraversalSignal::select(inR);
    require(planR.kind == TraversalSignal::Kind::Vault && planR.handMask == 2u, "preferredHand=1 must pick right vault");
    require(TraversalSignal::clipName(planR) != nullptr && std::strcmp(TraversalSignal::clipName(planR), "T_VAULT_R") == 0,
            "right vault clipName must be T_VAULT_R");

    auto inML = baseRunningFenceInput(90.f, 85.f, 0.f);
    const auto planML = TraversalSignal::select(inML);
    require(TraversalSignal::clipName(planML) != nullptr && std::strcmp(TraversalSignal::clipName(planML), "T_MANTLE_LOW") == 0,
            "MantleLow clipName must be T_MANTLE_LOW");

    auto inMM = baseRunningFenceInput(155.f, 0.f, 0.f);
    const auto planMM = TraversalSignal::select(inMM);
    require(TraversalSignal::clipName(planMM) != nullptr && std::strcmp(TraversalSignal::clipName(planMM), "T_MANTLE_MID") == 0,
            "MantleMid clipName must be T_MANTLE_MID");

    auto inCH = baseRunningFenceInput(260.f, 0.f, 0.f);
    const auto planCH = TraversalSignal::select(inCH);
    require(TraversalSignal::clipName(planCH) == nullptr, "ClimbHigh keeps JumpUp/JumpHang fallback");
    }

  // Out-of-combat Action::Dodge -> RollForward (T_ROLL_FORWARD).
  {
    const auto roll = TraversalSignal::makeRollForward({100.f, 20.f, 50.f}, {0.f, 0.f, 1.f}, true);
    require(roll.active() && roll.kind == TraversalSignal::Kind::RollForward, "makeRollForward must produce RollForward");
    require(std::strcmp(TraversalSignal::kindName(roll.kind), "roll_forward") == 0, "kindName must be roll_forward");
    require(TraversalSignal::clipName(roll) != nullptr && std::strcmp(TraversalSignal::clipName(roll), "T_ROLL_FORWARD") == 0,
            "RollForward clipName must be T_ROLL_FORWARD");
    require(roll.handMask == 0u && roll.exitRunning, "running RollForward must keep handMask=0 and exitRunning=true");
    near((TraversalSignal::warpPosition(roll, 0.f) - roll.startPos).length(), 0.f, 1.e-4f, "RollForward u=0");
    near((TraversalSignal::warpPosition(roll, 1.f) - roll.endPos).length(), 0.f, 1.e-4f, "RollForward u=1");
    near(roll.endPos.z - roll.startPos.z, TraversalSignal::RollDistanceCm, 1.e-3f, "RollForward travel");
    const auto hands = TraversalSignal::handTargets(roll, 0.5f, {1.f, 0.f, 0.f});
    require(!hands.active, "RollForward must never request external Reach hand targets");
    }
  }

} // namespace

int main() {
  testJumpBuffer();
  testSelectionTableAndReachabilityInvariant();
  testMotionWarpingContinuityAndHandTargets();
  testStage4RollForwardAndClipNames();
  std::puts("Traversal Stage 3 & Stage 4 (X-SOMA) contracts passed");
  return EXIT_SUCCESS;
  }
