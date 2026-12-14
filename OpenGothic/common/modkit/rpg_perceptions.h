#pragma once

#include "game/gamerules.h"
#include "game/rpgvocabulary.h"
#include "modkit/rpg_crime.h"
#include "modkit/rpg_rules.h"

#include <cstdint>
#include <functional>
#include <string_view>

class Npc;
class World;

namespace modkit {

enum class PerceptionPreset : uint8_t {
  Normal = 0,
  Minimal,
  MonsterRtn,
  Sleep,
  Combat,
  WatchFight,
  Clear,
  };

// Native C++ perception preset & reaction runtime for ModGameRules (0 Luau/tick for 1M NPC).
// Provides deterministic ScriptFn IDs for B_ASSESS* / B_MM_ASSESS* callbacks and dispatches
// human & monster perceptions using ContentRegistry rules, RpgGuildTable, and RpgCrimeRuntime.
class RpgPerceptionRuntime final {
  public:
    static constexpr size_t PerceptionFnIdBase = 0x72000000u;

    struct Callbacks final {
      const RulesDef*      rules       = nullptr;
      const RpgGuildTable* guilds      = nullptr;
      IScriptSymbolBridge* bridge      = nullptr;
      int32_t              currentDay  = 0;

      std::function<uint32_t(uint32_t, const Npc*)>               randFn;
      std::function<void(Npc&, Npc*, std::string_view, bool)>     saySvm;
      std::function<void(Npc&, Npc&, int32_t, int32_t)>           startAttack;
      std::function<void(Npc&)>                                   startTalk;
      };

    static ScriptFn         findFunction(std::string_view name) noexcept;
    static bool             isPerceptionFunction(ScriptFn fn) noexcept;
    static std::string_view functionName(ScriptFn fn) noexcept;

    static void clearPerceptions(Npc& npc);
    static void applyPreset(World& world, Npc& npc, PerceptionPreset preset,
                            const RulesDef* rules = nullptr, bool fastPoll = false);
    static void applyPresetByName(World& world, Npc& npc, std::string_view presetName,
                                  const RulesDef* rules = nullptr, bool fastPoll = false);

    // Table-driven monster ecology predicates (G2/RPG defaults, zero VM).
    static bool isMonsterPrey(uint32_t predatorGuild, uint32_t preyGuild) noexcept;
    static bool isMonsterFleeOnly(uint32_t guild) noexcept;

    // Returns true if `intruder` is currently inside a non-public room owned by `witness`'s guild (or an allied guild).
    static bool isRoomIntrusion(World& world, const Npc& witness, Npc& intruder,
                                const RpgGuildTable* guilds);

    // Dispatches a built-in B_ASSESS* / B_MM_ASSESS* / B_STOP* / B_RESTART* callback.
    // Returns true if handled.
    static bool dispatch(World& world, Npc& self, Npc* other, Npc* victim,
                         std::string_view fnName, const Callbacks& cb);
  };

} // namespace modkit
