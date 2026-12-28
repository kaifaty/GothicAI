#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "asset/material.h"

// Automatic world-wide landscape material height-blending, steep-cliff biplanar projection,
// continuous macro variation, and distance Vista-UV anti-tiling
// (docs/landscape-plan.md step B3; reports/render-features/2026-12-02-landscape-blend/README.md).
//
// Switches:
//   [INTERNAL] landscapeBlend=1 (0/off, 1/on, cliff, seam)
//   JIVAT_LANDSCAPE_BLEND=0|1|off|on|cliff|seam
//   bench `landscapeblend on|off|cliff|seam|default`
namespace LandscapeBlend {

enum class Mode : uint8_t {
  Off       = 0,
  CliffOnly = 1,
  SeamOnly  = 2,
  Full      = 3,
  };

constexpr uint32_t GridSide       = 256u;   // 256x256 wrapped spatial hash table (1024 m wrap)
constexpr uint32_t GridBinCm      = 400u;   // 4.0 m cells (same scale as Grass::BorderBin)
constexpr float    SeamPadCm      = 160.f;  // maximum search padding around a segment (cm)
constexpr uint32_t MaxBinEntries  = 63u;    // 6-bit count in table entry (offset << 6 | count)
constexpr uint32_t SeamWords      = 9u;     // 9 uint32 words (36 bytes) per packed segment
constexpr uint16_t MaxMatKey      = 8191u;  // 13-bit canonical texture ID (1..8191)

struct SeamSeg final {
  float    ax = 0.f, ay = 0.f, az = 0.f;
  float    bx = 0.f, by = 0.f, bz = 0.f;
  uint32_t bucketA = 0, bucketB = 0;
  uint16_t matKeyA = 0, matKeyB = 0;
  Class    clsA    = Class::None;
  Class    clsB    = Class::None;
  };

struct SeamHit final {
  bool     found       = false;
  float    distCm      = 0.f;
  uint32_t otherBucket = 0;
  uint16_t otherMatKey = 0;
  Class    otherCls    = Class::None;
  bool     symmetric   = false;
  };

inline bool isWorldProjected(Class cls) {
  return cls==Class::Ground || isRockClass(cls);
  }

inline bool canSeamBlend(Class a, Class b) {
  return a!=Class::None && b!=Class::None && (isWorldProjected(a) || isWorldProjected(b));
  }

// A valid bucket with key zero contributes only an undisplaced edge. Height field keys
// live above the color key range and match across materials sharing the same projection.
inline bool needsSeam(Class a, uint16_t keyA, Class b, uint16_t keyB) {
  if(keyA==keyB)
    return false;
  if(keyA>MaxMatKey || keyB>MaxMatKey)
    return true;
  return keyA!=0u && keyB!=0u && canSeamBlend(a,b);
  }

// Packed per-bucket landscape metadata (stored in BucketGpu::landscapeMeta):
//   bits  0..2 : Class (0..7)
//   bits  3..15: matKey (1..8191, canonical per texture)
//   bits 16..31: tileCm (world repeat period in cm, 1..65535)
inline uint32_t packMeta(Class cls, uint16_t matKey, uint16_t tileCm) {
  if(cls==Class::None || matKey==0u)
    return 0u;
  return (uint32_t(cls) & 0x7u) |
         ((uint32_t(matKey) & 0x1FFFu) << 3u) |
         (uint32_t(tileCm) << 16u);
  }

inline Class unpackClass(uint32_t meta) {
  return static_cast<Class>(meta & 0x7u);
  }

inline uint16_t unpackMatKey(uint32_t meta) {
  return uint16_t((meta >> 3u) & 0x1FFFu);
  }

inline uint16_t unpackTileCm(uint32_t meta) {
  return uint16_t(meta >> 16u);
  }

inline bool parseMode(std::string_view raw, Mode& out) {
  std::string s;
  s.reserve(raw.size());
  for(char c : raw) {
    if(!std::isspace(static_cast<unsigned char>(c)))
      s.push_back(char(std::tolower(static_cast<unsigned char>(c))));
    }
  if(s=="0" || s=="off" || s=="false" || s=="no" || s=="none") {
    out = Mode::Off;
    return true;
    }
  if(s=="1" || s=="on" || s=="true" || s=="yes" || s=="full" || s=="all") {
    out = Mode::Full;
    return true;
    }
  if(s=="cliff" || s=="cliffs" || s=="rock" || s=="projection") {
    out = Mode::CliffOnly;
    return true;
    }
  if(s=="seam" || s=="seams" || s=="blend" || s=="ground") {
    out = Mode::SeamOnly;
    return true;
    }
  return false;
  }

// Returns -1 when unset/unrecognized, or static_cast<int>(Mode).
inline int envOverride() {
  const char* env = std::getenv("JIVAT_LANDSCAPE_BLEND");
  if(env==nullptr || env[0]=='\0')
    return -1;
  Mode m = Mode::Full;
  if(parseMode(env, m))
    return int(m);
  return -1;
  }

inline Mode resolveMode(Mode iniSetting, int benchOverride = -1) {
  if(benchOverride>=0 && benchOverride<=int(Mode::Full))
    return static_cast<Mode>(benchOverride);
  return iniSetting;
  }

inline bool cliffEnabled(Mode m) {
  return m==Mode::CliffOnly || m==Mode::Full;
  }

inline bool seamEnabled(Mode m) {
  return m==Mode::SeamOnly || m==Mode::Full;
  }

// Endpoint-preserving symmetric height-based blend factor (mirrors lsHeightBlendWeight in GLSL):
//   - w == 0 -> exact 0.0 for all hA, hB (zero pop at blend band edge)
//   - w == 1 -> exact 1.0 for all hA, hB (zero seam on asymmetric Path/RockStrip edge)
//   - blend(B, A, 1-w) == 1 - blend(A, B, w) for all w, hA, hB (exact 50/50 seam symmetry!)
inline float heightBlendWeight(float hA, float hB, float w, float contrast = 0.14f, float heightStrength = 0.42f) {
  const float wc = std::clamp(w, 0.f, 1.f);
  const float mask = 4.f * wc * (1.f - wc);
  const float s = wc + (hB - hA) * heightStrength * mask;
  const float c = std::clamp(contrast, 0.02f, 0.49f);
  const float t = std::clamp((s - (0.5f - c)) / (2.f * c), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
  }

inline uint32_t floatBits(float v) {
  uint32_t u = 0;
  std::memcpy(&u, &v, sizeof(u));
  return u;
  }

inline float bitsFloat(uint32_t u) {
  float v = 0.f;
  std::memcpy(&v, &u, sizeof(v));
  return v;
  }

// Pack 3D seam segments into the GPU 256x256 wrapped spatial hash grid SSBO.
// Header (4 words): [GridSide (0 if empty), GridBinCm, segCount, optional relief table offset]
// Table  (GridSide*GridSide words): (wordOffset << 6) | count
// Payload: 9 words per segment instance in each covered bin:
//   [0..2] ax, ay, az (floatBits)
//   [3..5] bx, by, bz (floatBits)
//   [6]    bucketA (32-bit DrawBuckets::Id)
//   [7]    bucketB (32-bit DrawBuckets::Id)
//   [8]    matKeyA | (matKeyB << 13) | (clsA << 26) | (clsB << 29)
inline std::vector<uint32_t> packSeamGrid(std::span<const SeamSeg> segs, std::span<const SeamSeg> contacts = {}) {
  if(segs.empty() && contacts.empty())
    return {0u, GridBinCm, 0u, 0u};

  const size_t cellCount = size_t(GridSide) * size_t(GridSide);
  std::vector<uint32_t> counts(cellCount, 0u);
  const float invBin = 1.f / float(GridBinCm);
  const uint32_t mask = GridSide - 1u;

  constexpr float contactPadCm = 24.f;
  auto visitBins = [&](const SeamSeg& s, bool contact, auto&& fn) {
    const float pad = contact ? contactPadCm : SeamPadCm;
    const float loX = std::min(s.ax, s.bx) - pad;
    const float hiX = std::max(s.ax, s.bx) + pad;
    const float loZ = std::min(s.az, s.bz) - pad;
    const float hiZ = std::max(s.az, s.bz) + pad;
    const int32_t ix0 = int32_t(std::floor(loX * invBin));
    const int32_t ix1 = int32_t(std::floor(hiX * invBin));
    const int32_t iz0 = int32_t(std::floor(loZ * invBin));
    const int32_t iz1 = int32_t(std::floor(hiZ * invBin));
    // Guard against huge degenerate spans (cap to 32 cells per axis = 128 m)
    if(!contact && (ix1 - ix0 > 32 || iz1 - iz0 > 32))
      return;
    // A long contact can wrap, but each bin needs at most one copy.
    for(int32_t iz = iz0; iz<=std::min(iz1,iz0+int32_t(GridSide)-1); ++iz) {
      const uint32_t rz = (uint32_t(iz) & mask) * GridSide;
      for(int32_t ix = ix0; ix<=std::min(ix1,ix0+int32_t(GridSide)-1); ++ix)
        fn(rz + (uint32_t(ix) & mask));
      }
    };

  for(const auto& s : segs) {
    visitBins(s, false, [&](uint32_t bin) {
      if(counts[bin]<MaxBinEntries)
        ++counts[bin];
      });
    }

  const uint32_t tableStart = 4u;
  uint32_t cursor = tableStart + uint32_t(cellCount);
  std::vector<uint32_t> out(cursor, 0u);
  out[0] = GridSide;
  out[1] = GridBinCm;
  out[2] = uint32_t(segs.size());
  out[3] = 0u;

  std::vector<uint32_t> writeAt(cellCount, 0u);
  for(size_t i = 0; i<cellCount; ++i) {
    if(counts[i]==0u)
      continue;
    out[tableStart + i] = (cursor << 6u) | counts[i];
    writeAt[i] = cursor;
    cursor += counts[i] * SeamWords;
    }

  out.resize(cursor, 0u);
  std::vector<uint32_t> written(cellCount, 0u);
  for(const auto& s : segs) {
    const uint32_t w8 = (uint32_t(s.matKeyA) & 0x1FFFu) |
                        ((uint32_t(s.matKeyB) & 0x1FFFu) << 13u) |
                        ((uint32_t(s.clsA) & 0x7u) << 26u) |
                        ((uint32_t(s.clsB) & 0x7u) << 29u);
    const uint32_t fax = floatBits(s.ax), fay = floatBits(s.ay), faz = floatBits(s.az);
    const uint32_t fbx = floatBits(s.bx), fby = floatBits(s.by), fbz = floatBits(s.bz);
    visitBins(s, false, [&](uint32_t bin) {
      if(written[bin]>=counts[bin])
        return;
      const uint32_t at = writeAt[bin] + written[bin] * SeamWords;
      out[at + 0u] = fax;
      out[at + 1u] = fay;
      out[at + 2u] = faz;
      out[at + 3u] = fbx;
      out[at + 4u] = fby;
      out[at + 5u] = fbz;
      out[at + 6u] = s.bucketA;
      out[at + 7u] = s.bucketB;
      out[at + 8u] = w8;
      ++written[bin];
      });
    }
  // Geometry contacts cannot be dropped at MaxBinEntries. Keep their uncapped ranges
  // separate so they neither evict shading seams nor cost a scan through unrelated materials.
  if(!contacts.empty()) {
    constexpr uint32_t words = 7u;
    std::fill(counts.begin(),counts.end(),0u);
    for(const auto& s:contacts)
      visitBins(s,true,[&](uint32_t bin) { ++counts[bin]; });
    out[3] = cursor;
    size_t end = out.size()+cellCount+2u;
    for(size_t i=0;i<cellCount;++i) {
      writeAt[i] = uint32_t(end);
      end += size_t(counts[i])*words;
      if(end>UINT32_MAX)
        throw std::overflow_error("Landscape contact table exceeds GPU word range");
      }
    out.resize(end);
    out[cursor] = floatBits(contactPadCm);
    std::copy(writeAt.begin(),writeAt.end(),out.begin()+cursor+1u);
    out[cursor+1u+cellCount] = uint32_t(end);
    for(const auto& s:contacts) {
      visitBins(s,true,[&](uint32_t bin) {
        const uint32_t at = writeAt[bin];
        writeAt[bin] += words;
        out[at] = s.matKeyA | (uint32_t(s.matKeyB)<<16u);
        out[at+1] = floatBits(s.ax);
        out[at+2] = floatBits(s.ay);
        out[at+3] = floatBits(s.az);
        out[at+4] = floatBits(s.bx);
        out[at+5] = floatBits(s.by);
        out[at+6] = floatBits(s.bz);
        });
      }
    }
  return out;
  }

// CPU reference query matching lsNearestSeam in shader/materials/landscape_blend.glsl.
inline SeamHit nearestSeam(std::span<const uint32_t> grid, const Tempest::Vec3& p,
                           uint16_t myMatKey, Class myCls, float limitCm = SeamPadCm) {
  SeamHit hit;
  if(grid.size()<4u || grid[0]==0u || myMatKey==0u || myCls==Class::None)
    return hit;
  const uint32_t side = grid[0];
  const float bin = float(grid[1]);
  const int32_t cx = int32_t(std::floor(p.x / bin));
  const int32_t cz = int32_t(std::floor(p.z / bin));
  const uint32_t entry = grid[4u + (uint32_t(cz) & (side - 1u)) * side + (uint32_t(cx) & (side - 1u))];
  const uint32_t count = entry & 63u;
  uint32_t at = entry >> 6u;
  const bool myWorld = isWorldProjected(myCls);
  float bestD = limitCm;

  for(uint32_t i = 0u; i<count; ++i, at += SeamWords) {
    const uint32_t w8 = grid[at + 8u];
    const uint16_t matA = uint16_t(w8 & 0x1FFFu);
    const uint16_t matB = uint16_t((w8 >> 13u) & 0x1FFFu);
    const bool matchA = (matA==myMatKey);
    const bool matchB = (matB==myMatKey);
    if(!matchA && !matchB)
      continue;
    const Class otherCls = static_cast<Class>(matchA ? ((w8 >> 29u) & 0x7u) : ((w8 >> 26u) & 0x7u));
    const bool otherWorld = isWorldProjected(otherCls);
    // Asymmetric seam (world-projected <-> mesh-UV): only blend on the mesh-UV side (w=1 at edge -> seamless!).
    if(myWorld && !otherWorld)
      continue;
    if(!otherWorld)
      continue;
    const uint16_t otherMat = matchA ? matB : matA;
    const uint32_t otherBucket = matchA ? grid[at + 7u] : grid[at + 6u];

    const Tempest::Vec3 a(bitsFloat(grid[at + 0u]), bitsFloat(grid[at + 1u]), bitsFloat(grid[at + 2u]));
    const Tempest::Vec3 b(bitsFloat(grid[at + 3u]), bitsFloat(grid[at + 4u]), bitsFloat(grid[at + 5u]));
    const Tempest::Vec3 ab = b - a;
    const Tempest::Vec3 ap = p - a;
    const float ab2 = ab.x*ab.x + ab.y*ab.y + ab.z*ab.z;
    const float t = ab2>1e-6f ? std::clamp((ap.x*ab.x + ap.y*ab.y + ap.z*ab.z) / ab2, 0.f, 1.f) : 0.f;
    const Tempest::Vec3 diff(ap.x - ab.x*t, ap.y - ab.y*t, ap.z - ab.z*t);
    const float d = std::sqrt(diff.x*diff.x + diff.y*diff.y + diff.z*diff.z);

    if(d < bestD - 0.5f || (std::abs(d - bestD)<=0.5f && (!hit.found || otherMat < hit.otherMatKey))) {
      bestD           = d;
      hit.found       = true;
      hit.distCm      = d;
      hit.otherBucket = otherBucket;
      hit.otherMatKey = otherMat;
      hit.otherCls    = otherCls;
      hit.symmetric   = myWorld && otherWorld;
      }
    }
  return hit;
  }

} // namespace LandscapeBlend
