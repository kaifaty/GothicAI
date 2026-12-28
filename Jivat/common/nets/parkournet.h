#pragma once

#include "smallnet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace SmallNet {

// Compact modular physics-tracker actor (ParkourActor, 690,264 params, ~0.25 ms CPU):
//   RunningNorm(436) + 3x Conv2d(k=3,s=2,p=1)+ELU + Linear(288->64)
//   -> concat(500) -> MLP(500->512->512->256, ELU) -> Linear(256->28) -> tanh.
class ParkourNet final {
  public:
    static constexpr size_t VecDim   = 436;
    static constexpr size_t ActDim   = 28;
    static constexpr size_t HfSize   = 21;
    static constexpr size_t HfElems  = HfSize * HfSize;
    static constexpr size_t HfOutDim = 64;
    static constexpr size_t TrunkIn  = VecDim + HfOutDim;

    struct Workspace final {
      std::array<float, 16 * 11 * 11> conv0{};
      std::array<float, 32 * 6 * 6>   conv1{};
      std::array<float, 32 * 3 * 3>   conv2{};
      std::array<float, 36 * 16 * 9>  im2col{};
      std::array<float, TrunkIn>      trunkIn{};
      std::array<float, 512>          h0{};
      std::array<float, 512>          h1{};
      std::array<float, 256>          h2{};
      };

    explicit ParkourNet(const std::filesystem::path& path);

    const std::string& domain() const { return domainName; }
    uint8_t            skillBit() const { return skillBitIndex; }
    float              actionScale() const { return actScale; }
    const std::string& checkpointSha256() const { return ckptSha; }

    // Zero-allocation deterministic forward pass (forward_mean).
    void evaluate(const float* vecObs, const float* heightmap21x21,
                  float* outAction28, Workspace& ws) const;

  private:
    struct Conv2d3x3 final {
      size_t             inCh  = 0;
      size_t             outCh = 0;
      std::vector<float> weight; // [outCh, inCh, 3, 3]
      std::vector<float> bias;   // [outCh]
      };

    static Linear    loadLinear(const TensorFile& file, const std::string& prefix, size_t inDim, size_t outDim);
    static Conv2d3x3 loadConv(const TensorFile& file, const std::string& prefix, size_t inCh, size_t outCh);

    std::string domainName;
    uint8_t     skillBitIndex = 0;
    float       actScale      = 1.0f;
    std::string ckptSha;

    std::array<float, VecDim> vecMean{};
    std::array<float, VecDim> vecInvStd{};
    Conv2d3x3                 conv0, conv1, conv2;
    std::array<float, 16 * 9> conv0Packed{}; // [outCh/4][9][4] for branchless 4-wide conv0 SIMD
    Linear                    hfFc;
    Linear                    trunk0, trunk1, trunk2;
    Linear                    mu;
  };

// Compact binary clip bank (.parkourclips) stored in SmallNet::TensorFile format.
// Supports both Motion-Matching locomotion banks ("loco") and specialist maneuver banks ("parkour").
class ParkourClipBank final {
  public:
    static constexpr size_t DofCount  = ParkourNet::ActDim;
    static constexpr size_t KeyDim    = 18;
    static constexpr size_t FeatDim   = 28;

    struct Frame final {
      std::array<float, 3>        rootPos{};      // policy Z-up metres
      std::array<float, 4>        rootRotWxyz{};  // w, x, y, z
      std::array<float, 3>        linVel{};       // m/s
      std::array<float, DofCount> dofPos{};       // rad
      std::array<float, KeyDim>   keyLocal{};     // 6 key bodies in heading-local frame
      };

    struct LocoClipMeta final {
      uint32_t start  = 0;
      uint32_t length = 0;
      uint8_t  kind   = 0; // 0=stand,1=start_walk,2=walk,3=stop_walk,4=start_run,5=run,6=stop_run,7=step_back,8=push_rec
      };

    struct ParkourClipMeta final {
      uint32_t    start        = 0;
      uint32_t    length       = 0;
      uint8_t     skillBit     = 1;
      uint8_t     scenario     = 0; // 0=flat/roll, 1=fence, 2=table, 3=crate
      float       obstacleH    = 0.f;
      uint8_t     maneuverKind = 0; // 0=roll,1=fence1h,2=fence2h,3=table78,4=crate105
      std::string name;
      };

    struct QueryEntry final {
      uint32_t clipId     = 0;
      uint32_t frame      = 0;
      uint8_t  kind       = 0;
      float    speed      = 0.f;
      float    stopDist   = 0.f;
      float    dy12       = 0.f;
      float    dy24       = 0.f;
      float    clipEndSpd = 0.f;
      float    vx0        = 0.f;
      float    lat12      = 0.f;
      };

    struct LocoQueryFilter final {
      uint32_t allowedKindMask = 0xFFFFFFFFu;
      float    maxV0           = 1.e9f;
      float    minV0           = -1.e9f;
      float    maxVx0          = 1.e9f;
      float    maxEndSpd       = 1.e9f;
      float    hysteresis      = 4.0f;
      int32_t  curClip         = -1;
      int32_t  curFrame        = -1;
      };

    struct LocoMatch final {
      uint32_t clipId = 0;
      uint32_t frame  = 0;
      float    cost   = 0.f;
      bool     valid  = false;
      };

    struct LocoQueryStats final {
      size_t  candidatesScanned = 0;
      size_t  dotEvaluated      = 0;
      uint8_t resolvedTier      = 255; // 2=strict straight, 1=relaxed straight, 0=unfiltered, 255=none
      };

    explicit ParkourClipBank(const std::filesystem::path& path);

    bool   isLoco() const { return bankKind == "loco"; }
    bool   isParkour() const { return bankKind == "parkour"; }
    float  standPelvisZ() const { return standPz; }
    size_t clipCount() const { return isLoco() ? locoClips.size() : parkourClips.size(); }
    size_t frameCount() const { return numFrames; }
    size_t queryCount() const { return numQueries; }

    const LocoClipMeta&    locoClip(size_t idx) const { return locoClips.at(idx); }
    const ParkourClipMeta& parkourClip(size_t idx) const { return parkourClips.at(idx); }

    // Clamps frameIdx into [0, clip.length - 1].
    Frame sampleFrame(size_t clipId, int32_t frameIdx) const;

    // Single-pass kind-partitioned SoA nearest-neighbor Motion Matching query (< 0.05 ms CPU).
    LocoMatch queryLoco(const std::array<float, FeatDim>& rawFeat, const LocoQueryFilter& filter) const;
    LocoMatch queryLoco(const std::array<float, FeatDim>& rawFeat, const LocoQueryFilter& filter,
                        LocoQueryStats& stats) const;

    // Selects the best matching parkour clip permitted by enabledSkills (returns -1 if locked/none).
    int32_t selectParkourClip(uint64_t enabledSkills, uint8_t maneuverKind, float obstacleHeightM) const;

  private:
    static constexpr size_t KindBucketCount = 32;

    template<bool TrackStats>
    LocoMatch queryLocoImpl(const std::array<float, FeatDim>& rawFeat, const LocoQueryFilter& filter,
                            LocoQueryStats* stats) const;

    std::string                  bankKind;
    float                        standPz    = 0.8789f;
    size_t                       numFrames  = 0;
    size_t                       numQueries = 0;
    std::vector<LocoClipMeta>    locoClips;
    std::vector<ParkourClipMeta> parkourClips;

    std::vector<float> fRp; // [N, 3]
    std::vector<float> fRr; // [N, 4] wxyz
    std::vector<float> fLv; // [N, 3]
    std::vector<float> fDp; // [N, 28]
    std::vector<float> fKl; // [N, 18]

    std::array<float, FeatDim>               featScale{};
    std::array<size_t, KindBucketCount + 2>  kindOffset{};     // prefix sums for kinds [0..31], overflow in [32]
    std::vector<float>                       qFeatsScaled;     // [M, 28] partitioned by kind
    std::vector<float>                       qFeatsSq;         // [M]
    std::vector<float>                       qSpeed;           // [M]
    std::vector<float>                       qVx0;             // [M]
    std::vector<float>                       qClipEndSpd;      // [M]
    std::vector<uint8_t>                     qStraightFlags;   // [M] bit0: tier2, bit1: tier1
    std::vector<uint32_t>                    qClipId;          // [M]
    std::vector<uint32_t>                    qFrame;           // [M]
    std::vector<uint32_t>                    qOrigIdx;         // [M] original index for cross-kind tie parity
  };

} // namespace SmallNet
