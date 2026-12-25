#include "frontfont.h"

#include "utils/fileutil.h"
#include "utils/utf8.h"
#include "utils/utf8path.h"

#include <Tempest/File>
#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <stdexcept>

#include "menufontdata.h" // generated: Kurale, or nothing

using namespace Tempest;

namespace {

constexpr float Measure = 1024; // the size the widths are taken at: small letters have whole pixels only

std::vector<uint8_t> read(const std::filesystem::path& file) {
  std::ifstream in(file,std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(in),{});
  }

struct Metrics {
  float em = 0, ascent = 0, descent = 0;
  };

// `head` and `hhea` of a TrueType file
Metrics metricsOf(std::span<const uint8_t> ttf) {
  auto u16 = [&](size_t at) -> uint32_t {
    if(at+2>ttf.size())
      throw std::runtime_error("the font is cut");
    return uint32_t(ttf[at])<<8 | ttf[at+1];
    };
  auto u32 = [&](size_t at) { return u16(at)<<16 | u16(at+2); };
  Metrics ret;
  const uint32_t tables = u16(4);
  for(uint32_t i=0; i<tables; ++i) {
    const size_t   rec = 12+i*16;
    const uint32_t tag = u32(rec), at = u32(rec+8);
    if(tag==0x68656164) // head
      ret.em = float(u16(at+18));
    if(tag==0x68686561) { // hhea
      ret.ascent  = float(int16_t(u16(at+4)));
      ret.descent = -float(int16_t(u16(at+6)));
      }
    }
  if(ret.em<=0 || ret.ascent+ret.descent<=0)
    throw std::runtime_error("the font has no metrics");
  return ret;
  }

}

FrontFont::FrontFont(const std::vector<uint8_t>& ttf) {
  const auto m = metricsOf(ttf);
  ascent  = m.ascent/m.em;
  descent = m.descent/m.em;
  const FontElement one(ttf.data(),ttf.size());
  face = Font(one,one,one,one);
  }

const FrontFont* FrontFont::get() {
  static const std::unique_ptr<const FrontFont> font = [] {
    std::unique_ptr<const FrontFont> ret;
    auto use = [&](const std::string& name, const std::vector<uint8_t>& ttf) {
      if(ret!=nullptr || ttf.empty())
        return;
      try {
        ret.reset(new FrontFont(ttf));
        Log::i("menu font: ",name);
        }
      catch(const std::exception& e) {
        Log::e("menu font: ",name,": ",e.what());
        }
      };
    if(const auto own = FileUtil::envPath("OPENGOTHIC_MENU_FONT"); !own.empty())
      use(FileUtil::pathToUtf8(own),read(own));
    use("Kurale",std::vector<uint8_t>(MenuFontData::ttf,MenuFontData::ttf+MenuFontData::size));
    if(const auto windows = FileUtil::envPath("SystemRoot"); !windows.empty()) {
      use("Palatino Linotype, Kurale is not there",read(windows/"Fonts"/"pala.ttf"));
      use("Georgia, Kurale is not there",          read(windows/"Fonts"/"georgia.ttf"));
      }
    return ret;
    }();
  return font.get();
  }

float FrontFont::advance(const Style& st, uint32_t ch) const {
  auto big = face;
  big.setPixelSize(Measure);
  // the engine sizes a font by its full height, a page by the em
  return float(big.letterGeometry(char32_t(ch)).advance.x)/Measure*(ascent+descent)*st.size+st.spacing;
  }

int FrontFont::width(const Style& st, std::string_view text) const {
  float w = 0;
  for(size_t i=0; i<text.size();)
    w += advance(st,GothicText::next(text,i));
  return int(std::ceil(w));
  }

void FrontFont::draw(Painter& p, const Style& st, int x, int y, int h, std::string_view text, const Color& c) const {
  auto fnt = face;
  fnt.setPixelSize((ascent+descent)*st.size);
  p.setFont(fnt);
  p.setBrush(Brush(c));
  const int base = int(std::lround(float(y)+(float(h)-(ascent+descent)*st.size)*0.5f+ascent*st.size));
  float at = float(x);
  for(size_t i=0; i<text.size();) {
    const size_t   from = i;
    const uint32_t ch   = GothicText::next(text,i);
    p.drawText(int(std::lround(at)),base,text.substr(from,i-from));
    at += advance(st,ch);
    }
  }

std::string FrontFont::elide(const Style& st, std::string_view text, int maxWidth) const {
  if(width(st,text)<=maxWidth)
    return std::string(text);
  std::string ret(text);
  while(!ret.empty() && width(st,ret+"…")>maxWidth)
    ret.resize(GothicText::prevGrapheme(ret,ret.size()));
  return ret+"…";
  }
