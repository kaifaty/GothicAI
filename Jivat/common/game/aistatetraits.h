#pragma once

#include <cstdint>
#include <span>
#include <string_view>

// What an NPC state means to the engine. The rules resolve it once per state id, when their tables are built;
// an NPC keeps the traits of its current state, so nothing compares state names while the world runs.
struct AiStateTraits final {
  enum Flag : uint16_t {
    Dead          = 1u << 0,
    Unconscious   = 1u << 1,
    Talk          = 1u << 2,
    Attack        = 1u << 3, // the fight itself, of a human or a beast
    Combat        = 1u << 4, // a fight or an escape: moves on the native combat path
    Asleep        = 1u << 5, // neither hears nor sees
    RestingBody   = 1u << 6, // lies in bed or on the ground, the body may be suspended
    Frozen        = 1u << 7, // ice spell
    Whirling      = 1u << 8, // whirlwind spell
    PlayerAllowed = 1u << 9, // the only states a script may start on the player
    };

  // Stock states whose own routine the engine knows.
  enum class Kind : uint8_t {
    Other,
    Attack,
    Bandit,
    GolemDown,
    GuardPassage,
    MmEatGround,
    MmOrcSit,
    MmRest,
    MmRoam,
    MmSleep,
    MmWusel,
    Sleep,
    Smalltalk,
    StandWp,
    };

  struct Named;

  uint16_t flags = 0;
  Kind     kind  = Kind::Other;

  constexpr bool has(Flag f) const noexcept { return (flags & f) != 0; }
  constexpr bool operator==(const AiStateTraits&) const noexcept = default;

  // Every state name with a meaning, upper case.
  static std::span<const Named> stock() noexcept;
  // Load time only: a linear search by name.
  static AiStateTraits named(std::string_view upperName) noexcept;
  };

struct AiStateTraits::Named final {
  std::string_view name;
  AiStateTraits    traits;
  };
