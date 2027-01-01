#include "rpg_perceptions.h"

#include "game/herodeed.h"
#include "game/npcactivityhost.h"
#include "modkit/modgamerules.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/rpg_npc_util.h"
#include "modkit/worldadapter.h"
#include "world/aiqueue.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>

namespace modkit {
namespace {

using detail::distBetween;
using detail::eqIgnoreCase;
using detail::hasBodyState;
using detail::toUpperAscii;

constexpr std::array<std::string_view, 49> kPerceptionFunctions = {
  "B_ASSESSPLAYER",
  "B_ASSESSENEMY",
  "B_ASSESSMAGIC",
  "B_ASSESSDAMAGE",
  "B_ASSESSMURDER",
  "B_ASSESSTHEFT",
  "B_ASSESSUSEMOB",
  "B_ASSESSENTERROOM",
  "B_ASSESSPORTALCOLLISION",
  "B_ASSESSTHREAT",
  "B_ASSESSDRAWWEAPON",
  "B_ASSESSFIGHTSOUND",
  "B_ASSESSQUIETSOUND",
  "B_ASSESSWARN",
  "B_ASSESSTALK",
  "B_ASSESSSLEEPTALK",
  "B_MOVEMOB",
  "B_ASSESSSURPRISE",
  "B_ASSESSDEFEAT",
  "B_CHEERFIGHT",
  "B_STOPMAGICFLEE",
  "B_STOPMAGICSLEEP",
  "B_RESTARTFREEZE",
  "B_RESTARTWHIRLWIND",
  "B_RESTARTINFLATE",
  "B_RESTARTSUCKENERGY",
  "B_RESTARTSWARM",
  "B_RESTARTGREENTENTACLE",
  "B_STOPSHORTZAPPED",
  "B_ASSESSFOLLOWPLAYER",
  "B_ASSESSGUIDEPLAYER",
  "B_ASSESSFOLLOWFIGHTSOUND",
  "B_ASSESSGUIDEFIGHTSOUND",
  "B_MM_ASSESSENEMY",
  "B_MM_ASSESSBODY",
  "B_MM_ASSESSDAMAGE",
  "B_MM_ASSESSOTHERSDAMAGE",
  "B_MM_ASSESSPLAYER",
  "B_MM_ASSESSWARN",
  // Appended after index 38 to preserve serialized ScriptFn IDs across saves.
  "B_ASSESSMAGICSLEEPTALK",
  "B_STOPMAGICBURN",
  "B_STOPMAGICBURNSHORT",
  "B_STOPPYRO",
  "B_STOPZAPPED",
  "B_RESTARTBURN",
  "B_RESTARTBURNSHORT",
  "B_GOLEMRISE",
  "B_PAL_ZOMBIE_RISE",
  "B_MM_ASSESSQUIETSOUND_SLEEP",
  };
static_assert(size_t(RpgPerceptionRuntime::PerceptionFn::Count) == kPerceptionFunctions.size());
static_assert(size_t(RpgPerceptionRuntime::PerceptionFn::MmAssessQuietSound) >= kPerceptionFunctions.size());
static_assert(size_t(RpgPerceptionRuntime::PerceptionFn::MmAssessTalk) >= kPerceptionFunctions.size());

constexpr uint64_t hashUpperAscii(std::string_view s) noexcept {
  uint64_t h = 14695981039346656037ull;
  for(const char ch : s) {
    unsigned char c = static_cast<unsigned char>(ch);
    if(c >= 'a' && c <= 'z')
      c = static_cast<unsigned char>(c - ('a' - 'A'));
    h ^= uint64_t(c);
    h *= 1099511628211ull;
    }
  return h;
  }

struct PercLookupSlot final {
  std::string_view                   name{};
  RpgPerceptionRuntime::PerceptionFn fn = RpgPerceptionRuntime::PerceptionFn::Invalid;
  };

constexpr size_t kPercLookupCap = 128; // power of 2; 51 entries -> 39.8% load
constexpr auto kPercLookupTable = []() constexpr {
  std::array<PercLookupSlot, kPercLookupCap> tbl{};
  auto insert = [&](std::string_view nm, RpgPerceptionRuntime::PerceptionFn fn) {
    size_t idx = size_t(hashUpperAscii(nm)) & (kPercLookupCap - 1u);
    while(!tbl[idx].name.empty())
      idx = (idx + 1u) & (kPercLookupCap - 1u);
    tbl[idx] = {nm, fn};
    };
  for(size_t i = 0; i < kPerceptionFunctions.size(); ++i)
    insert(kPerceptionFunctions[i], static_cast<RpgPerceptionRuntime::PerceptionFn>(i));
  insert("B_MM_ASSESSQUIETSOUND", RpgPerceptionRuntime::PerceptionFn::MmAssessQuietSound);
  insert("B_MM_ASSESSTALK",       RpgPerceptionRuntime::PerceptionFn::MmAssessTalk);
  return tbl;
  }();

const RpgPerceptionRuntime::PerceptionFnTable* resolveFnTable(
    World& world, const RpgPerceptionRuntime::PerceptionFnTable* fnTable) {
  if(fnTable != nullptr)
    return fnTable;
  if(const auto* mr = dynamic_cast<const ModGameRules*>(&world.rules()))
    return &mr->perceptionFnTable();
  return nullptr;
  }

int32_t percRangeOr(const RulesDef* rules, std::string_view key, int32_t fallback) {
  if(rules == nullptr || rules->perceptionRanges.empty())
    return fallback;
  if(auto it = rules->perceptionRanges.find(key); it != rules->perceptionRanges.end())
    return it->second;
  bool hasUpper = false;
  for(char c : key) {
    if(c >= 'A' && c <= 'Z') {
      hasUpper = true;
      break;
      }
    }
  if(hasUpper) {
    char buf[64];
    if(key.size() <= sizeof(buf)) {
      for(size_t i = 0; i < key.size(); ++i)
        buf[i] = GothicText::asciiLower(key[i]);
      if(auto it = rules->perceptionRanges.find(std::string_view(buf, key.size()));
         it != rules->perceptionRanges.end())
        return it->second;
      } else {
      const std::string lower = detail::toLowerAscii(key);
      if(auto it = rules->perceptionRanges.find(lower); it != rules->perceptionRanges.end())
        return it->second;
      }
    }
  return fallback;
  }

} // namespace

ScriptFn RpgPerceptionRuntime::findFunction(std::string_view name) noexcept {
  const PerceptionFn fn = resolveFunction(name);
  const size_t idx = size_t(fn);
  if(idx < kPerceptionFunctions.size())
    return ScriptFn(PerceptionFnIdBase + idx);
  return ScriptFn();
  }

RpgPerceptionRuntime::PerceptionFn RpgPerceptionRuntime::resolveFunction(std::string_view name) noexcept {
  if(name.empty())
    return PerceptionFn::Invalid;
  size_t idx = size_t(hashUpperAscii(name)) & (kPercLookupCap - 1u);
  for(;;) {
    const auto& slot = kPercLookupTable[idx];
    if(slot.name.empty())
      return PerceptionFn::Invalid;
    if(slot.name.size() == name.size() && eqIgnoreCase(slot.name, name))
      return slot.fn;
    idx = (idx + 1u) & (kPercLookupCap - 1u);
    }
  }

RpgPerceptionRuntime::PerceptionFn RpgPerceptionRuntime::perceptionFn(ScriptFn fn) noexcept {
  if(!isPerceptionFunction(fn))
    return PerceptionFn::Invalid;
  return static_cast<PerceptionFn>(fn.ptr - PerceptionFnIdBase);
  }

bool RpgPerceptionRuntime::isPerceptionFunction(ScriptFn fn) noexcept {
  return fn.isValid() &&
         fn.ptr >= PerceptionFnIdBase &&
         fn.ptr < PerceptionFnIdBase + kPerceptionFunctions.size();
  }

std::string_view RpgPerceptionRuntime::functionName(ScriptFn fn) noexcept {
  if(!isPerceptionFunction(fn))
    return {};
  return kPerceptionFunctions[fn.ptr - PerceptionFnIdBase];
  }

std::string_view RpgPerceptionRuntime::functionName(PerceptionFn fn) noexcept {
  const size_t idx = size_t(fn);
  if(idx < kPerceptionFunctions.size())
    return kPerceptionFunctions[idx];
  if(fn == PerceptionFn::MmAssessQuietSound)
    return "B_MM_ASSESSQUIETSOUND";
  if(fn == PerceptionFn::MmAssessTalk)
    return "B_MM_ASSESSTALK";
  return {};
  }

void RpgPerceptionRuntime::clearPerceptions(Npc& npc) {
  static constexpr PercType kAll[] = {
    PERC_ASSESSPLAYER, PERC_ASSESSENEMY, PERC_ASSESSBODY, PERC_ASSESSMAGIC, PERC_ASSESSDAMAGE, PERC_ASSESSMURDER,
    PERC_ASSESSTHEFT, PERC_ASSESSUSEMOB, PERC_ASSESSENTERROOM, PERC_ASSESSTHREAT, PERC_DRAWWEAPON,
    PERC_ASSESSFIGHTSOUND, PERC_ASSESSQUIETSOUND, PERC_ASSESSWARN, PERC_ASSESSTALK, PERC_MOVEMOB,
    PERC_ASSESSOTHERSDAMAGE, PERC_ASSESSSTOPMAGIC, PERC_ASSESSSURPRISE, PERC_ASSESSDEFEAT,
    };
  for(const PercType p : kAll)
    npc.setPerceptionDisable(p);
  }

void RpgPerceptionRuntime::enablePerception(World& world, Npc& npc, PercType perc, PerceptionFn pfn,
                                            const PerceptionFnTable* fnTable) {
  const size_t idx = size_t(pfn);
  if(idx >= kPerceptionFunctions.size())
    return;
  if(const auto* tbl = resolveFnTable(world, fnTable)) {
    const ScriptFn fn = (*tbl)[idx];
    if(fn.isValid())
      npc.setPerceptionEnable(perc, fn.ptr);
    return;
    }
  ScriptFn fn = world.rules().findFunction(kPerceptionFunctions[idx]);
  if(!fn.isValid())
    fn = ScriptFn(PerceptionFnIdBase + idx);
  if(fn.isValid())
    npc.setPerceptionEnable(perc, fn.ptr);
  }

void RpgPerceptionRuntime::enablePerceptionByName(World& world, Npc& npc, PercType perc, std::string_view fnName,
                                                  const PerceptionFnTable* fnTable) {
  if(fnName.empty())
    return;
  const PerceptionFn pfn = resolveFunction(fnName);
  if(size_t(pfn) < kPerceptionFunctions.size()) {
    enablePerception(world, npc, perc, pfn, fnTable);
    return;
    }
  ScriptFn fn = world.rules().findFunction(fnName);
  if(fn.isValid())
    npc.setPerceptionEnable(perc, fn.ptr);
  }

void RpgPerceptionRuntime::applyPreset(World& world, Npc& npc, PerceptionPreset preset,
                                       const RulesDef* rules, bool fastPoll,
                                       const PerceptionFnTable* fnTable) {
  if(preset == PerceptionPreset::Clear) {
    clearPerceptions(npc);
    return;
    }

  const auto* resolvedTable = resolveFnTable(world, fnTable);
  const auto enable = [&](PercType perc, PerceptionFn pfn) {
    const size_t idx = size_t(pfn);
    if(idx >= kPerceptionFunctions.size())
      return;
    if(resolvedTable != nullptr) {
      const ScriptFn fn = (*resolvedTable)[idx];
      if(fn.isValid())
        npc.setPerceptionEnable(perc, fn.ptr);
      return;
      }
    ScriptFn fn = world.rules().findFunction(kPerceptionFunctions[idx]);
    if(!fn.isValid())
      fn = ScriptFn(PerceptionFnIdBase + idx);
    if(fn.isValid())
      npc.setPerceptionEnable(perc, fn.ptr);
    };

  const int32_t activeMax = percRangeOr(rules, "active_max", 3000);
  if(preset == PerceptionPreset::MonsterRtn) {
    npc.setPerceptionTime(1000);
    enable(PERC_ASSESSENEMY,        PerceptionFn::MmAssessEnemy);
    enable(PERC_ASSESSBODY,         PerceptionFn::MmAssessBody);
    enable(PERC_ASSESSMAGIC,        PerceptionFn::AssessMagic);
    enable(PERC_ASSESSDAMAGE,       PerceptionFn::MmAssessDamage);
    enable(PERC_ASSESSOTHERSDAMAGE, PerceptionFn::MmAssessOthersDamage);
    enable(PERC_ASSESSMURDER,       PerceptionFn::MmAssessOthersDamage);
    enable(PERC_ASSESSWARN,         PerceptionFn::MmAssessWarn);
    return;
    }

  if(preset == PerceptionPreset::Sleep) {
    enable(PERC_ASSESSQUIETSOUND, PerceptionFn::AssessQuietSound);
    enable(PERC_ASSESSDAMAGE,     PerceptionFn::AssessDamage);
    enable(PERC_ASSESSTALK,       PerceptionFn::AssessSleepTalk);
    return;
    }

  if(preset == PerceptionPreset::Combat) {
    npc.setPerceptionTime(1000);
    enable(PERC_ASSESSDAMAGE, PerceptionFn::AssessDamage);
    enable(PERC_ASSESSMAGIC,  PerceptionFn::AssessMagic);
    enable(PERC_ASSESSMURDER, PerceptionFn::AssessMurder);
    return;
    }

  if(preset == PerceptionPreset::WatchFight) {
    enable(PERC_ASSESSDEFEAT,       PerceptionFn::AssessDefeat);
    enable(PERC_ASSESSOTHERSDAMAGE, PerceptionFn::CheerFight);
    applyPreset(world, npc, PerceptionPreset::Minimal, rules, false, resolvedTable);
    return;
    }

  const bool normal = (preset == PerceptionPreset::Normal);
  npc.setSenses(int32_t(SensesBit::SENSE_SEE | SensesBit::SENSE_HEAR));
  npc.setSensesRange(activeMax);
  if(normal)
    npc.setPerceptionTime(fastPoll ? 300 : 1000);

  static constexpr struct {
    PercType     perc;
    PerceptionFn cb;
    bool         normalOnly;
    } kTable[] = {
    {PERC_ASSESSPLAYER,     PerceptionFn::AssessPlayer,          true},
    {PERC_ASSESSENEMY,      PerceptionFn::AssessEnemy,           true},
    {PERC_ASSESSMAGIC,      PerceptionFn::AssessMagic,           false},
    {PERC_ASSESSDAMAGE,     PerceptionFn::AssessDamage,          false},
    {PERC_ASSESSMURDER,     PerceptionFn::AssessMurder,          false},
    {PERC_ASSESSTHEFT,      PerceptionFn::AssessTheft,           false},
    {PERC_ASSESSUSEMOB,     PerceptionFn::AssessUseMob,          false},
    {PERC_ASSESSENTERROOM,  PerceptionFn::AssessPortalCollision, false},
    {PERC_ASSESSTHREAT,     PerceptionFn::AssessThreat,          true},
    {PERC_DRAWWEAPON,       PerceptionFn::AssessDrawWeapon,      true},
    {PERC_ASSESSFIGHTSOUND, PerceptionFn::AssessFightSound,      true},
    {PERC_ASSESSQUIETSOUND, PerceptionFn::AssessQuietSound,      true},
    {PERC_ASSESSWARN,       PerceptionFn::AssessWarn,            true},
    {PERC_ASSESSTALK,       PerceptionFn::AssessTalk,            true},
    {PERC_MOVEMOB,          PerceptionFn::MoveMob,               true},
    };
  for(const auto& row : kTable) {
    if(normal || !row.normalOnly)
      enable(row.perc, row.cb);
    }
  }

void RpgPerceptionRuntime::applyPresetByName(World& world, Npc& npc, std::string_view presetName,
                                             const RulesDef* rules, bool fastPoll,
                                             const PerceptionFnTable* fnTable) {
  if(eqIgnoreCase(presetName, "PERCEPTION_SET_MONSTER_RTN") || eqIgnoreCase(presetName, "MONSTER_RTN"))
    applyPreset(world, npc, PerceptionPreset::MonsterRtn, rules, fastPoll, fnTable);
  else if(eqIgnoreCase(presetName, "PERCEPTION_SET_MINIMAL") || eqIgnoreCase(presetName, "MINIMAL"))
    applyPreset(world, npc, PerceptionPreset::Minimal, rules, fastPoll, fnTable);
  else if(eqIgnoreCase(presetName, "PERCEPTION_SET_SLEEP") || eqIgnoreCase(presetName, "SLEEP"))
    applyPreset(world, npc, PerceptionPreset::Sleep, rules, fastPoll, fnTable);
  else if(eqIgnoreCase(presetName, "PERCEPTION_SET_COMBAT") || eqIgnoreCase(presetName, "COMBAT"))
    applyPreset(world, npc, PerceptionPreset::Combat, rules, fastPoll, fnTable);
  else if(eqIgnoreCase(presetName, "PERCEPTION_SET_WATCHFIGHT") || eqIgnoreCase(presetName, "WATCHFIGHT"))
    applyPreset(world, npc, PerceptionPreset::WatchFight, rules, fastPoll, fnTable);
  else if(eqIgnoreCase(presetName, "CLEAR") || eqIgnoreCase(presetName, "NONE"))
    applyPreset(world, npc, PerceptionPreset::Clear, rules, fastPoll, fnTable);
  else
    applyPreset(world, npc, PerceptionPreset::Normal, rules, fastPoll, fnTable);
  }

bool RpgPerceptionRuntime::isMonsterPrey(uint32_t predatorGuild, uint32_t preyGuild, const RulesDef* rules) noexcept {
  if(rules != nullptr && rules->guildEcology.hasConfig) {
    const auto& ge = rules->guildEcology;
    const bool isPred = std::find(ge.predatorGuilds.begin(), ge.predatorGuilds.end(), int32_t(predatorGuild)) != ge.predatorGuilds.end();
    if(!isPred)
      return false;
    return std::find(ge.preyGuilds.begin(), ge.preyGuilds.end(), int32_t(preyGuild)) != ge.preyGuilds.end();
    }
  // Fallback defaults when running without RulesDef::guildEcology.
  constexpr uint32_t kGilMeatbug = 17, kGilSheep = 18, kGilScavenger = 22, kGilWaran = 26;
  constexpr uint32_t kGilWolf = 27, kGilLurker = 30, kGilSnapper = 35, kGilShadowbeast = 36, kGilMolerat = 48;
  if(predatorGuild == kGilWolf || predatorGuild == kGilSnapper || predatorGuild == kGilShadowbeast ||
     predatorGuild == kGilWaran || predatorGuild == kGilLurker) {
    return preyGuild == kGilSheep || preyGuild == kGilScavenger || preyGuild == kGilMeatbug || preyGuild == kGilMolerat;
    }
  return false;
  }

bool RpgPerceptionRuntime::isMonsterFleeOnly(uint32_t guild, const RulesDef* rules) noexcept {
  if(rules != nullptr && rules->guildEcology.hasConfig) {
    const auto& fl = rules->guildEcology.fleeOnlyGuilds;
    return std::find(fl.begin(), fl.end(), int32_t(guild)) != fl.end();
    }
  constexpr uint32_t kGilMeatbug = 17, kGilSheep = 18;
  return guild == kGilSheep || guild == kGilMeatbug;
  }

bool RpgPerceptionRuntime::isRoomIntrusion(World& world, const Npc& witness, Npc& intruder,
                                           const RpgGuildTable* guilds) {
  const int32_t roomGuild   = world.guildOfRoom(intruder.portalName(),intruder.position());
  const int32_t noneGuild   = int32_t(world.guildTraits().none);
  const int32_t publicGuild = int32_t(world.guildTraits().publicGuild);
  if(roomGuild <= noneGuild || roomGuild == publicGuild)
    return false;
  const int32_t selfGuild = int32_t(witness.guild());
  const bool allied = (guilds != nullptr) &&
                      (guilds->getGuildAttitude(selfGuild, roomGuild) == ATT_FRIENDLY);
  return allied || selfGuild == roomGuild;
  }

bool RpgPerceptionRuntime::dispatch(World& world, Npc& self, Npc* other, Npc* victim,
                                    std::string_view fnName, const Callbacks& cb) {
  const CallContext ctx{cb.bridge, cb.currentDay};
  const PerceptionFn fn = resolveFunction(fnName);
  if(fn == PerceptionFn::Invalid) {
    if(auto* mh = world.modHost(); mh != nullptr && mh->hasPerceptionAssessHook()) {
      RealWorldAdapter adapter(world);
      adapter.setSymbolBridge(ctx.bridge);
      PerceptionAssessHookInput in;
      in.npc            = self.entityId();
      in.npcSymbol      = std::string(world.npcSymbolName(&self));
      in.other          = other != nullptr ? other->entityId() : EntityId{};
      in.otherSymbol    = other != nullptr ? std::string(world.npcSymbolName(other)) : std::string{};
      in.victim         = victim != nullptr ? victim->entityId() : EntityId{};
      in.perceptionName = toUpperAscii(fnName);
      const auto hr = mh->evaluatePerceptionAssess(adapter, in);
      if(hr.handled || hr.cancel)
        return true;
      }
    return false;
    }
  return dispatch(world, self, other, victim, fn, cb, ctx);
  }

bool RpgPerceptionRuntime::dispatch(World& world, Npc& self, Npc* other, Npc* victim,
                                    ScriptFn fn, const Callbacks& cb, const CallContext& ctx) {
  const PerceptionFn pfn = perceptionFn(fn);
  if(pfn == PerceptionFn::Invalid)
    return false;
  return dispatch(world, self, other, victim, pfn, cb, ctx);
  }

bool RpgPerceptionRuntime::dispatch(World& world, Npc& self, Npc* other, Npc* victim,
                                    PerceptionFn fn, const Callbacks& cb, const CallContext& ctx) {
  if(fn == PerceptionFn::Invalid || fn == PerceptionFn::Count)
    return false;
  if(auto* mh = world.modHost(); mh != nullptr && mh->hasPerceptionAssessHook()) {
    RealWorldAdapter adapter(world);
    adapter.setSymbolBridge(ctx.bridge);
    PerceptionAssessHookInput in;
    in.npc            = self.entityId();
    in.npcSymbol      = std::string(world.npcSymbolName(&self));
    in.other          = other != nullptr ? other->entityId() : EntityId{};
    in.otherSymbol    = other != nullptr ? std::string(world.npcSymbolName(other)) : std::string{};
    in.victim         = victim != nullptr ? victim->entityId() : EntityId{};
    in.perceptionName = std::string(functionName(fn));
    const auto hr = mh->evaluatePerceptionAssess(adapter, in);
    if(hr.handled || hr.cancel)
      return true;
    }
  const bool isHuman   = world.guildTraits().has(self.guild(), GuildTraits::Human);

  const auto& aivarSlots = (cb.rules != nullptr) ? cb.rules->aivarSlots : world.contentRegistry().rules().aivarSlots;
  const size_t sAttackReason = AivarSlotsDef::clampSlot(aivarSlots.attackReason, 9);
  const size_t sWaitBefore   = AivarSlotsDef::clampSlot(aivarSlots.waitBeforeAttack, 23);
  const size_t sPartyMember  = AivarSlotsDef::clampSlot(aivarSlots.partyMember, 15);

  auto triggerAttack = [&](Npc& target, int32_t reason, int32_t waitSec) {
    if(cb.startAttack) {
      cb.startAttack(self, target, reason, waitSec);
      return;
      }
    self.mutableHandle().aivar[sAttackReason] = reason;  // AIV_AttackReason
    self.mutableHandle().aivar[sWaitBefore]   = waitSec; // AIV_WaitBeforeAttack
    self.setTarget(&target);
    const ScriptFn atk = world.rules().findFunction(isHuman ? "ZS_ATTACK" : "ZS_MM_ATTACK");
    if(atk.isValid())
      self.aiPush(AiQueue::aiStartState(atk, 0, &target, nullptr, ""));
    };

  auto say = [&](Npc* listener, std::string_view line, bool overlay = false) {
    if(cb.saySvm)
      cb.saySvm(self, listener, line, overlay);
    };

  switch(fn) {
    case PerceptionFn::StopMagicFlee:
      self.setPerceptionDisable(PERC_ASSESSDAMAGE);
      if(other != nullptr)
        self.setTarget(other);
      if(const ScriptFn flee = world.rules().findFunction("ZS_FLEE"); flee.isValid())
        self.aiPush(AiQueue::aiStartState(flee, 0, other, nullptr, ""));
      return true;

    case PerceptionFn::StopMagicSleep:
      self.setPerceptionDisable(PERC_ASSESSDAMAGE);
      say(other, "$WHATWASSTHAT", true);
      self.aiPush(AiQueue::aiPlayAnim("T_VICTIM_SLE_2_STAND"));
      return true;

    case PerceptionFn::RestartFreeze: {
      const int32_t hit = self.lastHitSpellId();
      const int32_t iceCube = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_ICECUBE", 33);
      const int32_t iceWave = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_ICEWAVE", 39);
      if(hit == iceCube || hit == iceWave)
        self.setStateTime(0);
      return true;
      }

    case PerceptionFn::RestartWhirlwind: {
      const int32_t whirl = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_WHIRLWIND", 71);
      if(self.lastHitSpellId() == whirl)
        self.setStateTime(0);
      return true;
      }

    case PerceptionFn::RestartGreenTentacle: {
      const int32_t tentacle = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_GREENTENTACLE", 82);
      if(self.lastHitSpellId() == tentacle)
        self.setStateTime(0);
      return true;
      }

    case PerceptionFn::StopShortZapped:
    case PerceptionFn::StopMagicBurn:
    case PerceptionFn::StopMagicBurnShort:
    case PerceptionFn::StopPyro:
    case PerceptionFn::StopZapped:
      enablePerception(world, self, PERC_ASSESSMAGIC, PerceptionFn::AssessMagic);
      self.clearAiQueue();
      self.aiPush(AiQueue::aiStandup());
      if(isHuman) {
        if(other != nullptr && other != &self && !other->isDown())
          triggerAttack(*other, 11 /* AR_ReactToDamage */, 0);
        } else {
        self.setTempAttitude(ATT_HOSTILE);
        }
      self.aiPush(AiQueue::aiContinueRoutine());
      return true;

    case PerceptionFn::RestartBurn:
    case PerceptionFn::RestartBurnShort: {
      const int32_t hit        = self.lastHitSpellId();
      const bool    shortBurn  = (fn == PerceptionFn::RestartBurnShort);
      const int32_t chargeFire = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_CHARGEFIREBALL", 30);
      const int32_t fireStorm  = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_FIRESTORM", 38);
      const int32_t fireBolt   = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_FIREBOLT", 19);
      const int32_t instantFb  = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_INSTANTFIREBALL", 23);
      const int32_t fireRain   = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_FIRERAIN", 42);
      const bool sameEffect = (hit == chargeFire) ||
                              (shortBurn ? (hit == fireStorm) : (hit == fireBolt || hit == instantFb || hit == fireRain));
      if(sameEffect) {
        self.setStateTime(0);
        } else {
        const int32_t iceCube = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_ICECUBE", 33);
        const int32_t iceWave = RpgCrimeRuntime::crimeConstant(ctx.bridge, "SPL_ICEWAVE", 39);
        if(hit == iceCube || hit == iceWave) {
          self.clearAiQueue();
          clearPerceptions(self);
          if(const ScriptFn freeze = world.rules().findFunction("ZS_MAGICFREEZE"); freeze.isValid())
            self.aiPush(AiQueue::aiStartState(freeze, 0, other, nullptr, ""));
          }
        }
      return true;
      }

    case PerceptionFn::AssessSleepTalk:
      if(hasBodyState(self, BS_LIE))
        self.aiPush(AiQueue::aiUseMob("BEDHIGH", -1));
      if(const ScriptFn obs = world.rules().findFunction("ZS_OBSERVEPLAYER"); obs.isValid())
        self.aiPush(AiQueue::aiStartState(obs, 0, other, nullptr, ""));
      return true;

    case PerceptionFn::AssessMagicSleepTalk:
      say(other, "$YOUDISTURBEDMYSLUMBER", false);
      if(const ScriptFn obs = world.rules().findFunction("ZS_OBSERVEPLAYER"); obs.isValid())
        self.aiPush(AiQueue::aiStartState(obs, 1, other, nullptr, ""));
      return true;

    case PerceptionFn::AssessTalk:
      if(self.isDown() || self.handle().aivar[6] > 0) // AIV_RefuseTalk
        return true;
      if(cb.startTalk) {
        cb.startTalk(self);
        return true;
        }
      if(const ScriptFn talk = world.rules().findFunction("ZS_TALK"); talk.isValid())
        self.aiPush(AiQueue::aiStartState(talk, 0, other, nullptr, ""));
      return true;

    case PerceptionFn::GolemRise: {
      if(other == nullptr || !other->isPlayer() || self.isDown())
        return true;
      const size_t questItem = world.rules().findSymbolIndex("ITSE_GOLEMCHEST_MIS");
      const size_t remains   = (questItem != size_t(-1)) ? world.hasItems("NW_GOLEMCHEST", questItem) : 0;
      if(remains != 0 || distBetween(self, *other) > 700.f)
        return true;
      self.aiPush(AiQueue::aiPlayAnim("T_RISE"));
      auto& body = self.mutableHandle();
      body.no_focus = 0;
      if(ctx.bridge != nullptr) {
        if(auto label = ctx.bridge->getText("AWAKENED_STONE_GOLEM_NAME"); label && !label->empty())
          body.name[0] = *label;
        }
      body.flags = NpcFlag::NONE;
      if(const ScriptFn atk = world.rules().findFunction("ZS_MM_ATTACK"); atk.isValid())
        self.aiPush(AiQueue::aiStartState(atk, 0, other, nullptr, ""));
      body.bodystate_interruptable_override = 0;
      if(const ScriptFn sched = world.rules().findFunction("ZS_MM_ALLSCHEDULER"); sched.isValid())
        body.start_aistate = int32_t(sched.ptr);
      body.aivar[32] = -1; // AIV_MM_RESTSTART = ONLYROUTINE
      return true;
      }

    case PerceptionFn::PalZombieRise: {
      if(other == nullptr || !other->isPlayer() || self.isDown())
        return true;
      if(distBetween(self, *other) > 1400.f)
        return true;
      self.aiPush(AiQueue::aiPlayAnim("T_RISE"));
      if(const ScriptFn atk = world.rules().findFunction("ZS_MM_ATTACK"); atk.isValid())
        self.aiPush(AiQueue::aiStartState(atk, 0, other, nullptr, ""));
      auto& body = self.mutableHandle();
      body.bodystate_interruptable_override = 0;
      if(const ScriptFn sched = world.rules().findFunction("ZS_MM_ALLSCHEDULER"); sched.isValid())
        body.start_aistate = int32_t(sched.ptr);
      body.aivar[32] = -1; // AIV_MM_RESTSTART = ONLYROUTINE
      return true;
      }

    case PerceptionFn::MmAssessQuietSoundSleep:
      if(other == nullptr || self.isDown() || other->isDown())
        return true;
      if(distBetween(self, *other) <= 800.f) {
        if(const ScriptFn sched = world.rules().findFunction("ZS_MM_ALLSCHEDULER"); sched.isValid())
          self.aiPush(AiQueue::aiStartState(sched, 1, nullptr, nullptr, ""));
        }
      return true;

    case PerceptionFn::AssessDamage:
    case PerceptionFn::MmAssessDamage:
      if(other == nullptr || other == &self || self.isDown())
        return true;
      if(isMonsterFleeOnly(self.guild(), cb.rules)) {
        self.setTarget(other);
        if(const ScriptFn flee = world.rules().findFunction("ZS_MM_FLEE"); flee.isValid())
          self.aiPush(AiQueue::aiStartState(flee, 0, other, nullptr, ""));
        return true;
        }
      if(isHuman && cb.rules != nullptr && other->isPlayer()) {
        const int32_t crimeAttack = RpgCrimeRuntime::crimeConstant(ctx.bridge, "CRIME_ATTACK", RpgCrimeRuntime::kDefaultCrimeAttack);
        RpgCrimeRuntime::memorizePlayerCrime(self, *other, crimeAttack, *cb.rules, ctx.currentDay, ctx.bridge);
        }
      if(self.currentState() == world.rules().findFunction(isHuman ? "ZS_ATTACK" : "ZS_MM_ATTACK")) {
        self.setTarget(other);
        return true;
        }
      triggerAttack(*other, 11 /* AR_ReactToDamage */, 0);
      return true;

    case PerceptionFn::AssessEnemy:
    case PerceptionFn::MmAssessEnemy: {
      if(other == nullptr || other == &self || self.isDown() || other->isDown())
        return true;
      if(isMonsterFleeOnly(self.guild(), cb.rules)) {
        if(distBetween(self, *other) <= 800.f) {
          self.setTarget(other);
          if(const ScriptFn flee = world.rules().findFunction("ZS_MM_FLEE"); flee.isValid())
            self.aiPush(AiQueue::aiStartState(flee, 0, other, nullptr, ""));
          }
        return true;
        }
      const Attitude att = world.rules().personAttitude(self, *other);
      if(att == ATT_HOSTILE || (!isHuman && isMonsterPrey(self.guild(), other->guild(), cb.rules))) {
        const float maxRange = float(percRangeOr(cb.rules, "assessenemy", 1500));
        const float d = distBetween(self, *other);
        if(d <= maxRange) {
          if(!isHuman && self.handle().aivar[sPartyMember] == 0 &&
             self.handle().aivar[26 /* AIV_MM_ThreatenBeforeAttack */] != 0 &&
             !isMonsterPrey(self.guild(), other->guild(), cb.rules)) {
            if(const ScriptFn threat = world.rules().findFunction("ZS_MM_THREATENENEMY"); threat.isValid()) {
              self.clearAiQueue();
              clearPerceptions(self);
              self.aiPush(AiQueue::aiStartState(threat, 0, other, nullptr, ""));
              return true;
              }
            }
          triggerAttack(*other, isHuman ? 14 /* AR_GuildEnemy */ : 4 /* AR_MonsterVsHuman */, 0);
          }
        }
      return true;
      }

    case PerceptionFn::AssessMurder:
    case PerceptionFn::MmAssessOthersDamage: {
      if(other == nullptr || other == &self || self.isDown())
        return true;
      if(isHuman) {
        if(victim == nullptr)
          return true;
        const auto animal = HeroDeed::classifyAnimal(*victim);
        if(animal == HeroDeed::AnimalVictim::Exempt)
          return true;
        const bool protectedAnimal = animal == HeroDeed::AnimalVictim::Protected;
        const auto& protection = world.contentRegistry().rules().crime.protectedAnimals;
        const bool victimIsHuman = world.guildTraits().has(victim->guild(), GuildTraits::Human);
        if(!protectedAnimal && !victimIsHuman)
          return true;
        if(!protectedAnimal && victimIsHuman && world.rules().personAttitude(self, *victim) == ATT_HOSTILE)
          return true;
        if(cb.rules != nullptr && other->isPlayer()) {
          const int32_t crimeKind = protectedAnimal
                                      ? protection.crime
                                      : RpgCrimeRuntime::crimeConstant(ctx.bridge, "CRIME_MURDER", RpgCrimeRuntime::kDefaultCrimeMurder);
          RpgCrimeRuntime::memorizePlayerCrime(self, *other, crimeKind, *cb.rules, ctx.currentDay, ctx.bridge);
          }
        const Attitude att = world.rules().personAttitude(self, *other);
        if(att != ATT_FRIENDLY)
          triggerAttack(*other, protectedAnimal ? protection.attackReason : 15 /* AR_HumanMurderedHuman */, 0);
        } else if(victim != nullptr && victim->guild() == self.guild()) {
        triggerAttack(*other, 4, 0);
        }
      return true;
      }

    case PerceptionFn::AssessTheft:
      if(other == nullptr || !other->isPlayer() || self.isDown())
        return true;
      if(cb.rules != nullptr) {
        const int32_t crimeTheft = RpgCrimeRuntime::crimeConstant(ctx.bridge, "CRIME_THEFT", RpgCrimeRuntime::kDefaultCrimeTheft);
        RpgCrimeRuntime::memorizePlayerCrime(self, *other, crimeTheft, *cb.rules, ctx.currentDay, ctx.bridge);
        }
      triggerAttack(*other, 7 /* AR_Theft */, 0);
      return true;

    case PerceptionFn::AssessUseMob: {
      if(other == nullptr || !other->isPlayer() || self.isDown() || !isHuman)
        return true;
      const Interactive* mob = other->interactive();
      if(mob == nullptr || !mob->isContainer())
        return true;
      auto stripNamespace = [](std::string_view s) {
        if(const size_t colon = s.rfind(':'); colon != std::string_view::npos)
          s.remove_prefix(colon + 1);
        return s;
        };
      const std::string_view ownerName  = mob->ownerName();
      const std::string_view ownerGuild = mob->ownerGuildName();
      bool isPossession = false;
      if(!ownerName.empty()) {
        const std::string_view selfSym = stripNamespace(world.rules().symbolName(self.instanceSymbol()));
        if(!selfSym.empty() && eqIgnoreCase(selfSym, stripNamespace(ownerName)))
          isPossession = true;
        }
      if(!isPossession && !ownerGuild.empty() && cb.guilds != nullptr) {
        const std::string_view selfGuildSym = cb.guilds->guildSymbol(self.guild());
        if(!selfGuildSym.empty() && eqIgnoreCase(selfGuildSym, ownerGuild))
          isPossession = true;
        }
      if(!isPossession || world.rules().personAttitude(self, *other) == ATT_FRIENDLY)
        return true;
      if(cb.rules != nullptr) {
        const int32_t crimeTheft = RpgCrimeRuntime::crimeConstant(ctx.bridge, "CRIME_THEFT", RpgCrimeRuntime::kDefaultCrimeTheft);
        RpgCrimeRuntime::memorizePlayerCrime(self, *other, crimeTheft, *cb.rules, ctx.currentDay, ctx.bridge);
        }
      triggerAttack(*other, 8 /* AR_UseMob */, 0);
      return true;
      }

    case PerceptionFn::AssessDrawWeapon:
    case PerceptionFn::AssessThreat: {
      if(other == nullptr || !other->isPlayer() || self.isDown() || !isHuman)
        return true;
      const Attitude att = world.rules().personAttitude(self, *other);
      const bool bothered = (cb.rules != nullptr && cb.guilds != nullptr)
                              ? RpgCrimeRules::isBotheredByWeapon(*cb.rules, *cb.guilds, att, self.guild())
                              : (att != ATT_FRIENDLY);
      if(bothered && distBetween(self, *other) <= float(percRangeOr(cb.rules, "drawweapon", 600))) {
        if(const ScriptFn react = world.rules().findFunction("ZS_REACTTOWEAPON"); react.isValid())
          self.aiPush(AiQueue::aiStartState(react, 0, other, nullptr, ""));
        }
      return true;
      }

    case PerceptionFn::AssessWarn:
    case PerceptionFn::MmAssessWarn: {
      if(other == nullptr || self.isDown())
        return true;
      Npc* target = victim != nullptr ? victim : other->target();
      if(target != nullptr && target != &self && !target->isDown() &&
         world.rules().personAttitude(self, *other) == ATT_FRIENDLY) {
        triggerAttack(*target, 14, 0);
        }
      return true;
      }

    case PerceptionFn::AssessFightSound:
    case PerceptionFn::AssessFollowFightSound:
    case PerceptionFn::AssessGuideFightSound:
      if(other == nullptr || victim == nullptr || self.isDown() || !isHuman)
        return true;
      if(self.handle().aivar[sPartyMember] == 1 && (other->isPlayer() || victim->isPlayer())) { // party member defends hero
        Npc* foe = other->isPlayer() ? victim : other;
        if(foe != nullptr && !foe->isDown())
          triggerAttack(*foe, 14, 0);
        return true;
        }
      if(distBetween(self, *other) <= float(percRangeOr(cb.rules, "assessfightsound", 1500))) {
        if(const ScriptFn watch = world.rules().findFunction("ZS_WATCHFIGHT"); watch.isValid())
          self.aiPush(AiQueue::aiStartState(watch, 0, other, victim, ""));
        }
      return true;

    case PerceptionFn::AssessPlayer:
    case PerceptionFn::MmAssessPlayer:
    case PerceptionFn::AssessFollowPlayer:
    case PerceptionFn::AssessGuidePlayer:
      if(other == nullptr || self.isDown())
        return true;
      if(world.rules().personAttitude(self, *other) == ATT_HOSTILE &&
         distBetween(self, *other) <= float(percRangeOr(cb.rules, "assessenemy", 1000))) {
        triggerAttack(*other, isHuman ? 14 : 4, 0);
        }
      return true;

    case PerceptionFn::AssessEnterRoom:
    case PerceptionFn::AssessPortalCollision: {
      if(other == nullptr || !other->isPlayer() || self.isDown() || !isHuman)
        return true;
      if(!isRoomIntrusion(world, self, *other, cb.guilds))
        return true;
      const Attitude att = world.rules().personAttitude(self, *other);
      if(att != ATT_FRIENDLY && distBetween(self, *other) <= 800.f) {
        if(const ScriptFn clearRoom = world.rules().findFunction("ZS_CLEARROOM"); clearRoom.isValid())
          self.aiPush(AiQueue::aiStartState(clearRoom, 0, other, nullptr, ""));
        }
      return true;
      }

    case PerceptionFn::AssessQuietSound:
    case PerceptionFn::MmAssessQuietSound:
    case PerceptionFn::AssessSurprise:
      if(other != nullptr && !self.isDown() && distBetween(self, *other) <= 600.f)
        self.aiPush(AiQueue::aiTurnToNpc(other));
      return true;

    case PerceptionFn::MmAssessBody:
      if(other != nullptr && other->isDead() && !self.isDown() && isMonsterPrey(self.guild(), other->guild(), cb.rules)) {
        if(const ScriptFn eat = world.rules().findFunction("ZS_MM_EATBODY"); eat.isValid())
          self.aiPush(AiQueue::aiStartState(eat, 0, other, nullptr, ""));
        }
      return true;

    case PerceptionFn::AssessDefeat:
    case PerceptionFn::CheerFight:
    case PerceptionFn::MoveMob:
    case PerceptionFn::AssessMagic:
    case PerceptionFn::MmAssessTalk:
      return true;

    case PerceptionFn::RestartInflate:
    case PerceptionFn::RestartSuckEnergy:
    case PerceptionFn::RestartSwarm:
    case PerceptionFn::Count:
    case PerceptionFn::Invalid:
      return false;
    }

  return false;
  }

} // namespace modkit
