#include "worldobjects.h"
#include "physics/dynamicworld.h"
#include "world.h"

#include "game/bodycontroller.h"
#include "game/bodyobservations.h"
#include "game/movealgo.h"
#include "utils/hotpath.h"
#include "utils/workers.h"
#include "world/npcsimtick.h"
#include "world/objects/npc.h"
#include "frameprofile.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <optional>

struct WorldObjects::MovePrefetchStorage final {
  struct Task {
    uint32_t npcIdx = 0;
    uint64_t dt = 0;
    };
  std::vector<Task>                   tasks;
  std::vector<MoveAlgo::MovePrefetch> slots;
  std::vector<uint32_t>               slotByNpc;
  uint64_t                            orderGen = 0;
  bool                                active = false;
  };

void WorldObjects::MovePrefetchDeleter::operator()(MovePrefetchStorage* ptr) const {
  delete ptr;
  }

void WorldObjects::prefetchNpcMovement(uint64_t dt, uint64_t previous, const Npc* pl, bool frozen) {
  static const size_t minTasks = []() -> size_t {
    const char* v = std::getenv("JIVAT_PARALLEL_MOVE");
    if(v==nullptr || v[0]=='\0')
      return 64;
    if(v[0]=='0')
      return 0;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(v,&end,10);
    if(end==v || *end!='\0' || parsed<=1)
      return 64;
    return std::max<size_t>(8,size_t(parsed));
    }();
  const size_t maxW = std::max<size_t>(1,Workers::maxThreads());
  if(minTasks==0 || frozen || Workers::serialExecution() || maxW<=1 || npcArr.size()<minTasks) {
    if(movePrefetch)
      movePrefetch->active = false;
    return;
    }
  // Skip scanning all nativeNpcMask slots in normal gameplay where active moving
  // NPCs stay well below the parallel threshold; re-probe every 8 ticks so a
  // sudden wave of movers activates immediately.
  if(lastMovingNativeCount<minTasks/2 && ((prefetchProbeCounter++)&7)!=0) {
    if(movePrefetch && movePrefetch->active) {
      for(const auto& t:movePrefetch->tasks)
        if(t.npcIdx<movePrefetch->slotByNpc.size())
          movePrefetch->slotByNpc[t.npcIdx] = uint32_t(-1);
      movePrefetch->active = false;
      }
    return;
    }
  if(!movePrefetch)
    movePrefetch.reset(new MovePrefetchStorage());
  auto& storage = *movePrefetch;
  if(storage.active) {
    for(const auto& t:storage.tasks)
      if(t.npcIdx<storage.slotByNpc.size())
        storage.slotByNpc[t.npcIdx] = uint32_t(-1);
    storage.active = false;
    }
  storage.tasks.clear();

  refreshSocietyDispatch();
  const auto& cfg = NpcSimTick::config();
  const bool useIdle = idlePeriod!=0 && !idleCadenceInvalid;
  const size_t words = nativeNpcMask.size();
  for(size_t word=0; word<words; ++word) {
    uint64_t bits = nativeNpcMask[word];
    if(useIdle)
      bits &= (~idleParked[word] | idleReady[word] | idleUrgent[word].load(std::memory_order_relaxed));
    while(bits!=0) {
      const size_t idx = word*64 + size_t(std::countr_zero(bits));
      bits &= bits-1;
      auto& npc = *npcArr[idx];
      if((npc.go2.empty() && npc.target()==nullptr) || &npc==pl ||
         npc.societyPoseSuspended || npc.interactive()!=nullptr ||
         npc.mvAlgo.state()!=MoveAlgo::Run || !npc.physic.hasBody() || !npc.physic.isEnabled() ||
         npc.bodySuspended() || npc.isDown() || npc.usesSimplifiedMovement())
        continue;
      if(npc.target()!=nullptr && farFightView)
        continue;
      const auto& st = npc.simTick();
      const uint64_t owed = (st.idleParked ? (previous-st.lastIdleTick) : st.pending) + dt;
      if(npc.simTier()==NpcSimTier::Simplified &&
         !NpcSimTick::due(simTickClock,dt,owed,NpcSimTick::phase(npc,cfg.periodMs),cfg.periodMs) &&
         NpcSimTick::qualifies(npc,cfg.scope))
        continue;
      storage.tasks.push_back({uint32_t(idx),owed});
      }
    }
  const size_t n = storage.tasks.size();
  if(n<minTasks)
    return;
  const size_t numWorkers = std::min<size_t>(maxW,(n+15)/16);
  if(numWorkers<=1)
    return;
  if(storage.slotByNpc.size()<npcArr.size())
    storage.slotByNpc.resize(npcArr.size(),uint32_t(-1));
  storage.slots.resize(n);
  for(size_t k=0; k<n; ++k)
    storage.slotByNpc[storage.tasks[k].npcIdx] = uint32_t(k);
  storage.orderGen = npcOrderGeneration;
  storage.active = true;
  DynamicWorld::ReadOnlyQueryScope readOnly(owner.physic());
  const size_t chunk = 4;
  std::atomic<size_t> next{0};
  Workers::parallelTasks(numWorkers,[&](size_t) {
    for(;;) {
      const size_t begin = next.fetch_add(chunk,std::memory_order_relaxed);
      if(begin>=n)
        break;
      const size_t end = std::min(begin+chunk,n);
      for(size_t k=begin; k<end; ++k) {
        const auto& t = storage.tasks[k];
        npcArr[t.npcIdx]->mvAlgo.prefetchMoveQueries(t.dt,storage.slots[k]);
        }
      }
    });
  }

void WorldObjects::refreshSocietyDispatch() {
  if(!npcDispatchDirty)
    return;
  const size_t words = (npcArr.size()+63)/64;
  nativeNpcMask.assign(words,0);
  walkIntervalMask.assign(words,0);
  walkFrozenMask.assign(words,0);
  npcSpatial.resize(npcArr.size());
  const bool rebuildPose = (nativePoseIterDepth==0);
  if(rebuildPose)
    nativePoseIndices.clear();
  for(size_t i=0; i<npcArr.size(); ++i) {
    auto& npc = *npcArr[i];
    npc.societyDispatchIndex = uint32_t(i);
    npcSpatial.set(i,npc.position(),npc.instanceSymbol(),bool(npc.walkInterval));
    const uint64_t bit = uint64_t(1)<<(i%64);
    if(!npc.societySleeping && !npc.walkInterval && !npc.farOpponent) {
      nativeNpcMask[i/64] |= bit;
      if(npc.ragdollPrepareIdx==uint32_t(-1) && !npc.canParkRagdollPrepare())
        noteNpcRagdollPrepare(npc);
      } else if(npc.ragdollPrepareIdx!=uint32_t(-1)) {
      removeNpcRagdollPrepare(npc);
      }
    if(npc.walkInterval) {
      walkIntervalMask[i/64] |= bit;
      if(npc.physic.isWalkFrozen())
        walkFrozenMask[i/64] |= bit;
      }
    if(rebuildPose) {
      if(!npc.societyPoseSuspended && !npc.farOpponent) {
        npc.nativePoseSlot = uint32_t(nativePoseIndices.size());
        nativePoseIndices.push_back(i);
        } else {
        npc.nativePoseSlot = uint32_t(-1);
        }
      }
    }
  npcDispatchDirty = false;
  poseDispatchDirty = !rebuildPose;
  nativePoseOrderDirty = false;
  latePosesDirty = true;
  }

void WorldObjects::updateSocietyDispatch(Npc& npc) {
  if(!npc.inNpcArr)
    return;
  latePosesDirty = true;
  if(npc.hasDeferredAnimation())
    noteNpcCellChange(npc);
  if(npcDispatchDirty)
    return;
  const auto i = npc.societyDispatchIndex;
  if(i>=npcArr.size() || npcArr[i].get()!=&npc)
    return;
  if(i<npcSpatial.size())
    npcSpatial.updatePosition(i,npc.position(),bool(npc.walkInterval));
  const auto word = i/64;
  const auto bit = uint64_t(1)<<(i%64);
  const bool wasNative = (nativeNpcMask[word]&bit)!=0;
  const bool nowNative = !npc.societySleeping && !npc.walkInterval && !npc.farOpponent;
  if(!nowNative) {
    nativeNpcMask[word] &= ~bit;
    if(npc.ragdollPrepareIdx!=uint32_t(-1))
      removeNpcRagdollPrepare(npc);
    } else {
    nativeNpcMask[word] |= bit;
    if(!wasNative && npc.ragdollPrepareIdx==uint32_t(-1) && !npc.canParkRagdollPrepare())
      noteNpcRagdollPrepare(npc);
    }
  if(npc.walkInterval) {
    walkIntervalMask[word] |= bit;
    if(npc.physic.isWalkFrozen())
      walkFrozenMask[word] |= bit;
    else
      walkFrozenMask[word] &= ~bit;
    }
  else {
    walkIntervalMask[word] &= ~bit;
    walkFrozenMask[word] &= ~bit;
    }
  if(poseDispatchDirty)
    return;
  const bool wantPose = !npc.societyPoseSuspended && !npc.farOpponent;
  const bool hasPose  = npc.nativePoseSlot!=uint32_t(-1);
  if(wantPose==hasPose)
    return;
  if(nativePoseIterDepth>0) {
    poseDispatchDirty = true;
    nativePoseOrderDirty = false;
    return;
    }
  if(wantPose) {
    const bool inOrder = nativePoseIndices.empty() || nativePoseIndices.back()<i;
    npc.nativePoseSlot = uint32_t(nativePoseIndices.size());
    nativePoseIndices.push_back(i);
    if(!inOrder)
      nativePoseOrderDirty = true;
    } else {
    const size_t slot = size_t(npc.nativePoseSlot);
    if(slot>=nativePoseIndices.size() || nativePoseIndices[slot]!=i) {
      poseDispatchDirty = true;
      nativePoseOrderDirty = false;
      return;
      }
    const size_t last = nativePoseIndices.size()-1;
    if(slot!=last) {
      const size_t movedIdx = nativePoseIndices[last];
      nativePoseIndices[slot] = movedIdx;
      npcArr[movedIdx]->nativePoseSlot = uint32_t(slot);
      nativePoseOrderDirty = true;
      }
    nativePoseIndices.pop_back();
    npc.nativePoseSlot = uint32_t(-1);
    }
  }

void WorldObjects::advanceSkippedWalkers(size_t from, size_t to) {
  const size_t firstWord = from/64;
  const size_t lastWord = (to-1)/64;
  for(size_t w=firstWord; w<=lastWord; ++w) {
    uint64_t mask = ~uint64_t(0);
    if(w==firstWord)
      mask &= ~uint64_t(0)<<(from%64);
    if(w==lastWord && (to%64)!=0)
      mask &= (uint64_t(1)<<(to%64))-1;
    simTiers.societyWalkSlotsSkipped += size_t(std::popcount(walkIntervalMask[w]&mask));
    uint64_t frozenBits = walkFrozenMask[w]&mask;
    while(frozenBits!=0) {
      const size_t bit = size_t(std::countr_zero(frozenBits));
      frozenBits &= frozenBits-1;
      const size_t j = w*64+bit;
      auto& walker = *npcArr[j];
      walkEpoch.passed = j+1;
      walker.walkInterval->advanceCache(walkEpoch.frame);
      if(walker.physic.publishWalkIndex()) {
        ++simTiers.societyWalkIndexSteps;
        if(!walker.physic.isWalkFrozen())
          walkFrozenMask[w] &= ~(uint64_t(1)<<bit);
        }
      else {
        walkFrozenMask[w] &= ~(uint64_t(1)<<bit);
        }
      }
    }
  }

void WorldObjects::refreshSocietyPoseDispatch() {
  refreshSocietyDispatch();
  if(nativePoseIterDepth>0)
    return;
  if(poseDispatchDirty) {
    nativePoseIndices.clear();
    for(size_t i=0; i<npcArr.size(); ++i) {
      auto& npc = *npcArr[i];
      if(!npc.societyPoseSuspended && !npc.farOpponent) {
        npc.nativePoseSlot = uint32_t(nativePoseIndices.size());
        nativePoseIndices.push_back(i);
        } else {
        npc.nativePoseSlot = uint32_t(-1);
        }
      }
    poseDispatchDirty = false;
    nativePoseOrderDirty = false;
    return;
    }
  if(nativePoseOrderDirty) {
    std::sort(nativePoseIndices.begin(),nativePoseIndices.end());
    for(size_t k=0; k<nativePoseIndices.size(); ++k)
      npcArr[nativePoseIndices[k]]->nativePoseSlot = uint32_t(k);
    nativePoseOrderDirty = false;
    }
  }

size_t WorldObjects::nextNativeNpc(size_t first, bool persistent, bool idleCadence) const {
  for(auto word=first/64; word<nativeNpcMask.size(); ++word) {
    auto remaining = persistent ? nativeNpcMask[word] : ~uint64_t(0);
    if(idleCadence)
      remaining &= ~idleParked[word] | idleReady[word] | idleUrgent[word].load(std::memory_order_relaxed);
    if(word==first/64)
      remaining &= ~uint64_t(0)<<(first%64);
    if(remaining!=0)
      return std::min(word*64+size_t(std::countr_zero(remaining)),npcArr.size());
    }
  return npcArr.size();
  }

void WorldObjects::noteIdleNpcChange(Npc& npc) {
  if(idleCadenceInvalid || npcDispatchDirty || !npc.inNpcArr)
    return;
  const auto i = npc.societyDispatchIndex;
  const size_t word = i/64u;
  if(word>=idleParked.size())
    return;
  idleUrgent[word].fetch_or(uint64_t(1)<<(i%64u),std::memory_order_relaxed);
  }

uint32_t WorldObjects::IdleBitBucket::hashWord(uint32_t w) noexcept {
  w ^= w >> 16;
  w *= 0x85ebca6bu;
  w ^= w >> 13;
  return w;
  }

size_t WorldObjects::IdleBitBucket::maxSparseCap(size_t denseWords) noexcept {
  if(denseWords<=InitialSparseCap*2)
    return 0;
  size_t cap = InitialSparseCap;
  while(cap*2<=denseWords/2)
    cap <<= 1;
  return cap;
  }

size_t WorldObjects::IdleBitBucket::maxSparseLoad(size_t cap) noexcept {
  return (cap*5)/8;
  }

size_t WorldObjects::IdleBitBucket::demoteThreshold(size_t denseWords) noexcept {
  const size_t mc = maxSparseCap(denseWords);
  return mc==0 ? 0 : maxSparseLoad(mc)/4;
  }

size_t WorldObjects::IdleBitBucket::heapBytes() const noexcept {
  return sparse.capacity()*sizeof(SparseEntry) + dense.capacity()*sizeof(uint64_t);
  }

void WorldObjects::IdleBitBucket::reset() noexcept {
  if(!sparse.empty() || sparse.capacity()!=0)
    std::vector<SparseEntry>().swap(sparse);
  if(!dense.empty() || dense.capacity()!=0)
    std::vector<uint64_t>().swap(dense);
  activeWords = 0;
  mode = Mode::Empty;
  }

void WorldObjects::IdleBitBucket::rehashSparse(size_t newCap) {
  std::vector<SparseEntry> next(newCap);
  const size_t mask = newCap-1;
  for(const auto& e:sparse) {
    if(e.bits==0)
      continue;
    size_t slot = size_t(hashWord(e.word)) & mask;
    while(next[slot].bits!=0)
      slot = (slot+1) & mask;
    next[slot] = e;
    }
  sparse.swap(next);
  }

void WorldObjects::IdleBitBucket::promoteToDense(size_t denseWords,
                                                 std::vector<std::vector<uint64_t>>& densePool) {
  std::vector<uint64_t> slab;
  while(!densePool.empty()) {
    slab = std::move(densePool.back());
    densePool.pop_back();
    if(slab.size()==denseWords)
      break;
    slab.clear();
    }
  if(slab.size()!=denseWords)
    slab.assign(denseWords,0);
  for(const auto& e:sparse) {
    if(e.bits!=0 && size_t(e.word)<denseWords)
      slab[e.word] = e.bits;
    }
  dense = std::move(slab);
  std::vector<SparseEntry>().swap(sparse);
  mode = Mode::Dense;
  }

void WorldObjects::IdleBitBucket::demoteToSparse(size_t denseWords,
                                                 std::vector<std::vector<uint64_t>>& densePool) {
  const size_t maxCap = maxSparseCap(denseWords);
  size_t newCap = InitialSparseCap;
  while(newCap<maxCap && size_t(activeWords)>maxSparseLoad(newCap))
    newCap <<= 1;
  std::vector<SparseEntry> next(newCap);
  const size_t mask = newCap-1;
  uint32_t extracted = 0;
  for(size_t w=0; w<dense.size(); ++w) {
    const uint64_t bits = dense[w];
    if(bits==0)
      continue;
    dense[w] = 0; // Keep recycled slab all-zeros for densePool.
    const uint32_t word = uint32_t(w);
    size_t slot = size_t(hashWord(word)) & mask;
    while(next[slot].bits!=0)
      slot = (slot+1) & mask;
    next[slot] = {bits, word, 0};
    ++extracted;
    }
  if(dense.size()==denseWords && densePool.size()<MaxPooledDense)
    densePool.push_back(std::move(dense));
  std::vector<uint64_t>().swap(dense);
  sparse = std::move(next);
  activeWords = extracted;
  mode = extracted==0 ? Mode::Empty : Mode::Sparse;
  if(mode==Mode::Empty)
    std::vector<SparseEntry>().swap(sparse);
  }

void WorldObjects::IdleBitBucket::set(size_t word, uint64_t bit, size_t denseWords,
                                      std::vector<std::vector<uint64_t>>& densePool) {
  if(bit==0 || word>=denseWords)
    return;
  if(mode==Mode::Empty) {
    if(maxSparseCap(denseWords)==0) {
      promoteToDense(denseWords,densePool);
      dense[word] = bit;
      activeWords = 1;
      return;
      }
    sparse.assign(InitialSparseCap,SparseEntry{});
    const uint32_t w32 = uint32_t(word);
    const size_t slot = size_t(hashWord(w32)) & (InitialSparseCap-1);
    sparse[slot] = {bit, w32, 0};
    activeWords = 1;
    mode = Mode::Sparse;
    return;
    }
  if(mode==Mode::Dense) {
    if(word>=dense.size())
      return;
    const uint64_t prev = dense[word];
    dense[word] = prev | bit;
    if(prev==0)
      ++activeWords;
    return;
    }
  const uint32_t w32 = uint32_t(word);
  const size_t cap = sparse.size();
  const size_t mask = cap-1;
  size_t slot = size_t(hashWord(w32)) & mask;
  for(;;) {
    auto& e = sparse[slot];
    if(e.bits==0) {
      if(size_t(activeWords)+1>maxSparseLoad(cap)) {
        const size_t maxCap = maxSparseCap(denseWords);
        if(cap*2<=maxCap) {
          rehashSparse(cap*2);
          const size_t newMask = sparse.size()-1;
          size_t newSlot = size_t(hashWord(w32)) & newMask;
          while(sparse[newSlot].bits!=0)
            newSlot = (newSlot+1) & newMask;
          sparse[newSlot] = {bit, w32, 0};
          ++activeWords;
          return;
          }
        promoteToDense(denseWords,densePool);
        dense[word] |= bit;
        ++activeWords;
        return;
        }
      e = {bit, w32, 0};
      ++activeWords;
      return;
      }
    if(e.word==w32) {
      e.bits |= bit;
      return;
      }
    slot = (slot+1) & mask;
    }
  }

void WorldObjects::IdleBitBucket::clear(size_t word, uint64_t bit, size_t denseWords,
                                        std::vector<std::vector<uint64_t>>& densePool) {
  if(bit==0 || mode==Mode::Empty || word>=denseWords)
    return;
  if(mode==Mode::Dense) {
    if(word>=dense.size())
      return;
    const uint64_t prev = dense[word];
    const uint64_t next = prev & ~bit;
    dense[word] = next;
    if(prev!=0 && next==0) {
      --activeWords;
      if(activeWords==0) {
        if(dense.size()==denseWords && densePool.size()<MaxPooledDense)
          densePool.push_back(std::move(dense));
        std::vector<uint64_t>().swap(dense);
        mode = Mode::Empty;
        return;
        }
      const size_t demote = demoteThreshold(denseWords);
      if(demote!=0 && size_t(activeWords)<=demote)
        demoteToSparse(denseWords,densePool);
      }
    return;
    }
  const uint32_t w32 = uint32_t(word);
  const size_t cap = sparse.size();
  const size_t mask = cap-1;
  size_t slot = size_t(hashWord(w32)) & mask;
  for(size_t probed=0; probed<cap; ++probed) {
    auto& e = sparse[slot];
    if(e.bits==0)
      return;
    if(e.word==w32) {
      e.bits &= ~bit;
      if(e.bits!=0)
        return;
      e = {};
      --activeWords;
      if(activeWords==0) {
        std::vector<SparseEntry>().swap(sparse);
        mode = Mode::Empty;
        return;
        }
      // Backward-shift deletion preserves open-addressing probe chains with zero tombstones.
      size_t hole = slot;
      size_t cur = (hole+1) & mask;
      while(sparse[cur].bits!=0) {
        const size_t home = size_t(hashWord(sparse[cur].word)) & mask;
        if(((hole-home) & mask) < ((cur-home) & mask)) {
          sparse[hole] = sparse[cur];
          sparse[cur] = {};
          hole = cur;
          }
        cur = (cur+1) & mask;
        }
      if(cap>=64 && size_t(activeWords)*8<=cap)
        rehashSparse(cap/4);
      return;
      }
    slot = (slot+1) & mask;
    }
  }

void WorldObjects::IdleBitBucket::applyTo(std::vector<uint64_t>& ready,
                                          std::vector<uint32_t>& dirtyWords,
                                          bool& allDirty) const {
  if(mode==Mode::Empty)
    return;
  if(mode==Mode::Dense) {
    const size_t n = std::min(ready.size(),dense.size());
    for(size_t i=0; i<n; ++i)
      ready[i] |= dense[i];
    if(!allDirty) {
      allDirty = true;
      dirtyWords.clear();
      }
    return;
    }
  const size_t dirtyLimit = ready.size()/4;
  for(const auto& e:sparse) {
    if(e.bits==0)
      continue;
    const size_t w = size_t(e.word);
    if(w>=ready.size())
      continue;
    if(!allDirty && ready[w]==0) {
      if(dirtyWords.size()>=dirtyLimit) {
        allDirty = true;
        dirtyWords.clear();
        } else {
        dirtyWords.push_back(e.word);
        }
      }
    ready[w] |= e.bits;
    }
  }

void WorldObjects::clearIdleReady() {
  if(idleReadyAllDirty) {
    std::fill(idleReady.begin(),idleReady.end(),0);
    idleReadyDirty.clear();
    idleReadyAllDirty = false;
    return;
    }
  if(idleReadyDirty.empty())
    return;
  for(const uint32_t w:idleReadyDirty)
    if(size_t(w)<idleReady.size())
      idleReady[w] = 0;
  idleReadyDirty.clear();
  }

size_t WorldObjects::clearIdleNpcCadence(uint64_t clock, size_t visited, size_t* nativeDeferred) {
  if(idlePeriod==0)
    return 0;
  size_t deferred = 0;
  if(idleParkedCount!=0) {
    auto unparkOne = [&](Npc& npc, size_t i) {
      auto& state = npc.simTick();
      if(!state.idleParked)
        return;
      const bool passed = i<visited;
      const size_t word = i/64;
      const auto bit = uint64_t(1)<<(i%64);
      if(passed && word<idleReady.size() && (idleReady[word]&bit)==0) {
        ++deferred;
        if(word<societyWalkParked.size() && (societyWalkParked[word]&bit)!=0)
          ++simTiers.societyWalkDeferred;
        if(nativeDeferred!=nullptr && word<idleNativeParked.size() && (idleNativeParked[word]&bit)!=0)
          ++(*nativeDeferred);
        }
      state.pending = (passed ? simTickClock : clock)-state.lastIdleTick;
      state.idleParked = false;
      };
    if(!npcDispatchDirty && !idleCadenceInvalid) {
      for(size_t word=0; word<idleParked.size(); ++word) {
        uint64_t bits = idleParked[word];
        while(bits!=0) {
          const size_t i = word*64 + size_t(std::countr_zero(bits));
          bits &= bits-1;
          if(i<npcArr.size())
            unparkOne(*npcArr[i],i);
          }
        }
      } else {
      for(auto& ptr:npcArr) {
        auto& npc = *ptr;
        if(npc.simTick().idleParked)
          unparkOne(npc,npc.societyDispatchIndex);
        }
      }
    }
  for(auto& bucket:idlePhase)
    bucket.reset();
  for(auto& bucket:idleAge)
    bucket.reset();
  idleDensePool.clear();
  idleReadyDirty.clear();
  idleReadyAllDirty = false;
  idleParkedCount = 0;
  idlePeriod = 0;
  return deferred;
  }

void WorldObjects::prepareIdleNpcCadence(uint64_t dt, uint64_t period) {
  const auto previous = simTickClock-dt;
  if(idleCadenceInvalid || idlePeriod!=period) {
    clearIdleNpcCadence(previous);
    if(period==0)
      return;
    refreshSocietyDispatch();
    const auto words = nativeNpcMask.size();
    idleParked.assign(words,0);
    societyWalkParked.assign(words,0);
    idleNativeParked.assign(words,0);
    idleReady.assign(words,0);
    idleReadyDirty.clear();
    idleReadyAllDirty = false;
    idleParkedCount = 0;
    idleUrgent = std::make_unique<std::atomic<uint64_t>[]>(words);
    for(auto& bucket:idlePhase)
      bucket.reset();
    for(auto& bucket:idleAge)
      bucket.reset();
    idleDensePool.clear();
    idlePeriod = period;
    idleCadenceInvalid = false;
    }
  if(idlePeriod==0)
    return;
  if(dt>=idlePeriod) {
    if(idleParkedCount==0) {
      clearIdleReady();
      return;
      }
    idleReady = idleParked;
    idleReadyDirty.clear();
    idleReadyAllDirty = true;
    return;
    }
  clearIdleReady();
  if(idleParkedCount==0)
    return;
  for(auto t=previous+1; t<=simTickClock; ++t)
    idlePhase[t%idlePeriod].applyTo(idleReady,idleReadyDirty,idleReadyAllDirty);
  // due() also dispatches an NPC when one more step of this length would
  // exceed one and a half periods. The deadline stays tied to its last tick.
  for(auto t=previous+1; t<=simTickClock+dt; ++t)
    idleAge[t%IdleAgeSlots].applyTo(idleReady,idleReadyDirty,idleReadyAllDirty);
  }

void WorldObjects::parkIdleNpc(Npc& npc, bool nativeCombat) {
  auto& state = npc.simTick();
  state.lastIdleTick = simTickClock-state.pending;
  state.idleParked = true;
  const auto i = npc.societyDispatchIndex;
  const auto word = i/64;
  const size_t words = idleParked.size();
  assert(npc.inNpcArr && !npcDispatchDirty && i<npcArr.size() && word<words);
  const auto bit = uint64_t(1)<<(i%64);
  const auto phase = NpcSimTick::phase(npc,idlePeriod);
  const auto age = state.lastIdleTick+3*idlePeriod/2+1;
  if((idleParked[word]&bit)==0)
    ++idleParkedCount;
  idleParked[word] |= bit;
  if(state.walkScheduled)
    societyWalkParked[word] |= bit;
  if(nativeCombat)
    idleNativeParked[word] |= bit;
  if(!idleReadyAllDirty && idleReady[word]==0) {
    if(idleReadyDirty.size()*4>=idleReady.size()) {
      idleReadyAllDirty = true;
      idleReadyDirty.clear();
      } else {
      idleReadyDirty.push_back(uint32_t(word));
      }
    }
  idleReady[word] |= bit; // This slot has already been visited this step.
  idlePhase[phase].set(word,bit,words,idleDensePool);
  idleAge[age%IdleAgeSlots].set(word,bit,words,idleDensePool);
  }

void WorldObjects::unparkIdleNpc(Npc& npc, uint64_t clock) {
  auto& state = npc.simTick();
  const auto i = npc.societyDispatchIndex;
  const auto word = i/64;
  const auto bit = uint64_t(1)<<(i%64);
  const auto phase = NpcSimTick::phase(npc,idlePeriod);
  const auto age = state.lastIdleTick+3*idlePeriod/2+1;
  const size_t words = idleParked.size();
  if((idleParked[word]&bit)!=0)
    --idleParkedCount;
  idleParked[word] &= ~bit;
  societyWalkParked[word] &= ~bit;
  idleNativeParked[word] &= ~bit;
  idleUrgent[word].fetch_and(~bit,std::memory_order_relaxed);
  idlePhase[phase].clear(word,bit,words,idleDensePool);
  idleAge[age%IdleAgeSlots].clear(word,bit,words,idleDensePool);
  state.pending = clock-state.lastIdleTick;
  state.idleParked = false;
  }

void WorldObjects::noteNpcCadence(uint64_t dt) {
  npcCadence[npcCadenceEnd] = {simTickClock+dt,dt};
  npcCadenceEnd = (npcCadenceEnd+1)%npcCadence.size();
  npcCadenceCount = std::min(npcCadenceCount+1,npcCadence.size());
  }

uint64_t WorldObjects::societyDueStep(const Npc& npc, uint64_t entered) const {
  const auto& cfg = NpcSimTick::config();
  const auto& current = npcCadence[(npcCadenceEnd+npcCadence.size()-1)%npcCadence.size()];
  if(cfg.periodMs==0 || !NpcSimTick::qualifies(npc,cfg.scope))
    return current.dt;
  const auto phase = NpcSimTick::phase(npc,cfg.periodMs);
  const auto stepAt = [&](size_t ago) -> const NpcCadenceStep& {
    return npcCadence[(npcCadenceEnd+npcCadence.size()-1-ago)%npcCadence.size()];
    };
  // Search for the last cadence node, then replay the steps that may have
  // dispatched between nodes. The sleep entry itself ran on a native step.
  auto last = entered;
  size_t ago = 1;
  for(; ago<npcCadenceCount; ++ago) {
    const auto& step = stepAt(ago);
    if(step.clock<=entered)
      break;
    if(NpcSimTick::due(step.clock,step.dt,step.dt,phase,cfg.periodMs)) {
      last = step.clock;
      break;
      }
    }
  while(ago>1) {
    const auto& step = stepAt(--ago);
    if(NpcSimTick::due(step.clock,step.dt,step.clock-last,phase,cfg.periodMs))
      last = step.clock;
    }
  const auto owed = current.clock-last;
  return NpcSimTick::due(current.clock,current.dt,owed,phase,cfg.periodMs) ? owed : 0;
  }

// The NPC loop of WorldObjects::tick: Npc::tick of every NPC in the order of npcArr, the far ones at the rate of
// world/npcsimtick.h. Scripts in a tick may add and remove NPCs; the loop keeps indices, never iterators.
void WorldObjects::tickNpcs(uint64_t dt, uint64_t dtPlayer, const Npc* pl, bool freeCam, bool frozen) {
  HotPath::Scope hot;
  DynamicWorld::ReadOnlyQueryScope readOnly(owner.physic(),false);
  const auto& cfg      = NpcSimTick::config();
  const bool  profiled = FrameProfile::enabled();
  const bool  hasSociety = owner.hasSocietyProjection();
  const bool  societyEarly = hasSociety && owner.societyEarlyTickEnabled();
  const bool  persistent = owner.persistentIdleEnabled();
  const bool  farIdleActive = !frozen && farIdleEnabled();
  uint64_t simTicked = 0, simDeferred = 0, simNative = 0;
  uint64_t simMaxNs = 0;
  uint64_t societySkipped = 0;
  size_t idleDeferred = 0;
  size_t idleNativeDeferred = 0;
  const auto walkDeferredBefore = simTiers.societyWalkDeferred;
  const auto previous = simTickClock;
  simTickClock += dt;
  prepareSocietyWalk(frozen,dt);
  const auto period = !frozen && cfg.scope==NpcSimTick::Scope::Graph &&
                      !BodyController::hasOwners() && BodyObservations::watchedCount()==0 ? cfg.periodMs : 0;
  {
    FrameProfile::Scope prepare(FrameProfile::Zone::NpcPreTick);
    prepareIdleNpcCadence(dt,period);
    prefetchNpcMovement(dt,previous,pl,frozen);
  }
  // One clock read per run of consecutive NPCs of the same tier keeps the cost
  // proportional to tier changes along the array, not to the NPC count.
  using Clock = std::chrono::steady_clock;
  std::optional<FrameProfile::Scope> tierZone;
  NpcSimTier        runTier  = NpcSimTier::Full;
  bool              runOpen  = false;
  Clock::time_point runStart;
  double            tierMs[2] = {};
  uint64_t          tierTicks[2] = {};
  uint32_t          movingNative = 0;
  size_t i = 0;
  for(; i<npcArr.size();) {
    if(idlePeriod!=0 && idleCadenceInvalid)
      idleDeferred += clearIdleNpcCadence(previous,i,&idleNativeDeferred);
    if(persistent || idlePeriod!=0 || !walkEnds.empty() || !farStrikes.empty()) {
      refreshSocietyDispatch();
      const auto next = nextNativeNpc(i,persistent || !walkEnds.empty() || !farStrikes.empty(),idlePeriod!=0);
      if(!walkEnds.empty() && next>i)
        advanceSkippedWalkers(i,next);
      i = next;
      if(i==npcArr.size())
        break;
      }
    walkEpoch.passed = i;
    auto& npc = *npcArr[i++];
    if(npc.simTick().idleParked)
      unparkIdleNpc(npc,previous);
    uint64_t d = (pl==&npc ? dtPlayer : dt);
    if((freeCam || owner.teleporting()) && pl==&npc)
      continue;
    // The frozen world of body training: the same NPCs the animation pass passes over.
    if(!npc.societyWalkOwned() && animationPassSkips(npc,pl,false,frozen))
      continue;
    if(npc.target()!=nullptr && farFightView && tryFarFight(npc))
      continue;
    const auto tier = npc.simTier();
    if(!runOpen || tier!=runTier) {
      const auto now = Clock::now();
      if(runOpen)
        tierMs[size_t(runTier)] += std::chrono::duration<double,std::milli>(now-runStart).count();
      tierZone.reset();
      tierZone.emplace(tier==NpcSimTier::Full ? FrameProfile::Zone::NpcFullTick : FrameProfile::Zone::NpcSimplifiedTick);
      runTier  = tier;
      runStart = now;
      runOpen  = true;
      }
    ++tierTicks[size_t(tier)];
    const bool simplified=tier==NpcSimTier::Simplified;
    const bool nativeCombat=simplified && npc.nativeCombatMovement();
    const bool nativeMobsi=simplified && npc.nativeMobsiApproach();
    const bool graphFallback=npc.graphMovementFallback();
    if(simplified && profiled &&
       (nativeCombat || nativeMobsi || graphFallback ||
        !Npc::simplifiedMovementEnabled() || npc.processPolicy()==NpcProcessPolicy::Player ||
        npc.nativeMobsiTransition()))
      ++simNative;
    // Whether this NPC may wait is read from its own state now; one that stops qualifying ticks in this frame.
    auto&          state = npc.simTick();
    const uint64_t owed  = state.pending+d;
    bool           stepped = false;
    if(simplified && &npc!=pl &&
       !NpcSimTick::due(simTickClock,dt,owed,NpcSimTick::phase(npc,cfg.periodMs),cfg.periodMs) &&
       NpcSimTick::qualifies(npc,cfg.scope)) {
      state.pending = owed;
      ++simDeferred;
      // Preserve Society's hold only if its native and visibility gates still pass.
      if(hasSociety)
        owner.retainDeferredSocietyRoutine(npc);
      } else {
      state.pending = 0;
      if(societyEarly && npc.processPolicy()==NpcProcessPolicy::AiFar2 &&
         owner.societyHoldsRoutineAfterTick(npc) && npc.trySocietyEarlyTick()) {
        ++societySkipped;
        if(persistent && owner.persistentSocietyEnabled())
          owner.sleepSocietyNpc(npc);
        continue;
        }
      if(!societyEarly && farIdleActive && npc.processPolicy()==NpcProcessPolicy::AiFar2 && tryFarIdle(npc,true)) {
        ++societySkipped;
        continue;
        }
      simTicked += simplified ? 1 : 0;
      if(!npc.go2.empty() || npc.target()!=nullptr)
        ++movingNative;
      const size_t curIdx = i-1;
      const MoveAlgo::MovePrefetch* pref = nullptr;
      if(movePrefetch && movePrefetch->active && movePrefetch->orderGen==npcOrderGeneration &&
         curIdx<movePrefetch->slotByNpc.size()) {
        const uint32_t slot = movePrefetch->slotByNpc[curIdx];
        if(slot!=uint32_t(-1))
          pref = &movePrefetch->slots[slot];
        }
      if(pref!=nullptr)
        npc.mvAlgo.setMovePrefetch(pref);
      if(profiled && simplified) {
        const auto start = Clock::now();
        stepNpc(npc,owed,simplified);
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start);
        simMaxNs = std::max(simMaxNs,uint64_t(elapsed.count()));
        } else {
        stepNpc(npc,owed,simplified);
        }
      stepped = true;
      if(pref!=nullptr)
        npc.mvAlgo.setMovePrefetch(nullptr);
      }
    const bool graphFallbackAfter = stepped ? npc.graphMovementFallback() : graphFallback;
    const bool nativeCombatAfter = simplified && (nativeCombat || (stepped && npc.nativeCombatMovement()));
    // A deferred NPC already qualified. Only the Society callback could have changed it since.
    const bool stillQualified = !stepped && !hasSociety;
    if(idlePeriod!=0 && !idleCadenceInvalid && !npcDispatchDirty && npc.inNpcArr && dt<idlePeriod && &npc!=pl && simplified &&
       (!hasSociety || state.walkScheduled || npc.weaponState()==WeaponState::Fist) &&
       !graphFallbackAfter && (stillQualified || NpcSimTick::qualifies(npc,cfg.scope)))
      parkIdleNpc(npc,nativeCombatAfter);
    if(nativeCombatAfter)
      ++simTiers.nativeCombatNpcTicks;
    if(simplified && (nativeMobsi || (stepped && npc.nativeMobsiApproach())))
      ++simTiers.nativeMobsiApproachNpcTicks;
    if(graphFallback || graphFallbackAfter)
      ++simTiers.graphFallbackNpcTicks;
    }
  lastMovingNativeCount = movingNative;
  walkEpoch.passed = size_t(-1);
  if(idlePeriod!=0 && idleCadenceInvalid)
    idleDeferred += clearIdleNpcCadence(previous,i,&idleNativeDeferred);
  if(idlePeriod!=0 && idleParkedCount!=0) {
    for(size_t word=0; word<idleParked.size(); ++word) {
      const auto parked = idleParked[word];
      if(parked==0)
        continue;
      const auto deferred = parked&~idleReady[word];
      if(deferred==0)
        continue;
      idleDeferred += size_t(std::popcount(deferred));
      simTiers.societyWalkDeferred += size_t(std::popcount(deferred&societyWalkParked[word]));
      idleNativeDeferred += size_t(std::popcount(deferred&idleNativeParked[word]));
      }
#ifndef NDEBUG
    for(const auto& ptr:npcArr) {
      const auto& npc = *ptr;
      if(!npc.simTick().idleParked)
        continue;
      const auto j = npc.societyDispatchIndex;
      const auto bit = uint64_t(1)<<(j%64);
      if(((idleReady[j/64]|idleUrgent[j/64].load(std::memory_order_relaxed))&bit)!=0)
        continue;
      assert(NpcSimTick::qualifies(npc,cfg.scope));
      assert(!NpcSimTick::due(simTickClock,dt,npc.pendingSimTick(),NpcSimTick::phase(npc,idlePeriod),idlePeriod));
      }
#endif
    }
  simDeferred += idleDeferred;
  simNative += profiled ? idleNativeDeferred : 0;
  tierTicks[size_t(NpcSimTier::Simplified)] += idleDeferred;
  simTiers.nativeCombatNpcTicks += idleNativeDeferred;
  FrameProfile::add(FrameProfile::Amount::NpcIdleWheelDeferred,idleDeferred-(simTiers.societyWalkDeferred-walkDeferredBefore));
  if(runOpen)
    tierMs[size_t(runTier)] += std::chrono::duration<double,std::milli>(Clock::now()-runStart).count();
  tierZone.reset();
  simTiers.fullTickMs             = tierMs[size_t(NpcSimTier::Full)];
  simTiers.simplifiedTickMs       = tierMs[size_t(NpcSimTier::Simplified)];
  simTiers.fullTickMsTotal       += simTiers.fullTickMs;
  simTiers.simplifiedTickMsTotal += simTiers.simplifiedTickMs;
  simTiers.fullNpcTicks         += tierTicks[size_t(NpcSimTier::Full)];
  simTiers.simplifiedNpcTicks   += tierTicks[size_t(NpcSimTier::Simplified)];
  ++simTiers.ticks;
  FrameProfile::add(FrameProfile::Amount::NpcSimplifiedTicked,simTicked);
  if(profiled)
    FrameProfile::add(FrameProfile::Amount::NpcSimplifiedMaxNs,simMaxNs);
  FrameProfile::add(FrameProfile::Amount::NpcSimplifiedDeferred,simDeferred);
  FrameProfile::add(FrameProfile::Amount::NpcSimplifiedNative,simNative);
  if(societySkipped!=0)
    FrameProfile::add(FrameProfile::Amount::SocietyNpcTickSkipped,societySkipped);
  }
