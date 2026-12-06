#include "resources.h"
#include "contentcensus.h"
#include "fontdata.h"
#include "gamebasecontent.h"
#include "utils/gthfont.h"
#include "utils/string_frm.h"
#include "utils/utf8.h"
#include "utils/utf8path.h"

#include <Tempest/Log>
#include <Tempest/Pixmap>

#include <cctype>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <system_error>

using namespace Tempest;

std::unique_ptr<GthFont> Resources::implLoadUtf8Font(FontType type, float scale) {
  std::error_code ec;
  const auto extra = extraContentDirs();
  for(auto it = extra.rbegin(); it != extra.rend(); ++it) {
    const auto jsonPath = (*it) / "fonts" / "engine_font.json";
    if(!std::filesystem::is_regular_file(jsonPath, ec))
      continue;
    uint32_t height = 0;
    std::string texName;
    std::vector<GthFont::UnicodeGlyph> glyphs;
    std::string err;
    if(!GthFont::readUtf8FontJson(jsonPath, height, texName, glyphs, err)) {
      Log::e("utf8 font: ", err);
      continue;
      }
    const auto texPath = jsonPath.parent_path() / FileUtil::pathFromUtf8(texName);
    if(!std::filesystem::is_regular_file(texPath, ec)) {
      Log::e("utf8 font: missing atlas texture ", FileUtil::pathToUtf8(texPath));
      continue;
      }
    const std::string cacheKey = "@utf8:" + FileUtil::pathToUtf8(texPath);
    const Tempest::Texture2d* texture = nullptr;
    {
      std::lock_guard<std::recursive_mutex> guard(sync);
      if(auto found = texCache.find(cacheKey); found != texCache.end()) {
        texture = found->second.get();
        } else if(dev != nullptr) {
        try {
          Tempest::Pixmap pm(texPath.u16string());
          if(!pm.isEmpty()) {
            auto uploaded = std::make_unique<Tempest::Texture2d>(dev->texture(pm, false));
            texture = uploaded.get();
            texCache[cacheKey] = std::move(uploaded);
            }
          }
        catch(const std::exception& e) {
          Log::e("utf8 font: failed to load texture ", FileUtil::pathToUtf8(texPath), ": ", e.what());
          }
        }
    }
    if(texture == nullptr)
      continue;
    auto ptr = std::make_unique<GthFont>(height, std::move(glyphs), texture, unicodeFontColor(type));
    attachBuiltinFont(*ptr,type,texPath,jsonPath);
    ptr->setScale(scale);
    return ptr;
    }
  return nullptr;
  }

std::unique_ptr<GthFont> Resources::implLoadModFont(std::string_view name, FontType type, float scale) {
  (void)name;
  (void)type;
  (void)scale;
  return nullptr;
  }

GthFont& Resources::implLoadFont(std::string_view name, FontType type, const float scale) {
  if(isHeadless())
    throw std::logic_error("font access in headless simulation");
  std::lock_guard<std::recursive_mutex> g(inst->syncFont);

  auto key   = FontK(std::string(name), type, scale);
  auto it    = gothicFnt.find(key);
  if(it!=gothicFnt.end())
    return *(*it).second;

  if(auto modFont = implLoadModFont(name, type, scale)) {
    GthFont* f = modFont.get();
    gothicFnt[key] = std::move(modFont);
    return *f;
    }

  std::string_view file = name;
  for(size_t i=0; i<name.size();++i) {
    if(name[i]=='.') {
      file = name.substr(0, i);
      break;
      }
    }

  string_frm tex, fnt;
  switch(type) {
    case FontType::Normal:
    case FontType::Disabled:
    case FontType::Yellow:
    case FontType::Red:
      tex = string_frm(file,".tga");
      fnt = string_frm(file,".fnt");
      break;
    case FontType::Hi:
      tex = string_frm(file,"_hi.tga");
      fnt = string_frm(file,"_hi.fnt");
      break;
    }

  auto color = Tempest::Color(1.f);
  switch(type) {
    case FontType::Normal:
    case FontType::Hi:
      color = Tempest::Color(1.f);
      break;
    case FontType::Disabled:
      color = Tempest::Color(1.f,1.f,1.f,0.6f);
      break;
    case FontType::Yellow:
      color = Tempest::Color(1.f,1.f,0.1f,1.f);
      //color = Tempest::Color(0.81f,0.78f,0.01f,1.f);
      break;
    case FontType::Red:
      color = Tempest::Color(1.f,0.f,0.f,1.f);
      break;
    }

  std::string fntKey(fnt.begin(),fnt.end());
  for(auto& c:fntKey)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  const auto entry = baseFonts.files.find(fntKey);
  if(entry == baseFonts.files.end()) {
    if(auto utf8 = implLoadUtf8Font(type, scale)) {
      GthFont* f = utf8.get();
      gothicFnt[key] = std::move(utf8);
      return *f;
      }
    Log::e("failed to open resource: ", fnt);
    if(census) census->missing(fnt,"missing from base index");
    // throw std::runtime_error("failed to open resource: " + std::string{fnt});
    auto ptr   = std::make_unique<GthFont>();
    GthFont* f = ptr.get();
    gothicFnt[key] = std::move(ptr);
    return *f;
    }

  asset::Font data;
  try {
    data = FontData::readFont(baseFonts.dir/entry->second);
    }
  catch(const std::exception& error) {
    if(census) census->missing(fnt,error.what());
    throw;
    }
  const auto* texture = Resources::loadTexture(tex);
  const auto* game = GameBaseContent::inst();
  const auto codepage = game ? game->textEncoding() : GothicText::Codepage::Windows1251;
  auto ptr = std::make_unique<GthFont>(data,codepage,texture,color);
  std::filesystem::path atlas;
  {
    std::lock_guard lock(sync);
    if(const auto source = textureRecords.find(texture); source!=textureRecords.end())
      atlas = source->second.source;
    }
  attachBuiltinFont(*ptr,type,atlas,baseFonts.dir/entry->second);
  GthFont* f = ptr.get();
  f->setScale(scale);
  if(census) census->replaced(fnt,"base/fonts/"+entry->second);
  gothicFnt[key] = std::move(ptr);
  return *f;
  }
