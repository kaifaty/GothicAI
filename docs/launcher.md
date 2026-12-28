# Launcher

Status: L1–L3 steps are made by 2026-10-11, the launcher is used by  `Gothic AI.app` runs the [`launcher/core`](../launcher/core/) (`gothic-launcher up`, `control`) and it runs services and games. After 11.10, the kernel learned to transmit the addresses of fast models and combat body (`llm.decider_url`, `llm.quick_url`, `llm.body_url` → `--decider-url`, `--quick-url`, `--body-url`), game - HD textures and destruction cache (`JIVAT_TEXTURES`, `JIVAT_FRACTURE`) and Inworld checks and credit balance. The "Not checked" points in the steps below with 11.10 were not rechecked. Core tests — `cd launcher/core && uv run pytest -q`.

## How it works now

V `secrets.toml` can be stored `tripo_api_key` generator 3D-models Tripo. To start the game, this key is not necessary.

The launcher uses the installed Russian or Polish edition for speech recognition and Inworld synthesis. Override the spoken language with `game.language` or `GAME_LANG` (`ru` or `pl`). Voice samples still come from the installed dub. Polish snapshots use `voices/original/pl`; the Russian snapshot directory stays compatible with existing installs. Inworld STT supports Polish. Voxtral skips unsupported languages and requires a Polish-capable fallback.

On Mac, app `Gothic AI.app`, and on Ryzen Linux application Tauri runs the Python core and it's ASR, TTS, AI server and game. The window on both systems shows settings, service readiness and log, allows you to log into ChatGPT through the system browser, select the game folder and check the microphone. The kernel selects free ports, waits for `/health` services, and stops its processes after quitting the game or launcher. Settings – `~/.config/gothic-ai/settings.toml`, keys – separate `secrets.toml`, input ChatGPT – separate `chatgpt.json`. Logs Mac remain `~/Library/Logs/GothicAI/`, Linux - `~/.local/state/gothic-ai/logs/`.

`game.dir` it can only point to the catalog with settings. With the ready base, `gothic-launcher check` shows its fingerprint. For the v10 directory, the launcher compares the profile, encoding, GOTHIC.DAT and MENU.DAT records and the selected library OU. At the Polish base, he also checks the selected font, its texture and Lobart's original voiceover. Ready-made Russian databases v8 and v9 still have a text check subtitles. At the first launch on the original installation, the launcher compares the available DAT and OU with a known edition. For the Polish original, the master allows you to continue and informs you that he will check the font and speech in the preparation of the base. The rules for the preparation of the base are given in [importation](asset-migration.md).

Supported versions of the directory specify a `native-catalog-version.txt` file next to the binary. The first line indicates the current version, the second - the minimum compatible. An old file with one line sets the exact version.

Before each run of the game from a window, `gothic-launcher up` or `play`, the kernel starts `content-convert resolve <game.dir>` after checks: first prepares the main base, then the videos. The converter is taken next to the selected executable file of the game (`paths.game_bin` or `default_game_bin`), including from the `Contents/MacOS/` dev band; there's no separate setup. When `JIVAT_BASE` is not empty, preparation is skipped; explicit `JIVAT_BASE_FINGERPRINT` also skips it outside of a personal directory Ryzen. For `game-settings` Ryzen, the converter with saved prints to services selects the finished parts and updates the pointer for the /TTS server, without importing or applying for installation. Services and games are launched after successful preparation. Each stderr line is saved in the `prepare.log` session and transmitted by existing service events: the status bar shows "Preparing the game base" and the latest progress, the log - the progress strings. The session stops the converter group via SIGTERM, then SIGKILL after the pause (on Windows - its job as a whole) and does not start the game. Non-zero code stops session with tail stderr; lack of executable converter makes error with exact path and command `scripts/build-engine.sh` (on Windows — `content-convert.exe` and `scripts/build-engine.ps1`). Warning about rollers with code 0 launch does not block.

C.P19in the game binary selects only the ready base and rollers. The first start and change of installation is prepared by the launcher or `content-convert resolve <каталог игры>`. When you change the Steam language in the same folder, the converter checks the installation files before "starting, and" Continue selects the slot using the newly confirmed edition. If there is no base, the game writes an understandable error in the log and ends with a non-zero code. Missing videos are skipped with a warning.

`gothic-launcher prepare [DIR]` it does the same thing without games and services; by default takes `game.dir`, returns the converter code. `gothic-launcher up --no-game` training does not perform `gothic-launcher check [DIR]` it is a reading-only test.

For Ryzen `scripts/ryzen.sh setup` test benchs with Mac it creates `~/gothic-ai/game-settings/` with `system/Gothic.ini` and `system/SystemPack.ini`, transfers the missing finished parts from the cache Mac cache Ryzen cross-check retain prints `~/gothic-ai/game-base.json`. If the video is not in the Mac pointer, setup warns and continues without the videos. All booths and personal game use this settings directory. `ryzen-play.sh install|update` translating `game.dir` into `~/gothic-ai/game-settings`; prints for the game environment reads the general `scripts/ryzen_game.py`, so the preparation of the base does not require installation and does not start import. Without setup, early `Run scripts/ryzen.sh setup first` error occurs before run folders, locks, and applications `gq`.  `~/gothic-ai/game` directory is no longer needed; its removal is performed separately. Details — [P18s](asset-migration.md#how-it-works-now).

P30 default switched off until full retraining (user decision 2026-11-03): launcher does not transmit `--neural-body`, fights lead native `FightAlgo`. The `llm.body_policy` setting is transmitted to the server as `--body-policy engine|service`, but only works when the server is running with `--neural-body` for the experiments.  `engine` then (by default) counts P30 in the engine without a service address; `llm.body_url` specifies a spare TCP service if the engine network is not loaded and the `service` address explicitly selects it. Optional `llm.body_net` sets the path to `.bodynet` through the `JIVAT_BODY_NET`; without it, reads the engine `~/.local/share/gothic-ai/body/nets/p30.bodynet` (on Windows `~` — `%USERPROFILE%`like `Path.home()`). Without an accessible network and service address, combat remains the native AI. Smoak still temporarily selects `service` without address; saved settings do not change.

Player voice by default recognizes Inworld STT, the backup provider — ChatGPT. Voxtral it is an option on your server; existing explicit `voice.provider = "voxtral"` is retained.  Inworld recognition and voice acting use one `secrets.inworld_api_key`: the kernel transmits it to ASR and TTS processes as `INWORLD_API_KEY`. Checking both Inworld providers checks key and credits without charge-offs; without the key shows The "key is not specified".  Voxtral is checked by `/health` of its server.

Original NPC (`tts.original_voices = true` by default): the kernel transfers the TTS folder to the game, the service itself prepares snapshots without ffmpeg and clones in the background Inworld; before they are ready, invented voices sound, progress is seen in the magazine TTS. Inworld cloning no more than two voices per minute: the first preparation of all 36 takes about 18–20 minutes, with 429, the service waits and repeats the same voice without delaying the lines.

### Ryzen (Linux)

 Linux window verification status is partial: assembly and game smook were held in a separate clone `~/gothic-ai/launcher-app/`. The first criterion of readiness is real `scripts/ryzen-play.sh update` with Mac and opening the window with the set label — **remains untested**.  `~/gothic-ai/play` and `gothic-ai.desktop` have not changed; unit-tests with replacement assembly do not replace this test.

Installation and update run with Mac via SSH alias `ryzen`:

```sh
scripts/ryzen-play.sh install
scripts/ryzen-play.sh update
```

After the merger, the user must perform this check `scripts/gq status`that the applications `ryzen-play` no, close the launcher and launch `scripts/ryzen-play.sh update` with Mac.  0 output code required: this will check the true `__prepare`, including builds in the general 30 minute limit application. Then check the binary and shortcut string:

```sh
ssh ryzen 'test -x ~/gothic-ai/play/launcher/app/src-tauri/target/release/gothic-launcher && grep "^Exec=" ~/.local/share/applications/gothic-ai.desktop'
```

`Exec=` it should indicate `target/release/gothic-launcher` without `ptyxis`. The final step is to open **Gothic AI** from GNOME applications and see the window. The first test of readiness is not closed; the actual backup path after a window build error (3 code) is also covered by unit tests only.

The general queue is set separately by the explicit `scripts/gq install ryzen` command with Mac. The personal installer does not change `~/gothic-ai/bin/gq` and `gq.profile`: before changing the clone, it checks the support for `--interactive` and in its absence prints this command.

Working content of personal installation - `~/.local/share/gothic-ai/play-content`: `install/update` transfer Mac from `~/.local/share/gothic-ai/content` only `materials/`, `meshes/` and `enabled.json` via `rsync --delete --checksum` to `play-content.incoming`, then under `play.install.lock` replaces the folder by renaming and deletes the previous folder `play-content.old`. Without the original content, the folder becomes empty. Linux-the launcher only transfers it to the game via `JIVAT_CONTENT` if there is one `materials/materials.json`; the variable is given priority, `JIVAT_CONTENT=` turns off content. The default directory on Ryzen installer does not change;  Mac content selection remains the same.

`install` repeatable. V `~/gothic-ai/play/` created git- clone `main` equally GitHub `origin`What's the repository for Mac; both activities update it through `git pull --ff-only`. Local changes in clone stop update with explanation. The game's source comes from this clone.  `RelWithDebInfo` build in `Jivat/build` uses Vulkan SDK `~/gothic-ai/body-baseline/toolchain/vulkan-1.4.341.0`; Ninja reassemble the changed files. Also, the existing utility `Jivat/ai_bridge/storygraph/build/storygraph` is going: without it on a fresh machine, the server disables the knowledge of NPC and the director. Both builds, release-assembly of the Tauri window and `uv sync --locked` for `server`, `asr-service`, `tts-service`, `launcher/core` is a single application `gq quick`: 12 streams 12 GB RAM, up to 30 minutes, no window. System packages the installer does not put.

If Ryzen not yet `~/.config/gothic-ai/settings.toml`The installer transfers from the file of the same name Mac settings of providers `reasoning_effort` and service addresses, including `decider_url`, `body_url`, `voxtral_url`, `voxcpm_url`. The paths are replaced by `~/gothic-ai/game-settings`, `~/gothic-ai/play` and `~/.local/bin/uv`; `voice.mic_device` it is not portable, the system microphone is used Ryzen. In an existing file, `install/update` only changes `game.dir` to its settings directory; other meanings and comments are retained. `secrets.toml`  `chatgpt.json` is not read or copied.

When `game.dir` points to `~/gothic-ai/game-settings`, the common launcher kernel calls `scripts/ryzen_game.py --json` from its repository and transmits fingerprints to the game's environment. This path is common to `gothic-launcher play` and Tauri windows and is maintained after the `update`. Before services preparation P19b trigger `content-convert resolve <game-settings>` with these fingerprints: selects the finished parts and updates the pointer for the server/TTSwithout importation or installation. A blank explicit `JIVAT_BASE` misses this step. The game directory selects `game.dir` regardless of the `GOTHIC_DIR` environment; explicit `JIVAT_BASE*` maintain priority. The installer checks setup before syncing content, creating directories and locking.

Linux-the window core, game session and installer use common `~/gothic-ai/play.install.lock`: while the launcher is open, including no-game or tray, `install/update` ends with a request to close it, before `git pull`, build and modify environments. The terminal session holds the lock while waiting for admission and play. While the installation or update is underway, the launch of the window or game kernel is also rejected with an explanation.

Therefore, auto-update with an open launcher writes `busy` and the installation does not touch. To prevent this from going unnoticed, the personal installation kernel (window running from `~/gothic-ai/play`) reads `scripts/ryzen-play.sh __status`: `HEAD`, the goal of auto-update according to the same rule as the `__auto` (`origin/main` obtained by the `git fetch` timer; if this commit is recorded in `play.failed`, the last `good`)assembled, is the assembly completed and the final result of the `play-update.json`. The kernel does not make its `git fetch` and the lock does not take it for this. If the installation is lagging or the assembly is not finished, the main screen and the launch error screen show a plaque above the buttons: how many changes are ahead (first parent `main`, that is, the infused PR), the last two titles, why auto-update missed, and the Refresh "and restart button remain"available:" the game on the old version is the player's choice. If the new `origin/main` didn’t pack and the auto-update rolled back, the plaque says the game is on the last working build, without a button. Without a timer set instead of a button, a prompt to perform `scripts/ryzen-play.sh update` with Mac.

The button calls `update.start`. The kernel releases its lock and launches `systemctl --user start gothic-play-update.service`, the same unit as the timer, so systemd doesn’t release two updates at once. Once in 2 with a plaque shows the last line of the unit log: waiting for `gq`, build, `uv sync`. While the update is underway, the kernel does not start the game, checks, logins and other programs from the clone: under it, checkout and environments change. If our launch merged with the already ongoing start of a timer that recorded `busy` before the kernel released the lock, the unit is launched again, no more than once. When the unit is finished, the window restarts the entire application (`restart_app`, `request_restart` Tauri): the new window and the new kernel take the lock and the `play-update.json` show the result - "Installation Updated" within 10 minutes, rollback or error. No button during the game, the lock is held as before. The window can be closed in the middle of the update: the unit will finalize itself, but while it holds the lock, the new window will not start the kernel and will "show The launcher core has stopped". The type of plaque is checked in the browser on the base kernel: `bun run dev` in `launcher/app`, scripts `?scenario=update`, `update-unbuilt`, `update-failed`, `update-manual`, `updated`, `failed-update`.

On Ryzen, the user enters ChatGPT and enters the keys of the selected providers:

```sh
cd ~/gothic-ai/play/launcher/core
~/.local/bin/uv run gothic-launcher login
~/.local/bin/uv run gothic-launcher config set secrets.inworld_api_key
# If chosen OpenAI API:
~/.local/bin/uv run gothic-launcher config set secrets.openai_api_key
```

The key team asks for hidden input. Without the required input or key, the Linux kernel lists the configuration commands and completes the launch without an exception track. For a microphone via `sounddevice`, you need a system library that the user installs on the device Ryzen: `sudo apt install libportaudio2`. While it's not there, the wrapper prints this command and only disables voice input for the current launch; play-sound stays on.

The **Gothic AI** icon with the launcher icon (channel print) is registered in `~/.local/share/applications/gothic-ai.desktop` and is available in applications GNOME. `install/update` collector release-window Tauri clone-through `scripts/build-launcher.sh`; if there is no Bun, the 1.4.3 version is downloaded with the SHA-256 fixed check prior to installation in `~/.local/bin`, `bun.lock` is saved. The mismatch of the amount stops the installation of Bun with the explanation. After successful assembly, the icon opens the application. Until the binary is available or the first window build fails, the terminal run through Ptyxis and [`scripts/ryzen-play-session.sh`](../scripts/ryzen-play-session.sh) is left to make the game available. If the game is not running properly or not, the terminal will show the cause and wait for `Press Enter to close this terminal` only if the terminal is not running at zero stdin — TTY; without TTY waiting.

The window works in the current GNOME session Wayland/Xwayland, the icon in the tray - through AppIndicator. During the game, the main window is hidden; the menu of the icon allows you to open it and exit. Closing the main window on Linux while playing asks if to stop the game and exit: confirmation completes launcher, game, services and `gq` application, cancellation leaves window and game open. Without a game, the window closes immediately;  Mac retains the previous departure to the menu bar. Folder selection uses system dialog, folder opening – system file manager, ChatGPT input – system browser (Firefox on the file Ryzen).

 Ryzen window during fake LLM check, no voice input or voiceover:

![Launcher Gothic AI on Ryzen](../launcher/app/screenshots/ryzen.png)

The Play "button" and the terminal wrapper use a common core session mechanism: current `DISPLAY`, NVIDIA Vulkan ICD, on sound and check `libportaudio2`. The game is full screen, the sound goes to output PipeWire by default; continue button loads the last save, if not – the menu opens. Installation settings – `~/gothic-ai/game-settings`, ready-made parts of the base are selected from prints `~/gothic-ai/game-base.json`; HD-textures – `~/gothic-ai/hd-textures/textures`, binary — `~/gothic-ai/play/Jivat/build/jivat/Gothic2Notr`. The game settings and saves remain in `~/.local/share/gothic-ai/game/`, session logs - in `~/.local/state/gothic-ai/logs/<время>/`.

While the game is going on, the `gq quick --interactive --display-exclusive` order holds all the slots of the window (`окно=все`): 8 streams, 8 GB RAM, 3 GB VRAM, up to 6 hours. It waits for the current games to finish and shows in the window or terminal who is waiting for it;  `batch`, training and `quiet` without windows do not delay the start. `CPUWeight=1000` gives the game and its services priority over the usual applications, the kernels live-services `0,1,16,17` remain free. More on the exclusion of admission — [turn gq](compute.md#queue-gq). Withdrawal from the game, confirmed exit from the launcher or its fall stops only the processes of the session and releases the application.

Checking without requests to models: on the desktop Ryzen run `~/gothic-ai/play/scripts/ryzen-play-session.sh --smoke`. It causes `gothic-launcher play --smoke` and the same `Control.session_start` as the window: fake LLM, new game without ASR/TTS, decider, fast model and body. With `gothic-launcher control`, this launch is set by a string `{"id":1,"method":"session.start","params":{"mode":"new","smoke":true}}`. The saved settings are not changed. The kernel reports the `/health` (`health_url` in a session event); after the game is connected, the answer is `"game": true`.  stdin `control` closing checks shell completion. Additionally, `scripts/gq status` with Mac and the sound stream of the game in `pw-dump` are checked on the Ryzen. Autotests: `cd scripts/tests && python3 -m unittest -q test_ryzen_play test_ryzen` and `cd launcher/core && uv run pytest -q`.

### Windows

Status: Pre-assembly – assembled and undergoes modular tests in CI; the game, graphics and microphone on the real PC are not checked. Verification of the version 0.1.1 on a gaming PC for this assembly with the preparation of the base of P19 none. There is no Tauri window on Windows, only the core. The assembly checks job `windows` in `.github/workflows/release.yml` (`windows-2022`), only when manually started before release  PR does not build Windows (user decision 2026-10-31), so the Unix -only code in main can break it quietly until the next run. `scripts/build-engine.ps1` assembling a MSVC bridge game, a `content-convert.exe` series (goal dependency of the game) and `storygraph.exe`; CI launcher `content-convert --self-test`It's waiting for non-zero code and "no ready base"from `content-convert resolve` empty folder  2 code from `setup --check` without complaints about unassembled game and JSON code with 1 code from `gothic-launcher check` empty folder. `scripts/windows/package.ps1` puts the game and converter with DLL build, C++ runtime next to it  `uv.lock` services and `uv.exe` -enabled source codes and licenses verify x64 and import DLL. By default (`release: none`), the archive remains on the runner;  `release: draft` or `prerelease` archive, manifest and `SHA256SUMS` leave the artifact in job `release`, and it puts them in a Linux release ([release](development.md#release)): a draft that, after verification, is published as prerelease, or immediately prerelease. The player runs `Setup-GothicAI.cmd` (Python and wheels via uv, the game folder from Steam or selections `gothic-launcher setup`: only when you first set up a profile without its servers is ChatGPT for the brain Inworld for recognition with ChatGPT and Inworld TTS-2 with original voices, without fast model and body service; reconfiguring saves the player's choice;  Inworld key hidden input, ChatGPT input in the browser) and `Start-GothicAI.cmd` (`setup --check`, then `up --continue`; the first preparation of the base and rollers goes to the services). If `Data` has mods, `Prepare-GothicAI-Game.cmd "<папка Gothic II>"` (`scripts/windows/game_profile.py`) only makes a profile with the original archives once hard links to them and junction on `_work`, `system`, `Miles` in `%LOCALAPPDATA%\GothicAI\profiles` (on another drive next to the game), then `game.dir` points to the profile; game and Mod files are not changed, the original archive is clearly called compressed or missing. `Check-Microphone.cmd` only reads the Windows resolution on the microphone, mute and default input device volume and tells you what to fix. [Player's instruction](../START_HERE.ru.md).

 Windows differences: each process starts suspended in its job object with `KILL_ON_JOB_CLOSE` (`winproc.py`); the stop completes job entirely, and the death of the launcher, even from the task manager, completes all the trees.  `launcher.json` Castle and Token Update Lock ChatGPT — `msvcrt.locking`; the token record repeats `os.replace` while the file is held by the reader. Ctrl-C comes through `signal.signal`. Logs - `%LOCALAPPDATA%\GothicAI\Logs`, engine base - `%LOCALAPPDATA%\gothic-ai\base` (`basestore.cpp` on `LockFileEx`), settings login and save in the same `~/.config/gothic-ai` and `~/.local/share/gothic-ai` profiles; cache of destruction and the default battle network engine also searches for `%USERPROFILE%`. The kernel sets itself and all its processes `JIVAT_BASE_CACHE` with the physical path of this base, if the variable is not specified: otherwise, base selection assistants Python seek `~/.cache`. The engine’s base pointer writes in UTF-8 and in Windows path format as it is read by assistants; their base lease is a common `LockFileEx`, so cleaning the cache with the engine doesn't remove it. The kernel transmits `STORYGRAPH_TOOL` to services and `PYTHONUTF8=1`. An application from a MSIX package (such as an agent shell) can redirect a `%LOCALAPPDATA%` record to its folder: then the base prepared from it is not visible to a launch from Explorer. Install and run the first time from a regular window, or ask both launches the same `JIVAT_BASE_CACHE`. Tests `cd launcher/core && uv run pytest -q` (Windows — `test_windows.py`, POSIX- tests are skipped) `cd libs/chatgpt-auth && uv run pytest -q` and `uv run --project launcher/core pytest -q scripts/tests/test_windows_game_profile.py`.

### Prebuilt Linux archive

Status: Pre-assembly – is collected and tested in CI (job `linux` in `.github/workflows/release.yml`, `ubuntu-22.04`, GCC 13, libstdc++ and libgcc statically); game, graphics, sound and microphone on a real Linux computer not verified.  x86-64 and glibc 2.35+ (Ubuntu 22.04+, Debian 12+, Fedora 36+, SteamOS 3), driver Vulkan; there is no Tauri window in the archive, only the kernel and terminal. Assembly, inspection and packaging — [development.md](development.md#prebuilt-linux-archive). Player launches `./Setup-GothicAI.sh` at the root of the archive (`scripts/linux/common.sh`): finds `uv` (at first `tools/uv/uv` archive, then `PATH`, otherwise shows the official installation command and comes out with the code 2 — `curl | sh` itself does not)run requires `libvulkan.so.1` over `ldconfig -p` (otherwise, driver commands for apt, dnf, pacman and 2)code, without `libportaudio.so.2`, warns that there will be no microphone, and continues to; without the collected game and without the source says "archive incomplete" (code 2).  `uv sync --locked` of four projects and `gothic-launcher setup` with `--game-dir`  `--change-key`;  3 asks for a path to Gothic II in the terminal and repeats. Re-start saves the player's choice as Windows. `./Start-GothicAI.sh [--new]` — `setup --check`, then `up --continue` or `--new`;  0 and 130 codes are the usual output, otherwise the path to logs `~/.local/state/gothic-ai/logs`.  Linux kernel hints are called `./Setup-GothicAI.sh` if the kernel is running from the archive (there is `Setup-GothicAI.sh` nearby, there is no `Jivat/CMakeLists.txt`), otherwise the former is the same as the previous kernel `gothic-launcher setup`.  `find_games` 's Linux game folder is searched in Steam `~/.steam/steam`, `~/.local/share/Steam` and Flatpak `~/.var/app/com.valvesoftware.Steam/.local/share/Steam` together with their libraries `libraryfolders.vdf` (also in the game under the Proton)and in `~/Games`;  Mac and Windows search has not changed. `up`  Linux is without `gq`: only a window and a personal installation session are needed Ryzen. Tests: `launcher/core/tests/test_checks.py` (Steam search on Linux), `scripts/tests/test_linux_package.py` (packaging failures). [Player's instruction](../START_HERE.linux.ru.md).

`./Check-Microphone.sh` (`scripts/linux/microphone_check.py`) checks PortAudio (`libportaudio.so.2`), the default input device and `Microphone` format support (`16 kHz`, 1 channel, `int16`) via the locked `server` `sounddevice` dependency without recording audio or changing system settings; normal launch without a microphone stays unchanged.

Linux Archive Restrictions: No profile without mods (`Prepare-GothicAI-Game.cmd` on Windows); with mods, the player points to a clean copy through `--game-dir`. `./Check-Microphone.sh` verifies PortAudio, default input device and format support only (not volume, mute, signal level or speech recognition). Build under macOS - a separate task.

## Goal

AI game is run with a single button like a regular app. No need for terminals, assembly commands and editing `.env`. Settings and keys are entered in the window, and you can see what services are working there.

The kernel takes over the launch of `gothic-asr serve`, `gothic-tts serve`, `gothic-ai serve` and `Gothic2Notr -g …`.

## Decisions taken

| Question | Solution |
|---|---|
| For whom | First version for the author: macOS  Apple Silicon. Windows and give to other players later |
| Shell | Tauri 2. Interface on Vite, TypeScript and Svelte |
| Logic | Python-kernel `gothic-launcher` in `launcher/core`. It is responsible for setting up, checking, starting and stopping processes. The shell (`launcher/app`) shows the window and communicates with the JSON kernel via stdin and stdout |
| During the game | The window goes into the menu bar. The icon opens the panel with the state of services and a magazine |
| Log | Player and NPC lines, NPC actions, voice and voice failures, service restarts. The server writes them in lines `JOURNAL {json}` (`serve --journal`) |
| Where do the components come from | From the repository. Services run through `uv run --project …`, the game is run from `Jivat/build`. Code edits are picked up without reassembling the launcher |
| Signed |  Apple Development personal certificate, his name in `GOTHIC_SIGNING_IDENTITY`  `.env`. Developer ID notarization will be required when others need the app |
| Where's the settings | `~/.config/gothic-ai/settings.toml`. Keys lie separately in `~/.config/gothic-ai/secrets.toml` with 600 rights, next to tokens ChatGPT |
| Services | Almost unchanged. The kernel gives them the settings with flags and environment variables they already understand. `.env` remains to be launched from the terminal |

## Why is that

- **Python-nucleus.** Entrance to ChatGPT, LLM check, microphone check and data parsing of the game are already written on the Internet Python. The kernel calls this code directly, rather than repeating it to Rust or TypeScript.
- **Tauri signature.**
  - macOS access the microphone to the application that started the process. So now the terminal is asking for permission.
  - Microphone writes AI server. He's a descendant of the launcher, so the launcher gets permission. For this purpose, `Info.plist` requires `NSMicrophoneUsageDescription` string, and hardened runtime requires the right string `com.apple.security.device.audio-input`.
  - Permission tied to signature. With ad-hoc, the signature is reset after each build. With Apple Development or Developer ID certificate, it is stored macOS Verifies id Applications and Certificate, Not a Hash of Build.
- **Components from the repository.** The player is still single and he has his own Mac. Built-in Python and build the game in CI does not give him anything, and this is a separate stage of work. Search components collected in one place of the kernel, then switch it to the built-in.
- **stdin and stdout instead HTTP.** A network port with a token is not needed, and the CSP window does not open anything out. If the shell closes or falls, stdin closes at the core, and it stops the game and services: separate tracking of the parent is not necessary.
- **Keys in the file.**  ChatGPT tokens are already in the file, so Keychain for API keys alone adds almost nothing. If you switch to Keychain later, the keys will store the shell: it has a permanent signature, and the Python installed via uv, it changes with the version, and macOS will again ask for access.

## Design

```
Gothic AI.app / Gothic AI Linux (Tauri, launcher/app)
 ├─ window: master of first launch, screen, play, trigger, setting
 ├─ menu bar icon and panel: state, while the window is hidden
 ├─ system-function: folder-picking, Finder / file manager Linux, copy-on-system
 └─ gothic-launcher control: daughter-process, JSON-line stdin and stdout (control.py)
     ├─ setting: settings.toml and secrets.toml, scheme pydantic (it's the window field)
     ├─ checks: game-filler, provider, model
     ├─ Linux: linux_session.py — joint-station gq window play; wait-in → processes
     ├─ preparation: neighbouring content-convert resolve <game.dir> → prepare.log window progression
     ├─ processes: asr → tts → server → play
     ├─ journal: line JOURNAL server-out
     └─ logic: ~/Library/Logs/GothicAI/ (Mac), ~/.local/state/gothic-ai/logs/ (Linux)
```

The kernel works without a window: `gothic-launcher up` prepares the base and picks everything up with one command from the terminal see (below. README); `gothic-launcher prepare [DIR]` it just prepares the base and rollers.

### The Play "button"

1. The kernel selects free ports for three services and after checking prepares the base and rollers through the neighboring `content-convert resolve <game.dir>` (pass and error rules - above). Ports are held until the end of the session to restart the service to the previous address.
2.  ASR and TTS are enabled. The core is waiting for them to be ready.
3. AI server is launched:
   - always with `--no-console`, `--port`, `--game-dir`, `--llm`, and `--model`;
   -  `--asr-url` and `--tts-url` when voice and voice are enabled, otherwise with `--no-voice` and `--no-tts`.
4. Game's on the run:
   - default work folder — `~/.local/share/gothic-ai/game/`. The Polish edition uses the `saves/pl/` subdirectory in the selected work folder, so its normal and fast saves, `Gothic.ini` and `log.txt` are stored separately;
   - flags `-g <папка игры>` and `GOTHIC_AI_URL`;
   - `JIVAT_TEXTURES`, if there are clear textures of characters in `~/.local/share/gothic-ai/hd-textures/textures` (`scripts/hd-textures.sh`);
   - "Continue" selects the latest save of a supported version for the current edition program Gothic II. Preservations without publication mark are available in the Russian version. After the first preparation, the launcher compares the choice by ready base. For independent games, a compatible version of saving is enough;
   - `-devmode` only when the developer is in the mode.

   Only on Mac, the game is run through an executable file inside `Jivat Dev.app` (`scripts/make-dev-app.sh`, it is called by the launcher build script). So she has her own name and Jivat badge in Dock. If there is no package, and also on Linux, `Gothic2Notr` is run from build.
5. If the game is closed, the kernel stops all services. If the service fell during the game, the kernel restarts it with pauses 1, 2, 4... with, and the game reconnects itself: the bridge repeats attempts every 0,5–3 s the help of the kernel.
6. If the launcher is stopped (Ctrl-C, closed terminal), it stops everyone. Each process lives in its own group, the signal goes to the whole group: so does the service that `uv run` launched by its descendant.
7. Closing stdin when Tauri shell exits or falls stops the session. If the kernel itself (`kill -9`) is killed, the next run finds the remaining groups in `~/.local/share/gothic-ai/launcher.json` and stops the kernel. The same file, while it is blocked, does not allow the second copy to run.

**Service availability.** ASR, TTS the server responds to `GET /health` on its port (`process_request` in the port websockets):
- ASR: `{"ok": true, "service": "gothic-asr", "providers": [{"name": "inworld"}, {"name": "chatgpt"}]}`;
- TTS: the same, but the provider has `"ok"`: `false` while the fallen provider waits for background checks;
- server: `{"ok": true, "service": "gothic-ai", "game": true}`, where `game` is connected to the game.

The core is waiting for these answers before the game launches. During the game, it interviews them once in 3 with and reports changes: the provider dropped or returned, the game is connected or disabled. The same statuses will show the main screen.

**PATH.**  Dock applications are given PATH without Homebrew and `~/.local/bin`. Therefore, the path to `uv` kernel is looking for explicitly (`~/.local/bin/uv`, `/opt/homebrew/bin/uv`) or takes from settings. The shell starts the core the same way.

## Settings

All settings are described by one pydantic circuit in the kernel. The window builds a shape on it: the circuit is given as JSON Schema with names, descriptions and the mark "secret". The new parameter is one line in the diagram.

| Section | Fields | What's getting the process |
|---|---|---|
| Game | game folder, developer mode, chat scale | `-g`, `--game-dir`, `-devmode`, `GOTHIC_AI_CHAT_SCALE` |
| Brain NPC | backend (`chatgpt`, `openai`, `local`), model, address API, reasoning effort; fast-model address (decider);  Gemma (combat lines on/off, address; empty-server decider); key OpenAI | `--llm`, `--model`, `--base-url`, `--reasoning-effort`, `--decider-url`, `--quick-url`, `--no-quick`, `OPENAI_API_KEY` |
| Player's voice | on/off, provider (by default Inworld) and spare (ChatGPT), shared with voice key Inworld;  Voxtral address on your server, microphone | `--provider`, `--fallback`, `INWORLD_API_KEY`, `GOTHIC_VOXTRAL_URL`, `--mic-device`, `--no-voice` |
| Voiceover NPC | on/off, provider and spare, VoxCPM2 address, volume; key Inworld | `--provider`, `--fallback`, `GOTHIC_VOXCPM_URL`, `--loudness`, `INWORLD_API_KEY`, `--no-tts` |

When you first run the kernel suggests taking values from `.env` to the root of the repository. Keys are cut from logs and error reports.

## Window

**Master of the first launch.**
1. **Game.** Launcher searches for the game in Steam (`libraryfolders.vdf`) libraries or asks for a folder. The master checks the archives of the addon "Night of the Raven", scripts and subtitles of the supported edition. After the first preparation of the Polish installation, he also checks the source font, texture of letters and Lobart’s voice.
2. **Brain NPC.** Sign "in via ChatGPT"(button into the) browser or key API. The "Check" button sends one line to Xardas and shows the delay.
3. **Player's voice.** Options: off, Inworld (default), Voxtral on your server, ChatGPT, key OpenAI. Default spare — ChatGPT. The Inworld common key field is shown for recognition and voiceover when selected Inworld;  Voxtral address – only when selected by primary or backup recognition. Microphone selection and level indicator. The "Say a Phrase" button shows the recognized text.
4. **Voiceover NPC.** Options: subtitles only, Inworld, VoxCPM2 on your server. Button "Listen to Xardas".

**Main screen screen.**
- play "and" Continue "buttons" with the last save number and time;
- three statuses: Brain, Voice, Voice; everyone can see which provider is working now and which spare;
- links to the current launch logs and the "Collect Report" button: zip logs without `secrets.toml` keys, `chatgpt.json` tokens and strings `Bearer <токен>`.

**Settings** — the same steps of the master, but in tabs. The section "Advanced": the developer mode, the path to `uv`, the addresses of their servers.

**Registration.** Dark stone and parchment. Font with Cyrillic alphabet and license OFL (Cormorant, Old Standard TT) is in the application. Background can be taken from your copy of the game: textures menu from the `Textures.vdf`.

**Icon** —  YouTube channel logo: red wax printing from our "G".  48 px – photo of printing on parchment, as on a channel avatar;  16–32 px – flat print from a brandbook on the same parchment. Tile holds a macOS: 824 px grid with 184 rounded on canvas 1024. In the Mac menu bar – template: print silhouette with cut "G", in the Linux tray – color flat printing. All files `src-tauri/icons/` collector [`icons-src/build.py`](../launcher/app/icons-src/build.py) from two sources next to him; team at the beginning of the script.

## Plan and log

2026-12-06. The launcher opens the settings with the Tripo key and saves it when writing the other settings.

2026-12-06. The launcher passes the stock edition to the AI voice services, including after first-run import. Inworld diagnostics follow the conversation language (#2074).

2026-12-06. Diagnostics recognizes Russian and Polish editions. For the Polish edition, the launcher checks programs, subtitles, font and Lobart's voice. Polish slots are stored in `saves/pl/`. "Continue" checks the program mark in saving, including after the first preparation of the installation.

2026-12-05. Launcher accepts ready-made databases v8 and v9 with the text of Russian Gothic and checks the Cyrillic alphabet according to the announced format of the subtitles library.

**2026-11-08 —  Linux archive and one workflow release.** Hand-held workflow release Windows common `release.yml` (`name: Release`):  `windows`, `linux` and `release` (`none`/`draft`/`prerelease`), job `windows`, `linux` and `release`, `release` only, archives between job artifacts for the day, one release with a shared `SHA256SUMS`. Job `linux`  `ubuntu-22.04` collects `scripts/linux/build.sh` (GCC 13, static libstdc++ and libgcc, Vulkan SDK LunarG with SHA-256)reconciliation, packs `scripts/linux/package.sh`; entry point `Setup-GothicAI.sh` and `Start-GothicAI.sh`; `find_games`  Linux searches for Steam, Flatpak and their libraries. Locally verified `bash -n`, shellcheck, actionlint, Steam search tests and substituted packaging `readelf`. On GitHub, both platforms with `release: none` were built converter and launcher checks and packaging ([run 42496910579](https://github.com/kaifaty/GothicAI/actions/runs/42496910579): Linux 14 min, 61 MB; Windows 20 min, 56 MB). On the way found: layout Linux SDK (loader in `lib/VulkanLoader/lib`), false alarm `-Wrestrict` GCC 12 (Therefore GCC 13 from PPA),  `initializer_list` in `testbench.cpp` and the trap of apt reading `g++-13` as a regular expression. Windows  `main` has not been released before because of three engine changes GCC/Clang ([#1005](https://github.com/kaifaty/GothicAI/pull/1005)).  `release` (Draft and General `SHA256SUMS`) has not yet been launched on GitHub.

**2026-11-01 — missed update can be seen in the window Ryzen.** The launcher was opened 4 h 50 min, 19 auto-renewal launches in a row gave `busy`, installation #702And a new game of 22:56 I have already corrected the error. The user chose a plaque with a button, without automatically updating the idle window and without a question before "Play". Core and `__status` — [PR #728](https://github.com/kaifaty/GothicAI/pull/728): common with `__auto` function of the goal, checking times in 60 s, `update.start` with release of the lock, questioning the unit and one repeat of the old `busy`; 151 kernel test 20 test `test_ryzen_play` passed. Window: plaque on the home screen and error screen, build progress, restart the application `restart_app`; `svelte-check`, `cargo check` on Mac and six scripts of the front kernel in the browser. Unchecked: Pressing a button in the real window on Ryzen and restarting Tauri with a reassembled binary on Linux is the first live check after the merger, with the consent of the user.

**2026-11-01 — channel-logo icon.** Candle replaced with a print with "G" from the YouTube avatar: app `icon.icns`/`icon.ico`, menu bar icon and trey Linux (now his `tray-linux.png` instead `128x128.png`). How macOS 27 draws the new `icon.icns`, tested through `NSWorkspace` on a trial bundle  64 px tile without gray substrate, like the old icon; in 16–32 px, the system equally puts both the former and the new in the light frame. Windows assembly and installation in `/Applications` were not started; Linux-the new `include_bytes!` build has not been tested.

**2026-10-31 — tokenless ChatGPT.** "Collect a report" hides, in addition to the keys `secrets.toml`, `access_token` and `refresh_token` from `chatgpt.json` and any string `Bearer <токен>`: so the token that the server could write to the journal, does not leave with the report ([T2](threat-model.md#threats-and-current-status)).

**2026-10-31 — Windows from #548 top-up main.**  MSVC-build, job objects core, locks and command files of the author are saved ffring.  `setup` profile is only used without the previous `settings.toml`: ChatGPT brain, Inworld recognition with ChatGPT spare and original voices Inworld; reconfiguring saves the player's choice. The Windows build was run once on this PR, then the `pull_request` trigger is removed: workflow is only manually run before release (user decision). She immediately found a new main code that MSVC had not collected: `std::stable_sort` contacts with Jolt alignment in `collisionworld_melee.cpp`, fixed `_ENABLE_EXTENDED_ALIGNED_STORAGE`; second-run.

**2026-10-29 — P19b: Pre-launch preparation.**  Mac window, Linux session via `gq` worker  CLI uses the overall `content-convert resolve <game.dir>` step before the game starts.  `gothic-launcher prepare [DIR]` command added without services and games. The progress of stderr is transmitted to the existing status and window log and stored in the `prepare.log`; error and preparation stops do not allow the game to start. Non-empty `JIVAT_BASE`/`JIVAT_BASE_FINGERPRINT` skip step; `check` read and explain the preparation of the launcher. Step checks – fake neighboring converter in `launcher/core/tests` and hand-held `prepare` ready-made base without running the game.

Checked out P19b: `cd launcher/core && uv run pytest -q` — **112 passed**, **16,83 with**; `ruff check src tests` — code **0**. `bun run check` — **109  0 errors and warnings**; `bun run build` — code **0**. Mac: `gothic-launcher prepare "/Volumes/DevSSD/Dev/games/Gothic II"` with a neighboring converter assembled - code **0**, **2,720 with**; base base and rollers selected from ordinary `~/.cache/gothic-ai/base`, without import. Sandbox banned import and deletion of cache data, `JIVAT_BASE_STORE=` disables publication;  mtime **111 665** cache data files before and after matching. Two cleaning warnings caused by sandbox banning mtime from updating finished parts catalogues; choosing both parts successfully. Game and services on Mac did not start, the real storage did not change.

**2026-10-29 — P18d: ready base without installation.** `game.dir` allows a catalog with settings only; `check` checks the print and Russian OU base through the same byte with the server /TTS assistant. The baseless installation retains the first import, the absence of both sources gives an instruction to specify the installation once. Core Tests – **93 passed**, one run; strace `gothic-launcher check` — **1200**  **0** within the game catalogue. Ryzen/e2e and the `game-settings` bench tested separately in [journal18s](asset-migration.md#plan-and-log); personal attitude has not changed.

**2026-10-28 — P30 default-engine.**  `llm.body_policy` (`engine`/`service`) and optional `llm.body_net`; settings are transmitted to the server and the game. `llm.body_url` remains a backup.  `.env` understands `GOTHIC_BODY_POLICY` and `JIVAT_BODY_NET`.

**2026-10-22 — personal installation content Ryzen.** `install/update` synchronizes the included Mac set to a separate folder via incoming and a replacement under lock; Linux-kernel passes the way to play. Coverage – `content_env`, rsync and folder replacement tests with free and busy lock; the live installation is checked by the user.

21  2026: Inworld added to speech recognition and selected by default for player voice with spare ChatGPT. ASR receives a Inworld key shared with the voiceover and the same key and credit check; explicit Voxtral settings are retained. The wizard, settings and moki are updated, the Voxtral address is only shown when selected by the primary or secondary provider.

21 october 2026, accidental closing protection: on Linux, the main window closing during play triggers existing exit confirmation. Cancellation saves session; stoppage of the game, services and applications occurs after confirmation.  Mac behavior hasn't changed.  `cargo check` on Mac and release build on Linux. GUI- fake LLM confirmed that after `WM_DELETE_WINDOW` and cancellation, the game and the same application continue to work; after confirmation – 0 from 13 processes, `cancelled` request, server stopped. No-game closure leaves 0 out of 6 processes. OBS kept going. [Confirmation shot](../launcher/app/screenshots/ryzen-close-confirm.png).

21  2026, re-review: existing install-lock is held for the entire life of the Linux core window, including downtime and service shutdown. Added checks for `Control` queuing from wait to start and lock retention during session.  Linux status is specified as partial: the real `update` and the launch of the established shortcut remain with the user after the merger.

21 october 2026, Launcher Review: Enter Wait Restored in Backup Terminal Launch After Error; added checks of occupied lock, non-zero output, PortAudio installation hints and normal mode `continue`. The Bun download is fixed to the 1.4.3 version and SHA-256; the damaged archive is rejected before the files are written. GUI-the checks were not repeated, the `play` and label were not changed.

21 october 2026, re-check freshen `main` corrected X11 autorepeat (#339) and the game out (#342); the journal conflict is resolved with both records being preserved. In its own clone `launcher-app` on Ryzen reassembled engine, `storygraph` and window. The New "Game button" in the real window, with fake LLM and ASR/TTS turned off, gave the `game: true`; the application held `окно=все`, `CPUWeight=1000` and 6 hours limit.  PipeWire stream matched via `Node.client.id` with PID gameplay `Client`. Main window (`WM_DELETE_WINDOW`) shutdown stopped the application, game and server: 0 from 13 processes, application cancelled, status file empty, `/health` no longer responds. OBS he continued to work the same way PID. After the merger, 56 tests of the kernel and 54 scripts were passed. [Window shot](../launcher/app/screenshots/ryzen.png) saved in the repository;  `play` and its shortcut have not changed – the user will execute `update` after the merger.

21  2026: Tauri window added to Linux with AppIndicator, system dialogs and file manager; build included in personal `install/update` with terminal backup start. The window and terminal wrapper use a common `gq` session, show the wait for busy windows and release the application at the end of the shell.  55 tests of the core, 9 tests of the Linux session were tested after refinement of the cleaning 54 script test `cargo check` on Mac and release-Assembly on Mac and Ryzen.  Mac local build disabled Apple API environment variables: otherwise Tauri tried notarizing the ad-hoc signature. In a separate clone of Ryzen, the window is triggered smock `control` with fake LLM confirmed `game: true`, exclusive window 6 hours `CPUWeight=1000`. The sound check must be repeated PID native OpenAL-flow PipeWire located at `Client` via `client.id`and not necessarily `Node`. Installing the new version via `update`, a full smoke and window shot remained unverified: the user resumed the game session, so new windows did not open. The clone that's been installed remains on `main`.

20  2026: On Linux, key retention (T for voice) no longer turns into a stream of short presses. X11 the default is to send a false KeyRelease before each autoplay, and the game typed the letter T instead of writing it; Tempest includes `XkbSetDetectableAutoRepeat`, and without its support discards the pair KeyRelease/KeyPress with one time. The replay comes as KeyRepeat as on macOS.

20 october 2026, personal setup review: removed the record of the general queue and its profile, added `--interactive` verification and mutual exclusion of updates with the game session through the existing lock. Mac-the microphone is not transferred to the settings Ryzen.

20  2026: Installation and update of a personal game on Ryzen with Mac,  GNOME icon with Ptyxis, Linux kernel path and check for input/keys. The session holds an interactive `gq` exclusive bid, plays with the sound and continues the last save. For verification without models added `up --smoke`; if there is no PortAudio, the voice is turned off for one run.

- **L1 "One team".** 🟡 2026-10-11, it's working with real play, `launcher/core`. There is one check left (below).
  - Do it:
    -  `gothic-launcher` core: settings scheme, `settings.toml` and `secrets.toml`, import from `.env`;
    - starting and stopping processes with port selection, restart and logs;
    - `GET /health`  ASR, TTS and server;
    - team `gothic-launcher up`.
  - Ready when:
    - one team raises services and play with voice and voice;
    - after the game is out, there is no process left;
    - if you kill TTS through `kill -9`, it restarts, and the next line sounds like this;
    - autotest core takes place on fake services.
  - Verified:
    - 21 autotest of the core on stub processes: start order, restart without group residues, service failure at start, stop with SIGKILL for those who ignore SIGTERM, statuses, second copy, remnants of the killed launcher;
    - `gothic-launcher up` with real services and a stub instead of a game. Services are ready for 0,3–2 s After `kill -9` python TTS it restarted through 1 s After the release "of the"game, after Ctrl-C and after the `kill -9` launcher with the next launch, there was no process left.  Inworld key was not logged.
    - `gothic-launcher up --continue` playful. Services are ready for 2 c, the game downloaded `save_slot_1.sav` from its folder and connected via 3 with the game. The phrase is recognized by Voxtral for 0,49 with after the release of the key. Xardas responded aloud with a voice of Inworld, the first sound through 0,26–0,51 since the line. After the game, all services stopped.
  - Unchecked: Line sound after `kill -9` TTS in the middle of the game.  TTS restart tested with real service but no game.
- **L2 "Window".** 🟡 2026-10-11, code, `launcher/app`. There is still a check with the game (below).
  - Do it:
    - API kernels: settings, checks, start-up, event flow and logs;
    -  Tauri application with wizard, main screen, settings and logs.
  - Ready when:
    - with an empty `~/.config/gothic-ai/` (old postpone) the wizard brings to the game without a terminal;
    - the statuses on the main screen change if the GPU server is stopped.
  - Done:
    - server (`serve --journal`), `llm-test --json`;
    - kernel: checks of the game folder (archives, add-on, Russian lines in OU.BIN) and providers (entry to ChatGPT, `/health` Voxtral, port VoxCPM2, list of votes Inworld; no subscription)limit, `control` protocol, keyless error report;
    - application: four-step master, main screen with readiness, game screen with magazine, launch error screen, tab settings, icon and panel in the menu bar; the window goes to the menu bar when the game starts and returns when it is closed.
  - Verified:
    - 26 kernel autotests (5 of which is the `control` protocol with a session on stubs) and 50 server tests;
    - the assembled `Gothic AI.app` runs the kernel, the main screen shows the real checks: input is made, Voxtral and Inworld are available, game is found, save 1;
    - after leaving the application, there is no kernel or services;
    - all screens are clicked in a browser with a fake core (`src/lib/mock.ts`): wizard, launch, log, switching voiceover to a spare, stop, start error, settings, panel.
  - Not checked:
    - play through the window: start, leave to the menu bar, magazine with live lines, return window;
    - hollow-hander `~/.config/gothic-ai/`;
    - statuses when the GPU server is stopped.
  - Moved to L2b: checking the microphone and "Listen to Xardas" in the master, searching for the game in libraries Steam.
- **L2b "Checks in the master".** 🟡 2026-10-11, code.
  - Done:
    - **Microphone.** Device Selection (`gothic-ai mics`) and Verification: The kernel picks up a temporary ASR service with the same settings as the game and launches it `gothic-ai voice-test --json`. The window shows the signal level during the recording, the text recognized on the fly, the result with the provider and the delay. If there is silence, the window tells you where to allow the microphone. The microphone is written by a descendant of the launcher, so macOS asks for access to the phone "Gothic AI".
    - **"Listen to Xardas".** Temporary TTS service and `gothic-ai speech-test`: The line is synthesized with the same id and voice description as the game and plays as the synthesis progresses. Inworld he does not create a new voice, but takes a ready-made one.
    - **Search for a game.** Libraries Steam (`libraryfolders.vdf`), Steam and GOG bottled CrossOver and Whisky, `~/Games`, `/Applications`. The master offers the found copies until the folder is selected. A copy, put manually in another place, the search will not find: it is chosen by yourself.
    - The temporary service is recorded in `launcher.json` in the same way as a session: the second copy will not start, and the remnants after the killed kernel will stop the next run. While the game is going on, the checks are not running.
    - Fixed: The first master closed as soon as the game folder was selected.
  - Verified: 30 core tests (voice and voice checks on stubs: level events, temporary service stop, failure during the game and with voice off), 50 server tests; `voice-test --json` test-recorded and fake ASR; `speech-test` fake TTS; screens in a browser with a fake kernel.
  - Unchecked: Real microphone recording and Inworld voice through window.
- **L3 "Annex".** 🟡 2026-10-11, code is ready, the application is in `/Applications`.
  - Do it:
    -  Developer ID and hardened runtime with microphone rights;
    - badge, design, prohibition of the second copy;
    -  `scripts/build-launcher.sh` build script, installation in `/Applications`.
  - Ready when:
    - macOS asks for access to the microphone once, and after reassembling the launcher, the permission remains;
    - after the launcher closes, there are no processes left, even if it is closed during the game.
  - Done:
    - `scripts/build-launcher.sh`: release-assembly, `GOTHIC_SIGNING_IDENTITY` signature, signature verification and microphone rights, installation in `/Applications`. If the launcher is launched, the script does not replace it, so as not to interrupt the game;
    - hardened runtime with `com.apple.security.device.audio-input` (`Entitlements.plist`);
    - your application menu: "Exit" by Cmd+Q and edit commands for input fields; the icon in the menu bar by right click of the "menu" Open "and Out";
    - when you leave the game, asks: "Stop the game and get out?". This is the case with Cmd+Q, Dock and the icon menu;
    - the game is launched from `Jivat Dev.app` with an icon Jivat;
    - release-profile assembled without strip: dyld of this macOS does not load cropped dylib procedural macros ("mis-aligned LINKEDIT string pool").
  - Verified:
    - signed: hardened runtime, right to microphone. Designated requirement — id applications and certificate, without a build hash, so the macOS resolution will survive the reassembly;
    - the installed application starts the kernel, checks are carried out;
    - if the core in the middle of the game close stdin (window came out or fell), it is 0,2 stops services and the game and removes the lock. Checked with real services and stub instead of the game. SIGTERM nucleus gives the same.
  -  macOS will not ask the microphone a second time after a reassembly; dialog of the exit during the real game; badge.

## Not coming (in yet)

- Self-sufficient assembly. You will need it when there are more than one player:
  - the application is placed static `uv`, which at the first run puts Python and dependencies in the application Application Support;
  - play-in CI;
  - Python-projects are combined into a single uv environment.
- Notarization, distribution to other players, auto-update.
- Keychain.
-  Tauri window on Windows: there is still the kernel and terminal launch ([Windows](#windows)).

## Open questions

- Leave services running after quitting the game so that the re-launch is faster? For now, the plan is to stop right away.
- Title and icon of the annex.
