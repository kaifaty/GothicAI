#include "savearchive.h"
#include "gothic.h"
#include "utils/ascii.h"
#include "settings.h"
#include "loadprobe.h"

#include <Tempest/Log>
#include <Tempest/TextCodec>

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>

#if defined(__GLIBC__)
#include <chrono>
#include <malloc.h>
#endif

#include "basestore.h"
#include "contentcensus.h"

#include "game/definitions/basescripts.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/bodyenginepolicy.h"
#include "game/definitions/visualfxdefinitions.h"
#include "game/definitions/sounddefinitions.h"
#include "game/definitions/cameradefinitions.h"
#include "game/definitions/musicdefinitions.h"
#include "game/definitions/fightaidefinitions.h"
#include "game/definitions/particlesdefinitions.h"

#include "modkit/modcontent.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "modkit/worldadapter.h"
#include "world/objects/npc.h"

#include "utils/fileutil.h"
#include "utils/inifile.h"

#include "commandline.h"
#include "mainwindow.h"

using namespace Tempest;
using namespace FileUtil;

Gothic* Gothic::instance = nullptr;

Gothic::Gothic() {
  for(const auto* name : {"OPENGOTHIC_ACTIVITY_EVENTS", "OPENGOTHIC_ACTIVITY_RECORDS",
                          "OPENGOTHIC_ITEM_RECORDS", "OPENGOTHIC_NPC_HELPER_RECORDS",
                          "OPENGOTHIC_NPC_RECORDS", "OPENGOTHIC_PLACEMENT_RECORDS",
                          "OPENGOTHIC_ROUTINE_RECORDS", "GOTHIC_AI_STORYEXEC"}) {
    if(const auto* value=std::getenv(name); value!=nullptr && std::string_view(value)=="0")
      throw BaseStore::Error(std::string(name)+"=0 is unavailable in the native game. Unset it to play.");
    }

  instance = this;
  BodyEnginePolicy::initialize();
  if(!Resources::isHeadless())
    sndDev = std::make_unique<Tempest::SoundDevice>();

  if(CommandLine::inst().isStandaloneGame()) {
    modkit::ModManifest gameManifest;
    std::filesystem::path gameDir;
    std::string err;
    if(!modkit::resolveStandaloneGame(CommandLine::inst().standaloneGame(), CommandLine::inst().modsDir(),
                                      gameManifest, gameDir, err))
      throw BaseStore::Error("standalone game: " + err);

    const auto coreDir = modkit::findEngineCoreDir(CommandLine::inst().engineCoreDir());
    if(coreDir.empty())
      throw BaseStore::Error("standalone game: assets/engine-core not found (pass --engine-core or set OPENGOTHIC_ENGINE_CORE)");

    standaloneGame = std::move(gameManifest);
    standaloneDir  = std::move(gameDir);

    systemPackIniFile.reset(new IniFile());
    settings.loadSystemPackOptions(*systemPackIniFile);
    setMarvinEnabled(CommandLine::inst().isDevMode());
    setFRate(CommandLine::inst().isBenchmarkMode()!=Benchmark::None);
    setBenchmarkMode(CommandLine::inst().isBenchmarkMode());
    settings.setupOptions();
    settings.load(u"", u"");

    wrldDef = !CommandLine::inst().wrldDef.empty() ? CommandLine::inst().wrldDef : standaloneGame->game->entryWorld;
    plDef   = standaloneGame->game->playerArchetype.empty() ? "PC_HERO" : standaloneGame->game->playerArchetype;
    ouDef   = "OU";

    Resources::setStandaloneMode(true);
    refreshModStackDirs();
    initFrontendUi();
    Log::i("standalone game: ", standaloneGame->id, " (", standaloneGameTitle(), "), world=", wrldDef,
           ", engine-core=", coreDir.string());

    Settings::inst().onSettingsChanged.bind(this,&Gothic::setupSettings);
    setupSettings();
    return;
    }

  Resources::setStandaloneMode(false);
  systemPackIniFile.reset(new IniFile(nestedPath({u"system",u"SystemPack.ini"},Dir::FT_File)));
  showFpsCounter = systemPackIniFile->getI("DEBUG","Show_FPS_Counter");
  settings.loadSystemPackOptions(*systemPackIniFile);

#ifndef NDEBUG
  setMarvinEnabled(true);
  setFRate(true);
#else
  setMarvinEnabled(CommandLine::inst().isDevMode());
  setFRate(CommandLine::inst().isBenchmarkMode()!=Benchmark::None);
#endif
  setBenchmarkMode(CommandLine::inst().isBenchmarkMode());

  settings.setupOptions();

  wrldDef = CommandLine::inst().wrldDef;

  settings.load(nestedPath({u"system",u"Gothic.ini"},Dir::FT_File),u"Gothic.ini");

  std::u16string_view mod = CommandLine::inst().modPath();
  if(!mod.empty()){
    modFile.reset(new IniFile(mod));
    }

  if(modFile!=nullptr) {
    wrldDef = modFile->getS("SETTINGS","WORLD");
    size_t split = wrldDef.rfind('\\');
    if(split!=std::string::npos)
      wrldDef = wrldDef.substr(split+1);
    plDef      = modFile->getS("SETTINGS","PLAYER");
    std::string program(modFile->getS("FILES","GAME"));
    for(auto& ch : program)
      ch = char(std::toupper(static_cast<unsigned char>(ch)));
    if(!program.empty() && program!="GOTHIC" && program!="GOTHIC.DAT")
      throw BaseStore::Error("DAT script mods are unsupported: "+program);
    ouDef      = modFile->getS("FILES","OUTPUTUNITS");
    }

  if(wrldDef.empty()) {
    wrldDef = "newworld.zen";
    }

  if(plDef.empty())
    plDef = "PC_HERO";

  if(ouDef.empty()) {
    // suffixes added later in GameScript::loadDialogOU()
    ouDef = "OU";
    }

  Resources::setExtraContentDirs({});
  Resources::setModDataDirs({});
  Resources::setPackageDirs({});
  Resources::loadBase({.projectedOnly=true,.catalogVersion=NativeBaseCatalog::catalogVersion,
                       .oldestCatalogVersion=NativeBaseCatalog::oldestCatalogVersion});

  refreshModStackDirs();
  initFrontendUi();

  Settings::inst().onSettingsChanged.bind(this,&Gothic::setupSettings);
  setupSettings();
  }

Gothic::~Gothic() {
  // Session teardown still queries the singleton and its definitions.
  pendingGame.reset();
  game.reset();
  instance = nullptr;
  }

Gothic& Gothic::inst() {
  assert(instance!=nullptr);
  return *instance;
  }

void Gothic::setupGlobalScripts() {
  fight      .reset(new FightAi(Resources::isStandaloneMode() ? std::string_view{} : baseFightCatalog()));
  camDef     .reset(new CameraDefinitions());
  soundDef   .reset(new SoundDefinitions());
  particleDef.reset(new ParticlesDefinitions());
  vfxDef     .reset(new VisualFxDefinitions());
  music      .reset(new MusicDefinitions());
  }

bool Gothic::isInGame() const {
  return game!=nullptr;
  }

bool Gothic::isMenuBackdrop() const {
  return MenuBackdrop::isLoadingThread() || (game==nullptr && backdrop.scene()!=nullptr);
  }

World* Gothic::viewWorld() const {
  auto* s = viewSession();
  return s!=nullptr ? s->world() : nullptr;
  }

bool Gothic::isInGameAndAlive() const {
  auto pl = Gothic::inst().player();
  if(pl==nullptr || pl->isDead())
    return false;
  return isInGame();
  }

const World *Gothic::world() const {
  if(game)
    return game->world();
  return nullptr;
  }

World *Gothic::world() {
  if(game)
    return game->world();
  return nullptr;
  }

void Gothic::setGame(std::unique_ptr<GameSession> &&w) {
  clearGame();
  game = std::move(w);
  if(world()) world()->adoptComponentThread();
  }

void Gothic::dropMenuBackdrop() {
  Resources::waitRecord(); // the frame before may still be recorded
  backdrop.cancel();
  }

std::unique_ptr<GameSession> Gothic::clearGame() {
  // called from within a tick too (a world change, the exit to the menu): the frame before may still be recorded
  Resources::waitRecord();
  if(isInGame())
    onSessionUnload();
  return std::move(game);
  }

const GameSession* Gothic::gameSession() const {
  return game.get();
  }

GameSession* Gothic::gameSession() {
  return game.get();
  }

WorldView *Gothic::worldView() const {
  if(auto* s = viewSession())
    return s->view();
  return nullptr;
  }

const BloodDecalSource* Gothic::bloodDecalSource() const {
  return viewWorld();
  }

Npc *Gothic::player() {
  if(game)
    return game->player();
  return nullptr;
  }

const CameraTarget* Gothic::cameraTarget() {
  auto* s = viewSession();
  return s!=nullptr ? s->player() : nullptr;
  }

Camera* Gothic::camera() {
  if(auto* s = viewSession())
    return &s->camera();
  return nullptr;
  }

void Gothic::cameraProjection(Tempest::Matrix4x4& proj) {
  if(auto w = viewWorld())
    w->globalFx()->morph(proj);
  }

bool Gothic::cameraShake(Tempest::Vec3& shake) {
  if(auto w = viewWorld()) {
    w->globalFx()->shake(shake);
    return true;
    }
  return false;
  }

const QuestLog* Gothic::questLog() const {
  if(game && game->rules())
    return game->rules()->rulesQuestLog();
  return nullptr;
  }

const modkit::ContentRegistry& Gothic::uiRegistry() const noexcept {
  if(isInGame() && game->contentRegistry().uiScreenCount() > 0)
    return game->contentRegistry();
  return frontendRegistry;
  }

void Gothic::refreshFrontendUi() {
  initFrontendUi();
  }

void Gothic::refreshModStackDirs(bool includeContentLayers) {
  std::vector<std::filesystem::path> layers;
  std::vector<std::filesystem::path> dataLayers;
  std::vector<std::filesystem::path> packageLayers;
  std::error_code ec;

  const auto cliCore = CommandLine::hasInstance() ? CommandLine::inst().engineCoreDir() : std::string_view{};
  const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
  const auto coreDir = modkit::findEngineCoreDir(cliCore);

  {
    std::map<std::string,std::filesystem::path> selected;
    std::vector<modkit::ModManifest> ordered;
    std::string error;
    if(!modkit::discoverMods(modkit::activeModsRoot(cliMods),modkit::disabledModIdsFromEnv(),ordered,selected,
                             error,false,standaloneGame ? standaloneDir : Resources::baseDir()))
      throw BaseStore::Error(error);
    }
  if(standaloneGame.has_value()) {
    if(!coreDir.empty()) {
      layers.push_back(coreDir);
      packageLayers.push_back(coreDir);
      if(const auto coreData = coreDir / "data"; std::filesystem::is_directory(coreData, ec))
        dataLayers.push_back(coreData);
      }
    if(!standaloneDir.empty()) {
      packageLayers.push_back(standaloneDir);
      if(const auto gameContent = standaloneDir / "content"; std::filesystem::is_directory(gameContent, ec))
        layers.push_back(gameContent);
      if(const auto gameData = standaloneDir / "data"; std::filesystem::is_directory(gameData, ec))
        dataLayers.push_back(gameData);
      }
    if(const auto modsRoot = modkit::activeModsRoot(cliMods); !modsRoot.empty()) {
      const auto disabled = modkit::disabledModIdsFromEnv();
      std::string modErr;
      if(includeContentLayers) {
        auto addonDirs = modkit::resolveModContentDirs(modsRoot, disabled, modErr, standaloneDir);
        if(!modErr.empty())
          Log::e("[modkit] content stack error (", modsRoot.string(), "): ", modErr);
        for(auto& d : addonDirs)
          layers.push_back(std::move(d));
        }

      std::string dataErr;
      auto addonDataDirs = modkit::resolveModDataDirs(modsRoot, disabled, dataErr, standaloneDir);
      if(!dataErr.empty() && dataErr != modErr)
        Log::e("[modkit] data stack error (", modsRoot.string(), "): ", dataErr);
      for(auto& d : addonDataDirs)
        dataLayers.push_back(std::move(d));

      std::string pkgErr;
      auto addonPkgDirs = modkit::resolveModPackageDirs(modsRoot, disabled, pkgErr, standaloneDir);
      if(!pkgErr.empty() && pkgErr != modErr && pkgErr != dataErr)
        Log::e("[modkit] package stack error (", modsRoot.string(), "): ", pkgErr);
      for(auto& d : addonPkgDirs)
        packageLayers.push_back(std::move(d));
      }
    // Keep live animation/mesh caches intact during hot data reload (`includeContentLayers == false`).
    if(includeContentLayers)
      Resources::setExtraContentDirs(std::move(layers));
    Resources::setModDataDirs(std::move(dataLayers));
    Resources::setPackageDirs(std::move(packageLayers));
    return;
    }

  std::vector<std::filesystem::path> modContentDirs;
  std::vector<std::filesystem::path> modDataDirs;
  std::vector<std::filesystem::path> modPkgDirs;
  if(const auto modsRoot = modkit::activeModsRoot(cliMods); !modsRoot.empty()) {
    const auto baseRoot = Resources::baseDir();
    const auto disabled = modkit::disabledModIdsFromEnv();
    std::string modErr;
    if(includeContentLayers) {
      modContentDirs = modkit::resolveModContentDirs(modsRoot, disabled, modErr, baseRoot);
      if(!modErr.empty())
        Log::e("[modkit] content stack error (", modsRoot.string(), "): ", modErr);
      else if(!modContentDirs.empty())
        Log::i("[modkit] mounted ", modContentDirs.size(), " mod content layer(s) from ", modsRoot.string());
      }

    std::string dataErr;
    modDataDirs = modkit::resolveModDataDirs(modsRoot, disabled, dataErr, baseRoot);
    if(!dataErr.empty() && dataErr != modErr)
      Log::e("[modkit] data stack error (", modsRoot.string(), "): ", dataErr);

    std::string pkgErr;
    modPkgDirs = modkit::resolveModPackageDirs(modsRoot, disabled, pkgErr, baseRoot);
    if(!pkgErr.empty() && pkgErr != modErr && pkgErr != dataErr)
      Log::e("[modkit] package stack error (", modsRoot.string(), "): ", pkgErr);
    }

  if(!coreDir.empty()) {
    layers.push_back(coreDir);
    packageLayers.push_back(coreDir);
    if(const auto coreData = coreDir / "data"; std::filesystem::is_directory(coreData, ec))
      dataLayers.push_back(coreData);
    }
  if(const auto baseContent = Resources::baseContentRoot();
     !baseContent.empty() && std::filesystem::is_directory(baseContent, ec))
    layers.push_back(baseContent);
  if(const auto baseRoot = Resources::baseDir(); !baseRoot.empty()) {
    packageLayers.push_back(baseRoot);
    if(const auto baseData = baseRoot / "data"; std::filesystem::is_directory(baseData, ec))
      dataLayers.push_back(baseData);
    }
  for(auto& d : modContentDirs)
    layers.push_back(std::move(d));
  for(auto& d : modDataDirs)
    dataLayers.push_back(std::move(d));
  for(auto& d : modPkgDirs)
    packageLayers.push_back(std::move(d));

  Resources::setModDataDirs(std::move(dataLayers));
  Resources::setPackageDirs(std::move(packageLayers));
  if(includeContentLayers)
    Resources::setExtraContentDirs(std::move(layers));
  }

void Gothic::reloadGlobalDataDefinitions(bool retainLiveDefs) {
  if(retainLiveDefs) {
    // Keep previously owned definitions alive for any active PfxBucket/Effect/Music/Sound consumers
    // until the active session is torn down.
    if(fight)       retiredFight.push_back(std::move(fight));
    if(camDef)      retiredCamDef.push_back(std::move(camDef));
    if(soundDef)    retiredSoundDef.push_back(std::move(soundDef));
    if(particleDef) retiredParticleDef.push_back(std::move(particleDef));
    if(vfxDef)      retiredVfxDef.push_back(std::move(vfxDef));
    if(music)       retiredMusic.push_back(std::move(music));
    } else {
    retiredFight.clear();
    retiredCamDef.clear();
    retiredSoundDef.clear();
    retiredParticleDef.clear();
    retiredVfxDef.clear();
    retiredMusic.clear();
    }
  setupGlobalScripts();
  refreshFrontendUi();
  }

bool Gothic::consumePendingFullModReload() noexcept {
  const bool wasPending = pendingFullModReload;
  pendingFullModReload  = false;
  return wasPending;
  }

bool Gothic::reloadModData(std::string& report) {
  if(checkLoading() != LoadState::Idle) {
    report = "Cannot run mod data reload while loading or saving";
    return false;
    }
  dropMenuBackdrop();
  if(game != nullptr)
    return game->reloadModData(report);
  refreshModStackDirs(/*includeContentLayers=*/false);
  reloadGlobalDataDefinitions(/*retainLiveDefs=*/false);
  report = "Reloaded frontend UI and global data definitions (no active game session)";
  return true;
  }

bool Gothic::reloadModFull(std::string& report) {
  if(checkLoading() != LoadState::Idle) {
    report = "Cannot run full mod reload while loading or saving";
    return false;
    }
  dropMenuBackdrop();
  onCloseModPanel();
  onClearModHud("");
  if(standaloneGame.has_value()) {
    modkit::ModManifest refreshedManifest;
    std::filesystem::path refreshedDir;
    std::string manifestErr;
    if(!modkit::resolveStandaloneGame(standaloneDir.string(), {}, refreshedManifest, refreshedDir, manifestErr)) {
      report = "Full mod reload failed: " + manifestErr;
      return false;
      }
    standaloneGame = std::move(refreshedManifest);
    standaloneDir  = std::move(refreshedDir);
    if(standaloneGame->game) {
      if(!standaloneGame->game->entryWorld.empty() && CommandLine::inst().wrldDef.empty())
        wrldDef = standaloneGame->game->entryWorld;
      plDef = standaloneGame->game->playerArchetype.empty() ? "PC_HERO" : standaloneGame->game->playerArchetype;
      }
    }
  if(game == nullptr) {
    refreshModStackDirs(/*includeContentLayers=*/true);
    reloadGlobalDataDefinitions();
    report = "Reloaded frontend UI, content layers, and global data definitions (no active game session)";
    return true;
    }

  const std::string targetWorld = (game->world() != nullptr && !game->world()->name().empty())
    ? std::string(game->world()->name())
    : std::string(defaultWorld());

  // Tear down the existing session cleanly BEFORE clearing content/animation caches or reallocating runtime IDs,
  // avoiding dangling Skeleton/Animation pointers and incompatible runtime-ID save/restore across world reload.
  pendingFullModReload = true;
  onStartGame(targetWorld);
  if(pendingFullModReload) {
    // Headless / no-MainWindow fallback: destroy old session first, refresh full stack, then rebuild fresh session.
    pendingFullModReload = false;
    clearGame();
    refreshModStackDirs(/*includeContentLayers=*/true);
    reloadGlobalDataDefinitions();
    if(isStandaloneGame())
      setGame(std::make_unique<GameSession>(targetWorld, createStandaloneRules()));
    else
      setGame(std::make_unique<GameSession>(targetWorld));
    onModCatalogChanged();
    }
  report = "Full mod reload started: rebuilding clean session for world '" + targetWorld + "'";
  return true;
  }

void Gothic::initFrontendUi() {
  frontendRegistry.clear();

  auto readTextFile = [](const std::filesystem::path& path, std::string& out) -> bool {
    std::ifstream in(path, std::ios::binary);
    if(!in)
      return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
    };

  auto canonicalKey = [](const std::filesystem::path& p) -> std::filesystem::path {
    std::error_code ec;
    auto c = std::filesystem::weakly_canonical(p, ec);
    return ec ? p.lexically_normal() : c;
    };

  struct PendingPatchPkg final {
    std::string              modId;
    std::filesystem::path    dir;
    std::vector<std::string> patchFiles;
    };

  std::set<std::filesystem::path> seenDirs;
  std::vector<PendingPatchPkg>    pendingPatches;
  std::error_code                 ec;
  std::string                     err;

  auto loadDirUiFallback = [&](const std::string& modId, const std::filesystem::path& dir, bool allowOverride) {
    const auto uiDir = dir / "ui";
    if(!std::filesystem::is_directory(uiDir, ec))
      return;
    std::vector<std::filesystem::path> uiPaths;
    for(const auto& entry : std::filesystem::directory_iterator(uiDir, ec)) {
      if(entry.is_regular_file() && entry.path().extension() == ".json")
        uiPaths.push_back(entry.path());
      }
    std::sort(uiPaths.begin(), uiPaths.end());
    for(const auto& p : uiPaths) {
      std::string text;
      if(readTextFile(p, text)) {
        if(!frontendRegistry.loadUiJson(modId, text, err, allowOverride))
          Log::e("[modkit] frontend UI load error (", p.string(), "): ", err);
        }
      }
    };

  auto loadStringsForDir = [&](const std::string& modId, const std::filesystem::path& dir,
                               const std::vector<std::string>& dataFiles) {
    std::set<std::filesystem::path> seenStrings;
    auto tryLoadStrings = [&](const std::filesystem::path& p) {
      if(!std::filesystem::is_regular_file(p, ec))
        return;
      const auto key = canonicalKey(p);
      if(!seenStrings.insert(key).second)
        return;
      std::string text;
      if(readTextFile(p, text)) {
        if(!frontendRegistry.loadUiDataStringsJson(modId, text, err))
          Log::e("[modkit] frontend strings load error (", p.string(), "): ", err);
        }
      };
    tryLoadStrings(dir / "data" / "strings.json");
    for(const auto& rel : dataFiles)
      tryLoadStrings(dir / rel);
    };

  // Layer 0: assets/engine-core defaults.
  const auto cliCore = CommandLine::hasInstance() ? CommandLine::inst().engineCoreDir() : std::string_view{};
  if(const auto coreDir = modkit::findEngineCoreDir(cliCore); !coreDir.empty()) {
    seenDirs.insert(canonicalKey(coreDir));
    const auto coreManifestPath = coreDir / "mod.json";
    std::string coreModId = "engine";
    bool loadedCoreUi = false;
    std::vector<std::string> coreDataFiles;
    if(std::filesystem::is_regular_file(coreManifestPath, ec)) {
      std::string mText;
      modkit::ModManifest coreManifest;
      if(readTextFile(coreManifestPath, mText) &&
         modkit::ContentRegistry::parseManifestJson(mText, coreManifest, err)) {
        coreModId = coreManifest.id;
        coreDataFiles = coreManifest.dataFiles;
        if(!coreManifest.uiFiles.empty()) {
          for(const auto& rel : coreManifest.uiFiles) {
            std::string text;
            if(readTextFile(coreDir / rel, text)) {
              if(!frontendRegistry.loadUiJson(coreModId, text, err, /*allowOverride=*/true))
                Log::e("[modkit] frontend core UI load error (", rel, "): ", err);
              }
            }
          loadedCoreUi = true;
          }
        if(!coreManifest.patchFiles.empty())
          pendingPatches.push_back(PendingPatchPkg{coreModId, coreDir, std::move(coreManifest.patchFiles)});
        }
      }
    loadStringsForDir(coreModId, coreDir, coreDataFiles);
    if(!loadedCoreUi)
      loadDirUiFallback(coreModId, coreDir, /*allowOverride=*/true);
    }

  // Layer 1+: packageDirs() + activeModsRoot() in deterministic load order.
  std::vector<std::filesystem::path> pkgDirs = Resources::packageDirs();
  const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
  if(const auto modsRoot = modkit::activeModsRoot(cliMods); !modsRoot.empty()) {
    const auto disabled = modkit::disabledModIdsFromEnv();
    const auto rootDir  = Resources::isStandaloneMode() ? standaloneDir : Resources::baseDir();
    std::vector<modkit::ModManifest> discovered;
    std::map<std::string, std::filesystem::path> dirByMod;
    std::string discErr;
    if(modkit::discoverMods(modsRoot, disabled, discovered, dirByMod, discErr, /*includeGames=*/false, rootDir)) {
      for(const auto& m : discovered) {
        if(auto it = dirByMod.find(m.id); it != dirByMod.end())
          pkgDirs.push_back(it->second);
        }
      }
    }

  for(const auto& dir : pkgDirs) {
    if(dir.empty())
      continue;
    const auto key = canonicalKey(dir);
    if(!seenDirs.insert(key).second)
      continue;

    const auto manifestPath = dir / "mod.json";
    if(std::filesystem::is_regular_file(manifestPath, ec)) {
      std::string mText;
      modkit::ModManifest m;
      if(!readTextFile(manifestPath, mText) ||
         !modkit::ContentRegistry::parseManifestJson(mText, m, err)) {
        Log::e("[modkit] frontend manifest error (", manifestPath.string(), "): ", err);
        continue;
        }
      if(m.id == "engine")
        continue;
      loadStringsForDir(m.id, dir, m.dataFiles);
      const bool allowOverride = (m.kind == modkit::ModKind::Game || m.id == "base_gothic" || m.id == "engine");
      for(const auto& rel : m.uiFiles) {
        std::string text;
        if(readTextFile(dir / rel, text)) {
          if(!frontendRegistry.loadUiJson(m.id, text, err, allowOverride))
            Log::e("[modkit] frontend UI load error (", m.id, "/", rel, "): ", err);
          }
        }
      if(!m.patchFiles.empty())
        pendingPatches.push_back(PendingPatchPkg{m.id, dir, std::move(m.patchFiles)});
      } else {
      loadStringsForDir("base_gothic", dir, {});
      loadDirUiFallback("base_gothic", dir, /*allowOverride=*/true);
      }
    }

  // Pass 2: UI-scoped patches.
  for(const auto& pkg : pendingPatches) {
    for(const auto& rel : pkg.patchFiles) {
      std::string text;
      if(!readTextFile(pkg.dir / rel, text))
        continue;
      std::vector<std::string> warnings;
      if(!frontendRegistry.applyUiPatchesJson(pkg.modId, text, warnings, err))
        Log::e("[modkit] frontend UI patch error (", pkg.modId, "/", rel, "): ", err);
      for(const auto& w : warnings)
        Log::i("[modkit] frontend UI patch warning (", pkg.modId, "): ", w);
      }
    }

  if(!frontendRegistry.freeze(err))
    Log::e("[modkit] frontend UI freeze error: ", err);
  }

std::string_view Gothic::standaloneGameTitle() const noexcept {
  if(!standaloneGame)
    return {};
  if(standaloneGame->game && !standaloneGame->game->title.empty())
    return standaloneGame->game->title;
  if(!standaloneGame->title.empty())
    return standaloneGame->title;
  return standaloneGame->id;
  }

std::unique_ptr<GameRules> Gothic::createStandaloneRules() const {
  modkit::ModGameRules::Config cfg;
  if(standaloneGame) {
    cfg.gameId = standaloneGame->id;
    if(standaloneGame->game && !standaloneGame->game->playerArchetype.empty())
      cfg.playerArchetype = standaloneGame->game->playerArchetype;
    }
  return std::make_unique<modkit::ModGameRules>(std::move(cfg));
  }

std::string Gothic::takeModLoadWarning() {
  if(game)
    return game->takeModLoadWarning();
  return {};
  }

int Gothic::loadingProgress() const {
  return loadProgress.load();
  }

void Gothic::setLoadingProgress(int v) {
  if(MenuBackdrop::isLoadingThread())
    return MenuBackdrop::checkpoint();
  loadProgress.store(v);
  }

const Tempest::Texture2d* Gothic::loadingBanner() const {
  return loadTex.isEmpty() ? &saveTex : &loadTex;
  }

bool Gothic::prepareSoundFx(std::string_view name) {
  std::lock_guard<std::mutex> guard(syncSnd);
  if(sndFxCache.find(std::string(name))!=sndFxCache.end())
    return true;
  return SoundFx::prepare(name);
  }

SoundFx *Gothic::loadSoundFx(std::string_view name) {
  LoadProbe::Vobs::Scope probe("sound_load");
  if(name.empty())
    return nullptr;

  auto cname = std::string(name);

  std::lock_guard<std::mutex> guard(syncSnd);
  auto it=sndFxCache.find(cname);
  if(it!=sndFxCache.end())
    return &it->second;

  try {
    auto ret = sndFxCache.try_emplace(cname,soundBuffers,name);
    return &ret.first->second;
    }
  catch(...) {
    Tempest::Log::e("unable to load soundfx \"",cname,"\"");
    return nullptr;
    }
  }

SoundFx *Gothic::loadSoundWavFx(std::string_view name) {
  LoadProbe::Vobs::Scope probe("sound_load");
  auto cname = std::string(name);

  std::lock_guard<std::mutex> guard(syncSnd);
  auto it=sndWavCache.find(cname);
  if(it!=sndWavCache.end())
    return &it->second;

  try {
    auto ret = sndWavCache.try_emplace(cname,soundBuffers,name,SoundFx::Source::File);
    return &ret.first->second;
    }
  catch(...) {
    Tempest::Log::e("unable to load soundfx \"",cname,"\"");
    return nullptr;
    }
  }

const VisualFx* Gothic::loadVisualFx(std::string_view name) {
  return vfxDef->get(name);
  }

const ParticleFx* Gothic::loadParticleFx(std::string_view name, bool relaxed) {
  LoadProbe::Vobs::Scope probe("pfx_load");
  return particleDef->get(name,relaxed);
  }

const ParticleFx* Gothic::loadParticleFx(const ParticleFx* base, const VisualFx::Key* key) {
  LoadProbe::Vobs::Scope probe("pfx_load");
  return particleDef->get(base,key);
  }

void Gothic::emitGlobalSound(std::string_view sfx) {
  emitGlobalSound(loadSoundFx(sfx));
  }

void Gothic::emitGlobalSound(const SoundFx *sfx) {
  if(sfx!=nullptr) {
    if(!sndDev) {
      // Sound selection shares the game's RNG even without an output device.
      sfx->selectSample();
      return;
      }
    bool loop = false;
    auto s = sfx->load(*sndDev,loop);
    s.play();

    for(size_t i=0;i<sndStorage.size();){
      if(sndStorage[i].isFinished()){
        sndStorage[i]=std::move(sndStorage.back());
        sndStorage.pop_back();
        } else {
        ++i;
        }
      }
    sndStorage.push_back(std::move(s));
    }
  }

void Gothic::emitGlobalSound(const Tempest::Sound &sfx) {
  if(!sndDev)
    return;
  auto s = sndDev->load(sfx);
  s.play();

  for(size_t i=0;i<sndStorage.size();){
    if(sndStorage[i].isFinished()){
      sndStorage[i]=std::move(sndStorage.back());
      sndStorage.pop_back();
      } else {
      ++i;
      }
    }
  sndStorage.push_back(std::move(s));
  }

void Gothic::emitGlobalSoundWav(std::string_view wav) {
  // a raw wav goes around SoundFx::selectSample: the sound log names it here
  if(std::getenv("OPENGOTHIC_SOUND_LOG")!=nullptr)
    Tempest::Log::i("sfx play: ",wav," (global wav)");
  auto raw = Resources::loadSoundBuffer(wav);
  if(!sndDev)
    return;
  auto s = sndDev->load(raw);
  s.play();

  for(size_t i=0;i<sndStorage.size();){
    if(sndStorage[i].isFinished()){
      sndStorage[i]=std::move(sndStorage.back());
      sndStorage.pop_back();
      } else {
      ++i;
      }
    }
  sndStorage.push_back(std::move(s));
  }

 const std::vector<ItmFlags>& Gothic::invCatOrder() {
  return instance->inventoryOrder;
  }

void Gothic::pushPause() {
  pauseSum++;
  }

void Gothic::popPause() {
  pauseSum--;
  }

bool Gothic::isPause() const {
  return pauseSum;
  }

bool Gothic::isMarvinEnabled() const {
  return isMarvin;
  }

void Gothic::setMarvinEnabled(bool m) {
  isMarvin = m;
  }

float Gothic::interfaceScale(const Tempest::Widget* w) {
  float mul = 1;
  if(Settings::options().interfaceScale>0.0)
    mul = Settings::options().interfaceScale;

  while(w->owner()!=nullptr) {
    w = w->owner();
    }
  if(auto window = dynamic_cast<const MainWindow*>(w))
    return window->uiScale() * mul;
  return mul;
  }

bool Gothic::isBenchmarkMode() const {
  return isBenchmark!=Benchmark::None;
  }

bool Gothic::isBenchmarkModeCi() const {
  return isBenchmark==Benchmark::CiTooling;
  }

void Gothic::setBenchmarkMode(Benchmark b) {
  isBenchmark = b;
  }

Gothic::LoadState Gothic::checkLoading() const {
  return loadingFlag.load();
  }

bool Gothic::finishLoading() {
  auto state = checkLoading();
  if(state!=LoadState::Finalize && state!=LoadState::FailedLoad && state!=LoadState::FailedSave)
    return false;
  if(loadingFlag.compare_exchange_strong(state,LoadState::Idle)){
    loaderTh.join();
    if(baseLoadError) std::rethrow_exception(std::exchange(baseLoadError,{}));
#if defined(__GLIBC__)
    const bool loadedWorld = state==LoadState::Finalize && loadingWorld && pendingGame!=nullptr;
#endif
    if(pendingGame!=nullptr)
      game = std::move(pendingGame);
    if(world()) world()->adoptComponentThread();
    saveTex = Texture2d();
    loadTex = Texture2d();
    onWorldLoaded();
#if defined(__GLIBC__)
    const char* trim = std::getenv("OPENGOTHIC_MALLOC_TRIM");
    if(loadedWorld && (trim==nullptr || std::strcmp(trim,"0")!=0)) {
      const auto started = std::chrono::steady_clock::now();
      malloc_trim(0);
      const auto elapsed = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
      Log::i("malloc_trim after world load: ",elapsed," ms");
      }
#endif
    return true;
    }
  return false;
  }

void Gothic::startSave(Tempest::Texture2d&& tex,
                       const std::function<std::unique_ptr<GameSession>(std::unique_ptr<GameSession>&&)> f) {
  saveTex = std::move(tex);
  implStartLoadSave("",false,f);
  }

void Gothic::startLoad(std::string_view banner,
                       const std::function<std::unique_ptr<GameSession>(std::unique_ptr<GameSession>&&)> f) {
  implStartLoadSave(banner,true,f);
  }

void Gothic::implStartLoadSave(std::string_view banner,
                               bool load,
                               const std::function<std::unique_ptr<GameSession>(std::unique_ptr<GameSession>&&)> f) {
  loadTex = banner.empty() ? Texture2d() : Resources::loadTextureUncached(banner);
  loadProgress.store(0);

  auto zero=LoadState::Idle;
  auto one =load ? LoadState::Loading : LoadState::Saving;
  if(!loadingFlag.compare_exchange_strong(zero,one)){
    return; // loading already
    }
#if defined(__GLIBC__)
  loadingWorld = load;
#endif

  onStartLoading();
  auto g = clearGame().release();
  auto s = backdrop.hide().release();
  try{
    auto l = std::thread([this,f,g,s,one]() noexcept {
      Workers::setThreadName("Loading thread");
      std::unique_ptr<GameSession> game(g);
      std::unique_ptr<GameSession> scene(s);
      std::unique_ptr<GameSession> next;
      auto curState = one;
      auto err = (curState==LoadState::Loading) ? LoadState::FailedLoad : LoadState::FailedSave;
      try {
        // two worlds are never loaded at once: the menu's one goes first, on the screen or half loaded
        if(scene && scene->world()) scene->world()->adoptComponentThread();
        scene.reset();
        backdrop.cancel();
        if(game && game->world()) game->world()->adoptComponentThread();
        next        = f(std::move(game));
        pendingGame = std::move(next);
        loadingFlag.compare_exchange_strong(curState,LoadState::Finalize);
        }
      catch(const BaseStore::Error& e) {
        Tempest::Log::e(e.what());
        baseLoadError=std::current_exception();
        loadingFlag.compare_exchange_strong(curState,err);
        }
      catch(std::bad_alloc&){
        Tempest::Log::e("loading error: out of memory");
        loadingFlag.compare_exchange_strong(curState,err);
        }
      catch(std::system_error& e){
        Tempest::Log::e("loading error: ", e.what());
        loadingFlag.compare_exchange_strong(curState,err);
        }
      catch(std::runtime_error& e){
        Tempest::Log::e("loading error: ",e.what());
        loadingFlag.compare_exchange_strong(curState,err);
        }
      catch(std::bad_function_call&){
        Tempest::Log::e("loading error: bad_function_call");
        loadingFlag.compare_exchange_strong(curState,err);
        }
      catch(const std::exception&e) {
        Tempest::Log::e("loading error: ", e.what());
        loadingFlag.compare_exchange_strong(curState,err);
        }
      if(curState==LoadState::Saving) {
        if(game!=nullptr)
          pendingGame = std::move(game);
        }
      });
    loaderTh=std::move(l);
    //loaderTh.join();
    //loaderTh = std::thread([](){});
    }
  catch(...){
    delete g; // delete manually, if we can't start thread
    }
  }

void Gothic::cancelLoading() {
  backdrop.cancel();
  if(loadingFlag.load()!=LoadState::Idle){
    loaderTh.join();
    loadingFlag.store(LoadState::Idle);
    // the loader may have finished a session: hand it over, so the caller unloads it
    // while Gothic::inst() is valid, not ~Gothic after the instance is gone
    if(pendingGame!=nullptr)
      game = std::move(pendingGame);
    if(world()) world()->adoptComponentThread();
    }
  }

bool Gothic::tick(uint64_t dt) {
  if(pendingChapter){
    if(!isInDialog()) {
      onIntroChapter(chapter);
      pendingChapter=false;
      }
    }

  // before world tick: queued external AI commands apply in the same frame
  onTick(dt);
  settings.refreshPhysicsFlags();
  return !game || game->tick(dt);
  }

void Gothic::updateAnimation(uint64_t dt) {
  if(game) {
    game->updateAnimation(dt);
    return;
    }
  if(auto* s = backdrop.scene()) {
    s->updateAnimation(dt);
    s->world()->catchUpAnimation();
    }
  }

void Gothic::quickSave() {
  save(SaveArchive::slotPath(0),"Quick save");
  }

void Gothic::quickLoad() {
  load(SaveArchive::slotPath(0));
  }

void Gothic::save(std::string_view slot, std::string_view name) {
  onSaveGame(slot,name);
  }

void Gothic::load(std::string_view slot) {
  onLoadGame(slot);
  }

std::vector<DlgChoice> Gothic::updateDialog(const DlgChoice &dlg, Npc& player, Npc& npc) {
  if(!game)
    return {};
  return game->updateDialog(dlg,player,npc);
  }

DlgExecResult Gothic::dialogExec(const DlgChoice &dlg, Npc& player, Npc& npc) {
  if(game)
    return game->dialogExec(dlg,player,npc);
  return {};
  }

void Gothic::openDialogPipe(Npc &player, Npc &npc, AiOuputPipe *&pipe) {
  onDialogPipe(player,npc,pipe);
  }

bool Gothic::isNpcInDialog(const Npc& npc) const {
  return isNpcInDialogFn && isNpcInDialogFn(&npc);
  }

bool Gothic::isInDialog() const {
  return isNpcInDialogFn && isNpcInDialogFn(nullptr);
  }

const FightAi& Gothic::fai() {
  return *instance->fight;
  }

const FightTactic& Gothic::fightAi(size_t tactic) const {
  if(fight==nullptr) {
    static const FightTactic empty{};
    return empty;
    }
  return (*fight)[tactic];
  }

const SoundDefinitions& Gothic::sfx() {
  return *instance->soundDef;
  }

const MusicDefinitions& Gothic::musicDef() {
  return *instance->music;
  }

const CameraDefinitions& Gothic::cameraDef() {
  return *instance->camDef;
  }

std::string_view Gothic::messageFromSvm(std::string_view id, int voice) const {
  if(!game)
    return "";
  return game->messageFromSvm(id,voice);
  }

std::string_view Gothic::messageByName(std::string_view id) const {
  if(!game)
    return "";
  return game->messageByName(id);
  }

uint32_t Gothic::messageTime(std::string_view id) const {
  if(!game)
    return 0;
  return game->messageTime(id);
  }

std::string Gothic::messageAudio(std::string_view msg) const {
  if(game != nullptr && game->rules() != nullptr)
    return game->rules()->resolveOutputAudioCue(msg);
  return msg.empty() ? std::string{} : (std::string(msg) + ".WAV");
  }

std::string_view Gothic::defaultWorld() const {
  return wrldDef;
  }

std::string_view Gothic::defaultPlayer() const {
  return plDef;
  }

std::string_view Gothic::defaultSave() const {
  return CommandLine::inst().defaultSave();
  }

std::string_view Gothic::defaultGameDatFile() const {
  return "GOTHIC.DAT";
  }

std::string_view Gothic::defaultOutputUnits() const {
  return ouDef;
  }

std::string_view Gothic::menuMain() const {
  if(game && game->rules())
    return game->rules()->menuMain();
  return ::menuMain;
  }

void Gothic::setupSettings() {
  Resources::waitRecord(); // the first of the handlers: recording reads the options they change
  Resources::configureTextures(Settings::getS("GAME","texture_budget_mb"),Settings::getS("GAME","texture_far_skip_mips"),
                               Settings::getS("GAME","texture_target_mb"),Settings::getS("GAME","texture_screen_mips"),
                               Settings::getS("GAME","texture_lookahead"));
  Resources::censusProfile(defaultGameDatFile(),ouDef,Settings::getI("GAME","language"));
  // Settings::setI/S/F emit onSettingsChanged synchronously. Publish before any
  // same-dispatch actor creation, prepare or input query can consume the change.
  settings.refreshPhysicsFlags();
  if(game!=nullptr)
    game->setupSettings();
  if(auto* activeWorld = world()) {
    activeWorld->physic()->setFurniturePartsEnabled(Settings::physicsFlags().furnitureParts);
    activeWorld->physic()->setMovableVobsEnabled(Settings::physicsFlags().movableVobs);
    activeWorld->physic()->setPhysicsNoiseEnabled(Settings::physicsFlags().physicsNoise);
    activeWorld->physic()->setDestructionEnabled(Settings::physicsFlags().destruction);
    activeWorld->physic()->setBuoyancyEnabled(Settings::physicsFlags().buoyancy);
    activeWorld->physic()->setClothEnabled(Settings::physicsFlags().cloth);
    activeWorld->physic()->setItemWakeEnabled(Settings::physicsFlags().itemWake);
    activeWorld->physic()->setItemDeepestContactEnabled(Settings::physicsFlags().itemDeepestContact);
    activeWorld->physic()->setRagdollBirthGuardEnabled(Settings::physicsFlags().ragdollBirthGuard);
    }

  const float soundVolume = Settings::soundVolume();
  if(sndDev)
    sndDev->setGlobalVolume(soundVolume);

  auto ord  = Settings::getS("GAME","invCatOrder");
  while(!ord.empty()) {
    auto l    = ord.find_first_of(" \t,");
    auto name = ord.substr(0,l);

    if(l!=std::string::npos)
      ord = ord.substr(l+1); else
      ord = std::string_view();

    ItmFlags v = ITM_CAT_NONE;
    if(name=="COMBAT")
      v = ItmFlags(ITM_CAT_NF|ITM_CAT_FF|ITM_CAT_MUN);
    else if(name=="POTION")
      v = ITM_CAT_POTION;
    else if(name=="FOOD")
      v = ITM_CAT_FOOD;
    else if(name=="ARMOR")
      v = ITM_CAT_ARMOR;
    else if(name=="MAGIC")
      v = ITM_CAT_MAGIC;
    else if(name=="RUNE")
      v = ITM_CAT_RUNE;
    else if(name=="DOCS")
      v = ITM_CAT_DOCS;
    else if(name=="OTHER")
      v = ITM_CAT_LIGHT;
    else if(name=="NONE")
      v = ITM_CAT_NONE;
    else
      continue;
    inventoryOrder.push_back(v);
    }
  }

std::unique_ptr<DocumentMenu::Show>& Gothic::getDocument(int id) {
  if(id>=0 && size_t(id)<documents.size())
    return documents[size_t(id)];
  static std::unique_ptr<DocumentMenu::Show> empty;
  return empty;
  }

std::u16string Gothic::nestedPath(const std::initializer_list<const char16_t*> &name, Tempest::Dir::FileType type) {
  return CommandLine::inst().nestedPath(name,type);
  }

void Gothic::bindNativeGameApi(storygraph::NativeExternals& operations) {
  const auto bind = [&](std::string_view name, auto callback) {
    operations.insert_or_assign(storygraph::nativeOperationName(name),
                                storygraph::makeNativeExternal(std::function{callback}));
    };
  bind("concatstrings", [](std::string_view a, std::string_view b) { return Gothic::concatstrings(a, b);});
  bind("inttostring",   [](int i)   { return Gothic::inttostring(i);   });
  bind("floattostring", [](float f) { return Gothic::floattostring(f); });
  bind("inttofloat",    [](int i)   { return Gothic::inttofloat(i);    });
  bind("floattoint",    [](float f) { return Gothic::floattoint(f);    });

  bind("hlp_strcmp",    [](std::string_view a, std::string_view b) { return Gothic::hlp_strcmp(a, b); });
  bind("hlp_random",    [this](int max) { return hlp_random(max); });

  bind("introducechapter", [this](std::string_view title, std::string_view subtitle, std::string_view img, std::string_view sound, int time){ introducechapter(title, subtitle, img, sound, time); });
  bind("playvideo",        [this](std::string_view name){ return playvideo(name); });
  bind("playvideoex",      [this](std::string_view name, bool a, bool b){ return playvideoex(name, a, b); });
  bind("printscreen",      [this](std::string_view msg, int posx, int posy, std::string_view font, int timesec){ return printscreen(msg, posx, posy, font, timesec); });
  bind("printdialog",      [this](int dialognr, std::string_view msg, int posx, int posy, std::string_view font, int timesec){ return printdialog(dialognr, msg, posx, posy, font, timesec); });
  bind("print",            [this](std::string_view msg){ print(msg); });

  bind("doc_create",          [this](){ return doc_create(); });
  bind("doc_createmap",       [this](){ return doc_createmap(); });
  bind("doc_setpage",         [this](int handle, int page, std::string_view img, int scale){ doc_setpage(handle, page, img, scale); });
  bind("doc_setpages",        [this](int handle, int count){ doc_setpages(handle, count); });
  bind("doc_printline",       [this](int handle, int page, std::string_view text){ doc_printline(handle, page, text); });
  bind("doc_printlines",      [this](int handle, int page, std::string_view text){ doc_printlines(handle, page, text); });
  bind("doc_setmargins",      [this](int handle, int page, int left, int top, int right, int bottom, int mul){ doc_setmargins(handle, page, left, top, right, bottom, mul); });
  bind("doc_setfont",         [this](int handle, int page, std::string_view font){ doc_setfont(handle, page, font); });
  bind("doc_setlevel",        [this](int handle, std::string_view level){ doc_setlevel(handle, level); });
  bind("doc_setlevelcoords",  [this](int handle, int left, int top, int right, int bottom){ doc_setlevelcoords(handle, left, top, right, bottom); });
  bind("doc_show",            [this](int handle){ doc_show(handle); });

  bind("exitgame",            [this](){ exitgame(); });

  bind("printdebug",          [this](std::string_view msg){ printdebug(msg); });
  bind("printdebugch",        [this](int ch, std::string_view msg){ printdebugch(ch, msg); });
  bind("printdebuginst",      [this](std::string_view msg){ printdebuginst(msg); });
  bind("printdebuginstch",    [this](int ch, std::string_view msg){ printdebuginstch(ch, msg); });
  }

std::string Gothic::concatstrings(std::string_view a, std::string_view b) {
  return std::string {a} + std::string {b};
  }

std::string Gothic::inttostring(int i){
  return std::to_string(i);
  }

std::string Gothic::floattostring(float f) {
  return std::to_string(f);
  }

int Gothic::floattoint(float f) {
  return static_cast<int>(f);
  }

float Gothic::inttofloat(int i) {
  return static_cast<float>(i);
  }

int Gothic::hlp_random(int max) {
  auto mod = uint32_t(std::max(1, max));
  return static_cast<int32_t>(randGen() % mod);
  }

bool Gothic::hlp_strcmp(std::string_view a, std::string_view b) {
  return a == b;
  }

void Gothic::showChapterBanner(std::string_view title, std::string_view subtitle, std::string_view img, std::string_view sound, int time) {
  if(isMenuBackdrop())
    return;
  std::string effTitle(title);
  std::string effSubtitle(subtitle);
  std::string effImg(img);
  std::string effSound(sound);
  int effTime = time;
  if(game != nullptr && game->rules() != nullptr) {
    if(auto* mr = dynamic_cast<modkit::ModGameRules*>(game->rules()); mr && mr->storyPrograms())
      mr->storyPrograms()->finishChapterChange();
    const int32_t curChapter = game->rules()->storyChapterValue();
    if(game->modHost().hasMods())
      modkit::RpgStoryRuntime::setChapter(game->modHost().stateStore(), curChapter);
    const auto& reg = game->contentRegistry();
    bool patchedChapter = false;
    if(const auto* cd = reg.findChapterByNumber(curChapter); cd != nullptr && !cd->disabled) {
      if(cd->ownerMod != "base_gothic" && cd->ownerMod != "gothic")
        patchedChapter = true;
      else {
        for(const auto& rec : reg.patchHistory()) {
          if(rec.domain == "chapters" && rec.targetId == cd->id) {
            patchedChapter = true;
            break;
            }
          }
        }
      if(patchedChapter) {
        if(!cd->title.empty())    effTitle    = cd->title;
        if(!cd->subtitle.empty()) effSubtitle = cd->subtitle;
        if(!cd->image.empty())    effImg      = cd->image;
        if(!cd->sound.empty())    effSound    = cd->sound;
        if(cd->durationMs > 0)    effTime     = cd->durationMs;
        }
      }
    }
  pendingChapter = true;
  ChapterScreen::Show& s = chapter;
  s.time     = effTime;
  s.sound    = effSound;
  s.img      = effImg;
  s.subtitle = effSubtitle;
  s.title    = effTitle;
  }

void Gothic::introduceChapter(std::string_view title, std::string_view subtitle, std::string_view img, std::string_view sound, int time) {
  introducechapter(title, subtitle, img, sound, time);
  }

void Gothic::introducechapter(std::string_view title, std::string_view subtitle, std::string_view img, std::string_view sound, int time) {
  if(game != nullptr && game->rules() != nullptr && game->modHost().hasMods()) {
    auto& mh = game->modHost();
    const int32_t curChapter  = game->rules()->storyChapterValue();
    if(game->world() != nullptr && (mh.hasChapterEnterHook() || mh.hasEventListener("modkit:chapter_changed"))) {
      modkit::RealWorldAdapter adapter(*game->world());
      auto* mr = dynamic_cast<modkit::ModGameRules*>(game->rules());
      auto* programs = mr ? mr->storyPrograms() : nullptr;
      const auto stored = modkit::RpgStoryRuntime::chapter(mh.stateStore());
      const auto prevChapter = programs ? programs->chapterBeforeIntroduction(curChapter, stored) : stored;
      if(mr != nullptr)
        adapter.setSymbolBridge(mr->symbolBridge());
      adapter.setDocumentHandler([rules = game->rules(), wrld = game->world()](const modkit::DocumentOpenSpec& spec) {
        if(auto* pl = wrld->player())
          return rules->openModDocument(*pl, spec);
        return false;
        });
      adapter.setChapterHandler([this, mr, &mh](int32_t ch, const modkit::ChapterDef* def) {
        if(mr != nullptr && mr->symbolBridge() != nullptr)
          mr->symbolBridge()->setInt("KAPITEL", ch);
        modkit::RpgStoryRuntime::setChapter(mh.stateStore(), ch);
        if(def != nullptr)
          showChapterBanner(def->title, def->subtitle, def->image, def->sound, def->durationMs);
        else
          showChapterBanner("Chapter " + std::to_string(ch), "", "", "", 6000);
        });
      const bool accepted = mh.enterStockChapter(adapter, prevChapter, curChapter, [&] {
        showChapterBanner(title, subtitle, img, sound, time);
        return true;
        });
      if(!accepted) {
        if(prevChapter > 0) {
          if(mr != nullptr && mr->symbolBridge() != nullptr)
            mr->symbolBridge()->setInt("KAPITEL", prevChapter);
          modkit::RpgStoryRuntime::setChapter(mh.stateStore(), prevChapter);
          }
        // Restoring KAPITEL through the symbol bridge also mirrors the write.
        if(programs)
          programs->finishChapterChange();
        }
      return;
      }
    }
  showChapterBanner(title, subtitle, img, sound, time);
  }

bool Gothic::playvideo(std::string_view name) {
  if(!isMenuBackdrop())
    onVideo(name,false);
  return true;
  }

bool Gothic::playvideoex(std::string_view name, bool, bool) {
  if(!isMenuBackdrop())
    onVideo(name,false);
  return true;
  }

bool Gothic::printscreen(std::string_view msg, int posx, int posy, std::string_view font, int timesec) {
  // Script notifications still return normally in the CPU runner, which has no fonts or UI.
  if(Resources::isHeadless())
    return false;
  onPrintScreen(msg,posx,posy,timesec,Resources::font(font, Resources::FontType::Normal, 1));
  return false;
  }

bool Gothic::printdialog(int, std::string_view msg, int posx, int posy, std::string_view font, int timesec) {
  onPrintScreen(msg,posx,posy,timesec,Resources::font(font, Resources::FontType::Normal, 1));
  return false;
  }

void Gothic::print(std::string_view msg) {
  onPrint(msg);
  }

int Gothic::doc_create() {
  for(size_t i=0;i<documents.size();++i){
    if(documents[i]==nullptr){
      documents[i].reset(new DocumentMenu::Show());
      return static_cast<int>(i);
      }
    }
  documents.emplace_back(new DocumentMenu::Show());
  return static_cast<int>(documents.size()) - 1;
  }

int Gothic::doc_createmap() {
  for(size_t i=0;i<documents.size();++i){
    if(documents[i]==nullptr){
      documents[i].reset(new DocumentMenu::Show());
      return static_cast<int>(i);
      }
    }
  documents.emplace_back(new DocumentMenu::Show());
  return static_cast<int>(documents.size())-1;
  }

void Gothic::doc_setpage(int handle, int page, std::string_view img, int scale) {
  //TODO: scale
  (void)scale;

  auto& doc = getDocument(handle);
  if(doc==nullptr)
    return;
  if(page>=0 && size_t(page)<doc->pages.size()){
    auto& pg = doc->pages[size_t(page)];
    pg.img = img;
    pg.flg = DocumentMenu::Flags(pg.flg | DocumentMenu::F_Backgr);
    } else {
    doc->img = img;
    }
  }

void Gothic::doc_setpages(int handle, int count) {
  auto& doc = getDocument(handle);
  if(doc!=nullptr && count>=0 && count<1024){
    doc->pages.resize(size_t(count));
    }
  }

void Gothic::doc_printline(int handle, int page, std::string_view text) {
  auto& doc = getDocument(handle);
  if(doc!=nullptr && page>=0 && size_t(page)<doc->pages.size()){
    doc->pages[size_t(page)].text += text;
    doc->pages[size_t(page)].text += "\n";
    }
  }

void Gothic::doc_printlines(int handle, int page, std::string_view text) {
  auto& doc = getDocument(handle);
  if(doc!=nullptr && page>=0 && size_t(page)<doc->pages.size()){
    doc->pages[size_t(page)].text += text;
    doc->pages[size_t(page)].text += "\n";
    }
  }

void Gothic::doc_setmargins(int handle, int page, int left, int top, int right, int bottom, int mul) {
  bottom *=  mul;
  right  *=  mul;
  top    *=  mul;
  left   *=  mul;

  auto& doc = getDocument(handle);
  if(doc==nullptr)
    return;
  if(page>=0 && size_t(page)<doc->pages.size()){
    auto& pg = doc->pages[size_t(page)];
    pg.margins = Tempest::Margin(left,right,top,bottom);
    pg.flg     = DocumentMenu::Flags(pg.flg | DocumentMenu::F_Margin);
    } else {
    doc->margins = Tempest::Margin(left,right,top,bottom);
    }
  }

void Gothic::doc_setfont(int handle, int page, std::string_view font) {
  auto& doc = getDocument(handle);
  if(doc==nullptr)
    return;

  if(page>=0 && size_t(page)<doc->pages.size()){
    auto& pg = doc->pages[size_t(page)];
    pg.font = font;
    pg.flg  = DocumentMenu::Flags(pg.flg | DocumentMenu::F_Font);
    } else {
    doc->font = font;
    }
  }

void Gothic::doc_show(int handle) {
  auto& doc = getDocument(handle);
  if(doc!=nullptr){
    onShowDocument(*doc);
    doc.reset();
    }

  while(documents.size()>0 && documents.back()==nullptr)
    documents.pop_back();
  }

void Gothic::doc_setlevel(int handle, std::string_view level) {
  auto& doc = getDocument(handle);
  if(doc==nullptr)
    return;

  std::string str {level};
  size_t bg = str.rfind('\\');
  if(bg!=std::string::npos)
    str = str.substr(bg+1);

  for(auto& i:str)
    i = GothicText::asciiLower(i);

  if(auto w = world()) {
    doc->showPlayer = (w->name()==str);
    }
  }

void Gothic::doc_setlevelcoords(int handle, int left, int top, int right, int bottom) {
  auto& doc = getDocument(handle);
  if(doc==nullptr)
    return;
  doc->wbounds = Rect(left,top,right-left,bottom-top);
  }

void Gothic::exitgame() {
  Log::i("Exiting, by script call (`exitgame`)");
  Tempest::SystemApi::exit();
  }

void Gothic::printdebug(std::string_view msg) {
  Log::d("[zspy]: ",msg);
  }

void Gothic::printdebugch(int ch, std::string_view msg) {
  Log::d("[zspy,",ch,"]: ",msg);
  }

void Gothic::printdebuginst(std::string_view msg) {
  Log::d("[zspy]: ",msg);
  }

void Gothic::printdebuginstch(int ch, std::string_view msg) {
  Log::d("[zspy,",ch,"]: ",msg);
  }

const CameraPresets& Gothic::cameraDefinitions() const {
  return cameraDef();
  }

const Def::SoundEffect& Gothic::soundEffect(std::string_view name) const {
  return sfx()[name];
  }

int64_t Gothic::worldTime() const {
  const auto* w = viewWorld();
  return (w!=nullptr ? w->time() : gtime(8,0)).toInt();
  }

uint64_t Gothic::worldTickCount() const {
  const auto* w = viewWorld();
  return w!=nullptr ? w->tickCount() : uint64_t();
  }

float Gothic::worldRainIntensity() const {
  const auto* w = viewWorld();
  return w!=nullptr ? w->rainIntensity() : 0.f;
  }

DynamicWorld* Gothic::physicsWorld() const {
  const auto* w = viewWorld();
  return w!=nullptr ? w->physic() : nullptr;
  }
