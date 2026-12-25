#pragma once

#include <Tempest/Pixmap>
#include <Tempest/Sound>
#include <Tempest/SoundDevice>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>

#include "game/gamerules.h"
#include "game/scripttypes.h"
#include "modkit/contentregistry.h"
#include "modkit/entityid.h"
#include "modkit/modhost.h"
#include "camera.h"
#include "gametime.h"

class World;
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
    GameSession()=delete;
    GameSession(const GameSession&)=delete;
    GameSession(std::string file);
    GameSession(std::string file, std::unique_ptr<GameRules> customRules);
    // A world to look at, not a game: no scripts of mods and no events for them, no start triggers, story, society,
    // inhabitants or sound. The clock stands at `time`. `arrange` places the character and the camera.
    struct Scenery final {
      gtime                             time;
      std::string                       character; // empty: nobody
      std::function<void(GameSession&)> arrange;
      };
    GameSession(std::string file, const Scenery& scenery);
    GameSession(Serialize&  fin);
    GameSession(Serialize&  fin, std::unique_ptr<GameRules> customRules);
    ~GameSession();

    static void  checkPackages(Serialize& archive);
    void         save(Serialize& fout, std::string_view name, const Tempest::Pixmap &screen);
    void         setupSettings();

    void         setWorld(std::unique_ptr<World> &&w);
    auto         clearWorld() -> std::unique_ptr<World>;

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

    Camera&      camera()       { return     *cam; }
    bool         isScenery() const { return scenery; }

    auto         loadSound(const Tempest::Sound& raw) -> Tempest::SoundEffect;
    auto         loadSound(const SoundFx&        fx, bool& looped)  -> Tempest::SoundEffect;
    auto         loadSound(std::unique_ptr<Tempest::SoundProducer>&& src) -> Tempest::SoundEffect;

    Npc*         player();
    bool         hasAudioDevice() const { return bool(sound); }
    void         updateListenerPos(const Camera::ListenerPos& lpos);

    gtime        time() const { return  wrldTime; }
    void         setTime(gtime t);
    bool         tick(uint64_t dt);
    // the same step for a scenery: physics, animation, effects; no rules and no mods
    bool         tickScenery(uint64_t dt);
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
    GameSession(std::string file, std::unique_ptr<GameRules> customRules, const Scenery* scene);
    bool preparePhysicsStep(uint64_t dt, uint64_t& installed);

    struct ChWorld {
      std::string zen, wp;
      };

    struct HeroStorage {
      void                 save(Npc& npc);
      void                 putToWorld(World &owner, std::string_view wayPoint) const;

      std::vector<uint8_t> storage;
      };

    bool         isWorldKnown(std::string_view name) const;
    void         initMods();
    void         syncModRuleCallbacks();
    void         initScripts(bool firstTime, std::string_view entryWaypoint = {});
    auto         implChangeWorld(std::unique_ptr<GameSession> &&game, std::string_view world, std::string_view wayPoint) -> std::unique_ptr<GameSession>;
    auto         findStorage(std::string_view name) -> const WorldStateStorage&;

    const bool                            scenery = false;
    std::unique_ptr<Tempest::SoundDevice> sound;

    std::unique_ptr<Camera>        cam;
    std::unique_ptr<GameRules>     activeRules;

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

    ChWorld                        chWorld;
    std::string                    prevWorldName;
    bool                           exitSessionFlg=false;

    static const uint64_t          multTime;
    static const uint64_t          divTime;
  };
