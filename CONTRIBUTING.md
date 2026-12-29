# Contributing to Gothic AI

You can help without owning Gothic II or paying for an AI service. The launcher tests use temporary files, the website builds locally, and the mod validator runs on the examples in this repository.

[Choose a task](#choose-a-task) · [Run a first check](#run-a-first-check) · [Build the game](#build-and-run-the-game) · [Submit a PR](#submit-a-pull-request) · [Report a bug](#report-a-bug-or-a-playtest)

## Choose a task

Start with [good first issues](https://github.com/kaifaty/GothicAI/issues?q=is%3Aissue%20is%3Aopen%20label%3A%22good%20first%20issue%22) for a small, focused change. [Help wanted](https://github.com/kaifaty/GothicAI/issues?q=is%3Aissue%20is%3Aopen%20label%3A%22help%20wanted%22) includes work that needs specific hardware, language skills or engine experience.

Before you start, check the assignee, recent comments and [open pull requests](https://github.com/kaifaty/GothicAI/pulls) to see whether someone is already working on the issue. Leave a short comment describing what you plan to do.

A playtest report can go straight into the issue. For a larger change, describe the player-visible problem and how you would verify the result before committing to an implementation.

## Propose an SDK or engine change

Follow the [architecture](docs/architecture.md) for Gothic mods and standalone games alike. Try the public SDK first. If a subsystem already provides what you need, propose a reusable Mod Kit extension with a small example and the relevant API, type or schema updates.

Only propose engine work when the SDK cannot supply the missing capability on its own. Find or [open an issue](https://github.com/kaifaty/GothicAI/issues/new) before coding. Include the intended behavior, a minimal example, the SDK options you tried, why extending the SDK alone falls short, the missing subsystem operation and a way to verify it without your game.

Commit the reusable change on a branch and [submit a PR](#submit-a-pull-request) linked to the issue. Show how the SDK exposes it, what you tested and how existing packages are affected. Keep project rules and assets in the consuming package.

## Run a first check

Fork [kaifaty/GothicAI](https://github.com/kaifaty/GothicAI) on GitHub. Replace `YOUR-USERNAME` with your account name and choose a branch name for your change.

```sh
git clone https://github.com/YOUR-USERNAME/GothicAI.git
cd GothicAI
git remote add upstream https://github.com/kaifaty/GothicAI.git
git fetch upstream main
git switch -c my-change upstream/main
```

Run commands from the repository root unless a step says otherwise. For Python work, use Python 3.12 as in CI and [uv](https://docs.astral.sh/uv/). The first run downloads dependencies. Pick the check closest to your task.

**Launcher and Windows profile tooling**

```sh
uv run --locked --project launcher/core pytest -q launcher/core/tests/test_settings.py
uv run --locked --project launcher/core pytest -q scripts/tests/test_windows_game_profile.py
```

**Luau mods**

```sh
python3 scripts/gothic_mod.py validate mods/examples
python3 scripts/gothic_mod.py check mods/examples
```

Both commands validate manifests, schemas (`sdk/v4/schemas/`) and data, using `gothic-mod-runner` if available. The second also runs `luau-analyze` if installed. If you change in-game behavior, also try the mod in the game. For catalog edits, also run `python3 scripts/gothic_mod.py validate-catalog mods/community-catalog.json`. See the [English SDK v4 guide](sdk/v4/llms.txt) and [example mods](mods/examples/).

**Website**

From [site/](site/README.md), run `bun install --frozen-lockfile` and `bun run test`. The tests generate the site under the GitHub Pages base path and inspect the output. Use `bun run dev` for a local preview.

## Find the code

| If you are changing… | Start here |
| --- | --- |
| Setup, launch, saves or the desktop app | [Launcher core](launcher/core/src/gothic_launcher/), [tests](launcher/core/tests/), [desktop UI](launcher/app/) |
| NPC dialogue, decisions or memory | [AI server](server/src/gothic_ai/), [server map](docs/map/server.md), [server conventions](server/AGENTS.md) |
| Speech recognition or synthesis | [ASR service](asr-service/), [TTS service](tts-service/) |
| Rendering, physics or movement | [Engine](Jivat/common/), [shaders](Jivat/shader/), [engine map](docs/map/engine.md) |
| Messages between the game and server | [Bridge](Jivat/ai_bridge/), [bridge conventions](Jivat/ai_bridge/AGENTS.md), [protocol](docs/protocol.md) |
| Mods and standalone games | [Mod conventions](mods/AGENTS.md), [SDK v4 reference](sdk/v4/api.md), [SDK v4 guide](sdk/v4/llms.txt), [mod CLI](scripts/gothic_mod.py) |

The [project map](docs/README.md) links the internal guides. If you use a coding agent, read [AGENTS.md](AGENTS.md) and the instructions for the affected directory. Use your own Git identity. The maintainer's machine names, shared test queue and commit identity are specific to the project setup.

## Build and run the game

Skip this section for tasks that use only the checks above. To run Gothic II from `main`, use your own clean Russian or Polish Steam edition of Gothic II Gold with Night of the Raven. The build needs Git, a C++20 compiler, CMake 3.21 or later, Ninja and network access for build dependencies. The launcher uses Python 3.12 and uv.

The scripts below build the game and converter for a first launch from original data. To use prepared content or develop a standalone game, follow the [Jivat build and install guide](docs/development.md#jivat-engine). It also covers [selecting individual tools](docs/development.md#developer-tools).

### Windows x64

Install Visual Studio 2022 or Build Tools with **Desktop development with C++**, the Windows SDK, CMake tools and the Vulkan SDK. In PowerShell, check prerequisites and build the engine, converter and story tools.

```powershell
.\scripts\build-engine.ps1 -CheckOnly
.\scripts\build-engine.ps1
```

### macOS and Linux

On macOS, use Apple's developer tools and `glslang`. On Linux, see the [Linux build prerequisites](scripts/linux/build.sh) for the Vulkan SDK, X11 and audio headers. The [release workflow](.github/workflows/release.yml) shows the compiler and SDK used in CI.

```sh
scripts/build-engine.sh
cmake -S Jivat/ai_bridge/storygraph -B Jivat/ai_bridge/storygraph/build -G Ninja
cmake --build Jivat/ai_bridge/storygraph/build --target storygraph storygraph-ou
```

### Launch from the checkout

Replace the example path with the directory containing the game's `Data` folder. This command checks the installation without contacting a model provider.

```sh
uv run --locked --project launcher/core gothic-launcher check "/path/to/Gothic II"
```

**Check startup without a provider account.** These commands save the game path and start the game with a fake dialogue model. Microphone input and speech synthesis are disabled for this run.

```sh
uv run --locked --project launcher/core gothic-launcher config set game.dir "/path/to/Gothic II"
uv run --locked --project launcher/core gothic-launcher up --smoke
```

**Try a live conversation.** Setup prompts for an Inworld key and ChatGPT sign-in. The first launch prepares the local game data. Keep the terminal open while playing.

```sh
uv run --locked --project launcher/core gothic-launcher setup --game-dir "/path/to/Gothic II"
uv run --locked --project launcher/core gothic-launcher up --continue
```

If setup reports a missing component, run `uv run --locked --project launcher/core gothic-launcher setup --check`. See [development](docs/development.md) and [launcher settings](docs/launcher.md) for more options.

## Verify your change

Reproduce the original problem first. Keep the change focused and extend a nearby test when it helps demonstrate the fix. For a regression, show that the same check fails before the fix and passes afterward.

```sh
git fetch upstream main
python3 scripts/check.py plan --base upstream/main
python3 scripts/check.py run --base upstream/main
git diff --check
```

The selector compares your branch and working tree with the common ancestor of `upstream/main`. If you cloned the project directly, the default base is `origin/main`. On Windows, use `py -3.12` in place of `python3` if needed. For documentation changes, check Markdown links and preview the rendered document even when the selector reports “No Python tests selected.”

- **Gameplay changes** need a relevant [end-to-end scenario](docs/e2e.md). For example, on macOS the bridge check is `GOTHIC_DIR="/path/to/Gothic II" SCENARIO=m0 scripts/e2e.sh`. Live model scenarios can consume paid quota.
- **Platform layer changes** also need the [standalone island check](docs/e2e.md#standalone-island). If you lack the game, hardware or access to a project test machine, list the missing check in your PR and ask a maintainer to run it.
- **Visual changes** benefit from matching before and after views. For motion, include two frames or a short clip. For performance work, report the scene, hardware, resolution, settings and number of runs.
- **Protocol changes** require a [version reservation](docs/protocol.md#reserving-a-number) in a small separate PR first. Keep the bridge, Python schema and protocol document in sync.

## Submit a pull request

1. Update the relevant guide when behavior changes. Record the current behavior and add a brief history entry. Update the [project map](docs/map/) for new or removed documents, modules or scenarios, and the [feature registry](docs/features.md) for features and flags.
2. Check `git status` and review the diff. Commit only the intended files under your own name and email. For a GitHub private email, use the numeric form `ID+USERNAME@users.noreply.github.com` for both author and committer. [CI checks both](scripts/commit_identity.py).
3. Push your branch to your fork with `git push -u origin HEAD`. Open a pull request against `kaifaty/GothicAI:main`. Use `Closes #<issue-number>` for a complete fix or `Refs #<issue-number>` for partial work. Describe the change, how to reproduce it, what passed and what remains unverified.
4. Check the [CI results](.github/workflows/tests.yml) and respond to review comments. If a workaround needs to remain, link a [technical debt issue](docs/tech-debt.md) describing the cost and the condition for removing it.

**Keep private and bulky files out of Git.** Exclude credentials, personal service addresses, game assets and conversions, saves, recordings, datasets and model weights. Keep local evidence under `.bench-out/`. CI checks every commit for the [3 MiB file limit and prohibited formats](scripts/large_files.py), including GLB, DDS and Blender files.

## Report a bug or a playtest

[Open an issue](https://github.com/kaifaty/GothicAI/issues/new) or add evidence to an existing one. Include the build tag or commit, operating system, game edition and language, relevant mods, steps, expected result and actual result. Share only the relevant log excerpt after removing personal information and credentials.

For voice problems, include what you said, what the transcript showed, which NPC answered, and whether the voice and subtitles matched. This helps distinguish recognition, dialogue and playback problems.

Report security issues privately through [GitHub's vulnerability reporting form](https://github.com/kaifaty/GothicAI/security/advisories/new) as described in [SECURITY.md](SECURITY.md).
