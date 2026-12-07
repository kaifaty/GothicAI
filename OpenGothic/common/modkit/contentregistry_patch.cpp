#include "contentregistry.h"
#include "game/rpgvocabulary.h"
#include "world/statuseffects.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

namespace {

struct PathSeg final {
  std::string           key;
  std::optional<size_t> index;
  };

bool parsePatchPath(std::string_view raw, std::vector<PathSeg>& out, std::string& error) {
  out.clear();
  if(raw.empty()) {
    error = "Patch field path cannot be empty";
    return false;
    }

  size_t pos = 0;
  while(pos < raw.size()) {
    if(raw[pos] == '.') {
      error = "Invalid empty segment in patch field path '" + std::string(raw) + "'";
      return false;
      }
    if(raw[pos] == '[') {
      const size_t close = raw.find(']', pos + 1);
      if(close == std::string_view::npos || close == pos + 1) {
        error = "Malformed array index in patch field path '" + std::string(raw) + "'";
        return false;
        }
      size_t idx = 0;
      for(size_t i = pos + 1; i < close; ++i) {
        const char ch = raw[i];
        if(ch < '0' || ch > '9') {
          error = "Non-numeric array index in patch field path '" + std::string(raw) + "'";
          return false;
          }
        if(idx > (std::numeric_limits<size_t>::max() - 9u) / 10u) {
          error = "Array index overflow in patch field path '" + std::string(raw) + "'";
          return false;
          }
        idx = idx * 10u + size_t(ch - '0');
        }
      out.push_back(PathSeg{{}, idx});
      pos = close + 1;
      if(pos < raw.size()) {
        if(raw[pos] == '.')
          ++pos;
        else if(raw[pos] != '[') {
          error = "Unexpected character after ']' in patch field path '" + std::string(raw) + "'";
          return false;
          }
        }
      continue;
      }

    size_t end = pos;
    while(end < raw.size() && raw[end] != '.' && raw[end] != '[')
      ++end;
    out.push_back(PathSeg{std::string(raw.substr(pos, end - pos)), std::nullopt});
    pos = end;
    if(pos < raw.size() && raw[pos] == '.') {
      ++pos;
      if(pos == raw.size()) {
        error = "Trailing '.' in patch field path '" + std::string(raw) + "'";
        return false;
        }
      }
    }
  return !out.empty();
  }

std::string lowerAscii(std::string_view s) {
  std::string out(s.size(), '\0');
  for(size_t i = 0; i < s.size(); ++i)
    out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
  return out;
  }

std::string upperAscii(std::string_view s) {
  std::string out(s.size(), '\0');
  for(size_t i = 0; i < s.size(); ++i)
    out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
  return out;
  }

template <class MapT>
auto findMutableWithAlias(MapT& map, std::string_view id) -> typename MapT::iterator {
  if(auto it = map.find(id); it != map.end())
    return it;
  const std::string alias = ContentRegistry::canonicalAliasId(id);
  if(!alias.empty() && alias != id) {
    if(auto it = map.find(alias); it != map.end())
      return it;
    }
  return map.end();
  }

bool expectInt32(const rapidjson::Value& val, int32_t& out, std::string_view field, std::string& error) {
  if(!val.IsInt()) { error = "Patch field '" + std::string(field) + "' must be int32"; return false; }
  out = val.GetInt(); return true;
  }

bool expectUint32(const rapidjson::Value& val, uint32_t& out, std::string_view field, std::string& error) {
  if(!val.IsUint()) { error = "Patch field '" + std::string(field) + "' must be uint32"; return false; }
  out = val.GetUint(); return true;
  }

bool expectFloat(const rapidjson::Value& val, float& out, std::string_view field, std::string& error) {
  if(!val.IsNumber()) { error = "Patch field '" + std::string(field) + "' must be a number"; return false; }
  const double d = val.GetDouble();
  if(!std::isfinite(d) || std::abs(d) > double(std::numeric_limits<float>::max())) {
    error = "Patch field '" + std::string(field) + "' out of float range"; return false;
    }
  out = float(d); return true;
  }

bool expectBool(const rapidjson::Value& val, bool& out, std::string_view field, std::string& error) {
  if(!val.IsBool()) { error = "Patch field '" + std::string(field) + "' must be bool"; return false; }
  out = val.GetBool(); return true;
  }

bool expectString(const rapidjson::Value& val, std::string& out, std::string_view field, std::string& error) {
  if(!val.IsString()) { error = "Patch field '" + std::string(field) + "' must be string"; return false; }
  out.assign(val.GetString(), val.GetStringLength()); return true;
  }

bool readVec3(const rapidjson::Value& val, Vec3f& out, std::string_view field, std::string& error) {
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
  error = "Patch field '" + std::string(field) + "' must be [x,y,z] or {x,y,z}";
  return false;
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

bool parseDamageIndex(std::string_view raw, uint32_t& outIdx) {
  const std::string k = lowerAscii(raw);
  if(k == "barrier" || k == "0") { outIdx = DamageType::BARRIER; return true; }
  if(k == "blunt"   || k == "1") { outIdx = DamageType::BLUNT;   return true; }
  if(k == "edge"    || k == "2") { outIdx = DamageType::EDGE;    return true; }
  if(k == "fire"    || k == "3") { outIdx = DamageType::FIRE;    return true; }
  if(k == "fly"     || k == "4") { outIdx = DamageType::FLY;     return true; }
  if(k == "magic"   || k == "5") { outIdx = DamageType::MAGIC;   return true; }
  if(k == "point"   || k == "6") { outIdx = DamageType::POINT;   return true; }
  if(k == "fall"    || k == "7") { outIdx = DamageType::FALL;    return true; }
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

int32_t categoryMainFlag(std::string_view cat) noexcept {
  if(cat == "weapon_1h" || cat == "weapon_2h" || cat == "melee") return int32_t(ITM_CAT_NF);
  if(cat == "bow" || cat == "crossbow" || cat == "ranged")       return int32_t(ITM_CAT_FF);
  if(cat == "armor")  return int32_t(ITM_CAT_ARMOR);
  if(cat == "food")   return int32_t(ITM_CAT_FOOD);
  if(cat == "potion") return int32_t(ITM_CAT_POTION);
  if(cat == "magic" || cat == "ring" || cat == "amulet" || cat == "belt") return int32_t(ITM_CAT_MAGIC);
  if(cat == "rune")   return int32_t(ITM_CAT_RUNE);
  if(cat == "doc" || cat == "document") return int32_t(ITM_CAT_DOCS);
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

uint32_t parseStatusTag(std::string_view raw) {
  const std::string tag = lowerAscii(raw);
  if(tag == "buff")     return StatusTag::Buff;
  if(tag == "debuff")   return StatusTag::Debuff;
  if(tag == "fire")     return StatusTag::Fire;
  if(tag == "frost")    return StatusTag::Frost;
  if(tag == "poison")   return StatusTag::Poison;
  if(tag == "bleed")    return StatusTag::Bleed;
  if(tag == "wet")      return StatusTag::Wet;
  if(tag == "electric") return StatusTag::Electric;
  if(tag == "stun")     return StatusTag::Stun;
  if(tag == "slow")     return StatusTag::Slow;
  if(tag == "haste")    return StatusTag::Haste;
  if(tag == "shield")   return StatusTag::Shield;
  if(tag == "dot")      return StatusTag::DoT;
  if(tag == "hot")      return StatusTag::HoT;
  if(tag == "magic")    return StatusTag::Magic;
  if(tag == "alchemy")  return StatusTag::Alchemy;
  return StatusTag::None;
  }

bool parseTagMaskVal(const rapidjson::Value& val, uint32_t& out, std::string_view field, std::string& error) {
  if(val.IsUint()) {
    out = val.GetUint();
    return true;
    }
  if(val.IsString()) {
    out = parseStatusTag(std::string_view(val.GetString(), val.GetStringLength()));
    return true;
    }
  if(val.IsArray()) {
    uint32_t mask = 0u;
    for(const auto& el : val.GetArray()) {
      if(!el.IsString()) {
        error = "Tag array element in '" + std::string(field) + "' must be string";
        return false;
        }
      mask |= parseStatusTag(std::string_view(el.GetString(), el.GetStringLength()));
      }
    out = mask;
    return true;
    }
  error = "Patch field '" + std::string(field) + "' must be tag mask uint, string, or string array";
  return false;
  }

uint8_t parseStackPolicyName(std::string_view raw) {
  const std::string p = lowerAscii(raw);
  if(p == "stack")             return static_cast<uint8_t>(StatusStackPolicy::Stack);
  if(p == "replace_strongest") return static_cast<uint8_t>(StatusStackPolicy::ReplaceStrongest);
  if(p == "independent")       return static_cast<uint8_t>(StatusStackPolicy::Independent);
  return static_cast<uint8_t>(StatusStackPolicy::Refresh);
  }

std::string strOfAny(const rapidjson::Value& obj, const char* k1, const char* k2) {
  if(auto it = obj.FindMember(k1); it != obj.MemberEnd() && it->value.IsString())
    return std::string(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember(k2); it != obj.MemberEnd() && it->value.IsString())
    return std::string(it->value.GetString(), it->value.GetStringLength());
  return {};
  }

bool parseStringVector(const rapidjson::Value& val, std::vector<std::string>& out,
                       std::string_view field, std::string& error) {
  if(!val.IsArray()) {
    error = "Patch field '" + std::string(field) + "' must be string array";
    return false;
    }
  std::vector<std::string> next;
  next.reserve(val.Size());
  for(const auto& el : val.GetArray()) {
    if(!el.IsString()) {
      error = "Array element in '" + std::string(field) + "' must be string";
      return false;
      }
    next.emplace_back(el.GetString(), el.GetStringLength());
    }
  out = std::move(next);
  return true;
  }

bool patchStringVectorPath(std::vector<std::string>& vec, const std::vector<PathSeg>& segs, size_t idx,
                           std::string_view op, const rapidjson::Value& val,
                           std::string_view fullPath, std::string& error) {
  if(idx == segs.size()) {
    if(op == "array_add") {
      std::string s;
      if(!expectString(val, s, fullPath, error))
        return false;
      vec.push_back(std::move(s));
      return true;
      }
    if(op == "array_remove") {
      if(val.IsUint()) {
        const size_t i = val.GetUint();
        if(i >= vec.size()) {
          error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'";
          return false;
          }
        vec.erase(vec.begin() + ptrdiff_t(i));
        return true;
        }
      std::string target;
      if(!expectString(val, target, fullPath, error))
        return false;
      vec.erase(std::remove(vec.begin(), vec.end(), target), vec.end());
      return true;
      }
    return parseStringVector(val, vec, fullPath, error);
    }
  if(idx + 1 != segs.size() || !segs[idx].index.has_value()) {
    error = "Invalid string array path '" + std::string(fullPath) + "'";
    return false;
    }
  const size_t i = *segs[idx].index;
  if(i >= vec.size()) {
    error = "Array index out of bounds in '" + std::string(fullPath) + "'";
    return false;
    }
  return expectString(val, vec[i], fullPath, error);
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
  if(!obj.IsObject()) {
    error = "Trade grant in '" + std::string(field) + "' must be an object";
    return false;
    }
  grant.itemId = strOfAny(obj, "item_id", "item");
  if(auto s = obj.FindMember("item_symbol"); s != obj.MemberEnd() && !expectString(s->value, grant.itemSymbol, field, error))
    return false;
  if(grant.itemId.empty() && grant.itemSymbol.empty()) {
    error = "Trade grant in '" + std::string(field) + "' requires 'item_id' or 'item_symbol'";
    return false;
    }
  if(auto a = obj.FindMember("amount"); a != obj.MemberEnd() && a->value.IsUint())
    grant.amount = std::max(1u, a->value.GetUint());
  else if(auto c = obj.FindMember("count"); c != obj.MemberEnd() && c->value.IsUint())
    grant.amount = std::max(1u, c->value.GetUint());
  return true;
  }

bool parseTradeGrantArray(const rapidjson::Value& val, std::vector<TradeGrantDef>& out,
                          std::string_view field, std::string& error) {
  if(!val.IsArray()) {
    error = "Trade field '" + std::string(field) + "' must be an array";
    return false;
    }
  std::vector<TradeGrantDef> next;
  next.reserve(val.Size());
  for(const auto& el : val.GetArray()) {
    TradeGrantDef g;
    if(!parseTradeGrantObj(el, g, field, error))
      return false;
    next.push_back(std::move(g));
    }
  out = std::move(next);
  return true;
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
  if(auto it = obj.FindMember("requires_old_world"); it != obj.MemberEnd() && it->value.IsBool())
    batch.requiresOldWorld = it->value.GetBool();
  if(auto it = obj.FindMember("once"); it != obj.MemberEnd() && !expectBool(it->value, batch.once, field, error))
    return false;
  if(auto it = obj.FindMember("bonus_condition"); it != obj.MemberEnd() && it->value.IsString())
    batch.bonusCondition.assign(it->value.GetString(), it->value.GetStringLength());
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
  if(idx == segs.size()) {
    if(op == "array_add") {
      ElemT elem{};
      if(!parseElem(val, elem, fullPath, error))
        return false;
      vec.push_back(std::move(elem));
      return true;
      }
    if(op == "array_remove") {
      if(val.IsUint()) {
        const size_t i = val.GetUint();
        if(i >= vec.size()) {
          error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'";
          return false;
          }
        vec.erase(vec.begin() + ptrdiff_t(i));
        return true;
        }
      std::string matchKey;
      if(val.IsString()) {
        matchKey.assign(val.GetString(), val.GetStringLength());
        } else if(val.IsObject()) {
        matchKey = strOfAny(val, "item_id", "item");
        if(matchKey.empty())
          matchKey = strOfAny(val, "id", "name");
        if(matchKey.empty())
          matchKey = strOfAny(val, "npc_id", "mob_id");
        if(matchKey.empty())
          matchKey = strOfAny(val, "state_id", "waypoint");
        }
      if(matchKey.empty()) {
        error = "array_remove on '" + std::string(fullPath) + "' requires string key, object key, or index";
        return false;
        }
      vec.erase(std::remove_if(vec.begin(), vec.end(), [&](const ElemT& el) {
        const std::string k = getKey(el);
        return k == matchKey || ContentRegistry::canonicalAliasId(k) == matchKey;
        }), vec.end());
      return true;
      }
    if(!val.IsArray()) {
      error = "Patch field '" + std::string(fullPath) + "' must be an array";
      return false;
      }
    std::vector<ElemT> next;
    next.reserve(val.Size());
    for(const auto& el : val.GetArray()) {
      ElemT parsed{};
      if(!parseElem(el, parsed, fullPath, error))
        return false;
      next.push_back(std::move(parsed));
      }
    vec = std::move(next);
    return true;
    }

  if(!segs[idx].index.has_value()) {
    error = "Expected array index in path '" + std::string(fullPath) + "'";
    return false;
    }
  const size_t i = *segs[idx].index;
  if(i >= vec.size()) {
    error = "Array index " + std::to_string(i) + " out of bounds in '" + std::string(fullPath) + "'";
    return false;
    }
  if(idx + 1 == segs.size()) {
    if(op == "merge" && val.IsObject()) {
      ElemT merged = vec[i];
      for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
        const std::string mk(m->name.GetString(), m->name.GetStringLength());
        const std::vector<PathSeg> subSeg{PathSeg{mk, std::nullopt}};
        if(!patchSubPath(merged, subSeg, 0, op, m->value, std::string(fullPath) + "." + mk, error))
          return false;
        }
      vec[i] = std::move(merged);
      return true;
      }
    ElemT parsed{};
    if(!parseElem(val, parsed, fullPath, error))
      return false;
    vec[i] = std::move(parsed);
    return true;
    }
  return patchSubPath(vec[i], segs, idx + 1, op, val, fullPath, error);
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
    if(k == "main_flag")    return expectInt32(val, item.record.main_flag, fullPath, error);
    if(k == "flags") {
      uint32_t f = 0;
      if(!expectUint32(val, f, fullPath, error)) return false;
      item.record.flags = ItemFlag(f);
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

  error = "Unsupported item patch field '" + std::string(fullPath) + "'";
  return false;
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
  error = "Unsupported quest patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyDialogPath(DialogDef& d, const std::vector<PathSeg>& segs, std::string_view op,
                     const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "npc") {
      if(!expectString(val, d.npc, fullPath, error)) return false;
      d.npc = upperAscii(d.npc);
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

bool applySpellPath(SpellDef& sp, const std::vector<PathSeg>& segs, std::string_view,
                    const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  if(segs.size() == 1 && !segs[0].index.has_value()) {
    const std::string& k = segs[0].key;
    if(k == "name")             return expectString(val, sp.name, fullPath, error);
    if(k == "description")      return expectString(val, sp.description, fullPath, error);
    if(k == "cost_mana")        return expectInt32(val, sp.costMana, fullPath, error);
    if(k == "cost_stamina")     return expectInt32(val, sp.costStamina, fullPath, error);
    if(k == "cooldown_ms")      return expectUint32(val, sp.cooldownMs, fullPath, error);
    if(k == "target_mode")      return expectString(val, sp.targetMode, fullPath, error);
    if(k == "projectile_speed") return expectFloat(val, sp.projectileSpeed, fullPath, error);
    if(k == "range")            return expectFloat(val, sp.range, fullPath, error);
    if(k == "damage")           return expectInt32(val, sp.damage, fullPath, error);
    if(k == "damage_type")      return expectString(val, sp.damageType, fullPath, error);
    if(k == "vfx")              return expectString(val, sp.vfx, fullPath, error);
    if(k == "sfx")              return expectString(val, sp.sfx, fullPath, error);
    if(k == "on_cast_hook")     return expectString(val, sp.onCastHook, fullPath, error);
    if(k == "apply_status")     return expectString(val, sp.applyStatus, fullPath, error);
    if(k == "disabled")         return expectBool(val, sp.disabled, fullPath, error);
    }
  error = "Unsupported spell patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyStatusPath(StatusEffectDef& st, const std::vector<PathSeg>& segs, std::string_view,
                     const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "name")             return expectString(val, st.name, fullPath, error);
    if(k == "description")      return expectString(val, st.description, fullPath, error);
    if(k == "disabled")         return expectBool(val, st.disabled, fullPath, error);
    if(k == "tags")             return parseTagMaskVal(val, st.spec.tags, fullPath, error);
    if(k == "dispels_tags")     return parseTagMaskVal(val, st.spec.dispelsTags, fullPath, error);
    if(k == "blocked_by_tags")  return parseTagMaskVal(val, st.spec.blockedByTags, fullPath, error);
    if(k == "stack_policy") {
      if(val.IsString()) {
        st.spec.stackPolicy = parseStackPolicyName(std::string_view(val.GetString(), val.GetStringLength()));
        return true;
        }
      if(val.IsUint()) {
        st.spec.stackPolicy = static_cast<uint8_t>(std::min(val.GetUint(), 3u));
        return true;
        }
      error = "Patch field 'stack_policy' must be string or uint";
      return false;
      }
    if(k == "max_stacks") {
      uint32_t ms = 1;
      if(!expectUint32(val, ms, fullPath, error)) return false;
      st.spec.maxStacks = static_cast<uint16_t>(std::clamp(ms, 1u, 1000u));
      return true;
      }
    if(k == "duration_ms") {
      if(!val.IsUint64()) { error = "Patch field 'duration_ms' must be uint64"; return false; }
      st.spec.durationMs = val.GetUint64();
      return true;
      }
    if(k == "tick_interval_ms") {
      if(!val.IsUint64()) { error = "Patch field 'tick_interval_ms' must be uint64"; return false; }
      st.spec.tickIntervalMs = val.GetUint64();
      return true;
      }
    if(k == "magnitude") return expectFloat(val, st.spec.magnitude, fullPath, error);
    }

  const std::string& mk = (k == "modifiers" && segs.size() == 2 && !segs[1].index.has_value())
      ? segs[1].key : (segs.size() == 1 ? k : std::string{});
  if(!mk.empty()) {
    if(mk == "damage_outgoing_scale") return expectFloat(val, st.spec.damageOutgoingScale, fullPath, error);
    if(mk == "damage_incoming_scale") return expectFloat(val, st.spec.damageIncomingScale, fullPath, error);
    if(mk == "move_speed_scale")      return expectFloat(val, st.spec.moveSpeedScale, fullPath, error);
    if(mk == "stamina_regen_scale")   return expectFloat(val, st.spec.staminaRegenScale, fullPath, error);
    if(mk == "armor_flat")            return expectInt32(val, st.spec.armorFlat, fullPath, error);
    if(mk == "hp_tick_delta")         return expectInt32(val, st.spec.hpTickDelta, fullPath, error);
    if(mk == "mana_tick_delta")       return expectInt32(val, st.spec.manaTickDelta, fullPath, error);
    }

  error = "Unsupported status patch field '" + std::string(fullPath) + "'";
  return false;
  }

bool applyRulesPath(RulesDef& rules, const std::vector<PathSeg>& segs, std::string_view op,
                    const rapidjson::Value& val, std::string_view fullPath, std::string& error) {
  const std::string& k = segs[0].key;
  if(segs.size() == 1) {
    if(k == "start_attrs")           return parseIntMap(val, rules.startAttrs, op == "set", fullPath, error);
    if(k == "max_attrs")             return parseIntMap(val, rules.maxAttrs, op == "set", fullPath, error);
    if(k == "xp_base")               return expectInt32(val, rules.xpBase, fullPath, error);
    if(k == "xp_step")               return expectInt32(val, rules.xpStep, fullPath, error);
    if(k == "lp_per_level")          return expectInt32(val, rules.lpPerLevel, fullPath, error);
    if(k == "hp_per_level")          return expectInt32(val, rules.hpPerLevel, fullPath, error);
    if(k == "trade_multiplier")      return expectFloat(val, rules.tradeMultiplier, fullPath, error);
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
  error = "Unsupported rules patch field '" + std::string(fullPath) + "'";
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
    if(fk == "requires_old_world") return expectBool(val, batch.requiresOldWorld, fullPath, error);
    if(fk == "once")               return expectBool(val, batch.once, fullPath, error);
    if(fk == "bonus_condition")    return expectString(val, batch.bonusCondition, fullPath, error);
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
  if(segs.size() == 1) {
    if(k == "world_id" || k == "world")         return expectString(val, p.worldId, fullPath, error);
    if(k == "kind")                             return expectString(val, p.kind, fullPath, error);
    if(k == "archetype_id" || k == "archetype") return expectString(val, p.archetypeId, fullPath, error);
    if(k == "vob_name")                         return expectString(val, p.vobName, fullPath, error);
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
  return topKey == "damage" || topKey == "protection" || topKey == "attrs" ||
         topKey == "protections" || topKey == "start_attrs" || topKey == "max_attrs" ||
         topKey == "combat" || topKey == "modifiers" || topKey == "hooks" ||
         topKey == "text" || topKey == "default_props" || topKey == "default_props.custom";
  }

std::string normalizeDomainName(std::string_view raw) {
  if(raw == "ou" || raw == "svm")
    return "strings";
  return std::string(raw);
  }

bool isValidDomainName(std::string_view d) {
  return d == "items" || d == "recipes" || d == "quests" || d == "dialogs" ||
         d == "factions" || d == "worlds" || d == "npcs" || d == "mobs" ||
         d == "spells" || d == "statuses" || d == "rules" || d == "trades" ||
         d == "trophies" || d == "placements" || d == "routines" ||
         d == "activities" || d == "strings";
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

bool ContentRegistry::applyPatchesJson(const std::string& modId, std::string_view jsonText,
                                       std::vector<std::string>& warnings, std::string& error) {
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
      if(op == "add_ingredient") {
        const rapidjson::Value* src = &pVal;
        if(auto vIt = pVal.FindMember("value"); vIt != pVal.MemberEnd() && vIt->value.IsObject())
          src = &vIt->value;
        RecipeIngredient ing;
        if(!parseRecipeIngredientObj(*src, ing, "ingredients", error))
          return false;
        recIt->second.ingredients.push_back(std::move(ing));
        recordField("recipes", recIt->first, "ingredients", op);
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
        recordField("recipes", recIt->first, "ingredients", op);
        }
      continue;
      }

    // Resolve target across all 17 domains (16 map-keyed + singleton rules).
    std::string resolvedDomain;
    std::string resolvedTargetId;

    auto itemIt      = allowDomain("items")      ? findMutableWithAlias(itemsById, target)      : itemsById.end();
    auto recipeIt    = allowDomain("recipes")    ? findMutableWithAlias(recipesById, target)    : recipesById.end();
    auto questIt     = allowDomain("quests")     ? findMutableWithAlias(questsById, target)     : questsById.end();
    auto dialogIt    = allowDomain("dialogs")    ? findMutableWithAlias(dialogsById, target)    : dialogsById.end();
    auto factionIt   = allowDomain("factions")   ? findMutableWithAlias(factionsById, target)   : factionsById.end();
    auto worldIt     = allowDomain("worlds")     ? findMutableWithAlias(worldsById, target)     : worldsById.end();
    auto npcIt       = allowDomain("npcs")       ? findMutableWithAlias(npcsById, target)       : npcsById.end();
    auto mobIt       = allowDomain("mobs")       ? findMutableWithAlias(mobsById, target)       : mobsById.end();
    auto spellIt     = allowDomain("spells")     ? findMutableWithAlias(spellsById, target)     : spellsById.end();
    auto statusIt    = allowDomain("statuses")   ? findMutableWithAlias(statusesById, target)   : statusesById.end();
    auto tradeIt     = allowDomain("trades")     ? findMutableWithAlias(tradesById, target)     : tradesById.end();
    auto trophyIt    = allowDomain("trophies")   ? findMutableWithAlias(trophiesById, target)   : trophiesById.end();
    auto placementIt = allowDomain("placements") ? findMutableWithAlias(placementsById, target) : placementsById.end();
    auto routineIt   = allowDomain("routines")   ? findMutableWithAlias(routinesById, target)   : routinesById.end();
    auto activityIt  = allowDomain("activities") ? findMutableWithAlias(activitiesById, target) : activitiesById.end();
    auto stringIt    = allowDomain("strings")    ? findMutableWithAlias(stringsById, target)    : stringsById.end();

    const bool isRulesTarget = allowDomain("rules") &&
      (target == "rules" || target == "base_gothic:rules" || target == "gothic:rules" ||
       (hasRulesDef && !activeRulesDef.id.empty() &&
        (target == activeRulesDef.id || canonicalAliasId(target) == activeRulesDef.id)));

    if(itemIt != itemsById.end())           { resolvedDomain = "items";      resolvedTargetId = itemIt->first; }
    else if(recipeIt != recipesById.end())  { resolvedDomain = "recipes";    resolvedTargetId = recipeIt->first; }
    else if(questIt != questsById.end())    { resolvedDomain = "quests";     resolvedTargetId = questIt->first; }
    else if(dialogIt != dialogsById.end())  { resolvedDomain = "dialogs";    resolvedTargetId = dialogIt->first; }
    else if(factionIt != factionsById.end()){ resolvedDomain = "factions";   resolvedTargetId = factionIt->first; }
    else if(worldIt != worldsById.end())    { resolvedDomain = "worlds";     resolvedTargetId = worldIt->first; }
    else if(npcIt != npcsById.end())        { resolvedDomain = "npcs";       resolvedTargetId = npcIt->first; }
    else if(mobIt != mobsById.end())        { resolvedDomain = "mobs";       resolvedTargetId = mobIt->first; }
    else if(spellIt != spellsById.end())    { resolvedDomain = "spells";     resolvedTargetId = spellIt->first; }
    else if(statusIt != statusesById.end()) { resolvedDomain = "statuses";   resolvedTargetId = statusIt->first; }
    else if(tradeIt != tradesById.end())    { resolvedDomain = "trades";     resolvedTargetId = tradeIt->first; }
    else if(trophyIt != trophiesById.end()) { resolvedDomain = "trophies";   resolvedTargetId = trophyIt->first; }
    else if(placementIt != placementsById.end()) { resolvedDomain = "placements"; resolvedTargetId = placementIt->first; }
    else if(routineIt != routinesById.end()) { resolvedDomain = "routines";   resolvedTargetId = routineIt->first; }
    else if(activityIt != activitiesById.end()) { resolvedDomain = "activities"; resolvedTargetId = activityIt->first; }
    else if(stringIt != stringsById.end())  { resolvedDomain = "strings";    resolvedTargetId = stringIt->first; }
    else if(isRulesTarget) {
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
      error = "Patch target '" + target + "' not found in registry";
      return false;
      }

    if(op == "remove") {
      if(resolvedDomain == "items") {
        itemIdByRuntime.erase(itemIt->second.runtimeId);
        itemsById.erase(itemIt);
        }
      else if(resolvedDomain == "recipes")    recipesById.erase(recipeIt);
      else if(resolvedDomain == "quests")     questsById.erase(questIt);
      else if(resolvedDomain == "dialogs")    dialogsById.erase(dialogIt);
      else if(resolvedDomain == "factions")   factionsById.erase(factionIt);
      else if(resolvedDomain == "worlds")     worldsById.erase(worldIt);
      else if(resolvedDomain == "npcs") {
        npcIdByRuntime.erase(npcIt->second.runtimeId);
        npcsById.erase(npcIt);
        }
      else if(resolvedDomain == "mobs")       mobsById.erase(mobIt);
      else if(resolvedDomain == "spells") {
        spellIdByRuntime.erase(spellIt->second.runtimeId);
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
      else if(resolvedDomain == "worlds")     worldIt->second.disabled     = true;
      else if(resolvedDomain == "npcs")       npcIt->second.disabled       = true;
      else if(resolvedDomain == "mobs")       mobIt->second.disabled       = true;
      else if(resolvedDomain == "spells")     spellIt->second.disabled     = true;
      else if(resolvedDomain == "statuses")   statusIt->second.disabled    = true;
      else if(resolvedDomain == "trades")     tradeIt->second.disabled     = true;
      else if(resolvedDomain == "trophies")   trophyIt->second.disabled    = true;
      else if(resolvedDomain == "placements") placementIt->second.disabled = true;
      else if(resolvedDomain == "routines")   routineIt->second.disabled   = true;
      else if(resolvedDomain == "activities") activityIt->second.disabled  = true;
      else if(resolvedDomain == "strings")    stringIt->second.disabled    = true;
      else if(resolvedDomain == "rules")      activeRulesDef.disabled      = true;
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
      if(resolvedDomain == "worlds")          return applyWorldPath(worldIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "npcs")            return applyNpcPath(npcIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "mobs")            return applyMobPath(mobIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "spells")          return applySpellPath(spellIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "statuses")        return applyStatusPath(statusIt->second, segs, op, val, fieldPath, error);
      if(resolvedDomain == "rules")           return applyRulesPath(activeRulesDef, segs, op, val, fieldPath, error);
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
  }

} // namespace modkit
