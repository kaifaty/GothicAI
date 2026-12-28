# Recast  NEWWORLD: Coverage and straight course against corners of the path

2026-10-16, phase 2 [navigation](../../../docs/navigation.md).

In 204 of the same pairs, a straight stroke was completed successfully 61 times (29,90%), a stroke on the corners Recast — 155 times (75,98%). The grid covered 3368 from the 3402 edges of the native track network (99,00%). Control Malet reached the net without getting stuck.

## Geometry, parameters and cache

Used by Recast and Detour v1.6.0, commit 6dc1667f580357e8a2154c28b7867bea7e8ad3a7, zlib; [ventor](../../../Jivat/lib/VENDORED.md). In the game, the grid is not yet built and loaded. All teams are in the test bench, [NavBench](../../../Jivat/common/navbench.cpp).

Geometry is discharged from Jolt -created bodies via DynamicWorld: the world triangles of the static landscape and static C_Object with their scale and transformations, separately C_Water. Compound shapes reveal Jolt; rendering mixes are not used. Dynamic, kinematic and living bodies are not included in the grid. In both versions, the world is fixed before loading movable_vobs=0: the initial collisional mixtures of objects remain static C_Object. The rest of NPC continues the normal routines.

The profile of the person is taken from BAU_954_MALETH from the actual legacy capsule [DynamicWorld](../../../Jivat/common/physics/dynamicworld.cpp), step and slope from guild values [MoveAlgo](../../../Jivat/common/game/movealgo.cpp). Radius formula: min(H/2, W, D)/2; cylinder max(H−2r−H/2, 0). The center of the capsule is on H/2 + H/4 + 15 cm above the legs. Therefore, Recast takes the height of the upper boundary of the capsule above the ground, conservatively filling the gap under it.

| Parameter | Value |
|---|---:|
| The radius of the physical capsule | 8,172 cm |
| Full height of the physical capsule | 62,591 cm |
| Center capsule over your legs | 108,886 cm |
| Agent height Recast | 140,182 cm; 15 voxel = 150 cm |
| Maximum step | 60 cm; 6 voxel.  MoveAlgo 50 spare value not used here |
| Maximum gradient | 50° |
| Deep water | deeper than 140 cm water_depth_chest; bottom surfaces are also excluded, the cave ceiling screens water |
| Size of voxel | 20 cm in XZ, 10 cm Y |
| Radius after rounding in voxel | 1 voxel = 20 cm |
| Tyle | 128 × 128  = 25,6 × 25,6 m cells; boundary of the 4 cell |
| Areas and contours | minRegionArea 64, mergeRegionArea 400 cell; maxSimplificationError 1,3; to the 6 vertices of the polygon |
| Static triangles/water | 1 395 670 / 10 530 |
| Non-empty tiles/landfills | 1537 / 48286 |

NEWWORLD built entirely: 10,246 s (hash + Recast/Detour), unloading Jolt separately 0,090 s Download from the file cache with repeated hashing – 0,087 s, upload geometry to check the key more 0,089 s The download of the saving itself is not included in these numbers. Cash - 11 266 644 byte (10,74 MiB).  10 Minute Limit and Regional Backup Not Needed.

 `dbf24e265365ef39` key: hash name of the world, all static and water triangles with transformations and parameters, including the version of the algorithm. The file contains independent Detour tiles, format version, byte order and checksums of tiles. Transitions, jumps and off-mesh links no-add.

## 1. Coverage of the native path network

All unoriented edges of the native WayMatrix network were tested, each one at a time. End of query – groundPos points; rib length - standard Conn::len graph. The 3D length of the string-pulled route between the projections. The nearest polygon is searched within 1 m by XZ and 2 m by Y; projection distances are maintained in JSONL. The Incomplete Detour Path is considered to be the No Way.

| Indicator | rueber | Lot of ribs |
|---|---:|---:|
| There's a full way | 3368 / 3402 | 99,00% |
| No way | 34 / 3402 | 1,00% |
| The path is more than 1,5 times the length of the rib | 2 / 3402 | 0,059% |

And among the ribs, the portion of the lengthening — 0,059%. U 29 cause of failure disconnectedooh 2 start_off_meshooh 3 end_off_mesh.

### Top-20 ribless

Order - by decreasing the standard length of the rib. Places are matched strictly through points[waypoint] in [places.json](../../../server/src/gothic_ai/gamedata/places.json). These are candidates for the subsequent trial of transitions; the type of transition is not specified by this request.

| Wherefore | Where | Place | Length, m | Reason |
|---|---|---|---:|---|
| `NW_CITY_HABOUR_SHIP_01` | `NW_CITY_PIRATESCAMP_01` | embankment of Khorinis → Parking Skip on the shore | 93,89 | disconnected |
| `NW_LAKE_GREG_TREASURE_01` | `NW_LAKE__WATER_04` | lakeside | 38,01 | disconnected |
| `NW_FARM1_OUT_10` | `NW_FARM1_OUT_15` | courtyard lobart | 24,34 | disconnected |
| `NW_FARM1_OUT_07` | `NW_FARM1_OUT_10` | courtyard lobart | 17,06 | disconnected |
| `NW_FARM1_MILL_04` | `NW_FARM1_OUT_10` | lobart Farm Mill → Lobart Farm Courtyard | 16,05 | disconnected |
| `NW_PATH_TO_MONASTER_AREA_04` | `NW_PATH_TO_MONASTER_AREA_05` | monasteryside | 13,98 | disconnected |
| `NW_PATH_TO_MONASTER_AREA_04` | `NW_PATH_TO_MONASTER_AREA_10` | monasteryside | 12,30 | disconnected |
| `NW_FOREST_PATH_66` | `NW_FOREST_PATH_67` | firewood | 10,48 | end_off_mesh |
| `NW_CITY_KANAL_07` | `NW_CITY_KANAL_08` | sewerage passages of Khorinis | 10,30 | disconnected |
| `NW_PATH_TO_MONASTER_AREA_03` | `NW_PATH_TO_MONASTER_AREA_04` | monasteryside | 9,45 | disconnected |
| `NW_CITY_MERCHANT_PATCH_45` | `NW_CITY_MERCHANT_PATCH_45_B` | passage from the city gate to the market | 9,10 | disconnected |
| `NW_PATH_TO_MONASTERY_06` | `NW_PATH_TO_MONASTER_AREA_04` | road to the monastery → the surroundings of the road to the monastery | 7,58 | disconnected |
| `NW_PATH_TO_MONASTER_AREA_04` | `NW_PATH_TO_MONASTER_AREA_09` | monasteryside | 6,91 | disconnected |
| `NW_LIGHTHOUSE_IN_15` | `NW_LIGHTHOUSE_IN_16` | lighthouse | 6,00 | disconnected |
| `NW_CITY_MERCHANT_PATCH_45_B` | `NW_CITY_MERCHANT_PATCH_45_C` | passage from the city gate to the market | 5,96 | disconnected |
| `NW_CASTLEMINE_TROLL_04_A` | `NW_CASTLEMINE_TROLL_04_B` | lumberjack | 5,78 | disconnected |
| `NW_LIGHTHOUSE_IN_11` | `NW_LIGHTHOUSE_IN_13` | lighthouse | 5,71 | end_off_mesh |
| `NW_LIGHTHOUSE_IN_10` | `NW_LIGHTHOUSE_IN_11` | lighthouse | 5,67 | disconnected |
| `NW_LIGHTHOUSE_IN_13` | `NW_LIGHTHOUSE_IN_14` | lighthouse | 5,51 | start_off_mesh |
| `NW_TROLLAREA_PORTALTEMPEL_27` | `NW_TROLLAREA_PORTALTEMPEL_DEADALLIGATOR` | arch-portal | 5,28 | disconnected |

## 2. Same pairs: directly and on the grid

204 unique pairs on 34 in place. Source: The point of the home network, the goal FP_* distance 10–40 m 3D. Selection of sorted names mixed with mt19937 seed 7; pairings between places do not repeat. All passes are performed by the same person BAU_954_MALETH, step by step.

Each variant of each pair receives newly created GameSession and World from one chapter-one save_slot_1.sav, a 7 seed and a time 10:00. NPC is placed on the groundPos vapoint, the hero is on the 5 m sideways on Z and then is stationary. The chain can go beyond the radius of full AI 30 m; this keeps the engine's usual policy. There are no teleportations during the course.

The direct variant causes the same AiQueue::aiGoToPoint(FP) as npcgo. The minimum Npc::goToPosition: the target is stored by value in the existing GT_Point, without searching by graph; the coordinate of the earth is translated into the coordinate of the center for the existing proximity check. Intermediate point tolerance – 20 cm, including post-rebound state. The next point is set after the previous one is completed; at the end, there is a normal straight path to the original goal. MoveAlgo  DynamicWorld physical walking is not rewritten.

Success – the distance of the legs to the groundPos target is strictly less than 100 cm per 90 000 ms. Time Lower – Playing Seconds, Not Accelerated Wall Time runner; timeouts are included in the median of all as 90 s Median reached calculated on the successful moves of their version.

Events - existing JIVAT_STUCK_LOG: less 50 cm progress beyond 3 s, recovery after movement over 1 m. Only sample of the measured pass and BAU_954_MALETH are taken into account, including episodes at the window boundary. One move can produce multiple episodes, so the frequency on 100 is higher 100. Lack of path is also a failure, even if the detector did not see active movement.

| Place | Variant | Got it | Share | Stucks / 100 | Median all, with | Median come, with | No way |
|---|---|---:|---:|---:|---:|---:|---:|
| Market | straight | 8/34 | 23,53% | 185,29 | 90,00 | 21,43 | — |
| Market | net | 22/34 | 64,71% | 20,59 | 64,65 | 33,28 | 1 |
| harbor | straight | 7/34 | 20,59% | 141,18 | 90,00 | 26,03 | — |
| harbor | net | 29/34 | 85,29% | 5,88 | 53,78 | 50,93 | 0 |
| Onara Farm | straight | 12/34 | 35,29% | 138,24 | 90,00 | 31,88 | — |
| Onara Farm | net | 29/34 | 85,29% | 14,71 | 45,73 | 43,90 | 0 |
| Lobart Farm | straight | 20/34 | 58,82% | 97,06 | 43,60 | 32,65 | — |
| Lobart Farm | net | 30/34 | 88,24% | 23,53 | 36,13 | 35,42 | 1 |
| Narrow streets of the port quarter | straight | 6/34 | 17,65% | 152,94 | 90,00 | 29,90 | — |
| Narrow streets of the port quarter | net | 31/34 | 91,18% | 5,88 | 52,12 | 50,87 | 1 |
| Narrow streets of the Upper Quarter | straight | 8/34 | 23,53% | 208,82 | 90,00 | 15,53 | — |
| Narrow streets of the Upper Quarter | net | 14/34 | 41,18% | 8,82 | 90,00 | 24,35 | 1 |
| All places | straight | 61/204 | 29,90% | 153,92 | 90,00 | 26,13 | — |
| All places | net | 155/204 | 75,98% | 13,24 | 49,10 | 39,87 | 4 |

| The outcome of the same pair | par |
|---|---:|
| Both of them | 61 |
| Only the grid option came through | 94 |
| It's only the direct version | 0 |
| Neither of them | 49 |

On the 61 pair, where both reached, the medians of time: 26,13 with direct and 24,13 with grid; the median of the pairwise difference "net - straight" is equal to 0,00 s. Total recorded 314 episodes directly and 27 on the grid.

 49 of unsuccessful grid moves: 4 without a path and 45 with a full path Detour. In the Upper Quarter, only 14/34 reached even on the grid. Low-stuck frequency does not mean that NPC has achieved its goal.

Chases missed: come leads NPC to hero, approach to hero NPC. There is no ready test bench "NPC after another NPC in routine" and no rebuilt grid path to the moving target; 50 these goals were not replaced by static goals.

### Top -10 places of straight-line stranding

The location is taken from the nearest vapoint at the beginning of the episode, through points[waypoint]The "Movements" are unique straight passages with an episode at this location; one passage may meet in several places. Control Malet is not included in the rating.

| Place | Episodes | Episode-show moves | They didn't get through |
|---|---:|---:|---:|
| port-town | 46 | 30 | 30 |
| upper Quarter by Lutero's shop | 36 | 15 | 15 |
| street | 25 | 9 | 9 |
| harbourhouse | 17 | 8 | 7 |
| horinis | 16 | 8 | 8 |
| port-town brothel | 16 | 6 | 6 |
| farm-kitchen | 15 | 6 | 5 |
| lee and Khaled | 12 | 5 | 5 |
| farmway Lobart to Khorinis | 11 | 6 | 5 |
| passage from the city gate to the market | 10 | 2 | 2 |

## 3. Control: Mallet and pasture fence

Preparation exactly repeats [intentional.bench](../2026-10-16-stuck/intentional.bench): hero in NW_FARM1_ENTRANCE_03, put Malet 0 0 −1400, then the hero NW_FARM1_ENTRANCE_01 and 1 with waiting. Goal FP_ROAM_FARM1_SHEEP_09. Both options also have a separate fresh world.

| Variant | Got it <1 m | Time/limit, with | It's all over the place, m | Stucks |
|---|---|---:|---:|---:|
| Right | no | 90,00 / 90 | 12,532 | 1 |
| Grided | yes | 23,77 / 90 | 0,986 | 0 |

The Detour route consists of three points: start, one intermediate angle and finish. On the grid, Malet comes within 0,986 m from target without episode of stuckness; the direct variant remains at the previous fence, about (14112, 1800, −15989) cm.

## View from above

Projection of XZ of all layers: X to the right, Z up. Green is Recast polygons, dark is the native path network, red is the edges without a path on the grid. Blue Cross - center of the frame. Individual roofs and other unrelated surfaces are also visible in the projection; connectivity is Detour checked, not the color of the image.

Lobart Farm: NW_FARM1_ENTRANCE_01 Center, frame width 140 m.

![Lobart Farm Tracks and Network](lobart.png)

Market: NW_CITY_MERCHANT_PATH_20 center, frame width 100 m.

![Market grid and network](market.png)

## Data, repetition and verification

[summary.json](summary.json) contains all numbers, parameters, control, reasons for the lack of path and a summary by place.  [all 3402 ribs](raw/coverage.jsonl), [204 pair](raw/pairs.jsonl), [410 episode-show](raw/trials-with-stuck.jsonl) saved: total 874 047 bytes JSONL. The original stuck.jsonl with all surrounding NPC takes 3 228 733 byte and 1 MB limit not enabled; the results are only saved by the test subject NPC. The ground upload for PNG and the cache file are also not commited.

Run from this repository to Ryzen. [run.sh](run.sh) takes the total body-simulation.lock for the entire series, runs on one runner and uses absolute paths.  75 return code means occupied Ryzen. The initial data and the assembly of this task are only in ~/gothic-ai/nav-mesh/.

```sh
RUNNER=/absolute/build/jivat/gothic-body-runner \
SAVE=/absolute/save_slot_1.sav GOTHIC_DIR=/absolute/game \
OUT=/absolute/navmesh-repeat bash reports/navigation/2026-10-16-navmesh/run.sh
python3 scripts/navmesh_measure.py summarize \
  --output /absolute/navmesh-repeat --report /absolute/navmesh-repeat/summary
```

For a separate control, there is --control-only, to continue the same series — --measure-only --resume. The saved pairs are reused when continued. Cash is the default in the OUT/cache; CACHE this allows you to put it in a separate absolute catalog. Local Gothic.ini stand-up movable_vobs=0The user game settings do not change.

Checked for Ryzen 3950X:assemblies Gothic2Notr and gothic-body-runner,  gothic-navmesh-contract (Type of the Wall, Unattainable Island cache and its disability/damage, deep and shallow water, cave, export), 3402 coverage request, 204 pair and control Malet. Final unloading of standard rib lengths received by separate launch from the same cache; cache key, completeness and length of all 3402 queries matched.  Mac completed one final build of Gothic2Notr, nice 19, two tasks; the game and the test bench on Mac did not start.  pytest and e2e are not fully operational.

The data relate to the legacy walk of this NPC  worktree. Transition NPC on CharacterVirtual and the teacher on the grid in the test environment (stage 2) b remain separate tasks. The grid does not go into the game: NPC walks on familiar roads and with his own eyes ([concept](../../../docs/navigation.md#decisions)).

## Conclusion

The cornering move increased the return from 29,90% to 75,98% and reduced the episode frequency from 153,92 to 13,24 on 100 moves maintaining success on each of the 61 pairs with a successful straight move. For the stage 2b this is a suitable basis, but one unconditional passage along the chain is not enough: you need control of achievement and progress, relaying and a backup path, especially for the remaining ones 49 par and upper quarter. For the transitions, first, native 34 break samples are needed, including a lighthouse, sewerage, Lobart farm and the road to the monastery, taking into account the adopted deep water ban.
