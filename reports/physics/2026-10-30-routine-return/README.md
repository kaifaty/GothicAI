# Return to routine is the usual behavior of the game

**Current measurement: 7 PASS / 5 FAIL**, all **12 main + 5/5 repeats**, **17/17 validation**, `complete=true`, exit 1 (in design `bench.sh`:any FAIL grant 1). Repeated 2026-11-09 on `main` `f23dceb29` with the same result and composition FAIL — `city_garden`, `city_wall`, `harbour_shore`, `farm_stable`, `below_cliff` ([journal](#log)). Tables below - measurement 2026-10-30;  11-09 times differ more than 1 times  `forest_pine` (75,77 → 27,73 c) and `tower_room` (61,67 → 62,97 s). **SIGSEGV no.**

## How it works now

- [`routine-return.bench`](../../../scripts/bench/routine-return.bench) measure the 12 of living people with daily routines in NEWWORLD. Before each occasion, noon, physical flags are default; `GOTHIC_AI=0`, learned navigation is not included.
- At the time of the test bench, all NPC are kept at the full level of simulation: the `setSimTierOverride(Full)` bench, does not fall into storage. The hero test benchs in 76+ m, and the residence of pieces measured by NPC and its neighbors would become simplified - without dry support and ragdoll, with walking on the graph and ghostly bodies ([#790](https://github.com/kaifaty/GothicAI/pull/790)). The full level is how NPC lives next to the hero.
- Dry support, true KO via `setRagdollDown(false)` / `prepareRagdoll`, pulse 20 N·s and 24 physical parts. `standup` issued after native `settled()` with the previous expectation to 20 s; uplift limited to 15 s  NPC receives commands only from its conventional AI. Hilda starts in `(14900, 2746.37256, -19100)` see, after KO stay 10–20 m from the net.
- The hero is fixed in the only verified point `NW_PATH_TO_MONASTER_MONSTER22`; minimum actual distance **76,09 m**. Observable NPC they work in long-distance policy `far2`.
- The observer himself reads `go2`, position and copy of the remaining standard path. The first chain after the ascent to the current TA fixes the route: from the position of lift to the current point of movement, then along the graph to the graph TA. There is no construction or destination of the path from the test bench.
- Limit — **max(90 s, 1,5 × L / 0,8 m/s)**. PASS: at least after the limit NPC is no further than 3 m from the current TA or performs its schedule on the MOB/freepoint.  3D lengths, table units – meters and game seconds.
- Unprotected leap >1 m per frame, including lifting, gives FAIL. The MOB entry alignment is recorded separately;  `ragdoll_quest_guard` returns are also excluded and counted separately.
- "Below the world" - only the bottom of **physical capsule** below the found support is greater than at 20 cm or below the lower limit of the world - the root of the world BSP (`World::bspBounds`).  `WorldView` box in the streaming landscape is zero and is not suitable for this. Animation root and foot – diagnostics. The support beam begins at the top of the capsule +1 cm.
- Each FAIL is repeated once. The original living state of NPC is restored from the archive before and after each observation is completed: **22 recovery**, without circumventing the error of the physical list.

## As it is now: 12 cases

`d₀ / d↑` — distance to the nearest waypoint before KO /after lifting. `L` — limit-line; "path/straight" - actually covered without returning protection and MOB alignment / distance from rise to TA. `>` time-out. PASS the main cases are not repeated.

| Chance | NPC | District | Type of place | d₀ / d↑, m | L, m | Limit/parish, with | Path/straight, m | Summary/repet/resume/resume/resume/ |
|---|---|---|---|---:|---:|---:|---:|---|
| `city_garden` | `VLK_411_GAERTNER` | A city within walls | garden | 11.18 / 11.61 | 36.03 | 90.00 / >90.00 | 35.91 / 25.97 | [FAIL](current-trace.jsonl#L28) / [FAIL](current-trace.jsonl#L391) |
| `city_wall` | `VLK_4005_ARBEITER` | A city within walls | downhill | 11.28 / 11.62 | 101.63 | 190.56 / >190.56 | 3.60 / 69.33 | [FAIL](current-trace.jsonl#L62) / [FAIL](current-trace.jsonl#L426) |
| `harbour_shore` | `VLK_4301_ADDON_FARIM` | harbor | shallow-water | 12.01 / 11.49 | 11.49 | 90.00 / >90.00 | 34.56 / 11.49 | [FAIL](current-trace.jsonl#L90) / [FAIL](current-trace.jsonl#L451) |
| `harbour_wall` | `VLK_443_ARBEITER` | harbor | wall-side | 11.72 / 11.72 | 34.20 | 90.00 / 30.27 | 36.84 / 32.97 | [PASS](current-trace.jsonl#L117) / — |
| `tower_room` | `NONE_100_XARDAS` | Forest south of town | tower | 11.88 / 12.08 | 85.11 | 159.57 / 61.67 | 89.32 / 12.37 | [PASS](current-trace.jsonl#L158) / — |
| `farm_field` | `BAU_952_VINO` | Lobart Farm | field | 11.22 / 11.34 | 43.80 | 90.00 / 37.30 | 45.69 / 25.09 | [PASS](current-trace.jsonl#L180) / — |
| `farm_stable` | `BAU_951_HILDA` | Lobart Farm | stableside | 19.14 / 19.00 | 76.28 | 143.03 / >143.03 | 4.74 / 57.40 | [FAIL](current-trace.jsonl#L209) / [FAIL](current-trace.jsonl#L481) |
| `forest_tree` | `MIL_310_STADTWACHE` | Forest at the city gate | tree-line | 11.65 / 11.76 | 34.09 | 90.00 / 24.67 | 34.50 / 29.73 | [PASS](current-trace.jsonl#L230) / — |
| `forest_pine` | `VLK_4303_ADDON_EROL` | The forest by the tavern | pine-point | 16.13 / 11.55 | 80.01 | 150.01 / 75.77 | 83.65 / 24.57 | [PASS](current-trace.jsonl#L258) / — |
| `fenced_field` | `BDT_10304_ADDON_RANGERBANDIT_M` | Field by Aquila Farm | fence | 12.11 / 11.22 | 104.37 | 195.69 / 125.20 | 106.42 / 66.90 | [PASS](current-trace.jsonl#L292) / — |
| `below_cliff` | `BAU_940_AKIL` | Aquila Farm | cliff-sided | 12.90 / 12.33 | 77.69 | 145.66 / >145.66 | 37.81 / 58.77 | [FAIL](current-trace.jsonl#L328) / [FAIL](current-trace.jsonl#L520) |
| `farm_edge` | `BAU_950_LOBART` | Lobart Farm | field | 12.01 / 11.66 | 103.70 | 194.43 / 126.87 | 106.45 / 59.34 | [PASS](current-trace.jsonl#L365) / — |

Initial rays capture the `NW_NATURE_BIGTREE_356P.MRM`, `NW_NATURE_HOHETANNE_91P.MRM` trees, `NW_NATURE_FENCE_01.3DS` fence, landscape under slopes, tower interior and shallow water near the shore: `routine_return_begin` events are saved in the track.

## Repeats FAIL

| Chance | d↑, m | L, m | Limit/observation, with | Path/straight, m | It's up to TA, m | Outcome |
|---|---:|---:|---:|---:|---:|---|
| `city_garden` | 11.58 | 35.99 | 90.00 / 90.00 | 34.05 / 25.93 | 21.47 | [FAIL](current-trace.jsonl#L391) |
| `city_wall` | 11.61 | 101.62 | 190.53 / 190.57 | 3.46 / 69.34 | 68.93 | [FAIL](current-trace.jsonl#L426) |
| `harbour_shore` | 11.43 | 11.43 | 90.00 / 90.00 | 35.86 / 11.43 | 5.33 | [FAIL](current-trace.jsonl#L451) |
| `farm_stable` | 19.00 | 76.28 | 143.03 / 143.03 | 4.67 / 57.42 | 55.44 | [FAIL](current-trace.jsonl#L481) |
| `below_cliff` | 12.55 | 77.90 | 146.07 / 146.07 | 49.45 / 59.39 | 60.42 | [FAIL](current-trace.jsonl#L520) |

## Where are you FAIL

The path on the graph in all five cases exists. At the end of each primary and re- FAIL queue and AI/animation/output expectations — **0/0/0/0**; active `S_WALKL` walking or its transitions. Failure is not related to incomplete lifting or capsule violation. Neither the global absence of bypassing nor the specific contact facet of a single beam is proven.

| Chance | What is confirmed by the current track | Final position of the main, m; margin TA | Proof of basic/repeat |
|---|---|---|---|
| `city_garden` | Unreachable entrance `NW_CITY_CITYHALL_08`; direct beam in `landscape` in all 2700 frames of both observations. NPC he walks at the barrier and does not come to TA. | (182.17, 10.05, -23.12); 21.03 | [frame](current-trace.jsonl#L27) / [frame](current-trace.jsonl#L390) |
| `city_wall` | Unreached `NW_CITY_CITYHALL_09` entry behind the landscape; the beam is closed in all 5717 frames of each observation. After 3,57 from shift to 1 m no. | (174.24, 10.36, -44.62); 68.83 | [frame](current-trace.jsonl#L61) / [frame](current-trace.jsonl#L425) |
| `harbour_shore` | Current `NW_CITY_WAY_TO_SHIP_FISCHER_06` input remains unattainable: 5,11/5,33 m before it/TA. The beam is clear in all 2700 frames of each observation; there are long stops when walking actively. The exact contact of this observer is not established; you can't attribute the refusal to water. | (-103.44, -6.97, -62.31); 5.11 | [frame](current-trace.jsonl#L89) / [frame](current-trace.jsonl#L450) |
| `farm_stable` | Hilda keeps `go2=NW_FARM1_FIELD_09`, `ZS_COOK_STOVE`, `S_WALKL`; after 4,47/4,50 c does not shift to 1 m until the end. The capsule stays above the support. The last beam is clear: it is a stop of regular walking to the entrance on the slope, not a confirmed AI queue; exact contact is not determined. | (146.10, 25.32, -188.93); 55.48 | [frame](current-trace.jsonl#L208) / [frame](current-trace.jsonl#L480) |
| `below_cliff` | Unreachable entrance `NW_FARM2_OUT_02`;  `landscape` beam in all 4370/4382 frames. Repeat movement and stops under the slope, to TA remains about 60 m. | (301.32, 25.17, 120.93); 60.42 | [frame](current-trace.jsonl#L327) / [frame](current-trace.jsonl#L519) |

This five, its times and final positions coincide with the OFF. Indirect output and further navigation changes were made by the user as a separate task; the display only shows the usual behavior.

## Only metrics

After the rise in all 17 observations **0 capsule/lower boundary of the world**;  KO, up and down — **0 vulnerable-MOB leap >1 m**. Harbor worker has **1 return of protection, 0 clamp and 1 MOB alignment** by saw; everything counter-counting — 0. The root below the beam is marked in 20 frames at the saw and 2 frames at the tower step, with a physical capsule above the support; it's not FAIL.

| Chance | Maximum step of the main step, m | Feet below support: main / repeat, frames | At least to a hero, m |
|---|---:|---:|---:|
| `city_garden` | 0.81 | 0 / 0 | 245.83 |
| `city_wall` | 0.73 | 0 / 0 | 266.59 |
| `harbour_shore` | 0.79 | 0 / 0 | 516.45 |
| `harbour_wall` | 1.00 | 15 / — | 388.28 |
| `tower_room` | 0.73 | 3 / — | 276.39 |
| `farm_field` | 0.21 | 0 / — | 357.72 |
| `farm_stable` | 0.80 | 0 / 0 | 390.15 |
| `forest_tree` | 0.80 | 0 / — | 355.79 |
| `forest_pine` | 0.75 | 0 / — | 103.46 |
| `fenced_field` | 0.75 | 0 / — | 156.60 |
| `below_cliff` | 0.80 | 129 / 144 | 76.09 |
| `farm_edge` | 0.80 | 0 / — | 371.82 |

No advance interval: from the last position, NPC does not shift to 1 m at least 10 s; when the countdown is shifted, it starts again. It is a shift, not a reduction in the distance to the target. Time is counted from the rise. The rest of the cases have no intervals.

| Chance | The main one, with | Repeat, c |
|---|---|---|
| `city_garden` | 9.37–20.20; 25.30–46.37; 56.30–66.37; 78.97–90.00 | 19.17–75.27; 75.27–86.27 |
| `city_wall` | 3.57–190.57 | 3.57–190.57 |
| `harbour_shore` | 19.47–31.20; 31.20–47.20; 63.03–79.10 | 15.30–90.00 |
| `farm_stable` | 4.47–143.07 | 4.50–143.03 |
| `below_cliff` | 23.67–35.23; 43.37–57.63; 57.63–74.67; 100.93–113.87; 119.90–145.67 | 32.30–44.77; 44.77–55.63; 55.63–69.90; 85.70–96.00; 98.70–121.53; 127.17–137.93 |

## Correcting the fall

`NpcBodyList::del(..., preserveOrder=true)` shifted the `frozen` array, leaving the following bodies with the previous indexes `NpcBody::frozen`. The following movement, the record could be duplicated in active and frozen lists; after the removal of NPC, an outdated pointer remained that reached the `MoveAlgo::carryCharacterVirtual`. The fix updates the indexes immediately after removal.

This is a defect in the engine: replacement ghost- Bodies called in `Npc::setVisual`including in the case of `MdlVisual::load`not only fixture. The full loading of the new world was not reproduced separately. In an existing [`gothic-physics-contract`](../../../Jivat/tests/physics_contract.cpp), the `testNpcFrozenBodyReplacement` test freezes three bodies, replaces the first, moves the latter, checks one record, deletes the body, and makes the next one tick. The comparison before/after the correction was **2  exit 1 / 1 recording, exit 0**. Current Verification: **`Frozen NPC replacement: moved body records 1 (expected 1)`**, Contract exit 0.

## Entry selection - tried and removed

They tried to choose the capsule entrance in a straight line, then by ground check and re-selection in the absence of advance. Best accepted result on the committee [`971d9cd7a`](https://github.com/kaifaty/GothicAI/commit/971d9cd7ad96f92d07e708b490e818f1e63e2855): **ON 8 PASS / 4 FAIL vs OFF 7 PASS / 5 FAIL**. By the user’s decision, the mechanism is completely removed, since it duplicates a separate task of the learner’s navigation. The test bench remains her future exam. Flag, entry/`testWalk` selection checks, production hooks and candidate/re-election tracks removed.

## Code and verification

 `origin/main` **`9bebd3d04`** Merger Saved by Separate Committ **`c63bd19f3`**. After the run, **`a42e36086`** (annualist server and documentation) is added: the `Jivat` tree and the scripts of the test bench coincide with the measured code. Measured code – **`1560297d4`**, Linux binary **`6d71348e3079`**. The base of the current main — **`ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`**, format v2. Cash/Storage is specified in the task directories; global settings have not changed.

From the user-listed engine files from main different [`npc.h`](../../../Jivat/common/world/objects/npc.h):  const getter `navigationPath()` and `navigationPhysicsPosition()` for the observer. `world.cpp/.h`, `waymatrix.*`, `npc.cpp`, `movealgo.h`, `collisionworld.*`, `gothic.cpp`, `marvin.*` coincide main. Separately preserved 5 correction `frozen` in [`dynamicworld.cpp`](../../../Jivat/common/physics/dynamicworld.cpp) and his contract. There are no new challenges in production routes; `ragdoll_quest_guard`, P30,  navmesh and `docs/physics.md` have not changed in terms of speed main.

```sh
RYZEN_CLEAN_IDLE_HOURS=0 \
  ~/.codex/checks/gothic/engine-targets.sh . \
    gothic-physics-contract gothic-ragdoll-contract gothic-ragdoll-save-contract

BENCH_HOST=ryzen RYZEN_CLEAN_IDLE_HOURS=0 GOTHIC_AI=0 \
  scripts/bench.sh routine-return "$PWD/.bench/routine-passive-complete"
```

`REMOTE_ENV` and the launch environment set the specified base print and task cache/storage. All right **3/3  passed, helper exit 0 contract, assembly Mac exit 0**. `bash -n scripts/bench.sh scripts/ryzen.sh` — exit 0. Full regression and OFF never re-started.

Final launch **`20261030T204928Z-2901`**: **12 + 5/5**, `complete=true`, **exit 1, 641 with**;  138 C and 112 C do not enter during arrival. External models not used, `RYZEN_CLEAN_IDLE_HOURS=0`, access through `gq quick`.

Preparatory `20261030T203847Z-92686` (`b71ae5138`) cancelled via `gq`, **exit 143 after 6/12 results, without complete**: added `testMove(go2)` diagnosis each the camera has slowed down Hilda’s observation (about the 2 play-second 40 real). She's removed in `1560297d4`; without it, the same case and the repetition ended at the usual pace. It's an observer debugging; cancelled launch results not included in tables.

[`current-trace.jsonl`](current-trace.jsonl) — **522 starting-event 81469**, including all the beginnings of /KO/ups/paths/results/recoveries, summary, frames each 10 s, stop boundaries and special events. Post-rise footage — **54021**. Full files – `.bench/routine-passive-complete/`, contract logs – `.bench/routine-passive-final-contracts.log` (external git). Older [`trace.jsonl`](trace.jsonl) and [`preparation-trace.jsonl`](preparation-trace.jsonl) left as a history of the original measurement with the same criteria; they do not describe the current table.

## Log

**2026-11-09 — the test bench broke off on the third case: two outdated support training.** Clean `main` sliding down t=296033 faulty `routine-return did not establish its native dry anchor`: 12 579 events, `city_garden` and `city_wall` — FAIL, as in the reference, further than any case.  1 output code is not a fault in itself: `bench.sh` gives 1 for any FAIL, and the 10-30 measurement was also taken "7/5, exit 1". Failure - absence `complete`.

 Ryzen (`BENCH_HOST=ryzen scripts/bench.sh`, old commits – from individual worktree with their scripts):

| Code | Outcome | What do you see |
|---|---|---|
| `main` `f23dceb29` | break on `harbour_shore`, 2 result | `dry anchor` |
| jersey #790 `e4af829b2` | cliff on `harbour_shore`, 2 result, 12 550 events | cliff, t=296033 |
| parent #790 `1697c2de0` | `complete`, **6/6** + 6 repetition | `harbour_wall` I got 30,27 s, but FAIL: `below_world` |
| `main` + `JIVAT_NPC_SIM_TIER=full` | `complete`, **6/6** | all the time `1697c2de0` |
| `main` + `JIVAT_STREAMING=0` | `complete`, **7/5** + 5 repetition | composition of FAIL as 10-30 |
| repair `389589e3e` | `complete`, **7/5** + 5 repeats, 79 242 events | it was the same as the last line in a millisecond |

Causes:

1. **Simplified level of NPC, [#790](https://github.com/kaifaty/GothicAI/pull/790), commit `00d106cfd`.**  NPC level is selected by the residency of the pieces around the hero and camera. The test bench hero is in `NW_PATH_TO_MONASTER_MONSTER22`, in 76+ m from NPC, so NPC — Simplified. For him, `updateRagdollQuestAnchor`, `createRagdoll` and `prepareRagdoll` come out immediately, walking goes on the graph. Dry support does not appear, and the case is terminated. Why the first two cases were trained, it was not separately clarified: with the repair, the level does not depend on this.
2. **Zero box of streaming `WorldView`, [#581](https://github.com/kaifaty/GothicAI/pull/581), commit `c079e8389`.** The flow landscape builds `WorldView` from `worldMesh.bbox`. The importer keeps it zero (`worlds/NEWWORLD/sectors.json`; see `worlddata.cpp` comment on compiled mixes). The old way counted the box on tops. The lower bound became 0 cm instead of −22 965,9 cm, and the harbour floor (≈ −180 cm) was considered "below the world". Measured 10-30 went up #581: on his track `harbour_wall` bottom-up −106,9 cm unmarked.

Repair is only a test bench: the behavior of NPC, navigation and rendering did not change.
- All NPC at the time of the test bench at the level of Full (`setSimTierOverride`), as next to the hero. If you keep it Full one of the two is the one that is being measured, the neighbors are ghostly `fenced_field` 104,2 instead 125,2.
- "Below the World" is considered from the root BSP: new `World::bspBounds()`.

Check: `routine-return` 7/5, 17/17 Preparations; `immortal-return` 6/6, exit 0. The `WorldView` zero box shifts the observer’s height in the atmosphere (`SceneGlobals::setWorld` → `plPosY`, sky and fog) by about 230 m and affects the `belowWorld` test of the test bench `item-hulls`. This is a separate task: it changes the form.
