// Phase R1 contract test: standalone Action-RPG boot, UTF-8 GthFont, ModManifest kind="game",
// ModGameRules, GameSession world load + player movement + v58 save/load with game_id, and
// StandaloneMenu — with ZERO Gothic II files, ZERO GOTHIC_DIR, ZERO JIVAT_BASE.
//
// Optional helper modes:
//   --save-coop <file> and --load-coop <file> run opposite halves of the server restart check.
//   gothic-standalone-game-contract --write-solar-clock <new_dir> for the playerless scene
//   gothic-standalone-game-contract --write-world <out_dir>
//   Copies mods/examples/empty_game into <out_dir> and generates content/worlds/meadow.zen
//   chunks via writeWorldChunks() so Gothic2Notr --game <out_dir> can be launched interactively.

#include "camera.h"
#include "commandline.h"
#include "modkit/worldadapter.h"
#include "game/gamesession.h"
#include "game/playercontrol.h"
#include "game/questlog.h"
#include "game/serialize.h"
#include "jsonread.h"
#include "sessionbranch.h"
#include "sessionspeech.h"
#include "gothic.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modgamerules.h"
#include "physics/dynamicworld.h"
#include "playercommand.h"
#include "resources.h"
#include "ui/standalonemenu.h"
#include "utils/gthfont.h"
#include "utils/utf8.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"
#include "meadow_fixture.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/EventDispatcher>
#include <Tempest/LineEdit>
#include <Tempest/TextCodec>

#include <algorithm>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir, const char* package) {
  std::error_code ec;
  fs::remove_all(outDir, ec);
  fs::create_directories(outDir);
  fs::copy(repoRoot / "mods" / package, outDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto mesh = buildMeadowMesh();
  const auto manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

void testTextBoundaries() {
  // Cursor offsets are bytes. Each selection below is one visible editing unit.
  const std::vector<std::string> clusters = {"ё", "e\u0301", "👩🏽‍🚀", "🇵🇱", "क्ष", "\r\n", "Z"};
  std::string text;
  for(const auto& cluster:clusters)
    text += cluster;
  size_t cursor = 0;
  for(const auto& cluster:clusters) {
    const auto after = GothicText::nextGrapheme(text,cursor);
    CHECK(text.substr(cursor,after-cursor)==cluster);
    CHECK(GothicText::prevGrapheme(text,after)==cursor);
    cursor = after;
    }
  CHECK(cursor==text.size());
  CHECK(GothicText::commonIdentifierPrefix("NPC_Алхимик","npc_Актёр")=="NPC_А");
  CHECK(GothicText::commonIdentifierPrefix("ID_Ё","id_ё")=="ID_");
  const std::string opaque = "öЁ\xff";
  for(char byte : opaque)
    CHECK(GothicText::asciiUpper(byte)==byte && GothicText::asciiLower(byte)==byte);
  CHECK(GothicText::fromWindows1251("\xA8\xB8\x97")=="Ёё—");
  CHECK(GothicText::fromWindows1251("\x98",true)=="\uFFFD");
  const auto pl = GothicText::Codepage::Windows1250;
  CHECK(GothicText::fromLegacy(pl,"Za\xbf\xf3\xb3\xe6 g\xea\x9cl\xb9 ja\x9f\xf1")=="Zażółć gęślą jaźń");
  CHECK(GothicText::fromLegacy(pl,"\x81",true)=="\uFFFD");
  bool rejected = false;
  try { (void)GothicText::fromLegacy(pl,"\x81"); }
  catch(const std::invalid_argument&) { rejected = true; }
  CHECK(rejected);
  CHECK(GothicText::fromLegacy(pl,"\xb9")=="ą" && GothicText::fromWindows1251("\xb9")=="№");
  CHECK(GothicText::valid("🙂\uFFFD") && GothicText::count("🙂\uFFFD")==2);
  CHECK(!GothicText::valid("\xed\xa0\x80") && !GothicText::valid("\xf0\x9f"));
  CHECK(!GothicText::valid("\xc0\x80") && !GothicText::valid("\xf4\x90\x80\x80"));
  }

void testCommittedText() {
  Tempest::LineEdit edit;
  Tempest::EventDispatcher dispatch;
  edit.setText("AB");
  edit.setSelection(1,1);
  Tempest::KeyEvent physical(Tempest::Event::K_E,'e',Tempest::Event::M_NoModifier);
  dispatch.dispatchKeyDown(edit,physical,18);
  CHECK(std::string_view(edit.text().c_str())=="AB");
  Tempest::TextInputEvent commit("ё🙂e\u0301");
  dispatch.dispatchTextInput(edit,commit);
  CHECK(std::string_view(edit.text().c_str())=="Aё🙂e\u0301B");
  Tempest::TextInputEvent next("!");
  dispatch.dispatchTextInput(edit,next);
  CHECK(std::string_view(edit.text().c_str())=="Aё🙂e\u0301!B");
  edit.setText("A🙂B");
  edit.setSelection(5,5);
  Tempest::KeyEvent back(Tempest::Event::K_Back);
  dispatch.dispatchKeyDown(edit,back,51);
  CHECK(std::string_view(edit.text().c_str())=="AB" && edit.selectionStart()==edit.text().charAt(1));

  Tempest::TextModel model("AB");
  Tempest::TextModel::CommandInsert insert(commit.text,model.charAt(1));
  insert.redo(model);
  insert.undo(model);
  CHECK(std::string_view(model.c_str())=="AB");
  CHECK(Tempest::TextCodec::toUtf8(Tempest::TextCodec::toUtf16(commit.text))==commit.text);
  const char16_t dangling = 0xd802;
  CHECK(Tempest::TextCodec::toUtf8(std::u16string_view(&dangling,1))=="\uFFFD");
  std::string field = "Ё👩🏽‍🚀Z";
  modkit::detail::truncateUtf8(field,8);
  CHECK(field=="Ё");
  }

void testUtf8Font(const fs::path& repoRoot) {
  const fs::path jsonPath = repoRoot / "assets" / "engine-core" / "fonts" / "engine_font.json";
  uint32_t height = 0;
  std::string texName;
  std::vector<GthFont::UnicodeGlyph> glyphs;
  std::string err;
  CHECK(GthFont::readUtf8FontJson(jsonPath, height, texName, glyphs, err));
  CHECK(height >= 16 && height <= 48);
  CHECK(texName == "engine_font.png");
  CHECK(glyphs.size() >= 280);

  int fallbackWidth = 0;
  const std::string missing = "Ёё—«»…ĄĆĘŁŃÓŚŹŻąćęłńóśźż";
  for(size_t offset=0; offset<missing.size();) {
    const auto codepoint = GothicText::next(missing,offset);
    const auto glyph = std::find_if(glyphs.begin(),glyphs.end(),[codepoint](const GthFont::UnicodeGlyph& g) {
      return g.codepoint==codepoint;
      });
    CHECK(glyph!=glyphs.end());
    if(glyph==glyphs.end())
      continue;
    CHECK(glyph->glyph.width>0);
    fallbackWidth += glyph->glyph.width;
    }

  GthFont font(height, std::move(glyphs), nullptr, Tempest::Color(1.f));
  CHECK(font.isUnicode());
  CHECK(font.pixelSize() == int(height));

  asset::Font original{"test",height,{}};
  original.glyphs.resize(256);
  original.glyphs[0xC0].width = 11;  // А in the Russian FNT
  original.glyphs[0xA3].width = 21;  // Ł in Windows-1250, Ј in Windows-1251
  original.glyphs[0xB9].width = 22;  // ą in Windows-1250, № in Windows-1251
  GthFont polish(original,GothicText::Codepage::Windows1250,nullptr,Tempest::Color(1.f));
  polish.setFallback(font,Tempest::Color(1.f),{},{});
  CHECK(polish.textSize("Ł").w==21);
  CHECK(polish.textSize("ą").w==22);
  CHECK(polish.textSize("źА")==font.textSize("źА"));
  GthFont gothic(original,GothicText::Codepage::Windows1251,nullptr,Tempest::Color(1.f));
  gothic.setFallback(font,Tempest::Color(1.f),{},{});
  CHECK(gothic.textSize("Ј№").w==43);
  CHECK(gothic.textSize("А"+missing)==Tempest::Size(11+fallbackWidth,int(height)));
  gothic.setScale(2.f);
  CHECK(gothic.textSize("А"+missing)==Tempest::Size(2*(11+fallbackWidth),2*int(height)));
  CHECK(gothic.lineCount(22,"А Ёё")==2);
  const auto shortWidth = gothic.textSize("АŁ...").w;
  CHECK(gothic.elideText("АŁЁёжик идёт",shortWidth)=="АŁ...");

  Tempest::Pixmap glyphImage(8,8,Tempest::TextureFormat::RGBA8);
  auto* pixels = static_cast<uint8_t*>(glyphImage.data());
  std::fill_n(pixels,glyphImage.dataSize(),uint8_t(0));
  for(size_t y=2;y<6;++y)
    std::fill_n(pixels+y*8*4,4,uint8_t(255));
  GthFont caps(16,{{U'E',{15,{{0.f,0.f},{1.f,1.f}}}}},nullptr,Tempest::Color(1.f));
  const auto capInk = caps.measureInk(glyphImage);
  CHECK(capInk.top==0.25f && capInk.bottom==0.75f);
  const auto bitmap = Tempest::Pixmap((jsonPath.parent_path()/texName).u16string());
  caps.setFallback(font,Tempest::Color(1.f),capInk,font.measureInk(bitmap));
  CHECK(caps.textSize("Ё").w==int(15.f*float(font.textSize("Ё").w)/float(font.textSize("E").w)));

  // A package can supply a font with a different height and a partial glyph set.
  GthFont::UnicodeGlyph customA{U'A',{}};
  customA.glyph.width = 8;
  GthFont custom(2*height,{customA},nullptr,Tempest::Color(1.f));
  custom.setFallback(font,Tempest::Color(1.f),{},{});
  CHECK(custom.textSize("A"+missing)==Tempest::Size(8+2*fallbackWidth,2*int(height)));

  const auto szAscii = font.textSize("Hello World");
  const auto szCyr   = font.textSize("Привет, мир! Готика");
  const auto szLat1  = font.textSize("Überraschung — ✓");
  const auto szBad   = font.textSize(std::string_view("\xFF\xFE" "OK", 4));
  CHECK(szAscii.w > 40 && szAscii.h == int(height));
  CHECK(szCyr.w > 60 && szCyr.h == int(height));
  CHECK(szLat1.w > 50 && szLat1.h == int(height));
  CHECK(szBad.w > 10);

  // Reserving space for the ellipsis must never keep only the base of a decomposed letter.
  const auto clipWidth = font.textSize("Ёe...").w;
  CHECK(font.elideText("Ёe\u0301 широкий текст",clipWidth)=="Ё...");
  CHECK(font.elideText("Ёлочка",font.textSize(".").w)==".");

  const int32_t lines = font.lineCount(80, "Привет мир добро пожаловать в открытый движок");
  CHECK(lines >= 2);
  }

void testManifestAndLoadOrder(const fs::path& repoRoot) {
  const fs::path gameJson = repoRoot / "mods" / "examples" / "empty_game" / "mod.json";
  std::ifstream in(gameJson, std::ios::binary);
  CHECK(bool(in));
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};

  modkit::ModManifest gm;
  std::string err;
  CHECK(modkit::ContentRegistry::parseManifestJson(text, gm, err));
  CHECK(gm.id == "empty_game");
  CHECK(gm.kind == modkit::ModKind::Game);
  CHECK(gm.game.has_value());
  CHECK(gm.game->entryWorld == "meadow.zen");
  CHECK(gm.game->playerArchetype == "PC_HERO");
  modkit::ModManifest legacy;
  CHECK(modkit::ContentRegistry::parseManifestJson(
      R"({"id":"legacy","version":"1.0.0","kind":"game","sdk_api":"^4.0","game":{"entry_world":"meadow.zen","player_archetype":""}})",
      legacy, err));
  CHECK(legacy.game && legacy.game->playerArchetype == "PC_HERO");

  CHECK(modkit::ContentRegistry::parseManifestJson(
      R"({"id":"legacy","version":"1","kind":"game","sdk_api":"4.0","game":{"entry_world":"meadow.zen"}})",
      legacy, err));
  CHECK(legacy.game && legacy.game->playerArchetype == "PC_HERO");

  // Game package always sorts before regular addon mods regardless of alphabetical order.
  modkit::ModManifest addon;
  addon.id = "aaa_addon";
  addon.version = "1.0.0";
  addon.kind = modkit::ModKind::Mod;
  std::vector<modkit::ModManifest> ordered;
  CHECK(modkit::ContentRegistry::resolveLoadOrder({addon, gm}, ordered, err));
  CHECK(ordered.size() == 2);
  CHECK(ordered[0].id == "empty_game");
  CHECK(ordered[1].id == "aaa_addon");

  // Two simultaneous kind="game" packages must be rejected.
  modkit::ModManifest gm2 = gm;
  gm2.id = "second_game";
  CHECK(!modkit::ContentRegistry::resolveLoadOrder({gm, gm2}, ordered, err));

  // Normal Gothic discovery (`includeGames=false`) skips kind="game" packages in mods/examples.
  std::map<std::string, fs::path> dirs;
  CHECK(modkit::discoverMods(repoRoot / "mods" / "examples", {}, ordered, dirs, err, false));
  for(const auto& m : ordered)
    CHECK(m.id != "empty_game");
  }

void testStandaloneMenu() {
  const auto mainSpec = StandaloneMenu::buildPanel("Empty RPG Template", "empty_game", false, false, false);
  CHECK(mainSpec.id == StandaloneMenu::PanelId);
  CHECK(mainSpec.title == "Empty RPG Template");
  CHECK(!mainSpec.body.empty());

  bool newGameCalled = false;
  bool quitCalled    = false;
  StandaloneMenu::Callbacks cb;
  cb.onNewGame = [&]() { newGameCalled = true; };
  cb.onQuit    = [&]() { quitCalled = true; };
  CHECK(StandaloneMenu::handleAction(StandaloneMenu::PanelId, "engine:new_game", cb));
  CHECK(StandaloneMenu::handleAction(StandaloneMenu::PanelId, "engine:quit", cb));
  CHECK(!StandaloneMenu::handleAction("other:panel", "engine:quit", cb));
  CHECK(newGameCalled && quitCalled);
  }

void testSolarClock(Gothic& gothic) {
  CHECK(gothic.defaultPlayer().empty());
  gothic.setGame(std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules()));
  const auto checkScene = [&] {
    auto& session = *gothic.gameSession();
    const auto& data = session.contentRegistry();
    CHECK(session.modHost().activeGameId() == "solar_clock");
    CHECK(gothic.isInGameAndAlive());
    CHECK(!gothic.player() && !gothic.cameraTarget() && gothic.world()->npcCount() == 0);
    CHECK(session.rules()->findSymbolIndex("PC_HERO") == size_t(-1));
    CHECK(!session.rules()->isNpcInstance(1));
    CHECK(data.npcCount() == 0 && data.itemCount() == 0);
    CHECK(data.factionCount() == 0 && data.chapterCount() == 0 && !data.hasGuildRules());
    CHECK(session.camera().isFree());
    };
  checkScene();
  std::string report;
  CHECK(gothic.reloadModFull(report));
  checkScene();

  auto& session = *gothic.gameSession();
  auto& camera = session.camera();
  const auto start = camera.saveState().origin;
  PlayerControl input;
  input.onKeyPressed(KeyCodec::Forward, Tempest::Event::K_W, KeyCodec::Mapping::Primary);
  CHECK(input.tickMove(50));
  input.onKeyReleased(KeyCodec::Forward, KeyCodec::Mapping::Primary);
  CHECK(session.tick(16));
  camera.tick(16);
  session.world()->updateLandscape(camera);
  const auto moved = camera.saveState().origin;
  CHECK((moved - start).length() > 49.f);
  const auto toggle = [&] {
    modkit::RealWorldAdapter adapter(*gothic.world());
    CHECK(!adapter.heroId().valid());
    CHECK(gothic.gameSession()->modHost().dispatchHotkey(adapter, "Alt+7", {}));
    };
  toggle();
  CHECK(session.time().hour() == 0);
  CHECK(gothic.reloadModData(report));
  checkScene();
  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter writer(bytes);
    Serialize out(writer);
    Tempest::Pixmap thumb;
    session.save(out, "Midnight", thumb);
  }
  gothic.clearGame().reset();
  {
    Tempest::MemReader reader(bytes);
    Serialize in(reader);
    gothic.setGame(std::make_unique<GameSession>(in, gothic.createStandaloneRules()));
  }
  checkScene();
  CHECK(gothic.camera()->saveState().origin == moved);
  CHECK(gothic.gameSession()->time().hour() == 0);
  toggle();
  CHECK(gothic.gameSession()->time().hour() == 12);
  gothic.clearGame().reset();
  CHECK(!gothic.isInGameAndAlive() && !gothic.world() && !gothic.camera());
  }

void testServerSession(Gothic& gothic) {
  const auto server = GameSession::Mode::Server;
  auto checkHeadless = [](GameSession& session) {
    CHECK(!session.player());
    CHECK(!session.tryCamera());
    CHECK(!session.view());
    CHECK(!session.hasAudioDevice());
    };
  Tempest::Vec3 referencePos = {};
  int64_t referenceTime = 0;
  for(unsigned fps : {60u, 30u, 120u}) {
    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules(), server);
    checkHeadless(*session);
    auto* world = session->world();
    const auto symbol = session->rules()->findSymbolIndex("PC_HERO");
    CHECK(symbol != size_t(-1));
    if(symbol == size_t(-1))
      return;

    // Spawn a regular NPC above the meadow on the first committed step.
    Npc* npc = nullptr;
    const auto start = session->tickCount();
    unsigned commands = 0;
    auto dispatch = [&] {
      CHECK(session->tickCount() == start + 16 * commands);
      if(++commands == 1)
        npc = world->addNpc(symbol, Tempest::Vec3{0.f, 160.f, 0.f});
      };
    unsigned steps = 0;
    unsigned previous = 0;
    for(unsigned frame = 1; frame <= 2 * fps; ++frame) {
      const auto now = frame * 1000 / fps;
      steps += session->advanceServer(now - previous, dispatch);
      CHECK(steps == now / 16);
      CHECK(commands == steps);
      previous = now;
      }
    CHECK(session->tickCount() == start + 2000);
    CHECK(world->npcSimTierStats().fullNpcTicks > 0);
    CHECK(npc != nullptr);
    if(!npc)
      return;
    CHECK(!world->assignPlayer(PlayerId::Local, *npc));
    checkHeadless(*session);
    const auto pos = npc->position();
    CHECK(pos.y > -100.f && pos.y < 100.f);
    if(fps == 60) {
      referencePos = pos;
      referenceTime = session->time().toInt();
      }
    else {
      CHECK(session->time().toInt() == referenceTime);
      CHECK(std::hypot(pos.x - referencePos.x, pos.y - referencePos.y, pos.z - referencePos.z) < 0.01f);
      continue;
      }

    const auto id = npc->entityId();
    CHECK(id.valid());
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter writer(bytes);
      Serialize out(writer);
      Tempest::Pixmap emptyThumb;
      session->save(out, "Server", emptyThumb);
    }
    session.reset();
    Tempest::MemReader reader(bytes);
    Serialize in(reader);
    GameSession loaded(in, gothic.createStandaloneRules(), server);
    checkHeadless(loaded);
    CHECK(loaded.tickCount() == start + 2000);
    CHECK(loaded.time().toInt() == referenceTime);
    auto* restored = loaded.world()->findNpcByEntityId(id);
    CHECK(restored != nullptr);
    if(restored) {
      const auto p = restored->position();
      CHECK(std::hypot(p.x - pos.x, p.y - pos.y, p.z - pos.z) < 0.01f);
      }
    // A stalled host drops excess whole steps and keeps the fractional remainder.
    CHECK(loaded.advanceServer(1000, {}) == 4);
    CHECK(loaded.advanceServer(0, {}) == 0);
    CHECK(loaded.advanceServer(8, {}) == 1);
    CHECK(loaded.tickCount() == start + 2080);

    // The damage callback selects the sender and disables itself without a local hero.
    if(restored) {
      auto* sender = loaded.world()->addNpc(restored->instanceSymbol(), restored->position() + Tempest::Vec3{150.f, 0.f, 0.f});
      const auto callback = loaded.rules()->findFunction("B_STOPMAGICFLEE");
      CHECK(sender && callback.isValid());
      if(!sender || !callback.isValid())
        return;
      restored->setSensesRange(500);
      restored->setPerceptionEnable(PERC_ASSESSDAMAGE, callback.ptr);
      loaded.world()->sendPassivePerc(*sender, *sender, PERC_ASSESSDAMAGE);
      CHECK(restored->hasPerc(PERC_ASSESSDAMAGE) && restored->target() != sender);
      CHECK(loaded.advanceServer(16, {}) == 1);
      CHECK(!restored->hasPerc(PERC_ASSESSDAMAGE) && restored->target() == sender);

      // Use a fresh observer. The previous callback queued a flee state.
      auto* observer = loaded.world()->addNpc(restored->instanceSymbol(), restored->position() - Tempest::Vec3{150.f, 0.f, 0.f});
      CHECK(observer);
      if(!observer)
        return;
      CHECK(loaded.world()->assignPlayer(PlayerId(2), *restored));
      CHECK(loaded.world()->assignPlayer(PlayerId(3), *sender));
      observer->setSensesRange(500);
      // Periodic perception must choose the closer participant without a local hero.
      observer->setSenses(int32_t(SensesBit::SENSE_SMELL));
      observer->setPerceptionEnable(PERC_ASSESSPLAYER, callback.ptr);
      CHECK(loaded.advanceServer(16, {}) == 1);
      observer->setPerceptionDisable(PERC_ASSESSPLAYER);
      CHECK(observer->target() == restored);
      const auto& near = loaded.world()->npcNearList();
      CHECK(std::count(near.begin(), near.end(), observer) == 1);

      restored->setPosition(observer->position() + Tempest::Vec3{8000.f, 0.f, 0.f});
      CHECK(loaded.advanceServer(16, {}) == 1);
      CHECK(std::count(near.begin(), near.end(), observer) == 1);
      CHECK(loaded.world()->releasePlayer(PlayerId(3)));
      CHECK(loaded.advanceServer(16, {}) == 1);
      CHECK(std::count(near.begin(), near.end(), observer) == 0);
      CHECK(loaded.world()->releasePlayer(PlayerId(2)));
      CHECK(loaded.advanceServer(16, {}) == 1);
      CHECK(std::count(near.begin(), near.end(), observer) == 1);

      // Two speakers can independently address one NPC. The host chooses who can hear.
      CHECK(loaded.world()->assignPlayer(PlayerId(2), *restored));
      CHECK(loaded.world()->assignPlayer(PlayerId(3), *sender));
      const auto a=loaded.bindInput(PlayerId(2),11), b=loaded.bindInput(PlayerId(3),22);
      const auto addressee=observer->entityId();
      const uint32_t listeners[]={a,b,b};
      using Audience=GameSession::ReplyAudience;
      CHECK(!loaded.beginNpcTurn(a,1,sender->entityId(),listeners));
      const auto first=loaded.beginNpcTurn(a,1,addressee,listeners);
      const auto second=loaded.beginNpcTurn(b,1,addressee,listeners);
      CHECK(first && first->speaker==restored->entityId() && first->addressee==addressee);
      CHECK(first && first->witnesses==std::vector<uint32_t>{22});
      CHECK(second && second->participant==22 && second->witnesses==std::vector<uint32_t>{11});
      CHECK(!loaded.beginNpcTurn(a,1,addressee,listeners));
      CHECK(loaded.advanceServer(16,{})==1);
      CHECK(loaded.finishNpcTurn(b,1,Audience::Private,listeners)==std::vector<uint32_t>{b});
      CHECK(loaded.finishNpcTurn(a,1,Audience::Audible,listeners)==std::vector<uint32_t>({a,b}));
      CHECK(loaded.finishNpcTurn(a,1,Audience::Private).empty());
      CHECK(!loaded.beginNpcTurn(a,1,addressee,listeners));
      CHECK(loaded.beginNpcTurn(a,2,addressee,listeners));
      CHECK(loaded.beginNpcTurn(b,2,addressee,listeners));
      CHECK(loaded.disconnectInput(a));
      const auto back=loaded.reconnectInput(PlayerId(2),11);
      CHECK(back && back!=a);
      const uint32_t current[]={back,b};
      CHECK(loaded.finishNpcTurn(a,2,Audience::Audible,current).empty());
      CHECK(loaded.finishNpcTurn(b,2,Audience::Audible,current)==std::vector<uint32_t>{b});
      CHECK(loaded.beginNpcTurn(b,3,addressee,current));
      CHECK(loaded.finishNpcTurn(b,3,Audience::Cancel).empty());
      CHECK(loaded.beginNpcTurn(b,4,addressee,current));
      CHECK(loaded.finishNpcTurn(b,3,Audience::Private).empty());
      CHECK(loaded.finishNpcTurn(b,4,Audience::Private)==std::vector<uint32_t>{b});
      }
    }
  }

void testServerRegions(Gothic& gothic) {
  GameSession session("meadow.zen", gothic.createStandaloneRules(), GameSession::Mode::Server);
  auto& world = *session.world();
  const auto symbol = session.rules()->findSymbolIndex("PC_HERO");
  const auto callback = session.rules()->findFunction("B_STOPMAGICFLEE");
  const auto spawn = [&](float x) { return world.addNpc(symbol, Tempest::Vec3{x, 160.f, 500.f}); };
  auto *first = spawn(-4500.f), *second = spawn(-4100.f);
  auto *west = spawn(-4650.f), *east = spawn(4650.f);
  CHECK(first && second && west && east && callback.isValid());
  if(!first || !second || !west || !east || !callback.isValid())
    return;
  CHECK(world.assignPlayer(PlayerId(2), *first));
  CHECK(world.assignPlayer(PlayerId(3), *second));
  const auto& near = world.npcNearList();
  const auto& stats = world.npcSimTierStats();
  const auto step = [&](const char* phase, size_t expected) {
    const auto before = stats.fullNpcTicks + stats.simplifiedNpcTicks;
    CHECK(session.advanceServer(16, {}) == 1);
    const auto ticks = stats.fullNpcTicks + stats.simplifiedNpcTicks - before;
    CHECK(ticks == 4 && world.npcCount() == 4);
    CHECK(near.size() == expected);
    CHECK(world.societyVisibilityBlocker(*west) == "hero_near");
    CHECK((world.societyVisibilityBlocker(*east) == "hero_near") == (expected == 4));
    CHECK(std::count(near.begin(), near.end(), west) == 1);
    CHECK(std::count(near.begin(), near.end(), east) == (expected == 4 ? 1 : 0));
    std::cout << "server regions " << phase << " near=" << near.size() << " full=" << stats.full
              << " simplified=" << stats.simplified << " ticks=" << ticks << '\n';
    };

  // Cross x=0 between the two 64 m meadow cells. Both landings stay on the mesh.
  step("overlap", 3);
  second->setPosition(Tempest::Vec3{4500.f, 160.f, 500.f});
  for(int i = 0; i < 90; ++i)
    CHECK(session.advanceServer(16, {}) == 1);
  step("split", 4);
  CHECK(world.releasePlayer(PlayerId(3)));
  step("leave", 2);
  CHECK(world.assignPlayer(PlayerId(3), *second));
  for(auto* npc : {west, east}) {
    npc->setSensesRange(500);
    npc->setPerceptionEnable(PERC_ASSESSDAMAGE, callback.ptr);
    }
  for(auto* player : {first, second}) {
    const auto pos = player->position();
    const auto floor = world.physic()->floorRay(pos + Tempest::Vec3{0.f, 100.f, 0.f}, 200.f);
    CHECK(floor.hasCol && std::abs(pos.y - floor.v.y) < 20.f);
    const auto chest = pos + Tempest::Vec3{0.f, 90.f, 0.f};
    const auto line = Tempest::Vec3{0.f, 0.f, 100.f};
    CHECK(world.physic()->rayNpc(chest - line, chest + line, nullptr).npcHit == player);
    world.sendPassivePerc(*player, *player, PERC_ASSESSDAMAGE);
    }
  step("rejoin", 4);
  CHECK(west->target() == first && !west->hasPerc(PERC_ASSESSDAMAGE));
  CHECK(east->target() == second && !east->hasPerc(PERC_ASSESSDAMAGE));
  }

void checkHeroQuery(GameSession& session, modkit::EntityId expected) {
  modkit::RealWorldAdapter adapter(*session.world());
  auto& host = session.modHost();
  host.stateStore().erase("empty_game", "observed_hero");
  host.emitEvent(adapter, {"empty_game:query_hero", {}});
  CHECK(host.stateStore().get("empty_game", "observed_hero") == modkit::ItemPropValue(int64_t(expected.raw)));
  }

void testParty(Gothic& gothic) {
  GameSession session("meadow.zen", gothic.createStandaloneRules(), GameSession::Mode::Server);
  auto& world = *session.world();
  auto& host = session.modHost();
  modkit::RealWorldAdapter adapter(world);
  const auto symbol = session.rules()->findSymbolIndex("PC_HERO");
  const auto herb = session.rules()->findSymbolIndex("empty_game:meadow_herb");
  auto spawn = [&](float x, float z) {
    auto* npc = world.addNpc(symbol, Tempest::Vec3{x,160.f,z});
    if(!npc)
      throw std::runtime_error("Missing party actor");
    const auto id = npc->entityId();
    CHECK(adapter.modifyAttr(id,"hp_max",100-adapter.attribute(id,"hp_max")));
    CHECK(adapter.modifyAttr(id,"hp",100-adapter.attribute(id,"hp")));
    return npc;
    };
  auto *a = spawn(-400.f,-400.f), *b = spawn(-100.f,-100.f);
  const auto first = a->entityId(), second = b->entityId();
  CHECK(world.assignPlayer(PlayerId(2),*a) && world.assignPlayer(PlayerId(3),*b));
  CHECK(a->addItem(herb,3) && b->addItem(herb,7));
  const auto one = session.bindInput(PlayerId(2),11,7);
  auto two = session.bindInput(PlayerId(3),22,7);
  CHECK(one && two);
  auto minutes = [&] { return session.time().toInt()/60000; };
  auto hp = [&](Npc* npc) { return adapter.attribute(npc->entityId(),"hp"); };
  auto record = [&](const char* stage) {
    std::cout << "[party] " << stage << ' ' << a->position().x << ' ' << a->position().z
              << ' ' << b->position().x << ' ' << b->position().z << ' ' << a->experience()
              << ' ' << b->experience() << ' ' << hp(a) << ' ' << hp(b) << ' ' << minutes()
              << ' ' << adapter.attribute(first,"hp_max") << ' ' << adapter.attribute(second,"hp_max") << std::endl;
    };
  auto send = [&](uint32_t route, const modkit::ModEvent& request, std::string_view expected={},
                  int64_t vote=0, size_t count=0, modkit::EntityId object={}) {
    std::vector<uint32_t> recipients;
    CHECK(session.dispatchModEvent(route,object,request,[&](uint32_t dst,const modkit::ModEvent& reply) {
      CHECK(reply.name==expected && reply.payload.at("value")==modkit::ItemPropValue(vote));
      CHECK(count==4 || dst==one || dst==two);
      CHECK(std::find(recipients.begin(),recipients.end(),dst)==recipients.end());
      recipients.push_back(dst);
      }));
    CHECK(recipients.size()==count);
    };
  const modkit::ModEvent join{"empty_game:party_join",{}}, sleep{"empty_game:propose_sleep",{}};
  auto answer = [](int64_t id, bool accept) {
    return modkit::ModEvent{"empty_game:answer_sleep",{{"id",id},{"accept",accept}}};
    };
  auto hit = [](Npc* attacker, Npc* victim, int amount) {
    Damage damage{};
    damage[DamageType::POINT] = amount;
    return victim->applyFarCombatHit(*attacker,damage,COLL_DOEVERYTHING,-1,false,true,0);
    };
  auto advance = [&](int steps) {
    for(int i=0;i<steps;++i)
      CHECK(session.advanceServer(16,{})==1);
    };
  advance(90);
  session.setTime(gtime(21,0));
  CHECK(b->position().x<0.f);
  const auto soloTime = minutes();
  send(one,sleep);
  CHECK(minutes()==soloTime);
  send(one,join);
  send(one,sleep);
  send(two,join);
  record("join");
  CHECK(!hit(a,b,25));
  CHECK(hp(b)==100);
  auto victory = [&](Npc* target) {
    CHECK(hit(a,target,1000));
    advance(30);
    CHECK(target->isDead());
    };
  victory(spawn(-600.f,600.f));
  CHECK(a->experience()==70 && b->experience()==60);
  record("near");

  PlayerCommand run;
  run.forward = 1.f;
  run.run = true;
  auto distance = [](auto delta) { return std::hypot(delta.x,delta.z); };
  auto separation = [&] { return distance(a->position()-b->position()); };
  auto walk = [&](bool outward) {
    for(int i=0;i<1800 && (outward ? separation()<12200.f : separation()>200.f);++i) {
      const auto direction = outward ? a->position()-b->position() : b->position()-a->position();
      a->setDirection(direction);
      b->setDirection(direction * -1.f);
      CHECK(session.submitInput(one,session.nextInputStep(),run));
      CHECK(session.submitInput(two,session.nextInputStep(),run));
      if(i%20==0)
        record(outward ? "outbound" : "return");
      advance(1);
      }
    advance(30);
    };
  walk(true);
  CHECK(separation()>12000.f && b->position().x>0.f);
  victory(spawn(-4200.f,-3800.f));
  CHECK(a->experience()==200 && b->experience()==60);
  record("apart");
  const auto posA = a->position(), posB = b->position();
  const auto time = session.time();
  gothic.pushPause();
  CHECK(gothic.isPaused());
  b->setDirection(a->position()-posB);
  for(int i=0;i<90;++i) {
    CHECK(session.submitInput(two,session.nextInputStep(),run));
    if(i%5==0)
      record("moving");
    advance(1);
    }
  gothic.popPause();
  CHECK(session.time().toInt()>time.toInt());
  CHECK(distance(a->position()-posA)<5.f && distance(b->position()-posB)>100.f);
  record("menu");

  auto* enemy = spawn(4000.f,3000.f);
  hit(enemy,b,10);
  const auto beforeFight = session.time();
  send(one,sleep);
  CHECK(hp(b)==90 && session.time()==beforeFight);
  record("combat");
  advance(320);
  const auto beforeSleep = minutes();
  send(one,sleep,"empty_game:sleep_vote",1,2);
  send(two,answer(1,false),"empty_game:sleep_cancelled",1,2);
  record("refused");
  send(one,sleep,"empty_game:sleep_vote",2,2);
  CHECK(session.disconnectInput(two));
  send(one,answer(2,true),"empty_game:sleep_cancelled",2,1);
  two = session.reconnectInput(PlayerId(3),22,7);
  CHECK(two && world.player(PlayerId(3))==b);
  send(two,join);
  record("disconnected");
  send(one,sleep,"empty_game:sleep_vote",3,2);
  send(two,answer(2,true));
  CHECK(minutes()==beforeSleep);
  send(two,answer(3,true),"empty_game:slept",3,2);
  send(two,answer(3,true));
  CHECK(minutes()==beforeSleep+480);
  record("sleep");
  walk(false);
  CHECK(separation()<250.f && b->position().x<0.f);
  CHECK(a->entityId()==first && b->entityId()==second);
  CHECK(a->itemCount(herb)==3 && b->itemCount(herb)==7);
  CHECK(a->experience()==200 && b->experience()==60);
  record("together");
  send(two,sleep,"empty_game:sleep_vote",4,2);
  send(one,{"empty_game:party_leave",{}},"empty_game:sleep_cancelled",4,2);
  send(two,sleep);
  hit(a,b,5);
  CHECK(hp(b)==85);
  send(one,join);

  // Changing the binding before the next tick must not strand the old vote.
  advance(320);
  send(one,sleep,"empty_game:sleep_vote",5,2);
  CHECK(session.disconnectInput(two));
  two = session.reconnectInput(PlayerId(3),22,8);
  send(two,join);
  send(one,sleep);
  CHECK(session.disconnectInput(two));
  two = session.reconnectInput(PlayerId(3),22,7);
  send(two,join);
  send(one,sleep,"empty_game:sleep_vote",6,2);
  const auto pending = session.time();
  hit(enemy,b,5);
  send(two,answer(6,true));
  CHECK(session.time()==pending);
  advance(320);
  auto* third = spawn(500.f,500.f);
  auto* fourth = spawn(600.f,600.f);
  CHECK(world.assignPlayer(PlayerId(4),*third) && world.assignPlayer(PlayerId(5),*fourth));
  const auto three = session.bindInput(PlayerId(4),33,7), four = session.bindInput(PlayerId(5),44,7);
  send(three,join);
  send(four,join);
  send(one,sleep,"empty_game:sleep_vote",7,4);
  send(two,answer(7,true));
  send(three,answer(7,true));
  send(four,answer(7,false),"empty_game:sleep_cancelled",7,4);
  send(three,{"empty_game:party_leave",{}});
  send(four,{"empty_game:party_leave",{}});
  CHECK(session.disconnectInput(three) && session.disconnectInput(four));
  hit(enemy,b,100);
  CHECK(hp(b)==2 && !b->isDown());
  record("wounded");
  send(one,{"empty_game:assist",{}},{},0,0,second);
  CHECK(hp(b)==50 && !b->isDown());
  record("help");
  CHECK(adapter.modifyAttr(second,"hp",5-hp(b)));
  CHECK(b->applyFarCombatHit(*enemy,{},COLL_DOEVERYTHING,-1,false,false,0));
  CHECK(hp(b)==2 && !b->isDown());
  send(one,{"empty_game:assist",{}},{},0,0,second);
  CHECK(hp(b)==50 && !b->isDown());
  hit(enemy,b,100);
  hit(enemy,a,hp(a)-2); // Both reach the wound threshold. Neither can help.
  CHECK(hp(a)==0 && hp(b)==0);
  CHECK(host.stateStore().get("empty_game","party_defeated")==modkit::ItemPropValue(true));
  record("defeat");
  }

void testServerInputs(Gothic& gothic) {
  GameSession session("meadow.zen", gothic.createStandaloneRules(), GameSession::Mode::Server);
  auto* world = session.world();
  const auto symbol = session.rules()->findSymbolIndex("PC_HERO");
  auto* first = world->addNpc(symbol, Tempest::Vec3{-1000.f, 160.f, 0.f});
  auto* second = world->addNpc(symbol, Tempest::Vec3{1000.f, 160.f, 0.f});
  CHECK(first && second);
  if(!first || !second)
    return;
  const auto p1 = PlayerId(2), p2 = PlayerId(3);
  checkHeroQuery(session, {});
  CHECK(world->assignPlayer(p1, *first));
  CHECK(first->entityId().valid());
  checkHeroQuery(session, first->entityId());
  CHECK(world->assignPlayer(p2, *second));
  checkHeroQuery(session, {});
  const auto one = session.bindInput(p1, 11, 7);
  CHECK(!session.bindInput(p2, 11, 7));
  const auto two = session.bindInput(p2, 22, 7);
  CHECK(one && two && one != two);
  CHECK(!session.bindInput(p1));
  std::vector<uint32_t> delivered;
  const auto notify = [&](uint32_t route, const modkit::ModEvent& event) {
    CHECK(event.name == "empty_game:notice");
    CHECK(std::get<std::string>(event.payload.at("value")) == "ready");
    delivered.push_back(route);
    };
  // The host chooses the object. Spoofed player, actor and party fields are just data.
  const modkit::ModEvent visit{"empty_game:visit", {{"player",int64_t(22)}, {"party",int64_t(9)},
                                                   {"actor",int64_t(second->entityId().raw)}}};
  const auto object = first->entityId();
  CHECK(!session.dispatchModEvent(0, object, visit, notify));
  CHECK(!session.dispatchModEvent(one, modkit::EntityId{999999}, visit, notify));
  CHECK(session.dispatchModEvent(one, object, visit, notify));
  CHECK(session.dispatchModEvent(two, object, visit, notify));
  CHECK(delivered.size()==1 && delivered.front()==two);
  auto& state = session.modHost().stateStore();
  modkit::ModStateStore restored;
  std::string err;
  CHECK(restored.deserializeModJson("empty_game",state.serializeModJson("empty_game"),err));
  auto flag = [&](const std::string& scope) { return restored.getScoped("empty_game",scope,"flag"); };
  CHECK(flag("world")==modkit::ItemPropValue(true));
  CHECK(flag("party:7")==modkit::ItemPropValue(true) && !flag("party:9"));
  CHECK(flag("player:11")==modkit::ItemPropValue(true));
  CHECK(flag("player:22")==modkit::ItemPropValue(false));
  CHECK(flag("object:"+std::to_string(object.raw))==modkit::ItemPropValue(true));
  CHECK(!flag("object:"+std::to_string(second->entityId().raw)));
  CHECK(!restored.getScoped("empty_game","player:11","rollback"));
  CHECK(restored.get("empty_game","nested")==modkit::ItemPropValue(true));
  CHECK(restored.get("empty_game","shared_seen")==modkit::ItemPropValue(true));
  CHECK(!restored.deserializeModJson("empty_game",R"({"scopes":{"player:0":{"flag":true}}})",err));
  CHECK(flag("player:22")==modkit::ItemPropValue(false));
  first->setDirection(90.f);
  second->setDirection(90.f);
  PlayerCommand right, left, move;
  right.turn = 5.f;
  left.turn = -3.f;
  move.forward = 1.f;
  move.run = true;
  CHECK(!session.submitInput(0, 1, right));
  CHECK(!session.submitInput(one, 2, right));
  CHECK(!session.submitInput(one, 1, PlayerCommand{.forward = 2.f}));
  CHECK(session.submitInput(two, 1, left));
  CHECK(session.submitInput(one, 1, right));
  CHECK(!session.submitInput(one, 1, left));
  CHECK(first->rotation() == 90.f && second->rotation() == 90.f);
  CHECK(session.advanceServer(16, {}) == 1);
  CHECK(first->rotation() == 85.f && second->rotation() == 93.f);
  CHECK(!session.submitInput(one, 1, right));

  // Only the first source moves. A gap must release movement and never replay a turn.
  const auto distance = [](const Npc& npc, Tempest::Vec3 from) {
    const auto delta = npc.position() - from;
    return std::hypot(delta.x, delta.z);
    };
  const auto a = first->position(), b = second->position();
  for(unsigned step = 2; step <= 91; ++step) {
    CHECK(session.submitInput(one, step, move));
    CHECK(session.advanceServer(16, {}) == 1);
    }
  CHECK(distance(*first, a) > 100.f && distance(*second, b) < 5.f);
  CHECK(first->rotation() == 85.f && second->rotation() == 93.f);
  CHECK(session.submitInput(two, 92, left));
  CHECK(session.disconnectInput(two));
  CHECK(!session.dispatchModEvent(two, object, visit, notify));
  CHECK(session.dispatchModEvent(one, {}, {"empty_game:invalid",{}}, notify));
  CHECK(state.get("empty_game","rejected")==modkit::ItemPropValue(true));
  CHECK(delivered.size()==1);
  checkHeroQuery(session, first->entityId());
  CHECK(!second->isPlayer() && !world->player(p2) && world->player(p1) == first);
  CHECK(!session.submitInput(two, 92, right));
  for(int i = 0; i < 30; ++i)
    session.advanceServer(16, {});
  const auto stopped = first->position();
  for(int i = 0; i < 30; ++i)
    session.advanceServer(16, {});
  CHECK(distance(*first, stopped) < 5.f);

  for(int i = 0; i < 30; ++i) {
    CHECK(session.submitInput(one, session.nextInputStep(), move));
    session.advanceServer(16, {});
    }
  CHECK(distance(*first, stopped) > 20.f);
  const auto released = first->position();
  const auto count = world->npcCount();
  CHECK(!session.reconnectInput(p2,11,7));
  CHECK(!world->player(p2) && world->player(p1)==first);
  CHECK(session.disconnectInput(one));
  CHECK(!first->isPlayer() && !second->isPlayer());
  CHECK(!session.reconnectInput(p1,99,7));
  CHECK(world->assignPlayer(p2,*second));
  CHECK(!session.bindInput(p2,11,8) && !session.bindInput(p2));
  CHECK(world->releasePlayer(p2));
  // Reverse the join order and swap slots. Each participant keeps their original body.
  const auto returning = session.reconnectInput(p1,22,7);
  CHECK(returning && returning!=two && world->player(p1)==second);
  CHECK(!session.reconnectInput(p1,11,8));
  const auto replacement = session.reconnectInput(p2,11,8);
  CHECK(world->player(p2)==first && world->player(p1)==second && world->npcCount()==count);
  CHECK(!session.reconnectInput(PlayerId(4),11,8));
  CHECK(session.disconnectInput(returning));
  CHECK(session.dispatchModEvent(replacement, {}, {"empty_game:rejoin",{}}, notify));
  CHECK(state.get("empty_game","rejoined")==modkit::ItemPropValue(true));
  CHECK(replacement && replacement != one && replacement != two);
  CHECK(!session.dispatchModEvent(two, object, visit, notify));
  CHECK(!session.submitInput(one, session.nextInputStep(), right));
  for(int i = 0; i < 30; ++i)
    session.advanceServer(16, {});
  CHECK(distance(*first, released) < 5.f);
  CHECK(world->releasePlayer(p2));
  CHECK(!session.dispatchModEvent(replacement, object, visit, notify));
  checkHeroQuery(session, {});
  auto detached = session.clearWorld();
  CHECK(detached && !session.disconnectInput(replacement));
  CHECK(!session.reconnectInput(p1,11,8));
  }

void testCoopRestart(Gothic& gothic, std::string_view mode, const fs::path& path) {
  const auto server = GameSession::Mode::Server;
  const auto left = PlayerId(2), right = PlayerId(3);
  SessionBranch branch;
  std::string message, savedBranch;
  modkit::EntityId saved11{}, saved22{};
  auto send = [&](std::string&& json) { message = std::move(json); };
  gothic.saveExtFn = [&](Serialize& out) { branch.writeSaveEntry(out); };
  gothic.sessionStartFn = [&](Serialize* in) { branch.onSessionStart(in); };
  auto notify = [](uint32_t, const modkit::ModEvent&) {};
  auto inspect = [&](GameSession& session, Npc& first, Npc& second, std::string_view parent) {
    const auto id11 = first.entityId(), id22 = second.entityId();
    CHECK(id11.valid() && id22.valid() && id11 != id22);
    CHECK(session.world()->npcCount()==2);
    const auto herb = session.rules()->findSymbolIndex("empty_game:meadow_herb");
    CHECK(first.itemCount(herb)==3 && second.itemCount(herb)==7);
    const auto& state = session.modHost().stateStore();
    auto flag = [&](const std::string& scope) { return state.getScoped("empty_game",scope,"flag"); };
    auto active = [&](const std::string& scope) { return flag(scope)==modkit::ItemPropValue(true); };
    const auto object = "object:"+std::to_string(id11.raw);
    CHECK(active("world") && active("party:7") && active(object));
    CHECK(active("player:11") && flag("player:22")==modkit::ItemPropValue(false));
    CHECK(!flag("object:"+std::to_string(id22.raw)));
    const auto* quest = state.questState("empty_game:arrival");
    CHECK(quest && quest->entries.size()==1 && quest->entries.front()=="Both travelers arrived.");
    const auto* journal = session.rules()->rulesQuestLog()->findQuest("Arrival");
    CHECK(journal && quest && journal->entry==quest->entries);
    CHECK(state.facts().size()==1 && state.hasFact("empty_game:arrival") &&
          state.facts().front().text=="Both travelers arrived.");
    CHECK(!branch.branch().empty() && branch.seq()==17);
    std::cout << "M12 " << (parent.empty() ? "save" : "load")
              << " id11=" << id11.raw << " id22=" << id22.raw << " count=" << session.world()->npcCount()
              << " herbs11=" << first.itemCount(herb) << " herbs22=" << second.itemCount(herb)
              << " flag11=" << active("player:11") << " flag22=" << active("player:22")
              << " party=" << (active("party:7") ? 7 : 0) << " world=" << active("world") << " object=" << active(object)
              << " quests=" << state.quests().size() << " facts=" << state.facts().size()
              << " branch=" << branch.branch() << " parent=" << (parent.empty() ? "-" : parent) << " seq=" << branch.seq() << '\n';
    };

  std::vector<uint8_t> bytes;
  if(mode=="--load-coop") {
    std::ifstream file(path,std::ios::binary);
    file.exceptions(std::ios::badbit | std::ios::failbit);
    bytes.assign(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
    }
  else {
    GameSession session("meadow.zen",gothic.createStandaloneRules(),server);
    CHECK(branch.takePending(send,{}));
    savedBranch = branch.branch();
    branch.onMemory(savedBranch,17);
    auto& world = *session.world();
    const auto hero = session.rules()->findSymbolIndex("PC_HERO");
    const auto herb = session.rules()->findSymbolIndex("empty_game:meadow_herb");
    auto* first = world.addNpc(hero,Tempest::Vec3{-1000.f,160.f,0.f});
    auto* second = world.addNpc(hero,Tempest::Vec3{1000.f,160.f,0.f});
    if(!first || !second || herb==size_t(-1))
      throw std::runtime_error("Missing co-op fixture");
    CHECK(world.assignPlayer(left,*first) && world.assignPlayer(right,*second));
    const auto one = session.bindInput(left,11,7), two = session.bindInput(right,22,7);
    saved11 = first->entityId();
    saved22 = second->entityId();
    CHECK(first->addItem(herb,3) && second->addItem(herb,7));
    CHECK(session.dispatchModEvent(one,saved11,{"empty_game:visit",{}},notify));
    CHECK(session.dispatchModEvent(two,saved11,{"empty_game:visit",{}},notify));
    auto& state = session.modHost().stateStore();
    auto& quest = state.startQuest("empty_game:arrival","Arrival",modkit::QuestSection::Mission,"empty_game",session.tickCount());
    CHECK(state.addQuestEntry(quest.id,"Both travelers arrived.",session.tickCount()));
    session.rules()->syncModQuest(quest,{});
    modkit::ModFact fact;
    fact.factId = quest.id;
    fact.mod = "empty_game";
    fact.text = "Both travelers arrived.";
    state.recordFact(std::move(fact));
    {
      Tempest::MemWriter writer(bytes);
      Serialize out(writer);
      Tempest::Pixmap thumb;
      session.save(out,"Co-op",thumb);
    }
    inspect(session,*first,*second,{});
    branch.onMemory(savedBranch,23); // Loading must fork at the saved sequence, not the live one.
    if(mode=="--save-coop") {
      if(fs::exists(path))
        throw std::runtime_error("Co-op save output already exists");
      std::ofstream file(path,std::ios::binary);
      file.exceptions(std::ios::badbit | std::ios::failbit);
      file.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
      file.close();
      }
    }
  if(mode!="--save-coop") {
    Tempest::MemReader reader(bytes);
    Serialize in(reader);
    GameSession session(in,gothic.createStandaloneRules(),server);
    CHECK(!branch.takePending(send,{}));
    rapidjson::Document json;
    json.Parse(message.c_str());
    const auto parent = JsonRead::str(json,"parent");
    CHECK(JsonRead::str(json,"reason")=="load" && JsonRead::integer(json,"parent_seq",0)==17);
    CHECK(!parent.empty() && parent!=branch.branch() && JsonRead::str(json,"branch")==branch.branch());
    auto& world = *session.world();
    CHECK(!world.player(left) && !world.player(right) && world.npcCount()==2);
    const auto two = session.reconnectInput(left,22);
    const auto one = session.reconnectInput(right,11);
    CHECK(one && two && one!=two && !session.reconnectInput(PlayerId(4),11));
    auto* first = world.player(right);
    auto* second = world.player(left);
    if(!first || !second)
      throw std::runtime_error("Missing co-op body after reconnect");
    if(mode.empty())
      CHECK(parent==savedBranch && first->entityId()==saved11 && second->entityId()==saved22);
    for(auto route : {two,one})
      CHECK(session.dispatchModEvent(route,first->entityId(),{"empty_game:resumed",{}},notify));
    const auto& state = session.modHost().stateStore();
    CHECK(state.get("empty_game","resumed11")==modkit::ItemPropValue(true));
    CHECK(state.get("empty_game","resumed22")==modkit::ItemPropValue(true));
    CHECK(session.disconnectInput(two));
    CHECK(!second->isPlayer() && !session.dispatchModEvent(two,first->entityId(),{"empty_game:resumed",{}},notify));
    const auto back = session.reconnectInput(left,22);
    CHECK(back && back!=two && world.player(left)==second);
    inspect(session,*first,*second,parent);
    }
  gothic.saveExtFn = {};
  gothic.sessionStartFn = {};
  }

std::string speechUrl(const fs::path& dir) {
  std::ifstream input(dir/"port",std::ios::binary);
  const std::string port(std::istreambuf_iterator<char>(input),{});
  if(port.empty() || port.find_first_not_of("0123456789")!=std::string::npos)
    throw std::runtime_error("Invalid speech port");
  return "ws://127.0.0.1:"+port;
  }

// Loopback only. The fixture supplies client PCM, the expected subtitles and
// WAVs. The peer delays turn three and closes the link during turn four.
void testHostSpeech(Gothic& gothic, const fs::path& dir) {
  auto read = [&](const char* file) {
    std::ifstream input(dir/file, std::ios::binary);
    input.exceptions(std::ios::badbit | std::ios::failbit);
    return std::string(std::istreambuf_iterator<char>(input),{});
    };
  const auto question=read("question.txt"), spoken=read("voice.pcm");
  const auto open=read("public.txt"), secret=read("private.txt");
  const auto openWav=read("public.wav"), secretWav=read("private.wav");
  if(open==secret || openWav==secretWav)
    throw std::runtime_error("Invalid speech fixture");
  GameSession game("meadow.zen",gothic.createStandaloneRules(),GameSession::Mode::Server);
  auto& world=*game.world();
  const auto hero=game.rules()->findSymbolIndex("PC_HERO");
  auto bind=[&](uint32_t slot,uint32_t participant,float x) {
    auto* player=world.addNpc(hero,Tempest::Vec3{x,160.f,0.f});
    if(!player || !world.assignPlayer(PlayerId(slot),*player))
      throw std::runtime_error("Missing speech participant");
    return game.bindInput(PlayerId(slot),participant);
    };
  auto a=bind(2,11,-150.f);
  const auto b=bind(3,22,150.f);
  auto* actor=world.addNpc(hero,Tempest::Vec3{0.f,160.f,0.f});
  if(!actor || !a || !b)
    throw std::runtime_error("Missing speech actors");
  const auto npc=actor->entityId();
  SessionSpeech speech(game,speechUrl(dir));
  using Audience=GameSession::ReplyAudience;
  using Clock=std::chrono::steady_clock;
  const auto start=Clock::now();
  auto now=[&] { return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count()); };
  auto listeners=[&](modkit::EntityId id) {
    CHECK(id==npc);
    return std::vector<uint32_t>{a,b};
    };
  unsigned openA=0, openB=0, privateB=0, stale=0, offline=0;
  auto deliver=[&](uint32_t source,std::string_view text,std::span<const uint8_t> wav) {
    const std::string_view bytes(reinterpret_cast<const char*>(wav.data()),wav.size());
    if(text==open && bytes==openWav && (source==a || source==b))
      ++(source==a ? openA : openB);
    else if(text==secret && bytes==secretWav && source==b)
      ++privateB;
    else
      ++stale;
    std::cout << "M10 deliver player=" << (source==a ? 11 : 22) << " text=" << (text==open ? "public" : "private")
              << " bytes=" << wav.size() << '\n';
    };
  auto wait=[&](auto done) {
    const auto deadline=now()+10000;
    while(!done()) {
      if(now()>=deadline)
        throw std::runtime_error("Speech fixture timed out");
      game.advanceServer(16,{});
      speech.pump(now(),listeners,deliver);
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
      }
    };
  wait([&]{ return speech.connected(); });
  auto ask=[&](uint32_t source,uint64_t seq,std::string_view text) {
    return speech.submit(source,seq,npc,"INNKEEPER","Innkeeper",Audience::Audible,listeners(npc),text,{},now());
    };
  CHECK(ask(a,1,question));
  CHECK(!ask(a,1,question));
  const std::span pcm(reinterpret_cast<const uint8_t*>(spoken.data()),spoken.size());
  CHECK(speech.submit(b,1,npc,"INNKEEPER","Innkeeper",Audience::Private,{}, {},pcm,now()));
  CHECK(speech.pending()==2);
  std::cout << "M10 begin text=11 voice=22 npc=" << npc.raw << '\n';
  wait([&]{ return speech.pending()==0; });
  CHECK(openA==1 && openB==1 && privateB==1);
  CHECK(ask(a,2,"Delayed"));
  CHECK(game.disconnectInput(a));
  a=game.reconnectInput(PlayerId(2),11);
  CHECK(a);
  CHECK(ask(b,2,"Disconnect"));
  const auto before=game.tickCount();
  wait([&]{ return !speech.connected() && speech.pending()==0; });
  CHECK(!game.npcTurnPending(b,2));
  if(ask(a,1,question))
    ++offline;
  for(unsigned i=0;i<10;++i)
    game.advanceServer(16,{});
  const auto ticks=(game.tickCount()-before)/16;
  CHECK(ticks>=10 && !offline && !stale && openA==1 && openB==1 && privateB==1);
  std::cout << "M10 end public=" << openA+openB << " private=" << privateB
            << " stale=" << stale << " offline=" << offline << " ticks=" << ticks << '\n';
  }

// Save after helping. Continue on the live timeline, then load the earlier
// inventory, participants and package facts into a fresh host connection.
void testHostMemory(Gothic& gothic, const fs::path& dir) {
  const auto server=GameSession::Mode::Server;
  const auto left=PlayerId(2), right=PlayerId(3);
  std::vector<uint8_t> bytes;
  modkit::EntityId id11{}, id22{}, merchant{};
  auto exercise=[&](GameSession& game, bool restored) {
    auto& world=*game.world();
    const auto herb=game.rules()->findSymbolIndex("empty_game:meadow_herb");
    const auto ring=game.rules()->findSymbolIndex("empty_game:ring");
    const auto cup=game.rules()->findSymbolIndex("empty_game:cup");
    if(herb==size_t(-1) || ring==size_t(-1) || cup==size_t(-1))
      throw std::runtime_error("Missing merchant items");
    uint32_t a=0, b=0;
    if(!restored) {
      const auto hero=game.rules()->findSymbolIndex("PC_HERO");
      auto spawn=[&](float x) { return world.addNpc(hero,Tempest::Vec3{x,160.f,500.f}); };
      auto* first=spawn(-4500.f);
      auto* second=spawn(-4100.f);
      auto* trader=spawn(-4300.f);
      auto* guard=spawn(-3900.f);
      if(!first || !second || !trader || !guard || !world.assignPlayer(left,*first) || !world.assignPlayer(right,*second))
        throw std::runtime_error("Missing memory actors");
      id11=first->entityId();
      id22=second->entityId();
      merchant=trader->entityId();
      a=game.bindInput(left,11);
      b=game.bindInput(right,22);
      CHECK(game.dispatchModEvent(a,guard->entityId(),{"empty_game:guard",{}},
                                  [](uint32_t,const modkit::ModEvent&){}));
      CHECK(first->addItem(herb,1) && trader->addItem(ring,1) && trader->addItem(cup,1));
      }
    auto* first=world.activeActor(id11);
    auto* second=world.activeActor(id22);
    auto* trader=world.activeActor(merchant);
    if(!first || !second || !trader)
      throw std::runtime_error("Lost memory actor");
    auto reconnect=[&] {
      b=game.reconnectInput(left,22);
      a=game.reconnectInput(right,11);
      CHECK(a && b && world.player(left)==second && world.player(right)==first);
      };
    SessionSpeech speech(game,speechUrl(dir));
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    auto now=[&] { return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count()); };
    uint64_t seq=0;
    auto stage=[&](std::string_view name, size_t stolen) {
      const auto facts=game.modHost().stateStore().facts().size();
      CHECK(facts==2+stolen && first->itemCount(herb)==0 && trader->itemCount(herb)==1);
      CHECK(second->itemCount(ring)==size_t(stolen>=1) && trader->itemCount(ring)==size_t(stolen<1));
      CHECK(second->itemCount(cup)==size_t(stolen>=2) && trader->itemCount(cup)==size_t(stolen<2));
      std::cout << "M10B stage=" << name << " actor11=" << first->entityId().raw << " actor22=" << second->entityId().raw
                << " merchant=" << trader->entityId().raw << " facts=" << facts << " herb=" << trader->itemCount(herb)
                << " ring=" << second->itemCount(ring) << " cup=" << second->itemCount(cup) << '\n';
      ++seq;
      for(auto route:{a,b}) {
        unsigned replies=0;
        auto deliver=[&](uint32_t dst, std::string_view text, std::span<const uint8_t> wav) {
          CHECK(dst==route && !text.empty() && wav.empty());
          ++replies;
          };
        const auto deadline=now()+10000;
        auto pump=[&] {
          if(now()>=deadline)
            throw std::runtime_error("Memory fixture timed out");
          game.advanceServer(16,{});
          speech.pump(now(),{},deliver);
          std::this_thread::sleep_for(std::chrono::milliseconds(4));
          };
        while(!speech.connected())
          pump();
        if(!speech.submit(route,seq,merchant,"MERCHANT","Merchant",GameSession::ReplyAudience::Private,{},name,{},now()))
          throw std::runtime_error("Memory question rejected");
        while(speech.pending())
          pump();
        CHECK(replies==1);
        }
      };
    if(restored) {
      reconnect();
      stage("rollback",0);
      return;
      }
    auto act=[&](uint32_t source, const char* event) {
      CHECK(game.dispatchModEvent(source,merchant,{event,{}},[](uint32_t,const modkit::ModEvent&){}));
      };
    act(a,"empty_game:help");
    stage("help",0);
    {
      Tempest::MemWriter writer(bytes);
      Serialize out(writer);
      Tempest::Pixmap thumb;
      game.save(out,"Before theft",thumb);
    }
    act(b,"empty_game:theft");
    stage("theft",1);
    act(b,"empty_game:rumor");
    stage("rumor",2);
    CHECK(game.disconnectInput(a) && game.disconnectInput(b));
    reconnect();
    stage("reconnect",2);
    // Cross the same 64 m meadow cell boundary as testServerRegions.
    CHECK(first->position().x<0 && second->position().x<0);
    first->setPosition(Tempest::Vec3{4100.f,160.f,500.f});
    second->setPosition(Tempest::Vec3{4500.f,160.f,500.f});
    trader->setPosition(Tempest::Vec3{4300.f,160.f,500.f});
    for(int i=0;i<90;++i)
      CHECK(game.advanceServer(16,{})==1);
    CHECK(first->position().x>0 && second->position().x>0 && trader->position().x>0);
    stage("transition",2);
    };
  {
    GameSession game("meadow.zen",gothic.createStandaloneRules(),server);
    exercise(game,false);
  }
  Tempest::MemReader reader(bytes);
  Serialize in(reader);
  GameSession loaded(in,gothic.createStandaloneRules(),server);
  exercise(loaded,true);
  }

void testStandaloneSessionAndSave(const fs::path& repoRoot, const fs::path& tmpGameDir, bool solar,
                                  std::string_view mode = {}, const fs::path& path = {}) {
  const std::string gameArg = tmpGameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char* argv[] = {
    "gothic-standalone-game-contract",
    "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());
  CHECK(cmd.rootPath().empty()); // InstallDetect::detectG2() was NOT run!

  Resources resources; // headless (no GPU/window needed)
  Gothic gothic;
  gothic.setupGlobalScripts();

  CHECK(gothic.isStandaloneGame());
  CHECK(Resources::isStandaloneMode());
  CHECK(Resources::baseDir().empty());
  CHECK(Resources::contentDir().empty()); // no ~/.local/share/gothic-ai/content leak
  CHECK(Resources::hasWorld("meadow.zen"));

  if(solar)
    return testSolarClock(gothic);

  if(mode=="--memory")
    return testHostMemory(gothic,path);
  if(mode=="--speech")
    return testHostSpeech(gothic,path);
  testCoopRestart(gothic,mode,path);
  if(!mode.empty())
    return;
  testServerSession(gothic);
  testServerInputs(gothic);
  testParty(gothic);
  testServerRegions(gothic);

  // Boot GameSession with ModGameRules — zero Gothic II files!
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->rules() != nullptr);
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  CHECK(session->modHost().hasMods());
  CHECK(session->modHost().activeGameId() == "empty_game");
  checkHeroQuery(*session, session->player()->entityId());

  auto* player = session->player();
  const auto startPos = player->position();
  CHECK(std::isfinite(startPos.x) && std::isfinite(startPos.y) && std::isfinite(startPos.z));

  // Walk forward for 90 ticks (~1.44 s at 16 ms/tick, holding Move each frame as PlayerControl does)
  // so the player lands on the Jolt meadow terrain and walks forward.
  for(int i = 0; i < 90; ++i) {
    player->setAnim(Npc::Anim::Move);
    session->tick(16);
    }
  const auto movedPos = player->position();
  const float horizDist = std::hypot(movedPos.x - startPos.x, movedPos.z - startPos.z);
  CHECK(horizDist > 100.f);
  CHECK(movedPos.y > -100.f && movedPos.y < 100.f); // supported on meadow terrain (y in [-40..40])

  // Save v58+ archive to memory and verify game_id + round-trip reload.
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize fout(writer);
    Tempest::Pixmap emptyThumb;
    session->save(fout, "Standalone Quick Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());

  // Inspect saved mods/manifest.json directly for game_id.
  {
    Tempest::MemReader reader(saveBytes);
    Serialize fin(reader);
    CHECK(fin.setEntry("mods/manifest.json"));
    std::string manifestJson;
    fin.read(manifestJson);
    std::string savedGameId;
    CHECK(modkit::parseSavedGameId(manifestJson, savedGameId));
    CHECK(savedGameId == "empty_game");
  }

  // Reload into a brand-new standalone GameSession and verify state preserved.
  const uint64_t savedTicks = session->tickCount();
  session.reset();
  {
    Tempest::MemReader reader(saveBytes);
    Serialize fin(reader);
    auto reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    CHECK(reloaded->rules() != nullptr);
    CHECK(reloaded->player() != nullptr);
    CHECK(reloaded->tickCount() == savedTicks);
    const auto reloadedPos = reloaded->player()->position();
    CHECK(std::hypot(reloadedPos.x - movedPos.x, reloadedPos.z - movedPos.z) < 5.f);
    CHECK(std::fabs(reloadedPos.y - movedPos.y) < 5.f);
  }
  }

} // namespace

int main(int argc, char** argv) {
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  const bool solar = argc == 3 && std::string_view(argv[1]) == "--write-solar-clock";
  if(solar || (argc == 3 && std::string_view(argv[1]) == "--write-world")) {
    try {
      if(solar && fs::exists(argv[2]))
        throw std::runtime_error("Solar Clock output directory must be new");
      prepareStandalonePackage(repoRoot, fs::path(argv[2]), solar ? "fixtures/solar_clock" : "examples/empty_game");
      std::printf("Prepared standalone game at %s\n", argv[2]);
      return 0;
      }
    catch(const std::exception& e) {
      std::fprintf(stderr, "Error: %s\n", e.what());
      return 1;
      }
    }

  const std::string_view mode = argc>1 ? argv[1] : "";
  if(argc!=1 && !(argc==3 && (mode=="--save-coop" || mode=="--load-coop" || mode=="--speech" || mode=="--memory"))) {
    std::fprintf(stderr, "Expected --save-coop FILE, --load-coop FILE, --speech DIR or --memory DIR\n");
    return 1;
    }
  const fs::path tmpDir = fs::temp_directory_path() / "gothic_phase_r1_empty_game";
  try {
    testTextBoundaries();
    testCommittedText();
    testUtf8Font(repoRoot);
    testManifestAndLoadOrder(repoRoot);
    testStandaloneMenu();
    prepareStandalonePackage(repoRoot, tmpDir, "examples/empty_game");
    std::ofstream(tmpDir / "scripts" / "main.luau", std::ios::app) << R"(
events.on("empty_game:party_defeated", function()
  state.set("party_defeated", true)
end)
events.on("empty_game:query_hero", function()
  assert(query.participant() == nil)
  assert(not pcall(state.get_scoped, "player", "flag"))
  state.set("observed_hero", query.hero_id())
end)
events.on("empty_game:nested", function()
  state.set("nested", query.participant() == nil)
end)
events.on("empty_game:visit", function(payload)
  local c = assert(query.participant())
  assert(c.party == 7 and c.object)
  assert(not pcall(state.get_scoped, "player:22", "flag"))
  if c.player == 11 then
    assert(c.actor == c.object and payload.actor ~= c.actor)
    assert(not pcall(world.transaction, function(tx)
      tx:set_scoped("player", "rollback", true)
      tx:notify(22, "empty_game:notice", "ready")
      tx:notify(99, "empty_game:notice", "forbidden")
    end))
    assert(world.transaction(function(tx)
      tx:set_scoped("world", "flag", true)
      tx:set_scoped("party", "flag", true)
      tx:set_scoped("object", "flag", true)
      tx:set_scoped("player", "flag", true)
      tx:notify(22, "empty_game:notice", "ready")
      tx:emit_event("empty_game:nested", {})
    end))
  else
    assert(state.get_scoped("world", "flag") and state.get_scoped("party", "flag"))
    assert(state.get_scoped("object", "flag") and state.get_scoped("player", "flag") == nil)
    assert(world.transaction(function(tx) tx:set_scoped("player", "flag", false) end))
    state.set("shared_seen", true)
  end
end)
events.on("empty_game:resumed", function()
  local c = assert(query.participant())
  assert(c.party == 7 and state.get_scoped("party", "flag"))
  assert(state.get_scoped("player", "flag") == (c.player == 11))
  assert(state.get_scoped("object", "flag") and state.get_scoped("world", "flag"))
  state.set(if c.player == 11 then "resumed11" else "resumed22", true)
end)
events.on("empty_game:rejoin", function()
  assert(query.participant().player == 11 and query.participant().party == 8)
  assert(state.get_scoped("world", "flag") == true)
  assert(state.get_scoped("player", "flag") == true)
  assert(state.get_scoped("party", "flag") == nil)
  state.set("rejoined", true)
end)
events.on("empty_game:invalid", function()
  assert(not pcall(state.get_scoped, "object", "flag"))
  assert(not pcall(world.transaction, function(tx) tx:notify(22, "empty_game:notice", "offline") end))
  state.set("rejected", true)
end)
)";
    if(mode=="--memory") {
      std::ofstream(tmpDir / "data" / "items.json") << R"({"items":[
        {"id":"empty_game:meadow_herb","name":"Herb","category":"food","stackable":true},
        {"id":"empty_game:ring","name":"Ring","category":"misc","stackable":true},
        {"id":"empty_game:cup","name":"Cup","category":"misc","stackable":true}
      ]})";
      std::ofstream(tmpDir / "scripts" / "main.luau", std::ios::app) << R"(
events.on("empty_game:guard", function()
  state.set("guard", tostring(assert(query.participant().object)))
end)
events.on("empty_game:help", function()
  local c = assert(query.participant())
  assert(world.transaction(function(tx)
    tx:consume_item(c.actor, "empty_game:meadow_herb", 1)
    tx:give_item(c.object, "empty_game:meadow_herb", 1)
    tx:emit_fact("empty_game:market", "market open")
    tx:emit_fact("empty_game:delivery", "helped", {
      scope="npc", subject="PARTICIPANT:" .. tostring(c.player),
      tags={"actor:Ivo","target:" .. c.object,"witness:" .. c.object .. ":Merchant","attitude:positive"}
    })
  end))
end)
local function steal(item, action, witnesses)
  local c = assert(query.participant())
  local tags = {"actor:Jan","target:" .. c.object,"attitude:negative"}
  for _, tag in ipairs(witnesses) do table.insert(tags, tag) end
  assert(world.transaction(function(tx)
    tx:consume_item(c.object, item, 1)
    tx:give_item(c.actor, item, 1)
    tx:emit_fact(item, action, {scope="npc", subject="PARTICIPANT:" .. tostring(c.player), tags=tags})
  end))
end
events.on("empty_game:theft", function() steal("empty_game:ring", "hidden ring", {}) end)
events.on("empty_game:rumor", function()
  local guard = assert(state.get("guard"))
  local merchant = assert(query.participant().object)
  steal("empty_game:cup", "stole cup", {"witness:" .. guard .. ":GUARD","report:" .. guard .. ":" .. merchant})
end)
)";
      }
    testStandaloneSessionAndSave(repoRoot, tmpDir, false, mode, mode.empty() ? fs::path{} : fs::path(argv[2]));
    if(mode.empty()) {
      prepareStandalonePackage(repoRoot, tmpDir, "fixtures/solar_clock");
      testStandaloneSessionAndSave(repoRoot, tmpDir, true);
      }
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  std::error_code ec;
  fs::remove_all(tmpDir, ec);

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-standalone-game-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-standalone-game-contract: ALL PASSED\n");
  return 0;
  }
