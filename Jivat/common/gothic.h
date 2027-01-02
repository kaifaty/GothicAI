#pragma once

#include <string>
#include <memory>
#include <random>
#include <thread>
#include <exception>
#include <functional>
#include <span>
#include <string_view>
#include <utility>

#include <Tempest/Signal>
#include <Tempest/Dir>

#include "settings.h"
#include "gameservices.h"
#include "game/gamehost.h"
#include "game/gamescript_nativecall.h"

#include "game/chronicle.h"
#include "game/gamesession.h"
#include "modkit/contentregistry.h"
#include "world/world.h"

#include <filesystem>
#include <optional>
#include "ui/documentmenu.h"
#include "ui/chapterscreen.h"
#include "sound/soundfx.h"

class CameraDefinitions;
class SoundDefinitions;
class VisualFxDefinitions;
class ParticlesDefinitions;
class MusicDefinitions;
class FightAi;
class IniFile;
class Serialize;
struct PhysicsNoise;
struct HeroDeed;

class Gothic final : public GameServices, public GameHost {
  public:
    Gothic();
    ~Gothic();

    static Gothic& inst();

    using LoadState = GameHost::LoadState;

    bool         isInGame() const override;
    bool         isInGameAndAlive() const override;

    LoadState                      loadState() const override { return checkLoading(); }
    bool                           isPaused() const override { return isPause(); }
    float                          widgetInterfaceScale(const Tempest::Widget* w) const override { return interfaceScale(w); }
    const QuestLog*                activeQuestLog() const override { return questLog(); }
    World*                         activeWorld() const override;
    Npc*                           activePlayer() override { return player(); }
    Camera*                        activeCamera() override { return camera(); }
    const modkit::ContentRegistry* activeUiRegistry() const noexcept override { return &uiRegistry(); }
    std::string_view               menuMainName() const override { return menuMain(); }
    std::span<const std::string_view> ungroupedGround() const override;
    // Those of the base game; the program sets them before the first world. names must outlive this object.
    void                           setUngroupedGround(std::span<const std::string_view> names) { baseGround = names; }
    bool                           simulatesWater(std::string_view world) const override;
    // The worlds of the base game whose water does; the program sets them as those above.
    void                           setSimulatedWater(std::span<const std::string_view> worlds) { flowingWorlds = worlds; }
    const WaterSoundNames&         waterSounds() const override { return runningWater; }
    void                           setWaterSounds(const WaterSoundNames& names) { runningWater = names; }
    std::string_view               defaultUiLocale() const noexcept override;
    const NativeBaseCatalog::Profile* saveGameProfile() const noexcept override;
    const std::vector<std::string>* stockStringTable(std::string_view name) const noexcept override;
    const modkit::ModHost*         activeModHost() const override;
    IStoryScriptHost*              sessionStoryHost(GameSession& session) override;
    IStoryScriptHost*              activeStoryHost() const override;
    bool                           hasSession() const override { return game != nullptr; }
    uint64_t                       sessionTickCount() const override;
    uint32_t                       remapSavedItemId(uint32_t id) const override;
    uint32_t                       remapSavedNpcId(uint32_t id) const override;
    std::vector<::DlgChoice>       updateDialogChoices(const ::DlgChoice& dlg, Npc& player, Npc& npc) override;
    DlgExecResult                  execDialogChoice(const ::DlgChoice& dlg, Npc& player, Npc& npc) override;
    std::string_view               gameDefaultWorld() const override { return defaultWorld(); }
    void                           gameSave(std::string_view slot, std::string_view usrName) override { save(slot, usrName); }
    void                           gameLoad(std::string_view slot) override { load(slot); }
    void                           gameQuickSave() override { quickSave(); }
    void                           gameQuickLoad() override { quickLoad(); }
    void                           startGameSession(std::string_view w) override { onStartGame(w); }
    void                           exitGameSession() override;
    Tempest::SoundEffect           loadSessionSound(std::unique_ptr<Tempest::SoundProducer>&& src) override;

    std::string_view defaultWorld()       const;
    std::string_view defaultPlayer()      const;
    std::string_view defaultSave()        const;
    std::string_view defaultGameDatFile() const;
    std::string_view defaultOutputUnits() const;

    bool                         isStandaloneGame() const noexcept override { return standaloneGame.has_value(); }
    const modkit::ModManifest*   standaloneGameManifest() const noexcept override { return standaloneGame ? &*standaloneGame : nullptr; }
    const std::filesystem::path& standaloneGameDir() const noexcept override { return standaloneDir; }
    std::string_view             standaloneGameTitle() const noexcept override;
    std::unique_ptr<GameSession> createRpgSession(std::string world) const;
    std::unique_ptr<GameSession> createRpgSession(Serialize& archive) const;
    std::unique_ptr<GameRules>   createStandaloneRules() const;

    void                           initFrontendUi();
    void                           refreshFrontendUi();
    void                           refreshModStackDirs(bool includeContentLayers = true);
    void                           reloadGlobalDataDefinitions(bool retainLiveDefs = false);
    bool                           reloadModData(std::string& report) override;
    bool                           previewModReload(std::string& report) override;
    bool                           reloadModFull(std::string& report) override;
    bool                           consumePendingFullModReload() noexcept;
    const modkit::ContentRegistry& uiRegistry() const noexcept;

    std::string_view menuMain() const;

    void         setGame(std::unique_ptr<GameSession> &&w);
    auto         clearGame() -> std::unique_ptr<GameSession>;

    auto         gameSession() const -> const GameSession*;
    auto         gameSession() -> GameSession*;
    const World* world() const;
    World*       world() override;
    WorldView*   worldView() const override;
    const BloodDecalSource* bloodDecalSource() const override;
    Npc*         player() override;
    const CameraTarget* cameraTarget() override;
    Camera*      camera() override;
    void         cameraProjection(Tempest::Matrix4x4& proj) override;
    bool         cameraShake(Tempest::Vec3& shake) override;
    auto         questLog() const -> const QuestLog*;
    std::string  takeModLoadWarning();
    // the hero's chronicle for the diary (ai_bridge keeps it fresh; empty without the server)
    auto         chronicle() const -> const ChronicleData& override { return chronicleBook; }
    void         setChronicle(ChronicleData data) override { chronicleBook = std::move(data); }

    void         setupGlobalScripts();

    auto         loadingBanner() const -> const Tempest::Texture2d* override;
    int          loadingProgress() const override;
    void         setLoadingProgress(int v);

    void         prefetchAnimationSound(std::string_view name) override;
    bool         prepareSoundFx(std::string_view name) override;
    SoundFx*     loadSoundFx   (std::string_view name) override;
    SoundFx*     loadSoundWavFx(std::string_view name) override;

    auto         loadParticleFx(std::string_view name, bool relaxed=false) -> const ParticleFx* override;
    auto         loadParticleFx(const ParticleFx* base, const VisualFx::Key* key) -> const ParticleFx* override;
    auto         loadVisualFx  (std::string_view name) -> const VisualFx* override;

    void         emitGlobalSound(std::string_view   sfx) override;
    void         emitGlobalSound(const SoundFx*     sfx) override;
    void         emitGlobalSound(const Tempest::Sound& sfx) override;

    void         emitGlobalSoundWav(std::string_view wav) override;
    void         emitPrintScreen(std::string_view msg, int x, int y, int time, const GthFont& font) override { onPrintScreen(msg, x, y, time, font); }
    void         emitVideo(std::string_view name, bool screenBlend = false) override { onVideo(name, screenBlend); }

    static auto  invCatOrder()  -> const std::vector<ItmFlags>&;

    void         pushPause() override;
    void         popPause() override;
    bool         isPause() const override;

    bool         isMarvinEnabled() const override;
    void         setMarvinEnabled(bool m) override;

    static float interfaceScale(const Tempest::Widget* w);

    bool         isGodMode() const override { return godMode; }
    void         setGodMode(bool g) { godMode = g; }
    // a scene of its own (the AI bridge's endings): no bars, no focus, no messages over it
    bool         isHudHidden() const override { return hudHidden; }
    void         setHudHidden(bool h) override { hudHidden = h; }

    void         toggleDesktop() { desktop = !desktop; }
    bool         isDesktop() const override { return desktop; }

    bool         doFrate() const override { return showFpsCounter; }
    void         setFRate(bool f) { showFpsCounter = f; }

    bool         doClock() const override { return showTime; }
    void         setClock(bool t) { showTime = t; }

    bool         doVobBox() const { return vobBox; }
    void         setVobBox(bool v) { vobBox = v; }

    bool         doVobRays() const { return vobRays; }
    void         setVobRays(bool v) { vobRays = v; }

    bool         doMeleeBladeDraw() const override { return meleeBladeDraw; }
    void         setMeleeBladeDraw(bool v) { meleeBladeDraw = v; }
    bool         doMeleeBladeLabels() const override { return meleeBladeLabels; }
    void         setMeleeBladeLabels(bool v) { meleeBladeLabels = v; }

    bool         isBenchmarkMode() const override;
    bool         isBenchmarkModeCi() const;
    void         setBenchmarkMode(Benchmark b);

    LoadState    checkLoading() const;
    bool         finishLoading(bool gameParity = true);
    bool         portalTransit() const { return inPortal; }
    void         startLoad(std::string_view banner, const std::function<std::unique_ptr<GameSession>(std::unique_ptr<GameSession>&&)> f,
                           bool portal=false);
    void         startSave(Tempest::Texture2d&& tex, const std::function<std::unique_ptr<GameSession>(std::unique_ptr<GameSession>&&)> f);
    void         cancelLoading();

    bool         tick(uint64_t dt) override;

    void         updateAnimation(uint64_t dt) override;
    void         quickSave();
    void         quickLoad();
    void         save(std::string_view slot, std::string_view usrName);
    void         load(std::string_view slot);

    auto          updateDialog(const DlgChoice& dlg, Npc& player, Npc& npc) -> std::vector<DlgChoice>;
    DlgExecResult dialogExec  (const DlgChoice& dlg, Npc& player, Npc& npc);

    void         openDialogPipe (Npc& player, Npc& npc, AiOuputPipe*& pipe) override;
    bool         isNpcInDialog(const Npc& npc) const override;
    bool         isInDialog() const override;
    bool         isDialogActive() const override;
    ParticleNameCheck particleNameCheck() override;

    Tempest::Signal<void(std::string_view)>                             onStartGame;
    Tempest::Signal<void(std::string_view)>                             onLoadGame;
    Tempest::Signal<void(std::string_view,std::string_view)>            onSaveGame;

    Tempest::Signal<void(std::string_view,int,int,int,const GthFont&)>  onPrintScreen;
    Tempest::Signal<void(std::string_view, bool)>                       onVideo;

    Tempest::Signal<void(const ChapterScreen::Show&)>                   onIntroChapter;
    Tempest::Signal<void(const DocumentMenu::Show&)>                    onShowDocument;
    Tempest::Signal<void(Npc&,Interactive&)>                            onOpenCrafting;
    std::function<void(Npc&,Interactive&)>                              openInventoryFn;
    std::function<bool(Npc&,Npc&)>                                      ransackInventoryFn;
    std::function<void()>                                               closeInventoryFn;
    Tempest::Signal<void(const modkit::PanelSpec&)>                     onShowModPanel;
    Tempest::Signal<void()>                                             onCloseModPanel;
    Tempest::Signal<void(const modkit::HudWidgetSpec&)>                 onSetModHud;
    Tempest::Signal<void(std::string_view)>                             onRemoveModHud;
    Tempest::Signal<void(std::string_view)>                             onClearModHud;
    Tempest::Signal<void()>                                             onSessionExit;

    Tempest::Signal<void()>                                             onBenchmarkFinished;

    bool printscreen(std::string_view msg, int posx, int posy, std::string_view font, int timesec);
    void showChapterBanner(std::string_view title, std::string_view subtitle,
                           std::string_view img, std::string_view sound, int time);
    void introduceChapter(std::string_view title, std::string_view subtitle,
                          std::string_view img, std::string_view sound, int time) override;

    std::string_view                      messageFromSvm(std::string_view id, int voice) const;
    std::string_view                      messageByName (std::string_view id) const override;
    uint32_t                              messageTime   (std::string_view id) const override;
    std::string                           messageAudio  (std::string_view msg) const override;

    static std::u16string                 nestedPath(const std::initializer_list<const char16_t*> &name, Tempest::Dir::FileType type);
    void                                  bindNativeGameApi(storygraph::NativeExternals& operations);

    static const FightAi&                 fai();
    static const SoundDefinitions&        sfx();
    static const MusicDefinitions&        musicDef();
    static const CameraDefinitions&       cameraDef();

    const CameraPresets& cameraDefinitions() const override;
    const MusicDefinitions* musicDefinitions() const override { return music.get(); }
    const Def::SoundEffect& soundEffect(std::string_view name) const override;
    int64_t worldTime() const override;
    uint64_t worldTickCount() const override;
    float worldRainIntensity() const override;
    DynamicWorld* physicsWorld() const override;

  private:
    std::span<const std::string_view>       baseGround;
    std::span<const std::string_view>       flowingWorlds;
    WaterSoundNames                         runningWater;
    void emitHeroDeed(const HeroDeed& deed) override;
    void emitCombatHit(Npc& npc, Npc& other, int32_t lost, std::string_view kind) override;
    void emitNpcDied(Npc& npc, Npc* killer) override;
    void emitObservedPerception(Npc& npc, Npc& player, Npc* victim, PercType type) override;
    void emitExternalPerception(Npc& npc, Npc& player, Npc* victim, PercType type) override;
    void emitPhysicsNoiseHeard(Npc& npc, const PhysicsNoise& noise) override;
    void emitPrint(std::string_view text) override;
    bool takePerception(Npc& npc, Npc& player, Npc* victim, PercType type, const HeroDeed* deed) override;
    bool setMusic(std::string_view name, uint8_t tags) override;
    const FightTactic& fightAi(size_t tactic) const override;
    const std::vector<ItmFlags>& inventoryCategoryOrder() const override;
    Camera* sessionCamera(GameSession& session) override;
    GameRules* sessionRules(GameSession& session) override;
    const WorldRegions* sessionRegions(GameSession& session) override;
    uint64_t sessionTickCount(GameSession& session) const override;
    const uint64_t* sessionTickCountPtr(GameSession& session) const override;
    gtime sessionTime(GameSession& session) const override;
    void setSessionTime(GameSession& session, gtime time) override;
    void changeWorld(GameSession& session, std::string_view world, std::string_view waypoint) override;
    Tempest::SoundEffect loadSound(GameSession& session, const Tempest::Sound& sound) override;
    Tempest::SoundEffect loadSound(GameSession& session, const SoundFx& sound, bool& looped) override;
    void updateListenerPos(GameSession& session, const Camera::ListenerPos& position) override;
    modkit::IdGenerator* sessionModIds(GameSession& session) override;
    modkit::ContentRegistry* sessionContentRegistry(GameSession& session) override;
    const modkit::ContentRegistry* sessionContentRegistry(const GameSession& session) const override;
    modkit::ModHost* sessionModHost(GameSession& session) override;
    const modkit::ModHost* sessionModHost(const GameSession& session) const override;
    void openCraftingMenu(Npc& player, Interactive& station) override;
    bool openInventory(Npc& player, Interactive& container) override;
    bool ransackInventory(Npc& player, Npc& other) override;
    void closeInventory() override;
    void notifyBenchmarkFinished() override;
    void syncModQuest(GameSession& session, const modkit::QuestRuntimeState& quest, std::string_view newEntry) override;
    bool setModNpcRoutine(GameSession& session, Npc& npc, std::string_view routineName) override;
    void emitModFact(const modkit::ModFact& fact) override;
    void emitModCatalogChanged() override;
    void showModPanel(const modkit::PanelSpec& spec) override;
    void closeModPanel() override;
    void setModHud(const modkit::HudWidgetSpec& spec) override;
    void removeModHud(std::string_view hudId) override;
    void clearModHud(std::string_view modId) override;

    Settings                                settings;
    std::mt19937                            randGen;
    uint16_t                                pauseSum=0;
    bool                                    isMarvin       = false;
    bool                                    godMode        = false;
    bool                                    hudHidden      = false;
    bool                                    desktop        = false;
    bool                                    showFpsCounter = false;
    bool                                    showTime       = false;
    bool                                    vobBox         = false;
    bool                                    vobRays        = false;
    bool                                    meleeBladeDraw = false;
    bool                                    meleeBladeLabels = true;
    Benchmark                               isBenchmark    = Benchmark::None;

    std::string                             wrldDef, plDef, ouDef;

    std::unique_ptr<IniFile>                modFile;
    std::unique_ptr<IniFile>                systemPackIniFile;
    std::optional<modkit::ModManifest>      standaloneGame;
    std::filesystem::path                   standaloneDir;

    Tempest::Texture2d                      loadTex;
    Tempest::Texture2d                      saveTex;
    bool                                    inPortal = false;
    std::atomic_int                         loadProgress{0};
    std::thread                             loaderTh;
    std::exception_ptr                      baseLoadError;
    std::atomic<LoadState>                  loadingFlag{LoadState::Idle};
    bool                                    loadingWorld = false;

    std::unique_ptr<GameSession>            game, pendingGame;
    modkit::ContentRegistry                 frontendRegistry;
    ChronicleData                           chronicleBook;
    std::unique_ptr<FightAi>                fight;
    std::unique_ptr<CameraDefinitions>      camDef;
    std::unique_ptr<SoundDefinitions>       soundDef;
    std::unique_ptr<VisualFxDefinitions>    vfxDef;
    std::unique_ptr<ParticlesDefinitions>   particleDef;
    std::unique_ptr<MusicDefinitions>       music;
    std::vector<std::unique_ptr<FightAi>>              retiredFight;
    std::vector<std::unique_ptr<CameraDefinitions>>    retiredCamDef;
    std::vector<std::unique_ptr<SoundDefinitions>>     retiredSoundDef;
    std::vector<std::unique_ptr<VisualFxDefinitions>>  retiredVfxDef;
    std::vector<std::unique_ptr<ParticlesDefinitions>> retiredParticleDef;
    std::vector<std::unique_ptr<MusicDefinitions>>     retiredMusic;

    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
      size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
      size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
      };
    using SoundFxMap = std::unordered_map<std::string,SoundFx,TransparentStringHash,std::equal_to<>>;

    std::mutex                              syncSnd;
    std::unique_ptr<Tempest::SoundDevice>    sndDev;
    SoundFx::Cache                         soundBuffers;
    SoundFxMap                              sndFxCache;
    SoundFxMap                              sndWavCache;
    std::vector<Tempest::SoundEffect>       sndStorage;

    std::vector<std::unique_ptr<DocumentMenu::Show>> documents;
    ChapterScreen::Show                     chapter;
    bool                                    pendingChapter=false;
    bool                                    pendingFullModReload=false;

    std::vector<ItmFlags>                   inventoryOrder;

    static Gothic*                          instance;

    void                                    implStartLoadSave(std::string_view banner,
                                                              bool load,
                                                              const std::function<std::unique_ptr<GameSession>(std::unique_ptr<GameSession>&&)> f);

    void                                    setupSettings();

    auto                                    getDocument(int id) -> std::unique_ptr<DocumentMenu::Show>&;

    friend class MenuRoot;

    static std::string                      concatstrings     (std::string_view a, std::string_view b);
    static std::string                      inttostring       (int i);
    static std::string                      floattostring     (float f);
    static int                              floattoint        (float f);
    static float                            inttofloat        (int i);

    static bool                             hlp_strcmp        (std::string_view a, std::string_view b);
    int                                     hlp_random        (int max);

    void                                    introducechapter  (std::string_view title, std::string_view subtitle, std::string_view img, std::string_view sound, int time);
    bool                                    playvideo         (std::string_view name);
    bool                                    playvideoex       (std::string_view name, bool screenBlend, bool exitSession);
    bool                                    printdialog       (int dialognr, std::string_view msg, int posx, int posy, std::string_view font, int timesec);
    void                                    print             (std::string_view msg);

    int                                     doc_create        ();
    int                                     doc_createmap     ();
    void                                    doc_setpage       (int handle, int page, std::string_view img, int scale);
    void                                    doc_setpages      (int handle, int count);
    void                                    doc_printline     (int handle, int page, std::string_view text);
    void                                    doc_printlines    (int handle, int page, std::string_view text);
    void                                    doc_setmargins    (int handle, int page, int left, int top, int right, int bottom, int mul);
    void                                    doc_setfont       (int handle, int page, std::string_view font);
    void                                    doc_setlevel      (int handle, std::string_view level);
    void                                    doc_setlevelcoords(int handle, int left, int top, int right, int bottom);
    void                                    doc_show          (int handle);

    void                                    exitgame          ();

    void                                    printdebug        (std::string_view msg);
    void                                    printdebugch      (int ch, std::string_view msg);
    void                                    printdebuginst    (std::string_view msg);
    void                                    printdebuginstch  (int ch, std::string_view msg);
  };
