#include "statuseffects.h"
#include "utils/ascii.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <cmath>

namespace {
const StatusModifiers IdentityModifiers{};

size_t hashNpcPtr(const Npc* ptr) noexcept {
  uint64_t x = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ptr));
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ull;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebull;
  x ^= x >> 31;
  return static_cast<size_t>(x);
  }

bool ieqAscii(std::string_view a, std::string_view b) noexcept {
  if(a.size()!=b.size())
    return false;
  for(size_t i=0; i<a.size(); ++i) {
    if(GothicText::asciiLower(a[i]) != GothicText::asciiLower(b[i]))
      return false;
    }
  return true;
  }

float scalePow(float base, uint16_t stacks) {
  if(stacks<=1 || base==1.f)
    return base;
  return std::pow(base,float(stacks));
  }

bool isGuildImmune(const StatusDef& def, const Npc* target, bool hasRealNpc) {
  if(!hasRealNpc || target==nullptr || def.immuneGuilds.empty())
    return false;
  const uint32_t g = target->guild();
  return std::find(def.immuneGuilds.begin(), def.immuneGuilds.end(), g) != def.immuneGuilds.end();
  }

void assignFleeSource(const StatusDef& def, Npc* target, Npc* source, bool hasRealNpc) {
  if(!hasRealNpc || target==nullptr || source==nullptr || source==target)
    return;
  if((def.controlFlagBit & StatusControlFlag::Flee) != 0u && !target->isPlayer() && !target->isDead())
    target->setTarget(source);
  }
}

StatusEffectSystem::StatusEffectSystem(WorldScheduler& scheduler, SimEventBus& events)
  : scheduler(scheduler), events(events) {
  }

uint32_t parseStatusTag(std::string_view name) noexcept {
  if(name.empty())
    return StatusTag::None;
  if(ieqAscii(name,"buff"))     return StatusTag::Buff;
  if(ieqAscii(name,"debuff"))   return StatusTag::Debuff;
  if(ieqAscii(name,"fire"))     return StatusTag::Fire;
  if(ieqAscii(name,"frost"))    return StatusTag::Frost;
  if(ieqAscii(name,"poison"))   return StatusTag::Poison;
  if(ieqAscii(name,"bleed"))    return StatusTag::Bleed;
  if(ieqAscii(name,"wet"))      return StatusTag::Wet;
  if(ieqAscii(name,"electric")) return StatusTag::Electric;
  if(ieqAscii(name,"stun"))     return StatusTag::Stun;
  if(ieqAscii(name,"slow"))     return StatusTag::Slow;
  if(ieqAscii(name,"haste"))    return StatusTag::Haste;
  if(ieqAscii(name,"shield"))   return StatusTag::Shield;
  if(ieqAscii(name,"dot"))      return StatusTag::DoT;
  if(ieqAscii(name,"hot"))      return StatusTag::HoT;
  if(ieqAscii(name,"magic"))    return StatusTag::Magic;
  if(ieqAscii(name,"alchemy"))  return StatusTag::Alchemy;
  return StatusTag::None;
  }

StatusStackPolicy parseStatusStackPolicy(std::string_view name) noexcept {
  if(ieqAscii(name,"stack"))             return StatusStackPolicy::Stack;
  if(ieqAscii(name,"replace_strongest")) return StatusStackPolicy::ReplaceStrongest;
  if(ieqAscii(name,"independent"))       return StatusStackPolicy::Independent;
  return StatusStackPolicy::Refresh;
  }

uint32_t parseStatusControlFlag(std::string_view name) noexcept {
  if(name.empty() || ieqAscii(name,"none"))
    return StatusControlFlag::None;
  if(ieqAscii(name,"freeze"))
    return StatusControlFlag::Freeze;
  if(ieqAscii(name,"sleep"))
    return StatusControlFlag::Sleep;
  if(ieqAscii(name,"flee") || ieqAscii(name,"fear"))
    return StatusControlFlag::Flee;
  if(ieqAscii(name,"whirlwind"))
    return StatusControlFlag::Whirlwind;
  if(ieqAscii(name,"shrink"))
    return StatusControlFlag::Shrink;
  if(ieqAscii(name,"inflate"))
    return StatusControlFlag::Inflate;
  if(ieqAscii(name,"root"))
    return StatusControlFlag::Root;
  if(ieqAscii(name,"stun"))
    return StatusControlFlag::Stun;
  if(ieqAscii(name,"charm"))
    return StatusControlFlag::Charm;
  if(ieqAscii(name,"silence"))
    return StatusControlFlag::Silence;
  return StatusControlFlag::None;
  }

bool StatusEffectSystem::registerDef(StatusDef def) {
  if(def.id.empty())
    return false;
  if(def.maxStacks==0)
    def.maxStacks = 1;
  if(def.controlFlagBit==0u && !def.controlFlag.empty())
    def.controlFlagBit = parseStatusControlFlag(def.controlFlag);
  const std::string key = def.id;
  defs.insert_or_assign(key,DefSlot{std::move(def),false});
  return true;
  }

void StatusEffectSystem::sweepRetiredDefs() noexcept {
  retiredPrunePending = false;
  for(auto it = defs.begin(); it != defs.end(); ) {
    if(!it->second.retired) {
      ++it;
      continue;
      }
    const StatusDef* ptr  = &it->second.def;
    bool             live = false;
    for(const auto& state : actors) {
      for(const auto& inst : state.instances) {
        if(inst.def == ptr) {
          live = true;
          break;
          }
        }
      if(live)
        break;
      }
    if(live)
      ++it;
    else
      it = defs.erase(it);
    }
  }

void StatusEffectSystem::pruneDefs(const std::unordered_set<std::string>& keepIds) {
  std::unordered_set<const StatusDef*> liveDefs;
  for(const auto& state : actors) {
    for(const auto& inst : state.instances)
      if(inst.def != nullptr)
        liveDefs.insert(inst.def);
    }
  for(auto it = defs.begin(); it != defs.end(); ) {
    if(keepIds.count(it->first) != 0) {
      it->second.retired = false;
      ++it;
      continue;
      }
    if(callbackDepth > 0u || liveDefs.count(&it->second.def) != 0) {
      it->second.retired = true;
      if(callbackDepth > 0u)
        retiredPrunePending = true;
      ++it;
      } else {
      it = defs.erase(it);
      }
    }
  }

const StatusDef* StatusEffectSystem::findDef(std::string_view id) const {
  auto it = defs.find(id);
  return (it!=defs.end() && !it->second.retired) ? &it->second.def : nullptr;
  }

void StatusEffectSystem::cancelInstanceTimers(ActiveInstance& inst) {
  if(inst.expireHandle) {
    scheduler.cancel(inst.expireHandle);
    inst.expireHandle = {};
    }
  if(inst.tickHandle) {
    scheduler.cancel(inst.tickHandle);
    inst.tickHandle = {};
    }
  }

void StatusEffectSystem::dispatchTick(void* ctx, void* arg0, uint64_t arg1) {
  static_cast<StatusEffectSystem*>(ctx)->handleTick(static_cast<Npc*>(arg0),arg1);
  }

void StatusEffectSystem::dispatchExpire(void* ctx, void* arg0, uint64_t arg1) {
  static_cast<StatusEffectSystem*>(ctx)->handleExpire(static_cast<Npc*>(arg0),arg1);
  }

uint32_t StatusEffectSystem::findActorIndex(const Npc* target) const noexcept {
  if(target == nullptr || actorBuckets.empty())
    return InvalidActorIndex;
  const size_t mask = actorBuckets.size() - 1u;
  size_t       pos  = hashNpcPtr(target) & mask;
  for(;;) {
    const auto& b = actorBuckets[pos];
    if(b.key == target)
      return b.denseIdx;
    if(b.key == nullptr)
      return InvalidActorIndex;
    pos = (pos + 1u) & mask;
    }
  }

void StatusEffectSystem::rehashActors(size_t minBuckets) {
  size_t cap = 16u;
  while(cap < minBuckets) {
    if(cap > std::numeric_limits<size_t>::max() / 2u)
      throw std::bad_alloc();
    cap <<= 1u;
    }
  std::vector<ActorBucket> next(cap);
  const size_t             mask = cap - 1u;
  for(uint32_t i = 0; i < uint32_t(actors.size()); ++i) {
    Npc*   key = actors[i].target;
    size_t pos = hashNpcPtr(key) & mask;
    while(next[pos].key != nullptr)
      pos = (pos + 1u) & mask;
    next[pos] = ActorBucket{key, i};
    }
  actorBuckets = std::move(next);
  }

uint32_t StatusEffectSystem::ensureActorIndex(Npc* target) {
  const uint32_t existing = findActorIndex(target);
  if(existing != InvalidActorIndex)
    return existing;
  if(actors.size() >= size_t(InvalidActorIndex))
    throw std::bad_alloc();
  const bool needGrow =
      actorBuckets.empty() ||
      actors.size() >= std::numeric_limits<size_t>::max() / 10u ||
      actorBuckets.size() > std::numeric_limits<size_t>::max() / 10u ||
      (actors.size() + 1u) * 10u > actorBuckets.size() * 7u;
  if(needGrow) {
    if(!actorBuckets.empty() && actorBuckets.size() > std::numeric_limits<size_t>::max() / 2u)
      throw std::bad_alloc();
    const size_t targetCap = actorBuckets.empty() ? 16u : (actorBuckets.size() * 2u);
    rehashActors(targetCap);
    }
  const uint32_t newIdx = uint32_t(actors.size());
  actors.emplace_back();
  actors.back().target = target;

  const size_t mask = actorBuckets.size() - 1u;
  size_t       pos  = hashNpcPtr(target) & mask;
  while(actorBuckets[pos].key != nullptr)
    pos = (pos + 1u) & mask;
  actorBuckets[pos] = ActorBucket{target, newIdx};
  return newIdx;
  }

void StatusEffectSystem::eraseActorAt(uint32_t idx) noexcept {
  Npc* const   removedKey = actors[idx].target;
  const size_t mask       = actorBuckets.size() - 1u;

  size_t pos = hashNpcPtr(removedKey) & mask;
  while(actorBuckets[pos].key != removedKey)
    pos = (pos + 1u) & mask;

  size_t hole = pos;
  size_t cur  = (hole + 1u) & mask;
  while(actorBuckets[cur].key != nullptr) {
    const size_t home = hashNpcPtr(actorBuckets[cur].key) & mask;
    if(((hole - home) & mask) < ((cur - home) & mask)) {
      actorBuckets[hole] = actorBuckets[cur];
      hole = cur;
      }
    cur = (cur + 1u) & mask;
    }
  actorBuckets[hole] = ActorBucket{};

  const uint32_t lastIdx = uint32_t(actors.size() - 1u);
  if(idx != lastIdx) {
    actors[idx] = std::move(actors[lastIdx]);
    Npc* const movedKey = actors[idx].target;
    size_t     mpos     = hashNpcPtr(movedKey) & mask;
    while(actorBuckets[mpos].key != movedKey)
      mpos = (mpos + 1u) & mask;
    actorBuckets[mpos].denseIdx = idx;
    }
  actors.pop_back();
  }

void StatusEffectSystem::scheduleInstanceTimers(Npc* target, ActiveInstance& inst, uint64_t nowSimMs,
                                                uint64_t durationMs, uint64_t firstTickDelayMs) {
  cancelInstanceTimers(inst);
  const uint64_t id = inst.instanceId;
  if(durationMs>0) {
    inst.expiresAtMs  = nowSimMs + durationMs;
    inst.expireHandle = scheduler.scheduleAtFast(inst.expiresAtMs,&StatusEffectSystem::dispatchExpire,this,target,id);
    } else {
    inst.expiresAtMs = 0;
    }
  if(inst.def->tickIntervalMs>0) {
    const uint64_t interval   = inst.def->tickIntervalMs;
    const uint64_t firstDelay = firstTickDelayMs>0 ? firstTickDelayMs : interval;
    inst.nextTickAtMs = nowSimMs + firstDelay;
    inst.tickHandle = scheduler.scheduleAtFast(inst.nextTickAtMs,&StatusEffectSystem::dispatchTick,this,target,id,interval);
    } else {
    inst.nextTickAtMs = 0;
    }
  }

void StatusEffectSystem::emitStatus(Npc* target, Npc* source, const StatusDef& def, uint16_t stacks,
                                    SimEventBus::StatusChangeKind kind, uint64_t tick) {
  if(events.hasStatusListeners())
    events.emitStatus({target,source,def.id,def.tags,stacks,kind,tick});
  }

void StatusEffectSystem::recomputeActor(Npc* target, ActorState& state) {
  StatusModifiers agg{};
  uint32_t tags   = 0;
  uint32_t cFlags = 0;
  for(const auto& inst:state.instances) {
    const auto& def = *inst.def;
    tags   |= def.tags;
    cFlags |= def.controlFlagBit;
    agg.damageOutgoingScale *= scalePow(def.modifiers.damageOutgoingScale,inst.stacks);
    agg.damageIncomingScale *= scalePow(def.modifiers.damageIncomingScale,inst.stacks);
    agg.moveSpeedScale      *= scalePow(def.modifiers.moveSpeedScale,inst.stacks);
    agg.staminaRegenScale   *= scalePow(def.modifiers.staminaRegenScale,inst.stacks);
    agg.armorFlat           += def.modifiers.armorFlat * int32_t(inst.stacks);
    }
  agg.damageOutgoingScale = std::clamp(agg.damageOutgoingScale,0.f,10.f);
  agg.damageIncomingScale = std::clamp(agg.damageIncomingScale,0.f,10.f);
  agg.moveSpeedScale      = std::clamp(agg.moveSpeedScale,0.1f,4.f);
  agg.staminaRegenScale   = std::clamp(agg.staminaRegenScale,0.f,10.f);
  state.cached       = agg;
  state.combinedTags = tags;
  state.controlFlags = cFlags;
  const bool hasAny  = !state.instances.empty();
  if(flagSink) {
    CallbackGuard guard(*this);
    flagSink(target,hasAny);
    }
  }

void StatusEffectSystem::eraseActorIfEmpty(Npc* target) {
  const uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex || !actors[idx].instances.empty())
    return;
  eraseActorAt(idx);
  if(flagSink) {
    CallbackGuard guard(*this);
    flagSink(target,false);
    }
  }

StatusEffectSystem::ApplyResult StatusEffectSystem::apply(Npc* target, std::string_view id, uint64_t nowSimMs,
                                                          Npc* source, uint64_t durationOverrideMs,
                                                          float magnitudeOverride) {
  if(target==nullptr)
    return ApplyResult::InvalidTarget;
  const StatusDef* def = findDef(id);
  if(def==nullptr)
    return ApplyResult::UnknownDef;

  if(isGuildImmune(*def, target, bool(flagSink)))
    return ApplyResult::Blocked;

  CallbackGuard guard(*this);
  uint32_t idx = findActorIndex(target);
  if(idx!=InvalidActorIndex) {
    if(def->blockedByTags!=0 && (actors[idx].combinedTags & def->blockedByTags)!=0)
      return ApplyResult::Blocked;
    if(def->dispelsTags!=0 && (actors[idx].combinedTags & def->dispelsTags)!=0) {
      dispelByTag(target,def->dispelsTags,nowSimMs);
      // Callbacks inside dispelByTag may mutate actors (rehash or swap-remove); re-lookup by target.
      idx = findActorIndex(target);
      }
    }

  const uint64_t duration  = durationOverrideMs>0 ? durationOverrideMs : def->durationMs;
  const float    magnitude = magnitudeOverride>=0.f ? magnitudeOverride : def->magnitude;

  if(idx!=InvalidActorIndex && def->stackPolicy!=StatusStackPolicy::Independent) {
    auto& state = actors[idx];
    for(auto& inst:state.instances) {
      if(inst.def!=def)
        continue;
      if(def->stackPolicy==StatusStackPolicy::ReplaceStrongest) {
        if(magnitude<inst.magnitude)
          return ApplyResult::Blocked;
        inst.magnitude = magnitude;
        inst.source    = source;
        const uint16_t curStacks = inst.stacks;
        scheduleInstanceTimers(target,inst,nowSimMs,duration);
        recomputeActor(target,state);
        assignFleeSource(*def,target,source,bool(flagSink));
        if(visualSink && (!def->vfx.empty() || !def->sfx.empty()))
          visualSink(target,source,*def,true);
        emitStatus(target,source,*def,curStacks,SimEventBus::StatusChangeKind::Replaced,nowSimMs);
        if(def->onApply)
          def->onApply(target,curStacks,source);
        return ApplyResult::Replaced;
        }
      if(def->stackPolicy==StatusStackPolicy::Stack && inst.stacks<def->maxStacks) {
        ++inst.stacks;
        inst.source    = source;
        inst.magnitude = std::max(inst.magnitude,magnitude);
        const uint16_t curStacks = inst.stacks;
        scheduleInstanceTimers(target,inst,nowSimMs,duration);
        recomputeActor(target,state);
        assignFleeSource(*def,target,source,bool(flagSink));
        emitStatus(target,source,*def,curStacks,SimEventBus::StatusChangeKind::Stacked,nowSimMs);
        if(def->onApply)
          def->onApply(target,curStacks,source);
        return ApplyResult::Stacked;
        }
      // Refresh (or Stack already at maxStacks)
      inst.source    = source;
      inst.magnitude = std::max(inst.magnitude,magnitude);
      const uint16_t curStacks = inst.stacks;
      scheduleInstanceTimers(target,inst,nowSimMs,duration);
      recomputeActor(target,state);
      assignFleeSource(*def,target,source,bool(flagSink));
      emitStatus(target,source,*def,curStacks,SimEventBus::StatusChangeKind::Refreshed,nowSimMs);
      if(def->onApply)
        def->onApply(target,curStacks,source);
      return ApplyResult::Refreshed;
      }
    }

  if(idx==InvalidActorIndex)
    idx = ensureActorIndex(target);
  auto& state = actors[idx];

  ActiveInstance inst{};
  inst.instanceId = nextInstanceId++;
  inst.def        = def;
  inst.source     = source;
  inst.stacks     = 1;
  inst.magnitude  = magnitude;
  state.instances.push_back(inst);
  ++totalInstances;
  scheduleInstanceTimers(target,state.instances.back(),nowSimMs,duration);
  recomputeActor(target,state);
  assignFleeSource(*def,target,source,bool(flagSink));
  if(visualSink && (!def->vfx.empty() || !def->sfx.empty()))
    visualSink(target,source,*def,true);
  emitStatus(target,source,*def,1,SimEventBus::StatusChangeKind::Applied,nowSimMs);
  if(def->onApply)
    def->onApply(target,1,source);
  return ApplyResult::Applied;
  }

bool StatusEffectSystem::remove(Npc* target, std::string_view id, uint64_t nowSimMs) {
  uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex)
    return false;
  CallbackGuard guard(*this);
  bool removedAny = false;
  for(size_t i=0; i<actors[idx].instances.size(); ) {
    if(actors[idx].instances[i].def->id==id) {
      auto&            inst   = actors[idx].instances[i];
      const StatusDef* def    = inst.def;
      const uint16_t   stacks = inst.stacks;
      Npc*             source = inst.source;
      cancelInstanceTimers(inst);
      actors[idx].instances.eraseAt(i);
      if(totalInstances>0)
        --totalInstances;
      removedAny = true;
      recomputeActor(target,actors[idx]);
      if(visualSink && (!def->vfx.empty() || !def->sfx.empty()))
        visualSink(target,source,*def,false);
      emitStatus(target,source,*def,stacks,SimEventBus::StatusChangeKind::Dispelled,nowSimMs);
      if(def->onExpire)
        def->onExpire(target,stacks);
      // Callback may have mutated actors (swap-remove or rehash); re-lookup by target safely.
      idx = findActorIndex(target);
      if(idx==InvalidActorIndex)
        return true;
      continue;
      }
    ++i;
    }
  eraseActorIfEmpty(target);
  return removedAny;
  }

size_t StatusEffectSystem::dispelByTag(Npc* target, uint32_t tagMask, uint64_t nowSimMs) {
  if(tagMask==0)
    return 0;
  const uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex || (actors[idx].combinedTags & tagMask)==0)
    return 0;
  CallbackGuard guard(*this);
  struct Removed final {
    const StatusDef* def    = nullptr;
    Npc*             source = nullptr;
    uint16_t         stacks = 0;
    };
  constexpr size_t StackCap = 8;
  std::array<Removed, StackCap> stackRemoved{};
  size_t                        stackCount = 0;
  std::vector<Removed>          heapRemoved;

  auto pushRemoved = [&](const Removed& r) {
    if(heapRemoved.empty()) {
      if(stackCount < StackCap) {
        stackRemoved[stackCount++] = r;
        } else {
        heapRemoved.reserve(StackCap * 2u);
        heapRemoved.insert(heapRemoved.end(), stackRemoved.begin(), stackRemoved.end());
        heapRemoved.push_back(r);
        }
      } else {
      heapRemoved.push_back(r);
      }
    };

  auto&        instances = actors[idx].instances;
  size_t       write     = 0;
  const size_t n         = instances.size();
  for(size_t read = 0; read < n; ++read) {
    auto& cur = instances[read];
    if((cur.def->tags & tagMask)!=0) {
      pushRemoved(Removed{cur.def, cur.source, cur.stacks});
      cancelInstanceTimers(cur);
      if(totalInstances>0)
        --totalInstances;
      } else {
      if(write != read)
        instances[write] = cur;
      ++write;
      }
    }
  const size_t removedCount = heapRemoved.empty() ? stackCount : heapRemoved.size();
  if(removedCount==0)
    return 0;
  instances.truncate(write);

  recomputeActor(target,actors[idx]);
  eraseActorIfEmpty(target);

  const Removed* remData = heapRemoved.empty() ? stackRemoved.data() : heapRemoved.data();
  for(size_t i = 0; i < removedCount; ++i) {
    const auto& r = remData[i];
    if(visualSink && (!r.def->vfx.empty() || !r.def->sfx.empty()))
      visualSink(target,r.source,*r.def,false);
    emitStatus(target,r.source,*r.def,r.stacks,SimEventBus::StatusChangeKind::Dispelled,nowSimMs);
    if(r.def->onExpire)
      r.def->onExpire(target,r.stacks);
    }
  return removedCount;
  }

void StatusEffectSystem::forget(Npc* target) {
  const uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex)
    return;
  for(auto& inst:actors[idx].instances) {
    cancelInstanceTimers(inst);
    if(totalInstances>0)
      --totalInstances;
    }
  eraseActorAt(idx);
  if(flagSink) {
    CallbackGuard guard(*this);
    flagSink(target,false);
    }
  }

void StatusEffectSystem::clear() {
  for(auto& state:actors) {
    for(auto& inst:state.instances)
      cancelInstanceTimers(inst);
    }
  auto oldActors = std::move(actors);
  actors.clear();
  actorBuckets.clear();
  totalInstances = 0;
  if(callbackDepth > 0u) {
    for(const auto& [key, slot] : defs) {
      (void)key;
      if(slot.retired) {
        retiredPrunePending = true;
        break;
        }
      }
    } else {
    for(auto it = defs.begin(); it != defs.end(); ) {
      if(it->second.retired)
        it = defs.erase(it);
      else
        ++it;
      }
    }
  if(flagSink) {
    CallbackGuard guard(*this);
    for(const auto& state:oldActors) {
      if(!flagSink)
        break;
      // Skip clobbering flag to false if an earlier flagSink callback re-applied a status to this actor.
      if(findActorIndex(state.target) == InvalidActorIndex)
        flagSink(state.target,false);
      }
    }
  }

void StatusEffectSystem::handleTick(Npc* target, uint64_t instanceId) {
  const uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex)
    return;
  CallbackGuard guard(*this);
  const StatusDef* def    = nullptr;
  Npc*             source = nullptr;
  uint16_t         stacks = 0;
  uint64_t         firedAt = 0;
  for(auto& inst:actors[idx].instances) {
    if(inst.instanceId==instanceId) {
      def     = inst.def;
      source  = inst.source;
      stacks  = inst.stacks;
      firedAt = inst.nextTickAtMs;
      if(def->tickIntervalMs>0)
        inst.nextTickAtMs += def->tickIntervalMs;
      break;
      }
    }
  if(def==nullptr)
    return;
  const int32_t hpDelta   = def->modifiers.hpTickDelta * int32_t(stacks);
  const int32_t manaDelta = def->modifiers.manaTickDelta * int32_t(stacks);
  if((hpDelta!=0 || manaDelta!=0) && tickSink)
    tickSink(target,hpDelta,manaDelta,source);
  emitStatus(target,source,*def,stacks,SimEventBus::StatusChangeKind::Ticked,firedAt);
  if(def->onTick)
    def->onTick(target,stacks,source);
  }

void StatusEffectSystem::handleExpire(Npc* target, uint64_t instanceId) {
  const uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex)
    return;
  CallbackGuard guard(*this);
  auto& instances = actors[idx].instances;
  for(size_t i=0; i<instances.size(); ++i) {
    if(instances[i].instanceId!=instanceId)
      continue;
    const StatusDef* def    = instances[i].def;
    Npc*             source = instances[i].source;
    const uint16_t   stacks = instances[i].stacks;
    const uint64_t   atMs   = instances[i].expiresAtMs;
    instances[i].expireHandle = {};
    cancelInstanceTimers(instances[i]);
    instances.eraseAt(i);
    if(totalInstances>0)
      --totalInstances;
    recomputeActor(target,actors[idx]);
    eraseActorIfEmpty(target);
    if(visualSink && (!def->vfx.empty() || !def->sfx.empty()))
      visualSink(target,source,*def,false);
    emitStatus(target,source,*def,stacks,SimEventBus::StatusChangeKind::Expired,atMs);
    if(def->onExpire)
      def->onExpire(target,stacks);
    return;
    }
  }

bool StatusEffectSystem::hasStatus(const Npc* target, std::string_view id) const {
  const uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex)
    return false;
  for(const auto& inst:actors[idx].instances)
    if(inst.def->id==id)
      return true;
  return false;
  }

bool StatusEffectSystem::hasTag(const Npc* target, uint32_t tagMask) const {
  if(tagMask==0)
    return false;
  const uint32_t idx = findActorIndex(target);
  return idx!=InvalidActorIndex && (actors[idx].combinedTags & tagMask)!=0;
  }

uint32_t StatusEffectSystem::controlFlags(const Npc* target) const noexcept {
  const uint32_t idx = findActorIndex(target);
  return idx!=InvalidActorIndex ? actors[idx].controlFlags : 0u;
  }

bool StatusEffectSystem::hasControlFlag(const Npc* target, uint32_t mask) const noexcept {
  if(mask==0u)
    return false;
  return (controlFlags(target) & mask) != 0u;
  }

uint16_t StatusEffectSystem::stacks(const Npc* target, std::string_view id) const {
  const uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex)
    return 0;
  uint16_t total = 0;
  for(const auto& inst:actors[idx].instances)
    if(inst.def->id==id)
      total = uint16_t(total + inst.stacks);
  return total;
  }

StatusModifiers StatusEffectSystem::modifiers(const Npc* target) const noexcept {
  const uint32_t idx = findActorIndex(target);
  return idx!=InvalidActorIndex ? actors[idx].cached : IdentityModifiers;
  }

std::vector<StatusEffectSystem::SavedInstance> StatusEffectSystem::snapshot(uint64_t nowSimMs) const {
  struct Ordered {
    uint64_t      instanceId = 0;
    SavedInstance saved;
    };
  std::vector<Ordered> ordered;
  ordered.reserve(totalInstances);
  for(const auto& state:actors) {
    for(const auto& inst:state.instances) {
      SavedInstance s;
      s.target    = state.target;
      s.source    = inst.source;
      s.statusId  = inst.def->id;
      s.stacks    = inst.stacks;
      s.magnitude = inst.magnitude;
      if(inst.expiresAtMs>0)
        s.remainingMs = inst.expiresAtMs>nowSimMs ? (inst.expiresAtMs - nowSimMs) : uint64_t(1);
      if(inst.def->tickIntervalMs>0 && inst.nextTickAtMs>0)
        s.nextTickInMs = inst.nextTickAtMs>nowSimMs ? (inst.nextTickAtMs - nowSimMs) : uint64_t(1);
      ordered.push_back(Ordered{inst.instanceId,std::move(s)});
      }
    }
  std::sort(ordered.begin(),ordered.end(),[](const Ordered& a, const Ordered& b) {
    return a.instanceId<b.instanceId;
    });
  std::vector<SavedInstance> out;
  out.reserve(ordered.size());
  for(auto& o:ordered)
    out.push_back(std::move(o.saved));
  return out;
  }

std::vector<StatusEffectSystem::SavedInstance> StatusEffectSystem::snapshotFor(const Npc* target, uint64_t nowSimMs) const {
  std::vector<SavedInstance> out;
  if(target==nullptr)
    return out;
  const uint32_t idx = findActorIndex(target);
  if(idx==InvalidActorIndex || actors[idx].instances.empty())
    return out;
  out.reserve(actors[idx].instances.size());
  for(const auto& inst:actors[idx].instances) {
    SavedInstance s;
    s.target    = const_cast<Npc*>(target);
    s.source    = inst.source;
    s.statusId  = inst.def->id;
    s.stacks    = inst.stacks;
    s.magnitude = inst.magnitude;
    if(inst.expiresAtMs>0)
      s.remainingMs = inst.expiresAtMs>nowSimMs ? (inst.expiresAtMs - nowSimMs) : uint64_t(1);
    if(inst.def->tickIntervalMs>0 && inst.nextTickAtMs>0)
      s.nextTickInMs = inst.nextTickAtMs>nowSimMs ? (inst.nextTickAtMs - nowSimMs) : uint64_t(1);
    out.push_back(std::move(s));
    }
  return out;
  }

bool StatusEffectSystem::restore(const SavedInstance& rec, uint64_t nowSimMs) {
  if(rec.target==nullptr || rec.statusId.empty())
    return false;
  const StatusDef* def = findDef(rec.statusId);
  if(def==nullptr)
    return false;
  if(isGuildImmune(*def, rec.target, bool(flagSink)))
    return false;
  ActiveInstance inst{};
  inst.instanceId = nextInstanceId++;
  inst.def        = def;
  inst.source     = rec.source;
  inst.stacks     = std::clamp<uint16_t>(rec.stacks,uint16_t(1),def->maxStacks);
  inst.magnitude  = rec.magnitude;
  const uint32_t idx = ensureActorIndex(rec.target);
  auto&          state = actors[idx];
  state.instances.push_back(inst);
  ++totalInstances;
  const uint64_t duration = rec.remainingMs>0 ? rec.remainingMs : (def->durationMs>0 ? uint64_t(1) : uint64_t(0));
  scheduleInstanceTimers(rec.target,state.instances.back(),nowSimMs,duration,rec.nextTickInMs);
  recomputeActor(rec.target,state);
  return true;
  }

StatusEffectSystem::FastForwardResult StatusEffectSystem::fastForwardAndRestore(
    Npc* target, const std::vector<SavedInstance>& saved, uint64_t elapsedMs, uint64_t nowSimMs) {
  FastForwardResult res;
  if(target==nullptr || saved.empty())
    return res;

  constexpr int64_t ClampLo = -1000000000ll;
  constexpr int64_t ClampHi =  1000000000ll;

  for(const auto& rec:saved) {
    if(rec.statusId.empty())
      continue;
    const StatusDef* def = findDef(rec.statusId);
    if(def==nullptr)
      continue;

    const uint16_t clampedStacks = std::clamp<uint16_t>(rec.stacks,uint16_t(1),def->maxStacks);
    const bool     timed         = rec.remainingMs>0;
    const bool     expired       = timed && elapsedMs>=rec.remainingMs;
    const uint64_t interval      = def->tickIntervalMs;
    const uint64_t firstDelay    = rec.nextTickInMs>0 ? rec.nextTickInMs : interval;

    uint64_t ticksFired = 0;
    if(interval>0 && elapsedMs>0) {
      // Matches live WorldScheduler ordering: expiration fires before a tick scheduled at the exact same ms.
      const uint64_t tickLimit = expired ? (rec.remainingMs - 1u) : elapsedMs;
      if(tickLimit>=firstDelay)
        ticksFired = 1u + (tickLimit - firstDelay)/interval;
      }

    if(ticksFired>0) {
      res.ticksApplied += ticksFired;
      if(tickSink) {
        const int64_t hpPerTick   = int64_t(def->modifiers.hpTickDelta) * int64_t(clampedStacks);
        const int64_t manaPerTick = int64_t(def->modifiers.manaTickDelta) * int64_t(clampedStacks);
        const uint64_t safeTicks  = std::min<uint64_t>(ticksFired,1000000u);
        const int32_t hpTotal     = int32_t(std::clamp<int64_t>(hpPerTick * int64_t(safeTicks),ClampLo,ClampHi));
        const int32_t manaTotal   = int32_t(std::clamp<int64_t>(manaPerTick * int64_t(safeTicks),ClampLo,ClampHi));
        if(hpTotal!=0 || manaTotal!=0)
          tickSink(target,hpTotal,manaTotal,nullptr);
        }
      }

    if(expired) {
      ++res.expired;
      continue;
      }

    SavedInstance adj = rec;
    adj.target      = target;
    adj.source      = nullptr; // Off-screen source pointer may no longer exist.
    adj.stacks      = clampedStacks;
    adj.remainingMs = timed ? (rec.remainingMs - elapsedMs) : uint64_t(0);
    if(interval>0) {
      // Exact phase: next tick occurs at firstDelay + ticksFired * interval relative to savedAt.
      const uint64_t nextAtRel = firstDelay + ticksFired * interval;
      adj.nextTickInMs = nextAtRel>elapsedMs ? (nextAtRel - elapsedMs) : uint64_t(1);
      } else {
      adj.nextTickInMs = 0;
      }

    if(restore(adj,nowSimMs))
      ++res.restored;
    }
  return res;
  }
