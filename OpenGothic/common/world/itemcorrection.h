#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>

// What was given to and taken from a stock of one item nobody can count now: a resident without a body gets its first
// items only with one. Taking stops at nothing left, so a sum alone would let a shortage eat the next delivery. All
// the gifts and takings in their order come down to two numbers: max(first + delta, atLeast).
struct ItemCorrection final {
  int32_t delta   = 0;
  int32_t atLeast = 0; // 0 as well where delta alone tells the same

  // n>0: given, n<0: taken, as many as there are
  void add(int32_t n) {
    delta   = clamp(int64_t(delta)+n);
    atLeast = clamp(std::max<int64_t>(int64_t(atLeast)+n,0));
    if(atLeast<=delta)
      atLeast = 0;
    }

  uint32_t apply(uint32_t first) const {
    return uint32_t(std::clamp<int64_t>(int64_t(first)+delta,atLeast,std::numeric_limits<uint32_t>::max()));
    }

  bool isNone() const { return delta==0 && atLeast==0; }

  bool operator==(const ItemCorrection&) const = default;

  private:
    static int32_t clamp(int64_t v) {
      return int32_t(std::clamp<int64_t>(v,std::numeric_limits<int32_t>::min(),std::numeric_limits<int32_t>::max()));
      }
  };
