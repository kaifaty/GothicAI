#pragma once

#include "smallnet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace SmallNet {

// Zero-allocation FiLM-SetPointer + minGRU policy network (.socnet v2).
// Pure platform layer: depends only on SmallNet and C++ stdlib.
class SocNet final {
  public:
    static constexpr uint32_t FormatVersion = 2;
    static constexpr size_t MaxMenu = 32;
    static constexpr size_t MaxModelDim = 64;
    static constexpr size_t MaxRnnDim = 128;

    struct Workspace final {
      std::array<float, MaxModelDim>           h0{};
      std::array<float, MaxModelDim>           h1{};
      std::array<float, MaxModelDim>           ln{};
      std::array<float, 2 * MaxModelDim>       film{};
      std::array<float, MaxModelDim>           hIn{};
      std::array<float, 2 * MaxRnnDim>         gruScratch{};
      std::array<float, MaxModelDim>           hSelf{};
      std::array<float, MaxMenu * MaxModelDim> optEmb{};
      std::array<float, MaxModelDim>           poolQ{};
      std::array<float, MaxMenu>               attLogits{};
      std::array<float, MaxModelDim>           cSet{};
      std::array<float, 2 * MaxModelDim>       qFuseIn{};
      std::array<float, MaxModelDim>           qFinal{};
      std::array<float, MaxModelDim>           optKey{};
      std::array<float, 4 * MaxModelDim>       optKeyBatch{};
      std::array<uint8_t, MaxMenu>             validIdx{};
      };

    explicit SocNet(const std::filesystem::path& path);

    uint32_t featureVersion() const noexcept { return featureVer; }
    size_t   menuSize() const noexcept { return menu; }
    size_t   selfDim() const noexcept { return fSelf; }
    size_t   ctxDim() const noexcept { return fCtx; }
    size_t   personaDim() const noexcept { return fPersona; }
    size_t   ownDim() const noexcept { return fSelf + fCtx + fPersona; }
    size_t   optionDim() const noexcept { return fOpt; }
    size_t   modelDim() const noexcept { return dModel; }
    size_t   rnnDim() const noexcept { return dRnn; }
    uint64_t weightsHash() const noexcept { return wHash; }

    const std::string& architecture() const noexcept { return arch; }
    const std::string& checkpointSha256() const noexcept { return ckptSha; }
    const std::vector<std::string>& ownFeatureNames() const noexcept { return ownNames; }
    const std::vector<std::string>& optionFeatureNames() const noexcept { return optNames; }

    // Zero-allocation forward pass over valid masked options (updates hiddenRow[0..rnnDim-1] in place).
    // Returns the lowest valid action index achieving maximum logit; optionally writes all menuSize logits
    // (-inf for masked-out slots) into outLogits.
    uint16_t evaluate(const float* ownRow, const float* optionsRow, const uint8_t* maskRow,
                      float* hiddenRow, Workspace& ws, float* outLogits = nullptr) const;

  private:
    uint32_t                 featureVer = 0;
    size_t                   menu = 0;
    size_t                   fSelf = 0;
    size_t                   fCtx = 0;
    size_t                   fPersona = 0;
    size_t                   fOpt = 0;
    size_t                   dModel = 0;
    size_t                   dRnn = 0;
    float                    invSqrtD = 0.0f;
    uint64_t                 wHash = 14695981039346656037ull;
    std::string              arch;
    std::string              ckptSha;
    std::vector<std::string> ownNames;
    std::vector<std::string> optNames;

    Linear             filmLayer;
    Linear             selfIn;
    Linear             selfHid;
    std::vector<float> selfLnWeight;
    std::vector<float> selfLnBias;
    Linear             mingruZ;
    Linear             mingruH;
    Linear             mingruProj;
    Linear             optEnc;
    Linear             poolQ;
    Linear             setFuse;
    Linear             optKey;
    };

} // namespace SmallNet
