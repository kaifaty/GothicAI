#pragma once

#include <cstdint>
#include <string_view>

class Npc;

// Optional bench/training tool hooks observed by the RPG runtime without linking tools.
// Tool modules register their callbacks when activated (configure/start/load/command).
namespace SimHooks {

struct BodyArenaCallbacks final {
  bool     (*enabled)()            = nullptr;
  bool     (*frozenWorld)()        = nullptr;
  bool     (*isActor)(const Npc&)  = nullptr;
  uint32_t (*seed)()               = nullptr;
  };

struct BodyTrajectoryCallbacks final {
  bool (*enabled)()                                                      = nullptr;
  void (*reset)(std::string_view reason)                                 = nullptr;
  void (*observe)(std::string_view observation) noexcept                 = nullptr;
  void (*beginNative)(Npc&, int, int, uint64_t, int, uint64_t) noexcept  = nullptr;
  void (*nativeAfterAttempt)(Npc&) noexcept                              = nullptr;
  void (*nativeConsumed)(Npc&) noexcept                                  = nullptr;
  void (*postStep)() noexcept                                            = nullptr;
  void (*forget)(const Npc*) noexcept                                    = nullptr;
  };

struct BodyReplayCallbacks final {
  void (*postStep)() = nullptr;
  };

struct NavDemosCallbacks final {
  bool (*running)()                             = nullptr;
  bool (*fullSimulation)(const Npc&)            = nullptr;
  bool (*hasFullSimulationActors)()             = nullptr;
  bool (*forceCharacterVirtual)(const Npc&)     = nullptr;
  bool (*nonhostileTarget)(const Npc&)          = nullptr;
  };

struct NpcDayJournalCallbacks final {
  bool (*running)()                 = nullptr;
  void (*arrived)(const Npc&)       = nullptr;
  };

void setBodyArena(const BodyArenaCallbacks& cb) noexcept;
void setBodyTrajectory(const BodyTrajectoryCallbacks& cb) noexcept;
void setBodyReplay(const BodyReplayCallbacks& cb) noexcept;
void setNavDemos(const NavDemosCallbacks& cb) noexcept;
void setNpcDayJournal(const NpcDayJournalCallbacks& cb) noexcept;

const BodyArenaCallbacks&      bodyArena() noexcept;
const BodyTrajectoryCallbacks& bodyTrajectory() noexcept;
const BodyReplayCallbacks&     bodyReplay() noexcept;
const NavDemosCallbacks&       navDemos() noexcept;
const NpcDayJournalCallbacks&  npcDayJournal() noexcept;

inline bool arenaEnabled() noexcept {
  auto fn = bodyArena().enabled;
  return fn ? fn() : false;
  }
inline bool arenaFrozenWorld() noexcept {
  auto fn = bodyArena().frozenWorld;
  return fn ? fn() : false;
  }
inline bool arenaIsActor(const Npc& npc) noexcept {
  auto fn = bodyArena().isActor;
  return fn ? fn(npc) : false;
  }
inline uint32_t arenaSeed() noexcept {
  auto fn = bodyArena().seed;
  return fn ? fn() : 0;
  }

inline bool trajectoryEnabled() noexcept {
  auto fn = bodyTrajectory().enabled;
  return fn ? fn() : false;
  }
inline void trajectoryReset(std::string_view reason = "reset") {
  if(auto fn = bodyTrajectory().reset)
    fn(reason);
  }
inline void trajectoryObserve(std::string_view obs) noexcept {
  if(auto fn = bodyTrajectory().observe)
    fn(obs);
  }
inline void trajectoryNativeConsumed(Npc& actor) noexcept {
  if(auto fn = bodyTrajectory().nativeConsumed)
    fn(actor);
  }
inline void trajectoryPostStep() noexcept {
  if(auto fn = bodyTrajectory().postStep)
    fn();
  }
inline void trajectoryForget(const Npc* actor) noexcept {
  if(auto fn = bodyTrajectory().forget)
    fn(actor);
  }

class TrajectoryAttempt final {
  public:
    TrajectoryAttempt(Npc& actor, bool native, int intent, int effective, uint64_t parentChoice,
                      int parentInstruction, uint64_t entrySerial) noexcept {
      if(!native)
        return;
      if(auto fn = bodyTrajectory().beginNative) {
        this->actor = &actor;
        fn(actor, intent, effective, parentChoice, parentInstruction, entrySerial);
        }
      }
    ~TrajectoryAttempt() noexcept {
      if(actor) {
        if(auto fn = bodyTrajectory().nativeAfterAttempt)
          fn(*actor);
        }
      }
    TrajectoryAttempt(const TrajectoryAttempt&) = delete;
    TrajectoryAttempt& operator=(const TrajectoryAttempt&) = delete;
  private:
    Npc* actor = nullptr;
  };

inline void replayPostStep() {
  if(auto fn = bodyReplay().postStep)
    fn();
  }

inline bool navDemosRunning() noexcept {
  auto fn = navDemos().running;
  return fn ? fn() : false;
  }
inline bool navDemosFullSimulation(const Npc& npc) noexcept {
  auto fn = navDemos().fullSimulation;
  return fn ? fn(npc) : false;
  }
inline bool navDemosHasFullSimulationActors() noexcept {
  auto fn = navDemos().hasFullSimulationActors;
  return fn ? fn() : false;
  }
inline bool navDemosForceCharacterVirtual(const Npc& npc) noexcept {
  auto fn = navDemos().forceCharacterVirtual;
  return fn ? fn(npc) : false;
  }
inline bool navDemosNonhostileTarget(const Npc& npc) noexcept {
  auto fn = navDemos().nonhostileTarget;
  return fn ? fn(npc) : false;
  }

inline bool dayJournalRunning() noexcept {
  auto fn = npcDayJournal().running;
  return fn ? fn() : false;
  }
inline void dayJournalArrived(const Npc& npc) {
  if(auto fn = npcDayJournal().arrived)
    fn(npc);
  }

} // namespace SimHooks
