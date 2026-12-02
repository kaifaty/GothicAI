#include "waterfalls.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "asset/worldmesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "resources.h"

namespace {

bool containsIcase(std::string_view haystack, std::string_view needle) {
  if(needle.empty() || haystack.size() < needle.size())
    return false;
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool ok = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      const unsigned char a = static_cast<unsigned char>(haystack[i + j]);
      const unsigned char b = static_cast<unsigned char>(needle[j]);
      if(std::toupper(a) != std::toupper(b)) {
        ok = false;
        break;
        }
      }
    if(ok)
      return true;
    }
  return false;
  }

float detHash(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return float(x & 0x00FFFFFFu) * (1.f / 16777216.f);
  }

} // namespace

namespace Waterfalls {

Kind classify(std::string_view matName, std::string_view texName) {
  if(containsIcase(matName, "COLLISION"))
    return Kind::None;
  if(containsIcase(texName, "HITSURFACE") || containsIcase(matName, "HITSURFACE"))
    return Kind::HitSurface;
  if(containsIcase(texName, "WFALL_STONE") || containsIcase(matName, "WFALL_STONE") ||
     containsIcase(texName, "WATERFALL_STONE") || containsIcase(matName, "WATERFALL_STONE"))
    return Kind::StoneSplash;
  if(containsIcase(texName, "OWODWFALL") || containsIcase(texName, "WFALL2SEA"))
    return Kind::Body;
  return Kind::None;
  }

bool parseSwitch(std::string_view s, bool& out) {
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

int envOverride() {
  const char* env = std::getenv("OPENGOTHIC_WATERFALLS");
  if(env==nullptr || env[0]=='\0')
    return -1;
  bool on = true;
  if(parseSwitch(env, on))
    return on ? 1 : 0;
  return -1;
  }

bool resolveEnabled(bool iniSetting, int benchOverride) {
  if(benchOverride>=0)
    return benchOverride!=0;
  const int env = envOverride();
  if(env>=0)
    return env!=0;
  return iniSetting;
  }

} // namespace Waterfalls

WaterfallSystem::~WaterfallSystem() = default;

uint64_t WaterfallSystem::chunkKey(ChunkId id) {
  return (uint64_t(uint32_t(id.x)) << 32u) | uint64_t(uint32_t(id.z));
  }

std::vector<Waterfalls::Basin> WaterfallSystem::buildBasins(const std::vector<Waterfalls::TriSample>& samples) {
  using namespace Waterfalls;
  std::vector<Basin> out;
  if(samples.empty())
    return out;

  // Spatial clustering in XZ (merge threshold 3.8 m so twin streams separated by a rock pillar
  // each get their own centered plunge-pool foam & airy mist emitter).
  constexpr float MergeDistSq = 380.f * 380.f;
  std::vector<int> clusterId(samples.size(), -1);
  int numClusters = 0;

  for(size_t i = 0; i < samples.size(); ++i) {
    if(clusterId[i] >= 0)
      continue;
    const int cid = numClusters++;
    std::vector<size_t> queue = {i};
    clusterId[i] = cid;
    for(size_t qi = 0; qi < queue.size(); ++qi) {
      const auto& a = samples[queue[qi]].center;
      for(size_t j = 0; j < samples.size(); ++j) {
        if(clusterId[j] >= 0)
          continue;
        const auto& b = samples[j].center;
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        if(dx * dx + dz * dz <= MergeDistSq) {
          clusterId[j] = cid;
          queue.push_back(j);
          }
        }
      }
    }

  for(int cid = 0; cid < numClusters; ++cid) {
    float minY =  std::numeric_limits<float>::infinity();
    float maxY = -std::numeric_limits<float>::infinity();
    double hitSumX = 0.0, hitSumZ = 0.0, hitWeight = 0.0;
    double allSumX = 0.0, allSumZ = 0.0, allWeight = 0.0;
    double topSumX = 0.0, topSumZ = 0.0, topWeight = 0.0;
    double nrmX = 0.0, nrmZ = 0.0;

    for(size_t i = 0; i < samples.size(); ++i) {
      if(clusterId[i] != cid)
        continue;
      const auto& s = samples[i];
      minY = std::min(minY, s.minY);
      maxY = std::max(maxY, s.maxY);
      const double w = std::max(double(s.area), 1.0);
      allSumX   += double(s.center.x) * w;
      allSumZ   += double(s.center.z) * w;
      allWeight += w;
      if(s.kind == Kind::HitSurface) {
        hitSumX   += double(s.center.x) * w;
        hitSumZ   += double(s.center.z) * w;
        hitWeight += w;
        }
      // Accumulate outward horizontal normal from Body faces only (HitSurface is a closed collar;
      // Gothic front faces are clockwise so -normal points outward toward the plunge pool).
      if(s.kind == Kind::Body) {
        const float horizLen = std::hypot(s.normal.x, s.normal.z);
        if(horizLen > 0.25f) {
          nrmX += double(-s.normal.x / horizLen) * w;
          nrmZ += double(-s.normal.z / horizLen) * w;
          }
        }
      }

    if(allWeight <= 0.0 || !std::isfinite(minY) || !std::isfinite(maxY))
      continue;

    // Collect top-quarter centroid for sloped falls.
    const float topThresh = minY + (maxY - minY) * 0.72f;
    for(size_t i = 0; i < samples.size(); ++i) {
      if(clusterId[i] != cid)
        continue;
      const auto& s = samples[i];
      if(s.center.y >= topThresh) {
        const double w = std::max(double(s.area), 1.0);
        topSumX   += double(s.center.x) * w;
        topSumZ   += double(s.center.z) * w;
        topWeight += w;
        }
      }

    const float bx = float((hitWeight > 0.0) ? (hitSumX / hitWeight) : (allSumX / allWeight));
    const float bz = float((hitWeight > 0.0) ? (hitSumZ / hitWeight) : (allSumZ / allWeight));
    const float tx = float((topWeight > 0.0) ? (topSumX / topWeight) : bx);
    const float tz = float((topWeight > 0.0) ? (topSumZ / topWeight) : bz);

    // Outward flow direction: prefer physical top->base horizontal vector when sloped, else negated CW body normal.
    float ox = bx - tx;
    float oz = bz - tz;
    float olen = std::hypot(ox, oz);
    if(olen < 40.f) {
      ox   = float(nrmX);
      oz   = float(nrmZ);
      olen = std::hypot(ox, oz);
      }
    if(olen > 1e-3f) {
      ox /= olen;
      oz /= olen;
      } else {
      ox = 0.f;
      oz = 1.f;
      }

    // Measure full lateral half-width perpendicular to outward normal across the entire waterfall cluster.
    const float tanX = -oz;
    const float tanZ =  ox;
    float minLat =  std::numeric_limits<float>::infinity();
    float maxLat = -std::numeric_limits<float>::infinity();
    for(size_t i = 0; i < samples.size(); ++i) {
      if(clusterId[i] != cid)
        continue;
      const auto& s = samples[i];
      const float lat = (s.center.x - bx) * tanX + (s.center.z - bz) * tanZ;
      minLat = std::min(minLat, lat);
      maxLat = std::max(maxLat, lat);
      }

    Basin b;
    b.baseCenter  = {bx, minY, bz};
    b.topCenter   = {tx, std::max(maxY, minY + 150.f), tz};
    b.outDir      = {ox, 0.f, oz};
    b.heightCm    = std::max(maxY - minY, 150.f);
    b.halfWidthCm = (std::isfinite(minLat) && std::isfinite(maxLat))
                        ? std::clamp((maxLat - minLat) * 0.5f + 120.f, 160.f, 1100.f)
                        : 240.f;
    out.push_back(b);
    }

  return out;
  }

Waterfalls::SprayCapsule WaterfallSystem::nearestSprayCapsule(const std::vector<Waterfalls::Basin>& basins,
                                                              const Tempest::Vec3& camPos) {
  Waterfalls::SprayCapsule cap;
  float bestD2 = SprayDistCm * SprayDistCm;
  const Waterfalls::Basin* best = nullptr;

  for(const auto& b : basins) {
    const Tempest::Vec3 mid = (b.baseCenter + b.topCenter) * 0.5f;
    const float dx = mid.x - camPos.x;
    const float dy = mid.y - camPos.y;
    const float dz = mid.z - camPos.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    if(d2 < bestD2) {
      bestD2 = d2;
      best   = &b;
      }
    }

  if(best == nullptr)
    return cap;

  const float dist = std::sqrt(bestD2);
  const float fade = 1.f - std::clamp((dist - (SprayDistCm * 0.72f)) / (SprayDistCm * 0.28f), 0.f, 1.f);

  // Merge nearby sibling streams (within 18 m, e.g. twin falls on the same cliff) into one wet-rock capsule.
  Tempest::Vec3 sumBase = best->baseCenter;
  Tempest::Vec3 sumTop  = best->topCenter;
  float maxSpread = best->halfWidthCm;
  int   count     = 1;
  for(const auto& b : basins) {
    if(&b == best)
      continue;
    const float dx = b.baseCenter.x - best->baseCenter.x;
    const float dz = b.baseCenter.z - best->baseCenter.z;
    const float d  = std::hypot(dx, dz);
    if(d < 1800.f) {
      sumBase  += b.baseCenter;
      sumTop   += b.topCenter;
      maxSpread = std::max(maxSpread, d * 0.5f + b.halfWidthCm);
      ++count;
      }
    }
  const Tempest::Vec3 avgBase = sumBase * (1.f / float(count));
  const Tempest::Vec3 avgTop  = sumTop  * (1.f / float(count));
  const float rad = std::clamp(maxSpread + 580.f, 700.f, 1450.f);

  cap.bottom[0] = avgBase.x;
  cap.bottom[1] = avgBase.y;
  cap.bottom[2] = avgBase.z;
  cap.bottom[3] = rad;

  cap.top[0]    = avgTop.x;
  cap.top[1]    = avgTop.y;
  cap.top[2]    = avgTop.z;
  cap.top[3]    = fade;
  return cap;
  }

void WaterfallSystem::nearestPlunges(const std::vector<Waterfalls::Basin>& basins, const Tempest::Vec3& camPos,
                                     std::array<Tempest::Vec4, MaxPlunges>& outPlunges,
                                     std::array<Tempest::Vec4, MaxPlunges>& outDirs) {
  outPlunges.fill(Tempest::Vec4{});
  outDirs.fill(Tempest::Vec4{});
  if(basins.empty())
    return;

  struct Entry {
    const Waterfalls::Basin* basin = nullptr;
    float dist2 = 0.f;
    };
  std::vector<Entry> active;
  constexpr float maxD2 = ActiveDistCm * ActiveDistCm;
  for(const auto& b : basins) {
    const float dx = b.baseCenter.x - camPos.x;
    const float dy = b.baseCenter.y - camPos.y;
    const float dz = b.baseCenter.z - camPos.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    if(d2 <= maxD2)
      active.push_back({&b, d2});
    }
  if(active.empty())
    return;

  std::sort(active.begin(), active.end(), [](const Entry& a, const Entry& b) { return a.dist2 < b.dist2; });
  const size_t n = std::min(active.size(), MaxPlunges);
  for(size_t i = 0; i < n; ++i) {
    const auto& b    = *active[i].basin;
    const float dist = std::sqrt(active[i].dist2);
    const float fade = 1.f - std::clamp((dist - (ActiveDistCm * 0.78f)) / (ActiveDistCm * 0.22f), 0.f, 1.f);
    // Impact zone sits slightly forward of the base center along outDir.
    const float fwd  = std::clamp(b.halfWidthCm * 0.25f, 45.f, 130.f);
    const float rad  = std::clamp(b.halfWidthCm * 1.05f + 165.f, 240.f, 520.f);
    const float hSc  = std::clamp(b.heightCm / 1400.f, 0.60f, 1.45f);
    outPlunges[i] = Tempest::Vec4(b.baseCenter.x + b.outDir.x * fwd,
                                  b.baseCenter.y,
                                  b.baseCenter.z + b.outDir.z * fwd,
                                  rad);
    outDirs[i]    = Tempest::Vec4(b.outDir.x, hSc, b.outDir.z, fade);
    }
  }

void WaterfallSystem::buildMistQuads(const std::vector<Waterfalls::Basin>& basins, const Tempest::Vec3& camPos,
                                     std::vector<Waterfalls::MistQuad>& outQuads) {
  outQuads.clear();
  if(basins.empty())
    return;

  // Gather basins within ActiveDistCm, sorted closest-first.
  struct Entry {
    const Waterfalls::Basin* basin = nullptr;
    float dist2 = 0.f;
    };
  std::vector<Entry> active;
  constexpr float maxD2 = ActiveDistCm * ActiveDistCm;
  for(const auto& b : basins) {
    const Tempest::Vec3 mid = (b.baseCenter + b.topCenter) * 0.5f;
    const float dx = mid.x - camPos.x;
    const float dy = mid.y - camPos.y;
    const float dz = mid.z - camPos.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    if(d2 <= maxD2)
      active.push_back({&b, d2});
    }
  if(active.empty())
    return;

  std::sort(active.begin(), active.end(), [](const Entry& a, const Entry& b) { return a.dist2 < b.dist2; });

  for(size_t bi = 0; bi < active.size() && outQuads.size() < MaxQuads; ++bi) {
    const auto& b    = *active[bi].basin;
    const float tanX = -b.outDir.z;
    const float tanZ =  b.outDir.x;
    const float wScale = std::clamp(b.halfWidthCm / 420.f, 0.55f, 1.85f);
    const float hScale = std::clamp(b.heightCm / 1500.f, 0.55f, 1.45f);
    const uint32_t bHash = uint32_t(std::abs(int(b.baseCenter.x))) * 73856093u ^
                           uint32_t(std::abs(int(b.baseCenter.z))) * 19349663u;

    // 1. Horizontal dual-phase flow-advected plunge foam collar (mode 1, zero radial spokes).
    constexpr int RingCount = 2;
    for(int ri = 0; ri < RingCount && outQuads.size() < MaxQuads; ++ri) {
      const float u = (RingCount > 1) ? (float(ri) / float(RingCount - 1) - 0.5f) * 0.65f : 0.f;
      const float lat = u * b.halfWidthCm;
      const float fwd = 65.f + 35.f * detHash(bHash + uint32_t(ri * 17 + 3));
      Waterfalls::MistQuad q;
      q.posRadius[0] = b.baseCenter.x + tanX * lat + b.outDir.x * fwd;
      q.posRadius[1] = b.baseCenter.y + 9.f + float(ri) * 1.4f;
      q.posRadius[2] = b.baseCenter.z + tanZ * lat + b.outDir.z * fwd;
      q.posRadius[3] = std::clamp(b.halfWidthCm * 0.85f + 165.f, 210.f, 430.f);
      q.dirParams[0] = b.outDir.x;
      q.dirParams[1] = 0.f;
      q.dirParams[2] = b.outDir.z;
      q.dirParams[3] = 0.48f + 0.10f * float(ri);
      q.anim[0]      = detHash(bHash + uint32_t(ri * 31 + 11));
      q.anim[1]      = detHash(bHash + uint32_t(ri * 47 + 23)) * 100.f;
      q.anim[2]      = 0.55f;
      q.anim[3]      = 34.f;
      q.mode         = 1u;
      q.pad[0]       = 1.f;
      q.pad[1]       = b.baseCenter.y;
      outQuads.push_back(q);
      }

    // 2. Boiling 3D whitewater plunge cauldron hugging the impact waterline (mode 3).
    // Completely dissolves the hard geometric waterline cut with thick sculptural churning froth.
    const int boilCount = std::clamp(int(std::round(12.f * wScale)), 9, 16);
    for(int ci = 0; ci < boilCount && outQuads.size() < MaxQuads; ++ci) {
      const uint32_t h0 = bHash + uint32_t(ci * 73 + 911);
      const float u     = (float(ci) + 0.5f) / float(boilCount) * 2.f - 1.f;
      const float rLat  = u * (b.halfWidthCm * 0.82f) + (detHash(h0 + 1u) - 0.5f) * 55.f;
      const float rFwd  = 18.f + detHash(h0 + 2u) * 75.f;
      const float rUp   = 12.f + detHash(h0 + 3u) * 35.f;
      const float rad   = (72.f + detHash(h0 + 4u) * 58.f) * std::clamp(wScale * 0.72f + 0.28f, 0.72f, 1.25f);
      const float speed = 0.62f + detHash(h0 + 5u) * 0.34f;

      Waterfalls::MistQuad q;
      q.posRadius[0] = b.baseCenter.x + tanX * rLat + b.outDir.x * rFwd;
      q.posRadius[1] = b.baseCenter.y + rUp;
      q.posRadius[2] = b.baseCenter.z + tanZ * rLat + b.outDir.z * rFwd;
      q.posRadius[3] = rad;
      q.dirParams[0] = b.outDir.x * (55.f + 50.f * detHash(h0 + 6u)) + tanX * (u * 35.f);
      q.dirParams[1] = (95.f + 85.f * detHash(h0 + 7u)) * std::clamp(hScale, 0.75f, 1.25f);
      q.dirParams[2] = b.outDir.z * (55.f + 50.f * detHash(h0 + 6u)) + tanZ * (u * 35.f);
      q.dirParams[3] = speed;
      q.anim[0]      = float(ci) / float(boilCount) + detHash(h0 + 8u) * (0.5f / float(boilCount));
      q.anim[1]      = detHash(h0 + 9u) * 100.f;
      q.anim[2]      = 0.74f + 0.14f * detHash(h0 + 10u);
      q.anim[3]      = 42.f;
      q.mode         = 3u;
      q.pad[0]       = 0.88f; // slightly wider squat boiling froth puffs
      q.pad[1]       = b.baseCenter.y;
      outQuads.push_back(q);
      }

    // 3. Detached falling cascade veils & top crest rollers (mode 4).
    // Hugs the actual water curtain width (excluding the +120 cm rock margin) so veils break straight edges without floating onto dry boulders.
    const float streamHalfW = std::max(b.halfWidthCm - 120.f, 70.f);
    const int veilCount = std::clamp(int(std::round(10.f * wScale)), 8, 14);
    for(int vi = 0; vi < veilCount && outQuads.size() < MaxQuads; ++vi) {
      const uint32_t h0 = bHash + uint32_t(vi * 89 + 1409);
      const bool isCrest = (vi < veilCount / 2);
      const float frac   = isCrest
                             ? ((float(vi) + 0.5f) / float(std::max(veilCount / 2, 1)) * 2.f - 1.f)
                             : ((vi & 1) ? 1.f : -1.f) * (0.45f + 0.42f * detHash(h0 + 1u));
      const float yFrac  = isCrest ? (0.91f + 0.08f * detHash(h0 + 2u))
                                   : (0.42f + 0.44f * detHash(h0 + 2u));
      const Tempest::Vec3 anchor = b.baseCenter * (1.f - yFrac) + b.topCenter * yFrac;
      const float rLat   = frac * (streamHalfW * (isCrest ? 0.72f : 0.78f));
      const float rFwd   = (isCrest ? 10.f : 16.f) + detHash(h0 + 3u) * 28.f;
      const float rad    = (58.f + detHash(h0 + 4u) * 40.f) * std::clamp(wScale * 0.75f + 0.25f, 0.72f, 1.20f);
      const float speed  = (isCrest ? 0.48f : 0.58f) + detHash(h0 + 5u) * 0.22f;

      Waterfalls::MistQuad q;
      q.posRadius[0] = anchor.x + tanX * rLat + b.outDir.x * rFwd;
      q.posRadius[1] = anchor.y + (isCrest ? 12.f : 0.f);
      q.posRadius[2] = anchor.z + tanZ * rLat + b.outDir.z * rFwd;
      q.posRadius[3] = rad;
      q.dirParams[0] = b.outDir.x * (34.f + 30.f * detHash(h0 + 6u)) + tanX * (frac * 10.f);
      q.dirParams[1] = -(145.f + 125.f * detHash(h0 + 7u)); // initial downward plunge speed (cm/s)
      q.dirParams[2] = b.outDir.z * (34.f + 30.f * detHash(h0 + 6u)) + tanZ * (frac * 10.f);
      q.dirParams[3] = speed;
      q.anim[0]      = float(vi) / float(veilCount) + detHash(h0 + 8u) * (0.4f / float(veilCount));
      q.anim[1]      = detHash(h0 + 9u) * 100.f;
      q.anim[2]      = isCrest ? 0.46f : 0.36f;
      q.anim[3]      = 42.f;
      q.mode         = 4u;
      q.pad[0]       = isCrest ? 1.45f : 2.05f;
      q.pad[1]       = b.baseCenter.y;
      outQuads.push_back(q);
      }

    // 4. Energetic ballistic spray & sparkling water droplets arcing off the plunge cauldron (mode 2).
    const int sprayCount = std::clamp(int(std::round(12.f * wScale)), 9, 16);
    for(int si = 0; si < sprayCount && outQuads.size() < MaxQuads; ++si) {
      const uint32_t h0 = bHash + uint32_t(si * 131 + 503);
      const float rLat  = (detHash(h0 + 1u) * 2.f - 1.f) * (b.halfWidthCm * 0.88f);
      const float rFwd  = 20.f + detHash(h0 + 2u) * 90.f;
      const float rUp   = 18.f + detHash(h0 + 3u) * 55.f;
      const float rad   = (75.f + detHash(h0 + 4u) * 65.f) * std::clamp(wScale * 0.75f + 0.25f, 0.75f, 1.20f);
      const float speed = 0.56f + detHash(h0 + 5u) * 0.30f;

      Waterfalls::MistQuad q;
      q.posRadius[0] = b.baseCenter.x + tanX * rLat + b.outDir.x * rFwd;
      q.posRadius[1] = b.baseCenter.y + rUp;
      q.posRadius[2] = b.baseCenter.z + tanZ * rLat + b.outDir.z * rFwd;
      q.posRadius[3] = rad;
      q.dirParams[0] = b.outDir.x * (105.f + 85.f * detHash(h0 + 6u)) + tanX * ((detHash(h0 + 7u) - 0.5f) * 80.f);
      q.dirParams[1] = (185.f + 135.f * detHash(h0 + 8u)) * hScale;
      q.dirParams[2] = b.outDir.z * (105.f + 85.f * detHash(h0 + 6u)) + tanZ * ((detHash(h0 + 7u) - 0.5f) * 80.f);
      q.dirParams[3] = speed;
      q.anim[0]      = float(si) / float(sprayCount) + detHash(h0 + 9u) * (0.5f / float(sprayCount));
      q.anim[1]      = detHash(h0 + 10u) * 100.f;
      q.anim[2]      = 0.38f + 0.14f * detHash(h0 + 11u);
      q.anim[3]      = 55.f;
      q.mode         = 2u;
      q.pad[0]       = 1.15f;
      q.pad[1]       = b.baseCenter.y;
      outQuads.push_back(q);
      }

    // 5. Airy sunlit volumetric mist clouds drifting gently outward & upward across the pool (mode 0).
    const int mistCount = std::clamp(int(std::round(14.f * wScale)), 10, 18);
    for(int mi = 0; mi < mistCount && outQuads.size() < MaxQuads; ++mi) {
      const uint32_t h0 = bHash + uint32_t(mi * 97 + 101);
      const float rLat  = (detHash(h0 + 1u) * 2.f - 1.f) * (b.halfWidthCm * 1.05f);
      const float rFwd  = 50.f + detHash(h0 + 2u) * (220.f * wScale);
      const float rUp   = 30.f + detHash(h0 + 3u) * 110.f;
      const float rad   = (155.f + detHash(h0 + 4u) * 130.f) * std::clamp(wScale * 0.78f + 0.22f, 0.75f, 1.30f);
      const float speed = 0.15f + detHash(h0 + 5u) * 0.09f;

      Waterfalls::MistQuad q;
      q.posRadius[0] = b.baseCenter.x + tanX * rLat + b.outDir.x * rFwd;
      q.posRadius[1] = b.baseCenter.y + rUp;
      q.posRadius[2] = b.baseCenter.z + tanZ * rLat + b.outDir.z * rFwd;
      q.posRadius[3] = rad;
      q.dirParams[0] = b.outDir.x * (58.f + 50.f * detHash(h0 + 6u)) + tanX * ((detHash(h0 + 7u) - 0.5f) * 45.f);
      q.dirParams[1] = (46.f + 52.f * detHash(h0 + 8u)) * hScale;
      q.dirParams[2] = b.outDir.z * (58.f + 50.f * detHash(h0 + 6u)) + tanZ * ((detHash(h0 + 7u) - 0.5f) * 45.f);
      q.dirParams[3] = speed;
      q.anim[0]      = float(mi) / float(mistCount) + detHash(h0 + 9u) * (0.5f / float(mistCount));
      q.anim[1]      = detHash(h0 + 10u) * 100.f;
      q.anim[2]      = 0.20f + 0.09f * detHash(h0 + 11u);
      q.anim[3]      = 130.f;
      q.mode         = 0u;
      q.pad[0]       = 1.f;
      q.pad[1]       = b.baseCenter.y;
      outQuads.push_back(q);
      }
    }
  }

void WaterfallSystem::addChunk(ChunkId id, const asset::WorldMesh& mesh) {
  const auto& p = mesh.polygons;
  std::vector<Waterfalls::Kind> kinds(mesh.materials.size(), Waterfalls::Kind::None);
  bool anyMat = false;
  for(size_t i = 0; i < mesh.materials.size(); ++i) {
    const auto k = Waterfalls::classify(mesh.materials[i].name, mesh.materials[i].texture);
    if(k == Waterfalls::Kind::Body || k == Waterfalls::Kind::HitSurface) {
      kinds[i] = k;
      anyMat   = true;
      }
    }

  std::vector<Waterfalls::TriSample> samples;
  if(anyMat) {
    for(size_t i = 0; i < p.material_indices.size(); ++i) {
      const uint32_t m = p.material_indices[i];
      if(m >= kinds.size() || kinds[m] == Waterfalls::Kind::None)
        continue;
      if(i < p.flags.size()) {
        const auto& f = p.flags[i];
        if(f.is_portal!=0 || f.is_sector!=0 || f.is_lod!=0 || f.is_ghost_occluder!=0)
          continue;
        }
      const auto& v0 = mesh.vertices[p.vertex_indices[i * 3u + 0u]];
      const auto& v1 = mesh.vertices[p.vertex_indices[i * 3u + 1u]];
      const auto& v2 = mesh.vertices[p.vertex_indices[i * 3u + 2u]];
      const Tempest::Vec3 a(v0.x, v0.y, v0.z);
      const Tempest::Vec3 b(v1.x, v1.y, v1.z);
      const Tempest::Vec3 c(v2.x, v2.y, v2.z);
      const Tempest::Vec3 n = Tempest::Vec3::crossProduct(b - a, c - a);
      const float len = n.length();
      if(len < 1e-3f)
        continue;

      Waterfalls::TriSample ts;
      ts.center = (a + b + c) * (1.f / 3.f);
      ts.normal = n * (1.f / len);
      ts.minY   = std::min({a.y, b.y, c.y});
      ts.maxY   = std::max({a.y, b.y, c.y});
      ts.area   = len * 0.5f;
      ts.kind   = kinds[m];
      samples.push_back(ts);
      }
    }

  std::lock_guard<std::mutex> guard(sync);
  const uint64_t k = chunkKey(id);
  if(samples.empty()) {
    if(chunkSamples.erase(k) > 0)
      ++dataEpoch;
    } else {
    chunkSamples[k] = std::move(samples);
    ++dataEpoch;
    }
  }

void WaterfallSystem::dropChunk(ChunkId id) {
  std::lock_guard<std::mutex> guard(sync);
  if(chunkSamples.erase(chunkKey(id)) > 0)
    ++dataEpoch;
  }

void WaterfallSystem::addPackedMesh(const PackedMesh& mesh) {
  std::vector<Waterfalls::TriSample> samples;
  for(const auto& sm : mesh.subMeshes) {
    const auto k = Waterfalls::classify(sm.material.name, sm.material.texture);
    if(k != Waterfalls::Kind::Body && k != Waterfalls::Kind::HitSurface)
      continue;
    const size_t begin = sm.iboOffset;
    const size_t end   = std::min(begin + sm.iboLength, mesh.indices.size());
    for(size_t i = begin; i + 2u < end; i += 3u) {
      const uint32_t i0 = mesh.indices[i + 0u];
      const uint32_t i1 = mesh.indices[i + 1u];
      const uint32_t i2 = mesh.indices[i + 2u];
      if(i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size())
        continue;
      const auto& v0 = mesh.vertices[i0];
      const auto& v1 = mesh.vertices[i1];
      const auto& v2 = mesh.vertices[i2];
      const Tempest::Vec3 a(v0.pos[0], v0.pos[1], v0.pos[2]);
      const Tempest::Vec3 b(v1.pos[0], v1.pos[1], v1.pos[2]);
      const Tempest::Vec3 c(v2.pos[0], v2.pos[1], v2.pos[2]);
      const Tempest::Vec3 n = Tempest::Vec3::crossProduct(b - a, c - a);
      const float len = n.length();
      if(len < 1e-3f)
        continue;

      Waterfalls::TriSample ts;
      ts.center = (a + b + c) * (1.f / 3.f);
      ts.normal = n * (1.f / len);
      ts.minY   = std::min({a.y, b.y, c.y});
      ts.maxY   = std::max({a.y, b.y, c.y});
      ts.area   = len * 0.5f;
      ts.kind   = k;
      samples.push_back(ts);
      }
    }

  if(samples.empty())
    return;
  std::lock_guard<std::mutex> guard(sync);
  staticSamples.insert(staticSamples.end(), samples.begin(), samples.end());
  ++dataEpoch;
  }

void WaterfallSystem::clear() {
  std::lock_guard<std::mutex> guard(sync);
  chunkSamples.clear();
  staticSamples.clear();
  ++dataEpoch;
  }

void WaterfallSystem::rebuildBasinsIfNeeded() {
  uint64_t epoch = 0;
  std::vector<Waterfalls::TriSample> all;
  {
    std::lock_guard<std::mutex> guard(sync);
    epoch = dataEpoch;
    if(epoch == builtEpoch)
      return;
    all = staticSamples;
    for(const auto& kv : chunkSamples)
      all.insert(all.end(), kv.second.begin(), kv.second.end());
  }
  basins     = buildBasins(all);
  builtEpoch = epoch;
  uploadedKey.fill(0u);
  }

void WaterfallSystem::update(uint8_t fId, const Tempest::Vec3& camPos, bool enabled) {
  curSlot = uint8_t(fId % MaxFrames);
  if(!enabled) {
    curQuadCount = 0u;
    curSpray     = Waterfalls::SprayCapsule{};
    curPlunges.fill(Tempest::Vec4{});
    curPlungeDirs.fill(Tempest::Vec4{});
    return;
    }

  rebuildBasinsIfNeeded();
  if(basins.empty()) {
    curQuadCount = 0u;
    curSpray     = Waterfalls::SprayCapsule{};
    curPlunges.fill(Tempest::Vec4{});
    curPlungeDirs.fill(Tempest::Vec4{});
    return;
    }

  curSpray = nearestSprayCapsule(basins, camPos);
  nearestPlunges(basins, camPos, curPlunges, curPlungeDirs);
  buildMistQuads(basins, camPos, quadsCpu);
  curQuadCount = uint32_t(quadsCpu.size());
  if(curQuadCount == 0u)
    return;

  // Upload mist emitter buffer only when the active set changes (typically once per chunk/basin entry).
  uint64_t key = (builtEpoch + 1u) * 1099511628211ull ^ uint64_t(curQuadCount);
  if(!quadsCpu.empty())
    key ^= uint64_t(std::abs(int(quadsCpu[0].posRadius[0]))) * 2654435761ull;
  if(mistSsbo[curSlot].isEmpty()) {
    mistSsbo[curSlot] = Resources::device().ssbo(Tempest::Uninitialized, MaxQuads * sizeof(Waterfalls::MistQuad));
    uploadedKey[curSlot] = 0u;
    }
  if(uploadedKey[curSlot] != key) {
    mistSsbo[curSlot].update(quadsCpu.data(), 0, curQuadCount * sizeof(Waterfalls::MistQuad));
    uploadedKey[curSlot] = key;
    }
  }
