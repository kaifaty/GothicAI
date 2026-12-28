# Population navigation test bench — 2026-10-18

Collection for PPO implemented; **PPO never-start**. Final measurement: **2464 decision/s 8 runner × 100 NPC** (2302 s reset and initial scripting). In the same physics, the population N=1 repeat `drive` ten pairs next to and ten far away: the outcomes, times and all the recorded positions coincided. New independent student measurement round 2 — **33/60 (55%)**.

Two limitations are left out: one pair loses success in transferring the hero under different observations NPC; the short 16,39 m balance to the target when successful gives 6,03–6,09% instead of a literal tolerance 5%. The definition of the award and the criterion of success have not changed.

## Design

[`NavDemos`](../../../Jivat/common/navdemos.cpp) uses a common `drive` path `observe` / `decide` / `tickEpisode`. Each slot has its own NPC, GRU, 238 eye, memory, familiar roads, carrots, keys and other keys RNG. Unchangeable weights `NavPolicy` total. Entry - former C++ `encode()` v2 / Python `learner_input()` v2: netting world posture and teacher response are not added to the entrance. Eye, memory, keys, roads, carrots, teacher and `NavPolicy` were unchanged.

Six goals are independently selected from softmax;  15 logits, six indexes, six log-prob and their sum are stored. RNG the slot is given seed and NPC number, continues between episodes and does not consume the RNG of the world. It's still there for measurements `argmax`.

By success, loss of consciousness/death or limit, the slot closes the record and receives the next pair from the file. The world and the rest of NPC live on. GRU, eye, memory and carrots are re-created; roads are initialized at the original home of the actor before transferring to the start, as in the `drive`. Bodies are reused `World::removeNpc()` retain NPC before the world was unloaded and on millions of episodes would accumulate memory.

The `Npc::resetNavigationEpisode()` Minimum Access Point is only available to test bench participants. It restores HP, cleanses AI state, ragdoll, physical posture and impulses. Between the bars, the `MoveAlgo` contained is recreated: this also clears the rebound timer, surface caches, speed multiplier and state CV. The walking algorithm hasn't changed. `body*`, `bodyrunner`, `simulationstep`, `fightalgo`, the bridge and server Python were not corrected.

### One physics

`navdemos physics cv`  CharacterVirtual is assigned to the NPC of the active navigation episode: population, `drive`, `drive-current`, student and teacher. Minimum call `NavDemos::forceCharacterVirtual()` in `MoveAlgo::useCharacterVirtual()` bypasses the radius for a living controlled person. Inserts via `fullSimulation()` into `worldobjects.cpp` and `Npc::prepareLivingBody()` leave `AiNormal`, animation and contact skeleton behind regardless of distance. External control suspends native routines equally near and far away; physics and animation continue.

`nav_rl.py` includes CV by default; `--physics native` left history-play. The former `nav_drive.py` and `collect_nav_demos.py` standalone scripts keep native by default and take explicit `--physics cv`. Stand settings are reset when the world is loaded. **In a normal game, switching CV ↔ legacy to 20/22 m is left.**

`navdemos hero near|keep` it allows you to leave the hero at a remote point in the `drive`; `drive-current` retains its former heroic positioning. `navdemos kill-slot SLOT AFTER_MS` — single check of population death: full-time `setRagdollDown(true)` / `prepareRagdoll()`, de-external controls and full world bar for `ZS_Dead` before closing and resetting.

**The teacher’s historical records and the student’s previous measurements were on mixed physics.**  NPC started on CV, after moving away from the hero legacy. In the old test trip, the change occurred on the 85,6 s. the first difference of the posture with a constant CV - on 85,7 s The first comparisons were tested by different controllers, not by population breakdowns. [Historical numbers](counterexample.json) preserved; all new trips of the teacher and student are made with compulsory CV. The old 19/27 number cannot be directly compared to the new 33/60: both pairs and physics have changed.

### Record and couples

`episodes/<номер>/samples.bin.gz` — NAVDEMO v2, including the teacher's response.  `samples.jsonl` describes the action and reward for the next `[time_ms, next_time_ms]` interval, including the last one:

- `progress_cm` — previous length of Detour from physical legs to target minus current;
- `arrived`, `blocked`, `fall_damage` (HP decrease in the fall interval), `death`;
- `jump`, `climb` — selected keys for penalty for attempts;
- `time_ms` — factual interval;
- the length of the path, the validity of both boundaries, `terminated` / `truncated`, logits and log-prob.

In invalid Detour, the last distance is held, and both affected intervals receive `path_valid=false`: they must be masked during training. In new verified records of such intervals **0**. No weights of awards were given. There are also `actions.txt`, `trajectory.txt`, `known-paths.jsonl`, episode metadata, and population. `RECORD=0` turns off the steps streams, keeping the results and profile.

[`scripts/nav_rl.py`](../../../scripts/nav_rl.py) generates named pairs across six seed districts, checks the full Detour path and eliminates past pairs in both directions. New 60 training/test pairs and 300 test candidates do not overlap with **206** previous unoriented pairs; test candidates also do not overlap with these 60 trial. The list is fixed by file. For the next generation of training, you need to include `--exclude` whole `reports/navigation` (The test is frozen), the old lists BC and `cv-test/holdout.jsonl`.

## 1. Speed

All right NPC - under the policy of the round 2With an eye and a memory `sample`without a footstep record. The world is 30 Hz, the solutions are every 100 ms, the window is 20 from the game. "Collect" excludes the creation of actors and the first N decisions "The script" includes reset saving and cast creation, excluding the initial runner download and grid. several times runner A parallel window is used, not the sum of time.

The first four lines are the previously executed **forced CV** matrix, that is, with accepted physics. At the user's instruction, only the last point on the final code is repeated. [Initial matrix and profiles](speed-cv-probe.json), [final 8×100](speed-cv-final.json).

| NPC in runner | Runner | Decisions | Collection, decisions/s | Scenario, decisions/c |
|---:|---:|---:|---:|---:|
| 20 | 1 | 4 000 | 306,09 | 238,49 |
| 50 | 1 | 10 001 | 389,98 | 339,21 |
| 100 | 1 | 20 003 | 420,31 | 385,26 |
| 100 | 4 | 80 010 | 1637,46 | 1503,12 |
| **100** | **8** | **160 021** | **2463,61** | **2302,28** |

Best N — 100. Even the entire call with the initial download took 76,168 s the: **2100,90 decisions**.  1000 threshold passed. Final `0087e4d8f897`: `gq batch`, 28 streams, `MemoryMax=12G`, without GPU, on a shared machine. Eight runner live together 800 NPC; 60 test pairs are used cyclically, so some starts are repeated. All slots have independent states.

## 2. Equivalence and removal from the hero

The first ten [trial-file](train-pairs.jsonl) pairs were taken in advance, without selection based on the results: this is the market area. Each is executed by four separate rides after reset of the same save with seed **18102026**, the same weights and limit **240 with**. Next, the hero stands in 500 cm on Z from the start; far `NW_FARM1_ENTRANCE_01`. The minimum distance to the far hero on all trips is **139,15 m**, required ≥100 m.

In each cell below `drive` and population N=1 gave **equal** timing. Maximum time error: **0%**, the maximum difference of all recorded positions — **0 cm**. The × sign means timeout.

| pair index | Nearby drive = N=1s | Far drive = N=1s |
|---:|---:|---:|
| 0 | × 240.000 | ✓ 187.133 |
| 1 | × 240.000 | × 240.000 |
| 2 | ✓ 143.233 | ✓ 130.667 |
| 3 | ✓ 149.800 | ✓ 149.267 |
| 4 | ✓ 31.300 | ✓ 30.100 |
| 5 | ✓ 157.267 | × 240.000 |
| 6 | × 240.000 | × 240.000 |
| 7 | × 240.000 | × 240.000 |
| 8 | × 240.000 | × 240.000 |
| 9 | ✓ 33.133 | ✓ 33.533 |

The yield is near and far — **5/10**. For four general successes, the long-range version is no slower than 5%. There is one loss of success (5) pair and one additional success (couple 0); it is reproduced equally in `drive` and population. The literal criterion "each near pair without losing success" is **exception**. User-authorized tolerance of one or two divergent pairs is saved; long-range improvements are not considered regressions. The symmetrical comparison is maintained separately and **pass-by**: [all results and trajectories](equivalence-cv.json).

Remote NPC updated to 30 Hz: both modes near 51 442 frame / 1 714 733 ms  51 921 / 1 730 700 ms. Active CV Counter – 51 357 and 51 839 frames, respectively; in the same position of the hero, both regimes coincided on these meters.

The three notable differences in near/far begin with **differential NPC**.  `learner_input()` entrance compared without world posture and teacher tips; eye and memory diverge until the first difference in action and trajectory. This is not proof of a stripped-down tic or a change in physics. The ID of the NPC seen in the eye record is not included, so a specific object is not assigned to the cause.

| Pair | First entry difference, with | NPC-rays near/far away at this moment | The first difference in action, with | First position difference >0,1 sm |
|---:|---:|---:|---:|---:|
| 0 | 0,1 | 2 / 0 | 1,3 | 1,4 |
| 2 | 3,0 | 1 / 0 | 20,2 | 20,3 |
| 5 | 5,5 | 1 / 0 | 132,5 | 132,6 |

[Differences in entrances](input-divergence-cv.json). For a couple 5: `NW_CITY_MERCHANT_PATH_12` → `FP_ROAM_CITY_SHEEP_02`; near success over 157,267 s, far away timeout. When you first travel to 132,6 with a difference in position 0,514 cm; on 133,5 s - 27,879 cm. No additional changes in the eye or walking were made.

## 3. Awards, sampling and resetting

| Verification | Result |
|---|---|
| NAVDEMO v2 ↔ action ↔ reward | **20 episodes, 34 458 decisions**; the number of records, times, applied keys and last intervals coincided |
| Log-prob C++ ↔ NumPy | max **7,76919×10⁻⁹**, admission 10⁻⁴ |
| The progression is equal to D of the beginning - D of the end | all 20 episodes; max  **0,000044 cm** divergence after JSON rounding |
| The amount of promotion is equal to D at the beginning ± 5% on successes | **8/10 succession**; two entries of one short pair give **6,030% / 6,086%**, the literal threshold is not met |
| Unable Detour in verified intervals | **0** |
| Real Death and the Next Episode of the Same Slot | death at 400 ms, closing at 433 ms; performed by `ZS_Dead`, the present ragdoll, HP=0;  HP **280/280**, starting position with **0 cm** error, no down/ragdoll/inAir/climb, GRU/memory/carrot/eye/keyboard clean |
| Selection and reward in the death chase | **15 decision-making**, death reward is exactly **1**, error log-prob ≤3,86×10⁻⁹ |

[Full background checks on records](recording-checks-cv.json), [death](death-reset.json).  GRU before death was non-zero, in the new episode - empty/zero before the first `step()`. Additional saved early collection of 20 NPC / 60 episodes/ 600 actions: [check-up](reset-check.json).

Short pair 3: `NW_CITY_MERCHANT_SHOP03_FRONT_02` → `FP_SMALLTALK_BEER_02`, starting length **1638,925 cm**. Remainder **98,827 / 99,748 cm** let's do it `drive` (<100)cm, but more than 5% short-route. The reward is accurately telescoped to the actual final pose; the rest was not added artificially and the radius of success was not reduced.  `check` team with the usual strict 5% tolerance rejects these two records; for a complete arithmetic/format check, the threshold of total progress was separated and all real errors were saved in the JSON. It is an open boundary of a given criterion, not a passed test ±5%.

## 4. Independent recruitment and student round 2

[Frozen 60 pairs](holdout-cv.jsonl): ** 10 for each district**. Generator: seed **18102027**, 300 candidates, by 50 per district, excluded old pairs and trial set.  **v2, CV** teacher, 240 limit with: first ten successes in the initial order of the district. His team is `navdemos start-v2`, a common performer with `drive`; the teacher determines the actions, the samples from softmax he does not have.  **81 try** required, no shortage required. Parallel selection does not change the order within the district. [Selection](qualification-cv.json), [try](teacher-attempts-cv.json).

First, the selection of all districts is completed and the immutable `holdout.jsonl` is recorded, then the student is launched. Weights were not used in qualifying; the couples did not change after the student’s results. This set and its successful teacher records are further intended to be **final measurements only**, not for teaching, tuning awards or weight selection.

Student: `/home/kaifaty/gothic-ai/nav-bc2/round2/run/policy.navbc`, SHA-256 `2c6623d9adfe3930737d4a6fda59c7f75c781c1556d4a652f7d22b5ecf23132a` (before and after measurement the same). **Current `drive`, one NPC per runner, argmax, CV, 240 with**, without DAgger: beta=0, teacher-based decisions **0**. Eight independents runner; before each reset pair of preservation.

Time – median of successful/all trips. `blocked` — previous driving metric: in the window 3 c the incremental input ≥1,5 c, and horizontal displacement <50 see "Turn" – the proportion of decisions with a turn without forward/strafe. The last column is the number of episodes with at least one 3 window with a displacement of ≤25 cm, including a rotation and a simple; it's not a substitute `blocked`.

| District | Teacher: Successes/Attempts | Apprentice: Got it | Time's up | blocked, with | Episodes blocked | Turn, percent of decisions | Small displacement ≥3 s, ep. |
|---|---:|---:|---:|---:|---:|---:|---:|
| Port port | 10/12 | 3/10 | 43.500 / 240.000 | 361.8 | 3 | 48.26 | 7 |
| Lobart | 10/14 | 8/10 | 50.666 / 53.333 | 222.1 | 3 | 28.55 | 4 |
| Market | 10/13 | 3/10 | 21.867 / 240.000 | 641.5 | 4 | 31.51 | 7 |
| nahar | 10/13 | 6/10 | 38.367 / 43.150 | 532.6 | 5 | 6.62 | 5 |
| Port streets | 10/11 | 7/10 | 38.767 / 60.883 | 193.6 | 3 | 13.57 | 6 |
| Upper quarter | 10/18 | 6/10 | 92.034 / 216.517 | 3.2 | 1 | 44.34 | 5 |
| **Totally** | **60/81** | **33/60 (55%)** | **38.767 / 154.284** | **1954.8** | **19** | **31.70** | **34** |

[All metrics and 60 episodes](learner-metrics-cv.json).  **46** of blocked intervals, maximum — **230 with**; 84 small-shift windows in 34 episodes. All 27 failures ended in the limit: on the latest 10 s the **25** — `no_motion`, **1** — `local_motion`, **1** — `moving_at_timeout`. Definitions and reference values are stored in the data; episodes were not excluded.

## Checks and data on Ryzen

- Linux, `gq batch`: collected by `Gothic2Notr` and `gothic-body-runner`; final CV speed, 40 comparative trips, real-life reset death, 81 pair qualification and student measurement at all 60.
- `scripts/tests/test_nav_demos.py`, `test_nav_drive.py`, `test_nav_rl.py`: **75 passed  1,19 with**. Exclusions and pair order, softmax, record corruption, clock/keyboard, resume physics, separate runner outputs, four comparison modes and polluted reset detection.
- Mac: final **compilation** both targets finished with code 0. The game and the models didn't start.  pytest and e2e are not fully operational.

All paths are lower relative to **`/home/kaifaty/gothic-ai/nav-rl/`**, the runner paths are transmitted by absolutes:

| Path | Contents |
|---|---|
| `source/`, `build.sh` | source and repeatable assembly |
| `train-pairs/pairs.jsonl` | 60 steam population and comparison |
| `speed-n{20,50,100}-r1/`, `speed-n100-r4/` | baseline CV |
| `cv-speed-n100-r8/` | repeat 8×100 on the final code, profiles |
| `cv-death-reset/death-population/episodes/` | slot death and next clean episode, NAVDEMO and awards |
| `cv-equivalence/{drive-near,pop-near,drive-far,pop-far}/` | all 40 trips; pairs in `selected-pairs.jsonl`, results/checks/input differences near |
| `test-pool/pairs.jsonl` | 300 candidate Detour; non-final |
| `cv-test/holdout.jsonl`, `cv-test/teacher/` | frozen 60 pairs and all 81 new CV teacher attempt |
| `cv-test-drive/drive-workers/w*/dagger/validation/` | all 60 student records;  `dagger` is inherited from `drive`, DAgger is turned off |
| `cv-test-metrics/metrics.json` | final and district metrics of the student |
| `cv-*.sh`, `cv-*.log`, `nav-rl-cv-mac-{configure,build}.log` | teams and logs of assemblies, inspections, runs |
| `equivalence-attempt1/`, `equivalence/`, `test/teacher/` | preserved history of comparisons and selection in old/mixed physics; new results are not used |

Final bids: Assembly and death `7c468e7ce292` (6 flow/8G), speed `0087e4d8f897` (28/12G), teacher `c06c522742af` (20/8G), 40 trip `7db796125191` (8/4G), checking records and final aggregation `61aec791dd2d` (8/4G)pupil `d54dccbdc4d4` (28/12G). Aggregation repeated from finished records without repeated trips: far improvements separated from regressions; all symmetrical deviations are preserved. At the same time, no more applications were made **12G**. Before the run was carried out `df -h ~`; other people's folders and training of the combat body did not change.

After completion, their own `build/` on Mac and RyzenSources and data are left behind. To play back, first perform `build.sh` through `gq batch`.  `cv-qualify.sh`, `cv-equivalence.sh`, `cv-speed.sh`, `cv-drive-test.sh`, `cv-check.sh` scripts keep accurate commands with absolute paths; they are also run by individual `gq batch` applications, in total ≤12G. For a new test measurement, a new `drive` output directory with the previous one is needed `holdout.jsonl`; qualifications and matching after evaluation are not repeated.
