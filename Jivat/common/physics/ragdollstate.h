#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <cstdint>
#include <string>
#include <vector>

// The same state is used by a live rig, a dormant NPC and the save codec.
struct RagdollState final {
  struct PartState final {
    uint32_t            bone = 0;
    Tempest::Matrix4x4  transform;
    // Initial rendered world frame, including the NPC's positive scale.
    // Native shapes/anchors and the visual affine correction are rebuilt from it.
    Tempest::Matrix4x4  referenceTransform;
    // Version 3 retains the native float pose without the lossy cm/m and
    // matrix/quaternion round trips. These are COM metres and quaternion xyzw.
    Tempest::Vec3       centerOfMassMeters = {};
    Tempest::Vec4       rotation = {0,0,0,1};
    Tempest::Vec3       linearVelocityMeters = {};
    Tempest::Vec3       linearVelocity = {};
    Tempest::Vec3       angularVelocity = {};
    bool                sleeping = false;
    };
  struct AncestorState final {
    uint32_t           bone = 0;
    uint32_t           anchorBone = 0;
    Tempest::Matrix4x4 referenceTransform;
    };

  uint32_t               version = 3;
  std::string            skeleton;
  Tempest::Matrix4x4     rootTransform;
  std::vector<PartState> parts;
  std::vector<AncestorState> ancestors;
  // Only old development snapshots (v1/v2) lack historic ancestor frames.
  // Their v3 re-export explicitly retains the legacy animated-root fallback.
  bool                   legacyAncestors = false;
  };
