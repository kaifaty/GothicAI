# Event ownership of the far-flung Society (population phase 1+2)

Date: 2026-11-27. Status: Party approved by user ("Yes, launch"), design in operation. Code `main` `161b53ba2`. Continues [architecture 10k](../2026-11-26-npc-10k-logical/README.md) and [scale-measuring](../2026-11-26-npc-scale/README.md).

## Goal

The far NPC (outside and near-range) belongs to the Society event core: native `Npc::tick` is skipped, the schedule/movement/waiting is conducted according to events, posture and physics are restored upon awakening. The native engine owns the hero, the near zone, combat, interactions and everything visible.

Basic numbers (phase 0): engine on 10k ~20,9 frame, 99% — `Npc::tick` (Simplified 87%, Full 13%);  7 ms postures, step Jolt 1,4 ms; Society-the test bench loses the day 11 053 NPC for 0,31 s 36% long-distance on the native physical path (fallback supports).

## Acceptance

- `npcscale 10k` (hero One: The)price of the frame is significantly lower than 20,9 s; the target target of the game is ≤33 ms/frame (real time), the intermediate gain is fixed by the number, even if the goal is not achieved in one game.
- Daily parity (`npc-day-parity`, -6c, `--require-journal-identical true` tolerances): behavior does not change; for Society NPC position/state in tolerances.
- Awakening contracts: frame/shadow, hero approach, hit/precise hit, script/bridge command, schedule, point release, loss of support. Pose ready for the first visible frame.
- City pair (market/forest, perf OFF→ON): no regression;  D verdict for city in force (near active Full-tier native).
- Overhead bindings (eligibility + bridge sleep interest) measured by 10k and called.
- The default switch is OFF; inclusion - the decision of the user.

## Budget run (preliminary, specified after the design)

-  0: A/B of the existing permanent pilot on 10k (OFF/ON) — 2 run dev-ubuntu ~30 min it sets the code part what the (machine already gives you, where it is gap).
- Code part: 1 daily parity (pair) + 1 npcscale 10k + 1 town-couple in measure ~4 run-through; repeat only when there is a difference in noise.
- Over budget – ask the user with the number of runs and minutes.

## Design

### How it works today (code map)

 Society — **shadow**: It never writes state/position `Npc`. Possession of = skip the native tick while the core model coincides with the native state (eligibility), and awakening by model/timeline/camera events.

- Permanent pilot: `JIVAT_SOCIETY_PILOT_WIDE=1` + `_EARLY=1` (`persistentEnabled`, `societyprojection.h:35`). Admission – stationary forms only: `ZS_STAND_GUARDING/WP`, crossed arms, stable `ZS_SIT_BENCH/CHAIR/THRONE`, standing waiting at the point of order (Stage::Wait). Gates `Npc::societyRoutineBlocker` (`npc_routine.cpp:187-250`), `World::societyVisibilityBlocker` (>60 m, outside of the frustum+shadow, `world.cpp:497-525`), `SocietyProjection::holdRoutine` (`societyprojection.cpp:425-483`).
- Tick pass: `worldobjects_npctick.cpp:272-283` — `societyEarly && AiFar2 && societyHoldsRoutineAfterTick && trySocietyEarlyTick` → `++societySkipped`, persistent → `sleepSocietyNpc`, `continue`. Sleeping NPC does not reach `Npc::tick` (at all `nativeNpcMask`). Remains: Dogon posture, logical body/shadow, politics, capsule, FpLock/waiting subscription.
- Awakening: Camera/approximation (`updateInterest`, policy change), model events (`advanceSimulation`: RoutineEntry/TravelStarted/Arrived/ActivityStarted/Teleported), timing (`runDeadlines`), native-hook `Npc::wakeSociety` (startState/setTarget/aiPush/setPosition/perception/noise/interactive etc.), release of the point (`FpLock::release`), saving/resetting time.
- Route-pilot (`_ROUTE`): the only walking path, but hard-to-cut on `PAL_238_RITTER#0` and `NW_CITY_PALCAMP_03→10` route, single mode only, and **tick-free** is only gatelit native graph artist (`stepSocietyWaypoint→implSimpleGoTo`). Position moves nativ.
- Binding: `World::startSocietyProjection(clockRate)` (`world.cpp:410`) reads v3 upload from `JIVAT_SOCIETY_WORLD`, compares world/base/time/list NPC (`bind`); the null projection is the entirely native path. Overhead binding (D4): eligibility+bridge sleep + interest ~0,093 ms/frame with ~69 sleepers; sleepy.

### Gaps for 10k (which is not owned)

- **Coming**:  `model_moving` (`societyprojection.cpp:434`), Approach/WalkToPoint stage and non-empty `go2` block; walking `supportsSocietyActivity`. 36% long-range walking - native physical fallback support.
- **Waiting in line for mobsi/points**: standing waiting at the point is owned passively, but the queue (armor / capacity / displacement) is native; routine-only queue core does not model (this is decisions mode, the pilot is prohibited). Mob-timer-holders.
- **Smalltalk, mobsi-classes (cook/stove/pray), fight, sleep at the campfire/bed** — not possessed (no event-record, body gate, weapon/target). Sleep is a separate resting-body mechanism.
- The discharge must coincide at the start; for the spawn bench, you need to unload the living world at the time of the pilot’s start.

### Increments

**Increment 1 (this one PR): bench- switch + A/B pilot-in-existence 10k.** The `society start <name>` team builds the live world offload and atomically launches the permanent pilot at the same game time (without a world step between export and launch - fresh reconciliation `startTime==now`).  `society-npc-far.bench` (ON) vs. the option without `society start` (OFF). The goal is to measure how much existing machinery is already saving on the 10k (stationary-owned subset), overhead binding 10kand the proportion of unsupported states. Bench-only, playing paths do not change (pilot after flag, switched off by default). The number puts the framework of the following increments.

** 2 increment (next batch): possession of far-flung graph.** Generalize route- pilot from one actor to all distant graph-going, whose transition coincides with the model (TravelStartedtarget==dest), and skip the native tick, leaving an easy passage of movement by the graph artist the position (is moved by the native - parity). Awakening: Arrival, Approach, Frame, Obstacle/Lost of Support (→Native Physics), Term. The contract of support: the graph holds the support abstractly, physics only when awakened. Acceptance: parity of positions in tolerances -6c, npcscale 10k price falls by the share of the.

** 3 Increment: Event queues of waiting.** Ownership of waiting at /mobsi points with event retention through space vacancy capacity (/ armor leads the kernel or native subscription without frame-by-frame repetitions). Requires decisions/kernel queue solutions – separate design. Smalltalk/mobsi-one class, one with parity (as D4 event executor).

### Disable switch

Pilot behind existing `JIVAT_SOCIETY_PILOT_WIDE/_EARLY` flags, by default OFF.  1 increment does not add a flag (bench command includes existing flags).  2–3 increments - behind the same switch; default Enablement – User Decision After Acceptance.

## Journal and increment result 1

- 2026-11-27, Mac-sanity: `society start` includes a permanent mid-run (100 spawn, 1153 total): "permanent pilot active", selected=305. First attempt without `GROUP` gave "projection inactive" — `selectPilot` requires NPC or GROUP, WIDE can only be read in the group branch;  `GROUP=32` added (as in the D1 recipe).
- 2026-11-27, A/B on dev-ubuntu (10kHero One, the window 46 personnel build FRAME_PROFILE=ON, `society-npc-far` ON vs. no-option `society start` OFF):

| ms/frame | OFF | ON | Δ |
|---|---:|---:|---:|
| world_logic | 19 419 | 22 529 | **+3 110** |
| npc_simplified_tick | 16 903 | 19 609 | +2 706 |
| npc_full_tick | 2 508 | 2 912 | +404 |
| npc_policy / parallel_animation / physics | 6,7 / 6,9 / 1,4 | 6,8 / 7,0 / 1,4 | ~0 |

Counters ON: `selected=8225` (wide), `society_npc_tick_skipped` **0,3/frame** (from 9085 ticking Simplified), `npc_simplified_native` 3256 (as OFF), histogram of life is identical to OFF (SMALLTALK 4056, GUARDING 2056, SIT_CHAIR 2007, COOK_STOVE 2006). Behavior unchanged (histogram parity), no gain.

** 1 Increment Verdict: Existing shadow Ownership Society on 10k negatively (+3,1 s/frame 0,3 pass).** Cause (D4 barrier amplified by scale):
1.  wide Admission selects 8225 candidates, but frame-by-frame gates (`societyRoutineBlocker` + `holdRoutine` + `trySocietyEarlyTick`) cut off almost all crowds: Walking (`model_moving`, Approach, `go2`), smalltalk (no event-record), mobsi-queues (timer), disputed points (deadline/lock). Possessing stationary subset is small and in the transient is blocked by gestures / deadlines.
2. Eligibility executed by ** `Npc::tick` is perpetually per candidate** → O(8225) expensive checks → +2,7 with Simplified. Overhead linear on candidates and not paid for by passes.
3. Designed Pilot Winnings – Sustainable Stationary Winnings NPC long intervals (D1: −8,5% Tics/Day at 1053, ~130 Checks/Framework, overhead 0,093 ms). On 10k overhead ~3 s, and the passable proportion is small even in the steady (mode degenerate queues smalltalk/mobsi they hold the majority in unsupported states).

**The investigation for the party.** The 2 increment "to generalize the route pilot to the walking ones" in the current shadow-match architecture does not solve the problem: eligibility will remain frame-by-frame O (candidates), and the going ones require the exact match of the model of each transition. Lever for 10k requires a change of architecture: event tolerance (not frame-by-frame scan) + kernel **lead** distant NPC (position/state), not shadow matching, with native anchoring on awakening. This is a Mass redesign (B lever from [cpu-architecture](../2026-11-26-cpu-architecture/README.md)), a separate big project outside of this batch. The decision on direction is up to the user.

Artifacts: `/Users/kaifat/.local/share/gothic-ai-main/society-far-ownership-bench/` (`ab-on/`, `ab-off/` — frameprofile.csv, stats, logs; `sanity2/`).

## Limitations

- Cheap - Meaningful 10k content-based ~1000 NPC queue off; the game makes simulations cheap, scaling content is a separate task.
- Urban 8 ms not treated (D verdict): Near-Active Full-tier Native.
- Invisibility by construction: simplification only out of frame; visible LOD (N4) remains rejected.
- Unsupported states (smalltalk, mobsi transitions, combat) remain native; conservative tolerance.
