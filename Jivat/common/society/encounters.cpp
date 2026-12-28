#include "encounters.h"

#include <stdexcept>
#include <utility>

namespace Society::Combat {

void Encounters::insert(uint32_t id, Encounter encounter) {
  const auto due = nextEventAt(encounter);
  if(encounter.now()!=now_ || (due && *due<now_) || slotById_.contains(id))
    throw std::invalid_argument("cannot schedule encounter at this clock or identity");
  for(const auto& actor : encounter.actors())
    if(owners_.contains(actor.id))
      throw std::invalid_argument("combatant already belongs to an encounter");

  uint32_t slotIdx = 0;
  if(!freeSlots_.empty()) {
    slotIdx = freeSlots_.back();
    freeSlots_.pop_back();
    } else {
    slotIdx = uint32_t(slots_.size());
    slots_.emplace_back();
    }
  auto& slot = slots_[slotIdx];
  slot.id         = id;
  slot.heapHandle = DeadlineHeap::InvalidHandle;
  slot.encounter.emplace(std::move(encounter));
  slotById_.emplace(id,slotIdx);
  for(const auto& actor : slot.encounter->actors())
    owners_.emplace(actor.id,id);
  if(due)
    slot.heapHandle = pending_.push(*due,slotIdx,id);
  }

const Encounter& Encounters::at(uint32_t id) const {
  return *slots_[slotById_.at(id)].encounter;
  }

std::optional<uint32_t> Encounters::owner(uint32_t actor) const {
  const auto it = owners_.find(actor);
  if(it==owners_.end())
    return {};
  return it->second;
  }

std::optional<Millis> Encounters::nextAt() const {
  if(pending_.empty())
    return {};
  return pending_.topTime();
  }

std::optional<std::pair<uint32_t,const Event*>> Encounters::runNext(Millis horizon) {
  if(horizon<now_)
    throw std::invalid_argument("encounter clock moved backwards");
  if(pending_.empty() || pending_.topTime()>horizon) {
    now_ = horizon;
    return {};
    }
  const auto& top = pending_.top();
  const Millis when = top.due;
  const uint32_t slotIdx = top.payload;
  auto& slot = slots_[slotIdx];
  const uint32_t id = slot.id;
  auto& encounter = *slot.encounter;
  const auto& event = step(encounter);
  now_ = when;
  if(const auto next = nextEventAt(encounter)) {
    pending_.update(slot.heapHandle,*next,id);
    } else {
    pending_.pop();
    slot.heapHandle = DeadlineHeap::InvalidHandle;
    }
  return std::pair{id,&event};
  }

Encounter Encounters::take(uint32_t id) {
  const auto it = slotById_.find(id);
  if(it==slotById_.end())
    throw std::out_of_range("unknown encounter identity");
  const uint32_t slotIdx = it->second;
  auto& slot = slots_[slotIdx];
  if(slot.heapHandle!=DeadlineHeap::InvalidHandle) {
    pending_.erase(slot.heapHandle);
    slot.heapHandle = DeadlineHeap::InvalidHandle;
    }
  auto encounter = std::move(*slot.encounter);
  slot.encounter.reset();
  for(const auto& actor : encounter.actors())
    owners_.erase(actor.id);
  slotById_.erase(it);
  freeSlots_.push_back(slotIdx);
  return encounter;
  }

}
