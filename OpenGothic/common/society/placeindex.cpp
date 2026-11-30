#include "core.h"

namespace Society::detail {

// A refill used to recheck every waiter, including those who could evict
// a newly chosen holder elsewhere. Keep just the queues a refill can serve.
void changedPlace(Sim& sim, uint32_t target) {
  auto& idx=sim.places;
  const auto used=targetIsPoint(target) ? sim.s.pointUse[targetId(target)] : sim.s.objectUse[target];
  const bool evictable=idx.chosen.contains(target);
  for(auto i=idx.waiters.lower_bound({target,0}); i!=idx.waiters.end() && i->first.first==target; ++i) {
    if(evictable || used<sim.world->config.objectKinds.capacity[i->first.second])
      idx.available.insert(i->first); else
      idx.available.erase(i->first);
    }
  }

void waitAt(Sim& sim, uint32_t npc, uint32_t target, uint16_t kind) {
  auto& idx=sim.places;
  const PlaceIndex::Slot slot{target,kind};
  if(idx.waiters[slot].insert(npc).second)
    idx.waitingAt[npc].push_back(slot);
  }

void stopWaiting(Sim& sim, uint32_t npc) {
  auto& idx=sim.places;
  const auto row=idx.waitingAt.find(npc);
  if(row==idx.waitingAt.end())
    return;
  for(const auto& slot:row->second) {
    auto q=idx.waiters.find(slot);
    q->second.erase(npc);
    if(q->second.empty()) {
      idx.available.erase(slot);
      idx.waiters.erase(q);
      }
    }
  idx.waitingAt.erase(row);
  }

void rebuildPlaces(Sim& sim) {
  sim.places={};
  const auto& s=sim.s;
  const auto& w=*sim.world;
  for(uint32_t id=0; id<s.mode.size(); ++id) {
    if(Mode(s.mode[id])==Mode::Chosen) {
      const auto t=targetOf(OptionType(s.actType[id]),s.actObject[id],s.actPoint[id]);
      sim.places.chosen[t].insert(id);
      }
    if(!s.routineWait[id])
      continue;
    const auto entry=entryPoint(sim,id,s.stateEntry[id]);
    for(auto ref:{entry,s.place[id]}) {
      if(ref==NoPoint)
        continue;
      for(uint32_t k=w.spotBegin[ref]; k<w.spotBegin[ref+1]; ++k) {
        const auto kind=w.spotKind[k];
        if(w.kindState[kind]==s.state[id] || w.kindState[kind]==w.followState[s.state[id]])
          waitAt(sim,id,w.spots[k],kind);
        }
      }
    }
  for(const auto& [slot,queue]:sim.places.waiters)
    changedPlace(sim,slot.first);
  }

}
