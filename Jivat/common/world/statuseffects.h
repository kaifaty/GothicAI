#pragma once

#include "world/simeventbus.h"
#include "world/simscheduler.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Npc;

// Bitmask tags for elemental/gameplay status interactions (immunity, dispel, UI grouping).
namespace StatusTag {
  static constexpr uint32_t None     = 0u;
  static constexpr uint32_t Buff     = 1u << 0;
  static constexpr uint32_t Debuff   = 1u << 1;
  static constexpr uint32_t Fire     = 1u << 2;
  static constexpr uint32_t Frost    = 1u << 3;
  static constexpr uint32_t Poison   = 1u << 4;
  static constexpr uint32_t Bleed    = 1u << 5;
  static constexpr uint32_t Wet      = 1u << 6;
  static constexpr uint32_t Electric = 1u << 7;
  static constexpr uint32_t Stun     = 1u << 8;
  static constexpr uint32_t Slow     = 1u << 9;
  static constexpr uint32_t Haste    = 1u << 10;
  static constexpr uint32_t Shield   = 1u << 11;
  static constexpr uint32_t DoT      = 1u << 12;
  static constexpr uint32_t HoT      = 1u << 13;
  static constexpr uint32_t Magic    = 1u << 14;
  static constexpr uint32_t Alchemy  = 1u << 15;
  }

// Control-state bitmask derived from StatusDef::controlFlag for O(1) runtime checks.
namespace StatusControlFlag {
  static constexpr uint32_t None      = 0u;
  static constexpr uint32_t Freeze    = 1u << 0;
  static constexpr uint32_t Sleep     = 1u << 1;
  static constexpr uint32_t Flee      = 1u << 2;
  static constexpr uint32_t Whirlwind = 1u << 3;
  static constexpr uint32_t Shrink    = 1u << 4;
  static constexpr uint32_t Inflate   = 1u << 5;
  static constexpr uint32_t Root      = 1u << 6;
  static constexpr uint32_t Stun      = 1u << 7;
  static constexpr uint32_t Charm     = 1u << 8;
  static constexpr uint32_t Silence   = 1u << 9;
  }

uint32_t          parseStatusTag(std::string_view name) noexcept;
uint32_t          parseStatusControlFlag(std::string_view name) noexcept;

enum class StatusStackPolicy : uint8_t {
  Refresh          = 0, // Reset expiration timer, keep 1 stack.
  Stack            = 1, // Increment stack count up to maxStacks and refresh duration.
  ReplaceStrongest = 2, // Replace existing instance only if incoming magnitude >= active magnitude.
  Independent      = 3, // Allow multiple independent instances of the same status ID.
  };

StatusStackPolicy parseStatusStackPolicy(std::string_view name) noexcept;

struct StatusModifiers final {
  float   damageOutgoingScale = 1.f;
  float   damageIncomingScale = 1.f;
  float   moveSpeedScale      = 1.f;
  float   staminaRegenScale   = 1.f;
  int32_t armorFlat           = 0;
  int32_t hpTickDelta         = 0; // Per periodic tick (negative = DoT, positive = HoT).
  int32_t manaTickDelta       = 0;
  };

struct StatusDef final {
  std::string       id;
  uint32_t          tags          = StatusTag::None;
  uint32_t          dispelsTags   = StatusTag::None; // Tags automatically removed on target upon apply.
  uint32_t          blockedByTags = StatusTag::None; // If target currently has any of these tags, apply is blocked.
  StatusStackPolicy stackPolicy   = StatusStackPolicy::Refresh;
  uint16_t          maxStacks     = 1;
  uint64_t          durationMs    = 0; // 0 = permanent until removed/dispelled.
  uint64_t          tickIntervalMs = 0; // 0 = no periodic tick.
  float             magnitude     = 1.f;
  StatusModifiers   modifiers{};

  // Optional visual/audio/AI/control extensions (inert when empty/"none").
  std::string           vfx;
  std::string           sfx;
  std::string           aiStateHint;
  std::string           controlFlag    = "none";
  uint32_t              controlFlagBit = 0u;
  std::vector<uint32_t> immuneGuilds;

  std::function<void(Npc*, uint16_t stacks, Npc* source)> onApply;
  std::function<void(Npc*, uint16_t stacks, Npc* source)> onTick;
  std::function<void(Npc*, uint16_t stacks)>              onExpire;
  };

// Sparse, 100% event-driven status effect & modifier system backed by WorldScheduler.
// Zero per-frame polling and zero storage for unaffected NPCs.
class StatusEffectSystem final {
  public:
    enum class ApplyResult : uint8_t {
      Applied = 0,
      Refreshed,
      Stacked,
      Replaced,
      Blocked,
      UnknownDef,
      InvalidTarget,
      };

    using FlagSink   = std::function<void(Npc*, bool hasAny)>;
    using TickSink   = std::function<void(Npc*, int32_t hpDelta, int32_t manaDelta, Npc* source)>;
    using VisualSink = std::function<void(Npc* target, Npc* source, const StatusDef& def, bool apply)>;

    StatusEffectSystem(WorldScheduler& scheduler, SimEventBus& events);

    void setFlagSink(FlagSink sink)     { flagSink   = std::move(sink); }
    void setTickSink(TickSink sink)     { tickSink   = std::move(sink); }
    void setVisualSink(VisualSink sink) { visualSink = std::move(sink); }

    bool             registerDef(StatusDef def);
    void             pruneDefs(const std::unordered_set<std::string>& keepIds);
    const StatusDef* findDef(std::string_view id) const;

    ApplyResult apply(Npc* target, std::string_view id, uint64_t nowSimMs,
                      Npc* source = nullptr, uint64_t durationOverrideMs = 0,
                      float magnitudeOverride = -1.f);
    bool        remove(Npc* target, std::string_view id, uint64_t nowSimMs = 0);
    size_t      dispelByTag(Npc* target, uint32_t tagMask, uint64_t nowSimMs = 0);
    void        forget(Npc* target);
    void        clear();

    bool     hasStatus(const Npc* target, std::string_view id) const;
    bool     hasTag(const Npc* target, uint32_t tagMask) const;
    uint32_t controlFlags(const Npc* target) const noexcept;
    bool     hasControlFlag(const Npc* target, uint32_t mask) const noexcept;
    uint16_t stacks(const Npc* target, std::string_view id) const;
    const StatusModifiers& modifiers(const Npc* target) const noexcept;

    size_t   activeActorCount()    const noexcept { return actors.size(); }
    size_t   activeInstanceCount() const noexcept { return totalInstances; }

    struct SavedInstance final {
      Npc*        target       = nullptr;
      Npc*        source       = nullptr;
      std::string statusId;
      uint16_t    stacks       = 1;
      float       magnitude    = 1.f;
      uint64_t    remainingMs  = 0; // 0 = permanent
      uint64_t    nextTickInMs = 0; // 0 = use def->tickIntervalMs
      };

    struct FastForwardResult final {
      size_t   restored     = 0;
      size_t   expired      = 0;
      uint64_t ticksApplied = 0;
      };

    std::vector<SavedInstance> snapshot(uint64_t nowSimMs) const;
    std::vector<SavedInstance> snapshotFor(const Npc* target, uint64_t nowSimMs) const;
    bool                       restore(const SavedInstance& rec, uint64_t nowSimMs);
    FastForwardResult          fastForwardAndRestore(Npc* target, const std::vector<SavedInstance>& saved,
                                                     uint64_t elapsedMs, uint64_t nowSimMs);

  private:
    struct ActiveInstance final {
      uint64_t               instanceId   = 0;
      const StatusDef*       def          = nullptr;
      Npc*                   source       = nullptr;
      uint16_t               stacks       = 1;
      float                  magnitude    = 1.f;
      uint64_t               expiresAtMs  = 0;
      uint64_t               nextTickAtMs = 0;
      WorldScheduler::Handle expireHandle{};
      WorldScheduler::Handle tickHandle{};
      };

    struct ActorState final {
      std::vector<ActiveInstance> instances;
      StatusModifiers             cached{};
      uint32_t                    combinedTags = 0;
      uint32_t                    controlFlags = 0;
      };

    static void dispatchTick(void* ctx, void* arg0, uint64_t arg1);
    static void dispatchExpire(void* ctx, void* arg0, uint64_t arg1);
    void scheduleInstanceTimers(Npc* target, ActiveInstance& inst, uint64_t nowSimMs,
                                uint64_t durationMs, uint64_t firstTickDelayMs = 0);
    void cancelInstanceTimers(ActiveInstance& inst);
    void handleTick(Npc* target, uint64_t instanceId);
    void handleExpire(Npc* target, uint64_t instanceId);
    void recomputeActor(Npc* target, ActorState& state);
    void eraseActorIfEmpty(Npc* target);
    void emitStatus(Npc* target, Npc* source, const StatusDef& def, uint16_t stacks,
                    SimEventBus::StatusChangeKind kind, uint64_t tick);

    WorldScheduler& scheduler;
    SimEventBus&    events;
    FlagSink        flagSink;
    TickSink        tickSink;
    VisualSink      visualSink;

    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
      size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
      };

    struct TransparentStringEqual final {
      using is_transparent = void;
      bool operator()(std::string_view a, std::string_view b) const noexcept { return a==b; }
      };

    struct DefSlot final {
      StatusDef def;
      bool      retired = false; // removed on reload while active instances still reference def
      };

    // Stable pointer storage for registered defs via node-based unordered_map with transparent lookup.
    std::unordered_map<std::string, DefSlot, TransparentStringHash, TransparentStringEqual> defs;
    std::unordered_map<Npc*, ActorState>       actors;
    uint64_t                                   nextInstanceId = 1;
    size_t                                     totalInstances = 0;
  };
