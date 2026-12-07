#pragma once

#include "graphics/mesh/skeletonprofile.h"
#include "nets/parkournet.h"

#include <Jolt/Jolt.h>
#include <Jolt/Math/Mat44.h>
#include <Jolt/Math/Quat.h>
#include <Jolt/Math/Vec3.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace JPH {
class PhysicsSystem;
class Ragdoll;
}

namespace Parkour {

// Extensible 64-slot gameplay skill bitmask (enables/disables perks per hero/NPC at runtime).
enum class SkillBit : uint8_t {
  Loco       = 0, // stand / walk / run / stop / step-back / push-recovery (always loaded base)
  Acrobatics = 1, // roll_forward, fence_1hand, fence_2hand
  Climb      = 2, // table78_mantle, crate105_mantle
  Melee1H    = 3, // reserved for future 1-handed combat skill pack
  Melee2H    = 4, // reserved for future 2-handed combat skill pack
  CliffClimb = 5, // reserved for future free-climbing skill pack
  };

inline constexpr uint64_t skillMask(SkillBit bit) {
  return uint64_t(1) << uint8_t(bit);
  }

enum class ManeuverKind : uint8_t {
  RollForward   = 0,
  Fence1Hand    = 1,
  Fence2Hand    = 2,
  Table78Mantle = 3,
  Crate105Mantle = 4,
  };

// Canonical 15-BoneRole / 28-DoF constants matching Phase 1 humanoid_model.py.
inline constexpr size_t BodyCount = 15;
inline constexpr size_t DofCount  = SmallNet::ParkourNet::ActDim; // 28
inline constexpr size_t KeyCount  = 6;
inline constexpr size_t HfSize    = SmallNet::ParkourNet::HfSize; // 21

// Canonical 15 policy bodies mapped to OpenGothic BoneRole.
inline constexpr std::array<BoneRole, BodyCount> CanonicalRoles = {
  BoneRole::Pelvis,
  BoneRole::Chest,
  BoneRole::Head,
  BoneRole::RightUpperArm,
  BoneRole::RightLowerArm,
  BoneRole::RightHand,
  BoneRole::LeftUpperArm,
  BoneRole::LeftLowerArm,
  BoneRole::LeftHand,
  BoneRole::RightThigh,
  BoneRole::RightCalf,
  BoneRole::RightFoot,
  BoneRole::LeftThigh,
  BoneRole::LeftCalf,
  BoneRole::LeftFoot,
  };

// Key bodies observed in heading-local coordinates: Chest, Head, RHand, LHand, RFoot, LFoot.
inline constexpr std::array<size_t, KeyCount> KeyBodyIndices = {1, 2, 5, 8, 11, 14};
// End-effector contact flags: RHand, LHand, RFoot, LFoot.
inline constexpr std::array<size_t, 4> EndEffectorIndices = {5, 8, 11, 14};
// 1-second future lookahead steps at 30 Hz.
inline constexpr std::array<int32_t, 6> TargetObsSteps = {1, 2, 3, 10, 20, 30};

struct JointPdParams final {
  float kp          = 400.f;
  float kv          = 40.f;
  float maxTorqueNm = 240.f;
  };

struct DofLimit final {
  float minRad = -3.14159265f;
  float maxRad =  3.14159265f;
  };

// Exact 75 kg athletic torque caps + PARC PD gains + anatomical limits (humanoid_model.py).
const std::array<DofLimit, DofCount>&      anatomicalLimitsRad();
const std::array<float, DofCount>&         standPoseQ();
const std::array<JointPdParams, DofCount>& jointPdTable();
JointPdParams                              jointPdForRole(BoneRole role);

// Exact orthogonal basis conversion between OpenGothic's left-handed world (+X=right, +Y=up, +Z=forward)
// and Policy's right-handed Z-up frame (+X=forward, +Y=left, +Z=up).
// Because det(M) = -1 (single reflection X_g <-> -Y_p), polar vectors transform via M while axial vectors
// (angular velocities) and unit quaternions transform via det(M)*M = (-z, +x, -y) — an exact Lie-group
// isomorphism preserving q1*q2 and q*v equivariance!
struct Vec3f final {
  float x = 0.f, y = 0.f, z = 0.f;
  };

struct QuatWxyz final {
  float w = 1.f, x = 0.f, y = 0.f, z = 0.f;
  };

inline Vec3f joltToPolicyVec(const JPH::Vec3& v) {
  return {v.GetZ(), -v.GetX(), v.GetY()};
  }

inline JPH::Vec3 policyToJoltVec(const Vec3f& v) {
  return JPH::Vec3(-v.y, v.z, v.x);
  }

inline Vec3f joltToPolicyAngVel(const JPH::Vec3& w) {
  return {-w.GetZ(), w.GetX(), -w.GetY()};
  }

inline QuatWxyz joltToPolicyQuat(const JPH::Quat& q) {
  return {q.GetW(), -q.GetZ(), q.GetX(), -q.GetY()};
  }

inline JPH::Quat policyToJoltQuat(const QuatWxyz& q) {
  return JPH::Quat(q.y, -q.z, -q.x, q.w);
  }

// Physical 15-BoneRole state in policy Z-up metres/radians, ready for observation packing.
struct BodyObservationInput final {
  Vec3f                        rootPos{};
  QuatWxyz                     rootRotWxyz{};
  Vec3f                        rootLinVel{};     // world m/s
  Vec3f                        rootAngVelW{};    // world rad/s
  std::array<float, DofCount>  dofPos{};
  std::array<float, DofCount>  dofVel{};
  std::array<Vec3f, BodyCount> bodyPosW{};
  float                        groundZ = 0.f;
  std::array<float, 4>         eeContact{};      // RHand, LHand, RFoot, LFoot in {0, 1}
  std::array<float, HfSize * HfSize> heightmap{}; // relative to rootPos.z, clamped [-2, 2.5]
  };

struct StepCommand final {
  float desiredVelX   = 0.f; // desired world velocity X (policy Z-up, m/s)
  float desiredVelY   = 0.f; // desired world velocity Y (policy Z-up, m/s)
  float desiredYaw    = 0.f; // desired facing yaw (rad around +Z)
  bool  hasDesiredYaw = false;
  };

struct StepOutput final {
  uint8_t                     activeSkillBit = 0;
  bool                        inManeuver     = false;
  bool                        handoffJustOccurred = false;
  bool                        valid          = false;
  std::array<float, DofCount> rawAction{};
  std::array<float, DofCount> targetDofPos{}; // clamped to anatomical limits, crossfaded across switches
  };

// Modular Skill-Pack Router:
// - Evaluates ONLY 1 ParkourNet per 30 Hz step.
// - Filters available skills by per-character uint64_t enabledSkills bitmask.
// - Performs 1-stage immediate upright handoff (acrobatics/climb -> loco) with 10-frame
//   quadratic inertialization + 5-frame target_q crossfade to eliminate 2-stage stand-up lag.
class SkillRouter final {
  public:
    static constexpr size_t MaxSkills = 64;
    static constexpr int32_t CrossfadeFrames   = 5;
    static constexpr int32_t InertializeFrames = 10;
    static constexpr int32_t MaxOvertimeFrames = 15;

    void registerPack(std::shared_ptr<const SmallNet::ParkourNet> pack);
    void setLocoClips(std::shared_ptr<const SmallNet::ParkourClipBank> bank);
    void setParkourClips(std::shared_ptr<const SmallNet::ParkourClipBank> bank);

    bool   hasPack(uint8_t skillBit) const;
    bool   hasPack(SkillBit bit) const { return hasPack(uint8_t(bit)); }
    size_t registeredPackCount() const;

    uint64_t enabledSkills() const { return skillMaskBits; }
    void     setEnabledSkills(uint64_t mask) { skillMaskBits = mask | skillMask(SkillBit::Loco); }
    void     setSkillEnabled(SkillBit bit, bool enabled);
    bool     isSkillEnabled(SkillBit bit) const { return isSkillEnabled(uint8_t(bit)); }
    bool     isSkillEnabled(uint8_t bit) const { return bit < 64 && ((skillMaskBits >> bit) & 1ull) != 0ull; }

    uint8_t activeSkillBit() const { return curSkillBit; }
    bool    inManeuver() const { return maneuverActive; }
    int32_t maneuverFrame() const { return curManeuverFrame; }
    int32_t handoffInertializeRemaining() const { return inertializeLeft; }

    // Requests a parkour maneuver if its required skill bit is enabled and its pack is loaded.
    // Returns false if locked by enabledSkills, pack missing, or another maneuver is active.
    bool requestManeuver(ManeuverKind kind, float obstacleHeightM,
                         const Vec3f& anchorPosPolicy, float anchorYawRad);

    void resetToLoco(const BodyObservationInput& state);

    // Runs one 30 Hz control step (evaluates ONLY the single active ParkourNet).
    StepOutput step(const BodyObservationInput& state, const StepCommand& cmd);

    // Pure helper exposed for unit testing: packs exact 436-D vec_obs matching Phase 1 build_obs_cpu.
    static void buildObservation(const BodyObservationInput& state,
                                 const std::array<SmallNet::ParkourClipBank::Frame, 6>& futureRefs,
                                 std::array<float, SmallNet::ParkourNet::VecDim>& outVecObs);

    // Samples a 21x21 local heightmap (xs in [-0.6, 1.4], ys in [-1.0, 1.0]) in policy Z-up frame.
    // GroundHeightFn takes (worldX_policy, worldY_policy, refZ_policy) and returns surface Z in metres.
    using GroundHeightFn = std::function<float(float wx, float wy, float refZ)>;
    static void sampleHeightmap(const Vec3f& rootPos, float yawRad, const GroundHeightFn& groundZ,
                                std::array<float, HfSize * HfSize>& outHf);

  private:
    SmallNet::ParkourClipBank::Frame evaluateLocoRef(int32_t stepOffset, const BodyObservationInput& state) const;
    SmallNet::ParkourClipBank::Frame evaluateManeuverRef(int32_t stepOffset) const;
    void beginImmediateLocoHandoff(const BodyObservationInput& state, const StepCommand& cmd);

    std::array<std::shared_ptr<const SmallNet::ParkourNet>, MaxSkills> packs{};
    std::shared_ptr<const SmallNet::ParkourClipBank> locoBank;
    std::shared_ptr<const SmallNet::ParkourClipBank> parkourBank;
    SmallNet::ParkourNet::Workspace ws;

    uint64_t skillMaskBits = skillMask(SkillBit::Loco) | skillMask(SkillBit::Acrobatics) | skillMask(SkillBit::Climb);
    uint8_t  curSkillBit   = uint8_t(SkillBit::Loco);

    // Active locomotion Motion-Matching cursor
    uint32_t locoClipId     = 0;
    int32_t  locoFrame      = 0;
    Vec3f    locoAnchorPos{};
    float    locoAnchorYaw  = 0.f;
    float    locoAnchorClipX = 0.f;
    float    locoAnchorClipY = 0.f;
    float    locoAnchorClipYaw = 0.f;
    int32_t  locoSinceMatch = 999;

    // Last physical observation (used to align maneuver entry frame & anchor cleanly)
    Vec3f lastObsPos{};
    Vec3f lastObsVel{};
    bool  hasLastObs = false;

    // Active parkour maneuver cursor
    bool     maneuverActive      = false;
    uint32_t maneuverClipId      = 0;
    int32_t  curManeuverFrame    = 0;
    Vec3f    maneuverAnchorPos{};
    float    maneuverAnchorYaw   = 0.f;
    float    maneuverClipOffsetX = 0.f;
    float    maneuverClipOffsetY = 0.f;

    // 1-stage handoff smoothing state (10f quadratic inertialization + 5f target_q crossfade)
    int32_t                     inertializeLeft = 0;
    std::array<float, DofCount> inertializeDeltaDp{};
    float                       inertializeDeltaZ = 0.f;

    int32_t                     crossfadeLeft = 0;
    std::array<float, DofCount> prevTargetQ{};
    bool                        hasPrevTarget = false;
  };

// Bridges a Jolt JPH::Ragdoll (15 canonical BoneRoles, Active Ragdoll v2, X-SOMA first)
// with SkillRouter:
// - Calibrates automatically to each part's bind-pose world orientation (identity on X-SOMA,
//   exact conjugated frame on any legacy/other skeleton).
// - Handles both 15-part and 17-part rigs (splitting abdomen across Spine+Chest and neck
//   across Neck+Head, and holding wrists neutrally so hands never flop).
// - Uses Jolt Body-Space motors (SetTargetOrientationBS + GetConstraintIndexForBodyIndex)
//   with 75 kg athletic PD limits.
class JoltActiveDriver final {
  public:
    struct PartBinding final {
      int32_t  joltPartIndex = -1;
      BoneRole role          = BoneRole::Count;
      QuatWxyz bindRotPolicy = {1.f, 0.f, 0.f, 0.f}; // part world rotation in bind/T-pose (policy Z-up)
      };

    struct DriveStats final {
      size_t boundParts     = 0;
      size_t drivenMotors   = 0;
      float  maxTargetRad   = 0.f;
      bool   allFinite      = true;
      };

    void bind(const std::vector<BoneRole>& partRoles,
              const std::vector<JPH::Quat>& bindWorldRotJolt = {},
              const std::vector<JPH::Vec3>& bindWorldPosJolt = {});
    size_t boundPartCount() const { return boundCount; }

    // Configures flat shoe-box foot soles, high contact friction (1.0), and low passive damping
    // on an attached parkour ragdoll so ankle balance and hand mantles match Phase 1 physics.
    void preparePhysicsBodies(JPH::Ragdoll& ragdoll, JPH::PhysicsSystem& system) const;

    bool extractObservation(const JPH::Ragdoll& ragdoll,
                            const JPH::PhysicsSystem& system,
                            const SkillRouter::GroundHeightFn& groundHeightPolicyZ,
                            BodyObservationInput& outObs) const;

    DriveStats applyMotorTargets(const StepOutput& stepOut,
                                 JPH::Ragdoll& ragdoll,
                                 JPH::PhysicsSystem& system) const;

  private:
    std::array<PartBinding, BodyCount> bindings{};
    PartBinding                        spinePart{}; // optional intermediate Spine between Pelvis & Chest
    PartBinding                        neckPart{};  // optional intermediate Neck between Chest & Head
    size_t                             boundCount = 0;
  };

// Self-contained fixed-step Active Ragdoll controller owned optionally by Ragdoll::Impl
// (keeps ragdoll.cpp minimal while running 30 Hz skill-pack inference inside 120 Hz Jolt).
class RagdollController final {
  public:
    static constexpr float ControlPeriodSec = 1.f / 30.f;

    RagdollController(std::unique_ptr<SkillRouter> router,
                      SkillRouter::GroundHeightFn groundZ,
                      const std::vector<BoneRole>& partRoles,
                      const std::vector<JPH::Quat>& bindWorldRotJolt,
                      const std::vector<JPH::Vec3>& bindWorldPosJolt = {});

    void setCommand(const StepCommand& cmd) { command = cmd; }
    bool requestManeuver(ManeuverKind kind, float obstacleHeightM,
                         const Vec3f& anchorPosPolicy, float anchorYawRad);
    void setSkillEnabled(SkillBit bit, bool enabled);
    bool isSkillEnabled(SkillBit bit) const;
    uint8_t activeSkillBit() const;
    bool inManeuver() const;
    float activeSeconds() const { return activeSec; }
    float settledUprightSeconds() const { return settledUprightSec; }
    bool isUpright() const { return uprightNow; }

    // Called from Ragdoll::prepareKinematicStep on every Jolt fixed step.
    void fixedStep(float deltaSeconds, JPH::Ragdoll& ragdoll, JPH::PhysicsSystem& system);

    const JoltActiveDriver::DriveStats& lastDriveStats() const { return lastStats; }
    const StepOutput&                   lastStepOutput() const { return lastStepOut; }

  private:
    std::unique_ptr<SkillRouter> router;
    SkillRouter::GroundHeightFn  groundHeightFn;
    JoltActiveDriver             driver;
    StepCommand                  command;
    StepOutput                   lastStepOut;
    JoltActiveDriver::DriveStats lastStats;
    float                        accumSec          = ControlPeriodSec; // evaluate immediately on first step
    float                        activeSec         = 0.f;
    float                        settledUprightSec = 0.f;
    bool                         uprightNow        = true;
    bool                         initialized       = false;
  };

} // namespace Parkour
