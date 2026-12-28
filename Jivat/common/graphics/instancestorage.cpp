#include "instancestorage.h"
#include "resources.h"
#include "shaders.h"
#include "utils/workers.h"
#include "frameprofile.h"

#include <Tempest/Log>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdint>

using namespace Tempest;

static uint32_t nextPot(uint32_t v) {
  v--;
  v |= v >> 1;
  v |= v >> 2;
  v |= v >> 4;
  v |= v >> 8;
  v |= v >> 16;
  v++;
  return v;
  }

static uint32_t alignAs(uint32_t sz, uint32_t alignment) {
  return ((sz+alignment-1)/alignment)*alignment;
  }

static void bitSet(std::vector<uint32_t>& b, size_t id) {
  static_assert(sizeof(std::atomic<uint32_t>)==sizeof(uint32_t));
  auto& bits = reinterpret_cast<std::atomic<uint32_t>&>(b[id/32]);
  const uint32_t mask = 1u << (id % 32);
  if((bits.load(std::memory_order_relaxed) & mask) != mask)
    bits.fetch_or(mask, std::memory_order_relaxed);
  }

static void bitSetRange(std::vector<uint32_t>& b, size_t first, size_t count) {
  static_assert(sizeof(std::atomic<uint32_t>)==sizeof(uint32_t));
  while(count>0) {
    const size_t offset = first%32;
    const size_t span = std::min(count,32-offset);
    const uint32_t mask = (UINT32_MAX >> (32-span)) << offset;
    auto& bits = reinterpret_cast<std::atomic<uint32_t>&>(b[first/32]);
    if((bits.load(std::memory_order_relaxed) & mask) != mask)
      bits.fetch_or(mask, std::memory_order_relaxed);
    first += span;
    count -= span;
    }
  }

// Calls run(begin,end) for every run of set bits among the words [firstWord, endWord)
// clamped to `count` total bits; word(w) gives the w-th 32-bit word of the bit set.
template<class Word, class Run>
static void scanRuns(size_t firstWord, size_t endWord, size_t count, Word word, Run run) {
  const size_t nWords = (count + 31) / 32;
  if(endWord > nWords)
    endWord = nWords;
  if(firstWord >= endWord)
    return;
  size_t begin = 0;
  bool   open  = false;
  for(size_t w = firstWord; w < endWord; ++w) {
    uint32_t bits = word(w);
    if(w + 1 == nWords && (count & 31u) != 0)
      bits &= (1u << (count & 31u)) - 1u;
    if(bits == 0) {
      if(open) {
        run(begin, w * 32);
        open = false;
        }
      continue;
      }
    if(bits == UINT32_MAX) {
      if(!open) {
        begin = w * 32;
        open  = true;
        }
      continue;
      }
    const size_t base = w * 32;
    uint32_t pos = 0;
    while(pos < 32) {
      if(!open) {
        const uint32_t rem = bits >> pos;
        if(rem == 0)
          break;
        pos  += uint32_t(std::countr_zero(rem));
        begin = base + pos;
        open  = true;
        } else {
        const uint32_t rem = (~bits) >> pos;
        if(rem == 0)
          break;
        pos += uint32_t(std::countr_zero(rem));
        run(begin, base + pos);
        open = false;
        }
      }
    }
  if(open)
    run(begin, std::min(endWord * 32, count));
  }

using namespace Tempest;

InstanceStorage::Id::Id(Id&& other) noexcept
  :owner(other.owner), rgn(other.rgn) {
  other.owner = nullptr;
  }

InstanceStorage::Id& InstanceStorage::Id::operator = (Id&& other) noexcept {
  std::swap(owner, other.owner);
  std::swap(rgn,   other.rgn);
  return *this;
  }

InstanceStorage::Id::~Id() {
  if(owner!=nullptr)
    owner->free(rgn);
  }

void InstanceStorage::Id::set(const Tempest::Matrix4x4* mat) {
  if(owner==nullptr)
    return;
  if(owner->uploadPending.load(std::memory_order_acquire))
    owner->join();

  auto* const dst = owner->dataCpu.data() + rgn.begin;
  auto* const src = reinterpret_cast<const uint8_t*>(mat);
  const size_t sz = rgn.asize;

  size_t off = 0;
  while(off + sizeof(uint64_t) <= sz) {
    uint64_t a = 0, b = 0;
    std::memcpy(&a, dst + off, sizeof(uint64_t));
    std::memcpy(&b, src + off, sizeof(uint64_t));
    if(a != b)
      break;
    off += sizeof(uint64_t);
    }
  if(off + sizeof(uint64_t) > sz) {
    while(off < sz && dst[off] == src[off])
      ++off;
    }

  const bool identical = (off == sz);
  if(FrameProfile::enabled()) {
    FrameProfile::add(FrameProfile::Amount::PaletteCalls,1);
    FrameProfile::add(FrameProfile::Amount::PaletteBytes,sz);
    if(identical) {
      FrameProfile::add(FrameProfile::Amount::IdenticalCalls,1);
      FrameProfile::add(FrameProfile::Amount::IdenticalBytes,sz);
      }
    }
  if(identical)
    return;
  std::memcpy(dst + off, src + off, sz - off);

  owner->markDirtyRange(rgn.begin/blockSz,(sz+blockSz-1)/blockSz);
  }

void InstanceStorage::Id::set(const Tempest::Matrix4x4& obj, size_t offset) {
  if(owner==nullptr)
    return;
  if(owner->uploadPending.load(std::memory_order_acquire))
    owner->join();

  auto data = reinterpret_cast<Matrix4x4*>(owner->dataCpu.data() + rgn.begin);
  if(data[offset] == obj)
    return;
  data[offset] = obj;
  owner->markDirty((rgn.begin+offset*sizeof(Matrix4x4))/blockSz);
  }

void InstanceStorage::Id::set(const void* data, size_t offset, size_t size) {
  if(owner==nullptr || size==0)
    return;
  if(owner->uploadPending.load(std::memory_order_acquire))
    owner->join();

  auto src = reinterpret_cast<const uint8_t*>(data);
  auto dst = (owner->dataCpu.data() + rgn.begin + offset);

  if(std::memcmp(src, dst, size)==0)
    return;

  std::memcpy(dst, src, size);
  const size_t firstBlock = (rgn.begin + offset) / blockSz;
  const size_t endBlock   = (rgn.begin + offset + size + blockSz - 1) / blockSz;
  if(endBlock == firstBlock + 1)
    owner->markDirty(firstBlock);
  else
    owner->markDirtyRange(firstBlock, endBlock - firstBlock);
  }


InstanceStorage::InstanceStorage() {
  dataCpu.reserve(131072);
  dataCpu.resize(sizeof(Matrix4x4)); // also avoid null-ssbo
  reinterpret_cast<Matrix4x4*>(dataCpu.data())->identity();

  patchBlock.reserve(16*1024);

  uploadTh = std::thread([this](){ uploadMain(); });
  }

InstanceStorage::~InstanceStorage() {
  join();
  {
    std::unique_lock<std::mutex> lck(sync);
    uploadFId = Resources::MaxFramesInFlight;
  }
  uploadCnd.notify_one();
  uploadTh.join();
  }

size_t InstanceStorage::gpuBytes() const {
  return (dataCpu.size() + 0xFFF) & ~size_t(0xFFF);
  }

size_t InstanceStorage::commitBytes() const {
  return std::max(gpuCapacity, gpuBytes());
  }

void InstanceStorage::setHistory(bool enabled) {
  if(history==enabled)
    return;
  if(uploadPending.load(std::memory_order_acquire))
    join();
  history      = enabled;
  historyValid = false;
  prevMinWord  = UINT32_MAX;
  prevMaxWord  = 0;
  if(enabled) {
    // nothing of the frames before is known: the next commit copies all of cur
    durtyPrev.assign(durty.size(), 0);
    fresh    .assign(durty.size(), 0);
    hasFresh = false;
    } else {
    Resources::recycle(std::move(dataGpuPrev));
    std::vector<uint32_t>().swap(durtyPrev);
    std::vector<uint32_t>().swap(fresh);
    std::vector<Copy>().swap(saveBlock);
    std::vector<Copy>().swap(freshBlock);
    hasFresh = false;
    }
  }

const Tempest::StorageBuffer& InstanceStorage::ssboPrev() const {
  if(history && historyValid && !dataGpuPrev.isEmpty() && dataGpuPrev.byteSize()==dataGpu.byteSize())
    return dataGpuPrev;
  return dataGpu;
  }

void InstanceStorage::noteDirtyWords(uint32_t firstWord, uint32_t endWord) {
  uint32_t curMin = dirtyMinWord.load(std::memory_order_relaxed);
  while(firstWord < curMin &&
        !dirtyMinWord.compare_exchange_weak(curMin, firstWord, std::memory_order_relaxed)) {}
  uint32_t curMax = dirtyMaxWord.load(std::memory_order_relaxed);
  while(endWord > curMax &&
        !dirtyMaxWord.compare_exchange_weak(curMax, endWord, std::memory_order_relaxed)) {}
  }

void InstanceStorage::markDirty(size_t blockId) {
  bitSet(durty, blockId);
  const uint32_t w = uint32_t(blockId / 32);
  noteDirtyWords(w, w + 1);
  }

void InstanceStorage::markDirtyRange(size_t firstBlock, size_t count) {
  if(count==0)
    return;
  bitSetRange(durty, firstBlock, count);
  noteDirtyWords(uint32_t(firstBlock / 32), uint32_t((firstBlock + count - 1) / 32 + 1));
  }

void InstanceStorage::pushCopies(std::vector<Copy>& out, size_t firstBlock, size_t endBlock) {
  // one workgroup of patch_copy.comp per Copy
  static constexpr uint32_t chunkSz = 4096;
  uint32_t at   = uint32_t(firstBlock*blockSz);
  uint32_t size = uint32_t((endBlock-firstBlock)*blockSz);
  while(size>0) {
    Copy c;
    c.at   = at;
    c.size = std::min(size, chunkSz);
    out.push_back(c);
    at   += c.size;
    size -= c.size;
    }
  }

InstanceStorage::Plan InstanceStorage::planCommit(size_t gpuCapacity, bool deferCopy) {
  Plan plan;
  const size_t   nWords  = (blockCnt + 31) / 32;
  const uint32_t rawMin  = dirtyMinWord.exchange(UINT32_MAX, std::memory_order_relaxed);
  const uint32_t rawMax  = dirtyMaxWord.exchange(0, std::memory_order_relaxed);
  const size_t   curBegW = rawMin < rawMax ? std::min<size_t>(rawMin, nWords) : nWords;
  const size_t   curEndW = rawMin < rawMax ? std::min<size_t>(rawMax, nWords) : 0;

  if(gpuCapacity!=commitBytes()) {
    // cur (and prev) are recreated from dataCpu: nothing is pending, no motion in this frame
    plan.grow = true;
    std::memset(durty.data(), 0, durty.size()*sizeof(uint32_t));
    if(history) {
      std::fill(durtyPrev.begin(), durtyPrev.end(), 0);
      prevMinWord = UINT32_MAX;
      prevMaxWord = 0;
      if(hasFresh) {
        std::fill(fresh.begin(), fresh.end(), 0);
        hasFresh = false;
        }
      historyValid = true;
      }
    return plan;
    }

  patchBlock.clear();
  copySpans.clear();
  size_t payloadSize = 0;
  { FrameProfile::Scope z(FrameProfile::Zone::StoragePlanScan);
  scanRuns(curBegW, curEndW, blockCnt, [this](size_t w){ return durty[w]; }, [&](size_t begin, size_t end) {
    uint32_t dst  = uint32_t(begin*blockSz);
    uint32_t size = uint32_t((end-begin)*blockSz);
    copySpans.push_back(CopySpan{dst, uint32_t(payloadSize), size});

    constexpr uint32_t chunkSz = 4096;
    Path p = {};
    p.dst  = dst;
    p.src  = uint32_t(payloadSize);
    while(size>0) {
      p.size       = std::min<uint32_t>(size, chunkSz);
      size        -= p.size;
      patchBlock.push_back(p);

      payloadSize += p.size;
      p.dst       += p.size;
      p.src       += p.size;
      }
    });
    }
  { FrameProfile::Scope z(FrameProfile::Zone::StoragePlanHistory);
  if(history) {
    // durtyPrev and fresh follow durty in alloc; a mismatch would be a bug, keep it harmless
    durtyPrev.resize(durty.size(), 0);
    fresh    .resize(durty.size(), 0);
    saveBlock.clear();
    freshBlock.clear();
    const size_t prevBegW = prevMinWord < prevMaxWord ? std::min<size_t>(prevMinWord, nWords) : nWords;
    const size_t prevEndW = prevMinWord < prevMaxWord ? std::min<size_t>(prevMaxWord, nWords) : 0;
    const size_t histBegW = std::min(curBegW, prevBegW);
    const size_t histEndW = std::max(curEndW, prevEndW);
    if(!historyValid) {
      // first commit with history: after the patch prev becomes a full copy of cur
      pushCopies(freshBlock, 0, (dataCpu.size()+blockSz-1)/blockSz);
      } else {
      // 1. save: dirty now or in the previous commit; cur still holds the previous state
      scanRuns(histBegW, histEndW, blockCnt, [this](size_t w){ return durty[w] | durtyPrev[w]; }, [this](size_t b, size_t e){
        pushCopies(saveBlock, b, e);
        });
      // 3. fresh: a new Id's past is its present
      if(hasFresh) {
        scanRuns(0, nWords, blockCnt, [this](size_t w){ return fresh[w]; }, [this](size_t b, size_t e){
          pushCopies(freshBlock, b, e);
          });
        }
      }
    if(histBegW < histEndW)
      std::memcpy(durtyPrev.data() + histBegW, durty.data() + histBegW, (histEndW - histBegW)*sizeof(uint32_t));
    if(curBegW < curEndW) {
      prevMinWord = uint32_t(curBegW);
      prevMaxWord = uint32_t(curEndW);
      } else {
      prevMinWord = UINT32_MAX;
      prevMaxWord = 0;
      }
    if(hasFresh) {
      std::memset(fresh.data(), 0, fresh.size()*sizeof(uint32_t));
      hasFresh = false;
      }
    historyValid = true;
    }
    }
  if(curBegW < curEndW)
    std::memset(durty.data() + curBegW, 0, (curEndW - curBegW)*sizeof(durty[0]));

  const bool copies = history && (saveBlock.size()>0 || freshBlock.size()>0);
  if(patchBlock.size()==0 && !copies)
    return plan;

  const size_t headerSize = patchBlock.size()*sizeof(Path);
  const size_t saveSize   = copies ? saveBlock .size()*sizeof(Copy) : 0;
  const size_t freshSize  = copies ? freshBlock.size()*sizeof(Copy) : 0;
  pendingHeaderSize  = headerSize;
  pendingPayloadSize = payloadSize;
  pendingSaveSize    = saveSize;
  pendingFreshSize   = freshSize;
  pendingTotalSize   = headerSize + payloadSize + saveSize + freshSize;

  plan.upload     = true;
  plan.patchCount = uint32_t(patchBlock.size());
  if(copies) {
    plan.saveBase   = uint32_t((headerSize + payloadSize) / 4);
    plan.saveCount  = uint32_t(saveBlock.size());
    plan.freshBase  = uint32_t((headerSize + payloadSize + saveSize) / 4);
    plan.freshCount = uint32_t(freshBlock.size());
    }
  if(!deferCopy)
    materializePatch();
  return plan;
  }

void InstanceStorage::materializePatch() {
  patchCpu.resize(pendingTotalSize);
  materializePatchTo(patchCpu.data());
  }

void InstanceStorage::materializePatchTo(uint8_t* dst) {
  FrameProfile::Scope z(FrameProfile::Zone::StoragePlanCopy);
  const uint32_t hdrBytes = uint32_t(pendingHeaderSize);
  for(auto& i : patchBlock) {
    // uint's in shader
    i.src  = (i.src + hdrBytes) / 4;
    i.dst /= 4;
    i.size /= 4;
    }
  if(pendingHeaderSize>0)
    std::memcpy(dst, patchBlock.data(), pendingHeaderSize);

  uint8_t* const payloadDst = dst + pendingHeaderSize;
  const uint8_t* const cpuSrc = dataCpu.data();
  for(const auto& sp : copySpans)
    std::memcpy(payloadDst + sp.src, cpuSrc + sp.dst, sp.size);

  auto pack = [dst](std::vector<Copy>& list, size_t at) {
    for(auto& i:list) {
      // uint's in shader
      i.at   /= 4;
      i.size /= 4;
      }
    if(list.size()>0)
      std::memcpy(dst + at, list.data(), list.size()*sizeof(Copy));
    };
  if(pendingSaveSize>0)
    pack(saveBlock,  pendingHeaderSize + pendingPayloadSize);
  if(pendingFreshSize>0)
    pack(freshBlock, pendingHeaderSize + pendingPayloadSize + pendingSaveSize);
  }

bool InstanceStorage::commit(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  FrameProfile::Scope timing(FrameProfile::Zone::StorageCommit);
  auto& device = Resources::device();

  std::atomic_thread_fence(std::memory_order_acquire);
  join();

  const size_t dataSize = commitBytes();
  if(dataGpu.byteSize()!=dataSize) {
    FrameProfile::Scope growth(FrameProfile::Zone::StorageGrow);
    FrameProfile::add(FrameProfile::Amount::GrowBytes,dataCpu.size());
    FrameProfile::add(FrameProfile::Amount::StorageGrowths,1);
    planCommit(dataGpu.byteSize());
    Resources::recycle(std::move(dataGpu));
    dataGpu = device.ssbo(BufferHeap::Device,Tempest::Uninitialized,dataSize);
    dataGpu.update(dataCpu);
    if(history) {
      // prev from the same CPU data: one frame without motion
      Resources::recycle(std::move(dataGpuPrev));
      dataGpuPrev = device.ssbo(BufferHeap::Device,Tempest::Uninitialized,dataSize);
      dataGpuPrev.update(dataCpu);
      }
    return true;
    }

  FrameProfile::Scope packing(FrameProfile::Zone::StoragePack);
  const Plan plan = planCommit(dataGpu.byteSize(), /*deferCopy=*/true);
  if(!plan.upload)
    return false;
  FrameProfile::add(FrameProfile::Amount::PatchCalls,1);
  FrameProfile::add(FrameProfile::Amount::PatchBytes,pendingTotalSize);
  FrameProfile::add(FrameProfile::Amount::PatchBlocks,plan.patchCount);
  packing.finish();

  FrameProfile::Scope dispatch(FrameProfile::Zone::StorageDispatch);
  auto& path = patchGpu[fId];
  if(path.byteSize() < pendingTotalSize) {
    path = device.ssbo(BufferHeap::Upload, Uninitialized, pendingTotalSize);
    }

  {
    std::unique_lock<std::mutex> lck(sync);
    uploadPending.store(true, std::memory_order_release);
    uploadFId = fId;
  }
  uploadCnd.notify_one();
  //path.update(patchCpu);

  if(history && dataGpuPrev.byteSize()!=dataGpu.byteSize()) {
    // history was just turned on: the plan's fresh list covers the whole buffer
    Resources::recycle(std::move(dataGpuPrev));
    dataGpuPrev = device.ssbo(BufferHeap::Device,Tempest::Uninitialized,dataGpu.byteSize());
    }

  // Copy lists live in this frame's patch buffer, uploaded by uploadTh and joined
  // before submit, exactly like the patch headers.
  auto copy = [&](uint32_t base, uint32_t count) {
    cmd.setBinding(0, dataGpuPrev);
    cmd.setBinding(1, dataGpu);
    cmd.setBinding(2, path);
    cmd.setPushData(base);
    cmd.setPipeline(Shaders::inst().patchCopy);
    cmd.dispatch(count);
    };

  cmd.setFramebuffer({});
  if(plan.saveCount>0)
    copy(plan.saveBase, plan.saveCount);
  if(plan.patchCount>0) {
    cmd.setBinding(0, dataGpu);
    cmd.setBinding(1, path);
    cmd.setPipeline(Shaders::inst().patch);
    cmd.dispatch(plan.patchCount);
    }
  if(plan.freshCount>0)
    copy(plan.freshBase, plan.freshCount);
  return false;
  }

void InstanceStorage::join() {
  FrameProfile::Scope timing(FrameProfile::Zone::StorageJoin);
  if(!uploadPending.load(std::memory_order_acquire))
    return;
  std::unique_lock<std::mutex> lck(sync);
  uploadDoneCnd.wait(lck,[this](){ return uploadFId<0; });
  }

// Split one allocation into independently releasable static descriptors.
// Take the smallest hole first, even if it cannot hold the whole batch.
size_t InstanceStorage::allocBlocks(std::span<Id> slots) {
  if(slots.empty()) return 0;
  size_t count=slots.size();
  if(!freeBySize.empty())
    count=std::min(count,freeBySize.begin()->first/blockSz);
  count=std::bit_floor(count);
  auto block=alloc(count*blockSz);
  for(size_t i=0;i<count;++i)
    slots[i]=Id(*this,Range{block.rgn.begin+i*blockSz,blockSz,blockSz});
  block.owner=nullptr;
  return count;
  }

InstanceStorage::Id InstanceStorage::alloc(const size_t size) {
  if(size==0)
    return Id(*this,Range());
  if(uploadPending.load(std::memory_order_acquire))
    join();

  const auto nsize = alignAs(nextPot(uint32_t(size)), alignment);
  auto it = freeBySize.lower_bound({nsize, 0});
  if(it != freeBySize.end()) {
    const size_t blkSize  = it->first;
    const size_t blkBegin = it->second;
    freeBySize.erase(it);
    freeByAddr.erase(blkBegin);

    Range ret;
    ret.begin = blkBegin;
    ret.size  = nsize;
    ret.asize = size;
    if(blkSize > nsize) {
      const size_t remBegin = blkBegin + nsize;
      const size_t remSize  = blkSize  - nsize;
      freeByAddr.emplace(remBegin, remSize);
      freeBySize.emplace(remSize, remBegin);
      }
    markFresh(ret);
    return Id(*this, ret);
    }
  Range r;
  r.begin = dataCpu.size();
  r.size  = nsize;
  r.asize = size;

  dataCpu.resize(dataCpu.size() + nsize);
  const size_t pages = gpuBytes();
  if(pages>gpuCapacity)
    gpuCapacity = std::max({pages, gpuCapacity*2, size_t(131072)});

  blockCnt = (dataCpu.size()+blockSz-1)/blockSz;
  durty.resize((blockCnt+32-1)/32, 0);
  // GPU capacity is page-rounded and its unused tail is uninitialized. Upload
  // every newly reserved block, including padding, even if the first palette is
  // zero or a later realloc exposes padding without changing the CPU bytes.
  markDirtyRange(r.begin/blockSz,r.size/blockSz);
  if(history) {
    durtyPrev.resize(durty.size(), 0);
    fresh    .resize(durty.size(), 0);
    }
  markFresh(r);
  return Id(*this,r);
  }

void InstanceStorage::markFresh(const Range& r) {
  // alloc runs on the main thread only (see rgn), but the bit set shares words
  // with neighbours, so mark it the same atomic way as durty
  if(history && r.size>0) {
    bitSetRange(fresh,r.begin/blockSz,r.size/blockSz);
    hasFresh = true;
    }
  }

bool InstanceStorage::realloc(Id& id, const size_t size) {
  if(uploadPending.load(std::memory_order_acquire))
    join();
  if(size==0) {
    if(id.isEmpty())
      return false;
    id = Id(*this,Range());
    return true;
    }

  if(size<=id.rgn.size) {
    id.rgn.asize = size;
    return false;
    }

  auto next = alloc(size);
  if(id.isEmpty()) {
    id = std::move(next);
    return true;
    }

  auto data = dataCpu.data();
  std::memcpy(data+next.rgn.begin, data+id.rgn.begin, id.rgn.asize);
  markDirtyRange(next.rgn.begin/blockSz,(id.rgn.asize+blockSz-1)/blockSz);
  id = std::move(next);
  return true;
  }

const Tempest::StorageBuffer& InstanceStorage::ssbo() const {
  return dataGpu;
  }

void InstanceStorage::free(const Range& r) {
  if(uploadPending.load(std::memory_order_acquire))
    join();
  if(r.size==0)
    return;
  size_t begin = r.begin;
  size_t size  = r.size;

  // Coalesce with right neighbor if adjacent.
  auto right = freeByAddr.lower_bound(begin);
  if(right!=freeByAddr.end() && begin+size==right->first) {
    size += right->second;
    freeBySize.erase({right->second, right->first});
    right = freeByAddr.erase(right);
    }
  // Coalesce with left neighbor if adjacent.
  if(right!=freeByAddr.begin()) {
    auto left = std::prev(right);
    if(left->first+left->second==begin) {
      begin = left->first;
      size += left->second;
      freeBySize.erase({left->second, left->first});
      freeByAddr.erase(left);
      }
    }
  freeByAddr.emplace(begin, size);
  freeBySize.emplace(size, begin);
  }

void InstanceStorage::uploadMain() {
  Workers::setThreadName("InstanceStorage upload");
  while(true) {
    std::unique_lock<std::mutex> lck(sync);
    uploadCnd.wait(lck,[this](){ return uploadFId>=0; });
    if(uploadFId==Resources::MaxFramesInFlight)
      break;
    const int32_t fId = uploadFId;
    lck.unlock();

    {
    // Execution interval and payload size, deliberately NOT the originating
    // dispatch frame. An async upload may overlap a later render attempt.
    FrameProfile::Scope upload(FrameProfile::Zone::StorageUploadWorker);
    upload.add(FrameProfile::Amount::UploadBytes, pendingTotalSize);
    if(auto* mapped = static_cast<uint8_t*>(patchGpu[fId].mappedData())) {
      materializePatchTo(mapped);
      patchGpu[fId].flushMapped(0, pendingTotalSize);
      } else {
      materializePatch();
      patchGpu[fId].update(patchCpu);
      }
    }

    lck.lock();
    uploadFId = -1;
    uploadPending.store(false, std::memory_order_release);
    lck.unlock();
    uploadDoneCnd.notify_all();
    }
  }
