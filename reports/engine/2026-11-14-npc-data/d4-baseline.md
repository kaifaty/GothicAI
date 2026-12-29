# D4.0: performance measure

Check numbers from 2026-11-18. The basis `main` `c7b32f314` (design D4 already on); branch-measurer `codex/npc-data-d40`. This is the measurement of the former performer VM. The new member of the class is D4.1.

## How it's taken

Ryzen, screenless `npc-day-parity`, fresh `NEWWORLD.ZEN`, seed **73106**, regular `auto`/streaming, 1053 NPC. Each full run: **289 sample, 304317 lines**, beginning of `28800478`, end of `115200657` ms world; 1440,003 play-minute. Two modes: standard isolated streams over NPC and `shared`. The script and CSV of the day's journal are unchanged; the measurement is added by `probe trace=VLK_412_HARAD` arguments to the previous `npcday 1440 5 [shared]`.

Metric of value — **the number of VM instructions within the phase, including its assistants** (`vm_instructions_inclusive`). It's a deterministic counter, without measuring time. Engine calls are considered to be `invokeState`, embedded by the input observer VM; external functions – existing external observer, by name, state and phase. The family is defined by the symbol, not the parent phase: therefore, the share of the `ZS_*` functions themselves and the share with their assistants are given separately. Dialogues take into account `C_INFO` functions, creations take into account the class chain `C_NPC`/`C_ITEM`. Their zeros per day mean no creation/conversation at the selected interval after the start of the world.

In the native phase, all call notifications are considered nested, even if the phase reports native performance after assistants. Overdefined `BL` gives call notification. Bytecode execution shows a separate instruction counter.

`GameScript::rand` records the result of a previous shot. `Hlp_Random` receives the owner of the state/phase or the upper function outside the state; existing native NPC calls refer to combat, without NPC to the rest of the native code. Independent `std::rand` is not included here. The flow mode is in the header JSON and JSONL.

Without `probe`/`trace`, VM observers and track handlers are not installed. At the end of the interval, `DayScriptStats::stop` removes its call observer by ID. VM releases the collector, the remaining observers continue to receive calls in the order of registration. The game flag is not added. The queue, generator, `invokeState` and point/object occupation are observed on the engine side, the interface does not know VM and the future performer D4.1. `body` — change in observed `bodyStateMasked` at the boundaries of phases, interactions and tics. Teams contain views, raw arguments, point/object diagram names, animations, things and expectations; there are no signage addresses on the track.

## Checkpoints

Numbers in the cell: regular flows NPC / `shared`; one number means equality of two regimes. Enclosed calls, external and instructions are summed up in three phases; instructions include current phase VM assistants. Lines – the entire `routines.json` library, including inactive Khorinis routines.

### People: 55 states

| State | Stroke | Init | Loop | End | Included VM | External | Hlp_Random | Instructions |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| ZS_ANNOUNCE_HEROLD | 2 | 1 | 5741 | 1 | 172 | 6804 / 6814 | 84 | 105670 / 105688 |
| ZS_CIRCLE | 26 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_CONCERT | 14 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_COOK_CAULDRON | 16 | 3 | 8696 | 3 | 8708 | 17477 | 0 | 296091 |
| ZS_COOK_PAN | 8 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_COOK_STOVE | 47 | 40 | 32377 / 32385 | 39 / 41 | 32537 / 32545 | 65959 / 65983 | 0 | 1106836 / 1107148 |
| ZS_DANCE | 4 | 2 | 173 / 172 | 2 | 8 | 740 / 736 | 173 / 172 | 9069 / 9018 |
| ZS_FLEETOWP | 6 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_FOLLOW_PLAYER | 48 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_GHOST | 6 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_GHOSTWUSEL | 2 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_GOTOBED | 232 | 107 | 0 | 0 | 428 | 2776 | 0 | 13886 |
| ZS_GUARD_HAMMER | 2 | 1 | 5833 / 5814 | 1 | 4 | 37083 / 36978 | 986 / 984 | 267902 / 267083 |
| ZS_GUARD_PASSAGE | 41 | 14 | 655273 | 18 | 56 | 721159 | 0 | 4828959 |
| ZS_GUIDE_PLAYER | 48 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_PEE | 20 | 4 | 4737 | 3 | 16 | 14328 | 0 | 109543 |
| ZS_PICK_FP | 37 | 13 | 10057 / 9988 | 19 | 52 | 79811 / 79284 | 10057 / 9988 | 341586 / 339334 |
| ZS_PICK_ORE | 53 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_PLAY_LUTE | 4 | 1 | 5959 | 1 | 4 | 11948 | 0 | 113385 |
| ZS_POTION_ALCHEMY | 16 | 6 | 15364 / 15362 | 6 | 15388 / 15386 | 30902 / 30898 | 0 | 523240 / 523172 |
| ZS_PRACTICE_MAGIC | 1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_PRACTICE_SWORD | 55 | 22 | 1336 | 26 | 88 | 4700 | 0 | 24750 |
| ZS_PRAY_INNOS | 6 | 1 | 5958 | 1 | 11920 | 29815 | 0 | 417187 |
| ZS_PRAY_INNOS_FP | 20 | 9 | 7873 / 7880 | 12 | 5434 / 5441 | 21423 / 21444 | 0 | 236567 / 236840 |
| ZS_PREACH_VATRAS | 1 | 1 | 3744 | 1 | 291 | 4343 | 0 | 57666 |
| ZS_RAKE_FP | 33 | 17 | 30944 | 22 | 68 | 62428 | 0 | 590822 |
| ZS_READ_BOOKSTAND | 35 | 16 | 37973 / 37969 | 17 | 38037 / 38033 | 76377 / 76369 | 0 | 1293240 / 1293104 |
| ZS_REPAIR_HUT | 27 | 11 | 16172 / 16190 | 12 | 32388 / 32424 | 72344 / 72409 | 2938 / 2940 | 1107089 / 1108255 |
| ZS_ROAST_SCAVENGER | 13 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_RUNTOWP | 44 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_SAW | 44 | 17 | 28884 / 28890 | 19 | 57836 / 57848 | 117799 / 117823 | 0 | 1914058 / 1914454 |
| ZS_SIT_BENCH | 171 | 39 | 50045 / 50609 | 42 | 100285 / 101413 | 241241 / 243280 | 12220 / 12241 | 3652509 / 3689180 |
| ZS_SIT_CAMPFIRE | 166 | 37 | 100649 / 100688 | 28 / 27 | 201435 / 201513 | 403634 / 403789 | 0 | 6647573 / 6650142 |
| ZS_SIT_CHAIR | 67 | 27 | 41012 / 41233 | 26 / 25 | 82159 / 82601 | 192357 / 193148 | 9142 / 9152 | 2958533 / 2972895 |
| ZS_SIT_THRONE | 44 | 22 | 65552 / 65548 | 26 | 65662 / 65658 | 131727 / 131719 | 0 | 2232390 / 2232254 |
| ZS_SMALLTALK | 308 | 124 | 289830 / 289814 | 133 | 93028 / 92866 | 889960 / 890391 | 61688 / 61580 | 7583639 / 7585652 |
| ZS_SMITH_ANVIL | 362 | 171 | 6398 | 168 | 7082 | 17410 | 0 | 240599 |
| ZS_SMITH_COOL | 131 | 57 | 2226 | 57 | 2454 | 5991 | 0 | 83379 |
| ZS_SMITH_FIRE | 247 | 110 | 4262 / 4261 | 114 | 4702 / 4701 | 11502 / 11500 | 0 | 159798 / 159764 |
| ZS_SMITH_SHARP | 25 | 10 | 11347 | 10 | 11387 | 22967 | 0 | 387160 |
| ZS_SMOKE_JOINT | 18 | 4 | 6899 | 4 | 16 | 25419 | 0 | 216834 |
| ZS_SMOKE_WATERPIPE | 7 | 2 | 2193 / 2195 | 2 | 2201 / 2203 | 6629 / 6635 | 0 | 83594 / 83670 |
| ZS_SPIT_FIRE | 1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_STAND_ARMSCROSSED | 359 | 64 / 63 | 178813 / 178651 | 69 | 256 / 252 | 693980 / 693450 | 61018 / 60938 | 6565196 / 6558677 |
| ZS_STAND_DEMENTOR | 1404 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_STAND_DRINKING | 112 | 35 | 26617 / 26570 | 36 | 140 | 100237 / 100105 | 6034 | 895983 / 894597 |
| ZS_STAND_EATING | 100 | 31 | 36290 / 39599 | 30 | 124 | 141997 / 153222 | 31 | 1255627 / 1352349 |
| ZS_STAND_GUARDING | 1398 | 460 / 459 | 287879 / 287811 | 465 / 463 | 1840 / 1836 | 1083048 / 1082942 | 48919 / 48923 | 9279952 / 9278233 |
| ZS_STAND_RANGERMEETING | 26 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_STAND_SWEEPING | 47 | 24 | 19757 / 19760 | 29 / 28 | 96 | 46918 / 46935 | 0 | 399317 / 399404 |
| ZS_STAND_WP | 155 | 10 | 38850 / 38867 | 10 | 40 | 54288 / 54242 | 6583 / 6582 | 786229 / 786451 |
| ZS_STOMP_HERB | 13 | 8 | 13199 / 13200 | 9 | 13231 / 13232 | 39805 / 39808 | 0 | 502612 / 502650 |
| ZS_STUDY_WP | 131 | 5 / 6 | 12343 / 12453 | 5 / 6 | 2219 / 2189 | 84673 / 85257 | 24720 / 24939 | 642557 / 645718 |
| ZS_SWEEP_FP | 9 | 6 | 3288 / 3269 | 6 | 24 | 7711 / 7673 | 0 | 66251 / 65890 |
| ZS_WASH_FP | 1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

### Beasts: 16 states

 701 starts NPC — 751 has a non-empty dispatcher window (including `OnlyRoutine`); numbers taken from regular `--society-export` unloading of the same fresh world. `ZS_MM_ALLSCHEDULER` — controller, not a separate window.

| State | Window | Init | Loop | End | Included VM | External | Hlp_Random | Instructions |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| ZS_MM_ALLSCHEDULER | 0 | 3446 / 3440 | 0 | 0 | 0 | 14022 / 13990 | 0 | 206408 / 205950 |
| ZS_MM_ATTACK | 0 | 3 / 4 | 45482 / 54083 | 0 | 272885 / 324502 | 651026 / 774548 | 0 | 11743076 / 13966918 |
| ZS_MM_EATBODY | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_MM_FLEE | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_MM_HUNT | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_MM_RTN_DRAGONREST | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_MM_RTN_EATGROUND | 41 | 164 | 0 | 164 | 328 | 3463 | 164 | 13852 |
| ZS_MM_RTN_FOLLOW_SHEEP | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_MM_RTN_FOLLOW_SHEEP_BALTHASAR | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_MM_RTN_ORCSIT | 3 | 18 | 0 | 15 | 36 | 249 | 18 | 1119 |
| ZS_MM_RTN_REST | 154 | 901 | 125 | 750 | 1802 | 12563 | 901 | 59658 |
| ZS_MM_RTN_ROAM | 400 | 2339 / 2337 | 58127 / 60383 | 1939 / 1937 | 4678 / 4674 | 248874 / 257218 | 60769 / 63083 | 2223580 / 2302597 |
| ZS_MM_RTN_SLEEP | 50 | 109 | 235 / 241 | 68 | 109 | 1963 / 1969 | 109 | 10638 / 10734 |
| ZS_MM_RTN_SUMMONED | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| ZS_MM_RTN_WUSEL | 103 | 613 / 609 | 24105 / 21204 | 510 / 506 | 38439 / 38435 | 176156 / 155786 | 0 | 1969336 / 1847235 |
| ZS_MM_THREATENENEMY | 0 | 3 / 4 | 13 / 16 | 3 / 4 | 0 | 92 / 116 | 0 | 433 / 544 |

### Call families VM

| Family | Po Po Po NPC | Shared |
|---|---:|---:|
| Human phases | 2077547 | 2081437 |
| Conditions of animals | 139132 | 147082 |
| Others ZS | 211407 | 209408 |
| Perception handlers | 36 | 51 |
| Dialogues and modalities | 0 | 0 |
| Designers NPC | 0 | 0 |
| Object designers | 0 | 0 |
| Other functions | 1320636 | 1371758 |
| **Totally** | **3748758** | **3809736** |

 NPC: People's phases themselves - **55.42%** of all calls VM; with helpers called in within them — **2869363 (76.54%)**.

Shared: phase of people – **54.63%** of all calls VM; with helpers called in within them — **2874756 (75.46%)**.

### Generator sources

| Source | Po Po Po NPC | Shared |
|---|---:|---:|
| Hlp_Random phased | 244593 | 244588 |
| Hlp_Random brute-phase | 61961 | 64275 |
| Hlp_Random amongst others ZS | 0 | 0 |
| Hlp_Random outside ZS | 0 | 0 |
| Native combat | 54762 | 84311 |
| Other native | 0 | 0 |
| **Totally GameScript::rand** | **361316** | **393174** |

## Convergence and repeatability

- The sum of all families is equal to **3748758 / 3809736** calls; sum of generator sources - **361316 / 393174** casts.
- For each of the 55 states, the Init engine is equal to the `zs_start` of the source log: total **1532 / 1531**. Restarts of the same character that would require correction are not found in this scenario.
- Two full runs in each mode give bytes the same `npc-day-script.json` and `npc-day-activity.jsonl`: **4/4** comparisons.
- In all full-day comparisons, `npc-day-events.csv` files matched.  `npc-day.csv` contains single differences in the last decimal coordinate/distance sign; the exact results of the comparisons are given below. The format and thresholds of the journal have not changed.

| Mode | JSON counter, SHA-256 | JSONL harada, SHA-256 |
|---|---|---|
| Po Po Po NPC | `c325e91ccdc026023f2bc4dd1ae72dbd40957a8ae9e76608a30d1d7d6595c2c1` | `b3c659dad540c37777ad01ac67ba817b52e4eb75eb8cc78d8b4e5c943a23474a` |
| Shared | `07a030ea5fbf3d7cf4d53dbcd97a066ae622c3df8e7783e02de95b05fcfd2885` | `9c72430f997386a30599f34d4a65b881ed56e714f7ebdedf92844c9fced35dc3` |

Counters weigh 42614 / 42566 bytes, full Harada track – 1950713 / 1950716 bytes. A single hour of `rng-trace` with `trace=87,BAU_961_GAAN` checks both NPC selection methods and the non-zero recording of the generator **80** `HLP_RANDOM/ZS_STAND_ARMSCROSSED/loop` shots, limits and results are acceptable, two JSON and two JSONL shots are equal by by byte; all 13689 lines of the journal coincided with the beginning of the control `main`.

## Parity of the original journal

Completed by **10 day-long**, by 304317 strings and 289 samples. Keys are turned off – no new measurement files. All comparisons of CSV events are equal by byte (12249 events by NPC, 12237 in `shared`). `on-1` the measurement and track is equal to the first `main` control in both CSV modes. The `off` branch is equal to the independent repetition of pure `main` in both CSV modes (**4/4** comparisons).

The original test bench itself has a rare instability of the last decimal sign. The table shows the number of different lines `npc-day.csv`; number of events in all lines — **0**.

| Pair | Po Po Po NPC | Shared |
|---|---:|---:|
| Branch `on-1` / `on-2` | 2 | 0 |
| Branch `on-1` / `off` | 3 | 1 |
| Branch `on-1` / First `main` | 0 | 0 |
| First pure `main` /Independent clean repeat `main` | 3 | 1 |
|  `off` branch / independent repeat of clean `main` | 0 | 0 |

Maximum in all discrepancies — **0,1 cm**. For NPC, the first difference is a string **168536**, `t_min=800`, `BAU_969_BAUER#0`, `wp_dist=127.6 / 127.7`;  `wp_dist` in one line and `y` in two lines. In `shared` - a string **198718**, `t_min=940`, `SLD_803_CIPHER#0`, `y=3482.6 / 3482.5`. The same first differences and quantities are reproduced on two unmodified `main` `c7b32f314`. The format, accuracy and thresholds of the journal have not changed; the problem condition is the existing find of the test bench, not the corrected behavior of the game. The new JSON meters and JSONL tracks are repeated by byte.

The first two control repeats were interrupted by the loss of SSH 's route near **10:24 UTC**: `gq` has cancelled its **143** code processes, approximately after 436 / 435 game minutes; there were no engine error codes and no drop stack. Ryzen never rebooted. One **codeless** replay ended with **0** code in each mode; it `main-repeat2-*`. Incomplete `main-repeat-*` runs are not included in ten days and checklists.

## Harad and loading in class

Selected from the taken full day `shared` hour: `world_ms=29433157..33033157`, **564 events**: 227 inputs and 227 outputs phases, 33 queue commands 17 classes and 16 release points, 32 observed changes in bodystate, 6 classes and 6 facility exemptions.  `BSANVIL`, `zen_id=23432`, visible entrance (`tick=50934`, `world_ms=29538528`), Loop and output (`tick=83334`, `world_ms=30008328`), then change class. This control was not re-examined.

### Current loading control — `0987605b0`

`npc-day-smith-save.bench` waits for `ZS_SMITH_ANVIL_LOOP` executed on busy `BSANVIL`, saves the entire session with regular serialization and starts an uninterrupted hour in the same `run()`. It's set to load **`SAVE=<session-activity.sav>` without `WORLD`**; the first `npc-day-smith-reload.bench` — `cheat god`  `npcday`. Only when run on `dt=0` do they run until the first positive step of the loaded world.  `probe`/`trace=` is not involved in the timing of the moment. The usual start of the fresh world left the same.

All results below are re-retrieved by current code. Previous `142456a69` version control replaced by this data; matching numbers checked by a new run.

| Starting mark | Continuous hour | Busy hour |
|---|---:|---:|
| `npc-day.json.start_world_ms` | 29553028 | 29553028 |
| JSONL: headline `start_world_ms` | 29553028 | 29553028 |
| JSONL: first-hand `world_ms` | 29553028 | 29553028 |
| JSONL: first-hand `tick` | 51934 | 51934 |
| CSV: first-sample `t_min` / `at_min` | 0 / 0.0000 | 0 / 0.0000 |
| CSV: absolute time of the first sample | 29553028 | 29553028 |

In the original CSV, there is no separate absolute `world_ms`. The first sample has `t_min=at_min=0`, so its absolute label is the same as the `start_world_ms` header.  CSV format has not changed. The first key is both CSV — `BALTHASAR_SHEEP1#0`. Harad itself in both initial samples has `ZS_SMITH_ANVIL`, `zs_ms=8267`, object `BSANVIL`. In both full **13689 strings / 13 sample** hours, the end of **33153378** ms world; events **180 / 182**.

In the main comparison, ** `seed` field of the first JSONL header**: `73106` for continuous start-up and `0` for a boot script without a command `seed`. The other heading fields are equal. The general generator has not been re-installed; the time fields of events are mostly comparisons.

| File | First discrepancy of the current run |
|---|---|
| `npc-day-activity.jsonl`, line **70** | `VLK_412_HARAD`, Init `ZS_SMITH_FIRE`: `tick=83401`, `world_ms=30009300` against `83400`, `30009285` |
| `npc-day.csv`, line **48** |  `BAU_961_GAAN#0` initial sample: only `tier=full` vs `simplified`; `zs_ms=2867`, coordinates, queue and other fields are equal |
| `npc-day-events.csv`, line **2** | `PAL_226_SCHIFFSWACHE#0`, TA in `t_min=7.4513`: `x/z=-9881.1/-10809.5` vs `-9881.2/-10809.7` |

Additional track analysis: all **559/559** records match on all fields except `tick` and `world_ms`; **528** the records are equal in whole, **31** has a continuous run later on **1 ms Native Time / 15 ms World**. It is a cause analysis, not an exception of time fields from parity testing.

### What you see for a reason

A short review of the code and current track took about six minutes; preservation and behavior have not been corrected.

- **The phase of the fractional schedule of the test bench is not maintained.** `TestBench::frameDt` (`common/testbench.cpp`, `Fps=30`  `testbench_internal.h`) gives `floor(n*1000/30)-floor((n-1)*1000/30)`, i.e. 33/33/34 ms. `bench.step` starts again when the process starts and is not included in game saving.  9007 Continuous Startup and 7449 Downloaded; save-point 1558. The initial native shift of the fresh start - 1 ms (`game_ms-simulated_ms` in the summary). The first distinct phase falls on the relative frame of 944: `1+floor(2502*1000/30)=83401` vs `51934+floor(944*1000/30)=83400`. In the tracks, the remains of tics on 100 — **{1,34,67}** vs. **{0,34,67}**, and the 31 record differ exactly. The observed shift is explained by the change of the phase of integer rounding of the frames of the test bench.
- **Simulation level is recalculated.**  `world/objects/npc.h` `simTierValue` and `simTierAssigned` are time fields, but `Npc::save/load` does not have them. After downloading `GameSession` calls `updateNpcSimTiers`; `NpcSimTiers::desired` use current residency and past level for hysteresis. The loaded level is recalculated, so the initial `tier` Gaan is not continuous. The detailed selection of a specific residence branch for Gaan has not been investigated.
- **The loss of the ZS timer is not visible here.** `Npc::saveAiState/loadAiState` preserve `sTime`, `eTime`, `loopNextTime` and expectations; `GameSession::save/load` retain `ticks`, `wrldTime`, `wrldTimePart`. The fractional balance of game time is included in the saving. The initial clock and `zs_ms` Gaan matched.
- In addition, by code `GameScript::saveVar/loadVar` retain symbols VMnot `randGen`/`isolatedRandom`. The total flow of the generator is not restored as a field. There are no throws on this Harada track; that's not an explanation for her first shift. The specific reason for the coordinate discrepancy of the guard along the Harada highway has not been established.

### Control of the start and the usual hour

The same **keyless** (`cheat god`, `npcday 1 5 shared`) save load also starts at **29553028** ms world; all **1053** lines of the initial sample are equal to the loaded run with keys by byte. New files of the counter and the track control without keys.

Two regular `npcday 60 5 shared` watches with and without keys reshot with the same code: **4/4** CSV files are equal to the corresponding previous `review-f3` files by byte; the **2/2** CSV runs are equal. The beginning of the same - **28800478** ms of the world. Full day's not repeated.

Raw new results carried over `gq --archive` to **`/mnt/shared/gothic-ai/npc-data-d40/review-r2/`**: `continuous/` (s `session-activity.sav`), `reloaded/`, `reloaded-off/`, `fresh-off/`, `fresh-on/`. Two full hours of comparison are 559 record JSONL post-header; all completed four full hours and minute control of the download without keys.

## Where do the raw data lie

All paths to Ryzen storage, root **`/mnt/shared/gothic-ai/npc-data-d40/`**; full runs recorded and carried forward by applications `gq --archive`; incomplete after the network cliff moved by the standard `nas_archive.py move` with reconciliation. Of the results in git, only the tables and conclusions of this report, without raw JSON/saves.

| The Way from the Root | What's inside |
|---|---|
| `measured-npc/{on-1,on-2,off}/` | full-day staff profile; JSON counters, Harada JSONL, source CSV and launch logs |
| `measured-shared/{on-1,on-2,off}/` | same-flow |
| `main-npc/off/`, `main-shared/off/` | control day of unmodified `c7b32f314` |
| `main-repeat2-npc/off/`, `main-repeat2-shared/off/` | completed independent repetition of pure `c7b32f314` collected from temporary net worktree |
| `main-repeat-npc/`, `main-repeat-shared/` | incomplete runs cancelled after a network break; not used as a daily result |
| `measured-shared/harad-anvil-hour.jsonl` | harad hour: entrance, cycle, exit and change of class |
| `smith-god/{continuous,reloaded}/` | historical control R2; routine — `review-r2/` |
| `smith-main-control-2/{main,branch-off}/` | historical loading control R2 |
| `review-r2/{continuous,reloaded,reloaded-off,fresh-off,fresh-on}/` | current control of the loading and normal hour, code `0987605b0` |
| `rng-trace/{on-1,on-2}/` | hour with 80 throws on track and NPC choice by ID/name |
| `default-command/{main,branch-off}/` |  `npcday` is a standard first-command, no new keys: 1053 strings and events are equal by byte; no additional measurement files |
| `beast-windows/world.json` | squashing of windows of animals from the fresh world |

## Implementation audits

- `gothic-npc-day-contract`: **24 checks**, Mac and Linux, without game data. Real `AiQueue`, a small program with two states, an attached assistant and an external generator call. Byte repetition, convergence, phase ownership, old observer and interval shutdown checked.
- Three temporary substitutions: missed nested call, incorrect state of the source of the throw, skipping the queue team. Contract rejected **3/3**, swaps removed, restored contract passed 24 checks.
- On Mac and Linux assembled `Gothic2Notr`, `gothic-body-runner`, `content-convert`, `engine-island`. The `engine-targets.sh` + `scripts/check.py run` + layers + debt command was completed in its entirety (0): body-watch **54 case / 5508 inspections**, missing-net **4 / 57**, NPC snapshot **58425 check-up**, placed-items passed, Python **23 passed**.
- `engine_layers.py`: **53 → 53**, new warnings **0**; no new VM achievements from platform. `debt.py`: hot files and "How it works now" sections have not grown.  platform files have not changed, no separate run of the island is required.
- `cmake -P Jivat/cmake/BaseFormat.cmake` before and after: **`4a20acda041bbe9da7a030379ac17b58d8242a099a2122ffc2238b0a3e51b41c`**. The base, its fingerprint and VM did not change.

## Post-review check F1–F5

Corrections — `c51372a84`. F1: `gothic-npc-day-contract` now puts the state and perception in another phase; the existing synthetic portion of `gothic-placed-items-contract` causes `ZS_TEST` presently `GameScript::invokeState`, VM `Hlp_Random`, `GameScript::rand` and `NpcDayMeasurement`. Checking one shot recorded in the `HLP_RANDOM/ZS_TEST/init`. The game is not required for this part.

F2: actor  `AiQueue::pushBack` is mandatory; net NPC tests clearly transmit `nullptr`. F3: special start on `probe`/`trace=` remote. For the fresh world, both forms of `npcday` are executed at the usual command point after the first step; for explicit boot, R2 added the same start on `dt=0` described above. No new options.

Three substitutions from the review are tested for Mac: the removal of `scriptRandom=true` is rejected by a live synthetic contract, `contexts.front()` instead of `back()` by a nested phase contract missed by actor by the compiler.  **3/3** Discovered, Substitutions Removed, Recovered Contracts Passed.  Mac and Linux `gothic-npc-day-contract` are on the run **24 checks**, `gothic-body-resolver-test` — **15 cases / 2828 inspections**. The real throw path in the synthetic world took place on both platforms.

The full saved check of the current code was carried out with the code **0**: four targets assembled on Linux and Mac, body-watch **54 / 5508**, missing-net **4 / 57**, NPC snapshot **58425**, placed-items passed, Python **23 passed**;  **53 → 53** layers, new **0**, ratchet of debt passed. The base print remains the same.

 F3 Hourly Control on Ryzen: `cheat god` + `npcday 60 5 shared` Scenarios with Measurement Off and `probe trace=VLK_412_HARAD`, without an explicit command `seed`. Both CSV equal byte (**2/2**), by **13689 strings / 13 sample**beginning **28800478** prism. Without the keys, there are no new files;  **142359  VM / 13981 calls toss** keys, sums of families and sources converged. Raw files transferred to `gq --archive`  **`/mnt/shared/gothic-ai/npc-data-d40/review-f3/{off,on}/`**.

F4 left **out of scope** and accounted for as debt in [#1550](https://github.com/kaifaty/GothicAI/issues/1550): several intervals on one VM keep inactive observers’ links and their collectors. Complete withdrawal requires a separate mechanism VM; changing its API and baseprint is prohibited by this step. Current control days use one interval per fresh process. F5 rejected: `GameScript` designer explicitly rejects `SELF` program before registration `Hlp_Random`; this challenge is not achievable for the supported object.

## Checking the queue recording after the review

Synthetic part `gothic-placed-items-contract` now choose `NPC_NO_ID` for the course, which is the usual and overlay- queue through the real `Npc::aiPush` read `npc-day-activity.jsonl`. Two commands (`UseMob` and `OutputSvmOverlay`), actor and arguments are tested. `gothic-npc-day-contract`  `LookAtNpc` pair: both initial commands must be observed, although the queue combines them into one element; everything **26 check-up**.

On Mac, three temporary substitutions from the new review were detected by **3/3** (Expected **1**): inverted `watches` in a JSONL processor `nullptr` instead actor in overlay-branch `aiPush`, post-community `LookAtNpc`. Substitution removed. The game code, VM and the results of the adopted control days in this fix did not change.

The full saved check after this fix was completed with the release of **0**: four targets are collected on Mac and Linux; body-watch **54 / 5508**, missing-net **4 / 57**, NPC snapshot **58425**, placed-items it was completed with a new JSONL test Linux, Python **23 passed**;  **53 → 53** layers, new **0**, ratchet of debt passed. On Mac, a new synthetic test also passed without game data. `gothic-npc-day-contract`  **26 check-up** is available on both platforms. Base prints unchanged. The adopted control day was not repeated.

## Completion of two intervals on one VM (#1550, 2026-11-21)

 Ryzen `cmake --build build --target gothic-npc-day-contract && build/jivat/gothic-npc-day-contract` passed **56 check-up**. Each interval gave 10 calls to VM and 7 throws. After each `stop`, VM had two observers, the order of their calls was preserved, the weak reference to the collector expired. With the previous `gamescript_daystats.cpp` from `5fbea3a4c` assembled with the same headers, this contract ended with the 1 code on the verification of the number of observers after the first `stop`.

 `5fbea3a4c` and `44323ae5f` builds went through the same scenario on fresh `NEWWORLD.ZEN` in the first half of the year `gothic-body-runner --game-parity --mode lockstep`. Script teams — `seed 73106`, `cheat god`, `npcday 5 5 shared probe`. Both intervals ended at **29100628** ms world at launch **28800478**. The by-byte comparison of `cmp` confirmed the match of the `npc-day.csv` (1053 NPC, 2 sample, etc. 2106 lines)  `npc-day-events.csv` (13) events and `npc-day-script.json` (12343 call VM and 1672 roll). The raw files are in `/mnt/shared/gothic-ai/e2e/claude-gothic-debt-1550/results/{before,after}/`.

`common/daedalus/*` enter importer'sprint. `cmake -P Jivat/cmake/BaseFormat.cmake`  `ef879db8496fe2f5a1bbb58ad1c324d6cef1a578ee42a88f6b45b27827b7473c` before correction and `ff873b50a408e43a795dc6cc9eee681c3a1e9362445555ce4cf1041acfbd7924` after correction.  `content-convert resolve-base` has prepared both bases from the same installation. All 21 archives and 257 individual files in their input lists matched.

 `build/jivat/gothic-npc-day-contract` has passed 66 inspections after the review Ryzen. On VM without starters, first assembler released after stoppage. Both branches of the redefined `BL` gave one notification each. On the first call of the first interval, the starting observer saw the 0 counter, the late — 1. On the first call of the second interval, the late observer saw 0.

`JIVAT_CONTRACT_NO_GAME_DATA=1 build/jivat/gothic-placed-items-contract` passed Ryzen. In one `World`, `ZS_TEST` was performed in two dimensions in series. In the first, they chose `NPC_NO_ID` for tracing and checked one throw in the counters and two teams in the track JSONL. The second list of NPC was empty. Each `NpcDayMeasurement::start` added one observer to the same VM, each `stop` restored the original number.

In five control assemblies, the observer was taken in turns in `NpcDayMeasurement::stop`, leaving ID 1 in VM, removed the notification from `BL` bytecode and `unsafe_call_bl`, rearranged the late observer in front of the collector. All five substitutions ended with 1 code on the appropriate check. In a separate `d2b6d8bf3` assembly, only a second assembler was rearranged in front of a late observer. Contract returns 1 to order check in second interval.

## Embedded challenges of native phases

`gothic-npc-day-contract` checks the choice of the native phase before and after its assistants, entry into the nested phase and return to the standard script. A separate check checks the number of instructions executed.
