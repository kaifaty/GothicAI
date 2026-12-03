#include "worldobjects.h"
#include "world.h"
#include "game/serialize.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "world/objects/npc.h"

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

  auto* mh = owner.modHost();
  if(mh == nullptr || !mh->hasMods()) {
    syncedModBindingsVersion = 0;
    return;
    }

  {
    modkit::RealWorldAdapter adapter(owner);
    mh->syncStatusDefs(adapter);
  }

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
    if(syncedModBindingsVersion != 0)
      syncModBindings();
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
