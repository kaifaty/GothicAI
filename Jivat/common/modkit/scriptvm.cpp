#include "scriptvm.h"

#include <Luau/Compiler.h>
#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>

#if defined(__APPLE__)
#include <pthread/qos.h>
#endif

namespace modkit {

namespace {

inline int64_t steadyNowNs() noexcept {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
           std::chrono::steady_clock::now().time_since_epoch()).count();
  }

} // namespace

ScriptWatchdog::ScriptWatchdog() {
  worker = std::thread([this]() {
#if defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
    // Stay awake for a short burst window (~20 ms) while hooks are firing so arm()/disarm()
    // execute completely lock-free without futex wakeups; sleep on wakeCv when truly idle.
    constexpr uint32_t kIdlePollsBeforeSleep = 200u;
    uint32_t idlePolls = 0;
    while(!stop.load(std::memory_order_acquire)) {
      uint64_t ep = activeEpoch.load(std::memory_order_acquire);
      if(ep == 0) {
        if(idlePolls < kIdlePollsBeforeSleep) {
          ++idlePolls;
          std::this_thread::sleep_for(std::chrono::microseconds(100));
          continue;
          }
        std::unique_lock<std::mutex> lock(wakeMtx);
        sleeping.store(true, std::memory_order_seq_cst);
        if(stop.load(std::memory_order_acquire) || activeEpoch.load(std::memory_order_seq_cst) != 0) {
          sleeping.store(false, std::memory_order_relaxed);
          idlePolls = 0;
          continue;
          }
        wakeCv.wait(lock, [this]() {
          return stop.load(std::memory_order_acquire) || activeEpoch.load(std::memory_order_acquire) != 0;
          });
        sleeping.store(false, std::memory_order_relaxed);
        idlePolls = 0;
        continue;
        }
      idlePolls = 0;
      const int64_t dl  = deadlineNs.load(std::memory_order_acquire);
      const int64_t now = steadyNowNs();
      if(dl > 0 && now >= dl) {
        firing.store(true, std::memory_order_release);
        if(activeEpoch.compare_exchange_strong(ep, 0, std::memory_order_acq_rel)) {
          if(lua_State* L = targetL.load(std::memory_order_acquire))
            lua_callbacks(L)->interrupt = &ScriptWatchdog::interrupt;
          }
        firing.store(false, std::memory_order_release);
        continue;
        }
      const int64_t remUs = (dl > now) ? std::clamp<int64_t>((dl - now) / 1000, 20, 200) : 20;
      std::this_thread::sleep_for(std::chrono::microseconds(remUs));
      }
    });
  }

ScriptWatchdog::~ScriptWatchdog() {
  stop.store(true, std::memory_order_release);
  activeEpoch.store(0, std::memory_order_release);
  deadlineNs.store(0, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(wakeMtx);
  }
  wakeCv.notify_all();
  if(worker.joinable())
    worker.join();
  }

void ScriptWatchdog::arm(lua_State* L, uint32_t budgetUs) {
  lua_callbacks(L)->interrupt = nullptr;
  const int64_t dl = steadyNowNs() + int64_t(budgetUs) * 1000;
  targetL.store(L, std::memory_order_relaxed);
  deadlineNs.store(dl, std::memory_order_release);
  armedEpoch = ++nextEpoch;
  if(armedEpoch == 0)
    armedEpoch = ++nextEpoch;
  activeEpoch.store(armedEpoch, std::memory_order_seq_cst);
  if(sleeping.load(std::memory_order_seq_cst)) {
    std::lock_guard<std::mutex> lock(wakeMtx);
    wakeCv.notify_one();
    }
  }

void ScriptWatchdog::disarm(lua_State* L) {
  deadlineNs.store(0, std::memory_order_relaxed);
  uint64_t expected = armedEpoch;
  if(!activeEpoch.compare_exchange_strong(expected, 0, std::memory_order_acq_rel)) {
    // The watchdog worker won the CAS for this epoch and is finishing lua_callbacks(L)->interrupt.
    while(firing.load(std::memory_order_acquire))
      std::this_thread::yield();
    }
  targetL.store(nullptr, std::memory_order_relaxed);
  lua_callbacks(L)->interrupt = nullptr;
  }

void* ScriptVm::boundedAlloc(void* ud, void* ptr, size_t osize, size_t nsize) {
  auto* tracker = static_cast<ScriptVm*>(ud);
  if(nsize == 0) {
    if(ptr != nullptr) {
      tracker->live = (tracker->live >= osize) ? (tracker->live - osize) : 0;
      std::free(ptr);
      }
    return nullptr;
    }
  const size_t prev = (ptr != nullptr) ? osize : 0;
  const size_t next = (tracker->live >= prev) ? (tracker->live - prev + nsize) : nsize;
  if(tracker->limit > 0 && next > tracker->limit)
    return nullptr;
  void* res = std::realloc(ptr, nsize);
  if(res == nullptr)
    return nullptr;
  tracker->live = next;
  if(tracker->live > tracker->peak)
    tracker->peak = tracker->live;
  return res;
  }

void ScriptWatchdog::interrupt(lua_State* L, int gc) {
  if(gc >= 0)
    return;
  lua_callbacks(L)->interrupt = nullptr;
  luaL_error(L, "CPU budget exceeded");
  }

int ScriptWatchdog::pcall(lua_State* L, int nargs, int nresults, uint32_t budgetUs) {
  struct Guard {
    ScriptWatchdog& watchdog;
    lua_State* state;
    ~Guard() { watchdog.disarm(state); }
    };
  arm(L, budgetUs);
  Guard guard{*this, L};
  return lua_pcall(L, nargs, nresults, 0);
  }

ScriptVm::~ScriptVm() {
  close();
  }

lua_State* ScriptVm::open(size_t memoryLimitBytes) {
  close();
  limit = memoryLimitBytes;
  peak = 0;
  L = lua_newstate(&ScriptVm::boundedAlloc, this);
  if(!L)
    return nullptr;
  // Library setup can itself run out of memory under a small package limit.
  if(lua_cpcall(L, [](lua_State* s) -> int {
    luaL_openlibs(s);
    lua_pushnil(s); lua_setglobal(s, "require");
    lua_pushnil(s); lua_setglobal(s, "loadstring");
    luaL_sandbox(s);
    luaL_sandboxthread(s);
    return 0;
    }, nullptr) != LUA_OK)
    close();
  return L;
  }

void ScriptVm::close() {
  if(L)
    lua_close(L);
  L = nullptr;
  live = 0;
  }

int ScriptVm::load(const std::string& source, const std::string& chunkName) {
  Luau::CompileOptions opts;
  opts.optimizationLevel = 2;
  opts.debugLevel        = 1;
  const std::string bytecode = Luau::compile(source, opts);
  return luau_load(L, chunkName.c_str(), bytecode.data(), bytecode.size(), 0);
  }

} // namespace modkit
