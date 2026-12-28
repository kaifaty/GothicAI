# The teacher keyboards and recording observations

2026-10-17, stage 5 [navigation](../../../docs/navigation.md).

**The threshold of return is not passed.** Second check is complete **191  204 episodes: 156 successes, 35 failures**. Even the success of all remaining 13 pairs will yield **169/204** less than required 170. Under the stop rule after two failed checks, further runs and setup are terminated. Complete case on 204 pair not received.

Main set **173 692 solutions, 2,951 GB** saved. **20/20 repetition** coincided at the end point and the entire recorded trajectory: maximum deviation **0 cm**. From **50 side-starts are up 45 (90%)**, their separate body contains more **29 249 solutions, 0,482 GB**. Imitation is not taught and remains open.

## Executive

[NavKeyTeacher](../../../Jivat/common/navkeyteacher.cpp) — function from current posture, speed, body condition and path with transitions to goal. The path is the only state of management that is preserved; no corner passed index, recovery phase and action timer. Current segment and position relative to link are restored geometrically. A new path can be built from an arbitrary posture, including the state of the student.

The teacher turns to the next corner and walks a step. On jump/climb/drop, a run is chosen; jump  climb is issued at the beginning of the transition when the support and the appropriate turn, climb waits for the standing body. In flight, the solution is restored to position, speed and body flags. When you move away from the path, you will be re-painted. The spare version uses Waynet copyright roads with Detour segments and a grid tail; clap-size. If the road is full, all corners of the road are preserved links.

[Test setup](../../../Jivat/common/navdemos.cpp) decides each **100 ms**. The keys are held through `NpcKeys::set`; existing `NpcKeys::applyKeys` applies them to every runner (30 Hz, 33/33/34 ms). Speed in observation - the difference in physical positions of the legs in the last frame. Progress meters are only needed for diagnosis and do not choose actions.

NPC — `BAU_954_MALETH`. Used [starting-point 204 pair 2](../2026-10-16-navmesh/raw/pairs.jsonl), without a new sample; each completed pair begins a fresh saved world, seed 7, 10:00. Limit - 240 000 ms simulation. Success – legs closer to 100 cm to `goal.groundPos` in 3D, without flying or lifting. The hero stands in 5 m at +Z from the start.

Step is set by default. The CharacterVirtual flag was not overridden: the controller was active **310372/520906 staff (59,58%)** when switching normally over the distance to the hero. `movable_vobs=0` inherited from existing navigational runner. `roads on` the game is set on the coming Malet **before teleportation**: the acquaintance with the place remains his own, in the city and on another farm he remains a stranger.

Minimum access points: `NavBench::navigationMesh` returns the read-only grid; `KnownRoadsBench::readPath` he is learning from the knowledge that is included NPC; two const methods in `npc.h` read the normal support and lifting state MoveAlgo. Eye, memory, keys, knowledge of roads and motion algorithms are not changed.  `testbench.cpp` adds team registration, tick/reset and active episode waiting. `npc.cpp`, battle session files, bridge and server Python are not affected.

## Reachability

Column 2b. the historical composite result of the ordinary performer CV=0 with 240 s, **177/204**; it's a guide, physics has been updated since.

| Place | Keys: reached/completed | Not executed 34 | Normal move 2b |
|---|---:|---:|---:|
| Market | 27/34 (79,41%) | 0 | 29/34 |
| harbor | 28/34 (82,35%) | 0 | 30/34 |
| Onara Farm | 29/34 (85,29%) | 0 | 32/34 |
| Lobart Farm | 30/34 (88,24%) | 0 | 29/34 |
| Port streets | 29/34 (85,29%) | 0 | 31/34 |
| Upper quarter | 13/21 (61,90%) | 13 | 26/34 |
| **Totally** | **156/191 (81,68%)** | **13** | **177/204** |

First check stopped on **151/186**: already 35 failures, upper limit 169/204. Found an error of the reserve route: with a blocked body, the full grid sections of the author’s road were replaced by straight lines. Correction saves the Detour segments found. After the **72 and 108** pairs became successful, **96** became unsuccessful; the other common outcomes coincided. The first part of the second test was **152/186**.

All right 143 the affected episodes of the first check are reassembled; 43 episodes without a spare path are saved because the corrected branch in them was not executed. Adding standing body wait did not change the saved actions: early episodes did not produce climb. Then five new pairs were made 186–190. After the detection of the second negative result, the team stopped after the pair was completed 190: final result **156/191**, the border is full 204 — **169 (82,84%)**. Interrupted 191 pair excluded from body;  191–203 pairs are not counted.

## Causes of failure

Like in 2b. the diagnosis is based on the actual movement over the last ≤10 s, not just on the line `failure`.

| Observation | Cases |
|---|---:|
| There's no way to go (`no_path`) | 2 |
| Body path through window ≤0,5 m | 19 |
| Path >0,5 m, the net offset ≤0,5 m | 3 |
| NPC down-to-limit | 4 |
| Keep moving at the limit | 7 |
| **Totally** | **35** |

Four early finishes - `isDown()` on **82, 86, 123, 127** pairs: if unsuccessful to 240 with this is the only branch of the completion of the test bench. The original `failure` was retained earlier `body_blocked`; it's not used as a diagnosis. Health status and specific source of damage are not included in the record. For stationary stops, a specific object-interference is not installed according to the stored data.

Below "is the path/shift," the 3D length of travel and the distance between the ends of the window. " XZ / ΔY angle" is the distance to the last debugging angle of **netting** measured from the position of the last solution; in the case of an emergency path, this angle may differ from the executed corner of the road. All distances are meters. "Moved" does not mean that the bypass was optimal or guaranteed to end with a greater limit.

| Pair | Start → target | Observation | To the target, m | Last ≤10 s: path/shift, m | Angle XZ / ΔY, m |
|---:|---|---|---:|---:|---:|
| 0 | `NW_CITY_MERCHANT_PATH_38` → `FP_SWEEP_CITY_OV_03` | Moved to the limit | 25,34 | 8,32 / 7,82 | 15,34 / 0,04 |
| 2 | `NW_CITY_MERCHANT_TEMPLE_IN` → `FP_ITEM_OV_02` | Local motion | 11,55 | 2,70 / 0,07 | 3,15 / 1,74 |
| 5 | `NW_CITY_MERCHANT_SHOP03_IN_05` → `FP_SMALLTALK_CITY_11` | No movement | 28,63 | 0,15 / 0,00 | 4,74 / -0,34 |
| 7 | `NW_CITY_MERCHANT_PATH_47` → `FP_ITEM_HERB_08` | Local motion | 32,32 | 0,75 / 0,04 | 1,52 / 0,04 |
| 17 | `NW_CITY_MERCHANT_PATCH_45_B` → `FP_ROAM_CITY_TO_FOREST_15` | No movement | 27,41 | 0,31 / 0,00 | 27,31 / 2,19 |
| 18 | `NW_CITY_MERCHANT_PATH_23` → `FP_SMALLTALK_CITY_37` | Moved to the limit | 60,05 | 8,27 / 7,78 | 4,59 / 0,04 |
| 21 | `NW_CITY_MERCHANT_PATH_24` → `FP_CITY_WEAPON_05` | No movement | 3,32 | 0,00 / 0,00 | 2,75 / 0,04 |
| 40 | `NW_CITY_HABOUR_KASERN_03` → `FP_ROAM_KANAL_RATTEN_08` | No movement | 70,23 | 0,00 / 0,00 | 3,45 / -0,96 |
| 41 | `NW_CITY_HABOUR_POOR_AREA_PATH_18` → `FP_SMALLTALK_SCHREINER_01` | No movement | 37,64 | 0,00 / 0,00 | 7,88 / 0,19 |
| 42 | `NW_CITY_HABOUR_HUT_03_IN_06` → `FP_ROAM_KANAL_RATTEN_08` | No movement | 70,18 | 0,00 / 0,00 | 3,44 / -0,96 |
| 62 | `NW_CITY_HABOUR_PUFF_IN_08` → `FP_STAND_LARES` | No movement | 21,62 | 0,00 / 0,00 | 18,43 / 0,69 |
| 64 | `NW_CITY_HABOUR_HUT_08_IN_C` → `FP_ROAM_CITY_SHEEP_04` | No movement | 29,26 | 0,00 / 0,00 | 9,43 / -0,15 |
| 67 | `NW_CITY_HABOUR_HUT_08_IN` → `FP_ROAM_CITY_SHEEP_02` | No movement | 31,54 | 0,00 / 0,00 | 9,40 / -0,15 |
| 68 | `NW_BIGFARM_CHAPEL_06` → `FP_ROAM_NW_BIGFARM_SHEEP1_05` | No movement | 9,68 | 0,00 / 0,00 | 9,67 / 0,57 |
| 71 | `NW_BIGFARM_KITCHEN_03` → `FP_ROAM_NW_BIGFARM_SHEEP1_10` | No movement | 34,78 | 0,00 / 0,00 | 7,79 / 0,10 |
| 82 | `NW_BIGFARM_FELDREUBER4` → `FP_ROAM_NW_BIGFARM_FELDREUBER16` | NPC knocked out | 17,84 | 8,93 / 7,56 | 12,61 / 0,91 |
| 86 | `NW_BIGFARM01_RIGHTFIELD_02_MONSTER` → `FP_ROAM_NW_BIGFARM_FELDREUBER10` | NPC knocked out | 1,62 | 8,75 / 1,10 | 1,64 / -0,02 |
| 96 | `NW_BIGFARM_KITCHEN_04` → `FP_ROAM_NW_BIGFARM_SHEEP1_06` | Local motion | 38,63 | 0,50 / 0,00 | 1,44 / 0,09 |
| 114 | `NW_FARM1_OUT_10` → `FP_ROAM_NW_FARM1_MILL_01_06` | No movement | 7,85 | 0,00 / 0,00 | 7,84 / 0,28 |
| 122 | `NW_FARM1_FIELD_08` → `FP_ROAM_FARM1_SHEEP_09` | No movement | 11,79 | 0,00 / 0,00 | 11,79 / 0,09 |
| 123 | `NW_FARM1_PATH_CITY_05` → `FP_ROAM_NW_FARM1_CITYWALL_RIGHT_02` | NPC knocked out | 14,73 | 8,40 / 2,00 | 14,70 / 2,70 |
| 127 | `NW_FARM1_OUT_13` → `FP_ROAM_NW_FARM1_CITYWALL_RIGHT_04_04` | NPC knocked out | 57,80 | 9,97 / 8,09 | 22,79 / -5,46 |
| 140 | `NW_CITY_HABOUR_POOR_AREA_PATH_11` → `FP_STAND_CITY_12` | There's no way to go | 36,12 | 0,00 / 0,00 | 36,00 / 3,06 |
| 149 | `NW_CITY_HABOUR_POOR_AREA_PATH_12` → `FP_STAND_CITY_REGIS` | No movement | 19,41 | 0,00 / 0,00 | 4,14 / 0,04 |
| 153 | `NW_CITY_HABOUR_POOR_AREA_PATH_06_B` → `FP_ROAM_CITY_RATS_02` | No movement | 19,52 | 0,00 / 0,00 | 4,73 / 0,20 |
| 156 | `NW_CITY_HABOUR_POOR_AREA_HUT_03_B` → `FP_STAND_HAFEN_02` | No movement | 33,85 | 0,00 / 0,00 | 15,96 / 0,03 |
| 164 | `NW_CITY_HABOUR_POOR_AREA_PATH_09` → `FP_ROAM_FARM1_FORREST_SNAPPER_02` | Moved to the limit | 2,69 | 8,57 / 8,47 | 2,64 / 0,62 |
| 172 | `NW_CITY_UPTOWN_HUT_05_ENTRY_B` → `FP_STAND_GUARDING_RAMIREZ` | Moved to the limit | 29,12 | 8,64 / 8,55 | 10,26 / -0,13 |
| 175 | `NW_CITY_UPTOWN_HUT_05_ENTRY_B` → `FP_STAND_WEAPON_02` | Moved to the limit | 20,47 | 8,53 / 8,44 | 20,54 / 0,06 |
| 177 | `NW_CITY_UPTOWN_PATH_08_B` → `FP_STAND_CITY_12` | There's no way to go | 35,46 | 0,00 / 0,00 | 34,90 / -6,30 |
| 178 | `NW_CITY_UPTOWN_HUT_04_04` → `FP_CITY_WEAPON_03` | Moved to the limit | 48,93 | 8,39 / 6,96 | 16,54 / 0,04 |
| 179 | `NW_CITY_UPTOWN_PATH_06_B` → `FP_ITEM_OV_02` | No movement | 28,73 | 0,00 / 0,00 | 0,88 / 0,04 |
| 182 | `NW_CITY_UPTOWNPARADE_12` → `FP_SMALLTALK_CITY_14` | No movement | 4,12 | 0,00 / 0,00 | 4,13 / -0,19 |
| 183 | `NW_CITY_UPTOWN_HUT_04_05` → `FP_STAND_WEAPON_03` | Moved to the limit | 29,22 | 8,29 / 8,20 | 29,30 / 0,09 |
| 187 | `NW_CITY_UPTOWN_HUT_04_03` → `FP_SIT_CAMPFIRE_JOE` | No movement | 3,91 | 0,00 / 0,00 | 3,91 / 0,04 |

## Repeat recorded keys

Fresh world and the same seed 7; only keys and retention duration are reproduced, without the teacher's decisions. Completion is on the recorded time, so that early hitting the target radius does not cut the comparison. The first 20 successful episodes from the saved unchanged part of the set are checked, the numbers are listed below.

Everyone 20 time-stamped.  **5554 point** (10 Hz plus finite) maximum, mean, RMS and p95 position errors — **0 cm**; corner-length — **0°**. Endpoints — **0 cm**. The first discrepancy is greater than 1 mm or 10 cm. These replays cover step and turn; there are no jumps or climbs in them.

| Pair | Comparison of dots | Ending error, see | Max. on the trajectory, see | RMS, cm |
|---:|---:|---:|---:|---:|
| 3 | 332 | 0 | 0 | 0 |
| 6 | 232 | 0 | 0 | 0 |
| 13 | 499 | 0 | 0 | 0 |
| 15 | 163 | 0 | 0 | 0 |
| 23 | 180 | 0 | 0 | 0 |
| 27 | 227 | 0 | 0 | 0 |
| 28 | 194 | 0 | 0 | 0 |
| 30 | 178 | 0 | 0 | 0 |
| 32 | 128 | 0 | 0 | 0 |
| 35 | 244 | 0 | 0 | 0 |
| 38 | 386 | 0 | 0 | 0 |
| 51 | 136 | 0 | 0 | 0 |
| 63 | 238 | 0 | 0 | 0 |
| 70 | 532 | 0 | 0 | 0 |
| 73 | 167 | 0 | 0 | 0 |
| 79 | 338 | 0 | 0 | 0 |
| 81 | 437 | 0 | 0 | 0 |
| 83 | 435 | 0 | 0 | 0 |
| 84 | 366 | 0 | 0 | 0 |
| 91 | 142 | 0 | 0 | 0 |

## Other people's fortunes

50 determinally random starts: the initial pair is selected, the middle of the length of its Detour-path, the lateral displacement of 1–5 m in normal to the segment and the absolute rotation of the body in the range −180…180°. Actual displacement modules — **1,081–4,992 m**. For each start, a fresh world is loaded and the path is built from a new pose.

Prior to management, **10** candidates are rejected without a full baseline or acceptable support (landRay, vertical normal ≥0,65). Zero time and solutions are separate in the `dagger-rejected/`; repeat the sample by seed and status number. After the start of management, no failures were replaced. In the final case, exactly **50 physical episodes**, **45 succession (90%)**, five failures. Threshold ≥80% received.

| State | The starting pair | Side displacement, m | Turn, ° | To the end, m | Observation |
|---:|---:|---:|---:|---:|---|
| 20 | 178 | 3,99 | 0,89 | 3,81 | No movement |
| 24 | 187 | 1,20 | 9,12 | 3,91 | No movement |
| 25 | 179 | -3,58 | 153,96 | 11,71 | Local motion |
| 44 | 167 | -4,99 | 9,08 | 21,03 | No movement |
| 49 | 137 | -1,09 | 81,13 | 14,14 | No movement |

## Data and schema

Main body on Ryzen: **`~/gothic-ai/nav-demos/episodes/`**, 191 episode, **173 692 decision**. Compressed observations – **2 864 177 068 byte**, all episode files — **2 950 511 174 byte (2,951 GB)**; discharge headline-observation — **30 194 276 008 byte**. GB's here = 10⁹ byte. Target 204 episodes not collected due to stop rule.

 `dagger/`: 50 episodes, **29 249 decision-making**, **482 024 121 byte** with all files. Main and side body together — **241 episode, 202 941 decision, 3,433 GB**. Repeats, short speed measurements, archives of previous versions, source/build/cache are not included in these numbers. No data was added to git. Unsuccessful episodes are retained with `success=false`; to imitate successful passes, they can be selected on this field.

In the episode: `samples.bin.gz`, `episode.json`, `actions.txt`, `trajectory.txt`. Observations are gzip of 1, inside packed little-endian: 32byte-header `<8s6I` (`NAVDEMO\0`version 1, the size of the 173838, 238 rays recording near=64, far=100,  100 ms period), then fixed length recordings. Full dtype - in [loader](../../../scripts/nav_demos.py); record — [NavDemoWriter](../../../Jivat/common/navdemowriter.cpp).

| Field | Form and type | Meaning and units |
|---|---|---|
| `time_ms` | uint64 | Absolute simulation time, MS; step strictly 100 ms |
| `body.velocity_cm_s` | float32[3] | Leg speed, cm/s, in the body system |
| `body.flags` | uint8[5] | inAir, falling, sliding, climbing, swimming; bits |
| `body.ground_normal`, `ground_slope_deg` | float32[3], float32 | Normal support in the body system; slope 0…180° |
| `body.head_yaw_deg`, `head_pitch_deg` | 2 × float32 | Actual direction of the head relative to the body, degrees |
| `roads.next_direction`, `next_distance_cm` | float32[3], float32 | Single direction to the next point of rough path and distance, see |
| `roads.goal_direction`, `goal_distance_cm` | float32[3], float32 | Direction and distance to target, see para |
| `roads.remaining_visual_cm`, `goal_in_known` | float32, uint8 | The remainder of the path "eyes", see; target |
| `previous_keys` | key-structure | Previous teacher's team |
| `keys` | key-structure | **Mark of action**: forward/strafe/turn float32 in [−1,1], head yaw/pitch float32 in degrees, walk/jump/climb uint8 |
| `eye` | 238 × beam-structure | distance_cm float32 ≥0; kind uint8; normal_y float32 [−1,1]; age_ms and near_age_ms uint32; complete/hit uint8 |
| `memory_near` | [64,64] × cell | 25 cm/cell, type of memory in the body system |
| `memory_far` | [100,100] × cell | 200 cm/cell, type of memory in the body system |
| Memory cell | 7 × uint8 + float32 + uint8 | confidence/free/wall/ledge/drop/water/movable = round(255·p); ground_height_cm — world altitude, see; height_valid — bit |
| `teacher_hint` | float32[3] + float32 | **Debugging**: the next angle of Detour in world cm and the length of the remainder of the path in cm |
| `position_cm`, `body_yaw_deg` | float32[3], float32 | **Debugging**: worldwide physical posture of the legs and body turning |

Vectors of the body and roads: x - axis right, y - up, z - forward, as in the existing form of memory; at world yaw θ axis right = (−sin θ,0,cos θ), forward = (cos θ,0,sin θ). Memory indexed `[forward,right]`. The direction may be zero when the point coincides with the body. Unknown height is stored as `height=0, height_valid=0`, without NaN. Quantization of probabilities makes no more of an error 1/510.

 `episode.json.eye_layout` contains 238 triples yaw°, pitch°, max_range_cm relative to the head. Types of hit: 0 none, 1 world, 2 static vob, 3 movable vob, 4 NPC, 5 water. Age of the ray retains the freshness of the original exit of the eye. If the complete grid path is not available or the goal has already been achieved, the length of the clue is equal to 0; if there is no path, the next angle is the goal. On the back-up path, the clue still refers to Detour, not the privileged road.

`learner_input()` it only returns body, roads, previous_keys, eye and both. Label keys, world posture and teacher tip remain separate.

`actions.txt`: relative-time, forward, strafe, turn, walk, jump, climb, headYaw°, headPitch°. The last neutral line closes the retention interval and coincides with the `elapsed_ms`. `trajectory.txt`: relative time ms, X/Y/Z feet in cm, yaw°. The observations end with the last decision; terminal posture is written separately in a trajectory.

### Doli keyboards

Share of all 173 692 core solutions; cross-section. Step and running are considered in forward movement.

| Action | Decisions | Share |
|---|---:|---:|
| Let's go | 159345 | 91,74% |
| Step on the move | 159345 | 91,74% |
| Running while driving | 0 | 0,00% |
| Turn | 26246 | 15,11% |
| Turn left | 12086 | 6,96% |
| Turn right | 14160 | 8,15% |
| Jump | 0 | 0,00% |
| Climbing | 0 | 0,00% |
| Back up | 0 | 0,00% |
| Strayf | 0 | 0,00% |
| No movement or turn | 4800 | 2,76% |

**There are no living examples of transitions in the body:** running, jump and climb were not selected in either the main or 50 side episodes.  jump/climb/drop logic tested by contract on small graph; its actual performance in this building is not confirmed. This recruitment limitation, together with unattainable reachability, remains open.

![Episode 34: The Way from Above and Keyboard Tape](episode-034.svg)

Episode 34: `NW_CITY_HABOUR_PUFF_PECK` → `FP_STAND_EATING_01`, 136,3 s 1363 solution, to the end of 98,37 cm. The path is shown in the decision positions, the tape - at intervals 100 ms.

## Record price and collection speed

Average 173 692 weighted solutions: **1010,61 µs**, maximum **7606,75 µs**.  `NavDemoWriter::append` is measured: field verification, encoding, compression and `gzwrite`. Obtaining sensors, building memory and path types, text tracks and final flush/close are not included in this number.

On the main episodes, one runner gave **45,97 decision** in-episodes and **39,46 decision** with a reset world. Process/grid preparation and waiting for a common lock are excluded.

Parallelity Comparison – the same four slices over 10 with simulation, 400 decisions per experience, with reset between episodes. Processes and cache prepared to the barrier; time – maximum of the time intervals of the workers’ collection after the barrier.

| Parallel runner | Decisions | Gathering time, c | Summarizing decisions/s |
|---:|---:|---:|---:|
| 1 | 400 | 22,707 | 17,62 |
| 2 | 400 | 12,125 | 32,99 |
| 4 | 400 | 6,894 | 58,02 |

The usual collection was one runner, two episodes under the common lock `~/gothic-ai/body-simulation.lock`, with release between packs. A few runner used only in short speed measurement. I checked before each pack `df -h ~`;  107 GB. Other people’s processes and folders have not changed.

## Testing and repetition

-  Ryzen is assembled `Gothic2Notr`, `gothic-body-runner`, executed `check-navkeyteacher`. The contract covers turn, corners, relay from a side pose, jump/climb/drop, air recovery, landing and unacceptable entrances.
- Python-the main and side body was checked through `python3 -I scripts/nav_demos.py check` on Ryzen: **191 + 50 episode**, **173 692 + 29 249 decision-making**. /dtype header/forms, ranges, lack of NaN/Inf, period, age of rays, past keys, actions compliance with binary labels and terminal time checked.
-  Mac only compiles the engine: Ninja RelWithDebInfo, parallel=2; configure 9,17 s, complete assembly of 315,09 s, code 0. Final Verification of the Relevance of the Assembly — `ninja: no work to do`.
- Full pytest, e2e and live models not launched. Further game checks stopped after second negative result.

C++ the teacher and the test bench were checked on `4601451d`; next `f7537fad` and `dbd212a8` change the preparation of the side sampling and JSON summary of the bootloader. [The assembler](../../../scripts/collect_nav_demos.py)  [lock-pack](../../../scripts/nav-demos-batch.sh) is left for reproduction.

 Ryzen commands, all output paths are absolute:

```bash
TASK="$HOME/gothic-ai/nav-demos"
flock "$HOME/gothic-ai/body-simulation.lock" \
  cmake --build "$TASK/build" --target Gothic2Notr gothic-body-runner check-navkeyteacher --parallel 8

args=(--runner "$TASK/build/jivat/gothic-body-runner"
      --assets "$HOME/gothic-ai/game"
      --save "$HOME/gothic-ai/nav-mesh/save_slot_1.sav"
      --cache "$TASK/cache" --output "$TASK")

# These are playback commands; current collection stopped on 191 episode.
bash "$TASK/source/scripts/nav-demos-batch.sh" collect "${args[@]}" --resume
bash "$TASK/source/scripts/nav-demos-batch.sh" replay "${args[@]}" --resume \
  --indices 3,6,13,15,23,27,28,30,32,35,38,51,63,70,73,79,81,83,84,91
bash "$TASK/source/scripts/nav-demos-batch.sh" dagger "${args[@]}" --resume
for parallel in 1 2 4; do
  bash "$TASK/source/scripts/nav-demos-batch.sh" performance "${args[@]}" \
    --parallel "$parallel" --count 4 --resume
done

flock "$HOME/gothic-ai/body-simulation.lock" \
  env PATH="$TASK/.venv/bin:$PATH" python3 -I "$TASK/source/scripts/nav_demos.py" \
  check "$TASK" --output "$TASK/dataset-summary.json"
flock "$HOME/gothic-ai/body-simulation.lock" \
  env PATH="$TASK/.venv/bin:$PATH" python3 -I "$TASK/source/scripts/nav_demos.py" \
  check "$TASK/dagger" --output "$TASK/dagger-summary.json"
```

The downloader requires only NumPy and a standard library Python. From the root of the repository:

```python
from pathlib import Path
from scripts.nav_demos import iter_chunks, learner_input

episode = Path.home() / "gothic-ai/nav-demos/episodes/034"
for rows in iter_chunks(episode):  # по 64 записи, без загрузки всего эпизода
    inputs = learner_input(rows)
    labels = rows["keys"]
```
