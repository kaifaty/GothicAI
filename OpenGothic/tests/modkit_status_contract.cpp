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

} // namespace

int main() {
  try {
    testFullStatusAndEventBusMod();
    if(failCount != 0) {
      std::fprintf(stderr, "modkit-status contract FAILED (%d checks)\n", failCount);
      return 1;
      }
    std::printf("Modkit status & SimEventBus contract passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "Unhandled exception: %s\n", e.what());
    return 1;
    }
  }
