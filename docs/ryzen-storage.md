# Ryzen storage, cleanup and NAS transfers

Receiving results, accounting for downtime, cleaning rules and verified data transfer to the storage. Summary - in the section ["How it works now"](ryzen.md#how-it-works-now).

### Builds from older worktrees

Use [ryzen-run](../scripts/ryzen-run) from the source checkout. It reads runner files from the local `origin/main` ref into a temporary directory, keeps the checkout identity and syncs the selected source including uncommitted changes. Refresh the ref before testing a historical branch. For any checkout from before the Jivat rename, run the launcher from Git as shown below. It selects the last controller on main that supports the old source layout. A leftover build directory does not determine the layout.

```sh
git fetch origin main
git show origin/main:scripts/ryzen-run | bash -s -- island /tmp/island-acceptance
git show origin/main:scripts/ryzen-run | bash -s -- windows-build Gothic2Notr --benchmark
git show origin/main:scripts/ryzen-run | bash -s -- perf market
```

The same launcher accepts `e2e`, `bench SCENARIO OUT` and `pytest` with the usual Linux runner arguments. Windows sync uses the controller's PowerShell files. Linux installs the matching build helper in the remote job snapshot under the worktree lock. A missing helper fails the job. The launcher leaves the source checkout and existing sessions alone. It cannot intercept a historical script executed directly or a manual CMake command. The source revision must support the requested target and toolchain.

### Windows runner

The Windows runner should reuse builds across branches without mixing their outputs. The baseline was 26 worktrees with about 92 GiB of island builds alone. Run `RYZEN_HOST=ryzen-win scripts/island.sh <empty-output-directory>` from the controller. Paths below are relative to `RYZEN_WIN_ROOT` (default `D:\gothic-ai`).

- [ryzen_win.py](../scripts/ryzen_win.py) locks the worktree, then tries `island-pool\slot-1` and `slot-2` in order of preference. A matching source path and CMake options come first, followed by an empty slot and finally a different configuration. A slot directory without the runner marker comes last and is still refused. Local and remote builds recheck the selected tree under the slot lock. Both busy returns 75. A heartbeat releases abandoned locks after 45 seconds. Each remote build and game also holds exclusive handles on its slot and worktree. If the controller disconnects, the surviving phase still blocks slot reuse and worktree cleanup. The queue cancels a build or an island run when its client disappears. Keep one game on the shared display at a time.
- PowerShell scripts too long for the Windows command line travel on stdin. Under Windows OpenSSH a .NET console read that starts before a byte arrives never returns, so both the script reader and the lock heartbeat read only what `PeekNamedPipe` reports. The script reader stops at the announced length. If input ends early or pauses for 45 seconds, it exits with 76 and the command fails with the received byte count.
- `scripts/ryzen-run windows-build TARGET` builds an executable or executes a `check-*` target under the same locks. The build is a `quick` job `build-<target>` of the [shared client queue](compute.md#shared-client-queue) with 12 threads, 10 GiB and a limit of two hours. The source sync before it runs outside the queue. `RYZEN_LOCK_WAIT` limits the wait, 900 seconds by default. Exit codes are 0, 1 for a failed build, 75 when a slot, the worktree or the queue stays busy, and 76 when the runner is unavailable or the queue job is cancelled or times out. Start it outside queue jobs. Inside one it returns 76 at once, because it would wait for its own reservation. The slot stays locked during the wait, so two waiting builds stop a queued [build-engine.ps1](../scripts/build-engine.ps1) with `both build slots are busy`. Build before a `quiet` job, not inside it. Checkouts from before the Jivat rename use an older controller that does not queue. Use `--benchmark` for frame and cadence profiling. Executables, DLLs and the game's converter go to a unique `e2e\<worktree>\runtime\<run>`. Keep that path for comparisons and release it with worktree cleanup after the last consumer exits. Never launch a detached experiment from a mutable slot.
- [build-engine.ps1](../scripts/build-engine.ps1) uses the same slots for the full engine, platform link checks, island and storygraph when the Ryzen root exists. It publishes binaries to the usual installation paths. The prepared Forest benchmark carries the helper from the controller. [run_perf_1440p.ps1](../scripts/windows/run_perf_1440p.ps1) builds a profiled game into a temporary runtime when `-ExePath` is omitted under the runner root. Pass `-ExePath` for an existing comparison binary. Other Windows machines without the root keep standalone builds.
- Each slot has a stable `source` and Ninja `build`. Sync compares actual SHA-256 hashes, including after interrupted uploads. Changed files get the Windows clock. A different source path, build type, profiling mode or injected CMake project starts a fresh build in the leased slot. Outputs above 16 GiB are recycled on next use. The [storage helper](../scripts/windows/ryzen-storage.ps1) requires a runner marker and refuses protected directories, reparse points and `.keep`. The admission thresholds are 20 GiB free on the work drive and 4 GiB on the system drive. These checks do not reserve space against other tasks.
- [island-remote.ps1](../scripts/windows/island-remote.ps1) installs a checksum-pinned [sccache](https://github.com/mozilla/sccache/blob/main/README.md#usage) in the pool on first use. Each slot owns a [10 GiB disk cache](https://github.com/mozilla/sccache/blob/v0.22.0/docs/Local.md) under its own slot directory, alongside the build tree. MSVC uses embedded debug info and no precompiled headers to keep Jolt cacheable. The C and C++ launchers are mandatory. Missing or invalid sccache stops the build. The Linux cache switch has no effect on Windows. Targets with an MSVC archive extraction check use [`/INCREMENTAL:NO`](https://learn.microsoft.com/en-us/cpp/build/reference/incremental-link-incrementally?view=msvc-170) because incremental links can omit `Loaded` records in `/VERBOSE`. Ninja still recompiles only changed inputs.
- The standalone island never uses game data. For [run_perf_1440p.ps1](../scripts/windows/run_perf_1440p.ps1), omit `-BaseDir` to run the sibling `content-convert.exe resolve` against `-GothicDir`. The engine's BaseStore validates fingerprints, protects active bases with `.use` and retains two previous versions in the separate `base-cache`. When the current pointer belongs to another build, the converter checks cached native catalogs against the importer format, catalog version and installation inputs, including loose files. An explicit `-BaseDir` keeps the supplied base.
- Island output stays under `e2e\<worktree>\island\<run>` until download. The controller archives the raw output to `GOTHIC_NAS_ROOT/archive/ryzen-win/island/<worktree>/<run>` (default NAS root on macOS is `/Volumes/shared/gothic-ai`). It adds the acceptance verdict to the local report. Performance downloads participate only for newly created `<task>\runs\<batch>\<run>` directories with a matching run ID and output path. Their archive uses `perf/<task>/runs/<batch>/<run>/<id>`. The controller compares every file on NAS and rechecks the Windows copy by SHA-256 before removing it. A missing mount, changed file or failed copy leaves the output on Windows. Temporary frames, data and home can be discarded after a completed island run. Interrupted runs and legacy worktrees require separate review.
- Check storage with `RYZEN_HOST=ryzen-win scripts/ryzen.sh du`. Worktree `clean` excludes the shared pool and base. Verify with `scripts/tests/test_ryzen_win.py`, `scripts/tests/test_engine_layer_guard.py`, a [header-only change](#header-dependencies-in-the-windows-slots) and two island runs under different worktree names. Expect the same slot when free, both link checks after a source timestamp change, a distinct run directory and a verified archive before output removal.

#### Header dependencies in the Windows slots

A change to a header must rebuild every file that includes it. Ninja learns the headers from the `/showIncludes` lines of `cl.exe` and recognizes them by the prefix CMake recorded at configure time. Until 2026-12-23 the slots recorded no headers at all. `cl.exe` picks its message language from its console, so CMake saw the English prefix in the UTF-8 SSH console, while the sccache server has no console and compiled with Russian messages. Header-only changes left old objects behind.

`Get-RunnerCompilerCache` in [ryzen-storage.ps1](../scripts/windows/ryzen-storage.ps1) configures every pooled build.

- `VSLANG=1033` gives CMake, the compiler and sccache the same English prefix. The Visual Studio English language pack must stay installed.
- `SCCACHE_DIRECT=false` makes sccache run the preprocessor before each lookup. A direct hit replays the include paths of the slot that filled the cache, so slot 2 would watch the headers of slot 1.
- `SCCACHE_SERVER_PORT` is 4228 for slot 1 and 4229 for slot 2. Closing the SSH session that started a shared server interrupted the other slot with Windows error 10054. Separate servers also require separate local stores. Older runners on ports 4226 and 4227 keep their original cache. Its contents are not migrated or removed and may occupy another 20 GiB during rollout.

`Assert-RunnerDeps` runs after every pooled build, including failed ones. It reads `ninja -t deps` and stops with exit 76 when a compiled object has no headers although the compiler reports a local one, or when a header belongs to the other slot. Some sources, such as Tempest's Metal files, include nothing on Windows. For each object without headers the check asks `cl.exe` directly, bypassing the cache. The rejected tree loses its `.runner-config` stamp and the next build starts from an empty directory. The stamp also carries a version (`deps-v1`). Trees without it are rebuilt once, under the slot lock, on their next use. Raise the version in `Get-RunnerConfigKey` whenever existing trees become unsafe to reuse.

The check covers pooled builds only. Standalone builds without the runner root run `cl.exe` in the same console as CMake and do not use sccache.

#### Windows temporary files

Managed builds, Forest builds, island jobs and managed 1440p runs redirect `TEMP`, `TMP` and `TMPDIR` to a unique `scratch\job-<id>` under the runner root. The island game still uses its isolated home. The scripts restore the calling environment on exit. They leave the Windows user and system settings unchanged. For a synchronous experiment in PowerShell, use the same helper and keep results outside the temporary directory.

```powershell
. .\scripts\windows\ryzen-storage.ps1
$root = Get-RunnerRoot
Remove-ExpiredRunnerTemp $root -WhatIf
$job = Open-RunnerTemp $root
try {
    # Run the experiment here and wait for its child processes.
    Write-Output $env:TEMP
} finally {
    Close-RunnerTemp $job
}
```

At job admission the runner checks for scratch directories closed at least 48 hours ago. Only the owner writes the completion marker, using an exclusive handle. The cleaner skips incomplete markers, recent changes, open files, process references, a possibly inherited sccache environment, reparse points and `.keep`. To retain a job, put `.keep` inside it. The preview command above runs by itself without starting a job. User temporary directories, old builds, archives, published runtimes and shared caches are never candidates. Review legacy experiments with their owners before removal. `RYZEN_HOST=ryzen-win scripts/ryzen.sh du` reports both drives and scratch usage.

### Linux runner

[ryzen-build.sh](../scripts/ryzen-build.sh) leases one of `~/gothic-ai/.build-pool/slot-{1,2}` during configure, compilation and publication. The hidden pool is protected by the existing janitor rules. A matching tree takes priority over an empty one, then an incompatible tree. Configuration is checked again after locking. Nonblocking file locks survive in child processes. A busy pool returns 75 and never falls back to private compilation. Each slot contains an engine build and a separate standalone storygraph build. An incompatible source path or option list, or more than 16 GiB in a tree, requires a fresh tree. Only marked slots can be recycled. Protected files, symlinks or `.keep` prevent recycling.

The island, engine, storygraph, performance, personal play, capture, body and navigation jobs use this helper. Existing engine and storygraph cache hits skip compilation. A task keeps independent runtime files, required evidence and results. Its `build` or `build-perf` output directory can still exist without a Ninja tree. A queued game never depends on the slot remaining available. Keep the shared [ccache configuration](ryzen-queue.md) for all variants.

For a new contract job, use both calls in the same shell inside `gq` after setting up the toolchain. The destination below belongs to this task. Repeat with a different destination for independent comparisons.

```bash
source "$source/scripts/ryzen-build.sh"
ryzen_cmake -S "$source/Jivat" -B "$task/runtime" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo "${RYZEN_CMAKE_FLAGS[@]}"
ryzen_cmake --build "$task/runtime" --target check-navmesh --parallel 3
```

Check slot contention, reuse, isolation and protected files with `scripts/tests/test_ryzen_build.py`. Verify engine cache hits and publication with `scripts/tests/test_ryzen.py`. Worktree cleanup and `clean-cache` leave the pool in place. Standalone release packaging and third-party toolchain builds are outside the test runner.

After successfully receiving e2e and bench logs, the script deletes the deleted `runs/<RUN>` and `inputs/<RUN>`, including the failed runs. If the logs cannot be collected, both directories are saved and a warning is printed. After pytest, it is removed `inputs/<RUN>`. Before filling under the worktree lock, one line displays free space on Ryzen and the size of individual folders `~/gothic-ai/e2e/*`. After infused PR release the state of worktree through `scripts/ryzen.sh clean`.

Each `e2e`, `bench` and `pytest` call under the lock of its worktree updates `~/gothic-ai/e2e/<имя worktree>/.last-used` and shows the free space. Removal of other people’s sessions and `uv cache prune` from preparation removed: now a unified policy [cleaner](#disk-cleaner).  `scripts/ryzen.sh du` review shows the size, simple, reassemblable part, and planned action for each folder without changes on the disk.

### Checking compiler cache reuse

Use two builds of the same small C++ target in two fresh build trees with identical flags, source paths and compiler versions. Keep the two outputs separate. On Linux run a single `gq quick` job, source `scripts/ryzen-build.sh` and set `CCACHE_STATSLOG` to a fresh file in the task. On Windows use the pinned launcher from `Get-RunnerCompilerCache` and compare `--show-stats` before and after each build. Use a private cache and server for an isolated test. Never clear shared counters or stop another job's server. Confirm a compiler call and a cache hit on the second build, then run both outputs. A Ninja no-op cannot measure compiler reuse. Record wait time separately.

### Disk cleaner

The new version of custom `gothic-janitor.timer` runs [`scripts/ryzen_janitor.py`](../scripts/ryzen_janitor.py) hourly (`Persistent=true`, Linger already on). The service is operated outside `gq` with `Nice=19`, `IOSchedulingClass=idle`; the second copy immediately goes out on its own lock. The root of `~/gothic-ai` problems can be a reference to `/data/gothic-ai`; the janitor doesn't walk inside. The free bytes of the file system of tasks are separately checked and `/`.

- After **2 idleness** tasks, the reassembled directories are deleted and the rest of the data is transferred with reconciliation SHA-256.  `e2e/<сессия>/` and `codex-check/<задача>/` are considered to be simple in session. The most recent change in the folder and its contents is taken into account, including `.last-used`; the old label does not hide the latest data.
- Reassembled is determined by a clear list of names in the code: `build*`, assemblies of utilities like `storygraph-build`, `.venv`/`venv`, `uv` caches, hot training caches and service caches Python. Bypass recursive: this includes `e2e/<сессия>/build`, `e2e/<сессия>/storygraph-build` and `codex-check/<задача>/build`. It is deleted before transfer and not copied to NAS. Total `engine-cache` is also reassembled.
- **Emergency mode:** if the file system tasks or `/` is less than **60 GiB**, the cleaner immediately takes candidates with **12 hourly** downtime, from the oldest ones. After each action, the place is checked again; the pass ends when **100 GiB** is running out on a missing file system or when candidates are exhausted. Folders on another disk do not count towards releasing the desired file system.
- **Protection:** `.keep` in the task/session, including in the attached folder, saves it entirely.  `.keep` search does not go down to the directories `.venv`, `venv`, `site-packages`, `dist-packages` and `node_modules`: The markers inside them do not protect the task/session. `.keep` parents also protect their parents. Do not touch `body*`, `nav-probe`, `bin`, `lib`, `game`, `game-settings`, `play`, `gq`, `queue`, other hidden root directories and /glob names from the `~/gothic-ai/.janitor-keep`. Inside `body*` and `nav-probe`, nothing is removed or portable, including emergency mode. Any folder with cwd, an open or executable live process file (`/proc/*/cwd`, `/proc/*/fd`, `/proc/*/exe`), or a link from a pending, start-up, or running `gq` application is omitted, including e2e. Cleaner takes neighboring e2e-lock with non-blocking flock and saves lock file.
-  `nas_archive.move` copies the remainder of a task or session to a new path under `/mnt/shared/gothic-ai/archive/` and deletes locally only after reconciliation. Existing appointment is not overwritten; allowed to repeat your own unfinished attempt with the marker, including after the date change. Simple and occupancy are checked before removal and during transfer. The intrinsic changes in mtime are stored in `~/gothic-ai/.janitor/attempts.json` and ignored only when the exact match is correct; new activity protects the task.
- Total `~/.cache/uv` is removed after the same downtime unless the `.keep` is occupied and protected at the root of the cache or its parents;  `.keep` attachments in uv cache do not protect. No previous weekly `uv cache clean` cleanups are available.
-  **`~/.cache/gothic-ai/base`** retains `current` and its pointer prints, `.use` prints and two of the most recent prints. `.use` —  flock file: the game holds shared lock, so having an unoccupied file does not mean using the game. Removal takes a shared cache lock and exclusive `.use`. The remaining prints are deleted after **2 days** downtime if a copy is available in the `/mnt/shared/gothic-ai/base`; the emergency period does not reduce this.

Without CIFS-mount NAS transfers are skipped, removal of reassembled continues. If the folder error continues, the final code is non-zero. Disappeared child records are skipped in counting; the disappearance of the folder itself or the task resumed during copying is considered a skip. Every action writes a path, bytes, and rule. The final row in the unit and `~/gothic-ai/.janitor/last.json` logs contain the deletion and transfer volumes, the number of folders and the reasons for the omissions. `run` displays the last summary and in case of service error, saving the non-zero code.

```sh
scripts/ryzen.sh du
scripts/ryzen-janitor.sh run --dry-run
scripts/ryzen-janitor.sh status
# Only after the user approves the plan:
scripts/ryzen-janitor.sh install
scripts/ryzen-janitor.sh run
scripts/ryzen-janitor.sh uninstall
```

`du` displays the "table folder - size - simple - reassembled - action". `run --dry-run` prints actions, rules and bytes without deletion and transfer. Both commands transfer the current worktree code to the temporary Ryzen folder, perform only a review, and delete their temporary copy; the installed service is not launched or updated. New versions of janitor and `gq` await user permission to "set".

`install` atomically replaces `ryzen_janitor.py` and a separate copy of `nas_archive.py` under the name `ryzen_janitor_archive.py` in `~/gothic-ai/lib/`, sets custom `.service`/`.timer` and includes a timer without `sudo`. `uninstall` stops the service and timer and only deletes their files; total `lib/nas_archive.py` does not change. `run` uses an installed service. The checks on the affected rules are in `scripts/tests/test_ryzen_janitor.py`Checks for two queue discs - in `scripts/tests/test_gq.py`, wrappers in `scripts/tests/test_ryzen.py`.

If rights are mistaken, the cleaner and the archiver delete their directories without the right to record, returning the owner the right to write (and perform for directories) on the parent and the deleted path; symbolic links are not denoted and their rights are not changed, other people's records are not touched.

There is no separate recovery when forced to stop inside `rmtree`: a partial cleanup can update mtime and delay the 2 transfer of the day; after closing the verified archive, the repeat in the same path is clearly rejected until the date change.

### Transfer of results to NAS

The completed phase is transferred from `~/gothic-ai/<путь>` to `/mnt/shared/gothic-ai/<тот же путь>`. This makes [`scripts/nas_archive.py`](../scripts/nas_archive.py) available as CLI and the `move(src, keep_local=False, dry_run=False)` library function returning the number of bytes:

```sh
# On Ryzen, from a project checkout:
python3 scripts/nas_archive.py move "$HOME/gothic-ai/my-task/results" --dry-run
python3 scripts/nas_archive.py move "$HOME/gothic-ai/my-task/results" --keep-local
python3 scripts/nas_archive.py move "$HOME/gothic-ai/my-task/results"
# From Mac through the queue; DIR is an absolute path on Ryzen:
scripts/gq submit --class batch --threads 4 --mem 4G --max 30m --name phase \
  --archive /home/USER/gothic-ai/my-task/results -- python3 /absolute/path/to/phase.py
```

The roots of Ryzen are given by `GOTHIC_LOCAL_ROOT` and `GOTHIC_NAS_ROOT`; SSH-the slate does not transmit these variables to Mac. Source outside the local root or the root itself is deflected. For `gq run` and `gq submit` `--archive DIR` is repeated for multiple folders and checked when submitted; the folder can be created by the team itself. `gq_job` transfers these arguments to `submit`. After completing a command with any `ExecStopPost` code of its application, it transfers each folder, writes the outcome and bytes to the application log and `gq logs`. Error gives warning and saves command code. During the transfer, the completion handler extends the wait systemd; the team limit and its 60-second stoppage time are maintained. Cancelled application does not carry anything. If completion is restored `reconcile`Transfer is not required: in the journal and `gq logs` recorded `skipped after recovery; local data kept (0 bytes)`event `archive` receiver `outcome="skipped"`. Local folder remains for future janitor. Without the option, the queue behavior is the same. Future `scripts/gq install` installation delivers transfer library; this PR does not update the queue.

Before copying, the module addresses NAS to raise autofs, then checks the `cifs` record for the root or ancestor in `/proc/mounts`: one existing directory is not enough. For sealed checks only, `GOTHIC_NAS_MOUNTS` specifies a different mountain file. Copy – rsync `--no-links` without `pytest-*` files and directories at any depth. Link paths and their goals are stored in root `.symlinks.tsv` and displayed; the original file with this name is rejected so as not to erase the data. The execution bit is not saved on CIFS.

After the copy, each ordinary file is checked by SHA-256. The source is removed only after a complete match; if the mountain error, lack of space, copy failure or reconciliation it is saved, the team returns the non-zero code with one line of cause. Rsync works without `--checksum`: for reliable repetition with the same size and mtime `--ignore-times` overwrites files without first reading NAS. Repeated `move` completes the transfer to the same folder without duplication; result is reconfirmed SHA-256. `--keep-local` copy and verify without deletion, `--dry-run` outputs paths and bytes without copying. For the cleaner, `move` takes `destination_relative` and `attempt_id` (CLI: `--destination-relative archive/<задача>-<YYYYMMDD> --attempt-id <id>`): the path is given relative to the root NAS, the absolute path and `..` are deflected. The new appointment is created exclusively; existing is accepted only with the marker of the unfinished attempt, the same source and id. After reconciliation, the marker is removed before local removal so that the interrupted cleanup does not allow re-recording to the verified archive. Appointment without a suitable marker is rejected; this attempt is reset, allowing you to select a new path with the current date on the next launch. Before re-copying from the destination with the marker of this attempt, records that are absent in the source image are deleted; the attempt marker is saved, and the root `.symlinks.tsv` is saved until overwritten only if there are links in the source; unlinked old table is removed. In this mode, all remaining files are copied and verified;  `pytest-*` exception applies only to the previous mode without a new appointment. Excluded `pytest-*` deleted with the original folder after the successful transfer of the remaining data. While the phase is writing the results, it cannot be archived; builds, `.venv` and `uv` cache remain local.

Checks isolated by time roots and fake Mount file: `scripts/tests/test_nas_archive.py`, `test_gq.py`, `test_gq_job.py`. The live Smook uses a separate random folder and a temporary copy of the module on Ryzen, after checking deletes its data from the data NAS.
