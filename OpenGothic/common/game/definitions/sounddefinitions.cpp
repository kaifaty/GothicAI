#include "sounddefinitions.h"
#include "basestore.h"
#include "contentcensus.h"
#include "resources.h"
#include "sfxdefinitiondata.h"
#include "utils/ascii.h"
#include "utils/utf8path.h"

#include <Tempest/Log>
#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;

std::string normalizeFieldKey(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for(char c : raw) {
    if(c != '_')
      out.push_back(GothicText::asciiUpper(c));
    }
  return out;
  }

bool sanitizeRelativeAssetPath(std::string_view rawPath, std::string& outNormalized) {
  outNormalized.clear();
  if(rawPath.empty())
    return false;
  if(rawPath.find('\0') != std::string_view::npos)
    return false;

  std::string norm(rawPath);
  std::replace(norm.begin(), norm.end(), '\\', '/');
  while(norm.size() >= 2 && norm[0] == '.' && norm[1] == '/')
    norm.erase(0, 2);

  if(norm.empty() || norm == "." || norm.front() == '/' || norm.back() == '/')
    return false;
  if(norm.size() >= 2 && std::isalpha(static_cast<unsigned char>(norm[0])) && norm[1] == ':')
    return false;

  const auto rel = FileUtil::pathFromUtf8(norm);
  if(rel.is_absolute() || rel.has_root_name() || rel.has_root_directory())
    return false;
  for(const auto& part : rel) {
    if(part == ".." || part == ".")
      return false;
    }

  size_t pos = 0;
  while(pos < norm.size()) {
    size_t slash = norm.find('/', pos);
    if(slash == std::string::npos)
      slash = norm.size();
    const std::string_view seg(norm.data() + pos, slash - pos);
    if(seg.empty() || seg == "." || seg == "..")
      return false;
    pos = slash + 1;
    }

  outNormalized = std::move(norm);
  return true;
  }

bool readFileBytes(const fs::path& path, std::string& out) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if(!input)
    return false;
  const auto sz = input.tellg();
  if(sz < 0)
    return false;
  out.resize(size_t(sz));
  input.seekg(0, std::ios::beg);
  if(sz > 0 && !input.read(out.data(), sz))
    return false;
  return true;
  }

bool applySfxEntry(std::string_view rawName,
                   const rapidjson::Value& obj,
                   std::unordered_map<std::string, std::shared_ptr<Def::SoundEffect>>& sfx,
                   const fs::path& sourcePath) {
  if(!obj.IsObject()) {
    Tempest::Log::e("sfx: expected object entry in ", FileUtil::pathToUtf8(sourcePath));
    return false;
    }

  const std::string key = Resources::toUpperAscii(rawName);
  if(key.empty()) {
    Tempest::Log::e("sfx: empty sound name in ", FileUtil::pathToUtf8(sourcePath));
    return false;
    }

  const bool hasFile = obj.HasMember("file") || obj.HasMember("FILE");
  Def::SoundEffect effect{};
  if(!hasFile) {
    if(const auto it = sfx.find(key); it != sfx.end())
      effect = *it->second;
    else
      effect.vol = 127;
    } else {
    effect.vol = 127;
    }

  for(auto it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
    const std::string_view fieldName(it->name.GetString(), it->name.GetStringLength());
    const std::string norm = normalizeFieldKey(fieldName);
    const auto& val = it->value;

    if(norm == "NAME") {
      continue;
      }
    if(norm == "FILE") {
      if(!val.IsString()) {
        Tempest::Log::e("sfx: ", key, ".file must be a string in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      std::string sanitized;
      const std::string_view rawFile(val.GetString(), val.GetStringLength());
      if(!sanitizeRelativeAssetPath(rawFile, sanitized)) {
        Tempest::Log::e("sfx: rejected unsafe file path for ", key, " in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      effect.file = std::move(sanitized);
      continue;
      }
    if(norm == "VOL") {
      if(!val.IsInt()) {
        Tempest::Log::e("sfx: ", key, ".vol must be an int in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      effect.vol = val.GetInt();
      continue;
      }
    if(norm == "PAN") {
      if(!val.IsNumber()) {
        Tempest::Log::e("sfx: ", key, ".pan must be a number in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      continue;
      }
    if(norm == "PITCHOFF") {
      if(!val.IsInt()) {
        Tempest::Log::e("sfx: ", key, ".pitchOff must be an int in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      effect.pitch_off = val.GetInt();
      continue;
      }
    if(norm == "PITCHVAR") {
      if(!val.IsInt()) {
        Tempest::Log::e("sfx: ", key, ".pitchVar must be an int in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      effect.pitch_var = val.GetInt();
      continue;
      }
    if(norm == "LOOP") {
      if(val.IsBool())
        effect.loop = val.GetBool() ? 1 : 0;
      else if(val.IsInt())
        effect.loop = val.GetInt();
      else {
        Tempest::Log::e("sfx: ", key, ".loop must be bool or int in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      continue;
      }
    if(norm == "LOOPSTARTOFFSET") {
      if(!val.IsInt()) {
        Tempest::Log::e("sfx: ", key, ".loopStartOffset must be an int in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      effect.loop_start_offset = val.GetInt();
      continue;
      }
    if(norm == "LOOPENDOFFSET") {
      if(!val.IsInt()) {
        Tempest::Log::e("sfx: ", key, ".loopEndOffset must be an int in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      effect.loop_end_offset = val.GetInt();
      continue;
      }
    if(norm == "REVERBLEVEL") {
      if(!val.IsNumber()) {
        Tempest::Log::e("sfx: ", key, ".reverbLevel must be a number in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      const double d = val.GetDouble();
      if(!std::isfinite(d) || std::abs(d) > double(std::numeric_limits<float>::max())) {
        Tempest::Log::e("sfx: ", key, ".reverbLevel out of range in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      effect.reverb_level = float(d);
      continue;
      }
    if(norm == "PFXNAME") {
      if(!val.IsString()) {
        Tempest::Log::e("sfx: ", key, ".pfxName must be a string in ", FileUtil::pathToUtf8(sourcePath));
        return false;
        }
      effect.pfx_name.assign(val.GetString(), val.GetStringLength());
      continue;
      }
    }

  sfx.insert_or_assign(key, std::make_shared<Def::SoundEffect>(std::move(effect)));
  return true;
  }

void loadSfxJsonFile(const fs::path& file,
                     std::unordered_map<std::string, std::shared_ptr<Def::SoundEffect>>& sfx) {
  std::error_code ec;
  if(!fs::is_regular_file(file, ec) || ec)
    return;

  std::string bytes;
  if(!readFileBytes(file, bytes)) {
    Tempest::Log::e("sfx: cannot read ", FileUtil::pathToUtf8(file));
    return;
    }

  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseValidateEncodingFlag>(bytes.data(), bytes.size());
  if(doc.HasParseError()) {
    Tempest::Log::e("sfx: JSON parse error in ", FileUtil::pathToUtf8(file), ": ",
                    rapidjson::GetParseError_En(doc.GetParseError()));
    return;
    }

  auto processArray = [&](const rapidjson::Value& arr) {
    for(const auto& entry : arr.GetArray()) {
      if(!entry.IsObject())
        continue;
      const auto* nameMem = entry.HasMember("name") ? &entry["name"]
                          : (entry.HasMember("NAME") ? &entry["NAME"] : nullptr);
      if(nameMem == nullptr || !nameMem->IsString()) {
        Tempest::Log::e("sfx: entry missing string 'name' in ", FileUtil::pathToUtf8(file));
        continue;
        }
      applySfxEntry(std::string_view(nameMem->GetString(), nameMem->GetStringLength()), entry, sfx, file);
      }
    };

  if(doc.IsArray()) {
    processArray(doc);
    return;
    }

  if(!doc.IsObject()) {
    Tempest::Log::e("sfx: expected JSON object or array in ", FileUtil::pathToUtf8(file));
    return;
    }

  const rapidjson::Value* list = nullptr;
  for(const char* key : {"presets", "sounds", "effects", "sfx"}) {
    if(doc.HasMember(key)) {
      list = &doc[key];
      break;
      }
    }

  if(list != nullptr) {
    if(list->IsArray()) {
      processArray(*list);
      } else if(list->IsObject()) {
      for(auto it = list->MemberBegin(); it != list->MemberEnd(); ++it) {
        applySfxEntry(std::string_view(it->name.GetString(), it->name.GetStringLength()), it->value, sfx, file);
        }
      } else {
      Tempest::Log::e("sfx: expected array or object collection in ", FileUtil::pathToUtf8(file));
      }
    return;
    }

  for(auto it = doc.MemberBegin(); it != doc.MemberEnd(); ++it) {
    const std::string_view key(it->name.GetString(), it->name.GetStringLength());
    if((key == "format" || key == "version") && !it->value.IsObject())
      continue;
    applySfxEntry(key, it->value, sfx, file);
    }
  }

void loadSfxContentDir(const fs::path& contentRoot,
                       std::unordered_map<std::string, std::shared_ptr<Def::SoundEffect>>& sfx) {
  std::error_code ec;
  const fs::path dir = contentRoot / "sfx.d";
  if(!fs::is_directory(dir, ec) || ec)
    return;

  std::vector<fs::path> files;
  for(const auto& entry : fs::directory_iterator(dir, ec)) {
    if(ec)
      break;
    std::error_code fEc;
    if(entry.is_regular_file(fEc) && !fEc && entry.path().extension() == ".json")
      files.push_back(entry.path());
    }
  std::sort(files.begin(), files.end());
  for(const auto& file : files)
    loadSfxJsonFile(file, sfx);
  }

bool sameNormalizedPath(const fs::path& a, const fs::path& b) {
  if(a.empty() || b.empty())
    return false;
  return a.lexically_normal() == b.lexically_normal();
  }

void loadSfxOverlays(std::unordered_map<std::string, std::shared_ptr<Def::SoundEffect>>& sfx) {
  const auto baseContentDir = Resources::contentDir();
  const auto contentDirs    = Resources::contentDirs();
  const auto& dataDirs      = Resources::modDataDirs();
  const auto& packageDirs   = Resources::packageDirs();

  if(!packageDirs.empty()) {
    std::vector<bool> usedContent(contentDirs.size(), false);
    std::vector<bool> usedData(dataDirs.size(), false);

    auto markContent = [&](const fs::path& dir) {
      for(size_t i = 0; i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], dir))
          usedContent[i] = true;
        }
      };
    auto markData = [&](const fs::path& dir) {
      for(size_t i = 0; i < dataDirs.size(); ++i) {
        if(sameNormalizedPath(dataDirs[i], dir))
          usedData[i] = true;
        }
      };

    if(!baseContentDir.empty()) {
      bool covered = false;
      for(const auto& pkg : packageDirs) {
        if(sameNormalizedPath(pkg, baseContentDir) || sameNormalizedPath(pkg / "content", baseContentDir)) {
          covered = true;
          break;
          }
        }
      if(!covered) {
        loadSfxContentDir(baseContentDir, sfx);
        markContent(baseContentDir);
        }
      }

    std::error_code ec;
    for(const auto& pkgRoot : packageDirs) {
      if(pkgRoot.empty())
        continue;
      const fs::path pkgData = pkgRoot / "data";
      bool hasData = fs::is_directory(pkgData, ec) && !ec;
      for(size_t i = 0; !hasData && i < dataDirs.size(); ++i) {
        if(sameNormalizedPath(dataDirs[i], pkgData))
          hasData = true;
        }
      if(hasData) {
        loadSfxJsonFile(pkgData / "sfx.json", sfx);
        markData(pkgData);
        }

      bool directContent = false;
      for(size_t i = 0; i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], pkgRoot)) {
          directContent = true;
          break;
          }
        }
      if(directContent) {
        loadSfxContentDir(pkgRoot, sfx);
        markContent(pkgRoot);
        }

      const fs::path pkgContent = pkgRoot / "content";
      bool hasContent = fs::is_directory(pkgContent, ec) && !ec;
      for(size_t i = 0; !hasContent && i < contentDirs.size(); ++i) {
        if(sameNormalizedPath(contentDirs[i], pkgContent))
          hasContent = true;
        }
      if(hasContent) {
        loadSfxContentDir(pkgContent, sfx);
        markContent(pkgContent);
        }
      }

    for(size_t i = 0; i < contentDirs.size(); ++i) {
      if(!usedContent[i] && !contentDirs[i].empty())
        loadSfxContentDir(contentDirs[i], sfx);
      }
    for(size_t i = 0; i < dataDirs.size(); ++i) {
      if(!usedData[i] && !dataDirs[i].empty())
        loadSfxJsonFile(dataDirs[i] / "sfx.json", sfx);
      }
    return;
    }

  std::vector<bool> usedData(dataDirs.size(), false);

  for(const auto& contentRoot : contentDirs) {
    if(contentRoot.empty())
      continue;
    const fs::path pkgRoot = (contentRoot.filename() == "content") ? contentRoot.parent_path() : contentRoot;
    for(size_t i = 0; i < dataDirs.size(); ++i) {
      if(!usedData[i] && dataDirs[i].filename() == "data" && dataDirs[i].parent_path() == pkgRoot) {
        loadSfxJsonFile(dataDirs[i] / "sfx.json", sfx);
        usedData[i] = true;
        }
      }
    loadSfxContentDir(contentRoot, sfx);
    }

  for(size_t i = 0; i < dataDirs.size(); ++i) {
    if(!usedData[i] && !dataDirs[i].empty())
      loadSfxJsonFile(dataDirs[i] / "sfx.json", sfx);
    }
  }

} // namespace

SoundDefinitions::SoundDefinitions() {
  if(!Resources::isStandaloneMode()) {
    constexpr auto program = SfxDefinitionData::stockProgram;
    const auto base = Resources::baseDir();
    const auto section = SfxDefinitionData::section(base,program);
    try {
      auto presets = SfxDefinitionData::read(base,program);
      sfx.reserve(presets.size());
      for(auto& [name,effect] : presets)
        sfx.emplace(std::move(name),std::make_shared<Def::SoundEffect>(std::move(effect)));
      if(auto* census = Resources::contentCensus())
        census->replaced("Sfx.dat","base/"+section.lexically_relative(base).generic_string());
      }
    catch(const std::runtime_error& error) {
      throw BaseStore::Error(section.string()+": "+error.what());
      }
    }

  loadSfxOverlays(sfx);
  }

const Def::SoundEffect& SoundDefinitions::operator[](std::string_view name) const {
  std::string buf(name); // FIXME
  auto i = sfx.find(buf);
  if(i!=sfx.end())
    return *i->second;
  static const Def::SoundEffect s {};
  return s;
  }
