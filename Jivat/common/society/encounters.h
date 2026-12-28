#pragma once

#include "combat.h"
#include "../utils/deadlineheap.h"

#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Society::Combat {

// Schedules the next event of each encounter. An actor belongs to at most one
// encounter until the caller takes its state back, including after resolution.
class Encounters {
  public:
    explicit Encounters(Millis now) : now_(now) {}

    void insert(uint32_t id, Encounter encounter);
    const Encounter& at(uint32_t id) const;
    std::optional<uint32_t> owner(uint32_t actor) const;
    std::optional<Millis> nextAt() const;

    // Advances only through events due by the horizon. When all are served the
    // clock reaches the horizon, even if the queue is empty.
    std::optional<std::pair<uint32_t, const Event*>> runNext(Millis horizon);
    // Cancels future queue entries and transfers the encounter to the caller.
    Encounter take(uint32_t id);

  private:
    using DeadlineHeap = IndexedDeadlineHeap<Millis,uint32_t,uint32_t>;
    struct Slot {
      uint32_t                 id         = 0;
      uint32_t                 heapHandle = DeadlineHeap::InvalidHandle;
      std::optional<Encounter> encounter;
      };

    Millis                                 now_;
    std::vector<Slot>                      slots_;
    std::vector<uint32_t>                  freeSlots_;
    std::unordered_map<uint32_t,uint32_t>  slotById_;
    std::unordered_map<uint32_t,uint32_t>  owners_;
    DeadlineHeap                           pending_;
};

}
