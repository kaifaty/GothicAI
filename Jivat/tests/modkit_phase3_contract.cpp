// Modkit Phase 3 Contract Tests:
//   1. Autonomous headless tests (no GPU / no Gothic II install required):
//      - `base_gothic` baseline factions + 4 example mods (`ember_smithing`, `guild_renown`,
//        `faulty_listener`, `forge_trial`) load deterministically.
//      - Full `forge_trial` quest campaign with 0 C++ edits: dialog gating (`requires_quest` +
//        `dialog.can_show` hook), dialog execution, cross-mod craft listener, journal entries,
//        XP/gold rewards, faction reputation, AI facts (`tx:emit_fact`), and `tx:set_routine`.
//      - Save v58 round-trip of `mods/quests.json`, `mods/reputation.json`, `mods/facts.json`.
//   2. Optional live NEWWORLD.ZEN world contract (`--world <abs_game_dir>`, works at `GOTHIC_AI=0`):
//      - Native `GameScript::dialogChoices` & `GameScript::exec` run `forge_trial` dialogs on Harad
//        without an AI server, updating native `QuestLog`.
//      - `ModBridge::buildCatalogJson` and `ModBridge::buildFactJson` produce valid v66 JSON.
//      - Full v58 save/reload preserves native `QuestLog`, mod quests, reputation, and facts.

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/questlog.h"
#include "game/serialize.h"
#include "gamemusic.h"
#include "gothic.h"
#include "modbridge.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "physics/dynamicworld.h"
#include "savearchive.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <rapidjson/document.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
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

void testQuestCampaignHeadless(uint32_t partySize) {
  const auto modsDir = repoRoot() / "mods" / "examples";

  modkit::ContentRegistry reg;
  std::string err;
  ItemRecord rawSteel{};
  rawSteel.name = "Raw Steel";
  rawSteel.value = 30;
  require(reg.registerStockItem("gothic:itmiswordraw", 1001, rawSteel, err), err);

  modkit::ModHost host;
  std::vector<std::string> warnings;
  require(host.loadFromDirectory(modsDir, reg, warnings, err), "loadFromDirectory failed: " + err);
  require(host.manifests().size() >= 4, "expected at least 4 example mods including forge_trial");
  require(reg.findFaction("gothic:blacksmiths") != nullptr, "base_gothic must register gothic:blacksmiths");
  require(reg.findFaction("gothic:citizens") != nullptr, "base_gothic must register gothic:citizens");
  require(reg.findQuest("forge_trial:trial_of_embers") != nullptr, "forge_trial quest must be registered");
  require(reg.dialogsForNpc("VLK_412_HARAD").size() == 2, "Harad must have 2 forge_trial dialogs");

  modkit::HeadlessWorldAdapter world(reg);
  world.setGameTimeMs(5000);
  const auto hero  = world.addActor("PC_HERO", true);
  const auto harad = world.addActor("VLK_412_HARAD", false);
  const auto anvil = world.addStation("BSANVIL");
  world.giveItem(hero, "gothic:itmiswordraw", 4, std::nullopt);
  world.modifyGold(hero, 500);

  // 1. Before talking: only harad_offer is visible
  std::vector<modkit::ModDialogChoice> choices;
  host.collectDialogChoices(world, harad, "VLK_412_HARAD", false, choices);
  require(choices.size() == 1 && choices[0].dialogId == "forge_trial:harad_offer",
          "only forge_trial:harad_offer must be visible initially");

  // 2. Choose harad_offer -> starts quest, plays 2 lines, records npc-scoped fact
  require(host.execDialog(world, "forge_trial:harad_offer", hero, harad, "VLK_412_HARAD"),
          "execDialog harad_offer failed");
  require(world.dialogLog().size() == 2, "harad_offer must emit 2 dialog lines");
  const auto* qState = host.stateStore().questState("forge_trial:trial_of_embers");
  require(qState != nullptr && qState->status == modkit::QuestStatus::Running,
          "trial_of_embers must be running after harad_offer");
  require(qState->entries.size() == 1, "initial_entry must be recorded on quest_start");
  require(host.stateStore().hasFact("forge_trial:accepted"), "forge_trial:accepted fact must be recorded");
  if(partySize>0) {
    auto dispatch = [&](uint32_t player, modkit::EntityId actor, modkit::EntityId target,
                        const modkit::ModEvent& event) {
      modkit::ModHost::Participant ctx{player,7,actor,target,{},{}};
      host.emitEvent(world,event,0,&ctx);
      };
    const modkit::ModEvent lead{"forge_trial:lead",{}};
    const modkit::ModEvent escort{"forge_trial:plan",{{"plan",std::string("escort")}}};
    const modkit::ModEvent intercept{"forge_trial:plan",{{"plan",std::string("intercept")},{"player",int64_t(11)}}};
    const bool guard = partySize==2;
    const std::string choice = guard ? "escort" : "intercept";
    const std::string suggestion = guard ? "intercept" : "escort";
    auto read = [&](std::string_view scope, std::string_view key) {
      return host.stateStore().getScoped("forge_trial",scope,key);
      };
    dispatch(22,hero,anvil,lead);
    require(!read("world","leader"),"only Harad can offer the trial");
    dispatch(22,world.addActor("Bystander"),harad,lead);
    require(!read("world","leader"),"only the original speaker may claim the trial");
    dispatch(11,hero,harad,lead);
    const auto blade = host.craftRecipe(world,hero,anvil,"ember_smithing:forge_ember_blade");
    require(blade.ok && !host.stateStore().hasFact("forge_trial:blade_ready"),
            "Crafting must not restore the blade objective during the shipment");
    for(uint32_t i=2;i<=partySize;++i) {
      const auto companion = world.addActor("Companion"+std::to_string(i),false);
      dispatch(i*11,companion,harad,lead);
      dispatch(i*11,companion,harad,guard ? intercept : escort);
      require(read("player:"+std::to_string(i*11),"proposal")==modkit::ItemPropValue(suggestion),
              "each companion keeps a personal proposal");
      }
    require(!read("world","plan") && read("world","leader")==modkit::ItemPropValue(int64_t(11)),
            "companions cannot impersonate the speaker");
    dispatch(11,hero,harad,guard ? escort : intercept);
    dispatch(11,hero,harad,guard ? intercept : escort);
    const auto* journal = host.stateStore().questState("forge_trial:trial_of_embers");
    require(read("world","plan")==modkit::ItemPropValue(choice) &&
            journal && journal->entries.size()==3 && journal->entries.back().find(choice)!=std::string::npos,
            "only one shared route can be committed");
    modkit::ModStateStore restored;
    require(restored.deserializeModJson("forge_trial",host.stateStore().serializeModJson("forge_trial"),err),err);
    require(restored.getScoped("forge_trial","world","plan")==modkit::ItemPropValue(choice) &&
            restored.getScoped("forge_trial","player:22","proposal")==modkit::ItemPropValue(suggestion),
            "saved party decision must preserve personal disagreement");
    world.findActor(harad)->dead = true;
    host.dispatchNpcDeath(world,harad,"VLK_412_HARAD",hero,"PC_HERO");
    require(host.stateStore().questStatus("forge_trial:trial_of_embers")==modkit::QuestStatus::Failed,
            "Death of the smith must fail the active shipment");
    std::cout << "PASS: Harad shared decision for " << partySize << " players\n";
    return;
    }

  // 3. Before crafting Ember Blade: harad_turnin is hidden by dialog.can_show hook
  choices.clear();
  host.collectDialogChoices(world, harad, "VLK_412_HARAD", false, choices);
  require(choices.empty(), "harad_turnin must remain hidden until hero owns an Ember Blade");

  // 4. Forge Ember Blade -> cross-mod event appends journal entry + blade_ready fact
  world.setGameTimeMs(12000);
  const auto cr = host.craftRecipe(world, hero, anvil, "ember_smithing:forge_ember_blade");
  require(cr.ok, "crafting Ember Blade failed: " + cr.error);
  qState = host.stateStore().questState("forge_trial:trial_of_embers");
  require(qState != nullptr && qState->entries.size() == 2,
          "blade_forged cross-mod listener must append second journal entry");
  require(host.stateStore().hasFact("forge_trial:blade_ready"),
          "blade_forged cross-mod listener must emit forge_trial:blade_ready fact");

  // 5. Now harad_turnin becomes visible!
  choices.clear();
  host.collectDialogChoices(world, harad, "VLK_412_HARAD", false, choices);
  require(choices.size() == 1 && choices[0].dialogId == "forge_trial:harad_turnin",
          "harad_turnin must become visible once hero holds Ember Blade");

  // 6. Complete quest -> success, 3 entries, +350 XP, +150 gold, reputation +25/+10, global fact
  world.setGameTimeMs(18000);
  require(host.execDialog(world, "forge_trial:harad_turnin", hero, harad, "VLK_412_HARAD"),
          "execDialog harad_turnin failed");
  qState = host.stateStore().questState("forge_trial:trial_of_embers");
  require(qState != nullptr && qState->status == modkit::QuestStatus::Success && qState->entries.size() == 3,
          "trial_of_embers must reach status=success with 3 entries");
  require(world.findActor(hero)->xp == 600, "hero XP must be 250 (craft) + 350 (quest) = 600");
  require(world.goldCount(hero) == 650, "hero gold must be 500 + 150 = 650");
  require(host.stateStore().reputation("gothic:blacksmiths") == 25, "blacksmiths reputation must be 25");
  require(host.stateStore().reputation("gothic:citizens") == 10, "citizens reputation must be 10");
  require(host.stateStore().hasFact("forge_trial:completed"), "forge_trial:completed fact must be recorded");
  require(world.emittedFacts().size() >= 3, "adapter must receive all emitted ModFact notifications");

  // 7. Non-permanent dialogs stay hidden after completion
  choices.clear();
  host.collectDialogChoices(world, harad, "VLK_412_HARAD", false, choices);
  require(choices.empty(), "completed non-permanent dialogs must not reappear");

  // 8. Save v58 & reload into a fresh ModHost preserving quests, reputation and facts
  std::vector<uint8_t> archiveBytes;
  {
    Tempest::MemWriter wr{archiveBytes};
    SaveArchive fout{wr};
    host.save(fout);
  }
  modkit::ContentRegistry reg2;
  require(reg2.registerStockItem("gothic:itmiswordraw", 1001, rawSteel, err), err);
  modkit::ModHost host2;
  std::vector<std::string> warnings2;
  require(host2.loadFromDirectory(modsDir, reg2, warnings2, err), err);
  std::unordered_map<uint32_t, uint32_t> remap;
  std::vector<std::string> missing;
  {
    Tempest::MemReader rd{archiveBytes.data(), archiveBytes.size()};
    SaveArchive fin{rd};
    require(host2.load(fin, remap, missing, err), "reload failed: " + err);
  }
  const auto* rq = host2.stateStore().questState("forge_trial:trial_of_embers");
  require(rq != nullptr && rq->status == modkit::QuestStatus::Success && rq->entries.size() == 3,
          "reloaded quest state must keep status=success and 3 entries");
  require(host2.stateStore().reputation("gothic:blacksmiths") == 25 &&
          host2.stateStore().reputation("gothic:citizens") == 10,
          "reloaded reputations must match");
  require(host2.stateStore().hasFact("forge_trial:completed"),
          "reloaded facts must include forge_trial:completed");

  std::puts("PASS: Headless Phase 3 quest campaign (dialogs, quests, reputation, facts, v58 save/reload)");
  }

void testRoutineAndQueryBindingsHeadless() {
  const auto tmpDir = std::filesystem::temp_directory_path() / "gothic_modkit_phase3_routine";
  std::filesystem::remove_all(tmpDir);
  const auto modDir = tmpDir / "routine_mod";
  std::filesystem::create_directories(modDir / "scripts");

  {
    std::ofstream f(modDir / "mod.json");
    f << R"({"id":"routine_mod","version":"1.0.0","sdk_api":"^4.0","state_schema":1})";
  }
  {
    std::ofstream f(modDir / "scripts" / "main.luau");
    f << R"(
events.on("routine_mod:shift_harad", function(payload)
  local harad = query.npc_by_symbol("VLK_412_HARAD")
  if harad ~= nil and query.npc_symbol(harad) == "VLK_412_HARAD" then
    world.transaction(function(tx)
      tx:set_routine(harad, payload.routine)
    end)
  end
end)
)";
  }

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  require(host.loadFromDirectory(tmpDir, reg, warnings, err), "load routine_mod failed: " + err);

  modkit::HeadlessWorldAdapter world(reg);
  world.addActor("PC_HERO", true);
  const auto harad = world.addActor("VLK_412_HARAD", false);

  host.emitEvent(world, modkit::ModEvent{"routine_mod:shift_harad", {{"routine", std::string("TA_SMITH_NIGHT")}}});
  require(world.findActor(harad)->routine == "TA_SMITH_NIGHT",
          "tx:set_routine via query.npc_by_symbol must update NPC routine");

  std::filesystem::remove_all(tmpDir);
  std::puts("PASS: Headless Phase 3 tx:set_routine and query.npc_by_symbol/npc_symbol");
  }

void testEpisode(Gothic& gothic, uint32_t size) {
  const auto server = GameSession::Mode::Server;
  const std::string plan = size==2 ? "escort" : "intercept";
  const std::string rival = size==2 ? "intercept" : "escort";
  const uint32_t eligible = size==4 ? 3u : size;
  auto slot = [](uint32_t i) { return PlayerId(i+2); };
  auto player = [](uint32_t i) { return (i+1)*11u; };
  std::vector<uint32_t> routes(size);
  std::vector<modkit::EntityId> bodies(size);
  std::vector<int64_t> startGold(size);
  std::vector<uint8_t> bytes;
  gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN",nullptr,server));
  for(bool reload : {false,true}) {
    auto& session = *gothic.gameSession();
    auto& world = *session.world();
    auto& host = session.modHost();
    modkit::RealWorldAdapter adapter(world);
    auto symbol = [&](const char* name) {
      const auto id = world.rules().findSymbolIndex(name);
      require(id!=size_t(-1),std::string("Missing episode actor ")+name);
      return id;
      };
    auto* harad = world.findNpcByInstance(symbol("VLK_412_HARAD"));
    require(harad && !harad->isDead(),"Harad must be alive");
    const auto origin = harad->position();
    auto read = [&](std::string_view scope, std::string_view key) {
      return host.stateStore().getScoped("forge_trial",scope,key);
      };
    auto send = [&](uint32_t i, Npc& target, const modkit::ModEvent& event) {
      require(session.dispatchModEvent(routes[i],target.entityId(),event,[](uint32_t,const modkit::ModEvent&){}),
              "Missing episode route for "+event.name);
      };
    auto join = [&](uint32_t i) {
      auto* npc = world.addNpc(symbol("PC_HERO"),origin+Tempest::Vec3{100.f,0.f,100.f*float(i)});
      require(npc && world.assignPlayer(slot(i),*npc),"Cannot assign episode actor");
      routes[i] = session.bindInput(slot(i),player(i),7);
      require(routes[i]!=0,"Cannot bind episode actor");
      bodies[i] = npc->entityId();
      startGold[i] = adapter.goldCount(bodies[i]);
      };
    auto record = [&](const char* step, uint32_t expectedPaid, size_t expectedLoot) {
      uint32_t paid = 0;
      size_t loot = 0;
      int64_t trust[2] = {};
      for(uint32_t i=0;i<size;++i) {
        if(!bodies[i].valid())
          continue;
        const auto scope = "player:"+std::to_string(player(i));
        const auto amount = adapter.goldCount(bodies[i])-startGold[i];
        const bool got = read(scope,"paid")==modkit::ItemPropValue(true);
        require(got==(i<expectedPaid) && amount==(got ? 150 : 0),"Unexpected individual reward");
        if(got)
          ++paid;
        const auto value = read(scope,"trust");
        if(got)
          require(read(scope,"journal").has_value(),"Missing private journal after payment");
        if(expectedPaid>0 && i<eligible)
          require(value==modkit::ItemPropValue(int64_t(i==0 ? 10 : 5)),"Incorrect personal trust");
        if(i>=eligible)
          require(!value && !read(scope,"proposal"),"Late arrival affected the decision");
        if(i<2 && value)
          trust[i] = std::get<int64_t>(*value);
        const auto count = adapter.itemCount(bodies[i],"forge_trial:seal");
        require(count==(i==0 ? expectedLoot : 0),"Incorrect seal owner");
        loot += count;
        }
      if(!step)
        return;
      std::cout << "M11B size=" << size << " step=" << step << " route=" << plan
                << " paid=" << paid << " unique=" << loot << " hero=" << trust[0] << " ally=" << trust[1] << std::endl;
      };
    auto reward = [&] {
      for(uint32_t i=0;i<size;++i) {
        send(i,*harad,{"forge_trial:reward",{}});
        send(i,*harad,{"forge_trial:reward",{}});
        }
      };
    if(!reload) {
      for(uint32_t i=0;i<eligible;++i)
        join(i);
      auto* hero = world.player(slot(0));
      require(host.execDialog(adapter,"forge_trial:harad_offer",bodies[0],harad->entityId(),"VLK_412_HARAD"),
              "Harad's offer failed");
      send(0,*harad,{"forge_trial:lead",{}});
      require(read("world","leader")==modkit::ItemPropValue(int64_t(11)),"Missing episode leader");
      record("dialog",0,0);
      for(uint32_t i=1;i<eligible;++i)
        send(i,*harad,{"forge_trial:plan",{{"plan",rival}}});
      require(!read("world","plan"),"Early proposal committed the route");
      send(0,*harad,{"forge_trial:plan",{{"plan",plan}}});
      if(size>eligible) {
        join(eligible);
        send(eligible,*harad,{"forge_trial:plan",{{"plan",rival}}});
        }
      require(read("world","plan")==modkit::ItemPropValue(plan),"Wrong shared plan");
      record("choice",0,0);
      reward();
      record(nullptr,0,0);
      auto* enemy = world.addNpc(symbol(size==2 ? "Wolf" : "Scavenger"),origin+Tempest::Vec3{500.f,0.f,0.f});
      require(enemy && !enemy->isDown(),"Expected a live encounter");
      send(0,*enemy,{"forge_trial:hunt",{}});
      Damage damage{};
      damage[DamageType::POINT] = 1000;
      require(enemy->applyFarCombatHit(*hero,damage,COLL_DOEVERYTHING,-1,false,true,0) && enemy->isDead() &&
              host.stateStore().get("forge_trial","kill")==modkit::ItemPropValue(true),"Encounter did not end with a lethal hit");
      record("combat",0,0);
      send(0,*enemy,{"forge_trial:loot",{}});
      send(0,*enemy,{"forge_trial:loot",{}});
      require(read("world","owner")==modkit::ItemPropValue(int64_t(11)),"Missing seal owner");
      record("loot",0,1);
      const auto old = routes[0];
      require(session.disconnectInput(old),"Failed to disconnect leader");
      routes[0] = session.reconnectInput(slot(0),11);
      require(routes[0] && routes[0]!=old && world.player(slot(0))==hero,"Failed to restore leader");
      if(size>1)
        send(1,*harad,{"forge_trial:reward",{}});
      record("reconnect",0,1);
      reward();
      record("reward",eligible,1);
      send(0,*harad,{"forge_trial:cross",{}});
      require(!read("world","crossed"),"Crossing accepted at the forge");
      for(int step=1;step<=32;++step)
        require(hero->setPosition(origin+Tempest::Vec3{100.f+100.f*float(step),0.f,0.f}),"Failed to move in world");
      send(0,*harad,{"forge_trial:cross",{}});
      require(session.world()==&world && read("world","crossed")==modkit::ItemPropValue(true),
              "Crossing must finish in the original world");
      record("cross",eligible,1);
      {
        Tempest::MemWriter writer(bytes);
        Serialize out(writer);
        Tempest::Pixmap thumb;
        session.save(out,"Harad",thumb);
      }
      gothic.clearGame().reset();
      Tempest::MemReader reader(bytes);
      Serialize in(reader);
      gothic.setGame(std::make_unique<GameSession>(in,nullptr,server));
      }
    else {
      for(uint32_t i=0;i<size;++i) {
        routes[i] = session.reconnectInput(slot(i),player(i));
        require(routes[i] && world.player(slot(i)) && world.player(slot(i))->entityId()==bodies[i],
                "Player lost their body on reload");
        }
      require(read("world","plan")==modkit::ItemPropValue(plan) &&
              host.stateStore().questStatus("forge_trial:trial_of_embers")==modkit::QuestStatus::Success &&
              read("world","owner")==modkit::ItemPropValue(int64_t(11)) &&
              read("world","crossed")==modkit::ItemPropValue(true),"Lost episode result after crossing");
      auto* hero = world.player(slot(0));
      require((hero->position()-origin).length()>3000.f,"Lost crossing position on reload");
      record(nullptr,eligible,1);
      require(hero->setPosition(origin+Tempest::Vec3{100.f,0.f,0.f}),"Cannot revisit Harad");
      reward();
      record("reload",eligible,1);
      gothic.clearGame().reset();
      }
    }
  }

void testLiveWorldPhase3(const char* gameDir, bool episode) {
  setenv("GOTHIC_AI", "0", 1);
  const auto modsDir = (repoRoot() / "mods" / "examples").string();
  const char* argv[] = {"gothic-modkit-phase3-contract", "-g", gameDir, "--mods", modsDir.c_str(), "-nointro"};
  CommandLine cmd(6, argv);
  Resources   res;
  Gothic      gothic;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  gothic.setupGlobalScripts();
  GameMusic   music;
  if(episode) {
    for(uint32_t size : {1u,2u,4u})
      testEpisode(gothic,size);
    return;
    }

  gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
  auto* world = gothic.world();
  auto* hero  = world != nullptr ? world->player() : nullptr;
  auto* mh    = world != nullptr ? world->modHost() : nullptr;
  require(world != nullptr && hero != nullptr && mh != nullptr && mh->hasMods(),
          "live world / hero / ModHost must be active");

  const size_t haradSym = world->rules().findSymbolIndex("VLK_412_HARAD");
  Npc* harad = (haradSym != size_t(-1)) ? world->findNpcByInstance(haradSym) : nullptr;
  require(harad != nullptr, "VLK_412_HARAD must exist in NEWWORLD.ZEN");

  Interactive* anvil = nullptr;
  for(uint32_t i = 0; ; ++i) {
    auto* mob = world->mobsiById(i);
    if(mob == nullptr)
      break;
    if(mob->schemeName() == "BSANVIL") {
      anvil = mob;
      break;
      }
    }
  require(anvil != nullptr, "BSANVIL must exist in NEWWORLD.ZEN");

  const size_t rawSteelSym = world->rules().findSymbolIndex("ItMiSwordraw");
  require(rawSteelSym != size_t(-1), "ItMiSwordraw must exist");
  hero->addItem(rawSteelSym, 4);

  // 1. Native dialogChoices works at GOTHIC_AI=0 (no AI bridge attached!)
  auto liveChoices = world->rules().dialogChoices(hero->handlePtr(), harad->handlePtr(), {}, false);
  const DlgChoice* offerChoice = nullptr;
  for(const auto& ch : liveChoices) {
    if(ch.external == "modkit:forge_trial:harad_offer") {
      offerChoice = &ch;
      break;
      }
    }
  require(offerChoice != nullptr, "dialogChoices must expose modkit:forge_trial:harad_offer at GOTHIC_AI=0");

  // 2. Execute mod dialog via native dialogExec -> syncs into native QuestLog!
  gothic.dialogExec(*offerChoice, *hero, *harad);
  const auto* qlogPtr = world->rules().rulesQuestLog();
  require(qlogPtr != nullptr, "native QuestLog must be available");
  const auto& qlog = *qlogPtr;
  bool foundInNativeLog = false;
  for(size_t i = 0; i < qlog.questCount(); ++i) {
    if(qlog.quest(i).name == "Trial of Embers" && qlog.quest(i).status == QuestLog::Status::Running)
      foundInNativeLog = true;
    }
  require(foundInNativeLog, "native QuestLog must contain Running 'Trial of Embers'");

  // 3. Craft Ember Blade on real BSANVIL
  modkit::RealWorldAdapter adapter(*world);
  const auto cr = mh->craftRecipe(adapter, hero->entityId(), anvil->entityId(), "ember_smithing:forge_ember_blade");
  require(cr.ok, "live BSANVIL craft failed: " + cr.error);

  // 4. Turn-in dialog now visible on Harad -> execute via dialogExec
  liveChoices = world->rules().dialogChoices(hero->handlePtr(), harad->handlePtr(), {}, false);
  const DlgChoice* turninChoice = nullptr;
  for(const auto& ch : liveChoices) {
    if(ch.external == "modkit:forge_trial:harad_turnin") {
      turninChoice = &ch;
      break;
      }
    }
  require(turninChoice != nullptr, "modkit:forge_trial:harad_turnin must appear after crafting Ember Blade");
  gothic.dialogExec(*turninChoice, *hero, *harad);

  bool completedInNativeLog = false;
  for(size_t i = 0; i < qlog.questCount(); ++i) {
    if(qlog.quest(i).name == "Trial of Embers" &&
       qlog.quest(i).status == QuestLog::Status::Success &&
       qlog.quest(i).entry.size() >= 3)
      completedInNativeLog = true;
    }
  require(completedInNativeLog, "native QuestLog must record Success and >=3 entries for Trial of Embers");

  // 5. Verify ModBridge v66 JSON output
  const std::string catJson = ModBridge::buildCatalogJson(*world);
  rapidjson::Document doc;
  doc.Parse(catJson.data(), catJson.size());
  require(!doc.HasParseError() && doc.IsObject() &&
          doc.HasMember("type") && std::string_view(doc["type"].GetString()) == "mod_catalog",
          "ModBridge::buildCatalogJson must produce valid mod_catalog JSON");
  require(catJson.find("forge_trial:trial_of_embers") != std::string::npos &&
          catJson.find("forge_trial:completed") != std::string::npos &&
          catJson.find("ember_smithing:ember_blade") != std::string::npos,
          "mod_catalog JSON must include quest, fact, and Ember Blade");

  // 6. Save & reload v58 session
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter wr{saveBytes};
    Serialize          out{wr};
    Tempest::Pixmap    preview(1, 1, Tempest::TextureFormat::RGBA8);
    std::memset(preview.data(), 0, 4);
    gothic.gameSession()->save(out, "Modkit Phase 3", preview);
  }
  gothic.clearGame().reset();
  {
    Tempest::MemReader rd{saveBytes.data(), saveBytes.size()};
    Serialize          in{rd};
    gothic.setGame(std::make_unique<GameSession>(in));
  }
  world = gothic.world();
  mh    = world != nullptr ? world->modHost() : nullptr;
  require(world != nullptr && mh != nullptr, "reloaded world/ModHost must be valid");
  require(mh->stateStore().questStatus("forge_trial:trial_of_embers") == modkit::QuestStatus::Success,
          "reloaded quest status must stay success");
  require(mh->stateStore().reputation("gothic:blacksmiths") == 25,
          "reloaded reputation must stay 25");
  require(mh->stateStore().hasFact("forge_trial:completed"),
          "reloaded facts must keep forge_trial:completed");

  gothic.clearGame().reset();
  std::puts("PASS: Live NEWWORLD.ZEN Phase 3 contract (native dialogs at GOTHIC_AI=0, QuestLog, ModBridge v66 JSON, v58 save/reload)");
  }

} // namespace

int main(int argc, const char** argv) {
  testQuestCampaignHeadless(0);
  testQuestCampaignHeadless(2);
  testQuestCampaignHeadless(4);
  testRoutineAndQueryBindingsHeadless();
  if(argc == 3 && (std::string_view(argv[1]) == "--world" || std::string_view(argv[1]) == "--episode")) {
    testLiveWorldPhase3(argv[2],std::string_view(argv[1])=="--episode");
    }
  std::puts("ALL PHASE 3 MODKIT CONTRACT TESTS PASSED");
  return 0;
  }
