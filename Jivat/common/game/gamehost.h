#pragma once

#include <Tempest/Signal>
#include <Tempest/SoundEffect>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "camera.h"
#include "game/chronicle.h"
#include "game/fighttactic.h"
#include "game/scripttypes.h"
#include "gametime.h"
#include "rpgvocabulary.h"

class AiOuputPipe;
class GameRules;
class GameSession;
class WorldRegions;
class GthFont;
class IStoryScriptHost;
class Interactive;
class MusicDefinitions;
class Npc;
class QuestLog;
class Serialize;
class SoundFx;
class World;
struct HeroDeed;
struct PhysicsNoise;
namespace NativeBaseCatalog {
struct Profile;
}
namespace Tempest {
class SoundProducer;
class Texture2d;
class Widget;
}
namespace modkit {
class ContentRegistry;
class IdGenerator;
class ModHost;
struct ModFact;
struct ModManifest;
struct PanelSpec;
struct HudWidgetSpec;
struct QuestRuntimeState;
}

// Files of the looping recordings of running water, mono, and the names of the placed sources that they stand for.
// An empty name is silence. The names outlive the host.
struct WaterSoundNames {
  std::string_view                  reach, rapid, fall;
  std::span<const std::string_view> replaced;
  };

// Services supplied by the game program to the RPG framework and the AI bridge. Without a host,
// modes and dialogs are off, sounds are empty and notifications have no listeners.
class GameHost {
  public:
    enum class LoadState : int {
      Idle       = 0,
      Loading    = 1,
      Saving     = 2,
      Finalize   = 3,
      FailedLoad = 4,
      FailedSave = 5
      };

    using ParticleNameCheck = std::function<bool(std::string_view, const std::filesystem::path&,
                                               const std::filesystem::path&, std::vector<std::string>&)>;
    virtual ~GameHost() { if(instance==this) instance = nullptr; }

    static GameHost& inst() {
      static GameHost empty(nullptr);
      return instance!=nullptr ? *instance : empty;
      }

    virtual LoadState loadState() const { return LoadState::Idle; }
    virtual bool isInGame() const { return false; }
    virtual bool isInGameAndAlive() const { return false; }
    virtual bool isPaused() const { return false; }
    virtual void pushPause() {}
    virtual void popPause() {}
    virtual bool isHudHidden() const { return false; }
    virtual void setHudHidden(bool) {}
    virtual bool isDesktop() const { return false; }
    virtual bool doFrate() const { return false; }
    virtual bool doClock() const { return false; }
    virtual float widgetInterfaceScale(const Tempest::Widget*) const { return 1.f; }
    virtual bool isStandaloneGame() const noexcept { return false; }
    virtual const modkit::ModManifest* standaloneGameManifest() const noexcept { return nullptr; }
    virtual const std::filesystem::path& standaloneGameDir() const noexcept {
      static const std::filesystem::path empty{};
      return empty;
      }
    virtual std::string_view standaloneGameTitle() const noexcept { return {}; }
    virtual const modkit::ContentRegistry* activeUiRegistry() const noexcept { return nullptr; }
    virtual std::string_view menuMainName() const { return {}; }
    // Full names of the game's ground materials that belong to no material group.
    virtual std::span<const std::string_view> ungroupedGround() const { return {}; }
    // Whether rivers and lakes of this world flow by the solver near the camera. Its water map must hold water that way.
    virtual bool simulatesWater(std::string_view /*world*/) const { return true; }
    // The game's recordings of running water. Without them it is silent.
    virtual const WaterSoundNames& waterSounds() const { static const WaterSoundNames none; return none; }
    virtual const Tempest::Texture2d* loadingBanner() const { return nullptr; }
    virtual int loadingProgress() const { return 0; }
    virtual std::string_view defaultUiLocale() const noexcept { return "default"; }
    virtual const NativeBaseCatalog::Profile* saveGameProfile() const noexcept { return nullptr; }
    virtual const std::vector<std::string>* stockStringTable(std::string_view) const noexcept { return nullptr; }
    virtual const QuestLog* activeQuestLog() const { return nullptr; }
    virtual const ChronicleData& chronicle() const {
      static const ChronicleData empty{};
      return empty;
      }
    virtual void setChronicle(ChronicleData) {}
    virtual World* activeWorld() const { return nullptr; }
    virtual Npc* activePlayer() { return nullptr; }
    virtual Camera* activeCamera() { return nullptr; }
    virtual const modkit::ModHost* activeModHost() const { return nullptr; }
    virtual IStoryScriptHost* sessionStoryHost(GameSession&) { return nullptr; }
    virtual IStoryScriptHost* activeStoryHost() const { return nullptr; }
    virtual bool hasStoryScript() const { return activeStoryHost() != nullptr; }
    virtual bool hasSession() const { return false; }
    virtual uint64_t sessionTickCount() const { return 0; }
    virtual uint32_t remapSavedItemId(uint32_t id) const { return id; }
    virtual uint32_t remapSavedNpcId(uint32_t id) const { return id; }
    virtual std::vector<::DlgChoice> updateDialogChoices(const ::DlgChoice&, Npc&, Npc&) { return {}; }
    virtual DlgExecResult execDialogChoice(const ::DlgChoice&, Npc&, Npc&) { return {}; }
    virtual std::string_view messageByName(std::string_view) const { return {}; }
    virtual uint32_t messageTime(std::string_view) const { return 0; }
    virtual std::string messageAudio(std::string_view) const { return {}; }
    virtual std::string_view gameDefaultWorld() const { return {}; }
    virtual void gameSave(std::string_view, std::string_view) {}
    virtual void gameLoad(std::string_view) {}
    virtual void gameQuickSave() {}
    virtual void gameQuickLoad() {}
    virtual void startGameSession(std::string_view) {}
    virtual void exitGameSession() {}
    virtual void introduceChapter(std::string_view /*title*/, std::string_view /*subtitle*/,
                                  std::string_view /*img*/, std::string_view /*sound*/, int /*time*/) {}
    virtual Tempest::SoundEffect loadSessionSound(std::unique_ptr<Tempest::SoundProducer>&&) { return {}; }

    virtual bool isMarvinEnabled() const { return false; }
    virtual void setMarvinEnabled(bool) {}
    virtual bool isBenchmarkMode() const { return false; }
    virtual void notifyBenchmarkFinished() {}
    virtual bool isGodMode() const { return false; }
    virtual bool doMeleeBladeDraw() const { return false; }
    virtual bool doMeleeBladeLabels() const { return false; }

    virtual bool isNpcInDialog(const Npc&) const { return false; }
    virtual bool isInDialog() const { return false; }
    virtual bool isDialogActive() const { return false; }
    virtual ParticleNameCheck particleNameCheck() { return {}; }
    virtual void openDialogPipe(Npc&, Npc&, AiOuputPipe*& pipe) { pipe = nullptr; }
    AiOuputPipe* openDlgOuput(Npc& player, Npc& npc) {
      AiOuputPipe* pipe = nullptr;
      openDialogPipe(player,npc,pipe);
      return pipe;
      }

    virtual void emitHeroDeed(const HeroDeed&) {}
    virtual void emitCombatHit(Npc&, Npc&, int32_t, std::string_view) {}
    virtual void emitNpcDied(Npc&, Npc*) {}
    virtual void emitObservedPerception(Npc&, Npc&, Npc*, PercType) {}
    virtual void emitExternalPerception(Npc&, Npc&, Npc*, PercType) {}
    virtual void emitPhysicsNoiseHeard(Npc&, const PhysicsNoise&) {}
    virtual void emitPrint(std::string_view) {}
    virtual bool takePerception(Npc&, Npc&, Npc*, PercType, const HeroDeed*) { return false; }

    virtual void prefetchAnimationSound(std::string_view) {}
    virtual bool prepareSoundFx(std::string_view) { return true; }
    virtual SoundFx* loadSoundFx(std::string_view) { return nullptr; }
    virtual SoundFx* loadSoundWavFx(std::string_view) { return nullptr; }
    virtual void emitGlobalSound(std::string_view) {}
    virtual void emitGlobalSound(const SoundFx*) {}
    virtual void emitGlobalSound(const Tempest::Sound&) {}
    virtual void emitGlobalSoundWav(std::string_view) {}
    virtual void emitPrintScreen(std::string_view, int, int, int, const GthFont&) {}
    virtual void emitVideo(std::string_view, bool = false) {}
    virtual const MusicDefinitions* musicDefinitions() const { return nullptr; }
    virtual bool setMusic(std::string_view, uint8_t) { return false; }
    virtual const FightTactic& fightAi(size_t tactic) const {
      (void)tactic;
      static const FightTactic empty{};
      return empty;
      }

    virtual const std::vector<ItmFlags>& inventoryCategoryOrder() const {
      static const std::vector<ItmFlags> empty;
      return empty;
      }
    // False means no simulation time elapsed. Skip movement and animation.
    virtual bool tick(uint64_t) { return true; }
    virtual void updateAnimation(uint64_t) {}

    // A loading session need not be the current session. Keep its identity;
    // Gothic's session and script types cross this boundary only opaquely.
    virtual Camera* sessionCamera(GameSession&) { return nullptr; }
    virtual GameRules* sessionRules(GameSession&) { return nullptr; }
    virtual const WorldRegions* sessionRegions(GameSession&) { return nullptr; }
    virtual uint64_t sessionTickCount(GameSession&) const { return 0; }
    virtual const uint64_t* sessionTickCountPtr(GameSession&) const { return nullptr; }
    virtual gtime sessionTime(GameSession&) const { return gtime(); }
    virtual void setSessionTime(GameSession&, gtime) {}
    virtual void changeWorld(GameSession&, std::string_view, std::string_view) {}
    virtual Tempest::SoundEffect loadSound(GameSession&, const Tempest::Sound&) { return {}; }
    virtual Tempest::SoundEffect loadSound(GameSession&, const SoundFx&, bool& looped) { looped = false; return {}; }
    virtual void updateListenerPos(GameSession&, const Camera::ListenerPos&) {}
    virtual modkit::IdGenerator* sessionModIds(GameSession&) { return nullptr; }
    virtual modkit::ContentRegistry* sessionContentRegistry(GameSession&) { return nullptr; }
    virtual const modkit::ContentRegistry* sessionContentRegistry(const GameSession&) const { return nullptr; }
    virtual modkit::ModHost* sessionModHost(GameSession&) { return nullptr; }
    virtual const modkit::ModHost* sessionModHost(const GameSession&) const { return nullptr; }
    virtual void openCraftingMenu(Npc&, Interactive&) {}
    virtual bool openInventory(Npc&, Interactive&) { return false; }
    virtual bool ransackInventory(Npc&, Npc&) { return false; }
    virtual void closeInventory() {}
    virtual void syncModQuest(GameSession&, const modkit::QuestRuntimeState&, std::string_view) {}
    virtual bool setModNpcRoutine(GameSession&, Npc&, std::string_view) { return false; }
    virtual void emitModFact(const modkit::ModFact&) {}
    virtual void emitModCatalogChanged() {}
    virtual void showModPanel(const modkit::PanelSpec&) {}
    virtual void closeModPanel() {}
    virtual void setModHud(const modkit::HudWidgetSpec&) {}
    virtual void removeModHud(std::string_view) {}
    virtual void clearModHud(std::string_view) {}
    virtual bool reloadModData(std::string& report) {
      report = "Mod data reload unavailable";
      return false;
      }
    // Reports what reloadModData() would do, without doing it. False only when it cannot be checked.
    virtual bool previewModReload(std::string& report) {
      report = "Mod reload preview unavailable";
      return false;
      }
    virtual bool reloadModFull(std::string& report) {
      report = "Mod full reload unavailable";
      return false;
      }

    Tempest::Signal<void(uint64_t)>                                     onTick;
    Tempest::Signal<void()>                                             onWorldLoaded;
    Tempest::Signal<void()>                                             onStartLoading;
    Tempest::Signal<void()>                                             onSessionUnload;  // the session and its sound device are about to go
    Tempest::Signal<void(Npc&,Npc&,Npc*,PercType)>                      onExternalPerception;
    Tempest::Signal<void(Npc&,Npc&,Npc*,PercType)>                      onObservedPerception;
    Tempest::Signal<void(Npc&,const PhysicsNoise&)>                     onPhysicsNoiseHeard;
    Tempest::Signal<void(Npc&,Npc&,int32_t,std::string_view)>           onCombatHit;
    Tempest::Signal<void(Npc&,Npc*)>                                    onNpcDied;
    Tempest::Signal<void(const HeroDeed&)>                              onHeroDeed;
    Tempest::Signal<void(const modkit::ModFact&)>                       onModFact;
    Tempest::Signal<void()>                                             onModCatalogChanged;
    Tempest::Signal<void(std::string_view)>                             onPrint;
    Tempest::Signal<void(Npc&,Npc&,AiOuputPipe*&)>                      onDialogPipe;
    Tempest::Signal<void(const ::DlgChoice&,Npc&,Npc&)>                 onDialogChosen;

    std::function<bool(Npc&,Npc&,Npc*,PercType,const HeroDeed*)>         interceptPerception;
    std::function<bool(Npc&,std::string_view,std::string_view,Npc*,bool)> interceptSvm;
    std::function<bool(std::string_view,std::string&)>                   consoleCommandFn;
    std::function<bool(std::string_view,std::string_view&,uint32_t&)>    externalMessageFn;
    std::function<bool(std::string_view kind)>                           takeGameEnd;
    std::function<std::vector<std::string>()>                            dialogEntriesFn;
    std::function<bool(size_t)>                                          dialogPickFn;
    std::function<void(Serialize&)>                                      saveExtFn;
    std::function<void(Serialize*)>                                      sessionStartFn;
    std::function<void(const ::DlgChoice&,Npc&,Npc&)>                    dialogExtraExecFn;
    std::function<void(const ::DlgChoice&,std::vector<::DlgChoice>&)>    dialogExtraChoicesFn;
    std::function<bool(uint32_t,int32_t&)>                               dialogScriptFn;
    std::function<void(bool ran,bool failed)>                            dialogStockResultFn;
    std::function<void(const DialogNodeRef&,bool&)>                      dialogFilterFn;
    std::function<bool(const DialogNodeRef&,int32_t)>                    dialogChoiceFilterFn;
    std::function<void(uint32_t,bool,std::vector<::DlgChoice>&)>         dialogExtraFn;
    std::function<bool(const Npc*)>                                      isNpcInDialogFn;
    std::function<bool()>                                                isDialogActiveFn = [] { return false; };

  protected:
    GameHost() { instance = this; }

  private:
    explicit GameHost(std::nullptr_t) {}
    inline static GameHost* instance = nullptr;
  };
