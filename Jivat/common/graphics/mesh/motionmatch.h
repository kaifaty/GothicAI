#pragma once

#include <Tempest/Vec>

#include "asset/modeltypes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class Skeleton;
struct MotionMatchPerfContractAccess;

// Kinematic Motion Matching over X-SOMA (60+ articulated joints, locomatch.v1).
// Strictly platform layer: no dependencies on common/world, common/game, or common/modkit.
//
// Joint quaternion convention:
//   joint_quats are stored in Jivat asset::Quat convention (conjugate of column-vector
//   rotation so mkMatrix(sample) equals the parent-to-child transform in column-major Matrix4x4).
class MotionMatchBank final {
  public:
    static constexpr uint32_t Magic            = 0x4C4D5431u; // "LMT1"
    static constexpr size_t   FeatDim          = 27;
    static constexpr size_t   FeatStride       = 28;          // 4-wide SIMD padded stride (lane 27 == 0)
    static constexpr size_t   BlockSize        = 16;
    static constexpr size_t   SuperBlockBlocks = 4;           // 4 blocks = 64 frames per super-block
    static constexpr size_t   MinJoints        = 60;
    static constexpr uint32_t FrameEndGuardBit = 0x80000000u; // bit 31 in frameSearchFlags

    enum ClipFlag : uint32_t {
      None      = 0u,
      Loop      = 1u << 0,
      Idle      = 1u << 1,
      Walk      = 1u << 2,
      Run       = 1u << 3,
      Turn      = 1u << 4,
      Stop      = 1u << 5,
      Strafe    = 1u << 6,
      Recover   = 1u << 7,
      Traversal = 1u << 8,
      };

    struct ClipInfo final {
      std::string name;
      uint32_t    startFrame = 0;
      uint32_t    frameCount = 0;
      uint32_t    flags      = 0;
      };

    struct RootDelta final {
      float dxCm    = 0.f;
      float dyCm    = 0.f;
      float dzCm    = 0.f;
      float dyawRad = 0.f;
      };

    struct FootContacts final {
      bool leftHeel  = false;
      bool leftToe   = false;
      bool rightHeel = false;
      bool rightToe  = false;
      };

    struct SkeletonMap final {
      bool                                valid         = false;
      size_t                              numSkelBones  = 0;
      size_t                              hipsBone      = size_t(-1);
      size_t                              leftFootBone  = size_t(-1);
      size_t                              rightFootBone = size_t(-1);
      std::vector<int32_t>                jointToSkelBone; // [jointCount()] -> skeleton node index or -1
      std::vector<asset::AnimationSample> bindSamples;     // [numSkelBones]

      size_t memoryBytes() const noexcept {
        return sizeof(*this) +
               jointToSkelBone.capacity() * sizeof(int32_t) +
               bindSamples.capacity() * sizeof(asset::AnimationSample);
        }
      };

    MotionMatchBank() = default;
    ~MotionMatchBank() = default;
    MotionMatchBank(const MotionMatchBank& other);
    MotionMatchBank& operator=(const MotionMatchBank& other);
    MotionMatchBank(MotionMatchBank&& other) noexcept;
    MotionMatchBank& operator=(MotionMatchBank&& other) noexcept;

    bool load(const std::filesystem::path& path);
    void clear() noexcept;

    uint64_t cacheId() const noexcept { return cacheUid; }
    bool   isLoaded()   const { return loaded; }
    float  fps()        const { return clipFps; }
    size_t jointCount() const { return boneNames.size(); }
    size_t clipCount()  const { return clips.size(); }
    size_t frameCount() const { return totalFrames; }
    size_t blockCount() const { return numBlocks; }

    const std::vector<std::string>& jointNames() const { return boneNames; }
    const ClipInfo&                 clip(size_t idx) const { return clips.at(idx); }
    int32_t                         findClipByName(std::string_view name) const;
    std::vector<int32_t>            findClipsWithFlag(uint32_t flagMask) const;
    std::vector<int32_t>            findRecoverClips() const { return findClipsWithFlag(ClipFlag::Recover); }

    // Binds bone_names to `skel` by name and precomputes bindSamples.
    // Returns false if fewer than MinJoints (60) match or Hips is absent.
    bool                               bindSkeleton(const Skeleton& skel, SkeletonMap& outMap) const;
    std::shared_ptr<const SkeletonMap> bindSkeletonShared(const Skeleton& skel) const;

    // Samples pose at clipIdx between f0 and f1 with alpha in [0, 1].
    void sampleFramePair(const SkeletonMap& map, size_t clipIdx, uint32_t f0, uint32_t f1, float alpha,
                         asset::AnimationSample* outSamples, size_t numBones) const;

    // Step 2 helper: samples any clip at normalized progress u in [0, 1].
    bool sampleClipAt(const SkeletonMap& map, int32_t clipIdx, float normalizedU,
                      asset::AnimationSample* outSamples, size_t numBones) const;

    RootDelta    rootDelta(size_t globalFrame) const;
    FootContacts footContacts(size_t globalFrame) const;

    const float* normalizedFeatures() const { return features.data(); }
    const float* featureMean()        const { return featMean.data(); }
    const float* featureStd()         const { return featStd.data(); }
    const float* invFeatureStd()      const { return invFeatStd.data(); }
    const float* blockMinPtr()        const { return blockMin.data(); }
    const float* blockMaxPtr()        const { return blockMax.data(); }
    const float* paddedFeaturesPtr()  const { return featuresPad.data(); }
    const float* paddedBlockMinPtr()  const { return blockMinPad.data(); }
    const float* paddedBlockMaxPtr()  const { return blockMaxPad.data(); }
    uint32_t     blockFlagsOr(size_t b)  const { return blockFlagsAny[b]; }
    uint32_t     blockFlagsAnd(size_t b) const { return blockFlagsAll[b]; }
    const uint32_t* frameSearchFlagsPtr()    const { return frameSearchFlags.data(); }
    const uint32_t* blockSearchFlagsAnyPtr() const { return blockSearchFlagsAny.data(); }
    const uint32_t* blockSearchFlagsAllPtr() const { return blockSearchFlagsAll.data(); }
    size_t          superBlockCount()        const { return numSuperBlocks; }
    const float*    paddedSuperMinPtr()      const { return superMinPad.data(); }
    const float*    paddedSuperMaxPtr()      const { return superMaxPad.data(); }
    const uint32_t* superSearchFlagsAnyPtr() const { return superSearchFlagsAny.data(); }
    const uint32_t* superSearchFlagsAllPtr() const { return superSearchFlagsAll.data(); }
    int32_t      frameClipIndex(size_t globalFrame)  const { return frameClip[globalFrame]; }
    uint32_t     frameLocalIndex(size_t globalFrame) const { return frameLocal[globalFrame]; }

    // Unnormalizes stored features[globalFrame, 0..26] into raw units (cm, cm/s, rad/s).
    void rawFeatures(size_t globalFrame, float* out27) const;

  private:
    friend struct MotionMatchPerfContractAccess;

    bool                     loaded         = false;
    float                    clipFps        = 60.f;
    size_t                   totalFrames    = 0;
    size_t                   numBlocks      = 0;
    size_t                   numSuperBlocks = 0;
    std::vector<std::string> boneNames;
    std::vector<ClipInfo>    clips;

    std::vector<int32_t>  frameClip;     // [N]
    std::vector<uint32_t> frameLocal;    // [N]
    std::vector<float>    rootDeltas;    // [N * 4]: dx_cm, dy_cm, dz_cm, dyaw_rad
    std::vector<float>    hipsLocalPos;  // [N * 3]: x_cm, y_cm, z_cm
    std::vector<float>    jointQuats;    // [N * J * 4]: w, x, y, z (asset::Quat)
    std::vector<uint8_t>  contacts;      // [N * 4]: L_HEEL, L_TOE, R_HEEL, R_TOE
    std::vector<float>    features;      // [N * 27]: Z-score normalized
    std::array<float, FeatDim> featMean{};
    std::array<float, FeatDim> featStd{};
    std::array<float, FeatStride> invFeatStd{}; // 1/featStd[0..26], 0 at [27]
    std::vector<float>    blockMin;      // [B * 27]
    std::vector<float>    blockMax;      // [B * 27]
    std::vector<uint32_t> blockFlagsAny; // [B] bitwise OR of clip flags in block
    std::vector<uint32_t> blockFlagsAll; // [B] bitwise AND of clip flags in block

    // SIMD-friendly padded search tables (stride = FeatStride = 28, lane 27 == 0)
    // and prepacked per-frame/per-block/per-superblock flags including FrameEndGuardBit.
    std::vector<float>    featuresPad;         // [N * 28]
    std::vector<float>    blockMinPad;         // [B * 28]
    std::vector<float>    blockMaxPad;         // [B * 28]
    std::vector<uint32_t> frameSearchFlags;    // [N]: clip.flags | FrameEndGuardBit
    std::vector<uint32_t> blockSearchFlagsAny; // [B]
    std::vector<uint32_t> blockSearchFlagsAll; // [B]
    std::vector<float>    superMinPad;         // [S * 28]
    std::vector<float>    superMaxPad;         // [S * 28]
    std::vector<uint32_t> superSearchFlagsAny; // [S]
    std::vector<uint32_t> superSearchFlagsAll; // [S]
    uint64_t              cacheUid = nextCacheId();

    static uint64_t                    nextCacheId() noexcept;
    bool                               buildSkeletonMap(const Skeleton& skel, SkeletonMap* outDirect,
                                                        std::shared_ptr<const SkeletonMap>* outShared) const;
    std::shared_ptr<const SkeletonMap> buildSharedSkeletonMap(const Skeleton& skel) const;
  };

struct MotionMatchQuery final {
  // Future root trajectory in actor-local XZ frame (cm, +X=right, +Z=forward) at +0.20s, +0.40s, +0.60s.
  std::array<Tempest::Vec2, 3> futurePosCm{};
  // Future heading unit vectors in actor-local XZ frame at +0.20s, +0.40s, +0.60s.
  std::array<Tempest::Vec2, 3> futureDir{Tempest::Vec2(0.f, 1.f), Tempest::Vec2(0.f, 1.f), Tempest::Vec2(0.f, 1.f)};
  // Desired/current body velocity in actor-local frame: (vx_cm_s, vz_cm_s) and yawRate (rad/s).
  Tempest::Vec2 desiredVelCmS{};
  float         desiredYawRateRadS = 0.f;

  // Clip filtering & continuity hysteresis:
  uint32_t requiredAnyFlags = 0u; // if non-zero, clip must satisfy (clip.flags & requiredAnyFlags) != 0
  uint32_t forbiddenFlags   = MotionMatchBank::Traversal | MotionMatchBank::Recover;
  float    sameClipBonus    = 0.35f;
  float    searchIntervalS  = 0.10f;

  // Feature group weights (squared L2 distance over Z-score features):
  float trajPosWeight = 1.20f;
  float trajDirWeight = 1.00f;
  float velWeight     = 1.00f;
  float footPosWeight = 0.85f;
  float footVelWeight = 0.65f;

  // Step 3 Physics -> Layer 2A Handoff override (Push-Recovery / Pre-Getup):
  // All kinematics in actor-local frame (cm, cm/s, +X=right, +Z=forward, +Y=up).
  bool                         hasHandoffOverride = false;
  Tempest::Vec2                handoffPelvisVelCmS{};
  float                        handoffYawRateRadS = 0.f;
  std::array<Tempest::Vec3, 2> handoffFootPosCm{};   // [0]=L, [1]=R relative to pelvis
  std::array<Tempest::Vec3, 2> handoffFootVelCmS{};  // [0]=L, [1]=R
  };

class MotionMatcher final {
  public:
    struct StepResult final {
      bool                          valid           = false;
      int32_t                       clipIndex       = -1;
      uint32_t                      frameIndex      = 0;
      float                         fractionalFrame = 0.f;
      bool                          switched        = false;
      float                         matchCost       = 0.f;
      Tempest::Vec3                 rootDeltaCm{};
      float                         rootYawDeltaRad = 0.f;
      MotionMatchBank::FootContacts footContacts{};
      double                        lastQueryUs     = 0.0;
      };

    MotionMatcher() = default;
    ~MotionMatcher() = default;
    MotionMatcher(const MotionMatcher&) = default;
    MotionMatcher& operator=(const MotionMatcher&) = default;
    MotionMatcher(MotionMatcher&& other) noexcept;
    MotionMatcher& operator=(MotionMatcher&& other) noexcept;

    bool bind(const MotionMatchBank* bank, const Skeleton& skel);
    void reset();
    bool isBound() const {
      return bankPtr != nullptr &&
             boundBankCacheId != 0 &&
             skelMap != nullptr &&
             skelMap->valid &&
             bankPtr->isLoaded() &&
             bankPtr->cacheId() == boundBankCacheId;
      }

    StepResult step(float dtSec, const MotionMatchQuery& query, bool forceSearch = false);

    void samplePose(asset::AnimationSample* outSamples, size_t numBones) const;
    bool sampleClipAt(int32_t clipIndex, float normalizedU, asset::AnimationSample* outSamples, size_t numBones) const;

    int32_t                       findClipByName(std::string_view name) const;
    std::vector<int32_t>          findRecoverClips() const;
    MotionMatchBank::FootContacts currentFootContacts() const { return curContacts; }
    double                        lastQueryUs() const { return lastQueryMicros; }
    int32_t                       currentClip() const { return curClip; }
    uint32_t                      currentFrame() const { return curFrame; }
    const MotionMatchBank*        bank() const { return bankPtr; }
    const MotionMatchBank::SkeletonMap& skeletonMap() const {
      static const MotionMatchBank::SkeletonMap kEmpty{};
      return skelMap ? *skelMap : kEmpty;
      }

  private:
    const MotionMatchBank*                              bankPtr          = nullptr;
    uint64_t                                            boundBankCacheId = 0;
    std::shared_ptr<const MotionMatchBank::SkeletonMap> skelMap;

    int32_t                       curClip         = -1;
    uint32_t                      curFrame        = 0;
    uint32_t                      curNextFrame    = 0;
    float                         curAlpha        = 0.f;
    float                         curFrameFloat   = 0.f;
    float                         timeSinceSearch = 0.f;
    double                        lastQueryMicros = 0.0;
    MotionMatchBank::FootContacts curContacts{};
  };
