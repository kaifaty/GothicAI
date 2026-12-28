# STARTUP and the NPC arrangement: profile — 2026-11-05

 **position check through physics, twice per download**: `fixNpcPosition` takes **564,8 ms / 60,2 % script** when inserting NPC and **567,3 ms / 91,2 % npc_placement** after scripts. Next – the application of the body model: **287,6 ms / 30,7 % script**, without resource loaders. Inventory, WP names and interpreter do not explain the remaining seconds. There are no optimizations in this work.

 1053 's remaining NPC **711 (67,5 %) are outside the containment ring Full** around the hero; placement **408,1 ms / 65,6 % placement**. This is an opportunity for a separate change in Simplified, not proof that it is safe to not install them.  Mac ≤4 with this measurement **untested**.

## Measurement and limitation

Start point: ["STARTUP piecewise"](baseline.md#startup-piecewise): 931,79 ms script and 628,97 ms placement. Current code measured after census/pipelines, NEWWORLD, original content, database `032e902aee6fef6ccc54fd01fdc4f018e0a2cb80ed470cdae2e79d5ee150b14b`. Ryzen 3950X, RTX 3080, Linux/Vulkan, GCC `RelWithDebInfo`, `-O2 -g1 -DNDEBUG`, window 800×600. Derivative caches isolated in the task folder; the test runs are warm, the OS cache was not reset.

The research question is to separate the cost of VM from the engine it causes and determine how much of the final reset is actually spent NPC. Acceptance – sampling of both phases, distribution over NPC and repeating keys, check builds and `load_rewind` with the probe turned off. [GNU gprofng](https://sourceware.org/binutils/docs/gprofng.html) selected as a user-generated PC/stack sampler. `perf` established, but `perf stat -e task-clock true` rejected at `perf_event_paranoid=4`; the settings and privileges have not changed ([restriction perf](https://www.kernel.org/doc/html/latest/admin-guide/perf-security.html)).

Three different values don't mix:

- **Wall time scopes:** median [min–max] three launches `gq quiet`, no sampler. "Script charge"subtracts the same NPC/model/skeleton/animation/texture/item categories as the original probe. The attached lines cannot be added with parents.
- **Sampling CPU:** `gprofng collect app -p 1 -F off`, three final launches via `gq quick`, 4 stream. At the same time, someone else’s batch task was on 16 streams; LA1 19,17–21,00. The tables below are the average CPU per download and the proportion of samples within the selected phase, **resource-loader**. It’s not extra milliseconds to the script category, nor is wall time on a quiet machine.
- **Key repetitions:** the same call arguments, not proof of the same state or admissibility of copying NPC.

Phase boundaries and Linux TID records probe. On Linux clock- the record uses `CLOCK_MONOTONIC_RAW`how timestamps collector; the duration of scopes remains at `steady_clock`. Analysis translates the boundaries of `<event kind="run">` and OS TID into numbers LWP gprofng. The seam of two hours differs by tens of microseconds, less than the interval sampling 1 ms. Selected **5085 ticks script and 2241 placement**. Only profiles are used `sampling-accepted`; preparatory profiles with other boundaries/binary are not included in the flame tables.

`-O2`  unwinder sometimes leaves stack fragments without upper parents.  sampled inclusive is the **visible** time of the descendants, the lower limit at the cliff; self current-bound PC. Zero self means no samples, no proven zero value. For example, the visible inclusive `WorldObjects::resetPositionToTA` — 58,6 % samples placement, although the time filter covers this method entirely. Full intervals are given by the probe. The names of the libc function are not available; they are not arbitrarily assigned "to work with lines". Collector writes a `1000 -> 0` warning when the experiment is closed;  samples is present in both intervals, there are no collector errors.

### Control of overheads

| No sampler, n=3 conditionally | Script, ms | Placement, ms | LA1 |
|---|---:|---:|---:|
| Original assembly, old probe | 911,734 [896,621–915,701] | 610,044 [607,231–617,582] | 5,01–5,85 |
| Detailed scopes | 937,632 [927,656–954,072] | 621,851 [618,085–626,931] | 6,06–7,10 |

Median difference - +25,898 ms / 2,84 % script and +11,807 ms / 1,94 % placement. This is an assessment of the impact of a diagnostic build, including noise and code placement, not isolated measurement of a single timer. In the original build, sampler adds a median of 38,760 ms/ 4,25 % script and 31,246 ms / 5,12 % placement. Final sampling runs are loaded more heavily, so their milliseconds are separate from the quiet numbers.

Call records are buffered and printed after a stoppage STARTUP clocks. The external `scripts_startup` label includes printing; the time and total load of the instrumented assembly are not used to estimate acceleration. No `JIVAT_LOADPROBE=1` new scopes they don’t read the clock, build the keys, or change the keys TLS- counters, do not allocate memory and do not print; A quick refusal of the existing flag. In `load_rewind`, the shut-off probe gave 0 strings `[loadprobe...]`.

## Script: where does 0,94 go with

| Challenge/group | Count | Inclusive wall, ms | Script charge, ms | Share script |
|---|---:|---:|---:|---:|
| The entire phase of scripts, without subsequent arrangement | 1 | 1404,188 | 937,630 | 100 % |
| `Wld_InsertNpc` (includes the following subsidiary operations) | 1054 | 1395,887 | 934,049 | 99,6 % |
| `fixNpcPosition` post-insertion | 1054 | 564,773 | 564,773 | 60,2 % |
| VM init NPC + his daily routine (includes Mdl/inventory) | 1054 | 739,832 | 368,987 | 39,4 % |
| `Mdl_SetVisualBody` | 1054 | 466,269 | 287,591 | 30,7 % |
| `Mdl_SetVisual` | 1056 | 211,156 | 47,201 | 5,0 % |
| `Mdl_ApplyOverlayMds` | 468 | 9,184 | 0,410 | 0,04 % |
| `CreateInvItems` / `CreateInvItem` | 1665 / 7 | 7,910 / 0,025 | 3,250 / 0,003 | 0,35 % summarily |
| `EquipItem` | 395 | 8,172 | 3,294 | 0,35 % |
| Daily-routine script, including `TA_Min` | 327 | 5,015 | 5,015 | 0,53 % |
| `TA_Min`, inside daily routine | 1775 | 2,405 | 2,405 | 0,26 % |
| `WayMatrix::findPoint`, lineage | 2632 | 1,260 | 1,260 | 0,13 % |
| `B_RefreshAtInsert` | 1052 | 2,448 | 2,448 | 0,26 % |

`STARTUP_NEWWORLD` takes 1402,366 ms inclusive / 935,809 ms script charge; `INIT_NEWWORLD` — 1,863 ms, `STARTUP_GLOBAL` — 0,002 ms, `INIT_GLOBAL` — 0,001 ms. Daily routine induced 327 NPC: 327 different `RTN_*`Not one heavy common routine. The main repetitive work is the insertion/physics and application of appearance, not global INIT.

 [chain `Wld_InsertNpc`](../../../Jivat/common/game/gamescript.cpp) is coming after `world.addNpc`  `fixNpcPosition(..., 0, 150)`. After all the scripts, [`Npc::resetPositionToTA`](../../../Jivat/common/world/objects/npc.cpp) puts NPC back into TA/WP and calls `fixNpcPosition(..., 0, 100)`. These are **two-way**, but unproven identical queries: the original spawn point, the final routine, the 150/100 cm offset, and the world’s employment may vary. For example, `NW_CITY_ENTRANCE_01` is used to insert 172 once.

### Flame summary script

CPU  = loading aggregate of three profiles / 3; the denominator of shares is **1695,0 ms CPU / 5085 samples**, including resource loaders. The table combines the top of inclusive and self; inclusive the parental lines overlap.

| Native frame | Inclusive, ms / % | Self, ms / % |
|---|---:|---:|
| `DaedalusVm::unsafe_call` | 1286,7 / 75,91 | 0,3 / 0,02 |
| `DaedalusVm::exec` | 1285,3 / 75,83 | 10,7 / 0,63 |
| `GameScript::wld_insertnpc` | 473,0 / 27,91 | 0,7 / 0,04 |
| `GameScript::mdl_setvisualbody` | 451,3 / 26,63 | 0,3 / 0,02 |
| `GameScript::fixNpcPosition` | 397,3 / 23,44 | 0 / 0 |
| `JPH::QuadTree::CastRay` | 384,7 / 22,69 | 224,3 / 13,24 |
| `HitZones::fit` | 315,3 / 18,60 | 124,0 / 7,32 |
| `JPH::QuadTree::CollideAABox` | 252,3 / 14,89 | 100,7 / 5,94 |
| `ModelData::readAnimation` | 211,7 / 12,49 | 44,3 / 2,62 |
| `JPH::MeshShape::CastRay` (basic clone) | 72,3 / 4,27 | 67,7 / 3,99 |
| libc `@0x196ff0` | 55,3 / 3,26 | 55,3 / 3,26 |
| libc `@0xac7c4` | 55,3 / 3,26 | 55,3 / 3,26 |
| libc `@0xb1bdb` | 98,7 / 5,82 | 50,3 / 2,97 |
| `segmentDist` | 45,7 / 2,69 | 45,7 / 2,69 |
| `free` | 44,0 / 2,60 | 44,0 / 2,60 |

 inclusive VM: External challenges. Self `exec` — 10,7 ms; sum self all-named `zenkit::*`including decode/read helpers, — 37,3 m/ 2,20 % sampled CPU phase. `pop_string` — 1,3  inclusive, `toupper` — 1,7 ms, `std::string::_M_mutate` — 7,0 ms inclusive / 4,3 self. This is not a complete census of all string operations, especially within undeciphered libc, but there is no reason to declare strings or dispatch VM to be the main hotspot.

The model application has a specific repeat within one external: [`Npc::setVisualBody`](../../../Jivat/common/world/objects/npc.cpp) creates body view, causes `MdlVisual::setVisualBody`, then `updateArmor`, which puts back in body/armor. Both routes go through [`MdlVisual::implSetBody`](../../../Jivat/common/graphics/mdlvisual.cpp), skeleton/pose installation and `fitHitZones`. [`HitZones::fit`](../../../Jivat/common/graphics/mesh/hitzones.cpp) recalculates geometry by points of mesh/bones; this CPU result does not become common only from the presence of resource cache.

### What's happening again

Counts/unique they matched all three quiet repeats. The `Mdl_SetVisualBody` key contains body, skin/color, head, head/teeth variants and armor; `CreateInvItems` — class and number.

| Request | Challenges/Unique Keys | Examples of accurate repetitions |
|---|---:|---|
| NPC instance init | 1054 / 406 | repeat monster instances; it is not the same as the NPC state and RNG |
| `Mdl_SetVisual` | 1056 / 24 | `HUMANS.MDS` 351; `Gobbo.mds` 91; `Wolf.mds` 86; `Giant_Bug.mds` 76; separately `HumanS.mds` 25 |
| `Mdl_SetVisualBody` | 1054 / 354 | `Giant_Bug_Body:0:0::0:0:-1` 76; `Blo_Body:0:0::0:0:-1` 60; `Giant_Rat_Body:0:0::0:0:-1` 57; `Wol_Body:0:0::0:0:-1` 53 |
| `CreateInvItems` | 1665 / 158 | `ITFOMUTTONRAW:1` 325; `ITFO_APPLE:1` 86; `ITPL_PLANEBERRY:1` 72; `ITFO_BEER:1` and `ITFO_CHEESE:1`  63 |
| `EquipItem` | 395 / 37 | `ITMW_1H_BAU_MACE` 54; `ITMW_1H_BAU_AXE` 36; `ITMW_1H_MIL_SWORD` and `ITMW_1H_VLK_DAGGER`  33 |
| `TA_Min`, only point | 1775 / 555 | `SHIP_DECK_29` 69; `SHIP_DECK_03` 50; `NW_CITY_SMITH_ANVIL` 45; the /action time was not compared with this key |
| `Wld_InsertNpc`, only spawn name | 1054 / 516 | `NW_CITY_ENTRANCE_01` 172; `BIGFARM` 67; `NW_MONASTERY_ENTRY_01` 25 |

The same model query is a candidate for the general immutable result of geometry. The same item class does not allow the following VM: owner/SELF, callbacks, RNG, globals and script changes may vary. At inventory around 3 ms, this risk does not pay off the large pattern mechanism NPC.

## Placement: drop-off

 `WorldObjects` returns/removes invalid NPC and disconnects the dots. Each NPC then checks for /mission items, purifies slot/interaction/AI queue/state/animation, gets the current TA, when the occupied point searches for the next, sets the position / turn, calls `fixNpcPosition`, attaches to the point, auto-equip and `B_RefreshAtInsert`; synchronize logical body.  NPC updates routines and interactive objects.

| Part part placement | Count | Wall, ms | Share of 621,851 ms |
|---|---:|---:|---:|
| The whole phase | 1 | 621,850 | 100 % |
|  NPC (cycle includes all following child lines) | 1055 | 621,010 | 99,9 % |
| `fixNpcPosition` | 1049 | 567,274 [564,337–571,458] | 91,2 % |
| Auto-equip | 1049 | 39,802 [39,221–40,427] | 6,4 % |
| Next unoccupied point | 275 | 5,062 [4,822–5,121] | 0,81 % |
| Current TA, including search WP | 1051 | 0,766 [0,741–0,780] | 0,12 % |
| `B_RefreshAtInsert` | 1049 | 1,936 | 0,31 % |
| Logical-body sync | 1050 | 0,416 | 0,07 % |
| Routines/interactive objects after NPC | 1 | 0,254 [0,249–0,317] | 0,04 % |

1055 visits to the cycle - hero + 1054 insert; 2 NPC they're leaving invalid, they're staying 1053. The three remaining dead have `keepBodies` activated, they don't change. It works 1050 successful reset/syncOne of them is a hero without `fixNpcPosition`; physical reset — 1049. That explains the different countsnot loss NPC measured.

`fixNpcPosition` first `hasCollision`; if free, beam +100/−200 cm and floor tolerance 10 cm. If you fail, you go over the radii of 0…800 cm with a step of 20 and angles through 30°, makes a +100/−1000 cm, `setPosition`, again `hasCollision` and if successful `updateTransform`. Raycast  Jolt does not take the finished waypoint height as the final answer.

This is **non-massive iterations of hundreds of NPC**: in all three quiet 953 trial rays insert and 957 at the final placement. In the first quiet repeat, placement 138 calls without trial loop, 894 with one trial, 17 with several; maximum 22, p50=1. When inserted, 135 / 896 / 23 is the maximum 9. The trial counter does not include a separate beam fast path. Time is mostly spent on repeating itself physics queriesNot a long spiral search.

### Flame summary placement

The denominator — **747,0 ms CPU for download / 2241 samples**. The conditions and limitations of inclusive are the same as those of script.

| Native frame | Inclusive, ms / % | Self, ms / % |
|---|---:|---:|
| `WorldObjects::resetPositionToTA` | 437,7 / 58,59 | 0,3 / 0,04 |
| `GameScript::fixNpcPosition` | 417,3 / 55,87 | 0 / 0 |
| `JPH::QuadTree::CastRay` | 357,0 / 47,79 | 219,0 / 29,32 |
| `JPH::QuadTree::CollideAABox` | 241,7 / 32,35 | 95,0 / 12,72 |
| `CollideShape::MyCollector::AddHit` | 141,0 / 18,88 | 44,0 / 5,89 |
| `CastRay::MyCollector::AddHit` | 118,3 / 15,84 | 24,0 / 3,21 |
| `JPH::MeshShape::CastRay` (basic clone) | 59,7 / 7,99 | 55,7 / 7,45 |
| `HitZones::fit` | 47,3 / 6,34 | 18,7 / 2,50 |
| `Npc::usesSimplifiedMovement` | 31,7 / 4,24 | 30,7 / 4,11 |
| `__popcountdi2` | 26,3 / 3,53 | 26,3 / 3,53 |
| `JPH::MeshShape::sCollideConvexVsMesh` | 46,0 / 6,16 | 22,0 / 2,95 |

### Which searches are linear

- [`WayMatrix::findPoint`](../../../Jivat/common/world/waymatrix.cpp): short return pass start points, then `lower_bound` by sorted names.  inexact fallback scans all points. `addRoutine`  `currentTaPoint` without routine is requested exact; this is not a 1053 full waynet scan by name.  placement — 724 call / 0,392 ms.
- `currentRoutine`: linearly over a small routines **this NPC** array, second pass if necessary; already contains a signpost to WP. The entire current TA — 0,766 ms.
- `findNextPoint`: linearly on `indexPoints`, looking for the nearest unoccupied point; 275 call/ 5,062 ms. Locks change in order of insertions, so a simple cache of the answer by name is incorrect.
- [`NpcBodyList::hasCollision`](../../../Jivat/common/physics/dynamicworld.cpp): frozen-the array is limited to the X range via binary search, and `body` runs entirely; couples are tested first `usesSimplifiedMovement`. This is a repeated linear passage through bodies, **profile-wise**, as opposed to the assumed linear passage WP name lookup.
- `Inventory::findByClass`, choosing the best weapons: linear passes through inventory. The initial `EquipItem` is cheap, and the auto-equip after TA costs 39,8 ms and re-updates the view/hit zones.
- Rays/shape queries use tree JoltNot a linear circumvention of all triangles. Possible gain: fewer queries/ narrower candidate sets or reuse of an unchanging part of the answer rather than adding "a first index of physics".

## Distribution by NPC and distance

Median statistics of three quiet-runs. The first line is the script category, including the engine from externals, but without it resource loaders; the second is all the contributions of `Wld_InsertNpc` to the same category. They're nested, they don't add up. The final line discards 2 of the NPC removables, but leaves 3 of the almost free `keepBodies` and hero.

| One NPC /call | n launch | Amount, Ms | p50, ms | p95, ms | p99, ms | The most of all three launches, MS |
|---|---:|---:|---:|---:|---:|---:|
| VM instance init + daily routine, script own | 1054 | 368,917 | 0,387 | 0,585 | 0,701 | 1,383 |
| `Wld_InsertNpc`, script charge | 1054 | 934,049 | 0,792 | 1,640 | 2,271 | 2,918 |
| Placement remaining NPC | 1053 | 620,951 | 0,486 | 1,209 | 1,897 | 2,909 |

Initialization refers to 406 script instances caused by 1054 times. This is mostly repeatable work on NPC, not one second outlier. Heavy resource misses excluded only in accordance with the definition of the original category script: for example, the first `Mdl_*` it could be much more expensive inclusive.

Positions measured by **after** reset/sync for 1050 reset NPC. Three `keepBodies` they no longer spend time on accurate placement; their distances are not recorded. Counts below are the same in three launches; time-median. Near — geometry relative to the hero's 64 m cell, without attributing a pre-actual tier or camera ring.

| Group | NPC / share 1053 | Placement  NPC, m/share of the entire phase |
|---|---:|---:|
| Within Near entry, Chebyshev radius ≤2 | 151 / 14,3 % | 80,576 / 13,0 % |
| Within Full/Near exit, radius ≤3 | 339 / 32,2 % | 212,822 / 34,2 % |
| Out Near entry, radius >2 | 899 / 85,4 % | 540,375 / 86,9 % |
| Out Full/Near exit, radius >3 | 711 / 67,5 % | 408,129 [405,624–410,739] / 65,6 % |

Radial distance: ≤128 m — 67 NPC; 128…256 — 262; 256…512 — 605; >512 — 116. Maximum 3D distance to **743,146 m** hero, no repositioned NPC beyond 1000 m. [`Camera::zFar`](../../../Jivat/common/camera.cpp) equal to 100000 cm. **Conclusion (inference):** in a normal camera, most of these characters NPC already Far; expecting to enter Far will not give the expected savings. Real Opportunity: Near/Simplified, with prewarm to Near.  711 is the geometric upper limit of conservative candidates, an unproven list of permitted deferrals  tier, native combat, scripts/read barriers and the ability to materialize immediately before the save.

## Ranking of possible corrections - only inference

All numbers below are **engineering assessments of /inference  Ryzen**, unmeasured implementation effect and not transfer to Mac. Overlaid options cannot be folded.

| Priority | Possible next step | Estimation of savings and basis (inference) | Risks/condition of acceptance |
|---|---|---|---|
| 1 | Reduce repetition ground/overlap queries both `fixNpcPosition`: verifiable floor hint/cache static part, maintaining the necessary dynamic check; reuse the result only when the same input is proven | **340–620 ms**, remove 30–55 % from the measured 1132 ms of two passes. It's a script not known hit rate; top budget - both fixnot all VM | Spawn  TA is often different; offset 150/100 cm; NPC//movable vobs doors change obstacles. Key/disablement and previous order/result are needed, especially if startup reads the position immediately |
| 2 | Delay the physically accurate placement for distant Simplified, retaining the logical TA/state; materialize read/tier/save barrier | **250–370 ms** for radius >3; the measured ceiling of all these costs 711 NPC — **408 ms**. Alternatives for fresh Near radius >2: **350–490 ms**, ceiling 540 ms. Crossing with p. 1 | You can not postpone the inventory/TA/refresh itself, visible to scripts; it is not possible to maintain an approximate position as accurate. Far=1000 I'm not a useful trigger in itself. Requires daily parity and first entry check Near |
| 3 | Cache of the unchanging `HitZones::fit` result by skeleton/body/head/attachments and parameters fit; combine two body installations within one `Mdl_SetVisualBody` | **80–180 ms** from 288 ms script charge application of the body, while eliminating 30–60 % of this work. Repeat 1054 body tuples with 354 keys; not every tuple has the same geometry | Armor/head/skeleton  fit settings are included in the disability. You cannot share mutable pose/owner or change it discreetly collision/hit zones. Cache win and coalescing overlap |
| 4 | Index/local candidate set for unsorted `NpcBodyList::body`, calculation of unchanging tier predicate outside pair passage | **20–60 ms** two-phase; sampled placement shows 46,7 ms inclusive vector collision scan and 30,7 ms self `usesSimplifiedMovement` under different load | Inside the p. 1. Keep order and set of contacts, normals/depth and exceptions Simplified; replacement of candidates may change the final position |
| 5 | Do not repeat auto-equip unless inventory revision, terms of use and weapon of choice have been proven unchanged; unite presentation | **15–30 ms**  39,8 ms placement auto-equip | `B_RefreshAtInsert`, callbacks, equipment conditions, weapons/inventory after loading and save must remain the same; not to be confused with cheap initial `EquipItem` |
| 6 |  nearest unlocked points Index / Small Improvements TA/name lookup | **1–4 ms**; measured budgets 5,1 ms next-point, 0,8 ms current TA, 1,3 ms script named lookup | Locks/alias/case order tie-break. Exact name index already; the new name cache is not justified for the sake of seconds |
| 7 | Item prototype cache improvement of VM dispatch/strings | Inventory: **0–3 ms**  ~3,3 ms script charge. VM/ **0–20 ms**, low confidence, low confidence; self `exec` not-for-profit | The full NPC/script result is dangerous because of SELF/globals/RNG/callbacks and saves; libc not fully symbolic. Do not start with a new cloning or NPC cloning VM |
| 8 | Parallel only pure calculations of the geometry /fit, leaving VM and publication consistent | **50–120 ms**, if a substantial portion of the p. 3; after a good cache, the benefit is less. For parallel STARTUP entirely **0 ms savings** | The only VM has a common PC/stack/SELF/instance/globals;  NPC, RNG and physics/point locks inserts depend on the order of the.  1053 instance init cannot be freely parallelized |

First candidate for accurate behavior preservation: physical queries; separately — deferred placement. The Optimistic Non-Overlapping Scenario P. 1 + 3 + 5 roughly **0,44–0,83 s Ryzen (inference)**.  **Mac ≤4 with** Achievability Requires Fresh Mac warm load After Caches and Measurement of Selected Implementation;  Ryzen→Mac is not included here.

### Preservations, immediate readings and 6c

In this work, the saves formats/contents, scripts, order and download results did not change. The future postponement should preserve the old saves and materialize pending state correctly to the new save, world switch, explicit teleport/query and transition to tier, which needs precise physics. `Npc_GetDistToNpc`,  WP/FP, detection/availability, equipped/inventory readings immediately after startup – reasons not to delete work without read barrier. This is a list of risks, not a claim that all such startup readings have already been rewritten and verified.

The minimum future gate — [tolerance 6c](../../../scripts/bench/npc-day-parity.tolerances-6c.json) and [strict control](../../../scripts/bench/npc-day-parity.tolerances.json): TA ≥99,5 %, ZS ≥99 %, stationary-both position p95 ≤1 m raw/scheduled ZS starts ≥99 %, mutual-nearest start shift p95 ≤8 game seconds /HP/missing is identical to death. Do 3 differing inventory NPC permissible **proven script random/iteration -permissible cause only**Not as a budget for arbitrary errors. Full and off Simplified-switch maintain strict identical gameplay journal. Here the day did not start: diagnostic scopes does not change the mechanics;  `load_rewind` with probe off.

## Checks

- `python3 scripts/check.py run`: exit 0, **0 selected Python tests** for C++/documents; no new tests were added.
- Mac: `CMAKE_BUILD_PARALLEL_LEVEL=2 scripts/build-engine.sh`, final scopes/clock — exit 0. There was no Mac bench game; the heavy game measurements were only Ryzen.
- Linux: `Gothic2Notr`/storygraph via `gq`, the final reassembly from raw-clock scopes — exit 0, preparation of 293 s; final target build — exit 0. No additional system packages/setting changes.
- `SCENARIO=load_rewind scripts/ryzen.sh e2e`, final code, probe off: **4 checks, 0 failed, exit 0, 48 with**, **0 loadprobe lines**. Previous pass to Linux clock also 4/0, 48 s; regression failed.
-  diff: only the probe and its measuring points, this report, links in the baseline/map; no load order optimizations or changes.

## Raw data on NAS

Paths – text, not links to public storage. `gq --archive` transpose the results.  `.er` profiles contain archives of relevant binary; original game data source not added to git.

```text
/mnt/shared/gothic-ai/startup-profile/reference/plain-{1,2,3}/game.log
/mnt/shared/gothic-ai/startup-profile/reference/sample-{1,2,3}/profile.er
/mnt/shared/gothic-ai/startup-profile/detailed/plain-{1,2,3}/game.log
/mnt/shared/gothic-ai/startup-profile/sampling-accepted/sample-{1,2,3}/profile.er
/mnt/shared/gothic-ai/startup-profile/sampling-accepted/sample-{1,2,3}/game.log
/mnt/shared/gothic-ai/startup-profile/flames-accepted/script-functions.txt
/mnt/shared/gothic-ai/startup-profile/flames-accepted/script-calltree.txt
/mnt/shared/gothic-ai/startup-profile/flames-accepted/placement-functions.txt
/mnt/shared/gothic-ai/startup-profile/flames-accepted/placement-calltree.txt
/mnt/shared/gothic-ai/startup-profile/flames-accepted/{script,placement}-filter.txt
/mnt/shared/gothic-ai/startup-profile/flames-accepted/analyze-profiles.py
/mnt/shared/gothic-ai/startup-profile/report-data/quiet-summary.json
/mnt/shared/gothic-ai/startup-profile/report-data/summarize-startup.py
/mnt/shared/gothic-ai/startup-profile/checks/
```

Archived sets: reference **1 407 658 806 byte**, detailed **1 456 486 311 byte**, final sampling **1 416 456 193 byte**. Preparatory profiles left outside the scorecards; final flame summaries lay **only `flames-accepted/`**.

## Bottom line: one floor check at start (#963)

2026-11-11, user-generated: **regime loose default**. `Wld_InsertNpc`  `STARTUP_*`/`INIT_*` window does not cause a new world `fixNpcPosition`; NPC it stands where the insert put it, and the final arrangement makes its check from the point TA. Delayed inspection is performed (by exact repetition: newer bodies are hidden through the `DynamicWorld::setNpcReplaySeq`) before externalswho read or change NPC (classes none/args/all by name unknowns - all), for newer neighbors of the argument, whose body can change (`npc_changeattribute` with three deaths at the start), and at the end of the window. Code — `common/game/gamescript_startupfloor.*`.

Answer to 1–2 questions below. Scripts read in the 3 window only inserted NPC; the main reader is the layout itself: the final test of each NPC faces the still-unreplaced neighbors in their positions after insertion. Therefore, the exact mode (`JIVAT_STARTUP_FLOOR_DEFER=exact`, barriers and in the arrangement) is byte the same as the previous path for all 1053 NPC, but still performs 1020 from 1054 deferred checks and no faster. Offline Codex simulation: Even accurate repetition with barriers to each request requires 930–1020 checks – 950 cm verification radius and TA point density make the relationship dense.

Loose omits the placement barriers: 1030 from 1054 checks are not performed 24 is executed (3 — externals, 21 – neighbors). Price - 21 from 1053 NPC start at 0,5–2 m sideways (rats, beetles, boars, snappers, harker, sheep, BAU_962 peasant, bandit BDT_10311); the result is determined (5 runs on Ryzen and run on dev-ubuntu gave the same position).

| Check, fresh NEWWORLD, screenless lockstep | `=0` (past) | loose (default) |
|---|---:|---:|
| `scripts_startup` (scripts + arrangement) Ryzen `quiet`, n=5Ms | 4136 [4002–4220] | **2845 [2817–2907]** |
| Same dev-ubuntu, n=1Ms | 3509 | 2382 |
| NPC post-launch | — | 21 from 1053 |
| `npc-day-parity` 30 mine `=0`, tolerances-6c | — | pass (ZS/TA/HP/inventory 100 %, p95 standing 0 m) |

Full day with tolerances-6c passed PR before merging main (Codex, 2026-11-05). After the merger: Linux (GCC) and Mac, e2e `load_rewind` on Ryzen — 4 checks, 0 failures. Downloading the save through this path does not go.

## Open questions of the next step

 1–2 issues closed [summarily #963](#bottom-line-one-floor-check-at-start-963).

1. What share initial/TA fix not only coincide NPC/WPbut the entry position shape and collision generation? Two expensive passes are measured, not the proven percentage of overused answers.
2. Which startup readings will require accurate materialization of distant NPC, and whether the existing logical-body/read-barrier binding is sufficient for a new kind of deferral?
3. What is the minimum `HitZones::fit` unchangeable key that saves the result when you change body/head/armor/skeleton?  Mdl tuples repeats – evidence of capability, not ready cache specification.
4. What's the current one warm load on Mac after census/pipeline/MSL-Caches and which of the proposed options is really needed for ≤4 with? This PR does not measure Mac runtime and does not promise to achieve the goal.
