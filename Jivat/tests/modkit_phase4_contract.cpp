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

#ifdef INVENTORY_NETWORK
#include "inventory_network.h"
#endif
#include "commandline.h"
#include "game/gamerules.h"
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

// One shared chest represented by a stock-holding actor in the headless world.
// Only the server maps authenticated participants to actors and target handles.
void testSharedPickupRetry() {
  const auto dir = repoRoot() / "Jivat/tests/inventory";
  constexpr auto item = "gothic:itmw_1h_sword_01";
  std::string err;
  std::vector<std::string> warnings;
  auto load = [&](modkit::ModHost& host, modkit::ContentRegistry& reg) {
    ItemRecord sword{};
    sword.name = "Sword";
    require(reg.registerStockItem(item, 1001, sword, err), err);
    require(host.loadFromDirectory(dir, reg, warnings, err), err);
    };
  modkit::ContentRegistry reg;
  modkit::ModHost host;
  load(host, reg);
  modkit::HeadlessWorldAdapter world(reg);
  const auto chest = world.addActor("SHARED_CHEST");
  const auto first = world.addActor("FIRST", true);
  const auto second = world.addActor("SECOND");
  modkit::ItemInstanceProps props;
  props.unique = true;
  props.custom["serial"] = std::string("blade-17");
  world.giveItem(chest, item, 1, props);
  world.modifyGold(first, 10);
  world.modifyGold(second, 50);

  bool locked = false;
  bool online[] = {true,true};
  auto serialOf = [&](modkit::EntityId source) -> std::string {
    for(const auto& stack:world.findActor(source)->inventory) {
      if(stack.canonicalId!=item || !stack.props || !stack.props->unique)
        continue;
      const auto it = stack.props->custom.find("serial");
      if(it!=stack.props->custom.end() && std::holds_alternative<std::string>(it->second))
        return std::get<std::string>(it->second);
      }
    return {};
    };
  auto command = [&](modkit::ModHost& server, uint32_t id, const std::string& request) -> std::string {
    if(id<1 || id>2 || !online[id-1])
      return "denied";
    const auto actor = id==1 ? first : second;
    const auto peer = id==1 ? second : first;
    if(request=="self")
      return std::to_string(world.itemCount(actor,item)) + "/" + std::to_string(world.goldCount(actor)) + "/" + serialOf(actor);
    // The scenario uses a one-byte sequence and a closed set of operations.
    if(request.size()<3 || request[0]<'1' || request[0]>'9' || request[1]!='/')
      return "invalid";
    const auto action = request.substr(2);
    const bool container = action=="open" || action=="take";
    const bool buy = action.size()==5 && action.starts_with("buy:") && action[4]>='1' && action[4]<='9';
    if(!container && !buy && action!="offer")
      return "invalid";
    const auto* a = world.findActor(actor);
    const auto* target = world.findActor(container ? chest : peer);
    const auto serial = serialOf(container ? chest : (buy ? peer : actor));
    const auto dx = a->pose.x-target->pose.x;
    const auto dy = a->pose.y-target->pose.y;
    const auto dz = a->pose.z-target->pose.z;
    server.stateStore().erase("pickup", "reply");
    server.emitEvent(world, {"pickup:command", {
      {"participant",int64_t(id)}, {"sequence",int64_t(request[0]-'0')}, {"action",action},
      {"actor",int64_t(actor.raw)}, {"chest",int64_t(chest.raw)}, {"peer",int64_t(peer.raw)},
      {"alive",!a->dead && !a->unconscious && !target->dead && !target->unconscious},
      {"peer_online",online[2-id]}, {"distance2",double(dx*dx+dy*dy+dz*dz)},
      {"access",a->guild==target->guild}, {"locked",locked}, {"serial",serial}
      }});
    const auto reply = server.stateStore().get("pickup", "reply");
    require(reply.has_value(), "missing inventory receipt for " + request);
    return std::get<std::string>(*reply);
    };

  world.findActor(first)->pose.x = 201;
  require(command(host,1,"6/open")=="far", "out of reach");
  world.findActor(first)->pose.x = 100;
  world.findActor(first)->guild = 1;
  require(command(host,1,"7/open")=="denied", "access check");
  world.findActor(first)->guild = 0;
  locked = true;
  require(command(host,1,"8/open")=="locked", "locked chest");
  locked = false;
  require(command(host,1,"9/take")=="closed", "pickup without opening");
  world.findActor(second)->unconscious = true;
  require(command(host,2,"7/open")=="inactive", "incapacitated actor");
  world.findActor(second)->unconscious = false;
  require(command(host,2,"1/self:1")=="invalid", "foreign inventory selector");
#ifdef INVENTORY_NETWORK
  InventoryLink link;
  auto handle = [&](uint32_t id,const std::string& req) { return command(host,id,req); };
  auto leave = [&](uint32_t id) {
    link.disconnect(id);
    online[id-1] = false;
    host.emitEvent(world, {"pickup:leave", {{"participant",int64_t(id)},
                    {"actor",int64_t(id==1 ? first.raw : second.raw)}}});
    };
  auto join = [&](uint32_t id) {
    link.reconnect(id);
    online[id-1] = true;
    };
  auto record = [&](const char* stage, int expectedSeller) {
    host.stateStore().erase("pickup","seller");
    host.emitEvent(world, {"pickup:inspect",{}});
    const auto lease = host.stateStore().get("pickup","seller");
    require(lease.has_value(), "missing reservation observation");
    const auto owner = std::get<int64_t>(*lease);
    const int seller = owner==0 ? 0 : (owner==int64_t(first.raw) ? 1 : 2);
    require(seller==expectedSeller, "wrong reservation");
    const auto c = world.itemCount(chest,item), a = world.itemCount(first,item), b = world.itemCount(second,item);
    const auto x = world.goldCount(first), y = world.goldCount(second);
    require(c+a+b==1 && x+y==60, "item or gold conservation");
    const auto& stack = world.findActor(c ? chest : (a ? first : second))->inventory.at(0);
    require(stack.props && stack.props->unique && stack.props->custom==props.custom, "lost sword identity");
    std::cout << "M8 " << stage << " " << c << " " << a << " " << b << " " << x << " " << y << " " << seller << std::endl;
    };
  using Batch = std::array<std::string,3>;
  record("start",0);
  require(link.round({"1/open","1/open","1/open"},handle)==Batch{"opened","opened","denied"}, "shared open");
  record("open",0);
  const Batch take{"2/take","2/take","2/take"};
  require(link.round(take,handle)==Batch{"taken","empty","denied"}, "simultaneous pickup");
  require(link.round({"self","self","self"},handle)==Batch{"1/10/blade-17","0/50/","denied"}, "pickup balances");
  record("take",0);
  require(link.round(take,handle)==Batch{"taken","empty","denied"}, "pickup replay");
  require(link.round({"2/open","self","self"},handle)==Batch{"conflict","0/50/","denied"}, "sequence conflict");
  record("repeat",0);
#else
  for(uint32_t id:{1u,2u})
    require(command(host,id,"1/open")=="opened", "shared open");
  require(command(host,1,"2/take")=="taken" && command(host,2,"2/take")=="empty", "simultaneous pickup");
#endif
  require(world.itemCount(chest,item)==0 && world.itemCount(first,item)==1 && world.itemCount(second,item)==0,
          "only one participant may receive the last item");

  // Restore both ledgers and retry against a restocked chest. Neither result may change.
  modkit::ContentRegistry restoredRegistry;
  modkit::ModHost restored;
  load(restored,restoredRegistry);
  require(restored.stateStore().deserializeModJson("pickup", host.stateStore().serializeModJson("pickup"), err), err);
  require(restored.stateStore().deserializeOnceJson(host.stateStore().serializeOnceJson(), err), err);
  // Reopen on the original world with a fresh sequence. The two old requests must bypass today's state.
  auto refill = props;
  refill.custom["serial"] = std::string("blade-18");
  world.giveItem(chest,item,1,refill);
  for(uint32_t id:{1u,2u})
    require(command(restored,id,"5/open")=="opened", "reopen after restore");
  require(command(restored,2,"2/take")=="empty" && command(restored,1,"2/take")=="taken", "persisted replies");
  require(world.itemCount(chest,item)==1 && world.itemCount(first,item)==1 && world.itemCount(second,item)==0,
          "replaying a pickup must not consume the restocked item");
  require(world.consumeItem(chest,item,1,std::nullopt,std::nullopt), "remove restock");
#ifdef INVENTORY_NETWORK
  require(link.round({"3/offer","",""},handle)[0]=="reserved", "reserve sword");
  record("reserve",1);
  const auto uid = world.findActor(first)->inventory.at(0).uid;
  require(world.setItemProps(first,uid,refill), "replace offered sword");
  require(link.round({"","6/buy:3",""},handle)[1]=="changed", "reservation must bind the exact sword");
  require(world.setItemProps(first,uid,props), "restore offered sword");
  leave(1);
  record("disconnect",0);
  join(1);
  require(link.round({"3/offer","3/buy:3",""},handle)==Batch{"reserved","expired",""}, "expired reservation");
  require(link.round({"4/offer","",""},handle)[0]=="reserved", "reserve after disconnect");
  world.findActor(second)->pose.x = 400;
  require(link.round({"","8/buy:4",""},handle)[1]=="far", "check distance again at acceptance");
  world.findActor(second)->pose.x = 0;
  require(link.round({"","4/buy:4",""},[&](uint32_t id,const std::string& request) {
    require(handle(id,request)=="sold", "trade commit");
    return std::string{};
    })==Batch{}, "lost trade acknowledgement");
  record("trade",0);
  leave(2);
  join(2);
  require(link.round({"","4/buy:4",""},handle)[1]=="sold", "lost reply after reconnect");
  record("reconnect",0);
  require(link.round({"self","self","self"},handle)==Batch{"0/30/","1/30/blade-17","denied"}, "private balances");
  record("private",0);
#endif
  std::puts("PASS: shared pickup and persisted receipts after lost replies");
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
    f << R"({"id":"a_rogue","version":"1.0.0","sdk_api":"^4.0","state_schema":1})";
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
    f << R"({"id":"b_good","version":"1.0.0","sdk_api":"^4.0","state_schema":1,"load_after":["a_rogue"]})";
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

void testProtectedPhase4ArgsAndMetamethodResults() {
  const auto tmpDir = std::filesystem::temp_directory_path() / "gothic_modkit_phase4_protected";
  std::error_code ec;
  std::filesystem::remove_all(tmpDir, ec);
  const auto trickyDir = tmpDir / "a_tricky";
  const auto cleanDir  = tmpDir / "b_clean";
  std::filesystem::create_directories(trickyDir / "scripts");
  std::filesystem::create_directories(cleanDir / "scripts");

  {
    std::ofstream f(trickyDir / "mod.json");
    f << R"({"id":"a_tricky","version":"1.0.0","sdk_api":"^4.0","state_schema":1})";
  }
  {
    std::ofstream f(trickyDir / "scripts" / "main.luau");
    f << R"(
local valid, why = pcall(ui.register_panel, { id = "bad_label", title = string.char(255) })
assert(not valid and string.find(why, "UTF-8", 1, true))
assert(ui.register_panel({ id = "unicode_label", title = "Ёж — «Ł» 🙂" }))

local badKey = string.char(255)
local key = "label" .. string.char(0) .. "ёж"
assert(not pcall(state.set, badKey, 1))
assert(not pcall(log.info, badKey) and not pcall(log.warn, badKey))
events.on("test:error_text", function() error("Ёж" .. badKey .. "🙂") end)
events.on("test:state_keys", function()
  state.set("label", 3)
  assert(world.transaction(function(tx)
    assert(not pcall(tx.set_state, tx, badKey, 2))
    assert(not pcall(tx.once, tx, badKey, function() end))
    assert(not pcall(tx.emit_event, tx, "test:labels", {[badKey] = 1}))
    tx:once(key, function() tx:set_state(key, 4) end)
    tx:emit_event("test:labels", {label = 5, [key] = 6})
  end))
end)
events.on("test:labels", function(labels)
  assert(labels.label == 5 and labels[key] == 6)
  state.set("delivered", true)
end)

hooks.register("damage.calculate", function(ctx)
  if ctx.weapon_id == "hang_mt" then
    return setmetatable({}, { __index = function() while true do end end })
  elseif ctx.weapon_id == "err_mt" then
    return setmetatable({ damage = 42 }, { __index = function() error("escaped_index") end })
  elseif ctx.weapon_id == "bad_types" then
    return { damage = "99", critical = "yes" }
  elseif ctx.weapon_id == "nan_val" then
    return { damage = 0 / 0 }
  end
  return { damage = ctx.current_damage + 5 }
end)

hooks.register("spell.cast", function(ctx)
  if ctx.spell_id == 1 then
    return setmetatable({}, { __index = function() while true do end end })
  elseif ctx.spell_id == 2 then
    return setmetatable({ bonus_damage = 11 }, { __index = function() error("escaped_spell") end })
  end
  return { damage_scale = 2.0 }
end)

hooks.register("loot.roll", function(ctx)
  if ctx.victim_symbol == "HANG" then
    return setmetatable({
      setmetatable({ item = "gothic:itmiswordraw" }, { __index = function() while true do end end })
    }, { __index = function() while true do end end })
  elseif ctx.victim_symbol == "ERR" then
    return {
      setmetatable({
        item = "gothic:itmiswordraw",
        props = setmetatable({ quality = 0.5 }, { __index = function() error("escaped_props") end }),
      }, { __index = function() error("escaped_loot") end })
    }
  end
  return {}
end)

hooks.register("item.tooltip", function(_ctx)
  return setmetatable({
    setmetatable({ label = "Raw", value = "Ёж — «Ł» 🙂" }, { __index = function() while true do end end })
  }, { __index = function() error("escaped_tip") end })
end)
)";
  }
  {
    std::ofstream f(cleanDir / "mod.json");
    f << R"({"id":"b_clean","version":"1.0.0","sdk_api":"^4.0","state_schema":1,"load_after":["a_tricky"]})";
  }
  {
    std::ofstream f(cleanDir / "scripts" / "main.luau");
    f << R"(
hooks.register("damage.calculate", function(ctx)
  return ctx.current_damage + 3
end)
)";
  }

  modkit::ContentRegistry reg;
  std::string err;
  ItemRecord rawSteel{};
  rawSteel.name  = "Raw Steel";
  rawSteel.value = 30;
  require(reg.registerStockItem("gothic:itmiswordraw", 1001, rawSteel, err), err);

  modkit::ModHostConfig cfg;
  cfg.memoryLimitBytes     = 1024u * 1024u; // 1 MiB cap per mod
  cfg.syncHookBudgetUs     = 2000u;
  cfg.cpuBudgetUs          = 5000u;
  cfg.quarantineFaultLimit = 10;
  modkit::ModHost host(cfg);
  std::vector<std::string> warnings;
  require(host.loadFromDirectory(tmpDir, reg, warnings, err), "load phase4 protected test mods: " + err);

  auto faultCountOf = [&](std::string_view id) -> uint32_t {
    for(const auto& st : host.statuses())
      if(st.id == id)
        return st.faultCount;
    require(false, "missing mod status");
    return 0;
    };

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero   = world.addActor("PC_HERO", true);
  const auto target = world.addActor("BDT_1", false);

  host.emitEvent(world, {"test:state_keys", {}});
  modkit::ModStateStore restored;
  const std::string key = std::string("label\0", 6) + "ёж";
  require(restored.deserializeModJson("a_tricky", host.stateStore().serializeModJson("a_tricky"), err), err);
  require(restored.deserializeOnceJson(host.stateStore().serializeOnceJson(), err), err);
  require(restored.get("a_tricky", "label") == modkit::ItemPropValue(int64_t(3)) &&
          restored.get("a_tricky", key) == modkit::ItemPropValue(int64_t(4)) &&
          restored.get("a_tricky", "delivered") == modkit::ItemPropValue(true) &&
          restored.hasOnceKey("a_tricky", key) && !restored.hasOnceKey("a_tricky", "label"),
          "Luau and saved JSON must preserve distinct UTF-8 keys containing NUL");

  // 1. damage.calculate: malicious __index (infinite loop + error) and bad types
  modkit::DamageHookInput dmgIn;
  dmgIn.attacker       = hero;
  dmgIn.attackerSymbol = "PC_HERO";
  dmgIn.victim         = target;
  dmgIn.victimSymbol   = "BDT_1";
  dmgIn.kind           = "melee";
  dmgIn.baseDamage     = 20;

  dmgIn.weaponId = "hang_mt";
  const auto t0 = std::chrono::steady_clock::now();
  const auto dHang = host.evaluateDamageCalculate(world, dmgIn);
  const auto dtHangUs = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - t0).count();
  require(dHang.damage == 23 && !dHang.critical && dtHangUs < 50000,
          "damage.calculate hang_mt must not invoke __index (base 20 + b_clean 3 = 23)");

  dmgIn.weaponId = "err_mt";
  const auto dErr = host.evaluateDamageCalculate(world, dmgIn);
  require(dErr.damage == 45 && !dErr.critical,
          "damage.calculate err_mt must read raw damage=42 + b_clean 3 = 45 without invoking __index");

  dmgIn.weaponId = "bad_types";
  const auto dBad = host.evaluateDamageCalculate(world, dmgIn);
  require(dBad.damage == 23 && !dBad.critical,
          "damage.calculate must ignore non-number/non-boolean fields (strict lua_type)");

  dmgIn.weaponId = "nan_val";
  const auto dNan = host.evaluateDamageCalculate(world, dmgIn);
  require(dNan.damage == 23, "damage.calculate must ignore NaN damage");
  require(faultCountOf("a_tricky") == 0, "metamethod tables must not trigger faults under raw access");

  // 2. damage.calculate: OOM during context preparation -> isolated, sibling runs, next call recovers
  dmgIn.weaponId = std::string(1536u * 1024u, 'W');
  const auto dOom = host.evaluateDamageCalculate(world, dmgIn);
  require(dOom.damage == 20, "both mods fail on 1.5 MiB weapon_id (> 1 MiB cap) leaving baseDamage=20 intact");
  require(faultCountOf("a_tricky") == 1 && faultCountOf("b_clean") == 1,
          "OOM during damage.calculate arg prep must be recorded as fault on affected mods");

  dmgIn.weaponId = "normal_sword";
  const auto dOk = host.evaluateDamageCalculate(world, dmgIn);
  require(dOk.damage == 28, "next valid damage.calculate after OOM must succeed (20 + 5 + 3 = 28)");

  // 3. spell.cast: malicious __index + OOM during arg prep + recovery
  modkit::SpellCastHookInput splIn;
  splIn.caster       = hero;
  splIn.casterSymbol = "PC_HERO";
  splIn.spellId      = 1;
  const auto sHang = host.evaluateSpellCast(world, splIn);
  require(!sHang.cancelled && std::fabs(sHang.damageScale - 1.f) < 1e-4f && sHang.bonusDamage == 0,
          "spell.cast infinite __index must leave defaults untouched");

  splIn.spellId = 2;
  const auto sErr = host.evaluateSpellCast(world, splIn);
  require(!sErr.cancelled && sErr.bonusDamage == 11,
          "spell.cast throwing __index must read raw bonus_damage=11 without throwing");

  splIn.spellId     = 3;
  splIn.spellItemId = std::string(1536u * 1024u, 'S');
  const auto sOom = host.evaluateSpellCast(world, splIn);
  require(!sOom.cancelled && std::fabs(sOom.damageScale - 1.f) < 1e-4f && sOom.bonusDamage == 0,
          "spell.cast OOM during context prep must return defaults");
  require(faultCountOf("a_tricky") == 2, "spell.cast OOM must record fault #2");

  splIn.spellItemId = "gothic:itru_firebolt";
  const auto sOk = host.evaluateSpellCast(world, splIn);
  require(std::fabs(sOk.damageScale - 2.f) < 1e-4f, "next valid spell.cast after OOM must apply scale 2.0");

  // 4. loot.roll: malicious __index (outer, entry, props) + OOM during arg prep
  modkit::LootRollInput lootIn;
  lootIn.victim       = target;
  lootIn.killer       = hero;
  lootIn.killerSymbol = "PC_HERO";
  lootIn.isMonster    = true;

  lootIn.victimSymbol = "HANG";
  const auto lHang = host.evaluateLootRoll(world, lootIn);
  require(lHang.size() == 1 && lHang[0].itemId == "gothic:itmiswordraw" && lHang[0].count == 1,
          "loot.roll infinite __index must decode raw entry without hanging");

  lootIn.victimSymbol = "ERR";
  const auto lErr = host.evaluateLootRoll(world, lootIn);
  require(lErr.size() == 1 && lErr[0].props.has_value() && lErr[0].props->quality.has_value() &&
          std::fabs(*lErr[0].props->quality - 0.5f) < 1e-4f,
          "loot.roll throwing __index must decode raw props without throwing");

  lootIn.victimSymbol = std::string(1536u * 1024u, 'L');
  const auto lOom = host.evaluateLootRoll(world, lootIn);
  require(lOom.empty() && faultCountOf("a_tricky") == 3,
          "loot.roll OOM during context prep must isolate cleanly and return empty");

  // 5. item.tooltip: malicious __index + OOM via item props + recovery
  const auto rawUid = world.giveItem(hero, "gothic:itmiswordraw", 1, std::nullopt);
  const auto tipOk = host.evaluateItemTooltip(world, hero, rawUid);
  require(tipOk.size() == 1 && tipOk[0].label == "Raw" && tipOk[0].value == "Ёж — «Ł» 🙂",
          "item.tooltip malicious __index must decode raw label/value without hanging or throwing");

  modkit::ItemInstanceProps hugeProps;
  hugeProps.custom["blob"] = std::string(1536u * 1024u, 'T');
  const auto hugeTipUid = world.giveItem(hero, "gothic:itmiswordraw", 1, hugeProps);
  const auto tipOom = host.evaluateItemTooltip(world, hero, hugeTipUid);
  require(tipOom.empty() && faultCountOf("a_tricky") == 4,
          "item.tooltip OOM during props push must isolate cleanly");

  const auto tipRec = host.evaluateItemTooltip(world, hero, rawUid);
  require(tipRec.size() == 1 && tipRec[0].label == "Raw",
          "next valid item.tooltip after OOM must succeed");

  host.emitEvent(world, {"test:error_text", {}});
  bool hasDiagnostic = false;
  for(const auto& st : host.statuses())
    if(st.id == "a_tricky")
      hasDiagnostic = st.lastError.ends_with("Ёж�🙂");
  require(hasDiagnostic, "Luau error text must preserve Unicode around an invalid byte");

  std::filesystem::remove_all(tmpDir, ec);
  std::puts("PASS: Phase 4 protected args/results (OOM + malicious __index across all 4 hooks)");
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

void testSmallHookListSpillAndOrder() {
  const auto tmpDir = std::filesystem::temp_directory_path() / "gothic_modkit_phase4_spill";
  std::error_code ec;
  std::filesystem::remove_all(tmpDir, ec);
  const auto modADir = tmpDir / "a_spill";
  const auto modBDir = tmpDir / "b_spill";
  std::filesystem::create_directories(modADir / "scripts");
  std::filesystem::create_directories(modBDir / "scripts");

  {
    std::ofstream f(modADir / "mod.json");
    f << R"({"id":"a_spill","version":"1.0.0","sdk_api":"^4.0","state_schema":1})";
  }
  {
    std::ofstream f(modADir / "scripts" / "main.luau");
    f << R"(
hooks.register("damage.calculate", function(ctx) return { damage = ctx.current_damage * 3 + 1 } end)
hooks.register("damage.calculate", function(ctx) return { damage = ctx.current_damage * 3 + 2 } end)
hooks.register("damage.calculate", function(ctx) return { damage = ctx.current_damage * 3 + 0 } end)
hooks.register("damage.calculate", "w_iron", function(ctx) return { damage = ctx.current_damage * 3 + 0 } end)
hooks.register("damage.calculate", "w_iron", function(ctx) return { damage = ctx.current_damage * 3 + 1 } end)
hooks.register("damage.calculate", "melee",  function(ctx) return { damage = ctx.current_damage * 3 + 1 } end)
)";
  }
  {
    std::ofstream f(modBDir / "mod.json");
    f << R"({"id":"b_spill","version":"1.0.0","sdk_api":"^4.0","state_schema":1})";
  }
  {
    std::ofstream f(modBDir / "scripts" / "main.luau");
    f << R"(
hooks.register("damage.calculate", function(ctx) return { damage = ctx.current_damage * 3 + 1 } end)
hooks.register("damage.calculate", function(ctx) return { damage = ctx.current_damage * 3 + 2 } end)
hooks.register("damage.calculate", "PC_HERO", function(ctx) return { damage = ctx.current_damage * 3 + 2 } end)
hooks.register("damage.calculate", "PC_HERO", function(ctx) return { damage = ctx.current_damage * 3 + 0 } end)
)";
  }

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(tmpDir, reg, warnings, err), "load spill mods failed: " + err);

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero   = world.addActor("PC_HERO", true);
  const auto target = world.addActor("BDT_1", false);

  // 10 matching hooks (> SmallHookList::InlineCap=8) must spill cleanly and execute in exact order:
  // 5 catch-all (a1,a2,a3,b4,b5) then by-key (w_iron: a6,a7; PC_HERO: b8,b9; melee: a10).
  modkit::DamageHookInput in;
  in.attacker       = hero;
  in.attackerSymbol = "PC_HERO";
  in.victim         = target;
  in.victimSymbol   = "BDT_1";
  in.weaponId       = "w_iron";
  in.kind           = "melee";
  in.baseDamage     = 1;
  const auto res = host.evaluateDamageCalculate(world, in);
  require(res.modified && res.damage == 93115,
          "10-hook SmallHookList spill order mismatch: got " + std::to_string(res.damage));

  // Duplicate lookup keys (weaponId == kind == "melee") must not run the targeted hook twice.
  in.weaponId = "melee";
  // Expected: 5 catch-all (383) -> melee a10 (383*3+1=1150) -> PC_HERO b8,b9 (1150*3+2=3452, 3452*3+0=10356).
  const auto dedupRes = host.evaluateDamageCalculate(world, in);
  require(dedupRes.modified && dedupRes.damage == 10356,
          "duplicate target key dedup mismatch: got " + std::to_string(dedupRes.damage));

  std::puts("PASS: Phase 4 SmallHookList >8 spill order & duplicate-key deduplication");
  std::filesystem::remove_all(tmpDir, ec);
  }

} // namespace

int main(int argc, const char** argv) {
  testEmberCombatHeadless();
  testSharedPickupRetry();
  testSyncHookIsolationAndMicrobench();
  testProtectedPhase4ArgsAndMetamethodResults();
  testSmallHookListSpillAndOrder();
  if(argc == 3 && std::string_view(argv[1]) == "--world") {
    testLiveWorldPhase4(argv[2]);
    }
  std::puts("ALL PHASE 4 MODKIT CONTRACT TESTS PASSED");
  return 0;
  }
