// Track 4B contract & benchmark for flat Society::PlaceIndex (FlatSortedIds + SmallUintVec).
// Standalone society-core test — zero game data required.
#include "society/society.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

void require(bool ok, const std::string& msg) {
  if(!ok)
    throw std::runtime_error("placeindex_contract: " + msg);
  }

void testFlatSortedIdsFuzz() {
  Society::FlatSortedIds flat;
  std::set<uint32_t>     ref;
  std::mt19937           rng(73106u);

  for(int step = 0; step < 20000; ++step) {
    const uint32_t op = uint32_t(rng() % 100u);
    if(op < 50u) {
      const uint32_t v = uint32_t(rng() % 600u);
      const bool got = flat.insert(v);
      const bool exp = ref.insert(v).second;
      require(got == exp, "FlatSortedIds::insert mismatch at step " + std::to_string(step));
      } else if(op < 85u) {
      const uint32_t v = uint32_t(rng() % 600u);
      const bool got = flat.erase(v);
      const bool exp = ref.erase(v) > 0;
      require(got == exp, "FlatSortedIds::erase mismatch at step " + std::to_string(step));
      } else {
      const uint32_t cursor = uint32_t(rng() % 650u);
      const uint32_t skip   = uint32_t(rng() % 650u);
      const uint32_t got    = flat.lowerBoundExcept(cursor, skip);
      auto it = ref.lower_bound(cursor);
      if(it != ref.end() && *it == skip)
        ++it;
      const uint32_t exp = it == ref.end() ? Society::NoNpc : *it;
      require(got == exp, "FlatSortedIds::lowerBoundExcept mismatch at step " + std::to_string(step));
      }
    require(flat.size() == ref.size(), "FlatSortedIds::size mismatch");
    require(flat.empty() == ref.empty(), "FlatSortedIds::empty mismatch");
    if(!ref.empty())
      require(flat.front() == *ref.begin(), "FlatSortedIds::front mismatch");
    }

  // Drain all remaining elements in ascending order (worst case for naive vectors).
  while(!ref.empty()) {
    const uint32_t v = *ref.begin();
    ref.erase(ref.begin());
    require(flat.erase(v), "ascending drain erase failed");
    require(flat.size() == ref.size(), "ascending drain size mismatch");
    }
  require(flat.empty() && flat.chunks.empty(), "drained FlatSortedIds must be empty");
  }

void testSmallUintVecFuzz() {
  Society::SmallUintVec sv;
  std::set<uint32_t>    ref;
  std::mt19937          rng(991u);

  for(int step = 0; step < 5000; ++step) {
    const uint32_t v = uint32_t(rng() % 16u);
    if((rng() % 2u) == 0u) {
      require(sv.insertSorted(v) == ref.insert(v).second, "SmallUintVec::insertSorted mismatch");
      } else {
      require(sv.eraseSorted(v) == (ref.erase(v) > 0), "SmallUintVec::eraseSorted mismatch");
      }
    require(sv.size() == ref.size(), "SmallUintVec::size mismatch");
    if(!ref.empty())
      require(sv.front() == *ref.begin(), "SmallUintVec::front mismatch");
    }
  }

void testPlaceIndexFuzzVsReference() {
  using Slot = std::pair<uint32_t, uint16_t>;
  struct RefPlaceIndex {
    std::map<Slot, std::set<uint32_t>>               waiters;
    std::unordered_map<uint32_t, std::vector<Slot>>  waitingAt;
    std::unordered_map<uint32_t, std::set<uint32_t>> chosen;
    std::set<Slot>                                   available;
    };

  Society::PlaceIndex idx;
  RefPlaceIndex       ref;
  std::mt19937        rng(424242u);

  for(int step = 0; step < 12000; ++step) {
    const uint32_t op = uint32_t(rng() % 100u);
    if(op < 35u) {
      // addWaiter
      const uint32_t npc    = uint32_t(rng() % 400u);
      const uint32_t target = uint32_t(rng() % 12u);
      const uint16_t kind   = uint16_t(rng() % 3u);
      idx.addWaiter(npc, target, kind);
      const Slot slot{target, kind};
      if(ref.waiters[slot].insert(npc).second)
        ref.waitingAt[npc].push_back(slot);
      } else if(op < 55u) {
      // removeWaiter
      const uint32_t npc = uint32_t(rng() % 400u);
      idx.removeWaiter(npc);
      if(auto row = ref.waitingAt.find(npc); row != ref.waitingAt.end()) {
        for(const auto& slot : row->second) {
          auto q = ref.waiters.find(slot);
          q->second.erase(npc);
          if(q->second.empty()) {
            ref.available.erase(slot);
            ref.waiters.erase(q);
            }
          }
        ref.waitingAt.erase(row);
        }
      } else if(op < 70u) {
      // add/remove chosen
      const uint32_t target = uint32_t(rng() % 12u);
      const uint32_t npc    = uint32_t(rng() % 400u);
      if((rng() % 2u) == 0u) {
        idx.addChosen(target, npc);
        ref.chosen[target].insert(npc);
        } else {
        idx.removeChosen(target, npc);
        if(auto it = ref.chosen.find(target); it != ref.chosen.end()) {
          it->second.erase(npc);
          if(it->second.empty())
            ref.chosen.erase(it);
          }
        }
      const bool refHas = ref.chosen.find(target) != ref.chosen.end();
      require(idx.hasChosen(target) == refHas, "hasChosen mismatch");
      const uint32_t refFirst = refHas ? *ref.chosen[target].begin() : Society::NoNpc;
      require(idx.firstChosen(target) == refFirst, "firstChosen mismatch");
      } else if(op < 85u) {
      // toggle slot availability
      const uint32_t target = uint32_t(rng() % 12u);
      const uint16_t kind   = uint16_t(rng() % 3u);
      const bool     avail  = (rng() % 2u) == 0u;
      const Slot     slot{target, kind};
      const uint64_t key = Society::PlaceIndex::packSlot(target, kind);
      auto it = idx.waiterBySlot.find(key);
      auto rt = ref.waiters.find(slot);
      require((it != idx.waiterBySlot.end()) == (rt != ref.waiters.end()), "waiter slot presence mismatch");
      if(it != idx.waiterBySlot.end()) {
        idx.setSlotAvailable(it->second, avail);
        if(avail)
          ref.available.insert(slot);
        else
          ref.available.erase(slot);
        }
      } else {
      // findFirstAvailableWaiter (refill hot path)
      const uint32_t cursor = uint32_t(rng() % 420u);
      const uint32_t except = uint32_t(rng() % 420u);
      const uint32_t got    = idx.findFirstAvailableWaiter(cursor, except);
      uint32_t exp = Society::NoNpc;
      for(const auto& slot : ref.available) {
        const auto& q = ref.waiters.at(slot);
        auto it = q.lower_bound(cursor);
        if(it != q.end() && *it == except)
          ++it;
        if(it != q.end())
          exp = std::min(exp, *it);
        }
      require(got == exp, "findFirstAvailableWaiter mismatch at step " + std::to_string(step));
      }
    }
  }

void benchmarkFarmChairStress() {
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
    };

  constexpr uint32_t Waiters   = 2000;
  constexpr uint32_t TargetId  = 323;
  constexpr uint16_t KindChair = 1;
  constexpr size_t   CopyCount = 200; // simulates copying PlaceIndex across 200 regions during PrepareLead

  // 1. Flat PlaceIndex
  Society::PlaceIndex flat;
  auto t0 = Clock::now();
  for(uint32_t npc = 0; npc < Waiters; ++npc)
    flat.addWaiter(npc, TargetId, KindChair);
  flat.setSlotAvailable(flat.waiterBySlot.at(Society::PlaceIndex::packSlot(TargetId, KindChair)), true);
  auto t1 = Clock::now();

  uint64_t flatSum = 0;
  for(uint32_t c = 0; c < Waiters; ++c)
    flatSum += flat.findFirstAvailableWaiter(c, c);
  auto t2 = Clock::now();

  size_t copyAccFlat = 0;
  for(size_t r = 0; r < CopyCount; ++r) {
    Society::PlaceIndex copy = flat;
    copyAccFlat += copy.available.size();
    }
  auto t3 = Clock::now();

  const size_t flatBytes = flat.memoryBytes();
  for(uint32_t npc = 0; npc < Waiters; ++npc)
    flat.removeWaiter(npc);
  auto t4 = Clock::now();
  require(flat.waitingHead.empty() && flat.waitLinks.empty() && flat.waiterBySlot.empty() && flat.available.empty(),
          "flat PlaceIndex must be empty after draining");

  // 2. Reference std::map/std::set PlaceIndex
  using Slot = std::pair<uint32_t, uint16_t>;
  struct LegacyIndex {
    std::map<Slot, std::set<uint32_t>>               waiters;
    std::unordered_map<uint32_t, std::vector<Slot>>  waitingAt;
    std::unordered_map<uint32_t, std::set<uint32_t>> chosen;
    std::set<Slot>                                   available;
    };
  LegacyIndex leg;
  auto l0 = Clock::now();
  const Slot slot{TargetId, KindChair};
  for(uint32_t npc = 0; npc < Waiters; ++npc) {
    if(leg.waiters[slot].insert(npc).second)
      leg.waitingAt[npc].push_back(slot);
    }
  leg.available.insert(slot);
  auto l1 = Clock::now();

  uint64_t legSum = 0;
  for(uint32_t c = 0; c < Waiters; ++c) {
    uint32_t first = Society::NoNpc;
    for(const auto& s : leg.available) {
      const auto& q = leg.waiters.at(s);
      auto it = q.lower_bound(c);
      if(it != q.end() && *it == c)
        ++it;
      if(it != q.end())
        first = std::min(first, *it);
      }
    legSum += first;
    }
  auto l2 = Clock::now();

  size_t copyAccLeg = 0;
  for(size_t r = 0; r < CopyCount; ++r) {
    LegacyIndex copy = leg;
    copyAccLeg += copy.available.size();
    }
  auto l3 = Clock::now();

  for(uint32_t npc = 0; npc < Waiters; ++npc) {
    auto row = leg.waitingAt.find(npc);
    for(const auto& s : row->second) {
      auto q = leg.waiters.find(s);
      q->second.erase(npc);
      if(q->second.empty()) {
        leg.available.erase(s);
        leg.waiters.erase(q);
        }
      }
    leg.waitingAt.erase(row);
    }
  auto l4 = Clock::now();

  require(flatSum == legSum && copyAccFlat == copyAccLeg, "benchmark checksum mismatch");
  const double flatCopyMs = ms(t2, t3);
  const double legCopyMs  = ms(l2, l3);
  const double flatQueryUs = ms(t1, t2) * 1000.0;
  const double legQueryUs  = ms(l1, l2) * 1000.0;
  std::printf("Farm chair #323 stress (%u waiters, %zu Sim copies):\n"
              "  Flat PlaceIndex:   ins %.2f ms | 2k queries %.1f us | %zu copies %.2f ms | drain %.2f ms | %.1f KiB\n"
              "  Legacy std::set:   ins %.2f ms | 2k queries %.1f us | %zu copies %.2f ms | drain %.2f ms\n"
              "  Speedup: copy %.2fx, query %.2fx\n",
              Waiters, CopyCount,
              ms(t0, t1), flatQueryUs, CopyCount, flatCopyMs, ms(t3, t4), double(flatBytes) / 1024.0,
              ms(l0, l1), legQueryUs, CopyCount, legCopyMs, ms(l3, l4),
              legCopyMs / std::max(0.001, flatCopyMs), legQueryUs / std::max(0.01, flatQueryUs));
  }

} // namespace

int main() {
  try {
    testFlatSortedIdsFuzz();
    testSmallUintVecFuzz();
    testPlaceIndexFuzzVsReference();
    benchmarkFarmChairStress();
    std::printf("PlaceIndex contracts passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
    }
  }
