# Scaling to 1 million NPC at 120 FPS  4 (`perf/scale-1m-wave4`)

- **Date:** 2026-12-06
- **Branch:** `perf/scale-1m-wave4` ( `origin/main` = `88180d5ea`, after which the Scale 1M Wave 3 / PR #2066)
- **Productivity objective:** **1 000 000 individual NPC with respect to 120 FPS (`8,33 мс/кадр`)**, 0  100 % bit parity of `Society` (7 days) and `npc-day-parity` (24 hours) and the closing of the debt #2065 (pair 1440p +1M check-up `ryzen-win`).

---

## 1. The Empirical Discussion of Bottlenecks After Wave 3

Profiling of one region (`farm-4a9c6e45.json`, `2 001` resident) and parsing `frameprofile.csv` from Wave 3 revealed five accurate sources of excess memory and delays:

1. ** `Society::Pending` (`16 Б/запись`, `91,66 МиБ` steady / `183,3 МиБ` peak at 1 million):**
   - The structure of `Pending` contained `SimTime time (4 Б) + Seq seq (4 Б) + uint32_t npc (4 Б) + Kind kind (1 Б) + 3 Б padding = 16 Б`.
   - On the `23:00:20` mass shift, the live queue reaches `10 005` records (`5,00 × N`), so the `6 × N` compactification threshold cannot be reduced but a package of `npc` (`29` bit up to `536 млн` NPC per region) and `kind` (`3` bit `0..6`) one-way `uint32_t npcKind` squeeze `Pending` with `16 Б` up to **`12 Б`** (`−25 %`).
2. **Eight large-scale activities selected in `Society::State` (`24 Б/жителя`, `−17,2 МиБ` steady / `−34,5 МиБ` peak):**
   -  `Mode::Chosen` has only `3,8–10,8 %` residents (`77/2001` in `22:55`, `126/2001` in `23:00:20`, `216/2001` in 08:00 next day); for the remaining `~90 %` all 8 arrays of `actType`, `actKind`, `actPoint`, `actObject`, `actBegin`, `actMin`, `actEnd`, `actFinish` store empty default values.
3. **Holding the dead capacity of waiting buffers in `PlaceIndex` (`46–63 КиБ`/region):**
   -  `PlaceIndex::removeWaiter()` was caused by `waiterBySlot` during devastation `.clear()` without `capacity` release on `waitingHead`, `waitLinks`, `freeWaitLinks` and `waiterPool`, keeping `~38,7 КиБ` dead buffers in each region after seating (`23:00:20`).
4. **Reassessing the same NPC in `ActionFailed::Taken` conflicts in one second (`23:00:20`):**
   -  `23:00:20` builds and scores `8 194` strings per `17` batch total for `1 918` unique NPC (`76,6 %` lines - repeated attempts `ActionFailed::Taken` same second without change `needLevel`, `needState`, `entry` or `hold`).
   - In addition, within the same menu, several objects of the same type on the same `(travel, back)` calculated bitwise identical `baseScore`.
5. **Cold spike `4,10 мс` on first arrival on farm (`row=1037` in the first time Wave 3):**
   - `ResidentDistrict::tick()`  3 in step caused `support()` → `owner.groundProfile()` (Jolt series) for all `~150` groups of the region within the radius of `MaterializeRadius` until the nearest `autoMaxBodies` bodies are selected, although `d² = horiz + dy² ≥ horiz`.

---

## 2. Implemented optimizations (0 visible simplifications, 100 % bit parity)

1. **Compact `Society::Pending` (`16 Б → 12 Б`, `static_assert(sizeof(Pending) == 12)`):**
   - `Jivat/common/society/{society.h,sim.cpp,snapshot.cpp}`, `Jivat/tests/society_core_contract.cpp`: `npc` (`29` bit) + `kind` (`3` bit) in `uint32_t npcKind` with methods `Pending::make()`, `npc()`, `kind()`.  V1/V2/V3 binary checkpoint format in `snapshot.cpp` saved unchanged.
2. **A sparse pool `ChosenActivity` (`24 Б`, `static_assert(sizeof(ChosenActivity) == 24)`):**
   - `Jivat/common/society/{society.h,decide.cpp,sim.cpp,placeindex.cpp,snapshot.cpp,journal.cpp,encode.cpp}`, `Jivat/common/world/{residentdistrict.cpp,residentdistrict_combat.cpp}`, `Jivat/tests/society_core_contract.cpp`: 8  `act*` replaced by `std::vector<uint32_t> actSlot` (`NoActSlot`) + sparse pool `chosenActs` / `freeActSlots` with backwards compatibility of V1/V2/V3 serialization and update `stateArrayBytes()`. Removed `7` allocations of `std::vector` per region (`−3 500` allocations per copy `PrepareLead`).
3. **Release of unused buffers `PlaceIndex::trim()`:**
   - `Jivat/common/society/{society.h,placeindex.cpp}`, `Jivat/common/world/residentdistrict_internal.h`:  `waiterBySlot` releases `capacity` via `swap` with empty container (bypassing `initializer_list` behavior `= {}` in `libc++`), with empty - presses `waitingHead`/`freeWaitLinks`. On `23:00:20` size `PlaceIndex` fall off `46,2–63,4 КиБ` up to **`7,68 КиБ`** (`−83..88 %`). Evoked from `Timeline::trimTemporaryBuffers()`.
4. **Transient `SameSecondCache` + stack deduplication of teacher grades + early omission of occupied places:**
   - `Jivat/common/society/{society.h,decide.cpp,sim.cpp,snapshot.cpp}`, `Jivat/common/world/residentdistrict_internal.h`:
     - Replaced `BatchRowCache` on `SameSecondCache` with `O(touched)` cleaning, checking of invariants (`needSince`, `needState`, `entry`, `flags`, `held`, `r0State`, `r0Travel`),  `8` `ScoreItem` (`kind, state, travel, back → double baseScore`), empty copy designer (`0 Б` copy-in `PrepareLead`) and complete release in `trimTemporaryBuffers()` (`0 Б` in steady state).
     - Reuses `now`/`decay`/`under`/`forecastRun`  `buildRow()` and `routineRate`/`afterWalk`/`base`/`baseScore`  `teacher()` between repeat `ActionFailed::Taken` batches of one second; maintains const security `teacherScores(const Sim&, ...)`.
     -  `scanKind` (`KindAt::Listed`) has moved `use >= cap && closed >= ClosedPerKind` check before reading `targetAccessFast`.
     - In the measurement of one region on Mac (`farm-4a9c6e45.json`, ) `23:00:20` accelerated from `23,74 мс` to **`16,70–18,23 мс`** (`teach`: `11,46 → 6,87–7,07 мс`), copying `Sim` on `22:55` c `0,068 мс` up to **`0,039 мс`** (`−43 %`).
5. ** `horiz` -ordered early output before `support()` in `ResidentDistrict::tick()`:**
   - `Jivat/common/world/residentdistrict.cpp`: groups within `MaterializeRadius` are sorted by horizontal distance `horiz` (without `support()`), threshold maintained `worstCandDist2` for `targetCands = max(autoMaxBodies * 2, 16)` the next candidates are being selected and `break` strictly `hg.horiz > worstCandDist2`. Mathematically guarantees bitwise identical top-`targetCands` (including tie-break over `globalId`), avoiding `~130+` cold `groundProfile()` rakes on first arrival.

---

## 3. Final measurements (before/after)

### 3.1. The stairs 10k / 100k / 1M on `dev-ubuntu` (`society-npc-district-ladder`, teacher + 7 needs + `bodies=8` base `4a9c6e45`)

| Scale/run | `state_bytes` | `queue_bytes` | `peak_rss` | `steady_rss` (`after_leave`) | Slope `steady_rss` | `23:00:20` `max_advance_ns` (`wait_ns`) | `row=1037` `pre_wl` (farm-flight) |
|---|---:|---:|---:|---:|---:|---:|---:|
| Base `1M` (`91e0968b5`) | — | — | `1 726,0 МиБ` | `1 726,0 МиБ` | — | `4 427,19 мс` | — |
| Wave 2 `1M` (`e3f00a119`) | `155,7 МиБ` | `91,7 МиБ` | `1 257,4 МиБ` | `898,5 МиБ` | `317,8 Б/жит.` | `15,99 мс` (`15,48`) | — |
| Wave 3 `1M` (`ecfdc0d4f`) | `155,7 МиБ` | `91,7 МиБ` | `1 173,9 МиБ` | `894,5 МиБ` | `315,9 Б/жит.` | `18,42 мс` (`17,96`) | `4,10 мс` (frame `9,15 мс`) |
| **Wave 4 `1M`** | **`138,5 МиБ`** (`−17,2`) | **`68,8 МиБ`** (`−22,9`) | **`1 108,4 МиБ`** (`−65,5`) | **`886,0 МиБ`** (`−8,5`) | **`278,8 Б/жит.`** (`−37,1`) | **`12,33 мс`** (`11,76`, `−33 %`) | **`1,14 мс`** (**3,6×**, frame **`7,23 мс`**) |
| Wave 4 `100k` | `13,8 МиБ` | `6,9 МиБ` | `672,5 МиБ` | `650,2 МиБ` | — | `0,05 мс` (`0,00`) | — |
| Wave 4 `10k` | `1,4 МиБ` | `0,7 МиБ` | `622,6 МиБ` | `622,6 МиБ` | — | `0,01 мс` (`0,00`) | — |

- Net slope of `state + queue` (`10k → 1M`): **`217,2 Б/жителя`** (`−42,1 Б/жителя` to Wave 3).
- Functional parity `near_farm`: `residents=984 771`, `tested_groups=77 057`, `nearest=94980`, `active_bodies: 0 → 8 → 0`, `native_npcs: 1053 → 1061 → 1053` — **100 % coincidence Wave 3**.

### 3.2. Steamed window 1440p +1M on `ryzen-win` (`society-npc-1m-windowed`, Windows 11, RTX 3080, `2560×1440`, `bodies=8`, `4a9c6e45` base, closes #2065)

Double run conditions: identical build `Gothic2Notr.exe` (`MSVC 19.50 + Ninja`, `RelWithDebInfo`, `JIVAT_ENABLE_FRAME_PROFILE=ON`, `JIVAT_ENABLE_APP_CADENCE=ON`), stock content (`JIVAT_CONTENT=`), `2560×1440`, full effects (`RT + GI + VSM + TAA + волосы`), 120 Hz VSync, sequentially `control` (0 logical) `+1M` (`1 000 500` logical inhabitants in `500` regions, `JIVAT_SOCIETY_DISTRICT_BODIES=8`).

| Window (`society-npc-1m-windowed`) | Mode | Footage | FPS | Active CPU `mean / p99 / max` | `tick` `mean / p99` | `world_logic` `p99` | GPU `mean / p99` |
|---|---|---:|---:|---:|---:|---:|---:|
| `society-1m/quiet` | `control` | `720` | `120,0` | `4,98 / 5,67 / 6,27 мс` | `1,50 / 1,95 мс` | `1,52 мс` | `2,80 / 3,17 мс` |
| `society-1m/quiet` | **`+1M`** | `720` | **`120,0`** | **`5,07 / 5,81 / 6,36 мс`** (`+0,14` p99) | `1,57 / 2,09 мс` | `1,55 мс` | `2,81 / 3,18 мс` |
| `society-1m/market-shift` (`23:00:20`) | `control` | `1 200` | `120,0` | `4,86 / 6,25 / 15,96 мс` | `1,61 / 2,56 мс` | `1,95 мс` | `2,82 / 3,16 мс` |
| `society-1m/market-shift` (`23:00:20`) | **`+1M`** | `1 200` | **`120,0`** | **`4,93 / 6,17 / 13,24 мс`** (`−0,08` p99) | `1,66 / 2,68 мс` | `2,01 мс` | `2,79 / 3,12 мс` |
| `society-1m/farm-approach` (`bodies 0→8`, 180°) | `control` | `965` | `120,0` | `5,54 / 7,29 / 14,97 мс` | `1,83 / 2,66 мс` | `1,92 мс` | `3,26 / 3,70 мс` |
| `society-1m/farm-approach` (`bodies 0→8`, 180°) | **`+1M`** | `965` | **`120,0`** | **`5,79 / 7,59 / 16,63 мс`** (`+0,30` p99) | `2,00 / 2,95 мс` | `2,01 мс` | `3,30 / 3,72 мс` |
| `society-1m/after-leave` (`bodies 8→0`) | `control` | `721` | `120,0` | `4,93 / 5,51 / 7,34 мс` | `1,47 / 1,82 мс` | `1,40 мс` | `2,90 / 3,30 мс` |
| `society-1m/after-leave` (`bodies 8→0`) | **`+1M`** | `721` | **`120,0`** | **`4,99 / 5,88 / 7,69 мс`** (`+0,37` p99) | `1,52 / 2,00 мс` | `1,46 мс` | `2,87 / 3,17 мс` |

 `+1M` scores on `ryzen-win` (`1440p`, RTX 3080):
- **All 4 windows: exactly `120,0 FPS`, active CPU `p99 = 5,81–7,59 мс ≤ 8,33 мс`**, GPU `p99 = 3,12–3,72 мс` (zero-degradation GPU).
- **Mass transition `23:00:20` (`last_due = 82820`):** `prepared = true`, `ready_at_due = true`, **`wait_ns = 0` (`total_wait_ns = 0`)**, **`missed_deadlines = 0`**, blank **`0,47 мс`**, `max_advance_ns = 1,85 мс`, `worker_ns = 105,9 мс`.
- **Materialization and memory:** `active_bodies: 0 → 8 → 0`, `materialized = 8`, `dematerialized = 8`, `native_npcs: 1053 → 1061 → 1053`, `state_bytes = 138,6 МиБ`, `queue_bytes = 68,8 МиБ`, `index_bytes = 0,75 МиБ` (it is built only for the farm area); Windows `PeakWorkingSet64`: `1 861,3 МиБ` (`control`) → `2 391,4 МиБ` (`+1M`, delta `+530,1 МиБ` with double buffer `PrepareLead`).
- Note on Windows-assembly booth: on Windows to enable `JIVAT_ENABLE_FRAME_PROFILE=ON` locally in the test environment used a compatibility patch MSVC open-minded PR #2063, static `Tempest` linking and `FrameProfile::flush()` call to `setGame(nullptr)` (the Wave 4 branch does not include these temporary poster edits).

---

## 4. Parity and contract checks

- All right 7 C++-contracts on Mac (`gothic-society-core-contract`, `gothic-placeindex-contract`, `gothic-scheduler-contract`, `gothic-mechanics-contract`, `gothic-physics-contract`, `gothic-render-rig-test`, `gothic-instance-storage-contract`) + `gothic-society-day`, `engine-platform-link`, `engine-rpg-link`, `Gothic2Notr`: **PASS** (`0` compiler warnings).
  - Teacher's logs in `gothic-society-core-contract`: 1 Sut `817 551 Б` (`34 024` Events) 7 Suite `6 830 583 Б` (`284 567` Events) — **100 % casually**.
- `python3 scripts/check.py run`: **PASS** (`21 passed`).
- `python3 scripts/engine_layers.py` and `python3 scripts/debt.py check --base origin/main`: **PASS**.
- **24-clockwork `npc-day-parity`** on `dev-ubuntu` (`.bench/scale-1m-wave4-parity` vs `.bench/npc-day-parity-20261204-101958`):
  - `npc-day.csv` (`70 509 892 Б`): **`cmp` exit 0** (100 % casually).
  - `npc-day-events.csv` (`912 519 Б`): **`cmp` exit 0** (100 % casually).
- Local artifacts of measurement: `.bench/scale-1m-wave4-ladder-{10k,100k,1m}/`, `.bench/scale-1m-wave4-parity/`, `.bench/scale-1m-wave4-ryzen-win-{control,1m}/`.
