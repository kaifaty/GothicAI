# Compute resources, hosts and job queue

 `gq` queue adopted by 17 October 2026. By user decision 2026-11-03 P30 is switched off by default until full retraining;  `--neural-body` experiments include the previous path in the engine; TCP-service stopped and turned off 2026-10-28;  `service` mode is lifted manually for experiments and comparison. The line is set for Ryzen; `ryzen.sh` and `bench.sh` translated to `quick`.  `body-*`, `nav-*` and PPO are also translated: lockstep collection and training – `batch`, realtime and speed measurements – `quiet`, short pytest phases — `quick`. On hosts without `gq` remains the former lock.

## How it works now

### Shared client queue

Queue configuration lives outside the checkout in `~/.config/gothic-ai/gq.json` (on Windows, under the user profile). A controller reads only `hosts`. A runner reads its own entry under `profiles`. A computer serving both roles can have both keys. There is no built-in SSH inventory. Without routes, automatic dispatch reports a configuration error before probing anything. Local game development does not require the queue.

Example controller file with fictional SSH aliases. Include only the roles you use.

```json
{
  "hosts": {
    "dev-ubuntu": {"machine": "shared", "ssh": ["lab-lan", "lab-vpn"]},
    "ryzen": {"machine": "desktop", "ssh": ["desk-linux"]},
    "ryzen-win": {"machine": "desktop", "ssh": ["desk-windows"], "python": "python"}
  }
}
```

The keys are stable role identifiers for existing commands and tickets. They select shared Linux, dedicated Linux and Windows respectively. Give dual-boot systems the same machine ID. If both respond, dispatch stops. Different machines need distinct IDs. The first responding alias wins. Role order breaks load ties. The optional Windows Python executable must be available to non-interactive SSH. `DEV_UBUNTU_HOST` can pin a configured alias.

Example runner file. Keep only the relevant profile on each system and choose limits for that host. Memory values use binary units. Linux CPU sets must be available to the systemd user manager. Size the profile for a cold build or lower `RYZEN_JOBS` to fit its thread budget.

```json
{
  "profiles": {
    "dev-ubuntu": {"cpus": "0-5", "threads": 6, "mem": "10G", "min_disk": "8G",
                   "display": 0, "quiet": false, "gpu_reserve": "2G", "offscreen_fps": 10},
    "ryzen": {"cpus": "2-13", "threads": 12, "mem": "16G", "min_disk": "8G",
              "display": 2, "display_columns": [[0], [1]], "quiet": true, "gpu_mem": "6G"},
    "ryzen-win": {"threads": 8, "mem": "16G", "min_disk": "8G",
                  "display": 1, "quiet": true, "gpu_mem": "6G"}
  }
}
```

Before upgrading, provision the runner file first. On Linux, run `scripts/gq install ROLE` from the controller. It validates the profile and preserves the private file. On Windows, keep `gq.py` and `winproc.py` together under `~/gothic-ai/bin`. Use `py -3 scripts/gq --local status` in a Windows checkout. Upgrade old checkouts before relying on changed limits. Drain jobs before changing the display layout or reducing capacity. Each new queue invocation reads the file. The controller probes current limits on each scheduling pass. Verify the reported `limits` with `scripts/gq status`.

On POSIX clients, `status`, `run` and `bench` default to `--host auto`. Other subcommands default to the configured dedicated Linux route. Use `scripts/gq resolve ROLE` for its primary SSH alias. With an additional alias argument, the command checks membership by exit status. Explicit Linux SSH targets are also supported for direct commands.

```bash
scripts/gq status
scripts/gq run --class batch --threads 1 --mem 256M --max 20s --name smoke -- python3 -c 'import platform; print(platform.system())'
WORLD=NEWWORLD.ZEN scripts/bench.sh smoke .bench-out/smoke
```

Automatic bench uploads to dev-ubuntu require the canonical GitHub origin and a baseline from origin/main or a branch pushed locally to that origin. Additional commits must appear as local commits in the worktree reflog. Fetched PRs, forks and checkouts without that evidence cannot use dev-ubuntu automatically. This check prevents accidental routing. It cannot authenticate local edits or protect against an untrusted launcher. Review inputs before running any scripts. Only pin a trusted checkout explicitly.

Each foreground client holds one file lock in `~/.local/share/gothic-ai/dispatch`. Separate terminals can enqueue concurrently. The dispatcher drops abandoned tickets, probes configured machines in parallel and compares CPU and RAM load, disk and GPU reservations. Earlier compatible requests take precedence. The host checks admission under its own queue lock. A failed or disconnected command is never replayed on another machine. Busy waits expire with code 75. No compatible online runner returns 76.

- Use `run` for commands already installed on eligible hosts. Bare commands must be portable. The client maps `python3` on Windows. POSIX shell commands and absolute POSIX paths require Linux. Windows executables require Windows. Raw GPU and display commands stay on Ryzen.
- Use `bench` for Linux game scenarios with the existing upload and result collection. On dev-ubuntu graphics checks use Vulkan offscreen at 640×480 with the shared runner’s `profiles.dev-ubuntu.offscreen_fps` limit. Install the updated queue before adding the field. Set a positive integer up to 1000. Without it, the shared runner remains available for headless work only. New jobs pick up changes without a service restart. Explicit `TEMPEST_OFFSCREEN_FPS` requests require Ryzen. Ryzen retains its normal graphics settings. Window, archive, custom resolution and timing requests require Ryzen. Use separate worktrees and output directories. Windows cannot run this Bash adapter. Model monitoring and limitations are in [the runner guide](ryzen.md#how-it-works-now).
- For performance, submit one `run --class quiet` command containing the entire measurement series, with both variants prepared beforehand. The native Ryzen queue drains, then reserves quiet and every display slot for the command lifetime. This excludes interactive windows too. Other pooled CPU jobs can use dev-ubuntu. The reservation covers participating queue clients only. Existing Linux `scripts/perf.sh` uses its own native quiet reservation.
- This is a shared foreground queue for one Mac account. Keep clients open. Detached submission, interactive play, archives and cancellation by ID use named queues. Use Ctrl-C to stop your pooled client. Old Windows clients must be updated before they participate.

 dev-ubuntu with 1 November 2026 rolled out HTTP emblem service NPC [`gothic-embed`](../embed-service/README.md): FRIDA (`ai-forever/FRIDA`), port 47837, about 1,9 GB of video memory in the bf16. Measured during deployment, total occupied video memory increased from 13,4 to 15,3 GB;  Mac via Tailscale takes 25 ms over p50. Custom systemd unit is tied to cores 2–11; installation - `scripts/deploy-gpu.sh embed`, disconnection — `systemctl --user disable --now gothic-embed`. The contract and queue are also checked by a fake encoder without a model.

 [`gothic-laughter`](../laughter-service/README.md) Laughter Detector Moved to Separate GPU Service for dev-ubuntu  by the user 2026-11-03: Zencastr on ONNX Runtime CUDA, HTTP :47838, cores 2–11. Installation - `scripts/deploy-gpu.sh laughter`, address - `GOTHIC_LAUGHTER_URL`, disconnection — `systemctl --user disable --now gothic-laughter`. `asr-service` he stays in the machine with the game and transmits the sound windows to the HTTP; `--no-laughter` shutdown. Loading and heating are performed until ready `/health`; the contract is checked by a fake session without ORT. Deployed 2026-11-03: about 0,7 GB of video memory window 4 with GPU — 3,6 ms  Mac via Tailscale — 16 ms over median; the processor is almost not busy.

Engine builds on Ryzen use the common [`scripts/ryzen-build.sh`](../scripts/ryzen-build.sh): `RelWithDebInfo` with `-O2 -g1 -DNDEBUG` for C and C++, only running goals and their dependencies; test targets are maintained. `-O2` this is due to false `-Werror=stringop-overflow`  GCC `-O3`; Mac retain `-g`. Exception: `body-baseline-remote.sh`: its reference identity contains the former `-O2 -g -DNDEBUG`. Measurement 31 october 2026 one-on-one worktree, GCC 15.2, 12 streams via `gq quiet`: build all default goals with full `-g`  `Gothic2Notr` with `-g1` took 6,755 → 0,840 GiB on disk (−87,6%), complete assembly – 240,81 → 153,96 s, reassembly after changing `game/main.cpp` — 8,46 → 4,22 s `addr2line` saved the function name and file: line; [measurement](ryzen.md#how-it-works-now).

On Mac, the engine is compiled via a common worktree ccache ([`CompilerCache.cmake`](../OpenGothic/cmake/CompilerCache.cmake), you need `brew install ccache`; switcher `-DOPENGOTHIC_CCACHE=OFF`). Statistics — `ccache -s`. [Measurement and limitations](../reports/compute/2026-11-05-ccache/README.md).

Large models that run while playing live on dev-ubuntu (user decision from 27 October 2026). Small network P30 enters the engine, but by default turned off until full retraining (2026-11-03 solution): fights lead to a new game native `FightAlgo`. For `--neural-body` experiments, it includes computation on CPU, including on the Mac. Weights are a separate `~/.local/share/gothic-ai/body/nets/p30.bodynet`, another path is given by `OPENGOTHIC_BODY_NET` or launcher setting `llm.body_net`. When `--neural-body` is enabled, the server selects `--body-policy engine` (`GOTHIC_BODY_POLICY`) over `hello.body_net`; `--neural-body --body-policy service --body-url tcp://host:47835` it clearly returns the TCP path. The launcher doesn't transmit `--neural-body`;  `llm.body_policy` only works when the server is running with this flag. If the network is not loaded, the specified URL serves as a backup, without URL remains native AI. `--no-neural-body` shut off. The goal is for a player with a 16 GB graphics card to run everything on one computer.  GPU is powered by Strands Decider (~4,7 GB) Gemma 4 12B (~9,3 GB three slots) and FRIDA (~1,9 GB); laughter detector `gothic-laughter` (~0,7 GB); face by sound `gothic-a2f` (Audio2Face-3D, peak 1,66 GB, [README](../a2f-service/README.md)). When deploying the 3 laughter detector in November 2026, busy video memory grew from 15,5 to 16,2 GB from 24,  `gothic-a2f` 12 November: 17,6 GiB. Voxtral stopped from 23 October, VoxCPM2 from 27 October: speech recognizes and voices Inworld. Service for battle policy P30 (`gothic-body`) on dev-ubuntu stopped and off 2026-10-28 by the user.  `service` mode is only needed for experiments and comparison, the service is run manually; when it starts, it counts on CPU, on the cores 0–1 (drop-in [`live-cores.conf`](../body-service/deploy/live-cores.conf)). `gothic-gemma` and `gothic-decider` is tied to the cores 2–11 ([`off-live-cores.conf`](../body-service/deploy/off-live-cores.conf)); both files put `install.sh --live-cores`. Forgejo CI lives in system.slice and since 27 October is tied to the cores 2–11 (`sudo systemctl set-property … AllowedCPUs=2-11`); docker-build triggers through `docker.service` are not tied. Measured on the machine itself: p95 about 5 ms and p99 12–19 ms, including under the CI assembly on all its ten cores; obsolete 0,01–0,04 %. From downloaded Mac p99 52 ms ([report](../reports/npc-body/2026-10-27-p30-dev-ubuntu/README.md)).  Ryzen has no more permanent services, `gq` still keeps `0,1,16,17` streams free.

On Windows, `py -3 scripts/gq status` uses the local `ryzen-win` queue shared by all checkouts. The optional `--local` makes this explicit. Only the waiting Windows process for a `run` request may launch its worker. Other clients stop at an eligible foreign request to preserve order. This prevents a closing SSH session from taking the next worker down with it. New Windows `run` jobs enter the queue with `retry_pending` set until their own client reserves them. This preserves queue visibility while older clients defer admission. Use the updated launcher for every new request. The protection does not apply to requests submitted by old versions or to detached `submit` jobs. Each job runs in a Windows Job Object so a timeout or cancellation stops its process tree. The profile admits one display job at a time. Memory and thread counts guide scheduling. SSH forwarding, `--cpu-quota` and `--archive` require Linux. See [queue tests](map/tests.md) and [Windows vanilla_line](ryzen-runs.md#windows-vanilla_line).

The hard Ryzen tests are going through `gq`.  `ryzen` profile gives 28 streams, 20 GB RAM, 10 GB VRAM and three window slots in two screen columns  0 column – 0 and 2 slots, 1 column – slot 1. `--display --display-shared` it takes up one free 0–2 slot, and with `--display-column`, it takes up a whole free column; `GQ_DISPLAY_SLOT` receives a slot or column number, `status` shows occupied slots (`слот=0,2`). `--display-layout TAG` — the customer window layout label: common applications with different labels do not go together, the absence of a label is the former grid of old customers; `--display-column` tagged. Old `--display` without `--display-shared` and explicit `--display-exclusive` occupy all slots (`окно=все`): current and earlier games are ending, new ones are waiting for an exclusive bid. This is compatible with worktree, which does not yet know how to share ports. In other profiles without explicit settings, the window capacity is one slot, there are no columns, and `--display-column` is deflected when served.  `quiet` priority and other class rules remain.

The `dev-ubuntu` profile accepts headless lockstep and [Vulkan offscreen checks](ryzen.md#how-it-works-now). It shares the runner's CPU and memory budgets across `quick` and `batch`, with no display or `quiet`. Each unit receives a CPU quota based on requested threads. Admission checks free VRAM and active reservations. The offscreen monitor yields to model activity after admission. [Admission rules](#dev-ubuntu-and-mac).

For a dev-ubuntu GPU batch without archiving, `scripts/gq.py` retries only when `scripts/bench.sh` marks the current attempt as preempted and exits with 75. Other failures, including an unmarked 75, remain final. The job keeps its ID and releases its runner resources. After 15 seconds and the previous systemd unit unloading, it competes for admission again. The whole game command restarts. The standard launcher keeps the worktree lock, isolates partial output under the run's inputs and collects the last attempt.

The retry deadline is the original game job submission time plus `--wait-max` (120 seconds if omitted, including detached submissions). This includes queue time and interrupted attempts. It never resets and does not kill a running game. If another attempt cannot fit the pause or the deadline passes while queued, the caller gets 75. Use `--wait-max 0` for one immediate attempt. Let existing waiters and pumps finish before upgrading the runner. Both the updated runner and bench scripts are required. Check the deferred event in the queue journal and the GPU guard tests in `scripts/tests/test_gq.py` and `scripts/tests/test_ryzen.py`.

Personal game of the user from `~/gothic-ai/play/` is served with explicit `--interactive`: only `quick --display-exclusive` on Ryzen, maximum 6 hours. It takes precedence over waiting windows, waits only for games already running, and does not wait for background `batch`, training, or `quiet` without a window;  RAM/VRAM aggregate ads and the old lock do not block this mode. Own `MemoryMax` is saved, free space check is also. The game and its `CPUWeight=1000` services, binding remains on the application cores, outside the application `0,1,16,17`. While the interactive application is waiting or working, the next games are waiting for you. Regular applications without a flag use the old rules. [User Launch and Session Resources](launcher.md#ryzen-linux).

 `~/gothic-ai/play` personal installation can be upgraded without Mac. Before the first turn on, you need one manual `scripts/ryzen-play.sh update` with Mac to appear in the installation `__auto`; `autoupdate install` checks support and refuses the old script with this hint. `scripts/ryzen-play.sh autoupdate install` with Mac atomically puts into `~/.config/systemd/user/` and includes `gothic-play-update.service` and `gothic-play-update.timer`. The timer checks `main` once in 15 minutes (`OnCalendar`, `Persistent=true`); the service executes the code of the installation itself — `~/gothic-ai/play/scripts/ryzen-play.sh __auto`.

`~/gothic-ai/play.built` stores JSON with `good`, the last successfully assembled commit, and `built` with the finished assembly commit, or `null`, if the assembly is not completed. Without this file, both values are considered equal `HEAD`. A separate `~/gothic-ai/play.failed` contains only a hash of a failed commit. Both files are written atomically only under the common `play.install.lock`. Before any manual or automatic assembly, `built` becomes `null` with a save `good`; after 0 or 3, both fields receive a collected commit.

After `git fetch`, the service only reads the links and these two files. Purpose `origin/main`if this commission is recorded in `play.failed`target — `good`.  `up_to_date` condition - only `built == HEAD == target`; otherwise, one `gq quick` application is submitted with the resources of the previous `build_command`: 12 streams, 12 GB, up to 30 minutes. While the application is pending, checkout is unchanged and the update does not hold `play.install.lock`: launcher and game remain available. Systemd does not re-start active `oneshot`, so the next tick does not create a parallel update either while waiting for the queue or during assembly.

After admission, internal action `__auto_build` non-blocking takes common with launcher and manual `update` castle `~/gothic-ai/play.install.lock`Open launcher, game or other installation `busy` and successful exit before the next inspection. The `main`,  `origin` expected, checkout, `gq` with `--interactive` and `uv`, then re-read links and build files and determine the purpose. If assembly is needed, `git reset --hard` is executed on the target commit and `prepare` steps, without attachment `gq`. Successful assembly of the new version cleanses `play.failed` and gives `updated`. If a target other than `good` fails, the hash is written to `play.failed`, then `good` is returned and reassembled in the same application. Successful rollback gives `build_failed_rolled_back` and non-zero code; if `good` is not assembled, `error` and `built: null` remain, so the next tick will repeat its build. So cancellation, timeout or unsuccessful rollback do not make a discrete build relevant. The lock is held only for the duration of these checks, updates and builds.  3 code means a previous backup run through the terminal if the window assembly fails;  `gothic-ai.desktop` is updated in the same way as manually `update`. Auto Update saves `play-content`, `play-content.incoming` and `~/.config/gothic-ai/settings.toml`; it is only carried by manual `scripts/ryzen-play.sh update` with Mac.

`scripts/ryzen-play.sh autoupdate status` the timer, `HEAD` setup, `origin/main` and latest result. Time, old and new commits and the result of each run (`updated`, `up_to_date`, `busy`, `build_failed_rolled_back` or error) are recorded in `~/gothic-ai/play-update.json` and service log. This JSON is just a summary: it does not affect update decisions and can be overwritten with a `busy` result or error;  `install` and `update` manuals do not read or write it. Disabling the timer and removing both units — `scripts/ryzen-play.sh autoupdate uninstall`; the already running assembly or rollback is safely completed, the team does not interrupt it. Journal on Ryzen — `journalctl --user -u gothic-play-update.service`. Checking without SSH and the present build: `python3 -m unittest scripts/tests/test_ryzen_play.py`. The Ryzen timer is set separately after the review.

The open launcher holds the lock, so each timer launch gives a `busy`. The window shows this: the kernel reads `scripts/ryzen-play.sh __status` (read only, without `fetch`, lock and write; the target is the same function as `__auto`) and displays the There "is an update" checker with a button that releases the lock and starts the same `gothic-play-update.service`, and after it is over restarts the application. [The ticker and the button](launcher.md#ryzen-linux).

`ryzen.sh` announces for the game e2e and bench with a 5 GB RAM window, for a benchmark without a window - 4 GB for a separate assembly – 10 GB (peak assemblies on `memory.peak` – up to 9,52 GiB). Two games and build fit in 20 GB; three games, the assembly waits for memory. For e2e, slot ports: `PORT=47827+100*slot`, `ASR_PORT=47829+100*slot`, `TTS_PORT=47840+100*slot`. The clear meanings of the caller are retained. The default size of the e2e window — `TEMPEST_WINDOW_SIZE=640x360`; `TEMPEST_WINDOW_POS=x,y` the 2 (`--display-layout 2` for all `ryzen.sh`): columns through 910 px under the frame of the 850×687 bench, indentation from the panel. On the screen 1920×1080 e2e in slots 0/1/2 — (100,100), (1010,100), (100,560). Bench defaults to windowless (`TEMPEST_OFFSCREEN=1`): `--class quick --threads 4 --mem 4G --gpu-mem 2G` application without `--display`, window slot it doesn't wait; up to five such benches are simultaneously used (memory limits, 5 × 4 GB). With a window (`RYZEN_BENCH_WINDOW=1`, `KEEP=1`, visible mode, `OPENGOTHIC_FPS_LOG=1`, `quiet`, `streaming-flythrough`) bench 800×600 takes a column (`--display-column`, 3 GB of video memory) and stands in (100,100) or (1010,100); exclusive: it stays with another window, `KEEP=1`, visible mode, or `RYZEN_DISPLAY_EXCLUSIVE=1` ([detail](ryzen.md#how-it-works-now)). All three slot ports are excluded from the reverse tunnel selection bench.

`scripts/ryzen.sh setup` no longer carries the installation Gothic. It reads the Canonical Path Index for Mac installation in a conventional setting `~/.cache/gothic-ai/base/current/`. Before Ryzen is checked, it calculates the sums of the current checkout formats via CMake (`BaseFormat.cmake` and `VideoFormat.cmake`) and compares the base `format_sha256` and optional video. If the pointer leads to a different format, selects a compatible part of the same setup from the Mac cache: by `archives` and `loose_files` for the base, by `sources` for the video.  Mac index is unchanged. If there is no suitable part, `setup` ends with `needs_decision` and prompts you to assemble the engine of that checkout, run the game or storygraph on Mac once, and repeat `setup`;  `game-base.json` does not change to Ryzen. Then it makes sure that the selected parts are in the Ryzen cache or storage `/mnt/shared/gothic-ai/base`; the missing parts are copied from the Mac cache to the Ryzen cache via rsync with reconciliation SHA-256. The real storage is only readable.  `~/gothic-ai/game-settings/system/` contains only `Gothic.ini` and `SystemPack.ini`,  `~/gothic-ai/game-base.json` — `base` and `videos` (empty line if no video is available). Without video, `setup` warns 'clips "will be missed'" and continues. All launches of Ryzen — e2e, benches, `ryzen.sh pytest`, `perf.sh`, capture scripts navigation runners and personal game - use `game-settings` and saved `OPENGOTHIC_BASE_FINGERPRINT`/`OPENGOTHIC_VIDEOS_FINGERPRINT`. Common [`scripts/ryzen_game.py`](../scripts/ryzen_game.py) reads prints and checks two INI before creating run folders, locks and applications `gq`; without setup, the launch is completed with `Run scripts/ryzen.sh setup first`. For the personal `game-settings` the launcher transmits a neighboring executable converter through `--converter`: by `content-convert formats` assistant, if necessary, replace outdated prints by finished parts of the same installation in engine format (cache → storage), only in the launch environment, without recording `game-base.json`; lack of compatible core base stops a launch with a prompt to publish with Mac or repeat setup, the lack of compatible video leaves the same imprint. Local `GOTHIC_DIR` remains on the Mac; remote launches are used `game-settings`. Explicit `--assets` and `OPENGOTHIC_BASE*` remain a priority. Before the e2e server and before the pytest, the runner calls the existing `storygraph <game-settings> --ou-messages` once for the regular selection and updating of the main base pointer, including the first start and change of the fingerprint. Story graph tests select the finished base just like the server; source identity is verified by base indexes. Only two OU physical byte checks require explicit `GOTHIC_INSTALL=<каталог установки>`; without it, they miss the reason. The variable is not specified on Ryzen, the Mac standard — `/Volumes/DevSSD/Dev/games/Gothic II`.  `~/gothic-ai/game` directory is no longer needed for these launches; its removal is performed separately. Personal saves, `Gothic.ini`, `play-content` and OBS game saves. Interrupted `setup` deletes its temporary copy from cache. The fingerprint selection checks the finished parts and writes a settings directory pointer for the server/TTS; if the part is not in the cache or in the storage, import from this catalog is not started. Details — [P18s](asset-migration.md#how-it-works-now).

 e2e writes to a separate `LOG_DIR`, including settings, saves, memory and tracks. `GOTHIC_AI_DATA=$state/data`  `story.json` cache is stored between runs: worktree lock does not allow simultaneous conversion, different worktree directories.  Inworld voice cache from total `$HOME` isolated by run. `e2e.sh` prints a code or a game completion signal; `gq` write `memory_peak` and `oom_kill` counter from cgroup to the completion event if available. `OPENGOTHIC_FPS_LOG=1` outputs the average FPS and the longest frame (`max_ms`) once in 10 with an existing AppCadence (build with `OPENGOTHIC_ENABLE_APP_CADENCE=ON`), without changing the pace of the game. Games on Ryzen by name do not stop: your application is canceled through the `scripts/gq cancel <id>`.  Mac saves one game at a time.

Test games on Linux sound through null backend OpenAL (`ALSOFT_DRIVERS=null`). His mixer stream doesn't ask for realtime: [`null.cpp`](../OpenGothic/lib/Tempest/Engine/thirdparty/openal-soft/alc/backends/null.cpp) 's vendor-based outfit `SetRTPriority()`. Otherwise, RTKit gave the SCHED_RR stream along with `RLIMIT_RTTIME` 200 ms, and the kernel killed the SIGKILL game as soon as one sound call back lasted longer. Signs of such a murder: the code 137/−9 in the first seconds, `oom_kill=0`, no cancellation of `gq`, and in `journalctl` seconds before that - a string `rtkit-daemon: Successfully made thread … of process <pid игры> … RT`. Discussion and trial - in the journal below, 28 October.

Before downloading the source `scripts/ryzen.sh` only updates `.last-used` of its worktree and shows the free space; other sessions and `uv` are no longer deleted. Cleaning is performed by the general cleaner according to the rules below. Overview of folders unchanged - `scripts/ryzen.sh du`: size, simple, reassembled part and action of the cleaner.

 Ryzen cold data is stored on the `/mnt/shared/gothic-ai/<задача>/` (CIFS, 3,2 TB free, ~86 MB/s record): ready-made records and datasets, measurement results, weights, archives of completed tasks (`archive/`). Mac sees the same vault as `/Volumes/shared/gothic-ai/`. There are no symbolic links and execution bits, so active assemblies, `.venv`, `uv` cache and scripts remain on the local disk in the disk `~/gothic-ai/<задача>/`. There is also a hot training cache and recording of the ongoing collection: the completed phase is transferred to the storage so that the network break does not drop the long-term run. The minimum free space `gq` (20 GB) is checked separately for the `~/gothic-ai` file system and `/`; lack of access to any delaying admission. `gq status` it shows both values, even if it's a single disc. The root of the tasks is resolved through the link, so transferring `~/gothic-ai` to `/data/gothic-ai` saves these checks. The transfer makes the common module [`scripts/nas_archive.py`](../scripts/nas_archive.py): `move SRC` copies the relative path under the same root to NAS via rsync, checks each file by SHA-256, and only after a match deletes the source. Repeated `gq run/submit --archive DIR` only triggers the transfer from `ExecStopPost` of its application after the command with any code; cancelled application does not carry anything. When restoring through `reconcile`, the transfer is skipped with a warning and `archive` event with `outcome="skipped"`; local data remains for the future cleaner. Errors save local copy, are written with the number of bytes in the journal and `gq logs`, the command code is saved. Without `--archive`, the behavior is the same. References are listed in the output and `.symlinks.tsv`, `pytest-*` are excluded. [Commands, Mount Checking and Copy Mode](ryzen-storage.md#transfer-of-results-to-nas).

New version of `gothic-janitor.timer` Custom Timer Launches [`scripts/ryzen_janitor.py`](../scripts/ryzen_janitor.py) Hourly, Including Missed Launch (`Persistent=true`); Linger allows you to work without entering. The service works outside `gq`, with `Nice=19`, `IOSchedulingClass=idle` and its own non-blocking lock. Through 2 of the day of downtime, it deletes the reassembled by explicit list of names (`build*`, utility assemblies, `.venv`/`venv`, `uv` caches, etc. hot learning caches,)including in nested directories, and the rest transfers through `nas_archive` with SHA-256 reconciliation to the new `archive/<задача>-<YYYYMMDD>/`. In `e2e/` and `codex-check/`, the unit of downtime is session; your data is also archived. If the file system task or `/` is loosely less than 60 GB, the downtime threshold becomes 12 hours: candidates go from the oldest until the shortage file system is at least 100 GB or they run out. The space on two file systems is accounted for separately.  `~/.cache/uv` cache is cleaned at the same downtime, without the previous weekly unconditional cleaning.

 `body*`, `nav-probe`, `bin`, `lib`, service directories `game`, `game-settings`, `play`, `gq`, `queue`, other hidden root folders, /glob names from `~/gothic-ai/.janitor-keep`, `.keep` tasks/sessions in any nested directory cwd, open or executable live process file (`/proc/*/cwd`, `/proc/*/fd`, `/proc/*/exe`) or a link from a pending, running, or running application `gq`. Inside `body*` and `nav-probe`, nothing is removed or portable, including emergency mode. Neighboring e2e-lock is taken non-blocking and stored. The janitor does not walk by the attached symbolic links; only the `~/gothic-ai` root itself can point to another disk. Simple and busy are checked before and during transfer. Own changes to mtime are stored in `attempts.json` between launches and are counted only when exact matching. NAS without CIFS-mount is skipped, removals of the reassembled continue. Existing archives protected from overwriting; only your own tagged unfinished attempt resumes, with all remaining files checked.

 `~/.cache/gothic-ai/base` retains `current` with the fingerprints it indicates, the two most recent prints and the prints with the busy ones `.use`. The game holds shared flock on the `<отпечаток>.use`; having an unoccupied file does not protect the database by itself. The remaining prints are deleted after 2 days of downtime if a copy is available in the `/mnt/shared/gothic-ai/base`; the cleaner holds the shared cache lock and exclusive `.use` during removal. Emergency mode does not reduce the base period.

Installation with Mac — `scripts/ryzen-janitor.sh install`, disabling and deleting the timer - `uninstall`, status and last summary - `status`, manual start of the installed service — `run`. `run --dry-run`  `scripts/ryzen.sh du` transfers the current worktree code to the temporary Ryzen folder and does not install it. The Atomically Installation replaces the script, its separate `ryzen_janitor_archive.py` library in `~/gothic-ai/lib/`, and user units without the script `sudo`; the `gq` archiver is not changed. Every action writes a path, bytes, and rule; the total contains the volume of deletion and transfer, the number of folders and the reasons for the omissions in the journal and `~/gothic-ai/.janitor/last.json`. Dry-run shows the same plan without removal and transfer. One folder error doesn’t stop the others; errors give a non-zero code, the disappearance of files during parallel cleaning is considered a skip. Forced stop in the middle of `rmtree` has no separate recovery. Pressurized inspection — `scripts/tests/test_ryzen_janitor.py`; [rules and commands](ryzen-storage.md#disk-cleaner). New janitor and `gq` await separate user permission "; this change does not set them up.

Checks: `unittest` for Ryzen, pytest for `test_gq.py` and `test_gq_job.py`;  Ryzen – Single and Triple e2e `orders`, `fight_reactions_bandits`, `calm`. In three rounds with diluted windows, `orders` passed 1/3, `fight_reactions_bandits` — 2/3, `calm` — 3/3; all three are still running with `--display-exclusive` ([results](../reports/compute/2026-10-19-ryzen-three-windows/README.md)). Details of the admission - in the section ["queue gq"](#queue-gq), launches - in [ryzen.md](ryzen.md).

## Plan and log

2026-12-27. Added bounded requeueing for offscreen attempts interrupted by the GPU guard.

2026-12-27. Shared offscreen pacing moved into the local runner profile. Check the reported limits with `scripts/gq status` and the actual interval in the game log. The model activity guard still preempts rendering.

2026-12-26 — Moved queue inventory and capacity to private controller and runner files. Added coverage for missing routes and runner-reported limits.

2026-12-26 — Enabled default cross-worktree dispatch for portable commands, Linux functional benches and exclusive Ryzen measurement batches. Queue tests cover handoff, abandoned clients, host choice and no replay after transport failure.

2026-12-26 — A mixed-version run exposed an older client reserving a new request. Verified deferred handoff with the previous Windows client and checked the flag before admission and before worker resume.

2026-12-25 — Reproduced a missing start twice with two Windows SSH sessions and an isolated queue. The finishing client launched the next worker before disconnecting. Both requests completed in two repeats with launcher ownership checked. The Windows suite covers a foreign status poll during admission.

2026-12-22 — Added the [local Windows quest run](ryzen-runs.md#windows-vanilla_line) on the shared queue. The [report](../reports/compute/2026-12-22-windows-vanilla-line/README.md) records the missing dialogue events and the successful run after the fix.

6  2026: A HTTP automatic service is deployed head-likeness NPC [`gothic-likeness`](../likeness-service/README.md) on dev-ubuntu (:47836,  2–11 core, installation - `scripts/deploy-gpu.sh likeness`, disabling - `systemctl --user disable --now gothic-likeness`, address — `GOTHIC_LIKENESS_URL`).  GPU is powered by InsightFace `buffalo_l` (`det_10g` + `w600k_r50` ArcFace + `2d106det`, ONNX Runtime CUDA), SegFormer `jonathandinu/face-parsing` (`fp16`) and `facebook/dinov2-small` (`fp16`): `1 234 МиБ` (`1,20 ГиБ`) VRAM, `165–205 мс` paired with Mac via Tailscale.  Mac runs a thin `verify_likeness.py` client and a local CPU-sanitizer of geometry / texture / groom ([report and calibration](../reports/content/2026-12-likeness-verifier/README.md)).

2026-12-22 – Added the local Windows queue. The wrapper only parses host options before `--` and forwards the remaining arguments to the job. Windows rejects unsupported CPU quotas before admission.

9  2026 November: `finished` event in `gq` magazine writes another `swap_peak`  `memory.swap.peak`. Seven benches that reached the announced limit with `oom_kill` 0, could not be understood: leak, went to the swap (Ryzen it is 36 GB), or cache ([analysis](../reports/compute/2026-11-09-offscreen-bench/README.md#outcome)).

9 november 2026: `gq` window columns added (`display_columns` profile `ryzen`flag `--display-column`) and the layout mark `--display-layout`; the bench with the window from `ryzen.sh` no longer takes the entire window, but stands in its column next to another game. Preparation declares 10 GB instead of 12, bench – 3 GB of video memory instead 4. [Causes and measurements](ryzen.md#plan-and-log).

5  2026: `scripts/check.py` selects a test by file name only if it is the whole name, not a piece of word. Earlier `math.h` worked `math.hypot`eh `results.json` - on `results.jsonl`. For a name that has multiple files (`config.json`, `asset.json`), the test must also mention or lie inside the file folder. On 300 last PR it cleans 83 choice 547 touching 56 PR; all the discarded matches are viewed, these are other people's files and fixtures in temporary folders.

5 november 2026on Mac plugged-in ccache for all worktree: build in another worktree — 57 with instead of 423 s, 99,8% hits. [Measurement and limitations](../reports/compute/2026-11-05-ccache/README.md).

3 november 2026: the exception for local laughter detector removed `laughter-service/` Prepares `gothic-laughter` on dev-ubuntu, `asr-service` Becomes HTTP Client. On the loaded Mac window 4 considered 5–6,5 c and always loses the waiting limit 0,15 s; download and warm-up now belong to GPU-service. When deployed, the service took about 0,7 GB of video memory.

2  2026: `gq` profile added for dev-ubuntu: total 6 budget of `quick` and `batch`,  CPU quota for each unit, GPU `nvidia-smi` tolerance with 1 GB stock and active applications announcements. Window, `--interactive` and `quiet` are rejected when served. Checks – `scripts/tests/test_gq.py` with fake systemd and poll GPU; host installation and live check remain Claude.

1 november 2026: `embed-service/` package, `gothic-embed` user unit and command added `deploy-gpu.sh embed`; FRIDA deployed dev-ubuntu. Busy video memory grew from 13,4 to 15,3 GB, Mac request via Tailscale — 25 ms p50.

1  2026: `ryzen.sh setup` Verifies Base and Video Formats with Current checkout via Common CMake Scripts. The foreign pointer format replaces the compatible part of the same installation from the Mac cache or stops before copying from the same installation `needs_decision`. Checks – sealed `test_ryzen.py` and matching `cmake -P` sums with the headers of the usual converter configuration.

1 november 2026: Added auto-update personal installation from `main` with custom timer once in 15 minutes, with shared lock, build rollback and save content and settings. Checks – local `test_ryzen_play`, without SSH and build;  Ryzen timer not set by this change.

1 november 2026revue PR #649: waiting for the auto-renewal queue is made before the lock and change checkout. Updating, assembling and possible reassembly of the previous commit are performed within the same application `gq quick`; tests check for free lock and constant `HEAD` to tolerance. `play.built`  `play.failed` separates the finished assembly and the failed commit from the launch summary; manual and automatic builds update these files under a common lock. An unfinished assembly remains a reason to try again, regardless of the coincidence of `HEAD` with the previous one `main`.

31  2026: Ryzen build flags combined into `ryzen-build.sh`, extra targets removed; before/after measurements are given in the "section How it works now".

31  2026, v2 Cleaner Review: Full `body*` and `nav-probe` Protection Restored, Folder Occupancy Checked `/proc/*/exe`.

31  2026, v2 cleaner: 2 day timing, removing reassembled instead of copying it emergency cleaning with 12 h with free less than 60 GB to 100 GB, hourly timer and review `ryzen.sh du`. Added cleaning old base prints with `.use` protection and separate checks of file systems tasks and `/` in the cleaner and `gq`.  `ryzen.sh` Preparation No Longer Deletes Others' Sessions. Versions not installed on Ryzen; before the user’s permission, only `--dry-run`.

29  2026: Ryzen launches switched to `game-settings` and general `ryzen_game.py`; the game gets fingerprints before the base is ready. The old installation directory is no longer needed and is not removed by this change. Checks are in [migration](asset-migration.md#plan-and-log).

29 october 2026P18d `ryzen.sh setup` translated to prints and two INI copyless `Data`/`_work`; e2e/benches use `game-settings`, old game catalog saved. Transition checks are listed in [migration](asset-migration.md#plan-and-log).

28  2026, `neural-soak` switched to P30 in the engine without URL service;
action counters and resets of memory are in a compatible addition v54 `body_policy`.
`gothic-body`  dev-ubuntu is stopped and turned off by the user's decision;
manual service is only for experiments and comparisons.

28  2026, P30 moved to the engine by default (v54). Server and Launcher Select `engine` for Current `hello.body_net`; `service`  URL remains a backup path for the dev-ubuntu. The `.bodynet` path is set separately from the service address;  CPU services and bindings have not been reconfigured.

28  2026, SIGKILL games on October Ryzen. Since 27 evening October, Ryzen window games have been killed by SIGKILL via 3–12 since the start e2e `m0`, `mercy`, `neural`, run-throughs of the s17b. OOM, `gq`, `e2e.sh`, composer and driver nothing to do with. Killed the core by `RLIMIT_RTTIME`. The chain is this: null backend OpenAL at the start of the mixer stream causes `SetRTPriority()`, RTKit makes a SCHED_RR,  OpenAL sets `RLIMIT_RTTIME` = 200 ms (limit RTKit). A stream that works so much without sleep, the nucleus kills. In the reverse call of `GameMusic::OpenGothicMusicProvider::renderSound` music when changing the theme is called `Resources::loadDxMusic`. From the commission `cdf793671` (27 october 20:36music P16 from the database records)  SHA-256 of the entire DLS and `Dx8::Wave::toFloatSamples` record is considered to be more than 100 ms in a row. Proof: Under `prlimit --rttime=100000:unlimited`, the kernel sends SIGXCPU before SIGKILL, and gdb catches it in the mixer stream with the stack `NullBackend::mixerProc → … → SoundEffect::Impl::bufferCallback → renderSound → updateTheme → loadDxMusic("xt_daystd.sgt") → DirectMusic::dlsCollection("DLS_Percussions.dls") → MusicData::readRecord → Sha256::hash`. Build to `cdf793671` and the same build with `rt-prio = 0` in `ALSOFT_CONF` lived 60 s, build after — 137. The game has several OpenAL devices, and realtime receives the flow of only one of them. The October 18–19 episodes are probably of the same nature: DLS has been parsed before, but shorter. Stand correction – null backend without realtime (this one PR). The game itself needs to download the theme outside the audio stream: on Linux with PipeWire or ALSA, the player will also kill, and on other systems, when changing the theme, there will be a sound failure. That's the task Codex `music-loader`.  `~/.codex/checks/gothic/rt-audio-probe.sh <e2e-папка>`: the world under `RLIMIT_RTTIME` 50 ms, 30 with after download and `audio: render callback took` string in the log.

28  2026, Archive Repeat Reference Table: Old `.symlinks.tsv` is deleted if no more links are in the source; if there are links, the table is rewritten on the current picture. The attempt marker is maintained until the reconciliation is completed.

28 october 2026, final janitor edits: Size bypass and mtime skips missing daughter entries; A change in uv during counting is considered a skip, a successful cleanup retains the mark even if the recount fails. Repeating its flagged attempt removes from the destination the records that are missing in the source image, preserving service markers. Expanded `e2e`/`codex-check` protection checks and pass fresh uv at free 60 GiB.

28  2026, Re-Review of the Cleaner: The Library is set as `lib/ryzen_janitor_archive.py` regardless of the size of the library `gq install`; waiting applications protect `codex-check`, file disappearance during parallel cleaning is considered a pass. Sealed checks include installation with SSH/systemctl swapped and replacement of the shared library with the old version. Recovery in the middle of `rmtree` left out of scope.

28 october 2026, Cleaner's Review: Repairs fixed after destination conflict and unfinished marker save your own mtime between launches, skip a resumed task during copying, size dry-run and account for deleted files. The audited archive is closed before the source is removed; `run` reveal the report and if the service is mistaken. Existing sealed tests, including isolation from the `GQ_HOME`.

28 october 2026, Disk Cleaner: `ryzen_janitor.py` added, custom timer once in 6 hours and Mac wrapper `ryzen-janitor.sh`. E2e/codex-check are cleared after 48 hours, task folders after 7 days are freed from reassembled and archived in a separate new path with reconciliation and repeat marker. Complete `uv` cleanup – weekly or below 60 GiB. Installation on Ryzen left to the user; the live inspection is performed only with `--dry-run`.

28  2026, NAS review: queue restoration misses transfer with outcome `skipped`;  NAS roots are given in Ryzen and are not transmitted from Mac. Removed pre-read NAS for rsync checksum: re-write files without comparing mtime, then verify SHA-256.

27  2026: `nas_archive.py` (CLI and library) and opt-in `gq run/submit --archive DIR`: transfer of completed results to CIFS with reconciliation, saving links to TSV and repeating after the break.  `ryzen.sh` Auto Cleanup and `uv` Cache Haven't Changed.

27  2026: All models moved to one machine by user decision. P30 transferred from Ryzen to dev-ubuntu, to the core 0–1; Gemma and Strands is there tied to the cores 2–11. VoxCPM2 stopped, there is no default backup voice. Measurements - in [report](../reports/npc-body/2026-10-27-p30-dev-ubuntu/README.md). CI nucleated 2–11; two 10 minutes run under the present CI build service did not touch (p99 12–19 ms).

22  2026: By the user’s decision, heavy Ryzen data is moved to network storage `/mnt/shared/gothic-ai/`; old navigation folders (33 GB) moved to `archive/` with checksum reconciliation, locally released ~38 GB.

20  2026: opt-in `--interactive` added for personal desktop play: priority over waiting windows, tolerance near background work, `CPUWeight=1000` and exact 6 limit hours. Other applications retain the same class and resource rules.

19  2026: `ryzen.sh` added autocleaning e2e-worktree after 48 hours without activity check free lock and cropping `uv` with free space less than 60 GB, not more often than in 12 hours. Pass is performed before loading of source materials and admission of the application `gq`.

19 october 2026revue #246: sharing made explicit `--display-shared`; old applications occupy all slots. Cash `story.json` returned to `$state/data`. Tempest apply size and position, wrapping takes into account panels and frames GNOME;  opt-in FPS was added via AppCadence. Repeat completed: three rounds with zero intersections in 36 scores, `oom_kill=0` in all nine applications. `orders` exception; combat exceptions retained: 3/3 condition not met for both. [Numbers and conditions](../reports/compute/2026-10-19-ryzen-three-windows/README.md).

19  2026: in two triple rounds `orders` passed 2/2, `fight_reactions_bandits` — 0/2, `calm` — 1/2. Two final scenarios after successful single launches added to exclusive list; the scripts haven't changed. Memory peaks 0,974–1,185 GB, `oom_kill=0` in all six applications, 5 GB limit left. Fixed the waiting cycle between window exclusivity and class priority; the remaining admission rules are retained.

19 october 2026: the window resource is expanded to three slots, added exclusive fasting capture, separate ports and diagnostics of game completion. The initial justification and queue plan are retained below.

## Summary

- There are three machines: Mac (game and development), dev-ubuntu (all models shared with CI and sales), Ryzen (heavy runs of all sessions).
- Now everything heavy on Ryzen is divided by one exclusive `flock`. It mixes two different needs: I "need a processor and" I "need a quiet machine.". Because of this, 20-second e2e waits for an hour of training, and the order of the waiting no one knows.
- Offer `gq` queue without a demon: the application declares class, threads, memory, GPU and window; `gq` runs according to the rules, runs in the user systemd-unite and writes a journal. Quiet measurements get the whole machine, lockstep training is a background with low weight, short checks do not wait for training.
- Under constant light services on Ryzen reserve 2 kernels (`CPUAffinity`without sudo).
- Before 27 October, P30 lived on Ryzen on backup cores with a pullback on the backup cores native; it is now on dev-ubuntu (see "How it works now"). 10-A minute run under 18 load in October confirmed this: under full lockstep p99 17,3 ms without outdated answers, and dev-ubuntu under the present CI gave p99 134 ms and 6 % obsolete ([report](../reports/npc-body/2026-10-18-p30-service-load/README.md)). Copy on dev-ubuntu - manual reserve.

## Map of machines

 17 measurement of October 2026 of the year, about 21:20 in Moscow. Only reading: `nproc`, `lscpu`, `free`, `df`, `nvidia-smi`, `ps`, `systemctl --user`.

| | Mac (M1 Pro) | dev-ubuntu | Ryzen |
|---|---|---|---|
| Processor | 10 nuclei (8P + 2E) | 12 vCPU, KVM on Ryzen 9 9955HX | Ryzen 9 3950X: 16  32 thread, 4 CCX by 4 core |
| Memory | 32 GB | 46 GB available ~15 GB, **without swap** | 30 GB available ~21 GB, swap 35 GB |
| GPU | built-in | RTX 3090 24 GB: occupied 19,0 GB, free ~5,5 GB | RTX 3080 10 GB: 0,7 GB (desktop occupied) |
| Disc | DevSSD: 300 GB free of charge 931 | 400 GB free from 1,3 TB | **83 GB free of charge 468 (82%)** |
| He's always working | game, AI server, Claude sessions and Codex | our 4 GPU services, product containers and user services, Forgejo CI | user desktop (GNOME, browsers, ChatGPT/Codex application), two Docker containers of another project |
| Load at the time of measurement | load 6–8 (other sessions) | load 4,7–5,5:  CI build on Java ~4 core | load 0,5, castle free |
| Uptime | — | 15 days | 1  14 day |
| systemd `--user` | — | Linger=yes | Linger=yes  18 October 2026: Units live without an entrance |
| Access | — | `ssh dev-ubuntu` | `ssh ryzen` |

**Mac.** Live game, server, shorts, benches with `KEEP=1`, checks under macOS. No modeling (`AGENTS.md`). One game at a time; `pytest`  e2e does not go simultaneously.

**dev-ubuntu.** Our permanent GPU metering services `nvidia-smi`:

| Service | Video memory |
|---|---|
| Strands decider | 4,7 GB |
| Gemma 4 12B (llama.cpp) | 7,4 GB |
| VoxCPM2 TTS (audio.cpp Q8_0) | 3,2 GB |
| Voxtral ASR (audio.cpp) | 3,7 GB |

Total 19,0 GB. In a private memo recorded 23,6 GB and 7,8 GB VoxCPM: these are the numbers before the transition to Q8_0, the memo needs to be corrected. The processor is shared with CI: Forgejo assembles with nice 0, so headless runner 's 8 stage was there catching tics on 50–75 ms. Swap no, so the extra 10 GB process can cause OOM to sell.

**Ryzen.** Iron bare, no CI. Important for planning:

- `cpuset` user not delegated: `AllowedCPUs=` in user unit silently ignored (verified: `Cpus_allowed_list 0-31`).  `CPUAffinity=` in unit and `taskset` (verified: `2-3`, `4-5`).  `cpu memory pids` controllers are delegated, so `CPUWeight`, `CPUQuota`, `MemoryMax`, `MemoryLow` are working.
- Twin streams: the core of N - N streams and N+16. CCX: `0-3,16-19`, `4-7,20-23`, `8-11,24-27`, `12-15,28-31`.
- `~/gothic-ai` it occupies about 190 GB: `body` 106 GB, `nav-*` 63 GB. Almost every task folder holds its copy of the source and engine build, about 4 GB.
-  19 October Free 121 GB from 468 GB. New e2e-worktree with unchanged engine uses common `~/gothic-ai/engine-cache/` instead of its build of approximately 3,9 GB; the cache stores up to eight versions of the engine on approximately 470 MB and separately `storygraph`, with a temporary exceedance of the limit for records under two hours. Cleaning - `scripts/ryzen.sh clean-cache`, rules - in [ryzen.md](ryzen.md).
- It's also a user desktop. Reboots are more common than on dev-ubuntu, and after them it happens that the network card does not raise the link.

### Delay with Mac

TCP- 200 byte request and echo server response (`TCP_NODELAY`), via Tailscale, a straight path LAN. Three modes: once in 10 ms, once in 100 ms. Numbers - p50 / p95 / p99 in ms.

| Route | Contract | Once in 10 ms | Once in 100 ms |
|---|---|---|---|
| Mac → dev-ubuntu | 0,19 / 0,40 / 0,79 | 0,49 / 0,74 / 1,30 | 0,59 / 0,97 / 2,16 |
| Mac → Ryzen, 1-run | 0,29 / 0,52 / 1,00 | 1,31 / 3,55 / 6,21 | 1,35 / 4,01 / 17,98 |
| Mac → Ryzen, 2-run | 0,30 / 0,45 / 0,62 | 1,42 / 4,60 / 12,16 (max 21,3) | 1,61 / 4,67 / 9,11 |
| dev-ubuntu → Ryzen | 0,29 / 0,33 / 0,39 | 0,60 / 0,98 / 2,89 | 0,79 / 1,37 / 1,48 |
| Ryzen → himself | 0,02 / 0,03 / 0,03 | 0,06 / 0,09 / 0,10 | 0,09 / 0,11 / 0,12 |

Ping: Ryzen average 1,7 ms, max 8 ms; dev-ubuntu — 0,45 ms, max 0,8 ms. Open ssh session – 0,2 with both.

Conclusion: With dense flow, both hosts give less than a millisecond. With rare requests, Ryzen has a tail in units and tens of milliseconds. Same as himself Ryzen wake up fast sic (0,1 p loopback) dev-ubuntu → Ryzen more flat than Mac → Ryzen. So the tail's in the way somewhere Mac ↔ Ryzen: energy saving of the network card Realtek, wired adapter Mac or Wi-Fi. Without sudo, it is not localized or repaired.

## Classes of work

| Class class | Examples | What do you need | Sensitive to someone else's load |
|---|---|---|---|
| **live** — permanent | ASR, TTS, decider, Gemma; policy-making P30 | always up; quick-fast. P30: CPU 1–2 stream, < 1 GB  p95 ≤ 1,3 ms (gate v16), Mac from the image to the action of p95 ≤ 20 ms (step 10) | yeah, late |
| **quick** — short-check | e2e (16–20 s), full `pytest` (~3 min), engine assembly (2 min / 6 s), bench with video | minute; window and GPU for play; stream | no: Checks for correctness, not speed |
| **batch** — long-pack | lockstep-combat body collection and PPO (16–24 workman, ~0,7 GB on workman) demo and DAgger navigation, BC training, lavapipe, HD textures on the Internet 3090 | clockwork; a lot of streams, memory, sometimes CUDA | **not if lockstep**: the result is determined, the load changes only the speed |
| **quiet** — quietness | realtime- gate (~33 min), realtime duels, simulation speed measurements, performance benches | neighborly | yeah, that's why it's going off |

Main observation. Lockstep-learning doesn’t need to be isolated, it only needs a processor. Quietness is needed realtime-measurements, and they are few and short. Now both take one exclusive lock for the watch.

## What's wrong now

- **One exclusive castle for everything.** `body-simulation.lock` take both 20-second e2e and six-hour step PPO. While training is underway, short checks are waiting or going to be done Mac.
- **No order.** Blocking `flock -w` they wake up at liberation and chase each other.  `flock -n` polls almost always lose to them. No Priorities: e2e stands behind learning on a common basis.
- **Different expectations.** `flock -n` (error,) 120 s (`bench.sh`), 900 s (`ryzen.sh`), 3600 s (duels), 21600 s (PPO), up to 36000 s (`body-bc-remote.sh`).
- **Can't see who's holding.** `fuser`  PID will show, but not session, task, start time and expected end. How long to wait, no one knows. No log, so "navigation kept the lock for hours" can neither be checked nor counted.
- **No ceiling.** The application without a time limit holds the lock as much as you want, including in phases where it does not need a machine.
- **No reservations.** Continuous Ryzen service now has nowhere to live: learning takes up all 32 stream.
- **Your lock on every host.**  dev-ubuntu has separate `body-simulation.lock` and `body-training.lock`, and GPU experiments do not test free video memory near services.

## Manager's options

| Variant | What gives | What's not | Volume |
|---|---|---|---|
| **A. flock + status** | Wrapper writes "who holds what, from what time, until what" in the file; FIFO ticket-numbered | Same Classes in the Same Castle: e2e Still Waiting for Training; no reservation | ~100 line |
| **B. `gq`: resource-line, no demon** | Classes, resources (streams, memory, GPU, window, silence), admission rules, unit for each application, status, cancellation, timeouts, log, compatibility with the old lock | No central process: Time estimates are rougher, no displacement (only time-out) | ~600  Python stdlib lines + tests |
| **C. Dispatch service** | All of B, plus API on the socket, exact ETA, displacement, status page | You have to live forever, and Ryzen Linger=no. Single point of failure: service fell - no one works | ~1,5–2 thousand lines |
| **D. Ready** | Slurm  root and apt are not required. Pueue (user demon) knows how to group, parallel, priorities, but does not count shared resources, does not make silence and binding to the cores - the wrapper is still needed. Nomad  HTCondor and three-machines are redundant | — | — |

**Selected B.** The state is stored in files, so you can later put a C service on top of it if you need it.

## queue `gq`

See [local configuration](#shared-client-queue) for example profiles and installation.

### Resources and classes Ryzen

- Dedicated Linux limits batch threads and total memory and GPU reservations. Windows uses a single desktop slot. Shared Linux limits all active jobs together and checks free GPU memory at admission.
- **Window.** The local `display` count and `display_columns` define available slots. Columns must partition the slots. Shared games reserve one slot, column requests reserve a full column, and exclusive games reserve the entire display. The client window layout must match the configured grid.
- **Window layout.** `--display-layout TAG` — the grid mark on which the client places windows. A general application does not start next to the general applications of another label; application without a label - the former grid (copies of `ryzen.sh` in the old ones worktree, `nav-*`, `capture-intent.sh`). The first bid, waiting for another layout, holds the barrier as a waiting exclusive: the following games wait until the running ones are completed. The label is accepted only with `--display --display-shared` without `--display-exclusive`. In `state.json`, the tagged application is stored with `display_shared=false`: so `gq` to columns, whose `_pump` and `run` after installation are still working with the old code, considers it exclusive for the transition time, and the new tag code considers the common code. The column application slots are derived from `display_slot` (column number), so allowed old `gq` with `display_slot=0` holds the column 0. Save applications without new fields are considered as before.
- **GPU.** Jobs declare their required memory against the configured GPU budget.
- **Silence.** Special Resource: While it's busy, there's no one else on the application cores.

| Class class | Admission | How it works |
|---|---|---|
| live | stand out | user-unit, `CPUAffinity=0,1,16,17`, `CPUWeight=1000`, `MemoryLow` |
| quick | start immediately if you have enough memory, windows and video memory |  2–15 nuclei and their twins, `CPUWeight=100` |
| quick with `--interactive` |  Ryzen and `--display-exclusive` only: after the current games, without waiting for the background | the same cores, `CPUWeight=1000`, own `MemoryMax`, `--max` to 6 h |
| batch | FIFO within the configured batch budget |  `CPUWeight=10`, `Nice=19`: quick is supplanting it by a scheduler rather than a queue |
| quiet | first quiet application suspends new tolerances; start when the application cores are empty | one on the entire machine except for live cores |

Rules:

1. **Application announces ceiling `--max`.** For batch it is no more than 2 h, the longer work is in the chain of applications: step PPO, round DAgger.  quiet is not expected to last longer than 2 h. After `--max × 1,25` — SIGTERM, through 60 s – SIGKILL, log entry.
2. **Quick wait batch.** Training is inferior to the processor by the scales of the scheduler. Lockstep it only slows down, the result is the same.
3. **Quiet starve.** While quiet is waiting, batch will not start. Quick it starts only if it is finished before the last employee batch.
4. **Honesty between sessions.** Inside batch — FIFO. One session (worktree) does not trigger a second batch while another session's batch is in line.
5. **Disc.** If free space falls below `min_disk` on the `~/gothic-ai` or `/` file system, applications will not start. `gq status` it shows both values and large folders;  `~/gothic-ai` reference to `/data/gothic-ai` allowed before verification.

**Exception for the person for Ryzen — `--interactive`.** The flag is allowed only with the `--class quick --display-exclusive`. It bypasses waiting for background applications, total RAM/VRAM busy count and old `body-simulation.lock` so that the player does not wait for training. The windows are already open; expectant games are inferior to the interactive application. The application still announces resources, limited to its `MemoryMax` and free disk space. `--max` this is no more than 6 hours and is used without a multiplier 1,25;  systemd then stops cgroup session. `CPUWeight=1000` higher than normal quick (100) and batch (10). These are not live backup cores: the personal game remains on the same 28 order streams. Other classes and teams without `--interactive` are working under the same rules.

The performer of the interactive application before launching the game re-sets the `CPUWeight=1000` of his unit and himself monitors the time limit. This is necessary when upgrading `gq`: an already working old queue client can allow a new application with old unit properties. In this case, `systemctl show` still shows the outer limit of 7,5 h (systemd does not allow changing it from the working service), but the contractor still cancels his application via 6 h. Other units and processes do not change.

### How to use it `gq`

The host needs Python 3.14 and an affordable user experience systemd. The installation copies `scripts/gq.py` to `~/gothic-ai/bin/gq` and writes a profile by host name (`ryzen` or `dev-ubuntu`) to a neighboring `gq.profile`, without permanent service:

```sh
scripts/gq install ryzen
scripts/gq run --class quick --threads 4 --mem 5G --gpu-mem 2G --display --display-shared --display-layout 2 --max 30m --name "e2e stages" -- /absolute/path/to/command
scripts/gq run --class quick --threads 4 --mem 5G --gpu-mem 3G --display --display-shared --display-column --display-layout 2 --max 30m --name "bench smoke" -- /absolute/path/to/command
scripts/gq run --class quick --threads 4 --mem 4G --max 30m --gpu-mem 2G --name "bench smoke" -- /absolute/path/to/offscreen-command
scripts/gq run --class quick --interactive --threads 8 --mem 8G --gpu-mem 3G --display-exclusive --max 6h --name "Gothic AI play" -- /absolute/path/to/launcher-command
scripts/gq submit --class batch --threads 24 --mem 18G --max 2h --name "nav-dagger r2" -- /absolute/path/to/command
scripts/gq run --class quiet --threads 28 --mem 8G --max 40m --name "realtime gate" -- /absolute/path/to/command
scripts/gq status
scripts/gq wait <id>
scripts/gq logs <id> -f
scripts/gq cancel <id>
```

- `scripts/gq` on Mac - thin wrapper above `ssh <host> ~/gothic-ai/bin/gq …`. By default, host `ryzen`; `scripts/gq --host ryzen status` picks out. The command is executed on the host: the source and input data must be delivered separately, the output paths must be set absolute.
- Profile is selected from `GQ_PROFILE`, otherwise from `~/gothic-ai/bin/gq.profile`; without them, the team tells you how to choose a profile. To install via another SSH alias, specify `GQ_PROFILE=ryzen scripts/gq install <host>` or `GQ_PROFILE=dev-ubuntu scripts/gq install <host>`.
-  Ryzen `quick` shares processor with `batch` if you have enough memory, windows and video memory (`--gpu-mem 3G`). `quiet` waiting for an empty machine and suspending new ones batch. On dev-ubuntu, the overall flow budget restricts both classes, and `quiet` is not available. `--max` mandatory; batch limited to 2 hours, long work broken down into applications.
- The optional `--cpu-quota 200%` (or `200`) of `run` and `submit` sets the `CPUQuota=200%` of the unit.  Ryzen without it is not limited to quotas; on dev-ubuntu, it's always no more `threads×100%`.
- **`run`** holds the connection: while waiting, once a minute prints the place in the queue and the start estimate, then transmits the output and the return code.  ssh is withdrawing the application as it is now in `ryzen.sh`. `--wait-max 900` returns the 75 "Ryzen is busy" to make the previous Mac rollback work.
- **`submit`**  id prints and leaves the job regardless of the connection; `wait <id>` returns its code, `logs <id> -f` shows output. `cancel <id>` cancels your application, someone else needs it `--force`.
- **Owner** — `GQ_OWNER`, name worktree; wrapper transmits it by itself. `status` shows id, owner, class, resources and slot windows, start, ceiling and start score. The score adds the `--max` of the applications ahead and the median of the time of the same `--name` from the journal, if any.
- Status and journal by default `~/gothic-ai/queue/`. The wrapper transmits `GQ_HOME`, `GQ_LEGACY_LOCK` and `GQ_PROFILE` if given. For isolated inspection: `GQ_HOME='~/gothic-ai/gq-dev' GQ_LEGACY_LOCK='~/gothic-ai/gq-dev/legacy.lock' scripts/gq status`. Keep these variables the same for all verification commands.
- Completed applications older than 24 h are removed from the state. Log and logs remain: `wait <id>` returns the old code from the log, `logs <id>` reads the saved log.

`ryzen.sh`  `bench.sh` switched to `gq`: e2e and bench first prepare builds and environment in `quick` without window (12 default threads 10 GB), then run the game with a separate application with a window (4 stream, 5 GB); when the finished shot is skipped, pytest remains one `quick` application without a window. The parameters and the waiting are described in [`docs/ryzen.md`](ryzen.md). Scripts `body-*`, `nav-*` cycle PPO also translated lockstep- gathering (demo DAgger) and training, including CUDA, use `batch` limit-to 2 h bid; PPO submit a separate application for each collect, update and collect score. Realtime and the speed measurements go as `quiet`, including `nav-demos-batch.sh performance` and both phases of the duels 9; short pytest phases (`tests`, `*-tests`) `quick`.

 [`scripts/gq-job.sh`](../scripts/gq-job.sh) general assistant submits an application via `submit`, waits for it via `wait` and cancels the application INT/TERM/HUP. In copies on Ryzen `gq-job.sh` lies next to the script; PPO the duels are also looking for it in their `scripts` code catalog. SSH-launcher’you're passing the assistant's text to the body heredoc. Without `gq`, the previous path with `flock` is maintained `systemd-run`. Old `flock -x` and new queue mutually await each other through a common lock.

### Design

- State: `~/gothic-ai/queue/state.json`. Each change is made under short `fcntl.flock` to `queue.lock` (milliseconds).
-  `journal.jsonl` – Filing, Start, End, Code, Waiting, Time, Resources, Owner. Application logs - in `logs/`.
- Application is launched in `systemd-run --user --unit gq-<id>` with properties `CPUAffinity`, `CPUWeight`, `Nice`, `MemoryMax`, `RuntimeMaxSec`. The end says `ExecStopPost`, including the available `oom_kill` counter from `memory.events` and `memory.peak` and `memory.swap.peak` cgroup (`memory_peak`, `swap_peak`), so they will be in the journal even if the person waiting for the trial is dead.  `memory_peak` includes file cache, and `MemoryMax` swap does not limit. At the limit, the kernel displaces both cache and idle anonymous memory, such as the `gq _execute` process (about 30 MB), which is waiting for a command in the same unit. Therefore, `swap_peak` is readable by size. Check for Ryzen 2026-11-09 with 256 MB limit  600 MB file recording gave `memory_peak` 256 MB and `swap_peak` 28 MB a 400 MB of its data is the same 256 MB and 184 MB. Dozens of MB means the limit has been filled by the cache; hundreds of MB or more means that the memory of the application itself has gone beyond (the limit or the machine lacked memory in general).
-  `systemctl --user show` is not verified more often in 5 with the whole time. Waiting for admissions poll the state once per second; the `_pump` and waiting processes work `Nice=19`.
- **Compatibility with the old castle.** Working applications `gq` hold `body-simulation.lock` mode `LOCK_SH`, quiet - `LOCK_EX`. Old worktree script will take `LOCK_EX` and wait until `gq` lets go. `gq` it does not start until the old script holds the lock.  `gq` sees a waiting old customer in `/proc/locks` and considers it a quiet application in the head of the queue. A separate day of switching is not required.

### dev-ubuntu and Mac

- **Shared Linux.** The local profile sets CPU affinity and the combined thread and memory budgets. Each systemd unit receives a quota of 100% per requested thread unless a smaller quota was requested.
- **Windows and silence dev-ubuntu:** `--display`, `--display-shared`, `--display-exclusive`, `--display-layout`  `--interactive` is rejected when submitted with the message "No window on dev-ubuntu: go to Ryzen", `--display-column` – with the message " dev-ubuntu profile has no window columns". `quiet` deviated from "quiet unavailable: go to Ryzen".
- **Video memory dev-ubuntu:**  `--gpu-mem N > 0` is performed at tolerance `nvidia-smi --query-gpu=memory.free --format=csv,noheader,nounits`, the first card is taken. Condition of admission: `N + gpu_reserve + active GPU reservations ≤ free GPU memory`. If the team is not, it fell or the answer is illegible, the application is waiting, and `status` shows the reason. Applications without video memory do not cause a survey. `scripts/gq --host dev-ubuntu status` shows the profile and its ceilings. Old `flock`, magazine and `--archive` all work according to common rules; archiving requires an accessible storage facility.
- **Mac, willingly:** local mode with resources "window" (one game) and "heavy" (`pytest` or single game e2e). He'll replace the handheld `pgrep Gothic2Notr`. Make last.

## Where to live in the service of politics P30

Service for each solution of combat NPC meets the choice of primitive. It is CPU, 1–2 stream, less than 1 GB of memory, no GPU. Current `gothic_body` `serve` read JSONL from stdin; the network service is written at the stage 10. If the service does not respond in time, the referee returns native according to the plan, so that the service failure does not break the fight.

| | Ryzen (want user) | dev-ubuntu (so-so) |
|---|---|---|
| Network with Mac, rare requests | p95 3,5–4,7 ms, p99 6–18 ms, max 21 ms | p95 < 1 ms, p99 ≤ 2,2 ms |
| Processor neighbors | training; nucleate 0–1. Do not protect tailscaled, network interrupts, desktop and Docker | Forgejo CI  nice 0 (now ~4 core). The same processor complained about runner phase 8, but there was a continuous cycle of ticks on 20 ms, and the service sleeps between requests |
| Nuclei | Zen 2 up to 4,7 GHz, bare iron | 12 vCPU Zen 5 bottom KVM |
| Reliability | uptime 1,5 days without link after reboot Linger=no |  15 -days, Linger=yes |
| Influence on neighbors |  realtime measurements of gate – only while the user is playing, and only through general L3 and interrupts | excessive load on the common host |
| Rule `AGENTS.md` | continuous " GPU models – dev-ubuntu, lightweight CPU services — Ryzen" | correspondently |

 dev-ubuntu network is better, but both hosts meet the target of receiving the 10 (p95 to 20 ms). The 1 step of the plan sets the service a stricter goal: 5 ms over p95 on the Mac circle → service → Mac.  Ryzen has one network that gives 3,5–4,7 ms p95, so this target is on the verge of being targeted; she'll be tested by the same run. The tail in 10–20 ms in 5 is times shorter than the shelf life of the team (`valid_for_ms` = 100 ms). It's not the network milliseconds that decide, it's the neighbors and reliability.

**Decision (17 October 2026): Ryzen**, conditionally:

1. `gq`  0–1 core reserve is introduced before the service.
2. If the service does not respond, the referee gives up the fight native. Optionally, the second copy on dev-ubuntu as a hot reserve: the gateway switches to it with a new one `control_generation`.
3. Before receiving the 10 step, run 10 minutes on each host. Recorded stream of decisions of four NPC the real battle is lost with Mac real-time.  Ryzen is currently lockstep, and dev-ubuntu is assembled CI. Measured from Mac: p50/p95/p99 and the proportion of answers older `valid_for_ms`. If Ryzen does not hold p99 ≤ 20 ms, the primary becomes dev-ubuntu.
    Mac: `python3 scripts/body_policy_net_check.py load ~/.local/share/gothic-ai/body/load-episodes/* --host HOST --streams 4 --duration-s 600 --label HOST --output summary.json` (command if necessary add `--samples samples.jsonl`).
   **Made 18 October 2026 of the Year** ([report](../reports/npc-body/2026-10-18-p30-service-load/README.md)): both hosts measured simultaneously, using 4 streams. Ryzen under collection on 24 workmen: p50/p95/p99 4,2/9,1/17,3 ms, obsolete 0 from 43 780. dev-ubuntu, when the real CI: p99 134 ms, obsolete 6 %. Main host — Ryzen.

## Implementation procedure

1. `gq`  Ryzen: queue, classes, units, status, cancellation, journal, compatibility with `flock`. Fake tests `systemd-run`. The challenge Codex.
2. Transfer to `gq` script Ryzen: `ryzen.sh` (e2e, pytest, bench, build), `body-*-remote.sh`, `nav-*-batch.sh`, cycle PPO. Each application declares a class and resources, and realtime phases — quiet.
3.  0–1 core reserve and P30 user unit on selected host. Service itself – the 10 phase of the body plan. **Made 18 October:**  `gothic-body` unit on Ryzen with drop-in [`live-cores.conf`](../body-service/deploy/live-cores.conf) (`install.sh --live-cores`).
4. **Made in November's 2 code 2026:**  `dev-ubuntu` profile with a common 6 ceiling streams, CPU quotas, free video memory and window failure, `--interactive` and `quiet`. Installation on the host and live check does Claude.
5. `AGENTS.md`: "heavy – via `scripts/gq`, not naked `flock`"plus the rule on where light CPU services live.
6. If desired, the local regime on Mac.

## Open questions to the user

- **Linger  Ryzen – 18 is enabled on October 2026 ** by the user (`loginctl enable-linger kaifaty`). User units, including P30, live without logging in.
- **The tail of the net Mac ↔ Ryzen.** If it interferes, you can search for it with the rights: energy saving Realtek (EEE, ASPM) or wired connection Mac. Needed sudo.
- **Bodies in the engine itself – 28 of October 2026 .** The "no Mac model" rule applies to larger models. The small networks we train for the engine (P30, navigation) are part of the game: counted in the engine, included in the build, weights are a separate file. Navigation policy is already considered in C++ in runner (0,24 ms per pass). P30 carry over; until the transfer, it remains a service on dev-ubuntu.
