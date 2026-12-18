#include "core.h"

#include <algorithm>
#include <cstring>

namespace Society {

bool FlatSortedIds::insert(uint32_t v) {
  if(chunks.empty()) {
    Chunk c;
    c.maxVal  = v;
    c.count   = 1;
    c.data[0] = v;
    chunks.push_back(c);
    total = 1;
    return true;
    }

  // O(1) fast path for monotonic arrivals (common during mass shifts).
  auto& last = chunks.back();
  if(v>last.maxVal) {
    if(last.count<ChunkCap) {
      last.data[last.count++] = v;
      last.maxVal             = v;
      } else {
      Chunk c;
      c.maxVal  = v;
      c.count   = 1;
      c.data[0] = v;
      chunks.push_back(c);
      }
    ++total;
    return true;
    }

  auto cit = std::lower_bound(chunks.begin(),chunks.end(),v,
                              [](const Chunk& c, uint32_t val) { return c.maxVal<val; });
  size_t ci = size_t(cit - chunks.begin());
  if(ci>=chunks.size())
    ci = chunks.size()-1;

  auto& cur = chunks[ci];
  auto* beg = cur.data.data();
  auto* end = beg + cur.count;
  auto* it  = std::lower_bound(beg,end,v);
  if(it!=end && *it==v)
    return false;
  size_t pos = size_t(it - beg);

  if(cur.count==ChunkCap) {
    constexpr uint16_t Half = ChunkCap/2;
    Chunk right;
    right.count = uint16_t(ChunkCap - Half);
    std::memcpy(right.data.data(),cur.data.data()+Half,size_t(right.count)*sizeof(uint32_t));
    right.maxVal = right.data[right.count-1];
    cur.count    = Half;
    cur.maxVal   = cur.data[Half-1];
    chunks.insert(chunks.begin()+ptrdiff_t(ci+1),right);
    if(pos>Half) {
      ++ci;
      pos -= Half;
      }
    }

  auto& dst = chunks[ci];
  if(pos<dst.count)
    std::memmove(dst.data.data()+pos+1,dst.data.data()+pos,size_t(dst.count-pos)*sizeof(uint32_t));
  dst.data[pos] = v;
  ++dst.count;
  dst.maxVal = dst.data[dst.count-1];
  ++total;
  return true;
  }

bool FlatSortedIds::erase(uint32_t v) {
  if(chunks.empty() || v>chunks.back().maxVal)
    return false;
  auto cit = std::lower_bound(chunks.begin(),chunks.end(),v,
                              [](const Chunk& c, uint32_t val) { return c.maxVal<val; });
  if(cit==chunks.end())
    return false;
  auto& cur = *cit;
  auto* beg = cur.data.data();
  auto* end = beg + cur.count;
  auto* it  = std::lower_bound(beg,end,v);
  if(it==end || *it!=v)
    return false;
  const size_t pos = size_t(it - beg);
  if(pos+1<cur.count)
    std::memmove(beg+pos,beg+pos+1,size_t(cur.count-pos-1)*sizeof(uint32_t));
  --cur.count;
  --total;
  if(cur.count==0)
    chunks.erase(cit);
  else
    cur.maxVal = cur.data[cur.count-1];
  return true;
  }

uint32_t FlatSortedIds::lowerBoundExcept(uint32_t minVal, uint32_t skip) const noexcept {
  if(chunks.empty() || chunks.back().maxVal<minVal)
    return NoNpc;
  auto cit = std::lower_bound(chunks.begin(),chunks.end(),minVal,
                              [](const Chunk& c, uint32_t val) { return c.maxVal<val; });
  if(cit==chunks.end())
    return NoNpc;
  const auto* beg = cit->data.data();
  const auto* end = beg + cit->count;
  const auto* it  = std::lower_bound(beg,end,minVal);
  if(it==end)
    return NoNpc;
  if(*it!=skip)
    return *it;
  if(it+1<end)
    return *(it+1);
  if(cit+1!=chunks.end())
    return (cit+1)->data[0];
  return NoNpc;
  }

bool SmallUintVec::insertSorted(uint32_t v) {
  if(spill.empty()) {
    auto* beg = inlineData;
    auto* end = inlineData + inlineCount;
    auto* it  = std::lower_bound(beg,end,v);
    if(it!=end && *it==v)
      return false;
    const size_t pos = size_t(it - beg);
    if(inlineCount<InlineCap) {
      if(pos<inlineCount)
        std::memmove(inlineData+pos+1,inlineData+pos,size_t(inlineCount-pos)*sizeof(uint32_t));
      inlineData[pos] = v;
      ++inlineCount;
      return true;
      }
    spill.reserve(InlineCap*2);
    spill.assign(beg,end);
    inlineCount = 0;
    spill.insert(spill.begin()+ptrdiff_t(pos),v);
    return true;
    }
  auto it = std::lower_bound(spill.begin(),spill.end(),v);
  if(it!=spill.end() && *it==v)
    return false;
  spill.insert(it,v);
  return true;
  }

bool SmallUintVec::eraseSorted(uint32_t v) {
  if(spill.empty()) {
    auto* beg = inlineData;
    auto* end = inlineData + inlineCount;
    auto* it  = std::lower_bound(beg,end,v);
    if(it==end || *it!=v)
      return false;
    const size_t pos = size_t(it - beg);
    if(pos+1<inlineCount)
      std::memmove(inlineData+pos,inlineData+pos+1,size_t(inlineCount-pos-1)*sizeof(uint32_t));
    --inlineCount;
    return true;
    }
  auto it = std::lower_bound(spill.begin(),spill.end(),v);
  if(it==spill.end() || *it!=v)
    return false;
  spill.erase(it);
  if(spill.size()<=InlineCap) {
    inlineCount = uint32_t(spill.size());
    if(inlineCount>0)
      std::memcpy(inlineData,spill.data(),size_t(inlineCount)*sizeof(uint32_t));
    spill.clear();
    }
  return true;
  }

bool SmallUintVec::pushUnique(uint32_t v) {
  const uint32_t* p = data();
  const size_t    n = size();
  for(size_t i=0; i<n; ++i)
    if(p[i]==v)
      return false;
  if(spill.empty()) {
    if(inlineCount<InlineCap) {
      inlineData[inlineCount++] = v;
      return true;
      }
    spill.reserve(InlineCap*2);
    spill.assign(inlineData,inlineData+inlineCount);
    inlineCount = 0;
    }
  spill.push_back(v);
  return true;
  }

bool SmallUintVec::eraseUnordered(uint32_t v) {
  if(spill.empty()) {
    for(uint32_t i=0; i<inlineCount; ++i) {
      if(inlineData[i]==v) {
        inlineData[i] = inlineData[--inlineCount];
        return true;
        }
      }
    return false;
    }
  for(size_t i=0; i<spill.size(); ++i) {
    if(spill[i]==v) {
      spill[i] = spill.back();
      spill.pop_back();
      if(spill.size()<=InlineCap) {
        inlineCount = uint32_t(spill.size());
        if(inlineCount>0)
          std::memcpy(inlineData,spill.data(),size_t(inlineCount)*sizeof(uint32_t));
        spill.clear();
        }
      return true;
      }
    }
  return false;
  }

void PlaceIndex::clear() {
  waiterPool.clear();
  freeWaiterSlots.clear();
  waiterBySlot.clear();
  waitersByTarget.clear();
  waitingHead.clear();
  waitLinks.clear();
  freeWaitLinks.clear();
  chosen.clear();
  available.clear();
  }

void PlaceIndex::trim() {
  if(waiterBySlot.empty()) {
    std::vector<WaiterSlot>().swap(waiterPool);
    std::vector<uint32_t>().swap(freeWaiterSlots);
    std::unordered_map<uint64_t,uint32_t>().swap(waiterBySlot);
    std::unordered_map<uint32_t,SmallUintVec>().swap(waitersByTarget);
    std::vector<uint32_t>().swap(waitingHead);
    std::vector<WaitLink>().swap(waitLinks);
    std::vector<uint32_t>().swap(freeWaitLinks);
    std::vector<uint32_t>().swap(available);
    } else {
    if(waitingHead.capacity()>waitingHead.size()+64)
      waitingHead.shrink_to_fit();
    if(freeWaitLinks.empty() && freeWaitLinks.capacity()>64)
      std::vector<uint32_t>().swap(freeWaitLinks);
    }
  if(chosen.empty()) {
    std::unordered_map<uint32_t,SmallUintVec>().swap(chosen);
    } else {
    for(auto& [_,v]:chosen)
      if(v.spill.empty() && v.spill.capacity()>0)
        std::vector<uint32_t>().swap(v.spill);
    }
  }

void PlaceIndex::addChosen(uint32_t target, uint32_t npc) {
  chosen[target].insertSorted(npc);
  }

void PlaceIndex::removeChosen(uint32_t target, uint32_t npc) {
  auto it = chosen.find(target);
  if(it==chosen.end())
    return;
  it->second.eraseSorted(npc);
  if(it->second.empty())
    chosen.erase(it);
  }

bool PlaceIndex::hasChosen(uint32_t target) const noexcept {
  return chosen.find(target)!=chosen.end();
  }

uint32_t PlaceIndex::firstChosen(uint32_t target) const noexcept {
  auto it = chosen.find(target);
  if(it==chosen.end() || it->second.empty())
    return NoNpc;
  return it->second.front();
  }

void PlaceIndex::setSlotAvailable(uint32_t slotIdx, bool avail) {
  auto& entry = waiterPool[slotIdx];
  if(avail) {
    if(!entry.inAvailable) {
      entry.availPos    = uint32_t(available.size());
      entry.inAvailable = true;
      available.push_back(slotIdx);
      }
    } else if(entry.inAvailable) {
    const uint32_t pos  = entry.availPos;
    const uint32_t last = available.back();
    available[pos]      = last;
    waiterPool[last].availPos = pos;
    available.pop_back();
    entry.inAvailable = false;
    entry.availPos    = 0;
    }
  }

void PlaceIndex::addWaiter(uint32_t npc, uint32_t target, uint16_t kind) {
  const uint64_t key = packSlot(target,kind);
  uint32_t slotIdx   = 0;
  auto [it,inserted] = waiterBySlot.try_emplace(key,0u);
  if(inserted) {
    if(!freeWaiterSlots.empty()) {
      slotIdx = freeWaiterSlots.back();
      freeWaiterSlots.pop_back();
      } else {
      slotIdx = uint32_t(waiterPool.size());
      waiterPool.emplace_back();
      }
    it->second = slotIdx;
    auto& entry = waiterPool[slotIdx];
    entry.target      = target;
    entry.kind        = kind;
    entry.alive       = true;
    entry.inAvailable = false;
    entry.availPos    = 0;
    entry.queue.chunks.clear();
    entry.queue.total = 0;
    waitersByTarget[target].pushUnique(slotIdx);
    } else {
    slotIdx = it->second;
    }

  if(waiterPool[slotIdx].queue.insert(npc)) {
    if(npc>=waitingHead.size())
      waitingHead.resize(size_t(npc)+1,NoNpc);
    uint32_t linkIdx = 0;
    if(!freeWaitLinks.empty()) {
      linkIdx = freeWaitLinks.back();
      freeWaitLinks.pop_back();
      waitLinks[linkIdx] = WaitLink{slotIdx,waitingHead[npc]};
      } else {
      linkIdx = uint32_t(waitLinks.size());
      waitLinks.push_back(WaitLink{slotIdx,waitingHead[npc]});
      }
    waitingHead[npc] = linkIdx;
    }
  }

void PlaceIndex::removeWaiter(uint32_t npc) {
  if(npc>=waitingHead.size())
    return;
  uint32_t link = waitingHead[npc];
  if(link==NoNpc)
    return;
  waitingHead[npc] = NoNpc;
  while(link!=NoNpc) {
    const uint32_t slotIdx = waitLinks[link].slotIdx;
    const uint32_t next    = waitLinks[link].next;
    freeWaitLinks.push_back(link);
    auto& entry = waiterPool[slotIdx];
    entry.queue.erase(npc);
    if(entry.queue.empty()) {
      setSlotAvailable(slotIdx,false);
      waiterBySlot.erase(packSlot(entry.target,entry.kind));
      if(auto tit = waitersByTarget.find(entry.target); tit!=waitersByTarget.end()) {
        tit->second.eraseUnordered(slotIdx);
        if(tit->second.empty())
          waitersByTarget.erase(tit);
        }
      entry.alive = false;
      freeWaiterSlots.push_back(slotIdx);
      }
    link = next;
    }
  if(waiterBySlot.empty()) {
    waitingHead.clear();
    waitLinks.clear();
    freeWaitLinks.clear();
    waiterPool.clear();
    freeWaiterSlots.clear();
    available.clear();
    }
  }

uint32_t PlaceIndex::findFirstAvailableWaiter(uint32_t cursor, uint32_t except) const noexcept {
  uint32_t first = NoNpc;
  for(uint32_t slotIdx:available) {
    const uint32_t cand = waiterPool[slotIdx].queue.lowerBoundExcept(cursor,except);
    if(cand<first)
      first = cand;
    }
  return first;
  }

size_t PlaceIndex::memoryBytes() const noexcept {
  size_t bytes = waiterPool.capacity()*sizeof(WaiterSlot) +
                 freeWaiterSlots.capacity()*sizeof(uint32_t) +
                 waitingHead.capacity()*sizeof(uint32_t) +
                 waitLinks.capacity()*sizeof(WaitLink) +
                 freeWaitLinks.capacity()*sizeof(uint32_t) +
                 available.capacity()*sizeof(uint32_t);
  for(const auto& slot:waiterPool)
    bytes += slot.queue.memoryBytes();
  bytes += waiterBySlot.size()*(sizeof(uint64_t)+sizeof(uint32_t)+sizeof(void*)*2);
  bytes += waitersByTarget.size()*(sizeof(uint32_t)+sizeof(SmallUintVec)+sizeof(void*)*2);
  bytes += chosen.size()*(sizeof(uint32_t)+sizeof(SmallUintVec)+sizeof(void*)*2);
  for(const auto& [_,v]:waitersByTarget)
    bytes += v.spill.capacity()*sizeof(uint32_t);
  for(const auto& [_,v]:chosen)
    bytes += v.spill.capacity()*sizeof(uint32_t);
  return bytes;
  }

namespace detail {

// A refill used to recheck every waiter, including those who could evict
// a newly chosen holder elsewhere. Keep just the queues a refill can serve.
void changedPlace(Sim& sim, uint32_t target) {
  auto& idx = sim.places;
  auto tit  = idx.waitersByTarget.find(target);
  if(tit==idx.waitersByTarget.end())
    return;
  const auto used      = targetIsPoint(target) ? sim.s.pointUse[targetId(target)] : sim.s.objectUse[target];
  const bool evictable = idx.hasChosen(target);
  for(uint32_t slotIdx:tit->second) {
    const auto& entry = idx.waiterPool[slotIdx];
    const bool avail  = evictable || used<sim.world->config.objectKinds.capacity[entry.kind];
    idx.setSlotAvailable(slotIdx,avail);
    }
  }

void waitAt(Sim& sim, uint32_t npc, uint32_t target, uint16_t kind) {
  sim.places.addWaiter(npc,target,kind);
  }

void stopWaiting(Sim& sim, uint32_t npc) {
  sim.places.removeWaiter(npc);
  }

void rebuildPlaces(Sim& sim) {
  sim.places.clear();
  const auto& s = sim.s;
  const auto& w = *sim.world;
  for(uint32_t id=0; id<s.mode.size(); ++id) {
    if(Mode(s.mode[id])==Mode::Chosen) {
      const auto* act = chosenActivity(s,id);
      if(act!=nullptr && OptionType(act->type)!=OptionType::Social) {
        const auto t = targetOf(OptionType(act->type),act->object,act->point);
        sim.places.addChosen(t,id);
        }
      }
    if(!s.routineWait[id])
      continue;
    const auto entry = entryPoint(sim,id,s.stateEntry[id]);
    for(auto ref:{entry,s.place[id]}) {
      if(ref==NoPoint)
        continue;
      for(uint32_t k=w.spotBegin[ref]; k<w.spotBegin[ref+1]; ++k) {
        const auto kind = w.spotKind[k];
        if(w.kindState[kind]==s.state[id] || w.kindState[kind]==w.followState[s.state[id]])
          waitAt(sim,id,w.spots[k],kind);
        }
      }
    }
  for(const auto& [target,_]:sim.places.waitersByTarget)
    changedPlace(sim,target);
  }

} // namespace detail
} // namespace Society
