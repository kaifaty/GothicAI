#pragma once

#include "ragdoll_brace.h"
#include "graphics/mesh/skeletonprofile.h"

#include <Jolt/Jolt.h>
#include <Jolt/Math/Quat.h>
#include <Jolt/Math/Vec3.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

class CollisionWorld;
class Ragdoll;

// Active Ragdoll v2 Stage 4: procedural Euphoria-style Fall & Brace controller.
// Works on any humanoid skeleton via BoneRole with zero dependency on S_BRACE_* clips:
// - Ballistic contact predictor (parabolic raycasts from Chest + Pelvis, smoothed target).
// - Procedural 2-bone arm IK clamped to 0.88 * armLength (bent elbow 25-40 deg), switching on
//   hand/forearm contact to an overdamped shock absorber (5 Hz, zeta = 1.3, +45 deg elbow yield
//   over 0.20 s, smooth torque decay over 0.35 s).
// - Neck/Head Chin-Tuck (back fall) and Look-Away (front/side fall) to keep headImpact < 2.5 m/s.
// - Smooth height-graded knockOff impulse + natural knee tuck (releasing over 0.25 s) instead of
//   a 4x "felled tree" stance.
// - Staggered natural death/unconscious tone fade (legs 0.12 s, arms 0.25 s, torso 0.35 s,
//   neck 0.40 s, 4 Hz, zeta = 1.0, 0.5 * nominalTorque) + passive anatomical joint friction.
class RagdollFall final {
  public:
    struct PartInfo final {
      std::string_view name;
      BoneRole         role          = BoneRole::Count;
      int              parent        = -1;
      float            nominalTorque = 0.f; // canonical N*m (scale = 1)
      };

    struct Prediction final {
      bool      hit       = false;
      JPH::Vec3 pointM    = JPH::Vec3::sZero();
      JPH::Vec3 normal    = JPH::Vec3::sAxisY();
      float     timeToHit = -1.f; // seconds
      };

    struct Probe final {
      bool      active         = false;
      bool      predictedHit   = false;
      float     timeToHit      = -1.f;
      JPH::Vec3 hitPointM      = JPH::Vec3::sZero();
      JPH::Vec3 hitNormal      = JPH::Vec3::sAxisY();
      float     age            = 0.f;
      bool      armTouched[2]  = {false, false};
      float     armHz[2]       = {0.f, 0.f};
      float     armDamping[2]  = {0.f, 0.f};
      float     armTorqueNm[2] = {0.f, 0.f};
      bool      chinTuckActive = false;
      float     headImpactMS   = -1.f;
      };

    // Pure helpers (shared with Ragdoll::knockOff, Ragdoll::Impl::stepFade, and Stage 4 contracts).
    static float     knockOffShare(BoneRole role);
    static void      deathFadeParams(BoneRole role, float& outDuration, float& outTorqueScale,
                                     float& outHz, float& outDamping);
    static JPH::Vec3 parabolaPoint(JPH::Vec3Arg p0, JPH::Vec3Arg v, float t);

    static std::unique_ptr<RagdollFall> create(RagdollBrace::Kind kind,
                                               JPH::Ragdoll& native,
                                               const JPH::BodyInterface& bodies,
                                               const std::vector<PartInfo>& parts,
                                               JPH::Vec3Arg birthForward,
                                               JPH::Vec3Arg birthUp,
                                               float age);

    RagdollBrace::Contacts& contacts() { return touch; }
    RagdollBrace::Kind      kind() const { return braceKind; }
    RagdollBrace::Report    report() const;
    Probe                   probe() const;

    // Steps ballistic prediction, timers, and computes procedural motor targets for this physics step.
    void update(float deltaSeconds,
                const CollisionWorld& world,
                const Ragdoll& owner,
                const JPH::Ragdoll& native,
                const JPH::BodyInterface& bodies);

    // Overrides fade motor settings for braced parts (target BS, torque N*m, frequency Hz, damping zeta).
    void drive(size_t part,
               float objTorqueScale,
               JPH::Quat& target,
               float& torque,
               float& hz,
               float& damping);

    // Captures contact hits, head impact speed, and elbow flexion after Jolt's physics step.
    void afterStep(const JPH::Ragdoll& native, const JPH::BodyInterface& bodies);

  private:
    enum class Group : uint8_t { None, Arms, Neck, Spine, Legs };
    struct PartState final {
      BoneRole  role          = BoneRole::Count;
      int       parent        = -1;
      int       side          = -1; // 0 left, 1 right, -1 center
      Group     group         = Group::None;
      float     nominalTorque = 0.f;
      float     loadFreqScale = 1.f; // sqrt(supportedLoadMass / partMass) compensation for Jolt single-pair spring
      JPH::Quat birthRel      = JPH::Quat::sIdentity();
      JPH::Quat targetRel     = JPH::Quat::sIdentity();
      bool      hasTarget     = false;
      };

    static JPH::Quat swingRotation(JPH::Vec3Arg fromUnit, JPH::Vec3Arg toUnit);
    void  predictContact(float deltaSeconds,
                         const CollisionWorld& world,
                         const Ragdoll& owner,
                         const JPH::Ragdoll& native,
                         const JPH::BodyInterface& bodies);
    void  solveArmTargets(const JPH::Ragdoll& native, const JPH::BodyInterface& bodies);
    void  solveNeckAndSpineTargets(const JPH::Ragdoll& native, const JPH::BodyInterface& bodies);
    void  solveLegTargets();
    float armTorqueFactor(size_t s) const;
    float neckTorqueFactor() const;
    float legTorqueFactor() const;
    float spineTorqueFactor() const;
    float elbowAngleDeg(const JPH::Ragdoll& native, const JPH::BodyInterface& bodies, size_t s) const;

    RagdollBrace::Kind     braceKind = RagdollBrace::Kind::None;
    std::vector<PartState> parts;
    float                  age = 0.f;

    int pelvisIdx   = -1;
    int chestIdx    = -1;
    int spineIdx    = -1;
    int neckIdx     = -1;
    int headIdx     = -1;
    int upperArm[2] = {-1, -1};
    int forearm[2]  = {-1, -1};
    int hand[2]     = {-1, -1};
    int thigh[2]    = {-1, -1};
    int calf[2]     = {-1, -1};

    // Skeleton-agnostic anatomical axes measured in each body's local frame at birth.
    JPH::Vec3 chestFwdLocal     = JPH::Vec3::sAxisZ();
    JPH::Vec3 chestLeftLocal    = JPH::Vec3::sAxisX();
    JPH::Vec3 chestUpLocal      = JPH::Vec3::sAxisY();
    JPH::Vec3 neckLeftLocal     = JPH::Vec3::sAxisX();
    JPH::Vec3 neckUpLocal       = JPH::Vec3::sAxisY();
    JPH::Vec3 headLeftLocal     = JPH::Vec3::sAxisX();
    JPH::Vec3 headUpLocal       = JPH::Vec3::sAxisY();
    JPH::Vec3 spineLeftLocal    = JPH::Vec3::sAxisX();
    JPH::Vec3 chestParentLeft   = JPH::Vec3::sAxisX();
    JPH::Vec3 upperAxisLocal[2] = {JPH::Vec3::sAxisX(), JPH::Vec3::sAxisX()};
    JPH::Vec3 foreAxisLocal[2]  = {JPH::Vec3::sAxisX(), JPH::Vec3::sAxisX()};
    JPH::Vec3 thighLeftLocal[2] = {JPH::Vec3::sAxisX(), JPH::Vec3::sAxisX()};
    JPH::Vec3 calfLeftLocal[2]  = {JPH::Vec3::sAxisX(), JPH::Vec3::sAxisX()};
    float     upperLen[2]       = {0.28f, 0.28f};
    float     foreLen[2]        = {0.26f, 0.26f};

    Prediction pred;
    bool       hasSmoothHit    = false;
    JPH::Vec3  smoothHitPointM = JPH::Vec3::sZero();
    JPH::Vec3  smoothHitNormal = JPH::Vec3::sAxisY();

    RagdollBrace::Contacts touch;
    uint64_t armMask[2]  = {0, 0};
    uint64_t handMask[2] = {0, 0};
    uint64_t torsoMask   = 0;
    uint64_t headMask    = 0;

    float armAt[2]         = {-1.f, -1.f};
    float handAt[2]        = {-1.f, -1.f};
    bool  touchFrozen[2]   = {false, false};
    JPH::Quat touchUpperRel[2] = {JPH::Quat::sIdentity(), JPH::Quat::sIdentity()};
    JPH::Quat touchForeRel[2]  = {JPH::Quat::sIdentity(), JPH::Quat::sIdentity()};
    JPH::Vec3 touchFlexAxisLocal[2] = {JPH::Vec3::sAxisY(), JPH::Vec3::sAxisY()};
    float torsoAt          = -1.f;
    float headAt           = -1.f;
    bool  inFreeFall       = false;
    float noTouchTime      = 0.f;
    bool  chinTuckOn       = false;
    float lastArmHz[2]     = {0.f, 0.f};
    float lastArmDamp[2]   = {0.f, 0.f};
    float lastArmTorque[2] = {0.f, 0.f};
    RagdollBrace::Report measures;
  };
