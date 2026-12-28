#include "simeventbus.h"

SimEventBus::Subscription SimEventBus::subscribeDamage(DamageCallback cb) {
  if(!cb)
    return {};
  return Subscription{ChannelKind::Damage,damageChannel.add(nextId++,std::move(cb))};
  }

SimEventBus::Subscription SimEventBus::subscribeStatus(StatusCallback cb) {
  if(!cb)
    return {};
  return Subscription{ChannelKind::Status,statusChannel.add(nextId++,std::move(cb))};
  }

SimEventBus::Subscription SimEventBus::subscribeLifecycle(LifecycleCallback cb) {
  if(!cb)
    return {};
  return Subscription{ChannelKind::Lifecycle,lifecycleChannel.add(nextId++,std::move(cb))};
  }

bool SimEventBus::unsubscribe(Subscription sub) {
  if(!sub)
    return false;
  switch(sub.channel) {
    case ChannelKind::Damage:    return damageChannel.remove(sub.id);
    case ChannelKind::Status:    return statusChannel.remove(sub.id);
    case ChannelKind::Lifecycle: return lifecycleChannel.remove(sub.id);
    }
  return false;
  }

void SimEventBus::emitDamage(const DamageAppliedEvent& evt) {
  damageChannel.emit(evt);
  }

void SimEventBus::emitStatus(const StatusChangedEvent& evt) {
  statusChannel.emit(evt);
  }

void SimEventBus::emitLifecycle(const NpcLifecycleEvent& evt) {
  lifecycleChannel.emit(evt);
  }

void SimEventBus::clear() noexcept {
  damageChannel.clear();
  statusChannel.clear();
  lifecycleChannel.clear();
  }
