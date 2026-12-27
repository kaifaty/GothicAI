#  4B Architectural Step: Flat `Society::PlaceIndex` (without RB trees) and 2 Level affinity-aware `ResidentDistrict::PrepPool`

Date: 2026-12-03<br>
Basic committ: `0e88ca91b` (after PR #2005).

## 1. Task and context

Measurements on 1M residents (`million-at-120.md`):
1. **`Society::PlaceIndex` on RB trees:** when arriving at a busy location (for example 1 800 chair-waiting323 on the farm) `std::map<Slot, std::set<uint32_t>> waiters`, `std::unordered_map<uint32_t, std::vector<Slot>> waitingAt`, `std::unordered_map<uint32_t, std::set<uint32_t>> chosen` and `std::set<Slot> available` create thousands of nodes RB trees (`~48 Б/узел`) and individual heap vectors. When starting the background training `ResidentDistrict::scheduleRegion` (`Society::Sim simCopy = r.front->sim`) all this scattering of nodes is deeply copied right on the main stream.
2. ** `ResidentDistrict::PrepPool` competition for CPU and FIFO lock `bgWave`:**
   - V `million-at-120.md` (§"Window windows 1440p on Ryzen") window `quiet` showed `p99 9,31 мс` and a single surge in `78,95 мс` because `PrepPool` took `std::thread::hardware_concurrency()/2` (`8` streams on a 32 streaming host) even within the 4 streaming quota (`gq --threads 4` / cpuset), displacing the main stream of the game.
   - One FIFO-line `PrepPool` set up urgent step-by-step tasks `bgWave` behind hundreds of background tasks `PrepareLead` release `retired` timeline.

## 2. Solution and traps

1. ** `Society::PlaceIndex` without `std::map` and `std::set`:**
   - **`FlatSortedIds`** — block-sorted vector of chunks by 64 `uint32_t` (`maxVal + count + data[64]`): `O(1)` insert in monotonous arrival, `O(log N)` guaranteed for insertion/removal/search `lowerBoundExcept(cursor, except)`, even with the mass departure of 2 000+ waiting in an arbitrary order `~4,2 Б/ожидающий` (instead of `48 Б` RB node) and copying a single `memcpy` array of chunks.
   - **`SmallUintVec<N>`** (inline- 4 buffer of an element with automatic spill in `std::vector`) for `chosen[target]`, `waitingAt[npc]` and `waitersByTarget[target]` — 0 heap allocations for 99,9% locations and residents.
   - Pool of slots `waiterPool` + O(1) `available` (`std::vector<uint32_t>` with swap-remove via `availPos`) + O(1) `waitersByTarget` for `changedPlace`.
   - **Byte parity invariant:** `refill()` searches for `min(waiter >= cursor, waiter != except)` across all available slots (operation commutative and associative), `evict()` takes the minimum ID in `chosen[target]` (`front()` sorted `SmallUintVec`).  `Society::Sim` outputs (magazines, solutions, pictures) remain on **100% byte-identical**.
2. **2-level affinity-aware `ResidentDistrict::PrepPool`:**
   - On Linux, the number of available cores is read via `sched_getaffinity` (`CPU_COUNT`) with cgroup/taskset (`gq`) quotas, plus optional cores `JIVAT_SOCIETY_THREADS`;  `availCpus <= 6` leaves a minimum 2 core for the main stream and render (`availCpus - 2`), while `> 6` retains the previous ceiling `min(availCpus/2, 8)`.
   - Two task queues (`highQueue` and `lowQueue`): `bgWave`, clock rewinds and close deadlines (`due - now <= 60 с`) are coming  `submitHigh` and always run before the `PrepareLead` and background deletion `retired` (`submitLow`).

## 3. Acceptance criteria

- Autonomous contract `gothic-placeindex-contract` (0 game files) 20k fuzz-checking `FlatSortedIds` + `PlaceIndex` against the `std::map`/`std::set` standard and measurement time/Memory/Copying on Stress Scenarios 2 000 one-seat waiting analogue (of chair number323 farm-house).
- Full `gothic-society-core-contract` on game data (7 days, needs, teacher decisions, reservations/crowding /refill, pictures, interregional transitions).
- `gothic-scheduler-contract`, `gothic-mechanics-contract`, `gothic-modkit-status-contract`, `gothic-modkit-phase4-contract`, `gothic-modkit-v2-contract`, `engine-platform-link`, `engine-rpg-link`.
- **100% parity:** Mac `day30` (`2ffbfc2987d0ec49` / `05b2ec40e6a58e1d`)  24 h `dev-ubuntu` `npc-day-parity` (`5dcf93ad69210be0` / `7c700f8a7530de76`).
- `engine_layers.py` (`+0`), `debt.py`, `commit_identity.py`, `scripts/check.py run --all`.

## 4. Measurement results

### Stress Benchmark Chair No323 farm-house (`gothic-placeindex-contract`, Mac arm64)
`2 000` waiting one place x `200` copy `PlaceIndex` (copying modelling `Sim` with `PrepareLead`):

| Metric | The old one `std::map`/`std::set` + `unordered_map<vec>` | Flat `PlaceIndex` (`FlatSortedIds` + `waitingHead/waitLinks` + `SmallUintVec`) | Acceleration/win |
|---|---:|---:|---:|
| Insert 2 000 waiting | `0.18 ms` | **`0.08 ms`** | **2.25×** |
| 2 000 request `refill` (`lowerBoundExcept`) | `76.1 us` | **`45.1 us`** | **1.69×** |
| **200 copy `PlaceIndex`** (mainstream `scheduleRegion`) | **`21.13 ms`** (`105.7 us/регион`) | **`0.18 ms`** (`0.9 us/регион`) | **`114.62×`** |
|  2 000 Release of (Waiting increasing ID) | `0.11 ms` | **`0.08 ms`** | **1.38×** |
| Memory on 2 000 waiting | `~250 KiB` (`~128 Б/ожидающий`) | **`32.4 KiB`** (`16.6 Б/ожидающий`) | **~7.7× less RAM** |

### Contracts and Verifications (Mac arm64 + Linux GCC  `dev-ubuntu`)
- `gothic-placeindex-contract`: **PASS** (20k fuzz `FlatSortedIds` + 5k fuzz `SmallUintVec` + 12k fuzz `PlaceIndex`  `std::map`/`std::set` + stress benchmark).
- `gothic-society-core-contract` (full run on the data of the game `NEWWORLD.ZEN`): **PASS** — 7 of the day of the routine 7 of day with needs, 7 of day with teacher (`284 567` events, etc. `34 249` solutions, `1 328` `place_held`, `1 224` `place_released`, displacement `refill`, images, interregional transitions).
- `gothic-mechanics-contract` (`1.59 us/frame` on 100k NPC), `gothic-modkit-status-contract`, `engine-platform-link`, `engine-rpg-link`: **PASS**.
- `scripts/engine_layers.py check --base origin/main`: **0 new-layer** (`2 → 2`, rogue `3 → 3`).
- `scripts/debt.py check --base origin/main`: **PASS**.
- `scripts/check.py run --all`: **51 passed**.

### Simulation parity (100% byte)
- **Mac `day30`** (`NEWWORLD.ZEN`, lockstep):
  - `npc-day.csv`: `2ffbfc2987d0ec493e6a6d59a27dc2d46f9af08729440245a5f73a2f918553a1` (100% coincidence).
  - `npc-day-events.csv`: `05b2ec40e6a58e1d5b6c2f51eacf96c1e9c2f7d261978afeab89ab4757b4dd8b` (100% coincidence).
- **24 h `dev-ubuntu` `npc-day-parity`** (`NEWWORLD.ZEN`, Linux GCC, headless lockstep):
  - `npc-day.csv`: `5dcf93ad69210be012774146663b8a1aa95623f1c065268e108018d669984d7d` (100% coincidence).
  - `npc-day-events.csv`: `7c700f8a7530de76c83d19bea43d147da1abbb9d41141009677bb08cb86b53fb` (100% coincidence).
