#include "contentregistry.h"
#include "contentregistry_internal.h"
#include "world/statuseffects.h"
#include "world/records/npcrecord.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace modkit {

bool detail::readProtectedAnimals(const rapidjson::Value& animals, CrimeRulesDef::ProtectedAnimals& dst, std::string& error) {
  CrimeRulesDef::ProtectedAnimals rule;
  if(!animals.IsObject() || !animals.HasMember("guilds") || !animals["guilds"].IsArray() ||
     !animals.HasMember("attack_reason") || !animals["attack_reason"].IsInt() || animals["attack_reason"].GetInt() < 0 ||
     !animals.HasMember("crime") || !animals["crime"].IsInt() || animals["crime"].GetInt() <= 0) {
    error = "crime.protected_animals requires guilds, attack_reason and a positive crime";
    return false;
    }
  rule.attackReason = animals["attack_reason"].GetInt();
  rule.crime = animals["crime"].GetInt();
  if(auto slot = animals.FindMember("exempt_aivar"); slot != animals.MemberEnd()) {
    if(!slot->value.IsUint() || slot->value.GetUint() >= NpcRecord::aivar_count) {
      error = "Invalid crime.protected_animals.exempt_aivar";
      return false;
      }
    rule.exemptAivar = slot->value.GetInt();
    }
  for(const auto& g : animals["guilds"].GetArray()) {
    if(!g.IsInt() || g.GetInt() < 0) {
      error = "Invalid crime.protected_animals guild";
      return false;
      }
    rule.guilds.push_back(g.GetInt());
    }
  dst = std::move(rule);
  return true;
  }

namespace {

using detail::findWithAlias;
using detail::readVec3;
using detail::strOf;
using detail::syncSpellDamageTypeFromMask;

bool readCombatSpells(const rapidjson::Value& rules, RulesDef& def, std::string& error) {
  auto read = [&](const rapidjson::Value& obj, const char* key, auto& dst) {
    auto it = obj.FindMember(key);
    if(it == obj.MemberEnd())
      return true;
    const auto& v = it->value;
    using T = std::decay_t<decltype(dst)>;
    if constexpr(std::is_same_v<T, std::string>) {
      if(v.IsString() && v.GetStringLength()) {
        dst = v.GetString();
        return true;
        }
      } else if constexpr(std::is_same_v<T, bool>) {
      if(v.IsBool()) {
        dst = v.GetBool();
        return true;
        }
      } else if constexpr(std::is_same_v<T, std::optional<int32_t>>) {
      if(v.IsInt()) {
        dst = v.GetInt();
        return true;
        }
      } else if(v.IsArray()) {
      dst.clear();
      for(const auto& item : v.GetArray()) {
        if constexpr(std::is_same_v<T, std::vector<int32_t>>) {
          if(!item.IsInt())
            break;
          dst.push_back(item.GetInt());
          } else {
          if(!item.IsString() || !item.GetStringLength())
            break;
          dst.emplace_back(item.GetString());
          }
        }
      if(dst.size() == v.Size())
        return true;
      }
    error = std::string("Invalid combat rule field ") + key;
    return false;
    };
  if(!read(rules, "replenish_ammo", def.replenishAmmo) || !read(rules, "finishing_weapon", def.finishingWeapon))
    return false;
  auto list = rules.FindMember("combat_spells");
  if(list == rules.MemberEnd())
    return true;
  if(!list->value.IsArray()) {
    error = "combat_spells must be an array";
    return false;
    }
  def.combatSpells.clear();
  for(const auto& entry : list->value.GetArray()) {
    if(!entry.IsObject() || !entry.HasMember("actions") || !entry["actions"].IsArray()) {
      error = "Each combat_spells group requires an actions array";
      return false;
      }
    auto& g = def.combatSpells.emplace_back();
    if(!(read(entry, "guild", g.guild) &&
         read(entry, "magic", g.magic) &&
         read(entry, "npc_type", g.npcType) &&
         read(entry, "player_below_guild", g.playerBelowGuild) &&
         read(entry, "tactic", g.tactic) &&
         read(entry, "profile", g.profile) &&
         read(entry, "species", g.species) &&
         read(entry, "grants", g.grants) &&
         read(entry, "keep_drawn", g.keepDrawn) &&
         read(entry, "start_roll", g.startRoll) &&
         read(entry, "reset_at", g.resetAt) &&
         read(entry, "reset_to", g.resetTo) &&
         read(entry, "hold", g.hold) &&
         read(entry, "clear_queue", g.clearQueue)))
      return false;
    if(g.startRoll.value_or(1) <= 0 || g.resetTo.value_or(0) < 0 || (g.resetTo && !g.resetAt)) {
      error = "Invalid combat_spells cycle";
      return false;
      }
    for(const auto& row : entry["actions"].GetArray()) {
      if(!row.IsObject() || !row.HasMember("spell")) {
        error = "Each combat_spells action requires a spell ID";
        return false;
        }
      auto& a = g.actions.emplace_back();
      if(!(read(row, "spell", a.spell) &&
           read(row, "before", a.before) &&
           read(row, "at", a.at) &&
           read(row, "next", a.next) &&
           read(row, "through_chapter", a.throughChapter) &&
           read(row, "max_roll", a.maxRoll) &&
           read(row, "hp_below", a.hpBelow) &&
           read(row, "flags", a.flags) &&
           read(row, "min_distance", a.minDistance) &&
           read(row, "target_profile", a.targetProfile) &&
           read(row, "exclude_state", a.excludeState) &&
           read(row, "nonlethal", a.nonlethal) &&
           read(row, "evil", a.evil)))
        return false;
      if(a.maxRoll && (*a.maxRoll < 0 || *a.maxRoll >= 100)) {
        error = "combat_spells max_roll must be in [0,99]";
        return false;
        }
      }
    }
  return true;
  }

uint32_t readJsonTagMask(const rapidjson::Value& obj, const char* key) {
  auto it = obj.FindMember(key);
  if(it == obj.MemberEnd())
    return 0u;
  if(it->value.IsString())
    return parseStatusTag(std::string_view(it->value.GetString(), it->value.GetStringLength()));
  if(it->value.IsUint())
    return it->value.GetUint();
  if(it->value.IsArray()) {
    uint32_t mask = 0u;
    for(const auto& entry : it->value.GetArray()) {
      if(entry.IsString())
        mask |= parseStatusTag(std::string_view(entry.GetString(), entry.GetStringLength()));
      }
    return mask;
    }
  return 0u;
  }

// std::filesystem::path::stem() without the path: findWorldByFile() runs every frame and must not allocate.
std::string_view fileStem(std::string_view p) {
  constexpr std::string_view separators = "/\\";
  if(const auto sep = p.find_last_of(separators); sep != std::string_view::npos)
    p.remove_prefix(sep + 1u);
  const auto dot = p.rfind('.');
  if(dot == std::string_view::npos || dot == 0u || p == "..")
    return p;
  return p.substr(0, dot);
  }

bool readFiniteFloat(const rapidjson::Value& val, float& out) {
  if(!val.IsNumber())
    return false;
  const double d = val.GetDouble();
  if(!std::isfinite(d) || std::abs(d) > double(std::numeric_limits<float>::max()))
    return false;
  out = float(d);
  return true;
  }

bool isFiniteVec3(const Vec3f& v) noexcept {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  }

bool readFiniteVec3(const rapidjson::Value& val, Vec3f& out) {
  if(!readVec3(val, out))
    return false;
  return isFiniteVec3(out);
  }

float waterBodyVerticalHalfSpan(const WaterBodyDef& b) noexcept {
  switch(b.shape) {
    case WaterBodyShape::Box:      return b.halfExtents.y;
    case WaterBodyShape::Cylinder: return b.halfHeight;
    case WaterBodyShape::Sphere:   return b.radius;
    }
  return 0.f;
  }

bool parseSpellDamageType(const rapidjson::Value& val, SpellDef& def, std::string& error) {
  if(val.IsString()) {
    const std::string raw = detail::toLowerAscii(std::string_view(val.GetString(), val.GetStringLength()));
    const uint32_t bit = SpellDef::damageBitForName(raw);
    def.damageType = raw.rfind("dam_", 0) == 0 ? raw.substr(4) : raw;
    def.damageTypes.clear();
    if(!def.damageType.empty() && def.damageType != "none")
      def.damageTypes.push_back(def.damageType);
    def.damageTypeMask = bit;
    def.hasExplicitDamageTypeMask = true;
    return true;
    }
  if(val.IsUint()) {
    const uint32_t mask = val.GetUint();
    syncSpellDamageTypeFromMask(def, mask, mask == 0);
    return true;
    }
  if(val.IsArray()) {
    uint32_t mask = 0;
    std::vector<std::string> names;
    for(const auto& el : val.GetArray()) {
      if(el.IsString()) {
        std::string s = detail::toLowerAscii(std::string_view(el.GetString(), el.GetStringLength()));
        if(s.rfind("dam_", 0) == 0)
          s.erase(0, 4);
        const uint32_t bit = SpellDef::damageBitForName(s);
        mask |= bit;
        if(!s.empty() && s != "none")
          names.push_back(std::move(s));
        } else if(el.IsUint()) {
        mask |= el.GetUint();
        } else {
        error = "Spell 'damage_type' array elements must be strings or uints";
        return false;
        }
      }
    def.damageTypeMask = mask;
    def.hasExplicitDamageTypeMask = true;
    def.damageTypes = std::move(names);
    if(def.damageTypes.empty() && mask != 0)
      syncSpellDamageTypeFromMask(def, mask, false);
    else
      def.damageType = def.damageTypes.empty() ? std::string("none") : def.damageTypes.front();
    return true;
    }
  error = "Spell 'damage_type' must be string, string array, or uint bitmask";
  return false;
  }

bool parseSpellCollisionObj(const rapidjson::Value& obj, SpellCollisionDef& c, std::string& error) {
  if(!obj.IsObject()) {
    error = "Spell 'collision' must be an object";
    return false;
    }
  if(auto it = obj.FindMember("mode"); it != obj.MemberEnd() && it->value.IsString())
    c.mode.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("base_mask"); it != obj.MemberEnd() && it->value.IsUint())
    c.baseMask = it->value.GetUint();
  if(auto it = obj.FindMember("dont_kill"); it != obj.MemberEnd() && it->value.IsBool())
    c.dontKill = it->value.GetBool();
  if(auto it = obj.FindMember("elemental_modifier"); it != obj.MemberEnd() && it->value.IsString())
    c.elementalModifier.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("exclude_guilds"); it != obj.MemberEnd() && it->value.IsArray()) {
    for(const auto& g : it->value.GetArray())
      if(g.IsUint()) c.excludeGuilds.push_back(g.GetUint());
    }
  if(auto it = obj.FindMember("caster_exception_guilds"); it != obj.MemberEnd() && it->value.IsArray()) {
    for(const auto& g : it->value.GetArray())
      if(g.IsUint()) c.casterExceptionGuilds.push_back(g.GetUint());
    }
  if(auto it = obj.FindMember("max_target_hp_max"); it != obj.MemberEnd() && it->value.IsInt())
    c.maxTargetHpMax = it->value.GetInt();
  if(auto it = obj.FindMember("max_target_hp_max_symbol"); it != obj.MemberEnd() && it->value.IsString())
    c.maxTargetHpMaxSymbol.assign(it->value.GetString(), it->value.GetStringLength());
  if(auto it = obj.FindMember("max_distance_cm"); it != obj.MemberEnd() && it->value.IsNumber())
    c.maxDistanceCm = float(it->value.GetDouble());
  if(auto it = obj.FindMember("skip_gate_guards"); it != obj.MemberEnd() && it->value.IsBool())
    c.skipGateGuards = it->value.GetBool();
  if(auto it = obj.FindMember("wet_or_down_only"); it != obj.MemberEnd() && it->value.IsBool())
    c.wetOrDownOnly = it->value.GetBool();
  else if(auto it2 = obj.FindMember("reject_wet_or_down"); it2 != obj.MemberEnd() && it2->value.IsBool())
    c.wetOrDownOnly = it2->value.GetBool();
  if(auto it = obj.FindMember("lightning_wet_probe"); it != obj.MemberEnd() && it->value.IsBool())
    c.lightningWetProbe = it->value.GetBool();
  if(auto it = obj.FindMember("allow_dead"); it != obj.MemberEnd() && it->value.IsBool())
    c.allowDead = it->value.GetBool();
  if(auto it = obj.FindMember("allow_unconscious"); it != obj.MemberEnd() && it->value.IsBool())
    c.allowUnconscious = it->value.GetBool();
  if(auto it = obj.FindMember("exclude_caster"); it != obj.MemberEnd() && it->value.IsBool())
    c.excludeCaster = it->value.GetBool();
  if(auto it = obj.FindMember("require_evil"); it != obj.MemberEnd() && it->value.IsBool())
    c.requireEvil = it->value.GetBool();
  if(auto it = obj.FindMember("require_undead"); it != obj.MemberEnd() && it->value.IsBool())
    c.requireUndead = it->value.GetBool();
  if(auto it = obj.FindMember("exclude_undead"); it != obj.MemberEnd() && it->value.IsBool())
    c.excludeUndead = it->value.GetBool();
  if(auto it = obj.FindMember("exclude_evil"); it != obj.MemberEnd() && it->value.IsBool())
    c.excludeEvil = it->value.GetBool();
  if(auto it = obj.FindMember("exclude_immortal"); it != obj.MemberEnd() && it->value.IsBool())
    c.excludeImmortal = it->value.GetBool();
  if(auto it = obj.FindMember("exclude_non_human"); it != obj.MemberEnd() && it->value.IsBool())
    c.excludeNonHuman = it->value.GetBool();
  if(auto it = obj.FindMember("sturdy_applies_damage_only"); it != obj.MemberEnd() && it->value.IsBool())
    c.sturdyAppliesDamageOnly = it->value.GetBool();
  if(auto it = obj.FindMember("sturdy_rejects"); it != obj.MemberEnd() && it->value.IsBool())
    c.sturdyRejects = it->value.GetBool();
  if(auto it = obj.FindMember("undead_half_damage"); it != obj.MemberEnd() && it->value.IsBool())
    c.undeadHalfDamage = it->value.GetBool();
  if(auto it = obj.FindMember("dragon_half_damage"); it != obj.MemberEnd() && it->value.IsBool())
    c.dragonHalfDamage = it->value.GetBool();
  if(auto it = obj.FindMember("troll_half_damage"); it != obj.MemberEnd() && it->value.IsBool())
    c.trollHalfDamage = it->value.GetBool();
  if(auto it = obj.FindMember("non_hero_half_damage"); it != obj.MemberEnd() && it->value.IsBool())
    c.nonHeroHalfDamage = it->value.GetBool();
  if(auto it = obj.FindMember("over_hp_max_half_damage"); it != obj.MemberEnd() && it->value.IsBool())
    c.overHpMaxHalfDamage = it->value.GetBool();
  if(auto it = obj.FindMember("gate_guard_damage_only"); it != obj.MemberEnd() && it->value.IsBool())
    c.gateGuardDamageOnly = it->value.GetBool();
  if(auto it = obj.FindMember("non_human_damage_only"); it != obj.MemberEnd() && it->value.IsBool())
    c.nonHumanDamageOnly = it->value.GetBool();
  if(auto it = obj.FindMember("fire_double_damage"); it != obj.MemberEnd() && it->value.IsBool())
    c.fireDoubleDamage = it->value.GetBool();
  if(auto it = obj.FindMember("down_only_reject"); it != obj.MemberEnd() && it->value.IsBool())
    c.downOnlyReject = it->value.GetBool();
  if(auto it = obj.FindMember("exclude_monster_ids"); it != obj.MemberEnd() && it->value.IsArray()) {
    for(const auto& m : it->value.GetArray())
      if(m.IsString()) c.excludeMonsterIds.emplace_back(m.GetString(), m.GetStringLength());
    }
  return true;
  }

} // namespace

uint64_t ContentRegistry::nextWorldRevision() noexcept {
  static std::atomic<uint64_t> counter{1};
  return counter.fetch_add(1, std::memory_order_relaxed);
  }

bool ContentRegistry::registerWorld(WorldDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid world id: '" + def.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "World '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(worldsById.find(def.id) != worldsById.end()) {
    error = "Duplicate world id: '" + def.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && worldsById.find(alias) != worldsById.end()) {
    error = "Duplicate world alias id: '" + def.id + "'";
    return false;
    }
  noteDefinition(ReloadDomain::World, def.id, detail::worldPlace(def));
  worldsById.emplace(def.id, std::move(def));
  worldDataRevision = nextWorldRevision();
  return true;
  }

bool ContentRegistry::registerStockNpc(std::string canonicalId, uint32_t fixedId, NpcArchetypeDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(canonicalId)) {
    error = "Invalid stock npc id: '" + canonicalId + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(canonicalId) != def.ownerMod) {
    error = "NPC '" + canonicalId + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(npcsById.find(canonicalId) != npcsById.end()) {
    error = "Duplicate npc id: '" + canonicalId + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(canonicalId); !alias.empty() && npcsById.find(alias) != npcsById.end()) {
    error = "Duplicate npc alias id: '" + canonicalId + "'";
    return false;
    }
  if(npcByRuntime.find(fixedId) != npcByRuntime.end()) {
    error = "Duplicate stock npc runtime id: " + std::to_string(fixedId);
    return false;
    }
  def.id        = std::move(canonicalId);
  def.runtimeId = fixedId;
  if(def.ownerMod.empty())
    def.ownerMod = std::string(namespaceOf(def.id));
  const std::string key = def.id;
  auto [insIt, inserted] = npcsById.emplace(key, std::move(def));
  if(inserted)
    npcByRuntime.emplace(fixedId, &insIt->second);
  return true;
  }

bool ContentRegistry::registerNpc(NpcArchetypeDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid npc id: '" + def.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "NPC '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(npcsById.find(def.id) != npcsById.end()) {
    error = "Duplicate npc id: '" + def.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && npcsById.find(alias) != npcsById.end()) {
    error = "Duplicate npc alias id: '" + def.id + "'";
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(namespaceOf(def.id));
  while(npcByRuntime.find(nextModNpcId) != npcByRuntime.end())
    ++nextModNpcId;
  const uint32_t rtId = nextModNpcId++;
  def.runtimeId = rtId;
  const std::string key = def.id;
  noteDefinition(ReloadDomain::Npc, key);
  auto [insIt, inserted] = npcsById.emplace(key, std::move(def));
  if(inserted)
    npcByRuntime.emplace(rtId, &insIt->second);
  return true;
  }

bool ContentRegistry::registerMob(MobDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid mob id: '" + def.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "Mob '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(mobsById.find(def.id) != mobsById.end()) {
    error = "Duplicate mob id: '" + def.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && mobsById.find(alias) != mobsById.end()) {
    error = "Duplicate mob alias id: '" + def.id + "'";
    return false;
    }
  mobsById.emplace(def.id, std::move(def));
  ++mobDataRevision;
  return true;
  }

bool ContentRegistry::registerStockSpell(std::string canonicalId, int32_t fixedId, SpellDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(canonicalId)) {
    error = "Invalid stock spell id: '" + canonicalId + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(canonicalId) != def.ownerMod) {
    error = "Spell '" + canonicalId + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(spellsById.find(canonicalId) != spellsById.end()) {
    error = "Duplicate spell id: '" + canonicalId + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(canonicalId); !alias.empty() && spellsById.find(alias) != spellsById.end()) {
    error = "Duplicate spell alias id: '" + canonicalId + "'";
    return false;
    }
  if(spellByRuntime.find(fixedId) != spellByRuntime.end()) {
    error = "Duplicate stock spell runtime id: " + std::to_string(fixedId);
    return false;
    }
  def.id        = std::move(canonicalId);
  def.runtimeId = fixedId;
  if(def.ownerMod.empty())
    def.ownerMod = std::string(namespaceOf(def.id));
  const std::string key = def.id;
  auto [insIt, inserted] = spellsById.emplace(key, std::move(def));
  if(inserted)
    spellByRuntime.emplace(fixedId, &insIt->second);
  return true;
  }

bool ContentRegistry::registerSpell(SpellDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.id)) {
    error = "Invalid spell id: '" + def.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "Spell '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(spellsById.find(def.id) != spellsById.end()) {
    error = "Duplicate spell id: '" + def.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.id); !alias.empty() && spellsById.find(alias) != spellsById.end()) {
    error = "Duplicate spell alias id: '" + def.id + "'";
    return false;
    }
  if(def.ownerMod.empty())
    def.ownerMod = std::string(namespaceOf(def.id));
  while(spellByRuntime.find(nextModSpellId) != spellByRuntime.end())
    ++nextModSpellId;
  const int32_t rtId = nextModSpellId++;
  def.runtimeId = rtId;
  const std::string key = def.id;
  noteDefinition(ReloadDomain::Spell, key);
  auto [insIt, inserted] = spellsById.emplace(key, std::move(def));
  if(inserted)
    spellByRuntime.emplace(rtId, &insIt->second);
  return true;
  }

bool ContentRegistry::registerStatusEffect(StatusEffectDef def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!isValidCanonicalId(def.spec.id)) {
    error = "Invalid status effect id: '" + def.spec.id + "'";
    return false;
    }
  if(!def.ownerMod.empty() && namespaceOf(def.spec.id) != def.ownerMod) {
    error = "Status effect '" + def.spec.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  if(statusesById.find(def.spec.id) != statusesById.end()) {
    error = "Duplicate status effect id: '" + def.spec.id + "'";
    return false;
    }
  if(const auto alias = canonicalAliasId(def.spec.id); !alias.empty() && statusesById.find(alias) != statusesById.end()) {
    error = "Duplicate status effect alias id: '" + def.spec.id + "'";
    return false;
    }
  const std::string key = def.spec.id;
  statusesById.emplace(key, std::move(def));
  return true;
  }

bool ContentRegistry::mergeRules(const RulesDef& def, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen";
    return false;
    }
  if(!def.id.empty() && !isValidCanonicalId(def.id)) {
    error = "Invalid rules id: '" + def.id + "'";
    return false;
    }
  if(!def.id.empty() && !def.ownerMod.empty() && namespaceOf(def.id) != def.ownerMod) {
    error = "Rules '" + def.id + "' must belong to mod namespace '" + def.ownerMod + ":'";
    return false;
    }
  const std::string preservedId = activeRulesDef.id;
  activeRulesDef = def;
  if(activeRulesDef.id.empty()) {
    if(!preservedId.empty())
      activeRulesDef.id = preservedId;
    else if(!activeRulesDef.ownerMod.empty())
      activeRulesDef.id = activeRulesDef.ownerMod + ":rules";
    else
      activeRulesDef.id = "base_gothic:rules";
    }
  hasRulesDef    = true;
  return true;
  }

const WorldDef* ContentRegistry::findWorld(std::string_view canonicalId) const {
  auto it = findWithAlias(worldsById, canonicalId);
  return it != worldsById.end() ? &it->second : nullptr;
  }

const WorldDef* ContentRegistry::findWorldByFile(std::string_view worldFile) const {
  if(worldFile.empty())
    return nullptr;
  if(const auto* direct = findWorld(worldFile))
    return direct;
  const std::string_view target = fileStem(worldFile);
  for(const auto& [id, w] : worldsById) {
    if(w.disabled)
      continue;
    if(!w.worldFile.empty() && detail::eqIgnoreCase(fileStem(w.worldFile), target))
      return &w;
    if(!w.contentDir.empty() && detail::eqIgnoreCase(fileStem(w.contentDir), target))
      return &w;
    }
  return nullptr;
  }

const NpcArchetypeDef* ContentRegistry::findNpc(std::string_view canonicalId) const {
  auto it = findWithAlias(npcsById, canonicalId);
  return it != npcsById.end() ? &it->second : nullptr;
  }

const NpcArchetypeDef* ContentRegistry::findNpcByRuntimeId(uint32_t runtimeId) const {
  auto it = npcByRuntime.find(runtimeId);
  return it != npcByRuntime.end() ? it->second : nullptr;
  }

const NpcArchetypeDef* ContentRegistry::findNpcBySymbolOrId(std::string_view idOrSymbol) const {
  if(idOrSymbol.empty())
    return nullptr;
  if(frozen) {
    detail::LowerKeyScratch scratch;
    const std::string_view key = (idOrSymbol.find(':') != std::string_view::npos)
      ? scratch.format(idOrSymbol)
      : scratch.formatPrefixed("base_gothic", idOrSymbol);
    const auto it = frozenNpcByLowerKey.find(key);
    return it != frozenNpcByLowerKey.end() ? it->second : nullptr;
    }
  if(const auto* direct = findNpc(idOrSymbol))
    return direct;
  const std::string lower = detail::toLowerAscii(idOrSymbol);
  if(lower.find(':') != std::string::npos)
    return findNpc(lower);
  return findNpc("base_gothic:" + lower);
  }

std::optional<uint32_t> ContentRegistry::runtimeIdOfNpc(std::string_view canonicalId) const {
  const auto* npc = findNpcBySymbolOrId(canonicalId);
  if(npc == nullptr)
    return std::nullopt;
  return npc->runtimeId;
  }

const MobDef* ContentRegistry::findMob(std::string_view canonicalId) const {
  auto it = findWithAlias(mobsById, canonicalId);
  return it != mobsById.end() ? &it->second : nullptr;
  }

const SpellDef* ContentRegistry::findSpell(std::string_view canonicalId) const {
  auto it = findWithAlias(spellsById, canonicalId);
  return it != spellsById.end() ? &it->second : nullptr;
  }

const SpellDef* ContentRegistry::findSpellByRuntimeId(int32_t runtimeId) const {
  auto it = spellByRuntime.find(runtimeId);
  return it != spellByRuntime.end() ? it->second : nullptr;
  }

const SpellDef* ContentRegistry::findSpellBySymbolOrId(std::string_view idOrSymbol) const {
  if(idOrSymbol.empty())
    return nullptr;
  if(frozen) {
    detail::LowerKeyScratch scratch;
    if(idOrSymbol.find(':') != std::string_view::npos) {
      const auto it = frozenSpellByLowerKey.find(scratch.format(idOrSymbol));
      return it != frozenSpellByLowerKey.end() ? it->second : nullptr;
      }
    auto probe = [&](std::string_view mid, std::string_view tail) -> const SpellDef* {
      const auto key = scratch.formatTwoPartPrefixed("base_gothic:", mid, tail);
      const auto it  = frozenSpellByLowerKey.find(key);
      return it != frozenSpellByLowerKey.end() ? it->second : nullptr;
      };
    if(idOrSymbol.size() >= 4 &&
       GothicText::asciiLower(idOrSymbol[0]) == 's' &&
       GothicText::asciiLower(idOrSymbol[1]) == 'p' &&
       GothicText::asciiLower(idOrSymbol[2]) == 'l' &&
       idOrSymbol[3] == '_') {
      const std::string_view suffix = idOrSymbol.substr(4);
      if(const auto* s = probe("spell_", suffix))
        return s;
      if(const auto* s = probe("spl_", suffix))
        return s;
      return probe("spell_", idOrSymbol);
      }
    if(const auto* s = probe({}, idOrSymbol))
      return s;
    return probe("spell_", idOrSymbol);
    }
  if(const auto* direct = findSpell(idOrSymbol))
    return direct;
  std::string lower = detail::toLowerAscii(idOrSymbol);
  if(lower.find(':') != std::string::npos)
    return findSpell(lower);
  if(lower.rfind("spl_", 0) == 0) {
    const std::string suffix = lower.substr(4);
    if(const auto* s = findSpell("base_gothic:spell_" + suffix))
      return s;
    if(const auto* s = findSpell("base_gothic:spl_" + suffix))
      return s;
    }
  if(const auto* s = findSpell("base_gothic:" + lower))
    return s;
  return findSpell("base_gothic:spell_" + lower);
  }

const StatusEffectDef* ContentRegistry::findStatusEffect(std::string_view canonicalId) const {
  auto it = findWithAlias(statusesById, canonicalId);
  return it != statusesById.end() ? &it->second : nullptr;
  }

bool ContentRegistry::loadV2DataDoc(const std::string& modId, const void* docPtr, std::string& error,
                                    std::string_view filePath) {
  if(docPtr == nullptr) {
    error = "Invalid v2 data JSON for mod '" + modId + "'";
    return false;
    }
  const auto& doc = *static_cast<const rapidjson::Document*>(docPtr);
  if(!doc.IsObject()) {
    error = "Invalid v2 data JSON for mod '" + modId + "'";
    return false;
    }

  // --- worlds ---
  if(auto wIt = doc.FindMember("worlds"); wIt != doc.MemberEnd()) {
    if(!wIt->value.IsArray()) {
      error = "Field 'worlds' must be an array";
      return false;
      }
    const auto worldsArr = wIt->value.GetArray();
    for(rapidjson::SizeType wIdx = 0; wIdx < worldsArr.Size(); ++wIdx) {
      const auto& wVal = worldsArr[wIdx];
      if(!wVal.IsObject()) {
        error = "World entry must be an object";
        return false;
        }
      WorldDef def;
      def.ownerMod      = modId;
      def.sourceFile    = std::string(filePath);
      def.sourceIndex   = size_t(wIdx);
      def.id            = strOf(wVal, "id");
      def.worldFile     = strOf(wVal, "world_file");
      def.contentDir    = strOf(wVal, "content_dir");
      def.navmesh       = strOf(wVal, "navmesh");
      def.startWaypoint = strOf(wVal, "start_waypoint", "START");
      def.skyPreset     = strOf(wVal, "sky_preset", "day");
      def.weather       = strOf(wVal, "weather", "clear");
      if(auto it = wVal.FindMember("start_point"); it != wVal.MemberEnd()) {
        Vec3f sp{};
        if(readVec3(it->value, sp))
          def.startPoint = sp;
        }
      if(auto it = wVal.FindMember("initial_time"); it != wVal.MemberEnd() && it->value.IsObject()) {
        TimeOfDay tod{};
        if(auto d = it->value.FindMember("day");    d != it->value.MemberEnd() && d->value.IsInt()) tod.day    = d->value.GetInt();
        if(auto h = it->value.FindMember("hour");   h != it->value.MemberEnd() && h->value.IsInt()) tod.hour   = h->value.GetInt();
        if(auto m = it->value.FindMember("minute"); m != it->value.MemberEnd() && m->value.IsInt()) tod.minute = m->value.GetInt();
        def.initialTime = tod;
        }
      if(auto it = wVal.FindMember("initial_dead_npcs"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& dn : it->value.GetArray()) {
          if(dn.IsString() && dn.GetStringLength() > 0)
            def.initialDeadNpcs.emplace_back(dn.GetString(), dn.GetStringLength());
          }
        }
      if(auto it = wVal.FindMember("initial_dead_bonus_items"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& bi : it->value.GetArray()) {
          if(bi.IsString() && bi.GetStringLength() > 0)
            def.initialDeadBonusItems.emplace_back(bi.GetString(), bi.GetStringLength());
          }
        }
      if(auto it = wVal.FindMember("nav_tolerances"); it != wVal.MemberEnd() && it->value.IsObject()) {
        const auto& nt = it->value;
        if(auto x = nt.FindMember("step_height_override"); x != nt.MemberEnd() && x->value.IsNumber())
          def.navTolerances.stepHeightOverride = float(x->value.GetDouble());
        if(auto x = nt.FindMember("slide_angle_override"); x != nt.MemberEnd() && x->value.IsNumber())
          def.navTolerances.slideAngleOverride = float(x->value.GetDouble());
        if(auto x = nt.FindMember("ledge_tolerance"); x != nt.MemberEnd() && x->value.IsNumber())
          def.navTolerances.ledgeTolerance = float(x->value.GetDouble());
        }
      if(auto it = wVal.FindMember("mob_routines"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& mrVal : it->value.GetArray()) {
          if(!mrVal.IsObject()) continue;
          WorldMobRoutineDef mr;
          if(auto h = mrVal.FindMember("hour");   h != mrVal.MemberEnd() && h->value.IsInt()) mr.hour   = h->value.GetInt();
          if(auto m = mrVal.FindMember("minute"); m != mrVal.MemberEnd() && m->value.IsInt()) mr.minute = m->value.GetInt();
          mr.name = strOf(mrVal, "name");
          if(auto s = mrVal.FindMember("state");  s != mrVal.MemberEnd() && s->value.IsInt()) mr.state  = s->value.GetInt();
          if(!mr.name.empty())
            def.mobRoutines.push_back(std::move(mr));
          }
        }
      if(auto it = wVal.FindMember("room_guilds"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& rgVal : it->value.GetArray()) {
          if(!rgVal.IsObject()) continue;
          WorldRoomGuildDef rg;
          rg.label          = strOf(rgVal, "label");
          if(auto g = rgVal.FindMember("guild");          g != rgVal.MemberEnd() && g->value.IsInt()) rg.guild          = g->value.GetInt();
          rg.conditionFlag  = strOf(rgVal, "condition_flag");
          if(auto e = rgVal.FindMember("expected_value"); e != rgVal.MemberEnd() && e->value.IsInt()) rg.expectedValue  = e->value.GetInt();
          rg.otherwiseLabel = strOf(rgVal, "otherwise_label");
          if(auto o = rgVal.FindMember("otherwise_guild"); o != rgVal.MemberEnd() && o->value.IsInt()) rg.otherwiseGuild = o->value.GetInt();
          if(!rg.label.empty() || !rg.otherwiseLabel.empty())
            def.roomGuilds.push_back(std::move(rg));
          }
        }
      if(auto it = wVal.FindMember("waypoints"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& wpVal : it->value.GetArray()) {
          if(!wpVal.IsObject()) continue;
          WorldWaypointDef wp;
          wp.name = strOf(wpVal, "name");
          if(auto p = wpVal.FindMember("pos"); p != wpVal.MemberEnd())
            readVec3(p->value, wp.pos);
          if(auto d = wpVal.FindMember("dir"); d != wpVal.MemberEnd())
            readVec3(d->value, wp.dir);
          if(auto fp = wpVal.FindMember("free_point"); fp != wpVal.MemberEnd() && fp->value.IsBool())
            wp.freePoint = fp->value.GetBool();
          if(!wp.name.empty())
            def.waypoints.push_back(std::move(wp));
          }
        }
      if(auto it = wVal.FindMember("zones"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& zVal : it->value.GetArray()) {
          if(!zVal.IsObject()) continue;
          WorldZoneDef z;
          z.id           = strOf(zVal, "id");
          z.name         = strOf(zVal, "name", z.id);
          z.shape        = strOf(zVal, "shape", "box");
          z.onEnterEvent = strOf(zVal, "on_enter_event");
          z.onExitEvent  = strOf(zVal, "on_exit_event");
          z.applyStatus  = strOf(zVal, "apply_status");
          if(auto rm = zVal.FindMember("remove_status_on_exit"); rm != zVal.MemberEnd() && rm->value.IsBool())
            z.removeStatusOnExit = rm->value.GetBool();
          if(auto c = zVal.FindMember("center"); c != zVal.MemberEnd())
            readVec3(c->value, z.center);
          if(auto h = zVal.FindMember("half_extents"); h != zVal.MemberEnd())
            readVec3(h->value, z.halfExtents);
          if(auto r = zVal.FindMember("radius"); r != zVal.MemberEnd() && r->value.IsNumber())
            z.radius = float(r->value.GetDouble());
          if(!z.id.empty())
            def.zones.push_back(std::move(z));
          }
        }
      if(auto it = wVal.FindMember("spawns"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& sVal : it->value.GetArray()) {
          if(!sVal.IsObject()) continue;
          WorldSpawnDef sp;
          sp.npcId    = strOf(sVal, "npc_id");
          sp.waypoint = strOf(sVal, "waypoint");
          if(auto p = sVal.FindMember("pos"); p != sVal.MemberEnd()) {
            Vec3f v{};
            if(readVec3(p->value, v))
              sp.pos = v;
            }
          if(auto y = sVal.FindMember("yaw"); y != sVal.MemberEnd() && y->value.IsNumber())
            sp.yaw = float(y->value.GetDouble());
          if(auto c = sVal.FindMember("count"); c != sVal.MemberEnd() && c->value.IsUint())
            sp.count = std::max(1u, c->value.GetUint());
          if(!sp.npcId.empty())
            def.spawns.push_back(std::move(sp));
          }
        }
      if(auto it = wVal.FindMember("mobs"); it != wVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& mVal : it->value.GetArray()) {
          if(!mVal.IsObject()) continue;
          WorldMobPlacementDef mp;
          mp.mobId = strOf(mVal, "mob_id");
          if(auto p = mVal.FindMember("pos"); p != mVal.MemberEnd())
            readVec3(p->value, mp.pos);
          if(auto y = mVal.FindMember("yaw"); y != mVal.MemberEnd() && y->value.IsNumber())
            mp.yaw = float(y->value.GetDouble());
          if(!mp.mobId.empty())
            def.mobs.push_back(std::move(mp));
          }
        }
      if(auto it = wVal.FindMember("water"); it != wVal.MemberEnd()) {
        const std::string wPrefix = "worlds[" + std::to_string(wIdx) + "].water";
        if(!it->value.IsObject()) {
          error = detail::formatWaterError(filePath, wPrefix, "must be an object");
          return false;
          }
        const auto& waterObj = it->value;
        if(auto bIt = waterObj.FindMember("bodies"); bIt != waterObj.MemberEnd()) {
          const std::string bodiesPrefix = wPrefix + ".bodies";
          if(!bIt->value.IsArray()) {
            error = detail::formatWaterError(filePath, bodiesPrefix, "must be an array");
            return false;
            }
          const auto arr = bIt->value.GetArray();
          if(arr.Size() > kMaxWaterBodiesPerWorld) {
            error = detail::formatWaterError(
                filePath, bodiesPrefix,
                "exceeds maximum count (" + std::to_string(kMaxWaterBodiesPerWorld) + ")");
            return false;
            }
          def.water.bodies.reserve(arr.Size());
          for(rapidjson::SizeType bIdx = 0; bIdx < arr.Size(); ++bIdx) {
            WaterBodyDef body{};
            const std::string elemPrefix = bodiesPrefix + "[" + std::to_string(bIdx) + "]";
            if(!detail::parseWaterBodyDef(&arr[bIdx], body, elemPrefix, filePath, error))
              return false;
            def.water.bodies.push_back(std::move(body));
            }
          }
        auto parsePorts = [&](const char* key, std::vector<WaterPortDef>& outPorts) -> bool {
          auto pIt = waterObj.FindMember(key);
          if(pIt == waterObj.MemberEnd())
            return true;
          const std::string portsPrefix = wPrefix + "." + key;
          if(!pIt->value.IsArray()) {
            error = detail::formatWaterError(filePath, portsPrefix, "must be an array");
            return false;
            }
          const auto arr = pIt->value.GetArray();
          const size_t maxCount = (std::string_view(key) == "sources")
              ? kMaxWaterSourcesPerWorld
              : kMaxWaterSinksPerWorld;
          if(arr.Size() > maxCount) {
            error = detail::formatWaterError(
                filePath, portsPrefix,
                "exceeds maximum count (" + std::to_string(maxCount) + ")");
            return false;
            }
          outPorts.reserve(arr.Size());
          for(rapidjson::SizeType pIdx = 0; pIdx < arr.Size(); ++pIdx) {
            WaterPortDef port{};
            const std::string elemPrefix = portsPrefix + "[" + std::to_string(pIdx) + "]";
            if(!detail::parseWaterPortDef(&arr[pIdx], port, elemPrefix, filePath, error))
              return false;
            outPorts.push_back(std::move(port));
            }
          return true;
          };
        if(!parsePorts("sources", def.water.sources) || !parsePorts("sinks", def.water.sinks))
          return false;
        if(!detail::validateWorldWaterDef(def.water, size_t(wIdx), filePath, error))
          return false;
        }
      if(auto it = wVal.FindMember("disabled"); it != wVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerWorld(std::move(def), error))
        return false;
      }
    }

  // --- npcs ---
  if(auto nIt = doc.FindMember("npcs"); nIt != doc.MemberEnd()) {
    if(!nIt->value.IsArray()) {
      error = "Field 'npcs' must be an array";
      return false;
      }
    for(const auto& nVal : nIt->value.GetArray()) {
      if(!nVal.IsObject()) {
        error = "NPC entry must be an object";
        return false;
        }
      NpcArchetypeDef def;
      def.ownerMod  = modId;
      def.id        = strOf(nVal, "id");
      def.name      = strOf(nVal, "name", def.id);
      def.model     = strOf(nVal, "model", strOf(nVal, "glb"));
      def.skeleton  = strOf(nVal, "skeleton");
      def.faction   = strOf(nVal, "faction");
      def.aiPersona = strOf(nVal, "ai_persona");
      def.combatProfile = strOf(nVal, "combat_profile");
      if(auto it = nVal.FindMember("is_monster"); it != nVal.MemberEnd() && it->value.IsBool())
        def.isMonster = it->value.GetBool();
      if(auto it = nVal.FindMember("is_boss"); it != nVal.MemberEnd() && it->value.IsBool())
        def.isBoss = it->value.GetBool();
      if(auto it = nVal.FindMember("guild"); it != nVal.MemberEnd()) {
        if(it->value.IsUint()) {
          def.guild = it->value.GetUint();
          if(def.guild >= 8) def.isMonster = true;
          } else if(it->value.IsString()) {
          const std::string_view g(it->value.GetString(), it->value.GetStringLength());
          if(g == "monster" || g == "beast") {
            def.guild     = 8;
            def.isMonster = true;
            } else {
            def.guild = 1;
            }
          }
        } else if(def.isMonster) {
        def.guild = 8;
        }
      if(auto it = nVal.FindMember("level"); it != nVal.MemberEnd() && it->value.IsInt())
        def.level = std::max(0, it->value.GetInt());
      if(auto it = nVal.FindMember("damage_type"); it != nVal.MemberEnd() && it->value.IsInt()) {
        def.damageType    = it->value.GetInt();
        def.hasDamageType = true;
        }
      if(auto it = nVal.FindMember("damage"); it != nVal.MemberEnd() && it->value.IsArray()) {
        def.hasDamage = true;
        for(rapidjson::SizeType k = 0; k < it->value.Size() && k < def.damage.size(); ++k) {
          if(it->value[k].IsInt())
            def.damage[k] = it->value[k].GetInt();
          }
        }
      if(auto it = nVal.FindMember("bodystate_interruptable_override"); it != nVal.MemberEnd() && it->value.IsInt())
        def.bodyStateInterruptableOverride = it->value.GetInt();
      if(auto it = nVal.FindMember("effect"); it != nVal.MemberEnd() && it->value.IsString())
        def.effect.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = nVal.FindMember("no_focus"); it != nVal.MemberEnd() && it->value.IsInt())
        def.noFocus = it->value.GetInt();
      if(auto it = nVal.FindMember("exp"); it != nVal.MemberEnd() && it->value.IsInt())
        def.exp = it->value.GetInt();
      if(auto it = nVal.FindMember("exp_next"); it != nVal.MemberEnd() && it->value.IsInt())
        def.expNext = it->value.GetInt();
      if(auto it = nVal.FindMember("lp"); it != nVal.MemberEnd() && it->value.IsInt())
        def.lp = it->value.GetInt();
      if(auto it = nVal.FindMember("fist_mode"); it != nVal.MemberEnd() && it->value.IsBool())
        def.fistMode = it->value.GetBool();
      if(auto it = nVal.FindMember("fight_mode_weapon"); it != nVal.MemberEnd() && it->value.IsString()) {
        std::string w(it->value.GetString(), it->value.GetStringLength());
        if(!w.empty() && w.find(':') == std::string::npos)
          w = modId + ":" + w;
        def.fightModeWeapon = std::move(w);
        }
      if(auto it = nVal.FindMember("attitude"); it != nVal.MemberEnd() && it->value.IsInt())
        def.attitude = it->value.GetInt();
      if(auto it = nVal.FindMember("temp_attitude"); it != nVal.MemberEnd() && it->value.IsInt())
        def.tempAttitude = it->value.GetInt();
      if(auto it = nVal.FindMember("ambient_inv"); it != nVal.MemberEnd() && it->value.IsBool())
        def.ambientInv = it->value.GetBool();
      if(auto it = nVal.FindMember("fight_tactic"); it != nVal.MemberEnd() && it->value.IsInt())
        def.fightTactic = it->value.GetInt();
      if(auto it = nVal.FindMember("npc_id"); it != nVal.MemberEnd() && it->value.IsInt())
        def.npcId = it->value.GetInt();
      if(auto it = nVal.FindMember("npc_type"); it != nVal.MemberEnd() && it->value.IsInt())
        def.npcType = it->value.GetInt();
      if(auto it = nVal.FindMember("flags"); it != nVal.MemberEnd() && it->value.IsInt())
        def.flags = it->value.GetInt();
      if(auto it = nVal.FindMember("voice"); it != nVal.MemberEnd() && it->value.IsInt())
        def.voice = it->value.GetInt();
      if(auto it = nVal.FindMember("senses"); it != nVal.MemberEnd() && it->value.IsInt()) {
        def.senses    = it->value.GetInt();
        def.hasSenses = true;
        }
      if(auto it = nVal.FindMember("senses_range"); it != nVal.MemberEnd() && it->value.IsInt())
        def.sensesRange = it->value.GetInt();
      if(auto it = nVal.FindMember("daily_routine"); it != nVal.MemberEnd() && it->value.IsString())
        def.dailyRoutine.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = nVal.FindMember("start_aistate"); it != nVal.MemberEnd() && it->value.IsString())
        def.startAiState.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = nVal.FindMember("visual"); it != nVal.MemberEnd() && it->value.IsObject()) {
        const auto& v = it->value;
        def.visual.hasVisual = true;
        def.visual.bodyMesh  = strOf(v, "body_mesh");
        if(auto x = v.FindMember("body_tex");       x != v.MemberEnd() && x->value.IsInt())    def.visual.bodyTex      = x->value.GetInt();
        if(auto x = v.FindMember("body_tex_color"); x != v.MemberEnd() && x->value.IsInt())    def.visual.bodyTexColor = x->value.GetInt();
        def.visual.headMesh  = strOf(v, "head_mesh");
        if(auto x = v.FindMember("head_tex");       x != v.MemberEnd() && x->value.IsInt())    def.visual.headTex      = x->value.GetInt();
        if(auto x = v.FindMember("teeth_tex");      x != v.MemberEnd() && x->value.IsInt())    def.visual.teethTex     = x->value.GetInt();
        if(auto x = v.FindMember("fatness");        x != v.MemberEnd() && x->value.IsNumber()) def.visual.fatness      = float(x->value.GetDouble());
        if(auto x = v.FindMember("scale");          x != v.MemberEnd()) {
          Vec3f sc{1.f, 1.f, 1.f};
          if(readVec3(x->value, sc)) {
            def.visual.scale    = sc;
            def.visual.hasScale = true;
            }
          }
        if(auto x = v.FindMember("overlays"); x != v.MemberEnd() && x->value.IsArray()) {
          for(const auto& ov : x->value.GetArray()) {
            if(ov.IsString() && ov.GetStringLength() > 0)
              def.visual.overlays.emplace_back(ov.GetString(), ov.GetStringLength());
            }
          }
        }
      if(auto it = nVal.FindMember("hitchance"); it != nVal.MemberEnd() && it->value.IsObject()) {
        const auto& hc = it->value;
        def.hasHitChance = true;
        if(auto x = hc.FindMember("1h");   x != hc.MemberEnd() && x->value.IsInt()) def.hitChance[0] = x->value.GetInt();
        if(auto x = hc.FindMember("2h");   x != hc.MemberEnd() && x->value.IsInt()) def.hitChance[1] = x->value.GetInt();
        if(auto x = hc.FindMember("bow");  x != hc.MemberEnd() && x->value.IsInt()) def.hitChance[2] = x->value.GetInt();
        if(auto x = hc.FindMember("cbow"); x != hc.MemberEnd() && x->value.IsInt()) def.hitChance[3] = x->value.GetInt();
        }
      if(auto it = nVal.FindMember("talents"); it != nVal.MemberEnd() && it->value.IsObject()) {
        for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
          if(m->value.IsInt()) {
            try {
              const int32_t idx = std::stoi(std::string(m->name.GetString(), m->name.GetStringLength()));
              def.talents[idx] = m->value.GetInt();
              } catch(...) {}
            }
          }
        }
      if(auto it = nVal.FindMember("aivar"); it != nVal.MemberEnd() && it->value.IsObject()) {
        for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
          if(m->value.IsInt()) {
            try {
              const int32_t idx = std::stoi(std::string(m->name.GetString(), m->name.GetStringLength()));
              def.aivar[idx] = m->value.GetInt();
              } catch(...) {}
            }
          }
        }
      if(auto it = nVal.FindMember("attrs"); it != nVal.MemberEnd() && it->value.IsObject()) {
        def.hasAttrs = true;
        for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
          if(m->value.IsInt())
            def.attrs[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
          }
        if(def.attrs.count("hp") && !def.attrs.count("hp_max"))
          def.attrs["hp_max"] = def.attrs["hp"];
        if(def.attrs.count("mana") && !def.attrs.count("mana_max"))
          def.attrs["mana_max"] = def.attrs["mana"];
        }
      if(auto it = nVal.FindMember("protections"); it != nVal.MemberEnd() && it->value.IsObject()) {
        for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
          if(m->value.IsInt())
            def.protections[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
          }
        }
      if(auto it = nVal.FindMember("equipment"); it != nVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& eq : it->value.GetArray()) {
          if(eq.IsString() && eq.GetStringLength() > 0)
            def.equipment.emplace_back(eq.GetString(), eq.GetStringLength());
          }
        }
      if(auto it = nVal.FindMember("inventory"); it != nVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& inv : it->value.GetArray()) {
          if(!inv.IsObject()) continue;
          NpcInventoryEntry e;
          e.itemId = strOf(inv, "item_id", strOf(inv, "item"));
          if(auto c = inv.FindMember("count"); c != inv.MemberEnd() && c->value.IsUint())
            e.count = std::max(1u, c->value.GetUint());
          if(!e.itemId.empty())
            def.inventory.push_back(std::move(e));
          }
        }
      if(auto it = nVal.FindMember("routine"); it != nVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& step : it->value.GetArray()) {
          if(!step.IsObject()) continue;
          NpcRoutineStep rs;
          if(auto h = step.FindMember("hour"); h != step.MemberEnd() && h->value.IsInt())
            rs.hour = h->value.GetInt();
          if(auto mn = step.FindMember("minute"); mn != step.MemberEnd() && mn->value.IsInt())
            rs.minute = mn->value.GetInt();
          rs.waypoint = strOf(step, "waypoint");
          rs.activity = strOf(step, "activity", "stand");
          def.routine.push_back(std::move(rs));
          }
        }
      if(auto it = nVal.FindMember("loot_table"); it != nVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& lt : it->value.GetArray()) {
          if(!lt.IsObject()) continue;
          NpcLootEntry le;
          le.itemId = strOf(lt, "item_id", strOf(lt, "item"));
          if(auto c = lt.FindMember("count"); c != lt.MemberEnd() && c->value.IsUint())
            le.count = std::max(1u, c->value.GetUint());
          if(auto ch = lt.FindMember("chance"); ch != lt.MemberEnd() && ch->value.IsNumber())
            le.chance = std::clamp(float(ch->value.GetDouble()), 0.f, 1.f);
          if(!le.itemId.empty())
            def.lootTable.push_back(std::move(le));
          }
        }
      if(auto it = nVal.FindMember("disabled"); it != nVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto rtIt = nVal.FindMember("runtime_id"); rtIt != nVal.MemberEnd()) {
        if(modId != "base_gothic") {
          error = "Only 'base_gothic' may specify explicit runtime_id for NPC '" + def.id + "'";
          return false;
          }
        if(!rtIt->value.IsUint()) {
          error = "NPC 'runtime_id' must be an unsigned integer for '" + def.id + "'";
          return false;
          }
        const uint32_t fixedId = rtIt->value.GetUint();
        const std::string npcId = def.id;
        if(!registerStockNpc(npcId, fixedId, std::move(def), error))
          return false;
        } else if(!registerNpc(std::move(def), error)) {
        return false;
        }
      }
    }

  // --- mobs ---
  if(auto mIt = doc.FindMember("mobs"); mIt != doc.MemberEnd()) {
    if(!mIt->value.IsArray()) {
      error = "Field 'mobs' must be an array";
      return false;
      }
    for(const auto& mVal : mIt->value.GetArray()) {
      if(!mVal.IsObject()) {
        error = "Mob entry must be an object";
        return false;
        }
      MobDef def;
      def.ownerMod      = modId;
      def.id            = strOf(mVal, "id");
      def.name          = strOf(mVal, "name", def.id);
      def.scheme        = strOf(mVal, "scheme", "MOBINTER");
      def.visual        = strOf(mVal, "visual");
      def.keyItem       = strOf(mVal, "key_item");
      def.pickLockCombo = strOf(mVal, "pick_lock_combo");
      def.onUseEvent    = strOf(mVal, "on_use_event");
      if(auto it = mVal.FindMember("locked"); it != mVal.MemberEnd() && it->value.IsBool())
        def.locked = it->value.GetBool();
      if(auto it = mVal.FindMember("loot"); it != mVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& lt : it->value.GetArray()) {
          if(!lt.IsObject()) continue;
          NpcInventoryEntry e;
          e.itemId = strOf(lt, "item_id", strOf(lt, "item"));
          if(auto c = lt.FindMember("count"); c != lt.MemberEnd() && c->value.IsUint())
            e.count = std::max(1u, c->value.GetUint());
          if(!e.itemId.empty())
            def.loot.push_back(std::move(e));
          }
        }
      if(auto it = mVal.FindMember("disabled"); it != mVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(!registerMob(std::move(def), error))
        return false;
      }
    }

  // --- spells ---
  if(auto sIt = doc.FindMember("spells"); sIt != doc.MemberEnd()) {
    if(!sIt->value.IsArray()) {
      error = "Field 'spells' must be an array";
      return false;
      }
    for(const auto& sVal : sIt->value.GetArray()) {
      if(!sVal.IsObject()) {
        error = "Spell entry must be an object";
        return false;
        }
      SpellDef def;
      def.ownerMod    = modId;
      def.id          = strOf(sVal, "id");
      def.name        = strOf(sVal, "name", def.id);
      def.description = strOf(sVal, "description");
      def.targetMode  = strOf(sVal, "target_mode", "target");
      if(auto it = sVal.FindMember("damage_type"); it != sVal.MemberEnd()) {
        if(!parseSpellDamageType(it->value, def, error))
          return false;
        }
      def.vfx         = strOf(sVal, "vfx");
      def.sfx         = strOf(sVal, "sfx");
      def.onCastHook  = strOf(sVal, "on_cast_hook");
      def.applyStatus = strOf(sVal, "apply_status");
      if(auto it = sVal.FindMember("cost_mana"); it != sVal.MemberEnd() && it->value.IsInt())
        def.costMana = std::max(0, it->value.GetInt());
      if(auto it = sVal.FindMember("cost_stamina"); it != sVal.MemberEnd() && it->value.IsInt())
        def.costStamina = std::max(0, it->value.GetInt());
      if(auto it = sVal.FindMember("cooldown_ms"); it != sVal.MemberEnd() && it->value.IsUint())
        def.cooldownMs = it->value.GetUint();
      if(auto it = sVal.FindMember("projectile_speed"); it != sVal.MemberEnd() && it->value.IsNumber())
        def.projectileSpeed = float(it->value.GetDouble());
      if(auto it = sVal.FindMember("range"); it != sVal.MemberEnd() && it->value.IsNumber())
        def.range = float(it->value.GetDouble());
      if(auto it = sVal.FindMember("damage"); it != sVal.MemberEnd() && it->value.IsInt())
        def.damage = it->value.GetInt();
      if(auto it = sVal.FindMember("disabled"); it != sVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      if(auto it = sVal.FindMember("spell_type"); it != sVal.MemberEnd()) {
        if(it->value.IsString())
          def.spellType = detail::toLowerAscii(std::string_view(it->value.GetString(), it->value.GetStringLength()));
        else if(it->value.IsInt()) {
          const int32_t st = it->value.GetInt();
          def.spellType = (st == 0) ? "good" : (st == 1 ? "neutral" : "bad");
          }
        }
      if(auto it = sVal.FindMember("target_collect_algo"); it != sVal.MemberEnd() && it->value.IsInt())
        def.targetCollectAlgo = it->value.GetInt();
      if(auto it = sVal.FindMember("target_collect_type"); it != sVal.MemberEnd() && it->value.IsInt())
        def.targetCollectType = it->value.GetInt();
      if(auto it = sVal.FindMember("target_collect_azi"); it != sVal.MemberEnd() && it->value.IsInt())
        def.targetCollectAzi = it->value.GetInt();
      if(auto it = sVal.FindMember("target_collect_elev"); it != sVal.MemberEnd() && it->value.IsInt())
        def.targetCollectElev = it->value.GetInt();
      if(auto it = sVal.FindMember("time_per_mana"); it != sVal.MemberEnd() && it->value.IsNumber())
        def.timePerMana = float(it->value.GetDouble());
      if(auto it = sVal.FindMember("is_multi_effect"); it != sVal.MemberEnd()) {
        if(it->value.IsBool()) def.isMultiEffect = it->value.GetBool();
        else if(it->value.IsInt()) def.isMultiEffect = (it->value.GetInt() != 0);
        }
      if(auto it = sVal.FindMember("can_turn_during_invest"); it != sVal.MemberEnd()) {
        if(it->value.IsBool()) def.canTurnDuringInvest = it->value.GetBool();
        else if(it->value.IsInt()) def.canTurnDuringInvest = (it->value.GetInt() != 0);
        }
      if(auto it = sVal.FindMember("can_change_target_during_invest"); it != sVal.MemberEnd()) {
        if(it->value.IsBool()) def.canChangeTargetDuringInvest = it->value.GetBool();
        else if(it->value.IsInt()) def.canChangeTargetDuringInvest = (it->value.GetInt() != 0);
        }
      if(auto it = sVal.FindMember("payment_mode"); it != sVal.MemberEnd() && it->value.IsString())
        def.paymentMode.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = sVal.FindMember("pre_cast_mode"); it != sVal.MemberEnd() && it->value.IsString())
        def.preCastMode.assign(it->value.GetString(), it->value.GetStringLength());
      if(auto it = sVal.FindMember("is_charge"); it != sVal.MemberEnd() && it->value.IsBool())
        def.isCharge = it->value.GetBool();
      if(auto it = sVal.FindMember("mana_per_level"); it != sVal.MemberEnd() && it->value.IsInt())
        def.manaPerLevel = std::max(0, it->value.GetInt());
      if(auto it = sVal.FindMember("scroll_mana_cost"); it != sVal.MemberEnd() && it->value.IsInt())
        def.scrollManaCost = std::max(0, it->value.GetInt());
      def.castAnim         = strOf(sVal, "cast_anim");
      if(auto it = sVal.FindMember("flags"); it != sVal.MemberEnd() && it->value.IsUint())
        def.flags = it->value.GetUint();
      def.effectKind       = strOf(sVal, "effect_kind", "damage");
      if(auto it = sVal.FindMember("heal_amount"); it != sVal.MemberEnd() && it->value.IsInt())
        def.healAmount = it->value.GetInt();
      if(auto it = sVal.FindMember("summon"); it != sVal.MemberEnd()) {
        if(!it->value.IsObject()) {
          error = "Spell '" + def.id + "' field 'summon' must be an object";
          return false;
          }
        SpellSummonDef sm;
        sm.heroNpc        = strOf(it->value, "hero_npc");
        sm.npcNpc         = strOf(it->value, "npc_npc");
        if(auto c = it->value.FindMember("count"); c != it->value.MemberEnd() && c->value.IsUint())
          sm.count = std::max(1u, c->value.GetUint());
        if(auto lt = it->value.FindMember("lifetime_ms"); lt != it->value.MemberEnd() && lt->value.IsUint())
          sm.lifetimeMs = lt->value.GetUint();
        if(auto r = it->value.FindMember("radius_cm"); r != it->value.MemberEnd() && r->value.IsNumber())
          sm.radiusCm = float(r->value.GetDouble());
        sm.selectionOrder = strOf(it->value, "selection_order", "after");
        def.summon        = std::move(sm);
        }
      def.transformNpc     = strOf(sVal, "transform_npc");
      def.teleportWaypoint = strOf(sVal, "teleport_waypoint");
      def.worldId          = strOf(sVal, "world_id");
      def.lightPreset      = strOf(sVal, "light_preset");
      def.victimStatus     = strOf(sVal, "victim_status");
      if(auto it = sVal.FindMember("collision"); it != sVal.MemberEnd()) {
        if(!parseSpellCollisionObj(it->value, def.collision, error))
          return false;
        }
      def.onManaScript     = strOf(sVal, "on_mana_script");
      def.onExecuteScript  = strOf(sVal, "on_execute_script");
      if(auto rtIt = sVal.FindMember("runtime_id"); rtIt != sVal.MemberEnd()) {
        if(modId != "base_gothic") {
          error = "Only 'base_gothic' may specify explicit runtime_id for spell '" + def.id + "'";
          return false;
          }
        if(!rtIt->value.IsInt()) {
          error = "Spell 'runtime_id' must be an integer for '" + def.id + "'";
          return false;
          }
        const int32_t fixedId = rtIt->value.GetInt();
        const std::string spellId = def.id;
        if(!registerStockSpell(spellId, fixedId, std::move(def), error))
          return false;
        } else if(!registerSpell(std::move(def), error)) {
        return false;
        }
      }
    }

  // --- statuses ---
  if(auto stIt = doc.FindMember("statuses"); stIt != doc.MemberEnd()) {
    if(!stIt->value.IsArray()) {
      error = "Field 'statuses' must be an array";
      return false;
      }
    for(const auto& stVal : stIt->value.GetArray()) {
      if(!stVal.IsObject()) {
        error = "Status effect entry must be an object";
        return false;
        }
      StatusEffectDef def;
      def.ownerMod             = modId;
      def.spec.id              = strOf(stVal, "id");
      def.name                 = strOf(stVal, "name", def.spec.id);
      def.description          = strOf(stVal, "description");
      def.spec.tags            = readJsonTagMask(stVal, "tags");
      def.spec.dispelsTags     = readJsonTagMask(stVal, "dispels_tags");
      def.spec.blockedByTags   = readJsonTagMask(stVal, "blocked_by_tags");
      if(auto it = stVal.FindMember("stack_policy"); it != stVal.MemberEnd() && it->value.IsString())
        def.spec.stackPolicy = static_cast<uint8_t>(parseStatusStackPolicy(std::string_view(it->value.GetString(), it->value.GetStringLength())));
      if(auto it = stVal.FindMember("max_stacks"); it != stVal.MemberEnd() && it->value.IsUint())
        def.spec.maxStacks = static_cast<uint16_t>(std::clamp(it->value.GetUint(), 1u, 1000u));
      if(auto it = stVal.FindMember("duration_ms"); it != stVal.MemberEnd() && it->value.IsUint64())
        def.spec.durationMs = it->value.GetUint64();
      if(auto it = stVal.FindMember("tick_interval_ms"); it != stVal.MemberEnd() && it->value.IsUint64())
        def.spec.tickIntervalMs = it->value.GetUint64();
      if(auto it = stVal.FindMember("magnitude"); it != stVal.MemberEnd() && it->value.IsNumber()) {
        const double m = it->value.GetDouble();
        if(std::isfinite(m) && m > 0.0)
          def.spec.magnitude = static_cast<float>(m);
        }
      if(auto mIt = stVal.FindMember("modifiers"); mIt != stVal.MemberEnd() && mIt->value.IsObject()) {
        const auto& mObj = mIt->value;
        if(auto it = mObj.FindMember("damage_outgoing_scale"); it != mObj.MemberEnd() && it->value.IsNumber())
          def.spec.damageOutgoingScale = static_cast<float>(it->value.GetDouble());
        if(auto it = mObj.FindMember("damage_incoming_scale"); it != mObj.MemberEnd() && it->value.IsNumber())
          def.spec.damageIncomingScale = static_cast<float>(it->value.GetDouble());
        if(auto it = mObj.FindMember("move_speed_scale"); it != mObj.MemberEnd() && it->value.IsNumber())
          def.spec.moveSpeedScale = static_cast<float>(it->value.GetDouble());
        if(auto it = mObj.FindMember("stamina_regen_scale"); it != mObj.MemberEnd() && it->value.IsNumber())
          def.spec.staminaRegenScale = static_cast<float>(it->value.GetDouble());
        if(auto it = mObj.FindMember("armor_flat"); it != mObj.MemberEnd() && it->value.IsInt())
          def.spec.armorFlat = it->value.GetInt();
        if(auto it = mObj.FindMember("hp_tick_delta"); it != mObj.MemberEnd() && it->value.IsInt())
          def.spec.hpTickDelta = it->value.GetInt();
        if(auto it = mObj.FindMember("mana_tick_delta"); it != mObj.MemberEnd() && it->value.IsInt())
          def.spec.manaTickDelta = it->value.GetInt();
        }
      if(auto it = stVal.FindMember("disabled"); it != stVal.MemberEnd() && it->value.IsBool())
        def.disabled = it->value.GetBool();
      def.spec.vfx         = strOf(stVal, "vfx");
      def.spec.sfx         = strOf(stVal, "sfx");
      def.spec.aiStateHint = strOf(stVal, "ai_state_hint");
      def.spec.controlFlag = strOf(stVal, "control_flag", "none");
      def.spec.damageType  = strOf(stVal, "damage_type");
      if(auto it = stVal.FindMember("immune_guilds"); it != stVal.MemberEnd() && it->value.IsArray()) {
        for(const auto& g : it->value.GetArray()) {
          if(g.IsUint())
            def.spec.immuneGuilds.push_back(g.GetUint());
          }
        }
      if(!registerStatusEffect(std::move(def), error))
        return false;
      }
    }

  // --- rules ---
  if(auto rIt = doc.FindMember("rules"); rIt != doc.MemberEnd()) {
    if(!rIt->value.IsObject()) {
      error = "Field 'rules' must be an object";
      return false;
      }
    const auto& rVal = rIt->value;
    RulesDef def = hasRulesDef ? activeRulesDef : RulesDef{};
    def.ownerMod = modId;
    if(auto it = rVal.FindMember("id"); it != rVal.MemberEnd() && it->value.IsString())
      def.id.assign(it->value.GetString(), it->value.GetStringLength());
    else
      def.id.clear();
    if(auto it = rVal.FindMember("start_attrs"); it != rVal.MemberEnd() && it->value.IsObject()) {
      def.hasStartAttrs = true;
      for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
        if(m->value.IsInt())
          def.startAttrs[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
        }
      }
    if(auto it = rVal.FindMember("max_attrs"); it != rVal.MemberEnd() && it->value.IsObject()) {
      for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
        if(m->value.IsInt())
          def.maxAttrs[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
        }
      }
    if(auto it = rVal.FindMember("xp_thresholds"); it != rVal.MemberEnd() && it->value.IsArray()) {
      def.xpThresholds.clear();
      for(const auto& x : it->value.GetArray()) {
        if(x.IsInt() && (x.GetInt() > 0 || (def.xpThresholds.empty() && x.GetInt() == 0)))
          def.xpThresholds.push_back(x.GetInt());
        }
      }
    if(auto it = rVal.FindMember("xp_base"); it != rVal.MemberEnd() && it->value.IsInt())
      def.xpBase = std::max(1, it->value.GetInt());
    if(auto it = rVal.FindMember("xp_step"); it != rVal.MemberEnd() && it->value.IsInt())
      def.xpStep = std::max(0, it->value.GetInt());
    if(auto it = rVal.FindMember("lp_per_level"); it != rVal.MemberEnd() && it->value.IsInt()) {
      def.lpPerLevel = std::max(0, it->value.GetInt());
      def.progression.lpPerLevel = def.lpPerLevel;
      }
    if(auto it = rVal.FindMember("hp_per_level"); it != rVal.MemberEnd() && it->value.IsInt()) {
      def.hpPerLevel = std::max(0, it->value.GetInt());
      def.progression.hpPerLevel = def.hpPerLevel;
      }
    if(auto it = rVal.FindMember("combat"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& c = it->value;
      if(auto b = c.FindMember("stamina");  b != c.MemberEnd() && b->value.IsBool()) def.combat.stamina  = b->value.GetBool();
      if(auto b = c.FindMember("dodge");    b != c.MemberEnd() && b->value.IsBool()) def.combat.dodge    = b->value.GetBool();
      if(auto b = c.FindMember("parry");    b != c.MemberEnd() && b->value.IsBool()) def.combat.parry    = b->value.GetBool();
      if(auto b = c.FindMember("posture");  b != c.MemberEnd() && b->value.IsBool()) def.combat.posture  = b->value.GetBool();
      if(auto b = c.FindMember("backstab"); b != c.MemberEnd() && b->value.IsBool()) def.combat.backstab = b->value.GetBool();
      if(auto b = c.FindMember("charge");   b != c.MemberEnd() && b->value.IsBool()) def.combat.charge   = b->value.GetBool();
      }
    if(auto it = rVal.FindMember("trade_multiplier"); it != rVal.MemberEnd() && it->value.IsNumber())
      def.syncTradeSellMultiplier(std::clamp(float(it->value.GetDouble()), 0.01f, 10.f));
    if(auto it = rVal.FindMember("fall_damage_threshold"); it != rVal.MemberEnd() && it->value.IsNumber())
      def.fallDamageThreshold = std::max(100.f, float(it->value.GetDouble()));
    if(auto it = rVal.FindMember("hud_preset"); it != rVal.MemberEnd() && it->value.IsString())
      def.hudPreset.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = rVal.FindMember("combat_formula"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& cf = it->value;
      if(auto v = cf.FindMember("mode");                   v != cf.MemberEnd() && v->value.IsString()) {
        def.combatFormula.mode.assign(v->value.GetString(), v->value.GetStringLength());
        if(def.combatFormula.mode == "gothic2")
          def.combatFormula.useLegacyHitScaling = true;
        }
      if(auto v = cf.FindMember("use_legacy_hit_scaling"); v != cf.MemberEnd() && v->value.IsBool())
        def.combatFormula.useLegacyHitScaling = v->value.GetBool();
      if(auto v = cf.FindMember("min_damage");             v != cf.MemberEnd() && v->value.IsInt())    def.combatFormula.minDamage = std::max(0, v->value.GetInt());
      if(auto v = cf.FindMember("non_crit_divisor");       v != cf.MemberEnd() && v->value.IsInt())    def.combatFormula.nonCritDivisor = std::max(1, v->value.GetInt());
      if(auto v = cf.FindMember("monsters_always_crit");   v != cf.MemberEnd() && v->value.IsBool())   def.combatFormula.monstersAlwaysCrit = v->value.GetBool();
      if(auto v = cf.FindMember("use_talent_crit_roll");   v != cf.MemberEnd() && v->value.IsBool())   def.combatFormula.useTalentCritRoll = v->value.GetBool();
      if(auto v = cf.FindMember("ranged_chance_min_dist"); v != cf.MemberEnd() && v->value.IsNumber()) def.combatFormula.rangedChanceMinDist = float(v->value.GetDouble());
      if(auto v = cf.FindMember("ranged_chance_max_dist"); v != cf.MemberEnd() && v->value.IsNumber()) def.combatFormula.rangedChanceMaxDist = float(v->value.GetDouble());
      if(auto v = cf.FindMember("max_magic_range");        v != cf.MemberEnd() && v->value.IsNumber()) def.combatFormula.maxMagicRange = float(v->value.GetDouble());
      if(auto v = cf.FindMember("melee_mult_min");         v != cf.MemberEnd() && v->value.IsNumber()) def.combatFormula.meleeMultMin = float(v->value.GetDouble());
      if(auto v = cf.FindMember("melee_mult_max");         v != cf.MemberEnd() && v->value.IsNumber()) def.combatFormula.meleeMultMax = float(v->value.GetDouble());
      if(auto v = cf.FindMember("melee_mult_cleave_decay"); v != cf.MemberEnd() && v->value.IsNumber()) def.combatFormula.meleeMultCleaveDecay = float(v->value.GetDouble());
      if(auto v = cf.FindMember("attack_finish_distance"); v != cf.MemberEnd() && v->value.IsNumber()) def.combatFormula.attackFinishDistance = std::max(0.f, float(v->value.GetDouble()));
      if(auto v = cf.FindMember("default_fall_gravity");   v != cf.MemberEnd() && v->value.IsNumber()) def.combatFormula.defaultFallGravity = float(v->value.GetDouble());
      }
    if(auto it = rVal.FindMember("progression"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& pr = it->value;
      if(auto v = pr.FindMember("mode");              v != pr.MemberEnd() && v->value.IsString()) def.progression.mode.assign(v->value.GetString(), v->value.GetStringLength());
      if(auto v = pr.FindMember("allow_level_zero");  v != pr.MemberEnd() && v->value.IsBool())   def.progression.allowLevelZero = v->value.GetBool();
      if(auto v = pr.FindMember("xp_per_victory");    v != pr.MemberEnd() && v->value.IsInt())    def.progression.xpPerVictory = std::max(0, v->value.GetInt());
      if(auto v = pr.FindMember("xp_per_level_step"); v != pr.MemberEnd() && v->value.IsInt())    def.progression.xpPerLevelStep = std::max(1, v->value.GetInt());
      if(auto v = pr.FindMember("lp_per_level");      v != pr.MemberEnd() && v->value.IsInt()) {
        def.progression.lpPerLevel = std::max(0, v->value.GetInt());
        def.lpPerLevel             = def.progression.lpPerLevel;
        }
      if(auto v = pr.FindMember("hp_per_level");      v != pr.MemberEnd() && v->value.IsInt()) {
        def.progression.hpPerLevel = std::max(0, v->value.GetInt());
        def.hpPerLevel             = def.progression.hpPerLevel;
        }
      if(auto v = pr.FindMember("level_up_sfx");      v != pr.MemberEnd() && v->value.IsString()) def.progression.levelUpSfx.assign(v->value.GetString(), v->value.GetStringLength());
      if(auto v = pr.FindMember("fixed_talent_fallback_cost"); v != pr.MemberEnd() && v->value.IsInt())
        def.progression.fixedTalentFallbackCost = std::max(0, v->value.GetInt());
      auto parseBrackets = [](const rapidjson::Value& arr, std::vector<LearnBracket>& out) -> bool {
        if(!arr.IsArray())
          return false;
        out.clear();
        for(const auto& item : arr.GetArray()) {
          if(!item.IsObject())
            return false;
          LearnBracket br;
          if(auto u = item.FindMember("up_to"); u != item.MemberEnd() && u->value.IsInt())
            br.upTo = u->value.GetInt();
          if(auto c = item.FindMember("lp_cost"); c != item.MemberEnd() && c->value.IsInt())
            br.lpCost = std::max(0, c->value.GetInt());
          out.push_back(br);
          }
        return true;
        };
      if(auto v = pr.FindMember("attr_learn_brackets"); v != pr.MemberEnd() && v->value.IsObject()) {
        for(auto m = v->value.MemberBegin(); m != v->value.MemberEnd(); ++m) {
          std::vector<LearnBracket> brackets;
          if(!parseBrackets(m->value, brackets)) {
            error = "Field 'rules.progression.attr_learn_brackets' entries must be arrays of bracket objects";
            return false;
            }
          def.progression.attrLearnBrackets[std::string(m->name.GetString(), m->name.GetStringLength())] = std::move(brackets);
          }
        }
      if(auto v = pr.FindMember("combat_talent_learn_brackets"); v != pr.MemberEnd()) {
        if(!parseBrackets(v->value, def.progression.combatTalentLearnBrackets)) {
          error = "Field 'rules.progression.combat_talent_learn_brackets' must be an array of bracket objects";
          return false;
          }
        }
      if(auto v = pr.FindMember("fixed_talent_costs"); v != pr.MemberEnd() && v->value.IsObject()) {
        for(auto m = v->value.MemberBegin(); m != v->value.MemberEnd(); ++m) {
          if(!m->value.IsArray()) {
            error = "Field 'rules.progression.fixed_talent_costs' entries must be int arrays";
            return false;
            }
          std::vector<int32_t> costs;
          for(const auto& c : m->value.GetArray()) {
            if(c.IsInt())
              costs.push_back(std::max(0, c.GetInt()));
            }
          def.progression.fixedTalentCosts[std::string(m->name.GetString(), m->name.GetStringLength())] = std::move(costs);
          }
        }
      }
    if(auto it = rVal.FindMember("trade"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& tr = it->value;
      if(auto v = tr.FindMember("buy_multiplier");  v != tr.MemberEnd() && v->value.IsNumber())
        def.trade.buyMultiplier = std::clamp(float(v->value.GetDouble()), 0.0f, 10.f);
      if(auto v = tr.FindMember("sell_multiplier"); v != tr.MemberEnd() && v->value.IsNumber())
        def.syncTradeSellMultiplier(std::clamp(float(v->value.GetDouble()), 0.01f, 10.f));
      if(auto v = tr.FindMember("currency_item"); v != tr.MemberEnd()) {
        if(!v->value.IsString() || v->value.GetStringLength() == 0) {
          error = "trade.currency_item must be a non-empty item ID";
          return false;
          }
        def.trade.currencyItem.assign(v->value.GetString(), v->value.GetStringLength());
        }
      }
    if(auto it = rVal.FindMember("crime"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& cr = it->value;
      if(auto v = cr.FindMember("perception_distances"); v != cr.MemberEnd() && v->value.IsObject()) {
        const auto& pd = v->value;
        if(auto x = pd.FindMember("dialog");             x != pd.MemberEnd() && x->value.IsNumber()) def.crime.perceptionDistances.dialog = float(x->value.GetDouble());
        if(auto x = pd.FindMember("height");             x != pd.MemberEnd() && x->value.IsNumber()) def.crime.perceptionDistances.height = float(x->value.GetDouble());
        if(auto x = pd.FindMember("indoor_height");      x != pd.MemberEnd() && x->value.IsNumber()) def.crime.perceptionDistances.indoorHeight = float(x->value.GetDouble());
        if(auto x = pd.FindMember("intermediate");       x != pd.MemberEnd() && x->value.IsNumber()) def.crime.perceptionDistances.intermediate = float(x->value.GetDouble());
        if(auto x = pd.FindMember("active_max");         x != pd.MemberEnd() && x->value.IsNumber()) def.crime.perceptionDistances.activeMax = float(x->value.GetDouble());
        if(auto x = pd.FindMember("monster_active_max"); x != pd.MemberEnd() && x->value.IsNumber()) def.crime.perceptionDistances.monsterActiveMax = float(x->value.GetDouble());
        }
      if(auto it = cr.FindMember("protected_animals"); it != cr.MemberEnd() &&
         !detail::readProtectedAnimals(it->value, def.crime.protectedAnimals, error))
        return false;
      if(auto v = cr.FindMember("crime_expire_days"); v != cr.MemberEnd() && v->value.IsInt())
        def.crime.crimeExpireDays = std::max(0, v->value.GetInt());
      if(auto v = cr.FindMember("bothered_by_weapon_ignore_friendly"); v != cr.MemberEnd() && v->value.IsBool())
        def.crime.botheredByWeaponIgnoreFriendly = v->value.GetBool();
      if(auto v = cr.FindMember("witness_exempt_guilds"); v != cr.MemberEnd() && v->value.IsArray()) {
        def.crime.hasWitnessExemptGuilds = true;
        def.crime.witnessExemptGuilds.clear();
        for(const auto& g : v->value.GetArray()) {
          if(g.IsInt())
            def.crime.witnessExemptGuilds.push_back(g.GetInt());
          }
        }
      if(auto v = cr.FindMember("jurisdictions"); v != cr.MemberEnd() && v->value.IsObject()) {
        for(auto m = v->value.MemberBegin(); m != v->value.MemberEnd(); ++m) {
          if(!m->value.IsObject())
            continue;
          JurisdictionRulesDef jr;
          if(auto g = m->value.FindMember("guilds"); g != m->value.MemberEnd() && g->value.IsArray()) {
            for(const auto& item : g->value.GetArray()) {
              if(item.IsInt())
                jr.guilds.push_back(item.GetInt());
              }
            }
          if(auto nt = m->value.FindMember("npc_types"); nt != m->value.MemberEnd() && nt->value.IsArray()) {
            for(const auto& item : nt->value.GetArray()) {
              if(item.IsString())
                jr.npcTypes.emplace_back(item.GetString(), item.GetStringLength());
              }
            }
          if(auto s = m->value.FindMember("check_symbol"); s != m->value.MemberEnd() && s->value.IsString())
            jr.checkSymbol.assign(s->value.GetString(), s->value.GetStringLength());
          if(auto s = m->value.FindMember("absolution_symbol"); s != m->value.MemberEnd() && s->value.IsString())
            jr.absolutionSymbol.assign(s->value.GetString(), s->value.GetStringLength());
          if(auto cs = m->value.FindMember("counter_symbols"); cs != m->value.MemberEnd() && cs->value.IsArray()) {
            for(rapidjson::SizeType ci = 0; ci < cs->value.Size() && ci < 4; ++ci)
              if(cs->value[ci].IsString())
                jr.counterSymbols[ci].assign(cs->value[ci].GetString(), cs->value[ci].GetStringLength());
            }
          if(auto ic = m->value.FindMember("is_city"); ic != m->value.MemberEnd() && ic->value.IsBool())
            jr.isCity = ic->value.GetBool();
          def.crime.jurisdictions[std::string(m->name.GetString(), m->name.GetStringLength())] = std::move(jr);
          }
        }
      if(auto v = cr.FindMember("disguises"); v != cr.MemberEnd() && v->value.IsObject()) {
        const auto& dg = v->value;
        auto readStrArr = [](const rapidjson::Value& val, std::vector<std::string>& out) {
          if(!val.IsArray())
            return;
          out.clear();
          for(const auto& s : val.GetArray()) {
            if(s.IsString())
              out.emplace_back(s.GetString(), s.GetStringLength());
            }
          };
        if(auto x = dg.FindMember("bandit_armors"); x != dg.MemberEnd() && x->value.IsArray()) {
          def.crime.disguises.hasBanditArmors = true;
          readStrArr(x->value, def.crime.disguises.banditArmors);
          }
        if(auto x = dg.FindMember("pirate_armors"); x != dg.MemberEnd() && x->value.IsArray()) {
          def.crime.disguises.hasPirateArmors = true;
          readStrArr(x->value, def.crime.disguises.pirateArmors);
          }
        if(auto x = dg.FindMember("ranger_armors"); x != dg.MemberEnd() && x->value.IsArray()) {
          def.crime.disguises.hasRangerArmors = true;
          readStrArr(x->value, def.crime.disguises.rangerArmors);
          }
        if(auto x = dg.FindMember("guild_armors"); x != dg.MemberEnd() && x->value.IsObject()) {
          for(auto m = x->value.MemberBegin(); m != x->value.MemberEnd(); ++m) {
            std::vector<std::string> armors;
            readStrArr(m->value, armors);
            def.crime.disguises.guildArmors[std::string(m->name.GetString(), m->name.GetStringLength())] = std::move(armors);
            }
          }
        }
      if(auto v = cr.FindMember("empty_loot_thresholds"); v != cr.MemberEnd() && v->value.IsObject()) {
        if(auto x = v->value.FindMember("tier1_chance"); x != v->value.MemberEnd() && x->value.IsInt()) def.crime.emptyLootThresholds.tier1Chance = x->value.GetInt();
        if(auto x = v->value.FindMember("tier2_chance"); x != v->value.MemberEnd() && x->value.IsInt()) def.crime.emptyLootThresholds.tier2Chance = x->value.GetInt();
        }
      if(auto v = cr.FindMember("beliar_penalty"); v != cr.MemberEnd() && v->value.IsObject()) {
        if(auto x = v->value.FindMember("hp_num"); x != v->value.MemberEnd() && x->value.IsInt())    def.crime.beliarPenalty.hpNum = x->value.GetInt();
        if(auto x = v->value.FindMember("hp_den"); x != v->value.MemberEnd() && x->value.IsInt())    def.crime.beliarPenalty.hpDen = std::max(1, x->value.GetInt());
        if(auto x = v->value.FindMember("min_hp"); x != v->value.MemberEnd() && x->value.IsInt())    def.crime.beliarPenalty.minHp = x->value.GetInt();
        if(auto x = v->value.FindMember("vfx");    x != v->value.MemberEnd() && x->value.IsString()) def.crime.beliarPenalty.vfx.assign(x->value.GetString(), x->value.GetStringLength());
        }
      }
    if(auto it = rVal.FindMember("transfer"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& tf = it->value;
      if(auto v = tf.FindMember("item_given_y");          v != tf.MemberEnd() && v->value.IsInt())    def.transfer.itemGivenY = v->value.GetInt();
      if(auto v = tf.FindMember("item_taken_y");          v != tf.MemberEnd() && v->value.IsInt())    def.transfer.itemTakenY = v->value.GetInt();
      if(auto v = tf.FindMember("gold_given_y");          v != tf.MemberEnd() && v->value.IsInt())    def.transfer.goldGivenY = v->value.GetInt();
      if(auto v = tf.FindMember("gold_taken_y");          v != tf.MemberEnd() && v->value.IsInt())    def.transfer.goldTakenY = v->value.GetInt();
      if(auto v = tf.FindMember("default_lockpick_item"); v != tf.MemberEnd()) {
        if(!v->value.IsString() || v->value.GetStringLength() == 0) {
          error = "transfer.default_lockpick_item must be a non-empty item ID";
          return false;
          }
        def.transfer.defaultLockpickItem.assign(v->value.GetString(), v->value.GetStringLength());
        }
      if(auto v = tf.FindMember("notice_keys");           v != tf.MemberEnd() && v->value.IsObject()) {
        for(auto m = v->value.MemberBegin(); m != v->value.MemberEnd(); ++m) {
          if(m->value.IsString())
            def.transfer.noticeKeys[std::string(m->name.GetString(), m->name.GetStringLength())] = std::string(m->value.GetString(), m->value.GetStringLength());
          }
        }
      }
    if(auto it = rVal.FindMember("perception_ranges"); it != rVal.MemberEnd() && it->value.IsObject()) {
      for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
        if(m->value.IsInt())
          def.perceptionRanges[std::string(m->name.GetString(), m->name.GetStringLength())] = m->value.GetInt();
        }
      }
    auto parseFocus = [](const rapidjson::Value& obj, FocusPresetDef& fp) {
      if(!obj.IsObject())
        return;
      fp.valid = true;
      auto f = [&](const char* k, float& dst) {
        if(auto x = obj.FindMember(k); x != obj.MemberEnd() && x->value.IsNumber())
          dst = float(x->value.GetDouble());
        };
      auto i = [&](const char* k, int32_t& dst) {
        if(auto x = obj.FindMember(k); x != obj.MemberEnd() && x->value.IsInt())
          dst = x->value.GetInt();
        };
      f("npc_longrange", fp.npcLongrange); f("npc_range1", fp.npcRange1); f("npc_range2", fp.npcRange2);
      f("npc_azi", fp.npcAzi); f("npc_elevdo", fp.npcElevdo); f("npc_elevup", fp.npcElevup); i("npc_prio", fp.npcPrio);
      f("item_range1", fp.itemRange1); f("item_range2", fp.itemRange2); f("item_azi", fp.itemAzi);
      f("item_elevdo", fp.itemElevdo); f("item_elevup", fp.itemElevup); i("item_prio", fp.itemPrio);
      f("mob_range1", fp.mobRange1); f("mob_range2", fp.mobRange2); f("mob_azi", fp.mobAzi);
      f("mob_elevdo", fp.mobElevdo); f("mob_elevup", fp.mobElevup); i("mob_prio", fp.mobPrio);
      };
    if(auto it = rVal.FindMember("focus_normal"); it != rVal.MemberEnd()) parseFocus(it->value, def.focusNormal);
    if(auto it = rVal.FindMember("focus_melee");  it != rVal.MemberEnd()) parseFocus(it->value, def.focusMelee);
    if(auto it = rVal.FindMember("focus_ranged"); it != rVal.MemberEnd()) parseFocus(it->value, def.focusRanged);
    if(auto it = rVal.FindMember("focus_magic");  it != rVal.MemberEnd()) parseFocus(it->value, def.focusMagic);
    if(auto it = rVal.FindMember("npc_dam_dive_time");  it != rVal.MemberEnd() && it->value.IsInt()) def.npcDamDiveTime    = it->value.GetInt();
    if(auto it = rVal.FindMember("view_time_per_char"); it != rVal.MemberEnd() && it->value.IsInt()) def.viewTimePerChar   = it->value.GetInt();
    if(auto it = rVal.FindMember("whirlwind_duration"); it != rVal.MemberEnd() && it->value.IsInt()) def.whirlwindDuration = it->value.GetInt();
    if(auto it = rVal.FindMember("story_npc_types"); it != rVal.MemberEnd() && it->value.IsArray() && it->value.Size() >= 3) {
      for(rapidjson::SizeType k = 0; k < 3; ++k) {
        if(it->value[k].IsInt())
          def.storyNpcTypes[k] = it->value[k].GetInt();
        }
      }
    if(auto it = rVal.FindMember("picklock_sounds"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& ps = it->value;
      if(auto x = ps.FindMember("move");    x != ps.MemberEnd() && x->value.IsString()) def.picklockSounds.move.assign(x->value.GetString(), x->value.GetStringLength());
      if(auto x = ps.FindMember("success"); x != ps.MemberEnd() && x->value.IsString()) def.picklockSounds.success.assign(x->value.GetString(), x->value.GetStringLength());
      if(auto x = ps.FindMember("broken");  x != ps.MemberEnd() && x->value.IsString()) def.picklockSounds.broken.assign(x->value.GetString(), x->value.GetStringLength());
      if(auto x = ps.FindMember("unlock");  x != ps.MemberEnd() && x->value.IsString()) def.picklockSounds.unlock.assign(x->value.GetString(), x->value.GetStringLength());
      }
    if(auto it = rVal.FindMember("ambient_inv"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& ai = it->value;
      if(auto x = ai.FindMember("random_bound"); x != ai.MemberEnd() && x->value.IsInt())
        def.ambientInv.randomBound = x->value.GetInt();
      auto parseRolls = [&](const rapidjson::Value& arrVal) {
        std::vector<std::vector<NpcInventoryEntry>> rolls;
        if(!arrVal.IsArray())
          return rolls;
        for(const auto& rollVal : arrVal.GetArray()) {
          std::vector<NpcInventoryEntry> entries;
          if(rollVal.IsArray()) {
            for(const auto& entryVal : rollVal.GetArray()) {
              if(!entryVal.IsObject())
                continue;
              NpcInventoryEntry e;
              if(auto iIt = entryVal.FindMember("item"); iIt != entryVal.MemberEnd() && iIt->value.IsString()) {
                e.itemId.assign(iIt->value.GetString(), iIt->value.GetStringLength());
                if(!e.itemId.empty() && e.itemId.find(':') == std::string::npos)
                  e.itemId = modId + ":" + e.itemId;
                }
              if(auto cIt = entryVal.FindMember("count"); cIt != entryVal.MemberEnd() && cIt->value.IsUint())
                e.count = cIt->value.GetUint();
              if(!e.itemId.empty() && e.count > 0)
                entries.push_back(std::move(e));
              }
            }
          rolls.push_back(std::move(entries));
          }
        return rolls;
        };
      if(auto x = ai.FindMember("fallback"); x != ai.MemberEnd())
        def.ambientInv.fallback = parseRolls(x->value);
      if(auto x = ai.FindMember("guilds"); x != ai.MemberEnd() && x->value.IsObject()) {
        for(auto m = x->value.MemberBegin(); m != x->value.MemberEnd(); ++m) {
          try {
            const int32_t g = std::stoi(std::string(m->name.GetString(), m->name.GetStringLength()));
            def.ambientInv.guilds[g] = parseRolls(m->value);
            } catch(...) {}
          }
        }
      }
    if(auto it = rVal.FindMember("aivar_slots"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& av = it->value;
      auto readSlot = [&](const char* k, int32_t& dst) {
        if(auto x = av.FindMember(k); x != av.MemberEnd() && x->value.IsInt() && x->value.GetInt() >= 0 && x->value.GetInt() < 100)
          dst = x->value.GetInt();
        };
      readSlot("crime_type",         def.aivarSlots.crimeType);
      readSlot("crime_day",          def.aivarSlots.crimeDay);
      readSlot("picked_pocket",      def.aivarSlots.pickedPocket);
      readSlot("attack_reason",      def.aivarSlots.attackReason);
      readSlot("absolution_level",   def.aivarSlots.absolutionLevel);
      readSlot("food_choice",        def.aivarSlots.foodChoice);
      readSlot("position_stage",     def.aivarSlots.positionStage);
      readSlot("select_spell",       def.aivarSlots.selectSpell);
      readSlot("wait_before_attack", def.aivarSlots.waitBeforeAttack);
      readSlot("party_member",       def.aivarSlots.partyMember);
      readSlot("species_id",         def.aivarSlots.speciesId);
      readSlot("inv_chapter",        def.aivarSlots.invChapter);
      readSlot("magic_user",         def.aivarSlots.magicUser);
      readSlot("tough_guy",          def.aivarSlots.toughGuy);
      }
    if(!readCombatSpells(rVal, def, error))
      return false;
    if(auto it = rVal.FindMember("guild_ecology"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& ge = it->value;
      def.guildEcology.hasConfig = true;
      if(auto x = ge.FindMember("human_separator"); x != ge.MemberEnd() && x->value.IsInt())
        def.guildEcology.humanSeparator = x->value.GetInt();
      auto readIntVec = [&](const char* k, std::vector<int32_t>& dst) {
        if(auto x = ge.FindMember(k); x != ge.MemberEnd() && x->value.IsArray()) {
          dst.clear();
          for(const auto& el : x->value.GetArray())
            if(el.IsInt())
              dst.push_back(el.GetInt());
          }
        };
      readIntVec("fire_immune_guilds", def.guildEcology.fireImmuneGuilds);
      readIntVec("ice_immune_guilds",  def.guildEcology.iceImmuneGuilds);
      readIntVec("evil_species", def.guildEcology.evilSpecies);
      readIntVec("undead_species", def.guildEcology.undeadSpecies);
      readIntVec("undead_guilds", def.guildEcology.undeadGuilds);
      readIntVec("sturdy_guilds", def.guildEcology.sturdyGuilds);
      readIntVec("troll_guilds", def.guildEcology.trollGuilds);
      readIntVec("fire_creature_guilds", def.guildEcology.fireCreatureGuilds);
      readIntVec("fire_creature_species", def.guildEcology.fireCreatureSpecies);
      readIntVec("heat_species", def.guildEcology.heatSpecies);
      readIntVec("cold_species", def.guildEcology.coldSpecies);
      readIntVec("freeze_resistant_species", def.guildEcology.freezeResistantSpecies);
      readIntVec("evil_guilds",        def.guildEcology.evilGuilds);
      readIntVec("guard_alarm_guilds", def.guildEcology.guardAlarmGuilds);
      readIntVec("predator_guilds",    def.guildEcology.predatorGuilds);
      readIntVec("prey_guilds",        def.guildEcology.preyGuilds);
      readIntVec("flee_only_guilds",   def.guildEcology.fleeOnlyGuilds);
      }
    if(auto it = rVal.FindMember("routine_behavior"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& rb = it->value;
      auto& behavior = def.routineBehavior;
      if(auto props = rb.FindMember("props"); props != rb.MemberEnd()) {
        if(!props->value.IsObject()) {
          error = "routine_behavior.props must map states to items";
          return false;
          }
        for(const auto& prop : props->value.GetObject()) {
          if(!prop.name.GetStringLength() || !prop.value.IsString() || !prop.value.GetStringLength()) {
            error = "routine_behavior.props requires non-empty states and items";
            return false;
            }
          behavior.props.emplace(prop.name.GetString(), prop.value.GetString());
          }
        }
      if(auto foods = rb.FindMember("foods"); foods != rb.MemberEnd()) {
        if(!foods->value.IsArray()) {
          error = "routine_behavior.foods must be an array";
          return false;
          }
        for(const auto& food : foods->value.GetArray()) {
          if(!food.IsObject() || strOf(food, "item").empty() || strOf(food, "gesture").empty() ||
             (food.HasMember("enter_gesture") && !food["enter_gesture"].IsString())) {
            error = "routine_behavior.foods requires item and gesture strings";
            return false;
            }
          behavior.foods.push_back({strOf(food, "item"), strOf(food, "gesture"), strOf(food, "enter_gesture")});
          }
        }
      if(rb.HasMember("food_end_gesture") && !rb["food_end_gesture"].IsString()) {
        error = "routine_behavior.food_end_gesture must be a string";
        return false;
        }
      behavior.foodEndGesture = strOf(rb, "food_end_gesture");
      if(auto gestures = rb.FindMember("practice_gestures"); gestures != rb.MemberEnd()) {
        if(!gestures->value.IsArray()) {
          error = "routine_behavior.practice_gestures must be an array";
          return false;
          }
        int32_t last = -1;
        for(const auto& g : gestures->value.GetArray()) {
          if(!g.IsObject() || strOf(g, "gesture").empty() || !g.HasMember("max_roll") ||
             !g["max_roll"].IsInt() || g["max_roll"].GetInt() <= last || g["max_roll"].GetInt() > 99) {
            error = "routine_behavior.practice_gestures requires a gesture and increasing max_roll in [0,99]";
            return false;
            }
          last = g["max_roll"].GetInt();
          behavior.practiceGestures.emplace_back(last, strOf(g, "gesture"));
          }
        }
      if(auto x = rb.FindMember("bed_scheme");       x != rb.MemberEnd() && x->value.IsString()) def.routineBehavior.bedScheme.assign(x->value.GetString(), x->value.GetStringLength());
      if(auto x = rb.FindMember("flee_overlay");     x != rb.MemberEnd() && x->value.IsString()) def.routineBehavior.fleeOverlay.assign(x->value.GetString(), x->value.GetStringLength());
      if(auto x = rb.FindMember("sanctum_waypoint"); x != rb.MemberEnd() && x->value.IsString()) def.routineBehavior.sanctumWaypoint.assign(x->value.GetString(), x->value.GetStringLength());
      if(auto x = rb.FindMember("sanctum_item");     x != rb.MemberEnd() && x->value.IsString()) def.routineBehavior.sanctumItem.assign(x->value.GetString(), x->value.GetStringLength());
      if(auto x = rb.FindMember("sanctum_freepoint"); x != rb.MemberEnd() && x->value.IsString()) def.routineBehavior.sanctumFreepoint.assign(x->value.GetString(), x->value.GetStringLength());
      }
    if(auto it = rVal.FindMember("combat_melee"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& cm = it->value;
      def.combatMelee.hasConfig = true;
      auto f = [&](const char* k, float& dst) {
        if(auto x = cm.FindMember(k); x != cm.MemberEnd() && x->value.IsNumber()) dst = float(x->value.GetDouble());
        };
      auto u = [&](const char* k, uint64_t& dst) {
        if(auto x = cm.FindMember(k); x != cm.MemberEnd() && x->value.IsUint64()) dst = x->value.GetUint64();
        };
      f("dash_cost", def.combatMelee.dashCost);
      f("roll_cost", def.combatMelee.rollCost);
      f("heavy_roll_cost", def.combatMelee.heavyRollCost);
      u("dash_iframe_begin_ms", def.combatMelee.dashIFrameBeginMs);
      u("dash_iframe_end_ms", def.combatMelee.dashIFrameEndMs);
      u("roll_iframe_begin_ms", def.combatMelee.rollIFrameBeginMs);
      u("roll_iframe_end_ms", def.combatMelee.rollIFrameEndMs);
      u("heavy_roll_iframe_begin_ms", def.combatMelee.heavyRollIFrameBeginMs);
      u("heavy_roll_iframe_end_ms", def.combatMelee.heavyRollIFrameEndMs);
      }
    if(auto it = rVal.FindMember("combat_archery"); it != rVal.MemberEnd() && it->value.IsObject()) {
      const auto& ca = it->value;
      def.combatArchery.hasConfig = true;
      auto f = [&](const char* k, float& dst) {
        if(auto x = ca.FindMember(k); x != ca.MemberEnd() && x->value.IsNumber()) dst = float(x->value.GetDouble());
        };
      f("sway_novice", def.combatArchery.swayNovice);
      f("sway_master", def.combatArchery.swayMaster);
      f("settle_novice", def.combatArchery.settleNovice);
      f("settle_master", def.combatArchery.settleMaster);
      f("breath_novice", def.combatArchery.breathNovice);
      f("breath_master", def.combatArchery.breathMaster);
      f("draw_slow", def.combatArchery.drawSlow);
      f("draw_fast", def.combatArchery.drawFast);
      f("reload_slow", def.combatArchery.reloadSlow);
      f("reload_fast", def.combatArchery.reloadFast);
      f("speed_light", def.combatArchery.speedLight);
      f("speed_heavy", def.combatArchery.speedHeavy);
      f("cone_novice", def.combatArchery.coneNovice);
      f("cone_master", def.combatArchery.coneMaster);
      f("head_damage", def.combatArchery.headDamage);
      f("limb_damage", def.combatArchery.limbDamage);
      }
    if(auto it = rVal.FindMember("hero_feedback_svm"); it != rVal.MemberEnd() && it->value.IsObject()) {
      for(auto m = it->value.MemberBegin(); m != it->value.MemberEnd(); ++m) {
        if(m->value.IsString())
          def.heroFeedbackSvm[std::string(m->name.GetString(), m->name.GetStringLength())] = std::string(m->value.GetString(), m->value.GetStringLength());
        }
      }
    if(auto it = rVal.FindMember("combat_formula_hook"); it != rVal.MemberEnd() && it->value.IsString())
      def.combatFormulaHook.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = rVal.FindMember("level_up_hook"); it != rVal.MemberEnd() && it->value.IsString())
      def.levelUpHook.assign(it->value.GetString(), it->value.GetStringLength());
    if(auto it = rVal.FindMember("disabled"); it != rVal.MemberEnd() && it->value.IsBool())
      def.disabled = it->value.GetBool();
    if(!mergeRules(def, error))
      return false;
    if(modId != "base_gothic" && modId != "gothic") {
      if(rVal.HasMember("progression") || rVal.HasMember("lp_per_level") ||
         rVal.HasMember("hp_per_level") || rVal.HasMember("xp_base") ||
         rVal.HasMember("xp_step") || rVal.HasMember("xp_thresholds"))
        rulesProgWasPatched = true;
      }
    }

  if(doc.HasMember("vob_physics")) {
    error = "SDK 4 uses placements for entities and physics_rules for classification";
    return false;
    }
  if(auto vpIt = doc.FindMember("physics_rules"); vpIt != doc.MemberEnd() && vpIt->value.IsObject()) {
    const auto& vp = vpIt->value;
    vobPhysicsRules.hasConfig = true;
    if(auto rb = vp.FindMember("replace_builtins"); rb != vp.MemberEnd() && rb->value.IsBool())
      vobPhysicsRules.replaceBuiltins = rb->value.GetBool();
    if(auto mv = vp.FindMember("movable"); mv != vp.MemberEnd() && mv->value.IsArray()) {
      for(const auto& e : mv->value.GetArray()) {
        if(!e.IsObject())
          continue;
        MovableVobRuleDef r;
        if(auto x = e.FindMember("visual_pattern");  x != e.MemberEnd() && x->value.IsString()) r.visualPattern.assign(x->value.GetString(), x->value.GetStringLength());
        if(auto x = e.FindMember("class");           x != e.MemberEnd() && x->value.IsString()) r.className.assign(x->value.GetString(), x->value.GetStringLength());
        if(auto x = e.FindMember("mass_multiplier"); x != e.MemberEnd() && x->value.IsNumber()) r.massMultiplier = float(x->value.GetDouble());
        if(auto x = e.FindMember("blocks_walking");  x != e.MemberEnd() && x->value.IsBool())   r.blocksWalking = x->value.GetBool();
        if(!r.visualPattern.empty() && r.massMultiplier > 0.f)
          vobPhysicsRules.movable.push_back(std::move(r));
        }
      }
    if(auto ds = vp.FindMember("destructible"); ds != vp.MemberEnd() && ds->value.IsArray()) {
      for(const auto& e : ds->value.GetArray()) {
        if(!e.IsObject())
          continue;
        DestructibleVobRuleDef r;
        if(auto x = e.FindMember("visual_pattern"); x != e.MemberEnd() && x->value.IsString()) r.visualPattern.assign(x->value.GetString(), x->value.GetStringLength());
        if(auto x = e.FindMember("class");          x != e.MemberEnd() && x->value.IsString()) r.className.assign(x->value.GetString(), x->value.GetStringLength());
        auto f = [&](const char* k, float& dst) {
          if(auto x = e.FindMember(k); x != e.MemberEnd() && x->value.IsNumber()) dst = float(x->value.GetDouble());
          };
        f("health", r.health);
        f("threshold", r.threshold);
        f("impact_damage", r.impactDamage);
        f("arrow_damage", r.arrowDamage);
        f("melee_weapon", r.meleeWeapon);
        f("melee_strength", r.meleeStrength);
        f("fist", r.fist);
        f("one_hand", r.oneHand);
        f("two_hand", r.twoHand);
        if(!r.visualPattern.empty() && r.health > 0.f)
          vobPhysicsRules.destructible.push_back(std::move(r));
        }
      }
    if(auto cl = vp.FindMember("cloth"); cl != vp.MemberEnd() && cl->value.IsArray()) {
      for(const auto& e : cl->value.GetArray()) {
        if(!e.IsObject())
          continue;
        ClothVobRuleDef r;
        if(auto x = e.FindMember("visual");    x != e.MemberEnd() && x->value.IsString()) r.visual.assign(x->value.GetString(), x->value.GetStringLength());
        if(auto x = e.FindMember("pins");      x != e.MemberEnd() && x->value.IsString()) r.pins.assign(x->value.GetString(), x->value.GetStringLength());
        if(auto x = e.FindMember("stiffness"); x != e.MemberEnd() && x->value.IsNumber()) r.stiffness = float(x->value.GetDouble());
        if(auto x = e.FindMember("material");  x != e.MemberEnd() && x->value.IsString()) r.material.assign(x->value.GetString(), x->value.GetStringLength());
        if(auto x = e.FindMember("capsule");   x != e.MemberEnd() && x->value.IsString()) r.capsule.assign(x->value.GetString(), x->value.GetStringLength());
        if(!r.visual.empty() && !r.pins.empty())
          vobPhysicsRules.cloth.push_back(std::move(r));
        }
      }
    }

  return true;
  }

bool ContentRegistry::validateV2Freeze(std::string& error) const {
  for(const auto& [id, npc] : npcsById) {
    if(npc.disabled)
      continue;
    if(!npc.faction.empty() && findFaction(npc.faction) == nullptr) {
      error = "NPC '" + id + "' references unknown faction '" + npc.faction + "'";
      return false;
      }
    for(const auto& eq : npc.equipment) {
      if(findItem(eq) == nullptr) {
        error = "NPC '" + id + "' references unknown equipment item '" + eq + "'";
        return false;
        }
      }
    for(const auto& inv : npc.inventory) {
      if(findItem(inv.itemId) == nullptr) {
        error = "NPC '" + id + "' references unknown inventory item '" + inv.itemId + "'";
        return false;
        }
      }
    for(const auto& lt : npc.lootTable) {
      if(findItem(lt.itemId) == nullptr) {
        error = "NPC '" + id + "' references unknown loot item '" + lt.itemId + "'";
        return false;
        }
      }
    }
  for(const auto& [id, mob] : mobsById) {
    if(mob.disabled)
      continue;
    if(!mob.keyItem.empty() && findItem(mob.keyItem) == nullptr) {
      error = "Mob '" + id + "' references unknown key_item '" + mob.keyItem + "'";
      return false;
      }
    for(const auto& lt : mob.loot) {
      if(findItem(lt.itemId) == nullptr) {
        error = "Mob '" + id + "' references unknown loot item '" + lt.itemId + "'";
        return false;
        }
      }
    }
  for(const auto& [id, w] : worldsById) {
    if(w.disabled)
      continue;
    if(!detail::validateWorldWaterDef(w.water, w.sourceIndex, w.sourceFile, error))
      return false;
    for(const auto& sp : w.spawns) {
      if(findNpc(sp.npcId) == nullptr) {
        error = "World '" + id + "' spawn references unknown NPC '" + sp.npcId + "'";
        return false;
        }
      }
    for(const auto& mp : w.mobs) {
      if(findMob(mp.mobId) == nullptr) {
        error = "World '" + id + "' placement references unknown mob '" + mp.mobId + "'";
        return false;
        }
      }
    for(const auto& z : w.zones) {
      if(!z.applyStatus.empty() && findStatusEffect(z.applyStatus) == nullptr) {
        error = "World '" + id + "' zone '" + z.id + "' references unknown status '" + z.applyStatus + "'";
        return false;
        }
      }
    }
  for(const auto& [id, sp] : spellsById) {
    if(sp.disabled)
      continue;
    if(!sp.applyStatus.empty() && findStatusEffect(sp.applyStatus) == nullptr) {
      error = "Spell '" + id + "' references unknown apply_status '" + sp.applyStatus + "'";
      return false;
      }
    if(!sp.victimStatus.empty() && findStatusEffect(sp.victimStatus) == nullptr) {
      error = "Spell '" + id + "' references unknown victim_status '" + sp.victimStatus + "'";
      return false;
      }
    }
  return true;
  }

void ContentRegistry::clearV2() {
  nextModNpcId   = ModNpcIdBase;
  nextModSpellId = ModSpellIdBase;
  worldsById.clear();
  worldDataRevision = nextWorldRevision();
  npcsById.clear();
  npcByRuntime.clear();
  mobsById.clear();
  ++mobDataRevision;
  spellsById.clear();
  spellByRuntime.clear();
  statusesById.clear();
  activeRulesDef      = RulesDef{};
  hasRulesDef         = false;
  rulesWasPatched     = false;
  rulesProgWasPatched = false;
  }

std::string canonicalWorldKey(const ContentRegistry& reg, std::string_view worldRef) {
  if(worldRef.empty())
    return {};
  const WorldDef* def = reg.findWorld(worldRef);
  if(def == nullptr)
    def = reg.findWorldByFile(worldRef);

  if(def != nullptr && def->worldFile.empty())
    return "ID:" + detail::toUpperAscii(def->id);

  std::string_view ref = (def != nullptr) ? std::string_view(def->worldFile) : worldRef;

  const bool isDriveLetter =
      (ref.size() >= 3 && std::isalpha(static_cast<unsigned char>(ref[0])) && ref[1] == ':' &&
       (ref[2] == '\\' || ref[2] == '/'));
  if(!isDriveLetter) {
    if(const size_t colon = ref.find(':'); colon != std::string_view::npos) {
      const bool hasZen = ref.size() >= 4 && detail::eqIgnoreCase(ref.substr(ref.size() - 4), ".zen");
      const bool hasSep = ref.find_first_of("/\\") != std::string_view::npos;
      if(!hasZen && !hasSep)
        return "ID:" + detail::toUpperAscii(ref);
      ref.remove_prefix(colon + 1);
      }
    }

  if(const size_t slash = ref.find_last_of("/\\"); slash != std::string_view::npos)
    ref.remove_prefix(slash + 1);

  if(ref.size() >= 4 && detail::eqIgnoreCase(ref.substr(ref.size() - 4), ".zen"))
    ref.remove_suffix(4);

  return detail::toUpperAscii(ref);
  }

namespace detail {

bool isValidWaterId(std::string_view id) noexcept {
  if(id.empty() || id.size() > kMaxWaterIdLength)
    return false;
  for(const char c : id) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '_' || c == '.' || c == ':' || c == '-';
    if(!ok)
      return false;
    }
  return true;
  }

bool parseWaterBodyShape(std::string_view raw, WaterBodyShape& out) noexcept {
  if(raw == "box")      { out = WaterBodyShape::Box; return true; }
  if(raw == "cylinder") { out = WaterBodyShape::Cylinder; return true; }
  if(raw == "sphere")   { out = WaterBodyShape::Sphere; return true; }
  return false;
  }

std::string formatWaterError(std::string_view filePath, std::string_view fieldPath, std::string_view reason) {
  std::string msg;
  if(!filePath.empty()) {
    msg.append(filePath);
    msg.append(": ");
    }
  msg.append(fieldPath);
  msg.append(": ");
  msg.append(reason);
  return msg;
  }

bool parseWaterBodyDef(const void* jsonValPtr, WaterBodyDef& out, std::string_view fieldPrefix,
                       std::string_view filePath, std::string& error) {
  if(jsonValPtr == nullptr) {
    error = formatWaterError(filePath, fieldPrefix, "must be an object");
    return false;
    }
  const auto& obj = *static_cast<const rapidjson::Value*>(jsonValPtr);
  if(!obj.IsObject()) {
    error = formatWaterError(filePath, fieldPrefix, "must be an object");
    return false;
    }

  WaterBodyDef b;
  if(auto it = obj.FindMember("id"); it == obj.MemberEnd() || !it->value.IsString()) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".id", "must be a non-empty string");
    return false;
    } else {
    b.id.assign(it->value.GetString(), it->value.GetStringLength());
    if(!isValidWaterId(b.id)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".id", "invalid water body id '" + b.id + "'");
      return false;
      }
    }

  if(auto it = obj.FindMember("shape"); it == obj.MemberEnd() || !it->value.IsString()) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".shape", "must be 'box', 'cylinder', or 'sphere'");
    return false;
    } else {
    const std::string_view s(it->value.GetString(), it->value.GetStringLength());
    if(!parseWaterBodyShape(s, b.shape)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".shape", "unknown water body shape '" + std::string(s) + "'");
      return false;
      }
    }

  if(auto it = obj.FindMember("center"); it == obj.MemberEnd() || !readFiniteVec3(it->value, b.center)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".center", "must be a finite vec3");
    return false;
    }

  if(auto it = obj.FindMember("half_extents"); it != obj.MemberEnd()) {
    if(!readFiniteVec3(it->value, b.halfExtents)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".half_extents", "must be a finite vec3");
      return false;
      }
    b.hasHalfExtents = true;
    }
  if(auto it = obj.FindMember("radius"); it != obj.MemberEnd()) {
    if(!readFiniteFloat(it->value, b.radius)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".radius", "must be a finite number");
      return false;
      }
    b.hasRadius = true;
    }
  if(auto it = obj.FindMember("half_height"); it != obj.MemberEnd()) {
    if(!readFiniteFloat(it->value, b.halfHeight)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".half_height", "must be a finite number");
      return false;
      }
    b.hasHalfHeight = true;
    }

  if(auto it = obj.FindMember("default_level"); it != obj.MemberEnd()) {
    if(!readFiniteFloat(it->value, b.defaultLevel)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".default_level", "must be a finite number");
      return false;
      }
    b.hasDefaultLevel = true;
    }
  if(auto it = obj.FindMember("level"); it != obj.MemberEnd()) {
    if(!readFiniteFloat(it->value, b.level)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".level", "must be a finite number");
      return false;
      }
    b.hasLevel = true;
    }

  if(!b.hasDefaultLevel && !b.hasLevel) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".default_level",
                             "either 'default_level' or 'level' is required");
    return false;
    }
  if(!b.hasDefaultLevel)
    b.defaultLevel = b.level;
  if(!b.hasLevel)
    b.level = b.defaultLevel;

  const float halfSpan = waterBodyVerticalHalfSpan(b);
  if(auto it = obj.FindMember("min_level"); it != obj.MemberEnd()) {
    if(!readFiniteFloat(it->value, b.minLevel)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".min_level", "must be a finite number");
      return false;
      }
    b.hasMinLevel = true;
    } else {
    b.minLevel = b.center.y - halfSpan;
    }

  if(auto it = obj.FindMember("max_level"); it != obj.MemberEnd()) {
    if(!readFiniteFloat(it->value, b.maxLevel)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".max_level", "must be a finite number");
      return false;
      }
    b.hasMaxLevel = true;
    } else {
    b.maxLevel = b.center.y + halfSpan;
    }

  if(auto it = obj.FindMember("viscosity"); it != obj.MemberEnd()) {
    if(!readFiniteFloat(it->value, b.viscosity)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".viscosity", "must be a finite number");
      return false;
      }
    }
  if(auto it = obj.FindMember("recovery_rate"); it != obj.MemberEnd()) {
    if(!readFiniteFloat(it->value, b.recoveryRate)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".recovery_rate", "must be a finite number");
      return false;
      }
    }
  if(auto it = obj.FindMember("flow"); it != obj.MemberEnd()) {
    if(!readFiniteVec3(it->value, b.flow)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".flow", "must be a finite vec3");
      return false;
      }
    }
  if(auto it = obj.FindMember("persistent"); it != obj.MemberEnd()) {
    if(!it->value.IsBool()) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".persistent", "must be a boolean");
      return false;
      }
    b.persistent = it->value.GetBool();
    }

  if(!validateWaterBodyDef(b, fieldPrefix, filePath, error))
    return false;
  out = std::move(b);
  return true;
  }

bool parseWaterPortDef(const void* jsonValPtr, WaterPortDef& out, std::string_view fieldPrefix,
                       std::string_view filePath, std::string& error) {
  if(jsonValPtr == nullptr) {
    error = formatWaterError(filePath, fieldPrefix, "must be an object");
    return false;
    }
  const auto& obj = *static_cast<const rapidjson::Value*>(jsonValPtr);
  if(!obj.IsObject()) {
    error = formatWaterError(filePath, fieldPrefix, "must be an object");
    return false;
    }

  WaterPortDef p;
  if(auto it = obj.FindMember("id"); it == obj.MemberEnd() || !it->value.IsString()) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".id", "must be a non-empty string");
    return false;
    } else {
    p.id.assign(it->value.GetString(), it->value.GetStringLength());
    if(!isValidWaterId(p.id)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".id", "invalid water port id '" + p.id + "'");
      return false;
      }
    }

  if(auto it = obj.FindMember("body_id"); it == obj.MemberEnd() || !it->value.IsString() || it->value.GetStringLength() == 0) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".body_id", "must be a non-empty string");
    return false;
    } else {
    p.bodyId.assign(it->value.GetString(), it->value.GetStringLength());
    }

  if(auto it = obj.FindMember("pos"); it == obj.MemberEnd() || !readFiniteVec3(it->value, p.pos)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".pos", "must be a finite vec3");
    return false;
    }

  if(auto it = obj.FindMember("radius"); it == obj.MemberEnd() || !readFiniteFloat(it->value, p.radius)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".radius", "must be a finite number");
    return false;
    }
  if(auto it = obj.FindMember("rate"); it == obj.MemberEnd() || !readFiniteFloat(it->value, p.rate)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".rate", "must be a finite number");
    return false;
    }
  if(auto it = obj.FindMember("flow"); it != obj.MemberEnd()) {
    if(!readFiniteVec3(it->value, p.flow)) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".flow", "must be a finite vec3");
      return false;
      }
    }
  if(auto it = obj.FindMember("enabled"); it != obj.MemberEnd()) {
    if(!it->value.IsBool()) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".enabled", "must be a boolean");
      return false;
      }
    p.enabled = it->value.GetBool();
    }
  if(auto it = obj.FindMember("persistent"); it != obj.MemberEnd()) {
    if(!it->value.IsBool()) {
      error = formatWaterError(filePath, std::string(fieldPrefix) + ".persistent", "must be a boolean");
      return false;
      }
    p.persistent = it->value.GetBool();
    }

  if(!validateWaterPortDef(p, fieldPrefix, filePath, error))
    return false;
  out = std::move(p);
  return true;
  }

bool validateWaterBodyDef(const WaterBodyDef& b, std::string_view fieldPrefix,
                          std::string_view filePath, std::string& error) {
  if(!isValidWaterId(b.id)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".id", "invalid water body id '" + b.id + "'");
    return false;
    }
  if(!isFiniteVec3(b.center)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".center", "must be finite");
    return false;
    }
  if(std::abs(b.center.x) > kMaxWaterCoordCm ||
     std::abs(b.center.y) > kMaxWaterCoordCm ||
     std::abs(b.center.z) > kMaxWaterCoordCm) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".center", "components must have |v| <= 1000000");
    return false;
    }
  switch(b.shape) {
    case WaterBodyShape::Box:
      if(!b.hasHalfExtents) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".half_extents", "required for shape 'box'");
        return false;
        }
      if(!isFiniteVec3(b.halfExtents) || b.halfExtents.x <= 0.f || b.halfExtents.y <= 0.f || b.halfExtents.z <= 0.f) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".half_extents", "components must be finite and > 0");
        return false;
        }
      if(b.halfExtents.x > kMaxWaterCoordCm ||
         b.halfExtents.y > kMaxWaterCoordCm ||
         b.halfExtents.z > kMaxWaterCoordCm) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".half_extents", "components must be <= 1000000");
        return false;
        }
      break;
    case WaterBodyShape::Cylinder:
      if(!b.hasRadius) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".radius", "required for shape 'cylinder'");
        return false;
        }
      if(!std::isfinite(b.radius) || b.radius <= 0.f || b.radius > kMaxWaterCoordCm) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".radius",
                                 b.radius > kMaxWaterCoordCm ? "must be <= 1000000" : "must be finite and > 0");
        return false;
        }
      if(!b.hasHalfHeight) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".half_height", "required for shape 'cylinder'");
        return false;
        }
      if(!std::isfinite(b.halfHeight) || b.halfHeight <= 0.f || b.halfHeight > kMaxWaterCoordCm) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".half_height",
                                 b.halfHeight > kMaxWaterCoordCm ? "must be <= 1000000" : "must be finite and > 0");
        return false;
        }
      break;
    case WaterBodyShape::Sphere:
      if(!b.hasRadius) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".radius", "required for shape 'sphere'");
        return false;
        }
      if(!std::isfinite(b.radius) || b.radius <= 0.f || b.radius > kMaxWaterCoordCm) {
        error = formatWaterError(filePath, std::string(fieldPrefix) + ".radius",
                                 b.radius > kMaxWaterCoordCm ? "must be <= 1000000" : "must be finite and > 0");
        return false;
        }
      break;
    }

  if(!b.hasDefaultLevel && !b.hasLevel) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".default_level",
                             "either 'default_level' or 'level' is required");
    return false;
    }
  if(!std::isfinite(b.minLevel) || std::abs(b.minLevel) > kMaxWaterCoordCm) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".min_level",
                             std::isfinite(b.minLevel) ? "must have |v| <= 1000000" : "must be finite");
    return false;
    }
  if(!std::isfinite(b.maxLevel) || std::abs(b.maxLevel) > kMaxWaterCoordCm) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".max_level",
                             std::isfinite(b.maxLevel) ? "must have |v| <= 1000000" : "must be finite");
    return false;
    }
  if(b.maxLevel < b.minLevel) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".max_level", "must be >= min_level");
    return false;
    }
  if(!std::isfinite(b.defaultLevel) || std::abs(b.defaultLevel) > kMaxWaterCoordCm ||
     b.defaultLevel < b.minLevel || b.defaultLevel > b.maxLevel) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".default_level",
                             (std::isfinite(b.defaultLevel) && std::abs(b.defaultLevel) > kMaxWaterCoordCm)
                                 ? "must have |v| <= 1000000"
                                 : "must be within [min_level, max_level]");
    return false;
    }
  if(!std::isfinite(b.level) || std::abs(b.level) > kMaxWaterCoordCm ||
     b.level < b.minLevel || b.level > b.maxLevel) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".level",
                             (std::isfinite(b.level) && std::abs(b.level) > kMaxWaterCoordCm)
                                 ? "must have |v| <= 1000000"
                                 : "must be within [min_level, max_level]");
    return false;
    }
  if(!std::isfinite(b.viscosity) || b.viscosity < 0.f || b.viscosity > kMaxWaterViscosity) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".viscosity",
                             b.viscosity > kMaxWaterViscosity ? "must be <= 10000" : "must be >= 0");
    return false;
    }
  if(!std::isfinite(b.recoveryRate) || b.recoveryRate < 0.f || b.recoveryRate > kMaxWaterRateCmS) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".recovery_rate",
                             b.recoveryRate > kMaxWaterRateCmS ? "must be <= 100000" : "must be >= 0");
    return false;
    }
  if(!isFiniteVec3(b.flow)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".flow", "must be finite");
    return false;
    }
  if(std::abs(b.flow.x) > kMaxWaterFlowCmS ||
     std::abs(b.flow.y) > kMaxWaterFlowCmS ||
     std::abs(b.flow.z) > kMaxWaterFlowCmS) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".flow", "components must have |v| <= 100000");
    return false;
    }
  return true;
  }

bool validateWaterPortDef(const WaterPortDef& p, std::string_view fieldPrefix,
                          std::string_view filePath, std::string& error) {
  if(!isValidWaterId(p.id)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".id", "invalid water port id '" + p.id + "'");
    return false;
    }
  if(p.bodyId.empty()) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".body_id", "must be a non-empty string");
    return false;
    }
  if(!isFiniteVec3(p.pos)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".pos", "must be finite");
    return false;
    }
  if(std::abs(p.pos.x) > kMaxWaterCoordCm ||
     std::abs(p.pos.y) > kMaxWaterCoordCm ||
     std::abs(p.pos.z) > kMaxWaterCoordCm) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".pos", "components must have |v| <= 1000000");
    return false;
    }
  if(!std::isfinite(p.radius) || p.radius <= 0.f || p.radius > kMaxWaterCoordCm) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".radius",
                             p.radius > kMaxWaterCoordCm ? "must be <= 1000000" : "must be > 0");
    return false;
    }
  if(!std::isfinite(p.rate) || p.rate < 0.f || p.rate > kMaxWaterRateCmS) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".rate",
                             p.rate > kMaxWaterRateCmS ? "must be <= 100000" : "must be >= 0");
    return false;
    }
  if(!isFiniteVec3(p.flow)) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".flow", "must be finite");
    return false;
    }
  if(std::abs(p.flow.x) > kMaxWaterFlowCmS ||
     std::abs(p.flow.y) > kMaxWaterFlowCmS ||
     std::abs(p.flow.z) > kMaxWaterFlowCmS) {
    error = formatWaterError(filePath, std::string(fieldPrefix) + ".flow", "components must have |v| <= 100000");
    return false;
    }
  return true;
  }

bool validateWorldWaterDef(const WorldWaterDef& w, size_t worldIdx,
                           std::string_view filePath, std::string& error) {
  const std::string wPrefix = "worlds[" + std::to_string(worldIdx) + "].water";
  if(w.bodies.size() > kMaxWaterBodiesPerWorld) {
    error = formatWaterError(
        filePath, wPrefix + ".bodies",
        "exceeds maximum count (" + std::to_string(kMaxWaterBodiesPerWorld) + ")");
    return false;
    }
  std::unordered_set<std::string_view> bodyIds;
  bodyIds.reserve(w.bodies.size());
  struct WaterOverlapBox final {
    size_t bodyIdx = 0;
    float  minX    = 0.f;
    float  maxX    = 0.f;
    float  minY    = 0.f;
    float  maxY    = 0.f;
    float  minZ    = 0.f;
    float  maxZ    = 0.f;
    };
  std::vector<WaterOverlapBox> overlapBoxes;
  overlapBoxes.reserve(w.bodies.size());
  for(size_t i = 0; i < w.bodies.size(); ++i) {
    const auto& b = w.bodies[i];
    const std::string prefix = wPrefix + ".bodies[" + std::to_string(i) + "]";
    if(!validateWaterBodyDef(b, prefix, filePath, error))
      return false;
    if(!bodyIds.insert(b.id).second) {
      error = formatWaterError(filePath, prefix + ".id", "duplicate water body id '" + b.id + "'");
      return false;
      }
    WaterOverlapBox box;
    box.bodyIdx = i;
    float floorY = 0.f;
    float topY   = 0.f;
    switch(b.shape) {
      case WaterBodyShape::Box:
        box.minX = b.center.x - b.halfExtents.x;
        box.maxX = b.center.x + b.halfExtents.x;
        box.minZ = b.center.z - b.halfExtents.z;
        box.maxZ = b.center.z + b.halfExtents.z;
        floorY   = b.center.y - b.halfExtents.y;
        topY     = b.center.y + b.halfExtents.y;
        box.minY = floorY;
        box.maxY = std::max(topY, b.maxLevel);
        break;
      case WaterBodyShape::Cylinder:
        box.minX = b.center.x - b.radius;
        box.maxX = b.center.x + b.radius;
        box.minZ = b.center.z - b.radius;
        box.maxZ = b.center.z + b.radius;
        floorY   = b.center.y - b.halfHeight;
        topY     = b.center.y + b.halfHeight;
        box.minY = floorY;
        box.maxY = std::max(topY, b.maxLevel);
        break;
      case WaterBodyShape::Sphere:
        box.minX = b.center.x - b.radius;
        box.maxX = b.center.x + b.radius;
        box.minZ = b.center.z - b.radius;
        box.maxZ = b.center.z + b.radius;
        floorY   = b.center.y - b.radius;
        topY     = b.center.y + b.radius;
        box.minY = floorY;
        box.maxY = topY;
        break;
      }
    if(b.maxLevel >= floorY && box.maxX > box.minX && box.maxY > box.minY && box.maxZ > box.minZ)
      overlapBoxes.push_back(box);
    }

  if(overlapBoxes.size() > kMaxWaterBodyOverlapDepth) {
    struct SweepEvent final {
      float  coord = 0.f;
      int    kind  = 0;
      size_t idx   = 0;
      };
    std::vector<size_t>     cand;
    std::vector<SweepEvent> zEvents;
    std::vector<SweepEvent> yEvents;
    std::vector<uint8_t>    inXZ(overlapBoxes.size(), 0);
    std::vector<uint8_t>    inY(overlapBoxes.size(), 0);
    cand.reserve(overlapBoxes.size());
    zEvents.reserve(overlapBoxes.size() * 2);
    yEvents.reserve(overlapBoxes.size() * 2);

    auto eventLess = [](const SweepEvent& a, const SweepEvent& b) noexcept {
      if(a.coord != b.coord)
        return a.coord < b.coord;
      return a.kind < b.kind;
      };

    for(size_t i = 0; i < overlapBoxes.size(); ++i) {
      const auto& bi = overlapBoxes[i];
      const float x  = bi.minX;
      cand.clear();
      for(size_t j = 0; j < overlapBoxes.size(); ++j) {
        const auto& bj = overlapBoxes[j];
        if(bj.minX <= x && x < bj.maxX &&
           bj.minY < bi.maxY && bi.minY < bj.maxY &&
           bj.minZ < bi.maxZ && bi.minZ < bj.maxZ)
          cand.push_back(j);
        }
      if(cand.size() <= kMaxWaterBodyOverlapDepth)
        continue;

      zEvents.clear();
      for(const size_t j : cand) {
        zEvents.push_back({overlapBoxes[j].minZ, +1, j});
        zEvents.push_back({overlapBoxes[j].maxZ, -1, j});
        inXZ[j] = 0;
        }
      std::sort(zEvents.begin(), zEvents.end(), eventLess);

      size_t activeXZCount = 0;
      size_t zIdx = 0;
      while(zIdx < zEvents.size()) {
        const float zVal = zEvents[zIdx].coord;
        bool hadEnter = false;
        while(zIdx < zEvents.size() && zEvents[zIdx].coord == zVal) {
          const auto& ev = zEvents[zIdx++];
          if(ev.kind < 0) {
            if(inXZ[ev.idx]) {
              inXZ[ev.idx] = 0;
              --activeXZCount;
              }
            } else {
            if(!inXZ[ev.idx]) {
              inXZ[ev.idx] = 1;
              ++activeXZCount;
              }
            hadEnter = true;
            }
          }
        if(!hadEnter || activeXZCount <= kMaxWaterBodyOverlapDepth)
          continue;

        yEvents.clear();
        for(const size_t j : cand) {
          if(inXZ[j]) {
            yEvents.push_back({overlapBoxes[j].minY, +1, j});
            yEvents.push_back({overlapBoxes[j].maxY, -1, j});
            inY[j] = 0;
            }
          }
        std::sort(yEvents.begin(), yEvents.end(), eventLess);

        size_t activeYCount = 0;
        size_t yIdx = 0;
        while(yIdx < yEvents.size()) {
          const float yVal = yEvents[yIdx].coord;
          while(yIdx < yEvents.size() && yEvents[yIdx].coord == yVal) {
            const auto& yev = yEvents[yIdx++];
            if(yev.kind < 0) {
              if(inY[yev.idx]) {
                inY[yev.idx] = 0;
                --activeYCount;
                }
              } else {
              if(!inY[yev.idx]) {
                inY[yev.idx] = 1;
                ++activeYCount;
                }
              }
            }
          if(activeYCount > kMaxWaterBodyOverlapDepth) {
            size_t maxBodyIdx = 0;
            for(const size_t j : cand) {
              if(inY[j])
                maxBodyIdx = std::max(maxBodyIdx, overlapBoxes[j].bodyIdx);
              }
            error = formatWaterError(
                filePath, wPrefix + ".bodies[" + std::to_string(maxBodyIdx) + "]",
                "exceeds maximum overlapping water-body depth (" + std::to_string(kMaxWaterBodyOverlapDepth) + ")");
            return false;
            }
          }
        }
      for(const size_t j : cand)
        inXZ[j] = 0;
      }
    }

  std::unordered_map<std::string_view, size_t> portCountByBody;
  auto validatePortList = [&](const std::vector<WaterPortDef>& ports, std::string_view kind, size_t maxCount) -> bool {
    if(ports.size() > maxCount) {
      error = formatWaterError(
          filePath, wPrefix + "." + std::string(kind),
          "exceeds maximum count (" + std::to_string(maxCount) + ")");
      return false;
      }
    std::unordered_set<std::string_view> portIds;
    portIds.reserve(ports.size());
    for(size_t i = 0; i < ports.size(); ++i) {
      const auto& p = ports[i];
      const std::string prefix = wPrefix + "." + std::string(kind) + "[" + std::to_string(i) + "]";
      if(!validateWaterPortDef(p, prefix, filePath, error))
        return false;
      if(!portIds.insert(p.id).second) {
        error = formatWaterError(filePath, prefix + ".id", "duplicate water port id '" + p.id + "'");
        return false;
        }
      if(bodyIds.find(p.bodyId) == bodyIds.end()) {
        error = formatWaterError(filePath, prefix + ".body_id", "unknown water body '" + p.bodyId + "'");
        return false;
        }
      if(++portCountByBody[p.bodyId] > kMaxWaterPortsPerBody) {
        error = formatWaterError(
            filePath, prefix + ".body_id",
            "water body '" + p.bodyId + "' exceeds maximum port count (" + std::to_string(kMaxWaterPortsPerBody) + ")");
        return false;
        }
      }
    return true;
    };

  return validatePortList(w.sources, "sources", kMaxWaterSourcesPerWorld) &&
         validatePortList(w.sinks, "sinks", kMaxWaterSinksPerWorld);
  }

} // namespace detail

} // namespace modkit
