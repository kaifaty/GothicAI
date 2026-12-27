#include "worldadapter.h"
#include "modhost.h"
#include "world/world.h"
#include "world/objects/npc.h"

#include <algorithm>

namespace modkit {

namespace {

StatusDef toStatusDef(const StatusSpec& spec) {
  StatusDef def;
  def.id             = spec.id;
  def.tags           = spec.tags;
  def.dispelsTags    = spec.dispelsTags;
  def.blockedByTags  = spec.blockedByTags;
  def.stackPolicy    = static_cast<StatusStackPolicy>(std::min<uint8_t>(spec.stackPolicy, 3u));
  def.maxStacks      = std::max<uint16_t>(1u, spec.maxStacks);
  def.durationMs     = spec.durationMs;
  def.tickIntervalMs = spec.tickIntervalMs;
  def.magnitude      = spec.magnitude;
  def.modifiers.damageOutgoingScale = spec.damageOutgoingScale;
  def.modifiers.damageIncomingScale = spec.damageIncomingScale;
  def.modifiers.moveSpeedScale      = spec.moveSpeedScale;
  def.modifiers.staminaRegenScale   = spec.staminaRegenScale;
  def.modifiers.armorFlat           = spec.armorFlat;
  def.modifiers.hpTickDelta         = spec.hpTickDelta;
  def.modifiers.manaTickDelta       = spec.manaTickDelta;
  def.vfx                           = spec.vfx;
  def.sfx                           = spec.sfx;
  def.aiStateHint                   = spec.aiStateHint;
  def.controlFlag                   = spec.controlFlag;
  def.controlFlagBit                = parseStatusControlFlag(spec.controlFlag);
  def.immuneGuilds                  = spec.immuneGuilds;
  return def;
  }

StatusModSummary toModSummary(const StatusModifiers& m) noexcept {
  StatusModSummary out;
  out.damageOutgoingScale = m.damageOutgoingScale;
  out.damageIncomingScale = m.damageIncomingScale;
  out.moveSpeedScale      = m.moveSpeedScale;
  out.staminaRegenScale   = m.staminaRegenScale;
  out.armorFlat           = m.armorFlat;
  return out;
  }

} // namespace

// --- RealWorldAdapter status bridge ---

bool RealWorldAdapter::registerStatusDef(const StatusSpec& spec) {
  return wrld.statuses().registerDef(toStatusDef(spec));
  }

void RealWorldAdapter::pruneStatusDefs(const std::unordered_set<std::string>& keepIds) {
  wrld.statuses().pruneDefs(keepIds);
  }

uint8_t RealWorldAdapter::applyStatus(EntityId target, std::string_view statusId,
                                      EntityId source, uint64_t durationOverrideMs,
                                      float magnitudeOverride) {
  auto* tgt = wrld.findNpcByEntityId(target);
  if(tgt == nullptr)
    return static_cast<uint8_t>(StatusEffectSystem::ApplyResult::InvalidTarget);
  auto* src = source.valid() ? wrld.findNpcByEntityId(source) : nullptr;
  const auto res = wrld.statuses().apply(tgt, statusId, wrld.tickCount(), src,
                                         durationOverrideMs, magnitudeOverride);
  return static_cast<uint8_t>(res);
  }

bool RealWorldAdapter::removeStatus(EntityId target, std::string_view statusId) {
  auto* tgt = wrld.findNpcByEntityId(target);
  if(tgt == nullptr)
    return false;
  return wrld.statuses().remove(tgt, statusId, wrld.tickCount());
  }

size_t RealWorldAdapter::dispelStatusByTag(EntityId target, uint32_t tagMask) {
  auto* tgt = wrld.findNpcByEntityId(target);
  if(tgt == nullptr)
    return 0;
  return wrld.statuses().dispelByTag(tgt, tagMask, wrld.tickCount());
  }

bool RealWorldAdapter::hasStatus(EntityId target, std::string_view statusId) const {
  const auto* tgt = wrld.findNpcByEntityId(target);
  if(tgt == nullptr)
    return false;
  return wrld.statuses().hasStatus(tgt, statusId);
  }

bool RealWorldAdapter::hasStatusTag(EntityId target, uint32_t tagMask) const {
  const auto* tgt = wrld.findNpcByEntityId(target);
  if(tgt == nullptr)
    return false;
  return wrld.statuses().hasTag(tgt, tagMask);
  }

uint16_t RealWorldAdapter::statusStacks(EntityId target, std::string_view statusId) const {
  const auto* tgt = wrld.findNpcByEntityId(target);
  if(tgt == nullptr)
    return 0;
  return wrld.statuses().stacks(tgt, statusId);
  }

StatusModSummary RealWorldAdapter::statusModifiers(EntityId target) const {
  const auto* tgt = wrld.findNpcByEntityId(target);
  if(tgt == nullptr)
    return StatusModSummary{};
  return toModSummary(wrld.statuses().modifiers(tgt));
  }

// --- HeadlessWorldAdapter status & SimEventBus bridge ---

HeadlessWorldAdapter::~HeadlessWorldAdapter() {
  statusSystem.clear();
  simScheduler.clear();
  simEvents.clear();
  }

void HeadlessWorldAdapter::initStatusRuntime() {
  statusSystem.setTickSink([this](Npc* npc, int32_t hpDelta, int32_t manaDelta, Npc*) {
    const EntityId id = entityIdFor(npc);
    auto* a = findActor(id);
    if(a == nullptr)
      return;
    if(hpDelta != 0) {
      int32_t cur = a->attrs["hp"];
      const int32_t maxHp = a->attrs.count("hp_max") ? a->attrs["hp_max"] : 100;
      if(cur > 0 || hpDelta > 0) {
        cur = std::clamp(cur + hpDelta, 0, std::max(0, maxHp));
        a->attrs["hp"] = cur;
        }
      }
    if(manaDelta != 0) {
      int32_t cur = a->attrs["mana"];
      const int32_t maxMana = a->attrs.count("mana_max") ? a->attrs["mana_max"] : 50;
      cur = std::clamp(cur + manaDelta, 0, std::max(0, maxMana));
      a->attrs["mana"] = cur;
      }
    });
  }

void HeadlessWorldAdapter::forgetActorStatus(const Actor* actor) {
  if(actor == nullptr)
    return;
  auto* ptr = const_cast<Npc*>(reinterpret_cast<const Npc*>(actor));
  statusSystem.forget(ptr);
  if(simEvents.hasLifecycleListeners())
    simEvents.emitLifecycle(SimEventBus::NpcLifecycleEvent{ptr, SimEventBus::LifecycleKind::Destroyed, currentTimeMs});
  npcPtrToEntity.erase(ptr);
  }

Npc* HeadlessWorldAdapter::npcHandleFor(EntityId entity) const noexcept {
  auto it = actors.find(entity.raw);
  if(it == actors.end())
    return nullptr;
  return const_cast<Npc*>(reinterpret_cast<const Npc*>(&it->second));
  }

EntityId HeadlessWorldAdapter::entityIdFor(const Npc* handle) const noexcept {
  if(handle == nullptr)
    return EntityId{};
  auto it = npcPtrToEntity.find(handle);
  return it == npcPtrToEntity.end() ? EntityId{} : it->second;
  }

bool HeadlessWorldAdapter::registerStatusDef(const StatusSpec& spec) {
  return statusSystem.registerDef(toStatusDef(spec));
  }

void HeadlessWorldAdapter::pruneStatusDefs(const std::unordered_set<std::string>& keepIds) {
  statusSystem.pruneDefs(keepIds);
  }

uint8_t HeadlessWorldAdapter::applyStatus(EntityId target, std::string_view statusId,
                                          EntityId source, uint64_t durationOverrideMs,
                                          float magnitudeOverride) {
  auto* tgt = npcHandleFor(target);
  const auto* actor = findActor(target);
  if(tgt == nullptr || actor == nullptr)
    return static_cast<uint8_t>(StatusEffectSystem::ApplyResult::InvalidTarget);
  if(const StatusDef* def = statusSystem.findDef(statusId);
     def != nullptr && !def->immuneGuilds.empty() && actor->guild >= 0) {
    const uint32_t g = static_cast<uint32_t>(actor->guild);
    if(std::find(def->immuneGuilds.begin(), def->immuneGuilds.end(), g) != def->immuneGuilds.end())
      return static_cast<uint8_t>(StatusEffectSystem::ApplyResult::Blocked);
    }
  auto* src = source.valid() ? npcHandleFor(source) : nullptr;
  const auto res = statusSystem.apply(tgt, statusId, currentTimeMs, src,
                                      durationOverrideMs, magnitudeOverride);
  return static_cast<uint8_t>(res);
  }

bool HeadlessWorldAdapter::removeStatus(EntityId target, std::string_view statusId) {
  auto* tgt = npcHandleFor(target);
  if(tgt == nullptr)
    return false;
  return statusSystem.remove(tgt, statusId, currentTimeMs);
  }

size_t HeadlessWorldAdapter::dispelStatusByTag(EntityId target, uint32_t tagMask) {
  auto* tgt = npcHandleFor(target);
  if(tgt == nullptr)
    return 0;
  return statusSystem.dispelByTag(tgt, tagMask, currentTimeMs);
  }

bool HeadlessWorldAdapter::hasStatus(EntityId target, std::string_view statusId) const {
  const auto* tgt = npcHandleFor(target);
  if(tgt == nullptr)
    return false;
  return statusSystem.hasStatus(tgt, statusId);
  }

bool HeadlessWorldAdapter::hasStatusTag(EntityId target, uint32_t tagMask) const {
  const auto* tgt = npcHandleFor(target);
  if(tgt == nullptr)
    return false;
  return statusSystem.hasTag(tgt, tagMask);
  }

uint16_t HeadlessWorldAdapter::statusStacks(EntityId target, std::string_view statusId) const {
  const auto* tgt = npcHandleFor(target);
  if(tgt == nullptr)
    return 0;
  return statusSystem.stacks(tgt, statusId);
  }

StatusModSummary HeadlessWorldAdapter::statusModifiers(EntityId target) const {
  const auto* tgt = npcHandleFor(target);
  if(tgt == nullptr)
    return StatusModSummary{};
  return toModSummary(statusSystem.modifiers(tgt));
  }

void HeadlessWorldAdapter::advanceWorldSim(uint64_t dtMs) {
  currentTimeMs += dtMs;
  simScheduler.advanceSim(currentTimeMs);
  }

void HeadlessWorldAdapter::bindModHost(ModHost& host) {
  if(modStatusSub) {
    simEvents.unsubscribe(modStatusSub);
    modStatusSub = {};
    }
  if(modDamageSub) {
    simEvents.unsubscribe(modDamageSub);
    modDamageSub = {};
    }
  if(modLifecycleSub) {
    simEvents.unsubscribe(modLifecycleSub);
    modLifecycleSub = {};
    }

  host.syncStatusDefs(*this);

  if(host.hasStatusChangedListener()) {
    modStatusSub = simEvents.subscribeStatus([this, &host](const SimEventBus::StatusChangedEvent& ev) {
      host.dispatchStatusChanged(*this, entityIdFor(ev.target), entityIdFor(ev.source),
                                 ev.statusId, ev.tagMask, ev.stacks,
                                 static_cast<uint8_t>(ev.kind), ev.tick);
      });
    }
  if(host.hasSimDamageListener()) {
    modDamageSub = simEvents.subscribeDamage([this, &host](const SimEventBus::DamageAppliedEvent& ev) {
      host.dispatchSimDamage(*this, entityIdFor(ev.victim), entityIdFor(ev.attacker),
                             ev.amount, ev.spellId, ev.critical, ev.killed, ev.unconscious, ev.tick);
      });
    }
  if(host.hasNpcLifecycleListener()) {
    modLifecycleSub = simEvents.subscribeLifecycle([this, &host](const SimEventBus::NpcLifecycleEvent& ev) {
      host.dispatchNpcLifecycle(*this, entityIdFor(ev.npc), static_cast<uint8_t>(ev.kind), ev.tick);
      });
    }
  }

} // namespace modkit
