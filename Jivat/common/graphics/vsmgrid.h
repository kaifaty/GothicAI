#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Point>
#include <Tempest/Vec>

#include <cmath>
#include <cstdint>

// World-grid page-snapped orthographic view for the sun's virtual shadow map (VSM).
// Mip 0 spans [-SmWidth, +SmWidth] across PageTableSize pages (64 cm/page, 0.5 cm/texel).
// Snapping the clipmap origin to integer mip-0 pages and adding a per-mip fractional page bias
// (mipPageBias, mirrored in vsm_common.glsl) locks every mip 0..15 to its own world page grid
// so camera translation never slides sun shadow texels or page boundaries.
namespace VsmSunGrid {

constexpr double  SmWidth       = 1024.0;          // cm, mip-0 half-extent (2048 cm total)
constexpr double  SmDepth       = 10.0 * 5120.0;   // cm, orthographic depth range
constexpr int32_t PageTableSize = 32;              // VSM_PAGE_TBL_SIZE
constexpr int32_t PageMips      = 16;              // VSM_PAGE_MIPS
constexpr double  Mip0PageCm    = (2.0 * SmWidth) / double(PageTableSize); // 64.0 cm
constexpr double  DepthSnapCm   = SmDepth / 256.0; // 200.0 cm (exact 1/256 depth quantum)

struct View {
  Tempest::Matrix4x4 view;
  Tempest::Matrix4x4 viewLwc;
  Tempest::Point     pageOrigin = {};
  float              depthAnchor = 0.5f; // changes only when the depth range snaps, not while the sun turns

  // The snapped range in quanta of DepthSnapCm. A depth drawn at step a reads as depth+(a-b)/DepthSteps at step b.
  static int32_t depthStep(float anchor) { return int32_t(std::lround((0.5-double(anchor))*(SmDepth/DepthSnapCm))); }
  };

struct Vec3d { double x = 0, y = 0, z = 0; };

inline double dot(Vec3d a, Vec3d b) { return a.x*b.x + a.y*b.y + a.z*b.z; }

struct Axes { Vec3d x, y, z; };

inline Axes axes(const Tempest::Vec3& ldir) {
  const auto cross = [](Vec3d a, Vec3d b) -> Vec3d {
    return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
    };
  const auto norm = [](Vec3d v) -> Vec3d {
    const double l = std::sqrt(dot(v, v));
    return l>0.0 ? Vec3d{v.x/l, v.y/l, v.z/l} : Vec3d{0.0, 1.0, 0.0};
    };
  Axes ret;
  ret.z = norm({double(ldir.x), double(ldir.y), double(ldir.z)});
  const Vec3d up = std::abs(ret.z.z)<0.999 ? Vec3d{0.0, 0.0, 1.0} : Vec3d{1.0, 0.0, 0.0};
  ret.x = norm(cross(ret.z, up));
  ret.y = cross(ret.x, ret.z);
  return ret;
  }

// Keeps the point at the camera in place on the light's axes while the sun turns. Without it the light's space
// turns about the world's origin: hundreds of metres away from it a frame of the day moves every page by several
// texels, and a cached page no longer matches the receivers that read it. The shift is constant while the sun stands.
class Anchor final {
  public:
    const Vec3d& follow(const Tempest::Vec3& pivot, const Tempest::Vec3& ldir) {
      const bool same = valid && ldir.x==dir.x && ldir.y==dir.y && ldir.z==dir.z;
      if(same)
        return shift;
      if(valid) {
        const Vec3d p = {double(pivot.x), double(pivot.y), double(pivot.z)};
        const Axes  a = axes(dir), b = axes(ldir);
        const Vec3d d = {dot(a.x,p)-dot(b.x,p), dot(a.y,p)-dot(b.y,p), dot(a.z,p)-dot(b.z,p)};
        // A jump of the clock redraws every page anyway. Start from the plain grid, so the shift stays bounded.
        const bool jump = dot(a.z,b.z)<0.9998 || dot(a.x,b.x)<0.9998;
        shift = jump ? Vec3d() : Vec3d{shift.x+d.x, shift.y+d.y, shift.z+d.z};
        }
      dir   = ldir;
      valid = true;
      return shift;
      }

  private:
    Vec3d         shift;
    Tempest::Vec3 dir   = {};
    bool          valid = false;
  };

inline Tempest::Point mipRemainder(int32_t mip, Tempest::Point pageOrigin) {
  if(mip<=0 || mip>=PageMips)
    return {};
  const int32_t mask     = (1 << mip) - 1;
  const int32_t halfSpan = 1 << (mip - 1);
  return {
    ((pageOrigin.x + halfSpan) & mask) - halfSpan,
    ((pageOrigin.y + halfSpan) & mask) - halfSpan,
    };
  }

// Fractional page offset in [-0.5, +0.5) that aligns mip's virtual page table with the world page grid.
inline Tempest::Vec2 mipPageBias(int32_t mip, Tempest::Point pageOrigin) {
  if(mip<=0 || mip>=PageMips)
    return {};
  const auto  rem = mipRemainder(mip, pageOrigin);
  const float inv = 1.f / float(1 << mip);
  return {float(rem.x)*inv, float(rem.y)*inv};
  }

// Integer world-page index at the centre of mip's virtual page table (table cell 16).
inline Tempest::Point mipWorldOrigin(int32_t mip, Tempest::Point pageOrigin) {
  if(mip<=0 || mip>=PageMips)
    return pageOrigin;
  const auto rem = mipRemainder(mip, pageOrigin);
  return {(pageOrigin.x - rem.x) >> mip, (pageOrigin.y - rem.y) >> mip};
  }

inline View build(const Tempest::Vec3& targetWorld, const Tempest::Vec3& originLwc, const Tempest::Vec3& ldir,
                  const Vec3d& shift = {}) {
  const Axes  light = axes(ldir);
  const Vec3d x = light.x, y = light.y, z = light.z;

  const Vec3d target = {double(targetWorld.x), double(targetWorld.y), double(targetWorld.z)};
  const Vec3d origin = {double(originLwc.x),   double(originLwc.y),   double(originLwc.z)};

  const int32_t ox     = int32_t(std::floor((dot(x, target) + shift.x) / Mip0PageCm + 0.5));
  const int32_t oy     = int32_t(std::floor((dot(y, target) + shift.y) / Mip0PageCm + 0.5));
  const double  ozStep = std::floor((dot(z, target) + shift.z) / DepthSnapCm + 0.5);

  const double invW = 1.0 / SmWidth;
  const double invD = 1.0 / SmDepth;

  // World-space translation: Mip0PageCm/SmWidth = 1/16, DepthSnapCm/SmDepth = 1/256 (exact powers of two).
  const double tx = shift.x*invW - double(ox) * (Mip0PageCm * invW);
  const double ty = shift.y*invW - double(oy) * (Mip0PageCm * invW);
  const double az = 0.5 - ozStep * (DepthSnapCm * invD);
  const double tz = shift.z*invD + az;

  // LWC translation: (originLwc - anchor) projected in double so large world coordinates cancel before float cast.
  const double txLwc = (dot(x, origin) + shift.x - double(ox) * Mip0PageCm) * invW;
  const double tyLwc = (dot(y, origin) + shift.y - double(oy) * Mip0PageCm) * invW;
  const double tzLwc = 0.5 + (dot(z, origin) + shift.z - ozStep * DepthSnapCm) * invD;

  const auto makeMat = [&](double mx, double my, double mz) {
    return Tempest::Matrix4x4(
      float(x.x * invW), float(x.y * invW), float(x.z * invW), float(mx),
      float(y.x * invW), float(y.y * invW), float(y.z * invW), float(my),
      float(z.x * invD), float(z.y * invD), float(z.z * invD), float(mz),
      0.f,               0.f,               0.f,               1.f);
    };

  View ret;
  ret.view       = makeMat(tx, ty, tz);
  ret.viewLwc    = makeMat(txLwc, tyLwc, tzLwc);
  ret.pageOrigin = {ox, oy};
  ret.depthAnchor = float(az);
  return ret;
  }

}
