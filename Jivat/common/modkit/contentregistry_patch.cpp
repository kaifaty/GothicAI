#include "contentregistry.h"
#include "contentregistry_internal.h"
#include "game/rpgvocabulary.h"
#include "world/records/guildrecord.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

namespace {

using detail::PathSeg;
using detail::categoryItemFlags;
using detail::categoryMainFlag;
using detail::expectBool;
using detail::expectFloat;
using detail::expectInt32;
using detail::expectString;
using detail::expectUint32;
using detail::findMutableWithAlias;
using detail::parseDamageIndex;
using detail::parsePatchPath;
using detail::parseStringVector;
using detail::readVec3;
using detail::strOfAny;

bool expectRuleItem(const rapidjson::Value& val, std::string& out, std::string_view field, std::string& error) {
  if(val.IsString() && val.GetStringLength() == 0) {
    error = "Patch field '" + std::string(field) + "' must be a non-empty item ID";
    return false;
    }
  return expectString(val, out, field, error);
  }

bool patchVec3Path(Vec3f& vec, const std::vector<PathSeg>& segs, size_t idx,
                   const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  if(idx == segs.size())
    return readVec3(val, vec, fullPath, error);
  if(idx + 1 != segs.size() || segs[idx].index.has_value()) {
    error = "Invalid Vec3 path '" + std::string(fullPath) + "'";
    return false;
    }
  const std::string& k = segs[idx].key;
  if(k == "x") return expectFloat(val, vec.x, fullPath, error);
  if(k == "y") return expectFloat(val, vec.y, fullPath, error);
  if(k == "z") return expectFloat(val, vec.z, fullPath, error);
  error = "Unsupported Vec3 component '" + k + "' in '" + std::string(fullPath) + "'";
  return false;
  }

void recomputeItemDamage(ItemRecord& rec) {
  int32_t total = 0;
  int32_t mask  = 0;
  for(uint32_t i = 0; i < DamageType::NUM; ++i) {
    if(rec.damage[i] > 0) {
      total += rec.damage[i];
      mask  |= int32_t(1u << i);
      }
    }
  rec.damage_total = total;
  rec.damage_type  = mask;
  }

bool patchStringVectorPath(std::vector<std::string>& vec, const std::vector<PathSeg>& segs, size_t idx,
                           std::string_view op, const rapidjson::Value& val,
                           std::string_view fullPath, std::string& error) {
  return detail::patchStringVector(vec, segs, idx, op, val, fullPath, error, true);
  }

bool parseIntMap(const rapidjson::Value& val, std::map<std::string, int32_t>& dst, bool clearFirst,
                 std::string_view field, std::string& error) {
  if(!val.IsObject()) {
    error = "Patch field '" + std::string(field) + "' must be an object";
    return false;
    }
  if(clearFirst)
    dst.clear();
  for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
    if(!m->value.IsInt()) {
      error = "Map entry '" + std::string(m->name.GetString(), m->name.GetStringLength()) +
              "' in '" + std::string(field) + "' must be int32";
      return false;
      }
    dst[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
    }
  return true;
  }

bool parsePropValue(const rapidjson::Value& val, ItemPropValue& out, std::string_view field, std::string& error) {
  if(val.IsBool())   { out = val.GetBool(); return true; }
  if(val.IsInt64())  { out = val.GetInt64(); return true; }
  if(val.IsNumber()) { out = val.GetDouble(); return true; }
  if(val.IsString()) { out = std::string(val.GetString(), val.GetStringLength()); return true; }
  error = "Custom prop '" + std::string(field) + "' must be scalar";
  return false;
  }

bool parseRecipeIngredientObj(const rapidjson::Value& obj, RecipeIngredient& ing,
                              std::string_view field, std::string& error) {
  if(!obj.IsObject()) {
    error = "Ingredient in '" + std::string(field) + "' must be an object";
    return false;
    }
  ing.itemId = strOfAny(obj, "item", "item_id");
  if(ing.itemId.empty()) {
    error = "Ingredient in '" + std::string(field) + "' requires 'item' or 'item_id'";
    return false;
    }
  if(auto c = obj.FindMember("count"); c != obj.MemberEnd() && c->value.IsUint())
    ing.count = std::max(1u, c->value.GetUint());
  else if(auto a = obj.FindMember("amount"); a != obj.MemberEnd() && a->value.IsUint())
    ing.count = std::max(1u, a->value.GetUint());
  if(auto q = obj.FindMember("min_quality"); q != obj.MemberEnd() && q->value.IsNumber())
    ing.minQuality = float(q->value.GetDouble());
  if(auto t = obj.FindMember("min_temperature"); t != obj.MemberEnd() && t->value.IsNumber())
    ing.minTemperature = float(t->value.GetDouble());
  return true;
  }

bool parseRecipeOutputObj(const rapidjson::Value& obj, RecipeOutput& out,
                          std::string_view field, std::string& error) {
  if(!obj.IsObject()) {
    error = "Output in '" + std::string(field) + "' must be an object";
    return false;
    }
  out.itemId = strOfAny(obj, "item", "item_id");
  if(out.itemId.empty()) {
    error = "Output in '" + std::string(field) + "' requires 'item' or 'item_id'";
    return false;
    }
  if(auto c = obj.FindMember("count"); c != obj.MemberEnd() && c->value.IsUint())
    out.count = std::max(1u, c->value.GetUint());
  else if(auto a = obj.FindMember("amount"); a != obj.MemberEnd() && a->value.IsUint())
    out.count = std::max(1u, a->value.GetUint());
  return true;
  }

bool parseInventoryEntryObj(const rapidjson::Value& obj, NpcInventoryEntry& entry,
                            std::string_view field, std::string& error) {
  if(!obj.IsObject()) {
    error = "Inventory/loot entry in '" + std::string(field) + "' must be an object";
    return false;
    }
  entry.itemId = strOfAny(obj, "item_id", "item");
  if(entry.itemId.empty()) {
    error = "Inventory/loot entry in '" + std::string(field) + "' requires 'item_id'";
    return false;
    }
  if(auto c = obj.FindMember("count"); c != obj.MemberEnd() && c->value.IsUint())
    entry.count = std::max(1u, c->value.GetUint());
  else if(auto a = obj.FindMember("amount"); a != obj.MemberEnd() && a->value.IsUint())
    entry.count = std::max(1u, a->value.GetUint());
  return true;
  }

bool parseTradeGrantObj(const rapidjson::Value& obj, TradeGrantDef& grant,
                        std::string_view field, std::string& error) {
  return detail::parseTradeGrantObj(obj, grant, true, field, error);
  }

bool parseTradeGrantArray(const rapidjson::Value& val, std::vector<TradeGrantDef>& out,
                          std::string_view field, std::string& error) {
  return detail::parseTradeGrantArray(val, out, true, field, error);
  }

bool parseTradeBatchObj(const rapidjson::Value& obj, TradeBatchDef& batch,
                        std::string_view field, std::string& error) {
  if(!obj.IsObject()) {
    error = "Trade batch in '" + std::string(field) + "' must be an object";
    return false;
    }
  if(auto it = obj.FindMember("id"); it != obj.MemberEnd() && it->value.IsString())
    batch.id.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("minimum_chapter"); it != obj.MemberEnd() && it->value.IsInt())
    batch.minimumChapter = it->value.GetInt();
  if(!detail::parseTradeConditions(obj, batch, error))
    return false;
  if(auto it = obj.FindMember("once"); it != obj.MemberEnd() && !expectBool(it->value, batch.once, field, error))
    return false;
  if(auto it = obj.FindMember("grants"); it != obj.MemberEnd()) {
    if(!parseTradeGrantArray(it->value, batch.grants, field, error))
      return false;
    }
  if(auto it = obj.FindMember("bonus_grants"); it != obj.MemberEnd()) {
    if(!parseTradeGrantArray(it->value, batch.bonusGrants, field, error))
      return false;
    }
  if(auto it = obj.FindMember("following_grants"); it != obj.MemberEnd()) {
    if(!parseTradeGrantArray(it->value, batch.followingGrants, field, error))
      return false;
    }
  return true;
  }

bool parseTrophyGrantObj(const rapidjson::Value& obj, TrophyGrantDef& grant,
                         std::string_view field, std::string& error) {
  if(!obj.IsObject()) {
    error = "Trophy grant in '" + std::string(field) + "' must be an object";
    return false;
    }
  grant.itemId = strOfAny(obj, "item_id", "item");
  if(grant.itemId.empty()) {
    error = "Trophy grant in '" + std::string(field) + "' requires 'item_id'";
    return false;
    }
  if(auto a = obj.FindMember("amount"); a != obj.MemberEnd() && a->value.IsUint())
    grant.amount = std::max(1u, a->value.GetUint());
  else if(auto c = obj.FindMember("count"); c != obj.MemberEnd() && c->value.IsUint())
    grant.amount = std::max(1u, c->value.GetUint());
  if(auto ch = obj.FindMember("chance"); ch != obj.MemberEnd() && ch->value.IsNumber())
    grant.chance = std::clamp(float(ch->value.GetDouble()), 0.f, 1.f);
  return true;
  }

bool parseRoutineRowObj(const rapidjson::Value& obj, RoutineRowDef& row,
                        std::string_view field, std::string& error) {
  if(!obj.IsObject()) {
    error = "Routine row in '" + std::string(field) + "' must be an object";
    return false;
    }
  if(auto it = obj.FindMember("start_hour");   it != obj.MemberEnd() && it->value.IsInt()) row.startHour   = it->value.GetInt();
  if(auto it = obj.FindMember("start_minute"); it != obj.MemberEnd() && it->value.IsInt()) row.startMinute = it->value.GetInt();
  if(auto it = obj.FindMember("end_hour");     it != obj.MemberEnd() && it->value.IsInt()) row.endHour     = it->value.GetInt();
  if(auto it = obj.FindMember("end_minute");   it != obj.MemberEnd() && it->value.IsInt()) row.endMinute   = it->value.GetInt();
  row.stateId = strOfAny(obj, "state_id", "state");
  if(auto it = obj.FindMember("waypoint"); it != obj.MemberEnd() && it->value.IsString())
    row.waypoint.assign(it->value.GetString(), it->value.GetStringLength());
  return true;
  }

template <class ElemT, class ParseFn, class KeyFn, class SubPathFn>
bool patchStructVector(std::vector<ElemT>& vec, const std::vector<PathSeg>& segs, size_t idx,
                       std::string_view op, const rapidjson::Value& val,
                       std::string_view fullPath, std::string& error,
                       ParseFn&& parseElem, KeyFn&& getKey, SubPathFn&& patchSubPath) {
  return detail::patchStructVector(
    vec, segs, idx, op, val, fullPath, error,
    std::forward<ParseFn>(parseElem), std::forward<KeyFn>(getKey), std::forward<SubPathFn>(patchSubPath),
    {"item_id", "item", "id", "name", "npc_id", "mob_id", "state_id", "waypoint"});
  }

// --- Per-domain field path applicators ---

bool applyItemPath(ItemArchetype& item, const std::vector<PathSeg>& segs, std::string_view op,
                   const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(k.empty()) { error = "Invalid item patch path '" + std::string(fullPath) + "'"; return false; }

  if(segs.size() == 1) {
    if(k == "base_value" || k == "value") return expectInt32(val, item.record.value, fullPath, error);
    if(k == "name")         return expectString(val, item.record.name, fullPath, error);
    if(k == "name_id")      return expectString(val, item.record.name_id, fullPath, error);
    if(k == "description")  return expectString(val, item.record.description, fullPath, error);
    if(k == "visual")       return expectString(val, item.record.visual, fullPath, error);
    if(k == "visual_change")return expectString(val, item.record.visual_change, fullPath, error);
    if(k == "effect")       return expectString(val, item.record.effect, fullPath, error);
    if(k == "scheme_name")  return expectString(val, item.record.scheme_name, fullPath, error);
    if(k == "weight")       return expectInt32(val, item.record.weight, fullPath, error);
    if(k == "hp")           return expectInt32(val, item.record.hp, fullPath, error);
    if(k == "hp_max")       return expectInt32(val, item.record.hp_max, fullPath, error);
    if(k == "main_flag") {
      if(val.IsUint()) {
        item.record.main_flag = static_cast<int32_t>(val.GetUint());
        return true;
        }
      if(val.IsInt()) {
        item.record.main_flag = val.GetInt();
        return true;
        }
      error = "Patch field '" + std::string(fullPath) + "' must be int32/uint32";
      return false;
      }
    if(k == "flags" && (val.IsUint() || val.IsInt())) {
      if(val.IsUint()) {
        item.record.flags = ItemFlag(val.GetUint());
        return true;
        }
      item.record.flags = ItemFlag(static_cast<uint32_t>(val.GetInt()));
      return true;
      }
    if(k == "category") {
      std::string cat;
      if(!expectString(val, cat, fullPath, error)) return false;
      item.record.main_flag = categoryMainFlag(cat);
      item.record.flags     = categoryItemFlags(cat);
      return true;
      }
    if(k == "range")        return expectInt32(val, item.record.range, fullPath, error);
    if(k == "wear")         return expectInt32(val, item.record.wear, fullPath, error);
    if(k == "material")     return expectInt32(val, item.record.material, fullPath, error);
    if(k == "nutrition")    return expectInt32(val, item.record.nutrition, fullPath, error);
    if(k == "munition")     return expectInt32(val, item.record.munition, fullPath, error);
    if(k == "spell")        return expectInt32(val, item.record.spell, fullPath, error);
    if(k == "mag_circle")   return expectInt32(val, item.record.mag_circle, fullPath, error);
    if(k == "owner_guild")  return expectInt32(val, item.record.owner_guild, fullPath, error);
    if(k == "disguise_guild") return expectInt32(val, item.record.disguise_guild, fullPath, error);
    if(k == "visual_skin")  return expectInt32(val, item.record.visual_skin, fullPath, error);
    if(k == "inv_zbias")    return expectInt32(val, item.record.inv_zbias, fullPath, error);
    if(k == "inv_rot_x")    return expectInt32(val, item.record.inv_rot_x, fullPath, error);
    if(k == "inv_rot_y")    return expectInt32(val, item.record.inv_rot_y, fullPath, error);
    if(k == "inv_rot_z")    return expectInt32(val, item.record.inv_rot_z, fullPath, error);
    if(k == "inv_animate")  return expectInt32(val, item.record.inv_animate, fullPath, error);
    if(k == "damage_total") return expectInt32(val, item.record.damage_total, fullPath, error);
    if(k == "damage_type")  return expectInt32(val, item.record.damage_type, fullPath, error);
    if(k == "stackable")    return expectBool(val, item.stackable, fullPath, error);
    if(k == "disabled")     return expectBool(val, item.disabled, fullPath, error);
    if(k == "damage") {
      if(!val.IsObject()) { error = "Patch 'damage' must be an object"; return false; }
      if(op == "set")
        std::fill(std::begin(item.record.damage), std::end(item.record.damage), 0);
      for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
        uint32_t dIdx = 0;
        const std::string_view dk(m->name.GetString(), m->name.GetStringLength());
        if(!parseDamageIndex(dk, dIdx)) {
          error = "Unknown damage type '" + std::string(dk) + "'";
          return false;
          }
        if(!expectInt32(m->value, item.record.damage[dIdx], fullPath, error))
          return false;
        }
      recomputeItemDamage(item.record);
      return true;
      }
    if(k == "protection") {
      if(!val.IsObject()) { error = "Patch 'protection' must be an object"; return false; }
      if(op == "set")
        std::fill(std::begin(item.record.protection), std::end(item.record.protection), 0);
      for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
        uint32_t dIdx = 0;
        const std::string_view pk(m->name.GetString(), m->name.GetStringLength());
        if(!parseDamageIndex(pk, dIdx)) {
          error = "Unknown protection type '" + std::string(pk) + "'";
          return false;
          }
        if(!expectInt32(m->value, item.record.protection[dIdx], fullPath, error))
          return false;
        }
      return true;
      }
    if(k == "ai_tags")
      return patchStringVectorPath(item.aiTags, segs, 1, op, val, fullPath, error);
    }

  if(k == "damage" && segs.size() == 2) {
    uint32_t dIdx = 0;
    const std::string_view sub = segs[1].index.has_value()
        ? std::string_view{} : std::string_view(segs[1].key);
    if(segs[1].index.has_value() && *segs[1].index < DamageType::NUM)
      dIdx = uint32_t(*segs[1].index);
    else if(sub.empty() || !parseDamageIndex(sub, dIdx)) {
      error = "Unknown damage path '" + std::string(fullPath) + "'";
      return false;
      }
    if(!expectInt32(val, item.record.damage[dIdx], fullPath, error))
      return false;
    recomputeItemDamage(item.record);
    return true;
    }

  if(k == "protection" && segs.size() == 2) {
    uint32_t dIdx = 0;
    if(segs[1].index.has_value() && *segs[1].index < DamageType::NUM)
      dIdx = uint32_t(*segs[1].index);
    else if(segs[1].index.has_value() || !parseDamageIndex(segs[1].key, dIdx)) {
      error = "Unknown protection path '" + std::string(fullPath) + "'";
      return false;
      }
    return expectInt32(val, item.record.protection[dIdx], fullPath, error);
    }

  if(k == "text" && segs.size() == 2 && segs[1].index.has_value() && *segs[1].index < ItemRecord::text_count)
    return expectString(val, item.record.text[*segs[1].index], fullPath, error);
  if(k == "count" && segs.size() == 2 && segs[1].index.has_value() && *segs[1].index < ItemRecord::text_count)
    return expectInt32(val, item.record.count[*segs[1].index], fullPath, error);
  if(k == "cond_atr" && segs.size() == 2 && segs[1].index.has_value() && *segs[1].index < ItemRecord::condition_count)
    return expectInt32(val, item.record.cond_atr[*segs[1].index], fullPath, error);
  if(k == "cond_value" && segs.size() == 2 && segs[1].index.has_value() && *segs[1].index < ItemRecord::condition_count)
    return expectInt32(val, item.record.cond_value[*segs[1].index], fullPath, error);
  if(k == "change_atr" && segs.size() == 2 && segs[1].index.has_value() && *segs[1].index < ItemRecord::condition_count)
    return expectInt32(val, item.record.change_atr[*segs[1].index], fullPath, error);
  if(k == "change_value" && segs.size() == 2 && segs[1].index.has_value() && *segs[1].index < ItemRecord::condition_count)
    return expectInt32(val, item.record.change_value[*segs[1].index], fullPath, error);

  if(k == "ai_tags")
    return patchStringVectorPath(item.aiTags, segs, 1, op, val, fullPath, error);

  if(k == "default_props" && segs.size() >= 2) {
    if(!item.defaultProps.has_value())
      item.defaultProps = ItemInstanceProps{};
    const std::string& pk = segs[1].key;
    if(segs.size() == 2) {
      if(pk == "quality")         { float f = 0; if(!expectFloat(val, f, fullPath, error)) return false; item.defaultProps->quality = f; return true; }
      if(pk == "durability")      { float f = 0; if(!expectFloat(val, f, fullPath, error)) return false; item.defaultProps->durability = f; return true; }
      if(pk == "max_durability")  { float f = 0; if(!expectFloat(val, f, fullPath, error)) return false; item.defaultProps->maxDurability = f; return true; }
      if(pk == "temperature")     { float f = 0; if(!expectFloat(val, f, fullPath, error)) return false; item.defaultProps->temperature = f; return true; }
      if(pk == "unique")          return expectBool(val, item.defaultProps->unique, fullPath, error);
      }
    if(pk == "custom" && segs.size() == 3 && !segs[2].index.has_value()) {
      ItemPropValue pv;
      if(!parsePropValue(val, pv, fullPath, error)) return false;
      item.defaultProps->custom[segs[2].key] = std::move(pv);
      return true;
      }
    }

  return detail::applyItemEffectField(item, fullPath, op, &val, error);
  }

bool applyRecipePath(RecipeDef& rec, const std::vector<PathSeg>& segs, std::string_view op,
                     const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "title")             return expectString(val, rec.title, fullPath, error);
    if(k == "station_scheme")    return expectString(val, rec.stationScheme, fullPath, error);
    if(k == "requires_tool")     return expectString(val, rec.requiresTool, fullPath, error);
    if(k == "can_craft_hook")    return expectString(val, rec.canCraftHook, fullPath, error);
    if(k == "compute_props_hook")return expectString(val, rec.computePropsHook, fullPath, error);
    if(k == "disabled")          return expectBool(val, rec.disabled, fullPath, error);
    }
  if(k == "hooks" && segs.size() == 2 && !segs[1].index.has_value()) {
    if(segs[1].key == "can_craft")     return expectString(val, rec.canCraftHook, fullPath, error);
    if(segs[1].key == "compute_props") return expectString(val, rec.computePropsHook, fullPath, error);
    }
  if(k == "ingredients") {
    return patchStructVector(
      rec.ingredients, segs, 1, op, val, fullPath, error,
      parseRecipeIngredientObj,
      [](const RecipeIngredient& r) { return r.itemId; },
      [](RecipeIngredient& r, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid ingredient path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "item" || fk == "item_id") return expectString(v, r.itemId, fp, err);
        if(fk == "count" || fk == "amount") return expectUint32(v, r.count, fp, err);
        if(fk == "min_quality")     { float f = 0; if(!expectFloat(v, f, fp, err)) return false; r.minQuality = f; return true; }
        if(fk == "min_temperature") { float f = 0; if(!expectFloat(v, f, fp, err)) return false; r.minTemperature = f; return true; }
        err = "Unsupported ingredient field '" + fk + "'";
        return false;
        });
    }
  if(k == "outputs") {
    return patchStructVector(
      rec.outputs, segs, 1, op, val, fullPath, error,
      parseRecipeOutputObj,
      [](const RecipeOutput& r) { return r.itemId; },
      [](RecipeOutput& r, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid output path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "item" || fk == "item_id") return expectString(v, r.itemId, fp, err);
        if(fk == "count" || fk == "amount") return expectUint32(v, r.count, fp, err);
        err = "Unsupported output field '" + fk + "'";
        return false;
        });
    }
  error = "Unsupported recipe patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyQuestPath(QuestDef& q, const std::vector<PathSeg>& segs, std::string_view op,
                    const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "title")         return expectString(val, q.title, fullPath, error);
    if(k == "summary")       return expectString(val, q.summary, fullPath, error);
    if(k == "initial_entry") return expectString(val, q.initialEntry, fullPath, error);
    if(k == "disabled")      return expectBool(val, q.disabled, fullPath, error);
    if(k == "section") {
      std::string s;
      if(!expectString(val, s, fullPath, error)) return false;
      q.section = (s == "note") ? QuestSection::Note : QuestSection::Mission;
      return true;
      }
    }
  if(k == "ai_tags")
    return patchStringVectorPath(q.aiTags, segs, 1, op, val, fullPath, error);
  if(segs.size() == 1 && !segs[0].index.has_value()) {
    std::string extErr;
    if(detail::applyQuestExtendedField(q, k, op, &val, extErr))
      return true;
    if(!extErr.empty()) { error = std::move(extErr); return false; }
    }
  error = "Unsupported quest patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyDialogPath(DialogDef& d, const std::vector<PathSeg>& segs, std::string_view op,
                     const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "npc") {
      if(!expectString(val, d.npc, fullPath, error)) return false;
      d.npc = detail::toUpperAscii(d.npc);
      return true;
      }
    if(k == "title")          return expectString(val, d.title, fullPath, error);
    if(k == "nr")             return expectInt32(val, d.nr, fullPath, error);
    if(k == "important")      return expectBool(val, d.important, fullPath, error);
    if(k == "permanent")      return expectBool(val, d.permanent, fullPath, error);
    if(k == "requires_quest") return expectString(val, d.requiresQuest, fullPath, error);
    if(k == "requires_quest_status") {
      std::string s;
      if(!expectString(val, s, fullPath, error)) return false;
      auto st = parseQuestStatus(s);
      if(!st.has_value()) { error = "Invalid requires_quest_status '" + s + "'"; return false; }
      d.requiresQuestStatus = *st;
      return true;
      }
    if(k == "condition_hook") return expectString(val, d.conditionHook, fullPath, error);
    if(k == "disabled")       return expectBool(val, d.disabled, fullPath, error);
    }
  if(k == "lines") {
    return patchStructVector(
      d.lines, segs, 1, op, val, fullPath, error,
      [](const rapidjson::Value& obj, DialogLineDef& line, std::string_view fp, std::string& err) {
        if(!obj.IsObject()) { err = "Dialog line in '" + std::string(fp) + "' must be object"; return false; }
        if(auto h = obj.FindMember("hero"); h != obj.MemberEnd() && h->value.IsBool())
          line.hero = h->value.GetBool();
        else if(auto sp = obj.FindMember("speaker"); sp != obj.MemberEnd() && sp->value.IsString()) {
          const std::string_view s(sp->value.GetString(), sp->value.GetStringLength());
          line.hero = (s == "hero" || s == "player");
          }
        if(auto t = obj.FindMember("text"); t != obj.MemberEnd() && t->value.IsString())
          line.text.assign(t->value.GetString(), t->value.GetStringLength());
        return true;
        },
      [](const DialogLineDef& l) { return l.text; },
      [](DialogLineDef& l, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid line path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "text") return expectString(v, l.text, fp, err);
        if(fk == "hero") return expectBool(v, l.hero, fp, err);
        if(fk == "speaker") {
          std::string sp;
          if(!expectString(v, sp, fp, err)) return false;
          l.hero = (sp == "hero" || sp == "player");
          return true;
          }
        err = "Unsupported dialog line field '" + fk + "'";
        return false;
        });
    }
  if(segs.size() == 1 && !segs[0].index.has_value()) {
    std::string extErr;
    if(detail::applyDialogExtendedField(d, k, op, &val, extErr))
      return true;
    if(!extErr.empty()) { error = std::move(extErr); return false; }
    }
  error = "Unsupported dialog patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyFactionPath(FactionDef& f, const std::vector<PathSeg>& segs, std::string_view,
                      const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  if(segs.size() == 1 && !segs[0].index.has_value()) {
    if(segs[0].key == "name")        return expectString(val, f.name, fullPath, error);
    if(segs[0].key == "description") return expectString(val, f.description, fullPath, error);
    if(segs[0].key == "disabled")    return expectBool(val, f.disabled, fullPath, error);
    }
  error = "Unsupported faction patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyWorldPath(WorldDef& w, const std::vector<PathSeg>& segs, std::string_view op,
                    const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "world_file")     return expectString(val, w.worldFile, fullPath, error);
    if(k == "content_dir")    return expectString(val, w.contentDir, fullPath, error);
    if(k == "navmesh")        return expectString(val, w.navmesh, fullPath, error);
    if(k == "start_waypoint") return expectString(val, w.startWaypoint, fullPath, error);
    if(k == "sky_preset")     return expectString(val, w.skyPreset, fullPath, error);
    if(k == "weather")        return expectString(val, w.weather, fullPath, error);
    if(k == "disabled")       return expectBool(val, w.disabled, fullPath, error);
    }
  if(k == "start_point") {
    Vec3f sp = w.startPoint.value_or(Vec3f{});
    if(!patchVec3Path(sp, segs, 1, val, fullPath, error))
      return false;
    w.startPoint = sp;
    return true;
    }
  if(k == "waypoints") {
    return patchStructVector(
      w.waypoints, segs, 1, op, val, fullPath, error,
      [](const rapidjson::Value& obj, WorldWaypointDef& wp, std::string_view fp, std::string& err) {
        if(!obj.IsObject()) { err = "Waypoint in '" + std::string(fp) + "' must be object"; return false; }
        if(auto it = obj.FindMember("name"); it != obj.MemberEnd() && it->value.IsString())
          wp.name.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("pos"); it != obj.MemberEnd()) {
          if(!readVec3(it->value, wp.pos, fp, err)) return false;
          }
        if(auto it = obj.FindMember("dir"); it != obj.MemberEnd()) {
          if(!readVec3(it->value, wp.dir, fp, err)) return false;
          }
        if(auto it = obj.FindMember("free_point"); it != obj.MemberEnd() && it->value.IsBool())
          wp.freePoint = it->value.GetBool();
        return true;
        },
      [](const WorldWaypointDef& wp) { return wp.name; },
      [](WorldWaypointDef& wp, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(s[idx].index.has_value()) { err = "Invalid waypoint field path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "name" && idx + 1 == s.size())       return expectString(v, wp.name, fp, err);
        if(fk == "free_point" && idx + 1 == s.size()) return expectBool(v, wp.freePoint, fp, err);
        if(fk == "pos") return patchVec3Path(wp.pos, s, idx + 1, v, fp, err);
        if(fk == "dir") return patchVec3Path(wp.dir, s, idx + 1, v, fp, err);
        err = "Unsupported waypoint field '" + fk + "'";
        return false;
        });
    }
  if(k == "zones") {
    return patchStructVector(
      w.zones, segs, 1, op, val, fullPath, error,
      [](const rapidjson::Value& obj, WorldZoneDef& z, std::string_view fp, std::string& err) {
        if(!obj.IsObject()) { err = "Zone in '" + std::string(fp) + "' must be object"; return false; }
        if(auto it = obj.FindMember("id"); it != obj.MemberEnd() && it->value.IsString())
          z.id.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("name"); it != obj.MemberEnd() && it->value.IsString())
          z.name.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("shape"); it != obj.MemberEnd() && it->value.IsString())
          z.shape.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("center"); it != obj.MemberEnd()) {
          if(!readVec3(it->value, z.center, fp, err)) return false;
          }
        if(auto it = obj.FindMember("half_extents"); it != obj.MemberEnd()) {
          if(!readVec3(it->value, z.halfExtents, fp, err)) return false;
          }
        if(auto it = obj.FindMember("radius"); it != obj.MemberEnd() && it->value.IsNumber())
          z.radius = float(it->value.GetDouble());
        if(auto it = obj.FindMember("on_enter_event"); it != obj.MemberEnd() && it->value.IsString())
          z.onEnterEvent.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("on_exit_event"); it != obj.MemberEnd() && it->value.IsString())
          z.onExitEvent.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("apply_status"); it != obj.MemberEnd() && it->value.IsString())
          z.applyStatus.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("remove_status_on_exit"); it != obj.MemberEnd() && it->value.IsBool())
          z.removeStatusOnExit = it->value.GetBool();
        return true;
        },
      [](const WorldZoneDef& z) { return z.id; },
      [](WorldZoneDef& z, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(s[idx].index.has_value()) { err = "Invalid zone field path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "center")       return patchVec3Path(z.center, s, idx + 1, v, fp, err);
        if(fk == "half_extents") return patchVec3Path(z.halfExtents, s, idx + 1, v, fp, err);
        if(idx + 1 != s.size()) { err = "Invalid zone field path"; return false; }
        if(fk == "name")           return expectString(v, z.name, fp, err);
        if(fk == "shape")          return expectString(v, z.shape, fp, err);
        if(fk == "radius")         return expectFloat(v, z.radius, fp, err);
        if(fk == "on_enter_event") return expectString(v, z.onEnterEvent, fp, err);
        if(fk == "on_exit_event")  return expectString(v, z.onExitEvent, fp, err);
        if(fk == "apply_status")   return expectString(v, z.applyStatus, fp, err);
        if(fk == "remove_status_on_exit") return expectBool(v, z.removeStatusOnExit, fp, err);
        err = "Unsupported zone field '" + fk + "'";
        return false;
        });
    }
  if(k == "spawns") {
    return patchStructVector(
      w.spawns, segs, 1, op, val, fullPath, error,
      [](const rapidjson::Value& obj, WorldSpawnDef& sp, std::string_view fp, std::string& err) {
        if(!obj.IsObject()) { err = "Spawn in '" + std::string(fp) + "' must be object"; return false; }
        sp.npcId = strOfAny(obj, "npc_id", "npc");
        if(auto it = obj.FindMember("waypoint"); it != obj.MemberEnd() && it->value.IsString())
          sp.waypoint.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("pos"); it != obj.MemberEnd()) {
          Vec3f p{};
          if(!readVec3(it->value, p, fp, err)) return false;
          sp.pos = p;
          }
        if(auto it = obj.FindMember("yaw"); it != obj.MemberEnd() && it->value.IsNumber())
          sp.yaw = float(it->value.GetDouble());
        if(auto it = obj.FindMember("count"); it != obj.MemberEnd() && it->value.IsUint())
          sp.count = std::max(1u, it->value.GetUint());
        return true;
        },
      [](const WorldSpawnDef& sp) { return sp.npcId; },
      [](WorldSpawnDef& sp, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(s[idx].index.has_value()) { err = "Invalid spawn field path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "pos") {
          Vec3f p = sp.pos.value_or(Vec3f{});
          if(!patchVec3Path(p, s, idx + 1, v, fp, err)) return false;
          sp.pos = p;
          return true;
          }
        if(idx + 1 != s.size()) { err = "Invalid spawn field path"; return false; }
        if(fk == "npc_id")   return expectString(v, sp.npcId, fp, err);
        if(fk == "waypoint") return expectString(v, sp.waypoint, fp, err);
        if(fk == "yaw")      return expectFloat(v, sp.yaw, fp, err);
        if(fk == "count")    return expectUint32(v, sp.count, fp, err);
        err = "Unsupported spawn field '" + fk + "'";
        return false;
        });
    }
  if(k == "mobs") {
    return patchStructVector(
      w.mobs, segs, 1, op, val, fullPath, error,
      [](const rapidjson::Value& obj, WorldMobPlacementDef& mp, std::string_view fp, std::string& err) {
        if(!obj.IsObject()) { err = "Mob placement in '" + std::string(fp) + "' must be object"; return false; }
        mp.mobId = strOfAny(obj, "mob_id", "mob");
        if(auto it = obj.FindMember("pos"); it != obj.MemberEnd()) {
          if(!readVec3(it->value, mp.pos, fp, err)) return false;
          }
        if(auto it = obj.FindMember("yaw"); it != obj.MemberEnd() && it->value.IsNumber())
          mp.yaw = float(it->value.GetDouble());
        return true;
        },
      [](const WorldMobPlacementDef& mp) { return mp.mobId; },
      [](WorldMobPlacementDef& mp, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(s[idx].index.has_value()) { err = "Invalid world mob field path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "pos") return patchVec3Path(mp.pos, s, idx + 1, v, fp, err);
        if(idx + 1 != s.size()) { err = "Invalid world mob field path"; return false; }
        if(fk == "mob_id") return expectString(v, mp.mobId, fp, err);
        if(fk == "yaw")    return expectFloat(v, mp.yaw, fp, err);
        err = "Unsupported world mob field '" + fk + "'";
        return false;
        });
    }
  if(k == "water") {
    auto patchFiniteVec3 = [](Vec3f& vec, const std::vector<PathSeg>& s, size_t idx,
                              const rapidjson::Value& v, std::string_view fp, std::string& err) {
      if(!patchVec3Path(vec, s, idx, v, fp, err))
        return false;
      if(!std::isfinite(vec.x) || !std::isfinite(vec.y) || !std::isfinite(vec.z)) {
        err = std::string(fp) + ": must be finite";
        return false;
        }
      return true;
      };
    auto patchBoundedFlow = [&](Vec3f& vec, const std::vector<PathSeg>& s, size_t idx,
                                const rapidjson::Value& v, std::string_view fp, std::string& err) {
      if(!patchFiniteVec3(vec, s, idx, v, fp, err))
        return false;
      if(std::abs(vec.x) > kMaxWaterFlowCmS ||
         std::abs(vec.y) > kMaxWaterFlowCmS ||
         std::abs(vec.z) > kMaxWaterFlowCmS) {
        err = std::string(fp) + ": components must have |v| <= 100000";
        return false;
        }
      return true;
      };
    auto patchBoundedCoordVec3 = [&](Vec3f& vec, const std::vector<PathSeg>& s, size_t idx,
                                    const rapidjson::Value& v, std::string_view fp, std::string& err) {
      if(!patchFiniteVec3(vec, s, idx, v, fp, err))
        return false;
      if(std::abs(vec.x) > kMaxWaterCoordCm ||
         std::abs(vec.y) > kMaxWaterCoordCm ||
         std::abs(vec.z) > kMaxWaterCoordCm) {
        err = std::string(fp) + ": components must have |v| <= 1000000";
        return false;
        }
      return true;
      };
    auto patchPortList = [&](std::vector<WaterPortDef>& ports, size_t maxCount) -> bool {
      if(segs.size() == 2) {
        if(op == "array_add" && ports.size() >= maxCount) {
          error = std::string(fullPath) + ": exceeds maximum count (" + std::to_string(maxCount) + ")";
          return false;
          }
        if((op == "set" || op == "merge") && val.IsArray() && val.Size() > maxCount) {
          error = std::string(fullPath) + ": exceeds maximum count (" + std::to_string(maxCount) + ")";
          return false;
          }
        }
      return patchStructVector(
        ports, segs, 2, op, val, fullPath, error,
        [](const rapidjson::Value& obj, WaterPortDef& p, std::string_view fp, std::string& err) {
          return detail::parseWaterPortDef(&obj, p, fp, {}, err);
          },
        [](const WaterPortDef& p) { return p.id; },
        [&](WaterPortDef& p, const std::vector<PathSeg>& s, size_t idx, std::string_view,
            const rapidjson::Value& v, std::string_view fp, std::string& err) {
          if(s[idx].index.has_value()) { err = "Invalid water port field path '" + std::string(fp) + "'"; return false; }
          const std::string& fk = s[idx].key;
          if(fk == "pos")  return patchBoundedCoordVec3(p.pos, s, idx + 1, v, fp, err);
          if(fk == "flow") return patchBoundedFlow(p.flow, s, idx + 1, v, fp, err);
          if(idx + 1 != s.size()) { err = "Invalid water port field path '" + std::string(fp) + "'"; return false; }
          if(fk == "id") {
            if(!expectString(v, p.id, fp, err)) return false;
            if(!detail::isValidWaterId(p.id)) { err = std::string(fp) + ": invalid water port id '" + p.id + "'"; return false; }
            return true;
            }
          if(fk == "body_id") {
            if(!expectString(v, p.bodyId, fp, err)) return false;
            if(p.bodyId.empty()) { err = std::string(fp) + ": must be a non-empty string"; return false; }
            if(p.bodyId.size() > kMaxWaterIdLength) { err = std::string(fp) + ": exceeds maximum length (" + std::to_string(kMaxWaterIdLength) + ")"; return false; }
            return true;
            }
          if(fk == "radius") {
            if(!expectFloat(v, p.radius, fp, err)) return false;
            if(!(p.radius > 0.f) || p.radius > kMaxWaterCoordCm) {
              err = std::string(fp) + (p.radius > kMaxWaterCoordCm ? ": must be <= 1000000" : ": must be > 0");
              return false;
              }
            return true;
            }
          if(fk == "rate") {
            if(!expectFloat(v, p.rate, fp, err)) return false;
            if(!(p.rate >= 0.f) || p.rate > kMaxWaterRateCmS) {
              err = std::string(fp) + (p.rate > kMaxWaterRateCmS ? ": must be <= 100000" : ": must be >= 0");
              return false;
              }
            return true;
            }
          if(fk == "enabled")    return expectBool(v, p.enabled, fp, err);
          if(fk == "persistent") return expectBool(v, p.persistent, fp, err);
          err = "Unsupported water port field '" + fk + "' in '" + std::string(fp) + "'";
          return false;
          });
      };
    auto patchBodies = [&](std::vector<WaterBodyDef>& bodies) -> bool {
      if(segs.size() == 2) {
        if(op == "array_add" && bodies.size() >= kMaxWaterBodiesPerWorld) {
          error = std::string(fullPath) + ": exceeds maximum count (" + std::to_string(kMaxWaterBodiesPerWorld) + ")";
          return false;
          }
        if((op == "set" || op == "merge") && val.IsArray() && val.Size() > kMaxWaterBodiesPerWorld) {
          error = std::string(fullPath) + ": exceeds maximum count (" + std::to_string(kMaxWaterBodiesPerWorld) + ")";
          return false;
          }
        }
      return patchStructVector(
        bodies, segs, 2, op, val, fullPath, error,
        [](const rapidjson::Value& obj, WaterBodyDef& b, std::string_view fp, std::string& err) {
          return detail::parseWaterBodyDef(&obj, b, fp, {}, err);
          },
        [](const WaterBodyDef& b) { return b.id; },
        [&](WaterBodyDef& b, const std::vector<PathSeg>& s, size_t idx, std::string_view,
            const rapidjson::Value& v, std::string_view fp, std::string& err) {
          if(s[idx].index.has_value()) { err = "Invalid water body field path '" + std::string(fp) + "'"; return false; }
          const std::string& fk = s[idx].key;
          if(fk == "center") return patchBoundedCoordVec3(b.center, s, idx + 1, v, fp, err);
          if(fk == "flow")   return patchBoundedFlow(b.flow, s, idx + 1, v, fp, err);
          if(fk == "half_extents") {
            if(!patchFiniteVec3(b.halfExtents, s, idx + 1, v, fp, err))
              return false;
            if(!(b.halfExtents.x > 0.f && b.halfExtents.y > 0.f && b.halfExtents.z > 0.f)) {
              err = std::string(fp) + ": components must be > 0";
              return false;
              }
            if(b.halfExtents.x > kMaxWaterCoordCm ||
               b.halfExtents.y > kMaxWaterCoordCm ||
               b.halfExtents.z > kMaxWaterCoordCm) {
              err = std::string(fp) + ": components must be <= 1000000";
              return false;
              }
            b.hasHalfExtents = true;
            return true;
            }
          if(idx + 1 != s.size()) { err = "Invalid water body field path '" + std::string(fp) + "'"; return false; }
          if(fk == "id") {
            if(!expectString(v, b.id, fp, err)) return false;
            if(!detail::isValidWaterId(b.id)) { err = std::string(fp) + ": invalid water body id '" + b.id + "'"; return false; }
            return true;
            }
          if(fk == "shape") {
            std::string rawShape;
            if(!expectString(v, rawShape, fp, err)) return false;
            if(!detail::parseWaterBodyShape(rawShape, b.shape)) {
              err = std::string(fp) + ": unknown water body shape '" + rawShape + "'";
              return false;
              }
            return true;
            }
          if(fk == "radius") {
            if(!expectFloat(v, b.radius, fp, err)) return false;
            if(!(b.radius > 0.f) || b.radius > kMaxWaterCoordCm) {
              err = std::string(fp) + (b.radius > kMaxWaterCoordCm ? ": must be <= 1000000" : ": must be > 0");
              return false;
              }
            b.hasRadius = true;
            return true;
            }
          if(fk == "half_height") {
            if(!expectFloat(v, b.halfHeight, fp, err)) return false;
            if(!(b.halfHeight > 0.f) || b.halfHeight > kMaxWaterCoordCm) {
              err = std::string(fp) + (b.halfHeight > kMaxWaterCoordCm ? ": must be <= 1000000" : ": must be > 0");
              return false;
              }
            b.hasHalfHeight = true;
            return true;
            }
          if(fk == "default_level") {
            if(!expectFloat(v, b.defaultLevel, fp, err)) return false;
            if(!std::isfinite(b.defaultLevel) || std::abs(b.defaultLevel) > kMaxWaterCoordCm) {
              err = std::string(fp) + ": must be finite and have |v| <= 1000000";
              return false;
              }
            b.hasDefaultLevel = true;
            return true;
            }
          if(fk == "level") {
            if(!expectFloat(v, b.level, fp, err)) return false;
            if(!std::isfinite(b.level) || std::abs(b.level) > kMaxWaterCoordCm) {
              err = std::string(fp) + ": must be finite and have |v| <= 1000000";
              return false;
              }
            b.hasLevel = true;
            return true;
            }
          if(fk == "min_level") {
            if(!expectFloat(v, b.minLevel, fp, err)) return false;
            if(!std::isfinite(b.minLevel) || std::abs(b.minLevel) > kMaxWaterCoordCm) {
              err = std::string(fp) + ": must be finite and have |v| <= 1000000";
              return false;
              }
            b.hasMinLevel = true;
            return true;
            }
          if(fk == "max_level") {
            if(!expectFloat(v, b.maxLevel, fp, err)) return false;
            if(!std::isfinite(b.maxLevel) || std::abs(b.maxLevel) > kMaxWaterCoordCm) {
              err = std::string(fp) + ": must be finite and have |v| <= 1000000";
              return false;
              }
            b.hasMaxLevel = true;
            return true;
            }
          if(fk == "viscosity") {
            if(!expectFloat(v, b.viscosity, fp, err)) return false;
            if(!(b.viscosity >= 0.f) || b.viscosity > kMaxWaterViscosity) {
              err = std::string(fp) + (b.viscosity > kMaxWaterViscosity ? ": must be <= 10000" : ": must be >= 0");
              return false;
              }
            return true;
            }
          if(fk == "recovery_rate") {
            if(!expectFloat(v, b.recoveryRate, fp, err)) return false;
            if(!(b.recoveryRate >= 0.f) || b.recoveryRate > kMaxWaterRateCmS) {
              err = std::string(fp) + (b.recoveryRate > kMaxWaterRateCmS ? ": must be <= 100000" : ": must be >= 0");
              return false;
              }
            return true;
            }
          if(fk == "persistent") return expectBool(v, b.persistent, fp, err);
          err = "Unsupported water body field '" + fk + "' in '" + std::string(fp) + "'";
          return false;
          });
      };

    if(segs.size() == 1) {
      if(!val.IsObject()) {
        error = std::string(fullPath) + ": must be an object";
        return false;
        }
      WorldWaterDef next = (op == "merge") ? w.water : WorldWaterDef{};
      if(auto it = val.FindMember("bodies"); it != val.MemberEnd()) {
        if(!it->value.IsArray()) { error = std::string(fullPath) + ".bodies: must be an array"; return false; }
        if(it->value.Size() > kMaxWaterBodiesPerWorld) {
          error = std::string(fullPath) + ".bodies: exceeds maximum count (" + std::to_string(kMaxWaterBodiesPerWorld) + ")";
          return false;
          }
        next.bodies.clear();
        next.bodies.reserve(it->value.Size());
        for(rapidjson::SizeType i = 0; i < it->value.Size(); ++i) {
          WaterBodyDef b{};
          if(!detail::parseWaterBodyDef(&it->value[i], b, std::string(fullPath) + ".bodies[" + std::to_string(i) + "]", {}, error))
            return false;
          next.bodies.push_back(std::move(b));
          }
        }
      if(auto it = val.FindMember("sources"); it != val.MemberEnd()) {
        if(!it->value.IsArray()) { error = std::string(fullPath) + ".sources: must be an array"; return false; }
        if(it->value.Size() > kMaxWaterSourcesPerWorld) {
          error = std::string(fullPath) + ".sources: exceeds maximum count (" + std::to_string(kMaxWaterSourcesPerWorld) + ")";
          return false;
          }
        next.sources.clear();
        next.sources.reserve(it->value.Size());
        for(rapidjson::SizeType i = 0; i < it->value.Size(); ++i) {
          WaterPortDef p{};
          if(!detail::parseWaterPortDef(&it->value[i], p, std::string(fullPath) + ".sources[" + std::to_string(i) + "]", {}, error))
            return false;
          next.sources.push_back(std::move(p));
          }
        }
      if(auto it = val.FindMember("sinks"); it != val.MemberEnd()) {
        if(!it->value.IsArray()) { error = std::string(fullPath) + ".sinks: must be an array"; return false; }
        if(it->value.Size() > kMaxWaterSinksPerWorld) {
          error = std::string(fullPath) + ".sinks: exceeds maximum count (" + std::to_string(kMaxWaterSinksPerWorld) + ")";
          return false;
          }
        next.sinks.clear();
        next.sinks.reserve(it->value.Size());
        for(rapidjson::SizeType i = 0; i < it->value.Size(); ++i) {
          WaterPortDef p{};
          if(!detail::parseWaterPortDef(&it->value[i], p, std::string(fullPath) + ".sinks[" + std::to_string(i) + "]", {}, error))
            return false;
          next.sinks.push_back(std::move(p));
          }
        }
      w.water = std::move(next);
      return true;
      }
    if(!segs[1].index.has_value()) {
      if(segs[1].key == "bodies")  return patchBodies(w.water.bodies);
      if(segs[1].key == "sources") return patchPortList(w.water.sources, kMaxWaterSourcesPerWorld);
      if(segs[1].key == "sinks")   return patchPortList(w.water.sinks, kMaxWaterSinksPerWorld);
      }
    error = "Unsupported world water patch field '" + std::string(fullPath) + "'";
    return false;
    }
  error = "Unsupported world patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyNpcPath(NpcArchetypeDef& npc, const std::vector<PathSeg>& segs, std::string_view op,
                  const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "name")         return expectString(val, npc.name, fullPath, error);
    if(k == "model" || k == "glb") return expectString(val, npc.model, fullPath, error);
    if(k == "skeleton")     return expectString(val, npc.skeleton, fullPath, error);
    if(k == "faction")      return expectString(val, npc.faction, fullPath, error);
    if(k == "combat_profile") return expectString(val, npc.combatProfile, fullPath, error);
    if(k == "ai_persona")   return expectString(val, npc.aiPersona, fullPath, error);
    if(k == "guild")        return expectUint32(val, npc.guild, fullPath, error);
    if(k == "level")        return expectInt32(val, npc.level, fullPath, error);
    if(k == "fight_tactic") return expectInt32(val, npc.fightTactic, fullPath, error);
    if(k == "is_monster")   return expectBool(val, npc.isMonster, fullPath, error);
    if(k == "is_boss")      return expectBool(val, npc.isBoss, fullPath, error);
    if(k == "disabled")     return expectBool(val, npc.disabled, fullPath, error);
    if(k == "attrs")        return parseIntMap(val, npc.attrs, op == "set", fullPath, error);
    if(k == "protections")  return parseIntMap(val, npc.protections, op == "set", fullPath, error);
    }
  if(k == "attrs" && segs.size() == 2 && !segs[1].index.has_value()) {
    int32_t v = 0;
    if(!expectInt32(val, v, fullPath, error)) return false;
    npc.attrs[segs[1].key] = v;
    return true;
    }
  if(k == "protections" && segs.size() == 2 && !segs[1].index.has_value()) {
    int32_t v = 0;
    if(!expectInt32(val, v, fullPath, error)) return false;
    npc.protections[segs[1].key] = v;
    return true;
    }
  if(k == "equipment")
    return patchStringVectorPath(npc.equipment, segs, 1, op, val, fullPath, error);
  if(k == "inventory") {
    return patchStructVector(
      npc.inventory, segs, 1, op, val, fullPath, error,
      parseInventoryEntryObj,
      [](const NpcInventoryEntry& e) { return e.itemId; },
      [](NpcInventoryEntry& e, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid inventory path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "item_id" || fk == "item") return expectString(v, e.itemId, fp, err);
        if(fk == "count" || fk == "amount") return expectUint32(v, e.count, fp, err);
        err = "Unsupported inventory field '" + fk + "'";
        return false;
        });
    }
  if(k == "routine") {
    return patchStructVector(
      npc.routine, segs, 1, op, val, fullPath, error,
      [](const rapidjson::Value& obj, NpcRoutineStep& rs, std::string_view fp, std::string& err) {
        if(!obj.IsObject()) { err = "Routine step in '" + std::string(fp) + "' must be object"; return false; }
        if(auto it = obj.FindMember("hour");     it != obj.MemberEnd() && it->value.IsInt()) rs.hour   = it->value.GetInt();
        if(auto it = obj.FindMember("minute");   it != obj.MemberEnd() && it->value.IsInt()) rs.minute = it->value.GetInt();
        if(auto it = obj.FindMember("waypoint"); it != obj.MemberEnd() && it->value.IsString())
          rs.waypoint.assign(it->value.GetString(), it->value.GetStringLength());
        if(auto it = obj.FindMember("activity"); it != obj.MemberEnd() && it->value.IsString())
          rs.activity.assign(it->value.GetString(), it->value.GetStringLength());
        return true;
        },
      [](const NpcRoutineStep& rs) { return rs.waypoint; },
      [](NpcRoutineStep& rs, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid routine step path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "hour")     return expectInt32(v, rs.hour, fp, err);
        if(fk == "minute")   return expectInt32(v, rs.minute, fp, err);
        if(fk == "waypoint") return expectString(v, rs.waypoint, fp, err);
        if(fk == "activity") return expectString(v, rs.activity, fp, err);
        err = "Unsupported routine step field '" + fk + "'";
        return false;
        });
    }
  if(k == "loot_table") {
    return patchStructVector(
      npc.lootTable, segs, 1, op, val, fullPath, error,
      [](const rapidjson::Value& obj, NpcLootEntry& le, std::string_view fp, std::string& err) {
        if(!obj.IsObject()) { err = "Loot entry in '" + std::string(fp) + "' must be object"; return false; }
        le.itemId = strOfAny(obj, "item_id", "item");
        if(le.itemId.empty()) { err = "Loot entry requires 'item_id'"; return false; }
        if(auto c = obj.FindMember("count"); c != obj.MemberEnd() && c->value.IsUint())
          le.count = std::max(1u, c->value.GetUint());
        if(auto ch = obj.FindMember("chance"); ch != obj.MemberEnd() && ch->value.IsNumber())
          le.chance = std::clamp(float(ch->value.GetDouble()), 0.f, 1.f);
        return true;
        },
      [](const NpcLootEntry& le) { return le.itemId; },
      [](NpcLootEntry& le, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid loot_table path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "item_id" || fk == "item") return expectString(v, le.itemId, fp, err);
        if(fk == "count" || fk == "amount") return expectUint32(v, le.count, fp, err);
        if(fk == "chance") return expectFloat(v, le.chance, fp, err);
        err = "Unsupported loot_table field '" + fk + "'";
        return false;
        });
    }
  error = "Unsupported npc patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyMobPath(MobDef& mob, const std::vector<PathSeg>& segs, std::string_view op,
                  const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "name")            return expectString(val, mob.name, fullPath, error);
    if(k == "scheme")          return expectString(val, mob.scheme, fullPath, error);
    if(k == "visual")          return expectString(val, mob.visual, fullPath, error);
    if(k == "locked")          return expectBool(val, mob.locked, fullPath, error);
    if(k == "key_item")        return expectString(val, mob.keyItem, fullPath, error);
    if(k == "pick_lock_combo") return expectString(val, mob.pickLockCombo, fullPath, error);
    if(k == "on_use_event")    return expectString(val, mob.onUseEvent, fullPath, error);
    if(k == "disabled")        return expectBool(val, mob.disabled, fullPath, error);
    }
  if(k == "loot") {
    return patchStructVector(
      mob.loot, segs, 1, op, val, fullPath, error,
      parseInventoryEntryObj,
      [](const NpcInventoryEntry& e) { return e.itemId; },
      [](NpcInventoryEntry& e, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid mob loot path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "item_id" || fk == "item") return expectString(v, e.itemId, fp, err);
        if(fk == "count" || fk == "amount") return expectUint32(v, e.count, fp, err);
        err = "Unsupported mob loot field '" + fk + "'";
        return false;
        });
    }
  error = "Unsupported mob patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyStringArrayField(std::vector<std::string>& vec, std::string_view op, const rapidjson::Value& val,
                           std::string_view fullPath, std::string& error) {
  return patchStringVectorPath(vec, {}, 0, op, val, fullPath, error);
  }

bool parseBracketArray(const rapidjson::Value& val, std::vector<LearnBracket>& out,
                       std::string_view fullPath, std::string& error) {
  if(!val.IsArray()) {
    error = "Patch '" + std::string(fullPath) + "' must be an array";
    return false;
    }
  std::vector<LearnBracket> next;
  for(const auto& el : val.GetArray()) {
    if(!el.IsObject()) {
      error = "Learn bracket entry in '" + std::string(fullPath) + "' must be an object";
      return false;
      }
    LearnBracket b;
    if(auto u = el.FindMember("up_to"); u != el.MemberEnd() && !u->value.IsNull()) {
      if(!u->value.IsInt()) {
        error = "Learn bracket 'up_to' in '" + std::string(fullPath) + "' must be an integer";
        return false;
        }
      b.upTo = u->value.GetInt();
      }
    if(auto c = el.FindMember("lp_cost"); c != el.MemberEnd()) {
      if(!c->value.IsInt()) {
        error = "Learn bracket 'lp_cost' in '" + std::string(fullPath) + "' must be an integer";
        return false;
        }
      b.lpCost = std::max(0, c->value.GetInt());
      }
    next.push_back(b);
    }
  out = std::move(next);
  return true;
  }

bool applyIntArrayField(std::vector<int32_t>& vec, std::string_view op, const rapidjson::Value& val,
                        std::string_view fullPath, std::string& error) {
  if(op == "array_add") {
    int32_t v = 0;
    if(!expectInt32(val, v, fullPath, error))
      return false;
    vec.push_back(v);
    return true;
    }
  if(op == "array_remove") {
    int32_t v = 0;
    if(!expectInt32(val, v, fullPath, error))
      return false;
    vec.erase(std::remove(vec.begin(), vec.end(), v), vec.end());
    return true;
    }
  if(op == "set" || op == "merge") {
    if(!val.IsArray()) {
      error = "Patch '" + std::string(fullPath) + "' must be an array";
      return false;
      }
    std::vector<int32_t> next;
    for(const auto& el : val.GetArray()) {
      if(!el.IsInt()) {
        error = "Array element in '" + std::string(fullPath) + "' must be int";
        return false;
        }
      next.push_back(el.GetInt());
      }
    vec = std::move(next);
    return true;
    }
  error = "Unsupported array op for '" + std::string(fullPath) + "'";
  return false;
  }

bool applyRulesPath(RulesDef& rules, const std::vector<PathSeg>& segs, std::string_view op,
                    const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "start_attrs") {
      if(!parseIntMap(val, rules.startAttrs, op == "set", fullPath, error))
        return false;
      rules.hasStartAttrs = true;
      return true;
      }
    if(k == "max_attrs")             return parseIntMap(val, rules.maxAttrs, op == "set", fullPath, error);
    if(k == "xp_base")               return expectInt32(val, rules.xpBase, fullPath, error);
    if(k == "xp_step")               return expectInt32(val, rules.xpStep, fullPath, error);
    if(k == "lp_per_level") {
      int32_t v = 0;
      if(!expectInt32(val, v, fullPath, error)) return false;
      rules.lpPerLevel             = std::max(0, v);
      rules.progression.lpPerLevel = rules.lpPerLevel;
      return true;
      }
    if(k == "hp_per_level") {
      int32_t v = 0;
      if(!expectInt32(val, v, fullPath, error)) return false;
      rules.hpPerLevel             = std::max(0, v);
      rules.progression.hpPerLevel = rules.hpPerLevel;
      return true;
      }
    if(k == "trade_multiplier") {
      float v = 0.f;
      if(!expectFloat(val, v, fullPath, error)) return false;
      rules.syncTradeSellMultiplier(std::clamp(v, 0.01f, 10.f));
      return true;
      }
    if(k == "fall_damage_threshold") return expectFloat(val, rules.fallDamageThreshold, fullPath, error);
    if(k == "hud_preset")            return expectString(val, rules.hudPreset, fullPath, error);
    if(k == "combat_formula_hook")   return expectString(val, rules.combatFormulaHook, fullPath, error);
    if(k == "level_up_hook")         return expectString(val, rules.levelUpHook, fullPath, error);
    if(k == "disabled")              return expectBool(val, rules.disabled, fullPath, error);
    }
  if(k == "xp_thresholds") {
    if(segs.size() == 1 && op == "array_add") {
      int32_t v = 0;
      if(!expectInt32(val, v, fullPath, error)) return false;
      rules.xpThresholds.push_back(v);
      return true;
      }
    if(segs.size() == 1 && op == "array_remove") {
      int32_t v = 0;
      if(!expectInt32(val, v, fullPath, error)) return false;
      rules.xpThresholds.erase(std::remove(rules.xpThresholds.begin(), rules.xpThresholds.end(), v),
                               rules.xpThresholds.end());
      return true;
      }
    if(segs.size() == 1 && (op == "set" || op == "merge")) {
      if(!val.IsArray()) { error = "Patch 'xp_thresholds' must be an array"; return false; }
      std::vector<int32_t> next;
      for(const auto& el : val.GetArray()) {
        if(!el.IsInt()) { error = "xp_thresholds element must be int"; return false; }
        next.push_back(el.GetInt());
        }
      rules.xpThresholds = std::move(next);
      return true;
      }
    if(segs.size() == 2 && segs[1].index.has_value() && *segs[1].index < rules.xpThresholds.size())
      return expectInt32(val, rules.xpThresholds[*segs[1].index], fullPath, error);
    }
  if(k == "start_attrs" && segs.size() == 2 && !segs[1].index.has_value()) {
    int32_t v = 0;
    if(!expectInt32(val, v, fullPath, error)) return false;
    rules.startAttrs[segs[1].key] = v;
    rules.hasStartAttrs = true;
    return true;
    }
  if(k == "max_attrs" && segs.size() == 2 && !segs[1].index.has_value()) {
    int32_t v = 0;
    if(!expectInt32(val, v, fullPath, error)) return false;
    rules.maxAttrs[segs[1].key] = v;
    return true;
    }
  if(k == "combat" && segs.size() == 2 && !segs[1].index.has_value()) {
    const std::string& fk = segs[1].key;
    if(fk == "stamina")  return expectBool(val, rules.combat.stamina, fullPath, error);
    if(fk == "dodge")    return expectBool(val, rules.combat.dodge, fullPath, error);
    if(fk == "parry")    return expectBool(val, rules.combat.parry, fullPath, error);
    if(fk == "posture")  return expectBool(val, rules.combat.posture, fullPath, error);
    if(fk == "backstab") return expectBool(val, rules.combat.backstab, fullPath, error);
    if(fk == "charge")   return expectBool(val, rules.combat.charge, fullPath, error);
    }
  if(k == "combat_formula" && segs.size() == 2 && !segs[1].index.has_value()) {
    const std::string& fk = segs[1].key;
    if(fk == "mode")                   return expectString(val, rules.combatFormula.mode, fullPath, error);
    if(fk == "min_damage")             return expectInt32(val, rules.combatFormula.minDamage, fullPath, error);
    if(fk == "non_crit_divisor") {
      int32_t v = 1;
      if(!expectInt32(val, v, fullPath, error)) return false;
      rules.combatFormula.nonCritDivisor = std::max(1, v);
      return true;
      }
    if(fk == "monsters_always_crit")   return expectBool(val, rules.combatFormula.monstersAlwaysCrit, fullPath, error);
    if(fk == "use_talent_crit_roll")   return expectBool(val, rules.combatFormula.useTalentCritRoll, fullPath, error);
    if(fk == "ranged_chance_min_dist") return expectFloat(val, rules.combatFormula.rangedChanceMinDist, fullPath, error);
    if(fk == "ranged_chance_max_dist") return expectFloat(val, rules.combatFormula.rangedChanceMaxDist, fullPath, error);
    if(fk == "max_magic_range")        return expectFloat(val, rules.combatFormula.maxMagicRange, fullPath, error);
    if(fk == "melee_mult_min")         return expectFloat(val, rules.combatFormula.meleeMultMin, fullPath, error);
    if(fk == "melee_mult_max")         return expectFloat(val, rules.combatFormula.meleeMultMax, fullPath, error);
    if(fk == "melee_mult_cleave_decay")return expectFloat(val, rules.combatFormula.meleeMultCleaveDecay, fullPath, error);
    if(fk == "attack_finish_distance") return expectFloat(val, rules.combatFormula.attackFinishDistance, fullPath, error);
    if(fk == "default_fall_gravity")   return expectFloat(val, rules.combatFormula.defaultFallGravity, fullPath, error);
    }
  if(k == "progression") {
    if(segs.size() == 2 && !segs[1].index.has_value()) {
      const std::string& fk = segs[1].key;
      if(fk == "mode")             return expectString(val, rules.progression.mode, fullPath, error);
      if(fk == "allow_level_zero") return expectBool(val, rules.progression.allowLevelZero, fullPath, error);
      if(fk == "xp_per_victory")   return expectInt32(val, rules.progression.xpPerVictory, fullPath, error);
      if(fk == "xp_per_level_step")return expectInt32(val, rules.progression.xpPerLevelStep, fullPath, error);
      if(fk == "lp_per_level") {
        int32_t v = 0;
        if(!expectInt32(val, v, fullPath, error)) return false;
        rules.progression.lpPerLevel = std::max(0, v);
        rules.lpPerLevel             = rules.progression.lpPerLevel;
        return true;
        }
      if(fk == "hp_per_level") {
        int32_t v = 0;
        if(!expectInt32(val, v, fullPath, error)) return false;
        rules.progression.hpPerLevel = std::max(0, v);
        rules.hpPerLevel             = rules.progression.hpPerLevel;
        return true;
        }
      if(fk == "level_up_sfx")               return expectString(val, rules.progression.levelUpSfx, fullPath, error);
      if(fk == "fixed_talent_fallback_cost") return expectInt32(val, rules.progression.fixedTalentFallbackCost, fullPath, error);
      if(fk == "combat_talent_learn_brackets")
        return parseBracketArray(val, rules.progression.combatTalentLearnBrackets, fullPath, error);
      }
    if(segs.size() == 3 && !segs[1].index.has_value() && !segs[2].index.has_value()) {
      if(segs[1].key == "attr_learn_brackets")
        return parseBracketArray(val, rules.progression.attrLearnBrackets[segs[2].key], fullPath, error);
      if(segs[1].key == "fixed_talent_costs")
        return applyIntArrayField(rules.progression.fixedTalentCosts[segs[2].key], op, val, fullPath, error);
      }
    }
  if(k == "trade" && segs.size() == 2 && !segs[1].index.has_value()) {
    const std::string& fk = segs[1].key;
    if(fk == "buy_multiplier") {
      float v = 1.f;
      if(!expectFloat(val, v, fullPath, error)) return false;
      rules.trade.buyMultiplier = std::clamp(v, 0.0f, 10.f);
      return true;
      }
    if(fk == "sell_multiplier") {
      float v = 0.3f;
      if(!expectFloat(val, v, fullPath, error)) return false;
      rules.syncTradeSellMultiplier(std::clamp(v, 0.01f, 10.f));
      return true;
      }
    if(fk == "currency_item")
      return expectRuleItem(val, rules.trade.currencyItem, fullPath, error);
    }
  if(k == "crime") {
    if(segs.size() == 2 && !segs[1].index.has_value()) {
      const std::string& fk = segs[1].key;
      if(fk == "protected_animals" && op == "set")
        return detail::readProtectedAnimals(val, rules.crime.protectedAnimals, error);
      if(fk == "crime_expire_days")                  return expectInt32(val, rules.crime.crimeExpireDays, fullPath, error);
      if(fk == "bothered_by_weapon_ignore_friendly") return expectBool(val, rules.crime.botheredByWeaponIgnoreFriendly, fullPath, error);
      if(fk == "witness_exempt_guilds") {
        if(!applyIntArrayField(rules.crime.witnessExemptGuilds, op, val, fullPath, error))
          return false;
        rules.crime.hasWitnessExemptGuilds = true;
        return true;
        }
      }
    if(segs.size() == 3 && !segs[1].index.has_value() && !segs[2].index.has_value()) {
      const std::string& sub = segs[1].key;
      const std::string& fk  = segs[2].key;
      if(sub == "perception_distances") {
        if(fk == "dialog")             return expectFloat(val, rules.crime.perceptionDistances.dialog, fullPath, error);
        if(fk == "height")             return expectFloat(val, rules.crime.perceptionDistances.height, fullPath, error);
        if(fk == "indoor_height")      return expectFloat(val, rules.crime.perceptionDistances.indoorHeight, fullPath, error);
        if(fk == "intermediate")       return expectFloat(val, rules.crime.perceptionDistances.intermediate, fullPath, error);
        if(fk == "active_max")         return expectFloat(val, rules.crime.perceptionDistances.activeMax, fullPath, error);
        if(fk == "monster_active_max") return expectFloat(val, rules.crime.perceptionDistances.monsterActiveMax, fullPath, error);
        }
      if(sub == "disguises") {
        if(fk == "bandit_armors") {
          if(!applyStringArrayField(rules.crime.disguises.banditArmors, op, val, fullPath, error))
            return false;
          rules.crime.disguises.hasBanditArmors = true;
          return true;
          }
        if(fk == "pirate_armors") {
          if(!applyStringArrayField(rules.crime.disguises.pirateArmors, op, val, fullPath, error))
            return false;
          rules.crime.disguises.hasPirateArmors = true;
          return true;
          }
        if(fk == "ranger_armors") {
          if(!applyStringArrayField(rules.crime.disguises.rangerArmors, op, val, fullPath, error))
            return false;
          rules.crime.disguises.hasRangerArmors = true;
          return true;
          }
        }
      if(sub == "empty_loot_thresholds") {
        if(fk == "tier1_chance") return expectInt32(val, rules.crime.emptyLootThresholds.tier1Chance, fullPath, error);
        if(fk == "tier2_chance") return expectInt32(val, rules.crime.emptyLootThresholds.tier2Chance, fullPath, error);
        }
      if(sub == "beliar_penalty") {
        if(fk == "hp_num") return expectInt32(val, rules.crime.beliarPenalty.hpNum, fullPath, error);
        if(fk == "hp_den") {
          int32_t v = 5;
          if(!expectInt32(val, v, fullPath, error)) return false;
          rules.crime.beliarPenalty.hpDen = std::max(1, v);
          return true;
          }
        if(fk == "min_hp") return expectInt32(val, rules.crime.beliarPenalty.minHp, fullPath, error);
        if(fk == "vfx")    return expectString(val, rules.crime.beliarPenalty.vfx, fullPath, error);
        }
      }
    if(segs.size() == 4 && !segs[1].index.has_value() && !segs[2].index.has_value() && !segs[3].index.has_value()) {
      if(segs[1].key == "disguises" && segs[2].key == "guild_armors")
        return applyStringArrayField(rules.crime.disguises.guildArmors[segs[3].key], op, val, fullPath, error);
      if(segs[1].key == "jurisdictions") {
        auto& jr = rules.crime.jurisdictions[segs[2].key];
        if(segs[3].key == "guilds")    return applyIntArrayField(jr.guilds, op, val, fullPath, error);
        if(segs[3].key == "npc_types") return applyStringArrayField(jr.npcTypes, op, val, fullPath, error);
        }
      }
    }
  if(k == "transfer") {
    if(segs.size() == 2 && !segs[1].index.has_value()) {
      const std::string& fk = segs[1].key;
      if(fk == "item_given_y")          return expectInt32(val, rules.transfer.itemGivenY, fullPath, error);
      if(fk == "item_taken_y")          return expectInt32(val, rules.transfer.itemTakenY, fullPath, error);
      if(fk == "gold_given_y")          return expectInt32(val, rules.transfer.goldGivenY, fullPath, error);
      if(fk == "gold_taken_y")          return expectInt32(val, rules.transfer.goldTakenY, fullPath, error);
      if(fk == "default_lockpick_item") return expectRuleItem(val, rules.transfer.defaultLockpickItem, fullPath, error);
      if(fk == "notice_keys" && val.IsObject()) {
        if(op == "set")
          rules.transfer.noticeKeys.clear();
        for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
          if(!m->value.IsString()) {
            error = "transfer.notice_keys entries must be strings";
            return false;
            }
          rules.transfer.noticeKeys[std::string(m->name.GetString(), m->name.GetStringLength())] =
            std::string(m->value.GetString(), m->value.GetStringLength());
          }
        return true;
        }
      }
    if(segs.size() == 3 && !segs[1].index.has_value() && !segs[2].index.has_value() && segs[1].key == "notice_keys")
      return expectString(val, rules.transfer.noticeKeys[segs[2].key], fullPath, error);
    }
  error = "Unsupported rules patch field '" + std::string(fullPath) + "'";
  return false;
  }

GuildDef* findMutableGuildByTarget(GuildRulesConfig& cfg, std::string_view target) {
  if(target.empty())
    return nullptr;
  std::string_view local = target;
  if(local.starts_with("base_gothic:"))
    local.remove_prefix(std::string_view("base_gothic:").size());
  else if(local.starts_with("gothic:"))
    local.remove_prefix(std::string_view("gothic:").size());
  bool allDigits = !local.empty();
  for(char c : local) {
    if(c < '0' || c > '9') {
      allDigits = false;
      break;
      }
    }
  if(allDigits) {
    int32_t gid = 0;
    for(char c : local)
      gid = gid * 10 + (c - '0');
    for(auto& g : cfg.guilds) {
      if(g.id == gid)
        return &g;
      }
    return nullptr;
    }
  for(auto& g : cfg.guilds) {
    if(!g.symbol.empty() && detail::eqIgnoreCase(g.symbol, local))
      return &g;
    }
  return nullptr;
  }

bool resolveGuildIdArg(const GuildRulesConfig& cfg, const rapidjson::Value& val, int32_t& outId,
                       std::string_view ctxLabel, std::string& error) {
  if(val.IsInt()) {
    outId = val.GetInt();
    return true;
    }
  if(val.IsString()) {
    const std::string_view s(val.GetString(), val.GetStringLength());
    if(const auto* g = findMutableGuildByTarget(const_cast<GuildRulesConfig&>(cfg), s)) {
      outId = g->id;
      return true;
      }
    }
  error = "Invalid guild id/symbol in '" + std::string(ctxLabel) + "'";
  return false;
  }

bool applyGuildConfigPath(GuildConfigDef& gc, const std::vector<PathSeg>& segs,
                          const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  size_t idx = 0;
  if(segs.size() >= 2 && segs[0].key == "guild_config")
    idx = 1;
  if(idx + 1 != segs.size() || segs[idx].index.has_value()) {
    error = "Unsupported guild_config patch field '" + std::string(fullPath) + "'";
    return false;
    }
  const std::string& fk = segs[idx].key;
  if(fk == "guild_count") {
    int32_t next = 0;
    if(!expectInt32(val, next, fullPath, error))
      return false;
    if(next < 1 || next > int32_t(GuildRecord::count)) {
      error = "Patch '" + std::string(fullPath) + "' must be in [1, " + std::to_string(GuildRecord::count) + "]";
      return false;
      }
    gc.guildCount = next;
    return true;
    }
  if(fk == "table_size") {
    int32_t next = 0;
    if(!expectInt32(val, next, fullPath, error))
      return false;
    if(next < 1 || next > int32_t(GuildRecord::count)) {
      error = "Patch '" + std::string(fullPath) + "' must be in [1, " + std::to_string(GuildRecord::count) + "]";
      return false;
      }
    gc.tableSize = next;
    return true;
    }
  if(fk == "none_guild")       return expectInt32(val, gc.noneGuild, fullPath, error);
  if(fk == "public_guild")     return expectInt32(val, gc.publicGuild, fullPath, error);
  if(fk == "human_guild")      return expectInt32(val, gc.humanGuild, fullPath, error);
  if(fk == "human_separator")  return expectInt32(val, gc.humanSeparator, fullPath, error);
  if(fk == "orc_separator")    return expectInt32(val, gc.orcSeparator, fullPath, error);
  if(fk == "beyond_flags") {
    if(val.IsInt()) {
      gc.beyondFlags = val.GetInt();
      return true;
      }
    if(val.IsArray()) {
      int32_t mask = 0;
      for(const auto& el : val.GetArray()) {
        if(!el.IsString()) {
          error = "Patch '" + std::string(fullPath) + "' array elements must be trait strings";
          return false;
          }
        const std::string_view s(el.GetString(), el.GetStringLength());
        if(s == "human")             mask |= (1 << 0);
        else if(s == "orc")          mask |= (1 << 1);
        else if(s == "monster")      mask |= (1 << 2);
        else if(s == "undead")       mask |= (1 << 3);
        else if(s == "sinking_body") mask |= (1 << 4);
        else if(s == "dragon")       mask |= (1 << 5);
        else {
          error = "Unknown trait '" + std::string(s) + "' in '" + std::string(fullPath) + "'";
          return false;
          }
        }
      gc.beyondFlags = mask;
      return true;
      }
    error = "Patch '" + std::string(fullPath) + "' must be int bitmask or array of trait strings";
    return false;
    }
  if(fk == "default_attitude") return expectString(val, gc.defaultAttitude, fullPath, error);
  error = "Unsupported guild_config patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyGuildDefPath(GuildDef& g, const std::vector<PathSeg>& segs, std::string_view op,
                       const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  if(segs.size() == 1 && !segs[0].index.has_value()) {
    const std::string& fk = segs[0].key;
    if(fk == "symbol")             return expectString(val, g.symbol, fullPath, error);
    if(fk == "faction")            return expectString(val, g.faction, fullPath, error);
    if(fk == "jurisdiction")       return expectString(val, g.jurisdiction, fullPath, error);
    if(fk == "is_tough_guy")       return expectBool(val, g.isToughGuy, fullPath, error);
    if(fk == "calls_guards")       return expectBool(val, g.callsGuards, fullPath, error);
    if(fk == "bothered_by_weapon") return expectBool(val, g.botheredByWeapon, fullPath, error);
    if(fk == "traits")             return applyStringArrayField(g.traits, op, val, fullPath, error);
    }
  if(segs.size() == 2 && !segs[0].index.has_value() && !segs[1].index.has_value() && segs[0].key == "values") {
    const std::string& fk = segs[1].key;
    auto setInt = [&](int32_t& dst, uint32_t bit) -> bool {
      if(!expectInt32(val, dst, fullPath, error))
        return false;
      g.hasValues = true;
      g.valuesFieldMask |= (uint64_t(1) << bit);
      return true;
      };
    auto setStr = [&](std::string& dst, uint32_t bit) -> bool {
      if(!expectString(val, dst, fullPath, error))
        return false;
      g.hasValues = true;
      g.valuesFieldMask |= (uint64_t(1) << bit);
      return true;
      };
    if(fk == "water_depth_knee")    return setInt(g.values.waterDepthKnee,    0);
    if(fk == "water_depth_chest")   return setInt(g.values.waterDepthChest,   1);
    if(fk == "jumpup_height")       return setInt(g.values.jumpupHeight,      2);
    if(fk == "swim_time")           return setInt(g.values.swimTime,          3);
    if(fk == "dive_time")           return setInt(g.values.diveTime,          4);
    if(fk == "step_height")         return setInt(g.values.stepHeight,        5);
    if(fk == "jumplow_height")      return setInt(g.values.jumplowHeight,     6);
    if(fk == "jumpmid_height")      return setInt(g.values.jumpmidHeight,     7);
    if(fk == "slide_angle")         return setInt(g.values.slideAngle,        8);
    if(fk == "slide_angle2")        return setInt(g.values.slideAngle2,       9);
    if(fk == "disable_autoroll")    return setInt(g.values.disableAutoroll,   10);
    if(fk == "surface_align")       return setInt(g.values.surfaceAlign,      11);
    if(fk == "climb_heading_angle") return setInt(g.values.climbHeadingAngle, 12);
    if(fk == "climb_horiz_angle")   return setInt(g.values.climbHorizAngle,   13);
    if(fk == "climb_ground_angle")  return setInt(g.values.climbGroundAngle,  14);
    if(fk == "fight_range_base")    return setInt(g.values.fightRangeBase,    15);
    if(fk == "fight_range_fist")    return setInt(g.values.fightRangeFist,    16);
    if(fk == "fight_range_g")       return setInt(g.values.fightRangeG,       17);
    if(fk == "fight_range_1hs")     return setInt(g.values.fightRange1hs,     18);
    if(fk == "fight_range_1ha")     return setInt(g.values.fightRange1ha,     19);
    if(fk == "fight_range_2hs")     return setInt(g.values.fightRange2hs,     20);
    if(fk == "fight_range_2ha")     return setInt(g.values.fightRange2ha,     21);
    if(fk == "falldown_height")     return setInt(g.values.falldownHeight,    22);
    if(fk == "falldown_damage")     return setInt(g.values.falldownDamage,    23);
    if(fk == "blood_disabled")      return setInt(g.values.bloodDisabled,     24);
    if(fk == "blood_max_distance")  return setInt(g.values.bloodMaxDistance,  25);
    if(fk == "blood_amount")        return setInt(g.values.bloodAmount,       26);
    if(fk == "blood_flow")          return setInt(g.values.bloodFlow,         27);
    if(fk == "blood_emitter")       return setStr(g.values.bloodEmitter,      28);
    if(fk == "blood_texture")       return setStr(g.values.bloodTexture,      29);
    if(fk == "turn_speed")          return setInt(g.values.turnSpeed,         30);
    }
  error = "Unsupported guild patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyAttitudesPatchValue(GuildRulesConfig& cfg, std::vector<GuildAttitudeOverride>& overrides,
                              const std::string& modId, bool monsterTable,
                              const std::string& fieldPath, std::string_view op,
                              const rapidjson::Value& val, std::string& error) {
  auto recordOverride = [&](int32_t from, int32_t to, const std::string& att) {
    for(auto& ov : overrides) {
      if(ov.from == from && ov.to == to && ov.monsterTable == monsterTable) {
        ov.attitude = att;
        ov.ownerMod = modId;
        return;
        }
      }
    overrides.push_back(GuildAttitudeOverride{from, to, att, modId, monsterTable});
    };
  auto applyPair = [&](int32_t from, int32_t to, const std::string& att) {
    if(monsterTable) {
      bool updated = false;
      for(auto& e : cfg.monsterAttitudes) {
        if(e.from == from && e.to == to) {
          e.attitude = att;
          updated    = true;
          break;
          }
        }
      if(!updated)
        cfg.monsterAttitudes.push_back(MonsterAttitudeEntry{from, to, att});
      } else {
      bool updated = false;
      for(auto& e : cfg.attitudes) {
        if(e.from == from && e.to == to) {
          e.attitude = att;
          updated    = true;
          break;
          }
        }
      if(!updated)
        cfg.attitudes.push_back(GuildAttitudeEntry{from, to, att});
      }
    recordOverride(from, to, att);
    };

  if(auto arrow = fieldPath.find("->"); arrow != std::string::npos) {
    const std::string fromStr = fieldPath.substr(0, arrow);
    const std::string toStr   = fieldPath.substr(arrow + 2);
    int32_t fromId = 0, toId = 0;
    auto parseKey = [&](std::string_view s, int32_t& out) -> bool {
      if(s.empty())
        return false;
      bool digits = true;
      for(char c : s) {
        if(c < '0' || c > '9') { digits = false; break; }
        }
      if(digits) {
        out = 0;
        for(char c : s) out = out * 10 + (c - '0');
        return true;
        }
      if(const auto* g = findMutableGuildByTarget(cfg, s)) {
        out = g->id;
        return true;
        }
      return false;
      };
    if(!parseKey(fromStr, fromId) || !parseKey(toStr, toId)) {
      error = "Invalid guild pair '" + fieldPath + "' in attitudes patch";
      return false;
      }
    if(op == "array_remove") {
      std::optional<std::string_view> attFilter;
      if(val.IsString() && val.GetStringLength() > 0)
        attFilter = std::string_view(val.GetString(), val.GetStringLength());
      else if(!val.IsNull() && !val.IsString()) {
        error = "Attitudes arrow array_remove value must be string or null";
        return false;
        }
      auto attMatches = [&](std::string_view existing) -> bool {
        if(!attFilter.has_value())
          return true;
        if(existing.size() != attFilter->size())
          return false;
        for(size_t i = 0; i < existing.size(); ++i) {
          if(GothicText::asciiLower(existing[i]) != GothicText::asciiLower((*attFilter)[i]))
            return false;
          }
        return true;
        };
      if(monsterTable) {
        cfg.monsterAttitudes.erase(
          std::remove_if(cfg.monsterAttitudes.begin(), cfg.monsterAttitudes.end(),
                         [&](const MonsterAttitudeEntry& e) {
                           return e.from == fromId && e.to == toId && attMatches(e.attitude);
                           }),
          cfg.monsterAttitudes.end());
        } else {
        cfg.attitudes.erase(
          std::remove_if(cfg.attitudes.begin(), cfg.attitudes.end(),
                         [&](const GuildAttitudeEntry& e) {
                           return e.from == fromId && e.to == toId && attMatches(e.attitude);
                           }),
          cfg.attitudes.end());
        }
      overrides.erase(
        std::remove_if(overrides.begin(), overrides.end(),
                       [&](const GuildAttitudeOverride& ov) {
                         return ov.monsterTable == monsterTable && ov.from == fromId && ov.to == toId &&
                                attMatches(ov.attitude);
                         }),
        overrides.end());
      return true;
      }
    std::string att;
    if(!expectString(val, att, fieldPath, error))
      return false;
    applyPair(fromId, toId, att);
    return true;
    }

  auto applyOneObj = [&](const rapidjson::Value& item) -> bool {
    if(!item.IsObject()) {
      error = "Attitude entry in '" + fieldPath + "' must be an object";
      return false;
      }
    auto fIt = item.FindMember("from");
    auto tIt = item.FindMember("to");
    auto aIt = item.FindMember("attitude");
    if(fIt == item.MemberEnd() || tIt == item.MemberEnd() || aIt == item.MemberEnd() || !aIt->value.IsString()) {
      error = "Attitude entry requires 'from', 'to', and 'attitude'";
      return false;
      }
    int32_t fromId = 0, toId = 0;
    if(!resolveGuildIdArg(cfg, fIt->value, fromId, fieldPath, error) ||
       !resolveGuildIdArg(cfg, tIt->value, toId, fieldPath, error))
      return false;
    std::string att(aIt->value.GetString(), aIt->value.GetStringLength());
    applyPair(fromId, toId, att);
    return true;
    };

  auto removePair = [&](int32_t from, int32_t to, std::optional<std::string_view> attFilter) {
    auto attMatches = [&](std::string_view existing) -> bool {
      if(!attFilter.has_value())
        return true;
      if(existing.size() != attFilter->size())
        return false;
      for(size_t i = 0; i < existing.size(); ++i) {
        if(GothicText::asciiLower(existing[i]) != GothicText::asciiLower((*attFilter)[i]))
          return false;
        }
      return true;
      };
    if(monsterTable) {
      cfg.monsterAttitudes.erase(
        std::remove_if(cfg.monsterAttitudes.begin(), cfg.monsterAttitudes.end(),
                       [&](const MonsterAttitudeEntry& e) {
                         return e.from == from && e.to == to && attMatches(e.attitude);
                         }),
        cfg.monsterAttitudes.end());
      } else {
      cfg.attitudes.erase(
        std::remove_if(cfg.attitudes.begin(), cfg.attitudes.end(),
                       [&](const GuildAttitudeEntry& e) {
                         return e.from == from && e.to == to && attMatches(e.attitude);
                         }),
        cfg.attitudes.end());
      }
    overrides.erase(
      std::remove_if(overrides.begin(), overrides.end(),
                     [&](const GuildAttitudeOverride& ov) {
                       return ov.monsterTable == monsterTable && ov.from == from && ov.to == to &&
                              attMatches(ov.attitude);
                       }),
      overrides.end());
    };

  auto removeOneObj = [&](const rapidjson::Value& item) -> bool {
    if(!item.IsObject()) {
      error = "Attitude entry in '" + fieldPath + "' must be an object";
      return false;
      }
    auto fIt = item.FindMember("from");
    auto tIt = item.FindMember("to");
    if(fIt == item.MemberEnd() || tIt == item.MemberEnd()) {
      error = "Attitude array_remove entry requires 'from' and 'to'";
      return false;
      }
    int32_t fromId = 0, toId = 0;
    if(!resolveGuildIdArg(cfg, fIt->value, fromId, fieldPath, error) ||
       !resolveGuildIdArg(cfg, tIt->value, toId, fieldPath, error))
      return false;
    std::optional<std::string_view> attFilter;
    if(auto aIt = item.FindMember("attitude"); aIt != item.MemberEnd()) {
      if(!aIt->value.IsString()) {
        error = "Attitude entry 'attitude' must be a string";
        return false;
        }
      attFilter = std::string_view(aIt->value.GetString(), aIt->value.GetStringLength());
      }
    removePair(fromId, toId, attFilter);
    return true;
    };

  if(op == "array_remove") {
    if(val.IsObject())
      return removeOneObj(val);
    if(val.IsArray()) {
      for(const auto& item : val.GetArray()) {
        if(!removeOneObj(item))
          return false;
        }
      return true;
      }
    error = "Attitudes array_remove requires an object or array of objects";
    return false;
    }
  if(op == "array_add" && val.IsObject())
    return applyOneObj(val);
  if(val.IsArray()) {
    if(op == "set" && (fieldPath == "attitudes" || fieldPath == "monster_attitudes")) {
      if(monsterTable)
        cfg.monsterAttitudes.clear();
      else
        cfg.attitudes.clear();
      overrides.erase(
        std::remove_if(overrides.begin(), overrides.end(),
                       [monsterTable](const GuildAttitudeOverride& ov) { return ov.monsterTable == monsterTable; }),
        overrides.end());
      }
    for(const auto& item : val.GetArray()) {
      if(!applyOneObj(item))
        return false;
      }
    return true;
    }
  if(val.IsObject() && val.HasMember("from") && val.HasMember("to") && val.HasMember("attitude"))
    return applyOneObj(val);

  error = "Unsupported attitudes patch field '" + fieldPath + "'";
  return false;
  }

bool applyTradeBatchPath(TradeBatchDef& batch, const std::vector<PathSeg>& segs, size_t idx,
                         std::string_view op, const rapidjson::Value& val,
                         std::string_view fullPath, std::string& error) {
  if(idx >= segs.size() || segs[idx].index.has_value()) {
    error = "Invalid trade batch path '" + std::string(fullPath) + "'";
    return false;
    }
  const std::string& fk = segs[idx].key;
  if(idx + 1 == segs.size()) {
    if(fk == "id")                 return expectString(val, batch.id, fullPath, error);
    if(fk == "condition" || fk == "requires_old_world" || fk == "bonus_condition") {
      auto& condition = fk == "bonus_condition" ? batch.bonusCondition : batch.condition;
      if(val.IsNull() && fk != "requires_old_world") {
        condition = {};
        return true;
        }
      return detail::parseTradeCondition(val, condition, fk, error);
      }
    if(fk == "once")               return expectBool(val, batch.once, fullPath, error);
    if(fk == "minimum_chapter") {
      if(val.IsNull()) { batch.minimumChapter.reset(); return true; }
      int32_t ch = 0;
      if(!expectInt32(val, ch, fullPath, error)) return false;
      batch.minimumChapter = ch;
      return true;
      }
    }
  auto patchGrants = [&](std::vector<TradeGrantDef>& grants) {
    return patchStructVector(
      grants, segs, idx + 1, op, val, fullPath, error,
      parseTradeGrantObj,
      [](const TradeGrantDef& g) { return g.itemId.empty() ? g.itemSymbol : g.itemId; },
      [](TradeGrantDef& g, const std::vector<PathSeg>& s, size_t j, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(j + 1 != s.size() || s[j].index.has_value()) { err = "Invalid trade grant path"; return false; }
        const std::string& gk = s[j].key;
        if(gk == "item_id" || gk == "item") return expectString(v, g.itemId, fp, err);
        if(gk == "item_symbol")              return expectString(v, g.itemSymbol, fp, err);
        if(gk == "amount" || gk == "count")  return expectUint32(v, g.amount, fp, err);
        err = "Unsupported trade grant field '" + gk + "'";
        return false;
        });
    };
  if(fk == "grants")           return patchGrants(batch.grants);
  if(fk == "bonus_grants")     return patchGrants(batch.bonusGrants);
  if(fk == "following_grants") return patchGrants(batch.followingGrants);
  error = "Unsupported trade batch field '" + fk + "' in '" + std::string(fullPath) + "'";
  return false;
  }

bool applyTradePath(TradeDef& tr, const std::vector<PathSeg>& segs, std::string_view op,
                    const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "trader_id" || k == "trader")       return expectString(val, tr.traderId, fullPath, error);
    if(k == "function_name" || k == "function") return expectString(val, tr.functionName, fullPath, error);
    if(k == "disabled")                         return expectBool(val, tr.disabled, fullPath, error);
    }
  if(k == "batches") {
    return patchStructVector(
      tr.batches, segs, 1, op, val, fullPath, error,
      parseTradeBatchObj,
      [](const TradeBatchDef& b) { return b.id; },
      applyTradeBatchPath);
    }
  error = "Unsupported trade patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyTrophyPath(TrophyDef& tr, const std::vector<PathSeg>& segs, std::string_view op,
                     const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "target")           return expectString(val, tr.target, fullPath, error);
    if(k == "talent")           return expectString(val, tr.talent, fullPath, error);
    if(k == "chance_threshold") return expectInt32(val, tr.chanceThreshold, fullPath, error);
    if(k == "chance_exact")     return expectBool(val, tr.chanceExact, fullPath, error);
    if(k == "disabled")         return expectBool(val, tr.disabled, fullPath, error);
    }
  if(k == "grants") {
    return patchStructVector(
      tr.grants, segs, 1, op, val, fullPath, error,
      parseTrophyGrantObj,
      [](const TrophyGrantDef& g) { return g.itemId; },
      [](TrophyGrantDef& g, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid trophy grant path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "item_id" || fk == "item") return expectString(v, g.itemId, fp, err);
        if(fk == "amount" || fk == "count") return expectUint32(v, g.amount, fp, err);
        if(fk == "chance")                  return expectFloat(v, g.chance, fp, err);
        err = "Unsupported trophy grant field '" + fk + "'";
        return false;
        });
    }
  error = "Unsupported trophy patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyPlacementPath(PlacementDef& p, const std::vector<PathSeg>& segs, std::string_view op,
                        const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(k=="components" && p.kind=="entity" && segs.size()==2) {
    const auto& field=segs[1].key;
    if(field=="model" || field=="collision") {
      auto& asset=field=="model" ? p.model : p.collision;
      if(!expectString(val,asset,fullPath,error)) return false;
      if(!asset.empty()) return true;
      }
    if(field=="mass_kg" && expectFloat(val,p.massKg,fullPath,error) && p.massKg>0 && std::isfinite(p.massKg))
      return true;
    error="Invalid component patch: "+std::string(fullPath);
    return false;
    }
  if(segs.size() == 1) {
    if(k == "world_id" || k == "world")         return expectString(val, p.worldId, fullPath, error);
    if(k=="kind") {
      error="Placement kind is immutable: "+p.id;
      return false;
      }
    if(k == "archetype_id" || k == "archetype") return expectString(val, p.archetypeId, fullPath, error);
    if(k == "placement_key")                         return expectString(val, p.placementKey, fullPath, error);
    if(k == "waypoint")                         return expectString(val, p.waypoint, fullPath, error);
    if(k == "yaw")                              return expectFloat(val, p.yaw, fullPath, error);
    if(k == "locked")                           return expectBool(val, p.locked, fullPath, error);
    if(k == "key_item")                         return expectString(val, p.keyItem, fullPath, error);
    if(k == "pick_lock_combo")                  return expectString(val, p.pickLockCombo, fullPath, error);
    if(k == "chapter")                          return expectInt32(val, p.chapter, fullPath, error);
    if(k == "guild_condition")                  return expectString(val, p.guildCondition, fullPath, error);
    if(k == "disabled")                         return expectBool(val, p.disabled, fullPath, error);
    }
  if(k == "pos") {
    Vec3f v = p.pos.value_or(Vec3f{});
    if(!patchVec3Path(v, segs, 1, val, fullPath, error))
      return false;
    p.pos = v;
    return true;
    }
  if(k == "loot") {
    return patchStructVector(
      p.loot, segs, 1, op, val, fullPath, error,
      parseInventoryEntryObj,
      [](const NpcInventoryEntry& e) { return e.itemId; },
      [](NpcInventoryEntry& e, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid placement loot path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "item_id" || fk == "item") return expectString(v, e.itemId, fp, err);
        if(fk == "count" || fk == "amount") return expectUint32(v, e.count, fp, err);
        err = "Unsupported placement loot field '" + fk + "'";
        return false;
        });
    }
  error = "Unsupported placement patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyRoutinePath(RoutineDef& r, const std::vector<PathSeg>& segs, std::string_view op,
                      const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "npc_id" || k == "npc") return expectString(val, r.npcId, fullPath, error);
    if(k == "disabled")             return expectBool(val, r.disabled, fullPath, error);
    }
  if(k == "rows") {
    return patchStructVector(
      r.rows, segs, 1, op, val, fullPath, error,
      parseRoutineRowObj,
      [](const RoutineRowDef& row) { return row.stateId; },
      [](RoutineRowDef& row, const std::vector<PathSeg>& s, size_t idx, std::string_view,
         const rapidjson::Value& v, std::string_view fp, std::string& err) {
        if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid routine row path"; return false; }
        const std::string& fk = s[idx].key;
        if(fk == "start_hour")   return expectInt32(v, row.startHour, fp, err);
        if(fk == "start_minute") return expectInt32(v, row.startMinute, fp, err);
        if(fk == "end_hour")     return expectInt32(v, row.endHour, fp, err);
        if(fk == "end_minute")   return expectInt32(v, row.endMinute, fp, err);
        if(fk == "state_id" || fk == "state") return expectString(v, row.stateId, fp, err);
        if(fk == "waypoint")     return expectString(v, row.waypoint, fp, err);
        err = "Unsupported routine row field '" + fk + "'";
        return false;
        });
    }
  error = "Unsupported routine patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyActivityPath(ActivityDef& a, const std::vector<PathSeg>& segs, std::string_view op,
                       const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "kind")              return expectString(val, a.kind, fullPath, error);
    if(k == "scheme")            return expectString(val, a.scheme, fullPath, error);
    if(k == "approach")          return expectString(val, a.approach, fullPath, error);
    if(k == "approach_distance") return expectInt32(val, a.approachDistance, fullPath, error);
    if(k == "walk_mode")         return expectInt32(val, a.walkMode, fullPath, error);
    if(k == "busy_body_state")   return expectInt32(val, a.busyBodyState, fullPath, error);
    if(k == "timer_seconds")     return expectInt32(val, a.timerSeconds, fullPath, error);
    if(k == "perceptions_hook")  return expectString(val, a.perceptionsHook, fullPath, error);
    if(k == "disabled")          return expectBool(val, a.disabled, fullPath, error);
    if(detail::applyActivityExtendedField(a, k, op, &val, error))
      return true;
    if(!error.empty())
      return false;
    }
  if(k == "gestures")
    return patchStringVectorPath(a.gestures, segs, 1, op, val, fullPath, error);
  error = "Unsupported activity patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyStringPath(StringEntryDef& s, const std::vector<PathSeg>& segs, std::string_view op,
                     const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "category") return expectString(val, s.category, fullPath, error);
    if(k == "speaker")  return expectString(val, s.speaker, fullPath, error);
    if(k == "voice")    return expectInt32(val, s.voice, fullPath, error);
    if(k == "audio")    return expectString(val, s.audio, fullPath, error);
    if(k == "disabled") return expectBool(val, s.disabled, fullPath, error);
    if(k == "text") {
      if(val.IsString()) {
        if(op == "set")
          s.text.clear();
        s.text["default"] = std::string(val.GetString(), val.GetStringLength());
        return true;
        }
      if(val.IsObject()) {
        if(op == "set")
          s.text.clear();
        for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
          if(!m->value.IsString()) {
            error = "String locale text entry must be string";
            return false;
            }
          s.text[std::string(m->name.GetString(), m->name.GetStringLength())] =
            std::string(m->value.GetString(), m->value.GetStringLength());
          }
        return true;
        }
      error = "String entry field 'text' must be string or locale object";
      return false;
      }
    }
  if(k == "text" && segs.size() == 2 && !segs[1].index.has_value()) {
    std::string txt;
    if(!expectString(val, txt, fullPath, error))
      return false;
    s.text[segs[1].key] = std::move(txt);
    return true;
    }
  error = "Unsupported string patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool shouldExpandMergeSubObject(std::string_view topKey, const rapidjson::Value& val) {
  if(!val.IsObject())
    return false;
  if(topKey == "pos" || topKey == "start_point") {
    return !(val.HasMember("x") && val.HasMember("y") && val.HasMember("z"));
    }
  if(topKey == "crime.disguises.guild_armors" ||
     topKey == "progression.attr_learn_brackets" ||
     topKey == "progression.fixed_talent_costs" ||
     topKey == "transfer.notice_keys")
    return true;
  if(topKey.starts_with("crime.jurisdictions.") &&
     std::count(topKey.begin(), topKey.end(), '.') == 2)
    return true;
  return topKey == "damage" || topKey == "protection" || topKey == "attrs" ||
         topKey == "protections" || topKey == "start_attrs" || topKey == "max_attrs" ||
         topKey == "combat" || topKey == "combat_formula" || topKey == "progression" ||
         topKey == "trade" || topKey == "crime" || topKey == "crime.perception_distances" ||
         topKey == "crime.jurisdictions" || topKey == "crime.disguises" ||
         topKey == "crime.empty_loot_thresholds" || topKey == "crime.beliar_penalty" ||
         topKey == "transfer" || topKey == "guild_config" || topKey == "values" ||
         topKey == "modifiers" || topKey == "hooks" ||
         topKey == "text" || topKey == "default_props" || topKey == "default_props.custom" ||
         topKey == "armor_set" || topKey == "item_set" || topKey == "document" ||
         topKey == "map_preset" || topKey == "summon" || topKey == "collision" ||
         topKey == "water";
  }

std::string normalizeDomainName(std::string_view raw) {
  if(raw == "ou" || raw == "svm")
    return "strings";
  return std::string(raw);
  }

bool isValidDomainName(std::string_view d) {
  return d == "items" || d == "recipes" || d == "quests" || d == "dialogs" ||
         d == "factions" || d == "guilds" || d == "worlds" || d == "npcs" || d == "mobs" ||
         d == "spells" || d == "statuses" || d == "rules" || d == "trades" ||
         d == "trophies" || d == "placements" || d == "routines" ||
         d == "activities" || d == "strings" ||
         d == "chapters" || d == "triggers" ||
         d == "ui_screens" || d == "ui_themes";
  }

} // namespace

bool ContentRegistry::applyPatchesJson(const std::string& modId, std::string_view jsonText,
                                       std::vector<std::string>& warnings, std::string& error,
                                       std::string_view filePath) {
  const bool ok = [&]() -> bool {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot apply patches";
    return false;
    }

  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid JSON in mod patch file";
    return false;
    }

  auto patchesIt = doc.FindMember("patches");
  if(patchesIt == doc.MemberEnd())
    return true;
  if(!patchesIt->value.IsArray()) {
    error = "Field 'patches' must be an array";
    return false;
    }

  auto recordField = [&](std::string_view domain, const std::string& targetId,
                         const std::string& field, std::string_view op) {
    recordPatchField(modId, domain, targetId, field, op, warnings);
    };

  for(const auto& pVal : patchesIt->value.GetArray()) {
    if(!pVal.IsObject()) {
      error = "Patch entry must be an object";
      return false;
      }

    std::string domainHint;
    if(auto dIt = pVal.FindMember("domain"); dIt != pVal.MemberEnd()) {
      if(!dIt->value.IsString()) {
        error = "Patch entry field 'domain' must be a string";
        return false;
        }
      domainHint = normalizeDomainName(std::string_view(dIt->value.GetString(), dIt->value.GetStringLength()));
      if(!isValidDomainName(domainHint)) {
        error = "Unknown patch domain '" + domainHint + "'";
        return false;
        }
      }

    std::string target;
    if(auto tIt = pVal.FindMember("target"); tIt != pVal.MemberEnd()) {
      if(!tIt->value.IsString()) {
        error = "Patch entry field 'target' must be a string";
        return false;
        }
      target.assign(tIt->value.GetString(), tIt->value.GetStringLength());
      } else if(domainHint == "rules") {
      target = hasRulesDef && !activeRulesDef.id.empty() ? activeRulesDef.id : "base_gothic:rules";
      } else {
      error = "Patch entry requires string 'target'";
      return false;
      }

    const std::string op = [&]() -> std::string {
      if(auto o = pVal.FindMember("op"); o != pVal.MemberEnd() && o->value.IsString())
        return std::string(o->value.GetString(), o->value.GetStringLength());
      return "merge";
      }();

    const bool isKnownOp = (op == "merge" || op == "set" || op == "remove" ||
                            op == "array_add" || op == "array_remove" || op == "disable" ||
                            op == "add_ingredient" || op == "remove_ingredient");
    if(!isKnownOp) {
      error = "Unsupported patch op '" + op + "' for target '" + target + "'";
      return false;
      }

    auto allowDomain = [&](std::string_view d) {
      return domainHint.empty() || domainHint == d;
      };

    // Legacy recipe ingredient ops.
    if(op == "add_ingredient" || op == "remove_ingredient") {
      if(!allowDomain("recipes")) {
        error = "Op '" + op + "' is only valid for domain 'recipes'";
        return false;
        }
      auto recIt = findMutableWithAlias(recipesById, target);
      if(recIt == recipesById.end()) {
        error = "Patch target '" + target + "' not found in recipes";
        return false;
        }
      auto normalizeIngredientKey = [](std::string_view raw) -> std::string {
        if(raw.empty())
          return "ingredients";
        std::string norm(raw);
        if(norm.rfind("gothic:", 0) == 0)
          norm = "base_gothic:" + norm.substr(7);
        return "ingredients[" + norm + "]";
        };
      if(op == "add_ingredient") {
        const rapidjson::Value* src = &pVal;
        if(auto vIt = pVal.FindMember("value"); vIt != pVal.MemberEnd() && vIt->value.IsObject())
          src = &vIt->value;
        RecipeIngredient ing;
        if(!parseRecipeIngredientObj(*src, ing, "ingredients", error))
          return false;
        const std::string fieldKey = normalizeIngredientKey(ing.itemId);
        recIt->second.ingredients.push_back(std::move(ing));
        recordField("recipes", recIt->first, fieldKey, op);
        } else {
        std::string remId;
        if(auto it = pVal.FindMember("item"); it != pVal.MemberEnd() && it->value.IsString())
          remId.assign(it->value.GetString(), it->value.GetStringLength());
        else if(auto vIt = pVal.FindMember("value"); vIt != pVal.MemberEnd() && vIt->value.IsString())
          remId.assign(vIt->value.GetString(), vIt->value.GetStringLength());
        else {
          error = "Recipe remove_ingredient requires string 'item' or 'value'";
          return false;
          }
        auto& ings = recIt->second.ingredients;
        ings.erase(std::remove_if(ings.begin(), ings.end(), [&](const RecipeIngredient& r) {
          return r.itemId == remId || canonicalAliasId(r.itemId) == remId;
          }), ings.end());
        const std::string fieldKey = normalizeIngredientKey(remId);
        recordField("recipes", recIt->first, fieldKey, op);
        }
      continue;
      }

    bool uiHandled = false;
    if(!tryApplyUiPatchEntry(modId, domainHint, target, op, &pVal, false, warnings, error, uiHandled))
      return false;
    if(uiHandled)
      continue;
    bool storyHandled = false;
    if(!tryApplyStoryPatchEntry(modId, domainHint, target, op, &pVal, warnings, error, storyHandled))
      return false;
    if(storyHandled)
      continue;

    // Resolve target across all 17 domains with short-circuiting so the first matching domain skips remaining maps.
    std::string resolvedDomain;
    std::string resolvedTargetId;

    auto itemIt      = itemsById.end();
    auto recipeIt    = recipesById.end();
    auto questIt     = questsById.end();
    auto dialogIt    = dialogsById.end();
    auto factionIt   = factionsById.end();
    auto worldIt     = worldsById.end();
    auto npcIt       = npcsById.end();
    auto mobIt       = mobsById.end();
    auto spellIt     = spellsById.end();
    auto statusIt    = statusesById.end();
    auto tradeIt     = tradesById.end();
    auto trophyIt    = trophiesById.end();
    auto placementIt = placementsById.end();
    auto routineIt   = routinesById.end();
    auto activityIt  = activitiesById.end();
    auto stringIt    = stringsById.end();

    GuildDef* guildTargetPtr = nullptr;
    bool      isGuildConfigTarget = false;
    bool      isGuildAttitudesTarget = false;
    bool      isMonsterAttitudesTarget = false;

    if(allowDomain("items") && (itemIt = findMutableWithAlias(itemsById, target)) != itemsById.end()) {
      resolvedDomain = "items"; resolvedTargetId = itemIt->first;
      }
    else if(allowDomain("recipes") && (recipeIt = findMutableWithAlias(recipesById, target)) != recipesById.end()) {
      resolvedDomain = "recipes"; resolvedTargetId = recipeIt->first;
      }
    else if(allowDomain("quests") && (questIt = findMutableWithAlias(questsById, target)) != questsById.end()) {
      resolvedDomain = "quests"; resolvedTargetId = questIt->first;
      }
    else if(allowDomain("dialogs") && (dialogIt = findMutableWithAlias(dialogsById, target)) != dialogsById.end()) {
      resolvedDomain = "dialogs"; resolvedTargetId = dialogIt->first;
      }
    else if(allowDomain("factions") && (factionIt = findMutableWithAlias(factionsById, target)) != factionsById.end()) {
      resolvedDomain = "factions"; resolvedTargetId = factionIt->first;
      }
    else if(allowDomain("worlds") && (worldIt = findMutableWithAlias(worldsById, target)) != worldsById.end()) {
      resolvedDomain = "worlds"; resolvedTargetId = worldIt->first;
      }
    else if(allowDomain("npcs") && (npcIt = findMutableWithAlias(npcsById, target)) != npcsById.end()) {
      resolvedDomain = "npcs"; resolvedTargetId = npcIt->first;
      }
    else if(allowDomain("mobs") && (mobIt = findMutableWithAlias(mobsById, target)) != mobsById.end()) {
      resolvedDomain = "mobs"; resolvedTargetId = mobIt->first;
      }
    else if(allowDomain("spells") && (spellIt = findMutableWithAlias(spellsById, target)) != spellsById.end()) {
      resolvedDomain = "spells"; resolvedTargetId = spellIt->first;
      }
    else if(allowDomain("statuses") && (statusIt = findMutableWithAlias(statusesById, target)) != statusesById.end()) {
      resolvedDomain = "statuses"; resolvedTargetId = statusIt->first;
      }
    else if(allowDomain("trades") && (tradeIt = findMutableWithAlias(tradesById, target)) != tradesById.end()) {
      resolvedDomain = "trades"; resolvedTargetId = tradeIt->first;
      }
    else if(allowDomain("trophies") && (trophyIt = findMutableWithAlias(trophiesById, target)) != trophiesById.end()) {
      resolvedDomain = "trophies"; resolvedTargetId = trophyIt->first;
      }
    else if(allowDomain("placements") && (placementIt = findMutableWithAlias(placementsById, target)) != placementsById.end()) {
      resolvedDomain = "placements"; resolvedTargetId = placementIt->first;
      }
    else if(allowDomain("routines") && (routineIt = findMutableWithAlias(routinesById, target)) != routinesById.end()) {
      resolvedDomain = "routines"; resolvedTargetId = routineIt->first;
      }
    else if(allowDomain("activities") && (activityIt = findMutableWithAlias(activitiesById, target)) != activitiesById.end()) {
      resolvedDomain = "activities"; resolvedTargetId = activityIt->first;
      }
    else if(allowDomain("strings") && (stringIt = findMutableWithAlias(stringsById, target)) != stringsById.end()) {
      resolvedDomain = "strings"; resolvedTargetId = stringIt->first;
      }
    else if(allowDomain("rules") &&
            (target == "rules" || target == "base_gothic:rules" || target == "gothic:rules" ||
             (hasRulesDef && !activeRulesDef.id.empty() &&
              (target == activeRulesDef.id || canonicalAliasId(target) == activeRulesDef.id)))) {
      if(op == "remove" && !hasRulesDef) {
        error = "Patch target '" + target + "' not found in registry";
        return false;
        }
      if(!hasRulesDef) {
        activeRulesDef = RulesDef{};
        activeRulesDef.id = (target == "rules" || target == "gothic:rules") ? "base_gothic:rules" : target;
        hasRulesDef = true;
        }
      resolvedDomain   = "rules";
      resolvedTargetId = activeRulesDef.id.empty() ? std::string("base_gothic:rules") : activeRulesDef.id;
      }
    else {
      if(allowDomain("guilds") && (hasGuildRulesConfig || domainHint == "guilds")) {
        if(target == "guild_config" || target == "base_gothic:guild_config")
          isGuildConfigTarget = true;
        else if(target == "attitudes" || target == "base_gothic:attitudes")
          isGuildAttitudesTarget = true;
        else if(target == "monster_attitudes" || target == "base_gothic:monster_attitudes")
          isMonsterAttitudesTarget = true;
        else
          guildTargetPtr = findMutableGuildByTarget(activeGuildRules, target);
        }
      if(isGuildConfigTarget || isGuildAttitudesTarget || isMonsterAttitudesTarget || guildTargetPtr != nullptr) {
        if(op == "remove" || op == "disable") {
          error = "Patch op '" + op + "' is not supported for domain 'guilds'";
          return false;
          }
        hasGuildRulesConfig = true;
        resolvedDomain      = "guilds";
        if(isGuildConfigTarget)
          resolvedTargetId = "guild_config";
        else if(isGuildAttitudesTarget)
          resolvedTargetId = "attitudes";
        else if(isMonsterAttitudesTarget)
          resolvedTargetId = "monster_attitudes";
        else
          resolvedTargetId = !guildTargetPtr->symbol.empty() ? guildTargetPtr->symbol : std::to_string(guildTargetPtr->id);
        } else {
        error = "Patch target '" + target + "' not found in registry";
        return false;
        }
      }

    if(op == "remove") {
      if(resolvedDomain == "items") {
        itemByRuntime.erase(itemIt->second.runtimeId);
        itemsById.erase(itemIt);
        hasRemovedItemPatch = true;
        }
      else if(resolvedDomain == "recipes")    recipesById.erase(recipeIt);
      else if(resolvedDomain == "quests")     questsById.erase(questIt);
      else if(resolvedDomain == "dialogs")    dialogsById.erase(dialogIt);
      else if(resolvedDomain == "factions")   factionsById.erase(factionIt);
      else if(resolvedDomain == "worlds") {
        worldsById.erase(worldIt);
        worldDataRevision = nextWorldRevision();
        }
      else if(resolvedDomain == "npcs") {
        npcByRuntime.erase(npcIt->second.runtimeId);
        npcsById.erase(npcIt);
        }
      else if(resolvedDomain == "mobs") {
        mobsById.erase(mobIt);
        ++mobDataRevision;
        }
      else if(resolvedDomain == "spells") {
        spellByRuntime.erase(spellIt->second.runtimeId);
        spellsById.erase(spellIt);
        }
      else if(resolvedDomain == "statuses")   statusesById.erase(statusIt);
      else if(resolvedDomain == "trades")     tradesById.erase(tradeIt);
      else if(resolvedDomain == "trophies")   trophiesById.erase(trophyIt);
      else if(resolvedDomain == "placements") placementsById.erase(placementIt);
      else if(resolvedDomain == "routines")   routinesById.erase(routineIt);
      else if(resolvedDomain == "activities") activitiesById.erase(activityIt);
      else if(resolvedDomain == "strings")    stringsById.erase(stringIt);
      else if(resolvedDomain == "rules") {
        activeRulesDef = RulesDef{};
        hasRulesDef    = false;
        }
      recordField(resolvedDomain, resolvedTargetId, "*", "remove");
      continue;
      }

    if(op == "disable") {
      if(resolvedDomain == "items")           itemIt->second.disabled      = true;
      else if(resolvedDomain == "recipes")    recipeIt->second.disabled    = true;
      else if(resolvedDomain == "quests")     questIt->second.disabled     = true;
      else if(resolvedDomain == "dialogs")    dialogIt->second.disabled    = true;
      else if(resolvedDomain == "factions")   factionIt->second.disabled   = true;
      else if(resolvedDomain == "worlds") {
        worldIt->second.disabled = true;
        worldDataRevision = nextWorldRevision();
        }
      else if(resolvedDomain == "npcs")       npcIt->second.disabled       = true;
      else if(resolvedDomain == "mobs") {
        mobIt->second.disabled = true;
        ++mobDataRevision;
        }
      else if(resolvedDomain == "spells")     spellIt->second.disabled     = true;
      else if(resolvedDomain == "statuses")   statusIt->second.disabled    = true;
      else if(resolvedDomain == "trades")     tradeIt->second.disabled     = true;
      else if(resolvedDomain == "trophies")   trophyIt->second.disabled    = true;
      else if(resolvedDomain == "placements") placementIt->second.disabled = true;
      else if(resolvedDomain == "routines")   routineIt->second.disabled   = true;
      else if(resolvedDomain == "activities") activityIt->second.disabled  = true;
      else if(resolvedDomain == "strings")    stringIt->second.disabled    = true;
      else if(resolvedDomain == "rules") {
        activeRulesDef.disabled = true;
        rulesWasPatched         = true;
        }
      recordField(resolvedDomain, resolvedTargetId, "disabled", "disable");
      continue;
      }

    auto applyPathValue = [&](const std::string& fieldPath, const rapidjson::Value& val) -> bool {
      std::vector<PathSeg> segs;
      if(!parsePatchPath(fieldPath, segs, error))
        return false;

      if(resolvedDomain == "items")           return applyItemPath(itemIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "recipes")         return applyRecipePath(recipeIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "quests")          return applyQuestPath(questIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "dialogs")         return applyDialogPath(dialogIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "factions")        return applyFactionPath(factionIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "worlds") {
        if(!applyWorldPath(worldIt->second, segs, op, val, fieldPath, error))
          return false;
        worldDataRevision = nextWorldRevision();
        return true;
        }
      if(resolvedDomain == "npcs")            return applyNpcPath(npcIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "mobs") {
        if(!applyMobPath(mobIt->second, segs, op, val, fieldPath, error))
          return false;
        ++mobDataRevision;
        return true;
        }
      if(resolvedDomain == "spells")          return detail::applySpellField(spellIt->second, fieldPath, op, &val, error);
      if(resolvedDomain == "statuses")        return detail::applyStatusField(statusIt->second, fieldPath, op, &val, error);
      if(resolvedDomain == "rules") {
        if(!applyRulesPath(activeRulesDef, segs, op, val, fieldPath, error))
          return false;
        rulesWasPatched = true;
        if(fieldPath == "progression" || fieldPath.starts_with("progression.") ||
           fieldPath == "lp_per_level" || fieldPath == "hp_per_level" ||
           fieldPath == "xp_base" || fieldPath == "xp_step" ||
           fieldPath == "xp_thresholds" || fieldPath.rfind("xp_thresholds[", 0) == 0)
          rulesProgWasPatched = true;
        return true;
        }
      if(resolvedDomain == "guilds") {
        if(isGuildConfigTarget)
          return applyGuildConfigPath(activeGuildRules.config, segs, val, fieldPath, error);
        if(isGuildAttitudesTarget || isMonsterAttitudesTarget) {
          if(!applyAttitudesPatchValue(activeGuildRules, modAttitudeOverrideList, modId,
                                       isMonsterAttitudesTarget, fieldPath, op, val, error))
            return false;
          if(isMonsterAttitudesTarget)
            monsterAttitudesWerePatched = true;
          return true;
          }
        if(guildTargetPtr != nullptr)
          return applyGuildDefPath(*guildTargetPtr, segs, op, val, fieldPath, error);
        return false;
        }
      if(resolvedDomain == "trades")          return applyTradePath(tradeIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "trophies")        return applyTrophyPath(trophyIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "placements")      return applyPlacementPath(placementIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "routines")        return applyRoutinePath(routineIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "activities")      return applyActivityPath(activityIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "strings")         return applyStringPath(stringIt->second, segs, op, val, fieldPath, error);
      return false;
      };

    auto applyFieldOrExpandedImpl = [&](auto& self, const std::string& fieldPath, const rapidjson::Value& val) -> bool {
      if((op == "merge") && shouldExpandMergeSubObject(fieldPath, val)) {
        for(auto sub = val.MemberBegin(); sub != val.MemberEnd(); ++sub) {
          const std::string subKey(sub->name.GetString(), sub->name.GetStringLength());
          if(!self(self, fieldPath + "." + subKey, sub->value))
            return false;
          }
        return true;
        }
      if(resolvedDomain == "strings" && fieldPath == "text" && val.IsString()) {
        if(!applyPathValue(fieldPath, val))
          return false;
        recordField(resolvedDomain, resolvedTargetId, "text.default", op);
        return true;
        }
      if(!applyPathValue(fieldPath, val))
        return false;
      recordField(resolvedDomain, resolvedTargetId, fieldPath, op);
      return true;
      };
    auto applyFieldOrExpanded = [&](const std::string& fieldPath, const rapidjson::Value& val) -> bool {
      return applyFieldOrExpandedImpl(applyFieldOrExpandedImpl, fieldPath, val);
      };

    if(op == "array_add" || op == "array_remove") {
      auto fIt = pVal.FindMember("field");
      auto vIt = pVal.FindMember("value");
      if(fIt == pVal.MemberEnd() || !fIt->value.IsString() || vIt == pVal.MemberEnd()) {
        error = "Patch op '" + op + "' for '" + target + "' requires 'field' and 'value'";
        return false;
        }
      const std::string fieldPath(fIt->value.GetString(), fIt->value.GetStringLength());
      if(!applyPathValue(fieldPath, vIt->value))
        return false;
      recordField(resolvedDomain, resolvedTargetId, fieldPath, op);
      continue;
      }

    // op == "merge" or op == "set": support {"field": "...", "value": ...} OR {"set": {...}}.
    if(auto fIt = pVal.FindMember("field"); fIt != pVal.MemberEnd()) {
      if(!fIt->value.IsString()) {
        error = "Patch field 'field' for '" + target + "' must be a string";
        return false;
        }
      auto vIt = pVal.FindMember("value");
      if(vIt == pVal.MemberEnd()) {
        error = "Patch for '" + target + "' with 'field' requires 'value'";
        return false;
        }
      const std::string fieldPath(fIt->value.GetString(), fIt->value.GetStringLength());
      if(!applyFieldOrExpanded(fieldPath, vIt->value))
        return false;
      continue;
      }

    auto setIt = pVal.FindMember("set");
    if(setIt == pVal.MemberEnd() && op == "set")
      setIt = pVal.FindMember("value");
    if(resolvedDomain == "guilds" && (isGuildAttitudesTarget || isMonsterAttitudesTarget) &&
       setIt != pVal.MemberEnd() && setIt->value.IsArray()) {
      const std::string fp = isMonsterAttitudesTarget ? "monster_attitudes" : "attitudes";
      if(!applyAttitudesPatchValue(activeGuildRules, modAttitudeOverrideList, modId,
                                   isMonsterAttitudesTarget, fp, op, setIt->value, error))
        return false;
      if(isMonsterAttitudesTarget)
        monsterAttitudesWerePatched = true;
      recordField(resolvedDomain, resolvedTargetId, fp, op);
      continue;
      }
    if(setIt == pVal.MemberEnd() || !setIt->value.IsObject()) {
      error = "Patch for '" + target + "' requires object 'set' or 'field'+'value'";
      return false;
      }

    for(auto m = setIt->value.MemberBegin(); m != setIt->value.MemberEnd(); ++m) {
      const std::string fieldPath(m->name.GetString(), m->name.GetStringLength());
      if(!applyFieldOrExpanded(fieldPath, m->value))
        return false;
      }
    }

  return true;
  }();
  if(!ok && !filePath.empty() && !error.empty() && error.rfind(filePath, 0) != 0)
    error = std::string(filePath) + ": " + error;
  return ok;
  }

} // namespace modkit
