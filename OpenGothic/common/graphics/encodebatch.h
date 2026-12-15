#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <vector>

#include "settings.h"

// Stage 6.5: CPU encode_record batching, pre-baked draw tables & bind-state dedup (platform layer).
// Pure CPU header with zero Tempest::Device / GAPI include dependencies so pure-CPU tests compile without --gpu.
// Runtime switches:
//   - [INTERNAL] encodeBatch=0|1 (default 1), OPENGOTHIC_ENCODE_BATCH=0|1 overrides INI.
//   - [INTERNAL] encodeProfileMarkers=0|1 (default 0), OPENGOTHIC_ENCODE_PROFILE_MARKERS=0|1 overrides INI.
namespace EncodeBatchOpt {

inline constexpr uint8_t AlphaSolid         = 0u;
inline constexpr uint8_t AlphaAlphaTest     = 1u;
inline constexpr uint8_t AlphaWater         = 2u;
inline constexpr uint8_t AlphaGhost         = 3u;
inline constexpr uint8_t AlphaMultiply      = 4u;
inline constexpr uint8_t AlphaMultiply2     = 5u;
inline constexpr uint8_t AlphaTransparent   = 6u;
inline constexpr uint8_t AlphaAdditiveLight = 7u;
inline constexpr uint8_t AlphaWaterfall     = 8u;
inline constexpr size_t  AlphaFuncCount     = 9u;

inline constexpr uint8_t DrawTypeLandscape  = 0u;
inline constexpr uint8_t DrawTypeStatic     = 1u;
inline constexpr uint8_t DrawTypeMovable    = 2u;
inline constexpr uint8_t DrawTypeAnimated   = 3u;
inline constexpr uint8_t DrawTypePfx        = 4u;
inline constexpr uint8_t DrawTypeMorph      = 5u;

inline constexpr uint8_t BoughNone          = 0u;
inline constexpr uint8_t BoughCards         = 1u;
inline constexpr uint8_t BoughJoint         = 2u;

inline bool parseSwitch(std::string_view s, bool& out) {
  if(s=="0" || s=="off" || s=="false" || s=="no") {
    out = false;
    return true;
    }
  if(s=="1" || s=="on" || s=="true" || s=="yes") {
    out = true;
    return true;
    }
  return false;
  }

inline std::optional<bool>& batchOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setBatchOverride(std::optional<bool> ov) {
  batchOverride() = ov;
  }

inline std::atomic<bool>& batchCached() {
  static std::atomic<bool> val{true};
  return val;
  }

inline std::atomic<bool>& batchHasCached() {
  static std::atomic<bool> synced{false};
  return synced;
  }

inline void setBatchEnabled(bool enabled) {
  batchCached().store(enabled, std::memory_order_relaxed);
  batchHasCached().store(true, std::memory_order_relaxed);
  }

inline void resetBatchEnabled() {
  batchHasCached().store(false, std::memory_order_relaxed);
  batchCached().store(true, std::memory_order_relaxed);
  }

inline bool resolveBatch(bool iniEnabled, const char* envValue) {
  if(const auto& ov = batchOverride(); ov.has_value())
    return *ov;
  bool val = iniEnabled;
  if(envValue!=nullptr && *envValue!='\0')
    parseSwitch(envValue, val);
  return val;
  }

inline bool envOrIniBatch(bool& fromEnv) {
  bool iniVal = true;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "encodeBatch");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_ENCODE_BATCH");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool isBatchEnabled(bool settingsValue) {
  if(const auto& ov = batchOverride(); ov.has_value())
    return *ov;
  return settingsValue;
  }

inline bool isBatchEnabled() {
  if(const auto& ov = batchOverride(); ov.has_value())
    return *ov;
  if(batchHasCached().load(std::memory_order_relaxed))
    return batchCached().load(std::memory_order_relaxed);
  bool dummy = false;
  return envOrIniBatch(dummy);
  }

inline std::optional<bool>& profileMarkersOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setProfileMarkersOverride(std::optional<bool> ov) {
  profileMarkersOverride() = ov;
  }

inline std::atomic<bool>& profileMarkersCached() {
  static std::atomic<bool> val{false};
  return val;
  }

inline std::atomic<bool>& profileMarkersHasCached() {
  static std::atomic<bool> synced{false};
  return synced;
  }

inline void setProfileMarkersEnabled(bool enabled) {
  profileMarkersCached().store(enabled, std::memory_order_relaxed);
  profileMarkersHasCached().store(true, std::memory_order_relaxed);
  }

inline void resetProfileMarkersEnabled() {
  profileMarkersHasCached().store(false, std::memory_order_relaxed);
  profileMarkersCached().store(false, std::memory_order_relaxed);
  }

inline bool resolveProfileMarkers(bool iniEnabled, const char* envValue) {
  if(const auto& ov = profileMarkersOverride(); ov.has_value())
    return *ov;
  bool val = iniEnabled;
  if(envValue!=nullptr && *envValue!='\0')
    parseSwitch(envValue, val);
  return val;
  }

inline bool envOrIniProfileMarkers(bool& fromEnv) {
  bool iniVal = false;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "encodeProfileMarkers");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool isProfileMarkersEnabled(bool settingsValue) {
  if(const auto& ov = profileMarkersOverride(); ov.has_value())
    return *ov;
  return settingsValue;
  }

inline bool isProfileMarkersEnabled() {
  if(const auto& ov = profileMarkersOverride(); ov.has_value())
    return *ov;
  if(profileMarkersHasCached().load(std::memory_order_relaxed))
    return profileMarkersCached().load(std::memory_order_relaxed);
  bool dummy = false;
  return envOrIniProfileMarkers(dummy);
  }

constexpr uint8_t effAlpha(uint8_t alphaFunc, bool isGhost) noexcept {
  return isGhost ? AlphaGhost : alphaFunc;
  }

constexpr uint8_t normalizeDrawType(uint8_t type) noexcept {
  return type==DrawTypeStatic ? DrawTypeMovable : type;
  }

constexpr bool isOpaqueGroupedAlpha(uint8_t alphaFunc) noexcept {
  switch(alphaFunc) {
    case AlphaSolid:
    case AlphaAlphaTest:
    case AlphaWater:
    case AlphaMultiply:
    case AlphaMultiply2:
      return true;
    case AlphaGhost:
    case AlphaTransparent:
    case AlphaAdditiveLight:
    default:
      return false;
    }
  }

constexpr bool isForwardShadingAlpha(uint8_t alphaFunc) noexcept {
  return alphaFunc!=AlphaSolid && alphaFunc!=AlphaAlphaTest && alphaFunc!=AlphaGhost;
  }

constexpr bool isSceneInfoRequiredAlpha(uint8_t alphaFunc) noexcept {
  return alphaFunc==AlphaWater || alphaFunc==AlphaWaterfall || alphaFunc==AlphaGhost;
  }

constexpr bool isShadowmapRequiredAlpha(uint8_t alphaFunc) noexcept {
  return isForwardShadingAlpha(alphaFunc) &&
         alphaFunc!=AlphaAdditiveLight && alphaFunc!=AlphaMultiply && alphaFunc!=AlphaMultiply2;
  }

constexpr bool isTextureInShadowPassAlpha(uint8_t alphaFunc) noexcept {
  return alphaFunc==AlphaAlphaTest;
  }

constexpr bool isFogRequiredAlpha(uint8_t alphaFunc) noexcept {
  return alphaFunc==AlphaTransparent || alphaFunc==AlphaAdditiveLight || alphaFunc==AlphaGhost ||
         alphaFunc==AlphaWaterfall;
  }

constexpr uint32_t pipeSortKey(uint8_t alphaFunc, bool bindless, uint8_t normType,
                               uint8_t bough, bool twoSided, bool trivial, bool waterfallDepth) noexcept {
  return (uint32_t(alphaFunc) << 24u) |
         (uint32_t(bindless ? 0u : 1u) << 20u) |
         (uint32_t(normType & 0xFu) << 16u) |
         (uint32_t(bough & 0xFu) << 12u) |
         (uint32_t(twoSided ? 1u : 0u) << 8u) |
         (uint32_t(trivial ? 1u : 0u) << 4u) |
         uint32_t(waterfallDepth ? 1u : 0u);
  }

enum BakedDrawFlags : uint8_t {
  FlagBindless        = 1u << 0u,
  FlagMeshShader      = 1u << 1u,
  FlagForwardShading  = 1u << 2u,
  FlagShadowmapReq    = 1u << 3u,
  FlagSceneInfoReq    = 1u << 4u,
  FlagTexInShadow     = 1u << 5u,
  FlagSkinVisEligible = 1u << 6u,
  };

struct BakedSlice {
  uint32_t begin = 0u;
  uint32_t count = 0u;
  };

struct BakedDrawInput {
  uintptr_t pMain           = 0;
  uintptr_t pShadow         = 0;
  uintptr_t pVsm            = 0;
  uintptr_t pHiZ            = 0;
  uintptr_t pHistoryGBuffer = 0;
  uintptr_t pHistoryDepth   = 0;
  uintptr_t pHistoryVerify  = 0;
  uint32_t  cmdId           = 0u;
  uint32_t  firstPayload    = 0u;
  uint32_t  maxPayload      = 0u;
  uint32_t  bucketId        = 0xFFFFFFFFu;
  uint32_t  pipeSortKey     = 0u;
  uint8_t   type            = 0u;
  uint8_t   alpha           = 0u;
  uint8_t   flags           = 0u;
  };

struct BakedDrawEntry {
  uintptr_t psoId        = 0;
  uint32_t  cmdId        = 0u;
  uint32_t  firstPayload = 0u;
  uint32_t  maxPayload   = 0u;
  uint32_t  bucketId     = 0xFFFFFFFFu;
  uint32_t  pipeSortKey  = 0u;
  uint8_t   type         = 0u;
  uint8_t   alpha        = 0u;
  uint8_t   flags        = 0u;

  bool isBindless()        const noexcept { return (flags & FlagBindless) != 0u; }
  bool isMeshShader()      const noexcept { return (flags & FlagMeshShader) != 0u; }
  bool isSkinVisEligible() const noexcept { return (flags & FlagSkinVisEligible) != 0u; }
  };

inline bool groupedDrawLess(const BakedDrawEntry& a, const BakedDrawEntry& b) noexcept {
  const uint8_t aNonBl = a.isBindless() ? 0u : 1u;
  const uint8_t bNonBl = b.isBindless() ? 0u : 1u;
  if(aNonBl != bNonBl)
    return aNonBl < bNonBl;
  if(a.pipeSortKey != b.pipeSortKey)
    return a.pipeSortKey < b.pipeSortKey;
  if(a.bucketId != b.bucketId)
    return a.bucketId < b.bucketId;
  return a.cmdId < b.cmdId;
  }

inline bool alphaGroupedDrawLess(const BakedDrawEntry& a, const BakedDrawEntry& b) noexcept {
  if(a.alpha != b.alpha)
    return a.alpha < b.alpha;
  return groupedDrawLess(a, b);
  }

struct BakedDrawTable {
  std::vector<BakedDrawEntry>               vsmDraws;
  std::vector<BakedDrawEntry>               hiZDraws;
  std::vector<BakedDrawEntry>               shadowDraws;
  std::vector<BakedDrawEntry>               mainDraws;
  std::array<BakedSlice, AlphaFuncCount>    mainSlices = {};
  std::vector<BakedDrawEntry>               historyDraws;
  std::array<std::array<BakedSlice, 2>, 3>  historySlices = {};
  };

inline BakedDrawEntry makeBakedEntry(const BakedDrawInput& in, uintptr_t psoId) noexcept {
  BakedDrawEntry out;
  out.psoId        = psoId;
  out.cmdId        = in.cmdId;
  out.firstPayload = in.firstPayload;
  out.maxPayload   = in.maxPayload;
  out.bucketId     = in.bucketId;
  out.pipeSortKey  = in.pipeSortKey;
  out.type         = in.type;
  out.alpha        = in.alpha;
  out.flags        = in.flags;
  return out;
  }

inline BakedDrawTable buildBakedDrawTable(const std::vector<BakedDrawInput>& orderedInputs,
                                          bool includeHistory) {
  BakedDrawTable tbl;
  std::array<std::vector<BakedDrawEntry>, AlphaFuncCount> mainBuckets;
  std::array<std::array<std::vector<BakedDrawEntry>, 2>, 3> histBuckets;

  for(const auto& in : orderedInputs) {
    if(in.maxPayload == 0u)
      continue;
    const bool isSolidOrAlphaTest = (in.alpha == AlphaSolid || in.alpha == AlphaAlphaTest);
    if(isSolidOrAlphaTest) {
      if(in.pVsm != 0)
        tbl.vsmDraws.push_back(makeBakedEntry(in, in.pVsm));
      if(in.pHiZ != 0 && (in.type == DrawTypeLandscape || in.type == DrawTypeStatic))
        tbl.hiZDraws.push_back(makeBakedEntry(in, in.pHiZ));
      if(in.pShadow != 0)
        tbl.shadowDraws.push_back(makeBakedEntry(in, in.pShadow));
      }
    if(in.pMain != 0 && in.alpha < AlphaFuncCount)
      mainBuckets[in.alpha].push_back(makeBakedEntry(in, in.pMain));

    if(includeHistory && isSolidOrAlphaTest) {
      const size_t alphaIdx = (in.alpha == AlphaSolid) ? 0u : 1u;
      if(in.pHistoryGBuffer != 0)
        histBuckets[0][alphaIdx].push_back(makeBakedEntry(in, in.pHistoryGBuffer));
      if(in.pHistoryDepth != 0)
        histBuckets[1][alphaIdx].push_back(makeBakedEntry(in, in.pHistoryDepth));
      if(in.pHistoryVerify != 0)
        histBuckets[2][alphaIdx].push_back(makeBakedEntry(in, in.pHistoryVerify));
      }
    }

  std::sort(tbl.vsmDraws.begin(),    tbl.vsmDraws.end(),    alphaGroupedDrawLess);
  std::sort(tbl.hiZDraws.begin(),    tbl.hiZDraws.end(),    alphaGroupedDrawLess);
  std::sort(tbl.shadowDraws.begin(), tbl.shadowDraws.end(), alphaGroupedDrawLess);

  for(size_t a = 0; a < AlphaFuncCount; ++a) {
    auto& bucket = mainBuckets[a];
    if(isOpaqueGroupedAlpha(uint8_t(a)))
      std::sort(bucket.begin(), bucket.end(), groupedDrawLess);
    const uint32_t begin = uint32_t(tbl.mainDraws.size());
    const uint32_t count = uint32_t(bucket.size());
    tbl.mainSlices[a] = {begin, count};
    tbl.mainDraws.insert(tbl.mainDraws.end(), bucket.begin(), bucket.end());
    }

  if(includeHistory) {
    for(size_t fam = 0; fam < 3; ++fam) {
      for(size_t alphaIdx = 0; alphaIdx < 2; ++alphaIdx) {
        auto& bucket = histBuckets[fam][alphaIdx];
        std::sort(bucket.begin(), bucket.end(), groupedDrawLess);
        const uint32_t begin = uint32_t(tbl.historyDraws.size());
        const uint32_t count = uint32_t(bucket.size());
        tbl.historySlices[fam][alphaIdx] = {begin, count};
        tbl.historyDraws.insert(tbl.historyDraws.end(), bucket.begin(), bucket.end());
        }
      }
    }

  return tbl;
  }

struct DrawBindStateModel {
  uintptr_t boundPipeline        = 0;
  uint32_t  boundBucketId        = 0xFFFFFFFFu;
  uintptr_t boundDiffuseId       = 0;
  int8_t    boundSamplerIsShadow = -1;
  bool      commonBound          = false;
  bool      bindlessGeoBound     = false;
  bool      bindlessTexBound     = false;
  bool      bindlessMapsBound    = false;
  bool      bindlessMorphBound   = false;
  bool      shadowBound          = false;
  bool      sceneInfoBound       = false;
  bool      waterfallBound       = false;
  bool      riverBound           = false;
  bool      fogBound             = false;
  bool      landscapeBound       = false;
  bool      treePoseBound        = false;

  bool bindPipeline(uintptr_t psoId) noexcept {
    if(psoId != 0 && boundPipeline == psoId)
      return false;
    boundPipeline = psoId;
    return true;
    }

  void enterBindless() noexcept {
    boundBucketId        = 0xFFFFFFFFu;
    boundDiffuseId       = 0;
    boundSamplerIsShadow = -1;
    }

  void enterBindfull() noexcept {
    bindlessGeoBound  = false;
    bindlessTexBound  = false;
    bindlessMapsBound = false;
    }

  bool bindBucketGeo(uint32_t bucketId) noexcept {
    if(boundBucketId == bucketId)
      return false;
    boundBucketId = bucketId;
    return true;
    }

  bool bindDiffuse(uintptr_t texId) noexcept {
    if(texId != 0 && boundDiffuseId == texId)
      return false;
    boundDiffuseId = texId;
    return true;
    }

  bool bindSampler(bool isShadowView) noexcept {
    const int8_t s = isShadowView ? int8_t(1) : int8_t(0);
    if(boundSamplerIsShadow == s)
      return false;
    boundSamplerIsShadow = s;
    return true;
    }

  void markLandscapeBound() noexcept {
    landscapeBound = true;
    waterfallBound = false; // shares slot 26 (L_EnvField)
    treePoseBound  = false; // shares slot 27 (L_TreePoses)
    }

  void markBindlessMorphBound() noexcept {
    bindlessMorphBound = true;
    treePoseBound      = false; // shares slots 10/11
    }

  void markBindfullMorphBound() noexcept {
    bindlessMorphBound = false;
    treePoseBound      = false; // shares slots 10/11
    }

  void markTreePoseBound() noexcept {
    treePoseBound      = true;
    bindlessMorphBound = false; // shares slots 10/11
    landscapeBound     = false; // shares slot 27
    }

  void markWaterfallBound() noexcept {
    waterfallBound = true;
    landscapeBound = false; // shares slot 26 (L_GrassBorder)
    }

  void markBindfullMapsBound() noexcept {
    bindlessMapsBound = false;
    riverBound        = false; // shares slots 23/24
    }
  };

enum class PfxPassMask : uint8_t {
  None        = 0u,
  Gbuf        = 1u << 0u,
  Shadow      = 1u << 1u,
  Multiply    = 1u << 2u,
  Translucent = 1u << 3u,
  Haze        = 1u << 4u,
  };

constexpr PfxPassMask operator|(PfxPassMask a, PfxPassMask b) noexcept {
  return PfxPassMask(uint8_t(a) | uint8_t(b));
  }
constexpr PfxPassMask& operator|=(PfxPassMask& a, PfxPassMask b) noexcept {
  a = a | b;
  return a;
  }
constexpr PfxPassMask operator&(PfxPassMask a, PfxPassMask b) noexcept {
  return PfxPassMask(uint8_t(a) & uint8_t(b));
  }
constexpr PfxPassMask& operator&=(PfxPassMask& a, PfxPassMask b) noexcept {
  a = a & b;
  return a;
  }
constexpr bool hasPfxPass(PfxPassMask mask, PfxPassMask bit) noexcept {
  return (uint8_t(mask) & uint8_t(bit)) != 0u;
  }

struct PfxBindStateModel {
  uintptr_t boundPso             = 0;
  bool      commonBound          = false;
  bool      shadowBound          = false;
  bool      sceneInfoBound       = false;
  bool      fogBound             = false;
  bool      irradianceBound      = false;
  uint8_t   sceneClrKind         = 0u; // 0 = unset, 1 = sceneColor, 2 = sceneHaze
  uint8_t   gDepthClampKind      = 0u; // 0 = unset, 1 = MirroredRepeat, 2 = ClampToEdge
  int8_t    boundSamplerIsShadow = -1; // -1 = unset, 0 = anisotropy, 1 = trilinear
  uintptr_t diffuseId            = 0;
  };

struct PfxBindStep {
  bool bindDiffuse      = false;
  bool bindSampler      = false;
  bool bindShadow       = false;
  bool bindSceneClr     = false;
  bool bindGDepthMirror = false;
  bool bindGDepthClamp  = false;
  bool bindFog          = false;
  bool bindIrradiance   = false;
  bool bindCommon       = false;
  bool bindPfx          = true; // L_Pfx is never cached across draws
  bool pushData         = false;
  bool bindPso          = false;
  };

inline PfxBindStep evaluatePfxBind(PfxBindStateModel& st, uintptr_t psoId, uint8_t alpha,
                                   bool isMainView, bool isShadowView, uintptr_t diffuseId,
                                   bool isHaze) noexcept {
  PfxBindStep step;

  if(isMainView || isTextureInShadowPassAlpha(alpha)) {
    step.bindDiffuse = (diffuseId == 0 || st.diffuseId != diffuseId);
    st.diffuseId = diffuseId;

    const int8_t smp = isShadowView ? int8_t(1) : int8_t(0);
    step.bindSampler = (st.boundSamplerIsShadow != smp);
    st.boundSamplerIsShadow = smp;
    }

  if(isMainView && isShadowmapRequiredAlpha(alpha) && !st.shadowBound) {
    step.bindShadow = true;
    st.shadowBound  = true;
    }

  if(isMainView && isSceneInfoRequiredAlpha(alpha)) {
    const uint8_t clrKind = isHaze ? uint8_t(2) : uint8_t(1);
    step.bindSceneClr     = (st.sceneClrKind != clrKind);
    st.sceneClrKind       = clrKind;
    step.bindGDepthMirror = (st.gDepthClampKind != uint8_t(1));
    st.gDepthClampKind    = uint8_t(1);
    st.sceneInfoBound     = true;
    }

  if(isMainView && (alpha == AlphaTransparent || alpha == AlphaAdditiveLight)) {
    step.bindGDepthClamp = (st.gDepthClampKind != uint8_t(2));
    st.gDepthClampKind   = uint8_t(2);
    }

  if(isMainView && isFogRequiredAlpha(alpha) && !st.fogBound) {
    step.bindFog = true;
    st.fogBound  = true;
    }

  if(isMainView && alpha == AlphaTransparent && !st.irradianceBound) {
    step.bindIrradiance = true;
    st.irradianceBound  = true;
    }

  if(!st.commonBound) {
    step.bindCommon = true;
    st.commonBound  = true;
    }

  step.bindPfx  = true;
  step.pushData = isMainView && (alpha == AlphaTransparent || alpha == AlphaAdditiveLight || alpha == AlphaGhost);
  step.bindPso  = (psoId == 0 || st.boundPso != psoId);
  st.boundPso   = psoId;

  return step;
  }

} // namespace EncodeBatchOpt
