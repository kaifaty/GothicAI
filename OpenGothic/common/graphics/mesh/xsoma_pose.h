#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

#include "animation.h"
#include "animblend.h"
#include "asset/modeltypes.h"
#include "flinch.h"
#include "footik.h"
#include "gaze.h"
#include "lean.h"
#include "motionmatch.h"
#include "reach.h"
#include "renderrig.h"
#include "xsoma_sidecar.h"

class Skeleton;

// Manages the 110-node canonical X-SOMA (HUM_RIG_SOMA.MDH) runtime pose for Layer 2A
// (Motion Matching) and direct X-SOMA clip evaluation (M2 Traversal), together with
// X-SOMA-bound Layer 3 post-passes (FootIk, Lean, Reach, Gaze, Flinch), shadow
// projection onto HUMANS.MDH (Layer 4/5), LivePD physical delta transfer, and smooth
// Layer 2A <-> Layer 2B quintic inertialization.
class XsomaPose final {
  public:
    static constexpr size_t MaxBones        = 128;
    static constexpr size_t MaxShadowBones  = 128;
    static constexpr size_t MaxOverlaySlots = 4;

    struct OverlayInput final {
      const Animation::Sequence*      seq         = nullptr;
      const Animation::XsomaClipData* clip        = nullptr; // optional; defaults to seq->xsoma.get()
      uint64_t                        origin      = 0;
      uint64_t                        localTimeMs = 0;
      float                           weight      = 1.f;
      };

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

    // Leaves Layer 2A/Path B either smoothly (quintic return into Layer 2B) or immediately (ragdoll).
    void beginReturnToLayer2B(uint64_t tickCount, bool immediate = false, uint64_t blendInMs = 180,
                              bool keepOverlays = false);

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

    // Direct native X-SOMA AnimationSolver clip evaluation with AnimBlend::drive & blowTime.
    void evaluateXsomaClip(const Animation::Sequence& seq,
                           const Animation::XsomaClipData& clip,
                           uint64_t localTimeMs,
                           bool switched,
                           uint64_t tickCount,
                           const Tempest::Matrix4x4& worldPos,
                           uint64_t seqOrigin = 0,
                           const Animation::Sequence* haltSeq = nullptr,
                           float haltWeight = 0.f,
                           bool cancelVerticalRootMotion = false);

    // Imports an already-solved Layer 2B HUM_RIG_SOMA world palette into base (hybrid overlay mode).
    void importWorldPalette(const Tempest::Matrix4x4& worldPos,
                            const Tempest::Matrix4x4* rigPalette, size_t count,
                            uint64_t tickCount = 0);

    // Evaluates layer > 1 upper-body/masked X-SOMA overlays into composedLocal without mutating base.
    void evaluateOverlays(const OverlayInput* overlays, size_t count, uint64_t tickCount);
    void clearOverlays(bool immediate = false, uint64_t tickCount = 0);
    bool hasActiveOverlays() const;
    bool isUpperBodyBone(size_t bone) const { return bone < numBones && upperBodyMask[bone] != 0; }
    const asset::AnimationSample* baseSamples() const { return base.data(); }
    const asset::AnimationSample* composedSamples() const { return composedLocal.data(); }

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

    static bool sampleShadowPose(const RenderRig& rig,
                                 const Skeleton& xsomaSkel,
                                 const Skeleton& shadowSkel,
                                 const Animation::XsomaClipData& clip,
                                 float at, bool cancelRootMotion,
                                 Tempest::Matrix4x4* outShadowTr, size_t outCount);

    static bool sampleRelative(const RenderRig& rig,
                               const Skeleton& xsomaSkel,
                               const Skeleton& shadowSkel,
                               const Animation::XsomaClipData& clip,
                               float at, size_t from, size_t to,
                               Tempest::Matrix4x4& out,
                               bool cancelRootMotion = false);

  private:
    struct OverlaySlot final {
      bool                            active         = false;
      bool                            stopping       = false;
      uint32_t                        layer          = 0;
      const Animation::Sequence*      seq            = nullptr;
      const Animation::XsomaClipData* clip           = nullptr;
      uint64_t                        origin         = 0;
      uint64_t                        driveGen       = 1;
      uint64_t                        localTimeMs    = 0;
      uint64_t                        startTick      = 0;
      uint64_t                        stopStartTick  = 0;
      uint64_t                        lastTick       = 0;
      uint64_t                        blendInMs      = 150;
      uint64_t                        blendOutMs     = 250;
      float                           fadeFromWeight = 0.f;
      float                           fadeWeight     = 0.f;
      float                           stopFromWeight = 0.f;
      float                           extWeight      = 1.f;
      AnimBlend                       blend;
      std::array<asset::AnimationSample, MaxBones> raw{};
      std::array<asset::AnimationSample, MaxBones> shown{};
      std::array<uint8_t, MaxBones>                lastKeyed{};
      std::array<uint8_t, MaxBones>                outgoingMask{};
      std::array<asset::AnimationSample, MaxBones> outgoingPose{};
      uint64_t                                     outgoingStartTick  = 0;
      uint64_t                                     outgoingDurationMs = 0;
      float                                        outgoingFromWeight = 0.f;
      };

    void rebuildSkeleton(const Tempest::Matrix4x4& worldPos, float ikFloorY);
    void rebuildPreIk(const Tempest::Matrix4x4& worldPos);
    static void evalFk(const Skeleton& sk, size_t numBones,
                       const Tempest::Matrix4x4& worldPos,
                       const asset::AnimationSample* samples,
                       Tempest::Matrix4x4* outTr);
    void capturePrevFrame(uint64_t now);
    void initUpperBodyMask();
    void composeOverlays(uint64_t now);
    const std::array<uint8_t, MaxBones>& boneMaskFor(std::string_view maskRootBone);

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
    bool             hasPrevPostIkFrame  = false;
    bool             hasWeaponBody       = false;
    bool             activeClipDriven    = false;
    bool             clipRootCancelActive = false;
    bool             clipRootCancelXZ     = false;
    bool             clipRootCancelY      = false;
    bool             physicalDeltaActive = false;
    bool             pelvisClampActive   = false;
    size_t           rootBoneIdx         = size_t(-1);
    size_t           hipsBoneIdx         = size_t(-1);
    size_t           clipMotionBoneIdx   = size_t(-1);
    float            clipMotionOrigX     = 0.f;
    float            clipMotionOrigY     = 0.f;
    float            clipMotionOrigZ     = 0.f;
    float            pelvisClampMinY     = 0.f;
    float            pelvisClampNomY     = 0.f;
    float            pelvisClampDurMs    = 0.f;
    uint64_t         pelvisClampStart    = 0;

    Tempest::Matrix4x4 pos = Tempest::Matrix4x4::mkIdentity();
    float              floorY = 0.f;
    uint64_t           lastTick = 0;
    uint64_t           prevShownTick = 0;
    uint64_t           prevPostIkTick = 0;
    uint64_t           returnStartTick = 0;
    uint64_t           returnDurationMs = 180;
    uint64_t           activeClipDriveGen = 1;
    uint64_t           activeClipOrigin = 0;
    const Animation::Sequence* activeClipSeq = nullptr;
    Animation::Sequence        returnSeq;

    AnimBlend blend;
    AnimBlend returnBlend;

    std::array<uint8_t, MaxBones>                upperBodyMask{};
    std::unordered_map<std::string, std::array<uint8_t, MaxBones>> customMasks;
    std::array<OverlaySlot, MaxOverlaySlots>     overlaySlots{};

    std::array<asset::AnimationSample, MaxBones> bindSamples{};
    std::array<asset::AnimationSample, MaxBones> raw{};
    std::array<asset::AnimationSample, MaxBones> base{};
    std::array<asset::AnimationSample, MaxBones> composedLocal{};
    std::array<asset::AnimationSample, MaxBones> prevShown{};
    std::array<asset::AnimationSample, MaxBones> prevPostIk{};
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
