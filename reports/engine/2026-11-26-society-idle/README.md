# D1.  idle NPC Event Simulation: Permanent Ownership Parity Society

Date: 2026-11-26.  1 game - experiment, engine code does not change. Continues [architecture CPU](../2026-11-26-cpu-architecture/README.md) (lever D) and [ CPU NPC 24 November](../2026-11-24-npc-cpu-research.md).

## Goal

Check whether the Society (`JIVAT_SOCIETY_PILOT_WIDE=1` + `JIVAT_SOCIETY_PILOT_EARLY=1`) **daily-book** keeps a permanent possession against the same binary without Society, and measure its price by zone. This is a crucial experiment before packing the D lever "to default": if parity is not identical, first completeness of awakening contracts, packing later.

## What's there

Permanent pilot designed and tested on Mac ([journal society-sim](../../../docs/society-sim.md#plan-and-log), 25 November): Society owns standing/seated people all over the map, the engine skips their native tick and posture calculation until it is needed. Awakening: schedule and gestures (`runDeadlines`), model events (line change, move, arrival), hero/camera interest by cell (`updateInterest`), native hooks `Npc::wakeSociety` (perception, classes, routine, movement, visual, attributes, interactive, combat, teams VM).  CPU measurements on Mac: P50/P95 NPC 2,017/2,594 → 1,886/2,432 ms y sea-sea 2,347/3,203 → 2,110/2,816 silk; peak return poses 5,7 ms P95.

What is not: daily parity of the engine with permanent ownership enabled (core 99,76% bench parity is another gate), inclusion without external unloading of `society-world` and without pilot variables, combat e2e with the enabled mode, Ryzen prices by zones.

## Approach

One worktree `society-idle` build ( = `main` `f0a7a723a`, LTO is enabled in both runs) two screenless daily `npc-day-parity` runs on dev-ubuntu in batch, parallel:

- **OFF (control):** variableless Society;
- **ON:** `JIVAT_SOCIETY_WORLD=<выгрузка в OUT>`, `JIVAT_SOCIETY_PILOT_GROUP=32`, `JIVAT_SOCIETY_PILOT_WIDE=1`, `JIVAT_SOCIETY_PILOT_EARLY=1`, solutions are turned off (`CONFIG`/`WEIGHTS` is empty). The v3 upload is generated on the host by the same runner and the same base before running (`scripts/ryzen.sh remote_bench`: no file inside the OUT → `gothic-body-runner --society-export`). The transport only loads the script, so unloading is done on the spot; the rest of the benches are not affected by the hook.

Comparison: `scripts/npc_day_parity.py OFF ON --tolerances scripts/bench/npc-day-parity.tolerances-6c.json --require-journal-identical true --require-done true --require-full-length true`. Price - for `npc-day-cost.csv` zones of both runs (tics Full/Simplified, MS / tick of the world), not for personnel p50.

## Criteria for party admission 1

1. The journal is identical by byte (all sample fields except tier and all events), both runs completed at full length.
2. The number of really missed tics and NPC held is visible in the ON run logs; returns coincide with events.
3. The price of the zones is recorded in this note; packaging decision is made by number.

If parity is not identical: the first divergent sample/event is parsed to the cause (awakening contract, order, RNG gestures), the fix is a separate batch with the same gate.

## Budget

2 screenless run on dev-ubuntu (batch, over 4 stream), limit 75 min each, actually ~18–26 min; generation of ~10 unloading with. Comparison by Mac. Repeat only when discrepancies in noise level or test bench failure.

## Limitations

- The pilot only takes people with a supported event schedule; monsters and unsupported classes are routinely used (including the idle wheel `NpcSimTick`).
- Unloading must coincide with the base and starting hours; for downloaded saves, the projection is restored from the `society` section or not turned on. Packaging "default" should remove dependence on the external file (generation in the engine at the start of the world) - a separate batch after parity.
- Profile CSV pilot in this batch is not written: diagnostic timers overstate the price; counters and transitions are visible in game.log.

## Party results 1

**OFF vs ON daily parity is identical.** Both runs on dev-ubuntu, one base `fab0e9d2b263`, one binar ( `f0a7a723a` + LTO), seed 73106, 1440 min, 289 samples 304 028 NPC samples: ZS/TA/HP/ 100%,  0/0/0 m positions, ZS 100% starts without bias, all gates pass (exit 0). Wall: OFF 509 s, ON 504 s. Artifacts: `.bench/parity-on`, `.bench/parity-off` (worktree society-control), report `.bench/parity-compare.md`.

**But the big win didn't come in:** in the daily scenario (the hero stands in the valley at the Xardas Tower) - 0 passes native tick (`Society group early tick`), 0 sleepers; Society it only keeps the order (28 576 retentions, model is the same 370/370). In the urban scenario `society-npc-city` on the same binar mechanism works: 113 NPC pass, 69 sleeper (`.bench/society-city-on`). So, some native gate `trySocietyEarlyTick` in the daily scenario does not pass anyone; diagnostics of the cause counters is running (`.bench/parity-diag`, temporarily, the diagnostic code is removed to the slug).

**Diagnosis (refined).** The `Society group early tick` log is written only with open profile CSV, so in the ON run without CSV, the gaps were not visible. The magazine counters show: ON missed **15,96 tic (−8,5%)** vs OFF (188,23 → 172,27 million), parity is byte identical. The mechanism works, but only for NPC, which ticks every frame (not falling under cadence 30 Hz). Diagnostics of meters (`.bench/parity-diag`, 180 s): of 48,4 million checks of early tick **48,3 million rejections `holdsRoutineAfterTick`** and only 54 thousand reach native gates; 128 NPC sleep.

**root:** continuous `sample()` resets `heldPoints` of the NPC held on any frame where its `tickRoutine` was not executed. NPC  cadence 30 Hz ticks once in the ~4 frame: the retention taken on the due-tic is reset on the next frame, and the early tick check (up to `npc.tick`) always sees the reset retention. `retainDeferredSocietyRoutine` he does not save, but he does not save. City bench worked because `watch player` shuts down cadence - everyone ticks every frame.

**Retention correction (implemented and verified, then rejected - see the result):** continuous retention is reset only after a real assessment (`holdRoutine` called and refused) and not on frames without evaluation. Per-actor flag `groupEvaluated` (reset in the `sample()`); the cycle of liberation in a constant mode misses the unappreciated; non-permanent regime unchanged. The edit removes the retention barrier for cadence-NPC, but sleep still does not unlock (gate 6, see the bottom line) and adds overhead retain revaluation - alone negative, rolled back.

## Revised budget to (be confirmed to the user)

In fact spent: 5 runs (~30 min queue): pair OFF/ON, city ON, unsuccessful city start (v55 save), 180 diagnosis with. Next on a pure binar (diagnostics removed):

1. A pair of daily parity OFF/ON edited - 2 run dev-ubuntu batch in parallel ~8,5 mins each (~10 mins wall + assembly ~2 min). Gate: Byte-identical magazine.
2. Price by zone `society-npc-city` and `society-npc-forest` OFF/ON with frameprofile — 4 run on ~1 min.
3. Fight with mode on: `society-melee-handoff` — 1 run ~2 min.

Total ~8 runs, ~25 min queue.

##  1 game result: price deviation, editing not poured

**Parity with editing - byte identical** (`.bench/parity-on-fix`  `parity-off-2`, exit 0, 304 028 samples). Daily tick counter: ON 172,24 million vs OFF 188,23 million (−8,5%) – omissions are, behavior does not change.

**Price by zone (dev-ubuntu, frame-profile build, average MS/frame, all script frames):**

| Zone | City OFF → ON(editing) | Forest OFF → ON(editing) |
|---|---:|---:|
| NPC tick wall (full+simplified) | 1,458 → 1,527 (**+0,069**) | 1,537 → 1,576 (**+0,039**) |
| animation pass | 0,509 → 0,530 (+0,021) | 0,504 → 0,505 (+0,001) |
| world_logic | 1,831 → 1,920 (+0,089) | 1,907 → 1,965 (+0,058) |

**Attribution (city, same OFF):** baseman = NPC tick 1,506 (+0,048), world_logic 1,895 (+0,063); ON-edited = 1,527 / 1,920. That's right **the current pilot is negative on the dev-ubuntu**, the edit adds more ~+0,02 ms (retain- reassessment of retained cadence-NPC frame). The Mac 25 win of November (P50 −0,13/−0,24 ms) on the measurement platform is not played.

**Reason.** Sleep is blocked by gate `needsLayerPoseUpdate()` (`pendingLayerPose || blendingLayerPose`): in distant invisible NPC, the animated passage misses the pose  pending is hanging from the start and not cleared → `trySocietyEarlyTick` fails (diagnosis 69,5 thousand failures of gates 6 vs 27 thousand gates 1 "gesture" and 3,3 thousand gates 14).  ~128 sleepers from 225 selected - already cheap. Overhead projection (advance/sample/interest, eligibility, retain) exceeds the skip savings.  ~0,8–1 ms score from **failed** study: barrier - long-range NPC posture, not routine retention.

**Decision (according to the rule "price below the threshold – do not implement"):** retention correction (`groupEvaluated`) **rolled back** It is semantically true, but alone negative and does not unlock sleep.  1 = `main` engine, no behaviour changes. Only measuring harnes is infused (see below). Diagnosis removed.

**Next capacious step (separate study, not started):**  6 gate - deposition / cleaning of the pending layer of the posture in the proven invisible long-range NPC so sleep does not freeze the work of the layer (the mechanism of `societyPoseSuspended`/`deferSocietyAnimation`/`resumePose` already catches up with the posture to awakening). This overlaps with animated LOD and requires its parity gate and view check; retention will be required with it.  D "does not give a" win before the default.

**Beyond the task:** `society-melee-handoff`  dev-ubuntu falls off "the departing melee swing did not land exactly once" and with Society, and without (main) - pre-existing fixture failure on this host (Mac 24 November was held). Not fixed. Combat safety for D confirmed by byte daily parity hero (all day in combat, magazine identical).

**Harnes (inlit):** `scripts/ryzen.sh` — generation of Society upload inside the OUT on the remote host (`remote_bench`) and enable `JIVAT_ENABLE_FRAME_PROFILE` for `society-npc-*.bench` (without this bench, prices are not written frameprofile). `scripts/bench/README.md` — description A/B. Artifacts of running: `.bench/parity-*`, `.bench/price-*`, `.bench/combat-melee-*`, `.bench/society-city-on`.
