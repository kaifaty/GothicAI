# Building and running from source

This guide explains how to build, run and test the game and services. See the [project overview](../README.md) for capabilities and the [project map](README.md) for component relationships. Paths in commands and tables are relative to the repository root.

## Jivat Engine

The engine source is in `Jivat/`. Use a fresh build directory after the rename. CMake targets link to `Jivat`, and the default game executable is `Jivat/build/jivat/Gothic2Notr` (`.exe` on Windows). Update local scripts, CMake options and environment overrides from `OPENGOTHIC_*` to `JIVAT_*`. Existing saves keep their original binary signature.

A fresh CMake build uses the content readers in `sdk/content/native`. You can omit the entire `converters/` directory, including ZenKit. Keep the rest of the checkout, including the shared SDK, engine fonts and build scripts. From the repository root, build and install into a new prefix.

```sh
cmake -S Jivat -B build/runtime -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/runtime
cmake --install build/runtime --prefix "$PWD/build/install"
```

Check for `bin/Gothic2Notr`, `bin/native-catalog-version.txt` and both `LICENSE` and `THIRD_PARTY_NOTICES.md` under `share/licenses/Jivat/`. For a [standalone game](modding.md) or a server reading prepared dialogue, request the corresponding target with `cmake --build build/runtime --target engine-game storygraph-ou`. The game, standalone host and dialogue reader have no import library dependency. Running Gothic II requires a prepared base. To prepare one from original files, use the developer build.

### Developer tools

In a full checkout, enable the source adapters and their contracts in a separate build directory. Select each executable you need. Building `Gothic2Notr` alone does not build `content-convert`.

```sh
cmake -S Jivat -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DJIVAT_BUILD_TOOLS=ON
cmake --build build/dev --target Gothic2Notr content-convert storygraph storygraph-ou
build/dev/jivat/content-convert --self-test
```

On Linux, build `engine-game` in the same directory and check the dependency graph and unstripped binaries of all three readers.

```sh
cmake --build build/dev --target engine-game
python3 scripts/engine_link_census.py build/dev --check-readers
```

Use `-DJIVAT_BUILD_TOOLS=OFF` to return a configured tree to reader mode. CMake keeps old binaries on disk, so verify isolation in a fresh tree. Contracts that use original files or the offline VM, such as `gothic-base-store-contract`, require the developer build. The runtime build includes reader contracts such as `gothic-world-catalogue-contract`.

Independent CMake projects cover the [Gothic II importer](asset-migration-converter.md#standalone-gothic-ii-package), [offline SDK libraries](asset-migration-converter.md#offline-libraries), [converter CLI](asset-migration-converter.md#converter-commands) and [story tools](asset-migration-converter.md#zengin-import-profiles). For the standalone dialogue reader use `-DSTORYGRAPH_TOOL=OFF`.

## Repository layout

| Path | What |
|---|---|
| `docs/README.md` | Project map, component and host relationships, dialogue flow, server modules, engine subsystems, services, tests and documents |
| `docs/MVP.md` | First MVP specification (historical) "one living NPC": solutions, scope, milestones |
| `server/` | AI server (Python): connection to the game, dialogues, personas, memory, voice input, LLM adapter, scripts |
| `asr-service/` | Speech recognition service with interchangeable providers Voxtral Realtime on a GPU server (audio.cpp),  ChatGPT, OpenAI-compatible subscriptions API. `deploy/voxtral/` — deploying Voxtral on a GPU server |
| `tts-service/` | Speech synthesis service for NPC voices with interchangeable providers: Inworld TTS-2 (default) OpenAI-compatible API key-and VoxCPM2 on GPU-server (audio.cppoff with 2026-10-27). `deploy/voxcpm/` — deployment on a GPU server |
| `libs/chatgpt-auth/` | Entry via ChatGPT (OAuth PKCE) and shared token storage for server and ASR service |
| `libs/gothic-common/` | Shared stdlib helpers (`.env` reader, ready-base resolver `base.py`, Audio2Face emotion constants) for server, launcher and services |
| `launcher/core/` |  `gothic-launcher` Launcher Core: Upgrades Services and Game with One Team, Stores Settings and Keys |
| `launcher/app/` | Launcher window (Tauri, Svelte): wizard, launch, log, settings, icon in the menu bar |
| `docs/protocol.md` | Protocol game   server |
| `docs/launcher.md` | Launcher plan: launch of the game and services with a single button, settings and keys in the window |
| `scripts/e2e.sh` | End-to-end verification: server + new game, `SCENARIO=<имя>`. Scenarios by area - in `docs/README.md`, the description of each - in the script header |
| `scripts/make-dev-app.sh` | The debugging wrapper in `Jivat Dev.app` |
| `scripts/build-engine.sh` | Build `Gothic2Notr` and `content-convert` in `Jivat/build/jivat/` |
| `scripts/bench.sh` | Test test bench mechanic: script in the game → video with debugging, metrics and report with suspicious frames, see. `scripts/bench/README.md` |
| `site/` | Project site on GitHub Pages (https://kaifaty.github.io/GothicAI/): what is already working and the development diary in English and Russian, RSS; published from `main` (`.github/workflows/pages.yml`), see. `site/README.md` |
| `reports/` | Final studies |
| `research_notes/` | Research Notes with Sources |
| `Jivat/` | Jivat Engine (from upstream `Try/OpenGothic`) with AI bridge `ai_bridge/` and IK stop. Third-party libraries are stored in `lib/` in ordinary files, without submodules (`lib/VENDORED.md`) |

The roller tool lives in a private repository `kaifaty/gothic-shorts`.

## Building and running on macOS

Use the [platform prerequisites](../CONTRIBUTING.md#macos-and-linux) and the developer build script for the launcher.

```bash
scripts/build-engine.sh
```

`Gothic2Notr` and `gothic-body-runner` read a verified Night of the Raven base. Both run without a Daedalus interpreter and reject custom DAT files. The launcher runs `content-convert resolve` to prepare a missing base from the original installation.

The game writes and accepts only **v65** ([SaveArchive::Current](../Jivat/common/savearchive.h)). Start a new game after upgrading. The launcher, menus, quick save (slot 0) and `-save N` use `world-components/save_slot_N.sav` under the selected game home. Slots in the old directory are left untouched. There is no migration or downgrade. A different version in the new directory is ineligible for loading or replacement.

Stock Gothic II slots require the 64-byte ASCII SHA-256 of the selected edition's `GOTHIC.DAT` in `game/stock-program.sha256`. Continue selects the newest compatible slot. A missing marker or a different edition does not qualify. Standalone games skip slots with a stock marker and refuse to overwrite them. The [stage 6 checks](../reports/engine/2026-12-20-world-components/stage-6.md) cover version rejection, profile isolation and restoring a moving platform.

On the ready base, v3 `gothic-native-story-contract <абсолютная папка результата>` checks Bennett's wicket. For Cavalorne, the same goal has a regime `--cavalorn <абсолютная папка результата>`. `gothic-placed-items-contract` checks the physics of objects, Lares dialogue and reloading v57. `JIVAT_CONTRACT_NO_GAME_DATA=1` launches autonomous cases of physics. Synthetic `gothic-npc-day-contract` uses separate test programs and links the reference VM into a test binary.

### Post-transition contracts v3

- `gothic-placed-items-contract` retains autonomous geometry and placement cache, comparison of bytes of test bench assistants, effects of objects and animations, hits of arrows and their saved positions. On Khorinis, he issues an ornament through Lares and uploads a new save with the same subject under the moving object, a global reference to the subject, a director's field, a log entry and random gesture values.
-  `gothic-npc-snapshot-contract` has comparisons of imported NPC fields, objects, routines and placements with the original execution.  `p18b-base`, `load_rewind` and `programs` scripts test world transitions, reboots, and in-game AI bridges. `npc-day-parity` checking the schedules and classes on the island. These runs compare results at the game edge, and offline tests compare input entries and individual calls.
-  `gothic-native-story-contract` has four additional modes. `--chapter-ship` checks `ITEM` and `SELF` links, chapter change effects and Irdorat team composition. `--npc-behavior` checks for continuing classes, noise reactions and crime reports. `--npc-inventory` checks trophies, trading, equipment and recovery NPC. `--spells` checks phases, manu, call, hits and statuses. Scenarios run on a ready-made v3 base and check the preservation v57. [Launch team](../reports/engine/2026-11-24-native-game-runtime/legacy-cutover-plan.md#point-contracts-v3)
- Mutations of each designer’s record and a complete search of training commands at the facilities remain outside the scope of these scenarios. `death_load` checks for deaths before and after loading. [The old driver](https://github.com/kaifaty/GothicAI/blob/71e473388/OpenGothic/tests/placed_items_contract.cpp)

Changes to the upstream OpenGothic are manually carried over if necessary: the engine is very different from the original.

Local settings: GPU server addresses and keys API. ASR-  TTS services read the nearest `.env` above the current folder, i.e. `.env` at the root of the (repository `.gitignore`). Environment Variables More Important Than Files.

```bash
cp .env.example .env
```

Models on a GPU server (Strands Decider, Gemma;  Voxtral for ASR and VoxCPM2 for TTS) are placed from the repository on ssh (`GOTHIC_GPU_SSH` in `.env`). The server settings, `~/gothic-ai/gothic-ai.env`, script collects from the same `.env`: the model listens to the address and port from `GOTHIC_VOXTRAL_URL` / `GOTHIC_VOXCPM_URL`, and the `GPU_<ИМЯ>=…` strings get there as `<ИМЯ>=…`.  API keys do not leave the server.

```bash
scripts/deploy-gpu.sh show            # что уйдёт на сервер
scripts/deploy-gpu.sh env             # обновить настройки; изменившиеся сервисы перезапустятся
scripts/deploy-gpu.sh voxcpm          # установить или обновить модель (или voxtral)
```

Characteristics if (desired). The original textures have 256×128 face, body and armor mainly 512×512, on close-ups they are soapy. The script extracts from the archives of the game textures of people and monsters with all variants of faces and skin. Then it increases them by 4 times with the Real-ESRGAN model on the GPU server, compresses them to 1024 on the larger side, retaining the colors of the original, and compresses them into DXT with mip levels, as the textures of the game itself are compressed. In the city, this adds about 0,1 GB of memory, and without compression would add gigabytes. The result falls in `~/.local/share/gothic-ai/hd-textures/textures`. Launcher, test bench and shorts shoot pass this folder to the game via `JIVAT_TEXTURES`, and the game loads these textures instead of its own. Textures are made from game files, so they don't get into git. The server needs `realesrgan-ncnn-vulkan` from the Real-ESRGAN release, details at the beginning of the script. The entire run takes about 3 minutes.

```bash
CREATURES=1 scripts/hd-textures.sh
```

Entrance ChatGPT. Once: the browser will open, the tokens will be saved in `~/.config/gothic-ai/chatgpt.json`.

```bash
cd server && uv run gothic-ai login chatgpt
```

Check the model and the delay:

```bash
cd server && uv run gothic-ai llm-test "Кто ты?"
```

### Starting with one command

Launcher picks up ASR, TTS and AI server on free ports and waits for their readiness, then launches the game. Service that fell during the game, launcher restarts. When the game closes, everything stops. The plan and the device are described in [docs/launcher.md](launcher.md).

The launcher settings and keys are in `~/.config/gothic-ai/settings.toml` and `secrets.toml` (rights 600). At the first launch, the values from `.env` are transferred there, then the launcher `.env` does not read. The logs of each launch are written in `~/Library/Logs/GothicAI/<время>/`. The game works `~/.local/share/gothic-ai/game/`There's her preservation `Gothic.ini` and `log.txt`.

Set the `gothic-launcher` (command code corrections are picked up without reinstallation):

```bash
uv tool install --editable launcher/core
```

Once specify the folder of the game (for the first import - Russian or Polish Gothic II with addon "Crow Night"):

```bash
gothic-launcher config set game.dir "/Volumes/DevSSD/Dev/games/Gothic II"
```

After importation `game.dir` it can be a catalog with only settings `system/*.ini`: Launcher selects ready base through non-empty `JIVAT_BASE` or the index of this canonical catalogue in `JIVAT_BASE_CACHE`. The checks show the fingerprint of the database and determine the Russian language from its OU library, without reading the `Data` and `OU.BIN` installation. Without a ready base, installation checks remain; first launch will assemble the base. Check without running the game and requests to providers: `gothic-launcher check [каталог]`.

On Ryzen `scripts/ryzen.sh setup` prepares `~/gothic-ai/game-settings/` only with `system/Gothic.ini` and `system/SystemPack.ini`, transfers the ready base from the print and keeps the prints close by. `game.dir` it may indicate this catalogue; e2e benches transmit prints to the game and do not require a copy of the installation. Old `~/gothic-ai/game` setup doesn't change. If there is no finished video, setup warns that the videos will be skipped.

Play with the last save (`--new` – a new game, `-v` – output of all processes to the terminal):

```bash
gothic-launcher up --continue
```

See and change the settings. Key without meaning launcher will ask that it does not remain in the history of the shell:

```bash
gothic-launcher config show
```

```bash
gothic-launcher config set secrets.inworld_api_key
```

Only services, on their usual ports, and the game to run manually:

```bash
gothic-launcher up --no-game
```

### Launcher window

 `Gothic AI` app on Tauri: first setup wizard, Play "button,"line log and settings. While the game is going on, the window goes to the menu bar. It takes the core and services from this repository, so you need `uv` and you need to use it `bun`.

Launch in development mode:

```bash
cd launcher/app && bun install && bun tauri dev
```

Collect, sign and put in `/Applications`. The signature is taken from `GOTHIC_SIGNING_IDENTITY` to `.env` (see below. `.env.example`): permanently signed macOS asks for microphone access once, not after each build.

```bash
scripts/build-launcher.sh
```

Screens can be edited in a normal browser, without Tauri: `bun run dev` in `launcher/app` and http://localhost:47850. Instead of the core there is a plug (`src/lib/mock.ts`), `?scenario=fresh` opens wizard, `?scenario=failed` launch error.

ASR-the service (for voice) does not run models. By default, it recognizes the stream through Inworld STT ( `INWORLD_API_KEY` key) with name prompts, and if it is not available – through a subscription ChatGPT (Realtime API, `gpt-realtime-whisper`). Providers are changed by `--provider` and `--fallback` flags or by `GOTHIC_ASR_PROVIDER` variables and `GOTHIC_ASR_FALLBACK` (`inworld`, `voxtral[:url=…]`, `chatgpt`, `openai:base_url=…,model=…,api_key_env=…`). Voxtral Mini 4B Realtime (address in `GOTHIC_VOXTRAL_URL`) remains optional; it runs on a GPU server under audio.cpp (Q4_K, ~3,5 GB of video memory); deployment described in `asr-service/deploy/voxtral/install.sh`. The model does not have its own language parameter, so our patch to audio.cpp (`audiocpp-language.patch`) prohibits all tokens with non-Russian letters for `ru`.

```bash
cd asr-service && uv run gothic-asr serve
```

Compare providers on their records (16-bit WAV). `--realtime` it sounds at the pace of speech, as if push-to-talk:

```bash
cd asr-service && uv run gothic-asr transcribe tests/audio/*.wav --provider voxtral --fallback none --realtime
```

TTS-(NPC) voice service does not run models. By default, Inworld TTS-2 (cloud, `INWORLD_API_KEY` key) gives the voice, there is no backup provider if Inworld is not available, NPC is spoken only by subtitles (as with a TTS service stopped). The spare is switched on by the flag `--fallback`for example `--fallback voxcpm` for VoxCPM2 on GPU-server (address to `GOTHIC_VOXCPM_URL`); by the decision of the user from 2026-10-27 VoxCPM2 stopped, voices only Inworld.

Fallen provider skips until background check sees it's up again. The checks are carried out through 5 s, then the interval is doubled to 2 min. If the provider breaks down in the middle of the line, the line goes on without sound: you can not switch to another voice in the middle of the word. The next line is already voiced by the reserve, if it is set.

 NPC storyline in the game speak clones of their original voices. The voice of the remaining NPC is created once from a text description from a persona. Different providers have different voices.

The server and TTS (`--game-dir DIR`) receive StoryGraph, lines and original speech from the ready base. They read `JIVAT_BASE` or the canonical `DIR` index in `JIVAT_BASE_CACHE` (by default `~/.cache/gothic-ai/base`). `DIR` may not contain `Data` and `_work`. If there is `content-convert` next to the game, the launcher starts base preparation. Without a converter, it selects the ready-made native base of v3 via `JIVAT_BASE`, `JIVAT_BASE_FINGERPRINT` or `native_base` pointer and transmits the same path to the game and services.  v3 Profile Creates `content-convert resolve` from Tool Archive. Native catalog, StoryGraph and lines linked to database manifest. Launcher Verifies the Catalog Version with `native-catalog-version.txt` Next to the Game Before Launching Services.

 Linux and Windows releases put `storygraph-ou` on track `storygraph`. It outputs `--ou-messages` from the ready-made database, including v2 game profiles and v3. Index and selected line record are checked against the base manifest. The count reads from `storygraph/story.json`. In the assembly of source materials on this path lies an offline tool `storygraph`. The path can be redefine through `STORYGRAPH_TOOL`. Graph cache and voice samples tied to base print.

Synthesized voices on 7–10 dB quieter than original voice acting. Therefore, the service aligns each line to −16 LUFS (median of the Russian voiceover Gothic II), and peaks above −1 dB cuts the limiter. Lines flow, so the amplification is taken from past lines of the same voice; the first line of a new voice gets amplification at the usual level TTS (−26 LUFS). In the game, the lined line sounds as loud as the original (Xardas in one shot: −18,0 LUFS original, −17,6…−18,6 TTS). The level is changed by the `--loudness` (`--loudness none` - as given by the provider).

```bash
cd tts-service && uv run gothic-tts serve
```

The provider changes the `--provider` and `--fallback` flags or the `GOTHIC_TTS_PROVIDER` variables and `GOTHIC_TTS_FALLBACK`.  API keys and VoxCPM2 address are taken from `.env` to the root of the repository see (below. `.env.example`).

- `inworld` — Inworld Realtime TTS-2 keywise `INWORLD_API_KEY`. Voice NPC it is created once by a description of a person (Voice Design), published in the library of votes Inworld tagged `gothic-ai` and remembered in `~/.local/share/gothic-ai/inworld-voices.json`. Ready voice from the library is set by option `voice` (for example, `inworld:voice=Dmitry`); the description of the person then manages the filing. Faster model without feed control — `inworld:model=inworld-tts-2-flash`.

Only one provider, no backup:

```bash
cd tts-service && uv run gothic-tts serve --provider openai --fallback none
```

Listen and measure (`--out` keeps the last line in the WAV):

```bash
cd tts-service && uv run gothic-tts say "Драконы уже здесь." --voice-id xardas --voice "An old man with a deep calm voice" --out /tmp/x.wav
```

AI server. It is waiting for the game on `ws://127.0.0.1:47817` and takes commands from the console: `attach`, `goto`, `come`, `ani`, `talk <текст>`, `memory`, `routine`, Backend LLM is selected by the `--llm chatgpt|openai|local|off` flag, model — `--model`.  NPC memory is stored in `~/.local/share/gothic-ai/memory.sqlite3` over the storage branches; voice is written from the Mac (`--no-voice` turns off). NPC speak aloud through TTS (`--no-tts` leaves only subtitles).

```bash
cd server && uv run gothic-ai serve
```

 P30 combat network is disabled by default until full (retraining user decision 2026-11-03):
battle native `FightAlgo`. Start `gothic-ai serve --neural-body` for experiments: then the network
is considered in the engine (`--body-policy engine`, default), up to four fights at once (`--neural-body-max`).
The weight of the engine takes from `JIVAT_BODY_NET`, by default `~/.local/share/gothic-ai/body/nets/p30.bodynet`;
without a file and a spare `--body-url`, the fight remains the native AI. `--neural-body --body-policy service`
address-selecting service for experiments; `--no-neural-body` clearly switches off the pilot. Details - [project map](README.md#the-two-npc-decision-loops) and
[plan](npc-body-control-plan.md#how-it-works-now).

Every move of NPC and every reaction of its body is written to the `~/.local/share/gothic-ai/traces/<дата>.jsonl` (`--no-trace` turns off). Agent's device NPC — [docs/npc-agent.md](npc-agent.md). Run the last recorded move again, for example on another model or with today's persona:

```bash
cd server && uv run gothic-ai replay --persona-now
```

Check microphone and recognition (macOS will ask for microphone access for terminal):

```bash
cd server && uv run gothic-ai voice-test
```

Developer mode game. No chat window: **hold T anywhere to say a phrase in your voice**, and a short press of T opens the input bar (Enter sends, Esc closes). The server decides who is told, the name in the phrase, NPC, which the hero is looking at, the current interlocutor or the nearest NPC in front of the hero. The Marvin console opens on F2, and `ai status` is available there `ai attach <npc>`:

```bash
Jivat/build/jivat/Gothic2Notr -g "/Volumes/DevSSD/Dev/games/Gothic II" -devmode
```

Tests (in each project their own):

```bash
cd server && uv run pytest
```

```bash
cd asr-service && uv run pytest
```

```bash
cd tts-service && uv run pytest
```

```bash
cd libs/chatgpt-auth && uv run pytest
```

```bash
cd launcher/core && uv run pytest
```

Through-the-road inspection. Runs its own server and game on separate ports; the storage and memory remain in the temporary folder:

```bash
SCENARIO=m3 ASR=voxtral scripts/e2e.sh
```

## Windows

`scripts/build-engine.ps1` builds and checks `Gothic2Notr`, `content-convert`, `engine-platform-link`, `engine-island` and the separate `storygraph` and `storygraph-ou` tools. The island is included in `ALL` and on MSVC. In Windows, it is only assembled; mixed-check runtime on MSVC journal `/VERBOSE` through the same layer check as the maps Linux and Mac. The wrapper retains the output directly from `link.exe`, until possible filtration `vs_link_exe`. For `Loaded` records, she gives a linker `VSLANG=1033`. The construction of the manifest remains for CMake. The log capture is supported by single-configuration Ninja/Makefiles; the path of the journal is taken from `CMAKE_BUILD_TYPE` and the same at the wrapper and check after layout. In Visual Studio and other unsupported generators, configure issues a warning and only turns off card checks; the usual configuration and layout, including `/MAP` and `/WHOLEARCHIVE`, are retained.

Finished archive for Windows 10/11 x64 collects GitHub Actions ([`release.yml`](../.github/workflows/release.yml), job `windows`): the engine of this fork with an AI bridge and the plot graph are compiled by MSVC, the core and input tests of ChatGPT go to Windows. It is only manually launched before release;  PR assembly does not go Windows. The issue is described in the section ["Release"](#release). The player does not need a compiler; instruction — [`START_HERE.ru.md`](../START_HERE.ru.md). Assembling the source code – `scripts/build-engine.ps1` (Visual Studio 2022 C++, Vulkan SDK, Git), then `Setup-GothicAI.cmd`. Only at the first setup, `setup` selects a profile without its servers: ChatGPT - the brain of NPC, Inworld - recognition with a spare ChatGPT and original voices; re-start saves the player's choice. Game, graphics and microphone on the real PC are not yet tested.

## Prebuilt Linux archive

Finished archive for Linux x64 collects [`release.yml`](../.github/workflows/release.yml), job `linux` on `ubuntu-22.04`. Target: glibc 2.35 and newer: Ubuntu 22.04+, Debian 12+, Fedora 36+, SteamOS 3. The player needs only glibc, a Vulkan driver loader, X11 and system sound; instruction — [`START_HERE.linux.ru.md`](../START_HERE.linux.ru.md). Daily build on Ryzen and Mac (`scripts/build-engine.sh`) does not change.

- **Compiler: `g++-13` from PPA `ubuntu-toolchain-r/test` to Ubuntu 22.04** (`GCC_VERSION` in workflow; step connects PPA when the Ubuntu archive does not have the required GCC). The GCC 22.04 (12) is not suitable for the following  `-O2` gives false `-Werror=restrict` in `std::string` (`clothvisual.cpp`), libstdc++ 13 has fixed this. The assembly is on the 22.04 itself, and libstdc++ and libgcc are linked statically, so the glibc bar remains 2.35. Run with GCC 12 I found it in `testbench.cpp` copy-cycle `range-loop-construct` and the real reading of the liberated memory: the ternary operator over two `initializer_list`. Both seats fixed.
- **Static libstdc++ and libgcc** target [`scripts/linux/build.sh`](../scripts/linux/build.sh) flag CMakenot `CMakeLists.txt` engine `-static-libstdc++ -static-libgcc` and `-Wl,--exclude-libs,libstdc++.a:libgcc.a:libgcc_eh.a`. The last flag is needed because of the `-rdynamic` engine (names in the crash tracks): without it, a copy of libstdc++ would have hit the export table, and the Vulkan driver loaded into the process could contact it instead of its own libstdc++.
- **`Release` with `-O2`, not `-O3` CMake:** `-O3` GCC it gives false `-Werror=stringop-overflow` in the engine, as well as in the engine Ryzen (`scripts/ryzen-build.sh`).
- **Vulkan — Linux SDK LunarG the same version of 1.4.357.0 as Windows:**  22.04 (1.3.204) packets are older than the headers you need Tempest (`VK_EXT_descriptor_heap`, `VK_KHR_maintenance5`). The archive is checked against SHA-256 fixed in workflow and with the published LunarG (`sdk.lunarg.com/sdk/sha/…`).  SDK is used only for headers, `libvulkan.so` for linking and `glslangValidator`;  Vulkan is not available in the game archive.
- **Sound:** OpenAL Soft it is also available with ALSA, PulseAudio and PipeWire backends Ryzen (`libasound2-dev`, `libpulse-dev`, `libpipewire-0.3-dev`); it opens the library itself when it is launched, so there are no such libraries in `NEEDED`.
- **Checks job:** `bash -n`  `shellcheck` of Linux scripts, service import, `content-convert --self-test`, `content-convert resolve` failure on an empty folder  2 code in `gothic-launcher setup --check` without "uncollected" and "unfound uv", JSON with 1 code in `gothic-launcher check` empty folder. Checks are carried out with disposable `HOME`, `XDG_*` and `JIVAT_BASE_CACHE` in `$RUNNER_TEMP`.  Python Modular Tests on Linux Drives `tests.yml`.
- **Verification Daedalus.** Before packaging, Linux-job collects `gothic-body-runner` in the same directory and checks both binary options through the same catalog `engine_link_census.py --check-native-v3`. Check looks for dispatcher, StoryGraph lifter and codecs of full programs and character tables. Any non-zero code stops job. After verification, runner is transferred to the temporary runner catalog.
- **Packaging — [`scripts/linux/package.sh`](../scripts/linux/package.sh)**, analogue `scripts/windows/package.ps1`. The game archive contains an engine, a native reader of lines under the name `storygraph`, launcher, services, instructions and `uv`. A separate `-tools` suffix archive contains `content-convert` and an offline version of `storygraph` in their normal ways.  Windows in both DLL archives lie next to the corresponding programs. Both archives contain licenses and a reference to source code. A manifest is created for each, and a common `SHA256SUMS` covers both archives and both manifestos. On Linux manifest SHA-256 files and ELF it shows architecture `NEEDED` largest `GLIBC_`. Checking both packages rejects extraneous files, incompatible x86-64 ELF, dependencies outside the permitted list, glibc newer than 2.35 and dynamic libstdc++. Test on a synthetic tree with a substituted `readelf` — `scripts/tests/test_linux_package.py`.
- **Locally same archive** assembling on Ubuntu 22.04 with the same packets: `CC=gcc-13 CXX=g++-13 VULKAN_SDK=<SDK>/x86_64 LIBRARY_PATH=<SDK>/x86_64/lib/VulkanLoader/lib PATH=<SDK>/x86_64/bin:$PATH scripts/linux/build.sh`, then `scripts/linux/package.sh --uv-tar … --uv-licenses … --out-dir … --name …`. The assembly on the newer `package.sh` system will most likely be rejected by the version glibc.

## Release

The release makes one manual workflow [`release.yml`](../.github/workflows/release.yml) (`name: Release`): `gh workflow run release.yml -f windows=true -f linux=true -f release=draft`.  `windows` and `linux` inputs select platforms, `release` what to do with archives:

- `none` (default:) build and check, archives can be downloaded from workflow launch during the day;
- `draft` —  prerelease draft: Maintainer checks archives and publishes it;
- `prerelease` — poster prerelease.

Job `windows` and `linux` they are parallel to the rights `contents: read` and preserve the game archive, instrument archive, their manifestos and `SHA256SUMS` artifact workflow one-day. Job `release` — the only one with `contents: write` – starts at `release != none`, waits for both platforms and checks that neither fell and at least one passed (unselected platform does not interfere) verifies the transferred files with their `SHA256SUMS`, makes a common `SHA256SUMS` across all archives and manifests, and creates one release: `r<run_number>.<run_attempt>-<sha7>` tag, header `Gothic AI r<run_number>, preliminary (<платформы>)`.
