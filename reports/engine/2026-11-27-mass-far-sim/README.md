# Mass-redesign of NPC long-range simulation: a study

Date: 2026-11-27. Status: Research (new – first study). Code `main` `1251e9bbb`. Approved by the user as a direction after negative A/B of existing Society possession on the 10k.

Background [scale-measuring](../2026-11-26-npc-scale/README.md) (10k ~20 s/frame 99% `Npc::tick`), [architecture 10k phase 0](../2026-11-26-npc-10k-logical/README.md) (Society- Stand day 10k for 0,31)c [A/B possession](../2026-11-27-society-far-ownership/README.md) (ON +3,1 s/frame, 0,3 pass – shadow-match does not scale). Verdict: Leverage for 10k The event core, which **lead** distant NPCNot a shadow coincidence; event clearance instead of time-lapse scan.

## Goal

**Clarification of 29 November:** game-play — [a million individual residents 120 FPS](million-at-120.md). Below 10k/33 ms is the historical threshold of the intermediate phase, not the simulation budget or the architecture readiness criterion.

Far NPC (outside the frame and near zone) are simulated by the event data-oriented core: the order of events in turn, the movement on the graph coarse-step, perception on spatial cells, the tolerance of O(1) on the NPC. The nucleus applies the state/position to the native `Npc`; the native engine owns the hero, the near zone, combat, interactions and awakenings. Landmark 10k NPC ≤ 33 ms/Scene (real time) with one character; diurnal parity; town-couple; invisibility (simplification only outside the frame, posture up to the first visible frame).

## How Others Decide (Numbers and Traps)

- **Unreal MassEntity (Mass Gameplay).** Data-oriented ECS: processors follow the chunky archetypes, parallel; structural changes (creation/removal of entities, change of archetype) are postponed in the command buffer and apply in sync points; processor dependencies set the order. LOD simulation (MassLOD) and separate visual representation. [Epic, Mass Gameplay](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-mass-gameplay-in-unreal-engine). Delayed mutations require explicit sync points and deterministic processor order; naive parallel-for on entities with mutations gives races - exactly our barrier B.
- **Unity DOTS/ECS + Job System.** Burst-compiled systems by bunks, `CullUpdateTransforms` retains the /root motion automaton, but passes the /IK bones in invisible. [Unity, CullUpdateTransforms](https://docs.unity3d.com/2019.4/Documentation/ScriptReference/AnimatorCullingMode.CullUpdateTransforms.html). The trap: float determinism in parallel summation; system-order.
- **Genshin Impact (miHoYo, GDC 2021).** Three levels of AI, 30/5 Hz frequencies for module groups, stopping long-range updates, taking work to tasks; 2–3 ms → budget 0,5 ms per Apple A12. [report](https://media.gdcvault.com/GDC%2B2021/20210528_%2BGDC21_shuo_presentation%2B_Final.pdf). Take: independent frequencies of subsystems and stop long-distance; we check our frequencies on local routes.
- **Snowdrop / Avatar (Ubisoft, GDC 2024).** Narrow fast paths + NPC grouping by dependencies for parallelization; in the capital scenes ~40% work NPC - animation, ~60% - graph; execution procedure is separately specified. [report](https://media.gdcvault.com/gdc2024/Slides/GDC%2Bslide%2Bpresentations/Simmons_Joshua_Upgrading_the_Snowdrop.pdf). Take: Grouping by dependency instead of global order; our graph path is already cheap, expensive - time-lapse checks.
- **Assassin's Creed Unity (Ubisoft, GDC 2015).** Massage with cheap movement with spatial partition + pool of full NPC near the player. [report](https://media.gdcvault.com/gdc2015/presentations/Cournoyer_Francois_Massive_Crowd_On_ACU.pdf). Take: pool full of the hero, cheap background; it's our target form.
- **Kingdom Come: Deliverance 2.** ~2400 NPC + level of AI detailing. [GDC](https://gdcvault.com/play/1035718/Supporting-Thousands-of-NPCs-in). S.T.A.L.K.E.R.: two modes, border ~150 m, there is no animation in the distance, movement on the graph, combat formula. [interview](https://www.gamedeveloper.com/game-platforms/interview-inside-the-ai-of-i-s-t-a-l-k-e-r-i-).
- **DetourCrowd / Unity NavMesh.** Corridor + Limited Neighborhood Sets to Avoid; budget asynchronous search. [DetourCrowd](https://github.com/recastnavigation/recastnavigation/blob/main/DetourCrowd/Include/DetourCrowd.h). Related: Neighborhood Restrictions and Search Budget; we have a graph and the heights of the way already have.

Common pattern: **data-oriented layout + event schedule + spatial cells + pool of complete players + deferred structural mutations with deterministic order**. Traps common to all: determinism (float/RNG/conflict resolution order), full awakening (every native reader must wake up NPC before)reading, degeneracy of content at scale (queues for seats).

## What our engine can do (by code; barrier map - below)

- **Society-nucleus** (`common/society/`): event world (queue, not tics), SoA-state (`place/dest/depart/arrive/entry/stateEnd/state/flags`), position of `Paths.along`, order according to the rules of the engine, parity 99,76% marks;  1053 NPC per 2,3 ms 11 053 for 0,31 s  decisions mode simulates capacity/armor/queue (`objectUse/pointUse/routineWait`, `PlaceHeld/PlaceReleased`). **The core is already calculating everything for the reconstruction of the far NPC** — but today it's a shadow and doesn't write `Npc`.
- **Levels/movement/posture**: Full/Simplified piecewise 64 m, graph motion m (`WayPath`+`WayHeights`), logical body (`NpcLogicalState`), cadence (`NpcSimTick`), LOD animations with Dogon `catchUpAnimation`, sleep/waiting without collision. Positions and step Jolt on 10k they're cheap (7 / 1,4 ms) - expensive inside `Npc::tick`.
- **parallelism**:  `Workers` pool (up to 16), parallel passage of poses. Command-buffer/there are no deferred mutations for tics (barrier B).
- **Determinism/parity**: `npc-day-parity` (field by field, tolerances -6c for positions/coverages,)private RNG-flows `GameScript::isolateRandom` journal-key.

## Gaps (Barrier map, file:line in worktree)

The orderly-dependent effects of `Npc::tick` that the master kernel must reproduce or avoid:
1. **Common scripting RNG** (`gamescript_dayrandom.cpp:8-17`): in live `isolatedRandom` game, each throw consumes a single `randGen` in tick order (sorting by id, `worldobjects_walk.cpp:179-187`). Consumers of long-distance calm - routine / gesture bits (`gamescript_socialroutines.cpp:66-70`, `gamescript_activities.cpp:315-355`), not walking. Miss tick sweeps away throw and shifts all late NPC. Bench isolates streams (`npcdayjournal.cpp:310-313`), game - no.
2. **Broney FP/guard** (`fplock.cpp:13-45`, `world.cpp:2130-2171`, `npc_activityevents.cpp:390-486`): FCFS in order of ticks, waiting to wake up on release. The winner is the one who ticks first and attaches.
3. **Mob-reservation** (`mobreservations.cpp:32-109`): FCFS + displacement + expiration;  mob only, not for pure going.
4. **Insert/remove npcArr scripted** (`worldobjects.cpp:686-790`): leave the native, do not resort the array.
5. **Awakenings**: combat (`setTarget`/`refreshMeleeFighter`), damage/perception, fizshum, hero proximity, frame, script commands, change of routine, save/load, `setDayTime` – already release shadow through the `wakeSociety`; the master core must honor the same set and suppress **self-indulgently** awakening when recording.

Combat, melee windows, BloodSpawn, BodyController, attention/lookAt **not relate** to far calm (no target, NoWeapon, >60 m, perceptions are gateways to politics `npc_perception.cpp:75-79`) - only conditions of release.

**The border of parallel work:** with a fixed snapshot of the velocity, position and confirmed static edge, the arithmetic of the next position can be calculated independently.  `implSimpleGoTo` cannot be carried out: `implSetPosition` moves the body and renews the cell, `attachToPoint` changes the employment of the point. Subsequent NPC the same step should be seen by these records in native order. Armor, live targets, RNG, turn, animation and transition to the next edge remain with the native artist.

Lead kernel gaps (why the current society kernel can't write Npc parity-safe) position (export carries the author's `pos`, the native goes on `groundPos`+`groundProfile.heightAt` — y / progress differ, zero parity is unattainable); walking cursor (the kernel knows `place/dest/depart/arrive`, the nativity needs `go2.wp+wayPath+simpleMovement.edge*`); timed states (uniform StartDelay 20 vs. state-dependent perceptual quantized states); class/gesture stage (no `ActivityEvents::Stage`/timer/throw);  FP/armor identity (routine-only core without armor model); bridge RNG (xoshiro kernel randGen game); self-awakening; save/load; (tractable subset – distant calm people on confirmed graph ribs with routine, without combat / interaction).

## Targeted architecture

**Main conclusion of the map:** it is not necessary for the kernel to write a state from its approximate model (this depends on zero parity). Reconfigure **when and how** executes native long-distance, keeping the native performer for accuracy:

1. **Parallel integration of distant calm walking.** Candidate for `Workers` – only calculation of progress inside the confirmed rib. The result can be applied to the original NPC slot if the inputs have not changed.
2. **Order of events.** The routine and gesture bits, general RNG, FP, insert/remove and wake-up armor should keep order relative to the rest of the natives NPC. Sorting the deferred group at the end of the frame is not enough for this.
3. **Event schedule instead of time-lapse scan.** Society-the kernel is not a state writer, but **scheduler**: the event queue (times, arrivals, gestures) tells you which NPC_due_ in this frame. Far NPC does not tick every frame and does not pass a eligibility scan; it is integrated by coarse step over event/term. Tolerance – spatial cells + status flags, O(1) on NPC (64 m cells already exist, `collectLatePoses`).
4. **The native performer is retained.** The position/cursor/armor /RNG counts the native (exactly), the kernel only plans when. Parity: zero profile for RNG/armor/states while maintaining tail order; 6c for coarse drifting positions.
5. **Hero's pool full.** Near zone/fight/interaction/visible – native full tick (verdict D). Awakening – existing `wakeSociety` + set of suppressing self-awakening when possessing.

The reused skeleton is already available: `Workers::parallelTasks` + per-index plan + ordinal tail (animation) delayed mutations (`AiQueue`, `BodyController::deferNative`, trigger/perception/cell queues), `societyDueStep` clock bridge (`worldobjects_npctick.cpp:167-196`), `Pending` core heap.

## Phase and acceptance

| Phase | What | Acceptance |
|---|---|---|
| **A. Parallel integration + event cadence of long-range calm going** | parallel arithmetic of the confirmed static edge, writing in the order of the native tic; cadence kernel-time instead of frame-time; cell-accessibility | daily parity (zero for RNG/states, 6c for positions); npcscale 10k: the price falls on the share of calm walking; town-couple; wake-up |
| **B. Event bits of routine/gestures** |  Loop bits/gestures by kernel timing in the serial tail, without frame-by-frame tickRoutine for owners; throwback RNG fine | parity of ZS/TA coverage and timings (6c offset ≤8 s); inventory-differences with only the certified script-random provenance |
| **C. queues/capacity for disputed states** | smalltalk/mobsi-queues through event capacity/armour model (society decisions `objectUse/pointUse/routineWait`), without frame-by-frame repetitions | parity; npcscale 10k price; degeneration of content recorded |
| **D. Scope 10k content** | build A+B+C, freeze 10k ≤33 ms; scaling of order points/objects under 10k (Separate content task) | npcscale 10k ≤33 ms/frame; parity; squat |

Each phase is behind the switch (default switch), the default switch is the user’s decision. Invisibility: Simplification only outside the frame, posture to the first visible frame.

## Budget

- Study (this note): 0 runs.
- Phase A (prototype): 1 daily parity (OFF/ON) + 1 npcscale 10k + 1 urban  4 runs dev-ubuntu/Ryzen ~60–90 min; repeat only when there is a difference in noise. Over--- Ask the user.
-  B–D phases: individual batches with their own budget after the previous one.

## Risks

- ** RNG/armour parity:** the serial tail must reproduce the sorted-id order of throws and the FCFS armor; any deviation shifts the journal. Gate – zero parity profile on RNG/states.
- **Fullness of awakening:** missed wake = visible glitch or parity break;  `wakeSociety` set already proven in pilots, but leading possession adds self-awakening when recording.
- **Degenerate content limits the winnings:** on 10k/1000-content majority NPC controversially social/mobsi states, not in a quiet walk; tractable subset phase A small in degenerate hospital.  C (phase) and content are needed to win.
- **Volume:** it's a long-distance (redesign B), not increment; each phase is separate and taken separately.

## Journal: Diagnostics of price by class (decisive)

2026-11-27, dev-ubuntu, 10k, hero one, 45 frames, `JIVAT_FAR_CLASS_PROFILE=1` (Simplified-ticks by class of movement, helper `npcfarclass.cpp`):

| Class class | ms/frame | Tikov | μ/NPC tick |
|---|---:|---:|---:|
| **fallback (native-physics)** | **18 798** | 129 750 | **6 520** |
| graph (graph-track) | 31,2 | 264 665 | **5,3** |
| combat | 68,7 | 21 699 | 142,5 |
| mobsi | 9,0 | 911 | 443 |
| other | 0 | 0 | — |
| **Totally** | **18 907** | | |

99,4% the measured **time Simplified** was accounted for by tics classified as fallback **after** `Npc::tick`. The timer includes the whole tick, not just a floor check or collision. In the 2228 journal, the entry "no continuous ground support" and 862 "different floor". Mass arrangement shifts X/Z to ±10 m and seeks support from the top beam; the first road to the count can start on another floor.  `WayHeights` checks for gender continuity, not just a cache record.

### Experience with abstract support - rejected

Tested hypothesis: if the gender profile fails to allow the far NPC behind the scenes to continue the path with linear interpolation of the height.  `society-npc-scale`: 10 000 added NPC total 11 053; one seed, 45 steps, class counters included in both runs.  `frameprofile.csv` average for `world_logic` (45 steps after initial), by the difference of `start`/`end` counters for tiers:

| ps | OFF | ON |
|---|---:|---:|
| The logic of the world as a whole | 21 745 | 3 860 |
| Full | 2 824 | 3 434 |
| Simplified | 18 914 | 418 |
| Including class tics fallback | 18 798 | 284 |

Entrances to fallback 3090 → 48; tics in this class 129 750 → 2016. The ZS histogram matched the finish line, but Full remained 1784 / 1786 NPC:  150 m radius excludes the nearest points of **spacious**, and Full is assigned to cells. Winning all logic – 5,6 times;  0,1 prediction is not confirmed, to 33 ms far away.

Daily Couple – a regular world, 1052 NPC without a hero seed 73106, `auto`, 1440 game minutes. All `6c` tolerances passed: ZS, TA, HP and inventory matched in 304 028 paired slices; p95 stationary - 0 m, maximum deviation of position - 2,2 m. In the control, only two failures of support worked. Strict **failed** reconciliation, and the difference is not reduced to coordinates:

- `NOV_609_NOVIZE#0` moving from `ZS_GOTOBED` to `ZS_SLEEP` to 10,632 game second.
-  `BAU_944_EHNIM#0` 's exit from `ZS_SIT_CAMPFIRE` moved from 1260,0983 to 1260,1629 in eight other game minutes NPC. The composition of all 12 262 events is the same, the order varies even without taking into account the coordinates and time in the comparison key. Stand insulates RNG; the order of the throws of the live game this run is not checked.
- Visibility was checked only when profile failure. Rotating the chamber in the middle of the static rib does not cause re-checking to the next rib. There is no guarantee of support to the first visible frame.

Floor bypass branch removed from code. The city couple didn't run for her. Artifacts on Mac: `~/.local/share/gothic-ai/mass-far-sim/0d4077295-abstract-ground/` - Patch of experience to `0d4077295`jockey 10k, both daily journals and report `abstract-ground-parity.md`.

### Early Distance Checking: Measurement 10k

The first `JIVAT_NPC_PAIR_BOUNDS_FIRST=1` version in `DynamicWorld::NpcBodyList::hasCollision` checked the geometric boundaries of the pair before the reference to the `PhysicsHost`. Contact formula, circumvention order and native walking in case of `WayHeights` failure remained the same. The number of couples that are being moved has not yet decreased. Measurement and daily reconciliation below refer to this version.

**The result: the logic of the world is faster 21,5 times with the same physical tics.** One additional run of `society-npc-scale` on the dev-ubuntu. OFF control - saved `class-10k`, `0d4077295`; ON - same base plus only editing `dynamicworld.cpp` (`4d7e95197`).  `NEWWORLD.ZEN`, seed 73106, class profiling included, 11 053 NPC. ON assembly took 336 s, test bench 55 s, output 0.

| Mean, MS/Step (45 steps after spawning) | OFF | ON |
|---|---:|---:|
| The logic of world `world_logic` | 21 745,0 | 1 010,0 |
| Full | 2 823,6 | 136,6 |
| Simplified | 18 913,5 | 865,5 |
| Including class tics fallback | 18 798,3 | 830,5 |

For `world_logic`, the `frame=67…1534` strings are taken from `frameprofile.csv`; for classes and classes - the difference of meters `end−start` / 45. This is the first wave of movement to the points of order: even inside it, the ON average for the first 15 steps is 235 ms, for the last 15 — 2025 ms. The window average is still 30,6 times higher than the 33 ms.

Reconciliation: all 3090 messages about the transition to native movement coincided in content and order, in the fallback class the same 129 750 ticks. At each step matched the counters of the tiers, their transitions and deferred tics. In both versions of the 1784 Full and 9269 Simplified; histograms of states and orders are the same.  Society `world.json` exports match **casually** (SHA-256 `e8d051d8bec0500f1fc0a12b677bab8a3e28c6b211c64ec99669f58dbe55b1e4`).

 OFF/ON Artifacts and ON Patch Mac: `~/.local/share/gothic-ai/mass-far-sim/{0d4077295-abstract-ground/class-10k,4d7e95197-pair-bounds-first}/`.

### Daily reconciliation of the distance filter

**Both magazines coincided by chance.** One `npc-day-parity` run on dev-ubuntu with `JIVAT_NPC_PAIR_BOUNDS_FIRST=1` (`4d7e95197`) was compared to a `parity-off` run on the same base, without bypassing the gender check. It is a regular world without clones: `NEWWORLD.ZEN`, `auto`, seed 73106,  RNG, 1440 game minutes. `npc_day_parity.py` with the `6c` and `--require-journal-identical true` tolerances passed.

- 304 028  1052 NPC pairs without a hero; maximum difference of coordinates - 0 m.  SHA-256 matched the full `npc-day.csv`, including the hero, and separately `npc-day-events.csv`: all 12 262 events coincided time, order and content.
- In both runs there were two failures to check the support and 1602 tick of native movement after failure. Time of day by magazine: 459 s OFF, 458 s ON; ×21,5 is measured on a mass spawn, not on a regular day.

ON Report and Journals: `~/.local/share/gothic-ai/mass-far-sim/4d7e95197-pair-bounds-first/parity-on/` (`comparison.md`). The default flag is off;  OFF/ON comparisons in the market and in the forest and platform validation on a separate island.

### Local Neighborhood Search in Physics

After the first win, there was 1010 ms/step left. The active body array still bypassed the entire body at each motion sample, sometimes several times in a single step NPC. This passage is visible in [layout](../2026-11-03-streaming-optimisation/startup-profile.md). Frozen bodies are already limited in range X.  `SpaceIndex` stores `Vob`, and physics needs body positions, including *temporary* sample position and rollback.

The second version of the same switch stores active bodies in X/Z cells over 512 cm (`physics/npccontactgrid.h`). The query looks at cells within the sum of radii; among the found slots is the previous accurate check in the order of the array `body`. With several contacts, the amount of normals and the selected NPC. The index is updated when moving, repositioning the last slot to the place of the remote, transitions between active and frozen bodies. Passage of frozen bodies and check of support.

Local check on Mac: from exports `pair-bounds-first-10k/world.json` taken X/Z **waypoint** `start_waypoint` everyone 11 053 NPC. At one request radius 200 cm on the point full brute force  122 168 809 candidates, cells 123 113 (median 9, p95 26); the exact lists of neighbors and their order coincided in all requests. It's a selection test on the distribution of the world, not a game frame time. `check-physics` with the filter turned on, passed, including checking the collision after teleport across the border of the cells, trial movement with rollback, removal and return of the body.

Next measurement is **one `society-npc-scale` on dev-ubuntu, budget to 15 min queue**, with control of the first version (1010 ms/step);  `world_logic`, fallback events and final exports are compared. Market/Forest Route and Island - the Party's Common Acceptance. Local sample data: `~/.local/share/gothic-ai/mass-far-sim/contact-grid-replay/`.

### Phase A - Prototype Walking

`JIVAT_SOCIETY_WALK=1` (default off). The prototype does not depend on the unloading and shadow model. It marks the allowed segment after the native tick, uses the regular phase / time of movement and transfers the work to the short performer in the original position of the bypass NPC. In shorter steps, the controller reuses the term mask of the current dispatcher, rather than starting the second stage. With a normal lockstep 33 ms, positions are updated with the same steps; the gain should give a pass of the general tick, not a rarefaction of the trajectory.  `society_walk_steps`, `society_walk_actors`, `society_walk_returns`, `society_walk_deferred` counters are published in `npcscale stats`.

In the tolerance only live Simplified/Far2 person in a calm walk or run, without a queue of actions, on a confirmed internal area; visibility, shadow and proximity are checked in the remaining segment. Tops, route opening/finishing, class dates, unconfirmed support, interactive activities and special states remain in the usual tick. In the short step, the previous position, walking layer and local animated events are saved; the entry into physics and spatial cells remains native and consistent. No tolerance marker retained. Moving in parallel is not counted yet: first you need to check that the reduction of the general tick really works and does not change the game.

**Short couple, Mac:** `c5bb6e2d1`, 200 clones over the regular NPC, the period of long-range 66 ms, `npcday 1 1 shared`, saving and turning the camera. Before saving ON: 17 NPC, 851 Short Step and 845 Bypasses to Term. By the end: 89 NPC, 2562 short pitch, 2565 bypass, 22 failure in another short step. Both short-sample CSV and final `world.json` matched by byte. Isa 29 442 the records in the save were different `header` and `ai_bridge/session`;  NPC data matched. After reloading both saves, another minute with the total RNG passed a strict reconciliation: ON 5551 has a short pitch and 5533 skip bypass, the final unloadings are again identical. This is not a separate check of the frame of the appearance or impact.

**Days, dev-ubuntu:** 594 977 short steps in the normal (period no skips between steps); `6c` and the strict reconciliation passed, `npc-day.csv` and `npc-day-events.csv` matched byte with the saved OFF 304 028 slices without a hero and 12 262 event. The collision index in this pair is off.

**10k, dev-ubuntu:**  `83f95b43c3c8` binar, collision index included in both variants, 45 steps, 11 053 NPC. ON takes into account 5312 of different NPC and 165 055 replacements for full tics;  65 once the short performer returned the work to the native. Both events matched 3090 events fallback, 129 750 ticks fallback and export `world.json`.

| Medium, MS/Step | Walking off | First ON | ON, right up the rib |
|---|---:|---:|---:|
| `world_logic` | 111,54 | 112,00 | 110,84 |
| Simplified | 84,51 | 84,92 | 83,95 |
| Full | 19,87 | 19,94 | 19,79 |

The second build (`7a004e480792`) also replaced the 165 055 full tics 5312 NPC. All fallback messages, counters outside Society and exports matched OFF again. Improvement relative to OFF - 0,70 ms (0,63%); the difference in individual steps between p10 and p90 – from −5,84 to +5,57 ms. One pair does not confirm a sustainable gain. With the collision index and Society walking turned off, it's about 112 ms a step, but it's a window just after the spawn, not an established mode.

Scripts and raw data: `~/.local/share/gothic-ai/mass-far-sim/c5bb6e2d1-society-walk-a/`.

In the `9d0b26cec` variant, after admission, a short step immediately causes a common one with native walking `advanceSimpleEdge`, without repeating the route analysis. The short check and download on Mac was repeated: the magazines are the same byte, the export differs only in `engine_commit`, the NPC data in the save are the same. The short steps and passes are unchanged from the first ON. Artifacts: `~/.local/share/gothic-ai/mass-far-sim/9d0b26cec-society-walk-direct/`.

**Solution:** the prototype remains off and is not proposed for merger; phase A not accepted at price. Four remote runs were spent, the control of the day was not re-removed. Do not add Workers to the unchanging blind-frame work. For the next step, first separate the remaining price of native tics (especially when the support profile is abandoned) from the cost of accompanying the graph movement the already measured match of behavior allows you to return to the event walk, if the remaining price justifies the transfer of updates between the terms.

[Separate measurement after mass support failure](next-step.md#measurement-result-10k): on 41 the next step of testing the capsule on the geometry of the world - 40,07 ms / step, short walker - 7,84 ms / step. [Same side-stamp](next-step.md#side-support-in-two-positions) at the beginning of the coordinates and in the 200 m from it gave 22 and 2 535 capsule checks, turns +30° and +5°. [In a mass scenario](next-step.md#percentage-of-side-samples-per-10k) this branch had 93,76% checks capsules about the world and 84,00% of their time (33,45 ms/step).

[Passing empty blocks](next-step.md#passing-empty-blocks) weed out 1 602 280 from 2 019 163 point checks of this branch for 41 step. All the corners matched the natives. [Clean metering](next-step.md#the-price-of-empty-blocks-on-a-clean-assembly): **110,84 → 91,64 ps**  45 steps, 99,83 → 78,65 steps after the surge. Before the goal 33 ms on the full window remains 58,64 ms. The flag remains off until general acceptance.

[Skipping long-distance slots `=3`](next-step.md#outcome-of-mass-measurement) I kept my daily journals, but in the first window 10k only the interval was received **161 from 5 312** short-steppers. On all 45 steps, **118,05 ps** vs. 94,94  `=2`; goal not achieved, mode off.

## Limitations

- Cheap - Meaningful 10k content-based ~1000 NPC degenerate lined; content scaling is a separate task.
- Urban 8 ms not treated: Near Active Full-tier Native (Verdict D).
- Invisibility: Simplification only outside the frame; visible LOD (N4) rejected.
- Behavior parity is mandatory: the master kernel does not change the simulation log.
