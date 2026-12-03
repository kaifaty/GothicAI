// Track 3C contract test: Luau ModHost `status.*` API + SimEventBus bridge (zero Gothic II files required).
// Verifies:
//   1. `status.register` / `status.apply` / `status.stacks` / `status.has` / `status.has_tag`
//      / `status.modifiers` / `status.dispel` / `status.remove` from a real Luau mod.
//   2. Elemental interactions (`burn` dispels `frost`; `wet` blocks `burn`) and periodic DOT ticks
//      mutating HeadlessWorldAdapter HP deterministically via `ModHost::tick`.
//   3. Zero-overhead SimEventBus gating: channels with no Luau listeners have zero C++ subscriptions.
//   4. Live SimEventBus -> Luau delivery for `status.changed`, `sim.damage`, and `sim.npc_lifecycle`,
//      including re-entrant `status.apply` inside `status.changed`.
//   5. Read-only synchronous hook guard: `status.has`/`status.modifiers` allowed inside `damage.calculate`,
//      while `status.apply` inside `damage.calculate` is rejected as a mod fault.

#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failCount = 0;

void expect(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

void writeText(const std::filesystem::path& path, const std::string& content) {
  if(path.has_parent_path())
    std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + path.string());
  out << content;
  }

struct TempDir final {
  std::filesystem::path path;
  explicit TempDir(const char* name) {
    path = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    std::filesystem::create_directories(path);
    }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    }
  };

void testFullStatusAndEventBusMod() {
  TempDir tmp("gothic_modkit_status_contract_full");
  const auto modDir = tmp.path / "status_mod";

  writeText(modDir / "mod.json", R"JSON({
    "id": "status_mod",
    "version": "1.0.0",
    "name": "Status & EventBus Contract Mod",
    "sdk_version": "1.0",
    "state_schema": 1
  })JSON");

  writeText(modDir / "scripts" / "main.luau", R"LUAU(
    local ok1 = status.register({
      id = "status_mod:poison",
      tags = { "debuff", "poison", "dot" },
      stack_policy = "stack",
      max_stacks = 3,
      duration_ms = 3500,
      tick_interval_ms = 1000,
      modifiers = {
        hp_tick_delta = -5,
        move_speed_scale = 0.9,
      },
    })
    assert(ok1 == true, "register poison failed")

    assert(status.register({
      id = "status_mod:frost",
      tags = { "debuff", "frost", "slow" },
      duration_ms = 5000,
      modifiers = {
        move_speed_scale = 0.6,
      },
    }) == true)

    assert(status.register({
      id = "status_mod:burn",
      tags = { "debuff", "fire", "dot" },
      dispels_tags = { "frost" },
      blocked_by_tags = { "wet" },
      duration_ms = 4000,
      modifiers = {
        damage_incoming_scale = 1.25,
      },
    }) == true)

    assert(status.register({
      id = "status_mod:wet",
      tags = { "wet" },
      duration_ms = 4000,
    }) == true)

    assert(status.register({
      id = "status_mod:chilled_reaction",
      tags = { "debuff", "magic" },
      duration_ms = 2000,
      modifiers = {
        armor_flat = -10,
      },
    }) == true)

    assert(status.register({
      id = "status_mod:iron_skin",
      tags = { "buff", "shield" },
      duration_ms = 0,
      modifiers = {
        armor_flat = 25,
        damage_outgoing_scale = 1.2,
      },
    }) == true)

    local statusEvents = 0
    local damageEvents = 0
    local lifecycleEvents = 0
    local lastDamageAmount = 0
    local lastLifecycleKind = ""

    events.on("status.changed", function(ev)
      statusEvents = statusEvents + 1
      state.set("status_events", statusEvents)
      state.set("last_status_id", ev.status_id)
      state.set("last_status_kind", ev.kind)
      -- Re-entrant status.apply test: applying wet automatically triggers chilled_reaction once.
      if ev.status_id == "status_mod:wet" and ev.kind == "applied" then
        status.apply(ev.target, "status_mod:chilled_reaction")
      end
    end)

    events.on("sim.damage", function(ev)
      damageEvents = damageEvents + 1
      lastDamageAmount = ev.amount
      state.set("damage_events", damageEvents)
      state.set("last_damage_amount", lastDamageAmount)
      state.set("last_damage_crit", ev.critical)
    end)

    events.on("sim.npc_lifecycle", function(ev)
      lifecycleEvents = lifecycleEvents + 1
      lastLifecycleKind = ev.kind
      state.set("lifecycle_events", lifecycleEvents)
      state.set("last_lifecycle_kind", lastLifecycleKind)
    end)

    events.on("test:run_scenario", function(ev)
      local hero = ev.hero
      local foe  = ev.foe

      -- Apply 2 stacks of poison + permanent iron_skin.
      local a1, r1 = status.apply(hero, "status_mod:poison", { source = foe })
      local a2, r2 = status.apply(hero, "status_mod:poison", { source = foe })
      local a3, r3 = status.apply(hero, "status_mod:iron_skin")
      assert(a1 and r1 == "applied", "poison apply 1")
      assert(a2 and r2 == "stacked", "poison apply 2")
      assert(a3 and r3 == "applied", "iron_skin apply")
      assert(status.has(hero, "status_mod:poison") == true, "has poison")
      assert(status.stacks(hero, "status_mod:poison") == 2, "poison stacks == 2")
      assert(status.has_tag(hero, "poison") == true, "has_tag poison")
      assert(status.has_tag(hero, { "buff", "shield" }) == true, "has_tag buff/shield")

      local mods = status.modifiers(hero)
      assert(mods.armor_flat == 25, "armor_flat == 25")
      assert(math.abs(mods.damage_outgoing_scale - 1.2) < 0.001, "outgoing scale == 1.2")

      -- Elemental test on foe: frost -> burn dispels frost -> wet blocks burn and triggers re-entrant chilled_reaction.
      assert(status.apply(foe, "status_mod:frost") == true, "apply frost")
      assert(status.has(foe, "status_mod:frost") == true, "foe has frost")
      assert(status.apply(foe, "status_mod:burn") == true, "apply burn")
      assert(status.has(foe, "status_mod:frost") == false, "burn dispelled frost")
      assert(status.has(foe, "status_mod:burn") == true, "foe has burn")

      local dispelled = status.dispel(foe, { "fire" })
      assert(dispelled == 1, "dispel fire removed 1")
      assert(status.has(foe, "status_mod:burn") == false, "burn dispelled")

      assert(status.apply(foe, "status_mod:wet") == true, "apply wet")
      assert(status.has(foe, "status_mod:chilled_reaction") == true, "re-entrant reaction applied")
      local bok, breason = status.apply(foe, "status_mod:burn")
      assert(bok == false and breason == "blocked", "wet must block burn")
      assert(status.remove(foe, "status_mod:wet") == true, "remove wet")
      assert(status.has(foe, "status_mod:wet") == false, "wet removed")
      state.set("scenario_ok", true)
    end)

    -- Read-only combat hook: allowed to read status.has / status.modifiers, forbidden to mutate.
    hooks.register("damage.calculate", function(ctx)
      if ctx.attempt_mutation then
        status.apply(ctx.victim, "status_mod:burn")
      end
      if status.has(ctx.attacker, "status_mod:iron_skin") then
        local m = status.modifiers(ctx.attacker)
        return { damage = math.floor(ctx.base_damage * m.damage_outgoing_scale) }
      end
      return nil
    end)
  )LUAU");

  modkit::ContentRegistry registry;
  modkit::ModHost         host;
  std::vector<std::string> warnings;
  std::string             err;
  CHECK(host.loadFromDirectory(tmp.path, registry, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "loadFromDirectory error: %s\n", err.c_str());

  CHECK(host.hasStatusChangedListener());
  CHECK(host.hasSimDamageListener());
  CHECK(host.hasNpcLifecycleListener());

  modkit::HeadlessWorldAdapter world(registry);
  const auto hero = world.addActor("PC_HERO", true);
  const auto foe  = world.addActor("FOE_BANDIT", false);
  world.bindModHost(host);

  CHECK(world.simEventBus().hasStatusListeners());
  CHECK(world.simEventBus().hasDamageListeners());
  CHECK(world.simEventBus().hasLifecycleListeners());

  modkit::ModEvent runEvt;
  runEvt.name = "test:run_scenario";
  runEvt.payload["hero"] = static_cast<int64_t>(hero.raw);
  runEvt.payload["foe"]  = static_cast<int64_t>(foe.raw);
  host.emitEvent(world, runEvt);

  const auto scenarioOk = host.stateStore().get("status_mod", "scenario_ok");
  CHECK(scenarioOk.has_value() && std::holds_alternative<bool>(*scenarioOk) && std::get<bool>(*scenarioOk));
  CHECK(host.statuses()[0].faultCount == 0);

  // Verify DOT ticks via ModHost::tick(world, dtMs): hero starts at 100 HP, 2 stacks of -5 HP/sec at 1s/2s/3s -> 70 HP, expires at 3.5s.
  CHECK(world.attribute(hero, "hp") == 100);
  host.tick(world, 1000);
  CHECK(world.attribute(hero, "hp") == 90);
  host.tick(world, 1000);
  CHECK(world.attribute(hero, "hp") == 80);
  host.tick(world, 1000);
  CHECK(world.attribute(hero, "hp") == 70);
  CHECK(world.hasStatus(hero, "status_mod:poison"));
  host.tick(world, 500);
  CHECK(!world.hasStatus(hero, "status_mod:poison"));
  CHECK(world.hasStatus(hero, "status_mod:iron_skin")); // permanent buff survives

  // Verify SimEventBus -> Luau delivery for sim.damage and sim.npc_lifecycle.
  world.simEventBus().emitDamage(SimEventBus::DamageAppliedEvent{
    world.npcHandleFor(foe), world.npcHandleFor(hero), 42, 0, true, false, false, world.gameTimeMs()
    });
  const auto dmgEvts = host.stateStore().get("status_mod", "damage_events");
  const auto lastDmg = host.stateStore().get("status_mod", "last_damage_amount");
  CHECK(dmgEvts.has_value() && std::get<int64_t>(*dmgEvts) == 1);
  CHECK(lastDmg.has_value() && std::get<int64_t>(*lastDmg) == 42);

  CHECK(world.despawnNpc(foe));
  const auto lifeEvts = host.stateStore().get("status_mod", "lifecycle_events");
  const auto lifeKind = host.stateStore().get("status_mod", "last_lifecycle_kind");
  CHECK(lifeEvts.has_value() && std::get<int64_t>(*lifeEvts) == 1);
  CHECK(lifeKind.has_value() && std::get<std::string>(*lifeKind) == "destroyed");

  // Verify read-only hook: reading status.has/modifiers inside damage.calculate succeeds.
  modkit::DamageHookInput dmgIn;
  dmgIn.attacker   = hero;
  dmgIn.victim     = hero;
  dmgIn.baseDamage = 50;
  const auto dmgRes = host.evaluateDamageCalculate(world, dmgIn);
  CHECK(dmgRes.damage == 60); // 50 * 1.2
  CHECK(host.statuses()[0].faultCount == 0);

  // Verify read-only hook mutation guard: calling status.apply inside damage.calculate must fault cleanly.
  TempDir tmpRo("gothic_modkit_status_contract_ro");
  writeText(tmpRo.path / "ro_mod" / "mod.json", R"JSON({
    "id": "ro_mod",
    "version": "1.0.0",
    "name": "ReadOnly Guard Mod",
    "sdk_version": "1.0",
    "state_schema": 1
  })JSON");
  writeText(tmpRo.path / "ro_mod" / "scripts" / "main.luau", R"LUAU(
    status.register({ id = "ro_mod:mark", duration_ms = 1000 })
    hooks.register("damage.calculate", function(ctx)
      status.apply(ctx.victim, "ro_mod:mark")
      return { damage = 999 }
    end)
  )LUAU");

  modkit::ContentRegistry roReg;
  modkit::ModHost         roHost;
  std::vector<std::string> roWarn;
  std::string             roErr;
  CHECK(roHost.loadFromDirectory(tmpRo.path, roReg, roWarn, roErr));
  modkit::HeadlessWorldAdapter roWorld(roReg);
  const auto roHero = roWorld.addActor("PC_HERO", true);
  roWorld.bindModHost(roHost);

  // Zero-overhead check: ro_mod did NOT register any SimEventBus listeners!
  CHECK(!roHost.hasStatusChangedListener());
  CHECK(!roHost.hasSimDamageListener());
  CHECK(!roHost.hasNpcLifecycleListener());
  CHECK(!roWorld.simEventBus().hasStatusListeners());
  CHECK(!roWorld.simEventBus().hasDamageListeners());
  CHECK(!roWorld.simEventBus().hasLifecycleListeners());

  modkit::DamageHookInput roIn;
  roIn.attacker   = roHero;
  roIn.victim     = roHero;
  roIn.baseDamage = 25;
  const auto roRes = roHost.evaluateDamageCalculate(roWorld, roIn);
  CHECK(roRes.damage == 25); // mutation attempt faulted, base damage preserved
  CHECK(roHost.statuses()[0].faultCount == 1);
  CHECK(!roWorld.hasStatus(roHero, "ro_mod:mark"));
  }

void testDeclarativeStatusesZonesSpellsAndTx() {
  // 1. Negative freeze validation: unknown zone.apply_status must be rejected.
  {
    modkit::ContentRegistry badReg;
    std::string err;
    CHECK(badReg.loadDataJson("bad_mod", R"JSON({
      "worlds": [{
        "id": "bad_mod:w1",
        "zones": [{
          "id": "bad_mod:z1",
          "shape": "sphere",
          "center": [0, 0, 0],
          "radius": 100,
          "apply_status": "bad_mod:missing_status"
        }]
      }]
    })JSON", err));
    CHECK(!badReg.freeze(err));
    CHECK(err.find("missing_status") != std::string::npos);
  }

  // 2. Negative freeze validation: unknown spell.apply_status must be rejected.
  {
    modkit::ContentRegistry badReg;
    std::string err;
    CHECK(badReg.loadDataJson("bad_mod", R"JSON({
      "spells": [{
        "id": "bad_mod:s1",
        "name": "Bad Spell",
        "apply_status": "bad_mod:ghost_status"
      }]
    })JSON", err));
    CHECK(!badReg.freeze(err));
    CHECK(err.find("ghost_status") != std::string::npos);
  }

  // 3. Full declarative mod: data/statuses.json + zones + spells + transactional tx:*_status.
  TempDir tmp("gothic_modkit_status_contract_decl");
  const auto modDir = tmp.path / "decl_mod";

  writeText(modDir / "mod.json", R"JSON({
    "id": "decl_mod",
    "version": "1.0.0",
    "name": "Declarative Statuses & Tx Contract Mod",
    "sdk_version": "2.0",
    "state_schema": 1,
    "data": [
      "data/statuses.json",
      "data/items.json",
      "data/worlds.json",
      "data/spells.json"
    ]
  })JSON");

  writeText(modDir / "data" / "statuses.json", R"JSON({
    "statuses": [
      {
        "id": "decl_mod:shrine_blessing",
        "name": "Shrine Blessing",
        "tags": ["buff", "magic"],
        "duration_ms": 0,
        "modifiers": { "armor_flat": 15, "stamina_regen_scale": 1.3 }
      },
      {
        "id": "decl_mod:swamp_miasma",
        "name": "Swamp Miasma",
        "tags": ["debuff", "poison"],
        "duration_ms": 5000,
        "modifiers": { "move_speed_scale": 0.8 }
      },
      {
        "id": "decl_mod:venom",
        "name": "Venom",
        "tags": ["debuff", "poison", "dot"],
        "stack_policy": "stack",
        "max_stacks": 3,
        "duration_ms": 4000,
        "tick_interval_ms": 1000,
        "modifiers": { "hp_tick_delta": -4 }
      },
      {
        "id": "decl_mod:battle_focus",
        "name": "Battle Focus",
        "tags": ["buff"],
        "duration_ms": 6000,
        "modifiers": { "damage_outgoing_scale": 1.25 }
      },
      {
        "id": "decl_mod:antidote_resist",
        "name": "Antidote Resistance",
        "tags": ["buff", "alchemy"],
        "duration_ms": 10000,
        "modifiers": { "armor_flat": 5 }
      }
    ]
  })JSON");

  writeText(modDir / "data" / "items.json", R"JSON({
    "items": [
      {
        "id": "decl_mod:antidote",
        "name": "Antidote Vial",
        "category": "potion",
        "value": 50
      }
    ]
  })JSON");

  writeText(modDir / "data" / "worlds.json", R"JSON({
    "worlds": [
      {
        "id": "decl_mod:valley",
        "world_file": "valley.zen",
        "zones": [
          {
            "id": "decl_mod:shrine",
            "name": "Innos Shrine",
            "shape": "sphere",
            "center": [100, 0, 0],
            "radius": 50,
            "apply_status": "decl_mod:shrine_blessing",
            "remove_status_on_exit": true
          },
          {
            "id": "decl_mod:swamp",
            "name": "Miasma Bog",
            "shape": "sphere",
            "center": [500, 0, 0],
            "radius": 50,
            "apply_status": "decl_mod:swamp_miasma",
            "remove_status_on_exit": false
          }
        ]
      }
    ]
  })JSON");

  writeText(modDir / "data" / "spells.json", R"JSON({
    "spells": [
      {
        "id": "decl_mod:venom_bolt",
        "name": "Venom Bolt",
        "target_mode": "target",
        "damage": 15,
        "apply_status": "decl_mod:venom"
      },
      {
        "id": "decl_mod:focus_chant",
        "name": "Focus Chant",
        "target_mode": "self",
        "damage": 0,
        "apply_status": "decl_mod:battle_focus"
      }
    ]
  })JSON");

  writeText(modDir / "scripts" / "main.luau", R"LUAU(
    local txStatusEvents = 0
    events.on("status.changed", function(ev)
      txStatusEvents = txStatusEvents + 1
      state.set("tx_status_events", txStatusEvents)
    end)

    events.on("decl_mod:drink_antidote", function(ev)
      local hero = ev.hero
      local ok, err = world.transaction(function(tx)
        tx:consume_item(hero, "decl_mod:antidote", 1)
        tx:dispel_status(hero, { "poison" })
        tx:apply_status(hero, "decl_mod:antidote_resist", { duration_ms = 8000 })
      end)
      state.set("last_tx_ok", ok == true)
      state.set("last_tx_err", err or "")
    end)

    events.on("decl_mod:strip_resist", function(ev)
      local ok = world.transaction(function(tx)
        tx:remove_status(ev.hero, "decl_mod:antidote_resist")
      end)
      state.set("strip_ok", ok == true)
    end)
  )LUAU");

  modkit::ContentRegistry registry;
  modkit::ModHost         host;
  std::vector<std::string> warnings;
  std::string             err;
  CHECK(host.loadFromDirectory(tmp.path, registry, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "decl loadFromDirectory error: %s\n", err.c_str());

  CHECK(registry.statusEffectCount() == 5);
  const auto* venomDef = registry.findStatusEffect("decl_mod:venom");
  CHECK(venomDef != nullptr && venomDef->spec.maxStacks == 3 && venomDef->spec.hpTickDelta == -4);

  modkit::HeadlessWorldAdapter world(registry);
  world.setWorldId("decl_mod:valley");
  const auto hero = world.addActor("PC_HERO", true);
  const auto foe  = world.addActor("FOE_ORC", false);
  world.bindModHost(host);

  // Zone enter -> shrine_blessing automatically applied (zero Luau!).
  world.teleportEntity(hero, modkit::Vec3f{100.f, 0.f, 0.f}, {}, std::nullopt);
  host.tick(world, 50);
  CHECK(world.hasStatus(hero, "decl_mod:shrine_blessing"));
  CHECK(world.statusModifiers(hero).armorFlat == 15);

  // Zone exit -> shrine_blessing automatically removed (`remove_status_on_exit: true`).
  world.teleportEntity(hero, modkit::Vec3f{0.f, 0.f, 0.f}, {}, std::nullopt);
  host.tick(world, 50);
  CHECK(!world.hasStatus(hero, "decl_mod:shrine_blessing"));

  // Enter swamp (`remove_status_on_exit: false`) -> leave -> status persists!
  world.teleportEntity(hero, modkit::Vec3f{500.f, 0.f, 0.f}, {}, std::nullopt);
  host.tick(world, 50);
  CHECK(world.hasStatus(hero, "decl_mod:swamp_miasma"));
  world.teleportEntity(hero, modkit::Vec3f{0.f, 0.f, 0.f}, {}, std::nullopt);
  host.tick(world, 50);
  CHECK(world.hasStatus(hero, "decl_mod:swamp_miasma"));

  // Spell cast -> venom_bolt applies decl_mod:venom to foe; cancelled cast does NOT apply.
  const auto* venomSpell = registry.findSpell("decl_mod:venom_bolt");
  const auto* focusSpell = registry.findSpell("decl_mod:focus_chant");
  CHECK(venomSpell != nullptr && focusSpell != nullptr);

  modkit::SpellCastHookInput castIn;
  castIn.caster  = hero;
  castIn.target  = foe;
  castIn.spellId = venomSpell->runtimeId;
  host.dispatchSpellCast(world, castIn, /*cancelled=*/true);
  CHECK(!world.hasStatus(foe, "decl_mod:venom"));

  host.dispatchSpellCast(world, castIn, /*cancelled=*/false);
  CHECK(world.hasStatus(foe, "decl_mod:venom"));
  CHECK(world.statusStacks(foe, "decl_mod:venom") == 1);

  // Self-target spell applies to caster even when target is foe.
  modkit::SpellCastHookInput selfCast;
  selfCast.caster  = hero;
  selfCast.target  = foe;
  selfCast.spellId = focusSpell->runtimeId;
  host.dispatchSpellCast(world, selfCast, /*cancelled=*/false);
  CHECK(world.hasStatus(hero, "decl_mod:battle_focus"));
  CHECK(!world.hasStatus(foe, "decl_mod:battle_focus"));

  // Transactional rollback test: hero has swamp_miasma (poison), NO antidote -> tx fails, miasma stays, resist NOT applied.
  modkit::ModEvent drinkEv;
  drinkEv.name = "decl_mod:drink_antidote";
  drinkEv.payload["hero"] = static_cast<int64_t>(hero.raw);
  host.emitEvent(world, drinkEv);
  const auto ok1 = host.stateStore().get("decl_mod", "last_tx_ok");
  CHECK(ok1.has_value() && std::get<bool>(*ok1) == false);
  CHECK(world.hasStatus(hero, "decl_mod:swamp_miasma"));
  CHECK(!world.hasStatus(hero, "decl_mod:antidote_resist"));

  // Give hero an antidote -> tx commits atomically: item consumed, poison dispelled, resist applied, status.changed delivered cleanly.
  CHECK(world.giveItem(hero, "decl_mod:antidote", 1, std::nullopt).valid());
  const auto eventsBefore = host.stateStore().get("decl_mod", "tx_status_events");
  const int64_t evBefore = eventsBefore.has_value() ? std::get<int64_t>(*eventsBefore) : 0;

  host.emitEvent(world, drinkEv);
  const auto ok2 = host.stateStore().get("decl_mod", "last_tx_ok");
  CHECK(ok2.has_value() && std::get<bool>(*ok2) == true);
  CHECK(world.itemCount(hero, "decl_mod:antidote") == 0);
  CHECK(!world.hasStatus(hero, "decl_mod:swamp_miasma"));
  CHECK(world.hasStatus(hero, "decl_mod:antidote_resist"));
  const auto eventsAfter = host.stateStore().get("decl_mod", "tx_status_events");
  CHECK(eventsAfter.has_value() && std::get<int64_t>(*eventsAfter) >= evBefore + 2);

  // tx:remove_status removes antidote_resist cleanly.
  modkit::ModEvent stripEv;
  stripEv.name = "decl_mod:strip_resist";
  stripEv.payload["hero"] = static_cast<int64_t>(hero.raw);
  host.emitEvent(world, stripEv);
  CHECK(!world.hasStatus(hero, "decl_mod:antidote_resist"));
  CHECK(host.statuses()[0].faultCount == 0);
  }

void testHeapTimersAfterEveryCancel() {
  TempDir tmp("gothic_modkit_status_contract_timers");
  const auto modDir = tmp.path / "timer_mod";

  writeText(modDir / "mod.json", R"JSON({
    "id": "timer_mod",
    "version": "1.0.0",
    "name": "Heap Timers Contract Mod",
    "sdk_version": "2.0",
    "state_schema": 1
  })JSON");

  writeText(modDir / "scripts" / "main.luau", R"LUAU(
    local afterCount = 0
    local cancelledFired = false
    local everyCount = 0

    timers.after(150, function()
      afterCount = afterCount + 1
      state.set("after_count", afterCount)
    end)

    local doomedId = timers.after(250, function()
      cancelledFired = true
      state.set("cancelled_fired", true)
    end)
    assert(timers.cancel(doomedId) == true, "cancel pending timer must return true")
    assert(timers.cancel(doomedId) == false, "second cancel must return false")

    local periodicId = 0
    periodicId = timers.every(200, function()
      everyCount = everyCount + 1
      state.set("every_count", everyCount)
      if everyCount >= 3 then
        local ok = timers.cancel(periodicId)
        state.set("self_cancel_ok", ok == true)
        -- Cancelling again inside same callback returns false.
        state.set("double_self_cancel", timers.cancel(periodicId) == true)
      end
    end)
  )LUAU");

  modkit::ContentRegistry registry;
  modkit::ModHost         host;
  std::vector<std::string> warnings;
  std::string             err;
  CHECK(host.loadFromDirectory(tmp.path, registry, warnings, err));
  modkit::HeadlessWorldAdapter world(registry);
  world.addActor("PC_HERO", true);
  world.bindModHost(host);

  // t=100ms: nothing due yet (O(1) fast path).
  host.tick(world, 100);
  CHECK(!host.stateStore().get("timer_mod", "after_count").has_value());
  CHECK(!host.stateStore().get("timer_mod", "every_count").has_value());

  // t=150ms: timers.after(150) fires once.
  host.tick(world, 50);
  CHECK(std::get<int64_t>(*host.stateStore().get("timer_mod", "after_count")) == 1);

  // t=200ms: timers.every(200) fires #1.
  host.tick(world, 50);
  CHECK(std::get<int64_t>(*host.stateStore().get("timer_mod", "every_count")) == 1);

  // t=300ms: cancelled timers.after(250) must NOT fire.
  host.tick(world, 100);
  CHECK(!host.stateStore().get("timer_mod", "cancelled_fired").has_value());

  // t=400ms: timers.every(200) fires #2.
  host.tick(world, 100);
  CHECK(std::get<int64_t>(*host.stateStore().get("timer_mod", "every_count")) == 2);

  // t=600ms: timers.every(200) fires #3 and self-cancels.
  host.tick(world, 200);
  CHECK(std::get<int64_t>(*host.stateStore().get("timer_mod", "every_count")) == 3);
  CHECK(std::get<bool>(*host.stateStore().get("timer_mod", "self_cancel_ok")) == true);
  CHECK(std::get<bool>(*host.stateStore().get("timer_mod", "double_self_cancel")) == false);

  // t=1200ms: self-cancelled periodic timer must NEVER fire again; after_count stays 1.
  host.tick(world, 200);
  host.tick(world, 200);
  host.tick(world, 200);
  CHECK(std::get<int64_t>(*host.stateStore().get("timer_mod", "every_count")) == 3);
  CHECK(std::get<int64_t>(*host.stateStore().get("timer_mod", "after_count")) == 1);
  CHECK(host.statuses()[0].faultCount == 0);

  // Reload scripts: new timers register cleanly and old ones are released without leaks.
  std::string reloadReport;
  CHECK(host.reloadScripts(reloadReport));
  host.tick(world, 150);
  CHECK(std::get<int64_t>(*host.stateStore().get("timer_mod", "after_count")) == 1);
  CHECK(host.statuses()[0].faultCount == 0);
  }

} // namespace

int main() {
  try {
    testFullStatusAndEventBusMod();
    testDeclarativeStatusesZonesSpellsAndTx();
    testHeapTimersAfterEveryCancel();
    if(failCount != 0) {
      std::fprintf(stderr, "modkit-status contract FAILED (%d checks)\n", failCount);
      return 1;
      }
    std::printf("Modkit status, declarative mechanics & heap timers contract passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "Unhandled exception: %s\n", e.what());
    return 1;
    }
  }
