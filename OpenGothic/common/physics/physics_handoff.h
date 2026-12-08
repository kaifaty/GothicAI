#pragma once

#include <Tempest/Vec>

#include "ragdoll.h"

class Skeleton;

// Shared Layer 5 (Full Jolt Physics) -> Layer 2A (X-SOMA Motion Matching) handoff state.
// Platform layer: zero game-object, world, or script dependencies.
struct PhysicsHandoffState final {
  bool          valid             = false;
  bool          fromLying         = false; // true after Pre-Getup (0.18 s), false after upright Push-Recovery
  Tempest::Vec3 pelvisWorldPosCm{};
  Tempest::Vec3 pelvisWorldVelCmS{};
  float         facingYawRad      = 0.f;   // OpenGothic rotationRad(): fwd=(cos,0,sin), right=(sin,0,-cos)
  Tempest::Vec3 leftFootWorldPosCm{};
  Tempest::Vec3 rightFootWorldPosCm{};
  Tempest::Vec3 leftFootWorldVelCmS{};
  Tempest::Vec3 rightFootWorldVelCmS{};
  bool          leftFootGrounded  = false;
  bool          rightFootGrounded = false;

  struct LocalKinematics final {
    Tempest::Vec2 pelvisVelXZCmS{}; // (vx_right, vz_fwd) in actor frame
    Tempest::Vec3 leftFootPosCm{};  // relative to actor origin (pelvis.x, groundY, pelvis.z) in actor frame
    Tempest::Vec3 rightFootPosCm{};
    Tempest::Vec3 leftFootVelCmS{};
    Tempest::Vec3 rightFootVelCmS{};
    };

  // Projects world-space kinematics into OpenGothic actor-local LH Y-up frame (+X=right, +Y=up, +Z=forward).
  LocalKinematics toActorLocal(float groundYCm) const;

  // Pure capture from a serialized/live Ragdoll::State (used by unit contracts & runtime).
  static PhysicsHandoffState captureFromState(const Ragdoll::State& st, const Skeleton& skel,
                                              float groundYCm, float facingYawRad, bool fromLying);

  // Runtime capture from an active Jolt Ragdoll before releasing it into Layer 2A.
  static PhysicsHandoffState captureFromRagdoll(const Ragdoll& body, const Skeleton& skel,
                                                float groundYCm, float facingYawRad, bool fromLying);
  };
