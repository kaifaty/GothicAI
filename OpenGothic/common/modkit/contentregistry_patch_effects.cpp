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

std::string strOf(const rapidjson::Value& obj, const char* key, std::string_view fallback = {}) {
  if(auto it = obj.FindMember(key); it != obj.MemberEnd() && it->value.IsString())
    return std::string(it->value.GetString(), it->value.GetStringLength());
  return std::string(fallback);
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

bool expectBoolOrInt(const rapidjson::Value& val, bool& out, std::string_view field, std::string& error) {
  if(val.IsBool()) { out = val.GetBool(); return true; }
  if(val.IsInt())  { out = (val.GetInt() != 0); return true; }
  error = "Patch field '" + std::string(field) + "' must be bool or int";
  return false;
  }

bool expectString(const rapidjson::Value& val, std::string& out, std::string_view field, std::string& error) {
  if(!val.IsString()) { error = "Patch field '" + std::string(field) + "' must be string"; return false; }
  out.assign(val.GetString(), val.GetStringLength()); return true;
  }

bool patchStringVector(std::vector<std::string>& vec, const std::vector<PathSeg>& segs, size_t idx,
                       std::string_view op, const rapidjson::Value& val,
                       std::string_view fullPath, std::string& error) {
  if(idx == segs.size()) {
    if(op == "array_add") {
      std::string s;
      if(!expectString(val, s, fullPath, error)) return false;
      vec.push_back(std::move(s));
      return true;
      }
    if(op == "array_remove") {
      if(val.IsUint()) {
        const size_t i = val.GetUint();
        if(i >= vec.size()) { error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'"; return false; }
        vec.erase(vec.begin() + ptrdiff_t(i));
        return true;
        }
      std::string target;
      if(!expectString(val, target, fullPath, error)) return false;
      vec.erase(std::remove(vec.begin(), vec.end(), target), vec.end());
      return true;
      }
    if(!val.IsArray()) { error = "Patch field '" + std::string(fullPath) + "' must be string array"; return false; }
    std::vector<std::string> next;
    next.reserve(val.Size());
    for(const auto& el : val.GetArray()) {
      if(!el.IsString()) { error = "Array element in '" + std::string(fullPath) + "' must be string"; return false; }
      next.emplace_back(el.GetString(), el.GetStringLength());
      }
    vec = std::move(next);
    return true;
    }
  if(idx + 1 != segs.size() || !segs[idx].index.has_value()) {
    error = "Invalid string array path '" + std::string(fullPath) + "'";
    return false;
    }
  const size_t i = *segs[idx].index;
  if(i >= vec.size()) { error = "Array index out of bounds in '" + std::string(fullPath) + "'"; return false; }
  return expectString(val, vec[i], fullPath, error);
  }

bool patchUint32Vector(std::vector<uint32_t>& vec, const std::vector<PathSeg>& segs, size_t idx,
                       std::string_view op, const rapidjson::Value& val,
                       std::string_view fullPath, std::string& error) {
  if(idx == segs.size()) {
    if(op == "array_add") {
      uint32_t u = 0;
      if(!expectUint32(val, u, fullPath, error)) return false;
      vec.push_back(u);
      return true;
      }
    if(op == "array_remove") {
      if(val.IsUint()) {
        const uint32_t target = val.GetUint();
        vec.erase(std::remove(vec.begin(), vec.end(), target), vec.end());
        return true;
        }
      error = "array_remove on '" + std::string(fullPath) + "' requires uint32";
      return false;
      }
    if(!val.IsArray()) { error = "Patch field '" + std::string(fullPath) + "' must be uint32 array"; return false; }
    std::vector<uint32_t> next;
    next.reserve(val.Size());
    for(const auto& el : val.GetArray()) {
      if(!el.IsUint()) { error = "Array element in '" + std::string(fullPath) + "' must be uint32"; return false; }
      next.push_back(el.GetUint());
      }
    vec = std::move(next);
    return true;
    }
  if(idx + 1 != segs.size() || !segs[idx].index.has_value()) {
    error = "Invalid uint32 array path '" + std::string(fullPath) + "'";
    return false;
    }
  const size_t i = *segs[idx].index;
  if(i >= vec.size()) { error = "Array index out of bounds in '" + std::string(fullPath) + "'"; return false; }
  return expectUint32(val, vec[i], fullPath, error);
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
        for(const char* k : {"id", "type", "stat", "status_id", "script", "function", "flag_name"}) {
          matchKey = strOf(val, k);
          if(!matchKey.empty())
            break;
          }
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

// --- Item Effects Parsers & Patchers ---

bool parseItemFlagMask(const rapidjson::Value& val, uint32_t& out, std::string_view fieldPath, std::string& error) {
  auto bitFor = [](std::string_view raw) -> uint32_t {
    std::string k = lowerAscii(raw);
    if(k.rfind("itm_", 0) == 0) k.erase(0, 4);
    if(k == "dagger" || k == "dag")               return uint32_t(ITM_DAG);
    if(k == "sword" || k == "swd")                return uint32_t(ITM_SWD);
    if(k == "axe")                                return uint32_t(ITM_AXE);
    if(k == "two_handed_sword" || k == "2hd_swd") return uint32_t(ITM_2HD_SWD);
    if(k == "two_handed_axe" || k == "2hd_axe")   return uint32_t(ITM_2HD_AXE);
    if(k == "shield")                             return uint32_t(ITM_SHIELD);
    if(k == "bow")                                return uint32_t(ITM_BOW);
    if(k == "crossbow")                           return uint32_t(ITM_CROSSBOW);
    if(k == "multi")                              return uint32_t(ITM_MULTI);
    if(k == "amulet")                             return uint32_t(ITM_AMULET);
    if(k == "ring")                               return uint32_t(ITM_RING);
    if(k == "belt")                               return uint32_t(ITM_BELT);
    if(k == "mission")                            return uint32_t(ITM_MISSION);
    if(k == "torch")                              return uint32_t(ITM_TORCH);
    return 0u;
    };
  if(val.IsUint()) { out = val.GetUint(); return true; }
  if(val.IsInt() && val.GetInt() >= 0) { out = static_cast<uint32_t>(val.GetInt()); return true; }
  if(val.IsString()) { out = bitFor(std::string_view(val.GetString(), val.GetStringLength())); return true; }
  if(val.IsArray()) {
    uint32_t mask = 0u;
    for(const auto& el : val.GetArray()) {
      if(el.IsString()) mask |= bitFor(std::string_view(el.GetString(), el.GetStringLength()));
      else if(el.IsUint()) mask |= el.GetUint();
      else { error = "Patch field '" + std::string(fieldPath) + "' elements must be string or uint"; return false; }
      }
    out = mask;
    return true;
    }
  error = "Patch field '" + std::string(fieldPath) + "' must be uint, string, or array";
  return false;
  }

bool parseAttrCode(const rapidjson::Value& v, int32_t& out) {
  if(v.IsInt()) { out = v.GetInt(); return true; }
  if(!v.IsString()) return false;
  const std::string k = lowerAscii(std::string_view(v.GetString(), v.GetStringLength()));
  if(k == "hp" || k == "hitpoints")                 { out = int32_t(NpcAttribute::HITPOINTS); return true; }
  if(k == "hp_max" || k == "hitpoints_max")         { out = int32_t(NpcAttribute::HITPOINTS_MAX); return true; }
  if(k == "mana")                                   { out = int32_t(NpcAttribute::MANA); return true; }
  if(k == "mana_max")                               { out = int32_t(NpcAttribute::MANA_MAX); return true; }
  if(k == "str" || k == "strength")                 { out = int32_t(NpcAttribute::STRENGTH); return true; }
  if(k == "dex" || k == "dexterity")                { out = int32_t(NpcAttribute::DEXTERITY); return true; }
  if(k == "regen_hp" || k == "regenerate_hp")       { out = int32_t(NpcAttribute::REGENERATE_HP); return true; }
  if(k == "regen_mana" || k == "regenerate_mana")   { out = int32_t(NpcAttribute::REGENERATE_MANA); return true; }
  return false;
  }

bool parseUseEffectObj(const rapidjson::Value& obj, ItemUseEffectDef& out,
                       std::string_view fullPath, std::string& error) {
  if(!obj.IsObject()) {
    error = "use_effect in '" + std::string(fullPath) + "' must be an object";
    return false;
    }
  out.type        = strOf(obj, "type");
  out.stat        = strOf(obj, "stat");
  out.refillStat  = strOf(obj, "refill_stat");
  out.statusId    = strOf(obj, "status_id");
  out.tag         = strOf(obj, "tag");
  out.script      = strOf(obj, "script");
  out.hotkeyGroup = strOf(obj, "hotkey_group");
  if(auto it = obj.FindMember("amount"); it != obj.MemberEnd() && !expectInt32(it->value, out.amount, fullPath, error))
    return false;
  if(auto it = obj.FindMember("hotkey_priority"); it != obj.MemberEnd() && !expectInt32(it->value, out.hotkeyPriority, fullPath, error))
    return false;
  return true;
  }

bool patchUseEffectSub(ItemUseEffectDef& ue, const std::vector<PathSeg>& s, size_t idx, std::string_view,
                       const rapidjson::Value& v, std::string_view fp, std::string& err) {
  if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid use_effects path"; return false; }
  const std::string& fk = s[idx].key;
  if(fk == "type")            return expectString(v, ue.type, fp, err);
  if(fk == "stat")            return expectString(v, ue.stat, fp, err);
  if(fk == "amount")          return expectInt32(v, ue.amount, fp, err);
  if(fk == "refill_stat")     return expectString(v, ue.refillStat, fp, err);
  if(fk == "status_id")       return expectString(v, ue.statusId, fp, err);
  if(fk == "tag")             return expectString(v, ue.tag, fp, err);
  if(fk == "script")          return expectString(v, ue.script, fp, err);
  if(fk == "hotkey_group")    return expectString(v, ue.hotkeyGroup, fp, err);
  if(fk == "hotkey_priority") return expectInt32(v, ue.hotkeyPriority, fp, err);
  err = "Unsupported use_effect field '" + fk + "'";
  return false;
  }

bool parseEquipEffectObj(const rapidjson::Value& obj, ItemEquipEffectDef& out,
                         std::string_view fullPath, std::string& error) {
  if(!obj.IsObject()) {
    error = "equip_effect in '" + std::string(fullPath) + "' must be an object";
    return false;
    }
  out.type = strOf(obj, "type");
  out.stat = strOf(obj, "stat");
  if(out.stat.empty()) out.stat = strOf(obj, "protection");
  if(out.stat.empty()) out.stat = strOf(obj, "talent");
  if(auto it = obj.FindMember("amount"); it != obj.MemberEnd() && !expectInt32(it->value, out.amount, fullPath, error))
    return false;
  if(auto it = obj.FindMember("player_only"); it != obj.MemberEnd() && !expectBool(it->value, out.playerOnly, fullPath, error))
    return false;
  if(auto it = obj.FindMember("direct_write"); it != obj.MemberEnd() && !expectBool(it->value, out.directWrite, fullPath, error))
    return false;
  if(auto it = obj.FindMember("min_value"); it != obj.MemberEnd()) {
    if(it->value.IsNull()) out.minValue.reset();
    else { int32_t mv = 0; if(!expectInt32(it->value, mv, fullPath, error)) return false; out.minValue = mv; }
    } else if(auto it2 = obj.FindMember("minimum"); it2 != obj.MemberEnd()) {
    if(it2->value.IsNull()) out.minValue.reset();
    else { int32_t mv = 0; if(!expectInt32(it2->value, mv, fullPath, error)) return false; out.minValue = mv; }
    }
  out.flagName = strOf(obj, "flag_name");
  if(auto it = obj.FindMember("flag_value"); it != obj.MemberEnd() && !expectInt32(it->value, out.flagValue, fullPath, error))
    return false;
  return true;
  }

bool patchEquipEffectSub(ItemEquipEffectDef& ef, const std::vector<PathSeg>& s, size_t idx, std::string_view,
                         const rapidjson::Value& v, std::string_view fp, std::string& err) {
  if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid equip_effect path"; return false; }
  const std::string& fk = s[idx].key;
  if(fk == "type")         return expectString(v, ef.type, fp, err);
  if(fk == "stat" || fk == "protection" || fk == "talent") return expectString(v, ef.stat, fp, err);
  if(fk == "amount")       return expectInt32(v, ef.amount, fp, err);
  if(fk == "player_only")  return expectBool(v, ef.playerOnly, fp, err);
  if(fk == "direct_write") return expectBool(v, ef.directWrite, fp, err);
  if(fk == "min_value" || fk == "minimum") {
    if(v.IsNull()) { ef.minValue.reset(); return true; }
    int32_t mv = 0;
    if(!expectInt32(v, mv, fp, err)) return false;
    ef.minValue = mv;
    return true;
    }
  if(fk == "flag_name")    return expectString(v, ef.flagName, fp, err);
  if(fk == "flag_value")   return expectInt32(v, ef.flagValue, fp, err);
  err = "Unsupported equip_effect field '" + fk + "'";
  return false;
  }

bool parseArmorSetObj(const rapidjson::Value& obj, ItemSetDef& out,
                      std::string_view fullPath, std::string& error) {
  if(!obj.IsObject()) {
    error = "armor_set/item_set in '" + std::string(fullPath) + "' must be an object";
    return false;
    }
  out.role             = strOf(obj, "role");
  out.setId            = strOf(obj, "set_id");
  out.armorFlag        = strOf(obj, "armor_flag");
  out.beltFlag         = strOf(obj, "belt_flag");
  out.pieceRole        = strOf(obj, "piece_role");
  out.pieceFlag        = strOf(obj, "piece_flag");
  out.amuletFlag       = strOf(obj, "amulet_flag");
  out.ring1Flag        = strOf(obj, "ring1_flag");
  out.ring2Flag        = strOf(obj, "ring2_flag");
  out.onceEffectFlag   = strOf(obj, "once_effect_flag");
  out.vfx              = strOf(obj, "vfx");
  out.sfx              = strOf(obj, "sfx");
  out.valueSymbol      = strOf(obj, "value_symbol");
  out.oldValueSymbol   = strOf(obj, "old_value_symbol");
  out.newValueSymbol   = strOf(obj, "new_value_symbol");
  out.bonusStat        = strOf(obj, "bonus_stat");
  if(auto it = obj.FindMember("apply_base_before_player_check"); it != obj.MemberEnd() && !expectBool(it->value, out.applyBaseBeforePlayerCheck, fullPath, error))
    return false;
  if(auto it = obj.FindMember("equip_bonus"); it != obj.MemberEnd()) {
    if(it->value.IsInt()) out.equipBonus = it->value.GetInt();
    else if(it->value.IsString()) out.equipBonusSymbol.assign(it->value.GetString(), it->value.GetStringLength());
    else { error = "armor_set.equip_bonus must be int32 or string"; return false; }
    }
  if(auto it = obj.FindMember("unequip_bonus"); it != obj.MemberEnd()) {
    if(it->value.IsInt()) out.unequipBonus = it->value.GetInt();
    else if(it->value.IsString()) out.unequipBonusSymbol.assign(it->value.GetString(), it->value.GetStringLength());
    else { error = "armor_set.unequip_bonus must be int32 or string"; return false; }
    }
  if(auto it = obj.FindMember("equip_bonus_symbol"); it != obj.MemberEnd() && !expectString(it->value, out.equipBonusSymbol, fullPath, error)) return false;
  if(auto it = obj.FindMember("unequip_bonus_symbol"); it != obj.MemberEnd() && !expectString(it->value, out.unequipBonusSymbol, fullPath, error)) return false;
  if(auto it = obj.FindMember("ring_solo_bonus"); it != obj.MemberEnd() && !expectInt32(it->value, out.ringSoloBonus, fullPath, error)) return false;
  if(auto it = obj.FindMember("ring_double_bonus"); it != obj.MemberEnd() && !expectInt32(it->value, out.ringDoubleBonus, fullPath, error)) return false;
  if(auto it = obj.FindMember("amulet_solo_bonus"); it != obj.MemberEnd() && !expectInt32(it->value, out.amuletSoloBonus, fullPath, error)) return false;
  if(auto it = obj.FindMember("amulet_single_bonus"); it != obj.MemberEnd() && !expectInt32(it->value, out.amuletSingleBonus, fullPath, error)) return false;
  if(auto it = obj.FindMember("amulet_set_bonus"); it != obj.MemberEnd() && !expectInt32(it->value, out.amuletSetBonus, fullPath, error)) return false;
  if(auto it = obj.FindMember("requires_items"); it != obj.MemberEnd()) {
    if(!it->value.IsArray()) { error = "armor_set.requires_items must be array"; return false; }
    for(const auto& el : it->value.GetArray()) {
      if(!el.IsString()) { error = "armor_set.requires_items elements must be string"; return false; }
      out.requiresItems.emplace_back(el.GetString(), el.GetStringLength());
      }
    }
  auto readEffArr = [&](const char* key, std::vector<ItemEquipEffectDef>& dst) -> bool {
    if(auto it = obj.FindMember(key); it != obj.MemberEnd()) {
      if(!it->value.IsArray()) { error = std::string("armor_set.") + key + " must be array"; return false; }
      for(const auto& el : it->value.GetArray()) {
        ItemEquipEffectDef ef;
        if(!parseEquipEffectObj(el, ef, fullPath, error)) return false;
        dst.push_back(std::move(ef));
        }
      }
    return true;
    };
  return readEffArr("base_effects", out.baseEffects) && readEffArr("bonus_effects", out.bonusEffects);
  }

bool parseDocCallObj(const rapidjson::Value& obj, ItemDocumentCallDef& call,
                     std::string_view fullPath, std::string& error) {
  if(!obj.IsObject()) { error = "document call in '" + std::string(fullPath) + "' must be object"; return false; }
  call.function = strOf(obj, "function");
  auto argsIt = obj.FindMember("args");
  if(argsIt == obj.MemberEnd()) argsIt = obj.FindMember("arguments");
  if(argsIt != obj.MemberEnd()) {
    if(!argsIt->value.IsArray()) { error = "document call 'args' must be array"; return false; }
    for(const auto& a : argsIt->value.GetArray()) {
      if(a.IsInt()) call.args.emplace_back(a.GetInt());
      else if(a.IsString()) call.args.emplace_back(std::string(a.GetString(), a.GetStringLength()));
      else { error = "document call arg must be int32 or string"; return false; }
      }
    }
  return true;
  }

bool parseDocumentObj(const rapidjson::Value& obj, ItemDocumentDef& out,
                      std::string_view fullPath, std::string& error) {
  if(!obj.IsObject()) { error = "document in '" + std::string(fullPath) + "' must be object"; return false; }
  if(auto it = obj.FindMember("is_map"); it != obj.MemberEnd() && !expectBool(it->value, out.isMap, fullPath, error)) return false;
  else if(auto it2 = obj.FindMember("map"); it2 != obj.MemberEnd() && !expectBool(it2->value, out.isMap, fullPath, error)) return false;
  out.handleSymbol = strOf(obj, "handle_symbol");
  if(out.handleSymbol.empty()) out.handleSymbol = strOf(obj, "handle");
  if(auto it = obj.FindMember("calls"); it != obj.MemberEnd()) {
    if(!it->value.IsArray()) { error = "document.calls must be array"; return false; }
    for(const auto& cVal : it->value.GetArray()) {
      ItemDocumentCallDef call;
      if(!parseDocCallObj(cVal, call, fullPath, error)) return false;
      out.calls.push_back(std::move(call));
      }
    }
  return true;
  }

bool parseMapPresetObj(const rapidjson::Value& obj, ItemMapPresetDef& out,
                       std::string_view fullPath, std::string& error) {
  if(!obj.IsObject()) { error = "map_preset in '" + std::string(fullPath) + "' must be object"; return false; }
  out.levelName = strOf(obj, "level_name");
  out.worldId   = strOf(obj, "world_id");
  if(auto it = obj.FindMember("player_var"); it != obj.MemberEnd() && !expectString(it->value, out.playerVar, fullPath, error))
    return false;
  if(auto it = obj.FindMember("priority"); it != obj.MemberEnd() && !expectInt32(it->value, out.priority, fullPath, error))
    return false;
  return true;
  }

// --- Spell & Status Helpers ---

std::string_view damageBitName(uint32_t bitIdx) noexcept {
  switch(bitIdx) {
    case 0: return "barrier";
    case 1: return "blunt";
    case 2: return "edge";
    case 3: return "fire";
    case 4: return "fly";
    case 5: return "magic";
    case 6: return "point";
    case 7: return "fall";
    default: return {};
    }
  }

void syncSpellDamageTypeFromMask(SpellDef& sp, uint32_t mask, bool explicitZero) {
  sp.damageTypeMask = mask;
  sp.hasExplicitDamageTypeMask = true;
  sp.damageTypes.clear();
  for(uint32_t i = 0; i < 8; ++i) {
    if((mask & (1u << i)) != 0)
      sp.damageTypes.emplace_back(damageBitName(i));
    }
  if(!sp.damageTypes.empty())
    sp.damageType = sp.damageTypes.front();
  else if(explicitZero)
    sp.damageType = "none";
  }

bool patchSpellDamageTypeVal(SpellDef& sp, std::string_view op, const rapidjson::Value& val,
                             std::string_view fullPath, std::string& error) {
  if(op == "array_add" || op == "array_remove") {
    std::string raw;
    if(!expectString(val, raw, fullPath, error))
      return false;
    const uint32_t bit = SpellDef::damageBitForName(raw);
    if(bit == 0) {
      error = "Unknown damage_type token '" + raw + "'";
      return false;
      }
    uint32_t cur = sp.effectiveDamageTypeMask();
    if(op == "array_add")
      cur |= bit;
    else
      cur &= ~bit;
    syncSpellDamageTypeFromMask(sp, cur, cur == 0);
    return true;
    }
  if(val.IsString()) {
    std::string s = lowerAscii(std::string_view(val.GetString(), val.GetStringLength()));
    if(s.rfind("dam_", 0) == 0) s.erase(0, 4);
    sp.damageType = s;
    sp.damageTypes.clear();
    if(!s.empty() && s != "none") sp.damageTypes.push_back(s);
    sp.damageTypeMask = SpellDef::damageBitForName(s);
    sp.hasExplicitDamageTypeMask = true;
    return true;
    }
  if(val.IsUint()) {
    syncSpellDamageTypeFromMask(sp, val.GetUint(), val.GetUint() == 0);
    return true;
    }
  if(val.IsArray()) {
    uint32_t mask = 0;
    std::vector<std::string> names;
    for(const auto& el : val.GetArray()) {
      if(el.IsString()) {
        std::string s = lowerAscii(std::string_view(el.GetString(), el.GetStringLength()));
        if(s.rfind("dam_", 0) == 0) s.erase(0, 4);
        mask |= SpellDef::damageBitForName(s);
        if(!s.empty() && s != "none") names.push_back(std::move(s));
        } else if(el.IsUint()) {
        mask |= el.GetUint();
        } else {
        error = "Patch field '" + std::string(fullPath) + "' array elements must be string or uint";
        return false;
        }
      }
    sp.damageTypeMask = mask;
    sp.hasExplicitDamageTypeMask = true;
    sp.damageTypes = std::move(names);
    if(sp.damageTypes.empty() && mask != 0)
      syncSpellDamageTypeFromMask(sp, mask, false);
    else
      sp.damageType = sp.damageTypes.empty() ? std::string("none") : sp.damageTypes.front();
    return true;
    }
  error = "Patch field '" + std::string(fullPath) + "' must be string, string array, or uint bitmask";
  return false;
  }

bool patchSpellCollisionPath(SpellCollisionDef& c, const std::vector<PathSeg>& segs, size_t idx,
                             std::string_view op, const rapidjson::Value& val,
                             std::string_view fullPath, std::string& error) {
  if(idx == segs.size()) {
    if(!val.IsObject()) { error = "Patch 'collision' must be an object"; return false; }
    SpellCollisionDef next{};
    for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
      const std::string mk(m->name.GetString(), m->name.GetStringLength());
      const std::vector<PathSeg> sub{PathSeg{mk, std::nullopt}};
      if(!patchSpellCollisionPath(next, sub, 0, "set", m->value, std::string(fullPath) + "." + mk, error))
        return false;
      }
    c = std::move(next);
    return true;
    }
  if(segs[idx].index.has_value()) {
    error = "Invalid collision patch path '" + std::string(fullPath) + "'";
    return false;
    }
  const std::string& fk = segs[idx].key;
  if(fk == "exclude_guilds")          return patchUint32Vector(c.excludeGuilds, segs, idx + 1, op, val, fullPath, error);
  if(fk == "caster_exception_guilds") return patchUint32Vector(c.casterExceptionGuilds, segs, idx + 1, op, val, fullPath, error);
  if(fk == "exclude_monster_ids")     return patchStringVector(c.excludeMonsterIds, segs, idx + 1, op, val, fullPath, error);
  if(idx + 1 != segs.size()) {
    error = "Invalid collision patch path '" + std::string(fullPath) + "'";
    return false;
    }
  if(fk == "mode")                      return expectString(val, c.mode, fullPath, error);
  if(fk == "base_mask")                 return expectUint32(val, c.baseMask, fullPath, error);
  if(fk == "dont_kill")                 return expectBool(val, c.dontKill, fullPath, error);
  if(fk == "elemental_modifier")        return expectString(val, c.elementalModifier, fullPath, error);
  if(fk == "max_target_hp_max") {
    if(val.IsNull()) { c.maxTargetHpMax.reset(); return true; }
    int32_t v = 0; if(!expectInt32(val, v, fullPath, error)) return false; c.maxTargetHpMax = v; return true;
    }
  if(fk == "max_target_hp_max_symbol")  return expectString(val, c.maxTargetHpMaxSymbol, fullPath, error);
  if(fk == "max_distance_cm") {
    if(val.IsNull()) { c.maxDistanceCm.reset(); return true; }
    float v = 0.f; if(!expectFloat(val, v, fullPath, error)) return false; c.maxDistanceCm = v; return true;
    }
  if(fk == "skip_gate_guards")          return expectBool(val, c.skipGateGuards, fullPath, error);
  if(fk == "wet_or_down_only" || fk == "reject_wet_or_down")
    return expectBool(val, c.wetOrDownOnly, fullPath, error);
  if(fk == "lightning_wet_probe")       return expectBool(val, c.lightningWetProbe, fullPath, error);
  if(fk == "allow_dead")                return expectBool(val, c.allowDead, fullPath, error);
  if(fk == "allow_unconscious")         return expectBool(val, c.allowUnconscious, fullPath, error);
  if(fk == "exclude_caster")            return expectBool(val, c.excludeCaster, fullPath, error);
  if(fk == "require_evil")              return expectBool(val, c.requireEvil, fullPath, error);
  if(fk == "require_undead")            return expectBool(val, c.requireUndead, fullPath, error);
  if(fk == "exclude_undead")            return expectBool(val, c.excludeUndead, fullPath, error);
  if(fk == "exclude_evil")              return expectBool(val, c.excludeEvil, fullPath, error);
  if(fk == "exclude_immortal")          return expectBool(val, c.excludeImmortal, fullPath, error);
  if(fk == "exclude_non_human")         return expectBool(val, c.excludeNonHuman, fullPath, error);
  if(fk == "sturdy_applies_damage_only") return expectBool(val, c.sturdyAppliesDamageOnly, fullPath, error);
  if(fk == "sturdy_rejects")            return expectBool(val, c.sturdyRejects, fullPath, error);
  if(fk == "undead_half_damage")        return expectBool(val, c.undeadHalfDamage, fullPath, error);
  if(fk == "dragon_half_damage")        return expectBool(val, c.dragonHalfDamage, fullPath, error);
  if(fk == "troll_half_damage")         return expectBool(val, c.trollHalfDamage, fullPath, error);
  if(fk == "non_hero_half_damage")      return expectBool(val, c.nonHeroHalfDamage, fullPath, error);
  if(fk == "over_hp_max_half_damage")   return expectBool(val, c.overHpMaxHalfDamage, fullPath, error);
  if(fk == "gate_guard_damage_only")    return expectBool(val, c.gateGuardDamageOnly, fullPath, error);
  if(fk == "non_human_damage_only")     return expectBool(val, c.nonHumanDamageOnly, fullPath, error);
  if(fk == "fire_double_damage")        return expectBool(val, c.fireDoubleDamage, fullPath, error);
  if(fk == "down_only_reject")          return expectBool(val, c.downOnlyReject, fullPath, error);
  error = "Unsupported spell collision patch field '" + std::string(fullPath) + "'";
  return false;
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

bool patchTagMaskVal(const rapidjson::Value& val, std::string_view op, uint32_t& out,
                     std::string_view field, std::string& error) {
  if(op == "array_add" || op == "array_remove") {
    uint32_t delta = 0u;
    if(val.IsUint())
      delta = val.GetUint();
    else if(val.IsString())
      delta = parseStatusTag(std::string_view(val.GetString(), val.GetStringLength()));
    else {
      error = "Tag '" + std::string(op) + "' on '" + std::string(field) + "' requires string or uint";
      return false;
      }
    if(op == "array_add") out |= delta;
    else out &= ~delta;
    return true;
    }
  if(val.IsUint()) { out = val.GetUint(); return true; }
  if(val.IsString()) { out = parseStatusTag(std::string_view(val.GetString(), val.GetStringLength())); return true; }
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

} // namespace

namespace detail {

bool applyItemEffectField(ItemArchetype& item, std::string_view fieldPath, std::string_view op,
                          const void* jsonValPtr, std::string& error) {
  if(jsonValPtr == nullptr) {
    error = "Missing patch value";
    return false;
    }
  const auto& val = *static_cast<const rapidjson::Value*>(jsonValPtr);
  std::vector<PathSeg> segs;
  if(!parsePatchPath(fieldPath, segs, error))
    return false;
  const std::string& k = segs[0].key;

  // Remaining ItemRecord scalar & full-array fields
  if(segs.size() == 1) {
    if(k == "flags") {
      uint32_t f = 0;
      if(!parseItemFlagMask(val, f, fieldPath, error)) return false;
      item.record.flags = ItemFlag(f);
      return true;
      }
    if(k == "magic")      return expectInt32(val, item.record.magic, fieldPath, error);
    if(k == "on_equip")   return expectInt32(val, item.record.on_equip, fieldPath, error);
    if(k == "on_unequip") return expectInt32(val, item.record.on_unequip, fieldPath, error);
    if(k == "owner")      return expectInt32(val, item.record.owner, fieldPath, error);
    if(k == "on_use_script")     return expectString(val, item.effects.onUseScript, fieldPath, error);
    if(k == "on_equip_script")   return expectString(val, item.effects.onEquipScript, fieldPath, error);
    if(k == "on_unequip_script") return expectString(val, item.effects.onUnequipScript, fieldPath, error);
    if(k == "hotkey_group")      return expectString(val, item.effects.hotkeyGroup, fieldPath, error);
    if(k == "hotkey_priority")   return expectInt32(val, item.effects.hotkeyPriority, fieldPath, error);
    if(k == "on_state") {
      if(!val.IsArray()) { error = "Patch 'on_state' must be int32 array"; return false; }
      const auto arr = val.GetArray();
      if(arr.Size() > ItemRecord::state_count) { error = "Patch 'on_state' exceeds max length 4"; return false; }
      std::fill(std::begin(item.record.on_state), std::end(item.record.on_state), 0);
      for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
        if(!expectInt32(arr[i], item.record.on_state[i], fieldPath, error)) return false;
        }
      return true;
      }
    if(k == "text") {
      if(!val.IsArray()) { error = "Patch 'text' must be string array"; return false; }
      const auto arr = val.GetArray();
      if(arr.Size() > ItemRecord::text_count) { error = "Patch 'text' exceeds max length 6"; return false; }
      for(auto& t : item.record.text) t.clear();
      for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
        if(!expectString(arr[i], item.record.text[i], fieldPath, error)) return false;
        }
      return true;
      }
    if(k == "count") {
      if(!val.IsArray()) { error = "Patch 'count' must be int32 array"; return false; }
      const auto arr = val.GetArray();
      if(arr.Size() > ItemRecord::text_count) { error = "Patch 'count' exceeds max length 6"; return false; }
      std::fill(std::begin(item.record.count), std::end(item.record.count), 0);
      for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
        if(!expectInt32(arr[i], item.record.count[i], fieldPath, error)) return false;
        }
      return true;
      }
    auto patchFixed3 = [&](int32_t (&dst)[ItemRecord::condition_count], bool allowAttrNames) -> bool {
      if(!val.IsArray()) { error = "Patch '" + k + "' must be array"; return false; }
      const auto arr = val.GetArray();
      if(arr.Size() > ItemRecord::condition_count) { error = "Patch '" + k + "' exceeds max length 3"; return false; }
      std::fill(std::begin(dst), std::end(dst), 0);
      for(rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
        if(allowAttrNames) {
          if(!parseAttrCode(arr[i], dst[i])) { error = "Invalid attribute in '" + k + "'"; return false; }
          } else {
          if(!expectInt32(arr[i], dst[i], fieldPath, error)) return false;
          }
        }
      return true;
      };
    if(k == "cond_atr")     return patchFixed3(item.record.cond_atr, true);
    if(k == "cond_value")   return patchFixed3(item.record.cond_value, false);
    if(k == "change_atr")   return patchFixed3(item.record.change_atr, true);
    if(k == "change_value") return patchFixed3(item.record.change_value, false);
    }

  if(k == "on_state" && segs.size() == 2 && segs[1].index.has_value() && *segs[1].index < ItemRecord::state_count)
    return expectInt32(val, item.record.on_state[*segs[1].index], fieldPath, error);
  if(k == "text" && segs.size() == 2 && !segs[1].index.has_value()) {
    const std::string& tk = segs[1].key;
    if(tk.size() == 1 && tk[0] >= '0' && tk[0] < char('0' + ItemRecord::text_count))
      return expectString(val, item.record.text[size_t(tk[0] - '0')], fieldPath, error);
    }

  if(k == "use_effects") {
    return patchStructVector(
      item.effects.useEffects, segs, 1, op, val, fieldPath, error,
      [](const rapidjson::Value& obj, ItemUseEffectDef& ue, std::string_view fp, std::string& err) {
        return parseUseEffectObj(obj, ue, fp, err);
        },
      [](const ItemUseEffectDef& ue) {
        if(!ue.statusId.empty()) return ue.statusId;
        if(!ue.stat.empty()) return ue.stat;
        return ue.type;
        },
      patchUseEffectSub);
    }

  auto patchEquipList = [&](std::vector<ItemEquipEffectDef>& list) {
    return patchStructVector(
      list, segs, 1, op, val, fieldPath, error,
      [](const rapidjson::Value& obj, ItemEquipEffectDef& ef, std::string_view fp, std::string& err) {
        return parseEquipEffectObj(obj, ef, fp, err);
        },
      [](const ItemEquipEffectDef& ef) {
        if(!ef.stat.empty()) return ef.stat;
        if(!ef.flagName.empty()) return ef.flagName;
        return ef.type;
        },
      patchEquipEffectSub);
    };
  if(k == "equip_effects")   return patchEquipList(item.effects.equipEffects);
  if(k == "unequip_effects") return patchEquipList(item.effects.unequipEffects);

  if(k == "armor_set" || k == "item_set") {
    if(segs.size() == 1) {
      if(val.IsNull()) { item.effects.armorSet.reset(); return true; }
      ItemSetDef next{};
      if(!parseArmorSetObj(val, next, fieldPath, error)) return false;
      item.effects.armorSet = std::move(next);
      return true;
      }
    if(!item.effects.armorSet.has_value())
      item.effects.armorSet = ItemSetDef{};
    ItemSetDef& s = *item.effects.armorSet;
    if(segs[1].index.has_value()) { error = "Invalid armor_set path '" + std::string(fieldPath) + "'"; return false; }
    const std::string& fk = segs[1].key;
    if(fk == "requires_items")
      return patchStringVector(s.requiresItems, segs, 2, op, val, fieldPath, error);
    if(fk == "base_effects") {
      return patchStructVector(
        s.baseEffects, segs, 2, op, val, fieldPath, error,
        [](const rapidjson::Value& obj, ItemEquipEffectDef& ef, std::string_view fp, std::string& err) {
          return parseEquipEffectObj(obj, ef, fp, err);
          },
        [](const ItemEquipEffectDef& ef) { return !ef.stat.empty() ? ef.stat : ef.type; },
        patchEquipEffectSub);
      }
    if(fk == "bonus_effects") {
      return patchStructVector(
        s.bonusEffects, segs, 2, op, val, fieldPath, error,
        [](const rapidjson::Value& obj, ItemEquipEffectDef& ef, std::string_view fp, std::string& err) {
          return parseEquipEffectObj(obj, ef, fp, err);
          },
        [](const ItemEquipEffectDef& ef) { return !ef.stat.empty() ? ef.stat : ef.type; },
        patchEquipEffectSub);
      }
    if(segs.size() == 2) {
      if(fk == "role")             return expectString(val, s.role, fieldPath, error);
      if(fk == "set_id")           return expectString(val, s.setId, fieldPath, error);
      if(fk == "armor_flag")       return expectString(val, s.armorFlag, fieldPath, error);
      if(fk == "belt_flag")        return expectString(val, s.beltFlag, fieldPath, error);
      if(fk == "apply_base_before_player_check") return expectBool(val, s.applyBaseBeforePlayerCheck, fieldPath, error);
      if(fk == "equip_bonus") {
        if(val.IsInt()) { s.equipBonus = val.GetInt(); return true; }
        if(val.IsString()) { s.equipBonusSymbol.assign(val.GetString(), val.GetStringLength()); return true; }
        error = "armor_set.equip_bonus must be int32 or string"; return false;
        }
      if(fk == "unequip_bonus") {
        if(val.IsInt()) { s.unequipBonus = val.GetInt(); return true; }
        if(val.IsString()) { s.unequipBonusSymbol.assign(val.GetString(), val.GetStringLength()); return true; }
        error = "armor_set.unequip_bonus must be int32 or string"; return false;
        }
      if(fk == "equip_bonus_symbol")   return expectString(val, s.equipBonusSymbol, fieldPath, error);
      if(fk == "unequip_bonus_symbol") return expectString(val, s.unequipBonusSymbol, fieldPath, error);
      if(fk == "piece_role")           return expectString(val, s.pieceRole, fieldPath, error);
      if(fk == "piece_flag")           return expectString(val, s.pieceFlag, fieldPath, error);
      if(fk == "amulet_flag")          return expectString(val, s.amuletFlag, fieldPath, error);
      if(fk == "ring1_flag")           return expectString(val, s.ring1Flag, fieldPath, error);
      if(fk == "ring2_flag")           return expectString(val, s.ring2Flag, fieldPath, error);
      if(fk == "once_effect_flag")     return expectString(val, s.onceEffectFlag, fieldPath, error);
      if(fk == "vfx")                  return expectString(val, s.vfx, fieldPath, error);
      if(fk == "sfx")                  return expectString(val, s.sfx, fieldPath, error);
      if(fk == "value_symbol")         return expectString(val, s.valueSymbol, fieldPath, error);
      if(fk == "old_value_symbol")     return expectString(val, s.oldValueSymbol, fieldPath, error);
      if(fk == "new_value_symbol")     return expectString(val, s.newValueSymbol, fieldPath, error);
      if(fk == "bonus_stat")           return expectString(val, s.bonusStat, fieldPath, error);
      if(fk == "ring_solo_bonus")      return expectInt32(val, s.ringSoloBonus, fieldPath, error);
      if(fk == "ring_double_bonus")    return expectInt32(val, s.ringDoubleBonus, fieldPath, error);
      if(fk == "amulet_solo_bonus")    return expectInt32(val, s.amuletSoloBonus, fieldPath, error);
      if(fk == "amulet_single_bonus")  return expectInt32(val, s.amuletSingleBonus, fieldPath, error);
      if(fk == "amulet_set_bonus")     return expectInt32(val, s.amuletSetBonus, fieldPath, error);
      }
    }

  if(k == "document") {
    if(segs.size() == 1) {
      if(val.IsNull()) { item.effects.document.reset(); return true; }
      ItemDocumentDef next{};
      if(!parseDocumentObj(val, next, fieldPath, error)) return false;
      item.effects.document = std::move(next);
      return true;
      }
    if(!item.effects.document.has_value())
      item.effects.document = ItemDocumentDef{};
    ItemDocumentDef& d = *item.effects.document;
    if(segs[1].index.has_value()) { error = "Invalid document path '" + std::string(fieldPath) + "'"; return false; }
    const std::string& fk = segs[1].key;
    if(segs.size() == 2 && (fk == "is_map" || fk == "map"))
      return expectBool(val, d.isMap, fieldPath, error);
    if(segs.size() == 2 && (fk == "handle_symbol" || fk == "handle"))
      return expectString(val, d.handleSymbol, fieldPath, error);
    if(fk == "calls") {
      return patchStructVector(
        d.calls, segs, 2, op, val, fieldPath, error,
        parseDocCallObj,
        [](const ItemDocumentCallDef& c) { return c.function; },
        [](ItemDocumentCallDef& c, const std::vector<PathSeg>& s, size_t idx, std::string_view,
           const rapidjson::Value& v, std::string_view fp, std::string& err) {
          if(idx + 1 != s.size() || s[idx].index.has_value()) { err = "Invalid document call path"; return false; }
          const std::string& ck = s[idx].key;
          if(ck == "function") return expectString(v, c.function, fp, err);
          if(ck == "args" || ck == "arguments") {
            if(!v.IsArray()) { err = "document call 'args' must be array"; return false; }
            std::vector<ItemDocumentArg> next;
            for(const auto& a : v.GetArray()) {
              if(a.IsInt()) next.emplace_back(a.GetInt());
              else if(a.IsString()) next.emplace_back(std::string(a.GetString(), a.GetStringLength()));
              else { err = "document call arg must be int32 or string"; return false; }
              }
            c.args = std::move(next);
            return true;
            }
          err = "Unsupported document call field '" + ck + "'";
          return false;
          });
      }
    }

  if(k == "map_preset") {
    if(segs.size() == 1) {
      if(val.IsNull()) { item.effects.mapPreset.reset(); return true; }
      ItemMapPresetDef next{};
      if(!parseMapPresetObj(val, next, fieldPath, error)) return false;
      item.effects.mapPreset = std::move(next);
      return true;
      }
    if(!item.effects.mapPreset.has_value())
      item.effects.mapPreset = ItemMapPresetDef{};
    ItemMapPresetDef& mp = *item.effects.mapPreset;
    if(segs.size() == 2 && !segs[1].index.has_value()) {
      const std::string& fk = segs[1].key;
      if(fk == "level_name") return expectString(val, mp.levelName, fieldPath, error);
      if(fk == "world_id")   return expectString(val, mp.worldId, fieldPath, error);
      if(fk == "player_var") return expectString(val, mp.playerVar, fieldPath, error);
      if(fk == "priority")   return expectInt32(val, mp.priority, fieldPath, error);
      }
    }

  error = "Unsupported item patch field '" + std::string(fieldPath) + "'";
  return false;
  }

bool applySpellField(SpellDef& sp, std::string_view fieldPath, std::string_view op,
                     const void* jsonValPtr, std::string& error) {
  if(jsonValPtr == nullptr) {
    error = "Missing patch value";
    return false;
    }
  const auto& val = *static_cast<const rapidjson::Value*>(jsonValPtr);
  std::vector<PathSeg> segs;
  if(!parsePatchPath(fieldPath, segs, error))
    return false;
  const std::string& k = segs[0].key;

  if(segs.size() == 1 && !segs[0].index.has_value()) {
    if(k == "name")              return expectString(val, sp.name, fieldPath, error);
    if(k == "description")       return expectString(val, sp.description, fieldPath, error);
    if(k == "cost_mana")         return expectInt32(val, sp.costMana, fieldPath, error);
    if(k == "cost_stamina")      return expectInt32(val, sp.costStamina, fieldPath, error);
    if(k == "cooldown_ms")       return expectUint32(val, sp.cooldownMs, fieldPath, error);
    if(k == "target_mode")       return expectString(val, sp.targetMode, fieldPath, error);
    if(k == "projectile_speed")  return expectFloat(val, sp.projectileSpeed, fieldPath, error);
    if(k == "range")             return expectFloat(val, sp.range, fieldPath, error);
    if(k == "damage")            return expectInt32(val, sp.damage, fieldPath, error);
    if(k == "damage_type")       return patchSpellDamageTypeVal(sp, op, val, fieldPath, error);
    if(k == "vfx")               return expectString(val, sp.vfx, fieldPath, error);
    if(k == "sfx")               return expectString(val, sp.sfx, fieldPath, error);
    if(k == "on_cast_hook")      return expectString(val, sp.onCastHook, fieldPath, error);
    if(k == "apply_status")      return expectString(val, sp.applyStatus, fieldPath, error);
    if(k == "disabled")          return expectBool(val, sp.disabled, fieldPath, error);
    if(k == "spell_type") {
      if(val.IsString()) {
        sp.spellType = lowerAscii(std::string_view(val.GetString(), val.GetStringLength()));
        return true;
        }
      if(val.IsInt()) {
        const int32_t st = val.GetInt();
        sp.spellType = (st == 0) ? "good" : (st == 1 ? "neutral" : "bad");
        return true;
        }
      error = "Patch field 'spell_type' must be string or int32";
      return false;
      }
    if(k == "target_collect_algo")  return expectInt32(val, sp.targetCollectAlgo, fieldPath, error);
    if(k == "target_collect_type")  return expectInt32(val, sp.targetCollectType, fieldPath, error);
    if(k == "target_collect_azi")   return expectInt32(val, sp.targetCollectAzi, fieldPath, error);
    if(k == "target_collect_elev")  return expectInt32(val, sp.targetCollectElev, fieldPath, error);
    if(k == "time_per_mana")        return expectFloat(val, sp.timePerMana, fieldPath, error);
    if(k == "is_multi_effect")      return expectBoolOrInt(val, sp.isMultiEffect, fieldPath, error);
    if(k == "can_turn_during_invest") return expectBoolOrInt(val, sp.canTurnDuringInvest, fieldPath, error);
    if(k == "can_change_target_during_invest") return expectBoolOrInt(val, sp.canChangeTargetDuringInvest, fieldPath, error);
    if(k == "payment_mode")         return expectString(val, sp.paymentMode, fieldPath, error);
    if(k == "pre_cast_mode")        return expectString(val, sp.preCastMode, fieldPath, error);
    if(k == "is_charge")            return expectBool(val, sp.isCharge, fieldPath, error);
    if(k == "mana_per_level")       return expectInt32(val, sp.manaPerLevel, fieldPath, error);
    if(k == "scroll_mana_cost")     return expectInt32(val, sp.scrollManaCost, fieldPath, error);
    if(k == "cast_anim")            return expectString(val, sp.castAnim, fieldPath, error);
    if(k == "flags")                return expectUint32(val, sp.flags, fieldPath, error);
    if(k == "effect_kind")          return expectString(val, sp.effectKind, fieldPath, error);
    if(k == "heal_amount")          return expectInt32(val, sp.healAmount, fieldPath, error);
    if(k == "transform_npc")        return expectString(val, sp.transformNpc, fieldPath, error);
    if(k == "teleport_waypoint")    return expectString(val, sp.teleportWaypoint, fieldPath, error);
    if(k == "world_id")             return expectString(val, sp.worldId, fieldPath, error);
    if(k == "light_preset")         return expectString(val, sp.lightPreset, fieldPath, error);
    if(k == "victim_status")        return expectString(val, sp.victimStatus, fieldPath, error);
    if(k == "on_mana_script")       return expectString(val, sp.onManaScript, fieldPath, error);
    if(k == "on_execute_script")    return expectString(val, sp.onExecuteScript, fieldPath, error);
    }

  if(k == "summon") {
    if(segs.size() == 1) {
      if(val.IsNull()) { sp.summon.reset(); return true; }
      if(!val.IsObject()) { error = "Patch 'summon' must be an object"; return false; }
      SpellSummonDef sm{};
      sm.heroNpc        = strOf(val, "hero_npc");
      sm.npcNpc         = strOf(val, "npc_npc");
      if(auto it = val.FindMember("count"); it != val.MemberEnd() && !expectUint32(it->value, sm.count, fieldPath, error)) return false;
      if(auto it = val.FindMember("lifetime_ms"); it != val.MemberEnd() && !expectUint32(it->value, sm.lifetimeMs, fieldPath, error)) return false;
      if(auto it = val.FindMember("radius_cm"); it != val.MemberEnd() && !expectFloat(it->value, sm.radiusCm, fieldPath, error)) return false;
      if(auto it = val.FindMember("selection_order"); it != val.MemberEnd() && !expectString(it->value, sm.selectionOrder, fieldPath, error)) return false;
      sp.summon = std::move(sm);
      return true;
      }
    if(segs.size() == 2 && !segs[1].index.has_value()) {
      if(!sp.summon.has_value())
        sp.summon = SpellSummonDef{};
      SpellSummonDef& sm = *sp.summon;
      const std::string& fk = segs[1].key;
      if(fk == "hero_npc")        return expectString(val, sm.heroNpc, fieldPath, error);
      if(fk == "npc_npc")         return expectString(val, sm.npcNpc, fieldPath, error);
      if(fk == "count")           return expectUint32(val, sm.count, fieldPath, error);
      if(fk == "lifetime_ms")     return expectUint32(val, sm.lifetimeMs, fieldPath, error);
      if(fk == "radius_cm")       return expectFloat(val, sm.radiusCm, fieldPath, error);
      if(fk == "selection_order") return expectString(val, sm.selectionOrder, fieldPath, error);
      }
    }

  if(k == "collision")
    return patchSpellCollisionPath(sp.collision, segs, 1, op, val, fieldPath, error);

  error = "Unsupported spell patch field '" + std::string(fieldPath) + "'";
  return false;
  }

bool applyStatusField(StatusEffectDef& st, std::string_view fieldPath, std::string_view op,
                      const void* jsonValPtr, std::string& error) {
  if(jsonValPtr == nullptr) {
    error = "Missing patch value";
    return false;
    }
  const auto& val = *static_cast<const rapidjson::Value*>(jsonValPtr);
  std::vector<PathSeg> segs;
  if(!parsePatchPath(fieldPath, segs, error))
    return false;
  const std::string& k = segs[0].key;

  if(k == "immune_guilds")
    return patchUint32Vector(st.spec.immuneGuilds, segs, 1, op, val, fieldPath, error);

  if(segs.size() == 1 && !segs[0].index.has_value()) {
    if(k == "name")             return expectString(val, st.name, fieldPath, error);
    if(k == "description")      return expectString(val, st.description, fieldPath, error);
    if(k == "disabled")         return expectBool(val, st.disabled, fieldPath, error);
    if(k == "tags")             return patchTagMaskVal(val, op, st.spec.tags, fieldPath, error);
    if(k == "dispels_tags")     return patchTagMaskVal(val, op, st.spec.dispelsTags, fieldPath, error);
    if(k == "blocked_by_tags")  return patchTagMaskVal(val, op, st.spec.blockedByTags, fieldPath, error);
    if(k == "vfx")              return expectString(val, st.spec.vfx, fieldPath, error);
    if(k == "sfx")              return expectString(val, st.spec.sfx, fieldPath, error);
    if(k == "ai_state_hint")    return expectString(val, st.spec.aiStateHint, fieldPath, error);
    if(k == "control_flag")     return expectString(val, st.spec.controlFlag, fieldPath, error);
    if(k == "damage_type")      return expectString(val, st.spec.damageType, fieldPath, error);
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
      if(!expectUint32(val, ms, fieldPath, error)) return false;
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
    if(k == "magnitude") return expectFloat(val, st.spec.magnitude, fieldPath, error);
    }

  const std::string& mk = (k == "modifiers" && segs.size() == 2 && !segs[1].index.has_value())
      ? segs[1].key : (segs.size() == 1 ? k : std::string{});
  if(!mk.empty()) {
    if(mk == "damage_outgoing_scale") return expectFloat(val, st.spec.damageOutgoingScale, fieldPath, error);
    if(mk == "damage_incoming_scale") return expectFloat(val, st.spec.damageIncomingScale, fieldPath, error);
    if(mk == "move_speed_scale")      return expectFloat(val, st.spec.moveSpeedScale, fieldPath, error);
    if(mk == "stamina_regen_scale")   return expectFloat(val, st.spec.staminaRegenScale, fieldPath, error);
    if(mk == "armor_flat")            return expectInt32(val, st.spec.armorFlat, fieldPath, error);
    if(mk == "hp_tick_delta")         return expectInt32(val, st.spec.hpTickDelta, fieldPath, error);
    if(mk == "mana_tick_delta")       return expectInt32(val, st.spec.manaTickDelta, fieldPath, error);
    }

  error = "Unsupported status patch field '" + std::string(fieldPath) + "'";
  return false;
  }

} // namespace detail

} // namespace modkit
