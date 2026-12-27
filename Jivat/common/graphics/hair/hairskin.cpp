#include "hairskin.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace {

Tempest::Vec3 cross3(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return Tempest::Vec3::crossProduct(a, b);
  }

float dot3(const Tempest::Vec3& a, const Tempest::Vec3& b) {
  return Tempest::Vec3::dotProduct(a, b);
  }

bool buildTriFrame(const Tempest::Vec3& a, const Tempest::Vec3& b, const Tempest::Vec3& c,
                   Tempest::Vec3& t, Tempest::Vec3& bi, Tempest::Vec3& n) {
  const Tempest::Vec3 e1 = b - a;
  const Tempest::Vec3 e2 = c - a;
  const float         l1 = e1.quadLength();
  if(l1 <= 1e-10f)
    return false;
  const Tempest::Vec3 nc = cross3(e1, e2);
  const float         ln = nc.quadLength();
  if(ln <= 1e-12f)
    return false;
  t  = e1 / std::sqrt(l1);
  n  = nc / std::sqrt(ln);
  bi = cross3(n, t);
  return true;
  }

void mat3ToUnitQuat(const float m[3][3], float& qx, float& qy, float& qz, float& qw) {
  const float trace = m[0][0] + m[1][1] + m[2][2];
  if(trace > 0.f) {
    const float s = 2.f * std::sqrt(std::max(trace + 1.f, 1e-12f));
    qw = 0.25f * s;
    qx = (m[2][1] - m[1][2]) / s;
    qy = (m[0][2] - m[2][0]) / s;
    qz = (m[1][0] - m[0][1]) / s;
    } else if(m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
    const float s = 2.f * std::sqrt(std::max(1.f + m[0][0] - m[1][1] - m[2][2], 1e-12f));
    qw = (m[2][1] - m[1][2]) / s;
    qx = 0.25f * s;
    qy = (m[0][1] + m[1][0]) / s;
    qz = (m[0][2] + m[2][0]) / s;
    } else if(m[1][1] > m[2][2]) {
    const float s = 2.f * std::sqrt(std::max(1.f + m[1][1] - m[0][0] - m[2][2], 1e-12f));
    qw = (m[0][2] - m[2][0]) / s;
    qx = (m[0][1] + m[1][0]) / s;
    qy = 0.25f * s;
    qz = (m[1][2] + m[2][1]) / s;
    } else {
    const float s = 2.f * std::sqrt(std::max(1.f + m[2][2] - m[0][0] - m[1][1], 1e-12f));
    qw = (m[1][0] - m[0][1]) / s;
    qx = (m[0][2] + m[2][0]) / s;
    qy = (m[1][2] + m[2][1]) / s;
    qz = 0.25f * s;
    }

  const float len = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
  if(len <= 1e-8f) {
    qx = 0.f;
    qy = 0.f;
    qz = 0.f;
    qw = 1.f;
    return;
    }
  const float inv = (qw < 0.f ? -1.f : 1.f) / len;
  qx *= inv;
  qy *= inv;
  qz *= inv;
  qw *= inv;
  }

Tempest::Vec3 quatRotate(const Tempest::Vec3& qxyz, float qw, const Tempest::Vec3& v) {
  const Tempest::Vec3 t = cross3(qxyz, v) * 2.f;
  return v + t * qw + cross3(qxyz, t);
  }

bool isExcludedHeadPart(const std::string& name) {
  std::string lo;
  lo.reserve(name.size());
  for(char ch : name)
    lo.push_back(char(std::tolower(uint8_t(ch))));
  static constexpr const char* Excluded[] = {
    "eye", "cornea", "pupil", "iris", "teeth", "tooth", "tongue", "lash", "gum", "sclera"
    };
  for(const char* tok : Excluded) {
    if(lo.find(tok) != std::string::npos)
      return true;
    }
  return false;
  }

struct CellKey {
  int32_t x = 0;
  int32_t y = 0;
  int32_t z = 0;
  bool operator==(const CellKey& o) const { return x == o.x && y == o.y && z == o.z; }
  };

struct CellKeyHash {
  size_t operator()(const CellKey& k) const {
    uint64_t h = uint64_t(uint32_t(k.x)) * 73856093ull;
    h ^= uint64_t(uint32_t(k.y)) * 19349663ull;
    h ^= uint64_t(uint32_t(k.z)) * 83492791ull;
    return size_t(h);
    }
  };

struct TriKey {
  uint32_t v0 = 0;
  uint32_t v1 = 0;
  uint32_t v2 = 0;
  bool operator==(const TriKey& o) const { return v0 == o.v0 && v1 == o.v1 && v2 == o.v2; }
  };

struct TriKeyHash {
  size_t operator()(const TriKey& k) const {
    uint64_t h = uint64_t(k.v0) * 73856093ull ^ uint64_t(k.v1) * 19349663ull ^ uint64_t(k.v2) * 83492791ull;
    return size_t(h);
    }
  };

} // namespace

bool HairSkin::isFacialGroupKind(HairGroupKind kind) {
  return kind == HairGroupKind::Beard || kind == HairGroupKind::Stubble || kind == HairGroupKind::Brows;
  }

void HairSkin::packBaryUV(float baryU, float baryV, uint8_t& outU, uint8_t& outV) {
  const float u = std::clamp(baryU, 0.f, 1.f);
  const float v = std::clamp(baryV, 0.f, 1.f);
  uint32_t    bu = uint32_t(std::clamp(std::lround(u * 255.f), 0l, 255l));
  uint32_t    bv = uint32_t(std::clamp(std::lround(v * 255.f), 0l, 255l));
  if(bu + bv > 255u) {
    const uint32_t excess = (bu + bv) - 255u;
    if(bu >= bv)
      bu -= excess; else
      bv -= excess;
    }
  outU = uint8_t(bu);
  outV = uint8_t(bv);
  }

Tempest::Vec3 HairSkin::closestPointOnTriangle(const Tempest::Vec3& p,
                                               const Tempest::Vec3& a,
                                               const Tempest::Vec3& b,
                                               const Tempest::Vec3& c,
                                               float& outW0, float& outW1, float& outW2) {
  // Ericson, Real-Time Collision Detection, section 5.1.5.
  const Tempest::Vec3 ab = b - a;
  const Tempest::Vec3 ac = c - a;
  const Tempest::Vec3 ap = p - a;

  const float d1 = dot3(ab, ap);
  const float d2 = dot3(ac, ap);
  if(d1 <= 0.f && d2 <= 0.f) {
    outW0 = 1.f; outW1 = 0.f; outW2 = 0.f;
    return a;
    }

  const Tempest::Vec3 bp = p - b;
  const float         d3 = dot3(ab, bp);
  const float         d4 = dot3(ac, bp);
  if(d3 >= 0.f && d4 <= d3) {
    outW0 = 0.f; outW1 = 1.f; outW2 = 0.f;
    return b;
    }

  const float vc = d1 * d4 - d3 * d2;
  if(vc <= 0.f && d1 >= 0.f && d3 <= 0.f) {
    const float v = d1 / std::max(d1 - d3, 1e-12f);
    outW0 = 1.f - v; outW1 = v; outW2 = 0.f;
    return a + ab * v;
    }

  const Tempest::Vec3 cp = p - c;
  const float         d5 = dot3(ab, cp);
  const float         d6 = dot3(ac, cp);
  if(d6 >= 0.f && d5 <= d6) {
    outW0 = 0.f; outW1 = 0.f; outW2 = 1.f;
    return c;
    }

  const float vb = d5 * d2 - d1 * d6;
  if(vb <= 0.f && d2 >= 0.f && d6 <= 0.f) {
    const float w = d2 / std::max(d2 - d6, 1e-12f);
    outW0 = 1.f - w; outW1 = 0.f; outW2 = w;
    return a + ac * w;
    }

  const float va = d3 * d6 - d5 * d4;
  if(va <= 0.f && (d4 - d3) >= 0.f && (d5 - d6) >= 0.f) {
    const float w = (d4 - d3) / std::max((d4 - d3) + (d5 - d6), 1e-12f);
    outW0 = 0.f; outW1 = 1.f - w; outW2 = w;
    return b + (c - b) * w;
    }

  const float denom = 1.f / std::max(va + vb + vc, 1e-12f);
  const float v     = vb * denom;
  const float w     = vc * denom;
  outW0 = std::max(0.f, 1.f - v - w);
  outW1 = v;
  outW2 = w;
  return a + ab * v + ac * w;
  }

HairSkinTriGpu HairSkin::computeTriTransform(const Tempest::Vec3& restA,
                                             const Tempest::Vec3& restB,
                                             const Tempest::Vec3& restC,
                                             const Tempest::Vec3& currA,
                                             const Tempest::Vec3& currB,
                                             const Tempest::Vec3& currC) {
  const Tempest::Vec3 dA = currA - restA;
  const Tempest::Vec3 dB = currB - restB;
  const Tempest::Vec3 dC = currC - restC;

  float qx = 0.f, qy = 0.f, qz = 0.f, qw = 1.f;
  Tempest::Vec3 t0, b0, n0, t1, b1, n1;
  if(buildTriFrame(restA, restB, restC, t0, b0, n0) &&
     buildTriFrame(currA, currB, currC, t1, b1, n1)) {
    const float a0[3] = { t0.x, t0.y, t0.z };
    const float c0[3] = { b0.x, b0.y, b0.z };
    const float d0[3] = { n0.x, n0.y, n0.z };
    const float a1[3] = { t1.x, t1.y, t1.z };
    const float c1[3] = { b1.x, b1.y, b1.z };
    const float d1[3] = { n1.x, n1.y, n1.z };
    float rot[3][3]   = {};
    for(int r = 0; r < 3; ++r)
      for(int col = 0; col < 3; ++col)
        rot[r][col] = a1[r] * a0[col] + c1[r] * c0[col] + d1[r] * d0[col];
    mat3ToUnitQuat(rot, qx, qy, qz, qw);
    }

  HairSkinTriGpu out;
  out.dA_qx = Tempest::Vec4(dA.x, dA.y, dA.z, qx);
  out.dB_qy = Tempest::Vec4(dB.x, dB.y, dB.z, qy);
  out.dC_qz = Tempest::Vec4(dC.x, dC.y, dC.z, qz);
  return out;
  }

size_t HairSkin::evaluate(const std::vector<HairSkinTri>&   skinTris,
                          const std::vector<Tempest::Vec3>& restPositions,
                          const std::vector<Tempest::Vec3>& currPositions,
                          std::vector<HairSkinTriGpu>&      out) {
  out.resize(skinTris.size());
  const size_t nRest = restPositions.size();
  const size_t nCurr = currPositions.size();
  for(size_t i = 0; i < skinTris.size(); ++i) {
    const auto& t = skinTris[i];
    if(t.v0 < nRest && t.v1 < nRest && t.v2 < nRest &&
       t.v0 < nCurr && t.v1 < nCurr && t.v2 < nCurr) {
      out[i] = computeTriTransform(restPositions[t.v0], restPositions[t.v1], restPositions[t.v2],
                                   currPositions[t.v0], currPositions[t.v1], currPositions[t.v2]);
      } else {
      out[i] = HairSkinTriGpu{};
      }
    }
  return out.size();
  }

void HairSkin::applyCpu(const HairSkinTriGpu& tri,
                        uint8_t               baryU,
                        uint8_t               baryV,
                        const Tempest::Vec3&  rootRest,
                        Tempest::Vec3&        localPos,
                        Tempest::Vec3&        localTan,
                        Tempest::Vec3&        localNrm) {
  const float         w1 = float(baryU) / 255.f;
  const float         w2 = float(baryV) / 255.f;
  const float         w0 = std::max(0.f, 1.f - w1 - w2);
  const Tempest::Vec3 dA(tri.dA_qx.x, tri.dA_qx.y, tri.dA_qx.z);
  const Tempest::Vec3 dB(tri.dB_qy.x, tri.dB_qy.y, tri.dB_qy.z);
  const Tempest::Vec3 dC(tri.dC_qz.x, tri.dC_qz.y, tri.dC_qz.z);
  const Tempest::Vec3 anchorDelta = dA * w0 + dB * w1 + dC * w2;
  const Tempest::Vec3 qxyz(tri.dA_qx.w, tri.dB_qy.w, tri.dC_qz.w);
  const float         qw = std::sqrt(std::max(0.f, 1.f - dot3(qxyz, qxyz)));
  localPos = rootRest + anchorDelta + quatRotate(qxyz, qw, localPos - rootRest);
  localTan = quatRotate(qxyz, qw, localTan);
  localNrm = quatRotate(qxyz, qw, localNrm);
  }

uint32_t HairSkin::bindToHeadMesh(HairAssetCpu& asset, const GltfHeadMesh& head, float maxDistCm) {
  const auto&  mesh   = head.mesh;
  const size_t nVerts = mesh.positions.size();
  if(nVerts < 3 || mesh.sub_meshes.empty() || asset.groups.empty())
    return 0;

  bool hasEligibleGroup = false;
  for(const auto& grp : asset.groups) {
    if(grp.attach == HairAttachMode::SkinAttached ||
       (grp.attach == HairAttachMode::Rigid && isFacialGroupKind(grp.kind))) {
      hasEligibleGroup = true;
      break;
      }
    }
  if(!hasEligibleGroup)
    return 0;

  // Exclude eyeballs, teeth, tongue, lashes when parts metadata is present.
  std::vector<uint8_t> allowed(nVerts, 1u);
  size_t               allowedCount = nVerts;
  for(const auto& p : head.parts) {
    if(!isExcludedHeadPart(p.name))
      continue;
    const size_t end = std::min(p.firstVertex + p.vertexCount, nVerts);
    for(size_t v = p.firstVertex; v < end; ++v) {
      if(allowed[v] != 0u) {
        allowed[v] = 0u;
        --allowedCount;
        }
      }
    }
  if(allowedCount < 3)
    std::fill(allowed.begin(), allowed.end(), 1u);

  struct CandTri {
    uint32_t      v0 = 0, v1 = 0, v2 = 0;
    Tempest::Vec3 a, b, c;
    };
  std::vector<CandTri> tris;
  for(const auto& sub : mesh.sub_meshes) {
    for(const auto& t : sub.triangles) {
      uint32_t id[3] = {};
      bool     ok    = true;
      for(size_t k = 0; k < 3; ++k) {
        const size_t w = t.wedges[k];
        if(w >= sub.wedges.size()) {
          ok = false;
          break;
          }
        id[k] = sub.wedges[w].index;
        if(id[k] >= nVerts || allowed[id[k]] == 0u) {
          ok = false;
          break;
          }
        }
      if(!ok || id[0] == id[1] || id[1] == id[2] || id[2] == id[0])
        continue;
      const auto& pa = mesh.positions[id[0]];
      const auto& pb = mesh.positions[id[1]];
      const auto& pc = mesh.positions[id[2]];
      CandTri     ct;
      ct.v0 = id[0]; ct.v1 = id[1]; ct.v2 = id[2];
      ct.a  = Tempest::Vec3(pa.x, pa.y, pa.z);
      ct.b  = Tempest::Vec3(pb.x, pb.y, pb.z);
      ct.c  = Tempest::Vec3(pc.x, pc.y, pc.z);
      tris.push_back(ct);
      }
    }
  if(tris.empty())
    return 0;

  constexpr float CellCm = 1.0f;
  auto toCell = [](float v) -> int32_t { return int32_t(std::floor(v / CellCm)); };
  std::unordered_map<CellKey, std::vector<uint32_t>, CellKeyHash> grid;
  grid.reserve(tris.size() * 2u);

  for(uint32_t ti = 0; ti < uint32_t(tris.size()); ++ti) {
    const auto&   t   = tris[ti];
    const int32_t x0  = toCell(std::min({t.a.x, t.b.x, t.c.x}));
    const int32_t y0  = toCell(std::min({t.a.y, t.b.y, t.c.y}));
    const int32_t z0  = toCell(std::min({t.a.z, t.b.z, t.c.z}));
    const int32_t x1  = toCell(std::max({t.a.x, t.b.x, t.c.x}));
    const int32_t y1  = toCell(std::max({t.a.y, t.b.y, t.c.y}));
    const int32_t z1  = toCell(std::max({t.a.z, t.b.z, t.c.z}));
    for(int32_t cz = z0; cz <= z1; ++cz)
      for(int32_t cy = y0; cy <= y1; ++cy)
        for(int32_t cx = x0; cx <= x1; ++cx)
          grid[{cx, cy, cz}].push_back(ti);
    }

  const float    maxDist2  = maxDistCm * maxDistCm;
  const int32_t  maxRadius = std::max(1, int32_t(std::ceil(maxDistCm / CellCm)));
  uint32_t       boundAll  = 0;

  std::unordered_map<TriKey, uint16_t, TriKeyHash> activeMap;
  asset.skinTris.clear();

  auto getOrAddActiveTri = [&](const CandTri& ct) -> uint16_t {
    const TriKey key{ct.v0, ct.v1, ct.v2};
    const auto   it = activeMap.find(key);
    if(it != activeMap.end())
      return it->second;
    if(asset.skinTris.size() >= HairAssetCpu::MaxSkinTris)
      return HairAssetCpu::UnboundSkinTri;
    const uint16_t idx = uint16_t(asset.skinTris.size());
    asset.skinTris.push_back(HairSkinTri{ct.v0, ct.v1, ct.v2});
    activeMap.emplace(key, idx);
    return idx;
    };

  for(auto& grp : asset.groups) {
    const bool eligible = (grp.attach == HairAttachMode::SkinAttached) ||
                          (grp.attach == HairAttachMode::Rigid && isFacialGroupKind(grp.kind));
    if(!eligible)
      continue;

    uint32_t boundInGroup = 0;
    for(uint32_t s = 0; s < grp.strandCount; ++s) {
      const size_t        ptIdx = size_t(grp.firstPoint) + size_t(s) * grp.pointsPerStrand;
      const auto&         pt    = asset.points[ptIdx];
      const Tempest::Vec2 xy    = HairAssetCpu::unpackHalf2x16(pt.posXY);
      const Tempest::Vec2 zw    = HairAssetCpu::unpackHalf2x16(pt.posZW);
      const Tempest::Vec3 root  = asset.bboxCenter + Tempest::Vec3(xy.x, xy.y, zw.x);

      const int32_t cx = toCell(root.x);
      const int32_t cy = toCell(root.y);
      const int32_t cz = toCell(root.z);

      float    bestD2 = maxDist2;
      uint32_t bestTi = UINT32_MAX;
      float    bestW1 = 0.f;
      float    bestW2 = 0.f;

      for(int32_t rad = 1; rad <= maxRadius; ++rad) {
        for(int32_t dz = -rad; dz <= rad; ++dz) {
          for(int32_t dy = -rad; dy <= rad; ++dy) {
            for(int32_t dx = -rad; dx <= rad; ++dx) {
              if(rad > 1 && std::abs(dx) < rad && std::abs(dy) < rad && std::abs(dz) < rad)
                continue;
              const auto it = grid.find({cx + dx, cy + dy, cz + dz});
              if(it == grid.end())
                continue;
              for(uint32_t ti : it->second) {
                const auto&         ct = tris[ti];
                float               w0 = 0.f, w1 = 0.f, w2 = 0.f;
                const Tempest::Vec3 q  = closestPointOnTriangle(root, ct.a, ct.b, ct.c, w0, w1, w2);
                const float         d2 = (q - root).quadLength();
                if(d2 < bestD2) {
                  bestD2 = d2;
                  bestTi = ti;
                  bestW1 = w1;
                  bestW2 = w2;
                  }
                }
              }
            }
          }
        // Stop expanding if best match is strictly inside the current cell ring.
        const float ringDist = float(rad) * CellCm;
        if(bestTi != UINT32_MAX && bestD2 <= ringDist * ringDist * 0.25f)
          break;
        }

      auto& meta = asset.strands[grp.firstStrand + s];
      if(bestTi != UINT32_MAX) {
        const uint16_t activeIdx = getOrAddActiveTri(tris[bestTi]);
        if(activeIdx != HairAssetCpu::UnboundSkinTri) {
          uint8_t bu = 0, bv = 0;
          packBaryUV(bestW1, bestW2, bu, bv);
          meta.guide0      = activeIdx;
          meta.guide1      = HairAssetCpu::UnboundSkinTri;
          meta.guideWeight = bu;
          meta.baryV       = bv;
          ++boundInGroup;
          continue;
          }
        }
      meta.guide0      = HairAssetCpu::UnboundSkinTri;
      meta.guide1      = HairAssetCpu::UnboundSkinTri;
      meta.guideWeight = 0;
      meta.baryV       = 0;
      }

    if(boundInGroup > 0) {
      grp.attach = HairAttachMode::SkinAttached;
      boundAll  += boundInGroup;
      }
    }

  return boundAll;
  }
