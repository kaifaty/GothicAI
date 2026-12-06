#include "textcodec.h"

#include "utf8_helper.h"

#include <stdexcept>

using namespace Tempest;

std::string TextCodec::toUtf8(std::u16string_view inS) {
  std::string out;
  out.reserve(inS.size());
  for(size_t i=0;i<inS.size();++i) {
    uint32_t cp = inS[i];
    if(cp>=0xd800 && cp<=0xdbff && i+1<inS.size() && inS[i+1]>=0xdc00 && inS[i+1]<=0xdfff)
      cp = 0x10000 + ((cp-0xd800)<<10) + uint32_t(inS[++i]-0xdc00);
    char bytes[4];
    const auto n = Detail::codepointToUtf8(cp,bytes);
    out.append(bytes,n);
    }
  return out;
  }

std::string TextCodec::toUtf8(const char16_t *s) {
  return toUtf8(std::u16string_view(s));
  }

void TextCodec::toUtf8(const uint32_t codePoint, char (&ret)[5]) {
  size_t sz = Detail::codepointToUtf8(codePoint,ret);
  ret[sz] = '\0';
  }

std::u16string TextCodec::toUtf16(std::string_view inS) {
  std::u16string out;
  out.reserve(inS.size());
  const auto* bytes = reinterpret_cast<const uint8_t*>(inS.data());
  for(size_t i=0;i<inS.size();) {
    uint32_t cp = 0;
    const size_t len = Detail::utf8ToCodepoint(bytes+i,inS.size()-i,cp);
    if(len==0)
      throw std::range_error("invalid UTF-8");
    i += len;
    if(cp>=0x10000) {
      cp -= 0x10000;
      out.push_back(char16_t(0xd800+(cp>>10)));
      cp = 0xdc00+(cp&0x3ff);
      }
    out.push_back(char16_t(cp));
    }
  return out;
  }

std::u16string TextCodec::toUtf16(const char *s) {
  return toUtf16(std::string_view(s));
  }
