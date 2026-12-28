#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

// Cache-friendly, zero-per-node-allocation indexed 4-ary min-heap with O(1) peek,
// O(log4 N) handle-based cancel/reschedule, and deterministic (due, tie) tie-breaking.
template<class Time, class Payload, class TieKey = uint64_t>
class IndexedDeadlineHeap final {
  public:
    static constexpr uint32_t InvalidHandle = std::numeric_limits<uint32_t>::max();

    struct Entry final {
      Time     due{};
      Payload  payload{};
      TieKey   tie{};
      uint32_t handle = InvalidHandle;
      };

    bool   empty() const noexcept { return heap.empty(); }
    size_t size()  const noexcept { return heap.size(); }

    void reserve(size_t n) {
      heap.reserve(n);
      posByHandle.reserve(n);
      }

    void clear() noexcept {
      heap.clear();
      posByHandle.clear();
      freeHandles.clear();
      }

    bool valid(uint32_t handle) const noexcept {
      return handle<posByHandle.size() && posByHandle[handle]!=InvalidPos;
      }

    const Entry& top() const noexcept {
      assert(!heap.empty());
      return heap.front();
      }

    Time topTime() const noexcept {
      assert(!heap.empty());
      return heap.front().due;
      }

    const Entry& at(uint32_t handle) const noexcept {
      assert(valid(handle));
      return heap[posByHandle[handle]];
      }

    uint32_t push(Time due, const Payload& payload, TieKey tie = TieKey{}) {
      uint32_t handle = InvalidHandle;
      if(!freeHandles.empty()) {
        handle = freeHandles.back();
        freeHandles.pop_back();
        } else {
        handle = uint32_t(posByHandle.size());
        posByHandle.push_back(InvalidPos);
        }
      const uint32_t idx = uint32_t(heap.size());
      heap.push_back(Entry{due,payload,tie,handle});
      posByHandle[handle] = idx;
      siftUp(idx);
      return handle;
      }

    Entry pop() {
      assert(!heap.empty());
      Entry out = std::move(heap.front());
      releaseHandle(out.handle);
      if(heap.size()==1) {
        heap.pop_back();
        return out;
        }
      heap.front() = std::move(heap.back());
      heap.pop_back();
      posByHandle[heap.front().handle] = 0;
      siftDown(0);
      return out;
      }

    bool erase(uint32_t handle) {
      if(!valid(handle))
        return false;
      const uint32_t idx  = posByHandle[handle];
      const uint32_t last = uint32_t(heap.size()-1);
      releaseHandle(handle);
      if(idx==last) {
        heap.pop_back();
        return true;
        }
      const Time   oldDue = heap[idx].due;
      const TieKey oldTie = heap[idx].tie;
      heap[idx] = std::move(heap[last]);
      heap.pop_back();
      posByHandle[heap[idx].handle] = idx;
      if(less(heap[idx].due,heap[idx].tie,oldDue,oldTie))
        siftUp(idx);
      else
        siftDown(idx);
      return true;
      }

    bool update(uint32_t handle, Time newDue, TieKey newTie) {
      if(!valid(handle))
        return false;
      const uint32_t idx    = posByHandle[handle];
      const Time     oldDue = heap[idx].due;
      const TieKey   oldTie = heap[idx].tie;
      heap[idx].due = newDue;
      heap[idx].tie = newTie;
      if(less(newDue,newTie,oldDue,oldTie))
        siftUp(idx);
      else if(less(oldDue,oldTie,newDue,newTie))
        siftDown(idx);
      return true;
      }

    bool update(uint32_t handle, Time newDue) {
      if(!valid(handle))
        return false;
      const uint32_t idx = posByHandle[handle];
      return update(handle,newDue,heap[idx].tie);
      }

    const std::vector<Entry>& entries() const noexcept { return heap; }

    // Visits up to `limit` entries with `entry.due <= now` (pruning subtrees with `due > now`).
    // O(1) when no entry is due; O(limit) work without mutating the heap or allocating for small limits.
    template<class Fn>
    void forEachDue(const Time& now, size_t limit, Fn&& fn) const {
      if(heap.empty() || limit==0 || now<heap.front().due)
        return;
      uint32_t stackBuf[128];
      size_t   sp = 0;
      std::vector<uint32_t> overflow;
      stackBuf[sp++] = 0;
      size_t visited = 0;
      const uint32_t n = uint32_t(heap.size());
      while(sp>0 || !overflow.empty()) {
        uint32_t idx = 0;
        if(!overflow.empty()) {
          idx = overflow.back();
          overflow.pop_back();
          } else {
          idx = stackBuf[--sp];
          }
        const auto& e = heap[idx];
        if(now<e.due)
          continue;
        fn(e);
        if(++visited>=limit)
          return;
        const uint32_t first = idx*Arity + 1;
        if(first<n) {
          const uint32_t end = first+Arity<n ? first+Arity : n;
          for(uint32_t c=end; c>first; ) {
            --c;
            if(!(now<heap[c].due)) {
              if(sp<128)
                stackBuf[sp++] = c;
              else
                overflow.push_back(c);
              }
            }
          }
        }
      }

    size_t memoryBytes() const noexcept {
      return heap.capacity()*sizeof(Entry) +
             posByHandle.capacity()*sizeof(uint32_t) +
             freeHandles.capacity()*sizeof(uint32_t);
      }

  private:
    static constexpr uint32_t InvalidPos = std::numeric_limits<uint32_t>::max();
    static constexpr uint32_t Arity      = 4;

    static bool less(const Time& aDue, const TieKey& aTie, const Time& bDue, const TieKey& bTie) noexcept {
      if(aDue<bDue)
        return true;
      if(bDue<aDue)
        return false;
      return aTie<bTie;
      }

    static bool less(const Entry& a, const Entry& b) noexcept {
      return less(a.due,a.tie,b.due,b.tie);
      }

    void releaseHandle(uint32_t handle) {
      posByHandle[handle] = InvalidPos;
      freeHandles.push_back(handle);
      }

    void siftUp(uint32_t idx) noexcept {
      Entry moved = std::move(heap[idx]);
      while(idx>0) {
        const uint32_t parent = (idx-1)/Arity;
        if(!less(moved,heap[parent]))
          break;
        heap[idx] = std::move(heap[parent]);
        posByHandle[heap[idx].handle] = idx;
        idx = parent;
        }
      heap[idx] = std::move(moved);
      posByHandle[heap[idx].handle] = idx;
      }

    void siftDown(uint32_t idx) noexcept {
      const uint32_t n = uint32_t(heap.size());
      Entry moved = std::move(heap[idx]);
      for(;;) {
        const uint32_t first = idx*Arity + 1;
        if(first>=n)
          break;
        const uint32_t end = first+Arity<n ? first+Arity : n;
        uint32_t best = first;
        for(uint32_t c=first+1; c<end; ++c) {
          if(less(heap[c],heap[best]))
            best = c;
          }
        if(!less(heap[best],moved))
          break;
        heap[idx] = std::move(heap[best]);
        posByHandle[heap[idx].handle] = idx;
        idx = best;
        }
      heap[idx] = std::move(moved);
      posByHandle[heap[idx].handle] = idx;
      }

    std::vector<Entry>    heap;
    std::vector<uint32_t> posByHandle;
    std::vector<uint32_t> freeHandles;
  };
