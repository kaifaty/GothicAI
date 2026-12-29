# Society-core event engine, needs, and decisions

Event-driven `society-core` engine (step 2 + S3), routine parity with the native engine, seven needs, C3 decision menus and policies (`teacher` / `random` / `routine`), CLI runners, contract tests, performance baselines, and world inputs. For the high-level overview, see [society-sim.md](society-sim.md#how-it-works-now).

## Capabilities and engine parity

**`society-core` (step 2)** replays a full day of all 1,053 NPCs from a `society-world` export as an event-driven world matching the engine's native day:

- **Capabilities.** Reads v1, v2, and v3 exports, replays daily routines under engine rules, writes a binary event journal, and records five-minute position marks. Restoring a mid-day snapshot produces a byte-identical journal tail. With a config file, humans track seven needs (below); with a `decisions` section and `teacher` or `random` policy, humans pick activities (below), while `routine` makes no decisions.
- **Engine parity.** Measured across the full world against `npc-day-parity` (`day-headless-full`) for 370 humans: `ZS_*` outside transition windows matches in 99.76% of marks (threshold 95%); position within 10 m matches in 99.77% (threshold 90%; self-propelled states excluded, 99.79% with them included); median transition timing error across 531 transitions is 0.37 game minutes, p90 is 2.17 min (median threshold 2 min). Core v1 previously scored 76.82%, 99.46%, and 3.24 min. For reference, monster states match in 99.94% of marks. See [Report with causes](../reports/society/2026-11-05-routine-parity/README.md).

## Engine routine rules

Each rule is verified against the engine log (constants live in [`society.h`](../Jivat/common/society/society.h)):

- `start`: each NPC begins at `start_waypoint` and immediately executes the routine row valid under `Npc::currentRoutine`; unscheduled NPCs run `start_aistate`.
- State duration runs until `stateEndAt`, matching `Npc::endTime` (typically the row end). The active row can change simultaneously; in a schedule gap, the engine restarts the most recently ended row until the same hour the next day. `StartDelay` = 20 s starts the routine state after the delay once the state ends.
- An NPC walks toward its routine waypoint already in the routine's `ZS_*`, matching the engine. If the target is within `NearPointCm` = 5 m (scripts' `TA_DIST_SELFWP_MAX`) or the row has `waypoint: null`, the NPC executes the state in place.
- Shortest path along waynet edges; travel time is `length / npc_walk_speed * 14.5` rounded to whole game seconds, with no routine running. A point in another connected component of the NPC's graph triggers a `teleported` event.
- `ZS_GOTOBED` at the destination transitions to `ZS_SLEEP` after `SettleDelay` = 15 s (`FollowStates`).
- `start_aistate` restarts every 4 hours from launch. For `ZS_MM_ALLSCHEDULER`, the state is chosen by the `mm_schedule` clock: the first window, or the window containing time in `OnlyRoutine`.

## Needs

Needs (S3 first part; see [setup](society-sim.md#8-setting-file)): humans have seven needs (`food`, `sleep`, `toilet`, `social`, `work`, `faith`, `leisure`), each in `[0, 1]` where `1` is full/rested. With a `decisions` section, `no_needs_guilds` guilds (orcs: 347 humans with needs out of 370) have no needs, and any need lacking a reachable way to satisfy it within the travel budget from routine waypoints is excluded (it neither decays nor enters thresholds; see [below](society-sim.md#solutions-as-done-in-c3)).

- Between occupancy-changing events (`activity_started`, `travel_started`, `arrived`, `teleported`), levels change linearly and clamp to `[0, 1]`. Net change equals decay plus whatever the active `ZS_*` restores while standing rather than walking. Sleep, social, work, faith, and leisure decay only while awake; food and toilet decay while asleep as well.
- Decay per need uses the draft table rate (brief with three user edits), character card multipliers (talkativeness accelerates social decay; without a card all traits default to 3), guild faith weight, and ±15% per-seed noise.
- The exact instant a level crosses the `low` or `critical` threshold is precomputed and scheduled on the event queue with zero ticks. Journal v3 writes `need_threshold`, and marks record levels.
- Under `--policy routine`, needs drive no decisions: behavior is event-for-event identical and the parity contract remains unchanged.
- **Disable switch.** Omit `--config` or set `"needs": []`: the journal and marks match a run without needs byte for byte.
- **Routine deficit baseline.** See [where routine schedules leave needs unmet](../reports/society/2026-11-05-needs-under-routine/README.md): toilet is unmet for nearly everyone (`ZS_PEE` is in the routine of only 2 of 370 humans); food is missing from routines for 319, sleep for 265, leisure for 328, social for 250, work for 185, and prayer for 357. NPCs with a routine matching a need often satisfy it; deficits occur across long gaps between scheduled blocks (one meal per day, 5 h sleep, half-day work).

## Decisions

Decisions (S3; see [implementation details](society-sim.md#solutions-as-done-in-c3) and [report](../reports/society/2026-11-05-teacher-day/README.md)). Humans with routines—excluding protected NPCs, no-needs guilds (orcs), and guards while their active row is a post and `posts_release_for_needs` is off—make decisions at: the start of a free row, reaching `low` during a free row or chosen activity, reaching `critical` during an anchor row, completion of a chosen activity, preemption (a free-row need predicted to turn `critical` in the next anchor row), and hourly retries while a need remains in a danger zone under the current activity.

- **Menus (up to 32 options):** `routine` plus `use` entries from config within 60 game minutes of travel—mobsis, free points, nearest street spot for toilet or ground sleep, and food in own/guild rooms, campfires, or taverns. Options satisfying a `low`, `critical`, or forecasted critical need come first. Masks exclude foreign-owned spots, occupied spots (routines and chosen activities hold reservations), spots beyond the 60-minute total budget including any remaining active travel, forbidden guilds, and—during anchor rows—anything that fails to satisfy the critical need. Choosing outside the mask throws `std::logic_error`.
- **Teacher.** Evaluates Keramati–Gutkin drive reduction versus keeping the routine over the same window (at least 60 min, or travel + 1 h activity + return travel and remaining routine) minus travel cost plus an initiation bonus, sampling via softmax over the top three options using the world RNG. Needs forecasted to go critical are scored on the forecast. `random` picks uniformly among masked options.
- **Enforcement.** The NPC walks to the target and runs the activity state until the need is satisfied—or, in an anchor row, until leaving `critical` (plus `low` hysteresis, `AboveLow`)—bounded between `min_dwell_min` and the activity's maximum duration. A routine NPC holds the place of an activity run in its state (its mobsi or a free point within 8 m); an activity chosen to satisfy a need yields to a routine NPC arriving for a scheduled row ([placement](society-sim.md#solutions-as-done-in-c3)). Events logged in journal v6: `decision_requested`, `action_chosen`, `action_failed`, `activity_finished`, `place_held`, `place_released`. Marks record source and target; snapshots preserve reservations, routine places, and active activities.
- **Disable switch.** `--policy routine` (default) produces byte-identical journals and marks matching `main`.

## Modules and CLI usage

- **Modules.** [`common/society/`](../Jivat/common/society/README.md) (`society-core` library with zero engine includes): `society.h` (public interface and rules), `world.cpp` (export loader, config parser, schedule tape, `stateEndAt`, `startStateAt`), `sim.cpp` (queue rules, needs, Dijkstra, travel waypoints), `decide.cpp` (menus, masks, activity classes, teacher, random policy), `social.h`/`social.cpp` (S6-a social core), `core.h` (shared internals), and `journal.*` (journal v2–v8, marks). Configuration files: [`data/society/config.json`](../data/society/config.json) and [`data/society/social_config.json`](../data/society/social_config.json). CLI runner: `Jivat/game/societyday.cpp`; contracts: `Jivat/tests/society_core_contract.cpp` and `Jivat/tests/society_social_contract.cpp`; engine parity checker: [`scripts/society_parity.py`](../scripts/society_parity.py); needs report: [`scripts/society_needs_report.py`](../scripts/society_needs_report.py); day report: [`scripts/society_day_report.py`](../scripts/society_day_report.py).
- **How to run.**
  - `gothic-society-day --world <export> --out <dir> [--days N] [--seed S] [--config data/society/config.json] [--policy routine|teacher|random]` writes `society-day.journal` and `society-marks.csv` ([format](society-sim.md#journal-and-notes-v3)) and prints daily summaries (`--config` is required for needs and `teacher`/`random`).
  - Day report: `python3 scripts/society_day_report.py --world <export> --config data/society/config.json --tool <gothic-society-day> --out <dir> [--check]`.
  - Needs report: `python3 scripts/society_needs_report.py --world <export> --config data/society/config.json --tool <gothic-society-day> --out <dir>` runs 1-day and 7-day baselines into `needs.md` and `needs.json`.
  - Engine parity: `python3 scripts/society_parity.py --world <export> --core <core_dir> --engine <npc_day_parity_dir> --out report.md --json report.json [--check]` (use a run without `--config`; parity mode does not read v3 journals with needs). The reference engine day on NAS is `/mnt/shared/gothic-ai/headless-bench/runs/day-headless-full`.

## Contract verification (`gothic-society-core-contract`)

`gothic-society-core-contract` (`EXCLUDE_FROM_ALL`; on Mac: `~/.codex/checks/gothic/mac-contract.sh . gothic-society-core-contract`) verifies:

- **Routine rules and parity:** Checks rules on a synthetic 4-NPC world (schedule hole, midnight row, walking speed, monster schedules, sleep), runs `gothic-body-runner --society-export` on game data and compares counts against runner output, then simulates a full day checking all 370 humans at every mark:
  - 325 scheduled humans are in `Npc::currentRoutine` and in the end-rule state (or asleep);
  - each is either in transit, at the waypoint, within 5 m of it, or at a spot where the row's waypoint is `null`;
  - 45 unscheduled humans remain at `start_waypoint` in `start_aistate`.
  - Also checks byte-identical replay and mid-day snapshots, speed budgets, and 7-day CLI execution.
- **Decision places and policies:** On an 11-NPC synthetic world checks place reservations (routine bed/free point locked, released to waiter, chosen activity yielding to incoming routine occupant within capacity, occupied seats not hiding farther permitted seats, up to 4 permitted activity places in menu, total travel budget including remaining transit, anchor activity ending `AboveLow`), plus masked decision replay and teacher lookahead rollback. On game data: `routine` produces zero decisions event-for-event and mark-for-mark; under `teacher`, non-deciding NPCs (protected, erratic monsters) match event-for-event; replay and snapshots match byte-for-byte; invalid choice outside the mask throws before modifying state; teacher day runs `< 0.5 s`; 7-day `--policy teacher` completes cleanly.
- **Needs:** On a small noise-free world tests character and guild multipliers, recovery only while standing, sleep decay only while awake, seven threshold crossings within ±1 s, byte-identical empty-needs journal, ±15% seed-dependent noise, and rejection of four invalid configs with error messages. On game data: a config with empty `needs` matches a config-less journal/marks byte-for-byte; every human routine state exists in the config table; stripping `need_threshold` events and need columns matches a needs-free run; every person's levels recompute cleanly from journal events without missing any crossing to 4 decimal places clamped to `[0, 1]`; replay, snapshots, and 7-day runs pass with needs enabled.

## Performance (Mac M1 Pro under load, single thread)

- Routine-only world day: 1.6–3.0 ms cold path cache, 0.7–0.9 ms warm cache, 11,320 events (13–17M events/s); exceeds the 0.1 s design target by 50x (contract fails above 1 s).
- With needs: 8.8 ms cold cache, 2.2 ms warm cache (20-day median), 14,816 events (3,496 `need_threshold`); with C3 decision rates: 2.5 ms cold / 1.6 ms warm, 14,718 events (3,398 `need_threshold`). Contract fails above 0.5 s (the target for needs + teacher).
- With C3 teacher: 45–222 ms in contract (cold/warm cache on quiet/busy Mac), 80–114 ms/day in CLI, 31k–40k events and ~3,400–3,700 decisions/day ([report](../reports/society/2026-11-05-teacher-day/README.md)); `random` policy runs in 134–193 ms/day.

## Limitations

- Need and decision parameters remain a draft brief with presenter adjustments ([needs](../reports/society/2026-11-05-needs-under-routine/README.md#decisions-on-draft-numbers), [decisions](../reports/society/2026-11-05-teacher-day/README.md#corrections-to-the-figures-first-run)). Maximum critical-need hours and weekly anchor-adherence thresholds are not yet met: posts do not release, free beds are scarce, and 44 NPCs have fewer than 2 free hours ([report](../reports/society/2026-11-05-teacher-day/README.md)).
- 49 needs across 37 humans have no reachable satisfaction within a 1-hour travel budget (e.g. faith for 14 peasants, leisure/faith for Water Mages, work for bandits)—content gaps listed in the report.
- The base S3 menu has no conversations, tasks, or money/inventory accounting (see [society-social-economy.md](society-social-economy.md) for S6-a additions).
- Teacher uses `libm` `exp`, so journals are deterministic on a single host architecture.
- Open design question: whether guards should remain on post without food or sleep. No safety need and no fishing leisure yet. Orcs remain no-needs humans.
- The core does not model hero-triggered plot scenes: in the engine, Lester talks to the hero starting at 10:28 (155 marks outside transition windows). Ship guards on decks often do not reach their points within a 10-minute row.
- State end delays use a single constant in `society-core`, whereas in the engine exit delay depends on state (42 s from bed, 701 s after sparring).
- For free points and mobsis, the core tracks only ownership/reservation while the NPC stays at the routine waypoint; in the engine, 89.6% of marks are within 3 m and 99.5% within 8 m.
- The teacher treats a window's routine as a single active row and does not account for mid-window routine switches and travel to a new waypoint.

## Core inputs and benchmark baselines

- **`society-world` v3:** `gothic-body-runner --world NEWWORLD.ZEN --society-export <path>` exports waynet nodes/edges, free points, all mobsis with owners, room ownership for points/objects, and 1,053 NPCs with day-log keys, 08:00 day-0 schedules, `start_aistate`, walk speeds, and monster windows. Verified by `gothic-society-export-contract`; see [format](society-sim.md#format-v3).
- **Ownership in `NEWWORLD`:** 296 named rooms, 78 with an NPC or guild owner (`GIL_PUBLIC` is not treated as an owner). The export contract resolves 13 room names matching NPC instances, 283 unowned names, 0 ambiguous matches, and 0 unresolved guilds. Of 170 beds (`BEDHIGH`), 79 have room-derived ownership (mobsi beds themselves have no direct owner). Of 107 NPCs with `ZS_GOTOBED`/`ZS_SLEEP`, 54 sleep spots lie in their own or guild rooms (counted once per person). Native contracts and selected Python tests verify with exit code `0`.
- **[`data/society/protected.json`](../data/society/protected.json):** 57 NPCs (44 `plot`, 14 `post`, 1 both), updated by [`scripts/society_protected.py`](../scripts/society_protected.py) from the story graph and `StoryGuard` rules (excluding dynamic guides/companions). Loaded via the `decisions` config section; in Khorinis, 21 of the 57 entries exist (20 humans).
- **Engine day baseline:** `TA_*` routines and `ZS_*` states for all 1,053 NPCs (~370 humans); see [`world-streaming.md`](world-streaming.md).
- **`npc-day-parity` bench:** full-world day in 18.1 min on `dev-ubuntu` and 25.9 min on Ryzen, logged every 5 game minutes ([measurement](../reports/compute/2026-11-02-headless-bench/README.md)).
- **`SCENARIO=places` world export:** 370 scheduled humans ([`day_people.json`](../evals/npc-decisions/day_people.json)), 384 places, and 5,213 points ([`places.json`](../server/src/gothic_ai/gamedata/places.json)).
- **Small networks:** executed in the engine via [`SmallNet`](../Jivat/common/nets/smallnet.h) and trained on Ryzen via `gq`, alongside P30 and navigation models.
