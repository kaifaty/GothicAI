#include "rendergraph.h"

#include <Tempest/Device>
#include <Tempest/Log>
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <string_view>

#include "resources.h"

using namespace Tempest;

namespace RenderGraph {

void PoolModel::beginFrame() {
  assert(active == 0u);
  ++frameNo;
  frameAcquires   = 0;
  frameReuses     = 0;
  frameAliasReuse = 0;
  frameReqBytes   = 0;
  frameSavedBytes = 0;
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
    if(m.allocated && m.desc == desc) {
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

void PoolModel::release(uint32_t idx) {
  assert(idx < metas.size());
  auto& m = metas[idx];
  assert(m.inUse);
  m.inUse = false;
  --active;
  }

void PoolModel::collectEvictions(uint32_t idleFrames, std::vector<uint32_t>& outIndices) {
  outIndices.clear();
  if(idleFrames == 0u)
    return;
  for(uint32_t i = 0; i < uint32_t(metas.size()); ++i) {
    auto& m = metas[i];
    if(m.allocated && !m.inUse && frameNo >= m.lastUsedFrame && (frameNo - m.lastUsedFrame) >= idleFrames) {
      m.allocated = false;
      m.desc      = {};
      m.lastTag   = "";
      ++totalEvicted;
      outIndices.push_back(i);
      }
    }
  }

void PoolModel::reset() {
  assert(active == 0u);
  metas.clear();
  frameAcquires   = 0;
  frameReuses     = 0;
  frameAliasReuse = 0;
  frameReqBytes   = 0;
  frameSavedBytes = 0;
  }

PoolStats PoolModel::stats() const {
  PoolStats s;
  s.activeCount    = active;
  s.acquireCount   = frameAcquires;
  s.reuseCount     = frameReuses;
  s.sameFrameReuse = frameAliasReuse;
  s.evictedCount   = totalEvicted;
  s.requestedBytes = frameReqBytes;
  s.savedBytes     = frameSavedBytes;
  for(const auto& m : metas) {
    if(m.allocated) {
      ++s.slotCount;
      s.poolBytes += m.desc.estimatedBytes();
      }
    }
  return s;
  }

void TransientPool::beginFrame() {
  model.beginFrame();
  }

void TransientPool::endFrame() {
  assert(model.activeCount() == 0u);
  model.collectEvictions(PoolModel::IdleEvictFrames, evictScratch);
  for(uint32_t idx : evictScratch) {
    if(idx < storage.size() && !storage[idx].isEmpty())
      Resources::recycle(std::move(storage[idx]));
    }
  }

void TransientPool::reset() {
  for(auto& att : storage) {
    if(!att.isEmpty())
      Resources::recycle(std::move(att));
    }
  storage.clear();
  model.reset();
  }

TransientPool::ScopedAttachment TransientPool::acquire(TextureFormat fmt, uint32_t w, uint32_t h, const char* tag) {
  bool needsAlloc = false;
  const uint32_t idx = model.acquire(AttachmentDesc{fmt, w, h}, tag, needsAlloc);
  if(idx >= storage.size())
    storage.resize(idx + 1u);
  if(needsAlloc || storage[idx].isEmpty())
    storage[idx] = Resources::device().attachment(fmt, w, h);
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

void FrameGraph::recordPass(const char* name, uint32_t readMask, uint32_t writeMask) {
  const uint32_t missing = readMask & ~produced;
  if(missing != 0u)
    ++missingDeps;
  passes.push_back(PassEntry{name ? name : "", readMask, writeMask});
  produced |= writeMask;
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
  const uint64_t poolM = mib10(poolStats.poolBytes);
  const uint64_t reqM  = mib10(poolStats.requestedBytes);
  const uint64_t savM  = mib10(poolStats.savedBytes);
  Log::i("rendergraph: ", passes.size(), " passes, missingDeps=", missingDeps,
         ", transient slots=", poolStats.slotCount,
         ", acquires=", poolStats.acquireCount,
         ", sameFrameAlias=", poolStats.sameFrameReuse,
         ", pool=", (poolM / 10u), ".", (poolM % 10u), " MiB",
         ", requested=", (reqM / 10u), ".", (reqM % 10u), " MiB",
         ", saved=", (savM / 10u), ".", (savM % 10u), " MiB");
  if(!newPeak) {
    for(size_t i = 0; i < passes.size(); ++i)
      Log::i("  [", i, "] ", passes[i].name);
    }
  }

} // namespace RenderGraph
