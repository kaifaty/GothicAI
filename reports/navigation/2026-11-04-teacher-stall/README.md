# Memory teacher: exiting "the no start cage"

2026-11-04 — 2026-11-05. The memory teacher is no longer standing until the end of the episode when he does not find the starting cell: he comes out according to what the body testifies. Carrot follow when the object is lost bypasses the wall seen "by ear", and does not stand at the last point seen.

Results - all measurements on one runner (`043d3dd260ad`, `0f981e5b` engine), base `032e902aee6f…`; "no output:" same runner with switches main:

- **Follow validation, teacher (102 route, seed 18102027):**
  -  2–5 m after approach - **82,8%** vs. 78,4% (80% threshold passed);
  - further 5 m- 11,6% against 16,4%; closer to 2 m - 5,6% vs 5,2%;
  - contact — **1349 against 528**;
  - episode >200 decision-making `start_not_found` — **2 against 18**. The goal of "0"is removed by the user's decision 2026-11-05. Both remaining `follow-2367ff19a82ff774` and `follow-921e0b24d9d2740d` at the port grid are recorded as a constraint (section "Follow validation").
- **03-follow-hero ×3 seed, teacher:**  **83,0%** band (was 22,5% with a trace and 48,2% with a straight line), then 5 m 15,4%,  20 contacts, `start_not_found` 0 solutions (was 72% solutions).
- **The rest of the family, the teacher with the exit against him** (pairwise, run and walk):
  - arrivals are not worse, the median time too (more 2 paired SE nowhere else);
  - more on the run of arrivals on 3,9–8,3 p.p.;
  - episode >200 and the first thing you can do is 2 against 32.
- **Loss without standing, v5 on one runner:**
  - band +2,36 ± 1,15 p.p., further 5 m −2,64 ± 1,29 p.p  −2,10 ± 1,53 per episode;
  -  `last_seen` to `aside` in 8613 (3,6%) in 35 episodes.
- **Limitations:**
  -  follow teacher contacts increase by 2,5 times. All the increase in episodes where the output worked, 69% in two episodes at the grid;  60 episodes without dead end either before or after editing the 248 and 247 (contacts Section "Where Contacts Come From");
  - the test bench does not repeat the episode in another order of episodes in runner (Section "Protest Reproducibility,"debt [#937](https://github.com/kaifaty/GothicAI/issues/937)).

## Discussion

### How other projects do it

- **Cleaning up the robot trail in costmap.** In Nav2, the default obstacle layer clears the cells under the robot's contour on each update (`footprint_clearing_enabled: true`, [Obstacle Layer](https://docs.nav2.org/configuration/packages/costmap-plugins/obstacle.html)). In the static layer, this is turned off, and after cleaning, the map is restored (`restore_cleared_footprint`, [Static Layer](https://docs.nav2.org/rolling/configuration_and_development/configuration_guide/core_servers/costmap_2d/costmap_plugins/static/)). The message is the same as we have: where the robot is, there is no obstacle.
  - Trap: Only the current circuit is cleared. A robot that has already moved into a bloated zone may still not find a way.
- **Starting in a Dangerous Cage – Planner Error and Recovery.**  navfn scheduler in Nav2 at start-up in a lethal price cage fails ("Start Coordinates … was in lethal cost", [navfn_planner.cpp](https://github.com/ros-planning/navigation2/blob/b8bd93fa658ef37bf25c64df478cc3b0cec0c608/nav2_navfn_planner/src/navfn_planner.cpp)). And then the behavior tree cleanses costmap, and then round-trips Spin (1,57 rad), Wait and BackUp (0,30 m) ([tree-shop Nav2](https://docs.nav2.org/behavior_trees/overview/detailed_behavior_tree_walkthrough)).
  - Trap: Blind recovery. BackUp it goes backwards, even if the wall is behind it. The circle repeats until the attempts are over.
- **Link the start to the nearest free.** Training course CVUT on planning advises to separately mark the passability, taking into account the radius and the same nucleus of bloating to connect the start cell with the nearest passable space ([ARO, task 6](https://cw.fel.cvut.cz/b252/courses/aro/tutorials/homework06)).
- **Recast/Detour: `findNearestPoly`.** Start agent "attract" to the nearest polygon in the box of the specified sizes ([gamedev.net](https://gamedev.net/blogs/33/entry-2210775-more-recast-and-detour/)).
  - Trap: If the nearest polygon is behind the wall, "the agent teleports" through it. If the box is small, the search is empty and the path is not built ([forum Unreal](https://forums.unrealengine.com/t/ai-navigation-fails-with-navmesh-set-to-dynamic-runtime-generation/323366/12)).
- **Distance field.** Exiting the distance gradient to obstacles pushes out of the zone. But at dead ends, the field gives a local minimum, and the gradient additive makes the robot too careful ([GF-DWA, 2025](https://arxiv.org/pdf/2504.03260)).

Everyone has in common: starting in a "busy" cell is a normal situation due to bloating and outdated perception. It is solved by cleaning under itself and a short exit to the nearest free. Blind repeats and teleport through the wall - famous traps.

### Why is that so

The teacher ([`navmemoryteacher.cpp`](../../../Jivat/common/navmemoryteacher.cpp)) plans a near card of 64×64 cells over 25 cm with a 15 cm reserve around each dangerous cell "Under the body" it only forgives cells that are touched by the 15 circle (this is the 1–4 central cells). If the leg cell itself is dangerous, it seeks a way out no further than 1 m. Otherwise, it searches for the start cell no further than 125 cm, and the segment to it must pass without touching the supply of other dangerous cells. I didn't find it -- `start_not_found`: no keys. Memory does not change: the eye does not see the cage under the feet, and the teacher stands until the end of the episode.

The body is much thinner than these 15 cm: capsule CharacterVirtual - radius 8,2 cm ([nav-sim](../2026-11-04-nav-sim-research/README.md)). It is close to what the teacher thinks is impassable.

To see what is under the body, the test bench at `JIVAT_NAV_STALL_TRACE=1` in the first solution of each `start_not_found` band and then once in 5 with writes a portion of the near card ±10 cells around the legs. Next to the truth is written in the same system (`rasterLocal`, erosion of 20 cm). Run: 20 of follow routes that stuck in previous measurements, teacher without exit. Total 305 of such personnel ([`nav_teacher_stall.py stalls`](../../../scripts/nav_teacher_stall.py)).

| What's in the shot | Footage from 305 |
|---|---:|
| drop  ledge in one of the 4 cells under the feet | 299 (98%) |
| wall underfoot | 163 (53%) |
| leg-cage (`escape_required`) | 236 (77%) |
| human (`movable`) closer to 50 cm | 13 (4%) |
| intrusion: none of the 4 cells under the feet are passable | 171 (56%) |
| all 4 cells under the feet are passable | 60 (20%) |

Cells closer to 50 cm from the legs (4331 dangerous from the legs 7320):

| Canal | cell | Walking through | The height of the ground relative to the legs, the median |
|---|---:|---:|---:|
| drop | 1881 | 786 (42%) | 0 cm (1861 from 1881 - within ±50 cm) |
| ledge | 1930 | 908 (47%) | +89 cm |
| wall | 1142 | 162 (14%) | +89 cm (905 has land) |
| movable | 28 | 28 | 0 cm |

Median height ledge by frames - 89 cm, quartiles 74 and 124 cm. These are counters, tables, drawers and ledges.

**Conclusion.** The body is standing on the floor close to the object height of about 90 cm. The memory classifier ([`navigationmemory.cpp`](../../../Jivat/common/game/navigationmemory.cpp), `classify`) marks both sides of any difference greater than a step (50 cm) between neighboring cells by 25 cm: upper cell is `ledge`, lower cell — `drop`. So the floor at each counter is a `drop` strip, the width of the cage, and the top of the counter — `ledge`. If the body is thin and runs, it presses against the object: legs and neighboring cells fall into this band. Walls behave the same way: the hit of a beam into the wall marks the cage in which the face lies.

The eye can't fix it:

- `drop`  `ledge` is excreted from the earth of neighboring cells and held by 300 s;
- low hitting the wall at the feet erases only a new free beam that has passed in 25 cm from it. The rays from the head pass over the cells at the feet at a height of about 1,5 m.

This is not a beam error or height in one cell, but a 25 cm resolution and double-sided junction markup. We don't touch it: it's the network input, it's trained v5.

Running makes it worse: body in contact travels deeper into lane. In `follow-05959f69`, the previous streif output on the run led the body into `wall` cells and `drop` 254–255 ([past report](../2026-11-04-follow-trail/README.md#teacher-why-not-80)).

### How much is it

Teacher as main (`teacher-exit off`, follow still `follow-lost last-seen`), all families validation. The tempo outside follow is imposed by a test bench (`navdemos teacher-pace`), walk is a horizon ×3,064158265, as in [pace-v5](../2026-11-04-pace-v5/README.md). "Away" -- further 5 m from the object follow further 2 it's worth it. It's a "teacher's" decision without a goal forward and strafe; the reason is the `decide` rule, which gave the keys (`teacher_far_idle` in the keys `episode.json`):

- "danger" - step closed stock: `forward_blocked`, `side_blocked`, `behind_blocked`, `recovery_blocked`, `escape_blocked`;
- "careful" - `standoff`: moving target, carrot closer to 50 cm;
- "turning" – `turn`: Turning to the route on 35–55° without stepping on the plan.

| Tempo | Family | Decisions away | It's worth it | start_not_found | danger | careful | turn | Episodes from >200 snf |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| run | follow | 78 212 | 61,2% | **30,9%** | 14,7% | 9,7% | 4,7% | 18 from 102 |
| run | point | 34 446 | 58,5% | **19,8%** | 27,4% | 0 | 11,3% | 3 from 60 |
| run | object | 36 899 | 51,0% | **43,7%** | 0,3% | 0 | 6,8% | 7 from 179 |
| run | approach | 44 783 | 53,3% | **35,9%** | 8,6% | 0 | 8,8% | 7 from 101 |
| run | detour | 53 468 | 43,5% | **13,0%** | 17,5% | 0 | 11,1% | 3 from 121 |
| walk | point | 100 627 | 31,1% | 12,7% | 4,0% | 0 | 14,3% | 2 from 60 |
| walk | object | 314 819 | 71,7% | 9,0% | 5,8% | 0 | **56,9%** | 4 from 179 |
| walk | approach | 81 047 | 56,5% | 26,8% | 26,0% | 0 | 3,6% | 3 from 101 |
| walk | detour | 171 747 | 42,0% | 12,7% | 13,2% | 0 | 15,5% | 3 from 121 |

Shares - from decisions away; the "remainder" is standing - other (rules in the air, no direction, etc., ≤1,9%).

- **`start_not_found` — the main reason for running in all families:**  13% (detour) to 44% (object) solutions away from the goal.
- **Step stalemate less often** (9–27%).  object has a step other trouble: 57% solutions away - a turn in place. It didn't touch her; this is the next place where the teacher is.
- **Episodes Where the Teacher Stands >200 decisions without a start:** 38 on the run (18 follow, 20 in the rest) and 12 in step.

## Change

### Teacher: Exit by body certificate

Edited only in [`NavMemoryTeacher::decide`](../../../Jivat/common/navmemoryteacher.cpp). `NavigationMemory` the first part of the network is still visible `learner_input`.

1. **Own body trace.** Each decision is taken by the teacher to transfer the former foot points to the current body system: turn to the previous turn × 9° (NpcKeys without weapons rotates 90°/s, solutions once in 100 ms) and shift to the observed speed × 0,1 s The same model the teacher used to move the target. The last 3 m of track is stored, no more than 100 points. In the air, when falling, climbing and swimming, the trail is erased.
2. **No start cage - exit.** When `start()` finds nothing, the teacher searches for the near cell path (8 neighbors, no cut corners, no longer than 3 m):
   - the cells that are touched by a 15 circle around the legs are now passable, even if the memory holds danger there (except for live water);
   - the cells are also passable along their own track, except for the mobile one: there a person could stand up;
   - the remaining cells are traversable if there is no danger in the cell itself.  15 cm - convenient planning, and the body capsule - 8,2 cm;
   - the output ends in a cell whose entire square is clean with a 15 cm (`clear(центр, 27,5 см)`). Then the next decision will start;
   - the one with the lower output price + direct "distance to the teacher's goal is taken from such"cells, as A would rank A*. The same cell is selected from neighboring places;
   - dangerous cell on the way is on 25 cm more expensive, so free floor is preferable.
3. **Step out** — one axis without turning, as in the previous exit from the occupied cell: NpcKeys executes one axis, and the rotation would shift all memory cells in the body system. If no axle is left in the way of exit, the teacher turns to it. Your pace is a step;  follow test bench, as before, imposes running.
4. **The body also shows the opposite.**
   - The exit step (former or new), after which the body three solutions in a row moves slower than 18 cm / s, closes its direction to 5 s the. Closed point – 30 cm along the step, carried as a trail.
   - The exit cell to which the body came (close to 20 cm), but the start there was not found, the teacher 10 with does not choose again.
   - If the previous exit from the occupied cell does not have a clean unclosed step, it transmits the decision to the new exit.
5. **If there's no way out** — previous Behavior: Teacher stands, decision is considered `start_not_found`. Next to living water (close to 75 cm), the new output is not turned on: the previous stop at the water is saved.

 4 and target exit cell selection (2) came after the first 20 runs on difficult routes. Without them, the output did not get stuck, but the body rested on what memory does not hold: in `a1f36bb6` 2288, the decisions of the streak to the wall, in `9c4f5f3f`, the previous output of 200 was backed up in the obstacle. In `2367ff19`, the body walked between two locations, choosing the nearest exit cell each time. The table of runs - in How "to look for the rules".

The previous rules are not affected: found start, A*stock 15 see price unknown, taxi, recovery. Therefore, the teacher changes only where there was no start or the previous exit from the occupied cage rested on the teacher.

**Comparison switch:** `navdemos teacher-exit on|off` (default `on`, `NavMemoryTeacher::setBodyExit`). `off`  main bytes are returned to bytes: the contract checks both. Records made prior to editing, the contract reproduces `--body-exit off`.

### Carrot follow: Loss without standing

In `FollowTrail::unseen` ([`followtrail.cpp`](../../../Jivat/common/game/followtrail.cpp)), the lost object, with the line closed and the direction continued (`heading`), now costs "by ear,"as yet unseen. The direction to the object is turned by steps along 15° in both directions to 90°, the first point in 6 m is taken, the path to which does not cross the observed static hazard and which is not closer to 2,5 m to the object. New source — `aside`. The next one to stand at the last point seen (`last_seen`) will only be if everything is closed. The pass check (`nearFree`/`nearClear`) has not changed.

The `navdemos follow-lost aside|last-seen` switch ( `aside`, `FollowTrail::setLostAside` by default) returns the previous rule to the same runner.

### Test setup

- `navdemos teacher-pace own|walk|run` imposes a teacher's pace outside follow, as `--force-pace` policy (follow still governs `follow-run`).
- `episode.json` teachers: `teacher_body_exit`, `teacher_pace`, `teacher_branches` – which rule `decide` gave keys, according to all solutions; `teacher_far_idle` — (forward = strafe = 0) is further from the target  5 m for follow and 2 m for others; `teacher_far_decisions`.  follow 's still out `follow_lost`.
- `teacher-paths.jsonl`: `teacher_branch`, `body_exit_cm`;  `JIVAT_NAV_STALL_TRACE=1` – the area of memory and intrusion at the feet (`stall_patch`).
- [`nav_teacher_stall.py`](../../../scripts/nav_teacher_stall.py) and [`nav-teacher-stall-remote.sh`](../../../scripts/nav-teacher-stall-remote.sh) submit all measurements of this report: gq applications under `nav_job.py`, results in `/mnt/shared/gothic-ai/nav-teacher-stall/`.

## Follow validation

102  `follow_below_gate` (validation v5), action seed 18102027, CV, 240 s, carrot trail, teacher always running. Runner `0f981e5b` (engine of this branch,)base `032e902aee6f…`.

- **"Like main"** — the same runner with `navdemos teacher-exit off` and `follow-lost last-seen`. Replay 176 memory teacher records from the v5 (317 750 solution case  136 records with `start_not_found`) with `--body-exit off` gave 0 discrepancies.  138 records diverge with output.
- **v5** — `/mnt/shared/gothic-ai/nav-pace-v5/run/policy.navbc`, imposed run, sample softmax. The teacher only marks v5, so his `start_not_found` for v5 is not shown.

Shares - the time after the first convergence (≤5 m), folded by episodes. Contacts – Native CV contact fronts for the entire run.

| Configuration | With convergence | ≥80% | The 2–5 m band | Further 5 m | Closer 2 m | Contacts | Episodes from >200 snf | Decisions snf | aside / last_seen |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| teacher, no exit, `last-seen` (as in the main) | 91 | 61 | 78,4% | 16,4% | 5,2% | 528 | 18 | 27 191 | 0 / 520 |
| teacher, with an exit, `aside` | 100 | 73 | **82,8%** | **11,6%** | 5,6% | **1349** | **2** | 3142 | 985 / 1088 |
| v5, `last-seen` | 98 | 0 | 43,8% | 39,6% | 16,6% | 3588 | — | — | 0 / 12 515 |
| v5, `aside` | 100 | 0 | 45,5% | 38,0% | 16,4% | 3374 | — | — | 8613 / 4492 |

 gq (12 runner, `batch`):  2553 and 2682 s, v5 2523 and 2370 s

Paired differences on routes (after - to, average ± SE, number of routes):

| | Strip, p. | Further 5 m, p.p. | Contacts for the episode |
|---|---:|---:|---:|
| teacher: with output and `aside` - as main | +5,03 ± 2,31 (91) | −5,18 ± 2,18 (91) | +8,05 ± 4,49 (102) |
| v5: `aside` − `last-seen` | +2,36 ± 1,15 (98) | −2,64 ± 1,29 (98) | −2,10 ± 1,53 (102) |

The teacher in this pair changes both things at once: the exit and the loss rule. The effect of one loss rule on the same route is visible on v5: her teacher only marks.

**Where the teacher stood.** Teacher's decisions further than 5 m from the object (forward = strafe = 0), as per the rule `decide`:

| Teacher | Solutions beyond 5 m | It's worth it | start_not_found | danger | careful | turn |
|---|---:|---:|---:|---:|---:|---:|
| as main | 78 212 | 61,2% | 30,9% | 14,7% | 9,7% | 4,7% |
| exiting | 54 515 | 36,2% | 1,0% | 6,4% | 14,1% | 12,8% |

- "danger" - step closed stock: `forward_blocked`, `side_blocked`, `behind_blocked`, `recovery_blocked`, `escape_blocked`;
- "careful" - `standoff`: the target is moving, and the carrot is closer to 50 cm. All 3266 of such solutions in the diagnostic run without an exit came from the `unseen` source: an object not yet seen behind the wall, the bypass is closed to 90°, and the carrot stands against the wall. This is the rule of footprint for an unseen object; task didn't change him.

**Limitation: Two episodes with >200 decisions without a start** ("0"target is removed by the user's decision 2026-11-05):

- `follow-2367ff19a82ff774` — 1542 decision, the object is not reached;
- `follow-921e0b24d9d2740d` — 1218. Here is the 100% band after the convergence: the teacher is standing without a start already next to the object.

Without an exit, both are stuck more: 2310 and 2021 solutions, the object is never reached. Place one - port fencing: thin diagonal lattice, intrusively shows it line in the 2 cell.

- In `2367ff19`, the body is pressed in the inner corner of the grid. The exit step slides along it (about 5 cm per solution), so the "push and don’t move" rule doesn’t work. In the corner, the physicist drops the body at 35–45 cm and the cycle repeats.
- In `921e0b24` in 50 cm around the legs of 21 cage fresh mobile (people at the lattice) and 14 old tracks. The fresh, moving exit does not cross, and the teacher stands.

Two attempts to remove this are tested on the same 20 routes:

- hold the selected exit cage until it is reached;
- to exit through the traces of mobile older 3,5 s

 80,0% band vs 79,9% stranded 1 vs 0, 349 contacts vs 301. No win, both edits siphoned section (How to "look for the rules"). Both episodes are treated only by passing through people or editing a body slip - both out of task. The freshly mobile (people) teacher does not cross further: this is his former strict prohibition.

### Where are the contacts

Contacts in follow became 1349 vs. 528 (+8,05 ± 4,49 per episode). Discussion offline on the same two validation runs, without new runs (`nav_teacher_stall.py contacts`, total — `contacts.json`).

Stand counts contacts only for the episode (`follow_contact_entries`). In no run file, even in diagnostic tracks, there is no sign of contact on solutions. Therefore, the "teacher’s branch at the time of contact" does not come from the records. Episodes are broken down by what new code the teacher has reached (rule counters for the episode):

| Episodes | Episodes | Contacts: How main is edited | For the episode, Δ ± SE |
|---|---:|---:|---:|
| without `start_not_found` before or after editing | 60 | 248 → 247 | −0,02 ± 0,06 |
|  `start_not_found` before or after | 42 | 280 → 1102 | +19,6 ± 10,7 |
| exit worked | 48 | 316 → 1138 | +17,1 ± 9,4 |
| there was no way out, just `aside` | 2 | 19 → 20 | +0,5 ± 0,5 |
| there was no exit, there was only the previous exit from the occupied (cage with closed steps) | 42 | 180 → 178 | −0,05 ± 0,08 |
| none of this | 10 | 13 → 13 | 0 (all 10 matched by bit) |

- **Outside the deadlock, the editing of contacts does not change:**  60 episodes without `start_not_found` and 248 episodes 247.
- **All gain (+821) in 48 episodes where output worked.**
- **He's focused:**
  - more contacts were in 33 episodes, fewer in 6, and as many in 63;
  - 69% the increase is achieved by two episodes at the grid: `2367ff19` +440 (2 → 442) and `921e0b24` +123 (4 → 127);
  - 12 episode 92%.
- **Two episodes at the grid are two different mechanisms.** Diagnostic tracks of the same engine in the same order runner repeat these episodes.
  - `2367ff19`: after 29 s - 1585 exit solutions and 512 former exit from the occupied cell, 473 short output segment. In 468 cases, the exit immediately goes the same way: the start is found, but the leg cell is dangerous. The two exits are pulled in different directions, and the body beats in a box 40 × 180 cm in the corner of the grille.
  - `921e0b24`: one output segment in 566 solutions (101,8–158,3 s), exit path is not shorter than 103 cm: the 56 body c pushes along the lattice without advancing.
- **There's no minor edit here.**
  - The "exit-to-exit transfer" is the usual exit end: on 20 difficult routes it is in 13 from 14 exit episodes. Her interception would change behavior beyond the dead end.
  - The rule "no progress of 2 s – exit cell fails" would remove only the `921e0b24`. There are no longer 20 solutions without progress on 20 difficult routes. The episode would still be stuck.
  - Hold the exit cage has already tried (version 4) - the win did not give.
  - So there's no edits, just a review.
- **Other 46 episodes with release:**
  - +5,6 touch-up (310 → 569);
  -  16 → 0, solutions without a start 22 859 → 381;
  - the object is reached in 46 instead of 38;
  -  63,4% → 75,6% in 38 episodes with convergence in both runs.
  It's the price of getting out of the dead end, not standing in it: contacts for a minute run 1,72 → 3,15.
- **All 102 episodes:** contacts on 1000 decisions with (step by counter rules) 7,1 → 15,3.

### v5: standing at the last point seen replaced by a bypass

v5  `aside` vs v5 s `last-seen` on one runner (`0f981e5b`; the teacher only marks v5, so the teacher’s correction of v5 movement does not affect the teacher):

-  +2,36 ± 1,15 pp (98 routes) further 5 m −2,64 ± 1,29 p.p., contacts −2,10 ± 1,53 per episode;
- in sum: 45,5% band vs. 43,8%,  5 m 38,0% vs. 39,6% contacts vs. 3374 contacts 3588;
-  34 episodes with `last_seen` band 34,9% vs. 30,7%, further 5 m 54,3% against 59,0%.

**The source has changed**  8613 solutions from 240 744 (3,6%), 35 episodes: there where the `last-seen` rule would put the next one at the last point seen, it is `aside`. Decisions `last_seen` became 4492 against 12 515They are all locked up in the 90°.

## Reproducibility of the test bench

The same configuration on a single runner repeats exactly if each runner has the same order of episodes: runner does not reboot the world between them.

- **Teacher.** Four diagnostic runs of 20 routes in one order matched to a sign on all routes that were not affected by the editing. The same teacher in a full run (12 runner, another order) broke up with the diagnosis on 4 routes from the 20. For example, `2367ff19`: 33 solutions without a start in diagnosis and 1542 in validation. The two episodes were repeated in the same order as in validation 1542.
- **v5.** The 8 route repeat (each first in its runner) coincided with validation on 3 routes  5 has diverged from thousands of bands to 69% → 80% and 34 → 96 contacts `24c39e78`.  `aside`/`last-seen` also split up 27 episodes, where the rule never worked.

So paired SE this report also includes the noise of the order of episodes. The comparison "outside of the episodes that were not affected" was not used: such an episode with another runner story does not have to match the same. Duty — [#937](https://github.com/kaifaty/GothicAI/issues/937).

One comparison continued: run / object with output. 157 the first application was recorded (cancelled), 22 - the second, on the same runner. The rest of the runs were completed with one application;  run / point releases second entry only found finished 60 episodes.

## Other families

Validation v5: point 60, object 179, approach 101 (one of the performances was rejected by the previous selection,) and detour-val 121. Teacher with output vs teacher without him (`teacher-exit off`) on one runner, pairwise along routes. The tempo is imposed by the test bench: run - horizon 240 s, walk — 735,4 s Median – Playtime for all episodes. The failure is considered beyond the horizon (`limit_ms`) in the median, in each bootstrap sample, and in the "no worse" including failures that ended earlier (`actor_down`, `body_blocked`: to 17 episodes on run in detour, object and point step by step). The first version of the table took the actual end of such an episode; recalculation is unchanged. SE differences in arrivals - by route differences; SE the median difference is the 5000 of paired bootstrap route samples (seed 18102027). "Not worse" – Δ arrivals ≥ −2 SE and Δ medians ≤ +2 SE.

| Tempo/family | n | Arrivals without → c | Median, with, without, with | Δ arrivals, p. | Δ medians, c | No worse | S >200 snfwithout a | Routes with snf without exit | Getting/lost |
|---|---:|---:|---:|---:|---:|---|---:|---:|---:|
| run / point | 60 | 50 → 55 | 18,0 → 18,3 | +8,33 ± 3,60 | +0,27 ± 0,30 | yes | 3 → 0 | 6 | 5 / 0 |
| run / object | 179 | 170 → 177 | 7,9 → 7,8 | +3,91 ± 1,45 | −0,10 ± 0,16 | yes | 7 → 0 | 9 | 7 / 0 |
| run / approach | 101 | 90 → 98 | 12,4 → 12,4 | +7,92 ± 2,70 | 0,00 ± 0,40 | yes | 7 → 0 | 13 | 8 / 0 |
| run / detour | 121 | 98 → 104 | 12,8 → 12,8 | +4,96 ± 2,30 | 0,00 ± 0,52 | yes | 3 → 0 | 14 | 7 / 1 |
| walk / point | 60 | 50 → 51 | 78,2 → 76,2 | +1,67 ± 1,67 | −2,10 ± 5,62 | yes | 2 → 1 | 7 | 1 / 0 |
| walk / object | 179 | 141 → 150 | 36,0 → 35,3 | +5,03 ± 1,82 | −0,70 ± 1,63 | yes | 4 → 0 | 18 | 10 / 1 |
| walk / approach | 101 | 95 → 100 | 31,7 → 31,2 | +4,95 ± 2,17 | −0,50 ± 1,11 | yes | 3 → 0 | 6 | 5 / 0 |
| walk / detour | 121 | 90 → 91 | 53,7 → 53,2 | +0,83 ± 2,19 | −0,53 ± 3,35 | yes | 3 → 1 | 27 | 4 / 3 |

**Where the teacher used to be.** Decisions away from the target (beyond 2 m) without step, as per the rule:

| Tempo/family | Worth it: no | start_not_found: without | danger: without → c | turn: no → c |
|---|---:|---:|---:|---:|
| run / point | 58,5% → 31,6% | 19,8% → 0 | 27,4% → 6,3% | 11,3% → 24,9% |
| run / object | 51,0% → 12,8% | 43,7% → 0 | 0,3% → 0,5% | 6,8% → 11,9% |
| run / approach | 53,3% → 20,6% | 35,9% → 0,0% | 8,6% → 5,4% | 8,8% → 14,8% |
| run / detour | 43,5% → 23,7% | 13,0% → 0,0% | 17,5% → 5,3% | 11,1% → 15,9% |
| walk / point | 31,1% → 32,6% | 12,7% → 0,0% | 4,0% → 10,3% | 14,3% → 22,3% |
| walk / object | 71,7% → 63,1% | 9,0% → 0,0% | 5,8% → 1,0% | 56,9% → 62,0% |
| walk / approach | 56,5% → 10,8% | 26,8% → 0 | 26,0% → 1,8% | 3,6% → 8,9% |
| walk / detour | 42,0% → 36,3% | 12,7% → 0 | 13,2% → 14,7% | 15,5% → 20,9% |

Shares - from decisions away; and the sign of every. On the run, the edit affected the outcome of the routes where the exit worked at least once he was on 10, 10, 22 and 18 route point, object, approach and detour. Exodus changed on 7, 13, 27 and 16 routes.

- The only loss on the run, `detour-3a185b16`: no exit coming for 11 s, with the exit the body rested sideways (`side_blocked` 302 decision) and did not reach. There are no decisions without a start, neither there nor there. So the divergence came from the previous closed-step release or from the order of episodes.
- The remaining two episodes are a step with >200 decisions without starting are the same place in two cohorts (`point-d2915db8` and `detour-b3301594`):
  - with 929 solutions, without output 7241;
  - there's no arrival there or there;
  - with output, the teacher circles closer to 2 m from the target: 6748 exit solutions.

 gq applications, seconds (12 runner): run without 469 / 575 / 618 / 716 output 128 / 238 / 481 / 575 (point / object / approach / detour;  point and object with the release - the time of the second application: point she only found ready 60 episodes, object added 22); walk without output 1291 / 3991 / 1408 / 2092, with output 1586 / 3003 / 1017 / 1745.

## Living place 03-follow-hero

Frozen Live Dial (`/mnt/shared/gothic-ai/nav-live/baseline/extension/943431e2590c-a2964efaf4f4/suite.json`), seed 18102027–18102029, CV, window and video.  `Gothic2Notr` game of the same build (`57674113d74a`), `032e902aee6f…` base, trail carrot, teacher running, v5 - imposed run.

| Model | The 2–5 m band | Further 5 m | Closer 2 m | Contacts (3 seed) | Decisions without a start |
|---|---:|---:|---:|---:|---:|
| teacher, trail, until corrected ([past report](../2026-11-04-follow-trail/README.md)) | 22,5% | 76,9% | 0,5% | 18 | 72% decision-making |
| teacher, straight, until corrected | 48,2% | 50,2% | 1,5% | 61 | — |
| **teacher, with exit and `aside`** | **83,0%** | **15,4%** | 1,5% | 20 | **0** |
| v5, trail, until edited | 34,8% | 56,0% | 9,2% | 79 | — |
| v5, `aside` | 49,8% | 37,5% | 12,7% | 80 | — |

By seed, band / further 5 m / contacts:

- teacher — 83,5% / 14,9% / 5, 82,1% / 16,4% / 10, 83,5% / 14,9% / 5;
- v5 — 48,2% / 40,8% / 23, 52,3% / 32,0% / 33, 48,8% / 39,8% / 24.

Lines "to edit" taken from the previous report (another assembly), the comparison is indicative. Video, top view and timeline - `/mnt/shared/gothic-ai/nav-teacher-stall/live/trail/{teacher,v5}/seed-*/`, summary — `live/trail-summary.json`.

## How to find the rules

Each version of the rules was tested on 20 follow routes that were stuck in previous measurements: teacher, diagnostic tracks, 6 runner. Pool after first encounter:

| Version | Episodes from >200 snf | Decisions snf | The stripe | Further 5 m | Contacts | With convergence |
|---|---:|---:|---:|---:|---:|---:|
| exit | 7 | 12 359 | 69,6% | 26,7% | 155 | 17 |
| 1: trailing and cageing without danger | 1 | 2486 | 76,2% | 19,3% | 268 | 18 |
| 2: + closed steps ("pushed and not moved") | 1 | 1368 | 81,9% | 13,3% | 263 | 19 |
| **3: + the cell to reach the goal, not achieved again** — final | **0** | **204** | 79,9% | 15,2% | 301 | 20 |
| 4: + holding the exit cell, passing through old traces of mobile | 1 | 1747 | 80,0% | 15,3% | 349 | 19 |

- **Version 1:**  `a1f36bb6`: The 2288 decision body is pushed into a wall that is not in memory.  `9c4f5f3f` 's previous output 200 with five-in-a-barrier. Hence the closed-step rule.
- **Version 2:**  `2367ff19` body walked between two locations in 40 cm. Hence the choice of the exit cell on the target and the prohibition to repeat the cell, where the start was not found.
- **Version 4** I was aiming for two episodes at the port grille, which remained in the full run version 3. The win didn't give and pumped away. Full measurements of this report - on the version 3.

Repeat the episode in the same order as in validation, reproduced the 1542 solution stuck in `2367ff19` on 3 versions and 4. So it is not accidental, but depends on the previous episode in runner (section "Reproduceability of the test bench").

## Checks and cleaning

- **Contract** `gothic-navmemoryteacher-contract --self-test`: 43 self-checking, 0 discrepancies. New cases:
  - body passed 1 m on the free floor, and the walls lay on their feet and track: without exit, the teacher stands, with exit, moves back on the trail without turning;
  - ring of walls in the cage from the legs with one slit: the 15 cm reserve closes it, the exit passes;
  - the gap is actually closed: after three steps without movement, the teacher does not push it.
  No-Exit "Options Check" That The Former Teacher Is Worth It.
- **Replay** `--body-exit off` 176 corpus memory teacher records v5 (317 750 solutions all 136 records with `start_not_found` and 40 random:) 0 discrepancies;  138 records differ with output (123 856 solutions).  jump entries are made by a v2 teacher and not included in replay.
- `gothic-followtrail-contract`: pass. The case of "the x = 400…600, z = 100…120, (480, 0, 0), the object is hidden in the (500, 0, 1500)":
  - with a closed straight line and continuing the direction of the carrot goes around the end of the wall, without crossing it and not closer to 2,5 m to the object;
  -  `follow-lost last-seen` - to the last point seen;
  - with walls from both the west and the east (all closed to 90°) - to the last point seen.
- **Assemblies:** Mac — `Gothic2Notr`, `gothic-body-runner`, contract (RelWithDebInfo); Ryzen — same goals and `content-convert` in smoke every version of the engine.
- **Editing the audit** (runless):
  - the table of static families is recalculated with a dip over the horizon;
  - contact-making (`nav_teacher_stall.py contacts`);
  - in launcher - one application for the catalog live, smoke entirely under one lock (assembly, cleaning of short episodes);
  - replay falls if the contract has not given meters or its exit code does not coincide with the number of discrepancies;
  - the Duty of Isolating the World Between Episodes — [#937](https://github.com/kaifaty/GothicAI/issues/937).
- **Python:** `python3 scripts/check.py plan` — no test is selected for the diff.
- **All runs** —  gq applications `scripts/nav_job.py` ([`nav-teacher-stall-remote.sh`](../../../scripts/nav-teacher-stall-remote.sh)). Results: `/mnt/shared/gothic-ai/nav-teacher-stall/` (645 MB): `validation/`, `diagnose/`, `repeat/`, `live/`, `replay.json`, `report.json`. Tables — `nav_teacher_stall.py report`.
- **Cleaning:**  Ryzen (`~/gothic-ai/nav-teacher-stall`: snapshots, builds, venv, caches) deleted `nav-teacher-stall-remote.sh clean`;  `/` is free on 142 GB.
