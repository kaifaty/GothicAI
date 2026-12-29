# Expanding `JIVAT_FAR_IDLE` to the stationary routines of people

## Analysis of 24-hour profile `AiFar2` (`NEWWORLD.ZEN`, 288 slices by 5 min)

After PR #1915 (`JIVAT_FAR_IDLE`), PR #1917 (`JIVAT_FAR_MONSTER`) and PR #1925 (`world-step-profile`) on `AiFar2` (> 60 m from the hero) **~60% all human slices (200+ NPC per slice)** is still not put to sleep and twisted `Npc::tick`:

| rutiny | sr. NPC/cut (24 h) | Proportion of `AiFar2` people | Why isn't she sleeping now |
|---|---:|---:|---|
| `ZS_SMALLTALK` | 49,3 (654 in `city_scale`) | 14,0% | Not in `ActivityEvents`; native `runSocialRoutine` is only effective when `stateTime >= 8 с` |
| `ZS_SLEEP` / `ZS_SLEEP_DEEP` | 34,9 ( ~120 at night) | 9,9% | Not in `ActivityEvents`;  `BS_LIE` `ZS_SLEEP_LOOP` does not do anything `eTime` |
| `ZS_BANDIT` | 22,1 | 6,3% | Not in `ActivityEvents`; sitting (`BS_SIT`) – nothing up to `eTime`, standing – only when `stateTime >= 6 с` |
| `ZS_SIT_CAMPFIRE` (`Hold`) | 16,2 | 4,6% |  `ActivityEvents` is already in the system, but `societyRoutineBlocker` blocks `!point->timed()` and `body != BS_STAND` |
| `ZS_GUARD_PASSAGE` | 11,0 | 3,1% | Not in `ActivityEvents`; ticks to **100 ms (10 Hz)**, but only works when `stateTime >= 3 с` |
| 16 verified mobsy-rutin `ActivityEvents` (`ZS_READ_BOOKSTAND`, `ZS_COOK_STOVE` [306 in `city_scale`], `ZS_SAW`, `ZS_REPAIR_HUT`, `ZS_POTION_ALCHEMY`, `ZS_STOMP_HERB`, `ZS_SMITH_*`, `ZS_COOK_CAULDRON`, `ZS_PRAY_INNOS`, etc.) | ~29,0 | ~8,3% | Already in `ActivityEvents`,  `societyFurnitureHold()` requires `mobInitChecksBody` ( `BENCH`/`CHAIR`/`THRONE`),  `supportsSocietyActivity` cuts off `ZS_SAW`/`ZS_REPAIR_HUT`/`ZS_PRAY_INNOS` |
| `ZS_GOLEMDOWN` | 4,0 | 1,1% | Sleeping Golem (`aivar[19] == 0`), awakens only from the hero closer to 20 m |

 **~166 NPC/slice (~47% of all `AiFar2` people)** is covered without changing the game logic.

## Implementation plan

1. **Unlock already verified `ActivityEvents` (`npc_routine.cpp`):**
   - `ZS_SIT_CAMPFIRE` in `Stage::Hold` (`body == BS_SIT`, `animProgress("S_SIT") >= 0`, `isOnFreePoint("CAMPFIRE")`, `currentFpLock`).
   - All 16 Mobsy Rutin `ActivityEvents` (13 without timer + 3 s `mob->timer` `ZS_SAW`/`ZS_REPAIR_HUT`/`ZS_PRAY_INNOS`) in `Stage::Hold` at `currentInteract->hasSettledUser(*this)` and match `scheme`/`useState`;  SFX testing is only used in `trySocietyEarlyTick`  `owner.isInSfxRange(position())`.

2. **Native stationary routines outside `ActivityEvents` (`npc_routine.cpp`, `worldobjects_faridle.cpp`):**
   - New `Npc::tryFarNativeIdle(uint64_t& nextActionMs)` method (under the same flag as `JIVAT_FAR_IDLE`, `=0` turns everything off):
     - `ZS_SLEEP` / `ZS_SLEEP_DEEP` (`BS_LIE` + `settledFurniturePose()`) → sleep `aiState.eTime`;
     - `ZS_BANDIT` (`aivar[19] == 0`): sitting (`BS_SIT`) → `eTime`; standing upright `loopNextTime >= sTime + 6000`;
     - `ZS_GUARD_PASSAGE`: play-off `loopNextTime >= sTime + 3000`;
     - `ZS_SMALLTALK` (`isOnFreePoint("SMALLTALK")`): jogging exactly on the `loopNextTime >= sTime + 8000` (`Npc::setStateTime` already calls `wakeSociety()`, so resetting the timer by the `npc_setstatetime(other, 4)` partner immediately wakes up the second participant).
   - `ZS_GOLEMDOWN` (`aivar[19] == 0`) — add `Npc::tryFarMonsterSleep`.
   -  `WorldObjects::FarIdleState::SleepingActor` to store `nativeThresholdMs`: `farIdle->deadlines` deadlines continue `aiState.loopNextTime` exactly on the native `perceptionTimeClampt()` grid without `Npc::tick`, a when attained `nativeThresholdMs` wake NPC straight on the home step (c `npc.simTick().pending = elapsed - dt`).

## Acceptance criteria

1. **100,00% bit-parity:** 24  `npc-day-parity` on `dev-ubuntu` — `npc-day.csv` and `npc-day-events.csv` beat it is the same as `main` (`0` of differences in people monsters, `zs_ms`, `aivar_19` and Events).
2. **Rise of `far_idle_sleeping` / `far_idle_skipped` and fall `Npc::tick`:** significant increase in sleepers and decrease in `npc_simplified_tick` / `npc_full_tick` by Mac (`city`, `tower`, `city_scale`) and 24 h `npc-day-parity`.
3. **Linux GCC benches Ryzen (`WORLD=NEWWORLD.ZEN`):** `society-walk-handoff`, `far-fight` (`Worst events: none`).

## Measurement results

### 1. 24- `npc-day-parity` on `dev-ubuntu` (`.bench/npc-day-parity-20261130-230323` vs base PR #1925 `.bench/npc-day-parity-20261130-210905`)

- **`npc-day.csv`: 100,00% bit-matching** (`0`  304 317 lines for 24 hours: all humans, monsters, `zs_ms`, `aivar_19`).
- **`npc-day-events.csv`: 100,00% bit-matching**.
- **`Worst events`**: `none`.

| Metrics (24 game hours) | Do (PR #1925) | After | Delta | % |
|---|---:|---:|---:|---:|
| **`full_npc_ticks`** | 20 723 877 | **14 646 881** | −6 076 996 | **−29,3%** |
| **`simplified_npc_ticks`** | 61 635 366 | **47 214 890** | −14 420 476 | **−23,4%** |
| **All the calls `Npc::tick`** | 82 359 243 | **61 861 771** | −20 497 472 | **−24,9%** |
| `full_tick_ms` (sum) | 86,6 s | **71,0 with** | −15,6 s | **−18,0%** |
| `simplified_tick_ms` (sum) | 108,5 s | **76,5 with** | −32,0 s | **−29,5%** |
| Total `Npc::tick` | 195,1 s | **147,5 with** | −47,6 s | **−24,4%** |
| `wall_s` (`dev-ubuntu`) | 546,7 s | **438,8 with** | −107,9 s | **−19,7%** |

### 2. Sleeping people's counters and parity on Mac (`NEWWORLD.ZEN`, `--game-parity`)

- **`day30` (30 play-minute):** `npc-day.csv` and `npc-day-events.csv` **100,00% bitwise** base PR #1925.
- **`far_human_sleeping`** (`far_idle_sleeping - far_monster_sleeping`):
  - `city`: `41 → 74` (**+80%**), `far_idle_skipped`: `62 579 → 68 270`;
  - `tower`: `99 → 192` (**+94%**), `far_idle_skipped`: `98 873 → 111 447`;
  - `day30`: `109 → 201` (**+84%**), `far_idle_skipped`: `2 237 516 → 2 573 590` (**+336 074** missed ticks over 30 min).

### 3. Linux GCC benches Ryzen (`WORLD=NEWWORLD.ZEN`)

- `society-walk-handoff` — `exit 0`, `Worst events: none` (11 s).
- `far-fight` — `exit 0`, `Worst events: none` (16 s).
