#include "simscheduler.h"

#include <utility>

WorldScheduler::Handle WorldScheduler::scheduleAt(uint64_t dueSimMs, Callback cb, uint64_t repeatMs) {
  if(!cb)
    return {};
  uint32_t slot = InvalidSlot;
  if(!freeSimSlots.empty()) {
    slot = freeSimSlots.back();
    freeSimSlots.pop_back();
    } else {
    slot = uint32_t(simTasks.size());
    simTasks.emplace_back();
    }
  auto& task = simTasks[slot];
  if(++task.generation==0)
    task.generation = 1;
  task.repeatMs   = repeatMs;
  task.live       = true;
  task.fastFn     = nullptr;
  task.fastCtx    = nullptr;
  task.fastArg0   = nullptr;
  task.fastArg1   = 0;
  task.cb         = std::move(cb);
  task.heapHandle = simHeap.push(dueSimMs,slot,nextSeq++);
  return Handle{slot,task.generation,Timeline::SimMs};
  }

WorldScheduler::Handle WorldScheduler::scheduleAtFast(uint64_t dueSimMs, FastCallback fn, void* ctx, void* arg0,
                                                      uint64_t arg1, uint64_t repeatMs) {
  if(fn==nullptr)
    return {};
  uint32_t slot = InvalidSlot;
  if(!freeSimSlots.empty()) {
    slot = freeSimSlots.back();
    freeSimSlots.pop_back();
    } else {
    slot = uint32_t(simTasks.size());
    simTasks.emplace_back();
    }
  auto& task = simTasks[slot];
  if(++task.generation==0)
    task.generation = 1;
  task.repeatMs   = repeatMs;
  task.live       = true;
  task.fastFn     = fn;
  task.fastCtx    = ctx;
  task.fastArg0   = arg0;
  task.fastArg1   = arg1;
  task.cb         = nullptr;
  task.heapHandle = simHeap.push(dueSimMs,slot,nextSeq++);
  return Handle{slot,task.generation,Timeline::SimMs};
  }

WorldScheduler::Handle WorldScheduler::scheduleAfter(uint64_t nowSimMs, uint64_t delayMs, Callback cb, uint64_t repeatMs) {
  return scheduleAt(nowSimMs + delayMs,std::move(cb),repeatMs);
  }

WorldScheduler::Handle WorldScheduler::scheduleAtGameTime(int64_t dueGameTime, Callback cb, int64_t repeatGameTime) {
  if(!cb)
    return {};
  uint32_t slot = InvalidSlot;
  if(!freeGameSlots.empty()) {
    slot = freeGameSlots.back();
    freeGameSlots.pop_back();
    } else {
    slot = uint32_t(gameTasks.size());
    gameTasks.emplace_back();
    }
  auto& task = gameTasks[slot];
  if(++task.generation==0)
    task.generation = 1;
  task.repeatGameTime = repeatGameTime;
  task.live           = true;
  task.fastFn         = nullptr;
  task.fastCtx        = nullptr;
  task.fastArg0       = nullptr;
  task.fastArg1       = 0;
  task.cb             = std::move(cb);
  task.heapHandle     = gameHeap.push(dueGameTime,slot,nextSeq++);
  return Handle{slot,task.generation,Timeline::GameTime};
  }

WorldScheduler::Handle WorldScheduler::scheduleAtGameTimeFast(int64_t dueGameTime, FastCallback fn, void* ctx,
                                                              void* arg0, uint64_t arg1, int64_t repeatGameTime) {
  if(fn==nullptr)
    return {};
  uint32_t slot = InvalidSlot;
  if(!freeGameSlots.empty()) {
    slot = freeGameSlots.back();
    freeGameSlots.pop_back();
    } else {
    slot = uint32_t(gameTasks.size());
    gameTasks.emplace_back();
    }
  auto& task = gameTasks[slot];
  if(++task.generation==0)
    task.generation = 1;
  task.repeatGameTime = repeatGameTime;
  task.live           = true;
  task.fastFn         = fn;
  task.fastCtx        = ctx;
  task.fastArg0       = arg0;
  task.fastArg1       = arg1;
  task.cb             = nullptr;
  task.heapHandle     = gameHeap.push(dueGameTime,slot,nextSeq++);
  return Handle{slot,task.generation,Timeline::GameTime};
  }

bool WorldScheduler::active(Handle handle) const noexcept {
  if(!handle)
    return false;
  if(handle.timeline==Timeline::SimMs)
    return handle.slot<simTasks.size() && simTasks[handle.slot].live && simTasks[handle.slot].generation==handle.generation;
  return handle.slot<gameTasks.size() && gameTasks[handle.slot].live && gameTasks[handle.slot].generation==handle.generation;
  }

bool WorldScheduler::reschedule(Handle handle, uint64_t newDueSimMs) {
  if(handle.timeline!=Timeline::SimMs || !active(handle))
    return false;
  auto& task = simTasks[handle.slot];
  if(task.heapHandle==InvalidSlot) {
    task.heapHandle = simHeap.push(newDueSimMs,handle.slot,nextSeq++);
    return true;
    }
  return simHeap.update(task.heapHandle,newDueSimMs,nextSeq++);
  }

bool WorldScheduler::rescheduleGameTime(Handle handle, int64_t newDueGameTime) {
  if(handle.timeline!=Timeline::GameTime || !active(handle))
    return false;
  auto& task = gameTasks[handle.slot];
  if(task.heapHandle==InvalidSlot) {
    task.heapHandle = gameHeap.push(newDueGameTime,handle.slot,nextSeq++);
    return true;
    }
  return gameHeap.update(task.heapHandle,newDueGameTime,nextSeq++);
  }

bool WorldScheduler::cancel(Handle handle) {
  if(!active(handle))
    return false;
  if(handle.timeline==Timeline::SimMs) {
    auto& task = simTasks[handle.slot];
    if(task.heapHandle!=InvalidSlot) {
      simHeap.erase(task.heapHandle);
      task.heapHandle = InvalidSlot;
      }
    task.live   = false;
    task.fastFn = nullptr;
    task.cb     = nullptr;
    freeSimSlots.push_back(handle.slot);
    return true;
    }
  auto& task = gameTasks[handle.slot];
  if(task.heapHandle!=InvalidSlot) {
    gameHeap.erase(task.heapHandle);
    task.heapHandle = InvalidSlot;
    }
  task.live   = false;
  task.fastFn = nullptr;
  task.cb     = nullptr;
  freeGameSlots.push_back(handle.slot);
  return true;
  }

size_t WorldScheduler::advanceSim(uint64_t nowSimMs) {
  if(simHeap.empty() || simHeap.topTime()>nowSimMs)
    return 0;
  size_t fired = 0;
  while(!simHeap.empty() && simHeap.topTime()<=nowSimMs) {
    const auto entry = simHeap.pop();
    const uint32_t slot = entry.payload;
    auto& task = simTasks[slot];
    if(!task.live)
      continue;
    task.heapHandle = InvalidSlot;
    const uint32_t gen = task.generation;
    const bool repeating = task.repeatMs!=0;
    if(task.fastFn!=nullptr) {
      const FastCallback fn   = task.fastFn;
      void* const        ctx  = task.fastCtx;
      void* const        arg0 = task.fastArg0;
      const uint64_t     arg1 = task.fastArg1;
      if(repeating) {
        // Reschedule before invoking so the callback may cancel or reschedule itself cleanly.
        task.heapHandle = simHeap.push(entry.due + task.repeatMs,slot,nextSeq++);
        } else {
        task.live   = false;
        task.fastFn = nullptr;
        freeSimSlots.push_back(slot);
        }
      ++fired;
      fn(ctx,arg0,arg1);
      continue;
      }
    Callback cb = std::move(task.cb);
    if(repeating) {
      // Reschedule before invoking so the callback may cancel or reschedule itself cleanly;
      // move cb out and restore on scope exit to avoid std::function heap copies every tick.
      task.heapHandle = simHeap.push(entry.due + task.repeatMs,slot,nextSeq++);
      } else {
      task.live = false;
      task.cb   = nullptr;
      freeSimSlots.push_back(slot);
      }
    struct RestoreGuard final {
      std::vector<SimTask>& tasks;
      uint32_t              slot;
      uint32_t              gen;
      bool                  repeating;
      Callback&             cb;
      ~RestoreGuard() {
        if(repeating && slot<tasks.size() && tasks[slot].live && tasks[slot].generation==gen &&
           tasks[slot].fastFn==nullptr && !tasks[slot].cb)
          tasks[slot].cb = std::move(cb);
        }
      } guard{simTasks,slot,gen,repeating,cb};
    ++fired;
    cb();
    }
  return fired;
  }

size_t WorldScheduler::advanceGameTime(int64_t nowGameTime) {
  if(gameHeap.empty() || gameHeap.topTime()>nowGameTime)
    return 0;
  size_t fired = 0;
  while(!gameHeap.empty() && gameHeap.topTime()<=nowGameTime) {
    const auto entry = gameHeap.pop();
    const uint32_t slot = entry.payload;
    auto& task = gameTasks[slot];
    if(!task.live)
      continue;
    task.heapHandle = InvalidSlot;
    const uint32_t gen = task.generation;
    const bool repeating = task.repeatGameTime>0;
    if(task.fastFn!=nullptr) {
      const FastCallback fn   = task.fastFn;
      void* const        ctx  = task.fastCtx;
      void* const        arg0 = task.fastArg0;
      const uint64_t     arg1 = task.fastArg1;
      if(repeating) {
        task.heapHandle = gameHeap.push(entry.due + task.repeatGameTime,slot,nextSeq++);
        } else {
        task.live   = false;
        task.fastFn = nullptr;
        freeGameSlots.push_back(slot);
        }
      ++fired;
      fn(ctx,arg0,arg1);
      continue;
      }
    Callback cb = std::move(task.cb);
    if(repeating) {
      task.heapHandle = gameHeap.push(entry.due + task.repeatGameTime,slot,nextSeq++);
      } else {
      task.live = false;
      task.cb   = nullptr;
      freeGameSlots.push_back(slot);
      }
    struct RestoreGuard final {
      std::vector<GameTask>& tasks;
      uint32_t               slot;
      uint32_t               gen;
      bool                   repeating;
      Callback&              cb;
      ~RestoreGuard() {
        if(repeating && slot<tasks.size() && tasks[slot].live && tasks[slot].generation==gen &&
           tasks[slot].fastFn==nullptr && !tasks[slot].cb)
          tasks[slot].cb = std::move(cb);
        }
      } guard{gameTasks,slot,gen,repeating,cb};
    ++fired;
    cb();
    }
  return fired;
  }

void WorldScheduler::clear() noexcept {
  simHeap.clear();
  gameHeap.clear();
  simTasks.clear();
  gameTasks.clear();
  freeSimSlots.clear();
  freeGameSlots.clear();
  }
