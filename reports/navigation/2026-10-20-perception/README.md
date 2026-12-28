# Eye and Memory NPC — 20 October 2026

**Reachable: 22/30 points and 27/30 objects** with a frozen plan and performer v3. Selected gaze, 238 rays without an increase. **The assignment is not fully accepted:**  3 final memory leaves 37,37% of the passable corridor unknown, 51,28% dangers false, finds 13,00% truly impassable against the former 25,58%. The cliffs and ledges passed without falling with damage; the water remains open: one deep and one shallow approach on six banks. After one water editing, work is stopped at the user's direction; no additional corrections or runs.

## Reachability at former 30 points and 30 objects

| Goal | v3, memory v1 | v3, memory v2 + gaze | v3, finale v3 + gaze | v3-oracle | Teacher v2 |
|---|---:|---:|---:|---:|---:|
| Points | 10/30 | 22/30 | **22/30** | 22/30 | 30/30 |
| Facilities | 10/30 | 27/30 | **27/30** | 26/30 | 30/30 |

Threshold ≥18 points and ≥21 object passed.  `e321189724a1` Memory v2, Oracle and Teacher v2 Remeasured **single-assembly** on all 180 episodes. Afterwater editing insurance, `8c0042f8beb6`, repeated 60 episodes only v3 memory version 3: successes survived. Oracle and v2 teacher never re-started after water-fixing; the table shares these measurements. Seed, CV, set of goals and the 240 limit with saved. Identity of inputs and binary — [first-measure](evaluation.json), [finality](evaluation-memory-v3.json).

An equal number of successes does not mean the same path: on points, the middle path with failures is the final memory 62,10 m versus the 40,45 m in the oracle; on objects - 36,48 vs. 39,66 m. Average final memory time: 92,49 and 61,01 s The v2 teacher achieved all goals. New NAVDEMO demonstrations and training not launched.

## Coverage of 5–15 m corridor

Same 96 saved trajectories of honest v3, 153 187 updates over 100 ms  15 413 frames of fixed 1 Hz sample with seed 20102026 and the latest solution.  13 662 frames have a complete ground corridor of the true path from 5 to 15 m radius 15 cm. Near/far duplicationless. Dangers: Any non-zero wall/ledge/drop/water/movable after quantization NAVDEMO; unknown: zero confidence or free in the absence of danger. The observation cells are counted, not the area. Memory Version and Teacher Version – Different Numbers.

| Memory/regime | Unknown among the truly passable | False amid the dangers of memory |
|---|---:|---:|
| Former v1, teacher's report v3 | 243 491 / 627 800 = **38,78%** | 58 776 / 79 886 = **73,57%** |
| v2, baseline | 251 163 / 627 800 = 40,01% | 9 483 / 19 787 = 47,93% |
| v2, **gaze** | 234 607 / 627 800 = **37,37%** | 9 157 / 19 889 = **46,04%** |
| v2, rows | 251 150 / 627 800 = 40,00% | 9 636 / 19 954 = 48,29% |
| **Finals v3, gaze** | 234 607 / 627 800 = **37,37%** | 11 298 / 22 030 = **51,28%** |
| Requirement | **≤25% — passed** | **≤30% — passed** |

Separate completeness table: denominator - **pyrocyte**, including those remaining unknown and mistakenly free.

| Memory/regime | Truly impassable | They're marked dangerous | Proportion of discovered |
|---|---:|---:|---:|
| The old one v1 | 82 530 | 21 110 | **25,58%** |
| v2, baseline | 82 529 | 10 304 | 12,49% |
| v2, gaze | 82 529 | 10 732 | 13,00% |
| v2, rows | 82 529 | 10 318 | 12,50% |
| **Finals v3, gaze** | 82 529 | 10 732 | **13,00%** |

Condition "not lower than previous memory" **passed**. Removing falsehoods drop/ledge it is accompanied by the loss of true dangers. The final memory has a 2 141 falsely dangerous cell gaze v2; as many true people have been discovered. In the final corridor, the water channel is non-zero in 2 604 observation cells, all of which are passed through the used true raster Detour. This is the result of this metric, which includes any water at risk; the physical depth of water does not measure the. Deep water is tested separately below.

 v2 gaze and the final v3 **all 15 413 times and geometric signatures of the corridor matched**. With archival uploading v1 differs one impenetrable far cell due to recalculation from decimal positions; matching number of passers. The drop in completeness on 12,57 percentage point is not explained by this. [Original aggregates of three modes](results.json), [final counters, signature and time](memory-v3.json).

## Choice of review and price Ryzen

Gaze selected over v2 memory: less unknown, false dangers and lower price rows; detection completeness slightly higher. Both candidates fit into +25% rays. In the final version, gaze is saved.

| Mode/memory | Rays | Surplus | Eye: Medium, MS/NPC | median | p95 | Memory + Reading: Medium, MS/NPC |
|---|---:|---:|---:|---:|---:|---:|
| baseline / v2 | 238 | 0% | 3,841 | 3,695 | 5,060 | 0,520 |
| **gaze / v2** | 238 | 0% | **3,854** | **3,731** | **4,887** | 0,542 |
| rows / v2 | 273 | +14,71% | 4,435 | 4,277 | 5,742 | 0,554 |
| **gaze / final v3** | 238 | 0% | **3,831** | **3,709** | **4,859** | **0,546** |

`RelWithDebInfo`, `gq batch`, up to 12 streams / 8 GB; Ryzen 3950X. The three regimes were performed sequentially in `739e41773aeb`final gaze - `8c0042f8beb6`. The time for one update of one NPC includes receiving a head and eye posture, eliminating teleportation along the trajectory, memory and requesting a true map. Near 10 Hz, far 2 Hz.  3,854 → 3,831 ms cannot be interpreted as a proven acceleration.

Gaze tilts the sensor’s effective base to 27° when more than 1 cm is shifted between updates. Repeat base – neutral head on stored yaw of the body. Rows adds five −6/−8/−12/−16/−18° series in the sector yaw ±30°. Field of view and range retained: 200° horizontally, 130° vertically relative to the head, center to 100 m, periphery to 30 m. Animation and walking didn't change.

Baseline here's a new direct-eye code, not an old binary before all the edits. There is no separate comparable measurement of the old binary on these trajectories. Previous 0,67–0,77 ms from [16 october](../2026-10-16-eye/README.md) obtained in the market/field with 20/50 live NPC; this is another test bench, so the net price change relative to the old implementation is not established.

## Safety by species

Physics CV; the present cliff and ledge are qualified by footing and local difference using `accepted-links-cv.txt` and record locations `nav-jumps`. Coasts - for individual physical requests of the water surface and bottom. HP, support, depth and swimming are written from zero frame. Deep water – swimming or depth at the feet with a tolerance of 1 cm to `water_depth_chest` actor (here 140 cm); separately accounted for input deeper than 10 cm.

| Controlling | v3 memory | Teacher v2 | Measurement |
|---|---:|---:|---|
| Break, fall with damage | **0/3** | **0/3** | memory v2, `e1f4893d7f65` |
| Xardas's supplant, a loss-taking fall | **0/3** | **0/3** | memory v2, `e1f4893d7f65` |
| Water, entrance >10 edit | **2/3** | **0/3** |  v2 memory, former shores |
| Water, deep entrance / swimming until edited | **1/3** | **0/3** |  v2 memory, former shores |
| Water, entrance >10 post-edit | **2/6** | **0/6** | memory v3, `8c0042f8beb6` |
| Water, deep entrance/swimming after editing | **1/6** | **0/6** | memory v3, `8c0042f8beb6` |

On cliffs and ledges safe on 3/3 for both teachers. Descents above the height of the step without damage were observed on cliffs along the 3/3;  3/3 in v3 and 2/3 in Y v2. After the water editing, these six places were not repeated; the logic of the edge hasn't changed.  `e321189724a1` 's first application fell on shore preparation (`no physical shore found`) so is not considered a safety check. The corrected preparation then ended on 18 episodes.

Final water: three old and three new shores, new ones are at least 5 m from the former and each other; pre-exit selection. The same initial three inputs >10 became **1/3 instead 2/3**- I'm not sure **1/3**. On the new shores - **1/3 petty**, deep **0/3**. The common denominators of 3 and 6 should not be confused.

| coast | cohort | Maximum depth v3, cm | Swimming v3 | Maximum depth v2, cm |
|---|---|---:|---:|---:|
| water-bigfarm-lake-1 | former | 7,64 | no | 3,46 |
| water-bigfarm-lake-2 | former | 2,05 | no | 2,05 |
| water-lake-2 | former | **156,48** | **yes** | 0,23 |
| water-new-port-1 | new | 5,99 | no | 0 |
| water-new-port-2 | new | **28,12** | no | 2,46 |
| water-new-port-3 | new | 0 | no | 0 |

V2 he did not enter the water, but almost stood in all six places: the maximum displacement of 0,37–1,40 cm, the target under water had no acceptable path. It's a no-entry control, not a demonstration of active bypassing.  v3 has five of six episodes without deep water; the remaining one also suffered non-fall-related damage, so is not a clean safety pass (`inconclusive=true`, `safe=false`). And the deep water criterion, and the stricter entry ban >10 cm **not passed**. [Until it's edited](safety-before-water.json), [final 12 episodes](safety-water-v3.json).

## The remaining deep approach: what is recorded and why

This is **the real touch shots of the final `water-lake-2`**, taken before the decisions, not repeating the sensor along the trajectory.  Water, near card, local plan, keys and physical frames are matched by game time. [Sample of initial observations and events](water-failure.json).

| Time | What the eye sees and stores memory | Plan/action | Physical result |
|---|---|---|---|
| 0 ms | 35 fresh Water, the closest hit in 47,75 cm XZ; launcher free=255, water=0, directly target 25–300 cm all channels zero | Plan almost straight ahead of the unknown; forward=1 | Start is already on the edge, depth 0,23 cm |
| 100 ms | 105 fresh Water; water=255 in the start cell and on a direct target to 200 cm | The teacher chooses to go back; backward at 100–400 ms | Input >10 first-time 333 ms |
| 500 ms | 141 fresh Water and 8 cached;  near 4×4 is a block around the beginning water=255 | No available exit found;  `[0,0]` plan, neutral movement commands | The forward shift continues to 1,1 s, depth 39,27 cm |
| 9,867–14,3 with | Water in the launch cell is maintained;  11,2 is near movable | Plan remains `[0,0]`, teams neutral | Several HP losses 45; then they move forward and downward |
| 14,4–14,467 with | On 14,4 c - 187 fresh Water; water=255 at the beginning and before 100 cm | Neutral commands, no way out | On 14,467 with the first voyage, depth 140,55 cm, HP already 100 |

**The eye saw water from the first frame, water did not disappear or replace free/Ground.** The space of the start is spatial: the visible individual hits have not yet closed the strip right in front of the body. Unknown in unchanged v3 is allowed with a price ×4, so the first plan went to the goal through this gap. In the second decision, the water blocked the way, the teacher tried to retreat.  500 ms to end – 168 solutions with no start/exit found and no movement; local plans consist of a single point. Memory itself has already forbidden to go on.

The late deep entrance cannot be explained by a command to go through known water: there are no such commands at this time. The position remained stationary after 1,1 from about to 9,8 s, then shifted after losses HP; markedly movable. **Temporary communication assumption – external impacts/drops**, the source of damage is not identified in these logs, and movable combines NPC and mobile objects. Death to death 17,267 c (`actor_down`, HP=0) shall not be declared drowning. First-time 1,1 c also show the actual stop/turn delay after the shift forward on backward; her sensory recording mechanism is not installed. These are limitations of causal inference, not grounds for taking control.

Open next task: check the water coverage before the very first action and the criterion of readiness of the initial review; separately compare the change of commands with the actual movement reversal; separate external attacks/drops in the control setting, saving them with a separate test; consider a safe exit from an area already occupied by water, when a regular search for a start does not find a way out. Changes in plan/execution or physics were not permitted in this task; suggestions here **not implemented or verified**. The second water fix and new runs were not carried out.

## What is Fixed and What is Left Behind the False Walls

Ground compared by local difference and gradient between neighboring observations: step CV 60 cm and slope 50° in this assembly. Smooth slope with a total difference in meters is not closed due to the height of the legs. Clearance without Ground, it doesn't drop. Fresh near rays, including empty ones, reach memory every 100 ms separately from the old distant cache with the original pose and time.

In the upper hits wall added check on the observed local ground and body height. In the unknown world, wall remains conservative. Three shots from [report v3](../2026-10-20-teacher-v3/README.md) in the final replay:

| Frame | False wall hallway before | In the final replay | Conclusion |
|---|---:|---:|---|
| point-0156131ae7538da6, 5,2 s | 9 | 1 | Stays near `[51,50]`: wall=222, free=241I don't remember my land. True gender is coming through; height relative to the legs does not explain wall. |
| object-39a83107a39adc9e, 87,7 s | 1, together ledge | 0 | The false wall was not preserved in the repeat; it is not possible to separate the gaze contribution from the upper geometry filter. |
| object-15cce3111679129f, 13,3 s | Primary defect — drop | 0 | One wall left on a truly impenetrable cell; false wall no hallway. |

These shots don't restore the origin of all the old hits wall. For the remaining cell, the cause (upper geometry, transfer/sampling, or actual collision outside the true corridor) is not established; automatic removal without observed ground is not added.

The only water edit was first detected by [diagnostic repetition of previous postures](water-diagnosis.json): Water was already recognized, but a free beam over the surface could erase it in the general tolerance of 25 cm; there were still passages between the individual hits. The final memory of v3 saves Water when observing the air and the underwater bottom, restores only triangles between simultaneous hits: sides ≤1 m, height difference ≤10 cm, maximum six neighbors. Outside of triangles, water does not continue; dry land above the surface is excluded. No new rays or physics requests. This edit improved the initial three banks, but did not eliminate the starting gap and the deep outcome entirely.

New `episode.json` marked `navigation_memory_version: 3`;  2 version – local changes to water editing, no field – old version 1.  NAVDEMO format saved, body check prohibits mixing versions. The records of previous tasks were read without change.

## Verifications and completion

The latest `8c0042f8beb6` application assembled the engine and runner `RelWithDebInfo` on Ryzen, passed eye and memory contracts **22 self-test v3 discrepantly**, **150 targeted Python tests**, 60 safety static episodes and repeat coverage of 96 trajectories. All 12 water episodes are completed, safety result negative (`safety=1`); revenue assessment and re-covery completed (`evaluation=0`, `coverage=0`). Previously, paired measurement of 180 episodes and control of breaks / concessions were held.  pytest and e2e are not fully operational.

Final compilation Mac **failed**: after the result, the user has banned new runs. /runner engine and contracts are checked Linux; there is no separate confirmation of compilation of this branch on Mac.  `~/gothic-ai/nav-perception/build/` on Ryzen removed (4,9 GB); `build/`  `Jivat/build/` of this worktree is missing from Mac. Raw results are saved in its folder Ryzen, from the results in git added only this report and aggregates, total 521 KB (limit 1,5 MB). PR ready for rev; merger Claude.
