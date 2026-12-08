#include "asset/fromzenkit.h"
#include "graphics/mesh/flinch.h"
#include "graphics/mesh/gaze.h"
#include "graphics/mesh/hitzones.h"
#include "graphics/mesh/reach.h"
#include "graphics/mesh/skeleton.h"
#include "physics/collisionworld.h"
#include "physics/dynamicworld.h"
#include "physics/ragdoll.h"
#include "physics/ragdoll_fall.h"
#include "physics/ragdoll_rig.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <zenkit/ModelHierarchy.hh>

#include <algorithm>
#include <chrono>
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

float matrixAngleDeg(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  // Trace of R_a^T * R_b for rigid upper-3x3 rotation frames.
  double trace = 0.0;
  for(int c = 0; c < 3; ++c)
    for(int r = 0; r < 3; ++r)
      trace += double(a.at(c, r)) * double(b.at(c, r));
  const double cosAngle = std::clamp((trace - 1.0) * 0.5, -1.0, 1.0);
  return float(std::acos(cosAngle) * (180.0 / double(Pi)));
  }

bool poseIsFinite(const std::vector<Tempest::Matrix4x4>& pose) {
  for(const auto& m : pose)
    for(int i = 0; i < 16; ++i)
      if(!std::isfinite(m.data()[i]))
        return false;
  return true;
  }

bool hasBone(const std::vector<size_t>& bones, size_t bone) {
  return std::find(bones.begin(), bones.end(), bone) != bones.end();
  }

size_t partIndexForBone(const Ragdoll& body, size_t bone) {
  const auto& idx = body.boneIndices();
  for(size_t i = 0; i < idx.size(); ++i)
    if(idx[i] == bone)
      return i;
  return size_t(-1);
  }

void testLivePdUpperBodyActivationAndToneGradient() {
  V2Guard on(true);
  for(const bool useMixamo : {false, true}) {
    Skeleton sk(asset::fromZenKit(useMixamo ? mixamoHumanHierarchy() : fullGothicHumanHierarchy()),
                nullptr, useMixamo ? "MIXAMO_LIVEPD.GLB" : "HUMANS.MDS");
    HitZones zones;
    zones.setSkeleton(&sk);
    CollisionWorld world;
    auto floor = addFlatFloor(world);
    const auto obj  = at(0, 0, 0);
    const auto pose = makeWorldPose(sk, obj);
    auto living = world.createKinematicBody(sk, zones, pose.data(), pose.size(), obj);
    require(living && living->valid() && living->partCount() == 17, "LivePD living rig must have 17 parts");

    const size_t pelvis   = sk.findRole(BoneRole::Pelvis);
    const size_t spine    = sk.findRole(BoneRole::Spine);
    const size_t chest    = sk.findRole(BoneRole::Chest);
    const size_t neck     = sk.findRole(BoneRole::Neck);
    const size_t head     = sk.findRole(BoneRole::Head);
    const size_t lArm     = sk.findRole(BoneRole::LeftUpperArm);
    const size_t lForearm = sk.findRole(BoneRole::LeftLowerArm);
    const size_t rArm     = sk.findRole(BoneRole::RightUpperArm);
    const size_t lThigh   = sk.findRole(BoneRole::LeftThigh);
    const size_t rThigh   = sk.findRole(BoneRole::RightThigh);

    const Tempest::Vec3 hitPt = positionOf(pose[lArm]);
    require(living->queueHit(lArm, hitPt, {0.f, 0.f, -8.f}, 0.85f, nullptr, 1.0f),
            "LivePD shoulder arrow hit must queue");
    world.tick(17);

    // Connected upper-body activation: spine, chest, neck, head, both arms active; pelvis & legs kinematic.
    const auto& active = living->reactionBones();
    require(hasBone(active, spine) && hasBone(active, chest) && hasBone(active, neck) &&
            hasBone(active, head) && hasBone(active, lArm) && hasBone(active, lForearm) &&
            hasBone(active, rArm),
            "LivePD shoulder hit must activate connected upper-body group");
    require(!hasBone(active, pelvis) && !hasBone(active, lThigh) && !hasBone(active, rThigh),
            "LivePD must keep pelvis and legs kinematic");
    near(living->reactionWeight(), 1.0f, 1.e-4f, "LivePD active render weight must be 1.0 (no smoothstep bleed)");

    // Tone gradient by graph hop distance & matching gravity compensation.
    const auto pr = living->livePdProbe();
    require(pr.active, "LivePD probe must report active");
    const size_t pLArm = partIndexForBone(*living, lArm);
    const size_t pLFrm = partIndexForBone(*living, lForearm);
    const size_t pRArm = partIndexForBone(*living, rArm);
    require(pLArm < pr.tones.size() && pLFrm < pr.tones.size() && pRArm < pr.tones.size(),
            "LivePD probe must expose tones for all parts");
    require(pr.tones[pLArm] + 0.10f < pr.tones[pLFrm],
            "struck bone (d=0) must start softer than immediate neighbor (d=1)");
    require(pr.tones[pLFrm] + 0.10f < pr.tones[pRArm],
            "immediate neighbor (d=1) must start softer than distant bone (d>=2)");
    near(pr.gravityFactors[pLArm], 1.f - 0.85f * pr.tones[pLArm], 0.02f,
         "gravity compensation on struck arm must follow 1 - 0.85*tone");
    near(pr.gravityFactors[pRArm], 1.f - 0.85f * pr.tones[pRArm], 0.02f,
         "gravity compensation on far arm must follow 1 - 0.85*tone");

    // Step forward: verify chest twist + head whiplash, weight stays 1.0, then physical convergence.
    float maxChestDeg = 0.f, maxHeadDeg = 0.f, maxRHandDropCm = 0.f;
    const size_t rHand = sk.findRole(BoneRole::RightHand);
    const float baseRHandY = positionOf(pose[rHand]).y;
    bool convergedEarly = false;
    std::vector<Tempest::Matrix4x4> phys;
    for(int step = 0; step < 90; ++step) {
      require(living->moveKinematic(pose.data(), pose.size(), obj, 1.f / 60.f),
              "moveKinematic must succeed during LivePD");
      world.tick(17);
      require(living->getPose(phys) && poseIsFinite(phys), "LivePD pose must stay finite");
      maxChestDeg = std::max(maxChestDeg, matrixAngleDeg(pose[chest], phys[chest]));
      maxHeadDeg  = std::max(maxHeadDeg,  matrixAngleDeg(pose[head],  phys[head]));
      maxRHandDropCm = std::max(maxRHandDropCm, baseRHandY - positionOf(phys[rHand]).y);
      if(living->isKinematic()) {
        convergedEarly = (step < 58); // must converge physically before 1.0 s safety timeout
        break;
        }
      if(step < 55)
        near(living->reactionWeight(), 1.0f, 1.e-4f, "LivePD must keep weight=1.0 until physical convergence");
      }
    std::printf("[v2-stage2] shoulder hit [%s]: maxChest=%.2f deg maxHead=%.2f deg maxRHandDrop=%.2f cm converged=%d\n",
                useMixamo ? "Mixamo" : "Gothic", double(maxChestDeg), double(maxHeadDeg),
                double(maxRHandDropCm), int(living->livePdProbe().converged));
    require(maxChestDeg > 2.0f, "shoulder hit must induce visible torso twist (> 2.0 deg)");
    require(maxHeadDeg  > (useMixamo ? 1.5f : 2.5f), "shoulder hit must induce visible head whiplash");
    require(maxRHandDropCm < 8.f, "far arm must not droop heavily under gravity");
    const auto endPr = living->livePdProbe();
    if(!(convergedEarly && endPr.converged && living->isKinematic() && living->reactionWeight() == 0.f && living->reactionBones().empty())) {
      std::fprintf(stderr, "DIAG [%s]: convergedEarly=%d converged=%d kin=%d w=%.3f age=%.3f maxErr=%.2f deg maxW=%.3f rad/s maxChest=%.2f maxHead=%.2f\n",
                   useMixamo ? "Mixamo" : "Gothic", int(convergedEarly), int(endPr.converged),
                   int(living->isKinematic()), double(living->reactionWeight()), double(endPr.age),
                   double(endPr.maxBoneErrorDeg), double(endPr.maxOmegaErrRadS),
                   double(maxChestDeg), double(maxHeadDeg));
      require(false, "LivePD must physically converge and return cleanly to kinematic before safety timeout");
      }
    }
  }

void testLivePdChestHitWhiplashAndMeleeStiffness() {
  V2Guard on(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);
  const auto obj  = at(0, 0, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto living = world.createKinematicBody(sk, zones, pose.data(), pose.size(), obj);
  require(living && living->valid(), "living rig must build");

  const size_t chest = sk.findRole(BoneRole::Chest);
  const size_t head  = sk.findRole(BoneRole::Head);
  const size_t rArm  = sk.findRole(BoneRole::RightUpperArm);
  // Diagonal 2H slash across upper-left chest with melee stiffness = 2.0.
  const Tempest::Vec3 hitPt = positionOf(pose[chest]) + Tempest::Vec3(10.f, 8.f, 0.f);
  require(living->queueHit(chest, hitPt, {2.f, 0.f, -10.f}, 0.70f, nullptr, 2.0f),
          "2H melee chest hit must queue");
  world.tick(17);

  const auto pr = living->livePdProbe();
  const size_t pRArm = partIndexForBone(*living, rArm);
  require(pr.tones[pRArm] >= 0.25f, "Risk #1: armed arm tone must stay >= 0.25 during melee hit");

  float maxHeadDeg = 0.f, maxChestDeg = 0.f;
  std::vector<Tempest::Matrix4x4> phys;
  for(int step = 0; step < 75 && !living->isKinematic(); ++step) {
    living->moveKinematic(pose.data(), pose.size(), obj, 1.f / 60.f);
    world.tick(17);
    require(living->getPose(phys) && poseIsFinite(phys), "2H hit pose must stay finite");
    maxChestDeg = std::max(maxChestDeg, matrixAngleDeg(pose[chest], phys[chest]));
    maxHeadDeg  = std::max(maxHeadDeg,  matrixAngleDeg(pose[head],  phys[head]));
    }
  std::printf("[v2-stage2] 2H chest hit: maxChest=%.2f deg maxHead=%.2f deg converged=%d\n",
              double(maxChestDeg), double(maxHeadDeg), int(living->livePdProbe().converged));
  require(maxHeadDeg > 3.5f, "2H chest hit must produce visible head whiplash (> 3.5 deg)");
  require(living->isKinematic(), "2H chest hit must converge back to kinematic");
  }

void testLivePdComboSeriesAndLegHit() {
  V2Guard on(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);
  const auto obj  = at(0, 0, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto living = world.createKinematicBody(sk, zones, pose.data(), pose.size(), obj);
  require(living && living->valid(), "living rig must build");

  const size_t lArm  = sk.findRole(BoneRole::LeftUpperArm);
  const size_t chest = sk.findRole(BoneRole::Chest);
  const size_t rArm  = sk.findRole(BoneRole::RightUpperArm);
  const size_t lCalf = sk.findRole(BoneRole::LeftCalf);

  // Rapid 3-hit combo across shoulder, chest, and opposite arm.
  require(living->queueHit(lArm,  positionOf(pose[lArm]),  {0.f, 0.f, -5.f}, 0.6f, nullptr, 1.5f), "combo hit 1");
  for(int s = 0; s < 7; ++s) { living->moveKinematic(pose.data(), pose.size(), obj, 1.f / 60.f); world.tick(17); }
  require(living->queueHit(chest, positionOf(pose[chest]), {0.f, 0.f, -7.f}, 0.7f, nullptr, 2.0f), "combo hit 2");
  for(int s = 0; s < 7; ++s) { living->moveKinematic(pose.data(), pose.size(), obj, 1.f / 60.f); world.tick(17); }
  require(living->queueHit(rArm,  positionOf(pose[rArm]),  {-3.f, 0.f, -5.f}, 0.65f, nullptr, 1.8f), "combo hit 3");

  std::vector<Tempest::Matrix4x4> phys;
  for(int s = 0; s < 85 && !living->isKinematic(); ++s) {
    living->moveKinematic(pose.data(), pose.size(), obj, 1.f / 60.f);
    world.tick(17);
    require(living->getPose(phys) && poseIsFinite(phys), "combo pose must stay finite");
    }
  require(living->isKinematic(), "3-hit combo must converge back to kinematic");

  // Leg hit: activates struck leg chain while keeping pelvis kinematic.
  require(living->queueHit(lCalf, positionOf(pose[lCalf]), {0.f, 0.f, -5.f}, 0.7f, nullptr, 1.0f), "leg hit");
  world.tick(17);
  require(hasBone(living->reactionBones(), lCalf), "leg hit must activate struck calf");
  require(!hasBone(living->reactionBones(), sk.findRole(BoneRole::Pelvis)), "leg hit must keep pelvis kinematic");
  for(int s = 0; s < 85 && !living->isKinematic(); ++s) {
    living->moveKinematic(pose.data(), pose.size(), obj, 1.f / 60.f);
    world.tick(17);
    }
  require(living->isKinematic(), "leg hit must converge back to kinematic");
  }

void testLivePdVelocityFeedforwardTracking() {
  V2Guard on(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);
  const auto obj = at(0, 0, 0);

  const size_t rArm = sk.findRole(BoneRole::RightUpperArm);
  auto makeSwingingPose = [&](float angleDeg) {
    std::vector<Tempest::Matrix4x4> out(sk.nodes.size());
    for(size_t i = 0; i < sk.nodes.size(); ++i) {
      Tempest::Matrix4x4 local = sk.nodes[i].tr;
      if(i == rArm)
        local.rotateOY(angleDeg);
      const size_t p = sk.nodes[i].parent;
      out[i] = (p < sk.nodes.size() ? out[p] : obj) * local;
      }
    return out;
    };

  const float omegaDegS = 180.f; // ~3.14 rad/s fast sword swing
  const float dt = 1.f / 60.f;
  auto pose0 = makeSwingingPose(0.f);
  auto living = world.createKinematicBody(sk, zones, pose0.data(), pose0.size(), obj);
  require(living && living->valid(), "living rig must build");

  // Prime target velocity with 3 kinematic steps before hit.
  float angleDeg = 0.f;
  for(int i = 0; i < 3; ++i) {
    angleDeg += omegaDegS * dt;
    auto p = makeSwingingPose(angleDeg);
    require(living->moveKinematic(p.data(), p.size(), obj, dt), "prime moveKinematic");
    world.tick(17);
    }

  // Light tap during a fast arm swing: angular velocity feedforward must let the arm keep up tightly.
  auto hitPose = makeSwingingPose(angleDeg);
  require(living->queueHit(rArm, positionOf(hitPose[rArm]), {0.f, 0.f, -2.f}, 0.25f, nullptr, 1.5f),
          "swinging hit must queue");
  float lateErrDeg = 999.f;
  std::vector<Tempest::Matrix4x4> phys;
  for(int s = 0; s < 45; ++s) {
    angleDeg += omegaDegS * dt;
    auto p = makeSwingingPose(angleDeg);
    require(living->moveKinematic(p.data(), p.size(), obj, dt), "swinging moveKinematic");
    world.tick(17);
    if(living->isKinematic()) {
      lateErrDeg = 0.f;
      break;
      }
    require(living->getPose(phys) && poseIsFinite(phys), "swinging pose must stay finite");
    if(s >= 22)
      lateErrDeg = std::min(lateErrDeg, matrixAngleDeg(p[rArm], phys[rArm]));
    }
  require(lateErrDeg < 4.5f, "velocity feedforward must track fast 180 deg/s arm swing with < 4.5 deg lag");
  }

void testLivePdStabilityAt30HzAnd60Hz() {
  // Risk #3 (spec §7): World-Space PD AddTorque + gravity compensation must remain strictly
  // stable without explosion or NaN at both dt = 1/30 s (33 ms) and dt = 1/60 s (17 ms).
  V2Guard on(true);
  for(const uint64_t stepMs : {uint64_t(17), uint64_t(33)}) {
    Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
    HitZones zones;
    zones.setSkeleton(&sk);
    CollisionWorld world;
    auto floor = addFlatFloor(world);
    const auto obj  = at(0, 0, 0);
    const auto pose = makeWorldPose(sk, obj);
    auto living = world.createKinematicBody(sk, zones, pose.data(), pose.size(), obj);
    require(living && living->valid(), "stability living rig must build");

    const size_t chest = sk.findRole(BoneRole::Chest);
    const size_t head  = sk.findRole(BoneRole::Head);
    require(living->queueHit(chest, positionOf(pose[chest]) + Tempest::Vec3(8.f, 0.f, 0.f),
                             {0.f, 0.f, -12.f}, 1.0f, nullptr, 2.0f),
            "heavy chest hit for stability test");
    require(living->queueHit(head, positionOf(pose[head]),
                             {4.f, 0.f, -5.f}, 0.9f, nullptr, 1.5f),
            "heavy head hit for stability test");

    std::vector<Tempest::Matrix4x4> phys;
    const float dtSec = float(stepMs) * 0.001f;
    const int maxSteps = int(1.3f / dtSec);
    for(int s = 0; s < maxSteps; ++s) {
      living->moveKinematic(pose.data(), pose.size(), obj, dtSec);
      world.tick(stepMs);
      require(living->getPose(phys) && poseIsFinite(phys), "stability test pose must never produce NaN");
      const auto pr = living->livePdProbe();
      require(std::isfinite(pr.maxBoneErrorDeg) && std::isfinite(pr.maxOmegaErrRadS),
              "stability probe metrics must stay finite");
      require(pr.maxOmegaErrRadS < 45.f, "World-Space PD must not oscillate/explode at 30 Hz or 60 Hz");
      if(living->isKinematic())
        break;
      }
    require(living->isKinematic(), "stability test must settle cleanly at both 30 Hz and 60 Hz");
    }
  }

void testLivePdObstacleSafetyTimeout() {
  // When an active limb is pinned against a wall so it cannot converge, LivePD must hold
  // weight = 1.0 until 1.0 s, then perform the 80 ms settle ramp and return to kinematic.
  V2Guard on(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);

  const auto obj  = at(0, 0, 0);
  const auto pose = makeWorldPose(sk, obj);
  const size_t lHand = sk.findRole(BoneRole::LeftHand);
  const size_t lArm  = sk.findRole(BoneRole::LeftUpperArm);
  const Tempest::Vec3 handPos = positionOf(pose[lHand]);

  // Place a solid static wall right behind the left arm, then command the target pose inside the wall.
  auto wallShape = new JPH::BoxShape(JPH::Vec3(0.4f, 1.5f, 0.25f));
  auto wall = world.addCollisionBody(wallShape, at(handPos.x, 100.f, handPos.z - 35.f),
                                     0.75f, DynamicWorld::C_Landscape);
  require(wall != nullptr, "obstacle wall must build");

  auto living = world.createKinematicBody(sk, zones, pose.data(), pose.size(), obj);
  require(living && living->valid(), "obstacle living rig must build");

  // Push left arm backward into the wall while commanding target pose behind the wall.
  std::vector<Tempest::Matrix4x4> blockedPose = pose;
  auto rotBack = Tempest::Matrix4x4::mkIdentity();
  rotBack.rotateOY(75.f);
  for(size_t i = 0; i < sk.nodes.size(); ++i) {
    Tempest::Matrix4x4 local = sk.nodes[i].tr;
    if(i == lArm)
      local.rotateOY(75.f);
    const size_t p = sk.nodes[i].parent;
    blockedPose[i] = (p < sk.nodes.size() ? blockedPose[p] : obj) * local;
    }

  require(living->queueHit(lArm, positionOf(pose[lArm]), {0.f, 0.f, -8.f}, 0.9f, nullptr, 1.0f),
          "obstacle hit must queue");
  bool sawFullWeightNearOneSec = false;
  bool sawMidSettleRamp = false;
  for(int s = 0; s < 80; ++s) {
    living->moveKinematic(blockedPose.data(), blockedPose.size(), obj, 1.f / 60.f);
    world.tick(17);
    const float tSec = float(s + 1) / 60.f;
    const float w = living->reactionWeight();
    if(tSec >= 0.85f && tSec <= 0.96f && !living->isKinematic() && std::abs(w - 1.f) < 1.e-3f)
      sawFullWeightNearOneSec = true;
    if(tSec >= 1.01f && tSec <= 1.12f && w > 0.05f && w < 0.95f)
      sawMidSettleRamp = true;
    if(living->isKinematic())
      break;
    }
  require(sawFullWeightNearOneSec, "blocked limb must hold full render weight = 1.0 until ~1.0 s timeout");
  require(sawMidSettleRamp, "safety timeout must apply smooth 80 ms settle ramp");
  require(living->isKinematic() && living->reactionWeight() == 0.f,
          "blocked limb must finish cleanly after safety timeout + 80 ms settle");
  }

void testLivePdFourFightersCpuBudget() {
  // Spec §5: 4 active humanoid fighters in combat on 60 Hz steps should stay <= 1.5 ms p95 on M1 Pro/Ryzen.
  V2Guard on(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);

  constexpr size_t NumFighters = 4;
  std::vector<std::unique_ptr<Ragdoll>> fighters;
  std::vector<Tempest::Matrix4x4> objs(NumFighters);
  std::vector<std::vector<Tempest::Matrix4x4>> poses(NumFighters);
  for(size_t i = 0; i < NumFighters; ++i) {
    objs[i] = at(float(i) * 180.f, 0.f, 0.f);
    poses[i] = makeWorldPose(sk, objs[i]);
    auto body = world.createKinematicBody(sk, zones, poses[i].data(), poses[i].size(), objs[i]);
    require(body && body->valid() && body->partCount() == 17, "fighter rig must build");
    fighters.push_back(std::move(body));
    }

  const size_t hitBones[] = {
    sk.findRole(BoneRole::Chest),
    sk.findRole(BoneRole::LeftUpperArm),
    sk.findRole(BoneRole::RightUpperArm),
    sk.findRole(BoneRole::Head),
    };

  std::vector<double> stepMs;
  stepMs.reserve(180);
  for(int step = 0; step < 180; ++step) {
    if(step % 15 == 0) {
      for(size_t f = 0; f < NumFighters; ++f) {
        const size_t bone = hitBones[(step / 15 + f) % 4];
        fighters[f]->queueHit(bone, positionOf(poses[f][bone]), {2.f, 0.f, -7.f}, 0.75f, nullptr, 1.8f);
        }
      }
    for(size_t f = 0; f < NumFighters; ++f)
      fighters[f]->moveKinematic(poses[f].data(), poses[f].size(), objs[f], 1.f / 60.f);

    const auto t0 = std::chrono::steady_clock::now();
    world.tick(17);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    stepMs.push_back(ms);
    }

  std::sort(stepMs.begin(), stepMs.end());
  const double p50 = stepMs[stepMs.size() / 2];
  const double p95 = stepMs[size_t(stepMs.size() * 95 / 100)];
  double sum = 0.0;
  for(double v : stepMs) sum += v;
  const double mean = sum / double(stepMs.size());
  std::printf("[v2-stage2] 4-fighter LivePD CPU (180 ticks @ 60Hz): p50=%.3f ms p95=%.3f ms mean=%.3f ms\n",
              p50, p95, mean);
  require(p95 < 10.0, "4-fighter LivePD step p95 must stay well within frame budget");
  }

// MPFB/UE hierarchy extended with clavicles and native forearm twist bones (zero BIP01 names).
zenkit::ModelHierarchy mpfbWithTwistHierarchy() {
  static const BoneDef bones[] = {
    {"root",              -1, {0,   0,  0}}, // 0
    {"pelvis",             0, {0,  95,  0}}, // 1
    {"spine_01",           1, {0,  14,  0}}, // 2
    {"spine_02",           2, {0,  15,  0}}, // 3
    {"spine_03",           3, {0,  16,  0}}, // 4
    {"neck_01",            4, {0,  14,  0}}, // 5
    {"head",               5, {0,  12,  0}}, // 6
    {"clavicle_l",         4, {8,   4,  0}}, // 7
    {"upperarm_l",         7, {12, -2,  0}}, // 8
    {"lowerarm_l",         8, {26,  0,  0}}, // 9
    {"lowerarm_twist_01_l",9, {12,  0,  0}}, // 10
    {"hand_l",             9, {24,  0,  0}}, // 11
    {"index_01_l",        11, {9,   0,  0}}, // 12
    {"clavicle_r",         4, {-8,  4,  0}}, // 13
    {"upperarm_r",        13, {-12,-2,  0}}, // 14
    {"lowerarm_r",        14, {-26, 0,  0}}, // 15
    {"lowerarm_twist_01_r",15,{-12, 0,  0}}, // 16
    {"hand_r",            15, {-24, 0,  0}}, // 17
    {"index_01_r",        17, {-9,  0,  0}}, // 18
    {"thigh_l",            1, {11, -7,  0}}, // 19
    {"calf_l",            19, {0, -42,  0}}, // 20
    {"foot_l",            20, {0, -40,  0}}, // 21
    {"thigh_r",            1, {-11,-7,  0}}, // 22
    {"calf_r",            22, {0, -42,  0}}, // 23
    {"foot_r",            23, {0, -40,  0}}, // 24
    };
  return buildHierarchy(bones, std::size(bones));
  }

void testReachV2BoneRoleAndTwistDiscovery() {
  // Reach must resolve clavicles, chest, arms and optional forearm twist bones via BoneRole
  // on Gothic BIP01, Mixamo and MPFB/UE without BIP01 string hardcoding.
  const struct {
    zenkit::ModelHierarchy hier;
    const char*            name;
    bool                   expectTwist;
    } cases[] = {
      {fullGothicHumanHierarchy(), "HUMANS.MDS",      false},
      {mixamoHumanHierarchy(),     "MIXAMO_REACH.GLB", false},
      {mpfbWithTwistHierarchy(),   "MPFB_REACH.GLB",   true},
    };
  for(const auto& c : cases) {
    Skeleton sk(asset::fromZenKit(c.hier), nullptr, c.name);
    Reach rc;
    rc.setSkeleton(&sk);
    require(rc.isValid(), "Reach must initialize cleanly via BoneRole on Gothic/Mixamo/MPFB");
    require(rc.chestBone() < sk.nodes.size(), "Reach must resolve upper chest bone");
    require(rc.clavicleBone(0) < sk.nodes.size() && rc.clavicleBone(1) < sk.nodes.size(),
            "Reach must resolve both clavicles");
    require(rc.armLength() > 40.f && rc.armLength() < 90.f, "Reach armLength must be anatomical");
    if(c.expectTwist)
      require(rc.foreTwistBone(0) < sk.nodes.size() && rc.foreTwistBone(1) < sk.nodes.size(),
              "Reach must detect native MPFB forearm twist bones");
    }
  }

void testReachV2WarnDistanceAndBentGuardElbow() {
  // Warning distance in v2 must stay bounded (~60-95 cm), never stretching arms from 260 cm.
  const float warnV1 = Reach::warnRayLength(332.f, 8.f, 60.f, false);
  const float warnV2 = Reach::warnRayLength(332.f, 8.f, 60.f, true);
  near(warnV1, 260.f, 1.e-3f, "v1 warn ray keeps legacy 260 cm");
  require(warnV2 >= 42.f && warnV2 <= 85.f, "v2 warn ray must be bounded to ~0.70..1.35 x armLength");

  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  Reach rc;
  rc.setSkeleton(&sk);
  require(rc.isValid(), "Reach must build");

  const auto obj  = at(0, 0, 0);
  const auto base = makeWorldPose(sk, obj);
  const Tempest::Vec3 shL = positionOf(base[rc.upperBone(0)]);
  const Tempest::Vec3 shR = positionOf(base[rc.upperBone(1)]);

  // Wall 85 cm ahead (pre-contact guard approach): elbow must bend into 95-120 deg, not straight zombie stick.
  Reach::Input in;
  in.dt            = 20;
  in.active        = true;
  in.v2            = true;
  in.toward        = {0.f, 0.f, 1.f};
  in.facing        = {0.f, 0.f, 1.f};
  in.approachSpeed = 332.f;
  in.leadArmHint   = 1;
  in.free          = {true, true};
  in.target[0]     = {true, true, {shL.x + 4.f, shL.y - 19.f, shL.z + 85.f}, {0.f, 0.f, -1.f}};
  in.target[1]     = {true, true, {shR.x - 4.f, shR.y - 10.f, shR.z + 85.f}, {0.f, 0.f, -1.f}};

  std::vector<Tempest::Matrix4x4> pose;
  for(int i = 0; i < 15; ++i) {
    rc.update(in);
    pose = base;
    rc.apply(pose.data(), pose.size());
    }
  Reach::Probe pr;
  rc.probe(pr);
  require(pr.elbow[1] >= 90.f && pr.elbow[1] <= 122.f,
          "v2 pre-contact guard elbow must be naturally bent (~95-120 deg), not a straight stick");
  }

void testReachV2AsymmetryAngleWalkAndStagger() {
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  const auto obj  = at(0, 0, 0);
  const auto base = makeWorldPose(sk, obj);

  auto makeInput = [&](const Reach& rc, Tempest::Vec3 facing, float speed, int nearArm, int leadHint) {
    const Tempest::Vec3 shL = positionOf(base[rc.upperBone(0)]);
    const Tempest::Vec3 shR = positionOf(base[rc.upperBone(1)]);
    Reach::Input in;
    in.dt            = 20;
    in.active        = true;
    in.v2            = true;
    in.toward        = {0.f, 0.f, 1.f};
    in.facing        = facing;
    in.approachSpeed = speed;
    in.nearArm       = nearArm;
    in.leadArmHint   = leadHint;
    in.free          = {true, true};
    in.target[0]     = {true, true, {shL.x + 4.f, shL.y - 14.f, shL.z + 32.f}, {0.f, 0.f, -1.f}};
    in.target[1]     = {true, true, {shR.x - 4.f, shR.y - 14.f, shR.z + 32.f}, {0.f, 0.f, -1.f}};
    return in;
    };

  // 1) Angled approach (30 deg): ONLY the near wall-side arm (left = 0) activates.
  {
    Reach rc;
    rc.setSkeleton(&sk);
    const float rad = 30.f * (Pi / 180.f);
    auto in = makeInput(rc, {std::sin(rad), 0.f, std::cos(rad)}, 320.f, 0, 1);
    for(int i = 0; i < 15; ++i) {
      rc.update(in);
      auto pose = base;
      rc.apply(pose.data(), pose.size());
      }
    Reach::Probe pr;
    rc.probe(pr);
    require(pr.weight[0] > 0.9f && pr.weight[1] == 0.f,
            "angled approach (>15 deg) must activate only the near wall-side hand");
    }

  // 2) Slow walk (<170 cm/s) head-on: calm walk-up stop, hands stay down naturally (no zombie reach).
  {
    Reach rc;
    rc.setSkeleton(&sk);
    auto in = makeInput(rc, {0.f, 0.f, 1.f}, 120.f, 0, 1);
    for(int i = 0; i < 15; ++i) {
      rc.update(in);
      auto pose = base;
      rc.apply(pose.data(), pose.size());
      }
    Reach::Probe pr;
    rc.probe(pr);
    require(pr.weight[0] == 0.f && pr.weight[1] == 0.f,
            "slow walk (<170 cm/s) must keep hands calmly down without reaching for wall");
    }

  // 2b) Moderate run (200 cm/s) head-on: ONLY the leading hand cushions.
  {
    Reach rc;
    rc.setSkeleton(&sk);
    auto in = makeInput(rc, {0.f, 0.f, 1.f}, 200.f, 0, 1);
    for(int i = 0; i < 15; ++i) {
      rc.update(in);
      auto pose = base;
      rc.apply(pose.data(), pose.size());
      }
    Reach::Probe pr;
    rc.probe(pr);
    require(pr.weight[1] > 0.9f && pr.weight[0] == 0.f,
            "moderate run (170..240 cm/s) must use single leading hand cushion");
    }

  // 3) Full head-on sprint (332 cm/s): leading hand starts immediately, trailing hand staggers by 70 ms.
  {
    Reach rc;
    rc.setSkeleton(&sk);
    auto in = makeInput(rc, {0.f, 0.f, 1.f}, 332.f, 0, 1);
    for(int i = 0; i < 3; ++i) // 60 ms < 70 ms delay
      rc.update(in);
    Reach::Probe early;
    rc.probe(early);
    require(early.weight[1] > 0.2f && early.weight[0] == 0.f,
            "head-on run must lead with leading arm while trailing arm waits 70 ms");
    for(int i = 0; i < 15; ++i) {
      rc.update(in);
      auto pose = base;
      rc.apply(pose.data(), pose.size());
      }
    Reach::Probe full;
    rc.probe(full);
    require(full.weight[1] > 0.95f && full.weight[0] > 0.95f && full.planted[0] && full.planted[1],
            "head-on run must plant both hands after the 70 ms stagger");
    }
  }

void testReachV2TorsoClavicleTwistWristAndFingers() {
  // Verify clavicle protraction, torso coupling, 50/50 forearm twist, wrist <= 55 deg, natural fingers
  // and RenderRig openHandWeight on both Gothic BIP01 and MPFB (with native twist bone).
  for(const bool useMpfb : {false, true}) {
    Skeleton sk(asset::fromZenKit(useMpfb ? mpfbWithTwistHierarchy() : fullGothicHumanHierarchy()),
                nullptr, useMpfb ? "MPFB_TWIST.GLB" : "HUMANS.MDS");
    Reach rc;
    rc.setSkeleton(&sk);
    require(rc.isValid(), "Reach must initialize");

    const auto obj  = at(0, 0, 0);
    const auto base = makeWorldPose(sk, obj);
    const Tempest::Vec3 shL = positionOf(base[rc.upperBone(0)]);
    const Tempest::Vec3 shR = positionOf(base[rc.upperBone(1)]);

    Reach::Input in;
    in.dt            = 20;
    in.active        = true;
    in.v2            = true;
    in.toward        = {0.f, 0.f, 1.f};
    in.facing        = {0.f, 0.f, 1.f};
    in.approachSpeed = 332.f;
    in.leadArmHint   = 1;
    in.free          = {true, true};
    // Chest-level asymmetric targets ~30 cm in front of shoulders.
    in.target[0]     = {true, true, {shL.x + 4.f, shL.y - 19.f, shL.z + 30.f}, {0.f, 0.f, -1.f}};
    in.target[1]     = {true, true, {shR.x - 4.f, shR.y - 10.f, shR.z + 30.f}, {0.f, 0.f, -1.f}};

    std::vector<Tempest::Matrix4x4> pose;
    for(int i = 0; i < 16; ++i) {
      rc.update(in);
      pose = base;
      rc.apply(pose.data(), pose.size());
      }
    require(poseIsFinite(pose), "Reach v2 pose must stay finite");

    Reach::Probe pr;
    rc.probe(pr);
    std::printf("[v2-stage3] Reach v2 [%s]: torso=(yaw=%.2f, pitch=%.2f) clav=(%.2f,%.2f) twist=(%.1f,%.1f) wrist=(%.1f,%.1f) gap=(%.2f,%.2f) curl=%.1f\n",
                useMpfb ? "MPFB" : "Gothic",
                double(pr.torsoYawDeg), double(pr.torsoPitchDeg),
                double(pr.clavicleDeg[0]), double(pr.clavicleDeg[1]),
                double(pr.forearmTwistDeg[0]), double(pr.forearmTwistDeg[1]),
                double(pr.wrist[0]), double(pr.wrist[1]),
                double(pr.gap[0]), double(pr.gap[1]), double(pr.curl[1]));
    require(std::abs(pr.torsoYawDeg) > 1.0f && std::abs(pr.torsoYawDeg) <= 8.1f,
            "v2 upper torso must turn gently toward wall (<= 8 deg)");
    require(pr.torsoPitchDeg > 1.5f && pr.torsoPitchDeg <= 6.1f,
            "v2 upper torso must pitch gently into wall");
    require(pr.clavicleDeg[0] > 0.5f && pr.clavicleDeg[0] <= 12.1f &&
            pr.clavicleDeg[1] > 0.5f && pr.clavicleDeg[1] <= 12.1f,
            "v2 clavicles must share shoulder protraction (<= 12 deg)");
    require(pr.wrist[0] <= 55.5f && pr.wrist[1] <= 55.5f,
            "v2 wrist extension must stay <= 55 deg");
    require(pr.forearmTwistDeg[0] > 5.f && pr.forearmTwistDeg[1] > 5.f,
            "v2 must distribute axial pronation/supination twist onto forearm (50/50)");
    require(std::abs(pr.gap[0]) < 1.5f && std::abs(pr.gap[1]) < 1.5f,
            "v2 palm gap must remain accurate on wall after forearm twist");
    require(pr.curl[1] >= 12.f && pr.curl[1] <= 24.f,
            "v2 fingers must keep natural ~18 deg curl instead of flat shovel");
    near(rc.openHandWeight(1), 0.65f * rc.weight(1), 1.e-3f,
         "RenderRig openHandWeight must retain slight finger curl in v2");
    }
  }

void testWallStopV2MomentumBrakePhases() {
  // AAA Wall-Stop v2: entering stop from a run (>=170 cm/s) absorbs forward momentum via pelvis drop + cushion
  // shift back (with feet locked to floor via 2-bone leg IK) and forward torso pitch, then automatically releases
  // hands and rebounds cleanly back into calm 0 deg Idle even while the player keeps holding W.
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  Reach rc;
  rc.setSkeleton(&sk);
  const auto obj  = at(0, 0, 0);
  const auto base = makeWorldPose(sk, obj);
  const Tempest::Vec3 shL   = positionOf(base[rc.upperBone(0)]);
  const Tempest::Vec3 shR   = positionOf(base[rc.upperBone(1)]);
  const Tempest::Vec3 footL = positionOf(base[rc.footBone(0)]);
  const Tempest::Vec3 footR = positionOf(base[rc.footBone(1)]);

  Reach::Input in;
  in.dt            = 20;
  in.active        = true;
  in.v2            = true;
  in.toward        = {0.f, 0.f, 1.f};
  in.facing        = {0.f, 0.f, 1.f};
  in.approachSpeed = 332.f;
  in.stopping      = false;
  in.leadArmHint   = 1;
  in.free          = {true, true};
  in.target[0]     = {true, true, {shL.x + 4.f, shL.y - 19.f, shL.z + 30.f}, {0.f, 0.f, -1.f}};
  in.target[1]     = {true, true, {shR.x - 4.f, shR.y - 10.f, shR.z + 30.f}, {0.f, 0.f, -1.f}};

  // Approach for 160 ms so hands are up before wall_stop triggers.
  for(int i = 0; i < 8; ++i) {
    rc.update(in);
    auto pose = base;
    rc.apply(pose.data(), pose.size());
    }

  // Trigger wall_stop and KEEP holding W (in.active = true, in.stopping = true) for 600 ms.
  in.stopping = true;
  float peakPitch = 0.f, peakDrop = 0.f, peakBack = 0.f, maxFootDrift = 0.f;
  float settledPitch = 0.f, settledWeight = 1.f;
  for(int i = 0; i < 30; ++i) {
    in.approachSpeed = std::max(0.f, 332.f - float(i) * 30.f);
    rc.update(in);
    auto pose = base;
    rc.apply(pose.data(), pose.size());
    const float dL = (positionOf(pose[rc.footBone(0)]) - footL).length();
    const float dR = (positionOf(pose[rc.footBone(1)]) - footR).length();
    maxFootDrift = std::max({maxFootDrift, dL, dR});
    Reach::Probe pr;
    rc.probe(pr);
    if(i <= 10) {
      peakPitch = std::max(peakPitch, pr.torsoPitchDeg);
      peakDrop  = std::max(peakDrop,  pr.pelvisDropCm);
      peakBack  = std::max(peakBack,  pr.pelvisBackCm);
      }
    if(i == 29) {
      settledPitch  = pr.torsoPitchDeg;
      settledWeight = std::max(pr.weight[0], pr.weight[1]);
      }
    }
  std::printf("[v2-stage3] AAA Wall-Stop: peakPitch=%.2f deg pelvis=(drop=%.2f cm, back=%.2f cm) footDrift=%.3f cm -> settled=(pitch=%.2f, w=%.2f)\n",
              double(peakPitch), double(peakDrop), double(peakBack), double(maxFootDrift),
              double(settledPitch), double(settledWeight));
  require(peakPitch >= 9.0f && peakPitch <= 12.1f,
          "AAA Wall-Stop phase 1 must absorb run momentum into 9-12 deg forward torso pitch");
  require(peakDrop >= 3.5f && peakDrop <= 5.0f && peakBack >= 2.0f,
          "AAA Wall-Stop phase 1 must drop pelvis and cushion back away from wall");
  require(maxFootDrift < 0.25f,
          "AAA Wall-Stop pelvis absorb must keep both feet pinned to the ground via 2-bone leg IK");
  require(settledWeight < 0.01f && std::abs(settledPitch) < 0.1f,
          "AAA Wall-Stop must release hands and settle into calm 0 deg Idle even while W stays held");
  }

void testFlinchV2BoneRoleAndShoulderDip() {
  // Flinch must resolve Spine/Chest/Head via BoneRole on Gothic, Mixamo and MPFB (no BIP01 hardcoding),
  // and Bump::ShoulderDip must produce a compact shoulder turn instead of a stiff backward concrete bounce.
  const struct {
    zenkit::ModelHierarchy hier;
    const char*            name;
    } cases[] = {
      {fullGothicHumanHierarchy(), "HUMANS.MDS"},
      {mixamoHumanHierarchy(),     "MIXAMO_FLINCH.GLB"},
      {mpfbWithTwistHierarchy(),   "MPFB_FLINCH.GLB"},
    };
  for(const auto& c : cases) {
    Skeleton sk(asset::fromZenKit(c.hier), nullptr, c.name);
    Flinch fl;
    fl.setSkeleton(&sk);
    require(fl.isValid(), "Flinch must initialize via BoneRole on Gothic/Mixamo/MPFB");

    Flinch::Bump dip;
    dip.kind     = Flinch::Bump::ShoulderDip;
    dip.normal   = {0.f, 0.f, -1.f};
    dip.strength = 0.85f;
    fl.bump(dip, {0.f, 0.f, 1.f});

    float peakTwist = 0.f, peakPitch = 0.f;
    for(int i = 0; i < 12; ++i) {
      fl.update({{0.f, 0.f, 1.f}, false, 20});
      Flinch::Probe pr;
      fl.probe(pr);
      peakTwist = std::max(peakTwist, std::abs(pr.bumpTwist));
      peakPitch = std::max(peakPitch, std::abs(pr.bumpPitch));
      }
    require(peakTwist >= 5.0f && peakPitch <= 9.0f,
            "ShoulderDip must favor crisp shoulder twist over large backward trunk pitch");
    }
  }

void testFallV2PureHelpersAndDeathFade() {
  // Smooth height-graded knockOff impulse shares (no "felled tree" abrupt cut).
  near(RagdollFall::knockOffShare(BoneRole::Chest),      1.00f, 1.e-4f, "Chest knockOff share");
  near(RagdollFall::knockOffShare(BoneRole::Spine),      0.85f, 1.e-4f, "Spine knockOff share");
  near(RagdollFall::knockOffShare(BoneRole::Pelvis),     0.55f, 1.e-4f, "Pelvis knockOff share");
  near(RagdollFall::knockOffShare(BoneRole::LeftThigh),  0.25f, 1.e-4f, "Thigh knockOff share");
  near(RagdollFall::knockOffShare(BoneRole::LeftCalf),   0.00f, 1.e-4f, "Calf knockOff share");

  // Natural staggered death / unconscious tone fade timings (spec 4.4).
  float dur = 0, tScale = 0, hz = 0, damp = 0;
  RagdollFall::deathFadeParams(BoneRole::LeftThigh, dur, tScale, hz, damp);
  near(dur, 0.12f, 1.e-4f, "death fade legs duration");
  near(tScale, 0.5f, 1.e-4f, "death fade torque scale");
  near(hz, 4.0f, 1.e-4f, "death fade frequency");
  near(damp, 1.0f, 1.e-4f, "death fade damping");
  RagdollFall::deathFadeParams(BoneRole::LeftUpperArm, dur, tScale, hz, damp);
  near(dur, 0.25f, 1.e-4f, "death fade arms duration");
  RagdollFall::deathFadeParams(BoneRole::Chest, dur, tScale, hz, damp);
  near(dur, 0.35f, 1.e-4f, "death fade torso duration");
  RagdollFall::deathFadeParams(BoneRole::Head, dur, tScale, hz, damp);
  near(dur, 0.40f, 1.e-4f, "death fade neck/head duration");

  // Ballistic parabola point p(t) = p0 + v*t + 0.5*g*t^2.
  const auto p = RagdollFall::parabolaPoint(JPH::Vec3(0.f, 1.5f, 0.f), JPH::Vec3(0.f, 0.f, 2.f), 0.35f);
  near(p.GetZ(), 0.70f, 1.e-4f, "parabola Z displacement");
  near(p.GetY(), 1.5f - 0.5f * 9.81f * 0.35f * 0.35f, 1.e-4f, "parabola Y drop");
  }

void testFallV2ProceduralBraceFrontAndCompliance() {
  // Stage 4: procedural FallController works with ZERO S_BRACE_* clips:
  // ballistic predictor finds floor, arms reach with 7 Hz / zeta 0.9, then switch on touch to
  // overdamped shock absorber (5 Hz, zeta 1.3) with smooth torque decay and safe headImpact.
  V2Guard v2(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);

  const auto obj  = at(0, 8, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj);
  require(rig && rig->valid(), "v2 dynamic ragdoll must build");

  rig->knockOff({0.f, 0.f, 1.f}, 55.f);
  require(rig->braceProcedural(RagdollBrace::Kind::Front), "braceProcedural(Front) must activate without clips");

  bool sawPredicted   = false;
  bool sawPreContact  = false;
  bool sawOverdamped  = false;
  bool sawArmTouched  = false;
  float peakTouchNm   = 0.f;
  float finalArmNm    = 1.f;
  for(int step = 0; step < 120; ++step) {
    world.tick(17);
    const auto fp = rig->fallProbe();
    if(fp.predictedHit && fp.timeToHit >= 0.f && fp.timeToHit <= 0.65f)
      sawPredicted = true;
    for(size_t s = 0; s < 2; ++s) {
      if(!fp.armTouched[s] && fp.armHz[s] > 6.5f && fp.armHz[s] < 7.5f && fp.armDamping[s] > 0.85f && fp.armDamping[s] < 0.95f)
        sawPreContact = true;
      if(fp.armTouched[s]) {
        sawArmTouched = true;
        peakTouchNm = std::max(peakTouchNm, fp.armTorqueNm[s]);
        if(fp.armHz[s] > 4.5f && fp.armHz[s] < 5.5f && fp.armDamping[s] >= 1.25f)
          sawOverdamped = true;
        }
      }
    if(step == 119)
      finalArmNm = std::max(fp.armTorqueNm[0], fp.armTorqueNm[1]);
    }

  std::vector<Tempest::Matrix4x4> outPose(sk.nodes.size(), Tempest::Matrix4x4::mkIdentity());
  require(rig->getPose(outPose) && poseIsFinite(outPose), "procedural fall pose must stay finite");

  RagdollBrace::Report rep;
  require(rig->braceReport(rep), "braceReport must be populated by FallController");
  std::printf("[v2-stage4] Front fall: pred=%d touch=%d overdamped=%d handMs=(%.0f,%.0f) torsoMs=%.0f headImpact=%.2f m/s finalArmNm=%.2f\n",
              int(sawPredicted), int(sawArmTouched), int(sawOverdamped),
              double(rep.handMs[0]), double(rep.handMs[1]), double(rep.torsoMs),
              double(rep.headImpact), double(finalArmNm));
  require(sawPredicted,  "ballistic predictor must find floor during front fall");
  require(sawPreContact, "arms must drive at 7 Hz / zeta 0.9 before contact");
  require(sawArmTouched, "at least one arm must reach and contact the floor");
  require(sawOverdamped, "arms must switch to overdamped 5 Hz / zeta 1.3 shock absorber on contact");
  require(finalArmNm < 0.05f, "arm compliance torque must smoothly decay to 0 after contact");
  require(rep.headImpact < 2.5f, "front procedural brace must keep headImpact < 2.5 m/s");
  }

void testFallV2BackFallChinTuckProtectsHead() {
  // Stage 4: back fall activates Chin Tuck and protects the head (< 2.5 m/s headImpact on flat ground).
  V2Guard v2(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);

  auto runBackFall = [&](bool procedural) {
    CollisionWorld world;
    auto floor = addFlatFloor(world);
    const auto obj  = at(0, 8, 0);
    const auto pose = makeWorldPose(sk, obj);
    auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj);
    require(rig && rig->valid(), "back-fall ragdoll must build");
    rig->knockOff({0.f, 0.f, -1.f}, 60.f);
    require(rig->braceProcedural(procedural ? RagdollBrace::Kind::Back : RagdollBrace::Kind::None),
            "back-fall controller must attach");
    bool sawChinTuck = false;
    for(int step = 0; step < 120; ++step) {
      world.tick(17);
      if(rig->fallProbe().chinTuckActive)
        sawChinTuck = true;
      }
    RagdollBrace::Report rep;
    require(rig->braceReport(rep), "back-fall report must be valid");
    if(procedural)
      std::printf("[v2-stage4] Back fall detail: handMs=(%.0f,%.0f) armMs=(%.0f,%.0f) torsoMs=%.0f\n",
                  double(rep.handMs[0]), double(rep.handMs[1]),
                  double(rep.armMs[0]), double(rep.armMs[1]), double(rep.torsoMs));
    return std::pair<float, bool>{rep.headImpact, sawChinTuck};
    };

  const auto [unprotHead, unprotChin] = runBackFall(false);
  const auto [bracedHead, bracedChin] = runBackFall(true);
  std::printf("[v2-stage4] Back fall headImpact: unprotected=%.2f m/s vs FallController=%.2f m/s (chinTuck=%d)\n",
              double(unprotHead), double(bracedHead), int(bracedChin));
  require(!unprotChin && bracedChin, "Chin Tuck must activate on back fall");
  require(bracedHead < 2.5f, "Back fall with Chin Tuck must keep headImpact < 2.5 m/s on flat ground");
  }

void testFallV2WorksOnMixamoAndMpfbWithoutClips() {
  // Stage 4: FallController works on Mixamo and MPFB/UE skeletons with zero BIP01 names and zero S_BRACE_* clips.
  V2Guard v2(true);
  const struct {
    zenkit::ModelHierarchy hier;
    const char*            name;
    } cases[] = {
      {mixamoHumanHierarchy(), "MIXAMO_FALL.GLB"},
      {mpfbHumanHierarchy(),   "MPFB_FALL.GLB"},
    };
  for(const auto& c : cases) {
    Skeleton sk(asset::fromZenKit(c.hier), nullptr, c.name);
    HitZones zones;
    zones.setSkeleton(&sk);
    CollisionWorld world;
    auto floor = addFlatFloor(world);
    const auto obj  = at(0, 8, 0);
    const auto pose = makeWorldPose(sk, obj);
    auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj);
    require(rig && rig->valid(), "non-BIP01 ragdoll must build");
    rig->knockOff({0.f, 0.f, 1.f}, 55.f);
    require(rig->braceProcedural(RagdollBrace::Kind::Front),
            "braceProcedural must succeed on Mixamo/MPFB without BIP01 names or S_BRACE_* clips");
    bool sawPred = false, sawTouch = false;
    for(int step = 0; step < 100; ++step) {
      world.tick(17);
      const auto fp = rig->fallProbe();
      sawPred  |= fp.predictedHit;
      sawTouch |= fp.armTouched[0] || fp.armTouched[1];
      }
    std::vector<Tempest::Matrix4x4> outPose(sk.nodes.size(), Tempest::Matrix4x4::mkIdentity());
    require(rig->getPose(outPose) && poseIsFinite(outPose), "non-BIP01 procedural fall pose must stay finite");
    require(sawPred && sawTouch, "non-BIP01 FallController must predict ground and reach with arms");
    }
  }

void testFallV2EndBraceEarlyDeathTransition() {
  // Stage 4: death / unconscious mid-fall immediately cancels FallController and switches to natural staggered death fade.
  V2Guard v2(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);
  const auto obj  = at(0, 8, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj);
  require(rig && rig->valid(), "death-transition ragdoll must build");

  rig->knockOff({0.f, 0.f, 1.f}, 55.f);
  require(rig->braceProcedural(RagdollBrace::Kind::Front), "braceProcedural must start");
  for(int step = 0; step < 10; ++step)
    world.tick(17);
  require(rig->fallProbe().active, "FallController must be active before early death");

  rig->endBrace();
  require(!rig->fallProbe().active, "endBrace must immediately deactivate FallController in the same step");
  for(int step = 0; step < 90; ++step)
    world.tick(17);
  std::vector<Tempest::Matrix4x4> outPose(sk.nodes.size(), Tempest::Matrix4x4::mkIdentity());
  require(rig->getPose(outPose) && poseIsFinite(outPose), "post-death natural fade must stay finite");
  }

void testFallV2WallContactPrediction() {
  // Stage 4: thrown toward a nearby wall, ballistic predictor detects the vertical wall (not just floor).
  V2Guard v2(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);
  auto wall  = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(4.f, 2.5f, 0.25f)),
                                      at(0, 150, 95), 0.75f, DynamicWorld::C_Landscape);
  require(wall != nullptr, "wall must build");

  const auto obj  = at(0, 8, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj);
  require(rig && rig->valid(), "wall-fall ragdoll must build");
  rig->knockOff({0.f, 0.f, 1.f}, 75.f);
  require(rig->braceProcedural(RagdollBrace::Kind::Front), "wall braceProcedural must start");

  bool sawPredicted = false, sawArmTouch = false;
  for(int step = 0; step < 90; ++step) {
    world.tick(17);
    const auto fp = rig->fallProbe();
    sawPredicted |= fp.predictedHit;
    sawArmTouch  |= fp.armTouched[0] || fp.armTouched[1];
    }
  require(sawPredicted && sawArmTouch, "wall-throw FallController must predict wall/ground and brace with arms");
  }

void testAnatomicalJointAxesAndLimitsAllRigs() {
  // Verify that on v2 merged humanoid rigs (Gothic, Mixamo, MPFB where Toe/Finger/Jaw are merged
  // into Foot/Hand/Head), every joint builds orthonormal non-degenerate axes and realistic human ROM:
  // Foot axis stays along forward (not collinear -up), Hand twist <= 15 deg, Neck+Head twist <= 48 deg.
  const struct {
    zenkit::ModelHierarchy hier;
    const char*            name;
    } cases[] = {
      {fullGothicHumanHierarchy(), "HUMANS.MDS"},
      {mixamoHumanHierarchy(),     "MIXAMO_ROM.GLB"},
      {mpfbHumanHierarchy(),       "MPFB_ROM.GLB"},
    };
  constexpr float radToDeg = 180.f / Pi;
  for(const auto& c : cases) {
    Skeleton sk(asset::fromZenKit(c.hier), nullptr, c.name);
    const auto roles = RagdollRig::classifyBones(sk);
    const auto axes  = RagdollRig::computeBodyAxes(sk, roles);
    require(axes.valid, "humanoid BodyAxes must be valid");

    // Build merged v2 PartMeta table (mirrors Ragdoll::Impl::schema).
    std::vector<RagdollRig::PartMeta> meta;
    std::vector<int> boneToPart(sk.nodes.size(), -1);
    for(size_t b = 0; b < sk.nodes.size(); ++b) {
      size_t host = size_t(-1);
      if(roles[b] == BoneRole::Count || roles[b] == BoneRole::Root)
        continue;
      if(RagdollRig::shouldMergeBoneV2(sk, roles, b, host))
        continue;
      RagdollRig::PartMeta pm;
      pm.role = roles[b];
      const auto* m = sk.tr[b].data();
      pm.bind = JPH::Mat44(JPH::Vec4(m[0], m[1], m[2], 0), JPH::Vec4(m[4], m[5], m[6], 0),
                           JPH::Vec4(m[8], m[9], m[10], 0), JPH::Vec4(m[12] * .01f, m[13] * .01f, m[14] * .01f, 1));
      boneToPart[b] = int(meta.size());
      meta.push_back(pm);
      }
    for(size_t b = 0; b < sk.nodes.size(); ++b) {
      if(boneToPart[b] < 0)
        continue;
      size_t p = sk.nodes[b].parent;
      while(p < sk.nodes.size() && boneToPart[p] < 0)
        p = sk.nodes[p].parent;
      meta[size_t(boneToPart[b])].parent = p < sk.nodes.size() ? boneToPart[p] : -1;
      }

    bool checkedFoot = false, checkedHand = false, checkedNeck = false, checkedHead = false;
    for(size_t i = 0; i < meta.size(); ++i) {
      if(meta[i].parent < 0)
        continue;
      JPH::SwingTwistConstraintSettings joint;
      if(!RagdollRig::buildHumanoidJoint(joint, i, meta, axes))
        continue;
      require(std::abs(joint.mTwistAxis1.Dot(joint.mPlaneAxis1)) < 1.e-4f, "twistAxis1 and planeAxis1 must be orthogonal");
      require(std::abs(joint.mTwistAxis2.Dot(joint.mPlaneAxis2)) < 1.e-4f, "twistAxis2 and planeAxis2 must be orthogonal");

      const float maxTwistDeg = std::max(std::abs(joint.mTwistMinAngle), std::abs(joint.mTwistMaxAngle)) * radToDeg;
      if(meta[i].role == BoneRole::LeftFoot || meta[i].role == BoneRole::RightFoot) {
        checkedFoot = true;
        // Foot axis must stay horizontal-forward (NOT -axes.up collinear with axes.up!).
        require(std::abs(joint.mTwistAxis2.Dot(axes.forward)) > 0.90f, "Foot twist axis must align with forward even with merged Toe");
        require(std::abs(joint.mPlaneAxis2.Dot(axes.up)) > 0.90f,      "Foot plane axis must align with up for sagittal flexion");
        require(maxTwistDeg <= 10.5f, "Foot axial twist limit must stay <= 10 deg");
        require(joint.mPlaneHalfConeAngle * radToDeg <= 29.f, "Foot sagittal half-cone must stay <= 28 deg");
        }
      if(meta[i].role == BoneRole::LeftHand || meta[i].role == BoneRole::RightHand) {
        checkedHand = true;
        require(maxTwistDeg <= 15.5f, "Hand wrist twist limit must stay <= 15 deg");
        }
      if(meta[i].role == BoneRole::Neck) {
        checkedNeck = true;
        require(maxTwistDeg <= 22.5f, "Neck twist limit must stay <= 22 deg");
        }
      if(meta[i].role == BoneRole::Head) {
        checkedHead = true;
        require(maxTwistDeg <= 26.5f, "Head twist limit must stay <= 26 deg");
        }
      }
    require(checkedFoot && checkedHand && checkedNeck && checkedHead,
            "All rigs must validate Foot, Hand, Neck, and Head anatomical joints");
    }

  // Gaze::clear() must immediately release any prior look yaw/weight (prevents 180 deg neck twist in BS_LIE).
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  Gaze gaze;
  gaze.setSkeleton(&sk);
  require(gaze.isValid(), "Gaze must initialize on Gothic humanoid");
  Gaze::Input in;
  in.active  = true;
  in.source  = Gaze::Source::Attention;
  in.forward = {0.f, 0.f, 1.f};
  in.target  = {120.f, 150.f, 80.f};
  in.dt      = 100;
  gaze.update(in);
  require(!gaze.isIdle() && gaze.isActive(), "Gaze must become active when tracking a target");
  gaze.clear();
  require(gaze.isIdle() && !gaze.isActive(), "Gaze::clear() must zero gaze weight and tracking immediately");
  }

void testNoBrokenJointsDuringHardFallsAndDrops() {
  // Across front, back, side falls and a 2.5 m drop onto flat stone, Jolt's tightened anatomical cones
  // and 10/8 dynamic solver iterations must keep every joint within strict angular tolerance.
  V2Guard v2(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);

  const struct {
    const char*        label;
    float              startYCm;
    Tempest::Vec3      throwDir;
    float              throwNs;
    RagdollBrace::Kind kind;
    } scenarios[] = {
      {"front",    8.f,   {0.f, 0.f,  1.f}, 60.f, RagdollBrace::Kind::Front},
      {"back",     8.f,   {0.f, 0.f, -1.f}, 60.f, RagdollBrace::Kind::Back},
      {"side",     8.f,   {1.f, 0.f,  0.f}, 60.f, RagdollBrace::Kind::Right},
      {"drop2.5m", 250.f, {0.f, 0.f,  1.f}, 30.f, RagdollBrace::Kind::Front},
    };

  for(const auto& sc : scenarios) {
    CollisionWorld world;
    auto floor = addFlatFloor(world);
    const auto obj  = at(0, sc.startYCm, 0);
    const auto pose = makeWorldPose(sk, obj);
    auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj);
    require(rig && rig->valid(), "ROM-audit ragdoll must build");
    rig->knockOff(sc.throwDir, sc.throwNs);
    require(rig->braceProcedural(sc.kind), "ROM-audit procedural brace must start");

    float peakErr = 0.f;
    float settledErr = 0.f;
    std::string worstName;
    for(int step = 0; step < 120; ++step) {
      world.tick(17);
      const auto jp = rig->jointLimitProbe();
      if(jp.maxViolationDeg > peakErr) {
        peakErr   = jp.maxViolationDeg;
        worstName = std::string(jp.worstPart);
        }
      if(step >= 90)
        settledErr = std::max(settledErr, jp.maxViolationDeg);
      }
    std::printf("[v2-rom] %s: peakViolation=%.2f deg (%s) settled=%.2f deg\n",
                sc.label, double(peakErr), worstName.c_str(), double(settledErr));
    require(peakErr < 10.0f,    "No joint may severely break its anatomical cone during impact (< 10 deg)");
    require(settledErr < 4.5f,  "All joints must settle cleanly inside their anatomical limits (< 4.5 deg)");
    }
  }

void testStage5DefaultV2EnabledAndPreGetupTransition() {
  // Stage 5: Active Ragdoll v2 is enabled by default (when OPENGOTHIC_ACTIVE_RAGDOLL_V2 != "0").
  const char* env = std::getenv("OPENGOTHIC_ACTIVE_RAGDOLL_V2");
  if(env == nullptr || env[0] == 0 || std::string_view(env) != "0")
    require(Ragdoll::activeRagdollV2(), "Active Ragdoll v2 must be enabled by default in Stage 5");

  V2Guard v2(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);
  CollisionWorld world;
  auto floor = addFlatFloor(world);

  const auto obj  = at(0, 8, 0);
  const auto pose = makeWorldPose(sk, obj);
  auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj);
  require(rig && rig->valid(), "pre-getup ragdoll must build");
  rig->knockOff({0.f, 0.f, -1.f}, 60.f);
  require(rig->braceProcedural(RagdollBrace::Kind::Back), "pre-getup procedural brace must attach");

  // Let the body fall and settle on the floor.
  for(int step = 0; step < 90; ++step)
    world.tick(17);

  // Measure limb pose before Pre-Getup, then start Pre-Getup toward the canonical bind/model pose.
  std::vector<Tempest::Matrix4x4> beforePose(sk.nodes.size(), Tempest::Matrix4x4::mkIdentity());
  require(rig->getPose(beforePose) && poseIsFinite(beforePose), "settled pre-getup pose must be finite");

  require(!rig->preGetupActive() && !rig->preGetupReady(), "pre-getup must start inactive");
  require(rig->startPreGetup(sk.tr.data(), sk.tr.size(), 0.18f), "startPreGetup must succeed");
  require(rig->preGetupActive() && !rig->preGetupReady(), "pre-getup must be active and not immediately ready");

  // Brace report must remain preserved across Pre-Getup handoff.
  RagdollBrace::Report rep;
  require(rig->braceReport(rep) && rep.kind == RagdollBrace::Kind::Back,
          "braceReport must be preserved during Pre-Getup");

  // Advance 0.20 s (12 ticks @ 17 ms) and confirm readiness + finite bounded joints.
  float maxJointErr = 0.f;
  for(int step = 0; step < 12; ++step) {
    world.tick(17);
    maxJointErr = std::max(maxJointErr, rig->jointLimitProbe().maxViolationDeg);
    }
  require(rig->preGetupReady(), "pre-getup must report ready after 0.18 s");
  std::vector<Tempest::Matrix4x4> afterPose(sk.nodes.size(), Tempest::Matrix4x4::mkIdentity());
  require(rig->getPose(afterPose) && poseIsFinite(afterPose), "post-pre-getup pose must stay finite");

  // Verify the physical tuck actually moved limbs cleanly while keeping joints intact.
  float maxMoveCm = 0.f;
  for(size_t b = 0; b < sk.nodes.size(); ++b) {
    const float dx = afterPose[b].at(3, 0) - beforePose[b].at(3, 0);
    const float dy = afterPose[b].at(3, 1) - beforePose[b].at(3, 1);
    const float dz = afterPose[b].at(3, 2) - beforePose[b].at(3, 2);
    maxMoveCm = std::max(maxMoveCm, std::sqrt(dx * dx + dy * dy + dz * dz));
    }
  std::printf("[v2-stage5] Pre-Getup 0.18s: ready=%d maxLimbTuck=%.1f cm maxJointErr=%.2f deg\n",
              int(rig->preGetupReady()), double(maxMoveCm), double(maxJointErr));
  require(maxMoveCm > 1.0f,  "Pre-Getup motors must physically tuck limbs toward the get-up clip");
  require(maxJointErr < 6.0f, "Pre-Getup must keep all joints strictly within anatomical limits");

  // An interrupting hit must cleanly cancel Pre-Getup.
  rig->addImpulse({0.f, 0.f, 25.f});
  require(!rig->preGetupActive(), "addImpulse must cancel active Pre-Getup");
  }

void testReachV2WaistTabletopPlacementAndLean() {
  // Stage 1 (Step 3 tails): waist-high tabletops (75..85 cm) trigger 12..16 deg forward torso pitch
  // and adaptive knee-flex pelvis drop so palms land squarely on the tabletop (gap <= 1 cm) with feet pinned.
  for(const bool useMpfb : {false, true}) {
    Skeleton sk(asset::fromZenKit(useMpfb ? mpfbWithTwistHierarchy() : fullGothicHumanHierarchy()),
                nullptr, useMpfb ? "MPFB_WAIST.GLB" : "HUMANS.MDS");
    Reach rc;
    rc.setSkeleton(&sk);
    require(rc.isValid(), "Reach must initialize for waist tabletop test");

    const auto obj   = at(0, 0, 0);
    const auto base  = makeWorldPose(sk, obj);
    const Tempest::Vec3 shL   = positionOf(base[rc.upperBone(0)]);
    const Tempest::Vec3 shR   = positionOf(base[rc.upperBone(1)]);
    const Tempest::Vec3 footL = positionOf(base[rc.footBone(0)]);
    const Tempest::Vec3 footR = positionOf(base[rc.footBone(1)]);

    // 80 cm high horizontal tabletop 24 cm ahead of body center.
    Reach::Input in;
    in.dt            = 20;
    in.active        = true;
    in.v2            = true;
    in.waist         = true;
    in.waistHeight   = 80.f;
    in.toward        = {0.f, 0.f, 1.f};
    in.facing        = {0.f, 0.f, 1.f};
    in.approachSpeed = 320.f;
    in.leadArmHint   = 1;
    in.free          = {true, true};
    in.target[0]     = {true, true, {shL.x + 2.f, 80.f, shL.z + 24.f}, {0.f, 1.f, 0.f}};
    in.target[1]     = {true, true, {shR.x - 2.f, 80.f, shR.z + 24.f}, {0.f, 1.f, 0.f}};

    std::vector<Tempest::Matrix4x4> pose;
    float maxFootDrift = 0.f;
    for(int i = 0; i < 16; ++i) {
      rc.update(in);
      pose = base;
      rc.apply(pose.data(), pose.size());
      const float dL = (positionOf(pose[rc.footBone(0)]) - footL).length();
      const float dR = (positionOf(pose[rc.footBone(1)]) - footR).length();
      maxFootDrift = std::max({maxFootDrift, dL, dR});
      }
    require(poseIsFinite(pose), "waist tabletop pose must stay finite");
    Reach::Probe pr;
    rc.probe(pr);
    std::printf("[traversal-stage1] Waist tabletop [%s]: pitch=%.2f deg drop=%.2f cm gap=(%.2f,%.2f) cm wrist=(%.1f,%.1f) footDrift=%.3f cm\n",
                useMpfb ? "MPFB" : "Gothic", double(pr.torsoPitchDeg), double(pr.pelvisDropCm),
                double(pr.gap[0]), double(pr.gap[1]), double(pr.wrist[0]), double(pr.wrist[1]), double(maxFootDrift));
    require(pr.waistActive, "waist tabletop reach must report waistActive");
    require(pr.torsoPitchDeg >= 12.0f && pr.torsoPitchDeg <= 16.0f,
            "waist tabletop reach must lean torso forward 12..16 deg");
    require(pr.planted[0] && pr.planted[1], "both palms must plant on the 80 cm tabletop");
    require(std::abs(pr.gap[0]) <= 1.0f && std::abs(pr.gap[1]) <= 1.0f,
            "tabletop palm gap must stay <= 1.0 cm");
    require(pr.wrist[0] <= 55.5f && pr.wrist[1] <= 55.5f,
            "tabletop wrist extension must stay <= 55 deg");
    require(maxFootDrift < 0.25f, "waist knee-flex drop must keep both feet pinned to floor");
    }
  }

void testReachV2CombatWallClearanceAndZeroDelayRelease() {
  // Stage 1 (Step 3 tails): combat stances (1H/2H/Bow/CBow) near a wall pull weapon arm(s) back 15..25 deg
  // toward chest, keep 1H torso upright (head clear of wall), and release with 0 ms delay on combatBusy.
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  const auto obj  = at(0, 0, 0);
  const auto base = makeWorldPose(sk, obj);
  const size_t headBone  = sk.findRole(BoneRole::Head);
  const size_t lHandBone = sk.findRole(BoneRole::LeftHand);
  const size_t rHandBone = sk.findRole(BoneRole::RightHand);

  const struct {
    Reach::CombatStance stance;
    const char*         label;
    bool                expectLeftPull;
    bool                expectRightPull;
    } cases[] = {
      {Reach::CombatStance::W1H,  "1H",   false, true},
      {Reach::CombatStance::W2H,  "2H",   true,  true},
      {Reach::CombatStance::Bow,  "Bow",  true,  true},
      {Reach::CombatStance::CBow, "CBow", true,  true},
    };

  for(const auto& c : cases) {
    Reach rc;
    rc.setSkeleton(&sk);
    require(rc.isValid(), "Reach must initialize for combat clearance test");

    Reach::Input in;
    in.dt           = 20;
    in.active       = false;
    in.v2           = true;
    in.toward       = {0.f, 0.f, 1.f};
    in.facing       = {0.f, 0.f, 1.f};
    in.combatStance = c.stance;
    in.combatBusy   = false;
    in.combatWall   = 1.0f;

    std::vector<Tempest::Matrix4x4> pose;
    for(int i = 0; i < 12; ++i) {
      rc.update(in);
      pose = base;
      rc.apply(pose.data(), pose.size());
      }
    require(poseIsFinite(pose), "combat pull-back pose must stay finite");
    Reach::Probe pr;
    rc.probe(pr);
    const float headDz  = positionOf(pose[headBone]).z  - positionOf(base[headBone]).z;
    const float lHandDz = positionOf(pose[lHandBone]).z - positionOf(base[lHandBone]).z;
    const float rHandDz = positionOf(pose[rHandBone]).z - positionOf(base[rHandBone]).z;
    std::printf("[traversal-stage1] Combat %s: pullW=%.2f deg=(%.1f,%.1f) pitch=%.1f headDz=%.1f handDz=(%.1f,%.1f)\n",
                c.label, double(pr.combatPullW), double(pr.combatPullDeg[0]), double(pr.combatPullDeg[1]),
                double(pr.torsoPitchDeg), double(headDz), double(lHandDz), double(rHandDz));
    require(pr.combatPullW > 0.99f, "combat pull-back must reach full weight near wall");
    if(c.expectLeftPull)
      require(pr.combatPullDeg[0] >= 15.f && pr.combatPullDeg[0] <= 25.f && lHandDz < -5.f,
              "left weapon arm must pull back 15..25 deg away from wall");
    else
      require(pr.combatPullDeg[0] == 0.f, "1H left free arm must not be pulled back");
    if(c.expectRightPull)
      require(pr.combatPullDeg[1] >= 15.f && pr.combatPullDeg[1] <= 25.f && rHandDz < -5.f,
              "right weapon arm must pull back 15..25 deg away from wall");
    if(c.stance == Reach::CombatStance::W1H)
      require(pr.torsoPitchDeg <= -6.f && headDz < -1.5f,
              "1H wall clearance must pitch torso upright so head moves back away from wall");

    // 0 ms instant release on attack/parade/dodge start: FIRST single tick with combatBusy = true.
    in.combatBusy = true;
    in.dt         = 17;
    rc.update(in);
    pose = base;
    rc.apply(pose.data(), pose.size());
    rc.probe(pr);
    require(pr.combatPullW == 0.f && pr.combatPullDeg[0] == 0.f && pr.combatPullDeg[1] == 0.f,
            "combatBusy must zero pull-back in 0 ms (first tick)");
    for(size_t b = 0; b < pose.size(); ++b)
      require((positionOf(pose[b]) - positionOf(base[b])).length() < 1.e-4f,
              "combatBusy must leave animation pose completely untouched on the first attack/parade/dodge tick");
    }
  }

void testTraversalStage2HighFallRagdollAndOutcomes() {
  // Stage 2: High-fall (> 5 m) spawns dynamic ragdoll with carried fall velocity, keeps procedural
  // RagdollFall active across long mid-air drops (6 m survivable + 15 m lethal), runs Pre-Getup
  // cleanly on survival, and transitions cleanly into staggered death fade on lethal landing.
  V2Guard v2(true);
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  HitZones zones;
  zones.setSkeleton(&sk);

  // Case A: 6 m survivable high fall (entered at 5 m fallen with v_y = -990.5 cm/s, 1.0 m above floor).
  for(const bool backFall : {false, true}) {
    CollisionWorld world;
    auto floor = addFlatFloor(world);
    const auto obj  = at(0, 100.f, 0);
    const auto pose = makeWorldPose(sk, obj);
    const Tempest::Vec3 vInit = {0.f, -990.5f, backFall ? -80.f : 80.f};
    auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, vInit);
    require(rig && rig->valid(), "6 m high-fall ragdoll must build");
    require(rig->braceProcedural(backFall ? RagdollBrace::Kind::Back : RagdollBrace::Kind::Front),
            "6 m high-fall procedural brace must activate");

    bool sawImpact = false;
    bool sawChinTuck = false;
    bool sawPred = false;
    for(int step = 0; step < 150; ++step) {
      world.tick(17);
      const auto fp = rig->fallProbe();
      if(fp.predictedHit)
        sawPred = true;
      if(fp.chinTuckActive)
        sawChinTuck = true;
      if(rig->takeImpactSpeed() > 0.f)
        sawImpact = true;
      }

    std::vector<Tempest::Matrix4x4> outPose(sk.nodes.size(), Tempest::Matrix4x4::mkIdentity());
    require(rig->getPose(outPose) && poseIsFinite(outPose), "6 m high-fall settled pose must stay finite");
    RagdollBrace::Report rep;
    require(rig->braceReport(rep), "6 m high-fall brace report must be valid");
    std::printf("[traversal-stage2] 6m %s fall: impact=%d pred=%d chinTuck=%d handMs=(%.0f,%.0f) torsoMs=%.0f headImpact=%.2f m/s\n",
                backFall ? "back" : "front", int(sawImpact), int(sawPred), int(sawChinTuck),
                double(rep.handMs[0]), double(rep.handMs[1]), double(rep.torsoMs), double(rep.headImpact));
    require(sawImpact, "6 m high fall must register ground impact");
    require(sawPred, "6 m high fall must run ballistic floor prediction");
    if(backFall)
      require(sawChinTuck, "6 m back high fall must engage Chin Tuck");

    // Stage 5 Pre-Getup (0.18 s) after surviving the 6 m fall.
    const auto standPose = makeWorldPose(sk, at(0, 0, 0));
    require(rig->startPreGetup(standPose.data(), standPose.size(), 0.18f),
            "survived 6 m high fall must accept startPreGetup");
    for(int step = 0; step < 14; ++step)
      world.tick(17);
    require(rig->preGetupReady(), "survived 6 m high fall must finish 0.18 s Pre-Getup");
    require(rig->getPose(outPose) && poseIsFinite(outPose), "Pre-Getup pose after 6 m fall must stay finite");
    }

  // Case B: 15 m lethal high fall (entered at 5 m fallen, 10 m remaining = ~0.75 s free fall).
  {
    CollisionWorld world;
    auto floor = addFlatFloor(world);
    const auto obj  = at(0, 1000.f, 0);
    const auto pose = makeWorldPose(sk, obj);
    auto rig = world.createRagdoll(sk, zones, pose.data(), pose.size(), obj, {0.f, -990.5f, 60.f});
    require(rig && rig->valid(), "15 m lethal high-fall ragdoll must build");
    require(rig->braceProcedural(RagdollBrace::Kind::Front), "15 m high-fall procedural brace must activate");

    bool activeAtMidAir = false;
    bool landed = false;
    float landTimeS = 0.f;
    for(int step = 0; step < 180; ++step) {
      world.tick(17);
      const float tS = float(step + 1) * 0.017f;
      if(step == 34) // ~0.60 s mid-air free-fall before impact (~0.75 s)
        activeAtMidAir = rig->fallProbe().active;
      if(!landed && rig->takeImpactSpeed() > 0.f) {
        landed = true;
        landTimeS = tS;
        // Lethal damageFall -> onNoHealth(true, HS_Dead) -> endBrace() starts staggered death fade.
        rig->endBrace();
        }
      }
    std::vector<Tempest::Matrix4x4> outPose(sk.nodes.size(), Tempest::Matrix4x4::mkIdentity());
    require(rig->getPose(outPose) && poseIsFinite(outPose), "15 m lethal fall corpse pose must stay finite");
    std::printf("[traversal-stage2] 15m lethal fall: activeAt0.6s=%d landed=%d landT=%.2fs finalFallActive=%d\n",
                int(activeAtMidAir), int(landed), double(landTimeS), int(rig->fallProbe().active));
    require(activeAtMidAir, "15 m high fall must keep RagdollFall active across mid-air free-fall (>0.6 s)");
    require(landed && landTimeS >= 0.65f, "15 m high fall must land after free-fall duration");
    require(!rig->fallProbe().active, "endBrace() on lethal landing must finish death fade cleanly");
    }
  }

void testTraversalStage3ExternalLedgeHands() {
  // Stage 3: Reach v2 external world targets (FrontLedge) pin 1 palm for Vault and 2 palms for MantleMid
  // with gap <= 1 cm, per-arm independent weights, and zero unwanted torso/pelvis wall-stop brake.
  Skeleton sk(asset::fromZenKit(fullGothicHumanHierarchy()), nullptr, "HUMANS.MDS");
  const auto obj  = at(0, 0, 0);
  const auto base = makeWorldPose(sk, obj);

  for(const bool singleHandVault : {true, false}) {
    Reach rc;
    rc.setSkeleton(&sk);
    require(rc.isValid(), "Reach must initialize for traversal external hands test");

    const Tempest::Vec3 shL = positionOf(base[rc.upperBone(0)]);
    const Tempest::Vec3 shR = positionOf(base[rc.upperBone(1)]);

    Reach::Input in;
    in.dt       = 20;
    in.active   = true;
    in.v2       = true;
    in.external = true;
    in.toward   = {0.f, 0.f, 1.f};
    in.facing   = {0.f, 0.f, 1.f};
    // Place FrontLedge ~135 cm high, 32 cm in front of shoulders.
    const float ledgeY = shR.y - 12.f;
    in.free[0]   = !singleHandVault;
    in.free[1]   = true;
    in.target[0] = {!singleHandVault, true, {shL.x, ledgeY, shL.z + 32.f}, {0.f, 1.f, 0.f}};
    in.target[1] = {true,             true, {shR.x, ledgeY, shR.z + 32.f}, {0.f, 1.f, 0.f}};

    std::vector<Tempest::Matrix4x4> pose;
    for(int i = 0; i < 8; ++i) {
      rc.update(in);
      pose = base;
      rc.apply(pose.data(), pose.size());
      }
    require(poseIsFinite(pose), "traversal external hand pose must stay finite");
    Reach::Probe pr;
    rc.probe(pr);
    std::printf("[traversal-stage3] External %s: w=(%.2f,%.2f) planted=(%d,%d) gap=(%.2f,%.2f) cm brakePitch=%.2f\n",
                singleHandVault ? "Vault-1H" : "Mantle-2H",
                double(rc.weight(0)), double(rc.weight(1)),
                int(pr.planted[0]), int(pr.planted[1]),
                double(pr.gap[0]), double(pr.gap[1]), double(pr.torsoPitchDeg));
    require(rc.weight(1) > 0.99f && pr.planted[1] && std::abs(pr.gap[1]) <= 1.0f,
            "active traversal support hand must plant cleanly on FrontLedge (gap <= 1 cm)");
    if(singleHandVault) {
      require(rc.weight(0) == 0.f && !pr.planted[0],
              "1-hand Vault must keep the non-supporting arm completely free (weight == 0)");
      } else {
      require(rc.weight(0) > 0.99f && pr.planted[0] && std::abs(pr.gap[0]) <= 1.0f,
              "2-hand MantleMid must plant both palms cleanly on FrontLedge (gap <= 1 cm)");
      }
    require(std::abs(pr.torsoPitchDeg) < 0.05f && pr.pelvisDropCm < 0.05f,
            "external traversal mode must not trigger wall-stop torso pitch or pelvis drop");
    }
  }

} // namespace

int main() {
  try {
    testStage5DefaultV2EnabledAndPreGetupTransition();
    testV2HumanoidMergedRigAndMassRatios();
    testV2PreCreatedJointsNoRecreation();
    testNonBip01HumanoidRig(mixamoHumanHierarchy(), "MIXAMO_HUMANOID.GLB");
    testNonBip01HumanoidRig(mpfbHumanHierarchy(),   "MPFB_HUMANOID.GLB");
    testV2BraceCompatibilityOnGothicAndMixamo();
    testV2QuadrupedNotTreatedAsHumanoid();
    testRecoveryYawMatchesLyingBody();
    testLivePdUpperBodyActivationAndToneGradient();
    testLivePdChestHitWhiplashAndMeleeStiffness();
    testLivePdComboSeriesAndLegHit();
    testLivePdVelocityFeedforwardTracking();
    testLivePdStabilityAt30HzAnd60Hz();
    testLivePdObstacleSafetyTimeout();
    testLivePdFourFightersCpuBudget();
    testReachV2BoneRoleAndTwistDiscovery();
    testReachV2WarnDistanceAndBentGuardElbow();
    testReachV2AsymmetryAngleWalkAndStagger();
    testReachV2TorsoClavicleTwistWristAndFingers();
    testWallStopV2MomentumBrakePhases();
    testFlinchV2BoneRoleAndShoulderDip();
    testFallV2PureHelpersAndDeathFade();
    testFallV2ProceduralBraceFrontAndCompliance();
    testFallV2BackFallChinTuckProtectsHead();
    testFallV2WorksOnMixamoAndMpfbWithoutClips();
    testFallV2EndBraceEarlyDeathTransition();
    testFallV2WallContactPrediction();
    testAnatomicalJointAxesAndLimitsAllRigs();
    testNoBrokenJointsDuringHardFallsAndDrops();
    testReachV2WaistTabletopPlacementAndLean();
    testReachV2CombatWallClearanceAndZeroDelayRelease();
    testTraversalStage2HighFallRagdollAndOutcomes();
    testTraversalStage3ExternalLedgeHands();
    std::puts("Active Ragdoll v2 Stage 1+2+3+4+ROM + Traversal Stage 1+2+3 contracts passed");
    return EXIT_SUCCESS;
    } catch(const std::exception& error) {
      std::fprintf(stderr, "FAIL: [v2] exception: %s\n", error.what());
      return EXIT_FAILURE;
      }
  }
