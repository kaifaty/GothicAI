#include "clusterpages.h"
#include "clustervoxels.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace ClusterPages {

namespace {

constexpr float Infinity = std::numeric_limits<float>::infinity();
constexpr uint32_t NoLocalGroup = 0xFFFFu;
constexpr uint32_t OctBits = 8u;
constexpr uint32_t OctMax = (1u << OctBits) - 1u;

uint32_t bitsNeeded(uint32_t maxDelta) {
  if(maxDelta == 0u)
    return 0u;
  return 32u - uint32_t(std::countl_zero(maxDelta));
  }

float nextPow2Step(double maxAbs, float minStep, double maxRangeLimit) {
  double step = double(minStep);
  if(!(step > 0.0) || !std::isfinite(step))
    step = double(DefaultWorldPositionStep);
  while(maxAbs > maxRangeLimit * step)
    step *= 2.0;
  return float(step);
  }

float choosePositionStep(const ClusterLod::Graph& graph, const BuildOptions& options) {
  double maxAbs = 0.0;
  double minP[3] = {Infinity, Infinity, Infinity};
  double maxP[3] = {-Infinity, -Infinity, -Infinity};
  for(const auto& v : graph.vertices) {
    for(size_t a = 0; a < 3; ++a) {
      const double c = double(v.position[a]);
      maxAbs = std::max(maxAbs, std::fabs(c));
      minP[a] = std::min(minP[a], c);
      maxP[a] = std::max(maxP[a], c);
      }
    }
  float step = options.minPositionStep;
  if(!options.fixedPositionStep && !graph.vertices.empty()) {
    const double extent = std::max({maxP[0] - minP[0], maxP[1] - minP[1], maxP[2] - minP[2]});
    // Target ~14-bit resolution across the full object extent (all clusters share this exact grid -> 0 cracks).
    step = nextPow2Step(extent, step, 16384.0);
    }
  // Keep |q| <= 2^29 so qOrigin + delta fits comfortably in int32_t.
  return nextPow2Step(maxAbs, step, double(1u << 29u));
  }

float chooseUvStep(const ClusterLod::Graph& graph, float minUvStep) {
  double maxAbs = 0.0;
  for(const auto& v : graph.vertices)
    maxAbs = std::max(maxAbs, std::max(std::fabs(double(v.uv[0])), std::fabs(double(v.uv[1]))));
  // One consistent asset-wide power-of-two UV lattice so shared UVs across adjacent clusters
  // always decode bit-identically (zero texture seams), keeping |qUv| <= 2^29 for int32_t.
  return nextPow2Step(maxAbs, minUvStep, double(1u << 29u));
  }

// Deterministic bit writer into a uint32_t word stream.
class BitWriter {
  public:
    explicit BitWriter(std::vector<uint32_t>& dst) : words(dst) {}

    void write(uint32_t value, uint32_t bitCount) {
      if(bitCount == 0u)
        return;
      const uint32_t mask = bitCount >= 32u ? 0xFFFFFFFFu : ((1u << bitCount) - 1u);
      const uint32_t v = value & mask;
      const uint32_t wordIdx = bitPos >> 5u;
      const uint32_t shift   = bitPos & 31u;
      if(wordIdx >= words.size())
        words.resize(wordIdx + 1u, 0u);
      words[wordIdx] |= (v << shift);
      if(shift + bitCount > 32u) {
        if(wordIdx + 1u >= words.size())
          words.resize(wordIdx + 2u, 0u);
        words[wordIdx + 1u] |= (v >> (32u - shift));
        }
      bitPos += bitCount;
      }

    void alignWord() {
      bitPos = (bitPos + 31u) & ~31u;
      const uint32_t wordCount = bitPos >> 5u;
      if(words.size() < wordCount)
        words.resize(wordCount, 0u);
      }

    uint32_t bitPosition() const { return bitPos; }

  private:
    std::vector<uint32_t>& words;
    uint32_t               bitPos = 0;
  };

uint32_t readBits(std::span<const uint32_t> words, uint32_t baseWord, uint32_t bitOffset, uint32_t bitCount) {
  if(bitCount == 0u)
    return 0u;
  const uint32_t wordIdx = baseWord + (bitOffset >> 5u);
  const uint32_t shift   = bitOffset & 31u;
  if(wordIdx >= words.size())
    return 0u;
  uint32_t val = words[wordIdx] >> shift;
  if(shift + bitCount > 32u) {
    if(wordIdx + 1u >= words.size())
      return 0u;
    val |= (words[wordIdx + 1u] << (32u - shift));
    }
  const uint32_t mask = bitCount >= 32u ? 0xFFFFFFFFu : ((1u << bitCount) - 1u);
  return val & mask;
  }

bool validInPageCluster(const InPageCluster& cl, uint32_t groupCount, uint32_t totalWords) {
  const uint32_t vCount = cl.vertexCount();
  const uint32_t tCount = cl.triangleCount();
  if(vCount == 0u || vCount > ClusterLod::MaxVertices || tCount == 0u || tCount > ClusterLod::MaxTriangles)
    return false;
  const uint32_t lRef = cl.localRefined();
  const uint32_t lPar = cl.localParent();
  if(lPar >= groupCount || (lRef != NoLocalGroup && lRef >= groupCount))
    return false;
  const uint32_t pbX = cl.posBitsX(), pbY = cl.posBitsY(), pbZ = cl.posBitsZ();
  const uint32_t ubU = cl.uvBitsU(),  ubV = cl.uvBitsV();
  const uint32_t cbR = cl.colorBitsR(), cbG = cl.colorBitsG(), cbB = cl.colorBitsB(), cbA = cl.colorBitsA();
  if(cbR > 8u || cbG > 8u || cbB > 8u || cbA > 8u)
    return false;
  const uint32_t smoothNormalBits = (cl.clusterFlags() & ClusterFlagSmoothNormal) != 0u ? (OctBits * 2u) : 0u;
  const uint32_t treeSkinBits     = (cl.clusterFlags() & ClusterFlagTreeSkin) != 0u ? 32u : 0u;
  const uint32_t expectedStride =
    pbX + pbY + pbZ + (OctBits * 2u) + ubU + ubV + cbR + cbG + cbB + cbA + smoothNormalBits + treeSkinBits;
  const uint32_t vStride = cl.vertexBitStride();
  if(vStride < expectedStride)
    return false;
  const uint32_t idxDeltaBits = cl.indexDeltaBits();
  if(idxDeltaBits == 0u || idxDeltaBits > 6u)
    return false;
  if(!std::isfinite(cl.uvStep) || !(cl.uvStep >= 0.f))
    return false;
  const uint32_t triBitStride = 6u + idxDeltaBits * 2u;
  const uint32_t vWordOff = cl.vertexWordOffset();
  const uint32_t iWordOff = cl.indexWordOffset();
  const uint32_t vWordsNeeded = (vCount * vStride + 31u) / 32u;
  const uint32_t iWordsNeeded = (tCount * triBitStride + 31u) / 32u;
  if(vWordOff > totalWords || vWordsNeeded > totalWords - vWordOff ||
     iWordOff > totalWords || iWordsNeeded > totalWords - iWordOff)
    return false;
  return true;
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
  const double newRadius = 0.5 * (dist + double(a.radius) + double(b.radius));
  const double t = dist > 0.0 ? (newRadius - double(a.radius)) / dist : 0.0;
  ClusterLod::Sphere out {};
  out.center[0] = float(double(a.center[0]) + dx * t);
  out.center[1] = float(double(a.center[1]) + dy * t);
  out.center[2] = float(double(a.center[2]) + dz * t);
  // Nudge radius by 1 ULP so containment is strictly conservative under float32 rounding.
  out.radius = std::nextafter(float(newRadius), Infinity);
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
  const uint32_t x = norm(p[0], bmin[0], bmax[0]);
  const uint32_t y = norm(p[1], bmin[1], bmax[1]);
  const uint32_t z = norm(p[2], bmin[2], bmax[2]);
  return expandBits10(x) | (expandBits10(y) << 1u) | (expandBits10(z) << 2u);
  }

struct EncodedCluster {
  uint32_t              globalClusterIndex = 0;
  uint32_t              morton             = 0;
  ClusterLod::Cluster   source {};
  InPageCluster         header {};
  std::vector<uint32_t> vertexWords;
  std::vector<uint32_t> indexWords;

  size_t payloadBytes() const {
    return (vertexWords.size() + indexWords.size()) * sizeof(uint32_t);
    }
  };

uint32_t encodeOctUnit(double x, double y, double z) {
  const double l1 = std::fabs(x) + std::fabs(y) + std::fabs(z);
  double ox = x / l1;
  double oy = y / l1;
  if(z < 0.0) {
    const double sx = ox >= 0.0 ? 1.0 : -1.0;
    const double sy = oy >= 0.0 ? 1.0 : -1.0;
    const double nx = (1.0 - std::fabs(oy)) * sx;
    const double ny = (1.0 - std::fabs(ox)) * sy;
    ox = nx;
    oy = ny;
    }
  const double ux = std::clamp(ox * 0.5 + 0.5, 0.0, 1.0);
  const double uy = std::clamp(oy * 0.5 + 0.5, 0.0, 1.0);
  const uint32_t qx = uint32_t(std::min(double(OctMax), std::floor(ux * double(OctMax) + 0.5)));
  const uint32_t qy = uint32_t(std::min(double(OctMax), std::floor(uy * double(OctMax) + 0.5)));
  return (qx & OctMax) | ((qy & OctMax) << OctBits);
  }

EncodedCluster encodeOneCluster(const ClusterLod::Graph& graph, uint32_t clusterIdx,
                                float posStep, float uvStep,
                                std::span<const ClusterLod::Point> smoothNormals,
                                std::span<const ClusterLod::Skin> vertexSkin,
                                std::span<const float> vertexWindPadCm,
                                float dispPadCm,
                                float matWindPadCm) {
  const auto& c = graph.clusters[clusterIdx];
  if(c.vertexCount == 0u || c.vertexCount > ClusterLod::MaxVertices ||
     c.triangleCount == 0u || c.triangleCount > ClusterLod::MaxTriangles ||
     c.material > 0xFFFFu || c.level > 0x7Fu)
    throw std::runtime_error("ClusterPages::build: cluster exceeds format limits");

  // Order local vertices along the cluster's longest quantized axis (sweep-line order)
  // so every triangle's vertex index span stays narrow (~8-14 -> 4-bit deltas instead of 6-bit).
  std::array<ClusterLod::Vertex, ClusterLod::MaxVertices> rawVerts{};
  std::array<ClusterLod::Point, ClusterLod::MaxVertices>  rawSmooth{};
  std::array<ClusterLod::Skin, ClusterLod::MaxVertices>   rawSkin{};
  std::array<float, ClusterLod::MaxVertices>              rawWindPad{};
  std::array<std::array<int32_t, 3>, ClusterLod::MaxVertices> rawQPos{};
  int32_t rawMinQ[3] = {std::numeric_limits<int32_t>::max(), std::numeric_limits<int32_t>::max(),
                        std::numeric_limits<int32_t>::max()};
  int32_t rawMaxQ[3] = {std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::min(),
                        std::numeric_limits<int32_t>::min()};
  bool clusterHasSkin = false;
  for(uint32_t i = 0; i < c.vertexCount; ++i) {
    const uint32_t gIdx = graph.vertexIndices[c.vertexOffset + i];
    rawVerts[i] = graph.vertices[gIdx];
    rawSmooth[i] = gIdx < smoothNormals.size() ? smoothNormals[gIdx] : rawVerts[i].normal;
    if(!vertexSkin.empty()) {
      const auto& sk = vertexSkin[gIdx];
      if(sk.first >= MaxTreeBones || sk.second >= MaxTreeBones)
        throw std::runtime_error("ClusterPages::build: bone index exceeds 12-bit MaxTreeBones limit");
      rawSkin[i] = sk;
      if(sk.first != 0u || sk.second != 0u)
        clusterHasSkin = true;
      }
    if(!vertexWindPadCm.empty())
      rawWindPad[i] = std::max(0.f, vertexWindPadCm[gIdx]);
    for(size_t a = 0; a < 3; ++a) {
      const int32_t q = quantizeCoord(rawVerts[i].position[a], posStep);
      rawQPos[i][a] = q;
      rawMinQ[a] = std::min(rawMinQ[a], q);
      rawMaxQ[a] = std::max(rawMaxQ[a], q);
      }
    }
  const int64_t spans[3] = {
    int64_t(rawMaxQ[0]) - int64_t(rawMinQ[0]),
    int64_t(rawMaxQ[1]) - int64_t(rawMinQ[1]),
    int64_t(rawMaxQ[2]) - int64_t(rawMinQ[2]),
    };
  std::array<size_t, 3> axes = {0, 1, 2};
  std::sort(axes.begin(), axes.end(), [&](size_t a, size_t b) {
    if(spans[a] != spans[b]) return spans[a] > spans[b];
    return a < b;
    });
  std::array<uint8_t, ClusterLod::MaxVertices> perm{};
  std::iota(perm.begin(), perm.begin() + ptrdiff_t(c.vertexCount), uint8_t(0));
  std::sort(perm.begin(), perm.begin() + ptrdiff_t(c.vertexCount), [&](uint8_t a, uint8_t b) {
    for(size_t ax : axes)
      if(rawQPos[a][ax] != rawQPos[b][ax])
        return rawQPos[a][ax] < rawQPos[b][ax];
    return a < b;
    });
  std::array<uint8_t, ClusterLod::MaxVertices> oldToNew{};
  std::array<ClusterLod::Vertex, ClusterLod::MaxVertices> verts{};
  std::array<ClusterLod::Point, ClusterLod::MaxVertices>  smoothVerts{};
  std::array<ClusterLod::Skin, ClusterLod::MaxVertices>   skinVerts{};
  std::array<float, ClusterLod::MaxVertices>              windPadVerts{};
  std::array<std::array<int32_t, 3>, ClusterLod::MaxVertices> qPos{};
  for(uint32_t newIdx = 0; newIdx < c.vertexCount; ++newIdx) {
    oldToNew[perm[newIdx]] = uint8_t(newIdx);
    verts[newIdx]        = rawVerts[perm[newIdx]];
    smoothVerts[newIdx]  = rawSmooth[perm[newIdx]];
    skinVerts[newIdx]    = rawSkin[perm[newIdx]];
    windPadVerts[newIdx] = rawWindPad[perm[newIdx]];
    qPos[newIdx]         = rawQPos[perm[newIdx]];
    }

  std::array<std::array<uint8_t, 3>, ClusterLod::MaxTriangles> tris{};
  uint32_t maxIdxDelta = 0u;
  for(uint32_t t = 0; t < c.triangleCount; ++t) {
    uint8_t tri[3];
    for(uint32_t k = 0; k < 3u; ++k) {
      const uint8_t rawIdx = graph.indices[c.indexOffset + t * 3u + k];
      if(rawIdx >= c.vertexCount)
        throw std::runtime_error("ClusterPages::build: triangle index exceeds vertexCount");
      tri[k] = oldToNew[rawIdx];
      }
    // Cyclic rotation minimizing max mod-64 forward delta (preserves exact triangle winding!).
    uint32_t bestSpan = 64u;
    std::array<uint8_t, 3> bestTri = {tri[0], tri[1], tri[2]};
    for(uint32_t r = 0; r < 3; ++r) {
      const uint8_t a = tri[r];
      const uint8_t b = tri[(r + 1u) % 3u];
      const uint8_t d = tri[(r + 2u) % 3u];
      const uint32_t span = std::max<uint32_t>((uint32_t(b) - uint32_t(a)) & 63u,
                                               (uint32_t(d) - uint32_t(a)) & 63u);
      if(span < bestSpan) {
        bestSpan = span;
        bestTri = {a, b, d};
        }
      }
    tris[t] = bestTri;
    maxIdxDelta = std::max(maxIdxDelta, bestSpan);
    }
  const uint32_t idxDeltaBits = std::max<uint32_t>(1u, bitsNeeded(maxIdxDelta));

  int32_t minUv[2] = {std::numeric_limits<int32_t>::max(), std::numeric_limits<int32_t>::max()};
  int32_t maxUv[2] = {std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::min()};
  std::array<std::array<int32_t, 2>, ClusterLod::MaxVertices> qUv{};
  for(uint32_t i = 0; i < c.vertexCount; ++i) {
    for(size_t a = 0; a < 2; ++a) {
      const int32_t q = quantizeCoord(verts[i].uv[a], uvStep);
      qUv[i][a] = q;
      minUv[a] = std::min(minUv[a], q);
      maxUv[a] = std::max(maxUv[a], q);
      }
    }

  uint8_t minCol[4] = {255, 255, 255, 255};
  uint8_t maxCol[4] = {0, 0, 0, 0};
  bool greyRgb = true;
  for(uint32_t i = 0; i < c.vertexCount; ++i) {
    const uint32_t col = verts[i].color;
    const uint8_t r = uint8_t(col & 0xFFu);
    const uint8_t g = uint8_t((col >> 8u) & 0xFFu);
    const uint8_t b = uint8_t((col >> 16u) & 0xFFu);
    const uint8_t a = uint8_t((col >> 24u) & 0xFFu);
    if(r != g || g != b)
      greyRgb = false;
    const uint8_t chv[4] = {r, g, b, a};
    for(int ch = 0; ch < 4; ++ch) {
      minCol[ch] = std::min(minCol[ch], chv[ch]);
      maxCol[ch] = std::max(maxCol[ch], chv[ch]);
      }
    }

  const uint32_t posBits[3] = {
    bitsNeeded(uint32_t(int64_t(rawMaxQ[0]) - int64_t(rawMinQ[0]))),
    bitsNeeded(uint32_t(int64_t(rawMaxQ[1]) - int64_t(rawMinQ[1]))),
    bitsNeeded(uint32_t(int64_t(rawMaxQ[2]) - int64_t(rawMinQ[2]))),
    };
  const uint32_t uvBits[2] = {
    bitsNeeded(uint32_t(int64_t(maxUv[0]) - int64_t(minUv[0]))),
    bitsNeeded(uint32_t(int64_t(maxUv[1]) - int64_t(minUv[1]))),
    };
  const uint32_t colBits[4] = {
    bitsNeeded(uint32_t(maxCol[0] - minCol[0])),
    greyRgb ? 0u : bitsNeeded(uint32_t(maxCol[1] - minCol[1])),
    greyRgb ? 0u : bitsNeeded(uint32_t(maxCol[2] - minCol[2])),
    bitsNeeded(uint32_t(maxCol[3] - minCol[3])),
    };
  std::array<uint32_t, ClusterLod::MaxVertices> octShading{};
  std::array<uint32_t, ClusterLod::MaxVertices> octSmooth{};
  bool hasSmoothNormal = false;
  for(uint32_t i = 0; i < c.vertexCount; ++i) {
    octShading[i] = encodeOctNormal8x2(verts[i].normal);
    octSmooth[i]  = encodeOctNormal8x2(smoothVerts[i]);
    if(octSmooth[i] != octShading[i])
      hasSmoothNormal = true;
    }

  const uint32_t clusterFlags =
    (greyRgb ? ClusterFlagGreyRgb : 0u) |
    (hasSmoothNormal ? ClusterFlagSmoothNormal : 0u) |
    (clusterHasSkin ? ClusterFlagTreeSkin : 0u);

  const uint32_t vertexBitStride =
    posBits[0] + posBits[1] + posBits[2] + (OctBits * 2u) +
    uvBits[0] + uvBits[1] + colBits[0] + colBits[1] + colBits[2] + colBits[3] +
    (hasSmoothNormal ? (OctBits * 2u) : 0u) +
    (clusterHasSkin ? 32u : 0u);
  if(vertexBitStride > 255u)
    throw std::runtime_error("ClusterPages::build: vertex bit stride overflow");

  EncodedCluster enc;
  enc.globalClusterIndex = clusterIdx;
  enc.source = c;
  // Expand the cluster's bounding sphere to strictly enclose all decoded quantized vertices
  // plus any offline displacement or wind travel envelope so frustum/Hi-Z/VSM culling never clips.
  ClusterLod::Sphere quantBounds = c.bounds;
  double maxQuantDist = double(c.bounds.radius);
  for(uint32_t i = 0; i < c.vertexCount; ++i) {
    const double qx = double(dequantizeCoord(qPos[i][0], posStep)) - double(quantBounds.center[0]);
    const double qy = double(dequantizeCoord(qPos[i][1], posStep)) - double(quantBounds.center[1]);
    const double qz = double(dequantizeCoord(qPos[i][2], posStep)) - double(quantBounds.center[2]);
    const double vPad = double(std::max(windPadVerts[i], matWindPadCm));
    maxQuantDist = std::max(maxQuantDist, std::sqrt(qx * qx + qy * qy + qz * qz) + vPad);
    }
  if(maxQuantDist > double(quantBounds.radius))
    quantBounds.radius = std::nextafter(float(maxQuantDist), Infinity);
  if(dispPadCm > 0.f && std::isfinite(dispPadCm))
    quantBounds.radius = std::nextafter(float(double(quantBounds.radius) + double(dispPadCm)), Infinity);
  enc.header.bounds = quantBounds;
  enc.header.qOrigin[0] = rawMinQ[0];
  enc.header.qOrigin[1] = rawMinQ[1];
  enc.header.qOrigin[2] = rawMinQ[2];
  enc.header.materialAndCounts =
    (c.material & 0xFFFFu) | ((c.vertexCount & 0xFFu) << 16u) | ((c.triangleCount & 0xFFu) << 24u);
  enc.header.bitCounts =
    (posBits[0] & 0x1Fu) | ((posBits[1] & 0x1Fu) << 5u) | ((posBits[2] & 0x1Fu) << 10u) |
    ((uvBits[0] & 0x1Fu) << 15u) | ((uvBits[1] & 0x1Fu) << 20u) | ((c.level & 0x7Fu) << 25u);
  enc.header.colorBitsAndStride =
    (colBits[0] & 0xFu) | ((colBits[1] & 0xFu) << 4u) | ((colBits[2] & 0xFu) << 8u) |
    ((colBits[3] & 0xFu) << 12u) | ((vertexBitStride & 0xFFu) << 16u) | ((idxDeltaBits & 0xFu) << 24u) |
    ((clusterFlags & 0xFu) << 28u);
  enc.header.baseColor =
    uint32_t(minCol[0]) | (uint32_t(minCol[1]) << 8u) | (uint32_t(minCol[2]) << 16u) | (uint32_t(minCol[3]) << 24u);
  enc.header.qUvOrigin[0] = minUv[0];
  enc.header.qUvOrigin[1] = minUv[1];
  enc.header.uvStep       = uvStep;

  const size_t vWordsNeeded = (size_t(c.vertexCount) * size_t(vertexBitStride) + 31u) / 32u;
  const size_t iWordsNeeded = (size_t(c.triangleCount) * (6u + size_t(idxDeltaBits) * 2u) + 31u) / 32u;
  enc.vertexWords.reserve(vWordsNeeded);
  enc.indexWords.reserve(iWordsNeeded);

  {
    BitWriter vw(enc.vertexWords);
    for(uint32_t i = 0; i < c.vertexCount; ++i) {
      vw.write(uint32_t(int64_t(qPos[i][0]) - int64_t(rawMinQ[0])), posBits[0]);
      vw.write(uint32_t(int64_t(qPos[i][1]) - int64_t(rawMinQ[1])), posBits[1]);
      vw.write(uint32_t(int64_t(qPos[i][2]) - int64_t(rawMinQ[2])), posBits[2]);
      vw.write(octShading[i], OctBits * 2u);
      vw.write(uint32_t(int64_t(qUv[i][0]) - int64_t(minUv[0])), uvBits[0]);
      vw.write(uint32_t(int64_t(qUv[i][1]) - int64_t(minUv[1])), uvBits[1]);
      const uint32_t col = verts[i].color;
      for(int ch = 0; ch < 4; ++ch) {
        const uint8_t v = uint8_t((col >> (ch * 8)) & 0xFFu);
        vw.write(uint32_t(v - minCol[ch]), colBits[ch]);
        }
      if(hasSmoothNormal)
        vw.write(octSmooth[i], OctBits * 2u);
      if(clusterHasSkin) {
        const uint32_t packedSkin =
          (uint32_t(skinVerts[i].first) & 0xFFFu) |
          ((uint32_t(skinVerts[i].second) & 0xFFFu) << 12u) |
          (uint32_t(skinVerts[i].weight) << 24u);
        vw.write(packedSkin, 32u);
        }
      }
    vw.alignWord();
  }
  {
    BitWriter iw(enc.indexWords);
    for(uint32_t t = 0; t < c.triangleCount; ++t) {
      iw.write(tris[t][0], 6u);
      iw.write((uint32_t(tris[t][1]) - uint32_t(tris[t][0])) & 63u, idxDeltaBits);
      iw.write((uint32_t(tris[t][2]) - uint32_t(tris[t][0])) & 63u, idxDeltaBits);
      }
    iw.alignWord();
  }
  return enc;
  }

struct PageDraft {
  bool                  isRoot = false;
  uint32_t              maxLevel = 0;
  std::vector<uint32_t> encodedIndices; // into encoded[]
  };

// O(1)-per-cluster incremental page size estimator using dual generation stamps.
class PageSizer {
  public:
    explicit PageSizer(size_t groupCount) : stamps(groupCount) {}

    void reset() {
      clusterCount = 0u;
      uniqueGroupCount = 0u;
      dataBytes = 0u;
      overflowCommit.clear();
      if(++commitGen == 0u) {
        for(auto& s : stamps)
          s.commit = 0u;
        commitGen = 1u;
        }
      }

    size_t probeCluster(const EncodedCluster& e) {
      beginProbe();
      size_t addGroups = 0u;
      countProbeGroup(e.source.parentGroup, addGroups);
      if(e.source.refinedGroup != ClusterLod::NoGroup)
        countProbeGroup(e.source.refinedGroup, addGroups);
      return computeAlignedBytes(clusterCount + 1u, uniqueGroupCount + addGroups, dataBytes + e.payloadBytes());
      }

    size_t probeBatch(std::span<const EncodedCluster> encoded, std::span<const uint32_t> indices) {
      beginProbe();
      size_t addGroups = 0u;
      size_t addData = 0u;
      for(uint32_t idx : indices) {
        const auto& e = encoded[idx];
        addData += e.payloadBytes();
        countProbeGroup(e.source.parentGroup, addGroups);
        if(e.source.refinedGroup != ClusterLod::NoGroup)
          countProbeGroup(e.source.refinedGroup, addGroups);
        }
      return computeAlignedBytes(clusterCount + indices.size(), uniqueGroupCount + addGroups, dataBytes + addData);
      }

    size_t measureStandalone(std::span<const EncodedCluster> encoded, std::span<const uint32_t> indices) {
      beginProbe();
      size_t groups = 0u;
      size_t bytes = 0u;
      for(uint32_t idx : indices) {
        const auto& e = encoded[idx];
        bytes += e.payloadBytes();
        countStandaloneGroup(e.source.parentGroup, groups);
        if(e.source.refinedGroup != ClusterLod::NoGroup)
          countStandaloneGroup(e.source.refinedGroup, groups);
        }
      return computeAlignedBytes(indices.size(), groups, bytes);
      }

    void commitCluster(const EncodedCluster& e) {
      ++clusterCount;
      dataBytes += e.payloadBytes();
      commitGroup(e.source.parentGroup);
      if(e.source.refinedGroup != ClusterLod::NoGroup)
        commitGroup(e.source.refinedGroup);
      }

    void commitBatch(std::span<const EncodedCluster> encoded, std::span<const uint32_t> indices) {
      for(uint32_t idx : indices)
        commitCluster(encoded[idx]);
      }

  private:
    struct GroupStamp {
      uint32_t commit = 0u;
      uint32_t probe  = 0u;
      };

    static size_t computeAlignedBytes(size_t clusters, size_t groups, size_t payloadBytes) {
      const size_t raw =
        sizeof(InPageHeader) +
        groups * sizeof(InPageGroup) +
        clusters * (sizeof(InPageCluster) + sizeof(uint32_t)) +
        payloadBytes;
      return (raw + PageAlignBytes - 1u) & ~size_t(PageAlignBytes - 1u);
      }

    void beginProbe() {
      overflowProbe.clear();
      if(++probeGen == 0u) {
        for(auto& s : stamps)
          s.probe = 0u;
        probeGen = 1u;
        }
      }

    static bool contains(const std::vector<uint32_t>& vec, uint32_t g) {
      for(uint32_t v : vec)
        if(v == g)
          return true;
      return false;
      }

    void countProbeGroup(uint32_t g, size_t& addGroups) {
      if(g < stamps.size()) {
        if(stamps[g].commit != commitGen && stamps[g].probe != probeGen) {
          stamps[g].probe = probeGen;
          ++addGroups;
          }
        return;
        }
      if(!contains(overflowCommit, g) && !contains(overflowProbe, g)) {
        overflowProbe.push_back(g);
        ++addGroups;
        }
      }

    void countStandaloneGroup(uint32_t g, size_t& groups) {
      if(g < stamps.size()) {
        if(stamps[g].probe != probeGen) {
          stamps[g].probe = probeGen;
          ++groups;
          }
        return;
        }
      if(!contains(overflowProbe, g)) {
        overflowProbe.push_back(g);
        ++groups;
        }
      }

    void commitGroup(uint32_t g) {
      if(g < stamps.size()) {
        if(stamps[g].commit != commitGen) {
          stamps[g].commit = commitGen;
          ++uniqueGroupCount;
          }
        return;
        }
      if(!contains(overflowCommit, g)) {
        overflowCommit.push_back(g);
        ++uniqueGroupCount;
        }
      }

    std::vector<GroupStamp> stamps;
    std::vector<uint32_t>   overflowCommit;
    std::vector<uint32_t>   overflowProbe;
    uint32_t                commitGen = 1u;
    uint32_t                probeGen  = 1u;
    size_t                  clusterCount = 0u;
    size_t                  uniqueGroupCount = 0u;
    size_t                  dataBytes = 0u;
  };

struct LeafEntry {
  ClusterLod::Sphere bounds {};
  ClusterLod::Sphere lodBounds {};
  float              minOwnErrorCm    = 0.f;
  float              maxParentErrorCm = 0.f;
  uint32_t           pageId           = 0;
  uint32_t           clusterStart     = 0;
  uint32_t           clusterCount     = 0;
  uint32_t           levelBand        = 0;
  uint32_t           morton           = 0;
  };

BvhChild buildBvhRange(std::vector<LeafEntry>& leaves, size_t begin, size_t end,
                       std::vector<BvhNode>& nodes) {
  const size_t count = end - begin;
  if(count == 1u) {
    const auto& leaf = leaves[begin];
    BvhChild child {};
    child.bounds           = leaf.bounds;
    child.lodBounds        = leaf.lodBounds;
    child.minOwnErrorCm    = leaf.minOwnErrorCm;
    child.maxParentErrorCm = leaf.maxParentErrorCm;
    child.childIndex       = (leaf.pageId << 10u) | (leaf.clusterStart & 0x3FFu);
    child.flagsAndCount    = BvhLeafBit | (leaf.clusterCount & 0xFFFFu);
    return child;
    }

  const uint32_t nodeIdx = uint32_t(nodes.size());
  nodes.emplace_back();

  const size_t fanout = std::min<size_t>(BvhArity, count);
  ClusterLod::Sphere bounds {{0.f, 0.f, 0.f}, -1.f};
  ClusterLod::Sphere lodBounds {{0.f, 0.f, 0.f}, -1.f};
  float minOwn = Infinity;
  float maxParent = 0.f;

  for(size_t i = 0; i < fanout; ++i) {
    const size_t subBegin = begin + (count * i) / fanout;
    const size_t subEnd   = begin + (count * (i + 1u)) / fanout;
    const BvhChild c = buildBvhRange(leaves, subBegin, subEnd, nodes);
    nodes[nodeIdx].children[i] = c;
    bounds    = mergeSpheres(bounds, c.bounds);
    lodBounds = mergeSpheres(lodBounds, c.lodBounds);
    minOwn    = std::min(minOwn, c.minOwnErrorCm);
    maxParent = std::max(maxParent, c.maxParentErrorCm);
    }

  BvhChild out {};
  out.bounds           = bounds;
  out.lodBounds        = lodBounds;
  out.minOwnErrorCm    = minOwn;
  out.maxParentErrorCm = maxParent;
  out.childIndex       = nodeIdx;
  out.flagsAndCount    = 1u;
  return out;
  }

// Build a level-separated 4-way BVH: each LOD level band gets its own tight spatial sub-BVH,
// then the band roots are combined at the top so error-based culling prunes entire levels in O(1).
void buildBvh(std::vector<LeafEntry>& leaves, std::vector<BvhNode>& nodes) {
  nodes.clear();
  if(leaves.empty())
    return;

  std::sort(leaves.begin(), leaves.end(), [](const LeafEntry& a, const LeafEntry& b) {
    if(a.levelBand != b.levelBand) return a.levelBand < b.levelBand;
    if(a.morton != b.morton)       return a.morton < b.morton;
    if(a.pageId != b.pageId)       return a.pageId < b.pageId;
    return a.clusterStart < b.clusterStart;
    });

  // Collect contiguous ranges per levelBand.
  std::vector<std::pair<size_t, size_t>> bands;
  for(size_t i = 0; i < leaves.size(); ) {
    size_t j = i + 1u;
    while(j < leaves.size() && leaves[j].levelBand == leaves[i].levelBand)
      ++j;
    bands.emplace_back(i, j);
    i = j;
    }

  // Build sub-BVH for each band, then pack band roots into top-level 4-way nodes.
  std::vector<BvhChild> roots;
  roots.reserve(bands.size());
  for(const auto& [b, e] : bands)
    roots.push_back(buildBvhRange(leaves, b, e, nodes));

  if(roots.size() == 1u && !roots[0].isLeaf()) {
    // Move the single root node to index 0 so traversal always starts at node 0.
    const uint32_t rootIdx = roots[0].childIndex;
    if(rootIdx != 0u) {
      std::swap(nodes[0], nodes[rootIdx]);
      // Fix any internal child references pointing to 0 or rootIdx.
      for(auto& n : nodes) {
        for(auto& ch : n.children) {
          if(ch.isValid() && !ch.isLeaf()) {
            if(ch.childIndex == 0u) ch.childIndex = rootIdx;
            else if(ch.childIndex == rootIdx) ch.childIndex = 0u;
            }
          }
        }
      }
    return;
    }

  // Combine band roots bottom-up into 4-way nodes, ending with a single root node at index 0.
  while(roots.size() > BvhArity) {
    std::vector<BvhChild> next;
    for(size_t i = 0; i < roots.size(); i += BvhArity) {
      const size_t n = std::min<size_t>(BvhArity, roots.size() - i);
      if(n == 1u) {
        next.push_back(roots[i]);
        continue;
        }
      const uint32_t nodeIdx = uint32_t(nodes.size());
      nodes.emplace_back();
      ClusterLod::Sphere bounds {{0.f, 0.f, 0.f}, -1.f};
      ClusterLod::Sphere lodBounds {{0.f, 0.f, 0.f}, -1.f};
      float minOwn = Infinity;
      float maxParent = 0.f;
      for(size_t k = 0; k < n; ++k) {
        nodes[nodeIdx].children[k] = roots[i + k];
        bounds    = mergeSpheres(bounds, roots[i + k].bounds);
        lodBounds = mergeSpheres(lodBounds, roots[i + k].lodBounds);
        minOwn    = std::min(minOwn, roots[i + k].minOwnErrorCm);
        maxParent = std::max(maxParent, roots[i + k].maxParentErrorCm);
        }
      BvhChild parent {};
      parent.bounds           = bounds;
      parent.lodBounds        = lodBounds;
      parent.minOwnErrorCm    = minOwn;
      parent.maxParentErrorCm = maxParent;
      parent.childIndex       = nodeIdx;
      parent.flagsAndCount    = 1u;
      next.push_back(parent);
      }
    roots = std::move(next);
    }

  // Place final root node at index 0 (shift existing nodes by +1 so root is unconditionally node 0).
  const uint32_t shift = 1u;
  for(auto& n : nodes)
    for(auto& ch : n.children)
      if(ch.isValid() && !ch.isLeaf())
        ch.childIndex += shift;

  BvhNode rootNode {};
  for(size_t k = 0; k < roots.size(); ++k) {
    rootNode.children[k] = roots[k];
    if(rootNode.children[k].isValid() && !rootNode.children[k].isLeaf())
      rootNode.children[k].childIndex += shift;
    }
  nodes.insert(nodes.begin(), rootNode);
  }

bool sphereIntersectsFarBand(const ClusterLod::Sphere& s, const ClusterLod::View& view) {
  if(!(view.farDepth > 0.f))
    return false;
  const float x = s.center[0] - view.camera[0];
  const float y = s.center[1] - view.camera[1];
  const float z = s.center[2] - view.camera[2];
  const float depth = x * view.forward[0] + y * view.forward[1] + z * view.forward[2];
  return depth + s.radius >= view.farDepth - view.farGuard &&
         depth - s.radius <= view.farDepth + view.farGuard;
  }

void fnvMix(uint64_t& h, const void* data, size_t size) {
  const auto* p = reinterpret_cast<const uint8_t*>(data);
  for(size_t i = 0; i < size; ++i) {
    h ^= uint64_t(p[i]);
    h *= 1099511628211ull;
    }
  }

} // namespace

int32_t quantizeCoord(float value, float step) {
  // Exact power-of-two step: double(value) / double(step) adjusts only exponent (zero rounding error).
  const double scaled = double(value) / double(step);
  const double rounded = std::floor(scaled + 0.5);
  const double clamped = std::clamp(rounded, double(std::numeric_limits<int32_t>::min()),
                                             double(std::numeric_limits<int32_t>::max()));
  return int32_t(clamped);
  }

float dequantizeCoord(int32_t q, float step) {
  return float(q) * step;
  }

uint32_t encodeOctNormal8x2(const ClusterLod::Point& n) {
  double x = double(n[0]);
  double y = double(n[1]);
  double z = double(n[2]);
  const double len = std::sqrt(x * x + y * y + z * z);
  if(len > 1e-12) {
    x /= len;
    y /= len;
    z /= len;
    } else {
    x = 0.0;
    y = 1.0;
    z = 0.0;
    }
  return encodeOctUnit(x, y, z);
  }

ClusterLod::Point decodeOctNormal8x2(uint32_t packed) {
  const uint32_t qx = packed & OctMax;
  const uint32_t qy = (packed >> OctBits) & OctMax;
  const double ox = (double(qx) / double(OctMax)) * 2.0 - 1.0;
  const double oy = (double(qy) / double(OctMax)) * 2.0 - 1.0;
  const double oz = 1.0 - std::fabs(ox) - std::fabs(oy);
  double x = ox;
  double y = oy;
  if(oz < 0.0) {
    const double sx = ox >= 0.0 ? 1.0 : -1.0;
    const double sy = oy >= 0.0 ? 1.0 : -1.0;
    x = (1.0 - std::fabs(oy)) * sx;
    y = (1.0 - std::fabs(ox)) * sy;
    }
  const double len = std::sqrt(x * x + y * y + oz * oz);
  if(len > 1e-12)
    return {float(x / len), float(y / len), float(oz / len)};
  return {0.f, 1.f, 0.f};
  }

struct SmoothNormalAccumulator::Impl {
  struct QuantPosKey {
    int32_t x = 0, y = 0, z = 0;
    bool operator==(const QuantPosKey&) const = default;
    };

  struct Slot {
    double            nx = 0.0, ny = 0.0, nz = 0.0;
    QuantPosKey       key {};
    ClusterLod::Point firstNormal = {0.f, 1.f, 0.f};
    uint32_t          firstOct = 0u;
    uint8_t           occupied = 0u;
    uint8_t           hasFirst = 0u;
    uint8_t           allSameNormal = 1u;
    };

  class QuantPosTable {
    public:
      const Slot* find(const QuantPosKey& key) const {
        if(slots.empty())
          return nullptr;
        const size_t mask = slots.size() - 1u;
        size_t idx = size_t(hashKey(key)) & mask;
        while(slots[idx].occupied) {
          if(slots[idx].key == key)
            return &slots[idx];
          idx = (idx + 1u) & mask;
          }
        return nullptr;
        }

      Slot& getOrInsert(const QuantPosKey& key) {
        if(slots.empty())
          rehash(64u);
        size_t mask = slots.size() - 1u;
        size_t idx = size_t(hashKey(key)) & mask;
        while(slots[idx].occupied) {
          if(slots[idx].key == key)
            return slots[idx];
          idx = (idx + 1u) & mask;
          }
        if(count + 1u > (slots.size() * 7u) / 10u) {
          rehash(slots.size() * 2u);
          mask = slots.size() - 1u;
          idx = size_t(hashKey(key)) & mask;
          while(slots[idx].occupied)
            idx = (idx + 1u) & mask;
          }
        Slot& s = slots[idx];
        s.occupied      = 1u;
        s.key           = key;
        s.hasFirst      = 0u;
        s.allSameNormal = 1u;
        s.nx            = 0.0;
        s.ny            = 0.0;
        s.nz            = 0.0;
        ++count;
        return s;
        }

    private:
      static uint64_t splitmix64(uint64_t x) {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30u)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27u)) * 0x94D049BB133111EBull;
        return x ^ (x >> 31u);
        }

      static uint64_t hashKey(const QuantPosKey& k) {
        const uint64_t h = splitmix64(uint64_t(uint32_t(k.x)) | (uint64_t(uint32_t(k.y)) << 32u));
        return splitmix64(h ^ uint64_t(uint32_t(k.z)));
        }

      void rehash(size_t newCap) {
        std::vector<Slot> next(newCap);
        const size_t mask = newCap - 1u;
        for(const auto& s : slots) {
          if(!s.occupied)
            continue;
          size_t idx = size_t(hashKey(s.key)) & mask;
          while(next[idx].occupied)
            idx = (idx + 1u) & mask;
          next[idx] = s;
          }
        slots = std::move(next);
        }

      std::vector<Slot> slots;
      size_t            count = 0u;
    };

  QuantPosTable l0Accum;
  QuantPosTable nonL0Accum;

  static std::array<double, 3> normalizeUnit(const ClusterLod::Point& n) {
    const double len = std::sqrt(double(n[0]) * double(n[0]) +
                                 double(n[1]) * double(n[1]) +
                                 double(n[2]) * double(n[2]));
    if(len > 1e-12)
      return {double(n[0]) / len, double(n[1]) / len, double(n[2]) / len};
    return {0.0, 1.0, 0.0};
    }

  static QuantPosKey quantKey(const ClusterLod::Point& p, float step) {
    return {quantizeCoord(p[0], step), quantizeCoord(p[1], step), quantizeCoord(p[2], step)};
    }

  static double cornerAngle(const ClusterLod::Point& a, const ClusterLod::Point& b, const ClusterLod::Point& c) {
    const double ux = double(b[0]) - double(a[0]);
    const double uy = double(b[1]) - double(a[1]);
    const double uz = double(b[2]) - double(a[2]);
    const double vx = double(c[0]) - double(a[0]);
    const double vy = double(c[1]) - double(a[1]);
    const double vz = double(c[2]) - double(a[2]);
    const double cx = uy * vz - uz * vy;
    const double cy = uz * vx - ux * vz;
    const double cz = ux * vy - uy * vx;
    const double crossLen = std::sqrt(cx * cx + cy * cy + cz * cz);
    const double dotVal   = ux * vx + uy * vy + uz * vz;
    if(crossLen <= 1e-18 && std::fabs(dotVal) <= 1e-18)
      return 0.0;
    return std::atan2(crossLen, dotVal);
    }

  static ClusterLod::Point finalize(const Slot& acc) {
    if(acc.allSameNormal)
      return acc.firstNormal;
    const double len = std::sqrt(acc.nx * acc.nx + acc.ny * acc.ny + acc.nz * acc.nz);
    if(len > 1e-12)
      return {float(acc.nx / len), float(acc.ny / len), float(acc.nz / len)};
    return acc.firstNormal;
    }
  };

SmoothNormalAccumulator::SmoothNormalAccumulator(float positionStep)
  : posStep(positionStep), impl(new Impl()) {}

SmoothNormalAccumulator::~SmoothNormalAccumulator() {
  delete impl;
  }

SmoothNormalAccumulator::SmoothNormalAccumulator(SmoothNormalAccumulator&& o) noexcept
  : posStep(o.posStep), impl(o.impl) {
  o.impl = nullptr;
  }

SmoothNormalAccumulator& SmoothNormalAccumulator::operator=(SmoothNormalAccumulator&& o) noexcept {
  if(this != &o) {
    delete impl;
    posStep = o.posStep;
    impl    = o.impl;
    o.impl  = nullptr;
    }
  return *this;
  }

void SmoothNormalAccumulator::addTriangle(const ClusterLod::Point& p0, const ClusterLod::Point& p1,
                                          const ClusterLod::Point& p2, const ClusterLod::Point& n0,
                                          const ClusterLod::Point& n1, const ClusterLod::Point& n2,
                                          bool isL0) {
  const ClusterLod::Point* pts[3]  = {&p0, &p1, &p2};
  const ClusterLod::Point* nrms[3] = {&n0, &n1, &n2};
  const double angles[3] = {
    Impl::cornerAngle(p0, p1, p2),
    Impl::cornerAngle(p1, p2, p0),
    Impl::cornerAngle(p2, p0, p1),
    };
  auto& targetTable = isL0 ? impl->l0Accum : impl->nonL0Accum;
  for(uint32_t k = 0; k < 3u; ++k) {
    const auto key = Impl::quantKey(*pts[k], posStep);
    const auto un  = Impl::normalizeUnit(*nrms[k]);
    const uint32_t oct = encodeOctUnit(un[0], un[1], un[2]);
    auto& acc = targetTable.getOrInsert(key);
    if(!acc.hasFirst) {
      acc.hasFirst    = 1u;
      acc.firstNormal = {float(un[0]), float(un[1]), float(un[2])};
      acc.firstOct    = oct;
      } else if(oct != acc.firstOct) {
      acc.allSameNormal = 0u;
      }
    if(angles[k] > 0.0) {
      acc.nx += un[0] * angles[k];
      acc.ny += un[1] * angles[k];
      acc.nz += un[2] * angles[k];
      }
    }
  }

ClusterLod::Point SmoothNormalAccumulator::resolve(const ClusterLod::Point& position,
                                                   const ClusterLod::Point& fallbackNormal) const {
  const auto key = Impl::quantKey(position, posStep);
  if(const auto* slot = impl->l0Accum.find(key); slot && slot->hasFirst)
    return Impl::finalize(*slot);
  if(const auto* slot2 = impl->nonL0Accum.find(key); slot2 && slot2->hasFirst)
    return Impl::finalize(*slot2);
  const auto un = Impl::normalizeUnit(fallbackNormal);
  return {float(un[0]), float(un[1]), float(un[2])};
  }

std::vector<ClusterLod::Point> computeSmoothNormals(const ClusterLod::Graph& graph, float positionStep) {
  std::vector<ClusterLod::Point> result(graph.vertices.size(), {0.f, 1.f, 0.f});
  if(graph.vertices.empty())
    return result;

  SmoothNormalAccumulator accum(positionStep);
  for(const auto& c : graph.clusters) {
    const bool isL0 = (c.level == 0u);
    for(uint32_t t = 0; t < c.triangleCount; ++t) {
      const auto& v0 = graph.vertices[graph.vertexIndices[c.vertexOffset + graph.indices[c.indexOffset + t * 3u + 0u]]];
      const auto& v1 = graph.vertices[graph.vertexIndices[c.vertexOffset + graph.indices[c.indexOffset + t * 3u + 1u]]];
      const auto& v2 = graph.vertices[graph.vertexIndices[c.vertexOffset + graph.indices[c.indexOffset + t * 3u + 2u]]];
      accum.addTriangle(v0.position, v1.position, v2.position, v0.normal, v1.normal, v2.normal, isL0);
      }
    }

  for(size_t vi = 0; vi < graph.vertices.size(); ++vi)
    result[vi] = accum.resolve(graph.vertices[vi].position, graph.vertices[vi].normal);
  return result;
  }

Asset build(const ClusterLod::Graph& graph, const BuildOptions& options) {
  Asset asset;
  if(graph.clusters.empty())
    return asset;

  asset.positionStep = choosePositionStep(graph, options);
  const float uvStep = chooseUvStep(graph, options.minUvStep);
  const std::span<const ClusterLod::Group> activeGroups(graph.groups);
  asset.groups = graph.groups;
  asset.groupChildPage.assign(activeGroups.size(), InvalidIndex);

  std::vector<ClusterLod::Point> computedSmooth;
  std::span<const ClusterLod::Point> smoothSpan = options.smoothNormals;
  if(smoothSpan.empty()) {
    computedSmooth = computeSmoothNormals(graph, asset.positionStep);
    smoothSpan = computedSmooth;
    } else if(smoothSpan.size() != graph.vertices.size()) {
    throw std::invalid_argument("ClusterPages::build: smoothNormals size mismatch");
    }

  std::span<const ClusterLod::Skin> skinSpan = options.vertexSkin.empty()
                                                 ? std::span<const ClusterLod::Skin>(graph.skin)
                                                 : options.vertexSkin;
  if(!skinSpan.empty() && skinSpan.size() != graph.vertices.size())
    throw std::invalid_argument("ClusterPages::build: vertexSkin size mismatch");
  if(!options.vertexWindPadCm.empty() && options.vertexWindPadCm.size() != graph.vertices.size())
    throw std::invalid_argument("ClusterPages::build: vertexWindPadCm size mismatch");
  if(!options.rigBones.empty()) {
    if(!validateTreeRig(options.rigBones))
      throw std::invalid_argument("ClusterPages::build: invalid tree wind rig");
    asset.rigBones.assign(options.rigBones.begin(), options.rigBones.end());
    asset.rigHeightCm        = options.rigHeightCm;
    asset.rigMaxWindTravelCm = options.rigMaxWindTravelCm;
    }

  std::vector<float> autoWindPad;
  std::span<const float> windPadSpan = options.vertexWindPadCm;
  if(windPadSpan.empty() && !asset.rigBones.empty() && !skinSpan.empty()) {
    autoWindPad.resize(graph.vertices.size(), 0.f);
    float maxT = 0.f;
    for(size_t vi = 0; vi < graph.vertices.size(); ++vi) {
      autoWindPad[vi] = computeTreeWindTravel(asset.rigBones, graph.vertices[vi].position, skinSpan[vi]);
      maxT = std::max(maxT, autoWindPad[vi]);
      }
    if(asset.rigMaxWindTravelCm < maxT)
      asset.rigMaxWindTravelCm = maxT;
    windPadSpan = autoWindPad;
    }

  // 1. Encode every cluster deterministically on the global position & UV lattices.
  std::vector<EncodedCluster> encoded;
  encoded.reserve(graph.clusters.size() + options.voxelClusters.size());
  ClusterLod::Point bmin = {Infinity, Infinity, Infinity};
  ClusterLod::Point bmax = {-Infinity, -Infinity, -Infinity};
  for(uint32_t i = 0; i < graph.clusters.size(); ++i) {
    const uint32_t matIdx = graph.clusters[i].material;
    const float dispPad = matIdx < options.materialMaxDisplacementCm.size()
                            ? std::max(0.f, options.materialMaxDisplacementCm[matIdx])
                            : 0.f;
    const float matWindPad = matIdx < options.materialWindPadCm.size()
                               ? std::max(0.f, options.materialWindPadCm[matIdx])
                               : 0.f;
    encoded.push_back(encodeOneCluster(graph, i, asset.positionStep, uvStep, smoothSpan,
                                       skinSpan, windPadSpan, dispPad, matWindPad));
    for(size_t a = 0; a < 3; ++a) {
      bmin[a] = std::min(bmin[a], encoded.back().header.bounds.center[a]);
      bmax[a] = std::max(bmax[a], encoded.back().header.bounds.center[a]);
      }
    }
  for(size_t vi = 0; vi < options.voxelClusters.size(); ++vi) {
    const auto& vc = options.voxelClusters[vi];
    const float matWindPad = vc.material < options.materialWindPadCm.size()
                               ? std::max(0.f, options.materialWindPadCm[vc.material])
                               : 0.f;
    EncodedCluster ec {};
    ec.globalClusterIndex  = uint32_t(encoded.size());
    ec.source.bounds       = vc.bounds;
    ec.source.level        = vc.level;
    ec.source.material     = vc.material;
    ec.source.refinedGroup = vc.refinedGroup;
    ec.source.parentGroup  = vc.parentGroup;
    ClusterVoxels::encodeVoxelClusterToWords(vc, asset.positionStep, asset.rigBones, matWindPad,
                                             ec.header, ec.vertexWords, ec.indexWords);
    ec.source.bounds = ec.header.bounds;
    for(size_t a = 0; a < 3; ++a) {
      bmin[a] = std::min(bmin[a], ec.header.bounds.center[a]);
      bmax[a] = std::max(bmax[a], ec.header.bounds.center[a]);
      }
    encoded.push_back(std::move(ec));
    }
  asset.clusterCount = uint32_t(encoded.size());
  for(auto& ec : encoded)
    ec.morton = morton3D(ec.source.bounds.center, bmin, bmax);

  // 2. Partition clusters into Root (terminal) vs Streaming (grouped atomically by parentGroup).
  std::vector<uint32_t> rootClusters;
  std::vector<std::vector<uint32_t>> groupChildren(activeGroups.size());
  for(uint32_t i = 0; i < encoded.size(); ++i) {
    const uint32_t pg = encoded[i].source.parentGroup;
    if(std::isinf(activeGroups[pg].errorCm))
      rootClusters.push_back(i);
    else
      groupChildren[pg].push_back(i);
    }

  // Sort root clusters by spatial Morton code for tight BVH leaves.
  std::sort(rootClusters.begin(), rootClusters.end(), [&](uint32_t a, uint32_t b) {
    if(encoded[a].morton != encoded[b].morton) return encoded[a].morton < encoded[b].morton;
    return a < b;
    });

  std::vector<PageDraft> drafts;
  PageSizer sizer(activeGroups.size());

  // Pack Root pages (all terminal clusters; always resident together).
  {
    PageDraft cur;
    cur.isRoot = true;
    for(uint32_t idx : rootClusters) {
      if(!cur.encodedIndices.empty() && sizer.probeCluster(encoded[idx]) > PageSizeBytes) {
        drafts.push_back(std::move(cur));
        cur = PageDraft {};
        cur.isRoot = true;
        sizer.reset();
        }
      cur.encodedIndices.push_back(idx);
      sizer.commitCluster(encoded[idx]);
      cur.maxLevel = std::max(cur.maxLevel, encoded[idx].source.level);
      }
    if(!cur.encodedIndices.empty())
      drafts.push_back(std::move(cur));
  }
  asset.rootPageCount = uint32_t(drafts.size());

  // Collect non-terminal groups with children; sort by (max child level desc, error desc, spatial Morton).
  struct GroupPack {
    uint32_t              groupId  = 0;
    uint32_t              level    = 0;
    float                 errorCm  = 0.f;
    uint32_t              morton   = 0;
    std::vector<uint32_t> clusters;
    };
  std::vector<GroupPack> streamGroups;
  streamGroups.reserve(activeGroups.size());
  for(uint32_t g = 0; g < groupChildren.size(); ++g) {
    if(groupChildren[g].empty())
      continue;
    GroupPack gp;
    gp.groupId  = g;
    gp.errorCm  = activeGroups[g].errorCm;
    gp.morton   = morton3D(activeGroups[g].bounds.center, bmin, bmax);
    gp.clusters = std::move(groupChildren[g]);
    std::sort(gp.clusters.begin(), gp.clusters.end(), [&](uint32_t a, uint32_t b) {
      if(encoded[a].morton != encoded[b].morton) return encoded[a].morton < encoded[b].morton;
      return a < b;
      });
    for(uint32_t idx : gp.clusters)
      gp.level = std::max(gp.level, encoded[idx].source.level);
    streamGroups.push_back(std::move(gp));
    }

  std::sort(streamGroups.begin(), streamGroups.end(), [](const GroupPack& a, const GroupPack& b) {
    if(a.level != b.level)     return a.level > b.level;
    if(a.morton != b.morton)   return a.morton < b.morton;
    if(a.errorCm != b.errorCm) return a.errorCm > b.errorCm;
    return a.groupId < b.groupId;
    });

  // Pack Streaming pages: every non-terminal group stays atomic inside one page!
  // Also keep pages separated by level band so each page has tight error bounds.
  sizer.reset();
  {
    PageDraft cur;
    cur.isRoot = false;
    uint32_t curLevel = InvalidIndex;
    for(const auto& gp : streamGroups) {
      const size_t groupOnlyBytes = sizer.measureStandalone(encoded, gp.clusters);
      if(groupOnlyBytes > PageSizeBytes) {
        // Pathological oversized group: place into Root pages so atomicity is preserved.
        if(!cur.encodedIndices.empty()) {
          drafts.push_back(std::move(cur));
          cur = PageDraft {};
          sizer.reset();
          curLevel = InvalidIndex;
          }
        PageDraft extraRoot;
        extraRoot.isRoot = true;
        for(uint32_t idx : gp.clusters) {
          if(!extraRoot.encodedIndices.empty() && sizer.probeCluster(encoded[idx]) > PageSizeBytes) {
            drafts.insert(drafts.begin() + ptrdiff_t(asset.rootPageCount), std::move(extraRoot));
            ++asset.rootPageCount;
            extraRoot = PageDraft {};
            extraRoot.isRoot = true;
            sizer.reset();
            }
          extraRoot.encodedIndices.push_back(idx);
          sizer.commitCluster(encoded[idx]);
          extraRoot.maxLevel = std::max(extraRoot.maxLevel, encoded[idx].source.level);
          }
        if(!extraRoot.encodedIndices.empty()) {
          drafts.insert(drafts.begin() + ptrdiff_t(asset.rootPageCount), std::move(extraRoot));
          ++asset.rootPageCount;
          }
        sizer.reset();
        continue;
        }

      if(!cur.encodedIndices.empty() && curLevel != gp.level) {
        drafts.push_back(std::move(cur));
        cur = PageDraft {};
        sizer.reset();
        curLevel = InvalidIndex;
        }

      if(!cur.encodedIndices.empty() && sizer.probeBatch(encoded, gp.clusters) > PageSizeBytes) {
        drafts.push_back(std::move(cur));
        cur = PageDraft {};
        cur.isRoot = false;
        sizer.reset();
        }
      cur.encodedIndices.insert(cur.encodedIndices.end(), gp.clusters.begin(), gp.clusters.end());
      sizer.commitBatch(encoded, gp.clusters);
      curLevel = gp.level;
      cur.maxLevel = std::max(cur.maxLevel, gp.level);
      }
    if(!cur.encodedIndices.empty())
      drafts.push_back(std::move(cur));
  }

  // Record groupChildPage[] for every non-terminal group.
  // Also record which page holds each cluster whose refinedGroup == g (the coarser parent side of g)
  // so we can compute exact DAG page dependencies!
  std::vector<std::vector<uint32_t>> refinedGroupParentPages(activeGroups.size());
  for(uint32_t pageId = 0; pageId < drafts.size(); ++pageId) {
    for(uint32_t idx : drafts[pageId].encodedIndices) {
      const auto& c = encoded[idx].source;
      if(!std::isinf(activeGroups[c.parentGroup].errorCm)) {
        if(asset.groupChildPage[c.parentGroup] == InvalidIndex)
          asset.groupChildPage[c.parentGroup] = pageId;
        }
      if(c.refinedGroup != ClusterLod::NoGroup)
        refinedGroupParentPages[c.refinedGroup].push_back(pageId);
      }
    }

  // 3. Serialize each page into asset.pageBlob and collect BVH leaf entries.
  asset.pages.resize(drafts.size());
  std::vector<LeafEntry> leaves;

  for(uint32_t pageId = 0; pageId < drafts.size(); ++pageId) {
    const auto& draft = drafts[pageId];

    // Reorder clusters inside the page by spatial Morton code for tight BVH leaves.
    std::vector<uint32_t> order = draft.encodedIndices;
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
      if(encoded[a].morton != encoded[b].morton) return encoded[a].morton < encoded[b].morton;
      return a < b;
      });

    // Deduplicate groups referenced by this page in sorted globalGroupIndex order.
    std::vector<uint32_t> localGroups;
    localGroups.reserve(order.size() * 2u);
    for(uint32_t idx : order) {
      const auto& c = encoded[idx].source;
      if(c.refinedGroup != ClusterLod::NoGroup)
        localGroups.push_back(c.refinedGroup);
      localGroups.push_back(c.parentGroup);
      }
    std::sort(localGroups.begin(), localGroups.end());
    localGroups.erase(std::unique(localGroups.begin(), localGroups.end()), localGroups.end());
    if(localGroups.size() >= NoLocalGroup)
      throw std::runtime_error("ClusterPages::build: too many groups in one page");

    auto findLocalGroup = [&](uint32_t globalG) -> uint32_t {
      const auto it = std::lower_bound(localGroups.begin(), localGroups.end(), globalG);
      return uint32_t(it - localGroups.begin());
      };

    // Layout word offsets inside the page.
    const uint32_t groupTableWordOffset   = uint32_t(sizeof(InPageHeader) / 4u);
    const uint32_t clusterTableWordOffset = groupTableWordOffset + uint32_t(localGroups.size() * (sizeof(InPageGroup) / 4u));
    const uint32_t clusterIdsWordOffset   = clusterTableWordOffset + uint32_t(order.size() * (sizeof(InPageCluster) / 4u));
    uint32_t curWord = clusterIdsWordOffset + uint32_t(order.size());

    std::vector<InPageCluster> pageClusters(order.size());
    std::vector<uint32_t> pageClusterIds(order.size());
    ClusterLod::Sphere pageBounds {{0.f, 0.f, 0.f}, -1.f};
    bool pageHasSmoothNormals = false;
    bool pageHasTreeSkin      = false;
    bool pageHasVoxels        = false;

    for(uint32_t localIdx = 0; localIdx < order.size(); ++localIdx) {
      const auto& e = encoded[order[localIdx]];
      InPageCluster hdr = e.header;
      if((hdr.clusterFlags() & ClusterFlagSmoothNormal) != 0u)
        pageHasSmoothNormals = true;
      if((hdr.clusterFlags() & ClusterFlagTreeSkin) != 0u)
        pageHasTreeSkin = true;
      if((hdr.clusterFlags() & ClusterFlagVoxel) != 0u)
        pageHasVoxels = true;
      const uint32_t lRef = e.source.refinedGroup == ClusterLod::NoGroup
                              ? NoLocalGroup
                              : findLocalGroup(e.source.refinedGroup);
      const uint32_t lPar = findLocalGroup(e.source.parentGroup);
      hdr.groupRefs = (lRef & 0xFFFFu) | ((lPar & 0xFFFFu) << 16u);
      const uint32_t vOff = curWord;
      curWord += uint32_t(e.vertexWords.size());
      const uint32_t iOff = curWord;
      curWord += uint32_t(e.indexWords.size());
      if(curWord > PageSizeWords)
        throw std::runtime_error("ClusterPages::build: serialized page exceeds 64 KiB");
      hdr.dataOffsets = (vOff & 0xFFFFu) | ((iOff & 0xFFFFu) << 16u);
      pageClusters[localIdx] = hdr;
      pageClusterIds[localIdx] = e.globalClusterIndex;
      pageBounds = mergeSpheres(pageBounds, e.header.bounds);
      }

    // Pad total page bytes to 16-byte alignment.
    const uint32_t alignedWords = (curWord + 3u) & ~3u;
    const uint32_t byteSize = alignedWords * 4u;
    if(byteSize > PageSizeBytes)
      throw std::runtime_error("ClusterPages::build: aligned page exceeds 64 KiB");

    const uint32_t pageFlags =
      (draft.isRoot ? PageFlagRoot : 0u) |
      (pageHasSmoothNormals ? PageFlagSmoothNormals : 0u) |
      (pageHasTreeSkin ? PageFlagTreeSkin : 0u) |
      (pageHasVoxels ? PageFlagVoxels : 0u);

    InPageHeader inHdr {};
    inHdr.clusterCount           = uint32_t(order.size());
    inHdr.groupCount             = uint32_t(localGroups.size());
    inHdr.groupTableWordOffset   = groupTableWordOffset;
    inHdr.clusterTableWordOffset = clusterTableWordOffset;
    inHdr.positionStep           = asset.positionStep;
    inHdr.pageId                 = pageId;
    inHdr.flags                  = pageFlags;
    inHdr.clusterIdsWordOffset   = clusterIdsWordOffset;

    const uint64_t blobOffset = asset.pageBlob.size();
    asset.pageBlob.resize(size_t(blobOffset) + byteSize, 0u);
    uint8_t* dst = asset.pageBlob.data() + blobOffset;

    std::memcpy(dst, &inHdr, sizeof(inHdr));
    for(size_t g = 0; g < localGroups.size(); ++g) {
      InPageGroup ig {};
      ig.bounds           = activeGroups[localGroups[g]].bounds;
      ig.errorCm          = activeGroups[localGroups[g]].errorCm;
      ig.globalGroupIndex = localGroups[g];
      std::memcpy(dst + size_t(groupTableWordOffset) * 4u + g * sizeof(InPageGroup), &ig, sizeof(ig));
      }
    std::memcpy(dst + size_t(clusterTableWordOffset) * 4u, pageClusters.data(),
                pageClusters.size() * sizeof(InPageCluster));
    std::memcpy(dst + size_t(clusterIdsWordOffset) * 4u, pageClusterIds.data(),
                pageClusterIds.size() * sizeof(uint32_t));
    for(uint32_t localIdx = 0; localIdx < order.size(); ++localIdx) {
      const auto& e = encoded[order[localIdx]];
      const uint32_t vOff = pageClusters[localIdx].vertexWordOffset();
      const uint32_t iOff = pageClusters[localIdx].indexWordOffset();
      if(!e.vertexWords.empty())
        std::memcpy(dst + size_t(vOff) * 4u, e.vertexWords.data(), e.vertexWords.size() * 4u);
      if(!e.indexWords.empty())
        std::memcpy(dst + size_t(iOff) * 4u, e.indexWords.data(), e.indexWords.size() * 4u);
      }

    // Compute DAG dependencies for streaming pages (all coarser streaming pages containing
    // parent clusters whose refinedGroup == cluster.parentGroup).
    std::vector<uint32_t> deps;
    if(!draft.isRoot) {
      for(uint32_t idx : order) {
        const uint32_t pg = encoded[idx].source.parentGroup;
        for(uint32_t depPage : refinedGroupParentPages[pg]) {
          if(depPage != pageId && depPage >= asset.rootPageCount)
            deps.push_back(depPage);
          }
        }
      std::sort(deps.begin(), deps.end());
      deps.erase(std::unique(deps.begin(), deps.end()), deps.end());
      }

    PageHeader ph {};
    ph.bounds       = pageBounds;
    ph.blobOffset   = blobOffset;
    ph.byteSize     = byteSize;
    ph.clusterCount = uint32_t(order.size());
    ph.depOffset    = uint32_t(asset.pageDeps.size());
    ph.depCount     = uint32_t(deps.size());
    ph.flags        = pageFlags;
    ph.maxLevel     = draft.maxLevel;
    asset.pages[pageId] = ph;
    asset.pageDeps.insert(asset.pageDeps.end(), deps.begin(), deps.end());

    // Emit BVH leaves (up to MaxLeafClusters contiguous clusters inside this page).
    for(uint32_t start = 0; start < order.size(); start += MaxLeafClusters) {
      const uint32_t cnt = std::min<uint32_t>(MaxLeafClusters, uint32_t(order.size()) - start);
      LeafEntry leaf {};
      leaf.bounds           = {{0.f, 0.f, 0.f}, -1.f};
      leaf.lodBounds        = {{0.f, 0.f, 0.f}, -1.f};
      leaf.minOwnErrorCm    = Infinity;
      leaf.maxParentErrorCm = 0.f;
      leaf.pageId           = pageId;
      leaf.clusterStart     = start;
      leaf.clusterCount     = cnt;
      leaf.levelBand        = draft.isRoot ? 0xFFFFu : draft.maxLevel;
      for(uint32_t k = 0; k < cnt; ++k) {
        const auto& encCluster = encoded[order[start + k]];
        const auto& c = encCluster.source;
        leaf.bounds = mergeSpheres(leaf.bounds, encCluster.header.bounds);
        const auto& pg = activeGroups[c.parentGroup];
        leaf.lodBounds = mergeSpheres(leaf.lodBounds, pg.bounds);
        leaf.maxParentErrorCm = std::max(leaf.maxParentErrorCm, pg.errorCm);
        if(c.refinedGroup == ClusterLod::NoGroup) {
          leaf.minOwnErrorCm = 0.f;
          } else {
          const auto& rg = activeGroups[c.refinedGroup];
          leaf.lodBounds = mergeSpheres(leaf.lodBounds, rg.bounds);
          leaf.minOwnErrorCm = std::min(leaf.minOwnErrorCm, rg.errorCm);
          }
        }
      leaf.morton = morton3D(leaf.bounds.center, bmin, bmax);
      leaves.push_back(leaf);
      }
    }

  // 4. Build the 4-way Cluster BVH.
  buildBvh(leaves, asset.bvhNodes);
  return asset;
  }

bool validatePageBytes(std::span<const uint8_t> pageBytes, uint32_t expectedPageId,
                       uint32_t expectedClusterCount, float expectedPositionStep,
                       uint32_t groupCount, uint32_t totalClusterCount) {
  if(pageBytes.size() < sizeof(InPageHeader) || pageBytes.size() > PageSizeBytes ||
     (pageBytes.size() % PageAlignBytes) != 0u)
    return false;
  InPageHeader hdr {};
  std::memcpy(&hdr, pageBytes.data(), sizeof(hdr));
  if(hdr.clusterCount != expectedClusterCount || hdr.pageId != expectedPageId ||
     hdr.positionStep != expectedPositionStep)
    return false;
  const uint32_t words = uint32_t(pageBytes.size() / 4u);
  if(hdr.groupTableWordOffset > words ||
     size_t(hdr.groupTableWordOffset) + size_t(hdr.groupCount) * (sizeof(InPageGroup) / 4u) > words ||
     hdr.clusterTableWordOffset > words ||
     size_t(hdr.clusterTableWordOffset) + size_t(hdr.clusterCount) * (sizeof(InPageCluster) / 4u) > words ||
     hdr.clusterIdsWordOffset > words ||
     size_t(hdr.clusterIdsWordOffset) + size_t(hdr.clusterCount) > words)
    return false;
  const uint8_t* pagePtr = pageBytes.data();
  std::span<const uint32_t> pageWords(reinterpret_cast<const uint32_t*>(pagePtr), words);
  for(uint32_t g = 0; g < hdr.groupCount; ++g) {
    InPageGroup ig {};
    std::memcpy(&ig, pagePtr + size_t(hdr.groupTableWordOffset) * 4u + size_t(g) * sizeof(ig), sizeof(ig));
    if(ig.globalGroupIndex >= groupCount)
      return false;
    }
  for(uint32_t ci = 0; ci < hdr.clusterCount; ++ci) {
    InPageCluster cl {};
    std::memcpy(&cl, pagePtr + size_t(hdr.clusterTableWordOffset) * 4u + size_t(ci) * sizeof(cl), sizeof(cl));
    const bool validCl = ((cl.clusterFlags() & ClusterFlagVoxel) != 0u)
                           ? ClusterVoxels::validInPageVoxelCluster(cl, hdr.groupCount, words, pageWords)
                           : validInPageCluster(cl, hdr.groupCount, words);
    if(!validCl)
      return false;
    uint32_t globalIdx = 0;
    std::memcpy(&globalIdx, pagePtr + size_t(hdr.clusterIdsWordOffset + ci) * 4u, 4u);
    if(globalIdx >= totalClusterCount)
      return false;
    }
  return true;
  }

bool validateBvh(std::span<const BvhNode> bvhNodes, std::span<const PageHeader> pages) {
  if(bvhNodes.empty())
    return false;
  for(const auto& node : bvhNodes) {
    for(const auto& ch : node.children) {
      if(!ch.isValid())
        continue;
      if(ch.isLeaf()) {
        const uint32_t pid = ch.leafPageId();
        const uint32_t start = ch.leafClusterStart();
        const uint32_t cnt = ch.leafClusterCount();
        if(pid >= pages.size() || cnt == 0u || start + cnt > pages[pid].clusterCount)
          return false;
        } else {
        if(ch.childIndex >= bvhNodes.size())
          return false;
        }
      }
    }
  // Reject any cycle in the BVH (iterative 3-color DFS from every node, O(V + E)).
  std::vector<uint8_t> color(bvhNodes.size(), 0u); // 0=unvisited, 1=visiting, 2=done
  std::vector<std::pair<uint32_t, uint32_t>> dfsStack;
  dfsStack.reserve(bvhNodes.size());
  for(uint32_t startNode = 0; startNode < bvhNodes.size(); ++startNode) {
    if(color[startNode] != 0u)
      continue;
    color[startNode] = 1u;
    dfsStack.emplace_back(startNode, 0u);
    while(!dfsStack.empty()) {
      auto& [nIdx, childSlot] = dfsStack.back();
      if(childSlot >= BvhArity) {
        color[nIdx] = 2u;
        dfsStack.pop_back();
        continue;
        }
      const auto& ch = bvhNodes[nIdx].children[childSlot++];
      if(!ch.isValid() || ch.isLeaf())
        continue;
      if(color[ch.childIndex] == 1u)
        return false; // cycle detected
      if(color[ch.childIndex] == 0u) {
        color[ch.childIndex] = 1u;
        dfsStack.emplace_back(ch.childIndex, 0u);
        }
      }
    }
  return true;
  }

bool validate(const Asset& asset) {
  if(asset.empty())
    return asset.clusterCount == 0u && asset.rootPageCount == 0u &&
           asset.bvhNodes.empty() && asset.pageBlob.empty();
  if(!(asset.positionStep > 0.f) || !std::isfinite(asset.positionStep))
    return false;
  if(asset.rootPageCount == 0u || asset.rootPageCount > asset.pages.size())
    return false;
  if(asset.groupChildPage.size() != asset.groups.size())
    return false;
  for(uint32_t p : asset.groupChildPage)
    if(p != InvalidIndex && p >= asset.pages.size())
      return false;

  uint64_t totalClusters = 0;
  for(uint32_t pageId = 0; pageId < asset.pages.size(); ++pageId) {
    const auto& ph = asset.pages[pageId];
    if(ph.byteSize < sizeof(InPageHeader) || ph.byteSize > PageSizeBytes || (ph.byteSize % PageAlignBytes) != 0u)
      return false;
    if((ph.blobOffset % PageAlignBytes) != 0u || ph.blobOffset > asset.pageBlob.size() ||
       ph.byteSize > asset.pageBlob.size() - ph.blobOffset)
      return false;
    if(ph.depOffset > asset.pageDeps.size() || ph.depCount > asset.pageDeps.size() - ph.depOffset)
      return false;
    for(uint32_t i = 0; i < ph.depCount; ++i)
      if(asset.pageDeps[ph.depOffset + i] >= asset.pages.size())
        return false;
    std::span<const uint8_t> pageBytes(asset.pageBlob.data() + ph.blobOffset, ph.byteSize);
    if(!validatePageBytes(pageBytes, pageId, ph.clusterCount, asset.positionStep,
                          uint32_t(asset.groups.size()), asset.clusterCount))
      return false;
    totalClusters += ph.clusterCount;
    }
  if(totalClusters != asset.clusterCount)
    return false;
  if(!asset.rigBones.empty() && !validateTreeRig(asset.rigBones))
    return false;
  return validateBvh(asset.bvhNodes, asset.pages);
  }

bool validateTreeRig(std::span<const TreeBone> bones) {
  if(bones.empty() || bones.size() > MaxTreeBones)
    return false;
  for(size_t i = 0; i < bones.size(); ++i) {
    const auto& b = bones[i];
    const auto finite3 = [](const ClusterLod::Point& p) {
      return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
      };
    const float axisLen2 = b.axis[0] * b.axis[0] + b.axis[1] * b.axis[1] + b.axis[2] * b.axis[2];
    if(!finite3(b.pivot) || !finite3(b.axis) || b.kind > 3u)
      return false;
    if(i == 0u && (b.parent != InvalidIndex || b.kind != 0u))
      return false;
    if(i > 0u && (b.parent >= i || b.kind == 0u || axisLen2 < 1e-6f))
      return false;
    }
  return true;
  }

float computeTreeWindTravel(std::span<const TreeBone> bones,
                            const ClusterLod::Point& pos,
                            const ClusterLod::Skin& skin) {
  if(bones.empty())
    return 0.f;
  const auto chain = [&](uint32_t boneIdx) -> double {
    if(boneIdx >= bones.size())
      return 0.0;
    double travel = 0.0;
    for(uint32_t b = boneIdx; b != 0u && b < bones.size(); b = bones[b].parent) {
      const auto& bone = bones[b];
      const double dx = double(pos[0]) - double(bone.pivot[0]);
      const double dy = double(pos[1]) - double(bone.pivot[1]);
      const double dz = double(pos[2]) - double(bone.pivot[2]);
      const double radius = std::sqrt(dx * dx + dy * dy + dz * dz) + travel;
      const double limit = bone.kind < TreeWindAngleLimit.size() ? double(TreeWindAngleLimit[bone.kind]) : 0.0;
      travel += 2.0 * radius * std::sin(0.5 * limit);
      if(bone.parent == InvalidIndex || bone.parent >= b)
        break;
      }
    return travel;
    };
  double best = 0.0;
  if(skin.weight > 0u)
    best = std::max(best, chain(skin.first));
  if(skin.weight < 255u)
    best = std::max(best, chain(skin.second));
  return float(best);
  }

bool decodeCluster(std::span<const uint8_t> pageBytes, uint32_t localClusterIndex, DecodedCluster& out) {
  if(pageBytes.size() < sizeof(InPageHeader) || (pageBytes.size() % 4u) != 0u)
    return false;
  InPageHeader hdr {};
  std::memcpy(&hdr, pageBytes.data(), sizeof(hdr));
  if(localClusterIndex >= hdr.clusterCount)
    return false;
  const uint32_t totalWords = uint32_t(pageBytes.size() / 4u);
  if(size_t(hdr.groupTableWordOffset) + size_t(hdr.groupCount) * (sizeof(InPageGroup) / 4u) > totalWords ||
     size_t(hdr.clusterTableWordOffset) + size_t(hdr.clusterCount) * (sizeof(InPageCluster) / 4u) > totalWords ||
     size_t(hdr.clusterIdsWordOffset) + size_t(hdr.clusterCount) > totalWords)
    return false;

  InPageCluster cl {};
  std::memcpy(&cl, pageBytes.data() + size_t(hdr.clusterTableWordOffset) * 4u + size_t(localClusterIndex) * sizeof(cl),
              sizeof(cl));
  uint32_t globalIdx = 0;
  std::memcpy(&globalIdx, pageBytes.data() + size_t(hdr.clusterIdsWordOffset + localClusterIndex) * 4u, 4u);
  std::span<const uint32_t> words(reinterpret_cast<const uint32_t*>(pageBytes.data()), totalWords);

  if((cl.clusterFlags() & ClusterFlagVoxel) != 0u) {
    if(!ClusterVoxels::validInPageVoxelCluster(cl, hdr.groupCount, totalWords, words))
      return false;
    InPageGroup parGroup {};
    std::memcpy(&parGroup, pageBytes.data() + size_t(hdr.groupTableWordOffset) * 4u + size_t(cl.localParent()) * sizeof(parGroup),
                sizeof(parGroup));
    uint32_t globalRefined = ClusterLod::NoGroup;
    if(cl.localRefined() != NoLocalGroup) {
      InPageGroup refGroup {};
      std::memcpy(&refGroup, pageBytes.data() + size_t(hdr.groupTableWordOffset) * 4u + size_t(cl.localRefined()) * sizeof(refGroup),
                  sizeof(refGroup));
      globalRefined = refGroup.globalGroupIndex;
      }
    out = DecodedCluster {};
    out.isVoxel            = true;
    out.globalClusterIndex = globalIdx;
    out.meta.bounds        = cl.bounds;
    out.meta.level         = cl.level();
    out.meta.material      = cl.material();
    out.meta.refinedGroup  = globalRefined;
    out.meta.parentGroup   = parGroup.globalGroupIndex;
    out.meta.vertexCount   = cl.vertexCount();
    return true;
    }

  if(!validInPageCluster(cl, hdr.groupCount, totalWords))
    return false;
  out.isVoxel = false;

  const uint32_t vCount = cl.vertexCount();
  const uint32_t tCount = cl.triangleCount();
  const uint32_t lRef = cl.localRefined();
  const uint32_t lPar = cl.localParent();

  InPageGroup parGroup {};
  std::memcpy(&parGroup, pageBytes.data() + size_t(hdr.groupTableWordOffset) * 4u + size_t(lPar) * sizeof(parGroup),
              sizeof(parGroup));
  uint32_t globalRefined = ClusterLod::NoGroup;
  if(lRef != NoLocalGroup) {
    InPageGroup refGroup {};
    std::memcpy(&refGroup, pageBytes.data() + size_t(hdr.groupTableWordOffset) * 4u + size_t(lRef) * sizeof(refGroup),
                sizeof(refGroup));
    globalRefined = refGroup.globalGroupIndex;
    }

  const uint32_t vWordOff = cl.vertexWordOffset();
  const uint32_t iWordOff = cl.indexWordOffset();
  const uint32_t vStride  = cl.vertexBitStride();
  const uint32_t idxDeltaBits = cl.indexDeltaBits();
  const uint32_t triBitStride = 6u + idxDeltaBits * 2u;

  const uint32_t pbX = cl.posBitsX(), pbY = cl.posBitsY(), pbZ = cl.posBitsZ();
  const uint32_t ubU = cl.uvBitsU(),  ubV = cl.uvBitsV();
  const uint32_t cbR = cl.colorBitsR(), cbG = cl.colorBitsG(), cbB = cl.colorBitsB(), cbA = cl.colorBitsA();
  const uint32_t baseR = cl.baseColor & 0xFFu;
  const uint32_t baseG = (cl.baseColor >> 8u) & 0xFFu;
  const uint32_t baseB = (cl.baseColor >> 16u) & 0xFFu;
  const uint32_t baseA = (cl.baseColor >> 24u) & 0xFFu;

  out.globalClusterIndex = globalIdx;
  out.meta.bounds        = cl.bounds;
  out.meta.level         = cl.level();
  out.meta.material      = cl.material();
  out.meta.refinedGroup  = globalRefined;
  out.meta.parentGroup   = parGroup.globalGroupIndex;
  out.meta.vertexOffset  = 0;
  out.meta.indexOffset   = 0;
  out.meta.vertexCount   = vCount;
  out.meta.triangleCount = tCount;

  out.vertices.resize(vCount);
  out.smoothNormals.resize(vCount);
  const bool hasSmoothNormal = (cl.clusterFlags() & ClusterFlagSmoothNormal) != 0u;
  const bool hasTreeSkin     = (cl.clusterFlags() & ClusterFlagTreeSkin) != 0u;
  out.skin.resize(hasTreeSkin ? vCount : 0u);
  for(uint32_t v = 0; v < vCount; ++v) {
    uint32_t bit = v * vStride;
    const uint32_t dx = readBits(words, vWordOff, bit, pbX); bit += pbX;
    const uint32_t dy = readBits(words, vWordOff, bit, pbY); bit += pbY;
    const uint32_t dz = readBits(words, vWordOff, bit, pbZ); bit += pbZ;
    const uint32_t oct = readBits(words, vWordOff, bit, OctBits * 2u); bit += OctBits * 2u;
    const uint32_t du = readBits(words, vWordOff, bit, ubU); bit += ubU;
    const uint32_t dv = readBits(words, vWordOff, bit, ubV); bit += ubV;
    const uint32_t dr = readBits(words, vWordOff, bit, cbR); bit += cbR;
    const uint32_t dg = readBits(words, vWordOff, bit, cbG); bit += cbG;
    const uint32_t db = readBits(words, vWordOff, bit, cbB); bit += cbB;
    const uint32_t da = readBits(words, vWordOff, bit, cbA); bit += cbA;
    uint32_t smoothOct = oct;
    if(hasSmoothNormal) {
      smoothOct = readBits(words, vWordOff, bit, OctBits * 2u);
      bit += OctBits * 2u;
      }
    if(hasTreeSkin) {
      const uint32_t packedSkin = readBits(words, vWordOff, bit, 32u);
      bit += 32u;
      out.skin[v] = ClusterLod::Skin{
        uint16_t(packedSkin & 0xFFFu),
        uint16_t((packedSkin >> 12u) & 0xFFFu),
        uint8_t((packedSkin >> 24u) & 0xFFu),
        };
      }
    const bool greyRgb = (cl.clusterFlags() & ClusterFlagGreyRgb) != 0u;
    const uint32_t rr = (baseR + dr) & 0xFFu;
    const uint32_t gg = greyRgb ? rr : ((baseG + dg) & 0xFFu);
    const uint32_t bb = greyRgb ? rr : ((baseB + db) & 0xFFu);
    const uint32_t aa = (baseA + da) & 0xFFu;

    ClusterLod::Vertex vert {};
    vert.position[0] = dequantizeCoord(cl.qOrigin[0] + int32_t(dx), hdr.positionStep);
    vert.position[1] = dequantizeCoord(cl.qOrigin[1] + int32_t(dy), hdr.positionStep);
    vert.position[2] = dequantizeCoord(cl.qOrigin[2] + int32_t(dz), hdr.positionStep);
    vert.normal      = decodeOctNormal8x2(oct);
    vert.uv[0]       = dequantizeCoord(cl.qUvOrigin[0] + int32_t(du), cl.uvStep);
    vert.uv[1]       = dequantizeCoord(cl.qUvOrigin[1] + int32_t(dv), cl.uvStep);
    vert.color       = rr | (gg << 8u) | (bb << 16u) | (aa << 24u);
    out.vertices[v]      = vert;
    out.smoothNormals[v] = hasSmoothNormal ? decodeOctNormal8x2(smoothOct) : vert.normal;
    }

  out.indices.resize(tCount * 3u);
  for(uint32_t t = 0; t < tCount; ++t) {
    const uint32_t baseBit = t * triBitStride;
    const uint32_t i0 = readBits(words, iWordOff, baseBit, 6u);
    const uint32_t i1 = (i0 + readBits(words, iWordOff, baseBit + 6u, idxDeltaBits)) & 63u;
    const uint32_t i2 = (i0 + readBits(words, iWordOff, baseBit + 6u + idxDeltaBits, idxDeltaBits)) & 63u;
    if(i0 >= vCount || i1 >= vCount || i2 >= vCount)
      return false;
    out.indices[t * 3u + 0u] = uint8_t(i0);
    out.indices[t * 3u + 1u] = uint8_t(i1);
    out.indices[t * 3u + 2u] = uint8_t(i2);
    }
  return true;
  }

ClusterLod::Graph decodeToGraph(const Asset& asset) {
  ClusterLod::Graph graph;
  if(asset.empty())
    return graph;
  graph.groups = asset.groups;
  std::vector<DecodedCluster> decoded(asset.clusterCount);
  std::vector<uint8_t> seen(asset.clusterCount, 0u);

  for(const auto& ph : asset.pages) {
    std::span<const uint8_t> pageBytes(asset.pageBlob.data() + ph.blobOffset, ph.byteSize);
    for(uint32_t local = 0; local < ph.clusterCount; ++local) {
      DecodedCluster dc;
      if(!decodeCluster(pageBytes, local, dc) || dc.globalClusterIndex >= asset.clusterCount || seen[dc.globalClusterIndex])
        throw std::runtime_error("ClusterPages::decodeToGraph: corrupted page");
      seen[dc.globalClusterIndex] = 1u;
      decoded[dc.globalClusterIndex] = std::move(dc);
      }
    }

  const bool anySkin = std::ranges::any_of(decoded, [](const DecodedCluster& dc) { return !dc.skin.empty(); });
  graph.clusters.reserve(asset.clusterCount);
  for(uint32_t i = 0; i < asset.clusterCount; ++i) {
    if(!seen[i])
      throw std::runtime_error("ClusterPages::decodeToGraph: missing cluster");
    auto& dc = decoded[i];
    ClusterLod::Cluster c = dc.meta;
    c.vertexOffset = uint32_t(graph.vertexIndices.size());
    c.indexOffset  = uint32_t(graph.indices.size());
    for(size_t vi = 0; vi < dc.vertices.size(); ++vi) {
      graph.vertexIndices.push_back(uint32_t(graph.vertices.size()));
      graph.vertices.push_back(dc.vertices[vi]);
      if(anySkin)
        graph.skin.push_back(vi < dc.skin.size() ? dc.skin[vi] : ClusterLod::Skin{0u, 0u, 255u});
      }
    graph.indices.insert(graph.indices.end(), dc.indices.begin(), dc.indices.end());
    graph.clusters.push_back(c);
    }
  return graph;
  }

size_t uncompressedGpuBytes(const ClusterLod::Graph& graph) {
  // Matches PackedMesh GPU layout: per-cluster unpacked 36B vertices + 4B indices + 48B Cluster + 16B Bounds.
  size_t totalVerts = 0;
  size_t totalTris  = 0;
  for(const auto& c : graph.clusters) {
    totalVerts += c.vertexCount;
    totalTris  += c.triangleCount;
    }
  return totalVerts * 36u + totalTris * 3u * 4u + graph.clusters.size() * (48u + 16u);
  }

std::vector<uint32_t> selectCutBvh(const Asset& asset, const ClusterLod::View& view, float thresholdPx,
                                   std::span<const uint8_t> residentPages,
                                   std::vector<uint32_t>* requestedPages,
                                   BvhCutStats* stats) {
  std::vector<uint32_t> selected;
  if(asset.empty() || asset.bvhNodes.empty())
    return selected;

  const bool streaming = !residentPages.empty();
  if(streaming && residentPages.size() != asset.pages.size())
    throw std::invalid_argument("ClusterPages::selectCutBvh: residentPages size mismatch");

  const bool degenerateView = !(view.viewportHeight > 0.f) || !(std::abs(view.verticalProjection) > 0.f);
  const bool forceL0 = degenerateView || !(thresholdPx > 0.f);
  const bool forceTop = !forceL0 && std::isinf(thresholdPx);
  const float projScale = 0.5f * std::abs(view.verticalProjection) * view.viewportHeight;

  auto isPageResident = [&](uint32_t pid) -> bool {
    return !streaming || residentPages[pid] != 0u;
    };

  auto requestPageWithDeps = [&](uint32_t pid) {
    if(!requestedPages || pid == InvalidIndex || pid >= asset.pages.size())
      return;
    if(isPageResident(pid))
      return;
    const auto& ph = asset.pages[pid];
    for(uint32_t i = 0; i < ph.depCount; ++i) {
      const uint32_t dep = asset.pageDeps[ph.depOffset + i];
      if(!isPageResident(dep))
        requestedPages->push_back(dep);
      }
    requestedPages->push_back(pid);
    };

  auto canRefineGroup = [&](uint32_t groupIdx, bool recordRequests) -> bool {
    if(groupIdx == ClusterLod::NoGroup)
      return false;
    const auto& g = asset.groups[groupIdx];
    if(std::isinf(g.errorCm))
      return true;
    const bool wants = forceL0 ? true : (forceTop ? false : (ClusterLod::projectError(g, view) > thresholdPx));
    if(!wants)
      return false;
    if(!streaming)
      return true;
    const uint32_t childPage = asset.groupChildPage[groupIdx];
    if(childPage == InvalidIndex || isPageResident(childPage))
      return true;
    if(recordRequests)
      requestPageWithDeps(childPage);
    return false;
    };

  auto childMayContainCut = [&](const BvhChild& ch) -> bool {
    if(!ch.isValid())
      return false;
    if(ch.isLeaf() && !isPageResident(ch.leafPageId()))
      return false;
    if(forceL0)
      return !streaming ? (ch.minOwnErrorCm == 0.f) : true;
    if(forceTop)
      return std::isinf(ch.maxParentErrorCm);

    const float dx = ch.lodBounds.center[0] - view.camera[0];
    const float dy = ch.lodBounds.center[1] - view.camera[1];
    const float dz = ch.lodBounds.center[2] - view.camera[2];
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const bool inFarBand = sphereIntersectsFarBand(ch.lodBounds, view);

    // Conservative upper bound on parentGroup error (too-fine prune).
    if(!std::isinf(ch.maxParentErrorCm) && !inFarBand) {
      const float minDist = std::max(dist - ch.lodBounds.radius, 1.f);
      const float upperParentErr = (ch.maxParentErrorCm / minDist) * projScale;
      if(upperParentErr * (1.f + 1e-4f) < thresholdPx)
        return false;
      }

    // Conservative lower bound on refinedGroup error (too-coarse prune; only when all pages resident).
    if(!streaming && ch.minOwnErrorCm > 0.f && !inFarBand) {
      const float maxDist = std::max(dist + ch.lodBounds.radius, 1.f);
      const float lowerOwnErr = (ch.minOwnErrorCm / maxDist) * projScale;
      if(lowerOwnErr * (1.f - 1e-4f) > thresholdPx)
        return false;
      }

    return true;
    };

  std::vector<uint32_t> stack;
  stack.reserve(128);
  stack.push_back(0u);

  while(!stack.empty()) {
    const uint32_t nodeIdx = stack.back();
    stack.pop_back();
    if(stats)
      ++stats->nodesVisited;

    const auto& node = asset.bvhNodes[nodeIdx];
    for(uint32_t k = 0; k < BvhArity; ++k) {
      const auto& ch = node.children[k];
      if(!ch.isValid())
        continue;
      if(!childMayContainCut(ch)) {
        if(stats)
          ++stats->nodesPruned;
        continue;
        }
      if(!ch.isLeaf()) {
        stack.push_back(ch.childIndex);
        continue;
        }

      const uint32_t pid = ch.leafPageId();
      const auto& ph = asset.pages[pid];
      const uint8_t* pagePtr = asset.pageBlob.data() + ph.blobOffset;
      InPageHeader hdr {};
      std::memcpy(&hdr, pagePtr, sizeof(hdr));
      const uint32_t start = ch.leafClusterStart();
      const uint32_t count = ch.leafClusterCount();

      for(uint32_t i = 0; i < count; ++i) {
        if(stats)
          ++stats->clustersTested;
        const uint32_t localIdx = start + i;
        InPageCluster cl {};
        std::memcpy(&cl, pagePtr + size_t(hdr.clusterTableWordOffset) * 4u + size_t(localIdx) * sizeof(cl),
                    sizeof(cl));
        const uint32_t lRef = cl.localRefined();
        const uint32_t lPar = cl.localParent();

        InPageGroup parG {};
        std::memcpy(&parG, pagePtr + size_t(hdr.groupTableWordOffset) * 4u + size_t(lPar) * sizeof(parG),
                    sizeof(parG));
        const bool parentActive = std::isinf(parG.errorCm) || canRefineGroup(parG.globalGroupIndex, false);
        if(!parentActive)
          continue;

        bool refinedActive = false;
        if(lRef != NoLocalGroup) {
          InPageGroup refG {};
          std::memcpy(&refG, pagePtr + size_t(hdr.groupTableWordOffset) * 4u + size_t(lRef) * sizeof(refG),
                      sizeof(refG));
          refinedActive = canRefineGroup(refG.globalGroupIndex, true);
          }

        if(!refinedActive) {
          uint32_t globalIdx = 0;
          std::memcpy(&globalIdx, pagePtr + size_t(hdr.clusterIdsWordOffset + localIdx) * 4u, 4u);
          selected.push_back(globalIdx);
          if(stats)
            ++stats->clustersEmitted;
          }
        }
      }
    }

  std::sort(selected.begin(), selected.end());
  if(requestedPages && !requestedPages->empty()) {
    std::sort(requestedPages->begin(), requestedPages->end());
    requestedPages->erase(std::unique(requestedPages->begin(), requestedPages->end()), requestedPages->end());
    }
  return selected;
  }

uint64_t digest64(const Asset& asset) {
  uint64_t h = 14695981039346656037ull;
  fnvMix(h, &asset.positionStep, sizeof(asset.positionStep));
  fnvMix(h, &asset.rootPageCount, sizeof(asset.rootPageCount));
  fnvMix(h, &asset.clusterCount, sizeof(asset.clusterCount));
  if(!asset.groups.empty())
    fnvMix(h, asset.groups.data(), asset.groups.size() * sizeof(ClusterLod::Group));
  if(!asset.groupChildPage.empty())
    fnvMix(h, asset.groupChildPage.data(), asset.groupChildPage.size() * sizeof(uint32_t));
  if(!asset.bvhNodes.empty())
    fnvMix(h, asset.bvhNodes.data(), asset.bvhNodes.size() * sizeof(BvhNode));
  if(!asset.pages.empty())
    fnvMix(h, asset.pages.data(), asset.pages.size() * sizeof(PageHeader));
  if(!asset.pageDeps.empty())
    fnvMix(h, asset.pageDeps.data(), asset.pageDeps.size() * sizeof(uint32_t));
  if(!asset.rigBones.empty()) {
    fnvMix(h, asset.rigBones.data(), asset.rigBones.size() * sizeof(TreeBone));
    fnvMix(h, &asset.rigHeightCm, sizeof(asset.rigHeightCm));
    fnvMix(h, &asset.rigMaxWindTravelCm, sizeof(asset.rigMaxWindTravelCm));
    }
  if(!asset.pageBlob.empty())
    fnvMix(h, asset.pageBlob.data(), asset.pageBlob.size());
  return h;
  }

} // namespace ClusterPages
