#pragma once

#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <utility>

// Ranges of a growing array: the smallest free range that fits (the first of equal ones), freed ones merge with their
// neighbours. Both operations are O(log F) of the free ranges.
class RangeAllocator final {
  public:
    uint32_t alloc(uint32_t count) {
      if(count==0)
        return tail;
      auto it = bySize.lower_bound(std::make_pair(count, uint32_t(0)));
      if(it==bySize.end()) {
        const uint32_t first = tail;
        tail += count;
        return first;
        }
      const auto [size, first] = *it;
      bySize.erase(it);
      byFirst.erase(first);
      if(size>count) {
        byFirst.emplace(first+count, size-count);
        bySize.emplace(size-count, first+count);
        }
      return first;
      }

    void free(uint32_t first, uint32_t count) {
      if(count==0)
        return;
      auto next = byFirst.lower_bound(first);
      if(next!=byFirst.end() && first+count==next->first) {
        count += next->second;
        bySize.erase(std::make_pair(next->second, next->first));
        next = byFirst.erase(next);
        }
      if(next!=byFirst.begin()) {
        auto prev = std::prev(next);
        if(prev->first+prev->second==first) {
          first  = prev->first;
          count += prev->second;
          bySize.erase(std::make_pair(prev->second, prev->first));
          byFirst.erase(prev);
          }
        }
      if(first+count==tail) {
        tail = first; // the tail is no range: a later one grows from here
        return;
        }
      byFirst.emplace(first, count);
      bySize.emplace(count, first);
      }

    // one past the last allocated entry
    uint32_t end() const { return tail; }
    // free ranges below end(): first -> count
    const std::map<uint32_t,uint32_t>& holes() const { return byFirst; }

  private:
    std::map<uint32_t,uint32_t>            byFirst; // first -> count
    std::set<std::pair<uint32_t,uint32_t>> bySize;  // (count, first)
    uint32_t                               tail = 0;
  };
