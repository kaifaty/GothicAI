// Headless contract test and 1k/10k A/B/B/A microbenchmark for NpcLogicalState
// (common/world/npclogicalstate.{h,cpp}): zero Gothic II assets, zero GPU/window.

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/pose.h"
#include "resources.h"
#include "world/animationtail.h"
#include "world/npclogicalstate.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#include <process.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

static_assert(std::is_default_constructible_v<NpcLogicalState>,
              "NpcLogicalState must be default-constructible");
static_assert(std::is_copy_constructible_v<NpcLogicalState> &&
              std::is_copy_assignable_v<NpcLogicalState>,
              "NpcLogicalState must preserve copy semantics");
static_assert(std::is_nothrow_move_constructible_v<NpcLogicalState> &&
              std::is_nothrow_move_assignable_v<NpcLogicalState>,
              "NpcLogicalState must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<NpcLogicalState::SpeedMap> &&
              std::is_copy_assignable_v<NpcLogicalState::SpeedMap>,
              "SpeedMap must preserve copy semantics");
static_assert(std::is_nothrow_move_constructible_v<NpcLogicalState::SpeedMap> &&
              std::is_nothrow_move_assignable_v<NpcLogicalState::SpeedMap>,
              "SpeedMap must support nothrow move semantics");
static_assert(sizeof(NpcLogicalState::SpeedMap) == sizeof(std::vector<std::pair<std::string, float>>),
              "SpeedMap must have flat vector footprint");

#if !defined(_GLIBCXX_DEBUG) && !defined(_DEBUG)
static_assert(sizeof(void*) != 8 || sizeof(std::vector<int>) != 24 || sizeof(NpcLogicalState) <= 160,
              "NpcLogicalState must remain compact (<= 160 B on 64-bit)");
static_assert(sizeof(void*) != 8 || sizeof(std::vector<int>) != 24 || sizeof(NpcLogicalState::Layer) <= 96,
              "NpcLogicalState::Layer must remain compact (<= 96 B on 64-bit)");
static_assert(sizeof(void*) != 8 || sizeof(std::vector<int>) != 24 || sizeof(NpcLogicalState::ActionClock) <= 40,
              "NpcLogicalState::ActionClock must remain compact (<= 40 B on 64-bit)");
#endif

// Friend accessor declared in Jivat/common/world/objects/npc.h.
class NpcLogicalStateContract final {
  public:
    static MdlVisual& visual(Npc& npc) noexcept { return npc.visual; }
    static const MdlVisual& visual(const Npc& npc) noexcept { return npc.visual; }
    static Pose& pose(Npc& npc) noexcept { return npc.visual.pose(); }
    static const Pose& pose(const Npc& npc) noexcept { return npc.visual.pose(); }
    static uint64_t aniWaitTime(const Npc& npc) noexcept { return npc.aniWaitTime; }
    static void setAniWaitTime(Npc& npc, uint64_t t) noexcept { npc.aniWaitTime = t; }
    static NpcLogicalState& logicalBody(Npc& npc) noexcept { return npc.logicalBody; }
    static const NpcLogicalState& logicalBody(const Npc& npc) noexcept { return npc.logicalBody; }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_NPC_LOGICAL_STATE_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_NPC_LOGICAL_STATE_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_NPC_LOGICAL_STATE_HAS_ASAN 1
#endif
#if !defined(GOTHIC_NPC_LOGICAL_STATE_HAS_ASAN)
#  define GOTHIC_NPC_LOGICAL_STATE_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_NPC_LOGICAL_STATE_HAS_ASAN == 0);

#if !GOTHIC_NPC_LOGICAL_STATE_HAS_ASAN
struct AllocTrackerState final {
  bool     active        = false;
  uint64_t count         = 0;
  uint64_t throwingCount = 0;
  uint64_t bytes         = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size, bool throwing) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    if(throwing)
      ++g_allocTracker.throwingCount;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size, true);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al, bool throwing) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    if(throwing)
      ++g_allocTracker.throwingCount;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al, true);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outThrowingCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : ScopedAllocCounter(countDst, g_dummyThrowing, bytesDst) {}

  ScopedAllocCounter(uint64_t& countDst, uint64_t& throwingDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outThrowingCount(throwingDst), outBytes(bytesDst) {
    g_allocTracker.count         = 0;
    g_allocTracker.throwingCount = 0;
    g_allocTracker.bytes         = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount         = g_allocTracker.count;
    outThrowingCount = g_allocTracker.throwingCount;
    outBytes         = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;

  static inline thread_local uint64_t g_dummyThrowing = 0;
  };
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outThrowingCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : ScopedAllocCounter(countDst, g_dummyThrowing, bytesDst) {}

  ScopedAllocCounter(uint64_t& countDst, uint64_t& throwingDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outThrowingCount(throwingDst), outBytes(bytesDst) {
    outCount         = 0;
    outThrowingCount = 0;
    outBytes         = 0;
    }

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;

  static inline thread_local uint64_t g_dummyThrowing = 0;
  };
#endif

} // namespace

#if !GOTHIC_NPC_LOGICAL_STATE_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size, false); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size, false); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al, false);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al, false);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
#endif

namespace {

int g_failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

struct TempDirGuard final {
  fs::path path;
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  };

uint64_t currentPid() noexcept {
#if defined(_WIN32)
  return uint64_t(_getpid());
#else
  return uint64_t(getpid());
#endif
  }

// ---------------------------------------------------------------------------
// Pre-optimization BaselineNpcLogicalState oracle (local mirror, never mutates
// NpcLogicAudit::totals).
// ---------------------------------------------------------------------------
struct BaselineNpcLogicalState final {
  struct Event final {
    Animation::LogicEvent source;
    uint64_t              expected = 0;
    };
  struct Layer final {
    const Animation::Sequence*                  sequence    = nullptr;
    uint64_t                                    start       = 0;
    uint64_t                                    origin      = 0;
    uint64_t                                    expectedEnd = 0;
    float                                       speed       = 1.f;
    BodyState                                   state       = BS_NONE;
    uint16_t                                    combo       = 0;
    Action                                      action      = AI_None;
    bool                                        finished    = false;
    std::vector<Event>                          events;
    std::vector<std::pair<uint64_t, WeaponState>> weaponEvents;
    };
  struct ActionClock final {
    Action                     kind        = AI_None;
    const Animation::Sequence* sequence    = nullptr;
    uint64_t                   start       = 0;
    uint64_t                   origin      = 0;
    uint64_t                   expectedEnd = 0;
    bool                       predictable = false;
    };
  struct PendingAction final {
    Action                     kind;
    const Animation::Sequence* sequence;
    uint64_t                   at;
    uint64_t                   wait;
    };

  BodyState                    body   = BS_NONE;
  WeaponState                  weapon = WeaponState::NoWeapon;
  std::optional<BodyState>     interactiveState;
  std::vector<Layer>           layers;
  ActionClock                  action;
  uint64_t                     nativeWaitEnd = 0;
  bool                         actionWait    = false;
  bool                         initialized   = false;
  uint64_t                     worldStep     = 34;
  std::optional<BodyState>     externalState;
  std::optional<BodyState>     executorState;
  std::map<std::string, float> speeds;
  std::vector<PendingAction>   admissions;

  NpcLogicAudit::Stats         auditStats;

  static uint64_t deadline(uint64_t start, double duration, float speed) {
    return start + uint64_t(std::ceil((std::floor(duration) + 1.) / double(speed)));
    }

  static Action canonical(const Animation::Sequence& sequence, BodyState state) {
    const auto& name = sequence.name;
    for(const auto& event : sequence.data->events) {
      if(event.type == asset::MdsEventType::SET_FIGHT_MODE)
        return event.fight_mode == asset::MdsFightMode::NONE ? AI_RemoveWeapon : AI_DrawWeapon;
      if(event.type == asset::MdsEventType::ITEM_INSERT || event.type == asset::MdsEventType::ITEM_REMOVE)
        return AI_UseItemToState;
      }
    if(name.find("_2_STAND") != std::string::npos || name.find("WOUNDED_2_") != std::string::npos)
      return AI_StandUp;
    return state == BS_NONE ? AI_PlayAnim : AI_PlayAnimBs;
    }

  static bool bodyAction(Action act) {
    switch(act) {
      case AI_PlayAnim: case AI_PlayAnimBs: case AI_StandUp: case AI_StandUpQuick:
      case AI_RemoveWeapon: case AI_DrawWeapon: case AI_DrawWeaponMelee:
      case AI_DrawWeaponRange: case AI_DrawSpell: case AI_UseItemToState:
      case AI_UseItem: case AI_UseMob: case AI_Dodge: case AI_Attack:
        return true;
      default: return false;
      }
    }

  static WeaponState fightMode(asset::MdsFightMode mode) {
    switch(mode) {
      case asset::MdsFightMode::FIST: return WeaponState::Fist;
      case asset::MdsFightMode::SINGLE_HANDED: return WeaponState::W1H;
      case asset::MdsFightMode::DUAL_HANDED: return WeaponState::W2H;
      case asset::MdsFightMode::BOW: return WeaponState::Bow;
      case asset::MdsFightMode::CROSSBOW: return WeaponState::CBow;
      case asset::MdsFightMode::MAGIC: return WeaponState::Mage;
      default: return WeaponState::NoWeapon;
      }
    }

  static std::optional<BodyState> externalBody(const Npc& npc) {
    if(npc.isDead()) return BS_DEAD;
    if(npc.isUnconscious()) return BS_UNCONSCIOUS;
    if(npc.isFalling()) return BS_FALL;
    return {};
    }

  static void endSample(NpcLogicAudit::Bucket& bucket, int64_t error, bool wait) {
    if(wait) {
      ++bucket.waitCount;
      ++bucket.waitErrorMs[std::abs(error)];
      if(error < 0) ++bucket.waitEarly;
      if(error > 0) ++bucket.waitLate;
      } else {
      ++bucket.count;
      ++bucket.endErrorMs[std::abs(error)];
      if(error < 0) ++bucket.early;
      if(error > 0) ++bucket.late;
      }
    }

  void updateBody() {
    uint32_t state = BS_NONE;
    for(const auto& layer : layers)
      if(!layer.finished && !(layer.state == BS_ITEMINTERACT && layer.sequence->layer == 21))
        state = std::max(state, uint32_t(layer.state & (BS_MAX | BS_FLAG_MASK)));
    if(executorState) state = uint32_t(*executorState);
    if(interactiveState) state = uint32_t(*interactiveState);
    if(externalState) state = uint32_t(*externalState);
    body = BodyState(state);
    }

  void schedule(Layer& layer, bool audit) const {
    const auto& sequence = *layer.sequence;
    layer.expectedEnd = sequence.animCls == Animation::Loop ? 0 :
        deadline(layer.start, std::min(sequence.atkTotalTime(layer.combo), sequence.totalTime()), layer.speed);
    layer.events.clear();
    if(audit) {
      std::vector<Animation::LogicEvent> events;
      sequence.logicEvents(events);
      for(const auto& event : events)
        layer.events.push_back({event, layer.start + uint64_t(std::ceil(double(event.time) / double(layer.speed)))});
      }
    layer.weaponEvents.clear();
    for(size_t i = 0; i < sequence.data->events.size(); ++i) {
      const auto& event = sequence.data->events[i];
      if(event.type != asset::MdsEventType::SET_FIGHT_MODE) continue;
      const auto local = sequence.logicTag(i).time;
      layer.weaponEvents.emplace_back(layer.start + uint64_t(std::ceil(double(local) / double(layer.speed))),
                                      fightMode(event.fight_mode));
      }
    }

  void advance(uint64_t now, bool audit) {
    for(size_t i = 0, count = layers.size(); i < count; ++i) {
      auto& layer = layers[i];
      if(layer.finished) continue;
      for(auto& [at, mode] : layer.weaponEvents) {
        if(at > now) continue;
        weapon = mode;
        if(layer.sequence->animCls == Animation::Loop && layer.sequence->totalTime() > 0) {
          const auto period = double(layer.sequence->totalTime()) / double(layer.speed);
          at += uint64_t((std::floor(double(now - at) / period) + 1) * period);
          } else {
          at = UINT64_MAX;
          }
        }
      if(layer.expectedEnd == 0 || now < layer.expectedEnd) continue;
      const auto* next = layer.sequence->nextPtr;
      if(layer.sequence->isRotate() || (layer.state & BS_ITEMINTERACT) == BS_ITEMINTERACT || next == layer.sequence)
        continue;
      layer.finished = true;
      if(next != nullptr) {
        Layer successor;
        successor.sequence = next;
        successor.origin = successor.start = now;
        successor.state = layer.state;
        const auto base = layer.state & BS_MAX;
        if(base == BS_STUMBLE || base == BS_PARADE) successor.state = BS_NONE;
        successor.combo = layer.combo;
        successor.action = canonical(*next, successor.state);
        if(const auto found = speeds.find(next->name); found != speeds.end())
          successor.speed = found->second;
        schedule(successor, audit);
        layers.push_back(std::move(successor));
        }
      }
    updateBody();
    }

  void admit(Npc& npc, Action kind, const Animation::Sequence* requested, bool audit) {
    admissions.push_back({kind, requested, npc.world().tickCount(), NpcLogicalStateContract::aniWaitTime(npc)});
    if(!audit || bodyAction(kind)) return;
    const char* reason = nullptr;
    switch(kind) {
      case AI_GoToNpc: case AI_GoToPoint: case AI_GoToNextFp: case AI_GotoItem: case AI_Flee:
        reason = "path_or_physics_6c"; break;
      case AI_TurnToNpc: case AI_TurnAway: case AI_WhirlToNpc: case AI_AlignToFp: case AI_AlignToWp:
        reason = "turn_by_angle_6c"; break;
      case AI_Output: case AI_OutputSvm: case AI_OutputSvmOverlay: case AI_ProcessInfo:
        reason = "dialogue_output_6d"; break;
      default: break;
      }
    if(reason) {
      ++auditStats.byAction[kind].unpredictable;
      ++auditStats.deferred[reason];
      }
    }

  void auditTick(Npc& npc, bool bodyInput, bool weaponInput, bool audit) {
    if(!audit) return;
    ++auditStats.ticks;
    const auto context = [&] {
      std::string key;
      for(const auto& layer : layers) if(!layer.finished) { key = layer.sequence->name; break; }
      key += "/";
      const auto& pose = NpcLogicalStateContract::pose(npc);
      if(pose.logicalLayerCount() > 0) key += pose.logicalLayer(0).sequence->name;
      return key;
      };
    if(!bodyInput && externalState) {
      ++auditStats.bodyExternalSamples;
      } else if(!bodyInput && interactiveState) {
      ++auditStats.bodyInteractiveSamples;
      } else if(!bodyInput) {
      ++auditStats.bodySamples;
      const bool simplified = npc.usesGraphMovement();
      if(simplified) ++auditStats.simplifiedBodySamples;
      const auto actual = executorState ? NpcLogicalStateContract::pose(npc).bodyState() : npc.bodyState();
      if(body != actual) {
        ++auditStats.bodyMismatch;
        if(simplified) ++auditStats.simplifiedBodyMismatch;
        ++auditStats.bodyMismatchKinds[std::to_string(uint32_t(body)) + "->" + std::to_string(uint32_t(actual)) + ":" + context()];
        }
      }
    if(!weaponInput) {
      ++auditStats.weaponSamples;
      if(weapon != npc.weaponState()) {
        ++auditStats.weaponMismatch;
        ++auditStats.weaponMismatchKinds[std::to_string(uint32_t(weapon)) + "->" + std::to_string(uint32_t(npc.weaponState())) + ":" + context()];
        }
      }
    }

  void recordActionEnd(uint64_t now, bool audit) {
    if(audit && action.sequence && action.predictable) {
      const auto error = int64_t(now) - int64_t(action.expectedEnd);
      endSample(auditStats.byAction[action.kind], error, true);
      if(error < 0) ++auditStats.waitEarly;
      if(error > 0) ++auditStats.waitLate;
      }
    actionWait = false;
    }

  void waitReleased(uint64_t now, bool audit) {
    if(!actionWait) return;
    recordActionEnd(now, audit);
    }

  void sequenceEnd(const Animation::Sequence* sequence, uint64_t origin, uint64_t now, bool audit) {
    if(!audit) return;
    const auto found = std::find_if(layers.begin(), layers.end(), [&](const Layer& l) {
      return l.sequence == sequence && l.origin == origin;
      });
    if(found == layers.end() || found->expectedEnd == 0) return;
    const auto error = int64_t(now) - int64_t(found->expectedEnd);
    endSample(auditStats.byAnimation[sequence->name], error, false);
    endSample(auditStats.byAction[found->action], error, false);
    if(error < 0) ++auditStats.early;
    if(error > 0) ++auditStats.late;
    }

  void eventFired(const Animation::Sequence* sequence, uint64_t origin,
                  const Animation::LogicEvent& source, uint64_t now, bool audit) {
    if(!audit) return;
    for(const auto& layer : layers) {
      if(layer.sequence != sequence || layer.origin != origin) continue;
      const auto scheduled = std::find_if(layer.events.begin(), layer.events.end(), [&](const Event& event) {
        return event.source.kind == source.kind && event.source.index == source.index && event.source.frame == source.frame;
        });
      if(scheduled == layer.events.end()) return;
      uint64_t expected = scheduled->expected;
      if(sequence->animCls == Animation::Loop && sequence->totalTime() > 0 && now > expected) {
        const double period = double(sequence->totalTime()) / double(layer.speed);
        expected += uint64_t(std::round(double(now - expected) / period) * period);
        }
      const auto error = std::abs(int64_t(now) - int64_t(expected));
      ++auditStats.events;
      const bool mismatch = uint64_t(error) > worldStep;
      if(mismatch) ++auditStats.eventMismatch;
      const auto record = [&](NpcLogicAudit::Bucket& bucket) {
        ++bucket.events;
        if(mismatch) ++bucket.eventMismatch;
        ++bucket.eventErrorMs[error];
        };
      record(auditStats.byAction[layer.action]);
      record(auditStats.byAnimation[sequence->name]);
      return;
      }
    ++auditStats.reanchored["event_before_layer_input"];
    }

  void sync(Npc& npc, bool rebuild, Action admitted, const Animation::Sequence* requested, bool audit) {
    auto& pose = NpcLogicalStateContract::pose(npc);
    const auto now = npc.world().tickCount();
    if(admitted != AI_None) admit(npc, admitted, requested, audit);
    auto mobState = npc.interactive() ? std::optional<BodyState>(BodyState(npc.interactive()->stateMask())) : std::nullopt;
    const auto external = externalBody(npc);
    const auto executor = npc.simplifiedBodyState();
    const uint64_t waitTime = NpcLogicalStateContract::aniWaitTime(npc);

    if(rebuild || !initialized) {
      layers.clear(); admissions.clear(); speeds.clear(); action = {}; actionWait = false;
      for(const auto& [name, speed] : pose.logicalDefaultSpeeds()) speeds[name] = speed;
      for(size_t i = 0; i < pose.logicalLayerCount(); ++i) {
        const auto source = pose.logicalLayer(i);
        Layer layer;
        layer.sequence = source.sequence; layer.start = source.start; layer.origin = source.origin;
        layer.speed = source.speed; layer.state = source.state; layer.combo = pose.comboLength();
        layer.action = canonical(*source.sequence, source.state);
        schedule(layer, audit);
        for(auto& event : layer.weaponEvents) if(event.first <= now) event.first = UINT64_MAX;
        layers.push_back(std::move(layer));
        }
      interactiveState = mobState; externalState = external; executorState = executor; weapon = npc.weaponState();
      updateBody();
      pose.enableLogicalInputs(); pose.clearLogicalInputs(); initialized = true;
      const Layer* own = nullptr;
      for(const auto& layer : layers) {
        if(layer.expectedEnd == 0 || layer.expectedEnd <= now || layer.sequence->isRotate()) continue;
        if(own) { own = nullptr; break; }
        own = &layer;
        }
      if(own) {
        action = {own->action, own->sequence, own->start, own->origin, own->expectedEnd, true};
        actionWait = waitTime >= now; nativeWaitEnd = waitTime;
        } else if(audit && waitTime >= now) {
        ++auditStats.reanchored["load_action_unknown"];
        }
      return;
      }

    advance(now, audit);
    const auto& inputs = pose.logicalInputs();
    bool bodyInput = mobState != interactiveState || external != externalState || executor != executorState;
    bool weaponInput = false;
    if(audit && mobState != interactiveState) ++auditStats.reanchored["interactive_mask_6d"];
    if(audit && external != externalState) {
      const auto state = external ? *external : (externalState ? *externalState : BS_NONE);
      ++auditStats.reanchored[state == BS_FALL ? "falling_6c" : "script_state_6e"];
      }
    using Kind = Pose::LogicalInput::Kind;
    using Cause = Pose::LogicalInput::Cause;
    for(const auto& input : inputs) {
      if(input.cause == Cause::Natural) continue;
      if(input.kind == Kind::Weapon) weaponInput = true;
      else if(input.sequence != nullptr || input.kind == Kind::Combo) bodyInput = true;
      if(audit) {
        const char* reason = "layer_start";
        switch(input.kind) {
          case Kind::LayerRemove: reason = "explicit_layer_remove"; break;
          case Kind::Speed: reason = "speed_6e"; break;
          case Kind::HitStop: reason = "hit_stop_6e"; break;
          case Kind::HitStopEnd: reason = "hit_stop_end_6e"; break;
          case Kind::Combo: reason = "combo_6e"; break;
          case Kind::Weapon: reason = "explicit_weapon"; break;
          default: break;
          }
        ++auditStats.reanchored[reason];
        }
      }
    auditTick(npc, bodyInput, weaponInput, audit);

    for(const auto& input : inputs) {
      auto found = std::find_if(layers.begin(), layers.end(), [&](const Layer& layer) {
        return layer.sequence == input.sequence && layer.origin == input.origin;
        });
      if(input.cause == Cause::Natural) {
        if(input.kind == Kind::LayerRemove) {
          sequenceEnd(input.sequence, input.origin, input.at, audit);
          if(found != layers.end() && !found->finished) {
            if(audit) ++auditStats.reanchored["executor_next_6c_6d"];
            found->finished = true;
            }
          } else if(input.kind == Kind::LayerSet && found == layers.end()) {
          if(audit) ++auditStats.reanchored["executor_next_6c_6d"];
          layers.erase(std::remove_if(layers.begin(), layers.end(), [&](const Layer& layer) {
            return layer.sequence->layer == input.sequence->layer;
            }), layers.end());
          Layer layer;
          layer.sequence = input.sequence; layer.start = input.start; layer.origin = input.origin;
          layer.speed = input.speed; layer.state = input.state; layer.combo = input.combo;
          layer.action = canonical(*input.sequence, input.state);
          schedule(layer, audit);
          layers.push_back(std::move(layer));
          }
        continue;
        }
      if(input.kind == Kind::Weapon) { weapon = input.weapon; continue; }
      if(input.kind == Kind::Speed && input.sequence == nullptr) { speeds[input.name] = input.speed; continue; }
      if(input.kind == Kind::Combo && input.sequence == nullptr) {
        for(auto& layer : layers) { layer.combo = input.combo; schedule(layer, audit); }
        continue;
        }
      if(input.kind == Kind::LayerRemove) {
        if(found != layers.end()) {
          if(audit && !found->finished) {
            ++auditStats.byAnimation[found->sequence->name].interrupted;
            ++auditStats.byAction[found->action].interrupted;
            }
          layers.erase(found);
          }
        continue;
        }
      if(input.kind == Kind::LayerSet) {
        layers.erase(std::remove_if(layers.begin(), layers.end(), [&](const Layer& layer) {
          return layer.sequence->layer == input.sequence->layer &&
              (layer.sequence != input.sequence || layer.origin != input.origin);
          }), layers.end());
        found = std::find_if(layers.begin(), layers.end(), [&](const Layer& layer) {
          return layer.sequence == input.sequence && layer.origin == input.origin;
          });
        }
      if(found == layers.end()) {
        if(input.kind != Kind::LayerSet) continue;
        layers.emplace_back();
        found = layers.end() - 1;
        }
      auto& layer = *found;
      layer.sequence = input.sequence; layer.start = input.start; layer.origin = input.origin;
      layer.speed = input.speed; layer.state = input.state; layer.combo = input.combo;
      layer.finished = false; layer.action = canonical(*input.sequence, input.state);
      schedule(layer, audit);
      if(input.kind != Kind::LayerSet)
        for(auto& event : layer.weaponEvents) if(event.first <= input.at) event.first = UINT64_MAX;
      if(action.sequence == layer.sequence && action.origin == layer.origin)
        action.expectedEnd = layer.expectedEnd != 0 ? layer.expectedEnd : deadline(layer.start, layer.sequence->totalTime(), layer.speed);
      }
    pose.clearLogicalInputs();
    layers.erase(std::remove_if(layers.begin(), layers.end(), [](const Layer& l) { return l.finished; }), layers.end());
    interactiveState = mobState; externalState = external; executorState = executor; updateBody();

    if(actionWait && waitTime != nativeWaitEnd) {
      if(audit) ++auditStats.reanchored["wait_cancelled_or_replaced"];
      actionWait = false;
      }
    for(const auto& admission : admissions) {
      if(!bodyAction(admission.kind)) continue;
      if(actionWait && nativeWaitEnd == admission.wait) continue;
      const Layer* own = nullptr;
      for(const auto& layer : layers) {
        if(admission.sequence ? layer.sequence != admission.sequence : layer.origin != admission.at) continue;
        if(layer.sequence->isRotate()) continue;
        if(own) { own = nullptr; break; }
        own = &layer;
        }
      if(!own) {
        if(audit) ++auditStats.reanchored["admitted_action_layer_unknown"];
        continue;
        }
      const auto start = own->expectedEnd != 0 ? own->start : admission.at;
      const uint64_t end = own->expectedEnd != 0 ? own->expectedEnd : deadline(start, own->sequence->totalTime(), own->speed);
      action = {admission.kind, own->sequence, start, own->origin, end, true};
      for(auto& layer : layers)
        if(layer.sequence == own->sequence && layer.origin == own->origin) layer.action = admission.kind;
      if(admission.wait >= now) { actionWait = true; nativeWaitEnd = admission.wait; }
      }
    admissions.clear();
    }

  bool settled(const Npc& npc, bool audit) const {
    if(!initialized || audit || !admissions.empty() || !NpcLogicalStateContract::pose(npc).logicalInputs().empty())
      return false;
    const auto mobState = npc.interactive() ? std::optional<BodyState>(BodyState(npc.interactive()->stateMask())) : std::nullopt;
    if(mobState != interactiveState || externalBody(npc) != externalState || npc.simplifiedBodyState() != executorState)
      return false;
    if(actionWait && NpcLogicalStateContract::aniWaitTime(npc) != nativeWaitEnd)
      return false;
    const auto now = npc.world().tickCount();
    uint32_t state = BS_NONE;
    for(const auto& layer : layers) {
      if(layer.finished)
        return false;
      for(const auto& event : layer.weaponEvents)
        if(event.first <= now)
          return false;
      if(layer.expectedEnd != 0 && now >= layer.expectedEnd && !layer.sequence->isRotate() &&
         (layer.state & BS_ITEMINTERACT) != BS_ITEMINTERACT && layer.sequence->nextPtr != layer.sequence)
        return false;
      if(!(layer.state == BS_ITEMINTERACT && layer.sequence->layer == 21))
        state = std::max(state, uint32_t(layer.state & (BS_MAX | BS_FLAG_MASK)));
      }
    if(executorState) state = uint32_t(*executorState);
    if(interactiveState) state = uint32_t(*interactiveState);
    if(externalState) state = uint32_t(*externalState);
    return body == BodyState(state);
    }
  };

// ---------------------------------------------------------------------------
// Parity helpers
// ---------------------------------------------------------------------------
bool eventsEqual(const std::vector<NpcLogicalState::Event>& a,
                 const std::vector<BaselineNpcLogicalState::Event>& b) {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i) {
    if(a[i].expected != b[i].expected ||
       a[i].source.kind != b[i].source.kind ||
       a[i].source.def != b[i].source.def ||
       a[i].source.time != b[i].source.time ||
       a[i].source.frame != b[i].source.frame ||
       a[i].source.index != b[i].source.index ||
       a[i].source.item != b[i].source.item ||
       a[i].source.slot[0] != b[i].source.slot[0] ||
       a[i].source.slot[1] != b[i].source.slot[1] ||
       a[i].source.delivered != b[i].source.delivered)
      return false;
    }
  return true;
  }

bool speedsEqual(const NpcLogicalState::SpeedMap& opt, const std::map<std::string, float>& base) {
  if(opt.size() != base.size())
    return false;
  auto itA = opt.begin();
  auto itB = base.begin();
  for(; itA != opt.end() && itB != base.end(); ++itA, ++itB) {
    if(itA->first != itB->first || itA->second != itB->second)
      return false;
    }
  return itA == opt.end() && itB == base.end();
  }

void assertLogicalStateParity(const NpcLogicalState& opt, const BaselineNpcLogicalState& base,
                              bool checkAdmissions = true) {
  CHECK(opt.body == base.body);
  CHECK(opt.weapon == base.weapon);
  CHECK(opt.interactiveState == base.interactiveState);
  CHECK(opt.externalState == base.externalState);
  CHECK(opt.executorState == base.executorState);
  CHECK(opt.nativeWaitEnd == base.nativeWaitEnd);
  CHECK(opt.actionWait == base.actionWait);
  CHECK(opt.initialized == base.initialized);
  CHECK(opt.worldStep == base.worldStep);
  CHECK(opt.action.kind == base.action.kind);
  CHECK(opt.action.sequence == base.action.sequence);
  CHECK(opt.action.start == base.action.start);
  CHECK(opt.action.origin == base.action.origin);
  CHECK(opt.action.expectedEnd == base.action.expectedEnd);
  CHECK(opt.action.predictable == base.action.predictable);
  CHECK(speedsEqual(opt.speeds, base.speeds));
  CHECK(opt.layers.size() == base.layers.size());
  if(opt.layers.size() == base.layers.size()) {
    for(size_t i = 0; i < opt.layers.size(); ++i) {
      const auto& a = opt.layers[i];
      const auto& b = base.layers[i];
      CHECK(a.sequence == b.sequence);
      CHECK(a.start == b.start);
      CHECK(a.origin == b.origin);
      CHECK(a.expectedEnd == b.expectedEnd);
      CHECK(a.speed == b.speed);
      CHECK(a.state == b.state);
      CHECK(a.combo == b.combo);
      CHECK(a.action == b.action);
      CHECK(a.finished == b.finished);
      CHECK(a.weaponEvents == b.weaponEvents);
      CHECK(eventsEqual(a.events, b.events));
      }
    }
  if(checkAdmissions) {
    CHECK(opt.admissions.size() == base.admissions.size());
    if(opt.admissions.size() == base.admissions.size()) {
      for(size_t i = 0; i < opt.admissions.size(); ++i) {
        CHECK(opt.admissions[i].kind == base.admissions[i].kind);
        CHECK(opt.admissions[i].sequence == base.admissions[i].sequence);
        CHECK(opt.admissions[i].at == base.admissions[i].at);
        CHECK(opt.admissions[i].wait == base.admissions[i].wait);
        }
      }
    }
  }

bool bucketEqual(const NpcLogicAudit::Bucket& a, const NpcLogicAudit::Bucket& b) {
  return a.count == b.count &&
         a.early == b.early &&
         a.late == b.late &&
         a.interrupted == b.interrupted &&
         a.unpredictable == b.unpredictable &&
         a.events == b.events &&
         a.eventMismatch == b.eventMismatch &&
         a.waitCount == b.waitCount &&
         a.waitEarly == b.waitEarly &&
         a.waitLate == b.waitLate &&
         a.endErrorMs == b.endErrorMs &&
         a.waitErrorMs == b.waitErrorMs &&
         a.eventErrorMs == b.eventErrorMs;
  }

void assertAuditStatsParity(const NpcLogicAudit::Stats& opt, const NpcLogicAudit::Stats& base) {
  CHECK(opt.ticks == base.ticks);
  CHECK(opt.bodyMismatch == base.bodyMismatch);
  CHECK(opt.weaponMismatch == base.weaponMismatch);
  CHECK(opt.early == base.early);
  CHECK(opt.late == base.late);
  CHECK(opt.events == base.events);
  CHECK(opt.eventMismatch == base.eventMismatch);
  CHECK(opt.bodySamples == base.bodySamples);
  CHECK(opt.weaponSamples == base.weaponSamples);
  CHECK(opt.bodyInteractiveSamples == base.bodyInteractiveSamples);
  CHECK(opt.bodyExternalSamples == base.bodyExternalSamples);
  CHECK(opt.simplifiedBodySamples == base.simplifiedBodySamples);
  CHECK(opt.simplifiedBodyMismatch == base.simplifiedBodyMismatch);
  CHECK(opt.waitEarly == base.waitEarly);
  CHECK(opt.waitLate == base.waitLate);
  CHECK(opt.reanchored == base.reanchored);
  CHECK(opt.bodyMismatchKinds == base.bodyMismatchKinds);
  CHECK(opt.weaponMismatchKinds == base.weaponMismatchKinds);
  CHECK(opt.deferred == base.deferred);
  CHECK(opt.byAction.size() == base.byAction.size());
  for(const auto& [k, v] : opt.byAction) {
    const auto it = base.byAction.find(k);
    CHECK(it != base.byAction.end());
    if(it != base.byAction.end())
      CHECK(bucketEqual(v, it->second));
    }
  CHECK(opt.byAnimation.size() == base.byAnimation.size());
  for(const auto& [k, v] : opt.byAnimation) {
    const auto it = base.byAnimation.find(k);
    CHECK(it != base.byAnimation.end());
    if(it != base.byAnimation.end())
      CHECK(bucketEqual(v, it->second));
    }
  }

// ---------------------------------------------------------------------------
// Synthetic Animation::Sequence fixture builder
// ---------------------------------------------------------------------------
struct SyntheticSeqFixtures final {
  Animation::Sequence seqDraw1h;
  Animation::Sequence seqDrawBow;
  Animation::Sequence seqDrawMagic;
  Animation::Sequence seqRemoveWeapon;
  Animation::Sequence seqItemInsertFirst;
  Animation::Sequence seqItemRemoveFirst;
  Animation::Sequence seqFightBeforeItem;
  Animation::Sequence seqToStand;
  Animation::Sequence seqWoundedTo;
  Animation::Sequence seqLoopWeapon;
  Animation::Sequence seqTransitionCombo;
  Animation::Sequence seqStumble;
  Animation::Sequence seqParade;
  Animation::Sequence seqRotate;
  Animation::Sequence seqItemInteract;
  Animation::Sequence seqSelfLoop;
  Animation::Sequence seqLongSpeedEnd;
  Animation::Sequence seqZeroEvents;
  Animation::Sequence seqRichEvents;

  static Animation::Sequence makeSeq(std::string name,
                                     uint32_t layer,
                                     uint32_t numFrames,
                                     float fpsRate,
                                     Animation::AnimClass cls,
                                     asset::AnimationFlags flags = asset::AnimationFlags::NONE) {
    Animation::Sequence seq;
    seq.name    = std::move(name);
    seq.layer   = layer;
    seq.animCls = cls;
    seq.flags   = flags;
    seq.data    = std::make_shared<Animation::AnimData>();
    seq.data->firstFrame = 0;
    seq.data->numFrames  = numFrames > 0 ? numFrames : 1u;
    seq.data->lastFrame  = seq.data->numFrames - 1u;
    seq.data->fpsRate    = fpsRate > 0.f ? fpsRate : 25.f;
    return seq;
    }

  static asset::MdsEventTag makeTag(asset::MdsEventType type, int32_t frame,
                                    asset::MdsFightMode fm = asset::MdsFightMode::NONE) {
    asset::MdsEventTag tag{};
    tag.type       = type;
    tag.frame      = frame;
    tag.fight_mode = fm;
    return tag;
    }

  SyntheticSeqFixtures() {
    seqDraw1h = makeSeq("T_1H_DRAW_SYNTH", 1, 20, 25.f, Animation::Transition);
    seqDraw1h.data->events.push_back(makeTag(asset::MdsEventType::SET_FIGHT_MODE, 5, asset::MdsFightMode::SINGLE_HANDED));
    seqDraw1h.data->setupEvents(seqDraw1h.data->fpsRate);

    seqDrawBow = makeSeq("T_BOW_DRAW_SYNTH", 1, 20, 25.f, Animation::Transition);
    seqDrawBow.data->events.push_back(makeTag(asset::MdsEventType::SET_FIGHT_MODE, 6, asset::MdsFightMode::BOW));
    seqDrawBow.data->setupEvents(seqDrawBow.data->fpsRate);

    seqDrawMagic = makeSeq("T_MAG_DRAW_SYNTH", 1, 15, 25.f, Animation::Transition);
    seqDrawMagic.data->events.push_back(makeTag(asset::MdsEventType::SET_FIGHT_MODE, 4, asset::MdsFightMode::MAGIC));
    seqDrawMagic.data->setupEvents(seqDrawMagic.data->fpsRate);

    seqRemoveWeapon = makeSeq("T_1H_REMOVE_SYNTH", 1, 15, 25.f, Animation::Transition);
    seqRemoveWeapon.data->events.push_back(makeTag(asset::MdsEventType::SET_FIGHT_MODE, 7, asset::MdsFightMode::NONE));
    seqRemoveWeapon.data->setupEvents(seqRemoveWeapon.data->fpsRate);

    seqItemInsertFirst = makeSeq("T_ITEM_INSERT_SYNTH", 2, 24, 24.f, Animation::Transition);
    seqItemInsertFirst.data->events.push_back(makeTag(asset::MdsEventType::ITEM_INSERT, 3));
    seqItemInsertFirst.data->events.push_back(makeTag(asset::MdsEventType::SET_FIGHT_MODE, 9, asset::MdsFightMode::SINGLE_HANDED));
    seqItemInsertFirst.data->setupEvents(seqItemInsertFirst.data->fpsRate);

    seqItemRemoveFirst = makeSeq("T_ITEM_REMOVE_SYNTH", 2, 24, 24.f, Animation::Transition);
    seqItemRemoveFirst.data->events.push_back(makeTag(asset::MdsEventType::ITEM_REMOVE, 4));
    seqItemRemoveFirst.data->setupEvents(seqItemRemoveFirst.data->fpsRate);

    seqFightBeforeItem = makeSeq("T_FIGHT_THEN_ITEM", 2, 24, 24.f, Animation::Transition);
    seqFightBeforeItem.data->events.push_back(makeTag(asset::MdsEventType::SET_FIGHT_MODE, 2, asset::MdsFightMode::BOW));
    seqFightBeforeItem.data->events.push_back(makeTag(asset::MdsEventType::ITEM_INSERT, 8));
    seqFightBeforeItem.data->setupEvents(seqFightBeforeItem.data->fpsRate);

    seqLongSpeedEnd = makeSeq("T_VERY_LONG_SWORD_DRAW_TRANSITION", 1, 20, 25.f, Animation::Transition);
    seqLongSpeedEnd.data->setupEvents(seqLongSpeedEnd.data->fpsRate);

    seqToStand = makeSeq("T_SIT_2_STAND", 1, 15, 25.f, Animation::Transition);
    seqToStand.nextPtr = &seqLongSpeedEnd;
    seqToStand.data->setupEvents(seqToStand.data->fpsRate);

    seqWoundedTo = makeSeq("T_WOUNDED_2_STAND_SYNTH", 1, 18, 30.f, Animation::Transition);
    seqWoundedTo.data->setupEvents(seqWoundedTo.data->fpsRate);

    seqLoopWeapon = makeSeq("S_1H_LOOP_SYNTH", 1, 25, 25.f, Animation::Loop);
    seqLoopWeapon.nextPtr = &seqLoopWeapon;
    seqLoopWeapon.data->events.push_back(makeTag(asset::MdsEventType::SET_FIGHT_MODE, 5, asset::MdsFightMode::SINGLE_HANDED));
    seqLoopWeapon.data->setupEvents(seqLoopWeapon.data->fpsRate);

    seqTransitionCombo = makeSeq("S_1HATTACK_SYNTH", 1, 30, 30.f, Animation::Transition);
    {
      asset::MdsEventTag opt{};
      opt.type   = asset::MdsEventType::OPTIMAL_FRAME;
      opt.frames = {6, 16};
      seqTransitionCombo.data->events.push_back(opt);

      asset::MdsEventTag hitEnd{};
      hitEnd.type   = asset::MdsEventType::HIT_END;
      hitEnd.frames = {12, 24};
      seqTransitionCombo.data->events.push_back(hitEnd);

      asset::MdsEventTag win{};
      win.type   = asset::MdsEventType::COMBO_WINDOW;
      win.frames = {8, 12, 18, 24};
      seqTransitionCombo.data->events.push_back(win);

      asset::MdsSoundEffect sfx{};
      sfx.name  = "WHOOSH";
      sfx.frame = 5;
      seqTransitionCombo.data->sfx.push_back(sfx);

      asset::MdsSoundEffectGround gfx{};
      gfx.name  = "STEP";
      gfx.frame = 10;
      seqTransitionCombo.data->gfx.push_back(gfx);

      seqTransitionCombo.data->setupEvents(seqTransitionCombo.data->fpsRate);
    }

    seqStumble = makeSeq("T_STUMBLE_SYNTH", 1, 10, 25.f, Animation::Transition);
    seqStumble.nextPtr = &seqLongSpeedEnd;
    seqStumble.data->setupEvents(seqStumble.data->fpsRate);

    seqParade = makeSeq("T_PARADE_SYNTH", 1, 10, 25.f, Animation::Transition);
    seqParade.nextPtr = &seqLongSpeedEnd;
    seqParade.data->setupEvents(seqParade.data->fpsRate);

    seqRotate = makeSeq("T_TURNL_SYNTH", 20, 10, 25.f, Animation::Transition, asset::AnimationFlags::ROTATE);
    seqRotate.nextPtr = &seqLongSpeedEnd;
    seqRotate.data->setupEvents(seqRotate.data->fpsRate);

    seqItemInteract = makeSeq("S_POTION_SYNTH", 21, 10, 25.f, Animation::Transition);
    seqItemInteract.nextPtr = &seqLongSpeedEnd;
    seqItemInteract.data->setupEvents(seqItemInteract.data->fpsRate);

    seqSelfLoop = makeSeq("T_SELF_LOOP_SYNTH", 1, 10, 25.f, Animation::Transition);
    seqSelfLoop.nextPtr = &seqSelfLoop;
    seqSelfLoop.data->setupEvents(seqSelfLoop.data->fpsRate);

    seqZeroEvents = makeSeq("T_ZERO_EVENTS_SYNTH", 1, 12, 24.f, Animation::Transition);
    seqZeroEvents.data->setupEvents(seqZeroEvents.data->fpsRate);

    seqRichEvents = makeSeq("T_RICH_EVENTS_SYNTH", 1, 40, 25.f, Animation::Transition);
    for(int32_t f = 2; f <= 30; f += 4)
      seqRichEvents.data->events.push_back(makeTag(asset::MdsEventType::SET_FIGHT_MODE, f,
                                                   (f % 8 == 2) ? asset::MdsFightMode::SINGLE_HANDED
                                                                : asset::MdsFightMode::NONE));
    seqRichEvents.data->events.push_back(makeTag(asset::MdsEventType::ITEM_INSERT, 5));
    seqRichEvents.data->setupEvents(seqRichEvents.data->fpsRate);
    }
  };

// ---------------------------------------------------------------------------
// Synthetic empty_game + MEADOW.ZEN setup (zero Gothic II assets)
// ---------------------------------------------------------------------------
asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name              = "MEADOW_GRASS";
  grass.group             = asset::MaterialGroup::EARTH;
  grass.color             = asset::Color{76, 118, 62, 255};
  grass.texture           = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

  constexpr int   N    = 32;
  constexpr float Half = 6400.f;
  constexpr float Step = (2.f * Half) / float(N);

  mesh.vertices.reserve(size_t((N + 1) * (N + 1)));
  mesh.features.reserve(size_t((N + 1) * (N + 1)));

  asset::Vec3 bmin{ 1e9f,  1e9f,  1e9f};
  asset::Vec3 bmax{-1e9f, -1e9f, -1e9f};

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      const float y = 40.f * std::sin(x * 0.0007f) * std::cos(z * 0.0007f);
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);

      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }

  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);

      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }

  return mesh;
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  std::error_code ec;
  fs::remove_all(outDir, ec);
  fs::create_directories(outDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", outDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

void configureHeadlessCamera(GameSession& session, const Tempest::Vec3& pos) {
  auto& cam = session.camera();
  cam.setViewport(1280, 720);
  cam.setMarvinMode(Camera::M_Free);
  cam.setPosition(pos);
  cam.setAngles(Tempest::PointF{0.f, 0.f});
  }

// ---------------------------------------------------------------------------
// 1. Footprint & SpeedMap unit contract
// ---------------------------------------------------------------------------
void testFootprintAndSpeedMap() {
  std::printf("Footprint: sizeof(NpcLogicalState)=%zu B, sizeof(Layer)=%zu B, "
              "sizeof(ActionClock)=%zu B, sizeof(SpeedMap)=%zu B, "
              "sizeof(PendingAction)=%zu B, sizeof(Event)=%zu B\n",
              sizeof(NpcLogicalState),
              sizeof(NpcLogicalState::Layer),
              sizeof(NpcLogicalState::ActionClock),
              sizeof(NpcLogicalState::SpeedMap),
              sizeof(NpcLogicalState::PendingAction),
              sizeof(NpcLogicalState::Event));

  if(sizeof(void*) == 8 && sizeof(std::vector<int>) == 24) {
    CHECK(sizeof(NpcLogicalState::SpeedMap) == 24);
#if !defined(_GLIBCXX_DEBUG) && !defined(_DEBUG)
    CHECK(sizeof(NpcLogicalState) <= 160);
    CHECK(sizeof(NpcLogicalState::Layer) <= 96);
    CHECK(sizeof(NpcLogicalState::ActionClock) <= 40);
#endif
    }

  // Empty SpeedMap: zero heap allocations, size 0.
  {
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter counter(allocs, bytes);
      NpcLogicalState::SpeedMap emptyMap;
      CHECK(emptyMap.empty());
      CHECK(emptyMap.size() == 0);
      CHECK(emptyMap.begin() == emptyMap.end());
      CHECK(emptyMap.find("MISSING_LONG_ANIMATION_SPEED_KEY") == emptyMap.end());
    }
    if(kCanCountAllocs)
      CHECK(allocs == 0);
  }

  // Insertion, overwrite, sorted invariant, std::map parity, zero-alloc hit/miss.
  NpcLogicalState::SpeedMap sm;
  std::map<std::string, float> oracle;

  const std::pair<const char*, float> entries[] = {
    {"T_1H_VERY_LONG_ANIMATION_KEY_Z", 1.25f},
    {"T_1H_VERY_LONG_ANIMATION_KEY_A", 0.85f},
    {"T_1H_VERY_LONG_ANIMATION_KEY_M", 1.50f},
    {"SHORT_A", 2.00f},
    {"SHORT_B", 0.50f},
    };
  for(const auto& [k, v] : entries) {
    sm[k]     = v;
    oracle[k] = v;
    }

  // Default-insertion on operator[] miss matches std::map (0.f).
  {
    const float& v1 = sm["T_1H_VERY_LONG_MISSING_INSERTED"];
    const float& v2 = oracle["T_1H_VERY_LONG_MISSING_INSERTED"];
    CHECK(v1 == 0.f && v2 == 0.f);
  }

  CHECK(sm.size() == oracle.size());
  for(size_t i = 1; i < sm.entries.size(); ++i)
    CHECK(sm.entries[i - 1].first < sm.entries[i].first);
  CHECK(speedsEqual(sm, oracle));

  // Zero-alloc hit update & miss lookup (even for >15-char non-SSO string_view keys).
  {
    const std::string hitKey  = "T_1H_VERY_LONG_ANIMATION_KEY_M";
    const std::string missKey = "T_1H_VERY_LONG_NONEXISTENT_LOOKUP_KEY";
    const NpcLogicalState::SpeedMap& csm = sm;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter counter(allocs, bytes);
      const auto itMiss = csm.find(std::string_view(missKey));
      CHECK(itMiss == csm.end());
      const auto itHit = csm.find(std::string_view(hitKey));
      CHECK(itHit != csm.end() && itHit->second == 1.50f);
      sm[std::string_view(hitKey)] = 1.75f;
    }
    oracle[hitKey] = 1.75f;
    if(kCanCountAllocs)
      CHECK(allocs == 0);
    CHECK(speedsEqual(sm, oracle));
  }

  // operator== across different insertion orders and mismatches.
  {
    NpcLogicalState::SpeedMap smRev;
    smRev.reserve(oracle.size());
    for(auto it = oracle.rbegin(); it != oracle.rend(); ++it)
      smRev[it->first] = it->second;
    CHECK(sm == smRev);

    smRev["SHORT_A"] = 9.9f;
    CHECK(!(sm == smRev));

    smRev["SHORT_A"] = oracle["SHORT_A"];
    CHECK(sm == smRev);

    smRev["EXTRA_KEY_FOR_SIZE_MISMATCH"] = 1.f;
    CHECK(!(sm == smRev));
  }

  // Copy/move isolation on SpeedMap.
  {
    NpcLogicalState::SpeedMap copy(sm);
    CHECK(copy == sm);
    copy["SHORT_A"] = 4.25f;
    {
      const auto it = sm.find("SHORT_A");
      CHECK(it != sm.end() && it->second == 2.00f);
    }
    CHECK(!(copy == sm));

    NpcLogicalState::SpeedMap moved(std::move(copy));
    {
      const auto it = moved.find("SHORT_A");
      CHECK(it != moved.end() && it->second == 4.25f);
    }
    CHECK(copy.empty());
    copy["REUSED_AFTER_MOVE"] = 3.f;
    {
      const auto it = copy.find("REUSED_AFTER_MOVE");
      CHECK(copy.size() == 1 && it != copy.end() && it->second == 3.f);
    }

    const size_t capBefore = moved.entries.capacity();
    moved.clear();
    CHECK(moved.empty() && moved.size() == 0);
    CHECK(moved.entries.capacity() == capBefore);

    // Copy-assign and move-assign from a moved-from SpeedMap must stay empty and reusable.
    NpcLogicalState::SpeedMap emptySource(std::move(moved));
    NpcLogicalState::SpeedMap copyFromMoved;
    copyFromMoved["PRE_EXISTING"] = 7.f;
    copyFromMoved = moved;
    CHECK(copyFromMoved.empty() && copyFromMoved.size() == 0);

    NpcLogicalState::SpeedMap moveFromMoved;
    moveFromMoved["PRE_EXISTING_2"] = 8.f;
    moveFromMoved = std::move(copyFromMoved);
    CHECK(moveFromMoved.empty() && moveFromMoved.size() == 0);
    moveFromMoved["REUSED_AFTER_ASSIGN"] = 2.25f;
    {
      const auto it = moveFromMoved.find("REUSED_AFTER_ASSIGN");
      CHECK(moveFromMoved.size() == 1 && it != moveFromMoved.end() && it->second == 2.25f);
    }
    moved = std::move(emptySource);
    moved.clear();

    // reserve() + short SSO keys -> zero heap allocations on insert.
    moved.reserve(4);
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter counter(allocs, bytes);
      moved["K1"] = 1.1f;
      moved["K2"] = 1.2f;
      moved["K3"] = 1.3f;
    }
    if(kCanCountAllocs)
      CHECK(allocs == 0);
  }

  // Empty string key "", -0.0f vs +0.0f, and NaN operator== parity with std::map.
  {
    NpcLogicalState::SpeedMap smEmptyA, smEmptyB;
    std::map<std::string, float> mapEmptyA, mapEmptyB;
    smEmptyA[""] = 1.25f;
    mapEmptyA[""] = 1.25f;
    CHECK(speedsEqual(smEmptyA, mapEmptyA));
    CHECK(smEmptyA.find(std::string_view("")) != smEmptyA.end());
    CHECK(smEmptyA.find(std::string_view(""))->second == 1.25f);
    CHECK((smEmptyA == smEmptyB) == (mapEmptyA == mapEmptyB));

    NpcLogicalState::SpeedMap smNeg, smPos;
    std::map<std::string, float> mapNeg, mapPos;
    smNeg["ZERO_KEY"] = -0.0f;
    smPos["ZERO_KEY"] = +0.0f;
    mapNeg["ZERO_KEY"] = -0.0f;
    mapPos["ZERO_KEY"] = +0.0f;
    CHECK((smNeg == smPos) == (mapNeg == mapPos));

    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    NpcLogicalState::SpeedMap smNanA, smNanB;
    std::map<std::string, float> mapNanA, mapNanB;
    smNanA["NAN_KEY"] = nanVal;
    smNanB["NAN_KEY"] = nanVal;
    mapNanA["NAN_KEY"] = nanVal;
    mapNanB["NAN_KEY"] = nanVal;
    CHECK((smNanA == smNanB) == (mapNanA == mapNanB));
    CHECK(!(smNanA == smNanB));
  }

  // NpcLogicalState value-init & copy/move isolation.
  {
    NpcLogicalState a;
    a.speeds["T_LONG_SPEED_KEY_ISOLATION"] = 1.5f;
    a.worldStep = 16;
    a.initialized = true;
    NpcLogicalState b(a);
    b.speeds["T_LONG_SPEED_KEY_ISOLATION"] = 2.5f;
    {
      const auto it = a.speeds.find("T_LONG_SPEED_KEY_ISOLATION");
      CHECK(it != a.speeds.end() && it->second == 1.5f);
    }
    NpcLogicalState c(std::move(b));
    {
      const auto it = c.speeds.find("T_LONG_SPEED_KEY_ISOLATION");
      CHECK(it != c.speeds.end() && it->second == 2.5f);
    }
    CHECK(b.speeds.empty());
    c = {};
    CHECK(!c.initialized && c.layers.empty() && c.speeds.empty() && c.admissions.empty());
  }
  }

// ---------------------------------------------------------------------------
// 2. Synthetic & Live Parity Suite (runs in both audit=0 and audit=1)
// ---------------------------------------------------------------------------
void runSyntheticAndLiveParitySuite(Gothic& gothic, bool auditEnabled) {
  const SyntheticSeqFixtures fx;

  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr);
  CHECK(session->player() != nullptr);
  auto* world = session->world();
  auto* hero  = session->player();
  if(world == nullptr || hero == nullptr)
    return;
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});

  Npc* npcOpt  = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
  Npc* npcBase = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{400.f, 0.f, 0.f});
  CHECK(npcOpt != nullptr && npcBase != nullptr);
  if(npcOpt == nullptr || npcBase == nullptr)
    return;

  npcOpt->setExternalControl(true);
  npcOpt->clearAiQueue();
  npcBase->setExternalControl(true);
  npcBase->clearAiQueue();

  // Warm one world tick/animation pass before resetting NpcLogicAudit so hero/NPC
  // Tick initialization happens cleanly before paired audit comparisons.
  session->tick(16);
  session->updateAnimation(16);

  // Initial sync to initialize both shadows identically.
  if(auditEnabled)
    NpcLogicAudit::reset();

  NpcLogicalState& opt = NpcLogicalStateContract::logicalBody(*npcOpt);
  BaselineNpcLogicalState base;
  base.worldStep = opt.worldStep;

  opt.sync(*npcOpt, true);
  base.sync(*npcBase, true, AI_None, nullptr, auditEnabled);
  assertLogicalStateParity(opt, base);
  if(auditEnabled)
    assertAuditStatsParity(NpcLogicAudit::stats(), base.auditStats);

  // Test 2a: Direct schedule() + advance() parity across all synthetic sequences.
  {
    const Animation::Sequence* const canonicalSeqs[] = {
      &fx.seqDraw1h, &fx.seqDrawBow, &fx.seqDrawMagic, &fx.seqRemoveWeapon,
      &fx.seqItemInsertFirst, &fx.seqItemRemoveFirst, &fx.seqFightBeforeItem,
      &fx.seqToStand, &fx.seqWoundedTo, &fx.seqLoopWeapon, &fx.seqTransitionCombo,
      &fx.seqStumble, &fx.seqParade, &fx.seqRotate, &fx.seqItemInteract,
      &fx.seqSelfLoop, &fx.seqRichEvents,
      };
    const BodyState states[] = {BS_NONE, BS_RUN, BS_STUMBLE, BS_PARADE, BS_ITEMINTERACT};

    for(const auto* seq : canonicalSeqs) {
      for(BodyState bs : states) {
        NpcLogicalState sOpt;
        BaselineNpcLogicalState sBase;
        sOpt.initialized  = true;
        sBase.initialized = true;
        sOpt.speeds["T_VERY_LONG_SWORD_DRAW_TRANSITION"]  = 1.5f;
        sBase.speeds["T_VERY_LONG_SWORD_DRAW_TRANSITION"] = 1.5f;

        NpcLogicalState::Layer lOpt;
        lOpt.sequence = seq;
        lOpt.start    = 1000;
        lOpt.origin   = 1000;
        lOpt.speed    = 1.2f;
        lOpt.state    = bs;
        lOpt.combo    = 1;
        sOpt.schedule(lOpt);
        // Also test classifyAction via sync() later; for direct advance() parity match initial action.
        sOpt.layers.push_back(std::move(lOpt));

        BaselineNpcLogicalState::Layer lBase;
        lBase.sequence = seq;
        lBase.start    = 1000;
        lBase.origin   = 1000;
        lBase.speed    = 1.2f;
        lBase.state    = bs;
        lBase.combo    = 1;
        sBase.schedule(lBase, auditEnabled);
        sBase.layers.push_back(std::move(lBase));

        sOpt.updateBody();
        sBase.updateBody();
        assertLogicalStateParity(sOpt, sBase);

        for(uint64_t t = 1000; t <= 4000; t += 250) {
          sOpt.advance(t);
          sBase.advance(t, auditEnabled);
          assertLogicalStateParity(sOpt, sBase);
          }
        }
      }

    // settled() parity across active layers, due weaponEvents, expired expectedEnd,
    // isRotate / BS_ITEMINTERACT / nextPtr == sequence retention, and override mismatches.
    {
      NpcLogicalState seedOpt;
      seedOpt.sync(*npcOpt, true);
      BaselineNpcLogicalState seedBase;
      seedBase.sync(*npcBase, true, AI_None, nullptr, auditEnabled);
      const uint64_t nowTick = world->tickCount();

      auto checkSettledParity = [&](const NpcLogicalState& sOpt, const BaselineNpcLogicalState& sBase, bool expectedWhenNoAudit) {
        const bool o = sOpt.settled(*npcOpt);
        const bool b = sBase.settled(*npcBase, auditEnabled);
        CHECK(o == b);
        if(!auditEnabled)
          CHECK(o == expectedWhenNoAudit);
        };

      // Active loop layer (not due): settled == true (when !auditEnabled)
      {
        NpcLogicalState sOpt = seedOpt;
        BaselineNpcLogicalState sBase = seedBase;
        NpcLogicalState::Layer lOpt;
        lOpt.sequence = &fx.seqLoopWeapon;
        lOpt.start    = nowTick;
        lOpt.origin   = nowTick;
        lOpt.state    = BS_RUN;
        sOpt.schedule(lOpt);
        for(auto& we : lOpt.weaponEvents)
          we.first = nowTick + 5000;
        sOpt.layers.push_back(std::move(lOpt));
        sOpt.updateBody();

        BaselineNpcLogicalState::Layer lBase;
        lBase.sequence = &fx.seqLoopWeapon;
        lBase.start    = nowTick;
        lBase.origin   = nowTick;
        lBase.state    = BS_RUN;
        sBase.schedule(lBase, auditEnabled);
        for(auto& we : lBase.weaponEvents)
          we.first = nowTick + 5000;
        sBase.layers.push_back(std::move(lBase));
        sBase.updateBody();

        checkSettledParity(sOpt, sBase, true);

        // Due weaponEvent -> settled == false
        sOpt.layers[0].weaponEvents[0].first  = nowTick;
        sBase.layers[0].weaponEvents[0].first = nowTick;
        checkSettledParity(sOpt, sBase, false);

        // Override mismatches -> settled == false
        sOpt.layers[0].weaponEvents[0].first  = nowTick + 5000;
        sBase.layers[0].weaponEvents[0].first = nowTick + 5000;
        sOpt.interactiveState  = BS_SIT;
        sBase.interactiveState = BS_SIT;
        checkSettledParity(sOpt, sBase, false);
        sOpt.interactiveState.reset();
        sBase.interactiveState.reset();

        sOpt.externalState  = BS_DEAD;
        sBase.externalState = BS_DEAD;
        checkSettledParity(sOpt, sBase, false);
        sOpt.externalState.reset();
        sBase.externalState.reset();

        sOpt.executorState  = BS_WALK;
        sBase.executorState = BS_WALK;
        checkSettledParity(sOpt, sBase, false);
        sOpt.executorState  = seedOpt.executorState;
        sBase.executorState = seedBase.executorState;
        checkSettledParity(sOpt, sBase, true);
      }

      // Expired expectedEnd: normal Transition -> settled == false;
      // isRotate / BS_ITEMINTERACT / nextPtr == sequence -> settled == true.
      const struct {
        const Animation::Sequence* seq;
        BodyState                  state;
        bool                       expectedSettled;
        } retainCases[] = {
          {&fx.seqZeroEvents,   BS_NONE,         false},
          {&fx.seqRotate,       BS_NONE,         true},
          {&fx.seqItemInteract, BS_ITEMINTERACT, true},
          {&fx.seqSelfLoop,     BS_NONE,         true},
          };
      for(const auto& rc : retainCases) {
        NpcLogicalState sOpt = seedOpt;
        BaselineNpcLogicalState sBase = seedBase;

        NpcLogicalState::Layer lOpt;
        lOpt.sequence    = rc.seq;
        lOpt.start       = nowTick > 1000 ? nowTick - 1000 : 0;
        lOpt.origin      = lOpt.start;
        lOpt.state       = rc.state;
        lOpt.expectedEnd = nowTick;
        sOpt.layers.push_back(std::move(lOpt));
        sOpt.updateBody();

        BaselineNpcLogicalState::Layer lBase;
        lBase.sequence    = rc.seq;
        lBase.start       = nowTick > 1000 ? nowTick - 1000 : 0;
        lBase.origin      = lBase.start;
        lBase.state       = rc.state;
        lBase.expectedEnd = nowTick;
        sBase.layers.push_back(std::move(lBase));
        sBase.updateBody();

        checkSettledParity(sOpt, sBase, rc.expectedSettled);
        }
    }
  }

  // Test 2b: Pose::startAnim / stopAnim / setAnimSpeed / setLayerSpeed / hitStop /
  // recordLogicalWeapon + sync() + admit() + rebuild parity in lockstep.
  {
    if(auditEnabled)
      NpcLogicAudit::reset();
    opt = {};
    base = {};
    opt.sync(*npcOpt, true);
    base.sync(*npcBase, true, AI_None, nullptr, auditEnabled);
    base.worldStep = opt.worldStep;
    assertLogicalStateParity(opt, base);

    AnimationSolver dummySolver;
    auto& poseOpt  = NpcLogicalStateContract::pose(*npcOpt);
    auto& poseBase = NpcLogicalStateContract::pose(*npcBase);

    auto syncBoth = [&](Action adm = AI_None, const Animation::Sequence* req = nullptr) {
      opt.sync(*npcOpt, false, adm, req);
      base.sync(*npcBase, false, adm, req, auditEnabled);
      assertLogicalStateParity(opt, base);
      if(auditEnabled)
        assertAuditStatsParity(NpcLogicAudit::stats(), base.auditStats);
      };

    // 1. Speed override (>15-char name) + startAnim + body admission with aniWaitTime.
    poseOpt.setAnimSpeed("T_VERY_LONG_SWORD_DRAW_TRANSITION", 1.5f);
    poseBase.setAnimSpeed("T_VERY_LONG_SWORD_DRAW_TRANSITION", 1.5f);
    syncBoth();

    const uint64_t t0 = world->tickCount();
    NpcLogicalStateContract::setAniWaitTime(*npcOpt, t0 + 2000);
    NpcLogicalStateContract::setAniWaitTime(*npcBase, t0 + 2000);
    CHECK(poseOpt.startAnim(dummySolver, &fx.seqToStand, 0, BS_NONE, Pose::NoHint, t0));
    CHECK(poseBase.startAnim(dummySolver, &fx.seqToStand, 0, BS_NONE, Pose::NoHint, t0));
    // Non-empty logicalInputs -> both settled() return false
    CHECK(opt.settled(*npcOpt) == base.settled(*npcBase, auditEnabled));
    CHECK(!opt.settled(*npcOpt));
    syncBoth(AI_StandUp, &fx.seqToStand);
    CHECK(opt.settled(*npcOpt) == base.settled(*npcBase, auditEnabled));

    // 2. Advance world clock past seqToStand -> nextPtr (seqLongSpeedEnd with SpeedMap override).
    session->tick(900);
    base.worldStep = opt.worldStep;
    syncBoth();
    CHECK(opt.layers.size() == 1 && opt.layers[0].sequence == &fx.seqLongSpeedEnd);
    CHECK(opt.layers[0].speed == 1.5f);

    // 3. Layer speed change + hitStop + recordLogicalWeapon.
    const uint64_t t1 = world->tickCount();
    poseOpt.setLayerSpeed(&fx.seqLongSpeedEnd, 2.0f, t1);
    poseBase.setLayerSpeed(&fx.seqLongSpeedEnd, 2.0f, t1);
    poseOpt.hitStop(t1 + 200, 0.25f);
    poseBase.hitStop(t1 + 200, 0.25f);
    poseOpt.recordLogicalWeapon(WeaponState::W1H, false);
    poseBase.recordLogicalWeapon(WeaponState::W1H, false);
    syncBoth();
    CHECK(opt.weapon == WeaponState::W1H);

    // 4. Explicit stopAnim (tests interrupted audit counters when auditEnabled).
    poseOpt.stopAllAnim();
    poseBase.stopAllAnim();
    syncBoth();

    // 5. Start seqDrawBow, seqFightBeforeItem, seqItemInsertFirst, seqLoopWeapon.
    const uint64_t t2 = world->tickCount();
    CHECK(poseOpt.startAnim(dummySolver, &fx.seqDrawBow, 0, BS_NONE, Pose::Force, t2));
    CHECK(poseBase.startAnim(dummySolver, &fx.seqDrawBow, 0, BS_NONE, Pose::Force, t2));
    syncBoth(AI_DrawWeapon, &fx.seqDrawBow);

    CHECK(poseOpt.startAnim(dummySolver, &fx.seqFightBeforeItem, 0, BS_NONE, Pose::Force, t2));
    CHECK(poseBase.startAnim(dummySolver, &fx.seqFightBeforeItem, 0, BS_NONE, Pose::Force, t2));
    syncBoth(AI_DrawWeapon, &fx.seqFightBeforeItem);

    CHECK(poseOpt.startAnim(dummySolver, &fx.seqItemInsertFirst, 0, BS_NONE, Pose::Force, t2));
    CHECK(poseBase.startAnim(dummySolver, &fx.seqItemInsertFirst, 0, BS_NONE, Pose::Force, t2));
    syncBoth(AI_UseItemToState, &fx.seqItemInsertFirst);

    CHECK(poseOpt.startAnim(dummySolver, &fx.seqLoopWeapon, 0, BS_RUN, Pose::Force, t2));
    CHECK(poseBase.startAnim(dummySolver, &fx.seqLoopWeapon, 0, BS_RUN, Pose::Force, t2));
    syncBoth(AI_PlayAnimBs, &fx.seqLoopWeapon);

    // Rebuild sync preserves exact layers and speeds.
    opt.sync(*npcOpt, true);
    base.sync(*npcBase, true, AI_None, nullptr, auditEnabled);
    assertLogicalStateParity(opt, base);

    // 6. Non-body admissions (all deferred reasons).
    const Action nonBodyActions[] = {
      AI_Wait, AI_GoToPoint, AI_GoToNpc, AI_GoToNextFp, AI_GotoItem, AI_Flee,
      AI_TurnToNpc, AI_TurnAway, AI_WhirlToNpc, AI_AlignToFp, AI_AlignToWp,
      AI_Output, AI_OutputSvm, AI_OutputSvmOverlay, AI_ProcessInfo,
      AI_SetWalkMode, AI_LookAtNpc,
      };
    for(Action kind : nonBodyActions) {
      opt.admit(*npcOpt, kind, nullptr);
      base.admit(*npcBase, kind, nullptr, auditEnabled);
      if(!auditEnabled)
        CHECK(opt.admissions.empty());
      }
    if(auditEnabled)
      assertAuditStatsParity(NpcLogicAudit::stats(), base.auditStats);

    syncBoth();

    // 7. eventFired, sequenceEnd, waitReleased audit parity.
    const uint64_t t3 = world->tickCount();
    poseOpt.stopAllAnim();
    poseBase.stopAllAnim();
    syncBoth();
    NpcLogicalStateContract::setAniWaitTime(*npcOpt, t3 + 500);
    NpcLogicalStateContract::setAniWaitTime(*npcBase, t3 + 500);
    CHECK(poseOpt.startAnim(dummySolver, &fx.seqTransitionCombo, 0, BS_HIT, Pose::Force, t3));
    CHECK(poseBase.startAnim(dummySolver, &fx.seqTransitionCombo, 0, BS_HIT, Pose::Force, t3));
    syncBoth(AI_Attack, &fx.seqTransitionCombo);

    if(!opt.layers.empty() && !opt.layers[0].events.empty()) {
      const auto& ev = opt.layers[0].events[0];
      opt.eventFired(opt.layers[0].sequence, opt.layers[0].origin, ev.source, ev.expected + 5);
      base.eventFired(base.layers[0].sequence, base.layers[0].origin, ev.source, ev.expected + 5, auditEnabled);
      // Unknown layer event -> event_before_layer_input
      opt.eventFired(&fx.seqZeroEvents, 999999, ev.source, t3 + 10);
      base.eventFired(&fx.seqZeroEvents, 999999, ev.source, t3 + 10, auditEnabled);
      }
    if(!opt.layers.empty()) {
      opt.sequenceEnd(opt.layers[0].sequence, opt.layers[0].origin, opt.layers[0].expectedEnd + 12);
      base.sequenceEnd(base.layers[0].sequence, base.layers[0].origin, base.layers[0].expectedEnd + 12, auditEnabled);
      }
    opt.waitReleased(t3 + 450);
    base.waitReleased(t3 + 450, auditEnabled);

    if(auditEnabled)
      assertAuditStatsParity(NpcLogicAudit::stats(), base.auditStats);
  }

  // Test 2c: ScopedAllocCounter checks on live Npc in empty_game.
  if(kCanCountAllocs) {
    Npc* liveNpc = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{600.f, 0.f, 0.f});
    CHECK(liveNpc != nullptr);
    if(liveNpc != nullptr) {
      auto& livePose = NpcLogicalStateContract::pose(*liveNpc);
      livePose.stopAllAnim();
      liveNpc->syncLogicalBodyState(true);
      auto& liveState = NpcLogicalStateContract::logicalBody(*liveNpc);

      if(!auditEnabled) {
        CHECK(liveState.settled(*liveNpc));

        // 0 heap allocations for non-body admit() + settled() remains true.
        const Action nonBody[] = {
          AI_Wait, AI_GoToPoint, AI_GoToNpc, AI_TurnToNpc, AI_Output, AI_SetWalkMode, AI_LookAtNpc,
          };
        {
          uint64_t allocs = 0, bytes = 0;
          {
            ScopedAllocCounter counter(allocs, bytes);
            for(Action kind : nonBody) {
              liveState.admit(*liveNpc, kind, nullptr);
              CHECK(liveState.settled(*liveNpc));
              }
          }
          CHECK(allocs == 0);
        }

        // 0 heap allocations for settled(*liveNpc) on settled and early-out unsettled states.
        {
          uint64_t allocs = 0, bytes = 0;
          {
            ScopedAllocCounter counter(allocs, bytes);
            CHECK(liveState.settled(*liveNpc));
            liveState.initialized = false;
            CHECK(!liveState.settled(*liveNpc));
            liveState.initialized = true;
            liveState.actionWait = true;
            liveState.nativeWaitEnd = NpcLogicalStateContract::aniWaitTime(*liveNpc) + 100;
            CHECK(!liveState.settled(*liveNpc));
            liveState.actionWait = false;
            liveState.body = BS_DEAD;
            CHECK(!liveState.settled(*liveNpc));
            liveState.updateBody();
            CHECK(liveState.settled(*liveNpc));
          }
          CHECK(allocs == 0);
        }

        // 0 heap allocations for steady-state idle sync().
        {
          uint64_t allocs = 0, bytes = 0;
          {
            ScopedAllocCounter counter(allocs, bytes);
            liveNpc->syncLogicalBodyState();
          }
          CHECK(allocs == 0);
        }
        } else {
        // Audit-on: warm schedule() reuses scratchEvents with 0 vector allocations.
        NpcLogicalState::Layer warmOptLayer;
        warmOptLayer.sequence = &fx.seqTransitionCombo;
        warmOptLayer.start    = 1000;
        warmOptLayer.origin   = 1000;
        warmOptLayer.speed    = 1.f;
        warmOptLayer.state    = BS_HIT;
        liveState.schedule(warmOptLayer); // warmup scratchEvents + layer.events + layer.weaponEvents

        BaselineNpcLogicalState::Layer warmBaseLayer;
        warmBaseLayer.sequence = &fx.seqTransitionCombo;
        warmBaseLayer.start    = 1000;
        warmBaseLayer.origin   = 1000;
        warmBaseLayer.speed    = 1.f;
        warmBaseLayer.state    = BS_HIT;
        base.schedule(warmBaseLayer, true); // warmup layer.events + layer.weaponEvents

        uint64_t optAllocs = 0, optThrowing = 0, optBytes = 0;
        {
          ScopedAllocCounter counter(optAllocs, optThrowing, optBytes);
          liveState.schedule(warmOptLayer);
        }
        uint64_t baseAllocs = 0, baseThrowing = 0, baseBytes = 0;
        {
          ScopedAllocCounter counter(baseAllocs, baseThrowing, baseBytes);
          base.schedule(warmBaseLayer, true);
        }
        CHECK(optThrowing == 0);
        CHECK(baseThrowing >= 1);

        // Zero-event sequence also has 0 total allocations on warm schedule().
        NpcLogicalState::Layer zeroLayer;
        zeroLayer.sequence = &fx.seqZeroEvents;
        zeroLayer.start    = 1000;
        zeroLayer.origin   = 1000;
        liveState.schedule(zeroLayer);
        uint64_t zeroAllocs = 0, zeroBytes = 0;
        {
          ScopedAllocCounter counter(zeroAllocs, zeroBytes);
          liveState.schedule(zeroLayer);
        }
        CHECK(zeroAllocs == 0);
        }
      }
    }
  }

// NPCs keep the answers of the dead/unconscious/talk/attack checks until their state changes.
void testStateStatusCache(Gothic& gothic) {
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;
  Npc* npc = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{200.f, 0.f, 0.f});
  CHECK(npc != nullptr);
  if(npc == nullptr)
    return;
  auto& rules = world->rules();
  const auto matchesRules = [&] {
    const AiStateTraits t = rules.aiStateTraits(npc->currentState());
    return npc->isDead() == t.has(AiStateTraits::Dead) && npc->isUnconscious() == t.has(AiStateTraits::Unconscious) &&
           npc->isTalk() == t.has(AiStateTraits::Talk) && npc->isAttack() == t.has(AiStateTraits::Attack);
    };
  CHECK(matchesRules() && !npc->isDown());

  for(const char* name : {"ZS_TALK", "ZS_ATTACK", "ZS_UNCONSCIOUS", "ZS_DEAD"}) {
    const std::string_view state = name;
    const ScriptFn         fn    = rules.findFunction(state);
    CHECK(fn.isValid());
    npc->clearState(true);
    CHECK(matchesRules() && !npc->isDown() && !npc->isTalk() && !npc->isAttack());
    CHECK(npc->startState(fn, ""));
    CHECK(matchesRules());
    CHECK(npc->isTalk()        == (state == "ZS_TALK"));
    CHECK(npc->isAttack()      == (state == "ZS_ATTACK"));
    CHECK(npc->isUnconscious() == (state == "ZS_UNCONSCIOUS"));
    CHECK(npc->isDead()        == (state == "ZS_DEAD"));
    // A hot reload of mods rebuilds the state tables and re-reads every NPC.
    world->refreshAiStateStatus();
    CHECK(matchesRules());
    }
  }

// ---------------------------------------------------------------------------
// 3. Paired A/B/B/A 1k & 10k Microbenchmark
// ---------------------------------------------------------------------------
struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  };

TimingStats summarizeTimings(std::vector<double>& samplesUs) {
  TimingStats stats;
  if(samplesUs.empty())
    return stats;
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  const size_t p95Idx = std::min((n * 95) / 100, n - 1);
  stats.p95Us = samplesUs[p95Idx];
  return stats;
  }

void runPairedBenchmarks(Gothic& gothic, bool auditEnabled) {
  const SyntheticSeqFixtures fx;
  auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
  auto* world  = session->world();
  auto* hero   = session->player();
  CHECK(world != nullptr && hero != nullptr);
  if(world == nullptr || hero == nullptr)
    return;
  configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});

  Npc* probeNpc = world->addNpc(hero->instanceSymbol(), hero->position() + Tempest::Vec3{150.f, 0.f, 0.f});
  CHECK(probeNpc != nullptr);
  if(probeNpc == nullptr)
    return;
  NpcLogicalStateContract::pose(*probeNpc).stopAllAnim();
  probeNpc->syncLogicalBodyState(true);

  using Clock = std::chrono::steady_clock;
  constexpr size_t kWarmup = 3;
  constexpr size_t kRounds = 21;
  const std::array<size_t, 2> sizes{1000, 10000};

  // Bench A: admit(non-body) + settled() + tail sync decision (when !auditEnabled)
  if(!auditEnabled) {
    NpcLogicalState seedOpt;
    seedOpt.sync(*probeNpc, true);
    BaselineNpcLogicalState seedBase;
    seedBase.sync(*probeNpc, true, AI_None, nullptr, false);

    for(size_t N : sizes) {
      std::vector<NpcLogicalState> optStates(N, seedOpt);
      std::vector<BaselineNpcLogicalState> baseStates(N, seedBase);

      const Action actions[] = {AI_Wait, AI_GoToPoint, AI_TurnToNpc, AI_Output};

      auto releaseBaseAdmissions = [&]() {
        for(auto& st : baseStates)
          std::vector<BaselineNpcLogicalState::PendingAction>().swap(st.admissions);
        };

      auto runBefore = [&](uint64_t& allocOut) {
        releaseBaseAdmissions();
        uint64_t allocs = 0, bytes = 0;
        size_t syncedCount = 0;
        uint32_t acc = 0;
        const auto t0 = Clock::now();
        {
          ScopedAllocCounter counter(allocs, bytes);
          for(size_t i = 0; i < N; ++i) {
            auto& st = baseStates[i];
            st.admit(*probeNpc, actions[i & 3u], nullptr, false);
            if(!st.settled(*probeNpc, false)) {
              st.sync(*probeNpc, false, AI_None, nullptr, false);
              ++syncedCount;
              }
            acc ^= uint32_t(st.body);
            }
        }
        const auto t1 = Clock::now();
        allocOut = allocs;
        CHECK(syncedCount == N);
        volatile uint32_t sink = acc ^ uint32_t(syncedCount);
        (void)sink;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      auto runAfter = [&](uint64_t& allocOut) {
        uint64_t allocs = 0, bytes = 0;
        size_t syncedCount = 0;
        uint32_t acc = 0;
        const auto t0 = Clock::now();
        {
          ScopedAllocCounter counter(allocs, bytes);
          for(size_t i = 0; i < N; ++i) {
            auto& st = optStates[i];
            st.admit(*probeNpc, actions[i & 3u], nullptr);
            if(!st.settled(*probeNpc)) {
              st.sync(*probeNpc);
              ++syncedCount;
              }
            acc ^= uint32_t(st.body);
            }
        }
        const auto t1 = Clock::now();
        allocOut = allocs;
        CHECK(syncedCount == 0);
        volatile uint32_t sink = acc ^ uint32_t(syncedCount);
        (void)sink;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      for(size_t w = 0; w < kWarmup; ++w) {
        uint64_t a0 = 0, a1 = 0;
        (void)runBefore(a0);
        (void)runAfter(a1);
        }

      std::vector<double> beforeUs, afterUs;
      beforeUs.reserve(kRounds);
      afterUs.reserve(kRounds);
      uint64_t allocBefore = 0, allocAfter = 0;

      for(size_t r = 0; r < kRounds; ++r) {
        uint64_t ab = 0, aa = 0;
        if((r & 1u) == 0u) {
          beforeUs.push_back(runBefore(ab));
          afterUs.push_back(runAfter(aa));
          } else {
          afterUs.push_back(runAfter(aa));
          beforeUs.push_back(runBefore(ab));
          }
        allocBefore = ab;
        allocAfter  = aa;
        }

      if(kCanCountAllocs) {
        CHECK(allocAfter == 0);
        CHECK(allocBefore > 0);
        }

      const auto bStats = summarizeTimings(beforeUs);
      const auto aStats = summarizeTimings(afterUs);
      std::printf("BENCH admit_nonbody_settled N=%zu rounds=%zu "
                  "before_median_us=%.3f before_p95_us=%.3f alloc_before=%llu "
                  "after_median_us=%.3f after_p95_us=%.3f alloc_after=%llu\n",
                  N, kRounds,
                  bStats.medianUs, bStats.p95Us, static_cast<unsigned long long>(allocBefore),
                  aStats.medianUs, aStats.p95Us, static_cast<unsigned long long>(allocAfter));
      }
    }

  // Bench B: schedule() + advance() across mixed SET_FIGHT_MODE / ITEM_INSERT / Loop / Transition
  {
    const Animation::Sequence* const seqs[] = {
      &fx.seqDraw1h, &fx.seqItemInsertFirst, &fx.seqLoopWeapon, &fx.seqTransitionCombo,
      };
    for(size_t N : sizes) {
      std::vector<NpcLogicalState> optStates(N);
      std::vector<BaselineNpcLogicalState> baseStates(N);
      for(size_t i = 0; i < N; ++i) {
        optStates[i].initialized  = true;
        baseStates[i].initialized = true;
        NpcLogicalState::Layer lOpt;
        lOpt.sequence = seqs[i & 3u];
        lOpt.start    = 1000;
        lOpt.origin   = 1000;
        optStates[i].layers.push_back(std::move(lOpt));

        BaselineNpcLogicalState::Layer lBase;
        lBase.sequence = seqs[i & 3u];
        lBase.start    = 1000;
        lBase.origin   = 1000;
        baseStates[i].layers.push_back(std::move(lBase));
        }

      auto runBefore = [&](uint64_t& allocOut) {
        uint64_t allocs = 0, throwing = 0, bytes = 0;
        const auto t0 = Clock::now();
        {
          ScopedAllocCounter counter(allocs, throwing, bytes);
          for(size_t i = 0; i < N; ++i) {
            auto& st = baseStates[i];
            st.layers[0].finished = false;
            st.layers[0].sequence = seqs[i & 3u];
            st.layers[0].start    = 1000;
            st.schedule(st.layers[0], auditEnabled);
            st.advance(1600, auditEnabled);
            }
        }
        const auto t1 = Clock::now();
        allocOut = throwing;
        uint32_t acc = 0;
        for(const auto& st : baseStates) {
          acc ^= uint32_t(st.body) ^ (uint32_t(st.weapon) << 8) ^ uint32_t(st.layers.size() << 16);
          for(const auto& l : st.layers)
            acc ^= uint32_t(l.expectedEnd) ^ uint32_t(l.state) ^ uint32_t(l.weaponEvents.size()) ^ uint32_t(l.events.size());
          }
        volatile uint32_t sink = acc;
        (void)sink;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      auto runAfter = [&](uint64_t& allocOut) {
        uint64_t allocs = 0, throwing = 0, bytes = 0;
        const auto t0 = Clock::now();
        {
          ScopedAllocCounter counter(allocs, throwing, bytes);
          for(size_t i = 0; i < N; ++i) {
            auto& st = optStates[i];
            st.layers[0].finished = false;
            st.layers[0].sequence = seqs[i & 3u];
            st.layers[0].start    = 1000;
            st.schedule(st.layers[0]);
            st.advance(1600);
            }
        }
        const auto t1 = Clock::now();
        allocOut = throwing;
        uint32_t acc = 0;
        for(const auto& st : optStates) {
          acc ^= uint32_t(st.body) ^ (uint32_t(st.weapon) << 8) ^ uint32_t(st.layers.size() << 16);
          for(const auto& l : st.layers)
            acc ^= uint32_t(l.expectedEnd) ^ uint32_t(l.state) ^ uint32_t(l.weaponEvents.size()) ^ uint32_t(l.events.size());
          }
        volatile uint32_t sink = acc;
        (void)sink;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      for(size_t w = 0; w < kWarmup; ++w) {
        uint64_t a0 = 0, a1 = 0;
        (void)runBefore(a0);
        (void)runAfter(a1);
        }

      std::vector<double> beforeUs, afterUs;
      beforeUs.reserve(kRounds);
      afterUs.reserve(kRounds);
      uint64_t allocBefore = 0, allocAfter = 0;

      for(size_t r = 0; r < kRounds; ++r) {
        uint64_t ab = 0, aa = 0;
        if((r & 1u) == 0u) {
          beforeUs.push_back(runBefore(ab));
          afterUs.push_back(runAfter(aa));
          } else {
          afterUs.push_back(runAfter(aa));
          beforeUs.push_back(runBefore(ab));
          }
        allocBefore = ab;
        allocAfter  = aa;
        }

      const auto bStats = summarizeTimings(beforeUs);
      const auto aStats = summarizeTimings(afterUs);
      std::printf("BENCH schedule_advance_%s N=%zu rounds=%zu "
                  "before_median_us=%.3f before_p95_us=%.3f alloc_before=%llu "
                  "after_median_us=%.3f after_p95_us=%.3f alloc_after=%llu\n",
                  auditEnabled ? "audit_on" : "audit_off",
                  N, kRounds,
                  bStats.medianUs, bStats.p95Us, static_cast<unsigned long long>(allocBefore),
                  aStats.medianUs, aStats.p95Us, static_cast<unsigned long long>(allocAfter));
      }
    }

  // Bench C: settled() mixed early-out vs full check
  if(!auditEnabled) {
    NpcLogicalState seedOpt;
    seedOpt.sync(*probeNpc, true);
    BaselineNpcLogicalState seedBase;
    seedBase.sync(*probeNpc, true, AI_None, nullptr, false);

    for(size_t N : sizes) {
      std::vector<NpcLogicalState> optStates(N, seedOpt);
      std::vector<BaselineNpcLogicalState> baseStates(N, seedBase);
      for(size_t i = 0; i < N; ++i) {
        if((i % 4u) == 1u) {
          // Early-out via actionWait mismatch
          optStates[i].actionWait     = true;
          optStates[i].nativeWaitEnd  = 99999;
          baseStates[i].actionWait    = true;
          baseStates[i].nativeWaitEnd = 99999;
          } else if((i % 4u) == 2u) {
          // Early-out via uninitialized
          optStates[i].initialized  = false;
          baseStates[i].initialized = false;
          } else if((i % 4u) == 3u) {
          // Active loop layer (full check)
          NpcLogicalState::Layer lOpt;
          lOpt.sequence = &fx.seqLoopWeapon;
          lOpt.start    = world->tickCount();
          lOpt.origin   = lOpt.start;
          lOpt.state    = BS_RUN;
          optStates[i].layers.push_back(std::move(lOpt));
          optStates[i].updateBody();

          BaselineNpcLogicalState::Layer lBase;
          lBase.sequence = &fx.seqLoopWeapon;
          lBase.start    = world->tickCount();
          lBase.origin   = lBase.start;
          lBase.state    = BS_RUN;
          baseStates[i].layers.push_back(std::move(lBase));
          baseStates[i].updateBody();
          }
        }

      auto runBefore = [&](uint64_t& allocOut, size_t& cntOut) {
        uint64_t allocs = 0, bytes = 0;
        size_t cnt = 0;
        const auto t0 = Clock::now();
        {
          ScopedAllocCounter counter(allocs, bytes);
          for(size_t i = 0; i < N; ++i)
            if(baseStates[i].settled(*probeNpc, false))
              ++cnt;
        }
        const auto t1 = Clock::now();
        allocOut = allocs;
        cntOut   = cnt;
        volatile size_t sink = cnt;
        (void)sink;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      auto runAfter = [&](uint64_t& allocOut, size_t& cntOut) {
        uint64_t allocs = 0, bytes = 0;
        size_t cnt = 0;
        const auto t0 = Clock::now();
        {
          ScopedAllocCounter counter(allocs, bytes);
          for(size_t i = 0; i < N; ++i)
            if(optStates[i].settled(*probeNpc))
              ++cnt;
        }
        const auto t1 = Clock::now();
        allocOut = allocs;
        cntOut   = cnt;
        volatile size_t sink = cnt;
        (void)sink;
        return std::chrono::duration<double, std::micro>(t1 - t0).count();
        };

      for(size_t w = 0; w < kWarmup; ++w) {
        uint64_t a0 = 0, a1 = 0;
        size_t c0 = 0, c1 = 0;
        (void)runBefore(a0, c0);
        (void)runAfter(a1, c1);
        CHECK(c0 == c1);
        }

      std::vector<double> beforeUs, afterUs;
      beforeUs.reserve(kRounds);
      afterUs.reserve(kRounds);
      uint64_t allocBefore = 0, allocAfter = 0;

      for(size_t r = 0; r < kRounds; ++r) {
        uint64_t ab = 0, aa = 0;
        size_t cntBefore = 0, cntAfter = 0;
        if((r & 1u) == 0u) {
          beforeUs.push_back(runBefore(ab, cntBefore));
          afterUs.push_back(runAfter(aa, cntAfter));
          } else {
          afterUs.push_back(runAfter(aa, cntAfter));
          beforeUs.push_back(runBefore(ab, cntBefore));
          }
        CHECK(cntBefore == cntAfter);
        allocBefore = ab;
        allocAfter  = aa;
        }

      if(kCanCountAllocs)
        CHECK(allocAfter == 0);

      const auto bStats = summarizeTimings(beforeUs);
      const auto aStats = summarizeTimings(afterUs);
      std::printf("BENCH settled_mixed N=%zu rounds=%zu "
                  "before_median_us=%.3f before_p95_us=%.3f alloc_before=%llu "
                  "after_median_us=%.3f after_p95_us=%.3f alloc_after=%llu\n",
                  N, kRounds,
                  bStats.medianUs, bStats.p95Us, static_cast<unsigned long long>(allocBefore),
                  aStats.medianUs, aStats.p95Us, static_cast<unsigned long long>(allocAfter));
      }
    }
  }

// ---------------------------------------------------------------------------
// 4. Child & Parent Entrypoints (process-isolated before Gothic/Workers init)
// ---------------------------------------------------------------------------
struct StandaloneApp final {
  TempDirGuard              tmpGuard;
  std::unique_ptr<CommandLine> cmd;
  std::unique_ptr<Resources>   resources;
  std::unique_ptr<Gothic>      gothic;

  StandaloneApp(const char* argv0, const fs::path& repoRoot, const std::string& suffix) {
    tmpGuard.path = fs::temp_directory_path() /
                    ("gothic_npc_logical_state_" + suffix + "_" + std::to_string(currentPid()));
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      argv0,
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };
    cmd = std::make_unique<CommandLine>(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd->isStandaloneGame());
    CHECK(cmd->rootPath().empty());

    resources = std::make_unique<Resources>();
    gothic    = std::make_unique<Gothic>();
    gothic->setupGlobalScripts();
    CHECK(gothic->isStandaloneGame());
    }
  };

#if !defined(_WIN32)
int runAuditChild() {
  try {
    CHECK(NpcLogicAudit::enabled());
    const fs::path repoRoot(MODKIT_REPO_ROOT);
    StandaloneApp app("gothic-npc-logical-state-contract-audit", repoRoot, "audit");
    runSyntheticAndLiveParitySuite(*app.gothic, true);
    runPairedBenchmarks(*app.gothic, true);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "AUDIT CHILD EXCEPTION: %s\n", e.what());
    ++g_failCount;
    }
  return g_failCount == 0 ? 0 : 1;
  }

int runTailCheckChild() {
  try {
    CHECK(AnimationTail::checking());
    CHECK(!NpcLogicAudit::enabled());
    const fs::path repoRoot(MODKIT_REPO_ROOT);
    StandaloneApp app("gothic-npc-logical-state-contract-tail", repoRoot, "tail");

    const SyntheticSeqFixtures fx;
    auto session = std::make_unique<GameSession>("meadow.zen", app.gothic->createStandaloneRules());
    auto* world  = session->world();
    auto* hero   = session->player();
    CHECK(world != nullptr && hero != nullptr);
    if(world == nullptr || hero == nullptr)
      return 1;
    configureHeadlessCamera(*session, Tempest::Vec3{0.f, 200.f, 0.f});

    std::vector<Npc*> npcs;
    for(size_t i = 0; i < 16; ++i) {
      auto* n = world->addNpc(hero->instanceSymbol(),
                              hero->position() + Tempest::Vec3{150.f + float(i) * 20.f, 0.f, 0.f});
      CHECK(n != nullptr);
      if(n != nullptr)
        npcs.push_back(n);
      }

    // Frame 1: initialize logicalBody for all NPCs.
    session->tick(16);
    session->updateAnimation(16);

    // Frame 2: non-body admissions must keep settled()==true and pass AnimationTail::Logic check.
    for(Npc* n : npcs) {
      NpcLogicalState::Tick tickGuard(*n, 16);
      {
        NpcLogicalState::Admission a1(*n, AI_Wait);
      }
      {
        NpcLogicalState::Admission a2(*n, AI_GoToPoint);
      }
      {
        NpcLogicalState::Admission a3(*n, AI_TurnToNpc);
      }
      {
        NpcLogicalState::Admission a4(*n, AI_Output);
      }
      CHECK(n->logicalBodyState().settled(*n));
      CHECK((n->animationTailPlan(false, false) & AnimationTail::Logic) == 0);
      }

    session->tick(16);
    session->updateAnimation(16);

    // Also verify an unsettled NPC runs Logic normally and leaves zero mismatches.
    AnimationSolver dummySolver;
    if(!npcs.empty()) {
      auto* activeNpc = npcs[0];
      auto& pose      = NpcLogicalStateContract::pose(*activeNpc);
      CHECK(pose.startAnim(dummySolver, &fx.seqDraw1h, 0, BS_NONE, Pose::Force, world->tickCount()));
      {
        NpcLogicalState::Admission adm(*activeNpc, AI_DrawWeapon);
        adm.sequence = &fx.seqDraw1h;
      }
      CHECK(!activeNpc->logicalBodyState().settled(*activeNpc));
      CHECK((activeNpc->animationTailPlan(false, false) & AnimationTail::Logic) != 0);
      session->tick(16);
      session->updateAnimation(16);
      }

    CHECK(AnimationTail::checkedCount() > 0);
    CHECK(AnimationTail::mismatchedCount() == 0);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "TAIL CHECK CHILD EXCEPTION: %s\n", e.what());
    ++g_failCount;
    }
  return g_failCount == 0 ? 0 : 1;
  }
#endif

int runParentSuite() {
  try {
    CHECK(!NpcLogicAudit::enabled());
    CHECK(!AnimationTail::checking());
    testFootprintAndSpeedMap();

    const fs::path repoRoot(MODKIT_REPO_ROOT);
    StandaloneApp app("gothic-npc-logical-state-contract", repoRoot, "main");
    runSyntheticAndLiveParitySuite(*app.gothic, false);
    testStateStatusCache(*app.gothic);
    runPairedBenchmarks(*app.gothic, false);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++g_failCount;
    }

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-npc-logical-state-contract: %d failure(s)\n", g_failCount);
    return 1;
    }
  std::printf("gothic-npc-logical-state-contract: ALL PASSED\n");
  return 0;
  }

} // namespace

int main() {
#if !defined(_WIN32)
  // Spawn isolated child processes at the VERY TOP of main() before any
  // CommandLine / Resources / Gothic / GameSession / Workers initialization.
  {
    std::fflush(nullptr);
    const pid_t pid = fork();
    CHECK(pid >= 0);
    if(pid == 0) {
      setenv("JIVAT_NPC_LOGIC_AUDIT", "1", 1);
      unsetenv("JIVAT_ANIM_TAIL_CHECK");
      const int rc = runAuditChild();
      std::fflush(nullptr);
      _exit(rc);
      }
    if(pid > 0) {
      int status = 0;
      CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
      }
  }
  {
    std::fflush(nullptr);
    const pid_t pid = fork();
    CHECK(pid >= 0);
    if(pid == 0) {
      unsetenv("JIVAT_NPC_LOGIC_AUDIT");
      setenv("JIVAT_ANIM_TAIL_CHECK", "1", 1);
      const int rc = runTailCheckChild();
      AnimationTail::reportCheck();
      std::fflush(nullptr);
      _exit(rc);
      }
    if(pid > 0) {
      int status = 0;
      CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
      }
  }
  unsetenv("JIVAT_NPC_LOGIC_AUDIT");
  unsetenv("JIVAT_ANIM_TAIL_CHECK");
#endif

  return runParentSuite();
  }
