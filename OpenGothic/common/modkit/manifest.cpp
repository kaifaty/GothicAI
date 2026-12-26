#include "manifest.h"
#include "modversion.h"

#include <rapidjson/document.h>

#include <functional>
#include <map>
#include <queue>
#include <set>
#include <utility>

namespace modkit {
namespace {

bool isLowerIdentChar(char c) noexcept {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
  }

bool isLocalNameChar(char c) noexcept {
  return isLowerIdentChar(c) || c == '-' || c == '.' || c == '/';
  }

void readStringArray(const rapidjson::Value& obj, const char* field, std::vector<std::string>& out) {
  auto it = obj.FindMember(field);
  if(it == obj.MemberEnd() || !it->value.IsArray())
    return;
  for(const auto& el : it->value.GetArray()) {
    if(el.IsString())
      out.emplace_back(el.GetString(), el.GetStringLength());
    }
  }

bool isSafeRelativeModPath(std::string_view rel) noexcept {
  if(rel.empty())
    return false;
  if(rel.front() == '/' || rel.front() == '\\')
    return false;
  if(rel.size() >= 2 && rel[1] == ':')
    return false;
  if(rel.find('\\') != std::string_view::npos)
    return false;
  size_t pos = 0;
  while(pos < rel.size()) {
    size_t slash = rel.find('/', pos);
    if(slash == std::string_view::npos)
      slash = rel.size();
    const std::string_view seg = rel.substr(pos, slash - pos);
    if(seg == "..")
      return false;
    pos = slash + 1;
    }
  return true;
  }

bool readSafePathArray(const rapidjson::Value& obj, const char* field,
                       std::vector<std::string>& out, std::string& error) {
  auto it = obj.FindMember(field);
  if(it == obj.MemberEnd())
    return true;
  if(!it->value.IsArray()) {
    error = std::string("mod.json field '") + field + "' must be an array";
    return false;
    }
  for(const auto& el : it->value.GetArray()) {
    if(!el.IsString()) {
      error = std::string("mod.json field '") + field + "' entries must be strings";
      return false;
      }
    const std::string_view rel(el.GetString(), el.GetStringLength());
    if(!isSafeRelativeModPath(rel)) {
      error = std::string("mod.json unsafe path in '") + field + "': '" + std::string(rel) + "'";
      return false;
      }
    out.emplace_back(rel);
    }
  return true;
  }

} // namespace

bool isValidNamespace(std::string_view ns) noexcept {
  if(ns.empty() || ns.size() > 64)
    return false;
  if(!(ns.front() >= 'a' && ns.front() <= 'z'))
    return false;
  for(char c : ns) {
    if(!isLowerIdentChar(c))
      return false;
    }
  return true;
  }

bool isValidCanonicalId(std::string_view id) noexcept {
  const size_t colon = id.find(':');
  if(colon == std::string_view::npos || colon == 0 || colon + 1 >= id.size())
    return false;
  if(id.find(':', colon + 1) != std::string_view::npos)
    return false;
  const std::string_view ns   = id.substr(0, colon);
  const std::string_view name = id.substr(colon + 1);
  if(!isValidNamespace(ns) || name.size() > 128)
    return false;
  for(char c : name) {
    if(!isLocalNameChar(c))
      return false;
    }
  return true;
  }

bool isCompatibleSdkApi(std::string_view sdkApi) noexcept {
  if(sdkApi.starts_with('^')) sdkApi.remove_prefix(1);
  return sdkApi=="4.0" || sdkApi=="4.0.0";
  }

bool parseManifestJson(std::string_view jsonText, ModManifest& out, std::string& error) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid mod.json: expected JSON object";
    return false;
    }
  auto idIt = doc.FindMember("id");
  if(idIt == doc.MemberEnd() || !idIt->value.IsString()) {
    error = "mod.json missing string field 'id'";
    return false;
    }
  out = ModManifest{};
  out.id.assign(idIt->value.GetString(), idIt->value.GetStringLength());
  if(!isValidNamespace(out.id)) {
    error = "Invalid mod id '" + out.id + "': must match [a-z][a-z0-9_]*";
    return false;
    }
  if(auto it = doc.FindMember("version"); it != doc.MemberEnd() && it->value.IsString())
    out.version.assign(it->value.GetString(), it->value.GetStringLength());
  else {
    error = "mod.json missing string field 'version'";
    return false;
    }
  if(auto it = doc.FindMember("title"); it != doc.MemberEnd() && it->value.IsString())
    out.title.assign(it->value.GetString(), it->value.GetStringLength());
  else if(auto it2 = doc.FindMember("name"); it2 != doc.MemberEnd() && it2->value.IsString())
    out.title.assign(it2->value.GetString(), it2->value.GetStringLength());

  if(auto it = doc.FindMember("kind"); it != doc.MemberEnd()) {
    if(!it->value.IsString()) {
      error = "mod.json field 'kind' must be a string ('mod' or 'game')";
      return false;
      }
    const std::string_view k(it->value.GetString(), it->value.GetStringLength());
    if(k == "mod")
      out.kind = ModKind::Mod;
    else if(k == "game")
      out.kind = ModKind::Game;
    else {
      error = "mod.json invalid 'kind': expected 'mod' or 'game', got '" + std::string(k) + "'";
      return false;
      }
    }

  if(auto it = doc.FindMember("game"); it != doc.MemberEnd()) {
    if(!it->value.IsObject()) {
      error = "mod.json field 'game' must be an object";
      return false;
      }
    GameEntryConfig cfg;
    const auto& g = it->value;
    if(auto m = g.FindMember("title"); m != g.MemberEnd() && m->value.IsString())
      cfg.title.assign(m->value.GetString(), m->value.GetStringLength());
    if(auto m = g.FindMember("entry_world"); m != g.MemberEnd() && m->value.IsString())
      cfg.entryWorld.assign(m->value.GetString(), m->value.GetStringLength());
    if(auto m = g.FindMember("start_waypoint"); m != g.MemberEnd() && m->value.IsString())
      cfg.startWaypoint.assign(m->value.GetString(), m->value.GetStringLength());
    if(auto m = g.FindMember("player_archetype"); m != g.MemberEnd() && m->value.IsString() && m->value.GetStringLength() > 0) {
      cfg.playerArchetype.assign(m->value.GetString(), m->value.GetStringLength());
      }
    if(auto m = g.FindMember("rules"); m != g.MemberEnd() && m->value.IsString())
      cfg.rulesFile.assign(m->value.GetString(), m->value.GetStringLength());
    if(auto m = g.FindMember("ai_pack"); m != g.MemberEnd() && m->value.IsString())
      cfg.aiPack.assign(m->value.GetString(), m->value.GetStringLength());
    if(cfg.title.empty())
      cfg.title = !out.title.empty() ? out.title : out.id;
    out.game = std::move(cfg);
    }

  if(out.kind == ModKind::Game) {
    if(!out.game || out.game->entryWorld.empty()) {
      error = "mod.json with kind='game' requires game.entry_world";
      return false;
      }
    }

  if(auto it=doc.FindMember("sdk_api");it!=doc.MemberEnd() && it->value.IsString())
    out.sdkApi.assign(it->value.GetString(),it->value.GetStringLength());
  if(!isCompatibleSdkApi(out.sdkApi)) {
    error = out.id+": unsupported sdk_api '"+(out.sdkApi.empty() ? "missing" : out.sdkApi)+"' (required 4.0)";
    return false;
    }
  if(auto it = doc.FindMember("state_schema"); it != doc.MemberEnd() && it->value.IsUint())
    out.stateSchema = it->value.GetUint();

  if(auto it = doc.FindMember("dependencies"); it != doc.MemberEnd()) {
    if(it->value.IsObject()) {
      for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
        std::string dep(m->name.GetString(), m->name.GetStringLength());
        const std::string_view range = m->value.IsString() ?
          std::string_view(m->value.GetString(), m->value.GetStringLength()) : std::string_view{};
        if(!isVersionRange(range)) {
          error = out.id + ": invalid version '" + std::string(range) + "' of dependency '" + dep +
                  "' (expected \"*\", \"1.2.3\", \"^1.2\" or \">=1.2\")";
          return false;
          }
        out.dependencies.push_back(dep);
        out.dependencyRanges.insert_or_assign(std::move(dep), std::string(range));
        }
      } else if(it->value.IsArray()) {
      readStringArray(doc, "dependencies", out.dependencies);
      }
    }
  readStringArray(doc, "load_after", out.loadAfter);
  readStringArray(doc, "conflicts", out.conflicts);
  readStringArray(doc, "permissions", out.permissions);
  if(!readSafePathArray(doc, "data", out.dataFiles, error))
    return false;
  if(!readSafePathArray(doc, "ui", out.uiFiles, error))
    return false;
  if(!readSafePathArray(doc, "patches", out.patchFiles, error))
    return false;
  if(!readSafePathArray(doc, "scripts", out.scripts, error))
    return false;
  return true;
  }

bool resolveLoadOrder(const std::vector<ModManifest>& mods,
                      std::vector<ModManifest>& outOrdered,
                      std::string& error, std::string_view basePackage) {
  outOrdered.clear();
  std::map<std::string, size_t> byId;
  for(size_t i = 0; i < mods.size(); ++i) {
    if(!isValidNamespace(mods[i].id)) {
      error = "Invalid mod id: " + mods[i].id;
      return false;
      }
    if(!byId.emplace(mods[i].id, i).second) {
      error = "Duplicate mod id: " + mods[i].id;
      return false;
      }
    }

  // Check hard dependencies and conflicts.
  for(const auto& m : mods) {
    for(const auto& dep : m.dependencies) {
      const auto range = m.dependencyRanges.find(dep);
      const auto needs = range == m.dependencyRanges.end() ? std::string() : " version " + range->second;
      const auto found = byId.find(dep);
      if(found == byId.end()) {
        error = "Mod '" + m.id + "' requires missing dependency '" + dep + "'" + needs;
        return false;
        }
      const auto& installed = mods[found->second].version;
      if(range != m.dependencyRanges.end() && !versionSatisfies(installed, range->second)) {
        error = "Mod '" + m.id + "' " + m.version + " requires '" + dep + "'" + needs +
                ", installed version is " + installed;
        return false;
        }
      }
    for(const auto& c : m.conflicts) {
      if(byId.find(c) != byId.end()) {
        error = "Mod '" + m.id + "' conflicts with active mod '" + c + "'";
        return false;
        }
      }
    }

  // Build directed graph: edge u -> v means u must load before v.
  std::vector<std::set<size_t>> adj(mods.size());
  std::vector<size_t> indeg(mods.size(), 0);
  auto addEdge = [&](size_t u, size_t v) {
    if(u != v && adj[u].insert(v).second)
      indeg[v]++;
    };

  std::optional<size_t> gameIdx;
  for(size_t i = 0; i < mods.size(); ++i) {
    if(mods[i].kind == ModKind::Game) {
      if(gameIdx.has_value()) {
        error = "Multiple game packages active simultaneously: '" + mods[*gameIdx].id + "' and '" + mods[i].id + "'";
        return false;
        }
      gameIdx = i;
      }
    }

  auto baseIt = byId.find(std::string(basePackage));
  for(size_t i = 0; i < mods.size(); ++i) {
    if(baseIt != byId.end() && i != baseIt->second)
      addEdge(baseIt->second, i);
    if(gameIdx.has_value() && i != *gameIdx)
      addEdge(*gameIdx, i);
    for(const auto& dep : mods[i].dependencies)
      addEdge(byId.at(dep), i);
    for(const auto& after : mods[i].loadAfter) {
      if(auto it = byId.find(after); it != byId.end())
        addEdge(it->second, i);
      }
    }

  // Min-heap keyed by mod id for deterministic lexicographical tie-breaking.
  struct Ready {
    std::string id;
    size_t      idx;
    bool operator>(const Ready& o) const { return id > o.id; }
    };
  std::priority_queue<Ready, std::vector<Ready>, std::greater<Ready>> ready;
  for(size_t i = 0; i < mods.size(); ++i) {
    if(indeg[i] == 0)
      ready.push({mods[i].id, i});
    }

  while(!ready.empty()) {
    const auto cur = ready.top();
    ready.pop();
    outOrdered.push_back(mods[cur.idx]);
    for(size_t next : adj[cur.idx]) {
      if(--indeg[next] == 0)
        ready.push({mods[next].id, next});
      }
    }

  if(outOrdered.size() != mods.size()) {
    error = "Cyclic mod dependency or load_after ordering detected";
    outOrdered.clear();
    return false;
    }
  return true;
  }

} // namespace modkit
