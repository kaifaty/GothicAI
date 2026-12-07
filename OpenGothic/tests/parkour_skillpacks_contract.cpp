#include "nets/parkournet.h"
#include "physics/parkour_skill_router.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Skeleton/Skeleton.h>

#include <rapidjson/document.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

void require(bool cond, const char* msg) {
  if(cond)
    return;
  std::fprintf(stderr, "FAIL: [parkour-contract] %s\n", msg);
  std::exit(EXIT_FAILURE);
  }

void near(float actual, float expected, float tol, const char* msg) {
  if(std::isfinite(actual) && std::abs(actual - expected) <= tol)
    return;
  std::fprintf(stderr, "FAIL: [parkour-contract] %s: %.6g vs %.6g (+/- %.6g)\n",
               msg, double(actual), double(expected), double(tol));
  std::exit(EXIT_FAILURE);
  }

std::string readText(const std::filesystem::path& path) {
  std::ifstream f(path);
  require(bool(f), "unable to open golden.json");
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
  }

void testCoordinateTransforms() {
  using namespace Parkour;
  const JPH::Vec3 vj(1.25f, -0.75f, 3.50f);
  const Vec3f vp = joltToPolicyVec(vj);
  near(vp.x, 3.50f, 1.e-6f, "jolt->policy X is Jolt +Z (forward)");
  near(vp.y, 1.25f, 1.e-6f, "jolt->policy Y is Jolt +X (left)");
  near(vp.z, -0.75f, 1.e-6f, "jolt->policy Z is Jolt +Y (up)");
  const JPH::Vec3 vj2 = policyToJoltVec(vp);
  near((vj2 - vj).Length(), 0.f, 1.e-6f, "vector round-trip invariance");

  // Quaternion homomorphism + vector rotation equivariance across arbitrary 3D rotations.
  const JPH::Quat q1 = JPH::Quat::sRotation(JPH::Vec3(0.f, 1.f, 0.f), 0.9f);
  const JPH::Quat q2 = JPH::Quat::sRotation(JPH::Vec3(1.f, -0.5f, 0.3f).Normalized(), -0.65f);
  const JPH::Quat q12 = (q1 * q2).Normalized();

  const QuatWxyz p1  = joltToPolicyQuat(q1);
  const QuatWxyz p2  = joltToPolicyQuat(q2);
  const QuatWxyz p12 = joltToPolicyQuat(q12);
  const JPH::Quat q12Back = policyToJoltQuat(p12);
  near(std::abs(q12Back.Dot(q12)), 1.f, 1.e-6f, "quat round-trip invariance");

  // Yaw around Jolt +Y must become yaw around Policy +Z.
  near(p1.x, 0.f, 1.e-6f, "yaw around Jolt +Y has policy qx == 0");
  near(p1.y, 0.f, 1.e-6f, "yaw around Jolt +Y has policy qy == 0");
  near(p1.z, std::sin(0.45f), 1.e-6f, "yaw around Jolt +Y maps to policy +Z");

  // Multiply p1 * p2 in policy space and compare with p12.
  const QuatWxyz pMul = {
    p1.w * p2.w - p1.x * p2.x - p1.y * p2.y - p1.z * p2.z,
    p1.w * p2.x + p1.x * p2.w + p1.y * p2.z - p1.z * p2.y,
    p1.w * p2.y - p1.x * p2.z + p1.y * p2.w + p1.z * p2.x,
    p1.w * p2.z + p1.x * p2.y - p1.y * p2.x + p1.z * p2.w,
    };
  const float dotP = std::abs(pMul.w * p12.w + pMul.x * p12.x + pMul.y * p12.y + pMul.z * p12.z);
  near(dotP, 1.f, 1.e-5f, "SO(3) quaternion multiplication homomorphism");

  // Rotation equivariance: joltToPolicy(q12 * vj) == p12 * joltToPolicy(vj).
  const Vec3f lhs = joltToPolicyVec(q12 * vj);
  const float tx = 2.f * (p12.y * vp.z - p12.z * vp.y);
  const float ty = 2.f * (p12.z * vp.x - p12.x * vp.z);
  const float tz = 2.f * (p12.x * vp.y - p12.y * vp.x);
  const Vec3f rhs = {
    vp.x + p12.w * tx + (p12.y * tz - p12.z * ty),
    vp.y + p12.w * ty + (p12.z * tx - p12.x * tz),
    vp.z + p12.w * tz + (p12.x * ty - p12.y * tx),
    };
  near(lhs.x, rhs.x, 1.e-5f, "rotation equivariance X");
  near(lhs.y, rhs.y, 1.e-5f, "rotation equivariance Y");
  near(lhs.z, rhs.z, 1.e-5f, "rotation equivariance Z");
  std::printf("PASS: coordinate_transforms\n");
  }

void testParityAndLatency(const std::filesystem::path& dir, const char* label) {
  const auto goldenPath = dir / "golden.json";
  const std::string raw = readText(goldenPath);
  rapidjson::Document doc;
  doc.Parse(raw.c_str(), raw.size());
  require(!doc.HasParseError() && doc.IsObject() && doc.HasMember("packs"), "valid golden.json");

  float globalMaxErr = 0.f;
  double medianMs = 0.0;
  SmallNet::ParkourNet::Workspace ws;

  for(const char* domain : {"loco", "acrobatics", "climb"}) {
    require(doc["packs"].HasMember(domain), "golden has all 3 domains");
    const auto& entry = doc["packs"][domain];
    const auto netPath = dir / (std::string(domain) + ".parkournet");
    SmallNet::ParkourNet net(netPath);
    require(net.domain() == domain, "loaded domain matches");
    require(net.skillBit() == uint8_t(entry["skill_bit"].GetUint()), "skill_bit matches");
    near(net.actionScale(), float(entry["action_scale"].GetDouble()), 1.e-5f, "action_scale matches");

    const auto& cases = entry["cases"].GetArray();
    require(!cases.Empty(), "non-empty golden cases");
    float packMaxErr = 0.f;

    std::vector<float> lastVec(SmallNet::ParkourNet::VecDim, 0.f);
    std::vector<float> lastHf(SmallNet::ParkourNet::HfElems, 0.f);
    std::array<float, SmallNet::ParkourNet::ActDim> out{};

    for(const auto& c : cases) {
      const auto& vArr = c["vec_obs"].GetArray();
      const auto& hArr = c["hf"].GetArray();
      const auto& eArr = c["expected_action"].GetArray();
      require(vArr.Size() == SmallNet::ParkourNet::VecDim, "vec_obs dim == 436");
      require(hArr.Size() == SmallNet::ParkourNet::HfElems, "hf dim == 441");
      require(eArr.Size() == SmallNet::ParkourNet::ActDim, "action dim == 28");

      for(size_t i = 0; i < SmallNet::ParkourNet::VecDim; ++i)
        lastVec[i] = float(vArr[rapidjson::SizeType(i)].GetDouble());
      for(size_t i = 0; i < SmallNet::ParkourNet::HfElems; ++i)
        lastHf[i] = float(hArr[rapidjson::SizeType(i)].GetDouble());

      net.evaluate(lastVec.data(), lastHf.data(), out.data(), ws);

      for(size_t i = 0; i < SmallNet::ParkourNet::ActDim; ++i) {
        const float expV = float(eArr[rapidjson::SizeType(i)].GetDouble());
        const float err = std::abs(out[i] - expV);
        packMaxErr = std::max(packMaxErr, err);
        require(std::isfinite(out[i]) && std::abs(out[i]) <= 1.0001f, "action in [-1, 1]");
        }
      }

    require(packMaxErr < 1.e-5f, "C++ vs PyTorch/NumPy max_abs_err < 1e-5");
    globalMaxErr = std::max(globalMaxErr, packMaxErr);

    // Measure single-thread inference latency on loco pack.
    if(std::string(domain) == "loco") {
      for(int w = 0; w < 20; ++w)
        net.evaluate(lastVec.data(), lastHf.data(), out.data(), ws);
      std::vector<double> times;
      times.reserve(100);
      for(int it = 0; it < 100; ++it) {
        const auto t0 = std::chrono::steady_clock::now();
        net.evaluate(lastVec.data(), lastHf.data(), out.data(), ws);
        const auto t1 = std::chrono::steady_clock::now();
        times.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
      std::sort(times.begin(), times.end());
      medianMs = times[times.size() / 2];
      }
    }

  // Malformed file rejection.
  {
    const auto badPath = dir / "_bad_test.parkournet";
    {
      std::ofstream f(badPath, std::ios::binary);
      f << "{\"format\":\"wrong.v0\",\"byte_order\":\"little\",\"offset_origin\":\"first byte after JSON header newline\",\"data_nbytes\":0,\"tensors\":[]}\n";
    }
    bool threw = false;
    try {
      SmallNet::ParkourNet bad(badPath);
      (void)bad;
      } catch(const std::exception&) {
      threw = true;
      }
    std::filesystem::remove(badPath);
    require(threw, "malformed .parkournet must throw");
  }

  std::printf("PASS: parity_%s (max_abs_err=%.2e, median_1t=%.3f ms)\n",
              label, double(globalMaxErr), medianMs);
  }

void testRouterSkillMaskAndOneStageHandoff(const std::filesystem::path& dir) {
  using namespace Parkour;
  SkillRouter router;
  router.registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "loco.parkournet"));
  router.registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "acrobatics.parkournet"));
  router.registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "climb.parkournet"));
  router.setLocoClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "loco.parkourclips"));
  router.setParkourClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "parkour.parkourclips"));
  require(router.registeredPackCount() == 3, "3 modular skill packs registered");

  BodyObservationInput obs;
  obs.rootPos     = {0.f, 0.f, 0.88f};
  obs.rootRotWxyz = {1.f, 0.f, 0.f, 0.f};
  obs.dofPos      = standPoseQ();
  obs.groundZ     = 0.f;
  obs.heightmap.fill(-0.88f);
  router.resetToLoco(obs);

  // 1) Skill bitmask gating: disable Acrobatics -> roll & fence rejected; Climb still allowed!
  router.setSkillEnabled(SkillBit::Acrobatics, false);
  require(!router.isSkillEnabled(SkillBit::Acrobatics), "Acrobatics disabled");
  require(router.isSkillEnabled(SkillBit::Climb), "Climb still enabled");
  require(!router.requestManeuver(ManeuverKind::RollForward, 0.f, obs.rootPos, 0.f),
          "RollForward blocked when Acrobatics disabled");
  require(!router.requestManeuver(ManeuverKind::Fence1Hand, 0.90f, obs.rootPos, 0.f),
          "Fence1Hand blocked when Acrobatics disabled");

  // Re-enable Acrobatics -> unlocks immediately at runtime!
  router.setSkillEnabled(SkillBit::Acrobatics, true);
  require(router.requestManeuver(ManeuverKind::RollForward, 0.f, obs.rootPos, 0.f),
          "RollForward unlocked when Acrobatics re-enabled");
  require(router.inManeuver() && router.activeSkillBit() == uint8_t(SkillBit::Acrobatics),
          "Active domain switched to Acrobatics");

  // Reset and test Disable Climb -> Crate105Mantle rejected, then re-enable & run 1-stage handoff!
  router.resetToLoco(obs);
  router.setSkillEnabled(SkillBit::Climb, false);
  require(!router.requestManeuver(ManeuverKind::Crate105Mantle, 1.05f, obs.rootPos, 0.f),
          "Crate105Mantle blocked when Climb disabled");
  router.setSkillEnabled(SkillBit::Climb, true);
  require(router.requestManeuver(ManeuverKind::Crate105Mantle, 1.05f, {0.f, 0.f, 0.f}, 0.f),
          "Crate105Mantle starts when Climb enabled");
  require(router.activeSkillBit() == uint8_t(SkillBit::Climb), "Active domain is Climb");

  // Step through the full crate climb maneuver and verify IMMEDIATE 1-stage upright handoff!
  StepCommand stopCmd;
  stopCmd.desiredVelX = 0.f;
  stopCmd.desiredVelY = 0.f;

  int handoffStep = -1;
  const auto& limits = anatomicalLimitsRad();
  for(int t = 0; t < 160; ++t) {
    // Simulate smooth climb rise to crate top (groundZ=1.05, pelvisZ=1.93, upright)
    if(t >= 35) {
      obs.groundZ   = 1.05f;
      obs.rootPos.z = 1.92f;
      }
    const auto out = router.step(obs, stopCmd);
    require(out.valid, "step output valid");
    for(size_t i = 0; i < DofCount; ++i) {
      require(std::isfinite(out.targetDofPos[i]), "targetDofPos finite");
      require(out.targetDofPos[i] >= limits[i].minRad - 1.e-5f &&
              out.targetDofPos[i] <= limits[i].maxRad + 1.e-5f,
              "targetDofPos strictly within anatomical limits");
      }
    if(out.handoffJustOccurred) {
      handoffStep = t;
      require(out.activeSkillBit == uint8_t(SkillBit::Loco), "Handoff switched immediately to Loco");
      require(!out.inManeuver, "No longer in maneuver after handoff");
      require(router.handoffInertializeRemaining() == SkillRouter::InertializeFrames - 1,
              "10-frame quadratic inertialization active immediately on handoff");
      break;
      }
    obs.dofPos = out.targetDofPos;
    }

  require(handoffStep > 0, "1-stage upright handoff triggered cleanly");
  // Step 12 more frames in Loco and verify inertialization decays cleanly to 0!
  for(int t = 0; t < 12; ++t) {
    const auto out = router.step(obs, stopCmd);
    require(out.valid && out.activeSkillBit == uint8_t(SkillBit::Loco), "Post-handoff loco steps valid");
    obs.dofPos = out.targetDofPos;
    }
  require(router.handoffInertializeRemaining() == 0, "Inertialization decayed cleanly to 0");
  std::printf("PASS: router_skillmask_and_1stage_handoff (handoff_frame=%d)\n", handoffStep);
  }

// Minimal Jolt layer boilerplate for headless real-physics Active Ragdoll verification.
namespace TestLayers {
  static constexpr JPH::ObjectLayer NonMoving = 0;
  static constexpr JPH::ObjectLayer Moving    = 1;
  }

class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
  public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer l) const override {
      return JPH::BroadPhaseLayer(JPH::uint8(l));
      }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer) const override { return "L"; }
#endif
  };

class ObjVsBPFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer l1, JPH::BroadPhaseLayer l2) const override {
      return !(l1 == TestLayers::NonMoving && l2.GetValue() == 0);
      }
  };

class ObjPairFilter final : public JPH::ObjectLayerPairFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer l1, JPH::ObjectLayer l2) const override {
      return !(l1 == TestLayers::NonMoving && l2 == TestLayers::NonMoving);
      }
  };

void testHeadlessJoltActiveRagdoll(const std::filesystem::path& dir) {
  using namespace Parkour;
  JPH::RegisterDefaultAllocator();
  JPH::Factory::sInstance = new JPH::Factory();
  JPH::RegisterTypes();

  JPH::TempAllocatorImpl tempAlloc(10 * 1024 * 1024);
  JPH::JobSystemSingleThreaded jobSys(JPH::cMaxPhysicsJobs);
  BPLayerInterfaceImpl bpIface;
  ObjVsBPFilter objVsBp;
  ObjPairFilter objPair;

  JPH::PhysicsSystem phys;
  phys.Init(1024, 0, 1024, 1024, bpIface, objVsBp, objPair);
  phys.SetGravity(JPH::Vec3(0.f, -9.81f, 0.f));

  // Static floor at y = 0.
  auto& bi = phys.GetBodyInterface();
  JPH::BodyCreationSettings floorCfg(new JPH::BoxShape(JPH::Vec3(20.f, 0.5f, 20.f)),
                                     JPH::RVec3(0.f, -0.5f, 0.f), JPH::Quat::sIdentity(),
                                     JPH::EMotionType::Static, TestLayers::NonMoving);
  bi.CreateAndAddBody(floorCfg, JPH::EActivation::DontActivate);

  // Build canonical 15-BoneRole Jolt Ragdoll (OpenGothic Y-up metres, 75 kg de Leva masses).
  struct PartSpec { BoneRole role; int parent; JPH::Vec3 pos; float halfH; float rad; float mass; };
  const PartSpec specs[BodyCount] = {
    {BoneRole::Pelvis,        -1, {0.00f, 0.90f, 0.f}, 0.08f, 0.11f, 10.50f},
    {BoneRole::Chest,          0, {0.00f, 1.18f, 0.f}, 0.14f, 0.13f, 24.38f},
    {BoneRole::Head,           1, {0.00f, 1.54f, 0.f}, 0.08f, 0.10f,  6.53f},
    {BoneRole::RightUpperArm,  1, {-0.22f, 1.24f, 0.f}, 0.11f, 0.05f, 2.25f},
    {BoneRole::RightLowerArm,  3, {-0.22f, 0.98f, 0.f}, 0.10f, 0.04f, 1.35f},
    {BoneRole::RightHand,      4, {-0.22f, 0.78f, 0.f}, 0.04f, 0.04f, 0.75f},
    {BoneRole::LeftUpperArm,   1, { 0.22f, 1.24f, 0.f}, 0.11f, 0.05f, 2.25f},
    {BoneRole::LeftLowerArm,   6, { 0.22f, 0.98f, 0.f}, 0.10f, 0.04f, 1.35f},
    {BoneRole::LeftHand,       7, { 0.22f, 0.78f, 0.f}, 0.04f, 0.04f, 0.75f},
    {BoneRole::RightThigh,     0, {-0.10f, 0.68f, 0.f}, 0.16f, 0.07f, 7.88f},
    {BoneRole::RightCalf,      9, {-0.10f, 0.32f, 0.f}, 0.16f, 0.05f, 3.45f},
    {BoneRole::RightFoot,     10, {-0.10f, 0.06f, 0.04f}, 0.05f, 0.04f, 1.13f},
    {BoneRole::LeftThigh,      0, { 0.10f, 0.68f, 0.f}, 0.16f, 0.07f, 7.88f},
    {BoneRole::LeftCalf,      12, { 0.10f, 0.32f, 0.f}, 0.16f, 0.05f, 3.45f},
    {BoneRole::LeftFoot,      13, { 0.10f, 0.06f, 0.04f}, 0.05f, 0.04f, 1.13f},
    };

  JPH::Ref<JPH::Skeleton> skel = new JPH::Skeleton();
  JPH::Ref<JPH::RagdollSettings> rcfg = new JPH::RagdollSettings();
  rcfg->mSkeleton = skel;
  rcfg->mParts.resize(BodyCount);

  std::vector<BoneRole> roles(BodyCount);
  for(size_t i = 0; i < BodyCount; ++i) {
    skel->AddJoint(std::string(SkeletonProfile::roleName(specs[i].role)), specs[i].parent);
    roles[i] = specs[i].role;

    auto& part = rcfg->mParts[i];
    part.SetShape(new JPH::CapsuleShape(specs[i].halfH, specs[i].rad));
    part.mPosition = JPH::RVec3(specs[i].pos);
    part.mRotation = JPH::Quat::sIdentity();
    part.mMotionType = JPH::EMotionType::Dynamic;
    part.mObjectLayer = TestLayers::Moving;
    part.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    part.mMassPropertiesOverride.mMass = specs[i].mass;

    if(specs[i].parent >= 0) {
      auto* j = new JPH::SwingTwistConstraintSettings();
      j->mPosition1 = j->mPosition2 = JPH::RVec3(0.5f * (specs[i].pos + specs[specs[i].parent].pos));
      j->mTwistAxis1 = j->mTwistAxis2 = JPH::Vec3::sAxisY();
      j->mPlaneAxis1 = j->mPlaneAxis2 = JPH::Vec3::sAxisX();
      j->mNormalHalfConeAngle = 1.4f;
      j->mPlaneHalfConeAngle  = 1.4f;
      j->mTwistMinAngle       = -1.2f;
      j->mTwistMaxAngle       =  1.2f;
      part.mToParent = j;
      }
    }
  rcfg->Stabilize();
  rcfg->DisableParentChildCollisions();

  std::unique_ptr<JPH::Ragdoll> ragdoll(rcfg->CreateRagdoll(1, 0, &phys));
  require(ragdoll != nullptr, "created 15-BoneRole Jolt Ragdoll");
  ragdoll->AddToPhysicsSystem(JPH::EActivation::Activate);

  SkillRouter router;
  router.registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "loco.parkournet"));
  router.registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "acrobatics.parkournet"));
  router.registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "climb.parkournet"));
  router.setLocoClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "loco.parkourclips"));
  router.setParkourClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "parkour.parkourclips"));

  JoltActiveDriver driver;
  driver.bind(roles);
  require(driver.boundPartCount() == BodyCount, "all 15 BoneRoles bound");

  auto flatGround = [](float, float) -> float { return 0.f; };
  BodyObservationInput obs;
  require(driver.extractObservation(*ragdoll, phys, flatGround, obs), "extracted initial Jolt observation");
  router.resetToLoco(obs);

  StepCommand cmd;
  JoltActiveDriver::DriveStats lastStats;
  for(int ctrl = 0; ctrl < 15; ++ctrl) { // 0.5 s at 30 Hz control / 120 Hz physics
    require(driver.extractObservation(*ragdoll, phys, flatGround, obs), "extract obs in loop");
    const auto out = router.step(obs, cmd);
    require(out.valid, "router step valid");
    lastStats = driver.applyMotorTargets(out, *ragdoll, phys);
    require(lastStats.allFinite && lastStats.drivenMotors == 12, "all 12 Jolt SwingTwist motors driven");
    for(int sub = 0; sub < 4; ++sub)
      phys.Update(1.f / 120.f, 1, &tempAlloc, &jobSys);
    }

  require(driver.extractObservation(*ragdoll, phys, flatGround, obs), "post-sim observation finite");
  require(std::isfinite(obs.rootPos.x) && std::isfinite(obs.rootPos.y) && std::isfinite(obs.rootPos.z),
          "post-sim pelvis position finite");
  require(obs.rootPos.z > 0.1f && obs.rootPos.z < 3.0f, "post-sim pelvis height sane (no NaN/explosion)");

  ragdoll->RemoveFromPhysicsSystem();
  ragdoll.reset();
  JPH::UnregisterTypes();
  delete JPH::Factory::sInstance;
  JPH::Factory::sInstance = nullptr;
  std::printf("PASS: headless_jolt_active_ragdoll (motors=%zu, pelvis_z=%.3f m)\n",
              lastStats.drivenMotors, double(obs.rootPos.z));
  }

} // namespace

int main(int argc, char** argv) {
  require(argc >= 2, "usage: gothic-parkour-contract <fixture_dir> [real_pack_dir]");
  const std::filesystem::path fixtureDir(argv[1]);

  testCoordinateTransforms();
  testParityAndLatency(fixtureDir, "fixture");
  testRouterSkillMaskAndOneStageHandoff(fixtureDir);
  testHeadlessJoltActiveRagdoll(fixtureDir);

  if(argc >= 3) {
    const std::filesystem::path realDir(argv[2]);
    if(std::filesystem::exists(realDir / "golden.json")) {
      testParityAndLatency(realDir, "real_trained_3packs");
      testRouterSkillMaskAndOneStageHandoff(realDir);
      testHeadlessJoltActiveRagdoll(realDir);
      }
    }
  return 0;
  }
