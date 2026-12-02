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
//   OPENGOTHIC_LANDSCAPE_BLEND=0|1|off|on|cliff|seam
//   bench `landscapeblend on|off|cliff|seam|default`
namespace LandscapeBlend {

enum class Class : uint8_t {
  None          = 0, // man-made architecture, water, vegetation, alpha-tested or animated
  Ground        = 1, // isotropic natural ground (grass, forest floor, dirt, sand, snow)
  Path          = 2, // directional authored-UV ground (roads with ruts, plowed fields, shore strips)
  Rock          = 3, // natural cliffs, boulders, mountains, cave walls (biplanar world projection)
  RockStrip     = 4, // strip cliffs with artist-painted top grass (STEIN_02: rock body v in 0.41..0.97)
  RockStripBoth = 5, // strip cliffs with top & bottom grass (STEIN_04, WALL_TRANS: rock body v in 0.36..0.70)
  };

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
constexpr uint32_t SeamWords      = 8u;     // 8 uint32 words (32 bytes) per packed segment
constexpr uint16_t MaxMatKey      = 8191u;  // 13-bit canonical texture ID (1..8191)

struct SeamSeg final {
  float    ax = 0.f, ay = 0.f, az = 0.f;
  float    bx = 0.f, by = 0.f, bz = 0.f;
  uint16_t bucketA = 0, bucketB = 0;
  uint16_t matKeyA = 0, matKeyB = 0;
  Class    clsA    = Class::None;
  Class    clsB    = Class::None;
  };

struct SeamHit final {
  bool     found       = false;
  float    distCm      = 0.f;
  uint16_t otherBucket = 0;
  uint16_t otherMatKey = 0;
  Class    otherCls    = Class::None;
  bool     symmetric   = false;
  };

inline bool isRockClass(Class cls) {
  return cls==Class::Rock || cls==Class::RockStrip || cls==Class::RockStripBoth;
  }

inline bool isWorldProjected(Class cls) {
  return cls==Class::Ground || isRockClass(cls);
  }

inline bool canSeamBlend(Class a, Class b) {
  return a!=Class::None && b!=Class::None && (isWorldProjected(a) || isWorldProjected(b));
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
  const char* env = std::getenv("OPENGOTHIC_LANDSCAPE_BLEND");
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

namespace detail {

inline std::string toUpperAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char c : s)
    out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  return out;
  }

inline bool hasAny(std::string_view s, std::initializer_list<std::string_view> tokens) {
  for(auto tok : tokens)
    if(s.find(tok)!=std::string_view::npos)
      return true;
  return false;
  }

inline bool startsWithAny(std::string_view s, std::initializer_list<std::string_view> prefixes) {
  for(auto p : prefixes)
    if(s.size()>=p.size() && s.substr(0, p.size())==p)
      return true;
  return false;
  }

// Strip `S:<ROOM>_` room-copy prefix (same rule as scripts/content/world/world_classes.py).
// Rejects interior house rooms directly.
inline bool stripRoomPrefix(std::string_view upper, std::string_view& out, bool& isInteriorRoom) {
  isInteriorRoom = false;
  out = upper;
  if(upper.size()<3 || upper[0]!='S' || upper[1]!=':')
    return true;
  const size_t us = upper.find('_', 2);
  if(us==std::string_view::npos) {
    out = upper.substr(2);
    return true;
    }
  const std::string_view room = upper.substr(2, us - 2);
  if(hasAny(room, {"HAUS","HOUSE","CITY","TAVERN","KLOSTER","CASTLE","TOWER","SHIP","MONASTERY","HARBOUR"})) {
    isInteriorRoom = true;
    return false;
    }
  bool hasDigit = false;
  for(char c : room)
    if(c>='0' && c<='9') {
      hasDigit = true;
      break;
      }
  if(hasDigit || hasAny(room, {"CAVE","MINE","CRYPT","TOMB"}))
    out = upper.substr(us + 1);
  else
    out = upper.substr(2);
  return true;
  }

} // namespace detail

// Classify an opaque landscape material by Gothic texture name and material group.
// Mirrors scripts/content/world/world_classes.py (verified on 473,502 NEWWORLD triangles)
// and strictly excludes man-made buildings, cobbles, bridges, interiors, water and vegetation.
inline Class classify(std::string_view texName, asset::MaterialGroup group) {
  if(group==asset::MaterialGroup::WATER || texName.empty())
    return Class::None;

  const std::string upper = detail::toUpperAscii(texName);
  std::string_view name = upper;
  bool interior = false;
  if(!detail::stripRoomPrefix(upper, name, interior) || interior)
    return Class::None;

  // Strip extension if present (.TGA, .TEX, etc.)
  if(const size_t dot = name.rfind('.'); dot!=std::string_view::npos)
    name = name.substr(0, dot);

  // 1. Water & transparency decals
  if(detail::hasAny(name, {"WATER","OWODWFALL","LOOKTHROUGH"}))
    return Class::None;

  // 2. Vegetation / alpha / decals (never landscape ground)
  const bool isVeg = detail::hasAny(name, {
    "TREE","BRANCH","BUSH","PLANT","LEAVE","BARK","DUCKWEED","SEEROSE",
    "GRASS_DECAL","FULLALPHA","FERN","FARN","IVY","LEAF","REED","SCHILF",
    "VINE","LIANE","WEED","ALPHA","DECAL","MUSHROOM","ROPE","SPIDER","WEB"
    });
  if(isVeg && !detail::hasAny(name, {"SWEETGRASS","DARKWOOD_TREE_QUAD"}))
    return Class::None;

  // 3. Man-made architecture, cobbles, wood, bridges, interiors (STRICT EXCLUSION)
  if(detail::hasAny(name, {
    "CITY","HARBOUR","MONASTERY","SHIP","MAYA","XARDAS","BAUERNHAUS",
    "STONEWALL","ROOF","OLDSTONEPATH","STONEPATH","PFLASTER","FACHWERK",
    "DUNGEON","BODENDIELEN","HOUSE","HAUS","TOWER","FENCE","BRIDGE",
    "STAIR","WOODPLANK","WOODWALL","WOODFLOOR","WOODROOF","FLOOR",
    "CASTLE","KLOSTER","BRETTER","OC_","OM_","OW_MISC","NW_MISC",
    "STONEGROUND","GROUNDSTONES","FOREST_STONE","BRICK","TILE",
    "CARPET","PLANK","GATE","DOOR","WINDOW","CHURCH","SHRINE",
    "STATUE","PILLAR","COLUMN","RUIN"
    }))
    return Class::None;
  if(name.find("WOOD")!=std::string_view::npos && name.find("DARKWOOD")==std::string_view::npos)
    return Class::None;

  // Generic WALL is man-made unless it is an explicit natural cliff/cave wall.
  if(name.find("WALL")!=std::string_view::npos &&
     !detail::hasAny(name, {"CAVEWALL","CANYONWALL","WALL_TRANS","WALLTRANS"}))
    return Class::None;

  // 4. Strip rocks with artist-painted grass rims (preserve grass rim, biplanar-project rock body)
  if(detail::hasAny(name, {"STEIN_04","WALL_TRANS","WALLTRANS"}))
    return Class::RockStripBoth;
  if(detail::hasAny(name, {"STEIN_02"}))
    return Class::RockStrip;

  // 5. Directional paths, plowed fields & shore strips (keep authored mesh UV!)
  if(detail::hasAny(name, {"GRASSPATH","_PATH","PATH_","ACKER","FIELD","SEESTRAND","STRAND"}))
    return Class::Path;

  // 6. Natural rocks, cliffs, mountains, cave walls
  const bool isRock = detail::hasAny(name, {
    "STEIN","FELS","MOUNTAIN","CAVEWALL","SURROUNDING","OMWA",
    "ROCK","LAVA","CLIFF","STONE_BIG","VOLCANO","NATURESTONE","CANYONWALL"
    });
  if(isRock && !detail::hasAny(name, {"BODEN","GROUND","PATH"}))
    return Class::Rock;

  // 7. Natural isotropic ground (grass, forest floor, dirt, sand, mud, snow)
  const bool isGround = detail::hasAny(name, {
    "GRASS","WALDBODEN","SAND","KIES","BODEN_","_BODEN","WBODEN",
    "SEEBODEN","SWEETGRASS","WASTELAND","GROUND","DIRT","LEHM","ERDE",
    "MEADOW","MOOR","SNOW","SCHNEE","DARKWOOD_TREE_QUAD","SWAMPGROUND"
    });
  if(isGround)
    return Class::Ground;

  // 8. Remaining OW/NW nature stones or OW dragon-area rock/ground
  if(detail::startsWithAny(name, {"NW_NATURE","OW_NATURE","OW_SURFACE","OW_ICEDRAGON",
                                  "OW_STONEDRAGON","OW_SWAMPDRAGON","OW_FIREDRAGON",
                                  "OW_FOREST","OWODWA","OWODFL"})) {
    if(name.find("STONE")!=std::string_view::npos || group==asset::MaterialGroup::STONE)
      return Class::Rock;
    if(group==asset::MaterialGroup::EARTH)
      return Class::Ground;
    }

  return Class::None;
  }

// Deterministic world-space repeat period in centimetres (invariant across chunks!).
inline uint16_t tilePeriodCm(Class cls, std::string_view texName) {
  if(isRockClass(cls)) {
    const std::string upper = detail::toUpperAscii(texName);
    if(detail::hasAny(upper, {"STEIN_07","SURROUNDING","MOUNTAIN"}))
      return 1150u; // distant mountain faces
    if(detail::hasAny(upper, {"CAVEWALL","VOLCANO"}))
      return 420u;
    return 520u;    // near Khorinis cliffs (matches STEIN_03 / b3-rock-material ~5-5.75 m)
    }
  if(cls==Class::Ground) {
    const std::string upper = detail::toUpperAscii(texName);
    if(detail::hasAny(upper, {"SAND","KIES","SEEBODEN"}))
      return 340u;
    if(detail::hasAny(upper, {"DARKWOOD","FOREST"}))
      return 380u;
    return 400u;    // Khorinis meadow/grass/dirt (~4.0 m, ~125 px/m on 512px base)
    }
  return 400u;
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
// Header (4 words): [GridSide (0 if empty), GridBinCm, segCount, 0]
// Table  (GridSide*GridSide words): (wordOffset << 6) | count
// Payload: 8 words per segment instance in each covered bin:
//   [0..2] ax, ay, az (floatBits)
//   [3..5] bx, by, bz (floatBits)
//   [6]    bucketA | (bucketB << 16)
//   [7]    matKeyA | (matKeyB << 13) | (clsA << 26) | (clsB << 29)
inline std::vector<uint32_t> packSeamGrid(std::span<const SeamSeg> segs) {
  if(segs.empty())
    return {0u, GridBinCm, 0u, 0u};

  const size_t cellCount = size_t(GridSide) * size_t(GridSide);
  std::vector<uint32_t> counts(cellCount, 0u);
  const float invBin = 1.f / float(GridBinCm);
  const uint32_t mask = GridSide - 1u;

  auto visitBins = [&](const SeamSeg& s, auto&& fn) {
    const float loX = std::min(s.ax, s.bx) - SeamPadCm;
    const float hiX = std::max(s.ax, s.bx) + SeamPadCm;
    const float loZ = std::min(s.az, s.bz) - SeamPadCm;
    const float hiZ = std::max(s.az, s.bz) + SeamPadCm;
    const int32_t ix0 = int32_t(std::floor(loX * invBin));
    const int32_t ix1 = int32_t(std::floor(hiX * invBin));
    const int32_t iz0 = int32_t(std::floor(loZ * invBin));
    const int32_t iz1 = int32_t(std::floor(hiZ * invBin));
    // Guard against huge degenerate spans (cap to 32 cells per axis = 128 m)
    if(ix1 - ix0 > 32 || iz1 - iz0 > 32)
      return;
    for(int32_t iz = iz0; iz<=iz1; ++iz) {
      const uint32_t rz = (uint32_t(iz) & mask) * GridSide;
      for(int32_t ix = ix0; ix<=ix1; ++ix)
        fn(rz + (uint32_t(ix) & mask));
      }
    };

  for(const auto& s : segs) {
    visitBins(s, [&](uint32_t bin) {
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
    const uint32_t w6 = uint32_t(s.bucketA) | (uint32_t(s.bucketB) << 16u);
    const uint32_t w7 = (uint32_t(s.matKeyA) & 0x1FFFu) |
                        ((uint32_t(s.matKeyB) & 0x1FFFu) << 13u) |
                        ((uint32_t(s.clsA) & 0x7u) << 26u) |
                        ((uint32_t(s.clsB) & 0x7u) << 29u);
    const uint32_t fax = floatBits(s.ax), fay = floatBits(s.ay), faz = floatBits(s.az);
    const uint32_t fbx = floatBits(s.bx), fby = floatBits(s.by), fbz = floatBits(s.bz);
    visitBins(s, [&](uint32_t bin) {
      if(written[bin]>=counts[bin])
        return;
      const uint32_t at = writeAt[bin] + written[bin] * SeamWords;
      out[at + 0u] = fax;
      out[at + 1u] = fay;
      out[at + 2u] = faz;
      out[at + 3u] = fbx;
      out[at + 4u] = fby;
      out[at + 5u] = fbz;
      out[at + 6u] = w6;
      out[at + 7u] = w7;
      ++written[bin];
      });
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
    const uint32_t w7 = grid[at + 7u];
    const uint16_t matA = uint16_t(w7 & 0x1FFFu);
    const uint16_t matB = uint16_t((w7 >> 13u) & 0x1FFFu);
    const bool matchA = (matA==myMatKey);
    const bool matchB = (matB==myMatKey);
    if(!matchA && !matchB)
      continue;
    const Class otherCls = static_cast<Class>(matchA ? ((w7 >> 29u) & 0x7u) : ((w7 >> 26u) & 0x7u));
    const bool otherWorld = isWorldProjected(otherCls);
    // Asymmetric seam (world-projected <-> mesh-UV): only blend on the mesh-UV side (w=1 at edge -> seamless!).
    if(myWorld && !otherWorld)
      continue;
    if(!otherWorld)
      continue;
    const uint16_t otherMat = matchA ? matB : matA;
    const uint32_t w6 = grid[at + 6u];
    const uint16_t otherBucket = uint16_t(matchA ? (w6 >> 16u) : (w6 & 0xFFFFu));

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
