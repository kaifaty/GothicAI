// IndexedDeadlineHeap and WorldScheduler contract + 100k/1M scale benchmark.
// Standalone RPG/platform utility test — no game data required.
#include "utils/deadlineheap.h"
#include "world/simscheduler.h"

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
    throw std::runtime_error("scheduler_contract: " + msg);
  }

void testParityVsSet() {
  std::mt19937 rng(20261202u);
  IndexedDeadlineHeap<uint64_t, uint32_t, uint32_t> heap;
  std::set<std::pair<uint64_t, uint32_t>> ref;
  std::unordered_map<uint32_t, std::pair<uint64_t, uint32_t>> byId; // id -> (due, handle)
  std::vector<uint32_t> liveIds;

  uint32_t nextId = 1;
  uint64_t now = 0;

  for(int step=0; step<12000; ++step) {
    const uint32_t op = uint32_t(rng()%10);
    if(op<4 || liveIds.empty()) {
      const uint32_t id  = nextId++;
      const uint64_t due = now + (rng()%17); // frequent duplicate timestamps
      const uint32_t h   = heap.push(due, id, id);
      ref.emplace(due, id);
      byId[id] = {due, h};
      liveIds.push_back(id);
      }
    else if(op<7) {
      const size_t pos = rng()%liveIds.size();
      const uint32_t id = liveIds[pos];
      auto& [oldDue, h] = byId.at(id);
      const uint64_t newDue = now + (rng()%19);
      ref.erase({oldDue, id});
      ref.emplace(newDue, id);
      require(heap.update(h, newDue), "update failed on live handle");
      oldDue = newDue;
      }
    else if(op<8) {
      const size_t pos = rng()%liveIds.size();
      const uint32_t id = liveIds[pos];
      const auto [oldDue, h] = byId.at(id);
      ref.erase({oldDue, id});
      require(heap.erase(h), "erase failed on live handle");
      require(!heap.erase(h), "double erase succeeded");
      byId.erase(id);
      liveIds[pos] = liveIds.back();
      liveIds.pop_back();
      }
    else {
      now += (rng()%4);
      while(!ref.empty() && ref.begin()->first<=now) {
        require(!heap.empty(), "heap empty before ref");
        const auto [rDue, rId] = *ref.begin();
        const auto hTop = heap.pop();
        require(hTop.due==rDue && hTop.payload==rId && hTop.tie==rId,
                "pop mismatch vs std::set");
        ref.erase(ref.begin());
        byId.erase(rId);
        for(size_t i=0; i<liveIds.size(); ++i) {
          if(liveIds[i]==rId) {
            liveIds[i] = liveIds.back();
            liveIds.pop_back();
            break;
            }
          }
        }
      }

    require(heap.size()==ref.size(), "size mismatch vs std::set");
    if(!ref.empty()) {
      require(heap.top().due==ref.begin()->first && heap.top().payload==ref.begin()->second,
              "top mismatch vs std::set");
      }
    }

  while(!ref.empty()) {
    const auto [rDue, rId] = *ref.begin();
    const auto hTop = heap.pop();
    require(hTop.due==rDue && hTop.payload==rId, "drain mismatch vs std::set");
    ref.erase(ref.begin());
    }
  require(heap.empty(), "heap not empty after drain");
  }

void testParityVsMultimap() {
  std::mt19937 rng(73106u);
  IndexedDeadlineHeap<uint64_t, uint32_t, uint64_t> heap;
  std::multimap<uint64_t, uint32_t> ref;
  struct Slot {
    uint32_t handle = 0;
    std::multimap<uint64_t, uint32_t>::iterator it;
    };
  std::unordered_map<uint32_t, Slot> byId;
  std::vector<uint32_t> liveIds;
  uint32_t nextId = 1;
  uint64_t nextSeq = 1;
  uint64_t now = 0;

  for(int step=0; step<12000; ++step) {
    const uint32_t op = uint32_t(rng()%10);
    if(op<4 || liveIds.empty()) {
      const uint32_t id = nextId++;
      const uint64_t due = now + (rng()%11);
      const uint32_t h = heap.push(due, id, nextSeq++);
      auto it = ref.emplace(due, id);
      byId[id] = Slot{h, it};
      liveIds.push_back(id);
      }
    else if(op<7) {
      // Exact equivalent of std::multimap::extract + key update + insert (appends to equal-key group).
      const size_t pos = rng()%liveIds.size();
      const uint32_t id = liveIds[pos];
      auto& slot = byId.at(id);
      const uint64_t newDue = now + (rng()%13);
      auto node = ref.extract(slot.it);
      node.key() = newDue;
      slot.it = ref.insert(std::move(node));
      require(heap.update(slot.handle, newDue, nextSeq++), "multimap update failed");
      }
    else if(op<8) {
      const size_t pos = rng()%liveIds.size();
      const uint32_t id = liveIds[pos];
      auto& slot = byId.at(id);
      ref.erase(slot.it);
      require(heap.erase(slot.handle), "multimap erase failed");
      byId.erase(id);
      liveIds[pos] = liveIds.back();
      liveIds.pop_back();
      }
    else {
      now += (rng()%3);
      while(!ref.empty() && ref.begin()->first<=now) {
        const auto [rDue, rId] = *ref.begin();
        const auto hTop = heap.pop();
        require(hTop.due==rDue && hTop.payload==rId, "pop mismatch vs std::multimap");
        ref.erase(ref.begin());
        byId.erase(rId);
        for(size_t i=0; i<liveIds.size(); ++i) {
          if(liveIds[i]==rId) {
            liveIds[i] = liveIds.back();
            liveIds.pop_back();
            break;
            }
          }
        }
      }
    require(heap.size()==ref.size(), "size mismatch vs std::multimap");
    }

  while(!ref.empty()) {
    const auto [rDue, rId] = *ref.begin();
    const auto hTop = heap.pop();
    require(hTop.due==rDue && hTop.payload==rId, "drain mismatch vs std::multimap");
    ref.erase(ref.begin());
    }
  require(heap.empty(), "heap not empty after multimap drain");
  }

void testWorldScheduler() {
  WorldScheduler sched;
  std::vector<int> log;

  // Tie-breaking in insertion order
  auto h1 = sched.scheduleAt(100, [&] { log.push_back(1); });
  auto h2 = sched.scheduleAt(100, [&] { log.push_back(2); });
  auto h3 = sched.scheduleAt(50,  [&] { log.push_back(3); });
  require(sched.active(h1) && sched.active(h2) && sched.active(h3), "handles should be active");
  require(sched.advanceSim(49)==0, "nothing due at 49");
  require(sched.advanceSim(50)==1, "1 due at 50");
  require(!sched.active(h3), "h3 should be inactive after firing");
  require(!sched.cancel(h3), "cancelling fired handle must return false");

  // Recycling slot must not let stale h3 cancel new h4
  auto h4 = sched.scheduleAt(100, [&] { log.push_back(4); });
  require(h4.slot==h3.slot && h4.generation!=h3.generation, "slot should recycle with new generation");
  require(!sched.cancel(h3), "stale handle cancelled recycled slot");
  require(sched.active(h4), "h4 must remain active");

  // Reschedule h2 earlier than h1
  require(sched.reschedule(h2, 80), "reschedule h2 failed");
  require(sched.advanceSim(100)==3, "3 tasks due by 100");
  require(log==std::vector<int>({3,2,1,4}), "unexpected firing order");

  // Repeating timer + self-cancel + re-entrant scheduling
  int ticks = 0;
  WorldScheduler::Handle rep{};
  WorldScheduler::Handle doomed{};
  doomed = sched.scheduleAt(160, [&] { log.push_back(999); });
  rep = sched.scheduleAt(120, [&] {
    ++ticks;
    if(ticks==1)
      sched.cancel(doomed);
    if(ticks==3) {
      sched.cancel(rep);
      sched.scheduleAt(160, [&] { log.push_back(77); });
      }
    }, 20);
  require(sched.advanceSim(200)==4, "expected 3 repeating + 1 re-entrant callback");
  require(ticks==3, "repeating timer did not stop on self-cancel");
  require(!sched.active(rep) && !sched.active(doomed), "cancelled timers must be inactive");
  require(log.back()==77, "re-entrant timer did not fire");

  // GameTime timeline
  int gameHits = 0;
  auto g1 = sched.scheduleAtGameTime(1000, [&] { ++gameHits; }, 500);
  require(sched.advanceGameTime(999)==0, "gameTime fired early");
  require(sched.advanceGameTime(2000)==3, "expected 3 gameTime fires (1000,1500,2000)");
  require(gameHits==3, "gameHits mismatch");
  require(sched.rescheduleGameTime(g1, 3000), "rescheduleGameTime failed");
  require(sched.advanceGameTime(2999)==0, "rescheduled gameTime fired early");
  require(sched.advanceGameTime(3000)==1, "rescheduled gameTime did not fire");
  require(sched.cancel(g1), "cancel gameTime failed");
  require(sched.empty(), "scheduler must be empty");
  }

void benchmarkScale(size_t count, size_t updates) {
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b-a).count();
    };

  std::mt19937 rng(42u);
  std::vector<uint64_t> initial(count);
  std::vector<uint32_t> updIdx(updates);
  std::vector<uint64_t> updDue(updates);
  for(size_t i=0; i<count; ++i)
    initial[i] = rng()%1000000u;
  for(size_t i=0; i<updates; ++i) {
    updIdx[i] = uint32_t(rng()%count);
    updDue[i] = rng()%1000000u;
    }

  // IndexedDeadlineHeap
  double heapPushMs = 0, heapUpdMs = 0, heapPopMs = 0;
  size_t heapBytes = 0;
  uint64_t heapChecksum = 0;
  {
    IndexedDeadlineHeap<uint64_t, uint32_t, uint32_t> heap;
    heap.reserve(count);
    std::vector<uint32_t> handles(count);
    auto t0 = Clock::now();
    for(size_t i=0; i<count; ++i)
      handles[i] = heap.push(initial[i], uint32_t(i), uint32_t(i));
    auto t1 = Clock::now();
    for(size_t i=0; i<updates; ++i)
      heap.update(handles[updIdx[i]], updDue[i]);
    auto t2 = Clock::now();
    heapBytes = heap.memoryBytes();
    for(size_t i=0; i<updates; ++i) {
      auto e = heap.pop();
      heapChecksum = heapChecksum*1315423911u + e.due + e.payload;
      }
    auto t3 = Clock::now();
    heapPushMs = ms(t0,t1);
    heapUpdMs  = ms(t1,t2);
    heapPopMs  = ms(t2,t3);
  }

  // std::set<std::pair<uint64_t, uint32_t>>
  double setPushMs = 0, setUpdMs = 0, setPopMs = 0;
  uint64_t setChecksum = 0;
  {
    std::set<std::pair<uint64_t, uint32_t>> tree;
    std::vector<uint64_t> curDue = initial;
    auto t0 = Clock::now();
    for(size_t i=0; i<count; ++i)
      tree.emplace(initial[i], uint32_t(i));
    auto t1 = Clock::now();
    for(size_t i=0; i<updates; ++i) {
      const uint32_t id = updIdx[i];
      tree.erase({curDue[id], id});
      curDue[id] = updDue[i];
      tree.emplace(curDue[id], id);
      }
    auto t2 = Clock::now();
    for(size_t i=0; i<updates; ++i) {
      auto it = tree.begin();
      setChecksum = setChecksum*1315423911u + it->first + it->second;
      tree.erase(it);
      }
    auto t3 = Clock::now();
    setPushMs = ms(t0,t1);
    setUpdMs  = ms(t1,t2);
    setPopMs  = ms(t2,t3);
  }

  require(heapChecksum==setChecksum, "scale benchmark checksum mismatch vs std::set");
  const double setEstMiB  = double(count*64u)/(1024.0*1024.0);
  const double heapMiB    = double(heapBytes)/(1024.0*1024.0);
  const double heapTotal  = heapPushMs + heapUpdMs + heapPopMs;
  const double setTotal   = setPushMs  + setUpdMs  + setPopMs;
  std::printf("Scale %zu timers (%zu updates/pops): heap %.1f ms (push %.1f upd %.1f pop %.1f, %.1f MiB) vs std::set %.1f ms (push %.1f upd %.1f pop %.1f, ~%.1f MiB) -> %.2fx faster, %.2fx less RAM\n",
              count, updates, heapTotal, heapPushMs, heapUpdMs, heapPopMs, heapMiB,
              setTotal, setPushMs, setUpdMs, setPopMs, setEstMiB,
              setTotal/std::max(0.01,heapTotal), setEstMiB/std::max(0.01,heapMiB));
  }

void testForEachDue() {
  IndexedDeadlineHeap<uint64_t, uint32_t, uint32_t> heap;
  size_t emptyCount = 0;
  heap.forEachDue(100, 16, [&](const auto&) { ++emptyCount; });
  require(emptyCount == 0, "empty heap forEachDue must visit 0");

  std::mt19937 rng(73106u);
  std::set<uint32_t> expectedDue;
  constexpr uint64_t Cutoff = 500;
  for(uint32_t i = 0; i < 5000; ++i) {
    const uint64_t due = rng() % 5000u;
    heap.push(due, i, i);
    if(due <= Cutoff)
      expectedDue.insert(i);
    }

  size_t earlyCount = 0;
  heap.forEachDue(0, 16, [&](const auto& e) {
    require(e.due == 0, "forEachDue(0) must only visit due==0");
    ++earlyCount;
    });

  // Unlimited visit must match exact set of all entries with due <= Cutoff.
  std::set<uint32_t> gotAll;
  heap.forEachDue(Cutoff, 10000, [&](const auto& e) {
    require(e.due <= Cutoff, "forEachDue visited entry with due > Cutoff");
    require(gotAll.insert(e.payload).second, "forEachDue visited duplicate entry");
    });
  require(gotAll == expectedDue, "forEachDue full set mismatch vs reference");

  // Limited visit must stop at exact limit and only emit due <= Cutoff.
  size_t limited = 0;
  heap.forEachDue(Cutoff, 16, [&](const auto& e) {
    require(e.due <= Cutoff, "limited forEachDue visited due > Cutoff");
    ++limited;
    });
  require(limited == std::min<size_t>(16, expectedDue.size()), "limited forEachDue count mismatch");
  }

void testFastAndZeroCopyRepeating() {
  WorldScheduler sched;
  struct State {
    WorldScheduler* sched = nullptr;
    WorldScheduler::Handle h{};
    int ticks = 0;
    uint64_t sum = 0;
    } st{&sched};

  auto onFast = [](void* ctx, void* arg0, uint64_t arg1) {
    auto* s = static_cast<State*>(ctx);
    ++s->ticks;
    s->sum += arg1 + reinterpret_cast<uintptr_t>(arg0);
    if(s->ticks==5)
      s->sched->cancel(s->h);
    };

  st.h = sched.scheduleAtFast(100, onFast, &st, reinterpret_cast<void*>(uintptr_t(10)), 7, 100);
  require(sched.active(st.h), "fast handle is active");
  for(uint64_t t=100; t<=800; t+=100)
    sched.advanceSim(t);
  require(st.ticks==5 && !sched.active(st.h), "fast repeating task fired 5 times then self-cancelled");
  require(st.sum==5*(10+7), "fast callback arguments preserved");

  // Large-capture (>32 B) repeating std::function moves out and restores without losing state.
  uint64_t a=1, b=2, c=3, d=4, e=5;
  int fnTicks = 0;
  WorldScheduler::Handle fh{};
  fh = sched.scheduleAt(1000, [&, a, b, c, d, e]() {
    ++fnTicks;
    require(a+b+c+d+e==15, "large capture preserved across move-out/restore");
    if(fnTicks==4)
      sched.cancel(fh);
    }, 50);
  for(uint64_t t=1000; t<=1300; t+=50)
    sched.advanceSim(t);
  require(fnTicks==4 && !sched.active(fh), "move-out/restore repeating std::function fired 4 times");

  // Game-time fast callback.
  int gtTicks = 0;
  auto onGt = [](void* ctx, void*, uint64_t arg1) {
    *static_cast<int*>(ctx) += int(arg1);
    };
  auto gh = sched.scheduleAtGameTimeFast(500, onGt, &gtTicks, nullptr, 3, 250);
  sched.advanceGameTime(1000);
  require(gtTicks==9 && sched.active(gh), "game-time fast repeating callback fired 3 times (500,750,1000)");
  sched.cancel(gh);
  require(!sched.active(gh), "game-time fast callback cancelled");
  }

} // namespace

int main() {
  try {
    testParityVsSet();
    testParityVsMultimap();
    testForEachDue();
    testWorldScheduler();
    testFastAndZeroCopyRepeating();
    benchmarkScale(100000, 100000);
    benchmarkScale(1000000, 100000);
    std::printf("Scheduler contracts passed\n");
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
    }
  }
