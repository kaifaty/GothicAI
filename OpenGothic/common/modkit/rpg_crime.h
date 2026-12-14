#pragma once

#include "modkit/rpg_effects.h"
#include "modkit/rpg_rules.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

class Npc;

namespace modkit {

// Stateful RPG-layer crime & Petz jurisdiction runtime backed by IScriptSymbolBridge (ModStateStore or GameScript).
// Zero Daedalus VM / GameScript dependency; shared by ModGameRules and GameScript.
class RpgCrimeRuntime final {
  public:
    static constexpr size_t kCrimeTypeAivar       = 1;  // AIV_LastPlayerAR / AIV_PlayerHasCrime
    static constexpr size_t kCrimeDayAivar        = 2;  // AIV_CrimeDay
    static constexpr size_t kAttackReasonAivar    = 9;  // AIV_AttackReason
    static constexpr size_t kPartyMemberAivar     = 15; // AIV_PARTYMEMBER
    static constexpr size_t kAbsolutionLevelAivar = 46; // AIV_LastAbsolutionLevel
    static constexpr size_t kToughGuyAivar        = 57; // AIV_ToughGuy

    static constexpr int32_t kDefaultCrimeNone        = 0;
    static constexpr int32_t kDefaultCrimeSheepkiller = 1;
    static constexpr int32_t kDefaultCrimeAttack      = 2;
    static constexpr int32_t kDefaultCrimeTheft       = 3;
    static constexpr int32_t kDefaultCrimeMurder      = 4;

    struct JurisdictionSpec final {
      std::string_view              id;
      std::string_view              witnessSlot;
      std::string_view              absolutionSymbol;
      std::array<std::string_view, 4> counterSymbols; // murder, theft, attack, sheepkiller
      };

    struct CallGuardsCallbacks final {
      std::function<void(Npc& self, Npc* other, std::string_view svmLine, bool sendFightSound)> shout;
      };

    static constexpr size_t kJurisdictionCount = 5;
    static const std::array<JurisdictionSpec, kJurisdictionCount>& jurisdictions() noexcept;
    static const std::array<std::string_view, 4>&                  crimeKindSymbols() noexcept;

    static int32_t crimeConstant(IScriptSymbolBridge* bridge, std::string_view name, int32_t fallback);

    static int32_t currentAbsolutionLevel(const Npc& witness, const RulesDef& rules, IScriptSymbolBridge* bridge);
    static int32_t playerCrime(const Npc& witness, const RulesDef& rules, int32_t currentDay,
                               IScriptSymbolBridge* bridge);

    static int32_t greatestPetzCrime(const Npc& witness, const RulesDef& rules, IScriptSymbolBridge* bridge);
    static int32_t totalPetzCounter(const Npc& witness, const RulesDef& rules, IScriptSymbolBridge* bridge);

    static void    adjustPetzCrime(const Npc& witness, std::optional<int32_t> newCrime,
                                   const RulesDef& rules, int32_t currentDay, IScriptSymbolBridge* bridge);
    static void    memorizePlayerCrime(Npc& witness, const Npc& offender, int32_t crime,
                                       const RulesDef& rules, int32_t currentDay, IScriptSymbolBridge* bridge);

    static bool    belongsToCity(const Npc& npc, const RulesDef& rules);
    static bool    isToughGuy(const Npc& npc, const RpgGuildTable& guilds);
    static bool    wantsToCallGuards(const Npc& self, const Npc& npc, const RpgGuildTable& guilds);
    static void    callGuards(Npc& self, Npc* other, const RpgGuildTable& guilds,
                              IScriptSymbolBridge* bridge, const CallGuardsCallbacks& cb);

    // Table-driven pickpocket check & progressive XP helpers (G2 C_BEKLAUEN / B_GIVEPICKPOCKETXP parity).
    static bool    canPickpocket(const Npc& victim, const Npc& thief, int32_t reqDex, int32_t gold,
                                 IScriptSymbolBridge* bridge, bool inTalk);
    static int32_t computePickpocketXp(IScriptSymbolBridge* bridge);
    static void    decrementPickpocketVictimCount(IScriptSymbolBridge* bridge);
  };

} // namespace modkit
