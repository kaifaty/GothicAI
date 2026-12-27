#pragma once

#include "graphics/meshlevels.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

// Analytical distance intervals for VisualObjects::preFrameUpdateLevels (meshlevels.h, treelevelband.h).
// Visual/shadow level selection, canopy vertex-normal switch, and non-active band decisions are piecewise-constant
// functions of screen height K / max(d, 1) (with 1-frame hysteresis settling at shadow nearPx). Between the nearest
// threshold boundaries around d0 the discrete outputs hold; preFrameUpdateLevels re-evaluates only when the squared
// distance leaves [loSq, hiSq) or scene/object inputs change. Continuous transition bands (impostor joint fade or
// active TreeLevelBand) return the singleton [d0Sq, nextafter(d0Sq, +inf)) so a still camera hits and any distance
// change re-evaluates. Shrunk inward by a relative margin (1e-4) and clamped only up to d0Sq so float rounding near
// a threshold costs an extra evaluation, never a stale selection.
namespace MeshLevelInterval {

struct Interval {
  float loSq = 1.f;
  float hiSq = 0.f;

  bool empty() const { return !(loSq < hiSq); }
  bool contains(float sq) const { return sq >= loSq && sq < hiSq; }
  };

struct Params {
  float   atHeight     = 0.f;
  float   py           = 0.f;
  int     resY         = 0;
  float   cardScale    = 1.f;
  float   nearPx       = MeshLevels::ShadowNearDefaultPx;
  float   impostorPx   = 0.f;
  float   cutL2Px      = 0.f;
  std::array<float, MeshLevels::MaxLevels> levelPx = {};
  size_t  levelCount   = 0;
  bool    canImpostor  = false;
  bool    treeBough    = false;
  bool    bandCluster  = false;
  bool    boughCrown   = false;
  bool    isTree       = false;
  bool    isGhost      = false;
  bool    shadowLevels = false;
  bool    fullShadows  = false;
  bool    vsmStats     = false;
  bool    checkCanopy  = false;
  };

struct State {
  MeshLevels::Selection level;
  uint8_t               shadowLevel  = 0;
  bool                  shadowCoarse = false;
  uint32_t              joint        = 0;
  uint32_t              bandWord     = 0;
  };

namespace Detail {

struct HeightRange {
  double lo       = 0.0;
  bool   loStrict = false;
  double hi       = std::numeric_limits<double>::infinity();
  bool   hiStrict = true;

  void tightenLo(double v, bool strict) {
    if(v > lo) {
      lo       = v;
      loStrict = strict;
      } else if(v == lo && strict) {
      loStrict = true;
      }
    }

  void tightenHi(double v, bool strict) {
    if(v < hi) {
      hi       = v;
      hiStrict = strict;
      } else if(v == hi && strict) {
      hiStrict = true;
      }
    }

  bool contains(double h) const {
    if(loStrict ? !(h > lo) : !(h >= lo))
      return false;
    if(hiStrict ? !(h < hi) : !(h <= hi))
      return false;
    return true;
    }

  bool empty() const {
    return lo > hi || (lo == hi && (loStrict || hiStrict));
    }
  };

struct DistRange {
  double lo       = 0.0;
  bool   loStrict = false;
  double hi       = std::numeric_limits<double>::infinity();
  bool   hiStrict = true;
  };

inline bool applyPickBounds(HeightRange& r, const float* px, size_t count, uint8_t level) {
  if(level > count)
    return false;
  if(level < count)
    r.tightenLo(double(px[level]), false);
  if(level > 0)
    r.tightenHi(double(float(px[level - 1] * MeshLevels::Hysteresis)), true);
  return true;
  }

inline DistRange invertHeight(double k, const HeightRange& r) {
  DistRange d;
  if(k == 0.0)
    return d;
  if(r.lo > 0.0) {
    d.hi       = k / r.lo;
    d.hiStrict = r.loStrict;
    } else if(r.lo == 0.0 && r.loStrict) {
    const double minPos = k / double(std::numeric_limits<float>::min());
    if(std::isfinite(minPos)) {
      d.hi       = minPos;
      d.hiStrict = true;
      }
    }
  if(std::isfinite(r.hi)) {
    const double dT = k / r.hi;
    if(dT > 1.0 || (dT == 1.0 && r.hiStrict)) {
      d.lo       = dT;
      d.loStrict = r.hiStrict;
      }
    }
  return d;
  }

} // namespace Detail

inline Interval of(const Params& p, const State& s, float d0Sq) {
  constexpr float inf = std::numeric_limits<float>::infinity();
  if(!std::isfinite(d0Sq) || d0Sq < 0.f)
    return {};
  if(!std::isfinite(p.atHeight) || p.atHeight < 0.f || !std::isfinite(p.py) || p.py == 0.f || p.resY <= 0)
    return {};
  if(!std::isfinite(p.cardScale) || p.cardScale <= 0.f || !std::isfinite(p.nearPx) || p.nearPx < 0.f)
    return {};
  if(!std::isfinite(p.impostorPx) || !std::isfinite(p.cutL2Px))
    return {};
  if(s.level.impostor() && (!p.canImpostor || p.impostorPx <= 0.f))
    return {};

  const size_t glbs = std::min(p.levelCount, MeshLevels::MaxLevels);
  for(size_t i = 0; i < glbs; ++i) {
    if(!std::isfinite(p.levelPx[i]))
      return {};
    }

  const float kVis = p.atHeight * 0.5f * float(p.resY) * std::abs(p.py);
  const float kSh  = p.atHeight * 0.5f * 1080.f * std::abs(p.py);
  if(!std::isfinite(kVis) || (p.isTree && p.shadowLevels && !std::isfinite(kSh)))
    return {};

  const float d0        = std::sqrt(d0Sq);
  const float d0Clamped = std::max(d0, 1.f);
  const float height0   = kVis / d0Clamped;
  if(!std::isfinite(height0))
    return {};

  const auto singleton = [d0Sq]() -> Interval {
    return {d0Sq, std::nextafter(d0Sq, inf)};
    };

  // Continuous fade transitions vary with distance; hold only at the exact d0Sq.
  if((p.canImpostor && p.treeBough && p.impostorPx > 0.f && (s.joint & ~MeshLevels::CanopyVertexNormal) != 0u) ||
     (p.bandCluster && s.bandWord != 0u))
    return singleton();

  Detail::HeightRange vis;

  // 1. Visual level constraints on screen height.
  if(p.bandCluster && !p.isGhost) {
    if(p.canImpostor && p.impostorPx > 0.f) {
      const float  threshImp = p.impostorPx * p.cardScale;
      const double scaleImp  = double(threshImp) / 49.0;
      const double lowImp    = 46.0 * scaleImp;
      const double highImp   = 56.0 * scaleImp;
      if(s.level.impostor()) {
        if(double(height0) > lowImp)
          return singleton();
        vis.tightenHi(lowImp, false);
        } else {
        if(double(height0) < highImp)
          return singleton();
        vis.tightenLo(highImp, false);
        }
      }
    if(!s.level.impostor()) {
      const size_t k = size_t(s.level.glb);
      if(k > glbs)
        return {};
      if(glbs > 0) {
        const size_t maxCheck = std::min(k, glbs - 1);
        for(size_t i = 0; i <= maxCheck; ++i) {
          if(p.levelPx[i] <= 0.f)
            return height0 == 0.f ? Interval{} : singleton();
          }
        }
      for(size_t i = 0; i < k; ++i) {
        const double lowI = 46.0 * (double(p.levelPx[i]) / 49.0);
        if(double(height0) > lowI)
          return singleton();
        vis.tightenHi(lowI, false);
        }
      if(k < glbs) {
        const double scaleK = double(p.levelPx[k]) / 49.0;
        const double lowK   = 46.0 * scaleK;
        const double highK  = 56.0 * scaleK;
        // updateLevelBand copies `shadow = main` when `!(isTree && (shadowLevels || fullShadows))`,
        // so `bandWord` is still non-zero inside `(lowK, highK)` unless tree shadows are on or forced full.
        if(p.boughCrown && p.isTree && (p.shadowLevels || p.fullShadows)) {
          if(double(height0) <= lowK)
            return singleton();
          vis.tightenLo(lowK, true);
          } else {
          if(double(height0) < highK)
            return singleton();
          vis.tightenLo(highK, false);
          }
        }
      }
    } else {
    if(p.canImpostor && p.treeBough && p.impostorPx > 0.f) {
      const float  threshImp = p.impostorPx * p.cardScale;
      const double scaleImp  = double(threshImp) / 49.0;
      const double lowImp    = 46.0 * scaleImp;
      const double highImp   = 56.0 * scaleImp;
      if(s.level.impostor()) {
        if(double(height0) > lowImp)
          return singleton();
        vis.tightenHi(lowImp, false);
        } else {
        if(double(height0) < highImp)
          return singleton();
        vis.tightenLo(highImp, false);
        if(!Detail::applyPickBounds(vis, p.levelPx.data(), glbs, s.level.stage))
          return {};
        }
      } else {
      const size_t card  = (p.canImpostor && p.impostorPx > 0.f) ? 1u : 0u;
      const size_t count = glbs + card;
      float px[MeshLevels::MaxLevels + 1] = {};
      for(size_t i = 0; i < glbs; ++i)
        px[i] = p.levelPx[i];
      if(card != 0u)
        px[glbs] = p.impostorPx * p.cardScale;
      if(!Detail::applyPickBounds(vis, px, count, s.level.stage))
        return {};
      }
    }

  // 2. Canopy vertex-normal constraint on screen height.
  if(p.checkCanopy && !s.level.impostor() && p.cutL2Px > 0.f) {
    if(height0 < p.cutL2Px)
      vis.tightenHi(double(p.cutL2Px), true);
    else
      vis.tightenLo(double(p.cutL2Px), false);
    }

  if(vis.empty() || !vis.contains(double(height0)))
    return singleton();

  // 3. Shadow level and shadowCoarse constraints on 1080p screen height.
  const bool        useBandShadow = p.bandCluster && !p.isGhost && !s.level.impostor();
  const bool        hasShadow     = p.isTree && p.shadowLevels;
  Detail::HeightRange sh;
  float               shHeight0 = 0.f;
  double              kShadow   = double(kSh);

  if(hasShadow) {
    if(useBandShadow) {
      shHeight0 = height0 * 1080.f / float(p.resY);
      kShadow   = double(kVis) * 1080.0 / double(p.resY);
      if(!std::isfinite(shHeight0) || !std::isfinite(kShadow))
        return {};
      if(!p.fullShadows) {
        const uint8_t visualGlb = p.boughCrown ? uint8_t(0) : s.level.glb;
        const auto    lvl       = [&](size_t i) -> uint8_t {
          return std::max(visualGlb, uint8_t(std::min(i, glbs)));
          };
        const uint8_t levels[4] = {visualGlb, lvl(1), lvl(2), lvl(4)};
        constexpr float ShadowPx[3] = {
          MeshLevels::ShadowNearDefaultPx,
          MeshLevels::ShadowFarPx,
          240.f
          };
        for(size_t j = 0; j < 3; ++j) {
          if(levels[j] == levels[j + 1])
            continue;
          const double scaleJ = double(ShadowPx[j]) / 49.0;
          const double lowJ   = 46.0 * scaleJ;
          const double highJ  = 56.0 * scaleJ;
          if(double(shHeight0) <= lowJ)
            sh.tightenHi(lowJ, false);
          else if(double(shHeight0) >= highJ)
            sh.tightenLo(highJ, false);
          else
            return singleton();
          }
        }
      } else {
      shHeight0 = kSh / d0Clamped;
      if(!std::isfinite(shHeight0))
        return {};
      const uint8_t sNear           = p.boughCrown ? uint8_t(0) : s.level.glb;
      const bool    wasSeparateNext = (s.shadowLevel != sNear);
      const float   threshF         = wasSeparateNext ? (p.nearPx * MeshLevels::Hysteresis) : p.nearPx;
      const double  thresh          = double(threshF);
      // 1-frame hysteresis settling guard: if shadowCoarse would flip at the exact same d0 on the next frame, do not cache.
      if(p.vsmStats && s.shadowCoarse != !MeshLevels::shadowUsesVisual(shHeight0, wasSeparateNext, p.nearPx))
        return {};
      if(!p.fullShadows) {
        if(shHeight0 >= threshF) {
          sh.tightenLo(thresh, false);
          } else {
          sh.tightenHi(thresh, true);
          const float shPx[MeshLevels::MaxLevels] = {2400.f, 1400.f, p.nearPx, MeshLevels::ShadowFarPx};
          if(!Detail::applyPickBounds(sh, shPx, glbs, s.shadowLevel))
            return {};
          }
        } else if(p.vsmStats) {
        if(shHeight0 >= threshF)
          sh.tightenLo(thresh, false);
        else
          sh.tightenHi(thresh, true);
        }
      }

    if(sh.empty() || !sh.contains(double(shHeight0)))
      return singleton();
    }

  // 4. Invert height intervals to world-unit distance bounds and intersect.
  const Detail::DistRange dv = Detail::invertHeight(double(kVis), vis);
  double dLo      = dv.lo;
  bool   loStrict = dv.loStrict;
  double dHi      = dv.hi;
  bool   hiStrict = dv.hiStrict;

  if(hasShadow) {
    const Detail::DistRange ds = Detail::invertHeight(kShadow, sh);
    if(ds.lo > dLo) {
      dLo      = ds.lo;
      loStrict = ds.loStrict;
      } else if(ds.lo == dLo) {
      loStrict = loStrict || ds.loStrict;
      }
    if(ds.hi < dHi) {
      dHi      = ds.hi;
      hiStrict = ds.hiStrict;
      } else if(ds.hi == dHi) {
      hiStrict = hiStrict || ds.hiStrict;
      }
    }

  // 5. Un-margined anchor validation before applying relative margin / d0Sq clamping.
  const double d0D  = std::sqrt(double(d0Sq));
  const bool   loOk = loStrict ? (d0D > dLo) : (d0D >= dLo);
  const bool   hiOk = hiStrict ? (d0D < dHi) : (d0D <= dHi);
  if(dLo > dHi || (dLo == dHi && (loStrict || hiStrict)) || !loOk || !hiOk)
    return singleton();

  // 6. Apply conservative inward margin and clamp only up to d0Sq / nextafter(d0Sq, +inf).
  constexpr double margin = 1e-4;

  float loSq = 0.f;
  if(dLo > 0.0) {
    const double loD   = dLo * (1.0 + margin);
    const double loSqD = loD * loD;
    loSq = loSqD >= double(FLT_MAX) ? FLT_MAX : std::nextafter(float(loSqD), inf);
    if(loSq > d0Sq)
      loSq = d0Sq;
    }

  float hiSq = inf;
  if(std::isfinite(dHi)) {
    const double hiD   = dHi * (1.0 - margin);
    const double hiSqD = hiD * hiD;
    if(hiSqD < double(FLT_MAX)) {
      hiSq = std::nextafter(float(hiSqD), 0.f);
      if(hiSq <= d0Sq)
        hiSq = std::nextafter(d0Sq, inf);
      }
    }

  return {loSq, hiSq};
  }

} // namespace MeshLevelInterval
