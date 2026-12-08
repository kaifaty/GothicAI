#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <array>
#include <cstddef>
#include <cstdint>

#include "animblend.h"
#include "asset/modeltypes.h"
#include "flinch.h"
#include "footik.h"
#include "gaze.h"
#include "lean.h"
#include "motionmatch.h"
#include "reach.h"
#include "renderrig.h"

class Skeleton;

// Manages the 110-node canonical X-SOMA (HUM_RIG_SOMA.MDH) runtime pose for Layer 2A
// (Motion Matching) and direct X-SOMA clip evaluation (M2 Traversal), together with
// X-SOMA-bound Layer 3 post-passes (FootIk, Lean, Reach, Gaze, Flinch), shadow
// projection onto HUMANS.MDH (Layer 4/5), LivePD physical delta transfer, and smooth
// Layer 2A <-> Layer 2B quintic inertialization.
class XsomaPose final {
  public:
    static constexpr size_t MaxBones       = 128;
    static constexpr size_t MaxShadowBones = 128;

    void bind(const RenderRig* renderRig, const Skeleton* sourceSkeleton);

    bool isBound() const { return rig != nullptr && skel != nullptr && numBones > 0; }
    bool isActive() const { return active && isBound(); }
    bool isReturning() const { return returning && isBound(); }

    const RenderRig* renderRig() const { return rig; }
    const Skeleton*  skeleton() const { return skel; }
    const Skeleton*  sourceSkeleton() const { return srcSkel; }
    size_t           boneCount() const { return numBones; }
    size_t           shadowBoneCount() const { return shadowCount; }

    void setObjectMatrix(const Tempest::Matrix4x4& worldPos, bool sync = true);

    // Enters Layer 2A smoothly from an existing Layer 2B world render palette.
    void beginFromWorldPalette(const Tempest::Matrix4x4& worldPos,
                               const Tempest::Matrix4x4* prevPalette, size_t count,
                               uint64_t tickCount);

    // Leaves Layer 2A either smoothly (quintic return into Layer 2B) or immediately (ragdoll).
    void beginReturnToLayer2B(uint64_t tickCount, bool immediate = false);

    // Evaluates Layer 2A MotionMatcher state into xsomaPose.
    void evaluateMotionMatch(const MotionMatcher& matcher,
                             const MotionMatcher::StepResult& step,
                             uint64_t tickCount,
                             const Tempest::Matrix4x4& worldPos);

    // Direct clip/sample evaluation hook (reused by M2 Traversal / scripted X-SOMA overrides).
    void evaluateClipSamples(const asset::AnimationSample* samples, size_t count,
                             bool switched, uint64_t tickCount,
                             const Tempest::Matrix4x4& worldPos,
                             const MotionMatchBank::FootContacts& contacts = {});

    // Temporary minimum pelvis-above-floor clamp (Step 3 Pre-Getup -> Layer 2A handoff).
    void setPelvisFloorClamp(float minHipsWorldYCm, float nominalHipsWorldYCm,
                             float durationSec, uint64_t startTick);
    void clearPelvisFloorClamp();
    bool isPelvisFloorClampActive() const { return pelvisClampActive; }

    // Layer 3 post-pass state bound to HUM_RIG_SOMA.
    FootIk&       footIk() { return ik; }
    const FootIk& footIk() const { return ik; }
    Lean&         leanIk() { return lean; }
    const Lean&   leanIk() const { return lean; }
    Reach&        reachIk() { return reach; }
    const Reach&  reachIk() const { return reach; }
    Gaze&         gazeIk() { return gaze; }
    const Gaze&   gazeIk() const { return gaze; }
    Flinch&       flinchIk() { return flinch; }
    const Flinch& flinchIk() const { return flinch; }

    bool updateLean(const Lean::Input& in);
    void prepareFootIkCapture();
    bool updateFootIk(FootIk::Input in, bool useContactHints = true);
    bool updateGaze(const Gaze::Input& in);
    bool updateFlinch(const Flinch::Input& in);
    bool updateReach(const Reach::Input& in);

    void flushSkeleton();
    void invalidateSkeleton() { skeletonDirty = true; }

    const MotionMatchBank::FootContacts& currentFootContacts() const { return footContacts; }
    bool                                 hasFootContacts() const { return hasContacts; }

    const Tempest::Matrix4x4* transform() const { return tr.data(); }
    const Tempest::Matrix4x4& bone(size_t i) const;

    // Synchronizes HUMANS.MDH world transforms from xsomaTr[110].
    bool                      syncShadowBasePose();
    const Tempest::Matrix4x4* shadowTransform() const { return shadowTr.data(); }
    const Tempest::Matrix4x4& shadowBone(size_t i) const;

    // Applies LivePD deltas (from srcAfter vs current shadowTr) onto working physicalRigTr.
    bool applyPhysicalDelta(const Tempest::Matrix4x4* srcAfter, size_t srcCount);
    void clearPhysicalDelta();
    bool hasPhysicalDelta() const { return physicalDeltaActive; }

    // Fills Layer 6 render palette (with optional LivePD delta, analytical twists, open-hand fingers).
    bool fillRenderPalette(Tempest::Matrix4x4* rigPalette, size_t count,
                           const RenderRig::Hands& hands) const;

    // Smoothly blends outgoing Layer 2A pose into incoming Layer 2B solved rigPalette.
    bool blendReturnPalette(const Tempest::Matrix4x4& worldPos,
                            Tempest::Matrix4x4* rigPalette, size_t count,
                            uint64_t tickCount);

    RenderRig::Hands reachHands(float rigHold = 0.f, float rigWorld = 0.f) const;

    static void decomposeWorldToLocal(const Skeleton& sk,
                                      const Tempest::Matrix4x4& worldPos,
                                      const Tempest::Matrix4x4* worldTr, size_t count,
                                      asset::AnimationSample* outSamples);

  private:
    void rebuildSkeleton(const Tempest::Matrix4x4& worldPos, float ikFloorY);
    void rebuildPreIk(const Tempest::Matrix4x4& worldPos);

    const RenderRig* rig     = nullptr;
    const Skeleton*  skel    = nullptr;
    const Skeleton*  srcSkel = nullptr;
    size_t           numBones    = 0;
    size_t           shadowCount = 0;

    bool             active              = false;
    bool             returning           = false;
    bool             skeletonDirty       = false;
    bool             preIkBuilt          = false;
    bool             hasContacts         = false;
    bool             hasShownFrame       = false;
    bool             hasPrevShownFrame   = false;
    bool             physicalDeltaActive = false;
    bool             pelvisClampActive   = false;
    size_t           hipsBoneIdx         = size_t(-1);
    float            pelvisClampMinY     = 0.f;
    float            pelvisClampNomY     = 0.f;
    float            pelvisClampDurMs    = 0.f;
    uint64_t         pelvisClampStart    = 0;

    Tempest::Matrix4x4 pos = Tempest::Matrix4x4::mkIdentity();
    float              floorY = 0.f;
    uint64_t           lastTick = 0;
    uint64_t           prevShownTick = 0;
    uint64_t           returnStartTick = 0;

    AnimBlend blend;
    AnimBlend returnBlend;

    std::array<asset::AnimationSample, MaxBones> bindSamples{};
    std::array<asset::AnimationSample, MaxBones> raw{};
    std::array<asset::AnimationSample, MaxBones> base{};
    std::array<asset::AnimationSample, MaxBones> prevShown{};
    std::array<asset::AnimationSample, MaxBones> returnRaw{};
    std::array<asset::AnimationSample, MaxBones> returnShown{};
    std::array<Tempest::Matrix4x4, MaxBones>     tr{};
    std::array<Tempest::Matrix4x4, MaxBones>     physicalTr{};

    std::array<Tempest::Matrix4x4, MaxShadowBones> shadowTr{};

    FootIk ik;
    Lean   lean;
    Reach  reach;
    Gaze   gaze;
    Flinch flinch;
    MotionMatchBank::FootContacts footContacts{};
  };
