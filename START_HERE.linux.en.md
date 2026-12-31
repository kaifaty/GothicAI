# Gothic AI on Linux

**Preview build.** GitHub built this archive from the repository and ran automated checks. You do not need a compiler or source code. Gameplay, graphics, audio, microphone input and voices have yet to be tested on a physical Linux machine. See [Troubleshooting](#troubleshooting) if you run into problems.

## Requirements

- 64-bit Linux on x86-64 with glibc 2.35 or later. This includes Ubuntu 22.04+, Debian 12+, Fedora 36+, SteamOS 3 and similar distributions. Check your glibc version with `ldd --version`.
- A graphics driver with Vulkan support (`libvulkan.so.1`). Use Mesa for AMD or Intel, or the NVIDIA driver for NVIDIA cards.
- Gothic II Gold with Night of the Raven, installed through Steam in Russian or Polish. The installation language determines the game's text, original voices and, in builds from current `main` (not older release archives), the default AI dialogue language — speech recognition, NPC replies, subtitles and Inworld synthesis. You can override the spoken language with `game.language` or `GAME_LANG` (`ru` or `pl`), while voice samples still come from the installed dub. Full in-game Polish voice verification is tracked in [#2077](https://github.com/kaifaty/GothicAI/issues/2077). A Proton installation works too. Gothic AI uses only the game files and never launches the original Gothic II.
- A ChatGPT subscription and an Inworld API key. Inworld recognizes player speech and voices NPCs.
- Internet access to download Python and libraries during setup and to get NPC responses and voices during play.
- A microphone and PortAudio. Install it with `sudo apt install libportaudio2` (Ubuntu or Debian), `sudo dnf install portaudio` (Fedora) or `sudo pacman -S portaudio` (Arch). Without PortAudio the game runs, but NPCs cannot hear you.

## First-time setup

1. Download `GothicAI-linux-x64-….tar.gz`, `GothicAI-linux-x64-…-tools.tar.gz` and `SHA256SUMS` from the same [release](https://github.com/kaifaty/GothicAI/releases). Verify the files with `sha256sum --check --ignore-missing SHA256SUMS` and extract the archives into separate directories.
2. In a terminal, switch to the extracted `GothicAI-linux-x64-…-tools` directory. Prepare the game data using the path to your clean Gothic II installation.

   ```bash
   ./Jivat/build/jivat/content-convert resolve "/path/to/Gothic II"
   ```

   This takes a few minutes. The prepared data and videos are stored in `~/.cache/gothic-ai/base`. The same command prepares geometry, animations and character models automatically. After an update, rerun it with the matching tools. Keep the existing cache so unchanged resources can be reused.
3. Switch to the game directory and run `./Setup-GothicAI.sh --game-dir "/path/to/Gothic II"` with the same path. The script checks Vulkan and PortAudio, sets up the AI services, asks for your Inworld key and opens the browser for ChatGPT sign-in. Initial setup downloads several hundred megabytes.
4. Close the terminal when you see “Готово” (Done).

Gothic AI itself needs no administrator privileges and installs nothing system-wide. If Vulkan or PortAudio is missing, `Setup-GothicAI.sh` shows the install command for your distribution.

## Playing

- Run `./Start-GothicAI.sh` from the Gothic AI directory. Keep the terminal open while playing. It runs the AI services, which stop automatically when the game exits. Use `./Start-GothicAI.sh --new` to start a new game.
- Hold **T** while speaking to an NPC, then release it.
- The game automatically reads the prepared data linked to the selected Gothic II directory.
- After setup, you can play without a browser.

## Troubleshooting

- **Missing `libvulkan.so.1` during setup or no game window.** Install your distribution's Vulkan driver for your GPU. Check it with `vulkaninfo --summary` from the `vulkan-tools` package.
- **A `GLIBC_2.3x` error.** Your distribution is too old. Use glibc 2.35 or later.
- **NPCs cannot hear you.** Run `./Check-Microphone.sh` from the Gothic AI directory. It checks PortAudio, the default input device and support for the game's audio format (16 kHz, 1 channel, `int16`); it records nothing, changes no settings and does not check volume, signal level or speech recognition. Normal launch without a microphone continues to work.
- **Mods installed in Gothic II.** If there are extra `.vdf` archives under `Data`, point setup to a clean copy with `./Setup-GothicAI.sh --game-dir "path to Gothic II"`. Linux has no separate command for creating a mod-free profile yet.
- **Changing your Inworld key.** Run `./Setup-GothicAI.sh --change-key`.
- **Other problems.** Each run writes logs to `~/.local/state/gothic-ai/logs`. Describe the problem in a [GitHub issue](https://github.com/kaifaty/GothicAI/issues) and attach the terminal output and logs from the last run.
