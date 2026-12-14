#pragma once

#include "contentregistry.h"
#include "entityid.h"
#include "game/damagetypes.h"
#include "game/guildtraits.h"
#include "game/rpgvocabulary.h"
#include "modnarrative.h"
#include "modv2schemas.h"
#include "world/records/guildrecord.h"
#include "world/records/itemrecord.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Bullet;
class Item;
class Npc;
class World;

namespace modkit {

class ModHost;

// Pure RPG-layer damage, fall, ranged chance, and melee multiplier runtime.
// Supports both "gothic2" (exact G2 arithmetic/truncation/RNG order) and "action_rpg" modes.
class RpgDamageCalculator final {
  public:
    using RngFn           = std::function<uint32_t(uint32_t, const Npc*)>;
    using CombatFormulaFn = std::function<CombatFormulaResult(const CombatFormulaInput&)>;
    using BenchNoteFn     = std::function<void(const char*)>;

    static DamageValue damageValue(const RulesDef& rules,
                                   const GuildTraits& traits,
                                   const RngFn& randFn,
                                   Npc& src,
                                   Npc& other,
                                   const Bullet* bullet,
                                   bool useProvidedDamage,
                                   const Damage& spellDamage,
                                   CollideMask mask,
                                   int critRoll,
                                   int32_t spellId,
                                   const CombatFormulaFn& hookFn,
                                   std::string_view srcSym,
                                   std::string_view dstSym,
                                   bool benchActive = false,
                                   const BenchNoteFn& benchNote = {});

    static DamageValue damageFall(const RulesDef& rules,
                                  const GuildRecord* guildVal,
                                  float gravity,
                                  Npc& npc,
                                  float speed);

    static int32_t vanillaChance(const RulesDef& rules, int32_t hitChance, float distance);

    static float meleeMultiplier(const RulesDef& rules,
                                 float speedCmS,
                                 float typicalCmS,
                                 float bladeFraction,
                                 float surfaceAngleDeg,
                                 size_t targetIndex);

    static Damage rangeDamageValue(const RulesDef& rules, Npc& src);

    static int32_t damageTypeMask(Npc& src);

    static bool checkDamageMask(Npc& src, Npc& other, const Bullet* bullet);
  };

// Pure RPG-layer guild traits, physical guild values, attitude matrix, and guild crime flags.
class RpgGuildTable final {
  public:
    RpgGuildTable();

    void rebuild(const GuildRulesConfig* cfg,
                 const std::vector<GuildAttitudeOverride>* modOverrides = nullptr);

    const GuildTraits&                guildTraits() const noexcept { return traits; }
    const GuildRecord&                guildValues() const noexcept { return *values; }
    std::shared_ptr<const GuildRecord> guildValuesPtr() const noexcept { return values; }
    std::shared_ptr<GuildRecord>       mutableGuildValuesPtr() noexcept { return values; }

    size_t guildCount() const noexcept { return count; }
    size_t tableSize() const noexcept { return tblSize; }
    uint32_t noneGuild() const noexcept { return traits.none; }
    uint32_t publicGuild() const noexcept { return traits.publicGuild; }
    int32_t humanSeparator() const noexcept { return humanSep; }
    int32_t orcSeparator() const noexcept { return orcSep; }
    bool isStandaloneDefaults() const noexcept { return standaloneDefaults; }

    Attitude guildAttitude(const Npc& p0, const Npc& p1, bool nonHostile = false) const;
    Attitude personAttitude(const Npc& p0, const Npc& p1, bool nonHostile = false) const;
    bool     isFriendlyFire(const Npc& src, const Npc& dst, size_t partyMemberAivarIdx = 15) const;

    void     setGuildAttitude(int32_t g1, int32_t att, int32_t g2);
    int32_t  getGuildAttitude(int32_t g1, int32_t g2) const;
    void     exchangeAttitudes(const int32_t* table, size_t tableSide);
    void     applyOverrides(const std::vector<GuildAttitudeOverride>& overrides);
    void     reconcileLoadedAttitudes(const std::vector<int32_t>& savedAtts);

    const std::vector<int32_t>& attitudes() const noexcept { return attitudeMatrix; }
    std::vector<int32_t>&       mutableAttitudes() noexcept { return attitudeMatrix; }

    bool             isToughGuy(uint32_t guild, int32_t aivarTough) const noexcept;
    bool             wantsToCallGuards(uint32_t guild, int32_t selfPartyMember) const noexcept;
    bool             isBotheredByWeapon(uint32_t guild) const noexcept;
    std::string_view jurisdiction(uint32_t guild) const noexcept;
    std::string_view guildSymbol(uint32_t guild) const noexcept;
    std::string_view guildDisplayName(uint32_t guild) const noexcept;
    std::string_view guildFaction(uint32_t guild) const noexcept;
    bool             isGuildWolf(uint32_t guild) const noexcept;
    bool             isBanditGuild(uint32_t guild) const noexcept;

  private:
    void initStandaloneDefaults();

    GuildTraits                  traits{};
    std::shared_ptr<GuildRecord> values;
    std::vector<int32_t>         attitudeMatrix;
    std::vector<bool>            toughGuyFlags;
    std::vector<bool>            callsGuardsFlags;
    std::vector<bool>            botheredByWeaponFlags;
    std::vector<std::string>     jurisdictions;
    std::vector<std::string>     symbols;
    std::vector<std::string>     displayNames;
    std::vector<std::string>     factions;
    size_t                       count              = GuildRecord::count;
    size_t                       tblSize            = 16;
    int32_t                      humanSep           = 8;
    int32_t                      orcSep             = 66;
    int32_t                      defaultAttitudeVal = ATT_HOSTILE;
    bool                         standaloneDefaults = true;
  };

struct LevelUpOutcome final {
  int32_t oldLevel   = 0;
  int32_t newLevel   = 0;
  int32_t newExp     = 0;
  int32_t newExpNext = 0;
  int32_t lpGained   = 0;
  int32_t hpGained   = 0;
  bool    leveledUp  = false;
  };

// Pure RPG-layer progression, XP thresholds, LP costs, and level-up math.
class RpgProgression final {
  public:
    using LevelUpFn = std::function<LevelUpHookResult(const LevelUpHookInput&)>;

    static int32_t xpRequiredForLevel(const RulesDef& rules, int32_t targetLevel);
    static int32_t nextLevelExpThresholdG2(const RulesDef& rules, int32_t currentLevel, int32_t currentExpNext);
    static int32_t attributeLearnCost(const RulesDef& rules, std::string_view attrKey, int32_t trainedValue);
    static int32_t talentLearnCost(const RulesDef& rules, int32_t talent, int32_t skill, int32_t trainedPercent);
    static int32_t combatTalentStepCost(const RulesDef& rules, int32_t trainedPercent, int32_t points);
    static LevelUpOutcome applyLevelUpG2(const RulesDef& rules, Npc& hero, int32_t amount, const LevelUpFn& hookFn);
  };

struct TransferNoticeConfig final {
  uint32_t         gold = 0;
  std::string_view goldGiven;
  std::string_view goldTaken;
  std::string_view itemGiven;
  std::string_view itemTaken;
  std::string_view itemsGiven;
  std::string_view itemsTaken;
  int32_t          goldGivenY = 0;
  int32_t          goldTakenY = 0;
  int32_t          itemGivenY = 0;
  int32_t          itemTakenY = 0;
  };

struct TransferVariables final {
  int32_t     amount = 0;
  int32_t     item   = 0;
  std::string itemName;
  std::string notice;
  };

struct TransferNotice final {
  std::string text;
  int32_t     y = 0;
  };

struct TransferResult final {
  int32_t                       value       = 0;
  bool                          itemChanged = false;
  Item*                         item        = nullptr;
  std::optional<std::string>    itemName;
  std::optional<TransferNotice> notice;
  };

// Pure RPG-layer inventory transfer with zero daedalus dependencies.
class RpgInventoryTransfer final {
  public:
    using MakePreparedRecordFn = std::function<std::shared_ptr<ItemRecord>()>;

    static TransferResult run(Npc* giver,
                              Npc* taker,
                              uint32_t itemId,
                              int32_t amount,
                              std::string_view previousItemName,
                              const TransferNoticeConfig& text,
                              const ItemRecord* preparedRecord = nullptr,
                              uint32_t preparedSymbolIdx = 0,
                              const ContentRegistry* reg = nullptr,
                              const MakePreparedRecordFn& makePrepared = {});
  };

// Pure RPG-layer trade pricing & synchronous `trade.quote` FastFlag-gated evaluation.
class RpgTradeQuote final {
  public:
    static int32_t buyBasePrice(const RulesDef& rules, int32_t itemCost);
    static int32_t sellBasePrice(const RulesDef& rules, int32_t itemCost);
    static int32_t applyQuote(ModHost* mh,
                              World& wrld,
                              EntityId buyer,
                              EntityId seller,
                              ItemUid uid,
                              int32_t basePrice,
                              bool isBuying);
  };

// Pure RPG-layer crime, jurisdiction, disguise, and guard-behavior queries.
class RpgCrimeRules final {
  public:
    static bool    isCrimeExpired(const RulesDef& rules, int32_t crime, int32_t crimeDay, int32_t currentDay,
                                  int32_t maxExpirableCrime = 2);
    static bool    isWitnessExempt(const RulesDef& rules, int32_t guild);
    static int32_t jurisdictionIndex(const RulesDef& rules, int32_t guild, int32_t npcType);
    static bool    isBotheredByWeapon(const RulesDef& rules, const RpgGuildTable& guilds,
                                      Attitude att, uint32_t guild = 0);
    static bool    isToughGuy(const RpgGuildTable& guilds, uint32_t guild, int32_t aivarTough);
    static bool    wantsToCallGuards(const RpgGuildTable& guilds, uint32_t guild, int32_t selfPartyMember);
    static bool    isFakeBanditArmor(const RulesDef& rules, std::string_view upperItemSym);
    static bool    isFakePirateArmor(const RulesDef& rules, std::string_view upperItemSym);
    static bool    isRangerArmor(const RulesDef& rules, std::string_view upperItemSym);
    static bool    matchesGuildArmor(const RulesDef& rules, uint32_t guild, std::string_view upperItemSym);
  };

// Shared standalone TradeDef / TrophyDef evaluation helpers.
class RpgTradeInventory final {
  public:
    static size_t populateTradeInventory(Npc& trader,
                                         const ContentRegistry& reg,
                                         int32_t chapter = 1,
                                         bool inOldWorld = false);
  };

struct TrophyMatchContext final {
  using IntConstantFn    = std::function<std::optional<int32_t>(std::string_view)>;
  using SymbolNpcIdFn    = std::function<std::optional<uint32_t>(std::string_view)>;
  using TalentActiveFn   = std::function<bool(size_t)>;
  using RandomDrawRollFn = std::function<std::optional<int32_t>(size_t)>;

  Npc*             selfActor       = nullptr;
  IntConstantFn    intConstant;
  SymbolNpcIdFn    symbolNpcId;
  TalentActiveFn   hasTalentIndex;
  RandomDrawRollFn randomDrawRoll;
  int32_t          aivarSpeciesIdx = 43; // AIV_MM_Real_ID
  int32_t          aivarGivenIdx   = 53; // AIV_DeathInvGiven
  };

class RpgTrophyRuntime final {
  public:
    using RngFn            = std::function<uint32_t(uint32_t, const Npc*)>;
    using IntConstantFn    = TrophyMatchContext::IntConstantFn;
    using SymbolNpcIdFn    = TrophyMatchContext::SymbolNpcIdFn;
    using TalentActiveFn   = TrophyMatchContext::TalentActiveFn;
    using RandomDrawRollFn = TrophyMatchContext::RandomDrawRollFn;
    using GrantItemFn      = std::function<void(Npc&, uint32_t, uint32_t)>;
    using MatchContext     = TrophyMatchContext;

    static bool   matchesTarget(Npc& victim,
                                std::string_view targetStr,
                                const ContentRegistry& reg,
                                const MatchContext& ctx);
    static bool   matchesTalent(const TrophyDef& def,
                                const MatchContext& ctx);
    static size_t grantTrophy(Npc& victim,
                              const TrophyDef& def,
                              const ContentRegistry& reg,
                              const RngFn& randFn = {},
                              const GrantItemFn& grantFn = {});
    static size_t applyDeathTrophies(Npc& victim,
                                     const ContentRegistry& reg,
                                     const RngFn& randFn = {},
                                     const MatchContext& ctx = {});
  };

} // namespace modkit
