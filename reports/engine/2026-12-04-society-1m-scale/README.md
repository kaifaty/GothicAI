# Scaling `ResidentDistrict` and `Society` to 1 million NPC  120 FPS

- **Date:** 2026-12-04
- **Branch:** `feat/society-1m-scale` (from `origin/main` = `5056ab870`, after PR #2033)
- **Productivity objective:** **1 000 000 individual NPC at 120 FPS (8,33 ms/frame)**, without apparent simplification to the player, `p99 ≤ 8,33 мс`, decrease peak RSS in the `PrepareLead` window and maintain 100 % beat parity of `Society::Sim` and `npc-day-parity`.
- **Check-in test bench:** only remote **Ryzen 3950X** and **`dev-ubuntu`** machines (without assemblies and runs on the MacBook).

---

## 1. Residual bottlenecks and benchmarks ( `million-at-120.md` and code audit)

 [million-at-120.md](../2026-11-27-mass-far-sim/million-at-120.md#windowed-1440p-on-ryzen-control-vs-1000500-additional-residents) on 500 regions (1 000 500 individual  7 residents with needs and teachers) have already been met:
- `Society::State = 153 Б/жителя`, `market-shift` `p99 = 7,69 мс`, `after-leave` `p99 = 6,37 мс`, `publish_ns = 0,250 мс`, `missed_deadlines = 0`.
- But there are 4 specific code bottlenecks left `Jivat/common/world/residentdistrict*.{h,cpp}`:

1. **The greedy spatial index `Timeline` (`residentdistrict_internal.h:253-445`):**
   - The `Timeline` constructor immediately selects `groupOf`/`prevInGroup`/`nextInGroup` and causes the `updateLocation(i)` for all 2 001 residents (`groups`, `groupByKey`, `cells`, `pathRoute` for footprint).
   - During `PrepareLead` (500 regions × up to 3 live `Timeline`: `front` + `out.first` + `out.second`) is built to **1 500 full-spatial indexes** (~100–200 MB of excess peak RAM),  `Timeline::advance()` mutates `unordered_map` `groupByKey`/`cells` on each `TravelStarted`/`Arrived`/`Teleported` in everyone 499 the player is far away, though miles away.
   - `collectMassArrivals()` reads `groups`, although depends only on `sim.s.arrive[i]` active slots (1 linear pass over `sim.s.place.size()` per ~2 µs).
2. **Linear bypass of `O(R)` of all regions in `recomputeNextWake()` and `advance()` (`residentdistrict.cpp:555-579, 684-816`):**
   - At each awakening and at each of the 125 frames, the `PrepareLead` (`pendingPrep=true`, `MaxPrepStartsPerTick=4`) main stream scans the entire `regions` (`500` iterations per frame).
3. **Simultaneous copying of `Society::Sim` on the main stream (`residentdistrict.cpp:548`):**
   - `scheduleRegion()` executes `Society::Sim simCopy = r.front->sim;` on the main `4×` game stream per frame during `PrepareLead`, creating `tick - subzones p99 = 1,523 мс` spikes in the `quiet` window and RSS `+1,50 ГиБ` (of which `+1,12 ГиБ` is a temporary gain over the starting ones `+410 МиБ`).
4. **Tail `farm-approach` (`p99 = 9,97 мс > 8,33 мс`) and `tick()` (`residentdistrict.cpp:1315-1412`):**
   - When approaching the hero (`bodies.size() < autoMaxBodies`) `tick()` rests on `syncBgWave()` on the main stream, if the near region has gone into the background wave;
   - `support()`  2 string searches `owner.findPoint(...)` for each group instead of O(1) cache `WayPoint*`;
   -  `routineShared == true` lists the residents of the shared clocks scanning the entire array `rows.clock` (`O(2000)`);
   - `MaxMaterializePerTick = 4`  4 complete `Npc` + Jolt + `startState` capsules in one 8,33 ms frame.

---

## 2. Architectural solution

1. **Lazy spatial index `Timeline` (`residentdistrict_internal.h`, `residentdistrict.cpp`):**
   - `Timeline` stores `bool spatialBuilt = false` and calculates the exact limiting rectangle `minCellX..maxCellZ` (c ±1 chank at `!spatialBuilt`) for one pass on `sim.s.place`/`dest` without allocations `groups`/`cells`/`groupByKey`.
   - `Timeline::advance()`  `!spatialBuilt` only extends `minCellX..maxCellZ` on motion events and does not cause any `updateLocation()`/`pathRoute()`.
   - `Timeline::collectMassArrivals()` considers mass arrivals directly over `sim.s.arrive` with the same activity predicate (100 % equivalence).
   - `Timeline::ensureSpatialIndex()` builds a full index only when the bbox region actually intersects with the `nearby()` or `tick()` query (with `nearby()` far away - 0 allocations, when approaching - the same bitwise `residents`, `tested_groups`, `nearest`).
2. **Three piles of `IndexedDeadlineHeap` terms for regions (`residentdistrict.h`, `residentdistrict.cpp`, `_travel.cpp`, `_combat.cpp`):**
   - `regionEventHeap`, `regionPublishHeap` and `regionTriggerHeap` with intrusive 4-byte handle on `Region`.
   - `syncRegionHeaps(Region&)` / `syncRegionEventHeap(Region&)` renewal of the region `O(log R)`; `recomputeNextWake()` (`const` with `mutable nextWake`) becomes `O(1)` and is also called after `syncBgWave()`/`waitRegionFront()`/`waitAllPrepCopies()`.
   - `advance(now)` it only bypasses the ensuing regions through `forEachDue(...)` (`O(k log R)`), dividing the synchronous limits (`MaxSyncPrepStartsPerTick = 8`, with `regionHasBody || regionNearHero || dueEvent`) and asynchronous (`MaxAsyncPrepStartsPerTick = 64`) launches `PrepareLead` and without giving up waiting to start `PrepareLead` regions `bgWave`.
   - Parallel fast-forward at a major clock surge (`now > lastAdvanceNow + 600`) resets the lazy spatial index (`clearSpatialIndex()`) before scrolling and recalculates the exact boundaries (`recomputeBounds()`).
3. **Asynchronous copying of `Society::Sim` to `PrepPool` + cropping of peak buffers (`residentdistrict.cpp`):**
   - In `scheduleRegion()` for far regions without active bodies (`regions.size() > 1 && !spare && !regionHasBody(r) && !regionNearHero(*r)`), copying `srcFront->sim` is performed first step on the `PrepPool` worker with an immediate `prepCopyReady` (RAII-guard in case of exclusion).
   - `waitRegionFront(Region&)` ensures that both `bgWave` and `prepCopyReady` are completed before any mutation/deletion `r.front`; `pollBgWave()` removes finished `inPrepCopy` without blocking.
   - After `advance`, `runPrep` is undercut  `events`/`batch`/`choices` temporary buffers in `out.first` and `out.second`.
4. **Smooth materialization and O(1) caches in `tick()` (`residentdistrict_internal.h`, `residentdistrict.cpp`):**
   - `WorldTemplate::wayPoints` (`std::vector<const WayPoint*>` by `pointId`) → O(1) `support()`.
   - `WorldTemplate::clockRowsOffset`/`clockRowsIds` (CSR) → O(k) listing common.
   -  `heroMinCellX..heroMaxCellZ` Tracking eliminates regions close to the hero from `bgWave` (0 `syncBgWave()` locks on the approach).
   - `MaxMaterializePerTick = 2` (8 bodies materialize beyond 4 frame = 33 ms at 120 FPS, half the peak per frame).

---

## 3. Measured results ( `dev-ubuntu` + Ryzen, 0 builds on the Mac)

###  `society-npc-district-ladder` ladder on `dev-ubuntu` (headless lockstep, teacher + 7 needs + `bodies=8`)

| Scope | Regions | `publish_ns` (`23:00:20`, `main` → branch) | `max_advance_ns` | `index_bytes` (starting after `23:00`, the farm) | `peak_rss_bytes` (`main` → branch) | Delta Peak RSS | `active_bodies` | `near_farm` resident |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **10k** (10 005) | 5 | `20 мкс → 9,6 мкс` (**−52%**) | `0,20 мс` (`miss=0`) | `1,09 → 0,08 → 0,25 МиБ` | `756,3 → 586,3 МиБ` | **−170,0 MiB (−22,5%)** | `0 → 8 → 0` | `9 849` |
| **100k** (100 050) | 50 | `80 мкс → 31,2 мкс` (**−61%**) | `0,95 мс` (`miss=0`) | `10,88 → 0,68 → 2,53 МиБ` | `927,0 → 688,9 МиБ` | **−238,1 MiB (−25,7%)** | `0 → 8 → 0` | `98 477` |
| **1M** (1 000 500) | 500 | `250 мкс → 268,3 мкс` (`wait=0`, `ready=True`, `1 001 614` pops) | `5,24 с`* | `108,75 → 7,00 → 25,29 МиБ` (**−93,6%**) | `2 253 → 1 662,0 МиБ` | **−591,0 MiB (−26,2%)** | `0 → 8 → 0` | `984 771` |

\* In screenless lockstep on `dev-ubuntu` (`6 vCPU`, `4` stream `PrepPool`) 651 step `wait 21500` flying in `4,3×` faster than real time (`4,75 с` instead of `20,7 с`), therefore, the background does not have time to complete the preparation of `500 × 2` shifts until the moment of the `23:00:00` in lockstep (with real `PrepareLead = 20,7 с` on 120 FPS stockpile >12 s). Sustainable RSS on 1 000 500 residents  `1 653,6 МиБ` (`+1 067 МиБ` over `10k`. `~1,12 КиБ/жителя` with allocator queues, buffers and arenas).

### Contracts and subsistence parity (Ryzen + `dev-ubuntu`)

- **Daily `npc-day-parity` (24 hours per day `dev-ubuntu`):** 100 % bitwise matching (`cmp` exit 0) by `npc-day.csv` (`304 318` strings `70 509 892` B) and `npc-day-events.csv` (`12 265` strings, `912 519` B).
- **C++- Ryzen (`Gothic2Notr` + `engine-rpg-link` + contracts):**
  - `gothic-workers-test`: PASS (9/9)
  - `gothic-placeindex-contract`: PASS (`220,53×` copying)
  - `gothic-scheduler-contract`: PASS (`9,17×`  `2,29×` is less than RAM on 1M timers; corrected `-Werror=conversion` to Linux GCC)
  - `gothic-mechanics-contract`: PASS (`1,72 мкс/кадр` on 100k NPC)
  - `gothic-society-core-contract`: PASS (7 days + needs + teacher)
- **The repository guards:** `engine_layers.py` (`+0`), `debt.py check --base origin/main` (PASS), `check.py plan` (0 selected Python tests).
