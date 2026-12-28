# HD  DAgger4 r1: imposed pace — 2026-11-01

Four configurations completed: 461/461 episode, total 1844. One action seed `18102027`, the first of the round1 validation; starting-point scenario seed preserved. In each configuration of approach 101, object 179, point 60 and detour 121; follow, jump and safety didn't start.

The weights were read unchanged:

- HD: `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/hd-run/policy.navbc`.
- r1: `/mnt/shared/gothic-ai/nav-dagger4/round1/run/policy.navbc`.

Set: `splits.validation` in `/mnt/shared/gothic-ai/nav-demos-v5/manifest.json`, family `approach,object,point`; detour — `/mnt/shared/gothic-ai/archive/nav-bc4-20261030/input/detour-val.jsonl`, same copy as in round1. Two references setup-rejection reused; one of them is approach. In all four configurations, the `(family, id, action_seed)` set coincided with the historical HD/r1 set on this one seed.

The base in all new `episode.json` and summary: `ea8c24940fb0ddcaf787e842f96babea96a5d639086fda0b69ceb4f765f77220`, format `2e0ce75f8375bf11416a3a84686f41e0afc5f433317afbaad81a7da9f03eda35`. Explicit `JIVAT_BASE` points to this NAS database via its own link; `JIVAT_BASE_CACHE/STORE` — inside. CV, gaze, journey memory 4 scaled, without familiar; sampling, β=0, 16 worker. Training didn't start.

## Audit runner

Source round1: `~/gothic-ai/nav-dagger4/source/Jivat/` on Ryzen. In the tree validation/detour-validation file `identity.json` foundless; the revision is determined by comparing Git blob SHA-1 archive files. All files present (3201) matched `Jivat/` revision **`cae7359833965fa1ea4eb856d7afe66a5c7ccef1`**. The only missing 3202 file is `lib/ZenKit/vendor/doctest/doc/markdown/build-systems.md` documentation, not included in the assembly and fingerprint of the importer. The same tree engine has `8043cc5395f04d589f401742e4fe9cab2661478a`; SHA-1 tree-line `Jivat/`: `9c77f5484af01c9774ea2ef2ecdffe30061369eb`.

In the temporary local branch `codex/nav-pace-runner-20261101` from `cae735983` cherry-pick transferred only `4fbcf6145` and `75b44b58f`; obtained by `c2f7353c1` and `bfad5ec104736fb392938cbfade3626e326b8cd6`. V C++ only six lines added override in `navdemos.cpp`. The branch has not been published; main code PR #676 unchanged. When the configuration of the build separately checked the match `BaseFormatSha256` with `2e0ce75f…eda35`.

`JIVAT_NAV_FORCE_PACE=walk|run` redefined `keys.walk` to `select()` after all RNG samples. CLI: `nav_rl.py drive --force-pace walk|run`. In the new metrics, `forced_pace` is equal to `run` or `walk`; flagless and variable — `null`.  run episodes of walk = 0 solutions;  walk episodes of walk = 100% solutions. The final line of reset is not included in the share of decisions.

## Step limits

Multiplier is calculated to new measurements on stored `actions.txt` and `trajectory.txt`  HD and r1 are the same 461 route and seed `18102027` (922 episode). For each trajectory interval, the action is taken on the last line actions with the time ≤ the beginning of the interval. Positive intervals with and without forward or strafe are included jump/climb; turn and contacts are not excluded. Speed – the sum of horizontal physical movements / the sum of game time, separately by walk=0/1.

| Tempo | intervalov | Way, see | Time, with | Average speed, cm/s |
|---|---:|---:|---:|---:|
| run | 132164 | 2714973.710261 | 13209.541000 | 205.531268 |
| walk | 388454 | 2604372.796166 | 38827.233000 | 67.075931 |

Multiplier: **3.064158265** = average speed run / average speed walk. The initial limit of each route is 240000 ms. For walk, a copy of the command with `limit_ms = ceil(240000 × 3.064158265)` = **735398 ms**; original ID, routes, seed and `validation_scenario` are saved. For run, the limit is 240000 ms.

## Results

The median of the game time includes all episodes, including those that ended on the limit. `turn_only`: turn ≠ 0 and forward = strafe = 0. `idle`: forward = strafe = turn = jump = climb = 0. Both shares – sum of the relevant decisions / sum of all the family decisions; walk by itself does not exclude idle.

| Model / forced_pace | Family | n | arrived | Share, % | Mediana, with | turn_only, % | idle, % |
|---|---|---:|---:|---:|---:|---:|---:|
| hd / run | approach | 101 | 97 | 96.039604 | 26.233000 | 16.340809 | 4.170278 |
| hd / run | object | 179 | 170 | 94.972067 | 9.767000 | 13.575979 | 3.319085 |
| hd / run | point | 60 | 51 | 85.000000 | 27.417000 | 12.195402 | 6.091965 |
| hd / run | detour | 121 | 106 | 87.603306 | 13.900000 | 12.066867 | 3.397235 |
| r1 / run | approach | 101 | 96 | 95.049505 | 42.733000 | 13.549978 | 3.572797 |
| r1 / run | object | 179 | 165 | 92.178771 | 13.333000 | 15.071308 | 6.899077 |
| r1 / run | point | 60 | 52 | 86.666667 | 31.266500 | 11.213568 | 7.230776 |
| r1 / run | detour | 121 | 100 | 82.644628 | 16.567000 | 14.886167 | 7.009017 |
| hd / walk | approach | 101 | 99 | 98.019802 | 44.767000 | 11.169919 | 5.942779 |
| hd / walk | object | 179 | 168 | 93.854749 | 35.900000 | 7.505669 | 6.153994 |
| hd / walk | point | 60 | 47 | 78.333333 | 103.833000 | 8.278952 | 12.997901 |
| hd / walk | detour | 121 | 91 | 75.206612 | 46.700000 | 10.145361 | 8.988055 |
| r1 / walk | approach | 101 | 98 | 97.029703 | 57.800000 | 17.672997 | 4.456116 |
| r1 / walk | object | 179 | 165 | 92.178771 | 69.500000 | 17.336631 | 6.087819 |
| r1 / walk | point | 60 | 50 | 83.333333 | 111.900000 | 12.520878 | 5.324856 |
| r1 / walk | detour | 121 | 89 | 73.553719 | 62.233000 | 14.595587 | 6.142328 |

## Paired differences r1 − HD

For arrived, the difference of shares;  turn_only and idle: Difference in the ratio of the sum of solutions.  SE — delta method pairs on routes. For the median difference – 5000 paired bootstrap route samples, seed `18102027`. There's one route seed.  SE = number is a significant difference / SE; for zero difference and SE — 0. p.p. - percentage points.

The "No override" columns are re-calculated from round1 validation and detour-val only on the same seed and the same routes. Source files: r1 — `/mnt/shared/gothic-ai/nav-dagger4/round1/{validation,detour-validation}/r1/metrics.json`; HD — `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/{hd-validation/hd,hd-detour}/metrics.json`. Fingerprint historical HD is not recorded;  r1 binding to `ea8c2494…77220` described in report round1.

| Family | Metric | Without override: Δ | SE | Δ/SE | run: Δ | SE | Δ/SE | walk: Δ | SE | Δ/SE |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| approach | arrived, p. | -10.891089 | 3.418352 | -3.186 | -0.990099 | 2.222767 | -0.445 | -0.990099 | 1.720609 | -0.575 |
| approach | median of time, with | 18.067000 | 5.957014 | 3.033 | 16.500000 | 6.374975 | 2.588 | 13.033000 | 6.008124 | 2.169 |
| approach | turn_only, p. | 4.566099 | 1.392894 | 3.278 | -2.790831 | 1.577885 | -1.769 | 6.503078 | 1.195207 | 5.441 |
| approach | idle, p. | -3.013450 | 3.672186 | -0.821 | -0.597481 | 0.565366 | -1.057 | -1.486663 | 1.213203 | -1.225 |
| object | arrived, p. | -5.586592 | 2.712406 | -2.060 | -2.793296 | 2.300364 | -1.214 | -1.675978 | 2.166108 | -0.774 |
| object | median of time, with | 24.567000 | 3.535071 | 6.950 | 3.566000 | 1.324680 | 2.692 | 33.600000 | 6.706567 | 5.010 |
| object | turn_only, p. | 5.803197 | 1.010680 | 5.742 | 1.495329 | 1.271406 | 1.176 | 9.830963 | 1.158449 | 8.486 |
| object | idle, p. | 1.866045 | 1.601381 | 1.165 | 3.579992 | 1.904838 | 1.879 | -0.066174 | 2.986441 | -0.022 |
| point | arrived, p. | -3.333333 | 5.806030 | -0.574 | 1.666667 | 5.037524 | 0.331 | 5.000000 | 5.536219 | 0.903 |
| point | median of time, with | 23.083000 | 17.759054 | 1.300 | 3.849500 | 10.610511 | 0.363 | 8.067000 | 19.209338 | 0.420 |
| point | turn_only, p. | 4.557313 | 1.133511 | 4.021 | -0.981834 | 1.254508 | -0.783 | 4.241927 | 1.520541 | 2.790 |
| point | idle, p. | -3.045597 | 3.703982 | -0.822 | 1.138811 | 2.621690 | 0.434 | -7.673044 | 4.577610 | -1.676 |
| detour | arrived, p. | -4.958678 | 3.288522 | -1.508 | -4.958678 | 3.288522 | -1.508 | -1.652893 | 3.316100 | -0.498 |
| detour | median of time, with | 8.267000 | 3.403943 | 2.429 | 2.667000 | 1.384999 | 1.926 | 15.533000 | 6.072817 | 2.558 |
| detour | turn_only, p. | 3.328258 | 1.192673 | 2.791 | 2.819300 | 1.944195 | 1.450 | 4.450226 | 2.946723 | 1.510 |
| detour | idle, p. | 1.209716 | 0.296675 | 4.078 | 3.611782 | 1.817845 | 1.987 | -2.845726 | 3.521126 | -0.808 |

## Time and checks

Prior to the first complete configuration: separate preparation/diagnosis of 535.380 s, the rest of its 572.861 s, HD/run 2207.521 s Evaluation of four configurations after the first complete: all preparation/diagnosis + `2 × (1 + множитель) × время HD/run` = 19051.673 s (5.292 h); limit - 21600 s

| Configuration | gq | Episodes | Freeze, with | Busy at gq, with | Exit |
|---|---|---:|---:|---:|---:|
| hd/run | `96f269f1c5f2` | 461/461 | 2207.521 | 2780.382 | 0 |
| r1/run | `961173de8820` | 461/461 | 2614.652 | 2648.086 | 0 |
| hd/walk | `5abbf7e5d5b8` / `aa19fe3a2fc8` | 461/461 | 4672.061 | 4706.136 | 0 |
| r1/walk | `2c665996cf35` / `0bf764c6114c` | 461/461 | 6410.453 | 6443.952 | 0 |
| First preparation on the new engine | `275ab70464f9` | 0 | — | 521.198 | 1 |
| Diagnosis: arguments GDB | `97376ddf961b` | 0 | — | 2.191 | 0 |
| Diagnostics of the database format | `7c30dc15ee9f` | 0 | — | 2.028 | 0 |
| Preparation of the old audit: absent build-helper | `6e88e0c16add` | 0 | — | 9.964 | 1 |

Total employment of all completed Ryzen applications, including previous move: **17113.935 c (4.754 h)**. Each one was launched through `scripts/nav_job.py`; four configurations - gq `batch`, 24 stream, CPU quota 2400% memory 14 GiB. Outside the batch 2 -hour application, each walk is divided into normal (340 episodes) and detour (121); the routes, seed, commands and model between the parts did not change. Diagnostics of previous move - quick, 4 flow, 4 GiB. Waiting for a queue is not included in the budget.  `94867fcd41e5` application cancelled to admission, computation did not perform. In the previous course, the new `a18b6aff…` engine stopped before the first episode on an incompatible fixed base; these 525,417 c included in the budget.

## Checking without a flag

Three fixed r1 success episodes from round1: one each point, object, and one each detour, action seed 18102027. Selected before new runs: in each family, the shortest successful episode lasting ≥5 s, with equality - the smaller ID.  scenario seed, routes, weights and full 240000 ms limit retained. Flag and env off. Comparison of new `actions.txt` and original round1 without re-execution of the previous build.

| Family | ID | Line actions: round1 /Repeat | By-byte coincidence actions | Coincidence trajectory | SHA-256 actions |
|---|---|---:|---|---|---|
| point | `point-ef7a3ca0eb75cec2` | 100 / 100 | yes | yes | `3bfb4300d649ff509c6a7f524bc56975e4d6af59762877c580b20c1162673665` |
| object | `object-5b11d62ec0d51099` | 53 / 53 | yes | yes | `c9480b7f2b25441f5c18aeef19032f57c794bd9eeb37526fe3f778c1a801ea2e` |
| detour | `detour-011c1560f3def671` | 55 / 55 | yes | yes | `463822ca983380853d8e2d8d7e569acab0fe9d3176b4a20e16ecfa6804dffa12` |

Mac-the main change was made in the previous; navpolicy unchanged. For the main change, the target `test_nav_rl.py` and `test_nav_drive.py`: first 188 passed / 2 failed / 1 skipped due to missing Pillow; after installing Pillow without editing the code - 191 passed per 8,03 s After clarifying env for direct collect — 28 passed per 1,75 s Compatible with the old revision with two cherry-pick — 188 passed for 2,87 s Complete regression has not started. Own Ryzen assemblies and caches removed;  `~/gothic-ai/nav-forced-pace-20261101` folder is missing after deleting free 89028665344 bytes (82,914 GiB). Temporary local worktree removed.

Data from four configurations: `/mnt/shared/gothic-ai/nav-forced-pace-20261101/results/{hd-run,r1-run,hd-walk,r1-walk}/metrics.json`;  `episode.json`, `actions.txt` and `trajectory.txt` are stored in each episode. Speeds and comparisons without a flag – `speed.json` and `equivalence.json` in the same folder.
