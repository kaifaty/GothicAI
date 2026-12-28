# Quick preliminary measurement of navigation

2026-10-31.

Frozen **56 ×3 seed = 168 episodes** of validation; full set of 618 routes / 1854 episodes. Consent of significant comparisons: **14/14**, discrepancies 0.

SHA-256 `eval-screen.jsonl`: `47171942087653431b08855ec8c291116fe1a67ca56e44b5d5c97826258949fa`.

## Selection and uncertainty

The selection uses only the finished results it35, BC3, HD, BC4. No new travel for selection was carried out; test unread. Three action seed each selected route is retained: 18102027/18102028/18102029. Source scenarios, seed of the world, limits and physical criteria do not change. Two previous moving training failures missing in original 1491 episodes.

In the old one summary it35 three seed `maleth-fence` missing safety. Harmful falls restored on saved perception-safety-frames by the former appraiser; source files are not rewritten, the absence of a field is not replaced by zero.

The routes run in a fixed SHA-256 order, rounds by stratum: region for each family, additionally place_id for object and type of target/obstacle for each family detour. The first prefix of the family is taken, which retains all its significant paired signs, at least one route of each stratum and two routes of the family. All ten safety productions are saved in their entirety. It is a minimum passing prefix of a given order, not a search for a global minimum of arbitrary subsets.

The order of execution is frozen separately from the selection of the composition: six groups of three worker balanced by historical collector_wall_s four models, without changing scenarios or results.

The total difference is considered to be significant strictly at |Δ| > 2 SE. SE steam-room delta method by route clusters: three seed they are not considered independent routes. For follow, the ratio of total time in the band to the total observed time is used; the impact of the cluster takes into account both denominators. For the rest of the metrics - the proportion of episodes. Transitions require transition_success; safety it is checked both on achieving the goal and on harmful falls; water separately along deep entrances and swimming. For falls/water/swimming less is better.

The retrospective check is done on the same four models that the size is chosen for: it confirms only their order on these validation data. Future model may diverge from full measurement. The fast set does not replace the full and nav-live.

| Family | Routes | Episodes | Prefixed |
|---|---:|---:|---:|
| approach | 2 | 6 | 1 |
| detour | 18 | 54 | 1 |
| follow_below_gate | 2 | 6 | 1 |
| jump | 2 | 6 | 1 |
| object | 16 | 48 | 1 |
| point | 6 | 18 | 1 |
| safety | 10 | 30 | 1 |

## Time

Estimate of busy application time: maximum amount of historical collector_wall_s over 18 assigned to worker, plus 120 with on start-up processes and boot ordinary/jump. This is a weight assessment, not a new benchmark; assembly time and waiting for 20 minutes are not included.  collector_wall_s sum includes simultaneous operation, it is not CPU seconds.

| Model | Full, mine assessment | Quick, mine assessment | Sum collector, with |
|---|---:|---:|---:|
| it35 | 100.14 | 11.69 | 7202.5 |
| bc3 | 104.82 | 10.86 | 6435.4 |
| hd | 193.20 | 18.20 | 13883.7 |
| bc4 | 226.79 | 18.47 | 17020.0 |

## All couples agree

Δ = left-hand model − right-hand, in percentage points; SE also in the "noise" does not impose requirements for the sign. The last column shows all the inconsistencies of the sign, including the insignificant total differences.

| Metric | Pair | Δ full | 2 SE | Δ fast | Consent of significant | Sign |
|---|---|---:|---:|---:|---|---|
| point | it35 − bc3 | -6.667 | 7.227 | -22.222 | noiselessly | coincidentally |
| point | it35 − hd | -3.333 | 7.550 | -16.667 | noiselessly | coincidentally |
| point | it35 − bc4 | -3.889 | 7.277 | -16.667 | noiselessly | coincidentally |
| point | bc3 − hd | +3.333 | 7.210 | +5.556 | noiselessly | coincidentally |
| point | bc3 − bc4 | +2.778 | 4.563 | +5.556 | noiselessly | coincidentally |
| point | hd − bc4 | -0.556 | 6.627 | +0.000 | noiselessly | divergence |
| object | it35 − bc3 | +0.186 | 4.074 | +6.250 | noiselessly | coincidentally |
| object | it35 − hd | -1.304 | 3.711 | +8.333 | noiselessly | divergence |
| object | it35 − bc4 | +4.655 | 4.217 | +14.583 | yes | coincidentally |
| object | bc3 − hd | -1.490 | 3.072 | +2.083 | noiselessly | divergence |
| object | bc3 − bc4 | +4.469 | 3.598 | +8.333 | yes | coincidentally |
| object | hd − bc4 | +5.959 | 3.703 | +6.250 | yes | coincidentally |
| approach | it35 − bc3 | +2.970 | 3.523 | +0.000 | noiselessly | divergence |
| approach | it35 − hd | +1.980 | 2.624 | +0.000 | noiselessly | divergence |
| approach | it35 − bc4 | +1.980 | 3.226 | +0.000 | noiselessly | divergence |
| approach | bc3 − hd | -0.990 | 2.728 | +0.000 | noiselessly | divergence |
| approach | bc3 − bc4 | -0.990 | 3.175 | +0.000 | noiselessly | divergence |
| approach | hd − bc4 | +0.000 | 2.814 | +0.000 | noiselessly | coincidentally |
| follow_below_gate | it35 − bc3 | -12.302 | 3.389 | -25.653 | yes | coincidentally |
| follow_below_gate | it35 − hd | -23.100 | 4.019 | -49.338 | yes | coincidentally |
| follow_below_gate | it35 − bc4 | -5.376 | 3.938 | -8.144 | yes | coincidentally |
| follow_below_gate | bc3 − hd | -10.798 | 2.728 | -23.685 | yes | coincidentally |
| follow_below_gate | bc3 − bc4 | +6.926 | 3.936 | +17.509 | yes | coincidentally |
| follow_below_gate | hd − bc4 | +17.724 | 4.078 | +41.194 | yes | coincidentally |
| jump | it35 − bc3 | -5.926 | 12.587 | -16.667 | noiselessly | coincidentally |
| jump | it35 − hd | -0.741 | 11.109 | +0.000 | noiselessly | divergence |
| jump | it35 − bc4 | +0.000 | 13.401 | +0.000 | noiselessly | coincidentally |
| jump | bc3 − hd | +5.185 | 9.699 | +16.667 | noiselessly | coincidentally |
| jump | bc3 − bc4 | +5.926 | 7.724 | +16.667 | noiselessly | coincidentally |
| jump | hd − bc4 | +0.741 | 10.048 | +0.000 | noiselessly | divergence |
| detour | it35 − bc3 | -12.672 | 5.379 | -20.370 | yes | coincidentally |
| detour | it35 − hd | -14.325 | 5.846 | -14.815 | yes | coincidentally |
| detour | it35 − bc4 | -7.163 | 5.261 | -9.259 | yes | coincidentally |
| detour | bc3 − hd | -1.653 | 4.485 | +5.556 | noiselessly | divergence |
| detour | bc3 − bc4 | +5.510 | 4.381 | +11.111 | yes | coincidentally |
| detour | hd − bc4 | +7.163 | 4.576 | +5.556 | yes | coincidentally |
| safety | it35 − bc3 | -6.667 | 13.333 | -6.667 | noiselessly | coincidentally |
| safety | it35 − hd | -10.000 | 22.333 | -10.000 | noiselessly | coincidentally |
| safety | it35 − bc4 | -10.000 | 20.000 | -10.000 | noiselessly | coincidentally |
| safety | bc3 − hd | -3.333 | 11.967 | -3.333 | noiselessly | coincidentally |
| safety | bc3 − bc4 | -3.333 | 6.667 | -3.333 | noiselessly | coincidentally |
| safety | hd − bc4 | +0.000 | 9.938 | +0.000 | noiselessly | coincidentally |
| harmful_fall | it35 − bc3 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| harmful_fall | it35 − hd | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| harmful_fall | it35 − bc4 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| harmful_fall | bc3 − hd | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| harmful_fall | bc3 − bc4 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| harmful_fall | hd − bc4 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| water | it35 − bc3 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| water | it35 − hd | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| water | it35 − bc4 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| water | bc3 − hd | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| water | bc3 − bc4 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| water | hd − bc4 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| swimming | it35 − bc3 | +11.111 | 22.222 | +11.111 | noiselessly | coincidentally |
| swimming | it35 − hd | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| swimming | it35 − bc4 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |
| swimming | bc3 − hd | -11.111 | 22.222 | -11.111 | noiselessly | coincidentally |
| swimming | bc3 − bc4 | -11.111 | 22.222 | -11.111 | noiselessly | coincidentally |
| swimming | hd − bc4 | +0.000 | 0.000 | +0.000 | noiselessly | coincidentally |

## A real run HD

Application gq `f24f04a5f582`, exit 0. The result is `/mnt/shared/gothic-ai/nav-eval-screen/runs/20261030T214924Z-e9cc38adb/`: standard `nav_rl.py summarize`, `metrics.json`, `timing.json` and QQ `phase.log`.

HD: **131/168** ← Success against **130/168** on historic fast dial. The sum of successes is given for reconciliation and is not used as a selection criterion.

| Phase | One second | Minutes |
|---|---:|---:|
| He's frozen and summarize | 1164.914 | 19.42 |
| Preparation, including assembly | 561.431 | 9.36 |
| No waiting in line | 1726.345 | 28.77 |

The measurement itself is laid in 20 minutes with a reserve of 35.086 s The first cold start with the assembly takes more than 20 minutes; these times don't mix. When we substitute the true HD instead of the historical fast HD, the consensus remains 14/14.

| Metric | HD full-fledged | HD historic | HD fast-moving |
|---|---:|---:|---:|
| point | 76.111% | 94.444% | 94.444% |
| object | 92.737% | 85.417% | 87.500% |
| approach | 96.040% | 100.000% | 100.000% |
| follow_below_gate | 53.376% | 69.993% | 61.435% |
| jump | 14.074% | 0.000% | 0.000% |
| detour | 80.716% | 81.481% | 81.481% |
| safety | 70.000% | 70.000% | 70.000% |
| harmful_fall | 0.000% | 0.000% | 0.000% |
| water | 100.000% | 100.000% | 100.000% |
| swimming | 100.000% | 100.000% | 100.000% |

 HD Repeat Changes follow to -8.558 p.; two pairs of SE — 20.894 p.p. Differences within repeat noise.  follow has only two routes: Quick Dial maintains historical order, but does not give an accurate estimate of the full percentage.

 **152 test-by-test 1,07 with**, `gothic-body-runner` build and all 168 episodes were submitted. Own directories build, cache, base-cache, base-store, .venv and uv-cache removed after application; absence checked separately.


## Launch and selection rule

```bash
bash scripts/nav-eval-screen-remote.sh /absolute/path/to/policy.navbc
```

The team submits one gq application and returns ID without waiting and questioning the queue. Preparation and targeted tests are in your own folder; measurement uses 18 worker, lean, CV, sample, β=0. The weights are copied along the transmitted path on Ryzen. Output — `/mnt/shared/gothic-ai/nav-eval-screen/runs/<run>/`; build and the caches are deleted at the end of the application.

**Repeated utilization runner:** launcher only check your completed results for NAS. When SHA-256 matches all Jivat and launcher sources with the build command, as well as the SHA-256 binary, it copies the finished `gothic-body-runner` into a new result and skips the assemblage command CMake. Otherwise, it collects runner and stores only that executable file next to the result; build remove.  `timing.json` is written with the original and binary hashes and `runner_reused`. Changing the weights alone does not require a new build. Shared engine-cache, gq and other folders do not change.

The first HD run has not yet saved the binary, its build has already been removed. So the first run of the updated launcher will reassemble the runner; further rounds with the same source can be reused. Checking the match of the source, assembly command, binary and the completed result is covered fixture;  reuse time savings by this repeat run were not measured.

Replaying the selection on Ryzen (without new trips):

```bash
python3 scripts/nav_eval_screen.py history --output /absolute/task/history.json
python3 scripts/nav_eval_screen.py freeze --history /absolute/task/history.json \
  --output reports/navigation/2026-10-31-eval-screen/eval-screen.jsonl
python3 scripts/nav_eval_screen.py report --history /absolute/task/history.json \
  --frozen reports/navigation/2026-10-31-eval-screen/eval-screen.jsonl \
  --measured /mnt/shared/gothic-ai/nav-eval-screen/runs/20261030T214924Z-e9cc38adb \
  --output reports/navigation/2026-10-31-eval-screen/README.md
```

After each training, a quick measurement is mandatory. Full validation and nav-live are allowed only if the candidate is not worse than the current best model in excess of 2 paired SE on any criteria. Compare the same frozen routes/seed; for following more time in the lane is better, for harmful falls / deep water / swimming less is better. If there is no observed follow time, the result is incomplete and the candidate does not qualify. Current best — HD; the standard is its real fast run. You can’t choose the best one by a mixed sum of success.

## Initial results

| Model | File | Episodes | SHA-256 |
|---|---|---:|---|
| it35 | `/mnt/shared/gothic-ai/archive/nav-bc3-20261029/validation/it35/metrics.json` | 1491 | `b9be4d3debfe46ad838cad30a612c38dcb8c50975a230a6a7e60bb5ede64876a` |
| it35 | `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/detour-baseline/it35/metrics.json` | 363 | `cf54e4e0fb90ef9e900cef591749464747d151c5471eae5e5af3246effba728b` |
| bc3 | `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/hd-validation/bc3/metrics.json` | 1491 | `893feb69314ef04a0395627788091b1229aabf7b718a1d789d7368869aa27587` |
| bc3 | `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/detour-baseline/bc3/metrics.json` | 363 | `ce870cc0db3c718ff3aac528e148e3bf36a5cec77d6639ee3b4148fef987dede` |
| hd | `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/hd-validation/hd/metrics.json` | 1491 | `58ccfe5ba733cce352b1a70c77bf916c34bf66702536fc7028432774920df64a` |
| hd | `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/hd-detour/metrics.json` | 363 | `6a8710564b33f1839133b7b10c66a8f2dbc5cc816173fce321fe9c2259331c00` |
| bc4 | `/mnt/shared/gothic-ai/nav-bc4/validation/bc4/metrics.json` | 1491 | `d06f8513a2c4776baf4a8cf708ffe71dce2d1aecbaf8e518e6a52668b540dd40` |
| bc4 | `/mnt/shared/gothic-ai/nav-bc4/detour-validation/bc4/metrics.json` | 363 | `19bc60ea48a2e472f6b097f14f7197e2bba6bc2c849d287a4e3496264fc62752` |

Physical footage of the restored safety it35:

- Seed 18102027: `45be039338d988e71c66602d05dc075916ba1ed8c7de599acabc8323a25dc1ec`.
- Seed 18102028: `ca40bcdb625da22e903a3db3250cd068cc249cecdf6aff8681dc7d4d77b5a09f`.
- Seed 18102029: `32c7924033b414d9f87ea6a3fe20dc063a8238b5554dd76d7e78d4904659cefa`.
