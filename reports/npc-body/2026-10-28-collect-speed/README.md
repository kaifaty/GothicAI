#  9.3 Stage: Why PPO Collecting Has Been Slower and How to Speed It Up

28 october 2026 of the year Ryzen 9 3950X, `main` same day. Gathering PPO for P30 (`scripts/body_rl_collect.py`
 `gothic-body-runner`) held 166 with 1024 duels and 24 workman. In October, in the same machine 24
the team was given about 20 duels per second, which is about three times as many. It's found where it went
time, and three changes were made.  runner no longer fails to perform `--fork-reset` when empty
base-house.

**Outcome.**

- **The engine's footsteps hardly went up.** CPU runner on episode tick: 1,33 ms in runner 18 October and 1,38 ms
  on `main`. It has been slower for three other reasons.
  - **The duels are 2–2,5 times longer.** On the same 128 duels, the fight was 10,0 game second and
    298 tics, became 20,6 with and 616 ticks.  `main` evening 28 October is already 25,6 s. The reason for the new
    melectic melee: physical hits (2, 27 October) and equilibrium (stage 3,
    28 october).  P30 misses rise from 1,8 % to 33–40 %. Against the native AI, the fight lengthened little
    (9,9 → 12,6 s), against networks - strongly (GRU 9,8 → 21,2 s P30 against P30 10,3 → 35,0 s).
  - **Python tick is twice as expensive**: 0,5 → 1,0 ms. He runs the GRU of every fighter he manages
    on each periodic line, and the network's battles against the network have lengthened the most. Therefore
    tics with two networks have increased.
  - **Workers were standing idle.** Duels were divided between the workers in advance, evenly in number. Primary
    the current length range is one of the workshops 101 s other 162 s
- **Ryzen processor.** `gq` gives 14 kernel applications (`2-15,18-31`). About 4000 Tics/s
  it is available on 16, 20, and 24 workers. One workman spends 1,9 ms on a tick, at 24 workmen —
  5,3 ms. The collection can be accelerated only by reducing CPU per tick.
- **Editing.** On the same 1024 duels `main`, 24 workman:

  | | Collection | Workshops, min-max | tic | Tickow | Decisions/c |
  |---|---:|---:|---:|---:|---:|
  | It was | 201,5 s | 149–197 s | 5,11 | 3868 | 196 |
  | Common duel turn | 192,7 s | 184–189 s | 5,33 | 4076 | 208 |
  | + fabric | **165,0 with** | 158–161 s | **4,50** | **4761** | **243** |

  Faster pick on 18 %, although duels are currently 26 % longer than the measurement 166 s
- **Lockstep changed.** Before and after 64 engine edits from 64 episodes matched in all four episodes
  magazine. The results of the collection at 14, 20 and 24 workers are the same: 700 wins and 277 defeats.
- **Tick to tick with realtime does not match either this PR or `main` without it.** Realtime-step-first
  second of battle (29,5 ms p50 from 33) leaves no windows for the team. This was already on `main`: on 16 postponed
   P30 duels step and failure are the same with and without edits.
- **fork-reset empty storage works.** Previous runner was rejected via 7 and left in the
  depository. New doesn't run a copy of the base on the vault: 8 duels passed
   11 s, the storage remains empty.

## How did you find

All measurements were made through `gq` in `quiet` class, in a folder `~/gothic-ai/collect-speed/`.

**A/B runner duel-fight.** Same collector, 128 duels, 8 workmen:

- runner 18 october (`stage9-rt-eval-v6`) — 17,9 s;
- runner `main` from the measurement of 166 s - 40,0 s.

Runner 16 in October, the current collector is not working: `scripted arena ownership does not match scenario`.

| | 18 october | `main` |
|---|---:|---:|
| Playing seconds for a duel | 9,98 | 20,57 |
| Tikow to duel | 298 | 616 |
| Learning Network Decisions for Dueling | 19,1 | 33,4 |
| Net-enemy decisions in duel | 9,8 | 24,8 |
| Tick walls (Python + runner), ms | 2,19 | 2,52 |
|  P30 wins from 128 | 110 | 92 |

**Profile CPU runner.** New script
[`body_lockstep_cpu_profile.py`](../../../scripts/body_lockstep_cpu_profile.py) sample
[`body-runner-cpu-sample.c`](../../../scripts/body-runner-cpu-sample.c) on tics of lockstep episodes.
With `--fork-reset`, each episode goes in its fork and writes its own file. The pattern that loads the world,
separately. Profiles taken on 64 duels:

| | 18 october | `main` |
|---|---:|---:|
| CPU runner on the tick episode, MS | 1,33 | 1,38 |
| CPU template for one runner, with | 3,9 | 10,6 |

Full stack gave build with Jolt `portable`: `backtrace()` in signal handler drops AVX build.
 Jolt results are independent of instruction set. MS CPU on tick episode, inclusive:

| Location | ms/tick |
|---|---:|
| Step runner | 1,26 |
| Preparation of the bodies of all NPC world (`WorldObjects::prepareRagdolls`) | 0,31 |
| —  NPC (`Npc::updateRagdollQuestAnchor`) return anchors: two beams per person once in 250 ms | 0,14 |
| — living-body (`Npc::prepareLivingBody`) | 0,08 |
| Step Jolt (`PhysicsSystem::Update`) | 0,23 |
| Tissue (`Cloth::finishFrame` from `DynamicWorld::setClothEnabled`) | 0,16 |
| Rays (`CollisionWorld::rayCast`) | 0,18 |
| Arena observations (`BodyObservations::sampleAll`) | 0,08 |

**Python.** One cProfile:  2,3 ms per tick runner takes about 1,7 ms, Python — 0,6–0,9 ms.
For each periodic row, `PolicyRuntime.step` spends:

- packing of features - about 0,26 ms;
-  torch step is about 0,22 ms, of which GRU itself is about 0,08 ms;
- checks.

**The machine.** No edits, 1024 duels:

| Worker's | Collection | tic | Tickow |
|---:|---:|---:|---:|
| 24, pre-distribution | 201,5 s | 5,11 | 3868 |
| 24, turn | 192,7 s | 5,33 | 4076 |
| 20, turn | 198,2 s | — | — |
| 16, turn | 207,6 s | 3,91 | 3784 |

The binding of the workman (Python and his runner) to a single core gave on 14 workers 258 with versus 275 with no
binding. At that time, there were other people's applications, so the difference is within the noise. The binding was not included.

**Comparison with 16 October.** Then the collection went 48 with iteration on 10 workmen dev-ubuntu. It's different
processor Ryzen 9 9955HX (Zen 5) vs 3950X (Zen 2). Therefore, it is impossible to compare directly with him.
Direct comparison - October Ryzen: about 20 duels per second on 24 workers. Current 6,2.
That's 3,2 times slower:

- duels are about 2,5 times longer (25,6 vs 10);
- tick is more expensive by about 1,3 times, almost entirely because of Python.

## Editing

1. **Common duel turn** ([`body_rl_collect.py`](../../../scripts/body_rl_collect.py)).
   - Wednesdays take the next duel from one line and no longer divide them evenly in advance.
   - Sampling comes from the streams of the duel itself: a grain of sampling plus a seed duel, the opponent has
     flow. Before, every workman had one flow for all his duels.
   - Therefore, the lines of the duel do not depend on the number of workers and on what environment it played.
   - [`body_rl_ppo.py`](../../../scripts/body_rl_ppo.py) he is a seed duel, not a workman.
   - Greedy score (`--temperature 0`) does not change: sample flow is not used in it.
2. **Fabric: Switching without change is an empty operation** (`Cloth::setEnabled`).
   - `World::tick` tick-tick repeat `[GAME] cloth`. Every challenge tagged everything
     the world, including the hidden, and counted their tops.
   - It's 0,16 ms on the runner tick, and the same extra work went every tick in the game.
   - Tissue step `setEnabled` does not: the frame time of the tissue is put and spent inside the step
     physics. So physics doesn't change.
   - The same replay explains why `cloth=0` didn't accelerate runner: the tissue turned off too
     counted every tick.
3. **Frozen World doesn't update NPC return anchor outside arena** (`Npc::updateRagdollQuestAnchor`).
   - It only works with `JIVAT_FREEZE_WORLD=1`, i.e. in learning.
   - NPC they don't move outside the arena, so the anchor remains the same without two rays once in 250 ms on the ground
     every man of Khorinis.
   - It's 0,14 ms on tick.
4. **Runner not copy the database to the vault** (`BaseStore::setPublication(false)` in `gothic-body-runner`).
   - When hit by the cache, `BaseStore` ran a background copy in a separate stream. Template `--fork-reset`
     requires one stream and refuses: `fork-reset requires a single-threaded template`.
   - The first version of the edit waited for a copy before the first fork. With storage on NAS 24 runner lined up
     lock-line. Ten of them did not respond to reset for 180 s: the watchman worked
     collector.
   - Now the runner copy does not run. Copying from storage to empty cache remains as it was,
     synchronous.
   - Game and import still publish base.

`body_lockstep_journal_diff.py` it does not compare the `generation` counters and `episode_id`.
These are fork template counters, and they depend on how many episodes he's already given. `body_fork_reset_check.py`
they don't compare either.

## Checks

- **Lockstep bit.** 64 duel `--keep-journals`:
  - runner `portable` without 2–3 vs. AVX-runner edits with them;
  - `observations.jsonl`, `events.jsonl`, `arena-events.jsonl`, `body-control-events.jsonl` — 64/64.
- **Independence from the warkers.** 1024 duels on 14 (with and without binding), 20 and 24 workers:
  700 winnings, 277 defeats, same average score.
- **Empty vault.**
  - Previous runner: Failure via 7 s, the folder remained in the storage `*.tmp-*`.
  - New 8 duel after 11 s. vault is empty.
- **Lockstep against realtime** ([`body_schedule_equivalence.py`](../../../scripts/body_schedule_equivalence.py)).
  - Run: 16 delayed open P30 (seed 90000–90015) duels by gate driver in realtime
    ([`body-stage9-duels.sh`](../../../scripts/body-stage9-duels.sh) `realtime`,
    `JIVAT_BODY_SCRIPT_RNG=isolated`), the same duels by the collector `--temperature 0`.
  - Tick to tick didn't match any pair with this PR, nor on `main` without it. That divergence has already happened
    on `main`. Lockstep-logs before and after edits match bits to bits (above), so reconciliation depends on
    only realtime.
  - In realtime, the step has not (changed table below). All pairs diverge on the first team, on 16361 ms:
    realtime-the first second of the fight barely fits into 33 ms. The first poll sees two ticks, or
    team deflects as `stale_observation`.
  - 18 in October, the same step was taken by 25,7 ms with a p5 5,5 ms window, then the tick-tick matched 62 from the 64.
    Step grew with the phases of melee physics. Returning the match is a separate task about the realtime step
    engine, not assembly.

  | Realtime, 16 duel | `main` (12 full*) | This one PR |
  |---|---:|---:|
  | Steam tick to tick | 0 from 13 | 0 from 16 |
  | With the same outcome | 11 from 13 | 15 from 16 |
  | Disbanded after realtime failure/no failure | 13 / 0 | 15 / 1 |
  | Step, Ms. First second p50 / p95 | 29,5 / 31,9 | 29,6 / 32,2 |
  | Step, Ms., move on p50 | 25,9 | 25,9 |
  | Window, Ms., first second p5 | 1,2 | 1,1 |
  | Rejected teams | 14 from 434 | 16 from 563 |

  \*  `main` 13-I realtime duel broke (`unexpected_control_loss:released`), run stopped.
  With this PR everything 16 passed fallback. The only pair without "a failure" (seed 90003) has the first
  the observed difference is at the same 16361 ms as the rest.

## Remaining work

- **Python — about a third of the CPU tick.** The GRU step on each line goes through torch and Python. Conclusion P30
   C++ is already in the engine (`common/game/bodypolicy.*`). If runner counts both networks
  and sample, that part will be gone from the collection.
- **Running.** The pattern spends 10,6 s CPU on runner;  24 runner is about 14 s, 8 % collection. Runner
  you can not restart between iterations PPO.
- Preparation of living bodies of all NPC world – 0,08 ms on tick. It can be missed in a frozen world,
  if it doesn't change the physics near the arena. You need to check it separately.

## Location

`~/gothic-ai/collect-speed/` on Ryzen:

- `keep/` — summary and lines of episodes of all runs;
- `prof/` — profiles;
- `runs/eq-before` and `runs/eq-after` - reconciliation logs.

Assemblies of `build` (AVX) and `build-portable`. Measurement scripts: `collect.sh`, `ab.sh`, `scale.sh`,
`prof.sh`, `prof2.sh`, `verify.sh`, `forktest.sh`, `final.sh`, `rt-duels.sh`, `rt-lock.sh`.
