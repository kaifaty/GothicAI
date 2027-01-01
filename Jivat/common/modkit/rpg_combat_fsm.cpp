#include "rpg_combat_fsm.h"

#include "game/npcactivityhost.h"
#include "gameservices.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/rpg_npc_util.h"
#include "modkit/worldadapter.h"
#include "world/aiqueue.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <string>

namespace modkit {
namespace {

using detail::distBetween;
using detail::eqIgnoreCase;
using detail::hasBodyState;
using detail::rollRng;

bool endsWithIgnoreCase(std::string_view s, std::string_view suffix) noexcept {
  if(s.size() < suffix.size())
    return false;
  return eqIgnoreCase(s.substr(s.size() - suffix.size()), suffix);
  }

constexpr int32_t kLoopContinue = 0;
constexpr int32_t kLoopEnd      = 1;
constexpr int32_t kGilSepHum    = 16; // GIL_SEPERATOR_HUM
constexpr std::string_view kBedScheme  = "BEDHIGH";
constexpr std::string_view kFleeOverlay = "HUMANS_FLEE.MDS";

// Each built-in combat/lifecycle state allocates 3 consecutive IDs: Init (+0), Loop (+1), End (+2).
constexpr std::array<std::string_view, 33> kCombatStateNames = {
  "ZS_MAGICFLEE",
  "ZS_MAGICSLEEP",
  "ZS_MAGICFREEZE",
  "ZS_WHIRLWIND",
  "ZS_GREENTENTACLE",
  "ZS_SHORTZAPPED",
  "ZS_INFLATE",
  "ZS_SUCKENERGY",
  "ZS_SWARM",
  "ZS_MAGICSHRINK",
  "ZS_MAGICSHRUNK",
  "ZS_MAGICBURN",
  "ZS_MAGICBURNSHORT",
  "ZS_PYRO",
  "ZS_ZAPPED",
  "ZS_DEAD",
  "ZS_UNCONSCIOUS",
  "ZS_HEALSELF",
  "ZS_FLEE",
  "ZS_WATCHFIGHT",
  "ZS_ATTACK",
  "ZS_REACTTODAMAGE",
  "ZS_REACTTOWEAPON",
  "ZS_OBSERVEPLAYER",
  "ZS_CLEARROOM",
  "ZS_RANSACKBODY",
  "ZS_GETMEAT",
  "ZS_COMMENTFAKEGUILD",
  "ZS_TALK",
  "ZS_MM_ATTACK",
  "ZS_MM_THREATENENEMY",
  "ZS_MM_FLEE",
  "ZS_MM_HUNT",
  };

// Additional standalone state: ZS_MM_EATBODY + 3 restart callbacks live after the 33*3 block.
constexpr size_t kExtraStateCount = 1;
constexpr std::array<std::string_view, kExtraStateCount> kExtraStateNames = {
  "ZS_MM_EATBODY",
  };
constexpr size_t kTotalStateCount = kCombatStateNames.size() + kExtraStateCount;
static_assert(size_t(RpgCombatFsmRuntime::StateKind::Count) == kTotalStateCount);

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

struct CombatLookupSlot final {
  std::string_view               name{};
  RpgCombatFsmRuntime::StateKind kind = RpgCombatFsmRuntime::StateKind::Invalid;
  };

constexpr size_t kCombatLookupCap = 128; // power of 2; 34 entries -> 26.6% load
constexpr auto kCombatLookupTable = []() constexpr {
  std::array<CombatLookupSlot, kCombatLookupCap> tbl{};
  for(size_t i = 0; i < kTotalStateCount; ++i) {
    const std::string_view nm = (i < kCombatStateNames.size())
                                  ? kCombatStateNames[i]
                                  : kExtraStateNames[i - kCombatStateNames.size()];
    size_t idx = size_t(hashUpperAscii(nm)) & (kCombatLookupCap - 1u);
    while(!tbl[idx].name.empty())
      idx = (idx + 1u) & (kCombatLookupCap - 1u);
    tbl[idx] = {nm, static_cast<RpgCombatFsmRuntime::StateKind>(i)};
    }
  return tbl;
  }();

std::string_view combatStateNameAt(size_t i) noexcept {
  return (i < kCombatStateNames.size())
           ? kCombatStateNames[i]
           : kExtraStateNames[i - kCombatStateNames.size()];
  }

enum class TimedSpellKind : uint8_t { Inflate, Drain, Swarm };
struct TimedSpellSpec final {
  TimedSpellKind   kind;
  std::string_view restart, spellId, duration, damage, victimLoop, victimTransition;
  size_t           lastSecond;
  int32_t          defaultSpellId, defaultDuration, defaultDamage;
  };
constexpr TimedSpellSpec kTimedSpells[3] = {
  {TimedSpellKind::Inflate, "B_RESTARTINFLATE", "SPL_INFLATE", "SPL_TIME_INFLATE", "SPL_INFLATE_DAMAGE",
   "S_INFLATE_VICTIM", "T_STAND_2_INFLATE_VICTIM", 77, 73, 19, 5},
  {TimedSpellKind::Drain, "B_RESTARTSUCKENERGY", "SPL_SUCKENERGY", "SPL_TIME_SUCKENERGY", "SPL_SUCKENERGY_DAMAGE",
   "S_SUCKENERGY_VICTIM", "T_STAND_2_SUCKENERGY_VICTIM", 79, 75, 9, 100},
  {TimedSpellKind::Swarm, "B_RESTARTSWARM", "SPL_SWARM", "SPL_TIME_SWARM", "SPL_SWARM_DAMAGE",
   "S_SWARM_VICTIM", "T_STAND_2_SWARM_VICTIM", 78, 72, 6, 80},
  };
static_assert(size_t(RpgCombatFsmRuntime::StateKind::SuckEnergy) == size_t(RpgCombatFsmRuntime::StateKind::Inflate) + 1u);
static_assert(size_t(RpgCombatFsmRuntime::StateKind::Swarm) == size_t(RpgCombatFsmRuntime::StateKind::Inflate) + 2u);

const std::array<AiState, kTotalStateCount>& combatAiStates() {
  static const auto states = [] {
    std::array<AiState, kTotalStateCount> arr{};
    for(size_t i = 0; i < kTotalStateCount; ++i) {
      const size_t base = RpgCombatFsmRuntime::CombatStateIdBase + i * 3u;
      const std::string_view nm = (i < kCombatStateNames.size())
                                    ? kCombatStateNames[i]
                                    : kExtraStateNames[i - kCombatStateNames.size()];
      arr[i].funcIni = base;
      arr[i].funcLoop = base + 1u;
      arr[i].funcEnd = base + 2u;
      arr[i].mname   = nm;
      }
    return arr;
    }();
  return states;
  }

const std::array<std::string, kTotalStateCount * 3u>& combatPhaseNames() {
  static const auto names = [] {
    std::array<std::string, kTotalStateCount * 3u> arr{};
    for(size_t i = 0; i < kTotalStateCount; ++i) {
      const std::string_view nm = (i < kCombatStateNames.size())
                                    ? kCombatStateNames[i]
                                    : kExtraStateNames[i - kCombatStateNames.size()];
      arr[i * 3u + 0u] = std::string(nm);
      arr[i * 3u + 1u] = std::string(nm) + "_LOOP";
      arr[i * 3u + 2u] = std::string(nm) + "_END";
      }
    return arr;
    }();
  return names;
  }

int32_t getIntRule(const RpgCombatFsmRuntime::Callbacks& cb, const RpgCombatFsmRuntime::CallContext& ctx,
                   std::string_view key, int32_t fallback) {
  if(cb.getRuleInt)
    return cb.getRuleInt(key);
  if(ctx.bridge != nullptr) {
    if(const auto v = ctx.bridge->getInt(key); v.has_value())
      return *v;
    }
  return fallback;
  }

void setIntRule(const RpgCombatFsmRuntime::Callbacks& cb, const RpgCombatFsmRuntime::CallContext& ctx,
                std::string_view key, int32_t val) {
  if(cb.setRuleInt)
    cb.setRuleInt(key, val);
  else if(ctx.bridge != nullptr)
    ctx.bridge->setInt(key, val);
  }

void enablePerc(World& world, Npc& npc, PercType p, std::string_view fnName, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(cb.enablePerc) {
    cb.enablePerc(npc, p, fnName);
    return;
    }
  RpgPerceptionRuntime::enablePerceptionByName(world, npc, p, fnName);
  }

ScriptFn findStateFn(World& world, std::string_view name) {
  if(ScriptFn fn = world.rules().findFunction(name); fn.isValid())
    return fn;
  return RpgCombatFsmRuntime::findFunction(name);
  }

std::optional<size_t> lookupItem(World& world, std::string_view sym, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(cb.findItemId)
    return cb.findItemId(sym);
  return detail::lookupItemBySymbol(world, sym);
  }

int32_t humanGuildSeparator(const World& world, const RpgCombatFsmRuntime::Callbacks& cb,
                            const RpgCombatFsmRuntime::CallContext& ctx) {
  if(const auto* mh = world.modHost(); mh != nullptr && mh->registry() != nullptr &&
     mh->registry()->rules().guildEcology.hasConfig)
    return mh->registry()->rules().guildEcology.humanSeparator;
  return getIntRule(cb, ctx, "GIL_SEPERATOR_HUM", kGilSepHum);
  }

void sayLine(Npc& self, Npc* listener, std::string_view line, bool overlay, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(cb.saySvm)
    cb.saySvm(self, listener, line, overlay);
  }

void applyMagicDamage(Npc& victim, Npc* attacker, int32_t damage, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(cb.magicHurt) {
    cb.magicHurt(victim, attacker, damage);
    return;
    }
  if(damage > 0) {
    const bool wasAlive = !victim.isDead() && victim.attribute(ATR_HITPOINTS) > 0;
    victim.changeAttribute(ATR_HITPOINTS, -damage, false);
    if(wasAlive && (victim.isDead() || victim.attribute(ATR_HITPOINTS) <= 0)) {
      World& wrld = victim.world();
      if(auto* mh = wrld.modHost(); mh != nullptr && mh->hasNpcLifecycleListener()) {
        RealWorldAdapter adapter(wrld);
        mh->dispatchNpcDeath(adapter, victim.entityId(), wrld.npcSymbolName(&victim),
                             attacker != nullptr ? attacker->entityId() : EntityId{},
                             attacker != nullptr ? wrld.npcSymbolName(attacker) : std::string_view{});
        }
      }
    }
  }

bool isNpcDown(const Npc* actor, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(cb.isDownInScript)
    return cb.isDownInScript(actor);
  return actor == nullptr || actor->isDown();
  }

bool checkToughGuy(const Npc& npc, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(cb.isToughGuy)
    return cb.isToughGuy(npc);
  if(cb.guilds != nullptr)
    return RpgCrimeRuntime::isToughGuy(npc, *cb.guilds);
  const auto& slots = npc.world().contentRegistry().rules().aivarSlots;
  const size_t sTough = AivarSlotsDef::clampSlot(slots.toughGuy, RpgCrimeRuntime::kToughGuyAivar);
  return npc.handle().aivar[sTough] == 1;
  }

bool hasAttackReasonToKill(const Npc& npc, const RpgCombatFsmRuntime::Callbacks& cb,
                           const RpgCombatFsmRuntime::CallContext& ctx) {
  const auto& slots = npc.world().contentRegistry().rules().aivarSlots;
  const size_t sAr  = AivarSlotsDef::clampSlot(slots.attackReason, 9);
  const int32_t reason = npc.handle().aivar[sAr]; // AIV_ATTACKREASON
  auto ruleEq = [&](std::string_view key, int32_t fallback) {
    return reason == getIntRule(cb, ctx, key, fallback);
    };
  return ruleEq("AR_GUARDCALLEDTOKILL", 3) || ruleEq("AR_GUARDSTOPSINTRUDER", 13) ||
         ruleEq("AR_HUMANMURDEREDHUMAN", 6) || ruleEq("AR_GUILDENEMY", 7) ||
         ruleEq("AR_KILL", 17);
  }

bool contains(const std::vector<int32_t>& ids, int32_t value) {
  return std::find(ids.begin(), ids.end(), value) != ids.end();
  }

bool isEvilTarget(const World& world, const Npc* target) {
  if(!target)
    return false;
  const auto& rules = world.contentRegistry().rules();
  const auto species = target->handle().aivar[AivarSlotsDef::clampSlot(rules.aivarSlots.speciesId, 43)];
  return world.guildTraits().has(target->guild(), GuildTraits::Undead) ||
         contains(rules.guildEcology.evilGuilds, int32_t(target->guild())) ||
         (species > 0 && contains(rules.guildEcology.evilSpecies, species));
  }

int32_t activeSpellId(Npc& npc) {
  const Item* w = npc.activeWeapon();
  return (w != nullptr && w->isSpellOrRune()) ? int32_t(w->spellId()) : -1;
  }

int32_t drawingSpellId(Npc& npc) {
  const Item* w = npc.activeWeapon();
  return (w != nullptr && w->isSpell()) ? int32_t(w->clsId()) : 0;
  }

bool readyCombatSpell(Npc& npc, int32_t spell, int32_t mana) {
  if(spell <= 0 || mana <= 0)
    return false;
  if(npc.attribute(ATR_MANAMAX) < mana)
    npc.changeAttribute(ATR_MANAMAX, mana, false);
  if(npc.attribute(ATR_MANA) < mana)
    npc.changeAttribute(ATR_MANA, mana, false);
  if(drawingSpellId(npc) == spell || activeSpellId(npc) == spell)
    return true;
  if(activeSpellId(npc) != -1)
    npc.aiPush(AiQueue::aiRemoveWeapon());
  npc.aiPush(AiQueue::aiReadySpell(spell, mana));
  return true;
  }

bool chooseCombatSpell(World& world, Npc& npc, Npc* target,
                       const RpgCombatFsmRuntime::Callbacks& cb, const RpgCombatFsmRuntime::CallContext& ctx) {
  const auto& reg = world.contentRegistry();
  const auto& rules = reg.rules();
  if(rules.combatSpells.empty())
    return false;
  const auto& slots = rules.aivarSlots;
  const auto& h = npc.handle();
  const size_t ordinalSlot = AivarSlotsDef::clampSlot(slots.selectSpell, 20);
  int32_t ordinal = h.aivar[ordinalSlot];
  const auto setOrdinal = [&](int32_t v) {
    if(ordinal != v) {
      ordinal = v;
      npc.mutableHandle().aivar[ordinalSlot] = v;
      }
    };
  const auto species = h.aivar[AivarSlotsDef::clampSlot(slots.speciesId, 43)];
  const auto magic = h.aivar[AivarSlotsDef::clampSlot(slots.magicUser, 51)];
  const auto profile = [&](const Npc* actor) -> std::string_view {
    if(actor) {
      if(const auto* arch = reg.findNpcByRuntimeId(actor->instanceSymbol()))
        return arch->combatProfile;
      }
    return {};
    };

  // The first matching group owns the decision, including a deliberate fallback to a weapon.
  for(const auto& g : rules.combatSpells) {
    if((g.guild && *g.guild != int32_t(h.guild)) || (g.magic && *g.magic != magic) ||
       (g.npcType && *g.npcType != int32_t(h.type)) || (g.tactic && *g.tactic != int32_t(h.fight_tactic)) ||
       (g.playerBelowGuild && (!target || !target->isPlayer() || int32_t(target->guild()) >= *g.playerBelowGuild)) ||
       (!g.species.empty() && (species <= 0 || !contains(g.species, species))) ||
       (!g.profile.empty() && g.profile != profile(&npc)))
      continue;

    if(g.clearQueue)
      npc.clearAiQueue();
    for(const auto& grant : g.grants) {
      if(const auto id = world.rules().findItemInstance(grant); id && npc.itemCount(*id) == 0)
        npc.addItem(*id, 1);
      }
    if(g.keepDrawn && drawingSpellId(npc) != 0)
      return true;
    if(g.startRoll && ordinal <= 0 && cb.randFn)
      setOrdinal(ordinal + int32_t(cb.randFn(uint32_t(*g.startRoll), &npc)));
    if(g.resetAt && g.resetTo && ordinal >= *g.resetAt)
      setOrdinal(*g.resetTo);
    std::optional<int32_t> roll;
    for(const auto& a : g.actions) {
      if((a.at && ordinal != *a.at) || (a.before && ordinal >= *a.before) ||
         (a.throughChapter && world.rules().storyChapterValue() > *a.throughChapter) ||
         (a.hpBelow && npc.handle().attribute[ATR_HITPOINTS] >= *a.hpBelow) ||
         (a.flags && int32_t(npc.handle().flags) != *a.flags) || (a.nonlethal && hasAttackReasonToKill(npc, cb, ctx)) ||
         (a.evil && !isEvilTarget(world, target)) ||
         (a.minDistance && distBetween(npc, target) < *a.minDistance) ||
         (!a.targetProfile.empty() && a.targetProfile != profile(target)))
        continue;
      if(!a.excludeState.empty() && target) {
        const auto fn = findStateFn(world, a.excludeState);
        if(fn.isValid() && target->currentState() == fn)
          continue;
        }
      if(a.maxRoll) {
        if(!roll)
          roll = cb.randFn ? int32_t(cb.randFn(100, &npc)) : 50;
        if(*roll > *a.maxRoll)
          continue;
        }
      const auto* spell = reg.findSpell(a.spell);
      if(!spell || spell->disabled || !npc.inventory().hasSpell(spell->runtimeId))
        continue;
      if(a.next)
        setOrdinal(*a.next);
      return readyCombatSpell(npc, spell->runtimeId, spell->costMana);
      }
    if(g.resetAt && !g.resetTo && ordinal == *g.resetAt)
      setOrdinal(0);
    return g.hold;
    }
  return false;
  }

void replenishCombatAmmo(World& world, Npc& npc) {
  const auto& allowed = world.contentRegistry().rules().replenishAmmo;
  if(npc.isPlayer() || allowed.empty())
    return;
  const WeaponState ws = npc.weaponState();
  Item* weapon = nullptr;
  if(ws == WeaponState::Bow || ws == WeaponState::CBow)
    weapon = npc.activeWeapon();
  if(weapon == nullptr)
    weapon = npc.currentRangedWeapon();
  if(weapon == nullptr)
    return;
  const int32_t ammo = weapon->handle().munition;
  if(ammo <= 0 || npc.itemCount(size_t(ammo)) >= 10)
    return;
  for(const auto& key : allowed) {
    if(world.rules().findItemInstance(key) == size_t(ammo)) {
      npc.addItem(size_t(ammo), 10);
      return;
      }
    }
  }

void selectCombatWeapon(World& world, Npc& npc, Npc* target,
                        const RpgCombatFsmRuntime::Callbacks& cb, const RpgCombatFsmRuntime::CallContext& ctx) {
  const BodyState bs = npc.bodyStateMasked();
  if(bs == BS_DIVE || bs == BS_SWIM || bs == BS_FALL)
    return;
  if(chooseCombatSpell(world, npc, target, cb, ctx))
    return;

  const WeaponState ws = npc.weaponState();
  auto ready = [&](bool ranged) {
    if(ws != WeaponState::NoWeapon)
      npc.aiPush(AiQueue::aiRemoveWeapon());
    if(ranged)
      npc.aiPush(AiQueue::aiReadyRangedWeapon());
    else
      npc.aiPush(AiQueue::aiReadyMeleeWeapon());
    };
  if(ws == WeaponState::Mage) {
    ready(false);
    return;
    }
  const int32_t distance = distBetween(npc, target);
  const int32_t inner    = getIntRule(cb, ctx, "FIGHT_DIST_RANGED_INNER", 900);
  const int32_t outer    = getIntRule(cb, ctx, "FIGHT_DIST_RANGED_OUTER", 1300);
  const bool    melee    = (npc.currentMeleeWeapon() != nullptr);
  const bool    ranged   = (npc.currentRangedWeapon() != nullptr);
  if((ws == WeaponState::Bow || ws == WeaponState::CBow) && (!melee || distance > inner))
    return;
  if((ws == WeaponState::W1H || ws == WeaponState::W2H) && (!ranged || distance <= outer))
    return;
  if(distance <= outer && melee) {
    ready(false);
    return;
    }
  if(hasAttackReasonToKill(npc, cb, ctx) && distance > inner && ranged) {
    ready(true);
    return;
    }
  if(ws == WeaponState::NoWeapon)
    ready(!melee && ranged);
  }

void queueFinishingMove(World& world, Npc& npc, Npc& target) {
  const WeaponState ws = npc.weaponState();
  if(ws != WeaponState::W1H && ws != WeaponState::W2H) {
    if(const auto swordId = world.rules().findItemInstance(world.contentRegistry().rules().finishingWeapon))
      npc.setToFightMode(*swordId);
    }
  npc.aiPush(AiQueue::aiFinishingMove(target));
  }

} // namespace

RpgCombatFsmRuntime::CallContext RpgCombatFsmRuntime::makeContextFromCallbacks(World& world, const Callbacks& cb) noexcept {
  CallContext ctx;
  ctx.bridge      = cb.bridge;
  ctx.otherActor  = cb.otherActor;
  ctx.victimActor = cb.victimActor;
  ctx.heroActor   = cb.heroActor != nullptr ? cb.heroActor : world.player();
  return ctx;
  }

bool RpgCombatFsmRuntime::parsePhaseName(std::string_view name, StateKind& kind, Phase& phase) noexcept {
  if(name.empty())
    return false;
  Phase parsedPhase = Phase::Init;
  std::string_view base = name;
  if(endsWithIgnoreCase(base, "_LOOP")) {
    parsedPhase = Phase::Loop;
    base.remove_suffix(5);
    } else if(endsWithIgnoreCase(base, "_END")) {
    parsedPhase = Phase::End;
    base.remove_suffix(4);
    }
  if(base.empty())
    return false;
  size_t idx = size_t(hashUpperAscii(base)) & (kCombatLookupCap - 1u);
  for(;;) {
    const auto& slot = kCombatLookupTable[idx];
    if(slot.name.empty())
      return false;
    if(slot.name.size() == base.size() && eqIgnoreCase(slot.name, base)) {
      kind  = slot.kind;
      phase = parsedPhase;
      return true;
      }
    idx = (idx + 1u) & (kCombatLookupCap - 1u);
    }
  }

ScriptFn RpgCombatFsmRuntime::findFunction(std::string_view name) noexcept {
  StateKind kind  = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return ScriptFn();
  return ScriptFn(CombatStateIdBase + size_t(kind) * 3u + size_t(phase));
  }

bool RpgCombatFsmRuntime::isCombatStateFn(ScriptFn fn) noexcept {
  return fn.isValid() &&
         fn.ptr >= CombatStateIdBase &&
         fn.ptr < CombatStateIdBase + kTotalStateCount * 3u;
  }

bool RpgCombatFsmRuntime::decodeFn(ScriptFn fn, StateKind& kind, Phase& phase) noexcept {
  if(!isCombatStateFn(fn))
    return false;
  const size_t offset = fn.ptr - CombatStateIdBase;
  kind  = static_cast<StateKind>(offset / 3u);
  phase = static_cast<Phase>(offset % 3u);
  return true;
  }

const AiState* RpgCombatFsmRuntime::aiState(ScriptFn fn) noexcept {
  if(!isCombatStateFn(fn))
    return nullptr;
  const size_t idx = (fn.ptr - CombatStateIdBase) / 3u;
  return &combatAiStates()[idx];
  }

std::string_view RpgCombatFsmRuntime::phaseName(ScriptFn fn) noexcept {
  if(!isCombatStateFn(fn))
    return {};
  return combatPhaseNames()[fn.ptr - CombatStateIdBase];
  }

std::string_view RpgCombatFsmRuntime::stateName(StateKind kind) noexcept {
  const size_t idx = size_t(kind);
  return idx < kTotalStateCount ? combatStateNameAt(idx) : std::string_view{};
  }

bool RpgCombatFsmRuntime::dispatch(World& world, Npc& npc, ScriptFn fn,
                                   int& result, const Callbacks& cb, const CallContext& ctx) {
  StateKind kind  = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!decodeFn(fn, kind, phase))
    return false;

  if(auto* mh = world.modHost(); mh != nullptr) {
    if(phase == Phase::Init && mh->hasAiStateEnterHook()) {
      RealWorldAdapter adapter(world);
      adapter.setSymbolBridge(ctx.bridge);
      AiStateHookInput in;
      in.npc       = npc.entityId();
      in.npcSymbol = std::string(world.npcSymbolName(&npc));
      in.other     = ctx.otherActor != nullptr ? ctx.otherActor->entityId() : EntityId{};
      in.stateName = std::string(stateName(kind));
      const auto hr = mh->evaluateAiStateEnter(adapter, in);
      if(hr.handled || hr.cancel) {
        result = kLoopContinue;
        return true;
        }
      } else if(phase == Phase::End && mh->hasAiStateExitHook()) {
      RealWorldAdapter adapter(world);
      adapter.setSymbolBridge(ctx.bridge);
      AiStateHookInput in;
      in.npc       = npc.entityId();
      in.npcSymbol = std::string(world.npcSymbolName(&npc));
      in.other     = ctx.otherActor != nullptr ? ctx.otherActor->entityId() : EntityId{};
      in.stateName = std::string(stateName(kind));
      mh->evaluateAiStateExit(adapter, in);
      }
    }

  switch(kind) {
    case StateKind::MagicFlee:
    case StateKind::MagicSleep:
      return runFearOrSleepSpellImpl(world, npc, kind, phase, result, cb, ctx);
    case StateKind::MagicFreeze:
    case StateKind::Whirlwind:
      return runFreezeOrWhirlwindSpellImpl(world, npc, kind, phase, result, cb, ctx);
    case StateKind::GreenTentacle:
    case StateKind::ShortZapped:
      return runControlSpellImpl(world, npc, kind, phase, result, cb, ctx);
    case StateKind::Inflate:
    case StateKind::SuckEnergy:
    case StateKind::Swarm:
      return runTimedSpellVictimImpl(world, npc, kind, phase, result, cb, ctx);
    case StateKind::MagicShrink:
    case StateKind::MagicShrunk:
      return runShrinkStateImpl(world, npc, kind, phase, result, cb, ctx);
    case StateKind::MagicBurn:
    case StateKind::MagicBurnShort:
    case StateKind::Pyro:
    case StateKind::Zapped:
      return runMagicHurtStateImpl(world, npc, kind, phase, result, cb, ctx);
    case StateKind::HealSelf:
      return runHealSelfImpl(world, npc, phase, result, cb, ctx);
    case StateKind::Flee:
      return runHumanFleeImpl(world, npc, phase, result, cb, ctx);
    case StateKind::WatchFight:
      return runWatchFightImpl(world, npc, phase, result, cb, ctx);
    case StateKind::Dead:
    case StateKind::Unconscious:
    case StateKind::Attack:
    case StateKind::ReactToDamage:
    case StateKind::ReactToWeapon:
    case StateKind::ObservePlayer:
    case StateKind::ClearRoom:
    case StateKind::RansackBody:
    case StateKind::GetMeat:
    case StateKind::CommentFakeGuild:
    case StateKind::Talk:
      return runHumanLifecycleAndCombatImpl(world, npc, kind, phase, result, cb, ctx);
    case StateKind::MmAttack:
    case StateKind::MmThreatenEnemy:
    case StateKind::MmFlee:
    case StateKind::MmHunt:
    case StateKind::MmEatBody:
      return runMonsterCombatImpl(world, npc, kind, phase, result, cb, ctx);
    case StateKind::Count:
    case StateKind::Invalid:
      return false;
    }
  return false;
  }

bool RpgCombatFsmRuntime::dispatch(World& world, Npc& npc, Npc* other, Npc* victim,
                                   ScriptFn fn, int& result, const Callbacks& cb) {
  CallContext ctx;
  ctx.bridge      = cb.bridge;
  ctx.otherActor  = cb.otherActor  != nullptr ? cb.otherActor  : other;
  ctx.victimActor = cb.victimActor != nullptr ? cb.victimActor : victim;
  ctx.heroActor   = cb.heroActor   != nullptr ? cb.heroActor   : world.player();
  return dispatch(world, npc, fn, result, cb, ctx);
  }

void RpgCombatFsmRuntime::assessSleepTalk(World& world, Npc& npc, const Callbacks& cb) {
  if(hasBodyState(npc, BS_LIE)) {
    std::string_view bed = kBedScheme;
    if(const auto* mh = world.modHost(); mh != nullptr && mh->registry() != nullptr &&
       !mh->registry()->rules().routineBehavior.bedScheme.empty())
      bed = mh->registry()->rules().routineBehavior.bedScheme;
    npc.aiPush(AiQueue::aiUseMob(bed, -1));
    }
  if(const ScriptFn obs = findStateFn(world, "ZS_OBSERVEPLAYER"); obs.isValid())
    npc.aiPush(AiQueue::aiStartState(obs, 0, cb.otherActor, nullptr, ""));
  }

void RpgCombatFsmRuntime::stopMagicFearImpl(World& world, Npc& npc, const Callbacks& cb, const CallContext& ctx) {
  (void)cb;
  npc.setPerceptionDisable(PERC_ASSESSDAMAGE);
  if(ctx.otherActor != nullptr)
    npc.setTarget(ctx.otherActor);
  if(const ScriptFn flee = findStateFn(world, "ZS_FLEE"); flee.isValid())
    npc.aiPush(AiQueue::aiStartState(flee, 0, ctx.otherActor, nullptr, ""));
  }

void RpgCombatFsmRuntime::stopMagicFear(World& world, Npc& npc, const Callbacks& cb) {
  stopMagicFearImpl(world, npc, cb, makeContextFromCallbacks(world, cb));
  }

void RpgCombatFsmRuntime::stopMagicSleepImpl(Npc& npc, const Callbacks& cb, const CallContext& ctx) {
  npc.setPerceptionDisable(PERC_ASSESSDAMAGE);
  sayLine(npc, ctx.otherActor, "$WHATWASSTHAT", true, cb);
  npc.aiPush(AiQueue::aiPlayAnim("T_VICTIM_SLE_2_STAND"));
  }

void RpgCombatFsmRuntime::stopMagicSleep(Npc& npc, const Callbacks& cb) {
  CallContext ctx;
  ctx.bridge     = cb.bridge;
  ctx.otherActor = cb.otherActor;
  stopMagicSleepImpl(npc, cb, ctx);
  }

void RpgCombatFsmRuntime::stopInterruptedSpellImpl(World& world, Npc& npc, bool resumeRoutine,
                                                   const Callbacks& cb, const CallContext& ctx) {
  enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
  npc.clearAiQueue();
  npc.aiPush(AiQueue::aiStandup());
  const int32_t sep = getIntRule(cb, ctx, "GIL_SEPERATOR_HUM", kGilSepHum);
  if(npc.handle().guild < sep) {
    if(cb.onDamageReaction)
      cb.onDamageReaction(npc);
    else if(ctx.otherActor != nullptr && !ctx.otherActor->isDown()) {
      npc.setTarget(ctx.otherActor);
      if(const ScriptFn atk = findStateFn(world, "ZS_ATTACK"); atk.isValid())
        npc.aiPush(AiQueue::aiStartState(atk, 0, ctx.otherActor, nullptr, ""));
      }
    } else {
    npc.setTempAttitude(ATT_HOSTILE);
    }
  if(resumeRoutine)
    npc.aiPush(AiQueue::aiContinueRoutine());
  }

void RpgCombatFsmRuntime::stopInterruptedSpell(World& world, Npc& npc, bool resumeRoutine, const Callbacks& cb) {
  stopInterruptedSpellImpl(world, npc, resumeRoutine, cb, makeContextFromCallbacks(world, cb));
  }

void RpgCombatFsmRuntime::stopControlSpellImpl(World& world, Npc& npc, bool continueRoutine,
                                               const Callbacks& cb, const CallContext& ctx) {
  stopInterruptedSpellImpl(world, npc, continueRoutine, cb, ctx);
  }

void RpgCombatFsmRuntime::stopControlSpell(World& world, Npc& npc, bool continueRoutine, const Callbacks& cb) {
  stopControlSpellImpl(world, npc, continueRoutine, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runFearOrSleepSpellImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                                  int& result, const Callbacks& cb, const CallContext& ctx) {
  if(kind != StateKind::MagicFlee && kind != StateKind::MagicSleep)
    return false;

  const bool fear = (kind == StateKind::MagicFlee);
  result = kLoopContinue;
  if(phase == Phase::Init) {
    enablePerc(world, npc, PERC_ASSESSDAMAGE, fear ? "B_STOPMAGICFLEE" : "B_STOPMAGICSLEEP", cb);
    enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
    if(!fear)
      enablePerc(world, npc, PERC_ASSESSTALK, "B_ASSESSMAGICSLEEPTALK", cb);

    if(npc.handle().aivar[12] != 0)
      npc.mutableHandle().aivar[12] = 0; // AIV_GUARDPOINT = GP_NONE
    npc.setRefuseTalkSeconds(0);
    Npc* hero = ctx.heroActor != nullptr ? ctx.heroActor : world.player();
    if(hero != nullptr)
      npc.setTempAttitude(world.rules().guildAttitude(npc, *hero));
    if(cb.logActorSlot)
      cb.logActorSlot(npc, "B_STOPLOOKAT");
    if(npc.lookAtTarget() != nullptr)
      npc.aiPush(AiQueue::aiStopLookAt());
    npc.aiPush(AiQueue::aiStopPointAt());
    if(npc.hasStateFlag(BS_FLAG_INTERRUPTABLE))
      npc.aiPush(AiQueue::aiStandupQuick());
    else
      npc.aiPush(AiQueue::aiStandup());

    if(!fear) {
      npc.aiPush(AiQueue::aiPlayAnimBs("T_STAND_2_VICTIM_SLE", BS_LIE));
      } else if(npc.handle().guild < humanGuildSeparator(world, cb, ctx)) {
      static constexpr std::string_view kGestures[] = {
        "T_STAND_2_FEAR_VICTIM1", "T_STAND_2_FEAR_VICTIM2", "T_STAND_2_FEAR_VICTIM3",
        };
      const uint32_t roll = rollRng(world, npc, 3, cb);
      setIntRule(cb, ctx, "ZS_MAGICFLEE.RANDY", int32_t(roll));
      npc.aiPush(AiQueue::aiPlayAnimBs(kGestures[roll], BS_STAND));
      }
    } else if(phase == Phase::Loop) {
    if(fear && int32_t(npc.stateTime() / 1000) > 5) {
      npc.clearAiQueue();
      stopMagicFearImpl(world, npc, cb, ctx);
      } else if(!fear && int32_t(npc.stateTime() / 1000) > 30) {
      npc.clearAiQueue();
      stopMagicSleepImpl(npc, cb, ctx);
      result = kLoopEnd;
      }
    }
  return true;
  }

bool RpgCombatFsmRuntime::runFearOrSleepSpell(World& world, Npc& npc, std::string_view name,
                                              int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return false;
  return runFearOrSleepSpellImpl(world, npc, kind, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runFreezeOrWhirlwindSpellImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                                        int& result, const Callbacks& cb, const CallContext& ctx) {
  if(kind != StateKind::MagicFreeze && kind != StateKind::Whirlwind)
    return false;

  const bool freeze = (kind == StateKind::MagicFreeze);
  constexpr size_t kFreezeSecond = 53, kWhirlwindSecond = 76; // AIV_FREEZESTATETIME / AIV_WHIRLWINDSTATETIME
  const size_t lastSecondSlot = freeze ? kFreezeSecond : kWhirlwindSecond;
  result = kLoopContinue;
  if(phase == Phase::Init) {
    enablePerc(world, npc, PERC_ASSESSMAGIC, freeze ? "B_RESTARTFREEZE" : "B_RESTARTWHIRLWIND", cb);
    npc.stopAnim(freeze ? "S_FIRE_VICTIM" : "S_WHIRLWIND_VICTIM");
    if(!freeze) {
      npc.clearAiQueue();
      npc.aiPush(AiQueue::aiStandup());
      }
    setIntRule(cb, ctx, "C_BODYSTATECONTAINS.BODYSTATE", int32_t(BS_UNCONSCIOUS));
    if(cb.logActorSlot)
      cb.logActorSlot(npc, "C_BODYSTATECONTAINS.SLF");
    if(!hasBodyState(npc, BS_UNCONSCIOUS)) {
      const char* pose = freeze ? "T_STAND_2_FREEZE_VICTIM" : "T_STAND_2_WHIRLWIND_VICTIM";
      npc.aiPush(AiQueue::aiPlayAnimBs(pose, BS_UNCONSCIOUS));
      }
    if(npc.handle().aivar[lastSecondSlot] != 0)
      npc.mutableHandle().aivar[lastSecondSlot] = 0;
    } else if(phase == Phase::Loop) {
    const int32_t seconds = int32_t(npc.stateTime() / 1000);
    if(seconds > (freeze ? 19 : 10)) {
      stopInterruptedSpellImpl(world, npc, false, cb, ctx);
      result = kLoopEnd;
      return true;
      }
    if(seconds == npc.handle().aivar[lastSecondSlot])
      return true;
    npc.mutableHandle().aivar[lastSecondSlot] = seconds;

    int32_t damage = 0;
    if(freeze) {
      constexpr int32_t kFreezeDamage = 2;
      const auto& ecology = world.contentRegistry().rules().guildEcology;
      const auto& slots = world.contentRegistry().rules().aivarSlots;
      const int32_t species = npc.handle().aivar[AivarSlotsDef::clampSlot(slots.speciesId, 43)]; // AIV_MM_REAL_ID
      const int32_t guild   = npc.handle().guild;
      if(contains(ecology.heatSpecies, species) || contains(ecology.fireImmuneGuilds, guild))
        damage = kFreezeDamage * 2;
      else if(contains(ecology.freezeResistantSpecies, species) || contains(ecology.iceImmuneGuilds, guild))
        damage = kFreezeDamage / 2;
      else
        damage = kFreezeDamage;
      } else if(const int32_t hp = npc.attribute(ATR_HITPOINTS); hp <= 0) {
      damage = hp - 1;
      }
    applyMagicDamage(npc, ctx.otherActor, damage, cb);
    }
  return true;
  }

bool RpgCombatFsmRuntime::runFreezeOrWhirlwindSpell(World& world, Npc& npc, std::string_view name,
                                                    int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return false;
  return runFreezeOrWhirlwindSpellImpl(world, npc, kind, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runControlSpellImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                              int& result, const Callbacks& cb, const CallContext& ctx) {
  if(kind != StateKind::GreenTentacle && kind != StateKind::ShortZapped)
    return false;

  result = 0;
  const int32_t sep = getIntRule(cb, ctx, "GIL_SEPERATOR_HUM", kGilSepHum);
  if(kind == StateKind::GreenTentacle) {
    if(phase == Phase::Init) {
      enablePerc(world, npc, PERC_ASSESSMAGIC, "B_RESTARTGREENTENTACLE", cb);
      enablePerc(world, npc, PERC_ASSESSDAMAGE, "B_ASSESSDAMAGE", cb);
      npc.stopAnim("s_GreententacleA_Victim");
      npc.stopAnim("s_GreententacleB_Victim");
      npc.stopAnim("s_GreententacleC_Victim");
      npc.clearAiQueue();
      npc.aiPush(AiQueue::aiStandup());
      if(hasBodyState(npc, BS_UNCONSCIOUS))
        return true;
      if(npc.handle().guild < sep) {
        static constexpr std::string_view kHumanPoses[] = {
          "T_STAND_2_GREENTENTACLEA_VICTIM",
          "T_STAND_2_GREENTENTACLEB_VICTIM",
          "T_STAND_2_GREENTENTACLEC_VICTIM",
          };
        const int32_t pose = getIntRule(cb, ctx, "ZS_GREENTENTACLE.RANDY", 0);
        if(pose >= 0 && size_t(pose) < std::size(kHumanPoses))
          npc.aiPush(AiQueue::aiPlayAnimBs(kHumanPoses[size_t(pose)], BS_UNCONSCIOUS));
        } else {
        npc.aiPush(AiQueue::aiPlayAnimBs("T_STAND_2_FREEZE_VICTIM", BS_UNCONSCIOUS));
        }
      return true;
      }
    if(phase == Phase::Loop) {
      result = kLoopContinue;
      if(int32_t(npc.stateTime() / 1000) > getIntRule(cb, ctx, "SPL_TIME_GREENTENTACLE", 20)) {
        stopControlSpellImpl(world, npc, false, cb, ctx);
        result = kLoopEnd;
        }
      return true;
      }
    return true;
    }

  if(phase == Phase::Init) {
    enablePerc(world, npc, PERC_ASSESSSTOPMAGIC, "B_STOPSHORTZAPPED", cb);
    const int32_t flagInt = getIntRule(cb, ctx, "BS_FLAG_INTERRUPTABLE", int32_t(BS_FLAG_INTERRUPTABLE));
    if(npc.hasStateFlag(BodyState(flagInt)))
      npc.aiPush(AiQueue::aiStandupQuick());
    else
      npc.aiPush(AiQueue::aiStandup());
    if(npc.handle().guild < sep)
      npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_LIGHTNING_VICTIM"));
    return true;
    }
  if(phase == Phase::Loop) {
    if(int32_t(npc.stateTime() / 1000) > getIntRule(cb, ctx, "SPL_TIME_SHORTZAPPED", 1))
      stopControlSpellImpl(world, npc, true, cb, ctx);
    return true;
    }
  return true;
  }

bool RpgCombatFsmRuntime::runControlSpell(World& world, Npc& npc, std::string_view name,
                                          int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return false;
  return runControlSpellImpl(world, npc, kind, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runTimedSpellRestart(World& world, Npc& npc, StateKind kind,
                                               int& result, const Callbacks& cb, const CallContext& ctx) {
  (void)world;
  if(kind != StateKind::Inflate && kind != StateKind::SuckEnergy && kind != StateKind::Swarm)
    return false;
  const TimedSpellSpec& spell = kTimedSpells[size_t(kind) - size_t(StateKind::Inflate)];
  result = 0;
  if(npc.lastHitSpellId() == getIntRule(cb, ctx, spell.spellId, spell.defaultSpellId)) {
    npc.setStateTime(0);
    if(spell.kind == TimedSpellKind::Drain)
      npc.aiPush(AiQueue::aiPlayAnim(spell.victimTransition));
    }
  return true;
  }

bool RpgCombatFsmRuntime::runTimedSpellVictimImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                                  int& result, const Callbacks& cb, const CallContext& ctx) {
  if(kind != StateKind::Inflate && kind != StateKind::SuckEnergy && kind != StateKind::Swarm)
    return false;
  const TimedSpellSpec* spell = &kTimedSpells[size_t(kind) - size_t(StateKind::Inflate)];

  const auto playTransition = [&] {
    if(cb.logActorSlot)
      cb.logActorSlot(npc, "C_BODYSTATECONTAINS.SLF");
    setIntRule(cb, ctx, "C_BODYSTATECONTAINS.BODYSTATE", int32_t(BS_UNCONSCIOUS));
    if(!hasBodyState(npc, BS_UNCONSCIOUS))
      npc.aiPush(AiQueue::aiPlayAnimBs(spell->victimTransition, BS_UNCONSCIOUS));
    };

  const bool drain = (spell->kind == TimedSpellKind::Drain);
  result = 0;

  const size_t lastSecondSlot = spell->lastSecond;
  Npc* hero = ctx.heroActor != nullptr ? ctx.heroActor : world.player();
  if(phase == Phase::Init) {
    enablePerc(world, npc, PERC_ASSESSMAGIC, spell->restart, cb);
    npc.stopAnim(spell->victimLoop);
    if(spell->kind != TimedSpellKind::Inflate) {
      npc.clearAiQueue();
      npc.aiPush(AiQueue::aiStandup());
      }
    if(!drain)
      playTransition();
    npc.mutableHandle().aivar[lastSecondSlot] = drain ? 1 : 0;
    if(drain)
      setIntRule(cb, ctx, "TEMP_SUCKENERGY_DISTTOPLAYER", distBetween(npc, hero));
    return true;
    }
  if(phase == Phase::End)
    return true;

  const int32_t seconds = int32_t(npc.stateTime() / 1000);
  const int32_t distHero = distBetween(npc, hero);
  const bool approachedHero = drain && getIntRule(cb, ctx, "TEMP_SUCKENERGY_DISTTOPLAYER", 0) >=
                                       int32_t(uint32_t(distHero) + 100u);
  if(approachedHero || seconds > getIntRule(cb, ctx, spell->duration, spell->defaultDuration)) {
    enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
    npc.clearAiQueue();
    npc.aiPush(AiQueue::aiStandup());
    if(npc.handle().guild < kGilSepHum) {
      if(cb.onDamageReaction)
        cb.onDamageReaction(npc);
      } else {
      npc.setTempAttitude(ATT_HOSTILE);
      }
    result = kLoopEnd;
    return true;
    }

  result = kLoopContinue;
  if(seconds == npc.handle().aivar[lastSecondSlot])
    return true;

  std::string_view line;
  if(spell->kind == TimedSpellKind::Inflate) {
    static constexpr float kFatness[] = {1,3,8,12,9,15,18,11,15,13,12,10,8,5,6,4,2,1,1};
    if(seconds > 0 && seconds <= int32_t(std::size(kFatness)))
      npc.setFatness(kFatness[seconds - 1]);
    switch(seconds) {
      case 5:  line = "$Aargh_1"; break;
      case 8:  line = "$Aargh_2"; break;
      case 14: line = "$Aargh_3"; break;
      default: break;
      }
    } else if(spell->kind == TimedSpellKind::Swarm) {
    switch(seconds) {
      case 2: line = "$RunAway"; break;
      case 6: line = "$Aargh_2"; break;
      case 7: line = "$Aargh_3"; break;
      case 8: line = "$Aargh_1"; break;
      default: break;
      }
    } else if(seconds == 0) {
    playTransition();
    if(cb.playEffect)
      cb.playEffect("spellFX_SuckEnergy_BloodFly", npc, hero);
    else if(auto* gs = GameServices::tryInst(); gs != nullptr && hero != nullptr) {
      if(const VisualFx* vfx = gs->loadVisualFx("spellFX_SuckEnergy_BloodFly"))
        npc.startEffect(*hero, *vfx);
      }
    }
  if(!line.empty())
    sayLine(npc, ctx.otherActor, line, false, cb);

  npc.mutableHandle().aivar[lastSecondSlot] = int32_t(npc.stateTime() / 1000);
  const int32_t hp         = npc.attribute(ATR_HITPOINTS);
  const int32_t fullDamage = getIntRule(cb, ctx, spell->damage, spell->defaultDamage);
  applyMagicDamage(npc, ctx.otherActor, hp > fullDamage ? fullDamage : hp - 1, cb);
  if(drain && hp > fullDamage && ctx.otherActor != nullptr)
    ctx.otherActor->changeAttribute(ATR_HITPOINTS, fullDamage, false);
  return true;
  }

bool RpgCombatFsmRuntime::runTimedSpellVictim(World& world, Npc& npc, std::string_view name,
                                              int& result, const Callbacks& cb) {
  const CallContext ctx = makeContextFromCallbacks(world, cb);
  for(size_t i = 0; i < std::size(kTimedSpells); ++i) {
    if(eqIgnoreCase(name, kTimedSpells[i].restart))
      return runTimedSpellRestart(world, npc, static_cast<StateKind>(size_t(StateKind::Inflate) + i), result, cb, ctx);
    }
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return false;
  return runTimedSpellVictimImpl(world, npc, kind, phase, result, cb, ctx);
  }

bool RpgCombatFsmRuntime::runHealSelfImpl(World& world, Npc& npc, Phase phase,
                                          int& result, const Callbacks& cb, const CallContext& ctx) {
  result = 0;
  if(phase == Phase::Init) {
    npc.setSenses(int32_t(SensesBit::SENSE_SEE | SensesBit::SENSE_HEAR));
    npc.setSensesRange(getIntRule(cb, ctx, "PERC_DIST_ACTIVE_MAX", 3000));
    enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
    enablePerc(world, npc, PERC_ASSESSDAMAGE, "B_ASSESSDAMAGE", cb);
    enablePerc(world, npc, PERC_ASSESSMURDER, "B_ASSESSMURDER", cb);
    enablePerc(world, npc, PERC_ASSESSTHEFT, "B_ASSESSTHEFT", cb);
    enablePerc(world, npc, PERC_ASSESSUSEMOB, "B_ASSESSUSEMOB", cb);
    enablePerc(world, npc, PERC_ASSESSENTERROOM, "B_ASSESSPORTALCOLLISION", cb);
    return true;
    }
  if(phase == Phase::End)
    return true;

  if(npc.attribute(ATR_HITPOINTS) != npc.attribute(ATR_HITPOINTSMAX)) {
    static constexpr std::string_view kPotions[] = {"ITPO_HEALTH_03", "ITPO_HEALTH_02", "ITPO_HEALTH_01"};
    for(const std::string_view potion : kPotions) {
      if(const auto id = lookupItem(world, potion, cb); id && npc.itemCount(*id) > 0) {
        npc.aiPush(AiQueue::aiUseItem(int32_t(*id)));
        result = kLoopContinue;
        return true;
        }
      }
    if(cb.registry != nullptr) {
      const int32_t missingHp = npc.attribute(ATR_HITPOINTSMAX) - npc.attribute(ATR_HITPOINTS);
      if(const auto* potArch = ItemEffectRuntime::pickBestHotkeyPotionArch(npc, "health", false, missingHp, *cb.registry);
         potArch != nullptr && npc.itemCount(potArch->runtimeId) > 0) {
        npc.aiPush(AiQueue::aiUseItem(int32_t(potArch->runtimeId)));
        result = kLoopContinue;
        return true;
        }
      }
    }
  npc.clearAiQueue();
  result = kLoopEnd;
  return true;
  }

bool RpgCombatFsmRuntime::runHealSelf(World& world, Npc& npc, std::string_view name,
                                      int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase) || kind != StateKind::HealSelf)
    return false;
  return runHealSelfImpl(world, npc, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runHumanFleeImpl(World& world, Npc& npc, Phase phase,
                                           int& result, const Callbacks& cb, const CallContext& ctx) {
  constexpr size_t kLoadedGameAivar = 65; // AIV_LOADGAME
  if(phase == Phase::Init) {
    enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
    if(cb.validateTarget)
      cb.validateTarget(npc);
    else if(ctx.otherActor != nullptr)
      npc.setTarget(ctx.otherActor);
    if(npc.handle().aivar[kLoadedGameAivar] == 0)
      sayLine(npc, ctx.otherActor, "$RUNAWAY", true, cb);
    npc.aiPush(AiQueue::aiRemoveWeapon());
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
    if(cb.applyOverlay)
      cb.applyOverlay(npc, kFleeOverlay);
    else
      npc.addOverlay(kFleeOverlay, 0);
    result = 0;
    return true;
    }
  if(phase == Phase::Loop) {
    Npc* target = npc.target() != nullptr ? npc.target() : ctx.otherActor;
    const int32_t cancelDist = getIntRule(cb, ctx, "FIGHT_DIST_CANCEL", 3500);
    if(distBetween(npc, target) > cancelDist || isNpcDown(target, cb)) {
      npc.clearAiQueue();
      result = kLoopEnd;
      } else {
      npc.aiPush(AiQueue::aiFlee());
      result = kLoopContinue;
      }
    return true;
    }
  if(cb.removeOverlay)
    cb.removeOverlay(npc, kFleeOverlay);
  else
    npc.delOverlay(kFleeOverlay);
  npc.aiPush(AiQueue::aiStandup());
  if(const ScriptFn heal = findStateFn(world, "ZS_HEALSELF"); heal.isValid())
    npc.aiPush(AiQueue::aiStartState(heal, 1, nullptr, nullptr, ""));
  result = 0;
  return true;
  }

bool RpgCombatFsmRuntime::runHumanFlee(World& world, Npc& npc, std::string_view name,
                                       int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase) || kind != StateKind::Flee)
    return false;
  return runHumanFleeImpl(world, npc, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runWatchFightImpl(World& world, Npc& npc, Phase phase,
                                            int& result, const Callbacks& cb, const CallContext& ctx) {
  const auto& slots = world.contentRegistry().rules().aivarSlots;
  const size_t kInPositionAivar = AivarSlotsDef::clampSlot(slots.positionStage, 19); // AIV_TAPOSITION
  constexpr size_t kLastTurnAivar   = 68; // AIV_STATETIME
  Npc* other  = ctx.otherActor;
  Npc* victim = ctx.victimActor;

  auto guildOf = [](const Npc* a) -> int32_t {
    return a != nullptr ? int32_t(a->guild()) : 0;
    };
  auto isInState = [&](const Npc* a, ScriptFn fn) -> bool {
    return a != nullptr && fn.isValid() && a->currentState() == fn;
    };

  if(phase == Phase::Init) {
    enablePerc(world, npc, PERC_ASSESSDEFEAT, "B_ASSESSDEFEAT", cb);
    enablePerc(world, npc, PERC_ASSESSOTHERSDAMAGE, "B_CHEERFIGHT", cb);
    if(cb.setPerceptionPreset)
      cb.setPerceptionPreset(npc, false);
    else
      RpgPerceptionRuntime::applyPreset(world, npc, PerceptionPreset::Minimal, cb.rules);
    npc.aiPush(AiQueue::aiStandup());
    if(victim != nullptr)
      npc.aiPush(AiQueue::aiTurnToNpc(victim));
    npc.aiPush(AiQueue::aiRemoveWeapon());

    const int32_t sep  = getIntRule(cb, ctx, "GIL_SEPERATOR_HUM", kGilSepHum);
    const int32_t dist = getIntRule(cb, ctx, "PERC_DIST_INTERMEDIAT", 1000);
    const ScriptFn uncFn = findStateFn(world, "ZS_UNCONSCIOUS");
    if(guildOf(victim) < sep && guildOf(other) < sep &&
       !isInState(victim, uncFn) && !isInState(other, uncFn) &&
       (distBetween(npc, victim) < dist || distBetween(npc, other) < dist)) {
      const bool tough = checkToughGuy(npc, cb);
      sayLine(npc, other, tough ? "$THERESAFIGHT" : "$OHMYGODITSAFIGHT", false, cb);
      }
    npc.setAivar(kInPositionAivar, getIntRule(cb, ctx, "NOTINPOS", 0));
    if(npc.handle().aivar[kLastTurnAivar] != 0)
      npc.mutableHandle().aivar[kLastTurnAivar] = 0;
    result = 0;
    return true;
    }

  if(phase == Phase::Loop) {
    const int32_t outerRange = getIntRule(cb, ctx, "WATCHFIGHT_DIST_MAX", 1500);
    if(distBetween(npc, victim) > outerRange && distBetween(npc, other) > outerRange) {
      npc.clearAiQueue();
      result = kLoopEnd;
      return true;
      }
    const ScriptFn reactFn = findStateFn(world, "ZS_REACTTODAMAGE");
    const ScriptFn atkFn   = findStateFn(world, "ZS_ATTACK");
    const ScriptFn deadFn  = findStateFn(world, "ZS_DEAD");
    const ScriptFn uncFn   = findStateFn(world, "ZS_UNCONSCIOUS");
    auto stillFighting = [&](const Npc* a) { return isInState(a, reactFn) || isInState(a, atkFn); };
    auto downActor     = [&](const Npc* a) { return isInState(a, deadFn) || isInState(a, uncFn); };

    const int32_t sec = int32_t(npc.stateTime() / 1000);
    if(sec > 0 && !stillFighting(victim) && !stillFighting(other)) {
      if((downActor(victim) || downActor(other)) && npc.aivar(kInPositionAivar) == getIntRule(cb, ctx, "NOTINPOS", 0)) {
        npc.setAivar(kInPositionAivar, getIntRule(cb, ctx, "ISINPOS", 1));
        result = kLoopContinue;
        } else {
        npc.clearAiQueue();
        result = kLoopEnd;
        }
      return true;
      }
    (void)checkToughGuy(npc, cb);
    const int32_t innerRange = getIntRule(cb, ctx, "WATCHFIGHT_DIST_MIN", 300);
    if(distBetween(npc, victim) <= innerRange || distBetween(npc, other) <= innerRange) {
      npc.clearAiQueue();
      const bool otherIsCloser = distBetween(npc, other) <= distBetween(npc, victim);
      if(Npc* turnTarget = otherIsCloser ? victim : other)
        npc.aiPush(AiQueue::aiTurnToNpc(turnTarget));
      npc.aiPush(AiQueue::aiDodge());
      } else if(sec != npc.handle().aivar[kLastTurnAivar]) {
      const bool otherIsCloser = distBetween(npc, other) <= distBetween(npc, victim);
      if(Npc* turnTarget = otherIsCloser ? other : victim)
        npc.aiPush(AiQueue::aiTurnToNpc(turnTarget));
      npc.mutableHandle().aivar[kLastTurnAivar] = sec;
      }
    result = kLoopContinue;
    return true;
    }

  result = 0;
  return true;
  }

bool RpgCombatFsmRuntime::runWatchFight(World& world, Npc& npc, std::string_view name,
                                        int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase) || kind != StateKind::WatchFight)
    return false;
  return runWatchFightImpl(world, npc, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runHumanLifecycleAndCombatImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                                         int& result, const Callbacks& cb, const CallContext& ctx) {
  result = 0;

  auto awardVictoryXpOnce = [&]() {
    const auto& slots = world.contentRegistry().rules().aivarSlots;
    const size_t kPartyMemberAivar        = AivarSlotsDef::clampSlot(slots.partyMember, 15);
    constexpr size_t kVictoryXpGivenAivar = 16;
    if(npc.handle().aivar[kVictoryXpGivenAivar] != 0 || ctx.otherActor == nullptr)
      return;
    const bool playerOrAlly = ctx.otherActor->isPlayer() || ctx.otherActor->handle().aivar[kPartyMemberAivar] == 1;
    if(!playerOrAlly)
      return;
    Npc* hero = ctx.heroActor != nullptr ? ctx.heroActor : world.player();
    if(hero == nullptr)
      hero = ctx.otherActor->isPlayer() ? ctx.otherActor : nullptr;
    if(hero == nullptr)
      return;
    int32_t xpPerLvl = 0;
    if(cb.registry != nullptr && cb.registry->isFrozen() && cb.registry->hasCustomRules() && cb.rules != nullptr)
      xpPerLvl = cb.rules->progression.xpPerVictory;
    else
      xpPerLvl = getIntRule(cb, ctx, "XP_PER_VICTORY", cb.rules != nullptr ? cb.rules->progression.xpPerVictory : 10);
    if(xpPerLvl > 0) {
      static const RulesDef kDefaultRules{};
      const RulesDef& activeRules = cb.rules != nullptr ? *cb.rules : kDefaultRules;
      const int32_t xp = std::max<int32_t>(1, npc.level()) * xpPerLvl;
      RpgProgression::applyLevelUpG2(activeRules, *hero, xp, cb.levelUpFn);
      }
    npc.mutableHandle().aivar[kVictoryXpGivenAivar] = 1;
    };

  switch(kind) {
    case StateKind::Dead:
      if(phase == Phase::Init) {
        RpgPerceptionRuntime::clearPerceptions(npc);
        bool settled = false;
        if(cb.settleInventory) {
          cb.settleInventory(npc, true);
          settled = true;
          } else if(cb.settleInventoryWithOther) {
          settled = cb.settleInventoryWithOther(npc, ctx.otherActor, true);
          }
        if(!settled && cb.registry != nullptr) {
          RpgTrophyRuntime::MatchContext tctx;
          tctx.selfActor = &npc;
          if(ctx.bridge != nullptr) {
            tctx.intConstant = [br = ctx.bridge](std::string_view s) { return br->getInt(s); };
            }
          RpgTrophyRuntime::applyDeathTrophies(npc, *cb.registry, cb.randFn, tctx);
          }
        awardVictoryXpOnce();
        } else if(phase == Phase::Loop) {
        result = kLoopContinue;
        }
      return true;

    case StateKind::Unconscious:
      if(phase == Phase::Init) {
        RpgPerceptionRuntime::clearPerceptions(npc);
        enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
        if(cb.settleInventory)
          cb.settleInventory(npc, false);
        else if(cb.settleInventoryWithOther)
          (void)cb.settleInventoryWithOther(npc, ctx.otherActor, false);
        awardVictoryXpOnce();
        npc.setStateTime(0);
        } else if(phase == Phase::Loop) {
        const int32_t wakeSec = getIntRule(cb, ctx, "HAI_TIME_UNCONSCIOUS", 20);
        result = (int32_t(npc.stateTime() / 1000) >= wakeSec) ? kLoopEnd : kLoopContinue;
        } else {
        npc.aiPush(AiQueue::aiStandup());
        if(const ScriptFn heal = findStateFn(world, "ZS_HEALSELF"); heal.isValid())
          npc.aiPush(AiQueue::aiStartState(heal, 1, nullptr, nullptr, ""));
        }
      return true;

    case StateKind::Attack:
      if(phase == Phase::Init) {
        RpgPerceptionRuntime::applyPreset(world, npc, PerceptionPreset::Combat, cb.rules);
        if(ctx.otherActor != nullptr)
          npc.setTarget(ctx.otherActor);
        npc.aiPush(AiQueue::aiStandup());
        npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
        selectCombatWeapon(world, npc, npc.target() != nullptr ? npc.target() : ctx.otherActor, cb, ctx);
        } else if(phase == Phase::Loop) {
        Npc* target = npc.target() != nullptr ? npc.target() : ctx.otherActor;
        const int32_t cancelDist = getIntRule(cb, ctx, "FIGHT_DIST_CANCEL", 3500);
        if(target == nullptr || target->isDown() || distBetween(npc, target) > cancelDist) {
          npc.clearAiQueue();
          result = kLoopEnd;
          return true;
          }
        replenishCombatAmmo(world, npc);
        selectCombatWeapon(world, npc, target, cb, ctx);
        npc.aiPush(AiQueue::aiAttack());
        result = kLoopContinue;
        } else {
        Npc* target = npc.target() != nullptr ? npc.target() : ctx.otherActor;
        if(target != nullptr && hasAttackReasonToKill(npc, cb, ctx) && target->isUnconscious())
          queueFinishingMove(world, npc, *target);
        npc.aiPush(AiQueue::aiRemoveWeapon());
        if(npc.attribute(ATR_HITPOINTS) < npc.attribute(ATR_HITPOINTSMAX)) {
          if(const ScriptFn heal = findStateFn(world, "ZS_HEALSELF"); heal.isValid())
            npc.aiPush(AiQueue::aiStartState(heal, 1, nullptr, nullptr, ""));
          }
        }
      return true;

    case StateKind::ReactToDamage:
    case StateKind::ReactToWeapon:
    case StateKind::ObservePlayer:
    case StateKind::ClearRoom:
    case StateKind::CommentFakeGuild:
      if(phase == Phase::Init) {
        RpgPerceptionRuntime::applyPreset(world, npc, PerceptionPreset::Normal, cb.rules);
        npc.aiPush(AiQueue::aiStandup());
        if(ctx.otherActor != nullptr)
          npc.aiPush(AiQueue::aiTurnToNpc(ctx.otherActor));
        if(kind == StateKind::ReactToWeapon)
          sayLine(npc, ctx.otherActor, "$PUTTHATWEAPONAWAY", false, cb);
        else if(kind == StateKind::ClearRoom)
          sayLine(npc, ctx.otherActor, "$GETOUTOFHERE", false, cb);
        } else if(phase == Phase::Loop) {
        const int32_t timeout = (kind == StateKind::ReactToWeapon || kind == StateKind::ClearRoom) ? 4 : 2;
        if(kind == StateKind::ReactToWeapon &&
           (ctx.otherActor == nullptr || ctx.otherActor->weaponState() == WeaponState::NoWeapon)) {
          result = kLoopEnd;
          return true;
          }
        if(kind == StateKind::ClearRoom &&
           (ctx.otherActor == nullptr || !RpgPerceptionRuntime::isRoomIntrusion(world, npc, *ctx.otherActor, cb.guilds))) {
          result = kLoopEnd;
          return true;
          }
        if(int32_t(npc.stateTime() / 1000) >= timeout) {
          const bool shouldEscalate =
              (kind == StateKind::ClearRoom && ctx.otherActor != nullptr &&
               !ctx.otherActor->isDown() &&
               RpgPerceptionRuntime::isRoomIntrusion(world, npc, *ctx.otherActor, cb.guilds) &&
               distBetween(npc, ctx.otherActor) <= 600) ||
              (kind == StateKind::ReactToWeapon && ctx.otherActor != nullptr &&
               !ctx.otherActor->isDown() && ctx.otherActor->weaponState() != WeaponState::NoWeapon &&
               distBetween(npc, ctx.otherActor) <= 600);
          if(shouldEscalate) {
            if(const ScriptFn atk = findStateFn(world, "ZS_ATTACK"); atk.isValid())
              npc.aiPush(AiQueue::aiStartState(atk, 0, ctx.otherActor, nullptr, ""));
            }
          result = kLoopEnd;
          } else {
          result = kLoopContinue;
          }
        }
      return true;

    case StateKind::RansackBody:
    case StateKind::GetMeat:
      if(phase == Phase::Init) {
        if(ctx.otherActor != nullptr)
          npc.aiPush(AiQueue::aiGoToNpc(ctx.otherActor));
        npc.aiPush(AiQueue::aiPlayAnim("T_PLUNDER"));
        } else if(phase == Phase::Loop) {
        result = int32_t(npc.stateTime() / 1000) >= 2 ? kLoopEnd : kLoopContinue;
        }
      return true;

    case StateKind::Talk:
      if(phase == Phase::Init) {
        if(ctx.otherActor != nullptr) {
          npc.aiPush(AiQueue::aiTurnToNpc(ctx.otherActor));
          npc.aiPush(AiQueue::aiProcessInfo(*ctx.otherActor));
          }
        } else if(phase == Phase::Loop) {
        result = kLoopEnd;
        }
      return true;

    default:
      return false;
    }
  }

bool RpgCombatFsmRuntime::runHumanLifecycleAndCombat(World& world, Npc& npc, std::string_view name,
                                                     int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return false;
  return runHumanLifecycleAndCombatImpl(world, npc, kind, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runShrinkStateImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                             int& result, const Callbacks& cb, const CallContext& ctx) {
  (void)cb;
  if(kind != StateKind::MagicShrink && kind != StateKind::MagicShrunk)
    return false;

  constexpr size_t kShrinkStageAivar = 42; // AIV_MM_ShrinkState
  result = kLoopContinue;

  if(kind == StateKind::MagicShrunk) {
    if(phase == Phase::Init) {
      Npc* hero = ctx.heroActor != nullptr ? ctx.heroActor : world.player();
      if(hero != nullptr)
        npc.setTarget(hero);
      } else if(phase == Phase::Loop) {
      npc.aiPush(AiQueue::aiFlee());
      }
    return true;
    }

  if(phase == Phase::End)
    return true;

  auto& record = npc.mutableHandle();
  auto& stage  = record.aivar[kShrinkStageAivar];
  if(phase == Phase::Init) {
    if(npc.hasStateFlag(BS_FLAG_INTERRUPTABLE))
      npc.aiPush(AiQueue::aiStandupQuick());
    else
      npc.aiPush(AiQueue::aiStandup());
    stage = 0;
    return true;
    }

  static constexpr float kScale[] = {
    0.90f, 0.85f, 0.80f, 0.75f, 0.70f, 0.65f, 0.60f, 0.55f, 0.50f, 0.45f, 0.40f, 0.35f, 0.30f
    };
  if(stage >= 0 && stage < int32_t(std::size(kScale))) {
    const float v = kScale[stage];
    npc.setScale(v, v, v);
    ++stage;
    } else if(stage == 13) {
    for(const Attribute attr : {ATR_HITPOINTS, ATR_HITPOINTSMAX, ATR_STRENGTH})
      npc.changeAttribute(attr, -(record.attribute[attr] * 9 / 10), false);
    record.protection[PROT_BLUNT] /= 10;
    record.protection[PROT_EDGE]  /= 10;
    record.protection[PROT_FIRE]  /= 10;
    record.protection[PROT_FLY]    = 0;
    record.protection[PROT_MAGIC] /= 10;
    record.protection[PROT_POINT] /= 10;
    stage = 14;
    } else if(stage == 14) {
    const ScriptFn shrunk = findStateFn(world, "ZS_MAGICSHRUNK");
    npc.clearAiQueue();
    if(shrunk.isValid()) {
      record.start_aistate = int32_t(shrunk.ptr);
      npc.aiPush(AiQueue::aiStartState(shrunk, 1, nullptr, nullptr, ""));
      }
    result = kLoopEnd;
    return true;
    }
  npc.aiPush(AiQueue::aiWait(380));
  return true;
  }

bool RpgCombatFsmRuntime::runShrinkState(World& world, Npc& npc, std::string_view name,
                                         int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return false;
  return runShrinkStateImpl(world, npc, kind, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runMagicHurtStateImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                                int& result, const Callbacks& cb, const CallContext& ctx) {
  if(kind != StateKind::MagicBurn && kind != StateKind::MagicBurnShort &&
     kind != StateKind::Pyro && kind != StateKind::Zapped)
    return false;
  static constexpr struct StateSpec {
    std::string_view stop, restart;
    int32_t          damage;
    } kStates[4] = {
    {"B_STOPMAGICBURN",      "B_RESTARTBURN",      1},
    {"B_STOPMAGICBURNSHORT", "B_RESTARTBURNSHORT", 1},
    {"B_STOPPYRO",           "",                  20},
    {"B_STOPZAPPED",         "",                   2},
    };
  static_assert(size_t(StateKind::MagicBurnShort) == size_t(StateKind::MagicBurn) + 1u);
  static_assert(size_t(StateKind::Pyro) == size_t(StateKind::MagicBurn) + 2u);
  static_assert(size_t(StateKind::Zapped) == size_t(StateKind::MagicBurn) + 3u);

  const auto& state    = kStates[size_t(kind) - size_t(StateKind::MagicBurn)];
  const bool shortBurn = (kind == StateKind::MagicBurnShort);
  const bool burns     = !state.restart.empty();
  auto stand = [&] {
    npc.clearAiQueue();
    npc.aiPush(AiQueue::aiStandup());
    };
  result = kLoopContinue;
  if(phase == Phase::End) {
    if(shortBurn)
      stand();
    return true;
    }

  const bool human = (npc.handle().guild < kGilSepHum);
  if(phase == Phase::Init) {
    enablePerc(world, npc, PERC_ASSESSSTOPMAGIC, state.stop, cb);
    if(npc.hasStateFlag(BS_FLAG_INTERRUPTABLE))
      npc.aiPush(AiQueue::aiStandupQuick());
    else
      npc.aiPush(AiQueue::aiStandup());
    if(shortBurn && human)
      npc.playAnimByName("S_FIRE_VICTIM", BS_NONE);
    else if(!burns && human)
      npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_LIGHTNING_VICTIM"));
    return true;
    }

  if(burns)
    enablePerc(world, npc, PERC_ASSESSMAGIC, state.restart, cb);
  const int32_t seconds   = int32_t(npc.stateTime() / 1000);
  const bool    damageDue = burns ? (seconds == 1) : (seconds >= 1);
  if(damageDue) {
    npc.setStateTime(0);
    applyMagicDamage(npc, ctx.otherActor, state.damage, cb);
    } else if(shortBurn && human) {
    npc.playAnimByName("S_FIRE_VICTIM", BS_NONE);
    }

  if((shortBurn && damageDue) || ((burns || damageDue) && npc.attribute(ATR_HITPOINTS) <= 0)) {
    stand();
    result = kLoopEnd;
    }
  return true;
  }

bool RpgCombatFsmRuntime::runMagicHurtState(World& world, Npc& npc, std::string_view name,
                                            int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return false;
  return runMagicHurtStateImpl(world, npc, kind, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

bool RpgCombatFsmRuntime::runMonsterCombatImpl(World& world, Npc& npc, StateKind kind, Phase phase,
                                               int& result, const Callbacks& cb, const CallContext& ctx) {
  result = 0;

  switch(kind) {
    case StateKind::MmAttack:
      if(phase == Phase::Init) {
        RpgPerceptionRuntime::applyPreset(world, npc, PerceptionPreset::Combat, cb.rules);
        if(ctx.otherActor != nullptr)
          npc.setTarget(ctx.otherActor);
        npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
        } else if(phase == Phase::Loop) {
        Npc* target = npc.target() != nullptr ? npc.target() : ctx.otherActor;
        const int32_t cancelDist = getIntRule(cb, ctx, "FIGHT_DIST_CANCEL", 3500);
        if(target == nullptr || target->isDown() || distBetween(npc, target) > cancelDist) {
          npc.clearAiQueue();
          result = kLoopEnd;
          return true;
          }
        replenishCombatAmmo(world, npc);
        selectCombatWeapon(world, npc, target, cb, ctx);
        npc.aiPush(AiQueue::aiAttack());
        result = kLoopContinue;
        }
      return true;

    case StateKind::MmThreatenEnemy:
      if(phase == Phase::Init) {
        npc.setPerceptionTime(2000);
        enablePerc(world, npc, PERC_ASSESSBODY,         "B_MM_ASSESSBODY",         cb);
        enablePerc(world, npc, PERC_ASSESSMAGIC,        "B_ASSESSMAGIC",           cb);
        enablePerc(world, npc, PERC_ASSESSDAMAGE,       "B_MM_ASSESSDAMAGE",       cb);
        enablePerc(world, npc, PERC_ASSESSOTHERSDAMAGE, "B_MM_ASSESSOTHERSDAMAGE", cb);
        enablePerc(world, npc, PERC_ASSESSMURDER,       "B_MM_ASSESSOTHERSDAMAGE", cb);
        npc.aiPush(AiQueue::aiStandup());
        if(ctx.otherActor != nullptr)
          world.sendPassivePerc(npc, *ctx.otherActor, npc, PERC_ASSESSWARN);
        } else if(phase == Phase::Loop) {
        const int32_t maxActive  = cb.getRuleInt ? cb.getRuleInt("PERC_DIST_MONSTER_ACTIVE_MAX") : 1500;
        const int32_t atkRange   = cb.getRuleInt ? cb.getRuleInt("FIGHT_DIST_MONSTER_ATTACKRANGE") : 400;
        const int32_t threatTime = cb.getRuleInt ? cb.getRuleInt("MONSTER_THREATEN_TIME") : 4;
        const int32_t dist = distBetween(npc, ctx.otherActor);
        if(ctx.otherActor == nullptr || ctx.otherActor->isDown() || dist > (maxActive > 0 ? maxActive : 1500)) {
          npc.clearAiQueue();
          result = kLoopEnd;
          return true;
          }
        if(dist <= (atkRange > 0 ? atkRange : 400) ||
           int32_t(npc.stateTime() / 1000) >= (threatTime > 0 ? threatTime : 4)) {
          npc.clearAiQueue();
          npc.setTarget(ctx.otherActor);
          if(const ScriptFn atk = findStateFn(world, "ZS_MM_ATTACK"); atk.isValid())
            npc.aiPush(AiQueue::aiStartState(atk, 0, ctx.otherActor, nullptr, ""));
          result = kLoopEnd;
          return true;
          }
        npc.aiPush(AiQueue::aiTurnToNpc(ctx.otherActor));
        npc.aiPush(AiQueue::aiPlayAnim("T_WARN"));
        result = kLoopContinue;
        }
      return true;

    case StateKind::MmFlee:
      if(phase == Phase::Init) {
        if(ctx.otherActor != nullptr)
          npc.setTarget(ctx.otherActor);
        npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
        } else if(phase == Phase::Loop) {
        Npc* target = npc.target() != nullptr ? npc.target() : ctx.otherActor;
        if(target == nullptr || target->isDown() || distBetween(npc, target) > 2500) {
          npc.clearAiQueue();
          result = kLoopEnd;
          return true;
          }
        npc.aiPush(AiQueue::aiFlee());
        result = kLoopContinue;
        }
      return true;

    case StateKind::MmHunt:
      if(phase == Phase::Init) {
        if(ctx.otherActor != nullptr)
          npc.setTarget(ctx.otherActor);
        npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
        } else if(phase == Phase::Loop) {
        Npc* target = npc.target() != nullptr ? npc.target() : ctx.otherActor;
        if(target == nullptr || target->isDown() || distBetween(npc, target) > 3000) {
          result = kLoopEnd;
          return true;
          }
        npc.aiPush(AiQueue::aiAttack());
        result = kLoopContinue;
        }
      return true;

    case StateKind::MmEatBody:
      if(phase == Phase::Init) {
        if(ctx.otherActor != nullptr)
          npc.aiPush(AiQueue::aiGoToNpc(ctx.otherActor));
        npc.aiPush(AiQueue::aiPlayAnim("T_EAT"));
        } else if(phase == Phase::Loop) {
        result = int32_t(npc.stateTime() / 1000) >= 6 ? kLoopEnd : kLoopContinue;
        }
      return true;

    default:
      return false;
    }
  }

bool RpgCombatFsmRuntime::runMonsterCombat(World& world, Npc& npc, std::string_view name,
                                           int& result, const Callbacks& cb) {
  StateKind kind = StateKind::Invalid;
  Phase     phase = Phase::Init;
  if(!parsePhaseName(name, kind, phase))
    return false;
  return runMonsterCombatImpl(world, npc, kind, phase, result, cb, makeContextFromCallbacks(world, cb));
  }

} // namespace modkit
