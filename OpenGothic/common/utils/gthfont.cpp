#include "gthfont.h"
#include "utf8.h"
#include "utf8path.h"

#include <Tempest/Size>
#include <Tempest/Pixmap>
#include <rapidjson/document.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <utility>

using namespace Tempest;

namespace {
std::vector<GthFont::UnicodeGlyph> gothicGlyphs(const asset::Font& font, GothicText::Codepage codepage) {
  std::vector<GthFont::UnicodeGlyph> glyphs;
  for(size_t slot=0; slot<std::min<size_t>(font.glyphs.size(),256); ++slot) {
    // Some slots in Gothic's FNT have zero advance and no ink (including Ё in the stock Russian font).
    const auto cp = GothicText::codepoint(codepage,uint8_t(slot));
    if(cp!=0xfffd && font.glyphs[slot].width>0)
      glyphs.push_back({cp,font.glyphs[slot]});
    }
  return glyphs;
  }

int ttfGlyphAdvance(const Tempest::Font& f, uint32_t cp) {
  if(cp=='\r')
    return 0;
  const auto& lg = f.letterGeometry(char32_t(cp));
  if(lg.advance.x>0 || !lg.size.isEmpty() || cp=='\n' || cp=='\t')
    return lg.advance.x;
  const auto& rep = f.letterGeometry(char32_t(0xFFFD));
  if(rep.advance.x>0 || !rep.size.isEmpty())
    return rep.advance.x;
  const auto& qm = f.letterGeometry(char32_t('?'));
  if(qm.advance.x>0 || !qm.size.isEmpty())
    return qm.advance.x;
  return 0;
  }
}

GthFont::GthFont() = default;

GthFont::GthFont(const asset::Font& data, GothicText::Codepage codepage, const Texture2d* texture, const Color& cl)
  :GthFont(data.height,gothicGlyphs(data,codepage),texture,cl) {
  }

GthFont::GthFont(uint32_t h, std::vector<UnicodeGlyph> glyphs, const Texture2d* texture, const Color& cl)
  :color(cl) {
  std::sort(glyphs.begin(),glyphs.end(),[](const UnicodeGlyph& a,const UnicodeGlyph& b) {
    return a.codepoint<b.codepoint;
    });
  primary = std::make_shared<Atlas>(Atlas{std::max(1u,h),std::move(glyphs),texture});
  setScale(1.f);
  }

GthFont::GthFont(Tempest::Font font, float basePixelSize, const Color& cl)
  :color(cl) {
  if(!font.isEmpty()) {
    ttf         = std::make_shared<const Tempest::Font>(std::move(font));
    ttfBaseSize = std::max(1.f,basePixelSize);
    ttfScaled   = *ttf;
    setScale(1.f);
    }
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
    error = "failed to open UTF-8 font json: " + FileUtil::pathToUtf8(file);
    return false;
    }
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  return parseUtf8FontJson(text,FileUtil::pathToUtf8(file),outHeight,outTextureName,outGlyphs,error);
  }

bool GthFont::parseUtf8FontJson(std::string_view text, const std::string& source,
                                uint32_t& outHeight, std::string& outTextureName,
                                std::vector<UnicodeGlyph>& outGlyphs, std::string& error) {
  outGlyphs.clear();
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(), text.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "invalid UTF-8 font json: " + source;
    return false;
    }
  if(!doc.HasMember("format") || !doc["format"].IsInt() || doc["format"].GetInt() != 1) {
    error = "unsupported UTF-8 font format in " + source;
    return false;
    }
  if(!doc.HasMember("height") || !doc["height"].IsUint() || doc["height"].GetUint() == 0) {
    error = "missing positive height in " + source;
    return false;
    }
  if(!doc.HasMember("texture") || !doc["texture"].IsString() || doc["texture"].GetStringLength() == 0) {
    error = "missing texture field in " + source;
    return false;
    }
  if(!doc.HasMember("glyphs") || !doc["glyphs"].IsObject()) {
    error = "missing glyphs map in " + source;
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
    error = "empty glyphs table in " + source;
    return false;
    }
  std::sort(outGlyphs.begin(),outGlyphs.end(),[](const UnicodeGlyph& a,const UnicodeGlyph& b) {
    return a.codepoint<b.codepoint;
    });
  return true;
  }

const asset::FontGlyph* GthFont::Atlas::find(uint32_t cp) const {
  const auto it = std::lower_bound(glyphs.begin(),glyphs.end(),cp,[](const UnicodeGlyph& g,uint32_t key) {
    return g.codepoint<key;
    });
  return it!=glyphs.end() && it->codepoint==cp ? &it->glyph : nullptr;
  }

GthFont::Ink GthFont::measureInk(const Pixmap& pixels) const {
  const auto* reference = primary ? primary->find('E') : nullptr;
  if(!reference || pixels.isEmpty())
    return {};
  // FNT stores a full cell and an advance, without an ascent or a baseline. Read the visible E
  // from the selected image so Gothic's 10/20 px, book, highlighted and replacement faces all align.
  const Pixmap rgba(pixels,TextureFormat::RGBA8);
  const auto* data = static_cast<const uint8_t*>(rgba.data());
  const auto coord = [](float u,uint32_t size) {
    return uint32_t(std::lround(std::clamp(u,0.f,1.f)*float(size)));
    };
  const auto x0 = coord(reference->uv[0].x,rgba.w()), x1 = coord(reference->uv[1].x,rgba.w());
  const auto y0 = coord(reference->uv[0].y,rgba.h()), y1 = coord(reference->uv[1].y,rgba.h());
  uint32_t top = y1, bottom = y0;
  asset::Vec3 rgb;
  uint32_t count = 0;
  for(uint32_t y=y0; y<y1; ++y)
    for(uint32_t x=x0; x<x1; ++x) {
      const auto* pixel = data+(size_t(y)*rgba.w()+x)*4;
      if(pixel[3]<128)
        continue;
      top = std::min(top,y);
      bottom = std::max(bottom,y+1);
      if(pixel[3]>=240 && std::max({pixel[0],pixel[1],pixel[2]})>=96) {
        rgb.x += pixel[0];
        rgb.y += pixel[1];
        rgb.z += pixel[2];
        ++count;
        }
      }
  if(top>=bottom)
    return {};
  const float cell = float(y1-y0);
  return {float(top-y0)/cell,float(bottom-y0)/cell,count>0 ? rgb*(1.f/(255.f*float(count))) : asset::Vec3{1.f}};
  }

void GthFont::setFallback(const GthFont& font, const Color& tint, Ink ownInk, Ink otherInk) {
  if(!primary || !font.primary || primary==font.primary)
    return;
  fallback = font.primary;
  fallbackColor = tint;
  fallbackWidth = float(primary->height)/float(fallback->height);
  fallbackHeight = 1.f;
  fallbackTop = 0.f;
  const auto* ownE = primary->find('E');
  const auto* otherE = fallback->find('E');
  if(ownE && otherE && otherE->width && ownInk.bottom>ownInk.top && otherInk.bottom>otherInk.top) {
    fallbackWidth = float(ownE->width)/float(otherE->width);
    fallbackHeight = (ownInk.bottom-ownInk.top)/(otherInk.bottom-otherInk.top);
    fallbackTop = ownInk.bottom-otherInk.bottom*fallbackHeight;
    fallbackColor = Color(ownInk.rgb.x*color.r(),ownInk.rgb.y*color.g(),ownInk.rgb.z*color.b(),color.a());
    }
  }

GthFont::Glyph GthFont::glyph(uint32_t cp) const {
  const Atlas* atlas = primary.get();
  auto* metrics = atlas ? atlas->find(cp) : nullptr;
  if(!metrics && fallback) {
    atlas   = fallback.get();
    metrics = atlas->find(cp);
    }
  if(!metrics && atlas) {
    metrics = atlas->find(0xFFFD);
    if(!metrics)
      metrics = atlas->find('?');
    }
  if(!metrics)
    return {nullptr,nullptr,int(10*scale)};
  const float relativeScale = atlas==primary.get() ? scale : scale*fallbackWidth;
  return {atlas,metrics,int(float(metrics->width)*relativeScale)};
  }

int GthFont::pixelSize() const {
  return height;
  }

Tempest::Font::Metrics GthFont::metrics() const {
  if(ttf)
    return ttfScaled.metrics();
  if(primary)
    return {height,0};
  return {};
  }

void GthFont::setScale(float s) {
  scale = s;
  if(ttf) {
    const float px = std::max(1.f,ttfBaseSize*scale);
    ttfScaled = *ttf;
    ttfScaled.setPixelSize(px);
    height = int(px);
    return;
    }
  height = primary ? int(std::max(1.f,float(primary->height)*scale)) : 0;
  }

std::string GthFont::elideText(std::string_view text, int maxWidth) const {
  if(maxWidth<=0)
    return {};
  if(textSize(text).w<=maxWidth)
    return std::string(text);
  const std::string_view dots = "...";
  int width = lineWidth(dots);
  if(width>maxWidth)
    return std::string(size_t(maxWidth/lineWidth(".")),'.');
  size_t end = 0;
  while(end<text.size()) {
    const size_t next = GothicText::nextGrapheme(text,end);
    width += lineWidth(text.substr(end,next-end));
    if(width>maxWidth)
      break;
    end = next;
    }
  return std::string(text.substr(0,end)).append(dots);
  }

// Both measurement and painting use the advance of the atlas that actually supplies each glyph.
int GthFont::lineWidth(std::string_view text, Painter* p, int x, int y) const {
  if(ttf) {
    int width = 0;
    const auto trimmed = text.substr(0,text.find('\0'));
    for(size_t i=0; i<trimmed.size();) {
      const uint32_t cp = GothicText::next(trimmed,i);
      width += ttfGlyphAdvance(ttfScaled,cp);
      }
    if(p!=nullptr && !trimmed.empty()) {
      const auto m = ttfScaled.metrics();
      const int baseline = y+(m.ascent>0 ? m.ascent : height);
      p->drawText(x,baseline,trimmed);
      }
    return width;
    }
  int width = 0;
  const Atlas* bound = nullptr;
  for(size_t i=0; i<text.size() && text[i]!='\0';) {
    const auto g = glyph(GothicText::next(text,i));
    if(p && g.atlas && g.atlas->texture) {
      const auto* tex = g.atlas->texture;
      if(bound!=g.atlas) {
        p->setBrush(Brush(*tex,g.atlas==primary.get() ? color : fallbackColor));
        bound = g.atlas;
        }
      const auto& uv = g.metrics->uv;
      const float tw = float(tex->w()), th = float(tex->h());
      const bool extra = g.atlas==fallback.get();
      const int top = extra ? int(std::lround(fallbackTop*float(height))) : 0;
      const int h = extra ? int(std::lround(fallbackHeight*float(height))) : height;
      p->drawRect(x+width,y+top,g.advance,h,tw*uv[0].x,th*uv[0].y,tw*uv[1].x,th*uv[1].y);
      }
    width += g.advance;
    }
  return width;
  }

size_t GthFont::lineEnd(std::string_view text, int maxWidth) const {
  size_t pos = 0;
  int width = 0;
  while(pos<text.size() && text[pos]!='\n') {
    const size_t beforeWord = pos;
    while(pos<text.size() && text[pos]==' ')
      ++pos;
    while(pos<text.size() && text[pos]!=' ' && text[pos]!='\n')
      ++pos;
    width += lineWidth(text.substr(beforeWord,pos-beforeWord));
    if(beforeWord>0 && width>maxWidth)
      return beforeWord;
    }
  return pos;
  }

Size GthFont::processText(Painter* p, int x, int y, int width, int maxHeight, std::string_view text,
                          AlignFlag align, int firstLine) const {
  Size size;
  text = text.substr(0,text.find('\0'));
  while(!text.empty()) {
    const auto end = lineEnd(text,width);
    const auto line = text.substr(0,end);
    text.remove_prefix(end);
    if(!text.empty() && text.front()=='\n')
      text.remove_prefix(1);
    const auto next = text.find_first_not_of(' ');
    text.remove_prefix(next==text.npos ? text.size() : next);
    if(firstLine>0) {
      --firstLine;
      continue;
      }
    if(maxHeight>0 && size.h+height>maxHeight)
      break;
    const int advance = lineWidth(line);
    if(p) {
      int left = x;
      if(align & AlignHCenter)
        left += (width-advance)/2;
      if(align & AlignRight)
        left = x+width-advance;
      lineWidth(line,p,left,y+size.h-height);
      }
    size.w = std::max(size.w,advance);
    size.h += height;
    }
  return size;
  }

void GthFont::drawText(Painter& p, int x, int y, int w, int h, std::string_view text, AlignFlag align, int firstLine) const {
  if((!primary && !ttf) || text.empty())
    return;
  const auto brush = p.brush();
  if(ttf) {
    const auto savedFont = p.font();
    p.setBrush(Brush(color));
    p.setFont(ttfScaled);
    processText(&p,x,y,w,h,text,align,firstLine);
    p.setFont(savedFont);
    p.setBrush(brush);
    return;
    }
  processText(&p,x,y,w,h,text,align,firstLine);
  p.setBrush(brush);
  }

void GthFont::drawText(Painter& p, int x, int y, std::string_view text) const {
  if((!primary && !ttf) || text.empty())
    return;
  const auto brush = p.brush();
  if(ttf) {
    const auto savedFont = p.font();
    p.setBrush(Brush(color));
    p.setFont(ttfScaled);
    if(text.find('\n')==text.npos)
      lineWidth(text,&p,x,y-height);
    else
      processText(&p,x,y,std::numeric_limits<int>::max(),0,text,NoAlign,0);
    p.setFont(savedFont);
    p.setBrush(brush);
    return;
    }
  if(text.find('\n')==text.npos)
    lineWidth(text,&p,x,y-height);
  else
    processText(&p,x,y,std::numeric_limits<int>::max(),0,text,NoAlign,0);
  p.setBrush(brush);
  }

Size GthFont::textSize(std::string_view text) const {
  if(text.empty())
    return Size();
  text = text.substr(0,text.find('\0'));
  Size size{0,height};
  for(;;) {
    const auto end = text.find('\n');
    size.w = std::max(size.w,lineWidth(text.substr(0,end)));
    if(end==text.npos)
      return size;
    text.remove_prefix(end+1);
    const auto next = text.find_first_not_of(' ');
    text.remove_prefix(next==text.npos ? text.size() : next);
    size.h += height;
    }
  }

Size GthFont::textSize(const char* b, const char* e) const {
  return textSize(std::string_view(b,size_t(e-b)));
  }

Size GthFont::textSize(const uint8_t* b, const uint8_t* e) const {
  return textSize(std::string_view(reinterpret_cast<const char*>(b),size_t(e-b)));
  }

Size GthFont::textSize(int w, std::string_view text) const {
  return (primary || ttf) ? processText(nullptr,0,0,w,0,text,NoAlign,0) : Size();
  }

int32_t GthFont::lineCount(int w, std::string_view text) const {
  return height>0 ? textSize(w,text).h/height : 0;
  }
