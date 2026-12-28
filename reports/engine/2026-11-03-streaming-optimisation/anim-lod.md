# LOD  NPC animations outside the frame (1 line, part 1)

 1 row of [README](README.md#3-what-do-we-do-for-the-best): NPC outside frustum cameras should not each frame spends ~12–13 µs CPU on a pose no one sees.  [base](baseline.md#animation-npc-run--fly) on Ryzen from ~1053 NPC outside frustum around 505 per frame (run: Full 260 + Simplified 245). That's about half the amount of employees `parallel_animation`. Visible NPC that part doesn't change; full pass and reduced frequency for visible long-distance - after the point 6ed.

## Implementation

- **Frequency.** NPC outside frustum and outside its shadow solves the pose once in `N` frames, `N` = `JIVAT_ANIM_LOD_RATE` (default 4). Update frame is separated over NPC in a stable phase (hash address), so there is no spike in `N` frames. The missed dt is accumulated in `Npc::animLodPendingDt` and taken by the next `Npc::updateAnimation` of any caller.
- **Why Time is Not Lost and Doubled.** `Pose::update` he is a posture on the clock of the world `tickCount`, not on the clock dt. sfx/pfx take the `lastUpdate → tickCount` interval, events and layers - in `Npc::tick` on its barrier and animation does not depend on the. Root motion logicizes (`animMoveSpeed`). The accumulated dt is obtained only by filters (tilt, foot IK, sight, look, flinch), kinematic body speed and effect time - in one step over the entire interval.
- **Visibility.** Conservative model scope (+50 cm per pose lagged behind `N−1` frames) in the current NPC logical position, rather than in the position of the backward visual. If the sun is known, a box is added to it, stretching from a sphere along the light to the level of the legs (no further than 30 m): the shadow of the body behind the frame also keeps NPC in full mode. Occlusion disregarded.
- **Dogon at the entrance to the frame.** `WorldObjects::catchUpAnimation` it comes at the end of `SimulationStep::finishStep`: after the tick of the game camera and after the `TestBench::tick`, which moves the camera of the test bench, but before the capture and drawing. All the deferred, who sees the new camera or who is closer to 10 m to it, he catches up in parallel in the same frame. Quick turn, instant camera switch and teleport go the same way.
- **Conservation.** `World::save` first catches up with everyone: the bones of the pose are included in the save, the format does not change.
- **No window** (`--game-parity`) frustum —  640×480 camera behind the hero; no shadow (`WorldView` is not created). The same code works in the day `npc-day-parity`.

## Readers of the pose and how everyone is closed

Extracted from code by `mapHeadBone`, `mapBone`, `mapWeaponBone`, `hitZonesPosed`, `renderedBone`, `pose().bone/transform`, `viewDirection`, `navigationEyePose`, `cameraBone`, `minSkinnedVertex`.

| Reader | Location | How closed |
|---|---|---|
| Shadow bodies and close-combat blades, contacts | `Npc::updateMeleeShadow`, `updateMeleeBenchBlade`, `resolveMeleeContacts`, `hitZonesPosed` | Each frame: Fighters – weapons in hand and target, attack animation or open blade window; their `target()` and all in 4 m from the fighting (`pinAnimationLodTargets`). One weapon in his hands does not hold: monsters and at rest in `Fist` mode, according to the overflight census, this fixed 54 % of invisible people NPC |
| Living kinematic body (arrows, reactions) | `living->moveKinematic`, `closestBone` in `queueArrowPhysics` | Each frame, while NPC has `living` (it is only in 20–22 m from the hero and fighters); before `queueArrowPhysics` - dogon |
| ragdoll | `createRagdoll`, `syncRagdoll` | Every frame in the picture `ragdoll`; make-up `updateAnimation(0,true)` |
| Mobsi | `Interactive::canSeeNpc` (head), slot positions | Every shot, bye `interactive()!=nullptr`; head when choosing mobsi - catch up through `Npc::mapHeadBone` |
| Perception and vision | `canSenseNpc`/`canSeeNpc`/`canRayHitPoint`/`canSeeItem`/`canSeeSource`/`canSeeNpcOverEdge`, `viewDirection` (bone BIP01); scripted `Npc_CanSee*`; `World::findFreePoint` etc. | Perceptions are processed only in `npcNear` (30 m from the hero): there is a `AiNormal` policy, every frame. Next – the catch-up before reading: head through `mapHeadBone`, direction through the dogon in the `canRayHitPoint`/`canSeeItem` |
| Strike and reaction, blood, stunning | `hitReaction`, `queueMeleeReaction`, `setBloodHit`, `bloodWound`, `meleeStunLook` | Dogon at the beginning of the function |
| Loss of object and torch from hand | `dropItem`, `dropTorch` (`pose().bone(ZS_*HAND)`) | Dogon at the beginning of the function |
| Bone spells and projectiles | `World::shootSpell`/`World::shootBullet` (`mapBone`, `mapWeaponBone`) | Shooter and sorcerer holds the target - every frame; bones - through synchronizing getters |
| Dialogue: camera, sound of lines, lips | `cameraBone`, `addDlgSound(mapHeadBone)`, AI (`npcobserver`, `aibridge`) | Hero's interlocutor - in 30 m (`AiNormal`); head and camera bone - the dogon through the getters |
| Navigation eye, NPC training, test benchs | `navigationEyePose`, `NavDemos`, `BodyObservations`, `BodyArena`, sample `Pose/Gaze/Lean/Flinch/Aim/TalkGestures/EyeBlink/LipSync::probeNpc` | Each frame (explicit list); `navigationEyePose` — dogon |
| Hero's camera | `cameraBone`, `MainWindow::tickCamera` | Hero is always every frame |
| Near the camera (shadow, camera behind, reflection near the camera) | — | Each frame is 10 m from the camera |
|  NPC 's view of the other (`gazeTarget`, `implLookAtNpc`) | inside `updateAnimation`, parallel | View only: reads the neighbor's head as before, without the Dogon (dogon is forbidden inside the parallel passageway) |
| Noise and listener occlusion | `worldobjects.cpp` (`soundOclusion(mapHeadBone)`) | Dogon through `mapHeadBone` |
| Conservation | `Pose::save` (bone, `lastUpdate`) | `World::save` catch up |

Dogon (`Npc::syncDeferredAnimation`) works only on the main stream and outside the parallel animation aisles of NPC, mobsi and the Dogon itself. Inside the passage, the getters give the pose as before. Separately, the number of deferred, caught up at the entrance to the frame and caught up when reading (`npc_anim_deferred`, `npc_anim_catchup`, `npc_anim_sync_on_read` in is considered frame profile).

## Acceptance

### View: Turning the camera to the market (Mac)

Stand [`anim-lod-look.bench`](../../../scripts/bench/anim-lod-look.bench): Hero in the yard of the forge, ~41 m from the market, so most of the crowd behind the 30 m ring. The camera looks from the market. `turn` — the game camera is turned around by the hero 180°. `cut` — the camera test benchs behind the hero, and he instantly turns: the view jumps to the market in one frame. Mac M1 Pro, 1280×720, 30 s/s, one run off (`JIVAT_ANIM_LOD=0`) and on.

** Claude conclusion by personnel: accepted.** In `turn` and `cut`, the frames off and on at the moment of turning, in the first frame after it and further to the eye are the same. The position of the blacksmith is close and the distant crowd at the market coincide, there are no jerks and "reaching" poses. The pairs of frames 30–36 (`cut`) and 45–65 (`turn`) were compared, glued together next to each other.

Since the distant crowd on the frame is small, the acceptance is supported by a numerical check of the same shot on a temporary assembly (in PR it is not available). Right before the shot was captured, she counted the visibles NPCThose who are still hanging in the time that is postponed, that is, those who would be shown with the old pose:

| Build |  NPC postponed before the frame | The scenes where we see outdated | Amount of obsolete visible |
|---|---|---|---|
| on (dogon) | 92–236 | **0** | **0** |
| on without catch-up passage (control) | 178–236 | 16 | 332; to 37 on turn `turn`, 28 on `cut`, 146 after camera teleport |

Without the Dogon, old poses appeared exactly on turns, instant switches and teleports. With Dogon, they are not in any frame, including turning the game camera, switching the test environment camera and teleport `goto`. For this control, the Dogon is moved to the very end of `finishStep`: the test environment camera moves `TestBench::tick`, after the tick of the game camera.

Clips (outside git, ~3,4 MB): `~/.local/share/gothic-ai/anim-lod-look/{off,on}/{turn,cut}.mp4`, diagnostic journals — `~/.local/share/gothic-ai/anim-lod-look/diag/`.

###  `npc-day-parity` (dev-ubuntu, no window)

`BENCH_HOST=dev-ubuntu scripts/bench.sh npc-day-parity` (windowless, `gothic-body-runner --game-parity`, lockstep 33 ms, `gq batch`): off - `JIVAT_ANIM_LOD=0`, on - default. Comparison – `scripts/npc_day_parity.py off on --tolerances scripts/bench/npc-day-parity.tolerances-6c.json`, full report — [anim-lod-parity.md](anim-lod-parity.md).

| Days | Code | Time by the clock, with | ZS / TA / HP / stock | Position p50 / p95 / max, m | Tolerances 6in |
|---|---|---|---|---|---|
| off | `acbce229` | 1164 | — | — | — |
| on | `acbce229` (placing each armed person in the position, searching for O(n) neighbors) | 1276 | 100 % | 0 / 0 / 0 | 15/15 |
| on2 | `b0a15f56` (neighbours only around; the weapon in the hands still holds) | 1177 | 100 % | 0 / 0 / 0 | 15/15 |
| **on3** | **final** (`161d4f43`) | **971** | **100 %** | **0 / 0 / 0** | **15/15** |

304 028  1052 NPC, 11 568 ZS starts all matched, deaths 8/8.

**What is frustum without a window.** The Observer Camera (`SimulationStep::observerCamera`) follows the hero with the viewport 640×480. No shadow: without `WorldView`, no sun. LOD it works, not idle: short days (60 game minutes) on the temporary diagnostic assembly showed an average **687–693 from 1053 NPC delayed** in each frame (magazine `~/.local/share/gothic-ai/anim-lod-look/diag/headless-day60-game.log`). The logic has not changed in any sample.  2026-11-07: This is true for the `auto` level where the reconciliation was performed;  `full` phase shifts individual NPC frames to 3  ([analysis](../../../docs/world-streaming.md#why-the-day-stopped-repeating-the-lod-animation-phase-2026-11-07)). The reason is that posture is a function of the clock of the world, events and layers go to `Npc::tick`, and logical bone readers catch up with the pose before reading.

Why on is slower off in the first version: the rule "gun in hand" fixed monsters (they are at rest in `Fist` mode), and the search for neighbors made a O(n) pass on each of them. Census of causes on Mac-fly: of 4,6 million inspections of invisible NPC 54 % held a weapon 6,5 % — mobsi, 1,4 % - shadow and reserve of the sphere, 1,3 % — 30 m from the hero. After narrowing the rule to fights, twice as much NPC is deposited, and a day without a window goes 17 % faster off.

### Frame: `streaming-flythrough` on Ryzen

#### Mac, pre-credit ()

Mac M1 Pro, Metal, separate `RelWithDebInfo` build with `JIVAT_ENABLE_FRAME_PROFILE=ON` and `APP_CADENCE=ON` (`Jivat/build-profile`), `GAME_BIN=… NO_BUILD=1 BENCH_HOST=local scripts/bench.sh streaming-flythrough`. Order - off1, on1, off2, on2, off3, on3, on a single binary. LA1  7,2–10,3 (LA1 ≤ 4 windows on Mac were not available). Summary — `python3 anim_lod_summary.py <прогоны>`, [anim-lod-mac.csv](anim-lod-mac.csv).

| Segment | `parallel_animation` mean, MS, off → on (median n=3) | p99, ms | NPC updated outside frustum per frame | Delayed framed | Dogon at the entrance / when reading on frame |
|---|---|---|---|---|---|
| run | 3,478 → 3,180 (−0,30; −9 %) [off 3,458–3,479; on 3,115–3,196] | 7,729 → 7,092 | 505 → 163 | 343 | 0,026 / 0,047 |
| fly | 3,460 → 3,125 (−0,34; −10 %) [off 3,412–3,562; on 3,095–3,138] | 6,517 → 4,813 | 505 → 164 | 342 | 0,095 / 0,050 |

p99 frames on Mac (`perf_report.py series`, n=3+3): run 24,043 → 24,283 ms (+0,24), fly 23,958 → 23,753 ms (−0,21). Both pairs within 1 ms. Mac it rests on GPU ( ~17–24 ms frame), so the winning CPU frame does not change the frame. Visible NPC the same number of updates (~547 framed).

**Frequency N** (one run at Mac, run): mean `parallel_animation` with N=2 — 3,287 ms (deferred 229), N=4 — 3,115–3,196 (343), N=8 — 3,030 (400).  4 → 8 adds 57 to the delayed NPC and ~0,1 ms, but doubles the posture lag that filters and dogon-free reading rely on inside the aisle. Taken **N=4**.

#### Ryzen, score

Ryzen 3950X / RTX 3080, Vulkan, 800×600, build-up `JIVAT_ENABLE_FRAME_PROFILE=ON`. Team - `BENCH_HOST=ryzen RYZEN_BENCH_CLASS=quiet scripts/bench.sh streaming-flythrough`, applications `gq quiet`.  `161d4f43` code, one binary: assembled before off-1, the remaining nine runs misstated (`unchanged`). The order off1, on1, off2, on2 … off5, on5, 2026-11-04 09:27–11:43, all 10 exit 0. Off - `JIVAT_ANIM_LOD=0`, on - default (N=4). p99 frame — `scripts/perf_report.py series --tolerance-ms 1.0`; `parallel_animation` — [`anim_lod_summary.py`](anim_lod_summary.py), run-line — [anim-lod-ryzen.csv](anim-lod-ryzen.csv). median [minimum] by n=5 sideways.

| Run | off1 | off2 | off3 | off4 | off5 | on1 | on2 | on3 | on4 | on5 |
|---|---|---|---|---|---|---|---|---|---|---|
| LA1 beginning | 6.66 | 4.33 | 4.68 | 5.44 | 4.98 | 4.28 | 6.35 | 4.20 | 2.94 | 3.59 |
| p99  run, ms | 15.789 | 15.519 | 15.114 | 15.492 | 15.092 | 14.070 | 14.369 | 14.079 | 14.373 | 14.627 |
| p99  fly, ms | 16.912 | 16.106 | 16.124 | 16.615 | 15.851 | 15.076 | 15.485 | 15.542 | 15.211 | 15.885 |
| `parallel_animation` mean run, ms | 5.213 | 5.186 | 5.130 | 5.107 | 5.135 | 4.653 | 4.773 | 4.631 | 4.605 | 4.617 |
| `parallel_animation` p99 run, ms | 6.073 | 6.140 | 6.013 | 6.078 | 5.932 | 5.481 | 5.597 | 5.431 | 5.359 | 5.540 |
| `parallel_animation` mean fly, ms | 5.198 | 5.191 | 5.068 | 5.071 | 5.109 | 4.681 | 4.806 | 4.664 | 4.629 | 4.631 |
| `parallel_animation` p99 fly, ms | 5.878 | 6.162 | 5.676 | 6.017 | 5.727 | 5.417 | 5.806 | 5.690 | 5.305 | 5.425 |

| Metric | Off | On | Δ | Admission | Outcome |
|---|---|---|---|---|---|
| p99  run, ms | 15.492 [15.092–15.789] | 14.369 [14.070–14.627] | **−1.123** | +1.000 | pass, win |
| p99  fly, ms | 16.124 [15.851–16.912] | 15.485 [15.076–15.885] | **−0.639** | +1.060 (scattering) | pass, win |
| `parallel_animation` mean run, ms | 5.135 [5.107–5.213] | 4.631 [4.605–4.773] | **−0.504 (−9.8 %)** | — | — |
| `parallel_animation` p99 run, ms | 6.073 [5.932–6.140] | 5.481 [5.359–5.597] | **−0.592** | — | — |
| `parallel_animation` mean fly, ms | 5.109 [5.068–5.198] | 4.664 [4.629–4.806] | **−0.445 (−8.7 %)** | — | — |
| `parallel_animation` p99 fly, ms | 5.878 [5.676–6.162] | 5.425 [5.305–5.806] | **−0.454** | — | — |
| Animated footage of the run, run | 10020 [9931–10056] | 10846 [10657–10884] | +8 % | — | — |
| NPC updated outside frustum /delayed to frame | 505 / 0 | 163 / 344 | — | — | — |
| Dogon at the entrance to the frame / when reading per frame, run (fly) | — | 0.015 / 0.029 (0.06 / 0.03) | — | — | — |

**Bottom line: ON is no worse than OFF at any point, the gain is visible beyond the noise.** All five on the fastest of five off on p99 run plough `parallel_animation` mean and p99 run.  on2, with the highest LA1 side on (6,35), p99 run 14,37 ms is still below the best off (15,09). LA1 on average lower (median 4,20 vs. 4,98), but the separation is maintained at equal load on3 (LA1 4,20) vs. off2 (4,33) — 14,08 vs. 15,52 ms. The same flyby over the same time gives 8 % more frames. The gain of `parallel_animation` (~0,5 ms) is less than the share of employees outside the frame in the total (about half, [base](baseline.md#animation-npc-run--fly)): zone wall time includes blade contacts, mobsi and logic body synchronization, and NPC is divided between threads.

### Fighting and loading: e2e

Ryzen has been busy (`gq`: `nav-pace-v5` batch requests over 24 stream start assessment of quick ~11 application h).  e2e is now Mac, and its Ryzen application has been withdrawn.

| Scenario | host | Outcome |
|---|---|---|
| `load_rewind` | Mac | 4 check, 0 failures |
| `fight_reactions_bandits` (thugs fight with Cavalorne) | Mac | 6 checks, 0 failures |

## Limitations

- Inside the parallel aisle, the look and turn of the NPC head on the delayed neighbor reads the pose to the `N−1` frames old. It's just a view, and it was like that before: the neighbor may not have updated in this frame.
- Without a window, shadow is not counted: without `WorldView`, there is no sun. There's a little more laid off than in the game.
- `rConservative` describes the model box in the binding position. The limb, made by the animation further than 50 cm for it, at the edge of the frame may be late for the frame.

## Nearby NPC off-frame (2026-11-24)

Below are the results of the experiment with skipping poses inside the near zone. The total tolerance of sleep and waiting is outside this zone.

 `AiNormal` policy within a 30 m radius from the hero is responsible for the perception and accessibility of the body. For the calculation of the posture, the appearance of the body or its solar shadow, the radius of 10 m from the camera and the obvious dependence of combat, dialogue and physics are used. The rest of NPC is served by a staff member LOD. He calculates the pose once every four frames and catches up with it before drawing if NPC appears in the frame when the camera turns. For cutting off behind the wall within the frame, a separate floor check is needed. Being a member of a room does not replace it.

In the game contract on Ryzen, the waiting NPC in 26 m from the hero remained in the game `AiNormal`. Behind the camera, his posture was postponed, and the beam still found the capsule. The camera's turn from the spot revealed NPC and caught up with the pose in the pre-frame passage, to the next tick of the world. The same check confirmed the return of the bodies and postures of a distant sleeper and two awaiting men. The magazine is in `/mnt/shared/gothic-ai/npc-near-view-20261124/output/contract.log`.

 `fight_reactions_bandits` windows on Ryzen have been tested by 6  6. Measuring CPU savings for near NPC and checking the concealment behind the walls were not included in this run.

### Price in the forest and the center of Khorinis

 Ryzen compared the old `AiNormal` mandatory posture rule to 30 m from the hero and the new visibility rule to game exceptions. One diagnostic binary, four-frame LOD work period, same base, two `NW_CITY_MERCHANT_TRADE_04` market angles, and one point in the forest. Two pairs in normal and reverse order took a total of 214,7 from the game in line `quiet`. On the market, the coordinates of the hero coincided, in the forest the spread was up to 1 cm. The posture counter includes the preframe dogon. All CPU zones in NPC include tics, level selection, perception, preparation, and synchronization of bodies. The step of general physics does not have a separate zone NPC.

In the table, the average of two values of each statistic calculated for individual launches, in ms per frame.

| Scene | Positions, medium | CPU NPC, P50 | CPU NPC, P95 |
|---|---:|---:|---:|
| Forest | 0,810 → 0,846 | 3,481 → 3,562 | 4,052 → 4,212 |
| Khorinis Centre, Market | 0,927 → 0,902 | 4,201 → 4,056 | 4,941 → 4,716 |
| Same market, side angle | 0,922 → 0,901 | 4,127 → 4,023 | 4,855 → 4,707 |

In the market, all 17 NPC policies `AiNormal` updated the pose in each measured frame of both versions. In the first angle, seven of them remained outside the camera field, in the second — 13. The decline of P95 CPU NPC on the market on 0,450 ms in the first pair decreased to 0,001 ms in the reverse pair. In the lateral perspective, the passage time of the poses decreased by approximately 0,02 ms in each pair, with the same number of updates of the near poses. In the forest, poses went up in price in both pairs on 0,043 and 0,029 ms  P95 CPU NPC increased by 0,115 and 0,204 ms. In forest control, two or three near poses per frame were updated, with a new edit - two. Savings from skipping near postures at these points were not confirmed.

Profiles, camera script, binary hash and measurement source lie in `/mnt/shared/gothic-ai/npc-near-view-cost-20261124/measurement/` and `/mnt/shared/gothic-ai/npc-near-view-cost-20261124/measurement-repeat/`.

### Operations inside the tick and passage of postures

One quiet run on Ryzen took 62,17 s The route repeated the same three points. Profile gathered 798 frames in the forest, 907 in the market and 784 in the side angle. The times of nested transactions were removed in every eighth passage with subtraction of nested zones. The main zone table shows the average time on frames without nested timers. The time of the general step of physics is not distributed over the NPC.

| CPU-zone, ms/frame | Forest | Market | Side-side market |
|---|---:|---:|---:|
| tic cycle Full and Simplified | 2,074 | 2,249 | 2,276 |
| Passing poses and catch up before drawing | 0,873 | 0,891 | 0,927 |
| Selection of Simulation Level | 0,346 | 0,342 | 0,339 |
| Preparation and synchronization of physical bodies | 0,349 | 0,399 | 0,400 |
| Publication of melee bodies, contacts and logical body | 0,153 | 0,159 | 0,163 |
| Politicians, Near Triggers, and Perceptions | 0,045 | 0,076 | 0,077 |

In the footage, the detail cycle of tics took 2,81 ms in the forest, 3,13 ms on the market and 3,17 ms on the side. Due to the cost of small timers, the following table shows the order of costs inside the measuring assembly. From these numbers, you can not directly derive savings in the staff frame. `MoveAlgo::tick` it is also called in NPC with simplified motion, where the function has an early output.

| Surgery inside the tick, ms with timers | Forest | Market | Side-side market |
|---|---:|---:|---:|
| `MoveAlgo::tick` | 0,625 | 0,806 | 0,795 |
| Selection of traffic mode, route execution and turns | 0,201 | 0,158 | 0,178 |
| Quiver, lips, gestures, blinking and effects | 0,412 | 0,453 | 0,456 |
| Combat checks, body condition and spells | 0,359 | 0,425 | 0,427 |
| Discussion of events and animation layers | 0,139 | 0,144 | 0,152 |
| Line of action and routine | 0,107 | 0,138 | 0,152 |
| These are the challenges of the schedule through `invokeRoutine` | 0,003 | 0,002 | 0,004 |

 `Npc::tick` code outside nested zones had 0,64–0,72 ms. There also settled overhead costs of timers. The preparation of the logical body and the dogon postures inside the tics took about 0,03 ms. Bypassing NPC, checking tolerance to tics and measuring equipment around individual calls took 0,25–0,30 ms.

In parallel passage, `Pose::update` positions took 49–51% of the total working flow time inside `Npc::updateAnimation`. The binding of equipment and other objects to bones took another 15–16%, the staging of stops — 3–5%. The time of workflows is not added up with the duration of the frame.

In the side-view of the market, all 13 near NPC outside the camera field had a specific reason to update the pose. Nine had a kinematic `livingBody` body, including three within 10 m of the camera, and four others interacted with objects `mobsi`. Mainly among the seven NPC outside the camera field, three had a physical body model, four had a physical body model — `mobsi`. For the part, the shadow check, the reserve around the boundaries of the body and the proximity of the camera were simultaneously triggered. The fight and dialogue at these points did not keep any postures out of the camera field.

Sources of timers, cause notes and profiles lie in `/mnt/shared/gothic-ai/npc-cpu-breakdown-20261124/measurement/`.
