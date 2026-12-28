// World-grid page-snapped sun VSM (graphics/vsmgrid.h): matrix precision, LWC parity,
// per-mip world-page invariance across positive/negative page origins, and aligned mip bounds.
// CPU only: no device, no game data.
#include "graphics/vsmgrid.h"
#include "graphics/vsmcache.h"

#include <Tempest/Matrix4x4>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace Tempest;

namespace {
size_t assertions = 0;

void require(bool condition, const std::string& message) {
  ++assertions;
  if(!condition)
    throw std::runtime_error(message);
  }

Vec4 apply(const Matrix4x4& m, const Vec4& v) {
  Vec4 r = v;
  m.project(r);
  return r;
  }

// Mirror of vsm_common.glsl helpers for CPU verification.
int32_t vsmCalcMipIndex(Vec2 shPos) {
  const float    d  = std::max(std::abs(shPos.x), std::abs(shPos.y));
  const uint32_t id = uint32_t(d);
  if(id==0u)
    return 0;
  int32_t msb = 0;
  for(uint32_t v=id; v>1u; v>>=1u)
    ++msb;
  return msb + 1;
  }

Vec2 vsmSunPagePos(Vec2 shPos, int32_t mip, Point pageOrigin) {
  const float scale = float(1 << mip);
  const Vec2  bias  = VsmSunGrid::mipPageBias(mip, pageOrigin);
  return Vec2((shPos.x/scale*0.5f + 0.5f)*float(VsmSunGrid::PageTableSize) + bias.x,
              (shPos.y/scale*0.5f + 0.5f)*float(VsmSunGrid::PageTableSize) + bias.y);
  }

int32_t vsmCalcMipIndexAligned(Vec2 shPos, int32_t minMip, Point pageOrigin) {
  int32_t mip = std::max(vsmCalcMipIndex(shPos), minMip);
  if(mip<VsmSunGrid::PageMips) {
    const Vec2 p = vsmSunPagePos(shPos, mip, pageOrigin);
    if(p.x<0.f || p.y<0.f || p.x>=float(VsmSunGrid::PageTableSize) || p.y>=float(VsmSunGrid::PageTableSize))
      ++mip;
    }
  return mip;
  }

void lwcParityAndLargeCoords() {
  const Vec3 dirs[] = {
    Vec3(0.32f, 0.78f, -0.54f),
    Vec3(-0.61f, 0.25f, 0.75f),
    Vec3(0.0f, 0.01f, 0.99995f), // exercises alternate up-vector branch (|z| >= 0.999)
    Vec3(0.0f, 1.0f, 0.0f),
    };
  const Vec3 targets[] = {
    Vec3(0.f, 0.f, 0.f),
    Vec3(1234.5f, -456.7f, 8901.2f),
    Vec3(-185432.25f, 4321.5f, 219876.75f),
    Vec3(250000.f, -12000.f, -240000.f),
    };

  for(const Vec3& ldir : dirs) {
    for(const Vec3& target : targets) {
      const Vec3 origin = target + Vec3(-240.f, 130.f, 180.f);
      const auto sun    = VsmSunGrid::build(target, origin, ldir);
      // Sample nearby world points around the target and verify view * P == viewLwc * (P - origin).
      const Vec3 offsets[] = {Vec3(0,0,0), Vec3(45, -18, 92), Vec3(-750, 310, -420), Vec3(3200, 150, 2900)};
      for(const Vec3& off : offsets) {
        const Vec3 pWorld = target + off;
        const Vec3 pLwc   = pWorld - origin;
        const Vec4 a      = apply(sun.view,    Vec4(pWorld.x, pWorld.y, pWorld.z, 1.f));
        const Vec4 b      = apply(sun.viewLwc, Vec4(pLwc.x,   pLwc.y,   pLwc.z,   1.f));
        require(std::abs(a.x - b.x) < 2e-4f && std::abs(a.y - b.y) < 2e-4f && std::abs(a.z - b.z) < 2e-4f,
                "view and viewLwc diverge for world point");
        }
      }
    }
  }

void subPageStillness() {
  const Vec3 ldir(0.38f, 0.72f, -0.58f);
  // Start cleanly inside a mip-0 page (at exact page center of pageOrigin = (0,0) -> target = (0,0,0)).
  const auto base = VsmSunGrid::build(Vec3(0,0,0), Vec3(-120, 60, 80), ldir);
  require(base.pageOrigin.x==0 && base.pageOrigin.y==0, "origin target must snap to page (0,0)");

  // Any target displacement with |dot(axis, d)| < 32 cm and |dot(z, d)| < 100 cm must produce a bit-identical
  // world matrix and pageOrigin (zero shadow swimming while walking within a page).
  const Vec3 nudges[] = {
    Vec3(5.f, -3.f, 7.f),
    Vec3(-14.f, 11.f, -9.f),
    Vec3(18.f, 15.f, -12.f),
    Vec3(-17.f, -16.f, 14.f),
    };
  for(const Vec3& d : nudges) {
    const auto moved = VsmSunGrid::build(d, Vec3(-120, 60, 80) + d, ldir);
    require(moved.pageOrigin.x==base.pageOrigin.x && moved.pageOrigin.y==base.pageOrigin.y,
            "small camera move shifted pageOrigin");
    require(moved.view == base.view, "small camera move changed world VSM matrix");
    }
  }

// A cached page keeps the depth range it was drawn in. Its copy adds the snapped steps between the two ranges.
void depthRangeShift() {
  const Vec3 ldir = Vec3::normalize(Vec3(0.3f, 0.8f, -0.5f));
  const Vec3 eye(31250.f, 480.f, -27400.f), caster = eye + Vec3(300.f, 900.f, -200.f);
  const auto depthOf = [&](const VsmSunGrid::View& v) { return apply(v.view, Vec4(caster.x, caster.y, caster.z, 1.f)).z; };
  const auto drawn = VsmSunGrid::build(eye, eye, ldir);
  for(float up : {-3100.f, -210.f, 0.f, 190.f, 2600.f}) {
    const auto  now   = VsmSunGrid::build(eye + Vec3(0.f, up, 0.f), eye, ldir);
    const int   steps = VsmSunGrid::View::depthStep(drawn.depthAnchor) - VsmSunGrid::View::depthStep(now.depthAnchor);
    require((steps!=0) == (drawn.depthAnchor!=now.depthAnchor), "the step must follow the range");
    require(std::abs(depthOf(drawn) + float(steps)/256.f - depthOf(now)) < 1e-4f, "a shifted depth left its place");
    }
  }

// The day turns the sun a little every frame. The light's space must turn about the camera, not the world's origin.
void sunAnchorKeepsCameraInPlace() {
  const Vec3 eye(31250.f, 480.f, -27400.f), beside = eye + Vec3(600.f, -150.f, 800.f);
  const auto dirAt = [](double a) { return Vec3(float(-std::sin(a)*0.56), 0.8f, float(std::cos(a)*0.56)); };
  VsmSunGrid::Anchor anchor;
  const auto pageOf = [&](const VsmSunGrid::View& v, const Vec3& p) {
    const Vec4 sh = apply(v.view, Vec4(p.x, p.y, p.z, 1.f));
    return Vec2(sh.x*16.f + float(v.pageOrigin.x), sh.y*16.f + float(v.pageOrigin.y)); // in 64 cm pages
    };
  const auto first = VsmSunGrid::build(eye, eye, dirAt(0.4), anchor.follow(eye, dirAt(0.4)));
  const auto plain = VsmSunGrid::build(eye, eye, dirAt(0.4));
  require(first.view==plain.view && first.pageOrigin.x==plain.pageOrigin.x, "the first frame starts from the plain grid");
  VsmSunGrid::View last = first;
  const int frames = 100;
  for(int i=1; i<=frames; ++i) {
    const auto dir = dirAt(0.4 + 1e-5*i);
    last = VsmSunGrid::build(eye, eye, dir, anchor.follow(eye, dir));
    require(last.depthAnchor==first.depthAnchor, "a turning sun must not reset the depth range");
    }
  const auto dist = [](Vec2 a, Vec2 b) { return 64.f*std::hypot(a.x-b.x, a.y-b.y); };
  // 1e-3 rad: at most 1 cm at 10 m. About the world's origin it is tens of centimetres.
  require(dist(pageOf(last,eye), pageOf(first,eye)) < 0.1f, "the camera's point moved on the light's axes");
  require(dist(pageOf(last,beside), pageOf(first,beside)) < 1.2f, "a point near the camera drifted too far");
  const auto still = anchor.follow(eye + Vec3(5000.f,0.f,0.f), dirAt(0.4 + 1e-5*frames));
  const auto again = anchor.follow(eye, dirAt(0.4 + 1e-5*frames));
  require(still.x==again.x && still.y==again.y && still.z==again.z, "the shift changes only when the sun turns");
  const auto jump = anchor.follow(eye, dirAt(1.4));
  require(jump.x==0.0 && jump.y==0.0 && jump.z==0.0, "a jump of the clock starts from the plain grid");
  }

void perMipWorldGridInvariance() {
  const Vec3 ldir(0.42f, 0.68f, -0.60f);
  // Fixed world point near the middle of the tested camera walk.
  const Vec3 worldPt(1437.3f, 215.8f, -982.4f);

  // Reference camera at the world point itself.
  const auto ref    = VsmSunGrid::build(worldPt, worldPt + Vec3(-100, 80, 60), ldir);
  const Vec4 refSh  = apply(ref.view, Vec4(worldPt.x, worldPt.y, worldPt.z, 1.f));

  // Walk camera target across many mip-0 pages (both positive and negative page origins relative to zero).
  for(int step=-40; step<=40; ++step) {
    const Vec3 target = Vec3(float(step) * 37.5f, float(step % 7) * 29.f, float(-step) * 53.25f);
    const auto cur    = VsmSunGrid::build(target, target + Vec3(-150, 90, 120), ldir);
    const Vec4 sh     = apply(cur.view, Vec4(worldPt.x, worldPt.y, worldPt.z, 1.f));

    for(int32_t mip=0; mip<VsmSunGrid::PageMips; ++mip) {
      const Vec2  refPage = vsmSunPagePos({refSh.x, refSh.y}, mip, ref.pageOrigin);
      const Vec2  curPage = vsmSunPagePos({sh.x, sh.y},       mip, cur.pageOrigin);
      const Point refOrig = VsmSunGrid::mipWorldOrigin(mip, ref.pageOrigin);
      const Point curOrig = VsmSunGrid::mipWorldOrigin(mip, cur.pageOrigin);

      // World-space page coordinate = tablePage + mipWorldOrigin - 16 must be completely invariant!
      const float refWorldX = refPage.x + float(refOrig.x - VsmSunGrid::PageTableSize/2);
      const float refWorldY = refPage.y + float(refOrig.y - VsmSunGrid::PageTableSize/2);
      const float curWorldX = curPage.x + float(curOrig.x - VsmSunGrid::PageTableSize/2);
      const float curWorldY = curPage.y + float(curOrig.y - VsmSunGrid::PageTableSize/2);

      require(std::abs(curWorldX - refWorldX) < 1e-4f && std::abs(curWorldY - refWorldY) < 1e-4f,
              "world page coordinate drifted at mip " + std::to_string(mip) + " step " + std::to_string(step));
      }
    }
  }

void mipBiasRangeAndAlignedBounds() {
  // Check exact bias bounds [-0.5, +0.5) and divisibility of (origin - rem) by 2^mip for negative & positive origins.
  const int32_t origins[] = {-100000, -1025, -1024, -17, -2, -1, 0, 1, 2, 15, 16, 17, 1023, 1024, 99999};
  for(int32_t ox : origins) {
    for(int32_t oy : origins) {
      const Point po = {ox, oy};
      for(int32_t mip=0; mip<VsmSunGrid::PageMips; ++mip) {
        const Vec2  bias = VsmSunGrid::mipPageBias(mip, po);
        const Point rem  = VsmSunGrid::mipRemainder(mip, po);
        const Point worg = VsmSunGrid::mipWorldOrigin(mip, po);
        require(bias.x >= -0.5f && bias.x < 0.5f && bias.y >= -0.5f && bias.y < 0.5f,
                "mipPageBias out of [-0.5, 0.5)");
        require((worg.x << mip) + rem.x == ox && (worg.y << mip) + rem.y == oy,
                "mipWorldOrigin*2^mip + rem != pageOrigin");
        }
      }
    }

  // Zero origin produces zero bias (backwards compatible with unit tests using pageOrigin = (0,0)).
  for(int32_t mip=0; mip<VsmSunGrid::PageMips; ++mip) {
    const Vec2 bias = VsmSunGrid::mipPageBias(mip, {0, 0});
    require(bias.x==0.f && bias.y==0.f, "zero pageOrigin must give zero bias");
    }

  // vsmCalcMipIndexAligned must always land strictly inside [0, 32) for every shPos near a mip boundary.
  const Point testOrigins[] = {{0, 0}, {1, -1}, {-3, 5}, {15, -16}, {-1023, 2047}};
  for(const Point& po : testOrigins) {
    for(int32_t m=0; m<14; ++m) {
      const float edge = float(1 << m) * 0.995f;
      const Vec2  pts[] = {
        {edge, 0.f}, {-edge, 0.f}, {0.f, edge}, {0.f, -edge},
        {edge, edge}, {-edge, -edge}, {edge, -edge}, {-edge, edge},
        };
      for(const Vec2& sh : pts) {
        const int32_t mip = vsmCalcMipIndexAligned(sh, 0, po);
        require(mip>=0 && mip<VsmSunGrid::PageMips, "aligned mip out of range");
        const Vec2 p = vsmSunPagePos(sh, mip, po);
        require(p.x>=0.f && p.y>=0.f && p.x<float(VsmSunGrid::PageTableSize) && p.y<float(VsmSunGrid::PageTableSize),
                "aligned page coordinate outside [0, 32) at mip " + std::to_string(mip));
        }
      }
    }
  }
void staticPageCacheContract() {
  // 1. VsmCache::Controller epoch transitions.
  VsmCache::Controller ctrl;
  const Vec3 sun0 = Vec3::normalize(Vec3(0.4f, 0.7f, -0.58f));
  require(ctrl.update(sun0, 0.5f, 1u, false), "first update must initialize and invalidate epoch");
  const uint32_t ep1 = ctrl.epoch();
  require(ep1 == 1u && ctrl.valid(), "initial epoch must be 1");

  // Identical state -> cache hit (no invalidation).
  require(!ctrl.update(sun0, 0.5f, 1u, false), "stationary sun/world must hit cache");
  require(ctrl.epoch() == ep1, "cache hit must preserve epoch");

  // Tiny sun jitter (0.02 deg < 0.05 deg threshold) -> still hits cache.
  const double smallRad = 0.02 * (3.14159265358979323846 / 180.0);
  const Vec3 sunSmall = Vec3::normalize(Vec3(sun0.x * float(std::cos(smallRad)) - sun0.z * float(std::sin(smallRad)),
                                             sun0.y,
                                             sun0.x * float(std::sin(smallRad)) + sun0.z * float(std::cos(smallRad))));
  require(!ctrl.update(sunSmall, 0.5f, 1u, false), "sun delta < 0.05 deg must keep cache warm");

  // Sun angle delta 0.15 deg (> 0.05 deg for mips 0..2, > 0.10 deg for mip 3, < 0.20 deg for mips 4..15):
  // staggered per-mip refresh must invalidate ONLY mips 0..3 without triggering a hard global reset!
  const double bigRad = 0.15 * (3.14159265358979323846 / 180.0);
  const Vec3 sunBig = Vec3::normalize(Vec3(sun0.x * float(std::cos(bigRad)) - sun0.z * float(std::sin(bigRad)),
                                           sun0.y,
                                           sun0.x * float(std::sin(bigRad)) + sun0.z * float(std::cos(bigRad))));
  require(ctrl.update(sunBig, 0.5f, 1u, false), "sun delta > 0.05 deg must invalidate near mips");
  require(ctrl.epoch() == ep1 + 1u, "sun invalidation must increment epoch");
  require(!ctrl.hardReset(), "gradual sun rotation must not trigger hard global cache reset");
  require(ctrl.resetEpoch() == ep1, "gradual sun rotation must preserve resetEpoch for in-place slot reuse");
  require(ctrl.dirtyMipMask() == 0x000Fu, "0.15 deg sun delta must dirty only mips 0..3 (keeping 4..15 warm)");
  require(ctrl.mipEpoch(0u) == ep1 + 1u && ctrl.mipEpoch(3u) == ep1 + 1u && ctrl.mipEpoch(4u) == ep1,
          "mips 0..3 must advance epoch while mips 4..15 stay warm");

  // Cumulative sun rotation >= 0.80 deg (coarsest mip tolerance) -> promotes to hard reset to reclaim inactive slots.
  // 1.5 deg yaw at sun0.y=0.7 yields ~1.07 deg 3D angle (> 0.80 deg).
  const double fullRad = 1.5 * (3.14159265358979323846 / 180.0);
  const Vec3 sunFull = Vec3::normalize(Vec3(sun0.x * float(std::cos(fullRad)) - sun0.z * float(std::sin(fullRad)),
                                            sun0.y,
                                            sun0.x * float(std::sin(fullRad)) + sun0.z * float(std::cos(fullRad))));
  require(ctrl.update(sunFull, 0.5f, 1u, false), "1.5 deg yaw (~1.07 deg 3D) sun delta must invalidate cache");
  require(ctrl.hardReset() && ctrl.dirtyMipMask() == 0xFFFFu && ctrl.resetEpoch() == ctrl.epoch(),
          "coarsest-mip sun threshold must promote to full hard reset to reclaim inactive slots");
  require(!ctrl.update(sunFull, 0.5f, 1u, false), "steady sunFull must hit cache");

  // Depth snap anchor change (camera rose/dropped by a DepthSnapCm step) -> hard global reset across all 16 mips.
  require(ctrl.update(sunFull, 0.502f, 1u, false), "depthTz shift must invalidate cache");
  require(ctrl.hardReset() && ctrl.dirtyMipMask() == 0xFFFFu && ctrl.resetEpoch() == ctrl.epoch(),
          "depthTz shift must trigger hard reset across all 16 mips");
  require(!ctrl.update(sunFull, 0.502f, 1u, false), "same depthTz must hit cache");

  // Late pages wait for their turns: a day of small steps never resets the cache, a jump of the clock does.
  VsmCache::Controller day;
  const auto noon = [](double deg) {
    const double a = deg*(3.14159265358979323846/180.0);
    return Vec3(float(std::sin(a)), float(std::cos(a)), 0.f);
    };
  day.update(noon(0), 0.5f, 1u, false, false, true);
  uint32_t resets = 0;
  for(int i=1; i<=500; ++i)
    resets += day.update(noon(0.01*i), 0.5f, 1u, false, false, true) && day.hardReset() ? 1u : 0u;
  require(resets==0 && day.epoch()>50u, "a gradual day must refresh the mips and never reset them");
  // A page may wait while it is no more than two refreshes of its own mip behind, however often the others refresh.
  VsmCache::Controller lag;
  lag.update(noon(0), 0.5f, 1u, false, false, true);
  std::array<std::array<uint32_t,3>, VsmCache::TableMips> seen;
  seen.fill({lag.epoch(), lag.epoch(), lag.epoch()});
  for(int i=1; i<=900; ++i) {
    if(lag.update(noon(0.01*i), 0.5f, 1u, false, false, true))
      for(uint32_t m=0; m<VsmCache::TableMips; ++m)
        if((lag.dirtyMipMask() & (1u << m))!=0u)
          seen[m] = {lag.mipEpoch(m), seen[m][0], seen[m][1]};
    uint32_t packed[VsmCache::TableMips/4];
    lag.lateLags(packed);
    for(uint32_t m=0; m<VsmCache::TableMips; ++m)
      require(((packed[m/4u] >> (8u*(m%4u))) & 255u)==seen[m][0]-seen[m][2], "a mip must wait by its own refreshes");
    }

  // A streamed object makes the pages late once a round of turns. The burst's last one is never lost.
  uint64_t rev = 1;
  uint32_t rounds = 0;
  for(uint32_t i=0; i<4*VsmCache::LateTurns; ++i) {
    const uint32_t was = day.epoch();
    day.update(noon(5), 0.5f, ++rev, false, false, true);
    require(!day.hardReset(), "a streamed object must not reset a gradual cache");
    rounds += day.epoch()!=was ? 1u : 0u;
    }
  require(rounds>=4 && rounds<=5, "changes within a round of turns must share one refresh");
  const uint32_t last = day.epoch();
  for(uint32_t i=0; i<VsmCache::LateTurns; ++i)
    day.update(noon(5), 0.5f, rev, false, false, true);
  require(day.epoch()==last+1u, "the last change of a burst must reach the pages, once");
  VsmCache::Controller plain;
  plain.update(noon(0), 0.5f, 1u, false);
  require(plain.update(noon(0), 0.5f, 2u, false) && plain.hardReset(), "without the turns a new caster resets");

  require(day.update(noon(7), 0.5f, rev, false, false, true) && day.hardReset(), "a jump of the clock must reset");

  // Static scene revision change (chunk streamed or static object added/removed) -> invalidates.
  require(ctrl.update(sunFull, 0.502f, 2u, false), "staticRev change must invalidate cache");
  require(!ctrl.update(sunFull, 0.502f, 2u, false), "same staticRev must hit cache");

  // Displacement runtime toggle -> invalidates so shadow silhouettes update.
  require(ctrl.update(sunFull, 0.502f, 2u, true), "dispEnabled toggle must invalidate cache");
  require(!ctrl.update(sunFull, 0.502f, 2u, true), "steady dispEnabled must hit cache");

  // Explicit world-change invalidate() -> invalidates on next frame.
  ctrl.invalidate();
  require(ctrl.update(sunFull, 0.502f, 2u, true), "invalidate() must force next-frame rebuild");

  require(ctrl.advance(2u, 5u) && !ctrl.update(sunFull, 0.502f, 5u, true), "bounded additions keep cached pages");
  require(!ctrl.advance(6u, 7u) && ctrl.update(sunFull, 0.502f, 7u, true), "skipped revisions need a full refresh");
  ctrl.invalidate();
  require(!ctrl.advance(7u, 8u), "a new world must not inherit the previous revision");

  // Vertical sun: X and Z are the light axes. World bounds are invariant under camera translation.
  const auto grid = VsmSunGrid::build(Vec3(1056.f, 0.f, -377.f), Vec3(), Vec3(0.f, 1.f, 0.f));
  const double lo[] = {-0.1, -33., -129.}, hi[] = {64., 11., -1.};
  VsmCache::SyncPush push;
  require(push.project(grid.view, grid.pageOrigin, lo, hi) && push.phase==VsmCache::SyncPush::Probe &&
          push.lo16==VsmCache::SyncPush::pack(-2, -4) && push.hi16==VsmCache::SyncPush::pack(2, 0),
          "sun bounds must include both edges and one guard page");
  const double farHi[] = {32767.*VsmSunGrid::Mip0PageCm, 11., -1.};
  require(!push.project(grid.view, grid.pageOrigin, lo, farHi), "packed bounds must not wrap");

  // 2. VsmCache::ToroidalTable hit/miss, camera walk border-only dirty, 0 physical slot leaks, overflow guard.
  VsmCache::ToroidalTable tbl;
  tbl.beginEpoch(1u);

  // Warm 8x8 center window across mips 0..4 (320 pages).
  // Use orig0.x = 15 -> orig1.x = 16 where mipWorldOrigin rounds identically for mips 1..4 (8, 4, 2, 1)
  // so a +1 mip-0 camera step shifts ONLY mip 0!
  uint32_t warmMisses = 0u, warmHits = 0u;
  uint32_t slotMap[5][8][8] = {};
  const Point orig0 = {15, -16};
  for(uint32_t m = 0u; m < 5u; ++m) {
    for(uint32_t y = 0u; y < 8u; ++y) {
      for(uint32_t x = 0u; x < 8u; ++x) {
        const auto r = tbl.access(12u + x, 12u + y, m, orig0);
        require(!r.hit && !r.overflow && r.physSlot < VsmCache::MaxPhysicalPages, "cold page must miss and allocate");
        slotMap[m][y][x] = r.physSlot;
        ++warmMisses;
        }
      }
    }
  require(warmMisses == 320u && tbl.allocatedSlots() == 320u, "cold warm-up must allocate exactly 320 slots");

  // Stationary second frame -> 100% cache hit, 0 dirty pages, exact same physical slots!
  for(uint32_t m = 0u; m < 5u; ++m) {
    for(uint32_t y = 0u; y < 8u; ++y) {
      for(uint32_t x = 0u; x < 8u; ++x) {
        const auto r = tbl.access(12u + x, 12u + y, m, orig0);
        require(r.hit && !r.overflow && r.physSlot == slotMap[m][y][x],
                "stationary second frame must hit exact cached physical slot");
        ++warmHits;
        }
      }
    }
  require(warmHits == 320u && tbl.allocatedSlots() == 320u, "stationary frame must keep 0 new allocations");

  // Walk camera by +1 mip-0 page (orig0.x = 15 -> 16):
  //   mip 0 shifts by 1 page -> 7x8 = 56 hits + 8 border misses!
  //   mips 1..4 stay on identical rounded world origin (8, 4, 2, 1) -> 100% hits!
  const Point orig1 = {16, -16};
  uint32_t stepHits = 0u, stepMisses = 0u;
  for(uint32_t m = 0u; m < 5u; ++m) {
    for(uint32_t y = 0u; y < 8u; ++y) {
      for(uint32_t x = 0u; x < 8u; ++x) {
        const auto r = tbl.access(12u + x, 12u + y, m, orig1);
        require(!r.overflow, "1-page camera walk must not overflow");
        if(r.hit)
          ++stepHits;
        else
          ++stepMisses;
        }
      }
    }
  require(stepMisses == 8u && stepHits == 312u, "1-page camera walk must dirty only 8 mip-0 border pages");

  // Long walk (200 mip-0 pages): toroidal cells wrap every 32 pages and reuse physical slots in-place (0 slot leaks!).
  for(int32_t step = 2; step <= 200; ++step) {
    const Point po = {15 + step, -16};
    for(uint32_t m = 0u; m < 5u; ++m) {
      for(uint32_t y = 0u; y < 8u; ++y) {
        for(uint32_t x = 0u; x < 8u; ++x) {
          const auto r = tbl.access(12u + x, 12u + y, m, po);
          require(!r.overflow && r.physSlot < VsmCache::MaxPhysicalPages, "long walk must reuse slots without overflow");
          }
        }
      }
    }
  // Max unique toroidal cells touched across 5 mips x 8 rows x 32 wrap columns = 5 * 8 * 32 = 1280 slots.
  require(tbl.allocatedSlots() <= 5u * 8u * 32u && !tbl.overflowed(),
          "200-page walk must cap physical slot usage via toroidal in-place reuse");

  // Overflow guard: filling > MaxSunPhysicalPages unique toroidal cells in one epoch reports overflow cleanly.
  tbl.beginEpoch(2u);
  uint32_t allocated = 0u, overflows = 0u;
  for(uint32_t m = 0u; m < 6u; ++m) {
    for(uint32_t y = 0u; y < 32u; ++y) {
      for(uint32_t x = 0u; x < 32u; ++x) {
        const auto r = tbl.access(x, y, m, {0, 0});
        if(r.overflow)
          ++overflows;
        else
          ++allocated;
        }
      }
    }
  require(allocated == VsmCache::MaxSunPhysicalPages &&
          overflows == (6u * 1024u - VsmCache::MaxSunPhysicalPages) && tbl.overflowed(),
          "overflow past 2048 sun physical slots must be guarded cleanly");
  }

void omniPageCacheContract() {
  // 1. OmniController is independent of sun direction / height, invalidating only on staticRev or force.
  VsmCache::OmniController ctrl;
  require(ctrl.update(1u), "first OmniController update must initialize");
  const uint32_t ep1 = ctrl.epoch();
  require(ep1 == 1u && ctrl.valid(), "initial omni epoch must be 1");
  require(!ctrl.update(1u), "same staticRev must keep omni cache warm");
  require(ctrl.update(2u) && ctrl.epoch() == ep1 + 1u, "staticRev bump must invalidate omni cache");
  ctrl.invalidate();
  require(ctrl.update(2u) && ctrl.epoch() == ep1 + 2u, "explicit invalidate must bump omni epoch");

  // 2. Physical tile layout invariant: rows 0..31 belong to sun [0..2047]; rows 32..63 belong to omni [2048..4095],
  //    every omni slot (80x 4x4, 96x 2x2, 384x 1x1) maps strictly inside [2048..4095] with zero overlap.
  std::array<uint8_t, VsmCache::MaxPhysicalPages> tileUsed {};
  uint32_t omniTileCount = 0u;
  for(uint32_t s = 0u; s < VsmCache::OmniTotalSlots; ++s) {
    const uint32_t sz   = VsmCache::omniSlotSize(s);
    const uint32_t base = VsmCache::omniSlotPhysBase(s);
    const uint32_t col  = base % VsmCache::PagePerRow;
    const uint32_t row  = base / VsmCache::PagePerRow;
    require(row >= VsmCache::SunStaticRows && row + sz <= VsmCache::PagePerRow && col + sz <= VsmCache::PagePerRow,
            "omni slot must stay strictly inside staticPageData rows 32..63");
    for(uint32_t dy = 0u; dy < sz; ++dy) {
      for(uint32_t dx = 0u; dx < sz; ++dx) {
        const uint32_t t = (row + dy) * VsmCache::PagePerRow + (col + dx);
        require(t >= VsmCache::MaxSunPhysicalPages && t < VsmCache::MaxPhysicalPages, "omni tile out of bounds");
        require(tileUsed[t] == 0u, "omni cache slots must never overlap");
        tileUsed[t] = 1u;
        ++omniTileCount;
        }
      }
    }
  require(omniTileCount == (VsmCache::MaxPhysicalPages - VsmCache::MaxSunPhysicalPages),
          "omni buckets must pack rows 32..63 completely (2048 tiles)");

  // 3. OmniPoolTable: hit on color flicker, in-place refresh on spatialEpoch bump, resize without leaks,
  //    volatile bypass (epoch == 0), LRU eviction, and overflow fallback.
  VsmCache::OmniPoolTable pool;
  pool.reset(600u);

  // Frame 1 (cold): 3 faces of sizes 1x1, 2x2, 4x4 -> all miss & cache.
  const auto r1 = pool.syncFrame(1u, 1u, {{0u, 1u, 10u}, {6u, 2u, 20u}, {12u, 4u, 30u}});
  require(r1.size() == 3u && !r1[0].hit && r1[0].cached && !r1[1].hit && r1[1].cached && !r1[2].hit && r1[2].cached,
          "cold omni faces must miss and allocate slots");
  require(VsmCache::omniSlotSize(r1[0].slot) == 1u &&
          VsmCache::omniSlotSize(r1[1].slot) == 2u &&
          VsmCache::omniSlotSize(r1[2].slot) == 4u, "allocated slots must match requested face size");

  // Frame 2 (color flicker only -> same spatialEpoch): 100% cache hit, exact same slots.
  const auto r2 = pool.syncFrame(1u, 2u, {{0u, 1u, 10u}, {6u, 2u, 20u}, {12u, 4u, 30u}});
  require(r2[0].hit && r2[0].slot == r1[0].slot &&
          r2[1].hit && r2[1].slot == r1[1].slot &&
          r2[2].hit && r2[2].slot == r1[2].slot,
          "stationary / color-flickering lamps must achieve 100% omni cache hit");

  // Frame 3 (lamp #1 moved -> lightEpoch 20->21): in-place refresh in same slot; lamps #0 and #2 remain hit.
  const auto r3 = pool.syncFrame(1u, 3u, {{0u, 1u, 10u}, {6u, 2u, 21u}, {12u, 4u, 30u}});
  require(r3[0].hit && !r3[1].hit && r3[1].cached && r3[1].slot == r1[1].slot && r3[2].hit,
          "moving one lamp must refresh only that lamp in-place");

  // Frame 4 (camera zoomed closer to lamp #0: 1x1 -> 2x2): old 1x1 slot freed immediately, new 2x2 slot allocated.
  const auto r4 = pool.syncFrame(1u, 4u, {{0u, 2u, 10u}, {6u, 2u, 21u}, {12u, 4u, 30u}});
  require(!r4[0].hit && r4[0].cached && VsmCache::omniSlotSize(r4[0].slot) == 2u &&
          pool.slotMeta(r1[0].slot).faceKey == 0u,
          "resizing face must free old slot in old bucket and allocate in new bucket");
  require(r4[1].hit && r4[2].hit, "unaffected faces must stay cached on sibling resize");

  // Frame 5 (volatile/moving lamp with lightEpoch == 0): uncached bypass, does not disturb cached faces.
  const auto r5 = pool.syncFrame(1u, 5u, {{18u, 4u, 0u}, {12u, 4u, 30u}});
  require(!r5[0].cached && !r5[0].hit && r5[1].hit && r5[1].slot == r1[2].slot,
          "volatile lamp (epoch=0) must bypass static omni pool cleanly");

  // Frame 7 (bucket overflow: 88 live 4x4 faces in one frame > 80 slots; age >= 2 from frame 5): 80 cached + 8 safe uncached fallbacks.
  std::vector<std::array<uint32_t, 3>> flood;
  for(uint32_t i = 0u; i < VsmCache::OmniSlots4 + 8u; ++i)
    flood.push_back({100u + i, 4u, 1u});
  const auto r7 = pool.syncFrame(1u, 7u, flood);
  uint32_t cachedCnt = 0u, uncachedCnt = 0u;
  for(const auto& x : r7) {
    if(x.cached)
      ++cachedCnt;
    else
      ++uncachedCnt;
    }
  require(cachedCnt == VsmCache::OmniSlots4 && uncachedCnt == 8u,
          "4x4 bucket overflow must cache OmniSlots4 faces and fall back cleanly on the excess 8");

  // Frame 9 (LRU eviction with age >= 2 anti-thrash guard: keep first 40 from frame 7 + 40 new -> kept hit, new evict unused).
  std::vector<std::array<uint32_t, 3>> nextWave;
  const uint32_t half4 = VsmCache::OmniSlots4 / 2u;
  for(uint32_t i = 0u; i < half4; ++i)
    nextWave.push_back({100u + i, 4u, 1u});
  for(uint32_t i = 0u; i < half4; ++i)
    nextWave.push_back({300u + i, 4u, 1u});
  const auto r9 = pool.syncFrame(1u, 9u, nextWave);
  for(uint32_t i = 0u; i < half4; ++i)
    require(r9[i].hit && r9[i].cached, "surviving live faces must hit during partial LRU wave");
  for(uint32_t i = half4; i < VsmCache::OmniSlots4; ++i)
    require(!r9[i].hit && r9[i].cached, "new faces must evict unused slots without touching live faces");
  }

void vsmEmptySkipContract() {
  bool out = false;
  require(VsmCache::parseSwitch("1", out) && out &&
          VsmCache::parseSwitch("on", out) && out &&
          VsmCache::parseSwitch("true", out) && out &&
          VsmCache::parseSwitch("yes", out) && out,
          "VsmCache::parseSwitch must accept true values");
  require(VsmCache::parseSwitch("0", out) && !out &&
          VsmCache::parseSwitch("off", out) && !out &&
          VsmCache::parseSwitch("false", out) && !out &&
          VsmCache::parseSwitch("no", out) && !out,
          "VsmCache::parseSwitch must accept false values");
  out = true;
  require(!VsmCache::parseSwitch("", out) && out &&
          !VsmCache::parseSwitch("2", out) && out &&
          !VsmCache::parseSwitch("auto", out) && out,
          "VsmCache::parseSwitch must reject invalid strings without mutating out");

  VsmCache::setEmptySkipOverride(std::nullopt);
  require(!VsmCache::emptySkipOverride().has_value(), "emptySkipOverride must clear to nullopt");

  const std::array<const char*, 5> envCases = {nullptr, "", "0", "1", "invalid"};
  const std::array<std::optional<bool>, 3> ovCases = {std::nullopt, false, true};
  for(bool iniVal : {false, true}) {
    for(const char* envVal : envCases) {
      const bool expectedNoOv =
        (envVal != nullptr && std::string_view(envVal) == "0") ? false :
        (envVal != nullptr && std::string_view(envVal) == "1") ? true : iniVal;
      for(const auto& ov : ovCases) {
        VsmCache::setEmptySkipOverride(ov);
        const bool got = VsmCache::resolveEmptySkip(iniVal, envVal);
        const bool expected = ov.has_value() ? *ov : expectedNoOv;
        require(got == expected, "VsmCache::resolveEmptySkip must enforce override > env > ini precedence");
        }
      }
    }

  VsmCache::setEmptySkipOverride(std::nullopt);
  require(VsmCache::isEmptySkipEnabled(true) && !VsmCache::isEmptySkipEnabled(false),
          "VsmCache::isEmptySkipEnabled must forward settingsValue when override is nullopt");
  VsmCache::setEmptySkipOverride(false);
  require(!VsmCache::isEmptySkipEnabled(true), "emptySkipOverride(false) must override settingsValue=true");
  VsmCache::setEmptySkipOverride(true);
  require(VsmCache::isEmptySkipEnabled(false), "emptySkipOverride(true) must override settingsValue=false");
  VsmCache::setEmptySkipOverride(std::nullopt);

  bool fromEnv = true;
  ::unsetenv("JIVAT_VSM_EMPTY_SKIP");
  require(VsmCache::envOrIniEmptySkip(fromEnv) && !fromEnv,
          "VsmCache::envOrIniEmptySkip default must be true without env");
  ::setenv("JIVAT_VSM_EMPTY_SKIP", "0", 1);
  require(!VsmCache::envOrIniEmptySkip(fromEnv) && fromEnv,
          "JIVAT_VSM_EMPTY_SKIP=0 must override default");
  ::setenv("JIVAT_VSM_EMPTY_SKIP", "1", 1);
  require(VsmCache::envOrIniEmptySkip(fromEnv) && fromEnv,
          "JIVAT_VSM_EMPTY_SKIP=1 must enable");
  ::setenv("JIVAT_VSM_EMPTY_SKIP", "invalid", 1);
  require(VsmCache::envOrIniEmptySkip(fromEnv) && !fromEnv,
          "invalid JIVAT_VSM_EMPTY_SKIP must fall back to default/ini");
  ::unsetenv("JIVAT_VSM_EMPTY_SKIP");

  require(VsmCache::CacheDrawWords == 28u &&
          VsmCache::CacheDrawVisIndOffset == 16u &&
          VsmCache::CacheDrawCullIndOffset == 64u &&
          VsmCache::CacheDrawPagedIndOffset == 80u &&
          VsmCache::CacheDrawPack0IndOffset == 96u,
          "VsmCache indirect byte offsets must match vsm_omni_cache_sync.comp layout");

  const auto eq4 = [](const uint32_t (&a)[4], std::array<uint32_t, 4> b) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
    };

  const auto emptyLayout = VsmCache::computeDirtyIndirect(false, 12u, 17u, 2048u, 33u);
  require(eq4(emptyLayout.vis,   {0u, 1u, 1u, 0u}) &&
          eq4(emptyLayout.cull,  {0u, 1u, 1u, 0u}) &&
          eq4(emptyLayout.paged, {0u, 1u, 1u, 0u}) &&
          eq4(emptyLayout.pack0, {0u, 1u, 1u, 0u}),
          "computeDirtyIndirect(hasDirty=false) must zero all X group counts with Y=1,Z=1");

  const auto dirtyLayout = VsmCache::computeDirtyIndirect(true, 12u, 17u, 2048u, 33u);
  require(eq4(dirtyLayout.vis,   {12u, 17u, 1u, 0u}) &&
          eq4(dirtyLayout.cull,  {2048u, 1u, 1u, 0u}) &&
          eq4(dirtyLayout.paged, {33u, 1u, 1u, 0u}) &&
          eq4(dirtyLayout.pack0, {1u, 1u, 1u, 0u}),
          "computeDirtyIndirect(hasDirty=true) must preserve exact group counts");

  const auto multiChunkFallback = VsmCache::computeDirtyIndirect(true, 5u, 17u, 2048u, 0u);
  require(eq4(multiChunkFallback.vis,   {5u, 17u, 1u, 0u}) &&
          eq4(multiChunkFallback.cull,  {2048u, 1u, 1u, 0u}) &&
          eq4(multiChunkFallback.paged, {0u, 1u, 1u, 0u}) &&
          eq4(multiChunkFallback.pack0, {1u, 1u, 1u, 0u}),
          "computeDirtyIndirect(hasDirty=true, pagedGroupsX=0) must support multi-chunk paged fallback");
  }
}

int main() {
  try {
    lwcParityAndLargeCoords();
    subPageStillness();
    depthRangeShift();
    sunAnchorKeepsCameraInPlace();
  perMipWorldGridInvariance();
    mipBiasRangeAndAlignedBounds();
    staticPageCacheContract();
    omniPageCacheContract();
    vsmEmptySkipContract();
    std::cout << "{\"test\":\"vsm_grid\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "vsm grid test failed: " << e.what() << "\n";
    return 1;
    }
  }
