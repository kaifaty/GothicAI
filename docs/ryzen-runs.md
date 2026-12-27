# Preparing and running checks on Ryzen

Scenario groups, launch commands, environments, ready base, game settings and log collection. Summary - in the section ["How it works now"](ryzen.md#how-it-works-now).

`LLM=off scripts/ryzen.sh e2e` transmits to the `--llm off` server: no model, each request without a suitable pre-announced "give" is recorded and calls `ModelOff`. The script receives backend via `model_off(dialogue)` and declares `given(reason, who=..., when=..., calls=..., line=..., times=...)` or `silent(...)`; match the addressee `cache_key`, optional substring of the last message and the remaining times. An unproposed tool in the "give" is also considered a mistake. The result always adds `model_off` and `givens_used`, including after the scenario is excluded; the reasons for the "given" are seen as `scenario <name>: given: <reason>`. In this mode, Director and Amends background cycles are only run in scenarios that test them; chronicler uses a spare epilogue without a model. The mandatory requirement of the victim under the rule of meeting (`Amends.demand`) on `off` is immediately taken from the rule, without requesting the model. Warming up and pre-opening of the connection are not considered requests. By default, e2e transmits `--llm auto` (only with the script). `scenarios/groups.py`  `OFF` (40 scripts for bodies, bridges, plots, NPC cases and perceptions) `GIVEN` (shammed NPC and service model solutions) and `LIVE` (7 scripts). For `OFF`/`GIVEN` get out `off`for `LIVE` launch requires explicit `LLM=chatgpt|openai|local`For the untranslated scripts, there is `fake`. Explicit mode incompatible with the group stops the launch. In `neural-soak`, each traveler's phrase between waves is declared a one-time "given"; `soak_talk` checks out line delivery. `websocket` maintains its backend to the transport fixture and requires `SAVE=save_slot_1.sav`. In `person`, `knows`, `see` and `m6` context is read through `DialogueManager.situation` (same `_situation`, without the model)running, the `look`/`recall` tools are called directly; `hearing` checks the addressee through `talk.addressee`. Live `knows` response check ruled out. `fight_reactions_sight` uses the group's native flag and does not open a conversation. In `orders` and the rest of `fight_reactions_*`, natural speech moves on specific combat occasions declare a one-time `silent`, and `FixedDecider` in combat reactions records its choice as "given". The check of the training of bandits takes into account only native cries. Checks – `test_llm_off.py`, `test_cli.py`, `test_dialogue.py`, `test_feats.py`, `scripts/tests/test_e2e.py` and scenarios of their groups; the model's live response is not evaluated.

`witness`, `wrath`, `amends`, `amends_deal`, `trace`, `broken`, `gate`, `gate_vouch`  `greg` is a 2: `auto` chooses `off`, solutions are declared as "given" by tools, service responses are silent. The consequences of decisions are checked, and the environment and proposed tools are read without calling the model. Live branches removed.  `witness`, `amends`, `amends_deal`, `trace` and `broken` are required `SAVE=save_slot_1.sav`; the rest of us are starting with a new game.

`chests`, `lead`, `meet`, `meet_missed`, `errand`, `errand_fork`, `errand_far`, `errand_give`, `initiative`, `day` and `noise` group 2 on `off`solutions NPC and planner stubs are declared as "given", service moves are silent. Lines of gossip scenes are set only to check the queue, addressees and voice; the situation of the chest and missed meeting is read without the movement of the model. Repeat checks of a given choice and live branches removed; check the consequences of the game. `chests_lobart` remains a separate living case.  `chests` needs a new game, the other ten need a new game — `SAVE=save_slot_1.sav`; timeouts are listed in the cap `scripts/e2e.sh`.

Group 2 The "solution" also includes `deal`, `contract`, `debt`, `xardas_money`, `deal_demo`, `bandit_parley`, `bandit_bounty`, `calm`, `companion`, `neural-talk`, `rescue` and `rescue_self`: `auto` chooses common `off`. Offerings, attack, calmdown and hike announced in advance via `given` without lines; official moves after decision, exchange, wires and combat events - through `silent`. Check money, debts, chronicles, rumors, truce and body, not a repeat of a given choice. `rescue` uses general conversational backend and fixed scheduler solutions with the record "given". There are no separate live branches in these scenarios; `deal_demo` it's still a window display.

`m1`, `m2`, `m3`, `m5`, `m5c`, `m5e`, `tts`, `combat_barks`, `mercy`, `hero_yield` and `humiliate` group 2: `auto` choose `off`All decisions and fixed decisions of the body are called "given". Tools pass a true availability test; the given speech is used only for the delivery of lines, memory, voice and queue. Repeated selection checks (`body_reacts`, `accepted`, "Although no" and the fact of choosing change) are removed, the consequences for the body, money, memory and birth outcome are preserved. No live branches. All eleven are launched with a new game without `SAVE`; `m3`  `m5e` uses `ASR=fake`, voice scripts — `TTS=fake`. `GOTHIC_TTS_RECORD=1`  `scripts/check-voice-stem.sh` uses `tts` with `off`;  `mood-ai` test benchs receive given lines `m1`.

`wolf_load`  1500 ms game time after the wolf is removed: the hero’s blow to the previous, already dead wolf must come out of the pack reaction window before the next scene. In short `neural-soak`, the final wave after loading runs within the previous additional 30 s so that the first fresh lease does not stop attempts to capture the remaining fighters.


 C/C++ flags for the engine and `storygraph` specifies [`scripts/ryzen-build.sh`](../scripts/ryzen-build.sh): `RelWithDebInfo`, `-O2 -g1 -DNDEBUG`. They use it `ryzen.sh` (including `bench.sh`), Linux-way `build-engine.sh`, remote body/nav scripts, `perf.sh`, personal game preparation and capture builds; the list of targets is limited to what is launched, including tests. Flags are included in the `ryzen.sh` cache key, so the old build with full `-g` does not replace thin cache. Mac unchanged; `body-baseline-remote.sh` retains full `-g` recorded in reference identity.  31 measurement of 2026 in `~/gothic-ai/ryzen-thin-builds`, the same source worktree, GCC 15.2, Ninja, `gq quiet`, 12 threads: clean build of default goals with `-g` → clean build of `Gothic2Notr` with `-g1`; logical size 7 248 069 933 → 896 755 319 bytes it is occupied on the 7 253 512 192 → 902 074 368 byte (6,755 → 0,840 GiB). Complete assembly time without configure — 240,81 → 153,96 s; adding an empty string to `game/main.cpp` and reassembling – 8,46 → 4,22 s, the source is then restored. `libOpenGothic.a` decreased with 1 304 477 314 to 92 975 322 bytes `Gothic2Notr` - with 554 648 952 up to 105 321 064 byte. `addr2line -Cfipe build/opengothic/Gothic2Notr 0x17a260` returned `main` and `game/main.cpp:73`; local `~/.codex/checks/gothic/engine-targets.sh` also reads helper from the testable worktree.

In `npc_deeds`, passive body subscriptions save current scene participants when signing up and releasing a combat pilot. Therefore, the check of the native knockout receives and frames after the pilot’s refusal; between scenes and when the observation is removed. Before the theft of the Cup, Lobart stands so that both the Wine and the Cup remain in front of him on the whole approach; native visibility is checked when transferring the thing.

Agents run e2e and full server `pytest` via `scripts/ryzen.sh`. You need a SSH-alias tuned `ryzen`. Before each `bench`, `e2e` and `pytest` wrapper itself synchronizes with Mac game settings and missing ready-made parts of the base and rollers; this is before the worktree lock and applications `gq`. `setup` now you need only if you wish, for example, for a separate pre-synchronization. User Tulchain is checked without installing system packages:

```sh
scripts/ryzen.sh setup  # optional
SAVE=/Volumes/DevSSD/Dev/projects/gothic/save_slot_1.sav SCENARIO=stages scripts/ryzen.sh e2e
scripts/ryzen.sh pytest
scripts/ryzen.sh pytest tests/test_protocol.py -q
BENCH_HOST=ryzen scripts/bench.sh blink /absolute/path/to/bench-output
scripts/gq status
scripts/ryzen.sh du
scripts/ryzen.sh clean
scripts/ryzen.sh clean-cache
```

The same `scripts/ryzen.sh` serves screenless benches on dev-ubuntu:
`BENCH_HOST=dev-ubuntu scripts/bench.sh npc-day-parity` synchronizes the base and settings.
If desired, the training is carried out separately `RYZEN_HOST=dev-ubuntu scripts/ryzen.sh setup`.
`DEV_UBUNTU_HOST` changes the SSH name for `bench.sh` (by default `dev-ubuntu`); direct-call
`ryzen.sh` that name is passed on to `RYZEN_HOST`. On this host `RYZEN_JOBS` by default 6,
build application – `quick`, 6 streams and 10 GB RAM;  `batch`, 4 stream and 6 GB RAM without window
and VRAM.  `/mnt/shared` and Ryzen storerooms are not there: `setup`, `clean` and `du` skip
 `RYZEN_BENCH_ARCHIVE` ends with 2 code before downloading.
With `BENCH_HOST=auto`, the [shared queue](compute.md#shared-client-queue) selects a compatible Linux runner before upload. Functional graphics checks can share dev-ubuntu at 640×480 with the FPS limit set on the runner. A window or timing request needs Ryzen. The default queue wait is 120 seconds. Check `host.txt` for the actual host. Remote failures are final.

 torch (`nav-bc4`, `nav-dagger3`, `body-bc`) prepares a common [`scripts/ryzen-venv.sh`](../scripts/ryzen-venv.sh): `source` file and call `ryzen_task_venv <путь к venv> [доп. пакеты...]`. The new venv uses Python 3.12, `torch==2.14.1` with PyPI without a separate index, `numpy` and QQ `pytest`. On Ryzen, it's a CUDA build `2.14.1+cu130`; the same files in venv use hard links from the cache `uv`. The assistant is transmitted along with the scripts of the task, a separate installation on Ryzen is not necessary. V `body-bc` creation venv it's online, it's offline.

The torch version is only specified in `ryzen-venv.sh`. To raise it, change the `torch_version` in one place. Old ones venv the other version gets a warning and stays with its version until the task recreates them; they only put missing additional packages with dependencies, and the found version of torch is fixed in the same installation call. Checking the assistant — `uv run --no-project --with pytest python -m pytest -q scripts/tests/test_ryzen_venv.py`.

**User's personal game** separately installed: with Mac `scripts/ryzen-play.sh install`, after mergers in `main` — `scripts/ryzen-play.sh update`. The `~/gothic-ai/play/` clone and **Gothic AI** icon in GNOME launch the launcher core in Ptyxis: fullscreen, PipeWire sound, last save. The session holds `gq quick --interactive --display-exclusive` to 6 hours (8 streams 8 GB RAM, 3 GB VRAM, `CPUWeight=1000`); waiting for the current games, printing their names, background applications start not delaying. Installation/Assembly and `uv sync` are separate, regular `quick` applications. [Installation, ChatGPT input, keys, PortAudio and Smooks without models](launcher.md#ryzen-linux); [rules of interactive admission](compute.md#queue-gq). The behavior of e2e and bench below is maintained.

For the measurement of Linux memory, there is `SCENARIO=memprobe MEMPROBE_PHASES=save MEMPROBE_CYCLES=8 scripts/ryzen.sh e2e`. Each phase is run with a separate game. `LOG_DIR/game.pid` contains PID games, `memprobe.jsonl` — RSS steps and `smaps` groups at the end of the cycle. `GAME_EXTRA_ENV` adds variables only to the game: one line of `NAME=value` per variable, without shell substitutions. For example, `GAME_EXTRA_ENV=$'LD_PRELOAD=/usr/lib/x86_64-linux-gnu/libjemalloc.so.2\nMALLOC_CONF=prof:true'`. No variable environment of the game the former; `MEMPROBE_*`  `GAME_EXTRA_ENV` passes through the SSH wrapper.

For `memprobe`, e2e 's default 1200 timeout with; explicit `TIMEOUT` takes precedence. `MEMPROBE_CYCLE_PAUSE` adds a pause after each `cycle_end` for the external profiler (by default 0). [Measurements of RSS by Ryzen](../reports/engine/2026-10-19-rss-growth/README.md) the glibc arenas show the retention of free anonymous pages when the world is reloaded.

Native `memprobe` calls await `trigger_fired` for their one-time trigger: `error` or no event interrupts the script before recording a successful pitch. The trigger counter is not considered to be a confirmation of the program execution. Subscription is established before sending `graph_patch`; after success, error and cancellation, the temporary trigger and subscription are deleted.  `server/tests/test_memprobe.py` and `wave` phase on the Ryzen.

`GOTHIC_DIR` for synchronization – local folder of the game, by default `/Volumes/DevSSD/Dev/games/Gothic II`. Common with `setup` choice Mac reads the pointer of this installation and, if necessary, looks for its parts in the cache for formats `BaseFormat.cmake` and `VideoFormat.cmake` current. If Mac has not given a compatible part, `ryzen.sh` looks for it in the cache and host storage to install from its host `game-base.json`. Selection through `_compatible_fingerprint` compares format and source: `archives`, `loose_files`, `sources` for base and `identity.sources` for rollers. The finished part of the host receives a `ready (host)` mark, its exact fingerprint is transmitted to the run without copying. If compatible rollers are not found on either the Mac or the host, the original roller imprint from the host pointer is retained.

If there is no compatible base on either Mac or host, `bench` and `e2e` end before locks and orders with one line: you need to run the game on Mac on this version to import the base. `pytest` in this case, prints one warning and continues with the `game-base.json` pointer of the host, without a forced baseprint. `setup` keeps a strict choice on Mac without backup search on the host.  `OPENGOTHIC_BASE` or `OPENGOTHIC_BASE_FINGERPRINT` disables automatic selection and copying of the database; explicitly specified `OPENGOTHIC_VIDEOS_FINGERPRINT`, including blank, does the same for rollers.

On the host, the finished part is checked through `verify_base_part … quick` in `~/.cache/gothic-ai/base` and where it is, `/mnt/shared/gothic-ai/base`. If the part is not, the verified copy is published in cache through a temporary folder and `flock`; the `.use` part is not replaced. Conclusion – one line per part: `<хост>: base <первые 12 знаков> ready` or `copied in Ns` (for rollers — `videos`). Selected prints are transmitted via `OPENGOTHIC_BASE_FINGERPRINT` and `OPENGOTHIC_VIDEOS_FINGERPRINT` to the host check and run environment. Cash of old parts cleans the engine.

The installation settings are in `~/gothic-ai/game-settings/system/`:both INI before each run is updated cheaply `rsync --checksum`. Automatic synchronization only writes `~/gothic-ai/game-base.json` if the file or one of the files is missing INI; the existing pointer of the prepared host is saved, so branches of different formats do not interfere with each other. Explicit `setup` still records this pointer every time.  `~/gothic-ai/game` directory is no longer needed; remove it separately. Sources, incremental assemblies and server cache of each worktree separately `~/gothic-ai/e2e/<имя worktree>/`. For Codex-ways `…/worktrees/<имя>/<repo>` use the name of the parent folder; `RYZEN_WORKTREE` it allows you to clearly specify a different name for the deleted folder. `clean` deletes only the folder of the selected worktree, saving the shared binaries cache, game data and toulchain.

General [`scripts/ryzen_game.py`](../scripts/ryzen_game.py) is also used in `perf.sh`, capture scripts, navigation runners and personal play. It checks settings and prints before creating run folders, locks and applications `gq`; in `ryzen.sh bench|e2e|pytest`, this check is performed after automatic synchronization. Others with missing fingerprints or INI still have a `Run scripts/ryzen.sh setup first`. The game and `gothic-body-runner --assets <game-settings>` are transmitted the same prints, import is not run. Local `GOTHIC_DIR` remains on the Mac; remote launches are used `game-settings`. Explicit `--assets` and `OPENGOTHIC_BASE*` remain a priority. The `~/.local/share/gothic-ai/game/` save catalog does not apply to the installation and is saved.

`e2e` receives variables `scripts/e2e.sh`: `SCENARIO`, `SAVE`, `LLM`, `TIMEOUT`, `E2E_MAX_FPS`, ports and provider settings. Local `SAVE` and explicitly specified `VOICE_FILE` are copied separately. `LOG_DIR`  Mac: Logs, saves and tracks are returned there; without it, a temporary folder is created and its path is printed. The output of both orders that streams `gq run` and build times, window waits, and games fall into `launcher.log` for e2e and `ryzen.log` in the output folder bench. Authorization files of providers with Mac are not copied;  LLM requires Ryzen authorization or transmitted variables API.

Repeats after SIGKILL first startup saves logs and data root `LOG_DIR`the following `LOG_DIR/run-2`–`run-4`. Each launch leaves `e2e.log`, `server.log`, `game.log` and its data behind; previous logs are not overwritten.

The game opens a window through the existing Xwayland: the script finds `DISPLAY` and `XAUTHORITY` working, sets NVIDIA Vulkan ICD and disables the physical audio output.  `GPU = …` line from `game.log` is output after e2e. In the absence of available Xwayland, the script completes the explanation. `e2e`  `pytest` returns the source code for completing the command, other than the 76 code described above, after four kills of the game;  e2e logs are also taken after an error. `e2e.sh` typing a code or game completion signal, `gq` adds available `memory_peak` and `oom_kill` cgroup to the entry completion record. Do not kill games on Ryzen by name (`pkill`/`killall Gothic2Notr`): stop your application through the `scripts/gq cancel <id>`.

Game e2e on Ryzen and Mac default-bound 30 FPS: `scripts/e2e.sh` writes `[ENGINE] zMaxFps=30` in `Gothic.ini` run directory, saving CharacterVirtual settings and records TTS. `E2E_MAX_FPS=0` this limit is removed, `E2E_MAX_FPS=60` sets 60 FPS; `scripts/ryzen.sh` transfers the value from Mac to Ryzen. Positive `[PARAMETERS] FPS_Limit` of total `SystemPack.ini` takes precedence, e2e warns of; file file does not change. Bench the game will keep the previous settings.  `scripts/tests/test_e2e.py`, frequent Ryzen and `stages` scripts Mac; [acceptance](../reports/compute/2026-10-19-e2e-fps-cap/README.md).

## Windows vanilla_line

Run the Lobart quest from a Windows checkout in an interactive desktop session.
The controller uses the local `ryzen-win` queue. It runs the GIVEN server with
`--llm off` and starts the game in a separate directory. It does not build the
engine or open a remote desktop.

Use the [published Windows runtime](ryzen-storage.md#windows-runner) for the
revision under test. Prepare the base with the matching `content-convert.exe`.
The historical base in the [original report](../reports/compute/2026-12-22-windows-vanilla-line/README.md)
predates changes to the story scripts. Check the format and native catalog
before reusing it.

From the repository root in PowerShell, with the game installation configured
in `GOTHIC_DIR` or the local settings and a prepared server virtual environment:

```powershell
py -3 scripts/gq status
py -3 scripts/ryzen_win.py vanilla-line --new-game
```

- The default binaries are `OpenGothic/build/opengothic/Gothic2Notr.exe`, its
  sibling `content-convert.exe`, `OpenGothic/ai_bridge/storygraph/build/storygraph.exe`
  and `server/.venv/Scripts/gothic-ai.exe`. Use `--engine`, `--converter`,
  `--storygraph-tool` and `--server-exe` to select other published binaries.
- Pass `--game-dir` to select an installation. The controller reads the installation's
  `current` pointer under `OPENGOTHIC_BASE_CACHE` or the default cache.
  `--base` or `OPENGOTHIC_BASE` selects a prepared base explicitly.
  Missing resources or incompatible data stop the run before queue submission.
  The queued job uses the selected base. Both the server and game write their
  installation pointers under `run/base-cache/`, leaving the user's selection intact.
- Use `--new-game` for a fresh game or `--save-file PATH` to copy a save into
  the run. Without either option, an empty `SAVE` starts a new game, a path
  selects a fixture and an unset `SAVE` selects slot 1 next to the common `.git`.
- `--wait-max` defaults to 600 seconds. The scenario timeout is 420 seconds
  by default, with 60 extra seconds for the queue job. Check the job with
  `py -3 scripts/gq status` and cancel your own job with `py -3 scripts/gq cancel JOB_ID`.
  Exit 75 means the queue wait expired, 124 a timeout and 143 cancellation.

Use an empty `--out` directory or the default `~/gothic-ai/vanilla-line/<timestamp>-<worktree>/`.
Inspect `preflight.log`, `gq.log` and `summary.json` for resources, queue timing,
revision and engine hash. The `run/` directory holds `server.log`, `game.log`,
`game/log.txt`, `game/save_slot_7.sav` and `result.json` with raw log hashes.
A pass requires all scenario checks, including quest acceptance, completion and
reload, a matching summary, model and GIVEN checks, a successful server exit,
an engine connection, a new slot 7 and unchanged user saves.

Run `scripts/tests/test_vanilla_line_windows.py` and `scripts/tests/test_gq_windows.py`
for controller and queue coverage. Only `vanilla_line` is supported by this local
Windows scenario command. The Windows queue has one display slot and does not
enforce CPU or memory limits or archive results to NAS.
