#pragma once

#include "ascii.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace GothicText {
namespace Detail {

constexpr uint32_t invalidScalar = 0x110000;

// Advance at least one byte on malformed input. Callers that require lossless input use valid().
inline uint32_t decode(std::string_view text, size_t& offset) {
  if(offset>=text.size())
    return invalidScalar;
  const auto lead = uint8_t(text[offset++]);
  if(lead<0x80)
    return lead;
  if(lead<0xc2 || lead>0xf4)
    return invalidScalar;
  const size_t tail = lead<0xe0 ? 1u : (lead<0xf0 ? 2u : 3u);
  if(tail>text.size()-offset)
    return invalidScalar;
  uint32_t cp = lead & (0x7fu >> (tail+1u));
  for(size_t i=0; i<tail; ++i) {
    const auto b = uint8_t(text[offset+i]);
    if((b & 0xc0u)!=0x80u)
      return invalidScalar;
    cp = (cp<<6) | (b & 0x3fu);
    }
  if((tail==2 && cp<0x800) || (tail==3 && cp<0x10000) ||
     (cp>=0xd800 && cp<=0xdfff) || cp>0x10ffff)
    return invalidScalar;
  offset += tail;
  return cp;
  }

}

// Offsets are byte offsets; count() returns Unicode scalar values, as in Python len(str).
inline uint32_t next(std::string_view text, size_t& offset) {
  const auto cp = Detail::decode(text,offset);
  return cp==Detail::invalidScalar ? 0xfffdu : cp;
  }

inline bool valid(std::string_view text) {
  for(size_t i=0; i<text.size();)
    if(Detail::decode(text,i)==Detail::invalidScalar)
      return false;
  return true;
  }

inline size_t count(std::string_view text) {
  size_t characters = 0;
  for(size_t i=0; i<text.size(); ++characters)
    next(text,i);
  return characters;
  }

inline void append(std::string& out, uint32_t cp) {
  if(cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))
    cp = 0xfffd;
  if(cp<0x80) {
    out.push_back(char(cp));
    return;
    }
  if(cp<0x800)
    out.push_back(char(0xc0 | (cp>>6)));
  else {
    if(cp<0x10000)
      out.push_back(char(0xe0 | (cp>>12)));
    else {
      out.push_back(char(0xf0 | (cp>>18)));
      out.push_back(char(0x80 | ((cp>>12) & 0x3f)));
      }
    out.push_back(char(0x80 | ((cp>>6) & 0x3f)));
    }
  out.push_back(char(0x80 | (cp & 0x3f)));
  }

// Includes the four information separators that Python str.split() considers whitespace.
inline bool isSpace(uint32_t cp) {
  return cp==0x20 || (cp>=9 && cp<=13) || (cp>=0x1c && cp<=0x1f) ||
         cp==0x85 || cp==0xa0 || cp==0x1680 || (cp>=0x2000 && cp<=0x200a) ||
         cp==0x2028 || cp==0x2029 || cp==0x202f || cp==0x205f || cp==0x3000;
  }

inline uint32_t windows1251Codepoint(uint8_t byte) {
  constexpr uint16_t symbols[] = {
    0x0402,0x0403,0x201a,0x0453,0x201e,0x2026,0x2020,0x2021,
    0x20ac,0x2030,0x0409,0x2039,0x040a,0x040c,0x040b,0x040f,
    0x0452,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,
    0xfffd,0x2122,0x0459,0x203a,0x045a,0x045c,0x045b,0x045f,
    0x00a0,0x040e,0x045e,0x0408,0x00a4,0x0490,0x00a6,0x00a7,
    0x0401,0x00a9,0x0404,0x00ab,0x00ac,0x00ad,0x00ae,0x0407,
    0x00b0,0x00b1,0x0406,0x0456,0x0491,0x00b5,0x00b6,0x00b7,
    0x0451,0x2116,0x0454,0x00bb,0x0458,0x0405,0x0455,0x0457,
    };
  if(byte<0x80)
    return byte;
  if(byte>=0xc0)
    return 0x0410u+(byte-0xc0u);
  return symbols[byte-0x80u];
  }

inline std::string fromWindows1251(std::string_view bytes, bool replaceUndefined=false) {
  std::string text;
  text.reserve(bytes.size());
  for(char ch:bytes) {
    const auto cp = windows1251Codepoint(uint8_t(ch));
    if(cp==0xfffd && !replaceUndefined)
      throw std::invalid_argument("undefined Windows-1251 byte 0x98");
    append(text,cp);
    }
  return text;
  }

namespace Detail {

enum class Break : uint8_t { Other, CR, LF, Control, L, V, T, LV, LVT, Extend, ZWJ, SpacingMark, Prepend, Regional_Indicator };
enum class Indic : uint8_t { none, consonant, extend, linker };
struct Properties {
  Break gcb = Break::Other;
  Indic indic = Indic::none;
  bool pictographic = false;
  };
struct Range { uint32_t first, last; uint8_t value; };
#include "graphemeproperties.inc"

inline Properties properties(uint32_t cp) {
  if(cp>=0x20 && cp<0x7f)
    return {};
  if(cp>=0xac00 && cp<=0xd7a3)
    return {(cp-0xac00)%28==0 ? Break::LV : Break::LVT, Indic::none, false};
  auto end = std::end(propertyRanges);
  auto it = std::lower_bound(std::begin(propertyRanges),end,cp,
                             [](const Range& range, uint32_t c){ return range.last<c; });
  return it!=end && cp>=it->first ? propertyValues[it->value] : Properties{};
  }

inline bool control(Break b) { return b==Break::CR || b==Break::LF || b==Break::Control; }

struct Cluster {
  Properties previous;
  bool oddRegional = false;
  bool pictographExtend = false, pictographZwj = false;
  bool indicBase = false, indicLinker = false;

  void consume(Properties p) {
    oddRegional = p.gcb==Break::Regional_Indicator && !oddRegional;
    pictographZwj = pictographExtend && p.gcb==Break::ZWJ;
    pictographExtend = p.pictographic || (pictographExtend && p.gcb==Break::Extend);
    if(p.indic==Indic::consonant) {
      indicBase = true;
      indicLinker = false;
      } else if(p.indic==Indic::linker)
      indicLinker = indicBase;
    else if(p.indic!=Indic::extend) {
      indicBase = false;
      indicLinker = false;
      }
    previous = p;
    }

  // Extended grapheme cluster rules GB3 through GB13, in precedence order.
  bool joins(Properties p) const {
    auto a = previous.gcb, b = p.gcb;
    if(a==Break::CR && b==Break::LF)
      return true;
    if(control(a) || control(b))
      return false;
    if(a==Break::L && (b==Break::L || b==Break::V || b==Break::LV || b==Break::LVT))
      return true;
    if((a==Break::LV || a==Break::V) && (b==Break::V || b==Break::T))
      return true;
    if((a==Break::LVT || a==Break::T) && b==Break::T)
      return true;
    return b==Break::Extend || b==Break::ZWJ || b==Break::SpacingMark || a==Break::Prepend ||
           (indicLinker && p.indic==Indic::consonant) || (pictographZwj && p.pictographic) ||
           (oddRegional && b==Break::Regional_Indicator);
    }
  };
}

// Start at a cluster boundary. Return the byte offset of the following boundary.
inline size_t nextGrapheme(std::string_view text, size_t offset) {
  if(offset>=text.size())
    return text.size();
  Detail::Cluster cluster{};
  cluster.consume(Detail::properties(next(text,offset)));
  while(offset<text.size()) {
    auto after = offset;
    const auto p = Detail::properties(next(text,after));
    if(!cluster.joins(p))
      break;
    cluster.consume(p);
    offset = after;
    }
  return offset;
  }

inline size_t prevGrapheme(std::string_view text, size_t offset) {
  const auto limit = std::min(offset,text.size());
  size_t previous = 0;
  for(size_t i=0; i<limit; i=nextGrapheme(text,i))
    previous = i;
  return previous;
  }

// Gothic's command and symbol names fold only ASCII. Completion returns whole UTF-8 characters.
inline std::string_view commonIdentifierPrefix(std::string_view name, std::string_view other) {
  const size_t limit = std::min(name.size(),other.size());
  size_t length = 0;
  while(length<limit && asciiLower(name[length])==asciiLower(other[length]))
    ++length;
  while(length>0 && length<name.size() && (uint8_t(name[length])&0xc0)==0x80)
    --length;
  return name.substr(0,length);
  }

}
