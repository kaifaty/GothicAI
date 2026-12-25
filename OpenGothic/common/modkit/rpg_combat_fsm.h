#pragma once

#include "game/aistate.h"
#include "game/gamerules.h"
#include "game/rpgvocabulary.h"
#include "modkit/rpg_crime.h"
#include "modkit/rpg_effects.h"
#include "modkit/rpg_perceptions.h"
#include "modkit/rpg_rules.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

class Npc;
class World;

namespace modkit {

// Native C++ table-driven combat, lifecycle, and spell-victim FSM for ModGameRules & GameScript.
// Zero Luau/tick overhead for 1M NPC / 120 FPS; zero Daedalus VM / GameScript dependency.
class RpgCombatFsmRuntime final {
  public:
    static constexpr size_t CombatStateIdBase = 0x73000000u;

    enum class StateKind : uint8_t {
      MagicFlee = 0,
      MagicSleep,
      MagicFreeze,
      Whirlwind,
      GreenTentacle,
      ShortZapped,
      Inflate,
      SuckEnergy,
      Swarm,
      MagicShrink,
      MagicShrunk,
      MagicBurn,
      MagicBurnShort,
      Pyro,
      Zapped,
      Dead,
      Unconscious,
      HealSelf,
      Flee,
      WatchFight,
      Attack,
      ReactToDamage,
      ReactToWeapon,
      ObservePlayer,
      ClearRoom,
      RansackBody,
      GetMeat,
      CommentFakeGuild,
      Talk,
      MmAttack,
      MmThreatenEnemy,
      MmFlee,
      MmHunt,
      MmEatBody,
      Count,
      Invalid = 0xFFu,
      };

    enum class Phase : uint8_t {
      Init = 0,
      Loop = 1,
      End  = 2,
      };

    struct Callbacks final {
      const ContentRegistry* registry   = nullptr;
      const RulesDef*        rules      = nullptr;
      const RpgGuildTable*   guilds     = nullptr;
      IScriptSymbolBridge*   bridge     = nullptr;
      Npc*                   otherActor = nullptr;
      Npc*                   victimActor = nullptr;
      Npc*                   heroActor  = nullptr;

      std::function<uint32_t(uint32_t, const Npc*)>                randFn;
      std::function<int32_t(std::string_view)>                     getRuleInt;
      std::function<void(std::string_view, int32_t)>               setRuleInt;
      std::function<std::optional<size_t>(std::string_view)>       findItemId;
      std::function<void(Npc&, PercType, std::string_view)>        enablePerc;
      std::function<void(Npc&, Npc*, std::string_view, bool)>      saySvm;
      std::function<void(Npc&, std::string_view)>                  applyOverlay;
      std::function<void(Npc&, std::string_view)>                  removeOverlay;
      std::function<void(Npc&, Npc*, int32_t)>                     magicHurt;
      std::function<void(Npc&)>                                    onDamageReaction;
      std::function<void(Npc&)>                                    validateTarget;
      std::function<bool(const Npc*)>                              isDownInScript;
      std::function<bool(const Npc&)>                              isToughGuy;
      std::function<void(Npc&, bool)>                              setPerceptionPreset;
      std::function<void(std::string_view, Npc&, Npc*)>            playEffect;
      std::function<void(Npc&, std::string_view)>                  logActorSlot;
      std::function<void(Npc&)>                                    startTalk;
      std::function<void(Npc&, bool)>                              settleInventory;
      std::function<bool(Npc&, Npc*, bool)>                        settleInventoryWithOther;
      RpgProgression::LevelUpFn                                    levelUpFn;
      };

    struct CallContext final {
      IScriptSymbolBridge* bridge      = nullptr;
      Npc*                 otherActor  = nullptr;
      Npc*                 victimActor = nullptr;
      Npc*                 heroActor   = nullptr;
      };

    // Built-in combat/lifecycle/spell-victim ScriptFn registry (Init/Loop/End triples + restart callbacks).
    static ScriptFn        findFunction(std::string_view name) noexcept;
    static bool            isCombatStateFn(ScriptFn fn) noexcept;
    static bool            decodeFn(ScriptFn fn, StateKind& kind, Phase& phase) noexcept;
    static const AiState*  aiState(ScriptFn fn) noexcept;
    static std::string_view phaseName(ScriptFn fn) noexcept;
    static std::string_view stateName(StateKind kind) noexcept;

    // Unified entry points for ModGameRules::invokeState.
    static bool dispatch(World& world, Npc& npc, ScriptFn fn,
                         int& result, const Callbacks& cb, const CallContext& ctx);
    static bool dispatch(World& world, Npc& npc, Npc* other, Npc* victim,
                         ScriptFn fn, int& result, const Callbacks& cb);
    static bool runTimedSpellRestart(World& world, Npc& npc, StateKind kind,
                                     int& result, const Callbacks& cb, const CallContext& ctx);

    // Individual state-family executors (shared with GameScript for byte-exact parity).
    static void assessSleepTalk(World& world, Npc& npc, const Callbacks& cb);
    static void stopMagicFear(World& world, Npc& npc, const Callbacks& cb);
    static void stopMagicSleep(Npc& npc, const Callbacks& cb);
    static void stopInterruptedSpell(World& world, Npc& npc, bool resumeRoutine, const Callbacks& cb);
    static void stopControlSpell(World& world, Npc& npc, bool continueRoutine, const Callbacks& cb);

    static bool runFearOrSleepSpell(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runFreezeOrWhirlwindSpell(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runControlSpell(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runTimedSpellVictim(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runShrinkState(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runMagicHurtState(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runHealSelf(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runHumanFlee(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runWatchFight(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runHumanLifecycleAndCombat(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);
    static bool runMonsterCombat(World& world, Npc& npc, std::string_view name, int& result, const Callbacks& cb);

  private:
    static CallContext makeContextFromCallbacks(World& world, const Callbacks& cb) noexcept;
    static bool parsePhaseName(std::string_view name, StateKind& kind, Phase& phase) noexcept;

    static void stopMagicFearImpl(World& world, Npc& npc, const Callbacks& cb, const CallContext& ctx);
    static void stopMagicSleepImpl(Npc& npc, const Callbacks& cb, const CallContext& ctx);
    static void stopInterruptedSpellImpl(World& world, Npc& npc, bool resumeRoutine,
                                         const Callbacks& cb, const CallContext& ctx);
    static void stopControlSpellImpl(World& world, Npc& npc, bool continueRoutine,
                                     const Callbacks& cb, const CallContext& ctx);

    static bool runFearOrSleepSpellImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                        int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runFreezeOrWhirlwindSpellImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                              int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runControlSpellImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                    int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runTimedSpellVictimImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                        int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runShrinkStateImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                   int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runMagicHurtStateImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                      int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runHealSelfImpl(World& world, Npc& npc, Phase phase,
                                int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runHumanFleeImpl(World& world, Npc& npc, Phase phase,
                                 int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runWatchFightImpl(World& world, Npc& npc, Phase phase,
                                  int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runHumanLifecycleAndCombatImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                               int& result, const Callbacks& cb, const CallContext& ctx);
    static bool runMonsterCombatImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                     int& result, const Callbacks& cb, const CallContext& ctx);
  };

} // namespace modkit
