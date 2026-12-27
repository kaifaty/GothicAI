# Testing on Ryzen

## How it works now

`scripts/ryzen.sh` runs e2e, selected server `pytest` and benches on the shared machine via SSH alias `ryzen` and queue `scripts/gq`. The photo and the results are in `~/gothic-ai/e2e/<имя worktree>/`; other sessions are not deleted. Logs are returned to Mac, and the hard results are stored on the NAS.

- **Launch and base.** `scripts/ryzen.sh setup`, `bench`, `e2e` and `pytest` reuse compatible Mac or host parts. On a miss, the controller sends only VDF archives and loose importer inputs from `_work` to a private run directory on a configured Linux runner. A queued CPU job runs the checkout's `content-convert resolve` before game admission, or `resolve-base` for pytest. Preparation with import defaults to 60 minutes unless `RYZEN_MAX` is set. The run pins the validated result. Setup updates the host default. Other runs preserve a usable default. Explicit base paths and fingerprints bypass automatic import. Without compatible parts or source files, preparation fails. Check with `scripts/tests/test_ryzen.py`. `LLM=auto` uses OFF/GIVEN groups, unannounced `off` calls fail verification. Group composition, torch environment, personal play, `memprobe` and launch variables [run-out](ryzen-runs.md).
- **Line and windows.** Preparation and play - individual applications `gq`; build usually `quick` with `RYZEN_JOBS=12`, server pytest — 4 stream. `RYZEN_MAX` sets the application deadline, `RYZEN_LOCK_WAIT` - waiting for admission. The window has three slots; general games use `--display --display-shared`, custom windows and sensitive scenarios – exclusive security clearance. Ports are assigned by slot. Bench defaults without a window; `RYZEN_BENCH_CLASS=quiet` includes the measurement on a quiet machine; explicit `TEMPEST_OFFSCREEN=1` keeps it windowless. Image locks, the custodian of the application, SIGKILL repeats and the window return conditions - in the [line-out](ryzen-queue.md).
- **Builds and caches.** The Linux runner checks `~/gothic-ai/engine-cache/` by source hash for the engine and storygraph. Misses use [two shared slots](ryzen-storage.md#linux-runner) and the existing ccache. `RYZEN_CCACHE=0` disables Linux compiler caching. `scripts/ryzen.sh clean-cache` clears eligible binary cache entries under lock. See [queue and caches](ryzen-queue.md).
- **Offline builds on dev-ubuntu.** For IXWebSocket, `scripts/ryzen.sh` hashes the same input as CI with SHA-256 (`OpenGothic/ai_bridge/CMakeLists.txt`). Extract the exact pinned Git tag under `~/.cache/gothic-ai/fetchcontent/ixwebsocket-<hash>` with `CMakeLists.txt` at its root. A missing entry clears the CMake override and requires network access. The shared engine cache still takes precedence.
- **Offscreen on dev-ubuntu.** For a graphical scenario use `BENCH_HOST=dev-ubuntu TEMPEST_OFFSCREEN=1 WORLD=NEWWORLD.ZEN scripts/bench.sh <scenario>` from a prepared checkout. Normally omit both overrides to let the shared queue choose a Linux runner. A scenario marked `# @headless` still uses lockstep unless `BENCH_HEADLESS=0`. Use separate worktrees for concurrent runs. Each graphical job requests three CPU threads, 5 GiB RAM and 2 GiB VRAM in `batch`. Up to two fit. The runner supplies the FPS limit for 640×480 from its [local profile](compute.md#shared-client-queue). Window and performance requests belong on Ryzen.
- **Model priority and limitations.** Before launch and once per monitor loop, `scripts/bench.sh` calls `gpu_busy_reason` in `scripts/ryzen_game.py`. A busy non-game GPU process, unavailable telemetry or low free VRAM stops the attempt with code 75. A new game needs 5348 MiB free, a running game needs 3300 MiB. Only the bench game is stopped. The [queue](compute.md#shared-client-queue) retries after 15 seconds within the original game job wait budget. Set `RYZEN_LOCK_WAIT=0` to skip waiting and retries. Sampling via `nvidia-smi` can miss short bursts and cannot guarantee inference latency. Never use this mode for performance comparisons. See `scripts/tests/test_ryzen.py` for queue and preemption tests.
- **Hosts and game mode.** With the default `BENCH_HOST=auto`, the [shared queue](compute.md#shared-client-queue) selects a compatible Linux runner. Timing and window checks require Ryzen. Local-only inputs still select the Mac before dispatch. For other local runs set `BENCH_HOST=local`. A remote failure ends the attempt without a second launch.  dev-ubuntu profile limits build to six threads, does not have NAS Ryzen and does not accept `RYZEN_BENCH_ARCHIVE`. On Ryzen, the game uses existing Xwayland and NVIDIA Vulkan, physical sound disabled. E2E  30 FPS, `E2E_MAX_FPS=0` limited. Commands and limitations - in [run-out](ryzen-runs.md).

Stop and Clean Up: `scripts/gq cancel <id>` Cancelled, Status Watch `scripts/gq status`; line-in. `scripts/ryzen.sh clean` cleansing up his completed work; if Linux `ryzen` is not available (or `RYZEN_HOST=ryzen-win`), `clean` and `du` automatically switch to Windows `ryzen-win` (`scripts/ryzen_win.py`, root `D:\gothic-ai\e2e\<worktree>` and `D:\gothic-ai\perf-stand\<checkout>`).  SIGKILL allows up to four launches before checks start, then the code returns 76; no re-tests after the start of the checks. If the logs are not available, the deleted data is stored. Common processes and other people's folders do not touch.

On Windows, [vanilla_line](ryzen-runs.md#windows-vanilla_line) runs locally through `scripts/gq` with an isolated game directory. Use `py -3 scripts/gq status` to check the shared queue.

Checks: one desired e2e, selected `pytest`, contract queue and storage script tests. Details of `scripts/e2e.sh`, GIVEN groups, arena preparation, limits and logs - in [run-out](ryzen-runs.md) and [line](ryzen-queue.md);  NAS checks are listed below.

### Windows Ryzen

The [Windows runner](ryzen-storage.md#windows-runner) shares two locked slots across the island, full game, contracts and benchmarks. It checks free space, requires the shared 20 GiB sccache and keeps each run isolated. Windows performance runs can reuse a converted base by omitting `-BaseDir`. Completed downloads go to the mounted NAS with SHA-256 verification. Check `RYZEN_HOST=ryzen-win scripts/ryzen.sh du` for usage. The runner collects [closed scratch directories](ryzen-storage.md#windows-temporary-files) after 48 hours of inactivity.

### Disk cleaner

`scripts/ryzen_janitor.py` it is performed by user `gothic-janitor.timer` every hour. After two days of downtime, removes the reassembled and carries the rest;  60 GB takes candidates with 12 hours of downtime until 100 GiB. Busy folders and protected `.keep` are saved. `scripts/ryzen.sh du` and `scripts/ryzen-janitor.sh run --dry-run` gives you a look; the installation requires a user-accepted plan, `uninstall` turns off the timer. Exceptions, Base Protection and Verifications - in [janitorial](ryzen-storage.md#disk-cleaner).

### Transfer of results to NAS

`scripts/nas_archive.py move`  `gq --archive DIR` transfers results to `/mnt/shared/gothic-ai/` with SHA-256 reconciliation before removing the source.  CIFS Mount and Acceptable Path; `--dry-run` it just shows you the plan `--keep-local` retainer. Root settings, errors, cancellations and checks of `test_nas_archive.py`, `test_gq.py`, `test_gq_job.py`  [transferability](ryzen-storage.md#transfer-of-results-to-nas).

## Plan and log

2026-12-27 — Added queued base import on cache misses. The game still reads prepared data only.

2026-12-27. Offscreen retries keep partial output separate and reuse the prepared snapshot.

2026-12-27 — Fixed Windows launchers that could wait forever on a script sent through stdin. PowerShell stalled when it started reading before the next bytes arrived, not because the end of stdin was lost. With the input delayed on purpose the old reader hung in 24 of 24 calls and the new one in 0 of 24. Without a delay, three parallel series of 80 consecutive calls all returned.

2026-12-26 — Routed functional benches through the shared queue by default. Explicit hosts still use their native queues. Enabled the CI-style IXWebSocket cache on dev-ubuntu after a DNS failure.

2026-12-25 — Added opt-in offscreen Vulkan on dev-ubuntu. Two concurrent queued bench processes on the cached December 18 engine captured the starting room and completed. Inference preemption was tested with simulated telemetry.

2026-12-22 — Windows jobs use temporary storage on the work drive and collect completed scratch directories at admission. Both systems prefer compatible build slots and verify the configuration after locking.

2026-12-22 — Extended the Windows pool to engine, contract and benchmark builds. Added the [controller for older worktrees](ryzen-storage.md#builds-from-older-worktrees) and a Linux pool for CMake intermediates. Each task publishes its own runtime before the lease ends.

2026-12-22 — Added the [Windows build pool and storage checks](ryzen-storage.md#windows-runner) in `scripts/ryzen_win.py` and `scripts/windows/ryzen-storage.ps1`. Repeated MSVC links now emit the archive extraction records required by the engine layer check.

On Ryzen, a cold build and contract took 282.1 s. Reusing the slot under a different worktree name with two source timestamps changed took 15.1 s. Filling the empty second slot took 116.5 s with 778 compiler cache hits and zero misses. Both targets checked 28 archive members in each slot. The cold run reported one forbidden Steam path in ETW. The second run passed all 900 frames. Nine files matched their Windows SHA-256 hashes after accounting for AppleDouble metadata on SMB.

2026-12-22 — Added the [Windows vanilla_line run](ryzen-runs.md) through the shared queue with isolated saves and log checks. The first run exposed missing dialogue names in two events. After fixing `GameSession::dialogExec`, all 12 checks passed. [Report](../reports/compute/2026-12-22-windows-vanilla-line/README.md).

2026-12-08: `scripts/ryzen.sh clean`  `du` (like `scripts/island.sh`) received automatic follow-up on Windows `ryzen-win` via `scripts/ryzen_win.py`, when Linux `ryzen` is not available or is given `RYZEN_HOST=ryzen-win` ( `D:\gothic-ai\e2e\<worktree>` storage under lock `<worktree>.lock`).  `scripts/tests/test_ryzen_win.py` and live `island.sh` → `du` → `clean` → `du` on `ryzen-win`. [Report](../reports/compute/2026-12-08-windows-island/README.md).

2026-11-11: explicit `TEMPEST_OFFSCREEN=1` keeps `quiet` windowless; the class is still waiting for a quiet machine. Check- `test_bench_offscreen_ignores_window_layout_settings`, freeze-up — `hero-balance` OFF/ON.

2026-11-09: next articleBendless window announces 4 GB RAM instead 5. According to `gq` (1560 benches from 19 October), the peak `memory.peak` is the median 0,94, p99 2,91 GB, the most severe `gi-clips` scenario – up to 3,58.  7 runs ran to the announced limit, all are single emissions: in the same scenarios, the rest of the runs give 1–2 GB, and the emissions go to 2–9 times longer.  20 GB now fits five benches instead of four. [Note](../reports/compute/2026-11-09-offscreen-bench/README.md#outcome).

2026-11-09:  Ryzen benchmark is default without a window. The closed window Xwayland moves ~1 FPS, `Minimized` to X11 is a stub, so after the columns, the windows were next to no more than two benches, and they depended on the desktop. `VK_EXT_headless_surface`  NVIDIA is not, Xvfb, weston and gamescope are not on Ryzen  therefore, without a window, the engine draws itself: `TEMPEST_OFFSCREEN=1` in Tempest on Linux (window without a X window, etc. Vulkan without surface and queue of display,) `MainWindow` draws in its picture and keeps the tempo limiter. `ryzen.sh` he's a bench-less guy `--display`; window - according to `RYZEN_BENCH_WINDOW=1` and the section conditions above. [Note](../reports/compute/2026-11-09-offscreen-bench/README.md).

2026-11-09: the window box is no longer exclusive. According to `gq` magazine, 24 h was a 380 bench with a window and 7,2 h occupied window; the games were waiting for 16 hours, of which 13,7 hours - from behind the window although ~88 % of the processor, ~45 % GPU and 8 of 10 GB of video memory were free. You can’t just remove the exclusivity: the "curled" window on Linux is a plug (`case Minimized` in `x11api.cpp`), Mutter puts the 800×600 window in the center the closed Xwayland window goes ~1 FPS – a fixed pitch bench then lasts 30 times longer and is killed by a watchman. So `gq` spreads three slots in two columns, the bench takes the whole column (`--display-column`),  1 e2e slot moved from (800,100) to (1010,100), and the `--display-layout 2` tag does not let customers with the old grid near you.  Mutter frame measured: +50×87 px to client (640×360 → 690×447, 800×600 → 850×687). Memory: peak `memory.peak` (with page cache) 219 builds per 3 day – median 1,72, p95 9,25, maximum 9,52 GB therefore, the preparation declares 10 GB instead of 12: two benches (2×5 GB) and assembly are placed in 20 GB. Bench game takes ~1,4 GB of video memory; advertisement downgraded from 4 to 3 GB, three games fit in 10 GB. The Ryzen live check is made by the lead after `scripts/gq install`.

2026-11-02: in the absence of a compatible part on Mac, autosynchronization looks for the finished part of the same installation on the host for the branch format. If the database is not anywhere, `bench`/`e2e` stops at locks and requests, and `pytest` warns and saves the host pointer; for rollers without replacement, the original imprint is retained. Strict `setup` unchanged.

2026-11-02: before `bench`, `e2e` and `pytest`, automatic synchronization of the base, rollers and INI with Mac to the selected host is added. Parts are selected for the thread format shared with `setup` code; run gets accurate prints, the index of the prepared host is saved. `setup` optional, including after changing the format and on dev-ubuntu without NAS. Checking without live hosts — `scripts/tests/test_ryzen.py`.

2026-11-02: screenless benches received dev-ubuntu as the first host in the world `auto`; same `ryzen.sh`
supports there preparation, cleaning and review without NAS and Ryzen cleaner, with 6 stream/ 10 GB.

2026-11-01: eleven scenarios of the base, voice and change transferred to the 2 group `off`; removed own substitutions of the spoken model and live branches, saved checks consequences and voice recordings.

1  2026: Twelve transaction scenarios, bandits and companions transferred to 2 group `off`. Removed own model substitutions, live branches and checks of specified solutions; unassigned challenges and unused "given" still fail to deliver.

1 november 2026: Nine witness scripts, Xardas grievances, paybacks, clues and gates translated into `GIVEN`. Removed own model substitutions, live branches and checks that repeat the announced decision; witness testimony writes `_testify`, witness's answer is silenced.

1  2026: `npc_deeds` has passively observed bodies at each scene. Previously, the release of a combat pilot was removed from the general subscription, and the script could miss the native knockout. Before the selection of the cup, the witness is transferred for a thief, so that the approach to the thing does not take him behind his back. Conditions of check, combat and health are not changed.

1 november 2026: 25 of the listed scenarios is translated to `auto → off`: 21 to `OFF`, `orders` and three `fight_reactions_*` combat are in `GIVEN` because the combat events they test are the ones that make the speech NPC. Conversational model substitutions removed; context and addressee checks are performed without a response from the model.

1 november 2026: Cleaner and Archiver use a common deletion function that returns the record to the owner after a rights error (and execution for directories) on the parent and the deleted path only if both entries belong to the current user; the rights of symbolic references do not change, the other owner remains a mistake. Added 0555/0444 tree checks in emergency mode, source removal after NAS reconciliation and chmod no failure at other uid.

1 november 2026: General helper build connects ccache by default with a system package, with a shared directory outside task folders and a limit 20G. Added `RYZEN_CCACHE=0` switch with launcher reset at configure, sealed checks for ccache presence/absence, shutdown and external directory; personal setting inherits the environment helper. Packet installation and live hit measurement are performed separately.

1  2026: `.keep` no longer appears in `.venv`, `venv`, `site-packages`, `dist-packages` and `node_modules`;  uv cache only includes root and parents.  `openai` packet contains `openai/lib/.keep`, which is why the environments and unpacked packets in the uv cache permanently protected old data from cleaning.

1 november 2026: `wolf_load` preparation splits meetings across the pack's strike game window, and short `neural-soak` completes the wave after loading without stopping on the first new lease. Conditions of body checks retained.

1 november 2026: `neural-soak` measure RSS game-server macOS existing `proc_pid_rusage` from `memprobe`; Linux reads `/proc`, memory thresholds are saved.

1 november 2026: shell `bandit_parley`, `bandit_bounty`, `feats` and `feat_fame` skip `auto` for the previous path `fake`; CLI selects backend in group. `death_load`  `auto` allows `off` and still requires a new game; explicit restrictions of other scenarios are retained.

31  2026: First 19 scripts for the group without a model `off`; e2e selects mode via `auto` and `scenarios/groups.py`, CLI rejects incompatible explicit mode.  `neural-soak` replaces `FakeBackend` with one-time "given" before hero’s lines.

31  2026: `--llm off` added and `LLM=off` transfer from e2e. Scripts can declare "given" with a reason; unexpected request and unused ad give separate failed checks. Translating existing scripts from `fake` is left to the following steps.

31  2026: Ryzen builds switched to common `-g1` and used targets; measurement and exclusion of the reproducible baseline described above.

31  2026, v2 Cleaner Review: Full `body*` and `nav-probe` Protection Restored, Folder Occupancy Checked `/proc/*/exe`.

31  2026, v2 cleaner: Deletion of recollection and data transfer after 2 days, emergency 12 h free less than 60 GB up to 100 GB, hourly timer, `.keep`/process/order protection, cleaning old base prints and `ryzen.sh du`. The cleaner and `gq` separately consider file system tasks and `/`, the root of the tasks can be a reference to the second disk. Old auto-cleaning sessions from `ryzen.sh` preparation removed. On Ryzen, the new version is not installed until the user’s permission, live check is only available `--dry-run`.

**2026-10-29 — remaining launches without a copy of the installation.** `perf`, capture, nav and personal game use settings and prints of general setup via `ryzen_game.py`. `~/gothic-ai/game` no longer required; the remaining places remain in place. [Migration audits](asset-migration.md#plan-and-log).

28  2026, Archive Repeat Reference Table: Old `.symlinks.tsv` is deleted if no more links are in the source; if there are links, the table is rewritten on the current picture. The attempt marker is maintained until the reconciliation is completed.

28 october 2026, final janitor edits: Size bypass and mtime skips missing daughter entries; A change in uv during counting is considered a skip, a successful cleanup retains the mark even if the recount fails. Repeating its flagged attempt removes from the destination the records that are missing in the source image, preserving service markers. Expanded `e2e`/`codex-check` protection checks and pass fresh uv at free 60 GiB.

28  2026, Re-Review of the Cleaner: The Library is set as `lib/ryzen_janitor_archive.py` regardless of the size of the library `gq install`; waiting applications protect `codex-check`, file disappearance during parallel cleaning is considered a pass. Sealed checks include installation with SSH/systemctl swapped and replacement of the shared library with the old version. Recovery in the middle of `rmtree` left out of scope.

28 october 2026, Cleaner's Review: Repairs fixed after destination conflict and unfinished marker save your own mtime between launches, skip a resumed task during copying, size dry-run and account for deleted files. The audited archive is closed before the source is removed; `run` reveal the report and if the service is mistaken. Existing sealed tests, including isolation from the `GQ_HOME`.

28 october 2026, Disk Cleaner: `ryzen_janitor.py` added, custom timer once in 6 hours and Mac wrapper `ryzen-janitor.sh`. E2e/codex-check are cleared after 48 hours, task folders after 7 days are freed from reassembled and archived in a separate new path with reconciliation and repeat marker. Complete `uv` cleanup – weekly or below 60 GiB. Installation on Ryzen left to the user; the live inspection is performed only with `--dry-run`.

28  2026, NAS Review: Transfer is only allowed to the processor completing its application, recovery leaves local data and writes `skipped`. The roots are not passed down with Mac; rsync does not read NAS for pre- checksum, repeats and checks SHA-256.

28 october 2026revue F1–F3: the assistant is left only in `nav-bc4`, `nav-dagger3` and `body-bc`. In `body-bc`, creating venv is online again, and additional packets of the old venv get dependencies with the fixed value torch.

27 october 2026installation torch task Ryzen combined `scripts/ryzen-venv.sh`, fixed version 2.14.1 with PyPI. Existing environments of other versions are preserved.

27  2026: `nas_archive.py` total port and repeatable `gq --archive DIR` added after application completion;  CIFS-mount and file contents are checked, links are saved to TSV.  `gq` installation on Ryzen and automatic cleaning have not changed.

21  2026: e2e repeat added after SIGKILL game on download: the boundary is set by the common CLI marker before calling the script. Up to four launches retain separate logs and kill times; four such outcomes in a row are completed by code 76. Scripts and queues haven't changed; checks use fake game without real Ryzen.

20  2026: A separate `~/gothic-ai/play/` personal installation from `main`, `ryzen-play.sh install/update` commands with Mac and icon added GNOME. Playing with sound and services holds an interactive exclusive bid `gq`;  `ryzen.sh e2e/bench` test continues to use the same window and sound parameters.

19  2026: `fight_reactions_bandits` removed from exclusive window after arena geometry fix and stop race. Two triple rounds – 6/6, 6/6 checks, FPS 72,1–76,2;  6/6 for 101,0 FPS, `flee` — 2/2  80,1 FPS. [Results](../reports/compute/2026-10-19-ryzen-three-windows/README.md#bandits-open-arena-and-response-window).

19  2026, memprobe F2 Review: Native steps check `trigger_fired` scores, including execution error, instead of one counter. Added tests with real `GameLink`: error and success before/after patch confirmation, someone else's event, timeout and cancellation.

19  2026: `memprobe` added to measure game memory in steps Ryzen. E2e keeps PID games in place; `GAME_EXTRA_ENV` transmits game-only environments for allocators comparison and profiling.

19  2026, F1 Review: Autocleaning Save Neighboring lock Files from Deleted Sites worktree. This preserves the total inode for the old wrappers that have already opened the lock without checking inode and prevents simultaneous pouring into one worktree. Regression test delays old `take_lock` after file opening, performs cleanup and checks for mutual exclusion with new lock owner.

19  2026: Before downloading `e2e`, `bench` and `pytest` added autoclean free worktree without activity over 48 hours.  worktree Updates its `.last-used` Under Lock; older unlabeled folders account for mtime at depths of up to two levels. `RYZEN_CLEAN_IDLE_HOURS=0` shut off worktree. With a free space of less than 60 GB, the `uv` cache is cut, no more than once in 12 hours over the course of a period of time `.uv-prune`; the engine’s cache and other task directories are not affected.

19  2026: e2e defaults to `E2E_MAX_FPS=30` and `OPENGOTHIC_FPS_LOG=1` on Ryzen and Mac. Limit is recorded in a separate `Gothic.ini` run; variable `scripts/ryzen.sh`.  `E2E_MAX_FPS=0` removes the limit, `60` sets the limit 60 FPS; bench and live play is unaffected. Acceptance: 12/12 scripts on Ryzen (153 validation), `stages` scripts on Mac – twice 7/7; no exceptions. [Results and CPU/FPS](../reports/compute/2026-10-19-e2e-fps-cap/README.md).

19 october 2026revue #246: `--display-shared` separate e2e from old exclusive customers. `story.json` kept under lockdown worktree. FPS single launches of 101–112, in triple — 77–93; in all nine `oom_kill=0` applications, 0,944–1,016 GiB.  36 `xwininfo` confirms no customer intersections and frameworks. [Remeasurement and reasons for exceptions](../reports/compute/2026-10-19-ryzen-three-windows/README.md).

19  2026: [results of single and triple runs](../reports/compute/2026-10-19-ryzen-three-windows/README.md): `orders` passed both triple rounds, `fight_reactions_bandits` fell in both, `calm` in one. The last two scripts have been translated into `--display-exclusive`; after two failed rounds, the measurement was stopped according to the condition of the task, the third was not started. Peaks of triple 0,974–1,185 GB bids, all `oom_kill=0`. Fixed readiness check freeze: service line now follows combined child process output.

19  2026: `gq` window expanded to three slots, added `--display-exclusive` without fasting.  e2e ports are divided by slots, the default window 640×360; game bids announce 5 GB. Added game code/signal diagnostics and `oom_kill` application.

19 october 2026: added a common engine cache and a separate `storygraph` cache for source content. The hit triggers the binary right out of the cache without local build worktree; miss saves the incremental assembly and atomically publishes its result. Repression and `clean-cache` use a common short lock and two-hour protection of fresh records. `RYZEN_WORKTREE` you can select a separate remote folder to check for reuse between worktree.

After the review, the publication skip of finished local assemblies was corrected: in the absence of a common record, the readiness check now requests preparation without a window. It publishes the current engine and `storygraph` without calling `cmake`, after which the game uses a shared cache. New test checks loss of engine, utility and both;  `test_ryzen`, `test_ryzen_lifetime`, `test_ryzen_lock` reset passed: **37  143,061 test with code 0**.

 Ryzen 19 October: Two fresh `RYZEN_WORKTREE` names on the same  `OpenGothic/` source codes from `main` (`d7f1a608`), without engine and server edits. Hash engine - `591940dded4c…`, utilities — `238aa7e6a2c1…`.  `SCENARIO=stages` launches on RTX 3080 ended with code 0:

| Worktree | Preparation without waiting in line | Assemblies | `stages` |
| --- | --- | --- | --- |
| `codex-engine-cache-first` | 201 s | Engine 187 s, `storygraph` 14 s; cache-cashed | 7/7, 22 s |
| `codex-engine-cache-second` | `0s` (less than a second) | Both binarys from the cache; no `build/` and `storygraph-build/` | 7/7, 22 s |

The second worktree only needed a fresh Python environment, so the training application was submitted; `cmake` never-start. The first folder was deleted via `clean` before the second run, the second - after it; cache-to-cache. The `build/opengothic/` catalog contained only `Gothic2Notr` (481 345 336 bytes) `ldd` only shows system libraries. The full first assembly took 3,9 GB, the common engine cache and utilities - 500 MiB, the second worktree — 202 MiB. Logs remained locally in `.ryzen/engine-cache-first/` and `.ryzen/engine-cache-second/`, outside of the git.

Unit tests `test_ryzen`, `test_ryzen_lifetime`, `test_ryzen_lock`: **36  141,969 test with code 0**. Eight new tests without a true build check hit, miss, six simultaneous posts of one hash, displacement and freshness, both clearing and key independence `storygraph`. Complete pytest and e2e regression were not triggered by the problem conditions.

18  2026: e2e and bench preparations made in a separate `quick` application without window and video memory, with 12 GB. Game bid gets 4 stream and 8 GB; at the ready shot preparation is skipped.  worktree Castle is saved through both applications.

Preparation and readiness testing `errand*` added `tts-service`, which launches `e2e.sh`. This allows you to run them with `UV_NO_SYNC=1` and in fresh worktree without surroundings TTS.

Verification of the new scheme 18 october: two consecutive `SCENARIO=stages scripts/ryzen.sh e2e` on RTX 3080protocol 42. A temporary comment was added to `game/main.cpp` before the first one; the second used the same picture, and then the comment was deleted. Both runs: **7  0 errors, code of error 0**. Unit tests `test_ryzen`, `test_ryzen_lifetime`, `test_ryzen_lock`: **27  125,921 test with**, including cancellation of each application for INT, TERM and EOF.

| Run | Applications `gq` | Preparation without a window | Window's busy |
| --- | --- | --- | --- |
| Fresh assembly with editing `.cpp` | `31c4b8555090` — `build e2e stages`; `cab15c68041e` — `e2e stages` | 223,5 s: engine 208 s, `storygraph` 14 s, dependencies | **22,7 with** |
| Repeated unchanged | Only `22a67f16c090` — `e2e stages` | Application missed;  30 Python packets checked unchanged | **18,6 with** |

Time of busy resources from `reserved` to `end` in the state `gq`. The preparation was at the same time as someone else's game. With the previous general application, the first run window would be occupied by approximately **246,2 with** (calculation by the sum of measured steps), now — **22,7 with**;  **223,5 with** training removed from window. A separate run of the old wrapper did not start. Waiting for a window in `launcher.log` — 420 c and 2 c  e2e — 22 with and 18 s. Logs are stored locally in `.ryzen/stages-build/` and `.ryzen/stages-ready/` (outside git).

Measurements before switching to `gq`: 16 checked on October 2026  Ryzen 3950X, Ubuntu 26.04, RTX 3080. All three successful `stages` in `game.log` recorded `GPU = NVIDIA GeForce RTX 3080`, a verified version of the protocol — 37.

| Verification | Result and time |
| --- | --- |
| Primary `setup` | 3,6 GB of game data, pouring 90 s; find out |
| First full assembly of the engine | 118  RelWithDebInfo, 12 processes |
| Complete utility assembly `storygraph` | 13 s |
| `stages`, first successful launch with the creation of a graph cache | 7/7; e2e 19 s; pouring 2 s |
| Repeat after temporary editing of the Python test | 7/7; e2e 16 s; pouring 3 s; engine assembly missed |
| Repeat after temporary editing `game/main.cpp` | 7/7; e2e 16 s; pouring 2 s; one object and link for 6 s |
| Preparation before the call `e2e.sh` | Successful launches with less than 1; dependencies are already available |
| Start server → connection of the engine, warm repetition | 2 down `server.log` |
| Complete `scripts/ryzen.sh pytest` | 768 assembled: 765 passed, 3 skipped over 168,06 s; remote preparation + pytest 170 s, 1 pouring with |
| Own `flock … sleep 15`, `RYZEN_LOCK_WAIT=2` |  75, "Ryzen is occupied", via 2,27; filling and testing have not started |

For comparison of the same interval, the first "line of the server → the result of the scenario" warm Ryzen — **14 with** (07:41:42–07:41:56),  Mac M1 Pro — **14 with** (06:57:19–06:57:33, `gothic-e2e.uLYhBTWcAS/server.log`, too 7/7). The full time of the old Mac command is not saved in this log. The new game on Mac for comparison has not launched.

The script stages are rounded to whole seconds; `0s` less than a second. Waiting for someone else’s learning (403 and 775 seconds in the first attempts) is excluded from the measurements of work. First launch reveals absence `storygraph`; standalone-the assembly also required `-include algorithm` to GCC 15. Both problems fixed in the wrapper. Three pytest Passes – Checks for Original ZenGin Saves that are Not on Ryzen. Temporary comments for filling and reassembly checks removed; server and engine code unchanged. Local raw results are found in `.ryzen/stages-ready`, `.ryzen/stages-python`, `.ryzen/stages-engine`, `.ryzen/pytest.log` and `.ryzen/lock.log` and are excluded from the git.  e2e Regression Has Not Been Started.

Measurements are made before the synchronization of the branch with `main` (`d62ef114`). In synchronization, only the conflict of rules in `AGENTS.md`; complete pytest after merger did not re-run by repository rules.

2026-11-01: 11  NPC life scenarios transferred to 2 group "fake solution" on `LLM=off`: decisions and service silence announced in advance, repeat selection checks and live branches removed. The situation is read without a request of the model. `errand`  `errand_fork` waits for the scene to be completed, checking the queue of the lines, addressees and voice until the final check of the used "given".
