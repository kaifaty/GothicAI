# NPC society simulation test environment

The core of society is losing the rules and decisions of NPC on the unloading of the game world. The same code is used in the test environment, when recording training episodes and in the game pilot. The order passed [engine-parity](../reports/society/2026-11-05-routine-parity/README.md). The teacher considers needs and available spaces, and [report3](../reports/society/2026-11-05-teacher-day/README.md) captures remaining problems with maximum time in critical needs and a share of anchor schedule per week.

Ground:
- [model of behavior for simulating society](../reports/Модель%20поведения%20для%20симуляции%20общества.md) — layers, needs, memory, steps;
- [total NPC memory for Gemma and Sol](../reports/Общая%20память%20NPC%20для%20Gemma%20и%20Sol.md) — the truth is written code, models offer edits;
- [character memory in model scales](../reports/Память%20персонажа%20в%20весах%20модели.md) — scales are skill, not event;
- [fast-track](../research_notes/Быстрый%20стенд%20для%20обучения%20поведения/fast_training_simulators.md) — how to build the fastest environments.

## How it works now

**Identity in journals.** [Society marks](../Jivat/common/society/journal.cpp) keep the simulation key and write `display_name` separately, before the optional need columns. NPC day records include `entity_id` and `display_name`. Use the scenario key to compare fresh runs. An actor's name may change or match another resident's name. The [importer](../Jivat/common/import/basegothicexport.cpp) resolves room ownership and timed object routines before writing the game package. Regenerate the base to include these assignments in a fresh district.

**Bodies-free area (prototype).** `JIVAT_SOCIETY_DISTRICT=<выгрузка v3 | манифест society-regions v1/v2>` adds residents with stable ID in independent regions (`PrepPool` with a chain of close shifts ≤ 120 c `bgWave`, `SharedCaches` + L1, 153 B/resident  `society-core` v3 checkpoint with v1–v2 reading, **v12** area save with reading v10–v11).  v2 Manifest Links Regions Through `links` / `link_topology` (`ring`/`grid`) and supports as manual (`society travel`), autonomous interregional travel (`migrations`, `society migrate`): O(log M) queue `borderDue`/`transitDue`/`returnDue`/`migrationDue`, non-blocking `bgWave`, stay in the target region with real `PlaceIndex` and return home automatically (`returnHome`, `freeGuests`). An order to a region no links lead to is refused and leaves the previous journey, its events and the awaited return as they were. A jump of the clock by more than 30 game seconds (a sleep, `set time`) plays the borders, arrivals and returns in between at their own times and in order (`replayTravel`), so a resident is where the ticking clock would have it. New visitors of the migration streams are not made up for: after a jump of up to 600 s each stream sends one at the most, after a longer one none, and the next sets out within an interval of the stream (`resyncMigrationStreams`). With `JIVAT_SOCIETY_DISTRICT_BODIES=<N>` (`society bodies <N>`), the nearest residents (including guests) in 60 m materialize, and beyond 75 m out of frame/shadow return via `syncActor`:  HP, death and rarefied inventory delta (`0 Б` for untouched residents, `society item`), when materializing in the class, native `Interactive` and `FpLock` are associated (with a clear release during dematerialization) a Long-range combat (`society fight`) are maintained in `Society::Combat::Encounters` spawnless bodies with two-way transmission `Far ↔ Live` (`ZS_ATTACK`) and maintaining active contractions in v8. Two residents without bodies start a fight (`startEncounter`, `society fight <a> <b> [lethal|0]`) only where they have met: alive, on their feet and awake, both standing in one region within 15 m of each other. Otherwise nothing happens and the reason is returned (`start` of the `resident_fight` event). Each fights as its body would come: health and items of its own by stable ID, the best weapon in hand, whatever became of the actor of the same name in the world. The word `training` at the end (`startTrainingEncounter`) orders a fight anyway: residents who are apart are put 2 m from each other and one without a profile gets a typical one. A fight already going on between two bodies is handed over as before. [The stairs 10k/100k/1M](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#the-stairs-10k--100k--1m-and-120-fps-windows-on-ryzen), [automigration](../reports/engine/2026-11-27-mass-far-sim/auto-migration.md), [play-off](../reports/engine/2026-11-27-mass-far-sim/district-game-bridge.md).

**S4-S5 and the game pilot.** `society-core` it is composed of the same source for CLI, game and package `society-sim`. The package leads independent worlds with individual grains and snapshots. `VecSociety.advance` returns NumPy arrays of NPC features, variants and masks. The C++ encoder is the same in all three cases. The vectors of different worlds are assembled into common continuous buffers that NumPy reads without any additional copy. [Checks and teams](#launching-the-package-and-policies).

**Watching in the game.** `JIVAT_SOCIETY_WORLD=<выгрузка v3>` launches parallel simulation when the world coincides and the fingerprint of the game base. In the new game, the start time, the NPC list and schedules are compared. Every five minutes the magazine shows a match of state, record and position for people. `JIVAT_SOCIETY_CONFIG` teacher's decisions. `JIVAT_SOCIETY_WEIGHTS` connects `.socnet` compatible, and a teacher is used if the error is correct. Both decision modes are designed to be monitored.

**Standing NPC.** With `JIVAT_SOCIETY_PILOT_NPC=SYMBOL#номер`, the kernel can hold one record already started `ZS_STAND_WP`. The usual NPC should be on the right point, be out of frame and beyond 60 m from the hero. The tolerance takes into account the `S_LGUARD` standard rack, in which the animation does not specify the body status tag. The engine resumes the native cycle after exiting the conditions. Pose, collision, perception, start and completion of the state remain in the engine. `Society pilot tick` writes the reason for the refusal or the result of the tick of the selected NPC when changing the result and shows the accumulated pass counters and regular gesture checks. Without `JIVAT_SOCIETY_WORLD`, the game goes its own way.

**Route one NPC.** `JIVAT_SOCIETY_PILOT_ROUTE=1` pilot `PAL_238_RITTER#0` night-walk `NW_CITY_PALCAMP_03` in `NW_CITY_PALCAMP_10`. The engine runs a regular `GotoWP`, then Society can take the current step away if its own simulation leads the same NPC to the same point. When approaching, hitting the frame or exiting the conditions, the engine continues from the current position. In both modes, one full-time performer leads the path cursor, movement, animation, collision, point locks and arrival.  `Society route` recording shows the change of performer and the number of steps requested Society. Seat reservations remain with the engine.

**Long walk (Phase A).** `JIVAT_SOCIETY_WALK`  `3` (`=0` turns off, `=1`/`=2` leaves the previous modes;  `JIVAT_NPC_SIM_TIER=full`, `JIVAT_STREAMING=0`, or `JIVAT_NPC_SIMPLE_MOVE=0` are not active).  `1` mode on the confirmed section of the calm person's path replaces the full `Npc::tick` with a short performer in the same position of the bypass order, leaving the native tick on the tops and when exiting the tolerance.  `1/2/3` modes are compatible with standing NPC (`WIDE=1` + `EARLY=1`) and with auto combat `JIVAT_FAR_FIGHT`.  `society_walk_*` counters in `npcscale stats` show coverage. [Plan and measurements](../reports/engine/2026-11-27-mass-far-sim/README.md#phase-a---prototype-walking).

**Permanent possession of the coming NPC.** `JIVAT_SOCIETY_WALK=2` retains the short performer and additionally leaves Society possession of the confirmed edge between steps. The calculation of the posture is suspended if it can be restored according to the accumulated time. The request capsule, coordinates, logic clock and pre/after NPC slot recording order remain in the living world: the delayed person does not disappear to the neighbor or beam. The external team, the strike, the change of state, the approach of the hero and the return of the full tick take possession through the general `wakeSociety`; his own record of movement keeps him alive. After the camera moves and before the first visible frame, NPC returns to the engine and catches up with the pose. Preservation materializes all owners, so the format of the save does not change. `society_walk_holds`, `society_walk_materializations`  `society_walk_owned` shows transfers and current ownership.

**Walking between events (`JIVAT_SOCIETY_WALK=3`, default).** On the confirmed edge, NPC passes the logic tick until the nearest term (individual `walkWorldEnds`, without mass reset of all going), maximum on the 32 step (~1,06 s, radius 240 cm with a rollback to 150 cm on steep slopes). The `std::optional<NpcWalkCursor>` cursor lies inside `Npc` without allocations and repeats the actual `dt` by O(1) via incremental `advanceCache` cache: the previous position is visible before the NPC slot, after the current position is visible.  `tickNpcs` controller bypasses `walkIntervalMask`/`walkFrozenMask` (`std::popcount`) bitmasks, touching only frozen bodies `publishWalkIndex`. `society_walk_slots_skipped` considers logic gaps, `society_walk_index_steps` – Frozen Index updates. Turn, arrival, cell boundary, face work and attention span remain native; compatible with `persistentSociety` and `JIVAT_FAR_FIGHT`.

**One post with reservations.** `JIVAT_SOCIETY_PILOT_POST=1`  `JIVAT_SOCIETY_PILOT_NPC=MIL_322_MILIZ#0` includes a pilot on a `FP_STAND_CITY_17` at the temple. Society it can wait a long way when the engine has already put NPC on the post and this NPC holds a single secure lock `FpLock`. Switching the wait saves native lock and gesture timer. Another NPC gets access to post after state point vacancy.

**Group in Khorinis.** `JIVAT_SOCIETY_PILOT_GROUP=1…32` includes a group pilot in the schedule. It checks `ZS_STAND_WP` and `ZS_STAND_GUARDING` at designated city locations. The guard must either hold an exclusive reservation of the post or wait at the regular waypoint of the current schedule. When approaching, hitting the frame or the appearance of an event, the engine leads the activity. With a delayed tick, the already allowed NPC retains possession as long as the same conditions are met. `JIVAT_SOCIETY_PILOT_CSV` writes real NPC withheld, transmissions and time Society. [Measurement CPU](../scripts/bench/README.md#society-npc-cpu)

**Group posture calculation.** `JIVAT_SOCIETY_PILOT_ANIM=1` skip the animation pass at NPC, whose routine leads to Society, while he is out of frame, beyond 60 m and his posture does not need the engine. Staffing clocks of condition and gestures go further. When changing the layer and during mixing the posture, the standard calculation frequency operates. The engine uses the accumulated time and recalculates the pose when returning control, the appearance of NPC in the frame or the physics turns to the bones. Profile separately counts missed animation updates and restores. [Position check](../scripts/bench/README.md#society-npc-cpu)

**Early group ownership.** `JIVAT_SOCIETY_PILOT_EARLY=1` includes a pause in the calculation of the pose and allows you to skip the regular tick for the already admitted Society NPC at a quiet post. Check before `Npc::tick` checks schedule and armor, range and visibility, gesture time and work for the regular body. The state clock continues to run from time of world, the date of the next check of the routine is updated according to the state rule. When an active gesture, event or movement works a regular tick. The collision capsule remains registered, the posture is updated before the first display. `society_npc_tick_skipped` counts the passes over the regular thinning of tics. [ CPU measurement and return check](../scripts/bench/README.md#society-npc-cpu)

**Standing and waiting throughout the map.** `JIVAT_SOCIETY_PILOT_WIDE=1` expands the group pilot to people with appropriate routines around the world. The admission includes security, standing at the waypoint, a counter with crossed hands and standing waiting for free space at the timetable point. Waiting NPC keeps full-time seat vacancy subscription. At admission, the order line, stage, terms and armor of the occupied point are checked. Before the gesture, the regular calculation updates the posture history that mixing uses. Occupied objects, active item timers and scripting states without an event schedule drives the engine. In the profile, the `Society group early tick` entry marks the first real missed staff tick of each NPC. [Comparison with urban group](../scripts/bench/README.md#society-npc-cpu)

**Daily schedule.** [Npc::tickRoutine](../Jivat/common/world/objects/npc_routine.cpp) ends a scheduled row on the first free simulation tick at or after its deadline. The route, queued commands, combat and dialogue can delay the handover. A queued attempt to attach to furniture observes the same deadline. A perception callback runs only when due. Unscheduled monsters keep their perception cadence. This rule applies with and without terrain streaming. Compare [a full day](../scripts/bench/npc-day-parity.bench) in both modes using the [6c limits](../scripts/bench/npc-day-parity.tolerances-6c.json).

**Permanent possession of standing and sitting NPC and distant monsters without unloading the world (`JIVAT_FAR_IDLE`, `JIVAT_FAR_MONSTER`, default on the).** The autonomous native tracker `WorldObjects::FarIdleState` (`worldobjects_faridle.cpp`) keeps calm standing and sitting people (`ZS_STAND_*`, `ZS_SIT_BENCH`/`CHAIR`/`THRONE`Waiting for a seat to be) occupied and monsters in six regular routines PHOTOS (`ZS_MM_RTN_ROAM`, `WUSEL`, `REST`, `EATGROUND`, `SLEEP`, `ORCSIT`, with `GameRules::monsterRoutineWindowEnd`, excluding `GIL_Stoneguardian` and `GIL_DRAGON`) further 60 m out of frame and shadow without external file `JIVAT_SOCIETY_WORLD`. Uses the same general `nativeNpcMask`/`nativePoseIndices` masks, schedule/gesture queues (ordered by `creationSeq`; monsters share a perception clock by period and next deadline). On wake the actor recovers the next beat observed on actual world steps. This avoids extrapolation from the last frame. The tracker uses a 64 m grid ([`interestcells.h`](../Jivat/common/world/interestcells.h), shared with the projection), a single `wakeSociety()` entry point and the admission checks in `Npc::trySocietyEarlyTick(true)` and `Npc::tryFarMonsterSleep`.  `JIVAT_FAR_IDLE=0` (all) or `JIVAT_FAR_MONSTER=0` (monsters only is turned off); not automatically active in `JIVAT_NPC_SIM_TIER=full`, `JIVAT_STREAMING=0`, `JIVAT_NPC_SIMPLE_MOVE=0` and in the frozen world of the arena a in clear `JIVAT_SOCIETY_WORLD` with `PILOT_WIDE=1` + `PILOT_EARLY=1` gives up possession `SocietyProjection`. Before saving, downloading, changing the time and deleting NPC, all sleepers wake up without changing the save format. Counters `far_idle_sleeping`, `far_monster_sleeping`, `far_idle_sleeps`, `far_idle_wakes`, `far_idle_skipped` are displayed in `npcscale stats`. [People](../reports/engine/2026-11-27-mass-far-sim/far-idle.md), [monster](../reports/engine/2026-11-27-mass-far-sim/far-monster.md).

**Permanent possession of standing NPC (pilot with the driver `JIVAT_SOCIETY_WORLD`).** With simultaneous `JIVAT_SOCIETY_PILOT_WIDE=1` and `JIVAT_SOCIETY_PILOT_EARLY=1`, the tolerance gives Society ownership prior to the first return event. The engine's missing these NPC in the native tic and in the calculation of the posture until it is needed.  Society changes, NPC regular events and activity dates return ownership. The queue of gestures binds the return to the regular tick and resumes the calculation of bones for mixing in advance. Tick mask keeps order NPC. Checking the hero, camera and shadow bypasses the occupied cells before the tick and after the camera movement. References to NPC, collision capsule and dot armor remain with the engine. Before saving or resetting time, ownership is returned to the engine. The pilot is clearly on. [Measurement and return verification](../scripts/bench/README.md#society-npc-cpu)

**Conservation.** Active world with simulation enabled writes a separate section `worlds/<имя>/society`. The section saves the version, queue and generator, reconciliation of unloading and settings, NPC binding and network memory with a weight print. Reconnections are restored after loading the native world. In the absence of a section or incompatibility, the game continues the regular simulation. When the world changes, the old engine saving mechanism operates.

**Sitting NPC.** The permanent pilot also allows sustained `ZS_SIT_BENCH`, `ZS_SIT_CHAIR` and `ZS_SIT_THRONE` sessions with event recording. When landing, the current NPC waypoint is reset, so Society checks the order line by its own point. The engine stores the occupied space and collision on the actual binding to the furniture. The frame, visible shadow, approach of the hero, the change of the object and the schedule return NPC to the standard tick. For a sit-down gesture timer, Society 's queue pre-prepared the pose and gives the staff handler a throw on his usual tick.

**Long-range stand-up fight.** `Society::Combat` decides on the fights on the events in the common core. There are hand-to-hand people and beasts, arrows, magic, multiple sides, death and knockout. Promotion is on the nearest event: readiness, approach, release, hit, periodic action, exit or end. Ammunition or mana are used if the hit is in time for the battle deadline. At each moment, the fighter owns one fight, and the picture saves already released attacks, resources and random state. The [`npcfight-handoff`](../scripts/bench/README.md#native-npc-calibration-duels) test bench team transmits one archer fight, two NPC with one-handed weapons or one wizard against the target. When the hero leaves, she waits for the completion of regular arrows, a magical projectile or one open swing. Zamach retains the full-time animation, its movement and blade contacts while new battle teams are suspended. When returning, the events already released are completed Society. Release decommissions arrow or mana, hit changes HP. The test bench is set fixed timers of long-range mode, the damage is taken from the first regular hits. Calibration and in-game inclusion remain plan stages.

**Automobile in the game world** (`JIVAT_FAR_FIGHT`, default on; `=0` switches off, is also not active in `JIVAT_NPC_SIM_TIER=full`, `JIVAT_STREAMING=0`, or `JIVAT_NPC_SIMPLE_MOVE=0`). For 60 m fights from the hero out of frame and visible shadow – including `N vs M` groups, one-way hunting, close-quarter approach to 18 m with floor/wall check and declaratively allowed direct battle runes (`GameRules::directRuneManaCost`) - the world stores one impact period with calibration `hits_v3`. Caste and hit go through common with close-quarter combat `Npc::applyFarCombatHit` and `Npc::commitFarSpellCast` (`damageValue`, `ModKit`-hooks, `PERC_*`); unknown and complex effects remain native. Between strikes, fighters miss the usual tick, posture and physics; timelines, targets and generators are saved in `far-strikes` v3 (with reading v2). [Conditions, calibration and measurements](../reports/engine/2026-11-27-mass-far-sim/far-fight.md).

**The core `society-core`** (step2) loses the day of all 1053 NPC landing `society-world` it is like a world of events, and repeats the engine’s native day:
- **He knows.** Reads the unloading of v1, v2 and v3, loses the schedule according to the rules of the engine, keeps a binary event log and removes five-minute marks with positions. A return picture in the middle of the day gives the same tail of the magazine. With the setup file, people have needs (below). With a `decisions` section and a `teacher` or `random` policy, people choose classes (below);  `routine` policy does not ask for solutions.
- **Engine parity** — worldwide against `npc-day-parity` (`day-headless-full`) for 370 people.  `ZS_*` outside the junction windows is the same as 99,76% threshold (95%). Place within 10 m – in 99,77% (threshold 90%; self-propelled states don't count, with them 99,79%). Median error time on the 531 transition – 0,37 game minute, p90 — 2,17 (threshold median 2 min).  v1 Core gave 76,82%, 99,46% and 3,24 min. Monsters, for information, the state coincides in 99,94% marks. [Report with causes](../reports/society/2026-11-05-routine-parity/README.md).
- **Rules** (each measured by the engine log, constants in [`society.h`](../Jivat/common/society/society.h)):
  -  `start`: NPC is on `start_waypoint` and immediately executes the record, which is valid for the rule `Npc::currentRoutine`. He's not doing it routinely `start_aistate`;
  - the state lasts until its end of `stateEndAt`, as in `Npc::endTime`: usually the end of the record. The recording in force at the same time can change: in the hole of the schedule, the engine restarts the recording that ended last, until the same hour tomorrow.  `StartDelay` = 20 starts the recording state at that moment after the end;
  - NPC it goes to the point of its recording already in its `ZS_*`, as in the engine. If the point is closer to `NearPointCm` = 5 m (`TA_DIST_SELFWP_MAX` scripts) or the `waypoint: null` record, it executes the state in place;
  - shortest path on the ribs; time – length/self walking speed NPC × 14,5, in whole game seconds. No running routine. A point in another component of the NPC network is transferred with an event `teleported`;
  - `ZS_GOTOBED` at the point passes `ZS_SLEEP` via `SettleDelay` = 15 s (`FollowStates`);
  - `start_aistate` restart every 4 hour from launch. For `ZS_MM_ALLSCHEDULER`, the state is selected by the `mm_schedule` clock: the first window, or window, into which time enters `OnlyRoutine`.
- **Needs** (S3first part; [setup](#8-setting-file)). People have seven needs: food, sleep, toilet, communication, business, faith, leisure. Levels of each range from 0 to 1, where 1 is full and sleepy. With the `decisions` section, the needs of the `no_needs_guilds` guilds (orcs: 347 people with needs from 370) do not have needs, and the need without a way to satisfy it within the path from the points of order is not in the case: it does not decrease, it does not enter the fences ([below](#solutions-as-done-in-c3)).
  - Between events that change occupation (`activity_started`, `travel_started`, `arrived`, `teleported`), the level changes linearly and is held in the direction of the change 0.1. This is a decrease plus what the current `ZS_*` gives while the person is standing instead of walking. Sleep, communication, business, faith and leisure decrease only in reality, food and toilet - and in sleep.
  - Decline in each: speed from the file a draft (of the brief with three edits of the)presenter, character multiplier by card (talking speeds the decrease in communication; without a card all scales - 3), weight of faith by guild and noise ±15% from grain.
  - The moment when the level crosses the threshold "low" or "critical", is considered in advance and put in a queue, there are no tics.  v3 is written `need_threshold`, and the grades are.
  - In `routine`, needs solve nothing: behavior is the same event per event, the contract is the same.
  - Turn off – do not ask `--config` or ask `"needs": []`: the log and bytes per byte are the same as without the need to.
  - Where the schedule of needs does not close — [report](../reports/society/2026-11-05-needs-under-routine/README.md). The toilet is not closed to almost anyone: `ZS_PEE` performed by a 2 person from the 370. Food routine does not have 319, sleep – 265, leisure – 328, communication 250- I'm doing it 185Prayers are at 357 man. Those who have a sedative occupation, he often enough. Not enough when between classes a long break: food once a day, sleep 5 h, work half a day.
- **Decisions** (S3; [done](#solutions-as-done-in-c3), [report](../reports/society/2026-11-05-teacher-day/README.md)). People with routines, except for the protected, guilds without needs (orcs) and guards, decide as long as the record is valid - post, and `posts_release_for_needs` is off. The decision point is the beginning of free recording, the need for "low" free recording or a chosen occupation, to "critical" in the anchor, the end of the chosen occupation preemption (a free recording need that is predicted to become critical in the next anchor recording) and retry after an hour until the need for a danger zone is filled with what NPC does.
  - **Menus** up to 32 options: `routine` and `use` items of views from the setup within 60 game minutes of the journey - mobsi, free points, the nearest street point for toilet and sleep on the ground, food in your or guild room, by the fire and in the tavern. The first are the species that satisfy the need for "low", "critical" or forecast. The mask covers someone else's, busy (keep users schedule and selected classes with reservation), beyond the limit along the entire path with the remainder of the ongoing transition, prohibited guilds and, in the anchor record, everything that does not satisfy critical need. Choices beyond masks — `std::logic_error`.
  - **Teacher** — drop of the Keramati–Gutkin drive against the schedule for the same window (not shorter than 60 mins and paths plus an hour of class; after class - the way back and the schedule) minus the path, bonus started, softmax among the three best on the generator of the world. Need critical in forecast is considered by forecast. `random` — match-up.
  - **Enforcement.** NPC he goes to the place and makes a state of view until the assignment of needs, in anchor recording - until they come "out of" (low his own end, `AboveLow`). Term: from `min_dwell_min` to maximum view. NPC the order holds the place of the species in which it is made by the state: the mobsi of its point or the free point in 8 m; the chosen occupation at the place where the user came to the schedule, inferior to him ([placement](#solutions-as-done-in-c3)). Events: `decision_requested`, `action_chosen`, `action_failed`, `activity_finished`, `place_held`, `place_released` (magazine v6). In the marks - the source and the purpose, in the picture - armor, places of order and classes.
  - **Turn it off** — `--policy routine` (by default:)the journal and byte markings in bytes as on `main`.
- **Social simulation core (S6-a)** ([architecture](../reports/society/2026-12-15-social-policy-architecture/README.md), [`data/society/social_config.json`](../data/society/social_config.json)). Opt-in via `"social": {"enabled": true}` (off in `data/society/config.json`). Simulates all human NPCs equally (`equal_simulation`, no static plot ban), adds compact social memory (`RelationSlot` 12 B, cap 16/32 with `Pinned`/`ActiveDebt` protection and `PlayerId`; `BeliefSlot` 16 B, cap 8, `toldCount <= 3`, 3d/14d TTL; `Task` 32 B with delegation chains), universal `DutyGroup` shifts with proportional pay and `ShiftHandoff`, 3-resource economy (`gold`, `food_stock`, `goods_stock`) with dynamic prices and merchant refusal (`aff <= -50`), paired Class I/II protocol (`Approach -> 2-option Respond [Accept, Decline] -> PairedActivity`, `JoinChat` up to 4), personality-gated `Steal` (`honesty <= 2`), validated `Patch` API, `Traveler` v2 migration (up to 4 beliefs), Journal v8 (`13..24`), checkpoint v5 (strict v7, reads v6, private jobs v8, households v9, supply orders v10), `--trace <npc>` in `gothic-society-day`, and `scripts/society_day_report.py` v8/`--days`. Verified by `gothic-society-social-contract` and `scripts/tests/test_society_day_report.py`. Limitations: uses deterministic C++ Social Teacher until Phase 2 `SocPolicy` (`.socnet` v2) and Phase 3 `ReactPolicy`.
- **Social data and replay.** The opt-in config maps guilds, NPC ID fragments and state names to occupations and economic activities. Home and campfire meals debit one serving on arrival. A full recipient blocks a delivery. Transfers require present residents or an explicit external party. Unpaid task rewards survive social checkpoints and settle by resident ID on return. District saves write v11 only for social transit packets and still load v10. Foreign NPC and waypoint references do not carry over between unrelated world exports.
- **Long runs (Society Lab 1.5).** Use `gothic-society-day --world WORLD --config data/society/social_config.json --policy teacher --seed 1 --days 365 --summary-only --out YEAR` in a fresh directory. See [viability](#viability-sweep-2643) and [Khorinis](#khorinis-transfer-audit-2644). Needs social policy. CSV spans start, months, years and end. Omit for traces. Totals cover residents with needs. Shelves count separately. Compare cumulative events, decisions, chats, trades and paid shifts at matched seeds and durations. Soft restocking and overdrafts default on. [Cooking](#voluntary-home-cooking-3126) and [pantries](#personal-pantry-3127) are opt-in.
- **Strict economy.** Set `social.strict_economy` in a config copy (default off). [Civic food trials](#civic-food-service-3087) and [meal aid](#municipal-meal-aid-3109) are opt-in. In strict mode only funded shifts, ordinary wages and public rewards settle. Unfunded wages lapse. Unpaid rewards are retried after daily taxes. Strict mode requires the teacher or random policy. NPCs trade from their own balances, merchants pay producers themselves and a sale returns one eighth to the treasury (rounded half up). At daily maintenance, if treasury cash is below the opening 10,000, each active resident pays a quarter of cash above two base meals, rounded down. Shops also protect four current delivery bids. The trigger is checked once before collection. It is not a hard cap.
- **Freshness.** Strict packages can set `social.food_lifetime_hours` (integer 1–8,760). Omit for daily and weekly losses. [Stores](../Jivat/common/society/food.cpp) date initial stock at world start and new harvests at completion. [Transfers](../Jivat/common/society/social.cpp) spend the oldest unit in the selected store first, including reserve deposits. A lot yields two same-age portions. One lifetime applies everywhere, even to the last two rations and the pantry. Tools still wear weekly. The scheduler removes expired units before other events at that second. [Tests](#food-age-2928) and [storage replay](#storage-replay-2929).
- **Credit.** Strict cash help transfers up to ten coins between known local residents with reciprocal slots, no mutual debt and no outstanding borrowing. The lender needs 25 coins and the recipient less than one base meal. Food help is a gift. A cash advance earns no interest or social bonus. Both claims persist across saves. At the next daily maintenance before tax the borrower repays in full if one base meal would remain. Otherwise the loan stays open without write-off, blocks further borrowing and counts another late loan-day. Manual task and relationship edits cannot settle it. External resource patches are rejected. Both journal and summary runs check resident balances, treasury solvency and total money daily in this single-world scenario.
- **Production.** Strict mode disables free restocking and outlaw subsidies. Any non-shop worker can harvest (`harvest_states`, defaulting to `food_states`). Producers and residents below the meal price can also make nonfood supplies. One lot takes an hour or 30 minutes if the best funded bid exceeds three quarters of base bulk price. [Interrupted field work](#interrupted-field-work-2925) can resume on the same plot. Limits are four lots per type with a bid and one without. The teacher favors higher bids. A bid alone guarantees neither a route nor reserved cash.
- **Delivery.** Suppliers walk their goods to a shop. With economic memory off, if nearby search yields no offer and menu space remains, they check the shop directory for a reachable alternative within the same travel limit. Arrival rechecks presence, hostility, cargo, capacity and cash. A successful delivery with travel pays the carrier one extra coin from the shop. Retail prices move within ±20% of base before rounding. Food bids are capped at three quarters of the cheaper of two meals and one bulk pack, rounded down with a one-coin minimum. Each food lot needs two free slots and yields two portions. A quarter of target stock is reserved for meals. Only merchants take nonfood deliveries, up to two units at a quarter of base goods price each. A tool wears out weekly. Without age tracking, daily spoilage removes one cargo lot per holder, one shop portion above half capacity and one personal ration above two.
- **Economic memory.** Enable `social.economic_memory` alongside `strict_economy` to replace the world bid and distant shop directory with local information. It defaults to false. [Social observations](../Jivat/common/society/social.cpp) share eight existing belief slots with ordinary news. Economic entries store a coin amount in `subject`, waypoint in `object`, source category, original minute and confidence. Residents see funded harvest bids and shortages (under two portions) at nearby shops, paid assignments and delegation offers, missed wages and unpaid rewards. Shops at one waypoint contribute the highest available bid and shortage price there. A direct sighting has strength 240/255. Gossip can start ten minutes after observation and scales strength by 0.7 with a trust adjustment. Retelling preserves the timestamp. Reports expire after the configured gossip lifetime (three days by default). A new observation can correct a rumor. Withdrawn offers stay local and do not compete with live gossip. World-local reports do not import into a different world.
- **Private work.** Set `social.private_hiring` to true with strict economy. The default is false. [Social actions](../Jivat/common/society/social.cpp) let a local resident offer to harvest one lot for an undersupplied retailer. Each side can hold one order. The shop must have space and less than half its target stock. Beginners need a shortage below one quarter. Farming skill (1–5, default 3 for producers and 1 otherwise) plus experience caps at 5. The shop discounts the goods bid by one coin per two missing levels, paying 1–16 coins or offering one personal ration if short of cash and holding more than two. The teacher considers the quoted payment, cash, missed wages, experience, courage and affinity. Ignoring the option declines it. Changed terms on arrival invalidate the offer.
- **Settlement.** An accepted order lasts eight hours. Eligible field sessions [accumulate within the contract](#contract-work-2927), from 60 minutes at level 1 down to 30 at level 5. Delivery converts one new lot to two portions against the agreed payment. Without supply orders there is no escrow. Death, departure, spoilage, duty, timeout or failed settlement can end the deal. The worker keeps any surviving crop. Full shops take no new orders and the ordinary one-lot speculative limit remains. Private work cannot also earn public wages. Checkpoint v8 preserves contracts and career history for native residents. The existing journal records the sale action class. Use `--flows` for job counts and matched payments. Role rows track opening cohorts throughout.
- **Careers.** Two deliveries turn an unaffiliated citizen into a producer. After consecutive missed shift payments a worker may leave the roster. Tolerance starts at two misses, rises with loyalty to a colleague or low courage, falls with high courage or experience, and never drops below one. Departures leave the required post vacant. If no active retailer remains, daily maintenance looks for a solvent customer with fewer than two rations and an independent resident with capital for two meals and one pack. Trade skill (1–5, default 3), experience and capital rank candidates. The new shop opens empty with the resident’s own money and existing contacts. This experiment covers harvest orders and local retail only. It does not create new work sites or automatically fill public vacancies.
- **Funded orders.** Enable `social.supply_orders` with `strict_economy` and `private_hiring` to replace speculative private offers with funded shop orders. Shelf capacity must fit one remaining portion and two lots, plus a consignment if enabled (five or seven portions). The default is off. [Retailers](../Jivat/common/society/social.cpp) check shelves after the first hour and at daily settlement. Below two portions a shop sets aside two current harvest bids, each capped at 16 coins. The order expires at the next daily settlement. The existing private job menu signs one worker at a time when a full eight-hour term fits. Farm skill affects work time. Workers must reach the retailer with the harvest. Each accepted lot releases exactly one payment. Four portions on the shelf, shop closure or expiry cancels any remainder and refunds unused coins. A failed worker attempt leaves time for another worker.
- **Emergency stock.** Enable `social.food_reserve` with funded orders. Each retailer can hold four extra portions for its customers. A real food delivery puts one portion aside if at least two remain for sale. A sale below two releases just enough to refill the shelf if available. Only the retailer can issue stock, at normal retail terms. Without age tracking one stored portion spoils weekly. Unwitnessed theft from a sleeping retailer takes a reserved portion before personal food. Closure loses that shop's emergency stock. No common district warehouse or free ration entitlement is assumed.
- **Diagnostics.** [The flow report](../Jivat/game/societyflows.h) reconciles `order_locked - order_paid - order_refund` against `order_escrow` per shop. Include escrow in total money. `order_paid` is already part of private wages. Checkpoint v10 saves the order balance, deadline and reserve alongside the hired worker. Shop rows report the first shortage, detection, paid delivery and restoration to two portions in seconds from start. Blank means unobserved. These first occurrences can refer to different shortages. Ordinary trade can restore a shelf before an order arrives. For the first paid lot, `paid_order_at`, `paid_hire_at` and `paid_walk_at` identify the posting, signing and final delivery choice. `paid_recovery_at` is set only when this delivery lifted the shelf from below two portions.
- **Households.** Set `social.households` with `strict_economy` to enable two-person households. The default is off. At daily settlement [social.cpp](../Jivat/common/society/social.cpp) pairs native residents through their existing contacts. Both must have current affinity of at least 10 and trust of at least 128. Each may withdraw by falling below either threshold. On departure or separation the pair splits the pool, with the remaining member keeping odd units. Simultaneous withdrawal gives the higher slot the remainder. Death passes the balance to the survivor. Portions beyond personal capacity spoil.
- **Ownership and work.** Each member can contribute one spare portion daily and up to one base meal price above a personal reserve of two meals. A single shared balance holds at most four portions and two base meal prices. A member eats personal food first. [Arrival](../Jivat/common/society/decide.cpp) rechecks availability, so the first request consumes the last portion. A successful shop meal can draw only its shortfall. Transfers, debts and other purchases cannot spend the pool. When fewer than two portions remain, the poorer available member (lower slot on ties) favors field work. One field session of at least an hour yields two shared portions instead of saleable crops or wages. Shops, shifts, tasks and private orders take precedence. Access has no travel cost within the district. No kinship, illness model or larger groups are assumed.
- **Accounting.** Checkpoint v9 saves membership and balances with or without private hiring. In `--summary-only --flows`, personal `gold`, `food` and `no_gold` exclude shared reserves. Add world `home_gold` to wallets and treasury for the money invariant. `home_food` counts shared rations once. `home_members` counts residents and `no_gold_with_home` counts empty wallets with access to some shared food or money, even if insufficient for a full meal. `home_work` counts unpaid harvests. Inflows go to individuals, outflows go to the pool. [The runner](../Jivat/game/societyflows.h) reconciles both sides daily.
- **Planning.** The [teacher](../Jivat/common/society/decide.cpp) estimates food days at two portions per day and cash days at one base pack per day. Subtract outstanding obligations and count accrued shift pay only if the shift ends within the food horizon (at least half a day) and before the next settlement when indebted. A report of nonpayment discounts income and work opportunities. The plan ranks stocking up, selling, working and keeping the routine. Only settlements move money. A supplier ranks reachable shortages first, then reachable price reports within the remaining travel budget. The supplier can visit a reported point without knowing if a buyer is still there. On arrival suppliers skip shops without room or cash for the lot and freight. Harvest production uses a confidence-weighted remembered bid. Tools have no remembered bid. These estimates use no flow report. Existing peer offers, needs and travel constraints still apply.
- **Local trade.** In strict mode, set `social.direct_trade` to false to disable peer exchange and `social.consignment` to false to disable commission sales. Both default to true. In [social.cpp](../Jivat/common/society/social.cpp) a free resident with fewer than four rations can see up to two local harvest offers from non-shop residents. One lot yields two rations. A seller with surplus accepts a bid of three quarters of base bulk price rounded down (minimum one coin). For the last lot the seller counters halfway to base, rounded up. If the buyer cannot pay, the seller accepts one tool while holding fewer than two. The buyer can decline. Arrival rechecks terms, capacity, funds, stock, proximity and both parties' availability. Only native residents participate. There is no self-consumption of raw cargo.
- **Commission.** A shop unable to fund a delivery can reserve two shelf slots for one harvest lot at base bulk price (minimum three). Each owner can have one outstanding lot. The shop pays nothing up front. On sale to another resident it keeps a quarter rounded to nearest, pays the usual sales levy from that fee and credits the remainder of the gross price after commission to the owner. The owner can reclaim the lot before sale. The teacher leaves it listed. Daily close after spoilage or either party's departure returns unsold cargo if it fits, otherwise the lot spoils. The price and next daily deadline are saved with both participants.
- **Trade counters.** `bulk_filled / demand_rows` measures two-ration purchases per eligible decision, including repeated demand and rows without offers. It excludes single meals. `counter_offers` is part of `peer_offers`. `peer_refused` includes unavailable candidates and failed direct settlements. Barter counts in peer volumes with zero cash. `deposited - returned - consigned_sales - lot_spoiled` counts open lots. Cancellations are included in returns. Commission is gross of tax. The social contract checks stale quotes, capacity, empty tills, cancellation, expiry, loss and sale across a save.
- **Gathering.** Each outdoor gathering point has its own shared stock. It starts full (`forage_capacity`, default 2) and regrows one portion per `forage_regen_hours` (default 12) up to capacity. The menu hides depleted options. Arrival takes one portion if still available. One portion takes up to 30 minutes or the shorter configured activity duration. On release the resident eats the fraction gathered, up to 0.75 satiety. Interrupted work loses the remainder. Neither travel nor cooking feeds the resident. With hiring and households disabled, strict checkpoint v7 stores point recovery times, food cargo and outstanding lots. It also distinguishes new terms in transit from v6. The reader accepts v6 with no consignments. Legacy v5 lacks that provenance and is rejected for strict replay. Ordinary mode retains v5. Traveler payloads append a cargo count only when carrying harvest.
- **Supply counters.** `harvested` is part of `goods_made`. `cargo_sold` and `tools_received` split successful strict deliveries at world level. `freight` is included in goods revenue and cost. `planned_delivery_sec` includes chosen journeys even if interrupted. `supply_full` and `supply_slow` count blocked production blocks. `wider_offers` counts extra menu offers. `route_missing` and `route_far` count unreachable and over-budget supplier candidates. `delivery_rejected` counts failed sales on arrival. `forage_skipped` counts depleted candidates, `forage_empty` refusals on arrival, `forage_taken` successful draws, `forage_eaten` completed portions and `forage_partial_sec` work on interrupted draws.
- **Reading the CSV.** `critical_food` counts people at or below the food threshold at the instant of the snapshot. `empty_shops` counts depleted merchants. `goods_trades` and `forage_starts` count cumulative deliveries and stationary gathering starts, including repeats. `first_empty_treasury_day` is the first daily sample at or below zero, or -1 if none.
- **Flow audit.** Append `--flows` to the summary command for `society-flows.csv`. Omit it for the original single CSV. The day runner reconciles every NPC's gold, rations, goods and shop stock plus the shared treasury daily against opening balances and cumulative transactions. It stops on a mismatch. Counters live outside checkpoint state. This covers one world without external patches or travel between worlds. See [flow report](../Jivat/game/societyflows.h) and [time sampling](../Jivat/game/societyduration.h).
- **Resident access.** Add `--access` to `--summary-only --flows` with Teacher and strict economy to inspect individual earnings and the merchant options considered at decision time. Omit it to skip resident, market and contract traces. [Compare paired runs](#resident-access-2926) with `scripts/society_poverty.py`. The trace observes only the candidates examined by the policy. It cannot certify village-wide availability or isolate causes of hunger from correlations.
- **Reading flows.** World rows are daily. Role and district rows are separate partitions at 0, 7, every 30 days, 365 and the final day. Shop rows use NPC indices and overlap those groups. `sales_tax` is part of `tax`. `late_loan_days` measures accumulated arrears duration and `mask_full_shop` counts shops without space for the offered load or refusing its type. District means starting waynet point family (e.g. `NW_CITY`, using the linked waypoint for a freepoint), not current location or a political boundary. Amounts are cumulative coins or physical units, stocks are instantaneous. Shift and work misses are unfunded amounts with separate counts. Deferred rewards count initial deferrals, even if later paid. Clearing is the default treasury purchase subsidy. Food bought and eaten refer to personal stock. Purchased meals are eaten immediately. Only food deliveries yield shop portions in strict mode.
- **Trade and wealth.** Sale rows count unanchored decisions with goods, including rows without a merchant candidate. Offers count inserted sale options. Masks count rejected merchant candidates (closed, hostile, travel) or unavailable options (stock, reserve, buyer cash, shop cash). One row can have several masks or offers. The `fail_*` counters cover all rejected transactions at settlement, including the `delivery_rejected` subset. Wealth is personal gold including zeros, excluding treasury. Percentiles use floor of (N−1) × p. Gini is zero for zero total wealth. `no_gold` counts empty wallets now. `poor_7d` counts balances below one base meal price at seven consecutive daily closes, a proxy for sustained inability to pay.
- **Daily durations.** Five-minute samples at interval start cover the preceding day. Hunger reports total critical person-seconds and the worst individual daily total. Legacy post demand counts each group's `minActive` all day, including vacancies without living staff. Coverage requires scheduled work at its waypoint, capped by demand. [Duty trials](#duty-demand-and-relief-2930) add attendance within authored hours. Districts use the first post. Population and grouped flows count people with needs. Treasury is global. `outside_treasury_delta` tracks other NPCs' cumulative contribution. Short episodes may be missed.
- **Relief and basic needs.** In the social preset, `social.off_duty_state` provides a free routine for time off. Removing the key restores the original post routine. Guard entries and work schedules longer than twelve hours use duty groups. A lone worker gets a real break, leaving a vacancy. The journal and the teacher use the effective schedule. Anchor adherence measures time on that schedule, so it cannot establish that every authored post stays staffed.
- **Choosing activities.** The teacher keeps options for distinct urgent needs, forecasts the next shift and can use outdoor rest, prayer, a packed meal or subsistence foraging. Gathering food takes time, pays no wages and adds no stock. Outdoor food access is an approximation for this preset. Sparse settlements allow visits up to the configured chat range when nobody is within the normal walking budget. Joining requires arrival before the conversation ends. Both speakers' talk scales affect duration.
- **Report limits.** Journal v8 records allowed social action classes in `decision_requested.c` (bits 1–20), anchor state (29) and mask presence (30). The report checks action classes, not individual targets. For v7 it counts unverified choices separately. The seven-day needs, routine and personality thresholds remain experimental for the social teacher.
- **Modules.** [`common/society/`](../Jivat/common/society/README.md) —  `society-core` library without engine inclusions: `society.h` (interface and rules) `world.cpp` (download and setup file, schedule tape, `stateEndAt`, `startStateAt`), `sim.cpp` (queue rules, needs, Dijkstra, route points), `decide.cpp` (menu, masks, classes, teacher, random politics), `social.h`/`social.cpp` (S6-a social core), `core.h` (shared insides), `journal.*` (magazine v2–v8, marks). Setting files — [`data/society/config.json`](../data/society/config.json) and [`data/society/social_config.json`](../data/society/social_config.json). Utility - `game/societyday.cpp`, verification - `tests/society_core_contract.cpp` and `tests/society_social_contract.cpp`, engine reconciliation - [`scripts/society_parity.py`](../scripts/society_parity.py), needs map - [`scripts/society_needs_report.py`](../scripts/society_needs_report.py), report of the day — [`scripts/society_day_report.py`](../scripts/society_day_report.py).
- **How to run.** `gothic-society-day --world <выгрузка> --out <папка> [--days N] [--seed S] [--config data/society/config.json] [--policy routine|teacher|random]` writes `society-day.journal` and `society-marks.csv` ([format](#journal-and-notes-v3)) and prints every day.  `--config` needs them, `teacher` or `random` solutions. Report of the day: `python3 scripts/society_day_report.py --world <выгрузка> --config data/society/config.json --tool <gothic-society-day> --out <папка> [--check]`. Need map `python3 scripts/society_needs_report.py --world <выгрузка> --config data/society/config.json --tool <gothic-society-day> --out <папка>` loses the day and 7 day-to-day `needs.md` and `needs.json`.  `python3 scripts/society_parity.py --world <выгрузка> --core <папка ядра: отметки и журнал> --engine <папка npc-day-parity> --out report.md --json report.json [--check]` – on the run without `--config`: v3 magazine with the needs of reconciliation does not read. The standard day is on NAS: `/mnt/shared/gothic-ai/headless-bench/runs/day-headless-full`.
- **Verification** — `gothic-society-core-contract` (`EXCLUDE_FROM_ALL`). First, he checks the rules on his four NPC world: a hole in his schedule, a midnight record, his speed, monster schedules, sleep. Then it gets an upload through `gothic-body-runner --society-export` on the game data and compares the downloaded numbers with those printed by the runner. Then loses a day and checks all 370 people at each mark:
  - 325 a person with a routine in the recording on the tape `Npc::currentRoutine` and in the recording state given by the rule of the end, or in her dream;
  - each of them is on the way, at a point, at a 5 m from it or at a place where the recording is `null`;
  - 45 A man without a routine on his `start_waypoint` in his `start_aistate`.

  The contract also checks the repetition and the snapshot of bytes into bytes, measures the speed and loses the utility 7 of the day. He checks the decision places on his world from 11 NPC: the user's place of routine (bed and free point) is closed, the released opens or goes to the waiter, the chosen occupation is inferior to him on the way and on the spot holders within capacity, closed seats do not hide the far permitted, the allowed places of the view in the menu - four, the limit of the path - for the whole way the (remainder of the transition and the)path after it, the anchor lesson "ends above low". On their worlds – repeating the decision with masks (anchor, fast) and going back in the teacher’s window. Solutions on game data: the policy of "always routine" gives a run without decisions on the events of each NPC and on the marks; with a teacher, undeciding NPC (protected, erratic monsters) live a day without decisions event-to-event; repeat and photo with the teacher match bytes in bytes; the choice outside the mask throws up an error before the package is applied; the day with the teacher is less than 0,5 s; 7 day-time `--policy teacher`.

  The contract checks the need.
  - Rules - on the same small world with its own setting without noise. Checked the decrease in the nature and weight of the guild, the filling only standing, sleep only in reality. Seven intersections stand at pre-known moments ±1 s Empty Needs Gives the Same Journal. Noise is kept at ±15% and depends on grain. Four bad settings are deflected with cause.
  - On the game data, a regular file, where only `needs` is empty, gives a log and marks without the need for bytes in bytes. Every state that people make is in the file table.
  - With needs, a journal without `need_threshold` and the marks without need columns coincide with a run without need.
  - All people's levels are recalculated by their magazine events. Each threshold crossing is the first second when the segment leaves the zone. None of them are missed either by the event or by the mark. The levels of marks coincide with the counting of up to four characters and lie in 0.1.
  - Repeat, snapshot and 7 of the day utility - and with needs.

  On Mac: `~/.codex/checks/gothic/mac-contract.sh . gothic-society-core-contract`.
- **Speed** (Mac M1 Pro under load, one stream: day)of the whole world - 1,6–3,0 ms with empty cache of tracks and 0,7–0,9 ms with heated, 11 320 events, 13–17 million events per second. The purpose of the 0,1 document c is executed in 50 times; contract falls above 1 s. With needs - 8,8 ms with empty cache and 2,2 ms with heated (median 20 days), 14 816 events, of which 3496 `need_threshold`; on decision numbers C3 — 2,5 and 1,6 ms 14 718 events, of which 3398 `need_threshold`. Contract falls above 0,5 s: This is the purpose of the document for a day with needs and teacher. With a teacher - 45–222 ms in contract (with empty and heated cache, on quiet and busy Mac), 80–114 ms per day utility; 31–40 thousands of events and about 3400–3700 decisions per day ([report](../reports/society/2026-11-05-teacher-day/README.md)), `random` — 134–193 ms. Numbers - laden runs Mac.
- **Limitations.** Number of needs and solutions - draft brief with edits of the presenter ([need](../reports/society/2026-11-05-needs-under-routine/README.md#decisions-on-draft-numbers), [decision](../reports/society/2026-11-05-teacher-day/README.md#corrections-to-the-figures-first-run)). Maximum hours in the "critical" and anchor share for a week thresholds are not kept: posts are not released, there are not enough free beds, 44 has less 2 free hours ([report](../reports/society/2026-11-05-teacher-day/README.md)). 49 the needs of 37 people are not in the business - there is nothing to satisfy in an hour of travel (faith 14 peasants, leisure and faith of magicians Water, the work of bandits and other); these are content gaps, the report lists them. There are no conversations, tasks and accounting for money and supplies on the menu. Teacher counts `exp` from `libm`: the journal is repeated on one machine. The question is open to the user: whether to keep guards on duty without sleep and food. No safety and no fishing. Orcs are people without needs. The plot with the hero kernel does not see: Leicester in the engine with 10:28 speaks to the hero (155 marks outside windows). Ship guards in the engine on decks often don't get to the point in a 10-minute recording. The delay in the end of the state is one for all; in the engine it depends on the condition: 42 from bed, 701 from after fencing. Free point or mobsi the nucleus only holds the order: it itself NPC it is on the recording point, and in the engine, in 3 from her 89,6% markings 8 m - 99,5%. The teacher considers the schedule in the window one record, the one that is in force: changing the record inside the window and the way to its new point he does not see.

The entrance of the core and what the test bench relies on:
-  `society-world` v3: `gothic-body-runner --world NEWWORLD.ZEN --society-export <путь>` writes points and edges of the track network, free points, all mobsi with owners, rooms of points and objects and their owners  1053 NPC with the keys of the log of the day, the daily routine 0, 08:00, `start_aistate`, its walking speed and monster hours. Verification — `gothic-society-export-contract`; [format](#format-v3);
- **Possession in NEWWORLD:** 296 room names, including 78 with -NPC owner or guild; the purpose of `GIL_PUBLIC` is not considered to be the owner of the. Contract prints 13 matching room names to instances NPC;  283 names NPC not found, ambiguous comparisons - 0, unresolved guilds — 0. Of the 170 beds (`BEDHIGH` in this world), the owner has a 79 - across the room, the mobsi themselves have no bed owners. Of 107 people with `ZS_GOTOBED`/`ZS_SLEEP`, 54 sleep points lie in their own or guild room; the contract counts each person once. The saved check of both native contracts and selected Python tests was held with the help of the `exit 0`;
-  [`data/society/protected.json`](../data/society/protected.json): 57 NPC,  44 with `plot`, 14 with `post`, one with both. List updates [`scripts/society_protected.py`](../scripts/society_protected.py) by story graph and rules `StoryGuard`; no dynamic conductors or companions; the kernel reads the file through the `decisions` settings section: in Khorinis of 57 records there is 21 NPC, 20 of them people;
- home engine day: routines `TA_*` state `ZS_*` all 1053 NPC world, near 370 amongst them ([`world-streaming.md`](world-streaming.md));
-  `npc-day-parity` Day Stand: Worldwide Day for 18,1 min  dev-ubuntu and 25,9 mins on Ryzen, log every 5 game minutes ([measurement](../reports/compute/2026-11-02-headless-bench/README.md));
- world unloading `SCENARIO=places`: 370 people with routines ([`day_people.json`](../evals/npc-decisions/day_people.json)), 384 places and 5213 points ([`places.json`](../server/src/gothic_ai/gamedata/places.json));
- small networks in the engine via [`SmallNet`](../Jivat/common/nets/smallnet.h) and learning on Ryzen via `gq`, like P30 and navigation.


### Synthetic worlds

[The generator](../scripts/society_worldgen.py) builds asset-free v3 inputs from the [social config](../data/society/social_config.json). See [paired replay, switches and checks](#paired-village-protocol-2773).

Without `--pair`, choose `--preset village|port|fortress|monastery|border|region|scarcity` for 30, 120, 96, 48, 24, 1,024 or 30 residents respectively. The files are then directly under `--out`. Street geometry, housing, field slots and occupations are numerical inputs. The monastery also has public shrines. The scarcity case has one gathering site with one portion per year, no initial food and no fields.

- Vary `--population` (1–10,000, region at least 1,000), `--producers`, `--merchants`, `--guards`, `--fields`, `--beds`, `--spacing-cm`, `--food`, `--gold` and `--traits mixed|uniform`. Population scales preset role and field counts down to whole numbers unless overridden. `--shift-hours` requests a minimum dividing 24. The core lengthens shifts for groups without enough relief. Three guards requesting six hours can work eight hours each. A lone guard leaves vacancies.
- `--pair` matches two groups of 30. [Village profiles](society-village.md) include cooking and personal production. See [counter shifts](society-village.md#evening-municipal-counter-3130) for `--counter` and `--access`.
- For #2649 or #2650, `--shocks events.json` (e.g. `[{"day":7,"kind":"crop_loss","fraction":0.5}]`) writes only the plan to `shocks.json`. It does not apply shocks.
- [Contract and report tests](map/tests.md) check inventory equality before the first action, graph connectivity, access to targets and byte-identical paired inputs with and without a shock plan. Connected roads do not guarantee that a remote destination fits the teacher's travel budget.

## What the test bench should be able to do

1. **Speed.** A day of the world on one core is a fraction of a second, that is, thousands of times faster than a screenless engine. Then the role model is assembled in minutes, and 10⁸ decision-making RL they're on the net, not the world.
2. **Loyalty is where it is tested.** Without a model, only by schedule, the test bench repeats the engine’s native day: the same occupation and the same place at the same 5-minute marks.
3. **One code of rules.** Decision menu, masks, edit check and observation encoder written once. They're being assembled by both the test bench and the engine. Discrepancies "learned on one, works another" does not happen on the construction.
4. **Repeatability.** Grain and inputs give the same day before the beat. The condition can be removed and returned.
5. **The magazine is a trajectory.** Any run is restored from the event log. The magazine also serves as a training set, a report for fences and a repeat script in the clip engine.
6. **Data, not code.** List of needs, types of items, ads and rights are in the settings file. User-specific solutions change the file, not the kernel.

## What's not in the test bench

Physics, animation, rays of perception, speech and combat. Moving - time of travel on the graph of points. Fighting and long-range skirmishes, if necessary, is the outcome according to the formula [long-range](../reports/Дальний%20бой%20NPC.md). The hero in the test environment is not the body, but the source of external events: gave the task, stole, fed. Conversations are also external events: in the test environment, their edits come from scripts and recordings, not from live ones LLM.

## Design

- ** `society-core` Core on C++20 as the Entire Engine,** without dependency on the engine, except `SmallNet`. Place - `Jivat/common/society/`, next to `common/nets/`. Folder rule: don't include anything from the engine. So the engine will later assemble the same core, and the test bench will assemble it separately.
- **The world of events, not tics.** Time jumps to the next event in line: the end of the lesson, coming to a point, the boundary of the schedule, crossing the threshold of need. Need changes linearly on the segment, so the moment of crossing the threshold is considered in advance, and there are no tics at all. The price of a day is proportional to the number of events, not the number of tics.
- **Column data.**  NPC is arrayed in fields (needs, occupation, place) rather than objects. Capacity fixed when loading the world, no pointers inside the state. So the picture is a copy of the memory block, and each world has its own random number generator. This is how the fastest environments work: Ocean in PufferLib is a simple C structure without memory allocation. The C++ reference variant in Madrona works on this layout overtaking conventional code in 23–320 times ([note](../research_notes/Быстрый%20стенд%20для%20обучения%20поведения/fast_training_simulators.md)).
- **Tie-up for Python** (`society-sim/`, nanobind). Workflows are driving independent worlds. One packet step collects the solutions of all worlds, and the network counts the entire package.
- **The encoder is only on C++.**  Python has no signs of its own code.  KataGo does this: only C++ counts traits, and the Python code is not used in training. This is the 32 Google "rule: Share the learning and work code.".
- **GPU and we don't take JAX .** The world is branched, on the graph and according to events, with a variable number of decisive. JAX requires static forms and counts both branches of each condition. Even GPU engine Madrona outperforms good C++ on CPU by only 5–33 times, and then on simple logic.
- **The teacher-utility inside the core.** It's also a policy with the same input and output as the network.
- **Network** learns in PyTorch on Ryzen, the engine is considered to be `SmallNet`. The scale file is its `.socnet` format modeled on `.bodynet`: a header line with the version of features and the order of actions, then tensors.

## State

### A world that doesn’t change in the run

It is given by unloading from the engine (1 interface below).

| What | Fields | Where in the engine |
|---|---|---|
| Points and ribs | id, name, position, place (`places.json`), neighbors, length of rib | `WayMatrix` |
| Time to go | minutes of walking between significant points: schedule, objects, places | graphing |
| Smart subjects | id, view (bed, shop, table, fire, shrine, anvil, boiler, fishing place, latrine ...), point, capacity, owner (NPC, guild, general), hours of operation, state `ZS_*` for execution in the engine | free-floor `FP_*`, mobsi (`Interactive::schemeName`, `ownerName`, `ownerGuild`) |
| Types of objects | type → announcement: what needs and how much per minute quenches, duration, price, who is allowed | setup file, not upload |
| Chests | id, owner, period | `NpcChests`, `Interactive` |
| People | id copy, name, guild, card (6 scale 1–5), schedule (`TA_*`: beginning, end, `ZS_*`, dot), story defense, your bed, workplace | `Npc::routines`, `characters.json`, list `StoryGuard` |

### NPC: change

| Field | Type | That it changes | Master | Version |
|---|---|---|---|---|
| Place | the point, or "in the way": from where, where, when it comes | "go" action, coming | nucleus | v1 |
| Class | type, object, beginning, end, source (order, need, task, external) | decision, end of class, interruption | nucleus | v1 |
| Needs | each level 0.1 momentarily t₀ and speed | time-decrease; class changes speed; the "Feed" Edit – Only Through Action | nucleus | v1 |
| Characteristics | 6 card scale + personal noise, speed and weight multipliers | never changes in the run | file | v1 |
| Wallet and supplies | gold, food, tools (rod) | buying, gift, spending, stealing (only by the logic of crime) | nucleus | v1 simplified |
| Things | id, the owner, the owner, who is lying, whether the plot is | transfer, find, steal | nucleus | v2 |
| Challenges |  id task list where NPC performer | issuance, acceptance, transfer, end | nucleus | v2 |
| Links | rare I "→ He"table: 0.1 familiarity, −1.1 location, 0.1 trust, debt | rules of events: said, helped, offended, stole, gave | nucleus | v2 |
| Beliefs | point: about whom or what, what, source, force, expiration date | I saw it, I said I took it out | nucleus | v3 |
| Flags | sleeping, anchor recording, plot protected, in conversation, dead | events | nucleus | v1 |
| Armour | what item is occupied and how long | "go-to subject-matter" | nucleus | v1 |
| Hidden state of the network | GRU-128 | stepping-stone | network environment, not world | v1 |

 v1 needs seven: food, sleep, toilet, communication, business, faith, leisure (2026-11-05 user decision, draft report accepted). Security not taken: no threats at the test bench. Fishing as a way of leisure was also not taken: there are no places for it and animations. Composition and numbers - in [setup](#8-setting-file).

### Objects, Tasks, Things: What Changes

- **Smart subject:** who uses it now, queue of reservation, owner (transfer,)stock food (in the tavern — v2).
- **Task:** `{id, вид, кто дал, для кого, кто исполняет, цель (предмет, вещь, NPC, место), срок, награда, статус, источник, родитель}`. Status: Open, Accepted, Executed, Made, Failed, Transferred, Revoked. Source: script, LLM, NPC, code. Parent – if the task is passed on. So the chain of "hero → Diego → Leicester" is visible in its entirety.
- **Thing:** owner and holder separately. The stolen item changes the holder, but not the owner.

## Events are the only way to change the state

Every change is an event in the journal. The core does not change the field bypassing the event.

| Event | Data |
|---|---|
| `routine_entry` | NPC, schedule recording, anchor or free |
| `decision_requested` | NPC, reasons (end of class, threshold of need, limit of recording, external, simple) |
| `action_chosen` | NPC, who chose the option (routine, teacher, network, external) |
| `action_failed` | NPC, option, reason (busy, closed, no right, no thing) |
| `travel_started`, `arrived` | NPC, where, where, where, time |
| `activity_started`, `activity_finished`, `activity_interrupted` | NPC, type, object, duration, cause |
| `need_threshold` | NPC, need, threshold (low, critical) |
| `met` | two-point |
| `talked` | two, subject (v1 - without content) |
| `item_transferred` | the thing, from whom, to whom, (the reason gift, sale, theft, task) |
| `task_created`, `task_accepted`, `task_transferred`, `task_done`, `task_failed` | field-work |
| `relation_changed` | who, to whom, field, was, became, event-cause |
| `patch_applied`, `patch_rejected` | external correction and reason for refusal |

The run is uniquely set by the world upload, the setup file, the kernel version, grain, external edits and policy choices. From this magazine repeats bit-to-bit.

## Solution: When, what and what

**When.** Only at the decision points: the lesson is over, the need has crossed the threshold, free schedule recording has begun, an external event has come, NPC is idle longer than the limit.  NPC days are of the order of 15–50 decisions.

**What: The menu builds code.** Up to K = 32 solutions:
- `routine` — do what the routine dictates; there is always a choice, it is a default choice;
- `use(предмет)` — items within the travel time, with the right of access (its own, guilds, general, for a fee), by hours and capacity;
- `talk(NPC)` — familiarity;
- `task(задача)` — take it, keep it, drop it, pass it on (v2);
- `wait(минуты)`.

**Masks** close the inadmissible before the network, not after:
-  NPC story, guard on duty, guide - only `routine` (list `StoryGuard`);
- anchor recording (work, fasting, sleep) is interrupted only by critical need;
- others – without right or fee closed;
- theft is not on the menu: the logic of crime solves it, the need can only lift its weight in those who are already allowed to steal.

**What.** Option number. Duration is taken from the announcement of the type of object, if necessary - a basket of duration with the second head.

### Solutions: as done in C3

Code - [`common/society/decide.cpp`](../Jivat/common/society/decide.cpp), numbers - section `decisions` [setup](#8-setting-file).

**Who decides.** People decide (`person`) with routines. Don't decide:
- protected `protected.json`;
-  `no_needs_guilds` guild (orcs): they have no needs at all - neither levels nor `need_threshold`, in `-` marks, in reports they are (not the decision of the host);
- the guard is still in force, the state of `post_states` (`ZS_STAND_GUARDING`, `ZS_GUARD_*`) and is off `posts_release_for_needs`. If the fast begins during the chosen class, the lesson is terminated.

`posts_release_for_needs` — user decision not yet made; silence--as in the original.

**Needs in action.** When loading, the kernel for each person with needs checks each need: is there a way to satisfy it within the `travel_limit_min` of its course from any point of the routine without a routine - from (the point of view of the kernel `start_waypoint`). Method - the state of the routine itself (or its "in bed"), or the place of the species that is open to it: the owner, guild, `guilds` of the type. Capacity not taken into account. The need for a way is not in the case: its decrease 0, the level of 1, at `-`, it is not included in the fences. The kernel assembles a list of "nothing to satisfy" with the nearest way beyond the limit and its journey time (`World::unmet`, utility writes `society-needs-unmet.csv`). It's content gaps, not a weakening of the threshold. The need for zero-decrease (the faith of the bandits) in the case and does not fall into the list.

**When.** Decision is requested in six cases:
- free recording begins and at (the start, if the recording is free);
- need falls to "low" or "critical" in a free recording or in a chosen occupation;
- need drops to "critical" anchor recording (or anchor recording begins at critical need);
- class-chosen is over;
- preemptive: the need for free recording will reach "critical" during the next series of anchor recordings. Forecast - decrease in the state of free recording before the beginning of the series, further as each record. Checked for each new segment of needs, once in a series; the decision in the free record already sees the forecast, and the second time about the same series is not asked;
- repeat: through `recheck_min` (60 min) after the last decision there is a need for "low" or "critical" that is not filled by what NPC does - the state of routine or chosen occupation (at "bed" - and the sleep into which it passes). The masks are the same: in anchor recording - only a critical need, the guard on duty - never. While NPC has a need for "low" or "critical", the test is carried out every `recheck_min` and without a decision (it was closed by a mask, the request postponed the lesson); every decision starts over. This is a case of "NPC idle beyond the limit" of the general section. Without it, the routine taken on one critical need kept the other in "critical" to the threshold of the third: `VLK_458_RUPERT#0` in the hole routine makes `ZS_PEE` until tomorrow, the toilet is full in minutes, and the case remained critical 6,9 h. The term is equal to the teacher’s window: the past decision is assessed on this window, after it it says nothing.

Anchor or free - by writing in force and column `kind` of the state table. One second solutions are assembled into a single packet, line by line on NPC in order NPC. The line, where only the order is allowed, the kernel decides itself (`action_chosen` with the `Chooser::Routine`). Until the chosen class has passed `min_dwell_min` (and while NPC is going to it), requests accumulate and come at the end of this period. A NPC at the beginning of a free recording waits for the decision of the same second before it begins its state and path. The choice of routine therefore gives exactly a day without decisions.

**Menus**, no more `menu` = 32 variants:
-  0 — `routine`: the state of the record and its point;
- beyond the place of the types of objects within `travel_limit_min` of the whole path: the one who goes first reaches, so the limit includes the remainder of the passing transition and the path from the point where he goes; standing is the way from the point where it stands:
  - mobsi at its network point and free points of view; one free point can be a place of several kinds ( `FP_CAMPFIRE` – sit and eat);
  - `at: outdoors` — street points of the network (`room: null`): toilet and sleep on the ground for guilds from the `guilds`;
  - `at: own_rooms` — any point of the room owned by NPC or his guild: eat at home, in the barracks, in the monastery;
  - `at: places` —  `places.json` places from the list of species: eat in Cardiff Tavern, near Market Square, Coragona, Orlan. The tavern is open to all.

  Species with `at` have only the nearest allowed place on the menu;
- order: first the nearest permitted one of each species, which satisfies the need in the "low", "critical" or forecast, then the nearest allowed other species, the rest allowed and closed; first-time. Each type is no more than four permitted and two closed. Closed do not spend the seats allowed: otherwise four neighbors, strangers or occupied beds hid the free long distance.  32 types and 31 menu seats: without this order, the far bed gave way to the near chair.

The path counts the limited Dijkstra from the network point. Point cache (`Nearby`) - a pure function of the world, not included in the picture.

**Masks.** Option closed if:
- the place is foreign – the owner of mobsi, otherwise the room (unloading v3); his own, his guild and his common open;
- guilds are not allowed (`guilds` type);
- full seat: holders - users of the schedule (below) and selected classes with reservation — ≥ `capacity`. The place, chosen or routine, NPC does not take its place;
- path with the remainder of the transition longer `travel_limit_min`;
- the record is anchored, and the option does not satisfy any critical need.

`act` checks each choice by line mask, the selection outside the mask is `std::logic_error`, and the packet is not applied. If the previous line of the same package is in place, it is written `action_failed` (`Taken`). The chosen class then continues, otherwise NPC is asked again at the same second.

**Places of order** (`routinePlace`  `decide.cpp`, only in the case of decisions). The schedule takes up places just like the chosen classes:
- release causes suitable queues of place and view; the first to be tested is NPC with a smaller source index. The selected holders are also indexed by location. After loading, the indexes are restored to the state, without re-issuing armor;
- **who:** any NPC in routine, and nondeciding too (protected, orc, guard) that stands at the point of its record (within `NearPointCm` or where it stands when recording with `null`) and makes the state of the object or what it goes "into bed". On the way and while waiting for a decision at the beginning of the recording of the place, he does not hold;
- **place:** the nearest point with free capacity (`World::spots`, built when loading) mobsi of this network point (`objects[].waypoint`) and free view points in `FreePointCm` = 8 m from it. This is the rule of the engine: the free-point state is the nearest free-point state in 8 m (`World::findFreePoint`, `WayMatrix::distanceThreshold`). In Khorinis 689, people make mobsi records, while 676 has mobsi at the record point.  352 records make a view state of a free point. None of them is on the freest point, 287 has such a point in 8 m (263 has the closest one tied to the same point in the network). Views with `at` (street, rooms, places) routine does not keep;
- **events:** `place_held` and `place_released` (view, dot, dot, mobsi). The place holds up while NPC makes a species state there; leaves with a transition, chosen occupation or change of state;
- **yield:** if all the seats are occupied, the chosen occupation at the nearest full place where it is, is inferior to the user who came the schedule. Prior to arrival – `action_failed` (`Evicted`), in place — `activity_finished` (`Evicted`).  NPC is asked again in the same second. If all the holders are users of the schedule, the new one is waiting: the capacity is not exceeded, and the first place released by another user of the schedule he takes immediately, before any decision.

**Teacher** (`teacher`, `teacherScores`). Evaluation of the variant - how much drive D = (Σ wᵢ·|1 − hᵢ|ⁿ)^(1/m) (n = 4, m = 2, 1 weight) at the end of the window is lower than the same window. The option outside the window is a path (only decreasing), occupation (filling its state minus decreasing), then the schedule is the same as the `routine` option itself: the path from place to point of order (only decreasing), then its state; if the way back is longer than the rest of the window, the rest is the way. The schedule is his way, then his state at the point in ("bed is already" a dream); score — 0. The way back (`Option::back`) menu takes from the `Nearby` list the ordering point - the same limited Dijkstra as the menu and masks, once per point, the network is symmetrical. Its reach is the path limit or the teacher's window, which is longer, so the place off the list is further than the rest of any window (`FarBack`). Without going back, the rest of the window was a routine where NPC stands: `BAU_912_PEPE#0` ’s 40 had a mine from the toilet point next to give him "eats according to routine" in place, and he remained hungry for the rest of the week. The window is `horizon_min`, but not shorter than the path and hour of class: food in 55 minutes of the journey with a 60 window of mines would not give anything. The length of the class itself does not give advantages: the comparison with the schedule goes in the same window.  `travel_cost_per_min` is subtracted from the estimate per minute of travel. Started – the chosen occupation or routine, if there is no class, — `inertia`. The need for free writing, critical in the forecast (above), is considered adjusted for the forecast - the level below the current one by as much as it will fall by the end of the anchor series. So what satisfies her now is worth as much as it saves her later. Choice softmax with `temperature` among `top` = 3 best allowed on the generator of the world, with 0 - the best. `randomPolicy` matchingly.

**Enforcement.**
- Selecting a seat booking him. NPC it starts out as a species and goes to the place; come first.
- On-site classes last until the assignment (1) of all the needs that fills, but not less than `min_dwell_min` and not more than `minutes` type. In anchor recording, until each of them, which was "low" or "critical", rises above "low": interrupting the anchor only takes the need out of the danger zone. This end is written as the cause of `AboveLow` ("higher low"), not as the cause of the end `Setpoint`.
- The end is `activity_finished` and the solution again. cliff - `activity_finished` (`Switched`, `Anchor`, `Evicted`), before arrival — `action_failed` (`Interrupted`, `Evicted`).
- Return to routine – his condition with the cause of 4 and the path to its point.
- Announcement of the view should coincide with the filling of its state: the kernel fills the state, there are no false ads, the discrepancy is a download error.

## Observation: one encoder for the test bench and engine

The layout is fixed and written in the `.socnet` header with feature names and version.

- **My own** (about 40 numbers:)the levels of needs and their speed, nature, time of day (sinus and cosine,)type of current occupation and how much has passed a record of the schedule (anchor or free) and how much it has left, the type of place, wallet and supplies, the number of tasks and the nearest term.
- **Options** (K × about 30): view, minutes of the way, announcement according to needs, free seats, right of (access own, guilds, general, paid,)price, how much work is left, how many people and acquaintances there are. For `talk`, the connection to this NPC.  `task`: Term, reward, connection to the person who gave.
- **Mask** variant.
- **Essences** (v3): beliefs and people around tokens with source, age and strength.

The coder lives in the core on C++. Python receives only ready-made arrays. Ready grade teacher in signs do not put, otherwise the network will learn to copy one number.

## Award for RL (later)

The drop in the Keramati–Gutkin drive between solutions. Less for changing classes before the minimum time. Plus for the task done. Actions outside the mask are impossible, they have nothing to punish. Against hacking: the reward is paid by the completed lesson, not the choice, and the distance (KL) to the teacher is kept. More information on the "Training" section in [report](../reports/Модель%20поведения%20для%20симуляции%20общества.md).

## Interfaces

### 1. Unloading the world from the engine

Screenless runner mode writes `society-world` v3: points and edges, mobsi with owners and the nearest point, rooms and their owners, NPC with routines. In the title - format version, world, hash of game data. The core calculates the path time by ribs and speed; cards and `places.json` mixes the assembly of the world test bench. The defense is kept separately in `data/society/protected.json`. Checking the unloading checks people, schedule records and points with `day_people.json` and `places.json`.

#### Format v2

Made in S1: dots, ribs mobsi and NPC routinely (v1). Bridging C2 added v2 each NPC `start_aistate`The speed of the walk and the clock of the monsters (`mm_schedule`): without them, the kernel does not repeat the day of the engine. There is no time of the path between significant points, cards and plot protection in the file: the test bench counts the path time by the edges and speed NPC, the rest is mixed by the assembly of the world of the test bench. The core reads v1, v2 and v3;  v1 NPC without a routine are without a state, and the speed of all — `movement.walk_cm_per_s`.

#### Format v3

To the fields v2 added `waypoints[].room`, `objects[].room` and `rooms[]`.  v1/v2 ’s core leaves rooms empty. Rules of routine, journal and kernel marks do not depend on the rooms.

**Running.** A new game in the world, immediately after the start scripts (0, 08:00), without a single step of the world:

```sh
gothic-body-runner -g "$GOTHIC_DIR" --world NEWWORLD.ZEN --society-export /abs/out/society-world.json
```

Runner writes a file, prints a `society export:` string with numbers and time to the log, and comes out with the code 0. The base is selected as a game (`JIVAT_BASE_FINGERPRINT` and others). Code — [`game/societyexport.cpp`](../Jivat/game/societyexport.cpp). Verification is the goal `gothic-society-export-contract` (`EXCLUDE_FROM_ALL`). It runs the runner twice on the game data (`GOTHIC_DIR`) and compares the file, as described below "in Check". On Ryzen: `~/.codex/checks/gothic/engine-targets.sh . gothic-society-export-contract`.

**File.** JSON in UTF-8, without compression. Each entry of the lists is on its own line, the order is on the id. Two unloadings of the same world by the same assembly coincide with bytes in bytes. All fields are mandatory. Positions - centimeters of the engine `[x, y, z]`, axis y - up, accuracy 0,1 cm. Time of day - minutes from midnight.

| Field | What | Where in the engine |
|---|---|---|
| `format`, `version` | `"society-world"`, `3` | — |
| `world` | `NEWWORLD.ZEN` | `World::name` |
| `data_fingerprint` | the baseprint of the game, 64 hex: the one on which the engine selects it | `Resources::selectedBaseFingerprint` |
| `engine_commit` | git sha source-assembly `unknown` copyless `.git` (sorry Ryzen via `engine-targets.sh`) | `cmake/EngineCommit.cmake`, updated at each runner assembly |
| `start` | `{"day": 0, "minute": 480}` — play-time | `World::time` |
| `clock.game_seconds_per_real_second` | 14.5: so many game seconds pass in a second of ticking the world | `GameSession::clockRate` (`multTime/divTime`) |
| `movement.walk_cm_per_s`, `run_cm_per_s` | the speed at which Simplified leads NPC over `WayPath` is cm per second of the world tick (not gameplay). It's the median of people on the start; scatter `source` | `Npc::simplifiedMoveSpeed(WalkBit)`: horizontal shift of the root of the walking or running cycle (`AnimationSolver::Move`, without weapons, with overlays NPC) for its duration multiplied by the rate of posture playback |
| `movement.source` | where are the numbers taken, how many people, min-max | — |
| `waypoints[]` | `id`, `name`, `pos`, `freepoint`, `near_waypoint`. First the points of the network of tracks in order ZEN, then the free points (`FP_*`). The free point `near_waypoint` — id of the nearest point of the network, at the point of the network — `null`. There are no starting points (`START_*`) like in the `waypoints` bridge debugging | `World::forEachWayPoint`; nearest — `World::findWayPoint(pos)` |
| `waypoints[].room`, `objects[].room` (v3) | room name in the position of a point or object, `null` outside the room; it is the object's own position, not its closest point | earth beam from `pos + [0,50,0]` to 500 cm, as in `HeroDeed::snapshot`: room material `S:…`/`P:…`, otherwise `World::roomAt(pos)` |
| `rooms[]` (v3) | various non-empty names from `room`, sorted by `name`: `{name, owner_npc, owner_guild}`. `owner_npc` — full copy of NPC or `null`; `owner_guild` —  id of the explicitly designated room guild or `null` (not private host guild) | the longest name of the owner after `:`;  `C_NPC` by handle, short name through single instance; the name of the guild via the constant `GIL_*`, otherwise `World::guildOfRoom` |
| `edges[]` | `[a, b, length_cm]` both ways; pair-up ZEN - once. The length is the whole, as it is summed up by the search for the path: the direct distance between the two `pos` in 3D. Simplified leads NPC to `groundPos` and measures the path horizontally, so on steep edges the move is slightly shorter | `WayPoint::connections` (`WayPoint::connect`) |
| `objects[]` | everything mobsi (`Interactive`): `id`, `vob` (name in ZEN), `scheme` (`BENCH`, `BEDHIGH`, `CHESTBIG`…; signs, tombstones and tablets with a static `NW_*` mix, the engine gives a `NW`), `focus`, `pos`, `waypoint` (the closest point of the network) `owner_npc` and `owner_guild` (as in ZEN, capital, or `null`; in Khorinis, the owner has 9 chests, the owners of the rooms the engine takes from portals, not from mobsi), `container` (trench). Order - id vob in ZEN, then position | `Interactive::schemeName`, `ownerName`, `ownerGuildName`, `focusName`, `isContainer` |
| `npcs[]` | all NPC world at the start, along with the hero: `id` - the symbol of the instance, as in the `day_people.json`; `key` — key journal `npc-day-parity` (`SYMBOL#n`); `name`, `guild`, `person`, `start_waypoint`, `routine` | `World::npcById` |
| `npcs[].key` | monsters and several bandits have symbols repeated. The key distinguishes them in the same way as the magazine of the day: the number among the NPC of the same symbol by position at the start (x, z, y), then by place in the array of the world. The order of the recordings is the same | `NpcDayJournal::start` |
| `npcs[].person` | man as in `story_people` Bridge and `day_people.json`: Not a Hero, Alive, Not a Monster | `Npc::isPlayer`, `isDead`, `isMonster` |
| `npcs[].start_waypoint` | the point to which the order put NPC at boot: its point or the nearest free point, if it is occupied. Those who are not tied to the point by the engine have the nearest point of the network. In Khorinis there are four: a hero and three dead at the start of the stone guards (`STONEGUARDIAN_DEAD1..3`) | `Npc::currentWayPoint` after `resetPositionToTA` |
| `npcs[].routine[]` | order in force at the start, in order of the engine (at the beginning): `start`, `end`, `state` (`ZS_*`, the name of the symbol, as in the log of the day), `waypoint` (id of the point that the engine found, or `null`), `waypoint_name`. Change of rules by chapter does not include this | `Npc::forEachRoutine` (`RoutineInfo::waypoint`) |
| `npcs[].start_aistate` (v2) | the state that the engine runs without a routine: the name `ZS_*` or `null`. In Khorinis: 22 bandit `ZS_BANDIT`, 23 Orc and 678 Monsters `ZS_MM_ALLSCHEDULER`, 4 Golem `ZS_GOLEMDOWN`; `null` hero and all 325 NPC with routine | `zenkit::INpc::start_aistate`, `Npc::tickRoutine` |
| `npcs[].walk_cm_per_s` (v2) | own speed NPClike `movement.walk_cm_per_s` (that's his median); 0 walkless. People with 84,4–168,6 cm/s | `Npc::simplifiedMoveSpeed(WalkBit::WM_Walk)` |
| `npcs[].mm_schedule` (v2) |  `start_aistate` `ZS_MM_ALLSCHEDULER` only, otherwise `null`: six `[состояние, час начала, час конца]` windows in order of dispatcher checks — `ZS_MM_RTN_SLEEP`, `_REST`, `_ROAM`, `_EATGROUND`, `_WUSEL`, `_ORCSIT`. The clock - values aivar `AIV_MM_<…>START`/`END`, `-1` — `OnlyRoutine` (always). The controller takes the first window in which the time is `Wld_IsTime(start,0,end,0)` or `OnlyRoutine` | `zenkit::INpc::aivar`, indexes are script constants `AIV_MM_*` |

**Room owners.** Like in `resolveRoomOwner`First, the longest name after the `:`Then the suffixes are cut off by `_`. The pseudonyms `C_NPC` (`FELLAN`, `ANDRE`...) are given in the instance of `handle.symbol_index`. Short name without such symbol (`ZURIS`) – the part after the service `<префикс>_<число>_` in the name of the instance (`VLK_409_ZURIS`); it is only permitted by a single coincidence. Arbitrary endings of archetype names are not cut off: a room `BUG` do not become possession `GIANT_BUG` or `YGIANT_BUG`. No coincidences or a few of them — `owner_npc: null`; the contract prints the list and drops only when ambiguous. Each comparison is printed as `society room npc: <портал> -> <экземпляр>`.

Guild names in portals (`GIL_MIL` or `MIL`) are translated through integer constants `GIL_*` into numerical id, as `npcs[].guild`; `GIL_NONE`  `GIL_PUBLIC` gives `null`: Public access is not considered guild ownership.  `GIL_*` 's untranslatable name makes it to the list and leads to contract failure. If the guild name is not present, the numerical purpose of `World::guildOfRoom` is retained with the same exception for public rooms.  NPC 's personal possession doesn't open a room of his entire guild. `HeroDeed` unchanged.

**A point of no-time id.** `"waypoint": null` if the engine does not find the point, `Npc::addRoutine` searches for it through `World::findPoint(имя, false)`, that is, by its exact name, and receives it null. `waypoint_name` then it remains the original name from the script. The point that the engine found, but which is not among `waypoints` (start-up `START_*`), the unloading does not support and falls with an error. What the engine does with that record is it takes the core of the test environment to replicate its behavior:
- **Placement** when loading and jumping clocks ([`Npc::resetPositionToTA`](../Jivat/common/world/objects/npc_motion.cpp) → [`currentTaPoint` → `currentRoutine(true)`](../Jivat/common/world/objects/npc_routine.cpp)) skips records without a dot. NPC stands on the point of that record with the point that ended (last search counterclockwise).
- **State**  [`Npc::tickRoutine`](../Jivat/common/world/objects/npc_routine.cpp) takes `currentRoutine()` without filter at point. At the beginning of the recording, he runs it `ZS_*` via `startState(callback, wayPointName())`, and `self.wp` becomes the original name.
- **Place.** If the state calls `AI_GotoWP(self, self.wp)`, [`GameScript::ai_gotowp`](../Jivat/common/game/gamescript_externals.cpp) does not find a point through `World::findWayPoint(pos, имя)` or `findPoint(имя, false)` and does not move. NPC he is still in the state where the record left him.

In Khorinis, there is one such entry: Garwig Night (`NOV_608_GARWIG`), `23:00–08:00 ZS_GUARD_HAMMER NW_MONASTERY_SNACTUM_02` – `SANCTUM` typo in scripts. According to `npc-day-parity` (Ryzen, `day-headless-full`) 23:00 `ZS_GUARD_HAMMER` restarts and to 08:00 Garwig stands a meter from the day point `NW_MONASTERY_SANCTUM_02`.

**Xardas' exclusion.** The unloading standard is the fresh world of the engine, `day_people.json` is the secondary standard. Xardas starts with `Rtn_PreStart_100` and is on `NW_XARDAS_START` (`ZS_STAND_ARMSCROSSED`) all day, as well as being recorded in the magazine `npc-day-parity`. `day_people.json` it was taken after the first conversation. The exit from this conversation, `DIA_Xardas_FirstEXIT`, calls `Npc_ExchangeRoutine(self,"START")`, and Xardas goes to read to the counter `NW_XARDAS_TOWER_IN1_28` (`ZS_READ_BOOKSTAND`). The contract expects exactly that difference. If Xardas has a different schedule in unloading or the discrepancy disappears, the exception is outdated, and the contract falls.

**Verification** (`gothic-society-export-contract`):
- worldly 1053 NPC;
- people and their routines coincide with `day_people.json` entry-to-entry: name, guild, beginning, end, state, name of the point. Disparities are printed, the contract falls on them. One discrepancy is expected – Xardas, exactly as described above;
- starting-point — id. Each order point is id, or `null`, if no such name exists in the world. Name is there, but id is not - contract falls. Number and list of records with `null` printed;
- every NPC without a routine, except the hero, has a `start_aistate`; every person has their own walking speed; `mm_schedule` — exactly `ZS_MM_ALLSCHEDULER`, six windows in dispatch order;
- the names of the points are the same as `points`  `places.json`. Repetitive names are printed: `places.json` is a dictionary by name, so there is a repetition - one key, and in the unloading at each point its own id;
- ribs are symmetrical, lengths greater than zero. Number of network connectivity components and size of each;
- each object has a diagram and the nearest point of the network. Number of objects printed according to schemes and with the owner;
- the rooms of the points and objects are in `rooms[]`; the number of rooms and rooms with the owner, beds with the owner of the mobsi or room, people with a sleep point in their or guild room are printed. Each match of the owner is printed. Missing and ambiguous names are listed; failure is given by ambiguous NPC and untranslatable guild names;
- two unloads in a row match bytes in bytes. The time of each unloading is printed.

#### Protected NPC

[`data/society/protected.json`](../data/society/protected.json) — a separate static list for future C masks3: `[{"id": "<экземпляр NPC>", "reasons": ["plot", "post"]}]`. Records are sorted by `id`, reasons - without repetition in alphabetical order; the record has at least one reason.

[`scripts/society_protected.py`](../scripts/society_protected.py) builds and loads a story graph through server `storygraph.ensure` and `load`, then applies `StoryGuard.plot` and `StoryGuard.posts` to NPC nodes and instances from the graph's aliases. `plot` includes `PLOT_NPCS` story prefixes and characters changing chapters (`Rules`); `post` — the Guardians whose terms of dialogue are read `Npc_GetNearestWP(self)`. The conductor and companion states change during the game and are not included in the file. The kernel reads the file along the `decisions.protected` path settings: the protected do not solve, the records without NPC in this world are skipped (their number prints `gothic-society-day`).

Update on game data (required collected `Jivat/ai_bridge/storygraph/build/storygraph`): `python3 scripts/society_protected.py`; the other setup is given by the existing variable `GOTHIC_DIR`. Graph cached inside the ignored folder of the Converter Assembly.  `scripts/tests/test_society_protected.py` test always checks format and sorting, and if there is a game base and an available graph – the exact match of the file with the result of the script; without converter and suitable cache comparison is skipped.

### 2. Core on C++

Made in S2 ([`common/society/society.h`](../Jivat/common/society/society.h)):

```cpp
namespace Society {
using Time = int64_t;  // play-secrets from day to day 0, 00:00
Time     travelSeconds(int64_t lengthCm, double walkCmPerS, double gameSecondsPerRealSecond); // length/walk × hours
World    loadWorld(const std::filesystem::path& exportPath, const std::filesystem::path& configPath = {}); // upload v1, v2 or v3 and setup file; error: std::runtime_error with cause
Sim      makeSim(const World&, const SimConfig&);   // SimConfig: seed, decisions (decide); capacity NPC
void     reset(Sim&, uint64_t seed);                // to `start` discharge
size_t   advance(Sim&, DecisionBatch& out, Time horizon); // events to the horizon or to the first second with solutions: lines in the out
void     act(Sim&, std::span<const Choice>);        // line-by-line; masked — std::logic_error
void     teacherScores(const Sim&, const DecisionBatch&, std::span<float> scores); // teacher [n × K]
void     teacher(Sim&, const DecisionBatch&, std::vector<Choice>&);      // softmax among the best on the generator world
void     randomPolicy(Sim&, const DecisionBatch&, std::vector<Choice>&); // match-up
double   drive(const World&, std::span<const double> levels);             // drive Keramati–Gutkin
Snapshot save(const Sim&);  void restore(Sim&, const Snapshot&);
std::span<const Event> drainEvents(Sim&);           // the magazine from the last call, lives until the next advance
uint16_t entryAt(const World&, uint32_t npc, Time t, Time* nextChange = nullptr); // record-breaking
uint16_t routineAt(const World&, uint32_t npc, Time t, bool requirePoint = false); // rule Npc::currentRoutine
Time     stateEndAt(const World&, uint32_t npc, uint16_t entry, Time t); // end of the recording started in t: Npc::endTime
uint16_t startStateAt(const World&, uint32_t npc, Time t);  // start_aistate, for the monster dispatcher mm_schedule
// Needs (C3): level speed, level in segment, zone (0, 1 "low," 2 "Critical -")the moment of exit from the zone.
double   needRate(const World&, size_t need, double decay, uint16_t state, bool moving);
double   needLevelAt(double level, double rate, Time since, Time t);
uint8_t  needZone(const World&, size_t need, double level);
Time     needCrossing(const World&, size_t need, double level, double rate, Time since, uint8_t zone, Time now);
double   needLevel(const Sim&, uint32_t npc, size_t need);  // human level at the moment
}
```

- `World` — pole-loading id: dot-- `waypoints[].id`, NPC - place `npcs[]`The record is a place in `routine[]` NPC; rib — CSR; `stateNames` —  `ZS_*` unloading names alphabetically, followed by `decisions` - the state of the types of items that are not in unloading (`ZS_SLEEP_GROUND`), also alphabetically: the numbers of the unloading states are not shifted. For each NPC, a tape of the day is built when downloading: minutes where the `Npc::currentRoutine` rule changes the record in force.
- `State` (inside `Sim`) – arrays in fields without pointers: `place`, `dest`, `depart`, `arrive`, `entry` (record in force) `stateEntry` and `stateEnd` (recording whose state is executed and its end,) `state`, `stateStart`, `flags`, `bodySeq`, queue `(время, номер)`generator xoshiro256**,a journal that's not read.  `[NPC × нужда]` `needLevel`, `needRate`, `needDecay` and `needZone`,  NPC — `needSince`, `needSeq`, and `needAt`.  NPC queue no more than a change of record, end of state, body events (coming or sleeping) and need events. The replaced body or need event stays in the heap and is passed on `bodySeq` or `needSeq`. The event of need is not after the first crossing. If the intersection has gone further, the event triggers earlier, finds nothing and puts the following. The queue capacity, `3n` or `4n` with needs, is given in `makeSim`. `Snapshot` — copy `State`. The cache of the paths (`Paths`, Dijkstra by a pair of network points, route points for positions in marks) lies nearby and does not enter the picture: this is a pure function of the world.
- **With solutions** (`SimConfig::decisions`)  `State` is added to NPC mode (routine, selected lesson, just ended), requests and pending requests selected occupation (view, location, start, shortest term, end), mobsi and points seat holders and unanswered package. It all comes in the picture. `DecisionBatch` —  `[n, K]`: NPC, causes, number of options, menu (`Option`: type, access, view, state, point, mobsi, holders, minutes of travel) and mask. Signs `own` and `options` - for encoder C4while empty. `patch` and `encode` not yet done: it's C4-S6.
- **Noise of character** — not from the generator of world, but the hash of grain and place `[NPC × нужда]` (splitmix64). Therefore, the inclusion of the needs of the generator does not affect.

Interface plan further:

```cpp
void    patch(Sim&, std::span<const Patch>, std::span<PatchResult>); // check-out
void    encode(const Sim&, NpcId, ObsView out);         // coder
```

`DecisionBatch` — flat arrays: id NPC, "their" `[n, F_s]`, `[n, K, F_c]` variants, mask `[n, K]`.

### 3. The vector of worlds for learning

`VecSociety(world, config, seeds, threads=1)` in Python. `advance(horizon)` it gives out a packet with a world number on each line `act(choices)` it's a choice `act_teacher()` teacher. `save()`  `restore(snapshot)` keeps the state of the worlds, including stopping on an unanswered packet. `events()` returns portions of the journal `record_events=True`.  NumPy representations remain valid after the following calls.

### 4. Politicians

One form: solution package → line selection. Implementation:
- only the order is the standard of loyalty to the engine;
- utility-teacher;
- random allowable – check masks and menus;
- networking in PyTorch - Learning;
- network via `SmallNet` - C++ reconciliation with PyTorch and NumPy, as in the P30.

### 5. External edits: language of instruments LLM

The same types of edits that will come later from Sol via the protocol:
- `set_goal`;
- `give_task`, `transfer_task`, `cancel_task`;
- `transfer_item`;
- `interrupt(NPC, причина, минуты)`;
- `feed` needs change only through the action of the world, there is no direct record of the level of need;
- `relation_event(a, b, вид)`.

Each edit passes the kernel test: right, availability, term, masks. Answer – Accepted or rejected with cause. The editing test bench is fed by a script generator, later - recordings of real games.

### 6. Journal, report, repeat

- **Log:** binary, title (world hash, core version and settings, grain, politics), then events. What's done in the C2 and3 — [below](#journal-and-notes-v3).
- **Report of the day** `society-day-report`: fences from [step 1 report](../reports/Модель%20поведения%20для%20симуляции%20общества.md#steps-and-acceptance-day-on-the-clip-plus-measured-fences) - fasting according to needs, crushing objects, mask violations, deviations of the plot NPC, proportion of the schedule, shifts per hour, sensitivity test, difference of characters, events per second.
- **Parity** [`scripts/society_parity.py`](../scripts/society_parity.py): day "only schedule" against `npc-day-parity` magazine in the same 5-minute marks ([measure](#checking-the-test-bench-itself)).
- **Repeat in the engine** `society-replay`: the day of the test bench is converted into `start_activity` commands NPC. The engine plays them for clips on which the user takes the behavior.

#### Journal and notes v3

Writes [`common/society/journal.*`](../Jivat/common/society/journal.h). Order of bytes — little-endian.  2 differs from 1 in meaning rather than layout: `activity_started` carries the cause and comes before the path, and marks are the state in the path and position.  3 version – with needs only when they are in the configuration file. Without the need, the journal remains the version of 2 bytes in bytes.  4 version – with decisions, only with policies that decide (`teacher`, `random`);  `routine` is the journal that remains 2 or 3. The 5 version is written instead of 4 s 2026-11-11 and has a different meaning: the places are considered by users of the routine (types 11 and 12),  `action_failed` and `activity_finished` have a reason "evicted" and the end of the anchor occupation above "low" is the cause of 5, in v4 it was written 0.  6 is written instead of 5 s 2026-11-12: `decision_requested` has a cause of 128, repeat. Report of the day reads v5 and v6, v4 - no.

- **Magazine headline:** `GSOCJRNL`,  `u32` (2) format version, `u32` (24),  `u64` (FNV-1a 64 bytes of file), `u64`,  `i64` start time, NPC number and `u32` points, then state names: `u32` number and each name as `u16` length and bytes. Status number in records - a place on this list.
- **Recording of the event, 24 byte:**  `u32` (game seconds from 0), NPC `u32` (place in `npcs[]`), the type of `u8`,  `u8` cause, order record in `u16` (`0xFFFF` - no)  `a`, `b`, `c` fields `u32`.

| Type | `a` | `b` | `c` |
|---|---|---|---|
| 1 `routine_entry` | record | its point (`0xFFFFFFFF` at `null`) | — |
| 2 `travel_started` | whereupon | where | time-of-arrival |
| 3 `arrived` | point of arrival | whereupon | — |
| 4 `activity_started` | condition | the point where it started (`0xFFFFFFFF` ) | — |
| 5 `teleported` | from where (`0xFFFFFFFF` at launch) | where | — |
| 6 `need_threshold` (v3) | need – a place in the title list |  1 is "low", 2 "is critical" | executable state (`0xFFFF` - no) |
| 7 `decision_requested` (v4) | variant menu | among them is permitted | — |
| 8 `action_chosen` (v4) | type of option: place in `object_kinds` (`0xFFFF` ) | point of place (`0xFFFFFFFF` of the order) | mobsi (`0xFFFFFFFF` — point) |
| 9 `action_failed` (v4) | look | point | mobsi |
| 10 `activity_finished` (v4) | look | point | mobsi |
| 11 `place_held` (v5) | place `object_kinds` | point of (place free point or point mobsi) | mobsi (`0xFFFFFFFF` — free-point) |
| 12 `place_released` (v5) | look | point | mobsi |

 `teleported`: 1 is the starting position, 2 is the point in another network component.  `activity_started`: 0 is the state of recording (via `StartDelay` after the end of the past) 1 — `start_aistate` (at launch and every 4 hour) 2 is the next state at the point (`ZS_GOTOBED` → `ZS_SLEEP`), 3 is the state of the selected option (before the path to it), 4 is the state of the routine again after the selected session.  `decision_requested` causes bits: 1 starts in free writing, 2 starts free writing, 4 needs to "low" 8 to "critical" (in a free record or class), 16 critical in anchor recording, 32 lesson over 64 preemption (need to forecast critical in the next anchor sequence), 128 (v6) repeat (need to be "low" or "critical", anchor recording - in "critical", not filled with what NPC does, `recheck_min` after the last decision). The reason for `action_chosen` is who chose the 0 core (only the order is allowed) 1 teacher, 2 random policy, 3 network, 4 external. Reason `action_failed`: 1 – the place was taken by the earlier line of the package, 2 – before the arrival of the anchor record or post, 3 (v5) – before the arrival of its user schedule came to the place. Reason `activity_finished`: 0 - needs at the set (v4 also spelled the end in the anchor record), 1 - the longest time of the kind, 2 - another 3 – the anchor record or post began, 4 (v5) – the user of the place order came, 5 (v5) – the anchor need came out of "the low". Cause of `place_held` and `place_released` — 0.  `need_threshold`: 0 – the level has fallen to or below the threshold, 1 – has risen above it. The intersection is written in the first whole second when the segment leaves the zone. The intersections that occur to an event that changes the occupation are in the journal before him: two thresholds of one second are in order, "low" before "critical" down and vice versa up. Events of one moment go in turn, at the start - on the NPC.

- **Title v3** after the state names: hash of the `u64` (FNV-1a 64 of its bytes) the number of `u32` and id needs of each need as `u16` lengths and bytes.
- **Title v4–v6** after needs: policy name (`u16` length and bytes: `teacher`, `random`) and K `u32`.

- **Marks** — `society-marks.csv`,  NPC line every 5 game minutes from start, including both ends: `t_min,key,routine,state,moving,point,to,arrive_min,x,y,z`. `routine` — recording in force as in the `npc-day.csv` engine: `номер чч:мм-чч:мм ZS точка`. `state` — executable by `ZS_*`, and on the way too, like the `zs` engine; `-` — no condition. The state may not belong to the record in force: in the first 20 c after the change of record and in the order hole. Primary `moving` 1 NPC coming `point` in `to` and come `arrive_min`; at 0, it stands on `point`. `x,y,z` — position in cm: points, and in the way - a place on the route in the past tense. Time of the mark after all the events of this moment. With needs (v3) behind `z` is the column for every need, `need_<id>`: the level of a person with four signs `-` in NPC without needs (not man or guild `no_needs_guilds`) and need not work. With solutions (v4–v6) for the needs of two more: `source` — `routine` or `need` (chosen occupation)  `target` — `вид:место`, where the place is the name vob mobsi (or `#id`) or the name of the point; routinely `-`.

### 7. Network file `.socnet`

Title: format, version, order of bytes, SHA checkpoint, feature version with names, layout of options, K, list of tensors. Reading — `SmallNet::TensorFile`. Reconciliation: PyTorch, NumPy and C++ on the same packets, tolerances as `check-bodypolicy`.

### 8. Setting file

[`data/society/config.json`](../data/society/config.json) —  `society-config` format, version 1. The core reads it in `loadWorld(выгрузка, файл)`. The utility sets the path `--config`. Without a file or with `"needs": []` run is the same as without need, byte to byte. With empty needs, the rest of the file sections are not read: their references to needs are not checked. Each field of record must be known to the kernel. Misprint, unknown need, not-from-table state, incorrect thresholds or repeating a schema – `society-config: …` error with cause. Speeds in a file are in hours, the kernel translates them into shares in a game second.

| Section | What | Fields |
|---|---|---|
| `needs[]` | necessity; the magazine's need number is the place here | `id`, `name`; `empty_hours` — how many hours does the need drop from 1 to 0 itself; `low`, `critical` — thresholds 0 ≤ critical < low < 1, zone "low" at ≤ `low`, "critical" at ≤ `critical`; `start` — level; `awake_only` — diminishing only in reality; `guild_weight` — guild decrease multiplier: `default` and `guilds[]` with `guild`, `name`, `weight` |
| `states[]` | all the `ZS_*` that people do | `state`, `kind` (`anchor` — anchor, `free` – free), `asleep`, `fill_hours` – how many hours does a state raise the need from 0 to 1 while a person stands and executes it; waning |
| `object_kinds[]` | menu-type; the kernel loads them, checks and binds them to mobsi and free points of the world (`World::objectKind`, `pointKind`) | `kind`; `schemes` —  mobsi circuit, exact name; `freepoints` — free point prefixes, long points win, one prefix can be in several types; `at` — where else: `outdoors` (network street point, `room: null`), `own_rooms` (point of his or her guild room), `places` (points of places `places`); `places` — id place `places.json`; `guilds` — just these guilds; `state` — condition of performance, from `states`; `fill_hours` —  `decisions` must match the filling state; `capacity`; `minutes` — most-time |
| `decisions` | decision; no section can be solved without the `routine` policy is not read in the case | `menu` — K ≤ 32; `travel_limit_min`; `min_dwell_min`; `recheck_min` — repeat the decision until the "need for" low or "critical" is filled without (the field — 60); `posts_release_for_needs`; `post_states` —  `ZS_*`, `*` at the end of the prefix; `no_needs_guilds` — needlessly; `protected` — path to the file folder protection list; `places` — path to the `places.json` server; `guild_names` —  `GIL_*` names of mobsi owners in Guild numbers; `teacher` — `n`, `m`, `weights` needily, `horizon_min`, `travel_cost_per_min`, `inertia`, `temperature`, `top` |
| `traits` | character | `cards` — the path to `characters.json` from the file folder or `null`; `scales` — card-scale; `middle` — cardless; `noise` — every man's noise, ± fraction; `decay[]` — `scale`, `need`, `per_point`: waning factor 1 + `per_point` × (scale − `middle`) |

Only people have needs (`person` unloading) except guilds `decisions.no_needs_guilds`; need for no business does not diminish. The speed of need in a person on a segment:
- if he is standing and performing a state, his filling `fill` minus decrease;
- if it does, it only decreases, even in a new recording state;
- if you sleep (`asleep`), your need for `awake_only` does not decrease.

 = 1 / `empty_hours` × character factors × guild weight × (1 ± noise). The noise is for every person and need, from the grain.

**Figures v1** — A draft of the brief (2026-11-05) with edits by the presenter of the same day: three for needs (sleeping, waning only in reality, drinking and cooking) and four for decisions (path, eating in an hour, sitting leisure, capacity of kitchens and shrines). Each edit is recorded in the "Plan and Journal" with a reason.

| Need | Waxing | Low | Critically | What's quenched |
|---|---|---|---|---|
| food `food` | 1/16 hourly | 0,4 | 0,15 | `ZS_STAND_EATING`, cooking at the stove and boiler, frying - for 1 h, drinking - for 2 h |
| sleep `sleep` | 1/20 wake-hour | 0,35 | 0,1 | `ZS_SLEEP`, `ZS_SLEEP_GROUND`, `ZS_MM_RTN_SLEEP`  8 h |
| toilet `toilet` | 1/8 hourly | 0,3 | 0,1 | `ZS_PEE`  2 min |
| intercourse `social` | 1/24 wake-hour | 0,3 | 0,1 | `ZS_SMALLTALK`  1 h, fire and dance for 3 h |
| case `work` | 1/12 wake-hour | 0,3 | 0,1 | work, fasting, preaching, heralding, throne, fencing, studying, cooking - for 2 h |
| faith `faith` | 1/48 per hour of wake x guild weight | 0,3 | 0,1 | prayer 1 ch, preaching 4 h |
| leisure `leisure` | 1/24 wake-hour | 0,3 | 0,1 | lute, dance, smoking for 1 h, book for 2 h, sitting on a bench, chair, ground and by the fire for 3 h, drink for 4 h |

- **Anchoring states:** sleep (`ZS_GOTOBED`, `ZS_SLEEP`, `ZS_SLEEP_GROUND`, `ZS_MM_RTN_SLEEP`), work (crafts, field, cooking, study, etc. magic, fencing,)fasting (`ZS_STAND_GUARDING`, `ZS_GUARD_PASSAGE`, `ZS_GUARD_HAMMER`), preaching, herald, throne.
- **Free states:** stand, sit, chat, eat, drink, smoke, lute, dance, fire, book, prayer, `ZS_PEE`, `ZS_WASH_FP`, `start_aistate` bandits and monster dispatcher windows.
- **The weight of faith by the guild:**
  - 1 — the Fire and Water, the Novices, the Novices;
  - 0,5 — townspeople and all guilds are not on the list: militia, peasants, settlers, without guilds, prisoners;
  - 0 — bandits, mercenaries, dragon hunters, seekers, pirates, orcs.
- **Characteristics.** Talkability: +15% to decrease communication by a score higher 3. The rest of the scales have no effect yet. The noise of waning — ±15%.
- **Types of objects:** 20  mobsi and 7 free point prefixes. Bed, chair, shop, throne, book, stove, pan, boiler, spit, shrine (`INNOS` and `FP_PRAY`), alchemy, saw, grass, horn, anvil, cooling, sharpening, repairing, ore, hookah, and more `FP_SMALLTALK`, `FP_CAMPFIRE`, `FP_PICK`, `FP_SWEEP`, `FP_SIT`, `FP_STAND`, `FP_PEE`. In Khorinis, 616 mobsi from 996 and 528 free points are tied to the species. Two more street views: toilet at the nearest street point and sleep on the ground (`ZS_SLEEP_GROUND`) for guildless, dragon hunters, mercenaries, bandits, settlers and pirates. And three kinds of food (`ZS_STAND_EATING`for 1)h in his or her own guild room (390 points) at the campfire (59 `FP_CAMPFIRE`) and in four taverns (55 points). Capacity 1; at the stove, pan, boiler, skewer and shrine - 4, at the food at home and in the tavern — 2. Duration: from 2 mins at the toilet to 480 mins at bed and sleep on the ground.
- **Decisions** (`decisions`): K = 32; path to 60 game minutes; classes not shorter than 10 min; repeat 60 min; they don’t leave, orcs without need; teacher: n = 4, m = 2, weight 1, window 60 min  0,005 path per minute started by 0,05, 0,01 temperature among top three.

## Speed: targets

Numbers - draft, check the first measurement. Support - the measurements of the authors, on our iron, no one repeated them. Supportive C++ on CPU work Madrona grant 1,2–4,1 millions of steps per second on simple game logic. PufferLib states more than 1 million steps per second per kernel for its environments C. When the world is fast, the network becomes a bottleneck. In Madrona, the simulation takes about 54% learning time, PufferLib 4.0 accelerated, rewriting the learning past Torch. So first we measure the forward and reverse passage of our network on RTX 3080, and then we accelerate the world. For scale 10⁸ decision-making - about 17 mine 10⁵ decision-making momentarily 2,8 eh 10⁴ ([note](../research_notes/Быстрый%20стенд%20для%20обучения%20поведения/fast_training_simulators.md)).

| What | Goal |
|---|---|
| The whole world, just routine, one core | ≤ 0,1 s |
| A day with needs and a teacher, one core | ≤ 0,5 s |
| Core events | ≥ 10⁶ per second |
| Coding for a single solution | ≤ 5 µs |
| The role set: 1000 of the day Ryzen | minute |
| Gathering for RL: solutions per second on Ryzen with the network | ≥ 10⁵ |

## Checking the test bench itself

- **Parity of routines** — [`scripts/society_parity.py`](../scripts/society_parity.py), the policy of "only routine" against `npc-day-parity`, by people:
  - **mark** convert to NPC and minute;
  - **window** goes from the start of the recording ( `ta` engine event) to the first mark where the NPC engine is in 10 m from the record point. If it doesn't, the window is open for the entire episode;
  - **windowless** measure the share of marks with the same `ZS_*` (95% threshold) and with the position of the kernel in 10 m from the engine (threshold 90%). Self-propelled states – `ZS_*_FP` and `ZS_MM_RTN_ROAM` – go to the threshold of the place in a separate row;
  - **path** at transitions - before coming to 10 m, both at five-minute positions with linear interpolation. The place at the beginning of the recording is taken from the `ta` event, at the core from `society-day.journal` magazine: the point where it stands, and on the way - linearly in time between the points of departure and arrival. Threshold: median | core − engine | ≤ 2 min.

  The day marks are taken from the engine magazine header (`minutes`, `period_min`): each person's mark that is not in one of the runs fails the completeness test, and the transition where the kernel has not reached the point enters the median of the journey time as an infinite error. `--check`  1 code when any verification fails. Outcome C2 — [report](../reports/society/2026-11-05-routine-parity/README.md).
- **Repeat.** Days of the test bench with needs are played in the engine. Measure the percentage of commands that the engine has performed (`npc_idle arrived`).
- **Repeatability.** Two runs with one grain give the same journal. A picture and a return in the middle of the day give the same tail.

## Launching the package and policies

The package is assembled from checkout together with `society-core`. Installation for local launch and contracts:

```sh
uv venv --python 3.12 .bench-out/society-sim-py
. .bench-out/society-sim-py/bin/activate
uv pip install -e ./society-sim pytest torch
python -m pytest -q society-sim/tests
```

Two different sets of grains leave separate episodes to check the network. The commands below use the same Python and upload specified in the `WORLD_EXPORT`.

```sh
python scripts/society_policy.py record --world "$WORLD_EXPORT" --config data/society/config.json --seed 0 --episodes 2 --out .bench-out/society-train
python scripts/society_policy.py record --world "$WORLD_EXPORT" --config data/society/config.json --seed 2 --out .bench-out/society-validation
python scripts/society_policy.py train --train .bench-out/society-train --validation .bench-out/society-validation --out .bench-out/society-model.pt
python scripts/society_policy.py export .bench-out/society-model.pt --out .bench-out/society-model.socnet
python scripts/society_policy.py check .bench-out/society-model.pt .bench-out/society-model.socnet --validation .bench-out/society-validation
```

Learning reproduces the teacher’s choice with the mask in mind, preserving NPC memory within the episode. Validation indicates the exact match of choice and divergence at nearly equal estimates. To start the game set absolute paths to unloading, configuration and weights.

## Construction arrangements

| Step | What | Ready when |
|---|---|---|
| S1 | Unloading the world from the engine | the numbers are converging with `day_people.json` and `places.json`; journey time checked by sampling |
| S2 | Core: world of events, schedule, magazine, pictures | parity with `npc-day-parity` above the threshold; repeatability; speed "only routine" |
| S3 | Needs, smart objects, menus, masks, teacher, report of the day | quarter-day; engine-repeat; clips |
| S4 |  Python binding, world vector, set recording, speed measurement | The common encoder and package work. The reproducibility and speed of one world. Scaling by number of worlds to be measured |
| S5 | Network: Imitation of the teacher, `.socnet`, reconciliation C++ | Exports and executions checked on deferred decisions. Full-fledged education `.socnet` delayed to C6 (User decision 2026-11-29): in the next stages, the built-in teacher works without encoding signs |
| S6 | Tasks, things, connections, external edits; later RL | test of the problem chain "hero → Diego → Leicester"; drop-out |

S2-S5 - code with a "clear ready when". The project routes are written by the performers, and the review and acceptance are written at the leading session. Unloading C1 - engine editing. Report and clips C3 eye-to-eye.

## Open solutions

- **Time to go:** pre-calculated table between significant points (proposal) or graph of places with search on the fly. In S2 search for ribs on the fly with a cache on a pair of points: a day with an empty cache takes about 1 ms, the table is not needed yet.
- **Needs** taken (2026-11-05 user decision): seven from draft report, no safety and fishing. Numbers – draft in the configuration file with three edits of the host ([report3](../reports/society/2026-11-05-needs-under-routine/README.md#decisions-on-draft-numbers)). Solved by the presenter 2026-11-05: Orcs without needs (`no_needs_guilds`), eating in their rooms, by the campfire and in the tavern, needing no business without a way within the way, preemption, anchoring fencing on all crucial issues. Open, decides the user: whether to keep the guards post without sleep and food (`posts_release_for_needs`, off); the report also considers the option of a vacation. Content gaps — [list "nothing to satisfy"](../reports/society/2026-11-05-teacher-day/README.md#nothing-to-quench). **The first quarter and whether hunger is harmful to the body** — user decisions from the behavioral model report; they're not dependent in the test environment.

### Acceptance of gaming ownership

- **Walking and armor.** The first route is limited to `GotoWP` event of ordinary NPC with native completion upon arrival. Entering the hero into the zone, talking, changing the routine or returning from saving should give the engine the correct position and command. For the place to use native armor and pass the core a waiver or displacement until the next decision. Check issued Init/End, arrival and vacancy of the seat.
- **Long-range battle.** Collect the standard separately for hand-to-hand people, beasts, arrows, magic and groups. Compare the share of outcomes and the remainder of HP with the tolerance of 10 percentage points, the median time with the tolerance 25%. Before transferring ownership to account for already released native attacks, on return repay future events before resuming the engine. Acquisitions, resource expenditures and completions should appear once each. Diagnostic windows write [`npcfight-record`](../scripts/bench/README.md#native-npc-calibration-duels).
- **The price of the game.** Compare CPU NPC time in the forest and downtown after taking ownership. In the cost to take into account the parallel calculation, awakening and return frames of the group.

## Plan and log

2026-12-22 — Scheduled NPCs use the time of day to end a row even if their last arrival shifted the next perception poll. See the [day comparison](../reports/engine/2026-12-20-world-components/stage-9.md).

2026-12-21 — Sleeping monsters now advance shared perception deadlines on world ticks. A routine ending on the due tick gets that beat before the other sleepers advance. See the [Khorinis replay](../reports/engine/2026-12-20-world-components/stage-9.md).

2026-12-21 — [Actor components](../reports/engine/2026-12-20-world-components/stage-9.md) separate identity from display names and bind resident bodies by entity ID in district checkpoint 10.

- 2026-11-29 — [borough-bodies](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#bilateral-life-cycle-of-bodies): `Society::syncActor` (return of live with release of armor and fixation of death), automatic materialization in 60 m (going and standing including teacher decisions, up to `JIVAT_SOCIETY_DISTRICT_BODIES` / `society bodies <N>`), dematerialization beyond 75 m out of frame/shadow with point return, HP and death, save v5 (with reading v1–v4). Tested at Onara Farm (1053 → 1061 → Care → 1053 → Repeat Approach → 1061; loading v5 saves with 8 bodies and their dematerialization)  `gothic-society-core-contract`.

- 2026-11-29 — user decision: full learning `.socnet` (C5) deferred to C6;  `ResidentDistrict` course: Memory/Regions → Bilateral Bodies → Staircase 10k/100k/1M.
- 2026-11-29 — [compression of state and regions to a million](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#compression-of-state-and-regions-to-a-million): hot `State` compressed from 324 to 153 B/resident (`SimTime`/`Seq`, `Pending` 16 B  `needDecay`/`needRate`, 2-bit `needZones`),  `SharedCaches` is added for general `Paths`/`Nearby`,  v2 checkpoint (with v1 reading), flat spatial index multi-regional `ResidentDistrict` (`society-regions` v1, v4 save with reading v1–v3). Autonomous test bench on Mac: **1 002 400** residents in 800 regions with a teacher  RSS **276,22 MiB** (289 B/resident) gain, game hour per 348 ms on 10 streams.  `gothic-body-runner`: 100 050 dweller 50 regions (`state_bytes` 159 B/resident `index_bytes` 26 B/resident `batch_bytes` 0), check the v4 boot and compatibility of old v3 farm save. `gothic-society-core-contract` complete.

- 2026-11-29 — [farmland](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#first-district-in-the-engine): residents without native bodies, search and read in the middle of the route, save and vacancy index.
- 2026-11-29 — [route-meeting](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#body-on-the-route): selecting `society meet <id>`, transferring movement to the body on an available support and restoring communication from the save.
- 2026-11-29 — [shift 23:00:20](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#mass-shift-in-230020): separate calculation of the future state and spatial index, change of owner in time, comparison with synchronous save.
- 2026-11-29 — [arrival 23:12:21](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#arrival-in-231221): the same preparation shall be subject to the terms of already begun mass transitions, including the queue to the previously occupied place.
- 2026-11-29 — [area Solutions Without Network Signs](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#area-solutions-without-network-signs): memory measurement during change and byte reconciliation of saving.

- 2026-11-28 — game autobuy of mutual duels: return of the hero and his blow, continuation from the save, ammunition, mana, knockout, death and the third participant. [Run and queue price](../reports/engine/2026-11-27-mass-far-sim/far-fight.md).

- 2026-11-28 — `JIVAT_SOCIETY_WALK=3` passes walking slots inside the confirmed rib. On the daily check missed 20 725 slots with byte matching of magazines `=2/3`; a short test bench separately checks the total RNG, saves, first display and read before/after the slot. [Coverage, price 10k check-ups](../reports/engine/2026-11-27-mass-far-sim/next-step.md#passing-a-long-distance-slot-during-the-period-33-ms).
- 2026-11-28 — timetable separates from posture; frozen capsule recording is updated in original order. [Checking two observers, behavior and prices](../reports/engine/2026-11-27-mass-far-sim/next-step.md#walking-regardless-of-posture-and-capsule-list).

- 2026-11-25 — transfer of seated NPC to a permanent pilot. On Mac in windows on 1 000 ticks after pause of postures staff  27 NPC in an empty forest and 17 by the sea. P50/P95 summative CPU NPC changed 1,668/2,032 up to 1,662/1,926 ms in the forest and from 2,020/2,427 to 1,878/2,351 ms by the sea.

- 2026-11-25 — permanent possession of the same broad group (93 NPC by the sea, 87 in the forest), Mac M1 Pro.  P50/P95 CPU NPC pairs decreased from 2,017/2,594 up to 1,886/2,432 ms by the sea and from 2,347/3,203 to 2,110/2,816 ms in the forest. P95 the resting possession checks were 49,6 and 43,9 µs. With a sharp return from the sea, the combined P95 of the surrounding area grew to 5,694 ms. The maximum peak was through 216 ms after transmission, on the animation pass.  P95 dropped from 3,965 to 3,447 ms. Poses, gestures and collisions were compared on the first appearance, the reservation at the post withstood three attempts to occupy it before the changing of the guard. Artifacts in `.bench-out/society-persistent-ownership/report.md`. [Reproduction](../scripts/bench/README.md#society-npc-cpu)

- 2026-11-24 — wide group of standing and waiting NPC, Mac M1 Pro. Two pairs in opposite order on 1 000 ticks with 8 ms. The real pass of the standard tick received 20 → 93 NPC by the sea and 22 → 87 in the forest everything 95 different NPC broad-group. Pose and collision tested on 53 NPC when returning to the city and 47 after the forest. Before the gesture was started, the standard calculation was kept so that the mixing received fresh counts. Deviation of bones after correction was up to 0,165 cm. Hero trajectory and lockdown in collision with new `VLK_426_BUERGERIN` participant matched. P50/P95 CPU NPC grew from 1,928/2,332 to 2,072/2,647 ms by the sea and from 2,179/2,769 to 2,316/3,401 ms in the forest. The decrease in the number of tics was accompanied by an increase in the price of admission checks. Flag left off by default. Artifacts in `.bench-out/society-stationary-wide/report.md`. [Reproduction](../scripts/bench/README.md#society-npc-cpu)

- 2026-11-24 — early-cast NPC, Mac M1 Pro. Two pairs in reverse order, on 1 000 tics with 8 ms increments per version in each scene. The composition and broadcasts matched. For 1 000 ticks, early wicket missed 17 421 is a regular tick by the sea and 13 927 in the forest. P50/P95  CPU NPC summing up the combined windows 2,380/3,775 → 2,101/3,129 ms by the sea and 2,391/3,593 → 2,164/2,728 ms in the forest. The animation time changed with equal number of updates, so the amount of winnings varied between pairs. In separate return checks, collision, position and gesture phases matched across eight urban and 15 forest areas NPC. The deviation of the bones was up to 0,165 cm. The hero in both versions rested on `MIL_322_MILIZ` with the same trajectory. Artifacts in `.bench-out/society-early-cohort/report.md`. [Reproduction](../scripts/bench/README.md#society-npc-cpu)

- 2026-11-24 — Mac M1 Pro, A/B pauses for group positions to 24 NPC, step 8 ms. In the still windows, 1 000 ticks were on 4 628 posture updates are less in the city and on 5 273 in the forest. P50/P95  CPU passes measured by NPC are 1,975/2,353 → 1,973/2,631 ms in the city and 2,153/2,819 → 2,082/2,370 ms in the forest. After arriving in the market, P95 has grown from 2,930 to 3,184 ms. The time result in the fixed windows changed the sign between iterations. The pause shifted the beginning of the mixing after the gesture ended. With the maintenance of the regular update until the end of the transition, eight urban and 15 forest NPC restored postures with a deviation to 0,017 cm and saving the gesture and collision phase. The flag remains experimental and is turned off by default. Profiles, return scenarios and results in `.bench-out/society-animation-cohort/report.md`. [Reproduction](../scripts/bench/README.md#society-npc-cpu)

- 2026-11-24 — Mac M1 Pro, windowless runs with step 8 ms. On the city route and forest control compared staff execution, surveillance and limit 24 NPC. In town Society takeover 22 different NPCsimultaneously 20. In the forest took 22 and at the same time kept up to 22. When the camera rolls around, the city returned 11 to the tick, the forest returned 22. In the city P50/P95 rest window, the sums of the measured NPC passes were 1,779/2,069 ms normally, 1,777/2,161 ms when observed and 1,918/2,554 ms with the group. In the forest, respectively, 2,336/3,404, 2,320/2,867 and 2,200/2,980 ms. In the ±12 Ticks window around the greatest return, the group peaks were 2,577 ms in the city and 2,922 ms in the forest. City measurement showed no savings on stationary routines. Separate profiles and summary — `.bench-out/society-cohort/`. [Reproduction](../scripts/bench/README.md#society-npc-cpu)
- 2026-11-24 — shared encoder, package of worlds, teacher recording and network launch in game surveillance mode.  dev-ubuntu lost one stream for seven days horinis v3 offloads from 1 053 NPC over 0,746 from pure simulation time, average 106,58 ms per game day, from 102,16 to 112,33 ms.  0 Grain, Teacher Policy, 285 130 Events 382 171 event/s, 30 241 decision string.  `75e19ffcd5751a75` upload, setting up `1df858a25eb9276c`. The goal of the day with the teacher passed. Capacity below the Million Events/S target.
- 2026-11-24 — test-playing. Two training episodes gave 6 467 decisions delayed — 3 243. After one era, 40,24% teacher elections coincided. On all 3 243 lines, C++ chose the same option as PyTorch, the largest difference in scores — 0,0000162. NumPy it was once divided when two rounded estimates were equal PyTorch.
- 2026-11-24 — synthetic battle queue contract tested 0, 100 and 1 000 simultaneous combat, fighter ownership and exact repeat after the shot. On Mac 100 fights gave 2 028 events per 0,43 ms 1 000 — 20 406 per 4,07 ms. Time includes making, executing and verifying two copies after the shot. The hand-to-hand parameters in this test are manually set.
- 2026-11-24 — windowless run of Mac on `BDT_1011_BANDIT_M` and `BAU_904_BAUER`. Hero moved from 12 m to 414–415 m and returned to 12 m. Both sides were close.  Society had three releases and three hits, the last was the return of the hero. Arrow in flight caused 95 HP damage once without further write-off. After 666 ms, after the return, management passed to the engine, which registered a new standard hit through 1 s a new engine.  HP losses and four plus three expended arrows converged with event log. At the departure of the hero, the line of regular shells was empty. Artifacts lie in `.bench-out/society-pilot-mac/combat-handoff/`.
- 2026-11-24 — Mac, the same two archers, the departure of the hero with a regular arrow in flight. Gunman's shot reduced stock from 39 to 38. On the care (tick 5434 ms) the farmer had 2305 HP. The engine brought the arrow to one hit on the 5567 ms tick and removed 95 HP. Society took the same two participants on the same tick after being hit, with a 2210 HP from a farmer and a 38 arrows from a bandit. Before the return of the hero, both archers were again under control Society. Repeat with `JIVAT_ARROW_TRACE` confirmed one ID projectile (4) on departure and before hitting. Artifacts lie in `.bench-out/society-pilot-mac/combat-native-departure-trace/`.
- 2026-11-24 —  `BDT_1011_BANDIT_M` and `BAU_904_BAUER` with single-handed axes Mac. Hero left with 8 m to 417 m with a regular swing № 3. One physical contact removed 128 HP via 134 ms after leaving. After completing the swing, Society took the current 2254 and 2179 HP and counted the 2 hit, one from each participant. After the return of the hero, the new staff swing No 4 was removed 96 HP. The magazine confirms the single write-off of HP for the 3 swing and the same ID participants in both broadcasts. Artifacts lie in `.bench-out/society-pilot-mac/combat-melee-handoff/`.
- 2026-11-24 —  Mac, `NONE_100_XARDAS` attack `KDF_511_DARON` rune Fireball. The hero left through 100 ms after the release of the projectile No 2 s 12 m to 414–415 m. At release, the mana stock decreased from 385 to 370. The projectile hit once through 1100 ms after leaving and reduced Daron's HP from 2345 to 2290. Society she received the same NPC with current HP and mana, counted two long-distance hits and one on return. The engine then fired new shells. The projectile No 4 hit and shot 55 HP, mana for it was written off once during release. Artifacts lie in `.bench-out/society-pilot-mac/combat-magic-handoff/`.
- 2026-11-24 — on the same upload, save and recover on 0, 4, 24 and 52 game clocks gave the same bytes of the snapshot and log in the following 30 game minutes. Regulatory and teacher checks. Long range combat contract checked saved arrow and periodic damage in group combat. After recovery, each event worked once.
- 2026-11-24 — native contract on Mac tied 1 053 recording fresh unloading and repeated it bybyte. At the two early marks of the new day, all 370 people matched in routine, condition and position within 10 m. Save recorded 87 054 byte state simulation, boot restored 1 053 binding on the same game second. On fresh unloading also passed a full set of checks of the core.
- 2026-11-24 —  `PAL_238_RITTER#0` pilot checks reach night recording `ZS_STAND_WP`. The hero approached and left again. The log confirmed the driver's choice and NPC status at the specified point, but no retention and return transitions were recorded. The CPU savings in the game remain unmeasured.
- 2026-11-24 —  Mac tracing has recorded a failure `native_body_state`.  `PAL_238_RITTER#0` 's worth in `S_LGUARD` reports `BS_NONE`. The condition of admission required `BS_STAND`. This is the position that was taken into account under the current admission conditions. Two reruns of the scene from the same night save with the same grain, no pilot and with the pilot, confirmed the distance retention, the usual cycle close and repeated retention after leaving. The pilot's counter reached 595 passes before the close-up, stayed on 595 nearby and grew to at least 1 100 after leaving the station.  2 167 countdowns matched body and animation, three full-time gestures started on the same tics. The maximum difference in the positions of the six bones at seven marks was 0,00049 cm. In both runs, NPC equally limited the two steps of the hero, and the number of hits of the test rays in NPC at all marks coincided.
- 2026-11-24 —  Mac tested the night route `PAL_238_RITTER` from one save ahead of 23:00 with the same grain. The transmission variant made 143 step through Society before the convergence, 0 near and 368 after leaving. All 1 107 counts matched the position, the goal of the movement and the active animations. The displacements at the two points of transmission during the approach and departure were 3,75 and 4,80 cm per tick and coincided with the control. All four walk marks in both runs hit all four collision check beams. The coordinates of the six bones on the five marks matched. Native arrival occurred on one tick after 23,767 from walking. In this scene, Society handed the route completion to the engine after its own estimated arrival. Results in `.bench-out/society-pilot-mac/route-comparison.txt`.
- 2026-11-24 — screenless run on Mac checked the post `FP_STAND_CITY_17`. In three areas far → near → far away `MIL_322_MILIZ` remained one secure lock. In each site, Pablo had a `GotoWP` staff queued up to the same post, and the engine removed it without going to the point. When changing to 09:00, the first NPC went to another point. Sample recorded zero blockages, and the next one - one block in Pablo.  `Society pilot tick` magazine confirmed the return of the staff waiting next to the hero and the re-energization of the pilot after leaving. Results in `.bench-out/society-pilot-mac/post-pilot/verification.txt`.

- 2026-11-05 — test bench project: states, events, menus, observation, interfaces, speed goals, steps C1-S6.
- 2026-11-05 — S1Unloading the world: the runner flag `--society-export`module `game/societyexport.*`format v1 contract `gothic-society-export-contract`. Numbers: 5248 points (2959 network, 2289 free) 3402 edges, 3 network components (2952, 6 and 1 point) 996 mobsi, 1053 NPC,  370 people with 1771 recording routines. People and routines coincided with `day_people.json`, except Xardas: unloading, like a magazine of the day, is the world before his first conversation. According to the decision of the leading session, the standard is the fresh world of the engine: Xardas has a contract waiting for exactly the difference with `day_people.json`, and the night point Garwig, which the engine does not find, is recorded as `waypoint: null`. Dot names matched `places.json`: 5213 names, 33 names repeat at 35 extra dots. Speed Simplified - median for people: walking 113,1 cm / s (84,4–168,6), running 345,0 cm / s (278,6–442,1). Download from the start of the process to the recorded file takes 6,6–8,8 with Ryzen and 35–100 with on the downloaded Mac; file - 1,2 MB. The journey time is checked by C2: there the test bench compares transitions between records with the journal of the day.  NPC has added the `key` magazine key: monster symbols are repeated, and among people - three bandits and two orcs. The magazine distinguishes them by number.
- 2026-11-05 — S2kernel without engine reconciliation: library `society-core` in `common/society/` (Included only in the standard library and rapidjson, assembly checks it out), utility `gothic-society-day`contract `gothic-society-core-contract`. World of events without tics: queue (time, number), change of record and arrival are the only events in the queue; column state, picture - copy of the state. Path - Dijkstra on edges with cache on a pair of network points: for a day 438 searches, the time table of the path was not needed in advance. On the game data: download 1,2 MB for 18 ms, the numbers coincided with the runner (5248 points 6804 directional edges, 996 objects 1053 NPC, 370 people, 1771 record, one `null`). Days: 7551 event, 1369 transitions (5,4 game minute median, p90 16,3, longest 62 mine – paladin from the palace camp to the ship,)there are no transfers between the components. Checked all 370 people in 289 marks, no violations.  325 has a 93925 score: 2928 on the way, 86881 on the record point 4008 at the starting point instead of the recording point (29 person), 108 at the recording site `null`. 45 A person without a routine (13005 marks) is at the start all day without a condition. Replay and snapshot in 14:02:30 (41 NPC en route) match bytes to bytes. Speed on M1 Pro under load: 1,1 ms with empty track cache, 0,27 ms with heated; 7  43473 events, 1,0 MB magazine, 2,1 million lines. The days after the first are not exactly the same (5986–5990 events) due to the two `PAL_240`/`PAL_241`: their records change posts every hour between `NW_CITY_PALCAMP_08` and `NW_CITY_WAY_TO_SHIP_23`, and the path takes 62 game minutes. They are late at 2 minutes per hour and miss the circle about once in 30 hours; the test will show how the engine does it.  `npc-day-parity` checks on marks take next step.
- 2026-11-05 — lack of v1 upload: No `start_aistate` in NPC out of order (45 humans and monsters), so the kernel keeps them on the start without a state; the following task will be added: the reconciliation with `npc-day-parity`.
- 2026-11-05 — S2engine parity ([report](../reports/society/2026-11-05-routine-parity/README.md)). The new utility `scripts/society_parity.py` compares the kernel marks with the `npc-day.csv` engine by people: state and place outside the transition windows, the same in the windows, travel time on transitions, worst NPC and states.  `day-headless-full` with NAS, the day of the whole world 2 November. The v1 core on it gave 76,82% / 99,46% / 3,24 min at 95% / 90% / 2 min. Reasons for discrepancies and what has been done:
  - 45 squatters are being carried out `start_aistate`; 23 orca - through Monsters Controller;
  - `ZS_GOTOBED` the bed goes to `ZS_SLEEP` (9967 marks);
  - new `ZS_*` begins before the path, through 20 with after the change of record (median 19 with over 1552 shifts);
  - end of state - according to `Npc::endTime`: in the order hole, the engine restarts the past record for a day (6 person, also Fester - due to the overlap of records);
  -  NPC has its own walking speed 84–169 cm/s instead of the median;
  - point closer to 5 m - without a move.

  The unloading became v2: `start_aistate`, `walk_cm_per_s`, `mm_schedule` for each NPC. The kernel log became v2 in meaning, marks received `x,y,z` and state on the way. Bottom line: 99,76% / 99,77% / 0,37 min (p90 2,17). Checked and didn't take:
  - running - in the engine in the routine do not run;
  - free point choice - in 8 m from the record point in 99,5% marks;
  - the path horizontally is shorter than 3D on 1,1%, and the core is already faster than the engine on 0,25 min;
  - delayed status tables – you would have to pick them up on the same single day.

  Remainder: Leicester speaks to hero; the moment of change of state exactly at the mark; plate in 10,6 m from point; shipguard. Contracts updated: the unloading checks the v2 fields, the kernel checks the rules on its world of four NPC and the state of the rule of the end in all people. Days – 1,8 ms with empty cache, 0,6 ms with warmed up, 11 320 events `start_aistate` restarts with `activity_started` event, even when the controller has selected the same state as in the engine log.
- 2026-11-05 — preparation3:unloading v3 I got the dots and objects rooms `rooms[]` full copies of owners and numerical id guild; kernel loader accepts v1/v2/v3, rules and markings have not changed.  `C_NPC` and unambiguous short names are allowed in the unloading, `HeroDeed` has not changed; the contract prints comparisons, allows for missing NPC and rejects ambiguity and unknown guilds. In the kernel contract, only the expected version and the error text are replaced. Acceptance completed: saved `mac-contract.sh . gothic-society-export-contract gothic-society-core-contract && python3 scripts/check.py run` check passed with `exit 0`. Outcome after excluding `GIL_PUBLIC`: 296 rooms, 78 with owner; 13 comparisons with instances of NPC, 283 name without found NPC, 0 ambiguous comparisons, 0 unauthorized guilds; 170 beds, 79 with owner across room; 107 people with a sleep routine, 54 with a sleep point in their own or guild room. The new `scripts/society_protected.py` recorded 57 protected NPC (44 `plot`, 14 `post`, one common).
- 2026-11-05 — training review C3: public appointment `GIL_PUBLIC` discharged `owner_guild: null`The contract prohibits him as the owner. Corrected room and bed ownership numbers; -NPC is retained regardless of the public purpose. Protection list test skips comparison without converter and suitable cache. The saved test was carried out with `exit 0` (both native contracts, 40 Python tests); without converter and cache – 1 test passed, 1 missed.
- 2026-11-05 — S3, needs are routine ([report](../reports/society/2026-11-05-needs-under-routine/README.md)).  `data/society/config.json` v1 configuration file: seven needs with rough numbers from the brief, 57 status table `ZS_*` - all  `day.py`, plus `start_aistate` and Monster Manager windows – with anchor and free, 27 types of items and character. The kernel reads the file in `loadWorld`.
  - **Levels.** People's needs are stored in arrays `[NPC × нужда]`. Levels change linearly between events that change occupations. Crossing the threshold is queued in advance and written to the v3 magazine by an event `need_threshold`; the markings were given for each need.
  - **No need, just like before.** Without a file and with a `"needs": []` log and the `gothic-society-day` byte markings per byte are the same  `main`, 0 grain per day and 5 grain per 7 day. `society_parity.py --check`  `day-headless-full` gives the same 99,76% / 99,77% / 0,37 min.
  - **Contract with needs.** On the game 3870 intersections per day, all in place, no passes. 748 510 the levels in the marks coincided with the counting of the journal and lie in 0.1. Repeat and snapshot match bytes in byte. Day - 2,2–3,7 ms with heated track cache, limit 0,5 s
  - **Decisions beyond brief:**
    - weight of faith for guilds not in the brief: militia, peasants, settlers, without guild and prisoners - 0,5, as townspeople; dragon hunters, seekers, pirates and orcs – 0, like bandits and mercenaries;
    - the speed of filling in the table of states: food standing for 2 h, drinking and cooking for 4 h ("partially,")work for 2 h, chatter for 1 h, fire for 3 h;
    - all `person` uploads are required, along with 23 orcs;
    - from the character while taken one talkativeness: +15% to decrease communication per point.
  - **Outcome of the map on the numbers of the brief** (week, 370 person). Toilet closed for 2 people, food - for 51, leisure - for 42, sleep 105communication, at 120- I'm here 185, prayer, at 13. Those who have a sedative state, he almost always keeps above "critically". Exceptions give the rough numbers. Sleep on the Threshold: 48 of 105 Sleepers to Night in "'Critical'". It also decreases in sleep: 46 from 185 working. Drinking and cooking satisfy food for 4 eh 18 from 31 drinkers and cooks hungry.
  - The option where business, communication, leisure and faith decrease only in reality, calculated for comparison; the one who took it (the following entry).
- 2026-11-05 — S3, editing of draft numbers according to the decisions of the leading ([report](../reports/society/2026-11-05-needs-under-routine/README.md#decisions-on-draft-numbers)). Three places where the map was set by a draft, not a schedule:
  - **sleep decreases during 20 hours of wakefulness, not during wakefulness 18.** At 1/18 after the usual 16 hours of wakefulness remained 0,11 - at the very threshold "of critically" 0,1. Noise ±15% pushed 48 from 105 sleepers over the threshold. At 1/20, the retardation is about 0,2. Threshold "critically" former;
  - **communication, work, faith and leisure in a dream do not decrease** (`"awake_only": true`). Black speeds are designed for 16 hours of wakefulness, and for 8 hours of sleep the worker lost 2/3 cases: in the "critical" reached 46 from 185 working;
  - **drinking, cooking at the stove and boiler and frying satisfy food in 2 h, like eating while standing, not 4 h.**  4 "H H" Houred Half of Drinkers and Cooks.

  Map on new numbers (week, "critical" in the 7-th day of those who have a sedative state) sleep - 32 from 105 (was 48),  33 from 185 (46),  3 from 120 (10), leisure – 6 from 42 (10), food – 20 from 51 (23). The rest keep the order, not the numbers.  32 sleepers have a sleep schedule shorter than 8 h, in the median 5 h.  20 hungry people have the longest break between meals - 16,2 h in the median, and food drops from 1 to "critical" per 13,6 h.  33 workers have the longest break without work – 13,2 h vs. 5 h. Those who have nothing to satisfy, the picture is the same. Questions are open to the user: whether to keep round-the-clock guards without sleep and food, whether orcs need needs.

  Checked again:
  - without setting the `gothic-society-day` branch gives a journal and byte byte marks in bytes as a `main` binary: Khorinis unloading, grain 0. For the day magazine - 272 501 bytes, marks - 32 484 335 byte;  7 of a day: 1 700 117 and 228 065 961 byte. With `"needs": []`, the same thing;
  - `society_parity.py --check` on `day-headless-full`: 99,76% / 99,77% / 0,37 min (p90 2,17), JSON matched with `main` run, except path to kernel folder;
  - contract with new numbers: 3496 intersections per day, all in place, 748 510 levels matched with recalculation. Days - 8,8 ms with empty track cache, 2,2 ms with heated.
- 2026-11-05 — S3Solutions: menu, masks, teacher, report of the day ([report](../reports/society/2026-11-05-teacher-day/README.md)). New `common/society/decide.cpp` (menu, masks, performance, teacher, random politics) and `core.h` (internal rules on two files); `gothic-society-day --policy routine|teacher|random`;  v4 journal and source and purpose marks;  `decisions` section of the configuration file; `scripts/society_day_report.py`.
  - **No solutions, as before.** `--policy routine` against the `main` binary on the Khorinis unloading: without setting (grain 0, day;  5, 7 day), with `"needs": []` and with `main` setting (day and 7 day) log and byte markings per byte are the same. `society_parity.py --check`  `day-headless-full` — 99,76% / 99,77% / 0,37 min.
  - **Decisions beyond brief:**
    - teacher measures the drop of the drive in the general window 60 min: path, occupation, further schedule. Falling "over the journey plus classes" each option has its own and gives the advantage to short classes: an hour on the bench won over the schedule, eight-hour sleep lost to everyone;
    - the way of the routine is not penalized, started - a bonus 0,05, otherwise the near "do nothing" interrupts the return to the routine;
    - anchor recording lasts until need comes out of "low" rather than to the point of departure: Anchor interruption is a ceiling against hunger, not an excuse to sleep at work;
    - post defines the entry in force, not the state: the occupation may end in those 20 s when the post is already in force and its state has not yet begun;
    -  `action_failed` is the same place that was previously occupied in the same package, and NPC is asked again at the same second;
    -  `no_needs_guilds` needs are considered as before - these guilds only do not solve the problem.  `routine` runs are not changed, and the question remains open to the user;
    - the declaration of the type of the object must coincide with the filling of its state: the kernel fills the state, the discrepancy would be a false announcement the trap (from The Theatre Sims).
  - **Number corrections** (draft brief → taken, each)according to the measurement of the first run of the teacher:
    - ** 15 → 60 game minutes.** In 15 minutes (about 70 m) 261 decisive has no shrine to 210, leisure to 117, food to eat at 64. Za 60 minute 46, 84 and 3;
    - **food for 1 h, not 2 h** at `ZS_STAND_EATING` and cooking. For 2 h, food needs 3,4 h per day, and anchor interruptions to food ate almost 700 h of the week;
    - **leisure sitting behind 3 h** at the bench, chair, `FP_SIT` and campfire (was only in the book, hookah, lute, dancing, smoking and drinking). Sitting is the same leisure, and without it, leisure has no decisive 117;
    - **capacity of stove, pan, boiler, skewer and shrine 1 → 4.** The house eats from the stove, several pray at the statue. At 1, one plate in a tavern for the whole monastery: novices stood in line, and p90 food for a week was 19,6 h in "critically".

     240 Mins instead of 60 checked and not taken: p90 sleep falls from 1,5 to 0,7 h but communication grows from 1,1 to 3,4 h, anchor does not change.
  - **Teacher's outcome** (261, week:)median hours in "critical" - 0 for each need, threshold ≤ 1 h passed. Maximum ≤ 4 h in the first day keep communication, faith and leisure, for a week - no need; c "critically" longer than 4 h at least on one day of the week - 114 from the 261. Out of mask choices – 0, excess capacity — 0. Protected - 100% marks. Change of p95 — 3 per hour. Sensitivity grows in all seven needs, character is visible. Anchor by routine: day - 95,3%, week - 83,8% (threshold 95%). Days - 76–88 ms utility, 47–184 ms in contract. Reasons for the Unattainable: Fasting, Monastery Without Food, Farms Without Shrines, 44 Decisives, Which Have Less 2 Free Hours a Day.
- 2026-11-05 — S3The day of the day’s report ([report](../reports/society/2026-11-05-teacher-day/README.md)). Each one has a cause:
  - **needlessly orcs.**  `no_needs_guilds` has no levels, `need_threshold`, and columns of need for marks (`-`), they are not reported. The reason: Orcs have no routine, they have nothing to decide, and needs without a way to satisfy them only spoiled the fences. People with Needs - 347 of 370;
  - **food in your house, by the fire and in the tavern** — `ZS_STAND_EATING` (1 h) in his or her guild room (`at: own_rooms`, 390 points), at `FP_CAMPFIRE` (second accessory of the same free point 59) and in taverns (`at: places` by `places.json`, 55 points Cardiff, near the market square, Coragona, Orlana); stoves and boilers remain. Reason: The monastery and many farms had nothing to eat - food in the "critical" 14 of 16 novices and fire magicians. Now all 25 people of the monastery have food in their rooms, contract checks that out. A free point can belong to several types, and a view can be made outside of diagrams and prefixes (`at`); the `outdoors` field of the species `at: outdoors`;
  - **the need for a business only if it has something to satisfy** within the path from the point of order (`common/society/reach.cpp`, when loading). The need for no business does not decrease and does not enter the fences. The list of "nothing to satisfy" with the nearest method and its journey time writes utility (`society-needs-unmet.csv`), the report prints. The reason: it is the gaps in content – the faith of the peasants, the leisure and the faith of the Water magicians – not the teacher’s failure. Such needs 49 at 37 people 25 (14 peasants shrine in 60–76 min), leisure 7, business 7, communication 6, food 4;
  - **preemption.** The need for free recording, which is projected to become critical in the next anchor series, is the solution point now. The teacher thinks it's on the prognosis. Reason: Closing the need to anchor, not interrupting it;
  - **sanctuary - for all decisive**, threshold 95%. The report prints it by groups: less 2 and from 2 free hours;
  - **posting** — still `posts_release_for_needs: false`;  `true` report is considered a separate line for the user.

  Two of them are in the same position, and both are in the same position:
  - **the menu begins with the types that satisfy the need for "low", "critical" or forecast.** The species became 32, and the seats on the 31 menu, and the closest representatives of all kinds displaced the distant bed;
  - **the teacher’s window is not shorter than the path and hour of class, the comparison is with the schedule in the same window.** With a common 60 mine window, food in 55 minutes of travel gave nothing, and the hungry paladin in the monastery remained in place. For options that have enough 60 mines, the order of the estimates does not change.

  Checked and not taken: 0,002 and 0,001 path penalty instead 0,005. The tail is "critically" shorter (more 4 h at least on one day of the week - 75 and 87 people instead of 86), but the anchor lobe drops to 81,8% and 80,7% (was 83,6%): People are more likely to walk far in the middle of the anchor.

  Outcome (week, 261 decisive): 41 from 51 check. On the first day of 4 h keep communication, business, faith and leisure, for a week - only business (1,5 h). Median — 0. Elections beyond mask and capacity exceedances — 0. Protected match 100%, p95 — 3 changes, sensitivity and character pass. Anchor – 95,3% per day and 83,6% per week, people from 2 have free hours — 92,8%. Longer 4 c "Critical at" least on one day of the week 86 person (was 114): fasting, lack of available beds (in 763 from 3131 there is no free bed on the menu, people)without free time. `--policy routine` bytes in byte as `main`, parity – 99,76% / 99,77% / 0,37 min.

- 2026-11-11 — S3 pour `main` after six days away; kernel, utility, report and configuration - bytes in byte as in PR. Recheck on the merged branch: both contracts (`gothic-society-export-contract`, `gothic-society-core-contract`) passed on Ryzen and on the Internet Mac; `--policy routine` vs. binary `main` gives a journal and byte-for-byte marks in the same five cases. Report of the day on fresh unloading - 40 from 51 check instead of 41: day and run schedule coincided with the report 11-05,  7 day runs with the teacher and `random` diverged because the world upload is assembled by the current engine and base. New unpassed fence - maximum "critical" in the case for a week, 7,3 h instead of 1,5 h at the threshold of 4 h; anchor-part of the week — 83,6%. The thresholds didn't change ([report3](../reports/society/2026-11-05-teacher-day/README.md#rechecking-2026-11-11)).
- 2026-11-11 — S3, the place of order and the whole path: three defects that the reviewer Codex confirmed after3 offloading ([report](../reports/society/2026-11-05-teacher-day/README.md#places-of-order-and-the-whole-way-2026-11-11)). Basis – uncommitted 2026-11-05 patch, each line checked again.
  - **F1, schedule.** Previously, seat holders counted only selected classes, and the teacher gave the bed where NPC sleeps according to the routine. Now the user of the schedule holds the seat ([placement](#solutions-as-done-in-c3)), and the chosen occupation on it is inferior to the one who came: before arrival - `action_failed` `Evicted`, in place — `activity_finished` `Evicted`. Over patch: free-point location is the closest view point in 8 m, as in the engine. The patch had only the free dot itself, and none of the 352 records of Khorinis were on it. Two more rules added to the branch review. The user of the schedule, in which all the places keep the others the same, waits and takes the first released. The waiting decision at the beginning of the new record releases the old place before building the package. Without them, the sample (a snapshot at each mark and `routinePlace` for all NPC) found 1438 teacher marks with NPC in the week at the place without armor, now — 0.
  - **F2, closed spaces do not exceed the view limit.** The menu includes up to four permitted and up to two closed places of each type.
  - **F3, limit of the road - all the way.** It includes the remainder of the transition. The fence of the report measures the whole way itself: the remainder of the ongoing transition through the journal and the path from its end to the place for unloading, according to the rules of the kernel menu. On 101 751 's choice of standing NPC, it coincided with the kernel transition to a second. On `main` magazines from this upload, she finds 20 picks per 7 day teacher (the first is `VLK_461_CARL#0`, t=139554as a reviewer,) and 281 at `random`. Of these, 6 is thrown until the end of the transition, among them two choices `BAU_913_THEKLA#0`.
  - **F4 not taken:** the anchor recording rule "before leaving "low is" the master's decision, and it has not changed. Take only its reason for the end: the occupation that ended above the "low" in the anchor record is written `AboveLow` (5), not Q `Setpoint`.
  - **Log v5**  v4: 11 `place_held` and 12 `place_released`, causes of `Evicted` and `AboveLow`. The kernel only writes them when decisions are made.
  - **Verified.** The contract fixes five cases of 11 NPC on its world. Each falls on the `main` core if the same test is collected against it with one announcement of new values. Also in it: the waiting takes the seat, the released opens, the waiting for the decision does not hold the old, the evicted is asked again at the same second, the anchor lesson ends in the second of exit from the "low" (±1 s the low). Every statement falls if you remove your part of the core. The contract was entirely completed on Mac: Teacher’s Day – 3503 solution, 1320 `place_held`, 102–223 ms with idle cache 54–178 ms median depending on the load Mac (load average up to 70;  7 processor time of the day utility on 5% longer `main`). `--policy routine` vs. `main` binary on fresh unloading ( `6c87848b…` hash) gives a journal and bytes bytes in five cases without setting (day grain 0 — 272 501 and 32 484 335 bytes; 7  5 — 1 700 117 and 228 065 961), with `"needs": []` (272 501 and 32 484 335), with adjustment (day - 346 370 and 40 183 952; 7  5 — 1 872 458  281 802 954).
  - **Report of the day** on the same unloading - 40 from 51 check, `main` on it — 41. Out-of-mask and overcapacity choices – 0 in `teacher` 1 and 7  `random` 7 days, now with users of the schedule for a week of the teacher routine took the place 8844 times, evicted 94 classes on the way and 390 on the spot. Maximums "of" the week: 24 ( `main` 22,4), 24 sleep, 16,4,  21,7 (21,2), 7,8 (1,5),  24 belief, leisure 20,4 (19,9) h. The case is held by one person, `VLK_458_RUPERT#0`: on the critical toilet and case the teacher chose the `ZS_PEE` schedule, and it lasts until tomorrow (hole routine), and the solution point was not 6,9 h.  24 h keeps `BAU_912_PEPE#0`: in 40 min from the point of order, the teacher's window without going back prefers classes next to each other. Both features are in the limitations above, the editing did not touch them. The anchor portion of the week is 82,4% (Y `main` 83,6%). Longer 4 h in "critical" at least one day of the week - 89 people (y `main` 86). Day utility - 105–186 ms in the teacher and 155–263 ms in `random` on Mac under load.
- 2026-11-12 — S3Repeat the decision and go back in the teacher’s window: two features of decisions that kept the tails of the week after the schedule ([report](../reports/society/2026-11-05-teacher-day/README.md#repeat-the-decision-and-go-back-2026-11-12)).
  - **Repeated decision.** A person with a need for "low" or "critical" that is not filled by what they are doing is asked again via `recheck_min` after a previous decision ([when](#solutions-as-done-in-c3)). `recheck_min` — new `decisions` field, no field - 60 min, as long as the teacher's window. The masks are the same: in anchor recording - only a critical need, the guard on duty - never. Checking - your event queue. As long as the need for a danger zone is repeated, it is repeated without a solution; every decision starts over. Repeat is chosen, not "a routine taken for need ends as an occupation": one rule closes any routine that does not fill the need. The second way would only close the case of `RUPERT`, where the routine fills another need. Cause of `decision_requested` 128, Journal v6.
  - **The way back.** After the lesson, the remainder of the teacher's window is the path from place to place (only decreasing), then his condition. If the way back is longer than the rest, the rest is the way. Length – `Option::back` from the `Nearby` list of the pixels, without its search for a solution.  `Nearby` coverage is the path limit or the teacher’s window that is longer; with current 60 and 60 mines, it is the same.
  - **Verified.** Contract seals repeat on world of four NPC (free critical and low need recording, anchor, fasting), and the way back is on a world from one NPC, with estimates verified by the rule on segments. Each case falls on the `main` core with one new value announcement. `--policy routine` against the `main` binary on fresh unloading gives a journal and bytes in the same five cases and with the same dimensions as 2026-11-11. The standard branch setting differs from `main` in `routine` run only hash settings in the journal title. Both contracts were held on Mac: teacher’s day – 3599 solutions, 151 ms with empty cache, 73 ms median (load average Mac 80–125). 7 day utility on processor time - 2,63–2,68 vs 2,57–2,64 s `main`.
  - **Report of the day** and on the same unloading 41 from 51 instead 40: maximum "critical" in a week 0,5 h instead 7,8. Maximums of the week: 22,2 food (was 24), 24 sleep, 16,4,  20,1 (21,7), 0,5 (7,8),  24 belief, leisure 17,7 (20,4) h. Longer 4 h in "critical" at least one day of the week - 74 person instead of 89. `RUPERT`: case 0,49 day-to-day 7,8. `PEPE`:  0 hours instead of 24 hours per day. Each edit individually closes its case and gives 40 from the 51. Repeating without going back hurts `PEPE`: Every hour the teacher chooses to do it next to him.
  - **Worse:** anchor-shaft 44 people < 2 free time 69,8% instead 70,4%. During the week of 238 repetitions in anchor recording, in critical need, they chose a lesson, and 124 anchor hours took these people to repeat classes. In all decisive areas, the share has increased from 82,4% to 82,8%. Breaks of the chosen occupation by another choice - 3826 instead of 3149, p95 changes - the same 3 per hour. U `random` 11 957 the weekly reruns, its anchor share 53,4% instead 61,6%. Elections beyond mask and capacity exceedances — 0.
- 2026-11-29 — `ResidentDistrict`, stepping-step 1–3 (`память/регионы → двусторонние тела → 10k/100k/1M + 120 FPS`; teaching `.socnet` delayed to C6): `State` compressed 324 → 153 B/resident  `SharedCaches` with `thread_local` L1, flat index, multi-regional (`society-regions` v1), chain training of close shifts (`82800 + 82820`), background wave `bgWave`, `Society::syncActor` and automatic double-sided pool of bodies (`v5`).  `dev-ubuntu` has a ladder to **1 000 500 resident** (500 regions, teacher + 7 needs) `publish_ns = 0,114 мс`, `wait_ns = 0`, `missed_deadlines = 0`, `state_bytes = 163 Б/жителя`,  RSS 2,20 GiB peak ( ~1,52 GiB gain), body `0 → 8 → 0`. In window `1440p` on Ryzen (`RTX 3080`, `quiet`, vs `+1M`): the market through the change of `23:00:20` — **171,5 FPS** (p99 **7,69 ms**, max 14,96 ms `publish_ns = 0,250 мс`, `wait_ns = 0`), forest after care - **179,7 FPS** (p99 **6,37 ms**, max **7,08 ms**, 0 > 8,33)ms, peak growth RSS **+1,50 GiB** ([report](../reports/engine/2026-11-27-mass-far-sim/million-at-120.md#the-stairs-10k--100k--1m-and-120-fps-windows-on-ryzen)).
- 2026-11-30 — Interregional travel of residents (`ResidentDistrict` + `society-core`): guest slots (`guests`/`freeGuests`, 0 B without guests), `setTravelGoal`/`exportTraveler`/`importTraveler`/`returnHome`, checkpoint `society-core` v3,  `society-regions` v2 (`name`, `links`), stable `ResidentId` with a sparse `migrated`, macro Router (`shortestLinkPath`), `flushBorders` barrier, `society travel <id> <region> [point]` command and neighborhood save v6.  `gothic-society-core-contract` (`society_travel_contract.cpp`: `A→B` sleep `0.197→0.733`,  v3 checkpoint, reuse of `freeGuests`, `returnHome`) and in `gothic-body-runner` (`farm_a ↔ farm_b ↔ farm_c`, 6 003 of the inhabitant) 2-hop route save/load v6 mid-point `IN_TRANSIT` matchingly `farm_c`materialization/dematerialization of the guest (`0 → 8 → 0`) and returning home to `farm_a` ([note and results](../reports/engine/2026-11-27-mass-far-sim/inter-region-travel.md)).
- 2026-11-30 — Long range combat (`JIVAT_FAR_FIGHT=1`): `hits_v3` approved calibration ( `W1H/W2H/Fist` intervals and `meleeHitPermille`), the restriction of symmetrical pairs 1-on--1 ( `N vs M` group, one-way hunting, `Npc::farAttackers`, BFS stop components) is removed added the step of close combat to 18 m with a check of `rayStatic`/`landRay` / slope, expanded the list of direct battle runes from 2 to 15,  `far-strikes` format translated to v3 with v2 reading and fixed hidden SIGSEGV in `Npc::collosionCenter()` when loading the archer before initializing the target body. Couple measurement of 18 pairs (`OFF` vs `ON`, 12 from the distance) wall time `18,45 → 10,21 с` (**1,8–2,1×**),  `far_combat_ms` `1577,3 → 635,3 мс` (**−2,48×**), 140 strokes `4,55 мс` (`0,0126 мс/шаг`);  1v1 + v3 reload, 2v1 archer + near + v3 reload, 2v1 hand-to-hand, one-sided wolf and rune hunting `SPL_CONCUSSIONBOLT` ([more](../reports/engine/2026-11-27-mass-far-sim/far-fight.md#pilot-reconnaissance-30-november-2026-far-strikes-v3)).
- 2026-11-30 — Unified Damage Path and Declarative Admission of Runes for Autobattle (`JIVAT_FAR_FIGHT=1`): `Npc::takeDamage` and `Npc::applyFarCombatHit` share `evaluateCombatHit`, `computeNonlethalHit`, `emitCombatDamagePerc` and `dispatchModCombatHit` (`ModKit` `damage.calculate` + `modkit:combat_hit`), `Npc::commitSpell` and `Npc::commitFarSpellCast` share `ModKit` `spell.cast` (`cancel`/`damageScale`/`bonusDamage`), a the manual rune list in `worldobjects_farfight.cpp` is replaced by the declarative `GameRules::directRuneManaCost` on `stockSpellAdmissions`, `stockSpellCasts`, `SpellRecord`, `hasScriptedMagicState` and `VisualFx`. Fixed to `gothic-modkit-phase4-contract` on live `NEWWORLD.ZEN` (`ember_combat`: `Ember Blade` `700 → 680 °`, `spell.cast` `1,2× + 5`, admission 15 direct and abandon 22 complex spells) and tested by runs `far-fight.bench`, `runes-expanded.bench` and `group-2v1.bench` ([more](../reports/engine/2026-11-27-mass-far-sim/far-fight.md#unified-damage-path-and-declarative-rune-admission-30-november-2026)).
- 2026-11-30 — Long-distance walking (`JIVAT_SOCIETY_WALK=1/2/3`): global `walkWorldDeadline` replaced by -NPC `walkWorldEnds`, `std::unique_ptr<NpcWalkCursor>` is built into `Npc` as `std::optional<NpcWalkCursor>`, `NpcWalkCursor::Capacity` raised `8 → 32` (radius `150 → 240 см` roll-back `150 см` on steep slopes) with O(1) incremental `advanceCache`,  `tickNpcs` cycle is translated into `walkIntervalMask`/`walkFrozenMask` (`std::popcount`, monotonous `walkFrozenMask` removal when coming out of the freeze) removed incompatibility with standing NPC (`persistentSociety` + `SOCIETY_WALK=3` + `FAR_FIGHT=1` work together). Tested by `gothic-physics-contract`, full byte parity `society-walk-handoff.bench` (`WALK=0/2/3`: `npc-day.csv`, `npc-day-events.csv`, `world.json`, `session-walk-mid.sav`, `session-walk-turned.sav` — 0 differences; passage coverage increased by `1170 → 1238 / 1725` = **71,8%** and `1588 → 1656 / 2360` = **70,2%**), all three pilots (`sleeping=21`, `slots_skipped=20207`, `far_fighters=2`/`far_strikes=6`), the 1 500 clones (2 553 NPC,  `world.json` bypass installed by `d_simp_ms`: `882,2 → 854,0 → 792,1 мс`, **−10,2%**) and platform island on Ryzen (`835` checks, `900` frames, `failures=[]`) ([more](../reports/engine/2026-11-27-mass-far-sim/next-step.md#long-distance-walk-finishing-30-november-2026)).
- 2026-11-30 — Enable long-distance car combat and long-distance walking by default (user decision): `JIVAT_FAR_FIGHT` is enabled by default ( `=0`, not automatically active in `JIVAT_NPC_SIM_TIER=full`, `JIVAT_STREAMING=0` or `JIVAT_NPC_SIMPLE_MOVE=0`), `JIVAT_SOCIETY_WALK` by default `3` (`=0` turns off `=1`/`=2` retained, early `prepareSocietyWalk` output in `Mode::Full` / `SIMPLE_MOVE=0`). Checked: `gothic-physics-contract`, `gothic-modkit-phase4-contract` (live `NEWWORLD.ZEN`), local default/control runs `far-fight` and `society-walk-handoff` (`auto` incl `=0` and `full` off, byte match) three Linux Vulkan benches on Ryzen (`far-fight` 25 s `far_fighters=2/far_strikes=10`, `society-walk-handoff` 11 s `slots_skipped=1588`, `melee-far` 195 s) and full 24 hour  `npc-day-parity` on `dev-ubuntu` (`default-on` vs. `FAR_FIGHT=0 SOCIETY_WALK=0`: **100,00%** strict parity `npc-day-parity.tolerances.json`, byte the same `npc-day.csv` `5bde7fe40994a0e5`  `npc-day-events.csv` `94489e619314a0e2` and 304 028 markings 12 262 event, `society_walk_steps=347 483`, `society_walk_slots_skipped=247 306`, `deaths=0`).
- 2026-11-30 — Autonomous interregional travel of residents and O(log M) border in `ResidentDistrict`:  [`residentdistrict_internal.h`](../Jivat/common/world/residentdistrict_internal.h) and [`residentdistrict_travel.cpp`](../Jivat/common/world/residentdistrict_travel.cpp) (`residentdistrict.cpp` abbreviated as ~550 strings) added the list of adjoining `linksFrom` (O((V+E) log V) Dijkstra) four O(log M) min index (`borderDue`, `transitDue`, `returnDue`, `migrationDue`), non-blocking work with `bgWave` and `retiredPreps`,  `PrepPool` protection with a spread of delayed deadlines  v2 `link_topology` (`ring`/`grid`) and `migrations`,  `society migrate` command and v7 (area save with reading v1–v6). Verified by `gothic-society-core-contract`, exact parity of continuous run against save/load v7 on 3 regions (`auto_departures=148, migrations=30, auto_returns=2, in_transit=2, border_ns=15,5–18,1 мкс`) and the **10k → 100k → 1M** (5/50/500 regions ring `rate=0.005`, teacher + 7 shifting `23:00:20`):  1 000 500 residents of `border_ns = 0,0665 мс` (`total_border_ns = 40,1 мс`  1 650 frames = **24,3 μx/frame**), `state_bytes = 196,3 Б/жит.`, peak RSS 2,46 GiB ([note and measurement](../reports/engine/2026-11-27-mass-far-sim/auto-migration.md)).
- 2026-11-30 — Docking `ResidentDistrict` with game simulation (inventory, furniture armor/`FP_*`,  **v8**)long-range fights and saves: [`residentdistrict_combat.cpp`](../Jivat/common/world/residentdistrict_combat.cpp) (`residentdistrict.cpp` shortened to 1735 lines). Implemented: (1) sparse inventory delta (`ActiveBody::baseItems` + `ResidentOverride::inventoryDelta`, `0 Б` for intact, `society item`); (2)  `Interactive` (`World::availableMob` + `setInteraction(mob, true)`) and `FpLock` (`findFreePoint` + `attachToPoint`) with materialization with explicit release on dematerialization; (3) integration of `Society::Combat::Encounters` (`hits_v3`, `society fight`) with two-way transmission of `Far ↔ Live` (`ZS_ATTACK`), synchronization of deaths in `Society::syncActor` and saving in checkpoint v8 (v1–v7);  `World::societyVisibilityBlocker` `view.visible` test was issued earlier `mustUpdateAnimation`. Verified: Inventory persistence through dematerialization and save/loading v8 (1-in-1, `overrides=1` from 16); furniture armor/`FP_*` (`reservations_bound: 5 → 7` after care/return cycle); 100% precise save/download parity v8 in the middle of a lethal battle (`combat_events=58`, `hp=203 / 0`, `DEAD`, 0 bodies); complete `Far → Live → Far` (`far_to_live_combats=1`, both in `ZS_ATTACK`, `live_to_far_combats=1`, completion of off-screen); 100 simultaneous off-screen combats without bodies (`7344` events, `89` allowed for 60 s, `max_combat_ns = 0,169 мс`, tick `4,1 мкс`) ([note and measurement](../reports/engine/2026-11-27-mass-far-sim/district-game-bridge.md)).
- 2026-11-30 — Autonomous permanent possession of calm standing and sitting NPC beyond 60 m (`JIVAT_FAR_IDLE`, default on)  [`worldobjects_faridle.cpp`](../Jivat/common/world/worldobjects_faridle.cpp) module with deterministic tracker `WorldObjects::FarIdleState` ( `creationSeq` indexing, spatial cells 64 m, is rendered  `deadlines`/`routineDeadlines`), the predicate `World::persistentIdleEnabled()`,  `Npc::trySocietyEarlyTick(true)` self-admission with early screening and `currentRoutine()` + `mobGestureDue()`, awakening in `removeNpc`/`~World`/`load`/`save`/`setDayTime`/start `SocietyProjection` and `far_idle_*` counters in `NpcSimTiers::Stats`. Verified: Mac `society-walk-handoff` (with `JIVAT_SOCIETY_POSE_TRACE=1`, saving in the middle of sleep and turning the)camera, `scale1500` (2 553 NPC), `settled_far` (2 053 NPC, `steady_skipped=38 900`) and 30-minute `npcday` (**100% bit-parity**, wall `13 227 → 12 681 мс` **−4,1%**, `Npc::tick` `5 674 → 5 218 мс` **−8,0%**, `far_idle_sleeping=109`, `far_idle_skipped=396 560`), compatibility with explicit `JIVAT_SOCIETY_WORLD` (`PILOT_GROUP=32 PILOT_WIDE=1 PILOT_EARLY=1`, `far_idle_sleeps=0`),  24 h `npc-day-parity` on `dev-ubuntu` (**100,00% byte-parity**: `npc-day.csv` `5bde7fe40994a0e5`, `npc-day-events.csv` `94489e619314a902`, shot by **16,89 million** NPC-tics: `full` −13,4%, `simplified` −7,4%) and Linux Vulkan benches on Ryzen (`society-walk-handoff` 15 s `far_idle_skipped=4 647`, `far-fight` 16 s, `Worst events: none`) ([note and measurement](../reports/engine/2026-11-27-mass-far-sim/far-idle.md)).
- 2026-11-30 — Long-distance monster sleep beyond 60 m (`JIVAT_FAR_MONSTER`, default on top of `JIVAT_FAR_IDLE`):  `GameRules::monsterRoutineWindowEnd` interlayer method (implementation in `GameScript` over `nativeRoutinePhases` and `monsterRoutineWindows`, safe for mods, excludes `GIL_Stoneguardian` and `GIL_DRAGON`), admission `Npc::tryFarMonsterSleep` for `ZS_MM_RTN_ROAM`/`WUSEL`/`REST`/`EATGROUND`/`SLEEP`/`ORCSIT`, sleep in `WorldObjects::FarIdleState` without step-by-step `deadlines` records ( `routineDeadlines` + 64 m only pause in the `canPauseDistantPose(0)` posture with VFX, O(1) – `loopNextTime` phase alignment upon)awakening, awakening in `Npc::perceptionProcess` before `invokeState` and counter `far_monster_sleeping`. Verified: Mac `tower` (`Npc::tick` `1,70 → 1,17 мс/шаг` **−31,1%**, `far_combat` **−55,3%**, `491` Sleeping Monster) `npcday 30 5` (wall `16,63 → 13,04 с` **−21,6%**, `Npc::tick` **−45,4%**, `Simplified` **−51,9%**, `506` of sleeping monsters `FAR_MONSTER=0` bit by = `main`, `tolerances-6c.json` pass), full 24 h `npc-day-parity` on `dev-ubuntu` (wall `515,9 → 375,7 с` **−27,2%**, `Npc::tick` `212,2 → 111,6 с` **−47,4%**, `Simplified` **−56,3%**, tics taken with **88,7 million**; all 98 260 marks of non-heroic people **100,00% bitwise**, `same ZS = 100,00%`, `same HP/inventory = 100,00%`, `stationary pos p95 = 0,2875 м`, `deaths = 0`, expected shift of 4 hour restart  `p95 = 29,0` game monsters with ≈ 2,0 real c) and Linux Vulkan benches on Ryzen (`society-walk-handoff` 17 s `far_monster_sleeping=272`, `far_idle_skipped=34 047`, `far-fight` 25 s, `Worst events: none`) ([note and measurement](../reports/engine/2026-11-27-mass-far-sim/far-monster.md)).
- 2026-12-15 — **Phase 1 (`society-core` S6-a):** implemented [`social.h`](../Jivat/common/society/social.h) / [`social.cpp`](../Jivat/common/society/social.cpp), [`data/society/social_config.json`](../data/society/social_config.json), Journal v7 (`13..24`), checkpoint v4, `--trace <npc>` in `gothic-society-day`, `scripts/society_day_report.py` v7/`--days`, and standalone contract [`gothic-society-social-contract`](../Jivat/tests/society_social_contract.cpp) (all checks pass, including compact sizes `RelationSlot=12B`/`BeliefSlot=16B`/`Task=32B`/`Pending=12B`, equal simulation, tiered relation caps & eviction protection, `Traveler` v2 4-belief migration, dynamic prices & merchant `aff <= -50` hard refusal, paired `Approach -> 2-option Respond -> PairedActivity` & `JoinChat`, personality-gated `Steal`, `Hero -> Diego -> Lester` `Patch` task chain, and bit-for-bit v4 checkpoint replay). Verified on Mac: `gothic-placeindex-contract` pass, `society-sim` `test_vector.py` 2/2 pass, `scripts/tests/test_society_day_report.py` + `scripts/check.py run` 90/90 pass, `debt.py` + `engine_layers.py --strict` 0 issues; `gothic-society-core-contract` legacy checks (routine, needs, decisions, protected parity, snapshots, speed 29.82 ms/day median) pass (1 pre-existing `native-base-v3` monastery room-owner check noted). Clean 1053-NPC `NEWWORLD.ZEN` (`social_config.json`, 347 active human deciders, 34 `DutyGroup`s): 7 days in `1.93 s` (`275 ms/day`, Day 7 `211 ms`), 30 days in `5.61 s` (`186.9 ms/day`, Day 30 `142 ms`, 1.52M events: 12 915 paired chats, 3 682 group joins, 23 315 acc / 5 491 dec, 6 447 gossips, 16 269 trades, 5 333 helps, 1 012 conflicts / 2 832 amends, 1 481 shift handoffs / 2 562 shift payouts, 482 steals / 302 caught); 7-day `society_day_report.py` passed 42/51 guard rails (`out_of_mask=0`, `over_capacity=0`, `p95 changes=3`, `a day <= 0.46 s`, all 7 medians `0.0 h`, all 7 sensitivities & trait checks pass).

- 2026-12-25 — S6-a review added transfer and delivery checks, meal charging on arrival, deferred rewards, district traveler persistence, configured roles and Journal v8 mask checks. C++ CI runs the standalone social contract.
- 2026-12-26 — [#2548](https://github.com/kaifaty/GothicAI/issues/2548): the sleepers of `FarIdleState` and `SocietyProjection` share a flat grid (`InterestCells`), where a wake takes constant time and the box of a chunk is made exact again after a sleeper leaves. `ResidentDistrict::tick` goes through a ready list of the regions around the hero (`NearRegions`) in the same order as before. The lists of a tick keep their memory. Checked by `gothic-interest-cells-contract`; not measured in the game.
- 2026-12-26 — [#2413](https://github.com/kaifaty/GothicAI/issues/2413): `startTravelInternal` finds the route before it touches the previous journey. A refused order used to take the border event of a resident on its way and the return of one who was waiting. An accepted order also frees the place in the migration stream that had sent the resident. The journeys are written and read by `saveTravel`/`loadTravel`, and a district can be built without a world (`WorldTemplate::parse`), so `gothic-district-travel-contract` needs no game files.
- 2026-12-26 — [#2415](https://github.com/kaifaty/GothicAI/issues/2415): items are given to and taken from a resident by one rule with a body and without one: taking stops at nothing left. A resident without a body has a stock nobody can count, so its correction is a shift and a floor (`ItemCorrection`, `max(first + delta, atLeast)`). The sum alone let a shortage eat the next delivery. The area save is v12, v10 and v11 are read with a floor of 0. Checked by `gothic-inventory-lazy-contract`; not run in the game.
- 2026-12-26 — [#2416](https://github.com/kaifaty/GothicAI/issues/2416): after a jump of the clock the borders used to be worked off at the moment of waking, so each further leg of a journey began only then: 160 s were enough for a resident to stand at the border instead of in the next region. Now `replayTravel` goes through the events in between. The 600 s limit counts from the last tick, not from the last tick with work, so a save does not change which way a jump takes. `gothic-district-travel-contract` compares the full state with the ticking clock. For three streams of about a visitor a minute it counted 7 departures by the ticks against 3 by a jump of 599 or 600 s and 0 by 601 s, 46 against 0 in an hour, 51 against 0 from 21:00 to 07:00. A night of 20,000 residents in 100 regions with 985 away took 1.7 ms on an M1 Pro. Not run in the game.
- 2026-12-26 — [#2417](https://github.com/kaifaty/GothicAI/issues/2417): a far fight used to start for any two residents: those far apart, also of two regions or on foot, were put 2 m from each other, and the fighter was the actor of the same instance found in the world, with its wounds and its weapon. Now `startEncounter` checks the meeting, and `makeFighter` makes the fighter from the resident itself, outside the world, for the time of the start. `society fight` obeys the check, the former behaviour needs `training`. `gothic-inventory-lazy-contract`: ten pairs of weapons and wounds start byte for byte the same fight without bodies and with them, 24 fights end alike with a save at every second. Nothing in the game starts such a fight by itself yet. Not run in the game.

- 2026-12-26 — S6-a weekly check on `NEWWORLD.ZEN` export `619272e5b09c4afd` (1,053 NPCs, seed 1, seven days). The social preset passed 51/51 checks after shift relief, fallback activities and teacher changes. Compare with `scripts/society_day_report.py --world WORLD --config data/society/social_config.json --tool TOOL --out OUT --seed 1 --days 7 --check`. The thresholds are unchanged. Long-term economic viability is a separate measurement.

### Society Lab 1.5a · 2026-12-26 · [#2638](https://github.com/kaifaty/GothicAI/issues/2638)

Khorinis export `619272e5b09c4afd`, teacher, seed 1, 347 participants. The earlier runs in [#2636](https://github.com/kaifaty/GothicAI/issues/2636) predate [#2670](https://github.com/kaifaty/GothicAI/pull/2670). That change restricted chat partners to eligible awake residents and removed duplicate shift income and pay for gathering. These changes affect decisions, cash flows and subsequent encounters even at the same seed. The default seven-day journal matches #2670 byte for byte.

| Day 365 | Earlier default | Current default | Earlier strict | Current strict |
| --- | ---: | ---: | ---: | ---: |
| Treasury | -1,222,261 | -1,245,875 | 0 | 0 |
| Paid shifts | 56,060 | 56,495 | 389 | 397 |
| Goods delivered | 73,025 | 75,943 | 807 | 817 |
| Meals purchased | 35,963 | 35,884 | 1,430 | 1,428 |
| Empty shops | 0 | 0 | 18 | 18 |
| Residents without rations | 169 | 152 | 337 | 336 |
| Foraging starts | 41,493 | 39,276 | 371,671 | 378,503 |

Weekly full and summary runs agreed on events, decisions, paired chats, all three trades, paid shifts and gathering starts. Default recorded 276,429 events and 42,318 decisions, strict 272,715 and 42,493. Both annual runs wrote 14 snapshots without journals.

Strict money stayed at 22,030 throughout the daily checks. The treasury first reached zero on day 3. Paid shifts stopped at 397 by day 7. All 18 shops were empty on days 30 and 365. The initial 432 portions plus 817 deliveries of two portions covered 1,428 meals and 318 two-portion purchases. The year ended with 1,876 goods and 11 personal rations. Only three people were at critical hunger at the final sample, but gathering remains unlimited. This baseline does not establish sustainable production.

### Society Lab 1.5b · 2026-12-27 · [#2639](https://github.com/kaifaty/GothicAI/issues/2639)

Both 365-day runs reproduced the 1.5a summary files byte for byte with the same world, teacher and seed. Both partitions sum to the world balances and flows. The eight-resident contract checks a known meal, an uncovered interval and daily reconciliation with a depleted treasury.

| Strict day | Gold | Treasury | Shop portions | Goods | Delivered | Empty wallets | Poor 7d | Gini | Critical person-hours that day |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 7 | 22,030 | 0 | 11 | 608 | 522 | 10 | 0 | 0.477 | 26.83 |
| 30 | 22,030 | 0 | 0 | 1,223 | 622 | 11 | 11 | 0.514 | 30.83 |
| 365 | 22,030 | 0 | 0 | 1,876 | 817 | 68 | 59 | 0.725 | 37.50 |

- **Cash.** Shifts consumed 6,766 coins and other work 3,234. Merchant surplus taxes returned zero. Another 56,449 shifts and 33,199 work payments went unfunded. The salaried held 7,619 coins, producers 6,656, citizens 4,911, outlaws 2,467 and the 18 shops only 377. The city held 12,159 across 161 residents. The 10th, 50th and 90th percentiles were 0, 20 and 149.
- **Supply.** Of 71 initial goods plus 8,541 made, 5,919 wore out and 817 sold. Producers held 1,081 of the remaining 1,876. Shops received 432 initial portions and 1,634 from deliveries, sold 1,428 meals and 636 bulk portions, and lost two to spoilage. Of 965,232 decisions with goods and no anchor, 189,270 had no shop candidate. Insufficient shop cash blocked 661,510 candidate purchases. Only 4,266 sale options entered menus. Merchant discovery also varies by district. The bounded search can miss traders. In `NW_FARM4`, 46,450 of 49,788 such decisions had no merchant candidate and no goods sold.
- **Staffing and hunger.** Of 648,240 required post-hours, 216,080 lacked scheduled staff. Actual coverage was 310,854 hours (48.0%) in strict mode and 312,418 hours (48.2%) by default. Critical hunger totalled 10,808 person-hours versus 3,376 by default. On strict day 365 the most affected resident spent 7 h 50 min at critical hunger.

### Society Lab 1.5c · 2026-12-27 · [#2640](https://github.com/kaifaty/GothicAI/issues/2640)

Same Khorinis export, teacher, seed 1 and 347 participants as 1.5b. Use the strict command above with `--summary-only --flows`. The unmodified default summary matched 1.5b byte for byte. All 365 strict daily reconciliations preserved 22,030 coins including the treasury. Differences of cumulative world rows below cover 30 days each except the last 35. Sales tax is included in receipts. The last three columns are closing balances or counts.

| Through day | Receipts | Sales tax | Shifts | Other work | Treasury | Empty wallets | Poor 7d |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 30 | 113240 | 8294 | 82898 | 33413 | 6929 | 12 | 7 |
| 60 | 114711 | 9240 | 82815 | 31749 | 7076 | 8 | 8 |
| 90 | 114569 | 9406 | 82492 | 32012 | 7141 | 14 | 8 |
| 120 | 115465 | 10182 | 82296 | 33246 | 7064 | 11 | 9 |
| 150 | 115507 | 10530 | 82156 | 33234 | 7181 | 10 | 10 |
| 180 | 115402 | 10576 | 82182 | 33234 | 7167 | 8 | 8 |
| 210 | 115411 | 10522 | 82131 | 33260 | 7187 | 12 | 4 |
| 240 | 114467 | 10467 | 81961 | 32297 | 7396 | 14 | 6 |
| 270 | 114932 | 10640 | 81978 | 32971 | 7379 | 13 | 8 |
| 300 | 115051 | 10527 | 82020 | 33145 | 7265 | 15 | 7 |
| 330 | 115022 | 10725 | 81942 | 32967 | 7378 | 10 | 7 |
| 365 | 133286 | 12457 | 95726 | 37573 | 7365 | 11 | 9 |

**Why payroll stopped.** Buying two portions for 16 to sell for 12 separately or 8 together drained shops. The old 20% charge on shop cash above 500 collected zero. Only 397 shifts cleared and 56,449 failed. With revised bids and credit but only the sales levy (hold `replenish` false), 4,002 shifts failed by day 30 and 53,129 by day 365. The treasury closed at 3 and 8 respectively, with 70 and 191 persistently poor residents. Sales returned only 60,121 that year.

**Funding and risk.** Both levies paid all 4,725 shifts through day 30 and 56,834 through day 365 (0% missed throughout). Daily treasury closes stayed at or above 6,405. Of 1,397,063 collected, 1,273,497 came from the daily balance charge. This high rate recycles wages and limits savings. It is an experimental policy. Persistent poverty peaked at 13/347 and closed at 9/347 (2.59%). With both levies but `canLend` always false, all 56,146 shifts cleared and poverty peaked at 17, closing at 8. Lending reduced the peak on this seed only. Of 23,390 advanced, 22,640 returned and 750 remained at risk after 23,456 late loan-days.

**Distribution.** Versus 1.5b, closing cash for 18 shops rose from 377 to 2,673. Producers went from 6,656 to 3,361, salaried residents from 7,619 to 5,891, citizens from 4,911 to 1,666 and outlaws from 2,467 to 1,074. Gini fell from 0.725 to 0.546 with percentiles 4, 23 and 86. Persistent poverty fell from 20 to 5 in NW_CITY, 9 to 2 in NW_BIGFARM and 3 to zero in NW_MONASTERY.

**One delivery and shop 13.** At base prices a bid of 6 leaves 12 − 2 − 6 = 4 on two meals or 8 − 1 − 6 = 1 on a bulk sale. Empty shelves raise rounded bulk price to 10 and the bid cap to 7. At 24 portions orders stop. Travel takes time with zero cash freight and commission for now (#2641, #2768). Losing one portion can turn a delivery into a loss even before freight. In month one, 24 + 809 × 2 − 662 meals − 960 bulk portions − 1 spoiled = 19 portions. Cash was 120 + 8,329 sales − 4,878 procurement − 1,142 sales tax − 1,727 daily tax − 505 personal food − 40 lent + 20 repaid = 177. Across all shops annual sales reached 907,478 against procurement of 499,746. Deliveries rose from 817 to 81,865, yet 177 portions spoiled and six shops closed the year empty.

### Society Lab 1.5d · 2026-12-27 · [#2641](https://github.com/kaifaty/GothicAI/issues/2641)

Khorinis export `619272e5b09c4afd`, teacher seed 1, 347 participants, 18 shops. Compare the 1.5c strict run with the same command and `--flows` on 1.5d. Day 30 is a snapshot from each 365-day run. Amounts are cumulative except closing stocks and empty shop counts. Bulk is in portions.

| Issue | Day | New portions | Meals | Bulk | Spoiled | Stock | Empty | Critical person-hours | Gathering starts share |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| #2640 | 30 | 10438 | 5773 | 5042 | 1 | 54 | 6 | 705.67 | 57.11% |
| #2641 | 30 | 15418 | 5744 | 9896 | 107 | 103 | 7 | 2595.33 | 49.21% |
| #2640 | 365 | 163730 | 83265 | 80602 | 177 | 118 | 6 | 8448.17 | 52.49% |
| #2641 | 365 | 207224 | 75355 | 130682 | 1486 | 133 | 5 | 30307.83 | 48.19% |

**Ledger.** On day 365, 128,866 harvested lots minus 25,180 spoiled and 103,612 delivered left 74 in transit or storage. The 584 other deliveries yielded no meals. Shops reconciled to 432 + 207,224 − 75,355 − 130,682 − 1,486 = 133 portions. The synthetic contract isolates one batch. At full shops the first hour yields a single buffered field lot and the next hour yields none. An empty buyer raises the bid, but 29 minutes still produces nothing. The next 30-minute block yields a lot. Delivery to an empty inn adds two portions, the inn refuses a tool and a meal leaves one portion. Freight above the bid costs one coin, so a delivered base-price bulk sale nets 8 − 6 − 1 tax − 1 freight = 0.

**Bottlenecks.** Storage or weak demand blocked 59,766 work blocks and short work blocked 33,464. Of 1,163,157 sale decisions, 67,111 had no local shop candidate. Wider search added 9,546 offers. No candidate path was disconnected, but 5,445,660 supplier candidates exceeded the travel budget including the approach. Shops lacked cash on 447,374 candidate checks. These counts include retries. On arrival 31,534 deliveries failed. Successful carriers received 53,325 freight coins within 683,891 total receipts. Production, travel, merchant capacity and purchasing power can each constrain supply.

**Gathering.** The comparable proxy divides gathering starts by starts plus purchased meals and personal rations eaten. The control did not record actual gathered portions. In 1.5d, replacing starts with completed portions plus partial seconds divided by 1,800 gives 48.11% of directly recorded consumption at day 30 and 46.97% at day 365. An intermediate two-hour, all-or-nothing draw lost much of the work to interruptions (158,645 critical person-hours). The final run used 30-minute portions and proportional credit. Of 184,226 draws, 171,261 completed. Another 6,145 attempts lost a race on arrival. The contract checks a one-portion point, a second resident eating elsewhere, a half-finished harvest crossing regions and reopening after one hour without intervention.

**Historical hunger.** The original strict seven-day journal recorded 4.419 h for NPC 485, the only one of 2,429 person-days above four hours. The journal integrates threshold crossings. #2670 changed the trajectory (389 versus 397 paid shifts by day 7). The #2639 five-minute samples instead peak at 16,200 seconds on day 3 in week one. Rechecking its day 365 world row gives 28,200 seconds (94 samples, 7 h 50 min) for the worst individual and 135,000 seconds across residents. The new day 365 maximum is 14,400 seconds.

**Limits.** All daily ledgers balanced at 22,030 coins. All 55,568 shifts cleared, leaving 8,048 in the treasury. Persistent poverty rose from 9 to 39 of 347, above the 5% goal, despite just 17 empty wallets at year end. This single seed shows a distribution problem even with greater total food deliveries. Private income and collective reserves remain open in #2770 and #2772. The default annual summary matched 1.5c byte for byte.

### Society Lab 1.5e · 2026-12-27 · [#2642](https://github.com/kaifaty/GothicAI/issues/2642)

All seven [presets](#synthetic-worlds) completed three strict teacher days with daily flow reconciliation at seed 41. The region loaded 1,024 residents. All 30 residents were critically hungry at the end of day three in the scarcity control. For seeds 1, 41 and 73 we generated each pair twice and compared all inputs, summaries and flow CSVs byte for byte. All repeats matched. Both variants started with 900 coins outside the treasury, 120 rations, 30 nonfood goods and zero shop portions.

| Seed | Assigned deliveries | Assigned shop portions at close | Critically hungry, assigned | Critically hungry, free |
|---:|---:|---:|---:|---:|
| 1 | 134 | 40 | 0 | 26 |
| 41 | 146 | 31 | 0 | 26 |
| 73 | 145 | 32 | 0 | 26 |

The free group had 30 citizens, no shifts and no deliveries. At seed 41 all 84 harvested lots spoiled. Before #2768 only delivery to a shop turned cargo into edible portions. A resident cannot yet open a shop or eat that cargo directly. This is a missing action for #2773. The short run cannot establish whether a village with those options can organize itself.

### Society Lab 1.5h · 2026-12-27 · [#2768](https://github.com/kaifaty/GothicAI/issues/2768)

For each seed (1, 41, 73), run `python3 scripts/society_worldgen.py --pair --gold 8 --seed SEED --out DIR`. Reuse the free world, cards and config with the same teacher seed and `--days 30 --summary-only --flows`. Start with both trade switches off. For shop runs set `merchant_ids` to `["R_00029"]`, enabling only consignment in the broker run. For direct exchange enable only direct trade with no shop. Each resident starts with eight coins, four rations and one tool. Only the contract forces a completely empty till.

Totals across three runs per mode. Stocks and outstanding advances (coin loans less repayments) are closing balances. Critical counts are per seed in order.

| Mode | Bulk purchases / demand rows | Filled | Resident coins | Treasury | Rations / shop portions / goods | Advances | Critical out of 30 |
|---|---:|---:|---:|---:|---:|---:|---|
| No outlet | 0 / 111516 | 0% | 720 | 30000 | 0 / 0 / 0 | 80 | 27, 26, 26 |
| Shop | 16 / 115601 | 0.014% | 628 | 30092 | 0 / 22 / 0 | 210 | 27, 27, 29 |
| Shop with commission | 146 / 108423 | 0.135% | 168 | 30552 | 0 / 61 / 2 | 300 | 26, 27, 26 |
| Direct | 2612 / 85490 | 3.055% | 720 | 30000 | 27 / 0 / 0 | 330 | 12, 5, 3 |

All 12 daily ledgers reconciled to 10,240 coins each. Goods, rations, shop portions and transfers balanced. Brokers sold 20 of 28 deposits, collected 40 coins before tax and returned eight lots. Direct trades included 157 tool swaps. Commission unlocked deliveries but food remained on shelves while residents ran short of cash. Direct exchange reduced critical hunger at day 30 in every pair. Three seeds and an endpoint count cannot establish long-term stability.

### Society Lab 1.5i · 2026-12-27 · [#2769](https://github.com/kaifaty/GothicAI/issues/2769)

Run `python3 scripts/society_worldgen.py --pair --seed SEED --out DIR` with seeds 1, 41 and 73. For each assigned and free village change only `social.economic_memory` between false and true. Use the same teacher seed with `--days 30 --summary-only --flows`. Each village starts with 30 residents. All 12 runs balanced at 10,900 coins on every daily sample.

| Seed | Assigned critical, off → on | Assigned deliveries, off → on | Free critical, off → on |
|---:|---:|---:|---:|
| 1 | 0 → 4 | 858 → 320 | 8 → 4 |
| 41 | 1 → 2 | 772 → 282 | 9 → 8 |
| 73 | 3 → 4 | 804 → 305 | 5 → 8 |

These are endpoint hunger counts. The switch changes information, production incentives and planning together. Fewer deliveries and worse hunger in all three assigned villages argue for keeping the policy opt-in. The free group has no shops and saw mixed outcomes.

The social contract compares teacher scores on controlled alternatives. With reserves, routine beats another pack. Without reserves, work outranks buying. With eight coins, a ten-coin obligation and 12.5 coins expected before settlement, buying outranks work. After a missed settlement, selling outranks work even when payday coincides with the next collection. Debts are collected first. A false shortage at another waypoint raises its sale score only after gossip reaches the listener. Visiting the stocked shop removes the premium. The contract also checks a delegated job, missed wages, expiry and v7 save/load.

**Memory.** A diagnostic build counted the belief vector at day 30 and reproduced every summary and flow CSV. Both modes allocated 32 buckets of 132 bytes for 30 residents (140.8 bytes per resident excluding allocator metadata). The assigned villages used 126, 130 and 102 existing 16-byte slots for economic entries, including corrections and entries awaiting lazy expiry. No extra persistent allocation per resident was needed in these runs. In a sparse world the first report can allocate a bucket.

**Time.** Compare all six assigned cases in a single quiet reservation. Alternate order across seeds (off first for 1 and 73). Divide elapsed process time including startup and CSV output by 900 NPC-days. Decision totals changed from 30,328 to 25,704, 32,353 to 28,015 and 26,025 to 25,124. This measures the full simulation with different behavior and cannot isolate a single memory access. See [the paired measurements](https://github.com/kaifaty/GothicAI/pull/2824) for timings.

### Society Lab 1.5j · 2026-12-27 · [#2770](https://github.com/kaifaty/GothicAI/issues/2770)

Repeat the 1.5i pairs with economic memory off, 30 people and 30 days. For each village read `skills.json` into `skills`. Set `social[k + "_skill"] = {i: row[k] for i, row in skills.items()}` for `k` in `("farming", "trade")` in both configs. Toggle only `social.private_hiring`. Use the same seed for generation and the teacher. Each pair below shows off → on. Public pay sums shift and work pay. Sales are gross ordinary supplier receipts. Contract pay is separate. Hunger hours sum daily critical person-seconds divided by 3,600.

| Seed and roles | Public pay | Sales | Completed / signed | Contract pay | Learned | Critical at day 30 | Hunger hours |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 assigned | 2127 → 2146 | 5693 → 5767 | 23 / 102 | 132 | 4 | 0 → 0 | 480 → 301 |
| 41 assigned | 2168 → 2130 | 5165 → 5209 | 20 / 90 | 115 | 2 | 1 → 4 | 545 → 913 |
| 73 assigned | 2172 → 2156 | 5459 → 5096 | 22 / 78 | 133 | 5 | 3 → 1 | 635 → 835 |
| 1 free | 0 → 0 | 0 → 2540 | 8 / 26 | 47 | 2 | 8 → 11 | 2949 → 4671 |
| 41 free | 0 → 0 | 0 → 2810 | 6 / 28 | 33 | 1 | 9 → 6 | 3855 → 3098 |
| 73 free | 0 → 0 | 0 → 2442 | 3 / 29 | 18 | 0 | 5 → 3 | 2282 → 4421 |

All daily balances held at 10,900 coins. Each free village opened one shop. Public posts accumulated zero vacant seconds in assigned villages. Free villages had no required posts. No one quit or took payment in kind in these runs. The social contract exercises those cases separately, including loyalty, courage and experience at the same missed payday, expired terms, full shelves limiting speculative output, and a field session spanning relief.

Of 353 accepted jobs, 82 paid out, 270 lapsed and one remained open. Cumulative hunger rose in four pairs, even where the final count fell. Keep hiring opt-in. The experiment combines career changes and hiring, so it cannot isolate the effect of a new retailer or explain each lapse.

### Society Lab 1.5k · 2026-12-27 · [#2771](https://github.com/kaifaty/GothicAI/issues/2771)

Generate `python3 scripts/society_worldgen.py --pair --seed SEED --out DIR` for seeds 1, 41 and 73. For each assigned and free village compare two copies of its config differing only in `social.households` (false → true). Leave private hiring and economic memory off. Run the teacher with the same seed and `--days 30 --summary-only --flows`. Each control starts with exactly the same 30 residents, wallets, food and equipment as its treatment. On each daily sample personal gold plus shared gold plus treasury equaled 10,900.

| Seed and roles | Critical person-hours off → on | Critical residents at day 30 off → on | Members | Unpaid harvests | Shared portions issued | With access / empty wallets |
|---|---:|---:|---:|---:|---:|---:|
| 1 assigned | 480 → 329 | 0 → 0 | 24 | 93 | 352 | 5 / 5 |
| 41 assigned | 545 → 432 | 1 → 0 | 22 | 119 | 394 | 6 / 7 |
| 73 assigned | 635 → 284 | 3 → 0 | 22 | 83 | 337 | 5 / 7 |
| 1 free | 2949 → 4115 | 8 → 6 | 22 | 161 | 393 | 4 / 5 |
| 41 free | 3855 → 3622 | 9 → 8 | 26 | 217 | 518 | 4 / 4 |
| 73 free | 2282 → 3764 | 5 → 4 | 24 | 224 | 525 | 2 / 2 |

Sum daily world `critical_person_sec` and divide by 3,600. The last four columns use households on. Membership and access are final counts. Work and issues from the pool are cumulative, including distributions on separation. Across the six runs 897 unpaid harvests supplied 1,794 portions. The contract test separately exhausts payroll without taxable surplus, verifies support after a guard quits, races two requests for the last portion, checks exit and compares subsequent events and balances after v9 reload in both hiring modes.

Assigned villages spent about 37% fewer person-hours critically hungry in aggregate. Free villages spent about 27% more despite fewer hungry residents on the final day. Three seeds per layout do not establish a general effect. Keep households off by default.

### Society Lab 1.5l · 2026-12-27 · [#2772](https://github.com/kaifaty/GothicAI/issues/2772)

Generate `python3 scripts/society_worldgen.py --seed 1 --out DIR` and repeat in separate directories with `--producers 0 --fields 2` and `--producers 0 --fields 1`. Run each 30-person village with `--policy teacher --seed 1 --days 30 --summary-only --flows`. Keep ordinary trade on throughout. The control leaves private hiring, orders and reserve off. The order run enables private hiring and supply orders together. The third also enables the food reserve. Thus only the last comparison isolates the reserve. Each daily balance held at 10,900 coins.

| Layout | Critical person-hours, control / orders / reserve | Critical residents at day 30 | Orders posted, orders / reserve | Lots paid, orders / reserve | Portions released |
|---|---:|---:|---:|---:|---:|
| Default | 479.9 / 410.3 / 417.6 | 0 / 2 / 0 | 2 / 2 | 0 / 0 | 43 |
| Two fields | 981.4 / 1334.0 / 1067.8 | 1 / 1 / 3 | 11 / 17 | 0 / 4 | 273 |
| One field | 2721.8 / 3134.8 / 2090.0 | 7 / 6 / 2 | 26 / 40 | 2 / 3 | 226 |

In the default village ordinary supply cancelled both orders and returned all 28 coins. The one-field village demonstrates autonomous fulfillment. Shop 0 started empty and detected the shortage at 3,600 seconds. Ordinary trade first restored two portions at 3,892 seconds in all modes. With reserve enabled the first order remained active. A worker signed at 31,790 seconds, started delivery at 57,075 and was paid at 57,330 after 255 seconds of travel. That delivery restored the depleted shelf again. Without reserve the first paid lot for this shop came from a later order posted at 950,400 and delivered at 976,121. The reserve received 238 portions, released 226, lost two to spoilage and ten to theft. Orders locked 560 coins, paid 21, refunded 511 and still held 28. One seed cannot establish a general benefit.

For [public tasks #2648](https://github.com/kaifaty/GothicAI/issues/2648), read each shop's flow deltas. `order_unfunded` means insufficient cash at inspection. `order_no_route` counts rejected journeys (no path or beyond travel budget). `order_idle` counts expirations without delivery, and `order_partial` counts closures after one delivery. Cancellation can mean ordinary restocking or shop closure. These counters do not infer why workers declined. In the one-field order run 22 inspections lacked funds, five orders expired without delivery and no route refusals were recorded.

### Paired village protocol (#2773)

For a three-day smoke test of the original generated pair, run from the project root.

```sh
out=.bench-out/village-41
python3 scripts/society_worldgen.py --pair --seed 41 --out "$out"
for variant in free assigned; do
  dir="$out/$variant"
  gothic-society-day --world "$dir/world.json" --config "$dir/config.json" \
    --seed 41 --policy teacher --days 3 --summary-only --flows --out "$dir/run"
done
```

**Annual experiment.** Run [society_village.py](../scripts/society_village.py) with `--runner PATH_TO_gothic-society-day --out NEW_DIR --profile paired` to reproduce [the 30-resident experiment](#paired-village-protocol-2773). It checks equal inputs apart from assignments, starting roles, daily balances and disabled transactions. Only these generated configs add water and use the cards' companion skill maps. Omit `social.local_knowledge` for the usual four outgoing acquaintance attempts (1–5 when set, limited by nearby peers). In strict mode `social.market_exchange=false` blocks shop and peer trades including barter and consignment. Gifts, loans, household sharing and contract deliveries remain. `social.harvest_contracts=false` blocks private job offers and funded orders while preserving career changes. Both switches default on. Disabling `economic_memory` restores the old policy including the public shop directory.

With `--flows`, [FlowReport](../Jivat/game/societyflows.h) adds world-only columns. Work and gathering sample stationary activity every five minutes. Workers are distinct participants in non-gathering work that day. Hunger snapshots at the first critical sample use the lowest affected NPC index, access to a personal or shared ration, meal funds, total ready portions and the subset on shelves. First events use elapsed seconds, blank until observed. The first reserve is a shop deposit, not a village-wide entitlement. The social contract checks disabled orders and stale bids.

Before running, fix seeds 1, 41 and 73, assigned and free villages, full policy and separate removals of market exchange, harvest contracts and economic memory. Observe days 7, 30 and 365. A stable producer completes a harvest (including household work) on at least five distinct days in each of the last two seven-day windows. Repeat exchange requires trades on three distinct days in the last week. Count two ready portions per resident-day. After the first daily stock below 30 portions, recovery requires 60 or more within seven days and at least 60 the next day. Track critical hunger throughout. There is no mortality model.

Each village has 30 residents, private beds, six field slots, four public wells (two places each, 30 minutes), renewable gathering (two portions per point, one back per 12 hours), 30 coins, one tool and four portions per person. The water supply is throughput-limited. Field time is scarce but soil does not deplete. The treasury starts at 10,000. No player or pre-stocked businesses. The free villagers have only a home idle routine, neutral guild and no named roles. Controls assign six producers, two merchants and three salaried guards. Fields near the first residents can favor assigned producers. Both worlds use the same traits, farming and trading skills and initial contact limits. Reciprocal contacts can exceed the limit. Craft skill is unused.

Run `python3 scripts/society_village.py --profile paired --runner ./gothic-society-day --out village`. Each of 24 runs balanced 10,900 coins daily including household and escrow funds. See `comparison.csv` for all 72 observations and `SEED/MODE/LAYOUT/society-flows.csv` for daily data. Means across the three seeds follow. Hunger hours accumulate from the start. Hungry, stable producers and repeat traders are resident counts at the cutoff. Day 7 cannot yet measure stability.

| Policy | Layout | Day | Days of food | Critical person-hours | Hungry | Stable | Repeat | Wallet Gini |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Full | Free | 7 | 1.722 | 1.5 | 0 | – | 30 | .494 |
| Full | Assigned | 7 | 1.844 | 12.9 | 0 | – | 30 | .589 |
| Full | Free | 30 | .539 | 897 | 3.7 | 11 | 24.7 | .788 |
| Full | Assigned | 30 | 1.489 | 1,218 | 3.3 | 14.7 | 23.3 | .723 |
| Full | Free | 365 | .078 | 124,749 | 22 | 3 | 2.3 | .903 |
| Full | Assigned | 365 | .395 | 23,093 | 4.7 | 16 | 25.7 | .752 |
| No exchange | Free | 365 | .033 | 207,721 | 25.3 | 3.3 | 0 | .928 |
| No exchange | Assigned | 365 | .072 | 186,567 | 24 | 8.7 | 0 | .813 |
| No hiring | Free | 365 | .044 | 111,279 | 22 | 3.3 | 5 | .838 |
| No hiring | Assigned | 365 | .478 | 22,486 | 3.3 | 16 | 25.3 | .748 |
| No memory | Free | 365 | .178 | 200,755 | 26.3 | 8.7 | 0 | .938 |
| No memory | Assigned | 365 | 1.039 | 25,674 | 3.3 | 16.7 | 22.7 | .729 |

Full free villages traded after 11.3–12.7 hours, hired after 24.1–31.6 hours and deposited reserves after 25.6–33.3 hours. All three events occurred within 75 minutes in controls. Free stocks crossed below half a day on days 23, 23 and 25. None recovered on schedule. Controls crossed on days 48, 55 and 52. Only seed 41 recovered (five days). Free vs assigned averaged 26.9 vs 29.0 daily workers and 2.7% vs 2.2% gathering time among work plus gathering. Unpaid household harvests averaged 1,916 vs 2,751. These are blocks of work, independent of missed public work and shift payments (both zero). Work activity includes unsuccessful production. Removing exchange hurt both groups. Removing hiring reduced average hunger in this sample. The three seeds cannot establish a general benefit.

#### First failure and replay

Run the command above with `--seed 41 --days 2` and a fresh output directory. Replay the first sampled free-village shortage of personal nutrition with the following command.

```sh
d=village/41/full/free
./gothic-society-day --world "$d/world.json" --config "$d/config.json" --policy teacher --seed 41 --days 2 --trace R_00011 --out trace
```

At D1 09:08 food crossed the critical line during drinking. At the 90,600-second sample this resident had a ration, 36 spendable coins and 77 portions in the village. Eating began at 09:11 when drinking ended. The control first sampled critical hunger at 202,800 seconds, also while drinking with a ration (repeat with `assigned`, `--days 3` and `--trace R_00001`). The earliest full-policy control across seeds (73, R_00028) was already walking to eat at 74,400 seconds. Brief scheduling delays alone do not explain the annual deficit.

For the first full-policy stock failure, replay seed 1 for 23 days. The free village had 28 ready portions vs 86 assigned. Four hungry free residents lacked a personal or household portion. On day 365 the free village harvested 13 lots and lost 13 to spoilage, with zero completed purchases. Shops held all four ready portions, 29 personal wallets were empty, and 142 meal options were masked for insufficient funds. The control harvested 24 lots, lost none and completed 21 bulk and six meal purchases. Raw cargo cannot directly satisfy the ration check. Both insufficient ready food and blocked access matter. This comparison cannot determine whether extra land alone would help. Revisit enterprises, security and authority in #2649 and #2650.

### Viability sweep (#2643)

Before running, fix the teacher, seeds 1, 41 and 73 for the two full #2773 villages, and seed 1 for single changes. Use 365-day years. A reference year requires gross production at least 115% of positive consumption, a positive daily treasury with no missed payroll, at most 5% below meal price for seven days on average, average wallet Gini at most 0.75, and critical hunger at most 5% of person-time with no rise in the closing 30 days over the opening 30 days. Report failures even if every reference fails.

Run the annual matrix first. Extend all six reference villages to five years even if none passes. Run the paired villages for ten years as a comparison at the previously observed recovery boundary (seed 41). Score every year separately. For opening shocks require 14 consecutive passing 30-day windows (compare first and last seven days for hunger), recording confirmation day and cumulative excess hunger and missed pay against the unshocked pair. If recovery never occurs, report costs through the horizon.

Run `python3 scripts/society_viability_sweep.py --runner PATH_TO_gothic-society-day --out NEW_DIR`. The process reports completed experiments even on failed economic targets. Inspect `years.csv` for each year's failed criteria and case type. A failed reference remains a failed target. Only `scarce` deliberately starts with no rations, 15 beds and one gathering portion per site per year. No mortality or population growth is simulated.

- Each case retains the v3 input, config, cards, skills, ledger, log and `run.json`. From the case directory pass its `replay` argument list to the same executable for the first day below 30 ready portions (one day if already short at opening). Replace the final day count with `365 * years` to reproduce the full run. The first low-stock signal compares same-day harvest, conversion, consumption and losses. It does not explain every subsequent failure. `run_seconds` is elapsed runner time on shared equipment, repeated for each year of one run.
- Gross output counts two potential portions per harvested lot. Ready output counts two per delivered or directly sold lot including consignment. Both add household production and gathering. A full gathering activity counts once on both sides, interrupted gathering in fractions of 1,800 seconds. Consumption also includes purchased meals and rations eaten. Low consumption can inflate the gross ratio. The poverty measure uses personal wallets for each resident-day, even with access to shared funds.
- `districts.csv` follows residents' starting squares and counts private beds there. Deliveries and refusals are cumulative, hunger and shift seconds cover the sampled day. Attribute each duty group to its first post. In seed 1's assigned reference, district 2 had seven beds for seven residents, 403 delivered lots and 1,185 rejected deliveries by day 365 with no missing or too-long routes. District 0 covered 82,500 of 86,400 post seconds that day with zero scheduled vacancies. In the scarcity case district 2 lacked five beds. These are simultaneous constraints, not isolated effects.
- `paired.csv` compares cumulative outcomes on days 7, 30, 90, 180 and 365 against assigned residents at the same seed. Confirmation uses absolute limits because the paired control can itself fail. Costs are signed differences to the control through confirmation or day 365. A blank confirmation does not imply zero cost.
- Strict `--summary-only --flows` accepts `--opening-shock empty-treasury` or `--opening-shock concentration` before the first decision. The latter splits 900 coins into ten wallets of 72 and twenty of nine in export order. Omit the option for normal starts. The separate empty-wallet case keeps the treasury intact. Removing merchant IDs retains schedules and allows new shops. Disabling memory restores the public directory. Fixed careers also remove the private job system, its orders and reserves. Compare with disabled contracts before attributing differences to career choices.

#### Observed limits

All six full villages reproduced #2773's first annual hunger totals. None passed all limits. For seed 1, the free village produced 18,075 potential portions but realized only 11,645 against 11,596 consumed. Its first low stock on day 23 followed 49.3 potential and 45.3 realized portions versus 71.3 consumed. Without contracts in the assigned world on day 91, potential output exceeded consumption by five portions but ready output fell short by one. Without households on day 161 ready output exceeded use by one, yet three personal rations and one reserve portion spoiled.

| Seed 1 intervention | First low day | Extra critical person-hours by day 365 | Extra unpaid coins |
|---|---:|---:|---:|
| Assigned reference | 48 | 0 | 0 |
| Empty treasury | 49 | +2,453 | 67 |
| Empty wallets | 4 | +27,949 | 0 |
| No initial merchants | 40 | −2,009 | 0 |
| Concentration | 45 | +2,396 | 0 |

None confirmed recovery. By day seven the empty treasury held 212 coins but had already missed 67 in payroll. Without initial merchants one resident opened a shop. Extra hunger reached 1,586 hours by day 90 before reversing. Disabling exchange added 170,236 hours over the year, disabling memory added 4,467 and disabling households added 9,724. Faster gathering replenishment (three hours instead of twelve) saved 8,801 hours but missed the poverty target. Eight residents learned production in the control, zero without contracts. Fixed careers incurred 15,345 hunger hours compared with 17,308 without contracts. These single-seed interventions cannot establish universal effects.

The final matrix took 263 runner-seconds across 25 runs. Longer runs matched the complete shorter world ledgers. All 17 annual cases reproduced through their first low-stock day. No reference passed in any year. The failed control rules out declaring the free village viable by comparison alone.

| Year | Seeds | Assigned critical person-hours | Free critical person-hours | Assigned persistent poverty | Free persistent poverty |
|---|---|---:|---:|---:|---:|
| 1 | 1, 41, 73 | 23,093 | 124,749 | 21.7% | 57.0% |
| 5 | 1, 41, 73 | 72,349 | 205,557 | 28.2% | 81.7% |
| 10 | 41 | 92,460 | 166,734 | 27.4% | 80.1% |

These are individual years averaged over the listed seeds. Year ten is a single matched pair. The free village on that seed had 169,576 critical person-hours in year five. The experiment finds failures under these starting conditions, not a population-wide carrying capacity.

### Khorinis transfer audit (#2644)

**Acceptance remains open.** The unchanged teacher on the original NEWWORLD.ZEN export passed 50 of 51 weekly checks. Monthly food missed the zero median and posts missed 95% coverage. Preserve the holdout. World repairs belong in the game package. Do not select different thresholds, seeds or NPC policies from these results.

With `gothic-society-day` on PATH and `WORLD` pointing to the private v3 export, use a new output directory. The audit enables strict economy, economic memory, private hiring, households, funded orders and reserves on the social preset. It retains existing schedules, map resources, cards, role definitions and the 12-hour gathering interval. It adds no synthetic village objects, skill maps or coordinate hints. Omit the audit to leave the preset unchanged.

```sh
tool=$(command -v gothic-society-day)
out=.bench-out/khorinis
python3 scripts/society_khorinis_audit.py --world "$WORLD" --tool "$tool" --out "$out"
python3 scripts/society_day_report.py --world "$WORLD" --tool "$tool" --config "$out/strict.json" \
  --seed 1 --days 7 --work "$out/week-runs" --out "$out/week" --check
```

The second command exits nonzero on any failed check. The non-deciding routine comparison cannot run a strict economy. Only that schedule reference uses a separate config without the market simulation's strict extensions. Both hashes are in the report. Teacher, random policy and sensitivity runs retain strict settlement. Equal simulation leaves no protected schedule exemptions. The marks parity check for exempt NPCs is therefore vacuous.

#### Transfer from the original strict series

Seed 1, world hash `619272e5b09c4afd`, 347 active residents. Compare against [#2639](https://github.com/kaifaty/GothicAI/issues/2639) at the same seed. Each pair is original / transferred. Hunger is cumulative critical person-hours sampled every five minutes. Deliveries count goods received by shops including tools. This differs from retail turnover.

| Day | Treasury | Deliveries | Shelf portions | Poor for seven days | Hunger hours | Covered post-hours |
|---|---:|---:|---:|---:|---:|---:|
| 7 | 0 / 4,305 | 522 / 53 | 11 / 13 | 0 / 0 | 156 / 807 | 6,064 / 5,895 |
| 30 | 0 / 4,053 | 622 / 318 | 0 / 11 | 11 / 15 | 869 / 3,848 | 25,710 / 25,111 |
| 365 | 0 / 4,462 | 817 / 2,758 | 0 / 5 | 59 / 38 | 10,808 / 50,115 | 310,854 / 306,431 |

On days 7, 30 and 365 alone, hunger was 138.67, 143.33 and 122.08 person-hours vs 26.83, 30.83 and 37.50 originally. Closing ready stock across personal inventories, homes, shops and reserves was 64, 76 and 53 portions. The 30-day journal integrated 3,849.94 hours from exact threshold crossings, compared with 3,847.58 from samples. The monthly run and annual prefix each emitted 1,320,166 events.

**Week.** Worst food time reached 7.203 hours against a four-hour limit. Replay the teacher with `--trace MIL_312_WULFGAR` for seven days. On D6 he went to bed at 07:28 and crossed critical hunger at 07:32. The 07:58 menu masked eating and offered no gathering. Gathering started at 13:58, was interrupted and resumed at 14:39. Hunger cleared at 15:12. The separate three-hour regeneration experiment from #2643 failed food and sleep (10.066 and 9.095 hours, 49/51). More frequent replenishment alone did not pass.

**Month.** In `needs.csv`, use one observation per resident-day. No need was excluded. Of 10,410 observations per need, food median was 0.029 hours and nearest-rank p95 was 1.234. Sleep was 0 and 0.154. Safety, social, work, faith and leisure were all 0 and 0 at these percentiles. All p95 values passed two hours. Peaks need separate review. BAU_901_BAUER had 16.524 hours of critical hunger on day 11. The duty groups required 53,280 post-hours including 17,760 vacant hours. Actual coverage was 25,111 hours (47.13%). Even perfect attendance at scheduled posts would cover at most 66.67%.

The 12 active residents with a plot tag had food median 0.472 hours, p95 1.338 and maximum 3.291. The 62 residents outside a 60-minute walk from any scheduled location of an opening merchant had median 0.007, p95 1.910 and maximum 6.869 (Cronos, day 12). Three belonged to both groups. `people.csv` records membership and hunger. Static walks use routine points or the initial location when a routine has none. Mobile shops, actual opening hours, prices and direct exchange can change access.

#### Annual settlement

| Seed | Food sales in coins | Ready portions | Hungry without a ration at close | Poor for seven days | Days above 5% poor | Missed shift / work payments | Last miss | Hunger hours |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 157,658 | 53 | 7 | 38 | 327 | 1 / 73 | 26 | 50,115 |
| 41 | 147,540 | 51 | 8 | 35 | 331 | 6 / 122 | 36 | 50,624 |
| 73 | 142,709 | 59 | 8 | 40 | 320 | 12 / 165 | 58 | 49,444 |

All daily balances reconciled at 22,030 coins including escrow and shared wallets. Retail receipts equal food costs at shops plus direct purchases. Barter and wholesale are separate. The minimum daily closing treasury was 3,806–3,831 coins. Intraday payroll still failed from day 10 for up to 9, 12 and 15 consecutive days respectively. No further missed pay after day 58 on any seed. This rules out a continuing public payroll collapse in these runs. Persistent poverty and overdue loans remain. Aggregate ledgers cannot rule out every private debt chain.

Seed 1 recorded 17,775 direct sales (231 barters), 348 commission sales, 97 completed jobs, three learned occupations, 6,884 household portion withdrawals, 20 filled orders, 1,195 reserve deposits and 1,093 releases. There were 11,557 wider offers under economic memory. This measures use, not the causal contribution of each mechanism. No new shop opened on any seed. Funded orders had zero fills on seed 73. The annual seed 1 total of 58,341 paid shifts coexisted with 47.27% coverage of 648,240 required post-hours.

#### Package repair list

Use `districts.csv` for all 24 waypoint families at days 7, 30 and 365 on every seed. Inventory and trading follow residents' starting waypoints, not the current location of a stall. Shared and escrow balances stay at world level. Shift demand follows the first post, even when its staff live elsewhere. Durations cover the cutoff day only. Menu masks count repeated decisions. A missing candidate does not prove a disconnected road.

The following candidates use seed 1. Test one package change at a time against the unchanged export and repeat the three annual seeds. Reject fixes that transfer hunger or uncovered hours to neighbors. Re-export a changed map and compare matching resident keys. The audit pins the original world hash, so use the ordinary day runner and flow report for edited worlds.

| Area | Observed constraint | Package change to test and recheck |
|---|---|---|
| NW_CITY, KASERNE, MARKT, NW_CITYHALL, NW_PUFF | City shelves ended empty with 179,730 stock masks. On day 365 the city had 979,200 vacant seconds. NW_PUFF lacked a candidate on 516 of 584 sale decisions. | Add a barracks meal stop supplied from the market and relief shifts. Replay Wulfgar and compare stock masks, missed sales and vacancies. |
| NW_BIGFARM, NW_FARM1 | 2,399 and 577 rejected deliveries. The farm laborer had the worst monthly hunger. Half of FARM1 post demand was vacant on day 365. | Stagger receiving and harvest schedules, add a staffed pickup before field work and a relief roster. Replay BAU_901_BAUER and measure delivered lots and coverage. |
| NW_FARM2, NW_FARM3, NW_FARM4, NW_BIGMILL, NW_FOREST | No shop candidate on 3,876/6,099, 1,969/2,965, 1,661/2,786, 2,412/2,969 and 1,962/2,494 sale decisions respectively. | Test a traveling buyer with stops at the mill and farms, plus a forest meeting point. Check candidate share, receipts and poor wallets. |
| NW_MONASTERY, NW_TAVERNE, NW_TAVERN | 11,046, 7,296 and 1,650 stock masks respectively despite trade. | Align delivery windows with service, then check shelf stock, rejected deliveries and critical hunger. |
| NW_PASS, NW_CASTLEMINE, NW_TROLLAREA, NW_SAGITTA | On day 365 the pass had staff scheduled but covered only 40,500/86,400 seconds. The other three had vacancies of one third, one half and two thirds respectively. | Audit post tags and access to relief, supply a nearby food stop and relief role where the post is intentional. Compare scheduled vacancies separately from time away. |
| PORTAL, NW_XARDAS, SHIP | Cronos at PORTAL had no opening merchant in scheduled reach. NW_XARDAS recorded two over-budget delivery routes. SHIP had 361 stock masks. | Test a supplier on the approach, a shorter handoff and a dock delivery. Recheck static reach, Cronos and Nefarius, long routes and ship stock. |
| LIGHTHOUSE, NW_LIGHTHOUSE | Distinct start families. The first closed broke with 951 affordability masks, the second recorded 465 stock masks. | Test paid provisioning and a lighthouse delivery separately. Check meal funds and shelf stock before changing routes. |

### Interrupted field work (#2925)

In strict economy, a personal harvest visit lasting at least 30 minutes but less than the required hour leaves one unfinished lot. A second eligible visit by the same worker to the same field on that calendar day finishes one lot. Excess time from that pair is discarded. The activity target identifies the plot even if two targets are within standing reach. Another eligible short visit elsewhere replaces the pending one. Sleep and unrelated work give no credit. A visit crossing midnight cannot accumulate partial time. Full blocks, higher bids, private orders and household production settle independently. Output still requires inventory room and the existing demand limits. Leaving the region or dying discards the claim. The lab has no separate land ownership transfer.

The existing work clock excludes travel and duplicate transitions. A sparse map holds at most one 12-byte progress value per worker plus key and node overhead. Current targets are derived from active choices or routines on reload. GSOCCKPT v11 adds a layout byte, a four-byte count and 14 bytes per pending worker. Without entries the writer retains the previous layout. Older checkpoints start without credit. Old readers cannot load v11. The social contract tests interruption, reload, distinct targets, movement, repeated settlement, expiry, full inventory and departure.

**Paired check.** Generate each assigned world with `society_village.village(seed, False, "full")` and write the returned files together with `society_worldgen.encode`. Compare the same inputs against 7aebd0b1c using Teacher for 365 days with `--summary-only --flows`, then repeat without these flags for threshold journals. Each world has 30 residents. The six baseline flow files reproduced #2643 and its additional controls. Repeated treatment flows matched byte for byte. All daily balances reconciled at 10,900 coins. Neither storage nor hiring rules changed.

| Seed | Critical food hours, before → after | Critical sleep hours, before → after | Coverage %, before → after | Residents with more hunger |
|---|---:|---:|---:|---:|
| 1 | 14,774 → 2,033 | 247 → 191 | 89.92 → 90.42 | 1 |
| 41 | 28,161 → 7,985 | 218 → 148 | 86.23 → 84.25 | 2 |
| 73 | 26,343 → 2,667 | 217 → 223 | 83.20 → 83.25 | 1 |
| 101 | 27,667 → 15,128 | 210 → 175 | 83.24 → 81.25 | 4 |
| 102 | 23,387 → 6,202 | 270 → 133 | 90.78 → 86.49 | 0 |
| 103 | 27,248 → 6,421 | 226 → 143 | 71.23 → 70.80 | 1 |

Food totals use five-minute samples. Sleep and individual comparisons use exact journal crossings. These are exploratory worlds already used for #2636. The earlier prototype identified plots by standing position, so its annual totals are not the acceptance target.

**Decision.** Crediting interrupted work reduced critical food time from 147,580 to 40,436 hours with 355,634 → 350,779 hours of work. Harvest rose from 62,608 to 115,131 lots and combined goods and peer receipts from 393,277 to 577,105 coins. Poor person-days fell from 14,162 to 6,041. But paid private contracts fell from 191 to 7, and losses rose from 9,249 to 67,088 potential portions (personal, shop and reserve losses plus two per lost raw or consigned lot).

Resident 21 in seed 101 accumulated 1,774 extra critical hours. In days 181–365 the journal recorded no completed trades initiated by this resident versus 112 food stock purchases in control. This does not distinguish an absent offer from lack of funds. Use #2926 to reconstruct the last purchase and the first missed meal before changing access, then check demand and cancellations in #2927 and losses in #2928. Coverage regressed in four worlds. Keep #2931 and #2644 open.

### Resident access (#2926)

Run the [field work comparison](#interrupted-field-work-2925) with `--access` on both sides. For the pre-credit control, reverse just the #2950 changes to `Jivat/common/society` on the instrumented tree. Use fresh output directories. Run `python3 scripts/society_poverty.py CONTROL VARIANT > comparison.json` per seed. Match world, configuration, policy and seed before comparing. The script checks IDs, horizon (at least seven full days) and daily totals against the existing world report.

- `society-residents.csv` starts with day zero. One row per resident with needs, by NPC index. Stocks are closing snapshots. Both partners see the same pool, so use the world row for shared totals. Hunger, work and gathering seconds are daily five-minute estimates. Columns from `job_offers` onward are cumulative. The runner verifies personal stocks against transaction deltas each day.
- The JSON counts personal balances below the base meal price, overlapping seven-close windows, contiguous runs of those windows and unique residents. On each qualifying close classify access in order of personal ration, shared ration, funds at base price or neither. Income and critical seconds on window ends cover just those days. The two extreme seven-day intervals per resident minimize and maximize critical time with earliest ties. Percentiles use nearest rank for p95 and midpoint median.
- `society-market.csv` uses elapsed seconds and NPC indices. A `menu` records the cheapest stocked meal among examined sellers passing the availability and travel checks, even if unaffordable. Read `target`, `price`, `travel` (seconds including prior delay) and `amount` (stock) together. No quote has zero price and target 4294967295. Compare against personal plus shared gold. `meal_offers` counts inserted choices. A full menu or four economic choices set `quota`, which alone cannot prove displacement. The model has no separate merchant queue.
- `closed` includes moving or sleeping sellers. `remote` records locality exclusions with economic memory. `no_route` and `too_far` separate path failure from exceeding the travel budget. `full` includes refusal of the lot type and `broke` means insufficient buyer cash. Sale quotes can include the wider search. These counts can overlap across candidates.
- Follow `sale_start` or `meal_start` (expected amount) to `*_failed` (reason), `sale_consign` (deposit) or `*_paid` (actual amount and post-trade stocks). Paid sales identify crop or tools. `stock_paid` records a two-portion shop purchase. Use daily flows for peer exchange, consignment proceeds, household labor and private jobs. Trace size grows with decisions, so keep it off for ordinary sweeps.

**Paired results.** All twelve annual flow files matched the corresponding #2925 archives byte for byte. Both new traces replayed identically on seed 101. The three original controls (1, 41, 73) reproduced 7,127 qualifying closes, 4,430 with a ration or base-price funds. Across all six worlds each arm had 65,700 daily observations of 180 residents. Day zero is excluded.

| Measure | Control | Field credit |
|---|---:|---:|
| Personal balance below base price | 33,375 | 28,101 |
| Qualifying seven-day closes / streaks / residents | 14,162 / 1,274 / 147 | 6,041 / 1,064 / 124 |
| Personal ration / shared ration only | 1,679 / 4,396 | 2,615 / 1,396 |
| Funds only / neither | 1,879 / 6,208 | 12 / 2,018 |
| Annual critical food hours per resident, median / p95 / max | 646.1 / 2,125.8 / 3,213.6 | 14.5 / 1,238.4 / 4,371.8 |

**All nine regressions.** Each row counts field-credit menus at critical hunger with no ration. Hours use five-minute samples, so deltas differ slightly from journal crossings. Classify each menu once. A visible offer takes precedence over insufficient funds. Among menus without a stocked quote, distinguish universal hostility, remaining closures (possibly mixed with hostility), then location or travel exclusions for remaining candidates. No other category occurred here. Repeated decisions measure exposure, not elapsed time or independent encounters.

| Seed / NPC | Extra hours | All hostile | Closed or mixed | Location or travel | Too expensive | Offered |
|---|---:|---:|---:|---:|---:|---:|
| 1 / 25 | 10.2 | 0 | 6 | 34 | 1 | 2 |
| 41 / 11 | 1,435.6 | 2,177 | 4,290 | 0 | 0 | 0 |
| 41 / 24 | 740.6 | 3,788 | 7,235 | 56 | 11 | 2 |
| 73 / 25 | 172.7 | 0 | 125 | 758 | 90 | 14 |
| 101 / 21 | 1,774.0 | 4,271 | 5,845 | 1 | 2 | 0 |
| 101 / 26 | 346.7 | 0 | 299 | 1,762 | 221 | 37 |
| 101 / 28 | 718.4 | 0 | 282 | 2,150 | 184 | 53 |
| 101 / 29 | 980.8 | 0 | 483 | 3,011 | 349 | 66 |
| 103 / 23 | 444.9 | 0 | 100 | 629 | 124 | 19 |

**Seed 101, resident 21.** Days 1–7 had zero critical hours, five crop sales and six purchased meals. Days 243–249 had 149.7 critical hours. All five harvested lots spoiled. One attempted delivery failed. The resident closed with 18 coins and no ration.

At second 2,318,722 shop 6 had 24 portions and offered a meal for six coins. The last stock purchase cost eight for two portions. At the first subsequent critical menu without rations (2,605,724) the wallet was empty, one seller was unavailable and the other refused trade. During days 181–365 all 6,766 such menus lacked an offer. All examined sellers refused in 2,849, the rest involved closures or movement. The last sale attempt at 30,713,975 followed a reported destination (no named buyer) for seven coins. After 219 seconds no eligible buyer was found. The resident retained 22 coins and one lot.

**Decision.** A price cut alone cannot restore a missing offer. Investigate loss of trading relationships and access to alternatives alongside #2927 and #2961. Check if a different seller or mediated exchange restores access before changing refusal rules. The observations do not establish why relations deteriorated or why an offered meal was passed over. No policy, threshold or game behavior changed.

### Contract work (#2927)

**Prediction.** Against a7061749d, crediting disjoint field visits should rescue contracts interrupted before harvest. If the main loss is earlier (no funded orders) or later (withdrawal or failed delivery), extra credited time may yield no extra pay. Compare each change alone on the six assigned/full worlds from #2926 for 365 days. Require exact ledgers, a single payment per delivery and reproducible progress across reload. Judge economic benefit separately by pay, hunger, poor workers reached and displaced work.


**Rules.** A private job owns the completed seconds and last credited endpoint. On exit from a field work state, clip the interval to the signing time and the previous endpoint. A worker can change fields during a job. Sleep, travel and breaks earn nothing. An active shift or reaching the deadline disallows settlement. One contract produces at most one lot. A lapse drops unused credit and cuts off the current field interval so personal production cannot reuse it. Any surviving lot remains the worker’s until sale, delivery or spoilage. A failed worker does not spend the shop’s escrow. Closing the order refunds its unpaid balance. Payment in kind remains available only for unfunded private hiring. Set `social.harvest_contracts` to false to suppress new contracts.

[Snapshot](../Jivat/common/society/snapshot.cpp) v12 stores both personal field entries and contract progress only when a live contract has credit. Existing saves load with zero contract credit. With no unfinished contract work the writer keeps the previous layout. Older readers cannot read v12. The social contract covers overlap, expiry, a new employer, interrupted work, escrow, reload and settlement in coins or food.

**Tracing.** The [flow writer](../Jivat/game/societyflows.h) adds `society-jobs.csv` under `--access`. Group by worker and shop in file order from `hired` until `paid`, `expired`, `shift`, `shop_cancelled`, `order_expired`, `spoiled`, `settlement_failed` or departure. One worker and one shop can each hold at most one live contract. Offers, starts, interruptions and rejections are separate events. A rejected delivery may be retried. A menu with no eligible field is `no_field`. A new trip too late to complete even uninterrupted work is `late`. A worker already in a field records `in_field`. This is local visibility, not proof that the village lacks fields. Seconds denote planned travel (−1 without a field), actual eligible work, or the unfinished tail at cancellation. `own_field` covers non-contract visits including household work. Gold is the personal wallet at the event, after payment on `paid`. Wage zero on a hire denotes a ration.

**Comparison.** Run each seed (1, 41, 73, 101, 102, 103) with the #2926 inputs, Teacher and `--days 365 --summary-only --flows --access`. For historical data disable the personal carry in #2925. Both sets of six controls reproduced the archived daily flows byte for byte. Test each alternative against the current control alone. In the early variant `reviewSupply` posts below four portions instead of two. In the protected variant `updateShelf` defers cancellation at four while a worker is hired. Neither experimental rule ships. Every daily ledger reconciled at 10,900 coins. On seed 101 the credit run reproduced all four CSVs (flows, residents, market and jobs) byte for byte.

| Rule | Posted orders | Hire offers | Chosen | Hired | Harvested under contract | Paid | Critical food hours | Poor closes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Before #2925 | 449 | 1,473 | 1,046 | 919 | 248 | 191 | 147,580 | 14,162 |
| Current control | 13 | 43 | 15 | 14 | 7 | 7 | 40,436 | 6,041 |
| Credit interrupted visits | 12 | 23 | 10 | 10 | 10 | 10 | 39,050 | 5,874 |
| Earlier orders | 18 | 63 | 23 | 23 | 10 | 8 | 41,508 | 5,661 |
| Protect active hire | 13 | 43 | 15 | 14 | 7 | 7 | 41,105 | 6,086 |

Orders can fund two lots and a vacancy can appear in many menus. The main contraction preceded the worker’s choice. Shop reviews finding a shortage but lacking funds fell from 1,635 to zero as independent output rose. Historically 427 offers went unchosen and 127 attempts failed before signing. In the current control 28 went unchosen and one failed. A choice of another action does not reveal intent. Six contracts expired before harvest and one was cancelled by the shop. One failed delivery attempt was retried. No jobs remained active at year end.

For the original three historical seeds, 132 of 614 hires paid. Of 327 expirations before harvest, 274 had no completed eligible work interval. Of these, 191 saw only menus without an available field, 39 saw a field too late but never in time, and 44 had a timely option or were already in the field. On seed 41, worker 27 signed with shop 7 at second 4,072 and expired at 32,872 despite repeated 30-minute visits. With credit, visits ending at 6,118 and 7,918 produced one lot. Delivery paid seven coins at 9,844. Six of ten payments required multiple visits. The ten payments reached eight people. Escrow locked 168, paid 70 and returned 98. No funded payment used food. The separate unfunded test pays one ration.

**Income and access.** Divide total coin payments by hours in completed contract work plus interrupted field tails, including failed jobs. Compare with non-contract crop receipts (goods revenue less tool sales plus peer receipts, after consignment fees) per `own_field` hour. This includes household and unsold work and excludes travel and waiting on both sides. The rates are descriptive, with different worker pools and no cash valuation of barter or household meals. Control rates were 0.95 versus 1.93 coins/hour. With credit they were 8.75 versus 1.94. Contract work covered just eight field hours in six village-years. Across the four post-#2925 variants, nobody with fewer than six personal coins saw a hire offer. Historically 112 such residents saw 725 offers. Nine of ten credit payments went to residents who met `poor_7d` at some time during the year. This does not imply they were poor when hired.

| Seed | Control hours | Credit hours | Early hours | Protected hours | More hunger under credit (out of 30) |
|---|---:|---:|---:|---:|---:|
| 1 | 2,033 | 2,033 | 2,033 | 2,033 | 0 |
| 41 | 7,985 | 6,246 | 5,122 | 7,985 | 10 |
| 73 | 2,667 | 4,203 | 4,186 | 2,667 | 9 |
| 101 | 15,128 | 15,128 | 15,128 | 15,128 | 0 |
| 102 | 6,202 | 5,021 | 8,617 | 6,202 | 18 |
| 103 | 6,421 | 6,419 | 6,421 | 7,090 | 17 |

**Decision and handoff to #2962.** Keep credit for completed work. Earlier orders and protection alone increased hunger. The credit rule improved total hunger by 3.4% but 54 of 180 residents worsened. Covered shift time fell by 263 hours and raw losses rose from 26,085 to 26,359 lots. On seed 41 resident 4 gained 1,795 critical hours without signing a contract in either run. Harvest fell from 947 to 549 lots, spoilage rose from 176 to 286 and sale offers fell from 1,440 to 484. Goods and peer receipts less food purchases, peer purchases and taxes went from −445 to −455 coins, before transfers, theft or aid. Only two critical menus without rations offered a meal versus 35 before. This is a downstream association. Test the ability to reach a willing buyer, the risk of unsold work, alternative earnings and access to a seller separately. Keep the #2931 acceptance gates unchanged.

### Food age (#2928)

Prediction before running the paired controls. Giving every harvest 72 hours should reduce raw losses and increase sales. Removing protected final rations may increase hunger despite more sales. Compare six assigned villages with unchanged policy, require exact balances and deterministic replay, and reject a storage recommendation if food access deteriorates.

**Bounds and compatibility.** One sorted record per physical unit, one deadline per occupied store. A slot holds up to 16 personal portions, four cargo lots, one consignment at a shop, four reserve portions, up to 1,000 shelf portions and a four-portion pantry per pair. This bounds storage independently of trip count or elapsed time. The index tracks the oldest record only. Neither a return from commission nor a transfer through a traveler resets age. Regions must share absolute game time and lifetime. Expiry in transit settles on arrival. [Checkpoint](../Jivat/common/society/snapshot.cpp) v13 embeds the strict layout and adds nine bytes per unit plus seven per store and nine fixed bytes. Readers reject mismatched dates, stock or rules. Undated runs retain previous layouts. The social contract tests midnight, splitting, FIFO, theft, reserve, family withdrawal, guest reuse, reload and migration.

**Accounting.** With `--flows`, [society-freshness.csv](../Jivat/game/societyflows.h) adds cumulative losses by cause in portion equivalents, raw losses by sale history in lots, converted lots and returns. Each daily close reconciles all dated portions and twice the raw lots against opening stock plus production less consumption and losses. It also checks conversion, loss attribution and the existing cash and inventory ledgers. Overflow and closure remain included in the old store loss columns. Do not add them twice. For #2961 a seller can observe their own unsold cargo, oldest age and returns. A retailer sees shelf age, stock and portions sold. Use differences of consecutive sales totals. These observations do not expose other households or future demand to the policy.

**Historical audit.** Replay the #2950 control by removing only #2927 contract credit from the current rules. In the diagnostic build track dates with a one-year lifetime, pop the oldest unit at each legacy daily or weekly loss and keep the original loss thresholds. All six daily flow files matched the archived controls byte for byte. Of 26,085 lost cargo lots, 12,660 had no recorded sale, consignment or delivery start, 45 had a capacity refusal, 30 had an unaffordable quote and 13,350 had other attempts. Capacity takes precedence if both occurred. A filtered menu row is not an attempted transaction. Other attempts include interrupted trips and returns. The data cannot establish that lowering prices would have cleared those lots. Personal, shelf and reserve losses were 10,143, 4,151 and 624 portions, respectively.

**Paired experiment.** Baseline 95b5086d8 with #2927 credit, world v3, config v1, 30 assigned residents, Teacher, seeds 1, 41, 73, 101, 102, 103. Use the #2926 inputs with `--days 365 --summary-only --flows --access`, then change only lifetime to 72 hours. Seed 101 world hash 8323154900f41a35, config 54cbc4fa53c7c51f → dbec552e72b4380a. All six controls matched archived flows. Seed 101 repeated all five CSVs byte for byte. Money stayed at 10,900 per village.

| Six village years | Daily rules | 72 hours |
|---|---:|---:|
| Harvested lots | 115,754 | 101,908 |
| Lost cargo / consigned lots | 26,359 / 0 | 253 / 14 |
| Peer sales / shop deliveries / commission sales | 59,387 / 28,806 / 1,185 | 70,096 / 27,999 / 3,461 |
| Personal / shelf portions lost | 10,511 / 4,180 | 4,165 / 174 |
| Pantry / reserve portions lost | 0 / 624 | 23,210 / 9,861 |
| Critical food hours | 39,050 | 13,976 |
| Poor resident-days after seven days | 5,874 | 3,548 |

**Interpretation.** Age tracking reduced critical hunger in all six villages, but 49 of 180 residents got worse. More peer transactions and fewer harvests accompanied the change. The experiment does not isolate either effect. Of 37,944 portion equivalents lost, 37,932 expired and 12 overflowed, with none lost at closure. The reserve released only 67 portions to shelves against 9,861 lost. Before extending the lifetime, test rotation of older reserves and use of older pantry food while residents still have personal stock. Compare individual outcomes as well as aggregate hunger. Keep 72 hours experimental. The model has no product-specific preservation or cold storage.

### Storage replay (#2929)

**Prediction before replay.** At fixed prices and employment, four shared slots for two days should reach more cash-poor, hungry residents than four earmarked slots. Compare with zero slots and with the same capacity for one day. Reject an expansion if longer retention merely increases unused stock or handling, or if matched flows or conservation fail. Repeat independently before and after contract progress.

- **Storage experiment.** With legacy daily losses and `--access`, [market observations](../Jivat/common/society/social.cpp) record actual cargo write-offs, partners and round trips to point zero. Run `python3 scripts/society_storage.py RUN_DIRECTORY` on a synthetic village to compare [storage rights and costs](#storage-replay-2929). Omit the offline replay to disable it. The game has no new actions or buildings. The [report tests](../scripts/tests/test_society_day_report.py) cover custody, timing, rejection, return and depletion.

**Method.** [FAO, Inventory credit, Annex 2](https://www.fao.org/4/v7470e/V7470E06.htm) distinguishes custody from the right to withdraw grain. Here a dated receipt identifies a specific depositor. There is no lending or trade in receipts. Private rights stay with the owner even when absent. Family rights include the same partner at deposit and collection. Public stock is donated on deposit. All variants use a single village capacity. The zero-slot control discards every loss.

Replay the [#2928 controls](#food-age-2928) without age tracking using world v3, config v1 and 3921532df plus the new observations. For #2950 keep personal field progress and remove only #2927 private contract credit on the instrumented build. Repeat with that credit enabled. Teacher, assigned villages of 30, seeds 1, 41, 73, 101, 102, 103, 365 days each. All twelve daily flow files matched their archives byte for byte. Seed 101 reproduced flows, residents, jobs, market and storage results. The trace must reconcile every daily loss by resident.

**Rules.** At the legacy write-off boundary only a free lot can be rescued. The receipt starts a 24 or 48 hour grace period there. Age below means time since deposit, not harvest. Charge the village one coin to deposit and one per portion collected, transferring it to a service account up to the lowest observed daily treasury balance. No coins enter personal wallets. Handling takes ten and five minutes respectively, plus round-trip time to the first square. Each trip must fit one hour, the run horizon and the gap before that resident's next market observation. Duty or another anchor, sleep, motion or missing routes can block service. Claim the oldest eligible lot only if the return precedes expiry. Reserve one of its two portions immediately and release the remaining half with its original deadline on return.

A request requires a critical menu without personal or family food or a single-meal offer. Bulk purchases, peer offers and foraging may still compete. Each successful issue counts as one simulated consumption and prevents repeat claims for twelve hours. Poverty uses the last completed seven-day poverty flag. The replay never puts stock back into a worker's cargo or reserves a job. Prices, hiring and actual employment remain fixed. This measures potential service under an assumed choice, not observed changes in hunger. Market gaps do not prove free time, deposits assume last-moment rescue, and the treasury floor does not model intraday cash or tax feedback. Physical sites, schedules and displacement of other activities belong to #2645.

| #2950, six years combined | Mean slots used | Accepted lots | Lots used at least once | Portions issued | To poor residents | Expired portions | Left | Fees | Trip and handling hours |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Off | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Private, 4 slots | 3.82 | 4,229 | 225 | 304 | 83 | 8,130 | 24 | 4,533 | 1,592 |
| Family, 4 | 3.82 | 4,230 | 277 | 378 | 102 | 8,058 | 24 | 4,608 | 1,606 |
| Public, 4 | 3.25 | 4,618 | 3,085 | 5,516 | 2,111 | 3,704 | 16 | 10,134 | 3,008 |
| Public, 4, only 24 h | 2.89 | 7,381 | 3,131 | 5,339 | 2,044 | 9,423 | 0 | 12,720 | 3,942 |
| Public, 8 | 6.35 | 7,684 | 3,300 | 5,709 | 2,171 | 9,625 | 34 | 13,393 | 4,129 |

**Where food went.** In the public four-slot trial 3,085 of 26,085 lost lots (11.8%) served someone, including 2,431 completely consumed. Of 21,467 rejected lots, 9,121 lacked time, 6,962 lacked access, 170 were anchored and 5,214 met a full store. Eight lots aged 24 hours remained. Of 5,516 portions, 5,428 went to someone other than the depositor. Unique recipients with a prior poverty flag rose from 36 private and 41 family to 78 public. Doubling public capacity reached the same number of poor residents. Private restrictions blocked 38,043 requests, including repeats. In seed 1 at second 345,474 resident 10 had no food or meal offer and could not reach stock. At 935,659 resident 27 had one coin including family funds against a six-coin meal. A lot from resident 1 at 777,600 survived the 796-second round trip plus 300 seconds of handling. Issue completed at 936,755.

**Employment control.** With and without storage, historical sales and deliveries totaled 89,030 lots with 14 hires and 65,278 worker-days. After #2927 those figures were 89,378, 10 and 65,314. Public four-slot issues by seed were 324, 1,053, 498, 1,806, 870 and 965 before contract credit and 324, 888, 666, 1,806, 799 and 920 after. With credit, 3,050 of 26,359 lost lots reached consumption, 1,780 of 5,403 meals reached poor residents and 22 portions remained. With credit, the same comparison reached 32, 39 and 78 poor residents respectively. The public advantage survived both controls.

**Decision.** Retain four public slots for a future live trial. Doubling capacity cost 3,259 additional coins and about 1,121 more hours for 193 extra portions. A shorter lifetime touched more distinct lots but delivered fewer meals. Access rights mattered more than volume. Before adoption, test voluntary deposits against earmarked stock with the same travel, treasury and work rules. Reject the change if poor residents lose access, hunger increases or displaced shifts outweigh the gain. No storage rule ships in a game package.

### Duty demand and relief (#2930)

**Before the trial.** On the same single post, assigning a second worker should remove roster gaps but displace field work. Against that pair alone, preferring handoffs may improve continuity or merely divert the next worker into conversation. Eating before duty should reduce critical hunger on shift if a ration and a walk fit. Reject a policy that reduces attendance or worsens critical hunger overall. Preserve original demand, money and replay equality. Use Khorinis only to check transfer of the measurement.

**Measurement.** Rerun with `--flows` for `society-duty.csv`. Archived totals cannot reconstruct attendance. Day zero records the opening roster. Each subsequent row covers one group and day. Legacy coverage credits scheduled members working at their routine waypoint. For attendance, groups with any explicit post require service around the clock and credit only post states. Other groups formed from long jobs require the union of the original work windows and credit work in the worker's own window. Resignations leave demand intact. This is a proxy for intent. The package must decide which jobs actually provide relief.

The assigned gap in legacy coverage excludes vacancies. Split it in order into sleep, critical hunger, disconnected routine work point, moving and other. These are simultaneous observations sampled every five minutes. Connectivity misses cannot detect detours or delays. On-shift travel and hunger are separate person-hours that can overlap coverage.

**Control for #2644.** World v3 `619272e5b09c4afd`, strict v1 `1aa04d52be89b9e9`, Teacher seed 1. Backporting the counters to `53f394423` reproduced all 31 archived world rows from #2883. Of 17,760 vacant hours in 30 days, 10,080 came from 21 single posts and 7,680 from 16 single long jobs. Unchanged assignments cap legacy coverage at 66.67%. Of 10,409 remaining missed hours, sleep accounted for 3,795.75, critical hunger 587.83, disconnected routes zero, travel 2,120.83 and other 3,904.58.

| Groups | Required h | Covered h | Scheduled demand h | Attended h |
|---|---:|---:|---:|---:|
| 34 explicit | 24,480 | 10,912.17 | 24,480 | 10,794 |
| 14 mixed | 10,080 | 7,023.33 | 10,080 | 3,754.42 |
| 26 long work only | 18,720 | 7,175.50 | 13,822.50 | 7,042.92 |

Mixed groups explain 3,268.92 of the 3,519.67 hours lost when unrelated work stops counting as service and daytime work must fall inside its window. At the same 53,280 hours, coverage was 47.13% and attendance 40.52%. With scheduled demand alone attendance was 44.63%. At base `7685fbe9c` the same month gave 25,397.75 and 21,820.67 hours respectively.

Run `scripts/society_khorinis_audit.py` with fresh flows to compare `coverage`, `attendance_required` and `attendance_demand` at 7, 30 and 365 days. The annual strict config hash was `6312bac979ff8adf` with relocated paths. Each year retained 22,030 coins, 648,240 required hours, 216,080 vacancies and 588,653.75 scheduled hours. Keep the 95% gate on original demand.

| Seed | Covered h | Attended h | Coverage | Attendance / required | Attendance / scheduled |
|---|---:|---:|---:|---:|---:|
| 1 | 305,821.25 | 263,635.42 | 47.18% | 40.67% | 44.79% |
| 41 | 305,884.08 | 263,674.33 | 47.19% | 40.68% | 44.79% |
| 73 | 305,379.50 | 263,543.00 | 47.11% | 40.66% | 44.77% |

**Relief experiment.** Generate village worlds for seeds 1, 41, 73, 101, 102, 103. Enable private hiring, economic memory, households, supply orders and food reserve. Keep guard 8. Copy routine 0 to 9 and 1 to 10 for one guard, restore 9 for two and both for three. Recompute the world fingerprint. Seed 101 pair used v3 `0f1d6f1582c622e5` and strict v1 `b505dcd0fff0ad8f`. Run each for 30 days with matching seed and `--policy teacher --summary-only --flows --access`. Each village conserved 10,900 coins with no missed shift pay. Repeating seed 101 meal reproduced all six summary, duty, flow, market, job and resident CSVs byte for byte.

[HSE handover guidance](https://www.hse.gov.uk/Humanfactors/topics/shift-handover.htm) emphasizes preparation and two-way exchange. Here `--duty-trial handoff` prioritizes an allowed exchange with an on-duty partner when due. It shares information without transferring physical presence. Separately `--duty-trial meal` prefers an allowed meal with an available ration if hunger is projected by shift end at current decay. It checks the next two hourly boundaries and budgets travel, meal time and onward travel to the planned routine point at shift start. On other maps this point can be a rest location. Neither preference guarantees completion.

| Six runs, 4,320 h required | Covered and attended h | Vacant h | Pay | Travel h on shift | Critical h on shift | Critical h village | Harvest lots |
|---|---:|---:|---:|---:|---:|---:|---:|
| One | 1,129.33 | 2,880 | 4,380 | 16.08 | 0 | 2,140.42 | 9,486 |
| Pair | 3,488.67 | 0 | 8,626 | 35.17 | 1.83 | 2,033.58 | 9,332 |
| Three | 3,574.25 | 0 | 13,140 | 51.50 | 3.58 | 1,064.25 | 9,785 |
| Pair with handoff | 3,515.42 | 0 | 8,605 | 45.75 | 0.17 | 1,771.75 | 9,516 |
| Pair with meal | 3,539.75 | 0 | 8,648 | 31.67 | 6.67 | 1,415.75 | 9,445 |

The pair works 12-hour shifts versus eight for one or three. Worker 9's harvest fell from 461 to 21 lots on joining. Worker 10's fell from 414 to 94 as third guard even as total harvest recovered. Handoff changed 420 choices (13.72 planned travel hours) and raised completed exchanges from 356 to 412, yet attendance fell on four seeds. Meal changed 288 of 343 eligible choices (12.84 planned hours). The pair consumed 1,095 versus 936 rations and spent 28.33 versus 17.75 hours critically hungry across the day. On day 13 of seed 101 they spent an hour hungry on duty with zero misses attributed to hunger.

**Decision.** Keep both preferences experimental. Neither reliably solves its target. Test staggered relief against the same paid pair next, tracking displaced work and individual hunger. Check mixed roles with package authors before changing schedules. These gaps alone cannot establish a population shortage.

### SocialState compaction and social menu hot-path (#2713)

- **Lazy `SocialState::relPool` (`0 -> 4 -> 8 -> 16 -> 32`):** `initSocial()` and `sizeSocialGuest()` leave `relPool` empty (`relOffset == 0`, `relCount == 0`, `relCap == 0`) for unacquainted residents and guests. `upsertRelation()` lazily allocates `InitRelCap = 4` and doubles up to `relationMaxCap(ss, npc)` (`OrdinaryRelCap = 16`, `HubRelCap = 32` via `DutyIsHub`), zero-resetting grown blocks and recycling them through `relFree[0..3]`. `validateSocial` checks power-of-2 bucket sizes, `relationMaxCap` bounds, zero-cap offsets, and pairwise disjoint intervals, and `deserialize()` reconstructs `relFree` from free gaps without changing checkpoint bytes.
- **Dense `FlatMap<K, V>` tables:** Replaced the 6 `std::unordered_map` fields in `SocialState` (`proposals`, `pendingTarget`, `guestOriginTask`, `pairCooldowns`, `stealCooldown`, `merchantFood`) with dense packed `entries` + power-of-2 `buckets` and Knuth Algorithm R backward-shift deletion (0 heap allocations when empty, unambiguous `erase(const K&)` vs `erase(const_iterator)` safe during pruning loops, order-independent `operator==`).
- **`O(qt)` candidate gathering, travel memoization, & `RowNeedMemo` propagation:** `appendSocialOptions` uses `thread_local` generation-stamped `candStamp`/`bfsStamp` vectors, a stack-allocated 128-slot `WalkMemo` + `Nearby::Index::findPointCm` + `component` fast-path (replacing `appendSocialOptions`' `walkTimeBetween` calls while keeping the helper for `traceStoreAccess`), and `RowNeedMemo` levels. `buildRow` populates `memo.now`, `memo.decay`, and `memo.under` on `SameSecondCache` hits, and `scoreSocialOption` consumes `decay` directly from `teacherScores`.
- **Verification:** `gothic-society-social-contract` verifies lazy `relPool`, `relFree` reuse & `deserialize()` gap recovery, `validateSocial` rejection cases, 5,000+-op `FlatMap` differential fuzz vs `std::unordered_map`, 256-NPC sparse `Sim` copy parity, 512-waypoint `O(qt)` BFS & `candStamp` oracle parity + 0-alloc steady state, multi-component `WalkMemo`/`Nearby::Index` parity + 0-alloc steady state, and `RowNeedMemo`/`SameSecondCache` hit parity.

### Seller prices (#2961)

**Prediction.** [Sanders' grocery study](https://doi.org/10.1287/mksc.2020.0214) models how markdowns shift purchases before spoilage. Here a seller sees receipts and local sales, without an estimated demand curve. A cheaper shelf should help cash-limited buyers, but the bid cap may cut grower earnings. Direct discounts can clear old lots only when partners meet. Reject wider use if hunger grows, spoilage moves to buyers or supplier receipts collapse. Check individual outcomes even when totals improve.

**Mechanism.** In the social contract, 22 of 24 portions allow one more two-portion lot, then refuse another. The legacy multiplier rounds the meal to 6 and the bid to 6. With `--price-trial shelf`, at least half the target, an oldest receipt aged 12 hours and more portions than sold during the last maintenance interval (including zero sales) give a multiplier of 0.8. The meal rounds to 5, pack to 6 and capped bid falls to 4. The tax reserve also depends on that bid. Empty stock or recovered demand removes the markdown. With `direct`, a similarly aged cargo lot and excess over prior direct sales or a cash/capacity refusal on that lot trigger a four-coin quote instead of six or seven. Barter remains possible. Receipt age resets on re-entry. FIFO receipt order requires legacy losses. Contracts and consignments retain agreed terms, peer quotes are checked on arrival and ordinary shop trades still settle at arrival prices.

**Reproduction.** Build the day runner at this revision and a #2950 control on the same sources. In the latter's `social.cpp` remove the assignment to `ss.workLastTick[worker]` in lapseJob and replace the two partial-credit writes under `total<needed` with zero assignments to `job.worked` and `job.creditedUntil`. This retains hiring, traces and personal work. Use that control binary for every arm below. No port or lifetime override. From the repository root with `PYTHONPATH=scripts`, generate each input directory using the following loop.

```python
from pathlib import Path
from society_village import village
from society_worldgen import encode

for seed in (1, 41, 73, 101, 102, 103):
    for layout in ("assigned", "free"):
        folder = Path(f"{layout}-{seed}")
        folder.mkdir()
        for key, value in village(seed, layout == "free", "full").items():
            (folder/key).write_text(encode(value), encoding="utf-8")
```

For each folder run `$CONTROL --world "$folder/world.json" --config "$folder/config.json" --policy teacher --seed "${folder##*-}" --days 365 --summary-only --flows --access --out "$out"` in fresh output directories with no flag, then `--price-trial direct`, `shelf`, `both` separately. Base e825b0967, world v3 and strict v1 (assigned 101 hashes 8323154900f41a35 and 54cbc4fa53c7c51f). `society-prices.csv` records peer payments including zero for barter. Market `max_stock` is the maximum among eligible shops inspected, possibly different from the cheapest shop. A missing route, closed door, rejected payment and no offer are different observations. Unseen customers cannot establish lack of demand.

**Observed.** Six assigned villages pooled through each day. Prices are means per completed meal, pack, crop delivery including freight, and peer lot including barter. Margin is shop receipts less goods purchases (including tools and consignment payouts), sales levy and private coin wages. Receipts per hour divide goods and peer receipts by all sampled work hours. Food hours are the resident median of six coins times hours worked divided by positive earnings before food spending (wages and sales less taxes, purchases of goods and job payments), excluding zero work. Losses count two portions per lost lot.

| Day | Arm | Meal / pack / crop / peer | Margin | Receipts/h | Food h | Critical h | Lost portions |
|---:|---|---|---:|---:|---:|---:|---:|
| 7 | Control | 6.73 / 8.71 / 6.40 / 6.03 | 619 | 1.785 | 2.94 | 5.6 | 1,549 |
| 7 | Direct | 6.60 / 8.58 / 6.41 / 5.94 | 592 | 1.780 | 2.91 | 3.9 | 1,513 |
| 7 | Shelf | 6.52 / 7.97 / 6.16 / 5.91 | 651 | 1.752 | 3.01 | 8.7 | 1,508 |
| 7 | Both | 6.45 / 8.07 / 6.10 / 5.88 | 637 | 1.745 | 3.01 | 6.0 | 1,570 |
| 30 | Control | 6.31 / 8.31 / 6.32 / 6.38 | 4,001 | 1.664 | 3.21 | 1,131 | 6,424 |
| 30 | Direct | 6.26 / 8.28 / 6.34 / 6.23 | 3,915 | 1.657 | 3.13 | 909 | 6,505 |
| 30 | Shelf | 5.65 / 6.76 / 5.20 / 6.30 | 3,994 | 1.502 | 3.41 | 2,074 | 6,549 |
| 30 | Both | 5.66 / 6.85 / 5.29 / 6.18 | 3,907 | 1.529 | 3.42 | 1,422 | 6,469 |
| 365 | Control | 6.21 / 8.25 / 6.24 / 6.61 | 55,242 | 1.645 | 3.06 | 40,436 | 67,088 |
| 365 | Direct | 6.19 / 8.26 / 6.25 / 6.50 | 56,267 | 1.645 | 2.96 | 33,199 | 66,900 |
| 365 | Shelf | 5.45 / 6.60 / 4.98 / 6.60 | 52,008 | 1.478 | 3.32 | 50,153 | 66,058 |
| 365 | Both | 5.39 / 6.53 / 4.92 / 6.45 | 51,006 | 1.486 | 3.32 | 44,623 | 65,658 |

| Losses, day and arm | Raw lots | Personal portions | Shelf | Reserve | Consigned lots | Residents with more hunger |
|---|---:|---:|---:|---:|---:|---:|
| 7 control | 551 | 390 | 45 | 12 | 0 | — |
| 7 direct | 528 | 400 | 45 | 12 | 0 | 10 |
| 7 shelf | 523 | 405 | 45 | 12 | 0 | 9 |
| 7 both | 563 | 385 | 47 | 12 | 0 | 8 |
| 30 control | 2,418 | 1,224 | 316 | 48 | 0 | — |
| 30 direct | 2,431 | 1,280 | 315 | 48 | 0 | 49 |
| 30 shelf | 2,505 | 1,180 | 311 | 48 | 0 | 80 |
| 30 both | 2,420 | 1,264 | 317 | 48 | 0 | 59 |
| 365 control | 26,085 | 10,143 | 4,151 | 624 | 0 | — |
| 365 direct | 25,916 | 10,270 | 4,174 | 624 | 0 | 64 |
| 365 shelf | 26,217 | 9,048 | 3,952 | 624 | 0 | 119 |
| 365 both | 25,769 | 9,352 | 4,144 | 624 | 0 | 107 |

Direct discounts settled 3,080 times. Personal losses rose by 127 portions. The ledger cannot attribute those units to particular purchases. Assigned hunger fell in five seeds but rose from 2,667 to 4,720 hours in 73. With both rules, resident 13 there went from 0.08 to 2,594.42 hours despite working 973 versus 836 hours. Earnings before food fell from 1,430 to −235 coins. Across the six controls 394 critical menus without rations saw an accessible full shelf, 290 without a meal offer. No disconnected path appeared in the unstocked critical menu sample. A stock count alone misses hostility, closures and travel limits.

**Decision.** Reject the shelf rule. Lower retail prices coincided with lower bids and more poverty (6,041 to 8,932 person-days). In free villages annual hunger was 815,921 / 633,106 / 859,069 / 679,205 hours in the same arm order. Carry direct alone into the interaction test, retaining the control for deployment. No annual arm passed #2643 on every seed. All daily balances held at 10,900 and repeating both on assigned 101 matched every CSV. A next test could hold wholesale bids fixed, charging the difference to the shop and stopping on insolvency.

**Failure trace.** In that combined run, resident 13 spent all of day 138 critically hungry. Of 51 critical menus without rations that day, all shops were hostile on 26 and closed or hostile on the other 25. At day 180 the resident still had 45 coins. By year end 240 of 301 harvested lots had spoiled. The matching control recorded just five critical minutes. Check access to a second independent seller before attributing this failure to price alone.

### Work selection (#2962)

**Prediction.** [Jensen's fisheries study](https://files.givewell.org/files/DWDA%202009/Interventions/jensen2007.pdf) links market information to less unsold fish. These villagers have only local beliefs and personal history. If speculative harvesting drives waste, selling inventory or accepting funded work should reduce losses. If legal alternatives are scarce, choice alone may barely change. Reject adoption if shortages, hunger or income among previously poor residents worsen.

Use the [seller price controls](#seller-prices-2961) with unchanged prices and compare with `--work-trial`. The external policy requires memory and private hiring. After Teacher selects work, rank legal alternatives from other work categories by estimated coins per hour. Include travel, waiting and a dwell penalty for switching. Use prior receipts and losses with one assumed success and failure, remembered bids and shortages, family food value, commission and a conservative hour in the field for hires. This is a proxy. Sales menus and rejected deliveries can include tools, barter has zero cash proceeds and actual harvest time depends on skill. Active contracts keep their existing settlement and cancellation rules. Meals, sleep and non-work choices keep Teacher priority.

With `--access`, sum `society-work.csv` through each checkpoint including day zero. Switches compare successive work choices across breaks. A return requires a previous field choice. These counts measure decisions, including interrupted ones. Use the job ledger for completed contracts.

**Results.** Six assigned worlds per arm. The income cohort contains anyone with at least one seven-day poverty flag in the control through that horizon. Net cash is wages and sales less goods, job payments, taxes, food and peer purchases. Transfers, borrowing and changes in stores are outside this measure. Shortage days have fewer than 30 ready portions across the village.

| Day | Arm | Switches | Field exits / returns | Starts / paid | Poor cohort net | Poor person-days | Critical h | Shortage days |
|---:|---|---:|---|---|---:|---:|---:|---:|
| 7 | Teacher | 2,193 | 1,130 / 1,033 | 14 / 7 | No cohort | 0 | 5.6 | 0 |
| 7 | Trial | 2,236 | 1,148 / 1,051 | 20 / 7 | No cohort | 0 | 4.6 | 0 |
| 30 | Teacher | 9,387 | 4,717 / 4,640 | 14 / 7 | −2,028 (62) | 331 | 1,131 | 0 |
| 30 | Trial | 9,351 | 4,694 / 4,618 | 20 / 7 | −1,903 (62) | 246 | 936 | 0 |
| 365 | Teacher | 104,047 | 52,039 / 51,978 | 14 / 7 | −16,005 (124) | 6,041 | 40,436 | 0 |
| 365 | Trial | 104,982 | 52,505 / 52,438 | 20 / 7 | −16,505 (124) | 5,648 | 37,644 | 0 |

Against unchanged prices there were 6,163 overrides. At most 25 distinct residents switched away from a field within a day versus 24 before. This bounds collective movement at daily resolution, without establishing simultaneous departure. Extra starts yielded no extra paid jobs. Contrary to the prediction, harvest rose from 115,131 to 116,882 lots and lost portions from 67,088 to 69,621. Free villages had 1,537 shortage days versus 1,511 despite critical hours falling from 815,921 to 767,644. The contract test isolates a masked alternative, a funded hire, return on a local shortage, a loss history and reserved delivery. Seed 101 repeated byte for byte with strict balances.

**Failure and decision.** Hunger increased for 81 of 180 assigned residents. In seed 41, worker 4 went from 436.5 to 2,589.1 hours. Crop losses rose from 176 of 947 to 293 of 473. Meal purchases fell from 248 to 34. On day 155 all 24 hours were critical. All 54 critical menus without rations encountered hostile or closed sellers. Better pay estimates alone cannot open a closed shop. Reject default use. Test the interaction with direct sales in #2931 and keep the original policy as control. Next isolate a reachable second outlet at fixed prices, measuring the cost in travel and lost work.

### Matched village stability (#2931)

**Protocol.** Keep #2643 unchanged. Every reference year must have positive consumption, gross supply at least 115% of consumption, a positive daily treasury, no missed wages, poverty at most 5% of person-days, average Gini at most 0.75, critical hunger at most 5% of person-time and no increase from opening to closing 30 days. Early cuts are descriptive. All six seeds have already informed development. Reserve 701, 709 and 719 for a later independent check, without opening them to select rules.

Before the interaction test, direct discounts had the lowest total hunger of the price arms. A more attractive outlet might reverse the increase in waste under work selection or simply induce more production. Require lower hunger and losses without worse individual tails, and apply the same viability gates. Keep scenarios with failed gates out of independent transfer. Public storage remains a conditional service estimate under #2929. It can expose potential access, never a measured fall in hunger or lost labor.

**Repeat.** Use the [price trial inputs and commands](#seller-prices-2961) at 2d48b78c3. The first three arms, threshold journals and sweeps used e825b0967. After #2713 the integrated build reproduced the annual flow, resident and job CSVs for all three controls. Price variants at f70b94536 reproduced all 48 original annual CSV sets. Run all twelve worlds per arm. For the pre-work control start with the instrumented #2950 control and replace the body of `if(durationSec<perLot)` in `social.cpp` with `recordFlow(sim,npc,&SocialFlows::supplySlow); return;`. Compare with personal progress alone and the unmodified build with contract credit. Run direct, shelf, both prices and work separately on #2950. Then use `--price-trial direct --work-trial` on #2950 and the unmodified build. Preserve the same input files, 10,900 coins and seed. All arms retain private hiring.

Run `python3 scripts/society_stability.py FOLDER ... > stability.csv` on 365-day access directories. Each cut uses balances at close, cumulative counter differences and daily durations. For storage alone, `scripts/society_storage.py FOLDER --days 30` restricts the budget and events to the prefix. Compare each row with zero rescue to obtain the labor × storage comparison. Pooled poverty counts seven consecutive closes below one base meal with personal and common cash available to that resident. Shared cash cannot be spent twice. This is potential access, not purchasing power for simultaneous meals. Net income and affordability follow the definitions in the preceding trials. Report the count outside the positive-income work sample. Volatility uses the population standard deviation of daily harvest.

Repeat `scripts/society_village.py --profile paired --runner "$DAY" --out village --days 365` and `scripts/society_viability_sweep.py --runner "$DAY" --out sweep` with the unmodified runner. For the three non-price controls omit `--summary-only`, `--flows` and `--access`, sum `society_day_report.critical_seconds(read_journal(path), set(range(30)), 365)` over residents and days, and divide by 3,600. Journal crossings differ slightly from five-minute samples.

**Controls.** The assigned personal-progress arm reproduced 40,436 critical hours, 67,088 lost potential portions and seven paid contracts. In seed 101 resident 21 rose from 2,597.83 to 4,371.83 critical hours. Day 73 had 25 menus with only hostile sellers and 19 with closures or mixed exclusions, all without rations. At year end 302 of 355 lots had spoiled and 20 coins remained. Only two of 10,119 critical menus without rations had a stocked but unaffordable quote. Contract credit left that episode unchanged. Across assigned #2950 worlds 394 such menus saw at least 24 accessible portions and 290 of those lacked a meal offer. Repeated menus are observations, not hours.

The prototype's seed 41 resident 4 went from 809.67 hours before credit to 436.50 with personal credit and 2,231.25 with contract credit. The prototype combined a different plot identity and loss schedule. Its 3,656 hours are not the current control. On day 118 with contract credit all 62 critical menus without rations met hostile or closed sellers. Annual harvest fell from 947 to 549 lots, crop losses rose from 176 to 286 and meal purchases fell from 248 to 39. This was the largest deterioration among 54 assigned residents worse off than under personal credit.

**Other needs.** Exact annual critical person-hours across six villages per layout, rounded.

| Layout and progress | Food | Sleep | Safety | Social | Work | Faith | Leisure | Water |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Assigned, none | 147,518 | 1,387 | 0 | 226 | 136,151 | 0.06 | 115 | 364 |
| Assigned, personal | 40,421 | 1,011 | 0 | 123 | 56,632 | 0 | 18 | 205 |
| Assigned, both | 39,041 | 1,046 | 0 | 123 | 55,271 | 0 | 16 | 219 |
| Free, none | 669,536 | 1,083 | 0 | 762 | 220,770 | 0 | 475 | 452 |
| Free, personal | 815,927 | 16 | 0 | 1,982 | 252,943 | 0 | 1 | 83 |
| Free, both | 811,019 | 18 | 0 | 2,376 | 252,579 | 0 | 1 | 86 |

**Repeat of #2773 and #2643.** For seeds 1, 41 and 73 with contract credit, assigned / free hunger hours totaled about 12,481 / 398,257 with all rules, 552,359 / 621,385 without exchange, 16,772 / 397,199 without hiring and 29,328 / 528,400 without memory. Exchange matters much more than an extra job offer here. Without assigned roles, changing hiring alone left severe hunger.

All six references failed year one. Over five years assigned 1 passed years 2, 3 and 5, assigned 73 only year 5. Neither layout of 41 passed any of ten years. All free villages failed every tested year on poverty, inequality and hunger. Empty treasury missed 67 coins of pay. Recovery under the rolling criterion was confirmed on day 305, versus 186 for concentration and 261 without initial merchants. No exchange or no households failed to recover in-year. The deliberately scarce world failed as expected.

**Matched outcomes.** Six villages per row. Hours use daily samples. Storage shows portions issued from otherwise lost lots in the public replay. With storage off all issued counts and fees are zero. Fees below cover deposits and issues for the year. Every prefix in the replay has its own budget. In assigned 101, seven- and thirty-day replays matched standalone short runs, and the 365-day cut matched the uncapped report.

| Layout and progress | Critical hours at 7 / 30 / 365 days | Storage issues at 7 / 30 / 365 days | Annual fees | Issues to poor residents | Lost portions before rescue |
|---|---|---|---:|---:|---:|
| Assigned, none | 59.9 / 6,932 / 147,580 | 5 / 415 / 1,958 | 2,978 | 945 | 9,249 |
| Assigned, personal | 5.6 / 1,131 / 40,436 | 0 / 173 / 5,516 | 10,134 | 2,111 | 67,088 |
| Assigned, both | 4.1 / 1,283 / 39,050 | 0 / 194 / 5,403 | 10,017 | 1,780 | 68,033 |
| Free, none | 37.4 / 5,273 / 669,542 | 6 / 118 / 5,301 | 7,999 | 3,848 | 21,461 |
| Free, personal | 2.5 / 685 / 815,921 | 0 / 112 / 13,725 | 20,968 | 10,526 | 75,588 |
| Free, both | 2.4 / 717 / 811,012 | 0 / 112 / 13,724 | 20,976 | 10,554 | 75,366 |

The free layout reverses the short-run conclusion. Personal progress helped in month one, yet annual hunger rose by 146,379 hours. Even issuing every eligible public portion in the replay leaves the measured access failure unresolved. For the six assigned villages, original / personal / both lost 2,531 / 26,085 / 26,359 raw lots, 3,466 / 10,143 / 10,511 personal portions, 429 / 4,151 / 4,180 shelf portions, 292 / 624 / 624 reserve portions and zero consigned lots. Goods and peer receipts per work hour rose from 1.106 to 1.645 and 1.651. Job offers / starts / completions fell from 1,473 / 919 / 191 to 43 / 14 / 7 and 23 / 10 / 10. These are menu offers, not unique vacancies. Annual covered seconds fell from 159,128,100 to 156,563,100 and 155,617,200 of 189,216,000 required. Free runs had no required shifts.

**Distribution.** Poverty is in person-days. The last three columns use medians of the six village statistics, unlike the pooled resident median in the price comparison. Negative cash flow can coexist with family transfers.

| Layout and progress | Personal / pooled poor | Poor without rations or funds | Net p10 / median / p90 | Hours per base meal | Daily harvest SD |
|---|---:|---:|---|---:|---:|
| Assigned, none | 14,162 / 7,748 | 6,208 | −1,047.5 / −31.5 / 689 | 4.26 | 7.30 |
| Assigned, personal | 6,041 / 5,095 | 2,018 | −838 / −38.25 / 629 | 3.03 | 5.61 |
| Assigned, both | 5,874 / 4,673 | 1,833 | −810 / −30.75 / 616.5 | 2.91 | 5.52 |
| Free, none | 35,188 / 30,087 | 28,230 | −211 / −14.5 / 55 | 8.33 | 7.52 |
| Free, personal | 42,656 / 41,933 | 38,800 | −176 / −31 / 75 | 11.21 | 11.51 |
| Free, both | 42,763 / 42,080 | 38,940 | −169.5 / −31 / 75 | 11.29 | 11.73 |

**Interaction.** Direct discounts plus work selection, with personal progress in every row. Contract credit is the only difference within each layout. Paid jobs, stage losses and income are observed before storage. The replay has no feedback into seller choices.

| Layout | Contract credit | Critical hours at 7 / 30 / 365 days | Storage issues at 7 / 30 / 365 days | Annual lost portions | Paid jobs | Personal / pooled poor |
|---|---|---|---|---:|---:|---:|
| Assigned | Off | 5.75 / 1,073 / 37,993 | 1 / 170 / 5,355 | 68,558 | 7 | 6,100 / 4,760 |
| Assigned | On | 2.75 / 1,130 / 36,884 | 0 / 191 / 5,346 | 67,444 | 9 | 5,199 / 4,245 |
| Free | Off | 1.92 / 490 / 621,505 | 0 / 88 / 12,538 | 65,272 | 8 | 46,383 / 45,386 |
| Free | On | 1.58 / 809 / 607,758 | 0 / 132 / 12,713 | 65,077 | 9 | 46,309 / 45,166 |

With contract credit the assigned villages lost 25,887 raw lots, 10,823 personal portions, 4,223 shelf portions and 624 reserve portions. Nothing expired on consignment. Goods and peer receipts were 1.655 coins per work hour. Median village meal cost was 2.90 hours of work. Median village net p10 / p50 / p90 was −740.5 / −26.5 / 458. Harvest SD was 5.46. Shops offered 26 jobs, ten started and nine paid. Of 560 critical menus without rations at accessible full shelves, 427 lacked a meal offer. Annual coverage was 161,855,100 of 189,216,000 seconds. Public storage cost 9,780 coins for 5,346 potential portions, 1,675 going to poor residents. Repeating assigned 101 matched all CSVs byte for byte.

Relative to the same personal-only control, 81 residents had more hunger under the pair and 80 under all three rules. These are paired increases, distinct from the absolute maximum in `worst_npc`. With all three, resident 21 in 101 improved to 1,676 hours, but resident 13 in 73 went from five minutes to 2,191 hours. Earnings before food for the latter fell from 1,430 to −74 coins. More work time did not secure access. On day 186 all 24 hours were critical. At 30 of 75 critical menus without rations every seller was hostile. The other 45 also involved closures. By year end, 253 of 348 lots had spoiled and 40 coins remained. Lowering a price cannot unlock these menus.

**Decision for #2644.** Do not transfer the trial policies. None of the combinations cleared the annual reference gates, so none qualified for additional five-year acceptance or the reserved worlds. In assigned villages the combination missed even the direct-only result of 33,199 hours. In free villages it cut hunger while increasing personal poverty versus #2950. Reconcile this with the access failures in #2926 and the hiring shortfall in #2927. The #2643 checks remain mandatory. Return live storage and time displacement to #2645 and mediated access to #2933. Compare one independent outlet against the same villages at fixed prices. Require fewer excluded critical menus without displacing existing deliveries, raising poverty or worsening the worst resident. No package schedule or production policy changes here.

### Buyer access (#3027)

**Question.** Could ranking or the four economic slots hide a valid meal from a hungry resident? That would leave a seller who passes all physical, social, stock and money checks outside the offers. Check every seller at the same instant, then compare with a paid meal by the same resident. A menu is an opportunity to decide, even when the core has only one legal answer.

**Replay.** Use the assigned #2931 controls based on `809b95acd`, 30 people, strict teacher, economic memory, 365 days. Add `--trace R_00021` to `--summary-only --flows --access` for seed 101 with the #2950 personal-only reconstruction above. Use `R_00004` for 41 with contract credit and `R_00013` for 73 with credit and `--work-trial --price-trial direct`. Omit `--trace` to disable both files. Journal tracing is unchanged.

* In `society-sellers.csv`, group by menu. A seller of NoNpc marks no other shop. The point and both affinities, stock, price and overlapping masks come from a stand-only census. Bid and shortage are the buyer's current reports at the predicted point about raw supply. They do not quote a cooked meal. Remote tests physical proximity and blocks menu access with economic memory. Travel excludes the approach already committed (`ahead`), −1 means no route. Compare candidate, inspected, quota and offered with the actual choice and planned walk. Automatic marks a core decision.
* Join `society-buyer.csv` by menu for meal start, failure or payment. The settlement checks availability, cash and stock in order and reports the first failure. The simultaneous census describes the menu only. Sort by elapsed seconds within five-minute drains. Pair critical entry and exit, clip to the day and ignore zero-length intervals. Compare with sampled `critical_person_sec` in `society-residents.csv`. The latter can miss short spells. A paid meal records need levels before and after consumption.

**Results.** In the six assigned #2950 replays, filter `society-market.csv` to critical menus with both ration fields zero and `max_stock >= 24`. Full / no meal offer by seed was 25/18 (1), 22/17 (41), 25/15 (73), 293/219 (101), 1/1 (102), 28/20 (103). Of 394 menus the cheapest inspected accessible shop held the maximum stock in 387. In seven the chosen quote's shop held less than 24. In exactly the 290 menus without an offer, wallet plus household funds fell below that quote. This explains rejection among inspected shops even when quotas overlap. It cannot rule out a cheaper unseen seller across all residents.

Each day below lay inside one continuous critical spell. Both sampled and exact time were 86,400 seconds per day. Both shops (6 and 7) appeared as candidates and refused the buyer in every listed menu. Every menu had some food on a shelf, zero valid sellers and no meal offer. No current bid or shortage report matched the seller points. Ready counts menus with a stocked seller after removing hostility and cash checks while retaining proximity, hours, travel, anchor and quota. No behavior was changed.

| Seed / slot / day | Critical spell in elapsed seconds | Menus / automatic / ready | Funds | Annual starts / paid | Nearest paid menu at shop 6, elapsed seconds | Seller affinity / stock / wallet + family before | Hunger need before → after |
|---|---|---|---|---|---|---|---|
| 101 / 21 / 73 | 6184008–6310170 | 44 / 0 / 9 | 0 | 19 / 19 | 922, 2221349 | +12 / 19 / 8 + 4 | 0.211 → 0.961 |
| 41 / 4 / 118 | 10040560–10289011 | 62 / 24 / 16 | 0 | 39 / 39 | 2367, 6649206 | −3 / 23 / 6 + 0 | 0.665 → 1 |
| 73 / 13 / 186 | 15968249–16140074 | 75 / 0 / 11 | 24 | 54 / 34 | 2717, 7409330 | +5 / 17 / 9 + 0 | 0.358 → 1 |

All three purchases required zero travel and cost six. They occurred much earlier, so they demonstrate feasibility without isolating a treatment effect. All 20 failures after a start in 73/13 reported unavailable. The first instrumentation missed automatic answers in 41. Recording the choice inside the core fixed that gap. All eight replays matched the eight existing CSVs per run byte for byte. Repeating 73/13 also matched both new files.

**Decision.** Reject a larger menu as a remedy for these spells. A refusal change alone leaves two residents penniless. In 73/13 it could unlock at most 11 of 75 repeated decisions at the observed locations, with no guarantee of payment. Investigate the source and duration of hostility (#3030) separately from the free village collapse (#3028). [Jensen's fisheries study](https://academic.oup.com/qje/article-abstract/122/3/879/1879540) motivates testing market information when a trader can redirect a trip. It supplies no evidence that these sellers would accept the buyer. For #3029 compare a trip using only remembered locations against the same seeds. Charge travel time and recheck on arrival. Stop if paid meals do not rise or displaced work, poverty, other critical needs or the worst hunger spell worsen. Preserve the money identity and keep this diagnostic out of the policy.

### Village factors (#3028)

**Prediction.** If losing the field schedule drives the annual reversal, lower harvest should precede lower consumption and restoring it should close most of the gap. If exchange breaks, the extra raw output can coexist with fewer buyers, falling edible inflow and more loss. Treat the comparison with #2950 as retrospective.

**Method.** Run `python3 scripts/society_factors.py --runner "$CONTROL" --out factors` with the personal-only #2950 reconstruction described above. Read `daily.csv` by seed, variant and day. The 48 annual strict teacher runs used the #3020 event queue at `543d48b62`. All eight pre-existing reports in each of 12 full controls matched the archived controls byte for byte. Original and contract-credit free results below use the archived #2962 runs. Each village starts with 30 residents, 900 personal coins, 120 portions and 10,000 treasury coins. The daily ledger includes family balances once and order escrow. Food buyers include barter and consignment. The crop buyer share covers direct shop purchases including contracts.

Paired inputs match in homes, map, six fields, beds, wells, traits, skills, needs and endowments. Free residents stand at home by default. Assigned slots 0–5 have field routines 08–16, 6–7 have merchant IDs and stand on their squares 08–18, and 8–10 share a guard post with the guild duty mapping. Restore each factor alone to free. Only seller + square combines two. Low pay keeps the service assignment and changes the full shift rate from 25 to the minimum legal 1. Expected compensation can change attendance. This comparison cannot identify the effect of an unconditional transfer.

**Cumulative critical person-hours**, six worlds together, rounded to the nearest hour.

| Variant | Day 7 | 30 | 90 | 180 | 365 |
|---|---:|---:|---:|---:|---:|
| Assigned | 6 | 1,131 | 5,739 | 15,914 | 40,436 |
| Free | 2 | 685 | 15,171 | 200,614 | 815,921 |
| Field | 4 | 2,576 | 21,449 | 165,782 | 672,594 |
| Seller | 1 | 997 | 63,427 | 326,672 | 923,291 |
| Square | 3 | 976 | 21,126 | 241,193 | 851,513 |
| Seller + square | 1 | 1,878 | 84,400 | 358,824 | 967,543 |
| Service at 1 | 5 | 1,121 | 14,010 | 54,477 | 241,522 |
| Service at 25 | 5 | 166 | 1,312 | 4,067 | 12,196 |

**Timing.** Compare complete weeks from day 1. Require three consecutive weekly differences in the same direction. Free has less work time, harvest, direct crop sales and ready output than assigned from week one. Buyer-days fall behind from day 22 and hunger becomes consistently higher from day 29. Against the original free control without saved labor, harvest never falls behind for three weeks. Instead ready inflow and buyer-days fall behind together from day 106, when weekly hunger also overtakes the old control. By days 358–364 the personal-only villages still work 5,896 hours, harvest 836 lots, lose 836 and sell zero directly. Only 575 portion equivalents become edible versus 1,162 without saved labor. The result survives contract credit (811,012 annual hunger hours).

**Mechanism.** In days 1–7 free and service at 25 harvest 2,012 and 1,997 lots. At day 28 outside-treasury money including escrow is already 3,498 versus 5,181 coins. By day 175 it is 142 versus 4,979. In that week shops buy 6 versus 348 lots and hunger reaches 21,127 versus 254 hours. Money conservation does not guarantee purchasing power. Compare the same post at 1 and 25. Actual annual shift payments rise from 6,164 to 159,906, while recorded work falls from 343,548 to 332,753 hours. Both service variants improve hunger in every seed. Simply adding the two sellers on the square worsens every seed.

| Annual totals or closing state | Free | Service at 25 | Assigned |
|---|---:|---:|---:|
| Harvest / gross potential portions | 60,653 / 157,704 | 110,442 / 239,266 | 115,131 / 257,747 |
| Ready inflow / final edible stock | 85,044 / 53 | 198,712 / 784 | 205,545 / 813 |
| Crop lots spoiled / sold directly | 36,325 / 3,660 | 20,277 / 17,268 | 26,085 / 28,530 |
| New shops / mean largest daily crop buyer share on trade days | 6 / 100% | 6 / 100% | 0 / 64% |
| Mean daily food buyers / mean closing wallet Gini | 8.00 / .935 | 25.68 / .703 | 25.86 / .702 |
| Work choice switches / household ration withdrawals | 20,532 / 21,855 | 81,020 / 7,967 | 104,047 / 22,107 |
| Poor at year end / worst individual hours | 156 / 6,203 | 8 / 2,583 | 11 / 4,372 |
| Hours per resident by home district 0–3 | 4,518 / 4,553 / 4,601 / 4,459 | 39 / 55 / 115 / 69 | 207 / 161 / 362 / 181 |

**Decision.** Reproduce with free seed 1 alone (148,738 hours, falling to 393 with service at 25). Rank paid service first, field routines a distant second. Reject seller designation and scheduled presence as standalone repairs. One active crop buyer also supports the strongest result. The annual reversal points to blocked conversion and spending, with production declining later. In #3032 isolate the treasury flow before changing roles. Compare actual paid useful work against the same budget and no intervention. Stop if purchases fail to recover, displaced work worsens other needs or losses shift to the poorest district. Even the best arm leaves a 2,583-hour individual tail. Keep the #2644 gates and game package unchanged.

### Remembered meal trips (#3029)

**Prior and prediction.** With economic memory, `merchantAvailable` requires proximity before a meal enters the menu. The existing remote quote is a raw goods bid for suppliers. If buyers lack only a destination, personal observations should unlock paid meals without worsening hunger elsewhere. A stale location or hostile counter predicts wasted walks.

In the archived #3027 seller census, #2950 seed 101 slot 21 had 6,766 critical menus without rations on days 181–365. Both shops were hostile in all, both unaffordable in 535. At least one was remote in 6,697 and awake and stationary in 5,828 (separate counts). Only five menus had bid or shortage information. No path, travel limit or quota exclusion appeared. Distance alone blocked none. The same holds for all 75 menus of 73/13 on day 186 in the combined #2931 experiment. Those are historical comparisons, not the matched intervention.

**Reproduction.** Use the assigned full inputs of #3028, seeds 1, 41, 73, 101, 102, 103. Use the current contract-credit day runner with strict teacher and `--days 365 --summary-only --flows --access`. Pair `--meal-trip control` with `--meal-trip visit`. Omit the option for normal operation. All six controls matched the eight existing #2962 contract reports byte for byte.

In visit only, the stand remembers one stocked counter personally observed in the last day. Critical hunger without a ration or a local offer, funds for the remembered price, travel budget and an economic slot permit a trip. Teacher still chooses. The destination is fixed. Arrival checks the seller, point, availability, relationship, current price, funds and stock. The attempt consumes the observation. No reservation, price change or reputation exemption. This memory lives outside snapshots. The runner does not resume saved trips.

In `society-trips.csv`, count menu offers separately from starts and outcomes. Age is measured at decision in game seconds. Quote is historical, amount at payment is actual. Travel at start is planned. Sleep rows sum five-minute samples per resident. The social contract selects the actual offered walk, changes the shop during transit and checks the arrival handler with empty stock, closure, relocation and a paid control.

| Seed | Starts / paid trips | All paid meals, control → visit | Critical seconds, control → visit |
|---|---:|---:|---:|
| 1 | 65 / 3 | 5,459 → 5,352 | 7,318,500 → 7,866,900 |
| 41 | 70 / 6 | 5,012 → 4,661 | 22,485,300 → 17,005,500 |
| 73 | 84 / 10 | 4,923 → 4,619 | 15,129,000 → 22,460,700 |
| 101 | 180 / 28 | 3,906 → 4,621 | 54,462,300 → 34,509,600 |
| 102 | 97 / 10 | 4,638 → 4,635 | 18,075,600 → 22,176,000 |
| 103 | 137 / 16 | 3,850 → 3,782 | 23,107,800 → 27,869,100 |

**Reject for transfer.** Of 635 offers, 633 started and 73 paid. Sellers had moved in 387 cases and were closed in 173. Planned travel totaled 211,647 seconds. Work rose by 270,300 seconds and sleep fell by 160,800. Paid meals fell by 118 while consumed equivalents including gathering rose by 343.4. Critical hours fell from 39,049.6 to 36,635.5, yet four worlds and 89 of 180 residents worsened. Residents with no successful trial purchase lost 528 paid meals in aggregate. This is a descriptive subgroup selected after treatment.

In 101/21 just one remembered trip paid, while total meals rose from 19 to 66. In 73/13 none paid and meals fell from 49 to 29. Changing earlier decisions changes subsequent interactions. These differences cannot be attributed to individual walks. Preserve the baseline. Investigate hostility in #3030 and predictable attendance in #3031 before adding more travel. Reconsider only if completed meals increase without displacing hunger onto other residents.

### Merchant refusal and reputation (#3030)

**Question.** If the two shops are merely closed, relaxing only their affinity check should yield no extra completed meals. If a reputation penalty is binding, paid exceptions should appear. Reject a policy if it increases hunger or persistent poverty, even with higher sales.

**Provenance.** Use the assigned #3027 controls, #2950 personal-only for 101/21 and #2931 contract credit with work selection and direct prices for 73/13. Temporary instrumentation at `b780d0bec` reproduced the existing eight CSVs of both runs. At `upsertRelation` log elapsed seconds, seller, buyer, current decayed affinity, affinity delta and trust delta. Join a crossing from above −50 to −50 or below to the same second in `passGossipBelief`, the caught branch of Steal or ConflictAccuse. Preserve source minute, subject, object, teller, listener and strength. Direct witness penalties are −25, victim penalties −35 and accepted theft reports −12.

| Buyer → seller | First downward threshold crossing, elapsed seconds | Affinity | Origin |
|---|---:|---|---|
| 101/21 → 7 | 2,144,275 | −45 → −57 | Victim 1 passed the report of the attempt at 2,087,364. Witnesses 0, 3, 8, 20. |
| 101/21 → 6 | 2,924,069 | −44 → −56 | Teller 2 reported the attempt against 0 at 2,911,225. Witnesses 10, 22, 26, 27. |
| 73/13 → 7 | 5,202,019 | −36 → −61 | Witnessed the attempt against 1 alongside 5, 8, 12, 15. |
| 73/13 → 6 | 7,576,520 | −41 → −53 | At 7,555,299 resident 17 accused 13. The story followed 13 → 12 → 1 → 29 → 6, preserving minute 126401. |

The last source was an inference. `ConflictAccuse` can arise from affinity at or below −40. It puts a Theft belief on the accused, who can repeat it. No matching witnessed attempt generated that report. Yet actual attempts also recur. Resident 21 was caught 188 times in 235 attempts, resident 13 was caught 121 times in 231. Each pair crossed downward once and still had affinity −127 immediately before the last recorded update. For unpinned links, decay starts after seven idle days at two points per day. Updates refresh that clock. A paid meal normally adds two points for the seller and three for the buyer. It cannot provide that recovery when refusal prevents payment.

**One event or many?** In copies of the initial state, give 11 a Theft observation about 19 against 22 at strength 255. Pass it to 10, then 12, then back to 10. The weaker return and a second equally strong source 14 were rejected by 10. Total penalty −12. Move the second event seven hours later and the total becomes −24. Keep the same minute but reduce the first source to strength 100 and it is also −24. A stronger account can replace an existing belief and trigger the penalty again. Eviction can also remove the six-hour duplicate check. A teller may pass a belief three times and a new listener gets a fresh count. Major beliefs expire after 14 days.

In 101/21, shops 6 and 7 accepted 829 and 1,090 theft reports with 707 and 751 distinct (subject, object, original minute) keys. In 73/13 the counts were 345 and 1,352 with 276 and 1,215 keys. One key reached shop 7 in 101 eighteen times. These keys approximate incidents. They cannot distinguish replacement from eviction. [Weaver et al.](https://pubmed.ncbi.nlm.nih.gov/17484607/) motivate distinguishing repeated exposure from independent testimony. Their study does not set a simulation penalty.

**Counterfactual.** Rebuild temporary copies of `social.cpp` for six assigned contract-credit controls (1, 41, 73, 101, 102, 103), teacher, 365 days. In the shop loop bypass only the seller affinity check for a single TradeBuyMeal. Keep ordinary quotas, hours, proximity, stock and price. Skip consignment, bulk purchases and supplier actions for this exception. Recheck at settlement, debit full payment before handing over the portion and keep normal relationship updates. The second version also requires seller consent at both checks. Refuse when the seller retains an unexpired nonzero Theft report about this customer dated within the last 4,320 minutes. The risk is that older or evicted reports leave repeat offenders eligible. No loan or global reset.

| Rule | Critical hours by seed in order | Total hours | Meals | Exceptional sales / coins | Poor at close | Stolen coins / portions |
|---|---|---:|---:|---:|---:|---:|
| Unchanged | 2,033 / 6,246 / 4,202 / 15,128 / 5,021 / 6,419 | 39,050 | 27,788 | 0 / 0 | 14 | 24,571 / 1,640 |
| Ignore refusal | 1,224 / 8,940 / 3,944 / 9,996 / 7,738 / 8,761 | 40,602 | 28,409 | 1,006 / 6,263 | 22 | 24,490 / 1,601 |
| Conditional prepayment | 1,767 / 8,809 / 3,628 / 11,717 / 5,783 / 8,360 | 40,063 | 28,901 | 1,010 / 6,249 | 18 | 24,349 / 1,620 |

With consent and contract credit, 101/21 waited 748,344 and 835,478 seconds from the first downward crossing in the intervention arm to the first exceptional payment at shops 6 and 7. A separate combined 73/13 replay took 135,121 and 683,941 seconds. Only six of 1,010 exceptional sales lifted affinity above the threshold. In the unconditional arm the monitored pairs (13 and 21 against 6 and 7 in each seed) crossed back into refusal three times after an exception. With consent none did, but long exclusions remained.

**Decision.** Reject both overrides. The greater number of meals masks losses elsewhere. Keep the reputation system unchanged for now. Test separating inferred accusations from witnessed theft and counting one penalty per incident before changing decay. Preserve independent crimes, seller losses and the original control. Stop if genuine repeat offenses escape consequences or a smaller penalty simply moves hunger to others.

### Shop attendance and voluntary entry (#3031)

**Prediction.** If missed meetings dominate, a predictable hour should increase completed sales and reduce hunger. If one seller's relationships exclude buyers, a second independent seller should serve them without merely taking the incumbent's deliveries. Reject increases in hunger or persistent poverty. No game change.

**Method.** Six full free villages, 30 residents, seeds 1, 41, 73, 101, 102, 103, 365 days, strict teacher with access reports, contract credit at `b780d0bec`. In all three temporary builds return 1 from `priceMultiplier` (meal 6, bulk 8, capped crop bid 6). No lifetime override. The normal `openReplacementShop` stops at a living seller. There is no waiting list or guaranteed service. Count repeated menus separately from payments. Sample shop state every 300 seconds.

* Hour only. At noon a stocked seller free of critical food, water or sleep needs, commitments, anchors and movement can take a one-hour `OverrideActivity` at the home square if travel fits the hour and normal limit. Time includes the walk. The schedule and square are fixed, with no extra buyer knowledge or routing. Of 474 starts, 376.25 sampled hours were stationary and awake there. This tests seller attendance alone.
* Entry only. With one shop, an awake nearby resident can hear a critical buyer with no ration or meal offer and at least six available coins. Require a non-hostile prospective seller. Within 24 hours the first eligible free citizen with at least 20 coins and no cargo or outstanding consignment can open with an empty shelf. Retain their own purse and relations. No unmet request means no new outlet. After seven days without a sale, wait for availability and no reserve, consignment, order or hiring obligations. Charge discarded stock to shelf loss and restore the prior role.

| Six annual runs | Control | Hour | Entry |
|---|---:|---:|---:|
| Critical hours | 637,054 | 683,211 | 859,756 |
| Meals paid / lots delivered | 4,163 / 3,424 | 4,244 / 3,427 | 4,269 / 3,396 |
| Raw / shelf losses | 33,551 / 593 | 34,684 / 581 | 37,988 / 625 |
| Funded critical menus without rations / without offers | 62,047 / 61,765 | 44,535 / 44,166 | 28,542 / 28,296 |
| Menus with offers among prior-day poor menus / those menus | 172 / 1,061,556 | 219 / 1,188,741 | 151 / 1,609,130 |
| Menus with offers despite a hostile seller / menus with hostility | 0 / 245,155 | 0 / 225,756 | 15 / 341,059 |
| Residents poor at close | 152 | 164 | 163 |

In seed 1 the original shop slept for 29,044 of 104,832 samples and moved for 13,977. Its mean stock was 6.36 portions. It was stationary, awake and stocked for 23,558 samples, rising to 27,183 with the hour. The seller's work fell from 1,426 to 1,063 hours and meals rose from 676 to 708. Hunger worsened in every seed except 73 with the hour and in all six with entry.

**Displacement.** Each entry run had exactly one extra opening and one closure. In seed order the original shops' annual trading margins (shop receipts less goods cost and sales tax, before time costs) were 1,017, 985, 1,016, 1,040, 1,042, 1,096 in control. With entry they earned 836, 736, 627, 710, 780, 784. Entrants earned 238, 121, 430, 313, 312, 298. They received 986 crop lots while the original shops lost 1,014. In matched windows including the entire opening day and ending on the last full day before closure, entrants worked 193.3 hours more overall but 53.3 fewer in seed 103. All six resumed work after closure (8,489 hours excluding the closure days).

**Decision.** Neither arm qualifies. Only four critical menus without rations had two meal offers. A smaller funded population can reduce the unmet count even as hunger increases. The proximity test excludes unobserved demand, and the margin excludes implicit labor costs. Check cash circulation in #3032 before revisiting posted hours together with informed buyers. Keep the #2645 transfer boundary.

### Weekly village cash (#3032)

**Prediction.** A levy without returning expenditure should shrink liquid balances while trade is still active. If lack of produce alone causes the collapse, changing the levy should leave turnover depressed. The first six full free contract-credit years come from #2962. Keep the 30 people, policy, seed, private hiring and dynamic prices fixed. Compare two separate temporary builds at `b780d0bec` with that control.

* Waiver. Set only the retail levy in `recordShopSale` to zero instead of integer `(price+4)/8`. This is a diagnostic.
* Delivery reward. Keep the levy. At completion of HelpShareFood, issue six treasury coins to the helper after a real portion moves to someone who was critically hungry, without personal or family rations and with less than six accessible coins. One payment per recipient per game day, with settlement at handoff. Require actual treasury funds and cap total expenditure at 900 per village. No payment for an interrupted transfer or an unfilled request. Use the existing public reward ledger. This tests payment for observed service, without advance job advertising.

**Accounting.** Run `python3 scripts/society_weekly_cash.py --out weekly.csv RUN_DIR ...` on full-year `--summary-only --flows --access` folders. Reconcile all 10,900 coins per world daily, including household cash once and unspent order escrow. Difference cumulative receipts and sum daily durations. Each world reports 52 weeks and day 365 separately. Turnover counts business receipts including intermediary transactions. Idle days have zero such receipts. Idle coin-days count personal balances with neither credits nor debits that day. These measures cannot track the identities of coins.

| Six years of village observations | Control | Waiver | Delivery reward |
|---|---:|---:|---:|
| Sales levy / other tax / public rewards | 5,327 / 0 / 0 | 0 / 0 / 0 | 10,603 / 0 / 5,400 |
| Closing wallets + households | 73 | 5,400 | 197 |
| Turnover / idle village-days | 199,529 / 1,179 | 530,680 / 0 | 422,868 / 390 |
| Idle personal coin-days | 30,764 | 28,076 | 47,327 |
| Meals bought / edible stock at close | 4,197 / 53 | 11,237 / 332 | 8,029 / 58 |
| Critical person-hours / work hours | 811,012 / 301,503 | 143,627 / 296,717 | 355,274 / 297,509 |
| Closing mean wallet Gini / poor residents | .93 / 155 | .94 / 77 | .88 / 151 |
| Residents below six accessible coins at close | 173 | 138 | 166 |

**Sequence.** Combined control liquidity fell from 5,400 to 5,013 by day 7 and 3,937 by day 21. During those three weeks meals rose 320 → 418 → 444 as opening food ran down. In week four sales fell to 362 with 619 edible portions remaining. By day 175 only 134 liquid coins and 60 portions remained, 59 of them on shelves. The last full week saw zero sales. All three arms had zero public work and shift pay, missed wages and clearing. The higher turnover with a waiver reduced hunger in all six seeds. The reward also helped in all six but every village exhausted its allocation, between days 148 and 298. A larger tax base then drained cash again.

**Distribution.** Take the opening bottom decile by accessible funds, including ties. Net income counts earned receipts less food, inputs, hired labor and taxes, excluding theft and household transfers. In week 25 the mean of village group means was +0.16 / +1.85 / +2.03 coins respectively. Only 7/127, 9/48 and 7/38 members could afford a six-coin meal at week end. That price is a purchasing power reference, not a local quote. The populations change as balances diverge.

**For #2647.** Cash loss precedes the collapse but restoring the total does not give everyone a buyer or an income. Reject both as complete repairs. Fund a recurring useful service from realized receipts with a hard reserve and a deadline. Verify the beneficiary and delivery before paying. Guard against repeated claims and ration cycling. Track displacement of private work, bottom-decile access, treasury arrears and hunger against these controls. Stop if the expenditure exhausts available funds or increases exclusion.

### Home cooking (#3033)

**Question.** Can a grower eat an unsold lot? A household can direct new work to the pantry. Neither an unpooled grower nor a family member can process existing cargo at home in this village. The template supplies no kitchen. Treat one usable hearth per home as a counterfactual, with no free inputs or extra shelf life.

**Method.** Stand-only copies of b780d0bec, teacher, contract credit, 30 residents, 365 days, seeds 1/41/73/101/102/103, both layouts. Unmodified decisions reproduced archived control CSVs. Every five minutes, at low food without a personal or household ration, send an available grower with uncommitted food cargo home within the travel limit. This forces uptake when eligible. Exclude sleep, social engagements, merchants, duty groups, tasks, private contracts and consignors. Walk to HOME and spend an hour there in a neutral activity with no stove need bonus. On completion recheck activity, location, ration, commitments and any intervening raw removal. Debit one cargo and goods unit for two personal portions once. Include conversions in stock reconciliation. A vanished activity ends the attempt without output.

| Six annual worlds | Free control | Free hearth | Assigned control | Assigned hearth |
|---|---:|---:|---:|---:|
| Completed batches (pooled cooks) | 0 | 31,844 (14,447) | 0 | 3,580 (511) |
| Critical person-hours | 811,012 | 132,761 | 39,050 | 13,210 |
| Raw cargo lost / consignment lost | 36,212 / 0 | 25,404 / 0 | 26,359 / 0 | 26,426 / 0 |
| Personal / shelf / reserve losses | 2,111 / 675 / 156 | 2,269 / 658 / 199 | 10,511 / 4,180 / 624 | 11,030 / 4,193 / 624 |
| Cargo delivered / goods revenue including tools, excluding wages | 3,674 / 23,574 | 3,590 / 23,324 | 28,806 / 187,201 | 28,860 / 188,296 |
| Peer receipts / mean paid shop price | 141,149 / 6.121 | 157,215 / 6.151 | 391,769 / 6.206 | 381,525 / 6.212 |
| Closing poor residents | 155 | 156 | 14 | 18 |

Completed batches alone cost 31,844 / 3,580 labor hours plus 2,526 / 304 travel hours (free / assigned). Of 38,691 / 4,519 starts, 3,002 / 167 were interrupted, 1,881 / 196 saw spoilage, 1,373 / 454 lost eligibility or stock and 591 / 122 acquired a ration. Legacy losses have no individual dates. In a separate free seed 1 pair with a 24-hour lifetime, 3,694 batches preserved the oldest input timestamp on both portions. Raw cargo / consignment losses fell from 2,264 / 323 to 547 / 236, personal / home losses rose from 2,287 / 2,048 to 2,917 / 2,547 and shelf / reserve losses fell from 34 / 329 to 27 / 282. Critical hours fell from 67,806 to 5,994.

**Decision.** Among residents losing cargo in control, critical hours fell from 786,838 to 120,839 in free and 39,038 to 13,198 in assigned. Nobody worsened in free. In assigned 63 of 167 such owners worsened, as did six of twelve residents with zero control harvest (10.8 → 11.1 hours combined). That group is a proxy for non-growers. Processing helps even without lower raw losses in assigned, but fails the distribution check and leaves severe poverty. Keep it out of acceptance. Test voluntary access to actual equipment and displaced sales before proposing a gameplay action.

### Who sees paid harvest orders? (#3034)

**Hypothesis.** A wider local audience could connect a cash-poor worker to a funded vacancy. Replay the six assigned annual [seller price controls](#seller-prices-2961) on b780d0bec with contract credit and unchanged prices. Compare byte-matched controls to one extra Teacher option within one graph edge of the original posting point. Advertise the posted wage, destination and deadline while the order remains open, only with menu space, no prior economic option in the menu, a positive trip within range and enough time for travel and an eight-hour contract. Recheck on arrival. A notice cannot reserve a vacancy and can be stale during another hire. No change to funding, posting time, field choice or payment.

| Annual totals | Local | With notices |
|---|---:|---:|
| Shop checks / below two portions / funded posts | 4,392 / 12 / 12 | 4,392 / 12 / 12 |
| Distinct orders shown / order-worker pairs | 12 / 18 | 12 / 24 |
| Local / extra menu appearances | 23 / 0 | 19 / 13 |
| Chosen / signed / harvested / delivered and paid | 10 / 10 / 10 / 10 | 14 / 12 / 12 / 11 |
| Escrow locked / paid / refunded | 168 / 70 / 98 | 168 / 77 / 91 |
| Total attempt seconds / coins per hour | 51,594 / 4.88 | 65,500 / 4.23 |
| Peer lots / cargo delivered | 59,387 / 28,806 | 59,786 / 29,000 |
| Critical person-hours | 39,050 | 33,000 |

**Bottleneck.** All posts were on day one. All twelve closed by cancellation in both arms, including partial fills. Independent supply kept every later check above the trigger. Before personal progress, 725 of 1,473 appearances reached wallets below six coins. With personal progress alone, zero of 43 did. With contract credit, zero in either arm fell below six personally or including family funds at display time. The historical funnel in #2927 counted 449 posts, then 13 under personal progress. The work trial on personal progress signed 20 of 22 attempts but paid seven. Replicating offers cannot restore sustained demand.

Each signed worker reached harvest in time. Two extra trips were rejected and one harvested job was cancelled by the shop. Divide actual pay by time from hire choice to settlement, rejection or cancellation including travel, waiting and interruptions. There is no trip charge. This excludes foregone trading income. A meal followed every payment eventually, seven / eight within a day, allowing the same purchase to follow two payments. On seed 41 worker 27 signed at 4,072, collected seven at 9,844 and next bought a meal for seven at 144,020. The wallet already held 44 at signing. Resident 4 still suffered 2,231 hours versus 437 before contract credit, without signing. The day 118 exclusion persisted.

**For #2963.** Reject notices as a poverty intervention. Seed 101 gained 6,257 hours, 103 lost 207 and four were unchanged. Twenty residents worsened. Twenty-one delivered or sold fewer lots (802 fewer combined), despite higher aggregate trade. These differences cannot identify the displaced counterparties. Target real unmet delivery demand and verify a willing solvent buyer before redirecting independent sellers. No new hiring rule ships.

### Separate retail discounts from crop bids (#3035)

**Prediction and test.** If the wholesale cap transmits the discount to growers, protecting their bid should restore receipts but may exhaust the shop. Repeat [#2961](#seller-prices-2961) on b780d0bec with #2950 personal progress only, six annual assigned worlds. For split pricing use the identical shelf trigger. Only in strict goodsPrice compute both rounded retail prices for the proceeds cap using the undiscounted stock multiplier (the goods branch). This also restores the bid used in tax reserves. Keep actual sale prices, levy, escrow, agreements, capacity and arrival cash checks unchanged. No clearing occurred.

Both social contract runs passed. At 22/24 portions, base meal / bid are 6 / 6, one lot fits and a second is refused. After 12 hours without sales the meal / pack / bid become 5 / 6 / 4 under shelf and 5 / 6 / 6 under split. A pack sold for six incurs one coin levy. Its contribution after buying the lot goes from +1 to −1 before freight. There is no reimbursement.

| Annual assigned totals | Base | Shelf | Split | Direct |
|---|---:|---:|---:|---:|
| Mean meal / crop payment | 6.21 / 6.24 | 5.45 / 4.98 | 6.16 / 6.21 | 6.19 / 6.25 |
| Goods and peer receipts per work hour | 1.645 | 1.478 | 1.729 | 1.645 |
| Shop margin / per delivered cargo lot | 55,242 / 1.94 | 52,008 / 1.70 | 54,028 / 1.81 | 56,267 / 1.92 |
| Margin by shop index 6 / 7 | 28,522 / 26,720 | 25,155 / 26,853 | 24,886 / 29,142 | 28,634 / 27,633 |
| Sales rejected for cash / shop-days closing empty of cash | 110 / 274 | 84 / 323 | 236 / 423 | 110 / 252 |
| Meals paid / critical rationless menus with a meal offer | 27,616 / 678 | 27,862 / 960 | 29,176 / 362 | 28,338 / 527 |
| Personal / shelf portions lost | 10,143 / 4,151 | 9,048 / 3,952 | 12,200 / 3,077 | 10,270 / 4,174 |
| Seven-day poor person-days / critical hours | 6,041 / 40,436 | 8,932 / 50,153 | 4,112 / 18,017 | 5,393 / 33,199 |
| Residents with worse hunger than base | — | 119 | 54 | 64 |

Use #2961 margin including tools and wages, divided by cargo deliveries as a throughput measure. The weakest annual split margin was +1,851. Personal losses include other sources and cannot be assigned uniquely to purchases. Menu denominators were 77,373 / 88,931 / 35,686 / 67,313. Different purchases changed stock and hence later discounts.

**Seed 73.** In all four runs the first unavailable sales were at seconds 4,594 for resident 28 and 46,275 for 13. First free cargo losses followed at 172,800 and 86,400 respectively. In base and split, 28 first failed to buy at shop 6 at 178,835 with 16 coins. For 13 this happened at 899,542 with 21 coins versus 1,578,905 with 12. All were unavailable, not cash failures. At 26,348,541 both shops were hostile to 13 despite seven coins in split. Critical hours for 28 / 13 went from 0.25 / 0.08 to 90.42 / 161.92 in split, below shelf's 1,551.50 / 999.75.

**Decision.** Protecting the bid restored aggregate income. It also more than doubled cash rejections relative to base and increased personal waste. Keep this as a research candidate outside #3038 until shop liquidity and individual regressions are addressed. No new price policy ships.

### Feasibility before changing relief (#3036)

**Frozen roster.** Reuse [#2930](#duty-demand-and-relief-2930) group-days. Bound attendance by the minimum of scheduled demand, required time less vacancies, and eligible headcount times shift length (12 hours for pairs, eight otherwise). Only explicit members qualify in mixed groups. This optimistic bound allows perfect phase placement and full payment. A second ceiling also caps each group-day at staffed time less observed uncovered sleep, critical hunger, disconnected route and travel. Hold those misses fixed, allow every other miss to recover. These are bounds, not a reconstruction of individual paid intervals. A meal break can cost more than observed hunger.

| Annual hours, seed 1 | Original demand | Roster ceiling | Fixed misses ceiling | Attended |
|---|---:|---:|---:|---:|
| Explicit posts | 297,840 | 175,200 | 148,982 | 133,002 |
| Mixed | 122,640 | 67,160 | 63,466 | 45,379 |
| Long work | 227,760 | 115,948 | 103,368 | 85,254 |

Both 30-day controls cap at 29,450 of 53,280 hours, or 26,015 / 26,063 with fixed misses. The three annual seeds cap at 358,308 of 648,240, or 315,815 / 315,368 / 316,181 with fixed misses. The 95% target needs 615,828 hours. Even ignoring job type, vacancies alone leave a 183,668-hour shortfall. With frozen eligibility at least 257,520 additional eligible hours are needed. For #2644 distinguish relief for lone guards, qualified post workers in mixed groups and actual night service where only daytime work exists. Preserve the denominator. Faster handoffs alone cannot close this gap.

**Earlier preparation.** Repeat the six 30-day pair worlds on b780d0bec. At the five-minute sample 15 minutes before each guard's own shift, send an awake, stationary, uncommitted guard without a chosen activity to the routine point if reachable within 15 minutes. Wait in a neutral state until the boundary. Keep duty and wage clocks unchanged. A neutral wait earns no coverage or paid overlap. No relief contract or paid break was added. Check actual attendance and hunger separately.

| Pair totals | Control | Preparation |
|---|---:|---:|
| Attendance / required hours | 3,488.67 / 4,320 | 3,598.50 / 4,320 |
| On-shift travel / missed to sleep, h | 35.17 / 29.00 | 29.67 / 19.17 |
| Guard sleep, h | 2,429.00 | 2,427.75 |
| Critical hunger on shift / while serving, h | 1.83 / 1.83 | 0.75 / 0 |
| Village critical hunger, h | 2,033.58 | 1,412.25 |
| Guard / village harvest | 67 / 9,332 | 70 / 9,408 |
| Shift pay / closing treasury | 8,626 / 60,508 | 8,639 / 60,414 |

Of 360 windows, 141 starts reserved up to 35.25 unpaid hours including 4.24 planned travel hours. Only 114 reached the boundary at the point, 27 cancelled or missed it. No vacancy or missed pay. Relative to the single guard, the field cost of assigning relief remains. The pair still lacks 505.5 hours for 95%. Retain preparation as a diagnostic only. This small, fully staffed post cannot validate city transfer.

### Live public stock (#3037)

**Prediction.** The 5,516 potential #2929 issues assume that a lot reaches storage at write-off. Actual journeys and competing trades should reduce reach. Use the same six #2950 assigned years, b780d0bec with personal progress only. The disabled copy matched archived CSVs. The live stand adds four slots at the first square with a 48-hour deadline from deposit. No private claim or reward remains.

At a menu in the last hour before daily loss, a noncritical grower with uncommitted cargo and no sale offer can donate one lot per boundary. A critical resident without a ration or meal offer can take the oldest qualifying portion once per 12 hours. Preserve chosen social trades. This models willingness by a priority rule over remaining activities. It cannot measure a learned preference or identify the exact unit that would otherwise spoil. Reject busy, sleeping, moving, on-duty or committed residents. Require a reachable return within an hour and before the relevant deadline. Reserve the slot exclusively. Walk both ways, spend ten / five minutes handling plus one second at return and recheck availability and funds. Use the engine's proximity test on arrival. Requiring exact point equality in an initial trial caused repeated false timeouts at adjacent points. Discard that trial.

Debit the owner's cargo and goods once on successful return for two portions, or consume one directly (+0.75 food, separate from food_eaten). Pay one treasury coin per completed operation into a separate service account. No payment on interruption. Reconcile each day and verify exclusive locks against the event stream.

| Six annual worlds | Off | Replay estimate | Live |
|---|---:|---:|---:|
| Deposits / portions consumed | 0 / 0 | 4,618 / 5,516 | 4,052 / 5,023 |
| Expired / remaining portions | 0 / 0 | 3,704 / 16 | 3,044 / 37 |
| Fees / trip hours | 0 / 0 | 10,134 / 3,008 | 9,075 / 2,966 |
| Critical hours / poor person-days | 40,436 / 6,041 | unchanged | 9,092 / 5,645 |
| Shop deliveries / peer lots | 28,530 / 59,198 | unchanged | 27,655 / 59,814 |
| Meals purchased / paid hires | 27,616 / 7 | unchanged | 25,812 / 6 |
| Shift pay / attendance hours | 160,975 / 43,490 | unchanged | 160,586 / 43,633 |

**Check.** The live series served 493 fewer portions than replay. Of 5,023 issues, 4,664 went to someone else. Across 4,226 deposit and 5,167 collection starts, 46 interruptions, 68 timeouts and 204 failed rechecks released reservations. Live time includes these failures. Another 4,870 deposit and 14 collection menus encountered competing locks without an alternative slot. No overlapping claim, outstanding lock or missed wage remained. Repeated decisions include 9,367 time exclusions for donors, 3,139 sale offers and 5,330 competing social choices.

**Decision.** Hunger fell in each seed but 48 residents worsened. Lost shop deliveries, fewer paid hires and lower attendance pay matter even as total attendance rose. Do not add the priority rule to #3038. For #2645 test explicit choice against private work and track who bears the opportunity cost.

### Annual transfer decision (#3038)

**Frozen before replay.** No new intervention qualified. Compare personal progress (#2950) and the existing contract credit alone. No extra hours, subsidy, storage, price trial or port. Expect the same opening-day contract divergence and late access failures. Reject that prediction if the same inputs now clear the annual gates. Trips (#3029) lost meals, reputation exceptions (#3030) failed to restore reliable access, extra outlets (#3031) increased hunger and the service budget (#3032) ran out. Home processing (#3033), split bids (#3035) and storage (#3037) shifted costs to other residents. Notices (#3034) never reached poor workers. Preparation (#3036) left a structural staffing deficit.

**Reproduce.** Follow [#2931](#matched-village-stability-2931) with strict Teacher, 30 people, world v3, config v1 and unchanged prices. Current runner sources matched 9560b5e6c. Personal-only uses the b780d0bec reconstruction. In seed order 1, 41, 73, 101, 102, 103 concatenate world.json, config.json, cards.json and skills.json per seed. SHA-256 is `69f1b2f3c50dc9739e9e0eb44b82d6cbc2cbec400e9e3ec3d29a8225e4a3e820` assigned and `83fac1958f0d7c79e44ae968bd3e1a17c8eb02e25a285c9db2911377066d8d62` free. All 24 annual runs matched archived CSVs byte for byte with daily stock checks and 10,900 coins including treasury, homes and escrow. The first changed daily rows were day one in assigned 41, 73, 102 and 103 and day two in free 103. For example, 41/27 harvested at second 7,918 after two visits. Other worlds retained their daily flows.

Repeat [#2773](#paired-village-protocol-2773) with the current runner. Use [the sweep](../scripts/society_viability_sweep.py) score on world rows at 7, 30 and 365 days. Full pairs agreed at all three cuts. Run each CHANGES case with seed 1 and years=1, comparing recovery to assigned 1. Stop before longer runs unless the reference series passes. Keep gross ≥115% of positive consumption, positive treasury daily, no missed pay, mean poverty ≤5%, mean Gini ≤0.75, critical hunger ≤5% of person-time and closing 30 days no worse than opening 30.

| Current assigned seed | Poverty | Gini | Critical hours | First → last month | Last month menus with an offer / critical menus without rations |
|---|---:|---:|---:|---:|---:|
| 1 | 4.34% | .6658 | 2,033 | 121 → 219 | 3 / 347 |
| 41 | 8.79% | .7518 | 6,246 | 289 → 568 | 6 / 1,729 |
| 73 | 8.55% | .7120 | 4,203 | 96 → 351 | 2 / 618 |
| 101 | 13.27% | .7135 | 15,128 | 469 → 1,662 | 42 / 2,908 |
| 102 | 7.04% | .6891 | 5,021 | 168 → 389 | 5 / 659 |
| 103 | 11.66% | .6962 | 6,419 | 140 → 799 | 11 / 1,370 |

**Failure mechanisms.** Every current reference produced at least 135% and kept at least 10,000 treasury coins with no missed pay. The gross measure includes unsold harvest. Assigned 1 failed the trend alone. In 327 of its 347 late menus accessible funds were below six coins. All other assigned seeds also failed poverty, 41 failed inequality and 101 exceeded 13,140 critical hours. Menus facing only hostile shops numbered 481 / 72 / 388 / 195 / 225 respectively in 41 through 103. These are repeated observations and can overlap low funds.

Free produced 171–209% yet failed poverty (61–68%), inequality (.759–.867), hunger and trend everywhere. In each final month at most one of at least 28,981 critical menus without rations included a meal offer. More than 90% had under six accessible coins. With no duty income, levy accumulation and vanishing buyers reinforce each other (#3028, #3032). Preserve exchange. Across the three paired seeds disabling it raised assigned / free hunger from 12,481 / 398,257 to 552,359 / 621,384 hours. Removing hiring alone gave 16,773 / 397,199.

**Distribution.** Personal → contract critical hours were 40,436 → 39,050 assigned and 815,921 → 811,012 free. Respectively 54 and 12 residents worsened. Assigned 41/4 went from 436.50 to 2,231.25 as independent sales collapsed. 73/13 went from 0.08 to 856.67. 101/21 stayed at 4,371.83. See the [refusal traces](#merchant-refusal-and-reputation-3030) for distinct policy contexts. Attendance fell from 43,490 to 43,227 hours assigned and stayed zero without posts in free. Rechecking the archived #2931 journal totals for these matched controls showed less critical work need but more sleep and water deficits in both layouts, and social need rose from 1,982 to 2,376 hours in free. Safety and faith stayed at zero. The worst free food exposure remained 6,203 journal hours for 1/24.

**Stress and decision.** Empty treasury missed 67 coins. No exchange, no memory, no households and deliberate scarcity never confirmed recovery within the year. Extra forage recovered by day 67 yet failed annual hunger. No reference passed in either arm. Skip five and ten years and keep 701, 709 and 719 sealed. Keep #2644 transfer blocked. Return funded service and reputation repair to #2647, physical custody and displacement to #2645 and viable private demand to #2963. Require better access for the excluded residents without draining shop cash or worsening another household before repeating acceptance.

### Civic food service (#3087)

**Question.** Does a designated seller's duty to sell food help residents excluded by personal dislike? [#3030](#merchant-refusal-and-reputation-3030) removed the veto at every shop for one meal and increased total hunger. Try one municipal counter alongside a private one, including ordinary two-portion packs. Expect exceptional purchases when customers have funds but little benefit in a cash drought. Separately test whether recycling actual retail levies into payment for completed aid sustains purchases beyond [#3032](#weekly-village-cash-3032)'s fixed allocation. A funded service still needs a willing helper with food. Reject transfer if late hunger persists, wages fail, or other residents lose access.

**Reproduction.** Use the [#3038](#annual-transfer-decision-3038) contract-credit inputs, six known seeds, 30 residents, strict Teacher, economic memory, exchange and `--days 365 --summary-only --flows --access`. Use a fresh output directory per run. Omit both flags for control. Add each alone and together in assigned. Free has no designated seller, so compare just control and relief.

* `--civic-seller 'R_00006#0'` selects one opening seller by unique world key. Shop 7 and later private entrants retain their veto. City location alone grants no mandate. Check hours, proximity, quota, price, funds and stock as before. Only retail bypasses seller affinity at offer and settlement. Suppliers, consignments, peer trades and hiring retain normal rules. In society-market.csv count meal_paid and stock_paid with reason civic for sales below or at the refusal threshold. Seller traces retain the underlying hostility. The shop keeps its existing till and pays the usual levy.
* `--relief-trial` credits a spending limit with each collected sales levy. This is part of the common treasury, never a second balance. At a successful HelpShareFood handoff, check the recipient's pre-transfer critical food need, absence of personal and household rations, and accessible funds below one base meal. Pay the helper one base meal price (six coins) only if the accumulated unspent levy covers it and the treasury retains its opening 10,000. Limit paid claims to one per recipient per rolling 24 hours. An unfunded transfer remains voluntary and creates no arrears. Reconcile relief_paid (helper, recipient, amount) against public_reward and the weekly cash report.

**Scope.** These independent switches run only in the day runner with access reports. No checkpoint support, municipal ownership, advertising, new jobs or new merchant locations. The experiment pays for observed transfers, without tracking a portion after delivery. A recipient cooldown cannot exclude coordinated sharing across several residents. Full institutions remain in #2647.

**Results.** Six annual worlds per row on f56371231 plus this change. All twelve controls matched the prior contract-credit CSVs byte for byte. A second combined run on assigned 101 matched every CSV. Daily stocks reconciled, each village retained 10,900 coins including homes and escrow, and no wage was missed. The social contract checks private refusal, municipal menus and settlement, actual levies, household means, reserve protection and repeated handoffs.

| Layout and rule | Critical hours at 7 / 30 / 365 days | Meals bought | Levy / rewards | Poor person-days | More hungry / less hungry |
|---|---:|---:|---:|---:|---:|
| Assigned control | 4 / 1,283 / 39,050 | 27,788 | 41,311 / 0 | 5,874 | — |
| Relief | 4 / 1,376 / 36,030 | 28,072 | 41,402 / 2,136 | 5,748 | 86 / 84 |
| Civic seller | 4 / 1,287 / 36,257 | 29,138 | 43,080 / 0 | 6,064 | 80 / 89 |
| Both | 4 / 1,252 / 39,801 | 28,081 | 41,684 / 2,748 | 6,704 | 101 / 75 |
| Free control | 2 / 717 / 811,012 | 4,197 | 5,327 / 0 | 42,763 | — |
| Free relief | 2 / 689 / 108,417 | 10,929 | 14,621 / 11,136 | 17,284 | 0 / 180 |

The first assigned daily divergence was day 6 in seed 1 for the mandate and day 16 in 41 and 73 for relief. The mandate alone enabled 588 meal and 463 pack transactions for 7,503 coins across 21 distinct village customers. With relief those counts rose to 747 and 575. Only seller 6 made these exceptions. Each paid handoff reconciled by helper and no recipient received two paid deliveries within 24 hours. Free first diverged on day 24 in seed 1. Its 1,856 rewards reached 160 helpers, with 157 payments in the last 30 days. Closing liquid funds rose from 73 to 1,915 coins. Yet 126 residents closed below six accessible coins, food theft rose from 1,094 to 2,350 portions and work fell from 301,503 to 295,442 hours.

**Why sales are insufficient.** In assigned 41/4 the mandate raised meal purchases from 39 to 89, yet critical hours grew from 2,231 to 2,693. Of 5,824 critical menus without rations, 5,581 had less than six accessible coins. In 73/13 meal purchases rose from 49 to 101 but help received fell from 44 to 14 portions. In 101/21 hunger fell from 4,372 to 3,494 hours under the mandate and to 2,605 with both. The largest combined deterioration was 41/29 (+1,354 hours). Goods receipts fell from 1,434 to 1,199 and rations consumed (including household withdrawals) from 729 to 465. These are associated changes, not a causal decomposition. Combined assigned attendance fell from 43,227 to 43,199 hours.

**Decision for #2647.** No run cleared all #2643 gates. Free relief kept trade active but mean poverty was still 26.3% and closing hunger totaled 11,793 hours against 689 in the first month. A duty to sell can open a counter without making food affordable. Keep both switches off outside experiments. Next compare a single paid delivery to a verified recipient against payment after verified consumption, holding fees and eligibility fixed. Track delayed payment, theft, lost private sales and the worst resident. Require improved late access and no missed payroll before transfer.

### Municipal meal aid (#3109)

**Prediction.** In #3087 many hungry customers lacked even six coins. Covering the shortfall should unlock purchases. A distant, closed or empty shop still cannot help. Reject transfer if closing hunger grows, payroll fails or other residents lose access. The [USDA WIC split payment example](https://wicworks.fns.usda.gov/sites/default/files/media/document/GeneralFinalRuleFactSheet.pdf) illustrates two payers at checkout. Here the household pays first and the city covers the balance.

**Reproduction.** On 3bd0c81eb plus this change, repeat the assigned #3087 civic seller arm (30 residents, seeds 1, 41, 73, 101, 102, 103). Add `--meal-aid` only for treatment. Omit it for control. Free has no designated seller. The day runner rejects simultaneous `--relief-trial`. No checkpoint or live game support.

**Settlement.** In social.cpp, check critical hunger, no personal or pooled ration, insufficient meal funds and a rolling 24-hour limit per buyer at menu time and again at sale. Only the designated seller's single meal qualifies. Apply the same collected levy limit and opening reserve as #3087 before counting this sale's tax. The shop receives the full price and pays tax once. Match meal_aid to meal_paid by time, buyer and seller. In the cash report public_reward offsets gross food_cost without giving the buyer cash. Compare residents by seed and slot, including those who never claim aid.

**Results.** All six controls matched the #3087 civic CSVs byte for byte, as did a repeat of treatment 101 against its first run. Daily balances reconciled. The first daily difference was day 9 in 101. All 1,222 grants matched completed purchases at shop 6 and buyer reward totals, respecting the cooldown. Of 7,597 coins for these meals, households paid 1,696 and the city paid 5,901 against 44,359 collected in sales levies. No missed pay or reserve breach.

| Six assigned years | Civic | Civic with aid |
|---|---:|---:|
| Critical hours at 7 / 30 / 365 days | 4 / 1,287 / 36,257 | 4 / 1,177 / 30,171 |
| Critical hours in final 30 days | 4,106 | 2,740 |
| Meals purchased / mean gross price | 29,138 / 6.193 | 30,345 / 6.198 |
| Work hours / attended duty hours | 351,096 / 43,540 | 351,121 / 43,488 |
| Poor person-days | 6,064 | 6,197 |
| Annual passes (#2643) | 0/6 | 0/6 |

**Distribution.** Annual hunger fell by 16.8% overall but rose in seeds 1 and 102. Of 87 recipients, 49 improved and 38 worsened. Of the 93 others, 45 improved and 41 worsened. These groups depend on treatment. In 41/4 critical hours fell from 2,693 to 408. In 101/21 they fell from 3,494 to 2,337, still the highest. The largest increase was 41/29, from 352 to 1,633 despite 108 grants and 194 to 213 meal purchases. Rations eaten fell from 659 to 287, household withdrawals from 205 to zero and goods receipts from 1,478 to 1,159. The paired runs cannot isolate which change caused the loss.

**Decision.** Keep aid experimental. Every village ended hungrier than it began and five missed the poverty gate. For #2934 compare the same budget at checkout and via delivery. Track days without family stocks, private purchases and lost sales income for 41/29. Require lower closing hunger without shifting deprivation to other residents before #2647.

### Voluntary home cooking (#3126)

**Prediction.** In [#3109](#municipal-meal-aid-3109), resident 21 in assigned 101 had raw goods and no meal or sale option at all 50 critical menus without rations on day 341. A grower who can turn unsold stock into food should spend less critical time holding raw food. Lost sales or diverted time could leave other households worse off. Reject transfer on displaced hunger or failed annual gates. [Forced cooking](#home-cooking-3033) established feasibility but bypassed the choice.

**Reproduction.** Use the [#3038](#annual-transfer-decision-3038) village inputs on b29734e66 plus this change. Teacher, strict economy, 30 residents, seeds 1, 41, 73, 101, 102, 103. Use `--days 365 --summary-only --flows --access` and separate directories. Compare `--hearth control` with `--hearth cook` in assigned and free. Repeat the assigned pair with `--civic-seller 'R_00006#0' --meal-aid`. Omit `--hearth` for the original runner and CSV schema.

**Decision and settlement.** The inputs have no kitchens. Both arms model one private hearth per HOME_ start point in the day runner. Only cook offers it to an unanchored grower with low food and no personal or shared ration. No automatic diversion of new work. Exclude merchants, duty members, tasks, pending social commitments, private jobs and consignors. The normal Teacher compares the walk, one neutral hour and competing actions. Add the meal hunger term and subtract the remembered supply bid at the field work weight. A busy point blocks the choice. Reserve it during travel and work. An interrupted attempt yields nothing. Recheck ownership, removals and rations before converting one lot into two personal portions. Dated lots must survive the trip and hour and retain their original date. Legacy daily losses lack lot dates. Eating remains a separate action.

Count cook_offer, cook_start (planned travel seconds), cook_failed and cook_done in society-market.csv. The completion reason distinguishes membership of a household at settlement. Reconcile cumulative cooked batches against goods, cargo and personal food. Count the two portions toward ready supply only, since gross production already includes the harvest. Sum daily critical_cargo_sec in society-residents.csv from five-minute samples with cargo and no ration. This lab trial has no checkpoint, live game, fuel, shared kitchen or preservation recipe.

**Checks.** All 18 controls reproduced the archived CSV values outside the added columns. A run without the flag on assigned 101 and a repeat of cooking with aid on 101 matched their references byte for byte. Daily balances closed with no missed wages. Each completion took exactly the planned walk plus 3,600 seconds. Of 3,277 assigned completions without aid, 2,708 included walking and 392 were by household members. A separate free seed 1 year with a 24-hour lifetime completed 3,900 batches and passed daily age and conversion checks. The social contract covers occupied and foreign points, contracted stock, interruption, expiry in transit and preservation of both dates.

| Six years per arm | Critical hours at 7 / 30 / 365 days | Critical hours with raw food and no ration | Poor person-days | Lots to shops / goods and peer receipts | Starts / completions | Annual passes |
|---|---:|---:|---:|---:|---:|---:|
| Assigned | 4 / 1,283 / 39,050 | 13,301 | 5,874 | 28,806 / 578,970 | 0 / 0 | 0 |
| Assigned cooking | 4 / 599 / 15,016 | 2,849 | 6,136 | 28,662 / 568,920 | 3,922 / 3,277 | 0 |
| Free | 2 / 717 / 811,012 | 361,620 | 42,763 | 3,674 / 164,723 | 0 / 0 | 0 |
| Free cooking | 2 / 162 / 134,318 | 19,440 | 41,199 | 3,442 / 178,566 | 37,220 / 30,655 | 0 |
| Assigned municipal aid | 4 / 1,177 / 30,171 | 10,747 | 6,197 | 30,820 / 580,717 | 0 / 0 | 0 |
| Aid and cooking | 4 / 506 / 14,568 | 2,706 | 6,720 | 29,357 / 563,925 | 4,249 / 3,496 | 1 |

**Access.** First daily differences occurred on day 7 in assigned 73 with and without aid and day 12 in free 41. Under aid, 101/21 reproduced the 24 critical hours on day 341. With cooking he completed a batch, ate two portions and spent zero hours critical that day. Earlier choices had already changed his year. His annual critical time fell from 2,337 to 428 hours and he cooked 221 lots. In the aid control he sold 95 of 424 lots against 1,274 of 1,411 for the leading seller 101/2. That seller cooked none and still sold 1,253 with cooking available. Grants fell from 1,222 to 602 across the six worlds.

**Distribution and decision.** All 180 free residents improved but mean poverty remained 62.7%. In assigned, 113 improved and 61 worsened, including five of twelve without a control harvest. The worst change was 41/13 (+774 hours). Receipts fell from 3,588 to 1,386 and household withdrawals from 160 to 57 portions. Aggregate raw losses rose from 26,359 to 26,716 despite lower hunger. With aid, 100 improved and 73 worsened. In 101/29 (+892 hours) household withdrawals fell from 380 to 21 and purchased meals from 257 to 101. These associations do not isolate the effect of household access. Only assigned seed 1 with aid and cooking cleared the annual gates. Keep off by default. In #3127 isolate directing new work to a personal pantry, holding cooking access fixed. Track displaced sales, partners and non-growers before #3131.

### Personal pantry (#3127)

**Prediction.** In [#3109](#municipal-meal-aid-3109), 41/29 lost household access between runs. In [#3126](#voluntary-home-cooking-3126), converting old cargo helped growers but sometimes reduced supply for others. If producing for oneself reduces dependence on a partner, critical time should fall after losing access to a shared pantry. If scarce field time displaces sales instead, buyers may go hungry or growers lose purchasing power. Check both outcomes before transfer.

**Reproduction.** Use the #3126 inputs on 3355ea0f4 plus this change, strict Teacher, 30 residents, seeds 1, 41, 73, 101, 102, 103 and `--days 365 --summary-only --flows --access`. Compare `--pantry control` with `--pantry solo` under each of three conditions. Run assigned and free with `--hearth control`, then both layouts with `--hearth cook`. Separately repeat assigned with `--hearth control --civic-seller 'R_00006#0' --meal-aid`. Omit `--pantry` to disable the trial and its extra resident columns.

**Production.** The Teacher uses the existing household incentive for field work. At settlement, an eligible single grower with fewer than two personal portions directs an uninterrupted field block of at least one hour to personal food. As for pairs, the entire block yields two portions once, replacing commercial output and pay. Ownership uses the existing personal stock and expiry rules. A new pair may contribute existing portions to the pool. Paired eligibility and the split rule are unchanged. This tests a stock threshold, without a new storage building, head of household or preservation bonus.

**Measurement.** Read society-residents.csv by seed and slot. The closing partner is a slot or 4294967295. Difference cumulative solo_work and home_work for production blocks. Both already enter food_made. Subtract split_food and split_gold (gross shares before overflow) from home_food_in and home_gold_in for withdrawals during membership. Compare deposits with withdrawals and returns separately. A common purse cannot identify which partner funded a particular meal. Count personal portions eaten separately from bought meals and gathering. Measure goods and peer receipts before expenses. Do not sum shared balances across partners.

**Results.** Each row sums six years, one per seed. Critical hours are cumulative at days 7, 30 and 365. Prices are means. The last column counts residents with more annual critical hours than in the preceding control, including the subset of net buyers. A control buyer bought more portions and meals than twice their sold cargo, peer and consignment lots.

| Layout and policy | Critical hours | Solo / pair blocks | Portions eaten | Lots / receipts | Work hours | Price | Poor person-days | Worse of 180 / buyers |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Assigned | 4.1 / 1282.8 / 39049.6 | 0 / 5086 | 145700 | 89378 / 578970 | 350579 | 6.206 | 5874 | — |
| + solo | 8.2 / 692.3 / 13795.1 | 8987 / 5629 | 148971 | 81413 / 527162 | 350663 | 6.175 | 5444 | 71 / 18 of 47 |
| Free | 2.4 / 717.3 / 811012.1 | 0 / 9920 | 61894 | 24263 / 164723 | 301503 | 6.121 | 42763 | — |
| + solo | 2.4 / 236.6 / 486462.8 | 16606 / 11798 | 96790 | 23466 / 158648 | 298662 | 6.182 | 42053 | 4 / 1 of 42 |
| Assigned cook | 4.1 / 599 / 15016.3 | 0 / 4991 | 148727 | 87959 / 568920 | 349694 | 6.216 | 6136 | — |
| + solo | 8.2 / 484.2 / 8634.2 | 8127 / 5415 | 150038 | 82434 / 533690 | 350438 | 6.197 | 5350 | 77 / 24 of 48 |
| Free cook | 2.4 / 161.8 / 134318.3 | 0 / 13153 | 133654 | 26234 / 178566 | 296726 | 6.146 | 41199 | — |
| + solo | 2.4 / 107.3 / 112937.9 | 13053 / 13917 | 136895 | 22571 / 152447 | 296652 | 6.191 | 42073 | 68 / 8 of 47 |
| Assigned aid | 3.9 / 1177.2 / 30171.3 | 0 / 5031 | 143493 | 89673 / 580717 | 351121 | 6.198 | 6197 | — |
| + solo | 10.1 / 743 / 12203.8 | 8905 / 5497 | 148865 | 82239 / 532813 | 351031 | 6.192 | 5531 | 73 / 20 of 48 |

**Separation.** Take each resident's first separation with the same partner for the preceding seven days and no partner for the next seven. Exclude the transition day. In assigned controls (55 people), mean weekly critical hours rose from 1.10 to 9.50, work fell from 36.03 to 35.59 hours, receipts from 63.33 to 59.02 and mean accessible closing portions from 4.26 to 1.27. With solo (57 people), the corresponding changes were 1.82 to 3.58, 39.07 to 36.68, 57.35 to 48.60 and 4.03 to 1.45. Fixing the 45 control residents who drew from the pool in the prior week and comparing the same subsequent dates across runs, mean critical hours fell from 11.50 to 4.07 and their former partners' from 6.96 to 3.10. Seven cases worsened in each group. Partners can recur. Pairing, timing and jobs can change, so this comparison cannot isolate the effect of losing a partner.

**Individual accounts.** Replaying the municipal shop without aid, 41/29 received 205 portions and 652 coins, including only three of each on division. Deposits were 118 and one, leaving net support during membership of 84 portions and 648 coins. With aid, enabling solo cut critical hours from 1633.4 to 172.9, but partnered days rose from zero to 350. Ten solo blocks, 91 pair blocks and 302 ordinary withdrawals of food implicate both routes. In contrast, 101/21 with aid had only 14 then 20 partnered days. With 239 solo blocks, consumption rose from 247 to 683 portions and critical hours fell from 2336.7 to 719 despite work falling from 2111.5 to 1548 hours and receipts from 613 to 418.

**Losses.** Assigned 101/23 went from 303 to 663.5 critical hours with no solo blocks. Pair blocks rose from 112 to 144 and net food from the pool including division went from −77 to +15, but lots sold fell from 456 to 373 and receipts from 3000 to 2434. The largest loss was free cook 101/27, from 761.1 to 2204.5 hours. Neither run recorded solo work for this resident. Commercial harvest fell from 424 to zero as the resident became a merchant. Shop revenue rose from zero to 5904, yet portions eaten fell from 661 to 482 and household draws from 242 to 223. Role changes confound direct attribution.

**Checks and decision.** All 30 pairs first diverged in world output on day one. Controls reproduced #3126 on common columns. Assigned 101 repeated byte for byte in both arms. Daily food production equalled twice the sum of solo and pair blocks. Cooking, transfers and coin balances reconciled with no missed wages. A 24-hour shelf-life run also reconciled (free 1, 1857 solo blocks). Input fingerprint is 502065e8c71f8ac35e6de489ed02ea12c3dd8a854a868a2affc9b47359afd59b (SHA-256 of lines from echoing layout, seed and the output of `sha256sum world.json config.json cards.json skills.json | sha256sum` in each input directory, assigned then free in the order above).

Solo reduced annual critical hours by 64.7% assigned and 40.0% free. With cooking already enabled the additional reductions were 42.5% and 15.9%. With aid the reduction was 59.6%. Sales fell in every comparison. Only assigned 102 with solo and assigned 1 with both passed the annual gate (2/30 treatments). Every treatment group accumulated more critical hours in its last month than its first. Keep this experiment off by default under #3038. Test whether earnings cover food in #3128, tracking buyers exposed to lost supply.

### Cumulative village profiles (#3149)

See the [inventory, replay and decision log](society-village.md) for the combined comparison following #3127. Use the accepted village profile for #3128. Transfer remains subject to #3131.

### Paid field hours (#3128)

The [village log](society-village.md#paid-field-hours-3128) compares a funded hour with delivery, including cargo exclusions, pay, losses and food access. The experiment changes only the village lab.

### Wages and external sales (#3129)

[Matched shifts and weekly exports](society-village.md#cash-food-and-mixed-shifts-3129) remained experimental after the annual comparison. See [recurring employment](society-employment.md) for skill, training and demand tests.

### Evening service (#3130)

[Counter experiment](society-village.md#evening-municipal-counter-3130) compares the same municipal shelf with and without a paid evening clerk and checkout aid.
