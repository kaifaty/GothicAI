#include "musicdefinitions.h"

#include "basestore.h"
#include "contentcensus.h"
#include "gothicglb.h"
#include "resources.h"
#include "utils/utf8path.h"

#include <Tempest/Log>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#include <rapidjson/error/en.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using Json = rapidjson::Value;

bool isSafeRelativeMusicPath(std::string_view raw) {
  if(raw.empty())
    return true;
  if(raw.find('\0') != std::string_view::npos)
    return false;
  std::string norm(raw);
  std::replace(norm.begin(), norm.end(), '\\', '/');
  if(norm.front() == '/')
    return false;
  if(norm.size() >= 2 && std::isalpha(static_cast<unsigned char>(norm[0])) && norm[1] == ':')
    return false;
  const fs::path p = FileUtil::pathFromUtf8(norm);
  if(p.is_absolute() || p.has_root_name() || p.has_root_directory())
    return false;
  for(const auto& part : p) {
    if(part == "..")
      return false;
    }
  return true;
  }

const Json* findField(const Json& obj, std::initializer_list<const char*> names) {
  for(const char* name : names) {
    if(obj.HasMember(name))
      return &obj[name];
    }
  return nullptr;
  }

bool parseTransitionEffect(const Json& v, Def::MusicTransitionEffect& out) {
  if(v.IsUint()) {
    const uint32_t u = v.GetUint();
    if(u <= uint32_t(Def::MusicTransitionEffect::END_AND_INTO)) {
      out = Def::MusicTransitionEffect(u);
      return true;
      }
    return false;
    }
  if(!v.IsString())
    return false;
  const std::string s = Resources::toUpperAscii(std::string_view(v.GetString(), v.GetStringLength()));
  if(s == "UNKNOWN")           { out = Def::MusicTransitionEffect::UNKNOWN; return true; }
  if(s == "NONE")              { out = Def::MusicTransitionEffect::NONE; return true; }
  if(s == "GROOVE")            { out = Def::MusicTransitionEffect::GROOVE; return true; }
  if(s == "FILL")              { out = Def::MusicTransitionEffect::FILL; return true; }
  if(s == "BREAK")             { out = Def::MusicTransitionEffect::BREAK; return true; }
  if(s == "INTRO")             { out = Def::MusicTransitionEffect::INTRO; return true; }
  if(s == "END")               { out = Def::MusicTransitionEffect::END; return true; }
  if(s == "END_AND_INTO")      { out = Def::MusicTransitionEffect::END_AND_INTO; return true; }
  return false;
  }

bool parseTransitionType(const Json& v, Def::MusicTransitionType& out) {
  if(v.IsUint()) {
    const uint32_t u = v.GetUint();
    if(u <= uint32_t(Def::MusicTransitionType::MEASURE)) {
      out = Def::MusicTransitionType(u);
      return true;
      }
    return false;
    }
  if(!v.IsString())
    return false;
  const std::string s = Resources::toUpperAscii(std::string_view(v.GetString(), v.GetStringLength()));
  if(s == "UNKNOWN")   { out = Def::MusicTransitionType::UNKNOWN; return true; }
  if(s == "IMMEDIATE") { out = Def::MusicTransitionType::IMMEDIATE; return true; }
  if(s == "BEAT")      { out = Def::MusicTransitionType::BEAT; return true; }
  if(s == "MEASURE")   { out = Def::MusicTransitionType::MEASURE; return true; }
  return false;
  }

MusicDefinitions::Area parseArea(const Json& row) {
  MusicDefinitions::Area area;
  if(!row.IsObject() || !row.HasMember("world") || !row["world"].IsString() ||
     !row.HasMember("tag") || !row["tag"].IsString())
    throw std::runtime_error("music area needs a world and tag");
  area.world = Resources::toUpperAscii({row["world"].GetString(),row["world"].GetStringLength()});
  area.tag   = Resources::toUpperAscii({row["tag"].GetString(),row["tag"].GetStringLength()});
  if(area.world.empty() || area.tag.empty())
    throw std::runtime_error("empty music area world or tag");
  auto readPoint = [&](const char* key, std::array<float,3>& point) {
    if(!row.HasMember(key) || !row[key].IsArray() || row[key].Size()!=3)
      throw std::runtime_error("expected three music area coordinates for " + area.tag);
    for(unsigned i=0; i<3; ++i) {
      if(!row[key][i].IsNumber() || !std::isfinite(row[key][i].GetFloat()))
        throw std::runtime_error("invalid music area coordinate for " + area.tag);
      point[i] = row[key][i].GetFloat();
      }
    };
  readPoint("min",area.min);
  readPoint("max",area.max);
  for(unsigned i=0; i<3; ++i)
    if(area.min[i]>=area.max[i])
      throw std::runtime_error("empty music area for " + area.tag);
  return area;
  }

} // namespace

MusicDefinitions::MusicDefinitions() {
  if(!Resources::isStandaloneMode()) {
    constexpr auto program = MusicDefinitionData::stockProgram;
    const auto base = Resources::baseDir();
    const auto section = MusicDefinitionData::section(base, program);
    try {
      themes = MusicDefinitionData::read(base, program);
      bounds.resize(themes.size());
      for(size_t i = 0; i < themes.size(); ++i)
        byName[themes[i].name] = i;
      if(auto* census = Resources::contentCensus())
        census->replaced("Music.dat", "base/" + section.lexically_relative(base).generic_string());
      }
    catch(const std::runtime_error& error) {
      throw BaseStore::Error(section.string() + ": " + error.what());
      }
    }

  auto normDir = [](const fs::path& p) -> fs::path {
    if(p.empty())
      return {};
    fs::path n = p.lexically_normal();
    while(n.filename().empty() && n != n.root_path())
      n = n.parent_path();
    return n;
    };

  const auto& pkgDirs     = Resources::packageDirs();
  const auto  contentDirs = Resources::contentDirs();
  const auto& dataDirs    = Resources::modDataDirs();
  std::vector<bool> usedContent(contentDirs.size(), false);
  std::vector<bool> usedData(dataDirs.size(), false);

  auto applyDataDir = [&](const fs::path& dataDir) {
    if(dataDir.empty())
      return;
    const auto file = dataDir / "music.json";
    std::error_code ec;
    if(fs::is_regular_file(file, ec) && !ec)
      overlayFile(file);
    };

  auto applyContentDir = [&](const fs::path& dir) {
    if(dir.empty())
      return;
    const auto musicDir = dir / "music.d";
    std::error_code ec;
    if(!fs::is_directory(musicDir, ec) || ec)
      return;
    std::vector<fs::path> files;
    for(const auto& entry : fs::directory_iterator(musicDir, ec)) {
      if(ec)
        break;
      std::error_code fileEc;
      if(entry.is_regular_file(fileEc) && !fileEc && entry.path().extension() == ".json")
        files.push_back(entry.path());
      }
    std::sort(files.begin(), files.end());
    for(const auto& file : files)
      overlayFile(file);
    };

  auto markUsedContent = [&](const fs::path& target) {
    const fs::path normTarget = normDir(target);
    for(size_t i = 0; i < contentDirs.size(); ++i) {
      if(!usedContent[i] && normDir(contentDirs[i]) == normTarget)
        usedContent[i] = true;
      }
    };

  auto markUsedData = [&](const fs::path& target) {
    const fs::path normTarget = normDir(target);
    for(size_t i = 0; i < dataDirs.size(); ++i) {
      if(!usedData[i] && normDir(dataDirs[i]) == normTarget)
        usedData[i] = true;
      }
    };

  if(!pkgDirs.empty()) {
    const fs::path baseContent = normDir(Resources::contentDir());
    if(!baseContent.empty()) {
      bool coveredByPkg = false;
      for(const auto& pkgRoot : pkgDirs) {
        const fs::path normPkg = normDir(pkgRoot);
        if(!normPkg.empty() && normDir(normPkg / "content") == baseContent) {
          coveredByPkg = true;
          break;
          }
        }
      if(!coveredByPkg) {
        applyContentDir(baseContent);
        markUsedContent(baseContent);
        }
      }

    for(const auto& pkgRoot : pkgDirs) {
      const fs::path normPkg = normDir(pkgRoot);
      if(normPkg.empty())
        continue;
      const fs::path pkgData    = normDir(normPkg / "data");
      const fs::path pkgContent = normDir(normPkg / "content");
      applyDataDir(pkgData);
      markUsedData(pkgData);
      applyContentDir(pkgContent);
      markUsedContent(pkgContent);
      }
    }

  for(size_t c = 0; c < contentDirs.size(); ++c) {
    if(usedContent[c] || contentDirs[c].empty())
      continue;
    const fs::path normContent = normDir(contentDirs[c]);
    const fs::path pkgRoot     = (normContent.filename() == "content") ? normDir(normContent.parent_path()) : normContent;
    for(size_t i = 0; i < dataDirs.size(); ++i) {
      const fs::path normData = normDir(dataDirs[i]);
      if(!usedData[i] && normData.filename() == "data" && normDir(normData.parent_path()) == pkgRoot) {
        applyDataDir(dataDirs[i]);
        usedData[i] = true;
        }
      }
    applyContentDir(contentDirs[c]);
    usedContent[c] = true;
    }

  for(size_t i = 0; i < dataDirs.size(); ++i) {
    if(!usedData[i])
      applyDataDir(dataDirs[i]);
    }
  }

void MusicDefinitions::overlayFile(const fs::path& file) {
  try {
    const auto bytes = gothicglb::readFile(file);
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseValidateEncodingFlag>(
        reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if(doc.HasParseError()) {
      Tempest::Log::e("music definitions: ", FileUtil::pathToUtf8(file), ": ",
                      rapidjson::GetParseError_En(doc.GetParseError()));
      return;
      }

    auto applyEntry = [&](std::string rawName, const Json& obj) {
      if(!obj.IsObject()) {
        Tempest::Log::e("music definitions: ", FileUtil::pathToUtf8(file), ": theme entry must be an object");
        return;
        }
      if(rawName.empty()) {
        if(const auto* n = findField(obj, {"name", "NAME"}); n != nullptr && n->IsString())
          rawName.assign(n->GetString(), n->GetStringLength());
        }
      const std::string key = Resources::toUpperAscii(rawName);
      if(key.empty() || key.find('\0') != std::string::npos || key.find_first_of("/\\") != std::string::npos) {
        Tempest::Log::e("music definitions: ", FileUtil::pathToUtf8(file), ": invalid theme name");
        return;
        }

      Def::MusicTheme val{};
      LoopBounds lb{};
      const auto existingIt = byName.find(key);
      if(existingIt != byName.end()) {
        val = themes[existingIt->second].value;
        lb  = bounds[existingIt->second];
        } else {
        val.vol          = 1.0f;
        val.loop         = 1;
        val.transtype    = Def::MusicTransitionEffect::NONE;
        val.transsubtype = Def::MusicTransitionType::MEASURE;
        }

      if(const auto* v = findField(obj, {"file", "FILE"})) {
        if(!v->IsString()) {
          Tempest::Log::e("music definitions: ", key, ": file must be a string");
          return;
          }
        std::string f(v->GetString(), v->GetStringLength());
        if(!isSafeRelativeMusicPath(f)) {
          Tempest::Log::e("music definitions: ", key, ": unsafe music file path \"", f, "\"");
          return;
          }
        val.file = std::move(f);
        }
      if(const auto* v = findField(obj, {"vol", "VOL"})) {
        if(!v->IsNumber() || !std::isfinite(v->GetDouble())) {
          Tempest::Log::e("music definitions: ", key, ": vol must be a finite number");
          return;
          }
        val.vol = float(v->GetDouble());
        }
      if(const auto* v = findField(obj, {"loop", "LOOP"})) {
        if(v->IsBool())
          val.loop = v->GetBool() ? 1 : 0;
        else if(v->IsInt())
          val.loop = v->GetInt();
        else {
          Tempest::Log::e("music definitions: ", key, ": loop must be an int or bool");
          return;
          }
        }
      if(const auto* v = findField(obj, {"reverbMix", "reverbmix", "reverb_mix", "REVERBMIX"})) {
        if(!v->IsNumber() || !std::isfinite(v->GetDouble())) {
          Tempest::Log::e("music definitions: ", key, ": reverbMix must be a finite number");
          return;
          }
        val.reverbmix = float(v->GetDouble());
        }
      if(const auto* v = findField(obj, {"reverbTime", "reverbtime", "reverb_time", "REVERBTIME"})) {
        if(!v->IsNumber() || !std::isfinite(v->GetDouble())) {
          Tempest::Log::e("music definitions: ", key, ": reverbTime must be a finite number");
          return;
          }
        val.reverbtime = float(v->GetDouble());
        }
      if(const auto* v = findField(obj, {"transType", "transtype", "trans_type", "TRANSTYPE"})) {
        if(!parseTransitionEffect(*v, val.transtype)) {
          Tempest::Log::e("music definitions: ", key, ": invalid transType");
          return;
          }
        }
      if(const auto* v = findField(obj, {"transSubType", "transsubtype", "trans_sub_type", "TRANSSUBTYPE"})) {
        if(!parseTransitionType(*v, val.transsubtype)) {
          Tempest::Log::e("music definitions: ", key, ": invalid transSubType");
          return;
          }
        }
      if(const auto* v = findField(obj, {"loopStartMs", "loop_start_ms"})) {
        if(!v->IsUint64()) {
          Tempest::Log::e("music definitions: ", key, ": loopStartMs must be an unsigned integer");
          return;
          }
        lb.startMs = v->GetUint64();
        }
      if(const auto* v = findField(obj, {"loopEndMs", "loop_end_ms"})) {
        if(!v->IsUint64()) {
          Tempest::Log::e("music definitions: ", key, ": loopEndMs must be an unsigned integer");
          return;
          }
        lb.endMs = v->GetUint64();
        }
      if(lb.endMs > 0 && lb.startMs > lb.endMs) {
        Tempest::Log::e("music definitions: ", key, ": loopStartMs > loopEndMs");
        return;
        }

      if(existingIt != byName.end()) {
        themes[existingIt->second].value = std::move(val);
        bounds[existingIt->second]       = lb;
        } else {
        const uint32_t nextId = themes.empty() ? 0u : (themes.back().id + 1u);
        byName.emplace(key, themes.size());
        themes.push_back(MusicDefinitionData::Theme{nextId, key, std::move(val)});
        bounds.push_back(lb);
        }
      };

    auto applyContainer = [&](const Json& container, bool skipRootMetadata) {
      if(container.IsArray()) {
        for(const auto& entry : container.GetArray())
          applyEntry({}, entry);
        } else if(container.IsObject()) {
        for(const auto& entry : container.GetObject()) {
          const std::string key(entry.name.GetString(), entry.name.GetStringLength());
          if(skipRootMetadata && (key == "format" || key == "version") && !entry.value.IsObject())
            continue;
          applyEntry(key, entry.value);
          }
        }
      };

    if(doc.IsArray()) {
      applyContainer(doc, false);
      } else if(doc.IsObject()) {
      if(doc.HasMember("themes")) {
        applyContainer(doc["themes"], false);
        if(doc.HasMember("phraseEndsMs")) {
          if(!doc["phraseEndsMs"].IsObject())
            throw std::runtime_error("phraseEndsMs must map files to lists of times");
          for(auto& row : doc["phraseEndsMs"].GetObject()) {
            std::string name(row.name.GetString(), row.name.GetStringLength());
            if(name.empty() || !isSafeRelativeMusicPath(name) || !row.value.IsArray())
              throw std::runtime_error("invalid phrase list for " + name);
            std::vector<uint32_t> times;
            for(auto& t : row.value.GetArray()) {
              if(!t.IsUint() || t.GetUint()==0 || (!times.empty() && t.GetUint()<=times.back()))
                throw std::runtime_error("expected increasing positive phrase times for " + name);
              times.push_back(t.GetUint());
              }
            exits[name] = std::move(times);
            }
          }
        if(doc.HasMember("areas")) {
          if(!doc["areas"].IsArray())
            throw std::runtime_error("music areas must be an array");
          for(auto& row : doc["areas"].GetArray()) {
            auto area = parseArea(row);
            for(auto suffix : {"_DAY_STD","_DAY_THR","_DAY_FGT","_NGT_STD","_NGT_THR","_NGT_FGT"}) {
              auto theme = (*this)[area.tag+suffix];
              if(theme==nullptr || theme->file.empty())
                throw std::runtime_error("missing music theme " + area.tag + suffix);
              }
            musicAreas.emplace_back(std::move(area));
            }
          }
        }
      else if(doc.HasMember("music"))
        applyContainer(doc["music"], false);
      else
        applyContainer(doc, true);
      } else {
      Tempest::Log::e("music definitions: ", FileUtil::pathToUtf8(file), ": expected JSON object or array");
      }
    }
  catch(const std::exception& e) {
    Tempest::Log::e("music definitions: ", FileUtil::pathToUtf8(file), ": ", e.what());
    }
  }

std::vector<uint32_t> MusicDefinitions::phraseEnds(std::string_view file) const {
  const auto it = exits.find(file);
  return it==exits.end() ? std::vector<uint32_t>{} : it->second;
  }

const Def::MusicTheme* MusicDefinitions::operator[](std::string_view name) const {
  const auto it = byName.find(Resources::toUpperAscii(name));
  return it == byName.end() ? nullptr : &themes[it->second].value;
  }

std::pair<uint64_t, uint64_t> MusicDefinitions::loopBounds(const Def::MusicTheme& theme) const {
  for(size_t i = 0; i < themes.size(); ++i) {
    if(&themes[i].value == &theme)
      return {bounds[i].startMs, bounds[i].endMs};
    }
  for(size_t i = 0; i < themes.size(); ++i) {
    if(!theme.file.empty() && themes[i].value.file == theme.file &&
       (bounds[i].startMs > 0 || bounds[i].endMs > 0))
      return {bounds[i].startMs, bounds[i].endMs};
    }
  return {0, 0};
  }

std::pair<uint64_t, uint64_t> MusicDefinitions::loopBounds(std::string_view name) const {
  const auto it = byName.find(Resources::toUpperAscii(name));
  return it == byName.end() ? std::pair<uint64_t, uint64_t>{0, 0}
                            : std::pair<uint64_t, uint64_t>{bounds[it->second].startMs, bounds[it->second].endMs};
  }
