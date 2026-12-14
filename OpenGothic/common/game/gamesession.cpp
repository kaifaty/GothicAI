#include "gamesession.h"
#include "utils/ascii.h"
#include "bodycontroller.h"
#include "savegameheader.h"
#include "game/definitions/basescripts.h"
#include "stocklanguage.h"

#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <cstdlib>
#include <filesystem>

#include "utils/string_frm.h"
#include "worldstatestorage.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/chunkresidency.h"
#include "sound/soundfx.h"
#include "serialize.h"
#include "camera.h"
#include "commandline.h"
#include "gothic.h"
#include "modkit/modcontent.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "modkit/rpg_world_startup.h"
#include "modkit/worldadapter.h"
#include "settings.h"
#include "resources.h"
#include "loadprobe.h"

using namespace Tempest;

static bool showStandaloneDocument(const modkit::DocumentOpenSpec& spec, const World* wrld) {
  DocumentMenu::Show doc;
  doc.pages.resize(spec.pages.size());
  for(size_t i = 0; i < spec.pages.size(); ++i) {
    const auto& src = spec.pages[i];
    auto&       dst = doc.pages[i];
    if(!src.texture.empty()) {
      dst.img = src.texture;
      dst.flg = DocumentMenu::Flags(dst.flg | DocumentMenu::F_Backgr);
      }
    if(!src.font.empty()) {
      dst.font = src.font;
      dst.flg  = DocumentMenu::Flags(dst.flg | DocumentMenu::F_Font);
      }
    if(src.margins[0] != 0 || src.margins[1] != 0 || src.margins[2] != 0 || src.margins[3] != 0) {
      dst.margins = Tempest::Margin(src.margins[0], src.margins[2], src.margins[1], src.margins[3]);
      dst.flg     = DocumentMenu::Flags(dst.flg | DocumentMenu::F_Margin);
      }
    for(const auto& line : src.lines) {
      dst.text += line;
      dst.text += "\n";
      }
    }
  if(spec.isMap) {
    if(!spec.level.empty() && wrld != nullptr) {
      std::string lvl = spec.level;
      const size_t bg = lvl.rfind('\\');
      if(bg != std::string::npos)
        lvl = lvl.substr(bg + 1);
      for(char& ch : lvl)
        ch = GothicText::asciiLower(ch);
      doc.showPlayer = (wrld->name() == lvl);
      }
    doc.wbounds = Tempest::Rect(spec.levelCoords[0], spec.levelCoords[1],
                                spec.levelCoords[2] - spec.levelCoords[0],
                                spec.levelCoords[3] - spec.levelCoords[1]);
    }
  Gothic::inst().onShowDocument(doc);
  return true;
  }

static void wireModAdapter(modkit::RealWorldAdapter& adapter, GameScript* vm, const World* wrld = nullptr) {
  if(vm != nullptr) {
    adapter.setSymbolBridge(&vm->scriptBridge());
    adapter.setDocumentHandler([vm](const modkit::DocumentOpenSpec& spec) {
      return vm->openModDocument(spec);
      });
    } else {
    if(wrld != nullptr) {
      if(auto* mr = dynamic_cast<modkit::ModGameRules*>(&const_cast<World*>(wrld)->rules()))
        adapter.setSymbolBridge(mr->symbolBridge());
      }
    adapter.setDocumentHandler([wrld](const modkit::DocumentOpenSpec& spec) {
      return showStandaloneDocument(spec, wrld);
      });
    }
  adapter.setPrintScreenHandler([](std::string_view msg, int32_t posX, int32_t posY,
                                   std::string_view font, int32_t timeSec) {
    auto& f = Resources::font(font.empty() ? std::string_view("FONT_DEFAULT.TGA") : font,
                              Resources::FontType::Normal, 1.0);
    Gothic::inst().onPrintScreen(msg, posX, posY, timeSec, f);
    return true;
    });
  adapter.setChapterHandler([vm, wrld](int32_t chapter, const modkit::ChapterDef* def) {
    if(vm != nullptr)
      vm->setGlobalIntSymbol("KAPITEL", chapter);
    if(def != nullptr) {
      Gothic::inst().showChapterBanner(def->title, def->subtitle, def->image, def->sound, def->durationMs);
      } else {
      const std::string title = "Chapter " + std::to_string(chapter);
      Gothic::inst().showChapterBanner(title, "", "", "", 6000);
      }
    (void)wrld;
    });
  }

static bool useGothicModRules() {
  const char* v = std::getenv("OPENGOTHIC_USE_MOD_RULES");
  return v != nullptr && std::strcmp(v, "1") == 0;
  }

static std::unique_ptr<modkit::ModGameRules> makeGothicModRules() {
  modkit::ModGameRules::Config cfg;
  cfg.gameId          = "base_gothic";
  cfg.playerArchetype = std::string(Gothic::inst().defaultPlayer());
  cfg.rngSeed         = std::mt19937::default_seed;
  return std::make_unique<modkit::ModGameRules>(std::move(cfg));
  }

static void initGothicStoryPrograms(modkit::ModGameRules& mr) {
  const auto* catalog = baseNativeCatalog();
  if(catalog == nullptr)
    return;
  std::string err;
  if(!mr.ensureStoryPrograms().initFromBase(Resources::baseDir(), *catalog, &err))
    Log::e("[modkit] failed to initialize RPG story programs: ", err);
  else
    mr.syncStockRoutineIds();
  }

// rate 14.5 to 1
const uint64_t GameSession::multTime=14500;
const uint64_t GameSession::divTime =1000;

static void saveCamera(Serialize& s, const Camera& camera) {
  auto saved = camera.saveState();
  s.write(saved.range, saved.spin, saved.target);
  s.write(saved.interTarget, saved.rotOffset);
  s.write(saved.origin,saved.angles,saved.veloTrans);
  s.write(saved.userRange);
  }

static void loadCamera(Serialize& s, Camera& camera, const CameraTarget* pl) {
  camera.reset(pl);
  if(s.version()<55)
    return;
  auto saved = camera.saveState();
  s.read(saved.range, saved.spin, saved.target);
  s.read(saved.interTarget, saved.rotOffset);
  s.read(saved.origin,saved.angles,saved.veloTrans);
  s.read(saved.userRange);
  camera.setSaveState(saved);
  }

void GameSession::HeroStorage::save(Npc& npc) {
  storage.clear();
  Tempest::MemWriter wr{storage};
  Serialize          sr{wr};
  sr.setEntry("hero");

  npc.save(sr,0,"/npc/");
  }

void GameSession::HeroStorage::putToWorld(World& owner, std::string_view wayPoint) const {
  if(storage.size()==0)
    return;
  Tempest::MemReader rd{storage};
  Serialize          sr{rd};
  sr.setEntry("hero");

  if(auto pl = owner.player()) {
    pl->load(sr,0,"/npc/");
    auto pos = owner.findPoint(wayPoint);
    if(pos==nullptr) {
       // freemine.zen
       pos = &owner.startPoint();
      }
    pl->attachToPoint(pos);
    } else {
    auto ptr = std::make_unique<Npc>(owner,-1,wayPoint);
    ptr->load(sr,0,"/npc/");
    owner.insertPlayer(std::move(ptr),wayPoint);
    }

  if(auto pl = owner.player()) {
    if(auto pos = pl->currentWayPoint()) {
      pl->setPosition (pos->position() );
      pl->setDirection(pos->direction());
      }
    if(pl->isInAir()) {
      pl->stopAnim("");
      pl->setAnim(Npc::Anim::Idle);
      }
    pl->clearSpeed();
    pl->updateTransform();
    }
  }


GameSession::GameSession(std::string file)
  : GameSession(std::move(file), nullptr) {
  }

GameSession::GameSession(std::string file, std::unique_ptr<GameRules> customRules) {
  if(!Resources::isHeadless())
    sound = std::make_unique<Tempest::SoundDevice>();
  cam.reset(new Camera());

  Gothic::inst().setLoadingProgress(0);
  setupSettings();
  setTime(gtime(8,0));

  if(LoadProbe::enabled())
    LoadProbe::mark("session_begin");
  LoadProbe::Requests::begin();
  auto probeT = LoadProbe::now();
  if(customRules) {
    activeRules = std::move(customRules);
    vm          = nullptr;
    } else if(useGothicModRules()) {
    activeRules = makeGothicModRules();
    vm          = nullptr;
    } else {
    auto script = std::make_unique<GameScript>(*this);
    vm          = script.get();
    activeRules = std::move(script);
    vm->initPerceptions();
    }
  initMods();
  if(vm) {
    vm->refreshPatchedContent(modRegistry);
    } else if(!Gothic::inst().isStandaloneGame()) {
    if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get()))
      initGothicStoryPrograms(*mr);
    }
  if(LoadProbe::enabled())
    LoadProbe::mark("scripts_vm",LoadProbe::msSince(probeT));

  setWorld(std::unique_ptr<World>(new World(*this,*activeRules,std::move(file),true,[&](int v){
    Gothic::inst().setLoadingProgress(int(v*0.55));
    })));

  probeT = LoadProbe::now();
  if(vm)
    vm->initDialogs();
  if(LoadProbe::enabled())
    LoadProbe::mark("dialogs",LoadProbe::msSince(probeT));
  Gothic::inst().setLoadingProgress(70);

  const bool testMode=false;

  std::string_view hero = testMode ? "PC_ROCKEFELLER" : Gothic::inst().defaultPlayer();
  //std::string_view hero = "PC_ROCKEFELLER";
  //std::string_view hero = "PC_HERO";
  //std::string_view hero = "FireGolem";
  //std::string_view hero = "Dragon_Undead";
  //std::string_view hero = "Wolf";
  //std::string_view hero = "Sheep";
  //std::string_view hero = "Giant_Bug";
  //std::string_view hero = "OrcWarrior_Rest";
  //std::string_view hero = "Snapper";
  //std::string_view hero = "Lurker";
  //std::string_view hero = "Scavenger";
  //std::string_view hero = "StoneGolem";
  //std::string_view hero = "Waran";
  //std::string_view hero = "FireWaran";
  //std::string_view hero = "Bloodfly";
  //std::string_view hero = "Gobbo_Skeleton";
  //std::string_view hero = "Swampshark";
  probeT = LoadProbe::now();
  if(!Gothic::inst().isBenchmarkMode())
    wrld->createPlayer(hero);
  wrld->postInit();
  if(LoadProbe::enabled())
    LoadProbe::mark("player_postinit",LoadProbe::msSince(probeT));

  probeT = LoadProbe::now();
  if(!testMode)
    initScripts(true);
  if(LoadProbe::enabled())
    LoadProbe::mark("scripts_startup",LoadProbe::msSince(probeT),
                    "npcs="+std::to_string(wrld->npcCount()));
  probeT = LoadProbe::now();
  wrld->triggerOnStart(true);
  if(const char* district=std::getenv("OPENGOTHIC_SOCIETY_DISTRICT"); district && *district)
    wrld->addResidentDistrict(district,clockRate());
  wrld->startSocietyProjection(clockRate());
  if(LoadProbe::enabled())
    LoadProbe::mark("trigger_start",LoadProbe::msSince(probeT));
  cam->reset(wrld->player());
  wrld->updateLandscape(*cam);
  wrld->updateNpcSimTiers();
  Gothic::inst().setLoadingProgress(96);
  ticks = 1;
  // wrld->setDayTime(8,0);
  if(LoadProbe::enabled()) {
    std::string pages;
    if(auto* chunks=wrld->chunkResidency()) {
      const auto& s=chunks->stats();
      pages="landscape_used_bytes="+std::to_string(s.landscapePageUsedBytes)+
            " landscape_free_bytes="+std::to_string(s.landscapePageFreeBytes)+
            " landscape_retired_bytes="+std::to_string(s.landscapePageRetiredBytes);
      pages+=" "+s.vobProbeFields();
      }
    pages+=(pages.empty() ? "" : " ")+wrld->npcSimTierStats().probeFields();
    pages+=" "+NpcLogicAudit::stats().probeFields();
    wrld->probeMemory("session_end");
    LoadProbe::Requests::end();
    LoadProbe::mark("session_end",-1,pages);
    LoadProbe::loaded();
    if(wrld->chunkResidency()==nullptr)
      LoadProbe::mark("stream_warm");
    }
  if(modRuntime.hasMods() && wrld != nullptr) {
    wrld->syncModBindings();
    modkit::RealWorldAdapter adapter(*wrld);
    wireModAdapter(adapter, vm, wrld.get());
    if(Gothic::inst().isStandaloneGame() &&
       (testMode || dynamic_cast<modkit::ModGameRules*>(activeRules.get()) == nullptr))
      modRuntime.populateWorldSpawns(adapter);
    modRuntime.dispatchWorldLoaded(adapter);
    }
  if(auto& fn = Gothic::inst().sessionStartFn)
    fn(nullptr);
  }

GameSession::GameSession(Serialize &fin)
  : GameSession(fin, nullptr) {
  }

GameSession::GameSession(Serialize &fin, std::unique_ptr<GameRules> customRules) {
  const auto hdr=SaveGameHeader::load(fin,customRules ? nullptr : &baseStockProfile());
  hdr.requireCompatible();
  fin.setGlobalVersion(hdr.version);

  if(!Resources::isHeadless())
    sound = std::make_unique<Tempest::SoundDevice>();
  Gothic::inst().setLoadingProgress(0);
  setupSettings();

  {
  uint16_t wssSize=0;
  fin.read(wssSize);
  visitedWorlds.resize(wssSize);
  for(size_t i=0; i<wssSize; ++i)
    fin.read(visitedWorlds[i].name);
  for(size_t i=0; i<wssSize; ++i)
    visitedWorlds[i].load(fin);
  }

  std::string    wname;
  fin.setEntry("game/session");
  fin.read(ticks,wrldTime,wrldTimePart,wname);

  cam.reset(new Camera());
  const bool useModGothic = !customRules && useGothicModRules();
  if(customRules) {
    activeRules = std::move(customRules);
    vm          = nullptr;
    } else if(useModGothic) {
    activeRules = makeGothicModRules();
    vm          = nullptr;
    } else {
    auto script = std::make_unique<GameScript>(*this);
    vm          = script.get();
    activeRules = std::move(script);
    vm->initDialogs();
    // The world resolves director NPCs by their declared IDs.
    if(!fin.setEntry(OwnSymbols::SaveEntry) || !vm->loadDirectorState(fin))
      throw std::runtime_error("Invalid director state in save");
    }

  if(fin.setEntry("game/modkit-ids")) {
    if(!modIds.load(fin))
      Log::e("Invalid game/modkit-ids entry in save; continuing with monotonic fallback");
    }

  initMods();
  if(vm) {
    vm->refreshPatchedContent(modRegistry);
    } else if(useModGothic) {
    if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
      initGothicStoryPrograms(*mr);
      if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded()) {
        if(!fin.setEntry(OwnSymbols::SaveEntry) || !sp->loadDirectorSymbols(fin))
          throw std::runtime_error("Invalid director state in save");
        }
      }
    }
  {
    modkit::SaveModDiff modDiff;
    hasSavedManifest = (hdr.version >= 58 && fin.setEntry("mods/manifest.json"));
    if(hasSavedManifest) {
      std::string manifestJson;
      try {
        fin.read(manifestJson);
        }
      catch(...) {
        manifestJson.clear();
        }
      std::string savedGameId;
      if(!manifestJson.empty() && modkit::parseSavedGameId(manifestJson, savedGameId)) {
        const auto activeGame = modRuntime.activeGameId();
        const bool g2Alias = (savedGameId == "gothic" && activeGame == "base_gothic") ||
                             (savedGameId == "base_gothic" && activeGame == "gothic");
        if(!activeGame.empty() && savedGameId != activeGame && !g2Alias) {
          Log::e("[modkit] save game_id mismatch: save='", savedGameId, "' active='", activeGame, "'");
          modLoadWarning = "Save belongs to game '" + savedGameId + "'";
          }
        }
      std::vector<modkit::SavedModEntry> savedMods;
      std::string parseErr;
      if(!manifestJson.empty() && modkit::parseSavedModsJson(manifestJson, savedMods, parseErr))
        modDiff = modkit::compareSaveMods(savedMods, modRuntime.manifests());
      }

    std::vector<std::string> missingArchetypes;
    std::string modLoadErr;
    if(!modRuntime.load(fin, savedItemRemap, savedNpcRemap, missingArchetypes, modLoadErr))
      Log::e("Modkit save load warning: ", modLoadErr);
    hasSavedNpcMap = modRuntime.hasSavedNpcRemap();
    for(const auto& missing : missingArchetypes)
      Log::e("Modkit save references missing archetype: ", missing);
    if(modDiff.hasWarning()) {
      const std::string summary = modDiff.shortWarning();
      Log::e("[modkit] save mod mismatch: ", summary);
      modLoadWarning = "Save warning: " + summary;
      } else if(!missingArchetypes.empty()) {
      modLoadWarning = "Save warning: " + std::to_string(missingArchetypes.size()) + " missing mod archetype(s)";
      }
  }

  if(true) {
    setWorld(std::unique_ptr<World>(new World(*this,*activeRules,wname,false,[&](int v){
      Gothic::inst().setLoadingProgress(int(v*0.55));
      })));
    wrld->load(fin);
    }

  Gothic::inst().setLoadingProgress(70);

  if(vm) {
    if(fin.setEntry("game/perc"))
      vm->loadPerc(fin); else
      vm->initPerceptions();

    fin.setEntry("game/quests");
    vm->loadQuests(fin);

    if(!fin.setEntry(ScriptVars::StateEntry))
      throw std::runtime_error("Missing runtime state in save");
    vm->loadVar(fin);

    if(!fin.setEntry("game/bennet"))
      throw std::runtime_error("Missing Bennet progression in save");
    vm->loadBennetProgress(fin);
    if(modRuntime.hasMods())
      modkit::RpgStoryRuntime::setChapter(modRuntime.stateStore(), vm->storyChapterValue());
    }

  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded()) {
      if(fin.setEntry("game/perc"))
        mr->loadPerc(fin);
      if(fin.setEntry("game/quests"))
        mr->loadQuests(fin, modRuntime.stateStore());
      if(!fin.setEntry(ScriptVars::StateEntry))
        throw std::runtime_error("Missing runtime state in save");
      sp->loadRuntimeState(fin);
      if(fin.setEntry("game/bennet"))
        sp->loadBennetProgress(fin);
      if(modRuntime.hasMods())
        modkit::RpgStoryRuntime::setChapter(modRuntime.stateStore(), mr->storyChapterValue());
      }
    if(fin.setEntry("game/mod-effect-flags"))
      mr->loadEffectState(fin);
    if(fin.setEntry("game/mod-rules-state"))
      mr->loadRulesState(fin);
    mr->story().syncAllQuests(modRuntime.stateStore());
    }

  if(auto hero = wrld->player())
    activeRules->setInstanceNPC("HERO",*hero);

  fin.setEntry("game/camera");
  loadCamera(fin,*cam,wrld->player());
  wrld->restoreSocietyProjection(clockRate(),fin);
  wrld->updateLandscape(*cam);
  wrld->updateNpcSimTiers();
  Gothic::inst().setLoadingProgress(96);
  if(auto& fn = Gothic::inst().sessionStartFn)
    fn(&fin);
  }

GameSession::~GameSession() {
  BodyController::reset("load_or_session_destroyed");
  }

void GameSession::save(Serialize &fout, std::string_view name, const Pixmap& screen) {
  SaveGameHeader hdr;
  hdr.version   = Serialize::Version::Current;
  hdr.name      = name;
  hdr.world     = wrld->name();
  {
  time_t now = std::time(nullptr);
  tm*    tp  = std::localtime(&now);
  hdr.pcTime = *tp;
  }
  hdr.wrldTime  = wrldTime;
  hdr.playTime  = ticks;
  hdr.isGothic2 = 2;

  auto* mrSave = dynamic_cast<modkit::ModGameRules*>(activeRules.get());
  const bool hasStockStory = (vm != nullptr) ||
                             (mrSave != nullptr && mrSave->storyPrograms() != nullptr && mrSave->storyPrograms()->isLoaded());
  if(hasStockStory) {
    const auto sha=baseStockProfile().gameSha256;
    fout.setEntry(SaveGameHeader::StockProgramEntry);
    fout.writeBytes(sha.data(),sha.size());
    }
  fout.setEntry("header");
  fout.write(hdr);
  {
  uint16_t wssSize = uint16_t(visitedWorlds.size());
  fout.write(wssSize);
  for(auto& i:visitedWorlds)
    fout.write(i.name);
  }

  fout.setEntry("preview.jpg");
  fout.write(std::tie(screen,"jpg"));

  fout.setEntry("game/session");
  fout.write(ticks,wrldTime,wrldTimePart,wrld->name());

  if(vm) {
    fout.setEntry(OwnSymbols::SaveEntry);
    vm->ownSymbols().save(fout);
    } else if(mrSave != nullptr && mrSave->storyPrograms() != nullptr && mrSave->storyPrograms()->isLoaded()) {
    fout.setEntry(OwnSymbols::SaveEntry);
    mrSave->storyPrograms()->saveDirectorSymbols(fout);
    }

  fout.setEntry("game/modkit-ids");
  modIds.save(fout);

  modRuntime.save(fout);

  fout.setEntry("game/camera");
  saveCamera(fout,*cam);
  Gothic::inst().setLoadingProgress(5);

  for(auto& i:visitedWorlds) {
    fout.setEntry("worlds/",i.name);
    i.save(fout);
    }
  Gothic::inst().setLoadingProgress(25);

  wrld->save(fout);
  wrld->saveSocietyProjection(fout);
  Gothic::inst().setLoadingProgress(60);

  if(vm) {
    fout.setEntry("game/perc");
    vm->savePerc(fout);

    fout.setEntry("game/quests");
    vm->saveQuests(fout);

    fout.setEntry(ScriptVars::StateEntry);
    vm->saveVar(fout);
    fout.setEntry("game/bennet");
    vm->saveBennetProgress(fout);
    }
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded()) {
      fout.setEntry("game/perc");
      mr->savePerc(fout);

      fout.setEntry("game/quests");
      mr->saveQuests(fout);

      fout.setEntry(ScriptVars::StateEntry);
      sp->saveRuntimeState(fout);

      fout.setEntry("game/bennet");
      sp->saveBennetProgress(fout);
      }
    fout.setEntry("game/mod-effect-flags");
    mr->saveEffectState(fout);
    fout.setEntry("game/mod-rules-state");
    mr->saveRulesState(fout);
    }
  if(auto& fn = Gothic::inst().saveExtFn)
    fn(fout);
  Gothic::inst().setLoadingProgress(80);
  }

void GameSession::setupSettings() {
  const float soundVolume = Settings::soundVolume();
  if(sound)
    sound->setGlobalVolume(soundVolume);
  }

void GameSession::initMods() {
  const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
  const auto root    = modkit::activeModsRoot(cliMods);

  std::vector<std::string> warnings;
  std::string err;
  bool ok = false;
  if(Gothic::inst().isStandaloneGame()) {
    ok = modRuntime.loadStandaloneGame(Gothic::inst().standaloneGameDir(), root, modRegistry, warnings, err);
    if(!ok)
      Log::e("Modkit standalone game load failed (", Gothic::inst().standaloneGameDir().string(), "): ", err);
    } else {
    std::error_code ec;
    if(std::filesystem::is_regular_file(Resources::baseDir() / "mod.json", ec)) {
      ok = modRuntime.loadGamePackage(Resources::baseDir(), root, modRegistry, false, warnings, err);
      if(!ok)
        Log::e("Modkit game package load failed (", Resources::baseDir().string(), "): ", err);
      } else {
      if(vm) {
        vm->registerStockItems(modRegistry);
        vm->registerStockSpells(modRegistry);
        vm->registerStockStatuses(modRegistry);
        }
      ok = modRuntime.loadFromDirectory(root, modRegistry, warnings, err);
      if(!ok)
        Log::e("Modkit load failed (", root.string(), "): ", err);
      }
    }
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    mr->setContentRegistry(&modRegistry);
    mr->setModHost(&modRuntime);
    mr->setModStateStore(&modRuntime.stateStore());
    mr->story().syncAllQuests(modRuntime.stateStore());
    mr->setRemapCallback([this](uint32_t savedId) { return remapSavedItemId(savedId); });
    mr->setNpcRemapCallback([this](uint32_t savedId) { return remapSavedNpcId(savedId); });
    mr->setDialogChoicesCallback([this](Npc&, Npc& npc, bool important) {
      std::vector<DlgChoice> out;
      if(!modRuntime.hasMods() || wrld == nullptr)
        return out;
      modkit::RealWorldAdapter adapter(*wrld);
      wireModAdapter(adapter, vm, wrld.get());
      std::vector<modkit::ModDialogChoice> modChoices;
      modRuntime.collectDialogChoices(adapter, npc.entityId(), wrld->npcSymbolName(&npc), important, modChoices);
      out.reserve(modChoices.size());
      for(auto& mc : modChoices) {
        DlgChoice ch;
        ch.title    = std::move(mc.title);
        ch.sort     = mc.nr;
        ch.isTrade  = mc.isTrade;
        ch.external = "modkit:" + mc.dialogId;
        out.emplace_back(std::move(ch));
        }
      return out;
      });
    mr->setWorldTriggerCallback([this, mr](std::string_view fnName) {
      if(wrld == nullptr || fnName.empty())
        return;
      modkit::RpgStoryRuntime::TriggerDepthGuard depthGuard;
      if(depthGuard.exceeded())
        return;
      modkit::RealWorldAdapter adapter(*wrld);
      wireModAdapter(adapter, vm, wrld.get());
      const modkit::EntityId heroId = adapter.heroId();
      auto matches = modRegistry.triggersForFunction(fnName);
      if(matches.empty()) {
        if(const auto* byId = modRegistry.findTrigger(fnName))
          matches.push_back(byId);
        }
      if(matches.empty()) {
        if(modRuntime.hasTriggerFireHook()) {
          modkit::TriggerFireHookInput in;
          in.hero        = heroId;
          in.vobFunction = std::string(fnName);
          in.world       = std::string(wrld->name());
          (void)modRuntime.evaluateTriggerFire(adapter, in);
          }
        return;
        }
      const int32_t heroGuild = wrld->player() ? int32_t(wrld->player()->guild()) : 0;
      modkit::RpgStoryRuntime::ChapterEnterGuard beforeEnter;
      if(modRuntime.hasChapterEnterHook()) {
        beforeEnter = [this, &adapter, heroId](int32_t nextCh, int32_t guildId, const modkit::ChapterDef* cd) {
          modkit::ChapterEnterHookInput cin;
          cin.hero      = heroId;
          cin.chapter   = nextCh;
          cin.heroGuild = guildId;
          if(cd != nullptr)
            cin.chapterId = cd->id;
          return !modRuntime.evaluateChapterEnter(adapter, cin).cancel;
          };
        }
      modkit::RpgStoryRuntime::TriggerEnterGuard beforeTrigger;
      if(modRuntime.hasTriggerFireHook()) {
        beforeTrigger = [this, &adapter, heroId, fnName](const modkit::TriggerDef& trig) {
          modkit::TriggerFireHookInput in;
          in.hero        = heroId;
          in.triggerId   = trig.id;
          in.vobFunction = std::string(fnName);
          in.world       = std::string(wrld->name());
          const auto hr  = modRuntime.evaluateTriggerFire(adapter, in);
          return !(hr.cancel || hr.handled);
          };
        }
      mr->story().fireWorldTrigger(
        fnName, wrld->name(), adapter, heroGuild,
        [](const modkit::ChapterBanner& b) {
          Gothic::inst().showChapterBanner(b.title, b.subtitle, b.image, b.sound, b.durationMs);
          },
        [this, &adapter](const modkit::QuestRuntimeState& q, std::string_view entry) {
          modRuntime.dispatchQuestChanged(adapter, q, entry);
          },
        0, beforeEnter,
        [&adapter](std::string_view nestedFn) {
          adapter.fireTrigger(nestedFn);
          },
        [this, &adapter](modkit::EntityId ent, int32_t) {
          modRuntime.checkLevelUp(adapter, ent);
          },
        beforeTrigger);
      });
    mr->setDocumentSink([this](Npc&, const modkit::DocumentOpenSpec& spec) {
      if(vm != nullptr)
        return vm->openModDocument(spec);
      return showStandaloneDocument(spec, wrld.get());
      });
    mr->setMapSink([this](Npc& player, const modkit::ItemArchetype& arch) -> int32_t {
      if(arch.effects.document.has_value() || !arch.effects.onUseScript.empty() ||
         modRuntime.hasItemUseEffectHook(arch.id)) {
        player.useItem(arch.runtimeId, Item::NSLOT, false);
        } else {
        modkit::DocumentOpenSpec spec;
        spec.isMap = true;
        if(arch.effects.mapPreset.has_value())
          spec.level = arch.effects.mapPreset->levelName;
        showStandaloneDocument(spec, wrld.get());
        }
      return int32_t(arch.runtimeId);
      });
    mr->setPrintScreenHandler([](std::string_view msg, int32_t posX, int32_t posY,
                                 std::string_view font, int32_t timeSec) {
      auto& f = Resources::font(font.empty() ? std::string_view("FONT_DEFAULT.TGA") : font,
                                Resources::FontType::Normal, 1.0);
      Gothic::inst().onPrintScreen(msg, posX, posY, timeSec, f);
      return true;
      });
    }
  syncModRuleCallbacks();
  modRuntime.setOnScriptsReloaded([this]() { syncModRuleCallbacks(); });
  for(const auto& w : warnings)
    Log::i("[modkit] warning: ", w);
  if(modRuntime.hasMods())
    Log::i("[modkit] loaded ", modRuntime.manifests().size(), " mod(s)");
  }

void GameSession::syncModRuleCallbacks() {
  if(vm != nullptr) {
    if(modRuntime.hasCombatFormulaHook()) {
      vm->setCombatFormulaCallback([this](const modkit::CombatFormulaInput& in) {
        if(!modRuntime.hasCombatFormulaHook() || wrld == nullptr)
          return modkit::CombatFormulaResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        return modRuntime.evaluateCombatFormula(adapter, in);
        });
      } else {
      vm->setCombatFormulaCallback({});
      }
    if(modRuntime.hasLevelUpHook()) {
      vm->setLevelUpCallback([this](const modkit::LevelUpHookInput& in) {
        if(!modRuntime.hasLevelUpHook() || wrld == nullptr)
          return modkit::LevelUpHookResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        return modRuntime.evaluateLevelUp(adapter, in);
        });
      } else {
      vm->setLevelUpCallback({});
      }
    if(modRuntime.hasRoutineEnterHook()) {
      vm->setRoutineEnterCallback([this](const modkit::RoutineLifecycleHookInput& in) {
        if(!modRuntime.hasRoutineEnterHook() || wrld == nullptr)
          return modkit::RoutineLifecycleHookResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        return modRuntime.evaluateRoutineEnter(adapter, in);
        });
      } else {
      vm->setRoutineEnterCallback({});
      }
    if(modRuntime.hasRoutineExitHook()) {
      vm->setRoutineExitCallback([this](const modkit::RoutineLifecycleHookInput& in) {
        if(!modRuntime.hasRoutineExitHook() || wrld == nullptr)
          return modkit::RoutineLifecycleHookResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        return modRuntime.evaluateRoutineExit(adapter, in);
        });
      } else {
      vm->setRoutineExitCallback({});
      }
    }
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(modRuntime.hasCombatFormulaHook()) {
      mr->setCombatFormulaCallback([this](const modkit::CombatFormulaInput& in) {
        if(!modRuntime.hasCombatFormulaHook() || wrld == nullptr)
          return modkit::CombatFormulaResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        return modRuntime.evaluateCombatFormula(adapter, in);
        });
      } else {
      mr->setCombatFormulaCallback({});
      }
    if(modRuntime.hasLevelUpHook()) {
      mr->setLevelUpCallback([this](const modkit::LevelUpHookInput& in) {
        if(!modRuntime.hasLevelUpHook() || wrld == nullptr)
          return modkit::LevelUpHookResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        return modRuntime.evaluateLevelUp(adapter, in);
        });
      } else {
      mr->setLevelUpCallback({});
      }
    if(modRuntime.hasRoutineEnterHook()) {
      mr->setRoutineEnterCallback([this](const modkit::RoutineLifecycleHookInput& in) {
        if(!modRuntime.hasRoutineEnterHook() || wrld == nullptr)
          return modkit::RoutineLifecycleHookResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        return modRuntime.evaluateRoutineEnter(adapter, in);
        });
      } else {
      mr->setRoutineEnterCallback({});
      }
    if(modRuntime.hasRoutineExitHook()) {
      mr->setRoutineExitCallback([this](const modkit::RoutineLifecycleHookInput& in) {
        if(!modRuntime.hasRoutineExitHook() || wrld == nullptr)
          return modkit::RoutineLifecycleHookResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        return modRuntime.evaluateRoutineExit(adapter, in);
        });
      } else {
      mr->setRoutineExitCallback({});
      }
    }
  }

uint32_t GameSession::remapSavedItemId(uint32_t savedId) const {
  if(const auto it = savedItemRemap.find(savedId); it!=savedItemRemap.end())
    return it->second;
  if(hasSavedManifest && savedId >= modkit::ContentRegistry::ModItemIdBase)
    return uint32_t(-1);
  return savedId;
  }

uint32_t GameSession::remapSavedNpcId(uint32_t savedId) const {
  if(const auto it = savedNpcRemap.find(savedId); it!=savedNpcRemap.end())
    return it->second;
  if(hasSavedNpcMap && savedId >= modkit::ContentRegistry::ModNpcIdBase)
    return uint32_t(-1);
  return savedId;
  }

std::string GameSession::takeModLoadWarning() {
  std::string out = std::move(modLoadWarning);
  modLoadWarning.clear();
  return out;
  }

bool GameSession::reloadModData(std::string& report) {
  // Refresh data/package directories only; keep extra content & live animation caches untouched.
  Gothic::inst().refreshModStackDirs(/*includeContentLayers=*/false);

  const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
  const auto root    = modkit::activeModsRoot(cliMods);

  std::filesystem::path                         gameDir;
  bool                                          registerGothicStockBaseFallback = true;
  std::function<void(modkit::ContentRegistry&)> stockRegistrar;

  if(Gothic::inst().isStandaloneGame()) {
    gameDir                         = Gothic::inst().standaloneGameDir();
    registerGothicStockBaseFallback = true;
    } else {
    std::error_code ec;
    if(std::filesystem::is_regular_file(Resources::baseDir() / "mod.json", ec)) {
      gameDir                         = Resources::baseDir();
      registerGothicStockBaseFallback = false;
      } else {
      registerGothicStockBaseFallback = true;
      if(vm != nullptr) {
        stockRegistrar = [this](modkit::ContentRegistry& reg) {
          vm->registerStockItems(reg);
          vm->registerStockSpells(reg);
          vm->registerStockStatuses(reg);
          };
        }
      }
    }

  std::vector<std::string> warnings;
  bool                     requiresFull = false;
  const bool ok = modRuntime.reloadData(modRegistry, gameDir, root, registerGothicStockBaseFallback,
                                        warnings, report, std::move(stockRegistrar), &requiresFull);
  for(const auto& w : warnings)
    Log::i("[modkit] reload warning: ", w);
  if(!ok)
    return false;

  if(vm != nullptr)
    vm->refreshPatchedContent(modRegistry);
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    mr->setContentRegistry(&modRegistry);
    mr->setModHost(&modRuntime);
    mr->setModStateStore(&modRuntime.stateStore());
    mr->story().syncAllQuests(modRuntime.stateStore());
    mr->syncStockRoutineIds();
    }
  syncModRuleCallbacks();
  if(wrld != nullptr) {
    wrld->syncModBindings();
    modkit::RealWorldAdapter adapter(*wrld);
    wireModAdapter(adapter, vm, wrld.get());
    modRuntime.syncStatusDefs(adapter);
    }
  Gothic::inst().reloadGlobalDataDefinitions(/*retainLiveDefs=*/true);
  Gothic::inst().onModCatalogChanged();
  return true;
  }

void GameSession::setWorld(std::unique_ptr<World> &&w) {
  BodyController::reset("world_changed");
  if(wrld) {
    if(!isWorldKnown(wrld->name()))
      visitedWorlds.emplace_back(*wrld);
    }
  wrld = std::move(w);
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(auto* sp = mr->storyPrograms())
      sp->setWorld(wrld.get());
    }
  }

std::unique_ptr<World> GameSession::clearWorld() {
  BodyController::reset("world_changed");
  if(wrld) {
    if(!isWorldKnown(wrld->name())) {
      visitedWorlds.emplace_back(*wrld);
      }
    }
  return std::move(wrld);
  }

void GameSession::changeWorld(std::string_view world, std::string_view wayPoint) {
  chWorld.zen = world;
  chWorld.wp  = wayPoint;
  }

void GameSession::exitSession() {
  exitSessionFlg=true;
  }

WorldView *GameSession::view() const {
  if(wrld)
    return wrld->view();
  return nullptr;
  }

Tempest::SoundEffect GameSession::loadSound(const Tempest::Sound &raw) {
  if(!sound)
    return Tempest::SoundEffect();
  try {
    return sound->load(raw);
    }
  catch(std::bad_alloc&) {
    Tempest::Log::d("Exceeding OpenAL source limit");
    return Tempest::SoundEffect();
    }
  }

Tempest::SoundEffect GameSession::loadSound(std::unique_ptr<Tempest::SoundProducer>&& src) {
  if(!sound)
    return Tempest::SoundEffect();
  try {
    return sound->load(std::move(src));
    }
  catch(std::bad_alloc&) {
    Tempest::Log::d("Exceeding OpenAL source limit");
    return Tempest::SoundEffect();
    }
  }

Tempest::SoundEffect GameSession::loadSound(const SoundFx &fx, bool& looped) {
  if(!sound) {
    // Direct callers must consume the same variant selection as the rendered path.
    looped = fx.selectSample().loop;
    return Tempest::SoundEffect();
    }
  try {
    return fx.load(*sound,looped);
    }
  catch(std::bad_alloc&) {
    Tempest::Log::d("Exceeding OpenAL source limit");
    return Tempest::SoundEffect();
    }
  }

Npc* GameSession::player() {
  if(wrld)
    return wrld->player();
  return nullptr;
  }

void GameSession::updateListenerPos(const Camera::ListenerPos& lpos) {
  if(sound) {
    sound->setListenerPosition (lpos.pos);
    sound->setListenerDirection(lpos.front, lpos.up);
    }
  }

void GameSession::setTime(gtime t) {
  wrldTime = t;
  }

void GameSession::tick(uint64_t dt) {
  wrld->scaleTime(dt);

  // apply ztime multiplyer
  dt = dt*timeMul + timeMulFract;
  timeMulFract = dt%1000;
  dt /= 1000;

  ticks+=dt;

  uint64_t add = dt*multTime + wrldTimePart;
  wrldTimePart = add%divTime;
  wrldTime.addMilis(add/divTime);

  if(activeRules)
    activeRules->tick(dt);
  wrld->tick(dt);
  if(modRuntime.hasMods() && wrld!=nullptr) {
    wrld->syncModBindingsIfNeeded();
    modkit::RealWorldAdapter adapter(*wrld);
    wireModAdapter(adapter, vm, wrld.get());
    modRuntime.tick(adapter, dt);
    }
  // std::this_thread::sleep_for(std::chrono::milliseconds(60));

  if(exitSessionFlg) {
    exitSessionFlg = false;
    Gothic::inst().clearGame();
    Gothic::inst().onSessionExit();
    return;
    }

  if(!chWorld.zen.empty()) {
    for(auto& c:chWorld.zen)
      c = GothicText::asciiLower(c);
    size_t beg = chWorld.zen.rfind('\\');
    size_t end = chWorld.zen.rfind('.');

    std::string wname;
    if(beg!=std::string::npos && end!=std::string::npos)
      wname = chWorld.zen.substr(beg+1,end-beg-1);
    else if(end!=std::string::npos)
      wname = chWorld.zen.substr(0,end); else
      wname = chWorld.zen;

    const char *w = (beg!=std::string::npos) ? (chWorld.zen.c_str()+beg+1) : chWorld.zen.c_str();

    if(Resources::hasWorld(w)) {
      string_frm name("LOADING_",wname,".TGA"); // format load-screen name, like "LOADING_OLDWORLD.TGA"

      Gothic::inst().startLoad(name,[this](std::unique_ptr<GameSession>&& game){
        auto ret = implChangeWorld(std::move(game),chWorld.zen,chWorld.wp);
        chWorld.zen.clear();
        return ret;
        });
      }
    }
  }

void GameSession::setTimeMultiplyer(float t) {
  timeMul = uint64_t(t*1000);
  }

auto GameSession::implChangeWorld(std::unique_ptr<GameSession>&& game,
                                  std::string_view world, std::string_view wayPoint) -> std::unique_ptr<GameSession> {
  size_t           cut = world.rfind('\\');
  std::string_view w   = world;
  if(cut!=std::string::npos)
    w = world.substr(cut+1);

  if(!Resources::hasWorld(w)) {
    Log::i("World not found[",world,"]");
    return std::move(game);
    }

  if(LoadProbe::enabled())
    LoadProbe::mark("change_begin",-1,"to="+std::string(w));
  auto probeT = LoadProbe::now();
  HeroStorage hdata;
  if(auto hero = wrld->player())
    hdata.save(*hero);
  clearWorld();
  if(LoadProbe::enabled()) {
    size_t stored = 0;
    for(auto& i:visitedWorlds)
      stored += i.storage.size();
    LoadProbe::mark("change_store_old",LoadProbe::msSince(probeT),"stored_bytes="+std::to_string(stored));
    }

  if(vm)
    vm->resetVarPointers();
  else if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(auto* sp = mr->storyPrograms())
      sp->resetVarPointers();
    }

  const WorldStateStorage& wss = findStorage(w);
  // Update world name for non-empty wss in case we have a mixed-case world name - otherwise wss is empty for already visited world
  if(!wss.isEmpty())
    w = wss.name;

  auto loadProgress = [](int v) {
    Gothic::inst().setLoadingProgress(v);
    };

  if(vm)
    vm->initPerceptions();
  std::unique_ptr<World> ret = std::unique_ptr<World>(new World(*this,*activeRules,w,wss.isEmpty(),loadProgress));
  setWorld(std::move(ret));

  probeT = LoadProbe::now();
  if(!wss.isEmpty()) {
    Tempest::MemReader rd {wss.storage.data(),wss.storage.size()};
    Serialize          fin{rd};
    wrld->load(fin);
    }
  if(LoadProbe::enabled())
    LoadProbe::mark("change_restore_state",LoadProbe::msSince(probeT),"bytes="+std::to_string(wss.storage.size()));

  if(1) {
    // put hero to world
    hdata.putToWorld(*game->wrld,wayPoint);
    }
  if(auto hero = wrld->player())
    activeRules->setInstanceNPC("HERO",*hero);

  probeT = LoadProbe::now();
  initScripts(wss.isEmpty());
  if(LoadProbe::enabled())
    LoadProbe::mark("scripts_startup",LoadProbe::msSince(probeT),
                    "first="+std::to_string(wss.isEmpty())+" npcs="+std::to_string(wrld->npcCount()));
  probeT = LoadProbe::now();
  wrld->triggerOnStart(wss.isEmpty());
  if(LoadProbe::enabled())
    LoadProbe::mark("trigger_start",LoadProbe::msSince(probeT));

  for(auto& i:visitedWorlds)
    if(i.compareName(wrld->name())){
      i = std::move(visitedWorlds.back());
      visitedWorlds.pop_back();
      break;
      }

  cam->reset(wrld->player());
  wrld->updateLandscape(*cam);
  wrld->updateNpcSimTiers();
  if(LoadProbe::enabled())
    LoadProbe::mark("change_end");
  Log::i("Done loading world[",world,"]");
  return std::move(game);
  }

const WorldStateStorage& GameSession::findStorage(std::string_view name) {
  for(auto& i:visitedWorlds)
    if(i.compareName(name))
      return i;
  static WorldStateStorage wss;
  return wss;
  }

void GameSession::updateAnimation(uint64_t dt) {
  if(wrld)
    wrld->updateAnimation(dt);
  }

std::vector<GameScript::DlgChoice> GameSession::updateDialog(const GameScript::DlgChoice &dlg, Npc& player, Npc& npc) {
  if(!vm) {
    if(dlg.handle != nullptr) {
      if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
        if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded())
          return sp->updateDialog(dlg, player, npc);
        }
      }
    std::vector<::DlgChoice> ret;
    if(dlg.handle == nullptr && wrld != nullptr && dlg.external.rfind("modkit:", 0) == 0 && modRuntime.hasMods()) {
      modkit::RealWorldAdapter adapter(*wrld);
      wireModAdapter(adapter, vm, wrld.get());
      std::vector<modkit::ModDialogChoice> sub;
      modRuntime.collectDialogSubChoices(adapter, std::string_view(dlg.external).substr(7),
                                         player.entityId(), npc.entityId(), wrld->npcSymbolName(&npc), sub);
      ret.reserve(sub.size());
      for(auto& mc : sub) {
        ::DlgChoice ch;
        ch.title    = std::move(mc.title);
        ch.sort     = mc.nr;
        ch.isTrade  = mc.isTrade;
        ch.external = "modkit:" + mc.dialogId + "#" + mc.choiceId;
        ret.emplace_back(std::move(ch));
        }
      }
    if(dlg.handle == nullptr && !dlg.external.empty() && Gothic::inst().dialogExtraChoicesFn) {
      Gothic::inst().dialogExtraChoicesFn(dlg, ret);
      }
    std::sort(ret.begin(), ret.end(), [](const ::DlgChoice& l, const ::DlgChoice& r) {
      return std::tie(l.sort, l.scriptFn) < std::tie(r.sort, r.scriptFn);
      });
    return ret;
    }
  return vm->updateDialog(dlg,player,npc);
  }

DlgExecResult GameSession::dialogExec(const GameScript::DlgChoice &dlg, Npc& player, Npc& npc) {
  if(!vm) {
    if(dlg.handle != nullptr) {
      if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
        if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded())
          return sp->execDialog(dlg, player, npc);
        }
      }
    DlgExecResult out;
    if(wrld != nullptr && dlg.handle == nullptr) {
      if(&player != &npc)
        player.stopAnim("");
      if(dlg.external.rfind("modkit:", 0) == 0) {
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, vm, wrld.get());
        const auto hr = modRuntime.execDialogResult(adapter, std::string_view(dlg.external).substr(7),
                                                    player.entityId(), npc.entityId(), wrld->npcSymbolName(&npc));
        out.openTrade = hr.openTrade;
        out.endDialog = hr.endDialog;
        }
      else if(Gothic::inst().dialogExtraExecFn) {
        Gothic::inst().dialogExtraExecFn(dlg, player, npc);
        }
      Gothic::inst().onDialogChosen(dlg, player, npc);
      }
    return out;
    }
  return vm->exec(dlg,player,npc);
  }

std::string_view GameSession::messageFromSvm(std::string_view id, int voice) const {
  if(!wrld || !activeRules)
    return "";
  return activeRules->messageFromSvm(id,voice);
  }

std::string_view GameSession::messageByName(std::string_view id) const {
  if(!wrld || !activeRules)
    return "";
  return activeRules->messageByName(id);
  }

uint32_t GameSession::messageTime(std::string_view id) const {
  if(!wrld || !activeRules)
    return 0;
  return activeRules->messageTime(id);
  }

AiOuputPipe *GameSession::openDlgOuput(Npc &player, Npc &npc) {
  AiOuputPipe* ret=nullptr;
  Gothic::inst().openDialogPipe(player, npc, ret);
  return ret;
  }

bool GameSession::isNpcInDialog(const Npc& npc) const {
  return Gothic::inst().isNpcInDialog(npc);
  }

bool GameSession::isInDialog() const {
  return Gothic::inst().isInDialog();
  }

bool GameSession::isWorldKnown(std::string_view name) const {
  for(auto& i:visitedWorlds)
    if(i.name==name)
      return true;
  return false;
  }

void GameSession::initScripts(bool firstTime) {
  LoadProbe::Startup::Scope probe(LoadProbe::Startup::Script,true);
  LoadProbe::Startup::Detail::Scope script("script_phase");
  auto wname = wrld->name();
  auto dot   = wname.rfind('.');
  auto name  = (dot==std::string::npos ? wname : wname.substr(0,dot));

  if(!vm) {
    if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
      if(firstTime)
        mr->startupFloor().begin(wrld.get());
      const int32_t chapter   = mr->storyChapterValue();
      const int32_t heroGuild = wrld->player() ? int32_t(wrld->player()->guild()) : 0;
      auto flagReader = [this](std::string_view key) -> int32_t {
        std::string storyKey(modkit::RpgStoryRuntime::FlagPrefix);
        storyKey.append(key);
        if(modRuntime.stateStore().get(modkit::RpgStoryRuntime::StoryNamespace, storyKey).has_value())
          return modkit::RpgStoryRuntime::flag(modRuntime.stateStore(), key);
        if(auto v = modRuntime.stateStore().get("base_gothic", std::string(key))) {
          if(const auto* iv = std::get_if<int64_t>(&*v))
            return int32_t(*iv);
          if(const auto* bv = std::get_if<bool>(&*v))
            return *bv ? 1 : 0;
          }
        return 0;
        };
      auto res = modkit::RpgWorldStartup::run(
        *wrld, modRegistry, wrld->name(), firstTime, &mr->startupFloor(), flagReader, chapter, heroGuild);
      if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded()) {
        sp->initNpcGlobals();
        std::string upperName(name);
        for(char& ch : upperName)
          ch = GothicText::asciiUpper(ch);
        if(upperName == "NEWWORLD" || upperName == "OLDWORLD") {
          int32_t unused = 0;
          sp->runProgramByName(upperName == "OLDWORLD" ? "B_ENTER_OLDWORLD" : "B_ENTER_NEWWORLD",
                               wrld->player(), nullptr, unused);
          }
        }
      wrld->resetPositionToTA();
      modkit::RpgWorldStartup::applyOverrides(*wrld, res);
      mr->startupFloor().end();
      } else {
      wrld->resetPositionToTA();
      }
    return;
    }

  if(firstTime) {
    // Fresh start: Wld_InsertNpc leaves the floor fix to the final placement below (world/startupfloor.h).
    vm->startupFloor().begin();
    {
      LoadProbe::Startup::Detail::Scope call("script_function",[]{return std::string("STARTUP_GLOBAL");});
      vm->runStartup("STARTUP_GLOBAL");
      }
    {
      string_frm startup("startup_",name);
      LoadProbe::Startup::Detail::Scope call("script_function",[&]{return std::string(std::string_view(startup));});
      vm->runStartup(startup);
      }
    }
  {
    LoadProbe::Startup::Detail::Scope call("script_function",[]{return std::string("INIT_GLOBAL");});
    vm->runWorldInit("INIT_GLOBAL");
    }
  {
    string_frm init("init_",name);
    LoadProbe::Startup::Detail::Scope call("script_function",[&]{return std::string(std::string_view(init));});
    vm->runWorldInit(init);
    }

  script.stop();
  LoadProbe::Startup::Scope placementProbe(LoadProbe::Startup::NpcPlacement);
  LoadProbe::Startup::Detail::Scope placement("placement_phase");
  wrld->resetPositionToTA();
  vm->applyStartupPlacementOverrides(*wrld);
  placement.stop();
  vm->startupFloor().end();
  if(firstTime && LoadProbe::enabled())
    wrld->logStartupFloorDigest();
  }
