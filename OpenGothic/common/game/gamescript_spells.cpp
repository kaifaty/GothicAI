#include "gamescript.h"

#include "game/definitions/nativebasecatalog.h"
#include "game/gamesession.h"
#include "gameservices.h"
#include "gothic.h"
#include "graphics/visualfx.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/modcontent.h"
#include "modkit/rpg_effects.h"
#include "resources.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/statuseffects.h"
#include "world/world.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <ranges>
#include <string>

namespace {

std::string upperStr(std::string_view in) {
  std::string out;
  out.reserve(in.size());
  for(char c : in)
    out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  return out;
  }

std::string lowerStr(std::string_view in) {
  std::string out;
  out.reserve(in.size());
  for(char c : in)
    out.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  return out;
  }

std::string spellUpperTag(const GameScript& script, const modkit::SpellDef& def, int32_t spellId) {
  const size_t colon = def.id.find(':');
  std::string_view tail = (colon != std::string_view::npos) ? std::string_view(def.id).substr(colon + 1) : std::string_view(def.id);
  if(tail.starts_with("spell_"))
    tail.remove_prefix(6);
  if(!tail.empty() && tail != "transform")
    return upperStr(tail);
  std::string_view tag = script.spellTag(spellId);
  if(!tag.empty() && upperStr(tag) != "TRANSFORM")
    return upperStr(tag);
  if(spellId >= 47 && spellId <= 58) {
    static constexpr std::string_view kTrfTags[] = {
      "TRFSHEEP", "TRFSCAVENGER", "TRFGIANTRAT", "TRFGIANTBUG", "TRFWOLF", "TRFWARAN",
      "TRFSNAPPER", "TRFWARG", "TRFFIREWARAN", "TRFLURKER", "TRFSHADOWBEAST", "TRFDRAGONSNAPPER",
      };
    return std::string(kTrfTags[spellId - 47]);
    }
  return upperStr(!tag.empty() ? tag : std::string_view(def.name));
  }

struct StockSpellMeta {
  int32_t          id = 0;
  std::string_view costSymbol;
  std::string_view effectKind = "damage";
  std::string_view paymentMode = "scroll_or_rune";
  std::string_view preCastMode = "none";
  bool             isCharge = false;
  std::string_view transformNpc;
  std::string_view tpWaypoint;
  std::string_view tpWorld;
  std::string_view healSymbol;
  std::string_view summonHero;
  std::string_view summonNpc;
  uint32_t         summonCount = 1;
  uint32_t         summonLifeMs = 500000;
  std::string_view summonOrder = "after";
  std::string_view victimStatus;
  std::string_view applyStatus;
  };

constexpr StockSpellMeta kStockSpellMeta[] = {
  { 0, "SPL_COST_PALLIGHT",            "light",     "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  { 1, "SPL_COST_PALLIGHTHEAL",        "heal",      "scroll_or_rune", "none",                 false, {}, {}, {}, "SPL_HEAL_PALLIGHTHEAL", {}, {}, 1, 500000, "after", {}, {}},
  { 2, "SPL_COST_PALHOLYBOLT",         "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  { 3, "SPL_COST_PALMEDIUMHEAL",       "heal",      "scroll_or_rune", "none",                 false, {}, {}, {}, "SPL_HEAL_PALMEDIUMHEAL", {}, {}, 1, 500000, "after", {}, {}},
  { 4, "SPL_COST_PALREPELEVIL",        "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  { 5, "SPL_COST_PALFULLHEAL",         "heal",      "scroll_or_rune", "none",                 false, {}, {}, {}, "SPL_HEAL_PALFULLHEAL", {}, {}, 1, 500000, "after", {}, {}},
  { 6, "SPL_COST_PALDESTROYEVIL",      "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  { 7, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "NW_PAL_SECRETCHAMBER",    "NEWWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  { 8, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "HAFEN",                   "NEWWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  { 9, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "KLOSTER",                 "NEWWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  {10, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "BIGFARM",                 "NEWWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  {11, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "XARDAS",                  "NEWWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  {12, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "LEVELCHANGE",             "NEWWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  {13, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "SPAWN_MOLERAT02_SPAWN01", "OLDWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  {14, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "OC_MAGE_CENTER",          "OLDWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  {15, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "DT_E3_03",                "OLDWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  {16, "SPL_COST_TELEPORT",            "teleport",  "scroll_or_rune", "none",                 false, {}, "NW_TAVERNE_04",           "NEWWORLD_ZEN", {}, {}, {}, 1, 500000, "after", {}, {}},
  {18, "SPL_COST_LIGHT",               "light",     "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {19, "SPL_COST_FIREBOLT",            "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_burn", {}},
  {20, "SPL_COST_ICEBOLT",             "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {21, "SPL_COST_LIGHTHEAL",           "heal",      "scroll_or_rune", "none",                 false, {}, {}, {}, "SPL_HEAL_LIGHTHEAL", {}, {}, 1, 500000, "after", {}, {}},
  {22, "SPL_COST_SUMMONGOBLINSKELETON","summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_GOBBO_SKELETON", "GOBBO_SKELETON", 1, 500000, "after", {}, {}},
  {23, "SPL_COST_INSTANTFIREBALL",     "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_burn", {}},
  {24, "SPL_COST_ZAP",                 "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {25, "SPL_COST_SUMMONWOLF",          "summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_WOLF", "WOLF", 1, 500000, "after", {}, {}},
  {26, "STEP_WINDFIST",                "damage",    "charge_step",    "none",                 true,  {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {27, "SPL_COST_SLEEP",               "status",    "scroll_or_rune", "sleep_prepay_state",   false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_sleep", {}},
  {28, "SPL_COST_MEDIUMHEAL",          "heal",      "scroll_or_rune", "none",                 false, {}, {}, {}, "SPL_HEAL_MEDIUMHEAL", {}, {}, 1, 500000, "after", {}, {}},
  {29, "SPL_COST_LIGHTNINGFLASH",      "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {30, "STEP_CHARGEFIREBALL",          "damage",    "charge_step",    "none",                 true,  {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_burn", {}},
  {31, "SPL_COST_SUMMONSKELETON",      "summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_SKELETON", "SKELETON", 1, 500000, "before", {}, {}},
  {32, "SPL_COST_FEAR",                "fear",      "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_flee", {}},
  {33, "SPL_COST_ICECUBE",             "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_freeze", {}},
  {34, "STEP_CHARGEZAP",               "damage",    "charge_step",    "none",                 true,  {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_burn", {}},
  {35, "SPL_COST_SUMMONGOLEM",         "summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_GOLEM", "STONEGOLEM", 1, 500000, "after", {}, {}},
  {36, "SPL_COST_DESTROYUNDEAD",       "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {37, "STEP_FIRESTORM",               "damage",    "charge_step",    "none",                 true,  {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_burn", {}},
  {38, "SPL_COST_INSTANTFIRESTORM",    "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_burn", {}},
  {39, "SPL_COST_ICEWAVE",             "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_freeze", {}},
  {40, "SPL_COST_SUMMONDEMON",         "summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_DEMON", "DEMON", 1, 1000000, "after", {}, {}},
  {41, "SPL_COST_FULLHEAL",            "heal",      "scroll_or_rune", "none",                 false, {}, {}, {}, "SPL_HEAL_FULLHEAL", {}, {}, 1, 500000, "after", {}, {}},
  {42, "SPL_COST_FIRERAIN",            "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_burn", {}},
  {43, "SPL_COST_BREATHOFDEATH",       "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {44, "SPL_COST_MASSDEATH",           "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {45, "SPL_COST_ARMYOFDARKNESS",      "summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_SKELETON", "SKELETON", 6, 800000, "after", {}, {}},
  {46, "SPL_COST_SHRINK",              "status",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_shrink", {}},
  {47, "SPL_COST_TRFSHEEP",            "transform", "scroll_or_rune", "none",                 false, "SHEEP", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {48, "SPL_COST_TRFSCAVENGER",        "transform", "scroll_or_rune", "none",                 false, "SCAVENGER", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {49, "SPL_COST_TRFGIANTRAT",         "transform", "scroll_or_rune", "none",                 false, "GIANT_RAT", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {50, "SPL_COST_TRFGIANTBUG",         "transform", "scroll_or_rune", "none",                 false, "GIANT_BUG", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {51, "SPL_COST_TRFWOLF",             "transform", "scroll_or_rune", "none",                 false, "WOLF", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {52, "SPL_COST_TRFWARAN",            "transform", "scroll_or_rune", "none",                 false, "WARAN", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {53, "SPL_COST_TRFSNAPPER",          "transform", "scroll_or_rune", "none",                 false, "SNAPPER", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {54, "SPL_COST_TRFWARG",             "transform", "scroll_or_rune", "none",                 false, "WARG", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {55, "SPL_COST_TRFFIREWARAN",        "transform", "scroll_or_rune", "none",                 false, "FIREWARAN", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {56, "SPL_COST_TRFLURKER",           "transform", "scroll_or_rune", "none",                 false, "LURKER", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {57, "SPL_COST_TRFSHADOWBEAST",      "transform", "scroll_or_rune", "none",                 false, "SHADOWBEAST", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {58, "SPL_COST_TRFDRAGONSNAPPER",    "transform", "scroll_or_rune", "none",                 false, "DRAGONSNAPPER", {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {59, "SPL_COST_CHARM",               "status",    "scroll_or_rune", "charm_clear_aggro",    false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {60, "SPL_COST_MASTEROFDISASTER",    "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {61, "SPL_COST_DEATHBOLT",           "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {62, "SPL_COST_DEATHBALL",           "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {63, "SPL_COST_CONCUSSIONBOLT",      "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {70, "SPL_COST_THUNDERSTORM",        "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {71, "SPL_COST_WHIRLWIND",           "status",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_whirlwind", {}},
  {72, "SPL_COST_WATERFIST",           "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {73, "SPL_COST_ICELANCE",            "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {74, "SPL_COST_INFLATE",             "status",    "scroll_or_rune", "inflate_prepay_state", false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_inflate", {}},
  {75, "SPL_COST_GEYSER",              "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {81, "SPL_COST_SWARM",               "status",    "scroll_or_rune", "swarm_scroll_pay_rune",false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_swarm", {}},
  {82, "SPL_COST_GREENTENTACLE",       "status",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_greententacle", {}},
  {84, "SPL_COST_SUMMONGUARDIAN",      "summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_GUARDIAN", "STONEGUARDIAN", 1, 500000, "both", {}, {}},
  {85, "SPL_COST_ENERGYBALL",          "damage",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {86, "SPL_COST_SUCKENERGY",          "status",    "scroll_or_rune", "suck_energy",          false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", "base_gothic:magic_suckenergy", {}},
  {87, "SPL_COST_SKULL",               "damage",    "scroll_or_drain","none",                 false, {}, {}, {}, {}, {}, {}, 1, 500000, "after", {}, {}},
  {88, "SPL_COST_SUMMONZOMBIE",        "summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_ZOMBIE", "ZOMBIE01", 1, 500000, "after", {}, {}},
  {89, "SPL_COST_SUMMONMUD",           "summon",    "scroll_or_rune", "none",                 false, {}, {}, {}, {}, "SUMMONED_MUD", "UNDEAD_MUD", 1, 1000000, "after", {}, {}},
  };

void populateStockCollision(int32_t id, modkit::SpellCollisionDef& c) {
  switch(id) {
    case 71: // Whirlwind
      c.wetOrDownOnly = true; c.sturdyRejects = true; c.excludeImmortal = true; c.gateGuardDamageOnly = true;
      c.excludeGuilds = {GIL_Gargoyle, GIL_SHADOWBEAST, GIL_Stoneguardian, GIL_FIREGOLEM, GIL_ICEGOLEM};
      break;
    case 70: // Thunderstorm
    case 73: // IceLance
      c.wetOrDownOnly = true; c.elementalModifier = "cold";
      if(id == 73) c.baseMask = COLL_APPLYDAMAGE;
      break;
    case 75: // Geyser
      c.wetOrDownOnly = true; c.sturdyRejects = true; c.dontKill = true; c.baseMask = COLL_APPLYDAMAGE;
      c.excludeGuilds = {GIL_Stoneguardian, GIL_FIREGOLEM, GIL_ICEGOLEM};
      break;
    case 72: // WaterFist
      c.wetOrDownOnly = true; c.dragonHalfDamage = true; c.trollHalfDamage = true; c.fireDoubleDamage = true;
      c.dontKill = true; c.baseMask = COLL_APPLYDAMAGE;
      break;
    case 85: // EnergyBall
      c.wetOrDownOnly = true; c.undeadHalfDamage = true;
      break;
    case 86: // SuckEnergy
      c.wetOrDownOnly = true; c.maxDistanceCm = 1000.f; c.excludeImmortal = true; c.excludeNonHuman = true;
      c.excludeGuilds = {GIL_DMT};
      break;
    case 82: // GreenTentacle
      c.wetOrDownOnly = true; c.skipGateGuards = true; c.excludeMonsterIds = {"ID_SKELETON_MAGE"};
      c.excludeGuilds = {GIL_Gargoyle, GIL_HARPY, GIL_DRAGON, GIL_TROLL, GIL_DEMON, GIL_BLOODFLY};
      break;
    case 81: // Swarm
      c.wetOrDownOnly = true; c.excludeUndead = true; c.sturdyRejects = true;
      c.gateGuardDamageOnly = true; c.nonHumanDamageOnly = true;
      c.excludeGuilds = {GIL_Stoneguardian, GIL_DMT, GIL_Gargoyle, GIL_BLOODFLY, GIL_FIREGOLEM, GIL_ICEGOLEM};
      break;
    case 87: // Skull
      c.wetOrDownOnly = true; c.excludeUndead = true;
      break;
    case 26: // WindFist
      c.maxDistanceCm = 1000.f;
      break;
    case 24: // Zap
    case 34: // ChargeZap
    case 63: // ConcussionBolt
      c.allowDead = false; c.downOnlyReject = true; c.dontKill = true; c.baseMask = COLL_APPLYDAMAGE;
      break;
    case 19: case 23: case 30: case 37: case 38: case 42: case 61: case 62:
      c.wetOrDownOnly = true; c.elementalModifier = "heat"; c.sturdyAppliesDamageOnly = true;
      if(id == 38) c.casterExceptionGuilds = {GIL_DMT};
      if(id == 42) { c.casterExceptionGuilds = {GIL_DMT}; c.excludeGuilds = {GIL_DMT}; }
      break;
    case 20: case 33: case 39:
      c.wetOrDownOnly = true; c.elementalModifier = "cold"; c.sturdyAppliesDamageOnly = true;
      break;
    case 29: // LightningFlash
      c.lightningWetProbe = true; c.casterExceptionGuilds = {GIL_DMT}; c.excludeGuilds = {GIL_DMT};
      break;
    case 32: // Fear
      c.skipGateGuards = true; c.excludeEvil = true;
      c.excludeGuilds = {GIL_TROLL, GIL_SWAMPSHARK, GIL_SUMMONED_GOLEM, GIL_STONEGOLEM, GIL_ICEGOLEM, GIL_FIREGOLEM};
      break;
    case 36: // DestroyUndead
      c.requireUndead = true; c.maxTargetHpMaxSymbol = "SPL_DAMAGE_DESTROYUNDEAD";
      break;
    case 43: // BreathOfDeath
      c.excludeUndead = true; c.maxDistanceCm = 1000.f; c.dragonHalfDamage = true; c.nonHeroHalfDamage = true;
      break;
    case 44: // MassDeath
      c.excludeUndead = true; c.dragonHalfDamage = true;
      break;
    case 60: // MasterOfDisaster
      c.requireEvil = true; c.wetOrDownOnly = true;
      break;
    case 46: // Shrink
      c.wetOrDownOnly = true; c.excludeGuilds = {GIL_DRAGON};
      break;
    case 2: // PalHolyBolt
      c.requireEvil = true;
      break;
    case 4: // PalRepelEvil
      c.requireEvil = true; c.maxTargetHpMaxSymbol = "SPL_DAMAGE_PALREPELEVIL"; c.overHpMaxHalfDamage = true;
      break;
    case 6: // PalDestroyEvil
      c.requireEvil = true; c.maxTargetHpMaxSymbol = "SPL_DAMAGE_PALDESTROYEVIL";
      break;
    default:
      break;
    }
  }

void populateStockSpellDef(const GameScript& script, int32_t spellId, std::string_view tag,
                           const SpellDefinitions* spells, const SpellRecord* baselineSpell,
                           std::string_view aniLetter, modkit::SpellDef& out) {
  out.id        = "base_gothic:spell_" + lowerStr(tag);
  out.runtimeId = spellId;
  out.name      = std::string(tag);
  out.ownerMod  = "base_gothic";
  out.vfx       = "spellFX_" + std::string(tag);
  out.castAnim  = std::string(aniLetter);
  out.scrollManaCost = script.globalIntSymbol("SPL_COST_SCROLL").value_or(5);

  if(baselineSpell != nullptr || spells != nullptr) {
    const auto& rec = baselineSpell != nullptr ? *baselineSpell : spells->find(tag);
    out.timePerMana                 = rec.time_per_mana;
    out.damage                      = rec.damage_per_level;
    out.damageTypeMask              = uint32_t(rec.damage_type);
    out.hasExplicitDamageTypeMask   = rec.damage_type != 0;
    out.spellType                   = rec.spell_type == SpellCategory::SPELL_GOOD ? "good"
                                      : (rec.spell_type == SpellCategory::SPELL_NEUTRAL ? "neutral" : "bad");
    out.canTurnDuringInvest         = rec.can_turn_during_invest != 0;
    out.canChangeTargetDuringInvest = rec.can_change_target_during_invest != 0;
    out.isMultiEffect               = rec.is_multi_effect != 0;
    out.targetCollectAlgo           = rec.target_collect_algo;
    out.targetCollectType           = rec.target_collect_type;
    out.range                       = float(rec.target_collect_range);
    out.targetCollectAzi            = rec.target_collect_azi;
    out.targetCollectElev           = rec.target_collect_elev;
    if(rec.damage_type & (1 << DamageType::FIRE))         out.damageType = "fire";
    else if(rec.damage_type & (1 << DamageType::EDGE))    out.damageType = "edge";
    else if(rec.damage_type & (1 << DamageType::BLUNT))   out.damageType = "blunt";
    else if(rec.damage_type & (1 << DamageType::POINT))   out.damageType = "point";
    else if(rec.damage_type & (1 << DamageType::FLY))     out.damageType = "fly";
    else if(rec.damage_type & (1 << DamageType::BARRIER)) out.damageType = "barrier";
    else if(rec.damage_type & (1 << DamageType::FALL))    out.damageType = "fall";
    else                                                  out.damageType = "magic";
    }

  const auto metaIt = std::ranges::find(kStockSpellMeta, spellId, &StockSpellMeta::id);
  if(metaIt != std::end(kStockSpellMeta)) {
    out.costMana     = script.globalIntSymbol(metaIt->costSymbol).value_or(out.costMana);
    out.effectKind   = std::string(metaIt->effectKind);
    out.paymentMode  = std::string(metaIt->paymentMode);
    out.preCastMode  = std::string(metaIt->preCastMode);
    out.isCharge     = metaIt->isCharge;
    out.transformNpc = std::string(metaIt->transformNpc);
    out.teleportWaypoint = std::string(metaIt->tpWaypoint);
    out.worldId          = std::string(metaIt->tpWorld);
    out.victimStatus     = std::string(metaIt->victimStatus);
    out.applyStatus      = std::string(metaIt->applyStatus);
    if(metaIt->isCharge)
      out.manaPerLevel = out.costMana;
    if(!metaIt->healSymbol.empty())
      out.healAmount = script.globalIntSymbol(metaIt->healSymbol).value_or(0);
    if(!metaIt->summonHero.empty() || !metaIt->summonNpc.empty()) {
      modkit::SpellSummonDef s;
      s.heroNpc        = std::string(metaIt->summonHero);
      s.npcNpc         = std::string(metaIt->summonNpc);
      s.count          = metaIt->summonCount;
      s.lifetimeMs     = metaIt->summonLifeMs;
      s.selectionOrder = std::string(metaIt->summonOrder);
      out.summon       = std::move(s);
      }
    } else if(spellId == 46) {
    out.costMana   = 300;
    out.effectKind = "status";
    out.victimStatus = "base_gothic:magic_shrink";
    } else {
    const std::string sym = "SPL_COST_" + upperStr(tag);
    out.costMana = script.globalIntSymbol(sym).value_or(0);
    }

  populateStockCollision(spellId, out.collision);
  }

bool hasSpellCastLevelParam(int32_t spellId) {
  return spellId == 24 || spellId == 26 || spellId == 30 || spellId == 34 ||
         spellId == 37 || spellId == 43 || spellId == 45;
  }

} // namespace

void GameScript::registerStockSpells(modkit::ContentRegistry& registry) const {
  std::string err;
  for(size_t i = 0; i < spellFxInstanceNames.size(); ++i) {
    const auto& tag = spellFxInstanceNames[i];
    if(tag.empty())
      continue;
    const std::string_view ani = i < spellFxAniLetters.size() ? std::string_view(spellFxAniLetters[i]) : "FIB";
    const SpellRecord* baselineSpell = nullptr;
    if(auto it = baselineStockSpells.find(upperStr(tag)); it != baselineStockSpells.end())
      baselineSpell = &it->second;
    modkit::SpellDef def;
    populateStockSpellDef(*this, int32_t(i), tag, spells.get(), baselineSpell, ani, def);
    registry.registerStockSpell(def.id, int32_t(i), std::move(def), err);
    }
  }

void GameScript::registerStockStatuses(modkit::ContentRegistry& registry) const {
  std::string err;
  const auto reg = [&](std::string id, std::string name, uint64_t durMs, uint64_t tickMs, int32_t hpDelta,
                       float speed, std::string ctrl, std::string aiState, std::string vfx, std::string sfx,
                       std::string dmgType) {
    modkit::StatusEffectDef def;
    def.spec.id             = std::move(id);
    def.spec.durationMs     = durMs;
    def.spec.tickIntervalMs = tickMs;
    def.spec.hpTickDelta    = hpDelta;
    def.spec.moveSpeedScale = speed;
    def.spec.aiStateHint    = std::move(aiState);
    def.spec.controlFlag    = std::move(ctrl);
    def.spec.vfx            = std::move(vfx);
    def.spec.sfx            = std::move(sfx);
    def.spec.damageType     = std::move(dmgType);
    def.name                = std::move(name);
    def.ownerMod            = "base_gothic";
    registry.registerStatusEffect(std::move(def), err);
    };
  const int32_t tFreeze   = std::max(1, globalIntSymbol("SPL_TIME_FREEZE").value_or(19)) * 1000;
  const int32_t tSleep    = std::max(1, globalIntSymbol("SPL_TIME_SLEEP").value_or(30)) * 1000;
  const int32_t tFear     = std::max(1, globalIntSymbol("SPL_TIME_FEAR").value_or(5)) * 1000;
  const int32_t tInflate  = std::max(1, globalIntSymbol("SPL_TIME_INFLATE").value_or(19)) * 1000;
  const int32_t tSwarm    = std::max(1, globalIntSymbol("SPL_TIME_SWARM").value_or(6)) * 1000;
  const int32_t tTentacle = std::max(1, globalIntSymbol("SPL_TIME_GREENTENTACLE").value_or(20)) * 1000;
  const int32_t tSuck     = std::max(1, globalIntSymbol("SPL_TIME_SUCKENERGY").value_or(9)) * 1000;
  const int32_t tWhirl    = std::max(1, globalIntSymbol("SPL_TIME_WHIRLWIND").value_or(10)) * 1000;
  const int32_t dFreeze   = -std::max(1, globalIntSymbol("SPL_FREEZE_DAMAGE").value_or(2));
  const int32_t dBurn     = -std::max(1, globalIntSymbol("SPL_MAGICBURN_DAMAGE_PER_SEC").value_or(1));
  const int32_t dInflate  = -std::max(1, globalIntSymbol("SPL_INFLATE_DAMAGE").value_or(5));
  const int32_t dSwarm    = -std::max(1, globalIntSymbol("SPL_SWARM_DAMAGE").value_or(80));
  const int32_t dSuck     = -std::max(1, globalIntSymbol("SPL_SUCKENERGY_DAMAGE").value_or(100));
  const int32_t dWhirl    = -std::max(1, globalIntSymbol("SPL_WHIRLWIND_DAMAGE").value_or(1));

  reg("base_gothic:magic_freeze",       "Magic Freeze",   uint64_t(tFreeze),  1000, dFreeze,  0.f,   "freeze",    "ZS_MAGICFREEZE",  "spellFX_IceCube",            "MFX_ICECUBE_CAST", "magic");
  reg("base_gothic:magic_burn",         "Magic Burn",     5000,               1000, dBurn,    1.f,   "none",      "ZS_MAGICBURN",    "spellFX_Firestorm",          {},                 "fire");
  reg("base_gothic:magic_flee",         "Magic Flee",     uint64_t(tFear),    0,    0,        1.15f, "flee",      "ZS_MAGICFLEE",    "spellFX_Fear",               "MFX_FEAR_CAST",    "magic");
  reg("base_gothic:magic_sleep",        "Magic Sleep",    uint64_t(tSleep),   0,    0,        0.f,   "sleep",     "ZS_MAGICSLEEP",   "spellFX_Sleep",              "MFX_SLEEP_CAST",   "magic");
  reg("base_gothic:magic_inflate",      "Inflate",        uint64_t(tInflate), 1000, dInflate, 0.f,   "inflate",   "ZS_INFLATE",      "spellFX_Inflate",            {},                 "magic");
  reg("base_gothic:magic_swarm",        "Swarm",          uint64_t(tSwarm),   1000, dSwarm,   0.5f,  "root",      "ZS_SWARM",        "spellFX_Swarm",              {},                 "magic");
  reg("base_gothic:magic_greententacle","Green Tentacle", uint64_t(tTentacle),0,    0,        0.f,   "root",      "ZS_GREENTENTACLE","spellFX_Greententacle",      {},                 "magic");
  reg("base_gothic:magic_suckenergy",   "Suck Energy",    uint64_t(tSuck),    1000, dSuck,    0.f,   "root",      "ZS_SUCKENERGY",   "spellFX_SuckEnergy_BloodFly",{},                 "magic");
  reg("base_gothic:magic_whirlwind",    "Whirlwind",      uint64_t(tWhirl),   1000, dWhirl,   0.f,   "whirlwind", "ZS_WHIRLWIND",    "spellFX_Whirlwind",          {},                 "magic");
  reg("base_gothic:magic_shrink",       "Shrink",         60000,              0,    0,        0.7f,  "shrink",    "ZS_MAGICSHRINK",  "spellFX_Shrink",             {},                 "magic");
  reg("base_gothic:speed_boost",        "Speed Boost",    uint64_t(std::max(1000, globalIntSymbol("SPEED_BOOST").value_or(15000))),
                                                                              0,    0,        1.35f, "none",      {},                {},                           {},                 {});
  }

const modkit::ContentRegistry* GameScript::activeSpellRegistry() const {
  return &owner.contentRegistry();
  }

const modkit::SpellDef* GameScript::fallbackStockSpellDef(int32_t spellId) {
  if(const auto* reg = owner.contentRegistry().findSpellByRuntimeId(spellId))
    return reg;
  if(const auto it = fallbackSpellDefs.find(spellId); it != fallbackSpellDefs.end())
    return &it->second;
  if(spellId < 0 || size_t(spellId) >= spellFxInstanceNames.size())
    return nullptr;
  const auto& tag = spellFxInstanceNames[size_t(spellId)];
  if(tag.empty())
    return nullptr;
  const std::string_view ani = size_t(spellId) < spellFxAniLetters.size()
                                 ? std::string_view(spellFxAniLetters[size_t(spellId)])
                                 : "FIB";
  modkit::SpellDef def;
  populateStockSpellDef(*this, spellId, tag, spells.get(), nullptr, ani, def);
  if(const auto it = patchedSpellManaByRuntimeId.find(spellId); it != patchedSpellManaByRuntimeId.end())
    def.costMana = it->second;
  auto [inserted, _] = fallbackSpellDefs.emplace(spellId, std::move(def));
  return &inserted->second;
  }

int32_t GameScript::directRuneManaCost(int32_t spellId) {
  if(disabledSpellRuntimeIds.contains(spellId) ||
     spellId < 0 || size_t(spellId) >= spellFxInstanceNames.size() || hasScriptedMagicState(spellId))
    return 0;
  if(owner.contentRegistry().findSpellByRuntimeId(spellId) != nullptr) {
    if(const auto* vfx = spellVfx(spellId)) {
      if(vfx->emFXCollDyn != nullptr && vfx->emFXCollDyn->emFXCollDyn != nullptr)
        return 0;
      }
    return modkit::SpellRuntime::directRuneManaCost(spellId, activeSpellRegistry(), &owner.modHost());
    }
  const auto* def = fallbackStockSpellDef(spellId);
  if(def == nullptr || def->isCharge || !def->transformNpc.empty() || def->summon.has_value() ||
     def->paymentMode != "scroll_or_rune" || def->effectKind != "damage" || def->preCastMode != "none")
    return 0;
  const auto ps = physicalSpell(spellId);
  if(ps == PhysicalSpell::WindFist || ps == PhysicalSpell::Whirlwind || ps == PhysicalSpell::IceCube)
    return 0;
  const auto& spl = spellDesc(spellId);
  if(spl.spell_type == SpellCategory::SPELL_GOOD || spl.damage_per_level <= 0 || spl.damage_type == 0 ||
     (spl.damage_type & (1 << DamageType::FLY)) != 0 || spl.is_multi_effect != 0 || spl.time_per_mana != 0.f ||
     spl.target_collect_algo != TargetCollect::TARGET_COLLECT_FOCUS_FALLBACK_NONE)
    return 0;
  if(const auto* vfx = spellVfx(spellId)) {
    if(vfx->secsPerDamage > 0.f ||
       (vfx->emFXCollDyn != nullptr && (vfx->emFXCollDyn->emCheckCollision || vfx->emFXCollDyn->emFXCollDyn != nullptr)) ||
       (vfx->emFXCollStat != nullptr && vfx->emFXCollStat->emCheckCollision))
      return 0;
    }
  return def->costMana > 0 ? def->costMana : 0;
  }

int32_t GameScript::evaluateG2SpellMana(Npc& npc, Npc* target, int32_t manaInvested, bool release) {
  auto* active = npc.activeWeapon();
  if(active != nullptr && active->isSpellOrRune() &&
     disabledSpellRuntimeIds.contains(active->spellId())) {
    manaPaidInEvalForNpc.erase(&npc);
    return SPL_SENDSTOP;
    }

  ActorScope selfScope(storyActorSlot("SELF"), &npc);
  ActorScope otherScope(storyActorSlot("OTHER"), target);
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const int32_t spellId = (active != nullptr && active->isSpellOrRune()) ? active->spellId() : -1;
  const auto* def = spellId >= 0 ? fallbackStockSpellDef(spellId) : nullptr;

  if(def != nullptr &&
     (def->runtimeId >= modkit::ContentRegistry::ModSpellIdBase || def->ownerMod != "base_gothic" ||
      owner.modHost().hasSpellManaHook(def->id))) {
    if(!release && manaInvested == 0)
      manaPaidInEvalForNpc.erase(&npc);
    const int32_t res = modkit::SpellRuntime::evaluateMana(npc, target, manaInvested, release, makeEffectEnv(false));
    if(res == SPL_SENDSTOP)
      manaPaidInEvalForNpc.erase(&npc);
    else if(res == SPL_SENDCAST || res == SPL_NEXTLEVEL || res == SPL_RECEIVEINVEST)
      manaPaidInEvalForNpc.insert(&npc);
    return res;
    }

  const int32_t activeInstance = npc_getactivespell(self);
  auto publishActiveSpellItem = [&]() {
    if(active != nullptr) {
      if(auto* alias = ownedInstance(uint32_t(active->clsId())))
        *alias = std::static_pointer_cast<ItemInstance>(active->handlePtr());
      }
    };
  if(release) {
    publishActiveSpellItem();
    setItemRuntimeInt("SPELL_PROCESSMANA_RELEASE.MANAINVESTED", manaInvested);
    setItemRuntimeInt("SPELL_PROCESSMANA_RELEASE.ACTIVESPELL", activeInstance);
    if(def != nullptr && (def->isCharge || def->paymentMode == "charge_step"))
      return SPL_SENDCAST;
    manaPaidInEvalForNpc.erase(&npc);
    return SPL_SENDSTOP;
    }

  if(manaInvested == 0)
    manaPaidInEvalForNpc.erase(&npc);
  publishActiveSpellItem();
  setItemRuntimeInt("SPELL_PROCESSMANA.MANAINVESTED", manaInvested);
  setItemRuntimeInt("SPELL_PROCESSMANA.ACTIVESPELL", activeInstance);
  if(def == nullptr || (active != nullptr && active->isSpellOrRune() && def->disabled)) {
    manaPaidInEvalForNpc.erase(&npc);
    return SPL_DONTINVEST;
    }

  const std::string logicVar = !def->onManaScript.empty()
    ? (def->onManaScript + ".MANAINVESTED")
    : ("SPELL_LOGIC_" + spellUpperTag(*this, *def, spellId) + ".MANAINVESTED");
  if(globalIntSymbol(logicVar).has_value())
    setItemRuntimeInt(logicVar, manaInvested);

  const int32_t available  = self->attribute[ATR_MANA];
  const int32_t scrollCost = def->scrollManaCost;
  if(def->isCharge || def->paymentMode == "charge_step") {
    const int32_t step = def->manaPerLevel > 0 ? def->manaPerLevel : def->costMana;
    if(available < step)
      return SPL_DONTINVEST;
    auto& chargeLevel = self->aivar[88];
    if(manaInvested <= step) {
      chargeLevel = 1;
      return SPL_STATUS_CANINVEST_NO_MANADEC;
      }
    for(int32_t level = 1; level <= 3; ++level) {
      if(chargeLevel <= level && manaInvested > level * step) {
        self->attribute[ATR_MANA] = std::max(0, available - step);
        chargeLevel = level + 1;
        return SPL_NEXTLEVEL;
        }
      }
    return (chargeLevel == 4 && manaInvested > 3 * step) ? SPL_DONTINVEST : SPL_STATUS_CANINVEST_NO_MANADEC;
    }

  if(def->preCastMode == "suck_energy") {
    if(manaInvested == 0)
      return SPL_RECEIVEINVEST;
    const bool scroll = npc_getactivespellisscroll(self);
    if(scroll && available >= scrollCost)
      return SPL_SENDCAST;
    if(available >= def->costMana)
      return SPL_SENDCAST;
    manaPaidInEvalForNpc.erase(&npc);
    return SPL_SENDSTOP;
    }

  const bool scroll = npc_getactivespellisscroll(self);
  const int32_t runeCost   = def->costMana;
  const bool admitted = (scroll && available >= scrollCost) || available >= runeCost;
  if(!admitted) {
    if(def->effectKind == "teleport")
      return SPL_NEXTLEVEL;
    manaPaidInEvalForNpc.erase(&npc);
    return SPL_SENDSTOP;
    }

  auto pay = [&](int32_t cost) {
    self->attribute[ATR_MANA] = std::bit_cast<int32_t>(uint32_t(available) - uint32_t(cost));
    };

  if(!def->transformNpc.empty() || def->effectKind == "transform") {
    pay(runeCost);
    if(const auto form = storyNpcId(def->transformNpc))
      npc_setactivespellinfo(self, int32_t(*form));
    else if(const auto modForm = owner.contentRegistry().runtimeIdOfNpc(def->transformNpc))
      npc_setactivespellinfo(self, int32_t(*modForm));
    return SPL_SENDCAST;
    }

  if(def->preCastMode == "swarm_scroll_pay_rune") {
    pay(runeCost);
    return SPL_SENDCAST;
    }

  if(def->preCastMode == "charm_clear_aggro") {
    const auto tgt = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("OTHER"));
    const auto crimeNone = itemRuntimeInt("CRIME_NONE");
    const bool questRunning = itemRuntimeInt("MIS_IGNAZ_CHARM") == itemRuntimeInt("LOG_RUNNING");
    const auto crime = tgt ? tgt->aivar[1] : 0;
    if(questRunning && crime != crimeNone)
      setItemRuntimeInt("CHARM_TEST", itemRuntimeInt("TRUE"));
    adjustPetzCrime(tgt, std::nullopt);
    if(tgt) {
      tgt->aivar[1] = crimeNone;
      tgt->aivar[0] = itemRuntimeInt("FIGHT_NONE");
      }
    const auto guildAtt = [&] { return wld_getguildattitude(tgt ? int32_t(tgt->guild) : 0, self->guild); };
    if(guildAtt() != ATT_HOSTILE && npc_getattitude(tgt, self) == ATT_HOSTILE)
      npc_settempattitude(tgt, guildAtt());
    return SPL_SENDCAST;
    }

  if(def->preCastMode == "sleep_prepay_state" || def->preCastMode == "inflate_prepay_state") {
    pay(npc_getactivespellisscroll(self) ? scrollCost : runeCost);
    const auto tgt = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("OTHER"));
    const auto targetGuild = tgt ? int32_t(tgt->guild) : 0;
    const auto distance    = npc_getdisttonpc(self, tgt);
    const auto flags       = tgt ? int32_t(tgt->flags) : 0;
    const bool down        = isNpcDownInScript(tgt);
    const bool diving      = npcBodyStateContains(tgt, BS_DIVE);
    const bool swimming    = npcBodyStateContains(tgt, BS_SWIM);
    if(targetGuild != GIL_PAL && targetGuild != GIL_DMT && targetGuild != GIL_KDF &&
       distance <= 1000 && flags != int32_t(NpcFlag::IMMORTAL) && targetGuild < int32_t(GIL_SEPERATOR_HUM) &&
       !down && !diving && !swimming) {
      npc_clearaiqueue(tgt);
      clearPerceptions(tgt);
      const char* stateFn = (def->preCastMode == "sleep_prepay_state") ? "ZS_MAGICSLEEP" : "ZS_INFLATE";
      ai_startstate(tgt, int(findFunction(stateFn).ptr), 0, "");
      }
    return SPL_SENDCAST;
    }

  return SPL_SENDCAST;
  }

void GameScript::executeG2SpellCast(Npc& npc, Npc* target, Item& item) {
  const bool manaPaidInEval = manaPaidInEvalForNpc.erase(&npc) > 0;
  const int32_t spellId = item.spellId();
  if(disabledSpellRuntimeIds.contains(spellId))
    return;

  const auto* def = fallbackStockSpellDef(spellId);
  if(def == nullptr) {
    const std::string tag(spellTag(spellId));
    throw std::runtime_error("unknown spell effect SPELL_CAST_" + upperStr(tag));
    }

  bool applyPatched      = false;
  bool victimPatched     = false;
  bool healPatched       = false;
  bool lightPatched      = false;
  bool execScriptPatched = false;
  for(const auto& rec : owner.contentRegistry().patchHistory()) {
    if(rec.domain != "spells" || rec.targetId != def->id || rec.op == "disable" || rec.op == "remove")
      continue;
    const bool wild = rec.field.empty() || rec.field == "*";
    if(wild || rec.field == "apply_status")
      applyPatched = true;
    if(wild || rec.field == "victim_status")
      victimPatched = true;
    if(wild || rec.field == "heal_amount" || rec.field == "effect_kind")
      healPatched = true;
    if(wild || rec.field == "light_preset" || rec.field == "effect_kind" || rec.field == "vfx")
      lightPatched = true;
    if(wild || rec.field == "on_execute_script")
      execScriptPatched = true;
    }

  if(def->runtimeId >= modkit::ContentRegistry::ModSpellIdBase || def->ownerMod != "base_gothic" ||
     (execScriptPatched && !def->onExecuteScript.empty()) ||
     owner.modHost().hasSpellExecuteHook(def->id)) {
    const bool isStockSpell = (def->runtimeId < modkit::ContentRegistry::ModSpellIdBase && def->ownerMod == "base_gothic");
    if(isStockSpell && !manaPaidInEval) {
      const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
      auto& mana      = self->attribute[ATR_MANA];
      auto& selection = self->aivar[20]; // AIV_SELECTSPELL
      const int32_t scrollCost = def->scrollManaCost;
      const int32_t runeCost   = def->costMana;
      if(def->isCharge || def->paymentMode == "charge_step") {
        mana = std::max(0, mana - (def->manaPerLevel > 0 ? def->manaPerLevel : runeCost));
        ++selection;
        }
      else if(def->paymentMode == "scroll_or_drain") {
        mana = item.isSpell() ? mana - scrollCost : 0;
        ++selection;
        }
      else if(def->effectKind != "transform" &&
              def->preCastMode != "sleep_prepay_state" &&
              def->preCastMode != "inflate_prepay_state" &&
              def->preCastMode != "swarm_scroll_pay_rune") {
        if(runeCost > 0 || item.isSpell())
          mana -= item.isSpell() ? scrollCost : runeCost;
        if(def->effectKind != "heal" && def->effectKind != "teleport")
          ++selection;
        }
      }
    auto env = makeEffectEnv(false);
    env.manaAlreadyPaid = isStockSpell;
    modkit::SpellRuntime::executeCast(npc, target, item, env);
    return;
    }

  ActorScope selfScope(storyActorSlot("SELF"), &npc);
  ActorScope otherScope(storyActorSlot("OTHER"), target);
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  auto& mana      = self->attribute[ATR_MANA];
  auto& selection = self->aivar[20]; // AIV_SELECTSPELL

  auto runStockEffect = [&]() {
    if(def->effectKind == "transform")
      return;

    if(hasSpellCastLevelParam(spellId)) {
      const std::string levelSym = !def->onExecuteScript.empty()
        ? (def->onExecuteScript + ".SPELLLEVEL")
        : ("SPELL_CAST_" + spellUpperTag(*this, *def, spellId) + ".SPELLLEVEL");
      if(globalIntSymbol(levelSym).has_value())
        setItemRuntimeInt(levelSym, 0);
      }

    const int32_t scrollCost = def->scrollManaCost;
    const int32_t runeCost   = def->costMana;

    if(def->effectKind == "teleport" && !def->teleportWaypoint.empty()) {
      if(!def->worldId.empty() && globalIntSymbol(def->worldId).has_value()) {
        const auto level = itemRuntimeInt(def->worldId);
        setItemRuntimeInt("B_PRINTTELEPORTTOOFARAWAY.LEVEL", level);
        if(level != currentStoryWorld)
          ai_printscreen(itemRuntimeText("PRINT_TELEPORTTOOFARAWAY"), -1, itemRuntimeInt("YPOS_LEVELUP"),
                         itemRuntimeText("FONT_SCREENSMALL"), 2);
        }
      if(!manaPaidInEval) {
        const int32_t cost = npc_getactivespellisscroll(self) ? scrollCost : runeCost;
        mana = std::bit_cast<int32_t>(uint32_t(mana) - uint32_t(cost));
        }
      ai_teleport(self, def->teleportWaypoint);
      ai_playani(self, "T_HEASHOOT_2_STAND");
      return;
      }

    if(def->effectKind == "heal") {
      const bool palHeal = (spellId == 1 || spellId == 3 || spellId == 5);
      const bool stockHealId = palHeal || spellId == 21 || spellId == 28 || spellId == 41;
      if(healPatched || !stockHealId) {
        if(!manaPaidInEval) {
          const int32_t cost = npc_getactivespellisscroll(self) ? scrollCost : runeCost;
          mana -= cost;
          }
        const int32_t heal = def->healAmount > 0 ? def->healAmount : std::max(0, def->damage);
        if(heal > 0) {
          Npc* recipient = (def->targetMode == "target" && target != nullptr) ? target : &npc;
          recipient->changeAttribute(ATR_HITPOINTS, heal, false);
          }
        return;
        }
      static constexpr std::pair<std::string_view, int32_t> kMage[] = {
        {"SPL_LIGHTHEAL", 21}, {"SPL_MEDIUMHEAL", 28}, {"SPL_FULLHEAL", 41},
        };
      static constexpr std::pair<std::string_view, int32_t> kPaladin[] = {
        {"SPL_PALLIGHTHEAL", 1}, {"SPL_PALMEDIUMHEAL", 3}, {"SPL_PALFULLHEAL", 5},
        };
      for(const auto& [sym, candidateId] : (palHeal ? kPaladin : kMage)) {
        if(npc_getactivespell(self) != itemRuntimeInt(sym))
          continue;
        const auto* cand = fallbackStockSpellDef(candidateId);
        const int32_t cost = npc_getactivespellisscroll(self) ? scrollCost : (cand ? cand->costMana : runeCost);
        const int32_t heal = cand ? cand->healAmount : def->healAmount;
        if(!manaPaidInEval)
          mana -= cost;
        npc_changeattribute(self, ATR_HITPOINTS, heal);
        return;
        }
      ++selection;
      return;
      }

    if(spellId == 46) { // SPL_SHRINK
      if(!manaPaidInEval)
        mana -= npc_getactivespellisscroll(self) ? scrollCost : runeCost;
      const auto victim = target ? std::static_pointer_cast<daedalus::INpc>(target->handlePtr()) : nullptr;
      const auto undead = isUndeadNpc(victim);
      if(victim && victim->aivar[42] == 0 && victim->guild > int32_t(GIL_SEPERATOR_HUM) &&
         !undead && victim->flags != NpcFlag::IMMORTAL) {
        npc_clearaiqueue(victim);
        clearPerceptions(victim);
        ai_startstate(victim, int(findFunction("ZS_MAGICSHRINK").ptr), 0, "");
        }
      ++selection;
      return;
      }

    if(def->effectKind == "fear")
      ai_setnpcstostate(self, int(findFunction("ZS_MAGICFLEE").ptr), 1000);

    if(!manaPaidInEval) {
      if(def->isCharge || def->paymentMode == "charge_step") {
        mana = std::max(0, mana - (def->manaPerLevel > 0 ? def->manaPerLevel : runeCost));
        }
      else if(def->paymentMode == "scroll_or_drain") {
        mana = npc_getactivespellisscroll(self) ? mana - scrollCost : 0;
        }
      else if(def->preCastMode != "sleep_prepay_state" &&
              def->preCastMode != "inflate_prepay_state" &&
              def->preCastMode != "swarm_scroll_pay_rune" &&
              runeCost > 0) {
        mana -= npc_getactivespellisscroll(self) ? scrollCost : runeCost;
        }
      }

    if(lightPatched && def->effectKind == "light") {
      const std::string& preset = !def->lightPreset.empty() ? def->lightPreset : def->vfx;
      if(!preset.empty()) {
        if(auto* gs = GameServices::tryInst()) {
          if(const VisualFx* fx = gs->loadVisualFx(preset))
            npc.startEffect(npc, *fx);
          }
        }
      }

    if(def->summon.has_value()) {
      const auto& s = *def->summon;
      if(s.selectionOrder != "after")
        ++selection;
      const auto npcKey  = npc_isplayer(self) ? std::string_view(s.heroNpc) : std::string_view(s.npcNpc);
      const auto npcInst = storyNpcId(npcKey);
      const auto modInst = !npcInst.has_value() ? owner.contentRegistry().runtimeIdOfNpc(npcKey) : std::nullopt;
      if(npcInst.has_value() || modInst.has_value()) {
        const int instId = int(npcInst ? *npcInst : *modInst);
        wld_spawnnpcrange(self, instId, int(s.count), float(s.lifetimeMs) * 0.001f);
        }
      if(s.selectionOrder == "before")
        return;
      }

    ++selection;
    };

  runStockEffect();

  if(applyPatched || victimPatched) {
    auto applyStatus = [&](Npc* dst, std::string_view statusId) {
      if(dst == nullptr || statusId.empty())
        return;
      auto& wrld = dst->world();
      wrld.syncModBindingsIfNeeded();
      auto& statuses = wrld.statuses();
      if(const auto* stDef = statuses.findDef(statusId)) {
        for(uint32_t g : stDef->immuneGuilds) {
          if(g == dst->guild())
            return;
          }
        }
      statuses.apply(dst, statusId, wrld.tickCount(), &npc);
      };
    if(applyPatched && !def->applyStatus.empty() &&
       (def->targetMode == "self" || !item.isSpellShoot())) {
      Npc* dst = (def->targetMode == "self" || target == nullptr) ? &npc : target;
      applyStatus(dst, def->applyStatus);
      }
    if(victimPatched && !def->victimStatus.empty() && !item.isSpellShoot() && target != nullptr)
      applyStatus(target, def->victimStatus);
    }
  }

CollideMask GameScript::checkG2SpellCollide(Npc& npc, Npc* shooter, int32_t spellId) {
  if(shooter == nullptr)
    return COLL_DOEVERYTHING;

  ActorScope selfScope(storyActorSlot("SELF"), &npc);
  ActorScope otherScope(storyActorSlot("OTHER"), shooter);
  setItemRuntimeInt("C_CANNPCCOLLIDEWITHSPELL.SPELLTYPE", spellId);

  const auto* reg = activeSpellRegistry();
  const auto* def = reg != nullptr ? reg->findSpellByRuntimeId(spellId) : nullptr;
  if(def == nullptr)
    return COLL_APPLYDAMAGE;

  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  if(def->collision.wetOrDownOnly || def->collision.lightningWetProbe ||
     def->collision.downOnlyReject || spellId == 24 || spellId == 34 || spellId == 63) {
    storyActorSlot("C_NPCISDOWN.SLF") = self;
    if(def->collision.wetOrDownOnly || def->collision.lightningWetProbe) {
      storyActorSlot("C_BODYSTATECONTAINS.SLF") = self;
      setNpcRuleInt("C_BODYSTATECONTAINS.BODYSTATE", BS_SWIM);
      }
    }
  if(def->collision.requireUndead || def->collision.excludeUndead || def->collision.undeadHalfDamage ||
     def->collision.requireEvil || def->collision.excludeEvil)
    storyActorSlot("C_NPCISUNDEAD.SLF") = self;

  return modkit::SpellRuntime::canNpcCollideWithSpell(npc, shooter, spellId, reg, &symbolBridge);
  }
