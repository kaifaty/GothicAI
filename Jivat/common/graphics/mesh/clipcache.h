#pragma once

#include "cliparchive.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

class ClipCache final {
  public:
    using Clip = ClipArchive::Clip;
    using Samples = std::vector<asset::AnimationSample>;
    using Lease = std::shared_ptr<const Samples>;

    struct Stats {
      uint64_t reads=0, bytesRead=0, decodes=0, hits=0, misses=0;
      uint64_t failures=0, cancellations=0, evictions=0, budgetMisses=0;
      uint64_t firstPoseNs=0, readNs=0;
      uint64_t lockWaitNs=0, maxLockWaitNs=0;
      size_t   residentBytes=0, peakBytes=0, pending=0;
      };

    explicit ClipCache(std::shared_ptr<const ClipArchive> archive,size_t budget=8*1024*1024);
    ~ClipCache();
    const Clip* find(std::string_view key) const;
    // Pass a stable descriptor returned by find(). A null lease never delays the logical clock.
    Lease acquire(const Clip& clip);
    bool failed(const Clip& clip) const;
    bool budgetBlocked(const Clip& clip) const;
    void reset();
    size_t cpuBytes() const;
    Stats stats() const;

  private:
    using Clock = std::chrono::steady_clock;
    using Reader = std::function<Samples(const Clip&)>;
    using Lru = std::list<const Clip*>;
    struct Entry {
      Lease samples;
      Lru::iterator position;
      bool failed=false;
      bool blocked=false;
      bool queued=false;
      };

    ClipCache(std::shared_ptr<const ClipArchive> archive,size_t budget,Reader reader);
    bool makeRoom(size_t bytes);
    void run();

    std::shared_ptr<const ClipArchive> archive;
    const size_t budget;
    Reader reader;
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::deque<const Clip*> queue;
    std::unordered_map<const Clip*,Entry> entries;
    Lru lru;
    // Leases can outlive a reset or even the archive that supplied their samples.
    std::shared_ptr<std::atomic_size_t> resident=std::make_shared<std::atomic_size_t>(0);
    Stats totals;
    Clock::time_point firstRequest;
    uint64_t generation=0;
    bool stopping=false;
    std::thread worker;

    friend struct AnimationLookupContract;
    friend struct PoseClipContract;
  };
