#pragma once

#include "graphics/vsmgrid.h"

#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>

// Nanite Phase 3.3 — Virtual Shadow Map Static Sun Page Cache (platform layer).
//
// Caches static sun shadow pages in a persistent 8192x8192 Depth16 atlas keyed by exact
// VsmSunGrid world-page coordinates (wx, wy, mip) via a 32x32x16 toroidal tag table:
//   - Stationary sun & static scene -> 0 dirty static pages, 0 static culling/rasterization;
//     cached 128x128 tiles copy directly into the per-frame atlas before dynamic overlay.
//   - Camera walk -> only newly uncovered border pages are dirty; evicted trailing toroidal
//     cells reuse their physical slots in-place with 0 leaks.
//   - Sun direction delta > threshold (~0.05 deg), depth snap change, chunk stream/world rev
//     change, displacement toggle, or physical slot saturation -> O(1) epoch invalidation.
// Runtime switch: [INTERNAL] vsmCache=0|1 (default 1), OPENGOTHIC_VSM_CACHE=0|1 overrides INI.
namespace VsmCache {

constexpr uint32_t MaxPhysicalPages   = 4096u; // 64x64 pages of 128x128 in 8192x8192 atlas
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
  if(const char* env = std::getenv("OPENGOTHIC_VSM_CACHE"); env!=nullptr && *env!='\0')
    parseSwitch(env, on);
  return on;
  }

inline void setEnabled(std::optional<bool> ov) {
  enabledOverride() = ov;
  }

inline float sunCosThreshold() {
  float deg = DefaultSunDeltaDeg;
  if(const char* env = std::getenv("OPENGOTHIC_VSM_CACHE_SUN_DEG"); env!=nullptr && *env!='\0') {
    char* end = nullptr;
    const float parsed = std::strtof(env, &end);
    if(end!=env && *end=='\0' && std::isfinite(parsed) && parsed>=0.f && parsed<=15.f)
      deg = parsed;
    }
  const double rad = double(deg) * (3.14159265358979323846 / 180.0);
  return float(std::cos(rad));
  }

// CPU epoch controller tracking sun direction, depth snap anchor, world/static revision, and displacement state.
class Controller final {
  public:
    uint32_t epoch() const { return epoch_; }
    bool     valid() const { return valid_; }

    void invalidate() {
      valid_ = false;
      }

    // Updates cache validity for the current frame. Returns true if the cache was invalidated
    // (epoch incremented -> GPU static slot allocator must reset to 0).
    bool update(const Tempest::Vec3& sunDir, float sunDepthTz, uint64_t staticRev,
                bool dispEnabled, bool forceInvalidate = false) {
      const float len = std::sqrt(sunDir.x*sunDir.x + sunDir.y*sunDir.y + sunDir.z*sunDir.z);
      const Tempest::Vec3 dir = len > 1e-6f ? Tempest::Vec3(sunDir.x/len, sunDir.y/len, sunDir.z/len)
                                            : Tempest::Vec3(0.f, 1.f, 0.f);
      const float cosThresh = sunCosThreshold();
      const bool dirMatch   = valid_ && (dir.x*sunDir_.x + dir.y*sunDir_.y + dir.z*sunDir_.z) >= cosThresh;
      const bool depthMatch = valid_ && std::abs(sunDepthTz - depthTz_) < 1e-6f;
      const bool revMatch   = valid_ && (staticRev == staticRev_) && (dispEnabled == dispEnabled_);

      if(!valid_ || forceInvalidate || !dirMatch || !depthMatch || !revMatch) {
        ++epoch_;
        if(epoch_ == 0u)
          epoch_ = 1u;
        sunDir_      = dir;
        depthTz_     = sunDepthTz;
        staticRev_   = staticRev;
        dispEnabled_ = dispEnabled;
        valid_       = true;
        return true;
        }
      return false;
      }

  private:
    uint32_t      epoch_       = 0u;
    Tempest::Vec3 sunDir_      = {0.f, 1.f, 0.f};
    float         depthTz_     = 0.f;
    uint64_t      staticRev_   = 0u;
    bool          dispEnabled_ = false;
    bool          valid_       = false;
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
         tag.physSlot >= 0 && uint32_t(tag.physSlot) < MaxPhysicalPages)
        return {true, false, uint32_t(tag.physSlot)};

      uint32_t slot = 0xFFFFFFFFu;
      if(tag.epoch == epoch_ && tag.physSlot >= 0 && uint32_t(tag.physSlot) < MaxPhysicalPages) {
        slot = uint32_t(tag.physSlot); // in-place reuse of scrolled-out toroidal cell
        } else if(allocCursor_ < MaxPhysicalPages) {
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

} // namespace VsmCache
