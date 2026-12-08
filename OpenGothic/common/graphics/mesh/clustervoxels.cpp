#include "clustervoxels.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>

namespace ClusterVoxels {

namespace {

constexpr float    Infinity     = std::numeric_limits<float>::infinity();
constexpr uint32_t NoLocalGroup = 0xFFFFu;

float srgbToLinear(float c) {
  c = std::clamp(c, 0.f, 1.f);
  return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
  }

float linearToSrgb(float c) {
  c = std::clamp(c, 0.f, 1.f);
  return (c <= 0.0031308f) ? (c * 12.92f) : (1.055f * std::pow(c, 1.f / 2.4f) - 0.055f);
  }

uint8_t floatToUnorm8(float v) {
  return uint8_t(std::clamp(std::floor(double(std::clamp(v, 0.f, 1.f)) * 255.0 + 0.5), 0.0, 255.0));
  }

float linearLuma(const std::array<float, 3>& rgb) {
  return 0.2126f * rgb[0] + 0.7152f * rgb[1] + 0.0722f * rgb[2];
  }

ClusterLod::Point normalize3(const ClusterLod::Point& v, const ClusterLod::Point& fallback = {0.f, 1.f, 0.f}) {
  const double len2 = double(v[0]) * double(v[0]) + double(v[1]) * double(v[1]) + double(v[2]) * double(v[2]);
  if(!(len2 > 1e-18))
    return fallback;
  const double inv = 1.0 / std::sqrt(len2);
  return {float(double(v[0]) * inv), float(double(v[1]) * inv), float(double(v[2]) * inv)};
  }

ClusterLod::Sphere mergeSpheres(const ClusterLod::Sphere& a, const ClusterLod::Sphere& b) {
  if(a.radius < 0.f)
    return b;
  if(b.radius < 0.f)
    return a;
  const double dx = double(b.center[0]) - double(a.center[0]);
  const double dy = double(b.center[1]) - double(a.center[1]);
  const double dz = double(b.center[2]) - double(a.center[2]);
  const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
  if(dist + double(b.radius) <= double(a.radius))
    return a;
  if(dist + double(a.radius) <= double(b.radius))
    return b;
  const double newR = 0.5 * (dist + double(a.radius) + double(b.radius));
  const double t = dist > 0.0 ? (newR - double(a.radius)) / dist : 0.0;
  ClusterLod::Sphere out {};
  out.center[0] = float(double(a.center[0]) + dx * t);
  out.center[1] = float(double(a.center[1]) + dy * t);
  out.center[2] = float(double(a.center[2]) + dz * t);
  out.radius    = std::nextafter(float(newR), Infinity);
  return out;
  }

uint32_t expandBits10(uint32_t v) {
  v &= 0x3FFu;
  v = (v | (v << 16u)) & 0x030000FFu;
  v = (v | (v << 8u))  & 0x0300F00Fu;
  v = (v | (v << 4u))  & 0x030C30C3u;
  v = (v | (v << 2u))  & 0x09249249u;
  return v;
  }

uint32_t morton3D(const ClusterLod::Point& p, const ClusterLod::Point& bmin, const ClusterLod::Point& bmax) {
  auto norm = [](float v, float lo, float hi) -> uint32_t {
    const double span = double(hi) - double(lo);
    if(!(span > 0.0))
      return 0u;
    const double t = std::clamp((double(v) - double(lo)) / span, 0.0, 1.0);
    return uint32_t(std::min(1023.0, std::floor(t * 1023.0 + 0.5)));
    };
  return expandBits10(norm(p[0], bmin[0], bmax[0])) |
         (expandBits10(norm(p[1], bmin[1], bmax[1])) << 1u) |
         (expandBits10(norm(p[2], bmin[2], bmax[2])) << 2u);
  }

std::array<float, 3> sampleTextureLinear(const TextureSample& tex, float u, float v) {
  if(tex.width == 0u || tex.height == 0u || tex.rgba8.size() < size_t(tex.width) * size_t(tex.height) * 4u)
    return {1.f, 1.f, 1.f};
  auto wrap = [](float t) -> float {
    const float f = t - std::floor(t);
    return (f < 0.f) ? (f + 1.f) : f;
    };
  const float fu = wrap(u) * float(tex.width)  - 0.5f;
  const float fv = wrap(v) * float(tex.height) - 0.5f;
  const int32_t x0 = int32_t(std::floor(fu));
  const int32_t y0 = int32_t(std::floor(fv));
  const float tx = fu - float(x0);
  const float ty = fv - float(y0);
  auto fetch = [&](int32_t x, int32_t y) -> std::array<float, 3> {
    const int32_t w = int32_t(tex.width);
    const int32_t h = int32_t(tex.height);
    const uint32_t wx = uint32_t(((x % w) + w) % w);
    const uint32_t wy = uint32_t(((y % h) + h) % h);
    const size_t off = (size_t(wy) * size_t(tex.width) + size_t(wx)) * 4u;
    return {
      srgbToLinear(float(tex.rgba8[off + 0u]) / 255.f),
      srgbToLinear(float(tex.rgba8[off + 1u]) / 255.f),
      srgbToLinear(float(tex.rgba8[off + 2u]) / 255.f),
      };
    };
  const auto c00 = fetch(x0,     y0);
  const auto c10 = fetch(x0 + 1, y0);
  const auto c01 = fetch(x0,     y0 + 1);
  const auto c11 = fetch(x0 + 1, y0 + 1);
  std::array<float, 3> out {};
  for(size_t ch = 0; ch < 3u; ++ch) {
    const float a = c00[ch] + (c10[ch] - c00[ch]) * tx;
    const float b = c01[ch] + (c11[ch] - c01[ch]) * tx;
    out[ch] = a + (b - a) * ty;
    }
  return out;
  }

struct Int3 {
  int32_t x = 0, y = 0, z = 0;
  bool operator<(const Int3& o) const {
    if(x != o.x) return x < o.x;
    if(y != o.y) return y < o.y;
    return z < o.z;
    }
  bool operator==(const Int3& o) const = default;
  };

int32_t floorDiv4(int32_t v) {
  return (v >= 0) ? (v >> 2) : -(((-v) + 3) >> 2);
  }

int32_t floorDiv2(int32_t v) {
  return (v >= 0) ? (v >> 1) : -(((-v) + 1) >> 1);
  }

struct VoxelAccum {
  double areaSum      = 0.0;
  double projX        = 0.0;
  double projY        = 0.0;
  double projZ        = 0.0;
  double covX         = 0.0; // finalized [0..1] optical opacity along X
  double covY         = 0.0;
  double covZ         = 0.0;
  double albedoLin[3] = {0.0, 0.0, 0.0};
  double normalSum[3] = {0.0, 0.0, 0.0};
  double opennessSum  = 0.0;
  uint32_t ownerHint  = 0u;
  double ownerWeight  = 0.0;
  uint16_t boneId     = NoBone;
  double boneWeight   = 0.0;
  };

double isotropicCov(const VoxelAccum& v) {
  return std::max({v.covX, v.covY, v.covZ});
  }

// Compute exact 3-axis silhouette porosity error (in percentage points, 0..100) between
// a binary voxel set and continuous Beer-Lambert optical coverage on the same bounding box.
struct PorosityEval {
  float maxAxisDiffPp     = 0.f;
  float linearToneDiffPct = 0.f;
  };

PorosityEval evaluateLevelQuality(const std::map<Int3, VoxelAccum>& continuousGrid,
                                  const std::map<Int3, uint64_t>& binaryBricks,
                                  double refLinearLumaMean) {
  PorosityEval res {};
  if(continuousGrid.empty())
    return res;

  // Map 2D column coordinates (u, v) -> transmittance (1 - cov) for continuous vs binary hit flag.
  std::map<std::pair<int32_t, int32_t>, double> contTrans[3];
  std::map<std::pair<int32_t, int32_t>, uint8_t> binHit[3];

  for(const auto& [coord, acc] : continuousGrid) {
    const std::pair<int32_t, int32_t> k[3] = {
      {coord.y, coord.z},
      {coord.x, coord.z},
      {coord.x, coord.y},
      };
    const double c[3] = {acc.covX, acc.covY, acc.covZ};
    for(int a = 0; a < 3; ++a) {
      auto [it, inserted] = contTrans[a].emplace(k[a], 1.0);
      it->second *= (1.0 - std::clamp(c[a], 0.0, 1.0));
      }
    }

  double binLumaSum = 0.0;
  double binWeightSum = 0.0;
  for(const auto& [bCoord, mask] : binaryBricks) {
    for(uint32_t vIdx = 0; vIdx < VoxelsPerBrick; ++vIdx) {
      if(((mask >> vIdx) & 1ull) == 0ull)
        continue;
      const int32_t gx = bCoord.x * 4 + int32_t(vIdx & 3u);
      const int32_t gy = bCoord.y * 4 + int32_t((vIdx >> 2u) & 3u);
      const int32_t gz = bCoord.z * 4 + int32_t((vIdx >> 4u) & 3u);
      binHit[0][{gy, gz}] = 1u;
      binHit[1][{gx, gz}] = 1u;
      binHit[2][{gx, gy}] = 1u;
      const auto it = continuousGrid.find(Int3{gx, gy, gz});
      if(it != continuousGrid.end() && it->second.areaSum > 0.0) {
        const std::array<float, 3> lin = {
          float(it->second.albedoLin[0] / it->second.areaSum),
          float(it->second.albedoLin[1] / it->second.areaSum),
          float(it->second.albedoLin[2] / it->second.areaSum),
          };
        binLumaSum   += double(linearLuma(lin)) * it->second.areaSum;
        binWeightSum += it->second.areaSum;
        }
      }
    }

  double maxDiff = 0.0;
  for(int a = 0; a < 3; ++a) {
    if(contTrans[a].empty())
      continue;
    double contCovSum = 0.0;
    double binCovSum  = 0.0;
    for(const auto& [col, trans] : contTrans[a]) {
      contCovSum += (1.0 - trans);
      if(binHit[a].contains(col))
        binCovSum += 1.0;
      }
    // Normalized over the active silhouette column count (percentage points 0..100).
    const double diffPp = std::fabs(binCovSum - contCovSum) / double(contTrans[a].size()) * 100.0;
    maxDiff = std::max(maxDiff, diffPp);
    }
  res.maxAxisDiffPp = float(maxDiff);
  if(refLinearLumaMean > 1e-6 && binWeightSum > 0.0) {
    const double binMean = binLumaSum / binWeightSum;
    res.linearToneDiffPct = float(std::fabs(binMean - refLinearLumaMean) / refLinearLumaMean * 100.0);
    }
  return res;
  }

// Build one 4x4x4 Brick with 3-axis coverage-preserving binarization and Toksvig roughness.
struct BuiltBrickEntry {
  Int3     brickCoord {};
  uint32_t ownerGroup = 0u;
  Brick    brick {};
  };

bool buildBrickFromCellMap(const Int3& bCoord,
                           const std::array<const VoxelAccum*, 64>& cells,
                           float baseRoughness,
                           BuiltBrickEntry& out) {
  struct Cand {
    uint32_t vIdx = 0;
    double   cov  = 0.0;
    };
  std::vector<Cand> cands;
  cands.reserve(64u);

  // Target 3-axis projected coverage inside this 4x4x4 brick (16 columns per axis).
  double transX[16], transY[16], transZ[16];
  std::fill(std::begin(transX), std::end(transX), 1.0);
  std::fill(std::begin(transY), std::end(transY), 1.0);
  std::fill(std::begin(transZ), std::end(transZ), 1.0);

  std::map<uint32_t, double> ownerWeights;
  std::map<uint16_t, double> boneWeights;
  double totalCovSum = 0.0;

  for(uint32_t vIdx = 0; vIdx < 64u; ++vIdx) {
    const VoxelAccum* acc = cells[vIdx];
    if(!acc || !(acc->areaSum > 0.0))
      continue;
    const uint32_t lx = vIdx & 3u;
    const uint32_t ly = (vIdx >> 2u) & 3u;
    const uint32_t lz = (vIdx >> 4u) & 3u;
    transX[ly + lz * 4u] *= (1.0 - std::clamp(acc->covX, 0.0, 1.0));
    transY[lx + lz * 4u] *= (1.0 - std::clamp(acc->covY, 0.0, 1.0));
    transZ[lx + ly * 4u] *= (1.0 - std::clamp(acc->covZ, 0.0, 1.0));
    const double c = isotropicCov(*acc);
    cands.push_back({vIdx, c});
    totalCovSum += c;
    ownerWeights[acc->ownerHint] += acc->areaSum;
    if(acc->boneId != NoBone)
      boneWeights[acc->boneId] += acc->boneWeight;
    }

  if(cands.empty())
    return false;

  double targetX = 0.0, targetY = 0.0, targetZ = 0.0;
  for(int i = 0; i < 16; ++i) {
    targetX += (1.0 - transX[i]);
    targetY += (1.0 - transY[i]);
    targetZ += (1.0 - transZ[i]);
    }

  // Sort candidates descending by coverage (deterministic tie-break by vIdx).
  std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
    if(a.cov != b.cov) return a.cov > b.cov;
    return a.vIdx < b.vIdx;
    });

  // Choose prefix count K in [1 .. cands.size()] that best preserves 3-axis projected opacity.
  uint16_t colMaskX = 0u, colMaskY = 0u, colMaskZ = 0u;
  uint64_t curMask  = 0u;
  uint64_t bestMask = 0u;
  double   bestErr  = Infinity;

  for(size_t k = 0; k < cands.size(); ++k) {
    const uint32_t vIdx = cands[k].vIdx;
    const uint32_t lx = vIdx & 3u;
    const uint32_t ly = (vIdx >> 2u) & 3u;
    const uint32_t lz = (vIdx >> 4u) & 3u;
    curMask  |= (1ull << vIdx);
    colMaskX |= uint16_t(1u << (ly + lz * 4u));
    colMaskY |= uint16_t(1u << (lx + lz * 4u));
    colMaskZ |= uint16_t(1u << (lx + ly * 4u));
    const double err =
      std::fabs(double(std::popcount(colMaskX)) - targetX) +
      std::fabs(double(std::popcount(colMaskY)) - targetY) +
      std::fabs(double(std::popcount(colMaskZ)) - targetZ);
    if(err < bestErr) {
      bestErr  = err;
      bestMask = curMask;
      }
    }

  if(bestMask == 0u)
    bestMask = (1ull << cands[0].vIdx);

  // Compute brick-level base albedo (linear average), normal + Toksvig roughness, openness, bone.
  double areaTotal = 0.0;
  double linSum[3] = {0.0, 0.0, 0.0};
  double nrmSum[3] = {0.0, 0.0, 0.0};
  double openSum   = 0.0;

  for(uint32_t vIdx = 0; vIdx < 64u; ++vIdx) {
    if(((bestMask >> vIdx) & 1ull) == 0ull)
      continue;
    const VoxelAccum& acc = *cells[vIdx];
    areaTotal += acc.areaSum;
    for(int c = 0; c < 3; ++c) {
      linSum[c] += acc.albedoLin[c];
      nrmSum[c] += acc.normalSum[c];
      }
    openSum += acc.opennessSum;
    }

  const std::array<float, 3> baseLin = {
    float(linSum[0] / std::max(areaTotal, 1e-12)),
    float(linSum[1] / std::max(areaTotal, 1e-12)),
    float(linSum[2] / std::max(areaTotal, 1e-12)),
    };
  const float baseLuma = linearLuma(baseLin);
  const float baseOpen = float(openSum / std::max(areaTotal, 1e-12));

  // Toksvig normal variance: |N_avg| < 1 indicates high normal spread inside brick -> boost roughness.
  const double avgNLen = std::sqrt(nrmSum[0] * nrmSum[0] + nrmSum[1] * nrmSum[1] + nrmSum[2] * nrmSum[2]) /
                         std::max(areaTotal, 1e-12);
  const double clampedNLen = std::clamp(avgNLen, 0.05, 1.0);
  const double toksvigVar  = std::max(0.0, (1.0 - clampedNLen) / clampedNLen);
  const double alpha2      = double(baseRoughness) * double(baseRoughness) + 0.5 * toksvigVar;
  const float  effRough    = float(std::clamp(std::sqrt(alpha2), double(baseRoughness), 0.98));

  const ClusterLod::Point baseNrm = normalize3({float(nrmSum[0]), float(nrmSum[1]), float(nrmSum[2])});

  // Measure per-voxel luma spread for compact 4-bit delta quantization.
  float maxAbsLumaDelta = 0.f;
  for(uint32_t vIdx = 0; vIdx < 64u; ++vIdx) {
    if(((bestMask >> vIdx) & 1ull) == 0ull)
      continue;
    const VoxelAccum& acc = *cells[vIdx];
    const std::array<float, 3> vLin = {
      float(acc.albedoLin[0] / acc.areaSum),
      float(acc.albedoLin[1] / acc.areaSum),
      float(acc.albedoLin[2] / acc.areaSum),
      };
    maxAbsLumaDelta = std::max(maxAbsLumaDelta, std::fabs(linearLuma(vLin) - baseLuma));
    }
  const float clampedSpread = std::clamp(maxAbsLumaDelta, 0.f, 1.f);
  const uint8_t spreadU8    = floatToUnorm8(clampedSpread);
  const float   spreadStep  = (spreadU8 > 0u) ? (float(spreadU8) / 255.f) : 0.f;

  // Populate packed 16-bit attributes in ascending bit order (matches voxelRank!).
  Brick b {};
  b.occMask          = bestMask;
  b.baseAlbedo[0]    = floatToUnorm8(linearToSrgb(baseLin[0]));
  b.baseAlbedo[1]    = floatToUnorm8(linearToSrgb(baseLin[1]));
  b.baseAlbedo[2]    = floatToUnorm8(linearToSrgb(baseLin[2]));
  b.baseOpenness     = floatToUnorm8(baseOpen);
  b.baseNormalOct    = uint16_t(ClusterPages::encodeOctNormal8x2(baseNrm));
  b.roughnessToksvig = floatToUnorm8(effRough);
  b.albedoSpread     = spreadU8;
  b.meanCoverage     = floatToUnorm8(float(totalCovSum / double(cands.size())));

  // Dominant owner group and dominant tree bone (deterministic tie-break by lowest id).
  uint32_t bestOwner = 0u;
  double   bestOwnerW = -1.0;
  for(const auto& [gid, w] : ownerWeights) {
    if(w > bestOwnerW) {
      bestOwnerW = w;
      bestOwner  = gid;
      }
    }
  uint16_t bestBone = NoBone;
  double   bestBoneW = 0.0;
  for(const auto& [bid, w] : boneWeights) {
    if(w > bestBoneW) {
      bestBoneW = w;
      bestBone  = bid;
      }
    }
  b.boneId = bestBone;

  b.voxelAttrs.reserve(size_t(std::popcount(bestMask)));
  for(uint32_t vIdx = 0; vIdx < 64u; ++vIdx) {
    if(((bestMask >> vIdx) & 1ull) == 0ull)
      continue;
    const VoxelAccum& acc = *cells[vIdx];
    const ClusterLod::Point vNrm = normalize3({float(acc.normalSum[0]), float(acc.normalSum[1]), float(acc.normalSum[2])},
                                              baseNrm);
    const std::array<float, 3> vLin = {
      float(acc.albedoLin[0] / acc.areaSum),
      float(acc.albedoLin[1] / acc.areaSum),
      float(acc.albedoLin[2] / acc.areaSum),
      };
    int deltaQ = 0;
    if(spreadStep > 1e-5f) {
      const float normDelta = std::clamp((linearLuma(vLin) - baseLuma) / spreadStep, -1.f, 1.f);
      deltaQ = std::clamp(int(std::floor(double(normDelta) * 7.0 + 0.5)), -8, 7);
      }
    const float vOpen = float(acc.opennessSum / acc.areaSum);
    const uint8_t open4 = uint8_t(std::clamp(std::floor(double(std::clamp(vOpen, 0.f, 1.f)) * 15.0 + 0.5), 0.0, 15.0));
    b.voxelAttrs.push_back(packVoxelAttr(encodeOctNormal4x2(vNrm), deltaQ, open4));
    }

  out.brickCoord = bCoord;
  out.ownerGroup = bestOwner;
  out.brick      = std::move(b);
  return true;
  }

// Downsample continuous voxel grid 2x2x2 -> 1 using exact Beer-Lambert 3-axis optical composition.
std::map<Int3, VoxelAccum> downsampleGrid2x(const std::map<Int3, VoxelAccum>& fine) {
  struct ParentCell {
    const VoxelAccum* ch[8] = {};
    };
  std::map<Int3, ParentCell> grouped;
  for(const auto& [c, acc] : fine) {
    const Int3 p {floorDiv2(c.x), floorDiv2(c.y), floorDiv2(c.z)};
    const uint32_t dx = uint32_t(c.x - p.x * 2);
    const uint32_t dy = uint32_t(c.y - p.y * 2);
    const uint32_t dz = uint32_t(c.z - p.z * 2);
    grouped[p].ch[dx | (dy << 1u) | (dz << 2u)] = &acc;
    }

  std::map<Int3, VoxelAccum> coarse;
  for(const auto& [pCoord, pc] : grouped) {
    VoxelAccum out {};
    auto getCov = [&](uint32_t dx, uint32_t dy, uint32_t dz, int axis) -> double {
      const VoxelAccum* a = pc.ch[dx | (dy << 1u) | (dz << 2u)];
      if(!a) return 0.0;
      return (axis == 0) ? a->covX : ((axis == 1) ? a->covY : a->covZ);
      };

    // Along X: 2 back-to-back cells combine as 1-(1-c0)(1-c1), averaged across 2x2 transverse rays.
    double cx = 0.0, cy = 0.0, cz = 0.0;
    for(uint32_t u = 0; u < 2u; ++u) {
      for(uint32_t v = 0; v < 2u; ++v) {
        cx += 1.0 - (1.0 - getCov(0u, u, v, 0)) * (1.0 - getCov(1u, u, v, 0));
        cy += 1.0 - (1.0 - getCov(u, 0u, v, 1)) * (1.0 - getCov(u, 1u, v, 1));
        cz += 1.0 - (1.0 - getCov(u, v, 0u, 2)) * (1.0 - getCov(u, v, 1u, 2));
        }
      }
    out.covX = std::clamp(cx * 0.25, 0.0, 1.0);
    out.covY = std::clamp(cy * 0.25, 0.0, 1.0);
    out.covZ = std::clamp(cz * 0.25, 0.0, 1.0);

    std::map<uint16_t, double> boneW;
    for(const VoxelAccum* a : pc.ch) {
      if(!a) continue;
      out.areaSum     += a->areaSum;
      out.projX       += a->projX;
      out.projY       += a->projY;
      out.projZ       += a->projZ;
      out.albedoLin[0]+= a->albedoLin[0];
      out.albedoLin[1]+= a->albedoLin[1];
      out.albedoLin[2]+= a->albedoLin[2];
      out.normalSum[0]+= a->normalSum[0];
      out.normalSum[1]+= a->normalSum[1];
      out.normalSum[2]+= a->normalSum[2];
      out.opennessSum += a->opennessSum;
      if(a->boneId != NoBone)
        boneW[a->boneId] += a->boneWeight;
      }
    for(const auto& [bid, w] : boneW) {
      if(w > out.boneWeight) {
        out.boneWeight = w;
        out.boneId     = bid;
        }
      }
    if(out.areaSum > 0.0)
      coarse.emplace(pCoord, out);
    }
  return coarse;
  }

ClusterLod::Sphere brickBounds(const ClusterLod::Point& originCm, float voxelSizeCm, const Brick& b) {
  const float halfSpan = 2.0f * voxelSizeCm;
  ClusterLod::Sphere s {};
  s.center[0] = originCm[0] + (float(b.bx) + 2.0f) * voxelSizeCm;
  s.center[1] = originCm[1] + (float(b.by) + 2.0f) * voxelSizeCm;
  s.center[2] = originCm[2] + (float(b.bz) + 2.0f) * voxelSizeCm;
  s.radius    = halfSpan * 1.73205080757f; // sqrt(3) * half-edge
  return s;
  }

// Pack a list of BuiltBrickEntries belonging to the same refinedGroup into 1..M VoxelClusters,
// enforcing <= MaxBricksPerCluster (64) AND 6-bit local brick offset <= MaxGridCoord (63).
void packBricksIntoClusters(std::vector<BuiltBrickEntry>& entries,
                            const ClusterLod::Point& gridOriginCm,
                            float voxelSizeCm,
                            float posStep,
                            uint32_t material,
                            uint32_t level,
                            uint32_t refinedGroup,
                            const ClusterLod::Point& meshBMin,
                            const ClusterLod::Point& meshBMax,
                            std::vector<VoxelCluster>& outClusters) {
  if(entries.empty())
    return;

  std::sort(entries.begin(), entries.end(), [&](const BuiltBrickEntry& a, const BuiltBrickEntry& b) {
    const ClusterLod::Point pa = {
      gridOriginCm[0] + (float(a.brickCoord.x) * 4.f + 2.f) * voxelSizeCm,
      gridOriginCm[1] + (float(a.brickCoord.y) * 4.f + 2.f) * voxelSizeCm,
      gridOriginCm[2] + (float(a.brickCoord.z) * 4.f + 2.f) * voxelSizeCm,
      };
    const ClusterLod::Point pb = {
      gridOriginCm[0] + (float(b.brickCoord.x) * 4.f + 2.f) * voxelSizeCm,
      gridOriginCm[1] + (float(b.brickCoord.y) * 4.f + 2.f) * voxelSizeCm,
      gridOriginCm[2] + (float(b.brickCoord.z) * 4.f + 2.f) * voxelSizeCm,
      };
    const uint32_t ma = morton3D(pa, meshBMin, meshBMax);
    const uint32_t mb = morton3D(pb, meshBMin, meshBMax);
    if(ma != mb) return ma < mb;
    return a.brickCoord < b.brickCoord;
    });

  size_t idx = 0;
  while(idx < entries.size()) {
    std::vector<size_t> batch;
    batch.reserve(MaxBricksPerCluster);
    int32_t minBx = entries[idx].brickCoord.x * 4;
    int32_t minBy = entries[idx].brickCoord.y * 4;
    int32_t minBz = entries[idx].brickCoord.z * 4;
    int32_t maxBx = minBx;
    int32_t maxBy = minBy;
    int32_t maxBz = minBz;
    batch.push_back(idx++);

    while(idx < entries.size() && batch.size() < MaxBricksPerCluster) {
      const int32_t vx = entries[idx].brickCoord.x * 4;
      const int32_t vy = entries[idx].brickCoord.y * 4;
      const int32_t vz = entries[idx].brickCoord.z * 4;
      const int32_t nMinX = std::min(minBx, vx), nMaxX = std::max(maxBx, vx);
      const int32_t nMinY = std::min(minBy, vy), nMaxY = std::max(maxBy, vy);
      const int32_t nMinZ = std::min(minBz, vz), nMaxZ = std::max(maxBz, vz);
      if(uint32_t(nMaxX - nMinX) > MaxGridCoord ||
         uint32_t(nMaxY - nMinY) > MaxGridCoord ||
         uint32_t(nMaxZ - nMinZ) > MaxGridCoord)
        break;
      minBx = nMinX; maxBx = nMaxX;
      minBy = nMinY; maxBy = nMaxY;
      minBz = nMinZ; maxBz = nMaxZ;
      batch.push_back(idx++);
      }

    VoxelCluster vc {};
    vc.level        = level;
    vc.material     = material;
    vc.refinedGroup = refinedGroup;
    vc.parentGroup  = 0u; // assigned when parent level groups are built
    vc.voxelSizeCm  = voxelSizeCm;
    // Quantize cluster origin to posStep so GPU decoding via qOrigin * posStep is exact.
    const float rawOx = gridOriginCm[0] + float(minBx) * voxelSizeCm;
    const float rawOy = gridOriginCm[1] + float(minBy) * voxelSizeCm;
    const float rawOz = gridOriginCm[2] + float(minBz) * voxelSizeCm;
    vc.originCm[0] = ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(rawOx, posStep), posStep);
    vc.originCm[1] = ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(rawOy, posStep), posStep);
    vc.originCm[2] = ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(rawOz, posStep), posStep);
    vc.bounds = {{0.f, 0.f, 0.f}, -1.f};

    uint64_t rSum = 0, gSum = 0, bSum = 0, aSum = 0;
    vc.bricks.reserve(batch.size());
    for(size_t bi : batch) {
      Brick b = std::move(entries[bi].brick);
      b.bx = uint8_t(entries[bi].brickCoord.x * 4 - minBx);
      b.by = uint8_t(entries[bi].brickCoord.y * 4 - minBy);
      b.bz = uint8_t(entries[bi].brickCoord.z * 4 - minBz);
      vc.bounds = mergeSpheres(vc.bounds, brickBounds(vc.originCm, voxelSizeCm, b));
      rSum += b.baseAlbedo[0];
      gSum += b.baseAlbedo[1];
      bSum += b.baseAlbedo[2];
      aSum += b.baseOpenness;
      vc.bricks.push_back(std::move(b));
      }
    const uint64_t cnt = std::max<uint64_t>(1u, vc.bricks.size());
    vc.baseColor = uint32_t(rSum / cnt) |
                   (uint32_t(gSum / cnt) << 8u) |
                   (uint32_t(bSum / cnt) << 16u) |
                   (uint32_t(aSum / cnt) << 24u);
    outClusters.push_back(std::move(vc));
    }
  }

} // namespace

uint8_t encodeOctNormal4x2(const ClusterLod::Point& n) {
  const auto u = normalize3(n);
  const float invL1 = 1.f / (std::fabs(u[0]) + std::fabs(u[1]) + std::fabs(u[2]));
  float ox = u[0] * invL1;
  float oy = u[1] * invL1;
  if(u[2] < 0.f) {
    const float sx = (ox >= 0.f) ? 1.f : -1.f;
    const float sy = (oy >= 0.f) ? 1.f : -1.f;
    const float nx = (1.f - std::fabs(oy)) * sx;
    const float ny = (1.f - std::fabs(ox)) * sy;
    ox = nx;
    oy = ny;
    }
  const uint32_t qx = uint32_t(std::clamp(std::floor((double(ox) * 0.5 + 0.5) * 15.0 + 0.5), 0.0, 15.0));
  const uint32_t qy = uint32_t(std::clamp(std::floor((double(oy) * 0.5 + 0.5) * 15.0 + 0.5), 0.0, 15.0));
  return uint8_t((qx & 0xFu) | ((qy & 0xFu) << 4u));
  }

ClusterLod::Point decodeOctNormal4x2(uint8_t packed) {
  const float ox = (float(packed & 0xFu) / 15.f) * 2.f - 1.f;
  const float oy = (float((packed >> 4u) & 0xFu) / 15.f) * 2.f - 1.f;
  const float oz = 1.f - std::fabs(ox) - std::fabs(oy);
  float x = ox, y = oy;
  if(oz < 0.f) {
    const float sx = (ox >= 0.f) ? 1.f : -1.f;
    const float sy = (oy >= 0.f) ? 1.f : -1.f;
    x = (1.f - std::fabs(oy)) * sx;
    y = (1.f - std::fabs(ox)) * sy;
    }
  return normalize3({x, y, oz});
  }

uint16_t packVoxelAttr(uint8_t oct4x2, int lumaDeltaSigned, uint8_t openness4) {
  const uint32_t ld = uint32_t(std::clamp(lumaDeltaSigned + 8, 0, 15));
  const uint32_t op = uint32_t(openness4 & 0xFu);
  return uint16_t(uint32_t(oct4x2) | (ld << 8u) | (op << 12u));
  }

void unpackVoxelAttr(uint16_t packed, uint8_t& oct4x2Out, int& lumaDeltaOut, uint8_t& openness4Out) {
  oct4x2Out    = uint8_t(packed & 0xFFu);
  lumaDeltaOut = int((packed >> 8u) & 0xFu) - 8;
  openness4Out = uint8_t((packed >> 12u) & 0xFu);
  }

uint32_t voxelRank(uint64_t occMask, uint32_t voxelIdx) {
  if(voxelIdx == 0u)
    return 0u;
  const uint64_t belowMask = (voxelIdx >= 64u) ? ~0ull : ((1ull << voxelIdx) - 1ull);
  return uint32_t(std::popcount(occMask & belowMask));
  }

BuildResult buildFoliageVoxels(const ClusterLod::Graph& graph, const BuildOptions& options) {
  BuildResult result;
  result.graph = graph;

  if(graph.clusters.empty() || options.materialIsFoliage.empty() || options.levelCount == 0u)
    return result;

  const uint32_t levelCount = std::min<uint32_t>(options.levelCount, MaxVoxelLevels);
  const float posStep       = (options.positionStep > 0.f && std::isfinite(options.positionStep))
                                ? options.positionStep
                                : ClusterPages::MinObjectPositionStep;
  // Snap base voxel size to a positive multiple of posStep so brick corners stay lattice-exact.
  const float baseVoxelCm   = std::max(posStep, std::floor(options.baseVoxelSizeCm / posStep + 0.5f) * posStep);
  const float errMult       = (options.transitionErrorMult > 0.f && std::isfinite(options.transitionErrorMult))
                                ? options.transitionErrorMult
                                : 1.0f;
  const float v0CutErrCm    = baseVoxelCm * errMult;
  const uint32_t maxTriPerGrp = std::max<uint32_t>(1u, options.maxTriClustersPerGroup);

  // Prune coarse foliage triangle clusters whose ownError >= v0CutErrCm so V0 voxels replace them
  // cleanly right at errorCm = v0CutErrCm (exact watertight cut: ownErr < v0CutErrCm <= parErr).
  result.graph.clusters.clear();
  result.graph.clusters.reserve(graph.clusters.size());
  for(const auto& c : graph.clusters) {
    const bool isFol = (c.material < options.materialIsFoliage.size() && options.materialIsFoliage[c.material] != 0u);
    if(isFol) {
      const float ownErr = (c.refinedGroup == ClusterLod::NoGroup) ? 0.f : graph.groups[c.refinedGroup].errorCm;
      if(ownErr >= v0CutErrCm)
        continue;
      }
    result.graph.clusters.push_back(c);
    }

  // Find max surviving triangle cluster level so voxel levels cleanly sit above triangles.
  uint32_t maxTriLevel = 0u;
  ClusterLod::Point meshBMin = {Infinity, Infinity, Infinity};
  ClusterLod::Point meshBMax = {-Infinity, -Infinity, -Infinity};
  for(const auto& c : result.graph.clusters) {
    maxTriLevel = std::max(maxTriLevel, c.level);
    for(size_t a = 0; a < 3u; ++a) {
      meshBMin[a] = std::min(meshBMin[a], c.bounds.center[a]);
      meshBMax[a] = std::max(meshBMax[a], c.bounds.center[a]);
      }
    }

  result.levelMetrics.resize(levelCount);
  for(uint32_t lvl = 0; lvl < levelCount; ++lvl)
    result.levelMetrics[lvl].voxelSizeCm = baseVoxelCm * float(1u << lvl);

  // Process each foliage material independently (strict isolation from bark/trunk!).
  for(uint32_t mat = 0; mat < options.materialIsFoliage.size(); ++mat) {
    if(options.materialIsFoliage[mat] == 0u)
      continue;

    // 1. Collect frontier foliage triangle clusters (ownErr < v0CutErrCm <= parErr) and L0 clusters.
    std::vector<uint32_t> terminalClusters;
    std::vector<uint32_t> l0Clusters;
    ClusterLod::Point matMin = {Infinity, Infinity, Infinity};
    for(uint32_t ci = 0; ci < result.graph.clusters.size(); ++ci) {
      const auto& c = result.graph.clusters[ci];
      if(c.material != mat)
        continue;
      if(c.level == 0u) {
        l0Clusters.push_back(ci);
        for(uint32_t vi = 0; vi < c.vertexCount; ++vi) {
          const auto& p = result.graph.vertices[result.graph.vertexIndices[c.vertexOffset + vi]].position;
          for(size_t a = 0; a < 3u; ++a)
            matMin[a] = std::min(matMin[a], p[a]);
          }
        }
      const float parErr = (c.parentGroup < result.graph.groups.size()) ? result.graph.groups[c.parentGroup].errorCm : Infinity;
      if(parErr >= v0CutErrCm)
        terminalClusters.push_back(ci);
      }
    if(terminalClusters.empty() || l0Clusters.empty())
      continue;

    // Snap global grid origin to posStep so all voxel coordinates are exact on the position lattice.
    const ClusterLod::Point gridOrigin = {
      ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(matMin[0], posStep), posStep),
      ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(matMin[1], posStep), posStep),
      ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(matMin[2], posStep), posStep),
      };

    // 2. Partition frontier foliage triangle clusters into Morton-ordered spatial transition groups G_v0_k.
    std::sort(terminalClusters.begin(), terminalClusters.end(), [&](uint32_t a, uint32_t b) {
      const uint32_t ma = morton3D(result.graph.clusters[a].bounds.center, meshBMin, meshBMax);
      const uint32_t mb = morton3D(result.graph.clusters[b].bounds.center, meshBMin, meshBMax);
      if(ma != mb) return ma < mb;
      return a < b;
      });

    struct TransGroupInfo {
      uint32_t              groupId = 0u;
      std::vector<uint32_t> triClusters;
      ClusterLod::Sphere    bounds {{0.f, 0.f, 0.f}, -1.f};
      };
    std::vector<TransGroupInfo> v0Groups;
    for(size_t start = 0; start < terminalClusters.size(); start += maxTriPerGrp) {
      const size_t end = std::min(terminalClusters.size(), start + maxTriPerGrp);
      TransGroupInfo tg {};
      tg.groupId = uint32_t(result.graph.groups.size());
      for(size_t k = start; k < end; ++k) {
        const uint32_t ci = terminalClusters[k];
        auto& c = result.graph.clusters[ci];
        tg.triClusters.push_back(ci);
        tg.bounds = mergeSpheres(tg.bounds, c.bounds);
        c.parentGroup = tg.groupId;
        }
      result.graph.groups.push_back(ClusterLod::Group{tg.bounds, v0CutErrCm});
      v0Groups.push_back(std::move(tg));
      }

    // Helper: assign a world position to its closest spatial transition group G_v0_k.
    auto nearestV0Group = [&](const ClusterLod::Point& p) -> uint32_t {
      uint32_t bestIdx = 0u;
      double   bestD2  = Infinity;
      for(uint32_t gi = 0; gi < v0Groups.size(); ++gi) {
        const auto& c = v0Groups[gi].bounds.center;
        const double dx = double(p[0]) - double(c[0]);
        const double dy = double(p[1]) - double(c[1]);
        const double dz = double(p[2]) - double(c[2]);
        const double d2 = dx * dx + dy * dy + dz * dz;
        if(d2 < bestD2) {
          bestD2  = d2;
          bestIdx = gi;
          }
        }
      return bestIdx;
      };

    // 3. Surface-voxelize all L0 foliage triangles into V0 grid (area-weighted + 3-axis Beer-Lambert).
    const TextureSample* matTex = (mat < options.materialTextures.size() && !options.materialTextures[mat].rgba8.empty())
                                    ? &options.materialTextures[mat]
                                    : nullptr;
    std::map<Int3, VoxelAccum> v0Grid;
    double l0AreaSum = 0.0;
    double l0LumaAreaSum = 0.0;

    for(uint32_t ci : l0Clusters) {
      const auto& c = result.graph.clusters[ci];
      for(uint32_t ti = 0; ti < c.triangleCount; ++ti) {
        const uint32_t i0 = result.graph.vertexIndices[c.vertexOffset + result.graph.indices[c.indexOffset + ti * 3u + 0u]];
        const uint32_t i1 = result.graph.vertexIndices[c.vertexOffset + result.graph.indices[c.indexOffset + ti * 3u + 1u]];
        const uint32_t i2 = result.graph.vertexIndices[c.vertexOffset + result.graph.indices[c.indexOffset + ti * 3u + 2u]];
        const auto& v0 = result.graph.vertices[i0];
        const auto& v1 = result.graph.vertices[i1];
        const auto& v2 = result.graph.vertices[i2];

        const double e1x = double(v1.position[0]) - double(v0.position[0]);
        const double e1y = double(v1.position[1]) - double(v0.position[1]);
        const double e1z = double(v1.position[2]) - double(v0.position[2]);
        const double e2x = double(v2.position[0]) - double(v0.position[0]);
        const double e2y = double(v2.position[1]) - double(v0.position[1]);
        const double e2z = double(v2.position[2]) - double(v0.position[2]);
        const double e3x = double(v2.position[0]) - double(v1.position[0]);
        const double e3y = double(v2.position[1]) - double(v1.position[1]);
        const double e3z = double(v2.position[2]) - double(v1.position[2]);

        const double cx = e1y * e2z - e1z * e2y;
        const double cy = e1z * e2x - e1x * e2z;
        const double cz = e1x * e2y - e1y * e2x;
        const double area = 0.5 * std::sqrt(cx * cx + cy * cy + cz * cz);
        if(!(area > 1e-12))
          continue;

        const double maxEdge = std::max({
          std::sqrt(e1x * e1x + e1y * e1y + e1z * e1z),
          std::sqrt(e2x * e2x + e2y * e2y + e2z * e2z),
          std::sqrt(e3x * e3x + e3y * e3y + e3z * e3z),
          });
        const uint32_t subN = std::clamp(uint32_t(std::ceil(maxEdge / (0.5 * double(baseVoxelCm)))), 1u, 12u);
        const uint32_t sampleCount = subN * subN;
        const double   sampleArea  = area / double(sampleCount);

        auto unpackColor = [](uint32_t rgba, std::array<float, 3>& linRgb, float& alpha) {
          linRgb[0] = srgbToLinear(float(rgba & 0xFFu) / 255.f);
          linRgb[1] = srgbToLinear(float((rgba >> 8u) & 0xFFu) / 255.f);
          linRgb[2] = srgbToLinear(float((rgba >> 16u) & 0xFFu) / 255.f);
          alpha     = float((rgba >> 24u) & 0xFFu) / 255.f;
          };
        std::array<float, 3> c0Lin {}, c1Lin {}, c2Lin {};
        float a0 = 1.f, a1 = 1.f, a2 = 1.f;
        unpackColor(v0.color, c0Lin, a0);
        unpackColor(v1.color, c1Lin, a1);
        unpackColor(v2.color, c2Lin, a2);

        const uint16_t triBone = (!graph.skin.empty() && i0 < graph.skin.size())
                                   ? ((graph.skin[i0].weight >= 128u) ? graph.skin[i0].first : graph.skin[i0].second)
                                   : uint16_t(NoBone);

        const ClusterLod::Point centroid = {
          float((double(v0.position[0]) + double(v1.position[0]) + double(v2.position[0])) / 3.0),
          float((double(v0.position[1]) + double(v1.position[1]) + double(v2.position[1])) / 3.0),
          float((double(v0.position[2]) + double(v1.position[2]) + double(v2.position[2])) / 3.0),
          };
        const uint32_t triOwnerV0 = nearestV0Group(centroid);

        // Stratified regular sub-triangle barycentric grid (exact area partition into subN^2 sub-triangles).
        for(uint32_t r = 0; r < subN; ++r) {
          for(uint32_t col = 0; col < 2u * r + 1u; ++col) {
            const uint32_t s = col / 2u;
            double b1 = 0.0, b2 = 0.0;
            if((col & 1u) == 0u) {
              b1 = (double(r) + 2.0 / 3.0) / double(subN);
              b2 = (double(s) + 1.0 / 3.0) / double(subN);
              } else {
              b1 = (double(r) + 1.0 / 3.0) / double(subN);
              b2 = (double(s) + 2.0 / 3.0) / double(subN);
              }
            const double w2 = b2;
            const double w1 = b1 - b2;
            const double w0 = 1.0 - b1;

            const ClusterLod::Point pos = {
              float(w0 * double(v0.position[0]) + w1 * double(v1.position[0]) + w2 * double(v2.position[0])),
              float(w0 * double(v0.position[1]) + w1 * double(v1.position[1]) + w2 * double(v2.position[1])),
              float(w0 * double(v0.position[2]) + w1 * double(v1.position[2]) + w2 * double(v2.position[2])),
              };
            const ClusterLod::Point nrm = normalize3({
              float(w0 * double(v0.normal[0]) + w1 * double(v1.normal[0]) + w2 * double(v2.normal[0])),
              float(w0 * double(v0.normal[1]) + w1 * double(v1.normal[1]) + w2 * double(v2.normal[1])),
              float(w0 * double(v0.normal[2]) + w1 * double(v1.normal[2]) + w2 * double(v2.normal[2])),
              });
            const float u = float(w0 * double(v0.uv[0]) + w1 * double(v1.uv[0]) + w2 * double(v2.uv[0]));
            const float v = float(w0 * double(v0.uv[1]) + w1 * double(v1.uv[1]) + w2 * double(v2.uv[1]));
            std::array<float, 3> linRgb = {
              float(w0 * double(c0Lin[0]) + w1 * double(c1Lin[0]) + w2 * double(c2Lin[0])),
              float(w0 * double(c0Lin[1]) + w1 * double(c1Lin[1]) + w2 * double(c2Lin[1])),
              float(w0 * double(c0Lin[2]) + w1 * double(c1Lin[2]) + w2 * double(c2Lin[2])),
              };
            if(matTex) {
              const auto texLin = sampleTextureLinear(*matTex, u, v);
              linRgb[0] *= texLin[0];
              linRgb[1] *= texLin[1];
              linRgb[2] *= texLin[2];
              }
            const float open = float(w0 * double(a0) + w1 * double(a1) + w2 * double(a2));

            const Int3 gc {
              int32_t(std::floor((double(pos[0]) - double(gridOrigin[0])) / double(baseVoxelCm))),
              int32_t(std::floor((double(pos[1]) - double(gridOrigin[1])) / double(baseVoxelCm))),
              int32_t(std::floor((double(pos[2]) - double(gridOrigin[2])) / double(baseVoxelCm))),
              };
            VoxelAccum& acc = v0Grid[gc];
            acc.areaSum      += sampleArea;
            acc.projX        += sampleArea * std::fabs(double(nrm[0]));
            acc.projY        += sampleArea * std::fabs(double(nrm[1]));
            acc.projZ        += sampleArea * std::fabs(double(nrm[2]));
            acc.albedoLin[0] += sampleArea * double(linRgb[0]);
            acc.albedoLin[1] += sampleArea * double(linRgb[1]);
            acc.albedoLin[2] += sampleArea * double(linRgb[2]);
            acc.normalSum[0] += sampleArea * double(nrm[0]);
            acc.normalSum[1] += sampleArea * double(nrm[1]);
            acc.normalSum[2] += sampleArea * double(nrm[2]);
            acc.opennessSum  += sampleArea * double(open);
            if(sampleArea > acc.ownerWeight) {
              acc.ownerWeight = sampleArea;
              acc.ownerHint   = triOwnerV0;
              }
            if(triBone != NoBone && sampleArea > acc.boneWeight) {
              acc.boneWeight = sampleArea;
              acc.boneId     = triBone;
              }
            l0AreaSum     += sampleArea;
            l0LumaAreaSum += sampleArea * double(linearLuma(linRgb));
            }
          }
        }
      }

    if(v0Grid.empty())
      continue;

    // Finalize V0 optical coverage via Beer-Lambert law per voxel.
    const double v0FaceArea = double(baseVoxelCm) * double(baseVoxelCm);
    for(auto& [gc, acc] : v0Grid) {
      acc.covX = 1.0 - std::exp(-acc.projX / v0FaceArea);
      acc.covY = 1.0 - std::exp(-acc.projY / v0FaceArea);
      acc.covZ = 1.0 - std::exp(-acc.projZ / v0FaceArea);
      }

    const double refLinearLuma = (l0AreaSum > 0.0) ? (l0LumaAreaSum / l0AreaSum) : 0.0;

    // 4. Build hierarchical voxel levels V0 .. V_{levelCount-1}.
    std::map<Int3, VoxelAccum> curGrid = std::move(v0Grid);
    std::vector<uint32_t> prevLevelClusterIndices;

    for(uint32_t lvl = 0; lvl < levelCount; ++lvl) {
      const float voxelSizeCm = baseVoxelCm * float(1u << lvl);
      const uint32_t clusterLevel = maxTriLevel + 1u + lvl;

      // Group voxels into 4x4x4 bricks.
      std::map<Int3, std::array<const VoxelAccum*, 64>> brickCells;
      for(const auto& [gc, acc] : curGrid) {
        const Int3 bc {floorDiv4(gc.x), floorDiv4(gc.y), floorDiv4(gc.z)};
        const uint32_t lx = uint32_t(gc.x - bc.x * 4);
        const uint32_t ly = uint32_t(gc.y - bc.y * 4);
        const uint32_t lz = uint32_t(gc.z - bc.z * 4);
        brickCells[bc][lx | (ly << 2u) | (lz << 4u)] = &acc;
        }

      // Build binarized bricks and collect binary mask map for quality telemetry.
      std::vector<BuiltBrickEntry> levelBricks;
      levelBricks.reserve(brickCells.size());
      std::map<Int3, uint64_t> binaryMasks;
      uint32_t occupiedSum = 0u;
      for(const auto& [bc, cells] : brickCells) {
        BuiltBrickEntry bEntry {};
        if(buildBrickFromCellMap(bc, cells, options.baseRoughness, bEntry)) {
          occupiedSum += uint32_t(std::popcount(bEntry.brick.occMask));
          binaryMasks.emplace(bc, bEntry.brick.occMask);
          levelBricks.push_back(std::move(bEntry));
          }
        }

      const auto q = evaluateLevelQuality(curGrid, binaryMasks, refLinearLuma);
      result.levelMetrics[lvl].brickCount        += uint32_t(levelBricks.size());
      result.levelMetrics[lvl].occupiedVoxels    += occupiedSum;
      result.levelMetrics[lvl].porosityDiffPp     = std::max(result.levelMetrics[lvl].porosityDiffPp, q.maxAxisDiffPp);
      result.levelMetrics[lvl].linearToneDiffPct  = std::max(result.levelMetrics[lvl].linearToneDiffPct, q.linearToneDiffPct);

      // Partition into spatial refinedGroups:
      //   lvl == 0: use v0Groups (whose children are terminal triangle clusters).
      //   lvl >  0: create new groups from prevLevelClusterIndices (<= 8 voxel clusters per group).
      std::vector<uint32_t> curLevelClusterIndices;
      if(lvl == 0u) {
        std::vector<std::vector<BuiltBrickEntry>> byV0Group(v0Groups.size());
        for(auto& be : levelBricks) {
          const uint32_t gi = (be.ownerGroup < v0Groups.size()) ? be.ownerGroup : 0u;
          byV0Group[gi].push_back(std::move(be));
          }
        // Guarantee no v0Group is left without a V0 voxel parent (prevents holes on ultra-sparse groups).
        for(uint32_t gi = 0; gi < v0Groups.size(); ++gi) {
          if(byV0Group[gi].empty()) {
            // Synthesize a 1-voxel representative brick at the group's centroid.
            const auto& cPos = v0Groups[gi].bounds.center;
            const Int3 gc {
              int32_t(std::floor((double(cPos[0]) - double(gridOrigin[0])) / double(voxelSizeCm))),
              int32_t(std::floor((double(cPos[1]) - double(gridOrigin[1])) / double(voxelSizeCm))),
              int32_t(std::floor((double(cPos[2]) - double(gridOrigin[2])) / double(voxelSizeCm))),
              };
            const Int3 bc {floorDiv4(gc.x), floorDiv4(gc.y), floorDiv4(gc.z)};
            const uint32_t lx = uint32_t(gc.x - bc.x * 4);
            const uint32_t ly = uint32_t(gc.y - bc.y * 4);
            const uint32_t lz = uint32_t(gc.z - bc.z * 4);
            const uint32_t vIdx = lx | (ly << 2u) | (lz << 4u);
            BuiltBrickEntry syn {};
            syn.brickCoord = bc;
            syn.ownerGroup = gi;
            syn.brick.occMask = 1ull << vIdx;
            syn.brick.baseNormalOct = uint16_t(ClusterPages::encodeOctNormal8x2({0.f, 1.f, 0.f}));
            syn.brick.roughnessToksvig = floatToUnorm8(options.baseRoughness);
            syn.brick.voxelAttrs.push_back(packVoxelAttr(encodeOctNormal4x2({0.f, 1.f, 0.f}), 0, 15u));
            byV0Group[gi].push_back(std::move(syn));
            }
          const size_t before = result.voxelClusters.size();
          packBricksIntoClusters(byV0Group[gi], gridOrigin, voxelSizeCm, posStep,
                                 mat, clusterLevel, v0Groups[gi].groupId,
                                 meshBMin, meshBMax, result.voxelClusters);
          for(size_t ci = before; ci < result.voxelClusters.size(); ++ci) {
            // Expand G_v0_k bounds to enclose both triangle children and V0 voxel parents.
            result.graph.groups[v0Groups[gi].groupId].bounds =
              mergeSpheres(result.graph.groups[v0Groups[gi].groupId].bounds, result.voxelClusters[ci].bounds);
            curLevelClusterIndices.push_back(uint32_t(ci));
            }
          }
        } else {
        // Group previous level's voxel clusters into spatial parent groups (<= 8 voxel clusters per group,
        // guarantees each streaming group stays well under 64 KiB!).
        constexpr size_t MaxVoxelClustersPerGroup = 8u;
        std::sort(prevLevelClusterIndices.begin(), prevLevelClusterIndices.end(), [&](uint32_t a, uint32_t b) {
          const uint32_t ma = morton3D(result.voxelClusters[a].bounds.center, meshBMin, meshBMax);
          const uint32_t mb = morton3D(result.voxelClusters[b].bounds.center, meshBMin, meshBMax);
          if(ma != mb) return ma < mb;
          return a < b;
          });

        std::vector<uint32_t> parentGroupIds;
        std::vector<ClusterLod::Point> parentGroupCenters;
        // On the final level (lvl == levelCount - 1), collapse into a single root group if small enough.
        const size_t stride = (lvl + 1u == levelCount && prevLevelClusterIndices.size() <= MaxVoxelClustersPerGroup)
                                ? std::max<size_t>(1u, prevLevelClusterIndices.size())
                                : MaxVoxelClustersPerGroup;
        for(size_t start = 0; start < prevLevelClusterIndices.size(); start += stride) {
          const size_t end = std::min(prevLevelClusterIndices.size(), start + stride);
          const uint32_t gid = uint32_t(result.graph.groups.size());
          ClusterLod::Sphere gBounds {{0.f, 0.f, 0.f}, -1.f};
          float maxChildOwnErr = 0.f;
          for(size_t k = start; k < end; ++k) {
            auto& childVc = result.voxelClusters[prevLevelClusterIndices[k]];
            childVc.parentGroup = gid;
            gBounds = mergeSpheres(gBounds, childVc.bounds);
            if(childVc.refinedGroup != ClusterLod::NoGroup)
              maxChildOwnErr = std::max(maxChildOwnErr, result.graph.groups[childVc.refinedGroup].errorCm);
            }
          const float errCm = std::max(voxelSizeCm * errMult, maxChildOwnErr + 0.01f);
          result.graph.groups.push_back(ClusterLod::Group{gBounds, errCm});
          parentGroupIds.push_back(gid);
          parentGroupCenters.push_back(gBounds.center);
          }

        // Assign each brick at this level to its closest parent group.
        std::vector<std::vector<BuiltBrickEntry>> byParent(parentGroupIds.size());
        for(auto& be : levelBricks) {
          const ClusterLod::Point bcPos = {
            gridOrigin[0] + (float(be.brickCoord.x) * 4.f + 2.f) * voxelSizeCm,
            gridOrigin[1] + (float(be.brickCoord.y) * 4.f + 2.f) * voxelSizeCm,
            gridOrigin[2] + (float(be.brickCoord.z) * 4.f + 2.f) * voxelSizeCm,
            };
          uint32_t bestGi = 0u;
          double   bestD2 = Infinity;
          for(uint32_t gi = 0; gi < parentGroupCenters.size(); ++gi) {
            const double dx = double(bcPos[0]) - double(parentGroupCenters[gi][0]);
            const double dy = double(bcPos[1]) - double(parentGroupCenters[gi][1]);
            const double dz = double(bcPos[2]) - double(parentGroupCenters[gi][2]);
            const double d2 = dx * dx + dy * dy + dz * dz;
            if(d2 < bestD2) {
              bestD2 = d2;
              bestGi = gi;
              }
            }
          byParent[bestGi].push_back(std::move(be));
          }

        for(uint32_t gi = 0; gi < parentGroupIds.size(); ++gi) {
          if(byParent[gi].empty()) {
            const auto& cPos = parentGroupCenters[gi];
            const Int3 gc {
              int32_t(std::floor((double(cPos[0]) - double(gridOrigin[0])) / double(voxelSizeCm))),
              int32_t(std::floor((double(cPos[1]) - double(gridOrigin[1])) / double(voxelSizeCm))),
              int32_t(std::floor((double(cPos[2]) - double(gridOrigin[2])) / double(voxelSizeCm))),
              };
            const Int3 bc {floorDiv4(gc.x), floorDiv4(gc.y), floorDiv4(gc.z)};
            const uint32_t lx = uint32_t(gc.x - bc.x * 4);
            const uint32_t ly = uint32_t(gc.y - bc.y * 4);
            const uint32_t lz = uint32_t(gc.z - bc.z * 4);
            BuiltBrickEntry syn {};
            syn.brickCoord = bc;
            syn.brick.occMask = 1ull << (lx | (ly << 2u) | (lz << 4u));
            syn.brick.baseNormalOct = uint16_t(ClusterPages::encodeOctNormal8x2({0.f, 1.f, 0.f}));
            syn.brick.roughnessToksvig = floatToUnorm8(options.baseRoughness);
            syn.brick.voxelAttrs.push_back(packVoxelAttr(encodeOctNormal4x2({0.f, 1.f, 0.f}), 0, 15u));
            byParent[gi].push_back(std::move(syn));
            }
          const size_t before = result.voxelClusters.size();
          packBricksIntoClusters(byParent[gi], gridOrigin, voxelSizeCm, posStep,
                                 mat, clusterLevel, parentGroupIds[gi],
                                 meshBMin, meshBMax, result.voxelClusters);
          for(size_t ci = before; ci < result.voxelClusters.size(); ++ci) {
            result.graph.groups[parentGroupIds[gi]].bounds =
              mergeSpheres(result.graph.groups[parentGroupIds[gi]].bounds, result.voxelClusters[ci].bounds);
            curLevelClusterIndices.push_back(uint32_t(ci));
            }
          }
        }

      result.levelMetrics[lvl].clusterCount += uint32_t(curLevelClusterIndices.size());
      prevLevelClusterIndices = std::move(curLevelClusterIndices);

      if(lvl + 1u < levelCount) {
        auto nextGrid = downsampleGrid2x(curGrid);
        if(nextGrid.empty())
          break;
        curGrid = std::move(nextGrid);
        }
      }

    // 5. Assign terminal group (errorCm = +Infinity) to the coarsest voxel level so it lands in Root Page!
    if(!prevLevelClusterIndices.empty()) {
      const uint32_t termGid = uint32_t(result.graph.groups.size());
      ClusterLod::Sphere termBounds {{0.f, 0.f, 0.f}, -1.f};
      for(uint32_t ci : prevLevelClusterIndices) {
        result.voxelClusters[ci].parentGroup = termGid;
        termBounds = mergeSpheres(termBounds, result.voxelClusters[ci].bounds);
        }
      result.graph.groups.push_back(ClusterLod::Group{termBounds, Infinity});
      }
    }

  return result;
  }

void encodeVoxelClusterToWords(const VoxelCluster& vc,
                               float posStep,
                               std::span<const ClusterPages::TreeBone> rigBones,
                               float matWindPadCm,
                               ClusterPages::InPageCluster& headerOut,
                               std::vector<uint32_t>& brickWordsOut,
                               std::vector<uint32_t>& attrWordsOut) {
  if(vc.bricks.empty() || vc.bricks.size() > MaxBricksPerCluster ||
     vc.material > 0xFFFFu || vc.level > 0x7Fu ||
     !(vc.voxelSizeCm > 0.f) || !std::isfinite(vc.voxelSizeCm))
    throw std::runtime_error("ClusterVoxels::encodeVoxelClusterToWords: invalid voxel cluster limits");

  const int32_t qx = ClusterPages::quantizeCoord(vc.originCm[0], posStep);
  const int32_t qy = ClusterPages::quantizeCoord(vc.originCm[1], posStep);
  const int32_t qz = ClusterPages::quantizeCoord(vc.originCm[2], posStep);
  const ClusterLod::Point qOriginCm = {
    ClusterPages::dequantizeCoord(qx, posStep),
    ClusterPages::dequantizeCoord(qy, posStep),
    ClusterPages::dequantizeCoord(qz, posStep),
    };

  brickWordsOut.clear();
  brickWordsOut.reserve(vc.bricks.size() * BrickHeaderWords);
  std::vector<uint16_t> flatAttrs;

  ClusterLod::Sphere bounds {{0.f, 0.f, 0.f}, -1.f};
  bool anyBone = false;

  for(const auto& b : vc.bricks) {
    if(b.occMask == 0u || b.bx > MaxGridCoord || b.by > MaxGridCoord || b.bz > MaxGridCoord)
      throw std::runtime_error("ClusterVoxels::encodeVoxelClusterToWords: invalid brick mask or coordinates");
    const uint32_t occCount = uint32_t(std::popcount(b.occMask));
    if(b.voxelAttrs.size() != occCount)
      throw std::runtime_error("ClusterVoxels::encodeVoxelClusterToWords: voxelAttrs size mismatch");
    if(flatAttrs.size() + occCount > 0xFFFFu)
      throw std::runtime_error("ClusterVoxels::encodeVoxelClusterToWords: total occupied voxels exceed uint16");

    const uint16_t attrStart = uint16_t(flatAttrs.size());
    flatAttrs.insert(flatAttrs.end(), b.voxelAttrs.begin(), b.voxelAttrs.end());

    const uint16_t boneId = (b.boneId < ClusterPages::MaxTreeBones) ? b.boneId : uint16_t(NoBone);
    if(boneId != NoBone)
      anyBone = true;

    const uint32_t w0 = uint32_t(b.occMask & 0xFFFFFFFFull);
    const uint32_t w1 = uint32_t(b.occMask >> 32u);
    const uint32_t w2 = (uint32_t(b.bx) & 0x3Fu) |
                        ((uint32_t(b.by) & 0x3Fu) << 6u) |
                        ((uint32_t(b.bz) & 0x3Fu) << 12u) |
                        ((uint32_t(boneId) & 0xFFFu) << 18u) |
                        ((uint32_t(b.flags) & 0x3u) << 30u);
    const uint32_t w3 = uint32_t(b.baseAlbedo[0]) |
                        (uint32_t(b.baseAlbedo[1]) << 8u) |
                        (uint32_t(b.baseAlbedo[2]) << 16u) |
                        (uint32_t(b.baseOpenness) << 24u);
    const uint32_t w4 = uint32_t(b.baseNormalOct) |
                        (uint32_t(b.roughnessToksvig) << 16u) |
                        (uint32_t(b.albedoSpread) << 24u);
    const uint32_t w5 = uint32_t(attrStart) |
                        (uint32_t(b.meanCoverage) << 16u);
    brickWordsOut.push_back(w0);
    brickWordsOut.push_back(w1);
    brickWordsOut.push_back(w2);
    brickWordsOut.push_back(w3);
    brickWordsOut.push_back(w4);
    brickWordsOut.push_back(w5);

    auto bSphere = brickBounds(qOriginCm, vc.voxelSizeCm, b);
    float windPad = std::max(0.f, matWindPadCm);
    if(!rigBones.empty() && boneId < rigBones.size()) {
      // Conservative travel over all 8 brick corners for this bone.
      const float x0 = qOriginCm[0] + float(b.bx) * vc.voxelSizeCm;
      const float y0 = qOriginCm[1] + float(b.by) * vc.voxelSizeCm;
      const float z0 = qOriginCm[2] + float(b.bz) * vc.voxelSizeCm;
      const float span = 4.0f * vc.voxelSizeCm;
      const ClusterLod::Skin sk {boneId, boneId, 255u};
      for(uint32_t cm = 0; cm < 8u; ++cm) {
        const ClusterLod::Point corner = {
          x0 + ((cm & 1u) ? span : 0.f),
          y0 + ((cm & 2u) ? span : 0.f),
          z0 + ((cm & 4u) ? span : 0.f),
          };
        windPad = std::max(windPad, ClusterPages::computeTreeWindTravel(rigBones, corner, sk));
        }
      }
    bSphere.radius += windPad;
    bounds = mergeSpheres(bounds, bSphere);
    }

  // Pack 16-bit voxel attributes into 32-bit words (2 attrs per word).
  attrWordsOut.clear();
  attrWordsOut.resize((flatAttrs.size() + 1u) / 2u, 0u);
  for(size_t i = 0; i < flatAttrs.size(); ++i) {
    const uint32_t shift = (i & 1u) ? 16u : 0u;
    attrWordsOut[i >> 1u] |= (uint32_t(flatAttrs[i]) << shift);
    }

  const uint32_t cFlags = ClusterPages::ClusterFlagVoxel |
                          (anyBone ? ClusterPages::ClusterFlagTreeSkin : 0u);

  headerOut = ClusterPages::InPageCluster {};
  headerOut.bounds             = bounds;
  headerOut.qOrigin[0]         = qx;
  headerOut.qOrigin[1]         = qy;
  headerOut.qOrigin[2]         = qz;
  headerOut.materialAndCounts  = (vc.material & 0xFFFFu) |
                                 ((uint32_t(vc.bricks.size()) & 0xFFu) << 16u) |
                                 ((VoxelFormatCompact & 0xFFu) << 24u);
  headerOut.bitCounts          = (vc.level & 0x7Fu) << 25u;
  headerOut.colorBitsAndStride = ((BrickHeaderWords & 0xFFu) << 16u) | ((cFlags & 0xFu) << 28u);
  headerOut.baseColor          = vc.baseColor;
  headerOut.qUvOrigin[0]       = int32_t(brickWordsOut.size() + attrWordsOut.size());
  headerOut.qUvOrigin[1]       = int32_t(flatAttrs.size());
  headerOut.uvStep             = vc.voxelSizeCm;
  }

bool validInPageVoxelCluster(const ClusterPages::InPageCluster& cl,
                             uint32_t groupCount,
                             uint32_t totalWords,
                             std::span<const uint32_t> pageWords) {
  if((cl.clusterFlags() & ClusterPages::ClusterFlagVoxel) == 0u)
    return false;
  const uint32_t brickCount  = cl.vertexCount();
  const uint32_t voxelFormat = cl.triangleCount();
  if(brickCount == 0u || brickCount > MaxBricksPerCluster || voxelFormat != VoxelFormatCompact)
    return false;
  const uint32_t lRef = cl.localRefined();
  const uint32_t lPar = cl.localParent();
  if(lPar >= groupCount || (lRef != NoLocalGroup && lRef >= groupCount))
    return false;
  if(cl.vertexBitStride() != BrickHeaderWords)
    return false;
  if(!std::isfinite(cl.uvStep) || !(cl.uvStep > 0.f))
    return false;
  if(cl.qUvOrigin[0] < 0 || cl.qUvOrigin[1] <= 0)
    return false;
  const uint32_t totalOccVoxels = uint32_t(cl.qUvOrigin[1]);
  const uint32_t brickWordOff   = cl.vertexWordOffset();
  const uint32_t attrWordOff    = cl.indexWordOffset();
  const uint32_t brickWordsNeed = brickCount * BrickHeaderWords;
  const uint32_t attrWordsNeed  = (totalOccVoxels + 1u) / 2u;
  if(brickWordOff > totalWords || brickWordsNeed > totalWords - brickWordOff ||
     attrWordOff > totalWords  || attrWordsNeed  > totalWords - attrWordOff)
    return false;
  if(pageWords.size() < totalWords)
    return false;

  for(uint32_t bi = 0; bi < brickCount; ++bi) {
    const uint32_t base = brickWordOff + bi * BrickHeaderWords;
    const uint64_t mask = uint64_t(pageWords[base + 0u]) | (uint64_t(pageWords[base + 1u]) << 32u);
    if(mask == 0u)
      return false;
    const uint32_t attrStart = pageWords[base + 5u] & 0xFFFFu;
    const uint32_t occCount  = uint32_t(std::popcount(mask));
    if(attrStart > totalOccVoxels || occCount > totalOccVoxels - attrStart)
      return false;
    }
  return true;
  }

bool decodeVoxelCluster(std::span<const uint8_t> pageBytes,
                        uint32_t localClusterIndex,
                        VoxelCluster& out,
                        uint32_t& globalClusterIndexOut) {
  if(pageBytes.size() < sizeof(ClusterPages::InPageHeader) || (pageBytes.size() % 4u) != 0u)
    return false;
  ClusterPages::InPageHeader hdr {};
  std::memcpy(&hdr, pageBytes.data(), sizeof(hdr));
  if(localClusterIndex >= hdr.clusterCount)
    return false;
  const uint32_t totalWords = uint32_t(pageBytes.size() / 4u);
  if(size_t(hdr.groupTableWordOffset) + size_t(hdr.groupCount) * (sizeof(ClusterPages::InPageGroup) / 4u) > totalWords ||
     size_t(hdr.clusterTableWordOffset) + size_t(hdr.clusterCount) * (sizeof(ClusterPages::InPageCluster) / 4u) > totalWords ||
     size_t(hdr.clusterIdsWordOffset) + size_t(hdr.clusterCount) > totalWords)
    return false;

  ClusterPages::InPageCluster cl {};
  std::memcpy(&cl, pageBytes.data() + size_t(hdr.clusterTableWordOffset) * 4u + size_t(localClusterIndex) * sizeof(cl),
              sizeof(cl));
  std::span<const uint32_t> words(reinterpret_cast<const uint32_t*>(pageBytes.data()), totalWords);
  if(!validInPageVoxelCluster(cl, hdr.groupCount, totalWords, words))
    return false;

  uint32_t globalIdx = 0u;
  std::memcpy(&globalIdx, pageBytes.data() + size_t(hdr.clusterIdsWordOffset + localClusterIndex) * 4u, 4u);
  globalClusterIndexOut = globalIdx;

  const uint32_t lRef = cl.localRefined();
  const uint32_t lPar = cl.localParent();
  ClusterPages::InPageGroup parGroup {};
  std::memcpy(&parGroup, pageBytes.data() + size_t(hdr.groupTableWordOffset) * 4u + size_t(lPar) * sizeof(parGroup),
              sizeof(parGroup));
  uint32_t globalRefined = ClusterLod::NoGroup;
  if(lRef != NoLocalGroup) {
    ClusterPages::InPageGroup refGroup {};
    std::memcpy(&refGroup, pageBytes.data() + size_t(hdr.groupTableWordOffset) * 4u + size_t(lRef) * sizeof(refGroup),
                sizeof(refGroup));
    globalRefined = refGroup.globalGroupIndex;
    }

  out = VoxelCluster {};
  out.bounds       = cl.bounds;
  out.level        = cl.level();
  out.material     = cl.material();
  out.refinedGroup = globalRefined;
  out.parentGroup  = parGroup.globalGroupIndex;
  out.originCm[0]  = ClusterPages::dequantizeCoord(cl.qOrigin[0], hdr.positionStep);
  out.originCm[1]  = ClusterPages::dequantizeCoord(cl.qOrigin[1], hdr.positionStep);
  out.originCm[2]  = ClusterPages::dequantizeCoord(cl.qOrigin[2], hdr.positionStep);
  out.voxelSizeCm  = cl.uvStep;
  out.baseColor    = cl.baseColor;

  const uint32_t brickCount   = cl.vertexCount();
  const uint32_t brickWordOff = cl.vertexWordOffset();
  const uint32_t attrWordOff  = cl.indexWordOffset();
  out.bricks.resize(brickCount);

  for(uint32_t bi = 0; bi < brickCount; ++bi) {
    const uint32_t base = brickWordOff + bi * BrickHeaderWords;
    const uint32_t w0 = words[base + 0u];
    const uint32_t w1 = words[base + 1u];
    const uint32_t w2 = words[base + 2u];
    const uint32_t w3 = words[base + 3u];
    const uint32_t w4 = words[base + 4u];
    const uint32_t w5 = words[base + 5u];

    Brick& b = out.bricks[bi];
    b.occMask          = uint64_t(w0) | (uint64_t(w1) << 32u);
    b.bx               = uint8_t(w2 & 0x3Fu);
    b.by               = uint8_t((w2 >> 6u) & 0x3Fu);
    b.bz               = uint8_t((w2 >> 12u) & 0x3Fu);
    b.boneId           = uint16_t((w2 >> 18u) & 0xFFFu);
    b.flags            = uint8_t((w2 >> 30u) & 0x3u);
    b.baseAlbedo[0]    = uint8_t(w3 & 0xFFu);
    b.baseAlbedo[1]    = uint8_t((w3 >> 8u) & 0xFFu);
    b.baseAlbedo[2]    = uint8_t((w3 >> 16u) & 0xFFu);
    b.baseOpenness     = uint8_t((w3 >> 24u) & 0xFFu);
    b.baseNormalOct    = uint16_t(w4 & 0xFFFFu);
    b.roughnessToksvig = uint8_t((w4 >> 16u) & 0xFFu);
    b.albedoSpread     = uint8_t((w4 >> 24u) & 0xFFu);
    b.meanCoverage     = uint8_t((w5 >> 16u) & 0xFFu);

    const uint32_t attrStart = w5 & 0xFFFFu;
    const uint32_t occCount  = uint32_t(std::popcount(b.occMask));
    b.voxelAttrs.resize(occCount);
    for(uint32_t k = 0; k < occCount; ++k) {
      const uint32_t idx   = attrStart + k;
      const uint32_t word  = words[attrWordOff + (idx >> 1u)];
      const uint32_t shift = (idx & 1u) ? 16u : 0u;
      b.voxelAttrs[k] = uint16_t((word >> shift) & 0xFFFFu);
      }
    }
  return true;
  }

size_t appendVoxelProxyToGraph(const VoxelCluster& vc,
                               ClusterLod::Graph& graph,
                               uint32_t parentGroup,
                               uint32_t coarsenThresholdVoxels) {
  if(vc.bricks.empty() || !(vc.voxelSizeCm > 0.f))
    return 0u;

  // Count total occupied voxels and compute tight integer voxel bounds [0..67]^3.
  uint32_t totalOcc = 0u;
  int32_t maxCoord[3] = {0, 0, 0};
  for(const auto& b : vc.bricks) {
    totalOcc += uint32_t(std::popcount(b.occMask));
    maxCoord[0] = std::max(maxCoord[0], int32_t(b.bx) + 4);
    maxCoord[1] = std::max(maxCoord[1], int32_t(b.by) + 4);
    maxCoord[2] = std::max(maxCoord[2], int32_t(b.bz) + 4);
    }
  if(totalOcc == 0u)
    return 0u;

  const uint32_t shift = (totalOcc > coarsenThresholdVoxels) ? 1u : 0u;
  const float cellSize = vc.voxelSizeCm * float(1u << shift);
  const int32_t dimX   = (maxCoord[0] + int32_t(1u << shift) - 1) >> shift;
  const int32_t dimY   = (maxCoord[1] + int32_t(1u << shift) - 1) >> shift;
  const int32_t dimZ   = (maxCoord[2] + int32_t(1u << shift) - 1) >> shift;
  if(dimX <= 0 || dimY <= 0 || dimZ <= 0)
    return 0u;

  std::vector<uint8_t> occ(size_t(dimX) * size_t(dimY) * size_t(dimZ), 0u);
  auto cellAt = [&](int32_t x, int32_t y, int32_t z) -> uint8_t& {
    return occ[(size_t(z) * size_t(dimY) + size_t(y)) * size_t(dimX) + size_t(x)];
    };
  auto isOcc = [&](int32_t x, int32_t y, int32_t z) -> bool {
    if(x < 0 || x >= dimX || y < 0 || y >= dimY || z < 0 || z >= dimZ)
      return false;
    return cellAt(x, y, z) != 0u;
    };

  for(const auto& b : vc.bricks) {
    for(uint32_t vIdx = 0; vIdx < 64u; ++vIdx) {
      if(((b.occMask >> vIdx) & 1ull) == 0ull)
        continue;
      const int32_t x = (int32_t(b.bx) + int32_t(vIdx & 3u)) >> shift;
      const int32_t y = (int32_t(b.by) + int32_t((vIdx >> 2u) & 3u)) >> shift;
      const int32_t z = (int32_t(b.bz) + int32_t((vIdx >> 4u) & 3u)) >> shift;
      if(x >= 0 && x < dimX && y >= 0 && y < dimY && z >= 0 && z < dimZ)
        cellAt(x, y, z) = 1u;
      }
    }

  // Greedy-mesh all 6 exterior face directions into minimal quads (2 triangles per merged quad).
  struct Quad {
    ClusterLod::Point p[4];
    ClusterLod::Point normal;
    };
  std::vector<Quad> quads;

  const int32_t dims[3] = {dimX, dimY, dimZ};
  for(int d = 0; d < 3; ++d) {
    const int u = (d + 1) % 3;
    const int v = (d + 2) % 3;
    const int32_t duSize = dims[u];
    const int32_t dvSize = dims[v];
    std::vector<int8_t> mask(size_t(duSize) * size_t(dvSize), 0);

    for(int32_t slice = -1; slice < dims[d]; ++slice) {
      for(int32_t j = 0; j < dvSize; ++j) {
        for(int32_t i = 0; i < duSize; ++i) {
          int32_t a[3] {}, b[3] {};
          a[d] = slice;     a[u] = i; a[v] = j;
          b[d] = slice + 1; b[u] = i; b[v] = j;
          const bool occA = isOcc(a[0], a[1], a[2]);
          const bool occB = isOcc(b[0], b[1], b[2]);
          mask[size_t(j) * size_t(duSize) + size_t(i)] = (occA == occB) ? int8_t(0) : (occA ? int8_t(1) : int8_t(-1));
          }
        }

      for(int32_t j = 0; j < dvSize; ++j) {
        for(int32_t i = 0; i < duSize; ) {
          const int8_t dir = mask[size_t(j) * size_t(duSize) + size_t(i)];
          if(dir == 0) {
            ++i;
            continue;
            }
          int32_t w = 1;
          while(i + w < duSize && mask[size_t(j) * size_t(duSize) + size_t(i + w)] == dir)
            ++w;
          int32_t h = 1;
          bool grow = true;
          while(j + h < dvSize && grow) {
            for(int32_t k = 0; k < w; ++k) {
              if(mask[size_t(j + h) * size_t(duSize) + size_t(i + k)] != dir) {
                grow = false;
                break;
                }
              }
            if(grow)
              ++h;
            }
          for(int32_t dy = 0; dy < h; ++dy)
            for(int32_t dx = 0; dx < w; ++dx)
              mask[size_t(j + dy) * size_t(duSize) + size_t(i + dx)] = 0;

          int32_t base[3] {};
          base[d] = slice + 1;
          base[u] = i;
          base[v] = j;
          int32_t duVec[3] {}, dvVec[3] {};
          duVec[u] = w;
          dvVec[v] = h;

          auto pt = [&](int32_t ix, int32_t iy, int32_t iz) -> ClusterLod::Point {
            return {
              vc.originCm[0] + float(ix) * cellSize,
              vc.originCm[1] + float(iy) * cellSize,
              vc.originCm[2] + float(iz) * cellSize,
              };
            };
          Quad q {};
          q.normal = {0.f, 0.f, 0.f};
          q.normal[size_t(d)] = (dir > 0) ? 1.f : -1.f;
          const auto p00 = pt(base[0], base[1], base[2]);
          const auto p10 = pt(base[0] + duVec[0], base[1] + duVec[1], base[2] + duVec[2]);
          const auto p11 = pt(base[0] + duVec[0] + dvVec[0], base[1] + duVec[1] + dvVec[1], base[2] + duVec[2] + dvVec[2]);
          const auto p01 = pt(base[0] + dvVec[0], base[1] + dvVec[1], base[2] + dvVec[2]);
          if(dir > 0) {
            q.p[0] = p00; q.p[1] = p10; q.p[2] = p11; q.p[3] = p01;
            } else {
            q.p[0] = p00; q.p[1] = p01; q.p[2] = p11; q.p[3] = p10;
            }
          quads.push_back(q);
          i += w;
          }
        }
      }
    }

  if(quads.empty())
    return 0u;

  // Emit quads chunked into valid ClusterLod::Clusters (<= 64 vertices = 16 quads = 32 triangles per cluster).
  constexpr size_t MaxQuadsPerCluster = 16u;
  size_t trianglesAdded = 0u;
  for(size_t start = 0; start < quads.size(); start += MaxQuadsPerCluster) {
    const size_t cnt = std::min(MaxQuadsPerCluster, quads.size() - start);
    ClusterLod::Cluster c {};
    c.level         = 0u;
    c.material      = vc.material;
    c.refinedGroup  = ClusterLod::NoGroup;
    c.parentGroup   = parentGroup;
    c.vertexOffset  = uint32_t(graph.vertexIndices.size());
    c.indexOffset   = uint32_t(graph.indices.size());
    c.vertexCount   = uint32_t(cnt * 4u);
    c.triangleCount = uint32_t(cnt * 2u);
    ClusterLod::Point cMin = {Infinity, Infinity, Infinity};
    ClusterLod::Point cMax = {-Infinity, -Infinity, -Infinity};

    for(size_t k = 0; k < cnt; ++k) {
      const auto& q = quads[start + k];
      const uint8_t vBase = uint8_t(k * 4u);
      for(int ci = 0; ci < 4; ++ci) {
        graph.vertexIndices.push_back(uint32_t(graph.vertices.size()));
        graph.vertices.push_back(ClusterLod::Vertex{q.p[ci], q.normal, {0.f, 0.f}, vc.baseColor});
        for(size_t a = 0; a < 3u; ++a) {
          cMin[a] = std::min(cMin[a], q.p[ci][a]);
          cMax[a] = std::max(cMax[a], q.p[ci][a]);
          }
        }
      graph.indices.push_back(uint8_t(vBase + 0u));
      graph.indices.push_back(uint8_t(vBase + 1u));
      graph.indices.push_back(uint8_t(vBase + 2u));
      graph.indices.push_back(uint8_t(vBase + 0u));
      graph.indices.push_back(uint8_t(vBase + 2u));
      graph.indices.push_back(uint8_t(vBase + 3u));
      }
    c.bounds.center = {
      0.5f * (cMin[0] + cMax[0]),
      0.5f * (cMin[1] + cMax[1]),
      0.5f * (cMin[2] + cMax[2]),
      };
    const double dx = double(cMax[0]) - double(c.bounds.center[0]);
    const double dy = double(cMax[1]) - double(c.bounds.center[1]);
    const double dz = double(cMax[2]) - double(c.bounds.center[2]);
    c.bounds.radius = std::nextafter(float(std::sqrt(dx * dx + dy * dy + dz * dz)), Infinity);
    graph.clusters.push_back(c);
    trianglesAdded += cnt * 2u;
    }
  return trianglesAdded;
  }

} // namespace ClusterVoxels
