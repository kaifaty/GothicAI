#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

// The free places of a particle bucket: its emitters, its blocks and the particles of a block. The place taken is
// always the lowest free one, so the full places stay together and PfxBucket::shrink gives back the tail. Each search
// starts from the first place that may be free, not from 0. CPU only, checked by gothic-render-lookup-contract.
namespace PfxSlots {

// Every place below `from` that exists is taken.
struct Lowest final {
  size_t from = 0;

  // The lowest free place of `size`, now taken; `size` if there is none.
  template<class IsFree>
  size_t take(size_t size, IsFree&& isFree) {
    for(; from<size; ++from)
      if(isFree(from))
        return from++;
    return size;
    }
  void release(size_t i) { from = std::min(from,i); }
  };

// The particles of a block are born in the places 1, 2, .., size-1, 0. `from`: how many of them, in this order, are
// alive for sure.
struct Births final {
  size_t from = 0;

  void died(size_t i, size_t size) { from = std::min(from,(i+size-1)%size); }

  // Up to `count` births: spawn(i) in every free place in turn, until all are taken. A particle may be born with no
  // life; its place stays free and may be used again on the next round.
  template<class IsAlive, class Spawn>
  void emit(size_t size, uint64_t count, IsAlive&& isAlive, Spawn&& spawn) {
    size_t last = 0;
    for(size_t id=from+1; count>0 && from<size; ++id) {
      const size_t i = id%size;
      if(!isAlive(i)) {
        --count;
        last = i;
        spawn(i);
        }
      else if(last==i) {
        return; // a whole round without a free place
        }
      if(from+1==id && isAlive(i))
        ++from;
      }
    }
  };

}
