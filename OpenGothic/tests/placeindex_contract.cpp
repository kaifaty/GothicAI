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

void testRouteSampleCacheParity() {
  Society::World w;
  w.points.name      = {"W0", "W1", "W2", "W3", "FP4", "ISO5"};
  w.points.room      = {"", "", "", "", "", ""};
  w.points.pos       = {{0.f, 0.f, 0.f}, {300.f, 10.f, 0.f}, {300.f, 10.f, 0.f},
                        {800.f, 20.f, 100.f}, {300.f, 10.f, 150.f}, {5000.f, 0.f, 5000.f}};
  w.points.free      = {0u, 0u, 0u, 0u, 1u, 0u};
  w.points.graph     = {0u, 1u, 2u, 3u, 1u, 5u};
  w.points.graphCm   = {0, 0, 0, 0, 150, 0};
  w.points.component = {0u, 0u, 0u, 0u, 0u, 1u};
  w.freepoints       = 1;
  w.components       = 2;
  // Undirected CSR: 0-1 (300), 1-2 (0 zero-length edge), 2-3 (500), 0-3 (1200 slower shortcut), 4(FP)->1, 5 isolated.
  w.edgeBegin = {0u, 2u, 4u, 6u, 8u, 8u, 8u};
  w.edgeTo    = {1u, 3u, 0u, 2u, 1u, 3u, 2u, 0u};
  w.edgeCm    = {300, 1200, 300, 0, 0, 500, 500, 1200};

  Society::Paths        localPaths(w);
  Society::SharedCaches shared(w);

  const auto refSample = [&](uint32_t from, uint32_t to, double fraction) -> Society::Paths::Sample {
    const auto& r = localPaths.route(from, to);
    if(r.size() < 2)
      return {w.points.pos[from], from, from};
    const auto step = [&](uint32_t u, uint32_t v) -> int64_t {
      if(w.points.free[u] || w.points.free[v])
        return w.points.free[u] ? w.points.graphCm[u] : w.points.graphCm[v];
      for(uint32_t k = w.edgeBegin[u]; k < w.edgeBegin[u + 1]; ++k)
        if(w.edgeTo[k] == v)
          return w.edgeCm[k];
      return 0;
      };
    int64_t total = 0;
    for(size_t i = 1; i < r.size(); ++i)
      total += step(r[i - 1], r[i]);
    double left = std::clamp(fraction, 0.0, 1.0) * double(total);
    for(size_t i = 1; i < r.size(); ++i) {
      const double l = double(step(r[i - 1], r[i]));
      if(left <= l || i + 1 == r.size()) {
        const double f = l > 0 ? std::clamp(left / l, 0.0, 1.0) : 1.0;
        const auto& a  = w.points.pos[r[i - 1]];
        const auto& b  = w.points.pos[r[i]];
        return {{float(a[0] + (b[0] - a[0]) * f), float(a[1] + (b[1] - a[1]) * f), float(a[2] + (b[2] - a[2]) * f)},
                r[i - 1], r[i]};
        }
      left -= l;
      }
    return {w.points.pos[to], to, to};
    };
  const auto sameSample = [](const Society::Paths::Sample& a, const Society::Paths::Sample& b) {
    return a.from == b.from && a.to == b.to && a.at[0] == b.at[0] && a.at[1] == b.at[1] && a.at[2] == b.at[2];
    };

  constexpr double fractions[] = {-0.5, 0.0, 0.1, 0.25, 0.375, 0.5, 0.75, 0.999999, 1.0, 1.5};
  for(uint32_t u = 0; u < w.points.size(); ++u) {
    for(uint32_t v = 0; v < w.points.size(); ++v) {
      require(localPaths.route(u, v) == shared.route(u, v), "shared route differs from local Paths::route");
      for(double frac : fractions) {
        const auto ref = refSample(u, v, frac);
        const auto loc = localPaths.sample(u, v, frac);
        const auto sh1 = shared.sample(u, v, frac);
        const auto sh2 = shared.sample(u, v, frac); // warm thread-local L1 hit
        require(sameSample(loc, ref), "Paths::sample diverged from reference");
        require(sameSample(sh1, ref), "SharedCaches::sample diverged from reference");
        require(sameSample(sh2, ref), "SharedCaches::sample L1 hit diverged from reference");
        }
      }
    }
  // Confirm disconnected pair returns empty route and origin pose.
  require(shared.route(0u, 5u).empty(), "disconnected route must be empty");
  const auto iso = shared.sample(0u, 5u, 0.5);
  require(iso.from == 0u && iso.to == 0u && iso.at == w.points.pos[0], "disconnected sample must stay at origin");
  }

} // namespace

int main() {
  try {
    testFlatSortedIdsFuzz();
    testSmallUintVecFuzz();
    testPlaceIndexFuzzVsReference();
    benchmarkFarmChairStress();
    testRouteSampleCacheParity();
    std::printf("PlaceIndex contracts passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
    }
  }
