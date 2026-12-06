#include "visualfxcontent.h"

#include "utils/ascii.h"
#include "utils/utf8path.h"

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <type_traits>

namespace VisualFxContent {

namespace fs = std::filesystem;

namespace {

using Json = rapidjson::Value;

void require(bool condition, const std::string& reason) {
  if(!condition)
    throw std::runtime_error(reason);
  }

std::string text(const Json& value) {
  require(value.IsString(), "expected string");
  return {value.GetString(), value.GetStringLength()};
  }

std::string normalizeKey(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for(char c : raw) {
    if(c != '_')
      out.push_back(GothicText::asciiUpper(c));
    }
  return out;
  }

std::string stripSuffixS(std::string key) {
  if(key.size() > 1 && key.back() == 'S')
    key.pop_back();
  return key;
  }

bool isSafeRelativeAssetPath(std::string_view rawPath) {
  if(rawPath.empty())
    return true;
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

void assignField(int32_t& field, const Json& value, const std::string& name, bool, bool) {
  if(value.IsBool()) {
    field = value.GetBool() ? 1 : 0;
    return;
    }
  require(value.IsInt(), name + ": expected int");
  field = value.GetInt();
  }

void assignField(float& field, const Json& value, const std::string& name, bool, bool) {
  require(value.IsNumber(), name + ": expected number");
  const double d = value.GetDouble();
  require(std::isfinite(d) && std::abs(d) <= double(std::numeric_limits<float>::max()),
          name + ": float out of range");
  field = float(d);
  }

void assignField(std::string& field, const Json& value, const std::string& name, bool vecOrString, bool assetPath) {
  if(vecOrString && value.IsArray()) {
    std::ostringstream oss;
    for(rapidjson::SizeType i = 0; i < value.Size(); ++i) {
      require(value[i].IsNumber(), name + ": expected number in vector array");
      const double d = value[i].GetDouble();
      require(std::isfinite(d), name + ": non-finite number in vector array");
      if(i > 0)
        oss << ' ';
      oss << d;
      }
    field = oss.str();
    return;
    }
  require(value.IsString(), name + ": expected string");
  auto v = text(value);
  if(assetPath)
    require(isSafeRelativeAssetPath(v), name + ": unsafe relative asset path");
  field = std::move(v);
  }

template<size_t N>
void assignField(std::string (&field)[N], const Json& value, const std::string& name, bool, bool) {
  require(value.IsArray() && value.Size() <= N, name + ": expected array of up to " + std::to_string(N) + " strings");
  for(size_t i = 0; i < N; ++i)
    field[i].clear();
  for(rapidjson::SizeType i = 0; i < value.Size(); ++i)
    field[i] = text(value[i]);
  }

bool applyEffectField(Def::EffectBase& effect, const std::string& rawFieldName, const Json& value) {
  const std::string norm = normalizeKey(rawFieldName);

  if(norm.size() == 11 && norm.compare(0, 10, "USERSTRING") == 0 && norm[10] >= '0' && norm[10] <= '4') {
    const size_t idx = size_t(norm[10] - '0');
    require(value.IsString(), rawFieldName + ": expected string");
    effect.user_string[idx] = text(value);
    return true;
    }

  const bool isAssetPath = (norm == "VISNAME" || norm == "VISNAMES");
#define VFX_APPLY_FIELD(type, fieldName, extent, symbolName) \
  do { \
    const std::string symNorm = normalizeKey(symbolName); \
    const std::string symNoS  = stripSuffixS(symNorm); \
    if(norm == symNorm || norm == symNoS) { \
      const bool isVec = (symNorm == "VISSIZES" || symNorm == "EMSELFROTVELS"); \
      assignField(effect.fieldName, value, rawFieldName, isVec, isAssetPath); \
      return true; \
      } \
  } while(false);

  DEF_EFFECT_BASE_FIELDS(VFX_APPLY_FIELD)
#undef VFX_APPLY_FIELD
  return false;
  }

bool applyKeyField(Def::ParticleEffectEmitKey& key, const std::string& rawFieldName, const Json& value) {
  const std::string norm = normalizeKey(rawFieldName);
  const bool isAssetPath = (norm == "VISNAME" || norm == "VISNAMES");

#define VFX_APPLY_KEY_FIELD(type, fieldName, extent, symbolName) \
  do { \
    const std::string symNorm = normalizeKey(symbolName); \
    const std::string symNoS  = stripSuffixS(symNorm); \
    if(norm == symNorm || norm == symNoS) { \
      const bool isVec = (symNorm == "PFXFLYGRAVITYS" || symNorm == "PFXSHPDIMS" || \
                          symNorm == "PFXSHPOFFSETVECS" || symNorm == "PFXDIRMODETARGETPOSS" || \
                          symNorm == "EMSELFROTVELS"); \
      assignField(key.fieldName, value, rawFieldName, isVec, isAssetPath); \
      return true; \
      } \
  } while(false);

  DEF_PARTICLE_EFFECT_EMIT_KEY_FIELDS(VFX_APPLY_KEY_FIELD)
#undef VFX_APPLY_KEY_FIELD
  return false;
  }

Def::ParticleEffectEmitKey parseKeyObject(const Json& obj,
                                          const std::string& keyName,
                                          const std::map<std::string, Def::ParticleEffectEmitKey>& pendingKeys,
                                          const std::map<std::string, Def::ParticleEffectEmitKey>& committedKeys,
                                          const std::unordered_map<std::string, Def::ParticleEffectEmitKey>* stockKeys) {
  require(obj.IsObject(), keyName + ": expected key object");
  Def::ParticleEffectEmitKey key{};
  if(obj.HasMember("base")) {
    const std::string baseKey = canonicalName(text(obj["base"]));
    if(!baseKey.empty()) {
      if(const auto it = pendingKeys.find(baseKey); it != pendingKeys.end())
        key = it->second;
      else if(const auto it = committedKeys.find(baseKey); it != committedKeys.end())
        key = it->second;
      else if(stockKeys != nullptr) {
        if(const auto it = stockKeys->find(baseKey); it != stockKeys->end())
          key = it->second;
        }
      }
    }

  auto applyMembers = [&](const Json& src) {
    require(src.IsObject(), keyName + ": expected object");
    for(auto it = src.MemberBegin(); it != src.MemberEnd(); ++it) {
      const std::string fname = text(it->name);
      const std::string fnorm = normalizeKey(fname);
      if(fnorm == "NAME" || fnorm == "BASE" || fnorm == "REPLACES" || fnorm == "SET")
        continue;
      require(applyKeyField(key, fname, it->value), keyName + ": unknown emit key field " + fname);
      }
    };

  if(obj.HasMember("set"))
    applyMembers(obj["set"]);
  applyMembers(obj);
  return key;
  }

bool isInlineKeyMember(const std::string& norm, std::string& outKeySuffix) {
  if(norm == "EMKEYOPEN" || norm == "KEYOPEN" || norm == "OPEN") {
    outKeySuffix = "_KEY_OPEN";
    return true;
    }
  if(norm == "EMKEYINIT" || norm == "KEYINIT" || norm == "INIT") {
    outKeySuffix = "_KEY_INIT";
    return true;
    }
  if(norm == "EMKEYCAST" || norm == "KEYCAST" || norm == "CAST") {
    outKeySuffix = "_KEY_CAST";
    return true;
    }
  if(norm == "EMKEYCOLLIDE" || norm == "KEYCOLLIDE" || norm == "COLLIDE") {
    outKeySuffix = "_KEY_COLLIDE";
    return true;
    }
  if(norm == "EMKEYINVEST" || norm == "KEYINVEST" || norm == "INVEST") {
    outKeySuffix = "_KEY_INVEST";
    return true;
    }

  auto checkIndexed = [&](std::string_view prefix) -> bool {
    if(norm.size() > prefix.size() && norm.compare(0, prefix.size(), prefix) == 0) {
      const std::string_view tail(norm.data() + prefix.size(), norm.size() - prefix.size());
      if(!tail.empty() && std::all_of(tail.begin(), tail.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        outKeySuffix = "_KEY_INVEST_" + std::string(tail);
        return true;
        }
      }
    return false;
    };
  return checkIndexed("EMKEYINVEST") || checkIndexed("KEYINVEST") || checkIndexed("INVEST");
  }

void parseEffectEntry(const std::string& rawName,
                      const Json& entry,
                      std::set<std::string>& rootEffects,
                      std::map<std::string, Def::EffectBase>& pendingEffects,
                      std::map<std::string, Def::ParticleEffectEmitKey>& pendingKeys,
                      const Result& committed,
                      const std::unordered_map<std::string, Def::EffectBase>* stockEffects,
                      const std::unordered_map<std::string, Def::ParticleEffectEmitKey>* stockKeys) {
  require(entry.IsObject(), "visualfx: expected effect object");
  const std::string name = canonicalName(rawName);
  require(!name.empty(), "visualfx: empty effect name");
  require(rootEffects.count(name) == 0 && pendingEffects.count(name) == 0,
          "visualfx: duplicate effect " + name + " in same package layer");

  if(entry.HasMember("replaces")) {
    require(entry["replaces"].IsBool(), "visualfx: replaces must be boolean");
    const bool replaces = entry["replaces"].GetBool();
    if(!replaces && stockEffects != nullptr && stockEffects->count(name) != 0)
      throw std::runtime_error("visualfx: effect name conflicts with base VFX " + name);
    }

  Def::EffectBase def{};
  std::string baseName;
  if(entry.HasMember("base")) {
    baseName = canonicalName(text(entry["base"]));
    if(!baseName.empty()) {
      if(const auto it = pendingEffects.find(baseName); it != pendingEffects.end())
        def = it->second;
      else if(const auto it = committed.effects.find(baseName); it != committed.effects.end())
        def = it->second;
      else if(stockEffects != nullptr) {
        const auto sit = stockEffects->find(baseName);
        require(sit != stockEffects->end(), "visualfx: unknown base VFX " + baseName + " for " + name);
        def = sit->second;
        }
      else {
        throw std::runtime_error("visualfx: unknown base VFX " + baseName + " for " + name);
        }
      }
    }

  auto applyFieldsObj = [&](const Json& obj) {
    require(obj.IsObject(), "visualfx: set must be an object");
    for(auto it = obj.MemberBegin(); it != obj.MemberEnd(); ++it) {
      const std::string fname = text(it->name);
      const std::string fnorm = normalizeKey(fname);
      if(fnorm == "NAME" || fnorm == "BASE" || fnorm == "REPLACES" || fnorm == "SET" || fnorm == "KEYS")
        continue;
      std::string dummySuffix;
      if(isInlineKeyMember(fnorm, dummySuffix))
        continue;
      require(applyEffectField(def, fname, it->value),
              "visualfx: unknown field " + fname + " on " + name);
      }
    };

  if(entry.HasMember("set"))
    applyFieldsObj(entry["set"]);
  applyFieldsObj(entry);

  auto registerKeyValue = [&](const std::string& suffix, const Json& val) {
    if(suffix == "_KEY_INVEST" && val.IsArray()) {
      for(rapidjson::SizeType i = 0; i < val.Size(); ++i) {
        const std::string fullKey = name + "_KEY_INVEST_" + std::to_string(i + 1);
        auto parsed = parseKeyObject(val[i], fullKey, pendingKeys, committed.keys, stockKeys);
        pendingKeys.insert_or_assign(fullKey, parsed);
        if(i == 0 && pendingKeys.count(name + "_KEY_INVEST") == 0)
          pendingKeys.insert_or_assign(name + "_KEY_INVEST", std::move(parsed));
        }
      return;
      }
    const std::string fullKey = name + suffix;
    pendingKeys.insert_or_assign(fullKey, parseKeyObject(val, fullKey, pendingKeys, committed.keys, stockKeys));
    };

  for(auto it = entry.MemberBegin(); it != entry.MemberEnd(); ++it) {
    const std::string fname = text(it->name);
    const std::string fnorm = normalizeKey(fname);
    if(fnorm == "KEYS") {
      require(it->value.IsObject(), "visualfx: inline keys must be an object");
      for(auto kit = it->value.MemberBegin(); kit != it->value.MemberEnd(); ++kit) {
        const std::string kname = text(kit->name);
        std::string suffix;
        require(isInlineKeyMember(normalizeKey(kname), suffix),
                "visualfx: unknown inline key '" + kname + "' on " + name);
        registerKeyValue(suffix, kit->value);
        }
      continue;
      }
    std::string suffix;
    if(isInlineKeyMember(fnorm, suffix))
      registerKeyValue(suffix, it->value);
    }

  pendingEffects.emplace(name, std::move(def));
  }

void loadVfxFile(const fs::path& file,
                 std::set<std::string>& rootEffects,
                 Result& result,
                 const std::unordered_map<std::string, Def::EffectBase>* stockEffects,
                 const std::unordered_map<std::string, Def::ParticleEffectEmitKey>* stockKeys) {
  try {
    std::string bytes;
    require(readFileBytes(file, bytes), "cannot read file");
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseValidateEncodingFlag>(bytes.data(), bytes.size());
    require(!doc.HasParseError(),
            "JSON error at " + std::to_string(doc.GetErrorOffset()) + ": " +
                rapidjson::GetParseError_En(doc.GetParseError()));

    std::map<std::string, Def::EffectBase>            pendingEffects;
    std::map<std::string, Def::ParticleEffectEmitKey> pendingKeys;

    auto processEffectsArray = [&](const Json& arr) {
      require(arr.IsArray(), "effects: expected array");
      for(const auto& entry : arr.GetArray()) {
        require(entry.IsObject() && entry.HasMember("name") && entry["name"].IsString(),
                "effect entry missing string 'name'");
        parseEffectEntry(text(entry["name"]), entry, rootEffects, pendingEffects, pendingKeys,
                         result, stockEffects, stockKeys);
        }
      };

    auto processEffectsMap = [&](const Json& mapObj) {
      require(mapObj.IsObject(), "effects: expected object");
      for(auto it = mapObj.MemberBegin(); it != mapObj.MemberEnd(); ++it) {
        const std::string keyName = text(it->name);
        parseEffectEntry(keyName, it->value, rootEffects, pendingEffects, pendingKeys,
                         result, stockEffects, stockKeys);
        }
      };

    auto processTopLevelKeys = [&](const Json& keysVal) {
      if(keysVal.IsArray()) {
        for(const auto& entry : keysVal.GetArray()) {
          require(entry.IsObject() && entry.HasMember("name") && entry["name"].IsString(),
                  "emit key entry missing string 'name'");
          const std::string kname = canonicalName(text(entry["name"]));
          require(!kname.empty(), "empty emit key name");
          pendingKeys.insert_or_assign(kname, parseKeyObject(entry, kname, pendingKeys, result.keys, stockKeys));
          }
        }
      else if(keysVal.IsObject()) {
        for(auto it = keysVal.MemberBegin(); it != keysVal.MemberEnd(); ++it) {
          const std::string kname = canonicalName(text(it->name));
          require(!kname.empty(), "empty emit key name");
          pendingKeys.insert_or_assign(kname, parseKeyObject(it->value, kname, pendingKeys, result.keys, stockKeys));
          }
        }
      else {
        throw std::runtime_error("keys: expected array or object");
        }
      };

    if(doc.IsArray()) {
      processEffectsArray(doc);
      }
    else {
      require(doc.IsObject(), "expected JSON object or array");
      if(doc.HasMember("format")) {
        const auto& fmt = doc["format"];
        require((fmt.IsInt() && fmt.GetInt() == 1) || fmt.IsString(), "unsupported format");
        }
      if(doc.HasMember("effects")) {
        if(doc["effects"].IsArray())
          processEffectsArray(doc["effects"]);
        else
          processEffectsMap(doc["effects"]);
        if(doc.HasMember("keys"))
          processTopLevelKeys(doc["keys"]);
        }
      else if(doc.HasMember("keys")) {
        processTopLevelKeys(doc["keys"]);
        }
      else {
        for(auto it = doc.MemberBegin(); it != doc.MemberEnd(); ++it) {
          const std::string keyName = text(it->name);
          if((keyName == "format" || keyName == "version") && !it->value.IsObject())
            continue;
          parseEffectEntry(keyName, it->value, rootEffects, pendingEffects, pendingKeys,
                           result, stockEffects, stockKeys);
          }
        }
      }

    for(auto& [k, v] : pendingEffects) {
      rootEffects.insert(k);
      result.effects.insert_or_assign(k, std::move(v));
      }
    for(auto& [k, v] : pendingKeys)
      result.keys.insert_or_assign(k, std::move(v));
    }
  catch(const std::exception& error) {
    result.errors.push_back(FileUtil::pathToUtf8(file) + ": " + error.what());
    }
  }

} // namespace

std::string canonicalName(std::string_view name) {
  std::string out(name);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

Result load(const std::vector<fs::path>& contentRoots,
            const std::vector<fs::path>& dataRoots,
            const std::unordered_map<std::string, Def::EffectBase>* stockEffects,
            const std::unordered_map<std::string, Def::ParticleEffectEmitKey>* stockKeys,
            const std::vector<fs::path>& packageRoots,
            const fs::path& baseContentDir) {
  Result result;

  auto sameNormalizedPath = [](const fs::path& a, const fs::path& b) {
    if(a.empty() || b.empty())
      return false;
    return a.lexically_normal() == b.lexically_normal();
    };

  auto loadDataFile = [&](const fs::path& dataRoot, std::set<std::string>& rootEffects) {
    if(dataRoot.empty())
      return;
    const fs::path file = dataRoot / "visualfx.json";
    std::error_code ec;
    if(!fs::is_regular_file(file, ec) || ec)
      return;
    loadVfxFile(file, rootEffects, result, stockEffects, stockKeys);
    };

  auto loadContentDir = [&](const fs::path& contentRoot, std::set<std::string>& rootEffects) {
    if(contentRoot.empty())
      return;
    const fs::path directory = contentRoot / "vfx.d";
    std::error_code ec;
    if(!fs::is_directory(directory, ec) || ec)
      return;
    std::vector<fs::path> files;
    for(const auto& entry : fs::directory_iterator(directory, ec)) {
      if(ec)
        break;
      std::error_code fEc;
      if(entry.is_regular_file(fEc) && !fEc && entry.path().extension() == ".json")
        files.push_back(entry.path());
      }
    std::sort(files.begin(), files.end());
    for(const auto& file : files)
      loadVfxFile(file, rootEffects, result, stockEffects, stockKeys);
    };

  if(!packageRoots.empty()) {
    std::vector<bool> usedContent(contentRoots.size(), false);
    std::vector<bool> usedData(dataRoots.size(), false);

    auto markContent = [&](const fs::path& dir) {
      for(size_t i = 0; i < contentRoots.size(); ++i) {
        if(sameNormalizedPath(contentRoots[i], dir))
          usedContent[i] = true;
        }
      };
    auto markData = [&](const fs::path& dir) {
      for(size_t i = 0; i < dataRoots.size(); ++i) {
        if(sameNormalizedPath(dataRoots[i], dir))
          usedData[i] = true;
        }
      };

    if(!baseContentDir.empty()) {
      bool covered = false;
      for(const auto& pkg : packageRoots) {
        if(sameNormalizedPath(pkg, baseContentDir) || sameNormalizedPath(pkg / "content", baseContentDir)) {
          covered = true;
          break;
          }
        }
      if(!covered) {
        std::set<std::string> rootEffects;
        loadContentDir(baseContentDir, rootEffects);
        markContent(baseContentDir);
        }
      }

    std::error_code ec;
    for(const auto& pkgRoot : packageRoots) {
      if(pkgRoot.empty())
        continue;
      std::set<std::string> rootEffects;

      const fs::path pkgData = pkgRoot / "data";
      bool hasData = fs::is_directory(pkgData, ec) && !ec;
      for(size_t i = 0; !hasData && i < dataRoots.size(); ++i) {
        if(sameNormalizedPath(dataRoots[i], pkgData))
          hasData = true;
        }
      if(hasData) {
        loadDataFile(pkgData, rootEffects);
        markData(pkgData);
        }

      bool directContent = false;
      for(size_t i = 0; i < contentRoots.size(); ++i) {
        if(sameNormalizedPath(contentRoots[i], pkgRoot)) {
          directContent = true;
          break;
          }
        }
      if(directContent) {
        loadContentDir(pkgRoot, rootEffects);
        markContent(pkgRoot);
        }

      const fs::path pkgContent = pkgRoot / "content";
      bool hasContent = fs::is_directory(pkgContent, ec) && !ec;
      for(size_t i = 0; !hasContent && i < contentRoots.size(); ++i) {
        if(sameNormalizedPath(contentRoots[i], pkgContent))
          hasContent = true;
        }
      if(hasContent) {
        loadContentDir(pkgContent, rootEffects);
        markContent(pkgContent);
        }
      }

    for(size_t i = 0; i < contentRoots.size(); ++i) {
      if(!usedContent[i] && !contentRoots[i].empty()) {
        std::set<std::string> rootEffects;
        loadContentDir(contentRoots[i], rootEffects);
        }
      }
    for(size_t i = 0; i < dataRoots.size(); ++i) {
      if(!usedData[i] && !dataRoots[i].empty()) {
        std::set<std::string> rootEffects;
        loadDataFile(dataRoots[i], rootEffects);
        }
      }
    return result;
    }

  std::vector<bool> usedData(dataRoots.size(), false);
  for(const auto& contentRoot : contentRoots) {
    if(contentRoot.empty())
      continue;
    std::set<std::string> rootEffects;
    const fs::path pkgRoot = (contentRoot.filename() == "content") ? contentRoot.parent_path() : contentRoot;
    for(size_t i = 0; i < dataRoots.size(); ++i) {
      if(!usedData[i] && dataRoots[i].filename() == "data" && dataRoots[i].parent_path() == pkgRoot) {
        loadDataFile(dataRoots[i], rootEffects);
        usedData[i] = true;
        }
      }
    loadContentDir(contentRoot, rootEffects);
    }

  for(size_t i = 0; i < dataRoots.size(); ++i) {
    if(!usedData[i] && !dataRoots[i].empty()) {
      std::set<std::string> rootEffects;
      loadDataFile(dataRoots[i], rootEffects);
      }
    }

  return result;
  }

} // namespace VisualFxContent
