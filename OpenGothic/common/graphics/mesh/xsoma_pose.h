#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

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

    XsomaPose();
    ~XsomaPose();
    XsomaPose(const XsomaPose&);
    XsomaPose& operator=(const XsomaPose&);
    XsomaPose(XsomaPose&&) noexcept;
    XsomaPose& operator=(XsomaPose&&) noexcept;

    void bind(const RenderRig* renderRig, const Skeleton* sourceSkeleton);

    bool isBound() const {
      return rig != nullptr && skel != nullptr && numBones > 0 && bones.tr != nullptr && sharedData != nullptr;
      }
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
    bool hasOverlayStateAllocated() const noexcept { return bool(overlayState); }
    bool hasReturnStateAllocated() const noexcept;
    bool hasGroundIkAllocated() const noexcept { return bool(groundIk); }
    bool hasReactionIkAllocated() const noexcept { return bool(reactionIk); }
    bool hasBlendAllocated() const noexcept { return bool(blend); }
    bool isBlendPrepared() const noexcept { return blend.prepared; }
    bool hasPhysicalDeltaAllocated() const noexcept { return physicalTr.capacity() > 0; }
    bool hasPrevPostIkBufferAllocated() const noexcept { return prevPostIkTr.capacity() > 0; }
    size_t boneSlabBytes() const noexcept { return bones.byteSize(); }
    size_t physicalBufferBytes() const noexcept { return physicalTr.capacity() * sizeof(Tempest::Matrix4x4); }
    size_t prevPostIkBufferBytes() const noexcept { return prevPostIkTr.capacity() * sizeof(Tempest::Matrix4x4); }
    bool isUpperBodyBone(size_t bone) const;
    const asset::AnimationSample* baseSamples() const { return numBones > 0 ? bones.base : nullptr; }
    const asset::AnimationSample* composedSamples() const { return numBones > 0 ? bones.composedLocal : nullptr; }

    // Temporary minimum pelvis-above-floor clamp (Step 3 Pre-Getup -> Layer 2A handoff).
    void setPelvisFloorClamp(float minHipsWorldYCm, float nominalHipsWorldYCm,
                             float durationSec, uint64_t startTick);
    void clearPelvisFloorClamp();
    bool isPelvisFloorClampActive() const { return pelvisClampActive; }

    // Layer 3 post-pass state bound to HUM_RIG_SOMA (lazily boxed in GroundIkState / ReactionIkState).
    const FootIk&     footIk() const;
    bool              isFootIkValid() const;
    bool              isFootIkQuadruped() const;
    void              probeFootIk(FootIk::Probe& p, const FootIk::Input& in) const;
    void              debugLogFootIk(std::string_view name, const FootIk::Input& in, bool verbose);
    const FootIk&     ensureFootIk();
    const Lean&       leanIk() const;
    bool              isLeanValid() const;
    void              probeLean(Lean::Probe& p) const;
    const Reach&      reachIk() const;
    bool              isReachValid() const;
    Reach::RigMetrics reachMetrics() const;
    void              probeReach(Reach::Probe& p) const;
    const Gaze&       gazeIk() const;
    bool              isGazeValid() const;
    void              clearGaze();
    void              probeGaze(Gaze::Probe& p) const;
    void              probeGaze(Gaze::Probe& p, const Tempest::Vec3& forward) const;
    const Flinch&     flinchIk() const;
    bool              isFlinchValid() const;
    void              flinchHit(const Flinch::Hit& hit, const Tempest::Vec3& forward);
    void              flinchBump(const Flinch::Bump& hit, const Tempest::Vec3& forward);
    void              probeFlinch(Flinch::Probe& p) const;

    bool updateLean(const Lean::Input& in);
    void prepareFootIkCapture();
    bool updateFootIk(FootIk::Input in, bool useContactHints = true);
    bool updateGaze(const Gaze::Input& in);
    bool updateFlinch(const Flinch::Input& in);
    bool updateReach(const Reach::Input& in);

    void flushSkeleton();
    void invalidateSkeleton() {
      skeletonDirty = true;
      preIkBuilt    = false;
      }

    const MotionMatchBank::FootContacts& currentFootContacts() const { return footContacts; }
    bool                                 hasFootContacts() const { return hasContacts; }

    const Tempest::Matrix4x4* transform() const { return numBones > 0 ? bones.tr : nullptr; }
    const Tempest::Matrix4x4& bone(size_t i) const;

    // Synchronizes HUMANS.MDH world transforms from xsomaTr[110].
    bool                      syncShadowBasePose();
    const Tempest::Matrix4x4* shadowTransform() const { return shadowCount > 0 ? bones.shadowTr : nullptr; }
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
    friend struct XsomaOverlayLazyContract;
    friend struct XsomaPoseSlabContract;
    friend struct XsomaPosePerfContract;
    struct OverlayState;
    static size_t overlayStateBytes() noexcept;
    struct OverlayPtr final {
      std::unique_ptr<OverlayState> ptr;

      OverlayPtr();
      ~OverlayPtr();
      OverlayPtr(const OverlayPtr& other);
      OverlayPtr& operator=(const OverlayPtr& other);
      OverlayPtr(OverlayPtr&& other) noexcept;
      OverlayPtr& operator=(OverlayPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr != nullptr; }
      OverlayState* get() const noexcept { return ptr.get(); }
      OverlayState* operator->() const noexcept { return ptr.get(); }
      OverlayState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      OverlayState& ensure();
      };

    struct ReturnState;
    static size_t returnStateBytes() noexcept;
    const void*   returnPtr() const noexcept;
    struct ReturnPtr final {
      std::unique_ptr<ReturnState> ptr;

      ReturnPtr();
      ~ReturnPtr();
      ReturnPtr(const ReturnPtr& other);
      ReturnPtr& operator=(const ReturnPtr& other);
      ReturnPtr(ReturnPtr&& other) noexcept;
      ReturnPtr& operator=(ReturnPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr != nullptr; }
      ReturnState* get() const noexcept { return ptr.get(); }
      ReturnState* operator->() const noexcept { return ptr.get(); }
      ReturnState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      ReturnState& ensure();
      };

    struct SharedSkeletonData;
    struct SharedSkeletonProbe final {
      const void*            ptr        = nullptr;
      size_t                 numBones   = 0;
      asset::AnimationSample sample1    = {};
      uint8_t                upperMask1 = 0;
      };
    static size_t sharedSkeletonDataBytes() noexcept;
    const void*   sharedDataPtr() const noexcept;
    static std::shared_ptr<const void> retainSharedSkeletonData(const Skeleton* sk);
    static SharedSkeletonProbe         probeSharedSkeletonData(const Skeleton* sk);
    static std::shared_ptr<const SharedSkeletonData> cachedSharedData(const Skeleton* sk);
    static bool buildSubtreeMask(const Skeleton& sk, size_t numBones, std::string_view rootName,
                                 bool fallbackToSpine, uint8_t* outMask);
    const asset::AnimationSample* bindSamplesData() const noexcept;
    const uint8_t*                upperBodyMaskData() const noexcept;

    struct BlendPtr final {
      std::unique_ptr<AnimBlend> ptr;
      bool                       prepared = false;

      BlendPtr() = default;
      ~BlendPtr();
      BlendPtr(const BlendPtr& other);
      BlendPtr& operator=(const BlendPtr& other);
      BlendPtr(BlendPtr&& other) noexcept;
      BlendPtr& operator=(BlendPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr != nullptr; }
      AnimBlend* get() const noexcept { return ptr.get(); }
      AnimBlend* operator->() const noexcept { return ptr.get(); }
      AnimBlend& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      AnimBlend& ensure();
      };

    struct GroundIkState;
    static size_t groundIkStateBytes() noexcept;
    struct GroundIkPtr final {
      std::unique_ptr<GroundIkState> ptr;

      GroundIkPtr() = default;
      ~GroundIkPtr();
      GroundIkPtr(const GroundIkPtr& other);
      GroundIkPtr& operator=(const GroundIkPtr& other);
      GroundIkPtr(GroundIkPtr&& other) noexcept;
      GroundIkPtr& operator=(GroundIkPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr != nullptr; }
      GroundIkState* get() const noexcept { return ptr.get(); }
      GroundIkState* operator->() const noexcept { return ptr.get(); }
      GroundIkState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      GroundIkState& ensure();
      };

    struct ReactionIkState;
    static size_t reactionIkStateBytes() noexcept;
    struct ReactionIkPtr final {
      std::unique_ptr<ReactionIkState> ptr;

      ReactionIkPtr() = default;
      ~ReactionIkPtr();
      ReactionIkPtr(const ReactionIkPtr& other);
      ReactionIkPtr& operator=(const ReactionIkPtr& other);
      ReactionIkPtr(ReactionIkPtr&& other) noexcept;
      ReactionIkPtr& operator=(ReactionIkPtr&& other) noexcept;

      explicit operator bool() const noexcept { return ptr != nullptr; }
      ReactionIkState* get() const noexcept { return ptr.get(); }
      ReactionIkState* operator->() const noexcept { return ptr.get(); }
      ReactionIkState& operator*() const noexcept { return *ptr; }
      void reset() noexcept;
      ReactionIkState& ensure();
      };

    struct BoneSlab final {
      static constexpr size_t Align = std::max<size_t>(size_t(16), alignof(Tempest::Matrix4x4));

      BoneSlab() = default;
      ~BoneSlab();
      BoneSlab(const BoneSlab& other);
      BoneSlab& operator=(const BoneSlab& other);
      BoneSlab(BoneSlab&& other) noexcept;
      BoneSlab& operator=(BoneSlab&& other) noexcept;

      void   clear() noexcept;
      void   reset(size_t newBones, size_t newShadow);
      size_t byteSize() const noexcept { return bytes; }

      size_t                  boneCount      = 0;
      size_t                  shadowCount    = 0;
      size_t                  boneCapacity   = 0;
      size_t                  shadowCapacity = 0;
      size_t                  bytes          = 0;
      void*                   storage        = nullptr;
      Tempest::Matrix4x4*     tr             = nullptr; // [boneCapacity], 16-byte aligned
      Tempest::Matrix4x4*     shadowTr       = nullptr; // [shadowCapacity], 16-byte aligned
      asset::AnimationSample* raw            = nullptr; // [boneCapacity]
      asset::AnimationSample* base           = nullptr; // [boneCapacity]
      asset::AnimationSample* composedLocal  = nullptr; // [boneCapacity]
      asset::AnimationSample* prevShown      = nullptr; // [boneCapacity]

    private:
      void allocate(size_t capBones, size_t capShadow);
      };

    AnimBlend&       ensureBlendPrepared();
    GroundIkState&   ensureGroundIk();
    ReactionIkState& ensureReactionIk();
    void rebuildSkeleton(const Tempest::Matrix4x4& worldPos, float ikFloorY);
    void rebuildPreIk(const Tempest::Matrix4x4& worldPos);
    static void evalFk(const Skeleton& sk, size_t numBones,
                       const Tempest::Matrix4x4& worldPos,
                       const asset::AnimationSample* samples,
                       Tempest::Matrix4x4* outTr);
    void capturePrevFrame(uint64_t now);
    void composeOverlays(uint64_t now);
    const uint8_t* boneMaskFor(std::string_view maskRootBone);

    struct RootCancelCache final {
      const Animation::XsomaClipData* clip          = nullptr;
      const asset::AnimationSample*   samplesData   = nullptr;
      const uint32_t*                 nodeIndexData = nullptr;
      size_t                          numFrames     = 0;
      size_t                          idSize        = 0;
      size_t                          rootCol       = size_t(-1);
      size_t                          hipsCol       = size_t(-1);
      bool                            rootMoves     = false;
      };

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
    bool             preIkHasClamp       = false;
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

    Tempest::Matrix4x4 pos           = Tempest::Matrix4x4::mkIdentity();
    Tempest::Matrix4x4 preIkPos      = Tempest::Matrix4x4::mkIdentity();
    Tempest::Matrix4x4 prevPostIkPos = Tempest::Matrix4x4::mkIdentity();
    float              floorY = 0.f;
    uint64_t           lastTick = 0;
    uint64_t           preIkTick = 0;
    uint64_t           prevShownTick = 0;
    uint64_t           prevPostIkTick = 0;
    uint64_t           returnStartTick = 0;
    uint64_t           returnDurationMs = 180;
    uint64_t           activeClipDriveGen = 1;
    uint64_t           activeClipOrigin = 0;
    const Animation::Sequence* activeClipSeq = nullptr;
    RootCancelCache    rootCancelCache{};

    std::shared_ptr<const SharedSkeletonData> sharedData;
    BlendPtr                        blend;
    OverlayPtr                      overlayState;
    ReturnPtr                       returnState;
    BoneSlab                        bones;
    std::vector<Tempest::Matrix4x4> physicalTr;
    std::vector<Tempest::Matrix4x4> prevPostIkTr;

    GroundIkPtr                     groundIk;
    ReactionIkPtr                   reactionIk;
    MotionMatchBank::FootContacts   footContacts{};
  };
