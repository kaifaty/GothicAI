# D4: Executor of events instead of interview

 2026-11-19 user survey: Madness "– thousands of engine calls; can you control the characters" more modern. The note answers three questions of the "new-first-research rule and" suggests a diagram and acceptance. The decision is up to the user.

## Summary

- **Now it's all about polling.** Every few hundred milliseconds, the class searches for its object and asks if it is busy NPC. End of the schedule line, coming to a point, end of animation - also checks every frame. There are no "object free" or "line out" events in the engine.
- **People with routine are interviewed at any distance.** Far off are perceptions, speech and animation, and the cycle of the lesson is not.
- **Others have long been data plus events:** object carries its occupation, the place is booked, NPC awaits events, distant are considered rude.
- **We have half the right one:** recording of the lesson in the database, a catalog of types of objects with capacity and a queue of events - in the test bench of the society;  `NpcLogicalState` event predictor is written and not used.
- **Cost:** the parity of the day with the original. Instead of it – check tolerances, counters "nobody stuck" and clips on the user’s eye.

## How it works now by (code)

| What | How will he know | Location |
|---|---|---|
| Time to call Loop | time stamp, check every frame; period perception NPC | `world/objects/npc_routine.cpp:161` |
| The schedule is over | `eTime` checks inside the same Loop | `npc_routine.cpp:182` |
| NPC reached | `go2.isClose` frame | `npc_movement.cpp:397` |
| Subject occupied/free | finding the nearest diagram object for each Loop | `worldobjects.cpp:1501`, `game/npcactivityhost.cpp:94` |
| NPC sit down | the action returns to the beginning of the queue until the state of the object is not | `npc_aiqueue.cpp:283` |
| The animation or waiting is over | time-stamp | `npc.cpp:1115` |
| Free point occupied |  `useCount` counter, without notification | `world/waypoint.h:21`, `fplock.cpp` |

- **Our performer D4.1-D4.2 repeat:** for each Loop, object search and body condition question. That's what the parity was all about.
- **Faraway NPC:** further 30 m, perceptions and speech are disabled, further the 64-meter walk piece is replaced by movement on the graph. People's cycles are always going on. Teleport "on the place according to the routine" is only when loading and changing the time of day (`resetPositionToTA`).
- **It looks like it's happening:** passive perceptions, `AI_StartState`, latency triggers, free-point RAII lock, passive `NpcActivityProbe` observers, and `NpcDayJournal::arrived`.
- The engine assesses damage, threat and nude weapons and executes `Init`, `Loop` and `End` warnings for the verified "Crow Night". [Portability boundaries and verification](#human-reactions-to-damage-and-weapons)
- The engine evaluates the hero and enemy through `B_ASSESSPLAYER` and `B_ASSESSENEMY`, retains the original cause of the attack and chooses guild and story greetings. [Reaction](#human-reactions-to-damage-and-weapons)
- For the same program, the engine leads the `ZS_ATTACK` people’s fight, `ZS_FLEE` flight and combat surveillance `ZS_WATCHFIGHT`. Total `B_SETATTITUDE` maintains a constant and temporal relationship NPC. [Fighting men](#state-of-human-combat)
- Combat viewers process defeat and blows through native perceptions. [Fighting men](#state-of-human-combat)
- Native dispatcher handles search, meat collection and form remark. [Transfer rules](#search-meat-collection-and-comment-on-form)
- The engine performs `ZS_GREENTENTACLE` and `ZS_SHORTZAPPED` with the effects stopping. [Tentacles and lightning](#tentacle-retention-and-short-stunning)
- The engine responds to theft and opening of the chest and stores regional crime counters and forgiveness levels. [Theft and chests](#reaction-to-theft-and-opening-of-the-chest)
- The engine checks pickpocket offers in dialogues and applies luck or failure. [Pocket theft](#pocket-theft-in-dialogue)
- The engine takes into account attacking a person or sheep through perception of murder and saves quest exceptions. [Murder witness](#witness-reaction-to-murder)
- **There is no time planner for the world in the engine.** It is at the core of the test bench of society (`common/society/sim.cpp`, "the world of events, not tics"), there is also a catalog: 32 type of objects with capacity and 57 states (`data/society/config.json`).
-  `S1` handlers of beds, book racks, altars and parts of jobs tie the hero through the engine when the subject is occupied by a regular one NPC. The blacksmith handler also updates recipe descriptions from current playlines. For the hero menu, Rockefeller's diagnostic sleep and other handlers available Daedalus. Turning off events or class records returns initial calls.
- The engine completes the working dialogues of the hero and puts the use of the object with the restoration of the look. [Dialogues and subjects](#completion-of-the-working-dialogue-and-use-of-items)
- For the proven program "Crow’s Night" the engine executes 20 handlers of putting on and removing armor. Hero gets double belt bonus to five types of protection. Normal NPC they use basic armor protection. Event switches and class records are returned by handlers Daedalus.
- Equipment events apply bonuses and effects to the rest of the 70 items in the full-time program, including the Fire Amulet, Innos Eye and Water Ring signs. Six paired belts and three sets of artifacts retain the original flags and recalculate the bonus when changing the composition. [Kitts and accessories](#armour-kits)
- In the same program, the usual weapons bonuses from the equipment are applied to the hero through the recording of combat skill. Alric's sword and Morgan's ring change any wearer's one-handed skill. If the assistant record is missing or disabled, the skill change performs Daedalus.
- Seven effects of permanent potions and herbs boost attributes through the engine on a regular item use event. The engine also stores the progress of apple and dark mushroom bonuses. The regular food and potions catalog contains a 71 application handler. The engine executes all 71 for the verified program. [Treatment and Continuous Improvement](#completion-of-the-working-dialogue-and-use-of-items)
- Irdorat's triggers lead the arrival, Orc attack and team's response to the undead dragon's death. They use the old points of appearance, routines and stored marks. [Triggers for Irdorat's team](#triggers-for-irdorats-team)

## How other projects solve this

- **Unreal Engine 5, Smart Objects.** Object Definition – immutable data: places, tags, behavior. Place Life: Free → Booked → Busy → Free. Armor is taken before going to the object; the owner must let her go. When the object is destroyed, the owners receive an event.
- **The Sims.** The object carries its own interactions and checks "is it possible now"; the new object does not require a character code.
- **Kingdom Come.** "Smart areas" and objects give NPC behavior on demand. Layers (background, situation, fight) with a strict priority and mandatory cleaning during displacement. Each object knows how much NPC each behavior holds.
- **S.T.A.L.K.E.R., The Witcher 3, Bethesda.** Long-range NPC is considered simplified ("offline is the level of detail online"). When approaching the player, NPC is put immediately on schedule, out of frame.

**What you stumbled on:**
1. Reservations leak when owner dies, is interrupted or unloaded.
2. Disconnection and destruction of the object are handled differently - owners are notified only one thing.
3. Two in the same spot when "'booked' and" "'occupied'" - two unverifiable steps.
4. Interruption after which the interaction continues.
5. The event has not come - NPC waits forever.
6. Dogon after waiting is limited in time: NPC stand in old places (Skyrim).
7. The far NPC is either not coming or teleported in plain sight.
8. Resume after interruption without checking in which position NPC and what with the object.

## Proposed scheme

**1. Class Catalogue - One Source.** Recording of the lesson from the database (`activities.json`) and the catalog of the company’s test bench are reduced to one: the view of the object or point, capacity, approach, animations, random gestures with intervals. New lesson - a line of directory, without code.

**2. Armoured seats.** At the site of the object and at the free point there are three states: free, booked, occupied. They're owned by one subsystem. Armor is the only way to take a seat; released in one exit, which passes on success, interruption, death and unloading. Liberation wakes up those who wait.

**3. The performer is a small machine on NPC:** go to the Quran and keep it going. Between the steps he sleeps and wakes up from the events:
- reached;
- place vacated or lost;
- timeline is over;
- interruption (perception, conversation, combat) – as now, through `AI_StartState`;
- timer (random gesture, change of posture);
- watchdog timer: any waiting period, after it the lesson begins again with the check of the place.

**4. Time planner for world** — "NPC, time, cause". End of the schedule line and timers become queue records, not checks of every frame.

**5. Long-range NPC – a separate step.** Far from the hero and the camera, confirmed classes are promoted by events without a physical body. In the NPC approach, the body is in its current phase, on the way, waiting or in a busy place. [Research by E3](e3-far-routines.md).

**What's not changing:** state symbols (`Npc_IsInState` in 313 places scripts respond as before,)body state, perception and reaction (remain script to D5), a series of actions as a way to lead the body.

**Expected order of numbers:** reading at the Peupiter per day - 16 parishes. Now 37 973 call Loop; on events - about six events for the parish, about a hundred per day.

## Acceptance

Bystandly with the original does not coincide: the number of shots of the common generator changes, and the magazine of the day diverges entirely. In return:

- **Convergence of the day by tolerances.** For five-minute journal marks for each NPC with an occupation: the same object scheme or the same point, the share of marks "in the lesson" is not lower than control minus tolerance, arrival by the routine line no later than control plus tolerance. Tolerances are calibrated according to natural noise: two runs of the original with different seed.
- **The day's service meter, all zero:** watch timer's on; ownerless; two-man; NPC outside the class longer than the threshold in the class line.
- **Determinism persists:** two runs of one build with one seed give equal journals. Strict reconciliation of the day remains a protection for other tasks.
- **Conservation:** in the middle of class, NPC in the same place within the tolerance.
- **View: In the user's eye:** a couple of clips "original | new" for the pilot lesson of each form (object, free point) and one clip of the hero's approach to distant NPC.
- **Disable switch** return prior performance.

## Workflow

| Step | What | Measurements |
|---|---|---|
| Eh0 | Tool for reconciliation of tolerances over ready-made journals; calibration | 1 day running with another seed, ~12 min |
| Eh1 | Seat reservation, planner, machine gun; pilot: Seven classes already transferred at the facilities | 2  1 e2e, 1 pair of clips |
| Eh2 | Classes on free points (guard, arms crossed, fire) immediately on events, with gesture timers. Exploration and breakdown — [e2-free-points.md](e2-free-points.md) | 4  2 e2e, 2 pair of clips |
| Eh3 | Long-range NPC without a body and return when approaching | [Research, benchmark and pilot acceptance](e3-far-routines.md) |
| Eh4 | Our AI selects classes from the same catalog | post-a2 |

Removal of other activities (remainder D4.2-D4.3) stops at the same time: he would give the same survey in our code. What has already been done is not lost - a recording of the lesson, the choice of "record or script" in `invokeState`, the track and meters are needed by the new scheme.

### E0

Done 2026-11-20, PR #1642 (Codextwo moves).  2026-11-20 user "solution: Yes, start E0". Calibration report — [e0-tolerance.md](e0-tolerance.md).

- **Tool:** `scripts/npc_day_parity.py` considers the same object, the same point, the time at the object, the delay to the object and the list of stuck. `--activity-states` limit state-list.
- **Original noise is small.**  seed 73107 vs. 73106: the same object is 99,993 % (2 mark from 28 898), the same point - 99,36 %, all 905 arrivals to the objects coincided, stuck 0. Classes are almost independent of chance, so the tolerances are strict.
- **Profile** `scripts/bench/npc-day-parity.tolerances-activity.json`: same object ≥ 99,985 %, same point ≥ 99 %, object time within ±1 %, p95 lateness and maximum ≤ 5 game minutes stuck 0. Thresholds approved by the review leader: in the draft "stuck ≤ 1" and only p95 missed substitutions.
- **Meryl tested for substitutions:** removed object, arrival of +30 minutes and arrival of +15 minutes - profile falls on each and calls NPC.
- **What the yard doesn't see:**  5 minutes; object-type; armour counters and watch timer are not available to E1.
- **For the next steps:** `/mnt/shared`  dev-ubuntu not mounted – run with archive goes to Ryzen, ~17 minutes. Sizing is one pair seed; for free points, check the thresholds again on the same journals ( `ZS_GOTOBED` and `ZS_PICK_FP` have a point that is worse than the general one).

### E1

Done 2026-11-20, PR #1654 (Claude pool, five moves, revue Codex).  2026-11-20 user "solution: Yes, start E1".

- **What's working.** Seven classes at facilities (`ZS_SMITH_ANVIL`, `_COOL`, `_FIRE`, `_SHARP`, `ZS_READ_BOOKSTAND`, `ZS_STOMP_HERB`, `ZS_SMOKE_WATERPIPE`) follow events: approach → Armour and landing → holds. Loop fail.  `JIVAT_ACTIVITY_EVENTS=0` switch returns poll.
- **Armour** (`common/world/mobreservations.*`) it's taken after you get to the point, the 10 game minutes, it releases one function. "Business" is the attachment itself NPC; reservations and waiting for preservation are not written. The freeing up of space wakes those waiting for the same scheme nearby.
- **Automatic** (`world/objects/npc_activityevents.cpp`). It wakes up: queue empty, NPC attached or landing failed, seat vacated, NPC disconnected, watchdog (60 game minutes). The end of the line notices the total `tickRoutine` on the perceptual beat, as in a survey. The machine marks its commands and its move during the staging and removes only them.
- **There's no common planner:** there is time for the next awakening NPC. He's gonna need him in A3.
- **City day** (seed 73106,  a5bb21edb)code: Loop calls seven 77 596 → 0, location checks 776. Class Profile – 15/15 without filter and with seven-state filter; the inconsistency of the 3 object from 28 898. Watchman, expired armor, unowned armor, two in place — 0. With a switch, the event log is byte equal to control.
- **Event logs are not equal to control bytes**, and it's accepted by the user. In herbs and hookah NPC goes on the tick earlier: the survey on the last tick once again put the completed `AI_UseMob`. This tick shifts the overall generator.
- **The threshold "of the same object" became the number** — no more than 4 inconsistencies (`max_activity_mob_mismatch`): in a sample of one set of occupations, the proportion of 99,985 % did not allow any.
- **Downloading.** The machine does not touch the saved queue and course. When they are finished, he checks the place once: attached to the object of his scheme - holds, otherwise he looks for a place with armor. The first three variants guessed which teams were saved, "and"the four rounds of the review found new errors; guessing removed by the decision of the lead.
- **Limitations:**
  - the course saved in the middle of the path and stuck after loading remains without a guard period, as in the survey;
  - `AI_StartState` with behavior=0 pass over End, as always in the engine;
  - end of the line does not interrupt the move to the point and waits for other people's commands in line.
- **Clips:** `scripts/bench/smith-anvil-clip.bench`  Ryzen, one run with events and one run with `JIVAT_ACTIVITY_EVENTS=0`. Harad comes from the horn, forks and leaves at the end of the line the same way;  PSNR average of two 48 dB videos as pair D4.1. Slug is outside git: `.bench-out/e1-clip/pair.mp4`.
- **Duty:** contract gaps after the last review recorded in #1591.
- **Lessons for A2.** The budget of two runs of the day is not sustained: three with events and one with a switch came out. The first run ate the difference at the end of the line, the third - edits after the review. In A2 the day is over and the day is over again. Save and load design to code: what is not saved, then after downloading is not guessed.

### E2

Guard, fire, crossed arms, a stand at the route point and PEE switched to events. Together with E1 it 12 from 55 people's Days at the "Night of the Raven". Four new classes performed 0 scripting Loop. [Daily reconciliation, game contract and download](e2-free-points.md#retesting-e23-after-review).

### Eh4. Choosing an AI class

In A1 eh2 accepted 12 event-work. In a normal game, `NpcPlanner` gets a `routine` routine and offers NPC models and habits. Model selects menu item, server calls `npc_act start_activity`, and `Npc::startState` runs class for game minutes. `m5c` checks this path on Xardas. Do4 the menu was based on a symbol and a point of order. The lesson on this symbol could be performed through VM. [Menu of the hour](../../../server/src/gothic_ai/brain/day.py) · [Actions of free NPC](../../../Jivat/ai_bridge/npcobserver.cpp)

In OpenMW, the choice is passed to the performer by a typed package with the explicit cancellation of previous packets. In Unreal Engine, a change of condition interrupts the task through an event. For A4 hence, a clear set of permissible occupations and testing at launch are important. Between model selection and execution, the NPC state can change, and another character can take the place. [OpenMW AI](https://openmw.readthedocs.io/en/latest/reference/lua-scripting/interface_ai.html) · [Unreal Behavior Trees](https://dev.epicgames.com/documentation/unreal-engine/behavior-tree-in-unreal-engine---overview)

In `routine`, we pass a list of actually available event states from the downloaded catalog. Both menus of the hour select their own activities and habits. The selected item sends the previous `start_activity` command to the `catalog_only`. Engine checks request with the current performer before changing queue. Armor, waiting, care and return to routine is performed by the same machine. For your own classes, an empty list on v65 leaves you the choice "of as usual". On the old bridge without a list, the old menu is valid.

Acceptance includes tests of both menus and one window `m5c` on Ryzen up to 4 minutes plus assembly. In the scenario, one proposed activity exists only in VM, and the other is executed by events. Check that the plan selects the event and the current NPC starts it. A direct `catalog_only` request for a VM lesson must be refused, maintaining the current state NPC.

On the `298df1db6` build, `m5c` window on Ryzen ended with 59 with code 0. Passed all 5 checks.  v65 Bridge brings 12 back to event states. According to the given decision `h1`, the scheduler chose `ZS_STAND_WP` `NW_XARDAS_START` for Xardas in 60 game minutes and passed on the game minutes `catalog_only:true`. NPC start-up. The engine rejected a direct request from the `catalog_only:true` on `ZS_SIT_BENCH`After the rejection, Xardas remained in `ZS_STAND_WP`.

`scripts/check.py run` passed 4510 server tests and 85 script checks. Test with live fast model missed when unavailable provider. Magazines, SHA-256 binary engine and source reconciliation — `/mnt/shared/gothic-ai/npc-events-e4/m5c-298df1db6/`. The engine files matched bytely. Server files matched by byte or by AST after transferring two long lines.

### D5. Track and pilot of noise response

`npcday ... trace=VLK_412_HARAD` write the track of one NPC without an observer Daedalus. Transition records contain the cause, phases of the machine, the place and its owner, as well as the first command of the queue after the transition. Record of physical noise indicates the culprit and the way the reaction is performed.  `probe` key adds previous VM counters and detailed throw source. [Keys to the test bench](../../../scripts/bench/README.md#npc-day-parity)

" `a1918ecb7239b6f48cb98dda5e6ff7eb7ab8099085b3d7adec603c1431de641c` 's Night of the Raven program starts `B_ASSESSQUIETSOUND`. With a whole difference in altitude strictly greater than `PERC_DIST_HEIGHT` (1000 cm), the handler returns to check the room and start up `ZS_OBSERVEPLAYER`. Pilot carries this early exit for the event rack with his arms crossed in the holding phase. The threshold is taken from the tested program, and the calculation of the height is common to `Npc_GetHeightToNpc`. For other cases, dispatching of the original processor is maintained. [Noise perception](../../../Jivat/common/world/objects/npc_perception.cpp)

 `ffc70f8f5` benchmark tests Harad on `FP_STAND_CITY_20` with seed 73106 and 33 ms. When 11 m drop before and after loading, the handler is called once. Harad turned to 90°, regained orientation and posture, and remained the sole owner of the post all the time. The difference of exactly 10 m caused the same handler. [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h)

On the `38d26546c` build at the 11 m drop, both episodes gave 0 calls VM. Turning to 90° and returning to the same post matched the benchmark. In both builds, the alignment team appeared via 2013 ms simulation after the noise, and the post was held by one Harad all the time. On 10 I've got both assemblies 9 challenge VMincluding one entrance to the `B_ASSESSQUIETSOUND`.

Both `gothic-placed-items-contract` Ryzen completes with code 0. The benchmark passed 6 min 43 s, candidate for 7 min 5 s Logs, source identifiers, base print and SHA-256 binary lie in `/mnt/shared/gothic-ai/npc-noise-reaction-d5/{baseline,candidate}/`.

Window `crimes` on Ryzen passed 28 from 28 check-up 102 s. including `house_theft`. The `d87c974e7` build contains the same engine code as the candidate. It reduces the preparation of parameters in synthetic check of meters. The synthetic contract of this assembly passed. The magazines lie in `/mnt/shared/gothic-ai/npc-noise-reaction-d5/{crimes,synthetic}/`.

### D5.1. People's reaction to quiet noise

The original `B_ASSESSQUIETSOUND` serves both quiet footstep sounds and physical noise with a known culprit. In the verified "Night of the Raven" he cuts off a whole height difference strictly more than 1000 cm. In the room of the hero there is an additional threshold 250 cm. After that, the handler runs the rules of the room and takes into account the sentry at the gate, important lines, attitude, disguise as a bandit and the visibility of the source. If no test has completed the reaction, it clears the queue and perceptions and puts the `ZS_OBSERVEPLAYER`. [The Way of Sound Perception](../../../Jivat/common/world/objects/npc_perception.cpp)

Physical noise puts a native turn for about two seconds. Both entry points use a single native handler in a verified program. General room rules, masking checks, perception resets and observation phases go through the original functions. The track distinguishes between native input and scripting handler. [Pilot D5](#d5-track-and-pilot-of-noise-response)

Acceptance of one game contract with the original and the candidate in one run (up to 12 minutes without a window). Address cases compare height thresholds, rooms, transition and return with the preservation of the post owner, as well as repetition after a normal loading. One window script `noise` (up to 4 minutes) tests the path from the impact of the object to the reaction NPC. The assembly and waiting of the queue are taken into account separately.

Address contract checks Daedalus Harad's turn to 90° and return to `FP_STAND_CITY_20` via 2013 ms. At the 11 m difference, the original handler entered VM once. Native repeat after download gave zero calls VM. At 10 m, the native handler reached the inspection of the premises. For Hilda, both performers put one transition into observation at the same and different portals. With matching portals, the queue put the general rule of the room, with different - the noise handler himself. At 251 cm indoors, the queue remained empty in both branches. Physical noise immediately triggered the observation, then NPC returned to its routine. The production selects the floor tag that caches the engine and checks the visibility of the guest. Address reconciliation and full contract logs are stored in `focused-r7` and `contract-final` inside `/mnt/shared/gothic-ai/quiet-sound-d51/`.

The first window `noise` was about 1 FPS.  45 has been around 2,2 since the game time, and the post-approach inspection requires 5 with the game time. Repeat on the same assembly `985afac2e` with `RYZEN_DISPLAY_EXCLUSIVE=1` passed 8 from 8 for 24 with on Ryzen. Malet heard the blow, came to the place, completed the inspection, returned to the guard and kept the event in memory. Both magazines lie in `/mnt/shared/gothic-ai/quiet-sound-d51/`.

### D5.2. Status of hero surveillance

In the original "Night of the Raven" `ZS_OBSERVEPLAYER` begins quiet noise, entrance to the room and other reactions. `Init` includes a set of perceptions, puts a look and turn taking into account the sitting posture, says a line after sleeping or leaving the room, and records the delay in 1–2 seconds. `Loop` can once point to a sneaking hero, say a line and send out a warning. If the delay is exceeded, it updates the turn and random interval. At a distance strictly above 1000 cm, it completes the observation. `End` glaze away.

`Init`, `Loop`  `End` is included in the phase manager of the verified program. The engine uses the old symbols, order of commands and random flow. Time, interlocutor, queue and flags of lines use the available save fields. General assistants of perception, look, turn and lines remain challenges VM. Direct entrance from the room and entry through quiet noise use one state. [D5.1](#d51-peoples-reaction-to-quiet-noise)

One address reconciliation and a full game contract in the budget up to 12 minutes without a window are allocated for acceptance. The contract compares Daedalus and the engine for standing and sitting poses, checks the usual load in the middle of observation and return to class. One window `m5c` to 4 minutes checks that the reaction state is still unavailable in the class directory. The assembly and waiting of the queue are taken into account separately. [Scripts e2e](../../../docs/e2e.md)

Address reconciliation on `8a497e977` passed for 25 with Ryzen. `Init`, both `Loop` bars on different sides of the threshold and `End` matched Daedalus in results, commands and throws for the standing and seated NPC. Direct entrance from the room started the observation with the original interlocutor and set of perceptions. A routine load in the middle of a physical noise response restored the interlocutor, the elapsed time, the occasional delay and the queue. After the observation ended with native `Loop` and `End`, and NPC continued its routine. The artifacts of address reconciliation are stored in `/mnt/shared/gothic-ai/observe-player-d52/focused-r1/`.

The `m5c` window on the `1fc9e7bf5` build with the same engine code passed 5 from 5 to 35 with in the exclusive window Ryzen. Catalog showed 24 classes and rejected appointment `ZS_OBSERVEPLAYER`.  `m5c` logs and full game contract are in `m5c` and `contract-final` inside `/mnt/shared/gothic-ai/observe-player-d52/`.

### D5.3. Entrance of the hero into the room

`B_ASSESSENTERROOM` decide how NPC reacts to the hero in the room. In the common room, he can start `ZS_OBSERVEPLAYER`, in the private, he can start `ZS_CLEARROOM` to ask the hero to come out. These solutions use the state and attitude of NPC, the affiliation of the room and the visibility of the hero. When checking a hero in a private room, the handler drops the common flag of the exit line before checking distance and relationship.

The engine applies this rule inside the response to quiet noise and when calling from standard scripts of perception. The perception of the entrance goes through `B_ASSESSPORTALCOLLISION`The character's perception is through `B_ASSESSPLAYER`. Admission is verified by the Crow "Nights imprint" and existing event and record switches. The commands are in the NPC queue with the source symbols and the interlocutor. Room exit processing in `B_ASSESSPORTALCOLLISION`, `ZS_CLEARROOM` phases and common scripting assistants are executed in VM. [Engine handler](../../../Jivat/common/game/gamescript_rules.cpp)

The acceptance plan included one full `gothic-placed-items-contract` on Ryzen (up to 12 minutes without a window) and a window `crimes` (4 window budget minutes). In the contract, the source and native handlers are checked in one run by transition, queue and perceptions.  `crimes` screenplay tests residential reactions in the normal game path. The assembly and waiting of the queue are taken into account separately. [Scripts e2e](../../../docs/e2e.md)

 `BL` Controller Changed Importer's Imprint to `3d0592b0bba6…`.  `content-convert resolve-base` staff prepared the base `5863bffb25af…` in the cache of the task Ryzen. Lists and checksums of all 21 archive and 257 individual files matched the D standard5.2. Previous base halts inspections before world launch.

The full `3f43d2ed5` contract passed for 7 min 34. When entering through the regular `B_ASSESSPORTALCOLLISION`, both branches gave one call at the track.  `B_ASSESSENTERROOM` ’s bytecode login counter shows one entry for the original and zero for the candidate. In the common and private rooms coincided queue, goal, mode of transition, perception and flag line. With a quiet noise in the private room coincided transition to `ZS_CLEARROOM`. The friendly NPC flag dropped, and the queue and perceptions remained. The contract retested the normal download in the middle of `ZS_OBSERVEPLAYER` and the return to routine.

Two launches `crimes` on `3f43d2ed5` passed 15 from 16 tests achieved for 46 and 35 s Thefts in Lobart and Matteo's homes and out of the trunk have gone. Lobart field attack recorded with empty witness list. Control on the same source and the same base returned scripting `B_ASSESSENTERROOM` for all the entrances and received the same 15 from 16 for 37 s The same failure is found in the 6 regression journal by streaming motion, up to D5.3. Control editing exists only in the copy of the assembly. [Previous rejection `crimes`](../../../docs/world-streaming.md)

Window `noise` base-assembly `3f43d2ed5` passed 8 from 8 for 23 s. Malet heard the impact of the object, checked the source and returned to routine. Four launches took a total of 141 from the window. Logs, database print, SHA builds of the contract and control edits lie in `/mnt/shared/gothic-ai/enter-room-d53/`.

### D5.4. Requirement to leave private premises

`ZS_CLEARROOM` puts perceptions for the owner of the room, warns the hero and after his departure returns NPC to routine. Hostile NPC launches attack after initial integer time threshold. The `B_EXITIFROOMLEFT` rule takes into account the belonging of the room and is applied on the status bar and when changing the hero's portal.

For the proven program "Crow’s Night" the engine executes three phases of `ZS_CLEARROOM` and the rule of care. Expectation, reaction participants, queues, and perceptions use existing save fields. The general handler of the transition through the portal, the response to the conversation in the private room and the general assistants are executed in the VM.

Acceptance provides one `gothic-placed-items-contract` with reference and native productions (up to 12 minutes without a window) and one window `noise` (up to 4 minutes). The contract checks the standard perception of the entrance, warning, escalation threshold, exit and return to routine. Regular loading is checked in the middle of the reaction. The assembly and waiting of the queue are taken into account separately.

The full `8dadf6b30` game contract passed for 7 min 43 code 0. For a neutral and hostile owner, commands, purpose, perceptions, warning and care matched. Native phases and care handler gave zero inputs to the bytecode of these features. A regular download saved a guest, a timer and an incomplete warning. After the hero left NPC returned to routine.

Window `noise` on `362d79f04` passed 8 from 8 check-up 33 coded 0. The game code of both builds is the same. The journals and checksums are in `/mnt/shared/gothic-ai/enter-room-d53/contract-d54-r2/` and `/mnt/shared/gothic-ai/enter-room-d53/noise-d54/`.

### D5.5. Transition between rooms and the owner’s response

The engine performs `B_ASSESSPORTALCOLLISION` and `B_CLEARROOMTALK` in the tested program "Crow Nights". Transition first applies the entry rule. If it missed an event, the handler checks visibility, previous premises, guild relationships and the presence of NPC, which already expels the hero. The witness keeps the exit mark and begins the observation or launches the initial attack. The owner of the occupied premises repeats the warning when trying to talk. The decision to attack and the staging of the fight use common script rules.

The contract compares the queue and exit mark after changing the portal, alerting the neutral and hostile owner and executing the bytecode. Check budget – one `gothic-placed-items-contract` to 12 minutes without window and one `noise` to 4 minutes with window.

Both checks went through `36ba0a71a`. The full game contract took 7 min 49 s Reconciliation confirmed witness reaction, surveillance queue, two owner warnings and return after download. Window `noise` passed 8 from 8 to 24 s The journals are in `/mnt/shared/gothic-ai/enter-room-d53/contract-d55/` and `/mnt/shared/gothic-ai/enter-room-d53/noise-d55/`.

### Common Causes of Attack and the Memory of the Room Owner

For the verified "Crow Night," the owner reads crime memory through the engine, including term in days and local forgiveness level. Exit and escalation use the same choice. Native room reactions place an attack through a common handler of cause, purpose, stance, perceptions and queues.  AIV and compatibility fields continue to use previous numbers. The engine retains the appearance and day of the crime. Common counters of denunciations are updated by the original assistants.

The game contract checks the escalation threshold, matching the queue, the `B_ATTACK` entry counter and the boundary between the second and third days of memory of the attack.

### Plan to move the bench and chair

One PR to translate `ZS_SIT_BENCH` and `ZS_SIT_CHAIR` into events. First move the shop, then check the same performer chair. For the proven program "Crow’s Night" event catalog will grow from 12 to 14 classes.

In the `activities.json` v3 catalog, both forms have `uncaptured` status with cause `unsupported_external: NPC_GETSTATETIME`. The machine of classes at the facilities is already approaching, booking, waiting for release and landing. Processing the gesture on the timer is in the classes at the points. Daily standard with seed 73106 and common generator recorded 50 609 calls `Loop` shop and 41 233 chair calls. Convergence with the 73107 archive for these states gave 0 inconsistencies of the object scheme and 126 arrivals without misses and delays with the accuracy of a five-minute journal. [Import of occupations](../../../Jivat/common/import/activitydefinitions.cpp) · [Automation](../../../Jivat/common/world/objects/npc_activityevents.cpp) · [Counters D4.0](d4-baseline.md) · [Archives E0](e0-tolerance.md)

#### Workflow

1. **Record the original.** For `Init`, `Loop` and `End` of both forms, write down the position selection condition, the boarding and getting up command, the timer boundary, the throw range and its outcomes. In an existing gaming contract, choose one NPC with a real shop and one with a chair in the game `NEWWORLD`. Use seed 73106 and 33 ms step in both branches. For the reference branch, disable records through `JIVAT_ACTIVITY_RECORDS=0`. Remove the crossings, owner and crews through Route D5, throws and calls VM via `probe`. [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h) · [Keys to the test bench](../../../scripts/bench/README.md#npc-day-parity)
2. **Move the shop.** Expand the existing recording of the occupation at the object with the parameters confirmed in the original. Imports check the call flow on both sides of the timer boundary and for each throw outcome. Approach, Armor, Landing and Release Remain at the Vending Machine. In retention, the performer checks the term of the gesture on the same tact of perception on which the original worked `Loop`. It retains the source and order of throws, commands and timer reset. For two new forms, the `JIVAT_ACTIVITY_EVENTS=0` switch and the absence of a confirmed record lead to a VM. When changing the scheme, release a new version of the section with reading old records and import the candidate's base under a separate fingerprint. [Recording format](../../../Jivat/common/asset/activitydefinitions.h) · [Reading and selection of performer](../../../Jivat/common/game/activitydefinitionruntime.cpp)
3. **Connect a chair and check the directory.** Verify the parameters of the chair with its own benchmark, then include both entries in the event catalog. In `m5c`, check the presence of both classes and replace the denial control shop with `ZS_SIT_THRONE`, which remains in the verified database VM. Save checking for the scheduler’s choice of occupation and refusing a direct `catalog_only` state request from VM. [Scenario `m5c`](../../../server/src/gothic_ai/scenarios/basics.py)

#### Acceptance

- **Game contract.** For the bench and chair coincide object, posture, order of commands and gestures in the tested conditions. The facility has one owner. After interruption or end of the line, exit from the landing frees up space at the actual disconnection and wakes the waiting person. When you normally load NPC returns to the same object in the same position, without re-landing and unnecessary loading `Init`. On the bench, additionally check the loading with the already saved landing command. In the event thread, both 0 sessions have scripting calls `Loop`.
- **One day for the candidate.** Fresh `NEWWORLD`, seed 73106, `auto`, streaming and QQ `npcday 1440 5 shared probe`. Comparison with 73106 and 73107 archives for each of the two states via `npc_day_parity.py --activity-states` and occupation profile. Profile checks object diagram, point, time in place and lateness. Stuck NPC, double seat occupations, expired armor, ownerless armor and guard alerts should be 0.  VM calls and instructions in `Loop` must be 0. A specific place checks the game contract by object identifier. [Profile of occupations](../../../scripts/bench/npc-day-parity.tolerances-activity.json)
- **Merger.** Check the import through `gothic-npc-snapshot-contract`. Update the description of current behavior and the registry of features in the same PR. In the report write down the assembly, the print of the base and the path to the journals. Delete after revue, acceptance and green CI.

#### Budget for runs

| Verification | Runs | Time in the test environment |
|---|---:|---:|
| `gothic-placed-items-contract`  Ryzen with both branches within the same launch | 1 | To 9 mines without window |
| `npc-day-parity` finalist | 1 | To 20 mines without window |
| `m5c` on Ryzen | 1 | Up to 4 mines with window |
| `scripts/island.sh`  Ryzen when editing the `asset/activitydefinitions.h` layer platform | 1 | Up to 2 mines with window |

Up to 35 minutes of the test bench, including 6 minutes of the window. Assembly, import and waiting queue are considered separately. For daily run to use `dev-ubuntu` with a ready base and available archive, otherwise Ryzen. Take `npc-data-d4h/day-shared` and `npc-events-e0/seed-73107` from the network archive as controls. Both daily reconciliations are made by one new magazine. [Stand rules](../../../docs/compute.md) · [Contract of the island](../../../docs/e2e.md#standalone-island)

#### Implementation of the shop and chair

In the proven Crow "Night" program, both forms trigger normal `Init` perceptions and go to the line point if the body is still out `BS_SIT`. Landing uses the state of object 1, stand-up — −1. In `BS_SIT`, with an integer time strictly more than 5 seconds, the shop makes a `Hlp_Random(8)` chair — `Hlp_Random(10)`.  0 results put four gestures from `R_CHAIR_RANDOM_1` to `R_CHAIR_RANDOM_4` in one turn.  1–3 results start the queue with the second, third or fourth gesture, respectively.  4 results reset timer without animation.

 v4 import checks parameters and each draw in the VM. The shop and chair are run by the existing machine of objects. The prank on the perceptual beat retains value in `.RANDOM` and resets the clock NPC. At the final bar, it goes before `End`, as in script. In normal mode, v2 and v3 are read in the same way. [Imports](../../../Jivat/common/import/activitydefinitions.cpp) · [Execution of gesture](../../../Jivat/common/game/gamescript_activities.cpp)

`gothic-npc-snapshot-contract`  `74795c91f` has passed 58 554 check with archive base v3. Fresh imports identified 15 from 55 states and compared 7406 productions, including both new forms of productions. Archive section read and checked with database description.

 `c17e3f489d703e239876f7091e48948aabe68ce7231a513835440207781e8b78` Candidate Base Contained in Separate Storage. Comparison 37 354 snippet2.3 I found one updated content, section `activities.json` program. Import, inventory and log checks are in `/mnt/shared/gothic-ai/npc-seated-activities/`.

 `05e7d6022` 's full game contract passed 6 min 56 with code 0. The productions use Kantar at the ZEN 19073 and Boltan on the chair ZEN 20597. In `JIVAT_ACTIVITY_EVENTS=0`, the former VM caused 8 scripting `Loop` events to occur 0. The same throws and gesture queues were extracted from the tracks for each NPC. After the usual loading in both modes, the same object, one owner and pose were restored `BS_SIT`. Measured position shift and rotation are zero. The contract also checked the waiter’s awakening at the bench and the loading of the saved landing team.

The first two attempts of the game contract took a total of 56,457 from the test environment. In the first Boltan moved to security dialogue. In the second loading check stopped on the composite comparison. In the accepted production, the perception of the hero is turned off for the time of verification, the pose is fixed after synchronization of animation in preservation, the place is checked by the ZEN ID. The magazines and tracks are in `/mnt/shared/gothic-ai/npc-seated-activities/{contract,contract-verified,contract-settled}/`.

The independent island has completed all checks, including 835 internal checks of the program. Screenplay captures 900 frames for 60 from simulation. On Ryzen, the window application took about 7,5 mines, beyond the 2 min. The report is in `/mnt/shared/gothic-ai/npc-seated-activities/island/`. The `74795c91f` Island Assembly contains the same game code as the `05e7d6022`.

 `m5c` window passes 5 from 5 checks for 66. The bridge brought back 14 fortunes, including a bench and a chair. Xardas started the chosen rack, and the direct `catalog_only` request for `ZS_SIT_THRONE` declined. The `a2eb23bc7` magazine and source verification are in `/mnt/shared/gothic-ai/npc-seated-activities/m5c/`.

One daily run of `05e7d6022` build uses the same base and command `npcday 1440 5 shared probe`. Primary journals and runner hash are stored in `/mnt/shared/gothic-ai/npc-seated-activities/day/`, a summary of both standards is in the audit report. [PR #1734](https://github.com/kaifaty/GothicAI/pull/1734)

### Transfer of the remaining human routines

Census of the verified Crow "Night program" contains 55 of routine states. We were going to work on events 14. Of the remaining 41, the usual Khorinis day will be used 25. For 16, productions are needed: part is activated on other maps or according to the plot, four author test points are absent in the released worlds. Son `ZS_SLEEP` appears as a continuation `ZS_GOTOBED` and 55 not entering. In the 73106 benchmark, sleep gave 205 385 scripting calls `Loop`. [Source census](README.md#plan-d4) · [Daily counters](d4-baseline.md)

- Throne, saw, repair, prayer at the facility, frying, cooking, mining ore and alchemy use the existing machine of the facility.  `activities.json` v5 section records verified timers and inventory actions.  v2–v4 sections continue to be read.
- Items in hands, postures, transitions, sleep, couples conversations and scenes use former symbols of states, queue and clock `Npc`. The engine causes native phases after the admission of the queue and on the initial stroke of perception. Where there is no deadline, the deadline check misses the call. Sleep misses bed checks while NPC lies. Random rolls, crossover availability survey and coordination with others NPC maintain the clock of the initial state.
- The matching of the program is checked by SHA. Perception assistants and individual story calls retain VM. When recordings or events are turned off, the initial phases are available for reconciliation. The self-selection catalog contains 24 verified classes at objects and points.

For verification, one import and a contract of the shot, one `gothic-placed-items-contract` with settings of both branches and loading (up to 16 minutes without a window) are used one day of the candidate (up to 20 minutes without a window), one `m5c` (up to 4 minutes with a window) and one independent island after changing the platform format (up to 10 minutes with a window). The assembly and queue are taken into account separately. The day is compared to the 73106 archives and 73107. The checks take into account the selected performer of the phase, the results of the lesson and four employment counters. For forms that are absent in the daily recording, positive confirmation by address setting is required.

 v5 Import and Snap Contract Verified 8 535 Productions for 24 Records. The contract passed 58 556 checks on the basis of the `2d885faf31898a7a202dfbde94e90b95fedfed9d23108bbdcabbdd0dfc276215`. From 37 354 database files only the partition has changed `activities.json`. The first application managed to publish the base before timeout. The contract of the picture ended with a separate application on a ready-made basis.

First daily run stopped after finding 81 missed sleep mark in first 115 game minutes. `ZS_GOTOBED` it should be put into `ZS_SLEEP` and after the approach, and at the point already reached. In `37f0ede3f` assembly, both branches make the transition, save the end of the line and free the bed.

The main game checks were carried out on `aa6ea68cd`. At the end of the general launch, a production of a rare NPC created by the name of the dot fell. Address launch on `931c486c4` corrected the placement and passed all 17 comparisons in Khorinis and Yarkendar for 31 s. For 16 rare forms matched the input, queue, posture after the usual loading and output. For the guard at the aisle, the timer boundary is additionally checked. The time of four game launches totaled 14 min 53 with no assembly and queue.

Catalogue `m5c` passed 5 from 5 on `61416ca80` over 31 s and showed 24 state. Correction of falling asleep refers to subsequent assemblies. Independent Island passed 835 internal checks and recorded 900 footage. Archives of the picture and game contracts are in `/mnt/shared/gothic-ai/npc-seated-activities/routine-all-*/`, reports of the window and summary of the day are in the `/mnt/shared/gothic-ai/npc-routines-completion/verification/`. [PR #1735](https://github.com/kaifaty/GothicAI/pull/1735)

### D4.4. The dispatcher and the orders of the animals

Animals and parts of Orcs do not have a human `TA_*` table. `ZS_MM_ALLSCHEDULER` select the first suitable window out of six in order `SLEEP`, `REST`, `ROAM`, `EATGROUND`, `WUSEL`, `ORCSIT`. The clock is kept in `aivar`.  `-1` means to do something regardless of the time. If there is no window, it is chosen `REST`. Dispatch has priority reset and plotting stone guards after Crow's death. The company's booth is already unloading the same windows as `mm_schedule`. [Inventory](README.md#plan-d4) · [Contract of the Company's Schedule](../../../docs/society-sim.md)

During the day of control assembly with seed 73106, the controller entered the VM 3 439 once.  `Loop` was called 58 408 time for `ROAM` and 19 649 times for `WUSEL`,  3 844 982 VM instructions in these phases. `SLEEP`  `REST` gave 243 and 125 calls. Two rare forms are checked by staging. Numbers refer to Khorinis after transferring people's classes, `npc-seated-activities/routine-all-day-final` archive on shared storage.

The engine selects the window and all phases of six sessions. Dispatch, Exit and Export Society use one window table. Teams go through the old queue NPC. The performer retains the tact of perception, the re-selection period, priorities, the order of throws and state symbols for interruptions and saves. The perception handlers and story assistant `B_KILLNPC` continue to be performed in the VM. [Research of the event model](#how-other-projects-solve-this) · [Running states](../../../Jivat/common/world/objects/npc_routine.cpp)

The test is allocated one address contract with both branches and loading (up to 12 minutes without a window), one continuous day of the candidate with the same seed (up to 25 minutes without a window) and one `load_rewind` (up to 4 minutes with a window). We take control of the previous day. The assembly and waiting of the queue are taken into account separately.

The first game contract found different starting points at two branches of the sleep test. The corrected production sets the same positions, anchors and NPC state before recording. On `077b185a7`, the address check took 10 with the full `gothic-placed-items-contract` passed 7 min 23 s on the Ryzen. Teams matched, phase results and random throws for all six sessions. `ROAM` save timer, stage and queue after normal loading. For the dispatcher, window priority, midnight, return after interruption and `REST` selection with an empty schedule are checked. Dispatcher and `REST` caused the initial plot processing in the death of a stone guard. Window `load_rewind` first-assembly `9460df7b8` passed 4 from 4 for 54 s. The magazines and prints of the collections are in `/mnt/shared/gothic-ai/monster-routines-d44/`.

On `077b185a7` day-long seed 73106 and the general generator was passed on 10 min 11 with on `dev-ubuntu`.  `37f0ede3f` archive coincided with `npc-day.csv` 304 317  `npc-day-events.csv` with 12 236 events. Number of direct VM calls for dispatcher and six sessions decreased from 89 440 to 0, including `Loop` with 78 425  0. Within these phases, 4 305 863 instructions VM were executed in the candidate of their 0. The number of phase calls and the number of random throws coincided (62 273).  `EATGROUND` and `ORCSIT` cycles are covered with address setting. The logs and phase counters are in `/mnt/shared/gothic-ai/monster-routines-d44/day-73106/`. [PR #1736](https://github.com/kaifaty/GothicAI/pull/1736)

In the native phase manager added `ZS_MM_RTN_DRAGONREST`, `ZS_MM_RTN_FOLLOW_SHEEP`, `ZS_MM_RTN_FOLLOW_SHEEP_BALTHASAR` and `ZS_MM_RTN_SUMMONED`. Dragon rest saves regeneration, throws and exit through the window `REST`. The sheep follow the hero or Balthazar and are given the same transition to pasture. The summoned beast retains the attitude to the hero, the time of life and the order of approach. D-Day4.4 these four states did not start. The contract compares their phases through commands, timers, regeneration, attitude and throw order.

Search for objects with fire performed by native `B_MM_WISPDETECT`, `B_WISPDETECTEDITEM` and `B_GETWISPDETECTEDITEM`. They use the same seven learned categories, select the nearest suitable item and retain the hero return thresholds, elevation difference, throw and find effect. Duplicate causes a total `B_REMOVENPC` with the same reference `SELF`. Direct verification with the source bytecode with substituted answers of external functions gave 98 304 match search and 168 matching checks of the called fire. The game contract checks the mask and its reference form, the choice of the item, the height of exactly 500 cm and the return to 2000 cm in both modes.

### Beast fight begins

In the verified "Crow Night," `ZS_MM_ATTACK` uses a shared engine manager for entry, cycle and exit. The engine restores the target, checks the body and condition of the target, leads the chase and warning and puts commands to the existing one `FightAlgo`. For dragons, called animals, sheep, orcs and skeletons, the original forks and order of commands are preserved. Selection of weapons, replenishment of ammunition, clearing perceptions in sheep and killing the guard after the death of the Raven while going through common scripting functions.  `JIVAT_ACTIVITY_EVENTS=0` and `JIVAT_ACTIVITY_RECORDS=0` switches return the original phases.

In the control D days4.4 `ZS_MM_ATTACK_LOOP` gave 60 100 direct challenges  15 514 281 instruction along with embedded functions. Three frequent checks were first postponed `C_BODYSTATECONTAINS`, `C_NPCISDOWN` and `C_NPCISMONSTERMAGE`. The same contract checks the initial and native phases in the scene with the wolf on the chase border, checks the warning and resumption of the attack. In this scene, the native input and active cycle must execute zero instructions VM. Normal save checks the purpose, timer, queue and continuation of the active cycle after downloading. It's good for window check `wolf_load`. [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h)

Native phases and nested `BL` calls share the same `C_NPCISMONSTERMAGE` engine features and `PERCEPTION_SET_MONSTER_RTN`. The test leaves the original parameter in VM and recognizes four guilds of beast-magicians. The set of perceptions retains the clock per second, all seven original processors and other perceptions already on. The game contract compares both paths to VM when events are off and on.

`ZS_MM_THREATENENEMY`  `ZS_MM_FLEE` uses the same performer in all phases. The threat turns into an attack at distances up to 700 cm or after four seconds, and beyond 1500 cm is completed. The run recovers the target with an empty `OTHER`, uses the initial random spread of the first step, then repeats the warning every second and stops running at a distance from 2000 cm. The game contract compares commands, timer, goal information and exit at these boundaries in both performers.

The engine disassembles `B_MM_ASSESSENEMY` both in the usual detection of the target and when calling from the script the reaction of a sleeping beast. Preserved plot exceptions, visibility, guild attitude and choice between attack, threat, hunting and flight. The predator table in this handler takes into account the exceptions to `ID_KEILER` and `ID_ORCBITER`. The game contract compares the fork and queue of commands in a wolf, hero and sheep, as well as the entrance to the handler from a dream script.

 `ZS_MM_HUNT` and `ZS_MM_EATBODY` have all phases of the engine. Hunting restores perceptions of the usual routine and puts an approach to prey. Eating remembers the goal, restores the perception of the enemy in the first cycle, clears the queue when the body disappears and completes the pose. The contract compares the initial and native phases by commands, perceptions, position in the state and result when the goal is lost.

 `C_WANTTOEAT` mining suitability check works in body detection engine (`B_MM_ASSESSBODY`) and in attack phases. It retains the original guild rules, exceptions for companions and boars, and scripting call parameters in the preservation of the. If the target from the old save is missing, the attack phases use the previous empty treatment `OTHER`. Contract compares queue of commands when accepting and discarding a body.

#### Game acceptance of combat and special orders of animals

On `d78118cae`, a full `gothic-placed-items-contract` passed 7 min 39 s Verification confirmed the phases of attack, renewed chase, thresholds of threat and flight, detection of enemy and prey, hunting, eating, resting the dragon, both forms of sheep following and the behavior of the summoned creature. Window `wolf_load` it was in the same original image 5 from 5 check-up 75 s When joining `main`, an already accepted bytecode counter for the day's test and a common test access header are added. Nine guild comparisons corrected to game runs while retaining the iconic comparison of the original. The journals are in `/mnt/shared/gothic-ai/enter-room-d53/contract-beast/` and `/mnt/shared/gothic-ai/enter-room-d53/beast-wolf-load/`.

### Combat tactics from the base

The converter executes the initializers of the selected `Fight.dat` and saves the 17 groups of six commands per tactic. The game reads `definitions/<SHA программы>/fight.json` at launch. `FightAlgo` receives previous records, group order, empty string values and zero row. Program initializers with external functions are executed by the previous bootloader.

 `4235c188e953…` base imports to Ryzen take 9 min 44. `gothic-basecontent-contract`  `56c81e22d` matched 50 tactics on 17 teams of six teams for 2 min 33 s Window `wolf_load` on `e29223e1d` with the same implementation passed 5 from 5 check-up 88 s Only copies of the `definitions` folder are corrected between the pictures for negative contract checks. The journals are in `/mnt/shared/gothic-ai/npc-fight-tactics/base-contract-r3/` and `/mnt/shared/gothic-ai/npc-fight-tactics/wolf-load/`.

### Processors of objects used NPC

In the verified 367 database, objects refer to the 28 of transferred handlers `S1`. The original branch of the ordinary NPC updates the stored `.HER` slot and ends. The bed also renews `.ROCK`. The contract compares Matteo's actual transition to a sleep pose and the alchemical handler call, checks bindings, NPC queue and menu status.

`SMITHWEAPON_S1` further updates 13 of recipe descriptions when the blacksmith object is used NPC. Eight descriptions combine the current name with the cost string. Five copy the name. Records go in the original order and save the current menu selection and queue NPC. The hero opens the menu on the original path Daedalus. A contract changes one line of value between calls and compares simple and composite descriptions. [Executive](../../../Jivat/common/game/gamescript_itemroutines.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Completion of the working dialogue and use of items

`B_ENDPRODUCTIONDIALOG` puts the dialogue closing in the current hero’s queue, stops `DEMENTOR_FX`, removes invulnerability and resets the work mode. Contract opens gold mining menu and launches its staff exit team. [Processor](../../../Jivat/common/game/gamescript_socialroutines.cpp) · [Contract](../../../Jivat/tests/npc_player_assessment_world_fixture.h)

`B_USEITEM` retains the subject parameters and the current view goal. Sitting NPC completes processing immediately. If a standing NPC looks at someone, the original queue interrupts the gaze, uses the object, takes the gaze off again and restores the goal. `B_LOOKATNPC` and `B_STOPLOOKAT` use the same rules in state and state dialogues NPC. The contract compares commands, saved fields and context of the call in the test environmenting and sitting NPC. [Handlers](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_player_assessment_world_fixture.h)

### Human reactions to damage and weapons

`ZS_REACTTODAMAGE` involves ordinary perception, picks a weapon, turns NPC to the attacker and says a line. Turn meter advances one second per check. The cycle ends when 11 has passed for a whole second.  NPC then removes the weapon and takes the look off.

`ZS_REACTTOWEAPON` minimal perception and response to combat sounds. An enemy check can immediately launch an attack. Otherwise, NPC stands up, warns the target and sends out a warning to others. Different lines are used for weapons and magic. When 6 is complete, NPC repeats the warning. With 11 of whole seconds, it causes `B_ATTACK` with cause `AR_REACTTOWEAPON`. When going beyond 1000 cm or retracted weapons, the cycle ends.  `End` phase takes your eyes off and puts `ZS_OBSERVEPLAYER`.

Phase Manager saves state names, existing timers, queue and line flag. Weapons selection, enemy assessment and attack use existing handlers. The game contract added phase reconciliation with VM for Hilda, including queue, timer boundary values, random flow, attack accounting and the number of phases executed. [Phase](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

`B_ASSESSDRAWWEAPON` works in the engine with separate perception of the weapon and inside the call `B_ASSESSPLAYER`. It uses initial restrictions on distance, attitude, weapon, condition and visibility. `B_ASSESSTHREAT` it also uses a general `C_NPCISBOTHEREDBYWEAPON` check and triggers a warning if the target is visible and within 1000 cm. The contract compares three paths and ignores fists, checks command order, reset perceptions and bytecode entry when switching mode. [Reaction](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

`B_ASSESSDAMAGE` works in the engine when receiving damage and from scripts of spell completion. The engine retains the arena mark, the order of the change of target and the choice between a friendly warning and an attack. The contract compares direct perception and exit from the spell stunning, `AR_NONE` and `AR_REACTTODAMAGE` causes, attack accounting and target selection after re-impact. [Reaction](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_perception_world_fixture.h)

`B_GHOSTSPECIALDAMAGE` retains two perfume bindings, a warning counter and previous health treatment. `B_BELIARSWEAPONSPECIALDAMAGE` used by humans and beasts, checks the original 48 of weapons and runes, preserves damage reflection, the Raven lightning cycle, both the hero's weapon appeals and the visual effects order. The contract correlates both handlers with VM on health, effects, current `ITEM`, queue and throw values. [Special damage](../../../Jivat/common/game/gamescript_monsterroutines.cpp) · [Contract](../../../Jivat/tests/npc_player_assessment_world_fixture.h)

`B_ASSESSENEMY` launched from a separate perception and from embedded calls. The engine retains exceptions for special NPC, water, altitude difference, companions and disguised hero. When the guilds are hostile, he sends them into battle `AR_GUILDENEMY`. In a personal feud, he uses the last reason for attacking the hero and takes into account distance, state time and observation. The contract compares direct perception and challenge through hero assessment, as well as delay boundary, guild feuding, banning assault and recording crime. [Reaction](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

`B_ASSESSPLAYER` uses the initial order of reactions to the enemy, dressing up, killing, entering a room, weapons, sneaking hero and talking. Support states enter the handler through previous nested calls. Dialog and story checks use existing assistants. The contract checks direct perception and call by the companion, priority of the room over the weapon and behavior when the hostile hero. [Reaction](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

The engine checks the sneaking hero according to the original rules within 700 cm, taking into account the gangster camp, the status of a friend and the relationship. The watch checker uses the current `SELF`. For a normal seeker, `B_ASSIGNDEMENTORTALK` assigns two initial dialogs in the same order. The contract compares the distance boundary, links to participants and `C_INFO.NPC` records when you attach a call from the `B_ASSIGNAMBIENTINFOS`. [Contract](../../../Jivat/tests/npc_player_assessment_world_fixture.h)

`C_PLAYERHASFAKEGUILD` executed by the engine from the evaluation of the hero and when called from dialogue checks. The original lists of the seven guilds’ armor, exceptions for `ITAR_RANGER_ADDON` and bandits and a check of the sentry through the global global are preserved `SELF`. The contract puts on real armor and compares the VM solution and all four local fields, including early release results. [Rule](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_player_assessment_world_fixture.h)

`B_SAY_GUILDGREETINGS` chooses greetings of militia, paladins and monastery in the same order. Bartok and the chef's lines use current interlocutors, while guild lines use greeting parameters. If there is no suitable line, the engine saves one random throw and checks for rain. The contract compares commands of ordinary speech and cues over actions, order of speech, Bartok's quest condition and three saved fields. [Rule](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_player_assessment_world_fixture.h)

### State of human combat

Calling `B_ATTACK` from a regular dialog and from a dialog program is the general rule of the engine. During a conversation, it saves the queue and removes the invulnerability of the interlocutors. Perceptions are turned off at the beginning of the fight, and the last comment about the fight is reset when attacking the hero. The game contract passes both lines of challenge with hero and empty goal. [Contract](../../../Jivat/tests/npc_perception_world_fixture.h)

`ZS_ATTACK` enters the native phase dispatcher for the verified "Crow Night". The entrance adjusts perceptions, restores the goal and puts the movements and weapons in the same order. The cycle takes into account the range, chase, absolution of crime, water, delay of attack, binding to the post and calling the guard. After the fall of the target, he uses the previous search for the enemy and updates the cause of the attack.

The exit restores the last target, completes the arena, puts the weapons clean and chooses finishing, searching, meat collection or treatment according to the initial conditions. Greg's branch, weapons selection, ammunition resupply and background checks use the engine's general rules. The contract compares launch, routine delay attack, range exit, target recovery and treatment queue with VM. Instructions test the embedded functions of a conventional attack. [Phase](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_perception_world_fixture.h)

`B_SAY_ATTACKREASON` and `B_SAY_ATTACKEND` puts lines in the engine. Personal feud, conditions for companions, dragon and Horn, recognition of pirate armor and notification of witnesses of the fight are preserved. The contract compares speech, participants of the notification and five local random throw fields with the VM. [Handlers](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_perception_world_fixture.h)

Native attack phases and nested `BL` calls use common features to solve the killing and search. When entering a battle, `C_WANTTOFLEE` records two participants and returns the original `FALSE`. When you leave, you have to check on your friend, Raven, and the six guilds that are excluded. Garwig and Rod can pick up their item in a re-search. When finishing, the engine puts the right command and arms NPC with a sword if it is still out of close combat mode. The contract compares the result, parameters and queue with the original program.

`B_CALLGUARDS`  `C_WANTTOCALLGUARDS` is also used in the engine. Two call marks remain on the third and ninth full second of chasing a running or jumping target. The check reads the flag of the companion at the current operating NPC and the guild from the transmitted parameter. The reason for the fight determines the line and whether the sound of the fight should be transmitted to others NPC. The contract compares both thresholds, speech, participants of perception and stored parameters with the VM.

`ZS_FLEE` includes the perception of magic and animation of flight. The `B_VALIDATEOTHER` common handler recovers the last target from the existing save field if the current interlocutor is not available. When returning with a saved target, NPC misses the repeat remark. The flight is completed when the target is lost, the opponent falls or falls beyond the permissible range. The output removes animation and puts the transition to treatment in the previous mode.

`ZS_WATCHFIGHT` retains perceptions of blows and defeats, turn to participants and avoidance in the near zone. If the fight ends with the fall of the enemy, the observer receives another call of the cycle before the exit. The contract compares to VM target recovery, line and escape animation, evasion and this additional cycle. [Phase](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

`B_ASSESSDEFEAT` clears the queue of the viewer and chooses the original line by the nature of the viewer, the attitude and the cause of the attack of the victim. In the right case, he remembers the attack of the hero. `B_CHEERFIGHT` resets the viewer's timer after three full seconds of human combat. The bullying viewer makes one random throw and puts a line and gesture depending on who he is rooting for. The contract starts with a full-time `ZS_WATCHFIGHT` and compares both percept delivery, time threshold, throw, queue and crime record. [Viewer reactions](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Search, Meat Collection and Comment on Form

`ZS_RANSACKBODY` the NPC approach is put in place, and in the `End` phase, it launches search animations, carries gold and checks special items from Garwig, Rod and Francis. Search for weapons on the ground keeps order of two passes. If both find the object, the choice is left to pass the melee weapon. `ZS_GETMEAT` transfers all raw stock in one entrance. After searching and harvesting meat, NPC puts health treatment below half.

`ZS_COMMENTFAKEGUILD` retains the turn of standing participants, evasion close and choice of line by guild and equipment. The contract compares to VM the queue of both parties, the reference to the equipped item, the complete transfer of meat and gold, the return of the quest item and the re-search without gold. [Phase](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Tentacle retention and short stunning

`ZS_GREENTENTACLE` it stops previous animations, raises NPC, and uses a saved choice of poses for humans or freezing poses for animals. The retention is completed after 21 for a whole second. Native `B_RESTARTGREENTENTACLE` resets the timer on the saved last hit ID, only for the purpose of `SPL_GREENTENTACLE`. The contract compares the response to both types of hit and the safety of the queue.

`ZS_SHORTZAPPED` includes perception of the cancellation of the spell and selects the speed of ascent on the flag of the state of the body. After three whole seconds or when canceled, the effect restores the perception of magic and puts the continuation of the routine. When both effects stop, the person goes through the initial reaction to damage, and the beast changes the temporal attitude to the hostile one. The contract compares animations, time limits, order of action, random flow and standard perception of cancellation. [Phase](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Warning from NPC

Native `B_ASSESSWARN` for a tested program compares the original identifiers of listener and victim instances. The listener misses the event if he himself is injured, already watching the hero, reacts to a weapon or guards the passage. Source with guild above human guild threshold also skipped. In all other cases, the engine clears the queue and perceptions and puts an observation of the hero with the original source. The contract provides the usual perception and compares the queue in both branches. [Reaction code](../../../Jivat/common/game/gamescript_rules.cpp) · [Game reconciliation](../../../Jivat/tests/npc_activity_world_fixture.h)

### The sound of people fighting

Native `B_ASSESSFIGHTSOUND` retains two roles of the original event, the source of `OTHER` and the victim `VICTIM`. First, it checks range, height, water, fixed target rack and participants identifiers. Then consistently applies the rules of sheep, human protection, hidden enemy, bandits, friend interference, theft and private premises. The emergency exit checks the distance, attitude and visibility of the victim before launch `ZS_WATCHFIGHT`. If the original rule re-selects the enemy, the engine uses the updated `OTHER`, keeping a separate target field.

Conductor and companion chains transmit the event to a common native handler after checking their conditions. The contract checks direct call and entry through the conductor, absence of the victim, range, fixed target, interference in the attack of the beast and call for help from a private premises. Compare the queue, individual links of participants, the cause of the attack and the entrance to the body of the bytecode. [Reaction code](../../../Jivat/common/game/gamescript_rules.cpp) · [Game reconciliation](../../../Jivat/tests/npc_live_fixture.cpp)

### Reaction to theft and opening of the chest

`B_ASSESSTHEFT` and `B_ASSESSUSEMOB` pass through the standard delivery of perceptions with the previous check of the owner, guild, room, height and visibility. Surveillance states and demands to leave the room may take a breach in their room. For an open object, the reaction occurs under the `CHESTSMALL` scheme or `CHESTBIG`. The engine checks the personal owner before the sign of the discarded object, then takes into account the premises and attitude to the owner's guild. Witness's right to attack uses the same test as perception of combat sounds.

The guard at the gate can record theft without going to battle. The witness who starts the fight retains the cause of `AR_THEFT` or `AR_USEMOB`. The contract compares to VM the quest flag when taking the hammer, accounting for theft without attack, both reasons for the fight, the discarded item, belonging to the owner's room and guild and skipping ordinary furniture. [Reaction](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_perception_world_fixture.h)

### Pocket theft in dialogue

`C_BEKLAUEN` checks possession, agility, skill and mark already stolen NPC. Only after a successful `ZS_TALK` test does it retain the sentence parameters. `B_BEKLAUEN` if successful, it transfers gold and accrues experience to the victim counter. When it fails, it adjusts the counter, ends the conversation, and sets up an attack with a cause `AR_THEFT`. The contract runs Hilda's original offer with both outcomes and compares gold, experience, dialogue fields, journal state, crime and queue. [Handlers](../../../Jivat/common/game/gamescript_socialroutines.cpp) · [Contract](../../../Jivat/tests/npc_player_assessment_world_fixture.h)

### Urban topics when talking

In `ZS_TALK`, the engine assigns themes to the city guide, the potion to the companion, and two types of news. It retains the exceptions to the Old Camp and individual companions, the order of assignment of topics and the verification of the current crime with regard to the statute of limitations and forgiveness. Reaction to bandit's armor uses general cloak check. The contract compares the owners of the themes, saved parameters and the order of the previous enclosed calls. [Processor](../../../Jivat/common/game/gamescript_socialroutines.cpp) · [Contract](../../../Jivat/tests/npc_player_assessment_world_fixture.h)

### Companion and conductor perceptions

The engine drives `B_ASSESSFOLLOWPLAYER`, `B_ASSESSGUIDEPLAYER` and both of their filters `PERC_ASSESSFIGHTSOUND`. The companion completes the approach strictly within a given distance. The conductor is waiting for the straggler at a distance above 800 cm, if he is closer to the goal. Above 1200 cm at the hostile conductor resets the redefinition of the enemy. The overall score of the hero and the sound of the fight are called through the already transferred rules. In a fight, the conductor reacts to the participation of the hero, and the companion takes into account the participants of the detachment. Former perception symbols and commands remain in the preservation.

`C_DIEGOTOOFAR` returns the old district number. The engine uses the same named points, check order, exclusion of the Xardas Tower and adjustment of distance. This test is divided by perception, the cycle of follow-up and the dialogue of Diego. The contract compares perceptions and nested cycle call, 499/500, 800 and 1200/1201 thresholds cm, participant filter and Hangar area at 3999/4000 border cm in the Old World. [Perceptions and route code](../../../Jivat/common/game/gamescript_movementroutines.cpp) · [Playing performances](../../../Jivat/tests/npc_live_fixture.cpp)

### Playing the Human Fight

Complete `gothic-placed-items-contract` on `7f023f1bd` passed 7 min 48 s Confirmed attack, flight, surveillance, damage, nude weapons, perceptions of theft and use of objects, search, meat picking, reaction to armor and two interruptions of spells. Window `m5b` on `883e1c0db` passed 14 from 14 check-up 36 s Between the two pictures, only the flight check is corrected: the line is taken from the queue of lines, removing weapons from the action queue. Both runs used the previous base `5863bffb25af…`. The journals are in `/mnt/shared/gothic-ai/enter-room-d53/contract-human/` and `/mnt/shared/gothic-ai/enter-room-d53/human-m5b/`.

### Death NPC

For the verified "Crow Night", the `Init` and `Loop` phases of the `ZS_DEAD` state are registered in the engine manager. In the original phase `End`, this state does not have a. At the entrance, the signs of a search and a squad are cleared, then the experience is accrued according to the initial conditions, the culprit is noted and quests are updated. Mining, runes and crime accounting are processed in the same order. First `Loop` launches record of dragon and crow deaths. Saving already stores a sign of this launch.

The engine performs `B_DRAGONKILLCOUNTER` with the same latches of the Raven and four dragons, a check of the surviving Biff and a log entry after defeating the undead dragon. The previous video call receives the original video for the hero guild, and its integer result returns to the same stack. The overall `B_REMOVENPC` function finds NPC from the current script link, removes flags and keeps the order of two transfers, changing routines and writing off maximum health. Script fields and the format of preservation of the former. Disabling events or class records returns the original counter. Disabling NPC Records Returns the Original Deletion Function. [Handlers](../../../Jivat/common/game/gamescript_npcs.cpp)

The engine stores 15 counters and death marks, including the death of the Raven and dragons, the prey of hunters and the appearance of Bludwin. The remaining scripts and old saves read and change the same values under the original names. In the death contract, two values are downloaded from the previous record `game/daedalus`.

In case of death, knockout and replenishment of goods, the engine leads a common `B_GIVETRADEINV` dispatcher and three cleaning functions. It performs 50 of previous merchant bindings, chapter conditions and change of stock markings. Lists of objects to be removed are read from the verified program in the original order, including cross-counting of two runes of light. Random household mining uses the same `B_CREATEAMBIENTINV` record as constructors NPC. The contract compares two runes from the deceased NPC, replenishment of Matteo at the border of the head, cleaning of goods during a knockout and the issuance of domestic prey. [Inventory handlers](../../../Jivat/common/game/gamescript_itemroutines.cpp) · [Game contract](../../../Jivat/tests/npc_recovery_world_fixture.h)

The reserves of all 50 traders are replenished in the engine according to the ordered lists of issuance, chapter conditions and initial marks. Repetitive objects are subject to separate calls. Samuel reads the current value of the symbol of the item, and Watras on the island gives out some of the goods to the current one `SELF`. Horax checks hero's guild after main issue, Cardiff checks secret sign before extra issuance to current `SELF`, Karras takes into account visiting Old World in second chapter. The contract checks that Cardiff marks the chapter in both cases and issues additional keys only at a known sign. Accidental domestic mining remains in VM. [Rules of stock](../../../Jivat/common/game/gamescript_itemroutines.cpp)

`B_GIVEDEATHINV` engine-driven. From the tested program, 123 is extracted for issuing items with skill, type, binding NPC and throw result conditions. The three initial shots keep order and record the previous global fields. Issues update `ITEM`, one-time mark remains in saving. Contract checks wolf's fangs and skin, three throws and re-call. [Processor and tables](../../../Jivat/common/game/gamescript_itemroutines.cpp) · [Game contract](../../../Jivat/tests/npc_recovery_world_fixture.h)

Acceptance compares the original and native path in one `gothic-placed-items-contract` to 12 minutes without a window. The contract checks for the re-death of the Raven and Dragon, the Biff flag, the log, the removal commands and requests for two source commercials. One window `death_load` to 4 minutes checks the facts of death NPC at the hands of the hero and new deaths after downloading. [Game contract](../../../Jivat/tests/npc_recovery_world_fixture.h) · [Scripts e2e](../../../docs/e2e.md)

Complete `gothic-placed-items-contract` on `8ac307450` passed 8 min 33 s Window `death_load` on `b211f7945` passed 4 from 4 for 56 s including new deaths after loading. The journals are in `/mnt/shared/gothic-ai/enter-room-d53/contract-recovery/` and `/mnt/shared/gothic-ai/enter-room-d53/recovery-death-load/`. [Scripts e2e](../../../docs/e2e.md)

### knockout NPC

In the tested "Night of the Raven" engine leads `Init`, `Loop` and `End` state `ZS_UNCONSCIOUS`. At the entrance, he retains the original rules for accruing experience, the outcome of the fight and the transition to death in the water. After 20 seconds, the state completes the knockout. A normal NPC stands up, speaks to the enemy if necessary, looks for weapons and starts to move on `ZS_HEALSELF`. For the hero and the Raven, separate initial branches operate. Status records and preservation format remain the same. Native phases use common engine functions for trading inventory, runes, experience, speech and attack start. [Implementation](../../../Jivat/common/game/gamescript_rules.cpp)

The test comes in the same 12 minutes `gothic-placed-items-contract`. It compares experience, flags, boundary of lift and action queue, then loads the save before lifting. One window `npc_will` to 4 minutes checks the actual knockout in a fight over a stolen item. [Scripts e2e](../../../docs/e2e.md)

Full contract compares experience, flags, lift boundary and action queue after download. When reviewing added a record of the parameters of the last check of the pose in the previous save fields. The game contract now also compares these fields with the VM. Window `npc_will` on `36fe2aedf` passed 72 from 72 check-up 153 s including knockout and return of the item. The magazine is in `/mnt/shared/gothic-ai/enter-room-d53/recovery-knockout/`. [Scripts e2e](../../../docs/e2e.md)

### Treatment NPC

In the original `ZS_HEALSELF` phase, `Init` exhibits minimal perception `Loop` chooses a medicinal potion on priority `03`, `02`, `01`, and `End` does not contain actions. With complete health or absence of potions, the cycle clears the queue and completes the condition. All three phases and the perceptual setting inside this state drives the engine. Perception processors and general `PERCEPTION_SET_MINIMAL` in other states are executed in VM. [Phase implementation](../../../Jivat/common/game/gamescript_rules.cpp)

The check comes in the same `gothic-placed-items-contract` to 12 minutes. It compares the choice of potions and both exits, then checks the queue and continuation of the cycle after a normal loading. [Contract phases](../../../Jivat/tests/npc_activity_world_fixture.h)

The three original `USEITPO_HEALTH_01/02/03` functions perform a single `NPC_CHANGEATTRIBUTE` operation with `SELF`, `ATR_HITPOINTS` arguments and an add-on from the program constant. In the verified program, each character is assigned to the `ON_STATE` of its potion. There are no direct calls from the bytecode. The engine performs this operation at the moment when the general path of use causes an effect. The test uses `AI_UseItem`, transmits the `ITEM_DESTROY` event and compares separately the dose, maximum limit, subject consumption and context VM. Downloaded saving with started VM drinking checks the application of the effect without its repeated call from the script. [Realization of the effect](../../../Jivat/common/game/gamescript.cpp) · [The queue and the moment of the effect](../../../Jivat/common/world/objects/npc_inventory.cpp)

For the same program, the item catalog includes all 36 functions of `USE*` that change one current attribute of `SELF` to a named positive constant. Of these, 29 restores health and seven restores mana. Each function has one binding in `ON_STATE`, no direct calls in other functions. When you open a program, SHA selects a directory. The effect symbol and the original constant are solved in the same way as references in the definitions of objects. The catalog uses the previous format of records. The consolidated assembly prepares the base under its imprint of the importer and reads the previous format of preservation. The same catalogue performs five paired restorations. Beer, moonshine, wine and milk restore health first, then manu. The blue plant does it in reverse order. Both steps go through the usual application of the item and the existing gradual recovery drive. Meat of meat beetle adds ten units of health to the same challenge. Two complete elixirs copy the maximum directly into the current attribute, maintaining the original difference from the addition of health or mana. All these effects are applied at the previous stage of use of the object. [Catalogue of Effects](../../../Jivat/common/game/itemdefinitionruntime.cpp)

Four permanent potions, the essence of the spirit and two herbs increase strength, dexterity or maximum health or mana directly in the attribute NPC. Three effects first increase the maximum, then add the same dose to the current value by a normal game call. Preserved opening acrobatics with 90 dexterity, messages, counters of constant increase and call parameters in saves. The story rules of other items use VM and invoke a common native assistant to enhance attributes. [Native Rules of Attributes](../../../Jivat/common/game/gamescript_records.cpp)

Apples and dark mushrooms restore health to everyone NPC. The apples show the original clues and give +1 to the strength on the 25 apple. Dark mushrooms give +5 to maximum and current mane on 50 mushroom. The sound is played before each counter is reset, and the progress is stored in the old save variables. [Cumulative effects](../../../Jivat/common/game/gamescript_itemroutines.cpp)

Meat soup, fire stew, power bonus stew and Coragona beer retain order of attribute enhancement, treatment, sound and localized messages. Potion and Grass Acceleration Apply Temporary Running Animation to the Original Term. The first potion of the spirit reduces health directly 1000. The second accrues experience only when used by the player. [Application of special subjects](../../../Jivat/common/game/gamescript_itemroutines.cpp)

Lu's hammer raises the mana limit once and writes the old flag. "Double hammer" divides current health in half with HP more than two. The fast herring applies acceleration at 120 seconds on the original hero ID and marks knowledge of the dish. "Embarla firgasto" enhances more of the strength and agility and writes off two units of current mana. With equality, power grows. Drink Neoras retains the original order of treatment, increase strength, sound and quest mark.

Potion healing obsession restores HP, updates the application counter and clears the state of obsession. It retains the initial transitions of dialogue, message, effect on the hero and sound. The plot potion transmits the scene of the escape of the Raven and the recording of the diary to the existing handlers of the engine. Test food performs a staffing list of 19 calls `B_KILLNPC`. Both disposable effects retain the old flags.

Swamp grass and black ore cause initial effects only for the player. Black ore first stops an already running slowdown before it re-starts. "Innos tears" test the hero guild. For the fire magician, it restores the health and mana of the consumer, increases strength and agility, shows messages and turns on acceleration. For the rest, waiting, animation, line and damage are retained in the amount of the maximum HP of the consumer. In both versions, the `AI_STOPFX` call passes through the common handler of unconnected external engine functions. [Challenges of the effects of objects](../../../Jivat/common/game/gamescript_itemroutines.cpp)

The same game contract matches all 36 records with five instructions of the corresponding functions and checks the doses, delayed effect of mana potion and accumulation of the effect of food. [Contract](../../../Jivat/tests/npc_activity_world_fixture.h) · [Rules of application](../../../docs/physics-healing.md)

### Weapons preparation NPC

In the verified "Crow Night," `B_CREATEAMMO` takes the selected long-range weapon or weapon in the slot. For arrows and bolts, it adds ten units when there are less than ten, with the usual update `ITEM`. `B_SELECTWEAPON` retains the selection of weapons at the 900 and 1000 thresholds cm and the order of the change commands. Contain the same parameters and last value of body condition check. Current fighter scripts use these functions through the dispatcher VM. Both functions are available to native combat phases through the same implementations. [Implementation](../../../Jivat/common/game/gamescript_rules.cpp)

`B_SELECTSPELL` selects a spell through the engine when calling from the script and when choosing weapons in battle. The order of issuing runes, casts of the dark magician, serial numbers of spells and initial parameters of the call are preserved. Solutions that rely on global `SELF` and `OTHER` retain this binding. Paladin tests target through `C_NPCISEVIL` and `C_NPCISUNDEAD` in engine. The same rules are used in spell collision checks and reductions NPC. The original guilds, a separate undead dragon identifier and a special case of a black troll are taken into account. Preparation of the chosen spell performs `B_READYSPELL`. If there is a lack of current or maximum mana, the assistant adds the full cost to the corresponding attribute, then checks whether the spell should be changed. When changing, he first puts a command to remove the active spell, then the team to prepare a new one. `C_NPCHASATTACKREASONTOKILL` checks the previous five causes of the deadly attack. Its six original script calls and native weapon selection use one verification. [Implementation](../../../Jivat/common/game/gamescript_rules.cpp)

The game contract checks ammunition, `ITEM`, four boundary distances, order of objects and queues when choosing a spell, replenishment of mana, causes of attack and stored values after a normal loading. It's coming into the same 12 minute `gothic-placed-items-contract`. [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Guard in the gangster camp and the awakening of the golem

In the proven program "Crow Night" native controller conducts all phases of `ZS_BANDIT` and `ZS_GOLEMDOWN`. The bandit chooses a free point at the campfire, then a post `STAND`, then a stand at the current waypoint. When the position is out, it determines the lift command. Starting with a mark of six whole seconds in the stand, one throw out of three and a timer reset is saved on the perceptual beat. Golem at rest uses the sense of smell with a radius of 2000 cm, once puts the pose of `T_DEAD` and gets `B_GOLEMRISE` when perceiving the hero. Native handler raises the golem with an empty chest of the task and the distance to the hero is no more than 700 cm. The engine puts the attack in line and returns the golem the usual routine of the animals after interruption. State names, perception interval, queue, timer, and stage use the former save fields. Localized name of a wake-up golem read from a proven program. [Guard code](../../../Jivat/common/game/gamescript_pointroutines.cpp) · [Golem code](../../../Jivat/common/game/gamescript_monsterroutines.cpp)

In the control D days4.4 s seed 73106 registered 110 entrances 110 guard exits in camp and 20 entrances and 20 exits of the Golem state. Awakening requires a hero at the plot chest. The existing game contract added a reconciliation on saving and loading, the queue and timer of the guard on 5999 and 6000 ms, the rest and awakening of the golem on both sides of 700 cm, the comparison of queues and the calculation of instructions VM. The same base is used for both branches. [Playing performances](../../../Jivat/tests/npc_activity_world_fixture.h)

Full `c50800f2d` game contract passed in 8 min. In the first production of `road_bandits`, the server began a fight when a hero with a naked weapon appeared. The script waits for the hero to remove the weapon before meeting with the bandits, and compares his regime with the meaning of the game `FMODE_NONE`. [Scenario](../../../server/src/gothic_ai/scenarios/road_bandits.py)

### Deep Sleep and Prayers to the Sleeping One

The program contains `ZS_GOTOBED_DEEP`, `ZS_SLEEP_DEEP`, `ZS_PRAY_SLEEPER` and `ZS_PRAY_SLEEPER_FP`. Three corresponding `TA_*` functions are included in the program without calls from the regular routines. States available for direct launch. In the contract, deep sleep is set on Matteo’s bed, prayer on the point at the monastery, prayer at the object on the original branch without an available scheme `IDOL`. Sanctuaries with `PRAYIDOL` function in Khorinis use the scheme `INNOS`. [Playing performances](../../../Jivat/tests/npc_activity_world_fixture.h)

Deep sleep divides the transition to bed, its occupation and exit with normal sleep.  Init retains predefined channels of perception and establishes responses to conversation and damage. A normal sleep also sets up a response to quiet noise. General perception of `B_ASSESSSLEEPTALK` puts bed-free before watching hero. Prayer in `IDOL` uses the object's occupation, prayer in `PRAY` puts kneeling on a point without further reversal. Previous NPC fields and commands maintain state when booting. [Sleep and conversation](../../../Jivat/common/game/gamescript_movementroutines.cpp) · [Prayers](../../../Jivat/common/game/gamescript_pointroutines.cpp)

### Earthquake at the portal

`ZS_STUDY_WP` and recording of crossed arms induces native `B_EVENT_PORTAL_EARTHQUAKE` for a verified program. When the plot throw is triggered, the engine puts `FX_EarthQuake` on the hero, then plays one of the four original sound combinations. The order of sounds, the choice of the generator for NPC and the recording of the original local throw in the save are preserved. Distance rules for effects and sound common to calls VM. The cross-arms contract compares both branches and checks that the native path retains the same throw outcomes without entering the assistant's bytecode. [Native assistant](../../../Jivat/common/game/gamescript_pointroutines.cpp) · [Dispatcher](../../../Jivat/common/game/gamescript_activities.cpp) · [Bridging](../../../Jivat/tests/npc_activity_world_fixture.h)

## State of reduction NPC

In the verified program "Crow Night" the engine performs Init, Loop and End for `ZS_MAGICSHRINK` and `ZS_MAGICSHRUNK`. Init pre-command. Loop changes the scale of the model in 13 steps from 0,90 to 0,30 with a pause of 380 ms in queue, then reduces health, health limit, strength and protection in the original order. The final stage puts a permanent state in which NPC chooses the hero as a target and escapes. Scale and stage are read from the previous save fields. Both initial phases of End are empty.  `JIVAT_ACTIVITY_EVENTS=0` and `JIVAT_ACTIVITY_RECORDS=0` switches return them to the VM.

 1 419 bytes of six phases, bits of all scale and pause coefficients, arithmetic and command order are verified. The game contract passes all stages with both branches, loads the VM branch save in the middle of the decrease and checks the queue, goal, previous state and constant scale after the game End. The scroll and rune use the same inputs without scripting invoking when checking mana and applying it. The engine saves the controller variables, the initial target requirements, the 19 reset of perceptions, and queuing `ZS_MAGICSHRINK` at the usual spell input. [Executive](../../../Jivat/common/game/gamescript_monsterroutines.cpp) · [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h)

Complete `gothic-placed-items-contract` on `5f3e4130c` passed Ryzen for 7 min 47 s Confirmed post-caste reduction, periodic damage, source and accrual of experience, re-hitting, end of effects and normal loading of previous phases. The magazines are in `/mnt/shared/gothic-ai/enter-room-d53/contract-shrink-fixed/`.

## The state of periodic magical damage

Two reburn perceptions reset the timer from a suitable fire and give way to freezing when ice hits. Four burn, numb and discharge handlers return the usual magical perception, raise NPC and continue the routine. The engine retains the original human response to damage and temporary hostility of the beast. The contract checks the change of effect, the restored queue and the counter instructions.

In the tested "Night of the Raven", the engine executes three phases of `ZS_MAGICBURN`, `ZS_MAGICBURNSHORT`, `ZS_PYRO` and `ZS_ZAPPED` and the general rule of thumb `B_MAGICHURTNPC`. Two burns cause damage in the first whole second, a short burn ends at the same time. Stupidity and discharge cause damage from the first whole second and reset the counter when hit. Save stores previous phases, timer and queue. Disabling events or records returns phases and rule to VM.

 1 086 bytes of twelve phases and general rule. The damage goes through the previous health change, preserving the source of the last hit NPC and signs of victory. When death is caused by the general rule `B_GIVEPLAYERXP` with the level of `SELF`. Perceptions of stopping and re-hitting are caused by former assistants. The game contract compares time around both boundaries of the second, queue, save download from VM and single experience accrual. [Enforcement](../../../Jivat/common/game/gamescript_monsterroutines.cpp) · [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Fear, Magical Sleep and Zombie Ambush

 `ZS_MAGICFLEE` and `ZS_MAGICSLEEP` phases from the proven "Night of the" Crow are executed by the engine. Fear retains the initial throw of the person's posture. After six whole seconds, fear removes the damage handler, assigns the culprit a target and puts the culprit on the spot `ZS_FLEE`. Magical sleep after 31 for a whole second puts a line and rise. Damage exposure uses the same output in both forms. When addressing the sleeping NPC pronounces the original line and puts `ZS_OBSERVEPLAYER` with an interruption of the pose. `B_ASSESSMAGIC`, the rest of the way the scroll and the subsequent `ZS_FLEE` are used by their controllers. [Phases of Magical States](../../../Jivat/common/game/gamescript_movementroutines.cpp) · [Perceptions](../../../Jivat/common/game/gamescript_activities.cpp)

`ZS_PAL_ZOMBIE` once puts `T_DOWN` and expects a hero. `B_PAL_ZOMBIE_RISE` at 1400 cm and closer puts up and attack, then translates the background behavior to the dispatcher of animals.  `MAYAZOMBIE01` contract checks 1401 and 1400 cm. For both spells, the contract compares queues on 5999/6000 and 30999/31000 ms and recovers callbacks from normal saves. [Zombie behavior](../../../Jivat/common/game/gamescript_monsterroutines.cpp) · [Playing performances](../../../Jivat/tests/npc_activity_world_fixture.h)

### Freeze and swirl

Engine leads `ZS_MAGICFREEZE` and `ZS_WHIRLWIND` and reactions to repeated spells. In both forms, the mark of the last whole second remains in the field NPC. At a new second, one call to the general damage assistant, even if several seconds have passed between the cycles. Freezing doubles the original 2 units for fiery creatures and divides them in half for ice-cold ones. The vortex calls for a helper at zero damage. New hit by ice cube or wave resets freeze timer. Repeated vortex resets its timer. These discharges retain the last second mark of damage.

At the 20 border of whole seconds for freezing and 11 for vortex, the engine restores the usual magical perception and puts the lift on the vortex. For people, the output refers to the general `B_ASSESSDAMAGE`, for the rest exposes a temporary hostility. Damage challenge still appeals to the general `B_MAGICHURTNPC`. The contract of conventional download checks the accumulation of time, the skipping of whole seconds, repeated hits, features of damage and exit limits. [Phase and exit](../../../Jivat/common/game/gamescript_movementroutines.cpp) · [Re-entry](../../../Jivat/common/game/gamescript_activities.cpp) · [Game reconciliation](../../../Jivat/tests/npc_activity_world_fixture.h)

### Long-term effects of spells

For the verified "Night of the Raven" engine leads `Init`, `Loop` and `End` condition `ZS_INFLATE`, `ZS_SUCKENERGY` and `ZS_SWARM`. Their re-hit handlers reset the timer just for a matching spell. The state stores the last processed second in the previous AIVAR. Each `Loop` reproduces the original order of animation, line and periodic damage. Stopping brings back the usual perception of magic and puts the rise in line. Common `B_SAY`, `B_MAGICHURTNPC`, and `B_ASSESSDAMAGE` functions are invoked in the same context. [Implementation](../../../Jivat/common/game/gamescript_rules.cpp)

Energy drainage retains common ground for victims `TEMP_SUCKENERGY_DISTTOPLAYER`. It ends when the victim approaches the hero at 100 cm or more. The visual effect is directed to the hero, and the caster receives restoration only when the spell is completely transferred 100 HP. When the victim’s health is not enough for a full portion, the spell leaves her with a smear 1 HP. Bloating uses the initial 19 values of body shape. `End` all three states are empty, the stop occurs from the cycle. [Implementation](../../../Jivat/common/game/gamescript_rules.cpp)

Parity is tested in one `gothic-placed-items-contract` to 12 minutes without a window. The commands and phase results, the exact distance threshold, the repeated overlay and the continuation of the current second after the state load are checked NPC. [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

##  NPC reaction to hitting a spell

The verified "Crow Night" performs `B_ASSESSMAGIC` in the engine at normal perception input NPC. A harmful spell first reports the noise of the battle. The rule then selects the initial state for the nine spell identifiers. When fear is feared, the queue and 19 of perceptions are removed and a target is assigned even to protected guilds, which are not transitioned. Fire rain takes off the queue without changing perceptions. The total cleaning action preserves the local variable `B_CLEARPERCEPTIONS.SLF` and is also used by reducing the NPC.  `JIVAT_ACTIVITY_EVENTS=0` and `JIVAT_ACTIVITY_RECORDS=0` switches return the original perception.

 797 byte of the handler is verified, the program does not contain a nested call to this function. The game contract feeds the real `PERC_ASSESSMAGIC` and compares the noise order, queue, goal, all perceptions and local variable with the queue VM. There are separate script phases `ZS_GREENTENTACLE`, `ZS_SHORTZAPPED`, `ZS_MM_FLEE` and cleanup calls from other handlers. [Enforcement](../../../Jivat/common/game/gamescript_monsterroutines.cpp) · [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h)

## Hero-assertion experience

In the verified "Night of the Raven" `B_GIVEPLAYERXP` runs the engine. It is used by script awards, magical damage and agent plot effects. The engine retains 32-bit arithmetic, initial 500 threshold, maximum-one-level increase for the output and initial health and learning points changes. Local amount and text are retained. Notifications go through the old formatting, display and sound functions. After that, the journal is checked `B_CHECKLOG`.

 365 byte-verified rules, including two notification settings and level up sound. The gaming contract compares both wickets at a normal issue, exact threshold achievement, major reward and overflow of experience and threshold. It checks the hero fields, VM strings and order of calls. Event switches and recordings are returned VM. [Enforcement](../../../Jivat/common/game/gamescript_rules.cpp) · [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h)

## Closing of journal assignments

In the verified "Night of the Raven" the engine executes `B_CHECKLOG` and `B_CLOSETOPIC`. When the program is opened, 206 lines are extracted from three source groups. Lines retain references to localized names and read mission, flag, and chapter values every time you call. In the Yoly group, the location of a separate condition for the hero guild is maintained. The output remains the former local variables of the assistant and the journal section in the save.

Success takes precedence over failure or obsolescence. Old tasks are closed at the initial threshold of the chapter and only according to the states that the script processed. The game contract compares the order of all the called updates, serialized log and stored local variables. It changes mission fields and guilds between calls and checks that the table uses live values.  `JIVAT_ACTIVITY_EVENTS=0` and `JIVAT_ACTIVITY_RECORDS=0` switches are returned VM. [Enforcement](../../../Jivat/common/game/gamescript_rules.cpp) · [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### Combat perceptions of animals

`B_MM_ASSESSDAMAGE` and `B_MM_ASSESSOTHERSDAMAGE` they have a normal reaction to damage in the engine. They maintain combat priority, prey flight, retargeting after re-strike, companion support and witness response, taking into account guilds and visibility. The engine drives the effects of Beliar's weapon and lifts the ban on attacking a stone guard after two regular wake-up effects. The `B_AWAKE_STONEGUARDIAN.SLF` parameter is maintained. Holy Hammer Check uses existing inventory operations and saves `ITEM`. The game contract compares attack, escape, re-hit and defending the hero in both sides of the event.

`B_MM_ASSESSPLAYER`, `B_MM_ASSESSWARN`  `B_MM_ASSESSSURPRISE` uses native processors. The warning restores the current target or joins the pack to the attack and threat. Sudden appearance changes purpose while keeping queue. `B_ASSIGNDRAGONTALK` before checking for availability, the conversation links four regional and four general topics to the desired dragon, keeping the previous `SLF` fields and recording order. Contract compares commands, target, `OTHER` and theme owners. Local VM matched 1 344 with dragon and themes combinations.

`C_WANTTOEAT` treats the missing target from the old preservation as a guild 0. The attached call saves the arguments and returns the original reference to `TRUE` or `FALSE`. Local 28 566 matching combinations of guilds, empty arguments and beast signs matched in result and context of reference. [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

Sleeping Beast Tests the Relation of Guilds to the Source of Quiet Sound `B_MM_ASSESSQUIETSOUND_SLEEP`. The enemy source is transmitted to the native reaction to the enemy. The contract compares the normal perception with the original and separately calls the original sleep handler to test the real nested `BL` to the reaction to the enemy. `B_SUMMONEDASSESSTALK` releases the beast through a previous damage operation. The contract checks the registration of this reaction and the condition of the drafted wolf after contacting him. The light still registers the common conversation handler. [Gambling contracts](../../../Jivat/tests/npc_beast_perception_world_fixture.h)

Complete `gothic-placed-items-contract` on `85ba07b89` passed Ryzen for 7 min 40 s Confirmed body and damage response, change of purpose, hero response, warning, sudden appearance, quiet sound in sleeping beast and release of the summoned beast. The magazines are in `/mnt/shared/gothic-ai/enter-room-d53/contract-beast-reactions/`.

### The departure of plot ghosts

Quarhodron and Radamest’s departure from `ZS_GHOST` is now being executed through engine rules. They retain the order of teleportation, deletion, sound and single flags. Eight variables are related to the state of the engine and previous names in saves. Local reconciliation reproduced 2 187 flag combinations and eight wake-up inputs in the test environmentard bytecode and native code with effect stubs. [Ghosts](../../../Jivat/common/game/gamescript_socialroutines.cpp) · [Guard](../../../Jivat/common/game/gamescript_monsterroutines.cpp)

### Entrance to Minental in chapters 3 and 4

`B_ENTER_OLDWORLD_KAPITEL_3`  `B_ENTER_OLDWORLD_KAPITEL_4` is executed in the engine. Points and instances of the arrangement are read from the verified game package when registering handlers. In the third chapter, after the shooting of the three characters, the 43 NPC, the rune of fear and another item on the current hero guild are placed. In the fourth chapter, the engine maintains the order of operations with Ingres, Saint and Brutus, eleven pairs of the appearance and death of hunters, the conditions for the appearance of companions, entry in the journal and display of the chapter. The talbin interchange is also checked at the re-entry. Older Reservations Use Old Flag Names. `JIVAT_PLACEMENT_RECORDS=0` includes the initial handlers.

The VM matched the 12 combinations of the third chapter and 5 760 combinations of the fourth. Each variant is called twice, with the reconciliation of arguments, order of effects, flags at the time of call and context of the instance. Names, points and localized lines are taken from the player's database. [Location and entrance](../../../Jivat/common/game/gamescript_placement.cpp)

### Door and sudden opponent

`B_MOVEMOB` is used in standard perceptions, when demanding to leave, escort and in two story racks. NPC maintains the detected circuit in the previous local field. When the door is closed, the engine clears the queue and sets two actions according to the `DOOR` scheme with 1 states and −1. When the door is open or inaccessible, it retains the actions already taken. Continuation of the routine is put at the end of the queue when the door is found. In another scheme, the queue is maintained. In combat, `B_ASSESSSURPRISE` changes its target and exposes the `AR_GUILDENEMY`. The game contract compares the queue at the real door, the target NPC, the cause of the fight and the instruction counter. [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

The engine produces a message and sound for each of the four branches of the hack. When the key breaks without a successful attempt, he uses the previous throw with the threshold of 25 inclusive and reports a quiet noise from the hero.  90 -verified combinations of result, random number, stored parameters and noise source from the original VM.  1 531 has an interactive object of four standard worlds, the field is empty. To support programs with this condition, the usual call is saved. [Hacking](../../../Jivat/common/game/gamescript_itemroutines.cpp) · [Input MOBSI](../../../Jivat/common/game/gamescript.cpp)

In the standard program, the engine also processes 17 of the remaining inputs MOBSI. Five Mayan tablets keep reading marks and test the knowledge of the hero's language. For digging up a treasure and reading a book about a dragon, a branch was moved NPC. The character’s regular interaction with them and with tablets uses the initial actions and documents. The opening of the library door and eight other story events are performed with the same order of flags, sound, experience and character appearances. When opening the main gate of the Old Camp, the engine places 31 NPC and in the initial order causes a regular rule of death for ten defenders. Then he flies the flags of Garond and Brutus, runs the same roller and saves the flag of the opening gate. [Handlers MOBSI](../../../Jivat/common/game/gamescript_itemroutines.cpp) · [Game contract](../../../Jivat/tests/npc_activity_world_fixture.h)

### The spells of the NPC

The engine uses the `C_CANNPCCOLLIDEWITHSPELL` rules when it hits a spell NPC. Rules preserve normal, half, double and non-fatal damage, immunities, range limits and maximum health limitations. The initial parameters of the checks are still recorded in their fields. In a tested program, a regular lightning test the water and return the full effect. When you turn off events or records, the original works VM.

Local matrix compared 338 160 masks, parameter records and call sequences with the bytecode of the verified program. The game contract checks the call through a staffed point of collision, elements, undead checks, non-fatal damage and protection from spells of the other side. [Rules](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_state_world_fixture.h)

### Accounting for the use of spells

From the verified program "Crow’s Night" verified 33 handler `SPELL_CAST_*`. Of these, 30 write off the cost of an active scroll or a corresponding rune, then increase the cost of the active scroll `AIV_SELECTSPELL`. Two of these handlers, `BREATHOFDEATH` and `ZAP`, retain the parameter before being written off `SPELLLEVEL`. `INFLATE`, `SLEEP`  `SWARM` on application only increases the counter. The engine selects this entry in the normal `invokeSpell`. The cost is deducted directly, as in bytecode, so the negative value of mana in this call is permissible. The test uses an actually active object. [Implementation](../../../Jivat/common/game/gamescript_rules.cpp)

 `JIVAT_ACTIVITY_EVENTS=0` and `JIVAT_ACTIVITY_RECORDS=0` switches return these handlers to the VM. Entrance to magical states, effects, and flying objects travel their existing paths. Teleportation is conducted by a separate rule of the engine. The game contract compares the scroll, rune, level recording and use without writing off with the original execution. [Contract](../../../Jivat/tests/npc_activity_world_fixture.h)

Nine more `SPELL_CAST_*` handlers call on creatures as a staff world operation. The engine distinguishes between the Hero and NPC instances and saves the original number of creatures, the write-off of mana and the order of renewal `AIV_SELECTSPELL`. Calling the skeleton increases the counter before appearance, calling the guard before and after, the rest after. The Dark Army maintains the level of the spell and creates six creatures. The game contract compares the call of the hero and NPC, the cost of the scroll and runes, the counter, the number of creatures, their positions and context VM. [Contract](../../../Jivat/tests/npc_state_world_fixture.h)

At the application stage, `CHARGEFIREBALL`, `CHARGEZAP`, `PYROKINESIS` and `WINDFIST` retain the original `SPELLLEVEL`, write off their mana step and limit the remainder to zero. `FEAR` transfers to `ZS_MAGICFLEE` within a 1000 radius cm before decommissioning. `SKULL` write off the value of the scroll or zero the manu in the absence of an active scroll. The treatment of magician and paladin consistently checks the three original identifiers of active spell and changes health through previous engine operation. Only a branch without a match increases `AIV_SELECTSPELL`. Local reconciliation gave 10 368 matches to the original VM, including the number and order of calls, the publication of the item and the stored formal parameters. The game contract compares the use of the usual `invokeSpell`. [Contract](../../../Jivat/tests/npc_state_world_fixture.h)

Engine leads `SPELL_CAST_TELEPORT` and ten destination options. It keeps the order of requests for an active subject, warning about another world, writing off mana and queue of movement and animation. Local reconciliation passed 11 440 cases on bytecode and native performance with stubs of game functions. [Teleportation](../../../Jivat/common/game/gamescript_movementroutines.cpp)

The engine drives all 77 admission identifiers by mane in `SPELL_PROCESSMANA`. Of these, 45 branches use the general rule. The scroll passes if there is a cost of the scroll or rune, the rune passes in the presence of its value. The tolerance returns `SPL_SENDCAST` or `SPL_SENDSTOP` without being written off. The call publishes the active subject and stores the same three local variables. This entry is used by NPC in combat and the hero when starting the application. For ten teleports, the tolerance for mana deficiency returns the original `SPL_NEXTLEVEL`. When the button is released, four charged spells receive `SPL_SENDCAST`, the rest `SPL_SENDSTOP`.  696 Verification Options Confirmed Codes, Active Spell Requests, Service Fields and Manu. The Shrink processor continues to operate under its own rule. [Point of entry](../../../Jivat/common/game/gamescript.cpp) · [Implementation](../../../Jivat/common/game/gamescript_rules.cpp)

Twelve transformations apply the same tolerance thresholds. With a positive result, the engine writes off the full cost of the form and records its index through the `NPC_SETACTIVESPELLINFO`. At five mana units, the scroll allows conversion, and writing off ten leaves −5 as in the original. If the refusal is maintained the previous form. In local reconciliation with the original VM matched 864 combinations of shape, mana and parameters. The game contract compares a sheep and a dragon snapper on both sills, including the published item and local variables. [Contract](../../../Jivat/tests/npc_state_world_fixture.h)

Charging `WINDFIST`, `CHARGEFIREBALL`, `CHARGEZAP` and `PYROKINESIS` maintains a common level of the charge `AIVAR[88]`. The next step is written off one initial mana step after strictly exceeding the threshold. Lack of mana and exceeding the last stage stop the investment. Both lines of the original 34 identifier lead to the same rule `CHARGEZAP`. Local reconciliation 5 376 the combinations yielded the same codes, write-offs, levels and stored fields as the original VM. The game contract additionally checks the boundary values with the scroll and rune. [Contract](../../../Jivat/tests/npc_state_world_fixture.h)

The engine checks tolerance for `SLEEP`, `INFLATE`, `CHARM`, `SWARM` and `SUCKENERGY`. Sleep and bloating write off mana before target check. For a suitable purpose, the engine clears the queue and perception, then puts the former magical state. Charm triggers a cleanup of the crime and takes into account the attitude of the guilds and quests of Ignaz. Roy writes off the full cost of the rune, even if the scroll allowed him to. Zero-contribution energy draining requests first step of accumulation.  VM matched 3 816 combinations, including mana boundaries, target state, command order, crime, context and service fields. Game contract compares four spells on staff items. [Contract](../../../Jivat/tests/npc_state_world_fixture.h)

### Armour kits

Bytecode verification confirmed ten armor militia, mercenaries, novices, magicians, armor and leather armor. Their `ON_EQUIP` and `ON_UNEQUIP` record the former hero flag and change five protection fields by the value of `BA_BONUS01` if you wear a pair belt. The contract uses the armor that Micah appears with, and the same copy of the hero with a double belt. After downloading the save with the original handlers, equipment, flags and a single bonus withdrawal by the engine are checked.

The engine executes 35 pairs of simple wear and remove handlers. For 23 items, it consistently adds and subtracts the initial sign protection bonuses. For 12 items, it changes strength and agility through a regular attribute operation, including a bonus withdrawal restriction.  VM matched 26 880 sequences for putting on and removing. The game contract compares the order of five fields of the hero's protective ring and the withdrawal of two bonuses of the Mickey amulet. [Rules](../../../Jivat/common/game/itemdefinitionruntime.cpp) · [Contract](../../../Jivat/tests/npc_recovery_world_fixture.h)

 11 pairs retain the original order of direct records of current and maximum health, mana, strength and agility. When removing the mixed ring, the engine writes off the current mana value of the health bonus, as in the original handler. Removal limits keep 2 for health and 0 for mana.  VM matched the 35 200 sequences, including partially spent bonuses and values at the boundaries. [Contract](../../../Jivat/tests/npc_recovery_world_fixture.h)

Six belt handlers update the saved flag and add basic protection, and when paired armor, change five more protection fields. Nine artifacts recalculate the set bonus before and after the flag change, keeping intermediate values and a single sound and visual effect of the full set. The staff bonus to mana reserve applies only to the hero. The original VM matched the 56 448 sequences for these 16 pairs, including NPC fields, stored flags, and the order of effects call. The game contract is supplemented by the removal of the belt when wearing armor. [Enforcement](../../../Jivat/common/game/gamescript_itemroutines.cpp) · [Contract](../../../Jivat/tests/npc_recovery_world_fixture.h)

When the fire amulet is first put on, the engine opens the search and remembers the selected category. With each putting on and removing it retains the original references to the companions and the order of teleportation, creation and removal, sound and visual effect. 648 comparisons with the original VM covered the living, dead and missing companion. [Enforcement](../../../Jivat/common/game/gamescript_itemroutines.cpp)

The last nine handlers cover 13 assignments in seven items. Innos’ eye and death amulet retain their different order of recording protection and triggering effects. Orc elite ring keeps penalty to force. Three Rings of Water use a common hero handler with initial verification `ITRI_RANGER_ADDON`. The original VM matched 24 786 sequences, including animation, sound and visuals order, NPC fields and task flags. All 139 assignments from 70 items in this series are processed. [Enforcement](../../../Jivat/common/game/gamescript_itemroutines.cpp)

### Witness reaction to murder

`B_ASSESSMURDER` consider the distance, height and visibility of both participants. After these checks, the primacy remains with the usual assessment of the enemy. For the rest of the cases, the engine retains different reasons for attacking for killing a sheep, attacking a man by a beast and killing a man by a man. The sentry retains a record of the crime without a fight. The goal change branch, attitudes toward participants, and quest exceptions use the same state fields and former rule assistants.

The contract delivers a standardized perception to the witness and compares to VM the crime, the cause of the fight, the original target and the victim in the transition team. It also checks the priority of the enemy assessment, the recording at the sentry and the skip of the quest case. [Reaction](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_murder_world_fixture.h)

Three general rules are checked against the original bytecode. `C_WANTTOATTACKMURDER` retains exceptions on the guild, witness flag and cause of attack. `C_NPCBELONGSTOBL` uses two original NPC camp types. `C_NPCISDOWN` tests death, magical sleep and loss of consciousness and serves as a general rule for humans and animals. Calls from the remaining scripts enter these rules through the previous characters. The contract checks the result, saved links to NPC and pass the bytecode in native mode. [Rules](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_murder_world_fixture.h)

`B_ADDPETZCRIME`  `B_DELETEPETZCRIME` Updates the 19 Regional Counters in the Engine. There are five levels of forgiveness. The old characters read and write the same meanings. Saves use `game/daedalus` source strings, including values from old saves. One witness may be of two groups. In the calculation of forgiveness, the first group acts in the initial order. Recording retains the type of crime, day and level of forgiveness in the former fields NPC. Substitution of nested calls supports Torben's full-time death, charm and dialogue scripts. The contract compares counters and witness references, limitation, forgiveness and reoffending of the same gravity. [Counters](../../../Jivat/common/game/gamescript_rules.cpp) · [Contract](../../../Jivat/tests/npc_live_fixture.cpp)

The same counters read the dialogue via `B_GETGREATESTPETZCRIME`, `B_GETTOTALPETZCOUNTER` and `B_GETCURRENTABSOLUTIONLEVEL` in the engine. A search for a serious crime checks the groups in the initial order and moves to the next group in the absence of positive counters. The total amount and level of forgiveness are taken from the first suitable group. Comparison of 16 200 combinations with the original VM confirmed return values, references to previous characters and saved witness parameters. Three additional cases of Parlan's initial debt condition are verified. [Contract](../../../Jivat/tests/npc_live_fixture.cpp)

### Skill of weapons in equipment

 30 items tested base use 28 handlers of putting and removing that cause `B_ADDFIGHTSKILL`. Equipment uses the same assistant record as the designers NPC. She keeps his arguments and the order of the change of the stance. Two clubs have a sign of the effect when wearing the reverse. Checking the initial rack of a two-handed weapon reads the percentage of one-handed. Lessons, quest calls, and other object effects use the original path. The contract compares Yora and Hero equipment, bonuses and weapons withdrawals after downloading saves from mode Daedalus.

### Triggers for Irdorat's team

`EVT_ORKOBERST` resets the forced target selection of four orcs, places ten or eleven NPC and he changes the routines of Biff, Jack, Torlof and Mario. Torlof Captain adds one orc on the ship, and the living Mario chooses a group of skeletons instead of the undead orcs. The entry to the journal is added once, the text on the screen is cleaned at each operation. `EVT_UNDEADDRAGONDEAD_ENDSITUATION` checks the death of the dragon, marks the completion of the Hangar escort and changes the six orders of the team.  `JIVAT_PLACEMENT_RECORDS` Disconnection Returns Original VM.

The original VM matched 3 456 with combinations of stored marks, crew composition, captain, Mario and dragon state. In each combination, the first and re-operations, placement and call order, NPC fields and intermediate log and order records are checked. The comparison used a full-time program and test implementations of the game world functions. [Enforcement](../../../Jivat/common/game/gamescript_placement.cpp)

`ENTER_DI_FIRSTTIME_TRIGGER` checks the ship's key and agility at each operation. At the first entrance, he retains the initial conditions for the issuance of the rune to Archola and the heart of a stone dragon to the colonel of the Orcs, the appearance of objects, the restoration of the Eye of Innos, the records of the team and the screensaver of the sixth chapter. The original VM matched 61 440 's combinations of first and re-activation, including the edge of dexterity, both Eye variants, all heart and missing character combinations. [Enforcement](../../../Jivat/common/game/gamescript_placement.cpp)

## Risks

- **The subtleties of the original will be lost:** the moment NPC sets again after an interruption, the order in which two share an object. According to the rule "the spirit of the original, the performance is modern" this is permissible, but it will be visible only on clips.
- **Armor before the campaign changes the division of objects:** in the original, the object goes to the first person who reached. You need a reservation with a deadline, otherwise the distant NPC is holding the place for nothing.
- **Scripts ask for state in the middle of class** (dialogue, quests). Symbols and body condition are preserved; checked by existing e2e.
- **Generator common to combat:** change in the number of shots shifts the outcome of fights in runs. It doesn’t affect the game, it doesn’t affect the comparison of old and new runs – yes.
- **Two ways of execution during the transition** — debt until the switch is removed.

## Sources

Unreal Engine: [Smart Objects](https://dev.epicgames.com/documentation/unreal-engine/smart-objects-in-unreal-engine---overview), [StateTree](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-state-tree-in-unreal-engine). Kingdom Come: [Černý, Plch et al.](https://arxiv.org/pdf/1508.00377.pdf). S.T.A.L.K.E.R.: [interview A-Life](https://www.gamedeveloper.com/design/a-life-an-insight-into-ambitious-ai). The Witcher 3: [REDkit, community-leader](https://redkitwiki.cdprojektred.com/community+editor.htm). The Sims: [Forbus, Wright](https://qrg.northwestern.edu/papers/Files/Programming_Objects_in_The_Sims.pdf). Gothic: [Inside Gothic, routine](https://ataulien.github.io/Inside-Gothic/DailyRoutine).  Bethesda information – from wikis and forums, reliability low.
