# Isolation of navigation episodes — 2026-11-11

 [debt #937](https://github.com/kaifaty/GothicAI/issues/937) check passed: **0/20 divergence** between 6 and 12 runner after forks turned on; same assembly with old wrapper — **1/20**. A separate episode was repeated bitwise first, after other episodes and after interruption of the process with a new one runner.

## Change of change

The old reset has already rebooted the world; between episodes, the state of the process was maintained. Common `scripts/navmesh_measure.py::Runner`, user-owned `nav_rl.new_runner`, `collect_nav_demos.runner_type` and the other side of the street, it's always going to be `--fork-reset --serial-workers` together `--stdio` and anchor `JIVAT_PHYSICS_THREADS=0`. The downloaded template does not simulate; each reset is played in its new fork. The navigation code, teachers, policies, awards and `episode.json` format have not changed.

After the review, runner is launched in its own process group (`start_new_session=True`); when closed after the watchman, the whole group receives TERM, then KILL, even if the template has already been completed, so that the busy fork does not become an orphan; check after review – 168 passed, without re-starting the test benchs.

**Navmesh is selected from the file cache in each fork:** 40/40 the 11 283 468 byte median `navmesh-stats.load_seconds` — **0,1673 with** (0,1618–0,1798), geometry extraction - 0,2469 s This allows you to use the ready-made runner mechanism without expanding the arena `--fork-prefix`. The wrapper saves the `navmesh build` command of the initial script and substitutes it for the episode script unless the script itself builds intrusively. The actual script is saved in the episode catalog as `scenario.bench`.

## Data and comparison method

- Same 20 ID follow from `nav-teacher-stall/diagnose/teacher-exit-on-1abd65d591b3b054f6db-09b869beba/episodes`; full productions and seed — `runs/routes.json` on NAS.
- Memory teacher, `teacher-exit on`, `follow-lost aside`, `follow-guidance trail`, `follow-run on`, CV, horizon 240 000 ms. Each episode yielded 2400 solutions; four episodes – 80 episodes / 192 000 decisions.
- Series: old wrapper with 6 and 12 runner, then new with 6 and 12. The old wrapper is preserved in `tools/navmesh_measure_before.py`; binary one for all series.
- Origins of change - commit `9d41020ee`; enginewood — `d1799fb948c2f6e9d5106ffc1929cb9138685be6`.
- SHA-256 runner: `c283bf8bb33daeafb1546e0402b6659202e81e6be5e472f435b38fb0b8261fbb`.
- Ready base: `c885037e0d829cfdaea7fc5db0b034d11eda6d678b30446ced78a39e36dfd09e`.

Only six numerical measurement fields were removed from the original `episode.json` bytes: `memory_update_us`, `memory_view_us`, `record_us_mean`, `record_us_max`, `wall_seconds`, `decisions_per_second`. The result is saved as `episode.stable.json`, without indiscriminate and re-serialization of the remaining fields.  `elapsed_ms` simulations and other fields are saved. `actions.txt`  `trajectory.txt` was compared as the original bytes; no tolerances.

| File | The discrepancies to, from 20 | After, from 20 |
|---|---:|---:|
| JSON six-field | 1 | 0 |
| `actions.txt` | 1 | 0 |
| `trajectory.txt` | 1 | 0 |

In the old mode, `follow-a1f36bb6fb95b3fa` differed in all three files. Historical 4/20 from issue re-assembly;  1/20 measured again on the current binary and base. In the new series, this route is also the same for both pool sizes.

## First, after the story and after the interruption

`follow-2367ff19a82ff774`, seed **19102066**, done:

1. First time after the preparation of a new runner.
2.  runner after `follow-05959f69a1597da6` and its predecessor `follow-04c9a05468751d9e` (seed 19102075).
3. After an unfinished episode: 600 steps, SIGKILL own active fork and pattern, then new runner and repeat target route.

All three results matched each other and the target episode of both new series: **5/5 coincidence** for each file. All have 2400 solutions, 5 solutions without a starter cell, share in the band 0,956041716.

| File | Common SHA-256 |
|---|---|
| `episode.stable.json` | `c3493f302d42a43f34442f6102ddd700ef7341d78b0b237441634141d3517454` |
| `actions.txt` | `5395a126d521b0cd791567c893e28b8a641ea751b7ec6f1df1857f715a0f0b21` |
| `trajectory.txt` | `b429024ead3bdeea97ab2d3db54284e8f4987a92f3740db065588cc96b64c937` |

The data contains 85 of completed episodes and one intentionally interrupted episode, without a finished episode `episode.json`.

## Cost

All series were consecutive in one application **`gq batch`, 12 flow, CPU quota 1200%, RAM 10G**. Episode time includes reset, in-coupling and execution.  20 collection measured from common readiness barrier runner; the full time of the series also includes initial preparation and closing.  NAS queue, assembly and transfer are excluded. This is the actual price of these launches on a `gq` shared machine.

| Mode | Runner | Middle episode, with | Mediana, with | Collection 20, with | With preparation, with |
|---|---:|---:|---:|---:|---:|
| The old one reset | 6 | 123,10 | 123,88 | 477,12 | 555,40 |
| Fork reset | 6 | 139,19 | 139,31 | 557,03 | 622,50 |
| The old one reset | 12 | 196,06 | 232,27 | 376,64 | 508,14 |
| Fork reset | 12 | 141,87 | 147,23 | 285,85 | 399,63 |

Gathering twenty: **+16,7%** at 6 runner and **−24,1%** at 12. Medium episode: +13,1% and −27,6%. No slowdown over 20%. The initial preparation is shown separately: the old 6 runner series had to build all 6 caches for the current base, with 12 still being built 6; the new series started with the finished files. Therefore, the price of the collection itself should be compared by the column "Collection 20".

## Checks

- `python3 scripts/check.py run` — **166 passed**, 10,85 s
- Neighboring `test_nav_drive.py`, `test_nav_demos.py`, `test_body_runner_step_profile.py` — **76 passed**, 4,94 s The new `test_nav_rl.py` test checks the launch arguments, overlapping the external `JIVAT_PHYSICS_THREADS=8` with the 0 value and loading in tandem with each reset.
- `bash scripts/build-engine.sh`  Mac — exit 0, game assembled.
- Build `gothic-body-runner` and `content-convert` on Ryzen — exit 0, `gq quick` **d6125709b745**.
- Six arenas from `body_fork_reset_check.py`, its `play` and `canonical`: full reset, fork reset and fork reset with `--fork-prefix` — **18/18 episode**,  **2888 lineage** in each mode; initial states, final states and all lines coincide. `gq batch` **83dec97f7f18**, exit 0.
- Navigational check of order and interruption — `gq batch` **6e180e20a6b4**, exit 0; **1/20 → 0/20**, three separate repetitions matched. Archiving with reconciliation — **918 568 041 byte**.

The first start of P30 (**b66d586fb3d0**) did not reach the arena: the base from the old run of `032e902a…` has an incompatible import format with the current engine. After selecting the ready current base, the entire check was completed; this same base is used in both navigation modes. Outside of the task: `ObserverRunner` masks this initialization error with a message `schema/ID mismatch`; his code hasn't changed.

## Where are the results

The root of raw data — **`/mnt/shared/gothic-ai/nav-episode-isolation/`**:

- `runs/check.json`, `runs/comparison.json`, `runs/routes.json` — final comparisons and initial formulations.
- `runs/{full,fork}-p{06,12}/` — all episodes, actually executed scripts, cache measurements and `timing.json` with each episode time.
- `runs/individual/{first,history,after,partial,resume}/` — separate check of order and interruption.
- `p30-equivalence/` — state and full journals of the three modes P30.
- `tools/verify.py`, `tools/run.sh`, `tools/p30.py`, `tools/p30.sh`, `tools/build.sh`, both versions of Python wrappers – completed checks and preparation; `runner/gothic-body-runner` — test-case SHA-256. Logs of assemblies and inspections lie next to the root.

Comparisons with runs before insulation **slippery**. Basic runs need to be overtaken with the new regime; it's also written in [stand-room](../../../docs/navigation-training.md#plan-and-log).
