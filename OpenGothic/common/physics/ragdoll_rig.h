#pragma once

#include "graphics/mesh/skeletonprofile.h"

#include <Tempest/Vec>

#include <Jolt/Jolt.h>
#include <Jolt/Math/Mat44.h>
#include <Jolt/Math/Vec3.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>

#include <cstddef>
#include <string_view>
#include <vector>

class Skeleton;

namespace RagdollRig {

// Runtime switch for Active Ragdoll v2 (enabled by default from Stage 5; set
// OPENGOTHIC_ACTIVE_RAGDOLL_V2=0 to fall back to v1). Tests may override via setActiveRagdollV2().
bool activeRagdollV2();
void setActiveRagdollV2(bool enabled);

struct BodyAxes final {
  bool      valid   = false;
  JPH::Vec3 left    = JPH::Vec3::sAxisX();
  JPH::Vec3 up      = JPH::Vec3::sAxisY();
  JPH::Vec3 forward = JPH::Vec3::sAxisZ();
  };

struct PartMeta final {
  size_t     bone          = size_t(-1);
  BoneRole   role          = BoneRole::Count;
  int        parent        = -1;
  JPH::Mat44 bind          = JPH::Mat44::sIdentity();
  float      volume        = 0.f;
  float      massShare     = 0.f; // normalized anatomical mass share (humanoid v2), else 0
  float      subtreeMass   = 0.f; // canonical kg (scale=1)
  float      subtreeLever  = 0.f; // canonical m (scale=1)
  float      nominalTorque = 0.f; // canonical N*m (scale=1)
  };

// Canonical BoneRole per skeleton node (BoneRole::Count when unmapped).
std::vector<BoneRole> classifyBones(const Skeleton& sk);

bool isHumanoidRig(const Skeleton& sk);

// In v2 humanoid mode, decides whether a HitZones bone should merge its capsules
// into a parent physical part (clavicles -> chest, spine1 -> spine, fingers -> hand,
// toes -> foot, jaw/eyes -> head). Returns true and sets targetBone when merged.
bool shouldMergeBoneV2(const Skeleton& sk, const std::vector<BoneRole>& roles,
                       size_t bone, size_t& targetBone);

// de Leva (1996) / Winter human body-segment mass weights (normalized across present parts).
float anatomicalMassWeight(BoneRole role, bool hasNeck);

// Model-space left/up/forward directions of a humanoid rig from SkeletonProfile + bind pose.
// Works on Gothic BIP01, Mixamo, MPFB/UE and generic rigs without BIP01 string checks.
BodyAxes computeBodyAxes(const Skeleton& sk, const std::vector<BoneRole>& roles);

// True for knee/elbow hinges (Calf / LowerArm); sets isKnee accordingly.
bool isHingeRole(BoneRole role, bool& isKnee);

// Elliptic anatomical SwingTwist joint for a humanoid part (other than knee/elbow hinges).
// Returns false for roles without a human joint entry (e.g. Tail, unknown creature bones).
bool buildHumanoidJoint(JPH::SwingTwistConstraintSettings& joint,
                        size_t partIndex,
                        const std::vector<PartMeta>& parts,
                        const BodyAxes& axes);

// Passive joint tissue friction torque (N*m) by anatomical role.
float jointFriction(BoneRole role, std::string_view fallbackName, float massKg);

// Part buoyancy fraction (water support) by anatomical role.
float buoyancyFraction(BoneRole role, std::string_view fallbackName);

// Computes normalized anatomical mass shares for a humanoid v2 rig (sum == 1.0).
void assignAnatomicalMassShares(std::vector<PartMeta>& parts);

// Computes bottom-up subtreeMass, subtreeLever and nominalTorque for every part.
// partComLocal is each part's bind-local COM in metres; partRadius is effective radius in metres.
void computeSubtreeTorques(std::vector<PartMeta>& parts,
                           const std::vector<JPH::Vec3>& partComLocal,
                           const std::vector<float>& partRadius,
                           float totalMassKg,
                           bool useAnatomicalMass);

// Computes NPC yaw angle (degrees, matching Matrix4x4::rotateOY(90 - angle)) so that
// clipAxisXZ (horizontal pelvis->chest of the get-up clip in model space) aligns with
// bodyAxisXZ (horizontal pelvis->chest of the lying ragdoll in world space).
float recoveryYawDeg(const Tempest::Vec3& bodyAxisXZ, const Tempest::Vec3& clipAxisXZ);

// Role grouping predicates (zero BIP01 substring dependencies for humanoid skeletons).
bool isRightRole(BoneRole role);
bool isLeftRole(BoneRole role);
bool isArmRole(BoneRole role);
bool isLegRole(BoneRole role);
bool isFootRole(BoneRole role);
bool isHeadRole(BoneRole role);
bool isSpineRole(BoneRole role);
bool isTorsoRole(BoneRole role);
bool isImpactRole(BoneRole role);

} // namespace RagdollRig
