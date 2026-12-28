# Stage 6: recorder and Battle Dataset

**Ready, 14 October 2026 of the year.**  `dev-ubuntu` has completed the full `stage6-v1` series: recording, validating causal relationships, group splits, train normalization and sequence loading.  reporter has `status=complete`, no errors. **Coverage for first diagnostic BC is not enough**: `diagnostic_bc_coverage_ready=false`.

Code continues current worktree `codex/npc-body-api`. Server assembly, simulations and raw data are in `~/gothic-ai/body/`;  Mac only returns manifests and reports. Configuration and UTC start date: 13 October, date of this Europe/Moscow — 14 October.

## Implemented features

[Native recorder](../../../Jivat/common/game/bodytrajectory.h) queues on simulation thread without file I/O. [Python recorder](../../../scripts/body_trajectory_recorder.py) subtract it and save JSONL through a limited queue writer. [Collector](../../../scripts/body_trajectory_suite.py) launches; [validator and loader](../../../scripts/body_trajectory_dataset.py) dateset; [free-standing reporter](../../../scripts/body_trajectory_report.py) checks the background evidence. [Launcher](../../../scripts/body-trajectories-remote.sh) collects in a separate user unit with a common simulation lock.

Periodic observations complete with accurate numerical images in phase `pre_native_primitive`. One `choice_id` native AI it can contain several primitives: everyone gets their own decision ID and execution ID. Original Intent, Normalized Primitive, shared mask, Acceptance, Present Beginning and End/Cancel. Retry the animation does not create repeat animations labels. All events have in common `record_seq`; join checks actor, epoch, generation, simulation step and game time.

`accepted` separate `started`. Transition stores the following observation and outcome of the episode before reset. Uncompleted performances have a clear mark; the end of the recording is not a physical cancellation. Scripted micro-episodes test API and have their own non-expert provenance.

## The real body

The series contains 18 native duels 9 seeds × 2 physically mirrored sides at a distance of 400 cm; 3 successful scripted micro-episode distance, attack and block; 2 pre-determined OOD duels at distances 800 and 1000 cm.  20 native duels reached terminal outcome. Warm-up, OFF comparator and three historic baseline duels excluded from the dateset.

| Records | Number of |
|---|---:|
| Episodes of the dataset | 23 |
| Observations | 16 421 |
| Decisions/transitions | 1 236 / 1 236 |
| Implementation events | 4 897 |
| Adopted/launched | 1 236 / 1 225 |
| Completed/cancelled/uncompleted | 1 027 / 205 / 4 |
| These permissible native expert labels | 733 |
| Fitting completed BC labels | 681 |

 205 cancellations of 200 physical, 5 is the explicit termination of native operation without physical start. Four uncompleted performances saved separately.  52 expert labels is not included in the BC loss. Native decision snapshots — 1 229;  7 solutions are related to scripted checks. Missing, observer/control/trajectory queue overflows, capture/writer errors and era mixing missing; queues are fully subtracted, writer is closed.

An independent audit re-checked 236 SHA raw evidence 207 bindings episode source files, 3 115 files engine source archive and all 9 physical mirror pairs.  observation → decision → execution → next observation, finite masks, accepted/start/lifecycle and timestamps. The raw magazines remained in `~/gothic-ai/body/data/stage6-v1/`.

## Train / eval / test / OOD

| Split | Seed groups | Episodes | Observations | BC labels |
|---|---|---:|---:|---:|
| Train | 17, 61, 73, 89, 101, 127 | 15 | 10 985 | 455 |
| Eval | 29, 113 | 4 | 2 171 | 96 |
| Test | 43 | 2 | 1 500 | 58 |
| OOD | 151, 163 | 2 | 1 765 | 72 |

Split group-appointed `(setup_family, seed)`: both parties, parties providers and associated repetitions do not cross borders.  70/15/15 proportions are rounded in nine ID groups; OOD separately. [Dataset index](dataset-index.json) maintains the paths and SHA of each episode.

[Normalizer](normalization.json)  class weights is only calculated by train. Whitelist contains 184 numerical features; teacher queue, /IDs selection and future outcomes excluded. Owner-dependent `can_decide`  `action_mask_valid` is used for verification; signs include physical `native_decision_eligible`. For 82 constant train features scale is equal to 1. The presence of additional decision snapshots is accounted for by `sequence_dt_game_ms`; the original snapshot remains unchanged.

Ordered loader checked splits: 359 train, 72 eval, 49 test and 57 OOD chunks. Size - 32 observation, prefix/burn-in — 8. Memory is dropped at the chunk border and warmed up prefix; prefix  locked ticks is not included in the loss.  455 train labels is available at once. `end_of_stream`,  timeout and infrastructure status have different fields.

## Coverage and readiness limits

[Coverage report](coverage.md) it uses the real completed expert decisions. Threshold: minimum 20 train labels of each class included.

| Inadequate class | Current | Need more |
|---|---:|---:|
| `turn_to_target` | 14 | 6 |
| `jump_back` | 0 | 20 |
| `wait_300` | 0 | 20 |

The remaining classes pass this diagnostic threshold. Train contain 740 observations of loss of visibility and 4 520 ragtag; wall-stop. The random hit of the beam is not counted as confirmed wall scenario. The outcome of a duel is also not given as the success of each individual action.

Before the first BC checkpoint, you need to finish the specified classes and wall scenario with a real expert source. Scripted demonstrations require a separate teacher check and maintenance provenance. OOD testing new distances in the same arena with the same opponent; new geometry and enemies are not covered yet.  sampling BC and runtime remain a milestone 7. GRU, MLP, optimizer  GPU training was not started at this stage.

## Baseline record-making

Strict couple recorder OFF/ON coincided **3 049 ordered events and 1 478 physics steps**including standby RNG field and finite native queue/RNG/pose/waits. Only normalization is allowed runtime IDs. Choice, timing, damage, animation, collisions and positions coincided.

First cold reset differs in ten `fallback_variant` fields presentation RNG. A separate [four-episode probe](rng-probe-result.json) showed that the first ON, the heated OFF and the heated ON match completely; the cold OFF is different from the three equally. Therefore, the configuration contains one stored OFF duel of warming up before the measured pair. RNG fields were not excluded from comparator, RNG was not transferred and the engine was not corrected for the result.

Historical native-off baseline seeds 17/29/43 it's also a coincidence **1 077 ordered mechanics and 3 198 physics steps**zero differences, position/angular drift – zero. Guard `def_par_window` in these three reference episodes, he was not involved; this restriction continues.

## Resources and verification

The full collector with the daughter runner took **315,71 s wall**, **578,38 s CPU**, 183% CPU at quota 200%; `/usr/bin/time` exit 0, swaps 0. Maximum RSS — **740,81 MiB**; maximum current RSS in 56 samples — **637,27 MiB**. Runner PID 3342156, 17 threads, 8–10 FD. Own GPU/audio/display descriptors no. U transient unit were MemoryMax 12G, TasksMax 128 and timeout 2400 s These numbers are collected without any further reporter;  model inference and optimizer speeds not measured.

Gone **90 targeted Python cases**: recorder 18, dataset 42, reporter 30; native resolver server-side — **2 419 assertions**. Negative checks detect missing/duplicate/out-of-order events, a mismatch between masks and labels,  timestamps, source tampering, leakage between splits,  normalizer errors and unfinished lifecycle. Full pytest/GUI regression was not started: PR was not created in this step.

##  baseline Service and Reassessment

 `gothic-voxtral` was active/running at the time of collection PID 3366349; `gothic-voxcpm`  inactive/dead was already PID 0 before launch and remained so after launch. Conditions and PID have not changed.  TTS availability is not confirmed by this run. In later years read-only preflight he was already active/running with PID 3359086; our launcher services have not been launched or restarted. Docker  production containers has not changed.

The original frozen reporter inherited the requirement of "all active services" and refused only on this point. Fixed stage-6 comparator checks for the immutability of actual baseline, including pre-inactive service. Missing/incorrect fields, active with PID 0 and any change in /PID state are still deflected.

 read-only re-evaluates the same unmodified files outside the directory run.  report and source archive are saved; the cause and both reporter SHA are explicitly recorded in [final JSON](body-trajectories.json) and [compact](validation-summary.json). Neither the Mechanics/Dataset criteria nor raw data were changed. Original reporter SHA `45bb794958027efe2562730cee38f5543e1e1017a02cfae3487b89eea6fe7158`; final `dcde0f738f1ba89b8571824f92ec923b335514aee56d5cf0311f33d943d64bc8`.

To play back the verification on the server, the final reporter and its dependencies are stored in the server `~/gothic-ai/body/reports/stage6-v1-final/code/`. `--output-dir` it should be a new catalogue outside of the immutable run:

```sh
python3 ~/gothic-ai/body/reports/stage6-v1-final/code/scripts/body_trajectory_report.py \
  ~/gothic-ai/body/data/stage6-v1 \
  --config ~/gothic-ai/body/reports/stage6-v1-final/code/evals/npc-body/body-trajectories-v1.json \
  --native-reference ~/gothic-ai/body-headless/runs/stage3-v1/native-off \
  --allow-reporter-regrade \
  --output-dir ~/gothic-ai/body/reports/stage6-v1-recheck
```

Complete hashes build/source/config/recorder/validator/normalizer are [manifest](manifest.json), [final report](body-trajectories.json) and [validation summary](validation-summary.json). The contract and the normal launch of new series are described in [documentation recorder](../../../docs/npc-body-trajectories.md).
