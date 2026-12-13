#pragma once

#include "contentregistry.h"
#include "rpg_effects.h"

#include <cstdint>
#include <functional>
#include <string_view>

class Npc;

namespace modkit {

struct BeliarPenaltyResult final {
  int32_t nextHp = 0;
  int32_t lostHp = 0;
  };

struct EmptyLootKeys final {
  std::string_view messageKey;
  std::string_view svmKey;
  };

// Shared RPG-layer hero hotkeys (map, instant & animated potions) and feedback helpers
// used by both ModGameRules and GameScript.
class RpgHeroControls final {
  public:
    using PrintFn      = std::function<void(std::string_view)>;
    using SoundFn      = std::function<void(std::string_view)>;
    using BenchNoteFn  = std::function<void(std::string_view)>;
    using ExecuteUseFn = std::function<bool(Npc&, Item&, const ItemArchetype&)>;

    static bool containsCi(std::string_view haystack, std::string_view needle) noexcept;

    static BeliarPenaltyResult computeBeliarPenalty(int32_t currentHp, const RulesDef& rules) noexcept;
    static EmptyLootKeys       selectEmptyLootKeys(int32_t roll, const RulesDef& rules) noexcept;

    // Selects and queues an animated hotkey potion (with weapon holster if needed).
    // Returns true if handled (player is down, already busy, or potion queued);
    // returns false if full or no matching potion is available so the caller can show feedback.
    static bool startAnimatedHotkeyPotion(Npc& player,
                                          bool mana,
                                          const ContentRegistry& registry,
                                          const BenchNoteFn& onSelectedName = {});

    // Immediately applies the best hotkey potion from ContentRegistry::hotkeyItems.
    // Returns true if the registry had hotkey items for this group (consumed or printed feedback),
    // false if the registry has no hotkey items for this group.
    static bool useInstantHotkeyPotion(Npc& player,
                                       bool mana,
                                       const ContentRegistry& registry,
                                       ItemEffectRuntime& itemRuntime,
                                       const RpgEffectEnv& env,
                                       std::string_view emptyMsg,
                                       std::string_view fullMsg,
                                       const PrintFn& emitPrint,
                                       const SoundFn& playSound,
                                       const ExecuteUseFn& executeUse = {});
  };

} // namespace modkit
