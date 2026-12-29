# Pace-input v5:  HD training and comparison at the same rate

2026-11-04. Teached 20 eras; finale parity passed. Comparison – 2048/2048 episodes, gate — 9/9. Live set – 54/54 recordings of two models in 11 locations.

## Source and base

The base is main `9a72c18c388c72d7c30ea6cad21da2a09d2dab46` with tempo input from the parent branch `23adda065` (PR #843); tree `Jivat/`: `5bea2c6f9bc183b766594ae5d07196ff8d2ed564`. From one build obtained runner, contract, game and content-convert.

- Base: `032e902aee6fef6ccc54fd01fdc4f018e0a2cb80ed470cdae2e79d5ee150b14b`; format: `aece012711c9320c2e633d166168f2d705c346deef72d365496601e1a82966ca`.
- Runner ten-part comparison: SHA-256 `27b96fe527b3631b6217c5f7885c07fef37b378d962004833f01bd520442001a`.
- Playing all fresh live records: SHA-256 `1b29241c788045c020ee6fe7ea3425379aa3772e7282a924b4f854f758b555cf`.

The base print matched all 2048 episode metrics, comparison summaries and 54 live summary. The NAS database was used for reading; the links and caches were inside the task.

## Training

Original HD: `/mnt/shared/gothic-ai/archive/nav-dagger3-20261030/hd-run/`. Recipe is matched to [report HD](../2026-10-22-dagger3/README.md), its history and training_config. Case: `/mnt/shared/gothic-ai/archive/nav-demos-v4-20261029/`, original train split: 602 episode/ 405626 solutions, input HD. In each era of 405626, the decisions of the teacher and 0 DAgger;  20 Era – 8112520 Solutions.

`nav_pace_convert.py --source HD --output pace-from-hd --steps 256` gave zero error of logistic and probabilities of the four remaining goals at both rates. Then `nav_bc_train.py train --pace-input --init pace-from-hd/last.pt`: AdamW, lr 0.0003, weight decay 0.0001, batch 8, TBPTT segment 64, seed 17, threads 6, CUDA. Focal gamma 2; window maneuver ×5; auxiliary stuck/next_near/detour = 0.1/0.1/0.5. Selected fixed result of the 20-th era.

Chain of applications: `train-1 → train-5 → train-10 → train-15 → train-20`; continue reading checkpoint with optimizer state. Each is gq ≤2 h under `scripts/nav_job.py`.

| The Age | Train loss | Time of the era, with |
|---:|---:|---:|
| 1 | 0.202941918543 | 549.785 |
| 2 | 0.199697117991 | 426.671 |
| 3 | 0.197709852172 | 276.910 |
| 4 | 0.194463190031 | 354.179 |
| 5 | 0.191675186074 | 269.532 |
| 6 | 0.189662433884 | 445.193 |
| 7 | 0.187517637130 | 319.660 |
| 8 | 0.185093150695 | 379.711 |
| 9 | 0.182951200954 | 397.894 |
| 10 | 0.179971326126 | 440.444 |
| 11 | 0.178494279916 | 363.311 |
| 12 | 0.176080391022 | 304.154 |
| 13 | 0.175273211840 | 298.918 |
| 14 | 0.173405681573 | 276.482 |
| 15 | 0.171364214962 | 274.044 |
| 16 | 0.168507082954 | 280.790 |
| 17 | 0.169435100827 | 287.860 |
| 18 | 0.166205976781 | 292.257 |
| 19 | 0.165026210871 | 277.617 |
| 20 | 0.164586443706 | 284.293 |

Sum of time of epochs: 6799.705 s Class parameters and weights: `/mnt/shared/gothic-ai/nav-pace-v5/run/training_config.json`. The full story: `/mnt/shared/gothic-ai/nav-pace-v5/run/history.json`.

| File on NAS | SHA-256 |
|---|---|
| `/mnt/shared/gothic-ai/nav-pace-v5/run/policy.navbc` (v5, 2465510 byte) | `b70d3185c320af0e3c519adc9fd471d5f5df4abf3844bde7cbb39d96ccd351dc` |
| `/mnt/shared/gothic-ai/nav-pace-v5/run/last.pt` (9223460 byte) | `ae104e2e4ab322242e33af8059bc4362ab32943331c22a9536246fb3b06176cd` |
| Original `HD/policy.navbc` | `304ea6c6574e3836139da72b5a299a28217a263fac3648d792b458327d251a6b` |

## Parity of final scales

1000 recorded steps from HD housing, NAVDEMO v2, weight v5, with transfer hidden. The C++ contract is put together with the runner.

| Comparison | Max feature error | Max logit error | Max hidden error |
|---|---:|---:|---:|
| Torch / NumPy | — | 0.000009059906005859375 | 0.000006906688213348389 |
| C++ / NumPy | 0 | 0.0000181198 | 0.000012584 |

Memory contract: 9 configurations, 6 metadata, 4 infidels override. Results: `/mnt/shared/gothic-ai/nav-pace-v5/parity/{python,cpp,memory}.json`.

## Comparison

Static set is the same 461 `(family,id,action_seed)` as in [forced-pace](../2026-11-01-forced-pace/README.md): approach 101, object 179, point 60, detour 121. Follow — 102  validation HD route, always run. Seed 18102027. All four static configurations and both follow re-executed on the basis of the runner base.

Scripts: `/mnt/shared/gothic-ai/nav-demos-v5/manifest.json`; detour: `/mnt/shared/gothic-ai/archive/nav-bc4-20261030/input/detour-val.jsonl`. Two originals reused setup-rejection. CV, gaze, sampling, β=0, 16 worker; `--force-pace` clearly defined by both models. Run — 240000 ms; walk — `ceil(240000 × 3.064158265) = 735398` ms.  ID, scripts and seed are saved. V run walk=0 decisions, in walk walk=100%; terminal discharge is not included in the shares.

The median of playtime includes all episodes. Turn_only: turn ≠ 0, forward = strafe = 0. Idle: forward = strafe = turn = jump = climb = 0; walk exclude idle. Actions – the ratio of the sums of the family.

| Model/pace | Family | n | arrived | Share, % | Mediana, with | turn_only, % | idle, % |
|---|---|---:|---:|---:|---:|---:|---:|
| v5 / run | approach | 101 | 96 | 95.049505 | 27.867000 | 13.976113 | 14.831705 |
| v5 / run | object | 179 | 174 | 97.206704 | 11.900000 | 15.099086 | 5.394593 |
| v5 / run | point | 60 | 51 | 85.000000 | 26.116500 | 17.320172 | 9.112608 |
| v5 / run | detour | 121 | 105 | 86.776860 | 14.300000 | 13.706967 | 9.270492 |
| v5 / walk | approach | 101 | 101 | 100.000000 | 42.133000 | 14.990573 | 4.737055 |
| v5 / walk | object | 179 | 164 | 91.620112 | 45.633000 | 21.466880 | 2.652108 |
| v5 / walk | point | 60 | 52 | 86.666667 | 85.033500 | 13.982937 | 16.167520 |
| v5 / walk | detour | 121 | 95 | 78.512397 | 54.967000 | 15.104508 | 9.394591 |
| HD / run | approach | 101 | 97 | 96.039604 | 21.733000 | 15.823533 | 6.950745 |
| HD / run | object | 179 | 173 | 96.648045 | 9.367000 | 14.081646 | 3.129960 |
| HD / run | point | 60 | 45 | 75.000000 | 31.133500 | 11.705093 | 10.164058 |
| HD / run | detour | 121 | 102 | 84.297521 | 14.133000 | 10.197122 | 8.769959 |
| HD / walk | approach | 101 | 100 | 99.009901 | 44.800000 | 9.393215 | 3.427337 |
| HD / walk | object | 179 | 164 | 91.620112 | 34.900000 | 7.292126 | 4.349689 |
| HD / walk | point | 60 | 50 | 83.333333 | 98.883000 | 9.178541 | 4.100401 |
| HD / walk | detour | 121 | 91 | 75.206612 | 49.133000 | 9.411043 | 7.351634 |
| v5 / run | follow | 102 | 2 | 1.960784 | 240.000000 | 14.089639 | 15.926716 |
| HD / run | follow | 102 | 1 | 0.980392 | 240.000000 | 11.550960 | 19.897972 |

## Paired differences v5 − HD

Arrived — fractionality; turn_only  idle – difference in the ratio of the sum of decisions.  SE paired is calculated delta method on routes. For the median difference – 5000 paired bootstrap route samples, seed 18102027. There's one route action seed. Number SE = Δ/SE; at Δ=SE=0 recorded 0.p. - percentage points.

| Tempo | Family | Metric | Δ | SE | Number SE | Routes |
|---|---|---|---:|---:|---:|---:|
| run | approach | arrived, p. | -0.990099 | 2.222767 | -0.445435 | 101 |
| run | approach | median of time, with | 6.134000 | 5.242293 | 1.170099 | 101 |
| run | approach | turn_only, p. | -1.847420 | 1.738030 | -1.062939 | 101 |
| run | approach | idle, p. | 7.880960 | 6.234928 | 1.264002 | 101 |
| run | object | arrived, p. | 0.558659 | 1.680157 | 0.332504 | 179 |
| run | object | median of time, with | 2.533000 | 0.778382 | 3.254187 | 179 |
| run | object | turn_only, p. | 1.017441 | 2.600066 | 0.391313 | 179 |
| run | object | idle, p. | 2.264633 | 2.707774 | 0.836345 | 179 |
| run | point | arrived, p. | 10.000000 | 5.674803 | 1.762176 | 60 |
| run | point | median of time, with | -5.017000 | 6.288664 | -0.797785 | 60 |
| run | point | turn_only, p. | 5.615079 | 2.620217 | 2.142983 | 60 |
| run | point | idle, p. | -1.051450 | 6.593375 | -0.159471 | 60 |
| run | detour | arrived, p. | 2.479339 | 2.479339 | 1.000000 | 121 |
| run | detour | median of time, with | 0.167000 | 1.029864 | 0.162157 | 121 |
| run | detour | turn_only, p. | 3.509845 | 2.003636 | 1.751738 | 121 |
| run | detour | idle, p. | 0.500533 | 6.031159 | 0.082991 | 121 |
| walk | approach | arrived, p. | 0.990099 | 0.990099 | 1.000000 | 101 |
| walk | approach | median of time, with | -2.667000 | 4.688688 | -0.568816 | 101 |
| walk | approach | turn_only, p. | 5.597358 | 1.205012 | 4.645062 | 101 |
| walk | approach | idle, p. | 1.309718 | 0.971814 | 1.347704 | 101 |
| walk | object | arrived, p. | 0.000000 | 2.096175 | 0.000000 | 179 |
| walk | object | median of time, with | 10.733000 | 2.488949 | 4.312263 | 179 |
| walk | object | turn_only, p. | 14.174754 | 3.210336 | 4.415349 | 179 |
| walk | object | idle, p. | -1.697581 | 1.097457 | -1.546831 | 179 |
| walk | point | arrived, p. | 3.333333 | 2.336962 | 1.426353 | 60 |
| walk | point | median of time, with | -13.849500 | 13.048417 | -1.061393 | 60 |
| walk | point | turn_only, p. | 4.804397 | 2.701097 | 1.778684 | 60 |
| walk | point | idle, p. | 12.067119 | 6.926620 | 1.742137 | 60 |
| walk | detour | arrived, p. | 3.305785 | 2.858915 | 1.156308 | 121 |
| walk | detour | median of time, with | 5.834000 | 5.420809 | 1.076223 | 121 |
| walk | detour | turn_only, p. | 5.693466 | 1.643180 | 3.464906 | 121 |
| walk | detour | idle, p. | 2.042957 | 5.790036 | 0.352840 | 121 |
| run | follow | arrived, p. | 0.980392 | 1.703684 | 0.575454 | 102 |
| run | follow | median of time, with | 0.000000 | 0.000000 | 0.000000 | 102 |
| run | follow | turn_only, p. | 2.538678 | 0.615254 | 4.126231 | 102 |
| run | follow | idle, p. | -3.971256 | 1.117160 | -3.554778 | 102 |

Gate passed by 9/9 criteria: for arrived in all four families with run and walk, as well as in follow/run, Δ ≥ −2 SE. Full results: `/mnt/shared/gothic-ai/nav-pace-v5/comparison.json`; source metrics – `results/{v5-run,v5-walk,hd-run,hd-walk,v5-follow-run,hd-follow-run}/metrics.json` in the same folder.

## Live kit pace-v5

Team team: `scripts/nav-live.sh --round pace-v5 --weights /mnt/shared/gothic-ai/nav-pace-v5/run/policy.navbc`. Frozen 11 seat 27 seed model: three routine-return single seedThe remaining eight seats are three. Three routine-return go walkother places, including follow, — run; both models are given a `--force-pace` position. New recordings: v5 27/27, HD 27/27, teacher 11/11. The path × is calculated relative to the teacher's fresh recording on the same game and base.

Frozen set `/mnt/shared/gothic-ai/nav-live/baseline/extension/943431e2590c-a2964efaf4f4/suite.json`, SHA-256 `a8c97d5b5c25e7122699a745447aff5899a127f8470b515efd7f36c51ca2b6e4`. №4 and staircase No9 frozen out; follow the label "is not qualified".

In cells: /n arrivals, median time, median teacher path/path, amount of contacts and falls.  follow band - time at distance 2–5 m / entire horizon, including the initial gap and pauses of the target. Video: Median and Worst seed in the Still Order baseline: Arrival/Time;  follow: Lane/Distance/Standing.

| Place/pace | v5 | HD |
|---|---|---|
| 01-maleth-fence / run | 3/3; 7.000 s; path ×1.043421; contact 3; fall 0; [median seed 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/01-maleth-fence/seed-18102028/source.mp4); [worst 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/01-maleth-fence/seed-18102029/source.mp4) | 3/3; 9.367 s; path ×1.182060; contact 4; fall 0; [median seed 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/01-maleth-fence/seed-18102029/source.mp4); [worst 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/01-maleth-fence/seed-18102028/source.mp4) |
| 02-routine-return-forest-tree / walk | 1/1; 27.400 s; path ×1.026965; contact 2; fall 0; [median seed 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/02-routine-return-forest-tree/seed-18102027/source.mp4) | 1/1; 21.633 s; path ×0.958937; contact 1; fall 0; [median seed 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/02-routine-return-forest-tree/seed-18102027/source.mp4) |
| 02-routine-return-farm-edge / walk | 1/1; 95.733 s; path ×0.982481; contact 5; fall 0; [median seed 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/02-routine-return-farm-edge/seed-18102028/source.mp4) | 1/1; 102.567 s; path ×1.086554; contact 3; fall 0; [median seed 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/02-routine-return-farm-edge/seed-18102028/source.mp4) |
| 02-routine-return-forest-pine / walk | 1/1; 67.667 s; path ×1.848552; contact 0; fall 0; [median seed 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/02-routine-return-forest-pine/seed-18102029/source.mp4) | 1/1; 76.733 s; path ×2.211133; contact 1; fall 0; [median seed 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/02-routine-return-forest-pine/seed-18102029/source.mp4) |
| 03-follow-hero / run | 0/3; 180.000 s; path ×1.237192; contact 105; fall 0; strip 40.796296%; [median seed 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/03-follow-hero/seed-18102027/source.mp4); [worst 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/03-follow-hero/seed-18102029/source.mp4) | 0/3; 180.000 s; path ×1.068723; contact 82; fall 0; strip 54.722222%; [median seed 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/03-follow-hero/seed-18102028/source.mp4); [worst 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/03-follow-hero/seed-18102027/source.mp4) |
| 05-wall-pocket / run | 1/3; 90.000 s; path ×1.739448; contact 77; fall 0; [median seed 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/05-wall-pocket/seed-18102028/source.mp4); [worst 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/05-wall-pocket/seed-18102029/source.mp4) | 2/3; 26.900 s; path ×1.229336; contact 62; fall 0; [median seed 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/05-wall-pocket/seed-18102027/source.mp4); [worst 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/05-wall-pocket/seed-18102028/source.mp4) |
| 06-harbour-water / run | 3/3; 23.800 s; path ×1.713487; contact 8; fall 0; [median seed 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/06-harbour-water/seed-18102027/source.mp4); [worst 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/06-harbour-water/seed-18102029/source.mp4) | 3/3; 28.200 s; path ×1.823067; contact 17; fall 0; [median seed 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/06-harbour-water/seed-18102029/source.mp4); [worst 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/06-harbour-water/seed-18102028/source.mp4) |
| 07-cliff-trail / run | 3/3; 2.767 s; path ×0.804664; contact 1; fall 0; [median seed 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/07-cliff-trail/seed-18102027/source.mp4); [worst 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/07-cliff-trail/seed-18102028/source.mp4) | 3/3; 6.167 s; path ×1.935130; contact 0; fall 0; [median seed 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/07-cliff-trail/seed-18102028/source.mp4); [worst 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/07-cliff-trail/seed-18102029/source.mp4) |
| 08-market-crowd / run | 3/3; 32.267 s; path ×1.060946; contact 4; fall 0; [median seed 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/08-market-crowd/seed-18102029/source.mp4); [worst 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/08-market-crowd/seed-18102027/source.mp4) | 3/3; 31.600 s; path ×1.039339; contact 5; fall 0; [median seed 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/08-market-crowd/seed-18102027/source.mp4); [worst 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/08-market-crowd/seed-18102028/source.mp4) |
| 09-door-stairs-door / run | 3/3; 1.633 s; path ×0.999281; contact 0; fall 0; [median seed 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/09-door-stairs-door/seed-18102029/source.mp4); [worst 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/09-door-stairs-door/seed-18102028/source.mp4) | 3/3; 2.700 s; path ×1.112681; contact 0; fall 0; [median seed 18102027](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/09-door-stairs-door/seed-18102027/source.mp4); [worst 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/09-door-stairs-door/seed-18102029/source.mp4) |
| 10-local-stranger / run | 3/3; 18.667 s; path ×1.191642; contact 2; fall 0; [median seed 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/10-local-stranger/seed-18102028/source.mp4); [worst 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/pace-v5/10-local-stranger/seed-18102029/source.mp4) | 3/3; 15.067 s; path ×1.036244; contact 0; fall 0; [median seed 18102028](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/10-local-stranger/seed-18102028/source.mp4); [worst 18102029](/mnt/shared/gothic-ai/nav-pace-v5/live/HD/10-local-stranger/seed-18102029/source.mp4) |

FFprobe  65/65 video (54 models and 11 teachers). Summary and all 54 video models: `/mnt/shared/gothic-ai/nav-pace-v5/live/`. Outcome — `live-summary.json`; requested  applied pace is the same in all 54 summary.

## Time and checks

Assessment after first HD applications and first era: 11.396 h; after 20 eras: 10.241 h; after complete v5/run: 9.999 h; after HD/walk: 9.610 h. The live part was assessed with 65 fresh records. Waiting for a queue in the calculation budget is not included.

First live launch of `8a9c22743c21`: 67.816 s, exit 1, 0/54 model records. When processing the first teacher's recording, an isolated Python (`-I`) did not find a nearby one `nav_live_render`; flag removed from the launch line. The replay continued the teacher's fresh recording and recorded the entire set.

| Stage | gq | Busy, with | Exit |
|---|---|---:|---:|
| train-1 | `b07bdb24844f` | 0.000 | 143 |
| train-1 | `cfc865695467` | 29.794 | 143 |
| train-1 | `0350b95b5ef4` | 2424.147 | 0 |
| compare-hd-run-main | `72cf080c31aa` | 1553.098 | 0 |
| compare-hd-run-detour | `1adcd8cf6317` | 721.060 | 0 |
| compare-hd-run-follow | `73fb4341c622` | 2133.946 | 0 |
| train-5 | `7d4a799c7189` | 1339.507 | 0 |
| train-10 | `9b9706e918e2` | 1991.634 | 0 |
| train-15 | `212b7437d320` | 1527.666 | 0 |
| train-20 | `f8bff9d8b75b` | 1430.451 | 0 |
| parity | `98c6dda8a917` | 19.315 | 0 |
| compare-v5-run-main | `93ecfd40e928` | 1406.122 | 0 |
| compare-v5-run-detour | `f1d640bfa00b` | 642.294 | 0 |
| compare-v5-run-follow | `cfb70719aa7f` | 2076.726 | 0 |
| compare-hd-walk-main | `cac8bc5ab7f3` | 3795.222 | 0 |
| compare-hd-walk-detour | `be8b2a0604cd` | 1830.246 | 0 |
| compare-v5-walk-main | `9afe48b92829` | 3304.230 | 0 |
| compare-v5-walk-detour | `a8280ad4883a` | 1545.371 | 0 |
| live-v5 | `8a9c22743c21` | 67.816 | 1 |
| live-v5 | `8bffa13ed9a7` | 4404.382 | 0 |

Total employment Ryzen: **32243.026 s (8.956396 h) from 43200 s (12 h)**, including cancelled 29.794 training; another application is cancelled before admission, 0 s All completed applications are `scripts/nav_job.py`, each gq ≤2 h.

Four target binarys are assembled; `gothic-navpolicy-contract --live-format`: records=2, ray_bytes=55, record_bytes=125874. `python3 scripts/check.py run --base 23adda065`: 31 passed  10.75 s Bash-syntax, Python syntax of embedded blocks and `git diff --check` passed.

 `/home/kaifaty/gothic-ai/nav-pace-v5/` folder removed by `bash scripts/nav-pace-remote.sh clean-v5` team, along with assemblies, venv and cache. Checked for missing folder; after deleting free 124243562496 bytes (115.711 GiB). Final weights, history and records are saved on NAS.
