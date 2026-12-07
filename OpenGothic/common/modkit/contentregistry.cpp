#include "contentregistry.h"

#include "game/rpgvocabulary.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <cctype>
#include <queue>
#include <set>

namespace modkit {

namespace {

bool isLowerIdentChar(char c) noexcept {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
  }

bool isLocalNameChar(char c) noexcept {
  return isLowerIdentChar(c) || c == '-' || c == '.' || c == '/';
  }

int32_t categoryMainFlag(std::string_view cat) noexcept {
  if(cat == "weapon_1h" || cat == "weapon_2h" || cat == "melee")
    return int32_t(ITM_CAT_NF);
  if(cat == "bow" || cat == "crossbow" || cat == "ranged")
    return int32_t(ITM_CAT_FF);
  if(cat == "armor")
    return int32_t(ITM_CAT_ARMOR);
  if(cat == "food")
    return int32_t(ITM_CAT_FOOD);
  if(cat == "potion")
    return int32_t(ITM_CAT_POTION);
  if(cat == "magic" || cat == "ring" || cat == "amulet" || cat == "belt")
    return int32_t(ITM_CAT_MAGIC);
  if(cat == "rune")
    return int32_t(ITM_CAT_RUNE);
  if(cat == "doc" || cat == "document")
    return int32_t(ITM_CAT_DOCS);
  return int32_t(ITM_CAT_NONE);
  }

ItemFlag categoryItemFlags(std::string_view cat) noexcept {
  if(cat == "weapon_1h") return ItemFlag::SWORD;
  if(cat == "weapon_2h") return ItemFlag::TWO_HANDED_SWORD;
  if(cat == "bow")       return ItemFlag::BOW;
  if(cat == "crossbow")  return ItemFlag::CROSSBOW;
  if(cat == "ring")      return ItemFlag::RING;
  if(cat == "amulet")    return ItemFlag::AMULET;
  if(cat == "belt")      return ItemFlag::BELT;
  return ItemFlag(0);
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

template<class Map>
typename Map::const_iterator findWithAlias(const Map& map, std::string_view id) {
  if(auto it = map.find(id); it != map.end())
    return it;
  if(const auto alias = ContentRegistry::canonicalAliasId(id); !alias.empty())
    return map.find(alias);
  return map.end();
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
    if(auto m = g.FindMember("player_archetype"); m != g.MemberEnd() && m->value.IsString() && m->value.GetStringLength() > 0)
      cfg.playerArchetype.assign(m->value.GetString(), m->value.GetStringLength());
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

  if(auto it = doc.FindMember("sdk_api"); it != doc.MemberEnd() && it->value.IsString())
    out.sdkApi.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = doc.FindMember("state_schema"); it != doc.MemberEnd() && it->value.IsUint())
    out.stateSchema = it->value.GetUint();

  if(auto it = doc.FindMember("dependencies"); it != doc.MemberEnd()) {
    if(it->value.IsObject()) {
      for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m)
        out.dependencies.emplace_back(m->name.GetString(), m->name.GetStringLength());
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
      if(byId.find(dep) == byId.end()) {
        error = "Mod '" + m.id + "' requires missing dependency '" + dep + "'";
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
  if(itemIdByRuntime.find(fixedId) != itemIdByRuntime.end()) {
    error = "Duplicate stock item runtime ID: " + std::to_string(fixedId);
    return false;
    }
  ItemArchetype def;
  def.id        = std::move(canonicalId);
  def.runtimeId = fixedId;
  def.record    = std::move(record);
  def.ownerMod  = std::string(namespaceOf(def.id));
  itemIdByRuntime.emplace(fixedId, def.id);
  itemsById.emplace(def.id, std::move(def));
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
  while(itemIdByRuntime.find(nextModItemId) != itemIdByRuntime.end())
    ++nextModItemId;
  def.runtimeId = nextModItemId++;
  itemIdByRuntime.emplace(def.runtimeId, def.id);
  itemsById.emplace(def.id, std::move(def));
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
  for(char& ch : def.npc)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));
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
      if(auto it = itVal.FindMember("description"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.description.assign(it->value.GetString(), it->value.GetStringLength());
      else
        def.record.description = def.record.name;
      if(auto it = itVal.FindMember("visual"); it != itVal.MemberEnd() && it->value.IsString())
        def.record.visual.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = itVal.FindMember("base_value"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.value = it->value.GetInt();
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
      if(auto it = itVal.FindMember("range"); it != itVal.MemberEnd() && it->value.IsInt())
        def.record.range = it->value.GetInt();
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
        addDmg("blunt",  DamageType::BLUNT);
        addDmg("edge",   DamageType::EDGE);
        addDmg("fire",   DamageType::FIRE);
        addDmg("fly",    DamageType::FLY);
        addDmg("magic",  DamageType::MAGIC);
        addDmg("point",  DamageType::POINT);
        def.record.damage_total = total;
        def.record.damage_type  = mask;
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
          insIt->second.disabled     = def.disabled;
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
  if(!loadV2DataJson(modId, jsonText, error))
    return false;
  return loadDomainsJson(modId, jsonText, error);
  }

bool ContentRegistry::freeze(std::string& error) {
  if(frozen)
    return true;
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
  if(!validateUiFreeze(error))
    return false;
  removedItemIds.clear();
  for(const auto& rec : patchHistoryLog) {
    if(rec.domain == "items" && rec.op == "remove") {
      removedItemIds.insert(rec.targetId);
      if(const auto alias = canonicalAliasId(rec.targetId); !alias.empty())
        removedItemIds.insert(alias);
      }
    }
  frozen = true;
  return true;
  }

void ContentRegistry::clear() {
  frozen        = false;
  clearV2();
  clearDomains();
  clearUi();
  nextModItemId = ModItemIdBase;
  itemsById.clear();
  itemIdByRuntime.clear();
  removedItemIds.clear();
  recipesById.clear();
  questsById.clear();
  dialogsById.clear();
  factionsById.clear();
  patchProvenance.clear();
  patchHistoryLog.clear();
  }

const ItemArchetype* ContentRegistry::findItem(std::string_view canonicalId) const {
  auto it = findWithAlias(itemsById, canonicalId);
  return it != itemsById.end() ? &it->second : nullptr;
  }

const ItemArchetype* ContentRegistry::findItemByRuntimeId(uint32_t runtimeId) const {
  auto it = itemIdByRuntime.find(runtimeId);
  if(it == itemIdByRuntime.end())
    return nullptr;
  return findItem(it->second);
  }

std::optional<uint32_t> ContentRegistry::runtimeIdOfItem(std::string_view canonicalId) const {
  if(const auto* item = findItem(canonicalId))
    return item->runtimeId;
  return std::nullopt;
  }

bool ContentRegistry::isItemDisabled(uint32_t runtimeId) const {
  if(const auto* arch = findItemByRuntimeId(runtimeId))
    return arch->disabled;
  return false;
  }

bool ContentRegistry::isItemDisabled(std::string_view idOrSymbol) const {
  if(idOrSymbol.empty())
    return false;
  std::string lower;
  lower.reserve(idOrSymbol.size());
  for(char c : idOrSymbol)
    lower.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  const std::string key = (lower.find(':') != std::string::npos) ? lower : ("base_gothic:" + lower);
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
  auto eqIgnoreCase = [](std::string_view a, std::string_view b) noexcept {
    if(a.size() != b.size())
      return false;
    for(size_t i = 0; i < a.size(); ++i) {
      if(std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
        return false;
      }
    return true;
    };
  std::vector<const RecipeDef*> out;
  for(const auto& [id, rec] : recipesById) {
    if(!rec.disabled && eqIgnoreCase(rec.stationScheme, stationScheme))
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
  std::string upperNpc(npcSymbol);
  for(char& ch : upperNpc)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));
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
  for(auto it = patchHistoryLog.rbegin(); it != patchHistoryLog.rend(); ++it) {
    if(it->domain != domain || it->targetId != targetId || !fieldsConflict(it->field, field))
      continue;
    if(it->modId != modId) {
      prevMod = it->modId;
      warnings.push_back("Patch conflict on " + targetId + "." + field + ": '" + modId +
                         "' overwrites '" + prevMod + "'");
      break;
      }
    if(it->field == field || isFieldPrefixConflict(it->field, field))
      break;
    }
  patchProvenance[key] = modId;
  patchHistoryLog.push_back(PatchProvenanceRecord{
    std::string(domain), targetId, field, std::string(op),
    modId, std::move(prevMod), static_cast<uint64_t>(patchHistoryLog.size())});
  }

} // namespace modkit
