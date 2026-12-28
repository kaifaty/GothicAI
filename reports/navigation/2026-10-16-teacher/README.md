#  Detour teacher and native break transitions

2026-10-16, phase 2 [navigation](../../../docs/navigation.md).

 90 with a teacher with a regular performer (CV=0) got into **154/204 pair (75,49%)**s `npc_character_virtual=1` - **158/204 (77,45%)**. Upper Quarter: **14/34 (41,18%)** and **15/34 (44,12%)**, respectively.  90% thresholds in general, 75% in the Upper Quarter and no more 13,24 stuck on 100 moves received; after two approaches, the setting is stopped.

Additional repetition 33 floundering CV=0 with  240 limit with **23 succession** return: composite total of **177/204 (86,76%)**, Upper Quarter **26/34 (76,47%)**. There were 23 cases with no path or progress and 4 moves still moving near the limit; the general 90% threshold is not reached.

All 34 of the initial gap processed.  733 Native Attempts Made **99 directed links: 65 jump, 16 climb, 18 drop**. Coverage of the remaining requests 2grew **3368 → 3384 from 3402 (99,00% → 99,47%)**; both-way **3381/3402 (99,38%)**.

## Staging and boundaries

 [same 204 pair](../2026-10-16-navmesh/raw/pairs.jsonl) is used exactly, without repeat sampling: 34 to market, harbor, Onar and Lobart farms, port streets and Upper Quarter. Each pair starts with a `reset` saved world, seed 7, 10:00. NPC — `BAU_954_MALETH`;  90 000 limit for ms simulation; success: the distance of the legs to `goal.groundPos` is strictly less than 100 cm in 3D. Hero immovable 5 m postZ from start, like in 2.

Mode of normal movement – `WM_Walk`, including on the backup track. During the native jump, climb or jump is included `WM_Run`; step back. `movable_vobs=0` preset. The rest of NPC live according to normal routines; full and simplified AI are changed in the standard distance to the hero.

The code lives in [NavBench](../../../Jivat/common/navbench.cpp), [NavTransitions](../../../Jivat/common/navtransitions.cpp) and [NavMesh](../../../Jivat/common/physics/navmesh.cpp). Teams are only available in `gothic-body-runner`. The integration of the grid into the game, bridge, server, eye and physics performers has not changed.

## Teacher and constants

The teacher gives `Npc::goToPosition` for the angles of the Detour path and promotes the index only after the actual achievement of the index. The watchman measures the rest of the path: distance to the current angle plus the length of the remaining segments. Spare stroke – the standard `aiGoToPoint` to the nearest associated point Waynet to the target, then a new gasket on the grid from the actual position.

| constant | Outcome value |
|---|---|
| Achieving a corner | XZ ≤20 cm and difference Y ≤100 cm |
| Considered improvement of the track balance | strictly greater than 20 cm |
| Watchman without progress | 3000 ms |
| Watchman's relays | maximum 2 |
| Backup move Waynet | maximum 1; up to 65 000 ms and with 3000 ms watchman to current waypoint |
| End of spare run | pre-selected waypoint <150 cm; the line and `go2` are over; or the limit/guardian has been triggered |
| Long-track budget review | reference length >85 cm/s x limit ×0,85; A backup path is selected if the assessment Waynet + net tail <0,8 reference length |
| Approach to the beginning link | ≤20 cm in 3D, body on support |
| Preferential time of native transition | 6000 ms until the guard is reopened |
| Landing link | ≤60 cm in 3D, stable support 300 ms, local ground path ≤1,5 m and snap start ≤25 cm; without link |
| Damage during link | snap-back; this is not considered a successful example |

85 sm/s is used only for budgeting, NPC speed does not change. The limit of two relays refers to the watchman: the initial gasket and one mandatory gasket after Waynet go separately. The progress of the spare run is measured to `currentWayPoint()->groundPos`, not to the final waypoint of the whole turn.

For the final 204 pairs of spare move used 23 once CV=0 and 19 at CV=1; the scaling of the 45 and 45. After the limits of the third method are exhausted or there is no hidden repetition of the pair.

### Two approaches

First option: radius of angle 45 cm, spare power up to 25 s, without early assessment of the route budget; preset from 100 links, before fixing the climb assignment at edges of the same height. After **82 the pair had 60 successes and 31 stuck**. Even the success of all the other couples would have been **182/204 (89,22%)**; the minimum of the full set was already **15,20/100**. Run stopped, [82 records saved](raw/trials-v1.jsonl); code variant — `217c5c3e`.

The second option is the constants above: the angle of 20 cm, spare power to 65 with its own watchman, the choice of a short Waynet before the start of a deliberately long bypass. Native preparation corrected: climb is tested in each candidate regardless of the difference in height of his ends. After a full trial 34 the gaps are recorded in the final 99 links and both full columns are executed 204 steam single-set; code — `91b91cfb`. There is no further adjustment after this result.

## Revenue and Stuck for 90 s

Base - [bare-corner 2](../2026-10-16-navmesh/raw/trials-with-stuck.jsonl), only `mode=mesh` with pair number.

| Place | Naked corners 2 | Teacher, CV=0 | Teacher, CV=1 |
|---|---:|---:|---:|
| Market | 22/34 (64,71%) | 22/34 (64,71%) | 22/34 (64,71%) |
| harbor | 29/34 (85,29%) | 28/34 (82,35%) | 30/34 (88,24%) |
| Onara Farm | 29/34 (85,29%) | 31/34 (91,18%) | 30/34 (88,24%) |
| Lobart Farm | 30/34 (88,24%) | 28/34 (82,35%) | 29/34 (85,29%) |
| Port streets | 31/34 (91,18%) | 31/34 (91,18%) | 32/34 (94,12%) |
| Upper quarter | 14/34 (41,18%) | 14/34 (41,18%) | 15/34 (44,12%) |
| **Totally** | 155/204 (75,98%) | 154/204 (75,49%) | 158/204 (77,45%) |

Episodes `JIVAT_STUCK_LOG` and number of moves on 100:

| Place | Naked corners 2 | Teacher, CV=0 | Teacher, CV=1 |
|---|---:|---:|---:|
| Market | 7 (20,59/100) | 13 (38,24/100) | 15 (44,12/100) |
| harbor | 2 (5,88/100) | 4 (11,76/100) | 2 (5,88/100) |
| Onara Farm | 5 (14,71/100) | 8 (23,53/100) | 8 (23,53/100) |
| Lobart Farm | 8 (23,53/100) | 14 (41,18/100) | 13 (38,24/100) |
| Port streets | 2 (5,88/100) | 2 (5,88/100) | 2 (5,88/100) |
| Upper quarter | 3 (8,82/100) | 3 (8,82/100) | 1 (2,94/100) |
| **Totally** | 27 (13,24/100) | 44 (21,57/100) | 41 (20,10/100) |

Credit limits: minimum **184/204**, minimum **26/34**, maximum in the Upper Quarter **27 episodes on the 204 move**. CV=0 received 154, 14 and 44; CV=1 — 158, 15 and 41. Both options have not passed the thresholds.

The meter is taken only for Malet and the corresponding `sample`including unfinished episodes at the end of the turn, according to the same procedure as in 2. This is not the full count of all fixed bodies: the standard detector needs an active target of motion.  `goToPosition` denial or stop without `go2` may not give an episode.

### What does a column mean CV=1

Both columns match world, seed, pairs, links and profile Recast. It just changes `npc_character_virtual`. The state flag includes a virtual controller in a person within 20 m of the hero, turns off beyond 22 m; hero doesn't follow NPC. So it's a validation of the actual flag from [phase 5 physics](../../../docs/physics.md), not a forced use of CV on the entire route.

`characterVirtualActive()` was the true **189023  328850 frames (57,48%)** in the column CV=1; in CV=0 — 0 staff. The share of `AiNormal` — 72,99% and 72,97%, respectively. Compared to CV=0 the flag gave success instead of failure in pairs **45, 53, 59, 87, 131, 157, 189**; reversed **36, 70, 83**. These data alone do not prove the suitability of a general teacher to emulate.

## Native 34 break test

Candidates are the nearest edges of different terrestrial Detour components near the original rib. No more than 8 candidates are checked gap to 4 m over XZ and 3 m over Y, with the difference of candidates 0,75 m. The beginning is pushed inside the surface at 0,15 m. Both are assigned jump and climb; drop — if the end is lower than the start at 20 cm.

| Sample constant | Value |
|---|---|
| Preparation before action | before 2500 ms; support 400 ms |
| Admission of support and displacement from start in preparation | 20 cm |
| Native action | before 6000 ms |
| Landing | 60 sm 3D; support 300 ms; land tail ≤1,5 m, snap ≤25 cm |
| Recovery after an attempt | before 4000 ms; otherwise the remaining series will not be completed |
| radius Detour link | 0,6 m; each link directional |

Jump successful `tryJump` with `Anim::Jump` and actually observed jump with a breakaway or lift >10 cm. Climb requires the result of a staff request for lift, successful `startClimb` observed `BS_CLIMB` upwardly >15 cm. Drop requires observed flight and reduction >20 cm. Simply moving between ends is not enough.

Each original rib gets a fresh world;  HP NPC series is not restored. Isa 733 record one-way HP after trying no more than the original. All of them **99 accepted** accomplished `hp_before == hp_min == hp_after`The action has really begun and the body is on the back. **634 try-out**, including **27 with damage during movement and 6 in preparation**.

| Type | Adopted by directed links |
|---|---:|
| Jump | 65 |
| Wake up | 16 |
| Jumping | 18 |
| **Totally** | **99** |

Links obtained in 16 groups of initial breaks. After construction, they provide a way in both directions **13 from 34** the ribs, just one for the **5**in no way, for **16**; the path sometimes passes through the link of the adjacent rib.

Isa 34 series 24 have completed all the assigned attempts 7 we did not find candidates within the specified limits 3 stopped by the condition of the body.  **733 from 800** of the assigned attempts **67 untested**: 27 in `MONASTER_AREA_04 → AREA_05`, 36 and `LIGHTHOUSE_IN_15 → IN_16` and 4  `FARM1_MILL_04 → OUT_10`. The absence of an accepted link does not prove the physical unattainability of the place.

### Construction, cache and coverage

Geometry and human profile left by [ 2](../2026-10-16-navmesh/README.md#geometry-parameters-and-cache): radius 0,0817193 m height 1,401815 m, step 0,6 m, slope 50°, voxel 0,2/0,1 m. The grid contains 1537 tiles and 48 385 polygons, including 99 off-mesh polygons. Construction - 10,606 s, geometry unloading separately 0,093 s, cache control loading - 0,085 s;  11 282 088 cache byte.

 links — **`6220e9614f8790b7`**, the same for both flags. The hash includes the coordinates of both ends, radius, type of action, direction and ID. The empty set saves the original key 2 `dbf24e265365ef39`. The transition in the extracted path clearly preserved the beginning, landing, type and ID; the teacher is the one who initiates the appropriate native action.

All **3402** of the original ribs are checked, also in the opposite direction. All previous 3368 full tracks remained complete in both directions.

| Metric | Do links | After links |
|---|---:|---:|
| from → to fine JSONL 2 | 3368/3402 (99,00%) | 3384/3402 (99,47%) |
| to → from | 3368/3402 (99,00%) | 3383/3402 (99,44%) |
| Both directions | 3368/3402 (99,00%) | 3381/3402 (99,38%) |
| At least one direction | 3368/3402 (99,00%) | 3386/3402 (99,53%) |

### Residue: 21 edge without two-way path

Arrow - available direction relative to the recording on the left; "—" it means there is no way to go both ways. These are the reasons and limits of the sample, not the proof of the impossibility of any other native route. The number of attempts is completed, the denominator is assigned.

| Rib from 2(from → to) | The way after links | Attempts | The reason for the remaining gap in this sample |
|---|:---:|---:|---|
| `NW_XARDAS_TOWER_IN1_08` → `NW_XARDAS_TOWER_IN1_09` | — | 0/0 | No candidate edges within 4 m/ 3 m; start_off_mesh |
| `NW_XARDAS_TOWER_IN1_07_B` → `NW_XARDAS_TOWER_IN1_08` | — | 0/0 | No candidate edges within 4 m/ 3 m; end_off_mesh |
| `NW_PATH_TO_MONASTERY_06` → `NW_PATH_TO_MONASTER_AREA_04` | — | 38/38 | Deviations: Action not confirmed - 5, landing not achieved - 5, climb not offered - 7, damage in action – 3, jump requires climb — 6, action rejected – 3, no support — 9 |
| `NW_PATH_TO_MONASTER_AREA_03` → `NW_PATH_TO_MONASTER_AREA_04` | — | 38/38 | Deviations: no support - 9, landing not achieved - 3, climb not offered - 5, damage in action - 5, preparation damage – 4, action rejected – 3, jump requires climb — 5, action not confirmed — 4 |
| `NW_PATH_TO_MONASTER_AREA_04` → `NW_PATH_TO_MONASTER_AREA_05` | — | 11/38 | After the previous test, the body did not return to a stable support for 4 s the; series stopped |
| `NW_PATH_TO_MONASTER_AREA_04` → `NW_PATH_TO_MONASTER_AREA_09` | — | 38/38 | Deviations: landing not achieved - 5, climb not offered - 6, no support - 12, jump requires climb — 6, action rejected – 3, damage in action – 2, action not confirmed — 4 |
| `NW_PATH_TO_MONASTER_AREA_04` → `NW_PATH_TO_MONASTER_AREA_10` | — | 38/38 | Deviations: jump requires climb — 6, action rejected – 3, action not confirmed – 6, damage in action - 4, climb not offered - 6, landing not achieved - 3, no support - 9, damage during preparation — 1 |
| `NW_CRYPT_IN_02` → `NW_CRYPT_IN_03` | — | 40/40 | Deviations: no support - 9, jump requires climb — 9, action not confirmed - 9, landing not achieved – 7, action denied – 2, climb not offered — 4 |
| `NW_LAKE_GREG_TREASURE_01` → `NW_LAKE__WATER_04` | — | 0/0 | No candidate edges within 4 m/ 3 m; disconnected |
| `NW_FOREST_PATH_66` → `NW_FOREST_PATH_67` | — | 0/0 | No candidate edges within 4 m/ 3 m; end_off_mesh |
| `NW_LIGHTHOUSE_IN_10` → `NW_LIGHTHOUSE_IN_11` | — | 0/0 | No candidate edges within 4 m/ 3 m; disconnected |
| `NW_LIGHTHOUSE_IN_11` → `NW_LIGHTHOUSE_IN_13` | — | 0/0 | No candidate edges within 4 m/ 3 m; end_off_mesh |
| `NW_LIGHTHOUSE_IN_13` → `NW_LIGHTHOUSE_IN_14` | — | 0/0 | No candidate edges within 4 m/ 3 m; start_off_mesh |
| `NW_LIGHTHOUSE_IN_15` → `NW_LIGHTHOUSE_IN_16` | — | 4/40 | After the deflected fall, NPC lies; remaining actions not implemented |
| `NW_FARM1_MILL_04` → `NW_FARM1_OUT_10` | → | 29/33 | After the previous test, the body did not return to a stable support for 4 s the; series stopped |
| `NW_FARM1_OUT_07` → `NW_FARM1_OUT_10` | → | 33/33 | Unilateral Roads through Neighboring links. Deviations: jump requires climb — 13, action not confirmed – 9, damage in action – 4, no support — 7 |
| `NW_FARM1_OUT_10` → `NW_FARM1_OUT_15` | ← | 33/33 | Adopted jump: 1; no bilateral connection is obtained. Deviations: jump requires climb — 12, action not confirmed – 11, climb not offered - 1, damage in action - 2, damage in preparation - 1, no support — 5 |
| `NW_CITY_HABOUR_SHIP_01` → `NW_CITY_PIRATESCAMP_01` | — | 10/10 | Deviations: no support — 10 |
| `NW_CITY_MERCHANT_PATCH_45_B` → `NW_CITY_MERCHANT_PATCH_45_C` | ← | 35/35 | Unilateral Roads through Neighboring links. Deviations: jump requires climb — 13, action not confirmed – 9, landing not achieved – 4, no support — 9 |
| `NW_CITY_MERCHANT_PATCH_45` → `NW_CITY_MERCHANT_PATCH_45_B` | → | 35/35 | Adopted climb: 1; no bilateral connection is obtained. Deviations: jump requires climb — 13, landing not achieved – 3, action not confirmed – 9, no support — 9 |
| `NW_CITY_KANAL_07` → `NW_CITY_KANAL_08` | — | 34/34 | Deviations: jump requires climb — 9, action not confirmed – 6, no support – 6, landing not achieved – 3, climb not offered – 4, damage in action — 6 |

## Why didn't you get there

| Observation in an unsuccessful course | CV=0 | CV=1 |
|---|---:|---:|
| No way Detour | 4 | 4 |
| The height tolerance of the angle is not met | 0 | 1 |
| No progress; ray-sniff | 4 | 4 |
| No progress; cause not established | 9 | 3 |
| Moved to the time limit | 33 | 34 |
| Damage during the transition | 0 | 0 |

Classification is based on the actual positions of the last **≤10 with** "No progress" means the path of the body ≤50 c. outside the window or, with the next point unchanged, improving the distance to it <20 cm. If XZ is at an angle of ≤20 cm ? |Y| >100 see separately marked the unfulfilled tolerance of the angle. Near-range interference is one of three rays up to 75 cm long at the lower, middle and upper levels of the capsule towards the next point; this is a picture at the end, not the name of a particular game object. `MovableVob` — category of subject, with `movable_vobs=0` its form in this experience is static.

The word `body_blocked` in the original `failure` field may remain after the earlier alert of the watchman, even if NPC then went back again. So it wasn't used as a ready-made diagnosis. "Moving to the limit" means the movement observed, not proof of optimal bypass or speed sufficiency; it could take some time to recover.

In the exact position of the target, the standing capsule crosses the collision in **4 slip-up CV=0 and 4 CV=1** (among all moves - 4 and the scoring of the scoring 4). These lines are indicated in the table below. These are the `FP_CITY_WEAPON_03`, `FP_CITY_WEAPON_05` and `FP_STAND_CITY_12`. The test refers to the exact goal, not the entire meter area of success: the physical unattainability of the entire area is not established. The absence of a Detour path is also not equivalent to physical unattainability.

The **82, CV=1** pair shows a mismatch between projection and achievement: legs `(64246,22; 2322,98; −16498,94)` cm, angle `(64246,21; 2436,07; −16498,92)` cm - almost the same XZ, but at 1,13 m above. Staffed [`isClose` for GT_Point](../../../Jivat/common/game/movealgo.cpp#L1131) admittance XZ <1 free-of-limit Y, the teacher requires |Y| ≤100 see, therefore, the angle index is not advancing.

There are **9 / 3** stops without a cause. For example, **pair 45, CV=0**: legs `(1423; −186; −1010)` cm, next angle `(1381; −176; −1129)` cm, XZ 1,26 m; all 2700 frames - `AiNormal`, short rays were not detected. Sources do not confirm the standard tolerance of 1–1,3 m for `goToPosition`: there is 20 cm; increased tolerances are applicable to Waynet. The exact state of the animation and the reason for the stop in this measurement are not recorded, so a specific emphasis in geometry is not attributed to this case.

## Aiming review: spinning or long round

The original **171, 175, 188, 190 and 198, CV=0** trajectories were tested in the same image `91b91cfb`. **The spinning around the corner was not confirmed.** All of them **396 adjacent intervals with an unchanged angle** distance to it decreases; there is no single step with the course from the angle direction (error more than the one in the direction 90°). The switches are forward only, there are no relays and Waynet fallback in these five moves.

Pictures recorded once per second; endpoint in 90 000 ms is taken from `trial.json`. Course - direction of movement between neighboring positions: `atan2(dx, dz)`, 0° along +Z, 90° along the +X. The path of the body in the tables is the length broken from these pictures; frame-frame integral of displacements not recorded. The hull turn in the old log is not recorded. The course error is compared to the direction to the current angle only for intervals where the angle has not changed and the displacement over XZ is not less than 5 cm.

| Pair | Goal | The starting path, m | Passed 90 s, m | Switching the angle | Last 9,967 s: path/shift, m | Course error: median / P95 |
|---:|---|---:|---:|---:|---:|---:|
| 171 | `FP_STAND_VATRAS_02` | 137,44 | 73,61 | 11 (0→11) | 8,42 / 8,41 | 1,54° / 4,90° |
| 175 | `FP_STAND_WEAPON_02` | 193,60 | 74,15 | 8 (0→8) | 8,39 / 8,39 | 1,47° / 2,81° |
| 188 | `FP_STAND_VATRAS_05` | 80,64 | 74,69 | 12 (0→12) | 8,51 / 7,90 | 1,51° / 2,88° |
| 190 | `FP_STAND_VATRAS_02` | 125,58 | 73,85 | 11 (0→11) | 8,28 / 8,18 | 1,47° / 2,77° |
| 198 | `FP_STAND_GIRION` | 79,00 | 72,48 | 12 (0→12) | 7,94 / 7,91 | 1,50° / 13,07° |

Longest segments with the same angle:

| Pair | Corner | Time, with | Distance to the corner, m | Range of course of movement |
|---:|---:|---:|---:|---:|
| 171 | 11 | 64,033–90,000 | 22,47 → 0,63 | -158,58°…-146,02° |
| 175 | 7 | 63,033–89,033 | 22,68 → 0,83 | -152,17°…-146,91° |
| 188 | 12 | 75,033–90,000 | 18,67 → 6,75 | -5,04°…57,57° |
| 190 | 8 | 50,033–76,033 | 22,32 → 0,38 | -152,08°…-146,84° |
| 198 | 3 | 11,033–45,033 | 29,16 → 0,60 | -175,88°…-158,11° |

Distance to **current** angle at end of turn, recording `индекс: метры`:

| Time, with | 171 | 175 | 188 | 190 | 198 |
|---:|---:|---:|---:|---:|---:|
| 80,033 | 11: 9,04 | 7: 8,48 | 12: 14,50 | 9: 2,10 | 11: 7,06 |
| 81,033 | 11: 8,23 | 7: 7,61 | 12: 13,65 | 9: 1,18 | 11: 6,40 |
| 82,033 | 11: 7,37 | 7: 6,78 | 12: 12,74 | 9: 0,33 | 11: 5,55 |
| 83,033 | 11: 6,49 | 7: 5,97 | 12: 11,87 | 10: 3,26 | 11: 4,75 |
| 84,033 | 11: 5,64 | 7: 5,10 | 12: 11,04 | 10: 2,44 | 11: 3,90 |
| 85,033 | 11: 4,84 | 7: 4,22 | 12: 10,24 | 10: 1,61 | 11: 2,98 |
| 86,033 | 11: 3,99 | 7: 3,38 | 12: 9,36 | 10: 0,70 | 11: 2,07 |
| 87,033 | 11: 3,10 | 7: 2,58 | 12: 8,49 | 11: 6,34 | 11: 1,22 |
| 88,033 | 11: 2,25 | 7: 1,71 | 12: 7,65 | 11: 5,62 | 11: 0,40 |
| 89,033 | 11: 1,44 | 7: 0,83 | 12: 7,09 | 11: 4,73 | 12: 1,02 |
| 90,000 | 11: 0,63 | 8: 5,21 | 12: 6,75 | 11: 3,91 | 12: 0,44 |

 **FP_STAND_VATRAS_05 (188)** has over the past 9,967 with 8,51 m, and the distance to the same angle 12 has decreased **14,50 → 6,75 m**. It's getting closer to a far point, not around it. Coupled **175** angle 7 switched 8 between 89,033 and 90,000 c this means that the distance in the last image has increased from 0,83 to 5,21 m. In the **190** pair over the last 10 c, the angles of 9 were consistently passed and 10;  **198** has changed its angle to 11  12.

The guard is already using **foot-stool**, not the distance traveled by the body: `remaining = distance(position, current_corner) + sum(length(remaining_segments))`. The timer is reset only when the `bestRemaining` record improves more than on 20 cm. A constant radius circle and a return to a previous distance are not considered progress. See also. [remaining](../../../Jivat/common/navbench.cpp#L101) and [record-check](../../../Jivat/common/navbench.cpp#L415). After exhausting two relays and one fallback, the watchman continues to mark `body_blocked` to the total limit; in five of the five-way checks, no recovery has been achieved.

The condition for the proposed revision of the maintenance was not confirmed. Radius 50 cm and the corner counting on the projection were not added; the new 204 pair run has not started. The teacher's score at the 90 limit — **154/204, Upper quarter 14/34**; the usual step for 90 with did not have time to pass the existing rounds of these five pairs. Full time series, initial coordinates, course and aggregate numbers are stored in [corner-review.jsonl](raw/corner-review.jsonl).

## Repeat 33 pairs with a 240 limit with, CV=0

Repeated **only 33 of initial failure with `diagnostic.kind=moving_at_limit`**, each again from the same fresh save, seed 7, 10:00Step, step CV=0, `movable_vobs=0`,  99 links set and success closer to 1 m. Only the limit has been changed: **90 000 → 240 000 ms**. The code was not changed or reassembled: the previous binary was used `91b91cfb`; SHA256 binary and links coincided with `settings` of the initial run.

**23  33 's got it** for **90,533–235,400 with**. Composite result for the initial 204 pairs - **154 + 23 = 177/204 (86,76%)**, in the Upper Quarter — **14 + 12 = 26/34 (76,47%)**. Upper Quarter threshold met, overall 90% threshold not met. This is the sum of previous successes per 90 c and successful repeats of selected 33 pairs; the rest of the 17 failures were not restarted.

All 33 repeats have the data of the first 90 s **they are exactly the same in 2970 second-by-second images** with the original tracks: time, position, current angle, next point and fallback. The original lengths of Detour also matched. The threshold of early choice Waynet in the code depends on the limit and has grown from 65,025 to 173,4 m, but in these pairs the route to the previous limit has not changed from this to the previous limit.

| Place | Success in 90 s, CV=0 | Additionally, at 240 s | Composite outcome |
|---|---:|---:|---:|
| Market | 22/34 | +7 | 29/34 (85,29%) |
| harbor | 28/34 | +2 | 30/34 (88,24%) |
| Onara Farm | 31/34 | +1 | 32/34 (94,12%) |
| Lobart Farm | 28/34 | +1 | 29/34 (85,29%) |
| Port streets | 31/34 | +0 | 31/34 (91,18%) |
| Upper quarter | 14/34 | +12 | 26/34 (76,47%) |
| **Totally** | **154/204** | **+23** | **177/204 (86,76%)** |

The length in the following table is **baseline Detour** (`initial_path_length_cm`), not actually traveled by the body length. The length after the last relay (`path_length_cm`) is also stored in the [JSONL](raw/long-limit.jsonl). For failure, time means the limit has been exhausted; the diagnosis is based on the same last window ≤10 s, which is higher.

| Pair | Reached/cause of failure | Time, with | The reference path Detour, m |
|---:|---|---:|---:|
| 0 | No; still moving | 240,000 | 193,89 |
| 2 | No; reason for stopping not established | 240,000 | 153,93 |
| 9 | Yes | 157,900 | 128,77 |
| 18 | Yes | 168,100 | 137,48 |
| 20 | Yes | 134,600 | 110,30 |
| 22 | Yes | 117,333 | 95,02 |
| 25 | Yes | 119,367 | 97,96 |
| 29 | Yes | 106,400 | 63,93 |
| 33 | Yes | 154,567 | 126,01 |
| 34 | Yes | 105,667 | 85,87 |
| 40 | No; nuisance | 240,000 | 230,34 |
| 42 | No; nuisance | 240,000 | 262,06 |
| 53 | Yes | 93,767 | 60,42 |
| 87 | Yes | 98,000 | 66,63 |
| 134 | Yes | 90,533 | 32,89 |
| 164 | No; reason for stopping not established | 240,000 | 161,11 |
| 171 | Yes | 165,033 | 137,44 |
| 172 | No; still moving | 240,000 | 258,65 |
| 173 | Yes | 190,567 | 158,36 |
| 175 | Yes | 232,433 | 193,60 |
| 178 | No; still moving | 240,000 | 208,07 |
| 179 | No; reason for stopping not established | 240,000 | 67,27 |
| 181 | Yes | 125,900 | 103,07 |
| 183 | Yes | 235,400 | 196,21 |
| 185 | Yes | 183,767 | 152,55 |
| 187 | No; nuisance | 240,000 | 143,11 |
| 188 | Yes | 96,833 | 80,64 |
| 190 | Yes | 151,400 | 125,58 |
| 191 | No; still moving | 240,000 | 263,52 |
| 192 | Yes | 136,967 | 113,88 |
| 197 | Yes | 121,833 | 101,11 |
| 198 | Yes | 96,900 | 79,00 |
| 201 | Yes | 233,133 | 194,30 |

from the former 33 "moving to the limit" **6 later stopped**: **40, 42, 187** - A short beam met `MovableVob` (category 3; in production, his form is static); **2, 164, 179** — cause not established.  2 and 179 have passed 2,76 and 3,08 m in the last window, but the distance to the same angle has not improved;  164 has no displacement. Therefore, the initial category did not always mean only a lack of time.

** 27 's left to fail**, and one of them is **23 — no way or no progress** **4 — time-limit**:

| Reason after repeat | Number | Couples |
|---|---:|---|
| No way Detour | 4 | 17, 114, 140, 177 |
| No progress; near-jamming | 7 | 7, 21, 40, 42, 76, 128, 187 |
| No progress; cause not established | 12 | 2, 45, 59, 82, 119, 127, 131, 157, 164, 179, 189, 199 |
| Continued to move to 240 s | 4 | 0, 172, 178, 191 |

The last four moves are not considered a proven unattainable: they passed the last window 7,58–8,33 m.  33 replays recorded 19 episodes `JIVAT_STUCK_LOG`; this is the number for the selected difficult subsample, not the frequency for all 204 moves. No damage recorded at crossings. CV=1 not measured again.

## All unsuccessful moves for 90 s

Couple numbers from zero, like in `run.sh`. The coordinates in the table are rounded to centimeters; the exact values are in JSONL. For moving moves, the coordinates are omitted here for compactness, in the raw records saved. "target capsule" - the intersection in the exact position of the target.

| CV | Pair | Goal | Reason | Walking out the window, m | Up to the next angle: XZ / Y, m | Legs → next corner, see | Nearby interference, see para | Target capsule |
|---:|---:|---|---|---:|---:|---|---|---|
| 0 | 0 | `FP_SWEEP_CITY_OV_03` | Moved to the time limit | 8,57 | 13,77 / 0,10 | — | not found | — |
| 0 | 2 | `FP_ITEM_OV_02` | Moved to the time limit | 7,87 | 20,15 / 0,04 | — | not found | — |
| 0 | 7 | `FP_ITEM_HERB_08` | No progress; ray-sniff | 0,00 | 0,47 / 0,04 | (9896; 270; 6283) → (9861; 274; 6251) | MovableVob (9891; 356; 6278) | — |
| 0 | 9 | `FP_STAND_WATCH_02` | Moved to the time limit | 8,38 | 4,20 / -1,36 | — | not found | — |
| 0 | 17 | `FP_ROAM_CITY_TO_FOREST_15` | No way Detour / disconnected | 0,00 | 26,80 / 2,19 | (9059; 270; 6850) → (9211; 489; 9526) | not found | — |
| 0 | 18 | `FP_SMALLTALK_CITY_37` | Moved to the time limit | 8,32 | 2,02 / 0,86 | — | not found | — |
| 0 | 20 | `FP_PICK_CITY_02` | Moved to the time limit | 8,33 | 4,06 / -1,33 | — | not found | — |
| 0 | 21 | `FP_CITY_WEAPON_05` | No progress; ray-sniff | 0,00 | 0,56 / 0,04 | (7758; 270; -1185) → (7761; 274; -1129) | MovableVob (7758; 356; -1177) | yes |
| 0 | 22 | `FP_STAND_RAUL` | Moved to the time limit | 8,09 | 20,27 / 0,04 | — | not found | — |
| 0 | 25 | `FP_ROAM_CITY_SHEEP_04` | Moved to the time limit | 8,56 | 4,95 / -0,85 | — | not found | — |
| 0 | 29 | `FP_ROAM_CITY_TO_FOREST_06` | Moved to the time limit | 3,24 | 4,67 / 0,05 | — | not found | — |
| 0 | 33 | `FP_STAND_WATCH_03` | Moved to the time limit | 8,36 | 4,15 / -1,35 | — | not found | — |
| 0 | 34 | `FP_STAND_EATING_01` | Moved to the time limit | 8,16 | 0,34 / 0,11 | — | not found | — |
| 0 | 40 | `FP_ROAM_KANAL_RATTEN_08` | Moved to the time limit | 8,55 | 8,01 / -3,24 | — | not found | — |
| 0 | 42 | `FP_ROAM_KANAL_RATTEN_08` | Moved to the time limit | 8,40 | 6,43 / 0,04 | — | not found | — |
| 0 | 45 | `FP_PICK_CITY_02` | No progress; cause not established | 0,00 | 1,26 / 0,10 | (1423; -186; -1010) → (1381; -176; -1129) | not found | — |
| 0 | 53 | `FP_PICK_CITY_02` | Moved to the time limit | 8,20 | 4,16 / 0,00 | — | not found | — |
| 0 | 59 | `FP_STAND_CITY_31` | No progress; cause not established | 0,00 | 1,27 / 0,10 | (1427; -186; -1010) → (1381; -176; -1129) | not found | — |
| 0 | 76 | `FP_STAND_NW_BIGFARM_HOUSE_UP2_01` | No progress; ray-sniff | 2,00 | 0,93 / 2,59 | (75032; 3265; -11381) → (75121; 3524; -11409) | world (75053; 3350; -11387) | — |
| 0 | 82 | `FP_ROAM_NW_BIGFARM_FELDREUBER16` | No progress; cause not established | 0,00 | 13,30 / 1,75 | (64454; 2329; -16496) → (64541; 2504; -15169) | not found | — |
| 0 | 87 | `FP_SMALLTALK_NW_BIGFARM_KITCHEN_04` | Moved to the time limit | 8,28 | 3,87 / -0,01 | — | not found | — |
| 0 | 114 | `FP_ROAM_NW_FARM1_MILL_01_06` | No way Detour / disconnected | 0,00 | 8,11 / 0,15 | (17686; 1982; -13297) → (16894; 1997; -13473) | not found | — |
| 0 | 119 | `FP_PICK_FARM1_FIELD_06_05` | No progress; cause not established | 0,00 | 12,39 / 2,72 | (10846; 1129; -12251) → (12044; 1402; -11934) | not found | — |
| 0 | 127 | `FP_ROAM_NW_FARM1_CITYWALL_RIGHT_04_04` | No progress; cause not established | 0,00 | 0,60 / -0,54 | (10816; 1158; -12206) → (10761; 1104; -12229) | not found | — |
| 0 | 128 | `FP_ROAM_NW_FARM1_PATH_SPAWN_06_07` | No progress; ray-sniff | 0,00 | 2,67 / 1,22 | (8980; 1243; -15469) → (9224; 1365; -15360) | world (9047; 1329; -15439) | — |
| 0 | 131 | `FP_ROAM_FARM1_SHEEP_09` | No progress; cause not established | 0,00 | 28,25 / -0,72 | (17014; 1766; -15171) → (14241; 1694; -15709) | not found | — |
| 0 | 134 | `FP_PICK_FARM1_FIELD_06_04` | Moved to the time limit | 8,43 | 2,19 / -0,12 | — | not found | — |
| 0 | 140 | `FP_STAND_CITY_12` | No way Detour / disconnected | 0,00 | 5,43 / -0,00 | (7644; 270; -3160) → (8094; 270; -3463) | not found | yes |
| 0 | 157 | `FP_STAND_CITY_CAULDRON_01` | No progress; cause not established | 0,00 | 20,29 / 0,11 | (4308; -116; -6916) → (4401; -106; -4889) | not found | — |
| 0 | 164 | `FP_ROAM_FARM1_FORREST_SNAPPER_02` | Moved to the time limit | 8,39 | 2,17 / 0,04 | — | not found | — |
| 0 | 171 | `FP_STAND_VATRAS_02` | Moved to the time limit | 8,42 | 0,62 / 0,04 | — | not found | — |
| 0 | 172 | `FP_STAND_GUARDING_RAMIREZ` | Moved to the time limit | 8,35 | 4,78 / -1,70 | — | not found | — |
| 0 | 173 | `FP_STAND_CITYKNEIPE_OUT` | Moved to the time limit | 8,27 | 4,51 / -1,60 | — | not found | — |
| 0 | 175 | `FP_STAND_WEAPON_02` | Moved to the time limit | 8,39 | 4,91 / -1,76 | — | not found | — |
| 0 | 177 | `FP_STAND_CITY_12` | No way Detour / disconnected | 0,00 | 7,02 / -0,00 | (7730; 270; -4063) → (8094; 270; -3463) | not found | yes |
| 0 | 178 | `FP_CITY_WEAPON_03` | Moved to the time limit | 8,43 | 3,51 / 0,04 | — | not found | yes |
| 0 | 179 | `FP_ITEM_OV_02` | Moved to the time limit | 4,31 | 0,78 / 0,83 | — | not found | — |
| 0 | 181 | `FP_SIT_CAMPFIRE_OV_03` | Moved to the time limit | 7,93 | 31,37 / -1,38 | — | not found | — |
| 0 | 183 | `FP_STAND_WEAPON_03` | Moved to the time limit | 8,50 | 5,52 / 0,04 | — | not found | — |
| 0 | 185 | `FP_SMALLTALK_CITYKNEIPE_02` | Moved to the time limit | 8,51 | 3,22 / 0,04 | — | not found | — |
| 0 | 187 | `FP_SIT_CAMPFIRE_JOE` | Moved to the time limit | 8,43 | 0,58 / 0,04 | — | not found | — |
| 0 | 188 | `FP_STAND_VATRAS_05` | Moved to the time limit | 8,51 | 6,75 / 0,13 | — | not found | — |
| 0 | 189 | `FP_SMALLTALK_CITY_36` | No progress; cause not established | 0,00 | 6,81 / -0,63 | (12119; 972; 1816) → (12800; 909; 1815) | not found | — |
| 0 | 190 | `FP_STAND_VATRAS_02` | Moved to the time limit | 8,28 | 3,91 / 0,04 | — | not found | — |
| 0 | 191 | `FP_ROAM_NW_CITY_TO_FOREST_04_01` | Moved to the time limit | 8,51 | 6,48 / 0,04 | — | not found | — |
| 0 | 192 | `FP_STAND_VATRAS_05` | Moved to the time limit | 8,42 | 9,69 / 0,04 | — | not found | — |
| 0 | 197 | `FP_ITEM_GAERTNER_04` | Moved to the time limit | 8,23 | 19,84 / 0,14 | — | not found | — |
| 0 | 198 | `FP_STAND_GIRION` | Moved to the time limit | 7,94 | 0,40 / 0,18 | — | not found | — |
| 0 | 199 | `FP_ITEM_OV_02` | No progress; cause not established | 3,04 | 0,84 / 0,85 | (10987; 1301; 1075) → (11022; 1386; 999) | not found | — |
| 0 | 201 | `FP_STAND_HAKON` | Moved to the time limit | 8,51 | 5,38 / 0,04 | — | not found | — |
| 1 | 0 | `FP_SWEEP_CITY_OV_03` | Moved to the time limit | 8,46 | 13,17 / 0,10 | — | not found | — |
| 1 | 2 | `FP_ITEM_OV_02` | Moved to the time limit | 8,48 | 22,08 / 0,04 | — | not found | — |
| 1 | 7 | `FP_ITEM_HERB_08` | No progress; ray-sniff | 2,18 | 0,55 / 0,04 | (9890; 270; 6297) → (9861; 274; 6251) | MovableVob (9885; 356; 6288) | — |
| 1 | 9 | `FP_STAND_WATCH_02` | Moved to the time limit | 8,32 | 4,00 / -1,32 | — | not found | — |
| 1 | 17 | `FP_ROAM_CITY_TO_FOREST_15` | No way Detour / disconnected | 0,00 | 26,97 / 2,19 | (9079; 270; 6832) → (9211; 489; 9526) | not found | — |
| 1 | 18 | `FP_SMALLTALK_CITY_37` | Moved to the time limit | 8,31 | 2,03 / 0,87 | — | not found | — |
| 1 | 20 | `FP_PICK_CITY_02` | Moved to the time limit | 8,33 | 3,82 / -1,27 | — | not found | — |
| 1 | 21 | `FP_CITY_WEAPON_05` | No progress; ray-sniff | 0,00 | 0,55 / 0,04 | (7759; 270; -1184) → (7761; 274; -1129) | MovableVob (7759; 356; -1177) | yes |
| 1 | 22 | `FP_STAND_RAUL` | Moved to the time limit | 8,12 | 20,43 / 0,04 | — | not found | — |
| 1 | 25 | `FP_ROAM_CITY_SHEEP_04` | Moved to the time limit | 8,57 | 4,95 / -0,86 | — | not found | — |
| 1 | 29 | `FP_ROAM_CITY_TO_FOREST_06` | Moved to the time limit | 8,17 | 1,31 / 0,11 | — | not found | — |
| 1 | 33 | `FP_STAND_WATCH_03` | Moved to the time limit | 8,31 | 3,98 / -1,31 | — | not found | — |
| 1 | 34 | `FP_STAND_EATING_01` | Moved to the time limit | 7,87 | 6,80 / 0,15 | — | not found | — |
| 1 | 36 | `FP_SMALLTALK_PECK_02` | Moved to the time limit | 7,78 | 0,52 / 0,07 | — | not found | — |
| 1 | 40 | `FP_ROAM_KANAL_RATTEN_08` | Moved to the time limit | 8,50 | 8,28 / -3,37 | — | not found | — |
| 1 | 42 | `FP_ROAM_KANAL_RATTEN_08` | Moved to the time limit | 8,11 | 10,73 / 0,04 | — | not found | — |
| 1 | 70 | `FP_SMALLTALK_NW_BIGFARM_SMITH_02` | Moved to the time limit | 9,07 | 5,62 / -0,26 | — | not found | — |
| 1 | 76 | `FP_STAND_NW_BIGFARM_HOUSE_UP2_01` | No progress; ray-sniff | 3,44 | 1,16 / 2,59 | (75039; 3265; -11328) → (75121; 3524; -11409) | world (75049; 3350; -11338) | — |
| 1 | 82 | `FP_ROAM_NW_BIGFARM_FELDREUBER16` | The height tolerance of the angle is not met | 0,00 | 0,00 / 1,13 | (64246; 2323; -16499) → (64246; 2436; -16499) | not found | — |
| 1 | 83 | `FP_STAND_BIGFARM_OUT_TORLOF` | Moved to the time limit | 9,16 | 4,78 / -0,19 | — | not found | — |
| 1 | 114 | `FP_ROAM_NW_FARM1_MILL_01_06` | No way Detour / disconnected | 0,00 | 8,15 / 0,16 | (17682; 1981; -13269) → (16894; 1997; -13473) | not found | — |
| 1 | 119 | `FP_PICK_FARM1_FIELD_06_05` | No progress; cause not established | 0,00 | 12,32 / 2,68 | (10856; 1134; -12258) → (12044; 1402; -11934) | not found | — |
| 1 | 127 | `FP_ROAM_NW_FARM1_CITYWALL_RIGHT_04_04` | No progress; cause not established | 0,00 | 0,56 / -0,53 | (10807; 1158; -12197) → (10761; 1104; -12229) | not found | — |
| 1 | 128 | `FP_ROAM_NW_FARM1_PATH_SPAWN_06_07` | No progress; ray-sniff | 0,00 | 12,94 / 4,35 | (7935; 879; -14668) → (8901; 1314; -15529) | world (7974; 964; -14702) | — |
| 1 | 134 | `FP_PICK_FARM1_FIELD_06_04` | Moved to the time limit | 8,42 | 2,19 / -0,12 | — | not found | — |
| 1 | 140 | `FP_STAND_CITY_12` | No way Detour / disconnected | 0,00 | 3,95 / -0,00 | (7703; 270; -3408) → (8094; 270; -3463) | not found | yes |
| 1 | 164 | `FP_ROAM_FARM1_FORREST_SNAPPER_02` | Moved to the time limit | 7,98 | 4,27 / 0,04 | — | not found | — |
| 1 | 171 | `FP_STAND_VATRAS_02` | Moved to the time limit | 8,40 | 0,51 / 0,04 | — | not found | — |
| 1 | 172 | `FP_STAND_GUARDING_RAMIREZ` | Moved to the time limit | 8,42 | 4,98 / -1,76 | — | not found | — |
| 1 | 173 | `FP_STAND_CITYKNEIPE_OUT` | Moved to the time limit | 8,26 | 4,46 / -1,58 | — | not found | — |
| 1 | 175 | `FP_STAND_WEAPON_02` | Moved to the time limit | 8,40 | 0,41 / 0,04 | — | not found | — |
| 1 | 177 | `FP_STAND_CITY_12` | No way Detour / disconnected | 0,00 | 7,02 / -0,00 | (7730; 270; -4063) → (8094; 270; -3463) | not found | yes |
| 1 | 178 | `FP_CITY_WEAPON_03` | Moved to the time limit | 8,42 | 2,44 / 0,04 | — | not found | yes |
| 1 | 179 | `FP_ITEM_OV_02` | Moved to the time limit | 4,08 | 0,50 / 0,01 | — | not found | — |
| 1 | 181 | `FP_SIT_CAMPFIRE_OV_03` | Moved to the time limit | 7,89 | 31,04 / -1,41 | — | not found | — |
| 1 | 183 | `FP_STAND_WEAPON_03` | Moved to the time limit | 8,51 | 4,32 / 0,04 | — | not found | — |
| 1 | 185 | `FP_SMALLTALK_CITYKNEIPE_02` | Moved to the time limit | 8,50 | 2,15 / 0,04 | — | not found | — |
| 1 | 187 | `FP_SIT_CAMPFIRE_JOE` | Moved to the time limit | 8,42 | 0,56 / 0,04 | — | not found | — |
| 1 | 188 | `FP_STAND_VATRAS_05` | Moved to the time limit | 8,37 | 6,64 / 0,13 | — | not found | — |
| 1 | 190 | `FP_STAND_VATRAS_02` | Moved to the time limit | 8,28 | 3,91 / 0,04 | — | not found | — |
| 1 | 191 | `FP_ROAM_NW_CITY_TO_FOREST_04_01` | Moved to the time limit | 8,51 | 6,49 / 0,04 | — | not found | — |
| 1 | 192 | `FP_STAND_VATRAS_05` | Moved to the time limit | 8,42 | 9,69 / 0,04 | — | not found | — |
| 1 | 197 | `FP_ITEM_GAERTNER_04` | Moved to the time limit | 8,25 | 19,90 / 0,14 | — | not found | — |
| 1 | 198 | `FP_STAND_GIRION` | Moved to the time limit | 8,03 | 0,25 / 0,17 | — | not found | — |
| 1 | 199 | `FP_ITEM_OV_02` | No progress; cause not established | 2,53 | 0,73 / 0,84 | (10989; 1302; 1064) → (11022; 1386; 999) | not found | — |
| 1 | 201 | `FP_STAND_HAKON` | Moved to the time limit | 8,50 | 4,35 / 0,04 | — | not found | — |

## Data and repetition

The entire `raw/` — **998269 byte**, smaller than 1 MB:

- [trials.jsonl](raw/trials.jsonl) — everything 408 final moves CV=0 later CV=1; all `trial.json` source fields and pair metadata, plus the derived `diagnostic` field from the last ≤10 from the trajectory.
- [trials-v1.jsonl](raw/trials-v1.jsonl) — 82 first-progress.
- [transitions.jsonl](raw/transitions.jsonl) — all 733 initial recordings of native actions, including failures and damages.
- [probes.jsonl](raw/probes.jsonl) — 34 initial results of series and constants of the sample.
- [coverage-gaps.jsonl](raw/coverage-gaps.jsonl) — both directions for all 34 initial gaps; others 3368 are consistent with [2?](../2026-10-16-navmesh/raw/coverage.jsonl).
- [accepted-links.txt](raw/accepted-links.txt) — exactly the 99 links file used by both final runs: meters, `sx sy sz ex ey ez type id`; type 1=jump, 2=climb, 3=drop, radius 0,6 m, direction start→end.
- [navmesh-stats.json](raw/navmesh-stats.json) — parameters and measurements of the final grid.
- [corner-review.jsonl](raw/corner-review.jsonl) — five full time series of the sighting review; `columns` sets the order of the `samples` fields, the last position is added from `trial.json`, the course and distance are calculated from the coordinates. All initial numbers of positions are retained.
- [long-limit.jsonl](raw/long-limit.jsonl) — 33 supplementary CV=0 limit-bound 240 000 ms: success, time initial and final length of Detour, distance to target, recovery, stuckness and derivative diagnosis. General settings are set in the repeat section; complete `trial.json`, tracks and logs saved in `~/gothic-ai/nav-teacher/teacher-long-cv0/`  Ryzen.

Only a repeating field is removed from the moves aggregates `settings`; the initial observation fields are preserved. For the diagnosis, explicitly named derivatives are added. Complete 3402 query, second-by-second trajectories and logs remained in their own folder `~/gothic-ai/nav-teacher/` on Ryzenin `coverage-final` and `teacher-final-cv0/teacher-final-cv1`. He's re-created [run.sh](run.sh).

Launching from this checkout on Ryzen, already assembled runner and initial preservation 2:

```bash
TASK="$HOME/gothic-ai/nav-teacher"
export RUNNER="$TASK/build/jivat/gothic-body-runner"
export SAVE="$HOME/gothic-ai/nav-mesh/save_slot_1.sav"
export GOTHIC_DIR="$HOME/gothic-ai/game"
export CACHE="$HOME/gothic-ai/nav-mesh/cache"
export LOCK_WAIT_SECONDS=900
RUN="$TASK/source/reports/navigation/2026-10-16-teacher/run.sh"
unset LINKS

for start in $(seq 0 2 32); do
  OUT="$TASK/repeat-probes" CV=0 "$RUN" probe "$start" 2
  sleep 3
done
export LINKS="$TASK/repeat-probes/accepted-links.txt"
OUT="$TASK/repeat-coverage" CV=0 "$RUN" coverage
for start in $(seq 0 17 187); do
  for cv in 0 1; do
    OUT="$TASK/repeat-teacher-cv$cv" CV="$cv" "$RUN" teacher "$start" 17
    sleep 3
  done
done
```

Each call keeps `~/gothic-ai/body-simulation.lock` only on its series, then releases it. All the ways of withdrawal are absolute. Ready pairs are automatically passed; mixing CV, binary, links or the original pair list in one OUT is rejected. To repeat, only the teacher can immediately set `LINKS` by the absolute path to the published `raw/accepted-links.txt`, skipping the cycle probe. If the lock is not obtained for `LOCK_WAIT_SECONDS`, the exit code 75; the uncompleted series resumes with the same challenge.

The same limit is used to repeat only the long limit `TASK`, `RUN`, `RUNNER`, `SAVE`, `GOTHIC_DIR` and `CACHE`. A temporary copy of the script changes only the limit, the choice of indices and the path to the source codes; the `run.sh` file in the repository does not change. The list is taken from the initial diagnoses, not from the result of a new repeat:

```bash
python3 - "$RUN" "$TASK/run-long-limit.sh" <<'PY_LONG'
import json
from pathlib import Path
import shlex
import sys
src, dst = map(Path, sys.argv[1:])
repo = src.resolve().parents[3]
rows = [json.loads(s) for s in (src.parent / 'raw/trials.jsonl').read_text().splitlines()]
pairs = [r['pair'] for r in rows if r['cv'] == 0 and not r['success']
         and r['diagnostic']['kind'] == 'moving_at_limit']
assert len(pairs) == 33
text = src.read_text()
changes = [
    ('NAV_TEACHER_REPO=$(cd -- "$(dirname -- "$0")/../../.." && pwd)',
     'NAV_TEACHER_REPO=' + shlex.quote(str(repo))),
    ('limit = 90000', 'limit = 240000'),
    ('for index in range(options.start, min(options.start + count, len(pairs))):',
     f'for index in {pairs}[options.start:options.start + count]:')]
for old, new in changes:
    assert text.count(old) == 1
    text = text.replace(old, new)
dst.write_text(text)
PY_LONG
export LINKS="$TASK/source/reports/navigation/2026-10-16-teacher/raw/accepted-links.txt"
for start in $(seq 0 3 30); do
  OUT="$TASK/repeat-teacher-long-cv0" CV=0 \
    bash "$TASK/run-long-limit.sh" teacher "$start" 3
  sleep 10
done
```

In this variant, `START` is the index within the selected 33 pairs; the original pair number in JSONL is retained.  75 exit code means the lock is busy: repeat the same call after release without bypassing the lock. Full tracks and new repeat logs remain in separate OUT.

## Checks

- Ryzen:  `Gothic2Notr` assembly and `gothic-body-runner`;  `check-navmesh` target passed. The contract is supplemented by jump/climb/drop-directed gap boundaries, explicit transition ends and cache invalidation when changed links.
- Ryzen: 34 the initial gap, 733 native attempts cover-up 3402 ribs in both directions 204 stroke CV=0 and 204 CV=1; only 33 pairing CV=0 limit-bound 240 c three pairs for the capture of the common lock and 10 between the series. Settings, track lengths and 2970 matching of the first 90 images with.
- Mac: one final build of `Gothic2Notr` and `gothic-body-runner`, compilation only; successfully.
- Existing Python modules have not changed in this task;  pytest and e2e did not start at the time of the task.

Assemblies and complete measurements of 204 pairs are made on the code `91b91cfb`; additional 33 repeats at 240 with the same stored binary without reassembly. In the preparation of PR, the branch is synchronized with `main` (`53c82eed`); the conflict was only in terms of navigation. Teacher code, grids, samples and raw results did not change during synchronization; assemblies and full measurements of the 204 pair after it were not repeated. In the updated `main` already has subsequent changes in physics CV ([PR #127](https://github.com/kaifaty/GothicAI/pull/127)); column CV=1 characterize `91b91cfb`Their impact in this experience is not measured.

## Conclusion

Increased limit only for 33 moving failures returned 23 success: composite **177/204 (86,76%)** returns, Upper quarter **26/34 (76,47%)**. General threshold 90% still not taken 23 without progress or progress, and 4 limit-moving 240 s Native 99 transitions have expanded connectivity, but the teacher is still suitable only for selecting proven successful examples.
