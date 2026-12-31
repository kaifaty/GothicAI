#include "clustervoxels.h"
#include "foliageprojection.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ClusterVoxels {

namespace {

constexpr float    Infinity     = std::numeric_limits<float>::infinity();
constexpr uint32_t NoLocalGroup = 0xFFFFu;

float srgbToLinear(float c) {
  c = std::clamp(c, 0.f, 1.f);
  return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
  }

} // namespace

float srgbToLinearU8(uint8_t c) {
  static const std::array<float, 256> lut = [] {
    std::array<float, 256> table {};
    for(uint32_t i = 0; i < 256u; ++i)
      table[i] = srgbToLinear(float(i) / 255.f);
    return table;
    }();
  return lut[c];
  }

namespace {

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

void transformBough(const FoliageInstance& instance, std::vector<ClusterLod::Vertex>& vertices) {
  const auto& m = instance.transform;
  // Cofactor rows give the inverse transpose up to the signed determinant.
  std::array<ClusterLod::Point, 3> normal;
  for(size_t i = 0; i < 3; ++i) {
    const auto* a = &m[4 * ((i + 1) % 3)];
    const auto* b = &m[4 * ((i + 2) % 3)];
    normal[i] = {a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]};
    }
  const float det = m[0]*normal[0][0] + m[1]*normal[0][1] + m[2]*normal[0][2];
  if(!std::isfinite(det) || det == 0.f)
    throw std::invalid_argument("Invalid bough transform");
  for(auto& row : normal)
    for(float& x : row)
      x /= det;

  vertices.resize(instance.vertices.size());
  for(size_t k = 0; k < vertices.size(); ++k) {
    const auto& src = instance.vertices[k];
    const auto& p = src.position;
    const auto& n = src.normal;
    auto& dst = vertices[k];
    for(size_t i = 0; i < 3; ++i) {
      dst.position[i] = m[4*i]*p[0] + m[4*i+1]*p[1] + m[4*i+2]*p[2] + m[4*i+3];
      dst.normal[i] = normal[i][0]*n[0] + normal[i][1]*n[1] + normal[i][2]*n[2];
      }
    dst.normal = normalize3(dst.normal);
    dst.uv = src.uv;
    const uint32_t open = ((src.color >> 24u) * instance.openness + 127u) / 255u;
    dst.color = (src.color & 0xFFFFFFu) | (open << 24u);
    }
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

// A balanced k-d tree over the original transition group centers. The groups
// themselves stay in Morton order because their indices are part of the DAG.
struct GroupCenter {
  ClusterLod::Point point;
  uint32_t          index;
  };

void partitionCenters(std::span<GroupCenter> nodes, size_t axis = 0) {
  if(nodes.size() < 2)
    return;
  const size_t mid = nodes.size() / 2;
  std::nth_element(nodes.begin(), nodes.begin() + ptrdiff_t(mid), nodes.end(), [axis](const auto& a, const auto& b) {
    return a.point[axis] < b.point[axis];
    });
  partitionCenters(nodes.first(mid), (axis + 1) % 3);
  partitionCenters(nodes.subspan(mid + 1), (axis + 1) % 3);
  }

using GroupDistance = std::pair<double, uint32_t>;

GroupDistance nearestGroup(std::span<const GroupCenter> nodes, const ClusterLod::Point& p,
                           size_t axis = 0, GroupDistance best = {Infinity, 0u}) {
  if(nodes.empty())
    return best;
  const size_t mid = nodes.size() / 2;
  const auto& c = nodes[mid].point;
  const double dx = double(p[0]) - double(c[0]);
  const double dy = double(p[1]) - double(c[1]);
  const double dz = double(p[2]) - double(c[2]);
  best = std::min(best, GroupDistance{dx * dx + dy * dy + dz * dz, nodes[mid].index});
  const double split = double(p[axis]) - double(c[axis]);
  auto first = nodes.first(mid);
  auto second = nodes.subspan(mid + 1);
  if(split > 0.)
    std::swap(first, second);
  best = nearestGroup(first, p, (axis + 1) % 3, best);
  // Search through equal distances to preserve the original lowest-index tie break.
  if(split * split <= best.first)
    best = nearestGroup(second, p, (axis + 1) % 3, best);
  return best;
  }

std::array<float, 4> sampleTextureLinear(const TextureSample& tex, float u, float v) {
  if(tex.width == 0u || tex.height == 0u || tex.rgba8.size() < size_t(tex.width) * size_t(tex.height) * 4u)
    return {1.f, 1.f, 1.f, 1.f};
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
  auto fetch = [&](int32_t x, int32_t y) -> std::array<float, 4> {
    const int32_t w = int32_t(tex.width);
    const int32_t h = int32_t(tex.height);
    const uint32_t wx = uint32_t(((x % w) + w) % w);
    const uint32_t wy = uint32_t(((y % h) + h) % h);
    const size_t off = (size_t(wy) * size_t(tex.width) + size_t(wx)) * 4u;
    return {
      srgbToLinearU8(tex.rgba8[off + 0u]),
      srgbToLinearU8(tex.rgba8[off + 1u]),
      srgbToLinearU8(tex.rgba8[off + 2u]),
      float(tex.rgba8[off + 3u]) / 255.f,
      };
    };
  const auto c00 = fetch(x0,     y0);
  const auto c10 = fetch(x0 + 1, y0);
  const auto c01 = fetch(x0,     y0 + 1);
  const auto c11 = fetch(x0 + 1, y0 + 1);
  std::array<float, 4> out {};
  for(size_t ch = 0; ch < 4u; ++ch) {
    const float a = c00[ch] + (c10[ch] - c00[ch]) * tx;
    const float b = c01[ch] + (c11[ch] - c01[ch]) * tx;
    out[ch] = a + (b - a) * ty;
    }
  return out;
  }

struct Int3 {
  int32_t x = 0, y = 0, z = 0;
  uint32_t region = 0; // independent source set within a crown level
  bool operator<(const Int3& o) const {
    if(region != o.region) return region < o.region;
    if(x != o.x) return x < o.x;
    if(y != o.y) return y < o.y;
    return z < o.z;
    }
  bool operator==(const Int3& o) const = default;
  };

struct Int3Hash {
  size_t operator()(const Int3& k) const noexcept {
    uint64_t h = uint64_t(uint32_t(k.x)) | (uint64_t(uint32_t(k.y)) << 32u);
    h = (h ^ (h >> 30u)) * 0xbf58476d1ce4e5b9ull;
    h ^= uint64_t(uint32_t(k.z)) | (uint64_t(k.region) << 32u);
    h = (h ^ (h >> 27u)) * 0x94d049bb133111ebull;
    h ^= h >> 31u;
    return static_cast<size_t>(h);
    }
  };

using ColKey = std::pair<int32_t, int32_t>;

struct ColKeyHash {
  size_t operator()(const ColKey& k) const noexcept {
    uint64_t h = uint64_t(uint32_t(k.first)) | (uint64_t(uint32_t(k.second)) << 32u);
    h = (h ^ (h >> 30u)) * 0xbf58476d1ce4e5b9ull;
    h = (h ^ (h >> 27u)) * 0x94d049bb133111ebull;
    h ^= h >> 31u;
    return static_cast<size_t>(h);
    }
  };

int32_t floorDiv4(int32_t v) {
  return (v >= 0) ? (v >> 2) : -(((-v) + 3) >> 2);
  }

int32_t floorDiv2(int32_t v) {
  return (v >= 0) ? (v >> 1) : -(((-v) + 1) >> 1);
  }

struct VoxelAccum {
  double areaSum      = 0.0;
  double moment[3]    = {};
  double axes[6]      = {}; // area-weighted outer products of long edges, XX YY ZZ XY YZ ZX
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

using VoxelGrid    = std::unordered_map<Int3, VoxelAccum, Int3Hash>;
using BrickCellMap = std::unordered_map<Int3, std::array<const VoxelAccum*, 64>, Int3Hash>;
using BrickMaskMap = std::unordered_map<Int3, uint64_t, Int3Hash>;
template<class V>
using ColMap       = std::unordered_map<ColKey, V, ColKeyHash>;

double isotropicCov(const VoxelAccum& v) {
  return std::max({v.covX, v.covY, v.covZ});
  }

struct BuiltBrickEntry {
  Int3     brickCoord {};
  uint32_t ownerGroup = 0u;
  Brick    brick {};
  };

// Compute exact 3-axis silhouette porosity error (in percentage points, 0..100) between
// a binary voxel set and continuous Beer-Lambert optical coverage on the same bounding box.
struct PorosityEval {
  float maxAxisDiffPp     = 0.f;
  float linearToneDiffPct = 0.f;
  };

PorosityEval evaluateLevelQuality(const VoxelGrid& continuousGrid,
                                  std::span<const BuiltBrickEntry> bricks,
                                  double refLinearLumaMean) {
  PorosityEval res {};
  if(continuousGrid.empty())
    return res;

  // Map 2D column coordinates (u, v) -> transmittance (1 - cov) for continuous vs binary hit flag.
  ColMap<double>  contTrans[3];
  ColMap<uint8_t> binHit[3];

  std::vector<std::pair<Int3, const VoxelAccum*>> sortedGrid;
  sortedGrid.reserve(continuousGrid.size());
  for(const auto& kv : continuousGrid)
    sortedGrid.emplace_back(kv.first, &kv.second);
  std::sort(sortedGrid.begin(), sortedGrid.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });

  for(const auto& [coord, accPtr] : sortedGrid) {
    const VoxelAccum& acc = *accPtr;
    const ColKey k[3] = {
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
  for(const auto& entry : bricks) {
    const auto& bCoord = entry.brickCoord;
    const auto& brick = entry.brick;
    const auto mask = brick.occMask;
    // Measure packed color as decoded in pagedPullVoxelAttr, not the original samples.
    std::array<float,3> base {};
    for(size_t ch=0; ch<3; ++ch)
      base[ch] = srgbToLinearU8(brick.baseAlbedo[ch]);
    const float luma = std::max(linearLuma(base), 1e-4f);
    size_t rank = 0;
    for(uint32_t vIdx = 0; vIdx < VoxelsPerBrick; ++vIdx) {
      if(((mask >> vIdx) & 1ull) == 0ull)
        continue;
      const int32_t gx = bCoord.x * 4 + int32_t(vIdx & 3u);
      const int32_t gy = bCoord.y * 4 + int32_t((vIdx >> 2u) & 3u);
      const int32_t gz = bCoord.z * 4 + int32_t((vIdx >> 4u) & 3u);
      binHit[0][{gy, gz}] = 1u;
      binHit[1][{gx, gz}] = 1u;
      binHit[2][{gx, gy}] = 1u;
      const double weight = continuousGrid.at({gx, gy, gz}).areaSum;
      uint8_t normal, openness;
      int delta;
      unpackVoxelAttr(brick.voxelAttrs.at(rank++), normal, delta, openness);
      auto color = base;
      if(brick.albedoSpread!=0) {
        const float target = std::clamp(luma + float(delta)/7.f * (float(brick.albedoSpread)/255.f), 0.f, 1.f);
        for(float& ch : color)
          ch = std::clamp(ch * (target/luma), 0.f, 1.f);
        }
      binLumaSum   += double(linearLuma(color)) * weight;
      binWeightSum += weight;
      }
    }

  double maxDiff = 0.0;
  for(size_t a = 0; a < 3; ++a) {
    if(contTrans[a].empty())
      continue;
    std::vector<std::pair<ColKey, double>> sortedCols;
    sortedCols.reserve(contTrans[a].size());
    for(const auto& kv : contTrans[a])
      sortedCols.push_back(kv);
    std::sort(sortedCols.begin(), sortedCols.end(),
              [](const auto& x, const auto& y) { return x.first < y.first; });
    double contCovSum = 0.0;
    double binCovSum  = 0.0;
    for(const auto& [col, trans] : sortedCols) {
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

ClusterLod::Point surfaceAxis(uint32_t packed) {
  const float x = float(int16_t(packed&65535u))/32767.f;
  const float y = float(int16_t(packed>>16u))/32767.f;
  const float z = 1.f-std::abs(x)-std::abs(y);
  const float t = std::max(-z,0.f);
  return normalize3({x+(x>0.f ? -t : t), y+(y>0.f ? -t : t), z});
  }

// Preserve the mean visible albedo of the six orthographic views. Interior
// voxels keep their original shade. Only the existing 4-bit luma field changes.
PorosityEval fitVisibleTone(std::span<BuiltBrickEntry> bricks, const FoliageProjection::Reference& ref,
                            double faceArea) {
  struct Surface {
    int32_t depth = 0;
    uint16_t* attr = nullptr;
    double base = 0, step = 0;
    double luma() const {
      uint8_t normal, openness;
      int delta;
      unpackVoxelAttr(*attr,normal,delta,openness);
      return std::clamp(base + step*delta,0.,1.);
      }
    };
  using Ends = std::array<Surface,2>;
  ColMap<Ends> columns[3];
  for(auto& entry : bricks) {
    auto& b = entry.brick;
    const auto& p = entry.brickCoord;
    std::array<float,3> rgb;
    for(size_t k=0; k<3; ++k)
      rgb[k] = srgbToLinearU8(b.baseAlbedo[k]);
    const double base = linearLuma(rgb);
    // Flat bricks otherwise round the entire delta range to zero. One unit
    // gives them the smallest representable adjustment without changing RGB.
    if(b.albedoSpread==0 && base>0.)
      b.albedoSpread = 1;
    size_t rank = 0;
    for(uint64_t mask=b.occMask; mask; mask&=mask-1) {
      const int i = std::countr_zero(mask);
      const int32_t pos[] = {4*p.x+(i&3),4*p.y+((i>>2)&3),4*p.z+(i>>4)};
      const uint32_t axis = b.surfaceAxes.empty() ? 0u : b.surfaceAxes[rank];
      const auto n = axis==0u ? ClusterLod::Point{} : surfaceAxis(axis);
      for(size_t d=0; d<3; ++d) {
        const auto u = (d+1)%3, v = (d+2)%3;
        if(!b.surfaces.empty()) {
          // One deterministic subpixel ray per column. All depth layers
          // must sample the same position when fitting the visible tone.
          const uint32_t key = uint32_t(pos[u])*0x9e3779b1u + uint32_t(pos[v])*0x85ebca77u;
          const uint32_t sample = (key^(key>>16))*0x7feb352du;
          const uint32_t code = b.surfaces[rank];
          const double x = double((code>>(4*u))&15u)+0.5-(double(sample&255u)+0.5)/16.;
          const double y = double((code>>(4*v))&15u)+0.5-(double((sample>>8)&255u)+0.5)/16.;
          const double radius = double((code>>12)+1u)*(16./24.);
          if(axis!=0u) {
            // Minimize |q|^2 - 15/16 (q.n)^2 along the part of the ray inside this cell.
            // Semi-axes in the shader are 2r and r/2.
            const double dot = x*n[u]+y*n[v];
            const double center = double((code>>(4*d))&15u)+0.5;
            const double z = std::clamp(15.*n[d]*dot/(16.-15.*n[d]*n[d]),center-16.,center);
            const double along = dot+z*n[d];
            if(x*x+y*y+z*z-(15./16.)*along*along>0.25*radius*radius)
              continue;
            }
          else if(x*x+y*y>radius*radius)
            continue;
          }
        auto& ends = columns[d][{pos[u],pos[v]}];
        const Surface sample {pos[d],&b.voxelAttrs[rank],base,double(b.albedoSpread)/(255.*7.)};
        if(!ends[0].attr || pos[d]<ends[0].depth)
          ends[0] = sample;
        if(!ends[1].attr || pos[d]>ends[1].depth)
          ends[1] = sample;
        }
      ++rank;
      }
    }

  std::vector<std::pair<ColKey, Ends>> sortedCols[3];
  for(size_t d = 0; d < 3u; ++d) {
    sortedCols[d].reserve(columns[d].size());
    for(const auto& kv : columns[d])
      sortedCols[d].push_back(kv);
    std::sort(sortedCols[d].begin(), sortedCols[d].end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    }

  PorosityEval result;
  // Alternate the constraints since a corner can be visible in several views.
  // Diffuse rounding residuals along each view instead of brightening all tips.
  for(size_t pass=0; pass<=6; ++pass) {
    for(size_t view=0; view<6; ++view) {
      const size_t d = view/2, side = view%2;
      const auto& cols = sortedCols[d];
      const double size = double(cols.size());
      const double goal = ref.tone[view];
      if(cols.empty()) {
        result.maxAxisDiffPp = std::max(result.maxAxisDiffPp,float(100*ref.area[d]/ref.box[d]));
        continue;
        }
      double sum = 0;
      for(const auto& kv : cols)
        sum += kv.second[side].luma();
      if(pass==6) {
        const double diff = std::fabs(size*faceArea-ref.area[d])/ref.box[d];
        result.maxAxisDiffPp = std::max(result.maxAxisDiffPp,float(100*diff));
        if(goal>1e-6)
          result.linearToneDiffPct = std::max(result.linearToneDiffPct,float(100*std::fabs(sum/size-goal)/goal));
        continue;
        }
      const double change = goal-sum/size;
      double carry = 0;
      for(const auto& kv : cols) {
        const auto& s = kv.second[side];
        if(s.step==0)
          continue;
        const double desired = std::clamp(s.luma()+change+carry,0.,1.);
        const int delta = int(std::clamp(std::round((desired-s.base)/s.step),-8.,7.));
        uint8_t normal, openness;
        int old;
        unpackVoxelAttr(*s.attr,normal,old,openness);
        *s.attr = packVoxelAttr(normal,delta,openness);
        carry = std::clamp(desired-s.luma(),-s.step,s.step);
        }
      }
    }
  return result;
  }

// Independent bricks round in the same direction on thin shoots. Reconcile overlapping
// projections across the whole crown before packing, starting with the least certain cells.
void balanceCoverage(const VoxelGrid& grid, BrickMaskMap& masks,
                     const FoliageProjection::Reference* ref, const FoliageProjection& projection,
                     const ClusterLod::Point& origin, double edge) {
  struct Column {
    double trans = 1.;
    int hits = 0;
    };
  struct Cell {
    Column* col[3];
    uint64_t* mask;
    uint64_t bit;
    double cost;
    };
  std::vector<std::pair<Int3, const VoxelAccum*>> sortedGrid;
  sortedGrid.reserve(grid.size());
  for(const auto& kv : grid)
    sortedGrid.emplace_back(kv.first, &kv.second);
  std::sort(sortedGrid.begin(), sortedGrid.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });

  ColMap<Column> columns[3];
  std::vector<Cell> cells;
  cells.reserve(sortedGrid.size());
  for(const auto& [p, vp] : sortedGrid) {
    const VoxelAccum& v = *vp;
    const Int3 b = {floorDiv4(p.x), floorDiv4(p.y), floorDiv4(p.z), p.region};
    const auto bit = 1ull << ((p.x & 3) + 4*(p.y & 3) + 16*(p.z & 3));
    auto& mask = masks.at(b);
    const bool occupied = (mask & bit)!=0;
    Cell c = {{&columns[0][{p.y,p.z}], &columns[1][{p.x,p.z}], &columns[2][{p.x,p.y}]},
              &mask, bit, occupied ? isotropicCov(v) : 1.-isotropicCov(v)};
    c.col[0]->trans *= 1.-v.covX;
    c.col[1]->trans *= 1.-v.covY;
    c.col[2]->trans *= 1.-v.covZ;
    for(auto* col : c.col)
      col->hits += occupied;
    cells.push_back(c);
    }
  double excess[3] = {};
  for(size_t a=0; a<3; ++a) {
    std::vector<std::pair<ColKey, Column*>> sortedCols;
    sortedCols.reserve(columns[a].size());
    for(auto& kv : columns[a])
      sortedCols.emplace_back(kv.first, &kv.second);
    std::sort(sortedCols.begin(), sortedCols.end(),
              [](const auto& x, const auto& y) { return x.first < y.first; });
    if(ref) {
      excess[a] = -ref->area[a]/(edge*edge);
      for(auto& [key,col] : sortedCols) {
        const auto [u,v] = key;
        col->trans = 1.-projection.coverage(a,a==1 ? v : u,a==1 ? u : v,origin,edge);
        }
      }
    for(const auto& kv : sortedCols)
      excess[a] += double(kv.second->hits>0) - (ref ? 0. : 1.-kv.second->trans);
    }
  if(ref) {
    // Prefer opening columns that are truly empty in the original silhouette.
    for(auto& c : cells) {
      const bool occupied = (*c.mask & c.bit)!=0;
      for(const auto* col : c.col)
        if(col->hits==int(occupied))
          c.cost += occupied ? 1.-col->trans : col->trans;
      }
    }
  std::stable_sort(cells.begin(), cells.end(), [](const Cell& a, const Cell& b) { return a.cost<b.cost; });
  for(const auto& c : cells) {
    const bool occupied = (*c.mask & c.bit)!=0;
    if(occupied && *c.mask==c.bit)
      continue; // Keep every brick and its attachment to the hierarchy.
    const int delta = occupied ? -1 : 1;
    bool improves = false, worsens = false;
    for(int a=0; a<3; ++a) {
      if(c.col[a]->hits!=int(occupied))
        continue;
      if(delta*excess[a]<-0.5)
        improves = true;
      else
        worsens = true;
      }
    if(!improves || worsens)
      continue;
    *c.mask ^= c.bit;
    for(int a=0; a<3; ++a) {
      if(c.col[a]->hits==int(occupied))
        excess[a] += delta;
      c.col[a]->hits += delta;
      }
    }
  }

// Build one 4x4x4 Brick with 3-axis coverage-preserving binarization and Toksvig roughness.
uint64_t chooseMask(const std::array<const VoxelAccum*, 64>& cells) {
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
    }

  if(cands.empty())
    return 0;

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

  return bestMask;
  }

void buildBrickFromCellMap(const Int3& bCoord, const std::array<const VoxelAccum*, 64>& cells,
                           uint64_t bestMask, float baseRoughness, BuiltBrickEntry& out) {
  std::array<std::pair<uint32_t, double>, 64> ownerWeights {};
  size_t ownerCount = 0u;
  std::array<std::pair<uint16_t, double>, 64> boneWeights {};
  size_t boneCount = 0u;
  double totalCovSum = 0.0;

  size_t numCells = 0;
  double sourceArea = 0., sourceLight = 0.;
  for(const auto* acc : cells) {
    if(!acc)
      continue;
    ++numCells;
    sourceArea += acc->areaSum;
    sourceLight += 0.2126*acc->albedoLin[0] + 0.7152*acc->albedoLin[1] + 0.0722*acc->albedoLin[2];
    totalCovSum += isotropicCov(*acc);
    {
      size_t idx = 0u;
      while(idx < ownerCount && ownerWeights[idx].first != acc->ownerHint)
        ++idx;
      if(idx < ownerCount)
        ownerWeights[idx].second += acc->areaSum;
      else
        ownerWeights[ownerCount++] = {acc->ownerHint, acc->areaSum};
    }
    if(acc->boneId != NoBone) {
      size_t idx = 0u;
      while(idx < boneCount && boneWeights[idx].first != acc->boneId)
        ++idx;
      if(idx < boneCount)
        boneWeights[idx].second += acc->boneWeight;
      else
        boneWeights[boneCount++] = {acc->boneId, acc->boneWeight};
      }
    }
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

  // Retain the mean radiance of the whole brick, including the thin, bright tips lost to rounding.
  const double retainedLight = 0.2126*linSum[0] + 0.7152*linSum[1] + 0.0722*linSum[2];
  const double gain = retainedLight>0. ? (sourceLight/sourceArea)/(retainedLight/areaTotal) : 1.;
  for(auto& value : linSum)
    value *= gain;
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
    maxAbsLumaDelta = std::max(maxAbsLumaDelta, std::fabs(float(gain) * linearLuma(vLin) - baseLuma));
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
  b.meanCoverage     = floatToUnorm8(float(totalCovSum / double(numCells)));

  // Dominant owner group and dominant tree bone (deterministic tie-break by lowest id).
  uint32_t bestOwner = 0u;
  double   bestOwnerW = -1.0;
  for(size_t i = 0u; i < ownerCount; ++i) {
    const auto [gid, w] = ownerWeights[i];
    if(w > bestOwnerW || (w == bestOwnerW && gid < bestOwner)) {
      bestOwnerW = w;
      bestOwner  = gid;
      }
    }
  uint16_t bestBone = NoBone;
  double   bestBoneW = 0.0;
  for(size_t i = 0u; i < boneCount; ++i) {
    const auto [bid, w] = boneWeights[i];
    if(w > bestBoneW || (w == bestBoneW && bestBone != NoBone && bid < bestBone)) {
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
      const float normDelta = std::clamp((float(gain) * linearLuma(vLin) - baseLuma) / spreadStep, -1.f, 1.f);
      deltaQ = std::clamp(int(std::floor(double(normDelta) * 7.0 + 0.5)), -8, 7);
      }
    const float vOpen = float(acc.opennessSum / acc.areaSum);
    const uint8_t open4 = uint8_t(std::clamp(std::floor(double(std::clamp(vOpen, 0.f, 1.f)) * 15.0 + 0.5), 0.0, 15.0));
    b.voxelAttrs.push_back(packVoxelAttr(encodeOctNormal4x2(vNrm), deltaQ, open4));
    }

  out.brickCoord = bCoord;
  out.ownerGroup = bestOwner;
  out.brick      = std::move(b);
  }

// Downsample continuous voxel grid 2x2x2 -> 1 using exact Beer-Lambert 3-axis optical composition.
VoxelGrid downsampleGrid2x(const VoxelGrid& fine) {
  struct ParentCell {
    const VoxelAccum* ch[8] = {};
    };
  std::unordered_map<Int3, ParentCell, Int3Hash> grouped;
  grouped.reserve(fine.size() / 2u + 1u);
  for(const auto& [c, acc] : fine) {
    const Int3 p {floorDiv2(c.x), floorDiv2(c.y), floorDiv2(c.z), c.region};
    const uint32_t dx = uint32_t(c.x - p.x * 2);
    const uint32_t dy = uint32_t(c.y - p.y * 2);
    const uint32_t dz = uint32_t(c.z - p.z * 2);
    grouped[p].ch[dx | (dy << 1u) | (dz << 2u)] = &acc;
    }

  VoxelGrid coarse;
  coarse.reserve(grouped.size());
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

    std::array<std::pair<uint16_t, double>, 8> boneW {};
    size_t boneCount = 0u;
    for(const VoxelAccum* a : pc.ch) {
      if(!a) continue;
      out.areaSum     += a->areaSum;
      for(size_t i=0; i<6; ++i)
        out.axes[i] += a->axes[i];
      for(size_t i=0; i<3; ++i)
        out.moment[i] += a->moment[i];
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
      if(a->areaSum > out.ownerWeight) {
        out.ownerHint = a->ownerHint;
        out.ownerWeight = a->areaSum;
        }
      if(a->boneId != NoBone) {
        size_t idx = 0u;
        while(idx < boneCount && boneW[idx].first != a->boneId)
          ++idx;
        if(idx < boneCount)
          boneW[idx].second += a->boneWeight;
        else
          boneW[boneCount++] = {a->boneId, a->boneWeight};
        }
      }
    for(size_t i = 0u; i < boneCount; ++i) {
      const auto [bid, w] = boneW[i];
      if(w > out.boneWeight || (w == out.boneWeight && out.boneId != NoBone && bid < out.boneId)) {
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

  struct BrickSortKey {
    uint32_t morton = 0u;
    size_t   index  = 0u;
    };
  std::vector<BrickSortKey> order(entries.size());
  for(size_t i = 0u; i < entries.size(); ++i) {
    const auto& bc = entries[i].brickCoord;
    const ClusterLod::Point p = {
      gridOriginCm[0] + (float(bc.x) * 4.f + 2.f) * voxelSizeCm,
      gridOriginCm[1] + (float(bc.y) * 4.f + 2.f) * voxelSizeCm,
      gridOriginCm[2] + (float(bc.z) * 4.f + 2.f) * voxelSizeCm,
      };
    order[i] = {morton3D(p, meshBMin, meshBMax), i};
    }
  std::sort(order.begin(), order.end(), [&](const BrickSortKey& a, const BrickSortKey& b) {
    if(a.morton != b.morton)
      return a.morton < b.morton;
    if(entries[a.index].brickCoord != entries[b.index].brickCoord)
      return entries[a.index].brickCoord < entries[b.index].brickCoord;
    return a.index < b.index;
    });

  size_t idx = 0;
  while(idx < order.size()) {
    std::vector<size_t> batch;
    batch.reserve(MaxBricksPerCluster);
    const size_t firstIdx = order[idx].index;
    int32_t minBx = entries[firstIdx].brickCoord.x * 4;
    int32_t minBy = entries[firstIdx].brickCoord.y * 4;
    int32_t minBz = entries[firstIdx].brickCoord.z * 4;
    int32_t maxBx = minBx;
    int32_t maxBy = minBy;
    int32_t maxBz = minBz;
    batch.push_back(firstIdx);
    ++idx;

    while(idx < order.size() && batch.size() < MaxBricksPerCluster) {
      const size_t ei = order[idx].index;
      const int32_t vx = entries[ei].brickCoord.x * 4;
      const int32_t vy = entries[ei].brickCoord.y * 4;
      const int32_t vz = entries[ei].brickCoord.z * 4;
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
      batch.push_back(ei);
      ++idx;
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

#include "crownbake.inl"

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

BuildResult buildFoliageVoxels(const ClusterLod::Graph& graph, const BuildOptions& config) {
  BuildResult result;
  result.graph = graph;

  if(graph.clusters.empty() || config.materialIsFoliage.empty() || config.levelCount == 0u)
    return result;

  const uint32_t levelCount = std::min<uint32_t>(config.levelCount, MaxVoxelLevels);
  const float posStep       = (config.positionStep > 0.f && std::isfinite(config.positionStep))
                                ? config.positionStep
                                : ClusterPages::MinObjectPositionStep;
  // Snap base voxel size to a positive multiple of posStep so brick corners stay lattice-exact.
  const float crownStep = std::max(posStep, std::round(config.baseVoxelSizeCm/posStep)*posStep);
  // The last fine level meets the first coarse level. A 4 cm crown therefore
  // starts a near shoot at 5 mm, preserving sub-centimetre gaps at the first cut.
  const bool split = config.closedFoliage && !config.instances.empty();
  const float nearStep = split ? std::max(posStep,std::round(crownStep/posStep/float(1u<<(levelCount-1u)))*posStep)
                               : crownStep;
  const float errMult       = (config.transitionErrorMult > 0.f && std::isfinite(config.transitionErrorMult))
                                ? config.transitionErrorMult
                                : 1.0f;
  const bool contours = config.sectorMaterial != ClusterLod::NoGroup;
  if(contours && (!split || config.sectorMaterial >= config.materialIsFoliage.size() ||
                  !config.materialIsFoliage[config.sectorMaterial]))
    throw std::invalid_argument("Missing solid sector or remaining boughs");
  const uint32_t maxTriPerGrp = std::max<uint32_t>(1u, config.maxTriClustersPerGroup);
  if(!config.shootIds.empty() && (config.shootIds.size()!=graph.clusters.size() ||
     std::ranges::any_of(graph.clusters, [](const auto& c) { return c.level!=0 || c.refinedGroup!=ClusterLod::NoGroup; })))
    throw std::invalid_argument("Expected one shoot ID per leaf of an unsimplified contour mesh");

  const bool crownBake = !config.crownSkin.empty();
  if(config.orientedSurfaces && !crownBake)
    throw std::invalid_argument("Oriented voxel surfaces require a skinned crown");
  const float crownLevelMult = config.crownLevelMult==0.f ? errMult : config.crownLevelMult;
  // The first parent doubles the cell size. Equal errors remove V0 from every cut.
  if(config.crownLevelMult!=0.f && (!crownBake || !std::isfinite(crownLevelMult) || crownLevelMult<=errMult*0.5f))
    throw std::invalid_argument("Separate crown thresholds require a reachable first voxel level");
  if(crownBake && (config.crownSkin.size()!=config.instances.size() || config.shootIds.empty() ||
                   config.rigBones.empty() || split || levelCount!=MaxVoxelLevels))
    throw std::invalid_argument("Crown hierarchy needs a rig, contour IDs and one binding per shoot");

  // Prune coarse foliage triangle clusters whose ownError >= v0CutErrCm so V0 voxels replace them
  // cleanly right at errorCm = v0CutErrCm (exact watertight cut: ownErr < v0CutErrCm <= parErr).
  result.graph.clusters.clear();
  result.graph.clusters.reserve(graph.clusters.size());
  for(const auto& c : graph.clusters) {
    const bool isFol = (c.material < config.materialIsFoliage.size() && config.materialIsFoliage[c.material] != 0u);
    if(isFol) {
      const float ownErr = (c.refinedGroup == ClusterLod::NoGroup) ? 0.f : graph.groups[c.refinedGroup].errorCm;
      const bool fine = !contours || c.material == config.sectorMaterial;
      if(ownErr >= (fine ? nearStep : crownStep) * errMult)
        continue;
      }
    result.graph.clusters.push_back(c);
    }

  // Find max surviving triangle cluster level so voxel levels cleanly sit above triangles.
  uint32_t maxTriLevel = 0u;
  ClusterLod::Point triMin = {Infinity, Infinity, Infinity};
  ClusterLod::Point triMax = {-Infinity, -Infinity, -Infinity};
  for(const auto& c : result.graph.clusters) {
    maxTriLevel = std::max(maxTriLevel, c.level);
    for(size_t a = 0; a < 3u; ++a) {
      triMin[a] = std::min(triMin[a], c.bounds.center[a]);
      triMax[a] = std::max(triMax[a], c.bounds.center[a]);
      }
    }

  const auto bakeMaterial = [&](uint32_t mat, const BuildOptions& options) {
    const bool voxelOnly = options.closedFoliage && !options.instances.empty();
    const bool fine = split && options.instances.empty();
    const float baseVoxelCm = crownBake ? std::max(posStep,std::round(crownStep*0.5f/posStep)*posStep)
                                        : fine ? nearStep : crownStep;
    const float v0CutErrCm = baseVoxelCm * errMult;
    auto& metrics = fine ? result.sectorMetrics : result.levelMetrics;
    const uint32_t levels = crownBake ? CrownLevels : levelCount;
    metrics.resize(levels);
    for(uint32_t lvl=0; lvl<levels; ++lvl)
      metrics[lvl].voxelSizeCm = baseVoxelCm*float(1u<<lvl);
    auto meshBMin = triMin;
    auto meshBMax = triMax;

    // 1. Collect frontier foliage triangle clusters (ownErr < v0CutErrCm <= parErr) and L0 clusters.
    std::vector<uint32_t> terminalClusters;
    std::vector<uint32_t> l0Clusters;
    // The remainder uses a tree-local lattice independent of the sector's position.
    ClusterLod::Point matMin = voxelOnly ? ClusterLod::Point{} : ClusterLod::Point{Infinity, Infinity, Infinity};
    for(uint32_t ci = 0; !voxelOnly && ci < result.graph.clusters.size(); ++ci) {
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
    if(!voxelOnly && (terminalClusters.empty() || l0Clusters.empty()))
      return;

    // Snap global grid origin to posStep so all voxel coordinates are exact on the position lattice.
    const ClusterLod::Point gridOrigin = {
      ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(matMin[0], posStep), posStep),
      ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(matMin[1], posStep), posStep),
      ClusterPages::dequantizeCoord(ClusterPages::quantizeCoord(matMin[2], posStep), posStep),
      };

    // 2. Partition frontier foliage triangle clusters into Morton-ordered spatial transition groups G_v0_k.
    struct TerminalSortKey {
      uint32_t branch     = 0u;
      uint32_t morton     = 0u;
      uint32_t shootId    = 0u;
      uint32_t clusterIdx = 0u;
      };
    std::vector<TerminalSortKey> keys(terminalClusters.size());
    for(size_t i = 0u; i < terminalClusters.size(); ++i) {
      const uint32_t ci = terminalClusters[i];
      keys[i] = {
        crownBake ? crownBranch(config, ci) : 0u,
        morton3D(result.graph.clusters[ci].bounds.center, meshBMin, meshBMax),
        !config.shootIds.empty() ? config.shootIds[ci] : 0u,
        ci,
        };
      }
    std::sort(keys.begin(), keys.end(), [](const TerminalSortKey& a, const TerminalSortKey& b) {
      if(a.branch != b.branch) return a.branch < b.branch;
      if(a.morton != b.morton) return a.morton < b.morton;
      if(a.shootId != b.shootId) return a.shootId < b.shootId;
      return a.clusterIdx < b.clusterIdx;
      });
    for(size_t i = 0u; i < keys.size(); ++i)
      terminalClusters[i] = keys[i].clusterIdx;

    const uint32_t firstV0Group = uint32_t(result.graph.groups.size());
    std::vector<GroupCenter> v0Centers;
    std::vector<uint32_t> shootRegion(config.crownSkin.size(),ClusterLod::NoGroup);
    for(size_t start = 0; start < terminalClusters.size();) {
      size_t end = std::min(terminalClusters.size(), start + maxTriPerGrp);
      if(crownBake)
        while(end>start+1 && crownBranch(config,terminalClusters[start])!=crownBranch(config,terminalClusters[end-1]))
          --end;
      // Equal shoot IDs have a common sphere and stay adjacent in Morton order.
      // Never split an attachment between independently streamed transitions.
      if(!config.shootIds.empty() && end<terminalClusters.size()) {
        while(end>start && config.shootIds[terminalClusters[end-1]]==config.shootIds[terminalClusters[end]])
          --end;
        if(end==start)
          throw std::invalid_argument("A shoot exceeds the transition group budget");
        }
      ClusterLod::Sphere bounds {{0.f, 0.f, 0.f}, -1.f};
      for(size_t k = start; k < end; ++k) {
        auto& c = result.graph.clusters[terminalClusters[k]];
        bounds = mergeSpheres(bounds, c.bounds);
        c.parentGroup = uint32_t(result.graph.groups.size());
        if(crownBake) {
          auto& node = shootRegion.at(config.shootIds[terminalClusters[k]]-1u);
          if(node!=ClusterLod::NoGroup && node!=c.parentGroup-firstV0Group)
            throw std::runtime_error("Split shoot transition");
          node = c.parentGroup-firstV0Group;
          }
        }
      result.graph.groups.push_back(ClusterLod::Group{bounds, v0CutErrCm});
      v0Centers.push_back({bounds.center, uint32_t(v0Centers.size())});
      start = end;
      }
    partitionCenters(v0Centers);

    // 3. Surface-voxelize all L0 foliage triangles into V0 grid (area-weighted + 3-axis Beer-Lambert).
    const TextureSample* matTex = (mat < options.materialTextures.size() && !options.materialTextures[mat].rgba8.empty())
                                    ? &options.materialTextures[mat]
                                    : nullptr;
    VoxelGrid v0Grid;
    double l0AreaSum = 0.0;
    double l0LumaAreaSum = 0.0;

    const bool closed = options.closedFoliage || !options.instances.empty();
    FoliageProjection projection;
    if(closed) {
      if(options.instances.empty()) {
        for(uint32_t ci : l0Clusters) {
          const auto& c = result.graph.clusters[ci];
          for(uint32_t j=0; j<c.vertexCount; ++j)
            projection.include(graph.vertices[graph.vertexIndices[c.vertexOffset+j]].position);
          }
        } else {
        std::vector<ClusterLod::Vertex> bough;
        for(const auto& instance : options.instances) {
          transformBough(instance,bough);
          for(const auto& v : bough)
            projection.include(v.position);
          }
        }
      projection.prepare();
      }

    // Neighboring faces on one needle often share both a voxel and a palette texel.
    uint32_t sourceIndex = 0, region = 0;
    Int3 lastCell {};
    VoxelAccum* lastAccum = nullptr;
    std::array<float, 2> lastUv {Infinity, Infinity};
    std::array<float, 4> lastRgb {};
    const auto accumulate = [&](const ClusterLod::Vertex& v0, const ClusterLod::Vertex& v1,
                                const ClusterLod::Vertex& v2, uint16_t triBone) {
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
          return;

        const double maxEdge = std::max({
          std::sqrt(e1x * e1x + e1y * e1y + e1z * e1z),
          std::sqrt(e2x * e2x + e2y * e2y + e2z * e2z),
          std::sqrt(e3x * e3x + e3y * e3y + e3z * e3z),
          });
        const uint32_t subN = std::clamp(uint32_t(std::ceil(maxEdge / (0.5 * double(baseVoxelCm)))), 1u, 12u);
        const uint32_t sampleCount = subN * subN;
        const double   sampleArea  = area / double(sampleCount);
        // Use the longest edge in transformed rest space. Ignore triangles
        // whose longest side is less than three times its altitude.
        const bool slender = config.orientedSurfaces && maxEdge*maxEdge>=6.*area;
        double tensor[6] {};
        if(slender) {
          const std::array<double,3> edges[] = {{e1x,e1y,e1z},{e2x,e2y,e2z},{e3x,e3y,e3z}};
          const auto length2 = [](const auto& e) { return e[0]*e[0]+e[1]*e[1]+e[2]*e[2]; };
          const auto& e = *std::max_element(std::begin(edges),std::end(edges),
                                            [&](const auto& a, const auto& b) { return length2(a)<length2(b); });
          const double weight = sampleArea/length2(e);
          for(size_t i=0; i<3; ++i) {
            tensor[i]   = weight*e[i]*e[i];
            tensor[i+3] = weight*e[i]*e[(i+1)%3];
            }
          }

        auto unpackColor = [&](uint32_t rgba, std::array<float, 3>& linRgb, float& alpha) {
          if(matTex && matTex->vertexRgbIsWind) {
            linRgb = {1.f, 1.f, 1.f};
            } else {
            linRgb[0] = srgbToLinearU8(uint8_t(rgba & 0xFFu));
            linRgb[1] = srgbToLinearU8(uint8_t((rgba >> 8u) & 0xFFu));
            linRgb[2] = srgbToLinearU8(uint8_t((rgba >> 16u) & 0xFFu));
            }
          alpha     = float((rgba >> 24u) & 0xFFu) / 255.f;
          };
        std::array<float, 3> c0Lin {}, c1Lin {}, c2Lin {};
        float a0 = 1.f, a1 = 1.f, a2 = 1.f;
        unpackColor(v0.color, c0Lin, a0);
        unpackColor(v1.color, c1Lin, a1);
        unpackColor(v2.color, c2Lin, a2);

        const ClusterLod::Point centroid = {
          float((double(v0.position[0]) + double(v1.position[0]) + double(v2.position[0])) / 3.0),
          float((double(v0.position[1]) + double(v1.position[1]) + double(v2.position[1])) / 3.0),
          float((double(v0.position[2]) + double(v1.position[2]) + double(v2.position[2])) / 3.0),
          };
        uint32_t triOwnerV0 = crownBake ? sourceIndex : voxelOnly ? 0u : ClusterLod::NoGroup;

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
              if(lastUv[0]!=u || lastUv[1]!=v) {
                lastUv = {u, v};
                lastRgb = sampleTextureLinear(*matTex, u, v);
                }
              // Card holes contribute neither optical depth nor colour. Vertex alpha
              // encodes crown openness and is independent of texture coverage.
              if(!closed && lastRgb[3] < 0.5f)
                continue;
              linRgb[0] *= lastRgb[0];
              linRgb[1] *= lastRgb[1];
              linRgb[2] *= lastRgb[2];
              }
            if(closed && r==0 && col==0)
              projection.add(v0.position,v1.position,v2.position,linearLuma(linRgb));
            const float open = float(w0 * double(a0) + w1 * double(a1) + w2 * double(a2));

            const Int3 gc {
              int32_t(std::floor((double(pos[0]) - double(gridOrigin[0])) / double(baseVoxelCm))),
              int32_t(std::floor((double(pos[1]) - double(gridOrigin[1])) / double(baseVoxelCm))),
              int32_t(std::floor((double(pos[2]) - double(gridOrigin[2])) / double(baseVoxelCm))), region,
              };
            if(!lastAccum || lastCell != gc) {
              lastCell = gc;
              lastAccum = &v0Grid[gc];
              }
            VoxelAccum& acc = *lastAccum;
            acc.areaSum      += sampleArea;
            if(slender)
              for(size_t i=0; i<6; ++i)
                acc.axes[i] += tensor[i];
            if(crownBake)
              for(size_t axis=0; axis<3; ++axis)
                acc.moment[axis] += double(pos[axis])*sampleArea;
            // Coverage follows geometric area, independent of artist-authored shading normals.
            acc.projX        += 0.5 * std::fabs(cx) / sampleCount;
            acc.projY        += 0.5 * std::fabs(cy) / sampleCount;
            acc.projZ        += 0.5 * std::fabs(cz) / sampleCount;
            acc.albedoLin[0] += sampleArea * double(linRgb[0]);
            acc.albedoLin[1] += sampleArea * double(linRgb[1]);
            acc.albedoLin[2] += sampleArea * double(linRgb[2]);
            acc.normalSum[0] += sampleArea * double(nrm[0]);
            acc.normalSum[1] += sampleArea * double(nrm[1]);
            acc.normalSum[2] += sampleArea * double(nrm[2]);
            acc.opennessSum  += sampleArea * double(open);
            if(sampleArea > acc.ownerWeight) {
              if(triOwnerV0 == ClusterLod::NoGroup)
                triOwnerV0 = nearestGroup(v0Centers, centroid).second;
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
        };

    if(options.instances.empty()) {
      for(uint32_t ci : l0Clusters) {
        const auto& c = result.graph.clusters[ci];
        for(uint32_t ti = 0; ti < c.triangleCount; ++ti) {
          const auto vertex = [&](uint32_t k) {
            return graph.vertexIndices[c.vertexOffset + graph.indices[c.indexOffset + ti * 3u + k]];
            };
          const uint32_t i0 = vertex(0u);
          const uint16_t bone = i0 < graph.skin.size()
                                  ? (graph.skin[i0].weight >= 128u ? graph.skin[i0].first : graph.skin[i0].second)
                                  : uint16_t(NoBone);
          accumulate(graph.vertices[i0], graph.vertices[vertex(1u)], graph.vertices[vertex(2u)], bone);
          }
        }
      } else {
      // Only one posed bough is live at a time.
      std::vector<ClusterLod::Vertex> vertices;
      for(const auto& instance : options.instances) {
        if(crownBake) {
          region = shootRegion.at(sourceIndex);
          if(region==ClusterLod::NoGroup)
            throw std::runtime_error("Crown source without a contour");
          }
        transformBough(instance, vertices);
        for(const auto& t : instance.triangles) {
          const auto [a,b,c] = t.vertices;
          if(t.material != mat || a >= vertices.size() || b >= vertices.size() || c >= vertices.size())
            throw std::invalid_argument("Invalid bough triangle");
          accumulate(vertices[a], vertices[b], vertices[c], instance.bone);
          }
        ++sourceIndex;
        }
      }

    if(v0Grid.empty()) {
      if(voxelOnly || matTex)
        throw std::runtime_error("No occupied voxels in foliage material");
      return;
      }
    if(voxelOnly) {
      // Sort bricks by the occupied extent of the transformed instances, which
      // can be entirely outside the triangle mesh bounds.
      meshBMin = {Infinity, Infinity, Infinity};
      meshBMax = {-Infinity, -Infinity, -Infinity};
      for(const auto& [gc, acc] : v0Grid) {
        const int32_t cell[] = {gc.x, gc.y, gc.z};
        for(size_t a = 0; a < 3; ++a) {
          meshBMin[a] = std::min(meshBMin[a], float(cell[a]) * baseVoxelCm);
          meshBMax[a] = std::max(meshBMax[a], (float(cell[a]) + 1.f) * baseVoxelCm);
          }
        }
      }

    // Finalize V0 optical coverage via Beer-Lambert law per voxel.
    // An axis ray through a closed needle crosses an entry and an exit face.
    // Halve only the projected optical depth, retaining both faces for shading.
    const auto reference = closed ? projection.finish() : FoliageProjection::Reference{};
    const auto* ref = closed ? &reference : nullptr;
    const double v0FaceArea = double(baseVoxelCm) * double(baseVoxelCm) * (closed ? 2.0 : 1.0);
    for(auto& [gc, acc] : v0Grid) {
      acc.covX = 1.0 - std::exp(-acc.projX / v0FaceArea);
      acc.covY = 1.0 - std::exp(-acc.projY / v0FaceArea);
      acc.covZ = 1.0 - std::exp(-acc.projZ / v0FaceArea);
      }

    const double refLinearLuma = (l0AreaSum > 0.0) ? (l0LumaAreaSum / l0AreaSum) : 0.0;

    // 4. Build hierarchical voxel levels V0 .. V_{levelCount-1}.
    VoxelGrid curGrid = std::move(v0Grid);
    std::vector<uint32_t> prevLevelClusterIndices;

    if(crownBake)
      result.motionErrors = crownMotionBounds(config,baseVoxelCm);
    std::vector<CrownNode> nodes;
    if(crownBake)
      nodes = crownLeaves(config,shootRegion,firstV0Group,uint32_t(v0Centers.size()));
    for(uint32_t lvl = 0; lvl < levels; ++lvl) {
      const float voxelSizeCm = baseVoxelCm * float(1u << lvl);
      const uint32_t clusterLevel = maxTriLevel + 1u + lvl;

      // Group voxels into 4x4x4 bricks.
      BrickCellMap brickCells;
      brickCells.reserve(curGrid.size() / 4u + 1u);
      for(const auto& [gc, acc] : curGrid) {
        const Int3 bc {floorDiv4(gc.x), floorDiv4(gc.y), floorDiv4(gc.z), gc.region};
        const uint32_t lx = uint32_t(gc.x - bc.x * 4);
        const uint32_t ly = uint32_t(gc.y - bc.y * 4);
        const uint32_t lz = uint32_t(gc.z - bc.z * 4);
        brickCells[bc][lx | (ly << 2u) | (lz << 4u)] = &acc;
        }

      // Build binarized bricks and collect binary mask map for quality telemetry.
      std::vector<BuiltBrickEntry> levelBricks;
      levelBricks.reserve(brickCells.size());
      BrickMaskMap binaryMasks;
      binaryMasks.reserve(brickCells.size());
      for(const auto& [bc, cells] : brickCells)
        binaryMasks.emplace(bc, chooseMask(cells));
      const double faceArea = double(voxelSizeCm)*voxelSizeCm;
      balanceCoverage(curGrid, binaryMasks, ref, projection, gridOrigin, voxelSizeCm);
      std::vector<Int3> sortedBricks;
      sortedBricks.reserve(brickCells.size());
      for(const auto& kv : brickCells)
        sortedBricks.push_back(kv.first);
      std::sort(sortedBricks.begin(), sortedBricks.end());

      uint32_t occupiedSum = 0u;
      for(const Int3& bc : sortedBricks) {
        const auto& cells = brickCells.at(bc);
        auto mask = binaryMasks.at(bc);
        // The binary projection can discard the entire front layer of a
        // shoot. Keep additional samples where a partial surface is visible.
        if(crownBake)
          for(size_t i=0; i<cells.size(); ++i)
            if(cells[i] && isotropicCov(*cells[i])>=0.45)
              mask |= uint64_t(1)<<i;
        occupiedSum += uint32_t(std::popcount(mask));
        if(crownBake)
          crownBricks(config,bc,cells,mask,result.motionErrors,levelBricks,gridOrigin,voxelSizeCm);
        else
          buildBrickFromCellMap(bc, cells, mask, options.baseRoughness, levelBricks.emplace_back());
        }
      const auto q = ref ? fitVisibleTone(levelBricks, *ref, faceArea)
                         : evaluateLevelQuality(curGrid, levelBricks, refLinearLuma);
      metrics[lvl].brickCount        += uint32_t(levelBricks.size());
      metrics[lvl].occupiedVoxels    += occupiedSum;
      metrics[lvl].porosityDiffPp     = std::max(metrics[lvl].porosityDiffPp, q.maxAxisDiffPp);
      metrics[lvl].linearToneDiffPct  = std::max(metrics[lvl].linearToneDiffPct, q.linearToneDiffPct);

      if(crownBake) {
        packCrownLevel(result,nodes,curGrid,levelBricks,gridOrigin,voxelSizeCm,posStep,mat,clusterLevel,
                       meshBMin,meshBMax,lvl,crownLevelMult,config.rigBones);
        continue;
        }

      // A transition owns one set of bricks and its finer children. Empty sets are
      // merged below, before encoding the links in either direction.
      const uint32_t firstGroup = lvl == 0 ? firstV0Group : uint32_t(result.graph.groups.size());
      std::vector<std::vector<BuiltBrickEntry>> byGroup;
      const bool noChildren = voxelOnly && lvl == 0u;
      if(noChildren) {
        byGroup.push_back(std::move(levelBricks));
        } else if(lvl == 0u) {
        byGroup.resize(v0Centers.size());
        for(auto& be : levelBricks)
          byGroup[be.ownerGroup].push_back(std::move(be));
        } else {
        constexpr size_t stride = 8u;
        std::vector<std::pair<uint32_t, uint32_t>> keys(prevLevelClusterIndices.size());
        for(size_t i = 0u; i < prevLevelClusterIndices.size(); ++i) {
          const uint32_t ci = prevLevelClusterIndices[i];
          keys[i] = {morton3D(result.voxelClusters[ci].bounds.center, meshBMin, meshBMax), ci};
          }
        std::sort(keys.begin(), keys.end());
        for(size_t i = 0u; i < keys.size(); ++i)
          prevLevelClusterIndices[i] = keys[i].second;

        std::vector<GroupCenter> parentGroupCenters;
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
          parentGroupCenters.push_back({gBounds.center, uint32_t(parentGroupCenters.size())});
          }

        // Assign each brick at this level to its closest parent group.
        partitionCenters(parentGroupCenters);
        byGroup.resize(parentGroupCenters.size());
        for(auto& be : levelBricks) {
          const ClusterLod::Point bcPos = {
            gridOrigin[0] + (float(be.brickCoord.x) * 4.f + 2.f) * voxelSizeCm,
            gridOrigin[1] + (float(be.brickCoord.y) * 4.f + 2.f) * voxelSizeCm,
            gridOrigin[2] + (float(be.brickCoord.z) * 4.f + 2.f) * voxelSizeCm,
            };
          const uint32_t bestGi = nearestGroup(parentGroupCenters, bcPos).second;
          byGroup[bestGi].push_back(std::move(be));
          }
        }

      // A small shoot may fit into fewer bricks than it has transition groups.
      // Link those children to real neighbours instead of adding white, unrigged voxels.
      auto& groups = result.graph.groups;
      if(std::ranges::any_of(byGroup, [](const auto& b) { return b.empty(); })) {
        std::vector<GroupCenter> occupied;
        std::vector<uint32_t> parent(byGroup.size());
        for(uint32_t i = 0; i < byGroup.size(); ++i)
          if(!byGroup[i].empty()) {
            parent[i] = firstGroup + uint32_t(occupied.size());
            occupied.push_back({groups[firstGroup + i].bounds.center, i});
            }
        if(occupied.empty())
          throw std::runtime_error("empty voxel level");
        partitionCenters(occupied);
        for(uint32_t i = 0; i < byGroup.size(); ++i)
          if(byGroup[i].empty()) {
            const auto& src = groups[firstGroup + i];
            const uint32_t dst = nearestGroup(occupied, src.bounds.center).second;
            auto& target = groups[firstGroup + dst];
            target.bounds = mergeSpheres(target.bounds, src.bounds);
            target.errorCm = std::max(target.errorCm, src.errorCm);
            parent[i] = parent[dst];
            }
        auto reparent = [&](auto& clusters, const auto& children) {
          for(uint32_t ci : children) {
            auto& id = clusters[ci].parentGroup;
            id = parent.at(id - firstGroup);
            }
          };
        if(lvl == 0u)
          reparent(result.graph.clusters, terminalClusters);
        else
          reparent(result.voxelClusters, prevLevelClusterIndices);
        for(uint32_t i = 0; i < byGroup.size(); ++i)
          if(!byGroup[i].empty())
            groups[parent[i]] = groups[firstGroup + i];
        groups.resize(firstGroup + occupied.size());
        std::erase_if(byGroup, [](const auto& b) { return b.empty(); });
        }

      std::vector<uint32_t> curLevelClusterIndices;
      for(uint32_t i = 0; i < byGroup.size(); ++i) {
        const size_t before = result.voxelClusters.size();
        const uint32_t refined = noChildren ? ClusterLod::NoGroup : firstGroup + i;
        packBricksIntoClusters(byGroup[i], gridOrigin, voxelSizeCm, posStep, mat, clusterLevel,
                               refined, meshBMin, meshBMax, result.voxelClusters);
        for(size_t ci = before; ci < result.voxelClusters.size(); ++ci) {
          if(!noChildren) {
            auto& bounds = groups[refined].bounds;
            bounds = mergeSpheres(bounds, result.voxelClusters[ci].bounds);
            }
          curLevelClusterIndices.push_back(uint32_t(ci));
          }
        }

      metrics[lvl].clusterCount += uint32_t(curLevelClusterIndices.size());
      prevLevelClusterIndices = std::move(curLevelClusterIndices);

      if(lvl + 1u < levelCount) {
        auto nextGrid = downsampleGrid2x(curGrid);
        if(nextGrid.empty())
          break;
        curGrid = std::move(nextGrid);
        }
      }

    // Both controls must have identical masks and brick partitions. Disable
    // the transition only after computing that partition in the fixed cook.
    if(crownBake && !config.adaptiveMotion)
      std::fill(result.motionErrors.begin(),result.motionErrors.end(),KeepBothBones);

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
    };

  // A closed sector and the remaining crown share a rig and material but never
  // replace each other. Each bake appends its own groups to the same graph.
  for(uint32_t mat = 0; mat < config.materialIsFoliage.size(); ++mat) {
    if(config.materialIsFoliage[mat] == 0u)
      continue;
    if(split && (!contours || mat == config.sectorMaterial)) {
      auto sector = config;
      sector.instances = {};
      bakeMaterial(mat, sector);
      if(contours)
        continue;
      }
    auto crown = config;
    if(contours)
      crown.closedFoliage = false;
    bakeMaterial(mat, crown);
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
  const bool skinned = vc.bricks.front().secondBone!=NoBone;
  const bool surface = !vc.bricks.front().surfaces.empty();
  const bool oriented = !vc.bricks.front().surfaceAxes.empty();
  const uint32_t format = oriented ? VoxelFormatOriented : surface ? VoxelFormatSurface :
                          skinned ? VoxelFormatSkinned : VoxelFormatCompact;
  brickWordsOut.reserve(vc.bricks.size() * (BrickHeaderWords+uint32_t(skinned)));
  attrWordsOut.clear();
  uint32_t totalCells = 0;

  ClusterLod::Sphere bounds {{0.f, 0.f, 0.f}, -1.f};
  bool anyBone = false;

  for(const auto& b : vc.bricks) {
    if((b.secondBone!=NoBone)!=skinned || (skinned && (b.secondBone>=NoBone || b.boneId>=NoBone ||
       b.motionError>KeepBothBones || b.boneId>=rigBones.size() || b.secondBone>=rigBones.size())))
      throw std::runtime_error("Invalid skinned voxel binding");
    if(b.occMask == 0u || b.bx > MaxGridCoord || b.by > MaxGridCoord || b.bz > MaxGridCoord)
      throw std::runtime_error("ClusterVoxels::encodeVoxelClusterToWords: invalid brick mask or coordinates");
    const uint32_t occCount = uint32_t(std::popcount(b.occMask));
    if(b.voxelAttrs.size() != occCount)
      throw std::runtime_error("ClusterVoxels::encodeVoxelClusterToWords: voxelAttrs size mismatch");
    if((surface && !skinned) || b.surfaces.size()!=(surface ? occCount : 0u))
      throw std::runtime_error("Invalid voxel surface table");
    if((oriented && !surface) || b.surfaceAxes.size()!=(oriented ? occCount : 0u))
      throw std::runtime_error("Invalid voxel surface axis table");
    if(totalCells + occCount > 0xFFFFu)
      throw std::runtime_error("ClusterVoxels::encodeVoxelClusterToWords: total occupied voxels exceed uint16");

    const uint32_t attrStart = totalCells;
    for(size_t k=0; k<occCount; ++k) {
      const auto attr = uint32_t(b.voxelAttrs[k]);
      if(surface) {
        attrWordsOut.push_back(attr | (uint32_t(b.surfaces[k])<<16));
        if(oriented)
          attrWordsOut.push_back(b.surfaceAxes[k]);
        }
      else if((totalCells&1u)==0)
        attrWordsOut.push_back(attr);
      else
        attrWordsOut.back() |= attr<<16;
      ++totalCells;
      }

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
                        (uint32_t(b.meanCoverage) << 16u) | (uint32_t(skinned)<<31u);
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
      const ClusterLod::Skin sk {boneId, skinned ? b.secondBone : boneId, skinned ? b.weight : uint8_t(255)};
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

  if(skinned)
    for(const auto& b : vc.bricks)
      brickWordsOut.push_back(b.secondBone | (uint32_t(b.weight)<<12) | (uint32_t(b.motionError)<<20));

  const uint32_t cFlags = ClusterPages::ClusterFlagVoxel |
                          (anyBone ? ClusterPages::ClusterFlagTreeSkin : 0u);

  headerOut = ClusterPages::InPageCluster {};
  headerOut.bounds             = bounds;
  headerOut.qOrigin[0]         = qx;
  headerOut.qOrigin[1]         = qy;
  headerOut.qOrigin[2]         = qz;
  headerOut.materialAndCounts  = (vc.material & 0xFFFFu) |
                                 ((uint32_t(vc.bricks.size()) & 0xFFu) << 16u) |
                                 (format << 24u);
  headerOut.bitCounts          = (vc.level & 0x7Fu) << 25u;
  headerOut.colorBitsAndStride = ((BrickHeaderWords & 0xFFu) << 16u) | ((cFlags & 0xFu) << 28u);
  headerOut.baseColor          = vc.baseColor;
  headerOut.qUvOrigin[0]       = int32_t(brickWordsOut.size() + attrWordsOut.size());
  headerOut.qUvOrigin[1]       = int32_t(totalCells);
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
  const bool oriented = voxelFormat==VoxelFormatOriented;
  const bool surface = voxelFormat==VoxelFormatSurface || oriented;
  const bool skinned = voxelFormat==VoxelFormatSkinned || surface;
  if(brickCount == 0u || brickCount > MaxBricksPerCluster || (!skinned && voxelFormat != VoxelFormatCompact))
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
  const uint32_t brickWordsNeed = brickCount * (BrickHeaderWords+uint32_t(skinned));
  const uint32_t attrWordsNeed  = oriented ? 2u*totalOccVoxels : surface ? totalOccVoxels : (totalOccVoxels + 1u) / 2u;
  if(surface && (totalOccVoxels>brickCount*VoxelsPerBrick ||
                 uint32_t(cl.qUvOrigin[0])!=brickWordsNeed+attrWordsNeed))
    return false;
  if(brickWordOff > totalWords || brickWordsNeed > totalWords - brickWordOff ||
     attrWordOff > totalWords  || attrWordsNeed  > totalWords - attrWordOff)
    return false;
  if(pageWords.size() < totalWords || (skinned && attrWordOff!=brickWordOff+brickWordsNeed))
    return false;

  for(uint32_t bi = 0; bi < brickCount; ++bi) {
    const uint32_t base = brickWordOff + bi * BrickHeaderWords;
    const uint64_t mask = uint64_t(pageWords[base + 0u]) | (uint64_t(pageWords[base + 1u]) << 32u);
    if(mask == 0u)
      return false;
    if((pageWords[base+5u]>>31u)!=uint32_t(skinned))
      return false;
    if(skinned && (((pageWords[base+2u]>>18u)&4095u)==NoBone ||
                   (pageWords[attrWordOff-brickCount+bi]&4095u)==NoBone))
      return false;
    const uint32_t attrStart = pageWords[base + 5u] & 0xFFFFu;
    const uint32_t occCount  = uint32_t(std::popcount(mask));
    if(attrStart > totalOccVoxels || occCount > totalOccVoxels - attrStart)
      return false;
    }
  return true;
  }

void writeRestBounds(std::span<uint8_t> pageBytes) {
  ClusterPages::InPageHeader hdr {};
  std::memcpy(&hdr, pageBytes.data(), sizeof(hdr));
  for(uint32_t c = 0; c < hdr.clusterCount; ++c) {
    uint8_t* at = pageBytes.data() + size_t(hdr.clusterTableWordOffset) * 4u + size_t(c) * sizeof(ClusterPages::InPageCluster);
    ClusterPages::InPageCluster cl {};
    std::memcpy(&cl, at, sizeof(cl));
    if((cl.clusterFlags() & ClusterPages::ClusterFlagVoxel) == 0u || cl.triangleCount() == VoxelFormatCompact)
      continue;

    const uint32_t count = cl.vertexCount();
    const auto     word  = [&](uint32_t i) {
      uint32_t w = 0;
      std::memcpy(&w, pageBytes.data() + size_t(i) * 4u, 4u);
      return w;
      };
    std::array<std::array<uint32_t,6>,MaxBricksPerCluster> box; // occupied cells: lo, hi
    std::array<uint32_t,6> all = {~0u,~0u,~0u,0u,0u,0u};
    uint32_t bones[2] = {NoBone, NoBone};
    bool     fits     = true;
    for(uint32_t i = 0; i < count && fits; ++i) {
      const uint32_t base = cl.vertexWordOffset() + i * BrickHeaderWords;
      const uint64_t mask = uint64_t(word(base)) | (uint64_t(word(base + 1u)) << 32u);
      const uint32_t w2   = word(base + 2u);
      auto& b = box[i];
      b = {4u,4u,4u,0u,0u,0u};
      for(uint64_t m = mask; m != 0u; m &= m - 1u) {
        const auto v = uint32_t(std::countr_zero(m));
        for(uint32_t a = 0; a < 3u; ++a) {
          const uint32_t cell = (v >> (2u * a)) & 3u;
          b[a]      = std::min(b[a], cell);
          b[a + 3u] = std::max(b[a + 3u], cell + 1u);
          }
        }
      for(uint32_t a = 0; a < 3u; ++a) {
        const uint32_t offset = (w2 >> (6u * a)) & 0x3Fu;
        b[a]       += offset;
        b[a + 3u]  += offset;
        all[a]      = std::min(all[a], b[a]);
        all[a + 3u] = std::max(all[a + 3u], b[a + 3u]);
        }
      for(const uint32_t bone : {(w2 >> 18u) & 0xFFFu, word(cl.indexWordOffset() - count + i) & 0xFFFu}) {
        if(bone == bones[0] || bone == bones[1])
          continue;
        if(bones[1] != NoBone)
          fits = false;
        bones[bones[0] == NoBone ? 0 : 1] = bone;
        }
      }
    if(!fits)
      continue;
    if(bones[1] == NoBone)
      bones[1] = bones[0];

    uint32_t r2 = 0; // in half cells
    for(uint32_t i = 0; i < count; ++i) {
      uint32_t d2 = 0;
      for(uint32_t a = 0; a < 3u; ++a) {
        const int32_t  mid = int32_t(all[a] + all[a + 3u]);
        const uint32_t d   = uint32_t(std::max(std::abs(2 * int32_t(box[i][a]) - mid), std::abs(2 * int32_t(box[i][a + 3u]) - mid)));
        d2 += d * d;
        }
      r2 = std::max(r2, d2);
      }
    cl.bitCounts    = (cl.bitCounts & 0xFE000000u) | bones[0] | (bones[1] << 12u) | (1u << 24u);
    cl.qUvOrigin[0] = int32_t((all[0] + all[3]) | ((all[1] + all[4]) << 8u) | ((all[2] + all[5]) << 16u));
    cl.qUvOrigin[1] = std::bit_cast<int32_t>(0.5f * cl.uvStep * std::sqrt(float(r2)));
    std::memcpy(at, &cl, sizeof(cl));
    }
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
    const bool oriented = cl.triangleCount()==VoxelFormatOriented;
    const bool surface = cl.triangleCount()==VoxelFormatSurface || oriented;
    if(cl.triangleCount()==VoxelFormatSkinned || surface) {
      const auto skin = words[attrWordOff-brickCount+bi];
      b.secondBone = uint16_t(skin&4095u);
      b.weight = uint8_t((skin>>12u)&255u);
      b.motionError = uint16_t(skin>>20u);
      }

    const uint32_t attrStart = w5 & 0xFFFFu;
    const uint32_t occCount  = uint32_t(std::popcount(b.occMask));
    b.voxelAttrs.resize(occCount);
    b.surfaces.resize(surface ? occCount : 0u);
    b.surfaceAxes.resize(oriented ? occCount : 0u);
    for(uint32_t k = 0; k < occCount; ++k) {
      const uint32_t idx   = attrStart + k;
      const uint32_t word  = words[attrWordOff + (oriented ? 2u*idx : surface ? idx : (idx >> 1u))];
      if(oriented)
        b.surfaceAxes[k] = words[attrWordOff+2u*idx+1u];
      const uint32_t shift = !surface && (idx & 1u) ? 16u : 0u;
      if(surface)
        b.surfaces[k] = uint16_t(word>>16);
      b.voxelAttrs[k] = uint16_t((word >> shift) & 0xFFFFu);
      }
    }
  return true;
  }

size_t appendVoxelProxyToGraph(const VoxelCluster& vc,
                               ClusterLod::Graph& graph,
                               uint32_t parentGroup,
                               uint32_t coarsenThresholdVoxels,
                               bool colorInUv) {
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

  const std::array<float,2> uv = {colorInUv ? float(vc.baseColor & 0xFFFFFFu) : 0.f, 0.f};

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
        graph.vertices.push_back(ClusterLod::Vertex{q.p[ci], q.normal, uv, vc.baseColor});
        for(size_t a = 0; a < 3u; ++a) {
          cMin[a] = std::min(cMin[a], q.p[ci][a]);
          cMax[a] = std::max(cMax[a], q.p[ci][a]);
          }
        }
      // the engine's front face: the cross product of the edges opposes the normal (gltfmesh.cpp)
      for(const uint32_t corner : {0u, 2u, 1u, 0u, 3u, 2u})
        graph.indices.push_back(uint8_t(vBase + corner));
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

size_t appendVoxelTuftsToGraph(const VoxelCluster& vc, ClusterLod::Graph& graph, uint32_t parentGroup) {
  if(!(vc.voxelSizeCm > 0.f) || vc.bricks.empty())
    return 0u;
  for(const auto& b : vc.bricks)
    if(b.surfaces.size()!=size_t(std::popcount(b.occMask)) ||
       (!b.surfaceAxes.empty() && b.surfaceAxes.size()!=b.surfaces.size()))
      return 0u;

  constexpr uint32_t TuftsPerCluster = std::min(ClusterLod::MaxVertices/6u, ClusterLod::MaxTriangles/8u);
  // front faces outwards: the cross product of the edges opposes the normal (gltfmesh.cpp)
  static constexpr uint8_t Face[8][3] = {{2,0,4},{1,2,4},{3,1,4},{0,3,4},{0,2,5},{2,1,5},{1,3,5},{3,0,5}};

  ClusterLod::Cluster c {};
  ClusterLod::Point   lo {}, hi {};
  size_t              added = 0u;
  const auto flush = [&]() {
    if(c.triangleCount==0u)
      return;
    double r2 = 0.;
    for(size_t a=0; a<3u; ++a) {
      c.bounds.center[a] = 0.5f*(lo[a]+hi[a]);
      const double d = double(hi[a])-double(c.bounds.center[a]);
      r2 += d*d;
      }
    c.bounds.radius = std::nextafter(float(std::sqrt(r2)), Infinity);
    graph.clusters.push_back(c);
    added += c.triangleCount;
    c = {};
    };

  for(const auto& b : vc.bricks) {
    const float    uv   = float(uint32_t(b.baseAlbedo[0]) | (uint32_t(b.baseAlbedo[1])<<8u) | (uint32_t(b.baseAlbedo[2])<<16u));
    const uint32_t at[] = {b.bx, b.by, b.bz};
    size_t         rank = 0u;
    for(auto bits=b.occMask; bits; bits &= bits-1u) {
      const auto     bit  = uint32_t(std::countr_zero(bits));
      const uint32_t axis = b.surfaceAxes.empty() ? 0u : b.surfaceAxes[rank];
      const uint32_t code = b.surfaces[rank++];
      // crownSurface(): the radius holds the share of the cell's face the needles cover. A closed convex body
      // of random orientation covers a quarter of its surface: sqrt(3)*r^2 for an octahedron.
      const float share  = std::min(1.f, std::pow(float((code>>12u)+1u)/(24.f*0.78f), 2.f));
      const float radius = vc.voxelSizeCm*std::sqrt(share/1.7320508f);
      ClusterLod::Point o;
      for(uint32_t a=0; a<3u; ++a)
        o[a] = vc.originCm[a] + (float(at[a]+((bit>>(2u*a))&3u)) + (float((code>>(4u*a))&15u)+0.5f)/16.f)*vc.voxelSizeCm;

      ClusterLod::Point basis[3] = {{1,0,0},{0,1,0},{0,0,1}};
      if(axis!=0u) {
        const auto n = surfaceAxis(axis);
        const auto t = normalize3(std::abs(n[0])<0.9f ? ClusterLod::Point{0.f,n[2],-n[1]}
                                                       : ClusterLod::Point{-n[2],0.f,n[0]});
        basis[0] = t;
        basis[1] = {n[1]*t[2]-n[2]*t[1],n[2]*t[0]-n[0]*t[2],n[0]*t[1]-n[1]*t[0]};
        basis[2] = n;
        }

      if(c.triangleCount==0u) {
        c.level        = 0u;
        c.material     = vc.material;
        c.refinedGroup = ClusterLod::NoGroup;
        c.parentGroup  = parentGroup;
        c.vertexOffset = uint32_t(graph.vertexIndices.size());
        c.indexOffset  = uint32_t(graph.indices.size());
        lo = {Infinity,Infinity,Infinity};
        hi = {-Infinity,-Infinity,-Infinity};
        }
      const auto base = uint8_t(c.vertexCount);
      for(uint32_t v=0; v<6u; ++v) {
        auto n = basis[v/2u];
        if(v&1u)
          for(auto& coord : n)
            coord = -coord;
        float extent = radius;
        if(axis!=0u) {
          // Keep the six tips inside the same DDA cell as the raster sample.
          extent *= v>=4u ? 2.f : 0.5f;
          for(size_t a=0; a<3; ++a) {
            const float center = (float((code>>(4*a))&15u)+0.5f)/16.f;
            if(n[a]!=0.f)
              extent = std::min(extent,((n[a]>0.f ? 1.f : 0.f)-center)*vc.voxelSizeCm/n[a]);
            }
          }
        auto p = o;
        for(size_t a=0; a<3u; ++a) {
          p[a] += n[a]*extent;
          lo[a] = std::min(lo[a],p[a]);
          hi[a] = std::max(hi[a],p[a]);
          }
        graph.vertexIndices.push_back(uint32_t(graph.vertices.size()));
        graph.vertices.push_back(ClusterLod::Vertex{p, n, {uv, 0.f}, vc.baseColor});
        }
      for(const auto& f : Face)
        for(const uint8_t v : f)
          graph.indices.push_back(uint8_t(base+v));
      c.vertexCount   += 6u;
      c.triangleCount += 8u;
      if(c.triangleCount==TuftsPerCluster*8u)
        flush();
      }
    }
  flush();
  return added;
  }

} // namespace ClusterVoxels
