#include "gthfont.h"

#include <Tempest/Size>
#include <rapidjson/document.h>

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <utility>

using namespace Tempest;

namespace {

const uint8_t* decodeUtf8(const uint8_t* ptr, const uint8_t* end, uint32_t& cp) noexcept {
  if(ptr >= end) {
    cp = 0;
    return end;
    }
  const uint8_t b0 = *ptr++;
  if(b0 < 0x80u) {
    cp = b0;
    return ptr;
    }
  if((b0 & 0xE0u) == 0xC0u && ptr < end && (ptr[0] & 0xC0u) == 0x80u) {
    const uint32_t v = ((uint32_t(b0 & 0x1Fu) << 6) | uint32_t(ptr[0] & 0x3Fu));
    if(v >= 0x80u) {
      cp = v;
      return ptr + 1;
      }
    }
  if((b0 & 0xF0u) == 0xE0u && ptr + 1 < end &&
     (ptr[0] & 0xC0u) == 0x80u && (ptr[1] & 0xC0u) == 0x80u) {
    const uint32_t v = ((uint32_t(b0 & 0x0Fu) << 12) |
                        (uint32_t(ptr[0] & 0x3Fu) << 6) |
                        uint32_t(ptr[1] & 0x3Fu));
    if(v >= 0x800u && !(v >= 0xD800u && v <= 0xDFFFu)) {
      cp = v;
      return ptr + 2;
      }
    }
  if((b0 & 0xF8u) == 0xF0u && ptr + 2 < end &&
     (ptr[0] & 0xC0u) == 0x80u && (ptr[1] & 0xC0u) == 0x80u && (ptr[2] & 0xC0u) == 0x80u) {
    const uint32_t v = ((uint32_t(b0 & 0x07u) << 18) |
                        (uint32_t(ptr[0] & 0x3Fu) << 12) |
                        (uint32_t(ptr[1] & 0x3Fu) << 6) |
                        uint32_t(ptr[2] & 0x3Fu));
    if(v >= 0x10000u && v <= 0x10FFFFu) {
      cp = v;
      return ptr + 3;
      }
    }
  cp = 0xFFFDu;
  return ptr;
  }

} // namespace

GthFont::GthFont():pfnt(new asset::Font{"", 16, {}}) {
  setScale(1);
  }

GthFont::GthFont(asset::Font data, const Texture2d* texture, const Color &cl)
  :pfnt(std::make_shared<asset::Font>(std::move(data))), tex(texture), color(cl) {
  setScale(1);
  }

GthFont::GthFont(uint32_t height, std::vector<UnicodeGlyph> unicodeGlyphs,
                 const Texture2d* texture, const Color& cl)
  :pfnt(std::make_shared<asset::Font>(asset::Font{"", std::max<uint32_t>(1, height), {}})),
   tex(texture), color(cl) {
  std::sort(unicodeGlyphs.begin(), unicodeGlyphs.end(),
            [](const UnicodeGlyph& a, const UnicodeGlyph& b) { return a.codepoint < b.codepoint; });
  unicode = std::make_shared<std::vector<UnicodeGlyph>>(std::move(unicodeGlyphs));
  setScale(1);
  }

bool GthFont::readUtf8FontJson(const std::filesystem::path& file,
                               uint32_t& outHeight,
                               std::string& outTextureName,
                               std::vector<UnicodeGlyph>& outGlyphs,
                               std::string& error) {
  outHeight = 0;
  outTextureName.clear();
  outGlyphs.clear();

  std::ifstream in(file, std::ios::binary);
  if(!in) {
    error = "failed to open UTF-8 font json: " + file.string();
    return false;
    }
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(), text.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "invalid UTF-8 font json: " + file.string();
    return false;
    }
  if(!doc.HasMember("format") || !doc["format"].IsInt() || doc["format"].GetInt() != 1) {
    error = "unsupported UTF-8 font format in " + file.string();
    return false;
    }
  if(!doc.HasMember("height") || !doc["height"].IsUint() || doc["height"].GetUint() == 0) {
    error = "missing positive height in " + file.string();
    return false;
    }
  if(!doc.HasMember("texture") || !doc["texture"].IsString() || doc["texture"].GetStringLength() == 0) {
    error = "missing texture field in " + file.string();
    return false;
    }
  if(!doc.HasMember("glyphs") || !doc["glyphs"].IsObject()) {
    error = "missing glyphs map in " + file.string();
    return false;
    }

  outHeight = doc["height"].GetUint();
  outTextureName.assign(doc["texture"].GetString(), doc["texture"].GetStringLength());

  const auto& glyphsObj = doc["glyphs"];
  outGlyphs.reserve(glyphsObj.MemberCount());
  for(auto it = glyphsObj.MemberBegin(); it != glyphsObj.MemberEnd(); ++it) {
    if(!it->value.IsObject())
      continue;
    uint32_t cp = 0;
    const char* keyBegin = it->name.GetString();
    const char* keyEnd   = keyBegin + it->name.GetStringLength();
    const auto res = std::from_chars(keyBegin, keyEnd, cp);
    if(res.ec != std::errc{} || res.ptr != keyEnd)
      continue;
    const auto& g = it->value;
    if(!g.HasMember("w") || !g["w"].IsUint() ||
       !g.HasMember("u0") || !g["u0"].IsNumber() ||
       !g.HasMember("v0") || !g["v0"].IsNumber() ||
       !g.HasMember("u1") || !g["u1"].IsNumber() ||
       !g.HasMember("v1") || !g["v1"].IsNumber())
      continue;
    UnicodeGlyph entry;
    entry.codepoint = cp;
    entry.glyph.width = uint8_t(std::min<uint32_t>(255u, g["w"].GetUint()));
    entry.glyph.uv[0] = asset::Vec2{float(g["u0"].GetDouble()), float(g["v0"].GetDouble())};
    entry.glyph.uv[1] = asset::Vec2{float(g["u1"].GetDouble()), float(g["v1"].GetDouble())};
    outGlyphs.push_back(entry);
    }

  if(outGlyphs.empty()) {
    error = "empty glyphs table in " + file.string();
    return false;
    }
  std::sort(outGlyphs.begin(), outGlyphs.end(),
            [](const UnicodeGlyph& a, const UnicodeGlyph& b) { return a.codepoint < b.codepoint; });
  return true;
  }

const asset::FontGlyph* GthFont::findUnicodeGlyph(uint32_t cp) const noexcept {
  if(unicode == nullptr || unicode->empty())
    return nullptr;
  auto findExact = [&](uint32_t target) -> const asset::FontGlyph* {
    auto it = std::lower_bound(unicode->begin(), unicode->end(), target,
                               [](const UnicodeGlyph& entry, uint32_t v) { return entry.codepoint < v; });
    if(it != unicode->end() && it->codepoint == target)
      return &it->glyph;
    return nullptr;
    };
  if(const auto* g = findExact(cp))
    return g;
  if(cp != '?') {
    if(const auto* q = findExact('?'))
      return q;
    }
  if(cp != ' ') {
    if(const auto* sp = findExact(' '))
      return sp;
    }
  return &unicode->front().glyph;
  }

int GthFont::pixelSize() const {
  return int(fntHeight);
  }

void GthFont::setScale(float s) {
  scale     = s;
  fntHeight = uint32_t(std::max(float(pfnt->height)*scale, 1.f)); // avoid division by zero
  }

void GthFont::drawText(Painter &p, int bx, int by, int bw, int bh,
                       std::string_view txt, Tempest::AlignFlag align, int firstLine) const {
  if(tex==nullptr || txt.empty())
    return;

  auto b = p.brush();
  p.setBrush(Brush(*tex,color));
  processText(&p,bx,by,bw,bh,txt,align,firstLine);
  p.setBrush(b);
  }

Size GthFont::processText(Painter* p, int bx, int by, int bw, int bh,
                          std::string_view txtView, AlignFlag align, int firstLine) const {
  const uint8_t* txt = reinterpret_cast<const uint8_t*>(txtView.data());
  const uint8_t* end = txt + txtView.size();
  const auto&    fnt = *pfnt;
  const bool     utf8 = isUnicode();

  int   h  = pixelSize();
  int   x  = bx, y=by-h;
  float tw = tex!=nullptr ? float(tex->w()) : 1.f;
  float th = tex!=nullptr ? float(tex->h()) : 1.f;

  int   lwidth = 0;

  Size ret = {0,0};
  while(txt < end && *txt != '\0') {
    auto t    = getLine(txt,end,bw,lwidth);
    auto sz   = textSize(txt,t);
    auto next = t;

    if(next < end && *next=='\n')
      ++next;
    while(next < end && *next==' ')
      ++next; // lead spaces of next line

    if(firstLine>0) {
      txt = next;
      --firstLine;
      continue;
      }
    if(ret.h+sz.h>bh && bh>0) {
      break;
      }

    ret.w  = std::max(ret.w,sz.w);
    ret.h += sz.h;

    if(align!=NoAlign && align!=AlignLeft) {
      int x1 = x;
      if(align & AlignHCenter)
        x1 = x + (bw-sz.w)/2;
      if(align & AlignRight)
        x1 = x + (bw-sz.w);
      x = x1;
      }

    if(utf8) {
      for(auto i=txt; i<t; ) {
        uint32_t cp = 0;
        i = decodeUtf8(i, t, cp);
        const auto* g = findUnicodeGlyph(cp);
        if(g==nullptr)
          continue;
        int w = int(g->width * scale);
        if(p!=nullptr && tex!=nullptr) {
          p->drawRect(x,y, w,h,
                      tw*g->uv[0].x,th*g->uv[0].y, tw*g->uv[1].x,th*g->uv[1].y);
          }
        x += w;
        }
      } else {
      for(auto i=txt; i!=t; ++i) {
        uint8_t id  = *i;
        if(id >= fnt.glyphs.size()) {
          x += int(10 * scale);
          continue;
          }
        auto&   uv1 = fnt.glyphs[id].uv[0];
        auto&   uv2 = fnt.glyphs[id].uv[1];
        int     w   = int(fnt.glyphs[id].width * scale);

        if(p!=nullptr && tex!=nullptr) {
          p->drawRect(x,y, w,h,
                      tw*uv1.x,th*uv1.y, tw*uv2.x,th*uv2.y);
          }
        x += w;
        }
      }

    txt = next;
    x   = bx;
    y  += sz.h;
    }

  return ret;
  }

void GthFont::drawText(Tempest::Painter &p, int bx, int by, std::string_view txtChar) const {
  if(tex==nullptr || txtChar.empty())
    return;

  const uint8_t* txt = reinterpret_cast<const uint8_t*>(txtChar.data());
  const uint8_t* end = txt + txtChar.size();
  const auto&    fnt = *pfnt;

  auto b = p.brush();
  p.setBrush(Brush(*tex,color));

  int   h  = pixelSize();
  int   x  = bx, y=by-h;
  float tw = float(tex->w());
  float th = float(tex->h());

  if(isUnicode()) {
    for(const uint8_t* it = txt; it < end && *it != '\0'; ) {
      uint32_t cp = 0;
      it = decodeUtf8(it, end, cp);
      const auto* g = findUnicodeGlyph(cp);
      if(g==nullptr)
        continue;
      int w = int(g->width * scale);
      p.drawRect(x,y, w,h,
                 tw*g->uv[0].x,th*g->uv[0].y, tw*g->uv[1].x,th*g->uv[1].y);
      x += w;
      }
    } else {
    for(const uint8_t* it = txt; it < end && *it != '\0'; ++it) {
      uint8_t id  = *it;
      if(id >= fnt.glyphs.size()) {
        x += int(10 * scale);
        continue;
        }
      auto&   uv1 = fnt.glyphs[id].uv[0];
      auto&   uv2 = fnt.glyphs[id].uv[1];
      int     w   = int(fnt.glyphs[id].width * scale);

      p.drawRect(x,y, w,h,
                 tw*uv1.x,th*uv1.y, tw*uv2.x,th*uv2.y);
      x += w;
      }
    }
  p.setBrush(b);
  }

Size GthFont::textSize(std::string_view txt) const {
  if(txt.empty())
    return Size();
  return textSize(txt.data(),txt.data()+txt.size());
  }

Size GthFont::textSize(const char* cb, const char* ce) const {
  const uint8_t* b = reinterpret_cast<const uint8_t*>(cb);
  const uint8_t* e = reinterpret_cast<const uint8_t*>(ce);
  return textSize(b,e);
  }

Size GthFont::textSize(const uint8_t* b, const uint8_t* e) const {
  const auto& fnt = *pfnt;

  int h  = pixelSize();
  int x  = 0, y = h;
  int totalW = 0;

  if(isUnicode()) {
    for(const uint8_t* it = b; it < e && *it != '\0'; ) {
      if(*it == '\n') {
        totalW = std::max(totalW, x);
        ++it;
        while(it < e && *it == ' ')
          ++it;
        y += h;
        x  = 0;
        continue;
        }
      uint32_t cp = 0;
      it = decodeUtf8(it, e, cp);
      if(const auto* g = findUnicodeGlyph(cp))
        x += int(g->width * scale);
      else
        x += int(10 * scale);
      }
    totalW = std::max(totalW, x);
    return Size(totalW, y);
    }

  for(size_t i=0;;) {
    if(b+i==e) {
      totalW = std::max(totalW,x);
      break;
      }
    uint8_t id = b[i];
    if(id=='\n') {
      totalW = std::max(totalW,x);
      ++i;
      while(b+i!=e && b[i]==' ')
        ++i;
      y+=h;
      x=0;
      }
    else if(id>=fnt.glyphs.size()) {
      x += 10;
      ++i;
      }
    else {
      int w = int(fnt.glyphs[id].width * scale);
      x += w;
      ++i;
      }
    }

  return Size(totalW,y);
  }

Size GthFont::textSize(int bw, std::string_view txt) const {
  if((tex==nullptr && !isUnicode()) || txt.empty())
    return Size();
  return processText(nullptr,0,0,bw,0,txt,NoAlign,0);
  }

int32_t GthFont::lineCount(int bw, std::string_view txt) const {
  if((tex==nullptr && !isUnicode()) || txt.empty())
    return 0;
  auto ret = processText(nullptr,0,0,bw,0,txt,NoAlign,0);
  return ret.h/pixelSize();
  }

const uint8_t* GthFont::getLine(const uint8_t *txt, const uint8_t* end, int bw, int& width) const {
  width = 0;
  int x = 0;
  int wwidth = 0, wspace = 0;

  // always draw at least one word
  txt = getWord(txt,end,wwidth,wspace);
  x += wwidth+wspace;

  while(txt < end && *txt!='\0' && *txt!='\n') {
    auto t = getWord(txt,end,wwidth,wspace);
    x += wwidth+wspace;
    if(x>bw)
      return txt;
    width = x;
    txt   = t;
    }

  return txt;
  }

const uint8_t* GthFont::getWord(const uint8_t *txt, const uint8_t* end, int& width, int& space) const {
  width = 0;
  space = 0;

  const auto& fnt = *pfnt;
  const bool utf8 = isUnicode();
  while(txt < end) {
    uint8_t id = *txt;
    if(id=='\0' || id=='\n')
      return txt;
    if(id!=' ')
      break;
    if(utf8) {
      if(const auto* g = findUnicodeGlyph(' '))
        space += int(g->width * scale);
      } else if(id < fnt.glyphs.size()) {
      space += int(fnt.glyphs[id].width * scale);
      }
    ++txt;
    }

  while(txt < end) {
    uint8_t id = *txt;
    if(id=='\0' || id=='\n' || id==' ')
      return txt;

    if(utf8) {
      uint32_t cp = 0;
      txt = decodeUtf8(txt, end, cp);
      if(const auto* g = findUnicodeGlyph(cp))
        width += int(g->width * scale);
      else
        width += int(10 * scale);
      } else {
      if(id < fnt.glyphs.size())
        width += int(fnt.glyphs[id].width * scale);
      else
        width += 10;
      ++txt;
      }
    }
  return txt;
  }

bool GthFont::isSpace(uint8_t ch) {
  return ch==' ' || ch=='\n';
  }
