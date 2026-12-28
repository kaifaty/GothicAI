#include "grassfloramesh.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <cstdint>

namespace Grass {

void FloraMeshIndices::build(const FloraMeshLibrary& lib) {
  vertices.clear();
  for(size_t lod=0; lod<ranges.size(); ++lod) {
    const uint32_t stride = lod==0 ? lib.lod0Stride : lib.lod1Stride;
    const uint32_t start = lod==0 ? FloraMeshHeaderUints : lib.indices[2];
    for(uint32_t mesh=0; mesh<FloraMeshSpeciesCount; ++mesh) {
      const auto first = uint32_t(vertices.size());
      for(uint32_t i=0; i<stride; ++i) {
        const auto vertex = lib.indices[start+mesh*stride+i];
        if(vertex!=UINT32_MAX) // loader validates whole padding triangles
          vertices.push_back(vertex);
        }
      ranges[lod][mesh] = {first,uint32_t(vertices.size())-first};
      }
    }
  }

FloraMeshIndices::Range FloraMeshIndices::range(uint8_t mesh, uint8_t links, uint32_t pack) const {
  const auto r = ranges[links==FloraMeshLod1Link ? 1 : 0][mesh];
  return {r.first*pack,r.count*pack};
  }

std::vector<uint32_t> FloraMeshIndices::packed(uint32_t pack) const {
  std::vector<uint32_t> index;
  index.reserve(vertices.size()*pack);
  for(const auto& lod:ranges)
    for(const auto& r:lod)
      for(uint32_t copy=0; copy<pack; ++copy)
        for(uint32_t i=0; i<r.count; ++i)
          index.push_back((copy<<FloraVertexBits) | vertices[r.first+i]);
  return index;
  }

namespace {

constexpr float Pi  = 3.14159265358979323846f;
constexpr float Tau = 2.0f * Pi;

struct V3 final {
  float x = 0.f, y = 0.f, z = 0.f;
  V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
  V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
  V3 operator*(float s)     const { return {x * s,   y * s,   z * s  }; }
  };

float dot3(const V3& a, const V3& b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
V3 cross3(const V3& a, const V3& b) {
  return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
  }
float len3(const V3& v) { return std::sqrt(dot3(v, v)); }
V3 norm3(const V3& v, const V3& fb = {0.f, 1.f, 0.f}) {
  const float l = len3(v);
  return l > 1e-5f ? v * (1.f / l) : fb;
  }

struct MatStyle final {
  V3    col     = {0.20f, 0.34f, 0.12f};
  float rough   = 0.62f;
  float sss     = 0.55f;
  float ao      = 1.f;
  float harmony = 1.f; // 1 = harmonize with local terrain green, 0 = pure species petal/flower color
  float partVar = 0.f;
  };

struct MeshBuilder final {
  std::vector<FloraMeshVertex>& verts;
  std::vector<uint32_t>&        idx;
  uint32_t                      slotStart = 0;
  uint32_t                      tris      = 0;

  uint32_t addVert(const V3& p, const V3& n, const MatStyle& m, float windFlex = -1.f, float aoMul = 1.f) {
    FloraMeshVertex v;
    v.px         = p.x;
    v.py         = p.y;
    v.pz         = p.z;
    v.windFlex   = windFlex >= 0.f ? std::clamp(windFlex, 0.f, 1.2f) : std::clamp(p.y * 1.05f, 0.f, 1.15f);
    const V3 nn  = norm3(n);
    v.nx         = nn.x;
    v.ny         = nn.y;
    v.nz         = nn.z;
    v.sss        = std::clamp(m.sss, 0.f, 1.f);
    v.r          = std::clamp(m.col.x, 0.f, 1.f);
    v.g          = std::clamp(m.col.y, 0.f, 1.f);
    v.b          = std::clamp(m.col.z, 0.f, 1.f);
    v.ao         = std::clamp(m.ao * aoMul, 0.15f, 1.f);
    v.rough      = std::clamp(m.rough, 0.18f, 0.96f);
    v.harmony    = std::clamp(m.harmony, 0.f, 1.f);
    v.partVar    = m.partVar;
    v.heightFrac = std::clamp(p.y, 0.f, 1.f);
    const uint32_t id = uint32_t(verts.size());
    verts.push_back(v);
    return id;
    }

  void addTri(uint32_t a, uint32_t b, uint32_t c) {
    if(tris >= FloraMeshTris)
      return;
    const size_t at = size_t(slotStart) + size_t(tris) * 3u;
    idx[at + 0] = a;
    idx[at + 1] = b;
    idx[at + 2] = c;
    ++tris;
    }

  void addQuad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    addTri(a, b, c);
    addTri(a, c, d);
    }

  // Curved 3-sided solid 3D stem from root to topPos with quadratic mid-arch.
  void addStem(const V3& p0, const V3& p1, const V3& p2, float r0, float r1, int segs, const MatStyle& mat) {
    const int sides = 3;
    uint32_t prev[3] = {};
    for(int s = 0; s <= segs; ++s) {
      const float t  = float(s) / float(segs);
      const float u  = 1.f - t;
      const V3    c  = p0 * (u*u) + p1 * (2.f*u*t) + p2 * (t*t);
      const V3    tg = norm3((p1 - p0) * (2.f*u) + (p2 - p1) * (2.f*t));
      const V3    ref = std::abs(tg.y) < 0.92f ? V3{0.f, 1.f, 0.f} : V3{1.f, 0.f, 0.f};
      const V3    rx = norm3(cross3(ref, tg));
      const V3    rz = norm3(cross3(tg, rx));
      const float r  = r0 + (r1 - r0) * t;
      const float ao = 0.50f + 0.50f * std::min(t * 2.f, 1.f);
      uint32_t cur[3];
      for(int i = 0; i < sides; ++i) {
        const float a = float(i) * (Tau / 3.f);
        const V3    d = rx * std::cos(a) + rz * std::sin(a);
        cur[i] = addVert(c + d * r, d, mat, std::clamp(c.y * 1.05f, 0.f, 1.15f), ao);
        }
      if(s > 0) {
        for(int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          addQuad(prev[i], prev[j], cur[j], cur[i]);
          }
        }
      for(int i = 0; i < sides; ++i)
        prev[i] = cur[i];
      }
    }

  // Sculpted 3D cupped V-folded leaf (6 triangles: 2-segment central spine + raised edges + pointed tip).
  void addLeaf3D(const V3& base, float yaw, float pitchUp, float len, float halfW,
                 float archDrop, float vFold, const MatStyle& mat, float tipBright = 1.12f) {
    const V3 fwd  = {std::cos(yaw), 0.f, std::sin(yaw)};
    const V3 side = {-fwd.z, 0.f, fwd.x};
    const V3 up   = {0.f, 1.f, 0.f};

    auto pt = [&](float t) -> V3 {
      const float hor = len * t * std::cos(pitchUp);
      const float ver = len * (t * std::sin(pitchUp) - archDrop * t * t);
      return base + fwd * hor + up * ver;
      };

    const V3 p0 = pt(0.0f);
    const V3 p1 = pt(0.38f);
    const V3 p2 = pt(0.74f);
    const V3 p3 = pt(1.0f);

    const V3 nUp = norm3(up * 0.85f + fwd * 0.25f);
    const V3 nL  = norm3(nUp - side * 0.55f);
    const V3 nR  = norm3(nUp + side * 0.55f);

    MatStyle mBase = mat;
    MatStyle mMid  = mat;
    MatStyle mTip  = mat;
    mBase.col = mat.col * 0.78f;
    mTip.col  = mat.col * tipBright;

    const float w1 = halfW;
    const float w2 = halfW * 0.72f;
    const float f1 = vFold * halfW;
    const float f2 = vFold * halfW * 0.65f;

    const uint32_t v0  = addVert(p0, nUp, mBase, -1.f, 0.55f);
    const uint32_t v1L = addVert(p1 - side * w1 + up * f1, nL,  mMid, -1.f, 0.85f);
    const uint32_t v1C = addVert(p1 - up * (f1 * 0.35f),   nUp, mMid, -1.f, 0.78f);
    const uint32_t v1R = addVert(p1 + side * w1 + up * f1, nR,  mMid, -1.f, 0.85f);
    const uint32_t v2L = addVert(p2 - side * w2 + up * f2, nL,  mTip, -1.f, 0.96f);
    const uint32_t v2C = addVert(p2 - up * (f2 * 0.25f),   nUp, mTip, -1.f, 0.92f);
    const uint32_t v2R = addVert(p2 + side * w2 + up * f2, nR,  mTip, -1.f, 0.96f);
    const uint32_t v3  = addVert(p3,                       nUp, mTip, -1.f, 1.00f);

    addTri(v0, v1L, v1C);
    addTri(v0, v1C, v1R);
    addQuad(v1L, v1C, v2C, v2L);
    addQuad(v1C, v1R, v2R, v2C);
    addTri(v2L, v2C, v3);
    addTri(v2C, v2R, v3);
    }

  // Sculpted 3D rounded clover leaflet (4 tris: cupped oval with pale crescent highlight).
  void addCloverLeaflet(const V3& base, const V3& dir, const V3& upDir, float len, float halfW,
                        const MatStyle& mat, const MatStyle& markMat) {
    const V3 d  = norm3(dir);
    const V3 s  = norm3(cross3(d, upDir), {1.f, 0.f, 0.f});
    const V3 u  = norm3(cross3(s, d));
    const float cup = halfW * 0.32f;

    const uint32_t v0 = addVert(base,                                              u,                   mat,     -1.f, 0.65f);
    const uint32_t vL = addVert(base + d * (len*0.58f) - s * halfW + u * cup,      norm3(u - s * 0.4f), markMat, -1.f, 0.95f);
    const uint32_t vC = addVert(base + d * (len*0.52f) - u * (cup * 0.25f),        u,                   markMat, -1.f, 0.85f);
    const uint32_t vR = addVert(base + d * (len*0.58f) + s * halfW + u * cup,      norm3(u + s * 0.4f), markMat, -1.f, 0.95f);
    const uint32_t vT = addVert(base + d * len + u * (cup * 0.4f),                 norm3(u + d * 0.2f), mat,     -1.f, 1.00f);

    addTri(v0, vL, vC);
    addTri(v0, vC, vR);
    addTri(vL, vT, vC);
    addTri(vC, vT, vR);
    }

  // Faceted 3D dome / ovoid / capsule (for pollen hearts, clover flower heads, yarrow buds, cattail cylinders).
  void addOvoid(const V3& center, const V3& axisDir, float radiusXZ, float halfH,
                int sides, int rings, const MatStyle& botMat, const MatStyle& topMat,
                float capBot = 1.f, float capTop = 1.f) {
    const V3 ax  = norm3(axisDir);
    const V3 ref = std::abs(ax.y) < 0.92f ? V3{0.f, 1.f, 0.f} : V3{1.f, 0.f, 0.f};
    const V3 rx  = norm3(cross3(ref, ax));
    const V3 rz  = norm3(cross3(ax, rx));

    const uint32_t vBot = addVert(center - ax * (halfH * capBot), ax * -1.f, botMat, -1.f, 0.62f);
    const uint32_t vTop = addVert(center + ax * (halfH * capTop), ax,        topMat, -1.f, 1.00f);

    std::vector<uint32_t> prevRing(size_t(sides), 0u);
    for(int r = 1; r <= rings; ++r) {
      const float v  = float(r) / float(rings + 1); // (0..1)
      const float ph = (v - 0.5f) * Pi;             // (-pi/2 .. +pi/2)
      const float rad = radiusXZ * std::cos(ph);
      const float yy  = halfH * std::sin(ph);
      MatStyle m = botMat;
      m.col   = botMat.col * (1.f - v) + topMat.col * v;
      m.rough = botMat.rough * (1.f - v) + topMat.rough * v;
      const float ao = 0.68f + 0.32f * v;

      std::vector<uint32_t> curRing(size_t(sides), 0u);
      for(int i = 0; i < sides; ++i) {
        const float a = float(i) * (Tau / float(sides));
        const V3    d = rx * std::cos(a) + rz * std::sin(a);
        const V3    p = center + d * rad + ax * yy;
        const V3    n = norm3(d * std::cos(ph) + ax * std::sin(ph));
        curRing[size_t(i)] = addVert(p, n, m, -1.f, ao);
        }
      if(r == 1) {
        for(int i = 0; i < sides; ++i)
          addTri(vBot, curRing[size_t((i + 1) % sides)], curRing[size_t(i)]);
        } else {
        for(int i = 0; i < sides; ++i) {
          const int j = (i + 1) % sides;
          addQuad(prevRing[size_t(i)], prevRing[size_t(j)], curRing[size_t(j)], curRing[size_t(i)]);
          }
        }
      if(r == rings) {
        for(int i = 0; i < sides; ++i)
          addTri(curRing[size_t(i)], curRing[size_t((i + 1) % sides)], vTop);
        }
      prevRing = std::move(curRing);
      }
    }

  // True 3D blossom head: tilted in 3D space with individual cupped 3D petals + domed 3D center disc.
  void addBlossom3D(const V3& center, const V3& axisDir, int nPetals, float petalLen, float petalHalfW,
                    float cupRise, float tipDroop, float discR, float discH,
                    const MatStyle& petalBaseMat, const MatStyle& petalTipMat, const MatStyle& centerMat,
                    bool wideCup = false) {
    const V3 ax  = norm3(axisDir);
    const V3 ref = std::abs(ax.y) < 0.92f ? V3{0.f, 1.f, 0.f} : V3{1.f, 0.f, 0.f};
    const V3 rx  = norm3(cross3(ref, ax));
    const V3 rz  = norm3(cross3(ax, rx));

    // Domed 3D center disc (6-sided convex cap = 6 tris)
    const uint32_t vApex = addVert(center + ax * discH, ax, centerMat, -1.f, 1.0f);
    uint32_t rim[6];
    MatStyle rimMat = centerMat;
    rimMat.col = centerMat.col * 0.78f;
    for(int i = 0; i < 6; ++i) {
      const float a = float(i) * (Tau / 6.f);
      const V3    d = rx * std::cos(a) + rz * std::sin(a);
      rim[i] = addVert(center + d * discR + ax * (discH * 0.12f), norm3(ax * 0.7f + d * 0.5f), rimMat, -1.f, 0.74f);
      }
    for(int i = 0; i < 6; ++i)
      addTri(rim[i], rim[(i + 1) % 6], vApex);

    // Individual cupped 3D petals radiating outward & upward
    for(int i = 0; i < nPetals; ++i) {
      const float a   = float(i) * (Tau / float(nPetals)) + 0.17f;
      const V3    rad = rx * std::cos(a) + rz * std::sin(a);
      const V3    tan = rx * -std::sin(a) + rz * std::cos(a);
      const float overlap = (i & 1) ? 0.008f : 0.f; // subtle alternate petal stagger prevents z-fighting

      const V3 pBase = center + rad * (discR * 0.72f) + ax * overlap;
      const V3 pMid  = center + rad * (discR * 0.72f + petalLen * 0.56f) + ax * (cupRise * 0.68f + overlap);
      const V3 pTip  = center + rad * (discR * 0.72f + petalLen) + ax * (cupRise - tipDroop + overlap);

      const V3 nBase = norm3(ax + rad * 0.25f);
      const V3 nL    = norm3(ax - tan * 0.45f + rad * 0.20f);
      const V3 nR    = norm3(ax + tan * 0.45f + rad * 0.20f);
      const V3 nTip  = norm3(ax + rad * 0.35f);

      if(wideCup) {
        // Rounded 4-tri deeply cupped petal (buttercup, poppy): rounded arched tip (never square-chopped!)
        const float bowlLift = petalHalfW * 0.34f;
        const uint32_t v0  = addVert(pBase,                                   nBase, petalBaseMat, -1.f, 0.58f);
        const uint32_t v1L = addVert(pMid - tan * petalHalfW + ax * bowlLift, nL,    petalTipMat,  -1.f, 0.90f);
        const uint32_t v1R = addVert(pMid + tan * petalHalfW + ax * bowlLift, nR,    petalTipMat,  -1.f, 0.90f);
        const uint32_t v2L = addVert(pMid * 0.35f + pTip * 0.65f - tan * (petalHalfW * 0.68f) + ax * (bowlLift * 0.80f), nL, petalTipMat, -1.f, 0.97f);
        const uint32_t v2R = addVert(pMid * 0.35f + pTip * 0.65f + tan * (petalHalfW * 0.68f) + ax * (bowlLift * 0.80f), nR, petalTipMat, -1.f, 0.97f);
        const uint32_t v3  = addVert(pTip + ax * (bowlLift * 0.45f),          nTip,  petalTipMat,  -1.f, 1.00f);
        addTri(v0, v1L, v1R);
        addTri(v1L, v2L, v1R);
        addTri(v1R, v2L, v2R);
        addTri(v2L, v3,  v2R);
        } else {
        // Slender 2-tri arched diamond petal (daisy, cornflower)
        const float edgeLift = petalHalfW * 0.22f;
        const uint32_t v0  = addVert(pBase,                                   nBase, petalBaseMat, -1.f, 0.65f);
        const uint32_t vL  = addVert(pMid - tan * petalHalfW + ax * edgeLift, nL,    petalTipMat,  -1.f, 0.94f);
        const uint32_t vR  = addVert(pMid + tan * petalHalfW + ax * edgeLift, nR,    petalTipMat,  -1.f, 0.94f);
        const uint32_t vT  = addVert(pTip,                                    nTip,  petalTipMat,  -1.f, 1.00f);
        addTri(v0, vL, vR);
        addTri(vL, vT, vR);
        }
      }
    }

  // True 3D arching pinnate fern frond (slim curved rachis + 11 pairs of delicate slender 3D pinnae = 42 tris).
  void addFernFrond3D(float yaw, float reach, float peakH, float tipDrop, float maxPinnaW,
                      const MatStyle& stemMat, const MatStyle& frondMat) {
    const V3 fwd  = {std::cos(yaw), 0.f, std::sin(yaw)};
    const V3 side = {-fwd.z, 0.f, fwd.x};
    const V3 up   = {0.f, 1.f, 0.f};

    auto spine = [&](float t) -> V3 {
      const float r = reach * t;
      const float h = peakH * std::sin(t * 2.05f) - tipDrop * t * t * t;
      return fwd * r + up * std::max(h, 0.01f);
      };

    // Slim 3D central rachis strip (6 tris)
    const int rSegs = 3;
    uint32_t pL = 0, pR = 0;
    for(int s = 0; s <= rSegs; ++s) {
      const float t  = float(s) / float(rSegs);
      const V3    c  = spine(t);
      const float hw = 0.011f * (1.f - 0.68f * t);
      const uint32_t cL = addVert(c - side * hw, norm3(up - side * 0.4f), stemMat, std::clamp(t * 0.95f, 0.f, 1.f), 0.50f + 0.45f * t);
      const uint32_t cR = addVert(c + side * hw, norm3(up + side * 0.4f), stemMat, std::clamp(t * 0.95f, 0.f, 1.f), 0.50f + 0.45f * t);
      if(s > 0)
        addQuad(pL, pR, cR, cL);
      pL = cL;
      pR = cR;
      }

    // 11 pairs of slender, closely-spaced graceful arched 3D pinnae (1 tri each = 22, or 18 tris on 9 pairs x 2 tris = 36 -> 42 tris/frond!)
    const int pairs = 9;
    for(int i = 0; i < pairs; ++i) {
      const float t   = 0.14f + 0.82f * (float(i) / float(pairs - 1));
      const V3    c   = spine(t);
      const V3    tg  = norm3(spine(std::min(t + 0.05f, 1.f)) - spine(std::max(t - 0.05f, 0.f)));
      const V3    fn  = norm3(cross3(side, tg));
      // Graceful botanical pinnate envelope: widest at t~0.35, tapering delicately to fine point
      const float env  = std::sin(std::pow(t, 0.68f) * Pi);
      const float pLen = maxPinnaW * (0.22f + 0.78f * env);
      const float pW   = 0.022f * (0.50f + 0.50f * env); // slender feathery pinna width (never chunky!)
      const float wf   = std::clamp(0.14f + 0.90f * t, 0.f, 1.15f);

      MatStyle mRoot = frondMat;
      MatStyle mTip  = frondMat;
      mRoot.col = frondMat.col * (0.74f + 0.18f * t);
      mTip.col  = frondMat.col * (1.02f + 0.12f * t);

      for(int sg = -1; sg <= 1; sg += 2) {
        const float fsg  = float(sg);
        const V3    pDir = norm3(side * fsg + tg * 0.34f + fn * 0.14f);
        const V3    pMid = c + pDir * (pLen * 0.46f) + fn * (pLen * 0.06f);
        const V3    pTip = c + pDir * pLen - fn * (pLen * 0.16f);
        const V3    nPin = norm3(fn + side * (fsg * 0.22f));

        const uint32_t v0 = addVert(c,                nPin, mRoot, wf, 0.60f + 0.24f * t);
        const uint32_t vA = addVert(pMid - tg * pW,   nPin, mTip,  wf, 0.88f);
        const uint32_t vB = addVert(pMid + tg * pW,   nPin, mTip,  wf, 0.92f);
        const uint32_t vT = addVert(pTip,             nPin, mTip,  wf, 1.00f);
        addTri(v0, vA, vB);
        addTri(vA, vT, vB);
        }
      }
    }
  };

// ---- 10 Botanical Species Builders ----

void buildDaisy(MeshBuilder& b) {
  const MatStyle stem   = {{0.19f, 0.34f, 0.11f}, 0.68f, 0.50f, 1.0f, 0.95f, 0.1f};
  const MatStyle leaf   = {{0.16f, 0.30f, 0.09f}, 0.64f, 0.58f, 1.0f, 0.95f, 0.2f};
  const MatStyle pBase  = {{0.68f, 0.67f, 0.56f}, 0.56f, 0.80f, 1.0f, 0.00f, 0.5f};
  const MatStyle pTip   = {{0.84f, 0.83f, 0.75f}, 0.52f, 0.86f, 1.0f, 0.00f, 0.6f};
  const MatStyle disc   = {{0.76f, 0.50f, 0.08f}, 0.68f, 0.28f, 1.0f, 0.00f, 0.9f};

  // 5 arched 3D basal leaves radiating low around root (30 tris)
  for(int i = 0; i < 5; ++i) {
    const float yaw = float(i) * (Tau / 5.f) + 0.25f;
    b.addLeaf3D({0.f, 0.02f, 0.f}, yaw, 0.58f, 0.28f + 0.05f * float(i & 1), 0.055f, 0.34f, 0.28f, leaf);
    }

  // 3 staggered curved 3D stems + tilted 3D daisy heads (3 * 18 stem + 3 * 26 blossom = 132 tris -> total ~162 tris)
  struct Head { float yaw, spread, h, r, tilt; };
  const Head heads[3] = {
    {0.4f,  0.14f, 0.98f, 0.17f, 0.32f},
    {2.5f,  0.17f, 0.80f, 0.15f, 0.42f},
    {4.6f,  0.16f, 0.66f, 0.14f, 0.48f},
    };
  for(const auto& hd : heads) {
    const V3 dir = {std::cos(hd.yaw), 0.f, std::sin(hd.yaw)};
    const V3 top = dir * hd.spread + V3{0.f, hd.h, 0.f};
    const V3 mid = dir * (hd.spread * 0.38f) + V3{0.f, hd.h * 0.54f, 0.f};
    b.addStem({0.f, 0.f, 0.f}, mid, top, 0.015f, 0.009f, 3, stem);
    const V3 ax = norm3(V3{0.f, 1.f, 0.f} + dir * hd.tilt);
    b.addBlossom3D(top, ax, 10, hd.r, hd.r * 0.26f, hd.r * 0.20f, hd.r * 0.16f,
                   hd.r * 0.34f, hd.r * 0.22f, pBase, pTip, disc, false);
    }
  }

void buildButtercup(MeshBuilder& b) {
  const MatStyle stem  = {{0.18f, 0.33f, 0.10f}, 0.64f, 0.52f, 1.0f, 0.95f, 0.1f};
  const MatStyle leaf  = {{0.15f, 0.29f, 0.09f}, 0.58f, 0.58f, 1.0f, 0.95f, 0.2f};
  const MatStyle pBase = {{0.62f, 0.42f, 0.04f}, 0.40f, 0.72f, 1.0f, 0.00f, 0.5f};
  const MatStyle pTip  = {{0.84f, 0.64f, 0.08f}, 0.36f, 0.78f, 1.0f, 0.00f, 0.6f};
  const MatStyle heart = {{0.46f, 0.36f, 0.06f}, 0.62f, 0.30f, 1.0f, 0.00f, 0.9f};

  // 5 spreading 3D basal leaves (30 tris)
  for(int i = 0; i < 5; ++i) {
    const float yaw = float(i) * (Tau / 5.f) + 0.4f;
    b.addLeaf3D({0.f, 0.02f, 0.f}, yaw, 0.50f, 0.26f, 0.072f, 0.30f, 0.32f, leaf);
    }

  // 4 branching 3D stems + delicate rounded glossy 5-petal golden buttercups (4*12 + 4*26 = 152 -> ~182 tris)
  struct Head { float yaw, spread, h, r, tilt; };
  const Head heads[4] = {
    {0.2f, 0.13f, 0.96f, 0.088f, 0.28f},
    {1.8f, 0.16f, 0.82f, 0.082f, 0.38f},
    {3.4f, 0.15f, 0.74f, 0.078f, 0.42f},
    {5.0f, 0.17f, 0.62f, 0.074f, 0.46f},
    };
  for(const auto& hd : heads) {
    const V3 dir = {std::cos(hd.yaw), 0.f, std::sin(hd.yaw)};
    const V3 top = dir * hd.spread + V3{0.f, hd.h, 0.f};
    const V3 mid = dir * (hd.spread * 0.42f) + V3{0.f, hd.h * 0.52f, 0.f};
    b.addStem({0.f, 0.f, 0.f}, mid, top, 0.013f, 0.008f, 2, stem);
    const V3 ax = norm3(V3{0.f, 1.f, 0.f} + dir * hd.tilt);
    b.addBlossom3D(top, ax, 5, hd.r, hd.r * 0.56f, hd.r * 0.62f, hd.r * 0.08f,
                   hd.r * 0.28f, hd.r * 0.26f, pBase, pTip, heart, true);
    }
  }

void buildRedClover(MeshBuilder& b) {
  const MatStyle stem   = {{0.17f, 0.31f, 0.11f}, 0.68f, 0.50f, 1.0f, 0.95f, 0.1f};
  const MatStyle leaf   = {{0.14f, 0.28f, 0.10f}, 0.60f, 0.60f, 1.0f, 0.92f, 0.2f};
  const MatStyle mark   = {{0.24f, 0.39f, 0.18f}, 0.58f, 0.64f, 1.0f, 0.75f, 0.3f}; // pale clover chevron!
  const MatStyle flBot  = {{0.36f, 0.15f, 0.24f}, 0.74f, 0.52f, 1.0f, 0.00f, 0.6f};
  const MatStyle flTop  = {{0.62f, 0.30f, 0.44f}, 0.66f, 0.68f, 1.0f, 0.00f, 0.8f};

  // 5 spreading 3D trifoliate clover leaves (5 * 3 * 4 = 60 tris) — unmistakable from top-down!
  for(int i = 0; i < 5; ++i) {
    const float yaw = float(i) * (Tau / 5.f) + 0.3f;
    const float r   = 0.14f + 0.05f * float(i & 1);
    const float y   = 0.18f + 0.08f * float(i % 3);
    const V3    dir = {std::cos(yaw), 0.f, std::sin(yaw)};
    const V3    hub = dir * r + V3{0.f, y, 0.f};
    const V3    upN = norm3(V3{0.f, 1.f, 0.f} + dir * 0.22f);
    for(int j = -1; j <= 1; ++j) {
      const float a = yaw + float(j) * 1.95f;
      const V3    ld = norm3(V3{std::cos(a), 0.15f, std::sin(a)});
      b.addCloverLeaflet(hub, ld, upN, 0.135f, 0.068f, leaf, mark);
      }
    }

  // 3 stems + 3 faceted 3D ovoid clover heads (3*12 + 3*36 = 144 -> total ~204 tris)
  struct Head { float yaw, spread, h, r, hh; };
  const Head heads[3] = {
    {0.7f, 0.12f, 0.94f, 0.098f, 0.118f},
    {2.8f, 0.16f, 0.76f, 0.088f, 0.105f},
    {4.9f, 0.15f, 0.64f, 0.082f, 0.098f},
    };
  for(const auto& hd : heads) {
    const V3 dir = {std::cos(hd.yaw), 0.f, std::sin(hd.yaw)};
    const V3 top = dir * hd.spread + V3{0.f, hd.h, 0.f};
    const V3 mid = dir * (hd.spread * 0.45f) + V3{0.f, hd.h * 0.50f, 0.f};
    b.addStem({0.f, 0.f, 0.f}, mid, top, 0.015f, 0.010f, 2, stem);
    const V3 ax = norm3(V3{0.f, 1.f, 0.f} + dir * 0.28f);
    b.addOvoid(top + ax * (hd.hh * 0.72f), ax, hd.r, hd.hh, 6, 3, flBot, flTop);
    }
  }

void buildCornflower(MeshBuilder& b) {
  const MatStyle stem   = {{0.18f, 0.30f, 0.14f}, 0.72f, 0.46f, 1.0f, 0.90f, 0.1f};
  const MatStyle leaf   = {{0.16f, 0.28f, 0.14f}, 0.70f, 0.52f, 1.0f, 0.90f, 0.2f};
  const MatStyle cup    = {{0.19f, 0.31f, 0.12f}, 0.72f, 0.35f, 1.0f, 0.85f, 0.4f};
  const MatStyle pBase  = {{0.14f, 0.20f, 0.50f}, 0.58f, 0.72f, 1.0f, 0.00f, 0.6f};
  const MatStyle pTip   = {{0.24f, 0.38f, 0.74f}, 0.54f, 0.82f, 1.0f, 0.00f, 0.7f};
  const MatStyle heart  = {{0.14f, 0.14f, 0.38f}, 0.68f, 0.32f, 1.0f, 0.00f, 0.9f};

  // 4 slender linear basal/stem leaves (24 tris)
  for(int i = 0; i < 4; ++i) {
    const float yaw = float(i) * (Tau / 4.f) + 0.5f;
    b.addLeaf3D({0.f, 0.06f + 0.08f * float(i & 1), 0.f}, yaw, 0.78f, 0.30f, 0.032f, 0.28f, 0.25f, leaf);
    }

  // 3 slender stems + involucre cup + 8-floret flared 3D cornflower crowns (3*(12+12+22) = 138 -> ~162 tris)
  struct Head { float yaw, spread, h, r, tilt; };
  const Head heads[3] = {
    {0.5f, 0.15f, 0.97f, 0.145f, 0.30f},
    {2.6f, 0.18f, 0.81f, 0.130f, 0.42f},
    {4.7f, 0.16f, 0.68f, 0.120f, 0.46f},
    };
  for(const auto& hd : heads) {
    const V3 dir = {std::cos(hd.yaw), 0.f, std::sin(hd.yaw)};
    const V3 top = dir * hd.spread + V3{0.f, hd.h, 0.f};
    const V3 mid = dir * (hd.spread * 0.42f) + V3{0.f, hd.h * 0.54f, 0.f};
    b.addStem({0.f, 0.f, 0.f}, mid, top, 0.013f, 0.008f, 2, stem);
    const V3 ax = norm3(V3{0.f, 1.f, 0.f} + dir * hd.tilt);
    // Green scaly involucre cup underneath the florets (12 tris)
    b.addOvoid(top - ax * (hd.r * 0.22f), ax, hd.r * 0.30f, hd.r * 0.36f, 6, 1, cup, cup);
    b.addBlossom3D(top + ax * (hd.r * 0.08f), ax, 8, hd.r, hd.r * 0.34f, hd.r * 0.48f, hd.r * 0.08f,
                   hd.r * 0.32f, hd.r * 0.24f, pBase, pTip, heart, false);
    }
  }

void buildPoppy(MeshBuilder& b) {
  const MatStyle stem   = {{0.18f, 0.31f, 0.10f}, 0.72f, 0.48f, 1.0f, 0.95f, 0.1f};
  const MatStyle leaf   = {{0.15f, 0.27f, 0.09f}, 0.68f, 0.54f, 1.0f, 0.95f, 0.2f};
  const MatStyle pBase  = {{0.12f, 0.03f, 0.03f}, 0.50f, 0.42f, 1.0f, 0.00f, 0.5f}; // iconic dark basal blotch!
  const MatStyle pTip   = {{0.68f, 0.10f, 0.07f}, 0.44f, 0.88f, 1.0f, 0.00f, 0.6f}; // glowing crimson silk!
  const MatStyle pod    = {{0.16f, 0.22f, 0.08f}, 0.68f, 0.22f, 1.0f, 0.00f, 0.9f};

  // 4 deeply-arched basal leaves (24 tris)
  for(int i = 0; i < 4; ++i) {
    const float yaw = float(i) * (Tau / 4.f) + 0.35f;
    b.addLeaf3D({0.f, 0.02f, 0.f}, yaw, 0.54f, 0.30f, 0.068f, 0.34f, 0.30f, leaf);
    }

  // 3 graceful nodding stems + 3 large deep-cupped 4-petal crimson bowls (3*(18+22) = 120 -> ~144 tris)
  struct Head { float yaw, spread, h, r, tilt; };
  const Head heads[3] = {
    {0.8f, 0.14f, 0.96f, 0.185f, 0.28f},
    {3.0f, 0.18f, 0.80f, 0.165f, 0.40f},
    {5.1f, 0.16f, 0.68f, 0.150f, 0.44f},
    };
  for(const auto& hd : heads) {
    const V3 dir = {std::cos(hd.yaw), 0.f, std::sin(hd.yaw)};
    const V3 top = dir * hd.spread + V3{0.f, hd.h, 0.f};
    const V3 mid = dir * (hd.spread * 0.35f) + V3{0.f, hd.h * 0.58f, 0.f};
    b.addStem({0.f, 0.f, 0.f}, mid, top, 0.014f, 0.008f, 3, stem);
    const V3 ax = norm3(V3{0.f, 1.f, 0.f} + dir * hd.tilt);
    b.addBlossom3D(top, ax, 4, hd.r, hd.r * 0.72f, hd.r * 0.68f, hd.r * 0.12f,
                   hd.r * 0.24f, hd.r * 0.32f, pBase, pTip, pod, true);
    }
  }

void buildBroadleafRosette(MeshBuilder& b) {
  const MatStyle leafOut = {{0.11f, 0.22f, 0.07f}, 0.56f, 0.62f, 1.0f, 0.96f, 0.1f};
  const MatStyle leafIn  = {{0.15f, 0.28f, 0.09f}, 0.52f, 0.68f, 1.0f, 0.96f, 0.2f};
  const MatStyle clov    = {{0.12f, 0.24f, 0.08f}, 0.60f, 0.60f, 1.0f, 0.94f, 0.3f};
  const MatStyle mark    = {{0.19f, 0.32f, 0.13f}, 0.58f, 0.64f, 1.0f, 0.82f, 0.4f};
  const MatStyle spike   = {{0.19f, 0.28f, 0.10f}, 0.72f, 0.42f, 1.0f, 0.86f, 0.7f};

  // Outer tier: 6 broad cupped V-folded plantain leaves spreading wide near ground (36 tris)
  for(int i = 0; i < 6; ++i) {
    const float yaw = float(i) * (Tau / 6.f) + 0.15f;
    b.addLeaf3D({0.f, 0.03f, 0.f}, yaw, 0.48f, 0.74f + 0.10f * float(i & 1), 0.21f, 0.36f, 0.34f, leafOut, 1.14f);
    }
  // Inner tier: 4 steeper younger plantain leaves (24 tris)
  for(int i = 0; i < 4; ++i) {
    const float yaw = float(i) * (Tau / 4.f) + 0.65f;
    b.addLeaf3D({0.f, 0.05f, 0.f}, yaw, 0.82f, 0.54f, 0.15f, 0.28f, 0.38f, leafIn, 1.18f);
    }
  // 4 horizontal 3D clover trifoliates tucked around the rim (48 tris)
  for(int i = 0; i < 4; ++i) {
    const float yaw = float(i) * (Tau / 4.f) + 0.35f;
    const V3    dir = {std::cos(yaw), 0.f, std::sin(yaw)};
    const V3    hub = dir * 0.44f + V3{0.f, 0.20f, 0.f};
    const V3    upN = norm3(V3{0.f, 1.f, 0.f} + dir * 0.25f);
    for(int j = -1; j <= 1; ++j) {
      const float a = yaw + float(j) * 1.95f;
      b.addCloverLeaflet(hub, norm3(V3{std::cos(a), 0.10f, std::sin(a)}), upN, 0.22f, 0.11f, clov, mark);
      }
    }
  // 2 slender upright plantain flower spikes (2 * (12 + 12) = 48 -> total ~156 tris)
  for(int i = 0; i < 2; ++i) {
    const float yaw = 1.1f + float(i) * 3.1f;
    const V3    dir = {std::cos(yaw), 0.f, std::sin(yaw)};
    const V3    top = dir * 0.14f + V3{0.f, 0.94f - 0.14f * float(i), 0.f};
    b.addStem({0.f, 0.f, 0.f}, dir * 0.06f + V3{0.f, 0.45f, 0.f}, top, 0.018f, 0.012f, 2, spike);
    b.addOvoid(top + V3{0.f, 0.09f, 0.f}, {0.f, 1.f, 0.f}, 0.036f, 0.12f, 6, 1, spike, mark);
    }
  }

void buildYarrow(MeshBuilder& b) {
  const MatStyle stem   = {{0.18f, 0.32f, 0.12f}, 0.72f, 0.46f, 1.0f, 0.92f, 0.1f};
  const MatStyle leaf   = {{0.15f, 0.28f, 0.11f}, 0.72f, 0.54f, 1.0f, 0.92f, 0.2f};
  const MatStyle uBot   = {{0.62f, 0.60f, 0.50f}, 0.70f, 0.64f, 1.0f, 0.00f, 0.6f};
  const MatStyle uTop   = {{0.86f, 0.84f, 0.74f}, 0.64f, 0.74f, 1.0f, 0.00f, 0.8f};

  // 4 feathery basal leaves (24 tris)
  for(int i = 0; i < 4; ++i) {
    const float yaw = float(i) * (Tau / 4.f) + 0.2f;
    b.addLeaf3D({0.f, 0.02f, 0.f}, yaw, 0.62f, 0.30f, 0.058f, 0.34f, 0.28f, leaf);
    }

  // 2 sturdy upright stems (24 tris) + flat-domed 3D umbrella of 11 individual corymb floret clusters (11*12 = 132 -> ~180 tris)
  b.addStem({0.f, 0.f, 0.f}, { 0.03f, 0.46f,  0.02f}, { 0.05f, 0.90f,  0.03f}, 0.016f, 0.010f, 2, stem);
  b.addStem({0.f, 0.f, 0.f}, {-0.05f, 0.40f, -0.04f}, {-0.09f, 0.78f, -0.06f}, 0.014f, 0.009f, 2, stem);

  // Main upper umbel (7 clustered 3D domes arranged as a convex umbrella)
  const V3 cMain = {0.05f, 0.92f, 0.03f};
  b.addOvoid(cMain + V3{0.f, 0.03f, 0.f}, {0.f, 1.f, 0.f}, 0.070f, 0.042f, 6, 1, uBot, uTop);
  for(int i = 0; i < 6; ++i) {
    const float a = float(i) * (Tau / 6.f) + 0.3f;
    const V3    o = {std::cos(a) * 0.098f, -0.012f + 0.010f * float(i & 1), std::sin(a) * 0.098f};
    b.addOvoid(cMain + o, norm3(V3{0.f, 1.f, 0.f} + o * 1.5f), 0.062f, 0.038f, 6, 1, uBot, uTop);
    }
  // Secondary lower umbel (4 clustered 3D domes)
  const V3 cSub = {-0.09f, 0.80f, -0.06f};
  b.addOvoid(cSub + V3{0.f, 0.02f, 0.f}, {0.f, 1.f, 0.f}, 0.058f, 0.036f, 6, 1, uBot, uTop);
  for(int i = 0; i < 3; ++i) {
    const float a = float(i) * (Tau / 3.f) + 0.7f;
    const V3    o = {std::cos(a) * 0.075f, -0.010f, std::sin(a) * 0.075f};
    b.addOvoid(cSub + o, norm3(V3{0.f, 1.f, 0.f} + o * 1.5f), 0.050f, 0.032f, 6, 1, uBot, uTop);
    }
  }

void buildGrassPanicle(MeshBuilder& b) {
  const MatStyle culm  = {{0.20f, 0.29f, 0.10f}, 0.64f, 0.54f, 1.0f, 0.92f, 0.1f};
  const MatStyle leaf  = {{0.15f, 0.27f, 0.09f}, 0.58f, 0.62f, 1.0f, 0.95f, 0.2f};
  const MatStyle grBot = {{0.34f, 0.31f, 0.14f}, 0.66f, 0.62f, 1.0f, 0.55f, 0.6f};
  const MatStyle grTop = {{0.58f, 0.49f, 0.22f}, 0.60f, 0.74f, 1.0f, 0.30f, 0.8f};

  // 3 slender sheathing grass leaves at base (18 tris)
  for(int i = 0; i < 3; ++i) {
    const float yaw = float(i) * (Tau / 3.f) + 0.2f;
    b.addLeaf3D({0.f, 0.02f, 0.f}, yaw, 0.96f, 0.42f, 0.020f, 0.44f, 0.34f, leaf);
    }

  // 2 tall graceful arching culms with tightly attached overlapping 3D grass-ear glumes (zero floating pods! ~170 tris)
  for(int cIdx = 0; cIdx < 2; ++cIdx) {
    const float yaw = 0.6f + float(cIdx) * 2.9f;
    const float h   = cIdx == 0 ? 1.00f : 0.84f;
    const float sp  = cIdx == 0 ? 0.22f : 0.25f;
    const V3    dir = {std::cos(yaw), 0.f, std::sin(yaw)};
    const V3    p0  = {0.f, 0.f, 0.f};
    const V3    p1  = dir * (sp * 0.28f) + V3{0.f, h * 0.64f, 0.f};
    const V3    p2  = dir * sp + V3{0.f, h, 0.f};
    b.addStem(p0, p1, p2, 0.008f, 0.003f, 3, culm);

    // 14 slender attached 3D floret husks fanning directly from the upper 44% of the culm (2 tris each, attached at base!)
    for(int i = 0; i < 14; ++i) {
      const float f  = float(i) / 13.f;
      const float t  = 0.55f + 0.44f * f;
      const float u  = 1.f - t;
      const V3    at = p0 * (u*u) + p1 * (2.f*u*t) + p2 * (t*t);
      const V3    tg = norm3((p1 - p0) * (2.f*u) + (p2 - p1) * (2.f*t));
      const float ba = yaw + float(i) * 2.39996f;
      const V3    rad = {std::cos(ba), 0.f, std::sin(ba)};
      const float env = 1.f - 0.55f * f;
      const float len = 0.075f * env;
      const float hw  = 0.012f * env;
      const V3    gDir = norm3(tg * 0.72f + rad * 0.55f);
      const V3    side = norm3(cross3(gDir, V3{0.f, 1.f, 0.f}), {1.f, 0.f, 0.f});
      const V3    nG   = norm3(cross3(side, gDir));
      const float wf   = std::clamp(at.y * 1.05f, 0.f, 1.15f);

      const uint32_t v0 = b.addVert(at,                                      nG, grBot, wf, 0.72f);
      const uint32_t vL = b.addVert(at + gDir*(len*0.48f) - side*hw + nG*(hw*0.4f), norm3(nG - side*0.4f), grTop, wf, 0.94f);
      const uint32_t vR = b.addVert(at + gDir*(len*0.48f) + side*hw + nG*(hw*0.4f), norm3(nG + side*0.4f), grTop, wf, 0.94f);
      const uint32_t vT = b.addVert(at + gDir*len,                           nG, grTop, wf, 1.00f);
      b.addTri(v0, vL, vR);
      b.addTri(vL, vT, vR);
      }
    }
  }

void buildFern3D(MeshBuilder& b) {
  const MatStyle stem  = {{0.12f, 0.22f, 0.07f}, 0.70f, 0.42f, 1.0f, 0.96f, 0.1f};
  const MatStyle outer = {{0.10f, 0.21f, 0.06f}, 0.58f, 0.66f, 1.0f, 0.96f, 0.3f};
  const MatStyle inner = {{0.14f, 0.27f, 0.08f}, 0.54f, 0.74f, 1.0f, 0.94f, 0.6f};

  // True 3D 5-frond delicate shuttlecock woodland/swamp fern rosette (5 * 42 = 210 tris — slender 9-pair feathery pinnae!)
  // 3 outer sweeping horizontal-arched fronds
  for(int i = 0; i < 3; ++i) {
    const float yaw = float(i) * (Tau / 3.f) + 0.20f;
    b.addFernFrond3D(yaw, 0.94f + 0.06f * float(i & 1), 0.64f, 0.32f, 0.22f, stem, outer);
    }
  // 2 inner taller arched fronds offset in azimuth
  for(int i = 0; i < 2; ++i) {
    const float yaw = float(i) * Pi + 1.25f;
    b.addFernFrond3D(yaw, 0.68f, 0.88f, 0.18f, 0.17f, stem, inner);
    }
  }

void buildCattail3D(MeshBuilder& b) {
  const MatStyle stalk  = {{0.20f, 0.33f, 0.12f}, 0.60f, 0.44f, 1.0f, 0.90f, 0.1f};
  const MatStyle leaf   = {{0.16f, 0.31f, 0.11f}, 0.54f, 0.58f, 1.0f, 0.92f, 0.2f};
  const MatStyle headLo = {{0.10f, 0.045f, 0.018f}, 0.90f, 0.08f, 1.0f, 0.00f, 0.7f};
  const MatStyle headHi = {{0.18f, 0.085f, 0.036f}, 0.86f, 0.12f, 1.0f, 0.00f, 0.8f};
  const MatStyle spike  = {{0.40f, 0.34f, 0.18f}, 0.76f, 0.25f, 1.0f, 0.00f, 0.9f};

  // Sturdy 3D reed stalk (24 tris)
  b.addStem({0.f, 0.f, 0.f}, {0.02f, 0.50f, 0.01f}, {0.04f, 0.92f, 0.02f}, 0.015f, 0.011f, 4, stalk);
  // True 3D velvety cylindrical brown seedhead (6 sides x 3 rings = 36 tris) + apical spike (12 tris)
  b.addOvoid({0.034f, 0.80f, 0.017f}, {0.04f, 1.f, 0.02f}, 0.034f, 0.115f, 6, 3, headLo, headHi);
  b.addStem({0.038f, 0.90f, 0.019f}, {0.041f, 0.95f, 0.021f}, {0.044f, 1.00f, 0.022f}, 0.007f, 0.002f, 2, spike);

  // 4 tall arching 3D V-folded sword leaves fanning around base (4 * 6 = 24 -> total ~96 tris)
  for(int i = 0; i < 4; ++i) {
    const float yaw = float(i) * (Tau / 4.f) + 0.45f;
    b.addLeaf3D({0.f, 0.0f, 0.f}, yaw, 1.24f - 0.08f * float(i & 1), 0.76f + 0.12f * float(i & 1),
                0.028f, 0.24f, 0.42f, leaf, 1.08f);
    }
  }

}

FloraMeshLibrary buildFloraMeshLibrary() {
  FloraMeshLibrary lib;
  lib.lod0Stride = FloraMeshVerts;
  lib.lod1Stride = FloraMeshVerts;
  lib.textured   = false;
  lib.vertices.reserve(FloraMeshSpeciesCount * 220u);
  lib.indices.assign(FloraMeshHeaderUints + size_t(FloraMeshSpeciesCount) * FloraMeshVerts, 0xFFFFFFFFu);
  lib.indices[0] = lib.lod0Stride;
  lib.indices[1] = lib.lod1Stride;
  lib.indices[2] = FloraMeshHeaderUints; // LOD1 aliases LOD0 for procedural fallback
  lib.indices[3] = FloraMeshSpeciesCount;
  lib.triCount.assign(FloraMeshSpeciesCount, 0u);
  lib.lod1TriCount.assign(FloraMeshSpeciesCount, 0u);

  using BuildFn = void(*)(MeshBuilder&);
  const BuildFn builders[FloraMeshSpeciesCount] = {
    &buildDaisy,
    &buildButtercup,
    &buildRedClover,
    &buildCornflower,
    &buildPoppy,
    &buildBroadleafRosette,
    &buildYarrow,
    &buildGrassPanicle,
    &buildFern3D,
    &buildCattail3D,
    };

  for(uint32_t s = 0; s < FloraMeshSpeciesCount; ++s) {
    MeshBuilder b{lib.vertices, lib.indices, FloraMeshHeaderUints + s * FloraMeshVerts, 0u};
    builders[s](b);
    lib.triCount[s]     = b.tris;
    lib.lod1TriCount[s] = b.tris;
    }
  return lib;
  }

bool loadFloraMeshPack(const std::filesystem::path& path, FloraMeshLibrary& out) {
  std::ifstream in(path, std::ios::binary);
  if(!in)
    return false;
  struct FileHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t speciesCount;
    uint32_t lodCount;
    uint32_t lod0Stride;
    uint32_t lod1Stride;
    uint32_t vertCount;
    uint32_t idxCount;
    } hdr = {};
  in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
  if(!in || hdr.magic != FloraMeshFileMagic || hdr.version != FloraMeshFileVersion)
    return false;
  if(hdr.speciesCount != FloraMeshSpeciesCount || hdr.lodCount != 2u)
    return false;
  if(hdr.lod0Stride == 0u || (hdr.lod0Stride % 3u) != 0u || hdr.lod0Stride > 65535u * 3u)
    return false;
  if(hdr.lod1Stride == 0u || (hdr.lod1Stride % 3u) != 0u || hdr.lod1Stride > hdr.lod0Stride)
    return false;
  if(hdr.vertCount == 0u || hdr.vertCount > 2'000'000u)
    return false;
  const uint64_t expectedIdx = uint64_t(hdr.speciesCount) * (uint64_t(hdr.lod0Stride) + uint64_t(hdr.lod1Stride));
  if(hdr.idxCount != expectedIdx)
    return false;

  FloraMeshLibrary lib;
  lib.lod0Stride = hdr.lod0Stride;
  lib.lod1Stride = hdr.lod1Stride;
  lib.textured   = true;
  lib.vertices.resize(hdr.vertCount);
  lib.indices.resize(FloraMeshHeaderUints + hdr.idxCount);
  lib.indices[0] = hdr.lod0Stride;
  lib.indices[1] = hdr.lod1Stride;
  lib.indices[2] = FloraMeshHeaderUints + hdr.speciesCount * hdr.lod0Stride;
  lib.indices[3] = hdr.speciesCount;

  in.read(reinterpret_cast<char*>(lib.vertices.data()), std::streamsize(lib.vertices.size() * sizeof(FloraMeshVertex)));
  in.read(reinterpret_cast<char*>(lib.indices.data() + FloraMeshHeaderUints), std::streamsize(hdr.idxCount * sizeof(uint32_t)));
  if(!in)
    return false;

  // Validate all non-sentinel indices and tally actual triangle counts per species/LOD.
  lib.triCount.assign(FloraMeshSpeciesCount, 0u);
  lib.lod1TriCount.assign(FloraMeshSpeciesCount, 0u);
  const uint32_t lod0Base = FloraMeshHeaderUints;
  const uint32_t lod1Base = lib.indices[2];
  for(uint32_t s = 0; s < FloraMeshSpeciesCount; ++s) {
    for(uint32_t i = 0; i < hdr.lod0Stride; i += 3u) {
      const uint32_t a = lib.indices[lod0Base + s * hdr.lod0Stride + i + 0u];
      const uint32_t b = lib.indices[lod0Base + s * hdr.lod0Stride + i + 1u];
      const uint32_t c = lib.indices[lod0Base + s * hdr.lod0Stride + i + 2u];
      if(a == 0xFFFFFFFFu && b == 0xFFFFFFFFu && c == 0xFFFFFFFFu)
        continue;
      if(a >= hdr.vertCount || b >= hdr.vertCount || c >= hdr.vertCount)
        return false;
      ++lib.triCount[s];
      }
    for(uint32_t i = 0; i < hdr.lod1Stride; i += 3u) {
      const uint32_t a = lib.indices[lod1Base + s * hdr.lod1Stride + i + 0u];
      const uint32_t b = lib.indices[lod1Base + s * hdr.lod1Stride + i + 1u];
      const uint32_t c = lib.indices[lod1Base + s * hdr.lod1Stride + i + 2u];
      if(a == 0xFFFFFFFFu && b == 0xFFFFFFFFu && c == 0xFFFFFFFFu)
        continue;
      if(a >= hdr.vertCount || b >= hdr.vertCount || c >= hdr.vertCount)
        return false;
      ++lib.lod1TriCount[s];
      }
    }
  out = std::move(lib);
  return true;
  }

}
