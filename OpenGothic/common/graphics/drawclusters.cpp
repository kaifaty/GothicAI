#include "drawclusters.h"
#include "frameprofile.h"
#include "shaders.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstring>

#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/mesh/submesh/animmesh.h"

using namespace Tempest;

DrawClusters::DrawClusters() {
  scratch.header.reserve(1024);
  scratch.patch .reserve(1024);
  }

DrawClusters::~DrawClusters() {
  }

uint32_t DrawClusters::alloc(const PackedMesh::Cluster* cx, size_t firstMeshlet, size_t meshletCount, uint32_t bucketId,
                             uint16_t commandId, std::span<const PackedMesh::ClusterLevel> levels, uint32_t instanceId) {
  if(commandId==uint16_t(-1))
    return uint32_t(-1);

  const auto ret = implAlloc(meshletCount);
  assert(levels.empty() || levels.size()==meshletCount);
  assert(cx!=nullptr || instanceId!=uint32_t(-1));
  if(!levels.empty())
    allocLevels(ret, levels);
  for(size_t i=0; i<meshletCount; ++i) {
    Cluster c;
    // Instanced clusters get their world bounds when the instance matrix is set.
    if(cx!=nullptr) {
      c.pos = cx[i].pos;
      c.r   = cx[i].r;
      }
    c.bucketId     = bucketId;
    c.commandId    = commandId;
    c.firstMeshlet = uint32_t(firstMeshlet + i);
    c.meshletCount = 1;
    c.instanceId   = instanceId;
    clusters[ret+i] = c;

    historyGenerations[ret+i] = (historyGenerations[ret+i] + 1) & ~HistoryStatic;
    markHistoryDirty(ret+i);
    }

  const size_t dirtyWords = (clusters.size() + 32 - 1)/32;
  clustersDurty.resize(dirtyWords);
  clustersDurtyL1.resize((dirtyWords + 63)/64);
  markClusters(ret, meshletCount);
  return uint32_t(ret);
  }

uint32_t DrawClusters::alloc(const Bucket& bucket, size_t firstMeshlet, size_t meshletCount, uint32_t bucketId, uint16_t commandId) {
  const auto ret = implAlloc(1);

  Cluster& c = clusters[ret];
  if(bucket.staticMesh!=nullptr) {
    const float dispGrow = Displacement::enabled() ? bucket.mat.displacement.maxAbsCm() : 0.f;
    c.r = bucket.staticMesh->drawn.rConservative + bucket.mat.waveMaxAmplitude + dispGrow +
          FoliageTree::travel(bucket.mat.foliage, bucket.staticMesh->bbox.bbox[0], bucket.staticMesh->bbox.bbox[1]);
    } else
    c.r = bucket.animMesh->bbox.rConservative;
  c.bucketId     = bucketId;
  c.commandId    = commandId;
  c.firstMeshlet = uint32_t(firstMeshlet);
  c.meshletCount = uint32_t(meshletCount);
  c.instanceId   = uint32_t(-1);

  historyGenerations[ret] = (historyGenerations[ret] + 1) & ~HistoryStatic;
  markHistoryDirty(ret);

  const size_t dirtyWords = (clusters.size() + 32 - 1)/32;
  clustersDurty.resize(dirtyWords);
  clustersDurtyL1.resize((dirtyWords + 63)/64);
  markClusters(ret, 1);
  return uint32_t(ret);
  }

void DrawClusters::free(uint32_t id, uint32_t numCluster) {
  if(numCluster == 0 || id == uint32_t(-1))
    return;
  freeLevels(id, numCluster);
  freeShadows(id, numCluster);
  for(size_t i=0; i<numCluster; ++i) {
    auto& c = clusters[id + i];
    c = Cluster();
    c.r = -1;
    }
  markClusters(id, numCluster);

  Range r = {id, id+numCluster};
  auto at = std::lower_bound(freeList.begin(),freeList.end(),r,[](const Range& l, const Range& r){
    return l.begin<r.begin;
    });
  at = freeList.insert(at,r);
  auto next = at+1;
  if(next!=freeList.end() && at->end==next->begin) {
    next->begin = at->begin;
    at = freeList.erase(at);
    }
  if(at!=freeList.begin() && at->begin==(at-1)->end) {
    auto prev = (at-1);
    prev->end = at->end;
    at = freeList.erase(at);
    }
  }

bool DrawClusters::commit(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  FrameProfile::Scope z(FrameProfile::Zone::ClustersCommit);
  commitSideTables(cmd, fId);
  if(!clustersDurtyBit)
    return false;
  clustersDurtyBit = false;

  std::atomic_thread_fence(std::memory_order_acquire);
  const size_t needed = clusters.size()*sizeof(clusters[0]);

  auto& device = Resources::device();
  if(needed <= clustersGpu.byteSize() && !clustersGpu.isEmpty()) {
    patchClusters(cmd, fId);
    return false;
    }

  constexpr size_t Granularity = 256u*1024u;
  size_t csize = std::max(needed, clustersGpu.byteSize() + clustersGpu.byteSize()/2u);
  csize = std::max(Granularity, (csize + Granularity - 1u) & ~(Granularity - 1u));

  Resources::recycle(std::move(clustersGpu));
  clustersGpu  = device.ssbo(Tempest::Uninitialized, csize);
  if(needed > 0)
    clustersGpu.updateAsync(clusters.data(),0,needed);
  std::fill(clustersDurty.begin(), clustersDurty.end(), 0x0);
  std::fill(clustersDurtyL1.begin(), clustersDurtyL1.end(), 0x0);
  dirtyMinWord.store(UINT32_MAX, std::memory_order_relaxed);
  dirtyMaxWord.store(0, std::memory_order_relaxed);
  return true;
  }

DrawClusters::ShadowCluster DrawClusters::shadow(size_t id) const {
  if(id>=shadowIndices.size())
    return {};
  const uint32_t idx = shadowIndices[id];
  if(idx==0)
    return {};
  return shadows[idx-1];
  }

void DrawClusters::setShadow(size_t id, const ShadowCluster& sc) {
  if(shadow(id)==sc)
    return;
  if(sc.empty()) {
    if(id<shadowIndices.size() && shadowIndices[id]!=0) {
      freeShadowIds.push_back(shadowIndices[id]-1);
      shadowIndices[id] = 0;
      dirtyShadowIndices.begin = std::min(dirtyShadowIndices.begin, id);
      dirtyShadowIndices.end   = std::max(dirtyShadowIndices.end,   id+1);
      }
    return;
    }
  if(id>=shadowIndices.size())
    shadowIndices.resize(((id+1)+1023) & ~size_t(1023));
  uint32_t idx = shadowIndices[id];
  if(idx==0) {
    uint32_t slot = uint32_t(shadows.size());
    if(freeShadowIds.empty()) {
      shadows.push_back(sc);
      } else {
      slot = freeShadowIds.back();
      freeShadowIds.pop_back();
      shadows[slot] = sc;
      }
    shadowIndices[id] = slot+1;
    dirtyShadowIndices.begin = std::min(dirtyShadowIndices.begin, id);
    dirtyShadowIndices.end   = std::max(dirtyShadowIndices.end,   id+1);
    dirtyShadows.begin       = std::min(dirtyShadows.begin,       size_t(slot));
    dirtyShadows.end         = std::max(dirtyShadows.end,         size_t(slot)+1);
    return;
    }
  const size_t slot = idx-1;
  shadows[slot] = sc;
  dirtyShadows.begin = std::min(dirtyShadows.begin, slot);
  dirtyShadows.end   = std::max(dirtyShadows.end,   slot+1);
  }

void DrawClusters::freeShadows(uint32_t first, uint32_t count) {
  const auto end = std::min(size_t(first)+count, shadowIndices.size());
  for(size_t i=first; i<end; ++i) {
    const auto id = shadowIndices[i];
    if(id==0)
      continue;
    freeShadowIds.push_back(id-1);
    shadowIndices[i] = 0;
    dirtyShadowIndices.begin = std::min(dirtyShadowIndices.begin, i);
    dirtyShadowIndices.end   = std::max(dirtyShadowIndices.end,   i+1);
    }
  }

void DrawClusters::markHistoryDirty(size_t id) {
  dirtyHistory.begin = std::min(dirtyHistory.begin, id);
  dirtyHistory.end   = std::max(dirtyHistory.end,   id+1);
  if(!dirtyHistoryOverflow) {
    if(dirtyHistoryIds.size()<SparseHistoryLimit)
      dirtyHistoryIds.push_back(uint32_t(id));
    else
      dirtyHistoryOverflow = true;
    }
  }

void DrawClusters::setHistoryStatic(size_t id) {
  if((historyGenerations[id] & HistoryStatic)!=0)
    return;
  historyGenerations[id] |= HistoryStatic;
  markHistoryDirty(id);
  }

void DrawClusters::bumpHistory(size_t id) {
  const uint32_t gen = historyGenerations[id];
  historyGenerations[id] = (gen & HistoryStatic) | ((gen+1) & ~HistoryStatic);
  markHistoryDirty(id);
  }

void DrawClusters::allocLevels(size_t first, std::span<const PackedMesh::ClusterLevel> source) {
  if(const auto end = first+source.size(); end>levelIndices.size()) {
    // Round the addressable map up so growing the live set does not replace
    // the Metal/Vulkan buffer every time a new piece of the world streams in.
    levelIndices.resize((end+1023) & ~size_t(1023));
    }
  for(const auto& level : source) {
    if((level.flags & 1u)!=0) {
      uint32_t index = uint32_t(levels.size());
      if(freeLevelsIds.empty()) {
        levels.push_back(level);
        } else {
        index = freeLevelsIds.back();
        freeLevelsIds.pop_back();
        levels[index] = level;
        }
      levelIndices[first] = index+1;
      dirtyLevelIndices.begin = std::min(dirtyLevelIndices.begin, first);
      dirtyLevelIndices.end   = std::max(dirtyLevelIndices.end, first+1);
      dirtyLevels.begin       = std::min(dirtyLevels.begin, size_t(index));
      dirtyLevels.end         = std::max(dirtyLevels.end, size_t(index)+1);
      }
    ++first;
    }
  }

void DrawClusters::freeLevels(uint32_t first, uint32_t count) {
  const auto end = std::min(size_t(first)+count, levelIndices.size());
  for(size_t i=first; i<end; ++i) {
    const auto id = levelIndices[i];
    if(id==0)
      continue;
    freeLevelsIds.push_back(id-1);
    levelIndices[i] = 0;
    dirtyLevelIndices.begin = std::min(dirtyLevelIndices.begin, i);
    dirtyLevelIndices.end   = std::max(dirtyLevelIndices.end, i+1);
    }
  }

template<class T>
void DrawClusters::uploadRange(Encoder<CommandBuffer>& cmd, StorageBuffer& dst, const std::vector<T>& src,
                               Range& dirty, StorageBuffer& staging) {
  if(src.empty())
    return;
  auto& device = Resources::device();
  if(dst.byteSize()<src.size()*sizeof(T)) {
    Resources::recycle(std::move(dst));
    dst = device.ssbo(Tempest::Uninitialized, ((src.size()+1023) & ~size_t(1023))*sizeof(T));
    dst.updateAsync(src.data(), 0, src.size()*sizeof(T));
    }
  else if(dirty.begin<dirty.end) {
    // Device memory can be CPU-visible on Vulkan. Apply changes on the GPU,
    // after earlier frames have consumed the previous index/record pair.
    constexpr size_t wordsPerBlock = 1024;
    const size_t words = (dirty.end-dirty.begin)*sizeof(T)/sizeof(uint32_t);
    const size_t dstWord = dirty.begin*sizeof(T)/sizeof(uint32_t);
    const size_t blocks = (words+wordsPerBlock-1)/wordsPerBlock;
    const size_t headerWords = blocks*3;
    sidePatchScratch.resize(headerWords+words);
    for(size_t i=0; i<blocks; ++i) {
      const size_t offset = i*wordsPerBlock;
      sidePatchScratch[i*3+0] = uint32_t(dstWord+offset);
      sidePatchScratch[i*3+1] = uint32_t(headerWords+offset);
      sidePatchScratch[i*3+2] = uint32_t(std::min(words-offset,wordsPerBlock));
      }
    std::memcpy(sidePatchScratch.data()+headerWords, src.data()+dirty.begin, words*sizeof(uint32_t));
    if(staging.byteSize()<sidePatchScratch.size()*sizeof(uint32_t))
      staging = device.ssbo(BufferHeap::Upload, sidePatchScratch);
    else
      staging.update(sidePatchScratch);
    cmd.setFramebuffer({});
    cmd.setBinding(0, dst);
    cmd.setBinding(1, staging);
    cmd.setPipeline(Shaders::inst().patch);
    cmd.dispatch(blocks);
    }
  dirty = {size_t(-1), 0};
  }

void DrawClusters::uploadHistory(Encoder<CommandBuffer>& cmd, StorageBuffer& staging) {
  if(historyGenerations.empty())
    return;
  auto& device = Resources::device();
  if(historyGpu.byteSize()<historyGenerations.size()*sizeof(uint32_t)) {
    Resources::recycle(std::move(historyGpu));
    historyGpu = device.ssbo(Tempest::Uninitialized, ((historyGenerations.size()+1023) & ~size_t(1023))*sizeof(uint32_t));
    historyGpu.updateAsync(historyGenerations.data(), 0, historyGenerations.size()*sizeof(uint32_t));
    dirtyHistory = {size_t(-1), 0};
    dirtyHistoryIds.clear();
    dirtyHistoryOverflow = false;
    return;
    }
  if(dirtyHistoryOverflow) {
    uploadRange(cmd, historyGpu, historyGenerations, dirtyHistory, staging);
    dirtyHistoryIds.clear();
    dirtyHistoryOverflow = false;
    return;
    }
  if(dirtyHistoryIds.empty())
    return;

  std::sort(dirtyHistoryIds.begin(), dirtyHistoryIds.end());
  dirtyHistoryIds.erase(std::unique(dirtyHistoryIds.begin(), dirtyHistoryIds.end()), dirtyHistoryIds.end());

  constexpr size_t wordsPerBlock = 1024;
  const size_t n = dirtyHistoryIds.size();
  size_t blocks = 0;
  for(size_t i=0; i<n; ) {
    size_t j = i + 1;
    while(j<n && dirtyHistoryIds[j]==dirtyHistoryIds[j-1]+1 && (j-i)<wordsPerBlock)
      ++j;
    ++blocks;
    i = j;
    }
  const size_t headerWords = blocks*3;
  sidePatchScratch.resize(headerWords + n);
  size_t b = 0;
  size_t dataOff = headerWords;
  for(size_t i=0; i<n; ) {
    size_t j = i + 1;
    while(j<n && dirtyHistoryIds[j]==dirtyHistoryIds[j-1]+1 && (j-i)<wordsPerBlock)
      ++j;
    const size_t   len = j - i;
    const uint32_t dst = dirtyHistoryIds[i];
    sidePatchScratch[b*3+0] = dst;
    sidePatchScratch[b*3+1] = uint32_t(dataOff);
    sidePatchScratch[b*3+2] = uint32_t(len);
    std::memcpy(sidePatchScratch.data()+dataOff, historyGenerations.data()+dst, len*sizeof(uint32_t));
    dataOff += len;
    ++b;
    i = j;
    }
  if(staging.byteSize()<sidePatchScratch.size()*sizeof(uint32_t))
    staging = device.ssbo(BufferHeap::Upload, sidePatchScratch);
  else
    staging.update(sidePatchScratch);
  cmd.setFramebuffer({});
  cmd.setBinding(0, historyGpu);
  cmd.setBinding(1, staging);
  cmd.setPipeline(Shaders::inst().patch);
  cmd.dispatch(blocks);

  dirtyHistory = {size_t(-1), 0};
  dirtyHistoryIds.clear();
  dirtyHistoryOverflow = false;
  }

void DrawClusters::commitSideTables(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  static_assert(sizeof(PackedMesh::ClusterLevel)==48);
  static_assert(offsetof(PackedMesh::ClusterLevel, errorCm)==32);
  auto& device = Resources::device();
  if(noLevelsGpu.isEmpty()) {
    const PackedMesh::ClusterLevel none {};
    noLevelsGpu = device.ssbo(&none, sizeof(none));
    }
  if(noShadowsGpu.isEmpty()) {
    const ShadowCluster none {};
    noShadowsGpu = device.ssbo(&none, sizeof(none));
    }
  uploadRange(cmd, levelIndicesGpu,    levelIndices,       dirtyLevelIndices,  sidePatch[fId][0]);
  uploadRange(cmd, levelsGpu,          levels,             dirtyLevels,        sidePatch[fId][1]);
  uploadRange(cmd, shadowIndicesGpu,   shadowIndices,      dirtyShadowIndices, sidePatch[fId][2]);
  uploadRange(cmd, shadowsGpu,         shadows,            dirtyShadows,       sidePatch[fId][3]);
  uploadHistory(cmd, sidePatch[fId][4]);
  }

size_t DrawClusters::implAlloc(size_t count) {
  size_t bestFit = size_t(-1), bfDiff = size_t(-1);
  for(size_t i=0; i<freeList.size(); ++i) {
    auto f  = freeList[i];
    auto sz = (f.end - f.begin);
    if(sz==count) {
      freeList.erase(freeList.begin()+int(i));
      return f.begin;
      }
    if(sz<count)
      continue;
    if(sz-count < bfDiff)
      bestFit = i;
    }

  if(bestFit != size_t(-1)) {
    auto& f = freeList[bestFit];
    f.end -= count;
    return f.end;
    }

  size_t ret = clusters.size();
  clusters.resize(clusters.size() + count);
  historyGenerations.resize(clusters.size(), 0);
  return ret;
  }

void DrawClusters::patchClusters(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  std::vector<uint32_t>& header = scratch.header;
  std::vector<Cluster>&  patch  = scratch.patch;

  header.clear();
  patch.clear();

  const uint32_t minW = dirtyMinWord.exchange(UINT32_MAX, std::memory_order_relaxed);
  const uint32_t maxW = dirtyMaxWord.exchange(0, std::memory_order_relaxed);
  if(minW <= maxW && minW < clustersDurty.size()) {
    const size_t endW   = std::min(clustersDurty.size(), size_t(maxW) + 1);
    const size_t firstB = size_t(minW) / 64;
    const size_t endB   = std::min(clustersDurtyL1.size(), (endW + 63) / 64);
    for(size_t b = firstB; b < endB; ++b) {
      uint64_t l1 = clustersDurtyL1[b];
      if(l1 == 0)
        continue;
      clustersDurtyL1[b] = 0;
      const size_t wordBase = b * 64;
      while(l1 != 0) {
        const size_t wOff = size_t(std::countr_zero(l1));
        l1 &= l1 - 1;
        const size_t i = wordBase + wOff;
        if(i >= endW)
          break;
        uint32_t mask = clustersDurty[i];
        if(mask==0x0)
          continue;
        clustersDurty[i] = 0x0;

        const size_t base = i*32;
        while(mask != 0) {
          const uint32_t r = uint32_t(std::countr_zero(mask));
          mask &= mask - 1;
          const size_t idx = base + r;
          if(idx >= clusters.size())
            break;
          patch.push_back(clusters[idx]);
          header.push_back(uint32_t(idx));
          }
        }
      }
    }

  if(header.empty())
    return;

  auto& device = Resources::device();
  auto& p = this->patch[fId];

  if(header.size()*sizeof(header[0]) <= p.indices.byteSize()) {
    p.indices.update(header);
    } else {
    p.indices = device.ssbo(BufferHeap::Upload, header);
    }

  if(patch.size()*sizeof(patch[0]) <= p.data.byteSize()) {
    p.data.update(patch);
    } else {
    p.data = device.ssbo(BufferHeap::Upload, patch);
    }

  const uint32_t count = uint32_t(header.size());
  cmd.setFramebuffer({});
  cmd.setBinding(0, clustersGpu);
  cmd.setBinding(1, p.data);
  cmd.setBinding(2, p.indices);
  cmd.setPushData(count);
  cmd.setPipeline(Shaders::inst().clusterPatch);
  cmd.dispatchThreads(count);
  }

void DrawClusters::markClusters(size_t id, size_t count) {
  if(count == 0)
    return;
  static_assert(sizeof(std::atomic<uint32_t>)==sizeof(uint32_t));
  static_assert(sizeof(std::atomic<uint64_t>)==sizeof(uint64_t));
  const size_t   endId  = id + count;
  const uint32_t firstW = uint32_t(id / 32);
  const uint32_t lastW  = uint32_t((endId - 1) / 32);
  for(uint32_t w = firstW; w <= lastW; ++w) {
    const uint32_t lo   = (w == firstW) ? uint32_t(id & 31u) : 0u;
    const uint32_t hi   = (w == lastW && (endId & 31u) != 0u) ? uint32_t(endId & 31u) : 32u;
    const uint32_t bits = (hi == 32u ? ~0u : ((1u << hi) - 1u)) & (~0u << lo);
    reinterpret_cast<std::atomic<uint32_t>&>(clustersDurty[w]).fetch_or(bits, std::memory_order_relaxed);
    }
  const uint32_t firstB = firstW / 64;
  const uint32_t lastB  = lastW / 64;
  for(uint32_t b = firstB; b <= lastB; ++b) {
    const uint32_t lo = (b == firstB) ? (firstW & 63u) : 0u;
    const uint32_t hi = (b == lastB && ((lastW + 1u) & 63u) != 0u) ? ((lastW + 1u) & 63u) : 64u;
    const uint64_t bits = (hi == 64u ? ~uint64_t(0) : ((uint64_t(1) << hi) - 1u)) & (~uint64_t(0) << lo);
    auto& l1 = reinterpret_cast<std::atomic<uint64_t>&>(clustersDurtyL1[b]);
    if((l1.load(std::memory_order_relaxed) & bits) != bits)
      l1.fetch_or(bits, std::memory_order_relaxed);
    }
  uint32_t curMin = dirtyMinWord.load(std::memory_order_relaxed);
  while(firstW < curMin && !dirtyMinWord.compare_exchange_weak(curMin, firstW, std::memory_order_relaxed)) {}
  uint32_t curMax = dirtyMaxWord.load(std::memory_order_relaxed);
  while(lastW > curMax && !dirtyMaxWord.compare_exchange_weak(curMax, lastW, std::memory_order_relaxed)) {}
  if(!clustersDurtyBit.load(std::memory_order_relaxed))
    clustersDurtyBit.store(true, std::memory_order_release);
  }
