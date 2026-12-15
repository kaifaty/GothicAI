#include "rendergraph.h"

#include <Tempest/Device>
#include <Tempest/Log>
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <string_view>

#include "resources.h"
#include "settings.h"

using namespace Tempest;

namespace RenderGraph {

namespace {

uint64_t alignUp(uint64_t value, uint64_t alignment) {
  if(alignment <= 1u)
    return value;
  const uint64_t rem = value % alignment;
  return rem == 0u ? value : (value + (alignment - rem));
  }

bool rangesOverlap(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) {
  return a0 < b1 && b0 < a1;
  }

bool parseBoolEnv(const char* value, bool& out) {
  if(value == nullptr || *value == '\0')
    return false;
  const std::string_view v(value);
  if(v == "1" || v == "true" || v == "on" || v == "yes") {
    out = true;
    return true;
    }
  if(v == "0" || v == "false" || v == "off" || v == "no") {
    out = false;
    return true;
    }
  return false;
  }

} // namespace

void PoolModel::beginFrame() {
  assert(active == 0u);
  ++frameNo;
  frameUsedRanges.clear();
  frameHeapHighWater = 0;
  frameAcquires      = 0;
  frameReuses        = 0;
  frameAliasReuse    = 0;
  framePhysicalAlias = 0;
  frameAliasBarriers = 0;
  frameReqBytes      = 0;
  frameSavedBytes    = 0;
  }

uint32_t PoolModel::acquire(AttachmentDesc desc, const char* tag, bool& needsAlloc) {
  needsAlloc = false;
  ++frameAcquires;
  const uint64_t bytes = desc.estimatedBytes();
  frameReqBytes += bytes;

  // Prefer an already-allocated free slot with exact format & size (zero GPU allocation, layout aliased).
  uint32_t emptyIdx = InvalidSlot;
  for(uint32_t i = 0; i < uint32_t(metas.size()); ++i) {
    auto& m = metas[i];
    if(m.inUse)
      continue;
    if(m.allocated && m.allocBytes == 0u && m.desc == desc) {
      const bool sameFrame = (m.lastUsedFrame == frameNo);
      m.inUse         = true;
      m.lastUsedFrame = frameNo;
      m.lastTag       = tag ? tag : "";
      ++active;
      ++frameReuses;
      if(sameFrame) {
        ++frameAliasReuse;
        frameSavedBytes += bytes;
        }
      return i;
      }
    if(!m.allocated && emptyIdx == InvalidSlot)
      emptyIdx = i;
    }

  // Reuse an evicted metadata slot if available so the deque stays compact and indices stay stable.
  uint32_t idx = emptyIdx;
  if(idx == InvalidSlot) {
    idx = uint32_t(metas.size());
    metas.push_back(SlotMeta{});
    }
  auto& m = metas[idx];
  m.desc          = desc;
  m.allocated     = true;
  m.inUse         = true;
  m.lastUsedFrame = frameNo;
  m.lastTag       = tag ? tag : "";
  ++active;
  needsAlloc = true;
  return idx;
  }

uint32_t PoolModel::acquireAliased(AttachmentDesc desc, uint64_t byteSize, uint64_t alignment,
                                   const char* tag, bool& needsAlloc, bool& needsAliasBarrier) {
  aliasedMode       = true;
  needsAlloc        = false;
  needsAliasBarrier = false;
  ++frameAcquires;

  const uint64_t align = std::max<uint64_t>(alignment, 1u);
  const uint64_t size  = std::max<uint64_t>(byteSize, desc.estimatedBytes());
  frameReqBytes += size;

  auto overlapsAnyActive = [&](uint64_t off, uint64_t len) -> bool {
    const uint64_t end = off + len;
    for(const auto& m : metas) {
      if(!m.allocated || !m.inUse || m.heapGeneration != currentHeapGen)
        continue;
      if(rangesOverlap(off, end, m.heapOffset, m.heapOffset + m.allocBytes))
        return true;
      }
    return false;
    };

  auto overlapsEarlierDifferentSlot = [&](uint64_t off, uint64_t len, uint32_t selfIdx) -> bool {
    const uint64_t end = off + len;
    for(const auto& r : frameUsedRanges) {
      if(r.slot != selfIdx && rangesOverlap(off, end, r.begin, r.end))
        return true;
      }
    return false;
    };

  // 1) Prefer an existing free slot on the current heap generation with exact format & size
  //    whose physical range does not overlap any currently live attachment.
  uint32_t emptyIdx = InvalidSlot;
  for(uint32_t i = 0; i < uint32_t(metas.size()); ++i) {
    auto& m = metas[i];
    if(m.inUse)
      continue;
    if(!m.allocated) {
      if(emptyIdx == InvalidSlot)
        emptyIdx = i;
      continue;
      }
    if(m.heapGeneration == currentHeapGen && m.desc == desc &&
       m.allocBytes >= size && (m.heapOffset % align) == 0u &&
       !overlapsAnyActive(m.heapOffset, m.allocBytes)) {
      const bool sameFrame   = (m.lastUsedFrame == frameNo);
      const bool diffOverlap = overlapsEarlierDifferentSlot(m.heapOffset, m.allocBytes, i);
      const bool firstInNew  = frameUsedRanges.empty() && frameNo > 1u;
      if(diffOverlap || firstInNew) {
        needsAliasBarrier = true;
        ++frameAliasBarriers;
        }
      if(diffOverlap)
        ++framePhysicalAlias;
      m.inUse         = true;
      m.lastUsedFrame = frameNo;
      m.lastTag       = tag ? tag : "";
      ++active;
      ++frameReuses;
      if(sameFrame)
        ++frameAliasReuse;
      if(sameFrame || diffOverlap)
        frameSavedBytes += size;
      frameUsedRanges.push_back(ByteRange{m.heapOffset, m.heapOffset + m.allocBytes, i});
      frameHeapHighWater = std::max(frameHeapHighWater, m.heapOffset + m.allocBytes);
      return i;
      }
    }

  // 2) First-fit physical byte-offset placement against currently live slots on currentHeapGen.
  std::vector<ByteRange> live;
  live.reserve(active);
  for(uint32_t i = 0; i < uint32_t(metas.size()); ++i) {
    const auto& m = metas[i];
    if(m.allocated && m.inUse && m.heapGeneration == currentHeapGen)
      live.push_back(ByteRange{m.heapOffset, m.heapOffset + m.allocBytes, i});
    }
  std::sort(live.begin(), live.end(), [](const ByteRange& a, const ByteRange& b) {
    return a.begin < b.begin;
    });

  uint64_t offset = 0;
  for(const auto& r : live) {
    offset = alignUp(offset, align);
    if(offset + size <= r.begin)
      break;
    if(r.end > offset)
      offset = r.end;
    }
  offset = alignUp(offset, align);

  uint32_t idx = emptyIdx;
  if(idx == InvalidSlot) {
    idx = uint32_t(metas.size());
    metas.push_back(SlotMeta{});
    }

  const bool diffOverlap = overlapsEarlierDifferentSlot(offset, size, idx);
  const bool firstInNew  = frameUsedRanges.empty() && frameNo > 1u;
  if(diffOverlap || firstInNew) {
    needsAliasBarrier = true;
    ++frameAliasBarriers;
    }
  if(diffOverlap) {
    ++framePhysicalAlias;
    frameSavedBytes += size;
    }

  auto& m = metas[idx];
  m.desc           = desc;
  m.allocated      = true;
  m.inUse          = true;
  m.lastUsedFrame  = frameNo;
  m.heapOffset     = offset;
  m.allocBytes     = size;
  m.alignment      = align;
  m.heapGeneration = currentHeapGen;
  m.lastTag        = tag ? tag : "";
  ++active;
  needsAlloc = true;

  frameUsedRanges.push_back(ByteRange{offset, offset + size, idx});
  frameHeapHighWater = std::max(frameHeapHighWater, offset + size);
  return idx;
  }

void PoolModel::release(uint32_t idx) {
  assert(idx < metas.size());
  auto& m = metas[idx];
  assert(m.inUse);
  m.inUse = false;
  --active;
  }

void PoolModel::rollbackAcquire(uint32_t idx, bool wasFreshAlloc, uint64_t byteSize) {
  assert(idx < metas.size());
  auto& m = metas[idx];
  assert(m.inUse);
  m.inUse = false;
  --active;
  if(frameAcquires > 0u)
    --frameAcquires;
  const uint64_t sz = std::max<uint64_t>(byteSize, m.desc.estimatedBytes());
  frameReqBytes = (frameReqBytes >= sz) ? (frameReqBytes - sz) : 0u;
  if(!frameUsedRanges.empty() && frameUsedRanges.back().slot == idx)
    frameUsedRanges.pop_back();
  if(wasFreshAlloc) {
    m.allocated  = false;
    m.desc       = {};
    m.heapOffset = 0;
    m.allocBytes = 0;
    m.lastTag    = "";
    }
  }

void PoolModel::advanceHeapGeneration(uint64_t newCapacityBytes) {
  ++currentHeapGen;
  heapCapacityBytes = newCapacityBytes;
  // Active slots remain valid on the previous generation (their GPU textures hold heapOwner);
  // clear frameUsedRanges for the fresh heap so new placements start cleanly on the new heap.
  frameUsedRanges.clear();
  }

void PoolModel::collectOldGenerationSlots(std::vector<uint32_t>& outIndices) {
  outIndices.clear();
  for(uint32_t i = 0; i < uint32_t(metas.size()); ++i) {
    auto& m = metas[i];
    if(m.allocated && !m.inUse && m.allocBytes > 0u && m.heapGeneration != currentHeapGen) {
      m.allocated  = false;
      m.desc       = {};
      m.heapOffset = 0;
      m.allocBytes = 0;
      m.lastTag    = "";
      outIndices.push_back(i);
      }
    }
  }

void PoolModel::collectEvictions(uint32_t idleFrames, std::vector<uint32_t>& outIndices) {
  outIndices.clear();
  if(idleFrames == 0u)
    return;
  for(uint32_t i = 0; i < uint32_t(metas.size()); ++i) {
    auto& m = metas[i];
    if(m.allocated && !m.inUse && frameNo >= m.lastUsedFrame && (frameNo - m.lastUsedFrame) >= idleFrames) {
      m.allocated  = false;
      m.desc       = {};
      m.heapOffset = 0;
      m.allocBytes = 0;
      m.lastTag    = "";
      ++totalEvicted;
      outIndices.push_back(i);
      }
    }
  }

void PoolModel::reset() {
  assert(active == 0u);
  metas.clear();
  frameUsedRanges.clear();
  currentHeapGen     = 0;
  heapCapacityBytes  = 0;
  frameHeapHighWater = 0;
  frameAcquires      = 0;
  frameReuses        = 0;
  frameAliasReuse    = 0;
  framePhysicalAlias = 0;
  frameAliasBarriers = 0;
  frameReqBytes      = 0;
  frameSavedBytes    = 0;
  aliasedMode        = false;
  }

PoolStats PoolModel::stats() const {
  PoolStats s;
  s.activeCount         = active;
  s.acquireCount        = frameAcquires;
  s.reuseCount          = frameReuses;
  s.sameFrameReuse      = frameAliasReuse;
  s.physicalAliasReuses = framePhysicalAlias;
  s.aliasBarriers       = frameAliasBarriers;
  s.evictedCount        = totalEvicted;
  s.requestedBytes      = frameReqBytes;
  s.savedBytes          = frameSavedBytes;
  s.heapBytes           = heapCapacityBytes;
  s.heapHighWater       = frameHeapHighWater;
  uint64_t slotSum       = 0;
  uint64_t standaloneSum = 0;
  for(const auto& m : metas) {
    if(m.allocated) {
      ++s.slotCount;
      if(m.allocBytes > 0u) {
        slotSum += m.allocBytes;
        } else {
        const uint64_t est = m.desc.estimatedBytes();
        slotSum       += est;
        standaloneSum += est;
        }
      }
    }
  s.poolBytes = aliasedMode ? (std::max(heapCapacityBytes, frameHeapHighWater) + standaloneSum) : slotSum;
  return s;
  }

bool asyncComputeEnabled() {
  bool parsed = true;
  if(parseBoolEnv(std::getenv("OPENGOTHIC_ASYNC_COMPUTE"), parsed))
    return parsed;
  if(Settings::exists() && Settings::has("INTERNAL", "asyncCompute"))
    return Settings::getI("INTERNAL", "asyncCompute") != 0;
  return true;
  }

bool TransientPool::heapAliasingEnabled() {
  bool parsed = true;
  if(parseBoolEnv(std::getenv("OPENGOTHIC_TRANSIENT_HEAP_ALIASING"), parsed))
    return parsed;
  if(Settings::exists() && Settings::has("INTERNAL", "transientHeapAliasing"))
    return Settings::getI("INTERNAL", "transientHeapAliasing") != 0;
  return true;
  }

void TransientPool::beginFrame(Encoder<CommandBuffer>* cmd) {
  activeCmd         = cmd;
  heapGrewThisFrame = false;
  model.beginFrame();
  }

void TransientPool::endFrame() {
  activeCmd = nullptr;
  assert(model.activeCount() == 0u);
  if(heapGrewThisFrame) {
    heapGrewThisFrame = false;
    model.collectOldGenerationSlots(evictScratch);
    for(uint32_t idx : evictScratch) {
      if(idx < storage.size() && !storage[idx].isEmpty())
        Resources::recycle(std::move(storage[idx]));
      }
    }
  model.collectEvictions(PoolModel::IdleEvictFrames, evictScratch);
  for(uint32_t idx : evictScratch) {
    if(idx < storage.size() && !storage[idx].isEmpty())
      Resources::recycle(std::move(storage[idx]));
    }
  }

void TransientPool::reset() {
  activeCmd = nullptr;
  for(auto& att : storage) {
    if(!att.isEmpty())
      Resources::recycle(std::move(att));
    }
  storage.clear();
  reqCache.clear();
  heap              = Tempest::TransientHeap();
  heapTypeBits      = 0;
  heapGrewThisFrame = false;
  model.reset();
  }

AbstractGraphicsApi::AttachmentMemReq TransientPool::queryMemReq(const AttachmentDesc& desc) {
  for(const auto& c : reqCache) {
    if(c.desc == desc)
      return c.req;
    }
  Device::AsyncComputeSharingScope sharingScope(desc.asyncComputeShared);
  const auto req = Resources::device().attachmentMemReq(desc.format, desc.w, desc.h);
  reqCache.push_back(CachedReq{desc, req});
  return req;
  }

TransientPool::ScopedAttachment TransientPool::acquire(TextureFormat fmt, uint32_t w, uint32_t h, const char* tag,
                                                       bool asyncComputeShared) {
  auto& device = Resources::device();
  const AttachmentDesc desc{fmt, w, h, asyncComputeShared};
  const bool useAliasing = heapAliasingEnabled() && device.properties().transientHeapAliasing && w > 0u && h > 0u;

  if(useAliasing) {
    const auto req = queryMemReq(desc);
    const uint32_t nextTypeBits = (heapTypeBits == 0u) ? req.memoryTypeBits : (heapTypeBits & req.memoryTypeBits);
    if(req.size > 0u && nextTypeBits != 0u) {
      bool needsAlloc        = false;
      bool needsAliasBarrier = false;
      uint32_t idx = model.acquireAliased(desc, req.size, req.alignment, tag, needsAlloc, needsAliasBarrier);
      const uint64_t neededEnd = model.slots()[idx].heapOffset + req.size;

      if(heap.isEmpty() || neededEnd > heap.byteSize()) {
        constexpr uint64_t ChunkBytes = 4ull * 1024ull * 1024ull;
        const uint64_t grown = std::max<uint64_t>(neededEnd, (uint64_t(heap.byteSize()) * 3u) / 2u);
        const uint64_t cap   = alignUp(std::max<uint64_t>(grown, ChunkBytes), ChunkBytes);
        auto newHeap = device.transientHeap(size_t(cap), nextTypeBits);
        if(!newHeap.isEmpty()) {
          if(!heap.isEmpty())
            heapGrewThisFrame = true;
          heap         = std::move(newHeap);
          heapTypeBits = heap.memoryTypeBit();
          // Re-acquire onto the new generation so this slot starts at offset 0 of the fresh heap.
          model.rollbackAcquire(idx, needsAlloc, req.size);
          model.advanceHeapGeneration(heap.byteSize());
          idx = model.acquireAliased(desc, req.size, req.alignment, tag, needsAlloc, needsAliasBarrier);
          }
        }

      if(!heap.isEmpty() && (model.slots()[idx].heapOffset + req.size) <= heap.byteSize()) {
        if(idx >= storage.size())
          storage.resize(idx + 1u);
        if(needsAlloc || storage[idx].isEmpty()) {
          if(!storage[idx].isEmpty())
            Resources::recycle(std::move(storage[idx]));
          Device::AsyncComputeSharingScope sharingScope(asyncComputeShared);
          storage[idx] = device.attachment(heap, size_t(model.slots()[idx].heapOffset), fmt, w, h);
          }
        if(needsAliasBarrier && activeCmd != nullptr) {
          activeCmd->setFramebuffer({});
          activeCmd->aliasBarrier();
          }
        return ScopedAttachment(this, idx);
        }
      model.rollbackAcquire(idx, needsAlloc, req.size);
      }
    }

  bool needsAlloc = false;
  const uint32_t idx = model.acquire(desc, tag, needsAlloc);
  if(idx >= storage.size())
    storage.resize(idx + 1u);
  if(needsAlloc || storage[idx].isEmpty()) {
    Device::AsyncComputeSharingScope sharingScope(asyncComputeShared);
    storage[idx] = device.attachment(fmt, w, h);
    }
  return ScopedAttachment(this, idx);
  }

void TransientPool::releaseSlot(uint32_t idx) {
  model.release(idx);
  }

void FrameGraph::beginFrame(uint32_t externalMask) {
  passes.clear();
  if(passes.capacity() < 32u)
    passes.reserve(32u);
  produced    = externalMask;
  missingDeps = 0;
  }

void FrameGraph::recordPass(const char* name, uint32_t readMask, uint32_t writeMask, QueueKind queue) {
  const uint32_t missing = readMask & ~produced;
  if(missing != 0u)
    ++missingDeps;
  passes.push_back(PassEntry{name ? name : "", readMask, writeMask, queue});
  produced |= writeMask;
  }

FrameGraph::CompiledPlan FrameGraph::compile(uint32_t sinkMask) const {
  CompiledPlan plan;
  const uint32_t n = uint32_t(passes.size());
  if(n == 0u)
    return plan;

  // 1) Backward reachability from sinkMask to cull dead passes.
  std::vector<uint8_t> live(n, 0u);
  uint32_t needed = sinkMask;
  for(uint32_t rev = n; rev > 0u; --rev) {
    const uint32_t i = rev - 1u;
    if((passes[i].writes & needed) != 0u) {
      live[i] = 1u;
      needed  = (needed & ~passes[i].writes) | passes[i].reads;
      }
    }
  for(uint32_t i = 0; i < n; ++i) {
    if(live[i]) {
      plan.livePasses.push_back(i);
      if(passes[i].queue == QueueKind::AsyncCompute)
        ++plan.asyncComputePasses;
      } else {
      plan.culledPasses.push_back(i);
      }
    }

  // 2) Resource lifetime intervals & coalesced dependency barrier edges across live passes.
  constexpr uint32_t Invalid = ~0u;
  uint32_t firstUse[32];
  uint32_t lastUse[32];
  uint32_t lastWriter[32];
  std::vector<uint32_t> activeReaders[32];
  for(uint32_t b = 0; b < 32u; ++b) {
    firstUse[b]   = Invalid;
    lastUse[b]    = 0u;
    lastWriter[b] = Invalid;
    }

  for(uint32_t idx : plan.livePasses) {
    const auto& p = passes[idx];
    const uint32_t touched = p.reads | p.writes;

    // Coalesce dependencies from each distinct predecessor pass into one barrier edge.
    auto addEdge = [&](uint32_t src, uint32_t bit) {
      if(src == Invalid || src == idx)
        return;
      for(auto& e : plan.barriers) {
        if(e.srcPass == src && e.dstPass == idx) {
          e.resourceMask |= bit;
          return;
          }
        }
      const bool crossQ = (passes[src].queue != p.queue);
      plan.barriers.push_back(BarrierEdge{src, idx, bit, crossQ});
      if(crossQ)
        ++plan.crossQueueSyncs;
      };

    for(uint32_t b = 0; b < 32u; ++b) {
      const uint32_t bit = 1u << b;
      if((touched & bit) == 0u)
        continue;
      if(firstUse[b] == Invalid)
        firstUse[b] = idx;
      lastUse[b] = idx;
      const bool isRead  = (p.reads  & bit) != 0u;
      const bool isWrite = (p.writes & bit) != 0u;
      if(isRead && lastWriter[b] != Invalid)
        addEdge(lastWriter[b], bit);
      if(isWrite) {
        if(lastWriter[b] != Invalid)
          addEdge(lastWriter[b], bit);
        for(uint32_t reader : activeReaders[b])
          addEdge(reader, bit);
        activeReaders[b].clear();
        lastWriter[b] = idx;
        } else if(isRead) {
        activeReaders[b].push_back(idx);
        }
      }
    }

  for(uint32_t b = 0; b < 32u; ++b) {
    if(firstUse[b] != Invalid)
      plan.lifetimes.push_back(ResourceLifetime{1u << b, firstUse[b], lastUse[b]});
    }
  return plan;
  }

void FrameGraph::endFrame(const PoolStats& poolStats) {
  if(!dumpChecked) {
    dumpChecked = true;
    const char* env = std::getenv("OPENGOTHIC_RG_DUMP");
    dumpEnabled = (env != nullptr && std::string_view(env) == "1");
    }
  if(!dumpEnabled)
    return;
  // Wait a couple of frames so lazy passes & steady-state reuse show real aliasing numbers;
  // re-log only if a later frame reaches a new peak (e.g. bench enables DoF/MotionBlur mid-run).
  ++dumpFrames;
  if(dumpFrames < 3u)
    return;
  const bool newPeak = dumped && (poolStats.acquireCount > dumpedMaxAcquires || poolStats.savedBytes > dumpedMaxSaved);
  if(dumped && !newPeak)
    return;
  dumped            = true;
  dumpedMaxAcquires = std::max(dumpedMaxAcquires, poolStats.acquireCount);
  dumpedMaxSaved    = std::max(dumpedMaxSaved,    poolStats.savedBytes);
  const auto mib10 = [](uint64_t b) -> uint64_t {
    return (b * 10u + 524288u) / 1048576u;
    };
  const auto     plan  = compile(ResFinal);
  const uint64_t poolM = mib10(poolStats.poolBytes);
  const uint64_t hwM   = mib10(poolStats.heapHighWater);
  const uint64_t reqM  = mib10(poolStats.requestedBytes);
  const uint64_t savM  = mib10(poolStats.savedBytes);
  Log::i("rendergraph: ", passes.size(), " passes (live=", plan.livePasses.size(),
         ", culled=", plan.culledPasses.size(),
         ", barriers=", plan.barriers.size(),
         ", asyncCompute=", plan.asyncComputePasses,
         ", crossQueueSyncs=", plan.crossQueueSyncs,
         "), missingDeps=", missingDeps,
         ", transient slots=", poolStats.slotCount,
         ", acquires=", poolStats.acquireCount,
         ", sameFrameAlias=", poolStats.sameFrameReuse,
         ", physAlias=", poolStats.physicalAliasReuses,
         ", aliasBarriers=", poolStats.aliasBarriers,
         ", heap=", (poolM / 10u), ".", (poolM % 10u), " MiB",
         " (peak=", (hwM / 10u), ".", (hwM % 10u), " MiB)",
         ", requested=", (reqM / 10u), ".", (reqM % 10u), " MiB",
         ", saved=", (savM / 10u), ".", (savM % 10u), " MiB");
  if(!newPeak) {
    for(size_t i = 0; i < passes.size(); ++i)
      Log::i("  [", i, "] ", passes[i].name,
             passes[i].queue == QueueKind::AsyncCompute ? " [AsyncCompute]" : "");
    }
  }

} // namespace RenderGraph
