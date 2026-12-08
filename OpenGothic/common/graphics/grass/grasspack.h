#pragma once

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <string_view>
#include <vector>

#include "grassdiag.h"
#include "grassparams.h"

namespace Grass {

constexpr std::array<uint32_t, 4> PackSizes = {1, 4, 16, 64};
// Four blades an instance: the same blades at the same places, submitted with a quarter of the instances. On an
// RTX 3080 the pass `Grass` is 0.08-0.14 ms cheaper than with one, 16 and 64 give less
// (reports/engine/2026-11-19-grass-next, the first probe). OPENGOTHIC_GRASS_PACK=1 is the old path.
constexpr uint32_t DefaultPack = 4;

inline uint32_t parsePackSize(std::string_view text) {
  uint32_t size = 0;
  const auto end = text.data()+text.size();
  const auto [next, error] = std::from_chars(text.data(), end, size);
  if(error==std::errc{} && next==end && std::find(PackSizes.begin(), PackSizes.end(), size)!=PackSizes.end())
    return size;
  return 0;
  }

inline uint32_t& packSize() {
  static uint32_t size = [] {
    if(const char* env = std::getenv("OPENGOTHIC_GRASS_PACK")) {
      if(const auto parsed = parsePackSize(env))
        return parsed;
      Tempest::Log::e("Invalid OPENGOTHIC_GRASS_PACK. Expected 1, 4, 16 or 64. Using the default.");
      }
    return DefaultPack;
    }();
  return size;
  }

inline bool setBenchPack(std::string_view text) {
  const auto size = parsePackSize(text);
  if(size==0)
    return false;
  packSize() = size;
  return true;
  }

// Extended link modes stored at the tail of packIndices(pack):
//   1..4: regular tapered strips (2*s + 1 verts, 2*s - 1 tris)
//   5:    3 crossed 2-segment curved 3D cards (18 verts, 12 tris) — near 3D wildflowers/forbs/panicles
//   6:    2 crossed 1-segment curved 3D cards (8 verts,  4 tris)  — mid/far 3D flora LOD
//   7:    6-segment silky-smooth tapered grass blade (13 verts, 11 tris) — ultra-near (<4.5 m)
//   8:    3-blade fanned GPU clump (5-seg hero + 2x 4-seg companions = 29 verts, 23 tris) — near meadow (1.8..5.5 m)
//   9:    2-blade fanned GPU pair  (2x 2-seg blades = 10 verts, 6 tris) — mid-near meadow (5.5..14 m) / forest (2.4..14 m)
//   10:   3-blade ultra-near smooth clump (3x 7-seg blades = 45 verts, 39 tris) — close meadow (0.6..1.8 m)
//   11:   2-blade near smooth pair (2x 6-seg blades = 26 verts, 22 tris) — close forest (0.6..2.4 m)
//   12:   3-blade macro 3D V-trough clump (3x 12-seg V-blades = 111 verts, 138 tris) — macro meadow (<0.6 m sq -> 0..2.6 m)
//   13:   2-blade macro 3D V-trough pair  (2x 12-seg V-blades = 74 verts,  92 tris)  — macro forest (<0.6 m sq -> 0..2.6 m)
//   14:   True 3D volumetric flora mesh LOD0 (high-poly PBR close-up, drawn via dedicated 32-bit IBO, 0 discard)
//   15:   True 3D volumetric flora mesh LOD1 (mid-near PBR mesh, drawn via dedicated 32-bit IBO, 0 discard)
constexpr uint8_t  Flora3DNearLink   = 5;
constexpr uint8_t  Flora3DFarLink    = 6;
constexpr uint8_t  UltraNearLink     = 7;
constexpr uint8_t  Clump3NearLink    = 8;
constexpr uint8_t  Clump2MidLink     = 9;
constexpr uint8_t  Clump3UltraLink   = 10;
constexpr uint8_t  Clump2NearLink    = 11;
constexpr uint8_t  Clump3MacroLink   = 12;
constexpr uint8_t  Clump2MacroLink   = 13;
constexpr uint8_t  FloraMeshLod0Link = 14;
constexpr uint8_t  FloraMeshLod1Link = 15;
constexpr uint8_t  FloraMeshLink     = FloraMeshLod0Link;
constexpr uint8_t  MaxPackLinkModes  = 13; // stored in uint16_t packIndices(pack)
constexpr uint8_t  MaxLinkModes      = 15;

constexpr uint32_t FloraMeshTris     = 216; // built-in procedural fallback triangle budget
constexpr uint32_t FloraMeshVerts    = FloraMeshTris * 3u;

constexpr bool isFloraMeshLink(uint8_t links) {
  return links == FloraMeshLod0Link || links == FloraMeshLod1Link;
  }

constexpr size_t packTrisPerBlade(uint8_t links) {
  if(links == Flora3DNearLink)
    return 12;
  if(links == Flora3DFarLink)
    return 4;
  if(links == UltraNearLink)
    return 11;
  if(links == Clump3NearLink)
    return 23; // 9 (5-seg) + 7 (4-seg) + 7 (4-seg)
  if(links == Clump2MidLink)
    return 6;  // 3 (2-seg) + 3 (2-seg) — 2x density at ~0 extra triangles vs single 3/4-seg blade!
  if(links == Clump3UltraLink)
    return 39; // 13 (7-seg) + 13 (7-seg) + 13 (7-seg)
  if(links == Clump2NearLink)
    return 22; // 11 (6-seg) + 11 (6-seg)
  if(links == Clump3MacroLink)
    return 138; // 46 (12-seg 3D V-trough) x 3 — physical 3D folded V-channel with sub-pixel curve
  if(links == Clump2MacroLink)
    return 92;  // 46 (12-seg 3D V-trough) x 2 — smooth 3D woodland macro tufts
  if(isFloraMeshLink(links))
    return FloraMeshTris;
  return size_t(2*links - 1);
  }

constexpr size_t packVertsPerBlade(uint8_t links) {
  if(links == Flora3DNearLink)
    return 18;
  if(links == Flora3DFarLink)
    return 8;
  if(links == UltraNearLink)
    return 13;
  if(links == Clump3NearLink)
    return 29; // 11 (5-seg) + 9 (4-seg) + 9 (4-seg)
  if(links == Clump2MidLink)
    return 10; // 5 (2-seg) + 5 (2-seg)
  if(links == Clump3UltraLink)
    return 45; // 15 (7-seg) + 15 (7-seg) + 15 (7-seg)
  if(links == Clump2NearLink)
    return 26; // 13 (6-seg) + 13 (6-seg)
  if(links == Clump3MacroLink)
    return 111; // 37 (3*12+1) x 3
  if(links == Clump2MacroLink)
    return 74;  // 37 (3*12+1) x 2
  if(isFloraMeshLink(links))
    return FloraMeshVerts;
  return size_t(2*links + 1);
  }

constexpr size_t packIndexCount(uint8_t links, uint32_t pack) {
  return packTrisPerBlade(links)*3*pack;
  }

constexpr size_t packIndexOffset(uint8_t links, uint32_t pack) {
  if(links <= MaxSegments) {
    size_t at = 0;
    for(uint8_t s=MaxSegments; s>links; --s)
      at += packIndexCount(s, pack);
    return at;
    }
  size_t at = packIndexOffset(0, pack);
  for(uint8_t m = Flora3DNearLink; m < links; ++m)
    at += packIndexCount(m, pack);
  return at;
  }

inline std::vector<uint16_t> packIndices(uint32_t pack) {
  static_assert(PackSizes.back()*packVertsPerBlade(Clump3MacroLink)-1 <= std::numeric_limits<uint16_t>::max());
  std::vector<uint16_t> index;
  index.reserve(packIndexOffset(MaxPackLinkModes, pack) + packIndexCount(MaxPackLinkModes, pack));
  auto appendStrip = [&](uint32_t first, uint32_t segs) {
    for(uint32_t k=0; k+1<segs; ++k) {
      const uint32_t v = first + 2*k;
      const uint16_t quad[] = {uint16_t(v), uint16_t(v+1), uint16_t(v+2), uint16_t(v+1), uint16_t(v+3), uint16_t(v+2)};
      index.insert(index.end(), std::begin(quad), std::end(quad));
      }
    const uint32_t v = first + 2*(segs-1);
    const uint16_t tip[] = {uint16_t(v), uint16_t(v+1), uint16_t(v+2)};
    index.insert(index.end(), std::begin(tip), std::end(tip));
    };
  // 3-vertex-wide physical 3D V-trough blade (left edge, recessed center keel, right edge + 1 tip = 3*s+1 verts, 4*s-2 tris)
  auto appendVStrip = [&](uint32_t first, uint32_t segs) {
    for(uint32_t k=0; k+1<segs; ++k) {
      const uint32_t v = first + 3*k;
      const uint16_t quads[] = {
        uint16_t(v+0), uint16_t(v+1), uint16_t(v+3), uint16_t(v+1), uint16_t(v+4), uint16_t(v+3),
        uint16_t(v+1), uint16_t(v+2), uint16_t(v+4), uint16_t(v+2), uint16_t(v+5), uint16_t(v+4),
        };
      index.insert(index.end(), std::begin(quads), std::end(quads));
      }
    const uint32_t v = first + 3*(segs-1);
    const uint32_t tip = v + 3;
    const uint16_t tips[] = {uint16_t(v+0), uint16_t(v+1), uint16_t(tip), uint16_t(v+1), uint16_t(v+2), uint16_t(tip)};
    index.insert(index.end(), std::begin(tips), std::end(tips));
    };
  for(uint8_t s=MaxSegments; s>=1; --s) {
    for(uint32_t copy=0; copy<pack; ++copy)
      appendStrip(copy*(2*s+1), s);
    }
  // Mode 5 (Flora3DNearLink): 3 crossed curved 2-segment cards per plant (6 verts, 4 tris each -> 18 verts, 12 tris)
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t base = copy*18u;
    for(uint32_t card=0; card<3u; ++card) {
      const uint32_t c0 = base + card*6u;
      for(uint32_t seg=0; seg<2u; ++seg) {
        const uint32_t v = c0 + seg*2u;
        const uint16_t quad[] = {uint16_t(v), uint16_t(v+1), uint16_t(v+2), uint16_t(v+1), uint16_t(v+3), uint16_t(v+2)};
        index.insert(index.end(), std::begin(quad), std::end(quad));
        }
      }
    }
  // Mode 6 (Flora3DFarLink): 2 crossed curved 1-segment cards per plant (4 verts, 2 tris each -> 8 verts, 4 tris)
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t base = copy*8u;
    for(uint32_t card=0; card<2u; ++card) {
      const uint32_t v = base + card*4u;
      const uint16_t quad[] = {uint16_t(v), uint16_t(v+1), uint16_t(v+2), uint16_t(v+1), uint16_t(v+3), uint16_t(v+2)};
      index.insert(index.end(), std::begin(quad), std::end(quad));
      }
    }
  // Mode 7 (UltraNearLink): 6-segment silky-smooth tapered grass blade (13 verts, 11 tris) for <4.5 m close-up
  for(uint32_t copy=0; copy<pack; ++copy)
    appendStrip(copy*13u, 6u);
  // Mode 8 (Clump3NearLink): 3-blade GPU clump (5-seg hero + two 4-seg companions = 29 verts, 23 tris)
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t base = copy*29u;
    appendStrip(base,       5u);
    appendStrip(base + 11u, 4u);
    appendStrip(base + 20u, 4u);
    }
  // Mode 9 (Clump2MidLink): 2-blade GPU pair (two 2-seg blades = 10 verts, 6 tris)
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t base = copy*10u;
    appendStrip(base,      2u);
    appendStrip(base + 5u, 2u);
    }
  // Mode 10 (Clump3UltraLink): 3-blade ultra-near smooth clump (three 7-seg blades = 45 verts, 39 tris)
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t base = copy*45u;
    appendStrip(base,       7u);
    appendStrip(base + 15u, 7u);
    appendStrip(base + 30u, 7u);
    }
  // Mode 11 (Clump2NearLink): 2-blade near smooth pair (two 6-seg blades = 26 verts, 22 tris)
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t base = copy*26u;
    appendStrip(base,       6u);
    appendStrip(base + 13u, 6u);
    }
  // Mode 12 (Clump3MacroLink): 3-blade macro 3D V-trough clump (three 12-seg V-blades = 111 verts, 138 tris)
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t base = copy*111u;
    appendVStrip(base,       12u);
    appendVStrip(base + 37u, 12u);
    appendVStrip(base + 74u, 12u);
    }
  // Mode 13 (Clump2MacroLink): 2-blade macro 3D V-trough pair (two 12-seg V-blades = 74 verts, 92 tris)
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t base = copy*74u;
    appendVStrip(base,       12u);
    appendVStrip(base + 37u, 12u);
    }
  return index;
  }

// Sequential 32-bit index buffer for vertex-pulled 3D PBR flora meshes (LOD0/LOD1 can reach 6k+ tris per plant).
inline std::vector<uint32_t> floraMeshIboIndices(uint32_t maxVertsPerPlant, uint32_t pack) {
  const size_t total = size_t(maxVertsPerPlant) * size_t(pack);
  std::vector<uint32_t> index(total);
  for(size_t i = 0; i < total; ++i)
    index[i] = uint32_t(i);
  return index;
  }

// One draw has at most 16 spans (grass.vert). Merge adjacent ranges before rounding each span to a pack.
class PackSpans final {
  public:
    PackSpans(std::vector<uint32_t>& table, uint32_t pack)
      :table(table), pack(pack), stride(pack==1 ? 2 : 3) {
      reset();
      }

    void reset() {
      offset = table.size();
      before = length = bladeEnd = 0;
      at = offset;
      }

    void add(uint32_t first, uint32_t count) {
      if(length==0 || first!=bladeEnd) {
        before = instanceEnd();
        length = 0;
        at = table.size();
        table.resize(at+stride);
        table[at+1] = first-before*pack;
        }
      length += count;
      bladeEnd = first+count;
      table[at] = instanceEnd();
      if(pack!=1)
        table[at+2] = bladeEnd;
      }

    uint32_t finish() {
      constexpr size_t MaxSpans = size_t(CellSquares*CellSquares);
      table.resize(offset+stride*MaxSpans, std::numeric_limits<uint32_t>::max());
      return instanceEnd();
      }

  private:
    uint32_t instanceEnd() const { return before+(pack==1 ? length : (length+pack-1)/pack); }

    std::vector<uint32_t>& table;
    const uint32_t pack;
    const size_t stride;
    size_t offset = 0;
    size_t at = 0;
    uint32_t before = 0;
    uint32_t length = 0;
    uint32_t bladeEnd = 0;
  };

}
