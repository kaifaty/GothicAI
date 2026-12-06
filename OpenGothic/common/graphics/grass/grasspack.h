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
//   7:    6-segment silky-smooth tapered grass blade (13 verts, 11 tris) — ultra-near (<4.5 m) eliminates polygonal kinks
constexpr uint8_t Flora3DNearLink = 5;
constexpr uint8_t Flora3DFarLink  = 6;
constexpr uint8_t UltraNearLink   = 7;
constexpr uint8_t MaxLinkModes    = 7;

constexpr size_t packTrisPerBlade(uint8_t links) {
  if(links == Flora3DNearLink)
    return 12;
  if(links == Flora3DFarLink)
    return 4;
  if(links == UltraNearLink)
    return 11;
  return size_t(2*links - 1);
  }

constexpr size_t packVertsPerBlade(uint8_t links) {
  if(links == Flora3DNearLink)
    return 18;
  if(links == Flora3DFarLink)
    return 8;
  if(links == UltraNearLink)
    return 13;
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
  if(links == Flora3DNearLink)
    return at;
  at += packIndexCount(Flora3DNearLink, pack);
  if(links == Flora3DFarLink)
    return at;
  at += packIndexCount(Flora3DFarLink, pack);
  return at;
  }

inline std::vector<uint16_t> packIndices(uint32_t pack) {
  static_assert(PackSizes.back()*packVertsPerBlade(Flora3DNearLink)-1 <= std::numeric_limits<uint16_t>::max());
  std::vector<uint16_t> index;
  index.reserve(packIndexOffset(0, pack) + packIndexCount(Flora3DNearLink, pack)
                + packIndexCount(Flora3DFarLink, pack) + packIndexCount(UltraNearLink, pack));
  for(uint8_t s=MaxSegments; s>=1; --s) {
    for(uint32_t copy=0; copy<pack; ++copy) {
      const uint32_t first = copy*(2*s+1);
      for(uint32_t k=0; k+1<s; ++k) {
        const uint32_t v = first+2*k;
        const uint16_t quad[] = {uint16_t(v), uint16_t(v+1), uint16_t(v+2), uint16_t(v+1), uint16_t(v+3), uint16_t(v+2)};
        index.insert(index.end(), std::begin(quad), std::end(quad));
        }
      const uint32_t v = first+2*(s-1);
      const uint16_t tip[] = {uint16_t(v), uint16_t(v+1), uint16_t(v+2)};
      index.insert(index.end(), std::begin(tip), std::end(tip));
      }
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
  for(uint32_t copy=0; copy<pack; ++copy) {
    const uint32_t first = copy*13u;
    for(uint32_t k=0; k<5u; ++k) {
      const uint32_t v = first+2*k;
      const uint16_t quad[] = {uint16_t(v), uint16_t(v+1), uint16_t(v+2), uint16_t(v+1), uint16_t(v+3), uint16_t(v+2)};
      index.insert(index.end(), std::begin(quad), std::end(quad));
      }
    const uint32_t v = first+10u;
    const uint16_t tip[] = {uint16_t(v), uint16_t(v+1), uint16_t(v+2)};
    index.insert(index.end(), std::begin(tip), std::end(tip));
    }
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
