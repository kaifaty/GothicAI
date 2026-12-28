# Carrots of familiar roads from memory NPC

2026-11-05. Continuation [projection-window](../2026-11-04-roads-carrot/README.md) (#865). A carrot moves to a later section of the route only if NPC saw a direct passage to it free. The rebuilt route begins with the nearest familiar node to which the memory has not closed the passage. If memory is closed, the route begins where NPC has left the previous one.

**Outcome.** Rule made and tested; after the review, the refusal of the initial projection behind the wall was added (section "Refusal of the initial projection"):
- **With the refusal of projection against the branch of the last move, on one test bench:**
  - 60 point — 52/60 → 53/60; edited 200ffb1a and ca319fd7, lost f4770074The rest of the change in outcome is the spread;
  -  51/60 → 51/60 without changing outcomes;
  - 05-wall-pocket — 3/3, trajectories are bitwise;
  -  v5 24/27, 10/11 teacher, outcomes same.
- **The wicket of the last move against main** (the number below, until the projection is abandoned):
- **05-wall-pocket ×3:** 3/3 (main 1/3, locality 2/3).  seed 18102029 starts on 2,4 with no longer behind the wall.
- **60 point, v5:** 51/60 against 50/60  main. The second run of the same main gave 52/60, and 4 from 60 routes changed the outcome. The difference between 50 → 51 lies within the spread of runs. On both runs of main, only the 4 branch differences are repeated won 6789b2f9 and f4770074lost 965c6345 and 200ffb1a.
- **Teacher on the 60 point:** 51/60 before and after, no route changed. Time in a pair of −1,78 with a pair SE 3,01 with - no worse.
- **Live kit whole:** v5 24/27 against 22/27  pace-v5. All the gains — 05-wall-pocket (1/3 → 3/3); no lost seats. The teacher drove to 10 from 11 places as in pace-v5.
- **965c6345 and f4770074** that's the rule you don't catch up with. The late section is there behind the real wall, not behind the loop cut (section "Where the previous races helped"). The requirement "both reach was" removed by the decision on the results of the first (move section "Decisions").

## Change

- **[`KnownRoads`](../../../Jivat/common/game/knownroads.h)** geometryless. Caller transmits `PassageCheck`: verdict of memory of the direct passage - `Free` (all passage was seen free), `Closed` (seen static danger), `Unknown`.
  - **Catch-up.** After the rule of the window, the nearest point of the whole broken is taken. Progress passes to it if it is further along the route, closer to NPC (1 cm stock) and pass to it `Free`. The same thing, immediately after the restructuring. Diagnostics — `Guidance::caughtUp`.
  - **Start of restructuring.** From 32 the nearest familiar nodes are taken the first, the passage to which is not `Closed`. If everyone is closed, the start is a node of the previous route, which has already passed (where NPC left the route). For the first route of the episode, the nearest node, as before. Diagnostics — `Path::startSkipped`, `startFallback`, `startDeparture`.
  - **Initial projection after restructuring.** If the passage from NPC to the projection point on the new `Closed` route, progress remains at the start (node, F8). Diagnostics — `Guidance::projectionRejected`.
  - **Asymmetry of intention.** Catch-up misses a piece of road and requires positive evidence (`Free`). The start and initial projection are rejected only on evidence of danger (`Closed`): the unseen ground is not a wall, and at the beginning of the episode, memory is almost empty.
  - Without verification (empty predicate) the rule is the same. Offline re-confirms this: carrots matched all 356 934 solutions.
- **[`NavigationPassage`](../../../Jivat/common/game/navigationpassage.h)** — memory check-up `followtrail.cpp`.
  - `near()` — previous near card check. `FollowTrail::nearFree`/`nearClear` it is caused by the signature and behavior (`gothic-followtrail-contract` passes).
  - `check()` the near card reads the far card (2 m).  far cells only close the passageway if there is no free land or danger; free, but without danger. Familiar cells (`familiar`) – a priori knowledge, like a teacher, and do not decide.
- **[`navdemos`](../../../Jivat/common/navdemos.cpp)** before driving, point reads the NPC memory view and passes the check. Each decision is written in `roads-guidance.txt` (progress, rebuilding, catching up, shift start, backup, carrot, abandonment of projection, broken after restructuring). Counters added to `episode.json`  `roads_*`.  `JIVAT_NAV_ROADS_CLOSED_TRACE=N` writes `roads-closed.jsonl` for diagnosis only: on each restructuring, all the verdicts of the passage and the memory cell that closed the passage (channel, distance from NPC, under the body of a li) do not exceed N lines per episode. Network input, teacher and `NavigationMemory` have not changed.
- Contract [`gothic-navigation-roads-contract`](../../../Jivat/tests/navigation_roads_contract.cpp), case `guidanceMemory`:
  - the hairpin cut, seen free, catches up;
  - the area behind the wall and the area behind the unseen land - no;
  - restructuring misses the knot behind the wall seen;
  - if all nodes are closed, the first route starts from the nearest one, the next from the place of departure from the previous one;
  - the initial projection behind the wall is rejected: the passage to the point of progress and to the carrot after restructuring is not `Closed`.

## Offline again

[`nav_roads_carrot.py`](../../../scripts/nav_roads_carrot.py) with [`nav_roads_carrot.cpp`](../../../scripts/nav_roads_carrot.cpp) run away 7 kit #865 (298 episodes 356 934 solutions) and runs #865.

**What the replay checks and what doesn't.** Memory is not stored in the records, so repeating old sets does not check the real memory NPC. He shows two things. First, without memory, the branch is the old rule. Second, it tends to behave when memory sees everything (`--passage oracle`, oracle in place of memory). Real memory is checked only by closed runs on the Ryzen; repeating their records (`--recorded`) considers in conjunction what the carrot did, but does not double-check the memory itself.

- **Measuring oracle** — I will add a test bench (`newworld_zen-98a29c4354ebdaa3.navmesh`), only offline. The segment "behind the wall", if the Detour beam rests on the edge of the passable surface before 50 cm to the end, and the circumference is intermingled longer than the straight line is greater than on 1 m. Without the condition of bypass, the beam "rested at the" top of the polygon where the path is equal to a straight line the path is the same (05-wall-pocket- Go ahead WERFT: 3,88 m 3,88 m). Next to each number behind "the wall -" the raw number of beam hits without the circumvention condition ("rays").
- **"Progress"** — jump, catch up out the window or distant primary projection.
- **"Start event"** — a redesign whose first node is different from the previous.

| 7 kit | Skipper | Far-off primary | Crawl | Lag behind | Catch-up | Advances beyond the wall (ray) | Start event, behind the wall (beam) | Reconstruction | Carrots like main, clean episodes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| main (window, `063bded3`) | 0 | 0 | 0 | 1 572 | — | 0 (0) | 515, 270 (313) | 16 108 | — |
| broken (`d61ca9cb`) | 28 | 57 | 204 | 0 | — | 38 (46) from 85 | 514, 270 (313) | 16 107 | 336 486 / 356 934 |
| branch | 0 | 0 | 0 | 1 572 | 0 | 0 (0) | 515, 270 (313) | 16 108 | 356 934 / 356 934 |
| branch, oracle as memory | 0 | 0 | 0 | 814 | 43 | 0 (6) from 43 | 786, 58 (549) | 56 550 | 275 252 / 356 934 |

Line branch "-" the current code, with the refusal of the initial projection behind the wall seen (section "Refusal of the initial projection"). Without it there were: catch-up 42, start events 812 (75 behind the wall), rearrangements 56 493, carrots like the one in the carrot main 287 577.

- **Branch without memory** it is similar to main bitwise.
- **oracle branch.** Catch up 43, none beyond the wall by oracle definition; the beam touched the edge in 6 of them, the path is not longer than a straight line than at 1 m. Lag behind 1 572 → 814.
- **An oracle is stricter than a real memory.** It closes the narrow passages through which NPC passes itself 05-wall-pocket, seed 18102029, NPC passed (15,00; 12,00) in (19,37; 11,39) through "the wall," interfering with x = 17,3. It also covers any edge of the surface. That's why he's with him:
  - start shifts in 35 174 rearrangements, in the backup version goes to 18 699;
  - initial projection rejected in 3 834 rearrangements;
  - every solution is redesigned (16 108 → 56 550): the selected node is further than 8 m, and NPC is again far from the route.

  Real memory closed all nodes less often in the 2 pocket of the rearrangement from 35, on 60 point — 5 067 from 7 879, the 4 900 series is a three-episode series where NPC is stuck in both revisions ().
- Differences in pure episodes in the oracle - from shifted starts and rejected projections. The branch carrot never parted with main before the first memory action: `differs_before_memory` = 0 in all sets.

Summary — [`roads-memory.json`](roads-memory.json); full-length NAS: `/mnt/shared/gothic-ai/nav-roads-memory/replay-recorded-sets.json`.

## Where the old horse racing helped 965c6345 and f4770074

The Brief considered both cases a legitimate loop slice. By the way, and by the behavior of NPC itself, this is not the case: the late section behind the wall is 0,4–0,9 m from the NPC.

| Route, decision | NPC, m | Leap point, m | Straight, m | I'll get you in the way, m | The wall from NPC | What did NPC do after the race run main |
|---|---|---|---:|---:|---|---|
| `965c6345…`, 204 | (31,88; 10,42) | (25,17; 10,63) | 6,71 | 16,39 | 0,44 uh, normal +x | I ran into x 31,2–31,4 at ≈3 s, went east, got to 202,4 s the |
| `f4770074…`, 1603 | (11,91; −8,92) | (4,87; −8,81) | 7,04 | 10,72 | 0,90 uh, normal +x | reached x 11,3, went east, went to 203,5 s the |

The path to the first (scorched) path is the path to the scorched path:

| Chance | Path/straight, m | Attitude |
|---|---|---:|
| slice-out: `703e252f` 204, `c5b31dcd` 34, `f38b6265` 35 | 6,35/6,35; 2,17/2,17; 4,19/4,19 | 1,0 |
| `9330472d` 94–172 (far-primary) | 10,29–10,99 / 9,37–10,00 | 1,1 |
| `f4770074` 1603, 6856 | 10,72/7,04; 9,57/7,90 | 1,2–1,5 |
| `965c6345` 204, 860, 1366 | 16,39/6,71; 18,61/7,74; 15,10/6,38 | 2,4 |
| `7fcd8e0e`, `6789b2f9` | 9,18–27,89 / 4,74–10,19 | 1,1–5,9 |
| 05-wall-pocket, v5: decision 28, 33, 545 | 47,41/6,02; 54,78/5,29; 30,85/6,83 | 4,5–10,4 |

The rule "straight passage is free" accepts only slices with a ratio 1,0. The horse races that helped main in 965c6345 and f4770074led to the site bypassing in 3,7–9,7 m. Bad horse racing 05-wall-pocket - to the section bypassed in 24–49 m. The requirement of "the brief both lost routes reach" with this rule is incompatible and removed (section "Decisions").

## 05-wall-pocket

Closed run on Ryzen, v5, run, same set, inputs and seed as in pace-v5. The teacher before the model - 48,767 s, as in pace-v5.

| seed | main (record pace-v5) | locality (#865) | branch, spare start - the nearest node | branch, back-up start - place of departure |
|---|---|---|---|---|
| 18102027 | arrival 38,867  | arrival 32,200  | arrival 26,167  | arrival 26,167; ×1,235 path to teacher |
| 18102028 | failure of 90  | failure of 90  | arrival 35,967  | arrival 35,967; ×1,435 |
| 18102029 | failure of 90  | arrival 82,400  | failure of 90  | arrival 36,767; ×1,596 |
| drive on | 1/3 | 2/3 | 2/3 | **3/3** |

- **seed 18102027.** On 3,0 with memory shifted the start of the restructuring;  main kickoff here behind the wall.
- **seed 18102028.** On 2,8 with start shifted and kept shifted 17 rearrangements in a row.
- **seed 18102029, 2,4–2,9 s.** NPC in (19,37; 11,39). Memory closed 5–8 near nodes behind the walls seen, start — WERFT (11,16; 11,47), westbound. Jump over the wall on 2,4 with no.
- **seed 18102029, 3,0 s - choice of a backup option.** Memory shuts down all 32 of the near nodes.
  - The nearest node was the start behind the eastern wall in (25,25; 13,32), carrot — (24,47; 19,23). NPC stood against the wall (22,3; 17,4) up to 90.
  - The route to the exit started again with WERFTand NPC I got there 36,767 s
- Recording by Record (`--recorded`): 4 start events, behind the wall 0. The main rule on the same trajectories would give 11 and 4. There's no catch-up, no jumps and no crawling. Recorded carrot (`live-decisions.jsonl`) matches `roads-guidance.txt` (0,0 cm).

## 60 point

Closed run on Ryzen: v5, run, validation v5, sample, seed 18102027, 240 s, lean, one base `032e902a…b14b`.
- runner main — `063bded3`, SHA `93e742d4…`;
- runner branch — `4970f6e0`, SHA `97a7512b…`;
- request `09eb5eb9851e`.

| | main | main, repeat | branch |
|---|---|---|---|
| drive on | 50/60 | 52/60 | 51/60 |
| median, all episodes, with | 27,267 | 23,517 | 25,217 |
| the median of the dead | 21,884 | 22,200 | 21,567 |

**Spread of runs.**  main repeat – same `063bded3`, runner reassembled (SHA `69d27bbe…`), application `299577816cfb`.
- The trajectories of the two main runs coincided in bitwise in 46 from 60 routes. 14 split up, with decisions 2–195.
- 4 the route changed the outcome: `2ceb61fe` failure → 30,3 s `7e352266` 135,8 s → failure `ca319fd7` Failure → 79,8 s, `d2915db8` Failure → 178,0 s.
- The line differs in outcome from the first run main in 5 from the second route to the second route 7. This is the same order as the 4 route between the two main.
- `d2915db8` the branch passes for the same 178,0 s as the second run main, and `7e352266` passes for the same 135,8 s as the first run. These differences are a scattering, not a rule.
- The main runs are followed by 4  `6789b2f9` and `f4770074` win, `965c6345` and `200ffb1a` lose.

Branch vs. first run of main: outcomes and times coincide on 40 routes. Differences:

| Route | main | branch | The first action of memory | First divergence of trajectories |
|---|---|---|---|---|
| `6789b2f9…` | failure | arrival 81,533  | 54,7 s | 55,3 s |
| `d2915db8…` | failure | arrival 178,000  | 0 s | 1,6 s |
| `f4770074…` | failure | arrival 235,167  | 3,3 s | 3,5 s |
| `965c6345…` | arrival 102,533  | failure | 185,1 s | **40,4 with** |
| `200ffb1a…` | arrival 51,933  | failure | 0 s | 0,4 s |
|  15 routes | arrival | arrival, other time | — | — |

- **200ffb1a.** In the first decision, the memory closed the passage to the nearest node. The route started at the node (96,6; 40,4)  8,2 m and NPC stood at the obstacle in the (90,1; 31,8)  10 from end to end. Main I started at the nearest node and got there. Accepted as the price rule (decision below).
  - Diagnostics. NPC in (89,46; 36,28), gate-knot — (96,49; 34,34), 7,31 m. And the path to it is almost straight: 7,76  7,29 (×1,06). Edge in between - in 1,19 m from NPC (normal −x), bypassing around it 0,47 m. The land between them is flat and smoothly rises from 2,74 to 3,03 m.
  - Channel set by repeating the episode with output of cells (F4 review): run F8 on 60 point, the same seed, `JIVAT_NAV_ROADS_CLOSED_TRACE=64`, `roads-closed.jsonl`.
    - The first decision coincided with the previous run: the same posture, the nearest node is closed, the start is the same node (96,60; 40,37). The carrot on the first solution is different: the F8 edit rejected the initial projection (4,23 m → 0). Trajectories diverge from decision 5.
    - Passage closed the near card cage with the channel **wall** (255; in the same cage and free earth, 255), center (90,96; 36,17),  **1,51 m** from NPC, at 1,375 m along a straight line. **Not under the body.**
    - It is not a class of false marks in the body that examines the nav-teacher-stall. It is a narrow obstacle that sees and intervenes: edge in 1,19 m, bypass 0,47 m.
- **Catch-up one:** `7fcd8e0e…`, 41,9 s, progress 2,38 → 14,39 m. The route reached 82,5 s (main — 81,3 s). Accepted as the price of the rule.
  - Diagnostics. NPC in (10,72; −8,23), pressed to the edge of the pier: I will intersect under it on 0,28 m east, at an altitude of −1,76 m. Profile in a straight line to the point of the plot:
    - 0–0,25 m - berth, −1,76 m;
    - 0,5–0,75 m = break without passable surface;
    - 1,0–2,5 m = elevated bandwidth of about 1,5 m at 0,49 m above (−1,27 m);
    -  2,75 m - again −1,76 m.
  - Memory saw these 6 meters free: no walls, no ledge in the 20 cm. Bypass in conjunction - 12,17 m instead of 6,13 (×1,99). After catching up, NPC went east, bypassing. It's the only advance over the edge in the closed runs.
- **Redesignation** (real memory, branch)records: 7 879 permutations (main rule on the same trajectories — 5 435). Start shifted to 2 637, back-up start - departure point - in 5 063. 4 936 these 5 063 - in three episodes, where NPC stuck in main, and in the branch (`a5ee330e`, `bce9d29b`, `ca319fd7`): the route is rebuilt by each of the 2400 solutions.
- **Start events** 1 037, round the edge 918;  main on the same trajectories, 251, and 197. The oracle has interfered here more strictly than memory (section "Offline-repeat"): the edge in between is walls, and ledges, and narrow passages.
- **Comparability of runs.**
  -  main and branch paths matched bitwise in 34 from 60 episodes. In 10, they split before the first memory action;  4 of these (`5f1d196b` with 0,3 s, `0fd3f112`, `77bac6e6`, `965c6345` with 40,4 s) has no memory action in its runner process before.
  - Main today against the running of local minimums #865 (same rule) coincided in 28 from 60.
  - So, the trajectories diverge without editing (the spread above). U 965c6345 trajectories diverged 40,4 s. and the memory is first used in 185,1 s this loss is not explained by the rule, although on both runs main trail 102,5 s

## Teacher on the 60 point

Same runner main (`063bded3`, SHA `f0222dc2…`) and branches (SHA `f2e70d32…`), memory teacher (`navdemos start-v3`) with its own pace, the same routes validation v5, CV, 240 s Application `337be40eb7eb`.

| | main | branch | difference in pair (branch - main), pair SE |
|---|---|---|---|
| drive on | 51/60 | 51/60 | 0, SE 0 — no route has changed the outcome |
| average time, with | 90,888 | 89,109 | −1,779, SE 3,010 |
| median | 59,234 | 55,684 | — |

- Trajectories coincided bitwise in 49 routes, in 8 only time differs.
- Branch records (`--recorded`): catching up with 0, jumps and crawls 0. Start of the restructuring shifted in 4 428 restructuring, spare start - the place of departure - in the 3 046.
- Starting events 761, by the edge 681;  main on the same trajectories, 141, and 95.
- Carrots do not diverge from the main rule before the first memory action in any episode.
- Teacher is not worse: the results are the same for everyone 60 routes, time paired −1,78 with with SE 3,01 s

## Start events behind the edge in-between

Classification of F3 revision: recorded branch runs to failure from projection (point v5 — runner `97a7512b…`, teacher - `f2e70d32…`), offline "Start over the edge" - oracle (bypass more than 1 m), in brackets the raw number of beam hits. The relationship is a path in conjunction with the starting node, divided into a straight line.  main Rule is run on the same paths.

| Run, rule | Events | Over the edge (ray) | ≤1,2 | 1,2–2,5 | >2,5 |
|---|---:|---:|---:|---:|---:|
| point v5, main | 251 | 197 (210) | 3 | 82 | 112 |
| point v5, branch: nearest not closed node | 65 | 19 | 0 | 8 | 11 |
| point v5, branch: start shifted by memory | 826 | 760 | 10 | 93 | 657 |
| point v5, branch | 142 | 135 | 9 | 9 | 117 |
| point v5, branch: nearest node by reserve rule | 4 | 4 | 0 | 4 | 0 |
| point v5, branch | 1 037 | 918 (964) | 19 | 114 | 785 |
| teacher, main | 141 | 95 (100) | 0 | 48 | 47 |
| teacher, branch: nearest not closed node | 74 | 24 | 0 | 20 | 4 |
| teacher, branch: the start shifted memory | 585 | 556 | 6 | 70 | 480 |
| teacher, branch: place of care | 98 | 97 | 0 | 1 | 96 |
| teacher, branch: nearest node by reserve rule | 4 | 4 | 0 | 4 | 0 |
| teacher, branch of everything | 761 | 681 (696) | 6 | 95 | 580 |

There's no starting without a path to join. In my pocket (`live`) by the branch 4 no one is in the middle of the day (the rule is not main — 11 and 4). In a live set 52 and 14 (ooh main — 51 and 14).

**Starts with a circumvention of more 2,5 in the branch is more than in main:** 785  112 on point, 580 vs. 47 on the teacher.
- **Three stuck episodes.** 735  785 and 573 are from 580  on `a5ee330e` (340 / 228), `ca319fd7` (206 / 219) and `bce9d29b` (189 / 126). There, NPC is stuck in both main and the branch, the route is rebuilt by each of the 2400 solutions. Memory moves around nodes, each node change is a new event.  main in the same 88 and 44 episodes.
- **Outside them:**  50 on point vs. 24  main. Of these, 45 — `9330472d` (41 memory shift, 4 care place), the route reached both main and the branch. Teacher 7 vs 3.
- **Care spots with more roundabouts 2,5** (117  96) – by building behind the danger seen: a backup start is taken when memory has closed all 32 of the nearest nodes.
- **That they would be closed.**  `roads-closed.jsonl` runway F8 (first 64 verdict per episode) shows memory verdict of selected start.
  -  214 recorded start selections 154 made on `Unknown`, 60 on `Free`; median distance to the node – 13,2 m, that is, beyond the edge of the near card.
  - Of the 11 recorded starts with a circumvention of more than 2,5, all are made by `Unknown`, 9 of them is beyond the edge of the near card.
  - They only saw the signs of the righteousness.  `Free` requirement for start rejected (F1 decision): at the beginning of the episode and for nodes behind the near card, it would take the start to distant nodes or in a backup option.
- **With the abandonment of initial projection** (F8, run the same route set) of 454 start events, beyond the edge of 366 (388),  2,5 — 244 (main rule on the same trajectories — 74). 221 from 244 - in two episodes stuck in this run (`bce9d29b`, `a5ee330e`); outside 23 against 33 at main. Places of departure - 2 events instead 142.

## Live kit

`liveset`: the same 11 places, inputs, seed and pace places as in the live pace-v5 set, play wicket (SHA `99a352a5…`), bid `51fbbd28cd44`. Fresh teacher for every place, then v5 for everyone seed. HD never raced again. Comparison with pace-v5 (`/mnt/shared/gothic-ai/nav-pace-v5/live/`) records, and their game is older and does not contain other edits to main after the game pace-v5.

| Place | v5 pace-v5: drive on; medium; teacher-way | v5 branch | Teacher pace-v5 → branch, with |
|---|---|---|---|
| 01-maleth-fence | 3/3; 7,844; 1,091 | 3/3; 7,844; 1,091 | 26,733 → 26,733 |
| 02-routine-return-forest-tree | 1/1; 27,400; 1,027 | 1/1; 24,167; 0,935 | 18,533 → 19,833 |
| 02-routine-return-farm-edge | 1/1; 95,733; 0,982 | 1/1; 103,200; 1,091 | 86,167 → 81,100 |
| 02-routine-return-forest-pine | 1/1; 67,667; 1,849 | 1/1; 67,667; 1,864 | 20,267 → 20,033 |
| 03-follow-hero | 0/3; 180; 1,226 | 0/3; 180; 4,567 | failure |
| 05-wall-pocket | 1/3; 72,956; 2,262 | **3/3; 32,967; 1,422** | 48,767 → 48,767 |
| 06-harbour-water | 3/3; 24,289; 1,652 | 3/3; 24,289; 1,652 | 35,267 → 35,267 |
| 07-cliff-trail | 3/3; 2,634; 0,786 | 3/3; 2,734; 0,784 | 10,500 → 10,500 |
| 08-market-crowd | 3/3; 32,500; 1,071 | 3/3; 32,500; 1,071 | 84,167 → 84,167 |
| 09-door-stairs-door | 3/3; 1,855; 1,030 | 3/3; 1,855; 1,030 | 5,233 → 5,233 |
| 10-local-stranger | 3/3; 18,556; 1,185 | 3/3; 18,556; 1,185 | 42,700 → 42,700 |
| **everything v5** | **22/27** | **24/27** | teacher 10/11 → 10/11 |

- **No change.** Five places coincided to a thousandth of a second: 01, 06, 08, 09, 10.
- **Slower:** 02-farm-edge —  7,5 s (95,7 → 103,2 s; teacher-way 0,98 → 1,09). There 28 catch-ups on the first decisions, none over the edge in between, the teacher has the same place faster on 5,1 with the first decision. More 07-cliff-trail - on 0,3 single-handed seed.
- **Hurry up:** 02-forest-tree —  3,2 s
- **03-follow-hero** no-road. The long way there is from the carrots follow on the trail (#878)which, in pace-v5 no.
- **Record management**, 34  point (v5 and teacher):
  - catch-up 28 (02-routine-return-farm-edge, v5 and the)teacher, over the edge 0;
  - start shifted in 59 rearrangements, place of departure - 2 times (05-wall-pocket, seed 18102029);
  - kick-off 52, over the edge 14 (rule main and on the same trajectory 51 and 14);
  - jumps and crawls 0, recorded carrot matches `roads-guidance.txt` (0,0 cm);
  - no losses from the backlog: all the places with roads have reached.

## Refusal of initial projection (review F8)

**Rule.** After the reconstruction, the initial projection on the new route (`windowProgress` on `[0, startOffset + 6,5 м]`) could lie on the site behind the wall, although the start was chosen correctly. If the passage from NPC to the `Closed` projection point, progress remains at the start node. Contract: in the pocket scenario, the passage to the point of progress and to the carrot after restructuring is not `Closed`.

**Measurement.** Branch edited against the branch of the previous move (`603c33b7`, the same engine code as measured before), on one test bench.
- point and the teacher in one application: "before" is collected from `603c33b7`, "after" - from a branch with editing.  `2a6ef18b80dd` applications and `e73b4278b933`.
- 05-wall-pocket and live set against the records of the past move.  `c553560b64c1` applications and `8bf2ad56ee26`.
- Refusals are calculated on the restructuring of the `roads-guidance.txt`. The flag in these runs was not reset until the next rearrangement, and the `roads_projections_rejected` counter in their `episode.json` is overstated. Flag corrected (`53638ec0`) and does not change behavior.

| Run | Branch of last move | The branch with a refusal | Refusal (reconstruction; episode) | Changed the outcome |
|---|---|---|---|---|
| 60 point, v5 | 52/60; median 25,483 s | 53/60; 23,517 s; pair-time −9,03 s, SE 8,05 | 3 262 (from 5 097; 11) | see below |
| teacher, 60 point | 51/60; 55,684 s | 51/60; 55,684 s; +0,04 s, SE 0,06 | 2 636 (from 8 087; 8) | no |
| 05-wall-pocket ×3, v5 | 3/3 | 3/3, trajectories are bitwise | 0 | no |
| kit | v5 24/27, teacher 10/11 | v5 24/27, teacher 10/11 | 4 (07-cliff-trail seed 18102029 — 1, teacher 02-forest-pine — 3) | no |

**60 point, changeover.** The first divergence of trajectories is compared to the first failure in the same route:
- `200ffb1a…`: failure to arrive 30,0 s Refusal to 0, divergence from 5 – from editing. This is the route where the start left the closed nearest node (section "60 point").
- `ca319fd7…`: failure to arrive 24,0 s  0 rejection, divergence from 1 – from editing.
- `f4770074…`:  235,2 arrival with failure.  33 rejection, divergence from 34 – from editing.
- `7fcd8e0e…` (82,5) `bce9d29b…` (123,9 s → failure): trajectories diverged earlier first Failure (14 and 7 vs. 198 and 23) – Scatter.
- `2ceb61fe…`  `d2915db8…` (failure → arrival): no failures - scatter.

From editing: +2 −1.  13 trajectories diverged without a single failure. The run " before, the same code that gave 51/60 the last move, now gave it a run 52/60.

**Live kit.** 33  38 trajectories coincided with the previous move by bit.
- With no response 07-cliff-trail seed 18102029 (2,267 → 2,133 s) teacher 02-forest-pine (20,033 → 19,733 s).
- No refusal 01-maleth-fence seed 18102029 (9,8 → 9,867 s) 07-cliff-trail seed 18102027 (2,767 → 2,867 s) and 03-follow-hero seed 18102029 (roads not used; flop). The live game is not completely repeated either.

The teacher's trajectories matched in 52 from 60 routes; 2 they broke up without a refusal. More than half of the rejections (2 514 from 2 636) - in three stuck episodes (`a5ee330e`, `bce9d29b`, `ca319fd7`), where the route is rebuilt by each solution.

## Decisions

Adopted on the basis of the first move (2026-11-05).

1. **965c6345 and f4770074.** The rule "direct passage is free from memory" remains, there is no threshold for the length of the circumvention. The requirement "both lost routes reach" is removed: the late section is there behind the real wall, and this is the jump for the wall, which the rule prohibits.  main NPC reached because the network bypassed the wall after the jump. The threshold of "circumvent ×2,5 / +10 m" is selected along two routes and three seed pockets. In addition, a memory that considers unknown cells to be free would give a shorter traversal in the pocket than it would interfere with. To the threshold to return only if live set shows losses from backlog. The live set of such losses did not (show "section Live set").
2. **200ffb1a and 7fcd8e0e** — price. There is no special case for the first route of the episode.

Same move revisited:

3. **F1 — flatly.** The start is the nearest node, the passage to which is not `Closed`; no `Free` requirement required. Unseen Earth is not evidence of a wall, and at the beginning of the episode, the memory is almost empty, and the start would go to distant nodes or in a backup version. Asymmetry with catch-up (it requires `Free`) is recorded in `knownroads.h`.
4. **F8 — accepted:** the initial projection behind the wall is rejected.

## Checks

- `cmake --build Jivat/build --target check-navigation-roads check-followtrail`  Mac: both contracts are completed.
- `cmake --build Jivat/build --target Gothic2Notr gothic-body-runner` on Mac: assembled.
- `python3 scripts/check.py plan`: Python-tests not selected.
- Ryzen, via gq under `nav_job.py` ([`nav-roads-carrot-remote.sh`](../../../scripts/nav-roads-carrot-remote.sh) with `NAV_ROADS_TASK=nav-roads-memory`):
  - 05-wall-pocket, reserve start - nearest node: `8a0f473f985b` application, game `49ecf85c…`;
  - 05-wall-pocket, reserve start - place of departure: `011dc50cc95c` application, game `d726d33b…`;
  - 60 point: request `09eb5eb9851e`; repeat main: `299577816cfb`;
  - teacher 60 point: `337be40eb7eb`;
  - kit: `51fbbd28cd44`;
  - after the review (rejection against the branch of the previous move) point `2a6ef18b80dd`, teacher `e73b4278b933`, 05-wall-pocket `c553560b64c1`live set `8bf2ad56ee26`.
- `bash -n scripts/nav-roads-carrot-remote.sh`: syntax is correct. Launcher takes an immutable `/mnt/shared/gothic-ai/base/<отпечаток>` base without a link in the task folder. Each stage holds `flock` from assembly to cleaning, the total venv is filled under a separate lock. If you continue the episode with unreadable `episode.json` or without the result is recreated (review F5–F7).

   seed 18102027 and 18102028 trajectories of two pocket assemblies coincided in a bit: the spare version did not work there.
- Offline replay went to Mac on copies of `episode.json`, `trajectory.txt`, `roads-events.jsonl`, `live-decisions.jsonl` and `roads-guidance.txt` with NAS.

## Location

`/mnt/shared/gothic-ai/nav-roads-memory/`:
- `point-{before,after}-<SHA runner>/`, `repeat-before-<SHA>/`, `teacher-{before,after}-<SHA>/`, `live-<SHA игры>/`, `liveset-<SHA игры>/`. After the review: "before" - a branch of the previous move (point `ef96b9f6…`, teacher `2d8454a9…`), "after": with no projection (point `63c3d267…` with `roads-closed.jsonl`,  `7e5ecb48…`)teacher, `live-065717d2811e/` pocket, live set `liveset-249328f74f15/`;
- `replay-recorded-sets.json` — 7 set-up #865;
- `replay-point-memory.json`, `replay-live-memory.json`, `replay-teacher-memory.json`, `replay-liveset-memory.json` — branch-recording;
- `replay-branch.json` — start event of the last turn by type and bypass, `replay-f8-point.json` — point with refusal of projection;
- filing-book — `logs/`.

## Limitations

- In the run-ups after the revue, the projection-rejection flag was not reset until the next rearrangement, so the `roads_projections_rejected` in their `episode.json` is overstated. The failures in the report are calculated by the lines of the rearrangements in `roads-guidance.txt`. Flag corrected (`53638ec0`).

- Carrots do not catch up with the area behind the wall, even if the bypass is short (`965c6345`: bypassing 9,7 m, `f4770074`: 3,7 m).
- Memory is not stored in records, so old sets are run only with an oracle instead of memory. The oracle intersects both the narrow passages through which NPC passes and any ledges. For the number "behind the wall" is the upper estimate.
- The runs of the test bench differ without editing: two runs of one main commit coincided beatically in 46 from 60 routes, 4 changed the outcome. The difference between the branch and main on 60 point in the 1–2 route is not distinguished from the rule.
- Reconstruction with a start beyond 8 m repeats each decision until NPC approaches the route. It's been like this before with stuck people NPC; A backup start - a place of departure - does it more often.
