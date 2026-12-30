#pragma once

#include "graphics/vsmgrid.h"
#include "settings.h"

#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <vector>

// Nanite Phase 3.3 + 5.1b — Virtual Shadow Map Static Sun & Omni Page Cache (platform layer).
//
// Caches static sun shadow pages and static omni-lamp cube faces in a shared persistent 8192x8192 Depth16
// atlas (64x64 = 4096 physical 128x128 tiles, +0 MB extra VRAM):
//   - Rows 0..31  (2048 tiles): Sun static pages keyed by exact VsmSunGrid world coordinates (wx, wy, mip)
//     via a 32x32x16 toroidal tag table with in-place physical slot reuse.
//   - Rows 32..63 (2048 tiles): Omni-lamp static cube faces partitioned into 3 zero-fragmentation size buckets:
//       * 80 slots of 4x4  (rows 32..51, 1280 tiles)
//       * 96 slots of 2x2  (rows 52..57,  384 tiles)
//       * 384 slots of 1x1 (rows 58..63,  384 tiles)
//     Keyed by (lightId * 6 + face, lightSpatialEpoch, worldStaticEpoch, faceSize) with LRU eviction and
//     automatic uncached fallback for volatile/moving lamps or bucket overflow.
//   - Per-tile persistent ownership in per-frame pageData skips full 8192x8192 clears and redundant
//     staticPageData -> pageData copies on every clean static tile (Vulkan & Apple Metal TBDR).
// Runtime switches:
//   - [INTERNAL] vsmCache=0|1 (default 1), JIVAT_VSM_CACHE=0|1 overrides INI.
//   - [INTERNAL] vsmOmniCache=0|1 (default 1), JIVAT_VSM_OMNI_CACHE=0|1 overrides INI.
namespace VsmCache {

constexpr uint32_t PagePerRow         = 64u;   // 8192 / 128
constexpr uint32_t MaxPhysicalPages   = 4096u; // 64x64 pages of 128x128 in 8192x8192 atlas
constexpr uint32_t SunStaticRows      = 32u;
constexpr uint32_t MaxSunPhysicalPages = SunStaticRows * PagePerRow; // 2048 (rows 0..31)
constexpr uint32_t OmniSlots4         = 80u;   // rows 32..51: 16x5 blocks of 4x4 (1280 tiles)
constexpr uint32_t OmniSlots2         = 96u;   // rows 52..57: 32x3 blocks of 2x2 (384 tiles)
constexpr uint32_t OmniSlots1         = 384u;  // rows 58..63: 64x6 blocks of 1x1 (384 tiles)
constexpr uint32_t OmniTotalSlots     = OmniSlots4 + OmniSlots2 + OmniSlots1; // 560
constexpr uint32_t TableDim           = uint32_t(VsmSunGrid::PageTableSize); // 32
constexpr uint32_t TableMips          = uint32_t(VsmSunGrid::PageMips);      // 16
constexpr uint32_t ToroidalCells      = TableDim * TableDim * TableMips;     // 16384
constexpr float    DefaultSunDeltaDeg = 0.05f;
constexpr uint32_t DispMaxMip         = 2u;    // depth-only displacement shadows in near mips 0..2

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

inline std::optional<bool>& enabledOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline bool enabled() {
  if(const auto& ov = enabledOverride(); ov.has_value())
    return *ov;
  bool on = true;
  if(const char* env = std::getenv("JIVAT_VSM_CACHE"); env!=nullptr && *env!='\0')
    parseSwitch(env, on);
  return on;
  }

inline void setEnabled(std::optional<bool> ov) {
  enabledOverride() = ov;
  }

inline std::optional<bool>& omniEnabledOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline bool omniCacheEnabled() {
  if(const auto& ov = omniEnabledOverride(); ov.has_value())
    return *ov;
  bool on = true;
  if(const char* env = std::getenv("JIVAT_VSM_OMNI_CACHE"); env!=nullptr && *env!='\0')
    parseSwitch(env, on);
  return on;
  }

inline void setOmniCacheEnabled(std::optional<bool> ov) {
  omniEnabledOverride() = ov;
  }

inline std::optional<bool>& emptySkipOverride() {
  static std::optional<bool> ov;
  return ov;
  }

inline void setEmptySkipOverride(std::optional<bool> ov) {
  emptySkipOverride() = ov;
  }

inline bool resolveEmptySkip(bool iniEnabled, const char* envValue) {
  if(const auto& ov = emptySkipOverride(); ov.has_value())
    return *ov;
  bool val = iniEnabled;
  if(envValue!=nullptr && *envValue!='\0')
    parseSwitch(envValue, val);
  return val;
  }

inline bool envOrIniEmptySkip(bool& fromEnv) {
  bool iniVal = true;
  if(::Settings::exists()) {
    const auto ini = ::Settings::getS("INTERNAL", "vsmEmptySkip");
    if(!ini.empty())
      parseSwitch(ini, iniVal);
    }
  const char* env = std::getenv("JIVAT_VSM_EMPTY_SKIP");
  bool val = iniVal;
  if(env!=nullptr && *env!='\0' && parseSwitch(env, val)) {
    fromEnv = true;
    return val;
    }
  fromEnv = false;
  return iniVal;
  }

inline bool isEmptySkipEnabled(bool settingsValue) {
  if(const auto& ov = emptySkipOverride(); ov.has_value())
    return *ov;
  return settingsValue;
  }

constexpr uint32_t CacheDrawWords          = 28u;
constexpr uint32_t CacheDrawVisIndOffset   = 4u  * sizeof(uint32_t); // 16u
constexpr uint32_t CacheDrawCullIndOffset  = 16u * sizeof(uint32_t); // 64u
constexpr uint32_t CacheDrawPagedIndOffset = 20u * sizeof(uint32_t); // 80u
constexpr uint32_t CacheDrawPack0IndOffset = 24u * sizeof(uint32_t); // 96u

struct DirtyIndirectLayout {
  uint32_t vis[4]   = {0u, 1u, 1u, 0u};
  uint32_t cull[4]  = {0u, 1u, 1u, 0u};
  uint32_t paged[4] = {0u, 1u, 1u, 0u};
  uint32_t pack0[4] = {0u, 1u, 1u, 0u};
  };

constexpr DirtyIndirectLayout computeDirtyIndirect(bool hasDirty, uint32_t visGroupsX, uint32_t visGroupsY,
                                                   uint32_t cullGroupsX, uint32_t pagedGroupsX) {
  if(!hasDirty)
    return {};
  return {
    {visGroupsX,   visGroupsY, 1u, 0u},
    {cullGroupsX,  1u,         1u, 0u},
    {pagedGroupsX, 1u,         1u, 0u},
    {1u,           1u,         1u, 0u},
    };
  }

// Physical top-left tile coordinates in staticPageData (rows 32..63) for an omni cache slot [0..559].
inline uint32_t omniSlotSize(uint32_t slot) {
  if(slot < OmniSlots4)
    return 4u;
  if(slot < OmniSlots4 + OmniSlots2)
    return 2u;
  return 1u;
  }

inline uint32_t omniSlotPhysBase(uint32_t slot) {
  if(slot < OmniSlots4) {
    const uint32_t col = (slot % 16u) * 4u;
    const uint32_t row = 32u + (slot / 16u) * 4u;
    return row * PagePerRow + col;
    }
  if(slot < OmniSlots4 + OmniSlots2) {
    const uint32_t i   = slot - OmniSlots4;
    const uint32_t col = (i % 32u) * 2u;
    const uint32_t row = 52u + (i / 32u) * 2u;
    return row * PagePerRow + col;
    }
  const uint32_t i   = slot - (OmniSlots4 + OmniSlots2);
  const uint32_t col = i % 64u;
  const uint32_t row = 58u + (i / 64u);
  return row * PagePerRow + col;
  }

inline float sunDeltaDeg() {
  float deg = DefaultSunDeltaDeg;
  if(const char* env = std::getenv("JIVAT_VSM_CACHE_SUN_DEG"); env!=nullptr && *env!='\0') {
    char* end = nullptr;
    const float parsed = std::strtof(env, &end);
    if(end!=env && *end=='\0' && std::isfinite(parsed) && parsed>=0.f && parsed<=15.f)
      deg = parsed;
    }
  return deg;
  }

inline float sunCosThreshold() {
  const double rad = double(sunDeltaDeg()) * (3.14159265358979323846 / 180.0);
  return float(std::cos(rad));
  }

// Per-mip angular tolerance for staggered VSM sun cache refreshes:
// near mips (0..2) keep exact base tolerance (0.05 deg), coarser mips scale up with texel size (capped at 0.8 deg)
// so gradual time-of-day sun rotation avoids invalidating all 16 mips in one frame.
inline float mipSunCosThreshold(uint32_t mip) {
  const float baseDeg = sunDeltaDeg();
  const float scale   = (mip <= 2u) ? 1.f : float(1u << std::min<uint32_t>(mip - 2u, 4u));
  const float deg     = std::min(baseDeg * scale, std::max(baseDeg, 0.8f));
  const double rad    = double(deg) * (3.14159265358979323846 / 180.0);
  return float(std::cos(rad));
  }

// vsm_cache_sync.comp. World pages are indexed independently of the camera's snapped origin.
struct SyncPush {
  enum Phase : uint32_t { Sync, Probe, Apply, Mark };
  uint32_t mipEpoch[TableMips] = {};
  uint32_t resetEpoch = 0; // tags of an older epoch do not own a physical slot
  Phase    phase = Sync;
  uint32_t lo16 = 0, hi16 = 0;

  static constexpr uint32_t pack(int32_t x, int32_t y) {
    return uint32_t(uint16_t(x)) | (uint32_t(uint16_t(y)) << 16u);
    }

  bool project(const Tempest::Matrix4x4& view, Tempest::Point pageOrigin, const double lo[3], const double hi[3]) {
    // The translation in VsmSunGrid::build cancels the page origin, up to the sun anchor's shift. Project the
    // world AABB onto the two light axes and keep a page on either side for quantization and rounding.
    int32_t first[2], last[2];
    for(int i=0; i<2; ++i) {
      double a = (VsmSunGrid::PageTableSize/2)*double(view.at(3,i)) + double(i==0 ? pageOrigin.x : pageOrigin.y);
      double b = a;
      for(int j=0; j<3; ++j) {
        const double axis = (VsmSunGrid::PageTableSize/2)*double(view.at(j,i));
        a += axis * (axis<0 ? hi[j] : lo[j]);
        b += axis * (axis<0 ? lo[j] : hi[j]);
        }
      if(!(a>=-32767 && a<=b && b<32767))
        return false;
      first[i] = int32_t(std::floor(a))-1;
      last [i] = int32_t(std::floor(b))+1;
      }
    lo16 = pack(first[0], first[1]);
    hi16 = pack(last [0], last [1]);
    phase = Probe;
    return true;
    }
  };
static_assert(sizeof(SyncPush)==80);

constexpr uint32_t NearTurns = 16; // VSM_NEAR_TURNS
constexpr uint32_t LateTurns = 16; // VSM_LATE_TURNS

// JIVAT_VSM_LATE_TURNS=0: every page of a mip is redrawn in the frame the sun has turned by its tolerance, and
// all of them when the depth range snaps.
inline uint32_t lateTurns() {
  static const uint32_t turns = [] {
    const char* v = std::getenv("JIVAT_VSM_LATE_TURNS");
    return v!=nullptr && std::string_view(v)=="0" ? 0u : LateTurns;
    }();
  return turns;
  }

// The same shader with NEAR_BUDGET: crowns at rest are cached on the finest mips too.
struct NearSyncPush {
  SyncPush sync;
  float    nearReach = 0;
  uint32_t nearTurn  = 0;
  uint32_t frame     = 0;
  uint32_t lateTurns = 0; // 0: a late page is redrawn at once
  int32_t  depthStep = 0; // VsmSunGrid::View::depthStep
  uint32_t reset     = 0; // the slots were handed out anew this frame
  uint32_t lateLag[TableMips/4] = {}; // Controller::lateLag of every mip, a byte each
  uint32_t sectorCut = 0;
  };
static_assert(sizeof(NearSyncPush)==124);

// Counters of vsm_cache_retry.comp and the ring of slots that pages out of sight have given back.
constexpr uint32_t NearBudgetWords = 8 + MaxSunPhysicalPages;

// CPU epoch controller tracking sun direction (per-mip staggered), depth snap anchor, world/static revision, and displacement state.
class Controller final {
  public:
    uint32_t epoch() const { return epoch_; }
    uint32_t resetEpoch() const { return resetEpoch_; }
    uint32_t mipEpoch(uint32_t mip) const { return mip < TableMips ? mipEpoch_[mip] : epoch_; }
    const std::array<uint32_t, TableMips>& mipEpochs() const { return mipEpoch_; }
    bool     hardReset() const { return lastHardReset_; }

    // How far behind the mip's epoch a page may be to wait for its turn: two refreshes of this very mip. The epoch is
    // common to all mips, so the distance between two refreshes of one depends on the others.
    uint32_t lateLag(uint32_t mip) const { return std::min(mipEpoch_[mip] - mipBefore_[mip][1], 255u); }
    void     lateLags(uint32_t (&out)[TableMips/4]) const {
      for(uint32_t m=0; m<TableMips; ++m)
        out[m/4u] = (m%4u==0u ? 0u : out[m/4u]) | (lateLag(m) << (8u*(m%4u)));
      }
    uint32_t dirtyMipMask() const { return lastDirtyMipMask_; }
    const char* resetCause() const { return resetCause_; }
    bool     valid() const { return valid_; }

    void invalidate() {
      valid_ = false;
      }

    // Only a complete sequence of bounded additions can retain this epoch. update()
    // still checks the original sun direction, depth anchor and displacement mode.
    bool advance(uint64_t from, uint64_t rev) {
      if(!valid_ || from!=staticRev_ || rev<=from)
        return false;
      staticRev_ = rev;
      return true;
      }

    uint64_t revision() const { return staticRev_; }

    // Updates cache validity for the current frame. Returns true if any mip was invalidated.
    // hardReset() is true only when all mips and the physical slot allocator must reset (world/depth/disp/forced).
    // Gradual sun rotation invalidates only dirty mips in-place (preserving warm far mips and physical slots).
    bool update(const Tempest::Vec3& sunDir, float sunDepthTz, uint64_t staticRev,
                bool dispEnabled, bool forceInvalidate = false, bool gradual = false) {
      const float len = std::sqrt(sunDir.x*sunDir.x + sunDir.y*sunDir.y + sunDir.z*sunDir.z);
      const Tempest::Vec3 dir = len > 1e-6f ? Tempest::Vec3(sunDir.x/len, sunDir.y/len, sunDir.z/len)
                                            : Tempest::Vec3(0.f, 1.f, 0.f);
      const bool depthMatch = valid_ && std::abs(sunDepthTz - depthTz_) < 1e-6f;
      // gradual: a streamed object makes every page late, once a round of turns however many arrive in it.
      const bool lateCasters = gradual && valid_ && staticRev != staticRev_ && dispEnabled == dispEnabled_;
      if(lateCasters)
        staticRev_ = staticRev;
      const bool revMatch   = valid_ && (staticRev == staticRev_) && (dispEnabled == dispEnabled_);
      // Once cumulative sun rotation reaches the coarsest mip tolerance (0.80 deg by default),
      // promote to a full hard reset so inactive toroidal slots from earlier camera views are reclaimed.
      const float resetDot  = dir.x*resetSunDir_.x + dir.y*resetSunDir_.y + dir.z*resetSunDir_.z;
      const bool  fullSun   = valid_ && (resetDot < mipSunCosThreshold(TableMips - 1u));
      // gradual: pages out of sight give their slots back (vsm_cache_sync.comp), so only a jump of the clock resets.
      if(gradual && valid_)
        resetSunDir_ = dir;

      if(!valid_ || forceInvalidate || !depthMatch || !revMatch || fullSun) {
        resetCause_ = !valid_ || forceInvalidate ? "forced" : !revMatch ? "casters" : !depthMatch ? "depth" : "sun";
        ++epoch_;
        if(epoch_ == 0u)
          epoch_ = 1u;
        resetEpoch_ = epoch_;
        resetSunDir_ = dir;
        mipEpoch_.fill(epoch_);
        mipBefore_.fill({epoch_, epoch_});
        mipSunDir_.fill(dir);
        depthTz_          = sunDepthTz;
        staticRev_        = staticRev;
        dispEnabled_      = dispEnabled;
        valid_            = true;
        lastHardReset_    = true;
        lastDirtyMipMask_ = (1u << TableMips) - 1u;
        castersLate_      = false;
        castersAge_       = 0u;
        return true;
        }

      castersLate_ |= lateCasters;
      castersAge_   = std::min(castersAge_ + 1u, LateTurns);
      const bool allLate = castersLate_ && castersAge_ >= LateTurns;
      if(allLate) {
        castersLate_ = false;
        castersAge_  = 0u;
        }

      uint32_t dirtyMask = allLate ? (1u << TableMips) - 1u : 0u;
      for(uint32_t m = 0u; m < TableMips; ++m) {
        const auto& ref = mipSunDir_[m];
        const float dot = dir.x*ref.x + dir.y*ref.y + dir.z*ref.z;
        if(dot < mipSunCosThreshold(m))
          dirtyMask |= (1u << m);
        }
      lastHardReset_    = false;
      lastDirtyMipMask_ = dirtyMask;
      if(dirtyMask == 0u)
        return false;

      ++epoch_;
      if(epoch_ == 0u) {
        // Wrap safety: force a full reset if 32-bit epoch ever wraps.
        epoch_            = 1u;
        resetEpoch_       = 1u;
        resetSunDir_      = dir;
        mipEpoch_.fill(1u);
        mipBefore_.fill({1u, 1u});
        mipSunDir_.fill(dir);
        lastHardReset_    = true;
        lastDirtyMipMask_ = (1u << TableMips) - 1u;
        return true;
        }
      for(uint32_t m = 0u; m < TableMips; ++m) {
        if((dirtyMask & (1u << m)) != 0u) {
          mipBefore_[m] = {mipEpoch_[m], mipBefore_[m][0]};
          mipEpoch_[m]  = epoch_;
          mipSunDir_[m] = dir;
          }
        }
      return true;
      }

  private:
    uint32_t                             epoch_            = 0u;
    uint32_t                             resetEpoch_       = 0u;
    Tempest::Vec3                        resetSunDir_      = {0.f, 1.f, 0.f};
    std::array<uint32_t, TableMips>      mipEpoch_         = {};
    std::array<std::array<uint32_t,2>, TableMips> mipBefore_ = {}; // the mip's two epochs before
    std::array<Tempest::Vec3, TableMips> mipSunDir_        = {};
    float                                depthTz_          = 0.f;
    uint64_t                             staticRev_        = 0u;
    bool                                 dispEnabled_      = false;
    bool                                 valid_            = false;
    bool                                 castersLate_      = false; // casters changed, the pages do not know yet
    uint32_t                             castersAge_       = 0u;    // frames since the last such round
    const char*                          resetCause_       = "";
    bool                                 lastHardReset_    = false;
    uint32_t                             lastDirtyMipMask_ = 0u;
  };

// CPU epoch controller for static omni-lamp faces: independent of sun direction and camera height.
// Invalidates only on world/static geometry revision changes or explicit world reset.
class OmniController final {
  public:
    uint32_t epoch() const { return epoch_; }
    bool     valid() const { return valid_; }

    void invalidate() {
      valid_ = false;
      }

    bool update(uint64_t staticRev, bool forceInvalidate = false) {
      if(!valid_ || forceInvalidate || staticRev != staticRev_) {
        ++epoch_;
        if(epoch_ == 0u)
          epoch_ = 1u;
        staticRev_ = staticRev;
        valid_     = true;
        return true;
        }
      return false;
      }

  private:
    uint32_t epoch_     = 0u;
    uint64_t staticRev_ = 0u;
    bool     valid_     = false;
  };

// Pure CPU mirror of vsm_cache_sync.comp's 32x32x16 toroidal tag table for unit contract verification.
class ToroidalTable final {
  public:
    struct Tag {
      int32_t  wx       = 0;
      int32_t  wy       = 0;
      int32_t  physSlot = -1;
      uint32_t epoch    = 0u;
      };
    struct LookupResult {
      bool     hit      = false;
      bool     overflow = false;
      uint32_t physSlot = 0xFFFFFFFFu;
      };

    void beginEpoch(uint32_t epoch) {
      epoch_ = epoch;
      allocCursor_ = 0u;
      overflow_ = false;
      }

    uint32_t allocatedSlots() const { return allocCursor_; }
    bool     overflowed() const { return overflow_; }

    static uint32_t toroidalIndex(int32_t wx, int32_t wy, uint32_t mip) {
      const uint32_t tx = uint32_t(wx & int32_t(TableDim - 1u));
      const uint32_t ty = uint32_t(wy & int32_t(TableDim - 1u));
      return mip * (TableDim * TableDim) + ty * TableDim + tx;
      }

    LookupResult access(uint32_t localX, uint32_t localY, uint32_t mip, Tempest::Point pageOrigin) {
      const auto worldOrig = VsmSunGrid::mipWorldOrigin(int32_t(mip), pageOrigin);
      const int32_t wx = worldOrig.x + int32_t(localX) - int32_t(TableDim / 2u);
      const int32_t wy = worldOrig.y + int32_t(localY) - int32_t(TableDim / 2u);
      auto& tag = tags_[toroidalIndex(wx, wy, mip)];
      if(tag.epoch == epoch_ && tag.wx == wx && tag.wy == wy &&
         tag.physSlot >= 0 && uint32_t(tag.physSlot) < MaxSunPhysicalPages)
        return {true, false, uint32_t(tag.physSlot)};

      uint32_t slot = 0xFFFFFFFFu;
      if(tag.epoch == epoch_ && tag.physSlot >= 0 && uint32_t(tag.physSlot) < MaxSunPhysicalPages) {
        slot = uint32_t(tag.physSlot); // in-place reuse of scrolled-out toroidal cell
        } else if(allocCursor_ < MaxSunPhysicalPages) {
        slot = allocCursor_++;
        } else {
        overflow_ = true;
        return {false, true, 0xFFFFFFFFu};
        }
      tag = {wx, wy, int32_t(slot), epoch_};
      return {false, false, slot};
      }

  private:
    std::array<Tag, ToroidalCells> tags_ {};
    uint32_t                       epoch_       = 0u;
    uint32_t                       allocCursor_ = 0u;
    bool                           overflow_    = false;
  };

// Pure CPU mirror of vsm_omni_cache_sync.comp's 3-bucket static omni-face pool (80x 4x4, 96x 2x2, 384x 1x1).
class OmniPoolTable final {
  public:
    struct SlotMeta {
      uint32_t faceKey       = 0u; // faceIdx + 1, 0 = empty
      uint32_t lightEpoch    = 0u;
      uint32_t worldEpoch    = 0u;
      uint32_t lastUsedFrame = 0u;
      };
    struct AccessResult {
      bool     hit      = false;
      bool     cached   = false;
      uint32_t slot     = 0xFFFFFFFFu;
      uint32_t physBase = 0xFFFFFFFFu;
      };

    void reset(uint32_t maxFaces) {
      meta_.fill(SlotMeta{});
      faceToSlot_.assign(maxFaces, 0xFFFFFFFFu);
      }

    // Processes a frame's active omni faces in the same 2-phase order as vsm_omni_cache_sync.comp
    // (hits & in-place refreshes mark lastUsedFrame first so LRU eviction never evicts a live face).
    std::vector<AccessResult> syncFrame(uint32_t worldEpoch, uint32_t frameNo,
                                        const std::vector<std::array<uint32_t, 3>>& faces) {
      // faces[i] = {faceIdx, size (1|2|4), lightEpoch (0 = volatile/uncached)}
      std::vector<AccessResult> out(faces.size());
      std::array<std::vector<size_t>, 3> misses;
      auto bucketOf = [](uint32_t sz) -> uint32_t { return sz==4u ? 0u : (sz==2u ? 1u : 2u); };
      auto bucketBegin = [](uint32_t b) -> uint32_t {
        return b==0u ? 0u : (b==1u ? OmniSlots4 : OmniSlots4 + OmniSlots2);
        };
      auto bucketEnd = [](uint32_t b) -> uint32_t {
        return b==0u ? OmniSlots4 : (b==1u ? OmniSlots4 + OmniSlots2 : OmniTotalSlots);
        };

      // Phase 1: hits, in-place refreshes, and release of resized old slots.
      for(size_t i = 0; i < faces.size(); ++i) {
        const uint32_t faceIdx = faces[i][0];
        const uint32_t sz      = faces[i][1];
        const uint32_t lightEp = faces[i][2];
        if(lightEp == 0u || faceIdx >= faceToSlot_.size() || (sz != 1u && sz != 2u && sz != 4u))
          continue; // uncached / volatile
        const uint32_t key     = faceIdx + 1u;
        const uint32_t oldSlot = faceToSlot_[faceIdx];
        if(oldSlot < OmniTotalSlots && meta_[oldSlot].faceKey == key) {
          if(omniSlotSize(oldSlot) == sz) {
            auto& m = meta_[oldSlot];
            const bool isHit = (m.lightEpoch == lightEp && m.worldEpoch == worldEpoch);
            m.lightEpoch    = lightEp;
            m.worldEpoch    = worldEpoch;
            m.lastUsedFrame = frameNo;
            out[i]          = {isHit, true, oldSlot, omniSlotPhysBase(oldSlot)};
            continue;
            }
          // Size changed -> free old slot in its old bucket immediately.
          meta_[oldSlot]       = SlotMeta{};
          faceToSlot_[faceIdx] = 0xFFFFFFFFu;
          }
        misses[bucketOf(sz)].push_back(i);
        }

      // Phase 2: LRU allocation per size bucket from slots not used in frameNo.
      for(uint32_t b = 0u; b < 3u; ++b) {
        if(misses[b].empty())
          continue;
        std::vector<uint32_t> cands;
        for(uint32_t s = bucketBegin(b); s < bucketEnd(b); ++s) {
          if(meta_[s].faceKey == 0u || (meta_[s].lastUsedFrame != frameNo && (frameNo - meta_[s].lastUsedFrame) >= 2u))
            cands.push_back(s);
          }
        std::stable_sort(cands.begin(), cands.end(), [&](uint32_t a, uint32_t c) {
          const bool ae = (meta_[a].faceKey == 0u);
          const bool ce = (meta_[c].faceKey == 0u);
          if(ae != ce)
            return ae;
          return (frameNo - meta_[a].lastUsedFrame) > (frameNo - meta_[c].lastUsedFrame);
          });
        const size_t n = std::min(misses[b].size(), cands.size());
        for(size_t k = 0; k < n; ++k) {
          const size_t   i       = misses[b][k];
          const uint32_t s       = cands[k];
          const uint32_t faceIdx = faces[i][0];
          const uint32_t lightEp = faces[i][2];
          if(meta_[s].faceKey != 0u) {
            const uint32_t oldFace = meta_[s].faceKey - 1u;
            if(oldFace < faceToSlot_.size() && faceToSlot_[oldFace] == s)
              faceToSlot_[oldFace] = 0xFFFFFFFFu;
            }
          meta_[s]             = {faceIdx + 1u, lightEp, worldEpoch, frameNo};
          faceToSlot_[faceIdx] = s;
          out[i]               = {false, true, s, omniSlotPhysBase(s)};
          }
        }
      return out;
      }

    const SlotMeta& slotMeta(uint32_t slot) const { return meta_[slot]; }

  private:
    std::array<SlotMeta, OmniTotalSlots> meta_ {};
    std::vector<uint32_t>                faceToSlot_;
  };

} // namespace VsmCache
