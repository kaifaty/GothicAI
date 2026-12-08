#include "graphics/mesh/motionmatch.h"

#include "graphics/mesh/animmath.h"
#include "graphics/mesh/footik.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/skeletonprofile.h"
#include "graphics/mesh/xsoma_pose.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

void require(bool cond, const char* msg) {
  if(cond)
    return;
  std::fprintf(stderr, "FAIL: [motionmatch-contract] %s\n", msg);
  std::exit(EXIT_FAILURE);
  }

Tempest::Matrix4x4 makeIdentityMat() {
  Tempest::Matrix4x4 m;
  m.identity();
  return m;
  }

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4 out;
  for(unsigned c = 0; c < 4; ++c) {
    out[c].x = m.at(int(c), 0);
    out[c].y = m.at(int(c), 1);
    out[c].z = m.at(int(c), 2);
    out[c].w = m.at(int(c), 3);
    }
  return out;
  }

// Builds a synthetic 110-node X-SOMA hierarchy matching HUM_RIG_SOMA.MDH names and structure.
asset::ModelHierarchy buildXSomaHierarchy() {
  asset::ModelHierarchy h;
  auto add = [&](const char* name, int16_t parent, float tx, float ty, float tz) -> int16_t {
    asset::ModelHierarchyNode n;
    n.name         = name;
    n.parent_index = parent;
    Tempest::Matrix4x4 m = makeIdentityMat();
    m.translate(tx, ty, tz);
    n.transform = toAssetMat4(m);
    const int16_t idx = int16_t(h.nodes.size());
    h.nodes.push_back(std::move(n));
    return idx;
    };

  const int16_t root   = add("Root", -1, -7.38f, 0.f, 5.79f);
  const int16_t hips   = add("Hips", root, 0.f, 106.92f, -5.15f);
  const int16_t s1     = add("Spine1", hips, 0.f, 5.63f, 0.f);
  const int16_t s2     = add("Spine2", s1, 0.f, 7.78f, 0.f);
  const int16_t chest  = add("Chest", s2, 0.f, 7.97f, 0.f);
  const int16_t neck1  = add("Neck1", chest, 0.f, 28.36f, 0.f);
  add("Neck2", neck1, 0.f, 8.39f, 0.f);
  const int16_t head   = add("Head", neck1, 0.f, 15.54f, 0.f);
  add("HeadEnd", head, 0.f, 17.35f, 0.f);
  add("Jaw", head, 0.f, 3.25f, 0.f);
  add("LeftEye", head, -3.49f, 8.58f, 4.65f);
  add("RightEye", head, 3.49f, 8.58f, 4.65f);

  auto addArm = [&](const char* side, float sgn) {
    const int16_t sh = add((std::string(side) + "Shoulder").c_str(), chest, sgn * 5.f, 25.f, 0.f);
    const int16_t ar = add((std::string(side) + "Arm").c_str(), sh, sgn * 17.5f, 0.f, 0.f);
    const int16_t fa = add((std::string(side) + "ForeArm").c_str(), ar, sgn * 28.5f, 0.f, 0.f);
    const int16_t ha = add((std::string(side) + "Hand").c_str(), fa, sgn * 26.8f, 0.f, 0.f);

    const int16_t t1 = add((std::string(side) + "HandThumb1").c_str(), ha, sgn * 2.f, 0.f, 2.f);
    const int16_t t2 = add((std::string(side) + "HandThumb2").c_str(), t1, sgn * 4.f, 0.f, 0.f);
    const int16_t t3 = add((std::string(side) + "HandThumb3").c_str(), t2, sgn * 3.f, 0.f, 0.f);
    add((std::string(side) + "HandThumbEnd").c_str(), t3, sgn * 3.f, 0.f, 0.f);

    for(const char* fn : {"Index", "Middle", "Ring", "Pinky"}) {
      int16_t p = ha;
      for(int k = 1; k <= 4; ++k)
        p = add((std::string(side) + "Hand" + fn + std::to_string(k)).c_str(), p, sgn * 3.f, 0.f, 0.f);
      add((std::string(side) + "Hand" + fn + "End").c_str(), p, sgn * 2.f, 0.f, 0.f);
      }

    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ForeArmTwist" + std::to_string(k)).c_str(), fa, sgn * float(k) * 5.f, 0.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ArmTwist" + std::to_string(k)).c_str(), ar, sgn * float(k) * 5.f, 0.f, 0.f);
    };
  addArm("Left", -1.f);
  addArm("Right", 1.f);

  auto addLeg = [&](const char* side, float sgn) {
    const int16_t lg = add((std::string(side) + "Leg").c_str(), hips, sgn * 11.2f, -8.9f, 0.f);
    const int16_t sh = add((std::string(side) + "Shin").c_str(), lg, 0.f, -46.5f, 0.f);
    const int16_t ft = add((std::string(side) + "Foot").c_str(), sh, 0.f, -45.1f, 0.f);
    const int16_t tb = add((std::string(side) + "ToeBase").c_str(), ft, 0.f, -5.4f, 13.4f);
    add((std::string(side) + "ToeEnd").c_str(), tb, 0.f, 0.f, 7.0f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ShinTwist" + std::to_string(k)).c_str(), sh, 0.f, -float(k) * 9.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "LegTwist" + std::to_string(k)).c_str(), lg, 0.f, -float(k) * 9.f, 0.f);
    };
  addLeg("Left", -1.f);
  addLeg("Right", 1.f);

  require(h.nodes.size() == 110, "synthetic X-SOMA hierarchy has exact 110 nodes");
  return h;
  }

void testCorruptFiles(const std::filesystem::path& tmpDir) {
  MotionMatchBank bank;
  require(!bank.load(tmpDir / "_does_not_exist_.parkourclips"), "missing file returns false");

  const auto badMagic = tmpDir / "_bad_magic.parkourclips";
  {
    std::ofstream f(badMagic, std::ios::binary);
    f << "{\"format\":\"locomatch.v1\",\"meta_magic\":12345,\"byte_order\":\"little\","
         "\"offset_origin\":\"first byte after JSON header newline\",\"data_nbytes\":0,\"tensors\":[]}\n";
  }
  require(!bank.load(badMagic), "bad magic rejected cleanly");
  std::filesystem::remove(badMagic);

  const auto truncated = tmpDir / "_truncated.parkourclips";
  {
    std::ofstream f(truncated, std::ios::binary);
    f << "{\"format\":\"locomatch.v1\",\"meta_magic\":1280136241,\"byte_order\":\"little\","
         "\"offset_origin\":\"first byte after JSON header newline\",\"data_nbytes\":100,\"tensors\":[]}\n";
  }
  require(!bank.load(truncated), "truncated payload rejected cleanly");
  std::filesystem::remove(truncated);
  std::printf("PASS: corrupt_file_rejection\n");
  }

void writeSyntheticLargeBank(const std::filesystem::path& outPath, size_t numFrames) {
  constexpr size_t J = 65;
  constexpr size_t D = MotionMatchBank::FeatDim;
  constexpr size_t B = (10240 + MotionMatchBank::BlockSize - 1) / MotionMatchBank::BlockSize;
  (void)B;
  const size_t numBlocks = (numFrames + MotionMatchBank::BlockSize - 1) / MotionMatchBank::BlockSize;

  static const char* kBones[J] = {
    "Hips", "Spine1", "Spine2", "Chest", "Neck1", "Neck2", "Head", "HeadEnd", "Jaw",
    "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
    "LeftHandThumb1", "LeftHandThumb2", "LeftHandThumb3",
    "LeftHandIndex1", "LeftHandIndex2", "LeftHandIndex3", "LeftHandIndex4",
    "LeftHandMiddle1", "LeftHandMiddle2", "LeftHandMiddle3", "LeftHandMiddle4",
    "LeftHandRing1", "LeftHandRing2", "LeftHandRing3", "LeftHandRing4",
    "LeftHandPinky1", "LeftHandPinky2", "LeftHandPinky3", "LeftHandPinky4",
    "RightShoulder", "RightArm", "RightForeArm", "RightHand",
    "RightHandThumb1", "RightHandThumb2", "RightHandThumb3",
    "RightHandIndex1", "RightHandIndex2", "RightHandIndex3", "RightHandIndex4",
    "RightHandMiddle1", "RightHandMiddle2", "RightHandMiddle3", "RightHandMiddle4",
    "RightHandRing1", "RightHandRing2", "RightHandRing3", "RightHandRing4",
    "RightHandPinky1", "RightHandPinky2", "RightHandPinky3", "RightHandPinky4",
    "LeftLeg", "LeftShin", "LeftFoot", "LeftToeBase", "LeftToeEnd",
    "RightLeg", "RightShin", "RightFoot", "RightToeBase", "RightToeEnd",
  };

  std::vector<float> metaFps = {60.f};
  std::vector<float> clipRanges = {0.f, float(numFrames)};
  std::vector<float> clipFlags  = {float(MotionMatchBank::Loop | MotionMatchBank::Walk)};
  std::vector<float> rd(numFrames * 4, 0.f);
  std::vector<float> hips(numFrames * 3, 0.f);
  std::vector<float> quats(numFrames * J * 4, 0.f);
  std::vector<float> contacts(numFrames * 4, 0.f);
  std::vector<float> feats(numFrames * D, 0.f);
  std::vector<float> fmean(D, 0.f);
  std::vector<float> fstd(D, 1.f);
  std::vector<float> bmin(numBlocks * D, std::numeric_limits<float>::max());
  std::vector<float> bmax(numBlocks * D, std::numeric_limits<float>::lowest());

  for(size_t f = 0; f < numFrames; ++f) {
    const float phase = float(f) * 0.1f;
    rd[f * 4 + 2] = 2.4f;
    hips[f * 3 + 1] = 100.f;
    for(size_t j = 0; j < J; ++j)
      quats[(f * J + j) * 4 + 0] = 1.f;
    contacts[f * 4 + 0] = (std::sin(phase) >= 0.f) ? 1.f : 0.f;
    contacts[f * 4 + 2] = (std::sin(phase) < 0.f) ? 1.f : 0.f;
    for(size_t d = 0; d < D; ++d) {
      const float v = std::sin(phase + float(d) * 0.25f);
      feats[f * D + d] = v;
      const size_t b = f / MotionMatchBank::BlockSize;
      bmin[b * D + d] = std::min(bmin[b * D + d], v);
      bmax[b * D + d] = std::max(bmax[b * D + d], v);
      }
    }

  struct TSpec { const char* name; std::vector<size_t> shape; const std::vector<float>* data; };
  const std::vector<TSpec> specs = {
    {"meta_fps", {1}, &metaFps},
    {"clip_ranges", {1, 2}, &clipRanges},
    {"clip_flags", {1}, &clipFlags},
    {"root_delta", {numFrames, 4}, &rd},
    {"hips_local_pos", {numFrames, 3}, &hips},
    {"joint_quats", {numFrames, J, 4}, &quats},
    {"foot_contacts", {numFrames, 4}, &contacts},
    {"features", {numFrames, D}, &feats},
    {"feat_mean", {D}, &fmean},
    {"feat_std", {D}, &fstd},
    {"block_min", {numBlocks, D}, &bmin},
    {"block_max", {numBlocks, D}, &bmax},
  };

  size_t offset = 0;
  std::string hdr = "{\"format\":\"locomatch.v1\",\"meta_magic\":1280136241,\"fps\":60.0,"
                    "\"num_clips\":1,\"num_frames\":" + std::to_string(numFrames) +
                    ",\"num_joints\":65,\"block_size\":16,\"bone_names\":[";
  for(size_t j = 0; j < J; ++j) {
    if(j > 0) hdr += ",";
    hdr += std::string("\"") + kBones[j] + "\"";
    }
  hdr += "],\"clip_names\":[\"stress_walk\"],\"byte_order\":\"little\","
         "\"offset_origin\":\"first byte after JSON header newline\",\"tensors\":[";
  for(size_t i = 0; i < specs.size(); ++i) {
    if(i > 0) hdr += ",";
    const size_t nbytes = specs[i].data->size() * sizeof(float);
    hdr += "{\"name\":\"" + std::string(specs[i].name) + "\",\"dtype\":\"float32\",\"shape\":[";
    for(size_t s = 0; s < specs[i].shape.size(); ++s) {
      if(s > 0) hdr += ",";
      hdr += std::to_string(specs[i].shape[s]);
      }
    hdr += "],\"offset\":" + std::to_string(offset) + ",\"nbytes\":" + std::to_string(nbytes) + "}";
    offset += nbytes;
    }
  hdr += "],\"data_nbytes\":" + std::to_string(offset) + "}\n";

  std::ofstream out(outPath, std::ios::binary);
  out.write(hdr.data(), std::streamsize(hdr.size()));
  for(const auto& sp : specs)
    out.write(reinterpret_cast<const char*>(sp.data->data()), std::streamsize(sp.data->size() * sizeof(float)));
  }

void runSuiteOnBank(const std::filesystem::path& dbPath, const char* label, bool isFixture) {
  MotionMatchBank bank;
  require(bank.load(dbPath), "load locomatch.v1 DB");
  require(bank.isLoaded(), "bank.isLoaded()");
  require(std::abs(bank.fps() - 60.f) < 0.01f, "fps == 60");
  require(bank.jointCount() >= MotionMatchBank::MinJoints, "jointCount >= 60");
  require(bank.clipCount() >= 1, "clipCount >= 1");
  require(bank.frameCount() >= 10, "frameCount >= 10");

  const asset::ModelHierarchy hier = buildXSomaHierarchy();
  const Skeleton skel(hier, nullptr, "HUM_RIG_SOMA.MDH");
  require(skel.skeletonProfile().isHumanoid(), "X-SOMA skeleton recognized as humanoid");

  // Too-small skeleton must fail bindSkeleton cleanly.
  asset::ModelHierarchy tinyHier;
  {
    asset::ModelHierarchyNode n;
    n.name = "Hips";
    n.parent_index = -1;
    n.transform = toAssetMat4(makeIdentityMat());
    tinyHier.nodes.push_back(n);
  }
  const Skeleton tinySkel(tinyHier, nullptr, "TINY");
  MotionMatchBank::SkeletonMap tinyMap;
  require(!bank.bindSkeleton(tinySkel, tinyMap), "skeleton with < 60 matching joints fails bindSkeleton");

  MotionMatcher matcher;
  require(matcher.bind(&bank, skel), "MotionMatcher binds to 110-node X-SOMA skeleton");
  require(matcher.isBound(), "matcher.isBound()");

  // Idle query
  {
    MotionMatchQuery q;
    q.desiredVelCmS = {0.f, 0.f};
    const auto r = matcher.step(1.f / 60.f, q, true);
    require(r.valid, "idle query valid");
    if(isFixture)
      require((bank.clip(size_t(r.clipIndex)).flags & MotionMatchBank::Idle) != 0u, "idle query selects Idle clip");
  }

  // Walk query
  {
    matcher.reset();
    MotionMatchQuery q;
    q.futurePosCm = {Tempest::Vec2(0.f, 29.f), Tempest::Vec2(0.f, 58.f), Tempest::Vec2(0.f, 87.f)};
    q.futureDir   = {Tempest::Vec2(0.f, 1.f), Tempest::Vec2(0.f, 1.f), Tempest::Vec2(0.f, 1.f)};
    q.desiredVelCmS = {0.f, 145.f};
    const auto r = matcher.step(1.f / 60.f, q, true);
    require(r.valid && r.rootDeltaCm.z > 0.f, "walk query produces forward root delta");
    if(isFixture)
      require((bank.clip(size_t(r.clipIndex)).flags & MotionMatchBank::Walk) != 0u, "walk query selects Walk clip");
  }

  // Run query
  {
    matcher.reset();
    MotionMatchQuery q;
    q.futurePosCm = {Tempest::Vec2(0.f, 84.f), Tempest::Vec2(0.f, 168.f), Tempest::Vec2(0.f, 252.f)};
    q.futureDir   = {Tempest::Vec2(0.f, 1.f), Tempest::Vec2(0.f, 1.f), Tempest::Vec2(0.f, 1.f)};
    q.desiredVelCmS = {0.f, 420.f};
    const auto r = matcher.step(1.f / 60.f, q, true);
    require(r.valid && r.rootDeltaCm.z > 3.f, "run query produces fast forward root delta");
    if(isFixture)
      require((bank.clip(size_t(r.clipIndex)).flags & MotionMatchBank::Run) != 0u, "run query selects Run clip");
  }

  // Turn left 90° and right 180° queries
  {
    matcher.reset();
    MotionMatchQuery q;
    q.requiredAnyFlags = MotionMatchBank::Turn;
    q.futureDir = {Tempest::Vec2(-0.5f, 0.866f), Tempest::Vec2(-0.866f, 0.5f), Tempest::Vec2(-1.f, 0.f)};
    q.desiredYawRateRadS = -2.6f;
    const auto r = matcher.step(1.f / 60.f, q, true);
    require(r.valid && (bank.clip(size_t(r.clipIndex)).flags & MotionMatchBank::Turn) != 0u, "turn left selects Turn clip");
    require(r.rootYawDeltaRad < 0.f, "left turn has negative yaw delta");

    matcher.reset();
    q.futureDir = {Tempest::Vec2(0.707f, 0.707f), Tempest::Vec2(1.f, 0.f), Tempest::Vec2(0.f, -1.f)};
    q.desiredYawRateRadS = 3.8f;
    const auto r2 = matcher.step(1.f / 60.f, q, true);
    require(r2.valid && (bank.clip(size_t(r2.clipIndex)).flags & MotionMatchBank::Turn) != 0u, "turn right 180 selects Turn clip");
    require(r2.rootYawDeltaRad > 0.f, "right turn has positive yaw delta");
  }

  // Stop query
  {
    matcher.reset();
    MotionMatchQuery q;
    q.requiredAnyFlags = MotionMatchBank::Stop;
    q.desiredVelCmS = {0.f, 20.f};
    const auto r = matcher.step(1.f / 60.f, q, true);
    require(r.valid && (bank.clip(size_t(r.clipIndex)).flags & MotionMatchBank::Stop) != 0u, "stop query selects Stop clip");
  }

  // Strafe left & right queries
  {
    matcher.reset();
    MotionMatchQuery q;
    q.requiredAnyFlags = MotionMatchBank::Strafe;
    q.futurePosCm = {Tempest::Vec2(-25.f, 0.f), Tempest::Vec2(-50.f, 0.f), Tempest::Vec2(-75.f, 0.f)};
    q.futureDir   = {Tempest::Vec2(0.f, 1.f), Tempest::Vec2(0.f, 1.f), Tempest::Vec2(0.f, 1.f)};
    q.desiredVelCmS = {-125.f, 0.f};
    const auto rl = matcher.step(1.f / 60.f, q, true);
    require(rl.valid && (bank.clip(size_t(rl.clipIndex)).flags & MotionMatchBank::Strafe) != 0u, "strafe left selects Strafe");
    require(rl.rootDeltaCm.x < 0.f, "strafe left moves -X");

    matcher.reset();
    q.futurePosCm = {Tempest::Vec2(25.f, 0.f), Tempest::Vec2(50.f, 0.f), Tempest::Vec2(75.f, 0.f)};
    q.desiredVelCmS = {125.f, 0.f};
    const auto rr = matcher.step(1.f / 60.f, q, true);
    require(rr.valid && (bank.clip(size_t(rr.clipIndex)).flags & MotionMatchBank::Strafe) != 0u, "strafe right selects Strafe");
    require(rr.rootDeltaCm.x > 0.f, "strafe right moves +X");
  }

  // Recover clips & Step 3 hasHandoffOverride
  {
    const auto recClips = matcher.findRecoverClips();
    require(!recClips.empty(), "Recover clips present");
    matcher.reset();
    MotionMatchQuery q;
    q.hasHandoffOverride  = true;
    q.requiredAnyFlags    = MotionMatchBank::Recover;
    q.forbiddenFlags      = MotionMatchBank::Traversal;
    q.handoffPelvisVelCmS = {0.f, 10.f};
    q.handoffFootPosCm    = {Tempest::Vec3(-11.f, -52.f, 0.f), Tempest::Vec3(11.f, -52.f, 0.f)};
    q.handoffFootVelCmS   = {Tempest::Vec3(0.f, 0.f, 0.f), Tempest::Vec3(0.f, 0.f, 0.f)};
    const auto r = matcher.step(1.f / 60.f, q, true);
    require(r.valid && (bank.clip(size_t(r.clipIndex)).flags & MotionMatchBank::Recover) != 0u,
            "handoff override selects Recover clip");
  }

  // Pose sampling + mkMatrix validity + Step 2 sampleClipAt
  {
    std::vector<asset::AnimationSample> samples(skel.nodes.size());
    matcher.samplePose(samples.data(), samples.size());
    for(size_t b = 0; b < samples.size(); ++b) {
      const auto& q = samples[b].rotation;
      const float n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
      require(std::isfinite(n) && std::abs(n - 1.f) < 1.e-3f, "samplePose unit quaternion");
      const auto m = mkMatrix(samples[b]);
      for(int c = 0; c < 4; ++c)
        for(int r = 0; r < 4; ++r)
          require(std::isfinite(m.at(c, r)), "mkMatrix finite");
      }

    if(isFixture) {
      const int32_t vaultIdx = matcher.findClipByName("T_VAULT_L");
      require(vaultIdx >= 0, "findClipByName(T_VAULT_L) found");
      std::vector<asset::AnimationSample> sA(skel.nodes.size()), sB(skel.nodes.size());
      require(matcher.sampleClipAt(vaultIdx, 0.25f, sA.data(), sA.size()), "sampleClipAt u=0.25");
      require(matcher.sampleClipAt(vaultIdx, 0.26f, sB.data(), sB.size()), "sampleClipAt u=0.26");
      const float dh = std::abs(sA[1].position.y - sB[1].position.y);
      require(dh < 5.f, "sampleClipAt continuous across nearby u");
      }
  }

  // Foot contacts toggle during locomotion stepping
  {
    matcher.reset();
    MotionMatchQuery q;
    q.futurePosCm = {Tempest::Vec2(0.f, 29.f), Tempest::Vec2(0.f, 58.f), Tempest::Vec2(0.f, 87.f)};
    q.desiredVelCmS = {0.f, 145.f};
    bool sawL = false, sawR = false, sawLift = false;
    for(int t = 0; t < 60; ++t) {
      const auto r = matcher.step(1.f / 60.f, q, false);
      require(r.valid, "locomotion step valid");
      const auto fc = matcher.currentFootContacts();
      if(fc.leftHeel || fc.leftToe) sawL = true;
      if(fc.rightHeel || fc.rightToe) sawR = true;
      if(!fc.leftHeel || !fc.rightHeel) sawLift = true;
      }
    require(sawL && sawR && sawLift, "foot contact tags extracted and active during locomotion");
  }

  // 1000-query CPU latency benchmark (< 0.1 ms = < 100 us median)
  {
    std::vector<double> timesUs;
    timesUs.reserve(1000);
    MotionMatchQuery q;
    q.futurePosCm = {Tempest::Vec2(0.f, 35.f), Tempest::Vec2(5.f, 70.f), Tempest::Vec2(15.f, 105.f)};
    q.futureDir   = {Tempest::Vec2(0.05f, 0.998f), Tempest::Vec2(0.15f, 0.988f), Tempest::Vec2(0.25f, 0.968f)};
    q.desiredVelCmS = {0.f, 180.f};

    for(int w = 0; w < 20; ++w)
      matcher.step(1.f / 60.f, q, true);

    for(int it = 0; it < 1000; ++it) {
      q.desiredVelCmS.x = float((it % 5) - 2) * 30.f;
      q.desiredVelCmS.y = 120.f + float(it % 7) * 40.f;
      const auto r = matcher.step(1.f / 60.f, q, true);
      timesUs.push_back(r.lastQueryUs);
      }
    std::sort(timesUs.begin(), timesUs.end());
    const double medianUs = timesUs[timesUs.size() / 2];
    const double p95Us    = timesUs[(timesUs.size() * 95) / 100];
    std::printf("PASS: %s (clips=%zu, frames=%zu, joints=%zu, median=%.2f us, p95=%.2f us)\n",
                label, bank.clipCount(), bank.frameCount(), bank.jointCount(), medianUs, p95Us);
    require(medianUs < 100.0, "1000-query median CPU latency < 100 us (< 0.1 ms)");
  }
  }

void testLargeScale10kLatency(const std::filesystem::path& tmpDir) {
  const auto largePath = tmpDir / "_scale10k.parkourclips";
  writeSyntheticLargeBank(largePath, 10240);

  MotionMatchBank bank;
  require(bank.load(largePath), "load 10,240-frame scale bank");
  const Skeleton skel(buildXSomaHierarchy(), nullptr, "HUM_RIG_SOMA.MDH");
  MotionMatcher matcher;
  require(matcher.bind(&bank, skel), "bind 10,240-frame scale bank");

  MotionMatchQuery q;
  q.desiredVelCmS = {0.f, 150.f};
  for(int w = 0; w < 20; ++w)
    matcher.step(1.f / 60.f, q, true);

  std::vector<double> timesUs;
  timesUs.reserve(1000);
  for(int it = 0; it < 1000; ++it) {
    q.futurePosCm[0].x = std::sin(float(it) * 0.1f) * 20.f;
    q.futurePosCm[2].y = 80.f + float(it % 10) * 5.f;
    const auto r = matcher.step(1.f / 60.f, q, true);
    timesUs.push_back(r.lastQueryUs);
    }
  std::sort(timesUs.begin(), timesUs.end());
  const double medianUs = timesUs[timesUs.size() / 2];
  const double p95Us    = timesUs[(timesUs.size() * 95) / 100];
  std::filesystem::remove(largePath);

  std::printf("PASS: scale_10240_frames (median=%.2f us, p95=%.2f us)\n", medianUs, p95Us);
  require(medianUs < 100.0, "10,240-frame median CPU latency < 100 us (< 0.1 ms)");
  }

asset::ModelHierarchy buildSyntheticHumansHierarchy() {
  asset::ModelHierarchy h;
  auto add = [&](const char* name, int16_t parent, float tx, float ty, float tz) -> int16_t {
    asset::ModelHierarchyNode n;
    n.name         = name;
    n.parent_index = parent;
    Tempest::Matrix4x4 m = makeIdentityMat();
    m.translate(tx, ty, tz);
    n.transform = toAssetMat4(m);
    const int16_t idx = int16_t(h.nodes.size());
    h.nodes.push_back(std::move(n));
    return idx;
    };

  const int16_t root  = add("BIP01", -1, 0.f, 0.f, 0.f);
  const int16_t pelv  = add("BIP01 PELVIS", root, 0.f, 100.f, 0.f);
  const int16_t sp0   = add("BIP01 SPINE", pelv, 0.f, 10.f, 0.f);
  const int16_t sp1   = add("BIP01 SPINE1", sp0, 0.f, 10.f, 0.f);
  const int16_t sp2   = add("BIP01 SPINE2", sp1, 0.f, 12.f, 0.f);
  const int16_t neck  = add("BIP01 NECK", sp2, 0.f, 24.f, 0.f);
  add("BIP01 HEAD", neck, 0.f, 15.f, 0.f);

  auto addSideArm = [&](char side, float sgn) {
    const std::string pfx = std::string("BIP01 ") + side + " ";
    const int16_t cl = add((pfx + "CLAVICLE").c_str(), sp2, sgn * 5.f, 22.f, 0.f);
    const int16_t ua = add((pfx + "UPPERARM").c_str(), cl, sgn * 16.f, 0.f, 0.f);
    const int16_t fa = add((pfx + "FOREARM").c_str(), ua, sgn * 28.f, 0.f, 0.f);
    const int16_t ha = add((pfx + "HAND").c_str(), fa, sgn * 26.f, 0.f, 0.f);
    add((pfx + "FINGER0").c_str(), ha, sgn * 6.f, 0.f, 0.f);
    };
  addSideArm('L', -1.f);
  addSideArm('R',  1.f);

  auto addSideLeg = [&](char side, float sgn) {
    const std::string pfx = std::string("BIP01 ") + side + " ";
    const int16_t th = add((pfx + "THIGH").c_str(), pelv, sgn * 11.f, -8.f, 0.f);
    const int16_t cf = add((pfx + "CALF").c_str(), th, 0.f, -46.f, 0.f);
    const int16_t ft = add((pfx + "FOOT").c_str(), cf, 0.f, -45.f, 0.f);
    add((pfx + "TOE0").c_str(), ft, 0.f, -4.f, 13.f);
    };
  addSideLeg('L', -1.f);
  addSideLeg('R',  1.f);

  add("ZS_RIGHTHAND", size_t(12) < h.nodes.size() ? int16_t(14) : int16_t(0), 0.f, -2.f, 0.f);
  return h;
  }

RenderRigSpec buildSyntheticXSomaRigSpec() {
  RenderRigSpec spec;
  spec.name       = "HUM_RIG_SOMA";
  spec.skeleton   = "HUM_RIG_SOMA.MDH";
  spec.source     = "HUMANS.MDH";
  spec.rootBone   = "Hips";
  spec.rootSource = "BIP01 PELVIS";
  spec.rootKnees  = true;

  auto map = [&](const char* rigBone, const char* srcBone) {
    RenderRigSpec::Bone b;
    b.name   = rigBone;
    b.source = srcBone;
    b.align  = IkMath::Quat{1.f, 0.f, 0.f, 0.f};
    spec.bones.push_back(std::move(b));
    };
  map("Hips",         "BIP01 PELVIS");
  map("Spine1",       "BIP01 SPINE");
  map("Spine2",       "BIP01 SPINE1");
  map("Chest",        "BIP01 SPINE2");
  map("Neck1",        "BIP01 NECK");
  map("Head",         "BIP01 HEAD");
  map("LeftShoulder", "BIP01 L CLAVICLE");
  map("LeftArm",      "BIP01 L UPPERARM");
  map("LeftForeArm",  "BIP01 L FOREARM");
  map("LeftHand",     "BIP01 L HAND");
  map("RightShoulder","BIP01 R CLAVICLE");
  map("RightArm",     "BIP01 R UPPERARM");
  map("RightForeArm", "BIP01 R FOREARM");
  map("RightHand",    "BIP01 R HAND");
  map("LeftLeg",      "BIP01 L THIGH");
  map("LeftShin",     "BIP01 L CALF");
  map("LeftFoot",     "BIP01 L FOOT");
  map("LeftToeBase",  "BIP01 L TOE0");
  map("RightLeg",     "BIP01 R THIGH");
  map("RightShin",    "BIP01 R CALF");
  map("RightFoot",    "BIP01 R FOOT");
  map("RightToeBase", "BIP01 R TOE0");

  auto addTwist = [&](const char* twBone, const char* ofBone, const char* againstBone,
                      const char* axisBone, float share) {
    RenderRigSpec::Twist t;
    t.bone    = twBone;
    t.of      = ofBone;
    t.against = againstBone;
    t.axis    = axisBone;
    t.share   = share;
    spec.twists.push_back(std::move(t));
    };
  addTwist("LeftForeArmTwist1",  "LeftHand",  "LeftForeArm",  "LeftHand",  0.25f);
  addTwist("LeftForeArmTwist2",  "LeftHand",  "LeftForeArm",  "LeftHand",  0.50f);
  addTwist("RightForeArmTwist1", "RightHand", "RightForeArm", "RightHand", 0.25f);
  return spec;
  }

void testFootIkOver64Bones() {
  const auto xh = buildXSomaHierarchy();
  const Skeleton skel(xh, nullptr, "HUM_RIG_SOMA.MDH");
  FootIk ik;
  ik.setSkeleton(&skel);
  require(ik.isValid(), "FootIk binds 110-node X-SOMA skeleton");
  require(ik.legAncestorMask() == 0ull, "64-bit legAncestorMask remains 0 when bone count > 64");

  const auto mask128 = ik.legAncestorMask128();
  require((mask128[0] != 0ull) && (mask128[1] != 0ull), "128-bit legAncestorMask spans both words on 110-node X-SOMA");
  const size_t lFoot = skel.findRole(BoneRole::LeftFoot);
  const size_t rFoot = skel.findRole(BoneRole::RightFoot);
  const size_t head  = skel.findRole(BoneRole::Head);
  require(lFoot >= 64 && rFoot >= 64, "X-SOMA feet live above bone index 64");
  require(ik.hasLegAncestor(lFoot) && ik.hasLegAncestor(rFoot), "hasLegAncestor true for high-index X-SOMA feet");
  require(!ik.hasLegAncestor(head), "hasLegAncestor false for Head");

  std::vector<Tempest::Matrix4x4> tr = skel.tr;
  ik.capture(tr.data(), tr.size());
  FootIk::Input in;
  in.enable = true;
  in.floorY = 0.f;
  in.dt     = 16;
  in.ground[0].hasCol = true;
  in.ground[0].y      = 0.f;
  in.ground[0].contactHint = 1.0f;
  in.ground[1].hasCol = true;
  in.ground[1].y      = 0.f;
  in.ground[1].contactHint = 0.0f;
  ik.update(in);
  ik.apply(tr.data(), tr.size(), 0.f);
  std::printf("PASS: footik_110_bones\n");
  }

void testRenderRigTwistsAndXsomaPose(const std::filesystem::path& fixtureDb) {
  const auto xh = buildXSomaHierarchy();
  const auto hh = buildSyntheticHumansHierarchy();
  const Skeleton xsomaSkel(xh, nullptr, "HUM_RIG_SOMA.MDH");
  const Skeleton humansSkel(hh, nullptr, "HUMANS.MDH");
  const auto spec = buildSyntheticXSomaRigSpec();
  auto rig = RenderRig::build(spec, xh, hh);
  require(rig != nullptr, "synthetic X-SOMA RenderRig builds");
  require(rig->fits(humansSkel), "RenderRig fits HUMANS skeleton");

  MotionMatchBank bank;
  require(bank.load(fixtureDb), "load fixture bank for XsomaPose");
  MotionMatcher matcher;
  require(matcher.bind(&bank, rig->skeleton()), "bind MotionMatcher to RenderRig skeleton");

  XsomaPose xp;
  xp.bind(rig.get(), &humansSkel);
  require(xp.isBound(), "XsomaPose bound");

  Tempest::Matrix4x4 worldPos = makeIdentityMat();
  worldPos.translate(1000.f, 50.f, -400.f);

  std::vector<Tempest::Matrix4x4> prevPal(rig->bones(), makeIdentityMat());
  for(size_t i = 0; i < prevPal.size(); ++i)
    prevPal[i] = worldPos * rig->skeleton().tr[i];

  xp.beginFromWorldPalette(worldPos, prevPal.data(), prevPal.size(), 1000);
  require(xp.isActive(), "XsomaPose enters active on 2B->2A transition");

  MotionMatchQuery q;
  q.desiredVelCmS = {0.f, 150.f};
  for(int step = 0; step < 8; ++step) {
    const uint64_t tick = uint64_t(1000 + (step + 1) * 16);
    const auto res = matcher.step(0.016f, q, step == 0);
    xp.evaluateMotionMatch(matcher, res, tick, worldPos);
    FootIk::Input fin;
    fin.enable = true;
    fin.floorY = worldPos.at(3, 1);
    fin.dt     = 16;
    fin.ground[0].hasCol = fin.ground[1].hasCol = true;
    fin.ground[0].y = fin.ground[1].y = fin.floorY;
    xp.prepareFootIkCapture();
    xp.updateFootIk(fin, true);
    xp.flushSkeleton();
    }

  require(xp.syncShadowBasePose(), "syncShadowBasePose succeeds");
  const size_t srcPelvis = humansSkel.findNode("BIP01 PELVIS");
  const size_t rigHips   = rig->skeleton().findNode("Hips");
  require(srcPelvis < xp.shadowBoneCount() && rigHips < xp.boneCount(), "pelvis & hips indices valid");
  std::vector<Tempest::Matrix4x4> roundtripPal(rig->bones(), makeIdentityMat());
  require(rig->solve(xp.shadowTransform(), xp.shadowBoneCount(), roundtripPal.data()),
          "RenderRig::solve roundtrips synced HUMANS shadow pose");
  const auto rtHipsPos = IkMath::position(roundtripPal[rigHips]);
  const auto rgHipsPos = IkMath::position(xp.bone(rigHips));
  require((rtHipsPos - rgHipsPos).length() < 0.05f, "roundtrip HUMANS->RenderRig Hips matches X-SOMA Hips position");

  // LivePD physical delta roundtrip onto Chest
  const size_t srcChest = humansSkel.findNode("BIP01 SPINE2");
  const size_t rigChest = rig->skeleton().findNode("Chest");
  std::vector<Tempest::Matrix4x4> srcPhys(xp.shadowTransform(), xp.shadowTransform() + xp.shadowBoneCount());
  Tempest::Matrix4x4 deltaRot = makeIdentityMat();
  deltaRot.rotateOX(20.f);
  for(int c = 0; c < 3; ++c)
    for(int r = 0; r < 3; ++r) {
      float acc = 0.f;
      for(int k = 0; k < 3; ++k)
        acc += deltaRot.at(k, r) * srcPhys[srcChest].at(c, k);
      srcPhys[srcChest].set(c, r, acc);
      }
  require(xp.applyPhysicalDelta(srcPhys.data(), srcPhys.size()), "LivePD physical delta applied to XsomaPose");
  require(xp.hasPhysicalDelta(), "physicalDelta active");

  std::vector<Tempest::Matrix4x4> layer6Pal(rig->bones(), makeIdentityMat());
  require(xp.fillRenderPalette(layer6Pal.data(), layer6Pal.size(), xp.reachHands()), "fillRenderPalette succeeds");
  // Check twist & chest rotation differ cleanly after physical pitch delta
  const auto chestDot = IkMath::dot(
    IkMath::normalize(Tempest::Vec3(layer6Pal[rigChest].at(1, 0), layer6Pal[rigChest].at(1, 1), layer6Pal[rigChest].at(1, 2))),
    IkMath::normalize(Tempest::Vec3(xp.bone(rigChest).at(1, 0), xp.bone(rigChest).at(1, 1), xp.bone(rigChest).at(1, 2))));
  require(chestDot < 0.98f, "LivePD chest delta rotated X-SOMA Chest in Layer 6 palette");

  for(const auto& m : layer6Pal) {
    const float* d = m.data();
    for(int k = 0; k < 16; ++k)
      require(std::isfinite(d[k]), "Layer 6 palette finite");
    }

  // Test 2A -> 2B inertialized return blend
  xp.beginReturnToLayer2B(1200, false);
  require(!xp.isActive() && xp.isReturning(), "2A -> 2B starts return blend");
  std::vector<Tempest::Matrix4x4> target2B = prevPal;
  for(uint64_t t = 1200; t <= 1600; t += 16) {
    target2B = prevPal;
    xp.blendReturnPalette(worldPos, target2B.data(), target2B.size(), t);
    }
  require(!xp.isReturning(), "2A -> 2B return blend settles cleanly");
  std::printf("PASS: renderrig_twists_and_xsoma_pose\n");
  }

} // namespace

int main(int argc, char** argv) {
  require(argc >= 2, "usage: gothic-motionmatch-contract <fixture_db> [real_db]");
  const std::filesystem::path fixtureDb(argv[1]);
  const std::filesystem::path tmpDir = fixtureDb.parent_path();

  testCorruptFiles(tmpDir);
  testFootIkOver64Bones();
  testRenderRigTwistsAndXsomaPose(fixtureDb);
  runSuiteOnBank(fixtureDb, "fixture_db", true);
  testLargeScale10kLatency(tmpDir);

  if(argc >= 3) {
    const std::filesystem::path realDb(argv[2]);
    require(std::filesystem::exists(realDb), "real_db path exists");
    runSuiteOnBank(realDb, "real_locomatch_db", false);

    MotionMatchBank realBank;
    require(realBank.load(realDb), "reload real_db for directional query verification");
    const Skeleton xSkel(buildXSomaHierarchy(), nullptr, "HUM_RIG_SOMA.MDH");
    MotionMatcher m;
    require(m.bind(&realBank, xSkel), "bind real_db");

    auto checkQuery = [&](const char* what, const MotionMatchQuery& q, float minFwdCm, float maxFwdCm,
                          float minStrafeCm, int yawSign) {
      m.reset();
      for(int i = 0; i < 6; ++i)
        m.step(1.f / 60.f, q, i == 0);
      const auto r = m.step(1.f / 60.f, q, false);
      require(r.valid && r.clipIndex >= 0, what);
      const auto& cn = realBank.clip(size_t(r.clipIndex)).name;
      std::printf("  query[%s] -> clip=%s rd=(%.2f,%.2f,%.2f) yaw=%.4f\n",
                  what, cn.c_str(), r.rootDeltaCm.x, r.rootDeltaCm.y, r.rootDeltaCm.z, r.rootYawDeltaRad);
      require(r.rootDeltaCm.z >= minFwdCm && r.rootDeltaCm.z <= maxFwdCm, what);
      if(minStrafeCm > 0.f)
        require(std::abs(r.rootDeltaCm.x) >= minStrafeCm, what);
      if(yawSign < 0)
        require(r.rootYawDeltaRad <= 0.005f, what);
      if(yawSign > 0)
        require(r.rootYawDeltaRad >= -0.005f, what);
      };

    MotionMatchQuery qStand;
    qStand.requiredAnyFlags = MotionMatchBank::Idle;
    checkQuery("stand", qStand, -0.5f, 0.5f, 0.f, 0);

    MotionMatchQuery qWalk;
    qWalk.desiredVelCmS = {0.f, 150.f};
    qWalk.futurePosCm   = {Tempest::Vec2(0.f, 30.f), Tempest::Vec2(0.f, 60.f), Tempest::Vec2(0.f, 90.f)};
    qWalk.forbiddenFlags = MotionMatchBank::Recover | MotionMatchBank::Traversal | MotionMatchBank::Idle | MotionMatchBank::Run;
    checkQuery("walk_fwd", qWalk, 1.5f, 4.0f, 0.f, 0);

    MotionMatchQuery qRun;
    qRun.desiredVelCmS = {0.f, 355.f};
    qRun.futurePosCm   = {Tempest::Vec2(0.f, 71.f), Tempest::Vec2(0.f, 142.f), Tempest::Vec2(0.f, 213.f)};
    qRun.forbiddenFlags = MotionMatchBank::Recover | MotionMatchBank::Traversal | MotionMatchBank::Idle;
    checkQuery("run_fwd", qRun, 4.0f, 8.5f, 0.f, 0);

    MotionMatchQuery qStrL;
    qStrL.desiredVelCmS = {-135.f, 0.f};
    qStrL.futurePosCm   = {Tempest::Vec2(-27.f, 0.f), Tempest::Vec2(-54.f, 0.f), Tempest::Vec2(-81.f, 0.f)};
    qStrL.requiredAnyFlags = MotionMatchBank::Strafe;
    qStrL.forbiddenFlags   = MotionMatchBank::Recover | MotionMatchBank::Traversal | MotionMatchBank::Run;
    checkQuery("strafe_left", qStrL, -2.5f, 3.5f, 0.5f, 0);

    MotionMatchQuery qTurnR;
    qTurnR.desiredVelCmS = {0.f, 355.f};
    qTurnR.desiredYawRateRadS = 1.5f;
    qTurnR.futureDir = {Tempest::Vec2(std::sin(0.3f), std::cos(0.3f)),
                        Tempest::Vec2(std::sin(0.6f), std::cos(0.6f)),
                        Tempest::Vec2(std::sin(0.9f), std::cos(0.9f))};
    qTurnR.futurePosCm = {Tempest::Vec2(10.f, 68.f), Tempest::Vec2(40.f, 130.f), Tempest::Vec2(85.f, 180.f)};
    qTurnR.forbiddenFlags = MotionMatchBank::Recover | MotionMatchBank::Traversal | MotionMatchBank::Idle;
    checkQuery("turn_right", qTurnR, 2.0f, 9.0f, 0.f, 1);
    std::printf("PASS: real_locomatch_directional_queries\n");
    }
  return 0;
  }
