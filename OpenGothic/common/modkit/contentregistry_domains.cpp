#include "contentregistry.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>

namespace modkit {

namespace {

template <class MapT>
auto findWithAlias(const MapT& map, std::string_view id) -> typename MapT::const_iterator {
  if(auto it = map.find(id); it != map.end())
    return it;
  const std::string alias = ContentRegistry::canonicalAliasId(id);
  if(alias != id) {
    if(auto it = map.find(alias); it != map.end())
      return it;
    }
  return map.end();
  }

template <class MapT>
bool hasWithAlias(const MapT& map, std::string_view id) {
  return findWithAlias(map, id) != map.end();
  }

std::string strOf(const rapidjson::Value& obj, const char* key, std::string_view fallback = {}) {
  if(auto it = obj.FindMember(key); it != obj.MemberEnd() && it->value.IsString())
    return std::string(it->value.GetString(), it->value.GetStringLength());
  return std::string(fallback);
  }

std::string strOfAny(const rapidjson::Value& obj, const char* key1, const char* key2,
                     std::string_view fallback = {}) {
  if(auto it = obj.FindMember(key1); it != obj.MemberEnd() && it->value.IsString())
    return std::string(it->value.GetString(), it->value.GetStringLength());
  return strOf(obj, key2, fallback);
  }

bool eqIgnoreCase(std::string_view a, std::string_view b) noexcept {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i) {
    if(std::tolower(static_cast<unsigned char>(a[i])) !=
       std::tolower(static_cast<unsigned char>(b[i])))
      return false;
    }
  return true;
  }

bool readVec3(const rapidjson::Value& val, Vec3f& out) {
  if(val.IsArray() && val.Size() == 3 &&
     val[0].IsNumber() && val[1].IsNumber() && val[2].IsNumber()) {
    out = Vec3f{float(val[0].GetDouble()), float(val[1].GetDouble()), float(val[2].GetDouble())};
    return true;
    }
  if(val.IsObject() &&
     val.HasMember("x") && val["x"].IsNumber() &&
     val.HasMember("y") && val["y"].IsNumber() &&
     val.HasMember("z") && val["z"].IsNumber()) {
    out = Vec3f{float(val["x"].GetDouble()), float(val["y"].GetDouble()), float(val["z"].GetDouble())};
    return true;
    }
  return false;
  }

bool parseTradeGrantArray(const rapidjson::Value& obj, const char* key,
                          std::vector<TradeGrantDef>& out, std::string& error) {
  auto it = obj.FindMember(key);
  if(it == obj.MemberEnd())
    return true;
  if(!it->value.IsArray()) {
    error = std::string("Trade field '") + key + "' must be an array";
    return false;
    }
  for(const auto& entry : it->value.GetArray()) {
    if(!entry.IsObject()) {
      error = std::string("Trade field '") + key + "' entry must be an object";
      return false;
      }
    TradeGrantDef grant;
    grant.itemId     = strOfAny(entry, "item_id", "item");
    grant.itemSymbol = strOf(entry, "item_symbol");
    if(grant.itemId.empty() && grant.itemSymbol.empty()) {
      error = std::string("Trade grant in '") + key + "' requires 'item_id' or 'item_symbol'";
      return false;
      }
    if(auto aIt = entry.FindMember("amount"); aIt != entry.MemberEnd() && aIt->value.IsUint())
      grant.amount = std::max(1u, aIt->value.GetUint());
    else if(auto cIt = entry.FindMember("count"); cIt != entry.MemberEnd() && cIt->value.IsUint())
      grant.amount = std::max(1u, cIt->value.GetUint());
    out.push_back(std::move(grant));
    }
  return true;
  }

bool validateDomainOwnership(bool frozen, std::string_view kindLabel,
                             const std::string& id, std::string& ownerMod, std::string& error) {
  if(frozen) {
    error = std::string("ContentRegistry is frozen; cannot register ") + std::string(kindLabel) +
            " '" + id + "'";
    return false;
    }
  if(!ContentRegistry::isValidCanonicalId(id)) {
    error = std::string("Invalid canonical ") + std::string(kindLabel) + " id '" + id + "'";
    return false;
    }
  const std::string_view ns = ContentRegistry::namespaceOf(id);
  if(ownerMod.empty())
    ownerMod = std::string(ns);
  else if(ownerMod != ns) {
    error = "Mod '" + ownerMod + "' cannot register " + std::string(kindLabel) + " '" + id +
            "' outside its namespace";
    return false;
    }
  return true;
  }

bool parseStringEntriesArray(const ContentRegistry& /*unused*/,
                             const rapidjson::Value& arr, const std::string& modId,
                             std::string_view defaultCategory,
                             ContentRegistry& reg, std::string& error) {
  if(!arr.IsArray()) {
    error = "String domain table must be an array";
    return false;
    }
  for(const auto& val : arr.GetArray()) {
    if(!val.IsObject()) {
      error = "String entry must be an object";
      return false;
      }
    StringEntryDef def;
    def.ownerMod = modId;
    def.id       = strOf(val, "id");
    def.category = strOf(val, "category", defaultCategory);
    def.speaker  = strOf(val, "speaker");
    def.audio    = strOf(val, "audio");
    if(auto it = val.FindMember("voice"); it != val.MemberEnd() && it->value.IsInt())
      def.voice = it->value.GetInt();
    if(auto it = val.FindMember("disabled"); it != val.MemberEnd() && it->value.IsBool())
      def.disabled = it->value.GetBool();
    if(auto tIt = val.FindMember("text"); tIt != val.MemberEnd()) {
      if(tIt->value.IsString()) {
        def.text.emplace("default", std::string(tIt->value.GetString(), tIt->value.GetStringLength()));
        } else if(tIt->value.IsObject()) {
        for(auto m = tIt->value.MemberBegin(); m != tIt->value.MemberEnd(); ++m) {
          if(m->value.IsString()) {
            def.text.emplace(
              std::string(m->name.GetString(), m->name.GetStringLength()),
              std::string(m->value.GetString(), m->value.GetStringLength()));
            }
          }
        } else {
        error = "String entry '" + def.id + "' field 'text' must be a string or locale object";
        return false;
        }
      }
    if(!reg.registerString(std::move(def), error))
      return false;
    }
  return true;
  }

} // namespace

bool ContentRegistry::registerTrade(TradeDef def, std::string& error) {
  if(!validateDomainOwnership(frozen, "trade", def.id, def.ownerMod, error))
    return false;
  if(hasWithAlias(tradesById, def.id)) {
    error = "Duplicate trade id '" + def.id + "'";
    return false;
    }
  const std::string key = def.id;
  tradesById.emplace(key, std::move(def));
  return true;
  }

bool ContentRegistry::registerTrophy(TrophyDef def, std::string& error) {
  if(!validateDomainOwnership(frozen, "trophy", def.id, def.ownerMod, error))
    return false;
  if(hasWithAlias(trophiesById, def.id)) {
    error = "Duplicate trophy id '" + def.id + "'";
    return false;
    }
  const std::string key = def.id;
  trophiesById.emplace(key, std::move(def));
  return true;
  }

bool ContentRegistry::registerPlacement(PlacementDef def, std::string& error) {
  if(!validateDomainOwnership(frozen, "placement", def.id, def.ownerMod, error))
    return false;
  if(hasWithAlias(placementsById, def.id)) {
    error = "Duplicate placement id '" + def.id + "'";
    return false;
    }
  const std::string key = def.id;
  placementsById.emplace(key, std::move(def));
  return true;
  }

bool ContentRegistry::registerRoutine(RoutineDef def, std::string& error) {
  if(!validateDomainOwnership(frozen, "routine", def.id, def.ownerMod, error))
    return false;
  if(hasWithAlias(routinesById, def.id)) {
    error = "Duplicate routine id '" + def.id + "'";
    return false;
    }
  const std::string key = def.id;
  routinesById.emplace(key, std::move(def));
  return true;
  }

bool ContentRegistry::registerActivity(ActivityDef def, std::string& error) {
  if(!validateDomainOwnership(frozen, "activity", def.id, def.ownerMod, error))
    return false;
  if(hasWithAlias(activitiesById, def.id)) {
    error = "Duplicate activity id '" + def.id + "'";
    return false;
    }
  const std::string key = def.id;
  activitiesById.emplace(key, std::move(def));
  return true;
  }

bool ContentRegistry::registerString(StringEntryDef def, std::string& error) {
  if(!validateDomainOwnership(frozen, "string", def.id, def.ownerMod, error))
    return false;
  if(hasWithAlias(stringsById, def.id)) {
    error = "Duplicate string id '" + def.id + "'";
    return false;
    }
  const std::string key = def.id;
  stringsById.emplace(key, std::move(def));
  return true;
  }

const TradeDef* ContentRegistry::findTrade(std::string_view canonicalId) const {
  auto it = findWithAlias(tradesById, canonicalId);
  return it != tradesById.end() ? &it->second : nullptr;
  }

std::vector<const TradeDef*> ContentRegistry::tradesForTrader(std::string_view traderIdOrSymbol) const {
  const std::string targetResolved = resolveCanonicalId(traderIdOrSymbol);
  std::vector<const TradeDef*> out;
  for(const auto& [id, def] : tradesById) {
    if(def.disabled)
      continue;
    if(eqIgnoreCase(def.traderId, traderIdOrSymbol) ||
       resolveCanonicalId(def.traderId) == targetResolved)
      out.push_back(&def);
    }
  return out;
  }

const TrophyDef* ContentRegistry::findTrophy(std::string_view canonicalId) const {
  auto it = findWithAlias(trophiesById, canonicalId);
  return it != trophiesById.end() ? &it->second : nullptr;
  }

std::vector<const TrophyDef*> ContentRegistry::trophiesForTarget(std::string_view targetOrSpecies) const {
  const std::string targetResolved = resolveCanonicalId(targetOrSpecies);
  std::vector<const TrophyDef*> out;
  for(const auto& [id, def] : trophiesById) {
    if(def.disabled)
      continue;
    if(eqIgnoreCase(def.target, targetOrSpecies) ||
       resolveCanonicalId(def.target) == targetResolved)
      out.push_back(&def);
    }
  return out;
  }

const PlacementDef* ContentRegistry::findPlacement(std::string_view canonicalId) const {
  auto it = findWithAlias(placementsById, canonicalId);
  return it != placementsById.end() ? &it->second : nullptr;
  }

std::vector<const PlacementDef*> ContentRegistry::placementsForWorld(std::string_view worldIdOrName) const {
  const std::string worldResolved = resolveCanonicalId(worldIdOrName);
  std::vector<const PlacementDef*> out;
  for(const auto& [id, def] : placementsById) {
    if(def.disabled)
      continue;
    if(eqIgnoreCase(def.worldId, worldIdOrName) ||
       resolveCanonicalId(def.worldId) == worldResolved)
      out.push_back(&def);
    }
  return out;
  }

const RoutineDef* ContentRegistry::findRoutine(std::string_view canonicalId) const {
  auto it = findWithAlias(routinesById, canonicalId);
  return it != routinesById.end() ? &it->second : nullptr;
  }

std::vector<const RoutineDef*> ContentRegistry::routinesForNpc(std::string_view npcIdOrSymbol) const {
  const std::string npcResolved = resolveCanonicalId(npcIdOrSymbol);
  std::vector<const RoutineDef*> out;
  for(const auto& [id, def] : routinesById) {
    if(def.disabled)
      continue;
    if(eqIgnoreCase(def.npcId, npcIdOrSymbol) ||
       resolveCanonicalId(def.npcId) == npcResolved)
      out.push_back(&def);
    }
  return out;
  }

const ActivityDef* ContentRegistry::findActivity(std::string_view canonicalId) const {
  auto it = findWithAlias(activitiesById, canonicalId);
  return it != activitiesById.end() ? &it->second : nullptr;
  }

const StringEntryDef* ContentRegistry::findString(std::string_view canonicalId) const {
  auto it = findWithAlias(stringsById, canonicalId);
  return it != stringsById.end() ? &it->second : nullptr;
  }

std::string_view ContentRegistry::findStringText(std::string_view canonicalId,
                                                 std::string_view locale) const {
  const auto* entry = findString(canonicalId);
  if(entry == nullptr || entry->disabled)
    return {};
  if(!locale.empty()) {
    if(auto it = entry->text.find(std::string(locale)); it != entry->text.end())
      return it->second;
    }
  if(auto it = entry->text.find("default"); it != entry->text.end())
    return it->second;
  return {};
  }

bool ContentRegistry::loadDomainsJson(const std::string& modId, std::string_view jsonText,
                                      std::string& error) {
  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid JSON in mod domain data file";
    return false;
    }

  // --- trades ---
  if(auto tIt = doc.FindMember("trades"); tIt != doc.MemberEnd()) {
    if(!tIt->value.IsArray()) {
      error = "Field 'trades' must be an array";
      return false;
      }
    for(const auto& tVal : tIt->value.GetArray()) {
      if(!tVal.IsObject()) {
        error = "Trade entry must be an object";
        return false;
        }
      TradeDef def;
      def.ownerMod     = modId;
      def.id           = strOf(tVal, "id");
      def.traderId     = strOfAny(tVal, "trader_id", "trader");
      def.functionName = strOfAny(tVal, "function_name", "function");
      if(auto it = tVal.FindMember("disabled"); it != tVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto bIt = tVal.FindMember("batches"); bIt != tVal.MemberEnd()) {
        if(!bIt->value.IsArray()) {
          error = "Trade '" + def.id + "' field 'batches' must be an array";
          return false;
          }
        for(const auto& bVal : bIt->value.GetArray()) {
          if(!bVal.IsObject()) {
            error = "Trade '" + def.id + "' batch entry must be an object";
            return false;
            }
          TradeBatchDef batch;
          batch.id = strOf(bVal, "id");
          if(auto it = bVal.FindMember("minimum_chapter"); it != bVal.MemberEnd() && it->value.IsInt())
            batch.minimumChapter = it->value.GetInt();
          if(auto it = bVal.FindMember("requires_old_world"); it != bVal.MemberEnd() && it->value.IsBool())
            batch.requiresOldWorld = it->value.GetBool();
          if(auto it = bVal.FindMember("once"); it != bVal.MemberEnd() && it->value.IsBool())
            batch.once = it->value.GetBool();
          batch.bonusCondition = strOf(bVal, "bonus_condition");
          if(!parseTradeGrantArray(bVal, "grants", batch.grants, error))
            return false;
          if(!parseTradeGrantArray(bVal, "bonus_grants", batch.bonusGrants, error))
            return false;
          if(!parseTradeGrantArray(bVal, "following_grants", batch.followingGrants, error))
            return false;
          def.batches.push_back(std::move(batch));
          }
        }
      if(!registerTrade(std::move(def), error))
        return false;
      }
    }

  // --- trophies ---
  if(auto trIt = doc.FindMember("trophies"); trIt != doc.MemberEnd()) {
    if(!trIt->value.IsArray()) {
      error = "Field 'trophies' must be an array";
      return false;
      }
    for(const auto& trVal : trIt->value.GetArray()) {
      if(!trVal.IsObject()) {
        error = "Trophy entry must be an object";
        return false;
        }
      TrophyDef def;
      def.ownerMod = modId;
      def.id       = strOf(trVal, "id");
      def.target   = strOf(trVal, "target");
      def.talent   = strOf(trVal, "talent");
      if(auto it = trVal.FindMember("chance_threshold"); it != trVal.MemberEnd() && it->value.IsInt())
        def.chanceThreshold = it->value.GetInt();
      if(auto it = trVal.FindMember("chance_exact"); it != trVal.MemberEnd() && it->value.IsBool())
        def.chanceExact = it->value.GetBool();
      if(auto it = trVal.FindMember("disabled"); it != trVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto gIt = trVal.FindMember("grants"); gIt != trVal.MemberEnd()) {
        if(!gIt->value.IsArray()) {
          error = "Trophy '" + def.id + "' field 'grants' must be an array";
          return false;
          }
        for(const auto& gVal : gIt->value.GetArray()) {
          if(!gVal.IsObject()) {
            error = "Trophy '" + def.id + "' grant must be an object";
            return false;
            }
          TrophyGrantDef grant;
          grant.itemId = strOfAny(gVal, "item_id", "item");
          if(grant.itemId.empty()) {
            error = "Trophy '" + def.id + "' grant requires 'item_id'";
            return false;
            }
          if(auto it = gVal.FindMember("amount"); it != gVal.MemberEnd() && it->value.IsUint())
            grant.amount = std::max(1u, it->value.GetUint());
          else if(auto cIt = gVal.FindMember("count"); cIt != gVal.MemberEnd() && cIt->value.IsUint())
            grant.amount = std::max(1u, cIt->value.GetUint());
          if(auto it = gVal.FindMember("chance"); it != gVal.MemberEnd() && it->value.IsNumber())
            grant.chance = float(it->value.GetDouble());
          def.grants.push_back(std::move(grant));
          }
        }
      if(!registerTrophy(std::move(def), error))
        return false;
      }
    }

  // --- placements ---
  if(auto pIt = doc.FindMember("placements"); pIt != doc.MemberEnd()) {
    if(!pIt->value.IsArray()) {
      error = "Field 'placements' must be an array";
      return false;
      }
    for(const auto& pVal : pIt->value.GetArray()) {
      if(!pVal.IsObject()) {
        error = "Placement entry must be an object";
        return false;
        }
      PlacementDef def;
      def.ownerMod       = modId;
      def.id             = strOf(pVal, "id");
      def.worldId        = strOfAny(pVal, "world_id", "world");
      def.kind           = strOf(pVal, "kind", "mob");
      def.archetypeId    = strOfAny(pVal, "archetype_id", "archetype");
      def.vobName        = strOf(pVal, "vob_name");
      def.waypoint       = strOf(pVal, "waypoint");
      def.keyItem        = strOf(pVal, "key_item");
      def.pickLockCombo  = strOf(pVal, "pick_lock_combo");
      def.guildCondition = strOf(pVal, "guild_condition");
      if(auto it = pVal.FindMember("pos"); it != pVal.MemberEnd()) {
        Vec3f pos{};
        if(!readVec3(it->value, pos)) {
          error = "Placement '" + def.id + "' field 'pos' must be [x,y,z] or {x,y,z}";
          return false;
          }
        def.pos = pos;
        }
      if(auto it = pVal.FindMember("yaw"); it != pVal.MemberEnd() && it->value.IsNumber())
        def.yaw = float(it->value.GetDouble());
      if(auto it = pVal.FindMember("locked"); it != pVal.MemberEnd() && it->value.IsBool())
        def.locked = it->value.GetBool();
      if(auto it = pVal.FindMember("chapter"); it != pVal.MemberEnd() && it->value.IsInt())
        def.chapter = it->value.GetInt();
      if(auto it = pVal.FindMember("disabled"); it != pVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto lIt = pVal.FindMember("loot"); lIt != pVal.MemberEnd()) {
        if(!lIt->value.IsArray()) {
          error = "Placement '" + def.id + "' field 'loot' must be an array";
          return false;
          }
        for(const auto& lVal : lIt->value.GetArray()) {
          if(!lVal.IsObject()) {
            error = "Placement '" + def.id + "' loot entry must be an object";
            return false;
            }
          NpcInventoryEntry inv;
          inv.itemId = strOfAny(lVal, "item_id", "item");
          if(inv.itemId.empty()) {
            error = "Placement '" + def.id + "' loot entry requires 'item_id'";
            return false;
            }
          if(auto it = lVal.FindMember("count"); it != lVal.MemberEnd() && it->value.IsUint())
            inv.count = std::max(1u, it->value.GetUint());
          else if(auto aIt = lVal.FindMember("amount"); aIt != lVal.MemberEnd() && aIt->value.IsUint())
            inv.count = std::max(1u, aIt->value.GetUint());
          def.loot.push_back(std::move(inv));
          }
        }
      if(!registerPlacement(std::move(def), error))
        return false;
      }
    }

  // --- routines ---
  if(auto rIt = doc.FindMember("routines"); rIt != doc.MemberEnd()) {
    if(!rIt->value.IsArray()) {
      error = "Field 'routines' must be an array";
      return false;
      }
    for(const auto& rVal : rIt->value.GetArray()) {
      if(!rVal.IsObject()) {
        error = "Routine entry must be an object";
        return false;
        }
      RoutineDef def;
      def.ownerMod = modId;
      def.id       = strOf(rVal, "id");
      def.npcId    = strOfAny(rVal, "npc_id", "npc");
      if(auto it = rVal.FindMember("disabled"); it != rVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto rowsIt = rVal.FindMember("rows"); rowsIt != rVal.MemberEnd()) {
        if(!rowsIt->value.IsArray()) {
          error = "Routine '" + def.id + "' field 'rows' must be an array";
          return false;
          }
        for(const auto& rowVal : rowsIt->value.GetArray()) {
          if(!rowVal.IsObject()) {
            error = "Routine '" + def.id + "' row must be an object";
            return false;
            }
          RoutineRowDef row;
          if(auto it = rowVal.FindMember("start_hour"); it != rowVal.MemberEnd() && it->value.IsInt())
            row.startHour = it->value.GetInt();
          if(auto it = rowVal.FindMember("start_minute"); it != rowVal.MemberEnd() && it->value.IsInt())
            row.startMinute = it->value.GetInt();
          if(auto it = rowVal.FindMember("end_hour"); it != rowVal.MemberEnd() && it->value.IsInt())
            row.endHour = it->value.GetInt();
          if(auto it = rowVal.FindMember("end_minute"); it != rowVal.MemberEnd() && it->value.IsInt())
            row.endMinute = it->value.GetInt();
          row.stateId  = strOfAny(rowVal, "state_id", "state");
          row.waypoint = strOf(rowVal, "waypoint");
          def.rows.push_back(std::move(row));
          }
        }
      if(!registerRoutine(std::move(def), error))
        return false;
      }
    }

  // --- activities ---
  if(auto aIt = doc.FindMember("activities"); aIt != doc.MemberEnd()) {
    if(!aIt->value.IsArray()) {
      error = "Field 'activities' must be an array";
      return false;
      }
    for(const auto& aVal : aIt->value.GetArray()) {
      if(!aVal.IsObject()) {
        error = "Activity entry must be an object";
        return false;
        }
      ActivityDef def;
      def.ownerMod        = modId;
      def.id              = strOf(aVal, "id");
      def.kind            = strOf(aVal, "kind", "mob");
      def.scheme          = strOf(aVal, "scheme");
      def.approach        = strOf(aVal, "approach", "nearest_waypoint");
      def.perceptionsHook = strOf(aVal, "perceptions_hook");
      if(auto it = aVal.FindMember("approach_distance"); it != aVal.MemberEnd() && it->value.IsInt())
        def.approachDistance = it->value.GetInt();
      if(auto it = aVal.FindMember("walk_mode"); it != aVal.MemberEnd() && it->value.IsInt())
        def.walkMode = it->value.GetInt();
      if(auto it = aVal.FindMember("busy_body_state"); it != aVal.MemberEnd() && it->value.IsInt())
        def.busyBodyState = it->value.GetInt();
      if(auto it = aVal.FindMember("timer_seconds"); it != aVal.MemberEnd() && it->value.IsInt())
        def.timerSeconds = it->value.GetInt();
      if(auto it = aVal.FindMember("disabled"); it != aVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto gIt = aVal.FindMember("gestures"); gIt != aVal.MemberEnd()) {
        if(!gIt->value.IsArray()) {
          error = "Activity '" + def.id + "' field 'gestures' must be an array";
          return false;
          }
        for(const auto& g : gIt->value.GetArray()) {
          if(g.IsString())
            def.gestures.emplace_back(g.GetString(), g.GetStringLength());
          }
        }
      if(!registerActivity(std::move(def), error))
        return false;
      }
    }

  // --- strings / ou / svm ---
  if(auto sIt = doc.FindMember("strings"); sIt != doc.MemberEnd()) {
    if(!parseStringEntriesArray(*this, sIt->value, modId, "general", *this, error))
      return false;
    }
  if(auto ouIt = doc.FindMember("ou"); ouIt != doc.MemberEnd()) {
    if(!parseStringEntriesArray(*this, ouIt->value, modId, "ou", *this, error))
      return false;
    }
  if(auto svmIt = doc.FindMember("svm"); svmIt != doc.MemberEnd()) {
    if(!parseStringEntriesArray(*this, svmIt->value, modId, "svm", *this, error))
      return false;
    }

  return true;
  }

bool ContentRegistry::validateDomainsFreeze(std::string& error) const {
  auto validateTradeGrants = [&](const std::string& tradeId, const std::vector<TradeGrantDef>& grants) {
    for(const auto& g : grants) {
      if(g.itemId.empty()) {
        if(g.itemSymbol.empty()) {
          error = "Trade '" + tradeId + "' grant requires 'item_id' or 'item_symbol'";
          return false;
          }
        continue;
        }
      if(findItem(g.itemId) == nullptr) {
        error = "Trade '" + tradeId + "' references unknown item '" + g.itemId + "'";
        return false;
        }
      }
    return true;
    };

  for(const auto& [id, tr] : tradesById) {
    if(tr.disabled)
      continue;
    for(const auto& batch : tr.batches) {
      if(!validateTradeGrants(id, batch.grants) ||
         !validateTradeGrants(id, batch.bonusGrants) ||
         !validateTradeGrants(id, batch.followingGrants))
        return false;
      }
    }

  for(const auto& [id, trophy] : trophiesById) {
    if(trophy.disabled)
      continue;
    for(const auto& g : trophy.grants) {
      if(findItem(g.itemId) == nullptr) {
        error = "Trophy '" + id + "' references unknown item '" + g.itemId + "'";
        return false;
        }
      }
    }

  for(const auto& [id, p] : placementsById) {
    if(p.disabled)
      continue;
    if(isValidCanonicalId(p.worldId) && findWorld(p.worldId) == nullptr) {
      error = "Placement '" + id + "' references unknown world '" + p.worldId + "'";
      return false;
      }
    if(isValidCanonicalId(p.archetypeId)) {
      bool ok = false;
      if(p.kind == "item")
        ok = findItem(p.archetypeId) != nullptr;
      else if(p.kind == "npc")
        ok = findNpc(p.archetypeId) != nullptr;
      else if(p.kind == "mob")
        ok = findMob(p.archetypeId) != nullptr;
      else
        ok = findItem(p.archetypeId) != nullptr ||
             findNpc(p.archetypeId)  != nullptr ||
             findMob(p.archetypeId)  != nullptr;
      if(!ok) {
        error = "Placement '" + id + "' references unknown archetype '" + p.archetypeId + "'";
        return false;
        }
      }
    if(!p.keyItem.empty() && isValidCanonicalId(p.keyItem) && findItem(p.keyItem) == nullptr) {
      error = "Placement '" + id + "' references unknown key_item '" + p.keyItem + "'";
      return false;
      }
    for(const auto& loot : p.loot) {
      if(findItem(loot.itemId) == nullptr) {
        error = "Placement '" + id + "' loot references unknown item '" + loot.itemId + "'";
        return false;
        }
      }
    }

  return true;
  }

void ContentRegistry::clearDomains() {
  tradesById.clear();
  trophiesById.clear();
  placementsById.clear();
  routinesById.clear();
  activitiesById.clear();
  stringsById.clear();
  }

} // namespace modkit
