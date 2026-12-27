#pragma once

#include "clusterpages.h"

#include <miniz.h>

#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <vector>

namespace ShootData {

// Offsets are in uint32 words from the start of one asset, including the header.
// The GPU prepends a 32-entry directory. Meshlet IDs have 5 asset, 13 placement
// and 12 local group bits below the two type bits. The last word is a file CRC.
static_assert(std::endian::native==std::endian::little);
constexpr uint32_t Magic          = 0x544F4853u; // SHOT
constexpr uint32_t Version        = 1;
constexpr uint32_t DensityVersion = 2;
constexpr uint32_t SparseVersion  = 3;
constexpr uint32_t PartsVersion   = 4;
constexpr uint32_t SurfaceVersion = 5;
constexpr uint32_t DetailVersion  = 6;
constexpr uint32_t MaskVersion    = 7;
constexpr uint32_t ThinnedVersion = 8; // five solid triangle ranges, no density directory
constexpr uint32_t DetailWords    = 64; // eight 4-bit weights per cell, shared by all residuals
constexpr uint32_t MaskWords      = 3;  // two masks and the first packed profile, relative to the directory
constexpr uint32_t SurfaceWords   = 16+256; // RGBA material ramp and two crown responses per openness byte
constexpr uint32_t WoodWords      = 8;      // 64 four-bit wood fractions
constexpr uint32_t Parts          = 128;
constexpr uint32_t HeaderWords    = 8;
constexpr uint32_t PlacementWords = 28;
// Word 13 retains 8 bits of openness. Tagged placements also carry the
// conservative motion error (12 bits in 1/32 cm) for the skinned crown.
constexpr uint32_t CrownTag       = 0x43500000u;
constexpr uint32_t GroupWords     = 8;
constexpr uint32_t VertexWords    = 6;
constexpr uint32_t MaxPlacements  = 1u<<13;
constexpr uint32_t MaxGroups      = 1u<<12;
constexpr uint32_t Leader         = 0x80000000u;
constexpr uint32_t MaxWords       = (128u<<18)-32u;

inline std::filesystem::path pathFor(std::filesystem::path clod) {
  return clod.replace_extension(".shoots");
  }

inline uint32_t clodCrc(const std::filesystem::path& path) {
  std::ifstream file(path,std::ios::binary);
  std::array<unsigned char,65536> buf;
  mz_ulong crc = 0;
  while(file.read(reinterpret_cast<char*>(buf.data()),buf.size()) || file.gcount()>0)
    crc = mz_crc32(crc,buf.data(),size_t(file.gcount()));
  if(!file.eof() || file.bad())
    throw std::runtime_error("Cannot checksum .clod for shoot templates");
  return uint32_t(crc);
  }

inline uint32_t imageCrc(std::span<const uint32_t> words) {
  return uint32_t(mz_crc32(0,reinterpret_cast<const unsigned char*>(words.data()),words.size_bytes()));
  }

// V2 adds one field pointer per placement and a diagnostic mode word before
// the group table. Templates appear once, in first-use order, after the meshlets.
inline size_t validateFields(std::span<const uint32_t> w, size_t cursor) {
  if(w[w[7]-1]>1)
    throw std::runtime_error("Invalid shoot field mode");
  std::vector<uint32_t> offsets(w[6],0);
  for(uint32_t i=0; i<w[4]; ++i) {
    const auto p = w[5]+i*PlacementWords;
    const auto offset = w[w[7]-1-w[4]+i];
    auto& previous = offsets[w[p+14]];
    if(previous!=0 && previous==offset)
      continue;
    if(previous!=0 || offset!=cursor || cursor+7>=w.size())
      throw std::runtime_error("Invalid shoot field directory");
    previous = offset;
    const bool sparse = w[1]>=SparseVersion;
    const size_t levels = sparse ? 3u : 1u;
    const bool surface = w[1]>=SurfaceVersion;
    if(sparse)
      cursor += levels + (surface ? SurfaceWords : 0);
    for(size_t level=0; level<levels; ++level) {
      if(cursor+7>=w.size() || (sparse && w[offset+level]!=cursor-offset))
        throw std::runtime_error("Invalid shoot field level");
      for(size_t j=0; j<4; ++j)
        if(!std::isfinite(std::bit_cast<float>(w[cursor+j])))
          throw std::runtime_error("Invalid shoot field origin or scale");
      const auto shape = w[cursor+4];
      const auto count = w[cursor+5];
      const bool detail = w[1]>=DetailVersion && level==0;
      if((shape>>30)!=(detail ? 3u : sparse ? 2u : 0u) || std::bit_cast<float>(w[cursor+3])<=0 ||
         count==0 || count>64 || cursor+7+2*count>=w.size())
        throw std::runtime_error("Invalid shoot field header");
      if(level>0) {
        const size_t prev = offset+w[offset+level-1];
        if(!std::equal(w.data()+prev,w.data()+prev+3,w.data()+cursor) ||
           2.f*std::bit_cast<float>(w[prev+3])!=std::bit_cast<float>(w[cursor+3]))
          throw std::runtime_error("Inconsistent shoot field transform");
        }
      cursor += 7;
      size_t cells = 1;
      for(uint32_t shift : {0u,10u,20u}) {
        const auto size = (shape>>shift)&1023u;
        if(level>0 && size!=(((w[offset+w[offset+level-1]+4]>>shift)&1023u)+1u)/2u)
          throw std::runtime_error("Inconsistent shoot field dimensions");
        cells *= sparse ? (size+3u)/4u : size;
        for(uint32_t j=0; j<count; ++j) {
          const auto lo = (w[cursor+2*j]>>shift)&1023u;
          const auto hi = (w[cursor+2*j+1]>>shift)&1023u;
          if(lo>=hi || hi>size)
            throw std::runtime_error("Invalid shoot field region");
          }
        }
      cursor += 2*count;
      if(sparse) {
        if(cursor+cells>=w.size())
          throw std::runtime_error("Truncated shoot brick directory");
        const bool parts = w[1]>=PartsVersion && level==0;
        const size_t block = 16 + (surface ? WoodWords : 0);
        const bool masked = detail && w[1]>=MaskVersion;
        const size_t stride = block + (parts ? Parts-1 : 0) + (masked ? MaskWords : detail ? DetailWords : 0);
        size_t next = cells;
        for(auto entry : w.subspan(cursor,cells)) {
          if(entry==0)
            continue;
          if(entry!=next)
            throw std::runtime_error("Invalid shoot brick offset");
          next += stride;
          }
        if(next==cells)
          throw std::runtime_error("Empty shoot field level");
        if(parts) {
          // Each active brick starts with the full field and a table of
          // residuals. The baker appends changed bricks in descending rank.
          if(next>=w.size()-cursor)
            throw std::runtime_error("Truncated shoot part table");
          const size_t end = next;
          // V7 packs the non-neutral profiles between the complete bricks
          // and the residuals. The shader ranks cells by the two masks.
          if(masked) {
            for(size_t brick=cells; brick<end; brick+=stride) {
              const size_t mask = cursor+brick+stride-MaskWords;
              if(w[mask+2]!=next)
                throw std::runtime_error("Invalid shoot profile offset");
              next += size_t(std::popcount(w[mask])+std::popcount(w[mask+1]));
              }
            if(next>=w.size()-cursor)
              throw std::runtime_error("Truncated shoot profiles");
            }
          for(size_t step=Parts-1; step>0; --step)
            for(size_t brick=cells; brick<end; brick+=stride) {
              const size_t at = cursor+brick+15+step;
              const auto previous = step==Parts-1 ? 0u : w[at+1];
              if(w[at]==previous)
                continue;
              if(w[at]!=next || next+block>=w.size()-cursor)
                throw std::runtime_error("Invalid shoot part offset");
              next += block;
              }
          }
        cursor += next;
        } else {
        cursor += (cells+3)/4;
        }
      if(cursor>=w.size())
        throw std::runtime_error("Truncated shoot field");
      }
    }
  return cursor;
  }

inline void validate(std::span<const uint32_t> w, uint32_t clusters, uint32_t bones) {
  const bool thinned = w.size()>HeaderWords && w[1]==ThinnedVersion;
  const bool density = w.size()>HeaderWords && w[1]>=DensityVersion && w[1]<=MaskVersion;
  if(w.size()<=HeaderWords || w.size()>MaxWords || w[0]!=Magic || (!density && !thinned && w[1]!=Version) ||
     w[3]!=clusters || clusters>w.size()-HeaderWords || bones==0 || bones>ClusterPages::MaxTreeBones ||
     w[4]==0 || w[4]>MaxPlacements || w[5]!=HeaderWords+clusters ||
     w[6]==0 || w[7]!=w[5]+w[4]*PlacementWords+(density ? w[4]+1 : thinned ? 2*w[4] : 0) ||
     uint64_t(w[7])+uint64_t(w[6])*GroupWords>=w.size())
    throw std::runtime_error("Invalid .shoots header");
  const auto placements = w[4];
  const bool crown = (w[w[5]+13]&0xfff00000u)==CrownTag;
  const auto groups = w[6];
  std::vector<uint32_t> references(placements);
  std::bitset<MaxPlacements> leaders;
  for(auto id : w.subspan(HeaderWords,clusters)) {
    if(id==0)
      continue;
    const auto i = (id & ~Leader)-1u;
    if(i>=placements || ((id & Leader)!=0 && leaders[i]))
      throw std::runtime_error("Invalid shoot owner or duplicate leader");
    ++references[i];
    if((id & Leader)!=0)
      leaders.set(i);
    }
  auto value = [&](size_t index) { return std::bit_cast<float>(w[index]); };
  auto checkBox = [&](size_t offset) {
    for(size_t i=0; i<3; ++i)
      if(!std::isfinite(value(offset+i)) || !std::isfinite(value(offset+4+i)) || value(offset+4+i)<0)
        throw std::runtime_error("Invalid shoot box");
    };
  // Fallback lists and meshlet payloads are dense and follow their tables.
  size_t cursor = w[7]+groups*GroupWords;
  for(uint32_t i=0; i<placements; ++i) {
    const auto p = w[5]+i*PlacementWords;
    const auto skin = w[p+12];
    if(!leaders[i] || (skin & 4095u)>=bones || ((skin>>12)&4095u)>=bones || skin==0xFFFFFFFFu ||
       (crown ? (w[p+13]&0xfff00000u)!=CrownTag : w[p+13]>255) ||
       w[p+15]==0 || w[p+15]>MaxGroups || w[p+14]>groups || w[p+15]>groups-w[p+14] ||
       w[p+19]!=references[i] || w[p+19]>1024 || w[p+23]!=cursor || cursor+w[p+19]>=w.size())
      throw std::runtime_error("Invalid shoot placement");
    for(size_t k=0; k<12; ++k)
      if(!std::isfinite(value(p+k)) || (k<4 && !std::isfinite(value(p+24+k))))
        throw std::runtime_error("Invalid shoot transform or bounds");
    if(value(p+27)<=0)
      throw std::runtime_error("Empty shoot bounds");
    if(thinned) {
      // Four increasing, exclusive ends relative to the template. The fifth
      // end is the existing group count. Even the last range needs geometry.
      const auto dir = w[5]+placements*PlacementWords+i*2;
      uint32_t prev = 0;
      for(uint32_t j=0; j<4; ++j) {
        const auto end = (w[dir+j/2]>>(16*(j%2)))&65535u;
        if(end<=prev || end>=w[p+15])
          throw std::runtime_error("Invalid thinned shoot range");
        prev = end;
        }
      }
    checkBox(p+16);
    std::bitset<1024> local;
    for(auto id : w.subspan(cursor,w[p+19])) {
      if(id>=local.size() || local[id])
        throw std::runtime_error("Invalid shoot fallback meshlet");
      local.set(id);
      }
    cursor += w[p+19];
    }
  for(uint32_t i=0; i<groups; ++i) {
    const auto g = w[7]+i*GroupWords;
    const auto nv = w[g+7]&255u, nt = (w[g+7]>>8)&255u;
    const auto rank = w[g+7]>>16;
    if(density && w[1]>=PartsVersion ? (rank==0 || rank>Parts) : rank!=0)
      throw std::runtime_error("Invalid shoot part rank");
    if(nv==0 || nv>ClusterLod::MaxVertices || nt==0 || nt>ClusterLod::MaxTriangles ||
       w[g+3]!=cursor || cursor+VertexWords*nv+nt>=w.size())
      throw std::runtime_error("Invalid shoot meshlet");
    checkBox(g);
    cursor += VertexWords*nv;
    for(auto tri : w.subspan(cursor,nt))
      if((tri&255u)>=nv || ((tri>>8)&255u)>=nv || (tri>>16)>=nv)
        throw std::runtime_error("Invalid shoot triangle");
    cursor += nt;
    }
  if(density)
    cursor = validateFields(w,cursor);
  if(cursor+1!=w.size() || w.back()!=imageCrc(w.first(cursor)))
    throw std::runtime_error("Invalid .shoots checksum");
  }

// Every level of every template is a closed surface wound outwards, so its back faces can be dropped. Vertices are split
// between groups, therefore edges are matched by position: an edge and its opposite cancel out in a sum of hashes.
inline bool isClosed(std::span<const uint32_t> w) {
  if(w[1]!=ThinnedVersion)
    return false;
  const auto mix = [](uint64_t v) {
    v = (v^(v>>30))*0xbf58476d1ce4e5b9ull;
    v = (v^(v>>27))*0x94d049bb133111ebull;
    return v^(v>>31);
    };
  const auto edge = [&](uint64_t a, uint64_t b) { return mix(a+0x9e3779b97f4a7c15ull*b); };
  struct Point { std::array<double,3> pos; uint64_t hash; };
  std::array<Point,ClusterLod::MaxVertices> points;
  std::vector<bool> seen(w[6],false);
  for(uint32_t i=0; i<w[4]; ++i) {
    const auto p = w[5]+i*PlacementWords;
    if(seen[w[p+14]])
      continue;
    seen[w[p+14]] = true;
    const auto dir = w[5]+w[4]*PlacementWords+i*2;
    uint32_t group = 0;
    for(uint32_t level=0; level<5; ++level) {
      const uint32_t end = level<4 ? (w[dir+level/2]>>(16*(level%2)))&65535u : w[p+15];
      uint64_t open   = 0;
      double   volume = 0;
      for(; group<end; ++group) {
        const auto g  = w[7]+(w[p+14]+group)*GroupWords;
        const auto nv = w[g+7]&255u, nt = (w[g+7]>>8)&255u;
        for(uint32_t v=0; v<nv; ++v) {
          auto& point = points[v];
          point.hash = 0;
          for(uint32_t k=0; k<3; ++k) {
            const float x = std::bit_cast<float>(w[w[g+3]+v*VertexWords+k])+0.f; // -0 equals 0
            point.pos[k] = x;
            point.hash   = mix(point.hash+0x9e3779b97f4a7c15ull+std::bit_cast<uint32_t>(x));
            }
          }
        for(const auto tri : w.subspan(w[g+3]+nv*VertexWords,nt)) {
          const auto &a = points[tri&255u], &b = points[(tri>>8)&255u], &c = points[tri>>16];
          open += edge(a.hash,b.hash)-edge(b.hash,a.hash);
          open += edge(b.hash,c.hash)-edge(c.hash,b.hash);
          open += edge(c.hash,a.hash)-edge(a.hash,c.hash);
          volume += a.pos[0]*(b.pos[1]*c.pos[2]-b.pos[2]*c.pos[1]) +
                    a.pos[1]*(b.pos[2]*c.pos[0]-b.pos[0]*c.pos[2]) +
                    a.pos[2]*(b.pos[0]*c.pos[1]-b.pos[1]*c.pos[0]);
          }
        }
      // Clockwise from outside, as the engine's front faces are.
      if(open!=0 || volume>=0)
        return false;
      }
    }
  return true;
  }

inline std::vector<uint32_t> load(const std::filesystem::path& clod, uint32_t clusters, uint32_t bones) {
  const auto path = pathFor(clod);
  if(!std::filesystem::exists(path))
    return {};
  std::ifstream file(path,std::ios::binary|std::ios::ate);
  const std::streamoff bytes = file.tellg();
  if(bytes<=0 || bytes>std::streamoff(MaxWords)*4 || bytes%4!=0)
    throw std::runtime_error("Cannot read .shoots or invalid file size");
  std::vector<uint32_t> words(size_t(bytes)/4);
  if(!file.seekg(0) || !file.read(reinterpret_cast<char*>(words.data()),bytes))
    throw std::runtime_error("Truncated .shoots");
  validate(words,clusters,bones);
  if(words[2]!=clodCrc(clod))
    throw std::runtime_error("Shoot templates do not match .clod");
  return words;
  }

inline void write(const std::filesystem::path& clod, std::vector<uint32_t>& words,
                  uint32_t clusters, uint32_t bones) {
  words.at(2) = clodCrc(clod);
  words.push_back(imageCrc(words));
  validate(words,clusters,bones);
  std::ofstream file(pathFor(clod),std::ios::binary);
  file.write(reinterpret_cast<const char*>(words.data()),std::streamsize(words.size()*4));
  file.close();
  if(!file)
    throw std::runtime_error("Cannot write .shoots");
  }

}
