# 10k NPC after the collision index: what job to clean next

**29 november.** The 33 ms mentioned below is the previous test bench threshold 10k. The game’s goal and the next architectural step: [million 120 FPS](million-at-120.md).

28 november 2026. **The result of the coordinated run: the next goal is to request the capsule to the geometry of the world while bypassing the obstacle.** After mass failure of the support they take 40,07 ms / step, short performer Society — 7,84 ms / step. [Discussion of the run and a specific place in the code](#measurement-result-10k). The initial study on `93e8476c5` below is done on saved runs and local arithmetic sample.

## What has changed in the diagnosis

Control - `society-walk-a-10k-off`: 11 053 NPC, collision cells on, Society walking off, seed 73106.  `frameprofile.csv` is the line after spawn (`frame` - step clock in MS);  `34` begins with the world before the spawn. This is the first 1,5 seconds of a simulation, not an established city.

| Window | Steps | Logic of Peace, MS/Step | Of them Full | Of them Simplified |
|---|---:|---:|---:|---:|
| 67–167, before mass failure of support inclusive | 4 | 228,11 | 50,40 | 171,98 |
| 201–1534, after-failure | 41 | **100,17** | 16,89 | **75,98** |
| The window | 45 | 111,54 | 19,87 | 84,51 |

- **It's not thousands of re-checks of the same sex.**  `game.log` 3 089 failures in `tick=167`, one at `1167`; 3 090  `world_id`, 3 090, different pairs of recorded start and end coordinates. 2 228 if there is no continuous support, 862 times the support led to another floor.  [motion code](../../../Jivat/common/world/objects/npc_movement.cpp) `fallbackSimpleMovement` gives the current action to the native body; `clearGoTo` flag off. Therefore, 129 750 flag ticks are not 129 750 floor profile builds. Even if you zero out the **everything** of the first four steps, and keep the next steps, the average is still the same **91,26 ms**. Cash of entry errors doesn't solve the problem.
- ** Society coverage is already sufficient to test the idea.** Direct ON replaces 165 055 from 417 025 tics Simplified (39,6%),  3 668 average per step.  **0** missed between deadlines: step of the world 33–34 ms, period 33 ms. [Dispatcher](../../../Jivat/common/world/worldobjects_npctick.cpp)  `dt >= period` makes parked people ready, and [performer](../../../Jivat/common/world/worldobjects_societywalk.cpp) checks the camera’s condition and interest again. This A/B checks the price of a tick body replacement, but not the price of an event schedule.
- **Budget to target:** I need to take 78,54 ms. With Full and other logic unchanged, Simplified would have remained 5,97 ms, meaning it would have had to remove 93% of its time. To make this *only* the current allowed steps, everyone must save 21,4 µs. For scale: in the previous build without **whole** cells, the graph class cost 23,23 ms/step, or 3,95 μs/tick. This is a historical landmark, not the upper limit of the new assembly. In `far_*_ms` cell runs zero: class profiling was turned off. Neither the old 99,4% nor all current 84,51 ms can be attributed to physics or to the coming world.

## What it takes to walk on time

Checked the simplest version of the term: calculate the position from the beginning of the rib with one large `dt` and wake up on the predicted step of arrival. For 6 804, the edges of the unloading took both directions and four walking speeds of five mass symbols (84,4–125,7 cm/s). Two calculations on `float32`: the sequence of steps 33/34/33 ms and one step from the beginning for the same total time. Projection formulas, displacement restrictions and 0,01 threshold see from [`advanceSimpleEdge`](../../../Jivat/common/world/objects/npc_movement.cpp).  **first step** is compared, not the average error in centimeters.

| Outcome of the forecast | From 54 432 combinations |
|---|---:|
| Same step | 53 370 |
| Step up early | 686 |
| One step later | 376 |

For example, `NW_TROLLAREA_PATH_69 → NW_TROLLAREA_PATH_68`, 99,7 cm/s: the sequential formula reaches the top at the step **444**, a single calculation - at the top of the equation **445**. It is an isolated flat X/Z model at export coordinates, without relief, turns, changes in speed and interactions; 1,95% — **not** play-frequency. But even in this particular case, a one-time calculation is not equivalent and is not suitable for assigning the exact time of the armor.

If the price of the walkers justifies the continuation of A, Society must own **check-in**, and the top still must confirm the native step. The first option I would do is a delayed **same-sequence `dt`** execution for the already aligned going to the nearest event: edge edge boundary, speed/layer change, class term, position request, change of interest. Advancement inside the rib - pure arithmetic from the last accurate state; top, RNG and armor are executed in the native slot NPC. The predicted period can be taken with a margin, but to remove the last accurate anchor or to consider the reserve "one step" is not proven.

Critical contract here — **who sees the one who walks between the times**. [`implSetPosition`](../../../Jivat/common/world/objects/npc_motion.cpp) updates the coordinates of NPC and the physical body, marks the spatial cell; [physics](../../../Jivat/common/physics/dynamicworld_npc.cpp) reads the position of the body directly. One lazy `Npc::position()` won't cover a neighbor's search or beam unless the old cell gets a candidate back at all. Before skipping such records, you need a conservative volume of the covered segment (including profile height and dimensions) and an accurate recovery before reading: for the already passed native slot - for the current step, for the not yet passed - for the previous one. Turning the camera or entering the shadow should return the **up to** position of the first frame. Standard for verification - two NPCReading a person walking on different sides of his slot, then turning the camera and interrupting the route. Until the contract is ready, the publication of the position remains native.

 [Unreal Mass Simulation LOD](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-mass-gameplay-in-unreal-engine) has similar solutions: entities of the same level are assembled in groups with variable frequency. This is an argument for a particular time frame, but not a promise of determinism Gothic. The [spatial requests Box2D](https://box2d.org/documentation/md_collision.html) principle is useful for reading delayed movement: first, a conservative border returns candidates, then an accurate check. We already have the cells; no need to carry another tree to test the idea.

## One next run and the decision on its result

**Proposed new budget: 1 screenless `society-npc-scale` on dev-ubuntu, up to 15 minutes busy booth with assembly.** Same world, layout, 45 steps and both options `JIVAT_NPC_PAIR_BOUNDS_FIRST=1 JIVAT_SOCIETY_WALK=1`. Control of behavior and pure time - saved by direct ON. Diagnostic build time is not considered a win in itself.

1. During the study, supplement the existing [`JIVAT_FAR_CLASS_PROFILE`](../../../Jivat/common/world/npcfarclass.cpp). Now he only measures the full `Npc::tick`, selects the **after** class of him, and a successful short step passes the timer. At the input/output, separate `вошёл в fallback` from `уже в fallback`; the graph separates `короткий шаг` from the other tics. Verification of admission/appearance to be considered separately from performance, including refusals. Give the amounts and amounts separately for the first 4 and the next 41 step, without a line for each NPC.
2. In the same run to divide the nested price: constant fallback — `MoveAlgo` (native motion), inside it search for pairs NPC and contact with the geometry of the world; short step – `advanceSimpleEdge` with position publication and other support. Time invested does not add to parental. So one run gives not only an expensive class, but also the place of the next edit.  165 055 short steps, 3 090 inputs 129 750 flag ticks, same rejection messages and `world.json`.
3. **Rule of choice in advance:** priority is given to the highest *avoidable* article in 41 by the next step. For a separate implementation, I propose a **12 ps** threshold for the candidate’s costs: even removing half would give ~6 ms, and not the next 0,7 ms. If it is native contacts – reduce the work of a specific request with the same contacts, gender and order; it's a separate optimization of physics. If it is checks and escort of admitted going - make the deadlines according to the scheme above; mandatory records not to be recorded in potential savings. If only the construction of the first route is large, consider it separately as the starting peak.

There is also an independent, already localized smaller target. [`updateNpcPolicies`](../../../Jivat/common/world/worldobjects_walk.cpp) re-sort candidates because `updateNpcCell` marks **any** movement, even inside the far-off cell with the still hero. In recent 15 moves, **9 645** average policy candidates vs. **33–77** dash candidates; the entire policy area is **8,22 ms** (6,17 over full window, including cell upgrades). Based on the coordinates `start_waypoint` 10 960 from 11 053 NPC is tied to cells whose rectangle X/Z is entirely further than 60 m from the point of the hero; this is an assessment by anchors, not measuring real positions. Here it is enough not to assign a re-check of `AiFar2` when moving inside a known far-off cell; change of hero/his position, politics and entry into the border cell retain accurate checks. This is a small step if a major article is not confirmed; 8,22 ms – the price of the entire zone, not the forecast of winning.

**Offline reproduction.**  `~/.local/share/gothic-ai/mass-far-sim/` has `c5bb6e2d1-society-walk-a/society-walk-a-10k-off/{frameprofile.csv,game.log,world.json}` control, direct ON `9d0b26cec-society-walk-direct/society-walk-a-10k-direct/` and output script `93e8476c5-next-step/society-walk-deadline-replay.{py,txt}`. Script takes path to control `world.json`; required NumPy.

## Measurement result 10k

One `society-npc-scale`, dev-ubuntu, `fab0e9d2b263`, `7cced1d4b` + diagnostic patch, build `a61fb030def4`; `SOCIETY_WALK`, `NPC_PAIR_BOUNDS_FIRST`  `FAR_CLASS_PROFILE` included. Build 128 s, play 16 s, exit 0. The first line before the spawn was excluded. Table - the average amount of time per step of the world; indentation means **nested** price.

| Plot | First 4 steps, MS | Next 41, MS |
|---|---:|---:|
| Native tic, first failed support | 53,95 | 0,01 |
| ↳ support-building | 25,81 | <0,01 |
| The native tick, was and still is in fallback | 0 | **66,69** |
| ↳ movement `MoveAlgo::tick` | 0 | **61,39** |
| ↳ ↳ capsule against the geometry of the world: all results | 0 | **40,07** |
| ↳ ↳ ↳ checks that have not made contact | 0 | **35,43** |
| ↳ ↳ collision-check NPC | 0 | 10,71 |
| ↳ ↳ floor-lights | 0 | 4,42 / 1,02 |
| Short step Society | 0 | **7,84** |
| ↳ sliding up the edge with the publication of the position | 0 | 4,45 |
| Checking the admission/interest for all candidates, outside the performers | 0,28 / 0,07 | 2,56 / 1,94 |
| The rest of the full tics of the graph class | 114,16 | 3,72 |

On the 41 step after the surge: **126 660** native tics with already installed fallback, **2 153 445** capsule checks (17,0 on such tick); **2 104 492** check-in, **97,73%**.  Jolt `CollideShape` — **35,65  40,07 ms**, including hits and misses. This is another breakdown of the same amount. The number of misses changed from 3 061 to 199 486 by a step. Its correlation with Simplified time on the corresponding *pure* control run steps — **0,975**. Timers noticeably load mass path: `world_logic` for these 41 step 116,99 ms vs. 99,83 without diagnosis. 40,07 ms is the size of the measured area, not the promised savings.

**Direct ON reconciliation:**  5 312 NPC replaced by 165 055 ticks; all 3 090 rejection messages matched in content and order; flag-ticker 129 750. On each of the 45 steps, the number of shootings, transitions and counters of executed / postponed tics coincided; at each step, the sum of the non-intersecting classes gave the number of tics executed Simplified. The starting and final histograms matched, `world.json` byte is the same (`e8d051d8…`).

**The next step on the code is to check the length of the bypass sample in a side collision.** [`MoveAlgo::onMoveFailed`](../../../Jivat/common/game/movealgo.cpp) rotates the *displacement* `dp` vector and transfers `corr` to `npc.testMove(corr)`. [`Npc::testMove`](../../../Jivat/common/world/objects/npc_motion.cpp) conveys the argument as *point*; [`NpcItem::testMove` → `implTryMove`](../../../Jivat/common/physics/dynamicworld_npc.cpp) check the segment from the current position of the body to this point with steps. So far from the beginning of the coordinates, a small step sample can check hundreds of meters in the direction of `(0,0)`  X/Z. The **caller-point** counter was not installed: its share in 2,15 million queries is not yet known.

The first check of the following work is enough to reproduce one side stop in two identical local scenes shifted relative to the beginning of the map: record the length of the requested trial segment, the number of steps and the selected turn. If it is confirmed that this branch generates long samples, the local goal `позиция + повёрнутое смещение` corrects the meaning of the request, but the search results are not clear **may change the chosen turn**. This change is evaluated separately as a correction of behavior. If you need a strict parity of the old trajectory, optimize the selection of obviously empty sections of the original sample, maintaining the order of checks in the rest, the initial contacts and the rollback of the position. The absence of contact at the end does not prove that the entire segment is empty. For Society, the separate solution is the same: mandatory support, recording and order of events are retained; short step parallelization is not a priority.

Diagnostic code removed.  `7cced1d4b` patch, `window-cost.csv` summary (quantity and nanoseconds for all zones in three windows), raw logs, CSV and export: `~/.local/share/gothic-ai/mass-far-sim/7cced1d4b-walk-cost-a61fb030def4/`.

## Side support in two positions

**Confirmed on the engine:** in the same 10 step, moving the scene to 200 m over X changed both the amount of work and the chosen turn. On the first (`+5°`) `testMove` obtained the same **goal** `(5,27992; 0; 8,49249)` cm in both positions. At the beginning of the coordinates, the capsule hit the wall. In the distance, the sample went from the wall to the beginning of the map, reached the target and reported that the path was free.

| Beginning X | Length of sample `+5°` |  `+5°` Steps, Plan/Fact | `CollideShape` on `+5°` | Checked corners | All the steps / `CollideShape` | Turning chosen |
|---|---:|---:|---:|---:|---:|---:|
| 0 m | 10 cm | 2 / 1 | 2 | 11 | 14 / 22 | +30° |
| 200 m | 199,947 m | 2 535 / 2 535 | 2 535 | 1 | 2 535 / 2 535 | +5° |

The pair is filmed in one screenless launch on dev-ubuntu, `a0a531c1d` + diagnostic patch, build `0d0e1f9e8baf`, exit 0. Temporarily connected to one game NPC isolated physical scene: its staff capsule and vertical wall of one triangle, without neighbors and other geometry. Carrying the body and the wall together;  1,5 cm, radius 8,172 cm, `stepSz=7,88747` cm.  `Npc::tryMove((6,0,8))` has both times returned contact denials to the wall. With this **factual** contact, `onMoveFailed` was caused at `dt=33` ms `forward=1`, `bump=1`, `preFall=0`, `val=0,8440` in both scenes. In the commissioning start, the 4,5 cm gap gave partial promotion instead of failure; he's not on the table.

Only the requests from the `npc.testMove(corr)`. When the first step was rejected, the physicist also checked the initial position - hence the 14 of the stepping, but the 22 check of the capsule in the first scene. Partial promotion on `+20°` and `+25°` is not accepted; after each 12 sample, the body returned to its original position. The second scene did not have an early exit.

**Solution:** `позиция + corr` — correcting bypass behavior: It will direct the sample to the local wall and may change the further trajectory. For a problem with strict parity, we leave the previous goal. Before optimization, you need a counter of this place in the mass scenario: what proportion of 2 153 445 checks and 40,07 ms / step does it really take after the initial burst. If the share justifies the work, you can skip only the intervals of the initial sample, proved empty and geometry, and bodies NPC; other steps, first contact and recoil are retained. These two scenes do not measure the winnings of the 10k.

Reproduction: `~/.local/share/gothic-ai/mass-far-sim/a0a531c1d-side-probe/` — `measurement.patch`, `side-probe.bench`, `game.log`, `side-probe-check.py`, `candidates.csv`. `python3 side-probe-check.py game.log` checks the coordinates, the tolerance of the branch, the number of steps, turns and rollbacks, prints a table for each corner. Diagnostic patch removed.

## Percentage of side samples per 10k

**After the start spike on `npc.testMove(corr)`  2 019 163 from 2 153 445 (93,76%) and 33,45 capsule tests from 39,82 ms/step of their time (84,00%).** It's 41 step, tic 201–1534 ms. only `MoveAlgo::tick` far-away SimplifiedThose who have started and finished their native tick with the already established fallback. The first four steps after the spawn and the line before the spawn are not included in the denominator. The time denominator is taken from the same run; in the previous it was 40,07 ms/step with the same number of checks.

| Checking the capsule on the world | Isa `testMove(corr)` | The rest of the movement | Totally |
|---|---:|---:|---:|
| No contact | 1 979 937 | 124 555 | 2 104 492 |
| Contact | 39 226 | 9 727 | 48 953 |
| Time, ms/step | 33,45 | 6,37 | 39,82 |

Outside the window made 4 084 angle test - average 494 check capsules for sample. The branch worked on each of the 41 steps. From her 33,45 ms/step **29,91 ms** went to world checks that didn't make contact. Full `testMove(corr)` cost 44,08 ms/step: it already includes these 33,45 and 7,88 ms for pair checks NPC. A miss means no accepted contact in a particular position, not a proven void of the entire segment.

**How measured.** One `society-npc-scale` on dev-ubuntu, `94880af3c` + temporary patch build `f26703842798` (335 s), game 17 s, exit 0. World, seed 73106 and flags `SOCIETY_WALK`, `NPC_PAIR_BOUNDS_FIRST`, `FAR_CLASS_PROFILE` – as in the previous measurement. The tag covered only one `npc.testMove(corr)` call within the angle cycle; the same hit and miss times recorded each check either in that branch or in the remainder. After adding both parts, the initial counters coincided with the previous run of **step-by-step**, as did the number of tiers and executed tics. Coincided 3 090 message fallback in order, histograms and `world.json` casually (`e8d051d8…`).

**Solution:** target above the accepted threshold 12 ms/step; next candidate to speed up world checks **old-stage**. For the group of initial steps, you can skip capsule requests only with conservative proof that there is no suitable geometry in the covered volume, taking into account the tolerance of contact and mobile bodies. Where candidates are, leave the previous position of the stepping stones, the first contact taken and the rollback;  NPC pairs in the first option should be left native. Verify the results of the samples and selected angles. 33,45 ms – measured price, not forecast savings; `позиция + corr` still a separate change of behavior.

Diagnosis removed. Patch, `run/`, `check-side-cost.py` check and frame-by-frame `side-cost-by-frame.csv`: `~/.local/share/gothic-ai/mass-far-sim/94880af3c-side-cost-f26703842798/`.

## Passing empty blocks

 `JIVAT_NPC_SIDE_PROBE_BLOCKS=1` prototype retains world purpose and native partition `implTryMove`. The first step, the repeat at the initial contact and the incomplete tail always follow the usual path. For the remaining complete groups of 32 points, a total rectangular volume is built along the boundaries of the capsule in the first and last centers. On each axis, the intermediate coordinates lie between them. The volume is extended to the standard distance of searching for separated contacts and 1 cm for rounding transformations.

[`capsuleBlockEmpty`](../../../Jivat/common/physics/collisionworld_npcprobe.cpp)  **current** requests the Jolt world with the same layers as the point check: landscape, objects, ragdolls, collision shapes of moving objects. In the composite form, Jolt selects daughter forms, in the mesh - the nodes of the triangle tree; even one candidate keeps the usual requests for the entire block. When the void is proven, the transfer of the test body to each starting point and the check of pairs are still performed NPC. The result of the selection does not live longer than this test. By default, the prototype is off.

**Check on 10k.** One `society-npc-scale` on dev-ubuntu, former seed and flags plus `JIVAT_NPC_SIDE_PROBE_BLOCKS=1`; diagnostic build of `7d705199e7fc` (261 s), game 18 s, exit 0. Each angle sample was checked first in the same way, then new from the same position; in addition, each passable request to the world was executed with the previous capsule. The **5 206 from 5 206** samples matched: angle acceptance, partial advance, normal, contact object/body, NPC intersection depth and post-rollback position. None of them **1 829 094** missed point checks did not give contact.

In a comparable window - the 41 step after the surge, just started fallback - coincided with the previous run of sample counts and initial checks **step-by-step**.  2 019 163 point queries  4 084 samples eliminated **1 602 280 (79,35%)**, remained 416 883. This is **74,41%** from all 2 153 445 point-checks of the world in motion of this class, not counting new group queries.  3 090 messages matched in order, fallback histograms, tire counters and `world.json` by by byte. `check-physics` passed on Mac: on a long sample with empty ends, the -NPC barrier, the wall and the free path after its movement are distinguished; first contact and recoil are maintained.

**Solution:** take as a proven candidate for general price measurement, leave off by default. Winning in milliseconds and achieving 33 ms / step from this reconciliation can not be derived: the diagnostic assembly performed both ways and double-checked the omissions. You need a regular binar to measure. Raw data, temporary `oracle.patch`, reconciliation script and contract log — `~/.local/share/gothic-ai/mass-far-sim/c6e2e786b-side-blocks-7d705199e7fc/`.

## The price of empty blocks on a clean assembly

**10k, 45  110,84 → 91,64 ms / step, saving 19,19 ms (17,3%).**  33 ms remains 58,64 ms/step. This is the first 1,5 game seconds after spawn, not an established world.

| Medium, MS/Step | OFF blocks | Blocks on | Cut |
|---|---:|---:|---:|
| First 4 steps: `world_logic` | 223,69 | 224,88 | −1,19 |
| The following 41: `world_logic` | 99,83 | 78,65 | **21,18** |
| ↳ Simplified | 75,67 | 56,96 | 18,71 |
| ↳ Full | 16,91 | 14,63 | 2,28 |
| ↳ policy | 6,53 | 6,35 | 0,18 |
| All right 45: `world_logic` | 110,84 | 91,64 | **19,19** |

 `9d0b26cec` (`7a004e480792`) control - saved clean run with cells and straight step Society. From him to parent `658980e8e`, the engine and script didn't change. One pure ON `658980e8e` on dev-ubuntu (`9c7eb8bcb258`, build 121 s  14 game with, exit 0): same `society-npc-scale`, `NEWWORLD.ZEN` base `fab0e9d2b263`, seed 73106, 11 053 NPC. In both cases, the usual staff profile is included; detailed timers and rechecking requests are turned off.

After the surge, **40 from 41** steps passed faster; median pairwise savings 15,59 ms, p10/p90 — 2,23/50,78 ms. Correlation of the number of missed requests (by frame-by-frame log of the previous reconciliation, all NPC) with net win `world_logic` — 0,983. For the first four steps, the directions are different: two are faster and two are slower. We do not conclude from one pair about the starting regression.

**Behavior:** all 3 090 support failure messages matched in content and order. At the start and at the end of the match histograms and counters (except for time); 60 the simulation time columns and NPC/Society counters matched each of the 46 CSV lines, including the pre-spawn line. `world.json` bit-identical (`e8d051d8…`). The flag passes into the general reception of the series; default stays off. Raw data, `check-side-blocks-clean.py` and `comparison.txt`: `~/.local/share/gothic-ai/mass-far-sim/658980e8e-side-blocks-clean/`.

### What the remaining 78,65 ms take after the surge

**The next goal is to re-pass almost the same segment when selecting angles in one `onMoveFailed`.** After failure on the first angle, the engine performed another 4 706 samples per 41 step. They cost **20,98 ps**, of which **17,82** for long-distance Simplified, already switched to native movement. This is above the 12 ms/step threshold. By comparison, all 165 055 short Society steps cost 5,89 ms/step without tolerance checks.

| On the 41 step, with blocks included | Challenges | ps |
|---|---:|---:|
| The first corner of every search (`+5°`) NPC | 373 | 2,35 |
| The next corners, all NPC | 4 706 | **20,98** |
| Inside all corners: requesting the block void | 72 645 | 1,51 |
| A point request for world in the bloc where candidates were found | 479 369 | ≈13,79 |
| A point-by-point request for world outside the full bloc | 8 479 | ≈0,35 |
| Checking neighbors in the initial position of the step | 2 265 710 | ≈10,09 |

The first two timers measured each sample as a whole; in their time, the work of the lower lines is already included. For short point queries, the number of calls is accurate, the time is estimated from the ~1/32 sample independent of the game generator. The estimate includes the overhead of reading hours on a short operation; add it to other lines or consider the promised winnings. One diagnostic run of `f10e0c4d2352`: build 123 s, play 15 s, exit 0. `world_logic` it has 81,88 instead of pure 78,65 ms/step. Behavior matched with pure ON; at each step, the number of angles, pair checks and unmissed requests for world coincided with the previous recheck.

**Why are the following angles exactly:**  373 searches in 362 did not pass any of the 14 angles. V 340 these 362 all corners went down with the same number of initial checks; in the rest of 22, the spread is exactly one check. The result is from the saved `sidecheck` log, without a new run. Equality of quantity does not prove coincidence of points, obstacles or first contact.

**Decision on code:** next candidate: reuse *list of possible obstacles* between adjacent corners of one call. The first sample leaves the boundaries of the studied sites and candidates; the next person can use the list only as long as their own contact-admission capsule is completely inside the counted area and the world has not changed. Geometry check for any remaining candidate - native, mobile bodies are mandatory. For neighbors, only cell selection is reused: checking in each starting position, priority of frozen bodies and the order of active slots remain the same. Abroad Areas - Regular Search. Cashing the refusal itself or returning the past normal cannot be done.

The first question for a prototype is what work one search area really covers. Count how many 479 369 point queries in candidate blocks are eliminated and how many neighbor repeats are replaced by a ready-made list; check each sample, first contact and rollback. The request for the void of the block costs only 1,51 ms / step, and all the errors of point checks inside such blocks - about 9,43 ms / step. None of these figures alone can be given as the price of all the repeated corners. If coverage is small, do not develop a cache change the block size.

Diagnosis removed. `measurement.patch`, `side-residual.py`, `zones.csv`, `side-angle-series.py`, `series.txt`, behavioral testing and raw logs: `~/.local/share/gothic-ai/mass-far-sim/658980e8e-side-residual/`.

## Can Society get a way without the world ticking?

Yes: [Society there are already routes on the graph and a position on the way](../../../Jivat/common/society/sim.cpp), and [engine-driven Detour](../../../Jivat/common/physics/navmesh.h) reads the baked grid and looks for a ground path through static geometry without running the game. Ready [packet nav-sim](../../../docs/nav-sim.md#how-it-works-now) previously matched the `findPath` game on 2 520 pairs. It is **route-finding** parity, not physical walking. In a normal game, this path source is not connected.

**Testing at troubled starts 10k, without a new run of the game.** For each of the 3 090 support failures, leg coordinates and targets are taken from the full `WayHeights` error text written by a pure ON: the target here is on the floor (`groundPos`), and at the beginning of the log line is the author's position. One pass on the NEWWORLD `e1fee1b6…`, `NavMesh::loadCache`, `findPath(..., false)` (package on foot, without jumping or climbing); standard search for the nearest polygon within 1 m horizontally and 2 m vertically.

| Reason for native rejection | Requests | A complete land route | Both ends are offset when bound to no more than 25 cm |
|---|---:|---:|---:|
| No continuous support | 2 228 | 857 | 475 |
| The straight line took it to another floor | 862 | 201 | 118 |
| Totally | **3 090** | **1 058** | **593** |

 2 032 failures Detour — 1 593 unrelated paths 436 starts and 3 off-grid targets. Isa 593 low-shift 23 also passed `straightWalkable` grid: usually found bypass, not confirmation of the original line.  25 cm threshold – diagnostic filter, not proof of floor required. On Mac on the already loaded grid, the median of the 9,71 μx request, p95 50,06 μx, the sum of all 146,8 μs requests (without file I/O and `straightWalkable`). It's not the price of a game frame, and it's not a fraction of the time that's eliminated. A grid from a saved navigation package, not a fresh unloading of the geometry of this 10k-run; other NPC and shifted objects are not represented in it.

**The layer boundary:** Society orders a route when assigning a target or changing the patency of the site; keeps the progress and timing of the next event. In the confirmed areas, the exact height is given `WayHeights`. Entering another floor or walking around Detour gives *candidate* a new route. It doesn't prove the old arrival time or the order of the armor; at a strict parity before such reconciliation, the movement remains native. For a game mode with a different long-range trajectory, you still need to detect NPC in spatial queries, take into account changed obstacles and transfer the body to the first visible frame. Data and repeat code: `~/.local/share/gothic-ai/mass-far-sim/2a2a8d686-society-detour-feet/`.

### How much are the ways found in the current world

The grid is built from static **run-through** collisions, on the same `NEWWORLD.ZEN`, rather than from the October packet. All 3 090 NPC failure parameters matched: radius 8,17 cm lumen 140,18 cm, step 60 cm, slope 50°, water depth 140 cm; the key of the full `d391b1a4199c5477` grid, without special transitions. After recording the control window, the test bench baked the net; A separate program downloaded it via `loadCache` and matched the Detour response with the time of native tics **same NPC**. Building and searching are not part of these times.

| Response to the current grid | NPC | Native tics with already installed fallback | Their full price, MS/Step |
|---|---:|---:|---:|
| Straight, both bindings ≤25 cm | 23 | 943 | 0,154 |
| Bypass, both bindings ≤25 cm | 569 | 23 329 | 4,875 |
| There is a way, at least one link >25 cm | 467 | 19 147 | 8,547 |
| There's no walking way | 2 031 | 83 241 | 24,919 |
| **Just behind 41 step after spike** | **3 090** | **126 660** | **38,495** |

Even without a 25 filter, only 38 completes the paths `straightWalkable`; **whole** their native work costs 0,373 ms/step. This is not a win: neither the belonging to the desired floor nor the coincidence with the physical trajectory of Detour does not prove the right one. Of the remaining 1 592 queries, `disconnected` (16,353 ms/step was given), 436 — `start_off_mesh` (8,547), 3 — `end_off_mesh` (0,020). In strict parity mode, Detour connection to fallback game is rejected at the 12 ms/step threshold. The bypasses are counted separately; they're not in the game.

Testing one `society-npc-scale`, dev-ubuntu, assembling `efce2a644fc9`: playing 23 with grid construction. The full text and 3 090 bounce order matched, both snapshots without timings and diagnostic counters, 60 fields in all 46 profile lines and `world.json` bytes in bytes (`e8d051d8…`). Artifacts: `~/.local/share/gothic-ai/mass-far-sim/2a2a8d686-society-route-cost/` – grid, `route-cost-joined.csv` in `run/`, query and reconciliation code, temporary patch and `result.txt`.

### Event walking on confirmed ribs: working test bench

Separately from Detour implemented [confirmed ribsless](walk-interval-replay.cpp). At tolerance, it receives the initial coordinates, edge, gender profile and speed. The position is calculated on request using the original `dt` sequence, not the sum of the sequence. According to the known schedule of steps, the peak date and the nearest spatial index event are found – crossing the 512-cm boundary of the cell or reaching the top. Before the native NPC slot, the search sees the old cell, after the new one; no re-indexation is required between the boundaries.

Second and last `society-npc-scale`, dev-ubuntu, `947402bbf250` build: recorded the source data and native positions before and after the slot. The clean control reconciliation has been completed (60 fields 46 lines, pictures 3 090 rejection `world.json`). Then the test bench without a game played back **5 322 intervals for all 5 312 allowed NPC**:

- In all **165 055 slots** coordinates before and after coincided bitwise; the timing of all **66** peaks within the recorded window.
- In a separate interval test, there were only two observations (middle and end; short-range).  **154 416 slots** is not required to be positioned; all the coordinates requested matched. The arithmetic of intermediate `dt` is preserved in reading. These are booth passes, **not** eliminated live game tics.
- **1 405 events** enough to update the cell or reach the top. Native `NpcContactGrid` found legs before and after each slot. Negative control with body in starter cell lost **20 838** candidate once after step.

**The solution to game integration.** For the 41 step, the performance of the already allowed walk along with the checks before it was worth it **8,992 ps**. All other admission and return checks are still **0,400 ps**. Total **9,392 ps** in `stepNpc` Manager, less than the threshold 12. This amount already includes mandatory publications; this is not a promise to save 9,392 ms. Timers do not include track recording, external animation passes, policy updates or post-indices maintenance NPC. For this purpose, the prototype is left in the test environment, the hot path of the game was not replaced. Clean run and daily parity of the game replacement was not launched: there is no such replacement.

**Boundaries of proof.** The test bench knows the discrete steps of the recorded lockstep world and receives external tolerances and interruptions from the track. It checks the movement and search of a candidate on X/Z, but not the operation of doors and contacts in a changing world, queue of armor, camera, pose and save load. Live game is not known in advance future `dt`; it requires either a conservative period with an early awakening, or replanning at the first difference in the actual step. These tasks are not necessary for repeating the recording.

Repeat from the root of the repository (C++20; two-track `run/`):

```sh
python3 reports/engine/2026-11-27-mass-far-sim/replay_walk.py \
  ~/.local/share/gothic-ai/mass-far-sim/2a2a8d686-society-walk-interval/run
```

Next to `run/`, a temporary recording patch, control reconciliation, result and launch log are saved. Budget for both game runs: assemblies of successful 119 and 129 applications, 23 and 14 games with. Before the first successful build, there were two corrected compilation errors; they didn't start the game.

## What didn't work after the event test bench

**Reusing empty blocks between corners didn't give any extra work.** The two variants are tested separately on one `society-npc-scale`, with a full native repeat of each sample and a recheck of each missed point:

| Variant | Samples matched | Basic world checks | Missed | Solution |
|---|---:|---:|---:|---|
| Certificate of one 32-point block between corners | 5 206 / 5 206 | 2 341 790 | 1 829 094 | Coordinates of corner blocks are not repeated |
| One instant test of the entire route | 5 206 / 5 206 | 2 341 790 | **same** 1 829 094 | No additional coverage |

In both cases, the adoption of the angle, normal, object /NPC contact, partial promotion and rollback coincided. No rechecked missed point gave contact. Pictures, frame-by-frame meters and `world.json` matched with clean control. This proves the correctness of the options, but **there is no reason to leave them**: new omissions zero. Volume expansion does not help: long sample is completed before blocks, short sample does not have a complete 32-point block. Options code removed. Diagnostics, Logistics and Verifications: `~/.local/share/gothic-ai/mass-far-sim/angle-cache-oracle/` and `full-probe-oracle/`.

**Politics is already far away NPC.** In `f443cb16b`, a normal movement to 3 m does not add an existing `AiFar2` to a reassessment of the same policy; new records, clear policy change and large movements keep checks. On 10k after the surge of candidates, it became **54,5 versus 7 755,7 in step**. Of the 60 behavioral fields, only the expected ones differed `npc_policy_candidates`; 3 090 failures, snapshots without timings and `world.json` matched. Net control - 78,646 ms/step after surge; run editing - 134,958 ms / step, with slowdown and unchanged zones. **One pair of these does not prove either regression or gain**:  `npc_policy` gave 6,351 → 7,679 ms. The decision price field remains open, no improvement on the general window is declared. Before fixing the name of the missing previous record, two launches fell on boot;  gdb stack found and fixed cause, they are not script attempts.

## Playing permanent possession of the coming NPC

`JIVAT_SOCIETY_WALK=2` — new mode over unchanged short prototype `=1`. Society holds the tolerance of the current confirmed rib, and the calculation of the posture is suspended only when the current `canPauseDistantPose`. Short step, coordinates, logic clock and **request-capsule** continue to be executed in the original slot NPC; it is not the removal of a person from the world, nor teleportation to arrival. Full tick returns at the top, with an external event, loss of security clearance or hero/camera interest. After turning the camera, possession is removed on the main stream, then Workers receive an already materialized NPC for the catch-up pose. Before saving all possessions return to the engine; the format of the save does not change.

The first version failed to be accepted: `tickNpcs` saw `societyPoseSuspended` to `stepNpc` and skipped the route along with the pose. Before the save, the magazines matched, after a further window 29 NPC got another closest point.  `1` mode on the same binar coincided with OFF, and the script without a save reproduced the 23 discrepancy. Correction – owning NPC is processed to total `animationPassSkips`; passage of bones no longer misses movement. This defect is not included in the total numbers below.

**Short acceptance, Mac, one binar, 200 clones, total RNG, period 66 ms.** World, `npc-day.csv`, `npc-day-events.csv` and all the NPC data in the save matched OFF. In the first pair: 121 transmission of Society, 39 materializations 2 545 short steps and 2 565 passes between deadlines. After downloading both saves, another minute gave the same world bytes and both magazines again; ON – 5 551 short pitch, 146 transmissions and 56 materializations. Repeated scenario added as [`society-walk-handoff`](../../../scripts/bench/society-walk-handoff.bench).

**First visible frame.** `JIVAT_SOCIETY_POSE_TRACE=1` now covers both walking-owner and regular Animation LOD debt. Coupled OFF/ON matched **501 first exposed tick**: rootsix bones to be tested and four beams of capsule, without a single discrepancy. Two exposed NPC were actually in possession Society; both men restored the pose and capsule before the show. This is a screenless first exposed tick, not a window visual clip.

**Clean 10k, dev-ubuntuassembling `cbd04d3350a9`.**  `world.json` (`e8d051d8…`) matched, full text and order of all **3 090** failures of support, histograms and game frame frame fields. Expectedly, only Society counters and delayed animation diagnostics differed. Coverage - the same **5 312 NPC**, 7 761 transmission 2 508 Materializations, 5 253 Ownership at End. Cost:

| ps | Clean control maintained | Possession of games |
|---|---:|---:|
| All window, 45 steps | 91,645 | 94,936 |
| After the spike, 41 step | 78,646 | 80,136 |
| `npc_policy`, post-splash | 6,351 | 4,554 |

**Daily parity.** A separate pair on the same source code: `1` mode on Ryzen and `2` mode on dev-ubuntu, `NEWWORLD`, `auto`, seed 73106, 1 440 game minutes. `npc-day.csv`  `npc-day-events.csv` is the same as **casually**: SHA-256 `5bde7fe4…` and `94489e61…`.  `npc_day_parity.py --require-journal-identical true` reconciliation went through 304 028 paired slices on 1 052 NPC without a hero ZS/TA/HP/Inventory and order of all **12 262 events** matched, p50/p95/max — 0 m. In both runs, two support failures and 1 602 native fallback-tic; ON completed 594 789 short steps against 594 977 in `1` mode as some possessions return to full tick for pose.

**Winnings on full window are not confirmed and the goal of 33 ms is not achieved.** This mode proves game ownership, materialization and preservation, but still visits the regular cadence slot for short promotion. The next price step is to skip the slot itself between read-epoch before/after NPC events and synchronize the capsule before physical requests; current numbers should not be given as the result of this future work. Platform Island passed: 835 checks, `passed: true`. Couple artifacts, logs, checks and working patch: `~/.local/share/gothic-ai/mass-far-sim/society-owned-walk/`.

## Passing a long-distance slot during the period 33 ms

In `=3` mode, the long-range NPC on the confirmed site gets the next native step. The dispatcher jumps his place in the array. The total clock contains eight actual `dt`; reading coordinates, directions or capsules repeats the original arithmetic of the edge only to the slot already passed. Route, reservation and crossing over the top remain native. Separate from the number of short steps are considered unique NPC, received interval (`society_walk_interval_actors`), and really missed slots (`society_walk_slots_skipped`). At active intervals, all slots of the usual rare cadence are ready; counter takes a gap only in the mask of walking.

**The boundary of applicability.** Inside the interval, the capsule remains in the active list of physics, in one cell 512 cm and in one chunk. The duration is limited by the distance to the border, the nearest possible turn, the support in height, the interest of the camera and the hero and the timing of attention and training. Near, visible, turning, frozen in the index and requiring calculation postures continue walking in the usual way. By default, the switch is off. Skipping a slot does not equal winnings in milliseconds: selection, building boundaries and repeating steps when asked are included in the price.

**Short pair `=2/3`, total RNG, 200 added NPC.** Comparison with saved executable `=2` excludes only the build identifier from `world.json`. The rest of the exports, both CSV and all the game records of the two saves matched. When hovering the camera matched all the **501** of the first (impressions root, six bones, four beams). There were no passes before the first save. After turning the camera, `=3` missed **77** slots and performed short steps on **77**. Second save materialized **3** live interval. After independently downloading the second save with the same mode, both builds gave the same world and magazines **2 506** status-line 125 footsteps **4 062** missed slot `=3`; there was no new magazine in this window. It's a screenless check, not a video.

**Accuracy of the clock.** Repeat the track saved 10k real `NpcWalkCursor::read` passed **165 055** checks to the slot and the same number after it, without discrepancies with the recorded native coordinates; no height has left the calculated limits. Control includes 5 312 NPC, 5 322 interval and 66 peak achievement. The track checks the arithmetic, not the number of intervals that a live game gives out.

**Before and after the slot in the game.** In a separate test runner connected two observers in the first and last machined slot array.  `=3` mode recorded the moments and participants of three interventions: creation and removal of additional NPC (4 667 ms) transfer of NPC to external control (5 001 ms) and transfer of the hero to 2 m from another NPC (5 301 ms). `=2` repeated the same actions in the same slots. On **88 reading** active intervals coincided coordinates, rotation and ray results. In **38** pairs, observers saw different positions of one NPC in the correct order in one step. The first **531** show was held and both CSV. In one of the two `=2` test runs, the bone matrix of one NPC differed in the final save;  `=2` and `=3` matched all game records. The difference is reproduced between the controls; the repeatability of this save is not guaranteed even when `=2`. In the state scenario without intervention, there was no such discrepancy.

**Full day.**  dev-ubuntu 's early cut `=3` completed 1 440 minutes of gameplay (178 759 steps).  574 064 short steps instead of 594 789 in `=2`;  **20 725** is exactly equal to the counter of missed slots. Both CSV matched by the bayte with the saved `=2` (SHA-256 `5bde7fe4…` and `94489e61…`): **304 028** paired slices over 1 052 NPC, **12 262** events in the same order, maximum coordinate error **0 m**. Two support failures and 1 602 native tics after failures matched. Here RNG is isolated from NPC;  RNG was tested for a short-scene scenario. Real time of this launch is 780 with 697 with control, not measuring the price of the step 10k.

**Versions of inspections.** Island on Ryzen passes 835 checks in interim `=3`; the day also preceded the final clarification of the boundaries and the accounting of the physical step already passed. The extended physical contract has been Mac; the short test bench checked three active intervals while maintaining the. In the cut-off of knowingly distant candidates in `detectNpc` re-downloading saved both journals and the world **77 NPC intervally** and **4 062 missed-slots**. On Ryzen `check_walk` with `=3` passed **3/3**, 142 s The first challenge stopped before the game: `storygraph` needs a source base with programs; in the successful launch of the game, its native projection was separately indicated. The script checks Cavalorne's march along the route and back, not the number of passes at Cavalorne himself.

**Limitation of control `=2`.** Both modes include previous `f443cb16b` optimization in the `updateNpcCell`.  `previous && …` does not queue a new entry in this way, and a small step of the already distant NPC does not in itself exclude crossing the 60 m boundary with a still hero.  `=2/3` parity checks new dispatching relative to `=2`; it does not prove the original range policy on this boundary case.

Logs, both save pairs, comparison scripts, daily report and isolated checks of two observers: `~/.local/share/gothic-ai/mass-far-sim/society-walk-cursor/`.

### Outcome of mass measurement

**≤33 ms/step target not achieved.** First 1,5 post-spawn `=3` gave **118,051 ps**preserved `=2` — **94,936**Net control prior to permanent ownership — **91,645**. No winnings. Isa **5 312** NPCThose who have taken at least one short step have only received an interval **161 (3,03%)**. Dispatcher missed **1 547** from 162 618 short steps of control (**0,95%**); first pass - on the 25-m step after the spawn. To skip the slot in the live game managed, transfer to this mode the entire long walk - no.

| Average `world_logic`, ms/step | Clean control `658980e8e` | Possession `=2` | Slot skip `=3` |
|---|---:|---:|---:|
| First 4 steps | 224,884 | 246,635 | 283,730 |
| The following 41 | 78,646 | 80,136 | 101,888 |
| All right 45 | 91,645 | 94,936 | **118,051** |

The first line of the profile before the spawn is excluded. On the next 41 steps `Simplified`  59,451 → 74,845 ms (`=2` → `=3`), `Full` — 15,399 → 20,350, Politicians — 4,554 → 5,736; physique — 1,367 → 1,751. All three windows are slower, including the first one where nothing is missing yet. This is the result of one run per mode: the difference in **+23,115 ms** over the entire window cannot be attributed entirely to interval maintenance. Measurement does not describe an established city.

**What limited coverage.** In [planner](../../../Jivat/common/world/worldobjects_societywalk.cpp), the interval is allowed only when `societyPoseSuspended`. [In rib transfer](../../../Jivat/common/world/objects/npc_societywalk.cpp) the decision to pause the posture is made once. If the posture cannot be stopped at that moment, further short steps alone do not update the tolerance. The scale of the restriction is visible from the profile itself: in the last pass of the animation from **11 053** NPC **10 246**, the animation was postponed by the usual scheduler, **588** was calculated, and only **219** remained outside these two groups. It is such passes of passage are possible when the pause pose Society; normal deposition of animation does not open the interval of movement. At the end of Society, the ribs were held at the same time by **5 253**. The division of personnel is the same in both regimes;  45 passes outside the two groups had only **4 412** seats, with a maximum of **219** in one pass. It's the slices of the animation aisle, not the number of unique pedestrians or the exact bounce count for each reason. Which `canPauseDistantPose` check most often failed at the time of transfer, this profile did not record.

**Behavior.** `world.json` (`e8d051d8…`)coincided, as did the contents and order of all **3 090** support failures initial and final histograms, 64 returns, 7 761 transmission and 2 508 materializations. The number of short steps has changed with 162 618 up to 161 071.  **60** frame-frame fields are tested in all 46 rows differed `npc_simplified_ticked` (total exactly 1 547) and `npc_full_tick_calls`/`npc_simplified_tick_calls` (s 60). The last pair counts the entrances to the profile zones for successive groups of tyres: the pass of the whole group unites neighboring ones without changing any shooting ranges NPC.

**Solution.** Leave `=3` off. For the next stage of walking transfer, two decisions must be divided: when to perform the next movement and when to update the posture in the usual manner. Simply extending the interval will not help those who are not allowed to start it. For the overall goal of 33 ms, this is only part of the work: previously all allowed walking with checks cost 9,392 ms / step after the surge, and native movement after the failure of the support is 38,495 ms / step. These are the prices of the plots, not possible savings.

One `society-npc-scale` on dev-ubuntu, seed 73106, steps 33–34 ms  `faa9116f4c05` (480 s), 24 test bench with, exit 0. SHA-256 all 32 modified engine files and test files in the downloaded build matched with `78acce954`. Results, full comparison output and source prints are stored in the same archive `society-walk-cursor/`; new control launches 10k for this reconciliation was not required.

## Walking regardless of posture and capsule list

**What barrier is removed.** In the short `society-walk-handoff` the only difference between schedules was 189 pass-through 77. On the test bench with 500 added NPC, the active capsule test rejected 6 943 attempts; in **5 585**, nothing else prevented them from giving the interval. Many moving bodies are kept in the *frozen* list: `NpcBodyList::onMove` can correct the X coordinate there, leaving the body in place, or transfer it to the active list. Therefore, you can not remove the check and leave the old record until the end of the interval - this changes the selection of candidates for later ones NPC.

 `=3` Society misses both a full logic tick and a short one `stepSocietyWalk`. If the capsule record is frozen, the current position in the same index is published in the original slot `onMove`. For active recording within a single cell, this is not necessary. It's still a slot job, including the coordinate calculation, not a free pass of all movement. If a normal passage of a posture or reading a bone requires a matrix, it uses the position and rotation at the time of reading. The effects of the posture remain in the normal passage. The operation of the mouth, spoken gesture or observed blinking does not allow the logical tick to be missed; starting a conversation or hearing interrupts the interval.

| Short game reconciliation, steps 33–34 ms | Walking at intervals | The logical steps are missed | Of these, with index updates |
|---|---:|---:|---:|
| 200 clones, before the first save | 17 / 17 | 1 170 / 1 725 | 1 058 |
| Ibid., when the camera turns, inclusive | 17 / 17 | 1 588 / 2 360 | 1 400 |
| Independent loading of the second save | 106 / 106 | 5 512 | 948 |
| 500 clones, the window of the spawn; runner denial-record | 282 / 282 | 4 134 / 8 308 | 3 332 |

Coupled on 200 clones matched both CSV common RNG, a world without an Identifier build, all game records of two saves and all 501 first display (root, six bones and four rays). After downloading – same journals and world, 2 506 status lines. In a separate pair, two observers received a **651** matching reading of the active interval, including rotation and rays; all **274** pairs of readings in the same frame showed different correct positions. Identical interventions: creation/removal of NPC in 4 667 ms external control in 4 967 ms, hero in 2 ms in 5 267 ms. Verification of the loading and two observers refers to the cut before the additional ban of the pass when the working person. External screenings do not replace measurements `world_logic`.

**10k,  `763507bbf5c7`: 91,434 ms in full step of the world, target ≤33 ms not achieved.**  5 312 was given the interval **5 295 (99,68%)**.  162 618 short steps `=2` missed **82 515 (50,74%)**; **34 835** passes required to update the physical index.  80 103 short steps remain. The first 24 steps after the spawn did not give a single pass; in subsequent 21 steps – up to 4 796 passes per step.

| `world_logic`, ps | Clean control | Possession `=2` | The old one `=3` | New `=3` |
|---|---:|---:|---:|---:|
| All 45 steps | 91,645 | 94,936 | 118,051 | **91,434** |
| After the first four | 78,646 | 80,136 | 101,888 | **77,856** |
| The latest 21When there are now passes | — | 83,019 | 106,431 | **75,262** |

The difference from `=2` throughout the window is 3,502 ms, with the best clean control is only 0,211 ms (one run per variant). In the first 24 steps without `=2/3` passes, 105,363/105,586 ms; in the following 21 with omissions the difference in favor of `=3` — 7,757 ms. The difference in optimization cannot be attributed. Breaking to the target — **58,434 ms**. Exports of the world coincided by byte, the full texts and order of 3 090 failures, histograms, number of transfers and returns matched. In all 46 profile lines, only the number of executed tics and entries in the groups of tires differed. The total difference in the number of tics and the difference in short steps is equal to the pass counter. The first 1,5 after the spawn. One launch, no new controls: build 267 s, game 16 s, exit 0.

### What does NPC do after a support failure

Archives 10k it shows where the time has gone 24,919 ms/Step in the Unavailable on foot, the ten most expensive NPC had 7,854 ms, on a hundred – 13,343 ms. But there's no corner log `world_id`; 291 A failed 301 series does not mean a 291 fixed NPC. For a short game window with 500 added NPC separately recorded **before and after each slot** legs and turn, and with `onMoveFailed` - the kind of contact, participants and normal. 194 reports of initial refusal and export of world coincided with short-term control. The same five instances have one capsule profile in the archive 10k; they asked for their own segments on the grid of this world.

| After the first four steps; 41 slot NPC | My legs moved at least once | Feet fixed, NPC turned | No legs changed, no angle |
|---|---:|---:|---:|
| There's no way down the grid | 100 | 36 | 0 |
| There's a way down the grid | 43 | 15 | 0 |

U 36 footless NPC pathlessly shifted the angle **1 473 from 1 476** slots. Each changed normal, 13 changed and contact class. This is not evidence of the movement of the obstacle itself: the actor's turn changes the subsequent sample. Even a completely unchanging world does not allow these to be put to sleep NPC before changing geometry or purpose.  `lastBounce` (750/800 ms) timer opens the next corner selection, but before it NPC continues to turn and can move. Bypass remains native. These are 194 NPC - separate arrangement **not** Classification 2 031 NPC from the archive 10k.

### Waiting for places outside the start wave

Saved day of full-time `NEWWORLD`, no clones, give a different picture. Taken 276 slicing in five minutes, from 60- before 1 435- Wait a minute; lively `Simplified/AiFar2`. Based on the legitimate expectation of `scripts/npc_day_parity.py` for five forms of points (the desired point is not available NPC stands at the point of order in the appropriate state) found **3 917 NPC-slicings in 20 **: 3 641 `ZS_STAND_GUARDING` and 276 `ZS_STAND_ARMSCROSSED`. That's the average 14,2 waiting on a slice;  12 073 NPC slice is already in place. This is a number, not a CPU time, and not a direct observation of the internal `Stage::Wait`.

For these two states, only one vacancy is recorded per **full** day, but also 18/17 availability checks and 49 282/30 573 gestures (as a whole, not only in waiting people). `seekActivityPoint`  NPC is already signed for release; `runDeadlines` he can return it to the gesture and end of the schedule. Next candidate among the waiting - security. The reason for the transfer of its tics is the measured price of `Stage::Wait` in the established mass city, not the multiplication of 14,2 by the number of clones. Mandatory awakenings: freeing up space, availability/gesture/scheduling, hero intervention; the order of armor and general RNG keeps the native slot.

**The next dimension, for a separate budget:** single-screen 10k on dev-ubuntumaximum 25 minutes of busy assembly. In the same game, take three windows on 45 steps approximately through 40, 50 and 60 game minutes, record the actual time, and record the actual time number and price of native tics in `Wait` separately for points and objects, in `Hold`, on the way, after failures and in other classes; preserve save-off. If the composition continues to change noticeably, show the dynamics and not call the city established. The threshold for selecting a major goal is the same: 12 ms per step and a known event for which work can be resumed without changing behavior. Repeating the starting 1,5 with this question will not answer.

**Checks of the party.** Assembled by `Gothic2Notr` and `gothic-body-runner`; passed `gothic-physics-contract`, including updating the frozen record and transferring it to the active list when matched X. passed the 34 selected Python test island on Ryzen (835 checks) and `check_walk` with `=3` (3/3, 133, offscreen Vulkan 30 FPS). Cavalorn reached the bandit and returned to 3 m from the hero. In a previous window attempt, the pace dropped from 30 to 0,99 FPS and the server timer expired; the thresholds and timers for repeating have not changed. A full day on this version was not launched again.

Archives: `~/.local/share/gothic-ai/mass-far-sim/society-walk-index/`. There's the original patch and the verified ones SHA-256 mass Assembly files, saves, logs of two observers, complete reconciliation 10k, table of contacts and legs by NPC. For the next measurement, `society-npc-warm-stages.bench` is prepared and `stage-cost.patch`; the patch is compiler-verified and not included in the game code.

### 10k  40, 50 and 60 game minutes

**We can't wait for a place.** For one continuous run, the confirmed `Stage::Wait` in long-range `Simplified/AiFar2` was worth **0,099–0,179 ps**. Even the full cost of these tics is at least 67 times below the selection threshold (12 ms). Security only - 0,017–0,024 ms. A significant price is retained for those who still go the native way after the failure of support.

In each column 45 consecutive steps over 33–34 ms, 11 053 NPC. Number in the table - the average number of executed **step-by-step** slots, not unique characters for the entire window. The class and movement mode were read at the entrance to the `stepNpc`; the timer measured the entire call, including the short walk where it was performed.

| Time after spawn, game minutes | 39,996 | 50,001 | 60,006 |
|---|---:|---:|---:|
| Waiting for points / objects, slots per step | 14,0 / 66,5 | 14,7 / 92,0 | 13,1 / 34,3 |
| The price of waiting point / object, MS | 0,026 / 0,153 | 0,021 / 0,150 | 0,018 / 0,081 |
| Already taken up space (`Hold`), slots/ms | 96,3 / 0,305 | 95,3 / 0,221 | 92,1 / 0,221 |
| Approach to the location, including joining, slots/ms | 3 255 / 40,355 | 3 846 / 34,107 | 3 842 / 42,577 |
| Far on native movement after failure of support, slots / MS | 3 338 / 64,571 | 3 360 / 49,827 | 2 703 / 46,833 |
| From the previous line: `ZS_SMALLTALK`, slots/ms | 1 304 / 30,225 | 1 323 / 21,983 | 1 347 / 21,988 |
| `world_logic`, MS, with class timers | 148,379 | 112,928 | 122,834 |
| `world_logic`, MS, previous 45 steps without class timers | 157,647 | 111,160 | 109,994 |

Approach and mode of movement are different features of one slot: these lines can not be added. Neighboring windows show step price without detailed diagnosis in **similar** launch; this is not a comparison of two implementations. No average came close to the 33 ms.

**The city's still changing.** At the beginning of the windows, the full range was 3 470 → 3 830 → 4 188 NPC. After 60 minutes, the change of routine in 09:00: for 45 stepping-step number `ZS_SIT_CHAIR` fell off 1 993 up to 8, `ZS_SAW` has risen from 9 to 1 996. In `BAU_904_BAUER`, the `ZS_SAW` line does begin in the 09:00. It is a living routine load, not a fixed average. The hero remained at a given point, but not in complete isolation: the magazine recorded 490 hits of a young giant rat on the hero with immortality included.

**Next candidate is the `ZS_SMALLTALK` movement after a backbone failure, not a conversation.** This class cost at least 21,98 ms in all three windows. The tag indicates the NPC routine, not the execution of a search for an interlocutor or a line. Two mass instances of this order (`VLK_451_BUERGER` and `VLK_452_BUERGER`) for the entire run registered 1 424 entry into the native movement of 1 424 of different `world_id`: in 1 087, support was interrupted  337 profile came to another floor. The next test is to distinguish between a real gap and a suitable site for movement on expensive segments, then check with the native trajectory coordinates, turn, floor and arrival. The refusal itself does not allow you to miss the tick; 21,98 ms: class price, unpromised savings.

**Reproducibility.**  `91c35c063` codebase, build with `b6361a8a0ff5`, seed `73106`, the same `=3`, `NPC_PAIR_BOUNDS_FIRST` and `NPC_SIDE_PROBE_BLOCKS` as in the starting measurement. One headless run on dev-ubuntu, 7 495 steps;  148 assembly with + 1 020 test bench with = **19 min 28 **. All three windows reached by the game clock. For each of the 135 steps, the sum of the executed slots of the simplified dash coincided with the standard counter. Final save verified by CRC of all records. Archive: `~/.local/share/gothic-ai/mass-far-sim/91c35c063-warm-city-10k/` — `run/session-warm-city.sav`, `run/stage-cost.csv`, full profile, temporary patches and summary. Repeat: `python3 summarize.py run` from the archive (without running the game).

### Movement after failure of support `ZS_SMALLTALK`

**Reference periods.** From the watch log, the coordinates of the legs and the goals of **floor** are taken from the full text of each of the 1 424 failures of two mass instances `ZS_SMALLTALK`. Request - on the static grid of this `NEWWORLD`, with a tested capsule profile for both instances. `straightWalkable` requires a straight line to the final range; passage between polygons bypassing does not confirm the same route.

| Reason for refusal | Straight on the grid | There's only a way around | There's no complete walk |
|---|---:|---:|---:|
| No continuous support (1 087) | 29 | 497 | 561 |
| Profile came to another floor (337) | 1 | 71 | 265 |

From 30 straights to 22, both bindings shifted to no more than 25 cm. In all 337 cases of the other floor, the support tracked from target to start was **below** of the original legs: median difference 5,86 m, range 0,76–20,35 m.  `VLK_452_BUERGER`, `world_id=3727`, both points are bound within 12 cm, but there is no path between polygons; at the start, the profile hit 20,35 m below. The median distance from the original legs to the unsuccessful test is 3,02 m. The profile was built at the opposite end: it is not the length of the guaranteed free path before the NPC.

**Pair check from the current position.** Two sequels of one save in 09:00, one binar. After 1,5, the same heating in both runs matched the initial data of all **1 224** long-range NPC in `ZS_SMALLTALK` with the current failure. This is a *post-load*: `Npc::load` restores `go2`, `wayPath` and armor, but resets `simpleMovement` and the tolerance is checked again. It is not identical to 1 424 with historical rejections.

In control, everyone continued the native movement. In the experience, a full profile from the current legs to the waypoint allowed one time to return to regular walking on the graph. If the failure was greater than 5 m, the profile of the nearest meter in the direction of the **same-purpose**. For those who passed this test, the graph worked no more than eight steps, with a return to physics before going beyond a meter. The goal, path and queue during the transfer did not change.  1 224: 40 people fail to pass a condition check; full profile obtained from 72. Of the rest 1 112 at 669 the target was too close to the Metro experience;  443 tested the first meter passed 17.

| Result | Profile to point | First-meter profile |
|---|---:|---:|
| Transferred to count | 72 | 17 |
| Difference of coordinates or rotation is already in the first step | 66 | 15 |
| The coordinates, turn, current/next point and reservation matched in all the first eight steps | 3 | 2 |
| They really moved in control of those eight steps | **0** | **0** |
| The full price of these native tics 72 / 17 people in control, MS/Step | 0,854 | 0,198 |

**Why one foothold is not enough.** Native motion takes the displacement of the current animation frame and checks for collisions. The graph uses the average cycle speed and goes along the edge. In addition, the native path can change the intermediate point in the radius of tolerance; graph requires reaching the top. In the pair, this gave the observed differences:

-  `world_id=3189` has already in the first step of the legs in the experiment were ** 8,13 m below** control. A short beam under the feet in both versions found the surface: heights **53,58 / 45,46 m**. The success of the profile builder did not prove the previous floor.
-  `world_id=198` transition to `NW_CITY_WAY_TO_SHIP_25` took place at the **49 / 90** (step native / graph). A step before the transition to the previous point horizontally remained **164,5 / 0 cm**. In eight seconds, 36 from 72 had a person shifting their first to the same next point in a different direction. There were no final arrivals to the purpose of the routine in the sample; parity is not established.
-  59 from 1 135 NPC, which were left native in the experience, also differed coordinates, rotation or route state for 240 steps. In the first step, this group did not differ. Late differences cannot be considered independent errors of every person who walks.

**Solution: automatic return to the graph is not implemented.** In control, both transferred groups together cost **1,051 ps** against the 12 ms threshold, and their trajectories are inequivalent. Expensive work was localized without such a replacement: for all 1 224, **14,817 from 22,805 ms/step** participants were `testMove` in the search for the lateral angles of the native language `MoveAlgo::onMoveFailed`. The first 100 price had 12,232 ms / step.  `world_id=3064` ’s legs did not move on the way to `NW_PATH_TO_MONASTERY_08` beyond 240, but had a 74 turn-around value; only the 9 steps launched 126 angular samples, together **1,294 ps/world**. Here the next candidate is to speed up the definition of a deliberately unsuccessful **corner-sample**, leaving the step itself and the choice of turn to be native. Check the actual position of the new angle step, taking into account the permissible initial crossing; the previous refusal is not in itself proof. It's a candidate for accelerating physics, not skipping tics Society.

**Audits and budget.**  240 steps and 293 760 observations in each version. Reference and experimental runs ended with 136 and 162 s; assembly - 134 s The first control is stopped by the timer via 140 s: on its 114 fully recorded steps, all 139 536 states coincide with the completed control. Total **9 min 32 ** test bench with assembly. Diagnosis removed. Archive `~/.local/share/gothic-ai/mass-far-sim/c179a57cc-smalltalk-reentry/`: `geometry.csv`, `cohort.csv` and `trace.csv` in `ref/` and `alt/`, component `actors.csv` reconciliation, `cost-by-actor.csv` ranking, scripts and measurement patch.  `c179a57cc` base, `b28590d89006`, SHA-256 downloaded source collated.

**Where did the other floor come from (without running the game).** In the saved cache of 19 305 profiles at the exact coordinates of both ends, all 72 complete profiles of this sample were found, with the step of the 60 cm. In 20 profiles, the initial height of the sample differed from the legs by more than a step with a tolerance: 19 times lower, once higher. In `WayHeights::profile`, when the legs come into contact with a steep edge, the exception for the appearance of NPC on the sidewall of the furniture substitutes the height of the floor traced from the target, **limitless**. No3189 leg-length 53,582 m, and in the same sample X/Z — 45,467 m; in the first step, the graph put his feet on 45,452 m. This exception for the spawn is not suitable as permission to change the performer of a living body. The rest of us 52 the height of the sample was exactly the same as the legs; everything 52 they were in control and none of them repeated the first eight steps. One floor defense doesn't turn a graph into a native walk.

### Check the lock at the step of the new corner

In a regular `onMoveFailed`, the calling code needs only a sign of reaching the end.  [Box2D transfers indexes of the vertices of the simplex to a new distance calculation](https://box2d.org/documentation/group__distance.html#structb2_simplex_cache) in close positions: the old result suggests *where to start*, but does not replace testing under changed conditions. Here the hint is the number of the failure step of the previous angle in the same synchronous brute force. The engine is already testing current bodies and geometry in precise discrete positions; neither continuous cast nor old normal proves discrete performer failure.

First, the first step goes the entire normal path: at the initial intersection, `implTryMove` can resolve the contacts of the world or a limited depth of intersection NPC **full-length**. These tolerances after the first step are permanent. In the **new** point-of-hint, check both groups of obstacles. Contact of the world with forbidden contacts or depth greater than the allowed is sufficient for refusal: if any earlier step also blocks movement, the answer is still "no". A clean point, acceptable contact or index outside the segment require a regular pass. Partial promotion and normality from such verification can not be used. The clue lives only inside the angle search; when the body and index are restored.

Acceptance – Comparison of **each** response and return position with the old performer on the short sequel to the 09:00 save, separately successful angles and applied cutoffs, then a pure pair with the same `dt` and export world. Budget: three runs, up to 30 minutes test bench with assembly. The old hour is not required to repeat.

**What else determines the price:** in a save in 09:00 in the square of the entrance to the near dash around the hero (5×5 cells in 64 m) - 3 514 of other bodies. Of these, 3 493 is further than 60 m horizontally from the hero 3 324 - further 100 m. In 20 m, eight. These are positions from `/npc/<id>/data`, not a score by spawn points. Cell geometry explains why thousands of people get a full tick with one hero. It doesn’t prove that they can be translated into a graph: camera, observation, physics, routines, armor and timers are still mandatory. In the hour window before 09:00, only the full dash was 42,305 ms/step; after accelerating side samples, consider its price again, and not subtract the price of long-distance samples from it.

**Result: Leave `JIVAT_NPC_SIDE_PROBE_BLOCKS=2` mode for the series.**  `=1` – Control, both are turned off by default. One `336ba0690210` build, one save, 11 053 NPC, `SOCIETY_WALK=3`, `NPC_PAIR_BOUNDS_FIRST=1`, 1,5 C and 3 C. In each step, `dt` 33 or 34 ms. Time in milliseconds, except for the number of steps:

| Measurement | Controlling `=1` | New `=2` | Savings |
|---|---:|---:|---:|
| Full screenless pitch, average 89 of normal steps | 114,722 | 91,548 | **23,174 (20,2%)** |
| Full step, median / p95 | 105,480 / 188,842 | 89,007 / 112,149 | |
|  `world_logic` only, the average 90 steps | 97,116 | 73,283 | 23,833 |
| ↳ shooting-dash | 58,924 | 39,504 | 19,420 |
| ↳ shooting-hole | 31,547 | 26,844 | 4,703 |

Full step – `end_ns − begin_ns` in `BodyRunner::oneStep`, including animation, physics and view processing, without rendering. The last of the 90 frames performed the commands of export and save recording (1,43 from the test bench), so it is excluded only from the price of the full step. These teams are not included in `world_logic`. Saving `world_logic` over three consecutive blocks of 30 frames 22,343 / 25,078 / 24,079 ms, faster than 80 from 90. No ordinary step was met in 33 ms. It's a short extension of a busy city, not an hourly average FPS.

**Behavior tested separately from speed.** On the `af7ed51b63aa` build, each of the **93 141** attempts was executed in both ways in the original slot: the response and body position matched after the return. Of these in the window is 58 428 corners in 4 218 searches;  48 search angle selected, 4 170 rejected all. The refusal of **25 161** coal, including the geometry of 16 686 and the neighbor 8 481 (, was proved early six intersections of both types).  31 250 failures ended in the first two steps; among the substeps reached the hundredth, 683 is the first search angle and only 27 is the next one. Add another cache of the neighboring corner on this data is not worth it.

In all three runs, 2 965 graph failures (full lines and order) and 60 frame-by-frame fields on all 136 steps coincided images of routines, export of the world without an assembly ID and 60 events without an official heartbeat (exports have a normalized catalogue). In the saves, **98 043 from 98 045** records matched bytely; the two remaining differ only in the calendar time of the computer and the `branch` session of the AI. All right CRC properly. Three runs along with assemblies took **15 min 48 ** test bench.

We're still on the full-step **58,548 ms**. On the same 89 normal steps, two non-intersecting zones of the treatment of the tiers took 66,348 ms, the rest of the step is 25,199 ms. If the rest is not accelerated, the budget 33 ms for both sets remains all **7,801 ms instead 66,348**. The next question is what work is still required for `Full` beyond perception and for `Simplified` between real updates. Start with motion separation, AI and body updates in the original NPC slots for which coordinates and state are already known; class price not considered to be withdrawn. Render, first screening time and daily parity, this pair did not measure.

Archive `~/.local/share/gothic-ai/mass-far-sim/4797c6db5-side-angle-witness/`: `results.txt`, `compare.py`, `oracle.patch`, `oracle/`, `control/`, `fast/`,  `floors.py` profile check, cell breakdown `near-cells.py`. Running `python3 compare.py .` inside the archive repeats the reconciliation of the state and calculation of the price without playing.

Platform verification on pure source: a self-contained island on Ryzen has passed all 900 frames of the route, 4 intersection, jump and landing; `failures`  `forbidden_paths` is empty (`island-report.json` in archive). This is a test of the platform, not measured FPS game.

 `check_walk` game scenario on Ryzen with `SIDE_PROBE_BLOCKS=2`, `NPC_PAIR_BOUNDS_FIRST=1`, `SOCIETY_WALK=3` (names with the prefix `JIVAT_`) passed **3/3**: Cavalorn went to the specified point and returned to 3,00 m from the hero without replanning. To run only in a copy of the script test bench, the preparation of lines read the full base, and the game read its native projection. Journal: `e2e-split.log` in the archive.

### Long-distance walk finishing (30 November 2026)

Five structural bottlenecks removed `JIVAT_SOCIETY_WALK=1/2/3`:

1. **Individual time limits for playing time (`walkWorldEnds`)**  [`worldobjects_societywalk.cpp`](../../../Jivat/common/world/worldobjects_societywalk.cpp) instead of global `walkWorldDeadline`: the expiration of the order/activity of one NPC removes the interval only for him, and not for all active going.
2. **Built-in cursor without allocations:** `std::optional<NpcWalkCursor> walkInterval`  [`npc.h`](../../../Jivat/common/world/objects/npc.h) instead of `std::make_unique` for each interval.
3. **O(1)-cache `NpcWalkCursor::advanceCache` + `Capacity = 32`** (~1,06 c instead of 8 steps) + `150 → 240 см` interval radius with a `150 см` rollback on steep slopes ([`npcwalkcursor.h`](../../../Jivat/common/physics/npcwalkcursor.h)). Eliminates Quadratic `WayHeights::advanceEdge` Repetition on Frozen Bodies;  `const read()` without `advanceCache` call saved for all other readers.
4. **Bat masks in `tickNpcs`** ([`worldobjects_npctick.cpp`](../../../Jivat/common/world/worldobjects_npctick.cpp), `DynamicWorld::NpcItem::isWalkFrozen()`  [`dynamicworld_npc.cpp`](../../../Jivat/common/physics/dynamicworld_npc.cpp)): `walkIntervalMask` (`std::popcount`) and `walkFrozenMask` (monotonic bit removal when you leave the freeze  `tickAabbs` updates the `lastMove` to the active body with a cursor at every step). Unfrozen walkers are no longer being traded inside `tickNpcs`.
5. **Compatible with `persistentSociety` (`WIDE=1` + `EARLY=1`) and `JIVAT_FAR_FIGHT=1`:** bans lifted `owner.persistentSocietyEnabled()` in `prepareSocietyWalk` and `assert(!persistent && dt>=idlePeriod)` in `tickNpcs`; `World::sleepSocietyNpc` exercise of active walking, and `Npc::societyWalkReady` rejects `societySleeping`.

**Checks:**
- **`gothic-physics-contract`** (Mac): passed (including `isWalkFrozen()` and bit-by-bit reconciliation of 20-step `advanceCache` against the recount from the anchor).
- **Bypass parity `scripts/bench/society-walk-handoff.bench`** (`WALK=0` vs `=2` vs `=3`, 200 clones, total RNG, save in the middle of the rib, camera rotation:) `npc-day.csv` (`e79dae3a2d1f2450`), `npc-day-events.csv` (`e3ab055411599544`), `world.json` (1 648 642 B, `f89d8a982a03e695`), `session-walk-mid.sav` (0 differences of `0/2/3`) and `session-walk-turned.sav` (0 differences `2/3`) matched byte. Pass coverage increased from `1170/1725` to **`1238/1725` (71,8%)** in window `far` and `1588/2360` to **`1656/2360` (70,2%)** in the `turned` (window precise saving: `487 + 1238 = 1725`, `704 + 1656 = 2360`).
- **Joint run of all three pilots** (`persistentSociety` `PILOT_GROUP=32, WIDE=1, EARLY=1` + `SOCIETY_WALK=3` + `FAR_FIGHT=1` + `npcscale 200`, 1 253 NPC, saving + Camera Return:)All three worked simultaneously without conflict (`sleeping=21`, `unique_held=66`; `society_walk_interval_actors=104`, `society_walk_slots_skipped=20207`; `far_fighters=2`, `far_strikes=6`, `exit 0`).
- **Pair scale on 1 500 clones** (2 553 NPC, `NPC_PAIR_BOUNDS_FIRST=1`, `NPC_SIDE_PROBE_BLOCKS=2`,  4 window with / 120 steps, Mac): `world.json` (2 293 247 B) by by byte coincided with `WALK=0/2/3` (`62de7625fdeb6ab3`), precise step saving (`13255 + 24478 = 37733`, 64,5% pass on the coming slots); on the established repeat `d_simp_ms`: `882,23` (`WALK=0`) → `854,04` (`WALK=2`) → **`792,14 мс`** (`WALK=3`, `6,601 мс/тик`, **−10,2%** to `WALK=0` and **−7,3%** to `WALK=2`).
- **Independent island platform on Ryzen** (`scripts/island.sh`, mandatory after `common/physics/*`)editing: passed (`exit 0`, `island_program`: `835` checks `900` frames, `4` intersection, `1` jump/landing, `forbidden_paths=[]`, `failures=[]`).

### Enabling `JIVAT_NPC_PAIR_BOUNDS_FIRST=1` and `JIVAT_NPC_SIDE_PROBE_BLOCKS=2` by default (30 November 2026)

Both NPC native body physics accelerators are switched to the default state on (with `=0` rollback and `=1` mode for side samples being saved):
- [`Jivat/common/physics/dynamicworld.cpp`](../../../Jivat/common/physics/dynamicworld.cpp#L40-L43): `JIVAT_NPC_PAIR_BOUNDS_FIRST`  `1` (`=0` turns off).
- [`Jivat/common/game/movealgo.cpp`](../../../Jivat/common/game/movealgo.cpp#L1518-L1522): `JIVAT_NPC_SIDE_PROBE_BLOCKS`  `2` (`=0` turns off, `=1` leaves only blank blocks skipped).
- Compliance fix build on Linux/GCC: added `#include <optional>` to [`Jivat/common/world/residentdistrict.h`](../../../Jivat/common/world/residentdistrict.h#L10).

**Checks:**
- **`gothic-physics-contract`** (Mac): passed in both modes (default-on and `=0`).
- **Pair scale on 1 500 clones (2 553 NPC, 166 tics, Mac):** `world.json` (`2 293 080` B, `sha256=b5a34cae86478aff`) and all counters (`dead=5`, `npc_native_combat_ticks=82260`, `npc_graph_fallback_ticks=91537`, `society_walk_steps=20447`, `society_walk_slots_skipped=39143`) matched **casually**; `npc_full_tick_ms_total`: `10 837,2 → 686,6 мс` (**×15,8**), `npc_simplified_tick_ms_total`: `48 642,8 → 2 139,2 мс` (**×22,7**), `elapsed_wall_ms`: `63,49 → 7,10 с` (**×8,94**).
- **Full 24 hourly `npc-day-parity` day on `dev-ubuntu`** (default-on against `PAIR_BOUNDS_FIRST=0 SIDE_PROBE_BLOCKS=0`): **100,00%** baptized parity (`npc-day.csv` `70,5 МБ`, `304 028` marking `1 052` NPC: `sha256=5bde7fe40994a0e5`; `npc-day-events.csv`, `12 262` events: `sha256=94489e619314a902`; all 16 strict tolerances `npc-day-parity.tolerances.json` — `pass`, `0,000 м` max position errors, `0` divergent NPC, `0` deaths).
- **Independent island platform on Ryzen** (`scripts/island.sh`, mandatory after `common/physics/dynamicworld.cpp`)editing: passed (`exit 0`, `island_program`: `835` checks `900` frames, `4` intersection, `1` jump/landing, `forbidden_paths=[]`, `failures=[]`).
- **Window /offscreen Linux Vulkan benches on Ryzen:** `society-walk-handoff` (`13 с`, `exit 0`, `slots_skipped=1588`, `npc_full=2,00 мс`, `npc_simplified=1,62 мс`) and `far-fight` (`16 с`, `exit 0`, `far_fighters=2`, `far_strikes=10`, `npc_full=0,69 мс`, `npc_simplified=1,67 мс`).
