#include "clipcache.h"

#include <Tempest/Log>
#include <algorithm>
#include <stdexcept>

namespace {
// The lease owns both the decoded samples and their charge, even across a cache reset.
struct SampleBlock {
  ClipCache::Samples samples;
  std::shared_ptr<std::atomic_size_t> resident;

  ~SampleBlock() {
    if(!resident) return;
    const auto bytes=samples.size()*sizeof(asset::AnimationSample);
    ClipCache::Samples{}.swap(samples);
    resident->fetch_sub(bytes);
    }
  };

uint64_t elapsed(std::chrono::steady_clock::time_point start) {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now()-start).count());
  }
}

ClipCache::ClipCache(std::shared_ptr<const ClipArchive> src,size_t limit)
  :ClipCache(std::move(src),limit,{}) {
  }

ClipCache::ClipCache(std::shared_ptr<const ClipArchive> src,size_t limit,Reader read)
  :archive(std::move(src)),budget(limit),reader(std::move(read)),worker(&ClipCache::run,this) {
  }

ClipCache::~ClipCache() {
  {
    std::lock_guard lock(mutex);
    stopping=true;
    }
  wake.notify_one();
  worker.join();
  }

const ClipCache::Clip* ClipCache::find(std::string_view key) const {
  return archive ? archive->find(key) : nullptr;
  }

ClipCache::Lease ClipCache::acquire(const Clip& clip) {
  if(clip.bytes==0) {
    static const auto empty=std::make_shared<const Samples>();
    return empty;
    }
  std::unique_lock lock(mutex,std::try_to_lock);
  if(!lock) {
    const auto start=Clock::now();
    lock.lock();
    const auto ns=elapsed(start);
    totals.lockWaitNs+=ns;
    totals.maxLockWaitNs=std::max(totals.maxLockWaitNs,ns);
    }
  const auto [it,inserted]=entries.try_emplace(&clip);
  auto& entry=it->second;
  if(entry.samples) {
    ++totals.hits;
    lru.splice(lru.begin(),lru,entry.position);
    return entry.samples;
    }
  ++totals.misses;
  if(inserted || (entry.blocked && !entry.queued)) {
    if(clip.bytes>budget) {
      ++totals.budgetMisses;
      entry.failed=true;
      recordPeak();
      return {};
      }
    if(totals.pending==0 && totals.firstPoseNs==0) firstRequest=Clock::now();
    queue.push_back(&clip);
    entry.queued=true;
    ++totals.pending;
    recordPeak();
    wake.notify_one();
    }
  return {};
  }

bool ClipCache::failed(const Clip& clip) const {
  std::lock_guard lock(mutex);
  auto it=entries.find(&clip);
  return it!=entries.end() && it->second.failed;
  }

bool ClipCache::budgetBlocked(const Clip& clip) const {
  std::lock_guard lock(mutex);
  auto it=entries.find(&clip);
  return it!=entries.end() && it->second.blocked;
  }

void ClipCache::reset() {
  std::lock_guard lock(mutex);
  ++generation;
  totals.cancellations+=totals.pending;
  totals.pending=0;
  queue.clear();
  entries.clear();
  lru.clear();
  }

ClipCache::Stats ClipCache::stats() const {
  std::lock_guard lock(mutex);
  auto result=totals;
  result.residentBytes=resident->load();
  if(fixedBytes!=0)
    result.animationBytes=animationBytes(result.residentBytes);
  return result;
  }

void ClipCache::probeLibraryBytes(size_t bytes) {
  std::lock_guard lock(mutex);
  if(fixedBytes==0)
    fixedBytes=sizeof(*this)+(archive ? archive->cpuBytes() : 0);
  libraryBytes=bytes;
  recordPeak();
  }

void ClipCache::recordPeak() {
  if(fixedBytes!=0)
    totals.peakAnimationBytes=std::max(totals.peakAnimationBytes,animationBytes(resident->load()));
  }

size_t ClipCache::animationBytes(size_t samples) const {
  return fixedBytes+libraryBytes+samples+
         entries.size()*sizeof(decltype(entries)::value_type)+(queue.size()+lru.size())*sizeof(const Clip*);
  }

bool ClipCache::makeRoom(size_t bytes) {
  auto it=lru.end();
  while(resident->load()>budget-bytes) {
    if(it==lru.begin()) return false;
    --it;
    auto old=entries.find(*it);
    if(old->second.samples.use_count()!=1) continue;
    entries.erase(old);
    it=lru.erase(it);
    ++totals.evictions;
    }
  return true;
  }

void ClipCache::run() {
  std::unique_lock lock(mutex);
  for(;;) {
    wake.wait(lock,[this]{ return stopping || !queue.empty(); });
    if(stopping) return;
    const auto* clip=queue.front();
    queue.pop_front();
    if(!makeRoom(size_t(clip->bytes))) {
      // Pinned samples still count against the budget. A later acquire can retry.
      ++totals.budgetMisses;
      --totals.pending;
      auto& entry=entries.at(clip);
      entry.blocked=true;
      entry.queued=false;
      continue;
      }
    const auto epoch=generation;
    ++totals.reads;
    lock.unlock();
    const auto start=Clock::now();
    std::shared_ptr<SampleBlock> block;
    try {
      auto samples=reader ? reader(*clip) : archive->read(*clip);
      if(samples.size()!=clip->bytes/sizeof(asset::AnimationSample) ||
         samples.capacity()>clip->bytes/sizeof(asset::AnimationSample))
        throw std::runtime_error("unexpected pose allocation");
      block=std::make_shared<SampleBlock>();
      block->samples=std::move(samples);
      }
    catch(const std::exception& e) {
      Tempest::Log::e("Animation block ",clip->name,": ",e.what());
      }
    const auto duration=elapsed(start);
    lock.lock();
    totals.readNs+=duration;
    if(block) {
      totals.bytesRead+=clip->bytes;
      ++totals.decodes;
      }
    // reset() may have enqueued the same descriptor again in another generation.
    if(epoch!=generation || stopping) continue;
    --totals.pending;
    auto& entry=entries.at(clip);
    entry.queued=false;
    entry.blocked=false;
    if(!block) {
      ++totals.failures;
      entry.failed=true;
      continue;
      }
    lru.push_front(clip);
    entry.position=lru.begin();
    // Only published blocks belong to the cache. Capture the charge before
    // a concurrent release of a lease from an earlier generation.
    block->resident=resident;
    const auto bytes=size_t(clip->bytes);
    const auto chargedBytes=resident->fetch_add(bytes)+bytes;
    entry.samples=Lease(block,&block->samples);
    totals.peakBytes=std::max(totals.peakBytes,chargedBytes);
    if(fixedBytes!=0)
      totals.peakAnimationBytes=std::max(totals.peakAnimationBytes,animationBytes(chargedBytes));
    if(!totals.firstPoseNs) totals.firstPoseNs=elapsed(firstRequest);
    }
  }
