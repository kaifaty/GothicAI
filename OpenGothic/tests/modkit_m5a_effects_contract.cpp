// Phase M5a declarative items, spells, statuses & multi-script Luau effects contract (`gothic-modkit-m5a-contract`):
//   Part A (always runs, 0 Gothic II files):
//     1. Multi-script mod loading (`"scripts": ["scripts/items.luau", "scripts/spells.luau"]`,
//        default discovery without `main.luau`, shared `lua_State`, path traversal rejection).
//     2. Sync hook <= 0.25 ms timeout rollback (`spell.mana` & `spell.cast` infinite loops) +
//        per-canonical-ID hook indexing (`0` Watchdog / Luau invocations on unhooked declarative IDs).
//     3. Standalone declarative items (`use_effects`, `equip_effects`/`unequip_effects`, `armor_set`,
//        `document`, `hotkey_group` / `playerHotLameHeal`, `map_preset` / `playerHotKeyScreenMap`),
//        declarative spells (`payment_mode`, `is_charge`, `damage_type`, `effect_kind`, `collision` ->
//        exact `CollideMask`, `directRuneManaCost`), status extensions (`vfx`, `sfx`, `ai_state_hint`,
//        `control_flag`, `immune_guilds`), and `StatusEffectSystem` v59 save/load round-trip.
//   Part B (`--g2 <base_m5a_dir>` or `--g2-only <base_m5a_dir>`):
//     1. `base_gothic` loads cleanly with `scripts/items.luau` + `scripts/spells.luau` (`0` errors,
//        `0` quarantine faults, `897` items, `89` spells, `11` statuses with `base_gothic:` IDs).
//     2. User mod overrides stock G2 item effects (`base_gothic:itpo_health_01`, `itpo_health_02`,
//        `itri_str_01`, `itri_dex_01`) via JSON patch + Luau `"item.use_effect"` / `"item.equip"`
//        with 0 C++ edits, verified live on `Npc` + `Inventory`.
//     3. User mod overrides stock G2 spell formula/effect (`base_gothic:spell_firebolt`,
//        `spell_light`, `spell_teleportseaport`, `spell_trfwolf`, `spell_sumwolf`) via JSON patch +
//        Luau `"spell.cast"` / `"spell.execute"` with 0 C++ edits, verified live on `GameRules`.
//     4. `v59` save/load round-trip in G2: active `StatusEffectSystem` status, active `transformSpl`,
//        active `foodPool`, G2 `aiState` (`ZS_MAGICFREEZE`), and `ModState` + `mods/manifest.json`
//        `registry_map` survive save and reload cleanly.

#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"

#include "commandline.h"
#include "gamemusic.h"
#include "game/gamerules.h"
#include "modkit/modgamerules.h"
#include "game/gamesession.h"
#include "game/inventory.h"
#include "game/rpgvocabulary.h"
#include "game/serialize.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modgamerules.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/rpg_effects.h"
#include "modkit/worldadapter.h"
#include "physics/dynamicworld.h"
#include "physics/collisionworld.h"
#include "resources.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/aiqueue.h"
#include "modkit/rpg_combat_fsm.h"
#include "modkit/rpg_perceptions.h"
#include "game/herodeed.h"
#include "world/statuseffects.h"
#include "world/world.h"
#include "worldchunks.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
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

void expect(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

// Compare the bridge snapshot with autonomous perception, without a server or a script VM.
void checkAnimalCrime(Npc& player, Npc& witness, Npc& victim, bool animal, bool exempt, int crime, int reason) {
  const auto deed = HeroDeed::snapshot(player, "murder", &victim);
  CHECK(deed->victimIsMonster);
  CHECK((deed->animal != HeroDeed::AnimalVictim::Other) == animal);
  CHECK((deed->animal == HeroDeed::AnimalVictim::Exempt) == exempt);

  auto& world = player.world();
  modkit::RpgPerceptionRuntime::Callbacks cb;
  cb.rules = &world.contentRegistry().rules();
  int observed = -1;
  cb.startAttack = [&](Npc&, Npc&, int32_t ar, int32_t) { observed = ar; };
  auto& memory = witness.mutableHandle().aivar[cb.rules->aivarSlots.crimeType];
  memory = 0;
  CHECK(modkit::RpgPerceptionRuntime::dispatch(world, witness, &player, &victim, "B_ASSESSMURDER", cb));
  CHECK(memory == crime);
  CHECK(observed == reason);
  }

void setEnvVar(const char* name, const char* value) {
#if defined(_WIN32)
  _putenv_s(name, value ? value : "");
#else
  if(value != nullptr)
    setenv(name, value, 1);
  else
    unsetenv(name);
#endif
  }

void writeTextFile(const fs::path& path, std::string_view text) {
  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + path.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name              = "MEADOW_GRASS";
  grass.group             = asset::MaterialGroup::EARTH;
  grass.color             = asset::Color{76, 118, 62, 255};
  grass.texture           = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

  constexpr int   N    = 32;
  constexpr float Half = 6400.f;
  constexpr float Step = (2.f * Half) / float(N);

  mesh.vertices.reserve(size_t((N + 1) * (N + 1)));
  mesh.features.reserve(size_t((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      const float y = 40.f * std::sin(x * 0.0007f) * std::cos(z * 0.0007f);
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

void consumeOneItemViaUse(GameSession& session, Npc& npc, size_t clsId) {
  const size_t before = npc.itemCount(clsId);
  CHECK(before >= 1u);
  npc.closeWeapon(true);
  npc.setAnim(Npc::Anim::NoAnim);
  npc.setAnim(Npc::Anim::Idle);
  for(int w = 0; w < 40 && npc.bodyStateMasked() != BS_STAND; ++w) {
    session.updateAnimation(50);
    session.tick(50);
    if(npc.bodyStateMasked() != BS_STAND)
      npc.setAnim(Npc::Anim::Idle);
    }
  CHECK(const_cast<Inventory&>(npc.inventory()).use(clsId, npc, Item::NSLOT, true));
  for(int i = 0; i < 160 && npc.itemCount(clsId) == before; ++i) {
    session.updateAnimation(50);
    session.tick(50);
    }
  CHECK(npc.itemCount(clsId) == before - 1u);
  for(int w = 0; w < 40 && npc.bodyStateMasked() != BS_STAND; ++w) {
    session.updateAnimation(50);
    session.tick(50);
    }
  }

void testMultiScriptManifestAndSecurity(const fs::path& tmpRoot) {
  const fs::path modsDir = tmpRoot / "multiscript_mods";
  fs::remove_all(modsDir);

  // 1. Explicit "scripts": ["scripts/items.luau", "scripts/spells.luau"] without main.luau
  const fs::path modA = modsDir / "explicit_scripts";
  writeTextFile(modA / "mod.json", R"JSON({
    "id": "explicit_scripts",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "data": ["data/items.json", "data/spells.json"],
    "scripts": ["scripts/items.luau", "scripts/spells.luau"]
  })JSON");
  writeTextFile(modA / "data" / "items.json", R"JSON({
    "items": [
      { "id": "explicit_scripts:elixir", "name": "Elixir", "category": "potion", "base_value": 10 },
      { "id": "explicit_scripts:sword",  "name": "Sword",  "category": "1h",     "base_value": 50 }
    ]
  })JSON");
  writeTextFile(modA / "data" / "spells.json", R"JSON({
    "spells": [{ "id": "explicit_scripts:flare", "name": "Flare", "cost_mana": 4, "damage": 15 }]
  })JSON");
  writeTextFile(modA / "scripts" / "items.luau", R"LUAU(
    hooks.register("item.use_effect", "explicit_scripts:elixir", function(ctx)
      world.transaction(function(tx)
        tx:set_state("items_loaded", 1)
        tx:modify_attr(ctx.actor, "hp", 25)
      end)
      return true
    end)

    hooks.register("item.use_effect", "explicit_scripts:sword", function(ctx)
      world.transaction(function(tx)
        tx:apply_status(ctx.actor, "explicit_scripts:frost_immune")
      end)
      return true
    end)

    hooks.register("damage.calculate", "explicit_scripts:sword", function(ctx)
      return ctx.base_damage + 17
    end)
  )LUAU");
  writeTextFile(modA / "scripts" / "spells.luau", R"LUAU(
    hooks.register("spell.execute", "explicit_scripts:flare", function(ctx)
      world.transaction(function(tx)
        tx:set_state("spells_loaded", 1)
        tx:modify_attr(ctx.caster, "mana", 3)
      end)
      return true
    end)
  )LUAU");

  // 2. Omitted "scripts" auto-discovers scripts/items.luau + scripts/spells.luau without main.luau
  const fs::path modB = modsDir / "auto_scripts";
  writeTextFile(modB / "mod.json", R"JSON({
    "id": "auto_scripts",
    "version": "1.0.0",
    "sdk_api": "^4.0"
  })JSON");
  writeTextFile(modB / "scripts" / "items.luau", R"LUAU(
    hooks.register("item.equip", "auto_scripts:band", function(ctx)
      world.transaction(function(tx) tx:set_state("auto_eq", 1) end)
      return true
    end)
  )LUAU");
  writeTextFile(modB / "scripts" / "spells.luau", R"LUAU(
    hooks.register("spell.mana", "auto_scripts:spark", function(ctx)
      return { status = 2, mana_cost = 2 }
    end)

    hooks.register("spell.mana", "auto_scripts:spark_str", function(ctx)
      if ctx.release then
        return { status = "cast", mana_cost = 3 }
      end
      return { status = "no_manadec", mana_cost = 0 }
    end)
  )LUAU");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadFromDirectory(modsDir, reg, warnings, err));
  CHECK(err.empty());
  CHECK(host.hasItemUseEffectHook("explicit_scripts:elixir"));
  CHECK(host.hasSpellExecuteHook("explicit_scripts:flare"));
  CHECK(host.hasItemEquipHook("auto_scripts:band"));
  CHECK(host.hasSpellManaHook("auto_scripts:spark"));

  modkit::HeadlessWorldAdapter world(reg);
  const auto actor = world.addActor("PC_HERO", true);
  if(auto* a = world.findActor(actor)) {
    a->attrs["hp_max"]   = 200;
    a->attrs["hp"]       = 50;
    a->attrs["mana_max"] = 100;
    a->attrs["mana"]     = 10;
    }

  modkit::ItemUseHookInput useIn;
  useIn.actor    = actor;
  useIn.itemId   = "explicit_scripts:elixir";
  useIn.isPlayer = true;
  CHECK(host.dispatchItemUseEffect(world, useIn));
  CHECK(world.attribute(actor, "hp") == 75);

  const auto* flareDef = reg.findSpell("explicit_scripts:flare");
  CHECK(flareDef != nullptr);
  modkit::SpellExecuteHookInput execIn;
  execIn.caster           = actor;
  execIn.spellId          = flareDef ? flareDef->runtimeId : 0;
  execIn.spellCanonicalId = "explicit_scripts:flare";
  CHECK(host.dispatchSpellExecute(world, execIn));
  CHECK(world.attribute(actor, "mana") == 13);

  modkit::ItemEquipHookInput eqIn;
  eqIn.actor    = actor;
  eqIn.itemId   = "auto_scripts:band";
  eqIn.equip    = true;
  eqIn.isPlayer = true;
  CHECK(host.dispatchItemEquip(world, eqIn));
  CHECK(host.stateStore().get("auto_scripts", "auto_eq") == std::optional<modkit::ItemPropValue>(int64_t(1)));

  // Regression: spell.mana returning string status = "cast" & ctx.release flag
  CHECK(host.hasSpellManaHook("auto_scripts:spark_str"));
  {
    modkit::SpellManaHookInput manaIn;
    manaIn.caster           = actor;
    manaIn.spellCanonicalId = "auto_scripts:spark_str";
    manaIn.manaCost         = 5;
    manaIn.release          = false;
    const auto holdRes = host.evaluateSpellMana(world, manaIn);
    CHECK(holdRes.handled && holdRes.status == SPL_STATUS_CANINVEST_NO_MANADEC && holdRes.manaCost == 0);

    manaIn.release = true;
    const auto relRes = host.evaluateSpellMana(world, manaIn);
    CHECK(relRes.handled && relRes.status == SPL_SENDCAST && relRes.manaCost == 3);
  }

  // Regression: 3-arg hooks.register("damage.calculate", filter_id, fn)
  CHECK(host.hasDamageHook());
  {
    modkit::DamageHookInput dmgIn;
    dmgIn.attacker   = actor;
    dmgIn.victim     = actor;
    dmgIn.kind       = "melee";
    dmgIn.weaponId   = "explicit_scripts:sword";
    dmgIn.baseDamage = 20;
    const auto hitRes = host.evaluateDamageCalculate(world, dmgIn);
    CHECK(hitRes.modified && hitRes.damage == 37);

    dmgIn.weaponId = "explicit_scripts:dagger";
    const auto skipRes = host.evaluateDamageCalculate(world, dmgIn);
    CHECK(!skipRes.modified && skipRes.damage == 20);
  }

  // Regression: tx:apply_status respecting immune_guilds (31 Skeleton blocked)
  {
    modkit::StatusSpec st;
    st.id           = "explicit_scripts:frost_immune";
    st.durationMs   = 5000u;
    st.immuneGuilds = {31u};
    CHECK(world.registerStatusDef(st));

    const auto skeleton = world.addActor("BDT_SKEL", false);
    if(auto* sa = world.findActor(skeleton))
      sa->guild = 31;
    modkit::ItemUseHookInput skelUse;
    skelUse.actor  = skeleton;
    skelUse.itemId = "explicit_scripts:sword";
    CHECK(host.dispatchItemUseEffect(world, skelUse));
    CHECK(!world.hasStatus(skeleton, "explicit_scripts:frost_immune"));

    if(auto* aa = world.findActor(actor))
      aa->guild = 1;
    modkit::ItemUseHookInput heroUse;
    heroUse.actor  = actor;
    heroUse.itemId = "explicit_scripts:sword";
    CHECK(host.dispatchItemUseEffect(world, heroUse));
    CHECK(world.hasStatus(actor, "explicit_scripts:frost_immune"));
  }

  // Regression: item "flags" patch with ["sword", "mission"] array and "sword" string (non-int paths fall through to parseItemFlagMask)
  {
    modkit::ContentRegistry patchReg;
    std::string pErr;
    std::vector<std::string> pWarn;
    CHECK(patchReg.loadDataJson("flag_mod", R"JSON({
      "items": [
        { "id": "flag_mod:blade", "name": "Blade", "category": "1h", "base_value": 25 }
      ]
    })JSON", pErr));
    CHECK(pErr.empty());
    CHECK(patchReg.applyPatchesJson("flag_mod", R"JSON({
      "patches": [
        { "domain": "items", "target": "flag_mod:blade", "op": "set", "field": "flags", "value": ["sword", "mission"] }
      ]
    })JSON", pWarn, pErr));
    CHECK(pErr.empty());
    const auto* bladeArr = patchReg.findItem("flag_mod:blade");
    CHECK(bladeArr != nullptr && uint32_t(bladeArr->record.flags) == (uint32_t(ITM_SWD) | uint32_t(ITM_MISSION)));

    CHECK(patchReg.applyPatchesJson("flag_mod", R"JSON({
      "patches": [
        { "domain": "items", "target": "flag_mod:blade", "op": "set", "field": "flags", "value": "sword" }
      ]
    })JSON", pWarn, pErr));
    CHECK(pErr.empty());
    const auto* bladeStr = patchReg.findItem("flag_mod:blade");
    CHECK(bladeStr != nullptr && uint32_t(bladeStr->record.flags) == uint32_t(ITM_SWD));
  }

  // 3. Reject path traversal & absolute paths in "scripts"
  for(const char* badPath : {"../escape.luau", "scripts/../../bad.luau", "/tmp/abs.luau"}) {
    modkit::ModManifest badM;
    std::string mErr;
    const std::string json = std::string(R"({"id":"bad_mod","version":"1.0.0","sdk_api":"^4.0","scripts":[")") + badPath + R"("]})";
    CHECK(!modkit::ContentRegistry::parseManifestJson(json, badM, mErr));
    CHECK(!mErr.empty());
    }

  std::cout << "PASS: Part A.1 multi-script mod loading & path traversal rejection\n";
  }

void testSyncHookTimeoutAndPerIdIndexing(const fs::path& repoRoot, const fs::path& tmpRoot) {
  // Verify <= 0.25 ms sync hook timeout aborts infinite loops cleanly without corrupting world,
  // AND per-ID hook indexing triggers 0 hook/Watchdog invocations on unhooked declarative items/spells.
  const fs::path gameDir = tmpRoot / "m5a_timeout_game";
  fs::remove_all(gameDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", gameDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);
  const auto meadowMesh = buildMeadowMesh();
  const auto manifest   = writeWorldChunks(meadowMesh, WorldChunkSource{"MEADOW.ZEN", 0, 0},
                                           gameDir / "content" / "worlds" / "meadow", 6400);
  CHECK(!manifest.chunks.empty());

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "m5a_probe",
    "version": "1.0.0",
    "kind": "game",
    "title": "M5a Timeout & Index Probe",
    "sdk_api": "^4.0",
    "game": {
      "title": "M5a Probe",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "PC_HERO"
    },
    "data": ["data/items.json", "data/spells.json", "data/statuses.json"],
    "scripts": ["scripts/items.luau", "scripts/spells.luau"]
  })JSON");
  writeTextFile(gameDir / "data" / "statuses.json", R"JSON({"statuses":[]})JSON");
  writeTextFile(gameDir / "data" / "items.json", R"JSON({
    "items": [
      {
        "id": "m5a_probe:plain_pot",
        "name": "Plain Potion",
        "category": "potion",
        "base_value": 10,
        "effects": { "use_effects": [{ "type": "restore", "stat": "hp", "amount": 1 }] }
      },
      {
        "id": "m5a_probe:special_item",
        "name": "Special Item",
        "category": "potion",
        "base_value": 20
      }
    ]
  })JSON");
  writeTextFile(gameDir / "data" / "spells.json", R"JSON({
    "spells": [
      {
        "id": "m5a_probe:plain_bolt",
        "name": "Plain Bolt",
        "cost_mana": 2,
        "damage": 15,
        "target_collect_algo": 4,
        "effect_kind": "damage"
      },
      {
        "id": "m5a_probe:hang_spell",
        "name": "Hang Spell",
        "cost_mana": 5,
        "damage": 20,
        "target_collect_algo": 4,
        "effect_kind": "damage",
        "on_cast_hook": "on_hang_cast"
      }
    ]
  })JSON");
  writeTextFile(gameDir / "scripts" / "items.luau", R"LUAU(
    hooks.register("item.use_effect", "m5a_probe:special_item", function(ctx)
      world.transaction(function(tx) tx:set_state("special_item_hits", 1) end)
      return true
    end)
  )LUAU");
  writeTextFile(gameDir / "scripts" / "spells.luau", R"LUAU(
    hooks.register("spell.mana", "m5a_probe:hang_spell", function(ctx)
      while true do end
    end)
    hooks.register("spell.execute", "m5a_probe:hang_spell", function(ctx)
      world.transaction(function(tx) tx:set_state("hang_exec_hits", 1) end)
      return true
    end)
    hooks.register("spell.cast", function(ctx)
      if ctx.spell_item_id == "m5a_probe:hang_spell" or ctx.spell_id == 1001 then
        while true do end
      end
    end)
  )LUAU");

  // Part 2a: Direct headless <= 0.25 ms syncHookBudgetUs timeout rollback check for spell.mana & spell.cast
  {
    modkit::ModHostConfig cfg;
    cfg.syncHookBudgetUs     = 250u;
    cfg.quarantineFaultLimit = 10u;
    modkit::ContentRegistry reg;
    modkit::ModHost host(cfg);
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadGamePackage(gameDir, {}, reg, false, warnings, err));
    CHECK(err.empty());

    // Per-ID indexing checks
    CHECK(!host.hasItemUseEffectHook("m5a_probe:plain_pot"));
    CHECK(host.hasItemUseEffectHook("m5a_probe:special_item"));
    CHECK(!host.hasSpellManaHook("m5a_probe:plain_bolt"));
    CHECK(!host.hasSpellExecuteHook("m5a_probe:plain_bolt"));
    CHECK(host.hasSpellManaHook("m5a_probe:hang_spell"));
    CHECK(host.hasSpellExecuteHook("m5a_probe:hang_spell"));

    modkit::HeadlessWorldAdapter world(reg);
    const auto caster = world.addActor("PC_HERO", true);
    if(auto* a = world.findActor(caster)) {
      a->attrs["hp_max"]   = 200;
      a->attrs["hp"]       = 100;
      a->attrs["mana_max"] = 200;
      a->attrs["mana"]     = 80;
      }

    const auto* hangDef = reg.findSpell("m5a_probe:hang_spell");
    CHECK(hangDef != nullptr);

    modkit::SpellManaHookInput manaIn;
    manaIn.caster           = caster;
    manaIn.spellId          = hangDef ? hangDef->runtimeId : 1001;
    manaIn.spellCanonicalId = "m5a_probe:hang_spell";
    manaIn.manaCost         = 5;
    const auto t0 = std::chrono::steady_clock::now();
    const auto manaRes = host.evaluateSpellMana(world, manaIn);
    const auto manaUs  = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count();
    CHECK(!manaRes.handled);
    CHECK(manaUs < 50000); // aborted cleanly well below normal 2ms/hang
    CHECK(world.attribute(caster, "hp") == 100);
    CHECK(world.attribute(caster, "mana") == 80);

    modkit::SpellCastHookInput castIn;
    castIn.caster      = caster;
    castIn.spellId     = hangDef ? hangDef->runtimeId : 1001;
    castIn.spellItemId = "m5a_probe:hang_spell";
    castIn.manaCost    = 5;
    const auto castRes = host.evaluateSpellCast(world, castIn);
    CHECK(!castRes.cancelled);
    CHECK(castRes.damageScale == 1.f);
    CHECK(castRes.bonusDamage == 0);
    const auto st = host.statuses();
    CHECK(!st.empty() && st[0].faultCount >= 2u && st[0].enabled);
  }

  // Part 2b: Live GameSession: 1000 declarative calls on plain_pot / plain_bolt incur 0 faults & 0 hook hits
  {
    const std::string gameArg = gameDir.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    setEnvVar("OPENGOTHIC_MODS", nullptr);
    setEnvVar("OPENGOTHIC_CONTENT", nullptr);
    const char* argv[] = {
      "gothic-modkit-m5a-contract", "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(), "-nomenu", "-nointro"
    };
    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    Resources res;
    Gothic gothic;
    gothic.setupGlobalScripts();

    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* player = session->player();
    auto* rules  = session->rules();
    const auto& reg  = session->contentRegistry();
    const auto& host = session->modHost();
    CHECK(player != nullptr && rules != nullptr);

    const auto plainPotOpt = reg.runtimeIdOfItem("m5a_probe:plain_pot");
    const auto* plainBolt  = reg.findSpell("m5a_probe:plain_bolt");
    CHECK(plainPotOpt.has_value() && plainBolt != nullptr);

    Item* potItem = player->addItem(*plainPotOpt, 1u);
    CHECK(potItem != nullptr);
    player->changeAttribute(ATR_HITPOINTSMAX, 2000, false);
    player->changeAttribute(ATR_HITPOINTS, -1500, false);
    const auto* arch = reg.findItem("m5a_probe:plain_pot");
    CHECK(arch != nullptr);

    modkit::ItemEffectRuntime itemRt;
    modkit::SpellRuntime      spellRt;
    modkit::RpgEffectEnv      env;
    env.registry = &reg;
    env.modHost  = &session->modHost();

    const auto benchStart = std::chrono::steady_clock::now();
    for(int i = 0; i < 1000; ++i) {
      CHECK(!host.hasItemUseEffectHook("m5a_probe:plain_pot"));
      CHECK(!host.hasSpellManaHook("m5a_probe:plain_bolt"));
      CHECK(!host.hasSpellExecuteHook("m5a_probe:plain_bolt"));
      itemRt.executeUse(*player, *potItem, *arch, env);
      (void)spellRt.spellDesc(plainBolt->runtimeId, &reg);
      (void)modkit::SpellRuntime::directRuneManaCost(plainBolt->runtimeId, &reg);
      (void)modkit::SpellRuntime::canNpcCollideWithSpell(*player, nullptr, plainBolt->runtimeId, &reg);
      }
    const auto benchMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - benchStart).count();
    CHECK(!host.stateStore().get("m5a_probe", "special_item_hits").has_value());
    CHECK(!host.stateStore().get("m5a_probe", "hang_exec_hits").has_value());
    CHECK(!host.statuses().empty() && host.statuses()[0].faultCount == 0u);
    CHECK(benchMs < 200);
  }

  std::cout << "PASS: Part A.2 <= 0.25 ms sync timeout rollback & per-ID indexing (0 Watchdog wakeups)\n";
  }

void testStandaloneDeclarativeItemsSpellsStatusesAndSave(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path gameDir = tmpRoot / "m5a_standalone_rpg";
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
                   R"(,"waypoints":[{"name":"START","pos":[0,20,0]},{"name":"WP_BLINK","pos":[600,20,400]}])");
      writeTextFile(wjsonPath, wJson);
      }
  }

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "rpg_game",
    "version": "1.0.0",
    "kind": "game",
    "title": "M5a Standalone RPG",
    "sdk_api": "^4.0",
    "game": {
      "title": "M5a Standalone RPG",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "PC_HERO"
    },
    "data": [
      "data/worlds.json",
      "data/npcs.json",
      "data/statuses.json",
      "data/items.json",
      "data/spells.json"
    ],
    "scripts": [
      "scripts/tx_status.luau"
    ]
  })JSON");

  writeTextFile(gameDir / "scripts" / "tx_status.luau", R"LUAU(
    local okOv = status.register({
      id = "rpg_game:script_override_status",
      duration_ms = 25000,
      tags = { "burn" },
      tick_interval_ms = 500,
      modifiers = {
        hp_tick_delta = -7,
      },
    })
    assert(okOv == true, "register script_override_status failed")

    hooks.register("item.use_effect", "rpg_game:tx_frost_orb", function(ctx)
      world.transaction(function(tx)
        tx:apply_status(ctx.actor, "rpg_game:frost_aura")
      end)
      return true
    end)

    hooks.register("item.equip_rejected", "rpg_game:war_ring", function(ctx)
      assert(ctx.is_player and ctx.actor == query.hero_id() and ctx.item_id == "rpg_game:war_ring")
      assert(ctx.reason == "attribute" and ctx.attribute == 3 and ctx.required == 666666)
      state.set("rejections", (state.get("rejections") or 0) + 1)
      return true
    end)

    hooks.register("item.use", function(ctx)
      if ctx.item_id == "rpg_game:use_doc_scroll" then
        local ok, _err = world.transaction(function(tx)
          tx:show_document({
            is_map = false,
            pages = { { lines = { "Opened from item.use" } } },
          })
        end)
        assert(ok == true, "tx:show_document from item.use must succeed")
        return { cancel = true }
      end
      return nil
    end)
  )LUAU");

  writeTextFile(gameDir / "data" / "worlds.json", R"JSON({
    "worlds": [{
      "id": "rpg_game:meadow",
      "world_file": "meadow.zen",
      "content_dir": "worlds/meadow",
      "start_waypoint": "START",
      "waypoints": [
        { "name": "START", "pos": [0, 20, 0] },
        { "name": "WP_BLINK", "pos": [600, 20, 400] }
      ]
    }]
  })JSON");

  writeTextFile(gameDir / "data" / "npcs.json", R"JSON({
    "rules": {
      "crime":{"protected_animals":{"guilds":[38],"exempt_aivar":54,"attack_reason":25,"crime":2}},
      "guild_ecology":{"fire_immune_guilds":[38],"ice_immune_guilds":[39]},
      "combat_spells":[{"guild":38,"grants":["RUNE_DREAD"],"actions":[
        {"spell":"rpg_game:nap","next":9},{"spell":"rpg_game:dread","through_chapter":1}]}]
    },
    "npcs": [{
      "id": "rpg_game:summon_wolf",
      "name": "Spirit Wolf",
      "skeleton": "HUMANS.MDS",
      "guild": 8,
      "level": 3,
      "attrs": { "hp": 120, "hp_max": 120, "mana": 0, "mana_max": 0, "str": 25, "dex": 20 }
    }]
  })JSON");

  writeTextFile(gameDir / "data" / "visualfx.json", R"JSON({
    "format": 1,
    "effects": {
      "SPELLFX_CHARGE BLAST": {},
      "SPELLFX_MEND": {},
      "SPELLFX_CALL WOLF": {},
      "SPELLFX_MORPH WOLF": {},
      "SPELLFX_BLINK": {},
      "SPELLFX_LANTERN": {},
      "SPELLFX_DREAD": {},
      "SPELLFX_CURSE": {}
    }
  })JSON");

  writeTextFile(gameDir / "data" / "statuses.json", R"JSON({
    "statuses": [
      {
        "id": "rpg_game:frost_aura",
        "name": "Frost Aura",
        "stack_policy":"stack","max_stacks":3,
        "tags": 2,
        "duration_ms": 20000,
        "tick_interval_ms": 1000,
        "move_speed_scale": 0.5,
        "hp_tick_delta": -2,
        "vfx": "spellFX_IceCube",
        "sfx": "MFX_ICECUBE_CAST",
        "ai_state_hint": "ZS_MAGICFREEZE",
        "control_flag": "freeze",
        "damage_type": "magic",
        "immune_guilds": [31]
      },
      {
        "id": "rpg_game:burn_tag",
        "name": "Burn Tag",
        "tags": 4,
        "duration_ms": 10000,
        "control_flag": "none",
        "damage_type": "fire"
      },
      {
        "id": "rpg_game:script_override_status",
        "name": "Script Override Status",
        "tags": 1,
        "duration_ms": 10000,
        "vfx": "spellFX_BurnVfx",
        "control_flag": "none",
        "damage_type": "fire"
      },
      {
        "id":"rpg_game:nap","duration_ms":300,"control_flag":"sleep","immune_guilds":[2],
        "stack_policy":"stack","max_stacks":3
      },
      {
        "id":"rpg_game:mini","duration_ms":300,"control_flag":"shrink",
        "stack_policy":"stack","max_stacks":3
      },
      {
        "id": "rpg_game:fear_panic",
        "stack_policy":"stack","max_stacks":3,
        "name": "Fear Panic",
        "tags": 2,
        "duration_ms": 300,
        "control_flag": "flee",
        "damage_type": "magic"
      }
    ]
  })JSON");

  writeTextFile(gameDir / "data" / "items.json", R"JSON({
    "items": [
      {
        "id": "rpg_game:heal_small",
        "name": "Small Potion",
        "category": "potion",
        "base_value": 10,
        "effects": {
          "hotkey_group": "hp",
          "hotkey_priority": 1,
          "use_effects": [{ "type": "restore", "stat": "hp", "amount": 40 }]
        }
      },
      {
        "id": "rpg_game:heal_large",
        "name": "Large Potion",
        "category": "potion",
        "base_value": 30,
        "effects": {
          "hotkey_group": "hp",
          "hotkey_priority": 2,
          "use_effects": [{ "type": "restore", "stat": "hp", "amount": 120 }]
        }
      },
      {
        "id": "rpg_game:panacea",
        "name": "Panacea",
        "category": "potion",
        "base_value": 100,
        "effects": {
          "use_effects": [
            { "type": "full_restore", "stat": "hp" },
            { "type": "full_restore", "stat": "mana" }
          ]
        }
      },
      {
        "id": "rpg_game:life_elixir",
        "name": "Elixir of Life",
        "category": "potion",
        "base_value": 200,
        "effects": {
          "use_effects": [{ "type": "permanent_attr", "stat": "hp_max", "amount": 25, "refill_stat": "hp" }]
        }
      },
      {
        "id": "rpg_game:frost_vial",
        "name": "Frost Vial",
        "category": "potion",
        "base_value": 15,
        "effects": {
          "use_effects": [
            { "type": "apply_status", "status_id": "rpg_game:frost_aura" },
            { "type": "apply_status", "status_id": "rpg_game:burn_tag" }
          ]
        }
      },
      {
        "id": "rpg_game:antidote",
        "name": "Antidote",
        "category": "potion",
        "base_value": 15,
        "effects": {
          "use_effects": [
            { "type": "remove_status", "status_id": "rpg_game:frost_aura" },
            { "type": "dispel_tag", "tag": "fire" }
          ]
        }
      },
      {
        "id": "rpg_game:war_ring",
        "name": "Warrior Ring",
        "category": "ring",
        "base_value": 100,
        "effects": {
          "equip_effects": [
            { "type": "stat_delta", "stat": "str", "amount": 8 },
            { "type": "protection_delta", "stat": "edge", "amount": 5 },
            { "type": "talent_delta", "stat": "1h", "amount": 10 }
          ],
          "unequip_effects": [
            { "type": "stat_delta", "stat": "str", "amount": -8 },
            { "type": "protection_delta", "stat": "edge", "amount": -5 },
            { "type": "talent_delta", "stat": "1h", "amount": -10 }
          ]
        }
      },
      {
        "id": "rpg_game:guard_armor",
        "name": "Guard Armor",
        "category": "armor",
        "base_value": 250,
        "effects": {
          "armor_set": {
            "role": "armor",
            "set_id": "guard_set",
            "armor_flag": "GUARD_ARM_EQ",
            "belt_flag": "GUARD_BELT_EQ",
            "bonus_effects": [{ "type": "protection_delta", "stat": "edge", "amount": 12 }]
          }
        }
      },
      {
        "id": "rpg_game:guard_belt",
        "name": "Guard Belt",
        "category": "belt",
        "base_value": 90,
        "effects": {
          "armor_set": {
            "role": "belt",
            "set_id": "guard_set",
            "armor_flag": "GUARD_ARM_EQ",
            "belt_flag": "GUARD_BELT_EQ",
            "base_effects": [{ "type": "protection_delta", "stat": "blunt", "amount": 4 }],
            "bonus_effects": [{ "type": "protection_delta", "stat": "edge", "amount": 12 }]
          }
        }
      },
      {
        "id": "rpg_game:asym_belt",
        "name": "Asymmetric Belt",
        "category": "belt",
        "base_value": 120,
        "effects": {
          "armor_set": {
            "role": "belt",
            "set_id": "guard_set",
            "armor_flag": "GUARD_ARM_EQ",
            "belt_flag": "ASYM_BELT_EQ",
            "equip_bonus": 10,
            "unequip_bonus": 5,
            "bonus_effects": [
              { "type": "protection_delta", "stat": "edge",  "amount": 10 },
              { "type": "protection_delta", "stat": "blunt", "amount": 10 },
              { "type": "protection_delta", "stat": "point", "amount": 10 },
              { "type": "protection_delta", "stat": "magic", "amount": 10 },
              { "type": "protection_delta", "stat": "fire",  "amount": 10 }
            ]
          }
        }
      },
      {
        "id": "rpg_game:lore_book",
        "name": "Lore Book",
        "category": "doc",
        "base_value": 50,
        "effects": {
          "document": {
            "is_map": false,
            "calls": [
              { "function": "DOC_SETFONT", "args": [0, "FONT_OLD_10_WHITE.TGA"] },
              { "function": "DOC_PRINTLINE", "args": [0, "Meadow Lore"] }
            ]
          }
        }
      },
      {
        "id": "rpg_game:meadow_map",
        "name": "Meadow Map",
        "category": "doc",
        "base_value": 50,
        "effects": {
          "map_preset": { "level_name": "MAP_MEADOW.TGA", "world_id": "MEADOW.ZEN", "player_var": "PLAYERMAPINSTANCE" },
          "document": {
            "is_map": true,
            "calls": [
              { "function": "DOC_SETLEVEL", "args": ["MAP_MEADOW.TGA"] },
              { "function": "DOC_SETLEVELCOORDS", "args": [0, -6400, 6400, 6400, -6400] }
            ]
          }
        }
      },
      { "id": "rpg_game:rune_charge",    "name": "Rune Charge",    "category": "rune", "base_value": 50, "spell": 1001 },
      { "id": "rpg_game:rune_mend",      "name": "Rune Mend",      "category": "rune", "base_value": 50, "spell": 1002 },
      { "id": "rpg_game:rune_call_wolf", "name": "Rune Call Wolf", "category": "rune", "base_value": 50, "spell": 1003 },
      { "id": "rpg_game:rune_morph",     "name": "Rune Morph",     "category": "rune", "base_value": 50, "spell": 1004 },
      { "id": "rpg_game:rune_blink",     "name": "Rune Blink",     "category": "rune", "base_value": 50, "spell": 1005 },
      { "id": "rpg_game:scroll_blink",   "name": "Scroll Blink",   "category": "rune", "base_value": 20, "spell": 1005, "flags": 2097152 },
      { "id": "rpg_game:rune_lantern",   "name": "Rune Lantern",   "category": "rune", "base_value": 50, "spell": 1006 },
      { "id":"rpg_game:rune_nap","name":"Nap","category":"rune","spell":1010 },
      { "id":"rpg_game:rune_mini","name":"Mini","category":"rune","spell":1011 },
      { "id": "rpg_game:rune_dread",     "name": "Rune Dread",     "category": "rune", "base_value": 50, "spell": 1007 },
      { "id": "rpg_game:rune_curse",     "name": "Rune Curse",     "category": "rune", "base_value": 50, "spell": 1008 },
      { "id": "rpg_game:rune_curse_bolt","name": "Rune Curse Bolt","category": "rune", "base_value": 50, "spell": 1009 },
      { "id": "rpg_game:tx_frost_orb",   "name": "Frost Orb",      "category": "potion", "base_value": 10 },
      { "id": "rpg_game:use_doc_scroll", "name": "Use Doc Scroll", "category": "doc",    "base_value": 15 }
    ]
  })JSON");

  writeTextFile(gameDir / "data" / "spells.json", R"JSON({
    "spells": [
      {
        "id": "rpg_game:bolt",
        "name": "Fire Bolt",
        "cost_mana": 12,
        "scroll_mana_cost": 5,
        "damage": 40,
        "damage_type": "fire",
        "spell_type": "bad",
        "target_collect_algo": 4,
        "payment_mode": "scroll_or_rune",
        "effect_kind": "damage",
        "collision": { "mode": "default", "elemental_modifier": "heat" }
      },
      {
        "id": "rpg_game:charge_blast",
        "name": "Charge Blast",
        "cost_mana": 40,
        "mana_per_level": 10,
        "damage": 30,
        "damage_type": ["fire", "magic"],
        "is_charge": true,
        "payment_mode": "charge_step",
        "target_collect_algo": 4,
        "cast_anim": "FB",
        "effect_kind": "damage"
      },
      {
        "id": "rpg_game:mend",
        "name": "Mend",
        "cost_mana": 10,
        "damage": 0,
        "spell_type": "good",
        "target_mode": "self",
        "effect_kind": "heal",
        "heal_amount": 60,
        "cast_anim": "HEA"
      },
      {
        "id": "rpg_game:call_wolf",
        "name": "Call Wolf",
        "cost_mana": 20,
        "effect_kind": "summon",
        "summon": { "hero_npc": "rpg_game:summon_wolf", "npc_npc": "rpg_game:summon_wolf", "count": 1, "radius_cm": 300.0 },
        "cast_anim": "SUM"
      },
      {
        "id": "rpg_game:morph_wolf",
        "name": "Morph Wolf",
        "cost_mana": 10,
        "effect_kind": "transform",
        "transform_npc": "rpg_game:summon_wolf",
        "cast_anim": "TRF"
      },
      {
        "id": "rpg_game:blink",
        "name": "Blink",
        "cost_mana": 10,
        "effect_kind": "teleport",
        "teleport_waypoint": "WP_BLINK",
        "target_mode": "self",
        "apply_status": "rpg_game:frost_aura",
        "cast_anim": "HEA"
      },
      {
        "id": "rpg_game:lantern",
        "name": "Lantern",
        "cost_mana": 5,
        "spell_type": "good",
        "effect_kind": "light",
        "light_preset": "spellFX_Light"
      },
      {
        "id": "rpg_game:dread",
        "name": "Dread",
        "cost_mana": 15,
        "effect_kind": "fear",
        "victim_status": "rpg_game:fear_panic"
      },
      {
        "id": "rpg_game:curse",
        "name": "Curse",
        "cost_mana": 15,
        "effect_kind": "status",
        "victim_status": "rpg_game:frost_aura",
        "collision": { "exclude_guilds": [31], "dont_kill": true }
      },
      {
        "id": "rpg_game:curse_bolt",
        "name": "Curse Bolt",
        "cost_mana": 15,
        "target_collect_algo": 4,
        "effect_kind": "status",
        "victim_status": "rpg_game:frost_aura"
      },
      {
        "id":"rpg_game:nap","cost_mana":7,"effect_kind":"status","pre_cast_mode":"sleep_prepay_state",
        "victim_status":"rpg_game:nap"
      },
      {
        "id":"rpg_game:mini","cost_mana":9,"effect_kind":"shrink","victim_status":"rpg_game:mini"
      }
    ]
  })JSON");

  const std::string gameArg = gameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", nullptr);
  const char* argv[] = {
    "gothic-modkit-m5a-contract", "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(), "-nomenu", "-nointro"
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.setupGlobalScripts();

  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* player = session->player();
  auto* rules  = dynamic_cast<modkit::ModGameRules*>(session->rules());
  const auto& reg = session->contentRegistry();
  CHECK(world != nullptr && player != nullptr && rules != nullptr);

  int docSinkCalls = 0;
  std::string docFirstLine;
  rules->setDocumentSink([&](Npc&, const modkit::DocumentOpenSpec& spec) {
    ++docSinkCalls;
    if(!spec.pages.empty() && !spec.pages[0].lines.empty())
      docFirstLine = spec.pages[0].lines[0];
    return true;
    });
  int mapSinkCalls = 0;
  uint32_t lastMapRt = 0;
  rules->setMapSink([&](Npc&, const modkit::ItemArchetype& arch) {
    ++mapSinkCalls;
    lastMapRt = arch.runtimeId;
    return int32_t(arch.runtimeId);
    });

  auto idOf = [&](std::string_view cid) -> size_t {
    const auto opt = reg.runtimeIdOfItem(cid);
    CHECK(opt.has_value());
    return opt ? size_t(*opt) : 0u;
    };

  // Test use_effects: restore, permanent_attr + refill_stat, full_restore
  player->changeAttribute(ATR_HITPOINTSMAX, 200, false); // hp_max = 300, hp = 100
  player->changeAttribute(ATR_HITPOINTS, -50, false);    // hp = 50 (alive)
  const int32_t hp0 = player->attribute(ATR_HITPOINTS);
  player->addItem(idOf("rpg_game:heal_small"), 1u);
  consumeOneItemViaUse(*session, *player, idOf("rpg_game:heal_small"));
  CHECK(player->attribute(ATR_HITPOINTS) == hp0 + 40);

  const int32_t maxBefore = player->attribute(ATR_HITPOINTSMAX);
  const int32_t hpBeforeElix = player->attribute(ATR_HITPOINTS);
  player->addItem(idOf("rpg_game:life_elixir"), 1u);
  consumeOneItemViaUse(*session, *player, idOf("rpg_game:life_elixir"));
  CHECK(player->attribute(ATR_HITPOINTSMAX) == maxBefore + 25);
  CHECK(player->attribute(ATR_HITPOINTS) == hpBeforeElix + 25);

  player->changeAttribute(ATR_MANA, -30, false);
  player->addItem(idOf("rpg_game:panacea"), 1u);
  consumeOneItemViaUse(*session, *player, idOf("rpg_game:panacea"));
  CHECK(player->attribute(ATR_HITPOINTS) == player->attribute(ATR_HITPOINTSMAX));
  CHECK(player->attribute(ATR_MANA) == player->attribute(ATR_MANAMAX));

  // Test hotkey_group -> playerHotLameHeal picks heal_small when missing <= 40, heal_large when missing > 80
  player->addItem(idOf("rpg_game:heal_small"), 1u);
  player->addItem(idOf("rpg_game:heal_large"), 1u);
  player->changeAttribute(ATR_HITPOINTS, -35, false);
  rules->playerHotLameHeal(*player);
  CHECK(player->itemCount(idOf("rpg_game:heal_small")) == 0u);
  CHECK(player->itemCount(idOf("rpg_game:heal_large")) == 1u);
  player->changeAttribute(ATR_HITPOINTS, -150, false);
  rules->playerHotLameHeal(*player);
  CHECK(player->itemCount(idOf("rpg_game:heal_large")) == 0u);

  // Test document & map_preset
  player->addItem(idOf("rpg_game:lore_book"), 1u);
  player->useItem(idOf("rpg_game:lore_book"), Item::NSLOT, true);
  CHECK(docSinkCalls == 1 && docFirstLine == "Meadow Lore");

  const size_t mapId = idOf("rpg_game:meadow_map");
  player->addItem(mapId, 1u);
  CHECK(rules->playerHotKeyScreenMap(*player) == int(mapId));
  CHECK(mapSinkCalls == 1 && lastMapRt == mapId);

  // Test equip_effects / unequip_effects + armor_set
  const int32_t str0  = player->attribute(ATR_STRENGTH);
  const int32_t edge0 = player->protection(PROT_EDGE);
  const int32_t blunt0 = player->protection(PROT_BLUNT);
  const int32_t h10   = player->hitChance(TALENT_1H);

  const size_t ringId  = idOf("rpg_game:war_ring");
  const size_t armId   = idOf("rpg_game:guard_armor");
  const size_t beltId  = idOf("rpg_game:guard_belt");
  auto* ring = player->addItem(ringId, 1u);
  CHECK(ring != nullptr);
  ring->mutableHandle().cond_atr[0] = ATR_MANAMAX;
  ring->mutableHandle().cond_value[0] = 666666;
  const auto hpBeforeReject = player->attribute(ATR_HITPOINTS);
  player->useItem(ringId);
  CHECK(!ring->isEquipped() && player->attribute(ATR_HITPOINTS) == hpBeforeReject);
  player->addItem(armId, 1u);
  player->addItem(beltId, 1u);
  player->useItem(ringId, Item::NSLOT, true);
  CHECK(ring->isEquipped() && player->attribute(ATR_HITPOINTS) == hpBeforeReject);
  player->unequipItem(ringId);
  ring->mutableHandle().cond_value[0] = 0;
  player->useItem(ringId);
  CHECK(ring->isEquipped() && player->attribute(ATR_HITPOINTS) == hpBeforeReject);
  CHECK(session->modHost().stateStore().get("rpg_game", "rejections") ==
        std::optional<modkit::ItemPropValue>(int64_t(1)));
  CHECK(player->attribute(ATR_STRENGTH) == str0 + 8);
  CHECK(player->protection(PROT_EDGE) == edge0 + 5);
  CHECK(player->hitChance(TALENT_1H) == h10 + 10);
  player->unequipItem(ringId);
  CHECK(player->attribute(ATR_STRENGTH) == str0);
  CHECK(player->protection(PROT_EDGE) == edge0);
  CHECK(player->hitChance(TALENT_1H) == h10);

  // Armor alone gives 0 set bonus; belt alone gives base blunt +4; together they add +12 edge set bonus
  player->useItem(armId, Item::NSLOT, true);
  CHECK(player->protection(PROT_EDGE) == edge0);
  player->useItem(beltId, Item::NSLOT, true);
  CHECK(player->protection(PROT_BLUNT) == blunt0 + 4);
  CHECK(player->protection(PROT_EDGE) == edge0 + 12);
  player->unequipItem(beltId);
  CHECK(player->protection(PROT_BLUNT) == blunt0);
  CHECK(player->protection(PROT_EDGE) == edge0);

  // Asymmetric ITBE_ADDON_MC-style equip_bonus (10) vs unequip_bonus (5): edge/blunt/point revert (-10), magic/fire retain +5 (-5 unequip)
  const size_t asymBeltId = idOf("rpg_game:asym_belt");
  const int32_t point0    = player->protection(PROT_POINT);
  const int32_t magic0    = player->protection(PROT_MAGIC);
  const int32_t fire0     = player->protection(PROT_FIRE);
  player->addItem(asymBeltId, 1u);
  player->useItem(asymBeltId, Item::NSLOT, true);
  CHECK(player->protection(PROT_EDGE)  == edge0  + 10);
  CHECK(player->protection(PROT_BLUNT) == blunt0 + 10);
  CHECK(player->protection(PROT_POINT) == point0 + 10);
  CHECK(player->protection(PROT_MAGIC) == magic0 + 10);
  CHECK(player->protection(PROT_FIRE)  == fire0  + 10);
  player->unequipItem(asymBeltId);
  CHECK(player->protection(PROT_EDGE)  == edge0);
  CHECK(player->protection(PROT_BLUNT) == blunt0);
  CHECK(player->protection(PROT_POINT) == point0);
  CHECK(player->protection(PROT_MAGIC) == magic0 + 5);
  CHECK(player->protection(PROT_FIRE)  == fire0  + 5);
  player->unequipItem(armId);

  // Test declarative spells, CollideMask, directRuneManaCost, StatusEffectSystem extensions + immune_guilds
  const auto* boltDef   = reg.findSpell("rpg_game:bolt");
  const auto* chargeDef = reg.findSpell("rpg_game:charge_blast");
  const auto* mendDef   = reg.findSpell("rpg_game:mend");
  const auto* callDef   = reg.findSpell("rpg_game:call_wolf");
  const auto* morphDef  = reg.findSpell("rpg_game:morph_wolf");
  const auto* blinkDef  = reg.findSpell("rpg_game:blink");
  const auto* dreadDef  = reg.findSpell("rpg_game:dread");
  const auto* curseDef  = reg.findSpell("rpg_game:curse");
  CHECK(boltDef && chargeDef && mendDef && callDef && morphDef && blinkDef && dreadDef && curseDef);

  const auto& boltRec = rules->spellDesc(boltDef->runtimeId);
  CHECK(boltRec.damage_per_level == 40);
  CHECK(boltRec.target_collect_algo == TARGET_COLLECT_FOCUS_FALLBACK_NONE);
  CHECK(rules->directRuneManaCost(boltDef->runtimeId) == 12);
  CHECK(rules->directRuneManaCost(chargeDef->runtimeId) == 0);
  CHECK(rules->directRuneManaCost(mendDef->runtimeId) == 0);
  CHECK((rules->spellDesc(chargeDef->runtimeId).damage_type & ((1 << 3) | (1 << 5))) == ((1 << 3) | (1 << 5)));

  const size_t wolfSym = rules->findSymbolIndex("rpg_game:summon_wolf");
  CHECK(wolfSym != size_t(-1));
  Npc* targetNpc = world->addNpc(wolfSym, Tempest::Vec3{200.f, 20.f, 0.f});
  CHECK(targetNpc != nullptr);
  {
    auto* witness = world->addNpc(wolfSym, player->position());
    CHECK(witness != nullptr);
    witness->mutableHandle().guild = 1;
    targetNpc->mutableHandle().guild = 18;
    checkAnimalCrime(*player, *witness, *targetNpc, false, false, 0, -1);
    targetNpc->mutableHandle().guild = 38;
    checkAnimalCrime(*player, *witness, *targetNpc, true, false, 2, 25);
    targetNpc->mutableHandle().aivar[54] = 1;
    checkAnimalCrime(*player, *witness, *targetNpc, true, true, 0, -1);
    targetNpc->mutableHandle().aivar[54] = 0;
  }
  // Equal guild numbers carry no inherited grants or elemental properties.
  modkit::RpgCombatFsmRuntime::Callbacks combat;
  combat.otherActor = player;
  int result = 0;
  auto attack = [&](int guild) {
    targetNpc->mutableHandle().guild = guild;
    targetNpc->clearAiQueue();
    CHECK(modkit::RpgCombatFsmRuntime::runHumanLifecycleAndCombat(*world, *targetNpc, "ZS_ATTACK_LOOP", result, combat));
    return targetNpc->aiQueueFront();
    };
  const auto* ordinary = attack(11);
  CHECK(ordinary && ordinary->act != AI_DrawSpell && targetNpc->itemCount(idOf("rpg_game:rune_dread")) == 0);
  const auto* cast = attack(38);
  CHECK(cast && cast->act == AI_DrawSpell && cast->i0 == dreadDef->runtimeId);
  CHECK(targetNpc->itemCount(idOf("rpg_game:rune_dread")) == 1);
  auto& state = session->modHost().stateStore();
  const auto chapter = rules->storyChapterValue();
  modkit::RpgStoryRuntime::setChapter(state, 2);
  CHECK(rules->storyChapterValue() == 2);
  const auto* fallback = attack(38);
  CHECK(fallback && fallback->act != AI_DrawSpell);
  modkit::RpgStoryRuntime::setChapter(state, chapter);
  targetNpc->clearAiQueue();
  targetNpc->mutableHandle().guild = 40;
  CHECK((rules->canNpcCollideWithSpell(*targetNpc, player, boltDef->runtimeId) & COLL_APPLYHALVEDAMAGE) == 0);
  targetNpc->mutableHandle().guild = 38;
  CHECK((rules->canNpcCollideWithSpell(*targetNpc, player, boltDef->runtimeId) & COLL_APPLYHALVEDAMAGE) != 0);
  targetNpc->mutableHandle().guild = 39;
  CHECK((rules->canNpcCollideWithSpell(*targetNpc, player, boltDef->runtimeId) & COLL_APPLYDOUBLEDAMAGE) != 0);
  targetNpc->mutableHandle().guild = 31; // Skeleton (excluded by curse, immune to frost_aura)
  CHECK(rules->canNpcCollideWithSpell(*targetNpc, player, curseDef->runtimeId) == COLL_DONOTHING);
  targetNpc->mutableHandle().guild = 8;  // Wolf
  CHECK((rules->canNpcCollideWithSpell(*targetNpc, player, curseDef->runtimeId) & COLL_DONTKILL) != 0);

  // StatusEffectSystem extensions + apply/remove/dispel items
  const StatusDef* frostDef = world->statuses().findDef("rpg_game:frost_aura");
  CHECK(frostDef != nullptr);
  CHECK(frostDef->vfx == "spellFX_IceCube");
  CHECK(frostDef->sfx == "MFX_ICECUBE_CAST");
  CHECK(frostDef->aiStateHint == "ZS_MAGICFREEZE");
  CHECK(frostDef->controlFlagBit == StatusControlFlag::Freeze);
  CHECK(frostDef->immuneGuilds.size() == 1u && frostDef->immuneGuilds[0] == 31u);

  player->addItem(idOf("rpg_game:frost_vial"), 1u);
  consumeOneItemViaUse(*session, *player, idOf("rpg_game:frost_vial"));
  CHECK(world->statuses().hasStatus(player, "rpg_game:frost_aura"));
  CHECK(world->statuses().hasStatus(player, "rpg_game:burn_tag"));
  CHECK((world->statuses().controlFlags(player) & StatusControlFlag::Freeze) != 0u);

  player->addItem(idOf("rpg_game:antidote"), 1u);
  consumeOneItemViaUse(*session, *player, idOf("rpg_game:antidote"));
  CHECK(!world->statuses().hasStatus(player, "rpg_game:frost_aura"));
  CHECK(!world->statuses().hasStatus(player, "rpg_game:burn_tag"));

  // Test all declarative spell kinds (heal, summon, transform, teleport, light, fear, status, charge_step)
  player->changeAttribute(ATR_MANAMAX, 200, false);
  player->changeAttribute(ATR_MANA, 200, false);
  auto prepRune = [&](std::string_view itemId, int32_t spellRt) -> Item* {
    Item* it = player->addItem(idOf(itemId), 1u);
    CHECK(it != nullptr);
    const_cast<Inventory&>(player->inventory()).switchActiveSpell(spellRt, *player);
    CHECK(player->activeWeapon() == it);
    return it;
    };

  // heal
  player->changeAttribute(ATR_HITPOINTS, -80, false);
  const int32_t hpBeforeMend = player->attribute(ATR_HITPOINTS);
  Item* mendIt = prepRune("rpg_game:rune_mend", mendDef->runtimeId);
  CHECK(rules->invokeMana(*player, player, 0) == SPL_SENDCAST);
  rules->invokeSpell(*player, player, *mendIt);
  CHECK(player->attribute(ATR_HITPOINTS) == hpBeforeMend + 60);

  // summon
  Item* callIt = prepRune("rpg_game:rune_call_wolf", callDef->runtimeId);
  CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
  rules->invokeSpell(*player, nullptr, *callIt);
  CHECK(world->findNpcByInstance(wolfSym, 1) != nullptr);

  // transform castAnim + activeSpellInfo
  Item* morphIt = prepRune("rpg_game:rune_morph", morphDef->runtimeId);
  CHECK(rules->spellCastAnim(*player, *morphIt) == "TRF");
  CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
  rules->invokeSpell(*player, nullptr, *morphIt);

  // teleport
  Item* blinkIt = prepRune("rpg_game:rune_blink", blinkDef->runtimeId);
  CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
  const auto paidMana = player->attribute(ATR_MANA);
  CHECK(!world->statuses().hasStatus(player, "rpg_game:frost_aura"));
  rules->invokeSpell(*player, nullptr, *blinkIt);
  CHECK(world->teleporting() && player->bodySuspended());
  CHECK(world->statuses().hasStatus(player, "rpg_game:frost_aura"));
  world->statuses().remove(player, "rpg_game:frost_aura", world->tickCount());
  CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDSTOP);
  {
    modkit::RealWorldAdapter adapter(*world);
    modkit::TxPlan plan("rpg_game");
    const auto count=player->itemCount(idOf("rpg_game:rune_blink"));
    plan.addConsumeItem(player->entityId(),"rpg_game:rune_blink",1);
    plan.addTeleport(player->entityId(),std::nullopt,"START");
    plan.addXp(player->entityId(),1);
    std::vector<modkit::ModEvent> events;
    std::vector<modkit::ItemUid> uids;
    std::string error;
    CHECK(!plan.commit(adapter,reg,session->modHost().stateStore(),events,uids,error));
    CHECK(error.starts_with("teleport:") && events.empty() && uids.empty());
    CHECK(player->itemCount(idOf("rpg_game:rune_blink"))==count);
  }
  session->tick(50);
  CHECK(!world->teleporting() && !player->bodySuspended());
  CHECK(player->attribute(ATR_MANA) == paidMana);
  CHECK(std::hypot(player->position().x - 600.f, player->position().z - 400.f) < 25.f);
  {
    const auto* start=world->findPoint("START",false);
    CHECK(start!=nullptr);
    const auto here=player->position();
    {
      const auto at=start->position();
      auto pose=Tempest::Matrix4x4::mkIdentity();
      pose.translate(at.x,at.y+15.f,at.z);
      auto platform=world->physic()->collision().addCollisionBody(
        new JPH::BoxShape(JPH::Vec3(1,.1f,1)),pose,.5f,DynamicWorld::C_Object,true);
      CHECK(world->physic()->landRay(at+Tempest::Vec3(0,65,0),185.f).n.y==0);
      CHECK(world->canTeleportImmediately(at));
    }
    world->prepareTeleport(*start,0);
    world->cancelTeleport();
    session->tick(50);
    CHECK(!world->teleporting() && !player->bodySuspended());
    CHECK((player->position()-here).length()<10.f);
    const auto before=targetNpc->position();
    const auto scroll=idOf("rpg_game:scroll_blink");
    auto* item=player->addItem(scroll,1);
    CHECK(item && item->isSpell());
    CHECK(world->teleportPlayer(*start,true));
    world->spentTeleportScroll(rules->symbolName(scroll));
    player->delItem(scroll,1);
    targetNpc->setPosition(start->position());
    session->tick(50);
    CHECK(world->teleporting() && player->itemCount(scroll)==0);
    // The target has blocked the destination and now occupies the return point.
    targetNpc->setPosition(here);
    session->tick(50);
    CHECK(!world->teleporting() && std::abs((player->position()-here).length()-100.f)<10.f);
    session->tick(50);
    CHECK(player->itemCount(scroll)==1);
    // The destination is blocked and the departure platform is gone.
    // All five samples at the saved height miss the floor five metres below.
    targetNpc->setPosition(start->position());
    CHECK(player->setPosition(here+Tempest::Vec3(0,500,0)));
    CHECK(world->teleportPlayer(*start));
    session->tick(50);
    CHECK(world->teleporting());
    session->tick(50);
    CHECK(!world->teleporting() && !player->bodySuspended());
    CHECK((player->position()-here).length()<10.f);
    targetNpc->setPosition(before);
  }

  // light
  const auto* lanternDef = reg.findSpell("rpg_game:lantern");
  CHECK(lanternDef != nullptr);
  Item* lanternIt = prepRune("rpg_game:rune_lantern", lanternDef->runtimeId);
  CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
  rules->invokeSpell(*player, nullptr, *lanternIt);

  // Check rejection before payment, one application through both phases, and expiry.
  auto checkControl = [&](const char* id, const char* rune, int guild) {
    const auto* spell = reg.findSpell(id);
    Item* item = prepRune(rune, spell->runtimeId);
    const auto mana = player->attribute(ATR_MANA);
    if(spell->preCastMode == "sleep_prepay_state") {
      targetNpc->mutableHandle().guild = 2;
      CHECK(rules->invokeMana(*player, targetNpc, 0) == SPL_SENDSTOP);
      CHECK(player->attribute(ATR_MANA) == mana && !world->statuses().hasStatus(targetNpc, id));
      }
    targetNpc->mutableHandle().guild = guild;
    const auto flags = targetNpc->handle().flags;
    targetNpc->mutableHandle().flags = NpcFlag::IMMORTAL | NpcFlag::GHOST;
    CHECK(rules->invokeMana(*player, targetNpc, 0) == SPL_SENDSTOP);
    CHECK(player->attribute(ATR_MANA) == mana && !world->statuses().hasStatus(targetNpc, id));
    targetNpc->mutableHandle().flags = flags;
    targetNpc->setPosition(player->position() + Tempest::Vec3(200.f, 0.f, 0.f));
    CHECK(rules->invokeMana(*player, targetNpc, 0) == SPL_SENDCAST);
    rules->invokeSpell(*player, targetNpc, *item);
    CHECK(player->attribute(ATR_MANA) == mana - spell->costMana);
    CHECK(world->statuses().stacks(targetNpc, id) == 1);
    for(int tick = 0; tick < 8; ++tick)
      session->tick(50);
    CHECK(!world->statuses().hasStatus(targetNpc, id));
    };
  checkControl("rpg_game:nap", "rpg_game:rune_nap", 1);
  const auto savedSlot = targetNpc->handle().aivar[42];
  targetNpc->mutableHandle().aivar[42] = 1; // Unrelated to a timed shrink effect.
  checkControl("rpg_game:mini", "rpg_game:rune_mini", 8);
  targetNpc->mutableHandle().aivar[42] = savedSlot;

  // #2151 item 1: declarative fear status (control_flag="flee") makes NPC flee and exit flee on expiration
  targetNpc->mutableHandle().guild = 8;
  CHECK(!targetNpc->isFleeing());
  const auto manaBeforeFear = player->attribute(ATR_MANA);
  Item* dreadIt = prepRune("rpg_game:rune_dread", dreadDef->runtimeId);
  CHECK(rules->invokeMana(*player, player, 0) == SPL_SENDSTOP);
  CHECK(player->attribute(ATR_MANA) == manaBeforeFear && !world->statuses().hasStatus(player, "rpg_game:fear_panic"));
  CHECK(rules->invokeMana(*player, targetNpc, 0) == SPL_SENDCAST);
  rules->invokeSpell(*player, targetNpc, *dreadIt);
  CHECK(player->attribute(ATR_MANA) == manaBeforeFear - dreadDef->costMana);
  CHECK(world->statuses().stacks(targetNpc, "rpg_game:fear_panic") == 1);
  CHECK((world->statuses().controlFlags(targetNpc) & StatusControlFlag::Flee) != 0u);
  session->tick(50);
  CHECK(targetNpc->isFleeing());
  for(int i = 0; i < 8; ++i)
    session->tick(50);
  CHECK(!world->statuses().hasStatus(targetNpc, "rpg_game:fear_panic"));
  CHECK(!targetNpc->isFleeing());
  // Silent flee status (empty vfx/sfx) still assigns flee target from its non-player source NPC
  {
    StatusDef silentFlee;
    silentFlee.id             = "rpg_game:silent_flee";
    silentFlee.durationMs     = 200;
    silentFlee.controlFlag    = "flee";
    silentFlee.controlFlagBit = StatusControlFlag::Flee;
    world->statuses().registerDef(std::move(silentFlee));
    Npc* fearSource = world->addNpc(wolfSym, Tempest::Vec3{250.f, 20.f, 50.f});
    CHECK(fearSource != nullptr);
    targetNpc->setTarget(player);
    targetNpc->aiPush(AiQueue::aiWait(2000));
    session->tick(50);
    CHECK(world->statuses().apply(targetNpc, "rpg_game:silent_flee", world->tickCount(), fearSource) ==
          StatusEffectSystem::ApplyResult::Applied);
    CHECK(targetNpc->target() == fearSource);
    session->tick(50);
    CHECK(targetNpc->isFleeing());
    world->statuses().remove(targetNpc, "rpg_game:silent_flee", world->tickCount());
    session->tick(50);
    CHECK(!targetNpc->isFleeing());
  }

  // #2151 item 2: tx:show_document from item.use hook opens document + TxPlan::commit fails when handler missing
  {
    const int docCallsBefore = docSinkCalls;
    const size_t useDocId = idOf("rpg_game:use_doc_scroll");
    player->addItem(useDocId, 1u);
    player->useItem(useDocId, Item::NSLOT, false);
    CHECK(docSinkCalls == docCallsBefore + 1);
    CHECK(docFirstLine == "Opened from item.use");

    struct NoDocWorldAdapter final : modkit::IWorldAdapter {
      modkit::EntityId heroId() const override { return {}; }
      bool entityExists(modkit::EntityId) const override { return false; }
      size_t itemCount(modkit::EntityId, std::string_view, std::optional<float>, std::optional<float>) const override { return 0; }
      int64_t goldCount(modkit::EntityId) const override { return 0; }
      int32_t attribute(modkit::EntityId, std::string_view) const override { return 0; }
      std::optional<modkit::ItemInstanceProps> itemProps(modkit::EntityId, modkit::ItemUid) const override { return std::nullopt; }
      std::string canonicalItemIdOf(modkit::EntityId, modkit::ItemUid) const override { return {}; }
      bool consumeItem(modkit::EntityId, std::string_view, uint32_t, std::optional<float>, std::optional<float>) override { return false; }
      modkit::ItemUid giveItem(modkit::EntityId, std::string_view, uint32_t, const std::optional<modkit::ItemInstanceProps>&) override { return {}; }
      bool setItemProps(modkit::EntityId, modkit::ItemUid, const modkit::ItemInstanceProps&) override { return false; }
      bool modifyGold(modkit::EntityId, int64_t) override { return false; }
      bool addXp(modkit::EntityId, int32_t) override { return false; }
      bool modifyAttr(modkit::EntityId, std::string_view, int32_t) override { return false; }
      void showToast(std::string_view) override {}
      } noDocWorld;
    modkit::TxPlan failPlan("rpg_game");
    modkit::DocumentOpenSpec dspec;
    failPlan.addShowDocument(dspec);
    std::vector<modkit::ModEvent> failEvs;
    std::vector<modkit::ItemUid>  failUids;
    std::string failErr;
    CHECK(!failPlan.commit(noDocWorld, reg, session->modHost().stateStore(), failEvs, failUids, failErr));
    CHECK(!failErr.empty());
  }

  targetNpc->mutableHandle().guild = 31; // immune to frost_aura
  Item* curseIt = prepRune("rpg_game:rune_curse", curseDef->runtimeId);
  CHECK(rules->invokeMana(*player, targetNpc, 0) == SPL_SENDCAST);
  rules->invokeSpell(*player, targetNpc, *curseIt);
  CHECK(!world->statuses().hasStatus(targetNpc, "rpg_game:frost_aura"));

  // Regression: RealWorldAdapter tx:apply_status respects immune_guilds (31 Skeleton blocked, 8 Wolf applied)
  targetNpc->mutableHandle().guild = 31;
  targetNpc->addItem(idOf("rpg_game:tx_frost_orb"), 1u);
  consumeOneItemViaUse(*session, *targetNpc, idOf("rpg_game:tx_frost_orb"));
  CHECK(!world->statuses().hasStatus(targetNpc, "rpg_game:frost_aura"));
  targetNpc->mutableHandle().guild = 8;
  targetNpc->addItem(idOf("rpg_game:tx_frost_orb"), 1u);
  consumeOneItemViaUse(*session, *targetNpc, idOf("rpg_game:tx_frost_orb"));
  CHECK(world->statuses().hasStatus(targetNpc, "rpg_game:frost_aura"));
  world->statuses().remove(targetNpc, "rpg_game:frost_aura", world->tickCount());

  // Regression: Codex R2 #4 — scripted status.register() gameplay values survive syncRegistryStatuses() while preserving JSON VFX
  const auto* ovDef = world->statuses().findDef("rpg_game:script_override_status");
  CHECK(ovDef != nullptr);
  if(ovDef != nullptr) {
    CHECK(ovDef->durationMs == 25000u);
    CHECK(ovDef->modifiers.hpTickDelta == -7);
    CHECK(ovDef->vfx == "spellFX_BurnVfx");
    }

  // Regression: DOC_SETBACK(doc, tex) 2-arg arity & Codex R2 #5 handle-free ItemDefinitions document format
  {
    modkit::ItemDocumentDef backDoc;
    backDoc.calls.push_back(modkit::ItemDocumentCallDef{"DOC_SETBACK", {std::string("doc"), std::string("BOOK_BACK.TGA")}});
    backDoc.calls.push_back(modkit::ItemDocumentCallDef{"DOC_PRINTLINE", {int32_t(0), std::string("Back Page")}});
    const auto spec = modkit::ItemEffectRuntime::buildDocumentSpec(backDoc, nullptr);
    CHECK(spec.pages.size() == 1u);
    if(!spec.pages.empty()) {
      CHECK(spec.pages[0].texture == "BOOK_BACK.TGA");
      CHECK(spec.pages[0].lines.size() == 1u && spec.pages[0].lines[0] == "Back Page");
      }

    modkit::ItemDocumentDef exportedDoc;
    exportedDoc.calls.push_back(modkit::ItemDocumentCallDef{"DOC_SETPAGES", {int32_t(2)}});
    exportedDoc.calls.push_back(modkit::ItemDocumentCallDef{"DOC_SETPAGE", {int32_t(1), std::string("MAP.TGA"), int32_t(1)}});
    exportedDoc.calls.push_back(modkit::ItemDocumentCallDef{"DOC_SETMARGINS", {int32_t(1), int32_t(10), int32_t(20), int32_t(30), int32_t(40), int32_t(1)}});
    exportedDoc.calls.push_back(modkit::ItemDocumentCallDef{"DOC_SETFONT", {int32_t(1), std::string("FONT_OLD_10_WHITE.TGA")}});
    exportedDoc.calls.push_back(modkit::ItemDocumentCallDef{"DOC_PRINTLINE", {int32_t(1), std::string("Exported Line")}});
    const auto expSpec = modkit::ItemEffectRuntime::buildDocumentSpec(exportedDoc, nullptr);
    CHECK(expSpec.pages.size() == 2u);
    if(expSpec.pages.size() == 2u) {
      CHECK(expSpec.pages[1].texture == "MAP.TGA");
      CHECK(expSpec.pages[1].scale == 1);
      CHECK(expSpec.pages[1].margins[0] == 10 && expSpec.pages[1].margins[1] == 20 &&
            expSpec.pages[1].margins[2] == 30 && expSpec.pages[1].margins[3] == 40);
      CHECK(expSpec.pages[1].font == "FONT_OLD_10_WHITE.TGA");
      CHECK(expSpec.pages[1].lines.size() == 1u && expSpec.pages[1].lines[0] == "Exported Line");
      }
  }

  // charge_step (Codex R1 #3: verify final step deducted on executeCast for both L1 and L2)
  Item* chargeIt = prepRune("rpg_game:rune_charge", chargeDef->runtimeId);
  const int32_t manaBeforeCharge = player->attribute(ATR_MANA);
  CHECK(rules->invokeMana(*player, targetNpc, 0) == SPL_STATUS_CANINVEST_NO_MANADEC);
  CHECK(player->attribute(ATR_MANA) == manaBeforeCharge);
  CHECK(rules->invokeManaRelease(*player, targetNpc, 1) == SPL_SENDCAST);
  rules->invokeSpell(*player, targetNpc, *chargeIt);
  CHECK(player->attribute(ATR_MANA) == manaBeforeCharge - 10);

  player->changeAttribute(ATR_MANA, 100, false);
  const int32_t manaBeforeCharge2 = player->attribute(ATR_MANA);
  CHECK(rules->invokeMana(*player, targetNpc, 0) == SPL_STATUS_CANINVEST_NO_MANADEC);
  CHECK(player->attribute(ATR_MANA) == manaBeforeCharge2);
  CHECK(rules->invokeMana(*player, targetNpc, 11) == SPL_NEXTLEVEL);
  CHECK(player->attribute(ATR_MANA) == manaBeforeCharge2 - 10);
  CHECK(rules->invokeManaRelease(*player, targetNpc, 11) == SPL_SENDCAST);
  rules->invokeSpell(*player, targetNpc, *chargeIt);
  CHECK(player->attribute(ATR_MANA) == manaBeforeCharge2 - 20);

  // Projectile effect_kind="status" must NOT apply victim_status on executeCast (Codex R1 #4: defer to collision)
  const auto* curseBoltDef = reg.findSpell("rpg_game:curse_bolt");
  CHECK(curseBoltDef != nullptr);
  if(curseBoltDef != nullptr) {
    targetNpc->mutableHandle().guild = 8; // non-immune
    Item* curseBoltIt = prepRune("rpg_game:rune_curse_bolt", curseBoltDef->runtimeId);
    CHECK(curseBoltIt != nullptr && curseBoltIt->isSpellShoot());
    CHECK(rules->invokeMana(*player, targetNpc, 0) == SPL_SENDCAST);
    rules->invokeSpell(*player, targetNpc, *curseBoltIt);
    CHECK(!world->statuses().hasStatus(targetNpc, "rpg_game:frost_aura"));
    targetNpc->takeDamage(*player, nullptr, rules->spellVfx(curseBoltDef->runtimeId), curseBoltDef->runtimeId);
    CHECK(world->statuses().stacks(targetNpc, "rpg_game:frost_aura") == 1);
    }

  // Equip armor + belt set before save to verify standalone intFlags persist across save/load (Codex R1 #2)
  const int32_t edgeBeforeSetSave  = player->protection(PROT_EDGE);
  const int32_t bluntBeforeSetSave = player->protection(PROT_BLUNT);
  player->useItem(armId, Item::NSLOT, true);
  player->useItem(beltId, Item::NSLOT, true);
  CHECK(player->protection(PROT_EDGE)  == edgeBeforeSetSave + 12);
  CHECK(player->protection(PROT_BLUNT) == bluntBeforeSetSave + 4);

  // Re-apply frost_aura & test standalone v59 save/load round-trip
  world->statuses().apply(player, "rpg_game:frost_aura", world->tickCount(), player);
  CHECK(world->statuses().hasStatus(player, "rpg_game:frost_aura"));

  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter w(saveBytes);
    Serialize fout(w);
    Tempest::Pixmap emptyThumb;
    session->save(fout, "M5a Standalone Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());
  session.reset();

  {
    Tempest::MemReader r(saveBytes);
    Serialize fin(r);
    auto reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    CHECK(reloaded->world() != nullptr && reloaded->player() != nullptr);
    CHECK(reloaded->world()->statuses().hasStatus(reloaded->player(), "rpg_game:frost_aura"));
    CHECK((reloaded->world()->statuses().controlFlags(reloaded->player()) & StatusControlFlag::Freeze) != 0u);

    // Codex R1 #2: unequipping guard_belt after reload must remove both base blunt (+4) and set edge (+12)
    const auto rBeltOpt = reloaded->contentRegistry().runtimeIdOfItem("rpg_game:guard_belt");
    const auto rArmOpt  = reloaded->contentRegistry().runtimeIdOfItem("rpg_game:guard_armor");
    CHECK(rBeltOpt && rArmOpt);
    if(rBeltOpt && rArmOpt) {
      CHECK(reloaded->player()->protection(PROT_EDGE)  == edgeBeforeSetSave + 12);
      CHECK(reloaded->player()->protection(PROT_BLUNT) == bluntBeforeSetSave + 4);
      reloaded->player()->unequipItem(*rBeltOpt);
      CHECK(reloaded->player()->protection(PROT_EDGE)  == edgeBeforeSetSave);
      CHECK(reloaded->player()->protection(PROT_BLUNT) == bluntBeforeSetSave);
      reloaded->player()->unequipItem(*rArmOpt);
      }

    // Regression: standalone GameSession::initMods() document wiring fires Gothic::inst().onShowDocument without manual setDocumentSink
    struct DocSignalSpy final {
      Gothic&     g;
      int         calls = 0;
      std::string text;
      explicit DocSignalSpy(Gothic& gIn) : g(gIn) { g.onShowDocument.bind(this, &DocSignalSpy::onDoc); }
      ~DocSignalSpy() { g.onShowDocument.ubind(this, &DocSignalSpy::onDoc); }
      void onDoc(const DocumentMenu::Show& doc) {
        ++calls;
        if(!doc.pages.empty())
          text = doc.pages[0].text;
        }
      } spy(gothic);
    const auto loreOpt = reloaded->contentRegistry().runtimeIdOfItem("rpg_game:lore_book");
    CHECK(loreOpt.has_value());
    if(loreOpt) {
      reloaded->player()->addItem(*loreOpt, 1u);
      reloaded->player()->useItem(*loreOpt, Item::NSLOT, true);
      }
    CHECK(spy.calls == 1);
    CHECK(spy.text.find("Meadow Lore") != std::string::npos);
  }

  std::cout << "PASS: Part A.3 standalone declarative items, spells, statuses, and v59 save/load\n";
  }

void testG2BaseAndRuntimeOverrides(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  fs::path gothicDir = g2Arg;
  if(fs::is_regular_file(g2Arg / "base.json")) {
    setEnvVar("OPENGOTHIC_BASE", g2Arg.string().c_str());
    if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && *envG2 != '\0')
      gothicDir = fs::path(envG2);
    } else {
    setEnvVar("OPENGOTHIC_BASE", nullptr);
    }
  setEnvVar("OPENGOTHIC_BASE_STORE", "");
  setEnvVar("OPENGOTHIC_MODS_DISABLED", nullptr);
  setEnvVar("OPENGOTHIC_GAME", nullptr);

  const fs::path modsRoot = tmpRoot / "g2_m5a_mods";
  const fs::path modDir   = modsRoot / "m5a_user_mod";
  fs::remove_all(modsRoot);

  writeTextFile(modDir / "mod.json", R"JSON({
    "id": "m5a_user_mod",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "dependencies": ["base_gothic"],
    "data": ["data/spells.json", "data/items.json"],
    "patches": ["patches/m5a_overrides.json"],
    "scripts": ["scripts/items.luau", "scripts/spells.luau"]
  })JSON");

  writeTextFile(modDir / "data" / "spells.json", R"JSON({
    "spells": [
      {
        "id": "m5a_user_mod:novfx_spell",
        "name": "NoVfxSpell",
        "cost_mana": 5,
        "damage": 10,
        "effect_kind": "damage"
      }
    ]
  })JSON");

  writeTextFile(modDir / "data" / "items.json", R"JSON({
    "items": [
      {
        "id": "m5a_user_mod:itru_novfx",
        "name": "No VFX Rune",
        "category": "rune",
        "base_value": 10,
        "spell": 1000
      }
    ]
  })JSON");

  writeTextFile(modDir / "patches" / "m5a_overrides.json", R"JSON({
    "patches": [
      {"domain":"npcs","target":"base_gothic:dmt_1201_dementor","op":"set","field":"combat_profile","value":"high_seeker"},
      {
        "domain": "items",
        "target": "base_gothic:itpo_health_01",
        "op": "set",
        "field": "use_effects",
        "value": [
          { "type": "restore", "stat": "hp", "amount": 123 },
          { "type": "apply_status", "status_id": "base_gothic:speed_boost" }
        ]
      },
      {
        "domain": "items",
        "target": "base_gothic:itri_str_01",
        "op": "set",
        "field": "equip_effects",
        "value": [{ "type": "stat_delta", "stat": "str", "amount": 9 }]
      },
      {
        "domain": "items",
        "target": "base_gothic:itri_str_01",
        "op": "set",
        "field": "unequip_effects",
        "value": [{ "type": "stat_delta", "stat": "str", "amount": -9 }]
      },
      {
        "domain": "spells",
        "target": "base_gothic:spell_firebolt",
        "op": "merge",
        "set": {
          "damage": 77,
          "cost_mana": 11,
          "victim_status": "base_gothic:magic_freeze",
          "collision": { "dont_kill": true }
        }
      },
      {
        "domain": "spells",
        "target": "base_gothic:spell_teleportseaport",
        "op": "merge",
        "field": "teleport_waypoint",
        "value": "XARDAS"
      },
      {
        "domain": "items",
        "target": "base_gothic:itri_prot_fire_01",
        "op": "merge",
        "set": {
          "equip_effects": [],
          "unequip_effects": []
        }
      },
      {
        "domain": "spells",
        "target": "base_gothic:spell_sumwolf",
        "op": "merge",
        "field": "summon.count",
        "value": 2
      }
    ]
  })JSON");

  writeTextFile(modDir / "scripts" / "items.luau", R"LUAU(
    hooks.register("item.use_effect", "base_gothic:itpo_health_02", function(ctx)
      world.transaction(function(tx)
        tx:set_state("potion2_hooked", 1)
        tx:modify_attr(ctx.actor, "mana", 10)
      end)
      return true
    end)

    hooks.register("item.equip", "base_gothic:itri_dex_01", function(ctx)
      world.transaction(function(tx)
        tx:set_state("dex_ring_hooked", 1)
        tx:modify_attr(ctx.actor, "dex", 15)
      end)
      return true
    end)

    hooks.register("item.use_effect", "base_gothic:itse_goldpocket25", function(ctx)
      world.transaction(function(tx)
        tx:set_state("goldpocket25_hooked", 1)
        tx:modify_gold(ctx.actor, 77)
      end)
      return true
    end)
  )LUAU");

  writeTextFile(modDir / "scripts" / "spells.luau", R"LUAU(
    hooks.register("spell.cast", "base_gothic:spell_firebolt", function(ctx)
      return { damage_scale = 2.0, bonus_damage = 5 }
    end)

    hooks.register("spell.execute", "base_gothic:spell_light", function(ctx)
      world.transaction(function(tx)
        tx:set_state("light_exec_hooked", 1)
        tx:modify_attr(ctx.caster, "mana", 5)
      end)
      return true
    end)

    hooks.register("spell.mana", "base_gothic:spell_icebolt", function(ctx)
      if ctx.is_scroll then
        return { status = "cast", mana_cost = 2 }
      end
      return { status = "cast", mana_cost = 7 }
    end)

    hooks.register("spell.mana", "base_gothic:spell_zap", function(ctx)
      return { mana_cost = 3 }
    end)

    hooks.register("spell.execute", "base_gothic:spell_chargefireball", function(ctx)
      world.transaction(function(tx)
        tx:set_state("chargefb_exec_level", ctx.spell_level)
      end)
      return true
    end)
  )LUAU");

  const std::string g2Str   = gothicDir.string();
  const std::string modsStr = modsRoot.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_CONTENT", nullptr);
  setEnvVar("OPENGOTHIC_MODS", modsStr.c_str());
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());

  const char* argv[] = {
    "gothic-modkit-m5a-contract",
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
  CHECK(fs::is_regular_file(baseRoot / "mod.json"));
  CHECK(fs::is_regular_file(baseRoot / "data" / "items.json"));
  CHECK(fs::is_regular_file(baseRoot / "data" / "spells.json"));
  CHECK(fs::is_regular_file(baseRoot / "data" / "statuses.json"));
  CHECK(fs::is_regular_file(baseRoot / "scripts" / "items.luau"));
  CHECK(fs::is_regular_file(baseRoot / "scripts" / "spells.luau"));

  GameMusic music;
  auto session = std::make_unique<GameSession>("NEWWORLD.ZEN");
  auto* vm     = dynamic_cast<modkit::ModGameRules*>(session->rules());
  auto* world  = session->world();
  auto* rules  = session->rules();
  Npc* player  = session->player();
  const auto& reg  = session->contentRegistry();
  auto& host       = session->modHost();
  CHECK(vm != nullptr && world != nullptr && rules != nullptr && player != nullptr);

  // 1. base_gothic loaded cleanly with 0 faults, 897 items, >=89 spells, >=11 statuses
  CHECK(host.activeGameId() == "base_gothic");
  for(const auto& st : host.statuses()) {
    CHECK(st.enabled);
    CHECK(st.faultCount == 0u);
    }
  CHECK(reg.itemCount() == 898u);
  CHECK(reg.spellCount() >= 90u);
  CHECK(reg.statusEffectCount() >= 11u);

  {
    auto spawn = [&](const char* id) {
      auto* npc = world->addNpc(reg.runtimeIdOfNpc(id).value(), player->position());
      CHECK(npc != nullptr);
      return npc;
      };
    auto* witness = spawn("base_gothic:bau_950_lobart");
    witness->setAttitude(ATT_NEUTRAL); // Friendly witnesses remember the crime but do not attack.
    checkAnimalCrime(*player, *witness, *spawn("base_gothic:sheep"), true, false, 1, 6);
    checkAnimalCrime(*player, *witness, *spawn("base_gothic:follow_sheep"), true, true, 0, -1);
    checkAnimalCrime(*player, *witness, *spawn("base_gothic:orcwarrior_lobart1"), false, false, 0, -1);
  }
  // The same profile on a different archetype must override the chapter rotation.
  auto checkSeeker = [&](const char* id, const char* spell) {
    auto* caster = world->addNpc(reg.runtimeIdOfNpc(id).value(), player->position() + Tempest::Vec3(300.f, 0.f, 0.f));
    CHECK(caster != nullptr);
    caster->clearAiQueue();
    caster->mutableHandle().aivar[20] = 1;
    modkit::RpgCombatFsmRuntime::Callbacks combat;
    combat.otherActor = player;
    int result = 0;
    CHECK(modkit::RpgCombatFsmRuntime::runHumanLifecycleAndCombat(*world, *caster, "ZS_ATTACK_LOOP", result, combat));
    const auto* action = caster->aiQueueFront();
    const auto* expected = reg.findSpell(spell);
    CHECK(action && expected && action->act == AI_DrawSpell && action->i0 == expected->runtimeId && action->i1 == expected->costMana);
    CHECK(caster->itemCount(reg.runtimeIdOfItem("base_gothic:itru_skull").value()) == 1);
    caster->clearAiQueue();
    };
  checkSeeker("base_gothic:dmt_1299_oberdementor_di", "base_gothic:spell_skull");
  checkSeeker("base_gothic:dmt_1201_dementor", "base_gothic:spell_skull");
  checkSeeker("base_gothic:dmt_1200_dementor", "base_gothic:spell_instantfireball");

  // Codex R1 #1 (P1): Mod spell without resolvable VFX must return nullptr (never throw out_of_range on stock array)
  const auto* noVfxDef = reg.findSpell("m5a_user_mod:novfx_spell");
  const auto  noVfxRuneOpt = reg.runtimeIdOfItem("m5a_user_mod:itru_novfx");
  CHECK(noVfxDef != nullptr && noVfxDef->runtimeId >= modkit::ContentRegistry::ModSpellIdBase && noVfxRuneOpt.has_value());
  if(noVfxDef != nullptr && noVfxRuneOpt.has_value()) {
    CHECK(rules->spellVfx(noVfxDef->runtimeId) == nullptr);
    player->addItem(*noVfxRuneOpt, 1u);
    player->useItem(*noVfxRuneOpt, Item::NSLOT, true); // triggers Inventory::updateRuneView() -> spellVfx()
    player->unequipItem(*noVfxRuneOpt);
    }

  // 2. Stock item overrides (0 C++ edits) verified live on Npc + Inventory
  const auto hp01IdOpt   = reg.runtimeIdOfItem("base_gothic:itpo_health_01");
  const auto hp02IdOpt   = reg.runtimeIdOfItem("base_gothic:itpo_health_02");
  const auto ringStrOpt  = reg.runtimeIdOfItem("base_gothic:itri_str_01");
  const auto ringDexOpt  = reg.runtimeIdOfItem("base_gothic:itri_dex_01");
  const auto cheeseIdOpt = reg.runtimeIdOfItem("base_gothic:itfo_cheese");
  CHECK(hp01IdOpt && hp02IdOpt && ringStrOpt && ringDexOpt && cheeseIdOpt);

  player->changeAttribute(ATR_HITPOINTSMAX, 500, false);
  player->changeAttribute(ATR_HITPOINTS, 100, false);
  {
    const std::string clawId = "base_gothic:itmw_beliarweapon_raven";
    const auto id = reg.runtimeIdOfItem(clawId);
    CHECK(id.has_value());
    auto* claw = player->addItem(id.value(), 1u);
    CHECK(claw != nullptr);
    const auto hp = player->attribute(ATR_HITPOINTS);
    rules->printCannotUseError(*player, ATR_MANAMAX, 666666);
    CHECK(player->attribute(ATR_HITPOINTS) == hp);
    player->useItem(*id);
    CHECK(!claw->isEquipped() && player->attribute(ATR_HITPOINTS) == hp * 4 / 5);
    const auto reduced = player->attribute(ATR_HITPOINTS);
    player->useItem(*id, Item::NSLOT, true);
    CHECK(claw->isEquipped() && player->attribute(ATR_HITPOINTS) == reduced);
    player->unequipItem(*id);

    // Observe the imported handler's transaction without a renderer.
    modkit::HeadlessWorldAdapter trace(reg);
    modkit::ItemEquipHookInput in;
    in.actor = trace.addActor("PC_HERO", true);
    in.itemId = clawId;
    in.isPlayer = true;
    in.failedAttribute = ATR_MANAMAX;
    in.requiredValue = 666666;
    auto& attrs = trace.findActor(in.actor)->attrs;
    attrs["hp_max"] = 100;
    attrs["hp"] = 3;
    CHECK(host.dispatchItemEquip(trace, in));
    CHECK(trace.attribute(in.actor, "hp") == 2);
    CHECK(trace.vfxLog().size() == 1 && trace.vfxLog().front() == "spellFX_BELIARSRAGE");
    CHECK(host.dispatchItemEquip(trace, in));
    CHECK(trace.attribute(in.actor, "hp") == 2 && trace.vfxLog().size() == 1);
    in.requiredValue = 123;
    CHECK(!host.dispatchItemEquip(trace, in));
  }
  const int32_t hp0 = player->attribute(ATR_HITPOINTS);
  player->addItem(*hp01IdOpt, 1u);
  consumeOneItemViaUse(*session, *player, *hp01IdOpt);
  CHECK(player->attribute(ATR_HITPOINTS) == hp0 + 123);
  CHECK(world->statuses().hasStatus(player, "base_gothic:speed_boost"));

  player->changeAttribute(ATR_MANAMAX, 200, false);
  const int32_t mana0 = player->attribute(ATR_MANA);
  player->addItem(*hp02IdOpt, 1u);
  consumeOneItemViaUse(*session, *player, *hp02IdOpt);
  CHECK(player->attribute(ATR_MANA) == mana0 + 10);
  CHECK(host.stateStore().get("m5a_user_mod", "potion2_hooked") == std::optional<modkit::ItemPropValue>(int64_t(1)));

  const int32_t str0 = player->attribute(ATR_STRENGTH);
  const int32_t dex0 = player->attribute(ATR_DEXTERITY);
  player->addItem(*ringStrOpt, 1u);
  player->useItem(*ringStrOpt, Item::NSLOT, true);
  CHECK(player->attribute(ATR_STRENGTH) == str0 + 9);
  player->unequipItem(*ringStrOpt);
  CHECK(player->attribute(ATR_STRENGTH) == str0);

  const auto* dexRingArch = reg.findItem("base_gothic:itri_dex_01");
  CHECK(dexRingArch != nullptr);
  int32_t baseDexRingDelta = 0;
  if(dexRingArch != nullptr) {
    for(const auto& eff : dexRingArch->effects.equipEffects) {
      if(eff.type == "stat_delta" && eff.stat == "dex")
        baseDexRingDelta += eff.amount;
      }
    }
  CHECK(baseDexRingDelta > 0);
  player->addItem(*ringDexOpt, 1u);
  player->useItem(*ringDexOpt, Item::NSLOT, true);
  CHECK(player->attribute(ATR_DEXTERITY) == dex0 + baseDexRingDelta + 15);
  CHECK(host.stateStore().get("m5a_user_mod", "dex_ring_hooked") == std::optional<modkit::ItemPropValue>(int64_t(1)));

  // 3. Stock spell formula & effect overrides (0 C++ edits) verified live on GameRules
  const auto* fireboltDef = reg.findSpell("base_gothic:spell_firebolt");
  const auto* tpDef       = reg.findSpell("base_gothic:spell_teleportseaport");
  const auto* sumWolfDef  = reg.findSpell("base_gothic:spell_sumwolf");
  const auto* lightDef    = reg.findSpell("base_gothic:spell_light");
  const auto lightRuneOpt = reg.runtimeIdOfItem("base_gothic:itru_light");
  CHECK(fireboltDef && tpDef && sumWolfDef && lightDef && lightRuneOpt);

  CHECK(rules->spellDesc(fireboltDef->runtimeId).damage_per_level == 77);
  CHECK(rules->directRuneManaCost(fireboltDef->runtimeId) == 11);
  CHECK(fireboltDef->victimStatus == "base_gothic:magic_freeze");
  CHECK(tpDef->teleportWaypoint == "XARDAS");
  CHECK(sumWolfDef->summon.has_value() && sumWolfDef->summon->count == 2u);

  const auto matteoIdOpt = reg.runtimeIdOfNpc("base_gothic:vlk_416_matteo");
  const auto bosperIdOpt = reg.runtimeIdOfNpc("base_gothic:vlk_413_bosper");
  CHECK(matteoIdOpt && bosperIdOpt);
  Npc* matteo = world->findNpcByInstance(*matteoIdOpt);
  Npc* bosper = world->findNpcByInstance(*bosperIdOpt);
  CHECK(matteo != nullptr && bosper != nullptr);

  CHECK((rules->canNpcCollideWithSpell(*matteo, player, fireboltDef->runtimeId) & COLL_DONTKILL) != 0);

  modkit::RealWorldAdapter rwa(*world);
  modkit::SpellCastHookInput castIn;
  castIn.caster        = player->entityId();
  castIn.target        = matteo->entityId();
  castIn.spellId       = fireboltDef->runtimeId;
  castIn.spellItemId   = "base_gothic:spell_firebolt";
  const auto castRes = host.evaluateSpellCast(rwa, castIn);
  CHECK(std::fabs(castRes.damageScale - 2.0f) < 0.01f);
  CHECK(castRes.bonusDamage == 5);

  Item* lightIt = player->addItem(*lightRuneOpt, 1u);
  CHECK(lightIt != nullptr);
  CHECK(player->drawSpell(lightDef->runtimeId));
  const int32_t manaBeforeLight = player->attribute(ATR_MANA);
  CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
  rules->invokeSpell(*player, nullptr, *lightIt);
  CHECK(host.stateStore().get("m5a_user_mod", "light_exec_hooked") == std::optional<modkit::ItemPropValue>(int64_t(1)));
  CHECK(player->attribute(ATR_MANA) == manaBeforeLight - lightDef->costMana + 5);

  // 3b. Gate 2 G2 live regressions
  player->setTalentSkill(TALENT_MAGE, 6);
  player->changeAttribute(ATR_MANAMAX, 300, false);
  player->changeAttribute(ATR_MANA, 300, false);

  // Live commitFarSpellCast ("spell.cast" 2.0x + 5) & projectile hit (victim_status magic_freeze + collision.dont_kill)
  const auto fbRuneOpt = reg.runtimeIdOfItem("base_gothic:itru_firebolt");
  CHECK(fbRuneOpt.has_value());
  if(fbRuneOpt) {
    Item* fbIt = player->addItem(*fbRuneOpt, 1u);
    CHECK(fbIt != nullptr);
    if(fbIt != nullptr) {
      const int32_t manaBeforeFb = player->attribute(ATR_MANA);
      const auto farDmg = player->commitFarSpellCast(matteo, *fbIt, fireboltDef->costMana);
      CHECK(farDmg.has_value());
      if(farDmg) {
        Damage d = *farDmg;
        CHECK(d[DamageType::MAGIC] == 77 * 2 + 5);
        }
      CHECK(player->attribute(ATR_MANA) == manaBeforeFb - fireboltDef->costMana);
      }
    }
  {
    const modkit::Vec3f pPos{player->position().x + 250.f, player->position().y, player->position().z};
    const modkit::EntityId targetEnt = rwa.spawnNpc("base_gothic:vlk_2001_syra", pPos, "");
    Npc* targetNpc = world->findNpcByEntityId(targetEnt);
    CHECK(targetNpc != nullptr);
    if(targetNpc != nullptr) {
      targetNpc->mutableHandle().flags = NpcFlag(0); // ensure mortal human target so lethal spell exercises COLL_DONTKILL
      CHECK(!targetNpc->isImmortal());
      targetNpc->changeAttribute(ATR_HITPOINTS, 10 - targetNpc->attribute(ATR_HITPOINTS), false);
      CHECK(targetNpc->attribute(ATR_HITPOINTS) == 10);
      targetNpc->takeDamage(*player, nullptr, rules->spellVfx(fireboltDef->runtimeId), fireboltDef->runtimeId);
      CHECK(world->statuses().hasStatus(targetNpc, "base_gothic:magic_freeze"));
      CHECK(!targetNpc->isDead());
      CHECK((targetNpc->isUnconscious() || targetNpc->attribute(ATR_HITPOINTS) == 1));
      }
  }

  // Codex R2 #3: Explicitly emptied stock protection ring must grant 0 bonus (not fall back to raw stock DAT)
  const auto fireRingOpt = reg.runtimeIdOfItem("base_gothic:itri_prot_fire_01");
  CHECK(fireRingOpt.has_value());
  if(fireRingOpt) {
    const int32_t fireBefore = player->protection(PROT_FIRE);
    player->addItem(*fireRingOpt, 1u);
    player->useItem(*fireRingOpt, Item::NSLOT, true);
    CHECK(player->protection(PROT_FIRE) == fireBefore);
    player->unequipItem(*fireRingOpt);
    CHECK(player->protection(PROT_FIRE) == fireBefore);
    }

  // Live "spell.mana" user hook on stock G2 spell_icebolt verifying exact 1x mana deduction (no double-charge)
  // + Codex R2 #1: hooked spell excluded from directRuneManaCost far-fight fast path
  const auto* iceboltDef = reg.findSpell("base_gothic:spell_icebolt");
  const auto iceRuneOpt  = reg.runtimeIdOfItem("base_gothic:itru_icebolt");
  CHECK(iceboltDef != nullptr && iceRuneOpt.has_value());
  if(iceboltDef != nullptr && iceRuneOpt.has_value()) {
    CHECK(rules->directRuneManaCost(iceboltDef->runtimeId) == 0);
    Item* iceIt = player->addItem(*iceRuneOpt, 1u);
    CHECK(iceIt != nullptr);
    CHECK(player->drawSpell(iceboltDef->runtimeId));
    const int32_t manaBeforeIce = player->attribute(ATR_MANA);
    CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
    rules->invokeSpell(*player, nullptr, *iceIt);
    CHECK(player->attribute(ATR_MANA) == manaBeforeIce - 7);
    }

  // Codex R2 #2: Cost-only spell.mana hook ({ mana_cost = 3 }, no status) preserves default readiness
  const auto* zapDef     = reg.findSpell("base_gothic:spell_zap");
  const auto  zapRuneOpt = reg.runtimeIdOfItem("base_gothic:itru_zap");
  CHECK(zapDef != nullptr && zapRuneOpt.has_value());
  if(zapDef != nullptr && zapRuneOpt.has_value()) {
    CHECK(rules->directRuneManaCost(zapDef->runtimeId) == 0);
    Item* zapIt = player->addItem(*zapRuneOpt, 1u);
    CHECK(zapIt != nullptr);
    CHECK(player->drawSpell(zapDef->runtimeId));
    const int32_t manaBeforeZap = player->attribute(ATR_MANA);
    CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
    CHECK(player->attribute(ATR_MANA) == manaBeforeZap - 3);
    player->changeAttribute(ATR_MANA, 2 - player->attribute(ATR_MANA), false);
    CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDSTOP);
    player->changeAttribute(ATR_MANA, 300 - player->attribute(ATR_MANA), false);
    }

  // Live spell_sumwolf (patched summon.count == 2) & spell_teleportseaport (patched teleport_waypoint == "XARDAS")
  const auto sumWolfRuneOpt = reg.runtimeIdOfItem("base_gothic:itru_sumwolf");
  const auto sumWolfNpcOpt  = reg.runtimeIdOfNpc("base_gothic:summoned_wolf");
  CHECK(sumWolfRuneOpt.has_value() && sumWolfNpcOpt.has_value());
  if(sumWolfRuneOpt && sumWolfNpcOpt) {
    auto countSummonedWolves = [&]() -> size_t {
      size_t cnt = 0;
      world->detectNpc(player->position(), 4000.f, [&](Npc& n) {
        if(n.instanceSymbol() == *sumWolfNpcOpt)
          ++cnt;
        });
      return cnt;
      };
    const size_t wolvesBefore = countSummonedWolves();
    Item* sumIt = player->addItem(*sumWolfRuneOpt, 1u);
    CHECK(sumIt != nullptr);
    CHECK(player->drawSpell(sumWolfDef->runtimeId));
    CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
    rules->invokeSpell(*player, nullptr, *sumIt);
    CHECK(countSummonedWolves() == wolvesBefore + 2u);
    }

  const auto tpRuneOpt = reg.runtimeIdOfItem("base_gothic:itru_teleportseaport");
  const auto* xardasWp = world->findPoint("XARDAS");
  CHECK(tpRuneOpt.has_value() && xardasWp != nullptr);
  if(tpRuneOpt && xardasWp != nullptr) {
    const auto xPos = xardasWp->position();
    Item* tpIt = player->addItem(*tpRuneOpt, 1u);
    CHECK(tpIt != nullptr);
    CHECK(player->drawSpell(tpDef->runtimeId));
    CHECK(rules->invokeMana(*player, nullptr, 0) == SPL_SENDCAST);
    rules->invokeSpell(*player, nullptr, *tpIt);
    for(int t = 0; t < 10 && std::hypot(player->position().x - xPos.x, player->position().z - xPos.z) >= 250.f; ++t) {
      session->updateAnimation(50);
      session->tick(50);
      }
    CHECK(std::hypot(player->position().x - xPos.x, player->position().z - xPos.z) < 250.f);
    }

  // Codex R1 #5: Charged spell emitted via tickCast (CS_Emit_*) must preserve spell_level >= 2 in spell.execute hook
  const auto* cfbDef     = reg.findSpell("base_gothic:spell_chargefireball");
  const auto  cfbRuneOpt = reg.runtimeIdOfItem("base_gothic:itru_chargefireball");
  CHECK(cfbDef != nullptr && cfbRuneOpt.has_value());
  if(cfbDef != nullptr && cfbRuneOpt.has_value()) {
    player->changeAttribute(ATR_MANAMAX, 400, false);
    player->changeAttribute(ATR_MANA, 400, false);
    player->clearAiQueue();
    player->closeWeapon(true);
    player->setAnim(Npc::Anim::Idle);
    player->addItem(*cfbRuneOpt, 1u);
    CHECK(player->drawSpell(cfbDef->runtimeId));
    for(int t = 0; t < 30; ++t) {
      session->updateAnimation(50);
      session->tick(50);
      }
    CHECK(player->beginCastSpell() == Npc::BC_Invest);
    for(int t = 0; t < 160 && player->activeSpellLevel() < 2; ++t) {
      session->updateAnimation(50);
      session->tick(50);
      }
    CHECK(player->activeSpellLevel() >= 2);
    const int32_t chargedLvl = player->activeSpellLevel();
    player->endCastSpell(true);
    for(int t = 0; t < 120 && !host.stateStore().get("m5a_user_mod", "chargefb_exec_level").has_value(); ++t) {
      session->updateAnimation(50);
      session->tick(50);
      }
    CHECK(host.stateStore().get("m5a_user_mod", "chargefb_exec_level") ==
          std::optional<modkit::ItemPropValue>(int64_t(chargedLvl)));
    }

  // Live "item.use_effect" hook on unpatched stock itemUsePrograms item (base_gothic:itse_goldpocket25)
  const auto pocketOpt = reg.runtimeIdOfItem("base_gothic:itse_goldpocket25");
  CHECK(pocketOpt.has_value());
  if(pocketOpt) {
    const uint64_t gold0 = player->inventory().goldCount();
    player->addItem(*pocketOpt, 1u);
    consumeOneItemViaUse(*session, *player, *pocketOpt);
    CHECK(host.stateStore().get("m5a_user_mod", "goldpocket25_hooked") == std::optional<modkit::ItemPropValue>(int64_t(1)));
    CHECK(player->inventory().goldCount() == gold0 + 102u);
    }

  // Live Adanos 3-piece artifact set (itam_addon_health + itri_addon_health_01 + itri_addon_health_02 -> exact +160 hp_max)
  player->unequipItem(*ringDexOpt); // free both ring slots before equipping the 2 Adanos rings
  const auto adAmOpt = reg.runtimeIdOfItem("base_gothic:itam_addon_health");
  const auto adR1Opt = reg.runtimeIdOfItem("base_gothic:itri_addon_health_01");
  const auto adR2Opt = reg.runtimeIdOfItem("base_gothic:itri_addon_health_02");
  CHECK(adAmOpt && adR1Opt && adR2Opt);
  if(adAmOpt && adR1Opt && adR2Opt) {
    const int32_t hpMax0 = player->attribute(ATR_HITPOINTSMAX);
    player->addItem(*adAmOpt, 1u);
    player->addItem(*adR1Opt, 1u);
    player->addItem(*adR2Opt, 1u);
    player->useItem(*adAmOpt, Item::NSLOT, true);
    player->useItem(*adR1Opt, Item::NSLOT, true);
    player->useItem(*adR2Opt, Item::NSLOT, true);
    CHECK(player->attribute(ATR_HITPOINTSMAX) == hpMax0 + 160);
    player->unequipItem(*adR2Opt);
    player->unequipItem(*adR1Opt);
    player->unequipItem(*adAmOpt);
    CHECK(player->attribute(ATR_HITPOINTSMAX) == hpMax0);
    }

  // Live ITBE_ADDON_MC + ITAR_DJG_CRAWLER equip/unequip (+BA_BONUS01 equip vs -BA_BONUS02 unequip on magic/fire)
  const auto mcBeltOpt  = reg.runtimeIdOfItem("base_gothic:itbe_addon_mc");
  const auto mcArmorOpt = reg.runtimeIdOfItem("base_gothic:itar_djg_crawler");
  const auto* mcBeltArch = reg.findItem("base_gothic:itbe_addon_mc");
  CHECK(mcBeltOpt && mcArmorOpt && mcBeltArch && mcBeltArch->effects.armorSet.has_value());
  if(mcBeltOpt && mcArmorOpt && mcBeltArch && mcBeltArch->effects.armorSet.has_value()) {
    const int32_t b01 = mcBeltArch->effects.armorSet->equipBonus;
    const int32_t b02 = mcBeltArch->effects.armorSet->unequipBonus;
    CHECK(b01 >= b02 && b02 > 0);
    player->addItem(*mcArmorOpt, 1u);
    player->addItem(*mcBeltOpt, 1u);
    player->useItem(*mcArmorOpt, Item::NSLOT, true);
    const int32_t edge0  = player->protection(PROT_EDGE);
    const int32_t blunt0 = player->protection(PROT_BLUNT);
    const int32_t point0 = player->protection(PROT_POINT);
    const int32_t magic0 = player->protection(PROT_MAGIC);
    const int32_t fire0  = player->protection(PROT_FIRE);
    player->useItem(*mcBeltOpt, Item::NSLOT, true);
    CHECK(player->protection(PROT_EDGE)  == edge0  + 5 + b01);
    CHECK(player->protection(PROT_BLUNT) == blunt0 + 5 + b01);
    CHECK(player->protection(PROT_POINT) == point0 + 5 + b01);
    CHECK(player->protection(PROT_MAGIC) == magic0 + b01);
    CHECK(player->protection(PROT_FIRE)  == fire0  + b01);
    player->unequipItem(*mcBeltOpt);
    CHECK(player->protection(PROT_EDGE)  == edge0);
    CHECK(player->protection(PROT_BLUNT) == blunt0);
    CHECK(player->protection(PROT_POINT) == point0);
    CHECK(player->protection(PROT_MAGIC) == magic0 + (b01 - b02));
    CHECK(player->protection(PROT_FIRE)  == fire0  + (b01 - b02));
    player->unequipItem(*mcArmorOpt);
    }

  // Live stoneplate (base_gothic:itwr_onehstoneplate1_addon) with TALENT_FOREIGNLANGUAGE = 1 (+2 hitChance TALENT_1H via RealWorldAdapter::modifyTalent)
  const auto stone1hOpt = reg.runtimeIdOfItem("base_gothic:itwr_onehstoneplate1_addon");
  CHECK(stone1hOpt.has_value());
  if(stone1hOpt) {
    player->setTalentSkill(TALENT_FOREIGNLANGUAGE, 1);
    const int32_t hc0 = player->hitChance(TALENT_1H);
    modkit::ItemUseHookInput stoneUseIn;
    stoneUseIn.actor    = player->entityId();
    stoneUseIn.itemId   = "base_gothic:itwr_onehstoneplate1_addon";
    stoneUseIn.isPlayer = true;
    CHECK(host.dispatchItemUseEffect(rwa, stoneUseIn));
    CHECK(player->hitChance(TALENT_1H) == hc0 + 2);
    }

  // Live playerHotKeyScreenMap selecting map_preset itwr_map_newworld in NEWWORLD.ZEN
  const auto mapNwOpt = reg.runtimeIdOfItem("base_gothic:itwr_map_newworld");
  const auto* mapNwArch = reg.findItem("base_gothic:itwr_map_newworld");
  CHECK(mapNwOpt.has_value() && mapNwArch != nullptr && mapNwArch->effects.mapPreset.has_value());
  if(mapNwOpt) {
    player->addItem(*mapNwOpt, 1u);
    CHECK(rules->playerHotKeyScreenMap(*player) == int(*mapNwOpt));
    }

  // 4. v59 save/load round-trip in G2: StatusEffectSystem, transformSpl, foodPool, aiState (ZS_MAGICFREEZE), ModState + registry_map
  // foodPool: consume cheese while wounded so foodPool remains active across save/load
  player->changeAttribute(ATR_HITPOINTS, -80, false);
  player->addItem(*cheeseIdOpt, 1u);
  consumeOneItemViaUse(*session, *player, *cheeseIdOpt);

  // transformSpl on Bosper
  const modkit::EntityId bosperEntId = bosper->entityId();
  const modkit::EntityId matteoEntId = matteo->entityId();
  const size_t sheepSym = vm->findSymbolIndex("SHEEP");
  CHECK(sheepSym != size_t(-1));
  CHECK(bosper->transformInto(sheepSym));
  CHECK(rwa.hasTransform(bosperEntId));

  // G2 aiState ZS_MAGICFREEZE on Matteo
  const auto freezeFn = vm->findFunction("ZS_MAGICFREEZE");
  CHECK(freezeFn.isValid());
  CHECK(matteo->startState(freezeFn, ""));

  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter w(saveBytes);
    Serialize fout(w);
    Tempest::Pixmap emptyThumb;
    session->save(fout, "M5a G2 v59 Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  {
    Tempest::MemReader r(saveBytes);
    Serialize fin(r);
    CHECK(fin.setEntry("mods/manifest.json"));
    std::string manifestJson;
    fin.read(manifestJson);
    CHECK(manifestJson.find("\"registry_map\"") != std::string::npos);
    CHECK(manifestJson.find("\"base_gothic:itpo_health_01\"") != std::string::npos);
  }

  session.reset();
  {
    Tempest::MemReader r(saveBytes);
    Serialize fin(r);
    auto reloaded = std::make_unique<GameSession>(fin);
    auto* rWorld  = reloaded->world();
    auto* rVm     = dynamic_cast<modkit::ModGameRules*>(reloaded->rules());
    Npc* rPlayer  = reloaded->player();
    CHECK(rWorld != nullptr && rVm != nullptr && rPlayer != nullptr);

    CHECK(rWorld->statuses().hasStatus(rPlayer, "base_gothic:speed_boost"));

    Npc* rBosper = rWorld->findNpcByEntityId(bosperEntId);
    Npc* rMatteo = rWorld->findNpcByEntityId(matteoEntId);
    CHECK(rBosper != nullptr && rMatteo != nullptr);
    modkit::RealWorldAdapter rRwa(*rWorld);
    if(rBosper != nullptr)
      CHECK(rRwa.hasTransform(rBosper->entityId()));
    if(rMatteo != nullptr)
      CHECK(rMatteo->currentState() == rVm->findFunction("ZS_MAGICFREEZE"));

    const int32_t hpAfterLoad = rPlayer->attribute(ATR_HITPOINTS);
    for(int i = 0; i < 20; ++i)
      reloaded->tick(250);
    CHECK(rPlayer->attribute(ATR_HITPOINTS) > hpAfterLoad); // foodPool healed player across reload

    const auto& rStore = reloaded->modHost().stateStore();
    CHECK(rStore.get("m5a_user_mod", "potion2_hooked") == std::optional<modkit::ItemPropValue>(int64_t(1)));
    CHECK(rStore.get("m5a_user_mod", "dex_ring_hooked") == std::optional<modkit::ItemPropValue>(int64_t(1)));
    CHECK(rStore.get("m5a_user_mod", "light_exec_hooked") == std::optional<modkit::ItemPropValue>(int64_t(1)));
  }

  std::cout << "PASS: Part B G2 base_gothic M5a + stock item/spell overrides + v59 save/load\n";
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

  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_modkit_m5a_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot);

  try {
    const fs::path repoRoot(MODKIT_REPO_ROOT);

    if(!g2Only) {
      testMultiScriptManifestAndSecurity(tmpRoot);
      testSyncHookTimeoutAndPerIdIndexing(repoRoot, tmpRoot);
      testStandaloneDeclarativeItemsSpellsStatusesAndSave(repoRoot, tmpRoot);
      }
    if(!g2Path.empty())
      testG2BaseAndRuntimeOverrides(repoRoot, tmpRoot, g2Path);
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(failCount != 0) {
    std::fprintf(stderr, "gothic-modkit-m5a-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE M5A EFFECTS CONTRACT TESTS PASSED\n";
  return 0;
  }
