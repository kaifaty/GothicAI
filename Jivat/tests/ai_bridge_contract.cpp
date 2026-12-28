// Phase M4 decoupled ai_bridge <-> rpg contract test (`gothic-ai-bridge-contract`):
//   1. RPG-layer contracts (no Gothic II files):
//      - `GameRules` guild predicates (`isGuildWolf`, `isHumanGuild`, `isBanditGuild`, `guildName`),
//        `storyHost()`, `DialogNodeRef`, `DlgChoice::infoSymbol`/`infoFn`.
//      - `StoryEffect::read` with `IStoryScriptHost*` (null and mock RPG host).
//      - `ChronicleData` on `GameHost` (`chronicle()` / `setChronicle()`) and `QuestLog` access.
//      - `ModBridge::appendHelloWorldPack` on a `base_gothic`-shaped dir with `ai/` + addon overlay,
//        and `ModBridge::buildFactJson`.
//   2. Live standalone `ashvale_demo` + addon mod `ai/` over `GameSession` + `AiBridge` lifecycle
//      (0 Gothic II files):
//      - `ModBridge::appendHelloWorldPack` emits exact `game_id`, `ai_pack`, and `ai_overlays`.
//      - `ModBridge::buildCatalogJson` and `ModBridge::buildFactJson` over `World` + `ModHost` + `ContentRegistry`.
//      - `AiBridge` lifecycle: create -> `onWorldLoaded` -> `onTick` -> `onSessionUnload` -> destroy.
//   3. Optional `--g2 <base_path>`: verifies `base_gothic` with `ai/` and/or live G2 `storyHost()`.

#include "aibridge.h"
#include "beasts.h"
#include "commandline.h"
#include "deathscan.h"
#include "game/bodycontroller.h"
#include "game/chronicle.h"
#include "game/gamehost.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/questlog.h"
#include "game/scripttypes.h"
#include "game/storyscripthost.h"
#include "gamemusic.h"
#include "gothic.h"
#include "gothicglb.h"
#include "jsonwriter.h"
#include "linelibrary.h"
#include "modbridge.h"
#include "modkit/contentregistry.h"
#include "modkit/modgamerules.h"
#include "modkit/modhost.h"
#include "modkit/modnarrative.h"
#include "npcfind.h"
#include "npcchests.h"
#include "npccontroller.h"
#include "npcobserver.h"
#include "npcview.h"
#include "physics/dynamicworld.h"
#include "resources.h"
#include "speechdirector.h"
#include "storyeffects.h"
#include "storyworld.h"
#include "voicebuffer.h"
#include "tools/mod_worldbuilder.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/waymatrix.h"
#include "world/waypoint.h"
#include "world/world.h"
#include "world_placement_fixture.h"

#include <Tempest/Matrix4x4>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

struct AiBridgePerfContract final {
  using QueryProbes = WayMatrix::QueryProbes;

  struct ScopedWayMatrixSwap final {
    World&                     world;
    std::unique_ptr<WayMatrix> saved;
    ScopedWayMatrixSwap(World& w, std::unique_ptr<WayMatrix> replacement) noexcept
      : world(w), saved(std::move(w.wmatrix)) {
      world.wmatrix = std::move(replacement);
      }
    ~ScopedWayMatrixSwap() noexcept {
      world.wmatrix = std::move(saved);
      }
    WayMatrix& active() noexcept { return *world.wmatrix; }
    };

  struct ScopedWayMatrixProbes final {
    const WayMatrix&        wm;
    WayMatrix::QueryProbes* prev = nullptr;
    ScopedWayMatrixProbes(const WayMatrix& m, WayMatrix::QueryProbes& p) noexcept
      : wm(m), prev(m.queryProbes) {
      p               = WayMatrix::QueryProbes{};
      wm.queryProbes  = &p;
      }
    ~ScopedWayMatrixProbes() noexcept {
      wm.queryProbes = prev;
      }
    };
  };

namespace {

int failCount = 0;

void checkImpl(bool cond, const char* expr, int line) {
  if(!cond) {
    ++failCount;
    std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
    }
  }

#define CHECK(expr) checkImpl(bool(expr), #expr, __LINE__)

void setEnvVar(const char* name, const char* value) {
#ifdef _WIN32
  _putenv_s(name, value ? value : "");
#else
  if(value == nullptr)
    unsetenv(name);
  else
    setenv(name, value, 1);
#endif
  }

void writeTextFile(const fs::path& p, std::string_view text) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("Cannot write file: " + p.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

void writeSelfContainedAshvaleGlb(const fs::path& path, bool crate = false) {
  constexpr int   N    = 8;
  constexpr float Half = 50.f;
  constexpr float Step = (2.f * Half) / float(N);

  std::vector<float> pos;
  std::vector<float> nrm;
  std::vector<float> uv;
  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      pos.push_back(-Half + float(ix) * Step);
      pos.push_back(0.f);
      pos.push_back(-Half + float(iz) * Step);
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
    } else {
    // Double-sided solid vertical wall at z = -38 m, x in [-20, 20] m, y in [0, 8] m for #2714 walled-voice tests
    // (20+ m away from ashvale_demo waypoints, which lie in z in [-18, 35] m).
    const uint32_t wBase = uint32_t(pos.size() / 3);
    const float wx0 = -20.f, wx1 = 20.f, wy0 = 0.f, wy1 = 8.f, wz = -38.f;
    pos.insert(pos.end(), {wx0, wy0, wz,  wx1, wy0, wz,  wx0, wy1, wz,  wx1, wy1, wz});
    nrm.insert(nrm.end(), {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f});
    uv.insert(uv.end(),   {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f});
    idx.insert(idx.end(), {
      wBase + 0, wBase + 2, wBase + 1,  wBase + 1, wBase + 2, wBase + 3,
      wBase + 0, wBase + 1, wBase + 2,  wBase + 1, wBase + 3, wBase + 2,
      });
    }
  gothicglb::GlbBuilder glb;
  const std::string minMax = crate ? R"(,"min":[-0.4,0,-0.4],"max":[0.4,0.8,0.4])" : ",\"min\":[-50,0,-50],\"max\":[50,8,50]";
  const size_t aPos = glb.accessor(pos, 5126, "VEC3", 3, false, 34962, minMax);
  const size_t aNrm = glb.accessor(nrm, 5126, "VEC3", 3, false, 34962);
  const size_t aUv  = glb.accessor(uv,  5126, "VEC2", 2, false, 34962);
  const size_t aIdx = glb.accessor(idx, 5125, "SCALAR", 1, false, 34963);

  const std::string json =
    "{\"asset\":{\"version\":\"2.0\",\"generator\":\"ai_bridge_contract\"},"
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

class MockStoryScriptHost final : public IStoryScriptHost {
  public:
    std::string_view storyNpcName(uint32_t id) override {
      return id == 100u ? "VLK_412_HARAD" : std::string_view{};
      }
    std::optional<uint32_t> storyNpcId(std::string_view name) override {
      if(name == "VLK_412_HARAD")
        return 100u;
      return std::nullopt;
      }
    std::string_view storyItemName(uint32_t id) override {
      return id == 200u ? "ITMI_GOLD" : std::string_view{};
      }
    std::string_view storySymbolName(uint32_t) override { return {}; }
    std::optional<int32_t> storySymbolIndex(std::string_view) override { return std::nullopt; }
    std::optional<SymbolKind> storySymbolKind(std::string_view name) override {
      if(name == "MIS_TEST")
        return SymbolKind::Variable;
      return std::nullopt;
      }
    std::optional<uint32_t> storyScriptFunctionId(std::string_view) override { return std::nullopt; }
    std::string_view storyProgramName(uint32_t) override { return {}; }
    std::optional<uint32_t> findItemInstance(std::string_view name) const override {
      if(name == "ITMI_GOLD")
        return 200u;
      return std::nullopt;
      }
    std::optional<std::string> itemNameForQuery(size_t) override { return std::nullopt; }
    std::optional<int32_t> itemValueForQuery(size_t) const override { return std::nullopt; }
    std::shared_ptr<ItemRecord> createItemForQuery(size_t) override { return nullptr; }
    std::optional<int32_t> intConstant(std::string_view name) const override {
      if(name == "LOG_RUNNING") return 1;
      if(name == "LOG_SUCCESS") return 2;
      if(name == "AR_NONE") return 0;
      if(name == "ATT_NEUTRAL") return 2;
      if(name == "ATR_STRENGTH") return 4;
      if(name == "AIV_PARTYMEMBER") return 15;
      if(name == "AIV_NPCSAWPLAYERCOMMIT") return 16;
      if(name == "AIV_NPCSAWPLAYERCOMMITDAY") return 17;
      if(name == "AIV_CRIMEABSOLUTIONLEVEL") return 18;
      return std::nullopt;
      }
    std::optional<int32_t> globalIntSymbol(std::string_view name) const override {
      if(name == "MIS_TEST")
        return 1;
      return std::nullopt;
      }
    bool setGlobalIntSymbol(std::string_view, int32_t) override { return false; }
    std::string_view stringSymbol(std::string_view, std::string_view fallback) const override { return fallback; }
    bool storySlotWritable(std::string_view) override { return false; }
    std::string addStoryVariable(std::string_view, int32_t) override { return {}; }
    Npc* directorNpc(std::string_view) override { return nullptr; }
    std::optional<uint32_t> addDirectorNpcSymbol(std::string_view, std::string_view, std::string&) override {
      return std::nullopt;
      }
    bool hasDirectorNpcVisual() const override { return false; }
    void setupDirectorNpcEquipment(Npc&, const DirectorNpcLook*, std::span<const std::pair<uint32_t,int32_t>>) override {}
    std::vector<std::string_view> storyRoutineVariants(int32_t) const override { return {}; }
    bool exchangeNpcRoutine(Npc&, std::string_view) override { return false; }
    bool isPartyMember(const Npc&) override { return false; }
    void setPartyMember(Npc&, bool) override {}
    std::optional<bool> queryNpcKnowsInfo(const Npc&, std::string_view) override { return std::nullopt; }
    bool markNpcInfoKnown(const Npc&, std::string_view) override { return false; }
    void endDirectorDialog(Npc&) override {}
    void skipImportantInfos(Npc&, Npc&) override {}
    std::string_view originalMessageName(std::string_view) const override { return {}; }
    bool hasPatchedOutputUnit(std::string_view) const override { return false; }
    bool usesVerifiedNpcProgram() const override { return false; }
    std::string_view stockGameSha256() const override { return {}; }

    std::optional<DirectorSymbolInfo> findDirectorSymbol(std::string_view) const override { return std::nullopt; }
    std::optional<int32_t> directorIntValue(std::string_view) const override { return std::nullopt; }
    bool setDirectorIntValue(std::string_view, int32_t) override { return false; }

    std::optional<storygraph::NativeFunction> storyFunction(std::string_view name) override {
      if(name == "B_TEACHATTRIBUTEPOINTS" || name == "B_GETCURRENTABSOLUTIONLEVEL")
        return storygraph::NativeFunction{};
      return std::nullopt;
      }
    std::unique_ptr<storygraph::NativeExecutionHost> makeStoryHost(Npc*, Npc*, bool) override { return nullptr; }
    std::string checkStoryProgram(const storygraph::Program&, size_t, bool, bool) override { return {}; }
    storygraph::NativeInterpreter::Result runStoryProgram(
      const storygraph::Program&, Npc*, Npc*, bool,
      std::function<std::string(const std::string&, const std::string&)>,
      std::function<bool(const storygraph::Step&)>,
      const std::vector<storygraph::NativeValue>&) override { return {}; }
    storygraph::NativeInterpreter::Result callStoryFunction(
      std::string_view, Npc*, Npc*, const std::vector<storygraph::StoryArgument>&) override { return {}; }
    const storygraph::Program* preparedStockProgram(uint32_t) override { return nullptr; }
    bool invokeStockProgram(uint32_t, int32_t&, bool*) override { return false; }
    std::pair<Npc*, Npc*> storyActors() override { return {nullptr, nullptr}; }
    std::string_view storyDialogName(uint32_t) const override { return {}; }
    std::optional<uint32_t> storyDialogFunction(std::string_view name, bool) const override {
      if(name == "DIA_TEST")
        return 300u;
      return std::nullopt;
      }
    bool doesNpcKnowInfo(const NpcRecord&, size_t) const override { return false; }
    const QuestLog& questLog() const override { return log; }
    std::vector<::DlgChoice> updateDialog(const ::DlgChoice&, Npc&, Npc&) override { return {}; }
    void execDialog(const ::DlgChoice&, Npc&, Npc&) override {}

    QuestLog log;
  };

class ContractGameHost final : public GameHost {
  public:
    void setActiveModHost(const modkit::ModHost* mh) { modHost = mh; }
    const modkit::ModHost* activeModHost() const override { return modHost; }
    const QuestLog* activeQuestLog() const override { return questLogPtr; }
    void setActiveQuestLog(const QuestLog* q) { questLogPtr = q; }
    const ChronicleData& chronicle() const override { return chronicleBook; }
    void setChronicle(ChronicleData data) override { chronicleBook = std::move(data); }

  private:
    const modkit::ModHost* modHost     = nullptr;
    const QuestLog*        questLogPtr = nullptr;
    ChronicleData          chronicleBook;
  };

rapidjson::Document parseJson(std::string_view text) {
  rapidjson::Document doc;
  doc.Parse(text.data(), text.size());
  CHECK(!doc.HasParseError() && doc.IsObject());
  return doc;
  }

rapidjson::Document parseJsonArray(std::string_view text) {
  rapidjson::Document doc;
  doc.Parse(text.data(), text.size());
  CHECK(!doc.HasParseError() && doc.IsArray());
  return doc;
  }

void testRpgContractsAndBaseGothicHello(const fs::path& repoRoot, const fs::path& tmpRoot) {
  // 1. GameRules guild predicates & storyHost() on standalone Ashvale content.
  {
    modkit::ContentRegistry reg;
    modkit::ModHost host;
    std::vector<std::string> warnings;
    std::string err;
    CHECK(host.loadStandaloneGame(repoRoot / "mods" / "examples" / "ashvale_demo", {}, reg, warnings, err));
    CHECK(err.empty());

    modkit::ModGameRules rules(modkit::ModGameRules::Config{"ashvale_demo", "ashvale_demo:hero", 1u, {}, {}});
    rules.setContentRegistry(&reg);

    CHECK(rules.storyHost() != nullptr);
    CHECK(rules.isHumanGuild(1));
    CHECK(rules.isHumanGuild(2));
    CHECK(!rules.isHumanGuild(8));
    CHECK(rules.isGuildWolf(8));
    CHECK(!rules.isGuildWolf(1));
    CHECK(rules.isBanditGuild(3));
    CHECK(!rules.isBanditGuild(2));
    CHECK(!rules.guildName(1).empty());
    CHECK(!rules.guildName(3).empty());
    CHECK(rules.guildName(999).empty());
  }

  // 2. StoryEffect::read with IStoryScriptHost* (null and mock host) + DialogNodeRef + DlgChoice.
  {
    CHECK(IStoryScriptHost::ownSymbolsPrefix() == "DIR_");
    CHECK(IStoryScriptHost::isOwnDialogSymbol("DIR_GREET"));
    CHECK(!IStoryScriptHost::isOwnDialogSymbol("DIA_GREET"));

    DialogNodeRef ref{};
    ref.symbolIndex    = 11u;
    ref.conditionFn    = 22u;
    ref.infoFn         = 33u;
    ref.npcSymbolIndex = 44u;
    CHECK(ref.symbolIndex == 11u && ref.conditionFn == 22u && ref.infoFn == 33u && ref.npcSymbolIndex == 44u);

    ::DlgChoice choice{};
    choice.title      = "Ask about Ashvale";
    choice.sort       = 1;
    choice.scriptFn   = 77u;
    choice.infoSymbol = 88u;
    choice.infoFn     = 99u;
    choice.isTrade    = false;
    choice.external   = "modkit:ashvale_demo:vard_offer";
    CHECK(choice.infoSymbol == 88u && choice.infoFn == 99u && !choice.external.empty());

    MockStoryScriptHost host;
    auto parseAndRead = [&](std::string_view jsonText, IStoryScriptHost* sh, StoryEffect& out) -> std::string {
      rapidjson::Document d;
      d.Parse(jsonText.data(), jsonText.size());
      CHECK(!d.HasParseError() && d.IsObject());
      return StoryEffect::read(d, sh, out);
      };

    StoryEffect eff;
    CHECK(parseAndRead(R"({"do":"give","item":"itmi_gold","count":25})", nullptr, eff).empty());
    CHECK(eff.kind == "give" && eff.item == "ITMI_GOLD" && eff.count == 25 && eff.toHero);

    eff = {};
    CHECK(parseAndRead(R"({"do":"give","item":"itmi_gold","count":10,"to":"npc","npc":"vlk_412_harad"})", &host, eff).empty());
    CHECK(eff.toNpc && eff.target == "VLK_412_HARAD");

    eff = {};
    CHECK(!parseAndRead(R"({"do":"give","item":"NO_SUCH_ITEM","count":1})", &host, eff).empty());

    eff = {};
    CHECK(parseAndRead(R"({"do":"set","var":"mis_test","value":2})", &host, eff).empty());
    CHECK(eff.var == "MIS_TEST" && eff.count == 2);
    CHECK(!parseAndRead(R"({"do":"set","var":"NO_SUCH_VAR","value":1})", &host, eff).empty());

    eff = {};
    CHECK(parseAndRead(R"({"do":"journal","topic":"Trial","text":"Update","status":"log_success"})", &host, eff).empty());
    CHECK(eff.topic == "Trial" && eff.status == "LOG_SUCCESS");

    eff = {};
    CHECK(parseAndRead(R"({"do":"teach","teach":"attribute","arg":"atr_strength","count":5})", &host, eff).empty());
    CHECK(eff.teach == "attribute" && eff.arg == "ATR_STRENGTH" && eff.count == 5);

    eff = {};
    CHECK(parseAndRead(R"({"do":"knows","info":"dia_test"})", &host, eff).empty());
    CHECK(eff.info == "DIA_TEST");

    eff = {};
    CHECK(parseAndRead(R"({"do":"crime_memory","count":3,"day":2})", &host, eff).empty());
    CHECK(eff.count == 3 && eff.day == 2);

    eff = {};
    CHECK(parseAndRead(R"({"do":"wound","by":"vlk_412_harad","loss":10,"by_loss":5})", &host, eff).empty());
    CHECK(eff.by == "VLK_412_HARAD" && eff.loss == 10 && eff.byLoss == 5);
  }

  // 3. ChronicleData on GameHost + QuestLog access + ModBridge::buildFactJson.
  {
    ContractGameHost host;
    QuestLog qlog;
    qlog.add("Ashen Road", QuestLog::Section::Mission);
    qlog.addEntry("Ashen Road", "Talked to Vard");
    qlog.setStatus("Ashen Road", QuestLog::Status::Success);
    host.setActiveQuestLog(&qlog);
    CHECK(host.activeQuestLog() != nullptr);
    CHECK(host.activeQuestLog()->questCount() == 1u);
    CHECK(host.activeQuestLog()->quest(0).name == "Ashen Road");
    CHECK(host.activeQuestLog()->quest(0).status == QuestLog::Status::Success);

    ChronicleData data;
    ChronicleFeat feat;
    feat.id      = "feat_1";
    feat.title   = "Forged Ember";
    feat.text    = "For Ashvale";
    feat.chapter = 1;
    feat.day     = 1;
    data.fate.push_back(feat);
    host.setChronicle(std::move(data));
    CHECK(host.chronicle().fate.size() == 1u);
    CHECK(host.chronicle().fate[0].id == "feat_1");

    modkit::ModFact fact;
    fact.factId     = "ashvale_demo:ember_sword_forged";
    fact.mod        = "ashvale_demo";
    fact.scope      = "global";
    fact.subject    = "ASH_BRAN";
    fact.text       = "Bran forged the Ember Sword.";
    fact.tags       = {"smithing", "quest"};
    fact.gameTimeMs = 12345u;
    const auto factJson = ModBridge::buildFactJson(fact);
    const auto doc      = parseJson(factJson);
    CHECK(std::string_view(doc["type"].GetString()) == "mod_fact");
    CHECK(std::string_view(doc["fact_id"].GetString()) == "ashvale_demo:ember_sword_forged");
    CHECK(std::string_view(doc["mod"].GetString()) == "ashvale_demo");
    CHECK(std::string_view(doc["scope"].GetString()) == "global");
    CHECK(std::string_view(doc["subject"].GetString()) == "ASH_BRAN");
    CHECK(doc["t"].GetInt64() == 12345);
    CHECK(doc["tags"].IsArray() && doc["tags"].Size() == 2u);
  }

  // 4. ModBridge::appendHelloWorldPack on a base_gothic-shaped directory with ai/ + addon mod with ai/.
  {
    const fs::path baseDir  = tmpRoot / "base_gothic_pkg";
    const fs::path extraDir = tmpRoot / "base_gothic_addons";
    writeTextFile(baseDir / "mod.json", R"({
  "id": "base_gothic",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "Gothic II",
  "game": {
    "entry_world": "NEWWORLD.ZEN",
    "start_waypoint": "START",
    "player_archetype": "PC_HERO",
    "ai_pack": "ai"
  },
  "state_schema": 1
})");
    writeTextFile(baseDir / "ai" / "world.json", R"({"id":"base_gothic","is_gothic_default":true})");
    writeTextFile(extraDir / "khorinis_addon" / "mod.json", R"({
  "id": "khorinis_addon",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "state_schema": 1
})");
    writeTextFile(extraDir / "khorinis_addon" / "ai" / "voices.json", R"({"npc_profiles":{}})");

    modkit::ContentRegistry reg;
    modkit::ModHost mh;
    std::vector<std::string> warnings;
    std::string err;
    CHECK(mh.loadGamePackage(baseDir, extraDir, reg, true, warnings, err));
    CHECK(err.empty());
    CHECK(mh.activeGameId() == "base_gothic");
    CHECK(fs::equivalent(mh.activeAiPackDir(), baseDir / "ai"));
    CHECK(mh.aiOverlayDirs().size() == 1u);

    ContractGameHost host;
    host.setActiveModHost(&mh);

    JsonWriter jw("hello");
    ModBridge::appendHelloWorldPack(jw, nullptr);
    const auto doc = parseJson(jw.finish());
    CHECK(std::string_view(doc["game_id"].GetString()) == "base_gothic");
    CHECK(fs::equivalent(fs::path(doc["ai_pack"].GetString()), baseDir / "ai"));
    CHECK(doc["ai_overlays"].IsArray() && doc["ai_overlays"].Size() == 1u);
    CHECK(fs::equivalent(fs::path(doc["ai_overlays"][0].GetString()), extraDir / "khorinis_addon" / "ai"));

    // Disabled addon mod must be omitted from ai_overlays.
    CHECK(mh.setModEnabled("khorinis_addon", false));
    JsonWriter jwDisabled("hello");
    ModBridge::appendHelloWorldPack(jwDisabled, nullptr);
    const auto docDisabled = parseJson(jwDisabled.finish());
    CHECK(docDisabled["ai_overlays"].IsArray() && docDisabled["ai_overlays"].Empty());
  }

  // Empty <base_dir>/ai/ directory must NOT override base_gothic default pack with an empty ai_pack.
  {
    const fs::path emptyAiBase = tmpRoot / "base_gothic_empty_ai";
    writeTextFile(emptyAiBase / "mod.json", R"({
  "id": "base_gothic",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "Gothic II",
  "game": {
    "entry_world": "NEWWORLD.ZEN",
    "start_waypoint": "START",
    "player_archetype": "PC_HERO",
    "ai_pack": "ai"
  },
  "state_schema": 1
})");
    fs::create_directories(emptyAiBase / "ai");

    modkit::ContentRegistry reg;
    modkit::ModHost mh;
    std::vector<std::string> warnings;
    std::string err;
    CHECK(mh.loadGamePackage(emptyAiBase, {}, reg, true, warnings, err));
    CHECK(err.empty());
    CHECK(mh.activeAiPackDir().empty());

    ContractGameHost host;
    host.setActiveModHost(&mh);
    JsonWriter jw("hello");
    ModBridge::appendHelloWorldPack(jw, nullptr);
    const auto doc = parseJson(jw.finish());
    CHECK(std::string_view(doc["game_id"].GetString()) == "base_gothic");
    CHECK(std::string_view(doc["ai_pack"].GetString()).empty());
  }

  std::cout << "PASS: RPG contracts, IStoryScriptHost/StoryEffect, ChronicleData/QuestLog, base_gothic Hello\n";
  }

void testStandaloneSessionAndAiBridgeLifecycle(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path srcGame    = repoRoot / "mods" / "examples" / "ashvale_demo";
  const fs::path stagedGame = tmpRoot / "ashvale_demo";
  const fs::path modsDir    = tmpRoot / "ashvale_mods";
  const fs::path addonDir   = modsDir / "ashvale_ai_addon";

  std::error_code ec;
  fs::copy(srcGame, stagedGame, fs::copy_options::recursive, ec);
  CHECK(!ec);

  const fs::path glbPath  = tmpRoot / "ashvale_bridge_scene.glb";
  const fs::path worldOut = stagedGame / "content" / "worlds" / "ASHVALE";
  writeSelfContainedAshvaleGlb(glbPath);
  // The staged package places a dynamic crate at the forge.
  const auto meshes = stagedGame / "content" / "meshes";
  fs::create_directories(meshes);
  writeSelfContainedAshvaleGlb(meshes / "ash_crate.glb", true);
  writeTextFile(meshes / "meshes.json", R"({"ASH_CRATE":{"glb":"ash_crate.glb"}})");

  modkit::WorldBuildOptions opts;
  opts.glbPath         = glbPath;
  opts.outDir          = worldOut;
  opts.worldName       = "ASHVALE.ZEN";
  opts.verifyCollision = true;
  opts.bakeNavmesh     = true;
  const auto report    = modkit::buildWorldFromGlb(opts);
  CHECK(report.ok);

  writeTextFile(addonDir / "mod.json", R"({
  "id": "ashvale_ai_addon",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "state_schema": 1,
  "data": ["data/npcs.json"]
})");
  // Two residents of one persona beside one who has his persona to himself.
  writeTextFile(addonDir / "data" / "npcs.json", R"({
  "npcs": [
    { "id": "ashvale_ai_addon:watch_east", "name": "Guard", "ai_persona": "ASH_WATCH" },
    { "id": "ashvale_ai_addon:watch_west", "name": "Guard", "ai_persona": "ash_watch" },
    { "id": "ashvale_ai_addon:captain",    "name": "Guard", "ai_persona": "ASH_CAPTAIN" }
  ]
})");
  writeTextFile(addonDir / "ai" / "voices.json", R"({
  "npc_profiles": {
    "ASH_BRAN": "A gravelly veteran smith voice"
  }
})");

  setEnvVar("JIVAT_MODS", nullptr);
  setEnvVar("JIVAT_MODS_DISABLED", nullptr);
  setEnvVar("JIVAT_ENGINE_CORE", nullptr);
  setEnvVar("JIVAT_CONTENT", "");
  setEnvVar("JIVAT_BASE", nullptr);
  setEnvVar("JIVAT_BASE_STORE", "");
  setEnvVar("JIVAT_GAME", nullptr);
  setEnvVar("GOTHIC_AI", "1");
  setEnvVar("GOTHIC_AI_URL", "ws://127.0.0.1:1");

  const std::string gameArg = stagedGame.string();
  const std::string modsArg = modsDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char* argv[] = {
    "gothic-ai-bridge-contract",
    "--game", gameArg.c_str(),
    "--mods", modsArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
  };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());

  Resources resources;
  Gothic    gothic;
  GameMusic music;
  gothic.setupGlobalScripts();

  // Construct AiBridge -> binds onto GameHost signals before session loads.
  AiBridge bridge;

  auto session = std::make_unique<GameSession>("ASHVALE.ZEN", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  gothic.setGame(std::move(session));

  // Exercise lifecycle: onWorldLoaded -> onTick -> onModFact -> ModBridge -> onSessionUnload.
  gothic.onWorldLoaded();
  for(int i = 0; i < 4; ++i)
    gothic.tick(16);

  World* world = gothic.world();
  CHECK(world != nullptr);
  if(world != nullptr) {
    CHECK(world->rules().storyHost() != nullptr);
    CHECK(world->modHost() != nullptr);
    CHECK(world->modHost()->activeGameId() == "ashvale_demo");

    // 1. ModBridge::appendHelloWorldPack via live World AND via nullptr/GameHost fallback.
    for(const World* probe : {static_cast<const World*>(world), static_cast<const World*>(nullptr)}) {
      JsonWriter jw("hello");
      ModBridge::appendHelloWorldPack(jw, probe);
      const auto helloDoc = parseJson(jw.finish());
      CHECK(std::string_view(helloDoc["game_id"].GetString()) == "ashvale_demo");
      CHECK(fs::equivalent(fs::path(helloDoc["ai_pack"].GetString()), stagedGame / "ai"));
      CHECK(helloDoc["ai_overlays"].IsArray() && helloDoc["ai_overlays"].Size() == 1u);
      CHECK(fs::equivalent(fs::path(helloDoc["ai_overlays"][0].GetString()), addonDir / "ai"));
      }

    // 2. Emit a fact and check ModBridge::buildCatalogJson over live World + ModHost + ContentRegistry.
    auto* mh = const_cast<modkit::ModHost*>(world->modHost());
    CHECK(mh != nullptr);
    if(mh != nullptr) {
      modkit::ModFact f;
      f.factId     = "ashvale_demo:bridge_probe";
      f.mod        = "ashvale_demo";
      f.scope      = "global";
      f.subject    = "ASH_VARD";
      f.text       = "Bridge contract checked Ashvale.";
      f.tags       = {"contract"};
      f.gameTimeMs = 1000u;
      mh->stateStore().recordFact(f);
      static_cast<GameHost&>(gothic).emitModFact(f);
      }

    const std::string catStr = ModBridge::buildCatalogJson(*world);
    CHECK(!catStr.empty());
    const auto catDoc = parseJson(catStr);
    CHECK(std::string_view(catDoc["type"].GetString()) == "mod_catalog");
    CHECK(catDoc["mods"].IsArray() && catDoc["mods"].Size() >= 2u);
    CHECK(catDoc["items"].IsArray() && catDoc["items"].Size() >= 1u);
    CHECK(catDoc["recipes"].IsArray() && catDoc["recipes"].Size() >= 1u);
    CHECK(catDoc["quests"].IsArray() && catDoc["quests"].Size() >= 1u);
    CHECK(catDoc["factions"].IsArray() && catDoc["factions"].Size() >= 2u);
    CHECK(catDoc["facts"].IsArray() && catDoc["facts"].Size() >= 1u);
    CHECK(catStr.find("ashvale_demo:bridge_probe") != std::string::npos);
    CHECK(catStr.find("ashvale_ai_addon") != std::string::npos);

    // 3. Standalone (!hasStoryScript()) AI bridge NPC lookup, attach, and view resolution.
    CHECK(AiNpc::findNpc(*world, "ASH_BRAN") != nullptr);
    {
      rapidjson::Document viewReq(rapidjson::kArrayType);
      viewReq.PushBack("ASH_BRAN", viewReq.GetAllocator());
      std::vector<std::string> emittedViews;
      NpcView viewProbe([&](std::string&& s) { emittedViews.push_back(std::move(s)); });
      const std::string viewJson = viewProbe.views(*world, viewReq);
      CHECK(viewJson.find("ASH_BRAN") != std::string::npos);

      // Time-sliced NpcView::tick processes at most 2 viewers/tick and emits once the batch completes.
      // Move hero to WP_ASH_SQUARE (0, 50, 0) where ASH_MIRA, ASH_BRAN, and ASH_VARD are within 2000 cm.
      if(Npc* pl = world->player()) {
        const auto savedPos = pl->position();
        pl->setPosition(0.f, 50.f, 0.f);
        viewProbe.tick(*world);
        CHECK(emittedViews.empty()); // 3 nearby viewers -> first tick handles 2, batch not emitted yet
        viewProbe.tick(*world);
        CHECK(emittedViews.size() == 1u); // second tick finishes the 3rd viewer and emits npc_views
        if(!emittedViews.empty()) {
          const auto vdoc = parseJson(emittedViews.back());
          CHECK(std::string_view(vdoc["type"].GetString()) == "npc_views");
          CHECK(vdoc["views"].IsArray() && vdoc["views"].Size() == 3u);
          }
        pl->setPosition(savedPos);
        }
    }
    if(gothic.consoleCommandFn) {
      std::string reply;
      CHECK(gothic.consoleCommandFn("ai attach ASH_BRAN", reply));
      CHECK(reply.rfind("attached ASH_BRAN", 0) == 0);
      reply.clear();
      CHECK(gothic.consoleCommandFn("ai detach ASH_BRAN", reply));
      }

    // Memories are kept by this name: a shared persona gives way to the resident's own id, both ways.
    if(auto* sh = world->rules().storyHost()) {
      const auto* reg = world->modHost()->registry();
      for(const auto& [id, key] : {std::pair{"ashvale_ai_addon:watch_east", "ashvale_ai_addon:watch_east"},
                                   std::pair{"ashvale_ai_addon:watch_west", "ashvale_ai_addon:watch_west"},
                                   std::pair{"ashvale_ai_addon:captain",    "ASH_CAPTAIN"}}) {
        const auto* def = reg->findNpc(id);
        CHECK(def != nullptr);
        if(def == nullptr)
          continue;
        CHECK(reg->npcAiKey(*def) == key);
        CHECK(sh->storyNpcName(def->runtimeId) == key);
        CHECK(sh->storyNpcId(key) == def->runtimeId);
        CHECK(AiNpc::npcInstanceId(*world, key) == size_t(def->runtimeId));
        }
      }

    // 4. EntityId safety regression: remove an NPC while tagged in StoryWorld and attached in NpcController.
    if(Npc* bran = AiNpc::findNpc(*world, "ASH_BRAN")) {
      std::vector<std::string> storyMsgs;
      StoryWorld storyProbe([&](std::string&& s) { storyMsgs.push_back(std::move(s)); },
                            [](World&, Npc&) {});
      const auto tagDoc = parseJson(R"({"type":"story_tag","tag":"probe_tag","npcs":["ASH_BRAN"]})");
      CHECK(storyProbe.tag(*world, tagDoc) == 1);

      std::vector<std::string> ctrlMsgs;
      NpcController ctrlProbe([&](std::string&& s) { ctrlMsgs.push_back(std::move(s)); });
      std::string attachErr;
      CHECK(ctrlProbe.attach(*world, "ASH_BRAN", attachErr));
      CHECK(ctrlProbe.isAttached("ASH_BRAN"));

      // Remove the NPC from the world BEFORE any tick() runs.
      world->removeNpc(*bran);
      CHECK(AiNpc::findNpc(*world, "ASH_BRAN") == nullptr);

      // NpcController::action() must validate EntityId liveness and reject cleanly without UAF.
      ctrlMsgs.clear();
      const auto actDoc = parseJson(R"({"type":"action","id":"act1","npc":"ASH_BRAN","action":"wait","args":{"ms":500}})");
      ctrlProbe.action(*world, actDoc);
      CHECK(!ctrlProbe.isAttached("ASH_BRAN"));
      bool sawRejected = false;
      bool sawDetached = false;
      for(const auto& m : ctrlMsgs) {
        const auto d = parseJson(m);
        const std::string_view ty = d["type"].GetString();
        if(ty == "action_result" && std::string_view(d["status"].GetString()) == "rejected")
          sawRejected = true;
        if(ty == "detached" && std::string_view(d["reason"].GetString()) == "lost")
          sawDetached = true;
        }
      CHECK(sawRejected);
      CHECK(sawDetached);

      // StoryWorld::tick() must resolve tagged EntityIds safely and report alive=0, dead=1 without UAF.
      storyMsgs.clear();
      storyProbe.tick(*world);
      bool sawStoryWorld = false;
      for(const auto& m : storyMsgs) {
        const auto d = parseJson(m);
        if(std::string_view(d["type"].GetString()) == "story_world" && d["tags"].IsArray() && d["tags"].Size() == 1u) {
          CHECK(d["tags"][0]["alive"].GetInt() == 0);
          CHECK(d["tags"][0]["dead"].GetInt() == 1);
          sawStoryWorld = true;
          }
        }
      CHECK(sawStoryWorld);
      }

    // 5. Push-based GameHost::onNpcDied + DeathScan (O(1) noteDeath/drain, dedup, reset, removal safety).
    {
      struct DeathProbe final {
        DeathScan*                                scan = nullptr;
        std::vector<std::pair<Npc*, Npc*>>        events;
        void onDied(Npc& dead, Npc* killer) {
          events.emplace_back(&dead, killer);
          if(scan != nullptr)
            scan->noteDeath(dead, killer);
          }
        };

      DeathScan  pushScan;
      DeathProbe probe{&pushScan, {}};
      gothic.onNpcDied.bind(&probe, &DeathProbe::onDied);

      Npc* hero   = world->player();
      Npc* kale   = AiNpc::findNpc(*world, "ASH_KALE");
      Npc* raider = AiNpc::findNpc(*world, "ashvale_demo:raider_scout");
      CHECK(hero != nullptr && kale != nullptr && raider != nullptr);
      if(hero != nullptr && kale != nullptr && raider != nullptr) {
        CHECK(!pushScan.hasPending());
        gothic.tick(16);
        CHECK(probe.events.empty());
        CHECK(!pushScan.hasPending());

        // Single death with killer attribution via GameHost::onNpcDied.
        kale->setLastHitBy(hero);
        kale->changeAttribute(ATR_HITPOINTS, -kale->attribute(ATR_HITPOINTSMAX), false);
        CHECK(kale->isDead());
        CHECK(probe.events.size() == 1u);
        CHECK(probe.events[0].first == kale && probe.events[0].second == hero);
        CHECK(pushScan.hasPending());

        const auto drained1 = pushScan.drain(*world);
        CHECK(drained1.size() == 1u);
        CHECK(drained1[0].npc == kale && drained1[0].killer == hero);
        CHECK(!pushScan.hasPending());

        // Duplicate death / re-notification is deduplicated by EntityId; hero death is ignored.
        kale->changeAttribute(ATR_HITPOINTS, -10, false);
        CHECK(probe.events.size() == 1u);
        CHECK(!pushScan.noteDeath(*kale, hero));
        CHECK(!pushScan.noteDeath(*hero, nullptr));
        CHECK(!pushScan.hasPending());

        // World reset (`clear`) + death without killer.
        pushScan.clear();
        raider->setLastHitBy(nullptr);
        raider->changeAttribute(ATR_HITPOINTS, -raider->attribute(ATR_HITPOINTSMAX), false);
        CHECK(raider->isDead());
        CHECK(probe.events.size() == 2u);
        CHECK(probe.events[1].first == raider && probe.events[1].second == nullptr);
        CHECK(pushScan.hasPending());

        // Removing the corpse before drain() must resolve safely via EntityId without UAF.
        world->removeNpc(*raider);
        const auto drainedRemoved = pushScan.drain(*world);
        CHECK(drainedRemoved.empty());
        CHECK(!pushScan.hasPending());

        // Spawn a temporary NPC, kill it, and confirm drain() returns it before removal.
        if(const auto raiderInst = AiNpc::npcInstanceId(*world, "ashvale_demo:raider_scout")) {
          if(Npc* tempNpc = world->addNpc(*raiderInst, hero->position() + Tempest::Vec3(800.f, 0.f, 0.f))) {
            tempNpc->setLastHitBy(hero);
            tempNpc->changeAttribute(ATR_HITPOINTS, -tempNpc->attribute(ATR_HITPOINTSMAX), false);
            CHECK(tempNpc->isDead());
            const auto drained2 = pushScan.drain(*world);
            CHECK(drained2.size() == 1u);
            CHECK(drained2[0].npc == tempNpc && drained2[0].killer == hero);
            world->removeNpc(*tempNpc);
            }
          }
        }
      gothic.onNpcDied.ubind(&probe, &DeathProbe::onDied);
      }

    // 6. BeastWatch EntityId lookup, ABA safety on wolf removal/respawn, and inactive tick gating.
    {
      Npc* hero = world->player();
      Npc* wolf = AiNpc::findNpc(*world, "ashvale_demo:forest_wolf");
      CHECK(hero != nullptr && wolf != nullptr);
      if(hero != nullptr && wolf != nullptr) {
        const auto savedHeroPos = hero->position();
        const auto wolfPos      = wolf->position();
        const auto wolfInst     = wolf->instanceSymbol();
        hero->setPosition(wolfPos + Tempest::Vec3(600.f, 0.f, 0.f));

        std::vector<std::string> beastMsgs;
        BeastWatch beastProbe([&](std::string&& s) { beastMsgs.push_back(std::move(s)); });

        // Inactive tick with no active wolves must be gated off (no scan, no reports).
        beastProbe.tick(*world, false);
        CHECK(!beastProbe.hasTracked());
        CHECK(!beastProbe.hasActiveWolves(world->tickCount()));
        CHECK(beastMsgs.empty());

        // Active tick discovers wolf via EntityId and emits initial beasts report.
        beastProbe.tick(*world, true);
        CHECK(beastProbe.hasTracked());
        CHECK(!beastMsgs.empty());
        std::string wolfWireId;
        if(!beastMsgs.empty()) {
          const auto bdoc = parseJson(beastMsgs.back());
          CHECK(std::string_view(bdoc["type"].GetString()) == "beasts");
          CHECK(bdoc["wolves"].IsArray() && bdoc["wolves"].Size() == 1u);
          if(bdoc["wolves"].IsArray() && bdoc["wolves"].Size() == 1u)
            wolfWireId = bdoc["wolves"][0]["id"].GetString();
          }
        CHECK(!wolfWireId.empty());

        // Console calm activates wolf -> inactive tick still runs while active, then gates off after releaseAll.
        const std::string consoleReply = beastProbe.console(*world, "calm", 5000, false);
        CHECK(consoleReply.find("calm") != std::string::npos);
        CHECK(beastProbe.hasActiveWolves(world->tickCount()));
        CHECK(wolf->isExternalControl());
        beastProbe.tick(*world, false);
        CHECK(wolf->isExternalControl());

        beastProbe.releaseAll(*world);
        CHECK(!wolf->isExternalControl());
        CHECK(!beastProbe.hasActiveWolves(world->tickCount()));

        // Damage dealt while tick is gated off must not be mistaken for a fresh hit when calm resumes.
        beastProbe.tick(*world, false);
        wolf->setLastHitBy(hero);
        wolf->changeAttribute(ATR_HITPOINTS, -20, false);
        CHECK(!wolf->isDead());
        gothic.tick(2000);
        hero->setPosition(wolf->position() + Tempest::Vec3(600.f, 0.f, 0.f));
        CHECK(beastProbe.console(*world, "calm", 5000, false).find("calm") != std::string::npos);
        beastProbe.tick(*world, false);
        CHECK(wolf->isExternalControl());

        // A genuinely fresh hit after resuming must still break calm.
        wolf->setLastHitBy(hero);
        wolf->changeAttribute(ATR_HITPOINTS, -10, false);
        CHECK(!wolf->isDead());
        beastProbe.tick(*world, false);
        CHECK(!wolf->isExternalControl());

        // Re-calm via command, then remove wolf and respawn same archetype: EntityId prevents ABA aliasing.
        std::string cmdErr;
        const auto calmCmd = parseJson("{\"type\":\"beast\",\"npc\":\"" + wolfWireId + "\",\"do\":\"calm\",\"ms\":5000}");
        CHECK(beastProbe.command(*world, calmCmd, cmdErr));
        CHECK(wolf->isExternalControl());

        world->removeNpc(*wolf);
        Npc* newWolf = world->addNpc(wolfInst, wolfPos);
        CHECK(newWolf != nullptr);

        cmdErr.clear();
        const auto staleCmd = parseJson("{\"type\":\"beast\",\"npc\":\"" + wolfWireId + "\",\"do\":\"listen\",\"ms\":3000}");
        CHECK(!beastProbe.command(*world, staleCmd, cmdErr));
        CHECK(cmdErr.find("no such wolf") != std::string::npos);

        // Next active tick releases stale entry cleanly without UAF and discovers the new wolf under a new serial.
        beastMsgs.clear();
        gothic.tick(600);
        beastProbe.tick(*world, true);
        CHECK(!beastMsgs.empty());
        if(!beastMsgs.empty()) {
          const auto bdoc = parseJson(beastMsgs.back());
          CHECK(bdoc["wolves"].IsArray() && bdoc["wolves"].Size() == 1u);
          if(bdoc["wolves"].IsArray() && bdoc["wolves"].Size() == 1u)
            CHECK(std::string_view(bdoc["wolves"][0]["id"].GetString()) != wolfWireId);
          }

        beastProbe.clear();
        hero->setPosition(savedHeroPos);
        }
      }

    // 7. SpeechDirector cached EntityId resolution, fallback, invalidation, and removal safety.
    {
      Npc* hero = world->player();
      Npc* vard = AiNpc::findNpc(*world, "ASH_VARD");
      Npc* mira = AiNpc::findNpc(*world, "ASH_MIRA");
      CHECK(hero != nullptr && vard != nullptr && mira != nullptr);
      if(hero != nullptr && vard != nullptr && mira != nullptr) {
        // Direct resolveNpc contract: miss -> cache populate -> O(1) hit -> stale fallback -> sticky missing.
        modkit::EntityId cached;
        CHECK(SpeechDirector::resolveNpc(*world, "ASH_VARD", cached) == vard);
        CHECK(cached == vard->entityId());
        // With a valid cached EntityId, O(1) lookup succeeds even with a mismatched symbol (proves no scan).
        CHECK(SpeechDirector::resolveNpc(*world, "NOT_A_REAL_SYMBOL", cached) == vard);
        // Stale EntityId falls back to symbol lookup and updates cache.
        cached = modkit::EntityId{999999999ull};
        CHECK(SpeechDirector::resolveNpc(*world, "ASH_VARD", cached) == vard);
        CHECK(cached == vard->entityId());
        // Missing entity sets sticky missing flag so follow-up ticks do not re-scan.
        bool missing = false;
        modkit::EntityId badId{999999998ull};
        CHECK(SpeechDirector::resolveNpc(*world, "NO_SUCH_NPC_2533", badId, &missing) == nullptr);
        CHECK(!badId.valid() && missing);
        CHECK(SpeechDirector::resolveNpc(*world, "ASH_VARD", badId, &missing) == nullptr);

        // Live SpeechDirector lifecycle across thinker, listener, Addressed, Voice, unload, and despawn.
        std::vector<std::string> speechMsgs;
        SpeechDirector speechProbe(
          [&](std::string&& s) { speechMsgs.push_back(std::move(s)); },
          []() { return true; },
          []() {});

        const auto savedHeroPos = hero->position();
        hero->setPosition(vard->position() + Tempest::Vec3(200.f, 0.f, 0.f));
        hero->setTarget(vard);

        // Listener & thinker populate cached EntityIds.
        speechProbe.sendPtt("ptt_start");
        speechProbe.onChatStatus(*world, parseJson(R"({"type":"chat_status","status":"thinking","npc":"ASH_MIRA"})"));
        speechProbe.tick(*world, 100);
        CHECK(speechProbe.isBusy());

        // onSessionUnload invalidates cached IDs; follow-up tick re-resolves via safe fallback.
        speechProbe.onSessionUnload();
        speechProbe.tick(*world, 120);
        CHECK(speechProbe.isBusy());

        // Addressed + streaming Voice populate cached speaker/addressee EntityIds.
        speechProbe.onSay(*world, parseJson(
          R"({"type":"say","npc":"ASH_VARD","to":"ASH_MIRA","line":"AIB_ADDR_2533","text":"Watch the road.","overlay":true,"stream":true})"),
          nullptr);
        speechProbe.tick(*world, 140);

        // Removing addressee clears thinker and addressed cleanly without UAF.
        world->removeNpc(*mira);
        speechProbe.tick(*world, 160);

        // Removing speaker handles Voice & say_end cleanly without UAF.
        hero->setTarget(nullptr);
        world->removeNpc(*vard);
        speechProbe.tick(*world, 180);
        speechProbe.onSayAudio(*world, parseJson(R"({"type":"say_end","line":"AIB_ADDR_2533"})"));
        speechProbe.tick(*world, 200);

        speechProbe.sendPtt("ptt_cancel");
        speechProbe.onStartLoading();
        CHECK(!speechProbe.isBusy());
        speechProbe.shutdown();
        hero->setPosition(savedHeroPos);
        }
      }

    // 8. #2714 dense 200+ NPC, 2,000+ interactive, 4,000+ waypoint parity & algorithmic probe contract:
    //    - NpcObserver shared single-source waynet Dijkstra (1 run per emitRoster across 200+ walled NPCs),
    //      EntityId proximity/throttle maps, and 0 nested armedApproach work when idle.
    //    - NpcView hoisted HeroAxes (1 call per multi-viewer batch) with exact from_hero parity.
    //    - NpcController::buildSnapshot O(log W) wpKdTree nearby_waypoints with bit-exact parity.
    //    - NpcChests::find / NpcChests::of indexed container lookups & live mutation coherence.
    {
      Npc* hero = world->player();
      Npc* kale = AiNpc::findNpc(*world, "ASH_KALE");
      CHECK(hero != nullptr && kale != nullptr);
      if(hero != nullptr && kale != nullptr) {
        const auto savedHeroPos = hero->position();
        const auto savedKalePos = kale->position();

        // Confirm solid Jolt wall at z = -3800 cm, x in [-2000, 2000] cm.
        CHECK(world->physic()->ray({0.f, 150.f, -3500.f}, {0.f, 150.f, -4100.f}).hasCol);
        CHECK(!world->physic()->ray({2500.f, 150.f, -3500.f}, {2500.f, 150.f, -4100.f}).hasCol);

        // 8a-8d run inside a nested scope so ScopedWayMatrixSwap restores Ashvale's real
        // WayMatrix (WP_ASH_SQUARE, WP_ASH_FOREST) before 8e tests NpcChests::of().
        {
          // 8a) Build a 4,096-node connected grid WayMatrix (64x64) spanning both sides of the wall,
          //     routing edges cleanly around the wall ends (|x| > 2050 cm), plus 200 freepoints and ties.
          constexpr size_t kCols = 64, kRows = 64;
          asset::WayNet denseNet;
          denseNet.points.reserve(kCols * kRows + 2);
          for(size_t r = 0; r < kRows; ++r) {
            const float z = -4960.f + float(r) * 40.f; // [-4960, -2440]
            for(size_t c = 0; c < kCols; ++c) {
              const float x = -3150.f + float(c) * 100.f; // [-3150, 3150]
              auto wp = std::make_shared<asset::WayPoint>();
              wp->name     = "WP_G_" + std::to_string(r) + "_" + std::to_string(c);
              wp->position = {x, 50.f, z};
              denseNet.points.push_back(std::move(wp));
              }
            }
          // Deliberate equal-distance tie pair at +/-15 cm around (-150, 50, -3500) -> competes for top-2!
          auto addExtraWp = [&](const char* nm, float x, float z) {
            auto wp = std::make_shared<asset::WayPoint>();
            wp->name     = nm;
            wp->position = {x, 50.f, z};
            denseNet.points.push_back(std::move(wp));
            };
          addExtraWp("WP_TIE_EARLY", -150.f + 15.f, -3500.f);
          addExtraWp("WP_TIE_LATE",  -150.f - 15.f, -3500.f);

          auto crossesWall = [](const Tempest::Vec3& a, const Tempest::Vec3& b) -> bool {
            const bool straddlesZ = (a.z < -3800.f && b.z > -3800.f) || (a.z > -3800.f && b.z < -3800.f) ||
                                    (a.z == -3800.f || b.z == -3800.f);
            if(!straddlesZ)
              return false;
            const float midX = 0.5f * (a.x + b.x);
            return std::abs(midX) <= 2050.f;
            };
          for(size_t r = 0; r < kRows; ++r) {
            for(size_t c = 0; c < kCols; ++c) {
              const size_t i = r * kCols + c;
              const auto&  a = denseNet.points[i];
              if(c + 1 < kCols) {
                const auto& b = denseNet.points[i + 1];
                if(!crossesWall({a->position.x, a->position.y, a->position.z},
                                {b->position.x, b->position.y, b->position.z}))
                  denseNet.edges.emplace_back(a, b);
                }
              if(r + 1 < kRows) {
                const auto& b = denseNet.points[i + kCols];
                if(!crossesWall({a->position.x, a->position.y, a->position.z},
                                {b->position.x, b->position.y, b->position.z}))
                  denseNet.edges.emplace_back(a, b);
                }
              }
            }

          auto denseWm = std::make_unique<WayMatrix>(*world, denseNet);
          for(size_t i = 0; i < 200; ++i)
            denseWm->addFreePoint({-150.f + float(i % 10) * 5.f, 0.f, -3500.f + float(i / 10) * 5.f},
                                  {1.f, 0.f, 0.f}, "FP_DENSE_2714_" + std::to_string(i));
          denseWm->buildIndex();
          AiBridgePerfContract::ScopedWayMatrixSwap wmSwap(*world, std::move(denseWm));

          // 8b) Spawn 205 human NPCs (200 behind the wall, 5 unwalled) and verify NpcObserver single-source Dijkstra.
          const auto humanInst = AiNpc::npcInstanceId(*world, "ASH_BRAN");
          CHECK(humanInst.has_value());
          std::vector<Npc*> spawnedNpcs;
          if(humanInst) {
            hero->setPosition({0.f, 50.f, -3500.f});
            hero->updateTransform();
            spawnedNpcs.reserve(205);
            for(size_t i = 0; i < 200; ++i) {
              const float nx = -1600.f + float(i % 20) * 165.f;
              const float nz = -4400.f + float(i / 20) * 40.f; // behind z = -3800 wall
              if(Npc* n = world->addNpc(*humanInst, {nx, 50.f, nz})) {
                n->updateTransform();
                spawnedNpcs.push_back(n);
                }
              }
            for(size_t i = 0; i < 5; ++i) {
              const float nx = -400.f + float(i) * 200.f;
              if(Npc* n = world->addNpc(*humanInst, {nx, 50.f, -3300.f})) {
                n->updateTransform();
                spawnedNpcs.push_back(n);
                }
              }
            CHECK(spawnedNpcs.size() == 205u);

            std::vector<std::string> obsMsgs;
            NpcObserver obs(
              [&](std::string&& s) { obsMsgs.push_back(std::move(s)); },
              [](const Npc&, std::string_view) -> std::string_view { return {}; });
            NpcObserver::RosterProbe rProbe{};
            obs.setProbe(&rProbe);
            obs.tick(*world);

            // Single shared Dijkstra across all 200+ walled NPCs!
            CHECK(rProbe.dijkstraRuns == 1u);
            CHECK(rProbe.armedPairsChecked == 0u);

            // Parse npc_roster and verify exact per-NPC `heard` parity in exact detectNpc traversal order.
            std::string rosterJson;
            for(const auto& m : obsMsgs) {
              const auto d = parseJson(m);
              if(std::string_view(d["type"].GetString()) == "npc_roster") {
                rosterJson = m;
                break;
                }
              }
            CHECK(!rosterJson.empty());
            const auto rDoc = parseJson(rosterJson);
            CHECK(rDoc["npcs"].IsArray() && rDoc["npcs"].Size() >= 205u);

            std::vector<Npc*> expectedOrder;
            world->detectNpc(hero->position(), 6000.f, [&](Npc& npc) {
              if(npc.isPlayer() || !world->rules().isHumanGuild(npc.guild()))
                return;
              if(AiNpc::npcId(*world, npc).empty())
                return;
              expectedOrder.push_back(&npc);
              });
            const auto& rosterArr = rDoc["npcs"].GetArray();
            CHECK(rosterArr.Size() == expectedOrder.size());

            auto refWalled = [&](const Tempest::Vec3& a, const Tempest::Vec3& b) -> bool {
              const float dx = b.x - a.x, dz = b.z - a.z;
              const float len = std::sqrt(dx * dx + dz * dz);
              if(len < 1.f)
                return false;
              const Tempest::Vec3 side = Tempest::Vec3(-dz / len, 0.f, dx / len) * 40.f;
              const auto& ph = *world->physic();
              return ph.ray(a, b).hasCol && ph.ray(a + side, b + side).hasCol && ph.ray(a - side, b - side).hasCol;
              };
            auto refWayInSight = [&](const Tempest::Vec3& eye) -> const WayPoint* {
              const auto& ph = *world->physic();
              return world->findWayPoint(eye, [&](const WayPoint& w) {
                if(!w.isConnected() || (w.position() - eye).quadLength() > 2000.f * 2000.f)
                  return false;
                return !ph.ray(eye, w.position() + Tempest::Vec3(0.f, 100.f, 0.f)).hasCol;
                });
              };
            auto refAround = [&](const WayPoint* from, const Tempest::Vec3& a, const Tempest::Vec3& b) -> float {
              const WayPoint* to = refWayInSight(b);
              if(from == nullptr || to == nullptr)
                return 20000.f;
              const float start = (from->position() - a).length();
              const float end   = (to->position() - b).length();
              using Step = std::pair<float, const WayPoint*>;
              std::priority_queue<Step, std::vector<Step>, std::greater<Step>> open;
              std::unordered_map<const WayPoint*, float> best;
              open.push({start, from});
              best[from] = start;
              while(!open.empty()) {
                auto [len, w] = open.top();
                open.pop();
                if(len > best[w])
                  continue;
                if(len + end > 10000.f)
                  break;
                if(w == to)
                  return len + end;
                for(const auto& c : w->connections()) {
                  const float next = len + float(c.len);
                  auto it = best.find(c.point);
                  if(it != best.end() && it->second <= next)
                    continue;
                  best[c.point] = next;
                  open.push({next, c.point});
                  }
                }
              return 20000.f;
              };

            const Tempest::Vec3 heroHead = hero->mapHeadBone();
            const WayPoint*     heroWay  = refWayInSight(heroHead);
            CHECK(heroWay != nullptr);

            size_t walledReachable = 0;
            size_t unwalledChecked = 0;
            size_t walledSeen      = 0;
            const size_t nCheck = std::min<size_t>(rosterArr.Size(), expectedOrder.size());
            for(size_t idx = 0; idx < nCheck; ++idx) {
              Npc* n = expectedOrder[idx];
              const float dist = std::sqrt(n->qDistTo(*hero));
              const Tempest::Vec3 nHead = n->mapHeadBone();
              const bool isWalled = (dist <= 6000.f) && refWalled(heroHead, nHead);
              if(isWalled && ((walledSeen++) % 8u) != 0u)
                continue;
              float expected = 20000.f;
              if(dist <= 6000.f) {
                if(!isWalled) {
                  expected = dist;
                  ++unwalledChecked;
                  } else {
                  expected = refAround(heroWay, heroHead, nHead);
                  if(expected < 20000.f)
                    ++walledReachable;
                  }
                }
              CHECK(std::abs(rosterArr[rapidjson::SizeType(idx)]["heard"].GetDouble() - double(expected)) <= 1.e-2);
              }
            CHECK(walledReachable > 0u);
            CHECK(unwalledChecked >= 5u);

            // Advance 600 ms and run second roster tick: still strictly 1 Dijkstra per tick.
            for(int st = 0; st < 12; ++st)
              gothic.tick(50);
            obsMsgs.clear();
            obs.tick(*world);
            CHECK(rProbe.dijkstraRuns == 2u);
            obs.setProbe(nullptr);
            obs.clear();

            // 8d) NpcController::buildSnapshot nearby_waypoints: O(log W) wpKdTree & exact parity on 4,096+ WPs!
            {
              Npc* probeNpc = spawnedNpcs[200];
              probeNpc->setPosition({-150.f, 50.f, -3500.f});
              NpcController snapCtrl([](std::string&&) {});
              AiBridgePerfContract::QueryProbes wpProbes{};
              std::string snapStr;
              {
                AiBridgePerfContract::ScopedWayMatrixProbes pScope(wmSwap.active(), wpProbes);
                snapStr = snapCtrl.buildSnapshot(*world, *probeNpc, AiNpc::npcId(*world, *probeNpc), "", false);
              }
              CHECK(wpProbes.wpNearestNodesVisited > 0u);
              CHECK(wpProbes.wpNearestNodesVisited < 800u); // << 4,098 + 200 linear scan!

              const auto snapDoc = parseJson(snapStr);
              CHECK(snapDoc["nearby_waypoints"].IsArray());

              // Exact reference linear forEachWayPoint oracle.
              struct RefNear { const WayPoint* wp; float qd; };
              std::vector<RefNear> refNear;
              const auto nPos = probeNpc->position();
              world->forEachWayPoint([&](const WayPoint& w) {
                if(w.isFreePoint())
                  return;
                const float qd = (w.position() - nPos).quadLength();
                if(qd >= 2000.f * 2000.f)
                  return;
                auto it = std::lower_bound(refNear.begin(), refNear.end(), qd,
                                           [](const RefNear& a, float d) { return a.qd < d; });
                if(refNear.size() < 6u || it != refNear.end()) {
                  refNear.insert(it, RefNear{&w, qd});
                  if(refNear.size() > 6u)
                    refNear.pop_back();
                  }
                });
              const auto& actualArr = snapDoc["nearby_waypoints"].GetArray();
              CHECK(actualArr.Size() == refNear.size());
              CHECK(actualArr.Size() == 6u);
              if(actualArr.Size() >= 2u) {
                // WP_TIE_LATE (higher index) must precede WP_TIE_EARLY on exact 15-cm distance tie.
                CHECK(std::string_view(actualArr[0]["name"].GetString()) == "WP_TIE_LATE");
                CHECK(std::string_view(actualArr[1]["name"].GetString()) == "WP_TIE_EARLY");
                }
              for(size_t i = 0; i < std::min<size_t>(actualArr.Size(), refNear.size()); ++i) {
                CHECK(std::string_view(actualArr[rapidjson::SizeType(i)]["name"].GetString()) == refNear[i].wp->name);
                CHECK(std::abs(actualArr[rapidjson::SizeType(i)]["distance"].GetDouble() -
                               std::sqrt(double(refNear[i].qd))) <= 1.e-6);
                }
            }

            for(Npc* n : spawnedNpcs)
              world->removeNpc(*n);
            spawnedNpcs.clear();
            }

          // 8c) NpcView::views hoisted HeroAxes: 1 heroAxes() call across 4 distinct live NPCs in all 4 quadrants!
          {
            const auto branInst   = AiNpc::npcInstanceId(*world, "ashvale_demo:bran");
            const auto miraInst   = AiNpc::npcInstanceId(*world, "ashvale_demo:mira");
            const auto vardInst   = AiNpc::npcInstanceId(*world, "ashvale_demo:vard");
            const auto raiderInst = AiNpc::npcInstanceId(*world, "ashvale_demo:raider_scout");
            CHECK(branInst.has_value() && miraInst.has_value() && vardInst.has_value() && raiderInst.has_value());
            if(branInst && miraInst && vardInst && raiderInst) {
              hero->setPosition({0.f, 50.f, -3300.f});
              hero->updateTransform();
              Npc* branTmp   = world->addNpc(*branInst,   {0.f, 50.f, -3000.f});
              Npc* miraTmp   = world->addNpc(*miraInst,   {0.f, 50.f, -3600.f});
              Npc* vardTmp   = world->addNpc(*vardInst,   {300.f, 50.f, -3300.f});
              Npc* raiderTmp = world->addNpc(*raiderInst, {-300.f, 50.f, -3300.f});
              CHECK(branTmp != nullptr && miraTmp != nullptr && vardTmp != nullptr && raiderTmp != nullptr);
              if(branTmp != nullptr && miraTmp != nullptr && vardTmp != nullptr && raiderTmp != nullptr) {
                branTmp->updateTransform();
                miraTmp->updateTransform();
                vardTmp->updateTransform();
                raiderTmp->updateTransform();
                const std::string reqJson = "[\"" + AiNpc::npcId(*world, *branTmp) + "\",\"" +
                                            AiNpc::npcId(*world, *miraTmp) + "\",\"" +
                                            AiNpc::npcId(*world, *vardTmp) + "\",\"" +
                                            AiNpc::npcId(*world, *raiderTmp) + "\"]";
                const auto reqDoc = parseJsonArray(reqJson);
                uint64_t axesCalls = 0;
                setHeroAxesCallCounter(&axesCalls);
                NpcView viewProbe([](std::string&&) {});
                const std::string viewsOut = viewProbe.views(*world, reqDoc);
                setHeroAxesCallCounter(nullptr);
                CHECK(axesCalls == 1u);
                const auto vDoc = parseJsonArray(viewsOut);
                CHECK(vDoc.IsArray() && vDoc.Size() == 4u);
                const HeroAxes refAx = heroAxes(*hero);
                auto refFromHero = [&](const Tempest::Vec3& at) -> std::string_view {
                  const auto  d   = at - hero->position();
                  const float len = std::sqrt(d.x * d.x + d.z * d.z);
                  if(len < 1.f)
                    return "ahead";
                  const float ahead = (d.x * refAx.aheadX + d.z * refAx.aheadZ) / len;
                  const float right = (d.x * refAx.rightX + d.z * refAx.rightZ) / len;
                  if(ahead >= 0.7f)
                    return "ahead";
                  if(ahead <= -0.7f)
                    return "behind";
                  return right > 0.f ? "right" : "left";
                  };
                for(const auto& vw : vDoc.GetArray()) {
                  if(!vw.HasMember("sees") || !vw["sees"].IsArray())
                    continue;
                  for(const auto& seenObj : vw["sees"].GetArray()) {
                    if(!seenObj.HasMember("id") || !seenObj.HasMember("from_hero"))
                      continue;
                    if(Npc* seenNpc = AiNpc::findNpc(*world, seenObj["id"].GetString()))
                      CHECK(std::string_view(seenObj["from_hero"].GetString()) == refFromHero(seenNpc->position()));
                    }
                  }
                }
              if(raiderTmp != nullptr) world->removeNpc(*raiderTmp);
              if(vardTmp   != nullptr) world->removeNpc(*vardTmp);
              if(miraTmp   != nullptr) world->removeNpc(*miraTmp);
              if(branTmp   != nullptr) world->removeNpc(*branTmp);
              }
          }
        } // wmSwap destructs here, restoring Ashvale's real WayMatrix before 8e.

        // 8e) NpcChests::find & NpcChests::of indexed lookup + cache coherence across 2,048 interactives.
        {
          uint32_t nextH = 271400u;
          // 1 non-container sharing vobName with duplicate containers (MUST be skipped by find()).
          world->addPlacement(WorldFixture::makeMob(*world, nextH++, "CHEST_DUP_2714", 0.f, 0.f, -3200.f, false), true);
          // 2 containers sharing vobName "CHEST_DUP_2714" (first container MUST win!).
          world->addPlacement(WorldFixture::makeMob(*world, nextH++, "CHEST_DUP_2714", 10.f, 0.f, -3200.f, true), true);
          world->addPlacement(WorldFixture::makeMob(*world, nextH++, "CHEST_DUP_2714", 20.f, 0.f, -3200.f, true), true);
          // 999 non-container filler mobs.
          for(size_t i = 0; i < 999; ++i) {
            const float x = -4000.f + float(i % 50) * 160.f;
            const float z = -4000.f + float(i / 50) * 160.f;
            world->addPlacement(WorldFixture::makeMob(*world, nextH++, "MOB_DECO_" + std::to_string(i), x, 0.f, z, false), true);
            }
          // 500 named containers spread across a 240m x 240m world extent.
          for(size_t i = 0; i < 500; ++i) {
            const float x = -12000.f + float(i % 25) * 1000.f;
            const float z = -12000.f + float(i / 25) * 1200.f;
            world->addPlacement(WorldFixture::makeMob(*world, nextH++, "CHEST_NAMED_" + std::to_string(i), x, 0.f, z, true), true);
            }
          // 10 owned containers (5 for ASH_KALE, 5 for OTHER_OWNER_2714).
          const std::string kaleSym = AiNpc::npcSymbol(*world, *kale);
          for(size_t i = 0; i < 10; ++i) {
            auto row = WorldFixture::makeMob(*world, nextH++, "CHEST_OWNED_" + std::to_string(i),
                                             500.f + float(i) * 80.f, 0.f, -3400.f, true);
            row->use->owner = (i < 5) ? kaleSym : "OTHER_OWNER_2714";
            world->addPlacement(row, true);
            }
          // 2 coincident unnamed containers at (1200, 0, -3500) -> CHEST_ENTITY_<id>.
          world->addPlacement(WorldFixture::makeMob(*world, nextH++, "", 1200.f, 0.f, -3500.f, true), true);
          world->addPlacement(WorldFixture::makeMob(*world, nextH++, "", 1200.f, 0.f, -3500.f, true), true);
          // 1 unique unnamed container at (1300, 0, -3500) -> MOB_1300_0_-3500 (later mutated to coincident!).
          world->addPlacement(WorldFixture::makeMob(*world, nextH++, "", 1300.f, 0.f, -3500.f, true), true);
          // 1 keyed container unlocked by ASH_KALE's wolf_pelt inventory item, plus 1 unowned chest near WP_ASH_SQUARE.
          {
            auto keyedRow = WorldFixture::makeMob(*world, nextH++, "CHEST_KEYED_KALE", 600.f, 0.f, -3400.f, true);
            world->mechanism(*keyedRow)->interaction->key = "ashvale_demo:wolf_pelt";
            world->addPlacement(keyedRow, true);
            world->addPlacement(WorldFixture::makeMob(*world, nextH++, "CHEST_NEAR_SQUARE", 100.f, 50.f, 0.f, true), true);
          }
          // 531 scattered unowned unnamed containers across a 240m x 240m world extent.
          for(size_t i = 0; i < 531; ++i) {
            const float x = -12500.f + float(i % 27) * 950.f;
            const float z = -12500.f + float(i / 27) * 1250.f;
            if(std::lround(x) == 1200 || std::lround(x) == 1300)
              continue;
            world->addPlacement(WorldFixture::makeMob(*world, nextH++, "", x, 0.f, z, true), true);
            }

          auto refFind = [&](std::string_view id) -> Interactive* {
            const auto want = AiNpc::upper(id);
            for(uint32_t i = 0; Interactive* m = world->mobsiById(i); ++i)
              if(m->isContainer() && NpcChests::id(*m) == want)
                return m;
            return nullptr;
            };
          auto refOf = [&](Npc& n) -> std::string {
            struct M { Interactive* c; std::string why; float d; };
            std::vector<M> mine;
            for(uint32_t i = 0; Interactive* m = world->mobsiById(i); ++i) {
              if(!m->isContainer())
                continue;
              auto w = NpcChests::whose(*world, n, *m);
              if(!w.empty()) {
                const auto dv = n.position() - m->position();
                mine.push_back({m, std::move(w), std::sqrt(dv.x * dv.x + dv.y * dv.y + dv.z * dv.z)});
                }
              }
            std::sort(mine.begin(), mine.end(), [](const M& a, const M& b) { return a.d < b.d; });
            rapidjson::StringBuffer buf;
            rapidjson::Writer<rapidjson::StringBuffer> wr(buf);
            wr.StartArray();
            for(const auto& m : mine) {
              Interactive& c = *m.c;
              wr.StartObject();
              const auto cid = NpcChests::id(c);
              wr.Key("id");       wr.String(cid.data(), rapidjson::SizeType(cid.size()));
              wr.Key("why");      wr.String(m.why.data(), rapidjson::SizeType(m.why.size()));
              wr.Key("distance"); wr.Int(int(m.d));
              wr.EndObject();
              }
            wr.EndArray();
            return std::string(buf.GetString(), buf.GetSize());
            };

          ContainerQueryProbe cProbe{};
          world->setContainerQueryProbe(&cProbe);

          // Indexed find() parity across named, mixed-case, duplicate, MOB_x_y_z, CHEST_ENTITY_*, non-container, miss.
          CHECK(NpcChests::find(*world, "chest_dup_2714") == refFind("chest_dup_2714"));
          CHECK(NpcChests::find(*world, "CHEST_DUP_2714") != nullptr);
          CHECK(NpcChests::find(*world, "MOB_DECO_0") == nullptr);
          CHECK(NpcChests::find(*world, "NO_SUCH_CHEST_2714") == nullptr);
          CHECK(NpcChests::find(*world, "MOB_1300_0_-3500") == refFind("MOB_1300_0_-3500"));
          CHECK(NpcChests::find(*world, "MOB_1300_0_-3500") != nullptr);
          for(size_t i = 0; i < 200; ++i) {
            const std::string q = (i % 2 == 0) ? ("chest_named_" + std::to_string(i)) : ("CHEST_NAMED_" + std::to_string(i));
            CHECK(NpcChests::find(*world, q) == refFind(q));
            }
          // Coincident chests resolved via CHEST_ENTITY_<id>.
          size_t coincidentChecked = 0;
          for(uint32_t i = 0; Interactive* m = world->mobsiById(i); ++i) {
            if(!m->isContainer())
              continue;
            const auto cid = NpcChests::id(*m);
            if(cid.rfind("CHEST_ENTITY_", 0) == 0) {
              CHECK(NpcChests::find(*world, cid) == m);
              ++coincidentChecked;
              }
            }
          CHECK(coincidentChecked >= 2u);
          CHECK(cProbe.indexBuilds == 1u);
          // O(1) containerOrder() matches linear mobsiId() across named, owned, keyed, and unnamed containers.
          if(Interactive* dupC = NpcChests::find(*world, "CHEST_DUP_2714"))
            CHECK(world->containerOrder(dupC) == world->mobsiId(dupC));
          if(Interactive* keyC = NpcChests::find(*world, "CHEST_KEYED_KALE"))
            CHECK(world->containerOrder(keyC) == world->mobsiId(keyC));
          CHECK(world->containerOrder(nullptr) == uint32_t(-1));

          // NpcChests::of() exact parity vs linear oracle (covers owner, key, and k-d tree unowned routine radius).
          kale->setPosition({500.f, 0.f, -3400.f});
          const std::string actualOf = NpcChests::of(*world, *kale);
          const auto        actualOfDoc = parseJsonArray(actualOf);
          const auto        refOfDoc    = parseJsonArray(refOf(*kale));
          CHECK(actualOfDoc.IsArray() && refOfDoc.IsArray());
          CHECK(actualOfDoc.Size() == refOfDoc.Size());
          CHECK(actualOfDoc.Size() >= 7u); // 5 owned + 1 keyed + 1 near WP_ASH_SQUARE
          CHECK(cProbe.ownerLookups == 1u);
          CHECK(cProbe.unownedKdVisits > 0u);
          CHECK(cProbe.unownedKdVisits < 500u); // << ~1,038 unowned linear scan * 2 routine waypoints (~2,076)
          for(rapidjson::SizeType i = 0; i < std::min(actualOfDoc.Size(), refOfDoc.Size()); ++i) {
            CHECK(std::string_view(actualOfDoc[i]["id"].GetString()) == std::string_view(refOfDoc[i]["id"].GetString()));
            CHECK(std::string_view(actualOfDoc[i]["why"].GetString()) == std::string_view(refOfDoc[i]["why"].GetString()));
            CHECK(actualOfDoc[i]["distance"].GetInt() == refOfDoc[i]["distance"].GetInt());
            }

          // Live mutation coherence: adding a coincident chest at (1300, 0, -3500) flips MOB_1300_0_-3500 -> CHEST_ENTITY_*.
          Interactive* origUnique = NpcChests::find(*world, "MOB_1300_0_-3500");
          CHECK(origUnique != nullptr);
          world->addPlacement(WorldFixture::makeMob(*world, nextH++, "", 1300.f, 0.f, -3500.f, true), true);
          CHECK(NpcChests::find(*world, "MOB_1300_0_-3500") == nullptr);
          if(origUnique != nullptr) {
            const std::string flippedId = NpcChests::id(*origUnique);
            CHECK(flippedId.rfind("CHEST_ENTITY_", 0) == 0);
            CHECK(NpcChests::find(*world, flippedId) == origUnique);
            }
          CHECK(cProbe.indexBuilds == 2u);

          // Live moveEvent coherence: moving an unowned chest into WP_ASH_FOREST's 1500 cm HomeRange updates spatial index.
          const WayPoint* forestWp = world->findPoint("WP_ASH_FOREST");
          CHECK(forestWp != nullptr);
          if(origUnique != nullptr && forestWp != nullptr) {
            const auto targetPos = forestWp->position() + Tempest::Vec3(50.f, 0.f, 0.f);
            Tempest::Matrix4x4 moved = Tempest::Matrix4x4::mkIdentity();
            moved.translate(targetPos.x, targetPos.y, targetPos.z);
            origUnique->setLocalTransform(moved);
            const std::string afterMoveOf = NpcChests::of(*world, *kale);
            const auto        afterDoc    = parseJsonArray(afterMoveOf);
            const auto        afterRef    = parseJsonArray(refOf(*kale));
            CHECK(afterDoc.Size() == afterRef.Size());
            CHECK(afterDoc.Size() == actualOfDoc.Size() + 1u);
            CHECK(cProbe.indexBuilds == 3u);
            }

          world->setContainerQueryProbe(nullptr);
          std::cout << "PASS: #2714 dense 205-NPC / 2,048-interactive / 4,096-WP parity & probes verified\n";
        }

        hero->setPosition(savedHeroPos);
        hero->updateTransform();
        kale->setPosition(savedKalePos);
        }
      }
    }

  bool chronicleCbCalled = false;
  AiBridge::requestChronicle([&](const ChronicleData& data) {
    chronicleCbCalled = true;
    CHECK(data.fate.empty());
    });
  CHECK(chronicleCbCalled);

  bool fateCbCalled = false;
  AiBridge::requestFateCard("end", "", "Hero", [&](const FateCard& card) {
    fateCbCalled = true;
    CHECK(card.off);
    });
  CHECK(fateCbCalled);

  // Trigger onSessionUnload cleanly.
  gothic.clearGame().reset();
  CHECK(gothic.world() == nullptr);

  std::cout << "PASS: Standalone ashvale_demo ModBridge + AiBridge lifecycle (0 Gothic II files)\n";
  }

void testG2Optional(const fs::path& repoRoot, const fs::path& g2Path) {
  std::error_code ec;
  if(!fs::exists(g2Path, ec)) {
    std::cout << "NOTE: --g2 path does not exist, skipping optional G2 check: " << g2Path << "\n";
    return;
    }

  const bool hasAiDir      = fs::is_directory(g2Path / "ai", ec);
  const bool isBasePackage = fs::is_regular_file(g2Path / "mod.json", ec);
  if(isBasePackage && hasAiDir) {
    modkit::ContentRegistry reg;
    modkit::ModHost mh;
    std::vector<std::string> warnings;
    std::string err;
    CHECK(mh.loadGamePackage(g2Path, {}, reg, true, warnings, err));
    CHECK(err.empty());
    CHECK(mh.activeGameId() == "base_gothic");
    CHECK(fs::equivalent(mh.activeAiPackDir(), g2Path / "ai"));

    ContractGameHost host;
    host.setActiveModHost(&mh);
    JsonWriter jw("hello");
    ModBridge::appendHelloWorldPack(jw, nullptr);
    const auto doc = parseJson(jw.finish());
    CHECK(std::string_view(doc["game_id"].GetString()) == "base_gothic");
    CHECK(fs::equivalent(fs::path(doc["ai_pack"].GetString()), g2Path / "ai"));
    std::cout << "PASS: --g2 base_gothic package ai/ handshake verified\n";
    }

  fs::path gothicDir;
  if(!isBasePackage)
    gothicDir = g2Path;
  else if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && envG2[0] != '\0')
    gothicDir = envG2;
  else if(fs::is_directory("/Volumes/DevSSD/Dev/games/Gothic II", ec))
    gothicDir = "/Volumes/DevSSD/Dev/games/Gothic II";

  if(gothicDir.empty() || !fs::is_directory(gothicDir, ec)) {
    std::cout << "NOTE: Skipping live G2 GameSession check (GOTHIC_DIR not found)\n";
    return;
    }

  const std::string baseStr = isBasePackage ? fs::weakly_canonical(g2Path).string() : std::string();
  if(!baseStr.empty()) {
    setEnvVar("JIVAT_BASE", baseStr.c_str());
    setEnvVar("JIVAT_BASE_STORE", "");
    } else {
    setEnvVar("JIVAT_BASE", nullptr);
    }
  setEnvVar("JIVAT_MODS", nullptr);
  setEnvVar("JIVAT_MODS_DISABLED", nullptr);
  setEnvVar("JIVAT_CONTENT", "");
  setEnvVar("JIVAT_GAME", nullptr);
  setEnvVar("GOTHIC_AI", "1");
  setEnvVar("GOTHIC_AI_URL", "ws://127.0.0.1:1");

  const std::string g2Str   = gothicDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char* argv[] = {
    "gothic-ai-bridge-contract",
    "-g", g2Str.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
  };
  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources resources;
  Gothic    gothic;
  gothic.isNpcInDialogFn = [](const Npc*) { return false; };
  GameMusic music;
  gothic.setupGlobalScripts();
  AiBridge bridge;

  gothic.setGame(std::make_unique<GameSession>("NEWWORLD.ZEN"));
  gothic.onWorldLoaded();
  gothic.tick(16);

  World* world = gothic.world();
  CHECK(world != nullptr);
  if(world != nullptr) {
    CHECK(world->rules().storyHost() != nullptr);
    JsonWriter jw("hello");
    ModBridge::appendHelloWorldPack(jw, world);
    const auto doc = parseJson(jw.finish());
    CHECK(std::string_view(doc["game_id"].GetString()) == "base_gothic");
    if(hasAiDir)
      CHECK(fs::equivalent(fs::path(doc["ai_pack"].GetString()), g2Path / "ai"));
    }
  gothic.clearGame().reset();
  std::cout << "PASS: --g2 live G2 session & storyHost() verified\n";
  }

void testVoiceBufferConcurrency() {
  // 1. Exact chunk-boundary spanning and tail zero-padding.
  {
    VoiceBuffer vb(22050);
    std::vector<int16_t> expected;
    const size_t sizes[] = {100u, 250u, 700u};
    int16_t val = 1;
    for(size_t sz : sizes) {
      std::vector<int16_t> chunk(sz);
      for(size_t i = 0; i < sz; ++i) {
        chunk[i] = val++;
        expected.push_back(chunk[i]);
        }
      vb.append(reinterpret_cast<const uint8_t*>(chunk.data()), chunk.size() * sizeof(int16_t));
      }
    vb.finish();
    CHECK(vb.isFinished());
    CHECK(!vb.isDrained());
    CHECK(vb.durationMs() == uint64_t(expected.size()) * 1000u / 22050u);

    std::vector<int16_t> got;
    int16_t frame[300];
    while(!vb.isDrained()) {
      vb.render(frame, 300u);
      got.insert(got.end(), frame, frame + 300u);
      }
    CHECK(got.size() >= expected.size());
    for(size_t i = 0; i < expected.size(); ++i)
      CHECK(got[i] == expected[i]);
    for(size_t i = expected.size(); i < got.size(); ++i)
      CHECK(got[i] == 0);
    CHECK(vb.lipTrack()->isFinished());
    }

  // 2. Concurrent producer (append + finish) and audio consumer (render) across 64 chunks.
  {
    VoiceBuffer vb(16000);
    constexpr size_t kChunks = 64u;
    constexpr size_t kChunkSamples = 512u;
    std::atomic<size_t> recordedSamples{0};
    vb.record([&](const int16_t*, size_t n) {
      recordedSamples.fetch_add(n, std::memory_order_relaxed);
      });

    std::thread producer([&]() {
      std::vector<int16_t> block(kChunkSamples);
      for(size_t c = 0; c < kChunks; ++c) {
        for(size_t i = 0; i < kChunkSamples; ++i)
          block[i] = int16_t(((c * kChunkSamples + i) % 1000u) + 1u);
        vb.append(reinterpret_cast<const uint8_t*>(block.data()), block.size() * sizeof(int16_t));
        }
      vb.finish();
      });

    int16_t out[256];
    size_t nonZero = 0;
    while(!vb.isDrained()) {
      vb.render(out, 256u);
      for(int16_t s : out)
        if(s != 0)
          ++nonZero;
      }
    producer.join();
    CHECK(vb.isFinished());
    CHECK(vb.isDrained());
    CHECK(nonZero == kChunks * kChunkSamples);
    CHECK(vb.durationMs() == (kChunks * kChunkSamples * 1000u) / 16000u);
    CHECK(vb.lipTrack()->isFinished());
    CHECK(recordedSamples.load(std::memory_order_relaxed) >= kChunks * kChunkSamples);
    }
  std::cout << "PASS: VoiceBuffer chunked PCM & multithreaded concurrency verified\n";
  }

void testJsonBuilderAndLineLibraryHelpers() {
  // JsonBuilder escapes quotes, backslashes, and control characters in arrays/objects.
  JsonBuilder b;
  b.startArray()
   .object()
     .str("name","WP_\"QUOTE\"\\SLASH")
     .str("room","SECTOR\nLINE")
     .integer("x",42)
     .boolean("fp",false)
   .end()
   .endArray();
  const auto encoded = b.finish();
  rapidjson::Document doc;
  doc.Parse(encoded.data(),encoded.size());
  CHECK(!doc.HasParseError() && doc.IsArray() && doc.Size()==1);
  CHECK(std::string_view(doc[0]["name"].GetString())=="WP_\"QUOTE\"\\SLASH");
  CHECK(std::string_view(doc[0]["room"].GetString())=="SECTOR\nLINE");
  CHECK(doc[0]["x"].GetInt()==42);
  CHECK(!doc[0]["fp"].GetBool());

  // LineLibrary::add() returns Line& directly without requiring follow-up find() scans.
  LineLibrary lib;
  auto& added = lib.add("AIB_TEST_1","ASH_MIRA","Hello world");
  added.mood   = "friendly";
  added.filler = true;
  added.to     = "ASH_BRAN";
  auto* found = lib.find("AIB_TEST_1");
  CHECK(found==&added);
  CHECK(found->mood=="friendly" && found->filler && found->to=="ASH_BRAN");

  // BodyController::hasPendingEvents() reports empty cleanly without serializing JSON.
  BodyController::reset("contract_test");
  BodyController::drainJson();
  CHECK(!BodyController::hasPendingEvents());

  std::cout << "PASS: JsonBuilder escaping, LineLibrary::add() ref, BodyController::hasPendingEvents()\n";
  }

} // namespace

int main(int argc, char** argv) {
  fs::path g2Path;
  for(int i = 1; i + 1 < argc; ++i) {
    if(std::strcmp(argv[i], "--g2") == 0)
      g2Path = argv[++i];
    }

  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_ai_bridge_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot, ec);

  try {
    const fs::path repoRoot(MODKIT_REPO_ROOT);
    testVoiceBufferConcurrency();
    testJsonBuilderAndLineLibraryHelpers();
    testRpgContractsAndBaseGothicHello(repoRoot, tmpRoot);
    testStandaloneSessionAndAiBridgeLifecycle(repoRoot, tmpRoot);
    if(!g2Path.empty())
      testG2Optional(repoRoot, g2Path);
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(failCount != 0) {
    std::fprintf(stderr, "gothic-ai-bridge-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE M4 AI BRIDGE CONTRACT TESTS PASSED\n";
  return 0;
  }
