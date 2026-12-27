// Phase M5b rules, factions, guilds & synchronous Luau formula hooks contract (`gothic-modkit-m5b-contract`):
//   Part A (always runs, 0 Gothic II files):
//     1. Declarative `data/rules.json` (`mode: "action_rpg"` & `"gothic2"`) + `data/factions.json`
//        (`guild_config`, `guilds`, `attitudes`, `monster_attitudes`, `values.falldown_height`/`falldown_damage`),
//        `RpgGuildTable` (`GuildTraits`, `guildAttitude`, `personAttitude`, `isFriendlyFire`, `falldown`),
//        and `patches/*.json` patching `"rules"`, `"factions"`, `"guilds"` with conflict provenance.
//     2. Sync hook timeout (`<= 250 us`), read-only safety (`tx:*` writes rejected) for `"combat.formula"`,
//        `"level.up"`, and `"trade.quote"`, plus zero-overhead FastFlag verification.
//     3. Standalone `GameSession` (`meadow.zen`) verifying `DamageValue` `hasHit` preservation when
//        `combat.formula` returns `{ damage = 42, critical = false }`, spell `Bullet::isSpell()` passing
//        `kind == "spell"` + `spell_id` (not `"ranged"`), `trade.buy_multiplier` scaling `Item::buyCost()` /
//        `Npc::buyItemByUid` / `Npc::buyItem`, `"trade.quote"` dynamic buy/sell pricing, `RpgInventoryTransfer::run`
//        stack transfer + `disabled` item block, `RpgGuildTable` (`personAttitude` / `isFriendlyFire` / `damageFall`),
//        and `RpgProgression` (`xpRequiredForLevel` standalone `>= 1`, G2 level-0 `0 -> 1` at `500` setting
//        `exp_next = 1500`, tiered attribute/talent LP brackets, `"level.up"` override).
//   Part B (`--g2 <base_dir>` or `--g2-only <base_dir>`):
//     1. Untouched `base_gothic/data/{rules,factions}.json` loads with 0 errors / 0 quarantine faults, 66 guilds,
//        `GIL_VALUES` falldown, `guildAttitude(GIL_PAL, GIL_MIL) == ATT_FRIENDLY`,
//        `guildAttitude(GIL_PAL, GIL_ORC) == ATT_HOSTILE`, `ranged_chance_min_dist == 1500`, `trade_multiplier == 0.3f`.
//     2. Live G2 0-C++-edit user mod overlay (`m5b_data_mod` + `m5b_hooks_mod`) patching `rules.json`,
//        `guilds` attitudes (`GIL_PAL->GIL_ORC`, `GIL_WOLF->GIL_PAL` surviving `B_INITMONSTERATTITUDES`) +
//        falldown, and Luau `"combat.formula"`, `"level.up"`, `"trade.quote"` hooks — verifying live combat
//        override + unhook restore, `givePlayerXp` & `B_GIVEPLAYERXP` level-0 `0 -> 1` + override,
//        `B_GETLEARNCOSTATTRIBUTE` / `B_TEACHATTRIBUTEPOINTS` + dialog `lessonCaption`, `Npc` buy/sell +
//        `Item::buyCost()`, and `guildAttitude` / `damageFall`.
//     3. `v59` save/load round-trip preserving dynamic `gilAttitudes` (`wld_setguildattitude`), patched
//        `lessonCaption`, `ModState`, and patched rules/hook parity.

#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"

#include "commandline.h"
#include "gamemusic.h"
#include "game/constants.h"
#include "game/damagecalculator.h"
#include "game/gamerules.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "game/gamesession.h"
#include "game/inventory.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modgamerules.h"
#include "modkit/modhost.h"
#include "modkit/modnarrative.h"
#include "modkit/modv2schemas.h"
#include "modkit/rpg_rules.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "world/bullet.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failCount = 0;

void reportFail(const char* expr, const char* file, int line) {
  std::fprintf(stderr, "FAIL [%s:%d]: %s\n", file, line, expr);
  ++failCount;
  }

#define CHECK(expr)                        \
  do {                                     \
    if(!(expr))                            \
      reportFail(#expr, __FILE__, __LINE__); \
    } while(false)

void setEnvVar(const char* name, const char* val) {
#if defined(_WIN32)
  _putenv_s(name, val != nullptr ? val : "");
#else
  if(val != nullptr)
    ::setenv(name, val, 1);
  else
    ::unsetenv(name);
#endif
  }

void writeTextFile(const fs::path& path, std::string_view text) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  if(!out)
    throw std::runtime_error("failed to write " + path.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material mat{};
  mat.name              = "M5B_MEADOW";
  mat.group             = asset::MaterialGroup::EARTH;
  mat.texture           = "DEFAULT.TGA";
  mat.color             = asset::Color{76, 118, 62, 255};
  mat.disable_collision = false;
  mesh.materials.push_back(mat);

  constexpr int   N    = 4;
  constexpr float HALF = 1600.f;
  constexpr float STEP = (2.f * HALF) / float(N);
  asset::Vec3 bmin{1e9f, 1e9f, 1e9f}, bmax{-1e9f, -1e9f, -1e9f};
  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -HALF + float(ix) * STEP;
      const float z = -HALF + float(iz) * STEP;
      const float y = 0.f;
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);

      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }
  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);
      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }
  return mesh;
  }

// Part A.1: Declarative rules.json (action_rpg & gothic2), factions.json, RpgGuildTable & patches/*.json provenance
void testPartA1DeclarativeRulesFactionsGuildsAndPatches(const fs::path& tmpRoot) {
  // 1a. Action-RPG rules.json + factions.json + RpgGuildTable
  {
    const fs::path gameDir = tmpRoot / "a1_action_rpg";
    fs::remove_all(gameDir);

    writeTextFile(gameDir / "mod.json", R"JSON({
      "id": "a1_action_rpg",
      "version": "1.0.0",
      "kind": "game",
      "sdk_api": "^4.0",
      "game": {
        "title": "A1 Action RPG",
        "entry_world": "meadow.zen",
        "start_waypoint": "START",
        "player_archetype": "PC_HERO"
      },
      "data": ["data/rules.json", "data/factions.json"]
    })JSON");

    writeTextFile(gameDir / "data" / "rules.json", R"JSON({
      "items": [{ "id": "a1_action_rpg:gold", "name": "Coins", "category": "misc" }],
      "rules": {
        "id": "a1_action_rpg:rules",
        "xp_base": 100,
        "combat_formula": {
          "mode": "action_rpg",
          "min_damage": 3,
          "ranged_chance_min_dist": 1200.0,
          "ranged_chance_max_dist": 6000.0
        },
        "progression": {
          "mode": "action_rpg",
          "allow_level_zero": false,
          "xp_per_level_step": 100,
          "lp_per_level": 7,
          "hp_per_level": 15,
          "attr_learn_brackets": {
            "str": [
              { "up_to": 30, "lp_cost": 1 },
              { "up_to": 60, "lp_cost": 2 },
              { "up_to": null, "lp_cost": 4 }
            ]
          },
          "fixed_talent_costs": {
            "sneak": [8]
          }
        },
        "trade": {
          "buy_multiplier": 1.5,
          "sell_multiplier": 0.4,
          "currency_item": "a1_action_rpg:gold"
        },
        "crime": {
          "crime_expire_days": 3,
          "bothered_by_weapon_ignore_friendly": false
        },
        "transfer": {
          "gold_given_y": 2,
          "gold_taken_y": 4
        }
      }
    })JSON");

    writeTextFile(gameDir / "data" / "factions.json", R"JSON({
      "factions": [
        { "id": "a1_action_rpg:wardens", "name": "Wardens", "description": "Town wardens" },
        { "id": "a1_action_rpg:raiders", "name": "Raiders", "description": "Hill raiders" }
      ],
      "guild_config": {
        "guild_count": 6,
        "table_size": 6,
        "none_guild": 0,
        "public_guild": 4,
        "human_guild": 1,
        "human_separator": 3,
        "orc_separator": 5,
        "beyond_flags": 2,
        "default_attitude": "neutral"
      },
      "guilds": [
        { "id": 0, "symbol": "GIL_NONE", "traits": ["human"] },
        {
          "id": 1,
          "symbol": "GIL_WARDEN",
          "faction": "a1_action_rpg:wardens",
          "jurisdiction": "warden_keep",
          "is_tough_guy": true,
          "calls_guards": true,
          "bothered_by_weapon": true,
          "traits": ["human"],
          "values": { "falldown_height": 300, "falldown_damage": 20 }
        },
        {
          "id": 2,
          "symbol": "GIL_RAIDER",
          "faction": "a1_action_rpg:raiders",
          "traits": ["human"],
          "values": { "falldown_height": 500, "falldown_damage": 10 }
        },
        { "id": 4, "symbol": "GIL_BEAST", "traits": ["monster"] },
        { "id": 5, "symbol": "GIL_UNDEAD", "traits": ["undead", "sinking_body"] }
      ],
      "attitudes": [
        { "from": 1, "to": 1, "attitude": "friendly" },
        { "from": 1, "to": 2, "attitude": "hostile" }
      ],
      "monster_attitudes": [
        { "from": 4, "to": 1, "attitude": "hostile" }
      ]
    })JSON");

    modkit::ModHostConfig cfg;
    modkit::ContentRegistry reg;
    modkit::ModHost host(cfg);
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadGamePackage(gameDir, {}, reg, false, warnings, err));
    CHECK(err.empty());
    CHECK(reg.findItemBySymbolOrId("GOLD") == reg.findItem("a1_action_rpg:gold"));
    CHECK(reg.hasCustomRules());
    CHECK(reg.rules().combatFormula.mode == "action_rpg");
    CHECK(reg.rules().progression.mode == "action_rpg");
    CHECK(reg.rules().combatFormula.minDamage == 3);
    CHECK(std::fabs(reg.rules().trade.buyMultiplier - 1.5f) < 1e-5f);
    CHECK(std::fabs(reg.rules().trade.sellMultiplier - 0.4f) < 1e-5f);
    CHECK(reg.hasGuildRules());
    CHECK(reg.factions().size() == 2u);

    modkit::RpgGuildTable gt;
    gt.rebuild(&reg.guildRules());
    CHECK(gt.guildCount() == 6u);
    CHECK(!gt.isStandaloneDefaults());
    CHECK(gt.guildTraits().has(1, GuildTraits::Human));
    CHECK(gt.guildTraits().has(4, GuildTraits::Monster));
    CHECK(gt.guildTraits().has(5, GuildTraits::Undead));
    CHECK(gt.guildTraits().has(5, GuildTraits::SinkingBody));
    // beyond_flags = 2 (GuildTraits::Orc) applies to guilds >= guild_count
    CHECK(gt.guildTraits().has(66, GuildTraits::Orc));
    CHECK(gt.guildTraits().has(100, GuildTraits::Orc));
    CHECK(gt.getGuildAttitude(1, 1) == ATT_FRIENDLY);
    CHECK(gt.getGuildAttitude(1, 2) == ATT_HOSTILE);
    CHECK(gt.guildValues().falldown_height[1] == 300);
    CHECK(gt.guildValues().falldown_damage[1] == 20);
    CHECK(gt.guildValues().falldown_height[2] == 500);
    CHECK(gt.isToughGuy(1, 0));
    CHECK(gt.wantsToCallGuards(1, 0));
    CHECK(gt.isBotheredByWeapon(1));
    CHECK(gt.jurisdiction(1) == "warden_keep");
    CHECK(gt.guildFaction(1) == "a1_action_rpg:wardens");

    // Dynamic setGuildAttitude mutation
    gt.setGuildAttitude(1, ATT_FRIENDLY, 2);
    CHECK(gt.getGuildAttitude(1, 2) == ATT_FRIENDLY);

    // Progression action_rpg xpRequiredForLevel >= 1 for level >= 2
    CHECK(modkit::RpgProgression::xpRequiredForLevel(reg.rules(), 2) >= 1);
    CHECK(modkit::RpgProgression::xpRequiredForLevel(reg.rules(), 3) >
          modkit::RpgProgression::xpRequiredForLevel(reg.rules(), 2));
    CHECK(modkit::RpgProgression::attributeLearnCost(reg.rules(), "str", 25) == 1);
    CHECK(modkit::RpgProgression::attributeLearnCost(reg.rules(), "str", 45) == 2);
    CHECK(modkit::RpgProgression::attributeLearnCost(reg.rules(), "str", 75) == 4);
    CHECK(modkit::RpgProgression::talentLearnCost(reg.rules(), TALENT_SNEAK, 1, 0) == 8);
  }

  {
    modkit::ContentRegistry reg;
    reg.setActiveGameId("other");
    std::string err;
    std::vector<std::string> warnings;
    CHECK(reg.loadDataJson("other", R"({"items":[{"id":"other:gold","name":"Coin"}]})", err));
    CHECK(reg.loadDataJson("addon", R"({"items":[{"id":"addon:gold","name":"Medal"}]})", err));
    CHECK(reg.applyPatchesJson("addon", R"({"patches":[{"domain":"items","target":"other:gold","op":"disable"}]})", warnings, err));
    CHECK(reg.isItemDisabled("GOLD") && !reg.isItemDisabled("addon:gold"));
    CHECK(!reg.loadDataJson("addon", R"({"items":[{"id":"addon:fake","name":"Fake","runtime_id":6929}]})", err));
    CHECK(err.find("runtime_id") != std::string::npos);
  }

  // 1b. Gothic2 mode rules.json + overlapping patches/*.json on "rules", "factions", and "guilds" with provenance
  {
    const fs::path gameDir  = tmpRoot / "a1_g2_rules";
    const fs::path modsRoot = tmpRoot / "a1_g2_mods";
    const fs::path modA     = modsRoot / "a1_patch_a";
    const fs::path modB     = modsRoot / "a1_patch_b";
    fs::remove_all(gameDir);
    fs::remove_all(modsRoot);

    writeTextFile(gameDir / "mod.json", R"JSON({
      "id": "a1_g2_rules",
      "version": "1.0.0",
      "kind": "game",
      "sdk_api": "^4.0",
      "game": {
        "title": "A1 G2 Rules",
        "entry_world": "meadow.zen",
        "start_waypoint": "START",
        "player_archetype": "PC_HERO"
      },
      "data": ["data/rules.json", "data/factions.json"]
    })JSON");
    writeTextFile(gameDir / "data" / "rules.json", R"JSON({
      "rules": {
        "id": "a1_g2_rules:rules",
        "xp_thresholds": [500, 1500],
        "combat_formula": { "mode": "gothic2", "min_damage": 5 },
        "progression": { "mode": "gothic2", "allow_level_zero": true, "xp_per_level_step": 500, "lp_per_level": 10 },
        "trade": { "buy_multiplier": 1.0, "sell_multiplier": 0.3 }
      }
    })JSON");
    writeTextFile(gameDir / "data" / "factions.json", R"JSON({
      "factions": [
        { "id": "a1_g2_rules:paladins", "name": "Paladins", "description": "Royal guard" }
      ],
      "guild_config": { "guild_count": 4, "table_size": 4, "default_attitude": "hostile" },
      "guilds": [
        { "id": 0, "symbol": "GIL_NONE" },
        { "id": 1, "symbol": "GIL_PAL", "faction": "a1_g2_rules:paladins", "values": { "falldown_height": 600, "falldown_damage": 10 } },
        { "id": 2, "symbol": "GIL_ORC", "values": { "falldown_height": 600, "falldown_damage": 10 } }
      ],
      "attitudes": [
        { "from": 1, "to": 2, "attitude": "hostile" }
      ],
      "monster_attitudes": [
        { "from": 2, "to": 1, "attitude": "hostile" }
      ]
    })JSON");

    writeTextFile(modA / "mod.json", R"JSON({
      "id": "a1_patch_a",
      "version": "1.0.0",
      "sdk_api": "^4.0",
      "dependencies": ["a1_g2_rules"],
      "patches": ["patches/a.json"]
    })JSON");
    writeTextFile(modA / "patches" / "a.json", R"JSON({
      "patches": [
        { "domain": "rules",    "target": "rules",                "op": "set", "field": "combat_formula.min_damage", "value": 9 },
        { "domain": "rules",    "target": "rules",                "op": "set", "field": "xp_thresholds[0]",          "value": 400 },
        { "domain": "factions", "target": "a1_g2_rules:paladins", "op": "set", "field": "name",                      "value": "Order A" },
        { "domain": "guilds",   "target": "attitudes",            "op": "set", "field": "GIL_PAL->GIL_ORC",          "value": "friendly" },
        { "domain": "guilds",   "target": "GIL_PAL",              "op": "set", "field": "values.falldown_damage",    "value": 33 }
      ]
    })JSON");

    writeTextFile(modB / "mod.json", R"JSON({
      "id": "a1_patch_b",
      "version": "1.0.0",
      "sdk_api": "^4.0",
      "dependencies": ["a1_g2_rules", "a1_patch_a"],
      "patches": ["patches/b.json"]
    })JSON");
    writeTextFile(modB / "patches" / "b.json", R"JSON({
      "patches": [
        { "domain": "rules",    "target": "rules",                "op": "set", "field": "combat_formula.min_damage", "value": 14 },
        { "domain": "rules",    "target": "rules",                "op": "set", "field": "trade.buy_multiplier",      "value": 0.0 },
        { "domain": "factions", "target": "a1_g2_rules:paladins", "op": "set", "field": "name",                      "value": "Order B" },
        { "domain": "guilds",   "target": "attitudes",            "op": "set", "field": "GIL_PAL->GIL_ORC",          "value": "angry" },
        { "domain": "guilds",   "target": "monster_attitudes",    "op": "set", "field": "monster_attitudes",         "value": [] }
      ]
    })JSON");

    modkit::ModHostConfig cfg;
    modkit::ContentRegistry reg;
    modkit::ModHost host(cfg);
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadGamePackage(gameDir, modsRoot, reg, false, warnings, err));
    CHECK(err.empty());
    CHECK(reg.rules().combatFormula.mode == "gothic2");
    CHECK(reg.rules().combatFormula.minDamage == 14);
    // Indexed xp_thresholds[0] patch sets rulesProgressionPatched()
    CHECK(reg.rulesProgressionPatched());
    CHECK(reg.rules().xpThresholds.size() >= 1u && reg.rules().xpThresholds[0] == 400);
    // trade.buy_multiplier = 0.0 works without clamping to 0.01
    CHECK(std::fabs(reg.rules().trade.buyMultiplier) < 1e-6f);
    CHECK(modkit::RpgTradeQuote::buyBasePrice(reg.rules(), 100) == 0);
    // monster_attitudes op:"set" with [] clears prior monster_attitudes
    CHECK(reg.guildRules().monsterAttitudes.empty());
    const auto* palFac = reg.findFaction("a1_g2_rules:paladins");
    CHECK(palFac != nullptr && palFac->name == "Order B");

    // frontendRegistry.applyUiPatchesJson accepts backend domain "guilds" cleanly without errors
    {
      modkit::ContentRegistry uiReg;
      std::vector<std::string> uiWarnings;
      std::string uiErr;
      CHECK(uiReg.applyUiPatchesJson("a1_patch_a", R"JSON({
        "patches": [
          { "domain": "guilds", "target": "attitudes",         "op": "set", "field": "GIL_PAL->GIL_ORC",  "value": "friendly" },
          { "domain": "guilds", "target": "monster_attitudes", "op": "set", "field": "monster_attitudes", "value": [] }
        ]
      })JSON", uiWarnings, uiErr));
      CHECK(uiErr.empty());
    }

    modkit::RpgGuildTable gt;
    gt.rebuild(&reg.guildRules());
    CHECK(gt.getGuildAttitude(1, 2) == ATT_ANGRY);
    CHECK(gt.guildValues().falldown_damage[1] == 33);

    bool sawRulesConflict = false, sawFactionConflict = false, sawGuildConflict = false;
    for(const auto& c : reg.patchConflicts()) {
      if(c.domain == "rules" && c.field == "combat_formula.min_damage")
        sawRulesConflict = (c.modId == "a1_patch_b" && c.previousModId == "a1_patch_a");
      if(c.domain == "factions" && c.field == "name")
        sawFactionConflict = (c.modId == "a1_patch_b" && c.previousModId == "a1_patch_a");
      if(c.domain == "guilds" && c.field == "GIL_PAL->GIL_ORC")
        sawGuildConflict = (c.modId == "a1_patch_b" && c.previousModId == "a1_patch_a");
      }
    CHECK(sawRulesConflict);
    CHECK(sawFactionConflict);
    CHECK(sawGuildConflict);
  }

  // 1c. Codex Round 1 regressions:
  //   - P1: guild_count / table_size > 66 and guild id >= 66 rejected at load & patch; RpgGuildTable clamps to 66
  //   - P2: xp_thresholds preserves leading 0 for G2 level-0 progression when loaded from JSON
  //   - P2: crime.disguises.*_armors distinguishes explicitly empty [] / array_remove from absent
  //   - P2: monster_attitudes op:"set" erases stale monster-table attitude overrides while keeping human overrides
  {
    // P1: reject guild_count > 66, table_size > 66, guild id >= 66 in loadFactionsJson & patch
    {
      modkit::ContentRegistry r1;
      std::string err;
      CHECK(!r1.loadDataJson("bad_gc", R"JSON({
        "guild_config": { "guild_count": 67, "table_size": 16 }
      })JSON", err));
      CHECK(!err.empty());

      modkit::ContentRegistry r2;
      err.clear();
      CHECK(!r2.loadDataJson("bad_ts", R"JSON({
        "guild_config": { "guild_count": 66, "table_size": 67 }
      })JSON", err));
      CHECK(!err.empty());

      modkit::ContentRegistry r3;
      err.clear();
      CHECK(!r3.loadDataJson("bad_gid", R"JSON({
        "guild_config": { "guild_count": 66, "table_size": 16 },
        "guilds": [{ "id": 66, "symbol": "GIL_EXTRA" }]
      })JSON", err));
      CHECK(!err.empty());

      modkit::ContentRegistry r4;
      err.clear();
      std::vector<std::string> warns;
      CHECK(r4.loadDataJson("ok_gc", R"JSON({
        "guild_config": { "guild_count": 66, "table_size": 16 }
      })JSON", err));
      CHECK(!r4.applyPatchesJson("bad_patch", R"JSON({
        "patches": [{ "domain": "guilds", "target": "guild_config", "op": "set", "field": "guild_count", "value": 70 }]
      })JSON", warns, err));
      CHECK(!err.empty());

      modkit::GuildRulesConfig oversized;
      oversized.config.guildCount = 90;
      oversized.config.tableSize  = 90;
      modkit::RpgGuildTable gt;
      gt.rebuild(&oversized);
      CHECK(gt.guildCount() == size_t(GuildRecord::count));
      CHECK(gt.tableSize() == size_t(GuildRecord::count));
    }

    // P2: JSON xp_thresholds preserves leading 0 for G2 level-0 progression
    {
      modkit::ContentRegistry reg;
      std::string err;
      CHECK(reg.loadDataJson("g2_xp_json", R"JSON({
        "rules": {
          "progression": { "mode": "gothic2", "allow_level_zero": true, "xp_per_level_step": 500 },
          "xp_thresholds": [0, 500, 900, 1400]
        }
      })JSON", err));
      CHECK(err.empty());
      CHECK(reg.rules().xpThresholds.size() == 4u);
      if(reg.rules().xpThresholds.size() == 4u) {
        CHECK(reg.rules().xpThresholds[0] == 0);
        CHECK(reg.rules().xpThresholds[1] == 500);
        CHECK(reg.rules().xpThresholds[2] == 900);
        CHECK(reg.rules().xpThresholds[3] == 1400);
        }
      CHECK(modkit::RpgProgression::xpRequiredForLevel(reg.rules(), 1) == 500);
      CHECK(modkit::RpgProgression::xpRequiredForLevel(reg.rules(), 2) == 900);
    }

    // P2: explicitly emptied crime.disguises.*_armors sets has*Armors flags
    {
      modkit::ContentRegistry reg;
      std::vector<std::string> warns;
      std::string err;
      CHECK(reg.loadDataJson("empty_disguise_base", R"JSON({
        "rules": {
          "crime": {
            "disguises": {
              "bandit_armors": [],
              "pirate_armors": ["ITAR_PIR_L_ADDON"],
              "ranger_armors": []
            }
          }
        }
      })JSON", err));
      CHECK(reg.rules().crime.disguises.hasBanditArmors && reg.rules().crime.disguises.banditArmors.empty());
      CHECK(reg.rules().crime.disguises.hasPirateArmors && reg.rules().crime.disguises.pirateArmors.size() == 1u);
      CHECK(reg.rules().crime.disguises.hasRangerArmors && reg.rules().crime.disguises.rangerArmors.empty());
      CHECK(reg.applyPatchesJson("empty_disguise_patch", R"JSON({
        "patches": [
          { "domain": "rules", "target": "rules", "op": "array_remove", "field": "crime.disguises.pirate_armors", "value": "ITAR_PIR_L_ADDON" }
        ]
      })JSON", warns, err));
      CHECK(reg.rules().crime.disguises.hasPirateArmors && reg.rules().crime.disguises.pirateArmors.empty());
    }

    // Codex Round 2 P2: data-file progression activates rulesProgressionPatched() for user mods (not base_gothic),
    // and explicitly emptied crime.witness_exempt_guilds sets hasWitnessExemptGuilds
    {
      modkit::ContentRegistry baseReg;
      std::string err;
      CHECK(baseReg.loadDataJson("base_gothic", R"JSON({
        "rules": {
          "progression": { "lp_per_level": 10 },
          "crime": { "witness_exempt_guilds": [11] }
        }
      })JSON", err));
      CHECK(!baseReg.rulesProgressionPatched());
      CHECK(baseReg.rules().crime.hasWitnessExemptGuilds);
      CHECK(modkit::RpgCrimeRules::isWitnessExempt(baseReg.rules(), 11));

      CHECK(baseReg.loadDataJson("user_rules_data_mod", R"JSON({
        "rules": {
          "progression": { "lp_per_level": 15 },
          "crime": { "witness_exempt_guilds": [] }
        }
      })JSON", err));
      CHECK(baseReg.rulesProgressionPatched());
      CHECK(baseReg.rules().crime.hasWitnessExemptGuilds);
      CHECK(baseReg.rules().crime.witnessExemptGuilds.empty());
      CHECK(!modkit::RpgCrimeRules::isWitnessExempt(baseReg.rules(), 11));

      modkit::ContentRegistry patchReg;
      std::vector<std::string> warns;
      CHECK(patchReg.loadDataJson("base_gothic", R"JSON({
        "rules": { "crime": { "witness_exempt_guilds": [11] } }
      })JSON", err));
      CHECK(patchReg.applyPatchesJson("remove_exempt_mod", R"JSON({
        "patches": [
          { "domain": "rules", "target": "rules", "op": "set", "field": "crime.protected_animals",
            "value": { "guilds": [32], "attack_reason": 7, "crime": 1 } },
          { "domain": "rules", "target": "rules", "op": "array_remove", "field": "crime.witness_exempt_guilds", "value": 11 }
        ]
      })JSON", warns, err));
      CHECK(patchReg.rules().crime.hasWitnessExemptGuilds);
      CHECK(patchReg.rules().crime.witnessExemptGuilds.empty());
      CHECK(patchReg.rules().crime.protectedAnimals.guilds == std::vector<int32_t>{32});
      CHECK(patchReg.rules().crime.protectedAnimals.exemptAivar == -1);
      CHECK(!patchReg.loadDataJson("invalid_slot", R"JSON({
        "rules": { "crime": { "protected_animals": { "guilds":[32], "attack_reason":7, "crime":1, "exempt_aivar":100 } } }
      })JSON", err));
    }

    // P2: monster_attitudes op:"set" removes stale monster overrides without dropping human attitude overrides
    {
      modkit::ContentRegistry reg;
      std::vector<std::string> warns;
      std::string err;
      CHECK(reg.loadDataJson("base_att", R"JSON({
        "guild_config": { "guild_count": 4, "table_size": 4, "default_attitude": "hostile" },
        "guilds": [
          { "id": 0, "symbol": "GIL_NONE" },
          { "id": 1, "symbol": "GIL_PAL" },
          { "id": 2, "symbol": "GIL_WOLF" },
          { "id": 3, "symbol": "GIL_ORC" }
        ],
        "monster_attitudes": [{ "from": 2, "to": 1, "attitude": "friendly" }]
      })JSON", err));
      CHECK(reg.applyPatchesJson("mod_a", R"JSON({
        "patches": [
          { "domain": "guilds", "target": "attitudes",         "op": "set", "field": "GIL_PAL->GIL_ORC",  "value": "friendly" },
          { "domain": "guilds", "target": "monster_attitudes", "op": "set", "field": "GIL_WOLF->GIL_PAL", "value": "neutral" }
        ]
      })JSON", warns, err));
      CHECK(reg.applyPatchesJson("mod_b", R"JSON({
        "patches": [
          { "domain": "guilds", "target": "monster_attitudes", "op": "set", "field": "monster_attitudes", "value": [] }
        ]
      })JSON", warns, err));
      CHECK(reg.guildRules().monsterAttitudes.empty());
      bool hasStaleMonsterOv = false;
      bool hasHumanOv        = false;
      for(const auto& ov : reg.modAttitudeOverrides()) {
        if(ov.monsterTable && ov.from == 2 && ov.to == 1)
          hasStaleMonsterOv = true;
        if(!ov.monsterTable && ov.from == 1 && ov.to == 3 && ov.attitude == "friendly")
          hasHumanOv = true;
        }
      CHECK(!hasStaleMonsterOv);
      CHECK(hasHumanOv);
    }

    // #2163 items 2, 3, 4: standalone monster_attitudes (with human_separator expansion),
    // array_remove on attitudes/monster_attitudes, and partial/traits-only guild value defaults
    {
      modkit::ContentRegistry reg;
      std::vector<std::string> warns;
      std::string err;
      CHECK(reg.loadDataJson("standalone_factions", R"JSON({
        "guild_config": {
          "guild_count": 24,
          "table_size": 24,
          "human_guild": 1,
          "public_guild": 4,
          "human_separator": 16,
          "default_attitude": "neutral"
        },
        "guilds": [
          { "id": 1,  "symbol": "GIL_CITIZEN", "traits": ["human"] },
          { "id": 2,  "symbol": "GIL_STATUE",  "traits": ["human"],   "values": { "turn_speed": 0 } },
          { "id": 20, "symbol": "GIL_WOLF",    "traits": ["monster"], "values": { "fight_range_base": 95 } }
        ],
        "attitudes": [
          { "from": 1, "to": 2, "attitude": "friendly" }
        ],
        "monster_attitudes": [
          { "from": 20, "to": 16, "attitude": "hostile" }
        ]
      })JSON", err));

      modkit::RpgGuildTable gt;
      gt.rebuild(&reg.guildRules());
      // #2163 item 4: traits-only & partial guilds preserve turn_speed=150; explicit turn_speed=0 stays 0
      CHECK(gt.guildValues().turn_speed[1]  == 150);
      CHECK(gt.guildValues().turn_speed[2]  == 0);
      CHECK(gt.guildValues().turn_speed[20] == 150);
      CHECK(gt.guildValues().fight_range_base[20] == 95);
      // #2163 item 2: monster_attitudes applied in standalone with human_separator=16 expanded over Human guilds
      const size_t gc = gt.guildCount();
      CHECK(gt.attitudes()[20 * gc + 1] == ATT_HOSTILE);
      CHECK(gt.attitudes()[20 * gc + 2] == ATT_HOSTILE);
      CHECK(gt.attitudes()[1  * gc + 2] == ATT_FRIENDLY);

      // Mod attitudes patch targeting 20->1 overrides base monster_attitudes (20->humanSep=hostile) when replayed
      CHECK(reg.applyPatchesJson("att_mod_override", R"JSON({
        "patches": [
          { "domain": "guilds", "target": "attitudes", "op": "set", "field": "20->1", "value": "friendly" }
        ]
      })JSON", warns, err));
      gt.rebuild(&reg.guildRules(), &reg.modAttitudeOverrides());
      CHECK(gt.attitudes()[20 * gc + 1] == ATT_FRIENDLY);
      CHECK(gt.attitudes()[20 * gc + 2] == ATT_HOSTILE);
      CHECK(reg.applyPatchesJson("att_mod_override_rm", R"JSON({
        "patches": [
          { "domain": "guilds", "target": "attitudes", "op": "array_remove", "field": "20->1", "value": "friendly" }
        ]
      })JSON", warns, err));

      // #2163 item 3: array_remove deletes matching pair from attitudes/monster_attitudes and modAttitudeOverrides
      CHECK(reg.applyPatchesJson("att_mod_add", R"JSON({
        "patches": [
          { "domain": "guilds", "target": "attitudes", "op": "array_add", "field": "attitudes", "value": { "from": 1, "to": 2, "attitude": "friendly" } },
          { "domain": "guilds", "target": "monster_attitudes", "op": "array_add", "field": "monster_attitudes", "value": { "from": 20, "to": 16, "attitude": "hostile" } }
        ]
      })JSON", warns, err));
      CHECK(!reg.modAttitudeOverrides().empty());
      CHECK(reg.applyPatchesJson("att_mod_rm", R"JSON({
        "patches": [
          { "domain": "guilds", "target": "attitudes", "op": "array_remove", "field": "attitudes", "value": { "from": 1, "to": 2, "attitude": "friendly" } },
          { "domain": "guilds", "target": "monster_attitudes", "op": "array_remove", "field": "monster_attitudes", "value": { "from": 20, "to": 16, "attitude": "hostile" } }
        ]
      })JSON", warns, err));
      CHECK(reg.guildRules().attitudes.empty());
      CHECK(reg.guildRules().monsterAttitudes.empty());
      CHECK(reg.modAttitudeOverrides().empty());
      gt.rebuild(&reg.guildRules());
      CHECK(gt.attitudes()[20 * gc + 1] == ATT_NEUTRAL);
      CHECK(gt.attitudes()[1  * gc + 2] == ATT_NEUTRAL);
    }
  }

  std::cout << "PASS: Part A.1 declarative rules.json, factions.json, RpgGuildTable & patch provenance\n";
  }

// Part A.2: Sync hook <= 250 us timeout, read-only tx:* safety & zero-overhead FastFlag verification
void testPartA2SyncHooksSafetyAndFastFlags(const fs::path& tmpRoot) {
  // 2a. Infinite loop & forbidden world.transaction inside combat.formula, level.up, trade.quote
  {
    const fs::path gameDir = tmpRoot / "a2_ro_timeout";
    fs::remove_all(gameDir);

    writeTextFile(gameDir / "mod.json", R"JSON({
      "id": "a2_ro_timeout",
      "version": "1.0.0",
      "kind": "game",
      "sdk_api": "^4.0",
      "game": {
        "title": "A2 RO Timeout",
        "entry_world": "meadow.zen",
        "start_waypoint": "START",
        "player_archetype": "PC_HERO"
      },
      "data": ["data/items.json", "data/rules.json"],
      "scripts": ["main.luau"]
    })JSON");
    writeTextFile(gameDir / "data" / "items.json", R"JSON({
      "items": [{ "id": "a2_ro_timeout:coin", "name": "Coin", "category": "misc", "base_value": 100 }]
    })JSON");
    writeTextFile(gameDir / "data" / "rules.json", R"JSON({
      "rules": { "id": "a2_ro_timeout:rules", "mode": "gothic2" }
    })JSON");
    writeTextFile(gameDir / "main.luau", R"LUAU(
      hooks.register("combat.formula", function(ctx)
        local ok = pcall(function()
          world.transaction(function(tx) tx:set_state("mutated_combat", 1) end)
        end)
        if ok then
          return { damage = 999, critical = true }
        end
        while true do end
      end)

      hooks.register("level.up", function(ctx)
        pcall(function()
          world.transaction(function(tx) tx:set_state("mutated_level", 1) end)
        end)
        while true do end
      end)

      hooks.register("trade.quote", function(ctx)
        pcall(function()
          world.transaction(function(tx) tx:set_state("mutated_trade", 1) end)
        end)
        while true do end
      end)
    )LUAU");

    modkit::ModHostConfig cfg;
    cfg.syncHookBudgetUs     = 250u;
    cfg.quarantineFaultLimit = 20u;
    modkit::ContentRegistry reg;
    modkit::ModHost host(cfg);
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadGamePackage(gameDir, {}, reg, false, warnings, err));
    CHECK(err.empty());
    CHECK(host.hasCombatFormulaHook());
    CHECK(host.hasLevelUpHook());
    CHECK(host.hasTradeQuoteHook());

    modkit::HeadlessWorldAdapter world(reg);
    const auto hero   = world.addActor("PC_HERO", true);
    const auto trader = world.addActor("NPC_TRADER", false);

    const auto t0 = std::chrono::steady_clock::now();

    modkit::CombatFormulaInput cin;
    cin.attacker = hero;
    cin.victim   = trader;
    cin.defaultDamage = 18;
    const auto cres = host.evaluateCombatFormula(world, cin);
    CHECK(!cres.handled);

    modkit::LevelUpHookInput lin;
    lin.entity   = hero;
    lin.oldLevel = 0;
    lin.newLevel = 1;
    lin.totalXp  = 500;
    lin.lpGained = 10;
    lin.hpGained = 12;
    const auto lres = host.evaluateLevelUp(world, lin);
    CHECK(!lres.modified);

    const int32_t quoted = host.evaluateTradeQuote(world, hero, trader, modkit::ItemUid{1u}, 77, true);
    CHECK(quoted == 77); // aborted/timed-out hook falls back cleanly to basePrice

    const auto elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count();
    CHECK(elapsedUs < 50000); // aborted cleanly far faster than 50ms total
    CHECK(!host.stateStore().get("a2_ro_timeout", "mutated_combat").has_value());
    CHECK(!host.stateStore().get("a2_ro_timeout", "mutated_level").has_value());
    CHECK(!host.stateStore().get("a2_ro_timeout", "mutated_trade").has_value());
    CHECK(!host.statuses().empty() && host.statuses()[0].faultCount >= 3u);
  }

  // 2b. Zero-overhead FastFlag: mod has main.luau without M5b hooks -> FastFlags false, 0 faults, fast calls
  {
    const fs::path gameDir = tmpRoot / "a2_fastflags";
    fs::remove_all(gameDir);

    writeTextFile(gameDir / "mod.json", R"JSON({
      "id": "a2_fastflags",
      "version": "1.0.0",
      "kind": "game",
      "sdk_api": "^4.0",
      "game": {
        "title": "A2 FastFlags",
        "entry_world": "meadow.zen",
        "start_waypoint": "START",
        "player_archetype": "PC_HERO"
      },
      "data": ["data/items.json", "data/rules.json"],
      "scripts": ["main.luau"]
    })JSON");
    writeTextFile(gameDir / "data" / "items.json", R"JSON({
      "items": [{ "id": "a2_fastflags:apple", "name": "Apple", "category": "food", "base_value": 8 }]
    })JSON");
    writeTextFile(gameDir / "data" / "rules.json", R"JSON({
      "rules": { "id": "a2_fastflags:rules", "mode": "gothic2" }
    })JSON");
    writeTextFile(gameDir / "main.luau", R"LUAU(
      hooks.register("item.use_effect", "a2_fastflags:apple", function(ctx)
        return true
      end)
    )LUAU");

    modkit::ModHostConfig cfg;
    cfg.syncHookBudgetUs     = 250u;
    cfg.quarantineFaultLimit = 5u;
    modkit::ContentRegistry reg;
    modkit::ModHost host(cfg);
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadGamePackage(gameDir, {}, reg, false, warnings, err));
    CHECK(err.empty());
    CHECK(!host.hasCombatFormulaHook());
    CHECK(!host.hasLevelUpHook());
    CHECK(!host.hasTradeQuoteHook());

    modkit::HeadlessWorldAdapter world(reg);
    const auto hero   = world.addActor("PC_HERO", true);
    const auto trader = world.addActor("NPC_TRADER", false);

    const auto start = std::chrono::steady_clock::now();
    for(int i = 0; i < 500; ++i) {
      modkit::CombatFormulaInput cin;
      cin.attacker = hero;
      cin.victim   = trader;
      cin.defaultDamage = 15;
      CHECK(!host.evaluateCombatFormula(world, cin).handled);

      modkit::LevelUpHookInput lin;
      lin.entity   = hero;
      lin.oldLevel = 1;
      lin.newLevel = 2;
      CHECK(!host.evaluateLevelUp(world, lin).modified);

      CHECK(host.evaluateTradeQuote(world, hero, trader, modkit::ItemUid{1u}, 55, true) == 55);
      }
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    CHECK(elapsedMs < 100);
    CHECK(!host.statuses().empty() && host.statuses()[0].faultCount == 0u);
  }

  // 2c. inReadOnlyHook blocks timers/ui/events/hooks across combat.formula, level.up, trade.quote;
  //     trade.quote runs at basePrice == 0 & can quote 0; HeadlessWorldAdapter::setLevel(0) & checkLevelUp at level 0
  {
    const fs::path gameDir = tmpRoot / "a2_ro_guards_and_zero_trade";
    fs::remove_all(gameDir);

    writeTextFile(gameDir / "mod.json", R"JSON({
      "id": "a2_ro_guards",
      "version": "1.0.0",
      "kind": "game",
      "sdk_api": "^4.0",
      "game": {
        "title": "A2 RO Guards",
        "entry_world": "meadow.zen",
        "start_waypoint": "START",
        "player_archetype": "PC_HERO"
      },
      "data": ["data/items.json", "data/rules.json"],
      "scripts": ["main.luau"]
    })JSON");
    writeTextFile(gameDir / "data" / "items.json", R"JSON({
      "items": [
        { "id": "a2_ro_guards:free_orb", "name": "Free Orb", "category": "misc", "base_value": 0 },
        { "id": "a2_ro_guards:paid_orb", "name": "Paid Orb", "category": "misc", "base_value": 50 }
      ]
    })JSON");
    writeTextFile(gameDir / "data" / "rules.json", R"JSON({
      "rules": {
        "id": "a2_ro_guards:rules",
        "combat_formula": { "mode": "gothic2" },
        "progression": { "mode": "gothic2", "allow_level_zero": true, "xp_per_level_step": 500, "lp_per_level": 10, "hp_per_level": 12 },
        "trade": { "buy_multiplier": 0.0, "sell_multiplier": 0.3 }
      }
    })JSON");
    writeTextFile(gameDir / "main.luau", R"LUAU(
      local function checkAllReadOnlyBlocked()
        local tests = {
          function() timers.after(100, function() end) end,
          function() timers.every(100, function() end) end,
          function() timers.cancel(1) end,
          function() ui.register_panel({ id = "ro_p", title = "RO" }) end,
          function() ui.register_setting({ id = "ro_s", label = "RO", kind = "toggle", default_value = false }) end,
          function() ui.register_hotkey({ id = "ro_k", label = "RO", key = "K", action = "x" }) end,
          function() events.on("tick", function() end) end,
          function() hooks.register("item.use", function() return false end) end,
          function() state.set("ro_mut", 1) end,
        }
        for _, fn in ipairs(tests) do
          local ok, msg = pcall(fn)
          if ok or string.find(tostring(msg), "forbidden inside a read-only", 1, true) == nil then
            return false
          end
        end
        return true
      end

      hooks.register("combat.formula", function(ctx)
        if not checkAllReadOnlyBlocked() then
          return { damage = 999, critical = true }
        end
        return { damage = 21, critical = false }
      end)

      hooks.register("level.up", function(ctx)
        if not checkAllReadOnlyBlocked() then
          return { lp_gained = 999, hp_gained = 999 }
        end
        return { lp_gained = 14, hp_gained = 16 }
      end)

      hooks.register("trade.quote", function(ctx)
        if not checkAllReadOnlyBlocked() then
          return 999
        end
        if ctx.item_id == "a2_ro_guards:free_orb" then
          return 19
        end
        return 0
      end)
    )LUAU");

    modkit::ModHostConfig cfg;
    cfg.syncHookBudgetUs     = 1000u;
    cfg.quarantineFaultLimit = 10u;
    modkit::ContentRegistry reg;
    modkit::ModHost host(cfg);
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadGamePackage(gameDir, {}, reg, false, warnings, err));
    CHECK(err.empty());

    modkit::HeadlessWorldAdapter world(reg);
    const auto hero   = world.addActor("PC_HERO", true);
    const auto trader = world.addActor("NPC_TRADER", false);

    // Every forbidden mutation API inside combat.formula, level.up, and trade.quote was blocked by inReadOnlyHook
    modkit::CombatFormulaInput cin;
    cin.attacker = hero;
    cin.victim   = trader;
    cin.defaultDamage = 5;
    const auto cres = host.evaluateCombatFormula(world, cin);
    CHECK(cres.handled && cres.damage == 21 && !cres.critical);

    modkit::LevelUpHookInput lin;
    lin.entity   = hero;
    lin.oldLevel = 0;
    lin.newLevel = 1;
    lin.totalXp  = 500;
    const auto lres = host.evaluateLevelUp(world, lin);
    CHECK(lres.modified && lres.lpGained == 14 && lres.hpGained == 16);

    // Zero-price trade.quote test: hook executes at basePrice == 0 AND can return 0 without clamping to 1
    auto freeUid = world.giveItem(trader, "a2_ro_guards:free_orb", 1, std::nullopt);
    auto paidUid = world.giveItem(trader, "a2_ro_guards:paid_orb", 1, std::nullopt);
    CHECK(freeUid.valid() && paidUid.valid());
    CHECK(host.evaluateTradeQuote(world, hero, trader, freeUid, 0, true) == 19);
    CHECK(host.evaluateTradeQuote(world, hero, trader, paidUid, 50, true) == 0);
    CHECK(!host.stateStore().get("a2_ro_guards", "ro_mut").has_value());

    // HeadlessWorldAdapter::setLevel(0) succeeds when allow_level_zero = true, and checkLevelUp upgrades 0 -> 1
    CHECK(world.setLevel(hero, 0, 0, 0));
    CHECK(world.levelOf(hero) == 0);
    if(auto* a = world.findActor(hero)) {
      a->xp = 500;
      a->lp = 0;
      }
    host.checkLevelUp(world, hero);
    CHECK(world.levelOf(hero) == 1);
    if(const auto* a = world.findActor(hero))
      CHECK(a->lp == 14);
  }

  std::cout << "PASS: Part A.2 <= 250 us timeout, read-only safety & zero-overhead FastFlags\n";
  }

// Part A.3: Standalone GameSession verifying DamageValue hasHit, spell Bullet, trade, inventory transfer, guilds, progression
void testPartA3StandaloneSessionContracts(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path gameDir = tmpRoot / "a3_standalone_game";
  fs::remove_all(gameDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", gameDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const auto meadowMesh = buildMeadowMesh();
  const auto manifest   = writeWorldChunks(meadowMesh, WorldChunkSource{"MEADOW.ZEN", 0, 0},
                                           gameDir / "content" / "worlds" / "meadow", 6400);
  CHECK(!manifest.chunks.empty());
  {
    const fs::path wjsonPath = gameDir / "content" / "worlds" / "meadow" / "world.json";
    std::ifstream wIn(wjsonPath, std::ios::binary);
    std::string wJson{std::istreambuf_iterator<char>(wIn), std::istreambuf_iterator<char>()};
    const size_t closePos = wJson.rfind('}');
    CHECK(closePos != std::string::npos);
    if(closePos != std::string::npos) {
      wJson.insert(closePos,
                   R"(,"waypoints":[{"name":"START","pos":[0,20,0]},{"name":"TARGET","pos":[200,20,0]}])");
      writeTextFile(wjsonPath, wJson);
      }
  }

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "m5b_game",
    "version": "1.0.0",
    "kind": "game",
    "title": "M5b Standalone Contract",
    "sdk_api": "^4.0",
    "game": {
      "title": "M5b Standalone Contract",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "PC_HERO"
    },
    "data": [
      "data/worlds.json",
      "data/rules.json",
      "data/factions.json",
      "data/npcs.json",
      "data/spells.json",
      "data/items.json"
    ],
    "scripts": ["main.luau"]
  })JSON");

  writeTextFile(gameDir / "data" / "worlds.json", R"JSON({
    "worlds": [{
      "id": "m5b_game:meadow",
      "world_file": "meadow.zen",
      "content_dir": "worlds/meadow",
      "start_waypoint": "START",
      "waypoints": [
        { "name": "START", "pos": [0, 20, 0] },
        { "name": "TARGET", "pos": [200, 20, 0] }
      ]
    }]
  })JSON");

  writeTextFile(gameDir / "data" / "rules.json", R"JSON({
    "rules": {
      "id": "m5b_game:rules",
      "combat_formula": {
        "mode": "gothic2",
        "min_damage": 6,
        "ranged_chance_min_dist": 1500.0,
        "ranged_chance_max_dist": 10000.0
      },
      "progression": {
        "mode": "gothic2",
        "allow_level_zero": true,
        "xp_per_level_step": 500,
        "lp_per_level": 10,
        "hp_per_level": 12,
        "attr_learn_brackets": {
          "str": [
            { "up_to": 30, "lp_cost": 1 },
            { "up_to": 60, "lp_cost": 2 },
            { "up_to": 90, "lp_cost": 3 },
            { "up_to": null, "lp_cost": 4 }
          ]
        },
        "fixed_talent_costs": {
          "sneak": [5]
        }
      },
      "trade": {
        "buy_multiplier": 2.0,
        "sell_multiplier": 0.5,
        "currency_item": "GOLD"
      },
      "transfer": { "default_lockpick_item": "m5b_game:pick" }
    }
  })JSON");

  writeTextFile(gameDir / "data" / "factions.json", R"JSON({
    "factions": [
      { "id": "m5b_game:pal", "name": "Paladins" },
      { "id": "m5b_game:orc", "name": "Orcs" }
    ],
    "guild_config": {
      "guild_count": 4,
      "table_size": 4,
      "none_guild": 0,
      "human_separator": 3,
      "orc_separator": 3,
      "default_attitude": "hostile"
    },
    "guilds": [
      { "id": 0, "symbol": "GIL_NONE", "traits": ["human"] },
      { "id": 1, "symbol": "GIL_PAL",  "faction": "m5b_game:pal", "traits": ["human"],
        "values": { "falldown_height": 350, "falldown_damage": 20 } },
      { "id": 2, "symbol": "GIL_MIL",  "faction": "m5b_game:pal", "traits": ["human"],
        "values": { "falldown_height": 600, "falldown_damage": 10 } },
      { "id": 3, "symbol": "GIL_ORC",  "faction": "m5b_game:orc", "traits": ["orc"],
        "values": { "falldown_height": 600, "falldown_damage": 10 } }
    ],
    "attitudes": [
      { "from": 1, "to": 1, "attitude": "friendly" },
      { "from": 1, "to": 2, "attitude": "friendly" },
      { "from": 2, "to": 1, "attitude": "friendly" },
      { "from": 1, "to": 3, "attitude": "hostile" }
    ]
  })JSON");

  writeTextFile(gameDir / "data" / "npcs.json", R"JSON({
    "npcs": [
      {
        "id": "m5b_game:target_npc",
        "name": "Target Dummy",
        "skeleton": "HUMANS.MDS",
        "guild": 3,
        "level": 2,
        "attrs": { "hp": 300, "hp_max": 300, "mana": 0, "mana_max": 0, "str": 10, "dex": 10 }
      },
      {
        "id": "m5b_game:trader_npc",
        "name": "Merchant",
        "skeleton": "HUMANS.MDS",
        "guild": 2,
        "level": 2,
        "attrs": { "hp": 200, "hp_max": 200, "mana": 0, "mana_max": 0, "str": 10, "dex": 10 }
      }
    ]
  })JSON");

  writeTextFile(gameDir / "data" / "spells.json", R"JSON({
    "spells": [{
      "id": "m5b_game:arc_bolt",
      "name": "Arc Bolt",
      "cost_mana": 5,
      "damage": 30,
      "damage_type": "magic",
      "effect_kind": "damage"
    }]
  })JSON");

  writeTextFile(gameDir / "data" / "items.json", R"JSON({
    "items": [
      { "id": "m5b_game:pick",        "name": "Pick",        "category": "misc" },
      { "id": "m5b_game:itmi_gold",   "name": "Token",       "category": "misc" },
      { "id": "m5b_game:gold",        "name": "Crowns",      "category": "misc",   "base_value": 1 },
      { "id": "m5b_game:sword",       "name": "Iron Sword",  "category": "1h",     "base_value": 100, "damage": 20 },
      { "id": "m5b_game:potion",      "name": "Tonic",       "category": "potion", "base_value": 40 },
      { "id": "m5b_game:blocked_orb", "name": "Blocked Orb", "category": "misc",   "base_value": 50, "disabled": true },
      { "id": "m5b_game:rune_arc",    "name": "Arc Rune",    "category": "rune",   "base_value": 200, "spell": 1000 }
    ]
  })JSON");

  writeTextFile(gameDir / "main.luau", R"LUAU(
    hooks.register("combat.formula", function(ctx)
      if ctx.kind == "spell" then
        return { damage = 4000 + ctx.spell_id, critical = false }
      elseif ctx.kind == "melee" then
        return { damage = 42, critical = false }
      end
      return { damage = 9999, critical = true }
    end)

    hooks.register("trade.quote", function(ctx)
      if ctx.item_id == "m5b_game:potion" then
        if ctx.is_buying then
          return ctx.base_price * 3
        end
        return ctx.base_price + 11
      end
      return ctx.base_price
    end)

    hooks.register("level.up", function(ctx)
      return { lp_gained = 25, hp_gained = 33 }
    end)
  )LUAU");

  const std::string gameArg = gameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", nullptr);
  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreArg.c_str());

  const char* argv[] = {
    "gothic-modkit-m5b-contract", "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(), "-nomenu", "-nointro"
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.setupGlobalScripts();

  GameMusic music;
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* player = session->player();
  auto* rules  = dynamic_cast<modkit::ModGameRules*>(session->rules());
  const auto& reg = session->contentRegistry();
  auto& host = session->modHost();
  CHECK(world != nullptr && player != nullptr && rules != nullptr);

  auto idOfItem = [&](std::string_view cid) -> uint32_t {
    const auto opt = reg.runtimeIdOfItem(cid);
    CHECK(opt.has_value());
    return opt ? *opt : 0u;
    };
  auto idOfNpc = [&](std::string_view cid) -> size_t {
    const auto opt = reg.runtimeIdOfNpc(cid);
    CHECK(opt.has_value());
    return opt ? size_t(*opt) : 0u;
    };

  Npc* target = world->addNpc(idOfNpc("m5b_game:target_npc"), "TARGET");
  Npc* trader = world->addNpc(idOfNpc("m5b_game:trader_npc"), "TARGET");
  CHECK(target != nullptr && trader != nullptr);
  player->mutableHandle().guild = 1; // GIL_PAL
  trader->mutableHandle().guild = 2; // GIL_MIL
  target->mutableHandle().guild = 3; // GIL_ORC

  // 3a. DamageValue hasHit preservation + miss (!hasHit) and invincible (PROT < 0) never deal combat.formula damage
  {
    const DamageValue meleeDv = rules->damageValue(*player, *target, nullptr, false, Damage{}, COLL_DOEVERYTHING, 0);
    CHECK(meleeDv.hasHit);
    CHECK(!meleeDv.critical);
    CHECK(meleeDv.value == 42);

    // Miss (!hasHit): ranged arrow at 2000 cm (> min_dist 1500) with 0 bow hit chance must NOT apply combat.formula damage (9999)
    const uint32_t swordId = idOfItem("m5b_game:sword");
    Item* dummyIt = player->addItem(swordId, 1u);
    CHECK(dummyIt != nullptr);
    const Tempest::Vec3 savedPlayerPos = player->position();
    player->setPosition(target->position() + Tempest::Vec3{2000.f, 0.f, 0.f});
    Bullet& missArrow = world->shootArrow(*dummyIt, target->position() + Tempest::Vec3{2000.f, 0.f, 0.f},
                                          Tempest::Vec3{-1.f, 0.f, 0.f}, 100.f);
    missArrow.setHitChance(0.f);
    CHECK(!missArrow.isSpell());
    const DamageValue missDv = rules->damageValue(*player, *target, &missArrow, false, Damage{}, COLL_DOEVERYTHING, -1);
    CHECK(!missDv.hasHit);
    CHECK(missDv.value == 0);
    const int32_t hpBeforeMiss = target->attribute(ATR_HITPOINTS);
    target->takeDamage(*player, &missArrow, true);
    CHECK(target->attribute(ATR_HITPOINTS) == hpBeforeMiss);
    player->setPosition(savedPlayerPos);
    player->delItem(swordId, 1u);

    // Invincible (PROT < 0): damageValue sets invincible = true, value = 0, and Npc::takeDamage leaves HP unchanged
    int32_t savedProt[PROT_MAX]{};
    for(size_t i = 0; i < PROT_MAX; ++i) {
      savedProt[i] = target->protection(Protection(i));
      target->changeProtection(Protection(i), -1);
      }
    const DamageValue invDv = rules->damageValue(*player, *target, nullptr, false, Damage{}, COLL_DOEVERYTHING, 0);
    CHECK(invDv.invincible);
    CHECK(invDv.value == 0);
    const int32_t hpBeforeInv = target->attribute(ATR_HITPOINTS);
    target->takeDamage(*player, nullptr, true);
    CHECK(target->attribute(ATR_HITPOINTS) == hpBeforeInv);
    for(size_t i = 0; i < PROT_MAX; ++i)
      target->changeProtection(Protection(i), savedProt[i]);
  }

  // 3b. Spell Bullet::isSpell() passes kind == "spell" + spell_id (NOT "ranged")
  {
    const auto* arcDef = reg.findSpell("m5b_game:arc_bolt");
    CHECK(arcDef != nullptr);
    const uint32_t runeId = idOfItem("m5b_game:rune_arc");
    Item* rune = player->addItem(runeId, 1u);
    CHECK(rune != nullptr);
    CHECK(rune->isSpellOrRune());
    CHECK(rune->spellId() == (arcDef ? arcDef->runtimeId : 1000));

    Bullet& b = world->shootSpell(*rune, *player, target);
    Damage bDmg{};
    bDmg[PROT_MAGIC] = 30;
    b.setDamage(bDmg);
    CHECK(b.isSpell());
    CHECK(b.spellId() == rune->spellId());

    const DamageValue spellDv = rules->damageValue(*player, *target, &b, false, Damage{}, COLL_DOEVERYTHING, -1);
    CHECK(spellDv.hasHit);
    CHECK(!spellDv.critical);
    CHECK(spellDv.value == 4000 + b.spellId());
  }

  // 3c. Trade buy_multiplier scaling Item::buyCost() / Npc::buyItemByUid / Npc::buyItem + trade.quote hook
  {
    const uint32_t swordId  = idOfItem("m5b_game:sword");
    const uint32_t potionId = idOfItem("m5b_game:potion");
    const uint32_t goldId   = idOfItem("m5b_game:gold");

    Item* traderSword  = trader->addItem(swordId, 2u);
    Item* traderPotion = trader->addItem(potionId, 2u);
    CHECK(traderSword != nullptr && traderPotion != nullptr);
    // buy_multiplier = 2.0, sell_multiplier = 0.5 on base_value 100 & 40
    CHECK(traderSword->buyCost() == 200);
    CHECK(traderSword->sellCost() == 50);
    CHECK(traderPotion->buyCost() == 80);
    CHECK(traderPotion->sellCost() == 20);

    player->addItem(goldId, 2000u);
    const size_t g0 = player->itemCount(goldId);

    // Unhooked-by-lua item (sword): trade.quote returns base_price (= 200 via buy_multiplier = 2.0)
    player->buyItem(swordId, *trader, 1u);
    CHECK(player->itemCount(swordId) == 1u);
    CHECK(player->itemCount(goldId) == g0 - 200u);

    // Hooked item (potion): buy price = 80 * 3 = 240 via buyItemByUid
    const modkit::ItemUid pUid = traderPotion->uid();
    player->buyItemByUid(pUid, *trader, 1u);
    CHECK(player->itemCount(potionId) == 1u);
    CHECK(player->itemCount(goldId) == g0 - 200u - 240u);

    // Sell back hooked item via sellItemByUid: sell_base = 20, hook returns 20 + 11 = 31
    Item* playerPotion = player->getItem(potionId);
    CHECK(playerPotion != nullptr);
    const size_t gBeforeSell = player->itemCount(goldId);
    player->sellItemByUid(playerPotion->uid(), *trader, 1u);
    CHECK(player->itemCount(potionId) == 0u);
    CHECK(player->itemCount(goldId) == gBeforeSell + 31u);

    // Npc::sellItem with stack count 2 credits price * moved (50 * 2 = 100)
    player->addItem(swordId, 1u);
    CHECK(player->itemCount(swordId) == 2u);
    const size_t gBeforeStackSell = player->itemCount(goldId);
    player->sellItem(swordId, *trader, 2u);
    CHECK(player->itemCount(swordId) == 0u);
    CHECK(player->itemCount(goldId) == gBeforeStackSell + 100u);
  }

  // 3d. RpgInventoryTransfer::run transfers stacks and respects disabled items without Daedalus
  {
    const uint32_t potionId  = idOfItem("m5b_game:potion");
    const uint32_t blockedId = idOfItem("m5b_game:blocked_orb");
    trader->addItem(potionId, 5u);
    trader->addItem(blockedId, 2u);
    const size_t pPotBefore = player->itemCount(potionId);
    const size_t tPotBefore = trader->itemCount(potionId);

    modkit::TransferNoticeConfig noticeCfg;
    noticeCfg.gold      = idOfItem("m5b_game:gold");
    noticeCfg.itemsTaken = " items taken";
    const auto okRes = modkit::RpgInventoryTransfer::run(
        trader, player, potionId, 3, "", noticeCfg, nullptr, 0u, &reg);
    CHECK(okRes.value == 1);
    CHECK(okRes.itemChanged);
    CHECK(player->itemCount(potionId) == pPotBefore + 3u);
    CHECK(trader->itemCount(potionId) == tPotBefore - 3u);

    const auto blockedRes = modkit::RpgInventoryTransfer::run(
        trader, player, blockedId, 1, "", noticeCfg, nullptr, 0u, &reg);
    CHECK(blockedRes.value == 0);
    CHECK(!blockedRes.itemChanged);
    CHECK(player->itemCount(blockedId) == 0u);
    CHECK(trader->itemCount(blockedId) == 0u);
  }

  // 3e. RpgGuildTable: guildAttitude, personAttitude, isFriendlyFire, damageFall
  {
    const auto& gt = rules->guildTableRef();
    CHECK(gt.guildAttitude(*player, *trader) == ATT_FRIENDLY);
    CHECK(gt.guildAttitude(*player, *target) == ATT_HOSTILE);
    CHECK(gt.personAttitude(*player, *trader) == ATT_FRIENDLY);
    // Player attacks are never blocked by isFriendlyFire; NPC-to-friendly and party-member-to-player ARE blocked
    CHECK(!gt.isFriendlyFire(*player, *trader, 15));
    CHECK(gt.isFriendlyFire(*trader, *player, 15));

    // #2163 item 1: level 0 hero with stock exp_next=500 and modified xp_per_level_step=1000 (empty xpThresholds)
    // requires 1000 XP for level 1 and 3000 XP for level 2
    {
      modkit::RulesDef customProg;
      customProg.progression.xpPerLevelStep = 1000;
      customProg.progression.lpPerLevel     = 10;
      customProg.progression.hpPerLevel     = 12;
      customProg.xpThresholds.clear();

      auto& hh = player->mutableHandle();
      const int32_t savedLvl = hh.level, savedExp = hh.exp, savedNext = hh.exp_next, savedLp = hh.lp;
      const int32_t savedHp  = hh.attribute[ATR_HITPOINTS], savedHpMax = hh.attribute[ATR_HITPOINTSMAX];
      hh.level    = 0;
      hh.exp      = 0;
      hh.exp_next = 500;
      const auto r1 = modkit::RpgProgression::applyLevelUpG2(customProg, *player, 999, {});
      CHECK(!r1.leveledUp && hh.level == 0 && hh.exp_next == 1000);
      const auto r2 = modkit::RpgProgression::applyLevelUpG2(customProg, *player, 1, {});
      CHECK(r2.leveledUp && hh.level == 1 && hh.exp == 1000 && hh.exp_next == 3000);
      const auto r3 = modkit::RpgProgression::applyLevelUpG2(customProg, *player, 1999, {});
      CHECK(!r3.leveledUp && hh.level == 1);
      const auto r4 = modkit::RpgProgression::applyLevelUpG2(customProg, *player, 1, {});
      CHECK(r4.leveledUp && hh.level == 2 && hh.exp == 3000);
      hh.level = savedLvl; hh.exp = savedExp; hh.exp_next = savedNext; hh.lp = savedLp;
      hh.attribute[ATR_HITPOINTS] = savedHp; hh.attribute[ATR_HITPOINTSMAX] = savedHpMax;
    }
    CHECK(!gt.isFriendlyFire(*target, *player, 15));
    target->setAivar(15, 1); // AIV_PARTYMEMBER -> blocks friendly fire toward player even across hostile guilds
    CHECK(gt.isFriendlyFire(*target, *player, 15));
    target->setAivar(15, 0);

    // GIL_PAL has falldown_height = 350, falldown_damage = 20 (speed is cm/ms -> 1.0 cm/ms ~= 510 cm fall)
    const DamageValue fallPal = rules->damageFall(*player, 1.0f); // ~510 cm > 350 cm
    const DamageValue fallMil = rules->damageFall(*trader, 1.0f); // ~510 cm < 600 cm
    CHECK(fallPal.hasHit && fallPal.value > 0);
    CHECK(!fallMil.hasHit && fallMil.value == 0);
  }

  // 3f. Progression: G2 level-0 0 -> 1 at 500 sets exp_next = 1500, LP brackets, level.up override
  {
    // amount <= 0 at level == 0 must be ignored without uint32 wrap-around or overwriting exp_next
    player->mutableHandle().level    = 0;
    player->mutableHandle().exp      = 100;
    player->mutableHandle().exp_next = 777;
    player->mutableHandle().lp       = 0;
    const auto zeroOut = modkit::RpgProgression::applyLevelUpG2(reg.rules(), *player, 0, {});
    const auto negOut  = modkit::RpgProgression::applyLevelUpG2(reg.rules(), *player, -50, {});
    CHECK(!zeroOut.leveledUp && !negOut.leveledUp);
    CHECK(player->handle().exp == 100 && player->handle().exp_next == 777 && player->handle().level == 0);

    // Explicit xp_thresholds must be honored on level 0 -> 1 without being overwritten by default xp_per_level_step
    {
      modkit::RulesDef customRules = reg.rules();
      customRules.xpThresholds = {0, 500, 900, 1400};
      player->mutableHandle().level    = 0;
      player->mutableHandle().exp      = 0;
      player->mutableHandle().exp_next = 500;
      player->mutableHandle().lp       = 0;
      const auto thrOut = modkit::RpgProgression::applyLevelUpG2(customRules, *player, 500, {});
      CHECK(thrOut.leveledUp && player->handle().level == 1 && player->handle().exp_next == 900);
    }

    player->mutableHandle().level    = 0;
    player->mutableHandle().exp      = 0;
    player->mutableHandle().exp_next = 500;
    player->mutableHandle().lp       = 0;
    const int32_t hpMax0 = player->attribute(ATR_HITPOINTSMAX);

    CHECK(modkit::RpgProgression::xpRequiredForLevel(reg.rules(), 1) == 500);
    CHECK(modkit::RpgProgression::xpRequiredForLevel(reg.rules(), 2) == 1500);
    CHECK(modkit::RpgProgression::attributeLearnCost(reg.rules(), "str", 15) == 1);
    CHECK(modkit::RpgProgression::attributeLearnCost(reg.rules(), "str", 45) == 2);
    CHECK(modkit::RpgProgression::attributeLearnCost(reg.rules(), "str", 75) == 3);
    CHECK(modkit::RpgProgression::attributeLearnCost(reg.rules(), "str", 95) == 4);

    modkit::RealWorldAdapter rwa(*world);
    const auto out = modkit::RpgProgression::applyLevelUpG2(
        reg.rules(), *player, 500, [&](const modkit::LevelUpHookInput& in) {
          return host.evaluateLevelUp(rwa, in);
        });
    CHECK(out.leveledUp);
    CHECK(out.oldLevel == 0 && out.newLevel == 1);
    CHECK(player->handle().level == 1);
    CHECK(player->handle().exp == 500);
    CHECK(player->handle().exp_next == 1500);
    CHECK(out.lpGained == 25);
    CHECK(out.hpGained == 33);
    CHECK(player->handle().lp == 25);
    CHECK(player->attribute(ATR_HITPOINTSMAX) == hpMax0 + 33);
  }

  {
    const auto currency = idOfItem("m5b_game:gold");
    const auto pick = idOfItem("m5b_game:pick");
    CHECK(rules->goldItemId() == currency && rules->lockPickId() == pick);
    CHECK(rules->currencyName() == "Crowns");
    std::string report;
    CHECK(session->reloadModData(report));
    CHECK(rules->goldItemId() == currency && rules->lockPickId() == pick);
    CHECK(reg.findItemBySymbolOrId("GOLD") == reg.findItem("m5b_game:gold"));

    const auto path = gameDir / "data" / "rules.json";
    writeTextFile(path, R"({"rules":{"trade":{"currency_item":"missing"}}})");
    std::string preview;
    CHECK(session->previewModReload(preview));
    CHECK(preview.find("[blocks] fix: m5b_game/data/rules.json (changed)") != std::string::npos);
    CHECK(rules->goldItemId() == currency && rules->lockPickId() == pick);
    CHECK(!session->reloadModData(report));
    CHECK(preview.find("Loader: " + report) != std::string::npos);
    CHECK(report.find("trade.currency_item") != std::string::npos && report.find("missing") != std::string::npos);
    CHECK(rules->goldItemId() == currency && rules->lockPickId() == pick);

    writeTextFile(path, R"({"rules":{"id":"m5b_game:rules"}})");
    CHECK(session->previewModReload(preview) && preview.find("would be accepted") != std::string::npos);
    CHECK(rules->goldItemId() == currency && rules->currencyName() == "Crowns");
    CHECK(session->reloadModData(report));
    CHECK(rules->goldItemId() == size_t(-1) && rules->lockPickId() == 0);
    CHECK(rules->currencyName().empty());
    const auto count = player->itemCount(currency);
    CHECK(count > 0);
    player->sellItem(currency, *trader, 1);
    CHECK(player->itemCount(currency) == count);
  }

  // 3g. Codex Round 1 P2: reloadScripts() fires onScriptsReloaded and rewires combat.formula dynamically
  {
    const fs::path reloadModDir = tmpRoot / "a3_reload_mod";
    fs::remove_all(reloadModDir);
    writeTextFile(reloadModDir / "mod.json", R"JSON({
      "id": "a3_reload_mod",
      "kind": "game",
      "version": "1.0.0",
      "sdk_api": "^4.0",
      "game": {
        "title": "Reload Test",
        "entry_world": "meadow.zen",
        "start_waypoint": "START",
        "player_archetype": "PC_HERO"
      },
      "scripts": ["scripts/main.luau"]
    })JSON");
    writeTextFile(reloadModDir / "scripts" / "main.luau", "-- initially no hooks\n");

    modkit::ModHostConfig hcfg;
    std::vector<std::string> rwarns;
    std::string rerr;
    modkit::ContentRegistry sreg;
    modkit::ModHost shost(hcfg);
    CHECK(shost.loadGamePackage(reloadModDir, tmpRoot / "a3_reload_empty_mods", sreg, false, rwarns, rerr));
    CHECK(!shost.hasCombatFormulaHook());
    bool callbackFired = false;
    bool sawHookAfterReload = false;
    shost.setOnScriptsReloaded([&]() {
      callbackFired      = true;
      sawHookAfterReload = shost.hasCombatFormulaHook();
      });
    writeTextFile(reloadModDir / "scripts" / "main.luau", R"LUAU(
      hooks.register("combat.formula", function(ctx)
        return { damage = 77, critical = false }
      end)
    )LUAU");
    std::string report;
    CHECK(shost.reloadScripts(report));
    CHECK(callbackFired);
    CHECK(sawHookAfterReload);
    CHECK(shost.hasCombatFormulaHook());
  }

  std::cout << "PASS: Part A.3 standalone damageValue/spell Bullet/trade/transfer/guilds/progression\n";
  }

// Part B: Live Gothic II base_gothic + 0-C++-edit mod overlay + v59 save/load round-trip
void testPartBLiveGothic2AndSaveRoundTrip(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  fs::path gothicDir = g2Arg;
  fs::path explicitBase;
  if(fs::is_regular_file(g2Arg / "base.json")) {
    explicitBase = g2Arg;
    if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && *envG2 != '\0')
      gothicDir = fs::path(envG2);
    }

  const std::string g2Str   = gothicDir.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();

  // Stage temporary user overlay mods
  const fs::path modsRoot     = tmpRoot / "g2_m5b_mods";
  const fs::path dataModDir   = modsRoot / "m5b_data_mod";
  const fs::path hooksModDir  = modsRoot / "m5b_hooks_mod";
  fs::remove_all(modsRoot);

  writeTextFile(dataModDir / "mod.json", R"JSON({
    "id": "m5b_data_mod",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "dependencies": ["base_gothic"],
    "patches": ["patches/rules_and_guilds.json"]
  })JSON");
  writeTextFile(dataModDir / "patches" / "rules_and_guilds.json", R"JSON({
    "patches": [
      { "domain": "rules", "target": "base_gothic:rules", "op": "set", "field": "combat_formula.min_damage",     "value": 17 },
      { "domain": "rules", "target": "base_gothic:rules", "op": "set", "field": "combat_formula.melee_mult_max", "value": 2.25 },
      { "domain": "rules", "target": "base_gothic:rules", "op": "set", "field": "trade.buy_multiplier",          "value": 2.0 },
      { "domain": "rules", "target": "base_gothic:rules", "op": "set", "field": "trade.sell_multiplier",         "value": 0.5 },
      { "domain": "rules", "target": "base_gothic:rules", "op": "set", "field": "progression.lp_per_level",      "value": 12 },
      { "domain": "rules", "target": "base_gothic:rules", "op": "set", "field": "progression.xp_per_victory",    "value": 25 },
      {
        "domain": "rules",
        "target": "base_gothic:rules",
        "op": "set",
        "field": "progression.attr_learn_brackets.str",
        "value": [{ "up_to": 1000, "lp_cost": 3 }]
      },
      { "domain": "rules", "target": "base_gothic:rules", "op": "set", "field": "progression.fixed_talent_costs.sneak", "value": [13] },
      { "domain": "guilds", "target": "attitudes", "op": "set", "field": "GIL_PAL->GIL_ORC",      "value": "friendly" },
      { "domain": "guilds", "target": "attitudes", "op": "set", "field": "GIL_WOLF->GIL_PAL",     "value": "friendly" },
      { "domain": "guilds", "target": "GIL_PAL",   "op": "set", "field": "values.falldown_height", "value": 200 },
      { "domain": "guilds", "target": "GIL_PAL",   "op": "set", "field": "values.falldown_damage", "value": 25 }
    ]
  })JSON");

  writeTextFile(hooksModDir / "mod.json", R"JSON({
    "id": "m5b_hooks_mod",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "dependencies": ["base_gothic", "m5b_data_mod"],
    "scripts": ["main.luau"]
  })JSON");
  writeTextFile(hooksModDir / "main.luau", R"LUAU(
    hooks.register("combat.formula", function(ctx)
      if ctx.attacker_symbol == "PC_HERO" and ctx.victim_symbol == "ORCWARRIOR_ROAM" then
        return { damage = 77, critical = false }
      end
      return nil
    end)

    hooks.register("level.up", function(ctx)
      return { lp_gained = 30, hp_gained = 25 }
    end)

    hooks.register("trade.quote", function(ctx)
      if ctx.item_id == "base_gothic:itfo_cheese" then
        if ctx.is_buying then
          return 123
        end
        return 45
      end
      return ctx.base_price
    end)

    hooks.register("item.use", "base_gothic:itfo_apple", function(ctx)
      world.transaction(function(tx)
        tx:set_state("m5b_apple_used", 1)
      end)
      return false
    end)
  )LUAU");

  // Also stage an isolated mod that clears monster_attitudes to [] via op:"set" (verified in second session)
  const fs::path emptyMaModDir = modsRoot / "m5b_empty_ma_mod";
  writeTextFile(emptyMaModDir / "mod.json", R"JSON({
    "id": "m5b_empty_ma_mod",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "dependencies": ["base_gothic"],
    "patches": ["patches/empty_ma.json"]
  })JSON");
  writeTextFile(emptyMaModDir / "patches" / "empty_ma.json", R"JSON({
    "patches": [
      { "domain": "guilds", "target": "monster_attitudes", "op": "set", "field": "monster_attitudes", "value": [] }
    ]
  })JSON");

  const std::string modsStr = modsRoot.string();
  if(!explicitBase.empty())
    setEnvVar("OPENGOTHIC_BASE", explicitBase.string().c_str());
  else
    setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", "");
  setEnvVar("OPENGOTHIC_MODS_DISABLED", "m5b_empty_ma_mod");
  setEnvVar("OPENGOTHIC_GAME", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", nullptr);
  setEnvVar("OPENGOTHIC_MODS", modsStr.c_str());
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());

  const char* argv[] = {
    "gothic-modkit-m5b-contract",
    "-g", g2Str.c_str(),
    "--mods", modsStr.c_str(),
    "--engine-core", coreStr.c_str(),
    "-nomenu",
    "-nointro"
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  gothic.setupGlobalScripts();

  const fs::path baseRoot = Resources::baseDir();
  CHECK(!baseRoot.empty());
  CHECK(fs::is_regular_file(baseRoot / "data" / "rules.json"));
  CHECK(fs::is_regular_file(baseRoot / "data" / "factions.json"));

  // B.1: Load untouched base_gothic package cleanly and verify stock M5b values
  {
    modkit::ModHostConfig cfg;
    modkit::ContentRegistry baseReg;
    modkit::ModHost baseHost(cfg);
    std::vector<std::string> warnings;
    std::string err;
    CHECK(baseHost.loadGamePackage(baseRoot, {}, baseReg, false, warnings, err));
    CHECK(err.empty());
    for(const auto& st : baseHost.statuses()) {
      CHECK(st.enabled);
      CHECK(st.faultCount == 0u);
      }

    CHECK(baseReg.hasCustomRules());
    CHECK(baseReg.rules().combatFormula.mode == "gothic2");
    CHECK(std::fabs(baseReg.rules().combatFormula.rangedChanceMinDist - 1500.f) < 1e-3f);
    // G2 NotR sets TRADE_VALUE_MULTIPLIER = 0.15 (Classic fallback = 0.30); verify exported rules match
    CHECK(std::fabs(baseReg.rules().tradeMultiplier - baseReg.rules().trade.sellMultiplier) < 1e-6f);
    CHECK(std::fabs(baseReg.rules().trade.sellMultiplier - 0.15f) < 1e-4f ||
          std::fabs(baseReg.rules().trade.sellMultiplier - 0.3f) < 1e-4f);
    CHECK(std::fabs(baseReg.rules().trade.buyMultiplier - 1.0f) < 1e-4f);

    CHECK(baseReg.hasGuildRules());
    modkit::RpgGuildTable stockGt;
    stockGt.rebuild(&baseReg.guildRules());
    CHECK(stockGt.guildCount() == size_t(GIL_MAX)); // 66 guilds
    CHECK(stockGt.guildTraits().has(66, GuildTraits::Orc));
    CHECK(stockGt.guildTraits().has(100, GuildTraits::Orc));
    CHECK(stockGt.getGuildAttitude(GIL_PAL, GIL_MIL) == ATT_FRIENDLY);
    CHECK(stockGt.getGuildAttitude(GIL_PAL, GIL_ORC) == ATT_HOSTILE);
    CHECK(stockGt.guildValues().falldown_height[GIL_PAL] > 200);
    CHECK(stockGt.guildValues().falldown_damage[GIL_PAL] > 0);
    // transfer.notice_keys are cleanly resolved in base_gothic
    const auto& nk = baseReg.rules().transfer.noticeKeys;
    CHECK(nk.contains("gold_given") && !nk.at("gold_given").empty());
    CHECK(nk.contains("gold_taken") && !nk.at("gold_taken").empty());
    CHECK(nk.contains("item_given") && !nk.at("item_given").empty());
    CHECK(nk.contains("item_taken") && !nk.at("item_taken").empty());
    CHECK(nk.contains("items_given") && !nk.at("items_given").empty());
    CHECK(nk.contains("items_taken") && !nk.at("items_taken").empty());
  }

  // B.2: Live GameSession("NEWWORLD.ZEN") with temporary user mod overlay (0 C++ edits)
  GameMusic music;
  auto session = std::make_unique<GameSession>("NEWWORLD.ZEN");
  auto* vm     = dynamic_cast<modkit::ModGameRules*>(session->rules());
  auto* sp     = vm != nullptr ? vm->storyPrograms() : nullptr;
  auto* world  = session->world();
  auto* rules  = session->rules();
  Npc* player  = session->player();
  const auto& reg = session->contentRegistry();
  auto& host      = session->modHost();
  CHECK(vm != nullptr && world != nullptr && rules != nullptr && player != nullptr);

  CHECK(host.activeGameId() == "base_gothic");
  CHECK(reg.runtimeIdOfItem("gothic:itmi_gold") == rules->goldItemId());
  CHECK(reg.runtimeIdOfItem("gothic:itke_lockpick") == rules->lockPickId());
  for(const auto& st : host.statuses()) {
    CHECK(st.enabled);
    CHECK(st.faultCount == 0u);
    }
  CHECK(host.hasCombatFormulaHook());
  CHECK(host.hasLevelUpHook());
  CHECK(host.hasTradeQuoteHook());
  CHECK(std::fabs(rules->tradeBuyMultiplier() - 2.0f) < 1e-4f);
  CHECK(std::fabs(rules->tradeValueMultiplier() - 0.5f) < 1e-4f);

  // Locate / spawn live actors in NEWWORLD
  const auto palIdOpt  = reg.runtimeIdOfNpc("base_gothic:pal_200_hagen");
  const auto milIdOpt  = reg.runtimeIdOfNpc("base_gothic:mil_310_stadtwache");
  const auto orcIdOpt  = reg.runtimeIdOfNpc("base_gothic:orcwarrior_roam");
  const auto wolfIdOpt = reg.runtimeIdOfNpc("base_gothic:wolf");
  const auto bartokOpt = reg.runtimeIdOfNpc("base_gothic:vlk_440_bartok");
  CHECK(palIdOpt && milIdOpt && orcIdOpt && wolfIdOpt && bartokOpt);

  Npc* paladin = palIdOpt ? world->findNpcByInstance(*palIdOpt, 0) : nullptr;
  Npc* militia = milIdOpt ? world->findNpcByInstance(*milIdOpt, 0) : nullptr;
  Npc* orc     = orcIdOpt ? world->addNpc(*orcIdOpt, player->position() + Tempest::Vec3{200.f, 0.f, 0.f}) : nullptr;
  Npc* wolf    = wolfIdOpt ? world->addNpc(*wolfIdOpt, player->position() + Tempest::Vec3{300.f, 0.f, 0.f}) : nullptr;
  Npc* bartok  = bartokOpt ? world->findNpcByInstance(*bartokOpt, 0) : nullptr;
  CHECK(paladin != nullptr && militia != nullptr && orc != nullptr && wolf != nullptr && bartok != nullptr);

  // B.2a. Combat formula Luau override + unhook restore (preserving min_damage = 17 & melee_mult_max = 2.25)
  {
    CHECK(std::fabs(DamageCalculator::meleeMultiplier(*vm, 10000.f, 100.f, 1.0f, 0.0f, 0u) - 2.25f) < 1e-4f);
    CHECK(rules->guildTraits().has(66, GuildTraits::Orc));
    CHECK(reg.rules().transfer.noticeKeys.contains("gold_given") && !reg.rules().transfer.noticeKeys.at("gold_given").empty());
    CHECK(reg.rules().transfer.noticeKeys.contains("items_taken") && !reg.rules().transfer.noticeKeys.at("items_taken").empty());

    player->changeAttribute(ATR_STRENGTH, -player->attribute(ATR_STRENGTH) + 10, false);
    const DamageValue hookedDv = rules->damageValue(*player, *orc, nullptr, false, Damage{}, COLL_DOEVERYTHING, 0);
    CHECK(hookedDv.hasHit);
    CHECK(!hookedDv.critical);
    CHECK(hookedDv.value == 77);

    CHECK(host.setModEnabled("m5b_hooks_mod", false));
    CHECK(!host.hasCombatFormulaHook());
    const DamageValue restoredDv = rules->damageValue(*player, *orc, nullptr, false, Damage{}, COLL_DOEVERYTHING, 0);
    CHECK(restoredDv.hasHit);
    CHECK(restoredDv.value != 77);
    CHECK(restoredDv.value >= 17); // patched combat_formula.min_damage == 17 applies even when unhooked!
    CHECK(host.setModEnabled("m5b_hooks_mod", true));
    CHECK(host.hasCombatFormulaHook());
  }

  // B.2b. XP / level-up: B_GIVEPLAYERXP + givePlayerXp path + level.up hook + lp_per_level patch
  {
    player->mutableHandle().level    = 0;
    player->mutableHandle().exp      = 0;
    player->mutableHandle().exp_next = 500;
    const int32_t lp0    = player->handle().lp;
    const int32_t hpMax0 = player->attribute(ATR_HITPOINTSMAX);

    const auto xpRes = sp->callStoryFunction("B_GIVEPLAYERXP", player, player, {int32_t(500)});
    CHECK(xpRes.ok);
    CHECK(player->handle().level == 1);
    CHECK(player->handle().exp == 500);
    CHECK(player->handle().exp_next == 1500);
    CHECK(player->handle().lp == lp0 + 30);
    CHECK(player->attribute(ATR_HITPOINTSMAX) == hpMax0 + 25);

    // Unhooked level-up verifies patched progression.lp_per_level = 12 directly via B_GIVEPLAYERXP
    CHECK(host.setModEnabled("m5b_hooks_mod", false));
    const int32_t lpBefore12 = player->handle().lp;
    const auto xpRes2 = sp->callStoryFunction("B_GIVEPLAYERXP", player, player, {int32_t(1000)});
    CHECK(xpRes2.ok);
    CHECK(player->handle().level == 2);
    CHECK(player->handle().exp == 1500);
    CHECK(player->handle().exp_next == 3000);
    CHECK(player->handle().lp == lpBefore12 + 12);
    CHECK(host.setModEnabled("m5b_hooks_mod", true));

    // Verify patched progression.xp_per_victory = 25 on defeat/kill via ZS_Dead (live givePlayerXp)
    if(wolfIdOpt.has_value()) {
      Npc* vWolf = world->addNpc(*wolfIdOpt, player->position() + Tempest::Vec3{400.f, 0.f, 0.f});
      CHECK(vWolf != nullptr);
      if(vWolf != nullptr) {
        const int32_t wolfLevel     = std::max<int32_t>(1, vWolf->handle().level);
        const int32_t expBeforeKill = player->handle().exp;
        vWolf->changeAttribute(ATR_HITPOINTS, -vWolf->attribute(ATR_HITPOINTS) + 1, false);
        vWolf->takeDamage(*player, nullptr, true);
        session->tick(50);
        CHECK(vWolf->isDead());
        CHECK(player->handle().exp - expBeforeKill == wolfLevel * 25);
        }
      }
  }

  // B.2c. Learn cost attribute + teach + lessonCaption on Bartok sneak
  {
    const auto costRes = sp->callStoryFunction(
        "B_GETLEARNCOSTATTRIBUTE", paladin, player, {player, int32_t(ATR_STRENGTH)});
    CHECK(costRes.ok && costRes.returned.i == 3); // patched attr_learn_brackets.str lp_cost == 3

    player->mutableHandle().lp = 50;
    const int32_t strBefore = player->attribute(ATR_STRENGTH);
    const auto teachRes = sp->callStoryFunction(
        "B_TEACHATTRIBUTEPOINTS", paladin, player, {paladin, player, int32_t(ATR_STRENGTH), int32_t(2), int32_t(200)});
    CHECK(teachRes.ok && teachRes.returned.i == 1);
    CHECK(player->attribute(ATR_STRENGTH) == strBefore + 2);
    CHECK(player->handle().lp == 50 - 6); // 2 points * 3 LP/pt

    CHECK(sp->setGlobalInt("BARTOK_TEACHPLAYER", 1));
    const auto choices = vm->dialogChoices(player->handlePtr(), bartok->handlePtr(), {}, false);
    bool sawPatchedSneakCost = false;
    for(const auto& ch : choices) {
      if(ch.title.find("13") != std::string::npos) {
        sawPatchedSneakCost = true;
        break;
        }
      }
    CHECK(sawPatchedSneakCost);
  }

  // B.2d. Trade buy_multiplier / sell_multiplier + trade.quote on Npc::buyItemByUid / sellItemByUid / Item::buyCost
  {
    const auto cheeseOpt = reg.runtimeIdOfItem("base_gothic:itfo_cheese");
    const auto swordOpt  = reg.runtimeIdOfItem("base_gothic:itmw_1h_vlk_sword");
    const auto goldOpt   = reg.runtimeIdOfItem("base_gothic:itmi_gold");
    CHECK(cheeseOpt && swordOpt && goldOpt);

    Item* bartokCheese = bartok->addItem(*cheeseOpt, 2u);
    Item* bartokSword  = bartok->addItem(*swordOpt, 1u);
    CHECK(bartokCheese != nullptr && bartokSword != nullptr);
    CHECK(bartokSword->buyCost() == bartokSword->cost() * 2);
    CHECK(bartokSword->sellCost() == std::max<int32_t>(1, bartokSword->cost() / 2));

    player->addItem(*goldOpt, 2000u);
    const size_t gold0 = player->itemCount(*goldOpt);
    player->buyItemByUid(bartokCheese->uid(), *bartok, 1u);
    CHECK(player->itemCount(*goldOpt) == gold0 - 123u); // trade.quote buy price = 123

    Item* playerCheese = player->getItem(*cheeseOpt);
    CHECK(playerCheese != nullptr);
    player->sellItemByUid(playerCheese->uid(), *bartok, 1u);
    CHECK(player->itemCount(*goldOpt) == gold0 - 123u + 45u); // trade.quote sell price = 45
  }

  // B.2e. Guild attitudes (including B_INITMONSTERATTITUDES preservation) + falldown patch
  {
    CHECK(rules->guildAttitude(*paladin, *orc) == ATT_FRIENDLY);
    CHECK(rules->guildAttitude(*wolf, *paladin) == ATT_FRIENDLY); // preserved after B_INITMONSTERATTITUDES!
    CHECK(rules->guildVal().falldown_height[GIL_PAL] == 200);
    CHECK(rules->guildVal().falldown_damage[GIL_PAL] == 25);
    const DamageValue palFall = rules->damageFall(*paladin, 1.05f); // ~562 cm (> patched 200, < stock 675)
    CHECK(palFall.hasHit && palFall.value > 0);
  }

  // B.3: Mutate dynamic gilAttitudes (wld_setguildattitude) + ModState, then save (v59) & reload
  {
    auto storyHost = sp->makeHost(player, player, true);
    std::string invErr;
    const auto invRes = storyHost->invoke(
        "wld_setguildattitude",
        {storygraph::NativeValue::integer(GIL_MIL),
         storygraph::NativeValue::integer(ATT_ANGRY),
         storygraph::NativeValue::integer(GIL_PAL)},
        invErr);
    CHECK(invErr.empty() && invRes.has_value());
    CHECK(rules->guildAttitude(*militia, *paladin) == ATT_ANGRY);

    // Trigger item.use_effect hook on apple to write ModState ("m5b_apple_used" = 1)
    const auto appleOpt = reg.runtimeIdOfItem("base_gothic:itfo_apple");
    CHECK(appleOpt.has_value());
    if(appleOpt.has_value()) {
      Item* appleIt = player->addItem(*appleOpt, 1u);
      CHECK(appleIt != nullptr);
      if(appleIt != nullptr) {
        modkit::RealWorldAdapter rwa(*world);
        host.dispatchItemUse(rwa, player->entityId(), appleIt->uid());
        }
      }
    CHECK(host.stateStore().get("m5b_hooks_mod", "m5b_apple_used") ==
          std::optional<modkit::ItemPropValue>(int64_t(1)));
  }

  const modkit::EntityId palEntId  = paladin->entityId();
  const modkit::EntityId milEntId  = militia->entityId();
  const modkit::EntityId orcEntId  = orc->entityId();
  const modkit::EntityId wolfEntId = wolf->entityId();
  const modkit::EntityId barEntId  = bartok->entityId();

  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter w(saveBytes);
    Serialize fout(w);
    Tempest::Pixmap emptyThumb;
    session->save(fout, "M5b G2 v59 Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  session.reset();
  {
    Tempest::MemReader r(saveBytes);
    Serialize fin(r);
    auto reloaded = std::make_unique<GameSession>(fin);
    auto* rWorld  = reloaded->world();
    auto* rVm     = dynamic_cast<modkit::ModGameRules*>(reloaded->rules());
    auto* rRules  = reloaded->rules();
    Npc* rPlayer  = reloaded->player();
    auto& rHost   = reloaded->modHost();
    CHECK(rWorld != nullptr && rVm != nullptr && rRules != nullptr && rPlayer != nullptr);

    Npc* rPaladin = rWorld->findNpcByEntityId(palEntId);
    Npc* rMilitia = rWorld->findNpcByEntityId(milEntId);
    Npc* rOrc     = rWorld->findNpcByEntityId(orcEntId);
    Npc* rWolf    = rWorld->findNpcByEntityId(wolfEntId);
    Npc* rBartok  = rWorld->findNpcByEntityId(barEntId);
    CHECK(rPaladin != nullptr && rMilitia != nullptr && rOrc != nullptr && rWolf != nullptr && rBartok != nullptr);

    if(rPaladin != nullptr && rMilitia != nullptr && rOrc != nullptr && rWolf != nullptr) {
      // Dynamic gilAttitudes survived save/load
      CHECK(rRules->guildAttitude(*rMilitia, *rPaladin) == ATT_ANGRY);
      // Patched guild attitudes & falldown survived save/load
      CHECK(rRules->guildAttitude(*rPaladin, *rOrc) == ATT_FRIENDLY);
      CHECK(rRules->guildAttitude(*rWolf, *rPaladin) == ATT_FRIENDLY);
      CHECK(rRules->guildVal().falldown_height[GIL_PAL] == 200);
      CHECK(rRules->damageFall(*rPaladin, 1.05f).value > 0);
      // Patched combat hook parity after reload
      const DamageValue rCombat = rRules->damageValue(*rPlayer, *rOrc, nullptr, false, Damage{}, COLL_DOEVERYTHING, 0);
      CHECK(rCombat.hasHit && !rCombat.critical && rCombat.value == 77);
      }

    // Patched lessonCaption dialog text survived save/load
    if(rBartok != nullptr) {
      const auto rChoices = rVm->dialogChoices(rPlayer->handlePtr(), rBartok->handlePtr(), {}, false);
      bool sawPatchedSneakAfterLoad = false;
      for(const auto& ch : rChoices) {
        if(ch.title.find("13") != std::string::npos) {
          sawPatchedSneakAfterLoad = true;
          break;
          }
        }
      CHECK(sawPatchedSneakAfterLoad);
      }

    // ModState + patched rules parity survived save/load
    CHECK(rHost.stateStore().get("m5b_hooks_mod", "m5b_apple_used") ==
          std::optional<modkit::ItemPropValue>(int64_t(1)));
    CHECK(std::fabs(rRules->tradeBuyMultiplier() - 2.0f) < 1e-4f);
    CHECK(std::fabs(rRules->tradeValueMultiplier() - 0.5f) < 1e-4f);
    CHECK(rHost.hasCombatFormulaHook() && rHost.hasLevelUpHook() && rHost.hasTradeQuoteHook());
  }

  // B.3b: monster_attitudes op:"set" clearing to [] skips stock NpcWorldData::loadAttitudes fallback
  {
    setEnvVar("OPENGOTHIC_MODS_DISABLED", "m5b_data_mod,m5b_hooks_mod");
    auto emptyMaSession = std::make_unique<GameSession>("NEWWORLD.ZEN");
    auto* eWorld = emptyMaSession->world();
    auto* eRules = emptyMaSession->rules();
    const auto& eReg = emptyMaSession->contentRegistry();
    CHECK(eWorld != nullptr && eRules != nullptr);
    CHECK(eReg.guildRules().monsterAttitudes.empty());
    const auto sheepOpt = eReg.runtimeIdOfNpc("base_gothic:sheep");
    const auto palOpt2  = eReg.runtimeIdOfNpc("base_gothic:pal_200_hagen");
    CHECK(sheepOpt && palOpt2);
    if(sheepOpt && palOpt2) {
      Npc* pal2   = eWorld->findNpcByInstance(*palOpt2, 0);
      Npc* sheep2 = emptyMaSession->player() != nullptr
                        ? eWorld->addNpc(*sheepOpt, emptyMaSession->player()->position() + Tempest::Vec3{200.f, 0.f, 0.f})
                        : nullptr;
      CHECK(pal2 != nullptr && sheep2 != nullptr);
      if(pal2 != nullptr && sheep2 != nullptr)
        CHECK(eRules->guildAttitude(*pal2, *sheep2) != ATT_FRIENDLY);
      }
  }

  // B.3c: Codex Round 1 & 2 P2 — data/factions.json guild traits and data/rules.json trade/progression/crime
  //       activate in a live G2 session without any guild/rules patches
  {
    const fs::path dataTraitsModDir = modsRoot / "m5b_data_traits_mod";
    writeTextFile(dataTraitsModDir / "mod.json", R"JSON({
      "id": "m5b_data_traits_mod",
      "version": "1.0.0",
      "sdk_api": "^4.0",
      "dependencies": ["base_gothic"],
      "data": ["data/factions.json", "data/rules.json"]
    })JSON");
    writeTextFile(dataTraitsModDir / "data" / "factions.json", R"JSON({
      "guilds": [
        { "id": 18, "symbol": "GIL_SHEEP", "traits": ["human"] }
      ]
    })JSON");
    writeTextFile(dataTraitsModDir / "data" / "rules.json", R"JSON({
      "rules": {
        "trade": { "buy_multiplier": 1.75 },
        "progression": { "lp_per_level": 17 },
        "crime": { "witness_exempt_guilds": [] }
      }
    })JSON");

    setEnvVar("OPENGOTHIC_MODS_DISABLED", "m5b_data_mod,m5b_hooks_mod,m5b_empty_ma_mod");
    auto dtSession = std::make_unique<GameSession>("NEWWORLD.ZEN");
    auto* dtRules  = dtSession->rules();
    const auto& dtReg = dtSession->contentRegistry();
    CHECK(dtRules != nullptr);
    bool anyGuildOrRulesPatch = false;
    for(const auto& rec : dtReg.patchHistory()) {
      if(rec.domain == "guilds" || rec.domain == "rules")
        anyGuildOrRulesPatch = true;
      }
    CHECK(!anyGuildOrRulesPatch);
    CHECK(dtReg.rulesProgressionPatched());
    CHECK(dtReg.rules().crime.hasWitnessExemptGuilds && dtReg.rules().crime.witnessExemptGuilds.empty());
    if(dtRules != nullptr) {
      CHECK(dtRules->guildTraits().has(18, GuildTraits::Human));
      CHECK(!dtRules->guildTraits().has(18, GuildTraits::Monster));
      CHECK(std::fabs(dtRules->tradeBuyMultiplier() - 1.75f) < 1e-4f);
      }
  }

  std::cout << "PASS: Part B G2 base_gothic M5b + rules/guilds/hooks + v59 save/load round-trip\n";
  }

} // namespace

int main(int argc, char** argv) {
  fs::path g2Path;
  bool g2Only = false;
  for(int i = 1; i + 1 < argc; ++i) {
    if(std::strcmp(argv[i], "--g2") == 0) {
      g2Path = argv[++i];
      } else if(std::strcmp(argv[i], "--g2-only") == 0) {
      g2Path = argv[++i];
      g2Only = true;
      }
    }

  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_modkit_m5b_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot);

  try {
    const fs::path repoRoot(MODKIT_REPO_ROOT);

    if(!g2Only) {
      testPartA1DeclarativeRulesFactionsGuildsAndPatches(tmpRoot);
      testPartA2SyncHooksSafetyAndFastFlags(tmpRoot);
      testPartA3StandaloneSessionContracts(repoRoot, tmpRoot);
      }
    if(!g2Path.empty())
      testPartBLiveGothic2AndSaveRoundTrip(repoRoot, tmpRoot, g2Path);
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(failCount != 0) {
    std::fprintf(stderr, "gothic-modkit-m5b-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE M5B RULES CONTRACT TESTS PASSED\n";
  return 0;
  }
