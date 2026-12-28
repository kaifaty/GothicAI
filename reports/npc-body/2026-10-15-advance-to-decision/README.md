#  9 Stage: Step to Solution and Scaling Collection

15 october 2026 of the year Ryzen 9 3950X (16 core/ 32 stream 30 GB). RL-collector is no longer
 runner polls each tick: runner itself goes to the tick, where NPC can solve, and with one answer
gives all the observations and events. **Episodes haven't changed** — the coincidence with realtime is the same as
step-by-step. **Faster pick on 24–54%**, host ceiling rises from ~90 to ~120 solutions/s.
Now limits the very tick of the world at parallel load.

## Design

- **Runner**, team `arena_advance`
  ([`bodyrunner.cpp`](../../../Jivat/game/bodyrunner.cpp)). Ticks one at a time. After each
  the typology pumps the watchmen of the management, as a survey would do `body_events`. Then he looks at it
  observations queued after a previous inspection. For every observed NPC
  the last line of his lease is taken; if it passes the same condition as the customer checks
  before the decision, runner stops. Condition: periodic line, `can_decide`,
  `action_mask_valid` and, for the opponent in the block task, the permitted action of 6 or 2.
  Stop also at the end of the episode, limit tics and fill the queue 3/4. For the condition
  `BodyObservations` keeps a brief summary of each line next to the queue.
- **The collector** ([`body_rl_collect.py`](../../../scripts/body_rl_collect.py)): after-decision —
  one `arena_advance` (up to 30 ticks) rather than `arena_step` + `body_observations` each tick.
  Each periodic line, as before, renews the memory of politics, now with time
  tic. If runtime rejected the decision on the appropriate line, the collector returns to the
  step-by-step. `--per-tick` leaving the old regime. The duel - 32 challenge `arena_advance`
   ~420 pair `arena_step` + `body_observations`.

## Same episodes

Verification — [`body_schedule_equivalence.py`](../../../scripts/body_schedule_equivalence.py),
like [equivalence report](../2026-10-15-schedule-equivalence/README.md). New runner
`1a442434…`.

| Comparison | Coincided completely |
|---|---:|
| Step to Decision, BC, vs. realtime (64 duel) | **64/64** |
| Step to Decision, round 2, vs. realtime benchmark | **63/64**¹ |
| Step-by-step mode on the new runner, BC, vs realtime | 64/64 |
| Step to the decision versus step-by-step: distance, attack, block, T=1 (96) | **96/96** |
| Sampled duels T=1, 8/16/24 workmanship | tick-tick² |

¹ Same single discrepancy as before: 90061 duel where team in realtime late for tick.
² 88 028, 92 790  114 054 tics in both modes.

Realtime-the standard is removed by the old runner, and the step-by-step mode on the new one coincided with it: editing in the engine
game-changer.

## Scaling

[`scripts/body_collect_scale_probe.py`](../../../scripts/body_collect_scale_probe.py): duel
sampling (T=1, BC), 192 episode (12 for one workman, 240 for one workman 24). Once a second
removed Host Load, Free Memory and CPU Tree of Collector Processes.

| Workshops | Decisions/s (was) | Episodes/min (was) | Host loading | Tick time, ms (was) | Free memory |
|---:|---:|---:|---:|---:|---:|
| 1 | **13,7** (8,9) | 31,6 (20,7) | — | 3,06 (5,17) | 22,5 GB |
| 8 | **78,9** (63,5) | 169 (136) | 26% | 4,49 (5,86) | 16,7 GB |
| 16 | **116,2** (91,6) | 236 (186) | 50% | 5,80 (7,64) | 10,8 GB |
| 24 | **120,5** (87,4) | 247 (179) | 74% | 7,61 (10,58) | 4,9 GB |

Tick time is rollout wall time per tick of one workman. Host loading includes background
desktop (Firefox, ChatGPT, GNOME) – up to several threads.

CPU on tick, ms (runner / Python):

| Workshops | Step by step | Step to decision |
|---:|---:|---:|
| 8 | 4,44 / 1,72 | 3,59 / 1,15 |
| 16 | 6,52 / 2,24 | 5,34 / 1,53 |
| 24 | 11,16 / 2,97 | 8,14 / 1,91 |

With the 1 million solutions - about 2,3 h on 16–24 workers (there was about 3 h).

## What is limiting now

- **The Tick of the World in Parallel Work.** One runner spends 2–2,6 ms CPU per tick, while 16
  warkers 5,3at 24 — 8,1. Every one of us runner simulates the whole of Khorinis with hundreds of NPC and holds
  memorial. After 16, processes seem to divide physical cores through SMT, and
   L3 cache and memory share everything; it wasn't independently tested. 24 the voirker only gives +4% to 16.
- **Memory.** About 0,7 GB per worker: the world of runner and Python with torch. 24 workaround leaves 5 GB.
- Messaging is no longer a major expense: Python — 1,5 ms per tick at 16 workers.

Further on expected impact:

1. **Several duels in the same world.** One world tick and one copy of memory for several arenas.
   Isolation must be proved: a duel next to a neighbor is just like one.
2. **Cut the world around the arena**: freeze AI and Long-Distance Physics NPC. We need a new check
   ancestral.
3. **One process of inferencing on all environments**: less memory on the workman, packet GRU.

## Limitations

- Lockstep-driver gate (screening) and realtime-driver `arena_advance` don't: realtime
  he's not allowed to screening it's a frozen rule gate.
-  native parity `melee-reference-stage1-v4` standard on new runner not restarted.
  The immutability of the game is shown by the coincidence of episodes with the old runner.
-  Ryzen is now a custom toolchain Vulkan with dev-ubuntu
  (`~/gothic-ai/body-baseline/toolchain`, 48 MB:)the configuration of the assembly requires
  `glslangValidator`, without it, `body-api-remote.sh build` fell silently. System packages are not
  changed.

Data on Ryzen: `~/gothic-ai/body/rl/scale/{w,a}*` (step by step/step to solution),
`~/gothic-ai/body/rl/eq-adv-{bc,r2}`, `eq-tick-bc`, `eq-tasks-{tick,adv}` (journalism
`equivalence.json`).
