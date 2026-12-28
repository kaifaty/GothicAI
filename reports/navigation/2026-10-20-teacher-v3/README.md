#  v3 — 20 October 2026

**The main bottleneck is the representation of the eye and memory.** When replacing only memory cards with a true raster, the same planner and performer improve the result on fixed purposes with a real raster 20/60 up to 48/60. The honest v3 criteria itself did not pass: the points stopped after the second attempt, the student’s training did not start. The oracle is used only for map comparison.

The results are rechecked for the stored `oracle-experiment/metrics.json` and `oracle-experiment/coverage/metrics.json`. Brief numerical unloading — [results.json](results.json). In the final course, new game runs were not performed.

| Purpose and metric | v2, net Detour | v3, raster-fly | v3, pupil | The criterion of honesty v3 |
|---|---:|---:|---:|---|
| Points beyond familiar roads, successes | 30/30 | 22/30 (73,3%) | 10/30 (33,3%) | ≥80% succession v2; passed |
| Visible objects, successes | 30/30 | 26/30 (86,7%) | 10/30 (33,3%) | ≥80% succession v2; passed |
| "Follow", time in 2–5 m after approach | 14,82% | 64,60% | 28,04% | ≥80%; passed |
| "Approach", approach to 2 m | 9/18 | 7/18 | 6/18 | ≥80%; passed |

For static purposes, the oracle is approaching substantially v2; the remaining 12/60 failures keep the work for map plan, execution, and sampling. The geometric bar of v2 is not carried over to the following: its pursuer is always walking in step.

## The Integrity Device and Contract

[`NavMemoryTeacher`](../../../Jivat/common/navmemoryteacher.cpp) accepts only `learner_input()` and its state: eye, body, previous keys, roads, goal and full near/far from the NAVDEMO v2. Near — 64×64  25 cm, far — 100×100 by 2 m. World Position, Detour and Object IDs are not included in this interface.

- A* re-planned on each decision 10 Hz. Any non-zero value of wall/ledge/drop/water/movable closes the cell; obstacles extend over body radius with 15 cm. The unknown is passable with a price × 4 relatively free.
- On the familiar part, the route leads to the carrot. For the familiar, for the current goal. For `beyond_known=1` objects and motion, the carrot matches the target; familiar roads not used.
- Under the body removed additional inflating, the initial danger remains. At a dangerous start, a free cell up to 1 m is searched and the exit back or sideways is checked. With emphasis and plan behind the back, real `forward=-1` and `strafe=±1`; jump/climb always off. The hysteresis of the plan was not added: without changing the egocentric framework between decisions, it could not be correctly transferred.
- The goal of the moving scenario is updated on each decision. The script is set by the unchanged seed, start, route and target template. The current pose and the name of the target node allowed by the engine do not determine its identity.

The replay [`gothic-navmemoryteacher-contract`](../../../Jivat/tests/navmemoryteacher_contract.cpp) saved compares all eight key fields and the chain of previous actions after resetting for each episode:

| View of the objective | Episodes v3 | Repeated decisions | Keyboard discrepancies / previous actions |
|---|---:|---:|---:|
| Points, second attempt | 30 | 50 184 | 0 / 0 |
| Facilities | 30 | 49 961 | 0 / 0 |
| Follow-up | 18 | 41 540 | 0 / 0 |
| Approach | 18 | 11 502 | 0 / 0 |
| **Totally** | **96** | **153 187** | **0 / 0** |

 1000 requirements for each type of solution are met with reserve. Numbers are taken from `contract.json` stored, their matches with the `episode.json`. Counterfactual recount of old inputs by the corrected scheduler below separately from this contract.

## Selection of scenarios

The same 96 scenarios are recorded: 30 points, 30 objects, 18 sequences, 18 approaches; episode limit 240 s The points are taken from PPO training pairs, where v2 has passed more than 30% physical path `beyond_known`; five for each of the six districts. All the static scenarios selected have been successful v2. Sources of exceptions – `holdout-cv.jsonl` and validation `nav-ppo`.

Objects selected from 18 371 candidate by 30 different places: entrances, mill, passages. Ground path and circumvention required: Detour/direct ≥1,5 **or** straight impassable. When expanding the selection, the beam to the edge of the entrance is allowed, up to 65 cm from the center: among the selected **19 visible in the center, 11 - only on the edge**. Reasons for filter drop-out: 14 835 not visible, 1430 without necessary bypassing 855 with unsupported start, 7 without full path, 18 with failure v2;  1196 geometric candidates not required to run v2. These counters are not equal to the independent frequencies of each defect.

Partition of objects by place, movement by area, with fixed seed (base seed scenarios 19102026). Actual composition:

| Type | Train | Validation | Test |
|---|---:|---:|---:|
| Points from training pairs | 30 | 0 | 0 |
| Objects, different places | 17 | 0 | 13 |
| Follow-up, different areas | 12 | 3 | 3 |
| Approach, different neighborhoods | 12 | 3 | 3 |

Limitation of the case: there are no qualified objects in validation; the next collection will need to be re-sold. Thirty points – Diagnostic training sample, not independent generalization test. In this study, the results of three teachers are compared on a complete set of recorded data;  test selection was not used to customize the student.

## Points: two attempts and a stop

| Attempt v3 | Success against 30/30 v2 | Average time, with | Path / Detour | Perseverance | Back up | sideways |
|---|---:|---:|---:|---:|---:|---:|
| First, stock 30 cm | 8/30 (26,7%) | 170,7 | 2,08× | 216 | 646 (1,26%) | 4142 (8,09%) |
| Last, corrected start and 15 cm | 10/30 (33,3%) | 167,3 | 3,99× | 409 | 4869 (9,70%) | 12 673 (25,25%) |

Averages include failures and timeouts. Stresses - preserved `blocked_spans`;  Detour – the average of individual relationships. Reduction of stock and exit from the start allowed more movement, but often added loops instead of achieving the goal.

A review of all 22 initial failures revealed `start_not_found` in the **215/350** of the selected frames: extended obstacles closed the body's own cell. Additional: near/far — 135 personnel;  30 cm closed the target with the open version of 0 cm in the 41 frame, the 15 cm reserve opened 26 of them; plan switching noted in three episodes. The start fix was the only second attempt allowed.

After her:

- On the same **old 350 inputs**, counterfactually: **215 → 11** `start_not_found`. It's not comparing old keys to new ones.
- V **new 50 184 solutions**: **5366 (10,69%)**; in a new diagnostic sample of tails — **55/330**. Different denominators don't come together.
- Of the 20 failures, nine failed `beyond_known`. At the beginning of the longest stop, ten were still on the familiar part, the median of the road remainder 37,3 m. Ten began the emphasis at `beyond_known=1`: six confirmed the last familiar node, the median distance to it on XZ 15,6 m; four previous nodes have not been confirmed because this mode was already at the start.
-  `beyond_known` section length by successful v2: median **8,2  v3 / 24,6 successes are failures**.  v3 itself passed on such 10,4 / 56,9 m sections, including loops. Transmission begins to 6 m **beforehand** by the last known node; it is not the distance after it has passed.
- In the exact frame of the beginning of the 18/20 focus, failures have a memory-memorized near obstacle, 10/20 is an unknown current memory target; eight intersect. Context of the beginning: 19 next to the remembered obstacle, one undefined. Clean frontier not proven; later forgetting does not explain the beginning of the emphasis.

Repeat remained below the stop threshold 50% from v2. The dot teacher didn't change anymore. Objects and motion are then checked separately at the user's direction.

## Map comparison and memory coverage

The oracle substitutes the raster of Detour ground polygons in **same** near/far. No unknown; outside the polygons - dangerous. The height, connectivity of the floor and surface breaks are taken into account;  jump/climb transitions do not reveal land. Erosion of Detour radius 20 cm and v3 15 cm.  v3 plan and keys frozen. Save 96 honest v3completed 96 v2 and 96 oracles; the finished episodes were not repeated during the continuation. The oracle does not produce NAVDEMO.

For static purposes:

| Set | Teacher | Average time, with | Middle way, m | Path / Detour | Perseverance | Back/side, solutions |
|---|---|---:|---:|---:|---:|---:|
| Points | v2 | 56,2 | 46,3 | 1,43× | 31 | 0 / 0 |
| Points | v3-oracle | 91,3 | 40,4 | 1,38× | 24 | 1389 / 4118 |
| Points | v3-memory | 167,3 | 114,5 | 3,99× | 409 | 4869 / 12 673 |
| Facilities | v2 | 45,6 | 36,8 | 0,99× | 2 | 0 / 0 |
| Facilities | v3-oracle | 69,2 | 39,7 | 1,02× | 26 | 97 / 199 |
| Facilities | v3-memory | 166,5 | 107,7 | 3,74× | 363 | 1050 / 10 211 |

Averages include all episodes; ending next to the goal allows the path ratio to be slightly less than one.  v2 on objects has one climb solution in one episode; both v3 jump/climb absent.

The coating is considered **on the paths of honesty v3**, not by oracle. Fixed sample of 1 Hz with seed 20102026 plus the latest solution 15 413 frames, 13 662 suitable corridor. Others include 1200 shorter than 5 m, 182 incomplete, 241 with transition, 128 without suitable support. Corridor - 5–15 m along the current true path, radius 15 cm. Near and far is not duplicated. Repeated observations of one cell at different times are considered separately.

Isa **627 800 true-passable observation cells**:

| Memory | Number | Share |
|---|---:|---:|
| Freely | 325 533 | **51,85%** |
| Unknown | 243 491 | **38,78%** |
| Dangerous, though passable | 58 776 | **9,36%** |

In the corridors, memory marks dangerous 79 886 from 710 330 observation cells; **58 776 / 79 886 = 73,57% its dangers are false** rustic. It's a different denominator than 9,36%. A cell is considered dangerous in any non-zero dangerous channel, unknown in zero confidence or free, free in both positive and no danger.

The standard here is a static ground grid: it doesn't count the living NPC. Therefore, the coincidence of movable with the passable raster does not in itself prove an eye error. The three main examples below are discussed drop, ledge and wall; in the illustration, there is a moving obstacle.

| Layer/exodus of honesty v3 | Free amongst the passables | Unknown | Falsely dangerous | False among all the dangers of memory |
|---|---:|---:|---:|---:|
| Near | 52,42% | 39,80% | 7,78% | 76,86% |
| Far | 42,28% | 21,58% | 36,14% | 63,66% |
| Success, 26 episodes | 55,97% | 34,92% | 9,11% | 77,76% |
| Failure, 70 episodes | 51,56% | 39,06% | 9,38% | 73,30% |

For the following outcome is determined by the threshold 80% after the first encounter: everything 18 honest v3 he didn't pass. In the success lines, therefore, 10 points + 10 objects + 6 approaches. Complete breakdowns by type and outcome - in `results.json`. On far, there are fewer truly passable cells, and the proportion of falsely closed cells is significantly higher. The total fractions are weighted by the number of cells, so near, with its small cells, dominates; it is not an estimate of the area of the world, nor is it an independent statistical test.

### Where are the false dangers

In existing dangerous channel counters: drop **33 971**, ledge **16 698**, wall **30 653**, movable 2492, water 899. Channels cross; these numbers include both true and false dangers. A separate global false counter for each channel was not maintained. The following are specific false positives of drop, ledge, and wall on stored traversable cells.

The memory code compares the height of the memorized earth to **leg-height**, not to the neighboring cell: the drop up from 50 cm gives ledge, down from 50 cm — drop ([code](../../../Jivat/common/game/navigationmemory.cpp#L268)). So a smooth traversable slope with a total difference of 0,5 m to 10 m can become dangerous, although there is no local step there. Additional drop arises from Clearance more than 50 cm below the legs in the absence of a fresher normal Ground ([code](../../../Jivat/common/game/navigationmemory.cpp#L279)). When transferring the map to a new grid, the dangerous channels are combined as a maximum; A non-zero signal also closes the cell. These are explainable mechanisms and their contribution to total 73,57% is not separately measured.

One raster can not reliably call the surface a staircase or a rock. Example signatures distinguish between measured elevation difference, Detour permeability and hazard semantics hypothesis; images do not replace the geometry of the scene.

### Why the unknown is still ahead

**The free beam is marked along the way.** DDA fills Free and Clearance in intersected XZ cells before hitting, but does not fill the gaps between the rays ([code](../../../Jivat/common/game/navigationmemory.cpp#L154), [record](../../../Jivat/common/game/navigationmemory.cpp#L186)). Ground it only appears at the end point of contact with normalY ≥0,7 ([code](../../../Jivat/common/game/navigationmemory.cpp#L217)). Air visibility does not confirm the surface of the floor.

The eye has 238 directions: 17 yaw × 14 pitch in step pitch 10°. For a horizontally directed head with a height of 1,8 m above a flat floor, only the −10° row falls into the floor in the 5–15 m range, approximately at 10,2 m. This is a geometric illustration of sparseness, not a measured frequency of all recorded rays: the real posture of the head changes. The gaps, occlusion and map transfer leave holes.

 **everyone**: Unknown 279 887 corridor observation cells from 279 937 (99,982%) have confidence=0,  50 is a positive confidence for the free=0. This indicates the absence of current evidence, not a mass ban on writing Free. Separately, the eye with empty fresh near can return the old far ray: the memory checks `sampledAtMs` and passes it therefore such near it doesn't update it every time 100 ms. waiting far- Updates 500 ms ([eye-opener](../../../Jivat/common/game/navigationeye.cpp#L151), [memory](../../../Jivat/common/game/navigationmemory.cpp#L114)). Forgetting and quantization are also taken into account; the share of each source of holes is not established.

NAVDEMO it stores the distance, type, normalY and age of the beam, but not its world-wide origin/direction. Therefore, the exact world endpoints of the old far rays from these records are not restored. The next step is to change the view of observation and memory: local bias/connectivity of adjacent surfaces instead of absolute drop from the legs, coordinated processing of fresh near and assessment of surface coverage. In this PR, the eye and memory are only readable.

The three selected drop / wall / ledge frames have a 75 / 79 / 120 hits the ground from 238 directions. Of them, with a record **three-dimensional** range 5–15 m-simple 0 / 5 / 10, median range - 1,28 / 2,47 / 2,24 m. In these frames, the gender measurements are concentrated near NPC. This is an observation of three frames, without transferring its frequencies to the entire set and without substituting the horizontal distance with the beam length.

## Examples from above

The maps show the truth only where the corridor samples have already been preserved. The rest of the background does not mean obstruction. The Master’s Path, the current plan from memory, and the true path preserved are all different in legend; no additional gaming requests were made.

### False drop

![Memory and the Preserved Truth: drop](figures/false-drop.svg)

`object-15cce3111679129f`,  133, 13,3 s: 51 from 66 corridor cells falsely dangerous; drop it is activated in 52 cells. The true path passes through the dangers noted.

Specifically near `[34,54]` at a distance of 5,66 m: true gender on **214,79 below-foot**, memory on 224,68 cm below. The neighboring passing cell through 25 cm above only **0,315 cm**.  drop source – large absolute difference from NPC at almost flat local area. The shape of the entire descent to it is not established. Among the truly passable cells in this frame, 51 is falsely closed from 65.

### False ledge

![Memory and the Preserved Truth: ledge](figures/false-ledge.svg)

`object-39a83107a39adc9e`,  877, 87,7 s: 17 from 47 cells falsely dangerous; ledge trigger 17. High altitude must be distinguished from the local impassable step.

Near `[40,12]`  5,32 m: True **+59,92 cm** floor to the feet, remembered **+51,74 cm**; neighbor 25 cm lower than the **0,354 cm**. This is a direct example of closing a locally almost flat floor due to a general rise. One false cell also has wall: the channels intersect.

### False wall

![Memory and the Preserved Truth: wall](figures/false-wall.svg)

`point-0156131ae7538da6`,  52, 5,2 s: Nine of 72 cells are falsely dangerous; wall kicks in at ten. The difference between discrete memory obstacle and passable corridor is visible.

All nine are false wall are near on 6,39–8,50 m; true **+9,82 cm** floor to the feet, no remembered height. This case cannot be attributed to the absolute altitude threshold. The source of wall — wall, canopy, cell transfer or collision — is not identified; among the passable cells falsely closed 9 from 66.

### Follow-up

![Follow and distance to target](figures/follow.svg)

`follow-e6ef2cb27a9149ba`, solution 490, 49 s The distance graph complements the top view: in this episode, an honest v3 spent the required 71,36% time range after the close encounter, below the distance 80%.

### Successful indirect route

![Successful bypass: plan, teacher's path and Detour](figures/successful-detour.svg)

`point-534e7c999f7ea3c6`, solution 112, 11,2 s Save true path - 28,17 m vs 16,12 m directly (1,75 x, six angles); the episode is completed with 157,5. Shown and hinges v3. The type of obstacle is not established. Among the ten successful objects, the Detour/direct ratio is only 1,00–1,04; they don't prove a big rock bypass, so they don't have that signature.

## Moving goals: first correct the setting

U v2-follow **42 103  42 103 solutions – step, no running**. Goal alternates running and step along the route sections. The oracle's running is on 13 045/42 103 decisions, in memory, in 20 301/41 540; in current v3 it depends on the target motion latch and distance greater than 4 m.  15% →65% gap is not entirely attributed to the map: v2 and v3 have different tempo rules. Oracle comparison: Memory retains the same controller v3.

In approach, the goal always goes a step with pauses 2–4 s  **same-nine seed in all three modes** has `target_down`: the target is dead or unconscious, not just stopped. Therefore, "target runs faster" does not explain 9/18 in the approach. The created target remains vulnerable, `cheat god` protects only the hero; the stored metrics do not allow to divide the cause into the original state, alien damage, fall and water. These nine cases are retained in common denominator. Among the remaining nine v2 came in 9/9oracle, in 7/9memory, in 6/9; this is an additional incision, the main result remains 9/18, 7/18 and 6/18.

Proposed for the next task:

1. Run stalker when lagging more than 5 m, return to step in the range with hysteresis; maintaining the distance of 2–5 m and the ability to catch up with the running target. Speed should depend on a steady lag, not just a short latch of movement.
2. If the target has barely shifted 2–3 s, but its active portion is further than 2 m, repeat the projection and planning of the **her own** path or select the next available node. Now the next section command is issued only after the release of the queue and the approach to 1,2 m; the stuck purpose of such an event may not be. Target position for stalker is already recalculated 10 Hz.
3. Check the viability and ground start of the target before measurement, separately note the loss of the target and the reasons for stopping. After correcting the setting, compare all three modes at the same pace and re-apply the thresholds. The setting and controllers have not changed.

## Records and checks performed

On Ryzen in `~/gothic-ai/nav-demos-v3/`:

| Group of available examples | Episodes | Decisions | Back up | sideways |
|---|---:|---:|---:|---:|
| `examples/point/`, only successful points | 10 | 4217 | 153 (3,63%) | 785 (18,62%) |
| `v3-visible/object/` | 30 | 49 961 | 1050 (2,10%) | 10 211 (20,44%) |
| `v3-visible/follow/` | 18 | 41 540 | 3914 (9,42%) | 8822 (21,24%) |
| `v3-visible/approach/` | 18 | 11 502 | 621 (5,40%) | 2410 (20,95%) |
| **Summary of examples** | **76** | **107 220** | **5738 (5,35%)** | **22 228 (20,73%)** |

Source 30 points of second attempt (50 184 decisions) are kept separately in `v3-retry/` for diagnosis, the first attempt is in `v3/`;  `examples/point/` only links to ten successful records. On objects and movement also saved unsuccessful episodes. The shares back/sideways overlap and do not add up to the share of unique solutions. The body demonstrates exits from the focus, but the target tasks in general are not accepted for training.

 NAVDEMO v2, 173 838 bytes for uncompressed solution with full near/far. The saved `nav_demos.py check` passed: `v3-visible` — **66 episodes / 103 003 decision**, `examples` — **10 / 4217**, `validated=true`, and both JSON.  visible metadata catalog takes up 1,69 GB, successful point files – 58 MB; example catalogue refers to source codes without duplication. Total recorded volume of experiment and records after calculation of coverage - 4,59 GB, below the budget of 15 GiB. In the oracle catalog of only actions, trajectory and metrics, NAVDEMO is not.

 Ryzen tests were performed earlier by applications of this task: the engine assembly and runner **RelWithDebInfo**; 22 self-test  v3 contract, v2, NavMesh and 12 raster checks.  `6f69e0eb720f` has passed 80 targeted Python tests; after correcting the moving identity of `444db95c75a9` — 70 target tests. Final replay of saved honest decisions – zero discrepancies, as in the table above. Total pytest and General e2e Regression Not Started.

Finals **compilation Mac** it also went through `RelWithDebInfo`, AppleClang 21, Darwin arm64, `Gothic2Notr` and `gothic-body-runner`, two streams, output code 0. Collected programs were not launched. The engine's source code hasn't changed since. Theirs `build/` on Ryzen and `Jivat/build/` here worktree removed after completion of work; records and metrics retained.

Five illustrations are made from preserved entrances and corridors; [script](../../../scripts/nav_teacher_v3_report_figures.py) can extract exactly these five frames and repeat the drawings without playing. The sample illustrates the mechanisms rather than estimating their prevalence. A full report with SVG and JSON is less than 1,5 MB in the git.

The full primary results remain at Ryzen in the `~/gothic-ai/nav-teacher-v3/`: `campaign-metrics.json`, `retry-metrics.json`, `point-retry-analysis/summary.json`, `qualification-expanded.json`, `visible-navdemo-check.json`, `examples-navdemo-check.json`, `oracle-experiment/metrics.json`, `oracle-experiment/coverage/metrics.json`; scenarios — `expanded-scenarios.jsonl`. The latest experimental results obtained by **444db95c75a9** application with continuation of finished episodes. SHA256 the data set and runner are shown in [results.json](results.json).
