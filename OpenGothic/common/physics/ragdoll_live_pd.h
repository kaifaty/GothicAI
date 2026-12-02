#pragma once

#include "ragdoll_rig.h"

#include <Jolt/Jolt.h>
#include <Jolt/Math/Mat44.h>
#include <Jolt/Math/Quat.h>
#include <Jolt/Math/Vec3.h>

#include <cstddef>
#include <vector>

namespace JPH {
class PhysicsSystem;
class Ragdoll;
}

// Active Ragdoll v2 Stage 2: dual-space PD controller for living humanoid hit reactions.
// - Activates the connected upper-body group (Spine, Chest, Neck, Head, both arms) with
//   a per-part tone gradient by graph hop distance from the struck bone.
// - Drives Parent-Space SwingTwist PositionAndVelocity motors with angular velocity feedforward
//   and subtree-scaled torque limits.
// - Adds bounded World-Space PD stabilization on Chest and Head (unconditionally stable at
//   dt = 1/30..1/60 s).
// - Compensates gravity proportionally to muscle tone via BodyInterface::SetGravityFactor.
// - Keeps render weight at 1.0 until physical pose converges (< 1.5 deg & < 0.4 rad/s) or
//   hits the 1.0 s safety timeout (followed by an 80 ms settle ramp).
class RagdollLivePd final {
  public:
    struct PartInfo final {
      size_t   bone          = size_t(-1);
      BoneRole role          = BoneRole::Count;
      int      parent        = -1;
      float    nominalTorque = 0.f; // canonical N*m (scale = 1)
      float    chainScale    = 1.f; // sqrt(subtreeMass / partMass) compensation for Jolt single-pair spring
      };

    struct Probe final {
      bool  active          = false;
      bool  converged       = false;
      float age             = 0.f;
      float maxBoneErrorDeg = 0.f;
      float maxOmegaErrRadS = 0.f;
      std::vector<float> tones;
      std::vector<float> gravityFactors;
      };

    void init(std::vector<PartInfo> partInfo, const std::vector<JPH::Mat44>& initialTargets);
    bool enabled() const { return !parts.empty(); }
    bool isActive() const { return active; }
    float renderWeight() const { return weight; }

    // Updates animation target velocities (world-space and body-space) from consecutive poses.
    void updateTargets(const std::vector<JPH::Mat44>& targets, float deltaSeconds);

    // Activates the connected upper-body group (or leg chain for leg hits) and sets per-bone
    // tone gradient by hop distance from hitPart. Returns the resolved struck part index.
    size_t startHit(size_t hitPart,
                    JPH::Vec3Arg pointMeters,
                    float strength,
                    float stiffness,
                    JPH::Ragdoll& native,
                    std::vector<bool>& activeParts,
                    std::vector<size_t>& reactionBones,
                    JPH::PhysicsSystem& system);

    // Advances tone recovery, applies gravity compensation, Parent-Space PositionAndVelocity
    // motors and bounded World-Space PD torque on Chest/Head.
    void driveStep(float deltaSeconds,
                   float objTorqueScale,
                   const std::vector<JPH::Mat44>& targets,
                   const std::vector<bool>& activeParts,
                   JPH::Ragdoll& native,
                   JPH::PhysicsSystem& system);

    // Measures physical convergence after the physics step. Returns true when the reaction
    // has finished (either converged physically or completed the safety-timeout settle ramp).
    bool afterStep(float deltaSeconds,
                   const std::vector<JPH::Mat44>& targets,
                   const std::vector<bool>& activeParts,
                   const JPH::Ragdoll& native,
                   const JPH::PhysicsSystem& system);

    // Clears reaction state when returning to kinematic (retains target velocity history).
    void resetReaction();

    Probe probe(const std::vector<bool>& activeParts,
                const JPH::Ragdoll* native,
                const JPH::PhysicsSystem* system) const;

    // Pure helper exposed for contract testing: shortest-path axis-angle error (rad).
    static JPH::Vec3 rotationVector(JPH::QuatArg from, JPH::QuatArg to);
    // Pure helper exposed for contract testing: initial tone by hop distance and hit strength.
    static float initialToneForDistance(int distance, float strength, BoneRole role, float stiffness);

  private:
    static bool isUpperBodyRole(BoneRole role);
    static bool isWorldStabilizedRole(BoneRole role, bool hasChest, float& outFreqHz, float& outDamping, float& outMaxTorqueFrac);
    static JPH::Vec3 clampLength(JPH::Vec3Arg v, float maxLen);
    void computeGraphDistances(size_t source, const std::vector<bool>& activeParts, std::vector<int>& outDist) const;

    std::vector<PartInfo>  parts;
    bool                   hasChest = false;

    std::vector<JPH::Vec3> prevTargetPos;
    std::vector<JPH::Quat> prevTargetRot;
    std::vector<JPH::Vec3> targetOmegaWorld;
    std::vector<JPH::Vec3> targetOmegaBS;
    bool                   hasPrevTargets    = false;
    float                  targetVelocityAge = 0.f;

    bool                   active          = false;
    bool                   converged       = false;
    std::vector<float>     baseTone;
    std::vector<float>     tone;
    float                  age             = 0.f;
    float                  hold            = 0.10f;
    float                  rampDuration    = 0.40f;
    float                  stiffness       = 1.f;
    float                  settleAge       = -1.f;
    float                  weight          = 0.f;
    float                  lastMaxErrorDeg = 0.f;
    float                  lastMaxOmegaErr = 0.f;
  };
