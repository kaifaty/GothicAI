#pragma once

#include "pose.h"

#include <cstdint>
#include <memory>
#include <vector>

struct Pose::RagdollState final {
  std::vector<Tempest::Matrix4x4>     physical;
  std::vector<uint8_t>                physicalMask;
  float                               physicalWeight = 1.f;
  AnimBlend                           physicalBlend;
  std::vector<asset::AnimationSample> physicalRaw;
  std::vector<asset::AnimationSample> physicalShown;
  std::vector<asset::AnimationSample> physicalTargetNext;
  std::vector<Tempest::Matrix4x4>     physicalStretchFrom;
  std::vector<Tempest::Matrix4x4>     physicalStretchTarget;
  bool                                physicalReturning = false;
  std::vector<Tempest::Matrix4x4>     physicalPreviousWorld;
  std::vector<Tempest::Matrix4x4>     physicalCurrentWorld;
  uint64_t                            physicalPreviousTime = 0;
  uint64_t                            physicalCurrentTime = 0;

  // Reusable scratch storage for ragdoll blending (intentionally excluded from value copies).
  std::unique_ptr<Pose>               originScratch;
  std::unique_ptr<Pose>               futureScratch;
  std::vector<Tempest::Matrix4x4>     animatedScratch;
  std::vector<uint8_t>                doneScratch;

  RagdollState() = default;
  RagdollState(const RagdollState& other)
    :physical(other.physical), physicalMask(other.physicalMask), physicalWeight(other.physicalWeight),
     physicalBlend(other.physicalBlend), physicalRaw(other.physicalRaw), physicalShown(other.physicalShown),
     physicalTargetNext(other.physicalTargetNext), physicalStretchFrom(other.physicalStretchFrom),
     physicalStretchTarget(other.physicalStretchTarget), physicalReturning(other.physicalReturning),
     physicalPreviousWorld(other.physicalPreviousWorld), physicalCurrentWorld(other.physicalCurrentWorld),
     physicalPreviousTime(other.physicalPreviousTime), physicalCurrentTime(other.physicalCurrentTime) {
    }
  RagdollState& operator=(const RagdollState& other) {
    if(this==&other)
      return *this;
    physical              = other.physical;
    physicalMask          = other.physicalMask;
    physicalWeight        = other.physicalWeight;
    physicalBlend         = other.physicalBlend;
    physicalRaw           = other.physicalRaw;
    physicalShown         = other.physicalShown;
    physicalTargetNext    = other.physicalTargetNext;
    physicalStretchFrom   = other.physicalStretchFrom;
    physicalStretchTarget = other.physicalStretchTarget;
    physicalReturning     = other.physicalReturning;
    physicalPreviousWorld = other.physicalPreviousWorld;
    physicalCurrentWorld  = other.physicalCurrentWorld;
    physicalPreviousTime  = other.physicalPreviousTime;
    physicalCurrentTime   = other.physicalCurrentTime;
    return *this;
    }
  RagdollState(RagdollState&&) noexcept = default;
  RagdollState& operator=(RagdollState&&) noexcept = default;
  ~RagdollState() = default;
  };

struct Pose::GroundIkState final {
  FootIk ik;
  Lean   lean;
  };

struct Pose::ReactionIkState final {
  Gaze   gaze;
  Flinch flinch;
  Reach  reach;
  };

struct Pose::ArcheryIkState final {
  Aim        aim;
  AimWalk    walk;
  BowDraw    bowDraw;
  QuiverHand qhand;
  };
