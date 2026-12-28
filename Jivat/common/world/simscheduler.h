#pragma once

#include "utils/deadlineheap.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// Event-driven timer scheduler for world simulation and gameplay mechanics.
// Maintains two deterministic timelines (monotonic simulation ms and game time)
// backed by IndexedDeadlineHeap: O(1) idle check when empty, O(log4 N) schedule/
// cancel/reschedule, generation-checked handles, and re-entrant dispatch.
class WorldScheduler final {
  public:
    enum class Timeline : uint8_t {
      SimMs    = 0,
      GameTime = 1,
      };

    struct Handle final {
      uint32_t slot       = InvalidSlot;
      uint32_t generation = 0;
      Timeline timeline   = Timeline::SimMs;

      explicit operator bool() const noexcept { return slot!=InvalidSlot && generation!=0; }
      bool operator==(const Handle& other) const noexcept = default;
      };

    using Callback     = std::function<void()>;
    using FastCallback = void (*)(void* ctx, void* arg0, uint64_t arg1);

    Handle scheduleAt(uint64_t dueSimMs, Callback cb, uint64_t repeatMs = 0);
    Handle scheduleAtFast(uint64_t dueSimMs, FastCallback fn, void* ctx, void* arg0, uint64_t arg1, uint64_t repeatMs = 0);
    Handle scheduleAfter(uint64_t nowSimMs, uint64_t delayMs, Callback cb, uint64_t repeatMs = 0);
    Handle scheduleAtGameTime(int64_t dueGameTime, Callback cb, int64_t repeatGameTime = 0);
    Handle scheduleAtGameTimeFast(int64_t dueGameTime, FastCallback fn, void* ctx, void* arg0, uint64_t arg1, int64_t repeatGameTime = 0);

    bool   reschedule(Handle handle, uint64_t newDueSimMs);
    bool   rescheduleGameTime(Handle handle, int64_t newDueGameTime);
    bool   cancel(Handle handle);
    bool   active(Handle handle) const noexcept;

    size_t advanceSim(uint64_t nowSimMs);
    size_t advanceGameTime(int64_t nowGameTime);

    bool   empty() const noexcept { return simHeap.empty() && gameHeap.empty(); }
    size_t activeSimCount()      const noexcept { return simHeap.size(); }
    size_t activeGameTimeCount() const noexcept { return gameHeap.size(); }
    void   clear() noexcept;

  private:
    static constexpr uint32_t InvalidSlot = IndexedDeadlineHeap<uint64_t,uint32_t>::InvalidHandle;

    struct SimTask final {
      uint32_t     generation = 0;
      uint32_t     heapHandle = InvalidSlot;
      uint64_t     repeatMs   = 0;
      bool         live       = false;
      FastCallback fastFn     = nullptr;
      void*        fastCtx    = nullptr;
      void*        fastArg0   = nullptr;
      uint64_t     fastArg1   = 0;
      Callback     cb;
      };

    struct GameTask final {
      uint32_t     generation     = 0;
      uint32_t     heapHandle     = InvalidSlot;
      int64_t      repeatGameTime = 0;
      bool         live           = false;
      FastCallback fastFn         = nullptr;
      void*        fastCtx        = nullptr;
      void*        fastArg0       = nullptr;
      uint64_t     fastArg1       = 0;
      Callback     cb;
      };

    IndexedDeadlineHeap<uint64_t,uint32_t,uint64_t> simHeap;
    IndexedDeadlineHeap<int64_t, uint32_t,uint64_t> gameHeap;
    std::vector<SimTask>                            simTasks;
    std::vector<GameTask>                           gameTasks;
    std::vector<uint32_t>                           freeSimSlots;
    std::vector<uint32_t>                           freeGameSlots;
    uint64_t                                        nextSeq = 1;
  };
