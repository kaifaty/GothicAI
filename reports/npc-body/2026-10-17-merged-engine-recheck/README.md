#  9.3 Stage after merging with main: lockstep, realtime and new native base

17 october 2026, Ryzen 9 3950X. After the merging of the branch of the fighting body with main (PR #153: Jolt,
physical NPC) runner re-assembled and verified in three ways:

- 64 + 64 delayed P30 duels in realtime driver gate;
- the same duels in the lockstep collector;
- complete gate.

 P30 strength in lockstep on 2048 duels after merger described in plan (9.3).

**Outcome.**

- **Lockstep makes the same decisions as realtime.** None of the 128 duels went unchallenged
  realtime, matched up 128. The lockstep score can still be transferred to realtime.
- ** realtime failures have become much more frequent.**  runner step on the new engine is longer at about 4,6 ms:
  median 25,3 ms vs 20,7 ms at 33,3 ms, and in the first second of the fight - 29 ms. The window
  the team manages to the next step, compressed to 2–4 ms.  100 commands from 2361 are therefore rejected as
  obsolete (before the merger of 1 from the 2194). Tick to tick with lockstep matched 25 from 64 open duels and 15 from
  64 on the wall (before the 64 merger and 63).
- **According to the gate P30 procedure, the new engine passes all thresholds, except for the load 4 NPC.** There's a share
  neural control of 0,918 at the threshold of 0,95 (on the old engine 0,986). The same reason: in a world with
  four NPC -managed teams are more likely to be late for ticking.
- **Native-the base for the next gate is set up.** This is a new benchmark native-off and run
  `stage9-rt-eval-v5`. Native-the new engine episodes match the old ones only in 46 from 95
  that the old base is no longer good.

## What's going on

- **Runner.**  `aa13181f` Committ, head PR #153. The engine and body code are the same as the one in the current one
  main.
  - Consolidated on Ryzen in a separate `~/gothic-ai/body-api-merged` folder, the previous `body-api` build is not
    touched.
  - `gothic-body-runner` `2af9cd46…`, `libJivat.a` `1a15fb62…`.
  - `JIVAT_PHYSICS_THREADS=0` default.
  - Tests resolver: 12 from 12.
- **Model.** P30 (`edcb77c3…`, `~/gothic-ai/body/models/p30`, hey `working`).
- **Realtime.** [`body-stage9-duels.sh`](../../../scripts/body-stage9-duels.sh) `realtime`, same
  64 delayed duels (seed 90000–90063) and configurations that
  [report gate P30](../2026-10-16-gate-r3m-p30/README.md#duels-in-realtime-p30): open-area
  `near_wall`, `JIVAT_BODY_SCRIPT_RNG=isolated`.
- **Lockstep.** [`body_rl_collect.py`](../../../scripts/body_rl_collect.py) `--keep-journals
  --temperature 0 --seed-start 90000 --episodes 64 --workers 16` (и `--geometry near_wall`), later
  [`body_schedule_equivalence.py`](../../../scripts/body_schedule_equivalence.py).
- **Procedure gate.**
  -  `stage9-rt-eval-v5` run is like `stage9-rt-eval-v4` (P30), only runner and name changed
    run-through ([configuration](../../../evals/npc-body/stage9-rt-eval-v5/)).
  - Frozen code - code v4.
  - Phase: setup, shadow, realtime, realtime-reaction, load, screening.
  - Comparison:
    [`body_stage9_gate_compare.py`](../../../scripts/body_stage9_gate_compare.py) `--gate
    stage8-final-gate-v16 --baseline stage9-rt-eval-v4 --candidate stage9-rt-eval-v5`.
- All runs were run under the common `body-simulation.lock` lock before the transition to Ryzen  `gq`.

## Lockstep against realtime

| | Open, prior to merger | Open, after | By the wall, up to | By the wall, after |
|---|---:|---:|---:|---:|
| Tick to tick | 64/64 | 25/64 | 63/64 | 15/64 |
| Split up after the crash realtime | 0 | 39 | 1 | 49 |
| **Spread out without a hitch** | **0** | **0** | **0** | **0** |
| Same outcome | 64 | 64 | 64 | 64 |
| Rejected teams realtime | 0 from 1136 | 50 from 1209 | 1 from 1058 | 50 from 1152 |
| Late teams | 0 | 8 | 0 | 5 |
| Surveys that have seen more than one tick | 1 | 81 | 20 | 72 |

Each discrepancy begins with a realtime failure that lockstep cannot replicate:

- team rejected (`stale_observation`);
- team picked up on tick later;
- the survey saw several tics at once.

The outcome of the duel doesn't change. But HP in realtime now a little lower than in lockstep: 289,4 against
293,7 in the open arena, 281,4 vs. 285,9.

## Why realtime Fails More Often

The gate driver waits for the next tick, runs the model and arbitrage, and sends the command
approximately through 2,8 ms after observation. Runner he reads commands only between steps. If the next
the move started before the team came in, it cites outdated surveillance. Then runner hers
rejects, and the driver decides again on the following observation.

| P30, open-area | Before the merger | After | After, the Jolt = 4 (16 duels streams) |
|---|---:|---:|---:|
| Step (from time to end), median, MS: first second / further | 24,6 / 20,7 | 29,1 / 25,3 | 28,8 / 25,0 |
| — p95, MS: first second/further | 26,6 / 24,0 | 31,4 / 28,5 | 30,8 / 28,2 |
| Window to next step, p5, MS: first second / further | 6,5 / 9,4 | 2,0 / 4,8 | 2,4 / 5,1 |
| — median, MS: first second/next | 8,7 / 12,6 | 4,3 / 8,0 | 4,5 / 8,2 |
| Rejected teams | 0 | 50 from 1209 | 2  289 (without streams on the same duels - 22 from the same duels 327) |

- **The tics themselves remained flat:** p99  36 ms interval, no delays greater than 45 ms. Slower
  each step, not individual.
- **The disruptions are concentrated at the start of the fight.**  50 deviations in the open arena 32 account for the first
  episode command, 16 for the first second, later only 2. The first second is the hardest step,
  and the window there is in the median 4,3 ms.
- ** Jolt streams are almost not shortened** (−0,3 ms). So, the extra time is consistent
  work, not a parallel step of physics. Diagnostic deviations are less, 2 vs 22. But the window
  it grew by only 0,2–0,5 ms, so there is no inference from this in 16 duels. Besides, the streams break
  fork-reset and the general schedule with lockstep.
- **What is more expensive is not measured.** Candidates:
  - updating the physical characters of the two NPC - Jolt they go on consecutively;
  - new main systems are working at every step of the way.

## The power of P30 on the new engine

| | Realtime merger | Realtime after | Lockstep up to | Lockstep after |
|---|---:|---:|---:|---:|
| Open Arena: Winnings | 64/64 | 64/64 | 64/64 | 64/64 |
| — HP from 300 | 294,0 | 289,4 | 294,0 | 293,7 |
| — damageless | 55 | 50 | | |
| — win-win | 10,0 s | 10,3 s | | |
| — neural control, minimum | 1,0 | 0,833 | | |
| — duels 0,95 | 0 | 29 | | |
| By the wall: wins | 64/64 | 64/64 | 64/64 | 64/64 |
| — HP from 300 | 282,5 | 281,4 | 282,5 | 285,9 |
| — damageless | 43 | 44 | | |
| — win-win | 9,9 s | 10,0 s | | |
| — neural control, minimum | 0,941 | 0,857 | | |
| — duels 0,95 | 1 | 29 | | |
| Fallback | 0 | 0 | | |

The rejected team reduces the share of neural control in the duel: it has 15–25 solutions, and one of them is the same
lost team gives 0,94–0,96. This is how 29 duels are scored below 0,95.

##  gate procedure on the new engine

| | P30, arch-engine (v4) | P30, new-engine (v5) | Threshold |
|---|---:|---:|---:|
| Normal realtime: neural control (min) | 1,0 | 1,0 | ≥ 0,95 |
| — model step / collector → send / observation → arbitration p95, ms | 1,19 / 1,63 / 2,88 | 1,29 / 1,67 / 3,02 | 5 / 20 / 100 |
| Protective response: collector → send / obs → arbitration p95, MS | 7,07 / 8,63 | 7,61 / 9,22 | ≤ 20 / ≤ 100 |
| Block after swing, play MS (hit window) | 66 (166) | 66 (166) | window-wise |
| **The load 4 NPC: neural control (min)** | 0,986 | **0,918** | ≥ 0,95 |
| — model step / collector → send / obs → arbitration p95, ms | 1,11 / 3,71 / 5,68 | 1,17 / 5,49 / 36,6 | 5 / 20 / 100 |
| — drop-off | 1–2 | 9–12 | |
| Runtime fallback | 0 | 0 | 0 |
| Screening: success against native, p.p. (duel) | +55 | +45 | ≥ −15 |
| Screening: distance / attack / block / duels | 20 · 20 · 20 · 20 from 20 | 20 · 20 · 20 · 20 from 20 | |
| Screening-duel: HP P30 | 280,1 | 283,6 | |
| Screening-duels: victories native | 9/20 | 11/20 | |

- **The threshold is broken only in load.** All four repetitions give 0,918–0,940. With four
  physical NPC the next step is even harder: observation → arbitration p95 grew 5,7 up to 36,6 but before
  threshold in 100 ms is far away.
- **The rest of the thresholds are passed.** In realtime, two episodes of neutral block lost one each
  a the team (share of 0,889 and 0,5). The block in the threshold of ordinary realtime is not included in the gate v16.
- **Native he got stronger in a duel:** 11 wins from 20 vs 9. Therefore, the difference in P30 success with native
  decreased from +55 to +45 p.

## New native database

**1. Reference native-off.**

- Setup gate compares the fresh native-off record with the stage reference 3
  (`body-headless/runs/stage3-v1/native-off`, arch-engine). Native-off — three-dual
  test bench, seed 17, 29 and 43.
- On the new runner, the recording differs from the standard: the duration of 14,1 / 15,6 / 23,6 with became 21,3 /
  18,4 / 21,3 s the order of events of another.  setup of any gate on the new engine would fall.
- New benchmark – the first entry of native-off on the new runner: `~/gothic-ai/body/data/native-base-v1/native-off`.
  She made her first attempt setup v5; it's preserved as `setup-probe-vs-stage3`.
- The setup re-recorded native-off again, and the record matched the 0 score on 418, 365 and QQ
  406 check-up.

**2. Native-phase-out gate.**

- The v5 run gives 95 native episodes: shadow 1, realtime 8, 2, screening 80, load 4.
- The old engine was matched by 46 from 95: shadow 0/1, realtime 4/8, reaction 2/2, screening 40/80,
  load 0/4. On the old engine, repeat gate gave 95 from 95 (v4 against gate v16).

**3. How to use the base base for the next gate procedure.**

```sh
GOTHIC_BODY_SSH=ryzen GOTHIC_BODY_ENGINE=gothic-ai/body-api-merged \
GOTHIC_BODY_PREPARE_CODE=gothic-ai/<замороженный код gate с новым именем прогона> \
GOTHIC_BODY_NATIVE_REFERENCE=gothic-ai/body/data/native-base-v1/native-off \
  scripts/body-bc-remote.sh prepare <run>   # затем setup, shadow, realtime, realtime-reaction, load, screening-reaction
python3 body_stage9_gate_compare.py --gate stage8-final-gate-v16 --baseline stage9-rt-eval-v5 \
  --candidate <run> --output <compare.json>
```

- **Checking the base:** `native replay` must show the 95 from 95. Then GRU episodes of the candidate
  comparison with P30 on the same engine.
- **Code freeze:** v5 freezes the v4 code with configurations
  [`stage9-rt-eval-v5`](../../../evals/npc-body/stage9-rt-eval-v5/), copy
  `~/gothic-ai/body/rl/gate-v5-code`.
- **New engine assembly - new base:**  runner requires you to write native-off again and run it
  gate.
- **Repeatability:** the fact that 95 native-episode phases are repeated on the new engine will check the first phase
  next-procedure. Until the replay is checked, only native-off.

## Script changes

- **[`body-bc-remote.sh`](../../../scripts/body-bc-remote.sh)** I got three variables, the values of
  default:
  - `GOTHIC_BODY_ENGINE` — engine folder (sources, assembly and provenance);
  - `GOTHIC_BODY_PREPARE_CODE` — what code is frozen `prepare`;
  - `GOTHIC_BODY_NATIVE_REFERENCE` — standard native-off  setup.
- **[`body-stage9-duels.sh`](../../../scripts/body-stage9-duels.sh)** got `DUELS_ENGINE`:
  the engine that is recorded with `DUELS_RUNNER`.
- **[`body_stage9_gate_compare.py`](../../../scripts/body_stage9_gate_compare.py)** got
  `--baseline` (what is the procedure to soar with) and counting the matching native episodes.
  On the old v4 vs gate v16 data, the 95 count is given from the 95.

## Limitations and what's next

- **The main finding is realtime failures on the new engine.**  gate is failing to meet the load threshold.
  Perhaps the same thing awaits the 10 stage if the policy service receives observations in the same way.
  It is worth checking the load run stage 10.
- **Mode of work to follow:**
  1. step-figure runner ([`body-runner-gdb-sample.sh`](../../../scripts/body-runner-gdb-sample.sh));
  2. squash;
  3. repeat realtime duels and gate.

  The 0,95 threshold cannot be lowered.
- **Lockstep slower.** Collector on 64 duels (16) workman 11,7 instead 8,0 s
  Before the next rounds of RL, the bandwidth should be measured
  (`scripts/body_sim_bench.py`).
- Force P30 still visible only in lockstep on 2048 duels, and in realtime - on 128 duels
  strong models almost always win.

**Data on Ryzen.**

- Build: `~/gothic-ai/body-api-merged` (`source`, `build`, `provenance`).
- Realtime: `~/gothic-ai/body/rl/rt-duels-v3` (`p30`, `p30-wall`, `p30-jolt4-first16`, comparison
  arch-engine).
- Lockstep: `~/gothic-ai/body/rl/merged-p30-rtcheck-{open,near_wall}` with `equivalence.json`.
- Native-base: `~/gothic-ai/body/data/native-base-v1` and run `~/gothic-ai/body/data/stage9-rt-eval-v5`.
- Comparison gate: `~/gothic-ai/body/rl/gate-compare-v5/compare-v4-v5.json`.

A brief summary — [summary.json](summary.json).
