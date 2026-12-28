// Standalone contract test & paired A/B/B/A scale benchmark for Society::EventQueue
// (2-level hierarchical timing wheel + 4-ary heaps + intrusive 4-byte node handles).
// Links only society-core — zero game assets, zero GPU/window.

#include "society/core.h"
#include "society/journal.h"
#include "society/society.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_SOCIETY_QUEUE_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_SOCIETY_QUEUE_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_SOCIETY_QUEUE_HAS_ASAN 1
#endif
#if !defined(GOTHIC_SOCIETY_QUEUE_HAS_ASAN)
#  define GOTHIC_SOCIETY_QUEUE_HAS_ASAN 0
#endif

static_assert(sizeof(Society::Pending) == 12, "Pending must remain 12 bytes");
static_assert(sizeof(Society::WheelNode) == 20, "WheelNode must remain 20 bytes");
static_assert(std::is_trivially_copyable_v<Society::WheelNode>);
static_assert(std::is_nothrow_move_constructible_v<Society::EventQueue>);
static_assert(std::is_nothrow_move_assignable_v<Society::EventQueue>);

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_SOCIETY_QUEUE_HAS_ASAN == 0);

#if !GOTHIC_SOCIETY_QUEUE_HAS_ASAN
struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += static_cast<uint64_t>(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += static_cast<uint64_t>(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

void require(bool ok, const std::string& msg) {
  if(!ok)
    throw std::runtime_error("society_queue_contract: " + msg);
  }

} // namespace

#if !GOTHIC_SOCIETY_QUEUE_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
#endif

namespace Society {

struct EventQueueContractAccess final {
  static SimTime cursor(const EventQueue& q) noexcept { return q.cursor; }
  static int64_t l0Page(const EventQueue& q) noexcept { return q.l0Page; }
  static size_t  activeHeapSize(const EventQueue& q) noexcept { return q.activeHeap.size(); }
  static size_t  overflowSize(const EventQueue& q) noexcept { return q.overflow.size(); }
  static size_t  underflowSize(const EventQueue& q) noexcept { return q.underflow.size(); }
  static uint32_t freeHead(const EventQueue& q) noexcept { return q.freeHead; }
  static size_t  nodesCapacity(const EventQueue& q) noexcept { return q.nodes.capacity(); }

  static bool inActiveHeap(const EventQueue& q, uint32_t nodeIdx) noexcept {
    return nodeIdx < q.nodes.size() && q.nodes[nodeIdx].next == EventQueue::InActiveHeap;
    }
  static bool inOverflow(const EventQueue& q, uint32_t nodeIdx) noexcept {
    return nodeIdx < q.nodes.size() && q.nodes[nodeIdx].next == EventQueue::InOverflow;
    }
  static bool inUnderflow(const EventQueue& q, uint32_t nodeIdx) noexcept {
    return nodeIdx < q.nodes.size() && q.nodes[nodeIdx].next == EventQueue::InUnderflow;
    }
  static bool inL0(const EventQueue& q, uint32_t nodeIdx) noexcept {
    if(!q.isLive(nodeIdx))
      return false;
    const auto& n = q.nodes[nodeIdx];
    if(n.next >= EventQueue::InUnderflow)
      return false;
    return n.p.time >= q.cursor && (int64_t(n.p.time) >> EventQueue::L0Bits) == q.l0Page;
    }
  static bool inL1(const EventQueue& q, uint32_t nodeIdx) noexcept {
    if(!q.isLive(nodeIdx))
      return false;
    const auto& n = q.nodes[nodeIdx];
    if(n.next >= EventQueue::InUnderflow)
      return false;
    const int64_t page = int64_t(n.p.time) >> EventQueue::L0Bits;
    return n.p.time >= q.cursor && page > q.l0Page && page < q.l0Page + int64_t(EventQueue::L1Size);
    }

  static void auditZeroTombstones(const State& s, const char* context) {
    require(s.queue.validateStructure(), std::string(context) + ": queue structure invalid");
    require(s.seq - s.processed == s.queue.size(),
            std::string(context) + ": seq - processed != queue.size()");

    std::vector<uint8_t> referenced(s.queue.nodeCount(), 0u);
    const auto markHandle = [&](uint32_t handle, uint32_t npc, bool body, Society::Pending::Kind kind) {
      if(handle == 0)
        return;
      const uint32_t idx = handle - 1u;
      require(s.queue.isLive(idx), std::string(context) + ": dead handle");
      require(referenced[idx] == 0u, std::string(context) + ": duplicate handle reference");
      referenced[idx] = 1u;
      const auto& p = s.queue.node(idx).p;
      require(p.npc() == npc, std::string(context) + ": handle npc mismatch");
      if(body)
        require(p.kind() == Pending::Arrival || p.kind() == Pending::Settle,
                std::string(context) + ": bodyHandle kind mismatch");
      else
        require(p.kind() == kind, std::string(context) + ": handle kind mismatch");
      };

    for(uint32_t i = 0; i < uint32_t(s.bodyHandle.size()); ++i)
      markHandle(s.bodyHandle[i], i, true, Pending::Arrival);
    for(uint32_t i = 0; i < uint32_t(s.needHandle.size()); ++i)
      markHandle(s.needHandle[i], i, false, Pending::Need);
    for(uint32_t i = 0; i < uint32_t(s.actHandle.size()); ++i)
      markHandle(s.actHandle[i], i, false, Pending::Activity);
    for(uint32_t i = 0; i < uint32_t(s.recheckHandle.size()); ++i)
      markHandle(s.recheckHandle[i], i, false, Pending::Recheck);

    std::vector<uint32_t> live;
    s.queue.collectLiveIndices(live);
    require(live.size() == s.queue.size(), std::string(context) + ": live index count mismatch");
    for(uint32_t idx : live) {
      const auto kind = s.queue.node(idx).p.kind();
      if(kind == Pending::RoutineChange || kind == Pending::Begin || kind == Pending::Social) {
        require(referenced[idx] == 0u, std::string(context) + ": multi-active event referenced by handle");
        } else {
        require(referenced[idx] == 1u, std::string(context) + ": orphan single-active tombstone in EventQueue");
        }
      }
    }
  };

} // namespace Society

namespace {

// Exact pre-#2953 baseline oracle: std::vector<Pending> binary heap + seq tombstones + compactQueue.
class BaselineBinaryHeapQueue final {
  public:
    std::vector<Society::Pending> heap;
    std::vector<Society::Seq>     bodySeq;
    std::vector<Society::Seq>     needSeq;
    std::vector<Society::Seq>     actSeq;
    std::vector<Society::Seq>     recheckSeq;
    Society::Seq                  queueSeq  = 0;
    uint64_t                      seq       = 0;
    uint64_t                      processed = 0;
    uint64_t                      compacts  = 0;
    size_t                        liveSingle = 0;
    size_t                        liveMulti  = 0;

    static bool later(const Society::Pending& x, const Society::Pending& y) noexcept {
      return x.time != y.time ? x.time > y.time : x.seq > y.seq;
      }

    void reset(size_t npcs, size_t reserveCap) {
      heap.clear();
      heap.reserve(reserveCap);
      bodySeq.assign(npcs, 0u);
      needSeq.assign(npcs, 0u);
      actSeq.assign(npcs, 0u);
      recheckSeq.assign(npcs, 0u);
      queueSeq   = 0;
      seq        = 0;
      processed  = 0;
      compacts   = 0;
      liveSingle = 0;
      liveMulti  = 0;
      }

    size_t liveCount() const noexcept { return liveSingle + liveMulti; }
    bool   empty() const noexcept { return liveCount() == 0; }

    bool isLive(const Society::Pending& p) const noexcept {
      const uint32_t npc = p.npc();
      const Society::Seq key = p.seq + 1u;
      switch(p.kind()) {
        case Society::Pending::Arrival:
        case Society::Pending::Settle:
          return bodySeq[npc] == key;
        case Society::Pending::Need:
          return needSeq[npc] == key;
        case Society::Pending::Activity:
          return actSeq[npc] == key;
        case Society::Pending::Recheck:
          return recheckSeq[npc] == key;
        case Society::Pending::RoutineChange:
        case Society::Pending::Begin:
        case Society::Pending::Social:
          return true;
        }
      return false;
      }

    void compactQueue() {
      size_t keep = 0;
      for(size_t i = 0; i < heap.size(); ++i) {
        if(isLive(heap[i]))
          heap[keep++] = heap[i];
        }
      const uint64_t dropped = uint64_t(heap.size() - keep);
      heap.resize(keep);
      processed += dropped;
      std::make_heap(heap.begin(), heap.end(), later);
      ++compacts;
      }

    void maybeCompact() {
      const size_t live = liveCount();
      if(heap.size() >= 256 && (heap.size() - live) > live)
        compactQueue();
      }

    void rebase() {
      compactQueue();
      std::vector<Society::Pending> sorted = heap;
      std::sort(sorted.begin(), sorted.end(), [](const Society::Pending& a, const Society::Pending& b) {
        return a.seq < b.seq;
        });
      Society::Seq next = 0;
      for(auto& p : sorted) {
        const uint32_t npc = p.npc();
        const auto kind    = p.kind();
        const Society::Seq newSeq = next++;
        const Society::Seq newKey = newSeq + 1u;
        p.seq = newSeq;
        if(kind == Society::Pending::Arrival || kind == Society::Pending::Settle)
          bodySeq[npc] = newKey;
        else if(kind == Society::Pending::Need)
          needSeq[npc] = newKey;
        else if(kind == Society::Pending::Activity)
          actSeq[npc] = newKey;
        else if(kind == Society::Pending::Recheck)
          recheckSeq[npc] = newKey;
        }
      heap = std::move(sorted);
      std::make_heap(heap.begin(), heap.end(), later);
      queueSeq = next;
      }

    void pushMulti(Society::SimTime t, uint32_t npc, Society::Pending::Kind kind) {
      if(queueSeq >= 0xF0000000u)
        rebase();
      const Society::Seq id = queueSeq++;
      ++seq;
      ++liveMulti;
      heap.push_back(Society::Pending::make(t, id, npc, kind));
      std::push_heap(heap.begin(), heap.end(), later);
      }

    void pushSingle(std::vector<Society::Seq>& arr, Society::SimTime t, uint32_t npc, Society::Pending::Kind kind) {
      if(queueSeq >= 0xF0000000u)
        rebase();
      const Society::Seq id = queueSeq++;
      ++seq;
      if(arr[npc] == 0)
        ++liveSingle;
      arr[npc] = id + 1u;
      heap.push_back(Society::Pending::make(t, id, npc, kind));
      std::push_heap(heap.begin(), heap.end(), later);
      maybeCompact();
      }

    void cancelSingle(std::vector<Society::Seq>& arr, uint32_t npc) {
      if(arr[npc] != 0) {
        arr[npc] = 0;
        --liveSingle;
        maybeCompact();
        }
      }

    void pushBody(Society::SimTime t, uint32_t npc, Society::Pending::Kind kind) {
      pushSingle(bodySeq, t, npc, kind);
      }
    void cancelBody(uint32_t npc) { cancelSingle(bodySeq, npc); }
    void pushNeed(Society::SimTime t, uint32_t npc) {
      pushSingle(needSeq, t, npc, Society::Pending::Need);
      }
    void cancelNeed(uint32_t npc) { cancelSingle(needSeq, npc); }
    void pushActivity(Society::SimTime t, uint32_t npc) {
      pushSingle(actSeq, t, npc, Society::Pending::Activity);
      }
    void cancelActivity(uint32_t npc) { cancelSingle(actSeq, npc); }
    void pushRecheck(Society::SimTime t, uint32_t npc) {
      pushSingle(recheckSeq, t, npc, Society::Pending::Recheck);
      }
    void cancelRecheck(uint32_t npc) { cancelSingle(recheckSeq, npc); }

    Society::Time minTime() {
      while(!heap.empty() && !isLive(heap.front())) {
        std::pop_heap(heap.begin(), heap.end(), later);
        heap.pop_back();
        ++processed;
        }
      return heap.empty() ? std::numeric_limits<Society::Time>::max() : Society::Time(heap.front().time);
      }

    Society::Pending popMin() {
      for(;;) {
        std::pop_heap(heap.begin(), heap.end(), later);
        const Society::Pending p = heap.back();
        heap.pop_back();
        ++processed;
        const uint32_t npc = p.npc();
        const Society::Seq key = p.seq + 1u;
        switch(p.kind()) {
          case Society::Pending::Arrival:
          case Society::Pending::Settle:
            if(bodySeq[npc] != key)
              continue;
            bodySeq[npc] = 0;
            --liveSingle;
            return p;
          case Society::Pending::Need:
            if(needSeq[npc] != key)
              continue;
            needSeq[npc] = 0;
            --liveSingle;
            return p;
          case Society::Pending::Activity:
            if(actSeq[npc] != key)
              continue;
            actSeq[npc] = 0;
            --liveSingle;
            return p;
          case Society::Pending::Recheck:
            if(recheckSeq[npc] != key)
              continue;
            recheckSeq[npc] = 0;
            --liveSingle;
            return p;
          case Society::Pending::RoutineChange:
          case Society::Pending::Begin:
          case Society::Pending::Social:
            --liveMulti;
            return p;
          }
        }
      }

    size_t memoryBytes() const noexcept {
      return heap.capacity() * sizeof(Society::Pending) +
             (bodySeq.capacity() + needSeq.capacity() + actSeq.capacity() + recheckSeq.capacity()) * sizeof(Society::Seq);
      }
  };

// Intrusive-handle wrapper matching Society::State::queue + core.h pushSingle/cancelHandle.
class IntrusiveQueueWrapper final {
  public:
    Society::EventQueue       queue;
    std::vector<uint32_t>     bodyHandle;
    std::vector<uint32_t>     needHandle;
    std::vector<uint32_t>     actHandle;
    std::vector<uint32_t>     recheckHandle;
    Society::Seq              queueSeq  = 0;
    uint64_t                  seq       = 0;
    uint64_t                  processed = 0;

    void reset(size_t npcs, size_t reserveCap) {
      queue.clear();
      queue.initAt(0);
      queue.reserve(reserveCap);
      bodyHandle.assign(npcs, 0u);
      needHandle.assign(npcs, 0u);
      actHandle.assign(npcs, 0u);
      recheckHandle.assign(npcs, 0u);
      queueSeq  = 0;
      seq       = 0;
      processed = 0;
      }

    bool empty() const noexcept { return queue.empty(); }
    size_t size() const noexcept { return queue.size(); }
    Society::Time minTime() const noexcept { return queue.minTime(); }

    void rebase() {
      std::vector<uint32_t> order;
      queue.collectLiveIndices(order);
      std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        return queue.node(a).p.seq < queue.node(b).p.seq;
        });
      Society::Seq next = 0;
      for(uint32_t idx : order)
        queue.setNodeSeq(idx, next++);
      queueSeq = next;
      }

    void pushMulti(Society::SimTime t, uint32_t npc, Society::Pending::Kind kind) {
      if(queueSeq >= 0xF0000000u)
        rebase();
      const Society::Seq id = queueSeq++;
      ++seq;
      queue.push(Society::Pending::make(t, id, npc, kind));
      }

    void pushSingle(std::vector<uint32_t>& handles, Society::SimTime t, uint32_t npc, Society::Pending::Kind kind) {
      if(queueSeq >= 0xF0000000u)
        rebase();
      const Society::Seq id = queueSeq++;
      ++seq;
      const auto p = Society::Pending::make(t, id, npc, kind);
      if(handles[npc] != 0) {
        ++processed;
        queue.replace(handles[npc] - 1u, p);
        } else {
        handles[npc] = queue.push(p) + 1u;
        }
      }

    void cancelSingle(std::vector<uint32_t>& handles, uint32_t npc) {
      if(handles[npc] != 0) {
        queue.erase(handles[npc] - 1u);
        handles[npc] = 0;
        ++processed;
        }
      }

    void pushBody(Society::SimTime t, uint32_t npc, Society::Pending::Kind kind) {
      pushSingle(bodyHandle, t, npc, kind);
      }
    void cancelBody(uint32_t npc) { cancelSingle(bodyHandle, npc); }
    void pushNeed(Society::SimTime t, uint32_t npc) {
      pushSingle(needHandle, t, npc, Society::Pending::Need);
      }
    void cancelNeed(uint32_t npc) { cancelSingle(needHandle, npc); }
    void pushActivity(Society::SimTime t, uint32_t npc) {
      pushSingle(actHandle, t, npc, Society::Pending::Activity);
      }
    void cancelActivity(uint32_t npc) { cancelSingle(actHandle, npc); }
    void pushRecheck(Society::SimTime t, uint32_t npc) {
      pushSingle(recheckHandle, t, npc, Society::Pending::Recheck);
      }
    void cancelRecheck(uint32_t npc) { cancelSingle(recheckHandle, npc); }

    Society::Pending popMin() {
      const Society::Pending p = queue.popMin();
      ++processed;
      const uint32_t npc = p.npc();
      switch(p.kind()) {
        case Society::Pending::Arrival:
        case Society::Pending::Settle:
          bodyHandle[npc] = 0;
          break;
        case Society::Pending::Need:
          needHandle[npc] = 0;
          break;
        case Society::Pending::Activity:
          actHandle[npc] = 0;
          break;
        case Society::Pending::Recheck:
          recheckHandle[npc] = 0;
          break;
        case Society::Pending::RoutineChange:
        case Society::Pending::Begin:
        case Society::Pending::Social:
          break;
        }
      return p;
      }

    size_t memoryBytes() const noexcept {
      return queue.memoryBytes() +
             (bodyHandle.capacity() + needHandle.capacity() + actHandle.capacity() + recheckHandle.capacity()) *
                 sizeof(uint32_t);
      }
  };

// --- Suite 1: White-box edge cases & differential fuzz ---------------------------------------------------

bool samePending(const Society::Pending& a, const Society::Pending& b) noexcept {
  return a.time == b.time && a.seq == b.seq && a.npcKind == b.npcKind;
  }

void testEventQueueEdgeCases() {
  using EQ = Society::EventQueue;
  using CA = Society::EventQueueContractAccess;
  using P  = Society::Pending;

  // 1. Default-constructed empty queue invariants
  {
    EQ q;
    require(q.empty() && q.size() == 0, "default queue not empty");
    require(q.minTime() == std::numeric_limits<Society::Time>::max(), "empty minTime mismatch");
    std::vector<P> sorted;
    q.collectSorted(sorted);
    require(sorted.empty(), "empty collectSorted not empty");
    require(q.validateStructure(), "empty validateStructure failed");
    q.clear();
    require(q.empty() && q.validateStructure(), "cleared empty queue invalid");
  }

  // 2. Negative initAt clamped to 0, negative push -> underflow without moving cursor backward
  {
    EQ q;
    q.initAt(-500);
    require(CA::cursor(q) == 0 && CA::l0Page(q) == 0, "negative initAt must clamp cursor to 0");
    const uint32_t u1 = q.push(P::make(-10, 1, 1, P::Need));
    const uint32_t u2 = q.push(P::make(std::numeric_limits<Society::SimTime>::min(), 2, 2, P::Social));
    const uint32_t l0 = q.push(P::make(5, 3, 3, P::Arrival));
    require(CA::inUnderflow(q, u1) && CA::inUnderflow(q, u2) && CA::inL0(q, l0) &&
            CA::underflowSize(q) == 2, "region classification failed");
    require(q.minTime() == std::numeric_limits<Society::SimTime>::min(), "minTime underflow INT32_MIN mismatch");
    require(q.validateStructure(), "underflow structure invalid");

    const P p0 = q.popMin();
    require(p0.time == std::numeric_limits<Society::SimTime>::min() && CA::cursor(q) == 0,
            "underflow pop moved cursor backward");
    const P p1 = q.popMin();
    require(p1.time == -10 && CA::cursor(q) == 0, "second underflow pop mismatch");
    require(CA::freeHead(q) != EQ::InvalidNode, "freed underflow node not placed on intrusive free-list");
    const P p2 = q.popMin();
    require(p2.time == 5 && CA::cursor(q) == 5, "L0 pop did not advance cursor");
    require(q.empty() && q.validateStructure(), "drained underflow queue invalid");
    const size_t capBefore = CA::nodesCapacity(q);
    const uint32_t reused  = q.push(P::make(12, 4, 4, P::Need));
    require(CA::nodesCapacity(q) == capBefore && reused < 3u, "free-list slot was not reused");
  }

  // 3. Push/replace at t == cursor while !activeHeap.empty() + 4-ary heap remove siftUp/siftDown
  {
    EQ q;
    q.initAt(100);
    std::vector<uint32_t> nodes;
    for(uint32_t s = 10; s < 22; ++s)
      nodes.push_back(q.push(P::make(100, s, s, P::Social)));
    // Pop one to force L0[100] -> activeHeap
    const P first = q.popMin();
    require(first.time == 100 && first.seq == 10, "activeHeap tie pop failed");
    require(CA::activeHeapSize(q) == 11 && CA::cursor(q) == 100, "activeHeap did not activate");
    require(q.validateStructure(), "activeHeap structure invalid");

    // Push a smaller seq at t == cursor while !activeHeap.empty(), and a larger seq at t == cursor
    const uint32_t earlyTie = q.push(P::make(100, 5, 1, P::Need));
    const uint32_t lateTie  = q.push(P::make(100, 99, 2, P::Activity));
    require(CA::inActiveHeap(q, earlyTie) && CA::inActiveHeap(q, lateTie),
            "push at t==cursor during !activeHeap.empty() did not route to activeHeap");
    require(q.minTime() == 100 && q.validateStructure(), "activeHeap push structure invalid");

    // Replace a node from L0 into activeHeap at t == cursor, and replace a node out of activeHeap to L1
    const uint32_t fromL0 = q.push(P::make(105, 7, 3, P::Recheck));
    require(CA::inL0(q, fromL0), "fromL0 not in L0");
    q.replace(fromL0, P::make(100, 3, 3, P::Recheck));
    require(CA::inActiveHeap(q, fromL0), "replace into t==cursor did not enter activeHeap");
    q.replace(lateTie, P::make(3000, 99, 2, P::Activity));
    require(CA::inL1(q, lateTie), "replace out of activeHeap to L1 failed");

    // Erase deep/middle activeHeap node (exercises siftUp/siftDown on swap with back)
    q.erase(nodes.back()); // seq 21
    q.erase(nodes[2]);     // seq 12
    require(q.validateStructure(), "activeHeap erase structure invalid");

    const P pNext = q.popMin();
    require(pNext.seq == 3 && pNext.time == 100, "activeHeap min seq after replace failed");
    const P pEarly = q.popMin();
    require(pEarly.seq == 5 && pEarly.time == 100, "activeHeap min seq 5 failed");
    // Replace the sole remaining entry in activeHeap with t == cursor -> routes back to L0[cursor], then pop cleanly
    {
      EQ qSolo;
      qSolo.initAt(200);
      const uint32_t a = qSolo.push(P::make(200, 1, 1, P::Social));
      const uint32_t b = qSolo.push(P::make(200, 2, 2, P::Social));
      require(qSolo.popMin().seq == 1 && CA::activeHeapSize(qSolo) == 1 && CA::inActiveHeap(qSolo, b),
              "sole activeHeap setup failed");
      qSolo.replace(b, P::make(200, 9, 2, P::Social));
      require(CA::activeHeapSize(qSolo) == 0 && CA::inL0(qSolo, b) && qSolo.minTime() == 200 &&
              qSolo.validateStructure(), "replacing sole activeHeap entry at t==cursor failed to route to L0");
      const P pSolo = qSolo.popMin();
      require(pSolo.time == 200 && pSolo.seq == 9 && qSolo.empty() && qSolo.validateStructure(),
              "pop after sole activeHeap replace failed");
      (void)a;
    }

    // Replace the last entry in L1[b1] while its l1MinValid bit is 0 (dirty)
    {
      EQ qL1;
      qL1.initAt(0);
      const int32_t baseT = 2 << EQ::L0Bits;
      const uint32_t e1 = qL1.push(P::make(baseT + 10, 1, 1, P::Need));
      const uint32_t e2 = qL1.push(P::make(baseT + 200, 2, 2, P::Need));
      require(CA::inL1(qL1, e1) && CA::inL1(qL1, e2), "L1 dirty setup failed");
      // Erasing the min entry leaves e2 in L1[b1] with l1MinValid bit cleared to 0
      qL1.erase(e1);
      require(CA::inL1(qL1, e2) && qL1.validateStructure(), "L1 erase min left invalid structure");
      // Replace e2 (the last entry in L1[b1]) while l1MinValid bit is still 0 (without calling minTime first)
      qL1.replace(e2, P::make(100, 3, 2, P::Need));
      require(CA::inL0(qL1, e2) && qL1.minTime() == 100 && qL1.validateStructure(),
              "replacing last L1 entry while l1MinValid==0 failed");
      require(qL1.popMin().seq == 3 && qL1.empty() && qL1.validateStructure(),
              "drain after dirty L1 replace failed");
    }
  }

  // 4. pullOverflow() triggered on BOTH L1 cascade AND overflow jump + near NeverSimTime (INT32_MAX)
  {
    EQ q;
    q.initAt(0);
    const int32_t l1Limit = int32_t(EQ::L1Size << EQ::L0Bits); // page 512 = 1048576
    const uint32_t triggerL1 = q.push(P::make(10 << EQ::L0Bits, 1, 1, P::Begin)); // page 10 in L1
    const uint32_t ovIntoL0  = q.push(P::make(l1Limit + 50, 2, 2, P::Need));     // page 512 -> enters L1 when l0Page=10
    const uint32_t ovIntoL1  = q.push(P::make(l1Limit + (5 << EQ::L0Bits) + 7, 3, 3, P::Social)); // page 517 -> enters L1 when l0Page=10
    const uint32_t ovStay    = q.push(P::make(l1Limit + (20 << EQ::L0Bits), 4, 4, P::Social));    // page 532 -> stays overflow when l0Page=10
    const uint32_t neverEv   = q.push(P::make(Society::NeverSimTime, 5, 5, P::Need));
    const uint32_t nearNever = q.push(P::make(Society::NeverSimTime - 1, 6, 6, P::Activity));

    require(CA::inL1(q, triggerL1) && CA::inOverflow(q, ovIntoL0) && CA::inOverflow(q, ovIntoL1) &&
            CA::inOverflow(q, ovStay) && CA::inOverflow(q, neverEv) && CA::inOverflow(q, nearNever),
            "overflow initial placement mismatch");

    // Pop triggerL1 -> cascades L1 page 10 -> pulls ovIntoL0 (512) & ovIntoL1 (517) into L1!
    const P popped1 = q.popMin();
    require(popped1.seq == 1 && CA::l0Page(q) == 10, "L1 cascade did not advance l0Page");
    require(CA::inL1(q, ovIntoL0) && CA::inL1(q, ovIntoL1) && CA::inOverflow(q, ovStay),
            "pullOverflow on L1 cascade did not pull exact pages");
    require(q.validateStructure(), "structure invalid after L1 cascade pullOverflow");

    // Push page525 (>= 10 + 512 = 522) into overflow while l0Page == 10; then cascade to ovIntoL0 (512, limit = 1024)
    const uint32_t page525 = q.push(P::make(525 << EQ::L0Bits, 7, 7, P::Begin));
    require(CA::inOverflow(q, page525), "page525 must start in overflow when l0Page==10");
    const P p2 = q.popMin();
    require(p2.time == l1Limit + 50 && p2.seq == 2 && CA::l0Page(q) == 512, "pop ovIntoL0 cascade mismatch");
    require(CA::inL1(q, page525) && CA::inL1(q, ovStay), "pullOverflow on cascade did not move page525 & ovStay into L1");
    require(q.validateStructure(), "structure invalid after page525 pullOverflow");
    const P p3 = q.popMin();
    require(p3.time == l1Limit + (5 << EQ::L0Bits) + 7 && p3.seq == 3, "pop ovIntoL1 mismatch");
    const P p7 = q.popMin();
    require(p7.time == (525 << EQ::L0Bits) && p7.seq == 7, "pop page525 mismatch");
    const P p4 = q.popMin();
    require(p4.time == l1Limit + (20 << EQ::L0Bits) && p4.seq == 4, "pop ovStay mismatch");

    // Now L0 and L1 are empty; remaining items are nearNever & neverEv in overflow -> triggers overflow jump!
    // Replace neverEv to same page as nearNever so overflow jump pulls neverEv into L0 via pullOverflow!
    require(CA::overflowSize(q) == 2 && CA::inOverflow(q, nearNever) && CA::inOverflow(q, neverEv),
            "nearNever/neverEv must be in overflow");
    const P pNear = q.popMin();
    require(pNear.time == Society::NeverSimTime - 1 && pNear.seq == 6, "overflow jump pop nearNever mismatch");
    require(CA::inL0(q, neverEv), "overflow jump pullOverflow did not move INT32_MAX into L0");
    require(q.minTime() == Society::NeverSimTime && q.validateStructure(), "minTime INT32_MAX mismatch");
    const P pNever = q.popMin();
    require(pNever.time == Society::NeverSimTime && pNever.seq == 5, "pop INT32_MAX mismatch");
    require(q.empty() && q.validateStructure(), "queue not empty after INT32_MAX pop");
  }

  // 5. Copy & Move semantics + moved-from safety
  {
    EQ src;
    src.initAt(100);
    src.push(P::make(50, 1, 1, P::Need));    // underflow
    src.push(P::make(120, 2, 2, P::Arrival));
    src.push(P::make(5000, 3, 3, P::Social));
    src.push(P::make(2000000, 4, 4, P::Begin));

    EQ copyCtor(src);
    EQ copyAssign;
    copyAssign = src;
    require(copyCtor.validateStructure() && copyAssign.validateStructure(), "copy invalid");
    require(copyCtor.size() == 4 && copyAssign.size() == 4, "copy size mismatch");

    EQ movedCtor(std::move(src));
    require(src.empty() && src.size() == 0 && src.minTime() == std::numeric_limits<Society::Time>::max(),
            "moved-from EventQueue must be empty with max minTime");
    std::vector<P> emptyOut;
    src.collectSorted(emptyOut);
    require(emptyOut.empty() && src.validateStructure(), "moved-from collectSorted/validate failed");
    src.clear();
    require(src.empty() && src.validateStructure(), "moved-from clear failed");
    // Re-use moved-from queue
    src.push(P::make(77, 9, 9, P::Begin));
    require(src.size() == 1 && src.minTime() == 77 && src.popMin().seq == 9 && src.validateStructure(),
            "reusing moved-from queue failed");

    EQ movedAssign;
    movedAssign.push(P::make(1, 1, 1, P::Need));
    movedAssign = std::move(movedCtor);
    require(movedCtor.empty() && movedCtor.size() == 0 && movedCtor.validateStructure(),
            "move-assigned-from queue invalid");
    require(movedAssign.size() == 4 && movedAssign.validateStructure(), "move-assigned target invalid");

    std::vector<P> s1, s2, s3;
    copyCtor.collectSorted(s1);
    copyAssign.collectSorted(s2);
    movedAssign.collectSorted(s3);
    require(s1.size() == 4 && s1.size() == s2.size() && s1.size() == s3.size(), "copy/move sorted size mismatch");
    for(size_t i = 0; i < s1.size(); ++i)
      require(samePending(s1[i], s2[i]) && samePending(s1[i], s3[i]), "copy/move sorted element mismatch");
  }
  }

void testEventQueueDifferentialFuzz() {
  using EQ = Society::EventQueue;
  using CA = Society::EventQueueContractAccess;
  using P  = Society::Pending;

  struct RefItem {
    Society::SimTime time = 0;
    Society::Seq     seq  = 0;
    uint64_t         uid  = 0;
    uint32_t         npc  = 0;
    P::Kind          kind = P::RoutineChange;
    bool operator<(const RefItem& o) const noexcept {
      if(time != o.time)
        return time < o.time;
      return seq < o.seq;
      }
    };

  constexpr uint32_t Seeds[] = {20261228u, 73106u, 991991u};
  for(uint32_t seed : Seeds) {
    std::mt19937_64 rng(seed);
    EQ eq;
    eq.initAt(int32_t(rng() % 5000u));

    std::set<RefItem> ref;
    std::unordered_map<uint64_t, std::pair<uint32_t, RefItem>> byUid;
    std::vector<uint64_t> liveUids;
    Society::Seq nextSeq = 1;
    uint64_t     nextUid = 1;

    const auto randSimTime = [&](Society::SimTime cur) -> Society::SimTime {
      const uint64_t r = rng() % 100u;
      if(r < 10u)
        return cur; // same-timestamp tie / activeHeap stress
      if(r < 25u)
        return cur + int32_t(rng() % 64u); // L0
      if(r < 55u)
        return cur + int32_t((rng() % 2048u) + 1u); // L0 / near L1
      if(r < 80u)
        return cur + int32_t((rng() % (512u * 2048u)) + 2048u); // L1 across wraparound
      if(r < 90u)
        return cur + int32_t((rng() % 5000000u) + (512u * 2048u)); // overflow
      if(r < 95u)
        return cur - int32_t((rng() % 500u) + 1u); // underflow / negative SimTime
      if(r < 98u)
        return Society::NeverSimTime - int32_t(rng() % 3u); // INT32_MAX-2 .. INT32_MAX
      return std::numeric_limits<Society::SimTime>::min() + int32_t(rng() % 10u);
      };

    for(int step = 0; step < 12000; ++step) {
      const uint64_t op = rng() % 100u;
      if(op < 38u || liveUids.empty()) {
        const Society::SimTime t = randSimTime(CA::cursor(eq));
        const Society::Seq s     = nextSeq++;
        const uint32_t npc       = uint32_t(rng() % 2048u);
        const auto kind          = P::Kind(rng() % 8u);
        const uint64_t uid       = nextUid++;
        const uint32_t nodeIdx   = eq.push(P::make(t, s, npc, kind));
        RefItem item{t, s, uid, npc, kind};
        ref.insert(item);
        byUid.emplace(uid, std::make_pair(nodeIdx, item));
        liveUids.push_back(uid);
        } else if(op < 63u) {
        const size_t pos    = size_t(rng() % liveUids.size());
        const uint64_t uid  = liveUids[pos];
        auto& entry         = byUid.at(uid);
        const Society::SimTime t = randSimTime(CA::cursor(eq));
        const Society::Seq s     = nextSeq++;
        const uint32_t npc       = uint32_t(rng() % 2048u);
        const auto kind          = P::Kind(rng() % 8u);
        ref.erase(entry.second);
        entry.second = RefItem{t, s, uid, npc, kind};
        ref.insert(entry.second);
        eq.replace(entry.first, P::make(t, s, npc, kind));
        } else if(op < 78u) {
        const size_t pos    = size_t(rng() % liveUids.size());
        const uint64_t uid  = liveUids[pos];
        const uint32_t idx  = byUid.at(uid).first;
        ref.erase(byUid.at(uid).second);
        byUid.erase(uid);
        liveUids[pos] = liveUids.back();
        liveUids.pop_back();
        eq.erase(idx);
        } else if(op < 97u) {
        const size_t pops = std::min<size_t>(ref.size(), 1u + size_t(rng() % 4u));
        for(size_t k = 0; k < pops; ++k) {
          const RefItem expected = *ref.begin();
          ref.erase(ref.begin());
          const P got = eq.popMin();
          require(got.time == expected.time && got.seq == expected.seq &&
                  got.npc() == expected.npc && got.kind() == expected.kind,
                  "fuzz popMin mismatch at step " + std::to_string(step));
          byUid.erase(expected.uid);
          for(size_t j = 0; j < liveUids.size(); ++j) {
            if(liveUids[j] == expected.uid) {
              liveUids[j] = liveUids.back();
              liveUids.pop_back();
              break;
              }
            }
          }
        } else {
        // Exercise clear + initAt or copy/move swap periodically
        if((rng() % 2u) == 0u) {
          std::vector<P> sorted;
          eq.collectSorted(sorted);
          require(sorted.size() == ref.size(), "fuzz collectSorted size mismatch");
          size_t idx = 0;
          for(const auto& r : ref) {
            require(sorted[idx].time == r.time && sorted[idx].seq == r.seq &&
                    sorted[idx].npc() == r.npc && sorted[idx].kind() == r.kind,
                    "fuzz collectSorted element mismatch");
            ++idx;
            }
          EQ copy(eq);
          eq = std::move(copy);
          require(copy.empty() && copy.validateStructure(), "moved-from copy invalid in fuzz");
          } else {
          eq.clear();
          eq.initAt(int32_t(rng() % 10000u));
          ref.clear();
          byUid.clear();
          liveUids.clear();
          }
        }

      require(eq.validateStructure(), "fuzz validateStructure failed at step " + std::to_string(step));
      require(eq.size() == ref.size(), "fuzz size mismatch");
      require(eq.empty() == ref.empty(), "fuzz empty mismatch");
      const Society::Time expMin = ref.empty() ? std::numeric_limits<Society::Time>::max()
                                               : Society::Time(ref.begin()->time);
      require(eq.minTime() == expMin, "fuzz minTime mismatch at step " + std::to_string(step));
      }

    // Drain completely
    while(!ref.empty()) {
      const RefItem expected = *ref.begin();
      ref.erase(ref.begin());
      const P got = eq.popMin();
      require(got.time == expected.time && got.seq == expected.seq &&
              got.npc() == expected.npc && got.kind() == expected.kind,
              "fuzz final drain mismatch");
      require(eq.validateStructure(), "fuzz drain validateStructure failed");
      }
    require(eq.empty() && eq.minTime() == std::numeric_limits<Society::Time>::max(),
            "fuzz final queue not empty");
    }
  }

// --- Suite 2: Multi-day end-to-end deterministic parity & checkpoint tests --------------------------------

std::string buildRichWorldJson(size_t extraTownsfolk = 0) {
  std::string out;
  out.reserve(16384 + extraTownsfolk * 320);
  out += R"JSON({
  "format": "society-world",
  "version": 3,
  "world": "QUEUE_PARITY_TEST.ZEN",
  "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000002953",
  "engine_commit": "test",
  "start": {"day": 0, "minute": 480},
  "clock": {"game_seconds_per_real_second": 14.5},
  "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
  "waypoints": [
    {"id": 0, "name": "WP_SQUARE",      "pos": [0.0, 0.0, 0.0],     "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 1, "name": "WP_TAVERN",      "pos": [600.0, 0.0, 0.0],   "freepoint": false, "near_waypoint": null, "room": "TAVERN"},
    {"id": 2, "name": "WP_GATE",        "pos": [-600.0, 0.0, 0.0],  "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 3, "name": "WP_BARRACKS",    "pos": [-900.0, 0.0, 0.0],  "freepoint": false, "near_waypoint": null, "room": "BARRACKS"},
    {"id": 4, "name": "WP_FIELD",       "pos": [0.0, 0.0, 800.0],   "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 5, "name": "WP_SHRINE",      "pos": [0.0, 0.0, -700.0],  "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 6, "name": "WP_CAVE",        "pos": [5000.0, 0.0, 0.0],  "freepoint": false, "near_waypoint": null, "room": null},
    {"id": 7, "name": "FP_SMALLTALK_01","pos": [100.0, 0.0, 0.0],   "freepoint": true,  "near_waypoint": 0,    "room": null},
    {"id": 8, "name": "FP_CAMPFIRE_01", "pos": [550.0, 0.0, 50.0],  "freepoint": true,  "near_waypoint": 1,    "room": null}
  ],
  "rooms": [
    {"name": "BARRACKS", "owner_npc": null, "owner_guild": 2},
    {"name": "TAVERN",   "owner_npc": null, "owner_guild": null}
  ],
  "edges": [
    [0, 1, 600],  [0, 2, 600],  [0, 4, 800],  [0, 5, 700],
    [1, 0, 600],
    [2, 0, 600],  [2, 3, 300],
    [3, 2, 300],
    [4, 0, 800],
    [5, 0, 700]
  ],
  "objects": [
    {"id": 0, "vob": "BED_1",   "scheme": "BEDHIGH", "focus": "", "pos": [-900.0,0.0,0.0], "waypoint": 3, "owner_npc": null, "owner_guild": null, "room": "BARRACKS", "container": false},
    {"id": 1, "vob": "BED_2",   "scheme": "BEDHIGH", "focus": "", "pos": [600.0,0.0,0.0],  "waypoint": 1, "owner_npc": null, "owner_guild": null, "room": "TAVERN",   "container": false},
    {"id": 2, "vob": "BENCH_1", "scheme": "BENCH",   "focus": "", "pos": [0.0,0.0,0.0],    "waypoint": 0, "owner_npc": null, "owner_guild": null, "room": null,       "container": false},
    {"id": 3, "vob": "STOVE_1", "scheme": "STOVE",   "focus": "", "pos": [600.0,0.0,0.0],  "waypoint": 1, "owner_npc": null, "owner_guild": null, "room": "TAVERN",   "container": false}
  ],
  "npcs": [
    {"id": "VLK_400_CARDIF", "key": "VLK_400_CARDIF#0", "name": "Cardif", "guild": 3, "person": true, "start_waypoint": 1, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 480, "end": 1320, "state": "ZS_STAND_WP", "waypoint": 1, "waypoint_name": "WP_TAVERN"},
                 {"start": 1320,"end": 480,  "state": "ZS_GOTOBED",  "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
    {"id": "VLK_409_ZURIS",  "key": "VLK_409_ZURIS#0",  "name": "Zuris",  "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 480, "end": 1200, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"},
                 {"start": 1200,"end": 480,  "state": "ZS_GOTOBED",  "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
    {"id": "BAU_900_LOBART", "key": "BAU_900_LOBART#0", "name": "Lobart", "guild": 8, "person": true, "start_waypoint": 4, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 420, "end": 960,  "state": "ZS_PICK_FP",  "waypoint": 4, "waypoint_name": "WP_FIELD"},
                 {"start": 967, "end": 1380, "state": "ZS_STAND_WP", "waypoint": 0, "waypoint_name": "WP_SQUARE"},
                 {"start": 1380,"end": 420,  "state": "ZS_GOTOBED",  "waypoint": 1, "waypoint_name": "WP_TAVERN"}]},
    {"id": "MIL_301_PABLO",  "key": "MIL_301_PABLO#0",  "name": "Pablo",  "guild": 2, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0,   "end": 0,    "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
    {"id": "MIL_302_MIKA",   "key": "MIL_302_MIKA#0",   "name": "Mika",   "guild": 2, "person": true, "start_waypoint": 2, "start_aistate": null, "walk_cm_per_s": 115.0, "mm_schedule": null,
     "routine": [{"start": 0,   "end": 0,    "state": "ZS_STAND_GUARDING", "waypoint": 2, "waypoint_name": "WP_GATE"}]},
    {"id": "VLK_410_DIEGO",  "key": "VLK_410_DIEGO#0",  "name": "Diego",  "guild": 3, "person": true, "start_waypoint": 0, "start_aistate": null, "walk_cm_per_s": 125.0, "mm_schedule": null,
     "routine": [{"start": 480, "end": 1140, "state": "ZS_STAND_WP", "waypoint": 5, "waypoint_name": "WP_SHRINE"},
                 {"start": 1140,"end": 480,  "state": "ZS_GOTOBED",  "waypoint": 3, "waypoint_name": "WP_BARRACKS"}]},
    {"id": "ORC_001_SCOUT",  "key": "ORC_001_SCOUT#0",  "name": "Orc",    "guild": 60,"person": false,"start_waypoint": 6, "start_aistate": "ZS_MM_ALLSCHEDULER", "walk_cm_per_s": 100.0,
     "mm_schedule": [["ZS_MM_RTN_SLEEP", 22, 6], ["ZS_MM_RTN_EATGROUND", 6, 22]], "routine": []})JSON";

  for(size_t i = 0; i < extraTownsfolk; ++i) {
    const size_t wpA = i % 6;
    const size_t wpB = (i + 1) % 6;
    out += ",\n    {\"id\": \"VLK_EXTRA_" + std::to_string(i) + "\", \"key\": \"VLK_EXTRA_" + std::to_string(i) +
           "#0\", \"name\": \"Citizen" + std::to_string(i) +
           "\", \"guild\": 3, \"person\": true, \"start_waypoint\": " + std::to_string(wpA) +
           ", \"start_aistate\": null, \"walk_cm_per_s\": " + std::to_string(95 + int(i % 40)) +
           ", \"mm_schedule\": null, \"routine\": ["
           "{\"start\": 480, \"end\": 1200, \"state\": \"ZS_STAND_WP\", \"waypoint\": " + std::to_string(wpA) +
           ", \"waypoint_name\": \"WP_" + std::to_string(wpA) + "\"},"
           "{\"start\": 1200, \"end\": 480, \"state\": \"ZS_GOTOBED\", \"waypoint\": " + std::to_string(wpB) +
           ", \"waypoint_name\": \"WP_" + std::to_string(wpB) + "\"}]}";
    }
  out += "\n  ]\n}\n";
  return out;
  }

constexpr const char* NeedsDecisionsConfigJson = R"JSON({
  "format": "society-config",
  "version": 1,
  "needs": [
    {"id": "food",    "name": "food",    "empty_hours": 16, "low": 0.4,  "critical": 0.15, "start": 1.0, "awake_only": false},
    {"id": "sleep",   "name": "sleep",   "empty_hours": 20, "low": 0.35, "critical": 0.1,  "start": 1.0, "awake_only": true},
    {"id": "social",  "name": "social",  "empty_hours": 12, "low": 0.5,  "critical": 0.15, "start": 0.4, "awake_only": true},
    {"id": "work",    "name": "work",    "empty_hours": 14, "low": 0.3,  "critical": 0.1,  "start": 1.0, "awake_only": true},
    {"id": "leisure", "name": "leisure", "empty_hours": 24, "low": 0.3,  "critical": 0.1,  "start": 1.0, "awake_only": true}
  ],
  "states": [
    {"state": "ZS_GOTOBED",        "kind": "anchor", "asleep": false, "fill_hours": {}},
    {"state": "ZS_SLEEP",          "kind": "anchor", "asleep": true,  "fill_hours": {"sleep": 8}},
    {"state": "ZS_STAND_GUARDING", "kind": "anchor", "asleep": false, "fill_hours": {"work": 2}},
    {"state": "ZS_PICK_FP",        "kind": "anchor", "asleep": false, "fill_hours": {"work": 2}},
    {"state": "ZS_COOK_STOVE",     "kind": "anchor", "asleep": false, "fill_hours": {"work": 2, "food": 1}},
    {"state": "ZS_STAND_WP",       "kind": "free",   "asleep": false, "fill_hours": {}},
    {"state": "ZS_SMALLTALK",      "kind": "free",   "asleep": false, "fill_hours": {"social": 1}},
    {"state": "ZS_SIT_BENCH",      "kind": "free",   "asleep": false, "fill_hours": {"leisure": 3}},
    {"state": "ZS_SIT_CAMPFIRE",   "kind": "free",   "asleep": false, "fill_hours": {"social": 3, "leisure": 3}},
    {"state": "ZS_STAND_EATING",   "kind": "free",   "asleep": false, "fill_hours": {"food": 1}}
  ],
  "object_kinds": [
    {"kind": "bed",       "schemes": ["BEDHIGH"], "freepoints": [],              "state": "ZS_SLEEP",        "fill_hours": {"sleep": 8}, "capacity": 1, "minutes": 480},
    {"kind": "bench",     "schemes": ["BENCH"],   "freepoints": [],              "state": "ZS_SIT_BENCH",    "fill_hours": {"leisure": 3},"capacity": 1, "minutes": 60},
    {"kind": "stove",     "schemes": ["STOVE"],   "freepoints": [],              "state": "ZS_COOK_STOVE",   "fill_hours": {"work": 2, "food": 1}, "capacity": 2, "minutes": 60},
    {"kind": "smalltalk", "schemes": [],          "freepoints": ["FP_SMALLTALK"],"state": "ZS_SMALLTALK",    "fill_hours": {"social": 1},"capacity": 2, "minutes": 30},
    {"kind": "campfire",  "schemes": [],          "freepoints": ["FP_CAMPFIRE"], "state": "ZS_SIT_CAMPFIRE", "fill_hours": {"social": 3, "leisure": 3}, "capacity": 4, "minutes": 60}
  ],
  "decisions": {
    "menu": 32,
    "travel_limit_min": 60,
    "min_dwell_min": 10,
    "recheck_min": 30,
    "posts_release_for_needs": true,
    "post_states": ["ZS_STAND_GUARDING"],
    "no_needs_guilds": [59],
    "protected": null,
    "guild_names": {"GIL_PAL": 1, "GIL_MIL": 2, "GIL_VLK": 3, "GIL_BAU": 8},
    "teacher": {
      "n": 4, "m": 2,
      "weights": {"food": 1, "sleep": 1, "social": 1, "work": 1, "leisure": 1},
      "horizon_min": 60, "travel_cost_per_min": 0.005, "inertia": 0.05, "temperature": 0.0, "top": 1
    }
  },
  "traits": {
    "cards": null,
    "scales": ["talk"],
    "middle": 3,
    "noise": 0.05,
    "decay": [{"scale": "talk", "need": "social", "per_point": 0.15}]
  }
})JSON";

std::string makeSocialConfigJson() {
  std::string s = NeedsDecisionsConfigJson;
  const size_t pos = s.rfind('}');
  s.insert(pos, R"JSON(,
  "social": {
    "enabled": true,
    "off_duty_state": "ZS_STAND_WP",
    "talk_state": "ZS_SMALLTALK",
    "meal_state": "ZS_STAND_EATING",
    "merchant_ids": ["ZURIS"],
    "innkeeper_ids": ["CARDIF"],
    "food_states": ["PICK_FP"],
    "guild_roles": [
      {"guilds": [1, 2, 4, 5, 14], "role": "salaried", "duty": "guard"},
      {"guilds": [8], "role": "producer", "duty": "laborer"}
    ],
    "equal_simulation": true,
    "paired_social_only": true,
    "strict_economy": true,
    "private_hiring": true,
    "households": true,
    "supply_orders": true,
    "food_reserve": true,
    "food_lifetime_hours": 48,
    "start_gold": 30,
    "start_food": 2,
    "base_meal_price": 6,
    "base_food_price": 8,
    "base_goods_price": 16,
    "default_shift_pay": 25,
    "shift_hours": 8,
    "chat_range_min": 15,
    "gossip_range_min": 30,
    "task_range_min": 60,
    "pair_cooldown_min": 60,
    "steal_cooldown_hours": 12,
    "gossip_ttl_days": 3,
    "major_ttl_days": 14,
    "merchant_refuse_aff": -50,
    "merchant_target_food": 20
  })JSON");
  return s;
  }

// Binary checkpoint editing helpers for legacy tombstone injection & corrupt tombstone validation.
struct CheckpointQueueLayout final {
  size_t v2Start          = 0;
  size_t bodySeqOffset    = 0;
  size_t needSeqOffset    = 0;
  size_t actSeqOffset     = 0;
  size_t recheckSeqOffset = 0;
  size_t queueOffset      = 0;
  size_t queueBytes       = 0;
  size_t totalSlots       = 0;
  size_t needingSlots     = 0;
  size_t choosingSlots    = 0;
  };

template<class T>
T readLe(std::string_view bytes, size_t offset) {
  uint64_t val = 0;
  for(size_t i = 0; i < sizeof(T); ++i)
    val |= uint64_t(uint8_t(bytes[offset + i])) << (8u * i);
  return std::bit_cast<T>(std::make_unsigned_t<T>(val));
  }

template<class T>
void writeLe(std::string& bytes, size_t offset, T value) {
  const auto num = std::make_unsigned_t<T>(value);
  for(size_t i = 0; i < sizeof(T); ++i)
    bytes[offset + i] = char(uint8_t(num >> (8u * i)));
  }

CheckpointQueueLayout locateCheckpointQueue(std::string_view ckpt, const Society::World& w, bool decisions) {
  CheckpointQueueLayout loc;
  size_t pos = 8 + 4 + 8 + 8 + 1 + 8; // magic + ver + worldHash + cfgHash + decisions + seed
  const uint32_t guests = readLe<uint32_t>(ckpt, pos);
  pos += 4 + size_t(guests) * 60u;
  const uint32_t freeGuests = readLe<uint32_t>(ckpt, pos);
  pos += 4 + size_t(freeGuests) * 4u;
  const uint32_t travelGoals = readLe<uint32_t>(ckpt, pos);
  pos += 4 + size_t(travelGoals) * 8u;

  loc.v2Start = pos;
  const uint64_t seq       = readLe<uint64_t>(ckpt, pos + 8u);
  const uint64_t processed = readLe<uint64_t>(ckpt, pos + 20u);
  pos += 8 + 8 + 4 + 8 + 8 + 8 + 32; // now, seq, queueSeq, processed, emitted, decisions, rng[4]

  const size_t total    = w.npcs.size() + size_t(guests);
  const size_t nNeeds   = Society::needCount(w);
  const size_t needing  = nNeeds != 0 ? total : 0;
  const size_t choosing = decisions ? total : 0;
  loc.totalSlots    = total;
  loc.needingSlots  = needing;
  loc.choosingSlots = choosing;

  pos += total * 16u; // place, dest, depart, arrive
  loc.bodySeqOffset = pos;
  pos += total * 4u;  // bodySeq
  pos += total * 15u; // entry(2)+stateEntry(2)+stateEnd(4)+state(2)+stateStart(4)+flags(1)
  pos += total * nNeeds * 8u; // needLevel
  pos += total * Society::needZoneStride(nNeeds); // needZones
  pos += needing * 6u; // needState(2)+needSince(4)
  loc.needSeqOffset = pos;
  pos += needing * 4u; // needSeq
  pos += needing * 4u; // needAt
  pos += choosing * 3u; // mode, want, deferred
  pos += choosing * 24u; // actType(1)+actKind(2)+actPoint(4)+actObject(4)+actBegin(4)+actMin(4)+actEnd(4)+actFinish(1)
  loc.actSeqOffset = pos;
  pos += choosing * 4u; // actSeq
  loc.recheckSeqOffset = pos;
  pos += choosing * 4u; // recheckSeq
  if(decisions)
    pos += w.objects.size() * 2u + w.points.size() * 2u;
  pos += choosing * 11u; // routineTarget(4)+routineKind(2)+routineWait(1)+forecastFor(4)
  loc.queueOffset = pos;
  loc.queueBytes  = size_t(seq - processed) * 13u;
  return loc;
  }

std::string rebuildCheckpointWithQueue(const std::string& orig, const CheckpointQueueLayout& loc,
                                       const std::vector<Society::Pending>& entries,
                                       uint64_t newSeq, Society::Seq newQueueSeq,
                                       const std::vector<std::pair<size_t, Society::Seq>>& seqOverrides = {}) {
  std::string out;
  out.reserve(orig.size() - loc.queueBytes + entries.size() * 13u);
  out.append(orig.data(), loc.queueOffset);
  for(const auto& p : entries) {
    const size_t off = out.size();
    out.resize(off + 13u);
    writeLe<Society::SimTime>(out, off + 0u, p.time);
    writeLe<Society::Seq>(out, off + 4u, p.seq);
    writeLe<uint32_t>(out, off + 8u, p.npc());
    out[off + 12u] = char(uint8_t(p.kind()));
    }
  out.append(orig.data() + loc.queueOffset + loc.queueBytes, orig.size() - (loc.queueOffset + loc.queueBytes) - 8u);
  writeLe<uint64_t>(out, loc.v2Start + 8u, newSeq);
  writeLe<Society::Seq>(out, loc.v2Start + 16u, newQueueSeq);
  for(const auto& [offset, val] : seqOverrides)
    writeLe<Society::Seq>(out, offset, val);
  const uint64_t csum = Society::detail::fnv1a64(out);
  const size_t cOff   = out.size();
  out.resize(cOff + 8u);
  writeLe<uint64_t>(out, cOff, csum);
  return out;
  }

void testMultiDayEndToEndParity() {
  const std::string richWorldJson = buildRichWorldJson(16);

  // Part A: Run multi-day parity across routine, needs, teacher, random, social, travel, syncActor, manual s.now jump,
  // save/restore, serialize/deserialize, legacy tombstone checkpoint load, and corrupt tombstone rejection.
  struct ModeSpec {
    const char* name;
    std::string configJson;
    bool        decisions;
    bool        teacher;
    bool        social;
    };

  const std::array<ModeSpec, 5> modes = {{
    {"routine",          "",                      false, false, false},
    {"needs",            NeedsDecisionsConfigJson, false, false, false},
    {"decisions_teacher",NeedsDecisionsConfigJson, true,  true,  false},
    {"decisions_random", NeedsDecisionsConfigJson, true,  false, false},
    {"social",           makeSocialConfigJson(),   true,  true,  true },
    }};

  for(const auto& m : modes) {
    const auto w = Society::parseWorld(richWorldJson, m.configJson);
    Society::SimConfig cfg;
    cfg.seed      = 123456789ull;
    cfg.decisions = m.decisions;

    auto simMain = Society::makeSim(w, cfg);
    Society::reserveQueue(simMain);

    const std::string journalHdr = Society::Journal::header(w, cfg.seed, m.decisions ? (m.teacher ? "teacher" : "random") : "");

    const auto recordBatch = [&](std::vector<uint8_t>& dst, const Society::DecisionBatch& b) {
      dst.push_back(uint8_t(b.size() & 0xFFu));
      for(size_t r = 0; r < b.size(); ++r) {
        dst.push_back(uint8_t(b.npc[r] & 0xFFu));
        dst.push_back(b.cause[r]);
        dst.push_back(b.count[r]);
        for(size_t k = 0; k < b.count[r]; ++k) {
          const auto& o = b.menu[r * b.stride + k];
          dst.push_back(uint8_t(o.type));
          dst.push_back(b.mask[r * b.stride + k]);
          }
        }
      };

    const auto stepWithPolicy = [&](Society::Sim& sim, Society::Time horizon,
                                    std::string* outJournal, std::vector<uint8_t>* outBatches) {
      Society::DecisionBatch batch;
      std::vector<Society::Choice> choices;
      while(Society::advanceToMenu(sim, batch, horizon) > 0) {
        if(outBatches != nullptr)
          recordBatch(*outBatches, batch);
        if(m.teacher)
          Society::teacher(sim, batch, choices);
        else
          Society::randomPolicy(sim, batch, choices);
        Society::act(sim, choices);
        }
      if(outJournal != nullptr)
        Society::Journal::append(*outJournal, Society::drainEvents(sim));
      else
        Society::drainEvents(sim);
      };

    // Day 0..mid-day before save/serialize
    const Society::Time t0 = w.startTime();
    std::string discardJournal = journalHdr;
    stepWithPolicy(simMain, t0 + 18000, &discardJournal, nullptr);
    Society::EventQueueContractAccess::auditZeroTombstones(simMain.s, m.name);

    // Mid-day checkpoint & snapshot before travel/sync mutations (events already drained)
    const auto snapMid = Society::save(simMain);
    const std::string ckptMid = Society::serialize(simMain);

    // Verify serialize(deserialize(bytes)) == bytes deterministically
    auto simCkptCopy = Society::makeSim(w, cfg);
    Society::deserialize(simCkptCopy, ckptMid);
    const std::string ckptRe = Society::serialize(simCkptCopy);
    require(ckptRe == ckptMid, std::string(m.name) + ": serialize(deserialize(bytes)) != bytes");

    // Verify legacy tombstone checkpoint loads, strips tombstones, and replays bit-identically
    if(!m.social) {
      const auto loc = locateCheckpointQueue(ckptMid, w, m.decisions);
      std::vector<Society::Pending> wireQ;
      wireQ.reserve(loc.queueBytes / 13u + 5u);
      for(size_t off = 0; off < loc.queueBytes; off += 13u) {
        const Society::SimTime tm = readLe<Society::SimTime>(ckptMid, loc.queueOffset + off + 0u);
        const Society::Seq     sq = readLe<Society::Seq>(ckptMid, loc.queueOffset + off + 4u);
        const uint32_t         np = readLe<uint32_t>(ckptMid, loc.queueOffset + off + 8u);
        const auto             kd = Society::Pending::Kind(uint8_t(ckptMid[loc.queueOffset + off + 12u]));
        wireQ.push_back(Society::Pending::make(tm, sq, np, kd));
        }
      const Society::Seq baseSeq = readLe<Society::Seq>(ckptMid, loc.v2Start + 16u);
      const uint64_t     oldSeq  = readLe<uint64_t>(ckptMid, loc.v2Start + 8u);
      const Society::SimTime tNow = Society::SimTime(readLe<Society::Time>(ckptMid, loc.v2Start));
      wireQ.push_back(Society::Pending::make(tNow + 12, baseSeq + 0u, 0u, Society::Pending::Arrival));
      wireQ.push_back(Society::Pending::make(tNow + 45, baseSeq + 1u, 1u, Society::Pending::Settle));
      if(Society::needCount(w) > 0)
        wireQ.push_back(Society::Pending::make(tNow + 90, baseSeq + 2u, 2u, Society::Pending::Need));
      if(m.decisions) {
        wireQ.push_back(Society::Pending::make(tNow + 150, baseSeq + 3u, 0u, Society::Pending::Activity));
        wireQ.push_back(Society::Pending::make(tNow + 300, baseSeq + 4u, 1u, Society::Pending::Recheck));
        }
      const uint32_t addedTombstones = uint32_t(wireQ.size() - (loc.queueBytes / 13u));
      std::make_heap(wireQ.begin(), wireQ.end(), BaselineBinaryHeapQueue::later);
      const std::string legacyCkpt = rebuildCheckpointWithQueue(ckptMid, loc, wireQ, oldSeq + addedTombstones, baseSeq + addedTombstones);

      auto simLegacy = Society::makeSim(w, cfg);
      Society::deserialize(simLegacy, legacyCkpt);
      Society::EventQueueContractAccess::auditZeroTombstones(simLegacy.s, "legacy tombstone deserialize");
      require(simLegacy.s.queue.size() == simMain.s.queue.size(),
              std::string(m.name) + ": legacy tombstone checkpoint did not strip tombstones");

      // Step both simCkptCopy and simLegacy over 2 days and compare journal + batches + state + normalized counters
      std::string jClean = journalHdr, jLegacy = journalHdr;
      std::vector<uint8_t> bClean, bLegacy;
      stepWithPolicy(simCkptCopy, t0 + 2 * Society::DaySeconds, &jClean, &bClean);
      stepWithPolicy(simLegacy,   t0 + 2 * Society::DaySeconds, &jLegacy, &bLegacy);
      require(jClean == jLegacy, std::string(m.name) + ": legacy tombstone replay journal diverged from clean");
      require(bClean == bLegacy, std::string(m.name) + ": legacy tombstone replay decision batches diverged");
      require(simLegacy.s.now == simCkptCopy.s.now &&
              simLegacy.s.queue.size() == simCkptCopy.s.queue.size() &&
              simLegacy.s.seq == simCkptCopy.s.seq + addedTombstones &&
              simLegacy.s.queueSeq == simCkptCopy.s.queueSeq + addedTombstones &&
              simLegacy.s.processed == simCkptCopy.s.processed + addedTombstones,
              std::string(m.name) + ": legacy tombstone counters diverged");
      const std::string ckptLegacyOut = Society::serialize(simLegacy);
      auto simLegacyRt = Society::makeSim(w, cfg);
      Society::deserialize(simLegacyRt, ckptLegacyOut);
      require(Society::serialize(simLegacyRt) == ckptLegacyOut,
              std::string(m.name) + ": legacy tombstone post-run checkpoint round-trip mismatch");

      // Corrupt tombstone rejection checks (must throw std::invalid_argument and leave sim untouched)
      const auto expectReject = [&](const std::string& badBytes, const char* reason) {
        auto guard = Society::makeSim(w, cfg);
        Society::drainEvents(guard);
        const std::string before = Society::serialize(guard);
        bool threw = false;
        try {
          Society::deserialize(guard, badBytes);
          } catch(const std::invalid_argument&) {
          threw = true;
          }
        require(threw, std::string(m.name) + ": failed to reject corrupt checkpoint: " + reason);
        require(Society::serialize(guard) == before, "failed deserialize mutated sim");
        };

      // 1) Tombstone with time < s.now
      {
        auto badQ = wireQ;
        badQ.push_back(Society::Pending::make(tNow - 1, baseSeq + addedTombstones, 0u, Society::Pending::Arrival));
        std::make_heap(badQ.begin(), badQ.end(), BaselineBinaryHeapQueue::later);
        expectReject(rebuildCheckpointWithQueue(ckptMid, loc, badQ, oldSeq + addedTombstones + 1u, baseSeq + addedTombstones + 1u),
                     "time < s.now");
      }
      // 2) Tombstone with seq >= queueSeq
      {
        auto badQ = wireQ;
        badQ.push_back(Society::Pending::make(tNow + 10, baseSeq + addedTombstones + 5u, 0u, Society::Pending::Arrival));
        std::make_heap(badQ.begin(), badQ.end(), BaselineBinaryHeapQueue::later);
        expectReject(rebuildCheckpointWithQueue(ckptMid, loc, badQ, oldSeq + addedTombstones + 1u, baseSeq + addedTombstones + 1u),
                     "seq >= queueSeq");
      }
      // 3) Tombstone with duplicate seq
      {
        auto badQ = wireQ;
        badQ.push_back(Society::Pending::make(tNow + 10, baseSeq, 0u, Society::Pending::Arrival));
        std::make_heap(badQ.begin(), badQ.end(), BaselineBinaryHeapQueue::later);
        expectReject(rebuildCheckpointWithQueue(ckptMid, loc, badQ, oldSeq + addedTombstones + 1u, baseSeq + addedTombstones + 1u),
                     "duplicate seq");
      }
      // 4) Tombstone with npc >= total
      {
        auto badQ = wireQ;
        badQ.push_back(Society::Pending::make(tNow + 10, baseSeq + addedTombstones, uint32_t(loc.totalSlots), Society::Pending::Arrival));
        std::make_heap(badQ.begin(), badQ.end(), BaselineBinaryHeapQueue::later);
        expectReject(rebuildCheckpointWithQueue(ckptMid, loc, badQ, oldSeq + addedTombstones + 1u, baseSeq + addedTombstones + 1u),
                     "npc >= total");
      }
      // 5) Need event in non-needs mode or Activity event in non-decisions mode
      if(!m.decisions) {
        auto badQ = wireQ;
        badQ.push_back(Society::Pending::make(tNow + 10, baseSeq + addedTombstones, 0u, Society::Pending::Activity));
        std::make_heap(badQ.begin(), badQ.end(), BaselineBinaryHeapQueue::later);
        expectReject(rebuildCheckpointWithQueue(ckptMid, loc, badQ, oldSeq + addedTombstones + 1u, baseSeq + addedTombstones + 1u),
                     "activity event in non-decisions mode");
        }
      // 6) Non-heap wire queue (broken heap order)
      if(wireQ.size() >= 2) {
        auto badQ = wireQ;
        std::sort(badQ.begin(), badQ.end(), [](const Society::Pending& a, const Society::Pending& b) {
          return a.time != b.time ? a.time > b.time : a.seq > b.seq;
          });
        expectReject(rebuildCheckpointWithQueue(ckptMid, loc, badQ, oldSeq + addedTombstones, baseSeq + addedTombstones),
                     "non-heap wire queue");
      }
      // 7) Missing live body event (set bodySeq[0] to unmatched non-zero value)
      {
        expectReject(rebuildCheckpointWithQueue(ckptMid, loc, wireQ, oldSeq + addedTombstones, baseSeq + addedTombstones,
                                                {{loc.bodySeqOffset, baseSeq + addedTombstones + 10u}}),
                     "missing live body event");
      }
      }

    // Exercise manual s.now jump (< nextEventTime) + syncActor + exportTraveler/importTraveler/returnHome + rebase
    std::string tailMain = journalHdr;
    std::vector<uint8_t> batchesMain;
    if(simMain.s.queue.minTime() > simMain.s.now + 5)
      simMain.s.now += 2;
    Society::syncActor(simMain, 5, Society::ActorSync{4, false});
    Society::syncActor(simMain, 6, Society::ActorSync{6, true}); // dead
    const auto trav = Society::exportTraveler(simMain, 8, 50008u);
    const uint32_t gSlot = Society::importTraveler(simMain, trav, 2, 0);
    stepWithPolicy(simMain, t0 + Society::DaySeconds + 10000, &tailMain, &batchesMain);
    const auto travBack = Society::exportTraveler(simMain, gSlot, 50008u);
    Society::returnHome(simMain, 8, travBack, 2);

    // Trigger rebase near 0xF0000000u and continue through Day 3 (routine/Begin pushes guarantee rebase fires)
    simMain.s.queueSeq = 0xFFFFFFF8u;
    stepWithPolicy(simMain, t0 + 3 * Society::DaySeconds, &tailMain, &batchesMain);
    require(simMain.s.queueSeq < 0xF0000000u, std::string(m.name) + ": rebaseQueue did not fire");
    Society::EventQueueContractAccess::auditZeroTombstones(simMain.s, m.name);

    // Compare restore(snapMid) + identical operations against simMain tail!
    auto simRestored = Society::makeSim(w, cfg);
    Society::restore(simRestored, snapMid);
    std::string tailRestored = journalHdr;
    std::vector<uint8_t> batchesRestored;
    if(simRestored.s.queue.minTime() > simRestored.s.now + 5)
      simRestored.s.now += 2;
    Society::syncActor(simRestored, 5, Society::ActorSync{4, false});
    Society::syncActor(simRestored, 6, Society::ActorSync{6, true});
    const auto trav2 = Society::exportTraveler(simRestored, 8, 50008u);
    const uint32_t gSlot2 = Society::importTraveler(simRestored, trav2, 2, 0);
    stepWithPolicy(simRestored, t0 + Society::DaySeconds + 10000, &tailRestored, &batchesRestored);
    const auto travBack2 = Society::exportTraveler(simRestored, gSlot2, 50008u);
    Society::returnHome(simRestored, 8, travBack2, 2);
    simRestored.s.queueSeq = 0xFFFFFFF8u;
    stepWithPolicy(simRestored, t0 + 3 * Society::DaySeconds, &tailRestored, &batchesRestored);

    require(tailRestored == tailMain, std::string(m.name) + ": restore(snapMid) tail journal diverged");
    require(batchesRestored == batchesMain, std::string(m.name) + ": restore(snapMid) decision batches diverged");
    require(simRestored.s.now == simMain.s.now && simRestored.s.seq == simMain.s.seq &&
            simRestored.s.processed == simMain.s.processed && simRestored.s.queueSeq == simMain.s.queueSeq,
            std::string(m.name) + ": restore(snapMid) diverged from continuous run");
    require(Society::serialize(simRestored) == Society::serialize(simMain),
            std::string(m.name) + ": final checkpoint after restore diverged");
    }

  // Part B: Direct Society-shaped multi-day parity stress (EventQueue + handles vs BaselineBinaryHeapQueue + tombstones)
  // including manual s.now jumps, RoutineChange, Begin, Arrival/Settle, Need, Activity, Recheck, Social, and rebase!
  {
    constexpr uint32_t Npcs = 2000;
    IntrusiveQueueWrapper wheel;
    BaselineBinaryHeapQueue base;
    wheel.reset(Npcs, Npcs * 6u);
    base.reset(Npcs, Npcs * 6u);

    std::mt19937 rng(29532026u);
    // Initial morning schedule
    for(uint32_t i = 0; i < Npcs; ++i) {
      const auto t0 = Society::SimTime(28800 + (i % 8u) * 300);
      wheel.pushMulti(t0, i, Society::Pending::RoutineChange);
      base.pushMulti(t0, i, Society::Pending::RoutineChange);
      wheel.pushMulti(t0 + 20, i, Society::Pending::Begin);
      base.pushMulti(t0 + 20, i, Society::Pending::Begin);
      const Society::SimTime need0T = t0 + 1800 + int32_t(rng() % 3600u);
      wheel.pushNeed(need0T, i);
      base.pushNeed(need0T, i);
      }

    Society::SimTime simNow = 28800;
    const Society::SimTime endSim = 28800 + 3 * int32_t(Society::DaySeconds);
    bool rebased = false;

    while(wheel.minTime() <= endSim) {
      require(wheel.minTime() == base.minTime(), "Society-shaped oracle minTime mismatch");
      const Society::Pending pw = wheel.popMin();
      const Society::Pending pb = base.popMin();
      require(samePending(pw, pb), "Society-shaped oracle popMin mismatch");
      require(wheel.seq == base.seq && wheel.queueSeq == base.queueSeq, "Society-shaped seq/queueSeq mismatch");
      simNow = pw.time;
      const uint32_t npc = pw.npc();

      // Occasional manual s.now jump without stepping queue (decoupled cursor test)
      if((rng() % 1000u) == 0u)
        simNow += 120;

      // Occasional rebase trigger near 0xF0000000u
      if(!rebased && simNow > 28800 + int32_t(Society::DaySeconds)) {
        rebased = true;
        wheel.queueSeq = 0xFFFFFFFCu;
        base.queueSeq  = 0xFFFFFFFCu;
        }

      switch(pw.kind()) {
        case Society::Pending::RoutineChange: {
          wheel.pushMulti(simNow + 43200, npc, Society::Pending::RoutineChange);
          base.pushMulti(simNow + 43200, npc, Society::Pending::RoutineChange);
          break;
          }
        case Society::Pending::Begin: {
          wheel.pushMulti(simNow + 14400, npc, Society::Pending::Begin);
          base.pushMulti(simNow + 14400, npc, Society::Pending::Begin);
          const int32_t arrT = simNow + int32_t(60 + rng() % 900u);
          wheel.pushBody(arrT, npc, Society::Pending::Arrival);
          base.pushBody(arrT, npc, Society::Pending::Arrival);
          const int32_t needT = simNow + int32_t(300 + rng() % 4000u);
          wheel.pushNeed(needT, npc);
          base.pushNeed(needT, npc);
          if((rng() % 4u) == 0u) {
            // Multiple simultaneous Social events on same npc
            wheel.pushMulti(simNow + 600, npc, Society::Pending::Social);
            base.pushMulti(simNow + 600, npc, Society::Pending::Social);
            wheel.pushMulti(simNow + 3600, npc, Society::Pending::Social);
            base.pushMulti(simNow + 3600, npc, Society::Pending::Social);
            }
          break;
          }
        case Society::Pending::Arrival: {
          wheel.pushBody(simNow + 15, npc, Society::Pending::Settle);
          base.pushBody(simNow + 15, npc, Society::Pending::Settle);
          const int32_t actT = simNow + int32_t(600 + rng() % 1800u);
          wheel.pushActivity(actT, npc);
          base.pushActivity(actT, npc);
          wheel.pushRecheck(simNow + 1800, npc);
          base.pushRecheck(simNow + 1800, npc);
          break;
          }
        case Society::Pending::Settle: {
          if((rng() % 3u) == 0u) {
            // syncActor-style cancellation of Body, Need, Activity, Recheck
            wheel.cancelBody(npc);    base.cancelBody(npc);
            wheel.cancelNeed(npc);    base.cancelNeed(npc);
            wheel.cancelActivity(npc);base.cancelActivity(npc);
            wheel.cancelRecheck(npc); base.cancelRecheck(npc);
            }
          break;
          }
        case Society::Pending::Need: {
          const int32_t nextNeed = simNow + int32_t(900 + rng() % 5400u);
          wheel.pushNeed(nextNeed, npc);
          base.pushNeed(nextNeed, npc);
          break;
          }
        case Society::Pending::Activity: {
          wheel.cancelRecheck(npc);
          base.cancelRecheck(npc);
          break;
          }
        case Society::Pending::Recheck:
        case Society::Pending::Social:
          break;
        }
      }
    // Drain remainder to verify exact processed parity
    while(!wheel.empty() || !base.empty()) {
      require(!wheel.empty() && !base.empty(), "drain emptiness mismatch");
      const Society::Pending pw = wheel.popMin();
      const Society::Pending pb = base.popMin();
      require(samePending(pw, pb), "drain pending mismatch");
      }
    require(wheel.seq == base.seq && wheel.processed == base.processed && wheel.queueSeq == base.queueSeq,
            "final drained counters mismatch vs baseline oracle");
    require(wheel.queue.validateStructure(), "final oracle wheel structure invalid");
  }
  }

// --- Suite 3: Zero-tombstone & zero steady-state allocation verification -----------------------------------

void testZeroTombstonesAndZeroSteadyAlloc() {
  // 1. Direct EventQueue zero-alloc steady-state verification after reserve + warmup
  {
    Society::EventQueue eq;
    constexpr size_t Cap = 2048;
    eq.initAt(0);
    eq.reserve(Cap);

    // Warmup cycle across L0, L1, activeHeap, overflow, underflow
    std::vector<uint32_t> handles;
    handles.reserve(1024);
    for(uint32_t i = 0; i < 1024; ++i)
      handles.push_back(eq.push(Society::Pending::make(Society::SimTime(100 + (i % 64u) * 64u), i, i, Society::Pending::Need)));
    for(uint32_t i = 0; i < 512; ++i)
      eq.replace(handles[i], Society::Pending::make(Society::SimTime(3000 + i * 256), 2000u + i, i, Society::Pending::Activity));
    for(uint32_t i = 512; i < 768; ++i)
      eq.erase(handles[i]);
    while(!eq.empty())
      eq.popMin();
    eq.clear();
    eq.initAt(0);
    handles.clear();

    uint64_t allocCount = 0, allocBytes = 0;
    {
      ScopedAllocCounter counter(allocCount, allocBytes);
      for(uint32_t i = 0; i < 512; ++i)
        handles.push_back(eq.push(Society::Pending::make(Society::SimTime((i % 16u) * 100), i, i, Society::Pending::Need)));
      for(uint32_t step = 0; step < 50000; ++step) {
        const uint32_t slot = step % 512u;
        const Society::SimTime t = Society::SimTime((step % 32u) == 0u ? (1000000 + int32_t(step))
                                                                        : (int32_t(step) + int32_t(slot % 600u)));
        eq.replace(handles[slot], Society::Pending::make(t, 1000u + step, slot, Society::Pending::Need));
        (void)eq.minTime();
        if((step % 128u) == 0u && !eq.empty()) {
          const auto p = eq.popMin();
          handles[p.npc()] = eq.push(Society::Pending::make(p.time + 2048, 90000u + step, p.npc(), Society::Pending::Need));
          }
        }
      while(!eq.empty())
        eq.popMin();
      eq.clear();
    }
    if(kCanCountAllocs)
      require(allocCount == 0, "EventQueue performed steady-state heap allocations: " + std::to_string(allocCount));
    require(eq.validateStructure(), "EventQueue invalid after zero-alloc test");
  }

  // 2. Warmed Society::Sim steady-state zero-alloc (routine + needs) + multi-day zero-tombstone audit (decisions + social)
  {
    const std::string richWorldJson = buildRichWorldJson(16);
    const auto wNeeds = Society::parseWorld(richWorldJson, NeedsDecisionsConfigJson);
    Society::SimConfig cfgNeeds;
    cfgNeeds.seed      = 42u;
    cfgNeeds.decisions = false;
    auto simNeeds = Society::makeSim(wNeeds, cfgNeeds);
    Society::reserveQueue(simNeeds);

    const Society::Time t0 = wNeeds.startTime();
    // Warmup past first full 24h + morning return commute (fills Paths cache, EventQueue, and event capacity)
    for(Society::Time t = t0 + 3600; t <= t0 + Society::DaySeconds + 7200; t += 3600) {
      Society::advanceToMenuInPlace(simNeeds, t);
      Society::drainEvents(simNeeds);
      }

    // Steady-state multi-day execution under ScopedAllocCounter
    uint64_t allocCount = 0, allocBytes = 0;
    {
      ScopedAllocCounter counter(allocCount, allocBytes);
      for(Society::Time t = t0 + Society::DaySeconds + 10800; t <= t0 + 4 * Society::DaySeconds; t += 3600) {
        Society::advanceToMenuInPlace(simNeeds, t);
        Society::drainEvents(simNeeds);
        }
    }
    if(kCanCountAllocs)
      require(allocCount == 0, "Warmed Society::Sim (routine+needs) allocated in steady state: " +
                                   std::to_string(allocCount) + " allocs (" + std::to_string(allocBytes) + " B)");
    Society::EventQueueContractAccess::auditZeroTombstones(simNeeds.s, "steady-state routine+needs");

    // Multi-day decisions + social zero-tombstone & stable queue capacity verification
    const auto wSocial = Society::parseWorld(richWorldJson, makeSocialConfigJson());
    Society::SimConfig cfgSocial;
    cfgSocial.seed      = 77u;
    cfgSocial.decisions = true;
    auto simSocial = Society::makeSim(wSocial, cfgSocial);
    Society::reserveQueue(simSocial);

    const auto runStep = [&](Society::Time horizon) {
      Society::DecisionBatch batch;
      std::vector<Society::Choice> choices;
      while(Society::advanceToMenu(simSocial, batch, horizon) > 0) {
        Society::teacher(simSocial, batch, choices);
        Society::act(simSocial, choices);
        Society::EventQueueContractAccess::auditZeroTombstones(simSocial.s, "decisions+social step");
        }
      Society::drainEvents(simSocial);
      Society::EventQueueContractAccess::auditZeroTombstones(simSocial.s, "decisions+social horizon");
      };

    runStep(wSocial.startTime() + Society::DaySeconds);
    const size_t warmedQueueBytes = simSocial.s.queue.memoryBytes();
    const size_t maxExpectedNodes = wSocial.npcs.size() * 8u;
    for(int day = 2; day <= 4; ++day) {
      runStep(wSocial.startTime() + Society::Time(day) * Society::DaySeconds);
      require(simSocial.s.queue.size() <= maxExpectedNodes,
              "Social queue bloated beyond zero-tombstone bound");
      }
    require(simSocial.s.queue.memoryBytes() == warmedQueueBytes,
            "Social queue grew capacity in steady state after warmup");
  }
  }

// --- Suite 4: Paired Release A/B/B/A Microbenchmark (50,000 and 250,000 residents) --------------------------

struct WorkloadEvent final {
  Society::SimTime       time = 0;
  uint32_t               npc  = 0;
  Society::Pending::Kind kind = Society::Pending::RoutineChange;
  uint8_t                op   = 0; // 0 = pushMulti, 1 = pushBody, 2 = pushNeed, 3 = pushActivity, 4 = cancelBody, 5 = cancelNeed
  };

void benchmarkResidents(uint32_t residents) {
  using Clock = std::chrono::steady_clock;
  const auto msSince = [](Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
    };

  // Pre-build a deterministic multi-day schedule stream representing Society tick transitions:
  // morning routine batch, travel arrival + settle, need re-scheduling, activity + recheck cancels.
  constexpr uint32_t OpsPerResident = 12;
  std::vector<WorkloadEvent> ops;
  ops.reserve(size_t(residents) * OpsPerResident);

  std::mt19937 rng(2953u + residents);
  for(uint32_t i = 0; i < residents; ++i) {
    const Society::SimTime tBase = 28800 + int32_t((i % 24u) * 300u);
    ops.push_back({tBase, i, Society::Pending::RoutineChange, 0});
    ops.push_back({tBase + 20, i, Society::Pending::Begin, 0});
    ops.push_back({tBase + 20 + int32_t(60 + (rng() % 600u)), i, Society::Pending::Arrival, 1});
    ops.push_back({tBase + 1800 + int32_t(rng() % 3600u), i, Society::Pending::Need, 2});
    // Mid-walk destination / need / activity updates (create tombstones in baseline, O(1) replace in EventQueue)
    ops.push_back({tBase + 90 + int32_t(rng() % 300u), i, Society::Pending::Arrival, 1});
    ops.push_back({tBase + 1200 + int32_t(rng() % 1800u), i, Society::Pending::Need, 2});
    ops.push_back({tBase + 1500 + int32_t(rng() % 2400u), i, Society::Pending::Activity, 3});
    ops.push_back({tBase + 1550 + int32_t(rng() % 2400u), i, Society::Pending::Activity, 3});
    ops.push_back({tBase + 3600 + int32_t(rng() % 7200u), i, Society::Pending::Need, 2});
    ops.push_back({tBase + 20000 + int32_t(rng() % 10000u), i, Society::Pending::Settle, 1});
    if((i % 4u) == 0u)
      ops.push_back({tBase + 20005, i, Society::Pending::Arrival, 4});
    else
      ops.push_back({tBase + 43200, i, Society::Pending::RoutineChange, 0});
    ops.push_back({tBase + 21600 + int32_t(rng() % 7200u), i, Society::Pending::Need, 5});
    }

  const size_t reserveCap = size_t(residents) * 6u;
  IntrusiveQueueWrapper wheel;
  BaselineBinaryHeapQueue base;

  const auto runWheel = [&](uint64_t& checksum, size_t& memBytes) {
    wheel.reset(residents, reserveCap);
    const auto t0 = Clock::now();
    size_t idx = 0;
    const size_t nOps = ops.size();
    // Interleave batch pushes & minTime/popMin drains across 2 simulated waves
    const size_t half = nOps / 2u;
    for(; idx < half; ++idx) {
      const auto& e = ops[idx];
      if(e.op == 0) wheel.pushMulti(e.time, e.npc, e.kind);
      else if(e.op == 1) wheel.pushBody(e.time, e.npc, e.kind);
      else if(e.op == 2) wheel.pushNeed(e.time, e.npc);
      else if(e.op == 3) wheel.pushActivity(e.time, e.npc);
      else if(e.op == 4) wheel.cancelBody(e.npc);
      else wheel.cancelNeed(e.npc);
      }
    uint64_t acc = 0;
    while(wheel.minTime() <= 36000) {
      const auto p = wheel.popMin();
      acc = (acc * 1315423911ull) ^ (uint64_t(uint32_t(p.time)) << 32) ^ uint64_t(p.seq) ^ uint64_t(p.npcKind);
      }
    for(; idx < nOps; ++idx) {
      const auto& e = ops[idx];
      if(e.op == 0) wheel.pushMulti(e.time, e.npc, e.kind);
      else if(e.op == 1) wheel.pushBody(e.time, e.npc, e.kind);
      else if(e.op == 2) wheel.pushNeed(e.time, e.npc);
      else if(e.op == 3) wheel.pushActivity(e.time, e.npc);
      else if(e.op == 4) wheel.cancelBody(e.npc);
      else wheel.cancelNeed(e.npc);
      }
    memBytes = wheel.memoryBytes();
    while(!wheel.empty()) {
      (void)wheel.minTime();
      const auto p = wheel.popMin();
      acc = (acc * 1315423911ull) ^ (uint64_t(uint32_t(p.time)) << 32) ^ uint64_t(p.seq) ^ uint64_t(p.npcKind);
      }
    const auto t1 = Clock::now();
    checksum = acc ^ (wheel.seq << 17) ^ wheel.processed;
    return msSince(t0, t1);
    };

  const auto runBase = [&](uint64_t& checksum, size_t& memBytes) {
    base.reset(residents, reserveCap);
    const auto t0 = Clock::now();
    size_t idx = 0;
    const size_t nOps = ops.size();
    const size_t half = nOps / 2u;
    for(; idx < half; ++idx) {
      const auto& e = ops[idx];
      if(e.op == 0) base.pushMulti(e.time, e.npc, e.kind);
      else if(e.op == 1) base.pushBody(e.time, e.npc, e.kind);
      else if(e.op == 2) base.pushNeed(e.time, e.npc);
      else if(e.op == 3) base.pushActivity(e.time, e.npc);
      else if(e.op == 4) base.cancelBody(e.npc);
      else base.cancelNeed(e.npc);
      }
    uint64_t acc = 0;
    while(base.minTime() <= 36000) {
      const auto p = base.popMin();
      acc = (acc * 1315423911ull) ^ (uint64_t(uint32_t(p.time)) << 32) ^ uint64_t(p.seq) ^ uint64_t(p.npcKind);
      }
    for(; idx < nOps; ++idx) {
      const auto& e = ops[idx];
      if(e.op == 0) base.pushMulti(e.time, e.npc, e.kind);
      else if(e.op == 1) base.pushBody(e.time, e.npc, e.kind);
      else if(e.op == 2) base.pushNeed(e.time, e.npc);
      else if(e.op == 3) base.pushActivity(e.time, e.npc);
      else if(e.op == 4) base.cancelBody(e.npc);
      else base.cancelNeed(e.npc);
      }
    memBytes = base.memoryBytes();
    while(!base.empty()) {
      (void)base.minTime();
      const auto p = base.popMin();
      acc = (acc * 1315423911ull) ^ (uint64_t(uint32_t(p.time)) << 32) ^ uint64_t(p.seq) ^ uint64_t(p.npcKind);
      }
    const auto t1 = Clock::now();
    checksum = acc ^ (base.seq << 17) ^ base.processed;
    return msSince(t0, t1);
    };

  // Warmup once
  uint64_t wSum = 0, bSum = 0;
  size_t   wBytes = 0, bBytes = 0;
  (void)runWheel(wSum, wBytes);
  (void)runBase(bSum, bBytes);
  require(wSum == bSum, "benchmark warmup checksum mismatch");

#if defined(NDEBUG) && !GOTHIC_SOCIETY_QUEUE_HAS_ASAN
  constexpr int Pairs = 3;
#else
  constexpr int Pairs = 1;
#endif
  std::vector<double> wMs, bMs;
  wMs.reserve(size_t(Pairs) * 2u);
  bMs.reserve(size_t(Pairs) * 2u);

  for(int p = 0; p < Pairs; ++p) {
    // A/B/B/A interleaved schedule
    wMs.push_back(runWheel(wSum, wBytes));
    bMs.push_back(runBase(bSum, bBytes));
    require(wSum == bSum, "benchmark A/B checksum mismatch");
    bMs.push_back(runBase(bSum, bBytes));
    wMs.push_back(runWheel(wSum, wBytes));
    require(wSum == bSum, "benchmark B/A checksum mismatch");
    }

  std::sort(wMs.begin(), wMs.end());
  std::sort(bMs.begin(), bMs.end());
  const double wMed = wMs[wMs.size() / 2u];
  const double bMed = bMs[bMs.size() / 2u];
  const double speedup = bMed / std::max(0.001, wMed);

  std::printf("Society::EventQueue A/B/B/A (%u residents, %zu ops):\n"
              "  EventQueue:  median %.2f ms (min %.2f ms) | %.2f MiB\n"
              "  BinaryHeap:  median %.2f ms (min %.2f ms) | %.2f MiB\n"
              "  Speedup:     %.2fx\n",
              residents, ops.size(),
              wMed, wMs.front(), double(wBytes) / (1024.0 * 1024.0),
              bMed, bMs.front(), double(bBytes) / (1024.0 * 1024.0),
              speedup);

#if defined(NDEBUG) && !GOTHIC_SOCIETY_QUEUE_HAS_ASAN
  require(speedup > 1.0, "EventQueue must be faster than baseline binary heap in Release");
#endif
  }

void test50kSimScaleSmoke() {
  // Synthetic 50,000-resident Sim with <= 64 waypoints exercising Society::makeSim + 1-day advanceToMenuInPlace
  std::string json;
  json.reserve(50000u * 260u);
  json += R"JSON({
  "format": "society-world",
  "version": 3,
  "world": "SCALE_50K.ZEN",
  "data_fingerprint": "0000000000000000000000000000000000000000000000000000000000050000",
  "engine_commit": "test",
  "start": {"day": 0, "minute": 480},
  "clock": {"game_seconds_per_real_second": 14.5},
  "movement": {"walk_cm_per_s": 115.0, "run_cm_per_s": 345.0, "source": "synthetic"},
  "waypoints": [
)JSON";
  constexpr size_t Wps = 32;
  for(size_t w = 0; w < Wps; ++w) {
    json += "    {\"id\": " + std::to_string(w) + ", \"name\": \"WP_" + std::to_string(w) +
            "\", \"pos\": [" + std::to_string(double(w) * 400.0) + ", 0.0, 0.0], "
            "\"freepoint\": false, \"near_waypoint\": null, \"room\": null}";
    json += (w + 1 < Wps) ? ",\n" : "\n";
    }
  json += "  ],\n  \"rooms\": [],\n  \"edges\": [\n";
  for(size_t w = 0; w + 1 < Wps; ++w) {
    json += "    [" + std::to_string(w) + ", " + std::to_string(w + 1) + ", 400],\n"
            "    [" + std::to_string(w + 1) + ", " + std::to_string(w) + ", 400]";
    json += (w + 2 < Wps) ? ",\n" : "\n";
    }
  json += "  ],\n  \"objects\": [],\n  \"npcs\": [\n";
  constexpr size_t Npcs = 50000;
  for(size_t i = 0; i < Npcs; ++i) {
    const size_t wpA = i % Wps;
    const size_t wpB = (i + 3) % Wps;
    json += "    {\"id\": \"N" + std::to_string(i) + "\", \"key\": \"N" + std::to_string(i) +
            "#0\", \"name\": \"N" + std::to_string(i) +
            "\", \"guild\": 3, \"person\": true, \"start_waypoint\": " + std::to_string(wpA) +
            ", \"start_aistate\": null, \"walk_cm_per_s\": 115.0, \"mm_schedule\": null, \"routine\": ["
            "{\"start\": 480, \"end\": 1200, \"state\": \"ZS_STAND_WP\", \"waypoint\": " + std::to_string(wpA) +
            ", \"waypoint_name\": \"WP_" + std::to_string(wpA) + "\"},"
            "{\"start\": 1200, \"end\": 480, \"state\": \"ZS_GOTOBED\", \"waypoint\": " + std::to_string(wpB) +
            ", \"waypoint_name\": \"WP_" + std::to_string(wpB) + "\"}]}";
    json += (i + 1 < Npcs) ? ",\n" : "\n";
    }
  json += "  ]\n}\n";

  const auto w = Society::parseWorld(json, NeedsDecisionsConfigJson);
  Society::SimConfig cfg;
  cfg.seed               = 123u;
  cfg.decisions          = false;
  cfg.movementEventsOnly = true;

  Society::SharedCaches shared(w);
  auto sim = Society::makeSim(w, cfg, &shared);
  Society::reserveQueue(sim);

  const auto t0 = std::chrono::steady_clock::now();
  Society::advanceToMenuInPlace(sim, w.startTime() + Society::DaySeconds);
  Society::drainEvents(sim);
  const auto t1 = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

  require(sim.s.seq - sim.s.processed == sim.s.queue.size(), "50k Sim queue size invariant mismatch");
  require(sim.s.queue.validateStructure(), "50k Sim wheel structure invalid");
  require(sim.s.queue.size() <= Npcs * 4u, "50k Sim queue bloated");
  std::printf("50k Sim 1-day routine+needs smoke: %.2f ms | live queue=%zu (%.2f MiB) | processed=%" PRIu64 "\n",
              ms, sim.s.queue.size(), double(sim.s.queue.memoryBytes()) / (1024.0 * 1024.0), sim.s.processed);
  }

} // namespace

int main() {
  try {
    testEventQueueEdgeCases();
    testEventQueueDifferentialFuzz();
    testMultiDayEndToEndParity();
    testZeroTombstonesAndZeroSteadyAlloc();
    benchmarkResidents(50000u);
    benchmarkResidents(250000u);
    test50kSimScaleSmoke();
    std::printf("Society EventQueue contracts passed\n");
    return 0;
    } catch(const std::exception& e) {
    std::fprintf(stderr, "EXCEPTION: %s\n", e.what());
    return 1;
    }
  }
