#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

struct lua_State;

namespace modkit {

// One sandbox per package. Its allocator keeps the address of this object.
class ScriptVm final {
  public:
    static constexpr size_t   MemoryLimitBytes = 8u * 1024u * 1024u;
    static constexpr uint32_t CpuBudgetUs      = 2000u;
    static constexpr uint32_t InitBudgetUs     = 50000u;

    ScriptVm() = default;
    ~ScriptVm();
    ScriptVm(const ScriptVm&) = delete;
    ScriptVm& operator=(const ScriptVm&) = delete;

    lua_State* open(size_t memoryLimitBytes = MemoryLimitBytes);
    void close();
    lua_State* state() const { return L; }
    size_t liveBytes() const { return live; }
    size_t peakBytes() const { return peak; }

    // Install the host's bindings after open(). load leaves a function or an error on the stack.
    int load(const std::string& source, const std::string& chunkName);

  private:
    static void* boundedAlloc(void* ud, void* ptr, size_t osize, size_t nsize);
    lua_State* L = nullptr;
    size_t live = 0;
    size_t peak = 0;
    size_t limit = 0;
  };

// One worker for the host's serial calls across all package VMs.
class ScriptWatchdog final {
  public:
    ScriptWatchdog();
    ~ScriptWatchdog();
    int pcall(lua_State* L, int nargs, int nresults, uint32_t budgetUs);

    // Synchronous host bindings suspend the outer budget while invoking other hooks.
    void arm(lua_State* L, uint32_t budgetUs);
    void disarm(lua_State* L);

  private:
    static void interrupt(lua_State* L, int gc);
    std::thread             worker;
    std::mutex              wakeMtx;
    std::condition_variable wakeCv;
    std::atomic<bool>       stop{false};
    std::atomic<bool>       sleeping{false};
    std::atomic<bool>       firing{false};
    std::atomic<uint64_t>   activeEpoch{0};
    std::atomic<lua_State*> targetL{nullptr};
    std::atomic<int64_t>    deadlineNs{0};
    uint64_t                nextEpoch  = 0;
    uint64_t                armedEpoch = 0;
  };

} // namespace modkit
