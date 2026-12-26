#include "rpg_rules.h"

#include "game/archery.h"
#include "game/inventory.h"
#include "modgamerules.h"
#include "modhost.h"
#include "modkit_text.h"
#include "rpg_story_programs.h"
#include "world/benchhooks.h"
#include "world/bullet.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/records/liveinstances.h"
#include "world/simhooks.h"
#include "world/world.h"
#include "worldadapter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace modkit {

namespace {

using detail::eqIgnoreCase;
using detail::toLowerAscii;

constexpr float kPi = 3.14159265358979323846f;

int32_t parseAttitudeName(std::string_view raw, int32_t fallback = ATT_HOSTILE) noexcept {
  const std::string k = toLowerAscii(raw);
  if(k == "friendly" || k == "att_friendly") return ATT_FRIENDLY;
  if(k == "neutral"  || k == "att_neutral")  return ATT_NEUTRAL;
  if(k == "angry"    || k == "att_angry")    return ATT_ANGRY;
  if(k == "hostile"  || k == "att_hostile")  return ATT_HOSTILE;
  return fallback;
  }

uint8_t parseGuildTraitName(std::string_view raw) noexcept {
  const std::string k = toLowerAscii(raw);
  if(k == "human")        return GuildTraits::Human;
  if(k == "orc")          return GuildTraits::Orc;
  if(k == "monster")      return GuildTraits::Monster;
  if(k == "undead")       return GuildTraits::Undead;
  if(k == "sinking_body") return GuildTraits::SinkingBody;
  if(k == "dragon")       return GuildTraits::Dragon;
  return 0;
  }

void seedStandaloneGuildValues(GuildRecord& values) {
  values = GuildRecord{};
  for(uint32_t i = 0; i < GuildRecord::count; ++i) {
    values.water_depth_knee[i]    = 70;
    values.water_depth_chest[i]   = 120;
    values.jumpup_height[i]       = 200;
    values.swim_time[i]           = 10000;
    values.dive_time[i]           = 30000;
    values.step_height[i]         = 60;
    values.jumplow_height[i]      = 110;
    values.jumpmid_height[i]      = 170;
    values.slide_angle[i]         = 60;
    values.slide_angle2[i]        = 5;
    values.disable_autoroll[i]    = 0;
    values.surface_align[i]       = 0;
    values.climb_heading_angle[i] = 50;
    values.climb_horiz_angle[i]   = 50;
    values.climb_ground_angle[i]  = 50;
    values.fight_range_base[i]    = 60;
    values.fight_range_fist[i]    = 50;
    values.fight_range_g[i]       = 100;
    values.fight_range_1hs[i]     = 70;
    values.fight_range_1ha[i]     = 70;
    values.fight_range_2hs[i]     = 100;
    values.fight_range_2ha[i]     = 100;
    values.falldown_height[i]     = 500;
    values.falldown_damage[i]     = 10;
    values.blood_disabled[i]      = 0;
    values.blood_max_distance[i]  = 500;
    values.blood_amount[i]        = 10;
    values.blood_flow[i]          = 0;
    values.turn_speed[i]          = 150;
    }
  }

void copyGuildValues(GuildRecord& dst, uint32_t idx, const GuildValuesDef& src, uint64_t mask) {
  if(idx >= GuildRecord::count)
    return;
  const auto hasBit = [mask](uint32_t bit) noexcept {
    return mask == 0 || (mask & (uint64_t(1) << bit)) != 0;
    };
  if(hasBit(0))  dst.water_depth_knee[idx]    = src.waterDepthKnee;
  if(hasBit(1))  dst.water_depth_chest[idx]   = src.waterDepthChest;
  if(hasBit(2))  dst.jumpup_height[idx]       = src.jumpupHeight;
  if(hasBit(3))  dst.swim_time[idx]           = src.swimTime;
  if(hasBit(4))  dst.dive_time[idx]           = src.diveTime;
  if(hasBit(5))  dst.step_height[idx]         = src.stepHeight;
  if(hasBit(6))  dst.jumplow_height[idx]      = src.jumplowHeight;
  if(hasBit(7))  dst.jumpmid_height[idx]      = src.jumpmidHeight;
  if(hasBit(8))  dst.slide_angle[idx]         = src.slideAngle;
  if(hasBit(9))  dst.slide_angle2[idx]        = src.slideAngle2;
  if(hasBit(10)) dst.disable_autoroll[idx]    = src.disableAutoroll;
  if(hasBit(11)) dst.surface_align[idx]       = src.surfaceAlign;
  if(hasBit(12)) dst.climb_heading_angle[idx] = src.climbHeadingAngle;
  if(hasBit(13)) dst.climb_horiz_angle[idx]   = src.climbHorizAngle;
  if(hasBit(14)) dst.climb_ground_angle[idx]  = src.climbGroundAngle;
  if(hasBit(15)) dst.fight_range_base[idx]    = src.fightRangeBase;
  if(hasBit(16)) dst.fight_range_fist[idx]    = src.fightRangeFist;
  if(hasBit(17)) dst.fight_range_g[idx]       = src.fightRangeG;
  if(hasBit(18)) dst.fight_range_1hs[idx]     = src.fightRange1hs;
  if(hasBit(19)) dst.fight_range_1ha[idx]     = src.fightRange1ha;
  if(hasBit(20)) dst.fight_range_2hs[idx]     = src.fightRange2hs;
  if(hasBit(21)) dst.fight_range_2ha[idx]     = src.fightRange2ha;
  if(hasBit(22)) dst.falldown_height[idx]     = src.falldownHeight;
  if(hasBit(23)) dst.falldown_damage[idx]     = src.falldownDamage;
  if(hasBit(24)) dst.blood_disabled[idx]      = src.bloodDisabled;
  if(hasBit(25)) dst.blood_max_distance[idx]  = src.bloodMaxDistance;
  if(hasBit(26)) dst.blood_amount[idx]        = src.bloodAmount;
  if(hasBit(27)) dst.blood_flow[idx]          = src.bloodFlow;
  if(hasBit(28)) dst.blood_emitter[idx]       = src.bloodEmitter;
  if(hasBit(29)) dst.blood_texture[idx]       = src.bloodTexture;
  if(hasBit(30)) dst.turn_speed[idx]          = src.turnSpeed;
  }

void copyGuildSlot(GuildRecord& dst, uint32_t dstIdx, uint32_t srcIdx) {
  if(dstIdx >= GuildRecord::count || srcIdx >= GuildRecord::count || dstIdx == srcIdx)
    return;
  dst.water_depth_knee[dstIdx]    = dst.water_depth_knee[srcIdx];
  dst.water_depth_chest[dstIdx]   = dst.water_depth_chest[srcIdx];
  dst.jumpup_height[dstIdx]       = dst.jumpup_height[srcIdx];
  dst.swim_time[dstIdx]           = dst.swim_time[srcIdx];
  dst.dive_time[dstIdx]           = dst.dive_time[srcIdx];
  dst.step_height[dstIdx]         = dst.step_height[srcIdx];
  dst.jumplow_height[dstIdx]      = dst.jumplow_height[srcIdx];
  dst.jumpmid_height[dstIdx]      = dst.jumpmid_height[srcIdx];
  dst.slide_angle[dstIdx]         = dst.slide_angle[srcIdx];
  dst.slide_angle2[dstIdx]        = dst.slide_angle2[srcIdx];
  dst.disable_autoroll[dstIdx]    = dst.disable_autoroll[srcIdx];
  dst.surface_align[dstIdx]       = dst.surface_align[srcIdx];
  dst.climb_heading_angle[dstIdx] = dst.climb_heading_angle[srcIdx];
  dst.climb_horiz_angle[dstIdx]   = dst.climb_horiz_angle[srcIdx];
  dst.climb_ground_angle[dstIdx]  = dst.climb_ground_angle[srcIdx];
  dst.fight_range_base[dstIdx]    = dst.fight_range_base[srcIdx];
  dst.fight_range_fist[dstIdx]    = dst.fight_range_fist[srcIdx];
  dst.fight_range_g[dstIdx]       = dst.fight_range_g[srcIdx];
  dst.fight_range_1hs[dstIdx]     = dst.fight_range_1hs[srcIdx];
  dst.fight_range_1ha[dstIdx]     = dst.fight_range_1ha[srcIdx];
  dst.fight_range_2hs[dstIdx]     = dst.fight_range_2hs[srcIdx];
  dst.fight_range_2ha[dstIdx]     = dst.fight_range_2ha[srcIdx];
  dst.falldown_height[dstIdx]     = dst.falldown_height[srcIdx];
  dst.falldown_damage[dstIdx]     = dst.falldown_damage[srcIdx];
  dst.blood_disabled[dstIdx]      = dst.blood_disabled[srcIdx];
  dst.blood_max_distance[dstIdx]  = dst.blood_max_distance[srcIdx];
  dst.blood_amount[dstIdx]        = dst.blood_amount[srcIdx];
  dst.blood_flow[dstIdx]          = dst.blood_flow[srcIdx];
  dst.blood_emitter[dstIdx]       = dst.blood_emitter[srcIdx];
  dst.blood_texture[dstIdx]       = dst.blood_texture[srcIdx];
  dst.turn_speed[dstIdx]          = dst.turn_speed[srcIdx];
  }

DamageValue evalRangeDamageG2(Npc& nother, Damage dmg, CollideMask bMsk) {
  auto& other = nother.handle();
  if((bMsk & COLL_APPLYDOUBLEDAMAGE) != 0)
    dmg *= 2;
  if((bMsk & COLL_APPLYHALVEDAMAGE) != 0)
    dmg /= 2;

  int32_t value      = 0;
  bool    invincible = true;
  for(unsigned int i = 0; i < DamageType::NUM; ++i) {
    if(dmg[size_t(i)] == 0)
      continue;
    const int32_t vd = std::max<int32_t>(dmg[size_t(i)] - other.protection[i], 0);
    if(other.protection[i] >= 0) {
      value     += vd;
      invincible = false;
      }
    }
  return DamageValue(value, true, invincible);
  }

void aggregateRangeStats(Npc& other, const Damage& dmg, int32_t& outWeaponDmg, int32_t& outVictimProt) {
  outWeaponDmg  = 0;
  outVictimProt = 0;
  for(unsigned int i = 0; i < DamageType::NUM; ++i) {
    if(dmg.val[i] > 0) {
      outWeaponDmg += dmg.val[i];
      const int32_t p = other.protection(Protection(i));
      if(p >= 0)
        outVictimProt += p;
      }
    }
  }

bool hasAnyPositiveDamage(const Damage& d) noexcept {
  for(int32_t v : d.val) {
    if(v > 0)
      return true;
    }
  return false;
  }

int32_t evalLearnBrackets(const std::vector<LearnBracket>& brackets, int32_t trainedValue) noexcept {
  for(const auto& br : brackets) {
    if(br.upTo < 0 || trainedValue < br.upTo)
      return br.lpCost;
    }
  if(!brackets.empty())
    return brackets.back().lpCost;
  return 1;
  }

const std::vector<LearnBracket>& defaultG2LearnBrackets() {
  static const std::vector<LearnBracket> kDefault = {
    {30, 1}, {60, 2}, {90, 3}, {120, 4}, {-1, 5}
    };
  return kDefault;
  }

int32_t fallbackFixedTalentCost(int32_t talent, int32_t skill, int32_t fallbackCost) noexcept {
  static constexpr std::array<uint8_t, 13> smith     = {2, 4, 4, 6, 6, 8, 8, 10, 10, 4, 6, 8, 10};
  static constexpr std::array<uint8_t, 15> alchemy   = {1, 3, 5, 1, 3, 5, 5, 20, 20, 10, 10, 20, 0, 8, 8};
  static constexpr std::array<uint8_t, 14> trophies  = {3, 3, 5, 3, 3, 1, 1, 1, 1, 3, 1, 3, 3, 3};
  static constexpr std::array<uint8_t, 3>  languages = {5, 10, 15};
  static constexpr std::array<uint8_t, 7>  wisp      = {0, 1, 2, 3, 4, 5, 5};
  static constexpr std::array<uint8_t, 76> runes     = {
     1, 3, 3, 5, 5,10,10, 5, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 1, 5,
     5, 3, 3,10, 3, 5, 5, 5, 5, 5,
    10,10, 5,10,10,15,10,10,15,20,
    20,10,20,20,20,20,20, 5, 5, 5,
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
    15, 5, 5, 5, 5, 5, 5, 5, 5, 5,
     5, 5,10, 5, 5,10
    };
  auto price = [&](const auto& tbl, int32_t fb) -> int32_t {
    if(skill < 0)
      return fb;
    const size_t idx = size_t(skill);
    return idx < tbl.size() ? int32_t(tbl[idx]) : fb;
    };
  switch(talent) {
    case TALENT_MAGE:             return (1 <= skill && skill <= 6) ? 5 : 0;
    case TALENT_ACROBAT:
    case TALENT_SNEAK:            return 5;
    case TALENT_PICKPOCKET:
    case TALENT_PICKLOCK:         return 10;
    case TALENT_SMITH:            return price(smith, 0);
    case TALENT_ALCHEMY:          return price(alchemy, 0);
    case TALENT_TAKEANIMALTROPHY: return price(trophies, 0);
    case TALENT_FOREIGNLANGUAGE:  return price(languages, 0);
    case TALENT_WISPDETECTOR:     return price(wisp, 0);
    case TALENT_RUNES:            return price(runes, fallbackCost);
    default:                      return 0;
    }
  }

std::string_view talentConfigKey(int32_t talent) noexcept {
  switch(talent) {
    case TALENT_MAGE:             return "mage";
    case TALENT_ACROBAT:          return "acrobat";
    case TALENT_SNEAK:            return "sneak";
    case TALENT_PICKPOCKET:       return "pickpocket";
    case TALENT_PICKLOCK:         return "picklock";
    case TALENT_SMITH:            return "smith";
    case TALENT_ALCHEMY:          return "alchemy";
    case TALENT_TAKEANIMALTROPHY: return "trophies";
    case TALENT_FOREIGNLANGUAGE:  return "languages";
    case TALENT_WISPDETECTOR:     return "wisp";
    case TALENT_RUNES:            return "runes";
    default:                      return {};
    }
  }

std::optional<int32_t> parseNpcTypeString(std::string_view raw) noexcept {
  const std::string k = toLowerAscii(raw);
  if(k == "npctype_ambient" || k == "ambient")         return int32_t(NpcType::G2_AMBIENT);
  if(k == "npctype_main" || k == "main")               return int32_t(NpcType::G2_MAIN);
  if(k == "npctype_friend" || k == "friend")           return int32_t(NpcType::G2_FRIEND);
  if(k == "npctype_ocambient" || k == "npctype_oc_ambient" || k == "oc_ambient")
    return int32_t(NpcType::G2_OC_AMBIENT);
  if(k == "npctype_ocmain" || k == "npctype_oc_main" || k == "oc_main")
    return int32_t(NpcType::G2_OC_MAIN);
  if(k == "npctype_bl_ambient" || k == "npctype_blambient" || k == "bl_ambient")
    return int32_t(NpcType::G2_BL_AMBIENT);
  if(k == "npctype_tal_ambient" || k == "tal_ambient") return int32_t(NpcType::G2_TAL_AMBIENT);
  if(k == "npctype_bl_main" || k == "npctype_blmain" || k == "bl_main")
    return int32_t(NpcType::G2_BL_MAIN);
  return std::nullopt;
  }

bool matchesArmorEntry(std::string_view entry, std::string_view itemSymOrId) noexcept {
  if(entry.empty() || itemSymOrId.empty())
    return false;
  const size_t entryColon = entry.find(':');
  const size_t symColon   = itemSymOrId.find(':');
  if(entryColon != std::string_view::npos && symColon != std::string_view::npos) {
    if(eqIgnoreCase(entry, itemSymOrId))
      return true;
    const std::string alias = ContentRegistry::canonicalAliasId(toLowerAscii(itemSymOrId));
    if(!alias.empty() && eqIgnoreCase(entry, alias))
      return true;
    return false;
    }
  const std::string_view entryLocal = (entryColon != std::string_view::npos) ? entry.substr(entryColon + 1) : entry;
  const std::string_view symLocal   = (symColon   != std::string_view::npos) ? itemSymOrId.substr(symColon + 1) : itemSymOrId;
  return eqIgnoreCase(entryLocal, symLocal);
  }

bool matchesArmorList(const std::vector<std::string>& list, std::string_view itemSymOrId) noexcept {
  for(const auto& entry : list) {
    if(matchesArmorEntry(entry, itemSymOrId))
      return true;
    }
  return false;
  }

} // namespace

// --- RpgDamageCalculator ---

DamageValue RpgDamageCalculator::damageValue(const RulesDef& rules,
                                             const GuildTraits& traits,
                                             const RngFn& randFn,
                                             Npc& src,
                                             Npc& other,
                                             const Bullet* bullet,
                                             bool useProvidedDamage,
                                             const Damage& spellDamage,
                                             CollideMask mask,
                                             int critRoll,
                                             int32_t spellId,
                                             const CombatFormulaFn& hookFn,
                                             std::string_view srcSym,
                                             std::string_view dstSym,
                                             bool benchActive,
                                             const BenchNoteFn& benchNote) {
  // Classify kind and resolvedSpellId cleanly for CombatFormulaInput.
  std::string kind = "melee";
  int32_t resolvedSpellId = 0;
  if(bullet != nullptr && bullet->isSpell()) {
    kind            = "spell";
    resolvedSpellId = bullet->spellId();
    } else if(bullet != nullptr) {
    kind            = "ranged";
    resolvedSpellId = 0;
    } else if(useProvidedDamage) {
    if(spellId >= 0) {
      kind            = "spell";
      resolvedSpellId = spellId;
      } else {
      kind            = "ranged";
      resolvedSpellId = 0;
      }
    } else {
    kind            = "melee";
    resolvedSpellId = 0;
    }

  DamageValue out;
  int32_t weaponDamage     = 0;
  int32_t victimProtection = 0;

  if(rules.combatFormula.mode == "gothic2") {
    if(bullet != nullptr) {
      const float dist       = bullet->pathLength();
      bool        noHit      = dist > rules.combatFormula.maxMagicRange;
      const bool  invincible = !checkDamageMask(src, other, bullet);
      Damage      dmg        = bullet->damage();
      aggregateRangeStats(other, dmg, weaponDamage, victimProtection);

      float zone = 1.f;
      if(!bullet->isSpell() && bullet->isPrecise()) {
        const float k = Archery::damageAt(bullet->draw());
        for(auto& v : dmg.val)
          v = int32_t(std::lround(float(v) * k));
        zone  = Archery::zoneDamage(bullet->hitZone());
        noHit = false;
        } else if(!bullet->isSpell()) {
        const float   d      = (other.position() - src.position()).length();
        const int32_t talent = int32_t(std::lround(bullet->hitChance() * 100.f));
        const int32_t chance = vanillaChance(rules, talent, d);
        const int32_t roll   = randFn ? int32_t(randFn(100, &src)) : 0;
        noHit = (roll >= chance);
        if(benchActive && benchNote) {
          const auto who = Bench::who(&other);
          const auto by  = Bench::who(&src);
          char buf[256];
          std::snprintf(buf, sizeof(buf),
                        "arrow dice %.*s: dist %.0f path %.0f talent %d chance %d roll %d, %s, by %.*s",
                        int(who.size()), who.data(), double(d), double(dist), int(talent), int(chance), int(roll),
                        noHit ? "miss" : "hit", int(by.size()), by.data());
          benchNote(buf);
          }
        }

      if(noHit) {
        out = DamageValue(0, false, invincible);
        } else if(invincible) {
        out = DamageValue(0, true, true);
        } else if((mask & (COLL_APPLYDAMAGE | COLL_APPLYDOUBLEDAMAGE | COLL_APPLYHALVEDAMAGE | COLL_DOEVERYTHING)) == 0) {
        out = DamageValue(0, true, true);
        } else {
        out = evalRangeDamageG2(other, dmg, mask);
        if(zone != 1.f)
          out.value = int32_t(std::lround(float(out.value) * zone));
        }
      } else if(useProvidedDamage) {
      aggregateRangeStats(other, spellDamage, weaponDamage, victimProtection);
      out = evalRangeDamageG2(other, spellDamage, mask);
      } else {
      // Melee sword / fist path: checkDamageMask MUST run before rand(100)!
      const int dtype = damageTypeMask(src);
      for(unsigned int i = 0; i < DamageType::NUM; ++i) {
        if((dtype & (1 << i)) == 0)
          continue;
        weaponDamage += src.handle().damage[i];
        const int32_t p = other.protection(Protection(i));
        if(p >= 0)
          victimProtection += p;
        }
      if(!checkDamageMask(src, other, nullptr)) {
        out = DamageValue(0, true, true);
        } else {
        const auto& hSrc = src.handle();
        Talent      tal  = TALENT_UNKNOWN;
        const int   str  = src.attribute(ATR_STRENGTH);
        int         critChance = (critRoll < 0) ? (randFn ? int(randFn(100, &src)) : 0) : critRoll;

        if(auto w = src.inventory().activeWeapon())
          tal = w->is2H() ? TALENT_2H : TALENT_1H;

        const bool isMonster = traits.has(int64_t(src.guild()), GuildTraits::Monster);
        if(rules.combatFormula.monstersAlwaysCrit && isMonster && tal == TALENT_UNKNOWN)
          critChance = -1;

        int32_t value      = 0;
        bool    invincible = true;
        const int32_t div  = std::max<int32_t>(1, rules.combatFormula.nonCritDivisor);
        for(unsigned int i = 0; i < DamageType::NUM; ++i) {
          if((dtype & (1 << i)) == 0)
            continue;
          const int32_t prot = other.protection(Protection(i));
          int32_t       vd   = std::max<int32_t>(str + hSrc.damage[i] - prot, 0);
          if(rules.combatFormula.useTalentCritRoll && src.hitChance(tal) <= critChance)
            vd = (vd - 1) / div;
          if(prot >= 0) {
            value     += vd;
            invincible = false;
            }
          }

        out          = DamageValue(value, true, invincible);
        out.critical = rules.combatFormula.useTalentCritRoll ? (src.hitChance(tal) > critChance) : true;
        }
      }

    if(out.hasHit && !out.invincible)
      out.value = std::max<int32_t>(out.value, rules.combatFormula.minDamage);
    } else {
    // Standalone "action_rpg" mode: preserve existing standalone damage math cleanly,
    // while treating negative protection (`prot < 0`) as immunity (`invincible = true`).
    int32_t raw        = 0;
    bool    invincible = false;
    if(useProvidedDamage) {
      const Damage& dmg = (bullet != nullptr && !hasAnyPositiveDamage(spellDamage))
                              ? bullet->damage()
                              : spellDamage;
      bool anyDamageComponent = false;
      bool anyImmune          = false;
      bool anyNonImmune       = false;
      for(size_t i = 0; i < PROT_MAX; ++i) {
        if(dmg.val[i] <= 0)
          continue;
        anyDamageComponent = true;
        const int32_t prot = other.protection(Protection(i));
        if(prot < 0) {
          anyImmune = true;
          continue;
          }
        anyNonImmune = true;
        raw += std::max<int32_t>(0, dmg.val[i] - prot);
        }
      invincible = anyDamageComponent && anyImmune && !anyNonImmune;
      if(invincible)
        raw = 0;
      aggregateRangeStats(other, dmg, weaponDamage, victimProtection);
      if(weaponDamage == 0)
        victimProtection = other.protection(PROT_MAGIC);
      } else if(bullet != nullptr) {
      const int32_t rawProt = other.protection(PROT_POINT);
      if(rawProt < 0) {
        invincible = true;
        raw        = 0;
        } else {
        const int32_t atk  = std::max<int32_t>(5, src.attribute(ATR_DEXTERITY));
        const int32_t prot = std::max<int32_t>(0, rawProt);
        raw                = std::max<int32_t>(5, atk - prot);
        }
      aggregateRangeStats(other, bullet->damage(), weaponDamage, victimProtection);
      if(weaponDamage == 0 && !invincible)
        victimProtection = std::max<int32_t>(0, rawProt);
      } else {
      const int dtype = damageTypeMask(src);
      if(dtype != 0) {
        bool anyImmune    = false;
        bool anyNonImmune = false;
        for(unsigned int i = 0; i < DamageType::NUM; ++i) {
          if((dtype & (1 << i)) == 0)
            continue;
          weaponDamage += src.handle().damage[i];
          const int32_t p = other.protection(Protection(i));
          if(p < 0)
            anyImmune = true;
          else {
            anyNonImmune      = true;
            victimProtection += p;
            }
          }
        invincible = anyImmune && !anyNonImmune;
        } else if(other.protection(PROT_EDGE) < 0) {
        invincible = true;
        }
      if(invincible) {
        raw = 0;
        } else {
        const int32_t atk  = std::max<int32_t>(5, src.attribute(ATR_STRENGTH));
        const int32_t prot = std::max<int32_t>(0, other.protection(PROT_EDGE));
        raw                = std::max<int32_t>(5, atk - prot);
        if(dtype == 0)
          victimProtection = prot;
        }
      }
    out = DamageValue(raw, true, invincible);
    }

  if(out.hasHit && !out.invincible && hookFn) {
    CombatFormulaInput in;
    in.attacker          = src.entityId();
    in.attackerSymbol    = std::string(srcSym);
    in.victim            = other.entityId();
    in.victimSymbol      = std::string(dstSym);
    in.kind              = std::move(kind);
    in.attackerStrength  = src.attribute(ATR_STRENGTH);
    in.attackerDexterity = src.attribute(ATR_DEXTERITY);
    in.weaponDamage      = weaponDamage;
    in.victimProtection  = victimProtection;
    in.spellId           = resolvedSpellId;
    in.defaultDamage     = out.value;
    in.critical          = out.critical;
    const auto res       = hookFn(in);
    if(res.handled) {
      out.value    = std::max<int32_t>(0, res.damage);
      out.critical = res.critical; // preserve out.hasHit and out.invincible
      }
    }

  return out;
  }

DamageValue RpgDamageCalculator::damageFall(const RulesDef& rules,
                                            const GuildRecord* guildVal,
                                            float gravity,
                                            Npc& npc,
                                            float speed) {
  if(!std::isfinite(speed))
    return DamageValue(0, false, false);

  if(rules.combatFormula.mode == "gothic2") {
    const uint32_t gl = std::min<uint32_t>(npc.guild(), GuildRecord::count - 1);
    const float    g  = (std::isfinite(gravity) && std::abs(gravity) > 1e-6f)
                          ? gravity
                          : rules.combatFormula.defaultFallGravity;
    if(!std::isfinite(g) || std::abs(g) <= 1e-6f)
      return DamageValue(0, false, false);
    const float    fallTime    = speed / g;
    const float    height      = 0.5f * std::abs(g) * fallTime * fallTime;
    const float    h0          = guildVal != nullptr ? float(guildVal->falldown_height[gl]) : 500.f;
    const float    dmgPerMeter = guildVal != nullptr ? float(guildVal->falldown_damage[gl]) : 20.f;
    const int32_t  prot        = npc.protection(PROT_FALL);

    DamageValue ret;
    ret.invincible = (prot < 0);
    const float rawVal = dmgPerMeter * (height - h0) / 100.f - float(prot);
    if(!std::isfinite(rawVal)) {
      ret.value = 0;
      return ret;
      }
    ret.value = int32_t(std::clamp<double>(double(rawVal),
                                           double(std::numeric_limits<int32_t>::min()),
                                           double(std::numeric_limits<int32_t>::max())));
    if(ret.value <= 0 || ret.invincible) {
      ret.value = 0;
      return ret;
      }
    ret.hasHit = true;
    return ret;
    }

  const float threshold = rules.fallDamageThreshold;
  if(speed <= threshold)
    return DamageValue(0, false);
  const int32_t prot = npc.protection(PROT_FALL);
  if(prot < 0)
    return DamageValue(0, false, true);
  const int32_t dmg = std::max<int32_t>(0, int32_t((speed - threshold) * 0.08f) - prot);
  return DamageValue(dmg, dmg > 0);
  }

int32_t RpgDamageCalculator::vanillaChance(const RulesDef& rules, int32_t hitChance, float distance) {
  if(rules.combatFormula.mode == "gothic2") {
    const float mn = std::max(rules.combatFormula.rangedChanceMinDist, 1.f);
    const float mx = std::max(rules.combatFormula.rangedChanceMaxDist, mn);
    const float h  = float(hitChance);
    const float c  = (distance <= mn) ? (100.f + (h - 100.f) * distance / mn) : (h - h * distance / mx);
    return std::max<int32_t>(0, int32_t(c));
    }
  return std::clamp<int32_t>(hitChance, 0, 100);
  }

float RpgDamageCalculator::meleeMultiplier(const RulesDef& rules,
                                           float speedCmS,
                                           float typicalCmS,
                                           float bladeFraction,
                                           float surfaceAngleDeg,
                                           size_t targetIndex) {
  const float speed = speedCmS / std::max(typicalCmS, 1.f);
  const float lever = 0.5f + 0.5f * std::clamp(bladeFraction, 0.f, 1.f);
  const float edge  = 0.5f + 0.5f * std::sin(std::clamp(surfaceAngleDeg, 0.f, 90.f) * kPi / 180.f);
  const float lo    = rules.combatFormula.meleeMultMin;
  const float hi    = std::max(lo, rules.combatFormula.meleeMultMax);
  const float decay = rules.combatFormula.meleeMultCleaveDecay;
  return std::clamp(speed * lever * edge, lo, hi) * std::pow(decay, float(targetIndex));
  }

Damage RpgDamageCalculator::rangeDamageValue(const RulesDef& rules, Npc& src) {
  if(rules.combatFormula.mode == "gothic2") {
    const int     dtype = damageTypeMask(src);
    const int32_t d     = src.attribute(ATR_DEXTERITY);
    Damage        ret{};
    for(unsigned int i = 0; i < DamageType::NUM; ++i) {
      if((dtype & (1 << i)) == 0)
        continue;
      ret[size_t(i)] = d + src.handle().damage[i];
      }
    return ret;
    }
  Damage d{};
  d[PROT_POINT] = std::max<int32_t>(5, src.attribute(ATR_DEXTERITY));
  return d;
  }

int32_t RpgDamageCalculator::damageTypeMask(Npc& src) {
  if(auto w = src.inventory().activeWeapon())
    return w->handle().damage_type;
  return src.handle().damage_type;
  }

bool RpgDamageCalculator::checkDamageMask(Npc& src, Npc& other, const Bullet* bullet) {
  auto& hOther = other.handle();
  if(bullet != nullptr) {
    auto dmg = bullet->damage();
    for(unsigned int i = 0; i < DamageType::NUM; ++i) {
      if(dmg[size_t(i)] > 0 && hOther.protection[i] >= 0)
        return true;
      }
    } else {
    const int dtype = damageTypeMask(src);
    for(unsigned int i = 0; i < DamageType::NUM; ++i) {
      if((dtype & (1 << i)) == 0)
        continue;
      return true;
      }
    }
  return false;
  }

// --- RpgGuildTable ---

RpgGuildTable::RpgGuildTable()
  : values(std::make_shared<GuildRecord>()) {
  initStandaloneDefaults();
  }

void RpgGuildTable::initStandaloneDefaults() {
  standaloneDefaults = true;
  count              = GuildRecord::count;
  tblSize            = 16;
  humanSep           = 8;
  orcSep             = int32_t(GuildRecord::count);
  defaultAttitudeVal = ATT_HOSTILE;

  traits             = GuildTraits{};
  traits.none        = GuildNone;
  traits.publicGuild = GuildNone;
  traits.beyondFlags = 0;
  traits.flags.assign(GuildRecord::count, 0);
  for(size_t i = 0; i < 8; ++i)
    traits.flags[i] = GuildTraits::Human | GuildTraits::SinkingBody;
  for(size_t i = 8; i < GuildRecord::count; ++i)
    traits.flags[i] = GuildTraits::Monster;

  seedStandaloneGuildValues(*values);

  attitudeMatrix.assign(count * count, ATT_NEUTRAL);
  for(size_t i = 0; i < count; ++i) {
    for(size_t j = 0; j < count; ++j) {
      const bool aMonster = traits.has(int64_t(i), GuildTraits::Monster);
      const bool bMonster = traits.has(int64_t(j), GuildTraits::Monster);
      attitudeMatrix[i * count + j] = (aMonster != bMonster) ? ATT_HOSTILE : ATT_NEUTRAL;
      }
    }

  toughGuyFlags.assign(count, false);
  callsGuardsFlags.assign(count, false);
  botheredByWeaponFlags.assign(count, true);
  jurisdictions.assign(count, {});
  symbols.assign(count, {});
  displayNames.assign(count, {});
  factions.assign(count, {});
  }

void RpgGuildTable::rebuild(const GuildRulesConfig* cfg,
                            const std::vector<GuildAttitudeOverride>* modOverrides) {
  if(cfg == nullptr ||
     (cfg->config.guildCount <= 0 && cfg->guilds.empty() && cfg->attitudes.empty() && cfg->monsterAttitudes.empty())) {
    initStandaloneDefaults();
    return;
    }

  standaloneDefaults = false;
  count              = std::clamp<size_t>(size_t(std::max<int32_t>(1, cfg->config.guildCount)), 1, GuildRecord::count);
  tblSize            = std::min(count, size_t(std::max<int32_t>(1, cfg->config.tableSize)));
  humanSep           = cfg->config.humanSeparator;
  orcSep             = cfg->config.orcSeparator;
  defaultAttitudeVal = parseAttitudeName(cfg->config.defaultAttitude, ATT_HOSTILE);

  traits             = GuildTraits{};
  traits.none        = uint32_t(std::max<int32_t>(0, cfg->config.noneGuild));
  traits.publicGuild = uint32_t(std::max<int32_t>(0, cfg->config.publicGuild));
  traits.beyondFlags = uint8_t(std::max<int32_t>(0, cfg->config.beyondFlags));
  traits.flags.assign(count, 0);

  seedStandaloneGuildValues(*values);
  toughGuyFlags.assign(count, false);
  callsGuardsFlags.assign(count, false);
  botheredByWeaponFlags.assign(count, true);
  jurisdictions.assign(count, {});
  symbols.assign(count, {});
  displayNames.assign(count, {});
  factions.assign(count, {});

  const bool hasHumanGuild = cfg->config.humanGuild >= 0 && uint32_t(cfg->config.humanGuild) < GuildRecord::count;
  const uint32_t humanIdx  = hasHumanGuild ? uint32_t(cfg->config.humanGuild) : 0u;
  bool humanHadExplicitValues = false;
  for(const auto& g : cfg->guilds) {
    if(g.id < 0 || size_t(g.id) >= count)
      continue;
    const size_t idx = size_t(g.id);
    uint8_t      tMask = 0;
    for(const auto& tr : g.traits)
      tMask |= parseGuildTraitName(tr);
    traits.flags[idx]          = tMask;
    toughGuyFlags[idx]         = g.isToughGuy;
    callsGuardsFlags[idx]      = g.callsGuards;
    botheredByWeaponFlags[idx] = g.botheredByWeapon;
    jurisdictions[idx]         = g.jurisdiction;
    symbols[idx]               = g.symbol;
    displayNames[idx]          = g.displayName;
    factions[idx]              = g.faction;
    if(hasHumanGuild && idx == humanIdx && g.hasValues) {
      copyGuildValues(*values, humanIdx, g.values, g.valuesFieldMask);
      humanHadExplicitValues = true;
      }
    }

  // GIL_PUBLIC fallback inheritance: guilds [0 .. publicGuild) inherit base values from humanGuild
  // before each guild overlays its own explicitly specified fields.
  if(humanHadExplicitValues) {
    const uint32_t pubLim = std::min<uint32_t>(GuildRecord::count, uint32_t(std::max<int32_t>(0, cfg->config.publicGuild)));
    for(uint32_t i = 0; i < pubLim; ++i) {
      if(i != humanIdx)
        copyGuildSlot(*values, i, humanIdx);
      }
    }

  for(const auto& g : cfg->guilds) {
    if(g.id < 0 || size_t(g.id) >= count)
      continue;
    const size_t idx = size_t(g.id);
    if(g.hasValues && idx < GuildRecord::count && (!humanHadExplicitValues || idx != humanIdx))
      copyGuildValues(*values, uint32_t(idx), g.values, g.valuesFieldMask);
    }

  attitudeMatrix.assign(count * count, defaultAttitudeVal);
  for(const auto& e : cfg->attitudes) {
    if(e.from < 0 || e.to < 0)
      continue;
    const size_t fr = size_t(e.from);
    const size_t to = size_t(e.to);
    if(fr < count && to < count)
      attitudeMatrix[fr * count + to] = parseAttitudeName(e.attitude, defaultAttitudeVal);
    }

  auto applyMonsterAtt = [&](int32_t from, int32_t to, int32_t att) {
    auto setCell = [&](int32_t r, int32_t c) {
      if(r >= 0 && c >= 0 && size_t(r) < count && size_t(c) < count)
        attitudeMatrix[size_t(r) * count + size_t(c)] = att;
      };
    const bool fromSep = (humanSep >= 0 && from == humanSep);
    const bool toSep   = (humanSep >= 0 && to   == humanSep);
    if(fromSep && toSep) {
      for(size_t i = 0; i < count; ++i) {
        if(!traits.has(int64_t(i), GuildTraits::Human))
          continue;
        for(size_t j = 0; j < count; ++j) {
          if(traits.has(int64_t(j), GuildTraits::Human))
            setCell(int32_t(i), int32_t(j));
          }
        }
      } else if(toSep) {
      for(size_t g = 0; g < count; ++g) {
        if(traits.has(int64_t(g), GuildTraits::Human))
          setCell(from, int32_t(g));
        }
      } else if(fromSep) {
      for(size_t g = 0; g < count; ++g) {
        if(traits.has(int64_t(g), GuildTraits::Human))
          setCell(int32_t(g), to);
        }
      } else {
      setCell(from, to);
      }
    };
  for(const auto& e : cfg->monsterAttitudes)
    applyMonsterAtt(e.from, e.to, parseAttitudeName(e.attitude, defaultAttitudeVal));

  // Replay explicit mod attitude patches last so mod overrides to `attitudes` win over
  // base `monster_attitudes` (matching GameScript::initNpc precedence).
  if(modOverrides != nullptr) {
    for(const auto& ov : *modOverrides) {
      const int32_t att = parseAttitudeName(ov.attitude, defaultAttitudeVal);
      if(ov.monsterTable) {
        applyMonsterAtt(ov.from, ov.to, att);
        } else if(ov.from >= 0 && ov.to >= 0 && size_t(ov.from) < count && size_t(ov.to) < count) {
        attitudeMatrix[size_t(ov.from) * count + size_t(ov.to)] = att;
        }
      }
    }
  }

Attitude RpgGuildTable::guildAttitude(const Npc& p0, const Npc& p1, bool nonHostile) const {
  if(nonHostile || SimHooks::navDemosNonhostileTarget(p0) || SimHooks::navDemosNonhostileTarget(p1))
    return ATT_NEUTRAL;
  if(standaloneDefaults) {
    if(&p0 == &p1)
      return ATT_FRIENDLY;
    const bool aMonster = traits.has(int64_t(p0.guild()), GuildTraits::Monster);
    const bool bMonster = traits.has(int64_t(p1.guild()), GuildTraits::Monster);
    return (aMonster != bMonster) ? ATT_HOSTILE : ATT_NEUTRAL;
    }
  const size_t g0 = std::min<size_t>(count - 1, p0.guild());
  const size_t g1 = std::min<size_t>(count - 1, p1.guild());
  return Attitude(attitudeMatrix[g0 * count + g1]);
  }

Attitude RpgGuildTable::personAttitude(const Npc& p0, const Npc& p1, bool nonHostile) const {
  if(nonHostile || SimHooks::navDemosNonhostileTarget(p0) || SimHooks::navDemosNonhostileTarget(p1))
    return ATT_NEUTRAL;
  if(standaloneDefaults && &p0 == &p1)
    return ATT_FRIENDLY;
  if(!p0.isPlayer() && !p1.isPlayer())
    return guildAttitude(p0, p1, nonHostile);
  const Npc&     npc = p0.isPlayer() ? p1 : p0;
  const Attitude att = npc.attitude();
  if(att != ATT_NULL)
    return att;
  return guildAttitude(p0, p1, nonHostile);
  }

bool RpgGuildTable::isFriendlyFire(const Npc& src, const Npc& dst, size_t partyMemberAivarIdx) const {
  if(src.isPlayer() || &src == &dst)
    return false;
  if(personAttitude(src, dst) == ATT_FRIENDLY)
    return true;
  if(partyMemberAivarIdx < NpcRecord::aivar_count && dst.isPlayer() &&
     src.handlePtr() != nullptr && src.handlePtr()->aivar[partyMemberAivarIdx] != 0)
    return true;
  return false;
  }

void RpgGuildTable::setGuildAttitude(int32_t g1, int32_t att, int32_t g2) {
  if(g1 < 0 || g2 < 0 || size_t(g1) >= count || size_t(g2) >= count)
    return;
  attitudeMatrix[size_t(g1) * count + size_t(g2)] = att;
  }

int32_t RpgGuildTable::getGuildAttitude(int32_t g1, int32_t g2) const {
  if(g1 < 0 || g2 < 0 || size_t(g1) >= count || size_t(g2) >= count)
    return ATT_HOSTILE;
  return attitudeMatrix[size_t(g1) * count + size_t(g2)];
  }

void RpgGuildTable::exchangeAttitudes(const int32_t* table, size_t tableSide) {
  if(table == nullptr || tableSide == 0)
    return;
  const size_t lim = std::min(tableSide, count);
  for(size_t i = 0; i < lim; ++i)
    std::copy_n(table + i * tableSide, lim, attitudeMatrix.data() + i * count);
  }

void RpgGuildTable::applyOverrides(const std::vector<GuildAttitudeOverride>& overrides) {
  for(const auto& ov : overrides) {
    if(ov.from < 0 || ov.to < 0)
      continue;
    const size_t fr = size_t(ov.from);
    const size_t to = size_t(ov.to);
    if(fr < count && to < count)
      attitudeMatrix[fr * count + to] = parseAttitudeName(ov.attitude, defaultAttitudeVal);
    }
  }

void RpgGuildTable::reconcileLoadedAttitudes(const std::vector<int32_t>& savedAtts) {
  if(savedAtts.empty())
    return;
  const size_t savedSide = size_t(std::lround(std::sqrt(double(savedAtts.size()))));
  if(savedSide == 0 || savedSide * savedSide != savedAtts.size())
    return;
  if(savedSide == count) {
    attitudeMatrix = savedAtts;
    return;
    }
  const size_t copySide = std::min(savedSide, count);
  for(size_t r = 0; r < copySide; ++r)
    std::copy_n(savedAtts.data() + r * savedSide, copySide, attitudeMatrix.data() + r * count);
  }

bool RpgGuildTable::isToughGuy(uint32_t guild, int32_t aivarTough) const noexcept {
  return aivarTough == 1 || (guild < toughGuyFlags.size() && toughGuyFlags[guild]);
  }

bool RpgGuildTable::wantsToCallGuards(uint32_t guild, int32_t selfPartyMember) const noexcept {
  if(selfPartyMember != 0)
    return false;
  return guild < callsGuardsFlags.size() && callsGuardsFlags[guild];
  }

bool RpgGuildTable::isBotheredByWeapon(uint32_t guild) const noexcept {
  return guild < botheredByWeaponFlags.size() ? botheredByWeaponFlags[guild] : true;
  }

std::string_view RpgGuildTable::jurisdiction(uint32_t guild) const noexcept {
  return guild < jurisdictions.size() ? std::string_view(jurisdictions[guild]) : std::string_view{};
  }

std::string_view RpgGuildTable::guildSymbol(uint32_t guild) const noexcept {
  return guild < symbols.size() ? std::string_view(symbols[guild]) : std::string_view{};
  }

std::string_view RpgGuildTable::guildDisplayName(uint32_t guild) const noexcept {
  if(guild < displayNames.size() && !displayNames[guild].empty())
    return displayNames[guild];
  return guildSymbol(guild);
  }

std::string_view RpgGuildTable::guildFaction(uint32_t guild) const noexcept {
  return guild < factions.size() ? std::string_view(factions[guild]) : std::string_view{};
  }

bool RpgGuildTable::isGuildWolf(uint32_t guild) const noexcept {
  return guildSymbol(guild) == "GIL_WOLF";
  }

bool RpgGuildTable::isBanditGuild(uint32_t guild) const noexcept {
  return guildSymbol(guild) == "GIL_BDT";
  }

// --- RpgProgression ---

int32_t RpgProgression::xpRequiredForLevel(const RulesDef& rules, int32_t targetLevel) {
  if(rules.progression.mode == "gothic2") {
    if(targetLevel <= 0)
      return 0;
    if(!rules.xpThresholds.empty()) {
      const size_t idx = size_t(targetLevel);
      if(idx < rules.xpThresholds.size())
        return rules.xpThresholds[idx];
      const int32_t last  = rules.xpThresholds.back();
      const int32_t extra = int32_t(idx - rules.xpThresholds.size() + 1);
      return last + extra * std::max<int32_t>(1, rules.progression.xpPerLevelStep);
      }
    const int64_t step  = std::max<int32_t>(1, rules.progression.xpPerLevelStep);
    const int64_t total = step * int64_t(targetLevel) * int64_t(targetLevel + 1) / 2;
    return int32_t(std::min<int64_t>(total, std::numeric_limits<int32_t>::max()));
    }
  return rules.xpRequiredForLevel(targetLevel);
  }

namespace {

int32_t clampAddI32(int32_t a, int64_t b) noexcept {
  const int64_t sum = int64_t(a) + b;
  return int32_t(std::clamp<int64_t>(
      sum, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
  }

} // namespace

int32_t RpgProgression::nextLevelExpThresholdG2(const RulesDef& rules, int32_t currentLevel, int32_t currentExpNext) {
  const int32_t nextLvl     = currentLevel + 1;
  const int32_t upcomingLvl = currentLevel + 2;
  if(!rules.xpThresholds.empty() && upcomingLvl >= 0 && size_t(upcomingLvl) < rules.xpThresholds.size())
    return rules.xpThresholds[size_t(upcomingLvl)];
  const int64_t step  = std::max<int32_t>(1, rules.progression.xpPerLevelStep);
  const int64_t delta = int64_t(std::max<int32_t>(1, nextLvl + 1)) * step;
  return clampAddI32(currentExpNext, delta);
  }

int32_t RpgProgression::attributeLearnCost(const RulesDef& rules, std::string_view attrKey, int32_t trainedValue) {
  const std::string key = toLowerAscii(attrKey);
  if(auto it = rules.progression.attrLearnBrackets.find(key); it != rules.progression.attrLearnBrackets.end())
    return evalLearnBrackets(it->second, trainedValue);
  if(key == "str" || key == "dex" || key == "mana_max")
    return evalLearnBrackets(defaultG2LearnBrackets(), trainedValue);
  return 0;
  }

int32_t RpgProgression::combatTalentStepCost(const RulesDef& rules, int32_t trainedPercent, int32_t points) {
  if(points <= 0)
    return 0;
  const auto& brackets = rules.progression.combatTalentLearnBrackets.empty()
                           ? defaultG2LearnBrackets()
                           : rules.progression.combatTalentLearnBrackets;
  return evalLearnBrackets(brackets, trainedPercent) * points;
  }

int32_t RpgProgression::talentLearnCost(const RulesDef& rules, int32_t talent, int32_t skill, int32_t trainedPercent) {
  if(talent == TALENT_1H || talent == TALENT_2H || talent == TALENT_BOW || talent == TALENT_CROSSBOW)
    return combatTalentStepCost(rules, trainedPercent, skill);

  const std::string_view key = talentConfigKey(talent);
  if(!key.empty()) {
    if(auto it = rules.progression.fixedTalentCosts.find(std::string(key));
       it != rules.progression.fixedTalentCosts.end() && !it->second.empty()) {
      const auto& tbl = it->second;
      if(talent == TALENT_ACROBAT || talent == TALENT_SNEAK ||
         talent == TALENT_PICKPOCKET || talent == TALENT_PICKLOCK) {
        if(tbl.size() == 1)
          return tbl[0];
        }
      if(skill >= 0 && size_t(skill) < tbl.size())
        return tbl[size_t(skill)];
      if(talent == TALENT_RUNES)
        return rules.progression.fixedTalentFallbackCost;
      return 0;
      }
    }
  return fallbackFixedTalentCost(talent, skill, rules.progression.fixedTalentFallbackCost);
  }

LevelUpOutcome RpgProgression::applyLevelUpG2(const RulesDef& rules, Npc& hero, int32_t amount, const LevelUpFn& hookFn) {
  LevelUpOutcome out;
  auto& h        = hero.handle();
  out.oldLevel   = h.level;
  out.newLevel   = h.level;
  out.newExp     = h.exp;
  out.newExpNext = h.exp_next;
  if(amount <= 0)
    return out;

  h.exp      = clampAddI32(h.exp, amount);
  out.newExp = h.exp;

  if(h.level == 0) {
    if(rules.xpThresholds.size() > 1)
      h.exp_next = std::max<int32_t>(1, rules.xpThresholds[1]);
    else
      h.exp_next = std::max<int32_t>(1, rules.progression.xpPerLevelStep);
    }
  out.newExpNext = h.exp_next;

  if(h.exp >= h.exp_next) {
    out.leveledUp  = true;
    out.newLevel   = clampAddI32(h.level, 1);
    h.level        = out.newLevel;
    h.exp_next     = nextLevelExpThresholdG2(rules, out.oldLevel, h.exp_next);
    out.newExpNext = h.exp_next;

    int32_t lp = rules.progression.lpPerLevel;
    int32_t hp = rules.progression.hpPerLevel;
    if(hookFn) {
      LevelUpHookInput in;
      in.entity   = hero.entityId();
      in.oldLevel = out.oldLevel;
      in.newLevel = out.newLevel;
      in.totalXp  = out.newExp;
      in.lpGained = lp;
      in.hpGained = hp;
      const auto res = hookFn(in);
      if(res.modified) {
        lp = res.lpGained;
        hp = res.hpGained;
        }
      }
    out.lpGained = lp;
    out.hpGained = hp;
    h.lp                          = clampAddI32(h.lp, lp);
    h.attribute[ATR_HITPOINTSMAX] = clampAddI32(h.attribute[ATR_HITPOINTSMAX], hp);
    h.attribute[ATR_HITPOINTS]    = clampAddI32(h.attribute[ATR_HITPOINTS], hp);
    }
  return out;
  }

// --- RpgInventoryTransfer ---

TransferResult RpgInventoryTransfer::run(Npc* giver,
                                         Npc* taker,
                                         uint32_t itemId,
                                         int32_t amount,
                                         std::string_view previousItemName,
                                         const TransferNoticeConfig& text,
                                         const ItemRecord* preparedRecord,
                                         uint32_t preparedSymbolIdx,
                                         const ContentRegistry* reg,
                                         const MakePreparedRecordFn& makePrepared) {
  TransferResult result;
  if(preparedRecord != nullptr && preparedSymbolIdx != itemId)
    return result;
  const bool giving = (giver != nullptr && giver->isPlayer());
  if(giving && amount > int32_t(giver->itemCount(itemId)))
    return result;
  if(taker != nullptr) {
    const ContentRegistry* effectiveReg = reg != nullptr ? reg : &taker->world().contentRegistry();
    if(const auto* arch = effectiveReg->findItemByRuntimeId(itemId); arch != nullptr && arch->disabled)
      return result;
    }

  result.value = 1;
  if(amount == 0)
    return result;

  if(amount > 0) {
    if(giver != nullptr)
      giver->delItem(itemId, uint32_t(amount));
    if(taker != nullptr) {
      if(preparedRecord != nullptr && taker->getItem(itemId) == nullptr) {
        std::shared_ptr<ItemRecord> rec;
        if(makePrepared) {
          rec = makePrepared();
          } else {
          auto inst = std::make_shared<ItemInstance>();
          static_cast<ItemRecord&>(*inst) = *preparedRecord;
          inst->setRecordIdentity(itemId);
          rec = std::move(inst);
          }
        auto stack = std::make_unique<Item>(taker->world(), std::move(rec), itemId);
        stack->setCount(size_t(amount));
        result.item = taker->addItem(std::move(stack));
        } else {
        result.item = taker->addItem(itemId, size_t(amount));
        }
      result.itemChanged = true;
      }
    }

  if(result.itemChanged)
    result.itemName = (result.item != nullptr) ? result.item->handle().name : std::string{};
  else
    result.itemName = std::string(previousItemName);

  if(giving || (taker != nullptr && taker->isPlayer())) {
    auto& notice = result.notice.emplace();
    if(itemId == text.gold) {
      notice.text  = std::to_string(amount);
      notice.text += giving ? text.goldGiven : text.goldTaken;
      notice.y     = giving ? text.goldGivenY : text.goldTakenY;
      } else {
      if(amount == 1) {
        notice.text  = *result.itemName;
        notice.text += giving ? text.itemGiven : text.itemTaken;
        } else {
        notice.text  = std::to_string(amount);
        notice.text += giving ? text.itemsGiven : text.itemsTaken;
        notice.text += " (" + *result.itemName + ")";
        }
      notice.y = giving ? text.itemGivenY : text.itemTakenY;
      }
    }
  return result;
  }

// --- RpgTradeQuote ---

int32_t RpgTradeQuote::buyBasePrice(const RulesDef& rules, int32_t itemCost) {
  return int32_t(std::ceil(rules.trade.buyMultiplier * float(itemCost)));
  }

int32_t RpgTradeQuote::sellBasePrice(const RulesDef& rules, int32_t itemCost) {
  return int32_t(std::ceil(rules.trade.sellMultiplier * float(itemCost)));
  }

int32_t RpgTradeQuote::applyQuote(ModHost* mh,
                                  World& wrld,
                                  EntityId buyer,
                                  EntityId seller,
                                  ItemUid uid,
                                  int32_t basePrice,
                                  bool isBuying) {
  if(mh == nullptr || !mh->hasTradeQuoteHook() || basePrice <= 0)
    return basePrice;
  RealWorldAdapter adapter(wrld);
  return mh->evaluateTradeQuote(adapter, buyer, seller, uid, basePrice, isBuying);
  }

// --- RpgCrimeRules ---

bool RpgCrimeRules::isCrimeExpired(const RulesDef& rules, int32_t crime, int32_t crimeDay, int32_t currentDay,
                                   int32_t maxExpirableCrime) {
  return crime <= maxExpirableCrime && crimeDay < (currentDay - rules.crime.crimeExpireDays);
  }

bool RpgCrimeRules::isWitnessExempt(const RulesDef& rules, int32_t guild) {
  for(int32_t g : rules.crime.witnessExemptGuilds) {
    if(g == guild)
      return true;
    }
  return false;
  }

int32_t RpgCrimeRules::jurisdictionIndex(const RulesDef& rules, int32_t guild, int32_t npcType) {
  if(rules.crime.jurisdictions.empty()) {
    const bool city    = (guild == 1 || guild == 2 || guild == 3);
    const bool oldCamp = city && (npcType == int32_t(NpcType::G2_OC_AMBIENT) ||
                                  npcType == int32_t(NpcType::G2_OC_MAIN));
    if(oldCamp) return 0;
    if(city)    return 1;
    if(guild == 4 || guild == 5) return 2;
    if(guild == 7 || guild == 8) return 3;
    if(npcType == int32_t(NpcType::G2_BL_MAIN) || npcType == int32_t(NpcType::G2_BL_AMBIENT))
      return 4;
    return -1;
    }

  static constexpr std::array<const char*, 5> kOrder = {"oldcamp", "city", "monastery", "farm", "bl"};
  for(size_t idx = 0; idx < kOrder.size(); ++idx) {
    const auto it = rules.crime.jurisdictions.find(kOrder[idx]);
    if(it == rules.crime.jurisdictions.end())
      continue;
    const auto& jr = it->second;
    if(jr.guilds.empty() && jr.npcTypes.empty())
      continue;
    const bool guildOk = jr.guilds.empty() ||
                         (std::find(jr.guilds.begin(), jr.guilds.end(), guild) != jr.guilds.end());
    bool typeOk = jr.npcTypes.empty();
    if(!typeOk) {
      for(const auto& nt : jr.npcTypes) {
        if(const auto parsed = parseNpcTypeString(nt); parsed.has_value() && *parsed == npcType) {
          typeOk = true;
          break;
          }
        }
      }
    if(guildOk && typeOk)
      return int32_t(idx);
    }
  return -1;
  }

bool RpgCrimeRules::isBotheredByWeapon(const RulesDef& rules, const RpgGuildTable& guilds,
                                       Attitude att, uint32_t guild) {
  if(rules.crime.botheredByWeaponIgnoreFriendly && att == ATT_FRIENDLY)
    return false;
  return guilds.isBotheredByWeapon(guild);
  }

bool RpgCrimeRules::isToughGuy(const RpgGuildTable& guilds, uint32_t guild, int32_t aivarTough) {
  return guilds.isToughGuy(guild, aivarTough);
  }

bool RpgCrimeRules::wantsToCallGuards(const RpgGuildTable& guilds, uint32_t guild, int32_t selfPartyMember) {
  return guilds.wantsToCallGuards(guild, selfPartyMember);
  }

bool RpgCrimeRules::isFakeBanditArmor(const RulesDef& rules, std::string_view upperItemSym) {
  return matchesArmorList(rules.crime.disguises.banditArmors, upperItemSym);
  }

bool RpgCrimeRules::isFakePirateArmor(const RulesDef& rules, std::string_view upperItemSym) {
  return matchesArmorList(rules.crime.disguises.pirateArmors, upperItemSym);
  }

bool RpgCrimeRules::isRangerArmor(const RulesDef& rules, std::string_view upperItemSym) {
  return matchesArmorList(rules.crime.disguises.rangerArmors, upperItemSym);
  }

bool RpgCrimeRules::matchesGuildArmor(const RulesDef& rules, uint32_t guild, std::string_view upperItemSym) {
  const auto it = rules.crime.disguises.guildArmors.find(std::to_string(guild));
  if(it == rules.crime.disguises.guildArmors.end())
    return false;
  return matchesArmorList(it->second, upperItemSym);
  }

// --- RpgTradeInventory & RpgTrophyRuntime ---

void RpgTradeInventory::apply(Npc& trader, const TradeDef& trade, int32_t chapter,
                              ModStateStore* store, RpgStoryProgramRunner* story) {
  if(trade.disabled)
    return;
  auto& world = trader.world();
  const auto& reg = world.contentRegistry();
  const auto* hero = world.player();
  const auto yes = story ? story->intConstant("TRUE").value_or(1) : 1;
  const auto no  = story ? story->intConstant("FALSE").value_or(0) : 0;
  auto matches = [&](const TradeCondition& condition) {
    if(!condition.fact.empty()) {
      if(condition.fact.find(':') != std::string::npos)
        return store && store->hasFact(condition.fact);
      return story && story->globalInt(condition.fact).value_or(no) == yes;
      }
    if(!hero)
      return false;
    for(const auto& symbol : condition.heroGuilds) {
      const auto* guild = reg.guildRules().findGuildBySymbol(symbol);
      const auto id = guild ? guild->id : (story ? story->intConstant(symbol).value_or(-1) : -1);
      if(id == int32_t(hero->guild()))
        return true;
      }
    return false;
    };
  auto grantList = [&](const std::vector<TradeGrantDef>& grants) {
    for(const auto& g : grants) {
      if(g.amount == 0)
        continue;
      if(story && !g.itemSymbol.empty()) {
        // Imported grants may refer to a mutable script variable holding an item ID.
        if(const auto value = story->globalInt(detail::toUpperAscii(g.itemSymbol))) {
          if(*value > 0 && !story->rulesRef().isItemDisabledOrRemoved(uint32_t(*value)))
            trader.addItem(uint32_t(*value), g.amount);
          continue;
          }
        }
      const auto item = world.rules().findItemInstance(g.itemSymbol.empty() ? g.itemId : g.itemSymbol);
      if(item && (!story || !story->rulesRef().isItemDisabledOrRemoved(uint32_t(*item))))
        trader.addItem(*item, g.amount);
      }
    };

  for(const auto& batch : trade.batches) {
    if(batch.minimumChapter && chapter < *batch.minimumChapter)
      continue;
    if(!batch.condition.empty() && !matches(batch.condition))
      continue;

    // Preserve existing save keys and imported script latches.
    std::string latch, key;
    if(batch.once && !batch.id.empty()) {
      const auto name = detail::toUpperAscii(batch.id);
      const auto value = story ? story->globalInt(name) : std::nullopt;
      if(value) {
        if(*value != no)
          continue;
        latch = name;
        } else if(store) {
        key = "trade_batch:" + trade.id + ":" + batch.id;
        if(store->hasOnceKey(trade.ownerMod, key))
          continue;
        }
      }
    grantList(batch.grants);
    if(!batch.bonusCondition.empty() && matches(batch.bonusCondition))
      grantList(batch.bonusGrants);
    grantList(batch.followingGrants);
    if(!latch.empty())
      story->setGlobalInt(latch, yes);
    else if(!key.empty())
      store->markOnceKey(trade.ownerMod, key);
    }
  }

bool RpgTrophyRuntime::matchesTarget(Npc& victim,
                                     std::string_view targetStr,
                                     const ContentRegistry& reg,
                                     const MatchContext& ctx) {
  auto toUpper = [](std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for(char c : s)
      out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
    return out;
    };

  if(targetStr.starts_with("species:")) {
    const std::string_view specSuffix = targetStr.substr(8);
    const std::string upperSpec = toUpper(specSuffix);
    std::optional<int32_t> speciesVal;
    if(ctx.intConstant) {
      speciesVal = ctx.intConstant(upperSpec);
      if(!speciesVal.has_value() && !upperSpec.starts_with("ID_"))
        speciesVal = ctx.intConstant("ID_" + upperSpec);
      }
    if(!speciesVal.has_value() && !upperSpec.empty() &&
       std::all_of(upperSpec.begin(), upperSpec.end(), [](char c) { return c >= '0' && c <= '9'; }))
      speciesVal = int32_t(std::atoi(upperSpec.c_str()));
    if(!speciesVal.has_value())
      return false;
    const size_t idx = size_t(std::max<int32_t>(0, ctx.aivarSpeciesIdx));
    if(idx >= std::size(victim.handle().aivar))
      return false;
    const int32_t actorSpecies = victim.handle().aivar[idx];
    const int32_t selfSpecies  = ctx.selfActor ? ctx.selfActor->handle().aivar[idx] : 0;
    return actorSpecies == *speciesVal || selfSpecies == *speciesVal;
    }

  const uint32_t victimSym = uint32_t(victim.instanceSymbol());
  if(const auto npcRt = reg.runtimeIdOfNpc(targetStr))
    return victimSym == *npcRt;
  if(ctx.symbolNpcId) {
    const size_t colon = targetStr.find(':');
    const std::string_view sym = (colon != std::string_view::npos) ? targetStr.substr(colon + 1) : targetStr;
    if(const auto symId = ctx.symbolNpcId(toUpper(sym)))
      return victimSym == *symId;
    }
  return false;
  }

bool RpgTrophyRuntime::matchesTalent(const TrophyDef& def, const MatchContext& ctx) {
  if(def.talent.empty() || def.talent == "unconditional")
    return true;
  if(def.talent.starts_with("random_")) {
    const size_t drawIdx = size_t(std::atoi(def.talent.substr(7).c_str()));
    if(!ctx.randomDrawRoll)
      return false;
    const auto roll = ctx.randomDrawRoll(drawIdx);
    if(!roll.has_value())
      return false;
    if(def.chanceThreshold < 0)
      return true;
    return def.chanceExact ? (*roll == def.chanceThreshold) : (*roll <= def.chanceThreshold);
    }
  if(!ctx.hasTalentIndex)
    return false;
  if(std::all_of(def.talent.begin(), def.talent.end(), [](char c) { return c >= '0' && c <= '9'; }))
    return ctx.hasTalentIndex(size_t(std::atoi(def.talent.c_str())));
  if(ctx.intConstant) {
    std::string upper;
    upper.reserve(def.talent.size());
    for(char c : def.talent)
      upper.push_back(char(std::toupper(static_cast<unsigned char>(c))));
    if(const auto talConst = ctx.intConstant(upper); talConst.has_value() && *talConst >= 0)
      return ctx.hasTalentIndex(size_t(*talConst));
    }
  return false;
  }

size_t RpgTrophyRuntime::grantTrophy(Npc& victim,
                                     const TrophyDef& def,
                                     const ContentRegistry& reg,
                                     const RngFn& randFn,
                                     const GrantItemFn& grantFn) {
  size_t granted = 0;
  for(const auto& g : def.grants) {
    if(g.amount == 0 || g.chance <= 0.f)
      continue;
    if(g.chance < 1.f) {
      const uint32_t roll = randFn ? randFn(1000u, &victim) : 0u;
      if(float(roll) >= g.chance * 1000.f)
        continue;
      }
    const auto* item = reg.findItem(g.itemId);
    if(item == nullptr || item->disabled)
      continue;
    if(grantFn) {
      grantFn(victim, item->runtimeId, g.amount);
      granted += g.amount;
      } else if(victim.addItem(item->runtimeId, g.amount) != nullptr) {
      granted += g.amount;
      }
    }
  return granted;
  }

size_t RpgTrophyRuntime::applyDeathTrophies(Npc& victim,
                                            const ContentRegistry& reg,
                                            const RngFn& randFn,
                                            const MatchContext& ctx) {
  const size_t givenIdx = size_t(std::max<int32_t>(0, ctx.aivarGivenIdx));
  if(givenIdx < std::size(victim.handle().aivar) && victim.handle().aivar[givenIdx] != 0)
    return 0;

  size_t granted = 0;
  std::unordered_set<std::string> matchedChoiceGroups;
  std::unordered_set<std::string> evaluatedIds;

  auto choiceGroupKeyOf = [](const TrophyDef& def) -> std::string {
    const size_t colon = def.id.find(':');
    const std::string_view local = (colon != std::string_view::npos) ? std::string_view(def.id).substr(colon + 1)
                                                                      : std::string_view(def.id);
    if(local.starts_with("trophy_rand_")) {
      const std::string_view tail = local.substr(12);
      const size_t sep1 = tail.find('_');
      const size_t sep2 = (sep1 != std::string_view::npos) ? tail.find('_', sep1 + 1) : std::string_view::npos;
      if(sep1 != std::string_view::npos && sep2 != std::string_view::npos)
        return "rand_" + std::string(tail.substr(0, sep2));
      }
    if(def.talent.starts_with("random_"))
      return def.talent;
    return {};
    };

  std::vector<const TrophyDef*> candidates;
  const auto* arch = reg.findNpcByRuntimeId(victim.instanceSymbol());
  if(arch != nullptr) {
    for(const auto* tr : reg.trophiesForTarget(arch->id)) {
      if(tr != nullptr && !tr->disabled && evaluatedIds.insert(tr->id).second)
        candidates.push_back(tr);
      }
    }
  for(const auto& [id, def] : reg.trophies()) {
    (void)id;
    if(def.disabled || !def.target.starts_with("species:"))
      continue;
    if(!matchesTarget(victim, def.target, reg, ctx))
      continue;
    if(evaluatedIds.insert(def.id).second)
      candidates.push_back(&def);
    }

  std::sort(candidates.begin(), candidates.end(), [](const TrophyDef* a, const TrophyDef* b) {
    return a->id < b->id;
    });

  for(const TrophyDef* defPtr : candidates) {
    const TrophyDef& def = *defPtr;
    const std::string groupKey = choiceGroupKeyOf(def);
    if(!groupKey.empty() && matchedChoiceGroups.contains(groupKey))
      continue;
    if(!matchesTalent(def, ctx))
      continue;
    granted += grantTrophy(victim, def, reg, randFn);
    if(!groupKey.empty())
      matchedChoiceGroups.insert(groupKey);
    }

  if(givenIdx < std::size(victim.handle().aivar))
    victim.handle().aivar[givenIdx] = 1;
  return granted;
  }

} // namespace modkit
