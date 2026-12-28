# Eh3. Long-range NPC without a physical body

Study from 23 November 2026. Code was checked `d0c11d807`. The standard for E3 - accepted daily run E2.3 s seed 73106. The following numbers are obtained from his archives. [Checks E2.3](e2-free-points.md#retesting-e23-after-review)

I propose to leave the existing `Npc` in the world with its identity, routine and state. Confirmed distance activities may lack a physical body. Line change, arrival and vacancy of the place advance the order of events. When approaching, the player meets the character in the phase to which he managed to reach. For the first pilot, a NPC already sitting at the campfire is suitable. Same fire gives the next test to return the body in the middle of the way.

## The engine to A3.1

- **Simulation level and perception are assigned separately.** `Full` acts in close 64 m pieces around the hero or camera. Entrance to the ring occurs within two pieces on each axis, exit - after the third. Behind the ring goes on `Simplified`.  `AiNormal`, `AiFar` and `AiFar2` perceptions use the 30 and 60 m boundaries of the hero. Far NPC may be in the frame. [Level designation and policies](../../../Jivat/common/world/worldobjects_walk.cpp#L13) · [Streaming rings](../../../Jivat/common/world/chunkresidency.cpp#L92)
- **The body is still alive.** `WorldObjects::tick` causes `Npc::tick` and at the level `Simplified`. When switching to graph motion, the engine leaves `NpcItem` for rays, combat and perception, and when returning to physical movement, checks the support with the beam and continues the saved path. Animation has its own passage and takes visibility into account. Open-ended PR #1435 reduces the frequency of distant tics. [Tick of the world](../../../Jivat/common/world/worldobjects.cpp#L540) · [Transmission of traffic](../../../Jivat/common/world/objects/npc_movement.cpp#L127) · [Animation Passage](../../../Jivat/common/world/worldobjects.cpp#L944) · [PR #1435](https://github.com/kaifaty/GothicAI/pull/1435)
- **The schedule, active state and physical posture are already different.** `currentRoutine` it takes into account the midnight and the intervals between the lines. `endTime` end-time. `tickRoutine` ends the line on a permissible bar and takes into account the current goal and speech. `FpLock` owns a specific free point and wakes up those waiting after the last owner leaves. In the preservation already have coordinates, path, queue, condition and lock. [Clock and line change](../../../Jivat/common/world/objects/npc_routine.cpp#L155) · [Lock the point](../../../Jivat/common/world/fplock.cpp#L12) · [Conservation NPC](../../../Jivat/common/world/objects/npc_save.cpp#L26)
- **There are already reference data to continue the movement.** The graph stroke retains the position on the edge and calculates the progress on it, and takes the height from the profile `WayHeights`. It is inferior to physics at the wrong support or site. `NpcLogicalState` predicts the posture and clock in the shadow of the real body and checks with it. A separate `society-core` plays out the routine in turn of events and assesses the position on the path. When matched on 370 by people outside the transition windows, the state matched in 99,76% marks. When self-propelled occupations were excluded, the position was within 10 m in 99,77% marks. Median error time on 531 transition was 0,37 game minute (p90 2,17). In the transition windows, the condition 10 m passed in 89,43% marks. This reconciliation is suitable for planning, the point of return of the body must be checked separately. [Graphic movement and logical state](../../../docs/world-streaming-npc.md) · [Parity of the society test bench](../../society/2026-11-05-routine-parity/README.md#outcome)

## What you see in the daily standard

`NEWWORLD`, `auto`, streaming, 1440,003 game Minutes, 289 Samples, 1052 NPC without Hero. Archives `/mnt/shared/gothic-ai/npc-events-e23/day-96edfff5d3ce/` contain `npc-day.json`, `npc-day.csv` and `npc-day-events.csv`. SHA-256 mark-book — `078cb46e238cfe1d399e31cb840b0a8ba1379bb2c5f0b8cff9f58554a3aee9cc`.

| Observation | Value |
|---|---:|
| `Simplified` late-day | 779  1053, including the hero in the denominator |
| Challenges to NPC 's tick on `Simplified` | 139,44 million from 188,23 million (74,08%) |
|  `Npc::tick` time on `Simplified` | 334,40 from 508,54 s (65,76%), average 1,87 ms per tick world |
| Challenges in `Simplified` with a sign of native combat movement | 85,71 million from 139,44 million (61,47%) |
| Five-minute markings `Simplified` / `far2` | 225 554 from 304 028 |
| In them, a live NPC executes one of the 12 event lines and the queue is empty | 19 921 |
| They sit on their free point of fire, without mobsi | 3787 mark 23 NPC |

For the last two lines, the name of active `ZS` was compared with the name of the state in the order bar, `alive=1` and `queue=0`. For the fire, `body=11` (`BS_SIT`), `on_fp=1`, the name FP with `CAMPFIRE` and the fire were additionally checked `mob=-`. This is the size of the observed sample for the pilot. Actual suitability will be determined by visibility, employment and external activities. The combat traffic counter includes NPC with weapons in hand and monsters in mode `Fist`. Sum `Npc::tick` it shows where time is spent, the savings of3 measure the comparison of implementations. [Conditions of combat traffic](../../../Jivat/common/world/objects/npc_movement.cpp#L19)

 `BAU_943_BAUER#0` `ZS_SIT_CAMPFIRE` starts in 772,093 minute. On the 780-th he walked on the road to **34,84 m** from the future seat, on the 795-th continued to go in 2,68 m from him.  800 was already holding `FP_CAMPFIRE_NW_FARM2_REST_03` and sitting down.  20:52–05:00 line crosses midnight. In this case, the value of `ZS` is suitable for checking the schedule, for putting the body you need a position in the way or a specific occupied place. [Fire-shooting in the A2.3](e2-free-points.md#retesting-e23-after-review)

## Approaches in other engines

- **Unreal MassGameplay** separately specifies the level of simulation and representation of the essence. Submission may not be available. When changing the level, the presentation subsystem issues or takes Actor, and the entity simulation has its own refresh rate. For us from here are useful separate rules of the appearance of the body and the promotion of the occupation. [Documentation Epic](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-mass-gameplay-in-unreal-engine)
- **Warhorse** describes AI of different levels of detail for the world of almost 2400 NPC in Kingdom Come: Deliverance II. The goal is to keep routines and reactions to the player away and to minimize the dependence of scenarios on the level of simulation. For GothicAI, this is an argument to keep a reference to NPC when the body appears and is removed. [Report by Petr Smrcek](https://gdcvault.com/play/1035718/)
- **OpenMW** separately limits the frequency of processing AI over distance and promotes packets while waiting. At a permissible distance, `AiTravel::fastForward` carries the actor to the target of the package and adjusts the position on the support. On the road, NPC must continue from the calculated position at the current edge. [Actors' processing](https://github.com/OpenMW/openmw/blob/90a7266c865f4af5e89009ff98fbfdd2665cca39/apps/openmw/mwmechanics/actors.cpp#L1586-L1615) · [Promotion during rest](https://github.com/OpenMW/openmw/blob/90a7266c865f4af5e89009ff98fbfdd2665cca39/apps/openmw/mwmechanics/actors.cpp#L1927-L1969) · [Moving the way](https://github.com/OpenMW/openmw/blob/90a7266c865f4af5e89009ff98fbfdd2665cca39/apps/openmw/mwmechanics/aitravel.cpp#L126-L136)

## How to maintain routine and return the body

```mermaid
stateDiagram-v2
    state "Body in the world" as Live
    state "Disruption without a body" as Far
    Live --> Far: Вне зоны наблюдения, фаза поддерживается
    Far --> Far: Смена строки, ход, приход, освобождение места
    Far --> Live: Приближение, внешний запрос или фаза требует тела
```

1. **Leave one copy NPC.** The same `Npc` saves `C_NPC`, world references and VM, inventory, health, string and active state. For a stationary occupation, position, direction, posture, one existing `FpLock` and line term are sufficient. We're taking the collision body down. Position and hours of class are available. The place holds the same NPC. Body creation is related to `Npc::setVisual`, `NpcItem` has RAII removal from physical list. Before activating the mode, an audit of inputs requiring collision is required. For example, `collosionCenter()` refers to `centerAsym()`, which denotes the body. [Creating a body](../../../Jivat/common/world/objects/npc_visual.cpp#L46) · [Removal and requests for conflict](../../../Jivat/common/physics/dynamicworld_npc.cpp#L12) · [Search for a copy by reference VM](../../../Jivat/common/game/gamescript.cpp#L1545)
2. **Move the clock by the events.** The end of the line is taken from existing lines `currentRoutine/endTime` on `world.time()`. Motion and posture use `tickCount()` simulation clocks like current speed and gestures. When the stroke is supported, the current `WayPath` segment, the edge portion traveled, the time and speed mark are sufficient. Calculate the progress from the past tense, take the height from the verified support profile. At the end of the rib, arrival, change of line and release of the place, the corresponding event is executed. Moment of capture FP must be the same as2where the move command can fix the point on the way. The last owner releases her through `FpLock`, which wakes the waiting ones. To wait without a body, this event must fall to the executor of the schedule. When the end of the line and the arrival coincide, we maintain the order of the2including a queue of course that may delay End. [Ridge-driven traffic](../../../Jivat/common/world/objects/npc_movement.cpp#L549) · [Capture point at the start of a turn](../../../Jivat/common/world/objects/npc_aiqueue.cpp#L116) · [Order A2](../../../Jivat/common/world/objects/npc_activityevents.cpp#L81) · [Two times](../../../Jivat/common/game/gamesession.cpp#L408)
3. **Return the body to the frame and before the interaction.** Level up is oriented towards logical position, proximity to the hero and camera and stock up to visibility. When moving NPC, you need to take into account the output of the segment into the active region, when moving the camera - the turn and jump of the view. `ChunkResidency` it gives you a camera, a hero, a preemption and a hysteresis. Its Near ring already uses these positions, and the threshold for the appearance of the body must be tied to the actual visibility of NPC and the range of interaction. Before publication, restore the body at the calculated point with a check of support, direction and stable posture or continuing movement. The engine already has a `catchUpAnimation` pass after the camera shift and before rendering. To appear in the frame, he gives a place to check the finished posture. Collisions for rays, target selection and interactions are needed earlier, before the first such request. On a busy FP, use the same lock. Recovery of the continuing phase is handled as a continuation, with zero repeat Init, input animations and sound tags. Hero teleport and download require NPC to be prepared at the destination before the first observed frame. [Streaming focus update](../../../Jivat/common/world/world.cpp#L330) · [Visibility in the animation aisle](../../../Jivat/common/world/worldobjects.cpp#L930) · [Step play and frame](../../../Jivat/common/game/simulationstep.cpp#L26)
4. **Return the body upon request of the game.** An external command like `AI_StartState`, the target of the interaction, the fight, the line, the fall, the changed passage, or the missing support require the body to be returned before processing. The coordinate value used by a script or NPC search should be relevant even in the distance. Hand gestures and stances on WP change the overall RNG and stored locales, in NotR the hands have a story call. Objects and mobsi add their own states, attachments and animated events. These cases are currently being conducted by the current contractor. When changing the world, sleep and `Wld_SetTime`, the timeframes are recalculated after setting the time. Check that the deadline refers to the current line and path if the game is rewinded or the session is interrupted. `resetPositionToTA` clears the queue, removes the lock, puts NPC on the WP schedule and causes an update when inserted. The conventional approach continues the current phase. [Entrance VM](../../../Jivat/common/game/gamescript_externals.cpp#L538) · [Searching for the world](../../../Jivat/common/world/worldobjects.cpp#L1094) · [Rewinding time](../../../Jivat/common/world/world.cpp#L1253) · [Discharge to the point of order](../../../Jivat/common/world/objects/npc_motion.cpp#L143)

To save, the first pilot must record the same seated NPC state as a regular game. When downloading, raise the level on the current camera and hero. To check that the existing `GoTo`, `WayPath`, coordinates and clocks are sufficient to continue from the same edge. The threshold of the mode activation is determined by the appearance and the longest return of the body in a short window run. This measurement will give the real number of suitable NPC along the route.

## First pilot and reception

**Eh3.1. Fire in pose `BS_SIT`.** Take a job started and lawfully held with an empty queue. When NPC returns, it is already sitting on the same FP. At the end of the line, the engine is enough to wake it up before leaving the pose and transfer the next step to the acting performer. The contract in both modes checks for collision beam, one seat owner, the same posture when approaching and after loading save made away. The Init repeat must be zero. Existing inspections of E2.3 continue to check for the up and out of space after interruption and end of the line. Enter into an existing game contract in both modes, one screenless run up to 8 minutes on the latest time of this contract (423 s a slasher). [Contract E2.3](e2-free-points.md#retesting-e23-after-review) · [Classroom productions](../../../Jivat/tests/npc_activity_world_fixture.h)

**Eh3.2. Approach to the same fire.** Maintain a familiar path with a proven foothold. In one route, check the return of the body on the go, while waiting for a place and in a pose by the fire. On the transfer, save the edge and progress, allow the shift along the path within one standard simulation step, and separately check the height and absence of jumping over the obstacle. The first visible frame, camera turn, hero jump and re-entry across the border require a ready-made body. In the journal add the causes of the return of the body, the number of physical bodies, repeated Init and conflict places. Measure the price of mass body return (p95/p99 of the world tick) together with the share of NPC that is available mode. From the profiles of E2 match up FP, arrival time and zero new passes or stuck. In A3 add position and phase check on the first visible frame. [Current transition Full/Simplified](../../../scripts/bench/npc-tier-transitions.bench) · [Profile of dot-level activities](../../../scripts/bench/npc-day-parity.tolerances-points.json)

For A3.2 one extension of the contract is offered before 8 minute after the review one full day with seed 73106 and one window-show on Ryzen up to 4 minute. Control - Save the day E2.3on Ryzen they've taken 19 min 36 windowless. Screenless run according to the rules of the project goes through `gq` on dev-ubuntu, Ryzen serves as a backup. Waiting for the queue is considered separately. When comparing the price, keep the same frequency of the distant tick if it enters by then #1435. [Rules for running](../../../docs/compute.md) · [Summary E2.3](e2-free-points.md#retesting-e23-after-review)

## Implementation of E3.1

The pilot is only included in `auto` for the confirmed event form of the campfire `Simplified`. Withdrawal is possible after entering a stable `S_SIT`, as long as NPC holds the single lock of its FP and the queue is empty. A sitting NPC saves graphics, routine status and data for normal preservation. Physical capsule and virtual controller removed from simulation. Intimacy mode, camera visibility and external commands return collision for the same owner. At the end of the line, the regular line of getting up and leaving continues. [Current scheme](../../../docs/world-streaming-npc.md) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Checking for Ryzen

The `8d8885fdc` contract used the Enima (`BAU_944_EHNIM`) and its `FP_SIT_CAMPFIRE_PAUSE_02` point in the `NEWWORLD`. The hero was moved between `NW_FARM2_FIELD_03_B` and `NW_BIGFARM_SHEEP2_02`. Contract tested `Simplified` before long-range conflict request. The first performance with an observer in the city still fell into the square ring Near and left the level of the game `Full`.

| Verification | Result |
|---|---|
| Away, events are off | The beam still finds Enima. The seat has one owner. |
| Away, events included | Body removed, beam fails to find Enim. The same NPC holds one armour and retains `S_SIT`, coordinates and rotation. |
| Camera leap and hero approach | The body returns before drawing or when changing the level to the near. The beam finds the Enima again, the dot and the same posture. |
| Downloading a normal save made away | The point, one owner, the original coordinates, the turn and the `S_SIT`. After the approach, the collision is again available. Repeated `Init` — 0. |
| The other three forms are E2.3 | In event mode at folded hands, racks on WP and `PEE` on 0 inputs to the VM Loop. |

Game magazine — `/mnt/shared/gothic-ai/npc-events-e31/candidate-4/contract.log`. The independent route of the island was in a clean environment.  60 from game time recorded 4 border crossing, 14 piece downloads and 5 unloadings. `strace` I have not found any recourse to forbidden ways. Report — `/mnt/shared/gothic-ai/e2e/e31/island/run-20261122T214318-60378/output/report.json`.

Regular window inspection `load_rewind` I've been through the same assembly 4 from 4 check-up 1 min 23 s The game rewinds to 30,243 game second. After downloading, `npc_views`, `story_world` and Q were re-appeared `npc_died`. Journal and print of the launched binary - in `/mnt/shared/gothic-ai/npc-events-e31/rewind-8d8885fdc/`.

## Implementation of E3.2

On the approach to the fire, the engine can remove the physical body after building a support profile. When removed, it compares the height of the legs with the support of the beam and allows the difference to 5 cm. Graf continues to update the coordinates on the profile. The engine updates the position for the rays when returning the body and for recording the usual saving. In the transition to physical movement, the goal, the remainder of the path and the position on it are preserved.

While the candidate is busy, a standing NPC without a command awaits the point release event. Before the queue is completed, the engine returns the body. If the path allows graph motion again, the body can be removed in its confirmed area. At the end of the approach and with normal movement, the body returns to the treatment of the new phase. [Current behaviour](../../../docs/world-streaming-npc.md#eh32-road-to-the-fire)

The game contract leads Enim to `FP_SIT_CAMPFIRE_PAUSE_02` through `NW_FARM2_FIELD_03_B`. It checks the actual move without the capsule, the return of the body on the same edge when the camera jumps and the hero approach, the height above the support, the wait for the occupied place and the capture after his release. [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Checking the route to Ryzen

On the `ae2060d42` assembly, Enim went from `NW_FARM2_FIELD_03` to `NW_FARM2_FIELD_03_B`.  `FP_SIT_CAMPFIRE_PAUSE_02` initially held the control lock. At the first check before correcting the legs Enim were on 19,16 cm above the support. The profile maintained the height of the beginning of the site. After checking the support when removing the body, Enim made a step without a capsule 4,15 cm for 33 ms. Distinction from the support - 0,00 cm after rounding to hundredths. A spherical inspection along this step found no obstruction.

Pre-frame passage returned the capsule when Enim appeared in the field of view of the camera with 20 m. The coordinates of the capsule, rib, phase and posture coincided. When the hero was transferred to the fire, the body returned to the same coordinates. The first step with ordinary physics remained within the limits of one step of graph motion.

Enim reached the occupied place, lost the collision in the distance in anticipation and returned it at the same point when the hero approached. The liberation of the castle awakened him and he sat down in `S_SIT` on the same free point. Repeated `Init` and double seat captures were 0. Checking the loading from E3.1 it's gone. Full `gothic-placed-items-contract` ended in 6 min 56 code 0. Log — `/mnt/shared/gothic-ai/npc-events-e32/route-4/contract.log`.

The island passed in a clean environment. For 60 from game time, he crossed four boundaries, downloaded 14 and unloaded five chunks. There were no prohibited paths in `strace`. Report — `/mnt/shared/gothic-ai/e2e/e32/island/run-20261122T221119-78465/output/report.json`.

Window `check_walk` on the same binary passed 3 from 3 checks for 2 min 55 s Cavalorne reached the body in the cave, saw it and returned to a distance of 2,96 m from the hero. Magazines — `/mnt/shared/gothic-ai/npc-events-e32/check-walk-ae2060d4/`.

### Daily reconciliation

 `ae2060d42` builds one day on Ryzen without a window. Script used `npcday 1440 5 shared probe`, seed 73106, base of accepted run E2.3regime `auto` and on streaming. The run recorded a 1440,003 game minute for 1013,919 s  289 samples matched 304 028 scores with 1052 NPC without a hero.

Five point classes passed all 12 checks. At the campfires, the arrival time coincided in a 51 from a 51 case with an accuracy of five game minutes. The place matched all 4849 marks with the reservation, and the pose was registered 4842 times in each magazine. Passes, stuck NPC, double classes, expired armor, armor without a living owner and alerts - by 0.

The guard has three additional post marks. In the former coordinates and condition of Vambo on t=480 signed up `FP_STAND_RAUL`, at `MIL_326_MILIZ` on t=840 and t=1110 — `FP_STAND_GUARDING_OV_05` and `FP_STAND_GUARDING_OV_04`. The timing of all 178 guard parishes coincided within the magazine's step.

Magazines — `/mnt/shared/gothic-ai/npc-events-e32/day-ae2060d4/`. Confirmation of accepted run E2.3 — `/mnt/shared/gothic-ai/npc-events-e32/day-analysis-ae2060d4/points.{md,json}`.

## Eh3.3. Download and return of the group

On the E route3.2 three-way NPC perform simultaneously `ZS_SIT_CAMPFIRE`. One comes from the field, the other waits by the fire, and Enim holds the seat. The bodies of all three should be absent. One camera turn checks each person’s collision, coordinates and posture in the first visible frame.

Normal save is recorded before camera turns. After downloading, check the current edge and target of the NPC, the coordinates of the waiter, the pose and the seated armor. The first step should not exceed one step in the column. Place vacancy checks that the waiter has restored the subscription. Repeated `Init` and double armor should be 0.

Budget – one run of a full game contract on Ryzen to 8 minutes without window plus build. One total measurement after the merger – up to 4 minutes on Ryzen without a window. On the same route, we consider the removed and returned capsules and measure the p95/p99 tick of the world and pre-frame passage when returning the group.

### Playing contract Ryzen

Enim sat on `FP_SIT_CAMPFIRE_PAUSE_02`, `BAU_943_BAUER` waited next to them, `BAU_938_BAUER` walked to them from the field. The beam didn't find any of the three until it was saved. The camera revealed the entire group with a 25 m from its center, outside the near radius. One preframe passage returned all three capsules to their previous coordinates. The direction, movement, waiting, position `S_SIT` and the only armor are preserved.

A normal boot restored the coordinates, directions and poses of the three, as well as the current edge and goal of the walking. His first step on the edge to `NW_FARM2_FIELD_03_B` was 2,79 cm. The waiter remained in place and took the seat after Enim left. Repeated `Init` calls and double armour were 0. [Verification conditions](../../../Jivat/tests/npc_activity_world_fixture.h)

Full `gothic-placed-items-contract` passed 6 min 40 with code 0. In the event mode, all four forms of E2.3 left 0 entrance VM Loop. Journal and print of a binary — `/mnt/shared/gothic-ai/npc-events-e33/contract-1/`.

### Measurement of the return of three capsules

One screenless run of `quiet` on Ryzen after `ba15538e2` merger took 37,4 with no build. In the scene with the same participants, a 128 tick was performed on 33 ms with a camera turn to the fire after each tick. Others NPC the world was under external control, as in a game contract. In all 128 replays before the turn, the 3 capsules were removed, and one pre-frame pass returned all the replays 3.

| Passage | p50, ms | p95, ms | p99, ms |
|---|---:|---:|---:|
| Tick session with the world (`GameSession::tick`) | 3,711 | 4,185 | 4,808 |
| Pre-frame passage with the return of three bodies | 0,673 | 0,805 | 0,908 |
| Repeated pre-frame passage with already restored bodies | 0,081 | 0,107 | 0,139 |

Pre-frame pass timer covers `World::catchUpAnimation()` along with an update of accumulated animation. The pair difference with the repeat pass in the same angle was 0,718 ms on p95 and 0,823 ms on the same angle p99.

Control loading in the same run confirmed that the NPC continues on the saved rib with the capsule. Waiting and sitting in the distance capsules again removed. Measurement made on the engine code from `main`, time was filmed in a test production. Source journal, version, measurement diff and `timings.json` — `/mnt/shared/gothic-ai/npc-events-e33/measure-1/`.

## Sleep and Waiting Without a Body

In `auto` NPC level `Simplified` can de-conflict and delay posture calculation if it holds a steady sleep position or waits standing. The bed and the waiting place remain for NPC. The hero's approach and camera turn restore the capsule and pose in the current coordinates. List of candidates is based on existing spatial index NPC. Contract v3 `gothic-native-story-contract --npc-behavior` checks Matteo in bed and two waiting NPC when the camera is approaching and turning, the beam hits and the body returns after the wait.

Ryzen,  `a4f689c8e`, 64 redisclosure of a group of three NPC. Pre-frame passage with the restoration of bodies and postures took 1,41 ms P95. The second pass in the same angle took 0,11 ms on P95. P95 the difference calculated by pairs was 1,32 ms.

On the same old basis, the Khorinis market compared the duration of non-overlapping NPC zones on the same basis CPU. The result includes the duration of the parallel passage of animation. Metrics normalized to one frame.

| Area NPC, medium, ms/frame | Day, control, editing | Night, control, editing |
|---|---:|---:|
| Tiki Full and Simplified | 2,302 → 2,271 | 2,157 → 2,080 |
| Selecting the Simulation Level and Checking the Conditions of Body Removal | 0,327 → 0,368 | 0,346 → 0,435 |
| Politicians, Near Triggers, and Perceptions | 0,082 → 0,080 | 0,072 → 0,069 |
| Parallel passage of animation NPC | 1,531 → 1,493 | 1,565 → 1,492 |
| Combat capsules, contacts and synchronization of logical bodies | 0,331 → 0,323 | 0,334 → 0,321 |
| Preparation of physical bodies and synchronization of ragdolls | 0,409 → 0,400 | 0,401 → 0,364 |
| **Sum of measured zones NPC** | **4,981 → 4,935** | **4,877 → 4,761** |
| **P95 staffing** | **5,869 → 5,538** | **5,434 → 5,466** |

Movement and checks of the support inside `Npc::tick` are included in the string of tics.  NPC has no separate timer in the general step of the physics of the world. The total time of posture update calls on work streams was 17,23 → 17,06 ms / frame during the day and 17,94 → 17,16 at night. This value is already covered by a parallel passage and does not add up again in the final row.

In A/B, the number of postures differed by less than 0,02 per frame. The average time of the measured NPC zones decreased by 0,046 ms during the day and by 0,116 ms at night, with the selection of the simulation level and the verification of the body removal added 0,042–0,089 ms. One pair of measurements and a common counter of deferred postures is not enough to confirm the savings from removing bodies. The two start points differed in 4 cm in X and Z at the same camera angle.

Profiles and game contract are in `/mnt/shared/gothic-ai/npc-far-sleep-wait-20261124/final-results/`.

## CPU NPC woodland

Quiet run on Ryzen on the same setup. The hero stood at one point. The chamber was directed towards the crowns and along the surface. Only previously listed NPC zones were counted CPU. Three modes used a single diagnostic binary. Census was performed outside the animation pass timer. Body boundaries were checked by frustumincluding the faraways NPC behind-the-shoulder.

In the 1 052 NPC group, nine were within 60 m and none of them crossed frustum in either angle. Za 60 I stayed 196 NPC level Full. When looking at the crowns, frustum crossed the 11 boundaries of the far NPC, when viewed along the surface — 162. In current mode, no long-range NPC has been suspended by the new sleep and waiting rule. Six capsules were removed by the same rule at the campfire.

| Mode | To crowns, average / P95, ms/frame | Along the surface, average / P95, ms/frame |
|---|---:|---:|
| Current behaviour | 3,530 / 4,098 | 3,667 / 4,141 |
|  `tier` tics with 33 ms pitch for suitable NPC and postures beyond 60 m | 1,809 / 2,187 | 1,934 / 2,159 |
| Additionally, we remove capsules of suitable long-range NPC with graph motion | 2,093 / 2,382 | 2,031 / 2,276 |

When looking at the crowns, the second mode reduced the average tick time from 1,881 to 0,985 ms and the animation passage from 0,769 to 0,149 ms. In the third mode, the average 293 long-range capsules were removed instead of 6, and the stage of level selection and body clearance increased from 0,286 to 0,540 ms. The general step of physics is not divided by body types. Diagnostic switches are used only in measurement. Contract of gaming behavior for extended thresholds not triggered.

Profiles, census and source of diagnostic binary lie in `/mnt/shared/gothic-ai/npc-forest-cpu-threshold-20261124/output/`.

### Forest without NPC in frame

For the control scene, nine were removed NPC nearer 60 team `clear 6000` and pointed the camera up. In both versions, 1 043 NPC remained without a hero. No NPC body boundaries crossed frustum in the census, the nearest NPC stood at about 62 m. In both versions, rare tics and skipping long-range poses from the previous measurement acted. The second version also translated the long-distance `Full` in `Simplified` beyond 60 m unless they required full calculation because of combat, purpose, visibility, shadow or explicit level fixation. Both versions used the same binary and the same scene. Two runs went 49,75 with no build.

| Mode | Far NPC in Full | Ticks NPC, medium, MS/frame | Level selection, medium, ms/frame | Sum of NPC zones, average / P50 / P95, ms/frame |
|---|---:|---:|---:|---:|
| Rare tics and skipping long-distance poses | 196 | 0,713 | 0,217 | 1,302 / 1,719 / 1,948 |
| Further limited to Full per 60 m | 12 | 0,579 | 0,354 | 1,359 / 1,642 / 1,965 |

Savings on ticks compensated for the increase in the cost of choosing the level. In the laboratory version, the threshold was checked with each tick.  P95 difference in 0,017 ms is obtained in one pair of runs. Playing behavior at the entrance to the radius for this threshold has not been tested. Profiles, census and source of diagnostic binary lie in `/mnt/shared/gothic-ai/npc-forest-empty-20261124/output/`.
