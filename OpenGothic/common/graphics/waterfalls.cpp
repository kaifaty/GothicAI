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

int flipbookEnvOverride() {
  const char* env = std::getenv("OPENGOTHIC_WATERFALL_FLIPBOOK");
  if(env==nullptr || env[0]=='\0')
    return -1;
  bool on = true;
  if(parseSwitch(env, on))
    return on ? 1 : 0;
  return -1;
  }

bool resolveFlipbookEnabled(bool iniSetting, int benchOverride) {
  if(benchOverride>=0)
    return benchOverride!=0;
  const int env = flipbookEnvOverride();
  if(env>=0)
    return env!=0;
  return iniSetting;
  }

float evalSixWay(const Tempest::Vec3& dirLocal, const Tempest::Vec3& pos3, const Tempest::Vec3& neg3) {
  const float wxP = std::max( dirLocal.x, 0.f);
  const float wxN = std::max(-dirLocal.x, 0.f);
  const float wyP = std::max( dirLocal.y, 0.f);
  const float wyN = std::max(-dirLocal.y, 0.f);
  const float wzP = std::max( dirLocal.z, 0.f);
  const float wzN = std::max(-dirLocal.z, 0.f);
  const float sum = wxP + wxN + wyP + wyN + wzP + wzN;
  const float inv = (sum > 1e-5f) ? (1.f / sum) : 0.f;
  return (wxP * pos3.x + wxN * neg3.x +
          wyP * pos3.y + wyN * neg3.y +
          wzP * pos3.z + wzN * neg3.z) * inv;
  }

Tempest::Vec2 flipbookCellUv(uint32_t frameIdx, uint32_t cols, uint32_t rows,
                             float u, float v, uint32_t cellPx) {
  const uint32_t cCnt = std::max(cols, 1u);
  const uint32_t rCnt = std::max(rows, 1u);
  const uint32_t idx  = frameIdx % (cCnt * rCnt);
  const uint32_t col  = idx % cCnt;
  const uint32_t row  = idx / cCnt;
  const float    eps  = (cellPx >= 4u) ? (0.5f / float(cellPx)) : 0.f;
  const float    cu   = std::clamp(u, eps, 1.f - eps);
  const float    cv   = std::clamp(v, eps, 1.f - eps);
  return Tempest::Vec2((float(col) + cu) / float(cCnt),
                       (float(row) + cv) / float(rCnt));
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

    // Sub-cluster strictly mid-fall Kind::Body triangles (2.0 m XZ threshold) so twin streams separated by a rock
    // pillar (like Xardas!) each get their own exact Chute even if top-lip or HitSurface triangles bridge across.
    std::vector<size_t> bodyIdx;
    const float midLoY = minY + b.heightCm * 0.12f;
    const float midHiY = minY + b.heightCm * 0.84f;
    for(size_t i = 0; i < samples.size(); ++i) {
      if(clusterId[i] == cid && samples[i].kind == Kind::Body &&
         samples[i].center.y >= midLoY && samples[i].center.y <= midHiY)
        bodyIdx.push_back(i);
      }
    if(bodyIdx.empty()) {
      for(size_t i = 0; i < samples.size(); ++i) {
        if(clusterId[i] == cid && samples[i].kind == Kind::Body)
          bodyIdx.push_back(i);
        }
      }
    if(!bodyIdx.empty()) {
      constexpr float ChuteMergeSq = 195.f * 195.f;
      std::vector<int> chuteId(bodyIdx.size(), -1);
      int numChutes = 0;
      for(size_t a = 0; a < bodyIdx.size(); ++a) {
        if(chuteId[a] >= 0)
          continue;
        const int ch = numChutes++;
        std::vector<size_t> q = {a};
        chuteId[a] = ch;
        for(size_t qi = 0; qi < q.size(); ++qi) {
          const auto& pa = samples[bodyIdx[q[qi]]].center;
          for(size_t c = 0; c < bodyIdx.size(); ++c) {
            if(chuteId[c] >= 0)
              continue;
            const auto& pc = samples[bodyIdx[c]].center;
            const float dx = pa.x - pc.x;
            const float dz = pa.z - pc.z;
            if(dx * dx + dz * dz <= ChuteMergeSq) {
              chuteId[c] = ch;
              q.push_back(c);
              }
            }
          }
        }

      for(int ch = 0; ch < numChutes; ++ch) {
        float cMinY =  std::numeric_limits<float>::infinity();
        float cMaxY = -std::numeric_limits<float>::infinity();
        double cAllX = 0.0, cAllZ = 0.0, cAllW = 0.0;
        double cNrmX = 0.0, cNrmZ = 0.0;
        for(size_t a = 0; a < bodyIdx.size(); ++a) {
          if(chuteId[a] != ch)
            continue;
          const auto& s = samples[bodyIdx[a]];
          cMinY = std::min(cMinY, s.minY);
          cMaxY = std::max(cMaxY, s.maxY);
          const double w = std::max(double(s.area), 1.0);
          cAllX += double(s.center.x) * w;
          cAllZ += double(s.center.z) * w;
          cAllW += w;
          const float hL = std::hypot(s.normal.x, s.normal.z);
          if(hL > 0.25f) {
            cNrmX += double(-s.normal.x / hL) * w;
            cNrmZ += double(-s.normal.z / hL) * w;
            }
          }
        if(cAllW <= 0.0 || !std::isfinite(cMinY) || !std::isfinite(cMaxY))
          continue;

        const float cSpanY  = std::max(cMaxY - cMinY, 150.f);
        const float cTopTh  = cMinY + cSpanY * 0.68f;
        const float cBotTh  = cMinY + cSpanY * 0.32f;
        double ctX = 0.0, ctZ = 0.0, ctW = 0.0;
        double cbX = 0.0, cbZ = 0.0, cbW = 0.0;
        for(size_t a = 0; a < bodyIdx.size(); ++a) {
          if(chuteId[a] != ch)
            continue;
          const auto& s = samples[bodyIdx[a]];
          const double w = std::max(double(s.area), 1.0);
          if(s.center.y >= cTopTh) {
            ctX += double(s.center.x) * w;
            ctZ += double(s.center.z) * w;
            ctW += w;
            }
          if(s.center.y <= cBotTh) {
            cbX += double(s.center.x) * w;
            cbZ += double(s.center.z) * w;
            cbW += w;
            }
          }
        const float cTx = float((ctW > 0.0) ? (ctX / ctW) : (cAllX / cAllW));
        const float cTz = float((ctW > 0.0) ? (ctZ / ctW) : (cAllZ / cAllW));
        const float cBx = float((cbW > 0.0) ? (cbX / cbW) : (cAllX / cAllW));
        const float cBz = float((cbW > 0.0) ? (cbZ / cbW) : (cAllZ / cAllW));

        // Reference outward vector: negated CW Body normal (fallback: basin outDir).
        float refOx = float(cNrmX);
        float refOz = float(cNrmZ);
        float refOl = std::hypot(refOx, refOz);
        if(refOl > 1e-3f) {
          refOx /= refOl;
          refOz /= refOl;
          } else {
          refOx = b.outDir.x;
          refOz = b.outDir.z;
          }

        // Principal horizontal axis (2D covariance eigenvector of top-half vertex corners) guarantees
        // exact cross-stream tangent & outward direction even on curved half-cylinders or flat 2-tri ribbons!
        const float midX = 0.5f * (cTx + cBx);
        const float midZ = 0.5f * (cTz + cBz);
        double covXX = 0.0, covXZ = 0.0, covZZ = 0.0;
        auto addPt = [&](float px, float pz, double w) {
          const double dx = double(px - midX);
          const double dz = double(pz - midZ);
          covXX += dx * dx * w;
          covXZ += dx * dz * w;
          covZZ += dz * dz * w;
          };
        for(size_t a = 0; a < bodyIdx.size(); ++a) {
          if(chuteId[a] != ch)
            continue;
          const auto& s = samples[bodyIdx[a]];
          const double w = std::max(double(s.area), 1.0);
          if(s.maxX > s.minX || s.maxZ > s.minZ) {
            addPt(s.minX, s.minZ, w * 0.25);
            addPt(s.maxX, s.minZ, w * 0.25);
            addPt(s.minX, s.maxZ, w * 0.25);
            addPt(s.maxX, s.maxZ, w * 0.25);
            } else {
            addPt(s.center.x, s.center.z, w);
            }
          }

        float cOx = refOx;
        float cOz = refOz;
        const double trace = covXX + covZZ;
        const double diff  = covXX - covZZ;
        const double disc  = std::sqrt(diff * diff + 4.0 * covXZ * covXZ);
        // Only override outward normal with PCA minor axis when footprint is clearly elongated (>1.4x aspect).
        if(trace > 1.0 && (trace + disc) > 1.4 * std::max(trace - disc, 1.0)) {
          const double lamMax = 0.5 * (trace + disc);
          double txV = covXZ;
          double tzV = lamMax - covXX;
          if(std::hypot(txV, tzV) < 1e-6) {
            txV = lamMax - covZZ;
            tzV = covXZ;
            }
          const double tLen = std::hypot(txV, tzV);
          if(tLen > 1e-6) {
            txV /= tLen;
            tzV /= tLen;
            // Perpendicular to major width axis, oriented into the refO outward hemisphere!
            float candOx = float(-tzV);
            float candOz = float( txV);
            if(candOx * refOx + candOz * refOz < 0.f) {
              candOx = -candOx;
              candOz = -candOz;
              }
            cOx = candOx;
            cOz = candOz;
            }
          }

        // Measure exact cross-stream width across triangle vertex AABB corners (both full chute & upper crest separately
        // so spawning at a narrow top rock cleft NEVER places particles inside flanking boulders!).
        const float cTanX = -cOz;
        const float cTanZ =  cOx;
        const float cTopHalfY = cMinY + cSpanY * 0.55f;
        const float cBotHalfY = cMinY + cSpanY * 0.45f;
        float cMinL =  std::numeric_limits<float>::infinity();
        float cMaxL = -std::numeric_limits<float>::infinity();
        float tMinL =  std::numeric_limits<float>::infinity();
        float tMaxL = -std::numeric_limits<float>::infinity();
        float bMinL =  std::numeric_limits<float>::infinity();
        float bMaxL = -std::numeric_limits<float>::infinity();
        auto measPt = [&](float px, float pz, float& lo, float& hi) {
          const float lat = (px - midX) * cTanX + (pz - midZ) * cTanZ;
          lo = std::min(lo, lat);
          hi = std::max(hi, lat);
          };
        auto measSample = [&](const TriSample& s, float& lo, float& hi) {
          if(s.maxX > s.minX || s.maxZ > s.minZ) {
            measPt(s.minX, s.minZ, lo, hi);
            measPt(s.maxX, s.minZ, lo, hi);
            measPt(s.minX, s.maxZ, lo, hi);
            measPt(s.maxX, s.maxZ, lo, hi);
            } else {
            measPt(s.center.x, s.center.z, lo, hi);
            }
          };
        for(size_t a = 0; a < bodyIdx.size(); ++a) {
          if(chuteId[a] != ch)
            continue;
          const auto& s = samples[bodyIdx[a]];
          measSample(s, cMinL, cMaxL);
          if(s.center.y >= cTopHalfY)
            measSample(s, tMinL, tMaxL);
          if(s.center.y <= cBotHalfY)
            measSample(s, bMinL, bMaxL);
          }

        const float latMid    = (std::isfinite(cMinL) && std::isfinite(cMaxL)) ? 0.5f * (cMinL + cMaxL) : 0.f;
        const float rawHalfW  = (std::isfinite(cMinL) && std::isfinite(cMaxL)) ? 0.5f * (cMaxL - cMinL) : 110.f;
        const float topLatMid = (std::isfinite(tMinL) && std::isfinite(tMaxL)) ? 0.5f * (tMinL + tMaxL) : latMid;
        const float topRawHW  = (std::isfinite(tMinL) && std::isfinite(tMaxL)) ? 0.5f * (tMaxL - tMinL) : rawHalfW;
        const float botLatMid = (std::isfinite(bMinL) && std::isfinite(bMaxL)) ? 0.5f * (bMinL + bMaxL) : latMid;
        const float botRawHW  = (std::isfinite(bMinL) && std::isfinite(bMaxL)) ? 0.5f * (bMaxL - bMinL) : rawHalfW;

        Chute chute;
        chute.baseCenter     = {cBx + cTanX * botLatMid * 0.5f, minY, cBz + cTanZ * botLatMid * 0.5f};
        chute.topCenter      = {cTx + cTanX * topLatMid * 0.5f, std::max(maxY, minY + 150.f), cTz + cTanZ * topLatMid * 0.5f};
        chute.outDir         = {cOx, 0.f, cOz};
        chute.heightCm       = std::max(maxY - minY, 150.f);
        chute.halfWidthCm    = std::clamp(std::max(botRawHW, rawHalfW * 0.85f) * 0.84f, 60.f, 340.f);
        // Crest width stays strictly inside 74% of the upper-half cleft width so particles never spawn inside flanking boulders!
        chute.topHalfWidthCm = std::clamp(topRawHW * 0.74f, 45.f, chute.halfWidthCm);
        b.chutes.push_back(chute);
        }
      }

    out.push_back(std::move(b));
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
    Tempest::Vec3 baseCenter;
    Tempest::Vec3 topCenter;
    Tempest::Vec3 outDir;
    float         halfWidthCm = 120.f;
    float         dist2       = 0.f;
    };
  std::vector<Entry> active;
  constexpr float maxD2 = ActiveDistCm * ActiveDistCm;
  auto pushChute = [&](const Tempest::Vec3& baseC, const Tempest::Vec3& topC, const Tempest::Vec3& outD, float hw) {
    const float dx = baseC.x - camPos.x;
    const float dy = baseC.y - camPos.y;
    const float dz = baseC.z - camPos.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    if(d2 <= maxD2)
      active.push_back({baseC, topC, outD, hw, d2});
    };
  for(const auto& b : basins) {
    if(!b.chutes.empty()) {
      for(const auto& ch : b.chutes)
        pushChute(ch.baseCenter, ch.topCenter, ch.outDir, ch.halfWidthCm);
      } else {
      pushChute(b.baseCenter, b.topCenter, b.outDir, b.halfWidthCm);
      }
    }
  if(active.empty())
    return;

  std::sort(active.begin(), active.end(), [](const Entry& a, const Entry& b) { return a.dist2 < b.dist2; });
  const size_t n = std::min(active.size(), MaxPlunges);
  for(size_t i = 0; i < n; ++i) {
    const auto& e    = active[i];
    const float dist = std::sqrt(e.dist2);
    const float fade = 1.f - std::clamp((dist - (ActiveDistCm * 0.78f)) / (ActiveDistCm * 0.22f), 0.f, 1.f);
    // Impact zone sits slightly forward of the base center along outDir; .y of outDirs carries crest topY (cm)
    // so both waterfall curtain free-fall kinematics and lake plunge waves share exact height without extra UBO bytes.
    const float fwd  = std::clamp(e.halfWidthCm * 0.28f, 35.f, 110.f);
    const float rad  = std::clamp(e.halfWidthCm * 1.15f + 150.f, 240.f, 480.f);
    outPlunges[i] = Tempest::Vec4(e.baseCenter.x + e.outDir.x * fwd,
                                  e.baseCenter.y,
                                  e.baseCenter.z + e.outDir.z * fwd,
                                  rad);
    outDirs[i]    = Tempest::Vec4(e.outDir.x, e.topCenter.y, e.outDir.z, fade);
    }
  }

void WaterfallSystem::buildEmitters(const std::vector<Waterfalls::Basin>& basins, const Tempest::Vec3& camPos,
                                    std::vector<Waterfalls::EmitterSpan>& outEmitters) {
  outEmitters.clear();
  if(basins.empty())
    return;

  struct Entry {
    Tempest::Vec3 topCenter;
    Tempest::Vec3 baseCenter;
    Tempest::Vec3 outDir;
    float         topHalfWidthCm  = 95.f;
    float         baseHalfWidthCm = 110.f;
    float         heightCm        = 600.f;
    float         dist2           = 0.f;
    };
  std::vector<Entry> active;
  constexpr float maxD2 = ActiveDistCm * ActiveDistCm;
  auto pushChute = [&](const Tempest::Vec3& topC, const Tempest::Vec3& baseC, const Tempest::Vec3& outD,
                       float topHw, float baseHw, float hCm) {
    const Tempest::Vec3 mid = (baseC + topC) * 0.5f;
    const float dx = mid.x - camPos.x;
    const float dy = mid.y - camPos.y;
    const float dz = mid.z - camPos.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    if(d2 <= maxD2)
      active.push_back({topC, baseC, outD, topHw, baseHw, hCm, d2});
    };
  for(const auto& b : basins) {
    if(!b.chutes.empty()) {
      for(const auto& ch : b.chutes)
        pushChute(ch.topCenter, ch.baseCenter, ch.outDir, ch.topHalfWidthCm, ch.halfWidthCm, ch.heightCm);
      } else {
      const float baseHw = std::clamp(b.halfWidthCm - 120.f, 65.f, 460.f);
      pushChute(b.topCenter, b.baseCenter, b.outDir, std::clamp(baseHw * 0.78f, 45.f, baseHw), baseHw, b.heightCm);
      }
    }
  if(active.empty())
    return;

  std::sort(active.begin(), active.end(), [](const Entry& a, const Entry& b) { return a.dist2 < b.dist2; });
  const size_t n = std::min(active.size(), size_t(MaxEmitters));
  outEmitters.reserve(n);
  for(size_t i = 0; i < n; ++i) {
    const auto& ch = active[i];
    const float baseHalfW = std::clamp(ch.baseHalfWidthCm, 55.f, 360.f);
    const float topHalfW  = std::clamp(ch.topHalfWidthCm,  45.f, baseHalfW);
    const float tanX = -ch.outDir.z;
    const float tanZ =  ch.outDir.x;
    const uint32_t bHash = uint32_t(std::abs(int(ch.baseCenter.x))) * 73856093u ^
                           uint32_t(std::abs(int(ch.baseCenter.z))) * 19349663u;

    Waterfalls::EmitterSpan e;
    e.topCenterWidth[0] = ch.topCenter.x;
    e.topCenterWidth[1] = ch.topCenter.y;
    e.topCenterWidth[2] = ch.topCenter.z;
    e.topCenterWidth[3] = topHalfW;  // narrow crest half-width (stays cleanly inside top cliff gap!)
    e.baseCenterH[0]    = ch.baseCenter.x;
    e.baseCenterH[1]    = ch.baseCenter.y;
    e.baseCenterH[2]    = ch.baseCenter.z;
    e.baseCenterH[3]    = std::max(ch.heightCm, 250.f);
    e.outDirWeight[0]   = ch.outDir.x;
    e.outDirWeight[1]   = baseHalfW; // lower plunge-zone half-width (zero extra struct bytes!)
    e.outDirWeight[2]   = ch.outDir.z;
    e.outDirWeight[3]   = std::clamp((baseHalfW * ch.heightCm) / (120.f * 1200.f), 0.35f, 4.0f);
    e.tanDirSeed[0]     = tanX;
    e.tanDirSeed[1]     = 0.f;
    e.tanDirSeed[2]     = tanZ;
    e.tanDirSeed[3]     = detHash(bHash) * 100.f;
    outEmitters.push_back(e);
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
      ts.minX   = std::min({a.x, b.x, c.x});
      ts.maxX   = std::max({a.x, b.x, c.x});
      ts.minZ   = std::min({a.z, b.z, c.z});
      ts.maxZ   = std::max({a.z, b.z, c.z});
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
      ts.minX   = std::min({a.x, b.x, c.x});
      ts.maxX   = std::max({a.x, b.x, c.x});
      ts.minZ   = std::min({a.z, b.z, c.z});
      ts.maxZ   = std::max({a.z, b.z, c.z});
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

uint64_t WaterfallSystem::dataVersion() const {
  std::lock_guard<std::mutex> guard(sync);
  return dataEpoch;
  }

std::vector<Tempest::Vec4> WaterfallSystem::plungeCircles() {
  rebuildBasinsIfNeeded();
  std::vector<Tempest::Vec4> out;
  for(const auto& b : basins) {
    if(!b.chutes.empty()) {
      for(const auto& c : b.chutes)
        out.emplace_back(c.baseCenter.x, c.baseCenter.y, c.baseCenter.z, c.halfWidthCm + 170.f);
      } else {
      out.emplace_back(b.baseCenter.x, b.baseCenter.y, b.baseCenter.z, b.halfWidthCm + 170.f);
      }
    }
  return out;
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
  uploadedEmitterKey.fill(0u);
  simResetPending = true;
  }

void WaterfallSystem::update(uint8_t fId, const Tempest::Vec3& camPos, bool enabled) {
  curSlot = uint8_t(fId % MaxFrames);
  if(!enabled) {
    curQuadCount    = 0u;
    curEmitterCount = 0u;
    curSpray        = Waterfalls::SprayCapsule{};
    curPlunges.fill(Tempest::Vec4{});
    curPlungeDirs.fill(Tempest::Vec4{});
    return;
    }

  rebuildBasinsIfNeeded();
  if(basins.empty()) {
    curQuadCount    = 0u;
    curEmitterCount = 0u;
    curSpray        = Waterfalls::SprayCapsule{};
    curPlunges.fill(Tempest::Vec4{});
    curPlungeDirs.fill(Tempest::Vec4{});
    return;
    }

  curSpray = nearestSprayCapsule(basins, camPos);
  nearestPlunges(basins, camPos, curPlunges, curPlungeDirs);
  buildEmitters(basins, camPos, emittersCpu);
  curEmitterCount = uint32_t(emittersCpu.size());
  curQuadCount    = 0u;
  if(curEmitterCount == 0u)
    return;

  // Upload GPU physics emitter spans only when the active set changes, and trigger analytical pre-warm on basin switch.
  uint64_t eKey = (builtEpoch + 1u) * 1099511628211ull ^ uint64_t(curEmitterCount);
  for(const auto& e : emittersCpu)
    eKey = (eKey * 1099511628211ull) ^
           uint64_t(uint32_t(std::abs(int(e.topCenterWidth[0]))) * 73856093u ^
                    uint32_t(std::abs(int(e.topCenterWidth[2]))) * 19349663u);
  if(eKey != lastEmitterKey) {
    lastEmitterKey  = eKey;
    simResetPending = true;
    }

  if(emitterSsbo[curSlot].isEmpty()) {
    emitterSsbo[curSlot] = Resources::device().ssbo(Tempest::Uninitialized, MaxEmitters * sizeof(Waterfalls::EmitterSpan));
    uploadedEmitterKey[curSlot] = 0u;
    }
  if(particleSsbo.isEmpty()) {
    particleSsbo    = Resources::device().ssbo(Tempest::Uninitialized, MaxParticles * sizeof(Waterfalls::Particle));
    simResetPending = true;
    }
  if(uploadedEmitterKey[curSlot] != eKey) {
    emitterSsbo[curSlot].update(emittersCpu.data(), 0, curEmitterCount * sizeof(Waterfalls::EmitterSpan));
    uploadedEmitterKey[curSlot] = eKey;
    }
  }
