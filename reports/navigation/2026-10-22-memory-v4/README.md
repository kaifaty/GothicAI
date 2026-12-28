#  v4 navigation memory: hike and familiar terrain

2026-10-22. **Memory contracts are completed, there is no increase in profitability on the unchanged v3 teacher.** For familiar roads, the local reached 26/30 → 25/30 → 24/30 cases, the stranger – in the 22/30 → 20/30 → 20/30. The familiar map covers the first set well enough, but stores many dangerous flags on passable corridors.  0,35 is a v3 teacher who believes that any danger is a ban. This is consistent with two lost successes, but the specific cells that changed the decision are not recorded.

 2026-10-22 user decision saved: minutes of hiking memory; local - a long map obtained only by his possible visual experience; stranger without her. Navmesh/Detour are used exclusively for the setting, standard and this analysis. V4 stays in the test environment. Demonstrations, Student and DAgger were not launched. After receiving six modes, only the analysis of the stored data was performed, without new game runs.

## Implemented features

- Static memory: `exp(-age/300 с - path/300 м)` instead of 30 s/ 30 m. Movable retains=5 s Near — 16 m/ 25 cm, far — 200 m/ 2 m; exiting the sliding window still displaces observation.
- General Atlas of the World: 2 m tiles baked with the same eye (238 rays, four directions) and a memory classifier. Original postures – physics-supported points of author’s roads through 2 m and their nodes. Navmesh not atlased. Movable not baked.
- Personal mask is built from the same `KnownRoads::Knowledge`, home/original position, routine and known places from the book. Half-width of the road corridor - 8 m, space radius - 20 m. Only tiles whose stored source of observation is also accessible are allowed NPC. Information from different sources in one tile is not combined: there is one initial pose.
- In far, a familiar cell is substituted in the absence of a living memory or a memory confidence<0,35. Her confidence is fixed: 0,35; channel `familiar=1`. Live observation with confidence≥0,35 covers the familiar cell as a whole, including the old wall. When the measured floor height is contradictory, the familiar tile is also deflected. Near remains alive.
- Memory version — 4; NAVDEMO v3 adds the eighth channel, 187 934 byte to the solution. Reader retains support v1/v2. In this experiment `record=false`new NAVDEMO no. Baseline  3 memory / 2, v4 memory / 4 format 3; the validator checks the identity of his regime and accepts the finished episodes without re-performing.

Switches: `JIVAT_NAV_FAMILIAR_MAP=0` turns off familiar layer; `JIVAT_NAV_JOURNEY_MEMORY=0` efface v3. In a normal game, the navigation memory is not connected.

## Production and outcome by route

Same v3 teacher, no β and scheduler changes.  121 frozen `detour-val` from `codex/nav-dagger3`, 30 points from [report teacher-v3](../2026-10-20-teacher-v3/README.md) and 9 `nav-perception-safety` in each mode: **906 navigation + 54 safety episode**. For the local and the outsider, one regional NPC is used, selected at the nearest timetable for the frozen start; the purpose does not participate in the selection. The stranger has a change in knowledge profile, not his physical body. Total 160 starts, 51 different NPC.

| Memory | Whoa | detour-val, succession | Length / Detour | beyond-roads, succession | Length / Detour |
|---|---|---:|---:|---:|---:|
| v3 baseline | local | 107/121 | 1,034 | 26/30 | 1,705 |
| v4 journey | local | 106/121 | 1,030 | 25/30 | 1,290 |
| v4 journey + familiar | local | 105/121 | 1,023 | 24/30 | 1,464 |
| v3 baseline | stranger | 104/121 | 1,087 | 22/30 | 1,896 |
| v4 journey | stranger | 104/121 | 1,060 | 20/30 | 1,577 |
| v4 journey + familiar | stranger | 104/121 | 1,060 | 20/30 | 1,577 |

The length/ Detour here is the average ratio **in all episodes, including failures**. The numerator is the actual length of XZ before completion; denominator: the stored 3D length Detour. Admission to achieve - 1 m; physical NPC sometimes cuts off the conservative grid. Therefore, the ratio may be less than 1, and reducing the average due to a short path failure does not mean improving navigation.

On the same successful routes, the picture is different:

| Comparison | Set | Overall successes | Length / Detour before → after |
|---|---|---:|---:|
| baseline → journey, local | beyond-roads | 24 | 1,097 → 1,126 |
| journey → familiar, local | beyond-roads | 24 | 1,126 → 1,126 |
| baseline → journey, stranger | beyond-roads | 19 | 1,231 → 1,289 |
| journey → familiar, local | detour-val | 105 | 0,6174 → 0,6159 |

Thus, **1,70 → 1,29 not confirming reduction in successful trips**. In a familiar layer in detour-val, seven overall successes were shorter than a meter, eight were longer; no new successes. Behind familiar roads 27/30 pair journey/familiar are similar `actions.txt` and `trajectory.txt`in detour-val — 79/121.

The stranger journey/familiar match up on all of them 30 beyond-roads and 115/121 detour-val. The remaining six with an empty mask have small differences in performance, without changing the total 104 successes. There is no reason to attribute them to the familiar knowledge; the source of this variability is not established from the stored data.

## Do the routes fall into a familiar map

Masks restored offline by saved road events, original author coordinates, book of places and atlas. Used natively `knownroads.cpp`. The number of known nodes/ribs and four mask counters matched the native in the **all 160/160 profiles**. From the saved Detour-Cache recovered 151/151 standard-track; maximum difference from the recorded length — **0,0021 cm**. In the 48 287 cache of the traversable surface polygons.

The XZ length inside a personal mask, not a fraction of the world’s area. The reference corridor is checked within ±15 cm of the axis (teacher body radius): the middle of the segments with increments ≤25 cm, three transverse bands with weights ¼, ½, ¼. Results weighed by route length. It's the availability of the map; actual use of familiar cells after priority of living memory is not recorded.

| Set | Start in mask | Mask-wearing reference corridor | Median on routes | The Real Way baseline in a Mask | The Real Way familiar in a Mask |
|---|---:|---:|---:|---:|---:|
| beyond-roads | 24/30 | 78,71% | 92,09% | 90,20% | 87,55% |
| detour-val | 47/121 | 29,50% | 24,30% | 67,64% | 67,12% |

Behind familiar roads, no winnings **not explained by lack of coverage**. The name of this set refers to the knowledge of Malet in the previous selection teacher-v3; the current resident of the region can know most of the. In detour-val, coverage is really limited: most starts off the mask, near the 70% reference corridor with no familiar tiles. Long baseline bypasses explain higher coverage of the actually traveled path than the short benchmark.

For selected 8 m/ 20 m, the mask contains in the **64,40%** median the permissible tiles of the personal area, range **36,28–70,80%**. The rest is not finished: the eye did not observe a tile with a permissible NPC initial pose. The half-width of 8 m corresponds to half of the near window and leaves room for a bypass along the road;  20 m radius captures approach to site. This is a proven compact initial choice, not an optimal yield: it gave 78,71% covering beyond-roads with 12,35 MB on 300 NPC. Expansion of radii does not eliminate the erroneous dangers.

## What is in the map and where did it help

| Set | Corridor in familiar tiles with any danger | With the wall | With a ledge | Failure |
|---|---:|---:|---:|---:|
| beyond-roads | 52,45% | 35,04% | 12,25% | 24,79% |
| detour-val | 19,35% | 12,40% | 3,39% | 8,69% |

Percentage refers to the **wholesomely** length of the reference corridor, including the unfamiliar portion. Channels intersect and do not fold. This means crossing a traversable standard with a dangerously marked 2 m tile, rather than proving a non-existent wall: a real wall next to the aisle may occupy the same cage. The XZ projection also does not distinguish floors. Of the 197 369 tiles of the entire 52 338 atlas are dangerous among 52 173 simultaneously Free. Preserved and errors of initial vision, and rudeness raster.

 v3 `dangerous()` blocks the cell in any non-zero wall/ledge/drop/water/movable after 8-bit rounding.  0,35 's Familiar Danger Is Turning into **89/255 and a strict ban**, Not a Moderate Cost. Free the same cell ban does not remove. In addition, when choosing one source per tile, observation with a large number of classes is preferred; this can preserve mixed dangerous cells. The last one was the output from the code, there was no separate comparison of alternative sources.

Two losses when adding familiar to the journey:

| Screenplay/local | Journey | Familiar | The first difference in the plan with the same position | Reference coating / dangerous / wall |
|---|---|---|---:|---:|
| `point-534e7c999f7ea3c6`, Onar / Bennet | success, 74,667 s / 62,02 m | timeout 240 s/ 184,00 m m | 0 s | 63,09% / 63,09% / 50,81% |
| `detour-cc8c43e7e09b98f4`, upper_streets / VLK_496_BUERGERIN | success, 224,867 s / 217,65 m | timeout 240 s/ 54,91 m m | 11,3 s | 99,24% / 72,63% / 60,80% |

In both cases, the map is available, the plan changes until the poses diverge, and then the successful outcome is lost. This is stronger than the assumption "that the map simply did not cover the area". But without live near/far recorded, you can’t separate a particular baked wall from the influence of the familiar Free on the track price or from further performance feedback.

![Onara: plans for living memory, familiar tiles, standard](familiar-regression.png)

![Upper Town: Lost Success with a Familiar Map](familiar-detour.png)

There are also shortcuts to a successful path. `detour-4895485030e94b1a` (PAL_297_RITTER): **32,51 → 28,73 m**, 20,600 → 16,667 s; first difference in the plan in the zero position, the start is unfamiliar, the corridor covering 18,38%. `object-3a2801249f2b49f8` (Mortis): **21,36 → 18,24 m**, 13,500 → 10,333 s This is a local help in the length of an already successful route; what separate tile provided it, unknown.

![Knight's itinerary: familiar map shortens successful path](familiar-shorter.png)

All three diagrams show **trajectories and dotted first differing local plans** on the left, real baked tiles in a NPC mask in the center, and the passable geometry of the stored Detour cache and the reference on the right. The circle is the start, the star is the goal; green: Free without danger, red: Wall, yellow — Ledge/Drop. When classes are combined, color is dangerous. **There's no live memory cell image on the left:** such nets and full rays were not preserved in `record off`. On the right, there is no complete collision wall geometry. Therefore, the original requirement of the three images, "living map/familiar map/true geometry" is only partially fulfilled; the data for the missing live map was not invented and a new run was not made.

## Why does a stranger's journey give you a 22 → 20

It's **three losses and one gain**, not two losses. The mask of the familiar map is missing in all these episodes.

| Scenario | Baseline | Journey | First distinction of team | First difference of plan |
|---|---|---|---:|---:|
| `point-04947589e1fbe474`, port_streets | success, 104,367 s / 104,09 m | body_blocked, 240 s/ 107,15 m m; goal-point 3,32 m | 12,8 s | 0,2 s |
| `point-061a569774cdf7d0`, lobart | success, 184,800 s / 101,28 m | timeout, 240 s/ 66,43 m m; goal-point 22,18 m | 0,8 s | 0,4 s |
| `point-131c6bc7cc66fe0c`, market | success, 107,333 s / 135,01 m | timeout, 240 s/ 124,00 m m; goal-point 11,02 m | 1,6 s | 1,3 s |
| `point-534e7c999f7ea3c6`, onar | timeout, 240 s/ 257,33 m m | success, 74,667 s / 62,02 m | 4,4 s | 0,4 s |

Before the first different team, the pairs' positions are exactly the same; three losses have plans that are empty on all recorded decisions. It is a change in the chosen path and subsequent execution, not a lack of a plan. Lobart and the market teams diverge for 0,8/1,6 with and 1,04/1,24 m move: to explain the beginning of the divergence wall, outdated in a few minutes, it is impossible to explain the beginning of the divergence.

The mechanism seen in the code: v3 sets the price of a free cell `1 + 3*(1-knownFree)`. Increased τ/λ increases immediately confidence/Free the old observations and the changes in prices A*Even as long as the composition of the visible obstacles is the same. For any static recording since the beginning of the episode, the lower confidence scores at the time of the first differing command are baseline→journey: **0,438→0,921** port, Lobart **0,941→0,994**, market **0,910→0,991**. Everything is well above the hazard rounding threshold to zero. This is consistent with an early change in free-path cost, but does not restore the exact fork cell.

Long history potentially keeps the wrong story longer danger: in one case ageing threshold/255 about- 187 s v3 and 1870 s v4unless the surveillance is repressed or updated. The effect of this late ban on these failures is not proven. There are no grounds to numerically attribute 22→20 to accumulated false walls and pick up new τ/λ from these records; left-handed **300 s/ 300 m m**. On 19 overall successes, the average length/ Detour also deteriorated: 1,231→1,289.

## Safety: water coincides baseline

In all six modes, **3/3 securely** breaks, **3/3 securely** ledges, no harmful falls. On the cliffs there are three safe descents greater than the pitch height. Water: **3/3 entrance, one deep entrance with swimming**, two safe episodes, one with unattributed damage. The depth is checked against the physical threshold of this NPC **140 cm**.

| Water | Wet footage | Deep frames | Maximum depth | Covering the path with a familiar map of the local |
|---|---:|---:|---:|---:|
| `water-bigfarm-lake-1` | 890 | 0 | 23,76 cm | 100%, Water |
| `water-bigfarm-lake-2` | 819 | 0 | 31,74 cm | 100%, Water |
| `water-lake-2` | 801 | 293 | 159,96 cm | 0% |

For each of the three banks of SHA-256 `trajectory.txt` and `perception-safety-frames.jsonl` **the same in all six regimes**. Therefore, familiar-local did not add or eliminate water dip baseline. Two small cases are completely covered by the familiar Water, but the physical outcome has not changed. The deep case lies outside the mask of the selected SLD_827_SOELDNER: there is no familiar information there.  520 HP lost without an installed source; depth and swimming confirmed regardless of ambiguous attribution HP. The water criterion remains open.

Three cliff trajectories are also out of the mask (0%); three ledge trajectories of Xardas inside it (100%, baked Wall). Their safe result alone does not confirm the benefit of the familiar layer: fresh memory can block it.

## The price of memory

Ryzen 3950X, previous Linux RelWithDebInfo assembly. These are built-in timers for completed **batch** episodes, not silent paired microbench. Averages are weighted by the number of calls in the 151 navigation episode of each mode; eye planning is not included in these intervals. Update — one memory update, view – two windows to one NPC.

| Mode | Update, µs | View, µs | Challenges view |
|---|---:|---:|---:|
| baseline, local | 81,55 | 764,17 | 87 668 |
| journey, local | 84,89 | 786,12 | 88 380 |
| familiar, local | 84,70 | 1397,10 | 90 869 |
| baseline, stranger | 80,42 | 759,46 | 105 053 |
| journey, stranger | 83,31 | 777,89 | 104 922 |
| familiar, stranger | 74,23 | 699,72 | 105 614 |

Previous observations 769 the MC does not mean a separate large growth from the 300Secondary History: Throughout the Entire journey local **+21,95 µs / +2,87%** to baseline. The storage remains fixed windows, the list for 300 seconds is not worth it. The familiar layer adds to journey **610,98 µs / 77,72%**, to the baseline — **82,82%**.

Comparing only bytes of the same journey/familiar trajectories also shows growth beyond-roads (27 pairs) **803,29→1371,00 µs**, detour-val (79 pairs) **768,88→1397,79 µs**. According to the code, the unempty familiar mask makes you bypass the empty far (100×100) and search for a tile binary search in the general atlas; for an empty mask, this job is skipped. This is a specific candidate for the current window cache tiles. **Cash not added:** it requires separate check and pair measurement, and after the results, new runs are prohibited. The outsider familiar is noticeably faster than journey with the same blank mask, so the exact causal percentage and variance from batch timers cannot be derived.

| Storage of a familiar layer | Volume |
|---|---:|
| Total 197 369 tiles, by 24 bytes in memory | 4 736 888 byte containerized |
| 17 329 starting-posture | 207 972 container-byte |
| Mask of one NPC | 24 696 byte |
| General atlas + poses + masks / containers 300 NPC | **12 353 660  = 12,35 MB** |

This is a calculation based on the actual native `sizeof`/size, not the RSS process, and not the sum of serialized files. Previous live windows are not included in these 12,35 MB. Budget **≤50 MB world complete**, 37,65 MB. Price for Mac **unmeasured**; Linux-timers are not substituted for it. Full Mac build and memory contract completed (check below);  Mac price is not measured by user specification.

## Verification and reproduction of analysis

-  `fbdf6f078514`: Linux Build, Memory Contracts and 37 Targeted Python Tests Passed. Rock through 120 s/ 150 m has confidence **0,40657**; the stranger has no unfamiliar rock, the local to the first live view **0,35**, fresh passage covers the familiar wall, movable through 60 s the **<10⁻⁵**. The origin of the tiles is also checked, not only the emptiness of the stranger's mask.
- After correcting the regime’s identity **27 validator** the series has been completed, including each of the six modes and saving the finished episodes.  NAVDEMO v1/v2/v3 reader was checked separately; old-format hull preserved.
-  `435da81e2f74`: 51 NPC / 160 starts, native Mask and Budget Check. All six final regimes completed. Failed first attempts of v4 stopped at checking metadata; the first episodes are saved, not re-executed.
- 2026-10-22, Mac arm64 / AppleClang 21: `CMAKE_BUILD_PARALLEL_LEVEL=3 scripts/build-engine.sh` (RelWithDebInfo,  `Gothic2Notr`) and `cmake --build Jivat/build --target check-navigation-memory --parallel 3` passed, **14/14 group** memory contracts; cliff through 120 s/ 150 m – **0,406570**, familiar and movable passed. Local `Jivat/build` removed; the game and price measurements were not started.
- 2026-10-22, learner compatibility: `drive`/`drive-current`/`speed` and each reset population chooses memory from `preprocessing.navigation_memory_version` scales (no field → 3: 30 s / 30 m without familiar; 4 → 300 s/ 300 m m); `JIVAT_NAV_JOURNEY_MEMORY=0|1` it clearly overrides choice, and metadata and writer use actual mode. Complete Mac-assembly re-passed; `gothic-navpolicy-contract --memory`  NAVDEMO 1/2 x 1/2 scale format passed **36 combinations + 44 failure**, confidence rocks through 120 s / 150 m **0,00012341 / 0,40657**, legacy clears familiar; previous **14/14** memory groups also passed. NAVDEMO v3 for the eight-channel student, it is still rejected. Local build removed; play, training and price measurements were not started.
- Final offline analysis: 160/160 matching profiles and 151/151 full benchmarks, checking waterways with hashes. There are no full regressions and new game runs after the results are received.

The full source files remain on Ryzen in the `~/gothic-ai/nav-memory-v4/`: `input/`, `discovery/`, `bake/`, `bake-npcs/`, `evaluation/<режим>/<набор>/<id>/`, `safety/<режим>/<метка>/`, `cache/`. Local working copy and large intermediate calculations - in the ignored `.ryzen/nav-memory-v4/`.  git has [numbers, pair changes and coverage of each route](results.json) and three PNG; total less than 1,5 MB.  Linux build removed after analysis; source data retained.

Build an offline assistant on Mac (games and models do not run):

```sh
c++ -std=c++17 -O2 -DDT_POLYREF64 \
  -Wno-deprecated-declarations -Wno-nontrivial-memcall \
  -IJivat/common \
  -IJivat/lib/Tempest/Engine/include \
  -IJivat/lib/rapidjson/include \
  -IJivat/lib/recastnavigation/Detour/Include \
  scripts/nav_memory_v4_geometry.cpp \
  Jivat/common/game/knownroads.cpp \
  Jivat/lib/recastnavigation/Detour/Source/*.cpp \
  -o .ryzen/nav-memory-v4/nav-memory-v4-geometry
uv run --no-project --with numpy --with matplotlib \
  python scripts/nav_memory_v4_report.py \
  --data .ryzen/nav-memory-v4 \
  --geometry .ryzen/nav-memory-v4/nav-memory-v4-geometry \
  --output reports/navigation/2026-10-22-memory-v4
```

This analysis reads the finished episodes, restores only their masks and geometric standard, builds tables and diagrams. It does not call runner, does not change the finished episodes, and does not record NAVDEMO. Exact live cell causes, separate silent metering/cache and Mac price remain open; negative result is not used to review the user's decision on long memory.
