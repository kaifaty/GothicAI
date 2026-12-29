# Native headless runner, stage 2

Status: ** 2 stage is ready**, 13 October 2026. The `stage2-v3` server series has been completed; [report with criteria, resources and provenance](../reports/npc-body/2026-10-13-headless/headless-report.md), [compact JSON](../reports/npc-body/2026-10-13-headless/headless-report.json). This document describes runtime and the protocol. Context: [plan](npc-body-control-plan.md), [battle-contract](npc-body-combat-contract.md) and [stored- reference phase 1](../reports/npc-body/2026-10-13-melee-reference/run-notes.md).

## How it works now

Origin of samples and body estimates (`body_headless_suite`, `body_observe_suite` and their) receivers SHA-256 all `.a` from the assembly tree  `libJivat.a` and `libengine-platform.a` are mandatory, and the bridge, shader, VM and other archives are also taken into account runtime. Third-party `lib/`, `_deps/` and `libminiz.a` excluded. `--engine-library` catalogue; `engine_libraries` the hashes are stored by name, and the previous `engine_library_sha256` — SHA-256 of the canonical JSON of this (card names sorted, without spaces). `--expected-library-sha256` summarize; the old hash of one archive is not suitable, the lack of a mandatory archive makes an error with its name. Launcher’you keep the whole set in line `reference/engine-libraries/`; repeated BC phases use the first image. Checking – `scripts/tests/test_body_headless_suite.py`, without starting the engine.

## Performance of this engine

Linux target `gothic-body-runner` launches `Gothic`, `GameSession`, Daedalus VM, the real world and the real world native NPC AI. Entry point — [bodyrunner.cpp](../Jivat/game/bodyrunner.cpp). He's loading up the test save via `Serialize` synchronously `GameSession`. Physics waypoint graphqueues AI, perceptions, damage CPU pose and animation tags remain in the engine.

Headless entry point creates `Resources` without a device. It doesn't make `Tempest::Device`, `MainWindow`, `Window`, `Application`, swapchain, renderer, or `SoundDevice`. Random access to `Resources::device()` without a device throws out an error; such error is considered an implementation failure, not an authorization to include renderer.

CPU adapters they keep skeletons, sequences of animations pose, root motion, mesh geometry for collision/hit zones and weapon attachments. Textures, GPU buffers and presentation excluded. `World` maker collision world/BSP/WayMatrix without `WorldView`; CPU mesh handles keep geometry and transforms free GPU allocation.

No sound device, but the game paths of sound are not broken: the range is preserved listenerchoice native the sound version, duration and lifecycle silent effectand script sound perceptions. The choice of option uses the same `SoundFx::selectSample()` and native RNG as a regular game. Headless  rendered benchmark duration/lifecycle is playing time; rendered the game retains real playback, the normal game outside benchmark retains the previous game OpenAL lifecycle; matching combat mechanics is checked by trace, not by the presence of sound.

`GameScript::setSeed()` target script/fight RNG.  native also uses C `rand()` for some audio and protection animations. Reset recreates `PlayerControl` and cleanses it input/focus; the axes of motion have zero initialization. Physically handle NPC frees his possessions body/capsule after unregisterSo the reboot does not save these allocations. Reset restores C RNG to its starting state `srand(1)`; scenario separately, each person's seed  `bodyduel`. Historical reference cannot be declared to be matched only on seed or the same outcome.

## Reproducibility of animation options

 `std::rand` common to sounds and block variants. Completing OpenAL over wall clock shifts RNG flow relative to accelerated simulation. A2/A3 they have the same battle windows, but different root motion; therefore seed `GameScript` it does not, by itself, record the trajectory and hits.

The verification clearly separates two modes, which are included only in the environment variable benchmark:

- `JIVAT_BODY_ANIMATION_RNG=isolated`: two independent xorshift32 threads defined by seed/Duell. Full rendered/headless comparison uses the same streams. Native solve it still uses a full-time `std::rand` once; only the choice of 1H/2H block is changed.
- `JIVAT_BODY_ANIMATION_RNG=replay`  `JIVAT_BODY_ANIMATION_FIXTURE`: real block variants are selected from the stored trace using exact seed/role/play time. Fixture it contains only the name clip and the variant; it does not specify AI intent, queue, position, HP, damage, or outcome. Each record must be used exactly once after the actual accepted/pose_changed block; errors and residues reject the run.

In the absence of variables, the previous choice is retained `std::rand`. Historical comparison of a normal /isolated launch maintains diagnostic discrepancy. A separate strict branch replay checks the mechanics of recorded random branches, and a full same-source comparison checks the removal of renderer on new reproducible branches. No mode extends numerical tolerances or replaces native with a combat performer.

## Procedure CPU substep

[SimulationStep](../Jivat/common/game/simulationstep.h) it is also used in conventional `MainWindow`, and runner. Preserves the previous phase order:

 `dialogs.tick()` and `inventory.tick()` are still in front of the common world/player step;  UI callbacks runner does not create any.

1. `Gothic::tick(dt)` causes external `onTick`, then `GameSession::tick(dt)`: time, VM, `World::tick`, NPC/physics/perceptions.
2. Inside `Npc::tick` telemetry snapshot is filmed **beforehand** `tickAnimationTags()`. Tags they are processing the current animation and can cause `commitDamage`; then go native AI and move/root motion. This is before the current pose update substep.
3. `PlayerControl::tickFocus()`; they're staying here document/mouse callbacks; later `PlayerControl::tickMove(dt)`.
4. `Gothic::updateAnimation(dt)` updates to CPU poses, attachments and required animation passes.
5. Camera: UI callback of a regular game or `SimulationStep::observerCamera(dt)` in a regular game runner.
6. `TestBench::tick(dt, player)` performs script commands and checks terminal. In the normal game, they go after capture/render;  runner 's not there.
7. Like a window after a frame, runner calls `World::updateLandscape(camera)`: the residence of the pieces follows the hero and the camera (NPC levels in `auto`), there are no species without `WorldView`. With `--game-parity`, it then gives the world the position of the camera for the radius of effects.

One `GameSession::tick()` call does not replace this cycle: without animation update, subsequent tags and combat windows no longer match the native game. Bench-the teams are executed after the step, so the fighters they created start the usual tick on the next step substep.

The first `finishStep(0, player)` after download repeats rendered load-finalize phase and initializes bench without advancing game time. After the start of bench `TestBench::frameDt()` gives a fixed 30 Hz substeps, alternating 33/34 ms. `timeMul` fixed 1;  lockstep acceleration is achieved by lack of expectation wall clock.

## Benchi without window: `--world` and `--game-parity`

`--world <ZEN>`  `--save` starts a new game in this world, like `-w` in the game; when runner is downloaded, as `Gothic::finishLoading`, it calls `Gothic::onWorldLoaded`. `--game-parity` he thinks the world is like a window: creates `AiBridge`, like `game/main.cpp` (without a server, the bridge still considers important conversations around the hero in `-nointro` spoken, intercepts the perception of animals and runs dialogues as graph programs; `GOTHIC_AI=0` switch off); after each step, it gives the camera position to `World::setHeadlessViewer`, and `World::isInPfxRange` gives the same 40 m what is the render (events of animations with effects and foot IK – only next to the camera, and not all NPC world);  `JIVAT_BODY_TRACE=0` is given if the caller has not set his own. With it, an hour of `npc-day-parity` without a window is by by byte equal to a window run of the same assembly and environment and goes 66 instead of a window run 98 ([measurement](../reports/compute/2026-11-02-headless-bench/README.md)). Without the flag, runner behaves as before: body data collection and navigation do not change.

On Linux with glibc, `--game-parity` also aligns post-load `malloc_trim(0)` memory reclamation with the Linux game through the shared `LoadProbe::reclaimPostLoadMemory` policy after successful world loads (`Runner::loadWorld` and `Runner::finishWorldChange`), logging `peak_rss_mb`, `pre_rss_mb`, `post_rss_mb`, `uordblks_bytes`, `hblkhd_bytes`, and trim duration (`ms`). Non-parity training workflows (`--fork-reset` without `--game-parity`, `--society-export`, and RL/arena resets), saves, failed loads, and non-glibc platforms do not call `malloc_trim(0)`. Setting `JIVAT_MALLOC_TRIM=0` or `OPENGOTHIC_MALLOC_TRIM=0` (`JIVAT_MALLOC_TRIM` takes precedence when non-empty) disables post-load trimming.

```sh
gothic-body-runner -g "$GOTHIC_DIR" -devmode -nointro --world NEWWORLD.ZEN --game-parity \
  --scenario scripts/bench/npc-day-parity.bench --output /absolute/out --mode lockstep
```

## Unloading the world: `--society-export`

`--world <ZEN> --society-export <путь>` downloads a new game in this world and immediately after the start scripts (0, 08:00) writes the world test bench society. Steps of world, script and `AiBridge` with it's not. Then the runner comes out. The format, launch and contract are described in [`society-sim.md`](society-sim.md#format-v2).

## Observer player and AI LOD

The same save and [melee-scripture](../scripts/bench/body-melee.bench) are used in the reference. It places the immortal observer player approximately 12 m from two mortal native participants. The observer doesn't attack; fighter setup, weapons, armor, stats, guilds and `ZS_ATTACK` are defined by existing weapons `bodyduel`.

The player's presence is saved by native AI LOD: `WorldObjects::tick` calculates the distance from player position and assigns `AiNormal` within a radius of 30 m `AiFar` to 60 m, further `AiFar2`. Headless non-constraint AI everywhere NPC and non-removal perceptions. CPU observer camera saves player-follow, camera bone, mode and listener for a quiet arena without UI. Normal UI/dialog/cutscene camera paths not emulated.

## Local JSONL env API

`--stdio` includes a linear protocol through stdin/stdout. Each team is JSON object with `cmd`; optional `id` returns without change. The answers are `schema_version: 1`, `ok` and status fields. Engine/library logs they are sent to stderr to keep stdout  JSONL.

CLI requires `--save` and `--scenario`; `--output` default `.body-runner`, `--mode` by default `lockstep`. `-g <assets>` selects game data Gothic II NotR. Without `--stdio` runner itself downloads save, executes script to completion, records summary and outputs.

| Team team | Semantics |
| --- | --- |
| `reset` | Destroys old `PlayerControl` and session, resets scenario-owned state, downloads the selected save at the start, creates a new `PlayerControl` and `generation`. It can be used for `scenario`, `output_dir`, `mode` and `seed`. |
| `advance` | Requires `substeps`, whole from 1 to 100000. Stops at the limit, script completion or new native choice if `until_decision: true`. |
| `status` | Returns counters/state without modification lockstep simulated time. |
| `close` | Save summary, remove session, and complete the process. |

`seed`  `reset` — uint32 override for `bodyduel` strings of the selected scenario. In the absence of the script, the script retains its own seeds; in melee-v1 it 17, 29 and 43. Save the one that is mentioned in the CLI; reset he does not take the path of another save. For each independent launch, a new output: trace files opens to record.

Example of successive requests; each JSON is on a separate line:

```json
{"id":1,"cmd":"reset","mode":"lockstep","seed":17,"output_dir":"/home/user/gothic-ai/body-headless/runs/example/episode-001"}
{"id":2,"cmd":"advance","substeps":60}
{"id":3,"cmd":"status"}
{"id":4,"cmd":"advance","substeps":120,"until_decision":true}
{"id":5,"cmd":"close"}
```

 `advance` response also includes `steps_advanced` and `stopped_on`: `budget`, `native_decision`, or `completed`. `until_decision` monitors the change of the **native** `native_choice` counter and returns control after the end of the CPU substep. This is not observation/action boundary of the future body API: GRU, action masks, learner control and `step(actions, substeps)` are not yet connected.

Status contains `generation`, `loaded`, `done`, `game_ms`, `sim_step`, `simulated_ms`, `native_choices`, `mode`, `output_dir`, wall/reset/lag counters and `graphics_device_created`, `window_created`, `audio_device_created`. `game_ms` time-include save; `simulated_ms` current reset. `done` this means the completion of bench, not necessarily the death of the participant: the outcome of each `bodyduel` is recorded separately in trace.

The command error returns as `ok: false` with `error` and the original `id`, for example:

```json
{"schema_version":1,"ok":false,"id":7,"error":"substeps must be an integer in [1,100000]"}
```

Factual error response it also contains available status fields. Fatal startup/load error completes the process with exit code 2.  stdin closes off runner with save summary; it does not replace the missing episode terminal.  completeness check rejects unfinished trace.

### Lockstep and realtime

 `lockstep` is waiting for the team, the world is standing. `advance` executing to a given budget without wall-clock sleeps; customer delay between requests does not consume combat windows. Simulated delay, if necessary, it should be set separately substeps.

 `realtime` after reset, the world moves on wall clock without waiting `advance`. `advance` specifies the condition for the future answer and does not suspend the simulation;  advance is allowed during the waiting period and `status` is allowed `close`. Second advance/reset before reply rejected. If CPU lags behind runner record `max_realtime_lag_ms` and continues to be fixed substepswithout increasing `dt` or `timeMul`.

Wall watchdog external suite/systemd job. It's going off infrastructure failure.  timeout of the individual `bodyduel` remains truncation episode; these reasons don't mix.

IPC reads stdin without locking and processes newline ending strings from its own buffer. An incomplete line doesn't stop realtime; multiple teams in a single package receive separate responses. Maximum team size — 1 MiB. EOF back-to-back infrastructure error. A separate [IPC probe](../scripts/body_headless_ipc_probe.py) checks fragmented/pipelined input, freeze, until_decision, generation and clean close.

## Launch only on dev-ubuntu

From the root of the Mac repository, it is only run orchestration:

```sh
scripts/body-headless-remote.sh preflight
scripts/body-headless-remote.sh sync
scripts/body-headless-remote.sh build
scripts/body-headless-remote.sh run stage2-melee-001
scripts/body-headless-remote.sh collect stage2-melee-001
```

The `all <fresh-run-name>` team combines these activities. `GOTHIC_BODY_SSH` may override SSH alias; default `dev-ubuntu`. Code launcher — [body-headless-remote.sh](../scripts/body-headless-remote.sh), suite — [body_headless_suite.py](../scripts/body_headless_suite.py).

Working catalogue — `~/gothic-ai/body-headless/`: `source/`, `build/`, `provenance/`, `runs/<name>/`. Use stored assets in `~/gothic-ai/body-baseline/assets/`, private save and immutable binary reference `melee-reference-stage1-v4`. Assets it is not copied to Git and is not modified. Stage 1 user-local toolchain reused;  `gothic-body-runner` and conventional `Gothic2Notr` build comes with `--parallel 2` and `nice 10`.

When `gq` launcher uses a queue: assemblies - `quick`,  suite and replay — `quiet` because they measure speed and include realtime checks. Applications are maintained by `CPUQuota=200%` and `MemoryMax=12G`; full suite reserves a window for rendered verification in Xvfb, headless runner and replay windows do not require. API, observation and arena suites also used `quiet` because realtime- checks and speed measurements, collection trajectories — `batch`. No `gq` remain in place transient user units, checks on strangers game/runner processes `body-simulation.lock`. System packages, Docker, custom grocery containers and ASR/TTS units are not changed.

 runner is defined as empty `DISPLAY`/`WAYLAND_DISPLAY` and knowingly non-existent `VK_DRIVER_FILES`/`VK_ICD_FILENAMES`. It should work without graphics backend. Suite check-in status attestation and `/proc/<pid>/fd`:absence `/dev/nvidia*`, `/dev/dri/*`, `/dev/snd/*`, X11/Wayland sockets. These inspections complement the architectural lack of device/window/audio constructors.

Rendered verification executed by **separately** only through CPU lavapipe and Xvfb  dev-ubuntu. It is the same source code control and trace; Xvfb it is not a way of launching headless runner. Rendered  headless processes do not work simultaneously. Pytest simulation runs are also performed sequentially.

##  parity evidence and resources

[headless-parity-v1.json](../evals/npc-body/headless-parity-v1.json) specifies the tolerances to the estimate: the event time to 34 gaming MS position up to 2 cm yaw up to 0,5°, scalar animation metadata up to 10⁻⁶. Setup/roles,  native choices//consume/gates, names/flags animations guards, hit/defence/damage/HP and outcome are compared accurately. Similar aggregates or the same victory are not substitutes ordered trace.

There are two profiles [parser parity](../scripts/body_headless_parity.py):

- `archived_reference` compares observed events and resulting movement with stage recording 1. She's not per-tick root/collision internals; this comparison alone is not enough to complete the gate stage 2.
- `full` compares rendered/headless trace from one source to `physics_step`: CPU root displacement, actual motion and native collision flags.

`physics_step`  phase `npc_post_movement` is present and covers every object observed NPC tick. The real challenge of `MoveAlgo::tick` is noted `movealgo_tick:true`; native branch without it - `movealgo_tick:false`, `skip_reason:npc_tick_without_movealgo`, `collision_scope:none` and zero applied root/requested motion. This measurement does not cause physics to be added. The actual difference between position and yaw is recorded in both cases. `root_dx/dy/dz` — read-only CPU pose displacement  world coordinates before moving; `requested_dx/dy/dz` — first displacement through `MoveAlgo::tryMove`; `moved_dx/dy/dz` — final position. `grounded` signifier native `movement_state == Run`. Collision counts/flags refer only `MoveAlgo::tryMove`; straight-line ground corrections/mobsi calls not declared additional probes. `Npc::tryMove` it hides the internal MoveCode behind bool, so telemetry doesn't invent this one enum.

Suite retains manifests/hashes, stdout IPC, stderrEvents runner summary and `/proc` resource samples. The checks include lockstep with an additional wall delay realtime, repeat reset, ASR/TTS units state, and shared GPU usage.  substeps/s and native decisions/s metrics are runtime, not the learner transitions or latency model service speed.

100 short-series reset- The run is checking a new run generation, same initial **exposed** actor/animation state stability warmed RSS, descriptors/threads. This is not proof of the equality of all memory, future memory leases, policy hidden state or reward buffers. Missing evidence the first ordered mismatch is a mistake gate; admissions after a failed run are not extended.

`collect` carries evidence to ignored `data/npc-body/headless/<name>/`, excluding runtime save, binaries and source archive. Compact final report published in `reports/npc-body/` separately after verification.

 `stage2-v3` Final Series: All three full rendered/headless comparisons and both timetable independence checks match.  branch replay was the same as the original baseline, using 17/17 recorded variants exactly once. 100 resets passed with p95 910,14 ms and warmed RSS +0,43 MiB; FD/thread span 0. Sensory  IPC probes passed. Lockstep showed 64,61 substeps/s, sim/wall 2,14 and peak RSS 562,60 MiB with CPUQuota 200%; realtime — sim/wall 1,00 and maximum backlog of 46 ms. These numbers refer to one runner and trace-enabled native melee, not model learning.

The report is played from collected evidence without simulation:

```sh
python3 scripts/body_headless_report.py data/npc-body/headless/stage2-v3 \
  --output-dir reports/npc-body/2026-10-13-headless
```

## Current boundaries

 3 adds passive `body_watch` and `body_observations`: [numerical scheme, epochs, queue and check](npc-body-observations.md). They run in the same CPU simulation and do not provide external combat control. This series is used for [separate launcher](../scripts/body-observe-remote.sh).

The 6 step adds `body_trajectory_watch` (boolean `enabled` limited to `queue_capacity`) and `body_trajectory_events` (`max` 1–256). These commands include and read a separate passive queue of observations, native decisions, and execution. Recording is activated before `arena_start`; shutdown allows you to pick up the final events. Status contain `body_trajectory` counters. [Recorder, dataset scheme and split](npc-body-trajectories.md) described separately.

Basic parity gate pertaining native human melee-v1. CPU morph rendering, all types of PFX/spell interactions, full dialogue UI, other camera paths, archery and navigation tasks are not confirmed by this set. Some of them adapters maintain the necessary CPU callbacks/geometrybut it's not equivalent parity game-system.

ASR/TTS latency  latency `body-service` is not measured by this suite. The presence of previous services is checked and shared host resource evidence; causal effects on latency require separate measurement.  4 stage implemented [ API, ownership and combat masks](npc-body-api.md), stage 5 — [headless arena and runner episodes](npc-body-arena.md).  parity contract of 2 phase is maintained; GRU, inference,  trajectories, BC/PPO and parallel arena pool training are the next stages of the plan.

## Plan and log

2026-11-15: the origin of samples and estimates takes into account the entire set of our static libraries, including the dedicated platform (#1331). The queue photos keep all the archives; old single hash reconciliation is rejected.
