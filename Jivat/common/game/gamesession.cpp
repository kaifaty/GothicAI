#include "gamesession.h"
#include "playercontrol.h"
#include "playercommand.h"
#include <cmath>
#include <optional>
#include "regionalnpcs.h"
#include "modkit/modhooks.h"
#include "utils/ascii.h"
#include "bodycontroller.h"
#include "savegameheader.h"
#include "game/definitions/basescripts.h"
#include "stocklanguage.h"

#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <random>

#include "utils/string_frm.h"
#include "world/entitysimulation.h"
#include "worldstatestorage.h"
#include "physics/dynamicworld.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldbase.h"
#include "world/chunkresidency.h"
#include "sound/soundfx.h"
#include "serialize.h"
#include "camera.h"
#include "world/waypoint.h"
#include "commandline.h"
#include "gothic.h"
#include "modkit/modcontent.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_rules.h"
#include "modkit/rpg_story_programs.h"
#include "modkit/rpg_world_startup.h"
#include "modkit/worldadapter.h"
#include "settings.h"
#include "resources.h"
#include "loadprobe.h"

using namespace Tempest;

static modkit::RpgWorldStartup::FlagReaderFn startupFlags(const modkit::ModStateStore& store) {
  return [&store](std::string_view key) -> int32_t {
    std::string storyKey(modkit::RpgStoryRuntime::FlagPrefix);
    storyKey.append(key);
    if(store.get(modkit::RpgStoryRuntime::StoryNamespace, storyKey).has_value())
      return modkit::RpgStoryRuntime::flag(store, key);
    if(auto v = store.get("base_gothic", std::string(key))) {
      if(const auto* iv = std::get_if<int64_t>(&*v))
        return int32_t(*iv);
      if(const auto* bv = std::get_if<bool>(&*v))
        return *bv ? 1 : 0;
      }
    return 0;
    };
  }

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
    if(!spec.level.empty() && wrld != nullptr)
      doc.showPlayer = DocumentMenu::matchesLevel(*wrld,spec.level);
    doc.wbounds = Tempest::Rect(spec.levelCoords[0], spec.levelCoords[1],
                                spec.levelCoords[2] - spec.levelCoords[0],
                                spec.levelCoords[3] - spec.levelCoords[1]);
    }
  Gothic::inst().onShowDocument(doc);
  return true;
  }

static void wireModAdapter(modkit::RealWorldAdapter& adapter, const World* wrld) {
  modkit::ModGameRules* mr = nullptr;
  if(wrld != nullptr) {
    mr = dynamic_cast<modkit::ModGameRules*>(&const_cast<World*>(wrld)->rules());
    if(mr != nullptr)
      adapter.setSymbolBridge(mr->symbolBridge());
    }
  adapter.setDocumentHandler([wrld](const modkit::DocumentOpenSpec& spec) {
    return showStandaloneDocument(spec, wrld);
    });
  adapter.setPrintScreenHandler([](std::string_view msg, int32_t posX, int32_t posY,
                                   std::string_view font, int32_t timeSec) {
    auto& f = Resources::font(font.empty() ? std::string_view("FONT_DEFAULT.TGA") : font,
                              Resources::FontType::Normal, 1.0);
    Gothic::inst().onPrintScreen(msg, posX, posY, timeSec, f);
    return true;
    });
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
  if(Resources::contentCensus() != nullptr) {
    const std::string prefix = std::string(Gothic::inst().defaultOutputUnits());
    std::vector<std::shared_ptr<asset::CutsceneBlock>> blocks;
    if(!loadBaseOutputUnits(prefix + ".BIN", -1, blocks))
      loadBaseOutputUnits(prefix + ".DAT", -1, blocks);
    }
  std::string err;
  if(!mr.ensureStoryPrograms().initFromBase(Resources::baseDir(), *catalog, &err))
    throw std::runtime_error("Failed to initialize RPG story programs: " + err);
  mr.syncStockRoutineIds();
  }

// rate 14.5 to 1
const uint64_t GameSession::multTime=14500;
const uint64_t GameSession::divTime =1000;

static bool playerlessGame() {
  return Gothic::inst().isStandaloneGame() && Gothic::inst().defaultPlayer().empty();
  }

static void resetWorldCamera(Camera& camera, World& world) {
  camera.reset(world.player());
  if(playerlessGame()) {
    camera.setPosition(world.startPoint().position() + Tempest::Vec3(0,200,0));
    camera.setMarvinMode(Camera::M_Free);
    }
  }

static void saveCamera(Serialize& s, const Camera::SaveState& saved) {
  s.write(saved.range, saved.spin, saved.target);
  s.write(saved.interTarget, saved.rotOffset);
  s.write(saved.origin,saved.angles,saved.veloTrans);
  s.write(saved.userRange);
  }

static void loadCamera(Serialize& s, Camera& camera, const CameraTarget* pl) {
  camera.reset(pl);
  auto saved = camera.saveState();
  s.read(saved.range, saved.spin, saved.target);
  s.read(saved.interTarget, saved.rotOffset);
  s.read(saved.origin,saved.angles,saved.veloTrans);
  s.read(saved.userRange);
  camera.setSaveState(saved);
  }

void GameSession::HeroStorage::writeRoster(Serialize& out, const Roster& roster, const World& world) {
  if(roster.empty())
    return;
  out.write(uint32_t(1),uint32_t(roster.size()));
  out.setEntry("game/participants");
  for(const auto& [id,member]:roster)
    out.write(id,member.party,member.body.raw,uint8_t(world.activeActor(member.body)->isPlayer()));
  }

auto GameSession::HeroStorage::readRoster(Serialize& in, std::vector<modkit::EntityId>& connected) -> Roster {
  Roster roster;
  // Cross-check the session header with a separate entry so losing either is detectable.
  if(in.remainingBytes()==0 && !in.entrySize("game/participants"))
    return roster;
  if(in.remainingBytes()!=2*sizeof(uint32_t))
    throw std::runtime_error("Invalid server roster format");
  uint32_t version=0, count=0;
  in.read(version,count);
  constexpr size_t recordSize = 2*sizeof(uint32_t)+sizeof(uint64_t)+sizeof(uint8_t);
  if(version!=1 || !count || in.entrySize("game/participants")!=uint64_t(count)*recordSize ||
     !in.setEntry("game/participants"))
    throw std::runtime_error("Invalid server roster format");
  std::set<modkit::EntityId> bodies;
  for(uint32_t i=0;i<count;++i) {
    uint32_t id=0;
    Member member{};
    uint8_t active=0;
    in.read(id,member.party,member.body.raw,active);
    if(!id || !member.body || active>1 || !bodies.insert(member.body).second || !roster.emplace(id,member).second)
      throw std::runtime_error("Invalid server roster ownership");
    if(active)
      connected.push_back(member.body);
    }
  return roster;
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


struct GameSession::Input {
  uint32_t                     participant = 0;
  uint32_t                     party = 0;
  PlayerId                     slot;
  modkit::EntityId             body;
  std::string_view             region; // Owned by the immutable region graph.
  PlayerControl                control;
  std::optional<PlayerCommand> pending;
  uint64_t                     lastTurn = 0;
  modkit::EntityId             interlocutor{};
  std::vector<uint32_t>        listeners;
  };

GameSession::GameSession(std::string file)
  : GameSession(std::move(file), nullptr) {
  }

GameSession::GameSession(std::string file, std::unique_ptr<GameRules> customRules, Mode mode) {
  if(mode==Mode::Server && !Resources::isHeadless())
    throw std::invalid_argument("Server sessions require headless resources");
  if(!Resources::isHeadless())
    sound = std::make_unique<Tempest::SoundDevice>();
  if(mode==Mode::Client)
    cam = std::make_unique<Camera>();

  Gothic::inst().setLoadingProgress(0);
  setupSettings();
  setTime(gtime(8,0));

  if(LoadProbe::enabled())
    LoadProbe::mark("session_begin");
  LoadProbe::Requests::begin();
  auto probeT = LoadProbe::now();
  initRpg(std::move(customRules), nullptr);
  if(LoadProbe::enabled())
    LoadProbe::mark("scripts_vm",LoadProbe::msSince(probeT));

  setWorld(std::unique_ptr<World>(new World(*this,*activeRules,std::move(file),true,[&](int v){
    Gothic::inst().setLoadingProgress(int(v*0.55));
    })));

  probeT = LoadProbe::now();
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
  if(cam && !Gothic::inst().isBenchmarkMode() && !playerlessGame())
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
  if(const char* district=std::getenv("JIVAT_SOCIETY_DISTRICT"); district && *district)
    wrld->addResidentDistrict(district,clockRate());
  wrld->startSocietyProjection(clockRate());
  if(LoadProbe::enabled())
    LoadProbe::mark("trigger_start",LoadProbe::msSince(probeT));
  if(cam) {
    resetWorldCamera(*cam,*wrld);
    wrld->updateLandscape(*cam);
    }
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
    wireModAdapter(adapter, wrld.get());
    if(Gothic::inst().isStandaloneGame() &&
       (testMode || dynamic_cast<modkit::ModGameRules*>(activeRules.get()) == nullptr))
      modRuntime.populateWorldSpawns(adapter);
    modRuntime.dispatchWorldLoaded(adapter);
    }
  if(auto& fn = Gothic::inst().sessionStartFn)
    fn(nullptr);
  }

static WorldEntities::Requirements activeRequirements(std::set<std::string>* migrations=nullptr) {
  const auto cli=CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
  const auto& gothic=Gothic::inst();
  const auto dir=gothic.isStandaloneGame() ? gothic.standaloneGameDir() : Resources::baseDir();
  return WorldEntities::packageRequirements(modkit::activeModsRoot(cli),dir,migrations);
  }

void GameSession::checkPackages(Serialize& archive) {
  const auto required=WorldEntities::loadRequirements(archive);
  std::set<std::string> migrations;
  const auto active=activeRequirements(&migrations);
  WorldEntities::requireCompatible(required,active,migrations);
  }

GameSession::GameSession(Serialize &fin)
  : GameSession(fin, nullptr) {
  }

GameSession::GameSession(Serialize &fin, std::unique_ptr<GameRules> customRules, Mode mode) {
  if(mode==Mode::Server && !Resources::isHeadless())
    throw std::invalid_argument("Server sessions require headless resources");
  const auto hdr=SaveGameHeader::load(fin,customRules ? nullptr : &baseStockProfile());
  hdr.requireCompatible();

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
  for(size_t i=0; i<wssSize; ++i) {
    auto& saved=visitedWorlds[i];
    saved.load(fin);
    for(size_t j=0; j<i; ++j)
      if(visitedWorlds[j].owns(saved.name) || saved.owns(visitedWorlds[j].name))
        throw std::runtime_error("Duplicate visited world snapshot");
    }
  }

  std::string    wname;
  fin.setEntry("game/session");
  fin.read(ticks,wrldTime,wrldTimePart,wname);
  std::vector<modkit::EntityId> connected;
  auto roster=HeroStorage::readRoster(fin,connected);
  if(!roster.empty() && mode!=Mode::Server)
    throw std::runtime_error("Multiplayer saves require a server session");
  if(isWorldKnown(wname))
    throw std::runtime_error("Active world is also stored as a visited world");

  if(mode==Mode::Client)
    cam = std::make_unique<Camera>();
  initRpg(std::move(customRules), &fin);
  {
    hasSavedManifest = fin.setEntry("mods/manifest.json");
    std::vector<std::string> missingArchetypes;
    std::string modLoadErr;
    if(!modRuntime.load(fin, savedItemRemap, savedNpcRemap, missingArchetypes, modLoadErr))
      throw std::runtime_error(modLoadErr); // going on would write a half migrated state over the good one
    hasSavedNpcMap = modRuntime.hasSavedNpcRemap();
    for(const auto& missing : missingArchetypes)
      Log::e("Modkit save references missing archetype: ", missing);
    if(!missingArchetypes.empty())
      modLoadWarning = "Save warning: " + std::to_string(missingArchetypes.size()) + " missing mod archetype(s)";
  }

  loadWaterOverrides(fin);
  {
    const bool paired=fin.entrySize(("worlds/"+wname+"/regional-vobs").c_str()).has_value();
    setWorld(std::unique_ptr<World>(new World(*this,*activeRules,wname,false,[&](int v){
      Gothic::inst().setLoadingProgress(int(v*0.55));
      },paired,nullptr,hdr.addon)));
    wrld->load(fin);
    applyWaterOverridesForWorld(*wrld);
    }

  Gothic::inst().setLoadingProgress(70);

  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded()) {
      if(fin.setEntry("game/perc"))
        mr->loadPerc(fin);
      if(fin.setEntry("game/quests"))
        mr->loadQuests(fin);
      if(!fin.setEntry(ScriptVars::StateEntry))
        throw std::runtime_error("Missing runtime state in save");
      sp->loadRuntimeState(fin);
      if(modRuntime.hasMods())
        modkit::RpgStoryRuntime::setChapter(modRuntime.stateStore(), mr->storyChapterValue());
      }
    if(fin.setEntry("game/mod-effect-flags"))
      mr->loadEffectState(fin);
    if(fin.setEntry("game/mod-rules-state"))
      mr->loadRulesState(fin);
    // The native journal also contains topics created by LOG_CreateTopic.
    // Rebuilding it from the mod store alone would discard those entries.
    for(const auto& [id,quest]:modRuntime.stateStore().quests())
      mr->story().syncQuest(quest);
    }

  if(auto hero = wrld->player())
    activeRules->setInstanceNPC("HERO",*hero);

  if(cam) {
    fin.setEntry("game/camera");
    loadCamera(fin,*cam,wrld->player());
    if(playerlessGame())
      cam->setMarvinMode(Camera::M_Free);
    }
  else if(wrld->player())
    throw std::runtime_error("Server sessions cannot restore a local player");
  for(const auto& entry:roster) {
    auto* npc=wrld->activeActor(entry.second.body);
    if(!npc || npc->isPlayer() || npc->inTransit())
      throw std::runtime_error("Invalid saved participant body");
    }
  participantBodies=std::move(roster);
  // A restart drops all connections, but must leave already autonomous NPCs alone.
  for(auto id:connected) {
    auto& npc=*wrld->activeActor(id);
    stopInput(npc);
    if(!npc.isDown())
      npc.resumeAiRoutine();
    }
  wrld->restoreSocietyProjection(clockRate(),fin);
  if(cam)
    wrld->updateLandscape(*cam);
  wrld->updateNpcSimTiers();
  Gothic::inst().setLoadingProgress(96);
  if(auto& fn = Gothic::inst().sessionStartFn)
    fn(&fin);
  }

GameSession::~GameSession() {
  BodyController::reset("load_or_session_destroyed");
  }

void GameSession::requireSaveAllowed() const {
  if(participantBodies.empty())
    wrld->requireSinglePlayer();
  else {
    if(cam || wrld->player() || wrld->otherPlayers.size()!=inputs.size())
      throw std::runtime_error("Unbound players in server save");
    for(const auto& entry:participantBodies) {
      auto* npc=wrld->activeActor(entry.second.body);
      if(!npc || npc->inTransit())
        throw std::runtime_error("Unavailable participant body");
      }
    for(const auto& entry:inputs) {
      const auto& input=*entry.second;
      const auto it=participantBodies.find(input.participant);
      auto* npc=wrld->player(input.slot);
      if(it==participantBodies.end() || !npc || !npc->isPlayer() || npc->entityId()!=input.body ||
         it->second.body!=input.body || it->second.party!=input.party)
        throw std::runtime_error("Invalid player binding in server save");
      }
    }
  // The departure checkpoint exists only in memory until the landing commits.
  if(!portalBackup.empty())
    throw std::runtime_error("Wait for portal arrival before saving");
  }

void GameSession::save(Serialize &fout, std::string_view name, const Pixmap& screen) {
  requireSaveAllowed();
  saveState(fout,name,&screen);
  }

void GameSession::saveState(Serialize& fout,std::string_view name,const Pixmap* screen) {
  SaveGameHeader hdr;
  hdr.version   = Serialize::Current;
  hdr.name      = name;
  // The slot shows the hero's side. game/session retains the coordinate frame.
  hdr.world     = wrld->storyWorld();
  {
  time_t now = std::time(nullptr);
  tm*    tp  = std::localtime(&now);
  hdr.pcTime = *tp;
  }
  hdr.wrldTime  = wrldTime;
  hdr.playTime  = ticks;
  hdr.isGothic2 = 2;

  auto* mrSave = dynamic_cast<modkit::ModGameRules*>(activeRules.get());
  const bool hasStockStory = (mrSave != nullptr && mrSave->storyPrograms() != nullptr && mrSave->storyPrograms()->isLoaded());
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

  if(screen) {
    fout.setEntry("preview.jpg");
    fout.write(std::tie(*screen,"jpg"));
    }

  fout.setEntry("game/session");
  fout.write(ticks,wrldTime,wrldTimePart,wrld->name());
  HeroStorage::writeRoster(fout,participantBodies,*wrld);

  if(hasStockStory) {
    fout.setEntry(OwnSymbols::SaveEntry);
    mrSave->storyPrograms()->saveDirectorSymbols(fout);
    }

  fout.setEntry("game/modkit-ids");
  modIds.save(fout);

  WorldEntities::saveRequirements(fout,requiredPackages);
  modRuntime.save(fout);

  fout.setEntry("game/camera");
  saveCamera(fout,cam ? cam->saveState() : Camera::SaveState{});
  Gothic::inst().setLoadingProgress(5);

  for(const auto& i:visitedWorlds)
    i.save(fout);
  Gothic::inst().setLoadingProgress(25);

  wrld->saveSnapshot(fout);
  wrld->saveSocietyProjection(fout);
  syncActiveWorldWaterOverrides();
  saveWaterOverrides(fout);
  Gothic::inst().setLoadingProgress(60);

  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded()) {
      fout.setEntry("game/perc");
      mr->savePerc(fout);

      fout.setEntry("game/quests");
      mr->saveQuests(fout);

      fout.setEntry(ScriptVars::StateEntry);
      sp->saveRuntimeState(fout);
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

void GameSession::initRpg(std::unique_ptr<GameRules> customRules, Serialize* archive) {
  const bool stockStory = (!archive || !customRules) && !Gothic::inst().isStandaloneGame();
  activeRules = customRules ? std::move(customRules) : makeGothicModRules();
  if(archive) {
    checkPackages(*archive);
    if(!archive->setEntry("game/modkit-ids") || !modIds.load(*archive))
      throw std::runtime_error("Missing or invalid game/modkit-ids");
    }

  // Bind NPC and item records, dialogue and combat before constructing World.
  initMods();
  auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get());
  if(!stockStory || !mr)
    return;
  initGothicStoryPrograms(*mr);
  if(archive) {
    if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded()) {
      if(!archive->setEntry(OwnSymbols::SaveEntry) || !sp->loadDirectorSymbols(*archive))
        throw std::runtime_error("Invalid director state in save");
      }
    }
  }

void GameSession::initMods() {
  requiredPackages=activeRequirements();
  const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
  const auto root    = modkit::activeModsRoot(cliMods);

  std::vector<std::string> warnings;
  std::string err;
  bool ok = false;
  std::filesystem::path gamePkgDir;
  if(Gothic::inst().isStandaloneGame()) {
    gamePkgDir = Gothic::inst().standaloneGameDir();
    } else {
    std::error_code ec;
    if(std::filesystem::is_regular_file(Resources::baseDir() / "mod.json", ec))
      gamePkgDir = Resources::baseDir();
    }
  if(!gamePkgDir.empty()) {
    ok = modRuntime.loadGamePackage(gamePkgDir, root, modRegistry, false, warnings, err);
    if(!ok)
      Log::e("Modkit game package load failed (", gamePkgDir.string(), "): ", err);
    } else {
    ok = modRuntime.loadFromDirectory(root, modRegistry, warnings, err);
    if(!ok)
      Log::e("Modkit load failed (", root.string(), "): ", err);
    }
  if(!ok) throw std::runtime_error(err);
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
      wireModAdapter(adapter, wrld.get());
      std::vector<modkit::ModDialogChoice> modChoices;
      modRuntime.collectDialogChoices(adapter, npc.entityId(), modkit::dialogNpcSymbol(npc), important, modChoices);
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
      wireModAdapter(adapter, wrld.get());
      const modkit::EntityId heroId = adapter.heroId();
      auto matches = modRegistry.resolveTriggers(fnName);
      if(matches.empty()) {
        if(fnName.find(':')==std::string_view::npos && modRuntime.hasTriggerFireHook()) {
          modkit::TriggerFireHookInput in;
          in.hero        = heroId;
          in.handler     = std::string(fnName);
          in.world       = std::string(wrld->storyWorld());
          (void)modRuntime.evaluateTriggerFire(adapter, in);
          }
        return;
        }
      const int32_t heroGuild = wrld->player() ? int32_t(wrld->player()->guild()) : 0;
      modkit::RpgStoryRuntime::TriggerEnterGuard beforeTrigger;
      if(modRuntime.hasTriggerFireHook()) {
        beforeTrigger = [this, &adapter, heroId](const modkit::TriggerDef& trig) {
          modkit::TriggerFireHookInput in;
          in.hero        = heroId;
          in.triggerId   = trig.id;
          in.handler     = trig.handler;
          in.world       = std::string(wrld->storyWorld());
          const auto hr  = modRuntime.evaluateTriggerFire(adapter, in);
          return !(hr.cancel || hr.handled);
          };
        }
      mr->story().fireWorldTrigger(
        fnName, wrld->storyWorld(), adapter, heroGuild, {},
        [this, &adapter](const modkit::QuestRuntimeState& q, std::string_view entry) {
          modRuntime.dispatchQuestChanged(adapter, q, entry);
          },
        0, {},
        [&adapter](std::string_view nestedFn) {
          adapter.fireTrigger(nestedFn);
          },
        [this, &adapter](modkit::EntityId ent, int32_t) {
          modRuntime.checkLevelUp(adapter, ent);
          },
        beforeTrigger, [this, &adapter](int32_t next) { modRuntime.advanceStoryChapter(adapter, next); });
      });
    mr->setDocumentSink([this](Npc&, const modkit::DocumentOpenSpec& spec) {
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
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(modRuntime.hasCombatFormulaHook()) {
      mr->setCombatFormulaCallback([this](const modkit::CombatFormulaInput& in) {
        if(!modRuntime.hasCombatFormulaHook() || wrld == nullptr)
          return modkit::CombatFormulaResult{};
        modkit::RealWorldAdapter adapter(*wrld);
        wireModAdapter(adapter, wrld.get());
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
        wireModAdapter(adapter, wrld.get());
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
        wireModAdapter(adapter, wrld.get());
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
        wireModAdapter(adapter, wrld.get());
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
  WorldEntities::Requirements staged;
  try {
    staged=activeRequirements();
    Gothic::inst().refreshModStackDirs(/*includeContentLayers=*/false);
    }
  catch(const std::exception& e) {
    report=e.what();
    return false;
    }

  const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
  const auto root    = modkit::activeModsRoot(cliMods);

  std::vector<std::string> warnings;
  const bool ok = modRuntime.reloadData(modRegistry, root, warnings, report);
  for(const auto& w : warnings)
    Log::i("[modkit] reload warning: ", w);
  if(!ok)
    return false;

  requiredPackages=std::move(staged);
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    mr->setContentRegistry(&modRegistry);
    mr->setModHost(&modRuntime);
    mr->setModStateStore(&modRuntime.stateStore());
    mr->story().syncAllQuests(modRuntime.stateStore());
    mr->syncStockRoutineIds();
    }
  syncModRuleCallbacks();
  if(wrld != nullptr) {
    syncActiveWorldWaterOverrides();
    wrld->hydrateWaterVolumes();
    applyWaterOverridesForWorld(*wrld);
    wrld->refreshAiStateStatus();
    wrld->syncModBindings();
    modkit::RealWorldAdapter adapter(*wrld);
    wireModAdapter(adapter, wrld.get());
    modRuntime.syncStatusDefs(adapter);
    }
  Gothic::inst().reloadGlobalDataDefinitions(/*retainLiveDefs=*/true);
  Gothic::inst().onModCatalogChanged();
  return true;
  }

bool GameSession::previewModReload(std::string& report) {
  const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
  const auto root    = modkit::activeModsRoot(cliMods);
  auto preview = modRuntime.previewReload(modRegistry, root);
  // reloadModData() checks the component dependencies before it asks the host.
  try {
    (void)activeRequirements();
    }
  catch(const std::exception& e) {
    preview.accepted     = false;
    preview.loaderReport = e.what();
    }
  report = preview.text();
  return true;
  }

void GameSession::setWorld(std::unique_ptr<World> &&w) {
  BodyController::reset("world_changed");
  if(wrld) {
    syncActiveWorldWaterOverrides();
    if(!isWorldKnown(wrld->name()))
      visitedWorlds.emplace_back(*wrld);
    }
  inputs.clear();
  participantBodies.clear();
  localRegionActor={};
  localRegion={};
  wrld = std::move(w);
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(auto* sp = mr->storyPrograms())
      sp->setWorld(wrld.get());
    }
  }

std::unique_ptr<World> GameSession::clearWorld() {
  BodyController::reset("world_changed");
  if(wrld) {
    syncActiveWorldWaterOverrides();
    if(!isWorldKnown(wrld->name())) {
      visitedWorlds.emplace_back(*wrld);
      }
    }
  inputs.clear();
  participantBodies.clear();
  return std::move(wrld);
  }

const WorldRegions* GameSession::worldRegions() {
  if(Resources::isStandaloneMode())
    return nullptr;
  if(!triedRegions) {
    triedRegions=true;
    try {
      regions=std::make_unique<WorldRegions>(stockRegionalNpcs,stockRegionalRoutes);
      }
    catch(const std::runtime_error& e) {
      Log::e("Shared region index unavailable: ",e.what());
      }
    }
  return regions.get();
  }

bool GameSession::allowPair(std::string_view destination,const WorldStateStorage& saved) const {
  // A parked single-region snapshot keeps the other side separate.
  if(!saved.isEmpty())
    return saved.region.frame!=nullptr;
  const auto* region=WorldRegions::find(destination);
  return region && !isWorldKnown(WorldRegions::neighbour(*region).world);
  }

std::unique_ptr<GameSession> GameSession::restorePortal(std::unique_ptr<GameSession>&& game) {
  auto backup=std::move(game->portalBackup);
  game.reset();
  Tempest::MemReader rd{backup};
  Serialize archive{rd};
  auto restored=Gothic::inst().createRpgSession(archive);
  restored->portalBlocked=true;
  Log::i("[portal] restored departure");
  return restored;
  }

bool GameSession::preparePortal(std::string_view destination) {
  const auto& saved=findStorage(destination);
  const std::string_view frame=saved.isEmpty() ? destination : std::string_view(saved.name);
  if(portalFiles.valid())
    return portalFrame==frame;
  try {
    portalFrame=frame;
    portalFiles=World::prepare(frame,allowPair(destination,saved));
    if(portalFiles.valid())
      Log::i("[portal] preparing ",portalFrame);
    }
  catch(const std::exception& e) {
    Log::e("[portal] preparation unavailable: ",e.what());
    }
  return portalFiles.valid();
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

Npc* GameSession::controlledNpc(PlayerId id) const {
  auto* npc = wrld ? wrld->player(id) : nullptr;
  return npc && !npc->isDown() && !npc->inTransit() ? npc : nullptr;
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

Camera& GameSession::camera() {
  if(!cam)
    throw std::logic_error("Server sessions have no camera");
  return *cam;
  }

bool GameSession::tick(uint64_t dt) {
  if(!cam)
    throw std::logic_error("Use advanceServer for server sessions");
  return step(dt,nullptr);
  }

uint32_t GameSession::bindInput(PlayerId id, uint32_t participant, uint32_t party) {
  if(cam || nextSource==0 || (party && !participant))
    return 0;
  auto* npc = controlledNpc(id);
  if(!npc)
    return 0;
  for(auto& entry:inputs)
    if(entry.second->slot==id || (participant && entry.second->participant==participant))
      return 0;
  // Neither a new connection nor an anonymous controller may claim another body.
  const auto body = npc->entityId();
  for(const auto& [owner,assigned]:participantBodies)
    if((owner==participant)!=(assigned.body==body))
      return 0;
  if(participant)
    participantBodies.insert_or_assign(participant,HeroStorage::Member{body,party});
  auto input = std::make_unique<Input>();
  input->slot = id;
  input->participant = participant;
  input->party = party;
  input->body = body;
  if(const auto* region=wrld->packageRegionAt(npc->position()))
    input->region=region->id;
  const auto source = nextSource++;
  inputs.emplace(source,std::move(input));
  return source;
  }

std::map<uint32_t,modkit::EntityId> GameSession::participantActors() const {
  std::map<uint32_t,modkit::EntityId> result;
  for(const auto& [id,member]:participantBodies)
    result.emplace(id,member.body);
  return result;
  }

uint32_t GameSession::reconnectInput(PlayerId slot, uint32_t participant, std::optional<uint32_t> party) {
  const auto prior = participantBodies.find(participant);
  if(!wrld || !nextSource || prior==participantBodies.end() || wrld->player(slot))
    return 0;
  for(const auto& entry:inputs)
    if(entry.second->participant==participant || entry.second->slot==slot)
      return 0;
  auto* npc = wrld->activeActor(prior->second.body);
  if(!npc || npc->isPlayer() || npc->inTransit() || !wrld->assignPlayer(slot,*npc))
    return 0;
  const auto source = bindInput(slot,participant,party.value_or(prior->second.party));
  if(!source)
    wrld->releasePlayer(slot);
  return source;
  }

bool GameSession::dispatchModEvent(uint32_t source, modkit::EntityId object, const modkit::ModEvent& event,
                                   const std::function<void(uint32_t,const modkit::ModEvent&)>& deliver) {
  const auto sender = inputs.find(source);
  if(!wrld || sender==inputs.end() || !deliver)
    return false;
  const auto& input = *sender->second;
  modkit::RealWorldAdapter adapter(*wrld);
  if(object.valid() && !adapter.entityExists(object))
    return false;
  modkit::ModHost::Participant ctx{input.participant,input.party,input.body,object,{},deliver};
  for(const auto& [route,binding]:inputs) {
    if(route!=source && (!input.party || binding->party!=input.party))
      continue;
    auto* actor = controlledNpc(binding->slot);
    if(actor && actor->entityId()==binding->body)
      ctx.routes.emplace(binding->participant,route);
    }
  if(!ctx.player || !ctx.actor.valid() || !ctx.routes.contains(ctx.player))
    return false;
  modRuntime.emitEvent(adapter,event,0,&ctx);
  return true;
  }

auto GameSession::speechInput(uint32_t source) -> Input* {
  const auto it=inputs.find(source);
  if(it==inputs.end() || !it->second->participant)
    return nullptr;
  auto& input=*it->second;
  auto* npc=controlledNpc(input.slot);
  return npc && npc->entityId()==input.body ? &input : nullptr;
  }

auto GameSession::beginNpcTurn(uint32_t source, uint64_t sequence, modkit::EntityId npc,
                               std::span<const uint32_t> listeners) -> std::optional<NpcTurn> {
  auto* input=speechInput(source);
  if(!input || input->interlocutor || sequence<=input->lastTurn)
    return {};
  auto* target=wrld->activeActor(npc);
  if(!target || target->isPlayer() || target->isDown() || target->inTransit())
    return {};
  NpcTurn turn{source,input->participant,sequence,input->body,npc,{}};
  for(auto route:listeners) {
    if(route==source || std::find(input->listeners.begin(),input->listeners.end(),route)!=input->listeners.end())
      continue;
    if(auto* witness=speechInput(route)) {
      input->listeners.push_back(route);
      turn.witnesses.push_back(witness->participant);
      }
    }
  input->lastTurn=sequence;
  input->interlocutor=npc;
  return turn;
  }

bool GameSession::npcTurnPending(uint32_t source, uint64_t sequence) const {
  const auto it=inputs.find(source);
  return it!=inputs.end() && it->second->lastTurn==sequence && it->second->interlocutor.valid();
  }

auto GameSession::finishNpcTurn(uint32_t source, uint64_t sequence, ReplyAudience audience,
                                std::span<const uint32_t> listeners) -> std::vector<uint32_t> {
  const auto it=inputs.find(source);
  if(it==inputs.end() || it->second->lastTurn!=sequence || !it->second->interlocutor)
    return {};
  auto& input=*it->second;
  const auto npc=input.interlocutor;
  input.interlocutor={};
  std::vector<uint32_t> prior;
  prior.swap(input.listeners);
  if(audience==ReplyAudience::Cancel || !speechInput(source))
    return {};
  auto* target=wrld->activeActor(npc);
  if(!target || target->isPlayer() || target->isDown() || target->inTransit())
    return {};
  std::vector<uint32_t> routes{source};
  if(audience==ReplyAudience::Audible)
    for(auto route:prior)
      if(speechInput(route) && std::find(listeners.begin(),listeners.end(),route)!=listeners.end())
        routes.push_back(route);
  return routes;
  }

bool GameSession::submitInput(uint32_t source, uint64_t stepId, const PlayerCommand& command) {
  auto it = inputs.find(source);
  if(it==inputs.end() || stepId!=inputStep || it->second->pending)
    return false;
  auto& input = *it->second;
  auto* npc = controlledNpc(input.slot);
  if(!npc || npc->entityId()!=input.body)
    return false;
  // RPG movement is digital. Reject unsupported analog values instead of speeding up.
  auto axis = [](float v) { return v==0.f || v==1.f || v==-1.f; };
  if(!axis(command.forward) || !axis(command.strafe) ||
     !(std::abs(command.turn)<=180.f && std::abs(command.pitch)<=90.f))
    return false;
  input.pending = command;
  return true;
  }

void GameSession::stopInput(Npc& npc) {
  if(!npc.isDown() && !npc.inTransit()) {
    if(npc.isParkourSkillpacksActive())
      npc.setParkourControlInput(0.f,0.f,false,npc.rotationRad());
    npc.deactivateMotionMatch(true);
    if(!npc.isInAir() && !npc.isTraversalActive() && !npc.interactive())
      npc.stopWalking();
    }
  }

bool GameSession::disconnectInput(uint32_t source) {
  auto it = inputs.find(source);
  if(it==inputs.end())
    return false;
  auto& input = *it->second;
  auto* npc = wrld->player(input.slot);
  if(npc && npc->entityId()==input.body) {
    stopInput(*npc);
    wrld->releasePlayer(input.slot);
    }
  inputs.erase(it);
  return true;
  }

void GameSession::applyInputs(uint64_t dt) {
  ++inputStep;
  for(auto& entry:inputs) {
    auto& input = *entry.second;
    auto command = input.pending.value_or(PlayerCommand{});
    input.pending.reset();
    auto* npc = controlledNpc(input.slot);
    if(npc && npc->entityId()==input.body)
      input.control.applyRemote(*npc,dt,command);
    }
  }

unsigned GameSession::advanceServer(uint64_t elapsedMs, const std::function<void()>& commands) {
  if(cam)
    throw std::logic_error("Server clock requires a server session");
  constexpr uint64_t quantum = 16;
  constexpr unsigned maxSteps = 4;
  // Only the host clock contributes time. Discard excess whole steps after a stall.
  const auto fraction = serverRemainder + elapsedMs%quantum;
  serverRemainder = fraction%quantum;
  const auto due = std::min<uint64_t>(maxSteps,elapsedMs/quantum + fraction/quantum);
  unsigned done = 0;
  while(done<due && step(quantum,&commands))
    ++done;
  return done;
  }

bool GameSession::step(uint64_t dt, const std::function<void()>* commands) {
  // A missed terrain deadline pauses the whole step, including fractional
  // time and script deadlines. Retry on the next frame without catching up.
  uint64_t installed=0;
  if(!wrld->preparePhysicsStep(dt,installed))
    return false;
  if(commands) {
    if(*commands)
      (*commands)();
    applyInputs(dt);
    }
  if(wrld->physic()->demand().enabled() && wrld->player()!=nullptr)
    wrld->physic()->demand().observe(wrld->player()->position());
  wrld->scaleTime(dt);

  // apply ztime multiplyer
  dt = dt*timeMul + timeMulFract;
  timeMulFract = dt%1000;
  dt /= 1000;

  ticks+=dt;

  uint64_t add = dt*multTime + wrldTimePart;
  wrldTimePart = add%divTime;
  wrldTime.addMilis(add/divTime);

  if(wrld->hasJoinedPass())
    updateStoryRegion();
  if(wrld->regionalGraph() && cam) {
    auto* hero=wrld->player();
    if(hero && localRegionActor!=hero->entityId()) {
      localRegionActor=hero->entityId();
      const auto* region=wrld->packageRegionAt(hero->position());
      localRegion=region ? std::string_view(region->id) : std::string_view{};
      }
    }
  if(activeRules)
    activeRules->tick(dt);
  wrld->tick(dt,installed);
  // Publish motion in this step before a save or disconnect can drop the binding.
  if(wrld->regionalGraph())
    updatePackageRegions();
  if(!portalBackup.empty()) {
    if(wrld->returningFromTeleport()) {
      Gothic::inst().startLoad("",restorePortal,true);
      return true;
      }
    if(!wrld->teleporting())
      std::vector<uint8_t>().swap(portalBackup);
    }
  if(modRuntime.hasMods() && wrld!=nullptr) {
    wrld->syncModBindingsIfNeeded();
    modkit::RealWorldAdapter adapter(*wrld);
    wireModAdapter(adapter, wrld.get());
    modRuntime.tick(adapter, dt);
    }
  // std::this_thread::sleep_for(std::chrono::milliseconds(60));

  if(commands) {
    if(exitSessionFlg || !chWorld.zen.empty())
      throw std::runtime_error("Server sessions do not support client scene transitions");
    updateAnimation(dt);
    return true;
    }

  if(exitSessionFlg) {
    exitSessionFlg = false;
    Gothic::inst().clearGame();
    Gothic::inst().onSessionExit();
    return true;
    }

  // Only keep one approach resident. Never wait for an abandoned read on a game tick.
  if(!wrld->hasJoinedAddon() && chWorld.zen.empty() && ticks>=nextPortalCheck && wrld->player() && !wrld->teleporting()) {
    nextPortalCheck=ticks+250;
    if(portalBlocked && wrld->nearbyPortal(wrld->player()->position(),200.f).empty())
      portalBlocked=false;
    const auto target=wrld->nearbyPortal(wrld->player()->position(),portalFiles.valid() ? 4500.f : 3000.f);
    const auto* layout=target.empty() ? nullptr : worldRegions();
    const auto* route=layout ? layout->portal(wrld->storyWorld(),target) : nullptr;
    if(!portalFiles.valid()) {
      if(route) preparePortal(route->to);
      }
    else if(!route && portalFiles.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
      portalFiles={};
      portalFrame.clear();
      }
    }

  if(!chWorld.zen.empty()) {
    try {
      if(!participantBodies.empty())
        throw std::runtime_error("Server participants cannot transfer between worlds");
      wrld->requireSinglePlayer();
      }
    catch(const std::runtime_error& e) {
      Log::e(e.what());
      chWorld.zen.clear();
      return true;
      }
    for(auto& c:chWorld.zen)
      c = GothicText::asciiLower(c);
    size_t beg = chWorld.zen.find_last_of("/\\");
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

      const auto* layout=chWorld.wp.empty() ? nullptr : worldRegions();
      const auto* route=layout ? layout->portal(wrld->storyWorld(),w) : nullptr;
      if(route && route->entry==chWorld.wp && portalBlocked) {
        chWorld={};
        return true;
        }
      const bool portal=route && route->entry==chWorld.wp && preparePortal(route->to);
      if(portal)
        chWorld.zen=route->to;
      Gothic::inst().startLoad(name,[this,portal](std::unique_ptr<GameSession>&& game){
        auto request=std::move(chWorld);
        chWorld={};
        auto files=std::move(portalFiles);
        portalFrame.clear();
        std::shared_ptr<PreparedWorld> prepared;
        if(portal) {
          try {
            prepared=files.get();
            // The local teleport fallback cannot return across coordinate frames.
            // Retain a session checkpoint only until the landing is committed.
            Tempest::MemWriter writer{portalBackup};
            Serialize archive{writer};
            saveState(archive,"Portal",nullptr);
            }
          catch(const std::exception& e) {
            // The old region is still intact. No leave or entry hooks have fired.
            portalBackup.clear();
            portalBlocked=true;
            Log::e("[portal] cannot prepare destination: ",e.what());
            return std::move(game);
            }
          }
        try {
          return implChangeWorld(std::move(game),request.zen,request.wp,std::move(prepared));
          }
        catch(const std::exception& e) {
          if(!portal) throw;
          Log::e("[portal] destination failed: ",e.what());
          return restorePortal(std::move(game));
          }
        },portal);
      }
    }
  return true;
  }

void GameSession::setTimeMultiplyer(float t) {
  timeMul = uint64_t(t*1000);
  }

auto GameSession::implChangeWorld(std::unique_ptr<GameSession>&& game,
                                  std::string_view world, std::string_view wayPoint,
                                  std::shared_ptr<PreparedWorld> prepared) -> std::unique_ptr<GameSession> {
  size_t           cut = world.find_last_of("/\\");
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
  if(wrld != nullptr)
    leaveStoryWorld(w,wayPoint);
  HeroStorage hdata;
  if(auto hero = wrld->player())
    hdata.save(*hero);
  clearWorld();
  if(LoadProbe::enabled()) {
    size_t stored = 0;
    for(auto& i:visitedWorlds)
      stored += i.storedBytes();
    LoadProbe::mark("change_store_old",LoadProbe::msSince(probeT),"stored_bytes="+std::to_string(stored));
    }

  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    if(auto* sp = mr->storyPrograms())
      sp->resetVarPointers();
    }

  const auto* destination=WorldRegions::find(w);
  const bool toAddon=WorldRegions::isAddon(w);
  const WorldStateStorage& wss = findStorage(w);
  // Update world name for non-empty wss in case we have a mixed-case world name - otherwise wss is empty for already visited world
  if(!wss.isEmpty())
    w = wss.name;

  auto loadProgress = [](int v) {
    Gothic::inst().setLoadingProgress(v);
    };

  const bool portal=bool(prepared);
  auto ret=std::make_unique<World>(*this,*activeRules,w,wss.isEmpty(),loadProgress,allowPair(w,wss),std::move(prepared),
                                   wss.isEmpty() ? !isWorldKnown(WorldRegions::addon().world) : wss.region.addon);
  setWorld(std::move(ret));

  probeT = LoadProbe::now();
  if(!wss.isEmpty())
    wss.restore(*wrld);
  applyWaterOverridesForWorld(*wrld);
  if(LoadProbe::enabled())
    LoadProbe::mark("change_restore_state",LoadProbe::msSince(probeT),"bytes="+std::to_string(wss.storedBytes()));

  // Hero placement uses the frame's waypoint namespace. Entry scripts keep the original name.
  const auto target=wrld->portalTarget(destination,wayPoint);
  const auto* landing=portal ? wrld->findPoint(target,false) : nullptr;
  if(portal && !landing)
    throw std::runtime_error("Portal arrival point missing: "+target);
  hdata.putToWorld(*wrld,target);
  if(auto hero = wrld->player())
    activeRules->setInstanceNPC("HERO",*hero);

  probeT = LoadProbe::now();
  bool firstVisit=wss.isEmpty();
  if(wrld->hasJoinedPass() && !wss.isEmpty() && (destination || (toAddon && wrld->hasJoinedAddon()))) {
    firstVisit=wrld->enterRegion(destination!=WorldRegions::find(wrld->name()),toAddon);
    if(toAddon && firstVisit)
      modkit::RpgWorldStartup::enterAddon(*wrld);
    }
  initScripts(wss.isEmpty(), wayPoint, firstVisit);
  if(LoadProbe::enabled())
    LoadProbe::mark("scripts_startup",LoadProbe::msSince(probeT),
                    "first="+std::to_string(wss.isEmpty())+" npcs="+std::to_string(wrld->npcCount()));
  probeT = LoadProbe::now();
  wrld->triggerOnStart(firstVisit);
  if(LoadProbe::enabled())
    LoadProbe::mark("trigger_start",LoadProbe::msSince(probeT));

  for(auto& i:visitedWorlds)
    if(i.compareName(wrld->name())){
      i = std::move(visitedWorlds.back());
      visitedWorlds.pop_back();
      break;
      }

  resetWorldCamera(*cam,*wrld);
  wrld->updateLandscape(*cam);
  wrld->updateNpcSimTiers();
  if(landing) {
    // Prime the startup collision window before switching to the asynchronous
    // teleport gate. It owns the hero until the near view and floor are ready.
    uint64_t installed=0;
    if(!wrld->preparePhysicsStep(0,installed) || !wrld->teleportPlayer(*landing))
      throw std::runtime_error("Cannot begin portal arrival at "+target);
    Log::i("[portal] arriving ",target);
    }
  if(LoadProbe::enabled())
    LoadProbe::mark("change_end");
  Log::i("Done loading world[",world,"]");
  return std::move(game);
  }

const WorldStateStorage& GameSession::findStorage(std::string_view name) {
  for(auto& i:visitedWorlds)
    if(i.owns(name))
      return i;
  static WorldStateStorage wss;
  return wss;
  }

void GameSession::updateAnimation(uint64_t dt) {
  if(wrld)
    wrld->updateAnimation(dt);
  }

std::vector<DlgChoice> GameSession::updateDialog(const DlgChoice &dlg, Npc& player, Npc& npc) {
  if(dlg.handle != nullptr) {
    if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
      if(auto* sp = mr->storyPrograms(); sp != nullptr && sp->isLoaded())
        return sp->updateDialog(dlg, player, npc);
      }
    }
  std::vector<::DlgChoice> ret;
  if(dlg.handle == nullptr && wrld != nullptr && dlg.external.rfind("modkit:", 0) == 0 && modRuntime.hasMods()) {
    modkit::RealWorldAdapter adapter(*wrld);
    wireModAdapter(adapter, wrld.get());
    std::vector<modkit::ModDialogChoice> sub;
    modRuntime.collectDialogSubChoices(adapter, std::string_view(dlg.external).substr(7),
                                       player.entityId(), npc.entityId(), modkit::dialogNpcSymbol(npc), sub);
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

DlgExecResult GameSession::dialogExec(const DlgChoice &dlg, Npc& player, Npc& npc) {
  if(wrld == nullptr)
    return {};
  DlgExecResult out;
  if(dlg.handle != nullptr) {
    auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get());
    auto* sp = mr != nullptr ? mr->storyPrograms() : nullptr;
    if(sp == nullptr || !sp->isLoaded())
      return {};
    out = sp->execDialog(dlg, player, npc);
    }
  else {
    if(&player != &npc)
      player.stopAnim("");
    if(dlg.external.rfind("modkit:", 0) == 0) {
      modkit::RealWorldAdapter adapter(*wrld);
      wireModAdapter(adapter, wrld.get());
      const auto hr = modRuntime.execDialogResult(adapter, std::string_view(dlg.external).substr(7),
                                                  player.entityId(), npc.entityId(), modkit::dialogNpcSymbol(npc));
      out.openTrade = hr.openTrade;
      auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get());
      if(out.openTrade && !modRegistry.trades().empty() && mr &&
         (!mr->storyPrograms() || !mr->storyPrograms()->isLoaded())) {
        auto& store = modRuntime.stateStore();
        const auto chapter = mr->storyChapterValue();
        if(const auto* arch = modRegistry.findNpcByRuntimeId(npc.instanceSymbol())) {
          for(const auto* trade : modRegistry.tradesForTrader(arch->id))
            modkit::RpgTradeInventory::apply(npc, *trade, chapter, &store, nullptr);
          }
        }
      out.endDialog = hr.endDialog;
      }
    else if(Gothic::inst().dialogExtraExecFn) {
      Gothic::inst().dialogExtraExecFn(dlg, player, npc);
      }
    }
  Gothic::inst().onDialogChosen(dlg, player, npc);
  return out;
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
    if(i.owns(name))
      return true;
  return false;
  }

void GameSession::leaveStoryWorld(std::string_view next, std::string_view waypoint) {
  prevWorldName = std::string(wrld->storyWorld());
  if(modRuntime.hasWorldLeaveHook()) {
    modkit::RealWorldAdapter adapter(*wrld);
    wireModAdapter(adapter, wrld.get());
    modkit::WorldLeaveHookInput leaveIn;
    leaveIn.hero    = adapter.heroId();
    leaveIn.worldId = std::string(wrld->storyWorld());
    const auto dotPos = leaveIn.worldId.rfind('.');
    leaveIn.worldStem = (dotPos == std::string::npos) ? leaveIn.worldId : leaveIn.worldId.substr(0, dotPos);
    for(char& c : leaveIn.worldStem)
      c = GothicText::asciiUpper(c);
    leaveIn.nextWorld = std::string(next);
    leaveIn.waypoint  = std::string(waypoint);
    modRuntime.evaluateWorldLeave(adapter, leaveIn);
    }
  }

void GameSession::enterStoryWorld(bool firstTime, std::string_view entryWaypoint) {
  auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get());
  if(!mr || !modRuntime.hasWorldEnterHook())
    return;
  auto* sp = mr->storyPrograms();
  const auto wname = wrld->storyWorld();
  const auto name = wname.substr(0,wname.rfind('.'));
  modkit::RealWorldAdapter adapter(*wrld);
  wireModAdapter(adapter, wrld.get());
  modkit::WorldEnterHookInput enterIn;
  enterIn.hero      = adapter.heroId();
  enterIn.worldId   = std::string(wname);
  enterIn.worldStem = std::string(name);
  for(char& c : enterIn.worldStem)
    c = GothicText::asciiUpper(c);
  enterIn.prevWorld = prevWorldName;
  if(!entryWaypoint.empty())
    enterIn.waypoint = std::string(entryWaypoint);
  else
    enterIn.waypoint = wrld->startPoint().name;
  enterIn.firstTime = firstTime;
  enterIn.chapter   = mr->storyChapterValue();
  enterIn.heroGuild = wrld->player() ? int32_t(wrld->player()->guild()) : 0;
  (void)modRuntime.evaluateWorldEnter(adapter, enterIn);
  if(sp != nullptr && sp->isLoaded()) {
    // Keep declarative trigger conditions in sync with B_ENTER_*.
    if(wrld->hasJoinedPass())
      if(auto level=sp->globalInt("CURRENTLEVEL"))
        mr->story().setStoryFlag("CURRENTLEVEL",*level);
    sp->initNpcGlobals();
    }
  }

void GameSession::emitCrossing(modkit::EntityId actor, std::string_view from, std::string_view to, const Input* input) {
  modkit::RealWorldAdapter adapter(*wrld);
  wireModAdapter(adapter,wrld.get());
  // Automatic crossings have no client request or notification route.
  modkit::ModHost::Participant sender{input ? input->participant : 0,input ? input->party : 0,actor,{},{},{}};
  modkit::ModEvent event{"modkit:region_exit",{{"entity",int64_t(actor.raw)},
                                              {"prev_region",std::string(from)},{"next_region",std::string(to)}}};
  modRuntime.emitEvent(adapter,event,0,input ? &sender : nullptr);
  event.name="modkit:region_enter";
  modRuntime.emitEvent(adapter,event,0,input ? &sender : nullptr);
  }

void GameSession::updatePackageRegions() {
  auto observe = [&](Npc& actor, std::string_view& current, const Input* input) {
    const auto* region=wrld->packageRegionAt(actor.position());
    if(!region || current==region->id)
      return; // Hold the previous region across gaps in the graph.
    const auto previous=current;
    current=region->id;
    if(!previous.empty())
      emitCrossing(actor.entityId(),previous,current,input);
    };
  if(cam) {
    auto* hero=wrld->player();
    if(hero && hero->entityId()==localRegionActor && !hero->inTransit() && !wrld->teleporting())
      observe(*hero,localRegion,nullptr);
    return;
    }
  for(auto& [source,input]:inputs) {
    auto* actor=controlledNpc(input->slot);
    if(input->participant && actor && actor->entityId()==input->body)
      observe(*actor,input->region,input.get());
    }
  }

void GameSession::updateStoryRegion() {
  auto* hero=wrld->player();
  if(!hero || hero->inTransit() || wrld->teleporting())
    return;
  const auto next=wrld->storyWorldAt(hero->position());
  const auto previous=wrld->storyWorld();
  if(next==previous)
    return;
  const auto pos=WorldRegions::find(wrld->name())->toGlobal(hero->position());
  const bool swimming=hero->isSwim() || hero->isInWater();
  const auto* portal=swimming ? nullptr : wrld->regionLayout()->portal(wrld->storyWorld(),next);
  auto waypoint=portal ? std::string_view(portal->entry) : wrld->regionLayout()->entryAt(pos,next,wrld->hasJoinedMine());
  if(swimming && (wrld->inAddon() || WorldRegions::isAddon(next)))
    waypoint="OCEAN";
  if(waypoint.empty())
    if(auto* near=wrld->findWayPoint(hero->position()))
      waypoint=near->name;
  leaveStoryWorld(next,waypoint);
  const bool first=wrld->enterRegion(next!=wrld->name(),WorldRegions::isAddon(next));
  if(first && wrld->inAddon())
    modkit::RpgWorldStartup::enterAddon(*wrld);
  enterStoryWorld(first,waypoint);
  wrld->triggerOnStart(first);
  emitCrossing(hero->entityId(),previous,next,nullptr);
  if(LoadProbe::enabled())
    Log::i("[region-stream] story=",std::string(next)," first=",int(first)," entry=",std::string(waypoint));
  }

void GameSession::initScripts(bool firstTime, std::string_view entryWaypoint, bool firstRegionVisit) {
  LoadProbe::Startup::Scope probe(LoadProbe::Startup::Script,true);
  LoadProbe::Startup::Detail::Scope script("script_phase");
  auto wname = wrld->name();
  if(auto* mr = dynamic_cast<modkit::ModGameRules*>(activeRules.get())) {
    mr->applyWorldNavTolerances(wname);
    if(firstTime)
      mr->startupFloor().begin(wrld.get());
    const int32_t chapter   = mr->storyChapterValue();
    const int32_t heroGuild = wrld->player() ? int32_t(wrld->player()->guild()) : 0;
    auto res = modkit::RpgWorldStartup::run(
      *wrld, modRegistry, wrld->name(), firstTime, &mr->startupFloor(), startupFlags(modRuntime.stateStore()), chapter, heroGuild);
    auto* sp = mr->storyPrograms();
    if(sp != nullptr && sp->isLoaded())
      sp->initNpcGlobals();
    enterStoryWorld(firstTime || firstRegionVisit, entryWaypoint);
    script.stop();
    LoadProbe::Startup::Scope placementProbe(LoadProbe::Startup::NpcPlacement);
    LoadProbe::Startup::Detail::Scope placement("placement_phase");
    wrld->resetPositionToTA(!firstTime);
    modkit::RpgWorldStartup::applyOverrides(*wrld, res);
    placement.stop();
    mr->startupFloor().end();
    if(firstTime && LoadProbe::enabled())
      wrld->logStartupFloorDigest();
    } else {
    script.stop();
    wrld->resetPositionToTA(!firstTime);
    }
  }

std::string GameSession::canonicalWorldKey(std::string_view worldRef) const {
  return modkit::canonicalWorldKey(modRegistry, worldRef);
  }

const modkit::WaterOverrideState* GameSession::findWaterOverrides(std::string_view worldRef) const {
  const std::string key = canonicalWorldKey(worldRef);
  if(key.empty())
    return nullptr;
  if(const auto it = waterOverrides.find(key); it != waterOverrides.end())
    return &it->second;
  return nullptr;
  }

bool GameSession::setWaterBodyOverride(std::string_view worldRef, const modkit::WaterBodyOverride& ov) {
  const std::string key = canonicalWorldKey(worldRef);
  if(key.empty() || ov.id.empty())
    return false;
  if(ov.reset)
    return resetWaterBodyOverride(key, ov.id);
  if(!ov.persistent)
    return clearWaterBodyOverride(key, ov.id);

  auto& state = waterOverrides[key];
  for(auto& existing : state.bodies) {
    if(existing.id == ov.id) {
      // Keep existing.reset intact so resetBody runs before merging any partial fields on re-entry.
      existing.persistent = true;
      if(ov.hasLevel)     { existing.hasLevel = true; existing.level = ov.level; }
      if(ov.hasViscosity) { existing.hasViscosity = true; existing.viscosity = ov.viscosity; }
      if(ov.hasFlow)      { existing.hasFlow = true; existing.flow = ov.flow; }
      return true;
      }
    }
  modkit::WaterBodyOverride copy = ov;
  copy.reset      = false;
  copy.persistent = true;
  state.bodies.push_back(std::move(copy));
  return true;
  }

bool GameSession::setWaterPortOverride(std::string_view worldRef, const modkit::WaterPortOverride& ov) {
  const std::string key = canonicalWorldKey(worldRef);
  if(key.empty() || ov.id.empty())
    return false;
  if(!ov.persistent) {
    auto it = waterOverrides.find(key);
    if(it == waterOverrides.end())
      return true;
    auto& ports = it->second.ports;
    ports.erase(std::remove_if(ports.begin(), ports.end(), [&](const modkit::WaterPortOverride& p) {
      return p.id == ov.id && p.isSink == ov.isSink;
      }), ports.end());
    if(it->second.empty())
      waterOverrides.erase(it);
    return true;
    }

  auto& state = waterOverrides[key];
  for(auto& existing : state.ports) {
    if(existing.id == ov.id && existing.isSink == ov.isSink) {
      existing.persistent = true;
      if(ov.hasEnabled) { existing.hasEnabled = true; existing.enabled = ov.enabled; }
      if(ov.hasRate)    { existing.hasRate = true; existing.rate = ov.rate; }
      if(ov.hasFlow)    { existing.hasFlow = true; existing.flow = ov.flow; }
      if(ov.hasRadius)  { existing.hasRadius = true; existing.radius = ov.radius; }
      return true;
      }
    }
  modkit::WaterPortOverride copy = ov;
  copy.persistent = true;
  state.ports.push_back(std::move(copy));
  return true;
  }

bool GameSession::resetWaterBodyOverride(std::string_view worldRef, std::string_view bodyId) {
  const std::string key = canonicalWorldKey(worldRef);
  if(key.empty() || bodyId.empty())
    return false;
  auto& state = waterOverrides[key];
  for(auto& existing : state.bodies) {
    if(existing.id == bodyId) {
      existing.hasLevel     = false;
      existing.level        = 0.f;
      existing.hasViscosity = false;
      existing.viscosity    = 1.f;
      existing.hasFlow      = false;
      existing.flow         = modkit::Vec3f{};
      existing.persistent   = false;
      existing.reset        = true;
      return true;
      }
    }
  modkit::WaterBodyOverride tombstone;
  tombstone.id    = std::string(bodyId);
  tombstone.reset = true;
  state.bodies.push_back(std::move(tombstone));
  return true;
  }

bool GameSession::clearWaterBodyOverride(std::string_view worldRef, std::string_view bodyId) {
  const std::string key = canonicalWorldKey(worldRef);
  if(key.empty() || bodyId.empty())
    return false;
  auto it = waterOverrides.find(key);
  if(it == waterOverrides.end())
    return true;
  auto& bodies = it->second.bodies;
  bodies.erase(std::remove_if(bodies.begin(), bodies.end(), [&](const modkit::WaterBodyOverride& b) {
    return b.id == bodyId;
    }), bodies.end());
  if(it->second.empty())
    waterOverrides.erase(it);
  return true;
  }

void GameSession::syncActiveWorldWaterOverrides() {
  if(wrld == nullptr)
    return;
  for(uint32_t tag=0;tag<wrld->waterOwnerCount();++tag) {
    const auto key=canonicalWorldKey(wrld->waterOwnerWorld(tag));
    if(key.empty())
      continue;
    auto state=wrld->exportPersistentWaterState(tag);
    if(state.empty())
      waterOverrides.erase(key);
    else
      waterOverrides[key]=std::move(state);
    }
  }

void GameSession::applyWaterOverridesForWorld(World& world) const {
  for(uint32_t tag=0;tag<world.waterOwnerCount();++tag) {
    const auto* state=findWaterOverrides(world.waterOwnerWorld(tag));
    if(!state)
      continue;
    const float dy=world.waterOwnerShift(tag).y;
    if(dy==0.f) {
      world.applyWaterOverrides(*state,tag);
      continue;
      }
    auto shifted=*state;
    for(auto& b:shifted.bodies)
      if(b.hasLevel)
        b.level+=dy;
    world.applyWaterOverrides(shifted,tag);
    }
  }

void GameSession::saveWaterOverrides(SaveArchive& fout) const {
  if(waterOverrides.empty())
    return;
  fout.setEntry("game/water-overrides");
  fout.write(uint32_t(0x314F5747u), uint16_t(1u), uint32_t(waterOverrides.size())); // "GWO1", schema 1
  for(const auto& [worldKey, state] : waterOverrides) {
    fout.write(worldKey, uint32_t(state.bodies.size()));
    for(const auto& b : state.bodies) {
      fout.write(b.id, b.hasLevel, b.level, b.hasViscosity, b.viscosity,
                 b.hasFlow, Tempest::Vec3(b.flow.x, b.flow.y, b.flow.z),
                 b.persistent, b.reset);
      }
    fout.write(uint32_t(state.ports.size()));
    for(const auto& p : state.ports) {
      fout.write(p.id, p.isSink, p.hasEnabled, p.enabled, p.hasRate, p.rate,
                 p.hasFlow, Tempest::Vec3(p.flow.x, p.flow.y, p.flow.z),
                 p.hasRadius, p.radius, p.persistent);
      }
    }
  }

void GameSession::loadWaterOverrides(SaveArchive& fin) {
  waterOverrides.clear();
  if(!fin.setEntry("game/water-overrides"))
    return;
  try {
    constexpr size_t   kMaxWaterPortsPerWorld = modkit::kMaxWaterSourcesPerWorld + modkit::kMaxWaterSinksPerWorld;
    constexpr size_t   kMaxAggWaterBodies     = 4096u;
    constexpr size_t   kMaxAggWaterPorts      = 8192u;
    constexpr size_t   kMaxWaterIdLen         = modkit::kMaxWaterIdLength;
    constexpr uint64_t kMaxWaterEntryBytes    = 4ull * 1024ull * 1024ull;
    constexpr uint64_t kMinWorldHeaderBytes   = 12ull; // empty worldKey(4) + bodyCount(4) + portCount(4)
    constexpr uint64_t kMinBodyRecordBytes    = 29ull; // id(4) + bool(1)*5 + float(4)*2 + vec3(12)
    constexpr uint64_t kMinPortRecordBytes    = 31ull; // id(4) + bool(1)*7 + float(4)*2 + vec3(12)

    if(fin.remainingBytes() > kMaxWaterEntryBytes) {
      Tempest::Log::e("water overrides load: entry exceeds budget");
      return;
      }

    auto readBoundedStr = [&](std::string& out, size_t maxLen) -> bool {
      uint32_t sz = 0;
      fin.read(sz);
      if(size_t(sz) > maxLen || uint64_t(sz) > fin.remainingBytes())
        return false;
      out.resize(sz);
      if(sz > 0)
        fin.readBytes(&out[0], sz);
      return true;
      };

    uint32_t magic = 0;
    uint16_t schema = 0;
    uint32_t worldCount = 0;
    fin.read(magic, schema, worldCount);
    if(magic != 0x314F5747u || schema != 1u)
      return;

    std::map<std::string, bool, std::less<>> knownWorlds;
    for(const auto& [wid, wdef] : modRegistry.worlds()) {
      (void)wid;
      if(const std::string k = canonicalWorldKey(wdef.id); !k.empty())
        knownWorlds.emplace(k, true);
      }

    if(size_t(worldCount) > knownWorlds.size() ||
       uint64_t(worldCount) * kMinWorldHeaderBytes > fin.remainingBytes()) {
      Tempest::Log::e("water overrides load: invalid world count");
      waterOverrides.clear();
      return;
      }

    size_t totalBodies = 0;
    size_t totalPorts  = 0;
    for(uint32_t wi = 0; wi < worldCount; ++wi) {
      std::string worldKey;
      if(!readBoundedStr(worldKey, kMaxWaterIdLen) || worldKey.empty()) {
        Tempest::Log::e("water overrides load: invalid world key");
        waterOverrides.clear();
        return;
        }
      if(knownWorlds.find(worldKey) == knownWorlds.end() || waterOverrides.find(worldKey) != waterOverrides.end()) {
        Tempest::Log::e("water overrides load: unknown or duplicate world key");
        waterOverrides.clear();
        return;
        }

      uint32_t bodyCount = 0;
      fin.read(bodyCount);
      if(size_t(bodyCount) > modkit::kMaxWaterBodiesPerWorld ||
         size_t(bodyCount) > kMaxAggWaterBodies - totalBodies ||
         uint64_t(bodyCount) * kMinBodyRecordBytes > fin.remainingBytes()) {
        Tempest::Log::e("water overrides load: invalid body count");
        waterOverrides.clear();
        return;
        }
      modkit::WaterOverrideState state;
      state.bodies.reserve(bodyCount);
      for(uint32_t bi = 0; bi < bodyCount; ++bi) {
        modkit::WaterBodyOverride b;
        Tempest::Vec3 fl{};
        if(!readBoundedStr(b.id, kMaxWaterIdLen) || b.id.empty()) {
          Tempest::Log::e("water overrides load: invalid body id");
          waterOverrides.clear();
          return;
          }
        fin.read(b.hasLevel, b.level, b.hasViscosity, b.viscosity,
                 b.hasFlow, fl, b.persistent, b.reset);
        b.flow = modkit::Vec3f{fl.x, fl.y, fl.z};
        state.bodies.push_back(std::move(b));
        }
      totalBodies += bodyCount;

      uint32_t portCount = 0;
      fin.read(portCount);
      if(size_t(portCount) > kMaxWaterPortsPerWorld ||
         size_t(portCount) > kMaxAggWaterPorts - totalPorts ||
         uint64_t(portCount) * kMinPortRecordBytes > fin.remainingBytes()) {
        Tempest::Log::e("water overrides load: invalid port count");
        waterOverrides.clear();
        return;
        }
      state.ports.reserve(portCount);
      for(uint32_t pi = 0; pi < portCount; ++pi) {
        modkit::WaterPortOverride p;
        Tempest::Vec3 fl{};
        if(!readBoundedStr(p.id, kMaxWaterIdLen) || p.id.empty()) {
          Tempest::Log::e("water overrides load: invalid port id");
          waterOverrides.clear();
          return;
          }
        fin.read(p.isSink, p.hasEnabled, p.enabled, p.hasRate, p.rate,
                 p.hasFlow, fl, p.hasRadius, p.radius, p.persistent);
        p.flow = modkit::Vec3f{fl.x, fl.y, fl.z};
        state.ports.push_back(std::move(p));
        }
      totalPorts += portCount;

      if(!state.empty())
        waterOverrides.emplace(std::move(worldKey), std::move(state));
      }
    }
  catch(const std::exception& e) {
    Tempest::Log::e("water overrides load: ", e.what());
    waterOverrides.clear();
    }
  }
