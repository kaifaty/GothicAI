// Phase R4 playable standalone vertical-slice contract (`mods/examples/ashvale_demo/`):
// Zero Gothic II files, zero Khorinis assumptions.
//   1. Loads the real `mods/examples/ashvale_demo/` manifest + all 10 SDK v2.0 JSON files.
//   2. Exercises the complete Action-RPG gameplay loop in headless mode:
//      - world_loaded + minimalist HUD (`ashvale_demo:hud`) + Codex panel (`ashvale_demo:codex`)
//      - Quest start (`ashvale_demo:vard_offer`) + watchtower chest interact loot
//      - Anvil crafting (`ashvale_demo:forge_ember_sword` + `recipe.compute_props` + `mod_fact`)
//      - Ember Spark sign (`spell.cast` scaling after forging), Vitality Elixir (`item.use`)
//      - `combat.formula` & `level.up` read-only hooks (<= 0.25 ms)
//      - BOTH endings of "Пепельный тракт": `combat_victory` AND `peaceful_accord`
//   3. Builds 100x100 m Ashvale valley (or uses `--staged-dir <dir>`), verifies Jolt + Recast
//      `navmesh.bin`, boots a live standalone `GameSession` with `ModGameRules` + `StandaloneMenu`,
//      verifies all 9 waypoints + 6 NPCs + zones + hero locomotion + component save/load roundtrip.

#include "commandline.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "gothicglb.h"
#include "graphics/mesh/skeleton.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modgamerules.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "physics/dynamicworld.h"
#include "physics/navmesh.h"
#include "resources.h"
#include "tools/mod_worldbuilder.h"
#include "ui/standalonemenu.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/entitysimulation.h"
#include <fstream>

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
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

// Generates a self-contained 100x100 m Ashvale valley .glb with all 9 waypoints & markers
// (used when `--staged-dir` is not supplied, keeping the C++ contract 100% standalone for strace).
void writeSelfContainedAshvaleGlb(const fs::path& path, bool crate = false) {
  constexpr int   N    = 16;
  constexpr float Half = 50.f; // 100m x 100m valley
  constexpr float Step = (2.f * Half) / float(N);

  std::vector<float> pos;
  std::vector<float> nrm;
  std::vector<float> uv;
  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      pos.push_back(x);
      pos.push_back(0.f);
      pos.push_back(z);
      nrm.push_back(0.f);
      nrm.push_back(1.f);
      nrm.push_back(0.f);
      uv.push_back(float(ix) / float(N));
      uv.push_back(float(iz) / float(N));
      }
    }

  std::vector<uint32_t> idx;
  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);
      idx.push_back(v00); idx.push_back(v01); idx.push_back(v10);
      idx.push_back(v10); idx.push_back(v01); idx.push_back(v11);
      }
    }

  if(crate) {
    pos = {-0.4f,0,-0.4f, 0.4f,0,-0.4f, 0,0,0.4f, 0,0.8f,0};
    nrm.resize(12);
    uv.resize(8);
    idx = {0,1,2, 0,3,1, 1,3,2, 2,3,0};
    }
  gothicglb::GlbBuilder glb;
  const std::string minMax = crate ? R"(,"min":[-0.4,0,-0.4],"max":[0.4,0.8,0.4])" : ",\"min\":[-50,0,-50],\"max\":[50,0,50]";
  const size_t aPos = glb.accessor(pos, 5126, "VEC3", 3, false, 34962, minMax);
  const size_t aNrm = glb.accessor(nrm, 5126, "VEC3", 3, false, 34962);
  const size_t aUv  = glb.accessor(uv,  5126, "VEC2", 2, false, 34962);
  const size_t aIdx = glb.accessor(idx, 5125, "SCALAR", 1, false, 34963);

  const std::string json =
    "{\"asset\":{\"version\":\"2.0\",\"generator\":\"ashvale_demo_contract\"},"
    "\"scene\":0,\"scenes\":[{\"nodes\":[0,1,2,3,4,5,6,7,8,9]}],"
    "\"nodes\":["
      "{\"name\":\"Terrain\",\"mesh\":0},"
      "{\"name\":\"WP_ASH_START\",\"translation\":[0,0.5,-18]},"
      "{\"name\":\"WP_ASH_SQUARE\",\"translation\":[0,0.5,0]},"
      "{\"name\":\"WP_ASH_FORGE\",\"translation\":[-14,0.5,6]},"
      "{\"name\":\"WP_ASH_INN\",\"translation\":[14,0.5,5]},"
      "{\"name\":\"WP_ASH_TOWER\",\"translation\":[2,0.5,19]},"
      "{\"name\":\"WP_ASH_FOREST\",\"translation\":[-16,0.5,32]},"
      "{\"name\":\"WP_ASH_CAMP\",\"translation\":[18,0.5,35]},"
      "{\"name\":\"FP_ASH_GUARD\",\"translation\":[2.5,0.5,4]},"
      "{\"name\":\"FP_ASH_SCOUT\",\"translation\":[-12,0.5,29]}"
    "],"
    "\"meshes\":[{\"name\":\"Terrain\",\"primitives\":[{"
      "\"attributes\":{\"POSITION\":" + std::to_string(aPos) +
      ",\"NORMAL\":" + std::to_string(aNrm) +
      ",\"TEXCOORD_0\":" + std::to_string(aUv) + "},"
      "\"indices\":" + std::to_string(aIdx) + ",\"material\":0,\"mode\":4}]}],"
    "\"materials\":[{\"name\":\"EARTH_GRASS\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.28,0.38,0.22,1.0]}}],"
    "\"accessors\":" + glb.accessorsJson() + ","
    "\"bufferViews\":" + glb.viewsJson() + ","
    "\"buffers\":[{\"byteLength\":" + std::to_string(glb.bin.size()) + "}]}";

  const auto bytes = glb.finish(json);
  gothicglb::writeFile(path, bytes.data(), bytes.size());
  }

void testAshvaleGameplayCombatEnding(const fs::path& gameDir) {
  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(gameDir, {}, reg, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "loadStandaloneGame err: %s\n", err.c_str());

  CHECK(host.activeGameId() == "ashvale_demo");
  CHECK(reg.worldCount() == 1);
  CHECK(reg.npcCount() == 7);
  CHECK(reg.mobCount() == 4);
  CHECK(reg.spellCount() == 1);
  CHECK(reg.itemCount() == 8);
  CHECK(reg.recipeCount() == 1);
  CHECK(reg.factionCount() == 2);
  CHECK(reg.questCount() == 1);
  CHECK(reg.dialogCount() == 6);
  CHECK(reg.rules().lpPerLevel == 10);
  CHECK(reg.rules().hpPerLevel == 15);
  CHECK(reg.rules().combat.stamina);
  CHECK(reg.rules().combat.dodge);
  CHECK(reg.rules().combat.parry);
  CHECK(reg.rules().combat.posture);
  CHECK(reg.rules().combat.backstab);
  CHECK(reg.rules().combat.charge);
  CHECK(host.registeredPanels().size() == 1);
  CHECK(host.registeredSettings().size() == 1);
  CHECK(host.registeredHotkeys().size() == 1);

  modkit::HeadlessWorldAdapter world(reg);
  world.setWorldId("ASHVALE.ZEN");
  const auto hero   = world.addActor("PC_HERO", true);
  const auto vard   = world.addActor("ASH_VARD", false);
  const auto raider = world.addActor("ASH_RAIDER", false);
  const auto anvil  = world.addStation("BSANVIL");
  if(auto* h = world.findActor(hero)) {
    h->attrs["hp"]     = 80;
    h->attrs["hp_max"] = 120;
    h->attrs["str"]    = 24;
    h->attrs["level"]  = 1;
    }
  const auto elixirUid = world.giveItem(hero, "ashvale_demo:vitality_elixir", 2, std::nullopt);

  // 1. world_loaded initializes time, state & persistent HUD
  host.dispatchWorldLoaded(world);
  const auto loadedWorld = host.stateStore().get("ashvale_demo", "loaded_world");
  CHECK(loadedWorld.has_value() && std::get<std::string>(*loadedWorld) == "ASHVALE.ZEN");
  CHECK(world.activeHuds().count("ashvale_demo:hud") == 1);

  // 2. Start quest via Vard's native dialog
  std::vector<modkit::ModDialogChoice> choices;
  host.collectDialogChoices(world, vard, "ASH_VARD", false, choices);
  CHECK(!choices.empty());
  CHECK(host.execDialog(world, "ashvale_demo:vard_offer", hero, vard, "ASH_VARD"));
  CHECK(host.stateStore().questStatus("ashvale_demo:ashen_road") == modkit::QuestStatus::Running);
  CHECK(host.stateStore().hasFact("ashvale_demo:quest_started"));

  // 3. Loot watchtower chest via modkit:interact -> gives smithing materials
  host.dispatchInteract(world, hero, "ashvale_demo:watchtower_chest", "CHEST", false);
  CHECK(world.itemCount(hero, "ashvale_demo:iron_ingot") == 2);
  CHECK(world.itemCount(hero, "ashvale_demo:ash_charcoal") == 2);
  CHECK(world.itemCount(hero, "ashvale_demo:ember_herb") == 2);

  // 4. Craft Ember Sword at BSANVIL -> recipe.compute_props + modkit:item_crafted
  std::string reason;
  CHECK(host.canCraftRecipe(world, hero, anvil, "ashvale_demo:forge_ember_sword", reason));
  const auto craft = host.craftRecipe(world, hero, anvil, "ashvale_demo:forge_ember_sword");
  CHECK(craft.ok);
  CHECK(world.itemCount(hero, "ashvale_demo:ember_sword") == 1);
  const auto forgedCount = host.stateStore().get("ashvale_demo", "sword_forged");
  CHECK(forgedCount.has_value() && std::get<int64_t>(*forgedCount) == 1);
  CHECK(host.stateStore().hasFact("ashvale_demo:ember_sword_forged"));

  // 5. Ember Spark sign (`spell.cast`) boosted by forged Ember Sword
  const auto* signDef = reg.findSpell("ashvale_demo:igni_spark");
  CHECK(signDef != nullptr);
  modkit::SpellCastHookInput sc;
  sc.caster         = hero;
  sc.casterSymbol   = "PC_HERO";
  sc.target         = raider;
  sc.targetSymbol   = "ASH_RAIDER";
  sc.spellId        = signDef != nullptr ? signDef->runtimeId : 0;
  sc.spellItemId    = "ashvale_demo:igni_spark";
  sc.manaCost       = 12;
  sc.damagePerLevel = 32;
  const auto scRes = host.evaluateSpellCast(world, sc);
  CHECK(!scRes.cancelled);
  CHECK(std::fabs(scRes.damageScale - 1.25f) < 0.01f);
  CHECK(scRes.bonusDamage == 8);

  // 6. Vitality Elixir (`item.use`) restores HP to full (hp_max=139 after level-up from +120 crafting XP)
  CHECK(world.levelOf(hero) == 2);
  CHECK(world.attribute(hero, "hp_max") == 139);
  CHECK(host.dispatchItemUse(world, hero, elixirUid));
  CHECK(world.attribute(hero, "hp") == 139);
  CHECK(world.itemCount(hero, "ashvale_demo:vitality_elixir") == 1);

  // 7. Read-only hooks: combat.formula & level.up
  modkit::CombatFormulaInput cf;
  cf.attacker         = hero;
  cf.victim           = raider;
  cf.weaponDamage     = 44;
  cf.attackerStrength = 36;
  cf.victimProtection = 6;
  const auto cfRes = host.evaluateCombatFormula(world, cf);
  CHECK(cfRes.handled && cfRes.critical && cfRes.damage > 80);

  modkit::LevelUpHookInput lu;
  lu.entity   = hero;
  lu.oldLevel = 1;
  lu.newLevel = 2;
  lu.lpGained = 10;
  lu.hpGained = 15;
  const auto luRes = host.evaluateLevelUp(world, lu);
  CHECK(luRes.modified && luRes.lpGained == 10 && luRes.hpGained == 19);

  // 8. Defeat Raider Scout -> drops bandit_token -> Vard turn-in completes quest (`combat_victory`)
  host.dispatchNpcDeath(world, raider, "ASH_RAIDER", hero, "PC_HERO");
  CHECK(world.itemCount(hero, "ashvale_demo:bandit_token") == 1);
  CHECK(host.stateStore().hasFact("ashvale_demo:raider_defeated"));

  choices.clear();
  host.collectDialogChoices(world, vard, "ASH_VARD", false, choices);
  bool hasTurnin = false;
  for(const auto& c : choices) {
    if(c.dialogId == "ashvale_demo:vard_combat_turnin")
      hasTurnin = true;
    }
  CHECK(hasTurnin);
  CHECK(host.execDialog(world, "ashvale_demo:vard_combat_turnin", hero, vard, "ASH_VARD"));
  CHECK(host.stateStore().questStatus("ashvale_demo:ashen_road") == modkit::QuestStatus::Success);
  const auto ending = host.stateStore().get("ashvale_demo", "ending");
  CHECK(ending.has_value() && std::get<std::string>(*ending) == "combat_victory");
  CHECK(host.stateStore().reputation("ashvale_demo:villagers") == 35);
  CHECK(host.stateStore().reputation("ashvale_demo:raiders") == -20);
  CHECK(host.stateStore().hasFact("ashvale_demo:road_cleared_combat"));

  // 9. Codex panel open + close action
  host.dispatchOpenPanel(world, "ashvale_demo:codex", hero);
  CHECK(world.activePanel().has_value() && world.activePanel()->id == "ashvale_demo:codex");
  host.dispatchPanelAction(world, "ashvale_demo:codex", "close");
  CHECK(!world.activePanel().has_value());

  std::cout << "PASS: Ashvale gameplay loop (combat_victory ending + crafting + sign + elixir + Codex)\n";
  }

void testAshvalePeacefulEnding(const fs::path& gameDir) {
  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(gameDir, {}, reg, warnings, err));

  modkit::HeadlessWorldAdapter world(reg);
  const auto hero = world.addActor("PC_HERO", true);
  const auto vard = world.addActor("ASH_VARD", false);
  const auto kale = world.addActor("ASH_KALE", false);

  CHECK(host.execDialog(world, "ashvale_demo:vard_offer", hero, vard, "ASH_VARD"));
  std::vector<modkit::ModDialogChoice> choices;
  host.collectDialogChoices(world, kale, "ASH_KALE", false, choices);
  bool hasPeace = false;
  for(const auto& c : choices) {
    if(c.dialogId == "ashvale_demo:kale_peaceful_accord")
      hasPeace = true;
    }
  CHECK(hasPeace);
  CHECK(host.execDialog(world, "ashvale_demo:kale_peaceful_accord", hero, kale, "ASH_KALE"));
  CHECK(host.stateStore().questStatus("ashvale_demo:ashen_road") == modkit::QuestStatus::Success);
  const auto ending = host.stateStore().get("ashvale_demo", "ending");
  CHECK(ending.has_value() && std::get<std::string>(*ending) == "peaceful_accord");
  CHECK(host.stateStore().reputation("ashvale_demo:villagers") == 25);
  CHECK(host.stateStore().reputation("ashvale_demo:raiders") == 30);
  CHECK(host.stateStore().hasFact("ashvale_demo:road_cleared_peace"));

  std::cout << "PASS: Ashvale alternate ending (peaceful_accord via Kale)\n";
  }

void testLiveStandaloneSessionAndSave(const fs::path& repoRoot, const fs::path& stagedGameDir, bool withBehavior) {
  // Verify compiled navmesh.bin exists, loads cleanly via Recast/Detour, and finds a valley path.
  const fs::path navPath = stagedGameDir / "content" / "worlds" / "ASHVALE" / "navmesh.bin";
  CHECK(fs::is_regular_file(navPath));
  {
    NavMesh nav;
    NavMesh::Params navParams;
    nav.loadCache(navPath, navParams);
    const auto path = nav.findPath({0.f, 0.f, -18.f}, {0.f, 0.f, 0.f}, false);
    CHECK(path.complete);
    CHECK(path.corners.size() >= 2);
  }

  // Verify StandaloneMenu renders the game title without Gothic II.
  {
    const auto panel = StandaloneMenu::buildPanel("Долина Эшвейл", "ashvale_demo", false, false, true);
    CHECK(panel.id == StandaloneMenu::PanelId);
    CHECK(panel.title == "Долина Эшвейл");
  }

  const std::string gameArg = stagedGameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char* argv[] = {
    "gothic-ashvale-demo-contract",
    "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());
  CHECK(cmd.rootPath().empty());

  Resources resources;
  Gothic gothic;
  gothic.setupGlobalScripts();

  CHECK(gothic.isStandaloneGame());
  CHECK(Resources::isStandaloneMode());
  CHECK(Resources::baseDir().empty());
  CHECK(Resources::contentDir().empty());
  CHECK(Resources::hasWorld("ASHVALE.ZEN"));

  auto session = std::make_unique<GameSession>("ashvale.zen", gothic.createStandaloneRules());
  CHECK(session->rules() != nullptr);
  CHECK(session->modHost().activeGameId() == "ashvale_demo");

  auto* world = session->world();
  CHECK(world != nullptr);
  if(world == nullptr)
    return;

  auto checkCrate = [](World& current) {
    size_t matches = 0;
    for(const auto& body : current.physic()->movableVobSnapshot()) {
      if(body.placement!="ASHVALE.ZEN/ashvale_demo/forge_crate") continue;
      CHECK(body.enabled && body.mass==18.f && body.massMultiplier==1.f);
      ++matches;
      }
    CHECK(matches==1);
    };
  checkCrate(*world);
  // Verify world_loaded mutated world clock to 09:15.
  CHECK(world->time().hour() == 9);
  CHECK(world->time().minute() == 15);

  // Verify all 9 waypoints are registered in live WayMatrix.
  for(const char* wp : {"WP_ASH_START", "WP_ASH_SQUARE", "WP_ASH_FORGE", "WP_ASH_INN",
                        "WP_ASH_TOWER", "WP_ASH_FOREST", "WP_ASH_CAMP",
                        "FP_ASH_GUARD", "FP_ASH_SCOUT"}) {
    CHECK(world->findPoint(wp) != nullptr);
    }

  // Verify hero + all 6 valley NPCs spawned in live world (4 AI-NPCs + 2 hostiles).
  Npc* hero = session->player();
  CHECK(hero != nullptr);
  int npcCount = 0;
  Npc* anyNpc = nullptr;
  world->detectNpc({0.f, 0.f, 0.f}, 20000.f, [&](Npc& n) {
    ++npcCount;
    if(&n != hero && anyNpc == nullptr)
      anyNpc = &n;
    });
  CHECK(npcCount >= 7);

  // Verify ModGameRules routes combat.formula and spells.json in live session.
  if(hero != nullptr && anyNpc != nullptr) {
    const auto dv = session->rules()->damageValue(*anyNpc, *hero, nullptr, false, {}, COLL_APPLYDAMAGE);
    CHECK(dv.hasHit && dv.value >= 6);
    }
  const auto* signDef = session->contentRegistry().findSpell("ashvale_demo:igni_spark");
  CHECK(signDef != nullptr);
  if(signDef != nullptr) {
    const auto& srec = session->rules()->spellDesc(signDef->runtimeId);
    CHECK(srec.damage_per_level == 32);
    CHECK(session->rules()->directRuneManaCost(signDef->runtimeId) == 12);
    }

  // Walk hero forward on the 100x100 m Jolt terrain.
  if(hero != nullptr) {
    const auto startPos = hero->position();
    for(int i = 0; i < 60; ++i) {
      hero->setAnim(Npc::Anim::Move);
      session->tick(16);
      }
    const auto movedPos = hero->position();
    CHECK(std::hypot(movedPos.x - startPos.x, movedPos.z - startPos.z) > 80.f);
    CHECK(movedPos.y > -100.f && movedPos.y < 200.f);

    // Enter Village Square zone -> modkit:zone_enter fires!
    hero->setPosition(0.f, 100.f, 200.f);
    session->tick(16);
    auto z1 = session->modHost().stateStore().get("ashvale_demo", "last_zone_enter");
    CHECK(z1.has_value() && std::get<std::string>(*z1) == "village_square");

    // Enter Bran's Forge zone -> modkit:zone_enter fires!
    hero->setPosition(-1280.f, 50.f, 560.f);
    session->tick(16);
    auto z2 = session->modHost().stateStore().get("ashvale_demo", "last_zone_enter");
    CHECK(z2.has_value() && std::get<std::string>(*z2) == "bran_forge");

    // Live standalone interactive mobs (BSANVIL) & native dialogChoices/dialogExec (Guard Vard)!
    Interactive* anvil = world->availableMob(*hero, "BSANVIL");
    CHECK(anvil != nullptr);
    if(anvil != nullptr) {
      CHECK(anvil->modMobId() == "ashvale_demo:forge_anvil");
      CHECK(anvil->schemeName() == "BSANVIL");
      }
    const size_t vardId = world->rules().findSymbolIndex("ashvale_demo:vard");
    Npc* vard = vardId != size_t(-1) ? world->findNpcByInstance(vardId) : nullptr;
    CHECK(vard != nullptr);
    if(vard != nullptr) {
      const auto choices = vard->dialogChoices(*hero, {}, false);
      CHECK(!choices.empty());
      if(!choices.empty()) {
        session->dialogExec(choices.front(), *hero, *vard);
        CHECK(session->modHost().stateStore().questStatus("ashvale_demo:ashen_road") == modkit::QuestStatus::Running);
        }
      }

    // When staged with procedural skinned .glb rigs, verify real Skeleton + BoneRole + retargeted engine-core animations!
    if(fs::is_regular_file(stagedGameDir / "content" / "meshes" / "ash_hero.glb")) {
      const auto* heroSk = hero->visualSkeleton();
      CHECK(heroSk != nullptr);
      if(heroSk != nullptr) {
        CHECK(heroSk->nodes.size() == 24);
        CHECK(heroSk->skeletonProfile().isHumanoid());
        CHECK(heroSk->findRole(BoneRole::Head) != size_t(-1));
        CHECK(heroSk->findRole(BoneRole::RightHandSocket) != size_t(-1));
        // Core locomotion + full RPG repertoire inherited from assets/engine-core/animations/humanoid_base.json
        CHECK(heroSk->sequence("S_RUN") != nullptr && heroSk->sequence("S_RUN")->data->numFrames > 1);
        CHECK(heroSk->sequence("S_RUNL") != nullptr);
        CHECK(heroSk->sequence("S_WALKL") != nullptr);
        CHECK(heroSk->sequence("S_JUMP") != nullptr);
        CHECK(heroSk->sequence("S_FALLDN") != nullptr);
        CHECK(heroSk->sequence("S_1HATTACK") != nullptr && heroSk->sequence("S_1HATTACK")->isAttackAnim());
        CHECK(heroSk->sequence("T_1HATTACK") != nullptr);
        CHECK(heroSk->sequence("T_1HATTACKL") != nullptr);
        CHECK(heroSk->sequence("T_1HATTACKR") != nullptr);
        CHECK(heroSk->sequence("T_1HPARADE_0") != nullptr && !heroSk->sequence("T_1HPARADE_0")->data->defWindow.empty());
        CHECK(heroSk->sequence("T_1HJUMPB") != nullptr);
        CHECK(heroSk->sequence("T_1HDASHL") != nullptr);
        CHECK(heroSk->sequence("T_1HDASHR") != nullptr);
        CHECK(heroSk->sequence("T_1HDASHF") != nullptr);
        CHECK(heroSk->sequence("T_STUMBLE") != nullptr);
        CHECK(heroSk->sequence("T_DEAD") != nullptr && heroSk->sequence("S_DEAD") != nullptr);
        CHECK(heroSk->sequence("T_DIALOGGESTURE_01") != nullptr && heroSk->sequence("T_DIALOGGESTURE_01")->layer == 2u);
        CHECK(heroSk->sequence("T_DIALOGGESTURE_02") != nullptr && heroSk->sequence("T_DIALOGGESTURE_02")->layer == 2u);
        }
      const size_t wolfId = world->rules().findSymbolIndex("ashvale_demo:forest_wolf");
      Npc* wolf = wolfId != size_t(-1) ? world->findNpcByInstance(wolfId) : nullptr;
      CHECK(wolf != nullptr);
      if(wolf != nullptr) {
        const auto* wolfSk = wolf->visualSkeleton();
        CHECK(wolfSk != nullptr);
        if(wolfSk != nullptr) {
          CHECK(wolfSk->nodes.size() == 20);
          CHECK(!wolfSk->skeletonProfile().isHumanoid());
          CHECK(wolfSk->findRole(BoneRole::Head) != size_t(-1));
          CHECK(wolfSk->findRole(BoneRole::Jaw) != size_t(-1));
          CHECK(wolfSk->findRole(BoneRole::Tail) != size_t(-1));
          CHECK(wolfSk->skeletonProfile().hasHumanoidLegs());
          CHECK(wolfSk->skeletonProfile().hasFrontLegs());
          CHECK(wolfSk->sequence("S_RUN") != nullptr);
          CHECK(wolfSk->sequence("S_RUNL") != nullptr);
          // Quadrupeds must never inherit humanoid engine-core clips!
          CHECK(wolfSk->sequence("T_1HPARADE_0") == nullptr);
          CHECK(wolfSk->sequence("T_DIALOGGESTURE_01") == nullptr);
          }
        }
      }
    }

  const WorldEntities::Key crate{"ASHVALE.ZEN/ashvale_demo/forge_crate"};
  const auto crateId=world->components().placed(crate);
  auto hits=[&](World& w) {
    return std::get<int64_t>(w.components().componentState(crateId,"ashvale_demo:counter").at("hits"));
    };
  if(withBehavior) {
    CHECK(crateId.valid());
    world->execTriggerEvent({crate.path,"lever",TriggerEvent::T_Trigger});
    session->tick(16);
    CHECK(hits(*world)==1);
    world->triggerEvent({crate.path,"lever",session->tickCount()+64,TriggerEvent::T_Untrigger});
    }

  // Save component archive to memory, verify game_id == "ashvale_demo", reload & verify state persisted.
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize fout(writer);
    Tempest::Pixmap emptyThumb;
    session->save(fout, "Ashvale Quick Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());
  {
    Tempest::MemReader reader(saveBytes);
    Serialize fin(reader);
    CHECK(fin.entrySize("worlds/ashvale.zen/placements/ASHVALE.ZEN/authored/ashvale_demo:forge_anvil/transform").value_or(0)>0);
    CHECK(fin.setEntry("mods/manifest.json"));
    std::string manifestJson;
    fin.read(manifestJson);
    std::string savedGameId;
    CHECK(modkit::parseSavedGameId(manifestJson, savedGameId));
    CHECK(savedGameId == "ashvale_demo");
  }

  const uint64_t savedTicks = session->tickCount();
  const auto savedPos = hero != nullptr ? hero->position() : Tempest::Vec3{};
  session.reset();
  {
    Tempest::MemReader reader(saveBytes);
    Serialize fin(reader);
    auto reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    checkCrate(*reloaded->world());
    CHECK(reloaded->rules() != nullptr);
    CHECK(reloaded->player() != nullptr);
    CHECK(reloaded->tickCount() == savedTicks);
    CHECK(reloaded->modHost().activeGameId() == "ashvale_demo");
    auto zReloaded = reloaded->modHost().stateStore().get("ashvale_demo", "last_zone_enter");
    CHECK(zReloaded.has_value() && std::get<std::string>(*zReloaded) == "bran_forge");
    const auto rp = reloaded->player()->position();
    CHECK(std::hypot(rp.x - savedPos.x, rp.z - savedPos.z) < 5.f);
    if(withBehavior) {
      auto& restored=*reloaded->world();
      CHECK(restored.components().placed(crate)==crateId);
      CHECK(hits(restored)==1);
      reloaded->tick(16);
      CHECK(hits(restored)==1);
      reloaded->tick(16);
      CHECK(hits(restored)==2);
      reloaded->tick(16);
      CHECK(hits(restored)==2);
      reloaded->tick(16);
      CHECK(hits(restored)==12);
      reloaded->tick(16);
      CHECK(hits(restored)==12);
      }
  }

  std::cout << "PASS: Live standalone Ashvale GameSession (0 Gothic II files, navmesh, 6 NPCs, zones, component save/load)\n";
  }

} // namespace

int main(int argc, char** argv) {
  fs::path stagedArg;
  for(int i = 1; i + 1 < argc; ++i) {
    if(std::strcmp(argv[i], "--staged-dir") == 0)
      stagedArg = argv[++i];
    }

  try {
    const fs::path repoRoot(MODKIT_REPO_ROOT);
    const fs::path srcGame = repoRoot / "mods" / "examples" / "ashvale_demo";
    fs::path tmpRoot;
    fs::path stagedGame;

    if(!stagedArg.empty()) {
      stagedGame = stagedArg;
      } else {
      tmpRoot    = fs::temp_directory_path() / "gothic_ashvale_demo_contract";
      stagedGame = tmpRoot / "ashvale_demo";
      std::error_code ec;
      fs::remove_all(tmpRoot, ec);
      fs::create_directories(tmpRoot);
      fs::copy(srcGame, stagedGame, fs::copy_options::recursive);

      const fs::path glbPath  = tmpRoot / "ashvale_scene.glb";
      const fs::path worldOut = stagedGame / "content" / "worlds" / "ASHVALE";
      writeSelfContainedAshvaleGlb(glbPath);
      const auto meshes = stagedGame / "content" / "meshes";
      fs::create_directories(meshes);
      writeSelfContainedAshvaleGlb(meshes / "ash_crate.glb", true);
      const std::string registry = R"({"ASH_CRATE":{"glb":"ash_crate.glb"}})";
      gothicglb::writeFile(meshes/"meshes.json", registry.data(), registry.size());

      modkit::WorldBuildOptions opts;
      opts.modId           = "ashvale_demo";
      opts.glbPath         = glbPath;
      opts.outDir          = worldOut;
      opts.worldName       = "ASHVALE.ZEN";
      opts.verifyCollision = true;
      opts.bakeNavmesh     = true;
      const auto report = modkit::buildWorldFromGlb(opts);
      if(!report.ok)
        std::fprintf(stderr, "buildWorldFromGlb err: %s\n", report.error.c_str());
      CHECK(report.ok);
      CHECK(report.triangles > 0 && report.chunks > 0 && report.navmeshPolygons > 0);
      }

    testAshvaleGameplayCombatEnding(stagedGame);
    testAshvalePeacefulEnding(stagedGame);
    if(!tmpRoot.empty()) {
      // Only extend the disposable fixture, never a caller's game directory.
      std::ofstream script(stagedGame / "scripts" / "main.luau",std::ios::app);
      script << R"(
components.define("ashvale_demo:counter", {
  version=1, placements={["ASHVALE.ZEN/ashvale_demo/forge_crate"]={}},
  state={hits=0}, commands={after=true},
  events={
    trigger=function(ctx)
      if ctx.emitter ~= "lever" then return end
      world.transaction(function(tx)
        tx:set_field("hits", ctx.state.hits + 1)
        tx:after("later", 32, "")
      end)
    end,
    later=function(ctx)
      world.transaction(function(tx) tx:set_field("hits", ctx.state.hits + 1) end)
    end,
    untrigger=function(ctx)
      if not ctx.reverse then return end
      world.transaction(function(tx) tx:set_field("hits", ctx.state.hits + 10) end)
    end,
  },
})
)";
      CHECK(script.good());
      }
    testLiveStandaloneSessionAndSave(repoRoot, stagedGame, !tmpRoot.empty());

    if(!tmpRoot.empty()) {
      std::error_code ec;
      fs::remove_all(tmpRoot, ec);
      }
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    return 1;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-ashvale-demo-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE R4 ASHVALE DEMO CONTRACT TESTS PASSED\n";
  return 0;
  }
