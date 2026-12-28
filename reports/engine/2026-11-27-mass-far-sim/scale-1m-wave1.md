# Scaling to 1 million NPC at 120 FPS  1 (`perf/scale-1m-wave1`)

- **Date:** 2026-12-05
- **Branch:** `perf/scale-1m-wave1` (from `origin/main` = `91e0968b5`, after CPU Wave 11 / PR #2049)
- **Productivity objective:** **1 000 000 individual NPC with respect to 120 FPS (`8,33 мс/кадр`)**, without any apparent simplifications to the player and at **100 % bit-parity** (`gothic-society-core-contract` per 7 day + daily `npc-day-parity`).

---

## 1. Basic measurements before editing (`91e0968b5`)

### 1.1. Single-threaded core `Society` (`gothic-society-core-contract`, Mac M1 Pro)

- `needs` without solutions (1 053 NPC, 1 day): **2,50 ms** median (`5,75 M events/s`)
- `needs + teacher` (`3 582`  `34 024` of events:) **130,34 ms** median (`169,56 мс` cold; 7 day-day `1,469 с` = `209,79 мс/сутки`)
- **The price of one teacher's decision:** `(130,34 − 2,50) / 3 582` ≈ **35,7 μx/decision** — **98,1 %**  CPU of the decision-making core goes into the decision-making cycle.
- Composition of goals in the world (`data/society/config.json`, `travel_limit_min = 60` ≈ 280 m): **3 684 from 4 884 (75,4 %)** goals - non-`Listed` types (`pee_outdoors = 1 647`, `sleep_ground = 1 647`, `eat_home = 390`).

### 1.2. The 1M (`society-npc-district-ladder`, `dev-ubuntu`, 500 regions = 1 000 500 individually NPC, teacher + 7 needs + `bodies=8`)

| Scenario point | `state_bytes` | `queue_bytes` | `index_bytes` | `batch_bytes` | `rss_bytes` | `peak_rss` | `publish_ns` | `worker_batch_ns` | `wait_ns` / `miss` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| `start` (`t=33`) | 155,71 MiB | 91,62 MiB | 0,00 MiB | 0,00 MiB | 808,1 MiB | 808,1 MiB | — | — | 0 / 0 |
| `far_idle` (`t=3033`) | 155,71 MiB | 91,62 MiB | **108,75 MiB** | 0,00 MiB | 905,4 MiB | 905,4 MiB | — | — | 0 / 0 |
| `23:00:00` (`t=24533`) | 153,96 MiB | 157,34 MiB | 7,00 MiB | 1,99 MiB | **1 721,6 MiB** | 1 721,6 MiB | **6 403,45 ms** | 46,55 ms | **1 976,26 ms / 1** |
| `23:00:20` (`t=26533`) | 155,66 MiB | **237,61 MiB** | 8,50 MiB | 1,47 MiB | **1 721,9 MiB** | 1 721,9 MiB | 766,1 µs | **197,73 ms** | 0 / 1 |
| `near_farm` (`t=36533`) | 155,66 MiB | 237,63 MiB | 25,29 MiB | 2,13 MiB | 1 724,4 MiB | 1 724,4 MiB | 766,1 µs | 197,73 ms | 0 / 1 |
| `after_leave` (`t=41533`) | 155,66 MiB | **237,64 MiB** | 25,29 MiB | 2,21 MiB | **1 726,0 MiB** | **1 726,0 MiB** | 766,1 µs | 197,73 ms | 0 / 1 |

---

## 2. Root causes (by code)

1. **Double complete linear circumvention of `Nearby::at(g)` in `buildRow()` (`Jivat/common/society/decide.cpp:572-609, 664-673`):**
   - Primary `travel_limit_min = 60` list `Nearby::at(g)` it contains thousands of goals, of which >75 % — `pee_outdoors` and `sleep_ground`.
   - `buildRow()` linearly scans the entire menu list (even when almost all the views are already saturated) and then scans the entire `Nearby::at(home)` again to calculate `Option::back` (if there is even one option outside of `reach`, the cycle goes all the way to the end of the list).
   - Each element is called `guildMay` (`std::binary_search`) and `fillsCritical` (7 cycle needs).
2. **Triple `forecast()` call, repeat `needDecay()` (`seedUnit` splitmix64) and copy 2,43 MiB `DecisionBatch` (`decide.cpp:624, 861, 1041, 1063, 1172, 1211`):**
   - `forecast()` it is called three times per solution (`buildRow`, `buildBatch`, `teacherScores`), and in `onSegment()` it is called even when `s.forecastFor[npc]` is already equal to the same solution `run.begin`.
   - `teacherScores()` recalculates `needDecay()` within the 32 iterative cycle of `duration()` (up to 224 of the excess `splitmix64`  NPC) and `needRate()` for `routineState` unchanged, using 5 `thread_local std::vector<double>` instead of stack `double[8]`.
   - `buildBatch()` makes a deep copy of `out = b` (`~2,43 МиБ` to = `1,21 ГиБ` region on 1M),  `applyChoices()` immediately releases `b`; `Timeline` keeps its own duplicate `DecisionBatch batch`.
   -  `sim.cpp:emit()` `crossings()` + `segment()` + `scheduleNeed()` count `needDecay()` three times (21 `splitmix64` instead 7).
3. **Bloating `State::queue` queue with dead tombstone records (`sim.cpp:531, 721`):**
   - The substituted events `Need`/`Body`/`Activity`/`Recheck` remain in `s.queue`, swelling `queue_bytes` with `91,6 МиБ` up to **`237,6 МиБ`** (more than the whole `State = 155,7 МиБ`) and tripling the peak during `PrepareLead` (`front + out.first + out.second`).
4. **False positives coarse AABB `minCellX..maxCellZ` and arena retention glibc (`residentdistrict_internal.h`, `residentdistrict.cpp`):**
   - In `far_idle` near the Xardas Tower, the AABB of all 2 001 residents of `farm.json` covers the entire island  `ensureSpatialIndex()` in all 500 regions (`index_bytes = 108,75 МиБ` at 0 found inhabitants).
   - After 1 000 is released, `Timeline` is dynamic in `PrepPool` streams `M_MMAP_THRESHOLD` glibc leaves free buffers in workmen's arenas (`steady RSS = 1 726 МиБ`).

---

## 3. Optimization plan (100 % bit equivalence, 0 visible simplifications)

1. **`NearbyIndex` (primary CSR slice via `kind` + O(1) hash table `point -> min cm`)**  `Nearby` and `SharedCaches`, plus pre-calculated `World::stateFillMask` (1 byte/state) and `guildMay` bitmask:
   -  `buildRow()` scans only the prefixes required each of the 32 species (`<= 4` allowed / `<= 2` closed for `Listed`, `<= 1` for`Listed`) sorted `~30–70` candidate-based `rank` (and accurate fallback rare `offset > 0 && reach < 2*offset`).
   -  `Option::back` — `O(count)` O(1) search for `pointCm` instead of scanning thousands of items.
2. ** `forecast()` deduplication, `teacherScores()` stack with `decay`/`routineRate`, early output of `onSegment()`, combining `decay` into `sim.cpp:emit()`, and in-place `advanceToMenuInPlace()` without copying `DecisionBatch`.**
3. **Deterministic compaction `State::queue` + `Society::reserveQueue()`:**
   - Deterministic removal of dead tombstone in `Society::detail::push` at `s.queue.size() == limit || s.queue.size() == limit * 2` (`limit = max(64, (needSince.empty() ? 3 : !mode.empty() ? 6 : 4) * n)`) equivalent increase in `s.processed` (keeps `s.seq - s.processed == s.queue.size()` and bit parity of saves).
   - A challenge `Society::reserveQueue(sim)` constructor `Timeline` (after copying `Sim` in `scheduleRegion`) excludes 2× overisolation of the `s.queue` vector at the first `push`.
4. **Precise `32×32` bitmap of chunks `cellMask` + asynchronous `malloc_trim(0)`:**
   - 128- 2D-bit byte map of `x, z ∈ [-16..15]` (`0` hash collisions for the whole of Khorinis) in `Timeline`/`Region`.
   - Asynchronous `malloc_trim(0)` (Linux glibc) in `retired` (`retired.size() >= 32`) release problem returns  `PrepPool` workbook pages to the operating system without loading the main stream.
5. **Specialization `teacherScoresImpl<7>` + `std::countr_zero(stateFillMask)` (round 2):**
   - Inline `aheadDriveN`, `afterRoutineWalk` takeaway at `r0.travel <= d.horizon`, `(lastSpan, lastRBase)` cache on line options, bit brutes only filled  `durationWith` needs and `N = 7` (static specialization full placement in registers without loss of accuracy IEEE-754).

---

## 4. Measured results

### 4.1. Single-threaded core `Society` (`gothic-society-core-contract`, Mac M1 Pro)

| Metric | Base (`91e0968b5`) | `perf/scale-1m-wave1` | Change of change |
|---|---:|---:|---:|
| `speed with needs` (1 053 NPC, day-night) | `2,50 мс` (`5,75 M ev/s`) | **`1,88 мс`** (`7,66 M ev/s`) | **−24,8 % (1,33×)** |
| `speed with the teacher` (cold-cache) | `169,56 мс` | **`118,82 мс`** | **−29,9 % (1,43×)** |
| **`speed with the teacher` (median, on. `encode()`)** | `130,34 мс` | **`31,06 мс`** | **−76,2 % (4,20×)** |
| **7 day-day `gothic-society-day --policy teacher`** | `1,469 с` (`209,79 мс/сут`) | **`0,465 с`** (`66,36 мс/сут`) | **−68,3 % (3,16×)** |
| Binary parity of journals (1 Sut / 7 Sut) | `817 551 Б` / `6 830 583 Б` | **`817 551 Б` / `6 830 583 Б`** | **100 % coincidence** |

### 4.2. Screenless staircase 10k / 100k / 1M (`society-npc-district-ladder`, `dev-ubuntu`, Teacher + 7 Needs + `bodies=8`)

| Step | Regions | Time to run | `state_bytes` | `queue_bytes` | `publish_ns` (`23:00:20`) | `worker_batch_ns` (`23:00:20`) | `max_advance_ns` | `steady RSS` (`after_leave`) | `peak RSS` | Bodies |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| **10k** (10 005) | 5 | `6 с` | `1,54 МиБ` | `0,92 МиБ` | `10,3 мкс` | `70,64 мс` | **`0,08 мс`** (`miss=0`) | `598,5 МиБ` | `598,5 МиБ` | `0→8→0` |
| **100k** (100 050) | 50 | `7 с` | `15,55 МиБ` | `9,17 МиБ` | `33,0 мкс` | `103,48 мс` | **`0,17 мс`** (`miss=0`) | `625,6 МиБ` | `680,6 МиБ` | `0→8→0` |
| **1M base** (`91e0968b5`) | 500 | `26 с` | `155,66 МиБ` | `237,64 МиБ` | `766,1 мкс` | `197,73 мс` | `6 403,45 мс` (`wait 1,98 с`) | `1 726,0 МиБ` | `1 726,0 МиБ` | `0→8→0` |
| **1M Wave 1** | **500** | **`15 с` (−42,3 %)** | `155,66 МиБ` | **`91,66 МиБ` (−61,4 %)** | **`341,8 мкс` (−55,4 %)** | **`109,63 мс` (−44,6 %)** | **`2 840,26 мс` (−55,6 %, `wait 0,93 с`)** | **`907,5 МиБ` (−818,5 MiB / −47,4 %)** | **`1 537,2 МиБ` (−188,8 MiB)** | **`0→8→0`** |

- Linear gains in the RSS process Linux from `10k` to `1M`: `+309,0 МиБ` on `+990 495` of = **`~327 байт/жителя`** Individual Residents (together with queues, `PlaceIndex`, spatial index and allocator;  `23:00:20` — `881,0 МиБ` / `−840,9 МиБ` to base).

### 4.3. Contracts, parity and repository guards

- **7 C++-contract (Mac):** `gothic-society-core-contract`, `gothic-placeindex-contract`, `gothic-scheduler-contract`, `gothic-mechanics-contract`, `gothic-physics-contract`, `gothic-render-rig-test`, `gothic-instance-storage-contract`, plus `engine-platform-link`, `engine-rpg-link` — **everything PASS**.
- **24-clockwork `npc-day-parity` (`dev-ubuntu`, `199 с`):** **100 % bit-matching (`cmp` exit 0)**  `npc-day.csv` and `npc-day-events.csv` with reference `.bench/npc-day-parity-20261204-101958/`.
- **Guards:** `engine_layers.py` (`+0`), `debt.py check --base origin/main` (PASS), `check.py plan` (`0` selected Python tests).
