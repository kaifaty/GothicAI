#pragma once

#include "game/gamerules.h"
#include "game/rpgvocabulary.h"
#include "modkit/rpg_crime.h"
#include "modkit/rpg_rules.h"

#include <array>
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

    enum class PerceptionFn : uint16_t {
      AssessPlayer = 0,
      AssessEnemy,
      AssessMagic,
      AssessDamage,
      AssessMurder,
      AssessTheft,
      AssessUseMob,
      AssessEnterRoom,
      AssessPortalCollision,
      AssessThreat,
      AssessDrawWeapon,
      AssessFightSound,
      AssessQuietSound,
      AssessWarn,
      AssessTalk,
      AssessSleepTalk,
      MoveMob,
      AssessSurprise,
      AssessDefeat,
      CheerFight,
      StopMagicFlee,
      StopMagicSleep,
      RestartFreeze,
      RestartWhirlwind,
      RestartInflate,
      RestartSuckEnergy,
      RestartSwarm,
      RestartGreenTentacle,
      StopShortZapped,
      AssessFollowPlayer,
      AssessGuidePlayer,
      AssessFollowFightSound,
      AssessGuideFightSound,
      MmAssessEnemy,
      MmAssessBody,
      MmAssessDamage,
      MmAssessOthersDamage,
      MmAssessPlayer,
      MmAssessWarn,
      // Appended after index 38 to preserve serialized ScriptFn IDs across saves.
      AssessMagicSleepTalk,
      StopMagicBurn,
      StopMagicBurnShort,
      StopPyro,
      StopZapped,
      RestartBurn,
      RestartBurnShort,
      GolemRise,
      PalZombieRise,
      MmAssessQuietSoundSleep,
      Count,
      // Aliases handled by string-based dispatch without altering ScriptFn ID table size.
      MmAssessQuietSound,
      MmAssessTalk,
      Invalid = 0xFFFFu,
      };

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

    struct CallContext final {
      IScriptSymbolBridge* bridge     = nullptr;
      int32_t              currentDay = 0;
      };

    using PerceptionFnTable = std::array<ScriptFn, size_t(PerceptionFn::Count)>;

    static ScriptFn         findFunction(std::string_view name) noexcept;
    static PerceptionFn     resolveFunction(std::string_view name) noexcept;
    static PerceptionFn     perceptionFn(ScriptFn fn) noexcept;
    static bool             isPerceptionFunction(ScriptFn fn) noexcept;
    static std::string_view functionName(ScriptFn fn) noexcept;
    static std::string_view functionName(PerceptionFn fn) noexcept;

    static void clearPerceptions(Npc& npc);
    static void enablePerception(World& world, Npc& npc, PercType perc, PerceptionFn pfn,
                                 const PerceptionFnTable* fnTable = nullptr);
    static void enablePerceptionByName(World& world, Npc& npc, PercType perc, std::string_view fnName,
                                       const PerceptionFnTable* fnTable = nullptr);
    static void applyPreset(World& world, Npc& npc, PerceptionPreset preset,
                            const RulesDef* rules = nullptr, bool fastPoll = false,
                            const PerceptionFnTable* fnTable = nullptr);
    static void applyPresetByName(World& world, Npc& npc, std::string_view presetName,
                                  const RulesDef* rules = nullptr, bool fastPoll = false,
                                  const PerceptionFnTable* fnTable = nullptr);

    // Data-driven monster ecology predicates (reads RulesDef::guildEcology when provided).
    static bool isMonsterPrey(uint32_t predatorGuild, uint32_t preyGuild, const RulesDef* rules = nullptr) noexcept;
    static bool isMonsterFleeOnly(uint32_t guild, const RulesDef* rules = nullptr) noexcept;

    // Returns true if `intruder` is currently inside a non-public room owned by `witness`'s guild (or an allied guild).
    static bool isRoomIntrusion(World& world, const Npc& witness, Npc& intruder,
                                const RpgGuildTable* guilds);

    // Dispatches a built-in B_ASSESS* / B_MM_ASSESS* / B_STOP* / B_RESTART* callback.
    // Returns true if handled.
    static bool dispatch(World& world, Npc& self, Npc* other, Npc* victim,
                         PerceptionFn fn, const Callbacks& cb, const CallContext& ctx);
    static bool dispatch(World& world, Npc& self, Npc* other, Npc* victim,
                         ScriptFn fn, const Callbacks& cb, const CallContext& ctx);
    static bool dispatch(World& world, Npc& self, Npc* other, Npc* victim,
                         std::string_view fnName, const Callbacks& cb);
  };

} // namespace modkit
