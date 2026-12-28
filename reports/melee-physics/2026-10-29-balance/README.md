# Arena balance assessment tools - checking 29.10.2026

Tested instruments on 24 duels of the current branch. **The complete matrix and conclusions in [results.md](results.md).**

## Complete matrix with one team

From the root of the actual checkout:

```sh
scripts/melee-balance-remote.sh
```

The team synchronizes the source, collects `gothic-body-runner` and `Gothic2Notr`It runs six series through separate `gq quiet`Then he makes a report. Default: **64 duels on series, seed 100000–100063, limit 60000 gaming MS**. Series: `native-vanilla-1h`, `native-posture-on-1h`, `native-vanilla-2h`, `native-posture-on-2h`, `p30-vanilla-1h`, `p30-posture-on-1h`.

Parameters: `--episodes N`, `--seed N`, `--timeout-ms N`, `--series <имена через запятую>`, `--run-name <новое имя>`.  `sync`, `build`, `run`, `report` allow you to perform steps separately from one another `--run-name`. Repeat a short check in a new folder:

```sh
scripts/melee-balance-remote.sh --episodes 4 --seed 100000 --timeout-ms 60000 --run-name smoke-repeat
```

Work folder — `~/gothic-ai/melee-balance/`; base cache - `base-cache/`, database storage — `/mnt/shared/gothic-ai/melee-balance/base/`. `gq --archive` receives a local folder of the series and transfers it with reconciliation to NAS. The result is printed as an absolute path; the new command will choose a new name by default UTC. Use of existing Python `~/gothic-ai/body/.venv/bin/python`; `MELEE_BALANCE_PYTHON` this allows you to specify another installed interpreter with torch. Continuous services and training are not launched.

The report itself can be counted from one or more folders containing `bench.json`:

```sh
python3 scripts/melee_balance_report.py <папки-серий-с-bench.json> --output <папка-отчёта>
```

Output: `balance.json`, `balance.md`, tables in stdout. `--policy-only` excludes repeated native duels from applications P30; normal `--checkpoint` behavior retained. `--checkpoint --weapon 2h` deflect before launch runner.

## Verified source and inputs

-  runner: `10b698d7b670462d5af685e5c588e0c230be699a` (engine changes — `453e4d832`). Report recalculated to current `melee_balance_report.py`; its exact diff is stored in the `report/provenance/source.patch`.
- Runner: `~/gothic-ai/melee-balance/build/jivat/gothic-body-runner`, SHA256 **`f8809af2d5ac846d46b0c14caf4c182ed36e77ca81900c351f7c3b4285eff04d`**.
- Assets: `~/gothic-ai/body-baseline/assets`; save: `~/gothic-ai/body-baseline/runs/melee-reference-stage1-v4/run/save_slot_1.sav`; reference: `~/gothic-ai/body-baseline/runs/melee-reference-stage1-v4`; the script is `scripts/bench/body-arena.bench` from this branch.
- P30: `~/gothic-ai/body/models/working/best.pt`, SHA256 `edcb77c36358a2d2646e78621c529d5efb818537c9f6bcbede476d9a4d67b97a`, temperature 0, fallback **0 / 0**.
-  4 duels, `100000–100003` side, `0/1/0/1` side, 60 limit with. Native starts with a 400 cm; P30 —  `250/250/300/300` cm. Within each control, the inputs `vanilla` and `posture-on` are the same.
- `vanilla`: `melee_blade_shadow=0`, `melee_physics_hits=0`, `melee_posture=0`. `posture-on`: all three equal 1. Environment, trace/watch and fork-reset/prefix are the same.

## Checks

- Mac: `CMAKE_BUILD_PARALLEL_LEVEL=3 scripts/build-engine.sh` — exit **0**.
- Ryzen: `gq quick 06a7fe7ce896` put together a game runner; repeat `7ae4721e7211` — exit **0**, `ninja: no work to do`. The first shell returned 2 after a successful build due to editing the runtime launcher; repeated checks for proper start of the shell without reassembly.
- The `scripts/body_setup_probe.py::weapon_contract` contract is in real life runner: `gq quick 1d7fa7ed6e82`, exit **0**, **4/4** (`default`, `1h`, `2h`, `unknown`). Default  `1h` matched the previous profile; `2h` — axe, W2H (enum 3), skill 60/master 2, validation `is2H()` passed; unknown rejected.
- All 6 duels – exit **0**, **24/24** ended with the winner, timeouts **0**. V `posture-on 2h` — **6 knockdowns/ 4 duels**. All of them 12 `vanilla` — **0 knockdown**; metrics of the switched off subsystem in the report – `null` with cause.
- Final reporter: `gq quick 74b0226d0478`, exit **0**, **6 series tables / 24 duels**, all numerical metrics are finite, **0** values `null` without cause. In the **6/6** series `swings_started = damaging_hits + blocks + misses`; for ON, the magazine coverage of the blade is complete.
- `python3 -m py_compile scripts/body_sim_bench.py scripts/melee_balance_report.py` and other affected Python files, `bash -n scripts/melee-balance-remote.sh`, `git diff --check` — exit **0**.

## Archives

root NAS: **`/mnt/shared/gothic-ai/melee-balance/runs/smoke-20261029/`**. In each row below, `bench/` contains `bench.json`, episodes, events, and magazines;  `launcher.log`, the original /patch committ, and SHA runner.

| Folder of the series | gq | duel | Archive, byte |
|---|---|---:|---:|
| `native-vanilla-1h/` | `075ac65efbfe` | 4 | 18404042 |
| `native-posture-on-1h/` | `02d84d4bffa2` | 4 | 22478202 |
| `native-vanilla-2h/` | `ee8e8e6184ae` | 4 | 27295584 |
| `native-posture-on-2h/` | `97f59cb58d05` | 4 | 36963298 |
| `p30-vanilla-1h/` | `8f6cf593eee4` | 4 | 12752361 |
| `p30-posture-on-1h/` | `651d96ffd3ca` | 4 | 37652319 |

Finals `balance.json` and `balance.md` — `report/` (**405730 byte** together provenance).  `report/provenance/` contains source commit/patch, runner SHA, configure/build and Mac build logs.  reset — `/mnt/shared/gothic-ai/melee-balance/checks/weapon-contract/` (**224724 byte**), `weapon-contract.json` and Four Requests’ Real Logs.

## Definitions of metrics

Smash - a unique attack layer / start of /combo when the accepted change of posture. Shifting the clock as `T_1HSFINISH` / `T_2HSFINISH` completes faster doesn't create a new swing. Mistake – started swing without damaging hit and block the opponent until the end of the episode, including interrupted, slant and wall. Blocks in the column of the fighter - blocks made by him. Damage – the actual loss of HP by difference `hp_before − hp_after`.

The lying time is counted from knockdown to `recover`/`cancel` or the end of the duel and includes the transition of the ascent while the control is blocked. Repeat - a new knockdown of the same fighter no later than 10 with the following `recover`. The share of the first faller’s defeat uses duels with knockdown and winner. The proportions of hits and DPS are counted from sums, p90 is linear interpolation `(n−1)×0,9`. JSON it contains the outcomes and metrics of each episode, the series amount, and the reasons for the inaccessibility. `null` in the subsystems not replaced by zero.

## Short check tables

| Variant | Controller | Weapon | Duels | W/L/T | Duration mean / median / p90 (s) | KD/duel | Wall/duel |
|---|---|---|---:|---|---|---:|---:|
| vanilla | native | 1h | 4 | 4/0/0 | 15.142 / 14.017 / 20.113 | null | null |
| posture-on | native | 1h | 4 | 3/1/0 | 16.975 / 16.934 / 21.490 | 1.000 | 0.000 |
| vanilla | native | 2h | 4 | 0/4/0 | 22.409 / 19.733 / 31.050 | null | null |
| posture-on | native | 2h | 4 | 2/2/0 | 28.475 / 25.100 / 37.110 | 1.500 | 0.000 |
| vanilla | P30 | 1h | 4 | 4/0/0 | 10.742 / 10.100 / 11.963 | null | null |
| posture-on | P30 | 1h | 4 | 4/0/0 | 29.833 / 33.050 / 35.893 | 1.500 | 0.000 |

### vanilla / native / 1h

| Metric | Total | Both / duel | Primary / duel | Opponent / duel |
|---|---:|---:|---:|---:|
| swings_started | 48 | 12.000 | 8.500 | 3.500 |
| damaging_hits | 37 | 9.250 | 7.250 | 2.000 |
| blocks | 0 | 0.000 | 0.000 | 0.000 |
| misses | 11 | 2.750 | 1.250 | 1.500 |
| damage | 1440 | 360.000 | 300.000 | 60.000 |
| knockdowns | null | null | null | null |
| repeat_knockdowns_within_10s_after_getup | null | null | null | null |
| prone_hits | null | null | null | null |
| prone_damage | null | null | null | null |
| overhead_started | 0 | 0.000 | 0.000 | 0.000 |
| overhead_hits | 0 | 0.000 | 0.000 | 0.000 |
| hit_fraction | — | 0.771 | 0.853 | 0.571 |
| damage_per_hit | — | 38.919 | 41.379 | 30.000 |
| damage_per_s | — | 23.776 | 19.813 | 3.963 |
| prone_damage_fraction | — | null | null | null |
| down_time_fraction | — | — | null | null |

| KD in duel | 0 | 1 | 2 | 3+ |
|---|---:|---:|---:|---:|
| Duel fraction | null | null | null | null |

First knocked-down fighter lost: null (0 decisive duels with knockdowns).
Observed knockdown journal rows: 0.

Unavailable measurements:

- Zero denominator.
- melee_blade_shadow and melee_physics_hits are disabled.
- melee_posture is disabled; live knockdown state is not measured.
- melee_posture is disabled; no knockdown telemetry in this variant.

### posture-on / native / 1h

| Metric | Total | Both / duel | Primary / duel | Opponent / duel |
|---|---:|---:|---:|---:|
| swings_started | 62 | 15.500 | 10.750 | 4.750 |
| damaging_hits | 39 | 9.750 | 6.750 | 3.000 |
| blocks | 1 | 0.250 | 0.000 | 0.250 |
| misses | 22 | 5.500 | 3.750 | 1.750 |
| damage | 1305 | 326.250 | 225.000 | 101.250 |
| knockdowns | 4 | 1.000 | 0.250 | 0.750 |
| repeat_knockdowns_within_10s_after_getup | 0 | 0.000 | 0.000 | 0.000 |
| prone_hits | 7 | 1.750 | 1.250 | 0.500 |
| prone_damage | 173 | 43.250 | 33.750 | 9.500 |
| overhead_started | 1 | 0.250 | 0.000 | 0.250 |
| overhead_hits | 1 | 0.250 | 0.000 | 0.250 |
| hit_fraction | — | 0.629 | 0.628 | 0.632 |
| damage_per_hit | — | 33.462 | 33.333 | 33.750 |
| damage_per_s | — | 19.219 | 13.255 | 5.965 |
| prone_damage_fraction | — | 0.133 | 0.150 | 0.094 |
| down_time_fraction | — | — | 0.098 | 0.221 |

| KD in duel | 0 | 1 | 2 | 3+ |
|---|---:|---:|---:|---:|
| Duel fraction | 0.000 | 1.000 | 0.000 | 0.000 |

First knocked-down fighter lost: 1.000 (4 decisive duels with knockdowns).
Observed knockdown journal rows: 4.

Unavailable measurements:

- Zero denominator.

### vanilla / native / 2h

| Metric | Total | Both / duel | Primary / duel | Opponent / duel |
|---|---:|---:|---:|---:|
| swings_started | 49 | 12.250 | 4.000 | 8.250 |
| damaging_hits | 41 | 10.250 | 2.500 | 7.750 |
| blocks | 2 | 0.500 | 0.000 | 0.500 |
| misses | 6 | 1.500 | 1.000 | 0.500 |
| damage | 1562 | 390.500 | 90.500 | 300.000 |
| knockdowns | null | null | null | null |
| repeat_knockdowns_within_10s_after_getup | null | null | null | null |
| prone_hits | null | null | null | null |
| prone_damage | null | null | null | null |
| overhead_started | 0 | 0.000 | 0.000 | 0.000 |
| overhead_hits | 0 | 0.000 | 0.000 | 0.000 |
| hit_fraction | — | 0.837 | 0.625 | 0.939 |
| damage_per_hit | — | 38.098 | 36.200 | 38.710 |
| damage_per_s | — | 17.426 | 4.039 | 13.388 |
| prone_damage_fraction | — | null | null | null |
| down_time_fraction | — | — | null | null |

| KD in duel | 0 | 1 | 2 | 3+ |
|---|---:|---:|---:|---:|
| Duel fraction | null | null | null | null |

First knocked-down fighter lost: null (0 decisive duels with knockdowns).
Observed knockdown journal rows: 0.

Unavailable measurements:

- Zero denominator.
- melee_blade_shadow and melee_physics_hits are disabled.
- melee_posture is disabled; live knockdown state is not measured.
- melee_posture is disabled; no knockdown telemetry in this variant.

### posture-on / native / 2h

| Metric | Total | Both / duel | Primary / duel | Opponent / duel |
|---|---:|---:|---:|---:|
| swings_started | 85 | 21.250 | 12.750 | 8.500 |
| damaging_hits | 50 | 12.500 | 7.750 | 4.750 |
| blocks | 2 | 0.500 | 0.000 | 0.500 |
| misses | 33 | 8.250 | 4.500 | 3.750 |
| damage | 1580 | 395.000 | 232.500 | 162.500 |
| knockdowns | 6 | 1.500 | 0.750 | 0.750 |
| repeat_knockdowns_within_10s_after_getup | 1 | 0.250 | 0.250 | 0.000 |
| prone_hits | 5 | 1.250 | 0.750 | 0.500 |
| prone_damage | 104 | 26.000 | 23.250 | 2.750 |
| overhead_started | 1 | 0.250 | 0.250 | 0.000 |
| overhead_hits | 0 | 0.000 | 0.000 | 0.000 |
| hit_fraction | — | 0.588 | 0.608 | 0.559 |
| damage_per_hit | — | 31.600 | 30.000 | 34.211 |
| damage_per_s | — | 13.872 | 8.165 | 5.707 |
| prone_damage_fraction | — | 0.066 | 0.100 | 0.017 |
| down_time_fraction | — | — | 0.152 | 0.173 |

| KD in duel | 0 | 1 | 2 | 3+ |
|---|---:|---:|---:|---:|
| Duel fraction | 0.000 | 0.500 | 0.500 | 0.000 |

First knocked-down fighter lost: 0.750 (4 decisive duels with knockdowns).
Observed knockdown journal rows: 6.

Unavailable measurements:

- Zero denominator.

### vanilla / P30 / 1h

| Metric | Total | Both / duel | Primary / duel | Opponent / duel |
|---|---:|---:|---:|---:|
| swings_started | 36 | 9.000 | 8.750 | 0.250 |
| damaging_hits | 35 | 8.750 | 8.500 | 0.250 |
| blocks | 0 | 0.000 | 0.000 | 0.000 |
| misses | 1 | 0.250 | 0.250 | 0.000 |
| damage | 1206 | 301.500 | 300.000 | 1.500 |
| knockdowns | null | null | null | null |
| repeat_knockdowns_within_10s_after_getup | null | null | null | null |
| prone_hits | null | null | null | null |
| prone_damage | null | null | null | null |
| overhead_started | 0 | 0.000 | 0.000 | 0.000 |
| overhead_hits | 0 | 0.000 | 0.000 | 0.000 |
| hit_fraction | — | 0.972 | 0.971 | 1.000 |
| damage_per_hit | — | 34.457 | 35.294 | 6.000 |
| damage_per_s | — | 28.069 | 27.929 | 0.140 |
| prone_damage_fraction | — | null | null | null |
| down_time_fraction | — | — | null | null |

| KD in duel | 0 | 1 | 2 | 3+ |
|---|---:|---:|---:|---:|
| Duel fraction | null | null | null | null |

First knocked-down fighter lost: null (0 decisive duels with knockdowns).
Observed knockdown journal rows: 0.

Unavailable measurements:

- Zero denominator.
- melee_blade_shadow and melee_physics_hits are disabled.
- melee_posture is disabled; live knockdown state is not measured.
- melee_posture is disabled; no knockdown telemetry in this variant.

### posture-on / P30 / 1h

| Metric | Total | Both / duel | Primary / duel | Opponent / duel |
|---|---:|---:|---:|---:|
| swings_started | 125 | 31.250 | 22.500 | 8.750 |
| damaging_hits | 60 | 15.000 | 10.500 | 4.500 |
| blocks | 3 | 0.750 | 0.500 | 0.250 |
| misses | 62 | 15.500 | 11.750 | 3.750 |
| damage | 1797 | 449.250 | 300.000 | 149.250 |
| knockdowns | 6 | 1.500 | 0.250 | 1.250 |
| repeat_knockdowns_within_10s_after_getup | 2 | 0.500 | 0.000 | 0.500 |
| prone_hits | 8 | 2.000 | 1.500 | 0.500 |
| prone_damage | 231 | 57.750 | 40.250 | 17.500 |
| overhead_started | 1 | 0.250 | 0.250 | 0.000 |
| overhead_hits | 0 | 0.000 | 0.000 | 0.000 |
| hit_fraction | — | 0.480 | 0.467 | 0.514 |
| damage_per_hit | — | 29.950 | 28.571 | 33.167 |
| damage_per_s | — | 15.059 | 10.056 | 5.003 |
| prone_damage_fraction | — | 0.129 | 0.134 | 0.117 |
| down_time_fraction | — | — | 0.052 | 0.255 |

| KD in duel | 0 | 1 | 2 | 3+ |
|---|---:|---:|---:|---:|
| Duel fraction | 0.250 | 0.250 | 0.250 | 0.250 |

First knocked-down fighter lost: 1.000 (3 decisive duels with knockdowns).
Observed knockdown journal rows: 6.

Unavailable measurements:

- No knockdown in this duel.
