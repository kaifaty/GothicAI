#include "contentregistry_internal.h"

#include "game/rpgvocabulary.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace modkit::detail {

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

std::string strOf(const rapidjson::Value& obj, const char* key, std::string_view fallback) {
  if(auto it = obj.FindMember(key); it != obj.MemberEnd() && it->value.IsString())
    return std::string(it->value.GetString(), it->value.GetStringLength());
  return std::string(fallback);
  }

std::string strOfAny(const rapidjson::Value& obj, const char* key1, const char* key2,
                     std::string_view fallback) {
  if(auto it = obj.FindMember(key1); it != obj.MemberEnd() && it->value.IsString())
    return std::string(it->value.GetString(), it->value.GetStringLength());
  return strOf(obj, key2, fallback);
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

bool readVec3(const rapidjson::Value& val, Vec3f& out, std::string_view field, std::string& error) {
  if(readVec3(val, out))
    return true;
  error = "Patch field '" + std::string(field) + "' must be [x,y,z] or {x,y,z}";
  return false;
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

bool patchStringVector(std::vector<std::string>& vec, const std::vector<PathSeg>& segs, size_t idx,
                       std::string_view op, const rapidjson::Value& val,
                       std::string_view fullPath, std::string& error,
                       bool matchAliases) {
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
      if(matchAliases) {
        const std::string alias = ContentRegistry::canonicalAliasId(target);
        vec.erase(std::remove_if(vec.begin(), vec.end(), [&](const std::string& elem) {
          if(elem == target)
            return true;
          if(!alias.empty() && elem == alias)
            return true;
          if(!target.empty() && !elem.empty()) {
            const std::string elemAlias = ContentRegistry::canonicalAliasId(elem);
            if(!elemAlias.empty() && elemAlias == target)
              return true;
            }
          return false;
          }), vec.end());
        } else {
        vec.erase(std::remove(vec.begin(), vec.end(), target), vec.end());
        }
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

bool parseAttrCode(const rapidjson::Value& v, int32_t& out) {
  if(v.IsInt()) {
    out = v.GetInt();
    return true;
    }
  if(!v.IsString())
    return false;
  const std::string k = toLowerAscii(std::string_view(v.GetString(), v.GetStringLength()));
  if(k == "hp" || k == "hitpoints")               { out = int32_t(NpcAttribute::HITPOINTS); return true; }
  if(k == "hp_max" || k == "hitpoints_max")       { out = int32_t(NpcAttribute::HITPOINTS_MAX); return true; }
  if(k == "mana")                                 { out = int32_t(NpcAttribute::MANA); return true; }
  if(k == "mana_max")                             { out = int32_t(NpcAttribute::MANA_MAX); return true; }
  if(k == "str" || k == "strength")               { out = int32_t(NpcAttribute::STRENGTH); return true; }
  if(k == "dex" || k == "dexterity")              { out = int32_t(NpcAttribute::DEXTERITY); return true; }
  if(k == "regen_hp" || k == "regenerate_hp")     { out = int32_t(NpcAttribute::REGENERATE_HP); return true; }
  if(k == "regen_mana" || k == "regenerate_mana") { out = int32_t(NpcAttribute::REGENERATE_MANA); return true; }
  return false;
  }

bool parseDamageIndex(std::string_view raw, uint32_t& outIdx) {
  const std::string k = toLowerAscii(raw);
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

namespace {

uint32_t itemFlagBitForName(std::string_view raw) {
  std::string k = toLowerAscii(raw);
  if(k.rfind("itm_", 0) == 0)
    k.erase(0, 4);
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
  }

} // namespace

bool parseItemFlagMask(const rapidjson::Value& val, uint32_t& out,
                       std::string_view fieldPath, std::string& error) {
  if(val.IsUint()) { out = val.GetUint(); return true; }
  if(val.IsInt() && val.GetInt() >= 0) { out = static_cast<uint32_t>(val.GetInt()); return true; }
  if(val.IsString()) { out = itemFlagBitForName(std::string_view(val.GetString(), val.GetStringLength())); return true; }
  if(val.IsArray()) {
    uint32_t mask = 0u;
    for(const auto& el : val.GetArray()) {
      if(el.IsString())
        mask |= itemFlagBitForName(std::string_view(el.GetString(), el.GetStringLength()));
      else if(el.IsUint())
        mask |= el.GetUint();
      else {
        error = "Patch field '" + std::string(fieldPath) + "' elements must be string or uint";
        return false;
        }
      }
    out = mask;
    return true;
    }
  error = "Patch field '" + std::string(fieldPath) + "' must be uint, string, or array";
  return false;
  }

uint32_t parseItemFlagMask(const rapidjson::Value& val, bool& ok) {
  uint32_t out = 0u;
  std::string ignoredError;
  ok = parseItemFlagMask(val, out, {}, ignoredError);
  return ok ? out : 0u;
  }

bool parseUseEffectObj(const rapidjson::Value& obj, ItemUseEffectDef& out,
                       bool strictTypes, std::string_view errorCtx, std::string& error) {
  if(!obj.IsObject()) {
    error = strictTypes
      ? "use_effect in '" + std::string(errorCtx) + "' must be an object"
      : "Item use_effect entry must be an object";
    return false;
    }
  out.type        = strOf(obj, "type");
  out.stat        = strOf(obj, "stat");
  out.refillStat  = strOf(obj, "refill_stat");
  out.statusId    = strOf(obj, "status_id");
  out.tag         = strOf(obj, "tag");
  out.script      = strOf(obj, "script");
  out.hotkeyGroup = strOf(obj, "hotkey_group");
  if(auto it = obj.FindMember("amount"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectInt32(it->value, out.amount, errorCtx, error))
        return false;
      } else if(it->value.IsInt()) {
      out.amount = it->value.GetInt();
      }
    }
  if(auto it = obj.FindMember("hotkey_priority"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectInt32(it->value, out.hotkeyPriority, errorCtx, error))
        return false;
      } else if(it->value.IsInt()) {
      out.hotkeyPriority = it->value.GetInt();
      }
    }
  return true;
  }

bool parseEquipEffectObj(const rapidjson::Value& obj, ItemEquipEffectDef& out,
                         bool strictTypes, std::string_view errorCtx, std::string& error) {
  if(!obj.IsObject()) {
    error = strictTypes
      ? "equip_effect in '" + std::string(errorCtx) + "' must be an object"
      : "Item equip_effect entry must be an object";
    return false;
    }
  out.type = strOf(obj, "type");
  out.stat = strOf(obj, "stat");
  if(out.stat.empty())
    out.stat = strOf(obj, "protection");
  if(out.stat.empty())
    out.stat = strOf(obj, "talent");
  if(auto it = obj.FindMember("amount"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectInt32(it->value, out.amount, errorCtx, error))
        return false;
      } else if(it->value.IsInt()) {
      out.amount = it->value.GetInt();
      }
    }
  if(auto it = obj.FindMember("player_only"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectBool(it->value, out.playerOnly, errorCtx, error))
        return false;
      } else if(it->value.IsBool()) {
      out.playerOnly = it->value.GetBool();
      }
    }
  if(auto it = obj.FindMember("direct_write"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectBool(it->value, out.directWrite, errorCtx, error))
        return false;
      } else if(it->value.IsBool()) {
      out.directWrite = it->value.GetBool();
      }
    }
  auto readMinVal = [&](const rapidjson::Value& v) -> bool {
    if(strictTypes) {
      if(v.IsNull()) {
        out.minValue.reset();
        return true;
        }
      int32_t mv = 0;
      if(!expectInt32(v, mv, errorCtx, error))
        return false;
      out.minValue = mv;
      return true;
      }
    if(v.IsInt())
      out.minValue = v.GetInt();
    return true;
    };
  if(auto it = obj.FindMember("min_value"); it != obj.MemberEnd()) {
    if(!readMinVal(it->value))
      return false;
    } else if(auto it2 = obj.FindMember("minimum"); it2 != obj.MemberEnd()) {
    if(!readMinVal(it2->value))
      return false;
    }
  out.flagName = strOf(obj, "flag_name");
  if(auto it = obj.FindMember("flag_value"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectInt32(it->value, out.flagValue, errorCtx, error))
        return false;
      } else if(it->value.IsInt()) {
      out.flagValue = it->value.GetInt();
      }
    }
  return true;
  }

bool parseArmorSetObj(const rapidjson::Value& obj, ItemSetDef& out,
                      bool strictTypes, std::string_view errorCtx, std::string& error) {
  if(!obj.IsObject()) {
    error = strictTypes
      ? "armor_set/item_set in '" + std::string(errorCtx) + "' must be an object"
      : "Item armor_set/item_set must be an object";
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
  if(auto it = obj.FindMember("apply_base_before_player_check"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectBool(it->value, out.applyBaseBeforePlayerCheck, errorCtx, error))
        return false;
      } else if(it->value.IsBool()) {
      out.applyBaseBeforePlayerCheck = it->value.GetBool();
      }
    }
  if(auto it = obj.FindMember("equip_bonus"); it != obj.MemberEnd()) {
    if(it->value.IsInt())
      out.equipBonus = it->value.GetInt();
    else if(it->value.IsString())
      out.equipBonusSymbol.assign(it->value.GetString(), it->value.GetStringLength());
    else if(strictTypes) {
      error = "armor_set.equip_bonus must be int32 or string";
      return false;
      }
    }
  if(auto it = obj.FindMember("unequip_bonus"); it != obj.MemberEnd()) {
    if(it->value.IsInt())
      out.unequipBonus = it->value.GetInt();
    else if(it->value.IsString())
      out.unequipBonusSymbol.assign(it->value.GetString(), it->value.GetStringLength());
    else if(strictTypes) {
      error = "armor_set.unequip_bonus must be int32 or string";
      return false;
      }
    }
  auto readOptStr = [&](const char* key, std::string& dst) -> bool {
    if(auto it = obj.FindMember(key); it != obj.MemberEnd()) {
      if(strictTypes)
        return expectString(it->value, dst, errorCtx, error);
      if(it->value.IsString())
        dst.assign(it->value.GetString(), it->value.GetStringLength());
      }
    return true;
    };
  auto readOptInt = [&](const char* key, int32_t& dst) -> bool {
    if(auto it = obj.FindMember(key); it != obj.MemberEnd()) {
      if(strictTypes)
        return expectInt32(it->value, dst, errorCtx, error);
      if(it->value.IsInt())
        dst = it->value.GetInt();
      }
    return true;
    };
  if(!readOptStr("equip_bonus_symbol", out.equipBonusSymbol))     return false;
  if(!readOptStr("unequip_bonus_symbol", out.unequipBonusSymbol)) return false;
  if(!readOptInt("ring_solo_bonus", out.ringSoloBonus))           return false;
  if(!readOptInt("ring_double_bonus", out.ringDoubleBonus))       return false;
  if(!readOptInt("amulet_solo_bonus", out.amuletSoloBonus))       return false;
  if(!readOptInt("amulet_single_bonus", out.amuletSingleBonus))   return false;
  if(!readOptInt("amulet_set_bonus", out.amuletSetBonus))         return false;
  if(auto it = obj.FindMember("requires_items"); it != obj.MemberEnd()) {
    if(!it->value.IsArray()) {
      if(strictTypes) {
        error = "armor_set.requires_items must be array";
        return false;
        }
      } else {
      for(const auto& el : it->value.GetArray()) {
        if(!el.IsString()) {
          if(strictTypes) {
            error = "armor_set.requires_items elements must be string";
            return false;
            }
          continue;
          }
        out.requiresItems.emplace_back(el.GetString(), el.GetStringLength());
        }
      }
    }
  auto readEffArr = [&](const char* key, std::vector<ItemEquipEffectDef>& dst) -> bool {
    if(auto it = obj.FindMember(key); it != obj.MemberEnd()) {
      if(!it->value.IsArray()) {
        if(strictTypes) {
          error = std::string("armor_set.") + key + " must be array";
          return false;
          }
        return true;
        }
      for(const auto& el : it->value.GetArray()) {
        ItemEquipEffectDef ef;
        if(!parseEquipEffectObj(el, ef, strictTypes, errorCtx, error))
          return false;
        dst.push_back(std::move(ef));
        }
      }
    return true;
    };
  return readEffArr("base_effects", out.baseEffects) &&
         readEffArr("bonus_effects", out.bonusEffects);
  }

bool parseDocCallObj(const rapidjson::Value& obj, ItemDocumentCallDef& call,
                     bool strictTypes, std::string_view errorCtx, std::string& error) {
  if(!obj.IsObject()) {
    error = strictTypes
      ? "document call in '" + std::string(errorCtx) + "' must be object"
      : "Item document call must be an object";
    return false;
    }
  call.function = strOf(obj, "function");
  auto argsIt = obj.FindMember("args");
  if(argsIt == obj.MemberEnd())
    argsIt = obj.FindMember("arguments");
  if(argsIt != obj.MemberEnd()) {
    if(!argsIt->value.IsArray()) {
      error = strictTypes ? "document call 'args' must be array" : "Item document call 'args' must be an array";
      return false;
      }
    for(const auto& a : argsIt->value.GetArray()) {
      if(a.IsInt())
        call.args.emplace_back(a.GetInt());
      else if(a.IsString())
        call.args.emplace_back(std::string(a.GetString(), a.GetStringLength()));
      else {
        error = strictTypes ? "document call arg must be int32 or string" : "Item document call arg must be int32 or string";
        return false;
        }
      }
    }
  return true;
  }

bool parseDocumentObj(const rapidjson::Value& obj, ItemDocumentDef& out,
                      bool strictTypes, std::string_view errorCtx, std::string& error) {
  if(!obj.IsObject()) {
    error = strictTypes
      ? "document in '" + std::string(errorCtx) + "' must be object"
      : "Item document must be an object";
    return false;
    }
  if(auto it = obj.FindMember("is_map"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectBool(it->value, out.isMap, errorCtx, error))
        return false;
      } else if(it->value.IsBool()) {
      out.isMap = it->value.GetBool();
      }
    } else if(auto it2 = obj.FindMember("map"); it2 != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectBool(it2->value, out.isMap, errorCtx, error))
        return false;
      } else if(it2->value.IsBool()) {
      out.isMap = it2->value.GetBool();
      }
    }
  out.handleSymbol = strOf(obj, "handle_symbol");
  if(out.handleSymbol.empty())
    out.handleSymbol = strOf(obj, "handle");
  if(auto it = obj.FindMember("calls"); it != obj.MemberEnd()) {
    if(!it->value.IsArray()) {
      error = strictTypes ? "document.calls must be array" : "Item document 'calls' must be an array";
      return false;
      }
    for(const auto& cVal : it->value.GetArray()) {
      ItemDocumentCallDef call;
      if(!parseDocCallObj(cVal, call, strictTypes, errorCtx, error))
        return false;
      out.calls.push_back(std::move(call));
      }
    }
  return true;
  }

bool parseMapPresetObj(const rapidjson::Value& obj, ItemMapPresetDef& out,
                       bool strictTypes, std::string_view errorCtx, std::string& error) {
  if(!obj.IsObject()) {
    error = strictTypes
      ? "map_preset in '" + std::string(errorCtx) + "' must be object"
      : "Item map_preset must be an object";
    return false;
    }
  out.levelName = strOf(obj, "level_name");
  out.worldId   = strOf(obj, "world_id");
  if(auto it = obj.FindMember("player_var"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectString(it->value, out.playerVar, errorCtx, error))
        return false;
      } else if(it->value.IsString()) {
      out.playerVar.assign(it->value.GetString(), it->value.GetStringLength());
      }
    }
  if(auto it = obj.FindMember("priority"); it != obj.MemberEnd()) {
    if(strictTypes) {
      if(!expectInt32(it->value, out.priority, errorCtx, error))
        return false;
      } else if(it->value.IsInt()) {
      out.priority = it->value.GetInt();
      }
    }
  return true;
  }

bool parseTradeCondition(const rapidjson::Value& val, TradeCondition& out,
                         std::string_view key, std::string& error) {
  TradeCondition parsed;
  // Normalize SDK v4 aliases at the data boundary, including field patches.
  if(key == "requires_old_world" && val.IsBool()) {
    if(val.GetBool())
      parsed.fact = "ENTEROW_KAPITEL2";
    } else if(key == "bonus_condition" && val.IsString()) {
    const std::string_view name(val.GetString(), val.GetStringLength());
    if(name == "hero_guild")
      parsed.heroGuilds = {"GIL_MIL", "GIL_PAL"};
    else if(name == "secret_sign")
      parsed.fact = "KNOWS_SECRETSIGN";
    else if(!name.empty()) {
      error = "Unknown trade bonus_condition '" + std::string(name) + "'";
      return false;
      }
    } else if(key != "requires_old_world" && val.IsObject() && val.MemberCount() == 1) {
    if(auto it = val.FindMember("fact"); it != val.MemberEnd() && it->value.IsString())
      parsed.fact = strOf(val, "fact");
    if(auto it = val.FindMember("hero_guilds"); it != val.MemberEnd() && it->value.IsArray()) {
      for(const auto& g : it->value.GetArray()) {
        if(!g.IsString() || g.GetStringLength() == 0) {
          error = "Trade hero_guilds requires non-empty guild symbols";
          return false;
          }
        parsed.heroGuilds.emplace_back(g.GetString(), g.GetStringLength());
        }
      }
    if(parsed.empty()) {
      error = "Trade " + std::string(key) + " requires a fact or non-empty hero_guilds";
      return false;
      }
    } else {
    error = "Invalid trade " + std::string(key);
    return false;
    }
  out = std::move(parsed);
  return true;
  }

bool parseTradeConditions(const rapidjson::Value& obj, TradeBatchDef& batch, std::string& error) {
  if(obj.HasMember("condition") && obj.HasMember("requires_old_world")) {
    error = "Trade batch cannot specify both condition and requires_old_world";
    return false;
    }
  for(const char* key : {"condition", "requires_old_world", "bonus_condition"}) {
    auto& out = std::string_view(key) == "bonus_condition" ? batch.bonusCondition : batch.condition;
    if(auto it = obj.FindMember(key); it != obj.MemberEnd() && !parseTradeCondition(it->value, out, key, error))
      return false;
    }
  return true;
  }

bool parseTradeGrantObj(const rapidjson::Value& obj, TradeGrantDef& grant,
                        bool strictSymbol, std::string_view field, std::string& error) {
  if(!obj.IsObject()) {
    error = "Trade grant in '" + std::string(field) + "' must be an object";
    return false;
    }
  grant.itemId = strOfAny(obj, "item_id", "item");
  if(strictSymbol) {
    if(auto s = obj.FindMember("item_symbol"); s != obj.MemberEnd() && !expectString(s->value, grant.itemSymbol, field, error))
      return false;
    } else {
    grant.itemSymbol = strOf(obj, "item_symbol");
    }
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
                          bool strictSymbol, std::string_view field, std::string& error) {
  if(!val.IsArray()) {
    error = "Trade field '" + std::string(field) + "' must be an array";
    return false;
    }
  std::vector<TradeGrantDef> next;
  next.reserve(val.Size());
  for(const auto& el : val.GetArray()) {
    TradeGrantDef g;
    if(!parseTradeGrantObj(el, g, strictSymbol, field, error))
      return false;
    next.push_back(std::move(g));
    }
  out = std::move(next);
  return true;
  }

} // namespace modkit::detail
