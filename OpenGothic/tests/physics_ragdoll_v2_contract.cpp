#include "asset/fromzenkit.h"
#include "graphics/mesh/hitzones.h"
#include "graphics/mesh/skeleton.h"
#include "physics/collisionworld.h"
#include "physics/dynamicworld.h"
#include "physics/ragdoll.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <zenkit/ModelHierarchy.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr float Pi = 3.14159265358979323846f;

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: [v2-stage1] %s\n", message);
  std::exit(EXIT_FAILURE);
  }

void near(float actual, float expected, float tolerance, const char* message) {
  if(std::isfinite(actual) && std::abs(actual - expected) <= tolerance)
    return;
  std::fprintf(stderr, "FAIL: [v2-stage1] %s: %.6g vs %.6g (+/- %.6g)\n",
               message, double(actual), double(expected), double(tolerance));
  std::exit(EXIT_FAILURE);
  }

struct V2Guard final {
  bool saved;
  explicit V2Guard(bool enable) : saved(Ragdoll::activeRagdollV2()) {
    Ragdoll::setActiveRagdollV2(enable);
    }
  ~V2Guard() {
    Ragdoll::setActiveRagdollV2(saved);
    }
  };

Tempest::Matrix4x4 at(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  return m;
  }

Tempest::Vec3 positionOf(const Tempest::Matrix4x4& m) {
  Tempest::Vec3 p;
  m.project(p);
  return p;
  }

struct BoneDef final {
  const char*   name;
  int16_t       parent;
  Tempest::Vec3 offset;
  };

zenkit::ModelHierarchy buildHierarchy(const BoneDef* bones, size_t count) {
  zenkit::ModelHierarchy source{};
  for(size_t i = 0; i < count; ++i) {
    zenkit::ModelHierarchyNode node;
    node.name         = bones[i].name;
    node.parent_index = bones[i].parent;
    const auto tr     = at(bones[i].offset.x, bones[i].offset.y, bones[i].offset.z);
    static_assert(sizeof(node.transform) == sizeof(tr));
    std::memcpy(&node.transform, &tr, sizeof(tr));
    source.nodes.push_back(node);
    }
  source.bbox.min = {-80, 0, -25};
  source.bbox.max = {80, 190, 25};
  source.collision_bbox = source.bbox;
  return source;
  }

// Full 24-part Gothic BIP01 hierarchy (including SPINE1, SPINE2, CLAVICLE, FINGER0, TOE0).
zenkit::ModelHierarchy fullGothicHumanHierarchy() {
  static const BoneDef bones[] = {
    {"BIP01",            -1, {0,   0,  0}}, // 0
    {"BIP01 PELVIS",      0, {0,  95,  0}}, // 1
    {"BIP01 SPINE",       1, {0,  14,  0}}, // 2
    {"BIP01 SPINE1",      2, {0,  15,  0}}, // 3
    {"BIP01 SPINE2",      3, {0,  16,  0}}, // 4
    {"BIP01 NECK",        4, {0,  14,  0}}, // 5
    {"BIP01 HEAD",        5, {0,  12,  0}}, // 6
    {"BIP01 L CLAVICLE",  5, {8,  -4,  0}}, // 7 (Gothic hangs clavicle off NECK)
    {"BIP01 L UPPERARM",  7, {12, -2,  0}}, // 8
    {"BIP01 L FOREARM",   8, {26,  0,  0}}, // 9
    {"BIP01 L HAND",      9, {24,  0,  0}}, // 10
    {"BIP01 L FINGER0",  10, {10,  0,  0}}, // 11
    {"BIP01 R CLAVICLE",  5, {-8, -4,  0}}, // 12
    {"BIP01 R UPPERARM", 12, {-12,-2,  0}}, // 13
    {"BIP01 R FOREARM",  13, {-26, 0,  0}}, // 14
    {"BIP01 R HAND",     14, {-24, 0,  0}}, // 15
    {"BIP01 R FINGER0",  15, {-10, 0,  0}}, // 16
    {"BIP01 L THIGH",     1, {11, -7,  0}}, // 17
    {"BIP01 L CALF",     17, {0, -42,  0}}, // 18
    {"BIP01 L FOOT",     18, {0, -40,  0}}, // 19
    {"BIP01 L TOE0",     19, {0,  -4, 15}}, // 20
    {"BIP01 R THIGH",     1, {-11,-7,  0}}, // 21
    {"BIP01 R CALF",     21, {0, -42,  0}}, // 22
    {"BIP01 R FOOT",     22, {0, -40,  0}}, // 23
    {"BIP01 R TOE0",     23, {0,  -4, 15}}, // 24
    {"ZS_HELMET",         6, {0,  12,  0}}, // 25
    };
  return buildHierarchy(bones, std::size(bones));
  }

// Mixamo hierarchy with zero BIP01 strings and multi-joint fingers.
zenkit::ModelHierarchy mixamoHumanHierarchy() {
  static const BoneDef bones[] = {
    {"mixamorig:Root",           -1, {0,   0,  0}}, // 0
    {"mixamorig:Hips",            0, {0,  95,  0}}, // 1
    {"mixamorig:Spine",           1, {0,  14,  0}}, // 2
    {"mixamorig:Spine1",          2, {0,  15,  0}}, // 3
    {"mixamorig:Spine2",          3, {0,  16,  0}}, // 4
    {"mixamorig:Neck",            4, {0,  14,  0}}, // 5
    {"mixamorig:Head",            5, {0,  12,  0}}, // 6
    {"mixamorig:LeftShoulder",    4, {8,   4,  0}}, // 7
    {"mixamorig:LeftArm",         7, {12, -2,  0}}, // 8
    {"mixamorig:LeftForeArm",     8, {26,  0,  0}}, // 9
    {"mixamorig:LeftHand",        9, {24,  0,  0}}, // 10
    {"mixamorig:LeftHandIndex1", 10, {8,   0,  0}}, // 11
    {"mixamorig:LeftHandIndex2", 11, {5,   0,  0}}, // 12
    {"mixamorig:RightShoulder",   4, {-8,  4,  0}}, // 13
    {"mixamorig:RightArm",       13, {-12,-2,  0}}, // 14
    {"mixamorig:RightForeArm",   14, {-26, 0,  0}}, // 15
    {"mixamorig:RightHand",      15, {-24, 0,  0}}, // 16
    {"mixamorig:RightHandIndex1",16, {-8,  0,  0}}, // 17
    {"mixamorig:RightHandIndex2",17, {-5,  0,  0}}, // 18
    {"mixamorig:LeftUpLeg",       1, {11, -7,  0}}, // 19
    {"mixamorig:LeftLeg",        19, {0, -42,  0}}, // 20
    {"mixamorig:LeftFoot",       20, {0, -40,  0}}, // 21
    {"mixamorig:LeftToeBase",    21, {0,  -4, 15}}, // 22
    {"mixamorig:RightUpLeg",      1, {-11,-7,  0}}, // 23
    {"mixamorig:RightLeg",       23, {0, -42,  0}}, // 24
    {"mixamorig:RightFoot",      24, {0, -40,  0}}, // 25
    {"mixamorig:RightToeBase",   25, {0,  -4, 15}}, // 26
    };
  return buildHierarchy(bones, std::size(bones));
  }

// MPFB / UE game_engine hierarchy with zero BIP01 strings.
zenkit::ModelHierarchy mpfbHumanHierarchy() {
  static const BoneDef bones[] = {
    {"root",        -1, {0,   0,  0}}, // 0
    {"pelvis",       0, {0,  95,  0}}, // 1
    {"spine_01",     1, {0,  14,  0}}, // 2
    {"spine_02",     2, {0,  15,  0}}, // 3
    {"spine_03",     3, {0,  16,  0}}, // 4
    {"neck_01",      4, {0,  14,  0}}, // 5
    {"head",         5, {0,  12,  0}}, // 6
    {"clavicle_l",   4, {8,   4,  0}}, // 7
    {"upperarm_l",   7, {12, -2,  0}}, // 8
    {"lowerarm_l",   8, {26,  0,  0}}, // 9
    {"hand_l",       9, {24,  0,  0}}, // 10
    {"index_01_l",  10, {9,   0,  0}}, // 11
    {"clavicle_r",   4, {-8,  4,  0}}, // 12
    {"upperarm_r",  12, {-12,-2,  0}}, // 13
    {"lowerarm_r",  13, {-26, 0,  0}}, // 14
    {"hand_r",      14, {-24, 0,  0}}, // 15
    {"index_01_r",  15, {-9,  0,  0}}, // 16
    {"thigh_l",      1, {11, -7,  0}}, // 17
    {"calf_l",      17, {0, -42,  0}}, // 18
    {"foot_l",      18, {0, -40,  0}}, // 19
    {"ball_l",      19, {0,  -4, 15}}, // 20
    {"thigh_r",      1, {-11,-7,  0}}, // 21
    {"calf_r",      21, {0, -42,  0}}, // 22
    {"foot_r",      22, {0, -40,  0}}, // 23
    {"ball_r",      23, {0,  -4, 15}}, // 24
    };
  return buildHierarchy(bones, std::size(bones));
  }

auto addFlatFloor(CollisionWorld& world) {
  return world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(50.f, 0.5f, 50.f)),
                                at(0, -50, 0), 0.75f, DynamicWorld::C_Landscape);
  }

std::vector<Tempest::Matrix4x4> makeWorldPose(const Skeleton& sk, const Tempest::Matrix4x4& obj) {
  std::vector<Tempest::Matrix4x4> pose;
  pose.reserve(sk.tr.size());
  for(const auto& m : sk.tr)
    pose.push_back(obj * m);
  return pose;
  }

void checkAdjacentMassRatios(const Ragdoll& body, float maxAllowedRatio) {
  float sumMass = 0.f;
  for(size_t i = 0; i < body.partCount(); ++i) {
    const float m = body.partMassKg(i);
    require(std::isfinite(m) && m > 0.f, "every part must have positive finite mass");
    sumMass += m;
    const int parent = body.partParent(i);
    if(parent >= 0) {
      const float pm = body.partMassKg(size_t(parent));
      const float ratio = std::max(pm / m, m / pm);
      if(ratio > maxAllowedRatio) {
        std::fprintf(stderr, "FAIL: [v2-stage1] adjacent mass ratio %.3f > %.3f (part %zu vs parent %d)\n",
                     double(ratio), double(maxAllowedRatio), i, parent);
        std::exit(EXIT_FAILURE);
        }
      }
    }
  near(sumMass, body.mass(), 0.05f, "part masses must sum to total body mass");
  }

void testV2HumanoidMergedRigAndMassRatios() {
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  require(zones.isValid(), "full Gothic hierarchy must build valid hit zones");

  const auto obj = at(0, 10, 0);
  const auto pose = makeWorldPose(sk, obj);

  // Confirm v1 keeps all 24 parts.
  {
    V2Guard off(false);
    CollisionWorld world;
    auto v1 = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, {});
    require(v1 && v1->valid(), "v1 full human ragdoll must build");
    require(v1->partCount() == 24, "v1 human rig must retain 24 parts");
    }

  // Confirm v2 merges Clavicle, Spine1, Finger, Toe into a 17-part rig with <= 10:1 ratios.
  V2Guard on(true);
  CollisionWorld world;
  auto floor = addFlatFloor(world);
  auto v2 = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, {});
  require(v2 && v2->valid(), "v2 full human ragdoll must build");
  require(v2->partCount() == 17, "v2 human rig must have 17 physical parts (no clavicle/spine1/finger/toe bodies)");
  near(v2->mass(), 75.f, 0.01f, "v2 human mass must remain 75 kg");
  checkAdjacentMassRatios(*v2, 10.f);

  // Merged clavicles must be carried in poseIndices() so they ride on Chest, not Neck.
  const size_t lClav = sk.findRole(BoneRole::LeftClavicle);
  const size_t rClav = sk.findRole(BoneRole::RightClavicle);
  const auto& pIdx = v2->poseIndices();
  require(std::find(pIdx.begin(), pIdx.end(), lClav) != pIdx.end(), "merged left clavicle must be carried in poseIndices");
  require(std::find(pIdx.begin(), pIdx.end(), rClav) != pIdx.end(), "merged right clavicle must be carried in poseIndices");
  const auto& bIdx = v2->boneIndices();
  require(std::find(bIdx.begin(), bIdx.end(), lClav) == bIdx.end(), "left clavicle must not be a separate dynamic body");
  require(std::find(bIdx.begin(), bIdx.end(), sk.findRole(BoneRole::LeftFinger)) == bIdx.end(), "left finger must not be a dynamic body");
  require(std::find(bIdx.begin(), bIdx.end(), sk.findRole(BoneRole::LeftToe)) == bIdx.end(), "left toe must not be a dynamic body");

  // Hitting merged bones (finger, clavicle, spine1, toe) must redirect to host physical parts cleanly.
  const size_t lFinger = sk.findRole(BoneRole::LeftFinger);
  const size_t spine1  = sk.findRole(BoneRole::Spine1);
  const size_t lToe    = sk.findRole(BoneRole::LeftToe);
  require(v2->queueHit(lFinger, positionOf(pose[lFinger]), {0, 0, 5}, 0.5f), "hit on merged finger must redirect to hand");
  require(v2->queueHit(lClav,   positionOf(pose[lClav]),   {0, 0, 5}, 0.5f), "hit on merged clavicle must redirect to chest");
  require(v2->queueHit(spine1,  positionOf(pose[spine1]),  {0, 0, 5}, 0.5f), "hit on merged spine1 must redirect to spine");
  require(v2->queueHit(lToe,    positionOf(pose[lToe]),    {0, 0, 5}, 0.5f), "hit on merged toe must redirect to foot");

  // Subtree-scaled torque hierarchy: Spine > Chest > UpperArm > Forearm > Hand.
  auto findPart = [&](BoneRole role) -> size_t {
    const size_t bone = sk.findRole(role);
    for(size_t i = 0; i < bIdx.size(); ++i)
      if(bIdx[i] == bone)
        return i;
    require(false, "expected physical part missing in v2 rig");
    return 0;
    };
  const float tSpine    = v2->nominalTorqueNm(findPart(BoneRole::Spine));
  const float tChest    = v2->nominalTorqueNm(findPart(BoneRole::Chest));
  const float tUpperArm = v2->nominalTorqueNm(findPart(BoneRole::LeftUpperArm));
  const float tForearm  = v2->nominalTorqueNm(findPart(BoneRole::LeftLowerArm));
  const float tHand     = v2->nominalTorqueNm(findPart(BoneRole::LeftHand));
  require(tSpine > 120.f, "spine nominal torque must scale with upper-body subtree mass");
  require(tSpine > tChest && tChest > tUpperArm && tUpperArm > tForearm && tForearm > tHand,
          "nominal torque must decrease monotonically down the kinematic chain");
  require(tUpperArm > 15.f && tHand <= 6.f, "arm/hand nominal torques must lie in biomechanical range");

  // Non-uniformly scaled NPC must build cleanly via bakedSettings() with merged capsules.
  auto scaledObj = at(200, 10, 0);
  scaledObj.scale(0.9f, 1.0f, 1.1f);
  const auto scaledPose = makeWorldPose(sk, scaledObj);
  auto scaled = world.createRagdoll(sk, zones, scaledPose.data(), scaledPose.size(), scaledObj, {});
  require(scaled && scaled->valid() && scaled->partCount() == 17, "non-uniformly scaled v2 rig must build with 17 parts");
  near(scaled->mass(), 75.f * 0.9f * 1.0f * 1.1f, 0.05f, "scaled v2 mass must preserve volumeScale");
  checkAdjacentMassRatios(*scaled, 10.f);

  // State save/restore round-trip on v2 rig.
  for(int s = 0; s < 30; ++s)
    world.tick(17);
  const auto saved = v2->state();
  require(saved.parts.size() == 17, "v2 state snapshot must store 17 parts");
  require(v2->restore(saved), "v2 state snapshot must restore cleanly");
  }

void testV2PreCreatedJointsNoRecreation() {
  V2Guard on(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);

  CollisionWorld world;
  const auto obj  = at(0, 0, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto living = world.createKinematicBody(sk, zones, pose.data(), pose.size(), obj);
  require(living && living->valid() && living->isKinematic(), "v2 living rig must start kinematic");
  require(living->partCount() == 17, "v2 living rig must have 17 parts");

  const size_t bodiesBefore = world.bodyCount();
  const size_t handBone = sk.findRole(BoneRole::RightHand);
  require(living->queueHit(handBone, positionOf(pose[handBone]), {0, 0, 12}, 0.8f), "living hit must queue");
  world.tick(17);
  require(world.bodyCount() == bodiesBefore, "v2 first hit must not recreate bodies in ensureMotors");
  require(!living->isKinematic(), "living rig must enter active reaction on hit");
  require(!living->reactionBones().empty(), "living reaction must expose active bones");

  // Step through full recovery and confirm return to kinematic state with finite transforms.
  for(int s = 0; s < 90; ++s) {
    require(living->moveKinematic(pose.data(), pose.size(), obj, 1.f / 60.f), "moveKinematic must succeed during v2 reaction");
    world.tick(17);
    }
  require(living->isKinematic(), "living rig must return to kinematic after reaction recovery");
  require(world.bodyCount() == bodiesBefore, "body count must remain invariant after recovery");
  }

void testNonBip01HumanoidRig(const zenkit::ModelHierarchy& src, const char* label) {
  V2Guard on(true);
  Skeleton sk(asset::fromZenKit(src), nullptr, label);
  for(const auto& node : sk.nodes)
    require(node.name.find("BIP01") == std::string::npos, "non-BIP01 fixture must not contain BIP01 bone names");
  require(sk.skeletonProfile().isHumanoid(), "SkeletonProfile must classify non-BIP01 rig as humanoid");

  HitZones zones;
  zones.setSkeleton(&sk);
  require(zones.isValid(), "non-BIP01 humanoid must produce valid HitZones");

  CollisionWorld world;
  auto floor = addFlatFloor(world);
  const auto obj  = at(0, 10, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto body = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, {});
  require(body && body->valid(), "non-BIP01 v2 ragdoll must build");
  require(body->partCount() == 17, "non-BIP01 v2 ragdoll must merge to 17 parts");
  checkAdjacentMassRatios(*body, 10.f);

  // BodyAxes + braceKind must work without BIP01 names.
  require(body->braceKind({0, 0, 1})  == RagdollBrace::Kind::Front, "non-BIP01 braceKind(+Z) must be Front");
  require(body->braceKind({0, 0, -1}) == RagdollBrace::Kind::Back,  "non-BIP01 braceKind(-Z) must be Back");
  require(body->braceKind({1, 0, 0})  == RagdollBrace::Kind::Left,  "non-BIP01 braceKind(+X) must be Left");
  require(body->braceKind({-1, 0, 0}) == RagdollBrace::Kind::Right, "non-BIP01 braceKind(-X) must be Right");

  // Knock down and settle on floor; check finite pose and lyingAxisXZ.
  body->knockOff({0.6f, 0.f, 0.8f}, 50.f);
  for(int s = 0; s < 150; ++s)
    world.tick(17);

  std::vector<Tempest::Matrix4x4> outPose;
  require(body->getPose(outPose) && outPose.size() == sk.nodes.size(), "non-BIP01 pose must remain readable after fall");
  for(size_t b : body->boneIndices())
    for(int i = 0; i < 16; ++i)
      require(std::isfinite(outPose[b].data()[i]), "non-BIP01 bone matrix must remain finite");

  Tempest::Vec3 axis;
  require(body->lyingAxisXZ(axis), "fallen non-BIP01 body must report valid horizontal lying axis");
  near(std::hypot(axis.x, axis.z), 1.f, 1.e-3f, "lyingAxisXZ must be unit length");
  }

void testRecoveryYawMatchesLyingBody() {
  // 1. Analytic verification across 12 world orientations and 3 clip axes (prone, supine, diagonal).
  const Tempest::Vec3 clips[] = {
    {0.f, 0.f,  1.f},
    {0.f, 0.f, -1.f},
    {0.70710678f, 0.f, 0.70710678f},
    };
  for(const auto& clipAxis : clips) {
    for(int deg = 0; deg < 360; deg += 30) {
      const float rad = float(deg) * (Pi / 180.f);
      const Tempest::Vec3 bodyAxis(std::sin(rad), 0.f, std::cos(rad));
      const float yaw = Ragdoll::recoveryYawDeg(bodyAxis, clipAxis);
      auto rot = Tempest::Matrix4x4::mkIdentity();
      rot.rotateOY(90.f - yaw);
      Tempest::Vec3 mapped = clipAxis;
      rot.project(mapped);
      const float dot = mapped.x * bodyAxis.x + mapped.z * bodyAxis.z;
      require(dot > std::cos(1.f * Pi / 180.f), "recoveryYawDeg must align clip axis to body axis within 1 deg");
      }
    }

  // 2. Dynamic ragdoll spun ~110 deg during a fall: lyingAxisXZ + recoveryYawDeg aligns within < 5 deg.
  V2Guard on(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);

  CollisionWorld world;
  auto floor = addFlatFloor(world);
  // Start facing +Z, then fall sideways/diagonally with strong yaw spin.
  auto obj = at(0, 25, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto body = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, {220.f, 0.f, -180.f});
  require(body && body->valid(), "spinning ragdoll must build");
  body->knockOff({0.85f, 0.f, -0.52f}, 60.f);
  for(int s = 0; s < 180; ++s)
    world.tick(17);

  Tempest::Vec3 axis;
  require(body->lyingAxisXZ(axis), "settled fallen body must expose horizontal lyingAxisXZ");
  const bool back = body->onBack();
  const Tempest::Vec3 clipAxis(0.f, 0.f, back ? -1.f : 1.f);
  const float yaw = Ragdoll::recoveryYawDeg(axis, clipAxis);

  std::vector<Tempest::Matrix4x4> settledPose;
  require(body->getPose(settledPose), "settled pose must be readable");
  const auto pPelvis = positionOf(settledPose[sk.findRole(BoneRole::Pelvis)]);
  const auto pChest  = positionOf(settledPose[sk.findRole(BoneRole::Chest)]);
  const float dx = pChest.x - pPelvis.x, dz = pChest.z - pPelvis.z;
  const float len = std::hypot(dx, dz);
  require(len > 10.f, "settled fallen ragdoll must be lying horizontally");
  const Tempest::Vec3 actualDir(dx / len, 0.f, dz / len);

  auto rot = Tempest::Matrix4x4::mkIdentity();
  rot.rotateOY(90.f - yaw);
  Tempest::Vec3 clipWorld = clipAxis;
  rot.project(clipWorld);
  const float cosErr = std::clamp(clipWorld.x * actualDir.x + clipWorld.z * actualDir.z, -1.f, 1.f);
  const float errDeg = std::acos(cosErr) * (180.f / Pi);
  require(errDeg < 5.f, "recovery yaw must match lying pelvis->chest orientation within 5 degrees");
  }

void testV2BraceCompatibilityOnGothicAndMixamo() {
  // Confirm RagdollBrace::Rig attaches cleanly on v2 17-part Gothic AND Mixamo rigs (zero BIP01 names).
  V2Guard on(true);
  for(const bool useMixamo : {false, true}) {
    Skeleton sk(asset::fromZenKit(useMixamo ? mixamoHumanHierarchy() : fullGothicHumanHierarchy()),
                nullptr, useMixamo ? "MIXAMO_BRACE.GLB" : "HUMANS.MDS");
    HitZones zones;
    zones.setSkeleton(&sk);
    CollisionWorld world;
    auto floor = addFlatFloor(world);
    const auto obj = at(0, 15, 0);
    const auto pose = makeWorldPose(sk, obj);
    auto body = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, {});
    require(body && body->valid() && body->partCount() == 17, "brace v2 rig must have 17 parts");
    body->knockOff({0.f, 0.f, 1.f}, 40.f);
    RagdollBrace::Profile prof;
    require(body->brace(RagdollBrace::Kind::Front, sk.tr.data(), sk.tr.size(), prof),
            "RagdollBrace must attach cleanly on 17-part v2 rig (Gothic and Mixamo)");
    for(int s = 0; s < 90; ++s)
      world.tick(17);
    RagdollBrace::Report report;
    require(body->braceReport(report) && report.kind == RagdollBrace::Kind::Front,
            "v2 brace must produce valid report");
    require(report.upperArmKg > 1.5f && report.forearmKg > 0.8f && report.handKg > 0.4f,
            "v2 brace report must carry de Leva arm masses");
    }
  }

void testV2QuadrupedNotTreatedAsHumanoid() {
  // Gothic quadrupeds (Wolf, Molerat) reuse BIP01 arm/leg bone names on a horizontal spine + tail.
  // v2 must leave non-humanoid quadruped rigs untouched (no humanoid merging or de Leva masses).
  static const BoneDef wolfBones[] = {
    {"BIP01",            -1, {0,   0,   0}}, // 0
    {"BIP01 PELVIS",      0, {0,  55, -20}}, // 1
    {"BIP01 SPINE",       1, {0,   2,  25}}, // 2
    {"BIP01 SPINE1",      2, {0,   2,  25}}, // 3
    {"BIP01 NECK",        3, {0,   6,  18}}, // 4
    {"BIP01 HEAD",        4, {0,   4,  16}}, // 5
    {"BIP01 L UPPERARM",  3, {10, -15,  0}}, // 6
    {"BIP01 L FOREARM",   6, {0,  -20,  0}}, // 7
    {"BIP01 L HAND",      7, {0,  -15,  4}}, // 8
    {"BIP01 R UPPERARM",  3, {-10,-15,  0}}, // 9
    {"BIP01 R FOREARM",   9, {0,  -20,  0}}, // 10
    {"BIP01 R HAND",     10, {0,  -15,  4}}, // 11
    {"BIP01 L THIGH",     1, {10, -15,  0}}, // 12
    {"BIP01 L CALF",     12, {0,  -20,  0}}, // 13
    {"BIP01 L FOOT",     13, {0,  -15,  4}}, // 14
    {"BIP01 L TOE0",     14, {0,  -2,   8}}, // 15
    {"BIP01 R THIGH",     1, {-10,-15,  0}}, // 16
    {"BIP01 R CALF",     16, {0,  -20,  0}}, // 17
    {"BIP01 R FOOT",     17, {0,  -15,  4}}, // 18
    {"BIP01 R TOE0",     18, {0,  -2,   8}}, // 19
    {"BIP01 TAIL",        1, {0,   0, -25}}, // 20
    };
  Skeleton sk(asset::fromZenKit(buildHierarchy(wolfBones, std::size(wolfBones))), nullptr, "WOLF.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  const auto obj  = at(0, 10, 0);
  const auto pose = makeWorldPose(sk, obj);

  size_t v1Parts = 0, v2Parts = 0;
  {
    V2Guard off(false);
    CollisionWorld world;
    auto b = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, {});
    require(b && b->valid(), "v1 quadruped must build");
    v1Parts = b->partCount();
    }
  {
    V2Guard on(true);
    CollisionWorld world;
    auto b = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, {});
    require(b && b->valid(), "v2 quadruped must build");
    v2Parts = b->partCount();
    }
  require(v2Parts == v1Parts, "quadruped with BIP01 names must keep identical part count in v2");
  }

} // namespace

int main() {
  try {
    testV2HumanoidMergedRigAndMassRatios();
    testV2PreCreatedJointsNoRecreation();
    testNonBip01HumanoidRig(mixamoHumanHierarchy(), "MIXAMO_HUMANOID.GLB");
    testNonBip01HumanoidRig(mpfbHumanHierarchy(),   "MPFB_HUMANOID.GLB");
    testV2BraceCompatibilityOnGothicAndMixamo();
    testV2QuadrupedNotTreatedAsHumanoid();
    testRecoveryYawMatchesLyingBody();
    std::puts("Active Ragdoll v2 Stage 1 contracts passed");
    return EXIT_SUCCESS;
    } catch(const std::exception& error) {
      std::fprintf(stderr, "FAIL: [v2-stage1] exception: %s\n", error.what());
      return EXIT_FAILURE;
      }
  }
