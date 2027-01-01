#pragma once

#include <Tempest/Pixmap>
#include <Tempest/Sound>
#include <Tempest/SoundDevice>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>

#include "game/scripttypes.h"
#include "modkit/contentregistry.h"
#include "modkit/entityid.h"
#include "modkit/modhost.h"
#include "camera.h"
#include "gametime.h"

enum class PlayerId : uint32_t;
struct PlayerCommand;
class AiOuputPipe;
class GameRules;
class World;
class WorldRegions;
struct PreparedWorld;
class WorldView;
class Npc;
class Serialize;
class GSoundEffect;
class SoundFx;
class ParticleFx;
class VisualFx;
class WorldStateStorage;
class GthFont;

class GameSession final {
  public:
    enum class Mode { Client, Server };
    GameSession()=delete;
    GameSession(const GameSession&)=delete;
    GameSession(std::string file);
    GameSession(std::string file, std::unique_ptr<GameRules> customRules, Mode mode = Mode::Client);
    GameSession(Serialize&  fin);
    GameSession(Serialize&  fin, std::unique_ptr<GameRules> customRules, Mode mode = Mode::Client);
    ~GameSession();

    static void  checkPackages(Serialize& archive);
    void         requireSaveAllowed() const;
    void         save(Serialize& fout, std::string_view name, const Tempest::Pixmap &screen);
    void         setupSettings();

    void         setWorld(std::unique_ptr<World> &&w);
    auto         clearWorld() -> std::unique_ptr<World>;

    const WorldRegions* worldRegions();
    void         changeWorld(std::string_view world, std::string_view wayPoint);
    void         exitSession();

    const World* world() const { return wrld.get(); }
    World*       world()       { return wrld.get(); }

    WorldView*   view()   const;
    GameRules*   rules()  const { return activeRules.get(); }

    modkit::IdGenerator&                   modIdGenerator()        { return modIds; }
    const modkit::IdGenerator&             modIdGenerator() const  { return modIds; }
    modkit::ContentRegistry&               contentRegistry()       { return modRegistry; }
    const modkit::ContentRegistry&         contentRegistry() const { return modRegistry; }
    modkit::ModHost&                       modHost()               { return modRuntime; }
    const modkit::ModHost&                 modHost() const         { return modRuntime; }
    const std::vector<modkit::ModManifest>& loadedMods() const     { return modRuntime.manifests(); }
    uint32_t                               remapSavedItemId(uint32_t savedId) const;
    uint32_t                               remapSavedNpcId(uint32_t savedId) const;
    std::string                            takeModLoadWarning();
    bool                                   reloadModData(std::string& report);
    bool                                   previewModReload(std::string& report);

    std::string canonicalWorldKey(std::string_view worldRef) const;
    const std::map<std::string, modkit::WaterOverrideState, std::less<>>& allWaterOverrides() const noexcept {
      return waterOverrides;
      }
    void setAllWaterOverrides(std::map<std::string, modkit::WaterOverrideState, std::less<>> next) {
      waterOverrides = std::move(next);
      }
    const modkit::WaterOverrideState* findWaterOverrides(std::string_view worldRef) const;
    bool setWaterBodyOverride(std::string_view worldRef, const modkit::WaterBodyOverride& ov);
    bool setWaterPortOverride(std::string_view worldRef, const modkit::WaterPortOverride& ov);
    bool resetWaterBodyOverride(std::string_view worldRef, std::string_view bodyId);
    bool clearWaterBodyOverride(std::string_view worldRef, std::string_view bodyId);
    void syncActiveWorldWaterOverrides();
    void applyWaterOverridesForWorld(World& world) const;

    Camera*      tryCamera()    { return cam.get(); }
    Camera&      camera();

    auto         loadSound(const Tempest::Sound& raw) -> Tempest::SoundEffect;
    auto         loadSound(const SoundFx&        fx, bool& looped)  -> Tempest::SoundEffect;
    auto         loadSound(std::unique_ptr<Tempest::SoundProducer>&& src) -> Tempest::SoundEffect;

    Npc*         player();
    Npc*         controlledNpc(PlayerId id) const;
    bool         hasAudioDevice() const { return bool(sound); }
    void         updateListenerPos(const Camera::ListenerPos& lpos);

    gtime        time() const { return  wrldTime; }
    void         setTime(gtime t);
    bool         tick(uint64_t dt);
    uint32_t     bindInput(PlayerId id, uint32_t participant = 0, uint32_t party = 0);
    // Persistent ownership includes disconnected players, independent of input routes.
    std::map<uint32_t,modkit::EntityId> participantActors() const;
    uint32_t     reconnectInput(PlayerId slot, uint32_t participant, std::optional<uint32_t> party = {});
    // The host chooses the event and authorized object. Only payload values may come from a client.
    bool         dispatchModEvent(uint32_t source, modkit::EntityId object, const modkit::ModEvent& event,
                                  const std::function<void(uint32_t,const modkit::ModEvent&)>& deliver);
    struct NpcTurn {
      uint32_t source, participant;
      uint64_t sequence;
      modkit::EntityId speaker, addressee;
      std::vector<uint32_t> witnesses; // Participant IDs, never client-supplied.
      };
    enum class ReplyAudience { Cancel, Private, Audible };
    // The host supplies eligible input sources at utterance and reply time.
    std::optional<NpcTurn> beginNpcTurn(uint32_t source, uint64_t sequence, modkit::EntityId npc,
                                        std::span<const uint32_t> listeners);
    bool         npcTurnPending(uint32_t source, uint64_t sequence) const;
    std::vector<uint32_t> finishNpcTurn(uint32_t source, uint64_t sequence, ReplyAudience audience,
                                        std::span<const uint32_t> listeners = {});
    bool         submitInput(uint32_t source, uint64_t step, const PlayerCommand& command);
    bool         disconnectInput(uint32_t source);
    uint64_t     nextInputStep() const { return inputStep; }
    unsigned     advanceServer(uint64_t elapsedMs, const std::function<void()>& commands);
    uint64_t     tickCount() const { return ticks; }
    const uint64_t* tickCountPtr() const { return &ticks; }

    void         setTimeMultiplyer(float t);
    // Game seconds per second of world time at time multiplier 1 (14.5): the society export's clock.
    static double clockRate() { return double(multTime)/double(divTime); }

    void         updateAnimation(uint64_t dt);

    auto          updateDialog(const DlgChoice &dlg, Npc &player, Npc &npc) -> std::vector<DlgChoice>;
    DlgExecResult dialogExec(const DlgChoice &dlg, Npc &player, Npc &npc);

    std::string_view         messageFromSvm(std::string_view id, int voice) const;
    std::string_view         messageByName (std::string_view id) const;
    uint32_t                 messageTime   (std::string_view id) const;

    AiOuputPipe* openDlgOuput(Npc &player, Npc &npc);
    bool         isNpcInDialog(const Npc& npc) const;
    bool         isInDialog() const;

  private:
    bool         step(uint64_t dt, const std::function<void()>* commands);
    struct Input;
    Input*       speechInput(uint32_t source);
    std::map<uint32_t,std::unique_ptr<Input>> inputs;
    uint32_t     nextSource = 1;
    uint64_t     inputStep = 1;
    void         applyInputs(uint64_t dt);
    uint64_t     serverRemainder = 0;
    struct ChWorld {
      std::string zen, wp;
      };

    struct HeroStorage {
      struct Member {
        modkit::EntityId body;
        uint32_t         party;
        };
      using Roster = std::map<uint32_t,Member>;
      static Roster        readRoster(Serialize& in, std::vector<modkit::EntityId>& connected);
      static void          writeRoster(Serialize& out, const Roster& roster, const World& world);
      void                 save(Npc& npc);
      void                 putToWorld(World &owner, std::string_view wayPoint) const;

      std::vector<uint8_t> storage;
      };

    HeroStorage::Roster participantBodies;
    static void stopInput(Npc& npc);

    bool         isWorldKnown(std::string_view name) const;
    void         initRpg(std::unique_ptr<GameRules> customRules, Serialize* archive);
    void         initMods();
    void         syncModRuleCallbacks();
    void         initScripts(bool firstTime, std::string_view entryWaypoint = {}, bool firstRegionVisit = false);
    void         leaveStoryWorld(std::string_view next, std::string_view waypoint);
    void         enterStoryWorld(bool firstTime, std::string_view waypoint);
    void         updateStoryRegion();
    void         updatePackageRegions();
    void         emitCrossing(modkit::EntityId actor, std::string_view from, std::string_view to, const Input* input);
    modkit::EntityId localRegionActor;
    std::string_view localRegion;
    auto         implChangeWorld(std::unique_ptr<GameSession> &&game, std::string_view world, std::string_view wayPoint,
                                 std::shared_ptr<PreparedWorld> prepared) -> std::unique_ptr<GameSession>;
    auto         findStorage(std::string_view name) -> const WorldStateStorage&;

    std::unique_ptr<Tempest::SoundDevice> sound;

    std::unique_ptr<Camera>        cam;
    std::unique_ptr<GameRules>     activeRules;
    std::unique_ptr<WorldRegions>  regions;
    bool                           triedRegions = false;

    std::map<std::string,std::string>        requiredPackages;
    modkit::IdGenerator                      modIds;
    modkit::ContentRegistry                  modRegistry;
    modkit::ModHost                          modRuntime;
    // Component handlers and their entity IDs remain valid through world teardown.
    std::unique_ptr<World>                    wrld;
    std::unordered_map<uint32_t, uint32_t>   savedItemRemap;
    std::unordered_map<uint32_t, uint32_t>   savedNpcRemap;
    bool                                     hasSavedManifest = false;
    bool                                     hasSavedNpcMap   = false;
    std::string                              modLoadWarning;

    uint64_t                       ticks = 0, wrldTimePart = 0;
    uint64_t                       timeMul = 1000, timeMulFract = 0;
    gtime                          wrldTime;

    std::vector<WorldStateStorage> visitedWorlds;
    std::map<std::string, modkit::WaterOverrideState, std::less<>> waterOverrides;
    void saveWaterOverrides(SaveArchive& fout) const;
    void loadWaterOverrides(SaveArchive& fin);

    ChWorld                        chWorld;
    std::future<std::shared_ptr<PreparedWorld>> portalFiles;
    std::string                    portalFrame;
    uint64_t                       nextPortalCheck = 0;
    bool                           preparePortal(std::string_view destination);
    bool                           portalBlocked = false;
    std::vector<uint8_t>           portalBackup;
    static std::unique_ptr<GameSession> restorePortal(std::unique_ptr<GameSession>&& game);
    void saveState(Serialize& fout,std::string_view name,const Tempest::Pixmap* screen);
    bool                           allowPair(std::string_view destination,const WorldStateStorage& saved) const;
    std::string                    prevWorldName;
    bool                           exitSessionFlg=false;

    static const uint64_t          multTime;
    static const uint64_t          divTime;
  };
