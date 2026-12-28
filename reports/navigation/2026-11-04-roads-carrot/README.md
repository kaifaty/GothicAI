# Carrots of familiar roads: a projection window

2026-11-04. Progress on a familiar route – the nearest local minimum distance from NPC to the route in a window ±6,5 m around the current progress. The minimum at the front edge of the window is not considered.

 356 934 Repeats Recorded Decisions with Two Audits:
- the leap in progress was larger than the window was 28, and 0;
- the first projections were 57, and 0;
- the climbing (progress beyond 1 with going beyond the NPC path plus window) was 204, which became the first step in the process 0;
- where there were no jumps and long-range projections, the carrots coincided in all decisions except one.

On closed runs Ryzen reached: 60 point — main 50/60, first 51/60 window, local 50/60 lows (median 25,483 with all three of them); 05-wall-pocket — 1/3, 2/3, 2/3. Local lows have won the main 2 route point and lost 2:both NPC turned to left behind carrot for 0,6–1,2 c, but did not reach (it "section Where local lows lost main"). The redesign of the route when leaving it did not change. Therefore, in 05-wall-pocket, seed 18102029event 2,4 c remains (section "05-wall-pocket").

## Change

[`KnownRoads::updateGuidance`](../../../Jivat/common/game/knownroads.cpp), commission `705d1601`:

- **Progress.** The distance from NPC to the route is considered at the `[progress − 6,5 м, progress + 6,5 м]` segment at the end of the segments and the base of the perpendiculars; between these points it is monotonous. Progress is the closest of local minimums, not less than the current one. The minimum at the front edge of the window, where the distance is still decreasing, is the beginning of the section outside the window. It doesn't count, so progress doesn't crawl through the window, even while NPC is standing. The nearest point of the whole broken.
- **After restructuring** the same is true for the first `startOffset + 6,5 м` route. `startOffset` — distance from NPC to the first node (`Path::startOffsetCm`).
- **Care beyond 8 m** it's still a bit of a slack. On the same trajectory, adjustments occur in the same decisions until the moment of transition beyond the familiar changes (`beyond_known`).
- Network entry fields, teacher and `navdemos.cpp` did not change.  follow branch in `guidanceFor` is not affected by the edit: there are no roads used.

**Window size.** `guidanceWindowCm = 650` = lookahead 600 cm + the largest recorded NPC step per solution (100 ms) XZ. Steps between `trajectory.txt` solutions of the same sets as in the repeat table:

| Set | Steps | Mediana, see | 99-and percentile, see | 99,9-and percentile, see | Maximum, cm |
|---|---:|---:|---:|---:|---:|
| point run (v5, HD) | 90325 | 13,81 | 42,66 | 43,34 | 47,98 |
| point walk (v5, HD) | 249705 | 5,07 | 21,43 | 31,55 | 50,35 |
| living places (v5, HD, teacher) | 16606 | 11,82 | 42,56 | 43,34 | 44,70 |

The back stock is equal to the window. It cannot reduce progress, but it does not allow it to grow until the nearest point is behind it. In the intermediate version (the nearest point of the window, the primary window `[0, 6,5 м]`) froze on episodes where the old rule did not jump. With 0/1/2/4 m, the new progress diverged from the old 7/5/5/2 episodes (2150/2109/2109/1812 decisions): NPC stood behind, and the nearest window point was in front. At 6,5 m, one solution diverged, at 10 m, none.

## Choosing a rule against creeping

The first version took the nearest point of the window (committee `9c7de25c`). It did not give leaps for one decision, but progress crawled the window outside the window to the same place where the old rule jumped. It was like that 124 decisions 12 episodes, on 5 route. Example: v5 run `point-965c6345515b4b53`, 667–669: NPC solutions (30,09; 13,56) m progresses 7,80 → 14,30 → 20,60 m. In all 124 solutions, NPC was within 4,36–10,40 m of the previous projection site. Raising the distance between the former and the new projection ("ridge") - 0,40–3,52 m. Since the last restructuring, NPC has passed 13,2–115,0 m.

The options were compared on the same 7 record sets (table below). Sources of options — `/mnt/shared/gothic-ai/nav-roads-carrot/variants/<имя>/knownroads.{h,cpp}`; `nav_roads_carrot.py --revision имя=каталог` re-do it with them.

- **"Ridge" T:** transition to a later minimum in the window only if the distance between the current projection and the candidate rises no more than by a factor of T.
- **"The path travelled":** progress increase since the last redesign ≤ completed NPC path over XZ + 6 m.
- **"Reserve R":** increase in any period of time ≤ track travelled + R; the stock is replenished by the path passed.
- **"Window edge":** nearest point of the window, except the point pressed to the front edge.
- **"Local minimums":** final rule.

"Lagging –" solutions where NPC is within 3 m of a section of the route that is further progress than 6,5 m. It's the price of rules that don't catch up with slices. Pure episodes – 267 episodes / 285 401 solution where the old rule gave neither leap nor far primary projection.

| Rule | Skipper | Far-off primary | Crawl | Lag behind | Carrots like main in pure episodes |
|---|---:|---:|---:|---:|---:|
| main (broken) | 28 | 57 | 204 | 0 | 285 401 |
| nearpoint (`9c7de25c`) | 0 | 0 | 124 | 149 | 285 400 |
| "ridge" 0,25 m | 0 | 0 | 402 | 18 095 | 261 320 |
| "ridge" 0,5 m | 0 | 0 | 200 | 5 785 | 276 686 |
| "ridge" 1 m | 0 | 0 | 136 | 948 | 282 767 |
| "ridge" 1,5 m | 0 | 0 | 123 | 677 | 283 195 |
| "ridge" 2 m | 0 | 0 | 123 | 285 | 283 254 |
| "ridge" 3 m | 0 | 0 | 120 | 149 | 283 254 |
| "journey" | 0 | 0 | 124 | 1 140 | 277 608 |
| "stock" 6 m | 0 | 0 | 0 | 4 769 | 260 558 |
| "stock" 6,5 m | 0 | 0 | 0 | 3 410 | 262 869 |
| "edge" | 0 | 0 | 36 | 748 | 285 400 |
| **"locality"** | **0** | **0** | **0** | **1 572** | **285 400** |

- **"Ridge"** does not remove the crawl under any T and changes the carrot in pure episodes. A cut of the angle with NPC a few meters from the road gives rise of the same order at 90° and d indentation, the rise of 0,41·d,  8 m - 3,3 m.
- **"The path travelled"** does not stop the crawl: to solutions with the creep NPC managed to pass 13,2–115,0 m from the last restructuring.
- **"Reserve"** removes crawling, but diverges from main in 8–9% pure episode solutions. On broken vapour points, the route is longer than the NPC path, which cuts corners, and progress lags behind.
- **"Window edge"** left 36 solutions on one route `point-703e252f4418000a`. Progress has reached there through the top in 4 cm to the edge of the window, and it is not a local minimum.
- **"Local minimums"** give 0 crawls when the previous carrot in pure episodes.  1572 lags behind 356 934 solutions: progress holds as long as NPC is within 3 m of the site outside the window. Example: `point-703e252f4418000a`: the route starts with a hook at 10,6 m (southwest and back north), and NPC cuts it off and runs in 2–3 m from the next section. The old rule there jumped (205, 10,59 m), the window caught up behind 2–3 decision, the new rule keeps progress at the start of the hook.

## Repeat recorded trajectories

[`nav_roads_carrot.py`](../../../scripts/nav_roads_carrot.py) builds [`nav_roads_carrot.cpp`](../../../scripts/nav_roads_carrot.cpp) with `knownroads.{h,cpp}` two revisions: `origin/main` `d61ca9cb` and Branches. Both versions pass the same recorded decision positions.

- The number of decisions is taken from `episode.json`. The last line of `trajectory.txt` is the final pose from `navdemos finish()`, it is not considered a solution.
-  NPC knowledge is built anew from `roads-events.jsonl` (routine nodes, spawn, stranger), graph - `roads-graph.json` test bench. The number of familiar nodes and ribs is checked against the recorded in all episodes.
- Recorded `carrot_cm` live places read with length check. The old revision reproduces it with an error of no more than 0,0011 cm.

Definitions:
- **Leap** — a solution without restructuring, where progress has increased by more than 650 cm.
- **The distant primary projection** — reconstruction, after which progress is greater `startOffset + 650 см`.
- **Crawl** — solution where progress beyond 1 s (without perestroika) increased more than the NPC path traveled over XZ plus 650 cm.
- **Lag behind** — defined in the section above.

Command (summary - [`replay.json`](replay.json), full output — `/mnt/shared/gothic-ai/nav-roads-carrot/replay-final.json`):

```
python3 scripts/nav_roads_carrot.py --graph roads-graph.json --jump-cm 650 \
  --revision before=origin/main --revision after=WORKTREE \
  --set point-v5-run=/mnt/shared/gothic-ai/nav-pace-v5/results/v5-run/validation/point ... \
  --output replay-final.json
```

Validation v5, point, seed 18102027 — comparison pace-v5 (`/mnt/shared/gothic-ai/nav-pace-v5/results/*/validation/point`). Live seats with roads - all point seats of the pace-v5 (`/mnt/shared/gothic-ai/nav-pace-v5/live/{pace-v5,HD,teacher}`, follow skipped).

| Set | Episodes | Decisions | The surge before the | The Leap-Leap-Epidemics | Biggest jump, m | The first ones are far from the first before | Crawling before the after | Pre-/after re-engineering | Post-decline |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| point v5 run | 60 | 40219 | 11 → 0 | 5 → 0 | 74,15 | 11 → 0 | 98 → 0 | 3872 / 3872 | 79 |
| point v5 walk | 60 | 112058 | 3 → 0 | 3 → 0 | 10,62 | 0 → 0 | 30 → 0 | 3269 / 3269 | 883 |
| point HD run | 60 | 50226 | 6 → 0 | 6 → 0 | 113,78 | 11 → 0 | 36 → 0 | 2277 / 2277 | 168 |
| point HD walk | 60 | 137767 | 6 → 0 | 5 → 0 | 74,77 | 2 → 0 | 32 → 0 | 4761 / 4762 | 406 |
| live v5 | 24 | 6735 | 2 → 0 | 2 → 0 | 36,46 | 17 → 0 | 8 → 0 | 795 / 795 | 36 |
| live HD | 24 | 6142 | 0 → 0 | 0 → 0 | — | 3 → 0 | 0 → 0 | 860 / 860 | 0 |
| live-teacher | 10 | 3787 | 0 → 0 | 0 → 0 | — | 13 → 0 | 0 → 0 | 273 / 273 | 0 |
| **everything** | 298 | 356934 | **28 → 0** | 21 → 0 | 113,78 | **57 → 0** | **204 → 0** | 16107 / 16108 | 1572 |

Share of leaps per solution 28 / 356934 = 7,84·10⁻⁵ before 0 after. For point by kits: v5 run 2,74·10⁻⁴, v5 walk 2,68·10⁻⁵, HD run 1,19·10⁻⁴, HD walk 4,36·10⁻⁵.

Excessive restructuring in HD walk (4761 → 4762) `point-f4770074315f062e`. There, the old rule jumped to 74,77 m in the 6856 solution and in the 6908 solution passed over to the familiar (`beyond_known`); there is no re-enactment after this. The new rule did not jump, and in the 7113 NPC decision moved away from the broken one further than 8 m - the route was rebuilt.

**Same carrot without jumping.**  267 Pure Episodes 285 401 Solution. Carrot matched to 1 cm in 285 400 of these.  HD run `point-c5b31dcdb8fa30fa`, 37: NPC solution cuts the inner corner. The old projection stood on 797,8 cm (in the solution 38 — 896,4 cm), the new - 865,7 cm. All episodes featured 336 486 / 356 934 solutions.

## 05-wall-pocket

Repeat pace-v5 (game of that round), coordinates XZ in meters. Start (15,00; 12,00), goal (39,25; 14,52). The first route is from the node (11,16; 11,47) westward (5,10; 11,83), northward (5,01; 20,97), eastbound (36,81; 26,10) southbound.

| Model, seed | Outcome pace-v5 | What's happening to the carrots | After editing |
|---|---|---|---|
| v5, 18102027 | arrival, 38,867 s | 3,0 s: 8,24 m departure, restructuring from the node (17,21; 4,74). 3,3 s: leap of progress on 36,46 m, carrot (11,60; 3,24) → (25,12; 15,37) | carrots diverge from 33 (3,3 s solution) |
| v5, 18102028 | failure, 90 s | 2,8 s: 8,04 m departure, restructuring from the node (17,21; 4,74)  `startOffset` 6,28 m; primary projection of 37,58 m, carrot (25,05; 16,49) | differs from the 28 (2,8 s solution) |
| v5, 18102029 | failure, 90 with | 2,4 c: NPC in (19,37; 11,39),  8,23 m from all broken. Reconstruction from the nearest node (25,25; 13,32)  6,22 m eastward, progress 0, carrot (24,47; 19,23). 54,5 c: jump by 26,35 m | coincides with the 545 (54,5 c), the 2,4 event with the same |
| HD, 18102027 | arrival, 26,900 s | rearranged | match |
| HD, 18102028 | failure, 90 s | 4,5 s: as v5 18102029, rearrangement from the node (25,25; 13,32), carrot (24,47; 19,23) | match |
| HD, 18102029 | arrival, 23,967 s | rearranged | match |

 seed 18102029 on 2,4 with carrots going behind the wall not because of projection. NPC moved away from the broken beyond 8 m. `KnownRoads::path` started a new route from the nearest direct familiar node (25,25; 13,32), and the carrot got up in 6 m along this route. The window doesn't change the way. They're also behaving HD 18102028 on 4,5 c altering v5 18102029 to 36,9 c and 67,4 c.

## Closed runs on Ryzen

All runs are v5 (`/mnt/shared/gothic-ai/nav-pace-v5/run/policy.navbc`, SHA-256 `b70d3185…51dc`),  run temp, `032e902a…b14b` base, via gq under `nav_job.py`.
- **60 point:** `bash scripts/nav-roads-carrot-remote.sh point`. Validation v5, family point, sample, action seed 18102027, 240 limit with, lean.
- **05-wall-pocket:** `bash scripts/nav-roads-carrot-remote.sh live`. Same frozen set, inputs, seed and pace of place as in pace-v5; before the model - a fresh teacher (48,767 s, path 60,06 m, as in the pace-v5).

| | main | window `9c7de25c` | locality `705d1601` |
|---|---|---|---|
| 60 point: drive on | 50/60 | 51/60 | 50/60 |
| 60 point: median of time, all episodes, with | 25,483 | 25,483 | 25,483 |
| 60 point: median of the time reached, with | 22,850 | 22,867 | 22,850 |
| 05-wall-pocket: drive on; median | 1/3; 90,000 | 2/3; 82,400 | 2/3; 82,400 |
| seed 18102027 | arrival 38,867; path ×1,739; contact 11 | arrival 32,200; ×1,391; 13 | arrival 32,200; ×1,391; 13 |
| seed 18102028 | failure of 90; ×1,022; 20 | failure of 90; ×3,470; 59 | failure of 90; ×3,623; 50 |
| seed 18102029 | failure of 90; ×4,023; 46 | arrival 82,400; ×3,839; 36 | arrival 82,400; ×3,839; 36 |

Where did the columns come from:
- **main, point:** runner `origin/main` `d61ca9cb`, request `31e4e38549a8`, SHA `e604e2a3…57b1`. Repeat to `b4a3e3aa` ( `9744a68782a6`, SHA `543425f0…`) gave the same 60 outcomes and times.
- **main, pocket-pocket:**  pace-v5 (game of that round, `1b29241c…55cf`); there is no fresh main run in your pocket.
- **First window:**  `31e4e38549a8` (runner `1b553ee3…54c1`) and `02fb808a4ecc` (game `1968b29c0d5d`).
- **Local minimums:**  `9744a68782a6` (runner `0e8cb90a…7d39`) and `958d3668d7fe` (game `00d54f2b3f40`).

Results: `/mnt/shared/gothic-ai/nav-roads-carrot/point-{before,after}-<SHA>/` and `live-<SHA>/`.  0 drops in all pocket records. The new revision replays the `carrot_cm` recorded four new pocket entries up to 0,00038 cm.

Repeat the trajectories of run local minimums (`replay-minima-runs.json`, sets `run-minima` and `live-minima` in [`replay.json`](replay.json)):
- new rule: leaps, long-range primary projections and crawls 0;  15 solutions lag in point and 23 in your pocket;
- the old rule on the same trajectories would give 5 jumps, 5 far primary projections, and 43 climbing solutions in the point; 3, 1 and 18 in your pocket.

Repeated recordings predicted where the runs would disperse, and this was confirmed:
- seed 18102027 the 18102029 pockets matched the first window;
- seed 18102028 diverging from the first window with 67,5 s (675 solution) - there the window crawled;
-  point with the first window differs exactly 4 route from predicted repeat.

 main differs from 6 routes point, the rest of the 54 coincided exactly:

| Route | main | window | locality |
|---|---|---|---|
| `point-6789b2f9ac08baad` | failure, 240 s | arrival, 106,300 s | arrival, 114,067 s |
| `point-7fcd8e0ed6ecba03` | failure, 240 s | arrival, 94,567 s | arrival, 57,800 s |
| `point-703e252f4418000a` | arrival, 30,300 s | arrival, 30,400 s | arrival, 35,867 s |
| `point-9330472d07b2f47a` | arrival, 57,833 s | arrival, 70,867 s | arrival, 70,867 s |
| `point-965c6345515b4b53` | arrival, 202,367 s | arrival, 92,000 s | failure, 240 s |
| `point-f4770074315f062e` | arrival, 203,467 s | failure, 240 s | failure, 240 s |

### Where local lows have lost main

Before the carrot divergence, the runs coincide in bitwise. "Behind" is the angle between the view of NPC (`yaw` from `trajectory.txt`) and the direction of the carrot on XZ is greater than 90°. "Turned" is the first decision after the divergence, where this angle is less than the one in the carrot 45°.

- **`point-965c6345515b4b53`** — failure instead of arriving for 202,367 s
  - Disparity between 20,4 and: NPC in (31,88; 10,42), goal-point 25,8 m. Main jumped along the route at 17,92 m, the carrot went to (25,04; 16,62). The local lows left it at the beginning of the route, in (30,44; 2,87),  7,7 m behind NPC (angular 142°).
  - NPC I turned to her through 1,2. Progress went 8,7 m, carrots stood up at (25,1; 7,4).
  - After that, NPC 218 c held in the rectangle x 25,3–35,9 m z 3,9–15,6 m m m m. He didn't get closer to the carrot than 2,8 m. There was a 5 re-engineering, at the end up to the 19,2 m target.
  - Carrot was behind 47,8 with 219,6 with after divergence, 54,9 with over the entire episode.  main — 86,2 with 182,0 with after the same decision and 93,3 with per episode.
- **`point-f4770074315f062e`** — failure instead of arriving for 203,467 s; the first window also failed.
  - Disparity between 160,3 and: NPC in (11,91; −8,92), goal-point 26,1 m. Main jumped to 74,15 m, carrot went to (4,85; −14,67), and through 43,2, NPC, it went. Local lows left it on the 12,2 m route, in the (25,25; 3,06),  17,9 m NPC.
  - NPC I turned to her through 0,6 and went to her. Not closer than 6,4 m.
  - Until the end of the episode, NPC went to x 10,7–24,0 m z −9,4…−3,1 m.  0 Reconstructions, Progress Not Growing. End to target 36,8 m.
  - Carrot was behind 26,8 with 79,7 with after divergence, 120,6 with per episode.  main — 14,1 with 43,2 with after divergence and 107,9 with per episode.
- **Slower, but we're here:**
  - `point-703e252f4418000a` (+5,567 s). Divergence on 20,4 s: main jumped to 10,59 m. Carrots of local lows in 7,8 m, angle less than 45° already at the time of divergence; behind 0,3.
  - `point-9330472d07b2f47a` (+13,034 c. like the first window). Divergence on 9,4 s - in main long-range primary projection during rearrangement, carrot of local minimums in 14,2 m. Behind you 9,6 sil 61,5 c main 3,6 sil 48,5 s.

## Checks

- `gothic-navigation-roads-contract` (`cmake --build Jivat/build --target check-navigation-roads` on Mac): passed. Chance `guidanceHairpin`:
  - U-image road: 20 m east, 10 m north, 40 m west. point (3; 7) m long distance in 3 m, the first in 7 m. Progress remains 3 m, without jumping by 47 m - both during the primary projection and during movement.
  - The passage through the turn gives the same projection as the entire broken one, at eight points.
  - NPC standing on the turn in 17 m ahead: 5 decisions in a row progress remains 3 m.
  - Narrow stud with a width of 6 m, a turn enters the window. NPC stands between the knees in 5 m from the first and 1 m from the far. 10 progress remains 7 m, carrot on the turn (10; 3) m.
- Old `knownroads.cpp` with `main` falls on a stud "initial projection stays on the first leg, not on the closer far leg". The window rule (`9c7de25c`) falls on "a stretch 17 m ahead stays outside the window", a without this verification, on "standing actor keeps progress on the first leg".
- Previous `forwardGuidance` cases have been 7 and 23 m in a single update. Now they are stepping up to 6,5 m, the expected numbers are the same.
- `scripts/build-engine.sh` on Mac: passed.
- `python3 scripts/check.py plan`: Python-tests not selected.

## Limitations

- Perestroika when going beyond 8 m begins the route from the nearest direct familiar node. V 05-wall-pocket this knot behind the wall v5 18102029 on 2,4 s HD 18102028 on 4,5 s The edit doesn't change it.
- Progress does not catch up with the cut that takes NPC from the route further than the window: the carrot remains in the area covered until NPC returns to it or moves away from the whole broken beyond 8 m. On repeat it is 1572 solution to the backlog from 356 934 (main — 0, window — 149).
- In the closed run, `point-965c6345515b4b53` is lost and `point-f4770074315f062e`. Main he jumped ahead at 17,92 and 74,15 m and reached the. With the new rule, NPC turned to the carrot left, but did not reach it closer to 2,8 and 6,4 m.
- The 6,5 m window is tied to the 100 ms solution step and recorded speed NPC. At another step or faster body, it must be counted.

Your folder on Ryzen `~/gothic-ai/nav-roads-carrot/` has been deleted (`bash scripts/nav-roads-carrot-remote.sh clean`). Results remain NAS, `/mnt/shared/gothic-ai/nav-roads-carrot/`:
- `point-{before,after}-<SHA runner>/`, `live-<SHA игры>/`;
- `replay-final.json`, `replay-minima-runs.json`, `variants/`;
- filing-book `logs/`.
