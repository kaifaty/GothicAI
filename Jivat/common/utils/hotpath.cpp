#include "hotpath.h"

#include <Tempest/Log>
#include <array>
#include <atomic>

namespace {
std::atomic<uint64_t>                    count{0};
std::atomic<const char*>                 first{nullptr};
std::array<std::atomic<const char*>, 16> logged{};
}

uint64_t HotPath::slowCount() noexcept { return count.load(std::memory_order_relaxed); }

const char* HotPath::firstSlow() noexcept { return first.load(std::memory_order_relaxed); }

void HotPath::resetCount() noexcept {
  count.store(0, std::memory_order_relaxed);
  first.store(nullptr, std::memory_order_relaxed);
  }

void HotPath::report(const char* what) noexcept {
  count.fetch_add(1, std::memory_order_relaxed);
  const char* none = nullptr;
  first.compare_exchange_strong(none, what, std::memory_order_relaxed);
  for(auto& slot : logged) {
    const char* seen = nullptr;
    if(slot.compare_exchange_strong(seen, what, std::memory_order_relaxed)) {
      Event quiet; // the log itself may read settings
      Tempest::Log::e("[hot-path] slow lookup inside the NPC tick or pose update, first of its kind: ", what);
      return;
      }
    if(seen == what)
      return;
    }
  }
