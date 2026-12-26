#include "contentregistry.h"
#include "contentregistry_internal.h"
#include "modversion.h"

#include "game/rpgvocabulary.h"
#include "world/records/guildrecord.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <queue>
#include <set>

namespace modkit {

namespace {

using detail::categoryItemFlags;
using detail::categoryMainFlag;
using detail::findWithAlias;
using detail::parseAttrCode;
using detail::parseDamageIndex;
using detail::parseItemFlagMask;
using detail::worldPlace;

bool isLowerIdentChar(char c) noexcept {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
  }

bool isLocalNameChar(char c) noexcept {
  return isLowerIdentChar(c) || c == '-' || c == '.' || c == '/';
  }

std::string itemKey(std::string_view game, std::string_view idOrSymbol) {
  if(idOrSymbol.find(':') != std::string_view::npos)
    return detail::toLowerAscii(idOrSymbol);
  return std::string(game) + ":" + detail::toLowerAscii(idOrSymbol);
  }

bool parseItemEffectsSection(const rapidjson::Value& src, ItemEffectsDef& effects, std::string& error) {
  if(auto it = src.FindMember("use_effects"); it != src.MemberEnd()) {
    if(!it->value.IsArray()) {
      error = "Field 'use_effects' must be an array";
      return false;
      }
    for(const auto& el : it->value.GetArray()) {
      ItemUseEffectDef ue;
      if(!detail::parseUseEffectObj(el, ue, false, {}, error))
        return false;
      if(effects.hotkeyGroup.empty() && !ue.hotkeyGroup.empty()) {
        effects.hotkeyGroup    = ue.hotkeyGroup;
        effects.hotkeyPriority = ue.hotkeyPriority;
        }
      effects.useEffects.push_back(std::move(ue));
      }
    }
  auto parseEquipArr = [&](const char* key, std::vector<ItemEquipEffectDef>& dst) -> bool {
    if(auto it = src.FindMember(key); it != src.MemberEnd()) {
      if(!it->value.IsArray()) {
        error = std::string("Field '") + key + "' must be an array";
        return false;
        }
      for(const auto& el : it->value.GetArray()) {
        ItemEquipEffectDef ef;
        if(!detail::parseEquipEffectObj(el, ef, false, {}, error))
          return false;
        dst.push_back(std::move(ef));
        }
      }
    return true;
    };
  if(!parseEquipArr("equip_effects", effects.equipEffects))
    return false;
  if(!parseEquipArr("unequip_effects", effects.unequipEffects))
    return false;
  auto setIt = src.FindMember("armor_set");
  if(setIt == src.MemberEnd())
    setIt = src.FindMember("item_set");
  if(setIt != src.MemberEnd()) {
    ItemSetDef s;
    if(!detail::parseArmorSetObj(setIt->value, s, false, {}, error))
      return false;
    effects.armorSet = std::move(s);
    }
  if(auto it = src.FindMember("document"); it != src.MemberEnd()) {
    ItemDocumentDef d;
    if(!detail::parseDocumentObj(it->value, d, false, {}, error))
      return false;
    effects.document = std::move(d);
    }
  if(auto it = src.FindMember("map_preset"); it != src.MemberEnd()) {
    ItemMapPresetDef mp;
    if(!detail::parseMapPresetObj(it->value, mp, false, {}, error))
      return false;
    effects.mapPreset = std::move(mp);
    }
  if(auto it = src.FindMember("on_use_script"); it != src.MemberEnd() && it->value.IsString())
    effects.onUseScript.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = src.FindMember("on_equip_script"); it != src.MemberEnd() && it->value.IsString())
    effects.onEquipScript.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = src.FindMember("on_unequip_script"); it != src.MemberEnd() && it->value.IsString())
    effects.onUnequipScript.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = src.FindMember("hotkey_group"); it != src.MemberEnd() && it->value.IsString())
    effects.hotkeyGroup.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = src.FindMember("hotkey_priority"); it != src.MemberEnd() && it->value.IsInt())
    effects.hotkeyPriority = it->value.GetInt();
  return true;
  }

bool parsePropsObject(const rapidjson::Value& v, ItemInstanceProps& out, std::string& error) {
  if(!v.IsObject()) {
    error = "default_props must be an object";
    return false;
    }
  if(auto it = v.FindMember("quality"); it != v.MemberEnd()) {
    if(!it->value.IsNumber()) { error = "default_props.quality must be a number"; return false; }
    out.quality = float(it->value.GetDouble());
    }
  if(auto it = v.FindMember("durability"); it != v.MemberEnd()) {
    if(!it->value.IsNumber()) { error = "default_props.durability must be a number"; return false; }
    out.durability = float(it->value.GetDouble());
    }
  if(auto it = v.FindMember("max_durability"); it != v.MemberEnd()) {
    if(!it->value.IsNumber()) { error = "default_props.max_durability must be a number"; return false; }
    out.maxDurability = float(it->value.GetDouble());
    }
  if(auto it = v.FindMember("temperature"); it != v.MemberEnd()) {
    if(!it->value.IsNumber()) { error = "default_props.temperature must be a number"; return false; }
    out.temperature = float(it->value.GetDouble());
    }
  if(auto it = v.FindMember("unique"); it != v.MemberEnd()) {
    if(!it->value.IsBool()) { error = "default_props.unique must be a boolean"; return false; }
    out.unique = it->value.GetBool();
    }
  if(auto it = v.FindMember("custom"); it != v.MemberEnd()) {
    if(!it->value.IsObject()) { error = "default_props.custom must be an object"; return false; }
    for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
      std::string key(m->name.GetString(), m->name.GetStringLength());
      if(m->value.IsBool())
        out.custom.emplace(std::move(key), m->value.GetBool());
      else if(m->value.IsInt64())
        out.custom.emplace(std::move(key), m->value.GetInt64());
      else if(m->value.IsNumber())
        out.custom.emplace(std::move(key), m->value.GetDouble());
      else if(m->value.IsString())
        out.custom.emplace(std::move(key), std::string(m->value.GetString(), m->value.GetStringLength()));
      else {
        error = "default_props.custom." + key + " must be scalar (int, float, bool, string)";
        return false;
        }
      }
    }
  return true;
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

bool isFieldPrefixConflict(std::string_view parent, std::string_view child) noexcept {
  if(child.size() <= parent.size() || child.compare(0, parent.size(), parent) != 0)
    return false;
  const char next = child[parent.size()];
  return next == '.' || next == '[';
  }

bool fieldsConflict(std::string_view a, std::string_view b) noexcept {
  return a == b || a == "*" || b == "*" ||
         isFieldPrefixConflict(a, b) || isFieldPrefixConflict(b, a);
  }

} // namespace

std::string ContentRegistry::canonicalAliasId(std::string_view id) {
  static constexpr std::string_view kLegacy = "gothic:";
  static constexpr std::string_view kBase   = "base_gothic:";
  if(id.size() > kLegacy.size() && id.compare(0, kLegacy.size(), kLegacy) == 0)
    return std::string(kBase) + std::string(id.substr(kLegacy.size()));
  if(id.size() > kBase.size() && id.compare(0, kBase.size(), kBase) == 0)
    return std::string(kLegacy) + std::string(id.substr(kBase.size()));
  return {};
  }

std::string ContentRegistry::resolveCanonicalId(std::string_view id) const {
  auto existsExact = [&](std::string_view candidate) -> bool {
    if(candidate.empty())
      return false;
    return itemsById.find(candidate)      != itemsById.end()
        || recipesById.find(candidate)    != recipesById.end()
        || questsById.find(candidate)     != questsById.end()
        || dialogsById.find(candidate)    != dialogsById.end()
        || factionsById.find(candidate)   != factionsById.end()
        || worldsById.find(candidate)     != worldsById.end()
        || npcsById.find(candidate)       != npcsById.end()
        || mobsById.find(candidate)       != mobsById.end()
        || spellsById.find(candidate)     != spellsById.end()
        || statusesById.find(candidate)   != statusesById.end()
        || tradesById.find(candidate)     != tradesById.end()
        || trophiesById.find(candidate)   != trophiesById.end()
        || placementsById.find(candidate) != placementsById.end()
        || routinesById.find(candidate)   != routinesById.end()
        || activitiesById.find(candidate) != activitiesById.end()
        || stringsById.find(candidate)    != stringsById.end()
        || uiScreensById.find(candidate)  != uiScreensById.end()
        || uiThemesById.find(candidate)   != uiThemesById.end()
        || (hasRulesDef && candidate == activeRulesDef.id);
    };
  if(existsExact(id))
    return std::string(id);
  if(const auto alias = canonicalAliasId(id); existsExact(alias))
    return alias;
  return std::string(id);
  }

bool ContentRegistry::isValidNamespace(std::string_view ns) noexcept {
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

bool ContentRegistry::isValidCanonicalId(std::string_view id) noexcept {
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

bool ContentRegistry::isCompatibleSdkApi(std::string_view sdkApi) noexcept {
  if(sdkApi.starts_with('^')) sdkApi.remove_prefix(1);
  return sdkApi=="4.0" || sdkApi=="4.0.0";
  }

std::string_view ContentRegistry::namespaceOf(std::string_view id) noexcept {
  const size_t colon = id.find(':');
  return colon == std::string_view::npos ? std::string_view{} : id.substr(0, colon);
  }

bool ContentRegistry::parseManifestJson(std::string_view jsonText, ModManifest& out, std::string& error) {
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
    // SDK v4 treats both an omitted archetype and an empty string as the RPG default.
    if(auto m = g.FindMember("player_archetype"); m != g.MemberEnd() && m->value.IsString() && m->value.GetStringLength() > 0) {
      cfg.playerArchetype.assign(m->value.GetString(), m->value.GetStringLength());
      if(cfg.playerArchetype == "@none")
        cfg.playerArchetype.clear();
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

bool ContentRegistry::resolveLoadOrder(const std::vector<ModManifest>& mods,
                                       std::vector<ModManifest>& outOrdered,
                                       std::string& error) {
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

  auto baseIt = byId.find("base_gothic");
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

bool ContentRegistry::registerStockItem(std::string canonicalId, uint32_t fixedId, ItemRecord record, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(canonicalId)) {
    error = "Invalid stock item canonical ID: " + canonicalId;
    return false;
    }
  if(itemsById.find(canonicalId) != itemsById.end()) {
    error = "Duplicate item ID: " + canonicalId;
    return false;
    }
  if(const auto alias = canonicalAliasId(canonicalId); !alias.empty() && itemsById.find(alias) != itemsById.end()) {
    error = "Duplicate item alias ID: " + canonicalId;
    return false;
    }
  if(itemByRuntime.find(fixedId) != itemByRuntime.end()) {
    error = "Duplicate stock item runtime ID: " + std::to_string(fixedId);
    return false;
    }
  ItemArchetype def;
  def.id        = std::move(canonicalId);
  def.runtimeId = fixedId;
  def.record    = std::move(record);
  def.ownerMod  = std::string(namespaceOf(def.id));
  auto [insIt, inserted] = itemsById.emplace(def.id, std::move(def));
  if(inserted)
    itemByRuntime.emplace(fixedId, &insIt->second);
  return true;
  }

bool ContentRegistry::registerItem(ItemArchetype def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid item canonical ID: " + def.id;
    return false;
    }
  const auto ns = namespaceOf(def.id);
  if(!def.ownerMod.empty() && ns != def.ownerMod) {
    error = "Mod '" + def.ownerMod + "' cannot declare item '" + def.id + "' in foreign namespace";
    return false;
    }
  if(itemsById.find(def.id) != itemsById.end()) {
    error = "Duplicate item ID: " + def.id;
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && itemsById.find(alias) != itemsById.end()) {
    error = "Duplicate item alias ID: " + def.id;
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  if(!def.stackable) {
    if(!def.defaultProps.has_value())
      def.defaultProps = ItemInstanceProps{};
    def.defaultProps->unique = true;
    }
  while(itemByRuntime.find(nextModItemId) != itemByRuntime.end())
    ++nextModItemId;
  const uint32_t rtId = nextModItemId++;
  def.runtimeId = rtId;
  noteDefinition(ReloadDomain::Item, def.id, {}, &def.effects);
  auto [insIt, inserted] = itemsById.emplace(def.id, std::move(def));
  if(inserted)
    itemByRuntime.emplace(rtId, &insIt->second);
  return true;
  }

bool ContentRegistry::registerRecipe(RecipeDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid recipe canonical ID: " + def.id;
    return false;
    }
  const auto ns = namespaceOf(def.id);
  if(!def.ownerMod.empty() && ns != def.ownerMod) {
    error = "Mod '" + def.ownerMod + "' cannot declare recipe '" + def.id + "' in foreign namespace";
    return false;
    }
  if(recipesById.find(def.id) != recipesById.end()) {
    error = "Duplicate recipe ID: " + def.id;
    return false;
    }
  if(def.stationScheme.empty()) {
    error = "Recipe '" + def.id + "' missing station_scheme";
    return false;
    }
  if(def.outputs.empty()) {
    error = "Recipe '" + def.id + "' must produce at least one output";
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  recipesById.emplace(def.id, std::move(def));
  return true;
  }

void ContentRegistry::registerStockBase() {
  if(frozen)
    return;
  struct BaseFaction { const char* id; const char* name; const char* desc; };
  static constexpr BaseFaction kBaseFactions[] = {
    {"gothic:citizens",    "Citizens of Khorinis", "Artisans, merchants and townsfolk of Khorinis."},
    {"gothic:blacksmiths", "Smiths Guild",         "Master blacksmiths and forge apprentices."},
    {"gothic:militia",     "City Militia",         "Town watch and militia of Khorinis."},
    {"gothic:paladins",    "Order of Paladins",    "The King's paladins stationed in Khorinis."},
    {"gothic:mercenaries", "Onar's Mercenaries",   "Lee's mercenaries defending Onar's farm."},
    {"gothic:fire_mages",  "Circle of Fire",       "Magicians of Innos at the Monastery."},
    {"gothic:water_mages", "Circle of Water",      "Adanos mages researching the ancient ruins."},
    {"gothic:bandits",     "Bandits",              "Outlaws roaming the wilds of Khorinis."},
    };
  for(const auto& f : kBaseFactions) {
    if(factionsById.find(f.id) != factionsById.end())
      continue;
    FactionDef def;
    def.id          = f.id;
    def.name        = f.name;
    def.description = f.desc;
    def.ownerMod    = "gothic";
    factionsById.emplace(def.id, std::move(def));
    }
  }

bool ContentRegistry::registerQuest(QuestDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid quest canonical ID: " + def.id;
    return false;
    }
  const auto ns = namespaceOf(def.id);
  if(!def.ownerMod.empty() && ns != def.ownerMod) {
    error = "Mod '" + def.ownerMod + "' cannot declare quest '" + def.id + "' in foreign namespace";
    return false;
    }
  if(questsById.find(def.id) != questsById.end()) {
    error = "Duplicate quest ID: " + def.id;
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  if(def.title.empty())
    def.title = def.id;
  questsById.emplace(def.id, std::move(def));
  return true;
  }

bool ContentRegistry::registerDialog(DialogDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid dialog canonical ID: " + def.id;
    return false;
    }
  const auto ns = namespaceOf(def.id);
  if(!def.ownerMod.empty() && ns != def.ownerMod) {
    error = "Mod '" + def.ownerMod + "' cannot declare dialog '" + def.id + "' in foreign namespace";
    return false;
    }
  if(dialogsById.find(def.id) != dialogsById.end()) {
    error = "Duplicate dialog ID: " + def.id;
    return false;
    }
  if(def.npc.empty()) {
    error = "Dialog '" + def.id + "' missing 'npc'";
    return false;
    }
  def.npc = detail::toUpperAscii(def.npc);
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  if(def.title.empty())
    def.title = def.id;
  dialogsById.emplace(def.id, std::move(def));
  return true;
  }

bool ContentRegistry::registerFaction(FactionDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid faction canonical ID: " + def.id;
    return false;
    }
  const auto ns = namespaceOf(def.id);
  if(!def.ownerMod.empty() && ns != def.ownerMod) {
    error = "Mod '" + def.ownerMod + "' cannot declare faction '" + def.id + "' in foreign namespace";
    return false;
    }
  if(factionsById.find(def.id) != factionsById.end()) {
    error = "Duplicate faction ID: " + def.id;
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty()) {
    if(auto it = factionsById.find(alias); it != factionsById.end()) {
      if(it->second.ownerMod == "gothic" && (def.ownerMod == "base_gothic" || namespaceOf(def.id) == "base_gothic")) {
        factionsById.erase(it);
        } else {
        error = "Duplicate faction alias ID: " + def.id;
        return false;
        }
      }
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(ns);
  if(def.name.empty())
    def.name = def.id;
  factionsById.emplace(def.id, std::move(def));
  return true;
  }

bool ContentRegistry::loadDataJson(const std::string& modId, std::string_view jsonText, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid data JSON for mod '" + modId + "'";
    return false;
    }

  if(auto itemsIt = doc.FindMember("items"); itemsIt != doc.MemberEnd()) {
    if(!itemsIt->value.IsArray()) {
      error = "Field 'items' must be an array";
      return false;
      }
    for(const auto& itVal : itemsIt->value.GetArray()) {
      if(!itVal.IsObject()) {
        error = "Each item entry must be an object";
        return false;
        }
      auto idIt = itVal.FindMember("id");
      if(idIt == itVal.MemberEnd() || !idIt->value.IsString()) {
        error = "Item entry missing string 'id'";
        return false;
        }
      ItemArchetype def;
      def.id.assign(idIt->value.GetString(), idIt->value.GetStringLength());
      def.ownerMod = modId;
      if(auto it = itVal.FindMember("name"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.name.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = itVal.FindMember("name_id"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.name_id.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = itVal.FindMember("description"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.description.assign(it->value.GetString(), it->value.GetStringLength());
      else
        def.record.description = def.record.name;
      if(auto it = itVal.FindMember("visual"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.visual.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = itVal.FindMember("visual_change"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.visual_change.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = itVal.FindMember("effect"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.effect.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = itVal.FindMember("scheme_name"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.scheme_name.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = itVal.FindMember("base_value"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.value = it->value.GetInt();
      else if(auto it2 = itVal.FindMember("value"); it2 != itVal.MemberEnd() && it2->value.IsInt())
        def.record.value = it2->value.GetInt();
      if(auto it = itVal.FindMember("category"); it != itVal.MemberEnd() && it->value.IsString()) {
        const std::string_view cat(it->value.GetString(), it->value.GetStringLength());
        def.record.main_flag = categoryMainFlag(cat);
        def.record.flags     = categoryItemFlags(cat);
        if(cat == "weapon_1h" || cat == "melee") {
          def.record.range    = 90;
          def.record.material = 2; // MAT_METAL
          } else if(cat == "weapon_2h") {
          def.record.range    = 110;
          def.record.material = 2; // MAT_METAL
          } else if(cat == "armor") {
          def.record.material = 2; // MAT_METAL
          }
        }
      if(auto it = itVal.FindMember("main_flag"); it != itVal.MemberEnd()) {
        if(it->value.IsInt())
          def.record.main_flag = it->value.GetInt();
        else if(it->value.IsUint())
          def.record.main_flag = static_cast<int32_t>(it->value.GetUint());
        }
      if(auto it = itVal.FindMember("flags"); it != itVal.MemberEnd()) {
        bool flagOk = true;
        const uint32_t parsedFlags = parseItemFlagMask(it->value, flagOk);
        if(!flagOk) {
          error = "Item '" + def.id + "' field 'flags' must be uint, string, or array";
          return false;
          }
        def.record.flags = ItemFlag(parsedFlags);
        }
      if(auto it = itVal.FindMember("range"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.range = it->value.GetInt();
      if(auto it = itVal.FindMember("material"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.material = it->value.GetInt();
      if(auto it = itVal.FindMember("weight"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.weight = it->value.GetInt();
      if(auto it = itVal.FindMember("hp"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.hp = it->value.GetInt();
      if(auto it = itVal.FindMember("hp_max"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.hp_max = it->value.GetInt();
      if(auto it = itVal.FindMember("wear"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.wear = it->value.GetInt();
      if(auto it = itVal.FindMember("nutrition"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.nutrition = it->value.GetInt();
      if(auto it = itVal.FindMember("munition"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.munition = it->value.GetInt();
      if(auto it = itVal.FindMember("spell"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.spell = it->value.GetInt();
      if(auto it = itVal.FindMember("mag_circle"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.mag_circle = it->value.GetInt();
      if(auto it = itVal.FindMember("visual_skin"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.visual_skin = it->value.GetInt();
      if(auto it = itVal.FindMember("owner"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.owner = it->value.GetInt();
      if(auto it = itVal.FindMember("owner_guild"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.owner_guild = it->value.GetInt();
      if(auto it = itVal.FindMember("disguise_guild"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.disguise_guild = it->value.GetInt();
      if(auto it = itVal.FindMember("magic"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.magic = it->value.GetInt();
      if(auto it = itVal.FindMember("on_equip"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.on_equip = it->value.GetInt();
      if(auto it = itVal.FindMember("on_unequip"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.on_unequip = it->value.GetInt();
      if(auto it = itVal.FindMember("inv_zbias"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.inv_zbias = it->value.GetInt();
      if(auto it = itVal.FindMember("inv_rot_x"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.inv_rot_x = it->value.GetInt();
      if(auto it = itVal.FindMember("inv_rot_y"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.inv_rot_y = it->value.GetInt();
      if(auto it = itVal.FindMember("inv_rot_z"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.inv_rot_z = it->value.GetInt();
      if(auto it = itVal.FindMember("inv_animate"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.inv_animate = it->value.GetInt();
      if(auto it = itVal.FindMember("on_state"); it != itVal.MemberEnd() && it->value.IsArray()) {
        const auto arr = it->value.GetArray();
        for(rapidjson::SizeType i = 0; i < arr.Size() && i < ItemRecord::state_count; ++i) {
          if(arr[i].IsInt())
            def.record.on_state[i] = arr[i].GetInt();
          else if(arr[i].IsString())
            def.onStateNames[i].assign(arr[i].GetString(), arr[i].GetStringLength());
          }
        }
      if(auto it = itVal.FindMember("damage"); it != itVal.MemberEnd() && it->value.IsObject()) {
        int32_t total = 0;
        int32_t mask  = 0;
        auto addDmg = [&](const char* key, uint32_t idx) {
          if(auto d = it->value.FindMember(key); d != it->value.MemberEnd() && d->value.IsInt()) {
            const int32_t val = d->value.GetInt();
            if(val > 0) {
              def.record.damage[idx] = val;
              total += val;
              mask  |= int32_t(1u << idx);
              }
            }
          };
        addDmg("barrier", DamageType::BARRIER);
        addDmg("blunt",   DamageType::BLUNT);
        addDmg("edge",    DamageType::EDGE);
        addDmg("fire",    DamageType::FIRE);
        addDmg("fly",     DamageType::FLY);
        addDmg("magic",   DamageType::MAGIC);
        addDmg("point",   DamageType::POINT);
        addDmg("fall",    DamageType::FALL);
        def.record.damage_total = total;
        def.record.damage_type  = mask;
        }
      if(auto it = itVal.FindMember("damage_total"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.damage_total = it->value.GetInt();
      if(auto it = itVal.FindMember("damage_type"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.damage_type = it->value.GetInt();
      if(auto it = itVal.FindMember("protection"); it != itVal.MemberEnd()) {
        if(it->value.IsObject()) {
          for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
            uint32_t pIdx = 0;
            if(parseDamageIndex(std::string_view(m->name.GetString(), m->name.GetStringLength()), pIdx) &&
               m->value.IsInt())
              def.record.protection[pIdx] = m->value.GetInt();
            }
          } else if(it->value.IsArray()) {
          const auto arr = it->value.GetArray();
          for(rapidjson::SizeType i = 0; i < arr.Size() && i < DamageType::NUM; ++i) {
            if(arr[i].IsInt())
              def.record.protection[i] = arr[i].GetInt();
            }
          }
        }
      auto readCondAtr = [&](const char* key, int32_t (&dst)[ItemRecord::condition_count]) {
        if(auto it = itVal.FindMember(key); it != itVal.MemberEnd() && it->value.IsArray()) {
          const auto arr = it->value.GetArray();
          for(rapidjson::SizeType i = 0; i < arr.Size() && i < ItemRecord::condition_count; ++i)
            parseAttrCode(arr[i], dst[i]);
          }
        };
      auto readCondVal = [&](const char* key, int32_t (&dst)[ItemRecord::condition_count]) {
        if(auto it = itVal.FindMember(key); it != itVal.MemberEnd() && it->value.IsArray()) {
          const auto arr = it->value.GetArray();
          for(rapidjson::SizeType i = 0; i < arr.Size() && i < ItemRecord::condition_count; ++i) {
            if(arr[i].IsInt())
              dst[i] = arr[i].GetInt();
            }
          }
        };
      readCondAtr("cond_atr", def.record.cond_atr);
      readCondVal("cond_value", def.record.cond_value);
      readCondAtr("change_atr", def.record.change_atr);
      readCondVal("change_value", def.record.change_value);
      if(auto it = itVal.FindMember("text"); it != itVal.MemberEnd()) {
        if(it->value.IsArray()) {
          const auto arr = it->value.GetArray();
          for(rapidjson::SizeType i = 0; i < arr.Size() && i < ItemRecord::text_count; ++i) {
            if(arr[i].IsString())
              def.record.text[i].assign(arr[i].GetString(), arr[i].GetStringLength());
            }
          } else if(it->value.IsObject()) {
          for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
            const std::string_view mk(m->name.GetString(), m->name.GetStringLength());
            if(mk.size() == 1 && mk[0] >= '0' && mk[0] < char('0' + ItemRecord::text_count) && m->value.IsString())
              def.record.text[size_t(mk[0] - '0')].assign(m->value.GetString(), m->value.GetStringLength());
            }
          }
        }
      if(auto it = itVal.FindMember("count"); it != itVal.MemberEnd() && it->value.IsArray()) {
        const auto arr = it->value.GetArray();
        for(rapidjson::SizeType i = 0; i < arr.Size() && i < ItemRecord::text_count; ++i) {
          if(arr[i].IsInt())
            def.record.count[i] = arr[i].GetInt();
          }
        }
      if(auto it = itVal.FindMember("stackable"); it != itVal.MemberEnd() && it->value.IsBool())
        def.stackable = it->value.GetBool();
      if(auto it = itVal.FindMember("disabled"); it != itVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      readStringArray(itVal, "ai_tags", def.aiTags);
      if(auto it = itVal.FindMember("default_props"); it != itVal.MemberEnd()) {
        ItemInstanceProps p;
        if(!parsePropsObject(it->value, p, error))
          return false;
        def.defaultProps = std::move(p);
        }
      if(auto it = itVal.FindMember("effects"); it != itVal.MemberEnd()) {
        if(!it->value.IsObject()) {
          error = "Item '" + def.id + "' field 'effects' must be an object";
          return false;
          }
        if(!parseItemEffectsSection(it->value, def.effects, error))
          return false;
        }
      if(!parseItemEffectsSection(itVal, def.effects, error))
        return false;
      if(auto rtIt = itVal.FindMember("runtime_id"); rtIt != itVal.MemberEnd()) {
        if(modId != "base_gothic") {
          error = "Only 'base_gothic' may specify explicit runtime_id for item '" + def.id + "'";
          return false;
          }
        if(!rtIt->value.IsUint()) {
          error = "Item 'runtime_id' must be an unsigned integer for '" + def.id + "'";
          return false;
          }
        const uint32_t fixedId = rtIt->value.GetUint();
        const std::string itemKey = def.id;
        if(!registerStockItem(itemKey, fixedId, std::move(def.record), error))
          return false;
        if(auto insIt = itemsById.find(itemKey); insIt != itemsById.end()) {
          insIt->second.stackable    = def.stackable;
          insIt->second.defaultProps = std::move(def.defaultProps);
          insIt->second.aiTags       = std::move(def.aiTags);
          insIt->second.effects      = std::move(def.effects);
          insIt->second.onStateNames = std::move(def.onStateNames);
          insIt->second.disabled     = def.disabled;
          noteDefinition(ReloadDomain::Item, itemKey, {}, &insIt->second.effects);
          }
        } else if(!registerItem(std::move(def), error)) {
        return false;
        }
      }
    }

  if(auto recIt = doc.FindMember("recipes"); recIt != doc.MemberEnd()) {
    if(!recIt->value.IsArray()) {
      error = "Field 'recipes' must be an array";
      return false;
      }
    for(const auto& rVal : recIt->value.GetArray()) {
      if(!rVal.IsObject()) {
        error = "Each recipe entry must be an object";
        return false;
        }
      auto idIt = rVal.FindMember("id");
      if(idIt == rVal.MemberEnd() || !idIt->value.IsString()) {
        error = "Recipe entry missing string 'id'";
        return false;
        }
      RecipeDef def;
      def.id.assign(idIt->value.GetString(), idIt->value.GetStringLength());
      def.ownerMod = modId;
      if(auto it = rVal.FindMember("title"); it != rVal.MemberEnd() && it->value.IsString())
        def.title.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = rVal.FindMember("station_scheme"); it != rVal.MemberEnd() && it->value.IsString())
        def.stationScheme.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = rVal.FindMember("requires_tool"); it != rVal.MemberEnd() && it->value.IsString())
        def.requiresTool.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = rVal.FindMember("ingredients"); it != rVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& ing : it->value.GetArray()) {
          if(!ing.IsObject()) continue;
          RecipeIngredient ri;
          if(auto m = ing.FindMember("item"); m != ing.MemberEnd() && m->value.IsString())
            ri.itemId.assign(m->value.GetString(), m->value.GetStringLength());
          if(auto m = ing.FindMember("count"); m != ing.MemberEnd() && m->value.IsUint())
            ri.count = m->value.GetUint();
          if(auto m = ing.FindMember("min_quality"); m != ing.MemberEnd() && m->value.IsNumber())
            ri.minQuality = float(m->value.GetDouble());
          if(auto m = ing.FindMember("min_temperature"); m != ing.MemberEnd() && m->value.IsNumber())
            ri.minTemperature = float(m->value.GetDouble());
          def.ingredients.push_back(std::move(ri));
          }
        }
      if(auto it = rVal.FindMember("outputs"); it != rVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& outVal : it->value.GetArray()) {
          if(!outVal.IsObject()) continue;
          RecipeOutput ro;
          if(auto m = outVal.FindMember("item"); m != outVal.MemberEnd() && m->value.IsString())
            ro.itemId.assign(m->value.GetString(), m->value.GetStringLength());
          if(auto m = outVal.FindMember("count"); m != outVal.MemberEnd() && m->value.IsUint())
            ro.count = m->value.GetUint();
          def.outputs.push_back(std::move(ro));
          }
        }
      if(auto it = rVal.FindMember("hooks"); it != rVal.MemberEnd() && it->value.IsObject()) {
        if(auto m = it->value.FindMember("can_craft"); m != it->value.MemberEnd() && m->value.IsString())
          def.canCraftHook.assign(m->value.GetString(), m->value.GetStringLength());
        if(auto m = it->value.FindMember("compute_props"); m != it->value.MemberEnd() && m->value.IsString())
          def.computePropsHook.assign(m->value.GetString(), m->value.GetStringLength());
        }
      if(auto it = rVal.FindMember("disabled"); it != rVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerRecipe(std::move(def), error))
        return false;
      }
    }

  if(auto questsIt = doc.FindMember("quests"); questsIt != doc.MemberEnd() && questsIt->value.IsArray()) {
    for(const auto& qVal : questsIt->value.GetArray()) {
      if(!qVal.IsObject()) {
        error = "Quest entry must be an object";
        return false;
        }
      QuestDef def;
      def.ownerMod = modId;
      if(auto it = qVal.FindMember("id"); it != qVal.MemberEnd() && it->value.IsString())
        def.id.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = qVal.FindMember("title"); it != qVal.MemberEnd() && it->value.IsString())
        def.title.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = qVal.FindMember("section"); it != qVal.MemberEnd() && it->value.IsString()) {
        const std::string_view sec(it->value.GetString(), it->value.GetStringLength());
        def.section = (sec == "note") ? QuestSection::Note : QuestSection::Mission;
        }
      if(auto it = qVal.FindMember("summary"); it != qVal.MemberEnd() && it->value.IsString())
        def.summary.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = qVal.FindMember("initial_entry"); it != qVal.MemberEnd() && it->value.IsString())
        def.initialEntry.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = qVal.FindMember("ai_tags"); it != qVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& t : it->value.GetArray())
          if(t.IsString())
            def.aiTags.emplace_back(t.GetString(), t.GetStringLength());
        }
      if(auto it = qVal.FindMember("disabled"); it != qVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!detail::parseQuestExtendedFields(def, &qVal, error))
        return false;
      if(!registerQuest(std::move(def), error))
        return false;
      }
    }

  if(auto dialogsIt = doc.FindMember("dialogs"); dialogsIt != doc.MemberEnd() && dialogsIt->value.IsArray()) {
    for(const auto& dVal : dialogsIt->value.GetArray()) {
      if(!dVal.IsObject()) {
        error = "Dialog entry must be an object";
        return false;
        }
      DialogDef def;
      def.ownerMod = modId;
      if(auto it = dVal.FindMember("id"); it != dVal.MemberEnd() && it->value.IsString())
        def.id.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = dVal.FindMember("npc"); it != dVal.MemberEnd() && it->value.IsString())
        def.npc.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = dVal.FindMember("title"); it != dVal.MemberEnd() && it->value.IsString())
        def.title.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = dVal.FindMember("nr"); it != dVal.MemberEnd() && it->value.IsInt())
        def.nr = it->value.GetInt();
      if(auto it = dVal.FindMember("important"); it != dVal.MemberEnd() && it->value.IsBool())
        def.important = it->value.GetBool();
      if(auto it = dVal.FindMember("permanent"); it != dVal.MemberEnd() && it->value.IsBool())
        def.permanent = it->value.GetBool();
      if(auto it = dVal.FindMember("requires_quest"); it != dVal.MemberEnd() && it->value.IsString())
        def.requiresQuest.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = dVal.FindMember("requires_quest_status"); it != dVal.MemberEnd() && it->value.IsString()) {
        const auto parsed = parseQuestStatus(std::string_view(it->value.GetString(), it->value.GetStringLength()));
        if(!parsed.has_value()) {
          error = "Invalid requires_quest_status in dialog '" + def.id + "'";
          return false;
          }
        def.requiresQuestStatus = *parsed;
        }
      if(auto it = dVal.FindMember("condition_hook"); it != dVal.MemberEnd() && it->value.IsString())
        def.conditionHook.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = dVal.FindMember("lines"); it != dVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& lVal : it->value.GetArray()) {
          if(!lVal.IsObject())
            continue;
          DialogLineDef line;
          if(auto sIt = lVal.FindMember("speaker"); sIt != lVal.MemberEnd() && sIt->value.IsString()) {
            const std::string_view sp(sIt->value.GetString(), sIt->value.GetStringLength());
            line.hero = (sp == "hero" || sp == "player");
            }
          if(auto tIt = lVal.FindMember("text"); tIt != lVal.MemberEnd() && tIt->value.IsString())
            line.text.assign(tIt->value.GetString(), tIt->value.GetStringLength());
          if(!line.text.empty())
            def.lines.push_back(std::move(line));
          }
        }
      if(auto it = dVal.FindMember("disabled"); it != dVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!detail::parseDialogExtendedFields(def, &dVal, error))
        return false;
      if(!registerDialog(std::move(def), error))
        return false;
      }
    }

  if(auto factionsIt = doc.FindMember("factions"); factionsIt != doc.MemberEnd() && factionsIt->value.IsArray()) {
    for(const auto& fVal : factionsIt->value.GetArray()) {
      if(!fVal.IsObject()) {
        error = "Faction entry must be an object";
        return false;
        }
      FactionDef def;
      def.ownerMod = modId;
      if(auto it = fVal.FindMember("id"); it != fVal.MemberEnd() && it->value.IsString())
        def.id.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = fVal.FindMember("name"); it != fVal.MemberEnd() && it->value.IsString())
        def.name.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = fVal.FindMember("description"); it != fVal.MemberEnd() && it->value.IsString())
        def.description.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = fVal.FindMember("disabled"); it != fVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerFaction(std::move(def), error))
        return false;
      }
    }
  if(auto gcIt = doc.FindMember("guild_config");
     gcIt != doc.MemberEnd() || doc.HasMember("guilds") ||
     doc.HasMember("attitudes") || doc.HasMember("monster_attitudes")) {
    GuildRulesConfig cfg = hasGuildRulesConfig ? activeGuildRules : GuildRulesConfig{};
    if(gcIt != doc.MemberEnd()) {
      if(!gcIt->value.IsObject()) {
        error = "Field 'guild_config' must be an object";
        return false;
        }
      const auto& gc = gcIt->value;
      if(auto it = gc.FindMember("guild_count"); it != gc.MemberEnd() && it->value.IsInt()) {
        const int32_t v = it->value.GetInt();
        if(v < 1 || v > int32_t(GuildRecord::count)) {
          error = "Field 'guild_config.guild_count' must be in [1, " + std::to_string(GuildRecord::count) + "]";
          return false;
          }
        cfg.config.guildCount = v;
        }
      if(auto it = gc.FindMember("table_size"); it != gc.MemberEnd() && it->value.IsInt()) {
        const int32_t v = it->value.GetInt();
        if(v < 1 || v > int32_t(GuildRecord::count)) {
          error = "Field 'guild_config.table_size' must be in [1, " + std::to_string(GuildRecord::count) + "]";
          return false;
          }
        cfg.config.tableSize = v;
        }
      if(auto it = gc.FindMember("none_guild");       it != gc.MemberEnd() && it->value.IsInt())    cfg.config.noneGuild       = it->value.GetInt();
      if(auto it = gc.FindMember("public_guild");     it != gc.MemberEnd() && it->value.IsInt())    cfg.config.publicGuild     = it->value.GetInt();
      if(auto it = gc.FindMember("human_guild");      it != gc.MemberEnd() && it->value.IsInt())    cfg.config.humanGuild      = it->value.GetInt();
      if(auto it = gc.FindMember("human_separator");  it != gc.MemberEnd() && it->value.IsInt())    cfg.config.humanSeparator  = it->value.GetInt();
      if(auto it = gc.FindMember("orc_separator");    it != gc.MemberEnd() && it->value.IsInt())    cfg.config.orcSeparator    = it->value.GetInt();
      if(auto it = gc.FindMember("beyond_flags"); it != gc.MemberEnd()) {
        if(it->value.IsInt()) {
          cfg.config.beyondFlags = it->value.GetInt();
          } else if(it->value.IsArray()) {
          int32_t mask = 0;
          for(const auto& f : it->value.GetArray()) {
            if(!f.IsString())
              continue;
            const std::string_view s(f.GetString(), f.GetStringLength());
            if(s == "human")             mask |= (1 << 0);
            else if(s == "orc")          mask |= (1 << 1);
            else if(s == "monster")      mask |= (1 << 2);
            else if(s == "undead")       mask |= (1 << 3);
            else if(s == "sinking_body") mask |= (1 << 4);
            else if(s == "dragon")       mask |= (1 << 5);
            }
          cfg.config.beyondFlags = mask;
          }
        }
      if(auto it = gc.FindMember("default_attitude"); it != gc.MemberEnd() && it->value.IsString()) cfg.config.defaultAttitude.assign(it->value.GetString(), it->value.GetStringLength());
      }
    if(auto gIt = doc.FindMember("guilds"); gIt != doc.MemberEnd()) {
      if(!gIt->value.IsArray()) {
        error = "Field 'guilds' must be an array";
        return false;
        }
      for(const auto& gv : gIt->value.GetArray()) {
        if(!gv.IsObject()) {
          error = "Guild entry must be an object";
          return false;
          }
        if(auto idIt = gv.FindMember("id"); idIt == gv.MemberEnd() || !idIt->value.IsInt()) {
          error = "Guild entry missing integer 'id'";
          return false;
          }
        const int32_t gid = gv["id"].GetInt();
        if(gid < 0 || gid >= int32_t(GuildRecord::count)) {
          error = "Guild entry 'id' must be in [0, " + std::to_string(GuildRecord::count - 1) + "]";
          return false;
          }
        GuildDef* target = nullptr;
        for(auto& existing : cfg.guilds) {
          if(existing.id == gid) {
            target = &existing;
            break;
            }
          }
        if(target == nullptr) {
          cfg.guilds.emplace_back();
          target = &cfg.guilds.back();
          target->id = gid;
          }
        if(auto it = gv.FindMember("symbol");             it != gv.MemberEnd() && it->value.IsString()) target->symbol.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = gv.FindMember("display_name");       it != gv.MemberEnd() && it->value.IsString()) target->displayName.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = gv.FindMember("faction");            it != gv.MemberEnd() && it->value.IsString()) target->faction.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = gv.FindMember("jurisdiction");       it != gv.MemberEnd() && it->value.IsString()) target->jurisdiction.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = gv.FindMember("is_tough_guy");       it != gv.MemberEnd() && it->value.IsBool())   target->isToughGuy       = it->value.GetBool();
        if(auto it = gv.FindMember("calls_guards");       it != gv.MemberEnd() && it->value.IsBool())   target->callsGuards      = it->value.GetBool();
        if(auto it = gv.FindMember("bothered_by_weapon"); it != gv.MemberEnd() && it->value.IsBool())   target->botheredByWeapon = it->value.GetBool();
        if(auto it = gv.FindMember("traits");             it != gv.MemberEnd() && it->value.IsArray()) {
          target->traits.clear();
          for(const auto& tr : it->value.GetArray()) {
            if(tr.IsString())
              target->traits.emplace_back(tr.GetString(), tr.GetStringLength());
            }
          }
        if(auto it = gv.FindMember("values"); it != gv.MemberEnd() && it->value.IsObject()) {
          const auto& vo = it->value;
          target->hasValues = true;
          auto readIntVal = [&](const char* key, int32_t& dst, uint32_t bit) {
            if(auto m = vo.FindMember(key); m != vo.MemberEnd() && m->value.IsInt()) {
              dst = m->value.GetInt();
              target->valuesFieldMask |= (uint64_t(1) << bit);
              }
            };
          auto readStrVal = [&](const char* key, std::string& dst, uint32_t bit) {
            if(auto m = vo.FindMember(key); m != vo.MemberEnd() && m->value.IsString()) {
              dst.assign(m->value.GetString(), m->value.GetStringLength());
              target->valuesFieldMask |= (uint64_t(1) << bit);
              }
            };
          readIntVal("water_depth_knee",    target->values.waterDepthKnee,    0);
          readIntVal("water_depth_chest",   target->values.waterDepthChest,   1);
          readIntVal("jumpup_height",       target->values.jumpupHeight,      2);
          readIntVal("swim_time",           target->values.swimTime,          3);
          readIntVal("dive_time",           target->values.diveTime,          4);
          readIntVal("step_height",         target->values.stepHeight,        5);
          readIntVal("jumplow_height",      target->values.jumplowHeight,     6);
          readIntVal("jumpmid_height",      target->values.jumpmidHeight,     7);
          readIntVal("slide_angle",         target->values.slideAngle,        8);
          readIntVal("slide_angle2",        target->values.slideAngle2,       9);
          readIntVal("disable_autoroll",    target->values.disableAutoroll,   10);
          readIntVal("surface_align",       target->values.surfaceAlign,      11);
          readIntVal("climb_heading_angle", target->values.climbHeadingAngle, 12);
          readIntVal("climb_horiz_angle",   target->values.climbHorizAngle,   13);
          readIntVal("climb_ground_angle",  target->values.climbGroundAngle,  14);
          readIntVal("fight_range_base",    target->values.fightRangeBase,    15);
          readIntVal("fight_range_fist",    target->values.fightRangeFist,    16);
          readIntVal("fight_range_g",       target->values.fightRangeG,       17);
          readIntVal("fight_range_1hs",     target->values.fightRange1hs,     18);
          readIntVal("fight_range_1ha",     target->values.fightRange1ha,     19);
          readIntVal("fight_range_2hs",     target->values.fightRange2hs,     20);
          readIntVal("fight_range_2ha",     target->values.fightRange2ha,     21);
          readIntVal("falldown_height",     target->values.falldownHeight,    22);
          readIntVal("falldown_damage",     target->values.falldownDamage,    23);
          readIntVal("blood_disabled",      target->values.bloodDisabled,     24);
          readIntVal("blood_max_distance",  target->values.bloodMaxDistance,  25);
          readIntVal("blood_amount",        target->values.bloodAmount,       26);
          readIntVal("blood_flow",          target->values.bloodFlow,         27);
          readStrVal("blood_emitter",       target->values.bloodEmitter,      28);
          readStrVal("blood_texture",       target->values.bloodTexture,      29);
          readIntVal("turn_speed",          target->values.turnSpeed,         30);
          }
        }
      }
    if(auto aIt = doc.FindMember("attitudes"); aIt != doc.MemberEnd()) {
      if(!aIt->value.IsArray()) {
        error = "Field 'attitudes' must be an array";
        return false;
        }
      for(const auto& av : aIt->value.GetArray()) {
        if(!av.IsObject()) continue;
        auto fr = av.FindMember("from");
        auto to = av.FindMember("to");
        auto at = av.FindMember("attitude");
        if(fr == av.MemberEnd() || !fr->value.IsInt() ||
           to == av.MemberEnd() || !to->value.IsInt() ||
           at == av.MemberEnd() || !at->value.IsString())
          continue;
        const int32_t f = fr->value.GetInt();
        const int32_t t = to->value.GetInt();
        std::string   att(at->value.GetString(), at->value.GetStringLength());
        bool updated = false;
        for(auto& e : cfg.attitudes) {
          if(e.from == f && e.to == t) {
            e.attitude = att;
            updated    = true;
            break;
            }
          }
        if(!updated)
          cfg.attitudes.push_back(GuildAttitudeEntry{f, t, std::move(att)});
        }
      }
    if(auto maIt = doc.FindMember("monster_attitudes"); maIt != doc.MemberEnd()) {
      if(!maIt->value.IsArray()) {
        error = "Field 'monster_attitudes' must be an array";
        return false;
        }
      for(const auto& av : maIt->value.GetArray()) {
        if(!av.IsObject()) continue;
        auto fr = av.FindMember("from");
        auto to = av.FindMember("to");
        auto at = av.FindMember("attitude");
        if(fr == av.MemberEnd() || !fr->value.IsInt() ||
           to == av.MemberEnd() || !to->value.IsInt() ||
           at == av.MemberEnd() || !at->value.IsString())
          continue;
        const int32_t f = fr->value.GetInt();
        const int32_t t = to->value.GetInt();
        std::string   att(at->value.GetString(), at->value.GetStringLength());
        bool updated = false;
        for(auto& e : cfg.monsterAttitudes) {
          if(e.from == f && e.to == t) {
            e.attitude = att;
            updated    = true;
            break;
            }
          }
        if(!updated)
          cfg.monsterAttitudes.push_back(MonsterAttitudeEntry{f, t, std::move(att)});
        }
      }
    if(!mergeGuildRules(cfg, error))
      return false;
    }
  if(!loadV2DataDoc(modId, &doc, error))
    return false;
  if(!loadDomainsDoc(modId, &doc, error))
    return false;
  return loadStoryDoc(modId, &doc, error);
  }

bool ContentRegistry::freeze(std::string& error) {
  if(frozen)
    return true;
  // Resolve after all data files and patches, before publishing the registry.
  auto resolveRuleItem = [&](std::string& id, const char* field) {
    if(id.empty())
      return true;
    const auto* item = findItemBySymbolOrId(id);
    if(item == nullptr || item->disabled) {
      error = std::string(field) + " references unknown or disabled item '" + id + "'";
      return false;
      }
    id = item->id;
    return true;
    };
  if(!resolveRuleItem(activeRulesDef.trade.currencyItem, "trade.currency_item") ||
     !resolveRuleItem(activeRulesDef.transfer.defaultLockpickItem, "transfer.default_lockpick_item"))
    return false;

  for(const auto& [id, rec] : recipesById) {
    if(rec.disabled)
      continue;
    if(!rec.requiresTool.empty() && findItem(rec.requiresTool) == nullptr) {
      error = "Recipe '" + id + "' references unknown tool '" + rec.requiresTool + "'";
      return false;
      }
    for(const auto& ing : rec.ingredients) {
      if(ing.count == 0 || findItem(ing.itemId) == nullptr) {
        error = "Recipe '" + id + "' references invalid ingredient '" + ing.itemId + "'";
        return false;
        }
      }
    for(const auto& out : rec.outputs) {
      if(out.count == 0 || findItem(out.itemId) == nullptr) {
        error = "Recipe '" + id + "' references invalid output '" + out.itemId + "'";
        return false;
        }
      }
    }
  for(const auto& [id, dlg] : dialogsById) {
    if(dlg.disabled)
      continue;
    if(!dlg.requiresQuest.empty() && findQuest(dlg.requiresQuest) == nullptr) {
      error = "Dialog '" + id + "' references unknown quest '" + dlg.requiresQuest + "'";
      return false;
      }
    }
  for(auto& [id, arch] : itemsById) {
    if(!arch.disabled) {
      for(const auto& ue : arch.effects.useEffects) {
        if(!ue.statusId.empty() && findStatusEffect(ue.statusId) == nullptr) {
          error = "Item '" + id + "' use_effect references unknown status '" + ue.statusId + "'";
          return false;
          }
        }
      }
    if(arch.runtimeId < ModItemIdBase)
      continue;
    if(arch.record.damage_total > 0 && arch.record.text[0].empty()) {
      arch.record.text[0]  = "Damage";
      arch.record.count[0] = arch.record.damage_total;
      }
    if(arch.record.value > 0 && arch.record.text[5].empty()) {
      arch.record.text[5]  = "Value";
      arch.record.count[5] = arch.record.value;
      }
    }
  if(!validateV2Freeze(error))
    return false;
  if(!validateDomainsFreeze(error))
    return false;
  if(!validateStoryFreeze(error))
    return false;
  if(!validateUiFreeze(error))
    return false;
  normalizeGuildRules();
  removedItemIds.clear();
  for(const auto& rec : patchHistoryLog) {
    if(rec.domain == "items" && rec.op == "remove") {
      removedItemIds.insert(rec.targetId);
      if(const auto alias = canonicalAliasId(rec.targetId); !alias.empty())
        removedItemIds.insert(alias);
      }
    }
  buildFrozenIndices();
  frozen = true;
  return true;
  }

void ContentRegistry::buildFrozenIndices() {
  clearFrozenIndices();
  for(const auto& id:triggerOrder) {
    const auto& trigger=triggersById.at(id);
    if(!trigger.disabled)
      frozenTriggersByHandler[trigger.handler].push_back(&trigger);
    }
  for(const auto& [id, arch] : itemsById) {
    if(arch.disabled)
      continue;
    if(!arch.effects.hotkeyGroup.empty())
      frozenHotkeyItems[arch.effects.hotkeyGroup].push_back(&arch);
    if(arch.effects.mapPreset.has_value())
      frozenMapPresetItems.push_back(&arch);
    }
  for(auto& [group, vec] : frozenHotkeyItems) {
    std::sort(vec.begin(), vec.end(), [](const ItemArchetype* a, const ItemArchetype* b) {
      if(a->effects.hotkeyPriority != b->effects.hotkeyPriority)
        return a->effects.hotkeyPriority > b->effects.hotkeyPriority;
      return a->id < b->id;
      });
    }
  std::sort(frozenMapPresetItems.begin(), frozenMapPresetItems.end(),
            [](const ItemArchetype* a, const ItemArchetype* b) {
              if(a->effects.mapPreset->priority != b->effects.mapPreset->priority)
                return a->effects.mapPreset->priority > b->effects.mapPreset->priority;
              return a->id < b->id;
              });

  for(const auto& [id, rec] : recipesById) {
    if(!rec.disabled && !rec.stationScheme.empty())
      frozenRecipesByStation[detail::toLowerAscii(rec.stationScheme)].push_back(&rec);
    }

  for(const auto& [id, dlg] : dialogsById) {
    if(!dlg.disabled && !dlg.npc.empty())
      frozenDialogsByNpc[dlg.npc].push_back(&dlg);
    }
  for(auto& [npcKey, vec] : frozenDialogsByNpc) {
    std::sort(vec.begin(), vec.end(), [](const DialogDef* a, const DialogDef* b) {
      if(a->nr != b->nr)
        return a->nr < b->nr;
      return a->id < b->id;
      });
    }

  auto indexDualKey = [&](auto& indexMap, const auto& srcMap, auto keyFn) {
    for(const auto& [id, def] : srcMap) {
      if(def.disabled)
        continue;
      const std::string_view raw = keyFn(def);
      const std::string      low = detail::toLowerAscii(raw);
      indexMap[low].push_back(&def);
      const std::string resolved = detail::toLowerAscii(resolveCanonicalId(raw));
      if(resolved != low)
        indexMap[resolved].push_back(&def);
      }
    };
  indexDualKey(frozenTradesByTrader,    tradesById,     [](const TradeDef& d)     -> std::string_view { return d.traderId; });
  indexDualKey(frozenTrophiesByTarget,  trophiesById,   [](const TrophyDef& d)    -> std::string_view { return d.target; });
  indexDualKey(frozenPlacementsByWorld, placementsById, [](const PlacementDef& d) -> std::string_view { return d.worldId; });
  indexDualKey(frozenRoutinesByNpc,     routinesById,   [](const RoutineDef& d)   -> std::string_view { return d.npcId; });
  for(const auto& [id, npc] : npcsById) {
    if(!npc.disabled && !npc.aiPersona.empty())
      frozenNpcsByPersona[detail::toUpperAscii(npc.aiPersona)].push_back(&npc);
    }
  }

std::string_view ContentRegistry::npcAiKey(const NpcArchetypeDef& def) const {
  if(def.aiPersona.empty())
    return def.id;
  const std::string persona = detail::toUpperAscii(def.aiPersona);
  bool shared = false;
  if(frozen) {
    const auto it = frozenNpcsByPersona.find(persona);
    shared = it != frozenNpcsByPersona.end() && it->second.size() > 1;
    } else {
    shared = std::any_of(npcsById.begin(), npcsById.end(), [&](const auto& kv) {
      return !kv.second.disabled && kv.second.id != def.id && detail::toUpperAscii(kv.second.aiPersona) == persona;
      });
    }
  return shared ? std::string_view(def.id) : std::string_view(def.aiPersona);
  }

void ContentRegistry::clearFrozenIndices() {
  frozenHotkeyItems.clear();
  frozenMapPresetItems.clear();
  frozenRecipesByStation.clear();
  frozenDialogsByNpc.clear();
  frozenTriggersByHandler.clear();
  frozenTradesByTrader.clear();
  frozenTrophiesByTarget.clear();
  frozenPlacementsByWorld.clear();
  frozenRoutinesByNpc.clear();
  frozenNpcsByPersona.clear();
  }

void ContentRegistry::clear() {
  frozen        = false;
  clearFrozenIndices();
  clearV2();
  clearDomains();
  clearStory();
  clearUi();
  activeGameIdStr.clear();
  nextModItemId = ModItemIdBase;
  itemsById.clear();
  itemByRuntime.clear();
  removedItemIds.clear();
  recipesById.clear();
  questsById.clear();
  dialogsById.clear();
  factionsById.clear();
  activeGuildRules = GuildRulesConfig{};
  hasGuildRulesConfig = false;
  monsterAttitudesWerePatched = false;
  modAttitudeOverrideList.clear();
  patchProvenance.clear();
  patchHistoryLog.clear();
  patchHistoryByTarget.clear();
  }

bool ContentRegistry::mergeGuildRules(const GuildRulesConfig& cfg, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  activeGuildRules    = cfg;
  hasGuildRulesConfig = true;
  return true;
  }

void ContentRegistry::normalizeGuildRules() {
  if(!hasGuildRulesConfig)
    return;
  const GuildDef* human = activeGuildRules.findGuildById(activeGuildRules.config.humanGuild);
  if(human == nullptr)
    return;
  const GuildValuesDef humanValues = human->values;
  const bool humanHasValues = human->hasValues;
  for(auto& g : activeGuildRules.guilds) {
    if(g.id < 0 || g.id >= activeGuildRules.config.publicGuild || g.id == activeGuildRules.config.humanGuild)
      continue;
    const uint64_t mask = g.valuesFieldMask;
    auto inheritInt = [&](int32_t& dst, int32_t src, uint32_t bit) {
      if((mask & (uint64_t(1) << bit)) == 0)
        dst = src;
      };
    auto inheritStr = [&](std::string& dst, const std::string& src, uint32_t bit) {
      if((mask & (uint64_t(1) << bit)) == 0)
        dst = src;
      };
    inheritInt(g.values.waterDepthKnee,    humanValues.waterDepthKnee,    0);
    inheritInt(g.values.waterDepthChest,   humanValues.waterDepthChest,   1);
    inheritInt(g.values.jumpupHeight,      humanValues.jumpupHeight,      2);
    inheritInt(g.values.swimTime,          humanValues.swimTime,          3);
    inheritInt(g.values.diveTime,          humanValues.diveTime,          4);
    inheritInt(g.values.stepHeight,        humanValues.stepHeight,        5);
    inheritInt(g.values.jumplowHeight,     humanValues.jumplowHeight,     6);
    inheritInt(g.values.jumpmidHeight,     humanValues.jumpmidHeight,     7);
    inheritInt(g.values.slideAngle,        humanValues.slideAngle,        8);
    inheritInt(g.values.slideAngle2,       humanValues.slideAngle2,       9);
    inheritInt(g.values.disableAutoroll,   humanValues.disableAutoroll,   10);
    inheritInt(g.values.surfaceAlign,      humanValues.surfaceAlign,      11);
    inheritInt(g.values.climbHeadingAngle, humanValues.climbHeadingAngle, 12);
    inheritInt(g.values.climbHorizAngle,   humanValues.climbHorizAngle,   13);
    inheritInt(g.values.climbGroundAngle,  humanValues.climbGroundAngle,  14);
    inheritInt(g.values.fightRangeBase,    humanValues.fightRangeBase,    15);
    inheritInt(g.values.fightRangeFist,    humanValues.fightRangeFist,    16);
    inheritInt(g.values.fightRangeG,       humanValues.fightRangeG,       17);
    inheritInt(g.values.fightRange1hs,     humanValues.fightRange1hs,     18);
    inheritInt(g.values.fightRange1ha,     humanValues.fightRange1ha,     19);
    inheritInt(g.values.fightRange2hs,     humanValues.fightRange2hs,     20);
    inheritInt(g.values.fightRange2ha,     humanValues.fightRange2ha,     21);
    inheritInt(g.values.falldownHeight,    humanValues.falldownHeight,    22);
    inheritInt(g.values.falldownDamage,    humanValues.falldownDamage,    23);
    inheritInt(g.values.bloodDisabled,     humanValues.bloodDisabled,     24);
    inheritInt(g.values.bloodMaxDistance,  humanValues.bloodMaxDistance,  25);
    inheritInt(g.values.bloodAmount,       humanValues.bloodAmount,       26);
    inheritInt(g.values.bloodFlow,         humanValues.bloodFlow,         27);
    inheritStr(g.values.bloodEmitter,      humanValues.bloodEmitter,      28);
    inheritStr(g.values.bloodTexture,      humanValues.bloodTexture,      29);
    inheritInt(g.values.turnSpeed,         humanValues.turnSpeed,         30);
    if(!g.hasValues && humanHasValues)
      g.hasValues = true;
    }
  }

const ItemArchetype* ContentRegistry::findItem(std::string_view canonicalId) const {
  auto it = findWithAlias(itemsById, canonicalId);
  return it != itemsById.end() ? &it->second : nullptr;
  }

const ItemArchetype* ContentRegistry::findItemByRuntimeId(uint32_t runtimeId) const {
  auto it = itemByRuntime.find(runtimeId);
  return it != itemByRuntime.end() ? it->second : nullptr;
  }

std::optional<uint32_t> ContentRegistry::runtimeIdOfItem(std::string_view canonicalId) const {
  if(const auto* item = findItem(canonicalId))
    return item->runtimeId;
  return std::nullopt;
  }

const ItemArchetype* ContentRegistry::findItemBySymbolOrId(std::string_view idOrSymbol) const {
  if(idOrSymbol.empty())
    return nullptr;
  if(const auto* direct = findItem(idOrSymbol))
    return direct;
  return findItem(itemKey(activeGameNamespace(), idOrSymbol));
  }

std::vector<const ItemArchetype*> ContentRegistry::hotkeyItems(std::string_view group) const {
  if(frozen) {
    if(auto it = frozenHotkeyItems.find(group); it != frozenHotkeyItems.end())
      return it->second;
    return {};
    }
  std::vector<const ItemArchetype*> out;
  for(const auto& [id, arch] : itemsById) {
    if(!arch.disabled && arch.effects.hotkeyGroup == group)
      out.push_back(&arch);
    }
  std::sort(out.begin(), out.end(), [](const ItemArchetype* a, const ItemArchetype* b) {
    if(a->effects.hotkeyPriority != b->effects.hotkeyPriority)
      return a->effects.hotkeyPriority > b->effects.hotkeyPriority;
    return a->id < b->id;
    });
  return out;
  }

std::vector<const ItemArchetype*> ContentRegistry::mapPresetItems() const {
  if(frozen)
    return frozenMapPresetItems;
  std::vector<const ItemArchetype*> out;
  for(const auto& [id, arch] : itemsById) {
    if(!arch.disabled && arch.effects.mapPreset.has_value())
      out.push_back(&arch);
    }
  std::sort(out.begin(), out.end(), [](const ItemArchetype* a, const ItemArchetype* b) {
    if(a->effects.mapPreset->priority != b->effects.mapPreset->priority)
      return a->effects.mapPreset->priority > b->effects.mapPreset->priority;
    return a->id < b->id;
    });
  return out;
  }

bool ContentRegistry::isItemDisabled(uint32_t runtimeId) const {
  if(const auto* arch = findItemByRuntimeId(runtimeId))
    return arch->disabled;
  return false;
  }

bool ContentRegistry::isItemDisabled(std::string_view idOrSymbol) const {
  if(idOrSymbol.empty())
    return false;
  const auto key = itemKey(activeGameNamespace(), idOrSymbol);
  if(const auto* arch = findItem(key))
    return arch->disabled;
  if(!removedItemIds.empty()) {
    if(removedItemIds.contains(key))
      return true;
    if(const auto alias = canonicalAliasId(key); !alias.empty() && removedItemIds.contains(alias))
      return true;
    }
  if(!frozen && !patchHistoryLog.empty()) {
    const auto alias = canonicalAliasId(key);
    for(const auto& rec : patchHistoryLog) {
      if(rec.domain == "items" && rec.op == "remove" &&
         (rec.targetId == key || (!alias.empty() && rec.targetId == alias)))
        return true;
      }
    }
  return false;
  }

const RecipeDef* ContentRegistry::findRecipe(std::string_view canonicalId) const {
  auto it = findWithAlias(recipesById, canonicalId);
  return it != recipesById.end() ? &it->second : nullptr;
  }

std::vector<const RecipeDef*> ContentRegistry::recipesForStation(std::string_view stationScheme) const {
  if(frozen) {
    const std::string low = detail::toLowerAscii(stationScheme);
    if(auto it = frozenRecipesByStation.find(low); it != frozenRecipesByStation.end())
      return it->second;
    return {};
    }
  std::vector<const RecipeDef*> out;
  for(const auto& [id, rec] : recipesById) {
    if(!rec.disabled && detail::eqIgnoreCase(rec.stationScheme, stationScheme))
      out.push_back(&rec);
    }
  return out;
  }

const QuestDef* ContentRegistry::findQuest(std::string_view canonicalId) const {
  auto it = findWithAlias(questsById, canonicalId);
  return it != questsById.end() ? &it->second : nullptr;
  }

const DialogDef* ContentRegistry::findDialog(std::string_view canonicalId) const {
  auto it = findWithAlias(dialogsById, canonicalId);
  return it != dialogsById.end() ? &it->second : nullptr;
  }

const FactionDef* ContentRegistry::findFaction(std::string_view canonicalId) const {
  auto it = findWithAlias(factionsById, canonicalId);
  return it != factionsById.end() ? &it->second : nullptr;
  }

std::vector<const DialogDef*> ContentRegistry::dialogsForNpc(std::string_view npcSymbol) const {
  const std::string upperNpc = detail::toUpperAscii(npcSymbol);
  if(frozen) {
    if(auto it = frozenDialogsByNpc.find(upperNpc); it != frozenDialogsByNpc.end())
      return it->second;
    return {};
    }
  std::vector<const DialogDef*> out;
  for(const auto& [id, dlg] : dialogsById) {
    if(!dlg.disabled && dlg.npc == upperNpc)
      out.push_back(&dlg);
    }
  std::sort(out.begin(), out.end(), [](const DialogDef* a, const DialogDef* b) {
    if(a->nr != b->nr)
      return a->nr < b->nr;
    return a->id < b->id;
    });
  return out;
  }

std::vector<PatchProvenanceRecord> ContentRegistry::patchConflicts() const {
  std::vector<PatchProvenanceRecord> conflicts;
  for(const auto& rec : patchHistoryLog) {
    if(!rec.previousModId.empty() && rec.previousModId != rec.modId)
      conflicts.push_back(rec);
    }
  return conflicts;
  }

void ContentRegistry::recordPatchField(const std::string& modId, std::string_view domain,
                                       const std::string& targetId, const std::string& field,
                                       std::string_view op, std::vector<std::string>& warnings) {
  const auto key = std::make_pair(targetId, field);
  std::string prevMod;
  if(auto idxIt = patchHistoryByTarget.find(targetId); idxIt != patchHistoryByTarget.end()) {
    const auto& indices = idxIt->second;
    for(auto it = indices.rbegin(); it != indices.rend(); ++it) {
      const auto& rec = patchHistoryLog[*it];
      if(rec.domain != domain || !fieldsConflict(rec.field, field))
        continue;
      if(rec.modId != modId) {
        prevMod = rec.modId;
        warnings.push_back("Patch conflict on " + targetId + "." + field + ": '" + modId +
                           "' overwrites '" + prevMod + "'");
        break;
        }
      if(rec.field == field || isFieldPrefixConflict(rec.field, field))
        break;
      }
    }
  patchProvenance[key] = modId;
  const size_t newIdx = patchHistoryLog.size();
  patchHistoryLog.push_back(PatchProvenanceRecord{
    std::string(domain), targetId, field, std::string(op),
    modId, std::move(prevMod), static_cast<uint64_t>(newIdx)});
  patchHistoryByTarget[targetId].push_back(newIdx);
  }

void ContentRegistry::noteDefinition(ReloadDomain domain, const std::string& id, std::string place,
                                     const ItemEffectsDef* effects) {
  if(definitionSink == nullptr)
    return;
  ReloadDefinition def{domain, id, std::move(place), nullptr};
  if(effects != nullptr && !sameEquipEffects(*effects, ItemEffectsDef{}))
    def.effects = std::make_shared<const ItemEffectsDef>(*effects);
  definitionSink->push_back(std::move(def));
  }

bool ContentRegistry::prepareReloadPreservingRuntimeIds(ContentRegistry& staged, DataReloadResult& out) const {
  out = DataReloadResult{};
  if(!staged.frozen && !staged.freeze(out.error))
    return false;

  const auto reject = [&out](ReloadDomain domain, const std::string& id, std::string reason) {
    out.requiresFullReload = true;
    if(out.error.empty())
      out.error = reason;
    out.issues.push_back(ReloadIssue{domain, id, std::move(reason)});
    };

  // 1. Structural check: adding, removing, or retargeting worlds requires full world rebuild.
  for(const auto& [wid, newW] : staged.worldsById) {
    auto curIt = findWithAlias(worldsById, wid);
    if(curIt == worldsById.end())
      reject(ReloadDomain::World, wid, "Structural world change detected (added world '" + wid +
                                       "'); run 'mod reload --full' to rebuild worlds.");
    else if(worldPlace(curIt->second) != worldPlace(newW))
      reject(ReloadDomain::World, wid, "Structural world change detected (world '" + wid +
                                       "' file/content_dir changed); run 'mod reload --full'.");
    }
  for(const auto& [wid, oldW] : worldsById) {
    (void)oldW;
    if(findWithAlias(staged.worldsById, wid) == staged.worldsById.end())
      reject(ReloadDomain::World, wid, "Structural world change detected (removed world '" + wid +
                                       "'); run 'mod reload --full'.");
    }

  // 2. Structural check: removing any existing item, NPC, or spell runtimeId breaks live references.
  for(const auto& [id, arch] : itemsById) {
    const auto stagedIt = findWithAlias(staged.itemsById, id);
    if(stagedIt == staged.itemsById.end())
      reject(ReloadDomain::Item, id, "Item archetype '" + id + "' (runtimeId=" + std::to_string(arch.runtimeId) +
                                     ") was removed; run 'mod reload --full'.");
    else if(!sameEquipEffects(arch.effects, stagedIt->second.effects))
      reject(ReloadDomain::Item, id, "Item archetype '" + id +
                                     "' changed equip/unequip effects; run 'mod reload --full'.");
    }
  for(const auto& [id, npc] : npcsById) {
    if(findWithAlias(staged.npcsById, id) == staged.npcsById.end())
      reject(ReloadDomain::Npc, id, "NPC archetype '" + id + "' (runtimeId=" + std::to_string(npc.runtimeId) +
                                    ") was removed; run 'mod reload --full'.");
    }
  for(const auto& [id, sp] : spellsById) {
    if(findWithAlias(staged.spellsById, id) == staged.spellsById.end())
      reject(ReloadDomain::Spell, id, "Spell '" + id + "' (runtimeId=" + std::to_string(sp.runtimeId) +
                                      ") was removed; run 'mod reload --full'.");
    }
  if(!out.issues.empty())
    return false;

  // 3. Preserve all existing runtimeId assignments; reallocate only colliding newly-added IDs.
  {
    uint32_t nextId = std::max(nextModItemId, staged.nextModItemId);
    std::unordered_set<uint32_t> reserved;
    for(auto& [id, arch] : staged.itemsById) {
      auto oldIt = findWithAlias(itemsById, id);
      if(oldIt != itemsById.end()) {
        arch.runtimeId = oldIt->second.runtimeId;
        reserved.insert(arch.runtimeId);
        ++out.preservedItems;
        }
      }
    staged.itemByRuntime.clear();
    for(auto& [id, arch] : staged.itemsById) {
      if(findWithAlias(itemsById, id) == itemsById.end()) {
        while(arch.runtimeId == 0u || reserved.count(arch.runtimeId) != 0u)
          arch.runtimeId = nextId++;
        reserved.insert(arch.runtimeId);
        }
      if(arch.runtimeId >= ModItemIdBase && arch.runtimeId >= nextId)
        nextId = arch.runtimeId + 1u;
      staged.itemByRuntime[arch.runtimeId] = &arch;
      }
    staged.nextModItemId = nextId;
  }

  {
    uint32_t nextId = std::max(nextModNpcId, staged.nextModNpcId);
    std::unordered_set<uint32_t> reserved;
    for(auto& [id, npc] : staged.npcsById) {
      auto oldIt = findWithAlias(npcsById, id);
      if(oldIt != npcsById.end()) {
        npc.runtimeId = oldIt->second.runtimeId;
        reserved.insert(npc.runtimeId);
        ++out.preservedNpcs;
        }
      }
    staged.npcByRuntime.clear();
    for(auto& [id, npc] : staged.npcsById) {
      if(findWithAlias(npcsById, id) == npcsById.end()) {
        while(npc.runtimeId == 0u || reserved.count(npc.runtimeId) != 0u)
          npc.runtimeId = nextId++;
        reserved.insert(npc.runtimeId);
        }
      if(npc.runtimeId >= ModNpcIdBase && npc.runtimeId >= nextId)
        nextId = npc.runtimeId + 1u;
      staged.npcByRuntime[npc.runtimeId] = &npc;
      }
    staged.nextModNpcId = nextId;
  }

  {
    int32_t nextId = std::max(nextModSpellId, staged.nextModSpellId);
    std::unordered_set<int32_t> reserved;
    for(auto& [id, sp] : staged.spellsById) {
      auto oldIt = findWithAlias(spellsById, id);
      if(oldIt != spellsById.end()) {
        sp.runtimeId = oldIt->second.runtimeId;
        reserved.insert(sp.runtimeId);
        ++out.preservedSpells;
        }
      }
    staged.spellByRuntime.clear();
    for(auto& [id, sp] : staged.spellsById) {
      if(findWithAlias(spellsById, id) == spellsById.end()) {
        while(reserved.count(sp.runtimeId) != 0u)
          sp.runtimeId = nextId++;
        reserved.insert(sp.runtimeId);
        }
      if(sp.runtimeId >= ModSpellIdBase && sp.runtimeId >= nextId)
        nextId = sp.runtimeId + 1;
      staged.spellByRuntime[sp.runtimeId] = &sp;
      }
    staged.nextModSpellId = nextId;
  }

  staged.mobDataRevision = std::max(mobDataRevision, staged.mobDataRevision) + 1;
  out.ok = true;
  return true;
  }

bool ContentRegistry::reloadDataPreservingRuntimeIds(ContentRegistry&& staged, DataReloadResult& out) {
  if(!prepareReloadPreservingRuntimeIds(staged, out))
    return false;
  *this = std::move(staged);
  return true;
  }

} // namespace modkit
