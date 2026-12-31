# Gothic AI on Windows

For Linux, see the [Linux setup guide](START_HERE.linux.en.md).

**Preview build.** GitHub built this archive from the repository and ran automated checks. You do not need a compiler or Visual Studio. Gameplay, graphics, microphone input and voices have yet to be tested on a physical PC. See [Troubleshooting](#troubleshooting) if you run into problems.

## Requirements

- 64-bit Windows 10 or 11.
- Gothic II Gold with Night of the Raven, installed through Steam in Russian or Polish. The installation language determines the game's text, original voices and, in builds from current `main` (not older release archives), the default AI dialogue language — speech recognition, NPC replies, subtitles and Inworld synthesis. You can override the spoken language with `game.language` or `GAME_LANG` (`ru` or `pl`), while voice samples still come from the installed dub. Full in-game Polish voice verification is tracked in [#2077](https://github.com/kaifaty/GothicAI/issues/2077).
- A ChatGPT subscription and an Inworld API key. Inworld recognizes player speech and voices NPCs.
- Internet access to download Python and libraries during setup and to get NPC responses and voices during play.
- A microphone. In **Settings → Privacy → Microphone**, enable **Allow desktop apps to access your microphone**.

## First-time setup

1. Download `GothicAI-windows-x64-….zip` and `GothicAI-windows-x64-…-tools.zip` from the same [release](https://github.com/kaifaty/GothicAI/releases). Right-click each archive, open **Properties** and select **Unblock** if available. Extract the archives into separate folders.
2. If you have mods installed (extra `.vdf` archives under `Data`), open Command Prompt in the Gothic AI folder and run `Prepare-GothicAI-Game.cmd "full path to Gothic II"`. This creates a separate folder with links to the original archives only. Gothic AI uses that folder. The script leaves your game and mods intact and does not copy the files.
3. Open Command Prompt in the extracted `GothicAI-windows-x64-…-tools` folder. Prepare the game data using the path to your clean Gothic II installation or the folder from step 2.

   ```cmd
   Jivat\build\jivat\content-convert.exe resolve "C:\path\to\Gothic II"
   ```

   This takes a few minutes. The prepared data and videos are stored in `%LOCALAPPDATA%\gothic-ai\base`. The same command prepares geometry, animations and character models automatically. After an update, rerun it with the matching tools. Keep the existing cache so unchanged resources can be reused.
4. Switch to the extracted game folder and run `Setup-GothicAI.cmd -GameDir "C:\path\to\Gothic II"` with the same path. The script asks for your Inworld key and opens the browser for ChatGPT sign-in. Initial setup downloads several hundred megabytes.
5. Close the window when you see “Готово” (Done).

You can leave Windows Defender and system policies unchanged.

## Playing

- Run `Start-GothicAI.cmd`. Keep the command window open while playing. It runs the AI services, which stop automatically when the game exits.
- Hold **T** while speaking to an NPC, then release it.
- The game automatically reads the prepared data linked to the selected Gothic II folder.
- After setup, you can play without a browser.

## Troubleshooting

- **Missing `MSVCP140.dll` or `VCRUNTIME140.dll`.** Install the [Microsoft Visual C++ Redistributable for x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- **Missing `vulkan-1.dll` or a black screen.** Update your graphics driver from the manufacturer's website.
- **NPCs cannot hear you.** Run `Check-Microphone.cmd`. It checks whether Windows blocks microphone access, the microphone is disabled or the device is missing and suggests a fix. It does not record audio or change settings.
- **Changing your Inworld key.** Run `Setup-GothicAI.cmd -ChangeKey` in Command Prompt from the Gothic AI folder.
- **Other problems.** Run `Diagnostics-GothicAI.cmd` and attach the file it names to a [GitHub issue](https://github.com/kaifaty/GothicAI/issues). The report excludes keys and tokens.
