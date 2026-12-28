#  9.1: The speed of the simulation Ryzen

15 october 2026 of the year Ryzen 9 3950X (16 cores/ 32 flow, Ubuntu 26.04). Measurements —
 [`scripts/body_sim_bench.py`](../../../scripts/body_sim_bench.py) test bench: native duels
arena in lockstep, no model. The goal of 9.1 is not less than 50 solutions / with the total value of the — **achieved**:
 90 solutions/s with 16 parallel runner.

## Starting point

Lockstep-screening gate v16 (240 playing)time was only faster in 1,4×
real, the network solved about 2,5 once per second in a duel (≈1,8 decision per game
second,) reset — 1,6 s Taking into account the discharges - about 1 decision / s on runner.

## Where the tick goes (one runner, serial)

| Variant | ms/tick | Speed of play | CPU, ms/tick* |
|---|---:|---:|---:|
| As in gate (diagnosis included) | 21,1 | 1,6× | 26 |
| No diagnosis | 21,0 | 1,6× | 26 |
| Without foot IK, everyone | 15,0 | 2,2× | 20 |
| No visual add-ons | 14,8 | 2,3× | 20 |
| Pool of flows (32), without diagnosis | 6,1 | 5,4× | 42 |
| **Foot IK only for the participants in the arena** | 7,7 | 4,3× | 12 |
| **+ without animation NPC further than 60 m** | **2,0** | **16,7×** | 6,4 |

\*  runner processor time with resets.

Diagnosis (visibility trace, body trace) is almost free. Tick was eaten by foot IK and
animation NPC the whole of Khorinis, which no one sees in the arena. Pool of flows
faster in time, but spends twice as much CPUSo for many runner more advantageously
serial.

## Two flags of the training regime

By default, off; the game and gate are not changing.

- `JIVAT_FOOTIK_WATCHED_ONLY=1` — foot IK only the observed participants of the arena.
- `JIVAT_ANIM_SKIP_FAR=1` — do not animate NPC further than 60 m from the hero (`AiFar2`),
  except for the arena.

**The mechanics of the arena have not changed:** headless parity standard
`melee-reference-stage1-v4` — `matched (full)` and with the first flag, and with both
(`body/bench/parity-footik-watched-v1`, `body/bench/parity-cull-v1` on Ryzen).

## Parallel runner

One runner is about 580 MB of memory. Runs on 3 episodes on runner,
including process start-ups and discharges:

| Runner | Flags | Ticks/s total | Playing seconds per second | sm/tick |
|---:|---|---:|---:|---:|
| 1 | only foot IK | 85 | 2,8 | 7,8 |
| 8 | only foot IK | 422 | 14,1 | 12,1 |
| 16 | only foot IK | 580 | 19,3 | 18,9 |
| 8 | both | 958 | 31,9 | 3,2 |
| 16 | both | **1547** | **51,6** | 4,2 |

At ≈1,8, decisions per game second 16 runner near 90 decisions/c **1 million
 3 hours, 10 million – 30 hours**.

## Fast reset: fork from a loaded world

 runner `--fork-reset` (flag only with the flag `--serial-workers`). Save loaded once
A process that does not simulate itself. Each episode goes into its fork: a copy of the memory
it's created when you write it down, so the initial state of the world is basically the same. Next Next post
`reset`  `close` fork transmits the template via pipe and ends. A pattern before each
fork check that there is exactly one flow in the process. Without a flag, runner works as before.
Scenario and arena settings in this mode are after the boot, not before it: loading the world
it doesn't depend on them.

**Equivalence test** ([`scripts/body_fork_reset_check.py`](../../../scripts/body_fork_reset_check.py)).
Two runner play the same series of 6 episodes in a row: duels, distance, attack, block,
different seed and sides. In one save reboots on each reset, in the other goes fork.
Without IDs and wall time matched the arena shot after reset, final shot
 **everything** lines of tick-to-tic observations (34 to 895 per episode) – both without and with learning flags.

| | Reset | Ticks/s, 16 runner × 10 episodes | Playing seconds per second |
|---|---:|---:|---:|
| Full reboot | 1,23 s | 1874 | 62,5 |
| fork-reset | **0,27 with** | **2527** | **84,2** |

First reset fork mode – 2,7 s: template loads the world. With flags of instruction and fork-reset
16 runner  **150 decisions**: 1 million solutions – about 2 h.

## What further limits

- **The collector.** The test bench works without a model.  gate collector heavy: journals of each
  IPC and JSON images.  RL needs a lightweight collector with packet inferencing for everything
  runner (part 9.3). Lightweight collector with step to solution — [separate-report](../2026-10-15-advance-to-decision/README.md).
- Runner  Ryzen assembled with flags (`7c2457d1…`). Frozen gate runs are stored
  binary-like.
