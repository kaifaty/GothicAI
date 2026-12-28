#include "worldobjects.h"
#include "world.h"
#include "game/serialize.h"
#include "graphics/effect.h"
#include "gameservices.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "world/objects/npc.h"
#include "world/objects/interactive.h"

#include <algorithm>

namespace {

StatusDef statusDefFromSpec(const modkit::StatusSpec& spec, const StatusDef* existing = nullptr) {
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
  def.vfx            = spec.vfx;
  def.sfx            = spec.sfx;
  def.aiStateHint    = spec.aiStateHint;
  def.controlFlag    = spec.controlFlag;
  def.controlFlagBit = parseStatusControlFlag(spec.controlFlag);
  def.immuneGuilds   = spec.immuneGuilds;
  if(existing != nullptr) {
    def.onApply  = existing->onApply;
    def.onTick   = existing->onTick;
    def.onExpire = existing->onExpire;
    }
  return def;
  }

void syncRegistryStatuses(const modkit::ContentRegistry& reg, StatusEffectSystem& statuses, bool mergeExistingOnly) {
  for(const auto& [id, entry] : reg.statusEffects()) {
    if(entry.disabled || entry.spec.id.empty())
      continue;
    const StatusDef* existing = statuses.findDef(entry.spec.id);
    if(mergeExistingOnly) {
      if(existing == nullptr)
        continue;
      // Preserve scripted gameplay fields (duration, stacking, tags, modifiers, callbacks)
      // and only merge missing visual/control/immunity metadata from ContentRegistry.
      StatusDef merged = *existing;
      if(merged.vfx.empty())
        merged.vfx = entry.spec.vfx;
      if(merged.sfx.empty())
        merged.sfx = entry.spec.sfx;
      if(merged.aiStateHint.empty())
        merged.aiStateHint = entry.spec.aiStateHint;
      if(merged.controlFlag.empty() && !entry.spec.controlFlag.empty()) {
        merged.controlFlag    = entry.spec.controlFlag;
        merged.controlFlagBit = parseStatusControlFlag(entry.spec.controlFlag);
        }
      if(merged.immuneGuilds.empty() && !entry.spec.immuneGuilds.empty())
        merged.immuneGuilds = entry.spec.immuneGuilds;
      statuses.registerDef(std::move(merged));
      continue;
      }
    statuses.registerDef(statusDefFromSpec(entry.spec, existing));
    }
  }

} // namespace

void WorldObjects::refreshAiStateStatus() {
  forEachStoredNpc([](Npc& npc) { npc.refreshAiStateStatus(); });
  }

void WorldObjects::syncModBindings() {
  if(modStatusSub) {
    eventBus.unsubscribe(modStatusSub);
    modStatusSub = {};
    }
  if(modDamageSub) {
    eventBus.unsubscribe(modDamageSub);
    modDamageSub = {};
    }
  if(modLifecycleSub) {
    eventBus.unsubscribe(modLifecycleSub);
    modLifecycleSub = {};
    }

  statusEffects.setVisualSink([](Npc* target, Npc* source, const StatusDef& def, bool apply) {
    if(target == nullptr)
      return;
    if(apply) {
      if(!def.vfx.empty()) {
        if(auto* gs = GameServices::tryInst()) {
          if(const VisualFx* vfx = gs->loadVisualFx(def.vfx)) {
            // The status owns damage and its timer. Reattaching its visual
            // must not install a second, ownerless spell collision zone.
            Effect effect(*vfx,target->world(),*target,SpellFxKey::Cast);
            effect.setPhysicsDisable();
            effect.setTarget(source ? source : target);
            effect.setActive(true);
            target->runEffect(std::move(effect));
            }
          }
        }
      if(!def.sfx.empty())
        target->emitSoundEffect(def.sfx, 2500.f, true);
      } else {
      if(!def.vfx.empty()) {
        if(auto* gs = GameServices::tryInst()) {
          if(const VisualFx* vfx = gs->loadVisualFx(def.vfx))
            target->stopEffect(*vfx);
          }
        }
      }
    });

  syncRegistryStatuses(owner.contentRegistry(), statusEffects, false);

  const uint64_t mobRev = owner.contentRegistry().mobRevision();
  if(syncedMobRegistryRevision != mobRev) {
    for(auto& i : interactiveObj)
      i->refreshSchemeCache();
    mobStateIndex.invalidate();
    syncedMobRegistryRevision = mobRev;
    }

  auto* mh = owner.modHost();
  if(mh == nullptr || !mh->hasMods()) {
    syncedModBindingsVersion = 0;
    return;
    }

  {
    modkit::RealWorldAdapter adapter(owner);
    mh->syncStatusDefs(adapter);
  }
  // Re-apply ContentRegistry visual/control metadata while keeping any Luau lifecycle callbacks.
  syncRegistryStatuses(owner.contentRegistry(), statusEffects, true);

  if(mh->hasStatusChangedListener()) {
    modStatusSub = eventBus.subscribeStatus([this](const SimEventBus::StatusChangedEvent& ev) {
      auto* host = owner.modHost();
      if(host == nullptr || !host->hasStatusChangedListener())
        return;
      modkit::RealWorldAdapter adapter(owner);
      const auto tgt = ev.target != nullptr ? ev.target->entityId() : modkit::EntityId{};
      const auto src = ev.source != nullptr ? ev.source->entityId() : modkit::EntityId{};
      host->dispatchStatusChanged(adapter, tgt, src, ev.statusId, ev.tagMask,
                                  ev.stacks, static_cast<uint8_t>(ev.kind), ev.tick);
      });
    }
  if(mh->hasSimDamageListener()) {
    modDamageSub = eventBus.subscribeDamage([this](const SimEventBus::DamageAppliedEvent& ev) {
      auto* host = owner.modHost();
      if(host == nullptr || !host->hasSimDamageListener())
        return;
      modkit::RealWorldAdapter adapter(owner);
      const auto vic = ev.victim   != nullptr ? ev.victim->entityId()   : modkit::EntityId{};
      const auto atk = ev.attacker != nullptr ? ev.attacker->entityId() : modkit::EntityId{};
      host->dispatchSimDamage(adapter, vic, atk, ev.amount, ev.spellId,
                              ev.critical, ev.killed, ev.unconscious, ev.tick);
      });
    }
  if(mh->hasNpcLifecycleListener()) {
    modLifecycleSub = eventBus.subscribeLifecycle([this](const SimEventBus::NpcLifecycleEvent& ev) {
      auto* host = owner.modHost();
      if(host == nullptr || !host->hasNpcLifecycleListener())
        return;
      modkit::RealWorldAdapter adapter(owner);
      const auto npcId = ev.npc != nullptr ? ev.npc->entityId() : modkit::EntityId{};
      host->dispatchNpcLifecycle(adapter, npcId, static_cast<uint8_t>(ev.kind), ev.tick);
      });
    }

  syncedModBindingsVersion = mh->bindingsRevision();
  }

void WorldObjects::syncModBindingsIfNeeded() {
  const auto* mh = owner.modHost();
  if(mh == nullptr || !mh->hasMods()) {
    if(syncedModBindingsVersion != 0) {
      syncModBindings();
      return;
      }
    for(const auto& [id, entry] : owner.contentRegistry().statusEffects()) {
      if(!entry.disabled && !entry.spec.id.empty()) {
        if(statusEffects.findDef(entry.spec.id) == nullptr)
          syncModBindings();
        break;
        }
      }
    return;
    }
  if(syncedModBindingsVersion != mh->bindingsRevision())
    syncModBindings();
  }

void WorldObjects::saveStatusEffects(Serialize& fout) const {
  if(statusEffects.activeInstanceCount() == 0)
    return;
  const auto snap = statusEffects.snapshot(owner.tickCount());
  if(snap.empty())
    return;
  fout.setEntry("worlds/", fout.worldName(), "/status-effects");
  fout.write(uint16_t(1), static_cast<uint32_t>(snap.size()));
  for(const auto& rec : snap)
    fout.write(rec.target, rec.source, rec.statusId, rec.stacks, rec.magnitude,
               rec.remainingMs, rec.nextTickInMs);
  }

void WorldObjects::loadStatusEffects(Serialize& fin) {
  // Always sync mod-defined and built-in elemental statuses before restoring active instances.
  syncModBindings();
  World::registerElementalStatusDefs(statusEffects);

  if(!fin.setEntry("worlds/", fin.worldName(), "/status-effects"))
    return;
  uint16_t version = 0;
  uint32_t count   = 0;
  fin.read(version, count);
  if(version != 1 || count > 250000u)
    return;
  const uint64_t now = owner.tickCount();
  for(uint32_t i = 0; i < count; ++i) {
    StatusEffectSystem::SavedInstance rec;
    fin.read(rec.target, rec.source, rec.statusId, rec.stacks, rec.magnitude,
             rec.remainingMs, rec.nextTickInMs);
    if(rec.target == nullptr || rec.statusId.empty())
      continue;
    statusEffects.restore(rec, now);
    }
  }
