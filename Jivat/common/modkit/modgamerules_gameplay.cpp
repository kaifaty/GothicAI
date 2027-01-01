#include "modgamerules.h"
#include "modhost.h"
#include "rpg_combat_fsm.h"
#include "rpg_perceptions.h"
#include "rpg_story_programs.h"

#include "game/gamehost.h"
#include "physics/dynamicworld.h"
#include "utils/ascii.h"
#include "utils/hotpath.h"
#include "world/benchhooks.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

namespace modkit {

namespace {

bool hasPatchedItemUseEffects(const ContentRegistry& registry, std::string_view itemId) {
  for(const auto& rec : registry.patchHistory()) {
    if(rec.domain != "items" || rec.targetId != itemId || rec.op == "disable" || rec.op == "remove")
      continue;
    if(rec.field.empty() || rec.field == "*" || rec.field == "use_effects" ||
       rec.field.starts_with("use_effects.") || rec.field.starts_with("use_effects[") ||
       rec.field == "on_use_script")
      return true;
    }
  return false;
  }

} // namespace

const AiState& ModGameRules::aiState(ScriptFn id) {
  if(const auto* st = routineTable.findAiState(id))
    return *st;
  if(const auto* st = RpgCombatFsmRuntime::aiState(id))
    return *st;
  if(storyProgramRunner && storyProgramRunner->isLoaded() && id.isValid()) {
    if(auto it = stockCombatStates.find(id.ptr); it != stockCombatStates.end())
      return it->second;
    HotPath::Event event; // once per state, the result is kept
    if(const std::string_view sym = storyProgramRunner->symbolName(uint32_t(id.ptr)); !sym.empty()) {
      if(const ScriptFn cfn = RpgCombatFsmRuntime::findFunction(sym); cfn.isValid()) {
        if(const auto* st = RpgCombatFsmRuntime::aiState(cfn)) {
          AiState mapped = *st;
          mapped.funcIni = id.ptr;
          const std::string loopName = std::string(sym) + "_LOOP";
          const std::string endName  = std::string(sym) + "_END";
          if(const auto lid = storyProgramRunner->scriptFunctionId(loopName); lid && *lid > 0)
            mapped.funcLoop = size_t(*lid);
          if(const auto eid = storyProgramRunner->scriptFunctionId(endName); eid && *eid > 0)
            mapped.funcEnd = size_t(*eid);
          return stockCombatStates.emplace(id.ptr, std::move(mapped)).first->second;
          }
        }
      }
    }
  return emptyState;
  }

void ModGameRules::invokeState(const std::shared_ptr<NpcRecord>& actor, const std::shared_ptr<NpcRecord>& other,
                               const char* name) {
  HotPath::Event event;
  if(name == nullptr || *name == '\0')
    return;
  const ScriptFn fn = findFunction(name);
  if(fn.isValid())
    invokeState(findNpc(actor.get()), findNpc(other.get()), nullptr, fn);
  }

int ModGameRules::invokeState(Npc* npc, Npc* other, Npc* victim, ScriptFn fn) {
  HotPath::Event event;
  if(npc == nullptr || !fn.isValid())
    return 0;

  World& world = npc->world();
  auto makeCombatCtx = [&]() noexcept {
    return RpgCombatFsmRuntime::CallContext{symbolBridge(), other, victim, world.player()};
    };

  if(int res = 0;
     routineTable.tryRunPhase(world, *npc, fn, routineCbTemplate,
                              RpgRoutineRuntime::CallContext{other, victim, world.player(), nullptr, nullptr}, res))
    return res;

  if(routineTable.applyRoutineToNpc(world, *npc, fn))
    return 0;

  if(RpgCombatFsmRuntime::isCombatStateFn(fn)) {
    if(fn == cachedFnZsTalk && storyProgramRunner && storyProgramRunner->isLoaded())
      storyProgramRunner->assignAmbientInfos(npc->handlePtr());
    int res = 0;
    RpgCombatFsmRuntime::dispatch(world, *npc, fn, res, combatCbTemplate, makeCombatCtx());
    return res;
    }

  auto dispatchPerceptionFn = [&](RpgPerceptionRuntime::PerceptionFn pfn) -> int {
    switch(pfn) {
      case RpgPerceptionRuntime::PerceptionFn::RestartInflate: {
        int res = 0;
        RpgCombatFsmRuntime::runTimedSpellRestart(world, *npc, RpgCombatFsmRuntime::StateKind::Inflate,
                                                  res, combatCbTemplate, makeCombatCtx());
        return res;
        }
      case RpgPerceptionRuntime::PerceptionFn::RestartSuckEnergy: {
        int res = 0;
        RpgCombatFsmRuntime::runTimedSpellRestart(world, *npc, RpgCombatFsmRuntime::StateKind::SuckEnergy,
                                                  res, combatCbTemplate, makeCombatCtx());
        return res;
        }
      case RpgPerceptionRuntime::PerceptionFn::RestartSwarm: {
        int res = 0;
        RpgCombatFsmRuntime::runTimedSpellRestart(world, *npc, RpgCombatFsmRuntime::StateKind::Swarm,
                                                  res, combatCbTemplate, makeCombatCtx());
        return res;
        }
      default:
        break;
      }
    const RpgPerceptionRuntime::CallContext pctx{symbolBridge(), int32_t(world.time().day())};
    RpgPerceptionRuntime::dispatch(world, *npc, other, victim, pfn, perceptionCbTemplate, pctx);
    return 0;
    };

  if(RpgPerceptionRuntime::isPerceptionFunction(fn))
    return dispatchPerceptionFn(RpgPerceptionRuntime::perceptionFn(fn));

  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    auto it = stockDispatchCache.find(fn.ptr);
    if(it == stockDispatchCache.end()) {
      StockDispatchTarget target{};
      if(const std::string_view sym = storyProgramRunner->symbolName(uint32_t(fn.ptr)); !sym.empty()) {
        if(const ScriptFn cfn = RpgCombatFsmRuntime::findFunction(sym); cfn.isValid()) {
          target.kind      = StockDispatchTarget::Kind::Combat;
          target.slotIndex = uint16_t(cfn.ptr - RpgCombatFsmRuntime::CombatStateIdBase);
          } else if(const ScriptFn pfn = RpgPerceptionRuntime::findFunction(sym); pfn.isValid()) {
          target.kind      = StockDispatchTarget::Kind::Perception;
          target.slotIndex = uint16_t(pfn.ptr - RpgPerceptionRuntime::PerceptionFnIdBase);
          }
        }
      it = stockDispatchCache.emplace(fn.ptr, target).first;
      }
    const StockDispatchTarget target = it->second;
    if(target.kind == StockDispatchTarget::Kind::Combat) {
      const ScriptFn cfn(RpgCombatFsmRuntime::CombatStateIdBase + size_t(target.slotIndex));
      if(cfn == cachedFnZsTalk)
        storyProgramRunner->assignAmbientInfos(npc->handlePtr());
      int res = 0;
      RpgCombatFsmRuntime::dispatch(world, *npc, cfn, res, combatCbTemplate, makeCombatCtx());
      return res;
      }
    if(target.kind == StockDispatchTarget::Kind::Perception)
      return dispatchPerceptionFn(static_cast<RpgPerceptionRuntime::PerceptionFn>(target.slotIndex));
    }

  return 0;
  }

const ActivityEvents::Record* ModGameRules::eventActivity(ScriptFn init) {
  return routineTable.eventActivity(init);
  }

void ModGameRules::runActivityGesture(Npc& npc, const ActivityEvents::Record& activity) {
  HotPath::Event event;
  auto randFn = [this](uint32_t max, const Npc* actor) { return rand(max, actor); };
  RpgRoutineRuntime::GestureCallbacks gcb;
  gcb.onPortal = [this](Npc& actor, const ActivityDefinitions::PointActivity::PortalEvent& pe, int32_t) {
    if(pe.function.empty())
      return;
    if(routineTable.findRoutineId(pe.function).isValid()) {
      exchangeNpcRoutine(actor, pe.function);
      return;
      }
    if(const ScriptFn phaseFn = routineTable.findPhaseFunction(pe.function); phaseFn.isValid()) {
      invokeState(&actor, nullptr, nullptr, phaseFn);
      return;
      }
    if(const ScriptFn combatFn = RpgCombatFsmRuntime::findFunction(pe.function); combatFn.isValid()) {
      invokeState(&actor, nullptr, nullptr, combatFn);
      return;
      }
    if(const ScriptFn percFn = RpgPerceptionRuntime::findFunction(pe.function); percFn.isValid()) {
      invokeState(&actor, nullptr, nullptr, percFn);
      return;
      }
    if(storyProgramRunner && storyProgramRunner->isLoaded()) {
      int32_t ignored = 0;
      storyProgramRunner->runProgramByName(pe.function, &actor, nullptr, ignored, nullptr);
      }
    };
  routineTable.runActivityGesture(npc, activity, randFn, gcb);
  }

bool ModGameRules::routineTimerDue(const Npc& npc, ScriptFn loop) const {
  return routineTable.routineTimerDue(npc, loop);
  }

std::optional<gtime> ModGameRules::monsterRoutineWindowEnd(const Npc& npc, ScriptFn loop, gtime now) const {
  return routineTable.monsterRoutineWindowEnd(npc, loop, now);
  }

bool ModGameRules::exchangeNpcRoutine(Npc& npc, std::string_view routineName) {
  HotPath::Event event;
  if(const ScriptFn rtnId = routineTable.findRoutineId(routineName); rtnId.isValid()) {
    npc.clearRoutine();
    routineTable.applyRoutineToNpc(npc.world(), npc, rtnId);
    return true;
    }
  if(const ScriptFn stInit = routineTable.findStateInit(routineName); stInit.isValid()) {
    npc.startState(stInit, npc.waypointName());
    return true;
    }
  return false;
  }
void ModGameRules::invokeItem(Npc*, ScriptFn) {}

void ModGameRules::onUseItem(Npc& npc, Item& item) {
  HotPath::Event event;
  if(registry == nullptr)
    return;
  const auto* arch = registry->findItemByRuntimeId(uint32_t(item.clsId()));
  if(arch == nullptr)
    return;
  const bool externalHook    = (modHostPtr != nullptr && modHostPtr->hasExternalItemUseEffectHook(arch->id));
  const bool patchedUse      = hasPatchedItemUseEffects(*registry, arch->id);
  const bool suppressBaseLua = patchedUse && !externalHook;
  if(suppressBaseLua) {
    ItemArchetype patched = *arch;
    patched.effects.onUseScript.clear();
    auto env = makeEffectEnv(npc.world());
    env.modHost = nullptr;
    itemRuntime.executeUse(npc, item, patched, env);
    return;
    }
  itemRuntime.executeUse(npc, item, *arch, makeEffectEnv(npc.world()));
  }

void ModGameRules::onEquipItem(Npc& npc, Item& item, bool equip) {
  HotPath::Event event;
  if(registry == nullptr)
    return;
  const auto* arch = registry->findItemByRuntimeId(uint32_t(item.clsId()));
  if(arch == nullptr)
    return;
  itemRuntime.executeEquipChange(npc, item, *arch, equip, makeEffectEnv(npc.world()));
  }
int ModGameRules::invokeCond(Npc& npc, std::string_view func) {
  HotPath::Event event;
  if(mobsiCondFn) {
    if(const auto overridden = mobsiCondFn(npc, func))
      return *overridden;
    }
  if(storyProgramRunner && storyProgramRunner->isLoaded() && !func.empty()) {
    int32_t result = 1;
    bool    failed = false;
    if(storyProgramRunner->runProgramByName(func, &npc, nullptr, result, &failed) && !failed)
      return result;
    }
  return 1;
  }
void ModGameRules::invokePickLock(Npc& npc, int success, int brokenOpen) {
  HotPath::Event event;
  const auto& rules = (registry != nullptr) ? registry->rules() : defaultRules;
  const auto& ps    = rules.picklockSounds;
  std::string_view sound = ps.move;
  std::string_view msgKey = "PRINT_PICKLOCK_FAILURE";
  std::string_view fallback = "That didn't work";
  if(success != 0 && brokenOpen != 0) {
    sound = ps.unlock;
    msgKey = "PRINT_PICKLOCK_UNLOCK";
    fallback = "Lock opened";
    } else if(success != 0) {
    sound = ps.success;
    msgKey = "PRINT_PICKLOCK_SUCCESS";
    fallback = "Good";
    } else if(brokenOpen != 0) {
    sound = ps.broken;
    msgKey = "PRINT_PICKLOCK_BROKEN";
    fallback = "Lockpick broken";
    }
  if(!sound.empty())
    npc.emitSoundEffect(sound, 2500.f, true);
  GameHost::inst().emitPrint(uiText(msgKey, fallback));
  if(!success && brokenOpen) {
    if(rand(100, &npc) <= 25)
      npc.world().sendPassivePerc(npc, npc, npc, PERC_ASSESSQUIETSOUND);
    }
  }

void ModGameRules::refreshInsertSymbolCache() {
  HotPath::Event ev;
  cachedPlayerSymbolId = findSymbolIndex(config.playerArchetype);
  cachedRefreshClubId  = findSymbolIndex("ITMW_1H_BAU_MACE");
  cachedInsertSymCatalogRev = (storyProgramRunner && storyProgramRunner->isLoaded())
      ? storyProgramRunner->catalogRevision()
      : 0u;
  cachedInsertSymValid = true;
  }

void ModGameRules::invokeRefreshAtInsert(Npc& npc) {
  HotPath::Event event;
  const auto& record = npc.handle();
  if(record.attribute[ATR_HITPOINTS] <= 0)
    return;
  const uint64_t rev = (storyProgramRunner && storyProgramRunner->isLoaded())
      ? storyProgramRunner->catalogRevision()
      : 0u;
  if(!cachedInsertSymValid || cachedInsertSymCatalogRev != rev)
    refreshInsertSymbolCache();
  const size_t heroSym = cachedPlayerSymbolId;
  Npc* hero = (heroSym != size_t(-1)) ? npc.world().findNpcByInstance(heroSym) : npc.world().player();
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    storyProgramRunner->setActor("B_REFRESHATINSERT.HER", hero);
  if(&npc == hero || npc.isPlayer() || !isHumanGuild(uint32_t(record.guild)))
    return;
  if(record.attribute[ATR_HITPOINTS] != record.attribute[ATR_HITPOINTSMAX])
    npc.mutableHandle().attribute[ATR_HITPOINTS] = record.attribute[ATR_HITPOINTSMAX];
  if(npc.currentMeleeWeapon() != nullptr || npc.currentRangedWeapon() != nullptr)
    return;
  // G2 guild list: GIL_PAL(1), GIL_MIL(2), GIL_NOV(5), GIL_SLD(7), GIL_BAU(8)
  switch(record.guild) {
    case 1:
    case 2:
    case 5:
    case 7:
    case 8: {
      if(cachedRefreshClubId != size_t(-1))
        npc.addItem(cachedRefreshClubId, 1);
      break;
      }
    default:
      break;
    }
  }
void ModGameRules::invokeWorldTrigger(std::string_view fn) {
  HotPath::Event event;
  if(worldTriggerHandledFn && worldTriggerHandledFn(fn))
    return;
  if(worldTriggerFn)
    worldTriggerFn(fn);
  if(storyProgramRunner && storyProgramRunner->isLoaded() && !fn.empty()) {
    if(storyProgramRunner->program(fn) != nullptr) {
      int32_t result = 0;
      bool    failed = false;
      World*  wrld   = storyProgramRunner->activeWorld();
      Npc*    hero   = wrld != nullptr ? wrld->player() : nullptr;
      storyProgramRunner->runProgramByName(fn, hero, nullptr, result, &failed);
      }
    }
  }

void ModGameRules::useInteractive(const std::shared_ptr<NpcRecord>& actor, std::string_view func) {
  HotPath::Event event;
  if(func.empty())
    return;
  Npc* npc = findNpc(actor.get());
  if(mobsiUseFn && npc != nullptr && mobsiUseFn(*npc, func))
    return;
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    int32_t result = 0;
    bool    failed = false;
    storyProgramRunner->runProgramByName(func, npc, nullptr, result, &failed);
    }
  }

ScriptFn ModGameRules::playerPercAssessMagic() { return findFunction("B_ASSESSMAGIC"); }
const PerDist& ModGameRules::percRanges() const { return perRanges; }

Attitude ModGameRules::personAttitude(const Npc& a, const Npc& b) const {
  return guildTable.personAttitude(a, b);
  }

Attitude ModGameRules::guildAttitude(const Npc& a, const Npc& b) const {
  return guildTable.guildAttitude(a, b);
  }

bool ModGameRules::isFriendlyFire(const Npc& src, const Npc& dst) const {
  return guildTable.isFriendlyFire(src, dst);
  }

bool ModGameRules::isGuildWolf(uint32_t guild) const {
  if(guildTable.isGuildWolf(guild))
    return true;
  return guild < wolfGuildMask.size() && wolfGuildMask.test(guild);
  }

bool ModGameRules::isHumanGuild(uint32_t guild) const {
  return guildTraits().has(int64_t(guild), GuildTraits::Human);
  }

bool ModGameRules::isBanditGuild(uint32_t guild) const {
  if(guildTable.isBanditGuild(guild))
    return true;
  return guild < banditGuildMask.size() && banditGuildMask.test(guild);
  }

std::string_view ModGameRules::guildName(uint32_t guild) const {
  if(const std::string_view disp = guildTable.guildDisplayName(guild); !disp.empty())
    return disp;
  if(registry != nullptr) {
    const std::string_view facId = guildTable.guildFaction(guild);
    if(!facId.empty()) {
      if(const auto* fac = registry->findFaction(facId)) {
        if(!fac->name.empty())
          return fac->name;
        }
      return facId;
      }
    for(const auto& [id, arch] : registry->npcs()) {
      if(arch.disabled || arch.guild != guild || arch.faction.empty())
        continue;
      if(const auto* fac = registry->findFaction(arch.faction)) {
        if(!fac->name.empty())
          return fac->name;
        }
      return arch.faction;
      }
    }
  return {};
  }

DamageValue ModGameRules::damageValue(Npc& src, Npc& other, const Bullet* bullet, bool isSpell,
                                      const Damage& spellDamage, CollideMask mask, int critRoll) {
  return damageValueWithSpell(src, other, bullet, isSpell, spellDamage, mask, critRoll, -1);
  }

DamageValue ModGameRules::damageValueWithSpell(Npc& src, Npc& other, const Bullet* bullet, bool isSpell,
                                               const Damage& spellDamage, CollideMask mask, int critRoll, int32_t spellId) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  auto randFn = [this](uint32_t max, const Npc* actor) {
    return const_cast<ModGameRules*>(this)->rand(max, actor);
    };
  HotPath::Event event; // a hit
  const std::string_view srcSym = symbolName(src.instanceSymbol());
  const std::string_view dstSym = symbolName(other.instanceSymbol());
  return RpgDamageCalculator::damageValue(
    activeRules, guildTraits(), randFn, src, other, bullet, isSpell, spellDamage,
    mask, critRoll, spellId, combatFormulaFn, srcSym, dstSym,
    Bench::isActive(), [](const char* msg) { Bench::note(msg); });
  }

float ModGameRules::meleeMultiplier(float speedCmS, float typicalCmS, float bladeFraction, float surfaceAngleDeg, size_t targetIndex) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  return RpgDamageCalculator::meleeMultiplier(activeRules, speedCmS, typicalCmS, bladeFraction, surfaceAngleDeg, targetIndex);
  }

DamageValue ModGameRules::damageFall(Npc& npc, float speed) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  return RpgDamageCalculator::damageFall(activeRules, guildTable.guildValuesPtr().get(), DynamicWorld::gravity, npc, speed);
  }

int32_t ModGameRules::vanillaChance(int32_t hitChance, float distance) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  return RpgDamageCalculator::vanillaChance(activeRules, hitChance, distance);
  }

Damage ModGameRules::rangeDamageValue(Npc& npc) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  return RpgDamageCalculator::rangeDamageValue(activeRules, npc);
  }

int32_t ModGameRules::damageTypeMask(Npc& npc) {
  const RulesDef& activeRules = (registry != nullptr) ? registry->rules() : defaultRules;
  if(activeRules.combatFormula.mode == "gothic2")
    return RpgDamageCalculator::damageTypeMask(npc);
  if(auto w = npc.inventory().activeWeapon())
    return w->handle().damage_type;
  return 1 << PROT_EDGE;
  }

const FightTactic& ModGameRules::fightAi(size_t tactic) {
  (void)defaultTactic;
  return GameHost::inst().fightAi(tactic);
  }

float ModGameRules::attackFinishDistance() {
  return (registry != nullptr && registry->hasCustomRules())
           ? registry->rules().combatFormula.attackFinishDistance
           : 160.f;
  }

const SpellRecord& ModGameRules::spellDesc(int32_t spellId) {
  return spellRuntime.spellDesc(spellId, registry);
  }
const VisualFx* ModGameRules::spellVfx(int32_t spellId) {
  return SpellRuntime::spellVfx(spellId, registry);
  }
PhysicalSpell ModGameRules::physicalSpell(int32_t spellId) const {
  return SpellRuntime::physicalSpell(spellId, registry);
  }
std::string_view ModGameRules::spellTag(int32_t spellId) const {
  if(registry != nullptr) {
    if(const auto* def = registry->findSpellByRuntimeId(spellId)) {
      if(!def->vfx.empty()) {
        std::string_view tag = def->vfx;
        if(tag.size() > 8) {
          constexpr std::string_view kPrefix = "spellfx_";
          bool matchesPrefix = true;
          for(size_t i = 0; i < kPrefix.size(); ++i) {
            if(GothicText::asciiLower(tag[i]) != kPrefix[i]) {
              matchesPrefix = false;
              break;
              }
            }
          if(matchesPrefix)
            tag.remove_prefix(kPrefix.size());
          }
        return tag;
        }
      return def->id;
      }
    }
  return {};
  }
int32_t ModGameRules::directRuneManaCost(int32_t spellId) {
  return SpellRuntime::directRuneManaCost(spellId, registry, modHostPtr);
  }
int ModGameRules::invokeMana(Npc& npc, Npc* target, int mana) {
  if(npc.inTransit())
    return SPL_SENDSTOP;
  const int32_t before=npc.attribute(ATR_MANA);
  const auto status=SpellRuntime::evaluateMana(npc, target, mana, false, makeEffectEnv(npc.world()));
  if(npc.isPlayer() && status==SPL_SENDCAST && registry && npc.activeWeapon()) {
    const auto* def=registry->findSpellByRuntimeId(npc.activeWeapon()->spellId());
    if(def && def->effectKind=="teleport" && !def->teleportWaypoint.empty())
      if(const auto* to=npc.world().findPoint(def->teleportWaypoint,true))
        npc.world().prepareTeleport(*to,before-npc.attribute(ATR_MANA));
    }
  return status;
  }
int ModGameRules::invokeManaRelease(Npc& npc, Npc* target, int mana) {
  return SpellRuntime::evaluateMana(npc, target, mana, true, makeEffectEnv(npc.world()));
  }
void ModGameRules::invokeSpell(Npc& npc, Npc* target, Item& item) {
  if(!npc.inTransit())
    SpellRuntime::executeCast(npc, target, item, makeEffectEnv(npc.world()));
  }
CollideMask ModGameRules::canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) {
  return SpellRuntime::canNpcCollideWithSpell(npc, shooter, spellId, registry, symbolBridge());
  }
std::string_view ModGameRules::spellCastAnim(Npc& npc, Item& item) {
  return SpellRuntime::spellCastAnim(npc, item, registry);
  }
int ModGameRules::whirlwindDuration() {
  return (registry != nullptr) ? registry->rules().whirlwindDuration : 10000;
  }

BodyState ModGameRules::schemeToBodystate(std::string_view scheme) {
  return routineTable.schemeToBodystate(scheme);
  }

} // namespace modkit
