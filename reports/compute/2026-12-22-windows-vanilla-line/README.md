# Windows local `vanilla_line`, shared `gq` backend and #2215 dialog callback

Date: 2026-12-22. Objective: finish the local Windows `vanilla_line` route for #2061 after the first live audit, fix the #2215 native-dialog `dialog_chosen` regression, harden the local shared Windows queue, remove the unsupported remote Windows SSH route, and build a fixed `Gothic2Notr.exe` through that queue. The approved follow-up live verification after the fix used one run and stopped at the first full success (12/12 checks, 0 failed).

## What changed

### Engine #2215 fix and regression

- `Jivat/common/game/gamesession.cpp`: `GameSession::dialogExec` now stores the result of `RpgStoryProgramRunner::execDialog` for native dialogs (`dlg.handle != nullptr` with loaded story programs), calls `Gothic::inst().onDialogChosen(dlg, player, npc)` exactly once after the native dialog completes, and only then returns the result. The scenario and server are unchanged.
- Node naming was checked against the real base: parent nodes use `storyDialogName(infoSymbol)` (for `DIA_LOBART_WORKNOW`, and the turn-in `DIA_LOBART_RUEBENRUNNING`), while choices use `storyProgramName(scriptFn)` (`DIA_LOBART_WORKNOW_OK`).
- `Jivat/tests/modkit_m5d_story_contract.cpp`: added a live G2 regression recorder for `onDialogChosen`. It executes the real `DIA_LOBART_WORKNOW` parent and its `DIA_LOBART_WORKNOW_OK` choice through `GameSession::dialogExec`, asserting exactly one callback per call, parent/choice node names, info symbol, and `scriptFn == infoFn` (parent) vs `scriptFn != infoFn` (choice). The test also runs the existing Part A standalone contracts.
- Updated `docs/map/engine.md` and the Windows queue/run documentation (`docs/compute.md`, `docs/e2e.md`, `docs/ryzen.md`, `docs/ryzen-runs.md`, `docs/map/tests.md`, `docs/map/documents.md`).

### Shared local Windows queue and wrapper

- `scripts/gq.py`: all checkouts use the shared default queue `~/gothic-ai/queue` (or `GQ_HOME`), local root `~/gothic-ai`, and legacy lock `~/gothic-ai/body-simulation.lock`; per-worktree `RYZEN_WIN_ROOT` queue paths were removed. A local Windows checkout defaults to the `ryzen-win` profile and ignores a stale POSIX `gq.profile`. `status`/`cancel`/`wait`/`logs` work from any checkout with the default queue.
- `scripts/gq`: restored the POSIX wrapper (`install`/SSH forwarding, Linux profiles) and kept local Windows dispatch (`--local` or the default on Windows). `run_local` gives child `run` its own stdin pipe so a caller's `stdin=DEVNULL` cannot cancel the job (the previous reproducible code 143); the wrapper holds the write end and closing it on wrapper death cancels the job. Remote Windows SSH install/forwarding (`--host ryzen-win`, payload/tar upload, PowerShell/python discovery) was removed. `--local` on POSIX is rejected; `--host` on Windows is rejected.
- `scripts/winproc.py`: added `spawn_suspended` (`CREATE_SUSPENDED`), `resume_process` (`NtResumeProcess`), and `spawn_in_job` (create suspended -> `AssignProcessToJobObject` -> resume). Assignment/resume failure kills and reaps the still-suspended process before raising; no user code runs before successful assignment. `execute_windows` and the runner's `_start_child` use `spawn_in_job`, and the runner's game/server child now goes through the same race-free helper.
- `scripts/gq.py` `_launch_windows`: the worker is spawned suspended, its PID/creation token is recorded in queue state while still `starting`, and only then resumed; cancellation or recording/resume failure kills the suspended process and finalizes the job consistently. This removes the worker-record-after-`started` race.
- `scripts/ryzen_win.py`: `vanilla-line` is local Windows only (no remote sync/SSH/upload/remote Python/install path and no `--host`). The top-level `--revision` SHA override was removed; revision/dirty/manifest/diff SHA are computed from the current tree. Default output is `~/gothic-ai/vanilla-line/<timestamp>-<worktree>/`, and `summary.json` records SHA, paths, engine/base hashes and queue wait/run time. Original Linux/island/du/clean routes were kept intact; `scripts/ryzen.sh` was restored to its original content.
- `scripts/windows/vanilla_line_runner.py`:
  - strict real server-log parser (`HH:MM:SS L gothic_ai.scenarios:` for check result lines; `gothic_ai:` for started/summary/givens), checking summary counts against parsed lines and parsed failures, duplicates, all required checks plus `passage_*`, and treating `after_load` as an error-only line (not required on success; its presence is rejected);
  - logs are read as raw bytes only after both child processes are stopped (`_stop_child` waits/kills and closes the Job Object); `log_sha256` and `log_bytes` cover raw bytes, and `game/log.txt` must contain `[ai] connected` (checked in raw bytes);
  - base selection is explicit (`--base`/`JIVAT_BASE`) or the installation `current` pointer (`<cache>/current/<sha256(game_dir)>.json`, preferring `native_base` for native script bases), never a directory scan/mtime sort;
  - result/run output directories must be absent or empty before writing (`main`, `run_scenario`, `ryzen_win` output); existing results are not overwritten.

### Tests

- `scripts/tests/test_vanilla_line_windows.py`: real-format parser tests (12 checks/2 failures first-log shape, `passage_quest_1`, after_load-only-on-error, duplicates/count mismatches), raw-byte non-UTF8 hash test, run_scenario after-close log read test, current-pointer base selection ignoring mtimes, result-directory protection, queue-time summary, revision/host CLI rejection, explicit simulated POSIX refusal branch (`cmd_vanilla_line` returns 2, prints the local-Windows message, creates no output/preflight.log/queue), and the Windows-only preflight-missing-resources check. The remaining new tests use only temp paths/mock processes and have no Windows-only calls, so they are POSIX-safe by code; `test_gq_windows.py` is module-skipped on POSIX via its Windows marker.
- `scripts/tests/test_gq_windows.py`: `stdin=DEVNULL` local wrapper run (`print(321)`), parent-death cancellation via own pipe, shared default queue across two checkouts with stale profile, suspended spawn + assign failure without code execution/leak, worker recorded before `started`/resume, plus existing queue timeout/cancel/crash/foreign-process/owner/force tests.
- Existing POSIX `test_gq.py`/`test_gq_job.py` were left unchanged (including the `SourceFileLoader` import used at `test_gq.py:2641`); `test_ryzen_win.py` adds only a skip for the POSIX bash fallback when `bash` is absent from PATH on Windows.

## Verification

### Build via shared local queue

- Full build: `scripts/gq --local run` job `ba7899884ac0` (`build Gothic2Notr`), queue wait **0.12 s**, duration **421.54 s**, exit 0. MSVC 19.44 / Ninja / RelWithDebInfo; fresh build directory `C:\Users\Admin\gothic-ai\vanilla-line-2061\build`; read-only dependency sources reused from `C:\Dev\AI\GothicAi\Jivat\build\_deps`; standalone `storygraph` was not built (ready `C:\Dev\AI\GothicAi\Jivat\ai_bridge\storygraph\build\storygraph.exe` and `content-convert.exe` reused). Source tree HEAD `4edd82666c0898687fe7ad12732a1be676612e4d`, dirty=true (task working tree).
- Fixed engine: `C:\Users\Admin\gothic-ai\vanilla-line-2061\build\jivat\Gothic2Notr.exe`, size **124,984,832** bytes, SHA-256 **`8d01d3915e2084ca5f07655f983deec2f40891928e88771c33ff451e6f3ee813`** (`build-meta.json`, `configure.log`, `build.log` in the task directory).
- Transparency: an initial build queue job `8cac073c28c4` failed in 4.79 s (wait 0.12 s) before compiling anything because the temporary PowerShell build wrapper treated a CMake deprecation warning on stderr as fatal; the wrapper was fixed and the single full build above followed.
- Incremental contract build: queue job `4875152a79b1` (`build m5d contract`), queue wait **0.12 s**, duration **13.87 s**, exit 0; target `gothic-modkit-m5d-contract` in the same build directory, log `build-test.log`.
- Contract `gothic-modkit-m5d-contract.exe`: Part A standalone contracts passed (`ALL CHECKS PASSED`, `contract-part-a.log`). Part B live G2 regression (`contract-g2.log`) was run against an isolated native base projected with the freshly built `content-convert.exe`: the old global base (`9b879...`, format `203a...`) is rejected by the new engine (new format `2a790...`), so a temporary isolated base (`a198764a...` raw -> `2c505340a56ad2abfb7ab1981faf1b2a730d336ee5811cb71fb55c931f838faa` native projection) was created under the task directory and removed after the test. The #2215 regression passed: the `DIA_LOBART_WORKNOW` parent and `DIA_LOBART_WORKNOW_OK` choice each produced exactly one callback with the expected node names, and the full Part B run reported only two failures in the pre-existing chapter-cancel assertions (`modkit_m5d_story_contract.cpp:2176-2177`, outside the new regression). The initial incremental queue build compiled the first draft of the regression; after adjusting the test to collect choices after the parent dialog program runs, the test target was rebuilt directly in the same build tree (no engine rebuild, no extra queue job).

### Checks and targeted tests

- `py -3 scripts/check.py plan`: exit 0; selects `server`, `scripts`, `scripts-torch`, `content` (the selector reports no mapped test for `gamesession.cpp`/`modkit_m5d_story_contract.cpp`, so the contract was built and run explicitly).
- `py -3 scripts/check.py run` (Windows): exit 3 before any test because `scripts/check.py` hardcodes `--timeout-method=signal`, failing with `AttributeError: module 'signal' has no attribute 'SIGALRM'` (known Windows limitation; server `.venv`/cache created by the attempt were removed).
- Direct targeted tests: `uv run --no-project --with pytest python -m pytest -q scripts/tests/test_vanilla_line_windows.py scripts/tests/test_gq_windows.py scripts/tests/test_ryzen_win.py` — **37 passed, 1 skipped** (POSIX `bash` fallback test skipped; bash not on PATH).
- Server `tests/test_cli.py` — **241 passed**; launcher/core `tests/test_commands.py` — **34 passed, 10 skipped**.
- `ruff check` on the changed local queue/runner/new Windows tests (`scripts/gq.py`, `scripts/winproc.py`, `scripts/ryzen_win.py`, `scripts/windows/vanilla_line_runner.py`, `scripts/tests/test_gq_windows.py`, `scripts/tests/test_vanilla_line_windows.py`) — all checks passed; static `ruff check --select F821` on all changed Python files plus `scripts/gq` and unchanged `scripts/tests/test_gq.py` (confirming the `SourceFileLoader` import used at line 2641 is defined for Linux) — all checks passed; Python AST syntax check, `bash -n scripts/ryzen.sh`, `git diff --check` — passed.
- Exact code-143 reproduction: `python3.12 scripts/gq --local run --class quick --threads 1 --mem 1G --max 10 --name test -- python3.12 -c "print(321)"` with `stdin=DEVNULL` returned **0** and stdout **`321\n`** (queue job `48d9fa4dc1e9`, wait 0.39 s, duration 0.28 s).

### First live log audit (offline, raw files untouched)

- Audit file: `C:\Users\Admin\gothic-ai\vanilla-line-2061\first-log-audit.json`; raw run directory remains `.bench-out/vanilla-line-windows/live-20261222/run/`.
- `server.log`: 16,297 bytes, raw-byte SHA-256 `93c0a9e9c6670cfc092486234da50279da7f5bbd371b868705ad71864d5b1286`. Strict parser: started=true, summary **12 checks / 2 failed**, 12 parsed result lines, exactly two failures **`vanilla_taken`** and **`vanilla_success`**, `passage_quest_1` = `done (DIR_Q1 «Дрянь на дороге»)`; `after_load` absent (as required for a non-save-refusal log). Raw `result.json` still has the stale text-hash/empty-engine-log values from before the logger/close fix; `reverified.json` and the audit preserve the re-evaluated result without overwriting raw files.
- `game/log.txt` (engine log): 25,326 bytes, raw-byte SHA-256 `10ecf51c14e894007cc434152d3d42afd9760806c0cb9e903bfdc881db8dd31c`, contains raw bytes `[ai] connected` (true); `game.log` is 0 bytes (SHA e3b0c442…). The first raw `result.json` recorded empty log hashes because the old runner read before process close; the current runner waits for process closure and the new test covers raw non-UTF8 bytes after stop.
- First-run save: `save_slot_7.sav` 11,753,346 bytes, SHA-256 `df31564ce372f99c7250cccc49d4595073102aca54a92c23564a999d1c5ca057`; user saves unchanged.

### Compatible base preparation and reuse

- The rebuilt `Gothic2Notr.exe` is from the current tree; its `content-convert.exe formats` reports base format `2a790754b6f36c54e3d5f5372254f3b0995f9e7be0eacef70c8f210bfc33f39c` and videos format `0b9a42ab744bf61540f282602175cd1f4a9e8e21e3f4ad9b9ba380c510784e77`. The older global base `C:\Users\Admin\AppData\Local\gothic-ai\base\9b8791944bcb0a70547b7dca6fa73307c93004325d120e9860e74e54bdd62b85` has format `203a955e62e06a0009f0bda283dd36f735ab742ee410cfbb2faae90d483a792a` and is rejected by this engine; it was left untouched.
- Reproducible isolated preparation (PowerShell, from the repo root; ~10.5 minutes on this machine; creates native base and video base only under the task directory):
  ```powershell
  $task = Join-Path $env:USERPROFILE "gothic-ai\vanilla-line-2061"
  $env:JIVAT_BASE_CACHE = Join-Path $task "live-base-cache"
  $env:JIVAT_BASE_STORE = Join-Path $task "live-base-store"
  & (Join-Path $task "build\jivat\content-convert.exe") resolve "C:\Games\Steam\steamapps\common\Gothic II"
  # prints: ...\live-base-cache\2c505340a56ad2abfb7ab1981faf1b2a730d336ee5811cb71fb55c931f838faa
  ```
- Retained compatible base for reuse (already prepared; do not regenerate): `C:\Users\Admin\gothic-ai\vanilla-line-2061\live-base-cache\2c505340a56ad2abfb7ab1981faf1b2a730d336ee5811cb71fb55c931f838faa`, fingerprint `2c505340a56ad2abfb7ab1981faf1b2a730d336ee5811cb71fb55c931f838faa`, format `2a790754b6f36c54e3d5f5372254f3b0995f9e7be0eacef70c8f210bfc33f39c`, native script base v3 (catalog 10, source raw base `a198764a5e8313686bc1da88439aa19725d48ff6ec77e8fd316f204b83b0503d`), 37,022 files. The raw base, video base (`36e4d6c3441ba37104216f95745e2f745768f5bd08708c5697edb9220eacc881`) and `live-base-store` are also retained in the task directory.
- Reuse command:
  ```powershell
  $task = Join-Path $env:USERPROFILE "gothic-ai\vanilla-line-2061"
  python scripts/ryzen_win.py vanilla-line --new-game `
    --game-dir "C:\Games\Steam\steamapps\common\Gothic II" `
    --engine "$task\build\jivat\Gothic2Notr.exe" `
    --converter "$task\build\jivat\content-convert.exe" `
    --base "$task\live-base-cache\2c505340a56ad2abfb7ab1981faf1b2a730d336ee5811cb71fb55c931f838faa" `
    --server-exe "C:\Dev\AI\Orca\GothicAi\vanilla_line-windows-ryzen\.bench-out\vanilla-line-windows\server-venv\Scripts\gothic-ai.exe" `
    --storygraph-tool "C:\Dev\AI\GothicAi\Jivat\ai_bridge\storygraph\build\storygraph.exe" `
    --out "$task\live-run-reuse" --timeout 420 --wait-max 600
  ```
  Pass `--base` explicitly (or set `JIVAT_BASE`); the global `current` pointer still points to the old incompatible base until deliberately updated.

### Live verification after the #2215 fix (approved budget, 1 of 2 runs used)

- Command: `scripts/ryzen_win.py vanilla-line --new-game` through the shared `gq` Windows queue (`C:\Users\Admin\gothic-ai\queue`), fixed engine, explicit isolated native base, `--timeout 420`, `--wait-max 600`. **Stopped at the first full success; second allowed run was not used.**
- Result: **PASSED**, `outcome: passed`, 12 checks / **0 failed**, `failures: []`, `server_exit_code: 0`, `timed_out: false`, `game_exited_early: false`, `user_saves_unchanged: true`.
- Queue: job `5e344d2ffc04` (`e2e vanilla_line`), **wait 0.10 s**, job duration **127.75 s**, driver/queue elapsed **128.11 s**, exit 0; scenario `started_at 2026-12-22T12:00:16+00:00`, `finished_at 2026-12-22T12:02:24+00:00`, `duration_seconds 127.4`.
- Nodes now present in the real server log and checks: `vanilla_taken` done with `'node': 'DIA_LOBART_WORKNOW_OK'`; `vanilla_success` done with `'node': 'DIA_LOBART_RUEBENRUNNING'`. All 12 results `done`: `prepared`, `vanilla_taken`, `vanilla_success`, `neighbor`, `book`, `quest_requires`, `giver_knows`, `give_open`, `passage_quest_1`, `completed`, `line_after_load`, `book_after_load`; `after_load` absent; `model_off: done`, `givens_used: done`.
- Provenance: revision `4edd82666c0898687fe7ad12732a1be676612e4d`, dirty=true; manifest SHA-256 `ad80eea145bc9ef342d89f8864bd3caba2ec09799fc8c7f6e5262b087bdbec6d`; diff SHA-256 `8bc86941467d8220e8e0f086465c8f447ae47ee3223cc7db164177981dad78a7`; engine `C:\Users\Admin\gothic-ai\vanilla-line-2061\build\jivat\Gothic2Notr.exe` SHA-256 `8d01d3915e2084ca5f07655f983deec2f40891928e88771c33ff451e6f3ee813`; base `C:\Users\Admin\gothic-ai\vanilla-line-2061\live-base-cache\2c505340a56ad2abfb7ab1981faf1b2a730d336ee5811cb71fb55c931f838faa` fingerprint `2c505340a56ad2abfb7ab1981faf1b2a730d336ee5811cb71fb55c931f838faa`, format `2a790754b6f36c54e3d5f5372254f3b0995f9e7be0eacef70c8f210bfc33f39c` (new base prepared isolated under the task directory; global base untouched; 21 videos also resolved in the isolated cache).
- Raw logs/files (after process closure; `result.json` and independent `live-run-1-verification.json` agree):
  - `run/server.log`: 17,392 bytes, SHA-256 `35d02259ac199c7f27d389ffa691a0f21f97239deaa7850efbd678e420e695d2`;
  - `run/game/log.txt`: 25,394 bytes, SHA-256 `cf14152a4c7a21158aa3d90d04dfc3335ebd47adbc4de42986bb963916bc5262`, contains `[ai] connected`;
  - `run/game.log`: 0 bytes, SHA-256 `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`;
  - `run/game/save_slot_7.sav`: 11,780,538 bytes, SHA-256 `5eb69ee1816daaad6081b6baf2a34c2f56f73ec73271ebdde52ec21b016530a4`.

### Preflight and restrictions

- Preflight against the current tree/real installation passed (`ok: true`). For the fixed engine (`content-convert.exe` formats: base `2a790754b6f36c54e3d5f5372254f3b0995f9e7be0eacef70c8f210bfc33f39c`, videos `0b9a42ab744bf61540f282602175cd1f4a9e8e21e3f4ad9b9ba380c510784e77`), the new compatible base was prepared isolated at `live-base-cache\2c505340...`; the old global base (`9b879...`, format `203a955e...`) was intentionally not modified. The existing ready `storygraph.exe` and `content-convert.exe` from the build were used; no standalone `storygraph` was built.
- One approved live game run was performed after the fix (stop on first full success); the second allowed run was not used. **Island was not restarted.** No other worktree was modified; the read-only dependency cache in `C:\Dev\AI\GothicAi\Jivat\build\_deps` was reused. No commit/publication.

### #2159 island context (not rerun)

- Referenced report: [`../2026-12-08-windows-island/README.md`](../2026-12-08-windows-island/README.md) (#2159), report revision `79407c9a67f9d3d5c70dc4f0b43f66d70ab14d7e`.
- Recorded result there: **900 frames**, **3 snapshots**, and **0 forbidden paths** (`forbidden_paths = []`).
- Artifact file names listed in that report: `report.json`, `events.jsonl`, `census.json`, `program.log`, `beach.png`, `rocks.png`, `hill.png`, `clip.mp4`.
- **The original output directory of that island run is not specified in the report and is not confirmed**; it must not be treated as an existing artifact folder. The remote run/worktree directories were cleaned: `scripts/ryzen.sh clean` removed `D:\gothic-ai\e2e\gothic` and `D:\gothic-ai\perf-stand\gothic-2161f4410d58`, and the following `du` reported `e2e worktrees: none`.

## Artifacts

- Task directory: `C:\Users\Admin\gothic-ai\vanilla-line-2061\`
  - `build\jivat\Gothic2Notr.exe`, `build\jivat\content-convert.exe`, `build-meta.json`
  - `build.ps1`, `configure.log`, `build.log`, `build-test.ps1`, `build-test.log`, `contract-g2.log`, `contract-part-a.log`, `resolve-base.log`, `native-base-v3.log`
  - `live-run-1\` (`summary.json`, `gq.log`, `preflight.json`, `preflight.log`, `run\result.json`, `run\server.log`, `run\game\log.txt`, `run\game\save_slot_7.sav`, `run\data\story.json`)
  - `live-run-1-verification.json`, `live-run-1-driver.log`, `live-resolve.log`
  - **retained compatible base for reuse:** `live-base-cache\2c505340a56ad2abfb7ab1981faf1b2a730d336ee5811cb71fb55c931f838faa` (native base, format `2a790754...`, fingerprint `2c505340...`), plus raw base `live-base-cache\a198764a...`, video base `live-base-cache\videos\36e4d6c3...`, isolated store `live-base-store\`; `first-log-audit.json`, queue journal at `C:\Users\Admin\gothic-ai\queue\journal.jsonl`
- First audit run (before fix, raw, unchanged): `.bench-out/vanilla-line-windows/live-20261222/` (`run/server.log`, `run/game/log.txt`, `run/game/save_slot_7.sav`, `run/result.json`, `run/reverified.json`, `summary.json`).
- Shared queue default: `C:\Users\Admin\gothic-ai\queue` (`state.json`, `journal.jsonl`, `logs\`), lifecycle lock `C:\Users\Admin\gothic-ai\body-simulation.lock`.
- Server venv used for offline tests/runner: `.bench-out/vanilla-line-windows/server-venv/`; launcher venv: `.bench-out/launcher-venv/`.
