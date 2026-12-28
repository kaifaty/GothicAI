#include "resources.h"
#include "contentcensus.h"
#include "fontdata.h"
#include "gamebasecontent.h"
#include "utils/fileext.h"
#include "utils/gthfont.h"
#include "utils/string_frm.h"
#include "utils/utf8.h"
#include "utils/utf8path.h"

#include <Tempest/Log>
#include <Tempest/Pixmap>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

using namespace Tempest;

namespace {

Tempest::Color fontColorForType(Resources::FontType type) {
  switch(type) {
    case Resources::FontType::Normal:
    case Resources::FontType::Hi:
      return Tempest::Color(1.f);
    case Resources::FontType::Disabled:
      return Tempest::Color(1.f, 1.f, 1.f, 0.6f);
    case Resources::FontType::Yellow:
      return Tempest::Color(1.f, 1.f, 0.1f, 1.f);
    case Resources::FontType::Red:
      return Tempest::Color(1.f, 0.f, 0.f, 1.f);
    }
  return Tempest::Color(1.f);
  }

float defaultTtfPixelSize(Resources::FontType type) {
  return type == Resources::FontType::Hi ? 22.f : 18.f;
  }

bool isSafeRelativeFontPath(std::string_view raw, std::filesystem::path& outRel) {
  outRel.clear();
  if(raw.empty() || raw.find('\0') != std::string_view::npos)
    return false;
  std::string norm(raw);
  std::replace(norm.begin(), norm.end(), '\\', '/');
  while(norm.size() >= 2 && norm[0] == '.' && norm[1] == '/')
    norm.erase(0, 2);
  if(norm.empty() || norm == "." || norm.front() == '/' || norm.back() == '/')
    return false;
  if(norm.size() >= 2 && std::isalpha(static_cast<unsigned char>(norm[0])) && norm[1] == ':')
    return false;
  const auto p = FileUtil::pathFromUtf8(norm);
  if(p.is_absolute() || p.has_root_name() || p.has_root_directory())
    return false;
  for(const auto& part : p) {
    if(part == ".." || part == ".")
      return false;
    }
  outRel = p;
  return true;
  }

bool isContainedInRoot(const std::filesystem::path& candidate,
                       const std::filesystem::path& rootCanon) {
  std::error_code ec;
  const auto candCanon = std::filesystem::weakly_canonical(candidate, ec);
  if(ec || candCanon.empty())
    return false;
  const auto rel = candCanon.lexically_relative(rootCanon);
  if(rel.empty() || rel.is_absolute())
    return false;
  for(const auto& part : rel) {
    if(part == "..")
      return false;
    }
  return true;
  }

bool hasValidSfntMagic(const std::filesystem::path& fontPath) {
  std::error_code ec;
  const auto fsz = std::filesystem::file_size(fontPath, ec);
  if(ec || fsz < 12)
    return false;
  std::ifstream in(fontPath, std::ios::binary);
  if(!in)
    return false;
  std::array<uint8_t, 4> hdr{};
  if(!in.read(reinterpret_cast<char*>(hdr.data()), 4))
    return false;
  const bool sfnt1 = (hdr[0] == 0x00 && hdr[1] == 0x01 && hdr[2] == 0x00 && hdr[3] == 0x00);
  const bool otto  = (hdr[0] == 'O' && hdr[1] == 'T' && hdr[2] == 'T' && hdr[3] == 'O');
  const bool trueM = (hdr[0] == 't' && hdr[1] == 'r' && hdr[2] == 'u' && hdr[3] == 'e');
  const bool typ1  = (hdr[0] == 't' && hdr[1] == 'y' && hdr[2] == 'p' && hdr[3] == '1');
  const bool ttcf  = (hdr[0] == 't' && hdr[1] == 't' && hdr[2] == 'c' && hdr[3] == 'f');
  return sfnt1 || otto || trueM || typ1 || ttcf;
  }

std::filesystem::path findInDirCaseInsensitive(const std::filesystem::path& dir,
                                               const std::filesystem::path& rel) {
  std::error_code ec;
  if(!std::filesystem::is_directory(dir, ec) || ec)
    return {};
  auto rootCanon = std::filesystem::weakly_canonical(dir, ec);
  if(ec || rootCanon.empty())
    rootCanon = dir.lexically_normal();

  const auto exact = dir / rel;
  if(std::filesystem::is_regular_file(exact, ec) && !ec && isContainedInRoot(exact, rootCanon))
    return exact;

  auto cur = dir;
  std::vector<std::filesystem::path> segments;
  for(const auto& seg : rel)
    segments.push_back(seg);
  for(size_t i = 0; i < segments.size(); ++i) {
    const bool last = (i + 1 == segments.size());
    auto next = cur / segments[i];
    const bool direct = last ? std::filesystem::is_regular_file(next, ec)
                             : std::filesystem::is_directory(next, ec);
    if(direct && !ec && isContainedInRoot(next, rootCanon)) {
      cur = std::move(next);
      continue;
      }
    const std::string want = Resources::toUpperAscii(FileUtil::pathToUtf8(segments[i]));
    std::vector<std::filesystem::path> matches;
    for(const auto& entry : std::filesystem::directory_iterator(cur, ec)) {
      if(ec)
        break;
      std::error_code typeEc;
      const bool okType = last ? entry.is_regular_file(typeEc) : entry.is_directory(typeEc);
      if(!okType || typeEc)
        continue;
      if(Resources::toUpperAscii(FileUtil::pathToUtf8(entry.path().filename())) == want)
        matches.push_back(entry.path());
      }
    if(ec || matches.empty())
      return {};
    std::sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) {
      return FileUtil::pathToUtf8(a.filename()) < FileUtil::pathToUtf8(b.filename());
      });
    cur = std::move(matches.front());
    if(!isContainedInRoot(cur, rootCanon))
      return {};
    }
  return std::filesystem::is_regular_file(cur, ec) && !ec && isContainedInRoot(cur, rootCanon)
             ? cur
             : std::filesystem::path{};
  }

std::filesystem::path resolveFontFileInLayerOrStack(const std::filesystem::path& fontsDir,
                                                    std::string_view rawPath) {
  std::filesystem::path rel;
  if(!isSafeRelativeFontPath(rawPath, rel))
    return {};
  if(auto inLayer = findInDirCaseInsensitive(fontsDir, rel); !inLayer.empty())
    return inLayer;
  return Resources::resolveContentFile("fonts", rawPath);
  }

struct ModFontEntry {
  std::string    file;
  std::string    texture;
  float          pixelSize = 0.f;
  bool           hasColor  = false;
  Tempest::Color color{1.f};
  };

bool parseFontColor(const rapidjson::Value& val, Tempest::Color& outColor) {
  if(!val.IsArray() || (val.Size() != 3 && val.Size() != 4))
    return false;
  float c[4] = {1.f, 1.f, 1.f, 1.f};
  for(rapidjson::SizeType i = 0; i < val.Size(); ++i) {
    if(!val[i].IsNumber())
      return false;
    const double d = val[i].GetDouble();
    if(!std::isfinite(d))
      return false;
    c[i] = float(std::clamp(d, 0.0, 1.0));
    }
  outColor = Tempest::Color(c[0], c[1], c[2], c[3]);
  return true;
  }

bool parseModFontEntry(const rapidjson::Value& val, ModFontEntry& out) {
  out = {};
  if(val.IsString()) {
    out.file.assign(val.GetString(), val.GetStringLength());
    return !out.file.empty();
    }
  if(!val.IsObject())
    return false;
  for(const char* key : {"file", "ttf", "otf", "json", "fnt", "path"}) {
    if(val.HasMember(key) && val[key].IsString() && val[key].GetStringLength() > 0) {
      out.file.assign(val[key].GetString(), val[key].GetStringLength());
      break;
      }
    }
  if(out.file.empty())
    return false;
  for(const char* key : {"texture", "atlas"}) {
    if(val.HasMember(key) && val[key].IsString() && val[key].GetStringLength() > 0) {
      out.texture.assign(val[key].GetString(), val[key].GetStringLength());
      break;
      }
    }
  for(const char* key : {"size", "pixelSize", "height"}) {
    if(val.HasMember(key) && val[key].IsNumber()) {
      const double px = val[key].GetDouble();
      if(std::isfinite(px) && px > 0.0 && px <= 512.0)
        out.pixelSize = float(px);
      break;
      }
    }
  if(val.HasMember("color"))
    out.hasColor = parseFontColor(val["color"], out.color);
  return true;
  }

} // namespace

std::unique_ptr<GthFont> Resources::implLoadUtf8Font(FontType type, float scale) {
  std::error_code ec;
  const auto baseContent = !isStandaloneMode() ? baseContentRoot() : std::filesystem::path();
  const auto baseCanon   = baseContent.empty() ? std::filesystem::path()
                                               : std::filesystem::weakly_canonical(baseContent, ec);
  const auto baseLex     = baseContent.lexically_normal();
  const auto dirs = contentDirs();
  for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    if(!baseContent.empty()) {
      std::error_code cmpEc;
      const auto canon = std::filesystem::weakly_canonical(*it, cmpEc);
      if((!baseCanon.empty() && !cmpEc && canon == baseCanon) || it->lexically_normal() == baseLex)
        continue;
      }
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
    const auto texPath = resolveFontFileInLayerOrStack(jsonPath.parent_path(), texName);
    if(texPath.empty() || !std::filesystem::is_regular_file(texPath, ec)) {
      Log::e("utf8 font: missing atlas texture ", texName);
      continue;
      }
    const Tempest::Texture2d* texture = nullptr;
    if(dev != nullptr) {
      const std::string cacheKey = "@utf8:" + FileUtil::pathToUtf8(texPath);
      std::lock_guard<std::recursive_mutex> guard(sync);
      if(auto found = texCache.find(cacheKey); found != texCache.end()) {
        texture = found->second.get();
        } else {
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
      if(texture == nullptr)
        continue;
      }
    auto ptr = std::make_unique<GthFont>(height, std::move(glyphs), texture, unicodeFontColor(type));
    if(dev != nullptr)
      attachBuiltinFont(*ptr, type, texPath, jsonPath);
    ptr->setScale(scale);
    return ptr;
    }
  return nullptr;
  }

std::unique_ptr<GthFont> Resources::implLoadModFont(std::string_view name, FontType type, float scale) {
  if(name.empty())
    return nullptr;

  std::string_view firstDotStem = name;
  for(size_t i = 0; i < name.size(); ++i) {
    if(name[i] == '.') {
      firstDotStem = name.substr(0, i);
      break;
      }
    }
  std::string_view lastDotStem = name;
  if(const size_t dot = name.find_last_of('.'); dot != std::string_view::npos && dot > 0)
    lastDotStem = name.substr(0, dot);

  const std::string rawUpper       = toUpperAscii(name);
  const std::string firstStemUpper = toUpperAscii(firstDotStem);
  const std::string lastStemUpper  = toUpperAscii(lastDotStem);
  const std::string typedStem      = firstStemUpper + (type == FontType::Hi ? "_HI" : "");

  auto loadTextureFromPath = [this](const std::filesystem::path& texPath) -> const Tempest::Texture2d* {
    if(dev == nullptr || texPath.empty())
      return nullptr;
    const std::string cacheKey = "@modfont:" + FileUtil::pathToUtf8(texPath);
    std::lock_guard<std::recursive_mutex> guard(sync);
    if(auto found = texCache.find(cacheKey); found != texCache.end())
      return found->second.get();
    try {
      Tempest::Pixmap pm(texPath.u16string());
      if(!pm.isEmpty()) {
        auto uploaded = std::make_unique<Tempest::Texture2d>(dev->texture(pm, false));
        const auto* ptr = uploaded.get();
        texCache[cacheKey] = std::move(uploaded);
        return ptr;
        }
      }
    catch(const std::exception& e) {
      Log::e("mod font: failed to load texture ", FileUtil::pathToUtf8(texPath), ": ", e.what());
      }
    return nullptr;
    };

  auto loadModFontFile = [&](const std::filesystem::path& fontPath,
                             const std::filesystem::path& fontsDir,
                             const ModFontEntry& meta) -> std::unique_ptr<GthFont> {
    std::error_code ec;
    if(fontPath.empty() || !std::filesystem::is_regular_file(fontPath, ec) || ec)
      return nullptr;

    const std::string fontUtf8 = FileUtil::pathToUtf8(fontPath);
    const Tempest::Color color = meta.hasColor ? meta.color : fontColorForType(type);

    if(FileExt::hasExt(fontUtf8, "TTF") || FileExt::hasExt(fontUtf8, "OTF")) {
      if(!hasValidSfntMagic(fontPath)) {
        Log::e("mod font: invalid or truncated TTF/OTF \"", fontUtf8, "\"");
        return nullptr;
        }
      try {
        Tempest::Font ttfFont(std::u16string_view(fontPath.u16string()));
        if(ttfFont.isEmpty())
          return nullptr;
        const float basePx = meta.pixelSize > 0.f ? meta.pixelSize : defaultTtfPixelSize(type);
        auto ptr = std::make_unique<GthFont>(std::move(ttfFont), basePx, color);
        ptr->setScale(scale);
        if(census)
          census->replaced(name, FileUtil::pathToUtf8(fontPath.generic_string()));
        return ptr;
        }
      catch(const std::exception& e) {
        Log::e("mod font: unable to load TTF/OTF \"", fontUtf8, "\": ", e.what());
        return nullptr;
        }
      }

    const bool isFntJson = fontUtf8.size() > 9 &&
                           toUpperAscii(fontUtf8.substr(fontUtf8.size() - 9)) == ".FNT.JSON";
    if(isFntJson) {
      try {
        std::string atlasName;
        asset::Font data = FontData::readFont(fontPath, &atlasName);
        const std::string& texRef = !meta.texture.empty() ? meta.texture : atlasName;
        const Tempest::Texture2d* texture = nullptr;
        std::filesystem::path texPath;
        if(!texRef.empty()) {
          texPath = resolveFontFileInLayerOrStack(fontPath.parent_path(), texRef);
          if(texPath.empty())
            texPath = resolveFontFileInLayerOrStack(fontsDir, texRef);
          if(!texPath.empty())
            texture = loadTextureFromPath(texPath);
          else if(dev != nullptr)
            texture = Resources::loadTexture(texRef);
          }
        const auto* game = GameBaseContent::inst();
        const auto codepage = game ? game->textEncoding() : GothicText::Codepage::Windows1251;
        auto ptr = std::make_unique<GthFont>(data, codepage, texture, color);
        if(dev != nullptr)
          attachBuiltinFont(*ptr, type, texPath, fontPath);
        ptr->setScale(scale);
        if(census)
          census->replaced(name, FileUtil::pathToUtf8(fontPath.generic_string()));
        return ptr;
        }
      catch(const std::exception& e) {
        Log::e("mod font: unable to load FNT json \"", fontUtf8, "\": ", e.what());
        return nullptr;
        }
      }

    if(FileExt::hasExt(fontUtf8, "JSON") || FileExt::hasExt(fontUtf8, "FNT")) {
      if(FileExt::hasExt(fontUtf8, "FNT")) {
        auto jsonSibling = fontPath;
        jsonSibling += ".json";
        if(std::filesystem::is_regular_file(jsonSibling, ec) && !ec) {
          try {
            std::string atlasName;
            asset::Font data = FontData::readFont(jsonSibling, &atlasName);
            const std::string& texRef = !meta.texture.empty() ? meta.texture : atlasName;
            const Tempest::Texture2d* texture = nullptr;
            std::filesystem::path texPath;
            if(!texRef.empty()) {
              texPath = resolveFontFileInLayerOrStack(fontsDir, texRef);
              if(!texPath.empty())
                texture = loadTextureFromPath(texPath);
              else if(dev != nullptr)
                texture = Resources::loadTexture(texRef);
              }
            const auto* game = GameBaseContent::inst();
            const auto codepage = game ? game->textEncoding() : GothicText::Codepage::Windows1251;
            auto ptr = std::make_unique<GthFont>(data, codepage, texture, color);
            if(dev != nullptr)
              attachBuiltinFont(*ptr, type, texPath, jsonSibling);
            ptr->setScale(scale);
            if(census)
              census->replaced(name, FileUtil::pathToUtf8(jsonSibling.generic_string()));
            return ptr;
            }
          catch(const std::exception& e) {
            Log::e("mod font: unable to load \"", FileUtil::pathToUtf8(jsonSibling), "\": ", e.what());
            return nullptr;
            }
          }
        }

      uint32_t height = 0;
      std::string texName;
      std::vector<GthFont::UnicodeGlyph> glyphs;
      std::string err;
      if(!GthFont::readUtf8FontJson(fontPath, height, texName, glyphs, err)) {
        Log::e("mod font: ", err);
        return nullptr;
        }
      const std::string& texRef = !meta.texture.empty() ? meta.texture : texName;
      const auto texPath = resolveFontFileInLayerOrStack(fontPath.parent_path(), texRef);
      const auto resolvedTexPath = !texPath.empty() ? texPath : resolveFontFileInLayerOrStack(fontsDir, texRef);
      if(resolvedTexPath.empty() || !std::filesystem::is_regular_file(resolvedTexPath, ec)) {
        Log::e("mod font: missing atlas texture \"", texRef, "\" for \"", fontUtf8, "\"");
        return nullptr;
        }
      const Tempest::Texture2d* texture = nullptr;
      if(dev != nullptr) {
        texture = loadTextureFromPath(resolvedTexPath);
        if(texture == nullptr)
          return nullptr;
        }
      auto ptr = std::make_unique<GthFont>(height, std::move(glyphs), texture, color);
      if(dev != nullptr)
        attachBuiltinFont(*ptr, type, resolvedTexPath, fontPath);
      ptr->setScale(scale);
      if(census)
        census->replaced(name, FileUtil::pathToUtf8(fontPath.generic_string()));
      return ptr;
      }

    return nullptr;
    };

  std::vector<std::string> aliasCandidates = {
    typedStem + ".FNT",
    typedStem + ".TGA",
    typedStem,
    };
  if(type != FontType::Hi) {
    aliasCandidates.push_back(rawUpper);
    aliasCandidates.push_back(lastStemUpper);
    aliasCandidates.push_back(firstStemUpper);
    } else if(isStandaloneMode() && !firstStemUpper.ends_with("_HI")) {
    aliasCandidates.push_back(firstStemUpper);
    }

  std::error_code ec;
  const auto baseContent = !isStandaloneMode() ? baseContentRoot() : std::filesystem::path();
  const auto baseCanon   = baseContent.empty() ? std::filesystem::path()
                                               : std::filesystem::weakly_canonical(baseContent, ec);
  const auto baseLex     = baseContent.lexically_normal();
  const auto dirs = contentDirs();
  for(auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    if(!baseContent.empty()) {
      std::error_code cmpEc;
      const auto canon = std::filesystem::weakly_canonical(*it, cmpEc);
      if((!baseCanon.empty() && !cmpEc && canon == baseCanon) || it->lexically_normal() == baseLex)
        continue;
      }
    const auto fontsDir = (*it) / "fonts";
    if(!std::filesystem::is_directory(fontsDir, ec) || ec)
      continue;

    // 1. Check fonts.json alias map in this layer.
    const auto manifestPath = fontsDir / "fonts.json";
    if(std::filesystem::is_regular_file(manifestPath, ec) && !ec) {
      std::ifstream in(manifestPath, std::ios::binary);
      if(in) {
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        rapidjson::Document doc;
        doc.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(), text.size());
        if(doc.HasParseError() || !doc.IsObject()) {
          Log::e("mod font: invalid fonts.json in \"", FileUtil::pathToUtf8(manifestPath), "\"");
          } else {
          const rapidjson::Value& mapObj =
              (doc.HasMember("fonts") && doc["fonts"].IsObject()) ? doc["fonts"] : doc;
          for(const auto& candKey : aliasCandidates) {
            for(auto m = mapObj.MemberBegin(); m != mapObj.MemberEnd(); ++m) {
              const std::string_view mKey(m->name.GetString(), m->name.GetStringLength());
              if(&mapObj == &doc && (mKey == "format" || mKey == "version" || mKey == "archives" || mKey == "loose_files"))
                continue;
              if(toUpperAscii(mKey) != candKey)
                continue;
              ModFontEntry entry;
              if(!parseModFontEntry(m->value, entry)) {
                Log::e("mod font: invalid entry for \"", candKey, "\" in \"", FileUtil::pathToUtf8(manifestPath), "\"");
                continue;
                }
              const auto resolved = resolveFontFileInLayerOrStack(fontsDir, entry.file);
              if(resolved.empty()) {
                Log::e("mod font: invalid or missing path \"", entry.file, "\" for \"", candKey, "\"");
                continue;
                }
              if(auto loaded = loadModFontFile(resolved, fontsDir, entry))
                return loaded;
              }
            }
          }
        }
      }

    // 2. Direct stem lookup in contentDirs()/fonts/ (<stem>.ttf/.otf/.json/.fnt.json/.fnt).
    std::vector<std::string> stemCandidates = {typedStem};
    if(isStandaloneMode() && type == FontType::Hi && !firstStemUpper.ends_with("_HI"))
      stemCandidates.push_back(firstStemUpper);

    for(const auto& stem : stemCandidates) {
      for(const char* ext : {".ttf", ".otf", ".json", ".fnt.json", ".fnt"}) {
        const auto rel = FileUtil::pathFromUtf8(stem + ext);
        const auto found = findInDirCaseInsensitive(fontsDir, rel);
        if(found.empty())
          continue;
        if(auto loaded = loadModFontFile(found, fontsDir, {}))
          return loaded;
        }
      }
    }

  return nullptr;
  }

GthFont& Resources::implLoadFont(std::string_view name, FontType type, const float scale) {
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

  const auto color = fontColorForType(type);

  std::string fntKey(fnt.begin(),fnt.end());
  for(auto& c:fntKey)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  const auto entry = baseFonts.files.find(fntKey);
  if(entry == baseFonts.files.end()) {
    if(isStandaloneMode() || baseFonts.files.empty()) {
      if(auto utf8 = implLoadUtf8Font(type, scale)) {
        GthFont* f = utf8.get();
        gothicFnt[key] = std::move(utf8);
        return *f;
        }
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
  const auto* texture = dev != nullptr ? Resources::loadTexture(tex) : nullptr;
  const auto* game = GameBaseContent::inst();
  const auto codepage = game ? game->textEncoding() : GothicText::Codepage::Windows1251;
  auto ptr = std::make_unique<GthFont>(data,codepage,texture,color);
  std::filesystem::path atlas;
  if(texture != nullptr) {
    std::lock_guard lock(sync);
    if(const auto source = textureRecords.find(texture); source!=textureRecords.end())
      atlas = source->second.source;
    }
  if(dev != nullptr)
    attachBuiltinFont(*ptr,type,atlas,baseFonts.dir/entry->second);
  GthFont* f = ptr.get();
  f->setScale(scale);
  if(census) census->replaced(fnt,"base/fonts/"+entry->second);
  gothicFnt[key] = std::move(ptr);
  return *f;
  }
