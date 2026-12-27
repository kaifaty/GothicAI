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
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_PARKOUR_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_PARKOUR_HAS_ASAN 1
#  else
#    define GOTHIC_PARKOUR_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_PARKOUR_HAS_ASAN 0
#endif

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
  // OpenGothic left-handed world: +X=right, +Y=up, +Z=forward -> Policy Z-up: +X=forward, +Y=left, +Z=up.
  const JPH::Vec3 vj(1.25f, -0.75f, 3.50f);
  const Vec3f vp = joltToPolicyVec(vj);
  near(vp.x,  3.50f, 1.e-6f, "jolt->policy X is Gothic +Z (forward)");
  near(vp.y, -1.25f, 1.e-6f, "jolt->policy Y is Gothic -X (left)");
  near(vp.z, -0.75f, 1.e-6f, "jolt->policy Z is Gothic +Y (up)");
  const JPH::Vec3 vj2 = policyToJoltVec(vp);
  near((vj2 - vj).Length(), 0.f, 1.e-6f, "vector round-trip invariance");

  // Quaternion Lie-group isomorphism + vector rotation equivariance across arbitrary 3D rotations.
  const JPH::Quat q1 = JPH::Quat::sRotation(JPH::Vec3(0.f, 1.f, 0.f), 0.9f);
  const JPH::Quat q2 = JPH::Quat::sRotation(JPH::Vec3(1.f, -0.5f, 0.3f).Normalized(), -0.65f);
  const JPH::Quat q12 = (q1 * q2).Normalized();

  const QuatWxyz p1  = joltToPolicyQuat(q1);
  const QuatWxyz p2  = joltToPolicyQuat(q2);
  const QuatWxyz p12 = joltToPolicyQuat(q12);
  const JPH::Quat q12Back = policyToJoltQuat(p12);
  near(std::abs(q12Back.Dot(q12)), 1.f, 1.e-6f, "quat round-trip invariance");

  // Positive rotation around Jolt +Y turns +Z toward +X (Gothic RIGHT) -> negative yaw (-Z) in Policy!
  near(p1.x, 0.f, 1.e-6f, "yaw around Jolt +Y has policy qx == 0");
  near(p1.y, 0.f, 1.e-6f, "yaw around Jolt +Y has policy qy == 0");
  near(p1.z, -std::sin(0.45f), 1.e-6f, "yaw around Jolt +Y maps to policy -Z (left-handed reflection)");

  // Positive rotation around Jolt +X (Gothic RIGHT) tilts +Y (UP) toward +Z (FORWARD) -> positive pitch (+Y) in Policy!
  const JPH::Quat qPitch = JPH::Quat::sRotation(JPH::Vec3(1.f, 0.f, 0.f), 0.5f);
  const QuatWxyz pPitch = joltToPolicyQuat(qPitch);
  near(pPitch.y, std::sin(0.25f), 1.e-6f, "forward pitch around Gothic +X maps to Policy +Y");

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

void testXSomaSkeletonProfile() {
  // Canonical X-SOMA skeleton bone hierarchy (replaces deprecated BIP01).
  const std::vector<std::string> xsomaNames = {
    "Root",
    "Hips", "Spine1", "Spine2", "Chest", "Neck1", "Neck2", "Head", "Jaw", "LeftEye", "RightEye",
    "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "LeftHandIndex1", "LeftHandMiddleEnd",
    "RightShoulder", "RightArm", "RightForeArm", "RightHand", "RightHandIndex1", "RightHandMiddleEnd",
    "LeftLeg", "LeftShin", "LeftFoot", "LeftToeBase",
    "RightLeg", "RightShin", "RightFoot", "RightToeBase",
    };
  const SkeletonProfile prof = SkeletonProfile::detect(xsomaNames);
  require(prof.isHumanoid(), "X-SOMA detected as humanoid");
  require(prof.find(BoneRole::Root)          == 0,  "X-SOMA Root");
  require(prof.find(BoneRole::Pelvis)        == 1,  "X-SOMA Hips -> Pelvis");
  require(prof.find(BoneRole::Spine)         == 2,  "X-SOMA Spine1 -> Spine");
  require(prof.find(BoneRole::Spine1)        == 3,  "X-SOMA Spine2 -> Spine1");
  require(prof.find(BoneRole::Chest)         == 4,  "X-SOMA Chest -> Chest");
  require(prof.find(BoneRole::Neck)          == 5,  "X-SOMA Neck1 -> Neck");
  require(prof.find(BoneRole::Head)          == 7,  "X-SOMA Head -> Head");
  require(prof.find(BoneRole::LeftClavicle)  == 11, "X-SOMA LeftShoulder -> LeftClavicle");
  require(prof.find(BoneRole::LeftUpperArm)  == 12, "X-SOMA LeftArm -> LeftUpperArm");
  require(prof.find(BoneRole::LeftLowerArm)  == 13, "X-SOMA LeftForeArm -> LeftLowerArm");
  require(prof.find(BoneRole::LeftHand)      == 14, "X-SOMA LeftHand -> LeftHand");
  require(prof.find(BoneRole::RightUpperArm) == 18, "X-SOMA RightArm -> RightUpperArm");
  require(prof.find(BoneRole::RightLowerArm) == 19, "X-SOMA RightForeArm -> RightLowerArm");
  require(prof.find(BoneRole::RightHand)     == 20, "X-SOMA RightHand -> RightHand");
  require(prof.find(BoneRole::LeftThigh)     == 23, "X-SOMA LeftLeg -> LeftThigh (NOT Calf!)");
  require(prof.find(BoneRole::LeftCalf)      == 24, "X-SOMA LeftShin -> LeftCalf");
  require(prof.find(BoneRole::LeftFoot)      == 25, "X-SOMA LeftFoot -> LeftFoot");
  require(prof.find(BoneRole::LeftToe)       == 26, "X-SOMA LeftToeBase -> LeftToe");
  require(prof.find(BoneRole::RightThigh)    == 27, "X-SOMA RightLeg -> RightThigh (NOT Calf!)");
  require(prof.find(BoneRole::RightCalf)     == 28, "X-SOMA RightShin -> RightCalf");
  require(prof.find(BoneRole::RightFoot)     == 29, "X-SOMA RightFoot -> RightFoot");
  require(prof.find(BoneRole::RightToe)      == 30, "X-SOMA RightToeBase -> RightToe");

  // Also ensure Mixamo (LeftUpLeg + LeftLeg without LeftShin) still maps accurately!
  const std::vector<std::string> mixamoNames = {
    "mixamorig:Hips", "mixamorig:Spine", "mixamorig:Spine1", "mixamorig:Spine2", "mixamorig:Neck", "mixamorig:Head",
    "mixamorig:LeftArm", "mixamorig:LeftForeArm", "mixamorig:LeftHand",
    "mixamorig:RightArm", "mixamorig:RightForeArm", "mixamorig:RightHand",
    "mixamorig:LeftUpLeg", "mixamorig:LeftLeg", "mixamorig:LeftFoot",
    "mixamorig:RightUpLeg", "mixamorig:RightLeg", "mixamorig:RightFoot",
    };
  const SkeletonProfile mProf = SkeletonProfile::detect(mixamoNames);
  require(mProf.isHumanoid(), "Mixamo still detected as humanoid");
  require(mProf.find(BoneRole::LeftThigh) == 12 && mProf.find(BoneRole::LeftCalf) == 13, "Mixamo leg mapping intact");
  std::printf("PASS: xsoma_skeleton_profile\n");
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

// Pre-optimization scalar baseline for ParkourNet::evaluate() (for stress parity + paired microbenchmark).
struct BaselineParkourNet final {
  static constexpr size_t VecDim   = SmallNet::ParkourNet::VecDim;
  static constexpr size_t ActDim   = SmallNet::ParkourNet::ActDim;
  static constexpr size_t HfOutDim = SmallNet::ParkourNet::HfOutDim;
  static constexpr size_t TrunkIn  = SmallNet::ParkourNet::TrunkIn;

  struct Conv final {
    size_t             inCh  = 0;
    size_t             outCh = 0;
    std::vector<float> weight;
    std::vector<float> bias;
    };

  std::array<float, VecDim> vecMean{};
  std::array<float, VecDim> vecInvStd{};
  Conv                      conv0, conv1, conv2;
  SmallNet::Linear          hfFc, trunk0, trunk1, trunk2, mu;

  static SmallNet::Linear loadLin(const SmallNet::TensorFile& file, const std::string& prefix,
                                  size_t inDim, size_t outDim) {
    SmallNet::Linear l;
    l.inputs  = inDim;
    l.outputs = outDim;
    l.weight  = file.tensor(prefix + ".weight", {outDim, inDim}).values;
    l.bias    = file.tensor(prefix + ".bias", {outDim}).values;
    return l;
    }

  static Conv loadC(const SmallNet::TensorFile& file, const std::string& prefix,
                    size_t inCh, size_t outCh) {
    Conv c;
    c.inCh   = inCh;
    c.outCh  = outCh;
    c.weight = file.tensor(prefix + ".weight", {outCh, inCh, 3, 3}).values;
    c.bias   = file.tensor(prefix + ".bias", {outCh}).values;
    return c;
    }

  explicit BaselineParkourNet(const std::filesystem::path& path) {
    SmallNet::TensorFile file(path);
    const auto& meanT = file.tensor("vec_norm.mean", {VecDim});
    const auto& varT  = file.tensor("vec_norm.var", {VecDim});
    for(size_t i = 0; i < VecDim; ++i) {
      vecMean[i]   = meanT.values[i];
      vecInvStd[i] = 1.0f / std::sqrt(std::max(varT.values[i], 0.01f) + 1.e-5f);
      }
    conv0  = loadC(file, "hf_cnn.conv.0", 1, 16);
    conv1  = loadC(file, "hf_cnn.conv.2", 16, 32);
    conv2  = loadC(file, "hf_cnn.conv.4", 32, 32);
    hfFc   = loadLin(file, "hf_cnn.fc", 32 * 3 * 3, HfOutDim);
    trunk0 = loadLin(file, "trunk.0", TrunkIn, 512);
    trunk1 = loadLin(file, "trunk.2", 512, 512);
    trunk2 = loadLin(file, "trunk.4", 512, 256);
    mu     = loadLin(file, "mu", 256, ActDim);
    }

  static float eluRef(float x) { return x >= 0.f ? x : std::expm1(x); }

  static float dot4Ref(const float* a, const float* b, size_t n) {
    float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f;
    const size_t n4 = n & ~size_t(3);
    for(size_t i = 0; i < n4; i += 4) {
      s0 += a[i] * b[i];
      s1 += a[i + 1] * b[i + 1];
      s2 += a[i + 2] * b[i + 2];
      s3 += a[i + 3] * b[i + 3];
      }
    float sum = (s0 + s1) + (s2 + s3);
    const size_t nTail = n & size_t(3);
    for(size_t t = 0; t < nTail; ++t)
      sum += a[n4 + t] * b[n4 + t];
    return sum;
    }

  static void linearRef(const float* in, const SmallNet::Linear& l, float* out, bool applyElu) {
    for(size_t o = 0; o < l.outputs; ++o) {
      const float v = dot4Ref(in, l.weight.data() + o * l.inputs, l.inputs) + l.bias[o];
      out[o] = applyElu ? eluRef(v) : v;
      }
    }

  static void convRef(const float* in, size_t inCh, size_t inH, size_t inW,
                      const Conv& c, float* out) {
    const size_t outH     = (inH + 2 - 3) / 2 + 1;
    const size_t outW     = (inW + 2 - 3) / 2 + 1;
    const size_t inPlane  = inH * inW;
    const size_t outPlane = outH * outW;
    for(size_t oc = 0; oc < c.outCh; ++oc) {
      const float  bVal   = c.bias[oc];
      const float* wOc    = c.weight.data() + oc * inCh * 9;
      float*       outPln = out + oc * outPlane;
      for(size_t oy = 0; oy < outH; ++oy) {
        const int iy0 = int(oy) * 2 - 1;
        for(size_t ox = 0; ox < outW; ++ox) {
          const int ix0 = int(ox) * 2 - 1;
          float acc = bVal;
          for(size_t ic = 0; ic < inCh; ++ic) {
            const float* inPtr = in + ic * inPlane;
            const float* kPtr  = wOc + ic * 9;
            for(int ky = 0; ky < 3; ++ky) {
              const int iy = iy0 + ky;
              if(iy < 0 || iy >= int(inH))
                continue;
              const float* row  = inPtr + size_t(iy) * inW;
              const float* kRow = kPtr + size_t(ky) * 3;
              for(int kx = 0; kx < 3; ++kx) {
                const int ix = ix0 + kx;
                if(ix >= 0 && ix < int(inW))
                  acc += row[size_t(ix)] * kRow[size_t(kx)];
                }
              }
            }
          outPln[oy * outW + ox] = eluRef(acc);
          }
        }
      }
    }

  void evaluate(const float* vecObs, const float* hf, float* outAction,
                SmallNet::ParkourNet::Workspace& ws) const {
    for(size_t i = 0; i < VecDim; ++i) {
      const float raw = std::isfinite(vecObs[i]) ? vecObs[i] : 0.f;
      ws.trunkIn[i] = std::clamp((raw - vecMean[i]) * vecInvStd[i], -5.0f, 5.0f);
      }
    convRef(hf, 1, 21, 21, conv0, ws.conv0.data());
    convRef(ws.conv0.data(), 16, 11, 11, conv1, ws.conv1.data());
    convRef(ws.conv1.data(), 32, 6, 6, conv2, ws.conv2.data());
    linearRef(ws.conv2.data(), hfFc, ws.trunkIn.data() + VecDim, false);
    linearRef(ws.trunkIn.data(), trunk0, ws.h0.data(), true);
    linearRef(ws.h0.data(), trunk1, ws.h1.data(), true);
    linearRef(ws.h1.data(), trunk2, ws.h2.data(), true);
    linearRef(ws.h2.data(), mu, outAction, false);
    for(size_t i = 0; i < ActDim; ++i)
      outAction[i] = std::tanh(outAction[i]);
    }
  };

void testParkourNetEvaluateParityAndBench(const std::filesystem::path& dir) {
  const auto netPath = dir / "loco.parkournet";
  SmallNet::ParkourNet optNet(netPath);
  BaselineParkourNet   baseNet(netPath);

  SmallNet::ParkourNet::Workspace wsOpt;
  SmallNet::ParkourNet::Workspace wsBase;
  std::array<float, SmallNet::ParkourNet::VecDim>  vec{};
  std::array<float, SmallNet::ParkourNet::HfElems> hf{};
  std::array<float, SmallNet::ParkourNet::ActDim>  outOpt{};
  std::array<float, SmallNet::ParkourNet::ActDim>  outBase{};

  std::mt19937 rng(0x2716A11Eu);
  std::uniform_real_distribution<float> dist(-3.5f, 3.5f);

  float maxAbsErr = 0.f;
  for(int tc = 0; tc < 16; ++tc) {
    if(tc == 0) {
      vec.fill(0.f);
      hf.fill(0.f);
      } else if(tc == 1) {
      vec.fill(-4.0f);
      hf.fill(-2.0f);
      } else if(tc == 2) {
      vec.fill(4.0f);
      hf.fill(2.0f);
      } else if(tc == 3) {
      for(size_t i = 0; i < vec.size(); ++i)
        vec[i] = (i % 2 == 0) ? -25.0f : 25.0f;
      for(size_t i = 0; i < hf.size(); ++i)
        hf[i] = ((i / 21 + i % 21) % 2 == 0) ? -1.8f : 2.2f;
      } else if(tc == 4) {
      for(size_t i = 0; i < vec.size(); ++i)
        vec[i] = dist(rng);
      vec[0]   = std::numeric_limits<float>::quiet_NaN();
      vec[17]  = std::numeric_limits<float>::infinity();
      vec[435] = -std::numeric_limits<float>::infinity();
      for(size_t i = 0; i < hf.size(); ++i)
        hf[i] = dist(rng) * 0.5f;
      } else {
      for(size_t i = 0; i < vec.size(); ++i)
        vec[i] = dist(rng);
      for(size_t i = 0; i < hf.size(); ++i)
        hf[i] = dist(rng) * 0.5f;
      }

    baseNet.evaluate(vec.data(), hf.data(), outBase.data(), wsBase);
    optNet.evaluate(vec.data(), hf.data(), outOpt.data(), wsOpt);
    for(size_t i = 0; i < SmallNet::ParkourNet::ActDim; ++i) {
      require(std::isfinite(outOpt[i]) && std::abs(outOpt[i]) <= 1.0001f, "stress eval action finite in [-1, 1]");
      maxAbsErr = std::max(maxAbsErr, std::abs(outOpt[i] - outBase[i]));
      }
    }
  require(maxAbsErr < 1.e-5f, "ParkourNet::evaluate stress max_abs_err vs scalar baseline < 1e-5");

  // Paired interleaved microbenchmark (A/B alternating order): baseline scalar vs optimized SIMD evaluate().
  constexpr size_t kRounds = 5;
  constexpr int    kIters  = GOTHIC_PARKOUR_HAS_ASAN ? 4 : 30;
  for(int w = 0; w < 6; ++w) {
    baseNet.evaluate(vec.data(), hf.data(), outBase.data(), wsBase);
    optNet.evaluate(vec.data(), hf.data(), outOpt.data(), wsOpt);
    }

  volatile float sink = 0.f;
  std::vector<double> baseUs, optUs;
  baseUs.reserve(kRounds);
  optUs.reserve(kRounds);
  for(size_t r = 0; r < kRounds; ++r) {
    auto runBase = [&]() -> double {
      const auto t0 = std::chrono::steady_clock::now();
      for(int it = 0; it < kIters; ++it) {
        baseNet.evaluate(vec.data(), hf.data(), outBase.data(), wsBase);
        sink = sink + outBase[size_t(it) % SmallNet::ParkourNet::ActDim];
        }
      const auto t1 = std::chrono::steady_clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count() / double(kIters);
      };
    auto runOpt = [&]() -> double {
      const auto t0 = std::chrono::steady_clock::now();
      for(int it = 0; it < kIters; ++it) {
        optNet.evaluate(vec.data(), hf.data(), outOpt.data(), wsOpt);
        sink = sink + outOpt[size_t(it) % SmallNet::ParkourNet::ActDim];
        }
      const auto t1 = std::chrono::steady_clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count() / double(kIters);
      };
    if((r % 2u) == 0u) {
      baseUs.push_back(runBase());
      optUs.push_back(runOpt());
      } else {
      optUs.push_back(runOpt());
      baseUs.push_back(runBase());
      }
    }
  std::sort(baseUs.begin(), baseUs.end());
  std::sort(optUs.begin(), optUs.end());
  const double medBaseUs = baseUs[kRounds / 2];
  const double medOptUs  = optUs[kRounds / 2];
  const double speedup   = medOptUs > 0.0 ? (medBaseUs / medOptUs) : 0.0;
#if defined(NDEBUG) && !GOTHIC_PARKOUR_HAS_ASAN
  require(medOptUs < medBaseUs, "optimized ParkourNet::evaluate() must be faster than scalar baseline in Release");
#endif
  std::printf("PASS: parkournet_evaluate_parity_and_bench (stress_max_err=%.2e, base_us=%.1f, opt_us=%.1f, speedup=%.2fx)\n",
              double(maxAbsErr), medBaseUs, medOptUs, speedup);
  }

struct TempFileGuard final {
  std::filesystem::path path;
  ~TempFileGuard() {
    std::error_code ec;
    std::filesystem::remove(path, ec);
    }
  };

void writeSyntheticLocoBankFile(const std::filesystem::path& path,
                                size_t numClips, size_t numFrames, size_t numQueries,
                                const std::vector<float>& cMeta,
                                const std::vector<float>& fRp,
                                const std::vector<float>& fRr,
                                const std::vector<float>& fLv,
                                const std::vector<float>& fDp,
                                const std::vector<float>& fKl,
                                const std::vector<float>& featScale,
                                const std::vector<float>& qFeatsScaled,
                                const std::vector<float>& qFeatsSq,
                                const std::vector<float>& qMeta) {
  struct TSpec {
    const char*               name;
    std::vector<size_t>       shape;
    const std::vector<float>* data;
    };
  const std::vector<TSpec> specs = {
    {"c_meta",         {numClips, 4},                            &cMeta},
    {"f_rp",           {numFrames, 3},                           &fRp},
    {"f_rr",           {numFrames, 4},                           &fRr},
    {"f_lv",           {numFrames, 3},                           &fLv},
    {"f_dp",           {numFrames, SmallNet::ParkourClipBank::DofCount}, &fDp},
    {"f_kl",           {numFrames, SmallNet::ParkourClipBank::KeyDim},   &fKl},
    {"feat_scale",     {SmallNet::ParkourClipBank::FeatDim},     &featScale},
    {"q_feats_scaled", {numQueries, SmallNet::ParkourClipBank::FeatDim}, &qFeatsScaled},
    {"q_feats_sq",     {numQueries},                             &qFeatsSq},
    {"q_meta",         {numQueries, 10},                         &qMeta},
    };

  size_t totalBytes = 0;
  for(const auto& s : specs)
    totalBytes += s.data->size() * sizeof(float);

  std::ostringstream hdr;
  hdr << "{\"format\":\"parkourclips.v1\",\"bank_kind\":\"loco\",\"stand_pz\":0.8789"
      << ",\"num_clips\":" << numClips
      << ",\"num_frames\":" << numFrames
      << ",\"num_queries\":" << numQueries
      << ",\"byte_order\":\"little\""
      << ",\"offset_origin\":\"first byte after JSON header newline\""
      << ",\"data_nbytes\":" << totalBytes
      << ",\"tensors\":[";
  size_t off = 0;
  for(size_t i = 0; i < specs.size(); ++i) {
    const auto& s      = specs[i];
    const size_t bytes = s.data->size() * sizeof(float);
    if(i > 0)
      hdr << ",";
    hdr << "{\"name\":\"" << s.name << "\",\"shape\":[";
    for(size_t d = 0; d < s.shape.size(); ++d) {
      if(d > 0)
        hdr << ",";
      hdr << s.shape[d];
      }
    hdr << "],\"dtype\":\"float32\",\"offset\":" << off << ",\"nbytes\":" << bytes << "}";
    off += bytes;
    }
  hdr << "]}\n";

  std::ofstream out(path, std::ios::binary);
  require(bool(out), "unable to create synthetic loco bank file");
  const std::string headerStr = hdr.str();
  out.write(headerStr.data(), std::streamsize(headerStr.size()));
  for(const auto& s : specs) {
    for(float v : *s.data) {
      uint32_t bits = 0;
      std::memcpy(&bits, &v, sizeof(bits));
      const unsigned char b[4] = {
        static_cast<unsigned char>(bits & 0xFFu),
        static_cast<unsigned char>((bits >> 8) & 0xFFu),
        static_cast<unsigned char>((bits >> 16) & 0xFFu),
        static_cast<unsigned char>((bits >> 24) & 0xFFu),
        };
      out.write(reinterpret_cast<const char*>(b), 4);
      }
    }
  out.flush();
  require(bool(out), "failed writing synthetic loco bank payload");
  }

// Pre-optimization 3-pass AoS baseline for ParkourClipBank::queryLoco().
struct BaselineLocoBank final {
  static constexpr size_t FeatDim = SmallNet::ParkourClipBank::FeatDim;

  std::array<float, FeatDim>                  featScale{};
  std::vector<float>                          qFeatsScaled;
  std::vector<float>                          qFeatsSq;
  std::vector<SmallNet::ParkourClipBank::QueryEntry> queries;

  SmallNet::ParkourClipBank::LocoMatch queryLoco(const std::array<float, FeatDim>& rawFeat,
                                                 const SmallNet::ParkourClipBank::LocoQueryFilter& filter,
                                                 size_t* outBaselineScans = nullptr) const {
    SmallNet::ParkourClipBank::LocoMatch best;
    if(queries.empty())
      return best;

    std::array<float, FeatDim> qs{};
    float qSq = 0.f;
    for(size_t i = 0; i < FeatDim; ++i) {
      qs[i] = rawFeat[i] * featScale[i];
      qSq += qs[i] * qs[i];
      }

    size_t scans = 0;
    const bool wantStraight = ((filter.allowedKindMask & (1u << 7)) == 0u);
    auto runPass = [&](int straightMode) -> SmallNet::ParkourClipBank::LocoMatch {
      SmallNet::ParkourClipBank::LocoMatch res;
      float bestCost = std::numeric_limits<float>::infinity();
      for(size_t i = 0; i < queries.size(); ++i) {
        ++scans;
        const auto& e = queries[i];
        if(((filter.allowedKindMask >> e.kind) & 1u) == 0u)
          continue;
        if(straightMode == 2 && (e.dy24 > 0.28f || e.lat12 > 0.16f))
          continue;
        if(straightMode == 1 && e.dy12 > 0.35f)
          continue;
        if(e.speed > filter.maxV0 || e.speed < filter.minV0)
          continue;
        if(e.vx0 > filter.maxVx0 || e.clipEndSpd > filter.maxEndSpd)
          continue;

        const float* row = qFeatsScaled.data() + i * FeatDim;
        float d2 = qSq + qFeatsSq[i] - 2.f * BaselineParkourNet::dot4Ref(qs.data(), row, FeatDim);
        if(d2 < 0.f)
          d2 = 0.f;
        if(filter.curClip >= 0 && int32_t(e.clipId) == filter.curClip &&
           std::abs(int32_t(e.frame) - filter.curFrame) <= 4) {
          d2 = std::max(0.f, d2 - filter.hysteresis);
          }
        if(d2 < bestCost) {
          bestCost   = d2;
          res.clipId = e.clipId;
          res.frame  = e.frame;
          res.cost   = d2;
          res.valid  = true;
          }
        }
      return res;
      };

    if(wantStraight) {
      best = runPass(2);
      if(!best.valid)
        best = runPass(1);
      }
    if(!best.valid)
      best = runPass(0);
    if(outBaselineScans != nullptr)
      *outBaselineScans = scans;
    return best;
    }
  };

void testQueryLocoSinglePassParityAndBench(const std::filesystem::path& dir) {
  constexpr size_t kNumKinds   = 9;
  constexpr size_t kNumClips   = kNumKinds * 2;
  constexpr size_t kClipLen    = 8;
  constexpr size_t kNumFrames  = kNumClips * kClipLen;
  constexpr size_t kNumQueries = 4096;
  constexpr size_t FeatDim     = SmallNet::ParkourClipBank::FeatDim;

  std::vector<float> cMeta(kNumClips * 4, 0.f);
  for(size_t c = 0; c < kNumClips; ++c) {
    cMeta[c * 4 + 0] = float(c * kClipLen);
    cMeta[c * 4 + 1] = float(kClipLen);
    cMeta[c * 4 + 2] = float(c % kNumKinds);
    }
  std::vector<float> fRp(kNumFrames * 3, 0.f);
  std::vector<float> fRr(kNumFrames * 4, 0.f);
  for(size_t f = 0; f < kNumFrames; ++f) {
    fRp[f * 3 + 2] = 0.8789f;
    fRr[f * 4 + 0] = 1.f;
    }
  std::vector<float> fLv(kNumFrames * 3, 0.f);
  std::vector<float> fDp(kNumFrames * SmallNet::ParkourClipBank::DofCount, 0.f);
  std::vector<float> fKl(kNumFrames * SmallNet::ParkourClipBank::KeyDim, 0.f);

  std::vector<float> featScale(FeatDim, 1.f);
  for(size_t d = 0; d < FeatDim; ++d)
    featScale[d] = 0.75f + 0.05f * float(d % 7);

  std::mt19937 rng(0x2716BEEFu);
  std::uniform_real_distribution<float> fDist(-1.8f, 1.8f);
  std::uniform_real_distribution<float> u01(0.f, 1.f);

  std::vector<float> qFeatsScaled(kNumQueries * FeatDim, 0.f);
  std::vector<float> qFeatsSq(kNumQueries, 0.f);
  std::vector<float> qMeta(kNumQueries * 10, 0.f);

  BaselineLocoBank base;
  std::copy_n(featScale.begin(), FeatDim, base.featScale.begin());
  base.queries.resize(kNumQueries);

  std::array<size_t, kNumKinds> kindCounts{};
  for(size_t i = 0; i < kNumQueries; ++i) {
    // Interleaved kinds across the flat array so kind-partitioning permutes entries.
    const uint8_t  kind   = uint8_t((i * 5 + (i / 17)) % kNumKinds);
    const uint32_t clipId = uint32_t(kind + (i % 2) * kNumKinds);
    const uint32_t frame  = uint32_t(i % kClipLen);
    ++kindCounts[kind];

    float sq = 0.f;
    for(size_t d = 0; d < FeatDim; ++d) {
      const float v = fDist(rng) * featScale[d];
      qFeatsScaled[i * FeatDim + d] = v;
      sq += v * v;
      }
    qFeatsSq[i] = sq;

    const float speed  = 0.1f + 3.2f * u01(rng);
    const float vx0    = speed * (0.6f + 0.4f * u01(rng));
    const float endSpd = speed * (0.5f + 0.6f * u01(rng));
    float dy12 = 0.f, dy24 = 0.f, lat12 = 0.f;

    if(kind == 4) {
      // No Tier-2 entries -> forces 2 -> 1 fallback!
      dy24  = 0.35f + 0.3f * u01(rng);
      lat12 = 0.20f + 0.2f * u01(rng);
      dy12  = (i % 3 == 0) ? (0.10f + 0.20f * u01(rng)) : (0.45f + 0.3f * u01(rng));
      } else if(kind == 6) {
      // No Tier-2 and no Tier-1 entries -> forces 2 -> 1 -> 0 fallback!
      dy24  = 0.45f + 0.3f * u01(rng);
      lat12 = 0.25f + 0.2f * u01(rng);
      dy12  = 0.45f + 0.3f * u01(rng);
      } else {
      const unsigned bucket = unsigned(i % 5);
      if(bucket == 0) {
        // Tier 2 + Tier 1
        dy24 = 0.10f; lat12 = 0.05f; dy12 = 0.12f;
        } else if(bucket == 1) {
        // Tier 2 ONLY (dy12 > 0.35): verifies Tier 2 does not assume Tier 1
        dy24 = 0.12f; lat12 = 0.06f; dy12 = 0.50f;
        } else if(bucket == 2) {
        // Tier 1 ONLY (dy24 > 0.28)
        dy24 = 0.40f; lat12 = 0.08f; dy12 = 0.22f;
        } else if(bucket == 3) {
        // Tier 1 ONLY (lat12 > 0.16)
        dy24 = 0.10f; lat12 = 0.25f; dy12 = 0.20f;
        } else {
        // Tier 0 ONLY
        dy24 = 0.50f; lat12 = 0.30f; dy12 = 0.55f;
        }
      }

    float* r = qMeta.data() + i * 10;
    r[0] = float(clipId);
    r[1] = float(frame);
    r[2] = float(kind);
    r[3] = speed;
    r[4] = 0.f;
    r[5] = dy12;
    r[6] = dy24;
    r[7] = endSpd;
    r[8] = vx0;
    r[9] = lat12;
    }

  // Inject deliberate cross-kind exact tie: origIdx 100 (kind 2) vs origIdx 300 (kind 1).
  // Kind 1 is scanned BEFORE kind 2 in partitioned storage; lowest origIdx (100, kind 2) MUST win!
  constexpr size_t kTieA = 100;
  constexpr size_t kTieB = 300;
  std::array<float, FeatDim> tieRawFeat{};
  for(size_t d = 0; d < FeatDim; ++d)
    tieRawFeat[d] = 0.25f * float(int(d % 5) - 2);
  float tieSq = 0.f;
  std::array<float, FeatDim> tieScaled{};
  for(size_t d = 0; d < FeatDim; ++d) {
    tieScaled[d] = tieRawFeat[d] * featScale[d];
    tieSq += tieScaled[d] * tieScaled[d];
    }
  auto overwriteQuery = [&](size_t idx, uint8_t newKind, uint32_t clipId, uint32_t frame) {
    const uint8_t oldKind = uint8_t(qMeta[idx * 10 + 2]);
    --kindCounts[oldKind];
    ++kindCounts[newKind];
    std::memcpy(qFeatsScaled.data() + idx * FeatDim, tieScaled.data(), FeatDim * sizeof(float));
    qFeatsSq[idx] = tieSq;
    float* r = qMeta.data() + idx * 10;
    r[0] = float(clipId);
    r[1] = float(frame);
    r[2] = float(newKind);
    r[3] = 1.25f;
    r[4] = 0.f;
    r[5] = 0.05f;
    r[6] = 0.05f;
    r[7] = 1.25f;
    r[8] = 1.20f;
    r[9] = 0.02f;
    };
  overwriteQuery(kTieA, 2, 2, 3);
  overwriteQuery(kTieB, 1, 1, 5);

  base.qFeatsScaled = qFeatsScaled;
  base.qFeatsSq     = qFeatsSq;
  for(size_t i = 0; i < kNumQueries; ++i) {
    const float* r = qMeta.data() + i * 10;
    SmallNet::ParkourClipBank::QueryEntry e;
    e.clipId     = uint32_t(r[0]);
    e.frame      = uint32_t(r[1]);
    e.kind       = uint8_t(r[2]);
    e.speed      = r[3];
    e.stopDist   = r[4];
    e.dy12       = r[5];
    e.dy24       = r[6];
    e.clipEndSpd = r[7];
    e.vx0        = r[8];
    e.lat12      = r[9];
    base.queries[i] = e;
    }

  TempFileGuard tmp{dir / "_synthetic_query_bench.parkourclips"};
  writeSyntheticLocoBankFile(tmp.path, kNumClips, kNumFrames, kNumQueries,
                             cMeta, fRp, fRr, fLv, fDp, fKl, featScale, qFeatsScaled, qFeatsSq, qMeta);
  SmallNet::ParkourClipBank bank(tmp.path);
  require(bank.isLoco() && bank.queryCount() == kNumQueries, "loaded synthetic 4096-query loco bank");

  auto expectedAllowedCount = [&](uint32_t mask) -> size_t {
    size_t sum = 0;
    for(size_t k = 0; k < kNumKinds; ++k)
      if(((mask >> k) & 1u) != 0u)
        sum += kindCounts[k];
    return sum;
    };

  size_t totalChecked = 0;
  auto verifyQuery = [&](const std::array<float, FeatDim>& feat,
                         const SmallNet::ParkourClipBank::LocoQueryFilter& flt,
                         int expectedTier /* -1 = don't enforce specific tier */) -> size_t {
    size_t baseScans = 0;
    const auto bRes = base.queryLoco(feat, flt, &baseScans);
    SmallNet::ParkourClipBank::LocoQueryStats stats;
    const auto oRes = bank.queryLoco(feat, flt, stats);
    const auto oResFast = bank.queryLoco(feat, flt);

    require(oRes.valid == oResFast.valid && oRes.clipId == oResFast.clipId &&
            oRes.frame == oResFast.frame && oRes.cost == oResFast.cost,
            "queryLoco fast and instrumented overloads must match identically");
    require(oRes.valid == bRes.valid, "queryLoco valid parity vs baseline");
    if(bRes.valid) {
      require(oRes.clipId == bRes.clipId, "queryLoco clipId exact parity vs baseline");
      require(oRes.frame == bRes.frame, "queryLoco frame exact parity vs baseline");
      near(oRes.cost, bRes.cost, 1.e-5f, "queryLoco cost parity vs baseline");
      }
    const size_t expAllowed = expectedAllowedCount(flt.allowedKindMask);
    require(stats.candidatesScanned == expAllowed,
            "queryLoco must scan each allowed-kind candidate strictly once (single pass)");
    require(stats.dotEvaluated <= stats.candidatesScanned,
            "queryLoco dot evaluations cannot exceed scanned candidates");
    if(expectedTier >= 0)
      require(int(stats.resolvedTier) == expectedTier, "queryLoco resolved expected straightness tier");
    ++totalChecked;
    return baseScans;
    };

  std::array<float, FeatDim> q0{};
  for(size_t d = 0; d < FeatDim; ++d)
    q0[d] = fDist(rng);

  // 1) Walk (kind 2): Tier 2 hit, scans strictly kindCounts[2] << 4096.
  {
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = (1u << 2);
    const size_t bScans = verifyQuery(q0, flt, 2);
    require(bScans == kNumQueries, "baseline scanned full 4096-entry AoS table on Tier 2 hit");
  }
  // 2) Kind 4: Tier 2 -> Tier 1 fallback in single pass (scans kindCounts[4], NOT 2*4096!).
  {
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = (1u << 4);
    const size_t bScans = verifyQuery(q0, flt, 1);
    require(bScans == 2u * kNumQueries, "baseline required 2 full passes on Tier 2 -> Tier 1 fallback");
  }
  // 3) Kind 6: Tier 2 -> Tier 1 -> Tier 0 fallback in single pass (scans kindCounts[6], NOT 3*4096!).
  {
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = (1u << 6);
    const size_t bScans = verifyQuery(q0, flt, 0);
    require(bScans == 3u * kNumQueries, "baseline required 3 full passes on Tier 2 -> Tier 1 -> Tier 0 fallback");
  }
  // 4) Kind 7 (step_back): wantStraight == false -> direct Tier 0 pass.
  {
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = (1u << 7);
    verifyQuery(q0, flt, 0);
  }
  // 5) Cross-kind exact tie: allowedKindMask = (1<<1)|(1<<2) -> must pick tieA (clipId=2, frame=3).
  {
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = (1u << 1) | (1u << 2);
    verifyQuery(tieRawFeat, flt, 2);
    const auto tieRes = bank.queryLoco(tieRawFeat, flt);
    require(tieRes.valid && tieRes.clipId == 2 && tieRes.frame == 3,
            "cross-kind exact tie must pick lowest original index (clip 2, frame 3)");
  }
  // 6) Hysteresis around tieB (clip 1, frame 5) flips winner from tieA to tieB cleanly.
  {
    auto nearTieFeat = tieRawFeat;
    nearTieFeat[0] += 1.0f; // tieA and tieB both get d2 = featScale[0]^2 = 0.5625 > 0 before hysteresis
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = (1u << 1) | (1u << 2);
    flt.curClip         = 1;
    flt.curFrame        = 4; // |5 - 4| <= 4
    flt.hysteresis      = 1.0f; // safely flips tieB (0.5625 -> 0) without saturating distant clip 1 entries
    verifyQuery(nearTieFeat, flt, 2);
    const auto hystRes = bank.queryLoco(nearTieFeat, flt);
    require(hystRes.valid && hystRes.clipId == 1 && hystRes.frame == 5 && hystRes.cost == 0.f,
            "hysteresis around tieB must flip winner to clip 1, frame 5 with cost 0");
  }
  // 7) Impossible speed bracket -> invalid, 0 dot evaluations.
  {
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = (1u << 2) | (1u << 5);
    flt.minV0           = 10.f;
    flt.maxV0           = 2.f;
    verifyQuery(q0, flt, 255);
    SmallNet::ParkourClipBank::LocoQueryStats stats;
    const auto res = bank.queryLoco(q0, flt, stats);
    require(!res.valid && stats.resolvedTier == 255u && stats.dotEvaluated == 0u &&
            stats.candidatesScanned == kindCounts[2] + kindCounts[5],
            "impossible filter yields invalid with 0 dot evaluations");
  }
  // 8) Empty kind mask -> 0 candidates scanned.
  {
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = 0u;
    verifyQuery(q0, flt, 255);
  }
  // 9) All forward kinds (0..6, 8) -> single pass excluding kind 7.
  {
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = 0x17Fu;
    verifyQuery(q0, flt, 2);
  }
  // 10) Default full 32-bit mask (0xFFFFFFFFu) and high-only mask (0xFFFFFE00u): ASan/OOB bounds check on bits 9..31.
  {
    SmallNet::ParkourClipBank::LocoQueryFilter fltAll; // default allowedKindMask == 0xFFFFFFFFu
    verifyQuery(q0, fltAll, 0);
    SmallNet::ParkourClipBank::LocoQueryFilter fltHigh;
    fltHigh.allowedKindMask = 0xFFFFFE00u;
    verifyQuery(q0, fltHigh, 255);
  }
  // 11) NaN in query feature -> invalid matching baseline.
  {
    auto qNan = q0;
    qNan[3] = std::numeric_limits<float>::quiet_NaN();
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    flt.allowedKindMask = (1u << 2);
    verifyQuery(qNan, flt, 255);
  }
  // 11) 200 randomized queries across single/multi-kind masks, speed brackets, and hysteresis.
  for(int it = 0; it < 200; ++it) {
    std::array<float, FeatDim> qf{};
    for(size_t d = 0; d < FeatDim; ++d)
      qf[d] = fDist(rng);
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    const unsigned mSel = unsigned(rng() % 6u);
    if(mSel == 0)      flt.allowedKindMask = (1u << (rng() % kNumKinds));
    else if(mSel == 1) flt.allowedKindMask = (1u << 1) | (1u << 2);
    else if(mSel == 2) flt.allowedKindMask = (1u << 4);
    else if(mSel == 3) flt.allowedKindMask = (1u << 6);
    else if(mSel == 4) flt.allowedKindMask = (1u << 7);
    else               flt.allowedKindMask = uint32_t((rng() % 511u) + 1u);

    if((rng() % 3u) == 0u) {
      flt.minV0 = 0.4f + 1.2f * u01(rng);
      flt.maxV0 = flt.minV0 + 0.6f + 1.0f * u01(rng);
      }
    if((rng() % 4u) == 0u)
      flt.maxVx0 = 0.8f + 2.0f * u01(rng);
    if((rng() % 4u) == 0u)
      flt.maxEndSpd = 0.8f + 2.0f * u01(rng);
    if((rng() % 2u) == 0u) {
      flt.curClip    = int32_t(rng() % kNumClips);
      flt.curFrame   = int32_t(rng() % kClipLen);
      flt.hysteresis = (rng() % 2u) ? 6.0f : 0.0f;
      }
    verifyQuery(qf, flt, -1);
    }

  // Paired interleaved microbenchmark: 3-pass AoS baseline vs single-pass kind-partitioned SoA queryLoco().
  struct BenchQuery {
    std::array<float, FeatDim>                feat;
    SmallNet::ParkourClipBank::LocoQueryFilter flt;
    };
  std::vector<BenchQuery> workload(64);
  const uint32_t benchMasks[8] = {
    (1u << 2), (1u << 5), (1u << 1) | (1u << 2), (1u << 4),
    (1u << 6), (1u << 3), (1u << 0), (1u << 7),
    };
  for(size_t i = 0; i < workload.size(); ++i) {
    for(size_t d = 0; d < FeatDim; ++d)
      workload[i].feat[d] = fDist(rng);
    workload[i].flt.allowedKindMask = benchMasks[i % 8];
    workload[i].flt.minV0           = 0.3f;
    workload[i].flt.maxV0           = 2.6f;
    workload[i].flt.curClip         = int32_t(i % kNumClips);
    workload[i].flt.curFrame        = int32_t(i % kClipLen);
    workload[i].flt.hysteresis      = 6.0f;
    }

  constexpr size_t kRounds = 5;
  constexpr int    kReps   = GOTHIC_PARKOUR_HAS_ASAN ? 1 : 6;
  volatile uint32_t sink = 0;
  for(const auto& w : workload) {
    sink = sink ^ base.queryLoco(w.feat, w.flt).frame;
    sink = sink ^ bank.queryLoco(w.feat, w.flt).frame;
    }

  std::vector<double> baseUs, optUs;
  baseUs.reserve(kRounds);
  optUs.reserve(kRounds);

  const double nCalls = double(kReps) * double(workload.size());
  for(size_t r = 0; r < kRounds; ++r) {
    auto runBase = [&]() -> double {
      const auto t0 = std::chrono::steady_clock::now();
      for(int rep = 0; rep < kReps; ++rep) {
        for(const auto& w : workload) {
          const auto m = base.queryLoco(w.feat, w.flt);
          sink = sink ^ (m.clipId + m.frame);
          }
        }
      const auto t1 = std::chrono::steady_clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count() / nCalls;
      };
    auto runOpt = [&]() -> double {
      const auto t0 = std::chrono::steady_clock::now();
      for(int rep = 0; rep < kReps; ++rep) {
        for(const auto& w : workload) {
          const auto m = bank.queryLoco(w.feat, w.flt);
          sink = sink ^ (m.clipId + m.frame);
          }
        }
      const auto t1 = std::chrono::steady_clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count() / nCalls;
      };
    if((r % 2u) == 0u) {
      baseUs.push_back(runBase());
      optUs.push_back(runOpt());
      } else {
      optUs.push_back(runOpt());
      baseUs.push_back(runBase());
      }
    }
  std::sort(baseUs.begin(), baseUs.end());
  std::sort(optUs.begin(), optUs.end());
  const double medBaseUs = baseUs[kRounds / 2];
  const double medOptUs  = optUs[kRounds / 2];
  const double speedup   = medOptUs > 0.0 ? (medBaseUs / medOptUs) : 0.0;
#if defined(NDEBUG) && !GOTHIC_PARKOUR_HAS_ASAN
  require(medOptUs < medBaseUs, "optimized ParkourClipBank::queryLoco() must be faster than 3-pass AoS baseline in Release");
#endif
  std::printf("PASS: query_loco_single_pass_parity_and_bench (queries=%zu, checked=%zu, base_us=%.2f, opt_us=%.2f, speedup=%.2fx)\n",
              kNumQueries, totalChecked, medBaseUs, medOptUs, speedup);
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
      return l1 != l2;
      }
  };

void testHeadlessJoltActiveRagdoll(const std::filesystem::path& dir, bool isRealTrained) {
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
  JPH::PhysicsSettings ps = phys.GetPhysicsSettings();
  ps.mNumVelocitySteps = 24;
  ps.mNumPositionSteps = 12;
  phys.SetPhysicsSettings(ps);
  phys.SetGravity(JPH::Vec3(0.f, -9.81f, 0.f));

  // Static floor at y = 0 with friction 1.0 matching humanoid_model.py.
  auto& bi = phys.GetBodyInterface();
  JPH::BodyCreationSettings floorCfg(new JPH::BoxShape(JPH::Vec3(20.f, 0.5f, 20.f)),
                                     JPH::RVec3(0.f, -0.5f, 0.f), JPH::Quat::sIdentity(),
                                     JPH::EMotionType::Static, TestLayers::NonMoving);
  floorCfg.mFriction = 1.0f;
  bi.CreateAndAddBody(floorCfg, JPH::EActivation::DontActivate);

  // Build canonical 15-BoneRole Jolt Ragdoll in OpenGothic left-handed world (+X=right, +Y=up, +Z=forward),
  // exact 75 kg de Leva masses & human joint pivots matching X-SOMA / PARC humanoid.xml!
  struct PartSpec {
    BoneRole role; int parent;
    JPH::Vec3 pos; JPH::Vec3 pivot;
    float halfH; float rad; float mass; bool isFoot;
    };
  const PartSpec specs[BodyCount] = {
    {BoneRole::Pelvis,        -1, { 0.00f,  0.88f, 0.00f}, { 0.00f, 0.88f, 0.00f}, 0.07f, 0.09f, 10.50f, false},
    {BoneRole::Chest,          0, { 0.00f,  1.23f, 0.00f}, { 0.00f, 1.116f,0.00f}, 0.11f, 0.11f, 24.38f, false},
    {BoneRole::Head,           1, { 0.00f,  1.51f, 0.00f}, { 0.00f, 1.34f, 0.00f}, 0.06f, 0.095f, 6.53f, false},
    {BoneRole::RightUpperArm,  1, { 0.183f, 1.23f,-0.024f},{ 0.183f, 1.36f,-0.024f},0.10f, 0.045f, 2.25f, false},
    {BoneRole::RightLowerArm,  3, { 0.183f, 0.96f,-0.024f},{ 0.183f, 1.085f,-0.024f},0.08f,0.04f,  1.35f, false},
    {BoneRole::RightHand,      4, { 0.183f, 0.82f,-0.024f},{ 0.183f, 0.826f,-0.024f},0.02f,0.04f,  0.75f, false},
    {BoneRole::LeftUpperArm,   1, {-0.183f, 1.23f,-0.024f},{-0.183f, 1.36f,-0.024f},0.10f, 0.045f, 2.25f, false},
    {BoneRole::LeftLowerArm,   6, {-0.183f, 0.96f,-0.024f},{-0.183f, 1.085f,-0.024f},0.08f,0.04f,  1.35f, false},
    {BoneRole::LeftHand,       7, {-0.183f, 0.82f,-0.024f},{-0.183f, 0.826f,-0.024f},0.02f,0.04f,  0.75f, false},
    {BoneRole::RightThigh,     0, { 0.085f, 0.68f, 0.00f}, { 0.085f, 0.88f, 0.00f}, 0.16f, 0.055f, 7.88f, false},
    {BoneRole::RightCalf,      9, { 0.085f, 0.27f, 0.00f}, { 0.085f, 0.458f,0.00f}, 0.16f, 0.05f,  3.45f, false},
    {BoneRole::RightFoot,     10, { 0.085f, 0.0275f, 0.045f},{0.085f,0.049f,0.00f}, 0.0275f,0.045f,1.13f, true},
    {BoneRole::LeftThigh,      0, {-0.085f, 0.68f, 0.00f}, {-0.085f, 0.88f, 0.00f}, 0.16f, 0.055f, 7.88f, false},
    {BoneRole::LeftCalf,      12, {-0.085f, 0.27f, 0.00f}, {-0.085f, 0.458f,0.00f}, 0.16f, 0.05f,  3.45f, false},
    {BoneRole::LeftFoot,      13, {-0.085f, 0.0275f, 0.045f},{-0.085f,0.049f,0.00f},0.0275f,0.045f,1.13f, true},
    };

  JPH::Ref<JPH::Skeleton> skel = new JPH::Skeleton();
  JPH::Ref<JPH::RagdollSettings> rcfg = new JPH::RagdollSettings();
  rcfg->mSkeleton = skel;
  rcfg->mParts.resize(BodyCount);

  std::vector<BoneRole> roles(BodyCount);
  std::vector<JPH::Quat> bindRots(BodyCount, JPH::Quat::sIdentity());
  // Spawn arms already relaxed down at sides (+1.35 / -1.35 rad around Policy X = -Z in Jolt),
  // matching a standing Hero rather than snapping from T-pose on frame 0!
  std::vector<JPH::Quat> spawnRots(BodyCount, JPH::Quat::sIdentity());
  spawnRots[3] = spawnRots[4] = spawnRots[5] = policyToJoltQuat({std::cos(0.675f), std::sin(0.675f), 0.f, 0.f});
  spawnRots[6] = spawnRots[7] = spawnRots[8] = policyToJoltQuat({std::cos(-0.675f), std::sin(-0.675f), 0.f, 0.f});
  for(size_t i = 0; i < BodyCount; ++i) {
    skel->AddJoint(std::string(SkeletonProfile::roleName(specs[i].role)), specs[i].parent);
    roles[i] = specs[i].role;

    auto& part = rcfg->mParts[i];
    if(specs[i].isFoot)
      part.SetShape(new JPH::BoxShape(JPH::Vec3(0.045f, 0.0275f, 0.0885f)));
    else
      part.SetShape(new JPH::CapsuleShape(specs[i].halfH, specs[i].rad));
    part.mPosition = JPH::RVec3(specs[i].pos);
    part.mRotation = spawnRots[i];
    part.mFriction = 1.0f;
    part.mMotionType = JPH::EMotionType::Dynamic;
    part.mObjectLayer = TestLayers::Moving;
    part.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    part.mMassPropertiesOverride.mMass = specs[i].mass;

    if(specs[i].parent >= 0) {
      auto* j = new JPH::SwingTwistConstraintSettings();
      j->mPosition1 = j->mPosition2 = JPH::RVec3(specs[i].pivot);
      j->mTwistAxis1 = j->mTwistAxis2 = JPH::Vec3::sAxisY();
      j->mPlaneAxis1 = j->mPlaneAxis2 = JPH::Vec3::sAxisX();
      j->mNormalHalfConeAngle = 2.4f;
      j->mPlaneHalfConeAngle  = 2.4f;
      j->mTwistMinAngle       = -2.4f;
      j->mTwistMaxAngle       =  2.4f;
      part.mToParent = j;
      }
    }
  rcfg->Stabilize();
  rcfg->DisableParentChildCollisions();
  rcfg->CalculateBodyIndexToConstraintIndex();

  std::unique_ptr<JPH::Ragdoll> ragdoll(rcfg->CreateRagdoll(1, 0, &phys));
  require(ragdoll != nullptr, "created 15-BoneRole Jolt Ragdoll");
  ragdoll->AddToPhysicsSystem(JPH::EActivation::Activate);

  auto router = std::make_unique<SkillRouter>();
  router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "loco.parkournet"));
  router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "acrobatics.parkournet"));
  router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "climb.parkournet"));
  router->setLocoClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "loco.parkourclips"));
  router->setParkourClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "parkour.parkourclips"));

  auto flatGround = [](float, float, float) -> float { return 0.f; };
  // Verify calibrated extraction reports exact initial shoulder angles (+1.35 / -1.35 rad) and zero leg angles!
  {
    JoltActiveDriver checkDriver;
    checkDriver.bind(roles, bindRots);
    require(checkDriver.boundPartCount() == BodyCount, "all 15 BoneRoles bound");
    BodyObservationInput bindObs;
    require(checkDriver.extractObservation(*ragdoll, phys, flatGround, bindObs), "extracted calibrated bind obs");
    near(bindObs.dofPos[6],  1.35f, 1.e-3f, "right shoulder spawned at +1.35 rad");
    near(bindObs.dofPos[10], -1.35f, 1.e-3f, "left shoulder spawned at -1.35 rad");
    near(bindObs.dofPos[15], 0.f, 1.e-3f, "right hip pitch starts at 0");
  }

  RagdollController controller(std::move(router), flatGround, roles, bindRots);
  StepCommand cmd;
  // Simulate 2.0 full seconds at OpenGothic's exact 60 Hz tick with 2 Jolt substeps (120 Hz, matching collisionworld.cpp).
  JoltActiveDriver probeDriver;
  probeDriver.bind(roles, bindRots);
  for(int sub = 0; sub < 120; ++sub) {
    controller.setCommand(cmd);
    controller.fixedStep(1.f / 60.f, *ragdoll, phys);
    phys.Update(1.f / 60.f, 2, &tempAlloc, &jobSys);
    }

  const auto lastStats = controller.lastDriveStats();
  require(lastStats.allFinite && lastStats.drivenMotors == 14, "12 actuated joints + 2 neutral wrists driven");

  BodyObservationInput obs;
  require(probeDriver.extractObservation(*ragdoll, phys, flatGround, obs), "post-sim observation finite");
  require(std::isfinite(obs.rootPos.x) && std::isfinite(obs.rootPos.y) && std::isfinite(obs.rootPos.z),
          "post-sim pelvis position finite");
  require(obs.rootPos.z > 0.04f && obs.rootPos.z < 3.0f, "post-sim pelvis height sane (no NaN/explosion)");
  const float standZ = obs.rootPos.z;
  if(isRealTrained)
    require(standZ >= 0.78f, "real trained loco pack stands upright for 2.0 s at 60 Hz Jolt");

  // Variant I Layer 5 Push-Recovery: apply a 90 N*s impulse (lower bound of 90..450 N*s) with only Loco enabled,
  // simulate 2.5 s at 60 Hz Jolt, and verify balance settles upright without entering any maneuver.
  {
    auto& bi2 = phys.GetBodyInterface();
    float totalMass = 0.f;
    for(size_t i = 0; i < BodyCount; ++i)
      totalMass += specs[i].mass;
    const JPH::Vec3 pushImpulse(0.f, 0.f, 90.f);
    for(size_t i = 0; i < ragdoll->GetBodyCount(); ++i) {
      const float ratio = specs[i].mass / totalMass;
      bi2.AddImpulse(ragdoll->GetBodyID(int(i)), pushImpulse * ratio);
      }
    bool recovered = false;
    for(int sub = 0; sub < 150; ++sub) {
      controller.setCommand(cmd);
      controller.fixedStep(1.f / 60.f, *ragdoll, phys);
      phys.Update(1.f / 60.f, 2, &tempAlloc, &jobSys);
      if(isRealTrained && !recovered && controller.isUpright() && controller.settledUprightSeconds() >= 0.35f) {
        BodyObservationInput dbg;
        probeDriver.extractObservation(*ragdoll, phys, flatGround, dbg);
        if(dbg.rootPos.z >= 0.75f && std::hypot(dbg.rootLinVel.x, dbg.rootLinVel.y) < 0.85f) {
          recovered = true;
          std::printf("  [push recovered sub=%3d] z=%.3f vx=%.2f vy=%.2f settled=%.2f\n",
                      sub, double(dbg.rootPos.z), double(dbg.rootLinVel.x), double(dbg.rootLinVel.y),
                      double(controller.settledUprightSeconds()));
          break;
          }
        }
      }
    BodyObservationInput pushObs;
    require(probeDriver.extractObservation(*ragdoll, phys, flatGround, pushObs), "post-push observation finite");
    require(std::isfinite(pushObs.rootPos.z) && pushObs.rootPos.z > 0.04f && pushObs.rootPos.z < 3.0f,
            "post-push pelvis height sane");
    require(!controller.inManeuver() && controller.activeSkillBit() == uint8_t(SkillBit::Loco),
            "Push-Recovery stays in Loco without maneuver hijack");
    if(isRealTrained) {
      require(recovered && pushObs.rootPos.z >= 0.75f && controller.isUpright(),
              "real trained loco pack recovers upright after 90 N*s push");
      }
  }

  // Also test 2.0 s forward walking (1.35 m/s) and verify forward progress + upright balance!
  StepCommand walkCmd;
  walkCmd.desiredVelX   = 1.35f;
  walkCmd.desiredVelY   = 0.f;
  walkCmd.desiredYaw    = 0.f;
  walkCmd.hasDesiredYaw = true;
  for(int sub = 0; sub < 120; ++sub) {
    controller.setCommand(walkCmd);
    controller.fixedStep(1.f / 60.f, *ragdoll, phys);
    phys.Update(1.f / 60.f, 2, &tempAlloc, &jobSys);
    }
  BodyObservationInput walkObs;
  require(probeDriver.extractObservation(*ragdoll, phys, flatGround, walkObs), "post-walk observation finite");
  if(isRealTrained) {
    require(walkObs.rootPos.x >= 1.0f, "real trained loco pack walks >= 1.0 m forward in 2.0 s at 60 Hz Jolt");
    require(walkObs.rootPos.z >= 0.72f, "real trained loco pack stays upright while walking at 60 Hz Jolt");
    }

  // Test RollForward from clean native-sprint entry (vel.x = 2.6 m/s, matching Hybrid Variant 1!).
  {
    auto& bi2 = phys.GetBodyInterface();
    for(size_t i = 0; i < ragdoll->GetBodyCount(); ++i) {
      const auto bid = ragdoll->GetBodyID(int(i));
      bi2.SetLinearVelocity(bid, JPH::Vec3(0.f, 0.f, 2.6f));
      }
  }
  probeDriver.extractObservation(*ragdoll, phys, flatGround, walkObs);
  const float preRollX = walkObs.rootPos.x;
  require(controller.requestManeuver(ManeuverKind::RollForward, 0.f,
                                     {walkObs.rootPos.x, walkObs.rootPos.y, 0.f}, 0.f),
          "RollForward triggers after walk");
  StepCommand stopCmd;
  for(int sub = 0; sub < 240; ++sub) {
    controller.setCommand(stopCmd);
    controller.fixedStep(1.f / 60.f, *ragdoll, phys);
    phys.Update(1.f / 60.f, 2, &tempAlloc, &jobSys);
    }
  BodyObservationInput rollObs;
  require(probeDriver.extractObservation(*ragdoll, phys, flatGround, rollObs), "post-roll observation finite");
  if(isRealTrained) {
    require(rollObs.rootPos.x > preRollX + 0.15f, "RollForward moves forward (never throws Hero backwards)");
    require(!controller.inManeuver() && controller.activeSkillBit() == uint8_t(SkillBit::Loco),
            "RollForward hands off cleanly back to loco");
    }

  ragdoll->RemoveFromPhysicsSystem();
  ragdoll.reset();
  JPH::UnregisterTypes();
  delete JPH::Factory::sInstance;
  JPH::Factory::sInstance = nullptr;
  std::printf("PASS: headless_jolt_active_ragdoll (motors=%zu, stand_z=%.3f m, walk_x=%.2f m z=%.3f m, roll_dx=%+.2f m z=%.3f m)\n",
              lastStats.drivenMotors, double(standZ), double(walkObs.rootPos.x), double(walkObs.rootPos.z),
              double(rollObs.rootPos.x - preRollX), double(rollObs.rootPos.z));
  }

void testHeadlessJoltTableMantle(const std::filesystem::path& dir) {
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
  JPH::PhysicsSettings ps = phys.GetPhysicsSettings();
  ps.mNumVelocitySteps = 24;
  ps.mNumPositionSteps = 12;
  phys.SetPhysicsSettings(ps);
  phys.SetGravity(JPH::Vec3(0.f, -9.81f, 0.f));

  auto& bi = phys.GetBodyInterface();
  JPH::BodyCreationSettings floorCfg(new JPH::BoxShape(JPH::Vec3(20.f, 0.5f, 20.f)),
                                     JPH::RVec3(0.f, -0.5f, 0.f), JPH::Quat::sIdentity(),
                                     JPH::EMotionType::Static, TestLayers::NonMoving);
  floorCfg.mFriction = 1.0f;
  bi.CreateAndAddBody(floorCfg, JPH::EActivation::DontActivate);

  JPH::BodyCreationSettings tableCfg(new JPH::BoxShape(JPH::Vec3(1.5f, 0.39f, 0.80f)),
                                     JPH::RVec3(0.f, 0.39f, 2.40f), JPH::Quat::sIdentity(),
                                     JPH::EMotionType::Static, TestLayers::NonMoving);
  tableCfg.mFriction = 1.0f;
  bi.CreateAndAddBody(tableCfg, JPH::EActivation::DontActivate);

  struct PartSpec {
    BoneRole role; int parent; JPH::Vec3 pos; JPH::Vec3 pivot;
    float halfH; float rad; float mass; bool isFoot;
    };
  const PartSpec specs[BodyCount] = {
    {BoneRole::Pelvis,        -1, { 0.00f,  0.88f, 0.00f}, { 0.00f, 0.88f, 0.00f}, 0.07f, 0.09f, 10.50f, false},
    {BoneRole::Chest,          0, { 0.00f,  1.23f, 0.00f}, { 0.00f, 1.116f,0.00f}, 0.11f, 0.11f, 24.38f, false},
    {BoneRole::Head,           1, { 0.00f,  1.51f, 0.00f}, { 0.00f, 1.34f, 0.00f}, 0.06f, 0.095f, 6.53f, false},
    {BoneRole::RightUpperArm,  1, { 0.183f, 1.23f,-0.024f},{ 0.183f, 1.36f,-0.024f},0.10f, 0.045f, 2.25f, false},
    {BoneRole::RightLowerArm,  3, { 0.183f, 0.96f,-0.024f},{ 0.183f, 1.085f,-0.024f},0.08f,0.04f,  1.35f, false},
    {BoneRole::RightHand,      4, { 0.183f, 0.82f,-0.024f},{ 0.183f, 0.826f,-0.024f},0.02f,0.04f,  0.75f, false},
    {BoneRole::LeftUpperArm,   1, {-0.183f, 1.23f,-0.024f},{-0.183f, 1.36f,-0.024f},0.10f, 0.045f, 2.25f, false},
    {BoneRole::LeftLowerArm,   6, {-0.183f, 0.96f,-0.024f},{-0.183f, 1.085f,-0.024f},0.08f,0.04f,  1.35f, false},
    {BoneRole::LeftHand,       7, {-0.183f, 0.82f,-0.024f},{-0.183f, 0.826f,-0.024f},0.02f,0.04f,  0.75f, false},
    {BoneRole::RightThigh,     0, { 0.085f, 0.68f, 0.00f}, { 0.085f, 0.88f, 0.00f}, 0.16f, 0.055f, 7.88f, false},
    {BoneRole::RightCalf,      9, { 0.085f, 0.27f, 0.00f}, { 0.085f, 0.458f,0.00f}, 0.16f, 0.05f,  3.45f, false},
    {BoneRole::RightFoot,     10, { 0.085f, 0.0275f, 0.045f},{0.085f,0.049f,0.00f}, 0.0275f,0.045f,1.13f, true},
    {BoneRole::LeftThigh,      0, {-0.085f, 0.68f, 0.00f}, {-0.085f, 0.88f, 0.00f}, 0.16f, 0.055f, 7.88f, false},
    {BoneRole::LeftCalf,      12, {-0.085f, 0.27f, 0.00f}, {-0.085f, 0.458f,0.00f}, 0.16f, 0.05f,  3.45f, false},
    {BoneRole::LeftFoot,      13, {-0.085f, 0.0275f, 0.045f},{-0.085f,0.049f,0.00f},0.0275f,0.045f,1.13f, true},
    };
  JPH::Ref<JPH::Skeleton> skel = new JPH::Skeleton();
  JPH::Ref<JPH::RagdollSettings> rcfg = new JPH::RagdollSettings();
  rcfg->mSkeleton = skel;
  rcfg->mParts.resize(BodyCount);
  std::vector<BoneRole> roles(BodyCount);
  std::vector<JPH::Quat> bindRots(BodyCount, JPH::Quat::sIdentity());
  std::vector<JPH::Quat> spawnRots(BodyCount, JPH::Quat::sIdentity());
  spawnRots[3] = spawnRots[4] = spawnRots[5] = policyToJoltQuat({std::cos(0.675f), std::sin(0.675f), 0.f, 0.f});
  spawnRots[6] = spawnRots[7] = spawnRots[8] = policyToJoltQuat({std::cos(-0.675f), std::sin(-0.675f), 0.f, 0.f});
  for(size_t i = 0; i < BodyCount; ++i) {
    skel->AddJoint(std::string(SkeletonProfile::roleName(specs[i].role)), specs[i].parent);
    roles[i] = specs[i].role;
    auto& part = rcfg->mParts[i];
    if(specs[i].isFoot)
      part.SetShape(new JPH::BoxShape(JPH::Vec3(0.045f, 0.0275f, 0.0885f)));
    else
      part.SetShape(new JPH::CapsuleShape(specs[i].halfH, specs[i].rad));
    part.mPosition = JPH::RVec3(specs[i].pos);
    part.mRotation = spawnRots[i];
    part.mFriction = 1.0f;
    part.mMotionType = JPH::EMotionType::Dynamic;
    part.mObjectLayer = TestLayers::Moving;
    part.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    part.mMassPropertiesOverride.mMass = specs[i].mass;
    if(specs[i].parent >= 0) {
      auto* j = new JPH::SwingTwistConstraintSettings();
      j->mPosition1 = j->mPosition2 = JPH::RVec3(specs[i].pivot);
      j->mTwistAxis1 = j->mTwistAxis2 = JPH::Vec3::sAxisY();
      j->mPlaneAxis1 = j->mPlaneAxis2 = JPH::Vec3::sAxisX();
      j->mNormalHalfConeAngle = 2.8f; j->mPlaneHalfConeAngle = 2.8f;
      j->mTwistMinAngle = -2.8f; j->mTwistMaxAngle = 2.8f;
      part.mToParent = j;
      }
    }
  rcfg->Stabilize();
  rcfg->DisableParentChildCollisions();
  rcfg->CalculateBodyIndexToConstraintIndex();
  std::unique_ptr<JPH::Ragdoll> ragdoll(rcfg->CreateRagdoll(1, 0, &phys));
  ragdoll->AddToPhysicsSystem(JPH::EActivation::Activate);

  auto router = std::make_unique<SkillRouter>();
  router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "loco.parkournet"));
  router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "acrobatics.parkournet"));
  router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "climb.parkournet"));
  router->setLocoClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "loco.parkourclips"));
  router->setParkourClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "parkour.parkourclips"));

  auto tableGround = [](float wx, float wy, float /*refZ*/) -> float {
    return (wx >= 1.60f && wx <= 3.20f && std::abs(wy) <= 1.50f) ? 0.78f : 0.f;
    };
  RagdollController controller(std::move(router), tableGround, roles, bindRots);
  JoltActiveDriver probe;
  probe.bind(roles, bindRots);

  // Hybrid Variant 1 entry: spawn at x = 0.65 m (-0.95 m before 0.78 m table edge) with Gothic sprint vx = 3.2 m/s!
  for(size_t i = 0; i < ragdoll->GetBodyCount(); ++i) {
    const auto bid = ragdoll->GetBodyID(int(i));
    auto p = bi.GetPosition(bid);
    bi.SetPosition(bid, JPH::RVec3(p.GetX(), p.GetY(), p.GetZ() + 0.65f), JPH::EActivation::Activate);
    bi.SetLinearVelocity(bid, JPH::Vec3(0.f, 0.f, 3.2f));
    }
  controller.fixedStep(0.f, *ragdoll, phys);
  bool triggered = controller.requestManeuver(ManeuverKind::Table78Mantle, 0.78f, {1.60f, 0.f, 0.f}, 0.f);
  float peakZ = 0.f;
  for(int sub = 0; sub < 180; ++sub) {
    BodyObservationInput dbg;
    probe.extractObservation(*ragdoll, phys, tableGround, dbg);
    peakZ = std::max(peakZ, dbg.rootPos.z);
    controller.setCommand(StepCommand{});
    controller.fixedStep(1.f / 60.f, *ragdoll, phys);
    phys.Update(1.f / 60.f, 2, &tempAlloc, &jobSys);
    }
  BodyObservationInput endObs;
  probe.extractObservation(*ragdoll, phys, tableGround, endObs);
  ragdoll->RemoveFromPhysicsSystem();
  ragdoll.reset();
  JPH::UnregisterTypes();
  delete JPH::Factory::sInstance;
  JPH::Factory::sInstance = nullptr;
  require(triggered, "Table78Mantle triggered in front of 0.78 m table");
  std::printf("PASS: headless_jolt_table_mantle (triggered=%d, peak_z=%.3f m, end_pos=(%.2f,%.2f,%.3f))\n",
              triggered ? 1 : 0, double(peakZ), double(endObs.rootPos.x), double(endObs.rootPos.y), double(endObs.rootPos.z));
  }

void testHeadlessJolt17PartHumanoidAndCollisionFilter(const std::filesystem::path& dir) {
  using namespace Parkour;
  JPH::RegisterDefaultAllocator();
  JPH::Factory::sInstance = new JPH::Factory();
  JPH::RegisterTypes();

  size_t drivenMotors = 0;
  float standZ = 0.f;

  {
    JPH::TempAllocatorImpl tempAlloc(10 * 1024 * 1024);
    JPH::JobSystemSingleThreaded jobSys(JPH::cMaxPhysicsJobs);
    BPLayerInterfaceImpl bpIface;
    ObjVsBPFilter objVsBp;
    ObjPairFilter objPair;

    JPH::PhysicsSystem phys;
    phys.Init(1024, 0, 1024, 1024, bpIface, objVsBp, objPair);
    JPH::PhysicsSettings ps = phys.GetPhysicsSettings();
    ps.mNumVelocitySteps = 24;
    ps.mNumPositionSteps = 12;
    phys.SetPhysicsSettings(ps);
    phys.SetGravity(JPH::Vec3(0.f, -9.81f, 0.f));

    auto& bi = phys.GetBodyInterface();
    JPH::BodyCreationSettings floorCfg(new JPH::BoxShape(JPH::Vec3(20.f, 0.5f, 20.f)),
                                       JPH::RVec3(0.f, -0.5f, 0.f), JPH::Quat::sIdentity(),
                                       JPH::EMotionType::Static, TestLayers::NonMoving);
    floorCfg.mFriction = 1.0f;
    const JPH::BodyID floorId = bi.CreateAndAddBody(floorCfg, JPH::EActivation::DontActivate);
    require(!floorId.IsInvalid(), "created static floor body for 17-part humanoid");

    // Canonical 17-part humanoid matching RagdollRig (Active Ragdoll v2):
    // 136 distinct intra-ragdoll pairs => GroupFilterTable(17) allocates exact 17-byte mTable (zero padding bits).
    constexpr size_t PartCount17 = 17;
    struct PartSpec {
      BoneRole role; int parent;
      JPH::Vec3 pos; JPH::Vec3 pivot;
      float halfH; float rad; float mass; bool isFoot;
      };
    const PartSpec specs[PartCount17] = {
      {BoneRole::Pelvis,        -1, { 0.00f,  0.88f,  0.00f}, { 0.00f, 0.88f,  0.00f}, 0.07f,  0.09f,  10.500f, false},
      {BoneRole::Spine,          0, { 0.00f,  1.03f,  0.00f}, { 0.00f, 0.96f,  0.00f}, 0.06f,  0.10f,  10.125f, false},
      {BoneRole::Chest,          1, { 0.00f,  1.23f,  0.00f}, { 0.00f, 1.12f,  0.00f}, 0.08f,  0.11f,  14.250f, false},
      {BoneRole::Neck,           2, { 0.00f,  1.37f,  0.00f}, { 0.00f, 1.34f,  0.00f}, 0.03f,  0.05f,   1.875f, false},
      {BoneRole::Head,           3, { 0.00f,  1.51f,  0.00f}, { 0.00f, 1.41f,  0.00f}, 0.06f,  0.095f,  4.650f, false},
      {BoneRole::RightUpperArm,  2, { 0.183f, 1.23f, -0.024f},{ 0.183f,1.36f, -0.024f},0.10f,  0.045f,  2.250f, false},
      {BoneRole::RightLowerArm,  5, { 0.183f, 0.96f, -0.024f},{ 0.183f,1.085f,-0.024f},0.08f,  0.04f,   1.350f, false},
      {BoneRole::RightHand,      6, { 0.183f, 0.82f, -0.024f},{ 0.183f,0.826f,-0.024f},0.02f,  0.04f,   0.750f, false},
      {BoneRole::LeftUpperArm,   2, {-0.183f, 1.23f, -0.024f},{-0.183f,1.36f, -0.024f},0.10f,  0.045f,  2.250f, false},
      {BoneRole::LeftLowerArm,   8, {-0.183f, 0.96f, -0.024f},{-0.183f,1.085f,-0.024f},0.08f,  0.04f,   1.350f, false},
      {BoneRole::LeftHand,       9, {-0.183f, 0.82f, -0.024f},{-0.183f,0.826f,-0.024f},0.02f,  0.04f,   0.750f, false},
      {BoneRole::RightThigh,     0, { 0.085f, 0.68f,  0.00f}, { 0.085f,0.88f,  0.00f}, 0.16f,  0.055f,  7.875f, false},
      {BoneRole::RightCalf,     11, { 0.085f, 0.27f,  0.00f}, { 0.085f,0.458f, 0.00f}, 0.16f,  0.05f,   3.450f, false},
      {BoneRole::RightFoot,     12, { 0.085f, 0.0275f,0.045f},{ 0.085f,0.049f, 0.00f}, 0.0275f,0.045f,  1.125f, true},
      {BoneRole::LeftThigh,      0, {-0.085f, 0.68f,  0.00f}, {-0.085f,0.88f,  0.00f}, 0.16f,  0.055f,  7.875f, false},
      {BoneRole::LeftCalf,      14, {-0.085f, 0.27f,  0.00f}, {-0.085f,0.458f, 0.00f}, 0.16f,  0.05f,   3.450f, false},
      {BoneRole::LeftFoot,      15, {-0.085f, 0.0275f,0.045f},{-0.085f,0.049f, 0.00f}, 0.0275f,0.045f,  1.125f, true},
      };

    JPH::Ref<JPH::Skeleton> skel = new JPH::Skeleton();
    JPH::Ref<JPH::RagdollSettings> rcfg = new JPH::RagdollSettings();
    rcfg->mSkeleton = skel;
    rcfg->mParts.resize(PartCount17);

    std::vector<BoneRole> roles(PartCount17);
    std::vector<JPH::Quat> bindRots(PartCount17, JPH::Quat::sIdentity());
    std::vector<JPH::Quat> spawnRots(PartCount17, JPH::Quat::sIdentity());
    spawnRots[5] = spawnRots[6] = spawnRots[7]  = policyToJoltQuat({std::cos(0.675f), std::sin(0.675f), 0.f, 0.f});
    spawnRots[8] = spawnRots[9] = spawnRots[10] = policyToJoltQuat({std::cos(-0.675f), std::sin(-0.675f), 0.f, 0.f});

    for(size_t i = 0; i < PartCount17; ++i) {
      skel->AddJoint(std::string(SkeletonProfile::roleName(specs[i].role)), specs[i].parent);
      roles[i] = specs[i].role;

      auto& part = rcfg->mParts[i];
      if(specs[i].isFoot)
        part.SetShape(new JPH::BoxShape(JPH::Vec3(0.045f, 0.0275f, 0.0885f)));
      else
        part.SetShape(new JPH::CapsuleShape(specs[i].halfH, specs[i].rad));
      part.mPosition = JPH::RVec3(specs[i].pos);
      part.mRotation = spawnRots[i];
      part.mFriction = 1.0f;
      part.mMotionType = JPH::EMotionType::Dynamic;
      part.mObjectLayer = TestLayers::Moving;
      part.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
      part.mMassPropertiesOverride.mMass = specs[i].mass;

      if(specs[i].parent >= 0) {
        auto* j = new JPH::SwingTwistConstraintSettings();
        j->mPosition1 = j->mPosition2 = JPH::RVec3(specs[i].pivot);
        j->mTwistAxis1 = j->mTwistAxis2 = JPH::Vec3::sAxisY();
        j->mPlaneAxis1 = j->mPlaneAxis2 = JPH::Vec3::sAxisX();
        j->mNormalHalfConeAngle = 2.4f;
        j->mPlaneHalfConeAngle  = 2.4f;
        j->mTwistMinAngle       = -2.4f;
        j->mTwistMaxAngle       =  2.4f;
        part.mToParent = j;
        }
      }
    require(rcfg->Stabilize(), "stabilized 17-part humanoid ragdoll");
    rcfg->DisableParentChildCollisions();
    rcfg->CalculateBodyIndexToConstraintIndex();

    constexpr JPH::CollisionGroup::GroupID ragdollGroupId = 7u;
    std::unique_ptr<JPH::Ragdoll> ragdoll(rcfg->CreateRagdoll(ragdollGroupId, 0, &phys));
    require(ragdoll != nullptr && ragdoll->GetBodyCount() == PartCount17,
            "created 17-part Jolt Ragdoll");
    ragdoll->AddToPhysicsSystem(JPH::EActivation::Activate);

    auto router = std::make_unique<SkillRouter>();
    router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "loco.parkournet"));
    router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "acrobatics.parkournet"));
    router->registerPack(std::make_shared<SmallNet::ParkourNet>(dir / "climb.parkournet"));
    router->setLocoClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "loco.parkourclips"));
    router->setParkourClips(std::make_shared<SmallNet::ParkourClipBank>(dir / "parkour.parkourclips"));

    auto flatGround = [](float, float, float) -> float { return 0.f; };
    RagdollController controller(std::move(router), flatGround, roles, bindRots);
    JoltActiveDriver probeDriver;
    probeDriver.bind(roles, bindRots);
    require(probeDriver.boundPartCount() == BodyCount, "17-part humanoid binds all 15 CanonicalRoles");

    // Triggers JoltActiveDriver::preparePhysicsBodies on 17 bodies.
    StepCommand cmd;
    controller.setCommand(cmd);
    controller.fixedStep(0.f, *ragdoll, phys);
    require(controller.lastDriveStats().allFinite && controller.lastDriveStats().drivenMotors == 16,
            "17-part initial fixedStep drives 16 finite motors");

    std::vector<JPH::CollisionGroup> bodyGroups(PartCount17);
    for(size_t i = 0; i < PartCount17; ++i) {
      bodyGroups[i] = bi.GetCollisionGroup(ragdoll->GetBodyID(int(i)));
      require(bodyGroups[i].GetGroupFilter() != nullptr,
              "17-part body has non-null GroupFilter");
      require(bodyGroups[i].GetGroupID() == ragdollGroupId &&
              bodyGroups[i].GetGroupID() != JPH::CollisionGroup::cInvalidGroup,
              "17-part body preserves valid GroupID");
      require(bodyGroups[i].GetSubGroupID() == uint32_t(i),
              "17-part body SubGroupID equals body index");
      require(!bodyGroups[i].CanCollide(bodyGroups[i]),
              "17-part body self-collision (i, i) disabled");
      }

    size_t distinctPairs = 0;
    for(size_t i = 0; i < PartCount17; ++i) {
      for(size_t j = i + 1; j < PartCount17; ++j) {
        require(!bodyGroups[i].CanCollide(bodyGroups[j]) &&
                !bodyGroups[j].CanCollide(bodyGroups[i]),
                "17-part distinct intra-ragdoll pair disabled");
        ++distinctPairs;
        }
      }
    require(distinctPairs == 136, "verified all 136 distinct intra-ragdoll pairs");

    const JPH::CollisionGroup floorGroup = bi.GetCollisionGroup(floorId);
    require(floorGroup.GetGroupID() == JPH::CollisionGroup::cInvalidGroup,
            "static floor uses cInvalidGroup");
    const JPH::CollisionGroup otherRagdollGroup(nullptr, ragdollGroupId + 1u, 0u);
    for(size_t i = 0; i < PartCount17; ++i) {
      require(bodyGroups[i].CanCollide(floorGroup) && floorGroup.CanCollide(bodyGroups[i]),
              "17-part body collides symmetrically with static floor");
      require(bodyGroups[i].CanCollide(otherRagdollGroup) && otherRagdollGroup.CanCollide(bodyGroups[i]),
              "17-part body collides symmetrically with distinct GroupID");
      }

    // Verify nBodies == 1 edge case on JoltActiveDriver::preparePhysicsBodies (0-byte GroupFilterTable)
    // and cross-collision against a second filtered ragdoll with GroupID = ragdollGroupId + 1.
    {
      JPH::Ref<JPH::Skeleton> singleSkel = new JPH::Skeleton();
      singleSkel->AddJoint(std::string(SkeletonProfile::roleName(BoneRole::Pelvis)), -1);
      JPH::Ref<JPH::RagdollSettings> singleCfg = new JPH::RagdollSettings();
      singleCfg->mSkeleton = singleSkel;
      singleCfg->mParts.resize(1);
      auto& p0 = singleCfg->mParts[0];
      p0.SetShape(new JPH::CapsuleShape(0.07f, 0.09f));
      p0.mPosition = JPH::RVec3(2.0f, 0.88f, 0.0f);
      p0.mMotionType = JPH::EMotionType::Dynamic;
      p0.mObjectLayer = TestLayers::Moving;
      p0.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
      p0.mMassPropertiesOverride.mMass = 10.5f;
      require(singleCfg->Stabilize(), "stabilized 1-part ragdoll");
      singleCfg->CalculateBodyIndexToConstraintIndex();

      std::unique_ptr<JPH::Ragdoll> singleRagdoll(singleCfg->CreateRagdoll(ragdollGroupId + 1u, 0, &phys));
      require(singleRagdoll != nullptr && singleRagdoll->GetBodyCount() == 1, "created 1-part Jolt Ragdoll");
      singleRagdoll->AddToPhysicsSystem(JPH::EActivation::DontActivate);

      JoltActiveDriver singleDriver;
      singleDriver.bind({BoneRole::Pelvis});
      singleDriver.preparePhysicsBodies(*singleRagdoll, phys);

      const JPH::CollisionGroup g0 = bi.GetCollisionGroup(singleRagdoll->GetBodyID(0));
      require(g0.GetGroupFilter() != nullptr &&
              g0.GetGroupID() == ragdollGroupId + 1u &&
              g0.GetSubGroupID() == 0u,
              "1-part ragdoll collision group configured");
      require(!g0.CanCollide(g0), "1-part ragdoll self-collision disabled");
      require(g0.CanCollide(floorGroup) && floorGroup.CanCollide(g0),
              "1-part ragdoll collides with floor");
      for(size_t i = 0; i < PartCount17; ++i) {
        require(bodyGroups[i].CanCollide(g0) && g0.CanCollide(bodyGroups[i]),
                "17-part ragdoll collides symmetrically with second filtered ragdoll");
        }

      singleRagdoll->RemoveFromPhysicsSystem();
      singleRagdoll.reset();
    }

    // Step 1.0 s at 60 Hz with 2 Jolt substeps (120 Hz).
    for(int sub = 0; sub < 60; ++sub) {
      controller.setCommand(cmd);
      controller.fixedStep(1.f / 60.f, *ragdoll, phys);
      phys.Update(1.f / 60.f, 2, &tempAlloc, &jobSys);
      }

    const auto lastStats = controller.lastDriveStats();
    require(lastStats.allFinite && lastStats.drivenMotors == 16,
            "17-part humanoid drives 16 finite motors after 60 Hz stepping");
    drivenMotors = lastStats.drivenMotors;

    BodyObservationInput obs;
    require(probeDriver.extractObservation(*ragdoll, phys, flatGround, obs),
            "17-part post-sim observation extracted");
    require(std::isfinite(obs.rootPos.x) && std::isfinite(obs.rootPos.y) && std::isfinite(obs.rootPos.z),
            "17-part post-sim pelvis position finite");
    require(obs.rootPos.z > 0.04f && obs.rootPos.z < 3.0f,
            "17-part post-sim pelvis height sane");
    for(size_t i = 0; i < DofCount; ++i) {
      require(std::isfinite(obs.dofPos[i]) && std::isfinite(obs.dofVel[i]),
              "17-part post-sim DoF pos/vel finite");
      }
    standZ = obs.rootPos.z;

    ragdoll->RemoveFromPhysicsSystem();
    ragdoll.reset();
  }

  JPH::UnregisterTypes();
  delete JPH::Factory::sInstance;
  JPH::Factory::sInstance = nullptr;
  std::printf("PASS: headless_jolt_17part_humanoid_collision_filter (bodies=17, pairs=136, motors=%zu, stand_z=%.3f m)\n",
              drivenMotors, double(standZ));
  }

} // namespace

int main(int argc, char** argv) {
  require(argc >= 2, "usage: gothic-parkour-contract <fixture_dir> [real_pack_dir]");
  const std::filesystem::path fixtureDir(argv[1]);

  testCoordinateTransforms();
  testXSomaSkeletonProfile();
  testParityAndLatency(fixtureDir, "fixture");
  testParkourNetEvaluateParityAndBench(fixtureDir);
  testQueryLocoSinglePassParityAndBench(fixtureDir);
  testRouterSkillMaskAndOneStageHandoff(fixtureDir);
  testHeadlessJoltActiveRagdoll(fixtureDir, false);
  testHeadlessJolt17PartHumanoidAndCollisionFilter(fixtureDir);

  if(argc >= 3) {
    const std::filesystem::path realDir(argv[2]);
    if(std::filesystem::exists(realDir / "golden.json")) {
      testParityAndLatency(realDir, "real_trained_3packs");
      testRouterSkillMaskAndOneStageHandoff(realDir);
      testHeadlessJoltActiveRagdoll(realDir, true);
      testHeadlessJoltTableMantle(realDir);
      }
    }
  return 0;
  }
