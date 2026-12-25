#include "import/basegothic_rules.h"

#include "daedalus/script.h"
#include "definitionjson.h"
#include "game/definitions/gameplaydefinitions.h"
#include "game/definitions/npcworlddata.h"
#include "npchelperdefinitions.h"
#include "utils/ascii.h"
#include "world/records/guildrecord.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fs = std::filesystem;

namespace BaseGothicRules {
namespace {

using Json = rapidjson::Value;

std::string toLowerAscii(std::string_view s) {
  std::string out(s.size(), '\0');
  for(size_t i = 0; i < s.size(); ++i)
    out[i] = GothicText::asciiLower(s[i]);
  return out;
  }

void addStr(Json& obj, const char* key, std::string_view val, rapidjson::Document::AllocatorType& a) {
  obj.AddMember(rapidjson::StringRef(key),
                Json(val.data(), rapidjson::SizeType(val.size()), a), a);
  }

void writeJsonCompact(const fs::path& path, const rapidjson::Document& doc) {
  rapidjson::StringBuffer buf;
  rapidjson::Writer<rapidjson::StringBuffer> w(buf);
  doc.Accept(w);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("Failed to open for writing: " + path.string());
  out.write(buf.GetString(), std::streamsize(buf.GetSize()));
  if(!out)
    throw std::runtime_error("Failed to write JSON: " + path.string());
  }

int32_t scriptInt(const daedalus::DaedalusScript* script, std::string_view symName, int32_t fallback) {
  if(script == nullptr)
    return fallback;
  const auto* sym = script->find_symbol_by_name(symName);
  if(sym == nullptr || sym->count() == 0)
    return fallback;
  if(sym->type() == daedalus::DaedalusDataType::INT)
    return sym->get_int(0);
  if(sym->type() == daedalus::DaedalusDataType::FLOAT)
    return int32_t(std::lround(sym->get_float(0)));
  return fallback;
  }

float scriptFloat(const daedalus::DaedalusScript* script, std::string_view symName, float fallback) {
  if(script == nullptr)
    return fallback;
  const auto* sym = script->find_symbol_by_name(symName);
  if(sym == nullptr || sym->count() == 0)
    return fallback;
  if(sym->type() == daedalus::DaedalusDataType::FLOAT)
    return sym->get_float(0);
  if(sym->type() == daedalus::DaedalusDataType::INT)
    return float(sym->get_int(0));
  return fallback;
  }

std::string scriptString(const daedalus::DaedalusScript* script, std::string_view symName, std::string_view fallback) {
  if(script == nullptr)
    return std::string(fallback);
  const auto* sym = script->find_symbol_by_name(symName);
  if(sym == nullptr || sym->count() == 0 || sym->type() != daedalus::DaedalusDataType::STRING)
    return std::string(fallback);
  return sym->get_string(0);
  }

std::string_view attitudeName(int32_t att) noexcept {
  switch(att) {
    case 3:  return "friendly";
    case 2:  return "neutral";
    case 1:  return "angry";
    case 0:
    default: return "hostile";
    }
  }

void addBrackets(Json& arr, rapidjson::Document::AllocatorType& a) {
  struct Br { int32_t upTo; int32_t cost; };
  static constexpr Br kBrackets[] = {
    {30, 1}, {60, 2}, {90, 3}, {120, 4}, {-1, 5}
    };
  for(const auto& b : kBrackets) {
    Json obj(rapidjson::kObjectType);
    if(b.upTo > 0)
      obj.AddMember("up_to", b.upTo, a);
    obj.AddMember("lp_cost", b.cost, a);
    arr.PushBack(std::move(obj), a);
    }
  }

void addIntArray(Json& parent, const char* key, std::initializer_list<int32_t> vals,
                 rapidjson::Document::AllocatorType& a) {
  Json arr(rapidjson::kArrayType);
  for(int32_t v : vals)
    arr.PushBack(v, a);
  parent.AddMember(rapidjson::StringRef(key), std::move(arr), a);
  }

void addStrArray(Json& parent, const char* key, std::initializer_list<const char*> vals,
                 rapidjson::Document::AllocatorType& a) {
  Json arr(rapidjson::kArrayType);
  for(const char* s : vals)
    arr.PushBack(Json(s, rapidjson::SizeType(std::string_view(s).size()), a), a);
  parent.AddMember(rapidjson::StringRef(key), std::move(arr), a);
  }

bool hasNonZeroGuildValues(const GuildRecord& r, uint32_t i) noexcept {
  return r.water_depth_knee[i] != 0 || r.water_depth_chest[i] != 0 || r.jumpup_height[i] != 0 ||
         r.swim_time[i] != 0 || r.dive_time[i] != 0 || r.step_height[i] != 0 ||
         r.jumplow_height[i] != 0 || r.jumpmid_height[i] != 0 || r.slide_angle[i] != 0 ||
         r.slide_angle2[i] != 0 || r.disable_autoroll[i] != 0 || r.surface_align[i] != 0 ||
         r.climb_heading_angle[i] != 0 || r.climb_horiz_angle[i] != 0 || r.climb_ground_angle[i] != 0 ||
         r.fight_range_base[i] != 0 || r.fight_range_fist[i] != 0 || r.fight_range_g[i] != 0 ||
         r.fight_range_1hs[i] != 0 || r.fight_range_1ha[i] != 0 || r.fight_range_2hs[i] != 0 ||
         r.fight_range_2ha[i] != 0 || r.falldown_height[i] != 0 || r.falldown_damage[i] != 0 ||
         r.blood_disabled[i] != 0 || r.blood_max_distance[i] != 0 || r.blood_amount[i] != 0 ||
         r.blood_flow[i] != 0 || !r.blood_emitter[i].empty() || !r.blood_texture[i].empty() ||
         r.turn_speed[i] != 0;
  }

void exportCombatSpells(Json& rules, const ExportContext& ctx, rapidjson::Document::AllocatorType& a) {
  auto value = [&](const char* key, int fallback = -1) { return scriptInt(ctx.script, key, fallback); };
  Json groups(rapidjson::kArrayType);
  auto group = [&](std::initializer_list<const char*> grants) -> Json& {
    Json g(rapidjson::kObjectType);
    addStrArray(g, "grants", grants, a);
    g.AddMember("actions", Json(rapidjson::kArrayType), a);
    groups.PushBack(std::move(g), a);
    return groups[groups.Size()-1];
    };
  auto action = [&](Json& g, const char* spell) -> Json& {
    Json entry(rapidjson::kObjectType);
    addStr(entry, "spell", std::string("base_gothic:spell_") + spell, a);
    auto& list = g["actions"];
    list.PushBack(std::move(entry), a);
    return list[list.Size()-1];
    };
  const int mage = value("GIL_KDF", 4);
  const int magic = value("MAGIC_ALWAYS", 1);
  const int melee = value("FIGHT_DIST_MELEE", 600);
  const int dragon = value("FIGHT_DIST_DRAGON_MAGIC", 700);
  // A friend facing a human player never falls through to offensive spells.
  for(int i = 0; i < 3; ++i) {
    auto& g = group(i == 2 ? std::initializer_list<const char*>{} : std::initializer_list<const char*>{"ITRU_SLEEP"});
    g.AddMember("npc_type", value("NPCTYPE_FRIEND", 2), a);
    g.AddMember("player_below_guild", value("GIL_SEPERATOR_HUM", 16), a);
    if(i == 0) g.AddMember("magic", magic, a);
    if(i == 1) g.AddMember("guild", mage, a);
    if(i != 2) action(g, "sleep");
    }
  for(bool boss : {true, false}) {
    auto& g = group({"ITRU_INSTANTFIREBALL", "ITRU_DEATHBOLT", "ITRU_DEATHBALL", "ITRU_FIRERAIN",
                     "ITRU_THUNDERSTORM", "ITRU_LIGHTNINGFLASH", "ITRU_FIRESTORM", "ITRU_SKULL"});
    g.AddMember("guild", value("GIL_DMT", 11), a);
    g.AddMember("magic", magic, a);
    if(boss) {
      addStr(g, "profile", "high_seeker", a);
      action(g, "skull");
      continue;
      }
    g.AddMember("keep_drawn", true, a);
    g.AddMember("start_roll", 10, a);
    g.AddMember("reset_at", 12, a);
    g.AddMember("hold", true, a);
    action(g, "instantfireball").AddMember("before", 10, a).AddMember("through_chapter", 3, a);
    action(g, "deathbolt").AddMember("before", 10, a).AddMember("through_chapter", 4, a);
    action(g, "deathball").AddMember("before", 10, a);
    auto special = [&](const char* spell, int maxRoll) {
      action(g, spell).AddMember("at", 10, a).AddMember("next", 11, a).AddMember("max_roll", maxRoll, a);
      };
    special("firerain", 2);
    special("thunderstorm", 5);
    special("lightningflash", 10);
    special("firestorm", 99);
    }
  for(bool byGuild : {false, true}) {
    auto& g = group({"ITRU_CONCUSSIONBOLT", "ITRU_INSTANTFIREBALL", "ITRU_DEATHBALL", "ITRU_FULLHEAL"});
    if(byGuild) g.AddMember("guild", mage, a);
    else        g.AddMember("magic", magic, a);
    action(g, "fullheal").AddMember("hp_below", 100, a);
    action(g, "concussionbolt").AddMember("nonlethal", true, a);
    addStr(action(g, "deathball"), "target_profile", "deathball_target", a);
    action(g, "deathball").AddMember("flags", value("NPC_FLAG_IMMORTAL", 2), a);
    action(g, "instantfireball");
    }
  const int paladin = value("GIL_PAL", 1);
  group({}).AddMember("guild", paladin, a).AddMember("tactic", value("FAI_NAILED"), a);
  auto& holy = group({"ITRU_PALHOLYBOLT"});
  holy.AddMember("guild", paladin, a);
  action(holy, "palholybolt").AddMember("evil", true, a).AddMember("min_distance", melee+1, a);

  auto& summoner = group({"ITRU_SUMSKEL", "ITRU_ICECUBE", "ITRU_ICEBOLT"});
  summoner.AddMember("guild", value("GIL_SKELETON_MAGE", 33), a);
  summoner.AddMember("reset_at", 6, a).AddMember("reset_to", 1, a);
  addStr(action(summoner, "icecube").AddMember("at", 0, a), "exclude_state", "ZS_MAGICFREEZE", a);
  action(summoner, "sumskel").AddMember("at", 1, a);
  action(summoner, "icebolt");
  auto& ice = group({"ITRU_ICECUBE"});
  ice.AddMember("guild", value("GIL_ICEGOLEM", 41), a);
  addStr(action(ice, "icecube").AddMember("min_distance", melee, a), "exclude_state", "ZS_MAGICFREEZE", a);
  auto& fire = group({"ITRU_INSTANTFIREBALL"});
  fire.AddMember("guild", value("GIL_FIREGOLEM", 40), a);
  action(fire, "instantfireball").AddMember("min_distance", melee+1, a);
  auto& breath = group({"ITRU_INSTANTFIREBALL"});
  addIntArray(breath, "species", {value("ID_DRAGON_SWAMP"), value("ID_DRAGON_ROCK"),
                                  value("ID_DRAGON_FIRE"), value("ID_DRAGON_ICE")}, a);
  action(breath, "instantfireball").AddMember("min_distance", dragon+1, a);
  auto& undead = group({"ITRU_DEATHBALL"});
  addIntArray(undead, "species", {value("ID_DRAGON_UNDEAD")}, a);
  undead.AddMember("clear_queue", true, a);
  action(undead, "deathball").AddMember("min_distance", dragon+1, a);
  auto& shaman = group({"ITRU_INSTANTFIREBALL"});
  addIntArray(shaman, "species", {value("ID_ORCSHAMAN")}, a);
  action(shaman, "instantfireball").AddMember("min_distance", melee+1, a);
  rules.AddMember("combat_spells", std::move(groups), a);
  addStrArray(rules, "replenish_ammo", {"ITRW_ARROW", "ITRW_BOLT"}, a);
  addStr(rules, "finishing_weapon", "ITMW_1H_MISC_SWORD", a);
  }

} // namespace

void exportRules(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return;
  const fs::path dataDir = *ctx.outDir / "data";
  fs::create_directories(dataDir);

  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json rules(rapidjson::kObjectType);
  addStr(rules, "id", "base_gothic:rules", a);

  const int32_t lpPerLevel  = std::max(0, scriptInt(ctx.script, "LP_PER_LEVEL", 10));
  const int32_t hpPerLevel  = std::max(0, scriptInt(ctx.script, "HP_PER_LEVEL", 12));
  const float   sellMult    = std::clamp(scriptFloat(ctx.script, "TRADE_VALUE_MULTIPLIER", 0.3f), 0.01f, 10.f);
  const std::string currRaw = scriptString(ctx.script, "TRADE_CURRENCY_INSTANCE", "ITMI_GOLD");
  const std::string currCanon = "base_gothic:" + toLowerAscii(currRaw.empty() ? std::string_view("ITMI_GOLD") : std::string_view(currRaw));

  rules.AddMember("lp_per_level", lpPerLevel, a);
  rules.AddMember("hp_per_level", hpPerLevel, a);
  rules.AddMember("trade_multiplier", double(sellMult), a);

  // combat_formula
  {
    Json cf(rapidjson::kObjectType);
    addStr(cf, "mode", "gothic2", a);
    cf.AddMember("use_legacy_hit_scaling", true, a);
    cf.AddMember("min_damage", std::max(0, scriptInt(ctx.script, "NPC_MINIMAL_DAMAGE", 5)), a);
    cf.AddMember("non_crit_divisor", 10, a);
    cf.AddMember("monsters_always_crit", true, a);
    cf.AddMember("use_talent_crit_roll", true, a);
    cf.AddMember("ranged_chance_min_dist", double(scriptFloat(ctx.script, "RANGED_CHANCE_MINDIST", 1500.f)), a);
    cf.AddMember("ranged_chance_max_dist", double(scriptFloat(ctx.script, "RANGED_CHANCE_MAXDIST", 4500.f)), a);
    cf.AddMember("max_magic_range", 3500.0, a);
    cf.AddMember("melee_mult_min", 0.5, a);
    cf.AddMember("melee_mult_max", 1.5, a);
    cf.AddMember("melee_mult_cleave_decay", 0.6, a);
    cf.AddMember("attack_finish_distance", double(scriptFloat(ctx.script, "NPC_ATTACK_FINISH_DISTANCE", 180.f)), a);
    cf.AddMember("default_fall_gravity", 0.00098, a);
    rules.AddMember("combat_formula", std::move(cf), a);
  }

  // progression
  {
    Json pr(rapidjson::kObjectType);
    addStr(pr, "mode", "gothic2", a);
    pr.AddMember("allow_level_zero", true, a);
    pr.AddMember("xp_per_victory", std::max(0, scriptInt(ctx.script, "XP_PER_VICTORY", 10)), a);
    pr.AddMember("xp_per_level_step", 500, a);
    pr.AddMember("lp_per_level", lpPerLevel, a);
    pr.AddMember("hp_per_level", hpPerLevel, a);
    addStr(pr, "level_up_sfx", "LEVELUP", a);
    pr.AddMember("fixed_talent_fallback_cost", 5, a);

    Json attrBrackets(rapidjson::kObjectType);
    for(const char* attrKey : {"str", "dex", "mana_max"}) {
      Json arr(rapidjson::kArrayType);
      addBrackets(arr, a);
      attrBrackets.AddMember(rapidjson::StringRef(attrKey), std::move(arr), a);
      }
    pr.AddMember("attr_learn_brackets", std::move(attrBrackets), a);

    Json combatBrackets(rapidjson::kArrayType);
    addBrackets(combatBrackets, a);
    pr.AddMember("combat_talent_learn_brackets", std::move(combatBrackets), a);

    Json fixedCosts(rapidjson::kObjectType);
    addIntArray(fixedCosts, "mage",       {0, 5, 5, 5, 5, 5, 5}, a);
    addIntArray(fixedCosts, "acrobat",    {5}, a);
    addIntArray(fixedCosts, "sneak",      {5}, a);
    addIntArray(fixedCosts, "pickpocket", {10}, a);
    addIntArray(fixedCosts, "picklock",   {10}, a);
    addIntArray(fixedCosts, "smith",      {2, 4, 4, 6, 6, 8, 8, 10, 10, 4, 6, 8, 10}, a);
    addIntArray(fixedCosts, "alchemy",    {1, 3, 5, 1, 3, 5, 5, 20, 20, 10, 10, 20, 0, 8, 8}, a);
    addIntArray(fixedCosts, "trophies",   {3, 3, 5, 3, 3, 1, 1, 1, 1, 3, 1, 3, 3, 3}, a);
    addIntArray(fixedCosts, "languages",  {5, 10, 15}, a);
    addIntArray(fixedCosts, "wisp",       {0, 1, 2, 3, 4, 5, 5}, a);
    addIntArray(fixedCosts, "runes", {
       1, 3, 3, 5, 5,10,10, 5, 5, 5,
       5, 5, 5, 5, 5, 5, 5, 5, 1, 5,
       5, 3, 3,10, 3, 5, 5, 5, 5, 5,
      10,10, 5,10,10,15,10,10,15,20,
      20,10,20,20,20,20,20, 5, 5, 5,
       5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
      15, 5, 5, 5, 5, 5, 5, 5, 5, 5,
       5, 5,10, 5, 5,10
      }, a);
    pr.AddMember("fixed_talent_costs", std::move(fixedCosts), a);
    rules.AddMember("progression", std::move(pr), a);
  }

  // trade
  {
    Json tr(rapidjson::kObjectType);
    tr.AddMember("buy_multiplier", 1.0, a);
    tr.AddMember("sell_multiplier", double(sellMult), a);
    addStr(tr, "currency_item", currCanon, a);
    rules.AddMember("trade", std::move(tr), a);
  }

  // crime
  {
    Json cr(rapidjson::kObjectType);
    {
      Json pd(rapidjson::kObjectType);
      pd.AddMember("dialog",             double(scriptFloat(ctx.script, "PERC_DIST_DIALOG", 1000.f)), a);
      pd.AddMember("height",             double(scriptFloat(ctx.script, "PERC_DIST_HEIGHT", 1000.f)), a);
      pd.AddMember("indoor_height",      double(scriptFloat(ctx.script, "PERC_DIST_INDOOR_HEIGHT", 250.f)), a);
      pd.AddMember("intermediate",       double(scriptFloat(ctx.script, "PERC_DIST_INTERMEDIAT", 2000.f)), a);
      pd.AddMember("active_max",         double(scriptFloat(ctx.script, "PERC_DIST_ACTIVE_MAX", 4500.f)), a);
      pd.AddMember("monster_active_max", double(scriptFloat(ctx.script, "PERC_DIST_MONSTER_ACTIVE_MAX", 4500.f)), a);
      cr.AddMember("perception_distances", std::move(pd), a);
    }
    cr.AddMember("crime_expire_days", 2, a);
    Json animals(rapidjson::kObjectType);
    addIntArray(animals, "guilds", {scriptInt(ctx.script, "GIL_SHEEP", 18)}, a);
    animals.AddMember("exempt_aivar", scriptInt(ctx.script, "AIV_TOUGHGUY", 57), a);
    animals.AddMember("attack_reason", scriptInt(ctx.script, "AR_SHEEPKILLER", 6), a);
    animals.AddMember("crime", scriptInt(ctx.script, "CRIME_SHEEPKILLER", 1), a);
    cr.AddMember("protected_animals", std::move(animals), a);
    addIntArray(cr, "witness_exempt_guilds", {11}, a);
    cr.AddMember("bothered_by_weapon_ignore_friendly", true, a);

    {
      Json jurs(rapidjson::kObjectType);
      auto addJurisdiction = [&](const char* name, std::initializer_list<int32_t> guilds,
                                 std::initializer_list<const char*> npcTypes) {
        Json j(rapidjson::kObjectType);
        addIntArray(j, "guilds", guilds, a);
        addStrArray(j, "npc_types", npcTypes, a);
        jurs.AddMember(rapidjson::StringRef(name), std::move(j), a);
        };
      addJurisdiction("oldcamp",   {1, 2, 3}, {"NPCTYPE_OCAMBIENT", "NPCTYPE_OCMAIN"});
      addJurisdiction("city",      {1, 2, 3}, {});
      addJurisdiction("monastery", {5, 4},    {});
      addJurisdiction("farm",      {7, 8},    {});
      addJurisdiction("bl",        {},        {"NPCTYPE_BL_AMBIENT", "NPCTYPE_BL_MAIN"});
      cr.AddMember("jurisdictions", std::move(jurs), a);
    }

    {
      Json ge(rapidjson::kObjectType);
      ge.AddMember("human_separator", scriptInt(ctx.script, "GIL_SEPERATOR_HUM", 16), a);
      addIntArray(ge, "fire_immune_guilds", {scriptInt(ctx.script, "GIL_FIREGOLEM", 40)}, a);
      addIntArray(ge, "ice_immune_guilds",  {scriptInt(ctx.script, "GIL_ICEGOLEM", 41)}, a);
      addIntArray(ge, "evil_guilds", {
        scriptInt(ctx.script, "GIL_DMT", 11),
        scriptInt(ctx.script, "GIL_DEMON", 43),
        scriptInt(ctx.script, "GIL_SUMMONED_DEMON", 44),
        scriptInt(ctx.script, "GIL_DRAGON", 47),
        scriptInt(ctx.script, "GIL_ORC", 59),
        scriptInt(ctx.script, "GIL_DRACONIAN", 62),
        }, a);
      addIntArray(ge, "guard_alarm_guilds", {
        scriptInt(ctx.script, "GIL_PAL", 1),
        scriptInt(ctx.script, "GIL_MIL", 2),
        scriptInt(ctx.script, "GIL_SLD", 7),
        }, a);
      addIntArray(ge, "predator_guilds", {
        scriptInt(ctx.script, "GIL_WARAN", 26),
        scriptInt(ctx.script, "GIL_WOLF", 27),
        scriptInt(ctx.script, "GIL_LURKER", 30),
        scriptInt(ctx.script, "GIL_SNAPPER", 35),
        scriptInt(ctx.script, "GIL_SHADOWBEAST", 36),
        }, a);
      addIntArray(ge, "prey_guilds", {
        scriptInt(ctx.script, "GIL_MEATBUG", 17),
        scriptInt(ctx.script, "GIL_SHEEP", 18),
        scriptInt(ctx.script, "GIL_SCAVENGER", 22),
        scriptInt(ctx.script, "GIL_MOLERAT", 48),
        }, a);
      addIntArray(ge, "flee_only_guilds", {
        scriptInt(ctx.script, "GIL_MEATBUG", 17),
        scriptInt(ctx.script, "GIL_SHEEP", 18),
        }, a);
      addIntArray(ge, "evil_species", {scriptInt(ctx.script, "ID_TROLL_BLACK", 43)}, a);
      addIntArray(ge, "undead_species", {scriptInt(ctx.script, "ID_DRAGON_UNDEAD", -1)}, a);
      addIntArray(ge, "undead_guilds", {scriptInt(ctx.script, "GIL_UNDEADORC", 61)}, a);
      addIntArray(ge, "sturdy_guilds", {scriptInt(ctx.script, "GIL_TROLL", 45), scriptInt(ctx.script, "GIL_SUMMONED_DEMON", 44), scriptInt(ctx.script, "GIL_DEMON", 43), scriptInt(ctx.script, "GIL_SUMMONED_GOLEM", 42), scriptInt(ctx.script, "GIL_STONEGOLEM", 39)}, a);
      addIntArray(ge, "troll_guilds", {scriptInt(ctx.script, "GIL_TROLL", 45)}, a);
      addIntArray(ge, "fire_creature_guilds", {scriptInt(ctx.script, "GIL_GARGOYLE", 52), scriptInt(ctx.script, "GIL_FIREGOLEM", 40)}, a);
      addIntArray(ge, "fire_creature_species", {scriptInt(ctx.script, "ID_FIREWARAN", 12)}, a);
      addIntArray(ge, "heat_species", {scriptInt(ctx.script, "ID_DRAGON_FIRE", 38), scriptInt(ctx.script, "ID_FIREWARAN", 12)}, a);
      addIntArray(ge, "cold_species", {scriptInt(ctx.script, "ID_DRAGON_ICE", 39), scriptInt(ctx.script, "ID_ICEWOLF", -1)}, a);
      addIntArray(ge, "freeze_resistant_species", {scriptInt(ctx.script, "ID_DRAGON_ICE", 39)}, a);
      exportCombatSpells(rules, ctx, a);
      rules.AddMember("guild_ecology", std::move(ge), a);
    }

    {
      Json rb(rapidjson::kObjectType);
      addStr(rb, "bed_scheme", "BEDHIGH", a);
      addStr(rb, "flee_overlay", "HUMANS_FLEE.MDS", a);
      addStr(rb, "sanctum_waypoint", "NW_MONASTERY_SANCTUM_01", a);
      addStr(rb, "sanctum_item", "HOLY_HAMMER_MIS", a);
      addStr(rb, "sanctum_freepoint", "FP_HAMMER", a);
      Json props(rapidjson::kObjectType);
      addStr(props, "ZS_PLAY_LUTE", "ITMI_LUTE", a);
      addStr(props, "ZS_RAKE_FP", "ITMI_RAKE", a);
      addStr(props, "ZS_SMOKE_JOINT", "ITMI_JOINT", a);
      addStr(props, "ZS_SPIT_FIRE", "ITLSTORCHFIRESPIT", a);
      addStr(props, "ZS_STAND_DRINKING", "ITFO_BOOZE", a);
      addStr(props, "ZS_STAND_SWEEPING", "ITMI_BROOM", a);
      addStr(props, "ZS_SWEEP_FP", "ITMI_BRUSH", a);
      addStr(props, "ZS_PRACTICE_SWORD", "ITMW_1H_BAU_MACE", a);
      rb.AddMember("props", std::move(props), a);
      Json foods(rapidjson::kArrayType);
      auto food = [&](const char* item, const char* gesture, const char* enter = nullptr) {
        Json entry(rapidjson::kObjectType);
        addStr(entry, "item", item, a);
        addStr(entry, "gesture", gesture, a);
        if(enter)
          addStr(entry, "enter_gesture", enter, a);
        foods.PushBack(std::move(entry), a);
        };
      food("ITFO_APPLE", "T_FOOD_RANDOM_1", "T_FOOD_RANDOM_2");
      food("ITFO_CHEESE", "T_FOODHUGE_RANDOM_1");
      food("ITFO_BACON", "T_MEAT_RANDOM_1");
      food("ITFOMUTTON", "T_MEAT_RANDOM_1");
      rb.AddMember("foods", std::move(foods), a);
      addStr(rb, "food_end_gesture", "T_POTION_RANDOM_2", a);
      Json gestures(rapidjson::kArrayType);
      auto practice = [&](int maxRoll, const char* name) {
        Json entry(rapidjson::kObjectType);
        entry.AddMember("max_roll", maxRoll, a);
        addStr(entry, "gesture", name, a);
        gestures.PushBack(std::move(entry), a);
        };
      practice(25, "T_PRACTICEMAGIC");
      practice(50, "T_PRACTICEMAGIC2");
      practice(70, "T_PRACTICEMAGIC3");
      practice(90, "T_PRACTICEMAGIC4");
      practice(99, "R_SCRATCHHEAD");
      rb.AddMember("practice_gestures", std::move(gestures), a);
      rules.AddMember("routine_behavior", std::move(rb), a);
    }

    {
      Json dg(rapidjson::kObjectType);
      addStrArray(dg, "bandit_armors", {"base_gothic:itar_bdt_h", "base_gothic:itar_thorus_addon", "base_gothic:itar_bdt_m"}, a);
      addStrArray(dg, "pirate_armors", {"base_gothic:itar_pir_h_addon", "base_gothic:itar_pir_m_addon", "base_gothic:itar_pir_l_addon"}, a);
      addStrArray(dg, "ranger_armors", {"base_gothic:itar_ranger_addon"}, a);
      Json ga(rapidjson::kObjectType);
      addStrArray(ga, "0", {"base_gothic:itar_leather_l", "base_gothic:itar_bau_m", "base_gothic:itar_bau_l",
                            "base_gothic:itar_vlk_h", "base_gothic:itar_vlk_m", "base_gothic:itar_vlk_l"}, a);
      addStrArray(ga, "2", {"base_gothic:itar_mil_m", "base_gothic:itar_mil_l"}, a);
      addStrArray(ga, "1", {"base_gothic:itar_pal_h", "base_gothic:itar_pal_m"}, a);
      addStrArray(ga, "7", {"base_gothic:itar_sld_l", "base_gothic:itar_sld_m", "base_gothic:itar_sld_h"}, a);
      addStrArray(ga, "6", {"base_gothic:itar_sld_l", "base_gothic:itar_sld_m", "base_gothic:itar_sld_h",
                            "base_gothic:itar_djg_crawler", "base_gothic:itar_djg_h", "base_gothic:itar_djg_m", "base_gothic:itar_djg_l"}, a);
      addStrArray(ga, "5", {"base_gothic:itar_nov_l"}, a);
      addStrArray(ga, "4", {"base_gothic:itar_kdf_h", "base_gothic:itar_kdf_l"}, a);
      dg.AddMember("guild_armors", std::move(ga), a);
      cr.AddMember("disguises", std::move(dg), a);
    }

    {
      Json elt(rapidjson::kObjectType);
      elt.AddMember("tier1_chance", 40, a);
      elt.AddMember("tier2_chance", 80, a);
      cr.AddMember("empty_loot_thresholds", std::move(elt), a);
    }

    {
      Json bp(rapidjson::kObjectType);
      bp.AddMember("hp_num", 4, a);
      bp.AddMember("hp_den", 5, a);
      bp.AddMember("min_hp", 2, a);
      addStr(bp, "vfx", "spellFX_BELIARSRAGE", a);
      cr.AddMember("beliar_penalty", std::move(bp), a);
    }
    rules.AddMember("crime", std::move(cr), a);
  }

  // transfer
  {
    Json tf(rapidjson::kObjectType);
    tf.AddMember("item_given_y", scriptInt(ctx.script, "YPOS_ITEMGIVEN", 39), a);
    tf.AddMember("item_taken_y", scriptInt(ctx.script, "YPOS_ITEMTAKEN", 42), a);
    tf.AddMember("gold_given_y", scriptInt(ctx.script, "YPOS_GOLDGIVEN", 34), a);
    tf.AddMember("gold_taken_y", scriptInt(ctx.script, "YPOS_GOLDTAKEN", 36), a);
    addStr(tf, "default_lockpick_item", "base_gothic:itke_lockpick", a);
    Json nk(rapidjson::kObjectType);
    addStr(nk, "gold_given",  "PRINT_GOLDGEGEBEN",    a);
    addStr(nk, "gold_taken",  "PRINT_GOLDERHALTEN",   a);
    addStr(nk, "item_given",  "PRINT_ADDON_GEGEBEN",  a);
    addStr(nk, "item_taken",  "PRINT_ADDON_ERHALTEN", a);
    addStr(nk, "items_given", "PRINT_ITEMSGEGEBEN",   a);
    addStr(nk, "items_taken", "PRINT_ITEMSERHALTEN",  a);
    tf.AddMember("notice_keys", std::move(nk), a);
    rules.AddMember("transfer", std::move(tf), a);
  }

  // perception_ranges (all 25 G2 PERC_* ranges initialized by GameScript::initPerceptions)
  {
    Json pr(rapidjson::kObjectType);
    static constexpr std::pair<const char*, int32_t> kPercRanges[] = {
      {"assessdamage",       9999},
      {"assessothersdamage", 1000},
      {"assessdefeat",       2000},
      {"assessmurder",       2000},
      {"assessthreat",       1000},
      {"drawweapon",          500},
      {"assessfightsound",   3000},
      {"assessquietsound",   1000},
      {"assesstheft",        1000},
      {"assessusemob",       1000},
      {"assessenterroom",    1000},
      {"assessmagic",        9999},
      {"assessstopmagic",    9999},
      {"assesstalk",          500},
      {"assesswarn",         1000},
      {"movemob",             500},
      {"assesssurprise",     3500},
      {"observeintruder",     100},
      {"assessremoveweapon",  100},
      {"catchthief",          100},
      {"assesscall",          100},
      {"movenpc",             100},
      {"assesscaster",        100},
      {"npccommand",          100},
      {"observesuspect",      100},
      };
    for(const auto& [k, v] : kPercRanges)
      pr.AddMember(rapidjson::StringRef(k), v, a);
    rules.AddMember("perception_ranges", std::move(pr), a);
  }

  // focus_normal / focus_melee / focus_ranged / focus_magic from gameplay.json
  if(!ctx.sha.empty()) {
    const fs::path gpPath = GameplayDefinitions::section(*ctx.outDir, ctx.sha);
    if(fs::is_regular_file(gpPath)) {
      try {
        const auto gpDoc = DefinitionJson::read(gpPath);
        if(gpDoc.IsObject() && gpDoc.HasMember("instances") && gpDoc["instances"].IsObject()) {
          const auto& inst = gpDoc["instances"];
          auto writeFocus = [&](const char* key, const char* focusName) {
            if(!inst.HasMember(focusName) || !inst[focusName].IsObject())
              return;
            const auto& row = inst[focusName];
            FocusRecord f{};
            FocusRecord::fields([&](const char* field, auto member) {
              if(!row.HasMember(field))
                return;
              const auto& raw = row[field];
              const auto& val = (raw.IsArray() && !raw.Empty()) ? raw[0] : raw;
              auto& dst = f.*member;
              using T = std::remove_reference_t<decltype(dst)>;
              if constexpr(std::is_same_v<T, float>) {
                if(val.IsNumber())
                  dst = float(val.GetDouble());
                } else if constexpr(std::is_same_v<T, int32_t>) {
                if(val.IsInt())
                  dst = val.GetInt();
                }
              });
            Json obj(rapidjson::kObjectType);
            obj.AddMember("npc_longrange", double(f.npc_longrange), a);
            obj.AddMember("npc_range1",    double(f.npc_range1),    a);
            obj.AddMember("npc_range2",    double(f.npc_range2),    a);
            obj.AddMember("npc_azi",       double(f.npc_azi),       a);
            obj.AddMember("npc_elevdo",    double(f.npc_elevdo),    a);
            obj.AddMember("npc_elevup",    double(f.npc_elevup),    a);
            obj.AddMember("npc_prio",      f.npc_prio,              a);
            obj.AddMember("item_range1",   double(f.item_range1),   a);
            obj.AddMember("item_range2",   double(f.item_range2),   a);
            obj.AddMember("item_azi",      double(f.item_azi),      a);
            obj.AddMember("item_elevdo",   double(f.item_elevdo),   a);
            obj.AddMember("item_elevup",   double(f.item_elevup),   a);
            obj.AddMember("item_prio",     f.item_prio,             a);
            obj.AddMember("mob_range1",    double(f.mob_range1),    a);
            obj.AddMember("mob_range2",    double(f.mob_range2),    a);
            obj.AddMember("mob_azi",       double(f.mob_azi),       a);
            obj.AddMember("mob_elevdo",    double(f.mob_elevdo),    a);
            obj.AddMember("mob_elevup",    double(f.mob_elevup),    a);
            obj.AddMember("mob_prio",      f.mob_prio,              a);
            rules.AddMember(rapidjson::StringRef(key), std::move(obj), a);
            };
          writeFocus("focus_normal", "FOCUS_NORMAL");
          writeFocus("focus_melee",  "FOCUS_MELEE");
          writeFocus("focus_ranged", "FOCUS_RANGED");
          writeFocus("focus_magic",  "FOCUS_MAGIC");
          }
        } catch(...) {
        }
      }
    }

  // scalar rules & picklock sounds
  rules.AddMember("npc_dam_dive_time",  scriptInt(ctx.script, "NPC_DAM_DIVE_TIME",  100),   a);
  rules.AddMember("view_time_per_char", scriptInt(ctx.script, "VIEW_TIME_PER_CHAR", 550),   a);
  rules.AddMember("whirlwind_duration", scriptInt(ctx.script, "SPL_TIME_WHIRLWIND", 10000), a);
  addIntArray(rules, "story_npc_types", {
    scriptInt(ctx.script, "NPCTYPE_MAIN",    1),
    scriptInt(ctx.script, "NPCTYPE_OCMAIN",  4),
    scriptInt(ctx.script, "NPCTYPE_BL_MAIN", 7),
    }, a);
  {
    Json ps(rapidjson::kObjectType);
    addStr(ps, "move",    "PICKLOCK_MOV",     a);
    addStr(ps, "success", "PICKLOCK_SUCCESS", a);
    addStr(ps, "broken",  "PICKLOCK_BROKEN",  a);
    addStr(ps, "unlock",  "PICKLOCK_UNLOCK",  a);
    rules.AddMember("picklock_sounds", std::move(ps), a);
  }

  // Ambient inventory loot tables (B_CREATEAMBIENTINV)
  if(!ctx.sha.empty() && fs::is_regular_file(*ctx.outDir / "definitions" / ctx.sha / "helpers.json")) {
    try {
      const auto helperLib = NpcHelperDefinitions::read(*ctx.outDir, ctx.sha);
      if(auto it = helperLib.helpers.find("B_CREATEAMBIENTINV"); it != helperLib.helpers.end()) {
        if(const auto* amb = std::get_if<NpcHelperDefinitions::AmbientInventory>(&it->second)) {
          auto writeRolls = [&](const std::vector<std::vector<NpcHelperDefinitions::InventoryItem>>& rolls) {
            Json rArr(rapidjson::kArrayType);
            for(const auto& roll : rolls) {
              Json itemsArr(rapidjson::kArrayType);
              for(const auto& entry : roll) {
                Json obj(rapidjson::kObjectType);
                addStr(obj, "item", "base_gothic:" + toLowerAscii(entry.item), a);
                obj.AddMember("count", uint32_t(std::max(0, entry.count)), a);
                itemsArr.PushBack(std::move(obj), a);
                }
              rArr.PushBack(std::move(itemsArr), a);
              }
            return rArr;
            };
          Json aiObj(rapidjson::kObjectType);
          aiObj.AddMember("random_bound", amb->randomBound, a);
          Json gObj(rapidjson::kObjectType);
          for(const auto& [gId, table] : amb->guilds)
            gObj.AddMember(Json(std::to_string(gId).c_str(), a), writeRolls(table.rolls), a);
          aiObj.AddMember("guilds", std::move(gObj), a);
          aiObj.AddMember("fallback", writeRolls(amb->fallback.rolls), a);
          rules.AddMember("ambient_inv", std::move(aiObj), a);
          }
        }
      } catch(...) {}
    }

  doc.AddMember("rules", std::move(rules), a);
  writeJsonCompact(dataDir / "rules.json", doc);
  }

void exportFactionsAndGuilds(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return;
  const fs::path dataDir = *ctx.outDir / "data";
  fs::create_directories(dataDir);

  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();

  // 1. Narrative factions (preserved 8 base_gothic factions)
  {
    Json arr(rapidjson::kArrayType);
    struct StockFaction { const char* id; const char* name; const char* desc; };
    static constexpr StockFaction kBaseFactions[] = {
      {"base_gothic:citizens",    "Citizens of Khorinis", "Artisans, merchants and townsfolk of Khorinis."},
      {"base_gothic:blacksmiths", "Smiths Guild",         "Master blacksmiths and forge apprentices."},
      {"base_gothic:militia",     "City Militia",         "Town watch and militia of Khorinis."},
      {"base_gothic:paladins",    "Order of Paladins",    "The King's paladins stationed in Khorinis."},
      {"base_gothic:mercenaries", "Onar's Mercenaries",   "Lee's mercenaries defending Onar's farm."},
      {"base_gothic:fire_mages",  "Circle of Fire",       "Magicians of Innos at the Monastery."},
      {"base_gothic:water_mages", "Circle of Water",      "Adanos mages researching the ancient ruins."},
      {"base_gothic:bandits",     "Bandits",              "Outlaws roaming the wilds of Khorinis."},
      };
    for(const auto& f : kBaseFactions) {
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", f.id, a);
      addStr(obj, "name", f.name, a);
      addStr(obj, "description", f.desc, a);
      arr.PushBack(std::move(obj), a);
      if(ctx.exportedFactions != nullptr)
        ctx.exportedFactions->insert(f.id);
      }
    doc.AddMember("factions", std::move(arr), a);
  }

  // 2. guild_config
  const int32_t guildCount     = std::max<int32_t>(66, scriptInt(ctx.script, "GIL_MAX", 66));
  const int32_t tabAnzahl      = scriptInt(ctx.script, "TAB_ANZAHL", 42 * 42);
  const int32_t tableSize      = std::max<int32_t>(1, int32_t(std::lround(std::sqrt(double(std::max(1, tabAnzahl))))));
  const int32_t publicGuild    = scriptInt(ctx.script, "GIL_PUBLIC", 15);
  const int32_t humanSeparator = scriptInt(ctx.script, "GIL_SEPERATOR_HUM", 16);
  const int32_t orcSeparator   = scriptInt(ctx.script, "GIL_SEPERATOR_ORC", 58);

  {
    Json gc(rapidjson::kObjectType);
    gc.AddMember("guild_count",     guildCount, a);
    gc.AddMember("table_size",      tableSize, a);
    gc.AddMember("none_guild",      0, a);
    gc.AddMember("public_guild",    publicGuild, a);
    gc.AddMember("human_guild",     1, a);
    gc.AddMember("human_separator", humanSeparator, a);
    gc.AddMember("orc_separator",   orcSeparator, a);
    addStrArray(gc, "beyond_flags", {"orc"}, a);
    addStr(gc, "default_attitude", "hostile", a);
    doc.AddMember("guild_config", std::move(gc), a);
  }

  // 3. All 66 guilds
  static constexpr std::array<const char*, 66> kGuildSymbols = {
    "GIL_NONE",                    // 0
    "GIL_PAL",                     // 1 (also GIL_HUMAN)
    "GIL_MIL",                     // 2
    "GIL_VLK",                     // 3
    "GIL_KDF",                     // 4
    "GIL_NOV",                     // 5
    "GIL_DJG",                     // 6
    "GIL_SLD",                     // 7
    "GIL_BAU",                     // 8
    "GIL_BDT",                     // 9
    "GIL_STRF",                    // 10
    "GIL_DMT",                     // 11
    "GIL_OUT",                     // 12
    "GIL_PIR",                     // 13
    "GIL_KDW",                     // 14
    "GIL_PUBLIC",                  // 15 (also GIL_EMPTY_D)
    "GIL_SEPERATOR_HUM",           // 16
    "GIL_MEATBUG",                 // 17
    "GIL_SHEEP",                   // 18
    "GIL_GOBBO",                   // 19
    "GIL_GOBBO_SKELETON",          // 20
    "GIL_SUMMONED_GOBBO_SKELETON", // 21
    "GIL_SCAVENGER",               // 22
    "GIL_GIANT_RAT",               // 23
    "GIL_GIANT_BUG",               // 24
    "GIL_BLOODFLY",                // 25
    "GIL_WARAN",                   // 26
    "GIL_WOLF",                    // 27
    "GIL_SUMMONED_WOLF",           // 28
    "GIL_MINECRAWLER",             // 29
    "GIL_LURKER",                  // 30
    "GIL_SKELETON",                // 31
    "GIL_SUMMONED_SKELETON",       // 32
    "GIL_SKELETON_MAGE",           // 33
    "GIL_ZOMBIE",                  // 34
    "GIL_SNAPPER",                 // 35
    "GIL_SHADOWBEAST",             // 36
    "GIL_SHADOWBEAST_SKELETON",    // 37
    "GIL_HARPY",                   // 38
    "GIL_STONEGOLEM",              // 39
    "GIL_FIREGOLEM",               // 40
    "GIL_ICEGOLEM",                // 41
    "GIL_SUMMONED_GOLEM",          // 42
    "GIL_DEMON",                   // 43
    "GIL_SUMMONED_DEMON",          // 44
    "GIL_TROLL",                   // 45
    "GIL_SWAMPSHARK",              // 46
    "GIL_DRAGON",                  // 47
    "GIL_MOLERAT",                 // 48
    "GIL_ALLIGATOR",               // 49
    "GIL_SWAMPGOLEM",              // 50
    "GIL_Stoneguardian",           // 51
    "GIL_Gargoyle",                // 52
    "GIL_Empty_A",                 // 53
    "GIL_SummonedGuardian",        // 54
    "GIL_SummonedZombie",          // 55
    "GIL_EMPTY_B",                 // 56
    "GIL_EMPTY_C",                 // 57
    "GIL_SEPERATOR_ORC",           // 58
    "GIL_ORC",                     // 59
    "GIL_FRIENDLY_ORC",            // 60
    "GIL_UNDEADORC",               // 61
    "GIL_DRACONIAN",               // 62
    "GIL_EMPTY_X",                 // 63
    "GIL_EMPTY_Y",                 // 64
    "GIL_EMPTY_Z"                  // 65
    };

  GuildRecord guildVals{};
  bool        haveGuildVals = false;
  if(!ctx.sha.empty()) {
    const fs::path gpPath = GameplayDefinitions::section(*ctx.outDir, ctx.sha);
    if(fs::is_regular_file(gpPath)) {
      try {
        const auto gpDoc = DefinitionJson::read(gpPath);
        if(gpDoc.IsObject() && gpDoc.HasMember("instances") && gpDoc["instances"].IsObject()) {
          const auto& inst = gpDoc["instances"];
          if(inst.HasMember("GIL_VALUES") && inst["GIL_VALUES"].IsObject()) {
            const auto& row = inst["GIL_VALUES"];
            GuildRecord::fields([&](const char* field, auto member) {
              if(!row.HasMember(field))
                return;
              const auto& values = row[field];
              auto& destination = guildVals.*member;
              using T = std::remove_reference_t<decltype(destination)>;
              constexpr auto count = std::extent_v<T>;
              if(!values.IsArray() || values.Size() != count)
                return;
              using Elem = std::remove_extent_t<T>;
              for(rapidjson::SizeType k = 0; k < count; ++k) {
                if constexpr(std::is_same_v<Elem, int32_t>) {
                  if(values[k].IsInt())
                    destination[k] = values[k].GetInt();
                  } else if constexpr(std::is_same_v<Elem, std::string>) {
                  if(values[k].IsString())
                    destination[k] = DefinitionJson::bytes(values[k]);
                  }
                }
              });
            haveGuildVals = true;
            }
          }
        } catch(...) {
        haveGuildVals = false;
        }
      }
    }

  auto factionForGuild = [](int32_t g) -> std::string_view {
    switch(g) {
      case 1:  return "base_gothic:paladins";
      case 2:  return "base_gothic:militia";
      case 3:  return "base_gothic:citizens";
      case 4:
      case 5:  return "base_gothic:fire_mages";
      case 7:  return "base_gothic:mercenaries";
      case 9:  return "base_gothic:bandits";
      case 14: return "base_gothic:water_mages";
      default: return {};
      }
    };

  const auto* txtGuildsSym = ctx.script ? ctx.script->find_symbol_by_name("TXT_GUILDS") : nullptr;
  {
    Json guilds(rapidjson::kArrayType);
    for(int32_t i = 0; i < guildCount; ++i) {
      Json gObj(rapidjson::kObjectType);
      gObj.AddMember("id", i, a);
      const std::string sym = (size_t(i) < kGuildSymbols.size())
                                ? std::string(kGuildSymbols[size_t(i)])
                                : ("GIL_" + std::to_string(i));
      addStr(gObj, "symbol", sym, a);
      if(txtGuildsSym != nullptr && txtGuildsSym->type() == daedalus::DaedalusDataType::STRING &&
         size_t(i) < txtGuildsSym->count()) {
        const std::string disp = GothicText::fromLegacy(ctx.textEncoding, txtGuildsSym->get_string(uint16_t(i)));
        if(!disp.empty())
          addStr(gObj, "display_name", disp, a);
        }
      addStr(gObj, "faction", factionForGuild(i), a);

      Json traits(rapidjson::kArrayType);
      if(i < humanSeparator)
        traits.PushBack("human", a);
      else if(i > humanSeparator && i < orcSeparator)
        traits.PushBack("monster", a);
      else if(i > orcSeparator)
        traits.PushBack("orc", a);

      if(i == 20 || i == 21 || i == 31 || i == 32 || i == 33 || i == 34 || i == 37)
        traits.PushBack("undead", a);
      if(i == 20 || i == 21 || i == 31 || i == 32 || i == 33 || i == 37 ||
         i == 39 || i == 42 || i == 51 || i == 54)
        traits.PushBack("sinking_body", a);
      if(i == 47)
        traits.PushBack("dragon", a);
      gObj.AddMember("traits", std::move(traits), a);

      const bool isToughGuy = (i == 6 || i == 7 || i == 9 || i == 13);
      const bool callsGuards = (i == 1 || i == 2 || i == 3 || i == 7 || i == 8);
      const bool botheredByWeapon = (i != 11 && i != 59);
      std::string_view jurisdiction;
      if(i == 1 || i == 2 || i == 3)
        jurisdiction = "city";
      else if(i == 4 || i == 5)
        jurisdiction = "monastery";
      else if(i == 7 || i == 8)
        jurisdiction = "farm";

      gObj.AddMember("is_tough_guy", isToughGuy, a);
      gObj.AddMember("calls_guards", callsGuards, a);
      addStr(gObj, "jurisdiction", jurisdiction, a);
      gObj.AddMember("bothered_by_weapon", botheredByWeapon, a);

      if(haveGuildVals && uint32_t(i) < GuildRecord::count) {
        const uint32_t idx = uint32_t(i);
        const bool publicInheritSkip = (i >= 0 && i < publicGuild && i != 1 && !hasNonZeroGuildValues(guildVals, idx));
        if(!publicInheritSkip) {
          Json vObj(rapidjson::kObjectType);
          vObj.AddMember("water_depth_knee",    guildVals.water_depth_knee[idx], a);
          vObj.AddMember("water_depth_chest",   guildVals.water_depth_chest[idx], a);
          vObj.AddMember("jumpup_height",       guildVals.jumpup_height[idx], a);
          vObj.AddMember("swim_time",           guildVals.swim_time[idx], a);
          vObj.AddMember("dive_time",           guildVals.dive_time[idx], a);
          vObj.AddMember("step_height",         guildVals.step_height[idx], a);
          vObj.AddMember("jumplow_height",      guildVals.jumplow_height[idx], a);
          vObj.AddMember("jumpmid_height",      guildVals.jumpmid_height[idx], a);
          vObj.AddMember("slide_angle",         guildVals.slide_angle[idx], a);
          vObj.AddMember("slide_angle2",        guildVals.slide_angle2[idx], a);
          vObj.AddMember("disable_autoroll",    guildVals.disable_autoroll[idx], a);
          vObj.AddMember("surface_align",       guildVals.surface_align[idx], a);
          vObj.AddMember("climb_heading_angle", guildVals.climb_heading_angle[idx], a);
          vObj.AddMember("climb_horiz_angle",   guildVals.climb_horiz_angle[idx], a);
          vObj.AddMember("climb_ground_angle",  guildVals.climb_ground_angle[idx], a);
          vObj.AddMember("fight_range_base",    guildVals.fight_range_base[idx], a);
          vObj.AddMember("fight_range_fist",    guildVals.fight_range_fist[idx], a);
          vObj.AddMember("fight_range_g",       guildVals.fight_range_g[idx], a);
          vObj.AddMember("fight_range_1hs",     guildVals.fight_range_1hs[idx], a);
          vObj.AddMember("fight_range_1ha",     guildVals.fight_range_1ha[idx], a);
          vObj.AddMember("fight_range_2hs",     guildVals.fight_range_2hs[idx], a);
          vObj.AddMember("fight_range_2ha",     guildVals.fight_range_2ha[idx], a);
          vObj.AddMember("falldown_height",     guildVals.falldown_height[idx], a);
          vObj.AddMember("falldown_damage",     guildVals.falldown_damage[idx], a);
          vObj.AddMember("blood_disabled",      guildVals.blood_disabled[idx], a);
          vObj.AddMember("blood_max_distance",  guildVals.blood_max_distance[idx], a);
          vObj.AddMember("blood_amount",        guildVals.blood_amount[idx], a);
          vObj.AddMember("blood_flow",          guildVals.blood_flow[idx], a);
          addStr(vObj, "blood_emitter",       guildVals.blood_emitter[idx], a);
          addStr(vObj, "blood_texture",       guildVals.blood_texture[idx], a);
          vObj.AddMember("turn_speed",          guildVals.turn_speed[idx], a);
          gObj.AddMember("values", std::move(vObj), a);
          }
        }
      guilds.PushBack(std::move(gObj), a);
      }
    doc.AddMember("guilds", std::move(guilds), a);
  }

  // 4. Sparse GIL_ATTITUDES (from x to != hostile)
  {
    Json atts(rapidjson::kArrayType);
    if(ctx.script != nullptr) {
      if(const auto* sym = ctx.script->find_symbol_by_name("GIL_ATTITUDES");
         sym != nullptr && sym->type() == daedalus::DaedalusDataType::INT) {
        const size_t total = sym->count();
        for(int32_t from = 0; from < tableSize; ++from) {
          for(int32_t to = 0; to < tableSize; ++to) {
            const size_t idx = size_t(from) * size_t(tableSize) + size_t(to);
            if(idx >= total)
              break;
            const int32_t val = sym->get_int(uint16_t(idx));
            if(val == 0) // default_attitude = "hostile"
              continue;
            Json e(rapidjson::kObjectType);
            e.AddMember("from", from, a);
            e.AddMember("to", to, a);
            addStr(e, "attitude", attitudeName(val), a);
            atts.PushBack(std::move(e), a);
            }
          }
        }
      }
    doc.AddMember("attitudes", std::move(atts), a);
  }

  // 5. monster_attitudes from NpcWorldData
  {
    Json mAtts(rapidjson::kArrayType);
    if(!ctx.sha.empty()) {
      try {
        if(const auto rules = NpcWorldData::loadAttitudes(*ctx.outDir, ctx.sha)) {
          for(const auto& r : *rules) {
            Json e(rapidjson::kObjectType);
            e.AddMember("from", r.from, a);
            e.AddMember("to", r.to, a);
            addStr(e, "attitude", attitudeName(r.attitude), a);
            mAtts.PushBack(std::move(e), a);
            }
          }
        } catch(...) {
        }
      }
    doc.AddMember("monster_attitudes", std::move(mAtts), a);
  }

  writeJsonCompact(dataDir / "factions.json", doc);
  }

} // namespace BaseGothicRules
