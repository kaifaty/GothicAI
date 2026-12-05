#pragma once

#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "../formats/font.h"

namespace Tempest {
namespace Detail {

inline uint32_t getChar2(const uint8_t* str) {
  uint32_t code_point = str[0];
  code_point = ((code_point << 6) & 0x7ff) + (str[1] & 0x3f);
  return code_point;
  }

inline uint32_t getChar3(const uint8_t* str) {
  uint32_t code_point = str[0];
  code_point = ((code_point << 12) & 0xffff) + ((str[1] << 6) & 0xfff);
  code_point += (str[2]) & 0x3f;
  return code_point;
  }

inline uint32_t getChar4(const uint8_t* str) {
  uint32_t code_point = str[0];
  code_point = ((code_point << 18) & 0x1fffff) + ((str[1] << 12) & 0x3ffff);
  code_point += (str[2] << 6) & 0xfff;
  code_point += str[3] & 0x3f;
  return code_point;
  }

inline uint8_t codepointToUtf8(uint32_t cp, char* dst) {
  if(cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))
    cp = 0xfffd;

  if(cp < 0x80) {
    dst[0] = char(cp);
    return 1;
    }

  if(cp < 0x800) {
    dst[0] = char((cp >> 6) | 128 | 64);
    dst[1] = char(cp & 0x3F) | 128;
    return 2;
    }

  if(cp < 0x10000) {
    dst[0] = char((cp >> 12) | 128 | 64 | 32);
    dst[1] = char((cp >> 6) & 0x3F) | 128;
    dst[2] = char(cp & 0x3F) | 128;
    return 3;
    }

  dst[0] = char((cp >> 18) | 128 | 64 | 32 | 16);
  dst[1] = char((cp >> 12) & 0x3F) | 128;
  dst[2] = char((cp >> 6) & 0x3F) | 128;
  dst[3] = char(cp & 0x3F) | 128;
  return 4;
  }

// A zero length means invalid or incomplete input.
inline size_t utf8ToCodepoint(const uint8_t* str, size_t available, uint32_t& cp) {
  if(available==0)
    return 0;
  const uint8_t lead = str[0];
  if(lead<0x80) {
    cp = lead;
    return 1;
    }
  if(lead<0xc2 || lead>0xf4)
    return 0;
  const size_t size = lead<0xe0 ? 2 : lead<0xf0 ? 3 : 4;
  if(size>available)
    return 0;
  for(size_t i=1;i<size;++i)
    if((str[i]&0xc0)!=0x80)
      return 0;
  cp = size==2 ? getChar2(str) : size==3 ? getChar3(str) : getChar4(str);
  if((size==3 && cp<0x800) || (size==4 && cp<0x10000) ||
     (cp>=0xd800 && cp<=0xdfff) || cp>0x10ffff)
    return 0;
  return size;
  }
}

class Utf8Iterator {
  public:
    Utf8Iterator(std::string_view str):Utf8Iterator(str.data(), str.size()){}
    Utf8Iterator(const char* str):Utf8Iterator(str,str==nullptr ? 0 :  std::strlen(str)){}
    Utf8Iterator(const char* str,size_t len)
      :str(reinterpret_cast<const uint8_t*>(str!=nullptr ? str : "")),beg(this->str),end(this->str+len){}

    char32_t operator*() const { return peek(); }

    char32_t peek() const {
      auto copy = *this;
      return copy.next();
      }

    char32_t next() {
      if(!hasData())
        return 0;
      uint32_t cp = 0;
      const size_t len = Detail::utf8ToCodepoint(str,size_t(end-str),cp);
      str += len==0 ? 1 : len;
      return len==0 ? 0xfffd : cp;
      }

    size_t pos() const { return size_t(str-beg); }
    bool hasData() const { return str<end; }
    void operator ++ () { next(); }

    bool operator == (const Utf8Iterator& other) const {
      return str==other.str &&
             beg==other.beg &&
             end==other.end;
      }

    bool operator != (const Utf8Iterator& other) const {
      return str!=other.str ||
             beg!=other.beg ||
             end!=other.end;
      }

    Utf8Iterator advanceByWord(int& x, int w, const Font& fnt) {
      Utf8Iterator i = *this;
      while(true) {
        auto c=i.peek();
        if(c=='\0' || c=='\n' || c=='\r' || c=='\t' || c=='\v' || c=='\f' || c==' ')
          break;

        auto l=fnt.letterGeometry(c);
        if(x+l.dpos.x+l.size.w>=w)
          break;
        x += l.advance.x;
        i.next();
        }
      return i;
      }

    Utf8Iterator advanceByLine(int& x, int w, const Font& fnt) {
      Utf8Iterator i = *this;
      size_t wordCount=0;
      while(true) {
        Utf8Iterator eow = i.advanceByWord(x,w,fnt);
        ++wordCount;

        if(x>=w && wordCount>1)
          break;
        auto c = eow.peek();
        if(c=='\0' || c=='\n') {
          eow.next();
          return eow;
          }
        auto l=fnt.letterGeometry(c);
        if(x+l.dpos.x+l.size.w>=w && (i!=eow || wordCount>1))
          return eow;
        x += l.advance.x;
        eow.next();
        i = eow;
        }
      return i;
      }

  private:
    const uint8_t* str;
    const uint8_t* beg;
    const uint8_t* end;
  };
}
