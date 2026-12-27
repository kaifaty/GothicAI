# Scaling to 1 million NPC at 120 FPS  2 (`perf/scale-1m-wave2`)

- **Date:** 2026-12-05
- **Branch:** `perf/scale-1m-wave2` (from `origin/main` = `ed3cb1a0b`, after Scale 1M Wave 1 / PR #2051)
- **Productivity objective:** **1 000 000 individual NPC with respect to 120 FPS (`8,33 мс/кадр`)**, 0  100 % bit parity of `Society` (7 days) and `npc-day-parity` (24 hours).

---

## 1. Basic measurements and bottlenecks after Wave 1 (`ed3cb1a0b`)

After Wave 1 (PR #2051) on `dev-ubuntu` (`society-npc-district-ladder`, 1 000 500 NPC, teacher + 7 needs + `bodies=8`):
- The established RSS dropped from `1 726,0` to **`907,5 МиБ`** (`~327 Б/жителя` over `10k`), `queue_bytes` c `237,64` up to **`91,66 МиБ`**, runtime - c `26` up to **`15 с`**.
- **There are three main bottlenecks left:**
  1. **Triple copy of 1M residents in `PrepareLead` and lock `23:00:00` (`peak_rss = 1 537,2 МиБ`, `max_advance_ns = 2 840,26 мс`, `wait = 931,79 мс`, `miss = 1`):**
     - `computeShifts()` ([residentdistrict.cpp](../../../Jivat/common/world/residentdistrict.cpp))  `shifts` does not include `Begin` (`routines.end * 60 + StartDelay`, `23:00:20`, heavy decisions,)but also `timelineMinute * 60` (`23:00:00`,  `onRoutineChange` in **0,12 ms/region** without solutions, needs, paths, and spatial index).
     - Because of this, `scheduleRegion()` produced two coupled copies in one `future`: `out.first` (`23:00:00`) and `out.second` (`23:00:20`), holding **3 simultaneous 1M NPC** (`front + out.first + out.second` = `1 500`  `Timeline` → `+630 МиБ` peak RSS over the established one) and blocking the main stream on `23:00:00` pending readiness `23:00:20`.
  2. **Synchronous waiting for `syncBgWave()` when publishing finished `23:00:20` (`publish_ns = 67,03 мс` when `wait_ns = 0`):**
     - When `23:00:00` went into non-blocking `bgWave`, at the time of publication of the already finished `23:00:20` (`wait_ns = 0`), the `if (publish) waitRegionFront(*r)` string called `syncBgWave()` and block the main stream `67 мс` finishing `bgWave` old-fashioned `r->front`which, in a microsecond, was sent to `retired`.
  3. **Recomputation in `buildRow()` + `teacher()` (`25,51 мс` on `23:00:20` on `profile_farm` on the Q M1 Pro):**
     - `teacher()` induced `std::stable_sort` (with a temporary buffer in the heap) on the 32 element for the sake of selecting `top = 3` (`8 027` times for changing `23:00:20` to region).
     - `buildRow()`  `teacherScores()` counted `decay`, `now` and `forecast()` for each batch line twice; `buildRow()` it went through all 32 of the `objectKinds` type, including those not nearby, and isolated `thread_local` vectors `lead`/`taken`.

---

## 2. Optimizations implemented (100 % bit equivalence)

1. **Exclusion of `RoutineChange` from `computeShifts()` + `PrepareLead = 360` with** (`residentdistrict.cpp`, `residentdistrict_internal.h`):
   - `computeShifts()` only real mass state changes (`(routines.end * 60 + StartDelay) % DaySeconds`) are recorded, and `0,12 мс` `onRoutineChange` in `23:00:00` is left in the background wave `bgWave`.
   - `PrepareLead = 360` game seconds (`24,8` real seconds) starts the preparation `23:00:20` immediately in `22:55:00` with **1 background 2** (maximum 2 copy 1M in RAM instead 3).
2. **Non-blocking publication over `bgWave` via `std::shared_ptr<Timeline>`** (`residentdistrict.h`, `residentdistrict_internal.h`, `residentdistrict.cpp`):
   - `Region::front`, `Region::readyNext`, `Region::PreparedBatch::{first,second}` and the `BgWave::active` elements are maintained `std::shared_ptr<Timeline>`.
   - The `bgWave` workman mutates only his `item.tl` (not touching the `Region` field), and the `publish` publication replaces `r->front` with a ready-made one `23:00:20` **without `syncBgWave()`**; obsolete `item.tl` goes to background release (`pool->submitLow` + `malloc_trim(0)` on Linux) `pollBgWave()`.
3. **Linear selection of `top-K` without `std::stable_sort` in `teacher()`** (`decide.cpp`):
   -  `d.top <= 8` stack array `uint16_t best[8]` with strict `sc[j] > sc[best[p]]` (precise order at equality, 0 allocations).
4. **Transient `Sim::BatchRowCache` between `buildBatchInPlace()` and `teacherScores()`** (`society.h`, `decide.cpp`, `sim.cpp`, `snapshot.cpp`, `residentdistrict_internal.h`):
   - `buildRow()` fills in `(now, decay, under, hasUnder, forecastRun)` once for each line of active `s.batch`; `teacherScoresImpl<StaticN>()` read the finished values without repeating `needDecay`/`forecast`.
   - Custom empty copy ctor/assign guarantees **0 copy-byte** in the `PrepareLead`; resets in any `Sim` (`applyChoices`, `reset`, `restore`, `deserialize`, `syncActor`, `setTravelGoal`, `exportTraveler`, `importTraveler`, `returnHome`) and cut in `trimTemporaryBuffers()`.
5. **`Nearby::Index::presentKindsMask` +  `leadMask`/`takenBuf[256]` stack + `(lastPt, lastBack)` cache `Option::back`** (`society.h`, `decide.cpp`).

---

## 3. Final measurements (before/after)

### 3.1. Single-threaded core `Society` (Apple M1 Pro, `-O2 -ffp-contract=off`)

| Metric | Base (`91e0968b5`) | Wave 1 (`ed3cb1a0b`) | **Wave 2** | Effect on Wave 1 /base |
|---|---:|---:|---:|---:|
| `gothic-society-core-contract` `speed with the teacher` (median) | `130,34 мс` | `31,06 мс` | **`28,84 мс`** | **−7,1 % / 4,52×** |
| `gothic-society-day --policy teacher` (7 day-day) | `1,469 с` | `0,465 с` | **`0,428 с`** | **−8,0 % / 3,43×** |
| `profile_farm` (warm-cache, `start 08:00`) | — | `7,12 мс` | **`6,51 мс`** | **−8,6 %** |
| `profile_farm` (`to 22:59:59`) | — | `25,26 мс` | **`23,88 мс`** | **−5,5 %** |
| `profile_farm` (`23:00:20`, 8 027 line) | — | `25,51 мс` | **`23,55 мс`** | **−7,7 %** (`teach: 13,37 → 11,21 мс`, **−16,2 %**) |
| 1-sut/ 7-site teacher's journal (byte) | `817 551` / `6 830 583` | `817 551` / `6 830 583` | **`817 551` / `6 830 583`** | **100 % casually** |

### 3.2. The stairs 10k / 100k / 1M on `dev-ubuntu` (`society-npc-district-ladder`, teacher + 7 needs + `bodies=8`)

| Scale/run | Residents/reg. | `max_advance_ns` | `publish_ns` (without wait) | `wait_ns` | `peak_rss` | `steady_rss` | `queue_bytes` | The game wall |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Base `1M` (`91e0968b5`) | `1 000 500` / `500` | `6 403,45 мс` | `4 427,19 мс` (`23:00:00`) | `1 976,26 мс` | `1 726,0 МиБ` | `1 726,0 МиБ` | `237,6 МиБ` | `26 с` |
| Wave 1 `1M` (`ed3cb1a0b`) | `1 000 500` / `500` | `2 840,26 мс` | `1 908,47 мс` (`23:00:00`) | `931,79 мс` | `1 537,2 МиБ` | `907,5 МиБ` | `91,7 МиБ` | `15 с` |
| Wave 2-r1 `1M` (fixate `syncBgWave`) | `1 000 500` / `500` | `67,03 мс` | `67,03 мс` (`23:00:20`) | `0,00 мс` | `1 264,1 МиБ` | `900,9 МиБ` | `91,7 МиБ` | `16 с` |
| **Wave 2 `1M` (finale)** | **`1 000 500` / `500`** | **`15,99 мс`** | **`0,51 мс`** (`23:00:20`) | **`15,48 мс`** | **`1 257,4 МиБ`** | **`898,5 МиБ`** | **`91,7 МиБ`** | **`15 с`** |
| Wave 2 `100k` | `100 050` / `50` | `0,11 мс` (`−35 %` to W1) | `0,05 мс` | `0,00 мс` | `658,4 МиБ` (`−22,2 МиБ`) | `624,3 МиБ` | `9,2 МиБ` | `7 с` |
| Wave 2 `10k` | `10 005` / `5` | `0,05 мс` (`−38 %` to W1) | `0,01 мс` | `0,00 мс` | `598,2 МиБ` | `598,2 МиБ` | `0,9 МиБ` | `6 с` |

Outcome 1 000 500 NPC:
- **`max_advance_ns`:** `6 403,45 → 2 840,26 →` **`15,99 мс`** (**177,6×**  Wave 1, **400,5×** to base); net publication of `23:00:20` on 1 million NPC — **`0,51 мс` (`510 мкс`)**, and `15,48 мс` expectation occurs only in accelerated screenless lockstep (where `22 с` game time is scrolled behind `~3,5 с` wall-mounted; real-time 120 FPS at `PrepareLead` eat `22,1 с`that is `wait_ns = 0`).
- **`peak_rss`:** `1 726,0 → 1 537,2 →` **`1 257,4 МиБ`** (**−279,8 MiB**  Wave 1, **−468,6 MiB** to base).
- **`steady_rss`:** **`898,5 МиБ`** — the marginal cost of the resident on top of `10k` was **`317,8 Б/жителя`** (`(898,5 − 598,2) МиБ / 990 495`).
- Automatic materialization/dematerialization of bodies: `active_bodies: 0 → 8 → 0`, `native_npcs: 1053 → 1061 → 1053`.

---

## 4. Parity and contract checks

- All right 7 C++-contracts on Mac (`gothic-society-core-contract`, `gothic-placeindex-contract`, `gothic-scheduler-contract`, `gothic-mechanics-contract`, `gothic-physics-contract`, `gothic-render-rig-test`, `gothic-instance-storage-contract`) + `engine-platform-link`, `engine-rpg-link`, `Gothic2Notr`: **PASS** (0 warnings `-Wall -Wconversion -Werror -ffp-contract=off`).
- `scripts/engine_layers.py` and `scripts/debt.py check --base origin/main`: **PASS**.
- **24-clockwork `npc-day-parity`** on `dev-ubuntu` (`.bench/scale-1m-wave2-parity` vs `.bench/npc-day-parity-20261204-101958`):
  - `npc-day.csv` (`70 509 892 Б`): **`cmp` exit 0** (100 % casually).
  - `npc-day-events.csv` (`912 519 Б`): **`cmp` exit 0** (100 % casually).
