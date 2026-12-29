#include "aistatetraits.h"

namespace {

using T = AiStateTraits;
using K = AiStateTraits::Kind;

constexpr T traits(int flags, K kind = K::Other) { return T{uint16_t(flags), kind}; }

constexpr AiStateTraits::Named kStock[] = {
  {"ZS_DEAD",             traits(T::Dead | T::PlayerAllowed)},
  {"ZS_UNCONSCIOUS",      traits(T::Unconscious | T::PlayerAllowed)},
  {"ZS_TALK",             traits(T::Talk)},
  {"ZS_ATTACK",           traits(T::Attack | T::Combat, K::Attack)},
  {"ZS_MM_ATTACK",        traits(T::Attack | T::Combat)},
  {"ZS_FLEE",             traits(T::Combat)},
  {"ZS_FLEETOWP",         traits(T::Combat)},
  {"ZS_WATCHFIGHT",       traits(T::Combat)},
  {"ZS_MAGICFLEE",        traits(T::Combat)},
  {"ZS_MM_FLEE",          traits(T::Combat)},
  {"ZS_MM_THREATENENEMY", traits(T::Combat)},
  {"ZS_MM_EATBODY",       traits(T::Combat)},
  {"ZS_MAGICFREEZE",      traits(T::Frozen | T::PlayerAllowed)},
  {"ZS_WHIRLWIND",        traits(T::Whirling | T::PlayerAllowed)},
  {"ZS_MAGICSLEEP",       traits(T::Asleep | T::PlayerAllowed)},
  {"ZS_PYRO",             traits(T::PlayerAllowed)},
  {"ZS_ASSESSMAGIC",      traits(T::PlayerAllowed)},
  {"ZS_ASSESSSTOPMAGIC",  traits(T::PlayerAllowed)},
  {"ZS_ZAPPED",           traits(T::PlayerAllowed)},
  {"ZS_SHORTZAPPED",      traits(T::PlayerAllowed)},
  {"ZS_SLEEP",            traits(T::Asleep | T::RestingBody, K::Sleep)},
  {"ZS_SLEEP_DEEP",       traits(T::RestingBody, K::Sleep)},
  {"ZS_MM_RTN_SLEEP",     traits(T::Asleep | T::RestingBody, K::MmSleep)},
  {"ZS_MM_RTN_REST",      traits(0, K::MmRest)},
  {"ZS_MM_RTN_ROAM",      traits(0, K::MmRoam)},
  {"ZS_MM_RTN_WUSEL",     traits(0, K::MmWusel)},
  {"ZS_MM_RTN_EATGROUND", traits(0, K::MmEatGround)},
  {"ZS_MM_RTN_ORCSIT",    traits(0, K::MmOrcSit)},
  {"ZS_GOLEMDOWN",        traits(0, K::GolemDown)},
  {"ZS_GUARD_PASSAGE",    traits(0, K::GuardPassage)},
  {"ZS_BANDIT",           traits(0, K::Bandit)},
  {"ZS_SMALLTALK",        traits(0, K::Smalltalk)},
  {"ZS_STAND_WP",         traits(0, K::StandWp)},
  };

} // namespace

std::span<const AiStateTraits::Named> AiStateTraits::stock() noexcept { return kStock; }

AiStateTraits AiStateTraits::named(std::string_view upperName) noexcept {
  for(const auto& row : kStock)
    if(row.name == upperName)
      return row.traits;
  return {};
  }
