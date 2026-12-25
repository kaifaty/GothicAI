#include "contentregistry.h"
#include "contentregistry_internal.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cmath>

namespace modkit {

namespace {

using detail::eqIgnoreCase;
using detail::findWithAlias;
using detail::hasWithAlias;
using detail::readVec3;
using detail::strOf;
using detail::strOfAny;

bool parseTradeGrantArray(const rapidjson::Value& obj, const char* key,
                          std::vector<TradeGrantDef>& out, std::string& error) {
  auto it = obj.FindMember(key);
  if(it == obj.MemberEnd())
    return true;
  return detail::parseTradeGrantArray(it->value, out, false, key, error);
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
  if(frozen) {
    const std::string low = detail::toLowerAscii(traderIdOrSymbol);
    const std::string res = detail::toLowerAscii(resolveCanonicalId(traderIdOrSymbol));
    auto it1 = frozenTradesByTrader.find(low);
    if(res == low)
      return it1 != frozenTradesByTrader.end() ? it1->second : std::vector<const TradeDef*>{};
    auto it2 = frozenTradesByTrader.find(res);
    if(it1 == frozenTradesByTrader.end())
      return it2 != frozenTradesByTrader.end() ? it2->second : std::vector<const TradeDef*>{};
    if(it2 == frozenTradesByTrader.end())
      return it1->second;
    std::vector<const TradeDef*> merged = it1->second;
    for(const auto* p : it2->second)
      if(std::find(merged.begin(), merged.end(), p) == merged.end())
        merged.push_back(p);
    std::sort(merged.begin(), merged.end(), [](const TradeDef* a, const TradeDef* b) { return a->id < b->id; });
    return merged;
    }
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
  if(frozen) {
    const std::string low = detail::toLowerAscii(targetOrSpecies);
    const std::string res = detail::toLowerAscii(resolveCanonicalId(targetOrSpecies));
    auto it1 = frozenTrophiesByTarget.find(low);
    if(res == low)
      return it1 != frozenTrophiesByTarget.end() ? it1->second : std::vector<const TrophyDef*>{};
    auto it2 = frozenTrophiesByTarget.find(res);
    if(it1 == frozenTrophiesByTarget.end())
      return it2 != frozenTrophiesByTarget.end() ? it2->second : std::vector<const TrophyDef*>{};
    if(it2 == frozenTrophiesByTarget.end())
      return it1->second;
    std::vector<const TrophyDef*> merged = it1->second;
    for(const auto* p : it2->second)
      if(std::find(merged.begin(), merged.end(), p) == merged.end())
        merged.push_back(p);
    std::sort(merged.begin(), merged.end(), [](const TrophyDef* a, const TrophyDef* b) { return a->id < b->id; });
    return merged;
    }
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
  if(frozen) {
    const std::string low = detail::toLowerAscii(worldIdOrName);
    const std::string res = detail::toLowerAscii(resolveCanonicalId(worldIdOrName));
    auto it1 = frozenPlacementsByWorld.find(low);
    if(res == low)
      return it1 != frozenPlacementsByWorld.end() ? it1->second : std::vector<const PlacementDef*>{};
    auto it2 = frozenPlacementsByWorld.find(res);
    if(it1 == frozenPlacementsByWorld.end())
      return it2 != frozenPlacementsByWorld.end() ? it2->second : std::vector<const PlacementDef*>{};
    if(it2 == frozenPlacementsByWorld.end())
      return it1->second;
    std::vector<const PlacementDef*> merged = it1->second;
    for(const auto* p : it2->second)
      if(std::find(merged.begin(), merged.end(), p) == merged.end())
        merged.push_back(p);
    std::sort(merged.begin(), merged.end(), [](const PlacementDef* a, const PlacementDef* b) { return a->id < b->id; });
    return merged;
    }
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
  if(frozen) {
    const std::string low = detail::toLowerAscii(npcIdOrSymbol);
    const std::string res = detail::toLowerAscii(resolveCanonicalId(npcIdOrSymbol));
    auto it1 = frozenRoutinesByNpc.find(low);
    if(res == low)
      return it1 != frozenRoutinesByNpc.end() ? it1->second : std::vector<const RoutineDef*>{};
    auto it2 = frozenRoutinesByNpc.find(res);
    if(it1 == frozenRoutinesByNpc.end())
      return it2 != frozenRoutinesByNpc.end() ? it2->second : std::vector<const RoutineDef*>{};
    if(it2 == frozenRoutinesByNpc.end())
      return it1->second;
    std::vector<const RoutineDef*> merged = it1->second;
    for(const auto* p : it2->second)
      if(std::find(merged.begin(), merged.end(), p) == merged.end())
        merged.push_back(p);
    std::sort(merged.begin(), merged.end(), [](const RoutineDef* a, const RoutineDef* b) { return a->id < b->id; });
    return merged;
    }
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

bool ContentRegistry::loadDomainsDoc(const std::string& modId, const void* docPtr,
                                     std::string& error) {
  if(docPtr == nullptr) {
    error = "Invalid JSON in mod domain data file";
    return false;
    }
  const auto& doc = *static_cast<const rapidjson::Document*>(docPtr);
  if(!doc.IsObject()) {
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
      if((def.kind!="entity" && def.kind!="npc" && def.kind!="mob" && def.kind!="item") || (def.kind!="entity" && pVal.HasMember("components"))) {
        error=def.id+": use kind entity with components";
        return false;
        }
      if(def.kind=="entity") {
        for(const auto& field:pVal.GetObject()) {
          const std::string_view k(field.name.GetString(),field.name.GetStringLength());
          if(k=="id" || k=="kind" || k=="pos" || k=="world_id" || k=="components") continue;
          if(k=="disabled" && field.value.IsBool()) continue;
          if(k=="yaw" && field.value.IsNumber() && std::isfinite(field.value.GetFloat())) continue;
          error=def.id+": invalid entity field "+std::string(k);
          return false;
          }
        const auto parts=pVal.FindMember("components");
        if(def.id.find('/')!=std::string::npos || !pVal.HasMember("world_id") || def.worldId.empty() || !pVal.HasMember("pos") || parts==pVal.MemberEnd() || !parts->value.IsObject()) {
          error=def.id+": expected world_id, pos and components";
          return false;
          }
        for(const auto& field:parts->value.GetObject()) {
          const std::string name(field.name.GetString(),field.name.GetStringLength());
          if((name=="model" || name=="collision") && field.value.IsString() && field.value.GetStringLength()>0)
            (name=="model" ? def.model : def.collision).assign(field.value.GetString(),field.value.GetStringLength());
          else if(name=="mass_kg" && field.value.IsNumber() && std::isfinite(field.value.GetFloat()) && field.value.GetFloat()>0)
            def.massKg=field.value.GetFloat();
          else {
            error=def.id+": invalid component field "+name;
            return false;
            }
          }
        if((def.model.empty() && def.collision.empty()) || (def.massKg>0 && def.collision.empty())) {
          error=def.id+": missing model or collision, mass_kg requires collision";
          return false;
          }
        }
      def.placementKey        = strOf(pVal, "placement_key");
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
      if(auto it = aVal.FindMember("use_state"); it != aVal.MemberEnd() && it->value.IsInt())
        def.useState = it->value.GetInt();
      if(auto it = aVal.FindMember("leave_state"); it != aVal.MemberEnd() && it->value.IsInt())
        def.leaveState = it->value.GetInt();
      if(auto it = aVal.FindMember("loop_result"); it != aVal.MemberEnd() && it->value.IsInt())
        def.loopResult = it->value.GetInt();
      if(auto it = aVal.FindMember("skip_approach_when_busy"); it != aVal.MemberEnd() && it->value.IsBool())
        def.skipApproachWhenBusy = it->value.GetBool();
      def.requiredItem  = strOf(aVal, "required_item");
      if(auto it = aVal.FindMember("equip_item"); it != aVal.MemberEnd() && it->value.IsBool())
        def.equipItem = it->value.GetBool();
      def.itemEndAction = strOf(aVal, "item_end_action");
      def.endItem       = strOf(aVal, "end_item");
      if(auto it = aVal.FindMember("roll_range"); it != aVal.MemberEnd() && it->value.IsInt())
        def.rollRange = it->value.GetInt();
      def.rollVariable = strOf(aVal, "roll_variable");
      if(auto it = aVal.FindMember("gesture_thresholds"); it != aVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& x : it->value.GetArray())
          if(x.IsInt())
            def.gestureThresholds.push_back(x.GetInt());
        }
      def.pointForm      = strOf(aVal, "point_form");
      def.enterAnimation = strOf(aVal, "enter_animation");
      def.leaveAnimation = strOf(aVal, "leave_animation");
      if(auto it = aVal.FindMember("leave_body_state"); it != aVal.MemberEnd() && it->value.IsInt())
        def.leaveBodyState = it->value.GetInt();
      if(auto it = aVal.FindMember("initial_stage"); it != aVal.MemberEnd() && it->value.IsInt())
        def.initialStage = it->value.GetInt();
      if(auto it = aVal.FindMember("walking_stage"); it != aVal.MemberEnd() && it->value.IsInt())
        def.walkingStage = it->value.GetInt();
      if(auto it = aVal.FindMember("arrived_stage"); it != aVal.MemberEnd() && it->value.IsInt())
        def.arrivedStage = it->value.GetInt();
      if(auto it = aVal.FindMember("pose_stage"); it != aVal.MemberEnd() && it->value.IsInt())
        def.poseStage = it->value.GetInt();
      if(auto it = aVal.FindMember("gesture_reset_timers"); it != aVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& x : it->value.GetArray())
          if(x.IsBool())
            def.gestureResetTimers.push_back(x.GetBool());
        }
      def.portalEventFunction = strOf(aVal, "portal_event_function");
      if(auto it = aVal.FindMember("portal_excluded_guild"); it != aVal.MemberEnd() && it->value.IsInt())
        def.portalExcludedGuild = it->value.GetInt();
      if(auto it = aVal.FindMember("portal_trigger_roll"); it != aVal.MemberEnd() && it->value.IsInt())
        def.portalTriggerRoll = it->value.GetInt();
      if(auto it = aVal.FindMember("portal_roll_range"); it != aVal.MemberEnd() && it->value.IsInt())
        def.portalRollRange = it->value.GetInt();
      if(auto it = aVal.FindMember("portal_raven_dead"); it != aVal.MemberEnd() && it->value.IsInt())
        def.portalRavenDead = it->value.GetInt();
      if(auto it = aVal.FindMember("portal_world"); it != aVal.MemberEnd() && it->value.IsInt())
        def.portalWorld = it->value.GetInt();
      if(auto it = aVal.FindMember("min_state_time"); it != aVal.MemberEnd() && it->value.IsInt())
        def.minStateTime = std::max(0, it->value.GetInt());
      def.wakeKind = strOf(aVal, "wake_kind");
      if(auto it = aVal.FindMember("monster_window_start_aivar"); it != aVal.MemberEnd() && it->value.IsInt())
        def.monsterWindowStartAivar = it->value.GetInt();
      if(auto it = aVal.FindMember("monster_window_end_aivar"); it != aVal.MemberEnd() && it->value.IsInt())
        def.monsterWindowEndAivar = it->value.GetInt();
      def.onEnterHook = strOf(aVal, "on_enter_hook");
      def.onExitHook  = strOf(aVal, "on_exit_hook");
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

  // --- scheme_bodystates (optional MobSI scheme -> BodyState int map) ---
  if(auto sbIt = doc.FindMember("scheme_bodystates"); sbIt != doc.MemberEnd()) {
    if(!sbIt->value.IsObject()) {
      error = "Field 'scheme_bodystates' must be an object";
      return false;
      }
    for(auto m = sbIt->value.MemberBegin(); m != sbIt->value.MemberEnd(); ++m) {
      if(m->value.IsInt()) {
        std::string key = detail::toUpperAscii(std::string_view(m->name.GetString(), m->name.GetStringLength()));
        schemeBodystateMap[std::move(key)] = m->value.GetInt();
        }
      }
    }

  // --- perception_ranges (optional perception name -> range cm map) ---
  if(auto prIt = doc.FindMember("perception_ranges"); prIt != doc.MemberEnd()) {
    if(!prIt->value.IsObject()) {
      error = "Field 'perception_ranges' must be an object";
      return false;
      }
    for(auto m = prIt->value.MemberBegin(); m != prIt->value.MemberEnd(); ++m) {
      if(m->value.IsInt()) {
        std::string key(m->name.GetString(), m->name.GetStringLength());
        perceptionRangeMap[std::move(key)] = std::max(0, m->value.GetInt());
        }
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
    if(p.kind=="entity" && (!p.pos || !std::isfinite(p.pos->x) || !std::isfinite(p.pos->y) ||
                           !std::isfinite(p.pos->z) || !std::isfinite(p.yaw) ||
                           p.worldId.empty() || (p.model.empty() && p.collision.empty()) ||
                           (p.massKg>0 && p.collision.empty()))) {
      error="Invalid entity placement after patches: "+id;
      return false;
      }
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

  for(const auto& [id, r] : routinesById) {
    if(r.disabled)
      continue;
    for(const auto& row : r.rows) {
      if(row.startHour < 0 || row.startHour > 24 || row.endHour < 0 || row.endHour > 24 ||
         row.startMinute < 0 || row.startMinute > 59 || row.endMinute < 0 || row.endMinute > 59) {
        error = "Routine '" + id + "' has out-of-range time window";
        return false;
        }
      }
    }

  for(const auto& [id, a] : activitiesById) {
    if(a.disabled)
      continue;
    const bool validKind =
      a.kind == "mob" || a.kind == "point" || a.kind == "item" || a.kind == "sleep" ||
      a.kind == "roam" || a.kind == "monster_scheduler" || a.kind == "movement" ||
      a.kind == "social" || a.kind == "combat" || a.kind == "custom";
    if(!validKind) {
      error = "Activity '" + id + "' has unsupported kind '" + a.kind + "'";
      return false;
      }
    if(!a.wakeKind.empty() &&
       a.wakeKind != "none" && a.wakeKind != "timer" && a.wakeKind != "sleep" &&
       a.wakeKind != "smalltalk" && a.wakeKind != "herald" && a.wakeKind != "concert") {
      error = "Activity '" + id + "' has unsupported wake_kind '" + a.wakeKind + "'";
      return false;
      }
    if(!a.pointForm.empty() &&
       a.pointForm != "guard" && a.pointForm != "campfire" && a.pointForm != "arms_crossed" &&
       a.pointForm != "waypoint" && a.pointForm != "pee") {
      error = "Activity '" + id + "' has unsupported point_form '" + a.pointForm + "'";
      return false;
      }
    if(a.minStateTime < 0) {
      error = "Activity '" + id + "' min_state_time must be >= 0";
      return false;
      }
    if(a.monsterWindowStartAivar != -1 &&
       (a.monsterWindowStartAivar < 0 || a.monsterWindowStartAivar >= 100)) {
      error = "Activity '" + id + "' monster_window_start_aivar out of range [0, 100): " +
              std::to_string(a.monsterWindowStartAivar);
      return false;
      }
    if(a.monsterWindowEndAivar != -1 &&
       (a.monsterWindowEndAivar < 0 || a.monsterWindowEndAivar >= 100)) {
      error = "Activity '" + id + "' monster_window_end_aivar out of range [0, 100): " +
              std::to_string(a.monsterWindowEndAivar);
      return false;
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
  schemeBodystateMap.clear();
  perceptionRangeMap.clear();
  stringsById.clear();
  }

namespace detail {

bool applyActivityExtendedField(ActivityDef& a, std::string_view k, std::string_view /*op*/,
                                const void* jsonValPtr, std::string& error) {
  const auto& val = *static_cast<const rapidjson::Value*>(jsonValPtr);
  auto reqInt = [&](int32_t& dst) -> bool {
    if(!val.IsInt()) { error = "Activity patch '" + std::string(k) + "' expects integer"; return false; }
    dst = val.GetInt();
    return true;
    };
  auto reqBool = [&](bool& dst) -> bool {
    if(!val.IsBool()) { error = "Activity patch '" + std::string(k) + "' expects boolean"; return false; }
    dst = val.GetBool();
    return true;
    };
  auto reqStr = [&](std::string& dst) -> bool {
    if(!val.IsString()) { error = "Activity patch '" + std::string(k) + "' expects string"; return false; }
    dst.assign(val.GetString(), val.GetStringLength());
    return true;
    };

  if(k == "use_state")                  return reqInt(a.useState);
  if(k == "leave_state")                return reqInt(a.leaveState);
  if(k == "loop_result")                return reqInt(a.loopResult);
  if(k == "skip_approach_when_busy")    return reqBool(a.skipApproachWhenBusy);
  if(k == "required_item")              return reqStr(a.requiredItem);
  if(k == "equip_item")                 return reqBool(a.equipItem);
  if(k == "item_end_action")            return reqStr(a.itemEndAction);
  if(k == "end_item")                   return reqStr(a.endItem);
  if(k == "roll_range")                 return reqInt(a.rollRange);
  if(k == "roll_variable")              return reqStr(a.rollVariable);
  if(k == "gesture_thresholds") {
    if(!val.IsArray()) { error = "Activity patch 'gesture_thresholds' expects int array"; return false; }
    a.gestureThresholds.clear();
    for(const auto& x : val.GetArray()) {
      if(!x.IsInt()) { error = "Activity patch 'gesture_thresholds' element must be int"; return false; }
      a.gestureThresholds.push_back(x.GetInt());
      }
    return true;
    }
  if(k == "point_form")                 return reqStr(a.pointForm);
  if(k == "enter_animation")            return reqStr(a.enterAnimation);
  if(k == "leave_animation")            return reqStr(a.leaveAnimation);
  if(k == "leave_body_state")           return reqInt(a.leaveBodyState);
  if(k == "initial_stage")              return reqInt(a.initialStage);
  if(k == "walking_stage")              return reqInt(a.walkingStage);
  if(k == "arrived_stage")              return reqInt(a.arrivedStage);
  if(k == "pose_stage")                 return reqInt(a.poseStage);
  if(k == "gesture_reset_timers") {
    if(!val.IsArray()) { error = "Activity patch 'gesture_reset_timers' expects bool array"; return false; }
    a.gestureResetTimers.clear();
    for(const auto& x : val.GetArray()) {
      if(!x.IsBool()) { error = "Activity patch 'gesture_reset_timers' element must be bool"; return false; }
      a.gestureResetTimers.push_back(x.GetBool());
      }
    return true;
    }
  if(k == "portal_event_function")      return reqStr(a.portalEventFunction);
  if(k == "portal_excluded_guild")      return reqInt(a.portalExcludedGuild);
  if(k == "portal_trigger_roll")        return reqInt(a.portalTriggerRoll);
  if(k == "portal_roll_range")          return reqInt(a.portalRollRange);
  if(k == "portal_raven_dead")          return reqInt(a.portalRavenDead);
  if(k == "portal_world")               return reqInt(a.portalWorld);
  if(k == "min_state_time") {
    int32_t v = 0;
    if(!reqInt(v)) return false;
    a.minStateTime = std::max(0, v);
    return true;
    }
  if(k == "wake_kind")                  return reqStr(a.wakeKind);
  if(k == "monster_window_start_aivar") return reqInt(a.monsterWindowStartAivar);
  if(k == "monster_window_end_aivar")   return reqInt(a.monsterWindowEndAivar);
  if(k == "on_enter_hook")              return reqStr(a.onEnterHook);
  if(k == "on_exit_hook")               return reqStr(a.onExitHook);
  return false;
  }

} // namespace detail

} // namespace modkit
