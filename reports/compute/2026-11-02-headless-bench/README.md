# Benchi without a picture: a day NPC without a window, in the lockstep

Date: 2 November 2026. Sources `main` `d1973ecb4` + assembly editing #772 + runner of this branch (`9a3944c88`). Ryzen 3950X, Ubuntu, GCC 15.2, RelWithDebInfo flag-shaped `scripts/ryzen-build.sh`.  `0c959283…` (`~/gothic-ai/game-base.json`) database, without `convex-parts` caches and `fracture`.

## Rationale

`npc-day-parity` — all 1053 NPC games are played on a fresh day `NEWWORLD` ([day-test bench](../../../docs/world-streaming.md#step-1paragraph-6a---simulation-levels-npc-day-test-bench)). He doesn’t need a picture; he only writes a magazine NPC. However, he walked 28–64 minutes in the `quiet` class with an exclusive Ryzen window and occupied the machine for hours. The goal is to drive such benches without a window and graphics card, in lockstep, without occupying the window slots in `gq`, and at the same time get the same magazine as in the window.

## Outcome

- **Without a window, the magazine is the same as in the window.** Ranner `gothic-body-runner --world NEWWORLD.ZEN --game-parity` gave a game hour magazine, by bytes equal to a window run of the same build and environment 13 689 strings NPC, 190 events 3317 `rand()` calls on each side. The day is checked `npc_day_parity.py` with the tolerances of the test bench (exact coincidence) with the code 0: 304 028 samples, ZS/TA/HP/ 100%, positions 0 m, 12 493 events are byte. The difference is one – it’s Leicester’s turn, who wants to talk to the hero ([section 2](#2-does-the-magazine-match-the-window)).
- **Without a `--game-parity` flag, the runner considers another world.** The window changes the simulation in three ways that the runner didn't: the AI bridge, the radius of effects around the camera, the body tracks. Details - in [section 1](#1-what-the-runner-can-do-and-what-was-missing).
- **Time.** An hour without a window - 66 s (8,9 ms per tick of the world), in the window - 98 s (13,1 ms). Days through `scripts/bench.sh npc-day-parity` without window – 1553 s (25,9 min) application `batch`; next to the parallel window run - 29,7 min; in the window - 38–43 min. About 2 cores and 440 MB of memory; video card, window and sound are not created.
- **dev-ubuntu.** Screenless benches by default go there via `gq` with a `dev-ubuntu` profile, a backup host — Ryzen. The day there is 18,1 min, the magazine is by byte equal Ryzen ([section 4](#4-dev-ubuntu)).
- **Reference run #758 not in accordance with the current assembly,** neither in the window nor without it. It has a different base (`288c025e…`) and cache of furniture and destruction. You can compare only runs of one assembly and one environment.

## 1. What the runner can do and what was missing

`gothic-body-runner` ([`game/bodyrunner.cpp`](../../../Jivat/game/bodyrunner.cpp),  [`CMakeLists.txt`](../../../Jivat/CMakeLists.txt)) target – common engine without window, video card or sound: `Resources::isHeadless()` is true because `Device` is not created. Without `--stdio`, it loads the world, tweaks `TestBench` to the script, and steps `SimulationStep::worldPlayerStep` + `finishStep` in `TestBench::frameDt(33)` pitch until the bench is over. This is the same fixed 30 frame/s pitch as the window bench (`MainWindow::tick`). Bench teams work without a window `cheat god` in the unseen mode, the flag is placed by itself (`testbench.cpp`), `goto` passing Marvin, `npcday` magazine-writer `--output`.

| What do you need to reconcile | Do | Now |
|---|---|---|
| Fresh `NEWWORLD.ZEN`, day 0, 08:00 | only `--save` | `--world <ZEN>` — new game like `-w` in the game (`GameSession(std::string)`) |
| Streaming the world | `ChunkResidency` the window calls `World::updateLandscape(camera)` after each frame, the runner does not | after each step, like a window. There's nothing to post without a look. Logic and physics are loaded in their entirety, so the journal is affected only through the NPC levels in the study `auto` |
| Journal `JIVAT_BENCH_OUT` | `npcday` and events are written in `--output` | same; the pulse of `heartbeat.json` is written if given `JIVAT_BENCH_OUT` |
| The world load signal | ranner didn't call `Gothic::onWorldLoaded` | calls after downloading, like `Gothic::finishLoading` |

The differences that change the simulation. Found by comparing an hour without a window to a window, in steps below:

1. **The AI Bridge.** The window creates `AiBridge` in `game/main.cpp`; runner didn't create it. Even without a server, the bridge changes the world.  `-nointro` considers important conversations around the hero already said (`AiBridge::Impl::skipIntro`: `[ai] no intro: the important dialogs of 1 npc's around the hero count as told`). He also intercepts the perception of animals and launches dialogues like count programs (`[story] dialogs run as their programs`). Without a bridge, Xardas in the first tick starts with a lying hero `ZS_TALK`, both in the `StandUpQuick` queue, and the hero is not audible when falling after the fall `goto`.
2. **Radio of effects.** `World::isInPfxRange` without a window always returned `true`, and in the window it is 40 m (`PfxObjects::viewRage`) from the position of the camera, which the render gave after the last frame. This predicate determines the events of animations with effects (`MdlVisual::updateAnimation` → `Pose::processPfx`) and foot IK, including the pressing of four-leggeds to the ground (`footik.cpp`). Without a window, they worked for everyone NPC world. The first animals to disperse in 30–60 m from the hero, to the 5 minute. The price is also noticeable: 11,2 ms per tick against 8,9.
3. **Tracks of bodies.** Without a window, `TestBench` defaults to `bodyTrace` (`JIVAT_BODY_TRACE`), and the track clings to combat NPC (`npc.cpp`). The window doesn't write it.

`--game-parity` closes all three: creates `AiBridge` (`GOTHIC_AI=0` still turns off), after each step gives the world the position of the camera as a spectator of effects (`World::setHeadlessViewer`), and puts `JIVAT_BODY_TRACE=0` if the caller did not specify its own. Without a flag, the runner behaves as before, so body data collection and navigation do not change.

Not affected (verified):
-  Jolt streams: runner puts 0, game - by number of cores minus two;  1 and 30 runs are equal in number;
-  C `rand()` generator: In `--game-parity`, the window and runner call it the same number of times (3317 per hour, [interceptor](randshim.c));
- camera: `SimulationStep::observerCamera` repeats `MainWindow::tickCamera` for the hero without input, the listener of the sound is there.

## 2. Does the magazine match the window

Comparison of the first hour of play ([`prefix_diff.py`](prefix_diff.py): line by line, all columns `npc-day.csv` and `npc-day-events.csv` to 60 minute). Screenplay - [`npc-day-smoke.bench`](npc-day-smoke.bench): `npc-day-parity` with `npcday 60 5`. Level NPC `full`, `seed 73106`.

| Pair |  NPC lines with differences from 13 689 | First difference |
|---|---:|---|
| window #758 (pillar) vs runner without bridge and radius | 364 | 0-I'm min: Xardas' turn (`ZS_TALK`) |
| same, runner with a bridge | 230 | 0-I'm a min: three dead stone guards; animals with 5 |
| same, runner with a bridge and radius 40 m | 96 | 0-I'm a min: dead guards; animals with 25 |
| **window of this build vs runner `--game-parity`** | **0** | — (events and `rand()` are equal) |
| window #758 vs window | 96 |  96 lines: difference in environment, not window |
| runner vs his replay | 0 | journals are by-bye |
| runner: Jolt 1 stream vs 30 streams | 0 | — |

Window #758 it diverges from the window of this assembly due to the surroundings. The reference run was based on `288c025e…` (now on Ryzen `0c959283…`), with `convex-parts` and `fracture` caches that these runs do not have (`furniture parts: using one hull …`). Other forms of furniture and carcasses - other positions. Therefore, the daily reconciliation below is a window and runner of one assembly and one environment.

**Days.** The window of this build (total window slot, `quick`) and the `--game-parity` (`batch`, no window) went simultaneously. `scripts/npc_day_parity.py`  [`npc-day-parity.tolerances.json`](../../../scripts/bench/npc-day-parity.tolerances.json) passed with the code 0 ([report](day-parity-report.md)): both runs are completed (`done`, 1440 min, etc. 178 759 tics,) 304 028 common samples and no excess; ZS, the schedule, HP and inventory matched 100%, positions - 0 m  10 712 starts ZS - no shift, 6/6 deaths. `npc-day-events.csv` (12 493 event) byte.

Only 259 lines of `npc-day.csv`, and only the `queue`/`head` columns at Leicester (`PC_PSIONIC`) with 150 minutes. He approaches the hero with an important conversation and puts `AI_ProcessInfo`. In the window it is taken by the dialogue menu (`DialogMenu`), and in the runner there is no menu, and the action remains in the queue (`ProcessInfo PC_HERO`).  ZS, location and everything else were not affected; the queue tolerances do not compare. The scripts where the hero talks to NPC, the runner repeats not completely: this is the boundary `--game-parity`.

## 3. How many days do you have

| Run | Game hour | Days | To the tick of the world | CPU, memory |
|---|---:|---:|---:|---|
| window #758 (`quiet`, exclusive window) | 97 s | 2306 s (38,4 min) | 12,9 ms | + video card and window |
| window of this assembly (common slot, next to the runner) | 98 s | 2589 s (43,1 min) | 14,5 ms | + video card and window |
| runnerless `--game-parity` | 83 c + 8 with boot | — | 11,2 ms | 3,1 core, 470 MB |
| **ranner `--game-parity`** | **66 c + 6 with boot** | **1782 c (29,7 min)** near the window | **8,9 ms** (10,0 near the window) | **2,0–2,2 core, 440 MB** |
| **`scripts/bench.sh npc-day-parity`** (`main` + path), `batch` | — | **1553 s (25,9 min)**, all 1554 application with | **8,6 ms** | `gq`: `4t 6G gpu=0G окно=0` |

Days - 178 759 tics of the world. Of 8,9 ms per `Npc::tick` tick, all NPC takes about 2,2 ms (`npc-day-cost.csv`); the rest is animation, physics and perception. Bench is walking on a fixed game time, so only the duration depends on the loading of the machine, not the magazine. Repeats in `batch` at different times gave byte the same journal.

Bench path acceptance: `BENCH_HOST=ryzen JIVAT_NPC_SIM_TIER=full scripts/bench.sh npc-day-parity <папка>` on `main` from 2 November with this path. Game bid `gq status` — `batch running 4t 6G gpu=0G окно=0`. Code 0, `[bench] done`, `npc-day.json`: `end_reason: done`, 1440 min, 178 759 tics. `report.md`: `Run: headless lockstep`, `Game wall time: 1553 s`. This `main` is a different model of ranged combat, so the events of 12 258, not 12 493: the magazine is comparable only to runs of the same build.

## 4. dev-ubuntu

2026-11-02, by user decision: screenless benches by default go to dev-ubuntu, the backup host — Ryzen. dev-ubuntu — 12 vCPU Zen 5 bottom KVM. It's got user sales, Forgejo CI and our GPU services, so `gq` is there with a profile `dev-ubuntu`:
- up to 6 streams on all orders, each unit `CPUQuota` by its streams;
- window and `quiet` no;
- video memory - on `nvidia-smi` with a reserve of 1 GB.

`ryzen.sh setup` copied the same `032e902a…` database and game settings. Same GCC 15.2 as on the Ryzen.

| Build `main` `d8c59a1c6`, `npc-day-parity`, runner `--game-parity` | Ryzen (`gq batch`, 4 flow) | dev-ubuntu (4 vCPU quota, `Nice=19`) |
|---|---:|---:|
| hour | 73,9 s | 54,4 s |
| day-night | 1516 s (25,3 min) | **1089 s (18,1 min)** |
| journal | — | bitwise Ryzenhour and day `npc-day.csv` all 12 258 events ([reconciliation](host-parity-report.md)) |

Zen 5  KVM is faster than Zen 2 on this test bench at about the 40%. Video memory bench does not take: 15,5 GB is occupied by services, as before the run.

Acceptance of the path: `JIVAT_NPC_SIM_TIER=full scripts/bench.sh npc-day-parity <папка>` with `BENCH_HOST=auto` itself chose dev-ubuntu.
- Preparation – `quick`, 6 threads application: build engine and runner 217 s, without `ccache`.
- Game — `gq status`: `batch running 4t 6G gpu=0G окно=0`.
- Day - 1044 s (17,4 min), code 0. `report.md`: `Host: dev-ubuntu`, `Run: headless lockstep`.
- `npc-day.csv` and `npc-day-events.csv` is equal to the acceptance run of `bench.sh` on Ryzen (`2a43fd7e…`, `2b3ebabb…`).

The manual runs in the table above went without cache furniture and destruction, which `bench.sh` is lucky with the help of the scoring Mac. So their log is different — but the same on both hosts.

## How to do and how to take

- **The Way of Bench.** The `# @headless` `scripts/bench.sh` script runs through `gothic-body-runner --game-parity` with the same environment, `Gothic.ini`, watchman and report as the window. `BENCH_HEADLESS=0` returns the reconciliation window.  Ryzen is a `batch` class without `--display` and `--gpu-mem`. Silence is not needed for reconciliation: the price of the tick measures a separate short run `quiet`.
- **Acceptance:** `npc-day-parity` passes screenlessly on Ryzen as `batch` without window (`gq status`: `окно=0`), code 0, report time of day. The magazine coincides with the window run of the same assembly and environment according to the tolerances of `npc-day-parity.tolerances.json`, that is, byte byte.
- **Level reconciliation NPC** (full vs simplified) it's all over the place. Window run is only needed if the window changes what the window does differently: bridge, render, camera.

## Limitations and what's next

- `--game-parity` repeat the hero window without input. The dialogue and inventory menu (`DialogMenu`, `InventoryMenu`) is only in the window: NPC, who came to the hero with a conversation, leaves `AI_ProcessInfo` in the runner in (the queue Leicester in the day). Scenarios where the hero speaks or trades, check in the window.
- Windows-free effects and foot IK depend on the runner's camera. A script that moves the camera apart from the character (Marvin, free camera) may part with the window.
- A serverless bridge tries to connect to `ws://127.0.0.1:47817`, just like a window bench. If the server is raised on this port, the bench will connect to it; it was before.
- On dev-ubuntu vault `/mnt/shared`: `RYZEN_BENCH_ARCHIVE` it doesn’t work there, the results are back to Macas well as Ryzen.

## Raw data and scripts

Runs: `/mnt/shared/gothic-ai/headless-bench/runs/` (hour: `smoke-*`, `win-rand`; day-night: `day-*`; host: `host-parity/`). Measurement scripts: [`headless-run.sh`](headless-run.sh) is a runner in `gq batch`, [`window-run.sh`](window-run.sh) is a window in the general `gq`, [`randshim.c`](randshim.c) - `rand()` (`LD_PRELOAD`, `RAND_LOG`), [`prefix_diff.py`](prefix_diff.py): Comparison of the first N minutes.
