#pragma once

#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <Tempest/SoundDevice>
#include <Tempest/SoundEffect>
#include <Tempest/Point>

#include "asset/worldtypes.h"
#include "game/rpgvocabulary.h"
#include "graphics/mesh/lipsync.h"
#include "physics/dynamicworldtypes.h"

class gtime;
class GameSession;
class TriggerEvent;
class World;
class Npc;
class Sound;
class SoundFx;

namespace WorldEntities { struct Sound; struct Music; }

class WorldSound final {
  public:
    class Components;
    WorldSound(GameSession& game, World& world);
    ~WorldSound();

    void    enableComponentStream();
    Components* streamSources() { return components.get(); }
    void    addZone(const WorldEntities::Music& music,const asset::Aabb& bounds);
    void    addSound(const WorldEntities::Sound& sound,const Tempest::Vec3& position);

    // `voice`: the loudness of the line, for lip sync
    Sound   addDlgSound(std::string_view s, const Tempest::Vec3& pos, float range, uint64_t &timeLen,
                        std::shared_ptr<LipSync::Track>* voice = nullptr);

    // The npc is about to say this line: true - say it, its sound is here; false - it is being loaded, ask in the next
    // tick. OPENGOTHIC_SPEECH_ASYNC=0: always true, the line is loaded as it begins
    static bool prepareSpeech(std::string_view s);

    void    aiOutput(const Tempest::Vec3& pos, std::string_view outputname);

    bool    wantsAttachment(const WorldEntities::Sound& source,const Tempest::Vec3& position) const;
    void    updateAttachment(Sound& voice,const WorldEntities::Sound& source,const Tempest::Vec3& position);
    void    tick(Npc& player);
    bool    execTriggerEvent(const TriggerEvent& e);

    bool    isInListenerRange(const Tempest::Vec3& pos, float sndRgn) const;
    bool    canSeeSource(const Tempest::Vec3& npc) const;

    static const float talkRange;

  private:
    friend struct WorldDataContract;
    std::vector<std::pair<std::string,bool>> sourceSnapshot() const;

    struct WSound;
    struct Zone;

    Zone* zoneAt(const Tempest::Vec3& position);
    static bool daytime(gtime time);

    struct Effect {
      Tempest::SoundEffect eff;
      Tempest::Vec3        pos;
      float                vol     = 1.f;
      float                occ     = 1.f;
      float                maxDist = 0.f;
      bool                 loop    = false;
      bool                 active  = true;
      bool                 ambient = false;
      DynamicWorldTypes::OcclusionCache occlusion;
      // Headless and benchmark effects share gameplay timing. Rendered benchmarks also play eff.
      World*               simulationWorld = nullptr;
      uint64_t             simulationDuration = 0;
      uint64_t             simulationStartedAt = 0;
      bool                 simulationPlaying = false;

      bool isEmpty() const;
      bool isFinished() const;
      uint64_t timeLength() const;
      void play();
      void setOcclusion(float occ);
      void setVolume(float v);
      };

    using PEffect = std::shared_ptr<Effect>;

    struct StringHash {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
        }
      };

    using FreeSlotMap = std::unordered_map<std::string, PEffect, StringHash, std::equal_to<>>;

    struct WorldEffDebugSnapshot {
      bool     active           = false;
      uint64_t restartTimeout   = 0;
      size_t   pending0         = 0;
      size_t   pending1         = 0;
      bool     currentEmpty     = true;
      bool     inActiveList     = false;
      bool     queuedReactivate = false;
      size_t   nextReactivated  = kInvalidIdx;
      };

    static constexpr size_t kInvalidIdx = std::numeric_limits<size_t>::max();

    static bool needsTick(const WSound& w) noexcept;
    void        debugWorldEffSnapshots(std::vector<WorldEffDebugSnapshot>& out) const;

    void    tickSoundZone(Npc& player);
    void    tickSlot(std::vector<PEffect>& eff);
    void    tickSlot(Effect& slot);
    void    initSlot(Effect& slot);
    bool    setMusic(std::string_view zone, MusicTags tags);

    Sound   implAddSound(const SoundFx& s, const Tempest::Vec3& pos, float rangeMax);
    Sound   implAddSound(Tempest::SoundEffect&& s, const Tempest::Vec3& pos, float rangeMax);
    Sound   implAddSimulationSound(const Tempest::Sound& s, float volume, const Tempest::Vec3& pos, float rangeMax);
    void    onSettingsChanged() { worldSoundsDirty = true; }

    GameSession&                            game;
    World&                                  owner;

    std::vector<Zone>                       zones;
    std::unique_ptr<Zone>                   def;

    uint64_t                                nextSoundUpdate=0;
    Zone*                                   currentZone = nullptr;
    MusicTags                               currentTags = MUSIC_STD;

    Tempest::Vec3                           plPos;

    FreeSlotMap                             freeSlot;
    std::vector<PEffect>                    effect;
    std::vector<PEffect>                    effect3d; // snd_play3d
    std::vector<WSound>                     worldEff;
    std::unordered_map<std::string, std::vector<size_t>, StringHash, std::equal_to<>> worldEffByName;
    std::vector<size_t>                     activeWorldEff;
    std::vector<size_t>                     nearbyWorldEff;
    size_t                                  reactivatedHead = kInvalidIdx;
    Tempest::Vec3                           cachedEffPos = {-1000000,-1000000,-1000000};
    bool                                    worldEffDirty = true;
    bool                                    worldSoundsDirty = true;
    bool                                    worldSoundsEnabled = true;
    size_t                                  lastTickFreeSlotVisited = 0;
    size_t                                  lastTickWorldEffVisited = 0;
    size_t                                  lastExecTriggerVisited = 0;

    std::unique_ptr<Components>              components;
    std::mutex                              sync;

    static const float maxDist;

  friend class Sound;
  friend struct WorldSoundContract;
  };
