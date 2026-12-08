#include "physics/physics_handoff.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "asset/modeltypes.h"
#include "graphics/mesh/motionmatch.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"

using namespace Tempest;

namespace {

constexpr float Pi = 3.14159265358979323846f;

void require(bool cond, const char* msg) {
  if(cond)
    return;
  std::fprintf(stderr, "FAIL: [physics-handoff] %s\n", msg);
  std::exit(EXIT_FAILURE);
  }

void near(float actual, float expected, float tol, const char* msg) {
  if(std::isfinite(actual) && std::abs(actual - expected) <= tol)
    return;
  std::fprintf(stderr, "FAIL: [physics-handoff] %s: %.5g vs %.5g (+/- %.5g)\n",
               msg, double(actual), double(expected), double(tol));
  std::exit(EXIT_FAILURE);
  }

asset::Mat4 makeTranslation(float x, float y, float z) {
  asset::Mat4 m;
  m[0] = {1.f, 0.f, 0.f, 0.f};
  m[1] = {0.f, 1.f, 0.f, 0.f};
  m[2] = {0.f, 0.f, 1.f, 0.f};
  m[3] = {x, y, z, 1.f};
  return m;
  }

asset::ModelHierarchy buildXSomaHierarchy() {
  asset::ModelHierarchy h;
  auto add = [&](const char* name, int16_t parent, float x, float y, float z) -> int16_t {
    asset::ModelHierarchyNode n;
    n.name         = name;
    n.parent_index = parent;
    n.transform    = makeTranslation(x, y, z);
    h.nodes.push_back(std::move(n));
    return int16_t(h.nodes.size() - 1);
    };

  const int16_t root  = add("Root", -1, 0.f, 0.f, 0.f);
  const int16_t hips  = add("Hips", root, 0.f, 95.f, 0.f);
  const int16_t sp1   = add("Spine1", hips, 0.f, 12.f, 0.f);
  const int16_t sp2   = add("Spine2", sp1, 0.f, 12.f, 0.f);
  const int16_t chest = add("Chest", sp2, 0.f, 14.f, 0.f);
  const int16_t n1    = add("Neck1", chest, 0.f, 14.f, 0.f);
  const int16_t n2    = add("Neck2", n1, 0.f, 6.f, 0.f);
  const int16_t head  = add("Head", n2, 0.f, 8.f, 0.f);
  add("HeadEnd", head, 0.f, 16.f, 0.f);
  add("Jaw", head, 0.f, -4.f, 5.f);

  auto addArm = [&](const char* side, float sx) {
    const auto s = [&](const char* suff) { return std::string(side) + suff; };
    const int16_t sh = add(s("Shoulder").c_str(), chest, sx * 8.f, 10.f, 0.f);
    const int16_t ar = add(s("Arm").c_str(), sh, sx * 12.f, 0.f, 0.f);
    const int16_t fa = add(s("ForeArm").c_str(), ar, sx * 26.f, 0.f, 0.f);
    const int16_t ha = add(s("Hand").c_str(), fa, sx * 24.f, 0.f, 0.f);
    const char* fingers[] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};
    for(size_t f = 0; f < 5; ++f) {
      int16_t p = ha;
      const int cnt = (f == 0) ? 3 : 4;
      for(int k = 1; k <= cnt; ++k) {
        std::string fn = s("Hand") + fingers[f] + std::to_string(k);
        p = add(fn.c_str(), p, sx * 2.5f, 0.f, (float(f) - 2.f) * 0.8f);
        }
      }
    };
  addArm("Left", -1.f);
  addArm("Right", 1.f);

  auto addLeg = [&](const char* side, float sx) {
    const auto s = [&](const char* suff) { return std::string(side) + suff; };
    const int16_t th = add(s("Leg").c_str(), hips, sx * 10.f, -5.f, 0.f);
    const int16_t sh = add(s("Shin").c_str(), th, 0.f, -42.f, 0.f);
    const int16_t ft = add(s("Foot").c_str(), sh, 0.f, -40.f, 0.f);
    const int16_t tb = add(s("ToeBase").c_str(), ft, 0.f, -8.f, 12.f);
    add(s("ToeEnd").c_str(), tb, 0.f, 0.f, 6.f);
    };
  addLeg("Left", -1.f);
  addLeg("Right", 1.f);
  return h;
  }

void testActorLocalProjectionAndCapture() {
  const auto hier = buildXSomaHierarchy();
  const Skeleton skel(hier, nullptr, "HUM_RIG_SOMA.MDH");
  const size_t hipsIdx  = skel.findRole(BoneRole::Pelvis);
  const size_t lFootIdx = skel.findRole(BoneRole::LeftFoot);
  const size_t rFootIdx = skel.findRole(BoneRole::RightFoot);
  require(hipsIdx < skel.nodes.size() && lFootIdx < skel.nodes.size() && rFootIdx < skel.nodes.size(),
          "X-SOMA roles Pelvis/LeftFoot/RightFoot must resolve");

  // Facing +Z (yaw = pi/2, angle = 90 deg): local +X = world +X, local +Z = world +Z.
  {
    Ragdoll::State st;
    auto mkPart = [](size_t bone, Vec3 posCm, Vec3 velCmS) {
      Ragdoll::PartState p;
      p.bone = uint32_t(bone);
      p.transform = Matrix4x4::mkIdentity();
      p.transform.set(3, 0, posCm.x);
      p.transform.set(3, 1, posCm.y);
      p.transform.set(3, 2, posCm.z);
      p.linearVelocity = velCmS;
      p.linearVelocityMeters = velCmS * 0.01f;
      return p;
      };
    st.parts.push_back(mkPart(hipsIdx,  {100.f, 195.f, 200.f}, {20.f, 0.f, 340.f}));
    st.parts.push_back(mkPart(lFootIdx, {85.f,  108.f, 230.f}, {0.f,  0.f, 10.f}));
    st.parts.push_back(mkPart(rFootIdx, {115.f, 128.f, 180.f}, {10.f, 5.f, 260.f}));

    const auto h = PhysicsHandoffState::captureFromState(st, skel, 100.f, 0.5f * Pi, false);
    require(h.valid && !h.fromLying, "upright capture must be valid");
    require(h.leftFootGrounded && !h.rightFootGrounded, "left foot grounded, right foot swinging");

    const auto loc = h.toActorLocal(100.f);
    near(loc.pelvisVelXZCmS.x, 20.f,  1.e-3f, "yaw=90 pelvis local vx");
    near(loc.pelvisVelXZCmS.y, 340.f, 1.e-3f, "yaw=90 pelvis local vz");
    near(loc.leftFootPosCm.x,  -15.f, 1.e-3f, "yaw=90 left foot local x");
    near(loc.leftFootPosCm.y,    8.f, 1.e-3f, "yaw=90 left foot local y");
    near(loc.leftFootPosCm.z,   30.f, 1.e-3f, "yaw=90 left foot local z");
    near(loc.rightFootPosCm.x,  15.f, 1.e-3f, "yaw=90 right foot local x");
    near(loc.rightFootPosCm.z, -20.f, 1.e-3f, "yaw=90 right foot local z");
    }

  // Facing +X (yaw = 0, angle = 0 deg): fwd = (+1, 0, 0), right = (0, 0, -1).
  {
    PhysicsHandoffState h;
    h.valid               = true;
    h.facingYawRad        = 0.f;
    h.pelvisWorldPosCm    = {500.f, 190.f, 500.f};
    h.pelvisWorldVelCmS   = {250.f, 0.f, -30.f}; // 250 fwd (+X), 30 right (-Z)
    h.leftFootWorldPosCm  = {525.f, 105.f, 515.f}; // +25 fwd, -15 right (+15 left)
    h.rightFootWorldPosCm = {480.f, 106.f, 485.f}; // -20 fwd, +15 right
    const auto loc = h.toActorLocal(100.f);
    near(loc.pelvisVelXZCmS.x,  30.f, 1.e-3f, "yaw=0 pelvis local vx (right)");
    near(loc.pelvisVelXZCmS.y, 250.f, 1.e-3f, "yaw=0 pelvis local vz (fwd)");
    near(loc.leftFootPosCm.x,  -15.f, 1.e-3f, "yaw=0 left foot local x");
    near(loc.leftFootPosCm.z,   25.f, 1.e-3f, "yaw=0 left foot local z");
    near(loc.rightFootPosCm.x,  15.f, 1.e-3f, "yaw=0 right foot local x");
    near(loc.rightFootPosCm.z, -20.f, 1.e-3f, "yaw=0 right foot local z");
    }
  }

void testHandoffIntoMotionMatcherAndPelvisClamp(const std::filesystem::path& dbPath) {
  MotionMatchBank bank;
  require(bank.load(dbPath), "load fixture locomatch.parkourclips");

  const auto hier = buildXSomaHierarchy();
  const Skeleton skel(hier, nullptr, "HUM_RIG_SOMA.MDH");
  MotionMatcher matcher;
  require(matcher.bind(&bank, skel), "bind MotionMatcher to X-SOMA");

  // 1. Upright Push-Recovery handoff with running pelvis velocity -> selects Run clip immediately.
  {
    PhysicsHandoffState h;
    h.valid               = true;
    h.fromLying           = false;
    h.facingYawRad        = 0.5f * Pi;
    h.pelvisWorldPosCm    = {0.f, 95.f, 0.f};
    h.pelvisWorldVelCmS   = {0.f, 0.f, 410.f};
    h.leftFootWorldPosCm  = {-10.f, 8.f, 20.f};
    h.rightFootWorldPosCm = {10.f, 22.f, -20.f};
    const auto loc = h.toActorLocal(0.f);

    MotionMatchQuery q;
    q.hasHandoffOverride  = true;
    q.handoffPelvisVelCmS = loc.pelvisVelXZCmS;
    q.handoffFootPosCm[0] = loc.leftFootPosCm;
    q.handoffFootPosCm[1] = loc.rightFootPosCm;
    q.desiredVelCmS       = loc.pelvisVelXZCmS;
    q.futurePosCm         = {loc.pelvisVelXZCmS * 0.2f, loc.pelvisVelXZCmS * 0.4f, loc.pelvisVelXZCmS * 0.6f};
    q.futureDir           = {Vec2(0.f, 1.f), Vec2(0.f, 1.f), Vec2(0.f, 1.f)};
    q.forbiddenFlags      = MotionMatchBank::Recover | MotionMatchBank::Traversal | MotionMatchBank::Idle;

    const auto r = matcher.step(1.f / 60.f, q, true);
    require(r.valid && r.clipIndex >= 0, "Push-Recovery running handoff must succeed");
    require((bank.clip(size_t(r.clipIndex)).flags & MotionMatchBank::Run) != 0u,
            "Push-Recovery running handoff must select Run clip in 1 pass");
    }

  // 2. Lying Pre-Getup (0.18 s) handoff -> selects Recover/Idle clip + pelvis floor clamp prevents floor dip.
  {
    matcher.reset();
    PhysicsHandoffState h;
    h.valid               = true;
    h.fromLying           = true;
    h.facingYawRad        = 0.5f * Pi;
    h.pelvisWorldPosCm    = {0.f, 32.f, 0.f};
    h.pelvisWorldVelCmS   = {0.f, 0.f, 8.f};
    h.leftFootWorldPosCm  = {-12.f, 6.f, 15.f};
    h.rightFootWorldPosCm = {12.f, 6.f, 12.f};
    const auto loc = h.toActorLocal(0.f);

    MotionMatchQuery q;
    q.hasHandoffOverride  = true;
    q.handoffPelvisVelCmS = loc.pelvisVelXZCmS;
    q.handoffFootPosCm[0] = loc.leftFootPosCm;
    q.handoffFootPosCm[1] = loc.rightFootPosCm;
    q.desiredVelCmS       = loc.pelvisVelXZCmS;
    q.futureDir           = {Vec2(0.f, 1.f), Vec2(0.f, 1.f), Vec2(0.f, 1.f)};
    q.requiredAnyFlags    = MotionMatchBank::Recover | MotionMatchBank::Idle;
    q.forbiddenFlags      = MotionMatchBank::Traversal;

    const auto r = matcher.step(1.f / 60.f, q, true);
    require(r.valid && r.clipIndex >= 0, "Pre-Getup handoff must succeed");
    const uint32_t f = bank.clip(size_t(r.clipIndex)).flags;
    require((f & (MotionMatchBank::Recover | MotionMatchBank::Idle)) != 0u,
            "Pre-Getup handoff must select Recover or Idle clip");

    // Verify XsomaPose pelvis floor clamp lifts a low lying world palette cleanly above groundY + 42 cm.
    RenderRigSpec spec;
    spec.name       = "HUM_RIG_SOMA";
    spec.skeleton   = "HUM_RIG_SOMA.MDH";
    spec.source     = "HUM_RIG_SOMA.MDH";
    spec.rootBone   = "Hips";
    spec.rootSource = "Hips";
    RenderRigSpec::Bone b;
    b.name   = "Hips";
    b.source = "Hips";
    b.align  = IkMath::Quat{1.f, 0.f, 0.f, 0.f};
    spec.bones.push_back(std::move(b));
    auto rig = RenderRig::build(spec, hier, hier);
    require(rig != nullptr, "synthetic RenderRig builds");
    XsomaPose xp;
    xp.bind(rig.get(), &skel);

    std::vector<Matrix4x4> lowPalette(skel.nodes.size(), Matrix4x4::mkIdentity());
    const size_t hipsIdx = skel.findNode("Hips");
    for(size_t i = 0; i < skel.nodes.size(); ++i)
      lowPalette[i].set(3, 1, 15.f); // sprawled 15 cm above floor
    const Matrix4x4 worldPos = Matrix4x4::mkIdentity();
    xp.beginFromWorldPalette(worldPos, lowPalette.data(), lowPalette.size(), 1000);
    xp.setPelvisFloorClamp(42.f, 78.f, 0.18f, 1000);
    xp.evaluateMotionMatch(matcher, r, 1016, worldPos);
    xp.flushSkeleton();
    const float hipsY = xp.bone(hipsIdx).at(3, 1);
    require(std::isfinite(hipsY) && hipsY >= 42.f - 0.1f,
            "XsomaPose pelvis floor clamp must keep Hips >= groundY + 42 cm during Pre-Getup blend");
    require(xp.isPelvisFloorClampActive(), "pelvis floor clamp must stay active within 0.18 s window");
    xp.evaluateMotionMatch(matcher, r, 1250, worldPos);
    xp.flushSkeleton();
    require(!xp.isPelvisFloorClampActive(), "pelvis floor clamp must expire cleanly after 0.18 s");
    }
  }

} // namespace

int main(int argc, char** argv) {
  testActorLocalProjectionAndCapture();
  if(argc >= 2)
    testHandoffIntoMotionMatcherAndPelvisClamp(argv[1]);
  std::puts("Physics Handoff (Layer 5 -> Layer 2A) contracts passed");
  return EXIT_SUCCESS;
  }
