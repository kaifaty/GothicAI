// Phase M5d declarative story, quests, dialogs, chapters & world triggers contract (`gothic-modkit-m5d-contract`):
//   Part A (always runs, 0 Gothic II files):
//     1. Declarative `data/{quests,dialogs,chapters,triggers}.json` loading, freeze validation, Pass 2 patches,
//        and pure-`rpg` `RpgStoryRuntime` (chapter, flags, known dialogs, nested sub-choices, actions,
//        chapter auto-closure + guild exemption, world triggers + recursion guard, string/OU/SVM lookup).
//     2. `ModHost` story hooks (`dialog.can_show`, `dialog.choices`, `dialog.exec`, `chapter.enter`,
//        `trigger.fire`, `quest.changed`), `FastFlag` zero overhead when unhooked, read-only enforcement on
//        `dialog.can_show`/`dialog.choices` (`<= 250 us`), Luau `query.{chapter,flag,knows_dialog,string}` +
//        `tx:{set_flag,add_flag,set_chapter,mark_dialog_known,fire_trigger,play_dialog_line}`, `reloadScripts()`.
//     3. Standalone `GameSession` (`meadow.zen`, 0 G2 files): `Gothic::questLog()` + `ModGameRules::storyHost()` +
//        nested dialog sub-choices (`updateDialog`/`dialogExec`) + chapter advance + `invokeWorldTrigger` +
//        `messageByName`/`messageFromSvm` + `v59` save/load round-trip.
//   Part B (`--g2 <base_dir>` or `--g2-only <base_dir>`):
//     1. `base_gothic/data/{quests,dialogs,chapters,triggers}.json` lossless export verification.
//     2. Live G2 0-C++-edit mod overlay patching stock dialog/chapter, adding declarative dialog + nested
//        sub-choices on stock NPC, adding world trigger, firing `quest.changed` from stock `log_*`, and
//        verifying `v59` save/load round-trip.

#include "worldchunks.h"
#include "commandline.h"
#include "gamemusic.h"
#include "game/constants.h"
#include "game/definitions/basescripts.h"
#include "game/gamehost.h"
#include "game/gamerules.h"
#include "modkit/rpg_story_programs.h"
#include "game/gamesession.h"
#include "game/questlog.h"
#include "game/serialize.h"
#include "game/storyscripthost.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_combat_fsm.h"
#include "modkit/rpg_crime.h"
#include "modkit/rpg_herocontrols.h"
#include "modkit/rpg_perceptions.h"
#include "modkit/rpg_rules.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/rpg_story.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include "storygraph/expr.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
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

#define CHECK(expr)                          \
  do {                                       \
    if(!(expr))                              \
      reportFail(#expr, __FILE__, __LINE__); \
    } while(false)

struct DialogChosenRecorder final {
  IStoryScriptHost* host = nullptr;
  int               calls = 0;
  std::string       node;
  uint32_t          infoSymbol = 0;
  uint32_t          scriptFn = 0;
  uint32_t          infoFn = 0;

  void on(const ::DlgChoice& dlg, Npc&, Npc&) {
    ++calls;
    infoSymbol = dlg.infoSymbol;
    scriptFn = dlg.scriptFn;
    infoFn = dlg.infoFn;
    node.clear();
    if(!dlg.external.empty()) {
      node = dlg.external;
      return;
      }
    if(host == nullptr)
      return;
    const auto symbol = dlg.scriptFn == dlg.infoFn ? host->storyDialogName(dlg.infoSymbol)
                                                   : host->storyProgramName(dlg.scriptFn);
    node = storygraph::ident(symbol);
    }
  };

void setEnvVar(const char* name, const char* val) {
#if defined(_WIN32)
  _putenv_s(name, val ? val : "");
#else
  if(val == nullptr)
    unsetenv(name);
  else
    setenv(name, val, 1);
#endif
  }

void writeTextFile(const fs::path& p, std::string_view text) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + p.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material mat{};
  mat.name              = "M5D_MEADOW";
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
      mesh.vertices.push_back(asset::Vec3{x, 0.f, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, 0.f); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, 0.f); bmax.z = std::max(bmax.z, z);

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

void writeMinimalMeadowWorld(const fs::path& worldDir) {
  fs::create_directories(worldDir);
  const auto meadowMesh = buildMeadowMesh();
  const auto manifest   = writeWorldChunks(meadowMesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  CHECK(!manifest.chunks.empty());
  const fs::path wjsonPath = worldDir / "world.json";
  std::ifstream wIn(wjsonPath, std::ios::binary);
  std::string wJson{std::istreambuf_iterator<char>(wIn), std::istreambuf_iterator<char>()};
  const size_t closePos = wJson.rfind('}');
  CHECK(closePos != std::string::npos);
  if(closePos != std::string::npos) {
    wJson.insert(closePos, R"(,"waypoints":[{"name":"START","pos":[0,20,0]},{"name":"WP_ELDER","pos":[220,20,0]}])");
    writeTextFile(wjsonPath, wJson);
    }
  }

// --- Part A.1: Pure RPG schemas, validation, Pass 2 patches, and RpgStoryRuntime ---
void testPartA1SchemasAndRuntime() {
  std::printf("[M5d A.1] Declarative story schemas, validation, patches & RpgStoryRuntime...\n");
  using namespace modkit;

  ContentRegistry reg;
  std::string err;

  CHECK(reg.loadDataJson("demo", R"JSON({
    "items": [
      { "id": "demo:relic_key", "name": "Relic Key", "value": 50 }
    ],
    "quests": [
      {
        "id": "demo:find_relic",
        "title": "The Lost Relic",
        "section": "mission",
        "initial_entry": "Speak to the Elder.",
        "topic_symbol": "TOPIC_DEMO_RELIC",
        "close_on_chapter": 2,
        "close_status": "obsolete",
        "close_exclude_guilds": [4]
      },
      {
        "id": "demo:guild_oath",
        "title": "Guild Oath",
        "section": "note",
        "close_on_chapter": 2,
        "close_status": "failed",
        "close_exclude_guilds": [2]
      }
    ],
    "dialogs": [
      {
        "id": "demo:elder_intro",
        "npc": "NPC_ELDER",
        "title": "Tell me about the relic.",
        "nr": 1,
        "permanent": false,
        "requires_chapter_min": 1,
        "requires_chapter_max": 2,
        "lines": [
          { "hero": true, "text": "Where is the relic?", "audio": "DIA_ELDER_01.WAV" },
          { "hero": false, "text": "Take this key and check the ruin.", "anim": "T_DIALOGGESTURE_01" }
        ],
        "actions": [
          { "kind": "quest_start", "target": "demo:find_relic" },
          { "kind": "give_item",   "target": "demo:relic_key", "value": 1 },
          { "kind": "set_flag",    "target": "met_elder", "value": 1 },
          { "kind": "give_xp",     "value": 150 },
          { "kind": "emit_fact",   "target": "demo:fact_elder", "text": "Hero met Elder" }
        ],
        "choices": [
          {
            "id": "accept",
            "title": "I will find it.",
            "nr": 1,
            "actions": [
              { "kind": "quest_entry", "target": "demo:find_relic", "text": "Agreed to search." },
              { "kind": "add_flag",    "target": "elder_trust", "value": 2 }
            ]
          },
          {
            "id": "secret_trade",
            "title": "Show me your wares.",
            "nr": 2,
            "requires_flags": ["elder_trust"],
            "actions": [
              { "kind": "open_trade" }
            ]
          }
        ]
      },
      {
        "id": "demo:elder_followup",
        "npc": "NPC_ELDER",
        "title": "About the ruin...",
        "nr": 2,
        "permanent": true,
        "requires_quest": "demo:find_relic",
        "requires_quest_status": "running",
        "requires_flags": ["met_elder"],
        "requires_known_dialogs": ["demo:elder_intro"]
      }
    ],
    "chapters": [
      {
        "id": "demo:chapter_1",
        "chapter": 1,
        "title": "Chapter I",
        "subtitle": "Awakening",
        "image": "CHAPTER1.TGA",
        "sound": "CHAPTER_01",
        "duration_ms": 5000
      },
      {
        "id": "demo:chapter_2",
        "chapter": 2,
        "title": "Chapter II",
        "subtitle": "The Ruin Opens",
        "image": "CHAPTER2.TGA",
        "sound": "CHAPTER_02",
        "duration_ms": 6000,
        "close_quests": ["demo:find_relic"]
      }
    ],
    "triggers": [
      {
        "id": "demo:enter_ruin",
        "handler": "ENTER_RUIN_TRIGGER",
        "world": "MEADOW.ZEN",
        "once": true,
        "requires_chapter_min": 1,
        "requires_flags": ["met_elder"],
        "actions": [
          { "kind": "set_flag", "target": "entered_ruin", "value": 1 },
          { "kind": "set_chapter", "value": 2 }
        ]
      }
    ],
    "strings": [
      { "id": "demo:ou_greet", "category": "ou", "audio": "DIA_ELDER_01.WAV", "text": { "default": "Greetings, traveler." } },
      { "id": "demo:svm.3.smalltalk", "category": "svm", "voice": 3, "text": { "default": "Fine weather today." } }
    ]
  })JSON", err));
  if(!err.empty())
    std::fprintf(stderr, "loadDataJson err: %s\n", err.c_str());

  // Pass 1 ownership & duplicate checks for chapters and triggers
  {
    std::string badErr;
    ChapterDef foreignCh;
    foreignCh.id       = "demo:chapter_9";
    foreignCh.ownerMod = "intruder";
    foreignCh.chapter  = 9;
    CHECK(!reg.registerChapter(foreignCh, badErr));

    ChapterDef dupCh;
    dupCh.id       = "demo:chapter_2";
    dupCh.ownerMod = "demo";
    dupCh.chapter  = 2;
    CHECK(!reg.registerChapter(dupCh, badErr));

    TriggerDef foreignTr;
    foreignTr.id          = "demo:foreign_trig";
    foreignTr.ownerMod    = "intruder";
    foreignTr.handler = "FOREIGN_FN";
    CHECK(!reg.registerTrigger(foreignTr, badErr));

    TriggerDef dupTr;
    dupTr.id          = "demo:enter_ruin";
    dupTr.ownerMod    = "demo";
    dupTr.handler = "ENTER_RUIN_TRIGGER";
    CHECK(!reg.registerTrigger(dupTr, badErr));
  }

  // Pass 2 patches across quests, dialogs, chapters, triggers
  std::vector<std::string> patchWarns;
  CHECK(reg.applyPatchesJson("addon", R"JSON({
    "patches": [
      { "domain": "quests",   "target": "demo:find_relic",  "op": "set", "field": "title", "value": "The Lost Relic (Patched)" },
      { "domain": "dialogs",  "target": "demo:elder_intro", "op": "set", "field": "trade", "value": true },
      { "domain": "chapters", "target": "demo:chapter_2",   "op": "set", "field": "subtitle", "value": "Shadows Rise" },
      { "domain": "triggers", "target": "demo:enter_ruin",  "op": "set", "field": "once", "value": true }
    ]
  })JSON", patchWarns, err));
  CHECK(reg.freeze(err));

  CHECK(reg.chapterCount() == 2);
  CHECK(reg.triggerCount() == 1);
  CHECK(reg.findQuest("demo:find_relic")->title == "The Lost Relic (Patched)");
  CHECK(reg.findDialog("demo:elder_intro")->trade == true);
  CHECK(reg.findChapterByNumber(2)->subtitle == "Shadows Rise");
  CHECK(reg.resolveTriggers("enter_ruin_trigger").size() == 1);

  // Exercise RpgStoryRuntime directly
  ModStateStore state;
  HeadlessWorldAdapter world(reg);
  const EntityId hero  = world.addActor("PC_HERO", true);
  const EntityId elder = world.addActor("NPC_ELDER", false);

  RpgStoryRuntime story;
  story.setRegistry(&reg);
  story.setStateStore(&state);

  CHECK(story.currentChapter() == 1);
  CHECK(story.resolveString("DIA_ELDER_01.WAV") == "Greetings, traveler.");
  CHECK(story.resolveSvm("SMALLTALK", 3) == "Fine weather today.");
  CHECK(story.resolveSvm("$SMALLTALK", 3) == "Fine weather today.");

  // Verify pre-commit chapter.enter cancellation leaves state & quests untouched
  state.startQuest("demo:find_relic", "The Lost Relic (Patched)", QuestSection::Mission, "demo", 1);
  bool cancelledBannerCalled = false;
  CHECK(!story.advanceChapter(
    2, 0, world,
    [&](const ChapterBanner&) { cancelledBannerCalled = true; },
    {},
    [](int32_t, int32_t, const ChapterDef*) { return false; }));
  CHECK(!cancelledBannerCalled);
  CHECK(story.currentChapter() == 1);
  CHECK(state.questStatus("demo:find_relic") == QuestStatus::Running);
  state = ModStateStore{};

  const auto* intro    = reg.findDialog("demo:elder_intro");
  const auto* followup = reg.findDialog("demo:elder_followup");
  CHECK(intro != nullptr && followup != nullptr);
  CHECK(RpgStoryRuntime::checkDialogConditions(*intro, state, "NPC_ELDER", false));
  CHECK(!RpgStoryRuntime::checkDialogConditions(*followup, state, "NPC_ELDER", false));

  // Sub-choices before elder_trust flag
  auto subBefore = RpgStoryRuntime::collectSubChoices(*intro, state);
  CHECK(subBefore.size() == 1 && subBefore[0].choiceId == "accept");

  // Execute intro actions & mark known
  RpgStoryRuntime::markDialogKnown(state, "NPC_ELDER", intro->id, intro->ownerMod);
  auto ar = RpgStoryRuntime::executeActions(intro->actions, &reg, state, world, hero, elder, "demo");
  CHECK(!ar.openTrade && !ar.endDialog);
  CHECK(state.questStatus("demo:find_relic") == QuestStatus::Running);
  CHECK(world.itemCount(hero, "demo:relic_key") == 1);
  CHECK(RpgStoryRuntime::flag(state, "met_elder") == 1);
  CHECK(state.hasFact("demo:fact_elder"));

  // Intro no longer shown (non-permanent), followup now visible
  CHECK(!RpgStoryRuntime::checkDialogConditions(*intro, state, "NPC_ELDER", false));
  CHECK(RpgStoryRuntime::checkDialogConditions(*followup, state, "NPC_ELDER", false));

  // Execute "accept" sub-choice -> unlocks "secret_trade" sub-choice
  RpgStoryRuntime::executeActions(intro->choices[0].actions, &reg, state, world, hero, elder, "demo");
  CHECK(RpgStoryRuntime::flag(state, "elder_trust") == 2);
  auto subAfter = RpgStoryRuntime::collectSubChoices(*intro, state);
  CHECK(subAfter.size() == 2 && subAfter[1].choiceId == "secret_trade" && subAfter[1].isTrade);

  // Start guild_oath too so we can test guild exemption on chapter 2 auto-closure
  state.startQuest("demo:guild_oath", "Guild Oath", QuestSection::Note, "demo", 0);
  // Fire world trigger -> advances chapter to 2, closes find_relic (Obsolete), exempts guild_oath for guild=2
  std::vector<ChapterBanner> banners;
  CHECK(!story.fireWorldTrigger("ENTER_RUIN_TRIGGER", "OTHER.ZEN", world, /*heroGuild=*/2));
  CHECK(story.fireWorldTrigger("ENTER_RUIN_TRIGGER", "MEADOW.ZEN", world, /*heroGuild=*/2,
                               [&](const ChapterBanner& b) { banners.push_back(b); }));
  CHECK(story.currentChapter() == 2);
  CHECK(story.storyFlag("entered_ruin") == 1);
  CHECK(banners.size() == 1 && banners[0].subtitle == "Shadows Rise");
  CHECK(state.questStatus("demo:find_relic") == QuestStatus::Obsolete);
  CHECK(state.questStatus("demo:guild_oath") == QuestStatus::Running); // guild 2 exempted!
  // `once: true` blocks second firing
  CHECK(!story.fireWorldTrigger("ENTER_RUIN_TRIGGER", "MEADOW.ZEN", world, 2));

  // Negative validation checks (rejected at load or freeze)
  {
    ContentRegistry bad;
    std::string badErr;
    const bool loaded = bad.loadDataJson("bad", R"JSON({
      "chapters": [{ "id": "bad:ch0", "chapter": 0, "title": "Invalid" }]
    })JSON", badErr);
    CHECK(!loaded || !bad.freeze(badErr));
  }
  {
    ContentRegistry bad;
    std::string badErr;
    const bool loaded = bad.loadDataJson("bad", R"JSON({
      "triggers": [{ "id": "bad:t0", "handler": "" }]
    })JSON", badErr);
    CHECK(!loaded || !bad.freeze(badErr));
  }
  {
    ContentRegistry bad;
    std::string badErr;
    const bool loaded = bad.loadDataJson("bad", R"JSON({
      "dialogs": [{
        "id": "bad:d0", "npc": "X", "title": "T",
        "actions": [{ "kind": "unknown_action_kind", "target": "x" }]
      }]
    })JSON", badErr);
    CHECK(!loaded || !bad.freeze(badErr));
  }
  }

// --- Part A.2: ModHost story hooks, FastFlags, read-only enforcement & Luau story primitives ---
void testPartA2ModHostStoryHooks(const fs::path& tmpRoot) {
  std::printf("[M5d A.2] ModHost story hooks, FastFlags, read-only <=250us & Luau primitives...\n");
  using namespace modkit;

  const fs::path modsRoot = tmpRoot / "a2_mods";
  const fs::path modDir   = modsRoot / "story_mod";
  fs::remove_all(modsRoot);

  writeTextFile(modDir / "mod.json", R"JSON({
    "id": "story_mod",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "data": ["data/story.json"],
    "scripts": ["scripts/main.luau"]
  })JSON");

  writeTextFile(modDir / "data" / "story.json", R"JSON({
    "quests": [
      { "id": "story_mod:q1", "title": "Watchtower", "section": "mission" }
    ],
    "dialogs": [
      {
        "id": "story_mod:dlg_gate",
        "npc": "NPC_GUARD",
        "title": "Open the gate",
        "nr": 5,
        "permanent": true,
        "choices": [
          { "id": "bribe", "title": "Bribe", "nr": 1 }
        ]
      }
    ],
    "chapters": [
      { "id": "story_mod:ch2", "chapter": 2, "title": "Act II", "close_quests": ["story_mod:q1"] }
    ],
    "triggers": [
      { "id": "story_mod:t_gate", "handler": "GATE_TRIGGER", "once": false }
    ],
    "strings": [
      { "id": "story_mod:banner", "category": "ui", "text": { "default": "Halt!" } }
    ]
  })JSON");

  // Start with NO hooks -> verify FastFlags are 0
  writeTextFile(modDir / "scripts" / "main.luau", R"LUAU(
    -- empty initially
  )LUAU");

  ContentRegistry reg;
  ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadFromDirectory(modsRoot, reg, warnings, err));
  CHECK(!host.hasDialogCanShowHook());
  CHECK(!host.hasDialogChoicesHook());
  CHECK(!host.hasDialogExecHook());
  CHECK(!host.hasChapterEnterHook());
  CHECK(!host.hasTriggerFireHook());
  CHECK(!host.hasQuestChangedListener());

  // Now install full story hooks and hot-reload via reloadScripts()
  writeTextFile(modDir / "scripts" / "main.luau", R"LUAU(
    hooks.register("dialog.can_show", "story_mod:dlg_gate", function(ctx)
      if query.flag("block_gate") == 1 then
        return false
      end
      -- Verify read-only queries work inside can_show
      local _ch = query.chapter()
      local _s  = query.string("story_mod:banner")
      if _ch < 1 or _s ~= "Halt!" then
        return false
      end
      return true
    end)

    hooks.register("dialog.choices", "story_mod:dlg_gate", function(ctx)
      if query.flag("attempt_mutation_in_ro") == 1 then
        world.transaction(function(tx)
          tx:set_flag("should_fail", 1)
        end)
      end
      return {
        { id = "password", title = "Whisper password", nr = 2, is_trade = false }
      }
    end)

    hooks.register("dialog.exec", "story_mod:dlg_gate", function(ctx)
      world.transaction(function(tx)
        tx:set_flag("last_choice_was_pw", ctx.choice_id == "password" and 1 or 0)
        tx:add_flag("exec_count", 1)
        tx:mark_dialog_known(ctx.npc_symbol, ctx.dialog_id)
        tx:play_dialog_line(ctx.player, ctx.npc, "Pass, friend.", false, "PASS.WAV")
        if ctx.choice_id == "password" then
          tx:set_chapter(2)
          tx:fire_trigger("GATE_TRIGGER")
          tx:quest_start("story_mod:q1", "Watchtower")
        end
      end)
      return { handled = true, end_dialog = true }
    end)

    hooks.register("chapter.enter", "story_mod:ch2", function(ctx)
      if query.flag("cancel_ch2") == 1 then
        return { cancel = true }
      end
      world.transaction(function(tx)
        tx:set_flag("ch2_entered", ctx.chapter)
      end)
      return { handled = true }
    end)

    hooks.register("trigger.fire", "GATE_TRIGGER", function(ctx)
      world.transaction(function(tx)
        tx:add_flag("trigger_hook_runs", 1)
      end)
      return { handled = true }
    end)

    events.on("quest.changed", function(ev)
      world.transaction(function(tx)
        tx:add_flag("quest_events", 1)
        if ev.quest_id == "story_mod:q1" and ev.section == "mission" and ev.owner_mod == "story_mod" and ev.entry ~= nil then
          tx:set_flag("tx_quest_payload_complete", 1)
        end
      end)
    end)
  )LUAU");

  std::string report;
  CHECK(host.reloadScripts(report));
  CHECK(host.hasDialogCanShowHook());
  CHECK(host.hasDialogChoicesHook());
  CHECK(host.hasDialogExecHook());
  CHECK(host.hasChapterEnterHook());
  CHECK(host.hasTriggerFireHook());
  CHECK(host.hasQuestChangedListener());

  HeadlessWorldAdapter world(reg);
  const EntityId hero  = world.addActor("PC_HERO", true);
  const EntityId guard = world.addActor("NPC_GUARD", false);

  // Visible when block_gate == 0
  std::vector<ModDialogChoice> top;
  host.collectDialogChoices(world, guard, "NPC_GUARD", false, top);
  CHECK(top.size() == 1 && top[0].dialogId == "story_mod:dlg_gate");

  // Hidden when block_gate == 1
  RpgStoryRuntime::setFlag(host.stateStore(), "block_gate", 1);
  top.clear();
  host.collectDialogChoices(world, guard, "NPC_GUARD", false, top);
  CHECK(top.empty());
  RpgStoryRuntime::setFlag(host.stateStore(), "block_gate", 0);

  // Sub-choices combine declarative ("bribe") + dynamic ("password")
  std::vector<ModDialogChoice> sub;
  host.collectDialogSubChoices(world, "story_mod:dlg_gate", hero, guard, "NPC_GUARD", sub);
  CHECK(sub.size() == 2);
  CHECK(sub[0].choiceId == "bribe" && sub[1].choiceId == "password");

  // Verify read-only enforcement inside dialog.choices
  RpgStoryRuntime::setFlag(host.stateStore(), "attempt_mutation_in_ro", 1);
  sub.clear();
  host.collectDialogSubChoices(world, "story_mod:dlg_gate", hero, guard, "NPC_GUARD", sub);
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "should_fail") == 0);
  RpgStoryRuntime::setFlag(host.stateStore(), "attempt_mutation_in_ro", 0);

  // Only the first nested introduction may present a banner or notify listeners.
  int banners = 0;
  std::vector<ModEvent> completions;
  CHECK(host.enterChapter(world, 1, 3, [&] {
    RpgStoryRuntime::setChapter(host.stateStore(), 3);
    for(int i = 0; i < 2; ++i)
      CHECK(host.presentChapter(world, 1, 3, [&] { ++banners; }));
    return true;
    }, &completions));
  CHECK(banners == 1 && completions.size() == 1);
  RpgStoryRuntime::setChapter(host.stateStore(), 1);

  // Verify tx:set_chapter respects chapter.enter cancellation BEFORE mutating state or closing quests
  host.stateStore().startQuest("story_mod:q1", "Watchtower", QuestSection::Mission, "story_mod", 1);
  RpgStoryRuntime::setFlag(host.stateStore(), "cancel_ch2", 1);
  CHECK(!host.advanceStoryChapter(world, 2));
  CHECK(RpgStoryRuntime::chapter(host.stateStore()) == 1);
  CHECK(host.stateStore().questStatus("story_mod:q1") == QuestStatus::Running);
  RpgStoryRuntime::setFlag(host.stateStore(), "cancel_ch2", 0);

  // Execute dynamic sub-choice "password": tx:set_chapter(2) closes q1 via advanceChapter + runs chapter.enter
  const auto er = host.execDialogChoice(world, "story_mod:dlg_gate", "password", hero, guard, "NPC_GUARD");
  CHECK(er.handled && er.endDialog);
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "last_choice_was_pw") == 1);
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "exec_count") == 1);
  CHECK(RpgStoryRuntime::knowsDialog(host.stateStore(), "NPC_GUARD", "story_mod:dlg_gate"));
  CHECK(RpgStoryRuntime::chapter(host.stateStore()) == 2);
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "ch2_entered") == 2);
  CHECK(world.chapterChangeLog().size() == 1 && world.chapterChangeLog().back() == 2);
  CHECK(!world.firedTriggerLog().empty() && world.firedTriggerLog().back() == "GATE_TRIGGER");
  CHECK(!world.dialogLog().empty() && world.dialogLog().back().text == "Pass, friend.");
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "quest_events") >= 1);
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "tx_quest_payload_complete") == 1);

  // Verify dialog.exec returning handled=true suppresses declarative actions on "bribe"
  const auto erBribe = host.execDialogChoice(world, "story_mod:dlg_gate", "bribe", hero, guard, "NPC_GUARD");
  CHECK(erBribe.handled && erBribe.endDialog);
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "bribed") == 0);

  // Direct evaluateChapterEnter & evaluateTriggerFire
  ChapterEnterHookInput cin{hero, 2, "story_mod:ch2", 0};
  auto chr = host.evaluateChapterEnter(world, cin);
  CHECK(chr.handled && !chr.cancel);
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "ch2_entered") == 2);

  RpgStoryRuntime::setFlag(host.stateStore(), "cancel_ch2", 1);
  chr = host.evaluateChapterEnter(world, cin);
  CHECK(chr.cancel);

  TriggerFireHookInput tin{hero, "story_mod:t_gate", "GATE_TRIGGER", "MEADOW.ZEN"};
  const auto thr = host.evaluateTriggerFire(world, tin);
  CHECK(thr.handled && !thr.cancel);
  CHECK(RpgStoryRuntime::flag(host.stateStore(), "trigger_hook_runs") == 1);
  }

// --- Part A.3: Standalone GameSession (0 Gothic II files) + QuestLog + storyHost + save/load ---
void testPartA3StandaloneSession(const fs::path& tmpRoot) {
  std::printf("[M5d A.3] Standalone GameSession (QuestLog, sub-choices, triggers, strings, storyHost, save/load)...\n");
  const fs::path repoRoot(MODKIT_REPO_ROOT);
  const fs::path gameDir = tmpRoot / "a3_story_game";
  fs::remove_all(gameDir);

  writeMinimalMeadowWorld(gameDir / "content" / "worlds" / "meadow");

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "story_rpg",
    "version": "1.0.0",
    "kind": "game",
    "title": "M5d Story RPG",
    "sdk_api": "^4.0",
    "game": {
      "title": "M5d Story RPG",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "story_rpg:pc_hero"
    },
    "data": ["data/world.json", "data/story.json"],
    "scripts": ["scripts/main.luau"]
  })JSON");

  writeTextFile(gameDir / "scripts" / "main.luau", R"LUAU(
    hooks.register("trigger.fire", "story_rpg:multi_b", function(ctx)
      assert(ctx.trigger_id == "story_rpg:multi_b" and ctx.handler == "STORY_MULTI_TRIG")
      world.transaction(function(tx)
        tx:set_flag("multi_b_hooked", 1 + query.flag("multi_a_ran"))
      end)
      return { cancel = true }
    end)
  )LUAU");

  writeTextFile(gameDir / "data" / "world.json", R"JSON({
    "worlds": [
      { "id": "story_rpg:meadow", "world_file": "meadow.zen", "content_dir": "worlds/meadow" }
    ],
    "items": [
      { "id": "story_rpg:itmi_gold", "name": "Gold", "value": 1 },
      { "id": "story_rpg:badge", "name": "Scout Badge", "value": 25 }
    ],
    "npcs": [
      { "id": "story_rpg:pc_hero", "name": "Hero", "guild": 1, "level": 1 },
      { "id": "story_rpg:elder", "name": "Elder", "guild": 1, "level": 5 }
    ],
    "placements": [
      { "id": "story_rpg:spawn_elder", "world_id": "story_rpg:meadow", "kind": "npc", "archetype_id": "story_rpg:elder", "waypoint": "WP_ELDER" }
    ]
  })JSON");

  writeTextFile(gameDir / "data" / "story.json", R"JSON({
    "quests": [
      {
        "id": "story_rpg:scout_valley",
        "title": "Scout the Valley",
        "section": "mission",
        "initial_entry": "The Elder asked me to scout.",
        "close_on_chapter": 2,
        "close_status": "obsolete"
      }
    ],
    "dialogs": [
      {
        "id": "story_rpg:elder_talk",
        "npc": "ELDER",
        "title": "Any work?",
        "nr": 1,
        "permanent": true,
        "lines": [{ "hero": false, "text": "Yes, take this badge." }],
        "actions": [
          { "kind": "quest_start", "target": "story_rpg:scout_valley" },
          { "kind": "give_item",   "target": "story_rpg:badge", "value": 1 },
          { "kind": "set_flag",    "target": "accepted_scout", "value": 1 }
        ],
        "choices": [
          {
            "id": "details",
            "title": "Tell me more",
            "nr": 1,
            "actions": [
              { "kind": "quest_entry", "target": "story_rpg:scout_valley", "text": "Check the east ridge." },
              { "kind": "set_flag",    "target": "asked_details", "value": 1 }
            ]
          }
        ]
      }
    ],
    "chapters": [
      { "id": "story_rpg:ch2", "chapter": 2, "title": "Chapter II", "subtitle": "Valley Cleared", "duration_ms": 4000 }
    ],
    "triggers": [
      {
        "id": "story_rpg:ridge_trigger",
        "handler": "RIDGE_DISCOVERED",
        "once": true,
        "requires_flags": ["asked_details"],
        "actions": [
          { "kind": "set_flag",    "target": "ridge_found", "value": 1 },
          { "kind": "set_chapter", "value": 2 },
          { "kind": "give_xp",     "value": 600 }
        ]
      },
      {
        "id": "story_rpg:multi_a",
        "handler": "STORY_MULTI_TRIG",
        "once": true,
        "actions": [
          { "kind": "set_flag", "target": "multi_a_ran", "value": 1 }
        ]
      },
      {
        "id": "story_rpg:multi_b",
        "handler": "STORY_MULTI_TRIG",
        "once": true,
        "actions": [
          { "kind": "set_flag", "target": "multi_b_ran", "value": 1 }
        ]
      }
    ],
    "strings": [
      { "id": "story_rpg:ou_hello", "category": "ou", "audio": "HELLO.WAV", "text": { "default": "Welcome to the valley!" } },
      { "id": "story_rpg:svm.1.greeting", "category": "svm", "voice": 1, "text": { "default": "Good day!" } }
    ]
  })JSON");

  const std::string gameDirStr = gameDir.string();
  const std::string coreStr    = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());
  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_MODS_DISABLED", nullptr);

  const char* argv[] = {
    "gothic-modkit-m5d-contract", "--game", gameDirStr.c_str(),
    "--engine-core", coreStr.c_str(), "-nomenu", "-nointro"
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.setupGlobalScripts();
  GameMusic music;

  std::vector<uint8_t> savedBytes;
  {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    auto* rules  = session->rules();
    CHECK(world != nullptr && rules != nullptr);
    CHECK(session->rules() != nullptr); // Pure standalone, 0 GameScript!

    // String / OU / SVM lookup through ModGameRules
    CHECK(rules->messageByName("HELLO.WAV") == "Welcome to the valley!");
    CHECK(rules->messageFromSvm("GREETING", 1) == "Good day!");

    // Phase M7b: ModGameRules overrides GameRules::storyHost() directly for declarative/standalone games.
    auto* modRules = dynamic_cast<modkit::ModGameRules*>(rules);
    CHECK(modRules != nullptr);
    auto* sh = rules->storyHost();
    CHECK(sh != nullptr);
    CHECK(sh == (modRules ? modRules->declarativeStoryHost() : nullptr));
    if(modRules) {
      modRules->markKnownDialog("LOCAL_STORY");
      CHECK(modRules->hasKnownDialog("story_rpg:local_story"));
      CHECK(!modRules->hasKnownDialog("base_gothic:local_story"));
      }
    if(sh != nullptr) {
      CHECK(sh->globalIntSymbol("CHAPTER") == std::optional<int32_t>(1));
      CHECK(sh->stringSymbol("HELLO.WAV", "") == "Welcome to the valley!");
      }

    // Find hero & elder
    Npc* hero  = world->player();
    const auto elderIdOpt = session->contentRegistry().runtimeIdOfNpc("story_rpg:elder");
    CHECK(hero != nullptr && elderIdOpt.has_value());
    Npc* elder = elderIdOpt ? world->findNpcByInstance(*elderIdOpt, 0) : nullptr;
    if(elder == nullptr && elderIdOpt)
      elder = world->addNpc(*elderIdOpt, "WP_ELDER");
    CHECK(elder != nullptr);

    if(hero != nullptr && elder != nullptr) {
      // Collect top-level dialog choices
      auto choices = rules->dialogChoices(hero->handlePtr(), elder->handlePtr(), {}, false);
      CHECK(choices.size() == 1 && choices[0].external == "modkit:story_rpg:elder_talk");
      if(choices.empty())
        return;

      // Execute top-level dialog -> starts quest, syncs QuestLog, gives badge
      session->dialogExec(choices[0], *hero, *elder);
      const QuestLog* ql = rules->rulesQuestLog();
      CHECK(ql != nullptr && ql->questCount() == 1);
      if(ql != nullptr && ql->questCount() == 1) {
        CHECK(ql->quest(0).name == "Scout the Valley");
        CHECK(ql->quest(0).status == QuestLog::Status::Running);
        }

      // Collect & execute nested sub-choice via GameSession::updateDialog / dialogExec
      auto sub = session->updateDialog(choices[0], *hero, *elder);
      CHECK(sub.size() == 1 && sub[0].external == "modkit:story_rpg:elder_talk#details");
      session->dialogExec(sub[0], *hero, *elder);
      CHECK(ql != nullptr && ql->questCount() == 1 && ql->quest(0).entry.size() >= 2);
      CHECK(modkit::RpgStoryRuntime::flag(session->modHost().stateStore(), "asked_details") == 1);

      // Fire world trigger -> advances chapter to 2, auto-closes scout_valley,
      // and #2173 item 3: declarative give_xp=600 immediately triggers checkLevelUp (level 1 -> 2)
      const int32_t lvlBefore = hero->level();
      rules->invokeWorldTrigger("RIDGE_DISCOVERED");
      CHECK(rules->storyChapterValue() == 2);
      CHECK(modkit::RpgStoryRuntime::flag(session->modHost().stateStore(), "ridge_found") == 1);
      CHECK(hero->level() > lvlBefore);
      CHECK(ql != nullptr && ql->quest(0).status == QuestLog::Status::Obsolete);
      if(sh != nullptr)
        CHECK(sh->globalIntSymbol("CHAPTER") == std::optional<int32_t>(2));

      // #2173 item 4 (standalone): multiple TriggerDefs sharing STORY_MULTI_TRIG dispatch ID-filtered
      // trigger.fire hook for the 2nd trigger (multi_b) and cancel only multi_b while multi_a runs
      rules->invokeWorldTrigger("story_rpg:multi_b");
      CHECK(modkit::RpgStoryRuntime::flag(session->modHost().stateStore(), "multi_a_ran") == 0);
      CHECK(modkit::RpgStoryRuntime::flag(session->modHost().stateStore(), "multi_b_hooked") == 1);
      rules->invokeWorldTrigger("STORY_MULTI_TRIG");
      CHECK(modkit::RpgStoryRuntime::flag(session->modHost().stateStore(), "multi_a_ran") == 1);
      CHECK(modkit::RpgStoryRuntime::flag(session->modHost().stateStore(), "multi_b_hooked") == 2);
      CHECK(modkit::RpgStoryRuntime::flag(session->modHost().stateStore(), "multi_b_ran") == 0);
      CHECK(!modkit::RpgStoryRuntime::hasTriggerFired(session->modHost().stateStore(), "story_rpg:multi_b"));

      // Save standalone snapshot
      Tempest::MemWriter writer(savedBytes);
      Serialize fout(writer);
      Tempest::Pixmap thumb(1, 1, Tempest::TextureFormat::RGBA8);
      session->save(fout, "m5d_standalone", thumb);
      CHECK(!savedBytes.empty());
      }
  }

  // Reload standalone snapshot -> verify chapter, flags, triggers, and QuestLog restored
  CHECK(!savedBytes.empty());
  if(!savedBytes.empty()) {
    Tempest::MemReader reader(savedBytes.data(), savedBytes.size());
    Serialize fin(reader);
    auto loaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    auto* rules = loaded->rules();
    CHECK(rules != nullptr);
    if(rules != nullptr) {
      CHECK(rules->storyChapterValue() == 2);
      CHECK(modkit::RpgStoryRuntime::flag(loaded->modHost().stateStore(), "ridge_found") == 1);
      CHECK(modkit::RpgStoryRuntime::hasTriggerFired(loaded->modHost().stateStore(), "story_rpg:ridge_trigger"));
      const QuestLog* ql = rules->rulesQuestLog();
      CHECK(ql != nullptr && ql->questCount() == 1);
      if(ql != nullptr && ql->questCount() == 1) {
        CHECK(ql->quest(0).name == "Scout the Valley");
        CHECK(ql->quest(0).status == QuestLog::Status::Obsolete);
        CHECK(ql->quest(0).entry.size() >= 2);
        }
      }
    }
  }

// --- Part A.4: Phase M7b ModGameRules foundation (NpcArchetypeDef, 25 perceptions, 4 focus, RpgWorldStartup, saveRulesState) ---
void testPartA4M7bModGameRulesFoundation(const fs::path& tmpRoot) {
  std::printf("[M7b A.4] ModGameRules foundation (NpcArchetypeDef, perceptions/focus, RpgWorldStartup, saveRulesState)...\n");
  const fs::path dir = tmpRoot / "m7b_foundation_game";
  fs::remove_all(dir);
  fs::create_directories(dir / "data");

  writeTextFile(dir / "mod.json", R"JSON({
    "id": "m7b_game",
    "version": "1.0.0",
    "kind": "game",
    "sdk_api": "^4.0",
    "game": {
      "title": "M7b Foundation",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "m7b_game:hero"
    },
    "data": ["data/rules.json", "data/factions.json", "data/npcs.json", "data/worlds.json", "data/strings.json"]
  })JSON");
  writeTextFile(dir / "data" / "rules.json", R"JSON({
    "rules": {
      "id": "m7b_game:rules",
      "start_attrs": { "hp": 140, "hp_max": 140, "mana": 65, "mana_max": 65, "str": 22, "dex": 18 },
      "perception_ranges": { "default": 1500, "assessdamage": 9999, "drawweapon": 500, "assessfightsound": 3000 },
      "focus_normal": { "npc_longrange": 1234.0, "npc_range2": 777.0, "item_range2": 333.0, "mob_range2": 444.0 },
      "focus_melee":  { "npc_longrange": 1111.0, "npc_range2": 666.0 },
      "npc_dam_dive_time": 120,
      "view_time_per_char": 500,
      "whirlwind_duration": 8500,
      "story_npc_types": [0, 2, 3],
      "picklock_sounds": { "move": "LOCK_M", "success": "LOCK_S", "broken": "LOCK_B", "unlock": "LOCK_U" }
    }
  })JSON");
  writeTextFile(dir / "data" / "factions.json", R"JSON({
    "guild_config": { "guild_count": 32, "table_size": 32, "human_separator": 16, "default_attitude": "neutral" },
    "guilds": [
      { "id": 1,  "symbol": "GIL_PAL",  "display_name": "Paladin Order", "traits": ["human"] },
      { "id": 9,  "symbol": "GIL_BDT",  "display_name": "Bandits",       "traits": ["human"] },
      { "id": 18, "symbol": "GIL_WOLF", "display_name": "Wolf Pack",     "traits": ["monster"] }
    ]
  })JSON");
  writeTextFile(dir / "data" / "npcs.json", R"JSON({
    "npcs": [
      { "id": "m7b_game:hero", "name": "Hero", "guild": 1, "level": 1 },
      {
        "id": "m7b_game:paladin_guard",
        "name": "Paladin Guard",
        "guild": 1,
        "level": 12,
        "npc_id": 777,
        "npc_type": 2,
        "flags": 1,
        "voice": 9,
        "senses": 7,
        "senses_range": 2500,
        "hitchance": { "1h": 65, "2h": 35, "bow": 15, "cbow": 10 },
        "talents": { "1": 1 },
        "aivar": { "15": 1, "42": 99 },
        "protections": { "barrier": 5, "blunt": 20, "edge": 30, "fire": 10, "fly": 7, "magic": 15, "point": 25, "fall": 3 },
        "visual": { "body_mesh": "HUM_BODY_NAKED0", "body_tex": 2, "head_mesh": "HUM_HEAD_PONY", "head_tex": 4, "teeth_tex": 1, "fatness": 0.5, "scale": [1.05, 1.05, 1.05] }
      }
    ]
  })JSON");
  writeTextFile(dir / "data" / "worlds.json", R"JSON({
    "worlds": [{
      "id": "m7b_game:meadow",
      "world_file": "meadow.zen",
      "initial_time": { "day": 0, "hour": 14, "minute": 30 },
      "initial_dead_npcs": ["m7b_game:paladin_guard"],
      "mob_routines": [{ "hour": 20, "minute": 0, "name": "CAMPFIRE", "state": 1 }],
      "room_guilds": [{ "label": "BARRACKS", "guild": 1 }]
    }]
  })JSON");
  writeTextFile(dir / "data" / "strings.json", R"JSON({
    "strings": [
      { "id": "m7b_game:hello_m7b", "category": "ou", "audio": "HELLO_CUSTOM.WAV", "text": { "default": "Greetings!" } }
    ]
  })JSON");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(dir, {}, reg, warnings, err));
  CHECK(err.empty());

  modkit::ModGameRules rules(modkit::ModGameRules::Config{"m7b_game", "m7b_game:hero", 12345u, {}, {}});
  rules.setContentRegistry(&reg);

  // Perception ranges (default applied before named overrides) & focus presets & scalars
  CHECK(rules.percRanges().at(PERC_ASSESSDAMAGE, 0) == 9999);
  CHECK(rules.percRanges().at(PERC_DRAWWEAPON, 0) == 500);
  CHECK(rules.percRanges().at(PERC_ASSESSFIGHTSOUND, 0) == 3000);
  CHECK(rules.percRanges().at(PERC_ASSESSENEMY, 0) == 1500);
  // Player start_attrs from rules.json must not be overwritten by default archetype attrs
  if(auto heroRec = rules.npcRecord(rules.findSymbolIndex("PC_HERO"))) {
    CHECK(heroRec->attribute[ATR_HITPOINTS] == 140);
    CHECK(heroRec->attribute[ATR_STRENGTH] == 22);
    CHECK(heroRec->attribute[ATR_DEXTERITY] == 18);
    } else {
    CHECK(false);
    }
  CHECK(std::abs(rules.focusNorm().npc_longrange - 1234.f) < 0.01f);
  CHECK(std::abs(rules.focusNorm().npc_range2 - 777.f) < 0.01f);
  CHECK(std::abs(rules.focusMelee().npc_range2 - 666.f) < 0.01f);
  CHECK(rules.npcDamDiveTime() == 120);
  CHECK(rules.whirlwindDuration() == 8500);
  CHECK((rules.storyNpcTypes() == std::array<int32_t, 3>{0, 2, 3}));
  CHECK(rules.guildName(1) == "Paladin Order");
  CHECK(rules.isBanditGuild(9));
  CHECK(rules.isGuildWolf(18));
  CHECK(rules.resolveOutputAudioCue("m7b_game:hello_m7b") == "HELLO_CUSTOM.WAV");

  // NpcArchetypeDef materialization via npcRecord()
  const auto guardRt = reg.runtimeIdOfNpc("m7b_game:paladin_guard");
  CHECK(guardRt.has_value());
  if(guardRt) {
    auto rec = rules.npcRecord(*guardRt);
    CHECK(rec != nullptr);
    if(rec) {
      CHECK(rec->id == 777);
      CHECK(int32_t(rec->type) == 2);
      CHECK(int32_t(rec->flags) == 1);
      CHECK(rec->voice == 9);
      CHECK(rec->senses == 7);
      CHECK(rec->senses_range == 2500);
      CHECK(rec->hitchance[1] == 65 && rec->hitchance[2] == 35 && rec->hitchance[3] == 15 && rec->hitchance[4] == 10);
      CHECK(rec->aivar[15] == 1 && rec->aivar[42] == 99);
      CHECK(rec->protection[PROT_BARRIER] == 5 && rec->protection[PROT_FLY] == 7 && rec->protection[PROT_EDGE] == 30);
      }
    }

  // WorldDef parsed startup metadata
  const auto* wdef = reg.findWorldByFile("meadow.zen");
  CHECK(wdef != nullptr);
  if(wdef) {
    CHECK(wdef->initialTime.has_value() && wdef->initialTime->hour == 14 && wdef->initialTime->minute == 30);
    CHECK(wdef->initialDeadNpcs.size() == 1 && wdef->initialDeadNpcs[0] == "m7b_game:paladin_guard");
    CHECK(wdef->mobRoutines.size() == 1 && wdef->mobRoutines[0].name == "CAMPFIRE");
    CHECK(wdef->roomGuilds.size() == 1 && wdef->roomGuilds[0].label == "BARRACKS");
    }

  // saveRulesState / loadRulesState round-trip (knownDialogs, PerDist, attitudes)
  rules.markKnownDialog("m7b_game:intro_dlg");
  CHECK(rules.hasKnownDialog("m7b_game:intro_dlg"));
  std::vector<uint8_t> buf;
  {
    Tempest::MemWriter w(buf);
    Serialize fout(w);
    fout.setEntry("game/mod-rules-state");
    rules.saveRulesState(fout);
  }
  modkit::ModGameRules loaded(modkit::ModGameRules::Config{"m7b_game", "m7b_game:hero", 12345u, {}, {}});
  loaded.setContentRegistry(&reg);
  CHECK(!loaded.hasKnownDialog("m7b_game:intro_dlg"));
  {
    Tempest::MemReader r(buf.data(), buf.size());
    Serialize fin(r);
    CHECK(fin.setEntry("game/mod-rules-state"));
    loaded.loadRulesState(fin);
  }
  CHECK(loaded.hasKnownDialog("m7b_game:intro_dlg"));
  CHECK(loaded.percRanges().at(PERC_ASSESSDAMAGE, 0) == 9999);
  CHECK(loaded.percRanges().at(PERC_DRAWWEAPON, 0) == 500);
  }

// --- Part A.5: Phase M7c SpellTag, ModStateSymbolBridge, RpgHeroControls & RpgTrophyRuntime ---
void testPartA5M7cEffectsSpellsTrophiesParity(const fs::path& tmpRoot) {
  std::printf("[M7c A.5] SpellTag, ModStateSymbolBridge, RpgHeroControls & RpgTrophyRuntime...\n");
  const fs::path dir = tmpRoot / "m7c_parity_game";
  fs::remove_all(dir);
  fs::create_directories(dir / "data");

  writeTextFile(dir / "mod.json", R"JSON({
    "id": "m7c_game",
    "version": "1.0.0",
    "kind": "game",
    "sdk_api": "^4.0",
    "game": {
      "title": "M7c Parity",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "m7c_game:hero"
    },
    "data": ["data/rules.json", "data/npcs.json", "data/spells.json", "data/strings.json"]
  })JSON");
  writeTextFile(dir / "data" / "rules.json", R"JSON({
    "rules": { "id": "m7c_game:rules" }
  })JSON");
  writeTextFile(dir / "data" / "npcs.json", R"JSON({
    "npcs": [{ "id": "m7c_game:hero", "name": "Hero", "guild": 1, "level": 1 }]
  })JSON");
  writeTextFile(dir / "data" / "spells.json", R"JSON({
    "spells": [
      { "id": "m7c_game:fire_rain", "name": "Fire Rain", "vfx": "spellFX_FIRERAIN", "cost_mana": 100, "damage": 500 }
    ]
  })JSON");
  writeTextFile(dir / "data" / "strings.json", R"JSON({
    "strings": [
      { "id": "m7c_game:print_teleporttoofaraway", "category": "ui", "text": { "default": "Too far away!" } }
    ]
  })JSON");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadStandaloneGame(dir, {}, reg, warnings, err));
  CHECK(err.empty());

  modkit::ModGameRules rules(modkit::ModGameRules::Config{"m7c_game", "m7c_game:hero", 99u, {}, {}});
  rules.setContentRegistry(&reg);
  rules.setModStateStore(&host.stateStore());

  // #2203: spellTag strips leading spellFX_ prefix so elemental physics matches FIRERAIN.
  const auto* splDef = reg.findSpell("m7c_game:fire_rain");
  CHECK(splDef != nullptr);
  if(splDef != nullptr)
    CHECK(rules.spellTag(splDef->runtimeId) == "FIRERAIN");

  // ModStateSymbolBridge works with zero GameScript/VM.
  auto* bridge = rules.symbolBridge();
  CHECK(bridge != nullptr);
  if(bridge != nullptr) {
    CHECK(bridge->getInt("XP_AMBIENT").value_or(0) == 50);
    CHECK(bridge->setInt("BELIARWEAPON_EQUIPPED", 1));
    CHECK(bridge->getInt("BELIARWEAPON_EQUIPPED").value_or(0) == 1);
    CHECK(bridge->getText("m7c_game:print_teleporttoofaraway").value_or("") == "Too far away!");
    }

  // RpgHeroControls pure helpers
  const auto loot1 = modkit::RpgHeroControls::selectEmptyLootKeys(10, reg.rules());
  const auto loot3 = modkit::RpgHeroControls::selectEmptyLootKeys(95, reg.rules());
  CHECK(loot1.messageKey == "PRINT_NOTHINGTOGET");
  CHECK(loot3.messageKey == "PRINT_NOTHINGTOGET03");

  // RpgTrophyRuntime talent matching
  modkit::RpgTrophyRuntime::MatchContext tctx;
  tctx.hasTalentIndex = [](size_t idx) { return idx == 3; };
  tctx.intConstant    = [](std::string_view k) -> std::optional<int32_t> {
    return (k == "TROPHY_FUR") ? std::optional<int32_t>(3) : std::nullopt;
    };
  tctx.randomDrawRoll = [](size_t drawIdx) -> std::optional<int32_t> {
    return (drawIdx == 0) ? std::optional<int32_t>(4) : std::nullopt;
    };
  modkit::TrophyDef tUncond; tUncond.talent = "unconditional";
  modkit::TrophyDef tNamed;  tNamed.talent  = "TROPHY_FUR";
  modkit::TrophyDef tRand;   tRand.talent   = "random_0"; tRand.chanceThreshold = 5; tRand.chanceExact = false;
  modkit::TrophyDef tRandNo; tRandNo.talent = "random_0"; tRandNo.chanceThreshold = 3; tRandNo.chanceExact = true;
  CHECK(modkit::RpgTrophyRuntime::matchesTalent(tUncond, tctx));
  CHECK(modkit::RpgTrophyRuntime::matchesTalent(tNamed, tctx));
  CHECK(modkit::RpgTrophyRuntime::matchesTalent(tRand, tctx));
  CHECK(!modkit::RpgTrophyRuntime::matchesTalent(tRandNo, tctx));
  }

// --- Part A.6: Phase M7e-1 RpgCrimeRuntime, RpgPerceptionRuntime, RpgCombatFsmRuntime ---
void testPartA6M7eCrimePerceptionsCombatFsm(const fs::path& tmpRoot) {
  std::printf("[M7e A.6] RpgCrimeRuntime, RpgPerceptionRuntime & RpgCombatFsmRuntime via ModGameRules...\n");
  const fs::path repoRoot(MODKIT_REPO_ROOT);
  const fs::path gameDir = tmpRoot / "m7e_combat_game";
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
    if(closePos != std::string::npos) {
      wJson.insert(closePos, R"(,"waypoints":[{"name":"START","pos":[0,20,0]},{"name":"WP_GUARD","pos":[150,20,0]}])");
      writeTextFile(wjsonPath, wJson);
      }
  }

  writeTextFile(gameDir / "mod.json", R"JSON({
    "id": "m7e_game",
    "version": "1.0.0",
    "kind": "game",
    "sdk_api": "^4.0",
    "game": {
      "title": "M7e Combat Game",
      "entry_world": "meadow.zen",
      "start_waypoint": "START",
      "player_archetype": "m7e_game:hero"
    },
    "data": ["data/rules.json", "data/npcs.json", "data/items.json"]
  })JSON");
  writeTextFile(gameDir / "data" / "rules.json", R"JSON({
    "rules": {
      "id": "m7e_game:rules",
      "guild_ecology": { "fire_immune_guilds": [40] },
      "replenish_ammo": ["m7e_game:itrw_arrow", "m7e_game:itrw_bolt"],
      "progression": { "xp_per_victory": 25 },
      "perception_ranges": { "default": 1500, "active_max": 2800, "assessenemy": 1200 }
    }
  })JSON");
  writeTextFile(gameDir / "data" / "npcs.json", R"JSON({
    "npcs": [
      { "id": "m7e_game:hero",  "name": "Hero",  "guild": 0, "level": 1, "attrs": { "hp": 100, "hp_max": 100 } },
      { "id": "m7e_game:guard", "name": "Guard", "guild": 2, "level": 5, "attrs": { "hp": 120, "hp_max": 120 } },
      { "id": "m7e_game:sheep", "name": "Sheep", "guild": 26, "level": 1, "attrs": { "hp": 40, "hp_max": 40 } }
    ]
  })JSON");
  writeTextFile(gameDir / "data" / "items.json", R"JSON({
    "items": [
      {
        "id": "m7e_game:elixir",
        "name": "Elixir",
        "value": 100,
        "main_flag": 32,
        "hotkey_group": "health",
        "use_effects": [{ "type": "restore", "stat": "hp", "amount": 50 }]
      },
      {
        "id": "m7e_game:itrw_arrow",
        "name": "Arrow",
        "value": 1,
        "main_flag": 8
      },
      {
        "id": "m7e_game:itrw_bolt",
        "name": "Bolt",
        "value": 1,
        "main_flag": 8
      },
      {
        "id": "m7e_game:quest_arrow",
        "name": "Quest Arrow",
        "value": 10,
        "main_flag": 8,
        "flags": 4096
      },
      {
        "id": "m7e_game:itrw_bow",
        "name": "Hunting Bow",
        "value": 120,
        "main_flag": 4,
        "flags": 524288
      },
      {
        "id": "m7e_game:itrw_crossbow",
        "name": "Light Crossbow",
        "value": 160,
        "main_flag": 4,
        "flags": 1048576
      }
    ]
  })JSON");

  const std::string gameArg = gameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", nullptr);
  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreArg.c_str());

  const char* argv[] = {
    "gothic-modkit-m5d-contract", "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(), "-nomenu", "-nointro"
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.setupGlobalScripts();
  GameMusic music;
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* rules  = dynamic_cast<modkit::ModGameRules*>(session->rules());
  const auto& reg = session->contentRegistry();
  CHECK(world != nullptr && rules != nullptr);
  if(world == nullptr || rules == nullptr)
    return;

  Npc* hero = world->player();
  const auto guardOpt = reg.runtimeIdOfNpc("m7e_game:guard");
  const auto sheepOpt = reg.runtimeIdOfNpc("m7e_game:sheep");
  CHECK(hero != nullptr && guardOpt.has_value() && sheepOpt.has_value());
  Npc* guard = guardOpt ? world->addNpc(*guardOpt, "WP_GUARD") : nullptr;
  Npc* sheep = sheepOpt ? world->addNpc(*sheepOpt, "WP_GUARD") : nullptr;
  CHECK(guard != nullptr && sheep != nullptr);
  if(hero == nullptr || guard == nullptr || sheep == nullptr)
    return;

  // 1. RpgCrimeRuntime via ModStateSymbolBridge
  auto* bridge = rules->symbolBridge();
  CHECK(bridge != nullptr);
  guard->mutableHandle().guild = int32_t(GIL_MIL); // belongs to city (jurisdiction index 1)
  CHECK(modkit::RpgCrimeRuntime::belongsToCity(*guard, reg.rules()));
  modkit::RpgCrimeRuntime::memorizePlayerCrime(*guard, *hero, modkit::RpgCrimeRuntime::kDefaultCrimeTheft,
                                               reg.rules(), 2, bridge);
  CHECK(modkit::RpgCrimeRuntime::playerCrime(*guard, reg.rules(), 2, bridge) ==
        modkit::RpgCrimeRuntime::kDefaultCrimeTheft);
  CHECK(modkit::RpgCrimeRuntime::greatestPetzCrime(*guard, reg.rules(), bridge) ==
        modkit::RpgCrimeRuntime::kDefaultCrimeTheft);
  CHECK(modkit::RpgCrimeRuntime::totalPetzCounter(*guard, reg.rules(), bridge) == 1);
  // Absolution clears witness crime
  bridge->setInt("ABSOLUTIONLEVEL_CITY", 1);
  CHECK(modkit::RpgCrimeRuntime::playerCrime(*guard, reg.rules(), 2, bridge) ==
        modkit::RpgCrimeRuntime::kDefaultCrimeNone);
  // callGuards triggers $ALARM on AR_GUARDCALLEDTOTHIEF
  guard->mutableHandle().aivar[modkit::RpgCrimeRuntime::kAttackReasonAivar] = 9; // AR_GUARDCALLEDTOTHIEF
  std::string shouted;
  modkit::RpgCrimeRuntime::CallGuardsCallbacks gcb;
  gcb.shout = [&](Npc&, Npc*, std::string_view line, bool) { shouted = std::string(line); };
  modkit::RpgCrimeRuntime::callGuards(*guard, hero, rules->guildTableRef(), bridge, gcb);
  CHECK(shouted == "$ALARM");

  // 2. RpgPerceptionRuntime presets & dispatch through ModGameRules
  const ScriptFn assessDmgFn  = rules->findFunction("B_ASSESSDAMAGE");
  const ScriptFn assessMgkFn  = rules->findFunction("B_ASSESSMAGIC");
  const ScriptFn mmAssessDmg  = rules->findFunction("B_MM_ASSESSDAMAGE");
  CHECK(assessDmgFn.isValid() && assessMgkFn.isValid() && mmAssessDmg.isValid());
  CHECK(rules->playerPercAssessMagic() == assessMgkFn);
  modkit::RpgPerceptionRuntime::applyPreset(*world, *guard, modkit::PerceptionPreset::Normal, &reg.rules());
  CHECK(guard->sensesRange() == 2800);
  // Sheep flees when damaged (B_MM_ASSESSDAMAGE -> ZS_MM_FLEE)
  sheep->mutableHandle().guild = int32_t(GIL_SHEEP);
  rules->invokeState(sheep, hero, nullptr, mmAssessDmg);
  CHECK(sheep->target() == hero);

  // 3. RpgCombatFsmRuntime via ModGameRules::findFunction / aiState / invokeState
  const ScriptFn healInit   = rules->findFunction("ZS_HEALSELF");
  const ScriptFn healLoop   = rules->findFunction("ZS_HEALSELF_LOOP");
  const ScriptFn fleeInit   = rules->findFunction("ZS_FLEE");
  const ScriptFn fleeEnd    = rules->findFunction("ZS_FLEE_END");
  const ScriptFn freezeInit = rules->findFunction("ZS_MAGICFREEZE");
  const ScriptFn freezeLoop = rules->findFunction("ZS_MAGICFREEZE_LOOP");
  const ScriptFn deadInit   = rules->findFunction("ZS_DEAD");
  const ScriptFn uncInit    = rules->findFunction("ZS_UNCONSCIOUS");
  const ScriptFn uncLoop    = rules->findFunction("ZS_UNCONSCIOUS_LOOP");
  const ScriptFn atkInit    = rules->findFunction("ZS_ATTACK");
  CHECK(healInit.isValid() && healLoop.isValid() && fleeInit.isValid() && fleeEnd.isValid() &&
        freezeInit.isValid() && freezeLoop.isValid() && deadInit.isValid() &&
        uncInit.isValid() && uncLoop.isValid() && atkInit.isValid());
  CHECK(rules->aiState(atkInit).mname == "ZS_ATTACK");
  CHECK(rules->aiState(deadInit).funcIni == deadInit.ptr);

  // ZS_HEALSELF consumes declarative potion when wounded and ends when full HP
  guard->changeAttribute(ATR_HITPOINTS, -30, false);
  const auto potOpt = reg.runtimeIdOfItem("m7e_game:elixir");
  CHECK(potOpt.has_value());
  if(potOpt)
    guard->addItem(*potOpt, 1);
  CHECK(rules->invokeState(guard, nullptr, nullptr, healInit) == 0);
  CHECK(rules->invokeState(guard, nullptr, nullptr, healLoop) == 0); // LOOP_CONTINUE (queued potion)
  guard->changeAttribute(ATR_HITPOINTS, 30, false);
  CHECK(rules->invokeState(guard, nullptr, nullptr, healLoop) == 1); // LOOP_END (full HP)

  // ZS_MAGICFREEZE deals 2x damage (4 HP) to Fire Golem on second tick
  guard->mutableHandle().guild = int32_t(GIL_FIREGOLEM);
  const int32_t hpBeforeFreeze = guard->attribute(ATR_HITPOINTS);
  CHECK(rules->invokeState(guard, hero, nullptr, freezeInit) == 0);
  guard->setStateTime(1000);
  CHECK(rules->invokeState(guard, hero, nullptr, freezeLoop) == 0);
  CHECK(guard->attribute(ATR_HITPOINTS) == hpBeforeFreeze - 4);
  guard->mutableHandle().guild = int32_t(GIL_MIL);

  // ZS_UNCONSCIOUS wakes up after 20s and awards victory XP once (AIV_VictoryXPGiven = aivar[16])
  const int32_t expBeforeUnc = hero->handle().exp;
  CHECK(rules->invokeState(guard, hero, nullptr, uncInit) == 0);
  CHECK(hero->handle().exp == expBeforeUnc + 125);
  CHECK(guard->handle().aivar[16] == 1);
  guard->setStateTime(5000);
  CHECK(rules->invokeState(guard, hero, nullptr, uncLoop) == 0);
  guard->setStateTime(20000);
  CHECK(rules->invokeState(guard, hero, nullptr, uncLoop) == 1);

  // Subsequent ZS_DEAD does NOT double-award XP when already knocked out; fresh defeat awards 125 XP
  CHECK(rules->invokeState(guard, hero, nullptr, deadInit) == 0);
  CHECK(hero->handle().exp == expBeforeUnc + 125);
  guard->mutableHandle().aivar[16] = 0;
  const int32_t expBefore = hero->handle().exp;
  CHECK(rules->invokeState(guard, hero, nullptr, deadInit) == 0);
  CHECK(hero->handle().exp == expBefore + 125);

  // ZS_ATTACK_LOOP replenishes standard munition for ranged NPCs (< 10 -> +10), skips mission ammo & player (#2216)
  const ScriptFn atkLoop = rules->findFunction("ZS_ATTACK_LOOP");
  CHECK(atkLoop.isValid());
  const auto arrowOpt  = reg.runtimeIdOfItem("m7e_game:itrw_arrow");
  const auto boltOpt   = reg.runtimeIdOfItem("m7e_game:itrw_bolt");
  const auto qArrowOpt = reg.runtimeIdOfItem("m7e_game:quest_arrow");
  const auto bowOpt    = reg.runtimeIdOfItem("m7e_game:itrw_bow");
  const auto cbowOpt   = reg.runtimeIdOfItem("m7e_game:itrw_crossbow");
  CHECK(arrowOpt.has_value() && boltOpt.has_value() && qArrowOpt.has_value() &&
        bowOpt.has_value() && cbowOpt.has_value());
  if(arrowOpt && boltOpt && qArrowOpt && bowOpt && cbowOpt) {
    Item* bow = guard->addItem(*bowOpt, 1);
    CHECK(bow != nullptr);
    if(bow != nullptr) {
      bow->mutableHandle().munition = int32_t(*arrowOpt);
      guard->useItem(*bowOpt, Item::NSLOT, true);
      CHECK(guard->currentRangedWeapon() != nullptr);
      guard->setTarget(hero);
      CHECK(guard->itemCount(*arrowOpt) == 0);
      CHECK(rules->invokeState(guard, hero, nullptr, atkLoop) == 0);
      CHECK(guard->itemCount(*arrowOpt) == 10);
      // Already at 10 -> no extra arrows granted
      CHECK(rules->invokeState(guard, hero, nullptr, atkLoop) == 0);
      CHECK(guard->itemCount(*arrowOpt) == 10);
      // Below 10 (5 arrows) -> topped up by +10 to 15
      guard->delItem(*arrowOpt, 5);
      CHECK(guard->itemCount(*arrowOpt) == 5);
      CHECK(rules->invokeState(guard, hero, nullptr, atkLoop) == 0);
      CHECK(guard->itemCount(*arrowOpt) == 15);
      // Mission ammo is never replenished
      bow->mutableHandle().munition = int32_t(*qArrowOpt);
      CHECK(rules->invokeState(guard, hero, nullptr, atkLoop) == 0);
      CHECK(guard->itemCount(*qArrowOpt) == 0);
      bow->mutableHandle().munition = int32_t(*arrowOpt);
      guard->unequipItem(*bowOpt);
      }

    Item* cbow = guard->addItem(*cbowOpt, 1);
    CHECK(cbow != nullptr);
    if(cbow != nullptr) {
      cbow->mutableHandle().munition = int32_t(*boltOpt);
      guard->useItem(*cbowOpt, Item::NSLOT, true);
      CHECK(guard->itemCount(*boltOpt) == 0);
      CHECK(rules->invokeState(guard, hero, nullptr, atkLoop) == 0);
      CHECK(guard->itemCount(*boltOpt) == 10);
      guard->unequipItem(*cbowOpt);
      }

    // Player never receives free ammo from ZS_ATTACK_LOOP
    Item* heroBow = hero->addItem(*bowOpt, 1);
    CHECK(heroBow != nullptr);
    if(heroBow != nullptr) {
      heroBow->mutableHandle().munition = int32_t(*arrowOpt);
      hero->useItem(*bowOpt, Item::NSLOT, true);
      hero->setTarget(guard);
      CHECK(hero->itemCount(*arrowOpt) == 0);
      CHECK(rules->invokeState(hero, guard, nullptr, atkLoop) == 0);
      CHECK(hero->itemCount(*arrowOpt) == 0);
      hero->unequipItem(*bowOpt);
      hero->setTarget(nullptr);
      }
    guard->setTarget(nullptr);
    }

  // Reverse symbolName lookup exposes native combat & perception function names (needed by isPlayerEnabledState)
  CHECK(rules->symbolName(freezeInit.ptr) == "ZS_MAGICFREEZE");
  const ScriptFn restartInflate = rules->findFunction("B_RESTARTINFLATE");
  CHECK(restartInflate.isValid());
  CHECK(rules->symbolName(restartInflate.ptr) == "B_RESTARTINFLATE");

  // B_ASSESSUSEMOB on unowned/non-container interaction does NOT record theft or start combat
  const ScriptFn useMobFn = rules->findFunction("B_ASSESSUSEMOB");
  CHECK(useMobFn.isValid());
  const int32_t crimeBeforeMob = modkit::RpgCrimeRuntime::totalPetzCounter(*guard, reg.rules(), bridge);
  guard->setTarget(nullptr);
  rules->invokeState(guard, hero, nullptr, useMobFn);
  CHECK(modkit::RpgCrimeRuntime::totalPetzCounter(*guard, reg.rules(), bridge) == crimeBeforeMob);
  CHECK(guard->target() == nullptr);

  // ZS_REACTTOWEAPON_LOOP ends without escalating when player has sheathed weapon (WeaponState::NoWeapon)
  const ScriptFn reactWeaponLoop = rules->findFunction("ZS_REACTTOWEAPON_LOOP");
  CHECK(reactWeaponLoop.isValid());
  guard->setStateTime(5000);
  CHECK(rules->invokeState(guard, hero, nullptr, reactWeaponLoop) == 1);
  CHECK(guard->target() == nullptr);

  // B_ASSESSENTERROOM in public/unowned outdoor space does NOT start eviction
  const ScriptFn enterRoomFn = rules->findFunction("B_ASSESSENTERROOM");
  CHECK(enterRoomFn.isValid());
  rules->invokeState(guard, hero, nullptr, enterRoomFn);
  CHECK(guard->currentState() != rules->findFunction("ZS_CLEARROOM"));

  // B_RESTARTFREEZE does NOT reset stateTime when lastHitSpellId is unrelated (0)
  const ScriptFn restartFreeze = rules->findFunction("B_RESTARTFREEZE");
  CHECK(restartFreeze.isValid());
  guard->setStateTime(4000);
  rules->invokeState(guard, hero, nullptr, restartFreeze);
  CHECK(guard->stateTime() >= 4000u);

  // B_ASSESSMURDER ignores non-human, non-sheep monster victims (e.g. wolf)
  const ScriptFn assessMurder = rules->findFunction("B_ASSESSMURDER");
  CHECK(assessMurder.isValid());
  sheep->mutableHandle().guild = 27; // GIL_WOLF
  const int32_t crimeBeforeWolf = modkit::RpgCrimeRuntime::totalPetzCounter(*guard, reg.rules(), bridge);
  guard->setTarget(nullptr);
  rules->invokeState(guard, hero, sheep, assessMurder);
  CHECK(modkit::RpgCrimeRuntime::totalPetzCounter(*guard, reg.rules(), bridge) == crimeBeforeWolf);
  CHECK(guard->target() == nullptr);

  // Installed levelUpCallback is forwarded on ZS_DEAD victory XP level-up
  bool levelUpHookCalled = false;
  rules->setLevelUpCallback([&](const modkit::LevelUpHookInput&) {
    levelUpHookCalled = true;
    modkit::LevelUpHookResult r;
    r.modified = true;
    r.lpGained = 20;
    r.hpGained = 30;
    return r;
    });
  guard->mutableHandle().aivar[16] = 0;
  hero->mutableHandle().exp_next = hero->handle().exp + 10;
  rules->invokeState(guard, hero, nullptr, deadInit);
  CHECK(levelUpHookCalled);

  // --- Wave M7e-2 (#2208 fixes + shrink/burn/pyro + pickpocket + story_hooks.luau) ---
  // 1. #2208 item 1: ZS_CLEARROOM_LOOP ends immediately when player has left the owned room
  const ScriptFn clearRoomLoop = rules->findFunction("ZS_CLEARROOM_LOOP");
  CHECK(clearRoomLoop.isValid());
  guard->setTarget(nullptr);
  guard->setStateTime(5000);
  CHECK(rules->invokeState(guard, hero, nullptr, clearRoomLoop) == 1);
  CHECK(guard->target() == nullptr);

  // 2. #2208 item 2: B_ASSESSMAGICSLEEPTALK is appended after existing IDs (preserving serialized IDs)
  const ScriptFn magicSleepTalk = rules->findFunction("B_ASSESSMAGICSLEEPTALK");
  CHECK(magicSleepTalk.isValid());
  CHECK(magicSleepTalk.ptr == modkit::RpgPerceptionRuntime::PerceptionFnIdBase + 39u);
  CHECK(rules->findFunction("B_MM_ASSESSDAMAGE").ptr == modkit::RpgPerceptionRuntime::PerceptionFnIdBase + 35u);
  CHECK(rules->symbolName(magicSleepTalk.ptr) == "B_ASSESSMAGICSLEEPTALK");
  rules->invokeState(guard, hero, nullptr, magicSleepTalk);

  // B_STOPMAGICBURN preserves retaliation (human attacks / monster turns hostile)
  const ScriptFn stopBurn = rules->findFunction("B_STOPMAGICBURN");
  CHECK(stopBurn.isValid());
  guard->setTarget(nullptr);
  rules->invokeState(guard, hero, nullptr, stopBurn);
  CHECK(guard->target() == hero);
  sheep->setTempAttitude(ATT_NEUTRAL);
  rules->invokeState(sheep, hero, nullptr, stopBurn);
  CHECK(rules->personAttitude(*sheep, *hero) == ATT_HOSTILE);

  // 3. #2208 item 3: Full 14-step ZS_MAGICSHRINK -> weakens HP/STR/protections by 90% and transitions to ZS_MAGICSHRUNK
  const ScriptFn shrinkInit = rules->findFunction("ZS_MAGICSHRINK");
  const ScriptFn shrinkLoop = rules->findFunction("ZS_MAGICSHRINK_LOOP");
  const ScriptFn shrunkInit = rules->findFunction("ZS_MAGICSHRUNK");
  CHECK(shrinkInit.isValid() && shrinkLoop.isValid() && shrunkInit.isValid());
  sheep->mutableHandle().attribute[ATR_HITPOINTS]    = 100;
  sheep->mutableHandle().attribute[ATR_HITPOINTSMAX] = 100;
  sheep->mutableHandle().attribute[ATR_STRENGTH]     = 100;
  sheep->changeProtection(PROT_EDGE, 50);
  sheep->changeProtection(PROT_FLY, 40);
  CHECK(rules->invokeState(sheep, hero, nullptr, shrinkInit) == 0);
  CHECK(sheep->handle().aivar[42] == 0);
  for(int step = 0; step < 14; ++step)
    CHECK(rules->invokeState(sheep, hero, nullptr, shrinkLoop) == 0);
  CHECK(sheep->handle().aivar[42] == 14);
  CHECK(sheep->attribute(ATR_HITPOINTS) == 10);
  CHECK(sheep->attribute(ATR_HITPOINTSMAX) == 10);
  CHECK(sheep->attribute(ATR_STRENGTH) == 10);
  CHECK(sheep->protection(PROT_EDGE) == 5);
  CHECK(sheep->protection(PROT_FLY) == 0);
  CHECK(rules->invokeState(sheep, hero, nullptr, shrinkLoop) == 1);
  CHECK(sheep->handle().start_aistate == int32_t(shrunkInit.ptr));

  // 4. ZS_PYRO & ZS_MAGICBURNSHORT & B_RESTARTBURN
  const ScriptFn pyroLoop      = rules->findFunction("ZS_PYRO_LOOP");
  const ScriptFn burnShortLoop = rules->findFunction("ZS_MAGICBURNSHORT_LOOP");
  const ScriptFn restartBurn   = rules->findFunction("B_RESTARTBURN");
  CHECK(pyroLoop.isValid() && burnShortLoop.isValid() && restartBurn.isValid());
  guard->mutableHandle().attribute[ATR_HITPOINTS] = 100;
  guard->setStateTime(1000);
  CHECK(rules->invokeState(guard, hero, nullptr, pyroLoop) == 0);
  CHECK(guard->attribute(ATR_HITPOINTS) == 80);
  guard->setStateTime(1000);
  CHECK(rules->invokeState(guard, hero, nullptr, burnShortLoop) == 1);
  CHECK(guard->attribute(ATR_HITPOINTS) == 79);

  // 5. RpgCrimeRuntime pickpocket check & progressive XP
  hero->mutableHandle().attribute[ATR_DEXTERITY] = 35;
  hero->setTalentSkill(TALENT_PICKPOCKET, 1);
  guard->mutableHandle().aivar[6] = 0; // not yet robbed
  CHECK(modkit::RpgCrimeRuntime::canPickpocket(*guard, *hero, 40, 120, bridge, true));
  CHECK(bridge->getInt("THEFTDEXGLOB").value_or(0) == 40);
  CHECK(bridge->getInt("THEFTGOLDGLOB").value_or(0) == 120);
  const int32_t xp1 = modkit::RpgCrimeRuntime::computePickpocketXp(bridge);
  const int32_t xp2 = modkit::RpgCrimeRuntime::computePickpocketXp(bridge);
  CHECK(xp1 == 50 && xp2 == 60); // level rises on 2nd victim -> +10 XP
  modkit::RpgCrimeRuntime::decrementPickpocketVictimCount(bridge);
  CHECK(bridge->getInt("VICTIMCOUNT").value_or(0) == 1);

  // 6. Verify G2 story_hooks.luau pattern runs cleanly in ModHost (dragons, bosses, chapter markers)
  {
    const fs::path shDir = tmpRoot / "m7e2_story_hooks_mod";
    fs::remove_all(shDir);
    fs::create_directories(shDir / "scripts");
    writeTextFile(shDir / "mod.json", R"JSON({
      "id": "m7e2_story_hooks",
      "version": "1.0.0",
      "sdk_api": "^4.0",
      "scripts": ["scripts/story_hooks.luau"]
    })JSON");
    writeTextFile(shDir / "scripts" / "story_hooks.luau", R"LUAU(
      local function bareUpper(sym)
        if type(sym) ~= "string" then return "" end
        local colon = string.find(sym, ":", 1, true)
        if colon ~= nil then sym = string.sub(sym, colon + 1) end
        return string.upper(sym)
      end
      local DRAGONS = {
        DRAGON_SWAMP = "SWAPDRAGNISDEAD", DRAGON_ROCK = "RCKDRAGNISDEAD",
        DRAGON_FIRE = "FREDRAGNISDEAD", DRAGON_ICE = "ICDRAGNISDEAD",
      }
      events.on("modkit:npc_death", function(ev)
        local sym = bareUpper(ev.victim_symbol)
        local df = DRAGONS[sym]
        if df ~= nil and query.flag(df) == 0 then
          world.transaction(function(tx)
            tx:set_flag(df, 1)
            tx:add_flag("MIS_KILLEDDRAGONS", 1)
            local n = 0
            for _, f in pairs(DRAGONS) do
              if f == df or query.flag(f) ~= 0 then n = n + 1 end
            end
            if n >= 4 then tx:set_flag("MIS_ALLDRAGONSDEAD", 1) end
          end)
        elseif sym == "BDT_1090_ADDON_RAVEN" then
          world.transaction(function(tx) tx:set_flag("RAVENISDEAD", 1) end)
        end
      end)
      events.on("modkit:chapter_changed", function(ev)
        if ev.chapter == 6 and query.flag("STARTUP_DRAGONISLAND_ENTERED") == 0 then
          world.transaction(function(tx) tx:set_flag("STARTUP_DRAGONISLAND_ENTERED", 1) end)
        end
      end)
    )LUAU");

    modkit::ContentRegistry shReg;
    modkit::ModHost shHost;
    std::vector<std::string> shWarn;
    std::string shErr;
    const fs::path shModsRoot = tmpRoot / "m7e2_sh_mods";
    fs::remove_all(shModsRoot);
    fs::create_directories(shModsRoot);
    fs::rename(shDir, shModsRoot / "m7e2_story_hooks");
    CHECK(shHost.loadFromDirectory(shModsRoot, shReg, shWarn, shErr));
    CHECK(shErr.empty());
    // Subscribing to modkit:npc_death alone must enable FlagNpcLifecycleListener (for npc_damage.cpp dispatch)
    CHECK(shHost.hasNpcLifecycleListener());
    CHECK(!shHost.hasCombatHitListener());

    modkit::HeadlessWorldAdapter hwa(shReg);
    shHost.dispatchNpcDeath(hwa, sheep->entityId(), "base_gothic:dragon_swamp", hero->entityId(), "PC_HERO");
    shHost.dispatchNpcDeath(hwa, sheep->entityId(), "base_gothic:dragon_rock",  hero->entityId(), "PC_HERO");
    shHost.dispatchNpcDeath(hwa, sheep->entityId(), "base_gothic:dragon_fire",  hero->entityId(), "PC_HERO");
    shHost.dispatchNpcDeath(hwa, sheep->entityId(), "base_gothic:dragon_ice",   hero->entityId(), "PC_HERO");
    shHost.dispatchNpcDeath(hwa, guard->entityId(), "base_gothic:bdt_1090_addon_raven", hero->entityId(), "PC_HERO");
    shHost.emitEvent(hwa, modkit::ModEvent{"modkit:chapter_changed", {{"chapter", int64_t(6)}}});

    CHECK(modkit::RpgStoryRuntime::flag(shHost.stateStore(), "MIS_KILLEDDRAGONS") == 4);
    CHECK(modkit::RpgStoryRuntime::flag(shHost.stateStore(), "MIS_ALLDRAGONSDEAD") == 1);
    CHECK(modkit::RpgStoryRuntime::flag(shHost.stateStore(), "RAVENISDEAD") == 1);
    CHECK(modkit::RpgStoryRuntime::flag(shHost.stateStore(), "STARTUP_DRAGONISLAND_ENTERED") == 1);
    CHECK(!shHost.statuses().empty() && shHost.statuses()[0].faultCount == 0u);
  }
  }

// --- Part B: Live Gothic II base_gothic story export + 0-C++-edit mod overlay + save/load ---
void testPartBLiveGothic2(const fs::path& explicitBase, const fs::path& tmpRoot) {
  std::printf("[M5d B] Live Gothic II base_gothic story export + 0-C++-edit overlay + save/load...\n");
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  fs::path gothicDir = "/Volumes/DevSSD/Dev/games/Gothic II";
  if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && envG2[0] != '\0')
    gothicDir = fs::path(envG2);

  const std::string g2Str   = gothicDir.string();
  const std::string coreStr = (repoRoot / "assets" / "engine-core").string();

  const fs::path modsRoot = tmpRoot / "g2_m5d_mods";
  const fs::path modDir   = modsRoot / "m5d_overlay_mod";
  fs::remove_all(modsRoot);

  writeTextFile(modDir / "mod.json", R"JSON({
    "id": "m5d_overlay_mod",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "dependencies": ["base_gothic"],
    "data": ["data/story.json"],
    "patches": ["patches/m5d.json"],
    "scripts": ["scripts/main.luau"]
  })JSON");

  writeTextFile(modDir / "data" / "story.json", R"JSON({
    "quests": [
      { "id": "m5d_overlay_mod:bosper_pelts", "title": "Rare Pelts for Bosper", "section": "mission" }
    ],
    "dialogs": [
      {
        "id": "m5d_overlay_mod:bosper_custom_dlg",
        "npc": "VLK_413_BOSPER",
        "title": "Any rare pelts needed?",
        "nr": 5,
        "permanent": true,
        "actions": [
          { "kind": "quest_start", "target": "m5d_overlay_mod:bosper_pelts" },
          { "kind": "set_flag",    "target": "bosper_asked", "value": 1 }
        ],
        "choices": [
          {
            "id": "accept_hunt",
            "title": "I'll hunt them down.",
            "nr": 1,
            "end_dialog": true,
            "actions": [
              { "kind": "quest_entry", "target": "m5d_overlay_mod:bosper_pelts", "text": "Hunting rare wolves." },
              { "kind": "set_flag",    "target": "bosper_hunting", "value": 1 }
            ]
          }
        ]
      },
      {
        "id": "m5d_overlay_mod:bosper_ch2_only",
        "npc": "VLK_413_BOSPER",
        "title": "Chapter 2 pelts?",
        "nr": 6,
        "permanent": true,
        "requires_chapter_min": 2,
        "lines": [
          { "speaker": "npc", "text": "Fine pelts in Chapter 2.", "audio": "DIA_BOSPER_TRADE_11_00", "anim": "T_DIALOGGESTURE_01" }
        ],
        "actions": [
          { "kind": "open_trade" }
        ]
      },
      {
        "id": "m5d_overlay_mod:bosper_after_stock",
        "npc": "VLK_413_BOSPER",
        "title": "After stock intro",
        "nr": 7,
        "permanent": true,
        "requires_known_dialogs": ["base_gothic:dia_bosper_hallo"]
      }
    ],
    "triggers": [
      {
        "id": "m5d_overlay_mod:secret_shrine",
        "handler": "M5D_SECRET_SHRINE_TRIGGER",
        "once": true,
        "actions": [
          { "kind": "set_flag", "target": "shrine_blessed", "value": 1 },
          { "kind": "trigger",  "target": "M5D_NESTED_TRIGGER" }
        ]
      },
      {
        "id": "m5d_overlay_mod:nested_shrine",
        "handler": "M5D_NESTED_TRIGGER",
        "once": false,
        "actions": [
          { "kind": "set_flag", "target": "nested_default_ran", "value": 1 }
        ]
      },
      {
        "id": "m5d_overlay_mod:g2_multi_1",
        "handler": "M5D_G2_MULTI_TRIG",
        "once": true,
        "actions": [
          { "kind": "set_flag", "target": "g2_multi_1_ran", "value": 1 }
        ]
      },
      {
        "id": "m5d_overlay_mod:g2_multi_2",
        "handler": "M5D_G2_MULTI_TRIG",
        "once": true,
        "actions": [
          { "kind": "set_flag", "target": "g2_multi_2_ran", "value": 1 }
        ]
      }
    ]
  })JSON");

  writeTextFile(modDir / "patches" / "m5d.json", R"JSON({
    "patches": [
      { "domain": "chapters", "target": "base_gothic:chapter_2", "op": "set", "field": "subtitle", "value": "Return to the Valley (M5d)" },
      {
        "domain": "dialogs",
        "target": "base_gothic:dia_bosper_trade",
        "op": "set",
        "field": "choices",
        "value": [
          { "id": "patched_sub", "title": "Patched stock sub-choice", "nr": 7 }
        ]
      },
      {
        "domain": "dialogs",
        "target": "base_gothic:dia_bosper_exit",
        "op": "set",
        "field": "requires_flags",
        "value": ["allow_bosper_exit"]
      },
      {
        "domain": "dialogs",
        "target": "base_gothic:dia_bosper_exit",
        "op": "set",
        "field": "actions",
        "value": [
          { "kind": "set_flag", "target": "stock_exit_action_ran", "value": 1 },
          { "kind": "give_xp",  "value": 600 }
        ]
      },
      {
        "domain": "dialogs",
        "target": "base_gothic:dia_bennet_wannasmithore",
        "op": "set",
        "field": "actions",
        "value": [
          { "kind": "set_flag", "target": "bennet_ore_action_ran", "value": 1 }
        ]
      }
    ]
  })JSON");

  writeTextFile(modDir / "scripts" / "main.luau", R"LUAU(
    events.on("quest.changed", function(ev)
      world.transaction(function(tx)
        tx:add_flag("g2_quest_events", 1)
        if ev.quest_id == "M5D_STOCK_TOPIC" and ev.entry == "Final entry" then
          tx:set_flag("stock_final_status_success", ev.status == "success" and 1 or 0)
        end
      end)
    end)

    hooks.register("dialog.choices", "m5d_overlay_mod:bosper_custom_dlg", function(ctx)
      return {
        { id = "ask_reward", title = "What is the reward?", nr = 2 }
      }
    end)

    hooks.register("trigger.fire", "M5D_NESTED_TRIGGER", function(ctx)
      world.transaction(function(tx)
        tx:set_flag("nested_hook_intercepted", 1)
      end)
      return { handled = true }
    end)

    hooks.register("trigger.fire", "m5d_overlay_mod:g2_multi_2", function(ctx)
      world.transaction(function(tx)
        tx:set_flag("g2_multi_2_hooked", 1)
      end)
      return { cancel = true }
    end)

    hooks.register("chapter.enter", function(ctx)
      world.transaction(function(tx)
        tx:set_flag("stock_ch_enter_seen", ctx.chapter)
        tx:add_flag("stock_ch_attempts", 1)
      end)
      if query.flag("block_stock_ch") == 1 then
        return { cancel = true }
      end
      return nil
    end)
  )LUAU");

  if(!explicitBase.empty())
    setEnvVar("OPENGOTHIC_BASE", explicitBase.string().c_str());
  else
    setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_BASE_STORE", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", coreStr.c_str());
  const std::string modsStr = modsRoot.string();
  setEnvVar("OPENGOTHIC_MODS", modsStr.c_str());
  setEnvVar("OPENGOTHIC_MODS_DISABLED", nullptr);

  const char* argv[] = {
    "gothic-modkit-m5d-contract", "-g", g2Str.c_str(),
    "--engine-core", coreStr.c_str(), "-nomenu", "-nointro"
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources res;
  Gothic gothic;
  gothic.setupGlobalScripts();
  GameMusic music;

  std::vector<uint8_t> savedBytes;
  {
    auto session = std::make_unique<GameSession>("NEWWORLD.ZEN");
    auto* world  = session->world();
    auto* rules  = session->rules();
    const auto& reg = session->contentRegistry();
    auto& host = session->modHost();
    CHECK(world != nullptr && rules != nullptr);

    // 1. Verify lossless base_gothic story export
    CHECK(reg.questCount() > 50);
    CHECK(reg.dialogCount() > 500);
    CHECK(reg.chapterCount() >= 6);
    CHECK(reg.triggerCount() >= 5);

    size_t questsWithClosure = 0;
    for(const auto& [qid, q] : reg.quests()) {
      (void)qid;
      if(q.ownerMod == "base_gothic" && q.closeOnChapter >= 2)
        ++questsWithClosure;
      }
    CHECK(questsWithClosure > 10);

    size_t dialogsWithSymbols = 0;
    size_t tradeDialogs = 0;
    for(const auto& [did, d] : reg.dialogs()) {
      (void)did;
      if(d.ownerMod == "base_gothic") {
        if(!d.infoSymbol.empty())
          ++dialogsWithSymbols;
        if(d.trade)
          ++tradeDialogs;
        }
      }
    CHECK(dialogsWithSymbols > 200);
    CHECK(tradeDialogs > 10);

    const auto* ch2 = reg.findChapterByNumber(2);
    CHECK(ch2 != nullptr && ch2->subtitle == "Return to the Valley (M5d)");
    CHECK(!reg.resolveTriggers("ENTER_OLDWORLD_FIRSTTIME_TRIGGER").empty());

    // 2. Verify mod-added dialog + nested sub-choices (declarative + Luau hook) on live Bosper
    Npc* hero = world->player();
    const auto bosperOpt = reg.runtimeIdOfNpc("base_gothic:vlk_413_bosper");
    CHECK(hero != nullptr && bosperOpt.has_value());
    Npc* bosper = bosperOpt ? world->findNpcByInstance(*bosperOpt, 0) : nullptr;
    CHECK(bosper != nullptr);

    if(hero != nullptr && bosper != nullptr) {
      auto choices = rules->dialogChoices(hero->handlePtr(), bosper->handlePtr(), {}, false);
      auto it = std::find_if(choices.begin(), choices.end(), [](const DlgChoice& c) {
        return c.external == "modkit:m5d_overlay_mod:bosper_custom_dlg";
        });
      CHECK(it != choices.end());
      if(it != choices.end()) {
        session->dialogExec(*it, *hero, *bosper);
        CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "bosper_asked") == 1);
        CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "g2_quest_events") >= 1);

        auto sub = session->updateDialog(*it, *hero, *bosper);
        CHECK(sub.size() == 2);
        CHECK(sub[0].external == "modkit:m5d_overlay_mod:bosper_custom_dlg#accept_hunt");
        CHECK(sub[1].external == "modkit:m5d_overlay_mod:bosper_custom_dlg#ask_reward");
        const auto subRes = session->dialogExec(sub[0], *hero, *bosper);
        CHECK(subRes.endDialog);
        CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "bosper_hunting") == 1);
        }

      // 2b. Verify G2 KAPITEL change immediately unlocks chapter-gated mod dialogs & returns openTrade
      auto hasCh2Choice = [&](const std::vector<DlgChoice>& list) {
        return std::find_if(list.begin(), list.end(), [](const DlgChoice& c) {
          return c.external == "modkit:m5d_overlay_mod:bosper_ch2_only";
          });
        };
      CHECK(hasCh2Choice(choices) == choices.end());
      if(auto* gs = dynamic_cast<modkit::ModGameRules*>(session->rules());
         gs != nullptr && gs->storyPrograms() != nullptr && gs->storyPrograms()->isLoaded()) {
        auto* sp = gs->storyPrograms();
        auto previous = *baseNativeCatalog();
        previous.outputUnitSha256.clear();
        const auto legacy = baseStoryBindings({}, previous);
        CHECK(legacy.dialogSources == sp->bindings().dialogSources);
        CHECK(legacy.chapterGlobal == sp->bindings().chapterGlobal);
        CHECK(legacy.chapterTransition == sp->bindings().chapterTransition);
        CHECK(legacy.attributeCost.function == sp->bindings().attributeCost.function);
        CHECK(legacy.talentCost.function == sp->bindings().talentCost.function);
        CHECK(!reg.rulesProgressionPatched());
        const auto price = sp->callStoryFunction("B_GETLEARNCOSTATTRIBUTE", bosper, hero,
                                                 {hero, int32_t(ATR_STRENGTH)});
        CHECK(price.ok && price.returned.i == 1);
        CHECK(int32_t(sp->bindings().dialogSources.at("base_gothic:dia_bosper_exit")) == sp->symbolIndex("DIA_BOSPER_EXIT"));
        CHECK(!gs->symbolBridge()->isProgramDialog("m5d_overlay_mod:dia_bosper_exit"));
        // Verify Pass 2 requires_flags on stock dialog base_gothic:dia_bosper_exit gates availability
        auto hasStockExit = [&](const std::vector<DlgChoice>& list) {
          return std::find_if(list.begin(), list.end(), [&](const DlgChoice& c) {
            return c.handle != nullptr && sp->dialogName(c.handle->symbol_index()) == "DIA_BOSPER_EXIT";
            }) != list.end();
          };
        CHECK(!hasStockExit(choices));
        modkit::RpgStoryRuntime::setFlag(host.stateStore(), "allow_bosper_exit", 1);
        auto normAfter = rules->dialogChoices(hero->handlePtr(), bosper->handlePtr(), {}, false);
        CHECK(hasStockExit(normAfter));

        // Verify stock dialog knowledge (dlgKnownInfos) unlocks mod dialog requiring base_gothic:dia_bosper_hallo
        auto hasAfterStock = [&](const std::vector<DlgChoice>& list) {
          return std::find_if(list.begin(), list.end(), [](const DlgChoice& c) {
            return c.external == "modkit:m5d_overlay_mod:bosper_after_stock";
            }) != list.end();
          };
        CHECK(!hasAfterStock(normAfter));
        const auto halloId = sp->symbolIndex("DIA_BOSPER_HALLO");
        CHECK(halloId.has_value() && *halloId > 0);
        if(halloId && *halloId > 0)
          sp->setNpcInfoKnown(uint32_t(hero->instanceSymbol()), uint32_t(*halloId));
        CHECK(gs->hasKnownDialog("base_gothic:dia_bosper_hallo"));
        auto afterKnownChoices = rules->dialogChoices(hero->handlePtr(), bosper->handlePtr(), {}, false);
        CHECK(hasAfterStock(afterKnownChoices));

        sp->setGlobalInt("KAPITEL", 2);
        auto ch2Choices = rules->dialogChoices(hero->handlePtr(), bosper->handlePtr(), {}, false);
        auto ch2It = hasCh2Choice(ch2Choices);
        CHECK(ch2It != ch2Choices.end());
        if(ch2It != ch2Choices.end()) {
          const auto trRes = session->dialogExec(*ch2It, *hero, *bosper);
          CHECK(trRes.openTrade);
          CHECK(bosper->haveOutput()); // audio & anim queued on speaker AI queue
          }

        // 2c. Verify Pass 2 declarative sub-choices patched onto a stock dialog are collected by updateDialog
        auto stockTradeIt = std::find_if(ch2Choices.begin(), ch2Choices.end(), [&](const DlgChoice& c) {
          return c.handle != nullptr && sp->dialogName(c.handle->symbol_index()) == "DIA_BOSPER_TRADE";
          });
        if(stockTradeIt != ch2Choices.end()) {
          auto stockSub = session->updateDialog(*stockTradeIt, *hero, *bosper);
          auto patchedIt = std::find_if(stockSub.begin(), stockSub.end(), [](const DlgChoice& c) {
            return c.external == "modkit:base_gothic:dia_bosper_trade#patched_sub";
            });
          CHECK(patchedIt != stockSub.end());
          }

        // 2d. Verify log_addentry after terminal status preserves status="success" in quest.changed
        CHECK(sp->callStoryFunction("LOG_CREATETOPIC", hero, hero, {std::string("M5D_STOCK_TOPIC"), int32_t(QuestLog::Mission)}).ok);
        CHECK(sp->callStoryFunction("LOG_SETTOPICSTATUS", hero, hero, {std::string("M5D_STOCK_TOPIC"), int32_t(QuestLog::Status::Success)}).ok);
        CHECK(sp->callStoryFunction("LOG_ADDENTRY", hero, hero, {std::string("M5D_STOCK_TOPIC"), std::string("Final entry")}).ok);
        CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "stock_final_status_success") == 1);

        // #2173 item 1: Pass 2 top-level actions patched onto stock dialog base_gothic:dia_bosper_exit execute in execDialog
        // AND declarative give_xp=600 syncs exp_next=1500 so subsequent stock B_GIVEPLAYERXP(100) does not double level-up
        auto stockExitIt = std::find_if(normAfter.begin(), normAfter.end(), [&](const DlgChoice& c) {
          return c.handle != nullptr && sp->dialogName(c.handle->symbol_index()) == "DIA_BOSPER_EXIT";
          });
        CHECK(stockExitIt != normAfter.end());
        if(stockExitIt != normAfter.end()) {
          hero->mutableHandle().level    = 0;
          hero->mutableHandle().exp      = 0;
          hero->mutableHandle().exp_next = 500;
          session->dialogExec(*stockExitIt, *hero, *bosper);
          CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "stock_exit_action_ran") == 1);
          CHECK(hero->level() == 1);
          CHECK(hero->handle().exp == 600);
          CHECK(hero->handle().exp_next == 1500);
          CHECK(sp->callStoryFunction("B_GIVEPLAYERXP", hero, hero, {int32_t(100)}).ok);
          CHECK(hero->level() == 1);
          CHECK(hero->handle().exp == 700);
          CHECK(hero->handle().exp_next == 1500);
          }

        // #2216: Gothic II ranged ammo replenishment in ZS_ATTACK_LOOP (ITRW_ARROW & ITRW_BOLT only; skips magic ammo & player)
        {
          const ScriptFn atkLoop   = rules->findFunction("ZS_ATTACK_LOOP");
          const auto arrowId       = rules->findItemInstance("ITRW_ARROW");
          const auto boltId        = rules->findItemInstance("ITRW_BOLT");
          const auto magicArrowId  = rules->findItemInstance("ITRW_ADDON_MAGICARROW");
          const auto bowId         = rules->findItemInstance("ITRW_BOW_L_01");
          const auto cbowId        = rules->findItemInstance("ITRW_CROSSBOW_L_01");
          const auto magicBowId    = rules->findItemInstance("ITRW_ADDON_MAGICBOW");
          CHECK(atkLoop.isValid() && arrowId && boltId && magicArrowId && bowId && cbowId && magicBowId);
          if(atkLoop.isValid() && arrowId && boltId && magicArrowId && bowId && cbowId && magicBowId) {
            const auto savedPos = hero->position();
            hero->setPosition(bosper->position() + Tempest::Vec3(300.f, 0.f, 0.f));
            if(const size_t cur = bosper->itemCount(*arrowId); cur > 0)
              bosper->delItem(*arrowId, uint32_t(cur));
            if(const size_t cur = bosper->itemCount(*boltId); cur > 0)
              bosper->delItem(*boltId, uint32_t(cur));
            if(const size_t cur = bosper->itemCount(*magicArrowId); cur > 0)
              bosper->delItem(*magicArrowId, uint32_t(cur));

            bosper->addItem(*bowId, 1);
            bosper->useItem(*bowId, Item::NSLOT, true);
            bosper->setTarget(hero);
            CHECK(rules->invokeState(bosper, hero, nullptr, atkLoop) == 0);
            CHECK(bosper->itemCount(*arrowId) == 10);
            CHECK(rules->invokeState(bosper, hero, nullptr, atkLoop) == 0);
            CHECK(bosper->itemCount(*arrowId) == 10);
            bosper->unequipItem(*bowId);

            bosper->addItem(*cbowId, 1);
            bosper->useItem(*cbowId, Item::NSLOT, true);
            CHECK(rules->invokeState(bosper, hero, nullptr, atkLoop) == 0);
            CHECK(bosper->itemCount(*boltId) == 10);
            bosper->unequipItem(*cbowId);

            bosper->addItem(*magicBowId, 1);
            bosper->useItem(*magicBowId, Item::NSLOT, true);
            CHECK(rules->invokeState(bosper, hero, nullptr, atkLoop) == 0);
            CHECK(bosper->itemCount(*magicArrowId) == 0);
            bosper->unequipItem(*magicBowId);
            bosper->setTarget(nullptr);

            if(const size_t cur = hero->itemCount(*arrowId); cur > 0)
              hero->delItem(*arrowId, uint32_t(cur));
            hero->addItem(*bowId, 1);
            hero->useItem(*bowId, Item::NSLOT, true);
            hero->setTarget(bosper);
            CHECK(rules->invokeState(hero, bosper, nullptr, atkLoop) == 0);
            CHECK(hero->itemCount(*arrowId) == 0);
            hero->unequipItem(*bowId);
            hero->setTarget(nullptr);
            hero->setPosition(savedPos);
            }
          }

        // #2173 Bennet native dialog path also runs Pass 2 patched top-level actions
        const auto bennetOpt = reg.runtimeIdOfNpc("base_gothic:sld_809_bennet");
        Npc* bennet = bennetOpt ? world->findNpcByInstance(*bennetOpt, 0) : nullptr;
        CHECK(bennet != nullptr);
        if(bennet != nullptr) {
          const auto savedGuild = hero->handle().guild;
          hero->mutableHandle().guild = GIL_DJG;
          sp->setGlobalInt("KAPITEL", 3);
          sp->setGlobalInt("PLAYER_TALENT_SMITH", 1);
          sp->setGlobalInt("MIS_RESCUEBENNET", 2);
          auto bennetChoices = rules->dialogChoices(hero->handlePtr(), bennet->handlePtr(), {}, false);
          auto smithOreIt = std::find_if(bennetChoices.begin(), bennetChoices.end(), [&](const DlgChoice& c) {
            return c.handle != nullptr && sp->dialogName(c.handle->symbol_index()) == "DIA_BENNET_WANNASMITHORE";
            });
          CHECK(smithOreIt != bennetChoices.end());
          if(smithOreIt != bennetChoices.end()) {
            session->dialogExec(*smithOreIt, *hero, *bennet);
            CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "bennet_ore_action_ran") == 1);
            }
          hero->mutableHandle().guild = savedGuild;
          sp->setGlobalInt("KAPITEL", 2);
          }

        // #2215: report exactly one dialog_chosen per native parent and answer.
        const auto lobartOpt = reg.runtimeIdOfNpc("base_gothic:bau_950_lobart");
        Npc* lobart = lobartOpt ? world->findNpcByInstance(*lobartOpt, 0) : nullptr;
        CHECK(lobart != nullptr);
        const auto parentId = sp->symbolIndex("DIA_LOBART_WORKNOW");
        CHECK(parentId.has_value() && *parentId > 0);
        if(lobart != nullptr && parentId && *parentId > 0) {
          auto* info = sp->findInfo(uint32_t(*parentId));
          CHECK(info != nullptr);
          if(info != nullptr) {
            ::DlgChoice parent;
            parent.title      = info->description;
            parent.scriptFn   = uint32_t(info->information);
            parent.infoSymbol = info->symbol_index();
            parent.infoFn     = uint32_t(info->information);
            parent.handle     = info;

            DialogChosenRecorder recorder;
            recorder.host = gs->storyHost();
            gothic.onDialogChosen.bind(&recorder, &DialogChosenRecorder::on);

            // The parent program adds its answer choices while running.
            session->dialogExec(parent, *hero, *lobart);
            CHECK(recorder.calls == 1);
            CHECK(recorder.node == "DIA_LOBART_WORKNOW");
            CHECK(recorder.infoSymbol == parent.infoSymbol);
            CHECK(recorder.scriptFn == parent.scriptFn && recorder.scriptFn == recorder.infoFn);

            auto choices = session->updateDialog(parent, *hero, *lobart);
            auto acceptIt = std::find_if(choices.begin(), choices.end(), [&](const DlgChoice& c) {
              return c.handle == info && c.infoSymbol == parent.infoSymbol &&
                     c.scriptFn != c.infoFn && sp->programName(c.scriptFn) == "DIA_LOBART_WORKNOW_OK";
              });
            CHECK(acceptIt != choices.end());
            if(acceptIt != choices.end()) {
              session->dialogExec(*acceptIt, *hero, *lobart);
              CHECK(recorder.calls == 2);
              CHECK(recorder.node == "DIA_LOBART_WORKNOW_OK");
              CHECK(recorder.infoSymbol == parent.infoSymbol);
              CHECK(recorder.scriptFn != recorder.infoFn);
              }

            gothic.onDialogChosen.ubind(&recorder, &DialogChosenRecorder::on);
            }
          }
        }

      // 3. Fire mod-added once world trigger twice on live GameScript:
      //    1st call fires nested M5D_NESTED_TRIGGER through trigger.fire hook boundary (suppressing default);
      //    2nd ineligible call must be a no-op (no throw)
      rules->invokeWorldTrigger("M5D_SECRET_SHRINE_TRIGGER");
      CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "shrine_blessed") == 1);
      CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "nested_hook_intercepted") == 1);
      CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "nested_default_ran") == 0);
      rules->invokeWorldTrigger("M5D_SECRET_SHRINE_TRIGGER");

      // #2173 item 4 (G2): multiple TriggerDefs sharing M5D_G2_MULTI_TRIG invoke ID-filtered trigger.fire hook for 2nd trigger
      rules->invokeWorldTrigger("M5D_G2_MULTI_TRIG");
      CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "g2_multi_1_ran") == 1);
      CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "g2_multi_2_hooked") == 1);
      CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "g2_multi_2_ran") == 0);

      // #2173 item 2: stock Gothic::introducechapter invokes chapter.enter hook (both cancel & allow)
      auto* gs = dynamic_cast<modkit::ModGameRules*>(session->rules());
      CHECK(gs != nullptr && gs->storyPrograms() != nullptr && gs->storyPrograms()->isLoaded());
      if(gs != nullptr && gs->storyPrograms() != nullptr && gs->storyPrograms()->isLoaded()) {
        auto* sp = gs->storyPrograms();
        gothic.setGame(std::move(session));
        auto* liveSession = gothic.gameSession();
        CHECK(liveSession != nullptr);
        auto& liveHost = liveSession->modHost();
        modkit::RpgStoryRuntime::setChapter(liveHost.stateStore(), 2);
        modkit::RpgStoryRuntime::setFlag(liveHost.stateStore(), "block_stock_ch", 1);
        sp->setGlobalInt("KAPITEL", 3);
        CHECK(sp->callStoryFunction("INTRODUCECHAPTER", hero, hero,
              {std::string("Chapter 3"), std::string("Blocked"), std::string(""), std::string(""), int32_t(5000)}).ok);
        CHECK(modkit::RpgStoryRuntime::flag(liveHost.stateStore(), "stock_ch_enter_seen") == 3);
        CHECK(gs->storyChapterValue() == 2);
        CHECK(modkit::RpgStoryRuntime::chapter(liveHost.stateStore()) == 2);

        // Restoring 2 must not turn a repeated banner into a transition back to 3.
        CHECK(sp->callStoryFunction("INTRODUCECHAPTER", hero, hero,
              {std::string("Chapter 2"), std::string("Repeat"), std::string(""), std::string(""), int32_t(5000)}).ok);
        CHECK(modkit::RpgStoryRuntime::flag(liveHost.stateStore(), "stock_ch_enter_seen") == 2);
        CHECK(gs->storyChapterValue() == 2);
        CHECK(modkit::RpgStoryRuntime::chapter(liveHost.stateStore()) == 2);

        // World loading runs with the session detached from Gothic. Use the actual
        // NEWWORLD hook and stock chapter script, including its one-shot effects.
        session = gothic.clearGame();
        auto& store = liveHost.stateStore();
        auto* bridge = gs->symbolBridge();
        CHECK(bridge->getInt("B_CHAPTER3_ONETIME").value_or(0) == 0);
        CHECK(bridge->setInt("MIS_READYFORCHAPTER3", 1));
        modkit::RealWorldAdapter adapter(*world);
        adapter.setSymbolBridge(bridge);
        // The script bridge must not write through after a vetoed StoryIR transition.
        const auto beforeIr = modkit::RpgStoryRuntime::flag(store, "stock_ch_attempts");
        modkit::RpgStoryRuntime::executeStepsIr(
          R"([{"do":"set","target":["var","KAPITEL"],"value":["int",3]}])",
          &reg, store, adapter, hero->entityId(), {}, "m5d_overlay_mod",
          [&](int32_t next) { liveHost.advanceStoryChapter(adapter, next); });
        CHECK(modkit::RpgStoryRuntime::flag(store, "stock_ch_attempts") == beforeIr + 1);
        CHECK(gs->storyChapterValue() == 2 && modkit::RpgStoryRuntime::chapter(store) == 2);
        modkit::WorldEnterHookInput enter;
        enter.hero = hero->entityId();
        enter.worldId = "NEWWORLD.ZEN";
        enter.worldStem = "NEWWORLD";
        enter.chapter = 2;
        const auto attempts = modkit::RpgStoryRuntime::flag(store, "stock_ch_attempts");
        CHECK(liveHost.evaluateWorldEnter(adapter, enter).handled);
        CHECK(modkit::RpgStoryRuntime::flag(store, "stock_ch_attempts") == attempts + 1);
        CHECK(gs->storyChapterValue() == 2);
        CHECK(modkit::RpgStoryRuntime::chapter(store) == 2);
        CHECK(bridge->getInt("B_CHAPTER3_ONETIME").value_or(0) == 0);
        CHECK(bridge->getInt("ENTERNW_KAPITEL3").value_or(-1) == 0);

        modkit::RpgStoryRuntime::setFlag(store, "block_stock_ch", 0);
        CHECK(liveHost.evaluateWorldEnter(adapter, enter).handled);
        CHECK(modkit::RpgStoryRuntime::flag(store, "stock_ch_attempts") == attempts + 2);
        CHECK(bridge->getInt("B_CHAPTER3_ONETIME").value_or(0) == 1);
        CHECK(bridge->getInt("ENTERNW_KAPITEL3").value_or(0) == 1);
        enter.chapter = 3;
        CHECK(liveHost.evaluateWorldEnter(adapter, enter).handled);
        CHECK(modkit::RpgStoryRuntime::flag(store, "stock_ch_attempts") == attempts + 2);
        gothic.setGame(std::move(session));
        CHECK(gs->storyChapterValue() == 3);
        CHECK(modkit::RpgStoryRuntime::chapter(liveHost.stateStore()) == 3);

        // A veto after a successful introduction must keep the accepted chapter.
        modkit::RpgStoryRuntime::setFlag(liveHost.stateStore(), "block_stock_ch", 1);
        CHECK(sp->callStoryFunction("INTRODUCECHAPTER", hero, hero,
              {std::string("Chapter 3"), std::string("Repeat"), std::string(""), std::string(""), int32_t(5000)}).ok);
        CHECK(gs->storyChapterValue() == 3);
        CHECK(modkit::RpgStoryRuntime::chapter(liveHost.stateStore()) == 3);

        // Stock programs write through NativeExecutionHost, independently of setGlobalInt.
        auto nativeHost = sp->makeHost(hero, hero, true);
        std::string writeError;
        const storygraph::NativeSlot chapterSlot{storygraph::NativeSlot::Variable, "KAPITEL"};
        CHECK(nativeHost->write(chapterSlot, storygraph::NativeValue::integer(4), writeError));
        CHECK(modkit::RpgStoryRuntime::chapter(liveHost.stateStore()) == 4);
        CHECK(sp->setGlobalInt("KAPITEL", 4));
        CHECK(sp->callStoryFunction("INTRODUCECHAPTER", hero, hero,
              {std::string("Chapter 4"), std::string("Blocked"), std::string(""), std::string(""), int32_t(5000)}).ok);
        CHECK(modkit::RpgStoryRuntime::flag(store, "stock_ch_enter_seen") == 4);
        CHECK(modkit::RpgStoryRuntime::flag(store, "B_CHAPTER4_ONETIME") == 0);
        CHECK(gs->storyChapterValue() == 3);
        CHECK(modkit::RpgStoryRuntime::chapter(liveHost.stateStore()) == 3);
        modkit::RpgStoryRuntime::setFlag(store, "block_stock_ch", 0);
        CHECK(sp->setGlobalInt("KAPITEL", 4));
        CHECK(sp->callStoryFunction("INTRODUCECHAPTER", hero, hero,
              {std::string("Chapter 4"), std::string("Allowed"), std::string(""), std::string(""), int32_t(5000)}).ok);
        CHECK(gs->storyChapterValue() == 4);
        CHECK(modkit::RpgStoryRuntime::chapter(store) == 4);
        CHECK(modkit::RpgStoryRuntime::flag(store, "B_CHAPTER4_ONETIME") == 1);
        session = gothic.clearGame();
        }

      // 4. Advance one simulation tick and save snapshot
      session->tick(50);
      Tempest::MemWriter writer(savedBytes);
      Serialize fout(writer);
      Tempest::Pixmap thumb(1, 1, Tempest::TextureFormat::RGBA8);
      session->save(fout, "m5d_g2_test", thumb);
      CHECK(!savedBytes.empty());
      }
  }

  // 5. Reload snapshot and verify story flags & quest persisted
  CHECK(!savedBytes.empty());
  if(!savedBytes.empty()) {
    Tempest::MemReader reader(savedBytes.data(), savedBytes.size());
    Serialize fin(reader);
    auto loaded = std::make_unique<GameSession>(fin);
    auto& host = loaded->modHost();
    CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "bosper_hunting") == 1);
    CHECK(modkit::RpgStoryRuntime::flag(host.stateStore(), "shrine_blessed") == 1);
    CHECK(loaded->rules()->storyChapterValue() == 4);
    CHECK(modkit::RpgStoryRuntime::chapter(host.stateStore()) == 4);
    CHECK(host.stateStore().questStatus("m5d_overlay_mod:bosper_pelts") == modkit::QuestStatus::Running);
    }
  }

} // namespace

int main(int argc, char** argv) {
  bool runPartA = true;
  bool runPartB = false;
  fs::path g2Base;

  for(int i = 1; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if(arg == "--g2" || arg == "--g2-only") {
      runPartB = true;
      if(arg == "--g2-only")
        runPartA = false;
      if(i + 1 < argc && argv[i + 1][0] != '-')
        g2Base = fs::path(argv[++i]);
      }
    }

  const fs::path tmpRoot = fs::temp_directory_path() / "opengothic_m5d_story_contract";
  fs::create_directories(tmpRoot);

  try {
    if(runPartA) {
      testPartA1SchemasAndRuntime();
      testPartA2ModHostStoryHooks(tmpRoot);
      testPartA3StandaloneSession(tmpRoot);
      testPartA4M7bModGameRulesFoundation(tmpRoot);
      testPartA5M7cEffectsSpellsTrophiesParity(tmpRoot);
      testPartA6M7eCrimePerceptionsCombatFsm(tmpRoot);
      }
    if(runPartB)
      testPartBLiveGothic2(g2Base, tmpRoot);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  std::error_code ec;
  fs::remove_all(tmpRoot, ec);

  if(failCount != 0) {
    std::fprintf(stderr, "modkit_m5d_story_contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("modkit_m5d_story_contract: ALL CHECKS PASSED\n");
  return 0;
  }
