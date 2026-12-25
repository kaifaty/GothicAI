#include "rpg_combat_fsm.h"

#include "game/npcactivityhost.h"
#include "gameservices.h"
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
using detail::hasBodyState;
using detail::rollRng;
using detail::toUpperAscii;

constexpr int32_t kLoopContinue = 0;
constexpr int32_t kLoopEnd      = 1;
constexpr int32_t kGilSepHum    = 16; // GIL_SEPERATOR_HUM
constexpr int32_t kGilFireGolem = 40; // GIL_FIREGOLEM
constexpr int32_t kGilIceGolem  = 41; // GIL_ICEGOLEM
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

int32_t getIntRule(const RpgCombatFsmRuntime::Callbacks& cb, std::string_view key, int32_t fallback) {
  if(cb.getRuleInt)
    return cb.getRuleInt(key);
  if(cb.bridge != nullptr) {
    if(const auto v = cb.bridge->getInt(key); v.has_value())
      return *v;
    }
  return fallback;
  }

void setIntRule(const RpgCombatFsmRuntime::Callbacks& cb, std::string_view key, int32_t val) {
  if(cb.setRuleInt)
    cb.setRuleInt(key, val);
  else if(cb.bridge != nullptr)
    cb.bridge->setInt(key, val);
  }

void enablePerc(World& world, Npc& npc, PercType p, std::string_view fnName, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(cb.enablePerc) {
    cb.enablePerc(npc, p, fnName);
    return;
    }
  ScriptFn fn = world.rules().findFunction(fnName);
  if(!fn.isValid())
    fn = RpgPerceptionRuntime::findFunction(fnName);
  if(fn.isValid())
    npc.setPerceptionEnable(p, fn.ptr);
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

int32_t humanGuildSeparator(const World& world, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(const auto* mh = world.modHost(); mh != nullptr && mh->registry() != nullptr &&
     mh->registry()->rules().guildEcology.hasConfig)
    return mh->registry()->rules().guildEcology.humanSeparator;
  return getIntRule(cb, "GIL_SEPERATOR_HUM", kGilSepHum);
  }

bool hasEcologyGuild(const World& world, int32_t guild,
                     const std::vector<int32_t> GuildEcologyDef::*member, int32_t fallbackGuild) {
  if(const auto* mh = world.modHost(); mh != nullptr && mh->registry() != nullptr &&
     mh->registry()->rules().guildEcology.hasConfig) {
    const auto& vec = mh->registry()->rules().guildEcology.*member;
    return std::find(vec.begin(), vec.end(), guild) != vec.end();
    }
  return guild == fallbackGuild;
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
  return npc.handlePtr() && npc.handlePtr()->aivar[sTough] == 1;
  }

bool hasAttackReasonToKill(const Npc& npc, const RpgCombatFsmRuntime::Callbacks& cb) {
  const auto h = npc.handlePtr();
  const auto& slots = npc.world().contentRegistry().rules().aivarSlots;
  const size_t sAr  = AivarSlotsDef::clampSlot(slots.attackReason, 9);
  const int32_t reason = h != nullptr ? h->aivar[sAr] : 0; // AIV_ATTACKREASON
  auto ruleEq = [&](std::string_view key, int32_t fallback) {
    return reason == getIntRule(cb, key, fallback);
    };
  return ruleEq("AR_GUARDCALLEDTOKILL", 3) || ruleEq("AR_GUARDSTOPSINTRUDER", 13) ||
         ruleEq("AR_HUMANMURDEREDHUMAN", 6) || ruleEq("AR_GUILDENEMY", 7) ||
         ruleEq("AR_KILL", 17);
  }

bool isEvilTarget(const World& world, const Npc* target, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(target == nullptr)
    return false;
  const int32_t gil = int32_t(target->guild());
  if(world.guildTraits().has(uint32_t(gil), GuildTraits::Undead))
    return true;
  const auto& slots = world.contentRegistry().rules().aivarSlots;
  const size_t sSpecies = AivarSlotsDef::clampSlot(slots.speciesId, 43);
  if(const auto th = target->handlePtr(); th != nullptr && th->aivar[sSpecies] == getIntRule(cb, "ID_TROLL_BLACK", 43))
    return true;
  if(const auto* mh = world.modHost(); mh != nullptr && mh->registry() != nullptr &&
     mh->registry()->rules().guildEcology.hasConfig) {
    const auto& evil = mh->registry()->rules().guildEcology.evilGuilds;
    return std::find(evil.begin(), evil.end(), gil) != evil.end();
    }
  auto gilEq = [&](std::string_view key, int32_t fallback) {
    return gil == getIntRule(cb, key, fallback);
    };
  return gilEq("GIL_SUMMONED_DEMON", 44) || gilEq("GIL_DEMON", 43) ||
         gilEq("GIL_DRACONIAN", 62) || gilEq("GIL_ORC", 59) ||
         gilEq("GIL_DRAGON", 47) || gilEq("GIL_DMT", 11);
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

bool chooseCombatSpell(World& world, Npc& npc, Npc* target, const RpgCombatFsmRuntime::Callbacks& cb) {
  const auto& slots              = world.contentRegistry().rules().aivarSlots;
  const size_t kSelectionAivar   = AivarSlotsDef::clampSlot(slots.selectSpell, 20); // AIV_SELECTSPELL
  const size_t kSpeciesAivar     = AivarSlotsDef::clampSlot(slots.speciesId, 43);   // AIV_MM_REAL_ID
  const size_t kMagicUserAivar   = AivarSlotsDef::clampSlot(slots.magicUser, 51);   // AIV_MAGICUSER

  auto ruleInt = [&](std::string_view key, int32_t def = 0) {
    return getIntRule(cb, key, def);
    };
  auto grant = [&](std::initializer_list<std::string_view> items) {
    for(const std::string_view itemName : items) {
      if(const auto id = world.rules().findItemInstance(itemName); id && npc.itemCount(*id) == 0)
        npc.addItem(*id, 1);
      }
    };
  auto ready = [&](std::string_view spellKey, std::string_view costKey) {
    return readyCombatSpell(npc, ruleInt(spellKey, 0), ruleInt(costKey, 0));
    };
  auto targetFrozen = [&]() {
    const ScriptFn freezeFn = findStateFn(world, "ZS_MAGICFREEZE");
    return target != nullptr && freezeFn.isValid() && target->currentState() == freezeFn;
    };

  auto& h = npc.handle();
  const int32_t guild      = int32_t(h.guild);
  const int32_t otherGuild = target != nullptr ? int32_t(target->guild()) : 0;
  const int32_t sepHum     = ruleInt("GIL_SEPERATOR_HUM", kGilSepHum);
  const int32_t gilKdf     = ruleInt("GIL_KDF", 4);
  const int32_t gilDmt     = ruleInt("GIL_DMT", 11);
  const int32_t gilPal     = ruleInt("GIL_PAL", 1);
  const int32_t gilSkelMag = ruleInt("GIL_SKELETON_MAGE", 33);
  const int32_t gilIceGol  = ruleInt("GIL_ICEGOLEM", kGilIceGolem);
  const int32_t gilFireGol = ruleInt("GIL_FIREGOLEM", kGilFireGolem);
  const bool    magic      = (h.aivar[kMagicUserAivar] == ruleInt("MAGIC_ALWAYS", 1));
  const bool    isPlayer   = (target != nullptr && target->isPlayer());

  if(otherGuild < sepHum && isPlayer && h.type == NpcType::G2_FRIEND) {
    if(!magic && guild != gilKdf)
      return false;
    grant({"ITRU_SLEEP"});
    return ready("SPL_SLEEP", "SPL_COST_SLEEP");
    }

  if(magic && guild == gilDmt) {
    grant({"ITRU_INSTANTFIREBALL", "ITRU_DEATHBOLT", "ITRU_DEATHBALL", "ITRU_FIRERAIN",
           "ITRU_THUNDERSTORM", "ITRU_LIGHTNINGFLASH", "ITRU_FIRESTORM", "ITRU_SKULL"});
    if(world.rules().symbolName(npc.instanceSymbol()) == "DMT_1299_OBERDEMENTOR_DI")
      return ready("SPL_SKULL", "SPL_COST_SKULL");
    if(drawingSpellId(npc) != 0)
      return true;
    auto& ordinal = h.aivar[kSelectionAivar];
    if(ordinal <= 0) {
      const int32_t roll = cb.randFn ? int32_t(cb.randFn(10, &npc)) : 0;
      ordinal += roll;
      }
    if(ordinal < 10) {
      const int32_t chapter = ruleInt("KAPITEL", 1);
      if(chapter <= 3)
        return ready("SPL_INSTANTFIREBALL", "SPL_COST_INSTANTFIREBALL");
      if(chapter <= 4)
        return ready("SPL_DEATHBOLT", "SPL_COST_DEATHBOLT");
      return ready("SPL_DEATHBALL", "SPL_COST_DEATHBALL");
      }
    if(ordinal == 10) {
      ordinal = 11;
      const int32_t roll = cb.randFn ? int32_t(cb.randFn(100, &npc)) : 50;
      if(roll <= 2)
        return ready("SPL_FIRERAIN", "SPL_COST_FIRERAIN");
      if(roll <= 5)
        return ready("SPL_THUNDERSTORM", "SPL_COST_THUNDERSTORM");
      if(roll <= 10)
        return ready("SPL_LIGHTNINGFLASH", "SPL_COST_LIGHTNINGFLASH");
      return ready("SPL_FIRESTORM", "SPL_COST_FIRESTORM");
      }
    if(ordinal == 12)
      ordinal = 0;
    return true;
    }

  if(magic || guild == gilKdf) {
    grant({"ITRU_CONCUSSIONBOLT", "ITRU_INSTANTFIREBALL", "ITRU_DEATHBALL", "ITRU_FULLHEAL"});
    if(h.attribute[ATR_HITPOINTS] < 100)
      return ready("SPL_FULLHEAL", "SPL_COST_FULLHEAL");
    if(!hasAttackReasonToKill(npc, cb))
      return ready("SPL_CONCUSSIONBOLT", "SPL_COST_CONCUSSIONBOLT");
    const bool isRaven = (target != nullptr && world.rules().symbolName(target->instanceSymbol()) == "RAVEN");
    const bool immortal = (int32_t(h.flags) == ruleInt("NPC_FLAG_IMMORTAL", 2));
    if(isRaven || immortal)
      return ready("SPL_DEATHBALL", "SPL_COST_DEATHBALL");
    return ready("SPL_INSTANTFIREBALL", "SPL_COST_INSTANTFIREBALL");
    }

  if(guild == gilPal) {
    if(int32_t(h.fight_tactic) == ruleInt("FAI_NAILED", -1))
      return false;
    grant({"ITRU_PALHOLYBOLT"});
    return isEvilTarget(world, target, cb) && distBetween(npc, target) > ruleInt("FIGHT_DIST_MELEE", 600) &&
           ready("SPL_PALHOLYBOLT", "SPL_COST_PALHOLYBOLT");
    }

  if(guild == gilSkelMag) {
    grant({"ITRU_SUMSKEL", "ITRU_ICECUBE", "ITRU_ICEBOLT"});
    auto& ordinal = h.aivar[kSelectionAivar];
    if(ordinal >= 6)
      ordinal = 1;
    if(ordinal == 0 && !targetFrozen())
      return ready("SPL_ICECUBE", "SPL_COST_ICECUBE");
    if(ordinal == 1)
      return ready("SPL_SUMMONSKELETON", "SPL_COST_SUMMONSKELETON");
    return ready("SPL_ICEBOLT", "SPL_COST_ICEBOLT");
    }

  if(guild == gilIceGol) {
    grant({"ITRU_ICECUBE"});
    return !targetFrozen() && distBetween(npc, target) >= ruleInt("FIGHT_DIST_MELEE", 600) &&
           ready("SPL_ICECUBE", "SPL_COST_ICECUBE");
    }

  if(guild == gilFireGol) {
    grant({"ITRU_INSTANTFIREBALL"});
    return distBetween(npc, target) > ruleInt("FIGHT_DIST_MELEE", 600) &&
           ready("SPL_INSTANTFIREBALL", "SPL_COST_INSTANTFIREBALL");
    }

  const int32_t kind = h.aivar[kSpeciesAivar];
  const int32_t dragonMagicDist = ruleInt("FIGHT_DIST_DRAGON_MAGIC", 700);
  if(kind > 0 &&
     (kind == ruleInt("ID_DRAGON_SWAMP", -1) || kind == ruleInt("ID_DRAGON_ROCK", -1) ||
      kind == ruleInt("ID_DRAGON_FIRE", -1)  || kind == ruleInt("ID_DRAGON_ICE", -1))) {
    grant({"ITRU_INSTANTFIREBALL"});
    return distBetween(npc, target) > dragonMagicDist &&
           ready("SPL_INSTANTFIREBALL", "SPL_COST_INSTANTFIREBALL");
    }
  if(kind > 0 && kind == ruleInt("ID_DRAGON_UNDEAD", -1)) {
    npc.clearAiQueue();
    grant({"ITRU_DEATHBALL"});
    return distBetween(npc, target) > dragonMagicDist &&
           ready("SPL_DEATHBALL", "SPL_COST_DEATHBALL");
    }
  if(kind > 0 && kind == ruleInt("ID_ORCSHAMAN", -1)) {
    grant({"ITRU_INSTANTFIREBALL"});
    return distBetween(npc, target) > ruleInt("FIGHT_DIST_MELEE", 600) &&
           ready("SPL_INSTANTFIREBALL", "SPL_COST_INSTANTFIREBALL");
    }
  return false;
  }

void replenishCombatAmmo(World& world, Npc& npc, const RpgCombatFsmRuntime::Callbacks& cb) {
  if(npc.isPlayer())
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
  if(ammo <= 0)
    return;
  const auto arrowId = world.rules().findItemInstance("ITRW_ARROW");
  const auto boltId  = world.rules().findItemInstance("ITRW_BOLT");
  bool allowed = false;
  if(arrowId.has_value() || boltId.has_value()) {
    allowed = (arrowId.has_value() && size_t(ammo) == *arrowId) ||
              (boltId.has_value()  && size_t(ammo) == *boltId);
    } else if(cb.registry != nullptr) {
    if(const auto* ammoArch = cb.registry->findItemByRuntimeId(uint32_t(ammo))) {
      const bool isMunition = (uint32_t(ammoArch->record.main_flag) & uint32_t(ITM_CAT_MUN)) != 0;
      const bool isSpecial  = (ammoArch->record.flags & ItemFlag::MISSION);
      allowed = !ammoArch->disabled && isMunition && !isSpecial;
      }
    }
  if(allowed && npc.itemCount(size_t(ammo)) < 10)
    npc.addItem(size_t(ammo), 10);
  }

void selectCombatWeapon(World& world, Npc& npc, Npc* target, const RpgCombatFsmRuntime::Callbacks& cb) {
  const BodyState bs = npc.bodyStateMasked();
  if(bs == BS_DIVE || bs == BS_SWIM || bs == BS_FALL)
    return;
  if(chooseCombatSpell(world, npc, target, cb))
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
  const int32_t inner    = getIntRule(cb, "FIGHT_DIST_RANGED_INNER", 900);
  const int32_t outer    = getIntRule(cb, "FIGHT_DIST_RANGED_OUTER", 1300);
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
  if(hasAttackReasonToKill(npc, cb) && distance > inner && ranged) {
    ready(true);
    return;
    }
  if(ws == WeaponState::NoWeapon)
    ready(!melee && ranged);
  }

void queueFinishingMove(World& world, Npc& npc, Npc& target) {
  const WeaponState ws = npc.weaponState();
  if(ws != WeaponState::W1H && ws != WeaponState::W2H) {
    if(const auto swordId = world.rules().findItemInstance("ITMW_1H_MISC_SWORD"))
      npc.setToFightMode(*swordId);
    }
  npc.aiPush(AiQueue::aiFinishingMove(target));
  }

} // namespace

ScriptFn RpgCombatFsmRuntime::findFunction(std::string_view name) noexcept {
  if(name.empty())
    return ScriptFn();
  const std::string up = toUpperAscii(name);
  uint32_t phaseOffset = 0u;
  std::string_view base = up;
  if(base.ends_with("_LOOP")) {
    phaseOffset = 1u;
    base.remove_suffix(5);
    } else if(base.ends_with("_END")) {
    phaseOffset = 2u;
    base.remove_suffix(4);
    }
  for(size_t i = 0; i < kCombatStateNames.size(); ++i) {
    if(kCombatStateNames[i] == base)
      return ScriptFn(CombatStateIdBase + i * 3u + phaseOffset);
    }
  for(size_t i = 0; i < kExtraStateNames.size(); ++i) {
    if(kExtraStateNames[i] == base)
      return ScriptFn(CombatStateIdBase + (kCombatStateNames.size() + i) * 3u + phaseOffset);
    }
  return ScriptFn();
  }

bool RpgCombatFsmRuntime::isCombatStateFn(ScriptFn fn) noexcept {
  return fn.isValid() &&
         fn.ptr >= CombatStateIdBase &&
         fn.ptr < CombatStateIdBase + kTotalStateCount * 3u;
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

bool RpgCombatFsmRuntime::dispatch(World& world, Npc& npc, Npc* other, Npc* victim,
                                   ScriptFn fn, int& result, const Callbacks& cb) {
  const std::string_view name = phaseName(fn);
  if(name.empty())
    return false;
  Callbacks local = cb;
  if(local.otherActor == nullptr)
    local.otherActor = other;
  if(local.victimActor == nullptr)
    local.victimActor = victim;
  if(local.heroActor == nullptr)
    local.heroActor = world.player();

  if(auto* mh = world.modHost(); mh != nullptr) {
    const bool isLoop = name.ends_with("_LOOP");
    const bool isEnd  = name.ends_with("_END");
    if(!isLoop && !isEnd && mh->hasAiStateEnterHook()) {
      RealWorldAdapter adapter(world);
      adapter.setSymbolBridge(local.bridge);
      AiStateHookInput in;
      in.npc       = npc.entityId();
      in.npcSymbol = std::string(world.npcSymbolName(&npc));
      in.other     = local.otherActor != nullptr ? local.otherActor->entityId() : EntityId{};
      in.stateName = std::string(name);
      const auto hr = mh->evaluateAiStateEnter(adapter, in);
      if(hr.handled || hr.cancel) {
        result = kLoopContinue;
        return true;
        }
      } else if(isEnd && mh->hasAiStateExitHook()) {
      RealWorldAdapter adapter(world);
      adapter.setSymbolBridge(local.bridge);
      AiStateHookInput in;
      in.npc       = npc.entityId();
      in.npcSymbol = std::string(world.npcSymbolName(&npc));
      in.other     = local.otherActor != nullptr ? local.otherActor->entityId() : EntityId{};
      in.stateName = std::string(name.substr(0, name.size() - 4));
      mh->evaluateAiStateExit(adapter, in);
      }
    }

  return runFearOrSleepSpell(world, npc, name, result, local) ||
         runFreezeOrWhirlwindSpell(world, npc, name, result, local) ||
         runControlSpell(world, npc, name, result, local) ||
         runTimedSpellVictim(world, npc, name, result, local) ||
         runShrinkState(world, npc, name, result, local) ||
         runMagicHurtState(world, npc, name, result, local) ||
         runHealSelf(world, npc, name, result, local) ||
         runHumanFlee(world, npc, name, result, local) ||
         runWatchFight(world, npc, name, result, local) ||
         runHumanLifecycleAndCombat(world, npc, name, result, local) ||
         runMonsterCombat(world, npc, name, result, local);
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

void RpgCombatFsmRuntime::stopMagicFear(World& world, Npc& npc, const Callbacks& cb) {
  npc.setPerceptionDisable(PERC_ASSESSDAMAGE);
  if(cb.otherActor != nullptr)
    npc.setTarget(cb.otherActor);
  if(const ScriptFn flee = findStateFn(world, "ZS_FLEE"); flee.isValid())
    npc.aiPush(AiQueue::aiStartState(flee, 0, cb.otherActor, nullptr, ""));
  }

void RpgCombatFsmRuntime::stopMagicSleep(Npc& npc, const Callbacks& cb) {
  npc.setPerceptionDisable(PERC_ASSESSDAMAGE);
  sayLine(npc, cb.otherActor, "$WHATWASSTHAT", true, cb);
  npc.aiPush(AiQueue::aiPlayAnim("T_VICTIM_SLE_2_STAND"));
  }

void RpgCombatFsmRuntime::stopInterruptedSpell(World& world, Npc& npc, bool resumeRoutine, const Callbacks& cb) {
  enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
  npc.clearAiQueue();
  npc.aiPush(AiQueue::aiStandup());
  const int32_t sep = getIntRule(cb, "GIL_SEPERATOR_HUM", kGilSepHum);
  if(npc.handle().guild < sep) {
    if(cb.onDamageReaction)
      cb.onDamageReaction(npc);
    else if(cb.otherActor != nullptr && !cb.otherActor->isDown()) {
      npc.setTarget(cb.otherActor);
      if(const ScriptFn atk = findStateFn(world, "ZS_ATTACK"); atk.isValid())
        npc.aiPush(AiQueue::aiStartState(atk, 0, cb.otherActor, nullptr, ""));
      }
    } else {
    npc.setTempAttitude(ATT_HOSTILE);
    }
  if(resumeRoutine)
    npc.aiPush(AiQueue::aiContinueRoutine());
  }

void RpgCombatFsmRuntime::stopControlSpell(World& world, Npc& npc, bool continueRoutine, const Callbacks& cb) {
  stopInterruptedSpell(world, npc, continueRoutine, cb);
  }

bool RpgCombatFsmRuntime::runFearOrSleepSpell(World& world, Npc& npc, std::string_view name,
                                              int& result, const Callbacks& cb) {
  if(name != "ZS_MAGICFLEE" && name != "ZS_MAGICFLEE_LOOP" && name != "ZS_MAGICFLEE_END" &&
     name != "ZS_MAGICSLEEP" && name != "ZS_MAGICSLEEP_LOOP" && name != "ZS_MAGICSLEEP_END")
    return false;

  result = kLoopContinue;
  if(name == "ZS_MAGICFLEE" || name == "ZS_MAGICSLEEP") {
    const bool fear = (name == "ZS_MAGICFLEE");
    enablePerc(world, npc, PERC_ASSESSDAMAGE, fear ? "B_STOPMAGICFLEE" : "B_STOPMAGICSLEEP", cb);
    enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
    if(!fear)
      enablePerc(world, npc, PERC_ASSESSTALK, "B_ASSESSMAGICSLEEPTALK", cb);

    npc.handle().aivar[12] = 0; // AIV_GUARDPOINT = GP_NONE
    npc.setRefuseTalkSeconds(0);
    Npc* hero = cb.heroActor != nullptr ? cb.heroActor : world.player();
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
      } else if(npc.handle().guild < humanGuildSeparator(world, cb)) {
      static constexpr std::string_view kGestures[] = {
        "T_STAND_2_FEAR_VICTIM1", "T_STAND_2_FEAR_VICTIM2", "T_STAND_2_FEAR_VICTIM3",
        };
      const uint32_t roll = rollRng(world, npc, 3, cb);
      setIntRule(cb, "ZS_MAGICFLEE.RANDY", int32_t(roll));
      npc.aiPush(AiQueue::aiPlayAnimBs(kGestures[roll], BS_STAND));
      }
    } else if(name == "ZS_MAGICFLEE_LOOP" && int32_t(npc.stateTime() / 1000) > 5) {
    npc.clearAiQueue();
    stopMagicFear(world, npc, cb);
    } else if(name == "ZS_MAGICSLEEP_LOOP" && int32_t(npc.stateTime() / 1000) > 30) {
    npc.clearAiQueue();
    stopMagicSleep(npc, cb);
    result = kLoopEnd;
    }
  return true;
  }

bool RpgCombatFsmRuntime::runFreezeOrWhirlwindSpell(World& world, Npc& npc, std::string_view name,
                                                    int& result, const Callbacks& cb) {
  if(!name.starts_with("ZS_MAGICFREEZE") && !name.starts_with("ZS_WHIRLWIND"))
    return false;

  const bool freeze = name.starts_with("ZS_MAGICFREEZE");
  constexpr size_t kFreezeSecond = 53, kWhirlwindSecond = 76; // AIV_FREEZESTATETIME / AIV_WHIRLWINDSTATETIME
  auto& lastSecond = npc.handle().aivar[freeze ? kFreezeSecond : kWhirlwindSecond];
  result = kLoopContinue;
  if(name == "ZS_MAGICFREEZE" || name == "ZS_WHIRLWIND") {
    enablePerc(world, npc, PERC_ASSESSMAGIC, freeze ? "B_RESTARTFREEZE" : "B_RESTARTWHIRLWIND", cb);
    npc.stopAnim(freeze ? "S_FIRE_VICTIM" : "S_WHIRLWIND_VICTIM");
    if(!freeze) {
      npc.clearAiQueue();
      npc.aiPush(AiQueue::aiStandup());
      }
    setIntRule(cb, "C_BODYSTATECONTAINS.BODYSTATE", int32_t(BS_UNCONSCIOUS));
    if(cb.logActorSlot)
      cb.logActorSlot(npc, "C_BODYSTATECONTAINS.SLF");
    if(!hasBodyState(npc, BS_UNCONSCIOUS)) {
      const char* pose = freeze ? "T_STAND_2_FREEZE_VICTIM" : "T_STAND_2_WHIRLWIND_VICTIM";
      npc.aiPush(AiQueue::aiPlayAnimBs(pose, BS_UNCONSCIOUS));
      }
    lastSecond = 0;
    } else if(name.ends_with("_LOOP")) {
    const int32_t seconds = int32_t(npc.stateTime() / 1000);
    if(seconds > (freeze ? 19 : 10)) {
      stopInterruptedSpell(world, npc, false, cb);
      result = kLoopEnd;
      return true;
      }
    if(seconds == lastSecond)
      return true;
    lastSecond = seconds;

    int32_t damage = 0;
    if(freeze) {
      constexpr int32_t kFreezeDamage = 2, kFireDragon = 38, kFireLizard = 12, kIceDragon = 39;
      const auto& slots = world.contentRegistry().rules().aivarSlots;
      const int32_t species = npc.handle().aivar[AivarSlotsDef::clampSlot(slots.speciesId, 43)]; // AIV_MM_REAL_ID
      const int32_t guild   = npc.handle().guild;
      if(species == kFireDragon || species == kFireLizard ||
         hasEcologyGuild(world, guild, &GuildEcologyDef::fireImmuneGuilds, kGilFireGolem))
        damage = kFreezeDamage * 2;
      else if(species == kIceDragon ||
              hasEcologyGuild(world, guild, &GuildEcologyDef::iceImmuneGuilds, kGilIceGolem))
        damage = kFreezeDamage / 2;
      else
        damage = kFreezeDamage;
      } else if(const int32_t hp = npc.attribute(ATR_HITPOINTS); hp <= 0) {
      damage = hp - 1;
      }
    applyMagicDamage(npc, cb.otherActor, damage, cb);
    }
  return true;
  }

bool RpgCombatFsmRuntime::runControlSpell(World& world, Npc& npc, std::string_view name,
                                          int& result, const Callbacks& cb) {
  if(!name.starts_with("ZS_GREENTENTACLE") && !name.starts_with("ZS_SHORTZAPPED"))
    return false;

  result = 0;
  const int32_t sep = getIntRule(cb, "GIL_SEPERATOR_HUM", kGilSepHum);
  if(name == "ZS_GREENTENTACLE") {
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
      const int32_t pose = getIntRule(cb, "ZS_GREENTENTACLE.RANDY", 0);
      if(pose >= 0 && size_t(pose) < std::size(kHumanPoses))
        npc.aiPush(AiQueue::aiPlayAnimBs(kHumanPoses[size_t(pose)], BS_UNCONSCIOUS));
      } else {
      npc.aiPush(AiQueue::aiPlayAnimBs("T_STAND_2_FREEZE_VICTIM", BS_UNCONSCIOUS));
      }
    return true;
    }
  if(name == "ZS_GREENTENTACLE_LOOP") {
    result = kLoopContinue;
    if(int32_t(npc.stateTime() / 1000) > getIntRule(cb, "SPL_TIME_GREENTENTACLE", 20)) {
      stopControlSpell(world, npc, false, cb);
      result = kLoopEnd;
      }
    return true;
    }
  if(name == "ZS_SHORTZAPPED") {
    enablePerc(world, npc, PERC_ASSESSSTOPMAGIC, "B_STOPSHORTZAPPED", cb);
    const int32_t flagInt = getIntRule(cb, "BS_FLAG_INTERRUPTABLE", int32_t(BS_FLAG_INTERRUPTABLE));
    if(npc.hasStateFlag(BodyState(flagInt)))
      npc.aiPush(AiQueue::aiStandupQuick());
    else
      npc.aiPush(AiQueue::aiStandup());
    if(npc.handle().guild < sep)
      npc.aiPush(AiQueue::aiPlayAnim("T_STAND_2_LIGHTNING_VICTIM"));
    return true;
    }
  if(name == "ZS_SHORTZAPPED_LOOP") {
    if(int32_t(npc.stateTime() / 1000) > getIntRule(cb, "SPL_TIME_SHORTZAPPED", 1))
      stopControlSpell(world, npc, true, cb);
    return true;
    }
  return name == "ZS_GREENTENTACLE_END" || name == "ZS_SHORTZAPPED_END";
  }

bool RpgCombatFsmRuntime::runTimedSpellVictim(World& world, Npc& npc, std::string_view name,
                                              int& result, const Callbacks& cb) {
  enum class Kind : uint8_t { Inflate, Drain, Swarm };
  struct TimedSpell final {
    Kind             kind;
    std::string_view state, restart, spellId, duration, damage, victimLoop, victimTransition;
    size_t           lastSecond;
    int32_t          defaultSpellId, defaultDuration, defaultDamage;
    };
  static constexpr TimedSpell kSpells[] = {
    {Kind::Inflate, "ZS_INFLATE", "B_RESTARTINFLATE", "SPL_INFLATE", "SPL_TIME_INFLATE", "SPL_INFLATE_DAMAGE",
     "S_INFLATE_VICTIM", "T_STAND_2_INFLATE_VICTIM", 77, 73, 19, 5},
    {Kind::Drain, "ZS_SUCKENERGY", "B_RESTARTSUCKENERGY", "SPL_SUCKENERGY", "SPL_TIME_SUCKENERGY", "SPL_SUCKENERGY_DAMAGE",
     "S_SUCKENERGY_VICTIM", "T_STAND_2_SUCKENERGY_VICTIM", 79, 75, 9, 100},
    {Kind::Swarm, "ZS_SWARM", "B_RESTARTSWARM", "SPL_SWARM", "SPL_TIME_SWARM", "SPL_SWARM_DAMAGE",
     "S_SWARM_VICTIM", "T_STAND_2_SWARM_VICTIM", 78, 72, 6, 80},
    };
  const auto* spell = std::find_if(std::begin(kSpells), std::end(kSpells), [&](const TimedSpell& s) {
    return name.starts_with(s.state) || name == s.restart;
    });
  if(spell == std::end(kSpells))
    return false;

  const auto playTransition = [&] {
    if(cb.logActorSlot)
      cb.logActorSlot(npc, "C_BODYSTATECONTAINS.SLF");
    setIntRule(cb, "C_BODYSTATECONTAINS.BODYSTATE", int32_t(BS_UNCONSCIOUS));
    if(!hasBodyState(npc, BS_UNCONSCIOUS))
      npc.aiPush(AiQueue::aiPlayAnimBs(spell->victimTransition, BS_UNCONSCIOUS));
    };

  const bool drain = (spell->kind == Kind::Drain);
  result = 0;
  if(name == spell->restart) {
    if(npc.lastHitSpellId() == getIntRule(cb, spell->spellId, spell->defaultSpellId)) {
      npc.setStateTime(0);
      if(drain)
        npc.aiPush(AiQueue::aiPlayAnim(spell->victimTransition));
      }
    return true;
    }

  auto& lastSecond = npc.handle().aivar[spell->lastSecond];
  const std::string_view phase = name.substr(spell->state.size());
  Npc* hero = cb.heroActor != nullptr ? cb.heroActor : world.player();
  if(phase.empty()) {
    enablePerc(world, npc, PERC_ASSESSMAGIC, spell->restart, cb);
    npc.stopAnim(spell->victimLoop);
    if(spell->kind != Kind::Inflate) {
      npc.clearAiQueue();
      npc.aiPush(AiQueue::aiStandup());
      }
    if(!drain)
      playTransition();
    lastSecond = drain ? 1 : 0;
    if(drain)
      setIntRule(cb, "TEMP_SUCKENERGY_DISTTOPLAYER", distBetween(npc, hero));
    return true;
    }
  if(phase == "_END")
    return true;
  if(phase != "_LOOP")
    return false;

  const int32_t seconds = int32_t(npc.stateTime() / 1000);
  const int32_t distHero = distBetween(npc, hero);
  const bool approachedHero = drain && getIntRule(cb, "TEMP_SUCKENERGY_DISTTOPLAYER", 0) >=
                                       int32_t(uint32_t(distHero) + 100u);
  if(approachedHero || seconds > getIntRule(cb, spell->duration, spell->defaultDuration)) {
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
  if(seconds == lastSecond)
    return true;

  std::string_view line;
  if(spell->kind == Kind::Inflate) {
    static constexpr float kFatness[] = {1,3,8,12,9,15,18,11,15,13,12,10,8,5,6,4,2,1,1};
    if(seconds > 0 && seconds <= int32_t(std::size(kFatness)))
      npc.setFatness(kFatness[seconds - 1]);
    switch(seconds) {
      case 5:  line = "$Aargh_1"; break;
      case 8:  line = "$Aargh_2"; break;
      case 14: line = "$Aargh_3"; break;
      default: break;
      }
    } else if(spell->kind == Kind::Swarm) {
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
    sayLine(npc, cb.otherActor, line, false, cb);

  lastSecond = int32_t(npc.stateTime() / 1000);
  const int32_t hp         = npc.attribute(ATR_HITPOINTS);
  const int32_t fullDamage = getIntRule(cb, spell->damage, spell->defaultDamage);
  applyMagicDamage(npc, cb.otherActor, hp > fullDamage ? fullDamage : hp - 1, cb);
  if(drain && hp > fullDamage && cb.otherActor != nullptr)
    cb.otherActor->changeAttribute(ATR_HITPOINTS, fullDamage, false);
  return true;
  }

bool RpgCombatFsmRuntime::runHealSelf(World& world, Npc& npc, std::string_view name,
                                      int& result, const Callbacks& cb) {
  if(name != "ZS_HEALSELF" && name != "ZS_HEALSELF_LOOP" && name != "ZS_HEALSELF_END")
    return false;

  result = 0;
  if(name == "ZS_HEALSELF") {
    npc.handle().senses       = int32_t(SensesBit::SENSE_SEE | SensesBit::SENSE_HEAR);
    npc.handle().senses_range = getIntRule(cb, "PERC_DIST_ACTIVE_MAX", 3000);
    enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
    enablePerc(world, npc, PERC_ASSESSDAMAGE, "B_ASSESSDAMAGE", cb);
    enablePerc(world, npc, PERC_ASSESSMURDER, "B_ASSESSMURDER", cb);
    enablePerc(world, npc, PERC_ASSESSTHEFT, "B_ASSESSTHEFT", cb);
    enablePerc(world, npc, PERC_ASSESSUSEMOB, "B_ASSESSUSEMOB", cb);
    enablePerc(world, npc, PERC_ASSESSENTERROOM, "B_ASSESSPORTALCOLLISION", cb);
    return true;
    }
  if(name == "ZS_HEALSELF_END")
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

bool RpgCombatFsmRuntime::runHumanFlee(World& world, Npc& npc, std::string_view name,
                                       int& result, const Callbacks& cb) {
  if(name != "ZS_FLEE" && name != "ZS_FLEE_LOOP" && name != "ZS_FLEE_END")
    return false;

  constexpr size_t kLoadedGameAivar = 65; // AIV_LOADGAME
  if(name == "ZS_FLEE") {
    enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
    if(cb.validateTarget)
      cb.validateTarget(npc);
    else if(cb.otherActor != nullptr)
      npc.setTarget(cb.otherActor);
    if(npc.handle().aivar[kLoadedGameAivar] == 0)
      sayLine(npc, cb.otherActor, "$RUNAWAY", true, cb);
    npc.aiPush(AiQueue::aiRemoveWeapon());
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
    if(cb.applyOverlay)
      cb.applyOverlay(npc, kFleeOverlay);
    else
      npc.addOverlay(kFleeOverlay, 0);
    result = 0;
    return true;
    }
  if(name == "ZS_FLEE_LOOP") {
    Npc* target = npc.target() != nullptr ? npc.target() : cb.otherActor;
    const int32_t cancelDist = getIntRule(cb, "FIGHT_DIST_CANCEL", 3500);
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

bool RpgCombatFsmRuntime::runWatchFight(World& world, Npc& npc, std::string_view name,
                                        int& result, const Callbacks& cb) {
  if(name != "ZS_WATCHFIGHT" && name != "ZS_WATCHFIGHT_LOOP" && name != "ZS_WATCHFIGHT_END")
    return false;

  const auto& slots = world.contentRegistry().rules().aivarSlots;
  const size_t kInPositionAivar = AivarSlotsDef::clampSlot(slots.positionStage, 19); // AIV_TAPOSITION
  constexpr size_t kLastTurnAivar   = 68; // AIV_STATETIME
  Npc* other  = cb.otherActor;
  Npc* victim = cb.victimActor;
  auto& aivar = npc.handle().aivar;

  auto guildOf = [](const Npc* a) -> int32_t {
    return (a != nullptr && a->handlePtr()) ? int32_t(a->handlePtr()->guild) : 0;
    };
  auto isInState = [&](const Npc* a, ScriptFn fn) -> bool {
    return a != nullptr && fn.isValid() && a->currentState() == fn;
    };

  if(name == "ZS_WATCHFIGHT") {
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

    const int32_t sep  = getIntRule(cb, "GIL_SEPERATOR_HUM", kGilSepHum);
    const int32_t dist = getIntRule(cb, "PERC_DIST_INTERMEDIAT", 1000);
    const ScriptFn uncFn = findStateFn(world, "ZS_UNCONSCIOUS");
    if(guildOf(victim) < sep && guildOf(other) < sep &&
       !isInState(victim, uncFn) && !isInState(other, uncFn) &&
       (distBetween(npc, victim) < dist || distBetween(npc, other) < dist)) {
      const bool tough = checkToughGuy(npc, cb);
      sayLine(npc, other, tough ? "$THERESAFIGHT" : "$OHMYGODITSAFIGHT", false, cb);
      }
    aivar[kInPositionAivar] = getIntRule(cb, "NOTINPOS", 0);
    aivar[kLastTurnAivar]   = 0;
    result = 0;
    return true;
    }

  if(name == "ZS_WATCHFIGHT_LOOP") {
    const int32_t outerRange = getIntRule(cb, "WATCHFIGHT_DIST_MAX", 1500);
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
      if((downActor(victim) || downActor(other)) && aivar[kInPositionAivar] == getIntRule(cb, "NOTINPOS", 0)) {
        aivar[kInPositionAivar] = getIntRule(cb, "ISINPOS", 1);
        result = kLoopContinue;
        } else {
        npc.clearAiQueue();
        result = kLoopEnd;
        }
      return true;
      }
    (void)checkToughGuy(npc, cb);
    const int32_t innerRange = getIntRule(cb, "WATCHFIGHT_DIST_MIN", 300);
    if(distBetween(npc, victim) <= innerRange || distBetween(npc, other) <= innerRange) {
      npc.clearAiQueue();
      const bool otherIsCloser = distBetween(npc, other) <= distBetween(npc, victim);
      if(Npc* turnTarget = otherIsCloser ? victim : other)
        npc.aiPush(AiQueue::aiTurnToNpc(turnTarget));
      npc.aiPush(AiQueue::aiDodge());
      } else if(sec != aivar[kLastTurnAivar]) {
      const bool otherIsCloser = distBetween(npc, other) <= distBetween(npc, victim);
      if(Npc* turnTarget = otherIsCloser ? other : victim)
        npc.aiPush(AiQueue::aiTurnToNpc(turnTarget));
      aivar[kLastTurnAivar] = sec;
      }
    result = kLoopContinue;
    return true;
    }

  result = 0;
  return true;
  }

bool RpgCombatFsmRuntime::runHumanLifecycleAndCombat(World& world, Npc& npc, std::string_view name,
                                                     int& result, const Callbacks& cb) {
  result = 0;

  auto awardVictoryXpOnce = [&]() {
    const auto& slots = world.contentRegistry().rules().aivarSlots;
    const size_t kPartyMemberAivar        = AivarSlotsDef::clampSlot(slots.partyMember, 15);
    constexpr size_t kVictoryXpGivenAivar = 16;
    auto& aivar = npc.handle().aivar;
    if(aivar[kVictoryXpGivenAivar] != 0 || cb.otherActor == nullptr)
      return;
    const bool playerOrAlly = cb.otherActor->isPlayer() || cb.otherActor->handle().aivar[kPartyMemberAivar] == 1;
    if(!playerOrAlly)
      return;
    Npc* hero = cb.heroActor != nullptr ? cb.heroActor : world.player();
    if(hero == nullptr)
      hero = cb.otherActor->isPlayer() ? cb.otherActor : nullptr;
    if(hero == nullptr)
      return;
    int32_t xpPerLvl = 0;
    if(cb.registry != nullptr && cb.registry->isFrozen() && cb.registry->hasCustomRules() && cb.rules != nullptr)
      xpPerLvl = cb.rules->progression.xpPerVictory;
    else
      xpPerLvl = getIntRule(cb, "XP_PER_VICTORY", cb.rules != nullptr ? cb.rules->progression.xpPerVictory : 10);
    if(xpPerLvl > 0) {
      static const RulesDef kDefaultRules{};
      const RulesDef& activeRules = cb.rules != nullptr ? *cb.rules : kDefaultRules;
      const int32_t xp = std::max<int32_t>(1, npc.level()) * xpPerLvl;
      RpgProgression::applyLevelUpG2(activeRules, *hero, xp, cb.levelUpFn);
      }
    aivar[kVictoryXpGivenAivar] = 1;
    };

  if(name == "ZS_DEAD") {
    RpgPerceptionRuntime::clearPerceptions(npc);
    if(cb.settleInventory) {
      cb.settleInventory(npc, true);
      } else if(cb.registry != nullptr) {
      RpgTrophyRuntime::MatchContext tctx;
      tctx.selfActor = &npc;
      if(cb.bridge != nullptr) {
        tctx.intConstant = [br = cb.bridge](std::string_view s) { return br->getInt(s); };
        }
      RpgTrophyRuntime::applyDeathTrophies(npc, *cb.registry, cb.randFn, tctx);
      }
    awardVictoryXpOnce();
    return true;
    }
  if(name == "ZS_DEAD_LOOP") {
    result = kLoopContinue;
    return true;
    }
  if(name == "ZS_DEAD_END")
    return true;

  if(name == "ZS_UNCONSCIOUS") {
    RpgPerceptionRuntime::clearPerceptions(npc);
    enablePerc(world, npc, PERC_ASSESSMAGIC, "B_ASSESSMAGIC", cb);
    if(cb.settleInventory)
      cb.settleInventory(npc, false);
    awardVictoryXpOnce();
    npc.setStateTime(0);
    return true;
    }
  if(name == "ZS_UNCONSCIOUS_LOOP") {
    const int32_t wakeSec = getIntRule(cb, "HAI_TIME_UNCONSCIOUS", 20);
    result = (int32_t(npc.stateTime() / 1000) >= wakeSec) ? kLoopEnd : kLoopContinue;
    return true;
    }
  if(name == "ZS_UNCONSCIOUS_END") {
    npc.aiPush(AiQueue::aiStandup());
    if(const ScriptFn heal = findStateFn(world, "ZS_HEALSELF"); heal.isValid())
      npc.aiPush(AiQueue::aiStartState(heal, 1, nullptr, nullptr, ""));
    return true;
    }

  if(name == "ZS_ATTACK") {
    RpgPerceptionRuntime::applyPreset(world, npc, PerceptionPreset::Combat, cb.rules);
    if(cb.otherActor != nullptr)
      npc.setTarget(cb.otherActor);
    npc.aiPush(AiQueue::aiStandup());
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
    selectCombatWeapon(world, npc, npc.target() != nullptr ? npc.target() : cb.otherActor, cb);
    return true;
    }
  if(name == "ZS_ATTACK_LOOP") {
    Npc* target = npc.target() != nullptr ? npc.target() : cb.otherActor;
    const int32_t cancelDist = getIntRule(cb, "FIGHT_DIST_CANCEL", 3500);
    if(target == nullptr || target->isDown() || distBetween(npc, target) > cancelDist) {
      npc.clearAiQueue();
      result = kLoopEnd;
      return true;
      }
    replenishCombatAmmo(world, npc, cb);
    selectCombatWeapon(world, npc, target, cb);
    npc.aiPush(AiQueue::aiAttack());
    result = kLoopContinue;
    return true;
    }
  if(name == "ZS_ATTACK_END") {
    Npc* target = npc.target() != nullptr ? npc.target() : cb.otherActor;
    if(target != nullptr && hasAttackReasonToKill(npc, cb) && target->isUnconscious())
      queueFinishingMove(world, npc, *target);
    npc.aiPush(AiQueue::aiRemoveWeapon());
    if(npc.attribute(ATR_HITPOINTS) < npc.attribute(ATR_HITPOINTSMAX)) {
      if(const ScriptFn heal = findStateFn(world, "ZS_HEALSELF"); heal.isValid())
        npc.aiPush(AiQueue::aiStartState(heal, 1, nullptr, nullptr, ""));
      }
    return true;
    }

  if(name == "ZS_REACTTODAMAGE" || name == "ZS_REACTTOWEAPON" ||
     name == "ZS_OBSERVEPLAYER" || name == "ZS_CLEARROOM" ||
     name == "ZS_COMMENTFAKEGUILD") {
    RpgPerceptionRuntime::applyPreset(world, npc, PerceptionPreset::Normal, cb.rules);
    npc.aiPush(AiQueue::aiStandup());
    if(cb.otherActor != nullptr)
      npc.aiPush(AiQueue::aiTurnToNpc(cb.otherActor));
    if(name == "ZS_REACTTOWEAPON")
      sayLine(npc, cb.otherActor, "$PUTTHATWEAPONAWAY", false, cb);
    else if(name == "ZS_CLEARROOM")
      sayLine(npc, cb.otherActor, "$GETOUTOFHERE", false, cb);
    return true;
    }
  if(name == "ZS_REACTTODAMAGE_LOOP" || name == "ZS_REACTTOWEAPON_LOOP" ||
     name == "ZS_OBSERVEPLAYER_LOOP" || name == "ZS_CLEARROOM_LOOP" ||
     name == "ZS_COMMENTFAKEGUILD_LOOP") {
    const int32_t timeout = (name == "ZS_REACTTOWEAPON_LOOP" || name == "ZS_CLEARROOM_LOOP") ? 4 : 2;
    if(name == "ZS_REACTTOWEAPON_LOOP" &&
       (cb.otherActor == nullptr || cb.otherActor->weaponState() == WeaponState::NoWeapon)) {
      result = kLoopEnd;
      return true;
      }
    if(name == "ZS_CLEARROOM_LOOP" &&
       (cb.otherActor == nullptr || !RpgPerceptionRuntime::isRoomIntrusion(world, npc, *cb.otherActor, cb.guilds))) {
      result = kLoopEnd;
      return true;
      }
    if(int32_t(npc.stateTime() / 1000) >= timeout) {
      const bool shouldEscalate =
          (name == "ZS_CLEARROOM_LOOP" && cb.otherActor != nullptr &&
           !cb.otherActor->isDown() &&
           RpgPerceptionRuntime::isRoomIntrusion(world, npc, *cb.otherActor, cb.guilds) &&
           distBetween(npc, cb.otherActor) <= 600) ||
          (name == "ZS_REACTTOWEAPON_LOOP" && cb.otherActor != nullptr &&
           !cb.otherActor->isDown() && cb.otherActor->weaponState() != WeaponState::NoWeapon &&
           distBetween(npc, cb.otherActor) <= 600);
      if(shouldEscalate) {
        if(const ScriptFn atk = findStateFn(world, "ZS_ATTACK"); atk.isValid())
          npc.aiPush(AiQueue::aiStartState(atk, 0, cb.otherActor, nullptr, ""));
        }
      result = kLoopEnd;
      } else {
      result = kLoopContinue;
      }
    return true;
    }
  if(name == "ZS_REACTTODAMAGE_END" || name == "ZS_REACTTOWEAPON_END" ||
     name == "ZS_OBSERVEPLAYER_END" || name == "ZS_CLEARROOM_END" ||
     name == "ZS_COMMENTFAKEGUILD_END")
    return true;

  if(name == "ZS_RANSACKBODY" || name == "ZS_GETMEAT") {
    if(cb.otherActor != nullptr)
      npc.aiPush(AiQueue::aiGoToNpc(cb.otherActor));
    npc.aiPush(AiQueue::aiPlayAnim("T_PLUNDER"));
    return true;
    }
  if(name == "ZS_RANSACKBODY_LOOP" || name == "ZS_GETMEAT_LOOP") {
    result = int32_t(npc.stateTime() / 1000) >= 2 ? kLoopEnd : kLoopContinue;
    return true;
    }
  if(name == "ZS_RANSACKBODY_END" || name == "ZS_GETMEAT_END")
    return true;

  if(name == "ZS_TALK") {
    if(cb.otherActor != nullptr) {
      npc.aiPush(AiQueue::aiTurnToNpc(cb.otherActor));
      npc.aiPush(AiQueue::aiProcessInfo(*cb.otherActor));
      }
    return true;
    }
  if(name == "ZS_TALK_LOOP") {
    result = kLoopEnd;
    return true;
    }
  if(name == "ZS_TALK_END")
    return true;

  return false;
  }

bool RpgCombatFsmRuntime::runShrinkState(World& world, Npc& npc, std::string_view name,
                                         int& result, const Callbacks& cb) {
  if(!name.starts_with("ZS_MAGICSHRINK") && !name.starts_with("ZS_MAGICSHRUNK"))
    return false;

  constexpr size_t kShrinkStageAivar = 42; // AIV_MM_ShrinkState
  result = kLoopContinue;

  if(name == "ZS_MAGICSHRUNK") {
    Npc* hero = cb.heroActor != nullptr ? cb.heroActor : world.player();
    if(hero != nullptr)
      npc.setTarget(hero);
    return true;
    }
  if(name == "ZS_MAGICSHRUNK_LOOP") {
    npc.aiPush(AiQueue::aiFlee());
    return true;
    }
  if(name.ends_with("_END"))
    return true;

  auto& record = npc.handle();
  auto& stage  = record.aivar[kShrinkStageAivar];
  if(name == "ZS_MAGICSHRINK") {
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

bool RpgCombatFsmRuntime::runMagicHurtState(World& world, Npc& npc, std::string_view name,
                                            int& result, const Callbacks& cb) {
  static constexpr struct StateSpec {
    std::string_view name, stop, restart;
    int32_t          damage;
    } kStates[] = {
    {"ZS_MAGICBURN",      "B_STOPMAGICBURN",      "B_RESTARTBURN",      1},
    {"ZS_MAGICBURNSHORT", "B_STOPMAGICBURNSHORT", "B_RESTARTBURNSHORT", 1},
    {"ZS_PYRO",           "B_STOPPYRO",           "",                  20},
    {"ZS_ZAPPED",         "B_STOPZAPPED",         "",                   2},
    };
  const bool loop = name.ends_with("_LOOP");
  const bool end  = name.ends_with("_END");
  const std::string_view stateName = name.substr(0, name.size() - (loop ? 5 : (end ? 4 : 0)));
  const auto* state = std::find_if(std::begin(kStates), std::end(kStates), [&](const StateSpec& s) {
    return s.name == stateName;
    });
  if(state == std::end(kStates))
    return false;

  const bool shortBurn = (stateName == "ZS_MAGICBURNSHORT");
  const bool burns     = !state->restart.empty();
  auto stand = [&] {
    npc.clearAiQueue();
    npc.aiPush(AiQueue::aiStandup());
    };
  result = kLoopContinue;
  if(end) {
    if(shortBurn)
      stand();
    return true;
    }

  const bool human = (npc.handle().guild < kGilSepHum);
  if(!loop) {
    enablePerc(world, npc, PERC_ASSESSSTOPMAGIC, state->stop, cb);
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
    enablePerc(world, npc, PERC_ASSESSMAGIC, state->restart, cb);
  const int32_t seconds   = int32_t(npc.stateTime() / 1000);
  const bool    damageDue = burns ? (seconds == 1) : (seconds >= 1);
  if(damageDue) {
    npc.setStateTime(0);
    applyMagicDamage(npc, cb.otherActor, state->damage, cb);
    } else if(shortBurn && human) {
    npc.playAnimByName("S_FIRE_VICTIM", BS_NONE);
    }

  if((shortBurn && damageDue) || ((burns || damageDue) && npc.attribute(ATR_HITPOINTS) <= 0)) {
    stand();
    result = kLoopEnd;
    }
  return true;
  }

bool RpgCombatFsmRuntime::runMonsterCombat(World& world, Npc& npc, std::string_view name,
                                           int& result, const Callbacks& cb) {
  result = 0;

  if(name == "ZS_MM_ATTACK") {
    RpgPerceptionRuntime::applyPreset(world, npc, PerceptionPreset::Combat, cb.rules);
    if(cb.otherActor != nullptr)
      npc.setTarget(cb.otherActor);
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
    return true;
    }
  if(name == "ZS_MM_ATTACK_LOOP") {
    Npc* target = npc.target() != nullptr ? npc.target() : cb.otherActor;
    const int32_t cancelDist = getIntRule(cb, "FIGHT_DIST_CANCEL", 3500);
    if(target == nullptr || target->isDown() || distBetween(npc, target) > cancelDist) {
      npc.clearAiQueue();
      result = kLoopEnd;
      return true;
      }
    replenishCombatAmmo(world, npc, cb);
    selectCombatWeapon(world, npc, target, cb);
    npc.aiPush(AiQueue::aiAttack());
    result = kLoopContinue;
    return true;
    }
  if(name == "ZS_MM_ATTACK_END")
    return true;

  if(name == "ZS_MM_THREATENENEMY") {
    npc.setPerceptionTime(2000);
    enablePerc(world, npc, PERC_ASSESSBODY,         "B_MM_ASSESSBODY",         cb);
    enablePerc(world, npc, PERC_ASSESSMAGIC,        "B_ASSESSMAGIC",           cb);
    enablePerc(world, npc, PERC_ASSESSDAMAGE,       "B_MM_ASSESSDAMAGE",       cb);
    enablePerc(world, npc, PERC_ASSESSOTHERSDAMAGE, "B_MM_ASSESSOTHERSDAMAGE", cb);
    enablePerc(world, npc, PERC_ASSESSMURDER,       "B_MM_ASSESSOTHERSDAMAGE", cb);
    npc.aiPush(AiQueue::aiStandup());
    if(cb.otherActor != nullptr)
      world.sendPassivePerc(npc, *cb.otherActor, npc, PERC_ASSESSWARN);
    return true;
    }
  if(name == "ZS_MM_THREATENENEMY_LOOP") {
    const int32_t maxActive  = cb.getRuleInt ? cb.getRuleInt("PERC_DIST_MONSTER_ACTIVE_MAX") : 1500;
    const int32_t atkRange   = cb.getRuleInt ? cb.getRuleInt("FIGHT_DIST_MONSTER_ATTACKRANGE") : 400;
    const int32_t threatTime = cb.getRuleInt ? cb.getRuleInt("MONSTER_THREATEN_TIME") : 4;
    const int32_t dist = distBetween(npc, cb.otherActor);
    if(cb.otherActor == nullptr || cb.otherActor->isDown() || dist > (maxActive > 0 ? maxActive : 1500)) {
      npc.clearAiQueue();
      result = kLoopEnd;
      return true;
      }
    if(dist <= (atkRange > 0 ? atkRange : 400) ||
       int32_t(npc.stateTime() / 1000) >= (threatTime > 0 ? threatTime : 4)) {
      npc.clearAiQueue();
      npc.setTarget(cb.otherActor);
      if(const ScriptFn atk = findStateFn(world, "ZS_MM_ATTACK"); atk.isValid())
        npc.aiPush(AiQueue::aiStartState(atk, 0, cb.otherActor, nullptr, ""));
      result = kLoopEnd;
      return true;
      }
    npc.aiPush(AiQueue::aiTurnToNpc(cb.otherActor));
    npc.aiPush(AiQueue::aiPlayAnim("T_WARN"));
    result = kLoopContinue;
    return true;
    }
  if(name == "ZS_MM_THREATENENEMY_END")
    return true;

  if(name == "ZS_MM_FLEE") {
    if(cb.otherActor != nullptr)
      npc.setTarget(cb.otherActor);
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
    return true;
    }
  if(name == "ZS_MM_FLEE_LOOP") {
    Npc* target = npc.target() != nullptr ? npc.target() : cb.otherActor;
    if(target == nullptr || target->isDown() || distBetween(npc, target) > 2500) {
      npc.clearAiQueue();
      result = kLoopEnd;
      return true;
      }
    npc.aiPush(AiQueue::aiFlee());
    result = kLoopContinue;
    return true;
    }
  if(name == "ZS_MM_FLEE_END")
    return true;

  if(name == "ZS_MM_HUNT") {
    if(cb.otherActor != nullptr)
      npc.setTarget(cb.otherActor);
    npc.aiPush(AiQueue::aiSetWalkMode(WalkBit::WM_Run));
    return true;
    }
  if(name == "ZS_MM_HUNT_LOOP") {
    Npc* target = npc.target() != nullptr ? npc.target() : cb.otherActor;
    if(target == nullptr || target->isDown() || distBetween(npc, target) > 3000) {
      result = kLoopEnd;
      return true;
      }
    npc.aiPush(AiQueue::aiAttack());
    result = kLoopContinue;
    return true;
    }
  if(name == "ZS_MM_HUNT_END")
    return true;

  if(name == "ZS_MM_EATBODY") {
    if(cb.otherActor != nullptr)
      npc.aiPush(AiQueue::aiGoToNpc(cb.otherActor));
    npc.aiPush(AiQueue::aiPlayAnim("T_EAT"));
    return true;
    }
  if(name == "ZS_MM_EATBODY_LOOP") {
    result = int32_t(npc.stateTime() / 1000) >= 6 ? kLoopEnd : kLoopContinue;
    return true;
    }
  if(name == "ZS_MM_EATBODY_END")
    return true;

  return false;
  }

} // namespace modkit
