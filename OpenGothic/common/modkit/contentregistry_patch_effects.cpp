#include "contentregistry.h"
#include "contentregistry_internal.h"
#include "game/rpgvocabulary.h"
#include "world/statuseffects.h"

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
using detail::expectBool;
using detail::expectFloat;
using detail::expectInt32;
using detail::expectString;
using detail::expectUint32;
using detail::parseAttrCode;
using detail::parseItemFlagMask;
using detail::parsePatchPath;
using detail::patchStringVector;
using detail::strOf;
using detail::syncSpellDamageTypeFromMask;

bool expectBoolOrInt(const rapidjson::Value& val, bool& out, std::string_view field, std::string& error) {
  if(val.IsBool()) { out = val.GetBool(); return true; }
  if(val.IsInt())  { out = (val.GetInt() != 0); return true; }
  error = "Patch field '" + std::string(field) + "' must be bool or int";
  return false;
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
bool patchEffectStructVector(std::vector<ElemT>& vec, const std::vector<PathSeg>& segs, size_t idx,
                             std::string_view op, const rapidjson::Value& val,
                             std::string_view fullPath, std::string& error,
                             ParseFn&& parseElem, KeyFn&& getKey, SubPathFn&& patchSubPath) {
  return detail::patchStructVector(
    vec, segs, idx, op, val, fullPath, error,
    std::forward<ParseFn>(parseElem), std::forward<KeyFn>(getKey), std::forward<SubPathFn>(patchSubPath),
    {"id", "type", "stat", "status_id", "script", "function", "flag_name"});
  }

// --- Item Effects Parsers & Patchers ---

bool parseStrictUseEffect(const rapidjson::Value& obj, ItemUseEffectDef& out,
                          std::string_view fullPath, std::string& error) {
  return detail::parseUseEffectObj(obj, out, true, fullPath, error);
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

bool parseStrictEquipEffect(const rapidjson::Value& obj, ItemEquipEffectDef& out,
                            std::string_view fullPath, std::string& error) {
  return detail::parseEquipEffectObj(obj, out, true, fullPath, error);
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

bool parseStrictArmorSet(const rapidjson::Value& obj, ItemSetDef& out,
                         std::string_view fullPath, std::string& error) {
  return detail::parseArmorSetObj(obj, out, true, fullPath, error);
  }

bool parseStrictDocCall(const rapidjson::Value& obj, ItemDocumentCallDef& call,
                        std::string_view fullPath, std::string& error) {
  return detail::parseDocCallObj(obj, call, true, fullPath, error);
  }

bool parseStrictDocument(const rapidjson::Value& obj, ItemDocumentDef& out,
                         std::string_view fullPath, std::string& error) {
  return detail::parseDocumentObj(obj, out, true, fullPath, error);
  }

bool parseStrictMapPreset(const rapidjson::Value& obj, ItemMapPresetDef& out,
                          std::string_view fullPath, std::string& error) {
  return detail::parseMapPresetObj(obj, out, true, fullPath, error);
  }

// --- Spell & Status Helpers ---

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
    std::string s = detail::toLowerAscii(std::string_view(val.GetString(), val.GetStringLength()));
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
        std::string s = detail::toLowerAscii(std::string_view(el.GetString(), el.GetStringLength()));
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
    return patchEffectStructVector(
      item.effects.useEffects, segs, 1, op, val, fieldPath, error,
      [](const rapidjson::Value& obj, ItemUseEffectDef& ue, std::string_view fp, std::string& err) {
        return parseStrictUseEffect(obj, ue, fp, err);
        },
      [](const ItemUseEffectDef& ue) {
        if(!ue.statusId.empty()) return ue.statusId;
        if(!ue.stat.empty()) return ue.stat;
        return ue.type;
        },
      patchUseEffectSub);
    }

  auto patchEquipList = [&](std::vector<ItemEquipEffectDef>& list) {
    return patchEffectStructVector(
      list, segs, 1, op, val, fieldPath, error,
      [](const rapidjson::Value& obj, ItemEquipEffectDef& ef, std::string_view fp, std::string& err) {
        return parseStrictEquipEffect(obj, ef, fp, err);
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
      if(!parseStrictArmorSet(val, next, fieldPath, error)) return false;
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
      return patchEffectStructVector(
        s.baseEffects, segs, 2, op, val, fieldPath, error,
        [](const rapidjson::Value& obj, ItemEquipEffectDef& ef, std::string_view fp, std::string& err) {
          return parseStrictEquipEffect(obj, ef, fp, err);
          },
        [](const ItemEquipEffectDef& ef) { return !ef.stat.empty() ? ef.stat : ef.type; },
        patchEquipEffectSub);
      }
    if(fk == "bonus_effects") {
      return patchEffectStructVector(
        s.bonusEffects, segs, 2, op, val, fieldPath, error,
        [](const rapidjson::Value& obj, ItemEquipEffectDef& ef, std::string_view fp, std::string& err) {
          return parseStrictEquipEffect(obj, ef, fp, err);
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
      if(!parseStrictDocument(val, next, fieldPath, error)) return false;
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
      return patchEffectStructVector(
        d.calls, segs, 2, op, val, fieldPath, error,
        parseStrictDocCall,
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
      if(!parseStrictMapPreset(val, next, fieldPath, error)) return false;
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
        sp.spellType = detail::toLowerAscii(std::string_view(val.GetString(), val.GetStringLength()));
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
        st.spec.stackPolicy = static_cast<uint8_t>(parseStatusStackPolicy(std::string_view(val.GetString(), val.GetStringLength())));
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
