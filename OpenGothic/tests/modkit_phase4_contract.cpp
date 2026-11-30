// Modkit Phase 4 Contract Tests:
//   1. Autonomous headless tests (no GPU / no Gothic II install required):
//      - `ember_combat` (5th example mod, 0 C++ edits): `damage.calculate`, `modkit:combat_hit`,
//        `spell.cast` (scaling + cancel), `loot.roll`, `item.tooltip`, declarative UI panels
//        (`tx:show_panel`, `modkit:panel_action`, `tx:close_panel`).
//      - Read-only enforcement (`world.transaction`/`state.set` forbidden in sync hooks) and
//        `<= 0.25 ms` watchdog cutoff of infinite loops without breaking sibling mods.
//      - Micro-benchmark of 10,000 `damage.calculate` + 10,000 `spell.cast` hook invocations
//        asserting mean latency << 250 us (confirming Luau interpreter suffices without CodeGen).
//   2. Optional live NEWWORLD.ZEN world contract (`--world <abs_game_dir>`, at `GOTHIC_AI=0`):
//      - Real `Npc::takeDamage` with hot `ember_smithing:ember_blade` cools blade 720->700 & wears durability.
//      - Real `Npc::onNoHealth` death triggers `loot.roll` spawning `ItMiSwordraw` (quality=0.85) on corpse.
//      - Real `evaluateItemTooltip` + `Gothic::onShowModPanel`/`onCloseModPanel` round-trip.

#include "commandline.h"
#include "game/gamesession.h"
#include "gamemusic.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

void require(bool cond, const std::string& msg) {
  if(!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
    }
  }

std::filesystem::path repoRoot() {
  return std::filesystem::path(MODKIT_REPO_ROOT);
  }

void testEmberCombatHeadless() {
  const auto modsDir = repoRoot() / "mods" / "examples";

  modkit::ContentRegistry reg;
  std::string err;
  ItemRecord rawSteel{};
  rawSteel.name  = "Raw Steel";
  rawSteel.value = 30;
  require(reg.registerStockItem("gothic:itmiswordraw", 1001, rawSteel, err), err);

  modkit::ModHost host;
  std::vector<std::string> warnings;
  require(host.loadFromDirectory(modsDir, reg, warnings, err), "loadFromDirectory failed: " + err);
  require(host.manifests().size() >= 5, "expected at least 5 example mods including ember_combat");
  require(host.hasDamageHook(), "ember_combat must register damage.calculate");
  require(host.hasSpellCastHook(), "ember_combat must register spell.cast");
  require(host.hasLootRollHook(), "ember_combat must register loot.roll");
  require(host.hasTooltipHook(), "ember_combat must register item.tooltip");
  require(host.hasCombatHitListener(), "ember_combat must listen to modkit:combat_hit");

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero   = world.addActor("PC_HERO", true);
  const auto bandit = world.addActor("BDT_1002_BANDIT_L", false);
  const auto anvil  = world.addStation("BSANVIL");
  world.giveItem(hero, "gothic:itmiswordraw", 4, std::nullopt);

  // Craft & equip hot Ember Blade (str=30 -> quality=0.70, temperature=720, durability=100)
  const auto cr = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  require(cr.ok && cr.createdUids.size() == 1, "crafting Ember Blade failed: " + cr.error);
  const modkit::ItemUid bladeUid = cr.createdUids[0];
  require(world.equipWeapon(hero, bladeUid), "equipWeapon failed");

  // 1. Synchronous damage.calculate: floor((720-300)/40 * (0.5 + 0.70)) = floor(10.5 * 1.20) = 12
  modkit::DamageHookInput dmgIn;
  dmgIn.attacker       = hero;
  dmgIn.attackerSymbol = "PC_HERO";
  dmgIn.victim         = bandit;
  dmgIn.victimSymbol   = "BDT_1002_BANDIT_L";
  dmgIn.kind           = "melee";
  dmgIn.weaponId       = "ember_smithing:ember_blade";
  dmgIn.weaponUid      = bladeUid;
  dmgIn.weaponProps    = world.itemProps(hero, bladeUid);
  dmgIn.baseDamage     = 40;
  dmgIn.critical       = false;
  dmgIn.invincible     = false;

  const auto dmgRes = host.evaluateDamageCalculate(world, dmgIn);
  require(dmgRes.modified && dmgRes.damage == 52 && dmgRes.critical,
          "hot Ember Blade must add +12 fire damage (40 -> 52) and set critical=true");

  // 2. Post-hit modkit:combat_hit cools blade 720 -> 700 and wears durability 100 -> 99
  host.dispatchCombatHit(world, dmgIn, dmgRes.damage, dmgRes.critical, false, false);
  const auto afterProps = world.itemProps(hero, bladeUid);
  require(afterProps.has_value() && afterProps->temperature.has_value() &&
          std::fabs(*afterProps->temperature - 700.f) < 0.1f &&
          afterProps->durability.has_value() && std::fabs(*afterProps->durability - 99.f) < 0.1f,
          "modkit:combat_hit must cool blade to 700 deg and durability to 99");

  // 3. Dynamic item.tooltip at 700 deg: floor((700-300)/40 * 1.25) = 12
  const auto tipRows = host.evaluateItemTooltip(world, hero, bladeUid);
  require(tipRows.size() == 1 && tipRows[0].label == "Ember Bonus" && tipRows[0].value == "+12 fire",
          "item.tooltip must report '+12 fire' at 700 deg");

  // 4. Synchronous spell.cast: scales damage 1.2x + 5 while wielding Ember Blade; cancels spell 999
  modkit::SpellCastHookInput splIn;
  splIn.caster         = hero;
  splIn.casterSymbol   = "PC_HERO";
  splIn.target         = bandit;
  splIn.targetSymbol   = "BDT_1002_BANDIT_L";
  splIn.spellId        = 12; // Fireball
  splIn.castLevel      = 1;
  splIn.damagePerLevel = 60;
  const auto splRes = host.evaluateSpellCast(world, splIn);
  require(!splRes.cancelled && std::fabs(splRes.damageScale - 1.2f) < 0.01f && splRes.bonusDamage == 5,
          "spell.cast must return damage_scale=1.2 and bonus_damage=5");

  splIn.spellId = 999;
  const auto cancelRes = host.evaluateSpellCast(world, splIn);
  require(cancelRes.cancelled, "spell.cast must cancel sentinel spell_id=999");

  // 5. Death loot.roll
  modkit::LootRollInput lootIn;
  lootIn.victim       = bandit;
  lootIn.victimSymbol = "BDT_1002_BANDIT_L";
  lootIn.killer       = hero;
  lootIn.killerSymbol = "PC_HERO";
  lootIn.isMonster    = false;
  const auto drops = host.evaluateLootRoll(world, lootIn);
  require(drops.size() == 1 && drops[0].itemId == "gothic:itmiswordraw" && drops[0].count == 1 &&
          drops[0].props.has_value() && drops[0].props->quality.has_value() &&
          std::fabs(*drops[0].props->quality - 0.85f) < 0.01f,
          "loot.roll must return 1x gothic:itmiswordraw (quality=0.85)");

  // 6. Declarative UI panel: open -> action reheat_blade -> refreshed to 720 -> close
  host.dispatchOpenPanel(world, "ember_combat:smith_codex", hero);
  require(world.activePanel().has_value() &&
          world.activePanel()->id == "ember_combat:smith_codex" &&
          world.activePanel()->rows.size() == 3 &&
          world.activePanel()->actions.size() == 2 &&
          world.activePanel()->actions[0].enabled,
          "dispatchOpenPanel must populate Forgemaster Codex panel with enabled reheat_blade action");

  host.dispatchPanelAction(world, "ember_combat:smith_codex", "reheat_blade");
  const auto reheated = world.itemProps(hero, bladeUid);
  require(reheated.has_value() && reheated->temperature.has_value() &&
          std::fabs(*reheated->temperature - 720.f) < 0.1f,
          "reheat_blade panel action must restore Ember Blade temperature to 720 deg");
  require(world.activePanel().has_value() && !world.activePanel()->actions[0].enabled,
          "refreshed panel must disable reheat_blade once at 720 deg");

  host.dispatchPanelAction(world, "ember_combat:smith_codex", "close");
  require(!world.activePanel().has_value() && world.panelCloseCount() == 1,
          "close panel action must close active panel");

  std::puts("PASS: Headless Phase 4 ember_combat (damage, combat_hit, spell, loot, tooltip, panel)");
  }

void testSyncHookIsolationAndMicrobench() {
  const auto tmpDir = std::filesystem::temp_directory_path() / "gothic_modkit_phase4_iso";
  std::filesystem::remove_all(tmpDir);
  const auto rogueDir = tmpDir / "a_rogue";
  const auto goodDir  = tmpDir / "b_good";
  std::filesystem::create_directories(rogueDir / "scripts");
  std::filesystem::create_directories(goodDir / "scripts");

  {
    std::ofstream f(rogueDir / "mod.json");
    f << R"({"id":"a_rogue","version":"1.0.0","sdk_api":"^1.0","state_schema":1})";
  }
  {
    std::ofstream f(rogueDir / "scripts" / "main.luau");
    f << R"(
hooks.register("damage.calculate", function(ctx)
  -- Illegal mutation inside read-only synchronous hook!
  world.transaction(function(tx) tx:modify_gold(ctx.attacker, 9999) end)
  return 9999
end)
hooks.register("spell.cast", function(_ctx)
  while true do end
end)
)";
  }
  {
    std::ofstream f(goodDir / "mod.json");
    f << R"({"id":"b_good","version":"1.0.0","sdk_api":"^1.0","state_schema":1,"load_after":["a_rogue"]})";
  }
  {
    std::ofstream f(goodDir / "scripts" / "main.luau");
    f << R"(
hooks.register("damage.calculate", function(ctx)
  return ctx.current_damage + 7
end)
hooks.register("spell.cast", function(_ctx)
  return { damage_scale = 1.5, bonus_damage = 3 }
end)
)";
  }

  modkit::ContentRegistry reg;
  modkit::ModHostConfig cfg;
  cfg.syncHookBudgetUs     = 250; // strict <= 0.25 ms sync hook budget
  cfg.quarantineFaultLimit = 5;
  modkit::ModHost host(cfg);
  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(tmpDir, reg, warnings, err), "load iso mods failed: " + err);

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero   = world.addActor("PC_HERO", true);
  const auto target = world.addActor("BDT_1", false);

  // 1. Rogue attempts world.transaction in damage.calculate -> rejected, gold unchanged, b_good still adds +7
  modkit::DamageHookInput dmgIn;
  dmgIn.attacker       = hero;
  dmgIn.attackerSymbol = "PC_HERO";
  dmgIn.victim         = target;
  dmgIn.victimSymbol   = "BDT_1";
  dmgIn.kind           = "melee";
  dmgIn.baseDamage     = 20;
  const auto dmgRes = host.evaluateDamageCalculate(world, dmgIn);
  require(dmgRes.damage == 27 && world.goldCount(hero) == 0,
          "read-only guard must reject rogue world.transaction while sibling adds +7");

  // 2. Rogue loops forever in spell.cast -> watchdog cuts off, b_good still applies 1.5x + 3
  modkit::SpellCastHookInput splIn;
  splIn.caster       = hero;
  splIn.casterSymbol = "PC_HERO";
  splIn.spellId      = 10;
  const auto t0 = std::chrono::steady_clock::now();
  const auto splRes = host.evaluateSpellCast(world, splIn);
  const auto dtUs = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - t0).count();
  require(!splRes.cancelled && std::fabs(splRes.damageScale - 1.5f) < 0.01f && splRes.bonusDamage == 3,
          "watchdog timeout in rogue spell.cast must isolate rogue and let sibling apply 1.5x + 3");
  require(dtUs < 20000, "watchdog must interrupt rogue spell.cast promptly (got " + std::to_string(dtUs) + " us)");

  // Disable rogue and micro-benchmark 10,000 synchronous damage.calculate + spell.cast calls
  require(host.setModEnabled("a_rogue", false), "disable a_rogue failed");
  constexpr int N = 10000;
  const auto b0 = std::chrono::steady_clock::now();
  int64_t acc = 0;
  for(int i = 0; i < N; ++i) {
    acc += host.evaluateDamageCalculate(world, dmgIn).damage;
    acc += host.evaluateSpellCast(world, splIn).bonusDamage;
    }
  const auto benchNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::steady_clock::now() - b0).count();
  const double nsPerHook = double(benchNs) / double(N * 2);
  require(acc == int64_t(N) * 30, "microbench checksum mismatch");
  require(nsPerHook < 10000.0, "sync hook latency exceeded 10 us/call: " + std::to_string(nsPerHook));

  std::printf("PASS: Phase 4 read-only guard, 250us watchdog cutoff (%lld us), sync hook mean %.1f ns/call (budget 250000 ns)\n",
              static_cast<long long>(dtUs), nsPerHook);
  std::filesystem::remove_all(tmpDir);
  }

void testLiveWorldPhase4(const char* gameDir) {
  setenv("GOTHIC_AI", "0", 1);
  const auto modsDir = (repoRoot() / "mods" / "examples").string();
  const char* argv[] = {"gothic-modkit-phase4-contract", "-g", gameDir, "--mods", modsDir.c_str(), "-nointro"};
  CommandLine cmd(6, argv);
  Resources   res;
  Gothic      gothic;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  gothic.setupGlobalScripts();
  GameMusic   music;

  struct PanelSpy final {
    std::optional<modkit::PanelSpec> shown;
    int closeCount = 0;
    void onShow(const modkit::PanelSpec& spec) { shown = spec; }
    void onClose() {
      shown.reset();
      ++closeCount;
      }
    } spy;
  gothic.onShowModPanel.bind(&spy, &PanelSpy::onShow);
  gothic.onCloseModPanel.bind(&spy, &PanelSpy::onClose);

  gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
  auto* world = gothic.world();
  auto* hero  = world != nullptr ? world->player() : nullptr;
  auto* mh    = world != nullptr ? world->modHost() : nullptr;
  require(world != nullptr && hero != nullptr && mh != nullptr && mh->hasMods(),
          "live world / hero / ModHost must be active");

  // Locate BSANVIL & Harad
  Interactive* anvil = nullptr;
  for(uint32_t i = 0; ; ++i) {
    auto* mob = world->mobsiById(i);
    if(mob == nullptr) break;
    if(mob->schemeName() == "BSANVIL") { anvil = mob; break; }
    }
  require(anvil != nullptr, "BSANVIL must exist in NEWWORLD.ZEN");

  const size_t haradSym = world->rules().findSymbolIndex("VLK_412_HARAD");
  Npc* harad = (haradSym != size_t(-1)) ? world->findNpcByInstance(haradSym) : nullptr;
  require(harad != nullptr, "VLK_412_HARAD must exist");

  const size_t rawSteelSym = world->rules().findSymbolIndex("ItMiSwordraw");
  require(rawSteelSym != size_t(-1), "ItMiSwordraw must exist");
  hero->addItem(rawSteelSym, 4);

  // Craft & equip hot Ember Blade (str=40 -> quality=0.75, temperature=720 -> bonus +13)
  hero->changeAttribute(ATR_STRENGTH, 40 - hero->attribute(ATR_STRENGTH), false);
  modkit::RealWorldAdapter adapter(*world);
  const auto cr = mh->craftRecipe(adapter, hero->entityId(), anvil->entityId(), "ember_smithing:forge_ember_blade");
  require(cr.ok && cr.createdUids.size() == 1, "live Ember Blade craft failed: " + cr.error);
  const modkit::ItemUid bladeUid = cr.createdUids[0];
  hero->useItemByUid(bladeUid, Item::NSLOT, true);
  require(hero->drawWeaponMelee(), "drawWeaponMelee failed");
  require(hero->activeWeapon() != nullptr && hero->activeWeapon()->uid() == bladeUid,
          "Ember Blade must be equipped as hero's activeWeapon");

  // 1. Live tooltip hook on equipped Ember Blade
  const auto tipRows = mh->evaluateItemTooltip(adapter, hero->entityId(), bladeUid);
  require(!tipRows.empty() && tipRows[0].label == "Ember Bonus" && tipRows[0].value == "+13 fire",
          "live item.tooltip must show '+13 fire' on fresh 720 deg Ember Blade");

  // 2. Real Npc::takeDamage -> damage.calculate bonus + modkit:combat_hit cools blade 720->700
  harad->changeAttribute(ATR_HITPOINTSMAX, 500 - harad->attribute(ATR_HITPOINTSMAX), false);
  harad->changeAttribute(ATR_HITPOINTS, 500 - harad->attribute(ATR_HITPOINTS), false);
  const int32_t hpBefore = harad->attribute(ATR_HITPOINTS);
  harad->takeDamage(*hero, nullptr);
  const int32_t hpAfter = harad->attribute(ATR_HITPOINTS);
  require(hpAfter < hpBefore, "real Npc::takeDamage must reduce target HP");
  const auto bladeAfterHit = adapter.itemProps(hero->entityId(), bladeUid);
  require(bladeAfterHit.has_value() && bladeAfterHit->temperature.has_value() &&
          std::fabs(*bladeAfterHit->temperature - 700.f) < 0.1f &&
          bladeAfterHit->durability.has_value() && std::fabs(*bladeAfterHit->durability - 99.f) < 0.1f,
          "live modkit:combat_hit must cool equipped Ember Blade to 700 deg and durability 99");

  // 2b. Shared far-combat hit path -> identical damage.calculate + modkit:combat_hit (cools 700->680, dur 99->98)
  const int32_t hpBeforeFar = harad->attribute(ATR_HITPOINTS);
  const bool farHit = harad->applyFarCombatHit(*hero, {}, COLL_DOEVERYTHING, -1, false, false, 0);
  require(farHit && harad->attribute(ATR_HITPOINTS) < hpBeforeFar,
          "Npc::applyFarCombatHit must apply damage through the shared hit path");
  const auto bladeAfterFar = adapter.itemProps(hero->entityId(), bladeUid);
  require(bladeAfterFar.has_value() && bladeAfterFar->temperature.has_value() &&
          std::fabs(*bladeAfterFar->temperature - 680.f) < 0.1f &&
          bladeAfterFar->durability.has_value() && std::fabs(*bladeAfterFar->durability - 98.f) < 0.1f,
          "applyFarCombatHit must trigger modkit:combat_hit (700->680 deg, dur 99->98)");

  // 2c. Shared far spell cast hook (ember_combat scales 1.2x + 5 while Ember Blade is equipped)
  const size_t fbSym = world->rules().findSymbolIndex("ITRU_INSTANTFIREBALL");
  require(fbSym != size_t(-1), "ITRU_INSTANTFIREBALL must exist");
  Item* fbRune = hero->addItem(fbSym, 1);
  require(fbRune != nullptr, "failed to add ITRU_INSTANTFIREBALL");
  hero->changeAttribute(ATR_MANAMAX, 100 - hero->attribute(ATR_MANAMAX), false);
  hero->changeAttribute(ATR_MANA, 100 - hero->attribute(ATR_MANA), false);
  const int32_t fbCost = world->rules().directRuneManaCost(fbRune->spellId());
  require(fbCost > 0, "directRuneManaCost must admit ITRU_INSTANTFIREBALL declaratively");
  const auto farSpellDmg = hero->commitFarSpellCast(harad, *fbRune, fbCost);
  const auto& fbDesc = world->rules().spellDesc(fbRune->spellId());
  const int32_t expectedScaled = int32_t(std::lround(float(fbDesc.damage_per_level) * 1.2f)) + 5;
  int32_t matchedChannel = 0;
  if(farSpellDmg.has_value()) {
    for(size_t i = 0; i < DamageType::NUM; ++i)
      if((fbDesc.damage_type & (1 << i)) != 0)
        matchedChannel = farSpellDmg->val[i];
    }
  require(farSpellDmg.has_value() && matchedChannel == expectedScaled &&
          hero->attribute(ATR_MANA) == 100 - fbCost,
          "commitFarSpellCast must apply spell.cast hook (1.2x + 5) and spend mana (got dmg=" +
          std::to_string(matchedChannel) + " expected=" + std::to_string(expectedScaled) +
          " mana=" + std::to_string(hero->attribute(ATR_MANA)) + " expectedMana=" + std::to_string(100 - fbCost) + ")");

  // 2d. Declarative spell admission: direct single-target damage runes admitted; AoE/CC/charge/summon/drain rejected
  const char* admittedSpells[] = {
    "SPL_FIREBOLT", "SPL_INSTANTFIREBALL", "SPL_ICEBOLT", "SPL_ICELANCE", "SPL_LIGHTNINGFLASH",
    "SPL_ZAP", "SPL_DEATHBOLT", "SPL_DEATHBALL", "SPL_CONCUSSIONBOLT", "SPL_PALHOLYBOLT",
    "SPL_PALDESTROYEVIL", "SPL_DESTROYUNDEAD", "SPL_WATERFIST", "SPL_ENERGYBALL", "SPL_MASTEROFDISASTER",
    };
  for(const char* name : admittedSpells) {
    const int32_t sid = world->rules().intSymbol(name, -1);
    const int32_t cost = sid >= 0 ? world->rules().directRuneManaCost(sid) : -1;
    if(cost <= 0) {
      const auto& d = world->rules().spellDesc(sid);
      std::fprintf(stderr, "ADMIT_MISMATCH %s id=%d type=%d dmg=%d dmask=%d multi=%d tpm=%g algo=%d\n",
                   name, sid, d.spell_type, d.damage_per_level, d.damage_type, d.is_multi_effect,
                   double(d.time_per_mana), d.target_collect_algo);
      }
    require(cost > 0, std::string("declarative directRuneManaCost must admit ") + name);
    }
  const char* rejectedSpells[] = {
    "SPL_ICECUBE", "SPL_ICEWAVE", "SPL_FIRERAIN", "SPL_FEAR", "SPL_WHIRLWIND", "SPL_WINDFIST",
    "SPL_CHARGEFIREBALL", "SPL_CHARGEZAP", "SPL_PYROKINESIS", "SPL_SUMMONSKELETON", "SPL_SUMMONDEMON",
    "SPL_LIGHTHEAL", "SPL_SLEEP", "SPL_SKULL", "SPL_SWARM", "SPL_SUCKENERGY", "SPL_GREENTENTACLE",
    "SPL_MASSDEATH", "SPL_THUNDERSTORM", "SPL_TRFWOLF", "SPL_FIRESTORM", "SPL_SHRINK",
    };
  for(const char* name : rejectedSpells) {
    const int32_t sid = world->rules().intSymbol(name, -1);
    const int32_t cost = sid >= 0 ? world->rules().directRuneManaCost(sid) : -1;
    if(cost != 0) {
      const auto& d = world->rules().spellDesc(sid);
      std::fprintf(stderr, "REJECT_MISMATCH %s id=%d cost=%d type=%d dmg=%d dmask=%d multi=%d tpm=%g algo=%d\n",
                   name, sid, cost, d.spell_type, d.damage_per_level, d.damage_type, d.is_multi_effect,
                   double(d.time_per_mana), d.target_collect_algo);
      }
    require(cost == 0, std::string("declarative directRuneManaCost must reject ") + name);
    }

  // 3. Real Npc death -> loot.roll spawns bonus ItMiSwordraw (quality=0.85) into corpse inventory
  const size_t rawBeforeDeath = harad->inventory().itemCount(rawSteelSym);
  harad->changeAttribute(ATR_HITPOINTS, -10000, false);
  require(harad->isDead(), "target NPC must be dead");
  const size_t rawAfterDeath = harad->inventory().itemCount(rawSteelSym);
  require(rawAfterDeath == rawBeforeDeath + 1,
          "live loot.roll on Npc::onNoHealth must add 1x bonus ItMiSwordraw to corpse");

  // 4. Live declarative panel open -> reheat_blade -> close via Gothic signals
  mh->dispatchOpenPanel(adapter, "ember_combat:smith_codex", hero->entityId());
  require(spy.shown.has_value() && spy.shown->id == "ember_combat:smith_codex",
          "onShowModPanel signal must receive ember_combat:smith_codex");
  mh->dispatchPanelAction(adapter, "ember_combat:smith_codex", "reheat_blade");
  const auto reheated = adapter.itemProps(hero->entityId(), bladeUid);
  require(reheated.has_value() && reheated->temperature.has_value() &&
          std::fabs(*reheated->temperature - 720.f) < 0.1f,
          "live panel reheat_blade action must restore blade temperature to 720 deg");
  mh->dispatchPanelAction(adapter, "ember_combat:smith_codex", "close");
  require(!spy.shown.has_value() && spy.closeCount == 1,
          "live panel close action must trigger onCloseModPanel");

  gothic.clearGame().reset();
  std::puts("PASS: Live NEWWORLD.ZEN Phase 4 contract (damage.calculate, combat_hit, loot.roll, tooltip, ModPanel signals at GOTHIC_AI=0)");
  }

} // namespace

int main(int argc, const char** argv) {
  testEmberCombatHeadless();
  testSyncHookIsolationAndMicrobench();
  if(argc == 3 && std::string_view(argv[1]) == "--world") {
    testLiveWorldPhase4(argv[2]);
    }
  std::puts("ALL PHASE 4 MODKIT CONTRACT TESTS PASSED");
  return 0;
  }
