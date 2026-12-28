#  9.3 Stage: Why runner Step Grew After Jolt and How to Get the Window Back to the Team

18 october 2026, Ryzen 9 3950X. After the merger main (PR #153) step `gothic-body-runner` in
realtime grew about 4,6 ms. The window for which the gate driver command must be in time
the next step was compressed to 2–4 ms, and the 4% commands were deflected as `stale_observation`
([check-up](../2026-10-17-merged-engine-recheck/README.md)). Here's a profile of the step on the old one
and new runner, found the cause and checked editing.

**Outcome.**

- **Steps go up in three places, and all the work is consistent, on the flow runner.** In profile 16
   +3,6 ms CPU one step after the first second of the fight:
  -  foot IK rays to the ground: +1,7 ms. Every step of the NPC world sends rays under your feet. Jolt
    slower Bullet at 0,7 ms, more 1,2 ms - beam wrapper from main with clarification on the original
    pock-plane;
  -  NPC: +0,6 ms, of which 0,4 ms is a new sight NPC (`Aim::finish`);
  -  +1,0 ms – step physics, living bodies, interactive and mobile objects.
- **Cheapest thing to speed up yourself Jolt.** In our assembly it is assembled under SSE2 ("portable"), and bypass
  the tree in the rays goes through the software plugs: half → float, popcount, permutations of the components.
  They take about 2 ms of step.
- **Edited: Jolt on set x86-64-v3.** These are AVX2, F16C, BMI1 and LZCNT, without FMA.
  - New option CMake `JIVAT_JOLT_X86`. By default, the former `portable`.
  -  runner (`scripts/body-api-remote.sh`) build includes `x86-64-v3` if the host has a
    proper instructions. Ryzen and dev-ubuntu supports them.
  -  Jolt Code Step: 8,4 → 6,1 ms, faster than Bullet before the merger (7,7). All step: 25,3 → 22,9 ms
    CPU, merger 21,7.
- **The mechanics haven't changed.** Jolt collected with `CROSS_PLATFORM_DETERMINISTIC`, and the result of the set
  instructions do not. Verified:
  - 128 from 128 lockstep-episodes P30 coincident runner after merging bits into bits, in all four
    magazine;
  - native-off matched native-base-v1;
  - native- gate episodes coincided with v5 run in 95 from the 95.
- **Step and window are back to almost the same.**  64 + 64 Deferred Duels P30  realtime:
  -  p5 window after first second – 8,1 ms, was 4,8–5,1 (before merger 9,4–10,0);
  - rejected 2 from 2188was 100 from 2361 (before merger 1 from 2194);
  - tick to tick with lockstep matched 62 from 64 open duels 63 from 64 on the wall 25 and 15.
- **Gate (`stage9-rt-eval-v6`): P30  v3 passes all thresholds, including load 4 NPC.** Share
  neural control is 0,985, the threshold 0,95.  v5 had 0,918, on the old engine 0,986.

## How profile is taken

`perf`  Ryzen closed (`perf_event_paranoid=4`). `body-runner-gdb-sample.sh` stop process
on every sample, and the realtime step below it is not measured. So we're writing a time sampler CPU:
[`body-runner-cpu-sample.c`](../../../scripts/body-runner-cpu-sample.c), PR #188.

- The sampler connects via `LD_PRELOAD` in the wrapper, which the driver receives as `--runner`.
- `ITIMER_PROF` it only works while the processor is taking up, so sleep between ticks is
  profile doesn't get.
- Every sample is tagged `CLOCK_MONOTONIC`. The same clock is the tick-time
  (`next_tick_wall_monotonic_ns`) and moment of observation.
- [`body_runner_step_profile.py`](../../../scripts/body_runner_step_profile.py) `profile` relating
  each sample to step in the sense in which it is measured by gate: from tick time to observation sample.
  Then he counts ms CPU a step by function.  `window` sub-team counts step, window and deflected
  teams, as well as rechecking.

Screenplay - first 16 postponed duels P30 in an open arena (seed 90000–90015) through
[`body-stage9-duels.sh`](../../../scripts/body-stage9-duels.sh) `realtime`  quiet class, sample
once- 1 ms CPU. Profiles are on three runner:

- **old** — merger: Bullet, `body-api`, `f4e12bce`;
- **new** — after the merger: Jolt on SSE2, `body-api-merged`, `aa13181f`;
- **v3** — same `aa13181f` with Jolt on x86-64-v3.

CPU the step coincides with the wall step time: 22,07 and 22,16 ms on old, 25,69 and 25,76 ms on new.
So, the step is waiting for nothing, all the extra is the work of the processor. Sampler hardly lengthens step: median
after the first second under it 24,9 ms vs. 25,3 without it.

On v3, the sampler only writes pc from the signal context (`CPUSAMPLE_FLAT=1`). `backtrace()` from
the signal processor drops runner assembled with AVX, so there is only a flat profile for v3.

## What's more expensive

 CPU one step after the first second of the fight, 16 duels profile.

| | old (Bullet) | new (Jolt, SSE2) | v3 (Jolt, x86-64-v3) |
|---|---:|---:|---:|
| **Step** | **21,7** | **25,3** | **22,9** |
| Physics code: Bullet or Jolt (by pc) | 7,7 | 8,4 | 6,1 |
| Engine code by (engine pc) | 12,9 | 15,2 | 15,4 |
| libc and libm (by pc) | 1,1 | 1,7 | 1,4 |

Step new on subtrees, against old:

| Location | old | new | Difference |
|---|---:|---:|---:|
| Animation NPC (`WorldObjects::updateAnimation`) | 19,2 | 21,9 | +2,6 |
| — foot IK, rays (`FootIk::mkInput` → `DynamicWorld::ray`) | 7,2 | 8,9 | +1,7 |
| — — among Jolt `NarrowPhaseQuery::CastRay` / Bullet `rayTest` | 7,3 | 8,0 | |
| — — beam wrapper main: clarification on the original planes, normal | — | 1,2 | |
| — posture: `Pose::update` and `Pose::updateFootIk` | 9,9 | 10,5 | +0,6 |
| — — the NPC (`Aim::finish`, new in scope main) | — | 0,4 | |
| Peace (`World::tick`) | 2,2 | 3,2 | +1,0 |
| — step of physics and moving objects (`DynamicWorld::tick`) | 0,04 | 0,41 | +0,4 |
| — regdolls and living bodies (`prepareRagdolls`, new in the main) | — | 0,32 | +0,3 |
| — interactives (`PhysicMesh::setPose`) | 0,06 | 0,25 | +0,2 |
| — NPC (`WorldObjects::tick` without objects) | 2,1 | 2,2 | +0,1 |

**The largest part is foot IK, and all the time they are consistent.** Jolt flow-in
runner (`JIVAT_PHYSICS_THREADS=0`).  Jolt flows are parallelized only by the step of physics
0,2 ms.  `JIVAT_PHYSICS_THREADS=4`, however, did not give much.

**In Jolt rays, stubs are visible SSE2.** MS step up:

- `HalfFloatConversion::ToFloatFallback` — 0,84;
- `__popcountdi2` — 0,41;
- scalar `UVec4::ShiftComponents4Minus` — 0,91;
- `Vec4::sSelect` via and/andnot/or — 1,1.

This is exactly what Jolt does with F16C, POPCNT and QQ SSE4.1.

Jivat builds Jolt without x86 extensions for portable binary
([`Jivat/CMakeLists.txt`](../../../Jivat/CMakeLists.txt)). In main, this is not noticeable
Mac goes ARMAnd there Jolt use NEON.

**On v3, the Jolt code costs 6,1 ms a step**:  2,2 ms less than SSE2 and 1,5 ms less than
Bullet merger. The remaining +1,2 ms to the step before the merger – new main systems in engine code. Theirs
this edit does not affect: each would have to be separately checked for the immutability of behavior. It's:

- sight NPC;
- ray-refinement;
- living-body;
- physics.

## Change

- **[`Jivat/CMakeLists.txt`](../../../Jivat/CMakeLists.txt): option
  `JIVAT_JOLT_X86`.**
  - `portable`, and then he leaves the previous one behind SSE2.
  - `x86-64-v3` includes Jolt SSE4.1/4.2, AVX, AVX2, LZCNT, TZCNT, and F16C.
  - FMA  `USE_FMADD` is turned off, `-ffp-contract=off` is left off.
  -  v3 binar does not contain FMA instructions (`objdump`): 14 thousand instructions with ymm registers,
    108 `vcvtph2ps`.
- **[`scripts/body-api-remote.sh`](../../../scripts/body-api-remote.sh): build runner for gate and
  RL.** It's a chain `body-bc-remote.sh build` → `body-trajectories` → `body-arena` → `body-api`.
  - She's transmitting `x86-64-v3`if in `/proc/cpuinfo` eat `avx2`, `f16c`, `bmi1` and `abm`.
  - Otherwise, it's not `portable`.
  - Ryzen 3950X and Ryzen 9955HX on dev-ubuntu these instructions support.
- **Game and other builds** (`build-engine.sh`, `ryzen.sh` for e2e) untouched.

**Why the outcome doesn't change.** Jolt assembled `CROSS_PLATFORM_DETERMINISTIC`. It's a regimen, in
 Jolt gives the same result across different platforms and instruction sets. For example, the amount
the vector component is there considered as `(x + y) + (z + 0)` on both SSE4.1 and NEON, and without SIMD. New
instructions are replaced only by stubs that consider the same: half → float, popcount, choice of the following
mask, rearrangement. Checked for runner:

- **Lockstep, bit.** 64 open duels and 64 at the wall by the collector
  ([`body_rl_collect.py`](../../../scripts/body_rl_collect.py) `--keep-journals`) on v3.
  [`body_lockstep_journal_diff.py`](../../../scripts/body_lockstep_journal_diff.py) compared
  same runner run after merger, no time fields:
  - `observations.jsonl` — 128/128;
  - `events.jsonl` — 128/128;
  - `arena-events.jsonl` — 128/128;
  - `body-control-events.jsonl` — 128/128.

  Control: lockstep of the old engine vs. the new one the same script distinguishes — `observations.jsonl`
  matched in 0 from 64.
- **Native-off benchmark native-base-v1:** `matched` (setup gate v6).
- **Native-episodes gate:** 95  95 matched the run v5
  ([`body_stage9_gate_compare.py`](../../../scripts/body_stage9_gate_compare.py) `--baseline
  stage9-rt-eval-v5`). Native- v1 is also suitable for runner  x86-64-v3.

## Realtime-duel

[`body-stage9-duels.sh`](../../../scripts/body-stage9-duels.sh) `realtime`, P30, same 64 + 64
delayed duels and configurations that are in recheck, `JIVAT_BODY_SCRIPT_RNG=isolated`, class
quiet. Runner I went under gdb just to catch a fall; there were no falls.

| P30 | Before the merger | After the merger | v3 |
|---|---:|---:|---:|
| **Open arena** | | | |
| Step, median, MS: first second / further | 24,6 / 20,7 | 29,1 / 25,3 | 25,7 / 22,3 |
| Step, p95, MS: first second / next | 26,6 / 24,0 | 31,4 / 28,5 | 27,6 / 25,2 |
| **Window, p5, MS: first second / further** | 6,5 / 9,4 | 2,0 / 4,8 | **5,5 / 8,1** |
| Window, median, MS: first second / further | 8,7 / 12,6 | 4,3 / 8,0 | 7,6 / 11,0 |
| Rejected teams | 0 from 1136 | 50 from 1209 | **0 from 1116** |
| The proportion of neural control, at least | 1,0 | 0,833 | 1,0 |
| Duels with a share below 0,95 | 0 | 29 | 0 |
| Victories, HP | 64, 294,0 | 64, 289,4 | 64, 293,7 |
| **The wall** | | | |
| Step, median, MS: first second / further | 24,1 / 20,2 | 28,8 / 25,1 | 25,6 / 22,2 |
| **Window, p5, MS: first second / further** | 7,0 / 10,0 | 1,7 / 5,1 | **5,1 / 8,1** |
| Rejected teams | 1 from 1058 | 50 from 1152 | **2 from 1072** |
| The proportion of neural control, at least | 0,941 | 0,857 | 0,882 |
| Duels with a share below 0,95 | 1 | 29 | 1 |
| Victories, HP | 64, 282,5 | 64, 281,4 | 64, 285,9 |
| **Lockstep against realtime** ([`body_schedule_equivalence.py`](../../../scripts/body_schedule_equivalence.py)) | | | |
| Tick to tick, open / against the wall | 64 / 63 | 25 / 15 | 62 / 63 |
| Spread out without a hitch realtime | 0 | 0 | 0 |
| Same outcome | 128 | 128 | 128 |

- HP  realtime is again equal to lockstep: 293,7 in the open arena and 285,9 in the wall. After the merger
   289,4 and 281,4 were the worst teams in the game.
- Two deflected teams at the wall fell in a row on the 254 and 255 tics of one duel (seed 90038),
  here 0,882. It's the only difference between lockstep and the wall.
- In the first second of the fight, the step is heavier, as before the merger, and the window there is still shorter at 1–2 ms
  former. There are no deviations in the first second on v3.
- The driver completed both runs with the message "diagnostic runner did not close cleanly". It's code
   gdb-wrapping;  runner comes with 0 code after all 64 duels.

##  gate procedure on v3

 `stage9-rt-eval-v6` run - as `stage9-rt-eval-v5`, only runner and run name changed:

- runner — v3, `df94b627…`, via `GOTHIC_BODY_ENGINE=gothic-ai/runner-step-engine`;
- frozen code: code v5 s [configuration v6](../../../evals/npc-body/stage9-rt-eval-v6/);
- standard native-off — `native-base-v1`;
- phases: setup, shadow, realtime, realtime-reaction, load, screening;
- comparison: `body_stage9_gate_compare.py --gate stage8-final-gate-v16 --baseline
  stage9-rt-eval-v5 --candidate stage9-rt-eval-v6`.

| | P30, arch-engine (v4) | P30, merger (v5) | P30, v3 (v6) | Threshold |
|---|---:|---:|---:|---:|
| Normal realtime: neural control (min) | 1,0 | 1,0 | 1,0 | ≥ 0,95 |
| — model step / collector → send / obs → arbitration p95, ms | 1,19 / 1,63 / 2,88 | 1,29 / 1,67 / 3,02 | 1,20 / 1,60 / 3,00 | 5 / 20 / 100 |
| Protective response: collector → send / obs → arbitration p95, MS | 7,07 / 8,63 | 7,61 / 9,22 | 6,99 / 8,62 | ≤ 20 / ≤ 100 |
| Block after swing, play MS (hit window) | 66 (166) | 66 (166) | 66 (166) | window-wise |
| **The load 4 NPC: neural control (min)** | 0,986 | 0,918 | **0,985** | ≥ 0,95 |
| — model step / collector → send / obs → arbitration p95, ms | 1,11 / 3,71 / 5,68 | 1,17 / 5,49 / 36,6 | 1,13 / 3,73 / 5,72 | 5 / 20 / 100 |
| — drop-off | 1–2 | 9–12 | 1–2 | |
| Runtime fallback | 0 | 0 | 0 | 0 |
| Screening: success against native, p.p. (duel) | +55 | +45 | +45 | ≥ −15 |
| Screening: distance / attack / block / duels | 20 · 20 · 20 · 20 from 20 | 20 · 20 · 20 · 20 from 20 | 20 · 20 · 20 · 20 from 20 | |
| Native-episodes that coincide with the base | 95/95 s gate v16 | 46/95 old-engine | 95/95 s v5 | |

- **The load is back to the level of the old engine** number-by-number. Observations → p95 arbitration falls
   36,6 to 5,7 ms.
- **In normal realtime, all eight episodes are fully networked.** On v5, two episodes
  the neutral unit was lost on one command (0,889 and 0,5); no deviations on v6.
- **Screening is equal to v5 before the number.** This phase is in lockstepeh lockstep on v3 same-bit
  bit. vs native: 11 wins native from 20,  P30 20 from 20, HP 283,6.

## Data on Ryzen

- Profile, duels, lockstep and assembly: `~/gothic-ai/runner-step`:
  - `engine-v3` —  `aa13181f` source with CMake editing, assembly, provenance;
  - `prof/{old,new,v3}`  `prof/step-profile-3.json` - Samples and Profile;
  - `v3-rt`, `v3-rt-wall` — realtime-duel;
  - `lockstep-v3-{open,near_wall}` — lockstep magazine-wise `equivalence.json`.
- Engine for `GOTHIC_BODY_ENGINE`: `~/gothic-ai/runner-step-engine`, reference to `engine-v3`.
-  gate: `~/gothic-ai/body/data/stage9-rt-eval-v6`, frozen code —
  `~/gothic-ai/runner-step/gate-v6-code` (v5 code with run name v6,
  [configuration](../../../evals/npc-body/stage9-rt-eval-v6/)).
- Comparison gate: `~/gothic-ai/runner-step/compare-v5-v6.json`.

## Next steps

- **Next Next post: gate on runner from main** it is collected through `body-bc-remote.sh build` and receives it
  `x86-64-v3`. Its native episodes can be compared to v5 or v6 (`--baseline`) until changed
  engine-code.
- **The remaining +1,2 ms to the step before the merger** — new-age main. If the windows are too small
  (for example, in the load stage 10), the following candidates:
  - `Aim::finish`, 0,4 ms: check if it is required NPC without onions;
  - refinement of rays on the initial planes, 1,2 ms.
- **Sampler on AVX-assembly** it only gives a flat profile. Full stacks will require promotion without
  `backtrace()` from the processor, for example through libunwind.

A brief summary — [summary.json](summary.json).
