# Native NPC down-struck — 29.10.2026

 **missed** acceptance: after two complete matrices, native 2h still hits the top less often than 60% and gives one timeout. Selection stopped under the rule of two unsuccessful inspections (`blocked`); below is a measurement, without conclusions about the balance.

## What's changed

-  `Npc::implAttack` native NPC with 1h/2h clears the rest of `FightAlgo` queue at the downed target; smack-off. Cleaning separate: the former `onClearTarget()` leaves the tail of the queue.
- On the underlying target NPC approaches, turns and launches a regular request `doAttack(Attack)`which is existing `isMeleeDownStrike` translating `T_1HSFINISH` / `T_2HSFINISH`. Final limits of approach: **165 cm/ 170 cm**, full `fightDistanceTo`, limited to script `attackFinishDistance` (180 cm in the arena).
- On the rising target, NPC approaches the previous range of the weapon, if necessary, then waits in the rack facing it. After the climb, the usual returns `FightAlgo`.
- `[GAME] melee_down_tactics=1` default; `toggle melee_down_tactics` in Marvin; `MELEE_DOWN_TACTICS=0|1` stand-up. The new branch also requires `melee_posture` and `melee_physics_hits`; OFF retains former performer. Hero `bodyOverride`/P30Action masks, animations, magnet and mechanics numbers are not changed.
- Report additively received `swings_by_target_posture.lying/rising`, `overhead_swings` and distance samples. Former fields retained.

## Why NPC hardly chose a shot from above

Re-disassembled `balance-main-5749adc`: among swings on the lying **63 routine 1h and 47 routine 2h**; all of them started beyond 180 cm in the full 3D distance between the recorded roots (minimum 184,77 / 180,25 cm). When measured only on the ground, 180 cm is closer to 17 / 36 of them. `isInFinishRange`  3D `fightDistanceTo` is used, so horizontal proximity does not mean that the finishing is available. All of these conventional `combo_index=0` windows: The data doesn’t support continued combos as a reason for conversion failure. Top-down punches in that run: 5 / 6.  `diagnostic.start_distance_cm` records `fightDistanceTo` directly in new journals when creating a window.

## Reproduction and data

Every matrix: native 1h, native 2h, P30 1h;  **64 duel**, seed **100000–100063**, limit **60000 playfulms**. All Ryzen builds/runs are completed through `gq`;  `quiet` series, results archived with reconciliation. The knockdown threshold from skill has not changed.

```bash
scripts/melee-balance-remote.sh sync --run-name down-tactics-v1
scripts/melee-balance-remote.sh build --run-name down-tactics-v1
# A cold cache needs the base prepared with the matching converter first.
scripts/gq run --class quick --threads 6 --mem 8G --max 1200 --name down-tactics-base -- \
  bash -lc 'task_root="$HOME/gothic-ai/melee-balance"; JIVAT_BASE= JIVAT_BASE_CACHE="$task_root/base-cache" JIVAT_BASE_STORE=/mnt/shared/gothic-ai/melee-balance "$task_root/build/jivat/content-convert" resolve-base "$HOME/gothic-ai/body-baseline/assets"'
scripts/melee-balance-remote.sh run --episodes 64 --seed 100000 --timeout-ms 60000 \
  --series native-posture-on-1h,native-posture-on-2h,p30-posture-on-1h --run-name down-tactics-v1
scripts/melee-balance-remote.sh report \
  --series native-posture-on-1h,native-posture-on-2h,p30-posture-on-1h --run-name down-tactics-v1
```

Data: `/mnt/shared/gothic-ai/melee-balance/runs/skill-v1/`, `/mnt/shared/gothic-ai/melee-balance/runs/down-tactics-v1/`; the first matrix is stored in `down-tactics-v1-150-130/`. Each has `report/balance.json`, `balance.md`, episode logs and origins runner. The first matrix is renamed after archiving: its JSON contains the original paths from the `down-tactics-v1`; the images differ from the committ and SHA runner below.

| Photo | Source committee | SHA-256 runner |
|---|---|---|
| skill-v1 | `b2f38d0d9c4dbd9e11b498fa00bdfed20cb52ab4` + saved `source.patch`, 9523 byte | `923806006d7388101132087af49209bd39e74202e2d144e4c16c31dd1f07639c` |
| first matrix, 150/130 cm | `a215570b5964314e20c0695e9024715c18d89244`, patch 0 byte | `d2c9ed28ebc34d272d4cf5c7f2f935338a345fe706be909350d31a3fbe7d3d21` |
| down-tactics-v1, 165/170 cm | `d7d1c884f2113f9d1268ff3e47f4edc67e88778f`, patch 0 byte | `65643c9282f5e225b8aa48f0e388806120d7769bfd69223b6c8968ab3c839516` |

The first launch before the duels ended with `runner response schema/ID mismatch`: runner reported the absence of a ready-made base `1190c9f…`, in the cache was only `12c437ef…`. **0 duel**, code launcher 1; this is a test bench preparation, not a battle check. Save in `down-tactics-v1-startup-failed/`. `content-convert resolve-base`  `gq 8f3af42f8358` passed, code 0: import 89,133 s, publication on NAS 139,641 s After preparation, the same assembly executed the matrix without changing the code.

## skill-v1 against down-tactics-v1

The hits here are the previous share of hits with damage from all the strokes of both fighters. Knockdown time involves lifting like before `down_time_fraction`; the shares are shown separately for primary / opponent.  P30 primary series is controlled by P30, opponent — native.

| Series | Photo | Wins/Losses/Timeouts | Knockdowns/duel | Duration, average/median, with | Hitting | The first feller lost | Knockdown time, primary / opponent |
|---|---|---:|---:|---:|---:|---:|---:|
| native 1h | skill-v1 | 34 / 30 / 0 | 0.656 | 21.54 / 19.57 | 56.1% | 74.3% | 11.1% / 6.3% |
| native 1h | down-tactics-v1 | 35 / 29 / 0 | 0.672 | 23.53 / 22.08 | 60.4% | 71.4% | 11.9% / 5.8% |
| native 2h | skill-v1 | 34 / 30 / 0 | 0.750 | 22.52 / 19.67 | 63.9% | 82.5% | 10.6% / 8.4% |
| native 2h | down-tactics-v1 | 30 / 33 / 1 | 0.891 | 26.34 / 22.83 | 67.3% | 59.0% | 10.9% / 9.5% |
| P30 1h | skill-v1 | 63 / 1 / 0 | 1.062 | 20.49 / 20.00 | 49.4% | 100.0% | 0.3% / 29.6% |
| P30 1h | down-tactics-v1 | 64 / 0 / 0 | 1.062 | 20.54 / 20.00 | 49.5% | 98.4% | 0.4% / 29.5% |

## Smacking on target

The windows are unique in fighter, swing, time and combo index. The state is taken on `game_time_ms`: `[knockdown, getup_start)` - lies; `[getup_start, recover/cancel)` — rise. New field hits – physical `result=hit` by target opponent. Old animation hooks strike counters left unchanged.

| Native | Photo | It's lying: started/hit | From above: started/hit | Getting up: started/hit |
|---|---|---:|---:|---:|
| 1h | skill-v1 | 40 / 5 | 3 / 2 | 104 / 29 |
| 1h | 150/130 | 41 / 22 | 41 / 22 | 2 / 2 |
| 1h | 165/170 | 42 / 27 | 42 / 27 | 1 / 0 |
| 2h | skill-v1 | 31 / 5 | 0 / 0 | 110 / 46 |
| 2h | 150/130 | 33 / 11 | 33 / 11 | 2 / 2 |
| 2h | 165/170 | 47 / 23 | 47 / 23 | 1 / 0 |

In the final, both residual windows on the rise are created exactly on the tick `getup_start`: 1h seed 100054, tick 31861; 2h seed 100006, tick 31694. At the accepted half-interval, they are counted as rising, without exception from the acceptance.

## Top-and-start strikes

The table includes all the impacts from above, including the windows on the boundary of the rise. In `skill-v1`, the distance is restored from the initial root positions (`root_positions`); in two new matrices, recorded directly `fightDistanceTo`. Shown median / p10 / p90, cm.

| Native | Snapshot/Limit of approach | Started/hit | Hitting | Starting distance, median / p10 / p90 |
|---|---|---:|---:|---:|
| 1h | skill-v1 | 3 / 2 | 66.7% | 171.9 / 149.2 / 175.3 |
| 1h | 150/130 | 43 / 24 | 55.8% | 144.9 / 140.2 / 149.9 |
| 1h | 165/170 | 43 / 27 | 62.8% | 161.4 / 154.4 / 164.6 |
| 2h | skill-v1 | 0 / 0 | — | — / — / — |
| 2h | 150/130 | 35 / 13 | 37.1% | 124.6 / 102.1 / 128.2 |
| 2h | 165/170 | 48 / 23 | 47.9% | 165.5 / 161.4 / 168.2 |

| Native | Variant | Starting distance, see | Started/hit | Hitting |
|---|---|---:|---:|---:|
| 1h | 150/130 | [120, 130) | 1 / 1 | 100.0% |
| 1h | 150/130 | [130, 150) | 38 / 21 | 55.3% |
| 1h | 150/130 | [150, 160) | 4 / 2 | 50.0% |
| 1h | 165/170 | [120, 130) | 1 / 0 | 0.0% |
| 1h | 165/170 | [150, 160) | 16 / 11 | 68.8% |
| 1h | 165/170 | [160, 170) | 26 / 16 | 61.5% |
| 2h | 150/130 | [0, 100) | 3 / 0 | 0.0% |
| 2h | 150/130 | [100, 110) | 3 / 2 | 66.7% |
| 2h | 150/130 | [110, 120) | 2 / 0 | 0.0% |
| 2h | 150/130 | [120, 130) | 27 / 11 | 40.7% |
| 2h | 165/170 | [100, 110) | 1 / 0 | 0.0% |
| 2h | 165/170 | [130, 150) | 1 / 1 | 100.0% |
| 2h | 165/170 | [160, 170) | 45 / 22 | 48.9% |
| 2h | 165/170 | [170, 180) | 1 / 0 | 0.0% |

In the final 2h, all 25 misses on top have a completed active window. Median minimum gap of blades-body - 20,44 cm; median vertical displacement of the nearest axes of the blade above the body - 36,98 cm, in 18/25 it is not less than 30 cm. These diagnostic biases are not proof that 60% cannot be achieved by another distance choice: the animation and its windows in this task did not change.

## Acceptance and verification

- On the rise **1/104 = 0,96%** from skill-v1 for 1h, **1/110 = 0,91%** for 2h; both below the limit 10%.
-  **42/42** and **47/47** are on top, both higher 70%.
- Upstairs: 1h **27/43 = 62,8%**, PASS; 2h **23/48 = 47,9%**, FAIL (and if you only take into account the lying ones 27/42 and 23/47).
- Timeouts: **0 / 1 / 0** in finals native 1h / native 2h / P30 1h. Native 2h: seed **100022**, 60 s, 1 knockdown. The first matrix also had a 1 timeout of 2h: seed **100063**, 60 s, 2 knockdown.
- Both matrices are fully executed, according to **192 duel** and exit 0  launcher/report;  2h statistical acceptance not passed twice. There was no third pick.
- `~/.codex/checks/gothic/engine-targets.sh . gothic-physics-contract` — PASS, exit 0 final-code; `gq 622c567241ad`. Contract: seven solutions for the lying/rising/standing goal and OFF, plus clearing all six actions of the queue.
- `scripts/build-engine.sh`  Mac — PASS, exit 0 (through the same language helper). Ryzen `Gothic2Notr` + `gothic-body-runner` — PASS, exit 0, `gq f1e3456eb002`.
- `python3 -m py_compile scripts/melee_balance_report.py scripts/body_sim_bench.py`, `bash -n scripts/bench.sh scripts/ryzen.sh scripts/melee-balance-remote.sh`, `git diff --check` — PASS. Synthetic 6 windows tested state boundaries, distances, aggregation and preservation of previous reporting fields.
- Final series `gq`: `aec5c535eb88`, `e69881729fcc`, `f64f40d83fe9`; report `1f5523975458`. Full pytest, e2e and paid models are not launched.
