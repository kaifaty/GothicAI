#include "rpg_crime.h"

#include "game/rpgvocabulary.h"
#include "world/objects/npc.h"

#include <bit>

namespace modkit {
namespace {

// Stock G2 default guild IDs (used only when RpgGuildTable has standalone defaults).
constexpr uint32_t kGilPal = 1, kGilMil = 2, kGilVlk = 3, kGilDjg = 6, kGilSld = 7;
constexpr uint32_t kGilBau = 8, kGilBdt = 9, kGilDmt = 11, kGilPir = 13;

constexpr std::array<std::string_view, 4> kCrimeKinds = {
  "CRIME_MURDER", "CRIME_THEFT", "CRIME_ATTACK", "CRIME_SHEEPKILLER",
  };

constexpr std::array<int32_t, 4> kDefaultCrimeKindValues = {
  RpgCrimeRuntime::kDefaultCrimeMurder,
  RpgCrimeRuntime::kDefaultCrimeTheft,
  RpgCrimeRuntime::kDefaultCrimeAttack,
  RpgCrimeRuntime::kDefaultCrimeSheepkiller,
  };

constexpr std::array<RpgCrimeRuntime::JurisdictionSpec, RpgCrimeRuntime::kJurisdictionCount> kJurisdictions = {{
  {"oldcamp",   "C_NPCBELONGSTOOLDCAMP.SLF",   "ABSOLUTIONLEVEL_OLDCAMP",
   {"PETZCOUNTER_OLDCAMP_MURDER",   "PETZCOUNTER_OLDCAMP_THEFT",   "PETZCOUNTER_OLDCAMP_ATTACK",   "PETZCOUNTER_OLDCAMP_SHEEPKILLER"}},
  {"city",      "C_NPCBELONGSTOCITY.SLF",      "ABSOLUTIONLEVEL_CITY",
   {"PETZCOUNTER_CITY_MURDER",      "PETZCOUNTER_CITY_THEFT",      "PETZCOUNTER_CITY_ATTACK",      "PETZCOUNTER_CITY_SHEEPKILLER"}},
  {"monastery", "C_NPCBELONGSTOMONASTERY.SLF", "ABSOLUTIONLEVEL_MONASTERY",
   {"PETZCOUNTER_MONASTERY_MURDER", "PETZCOUNTER_MONASTERY_THEFT", "PETZCOUNTER_MONASTERY_ATTACK", "PETZCOUNTER_MONASTERY_SHEEPKILLER"}},
  {"farm",      "C_NPCBELONGSTOFARM.SLF",      "ABSOLUTIONLEVEL_FARM",
   {"PETZCOUNTER_FARM_MURDER",      "PETZCOUNTER_FARM_THEFT",      "PETZCOUNTER_FARM_ATTACK",      "PETZCOUNTER_FARM_SHEEPKILLER"}},
  {"bl",        "C_NPCBELONGSTOBL.SLF",        "ABSOLUTIONLEVEL_BL",
   {"PETZCOUNTER_BL_MURDER",        "PETZCOUNTER_BL_THEFT",        "PETZCOUNTER_BL_ATTACK",        {}}},
}};

int32_t jurisdictionOf(const Npc& npc, const RulesDef& rules) {
  const auto& hp = npc.handlePtr();
  if(!hp)
    return -1;
  return RpgCrimeRules::jurisdictionIndex(rules, int32_t(hp->guild), int32_t(hp->type));
  }

} // namespace

const std::array<RpgCrimeRuntime::JurisdictionSpec, RpgCrimeRuntime::kJurisdictionCount>&
RpgCrimeRuntime::jurisdictions() noexcept {
  return kJurisdictions;
  }

const std::array<std::string_view, 4>& RpgCrimeRuntime::crimeKindSymbols() noexcept {
  return kCrimeKinds;
  }

int32_t RpgCrimeRuntime::crimeConstant(IScriptSymbolBridge* bridge, std::string_view name, int32_t fallback) {
  if(bridge != nullptr) {
    if(const auto v = bridge->getInt(name); v.has_value())
      return *v;
    }
  return fallback;
  }

int32_t RpgCrimeRuntime::currentAbsolutionLevel(const Npc& witness, const RulesDef& rules, IScriptSymbolBridge* bridge) {
  const int32_t idx = jurisdictionOf(witness, rules);
  if(idx < 0 || size_t(idx) >= kJurisdictions.size())
    return 0;
  return crimeConstant(bridge, kJurisdictions[size_t(idx)].absolutionSymbol, 0);
  }

int32_t RpgCrimeRuntime::playerCrime(const Npc& witness, const RulesDef& rules, int32_t currentDay,
                                     IScriptSymbolBridge* bridge) {
  const int32_t none   = crimeConstant(bridge, "CRIME_NONE", kDefaultCrimeNone);
  const int32_t attack = crimeConstant(bridge, "CRIME_ATTACK", kDefaultCrimeAttack);
  const auto&   hp     = witness.handlePtr();
  if(!hp)
    return none;
  const auto&   aivar  = hp->aivar;
  const int32_t crime  = aivar[kCrimeTypeAivar];
  const int32_t day    = aivar[kCrimeDayAivar];
  if(RpgCrimeRules::isCrimeExpired(rules, crime, day, currentDay, attack))
    return none;
  const int32_t recordedLevel = aivar[kAbsolutionLevelAivar];
  return recordedLevel < currentAbsolutionLevel(witness, rules, bridge) ? none : crime;
  }

int32_t RpgCrimeRuntime::greatestPetzCrime(const Npc& witness, const RulesDef& rules, IScriptSymbolBridge* bridge) {
  const int32_t none = crimeConstant(bridge, "CRIME_NONE", kDefaultCrimeNone);
  const int32_t idx  = jurisdictionOf(witness, rules);
  if(idx < 0 || size_t(idx) >= kJurisdictions.size())
    return none;
  const auto& spec = kJurisdictions[size_t(idx)];
  for(size_t j = 0; j < spec.counterSymbols.size() && !spec.counterSymbols[j].empty(); ++j) {
    if(crimeConstant(bridge, spec.counterSymbols[j], 0) > 0)
      return crimeConstant(bridge, kCrimeKinds[j], kDefaultCrimeKindValues[j]);
    }
  return none;
  }

int32_t RpgCrimeRuntime::totalPetzCounter(const Npc& witness, const RulesDef& rules, IScriptSymbolBridge* bridge) {
  const int32_t idx = jurisdictionOf(witness, rules);
  if(idx < 0 || size_t(idx) >= kJurisdictions.size())
    return 0;
  const auto& spec = kJurisdictions[size_t(idx)];
  uint32_t total = 0;
  for(size_t j = 0; j < spec.counterSymbols.size() && !spec.counterSymbols[j].empty(); ++j)
    total += uint32_t(crimeConstant(bridge, spec.counterSymbols[j], 0));
  return std::bit_cast<int32_t>(total);
  }

void RpgCrimeRuntime::adjustPetzCrime(const Npc& witness, std::optional<int32_t> newCrime,
                                      const RulesDef& rules, int32_t currentDay, IScriptSymbolBridge* bridge) {
  if(bridge == nullptr)
    return;
  const int32_t idx = jurisdictionOf(witness, rules);
  if(idx < 0 || size_t(idx) >= kJurisdictions.size())
    return;
  const auto&   spec  = kJurisdictions[size_t(idx)];
  const int32_t crime = newCrime.has_value() ? *newCrime : playerCrime(witness, rules, currentDay, bridge);
  for(size_t j = 0; j < kCrimeKinds.size(); ++j) {
    if(spec.counterSymbols[j].empty())
      continue;
    if(crime != crimeConstant(bridge, kCrimeKinds[j], kDefaultCrimeKindValues[j]))
      continue;
    const int32_t cur = crimeConstant(bridge, spec.counterSymbols[j], 0);
    bridge->setInt(spec.counterSymbols[j], cur + (newCrime.has_value() ? 1 : -1));
    }
  }

void RpgCrimeRuntime::memorizePlayerCrime(Npc& witness, const Npc& offender, int32_t crime,
                                          const RulesDef& rules, int32_t currentDay, IScriptSymbolBridge* bridge) {
  const bool useConfiguredExempt = rules.crime.hasWitnessExemptGuilds || !rules.crime.witnessExemptGuilds.empty();
  const bool exempt = useConfiguredExempt
                        ? RpgCrimeRules::isWitnessExempt(rules, int32_t(witness.handle().guild))
                        : (witness.handle().guild == int32_t(kGilDmt));
  if(!offender.isPlayer() || exempt)
    return;

  const int32_t existing = playerCrime(witness, rules, currentDay, bridge);
  if(crime > existing) {
    adjustPetzCrime(witness, std::nullopt, rules, currentDay, bridge);
    adjustPetzCrime(witness, crime, rules, currentDay, bridge);
    }
  if(crime >= existing) {
    auto& aivar = witness.handle().aivar;
    aivar[kCrimeTypeAivar]       = crime;
    aivar[kCrimeDayAivar]        = currentDay;
    aivar[kAbsolutionLevelAivar] = currentAbsolutionLevel(witness, rules, bridge);
    }
  }

bool RpgCrimeRuntime::belongsToCity(const Npc& npc, const RulesDef& rules) {
  constexpr int32_t kCityIdx = 1;
  return jurisdictionOf(npc, rules) == kCityIdx;
  }

bool RpgCrimeRuntime::isToughGuy(const Npc& npc, const RpgGuildTable& guilds) {
  const auto& hp = npc.handlePtr();
  if(!hp)
    return false;
  const uint32_t guild     = uint32_t(hp->guild);
  const int32_t aivarTough = hp->aivar[kToughGuyAivar];
  if(!guilds.isStandaloneDefaults())
    return RpgCrimeRules::isToughGuy(guilds, guild, aivarTough);
  return aivarTough == 1 || guild == kGilPir || guild == kGilBdt || guild == kGilDjg || guild == kGilSld;
  }

bool RpgCrimeRuntime::wantsToCallGuards(const Npc& self, const Npc& npc, const RpgGuildTable& guilds) {
  const auto& selfHp = self.handlePtr();
  const auto& npcHp  = npc.handlePtr();
  if(!selfHp || !npcHp || selfHp->aivar[kPartyMemberAivar] != 0)
    return false;
  if(!guilds.isStandaloneDefaults())
    return RpgCrimeRules::wantsToCallGuards(guilds, uint32_t(npcHp->guild), selfHp->aivar[kPartyMemberAivar]);
  const uint32_t guild = uint32_t(npcHp->guild);
  return guild == kGilBau || guild == kGilSld || guild == kGilVlk || guild == kGilMil || guild == kGilPal;
  }

void RpgCrimeRuntime::callGuards(Npc& self, Npc* other, const RpgGuildTable& guilds,
                                 IScriptSymbolBridge* bridge, const CallGuardsCallbacks& cb) {
  if(!wantsToCallGuards(self, self, guilds) || !cb.shout)
    return;
  const int32_t ar = self.handle().aivar[kAttackReasonAivar];
  auto isReason = [&](std::string_view name, int32_t fallback) {
    return ar == crimeConstant(bridge, name, fallback);
    };
  auto callForHelp = [&] {
    const uint32_t guild = uint32_t(self.handle().guild);
    if(guild == kGilSld || guild == kGilPal || guild == kGilMil)
      cb.shout(self, other, "$ALARM", true);
    else if(!isToughGuy(self, guilds))
      cb.shout(self, other, "$GUARDS", true);
    };

  if(isReason("AR_GUARDCALLEDTOROOM", 3) || isReason("AR_GUARDCALLEDTOTHIEF", 9) ||
     isReason("AR_GUARDSTOPSFIGHT", 12) || isReason("AR_GUARDCALLEDTOKILL", 19)) {
    cb.shout(self, other, "$ALARM", false);
    return;
    }
  if(isReason("AR_HUMANMURDEREDHUMAN", 15) || isReason("AR_GUILDENEMY", 14)) {
    callForHelp();
    return;
    }
  if(isReason("AR_GUARDSTOPSINTRUDER", 17)) {
    cb.shout(self, other, "$ALARM", true);
    return;
    }
  if(isReason("AR_USEMOB", 8) || isReason("AR_THEFT", 7) || isReason("AR_REACTTOWEAPON", 10)) {
    if(!isToughGuy(self, guilds))
      cb.shout(self, other, "$GUARDS", true);
    return;
    }
  if(isReason("AR_CLEARROOM", 2))
    callForHelp();
  }

bool RpgCrimeRuntime::canPickpocket(const Npc& victim, const Npc& thief, int32_t reqDex, int32_t gold,
                                    IScriptSymbolBridge* bridge, bool inTalk) {
  constexpr size_t kPickedPocketAivar = 6; // AIV_PLAYERHASPICKEDMYPOCKET
  const auto& vHp = victim.handlePtr();
  const auto& tHp = thief.handlePtr();
  if(!vHp || !tHp)
    return false;
  const bool    possessed  = crimeConstant(bridge, "NPCOBSESSEDBYDMT", 0) != 0;
  const int32_t diff       = crimeConstant(bridge, "THEFTDIFF", 10);
  const int32_t minimum    = std::bit_cast<int32_t>(uint32_t(reqDex) - uint32_t(diff));
  const int32_t thiefDex   = tHp->attribute[ATR_DEXTERITY];
  const bool    robbed     = vHp->aivar[kPickedPocketAivar] != 0;
  const bool    trained    = thief.talentSkill(TALENT_PICKPOCKET) == 1;
  if(possessed || thiefDex < minimum || robbed || !trained)
    return false;
  if(inTalk && bridge != nullptr) {
    bridge->setInt("THEFTDEXGLOB", reqDex <= 20 ? 10 : reqDex);
    bridge->setInt("THEFTGOLDGLOB", gold);
    }
  return true;
  }

int32_t RpgCrimeRuntime::computePickpocketXp(IScriptSymbolBridge* bridge) {
  const int32_t count = std::bit_cast<int32_t>(uint32_t(crimeConstant(bridge, "VICTIMCOUNT", 0)) + 1u);
  if(bridge != nullptr)
    bridge->setInt("VICTIMCOUNT", count);
  int32_t victimLevel = crimeConstant(bridge, "VICTIMLEVEL", 0);
  if(victimLevel == 0) {
    victimLevel = 2;
    if(bridge != nullptr)
      bridge->setInt("VICTIMLEVEL", victimLevel);
    }
  int32_t thiefLevel = crimeConstant(bridge, "THIEFLEVEL", 0);
  if(count >= victimLevel) {
    thiefLevel = std::bit_cast<int32_t>(uint32_t(thiefLevel) + 1u);
    victimLevel = std::bit_cast<int32_t>(uint32_t(count) + uint32_t(thiefLevel));
    if(bridge != nullptr) {
      bridge->setInt("THIEFLEVEL", thiefLevel);
      bridge->setInt("VICTIMLEVEL", victimLevel);
      }
    }
  const int32_t baseXp = crimeConstant(bridge, "THIEFXP", 50);
  return std::bit_cast<int32_t>(10u * uint32_t(thiefLevel) + uint32_t(baseXp));
  }

void RpgCrimeRuntime::decrementPickpocketVictimCount(IScriptSymbolBridge* bridge) {
  if(bridge == nullptr)
    return;
  const int32_t count = crimeConstant(bridge, "VICTIMCOUNT", 0);
  const int32_t lvl   = crimeConstant(bridge, "THIEFLEVEL", 0);
  if(count > lvl)
    bridge->setInt("VICTIMCOUNT", count - 1);
  }

} // namespace modkit
