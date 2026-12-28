# Original music

Use [compose-music](../../../.agents/skills/compose-music/SKILL.md) to turn a location or encounter into an editable score and a listening copy. This directory holds the source of the music. Keep recordings, rendered MIDI, sample libraries and game data outside Git.

## How it works now

Use Gothic II as the stylistic reference for every new cue and revision, including the menu and cinematic peaks. Keep one style throughout each piece. The previous v1.1 recordings remain useful for comparing motifs, timing and transitions. See [compose-music](../../../.agents/skills/compose-music/SKILL.md) for the listening checks.

The paths below are relative to `~/.local/share/gothic-ai/` on the Mac.

| Purpose | Location | Contents |
|---|---|---|
| Current plan and reference material | `music/astra-2026-12-20/` | Local `soundtrack-plan.md`, `soundtrack-atlas.html`, listening notes and the K1 pilot |
| Work on a take | `music/compositions/<set>-<version>/` | MIDI, timing sheets, draft WAVs, FLAC masters and listening notes |
| Game candidate | `content-staging/music-<set>-<version>/` | Audio in `music/` and area assignments in `music.d/<set>.json` when needed |
| Working game after approval | `content/` | The approved files at the same relative paths, with ownership and version in the [manifest](../../../data/content/manifest.json) |

### Music and situations

Keep the score, MIDI, master and game copy together by cue ID and version. Changing where a cue plays leaves those files and its ID intact. Describe the musical role, mood, intensity, length, loop or ending and usable exits. Keep edits timed to a particular video separate from the master.

The local atlas lists possible uses separately from the pieces. One situation can suggest several cues and a cue can suit several situations. For example, a sudden attack in a narrow space and a break through a siege can share an urgent string figure. A quest ID, named opponent, chapter, faction, item, ending or sequence of objectives must never select a track. Place names still identify geography.

Prioritize musical memory. Aim for roughly 100 active recordings across all worlds. Give a recognizable area a recurring day and night pair. Keep the street playing through shops and houses, and the surrounding landscape through short caves. A long descent into a mine can justify a shared underground theme. Reserve a new musical identity for a sustained change of setting. Use the same motif on return and let a phrase finish or leave space for ambient sound. A repeated cue ID continues without restarting. Compare a short visit, a longer stay and a return before adding another theme. Keep unused takes in the local archive.

When planning a handoff, use what the player can perceive. An active fight takes precedence over a short accent. If no special cue fits, continue the regional fight or the current location music as appropriate. After an interruption, check the current place, light and danger again. Test the same situation with a different story and the same story with a different situation.

These are authoring rules. The atlas supplies no runtime triggers. The current [area bindings](#game-checks) already let several states reference one file. For example, the road and farm both use `K1T.opus` for threats by day and night. Keep candidate lists out of the game overlay and the delivery manifest.

### Music formats

- **Masters.** Archive each finished mix as lossless FLAC (`.flac`) in the composition workspace. Keep the master out of game packages.
- **Game copies.** Encode each version directly from its FLAC master as Ogg Opus (`.opus`), 48 kHz stereo, **128 kbps VBR** for the stereo pair.

The renderers produce WAV. The [RPG music player](../../../Jivat/common/gamemusic.cpp) streams Ogg Opus, Ogg Vorbis and PCM WAV in audio-enabled builds. Use the complete `.opus` filename. Leave `loopEndMs` at zero to include the final partial millisecond. Before switching a cue to Opus, verify playback in the target build. Compare the decoded PCM frame count with the master at 48 kHz, then listen through the handoff and any loop boundary in the game.

### Play or rebuild K1

Run from the repository root. Each command creates a new take. Choose a fresh name when repeating a command. The first command works without a sample bank or game installation.

```sh
uv run --python 3.12 scripts/content/music/k1.py notation

bank="$HOME/.local/share/gothic-ai/music/astra-2026-12-20/k1/sources"
uv run --python 3.12 scripts/content/music/k1.py barn K1.08N --bank "$bank"
uv run --python 3.12 scripts/content/music/k1.py rehearsal --bank "$bank"
```

The second command renders the night theme at Lobart's farm in `music/compositions/k1-barn/`. The third renders the entire set, writes timing sheets alongside the MIDI, checks the [overlay schema](../../../sdk/v4/schemas/media/music.schema.json) and stages the game files in `content-staging/music-k1-rehearsal/`. Selecting individual cues always produces drafts. The renderer never installs an asset.

The [source list](instruments.tsv) gives each local WAV name, SHA-256 and origin. For a different machine, supply the verified bank or reconstruct it from the pinned VCSL and VSCO 2 CE URLs and the samples in the [FreePats Spanish Classical Guitar](https://freepats.zenvoid.org/Guitar/acoustic-guitar.html) SFZ archive dated 2019-06-18. The `night/` prefix denotes the pilot's local extraction directory. Use the first column as the destination filename. Preserve source and licence records alongside the bank. MIDI carries the parts and tempo changes. The WAV captures the actual timbres and room.

### Write a new cue

Keep related scores together in a Python file named for the set. Reuse [ensemble.py](ensemble.py) for looped parts. The [K1 score](k1.py) demonstrates plucked patterns, held strings, solo lines and combat ostinatos. Its harmony, exit points and map boxes belong to the tower road and farm.

```python
from ensemble import Score

cue = Score("K1.07D", "The First Road", 8, 14, "g u f c", {1: "Opening"})
cue.melody("pipe", 3, "_:5 D5:1 F5:1 A5:1:-6 | G5:2.5 E5:1.5 D5:2:-5 _:2", 53)
```

This excerpt illustrates the notation. Supply a distinct ID for a new piece. A score specifies the ID, MIDI title, eighths per bar (8 for 4/4 or 6 for 6/8), total seconds, one chord symbol per bar and section names keyed by bar number. The chord symbols guide accompaniment functions. They make no sound on their own.

- Use one-based bars and offsets in eighth notes. In `melody`, write `pitch:duration[:velocity_delta]`, separate bars with `|`, join simultaneous notes with `/`, use `_` for a rest and `-` for an empty bar. For precise attacks use `cue.note(part, bar, offset, pitch, duration, velocity)`.
- Pass an existing private directory to `cue.render(work)` for MIDI. For audio call `load_bank(bank)` from `ensemble` first and pass an existing WAV directory to `cue.render(work, wav_dir)`. Render a fresh score instance for each take. The cue ID seeds performance variation.
- The final ID letter selects the starting mix level. K1 uses D for day (−19.3 LUFS), N for night (−20.4), T for threat (−21.8) and F for fight (−18.5). Compare at the same playback volume. Check peaks, note endings, MIDI duration against the master and the end-to-start seam. This renderer wraps reverb tails and is specific to looping music.

### Rebuild the installed S01 and S02 v2

The project Mac keeps both arrangements in `music/compositions/start-menu-g2-v2/score.py`. Run from the repository root with a fresh name for each take. Compare the resulting WAVs with `master/S01.wav` and `master/S02.wav` in the same workspace.

```sh
music="$HOME/.local/share/gothic-ai/music"
pair="$music/compositions/start-menu-g2-v2"
python="$music/astra-2026-12-20/k1/.venv/bin/python"
PYTHONPATH="$PWD/scripts/content/music" "$python" "$pair/first.py" start-take
PYTHONPATH="$PWD/scripts/content/music" "$python" "$pair/second.py" menu-take
```

### Render S01, First Glint

[The score](start.py) includes the 43.143-second composition and an independent 8-second arrangement. Both are one-shots. Their offsets and durations are in quarter notes. The [renderer](start_ensemble.py) synthesizes seven voices for each choir pitch and lets the room decay at the end. Use the existing bank below or supply the 34 horn, bow, bass, viola, harp, skin and tap WAVs from [K1](instruments.tsv) together with the 18 [additional samples](start-instruments.tsv) in one directory. The renderer verifies hashes and creates a fresh destination.

```sh
scores="$HOME/.local/share/gothic-ai/music/compositions"
uv run --python 3.12 scripts/content/music/start.py "$scores/start-v1/bank" "$scores/menu-v1.1/start-take"
```

The full score renders S01 v1.1. The 8-second arrangement is unchanged. The earlier S01 v1 and its reference comparison remain in `music/compositions/start-v1/`.

The [first render](../../../Jivat/common/mainwindow.cpp) checks for `music/GAMESTART.opus` and falls back to `music/GAMESTART.WAV` when music is enabled. This one-shot needs no area assignment. The [music provider](../../../Jivat/common/gamemusic.cpp) lets the full tail finish before starting the latest requested theme from its first frame. Selecting New Game later in the same process does not replay the cue. Without a music override the engine uses the original global sound path.

### Render S02, Under the Sky of Myrtana

[The v1.1 menu score](menu.py) opens with a harp answer to S01. The guitar takes the line before the cello enters in bar four. It uses the two verified banks above. The renderer writes a 172-second stereo loop, a concert-pitch MIDI file and a timing sheet. In `S02.json`, `bars` gives bar boundaries in seconds. Each entry under `parts` gives the onset in quarter notes from the start, MIDI pitch, length in quarter notes and velocity. Percussion uses the named instrument.

```sh
music="$HOME/.local/share/gothic-ai/music"
uv run --python 3.12 scripts/content/music/menu.py \
  "$music/astra-2026-12-20/k1/sources" "$music/compositions/start-v1/bank" \
  "$music/compositions/menu-v1.1/rehearsal"
```

Open `music/compositions/start-menu-g2-v2/index.html` to compare v2 with v1.1. The paired recording is a listening copy. The game uses two independent streams, so only S02 repeats.

The previous WAV pair remains in `content-staging/music-start-menu-g2-v2/`. For Memory v1, place S01 at `music/GAMESTART.opus` and S02 at `music/S02.opus`. These entries in `music.d/memory.json` keep the loading screen quiet after S01.

```json
{
  "themes": {
    "SYS_MENU": {"file": "S02.opus", "loop": true, "vol": 1.0, "loopStartMs": 0, "loopEndMs": 0},
    "SYS_LOADING": {"file": "", "loop": false}
  }
}
```

## Game checks

Memory v1.1 groups 249 places into 33 day/night pairs across Khorinis, the Valley of Mines, Jharkendar, Irdorath and Ashvale. Twelve regional pairs cover threat and combat. Eight smaller areas reuse the parent day, night and threat tracks and change only the combat track. These are location variants for an ambush, a training ground, the sewers, the canyon camp, a ritual hall, an ice lair, the siege ramp and an inner chamber. They do not inspect quests or infer enemy strength. The remaining two recordings are the startup and menu. Each world has a fallback area followed by more specific volumes. The volumes approximate boundaries between surveyed points. Check them again if the map changes.

Set `JIVAT_CONTENT` for the test process to the candidate directory containing both `music/` and `music.d/`. Omit that override to use the normal installation, which uses the Memory v1.1 set on the project Mac. The [music loader](../../../Jivat/common/resources_media.cpp) resolves `file` relative to `music/`. Use the exact filename with extension. Preserve the imported base.

For the main menu, record a normal launch with music enabled and stay on the main screen for at least 145 seconds. Measure from the start of S01. S02 should start at 43.143 seconds and repeat at 130.311 seconds. Compare the mix at both boundaries with the masters. A bench that loads a world at launch checks the early exit separately.

For each new area map both `DAY` and `NGT` to `STD`, `THR` and `FGT`. Check the six keys against the intended masters, the loop bounds against decoded audio and `phraseEndsMs` against the performed bar times. See [adaptive music](../../../docs/asset-migration.md#adaptive-music-p16) for area precedence and transition timing. A schema check alone cannot establish that the music is audible.

Memory v1.1 retains the original exits and adds opportunities to leave the 66 peaceful recordings. Use the performed MIDI and bar times. Place the start of the one-second fade about 470 ms before a bar line where the lead can finish. If it holds across the bar line, try an earlier pickup. A rest halfway through a long bar can provide another exit. Listen against the next entrance. Preserve the 750 ms confirmation period so a brief visit can leave the current recording in phase.

When testing in game, follow the [bench rules](../../../AGENTS.md#tests). Capture sound with `MUSIC=1 SOUND=1 TEMPEST_AUDIO_LOOPBACK=48000`. Compare the log with the recorded mix for short visits, sustained crossings, day and night, threat with a sheathed weapon, combat with a drawn weapon and the return to peace. Check resuming from a save. Note both the time spent waiting and the accuracy of the chosen transition.

Use [asset-manifest](../../../.agents/skills/asset-manifest/SKILL.md) for installation and acceptance. Keep the candidate isolated until installation is authorized. The game needs only the matching audio and overlay files.

## Plan and log

The compact selection groups the original 249 map locations by musical identity. The local atlas and listening journal describe the selection. The runtime overlay uses the selected recordings and their phrase boundaries.

K1 v1.1 covers the tower descent and Lobart's farm. The candidate in `content-staging/music-k1-v1.1/` reproduces the pilot's six masters and overlay byte for byte. The six MIDI files in `music/compositions/k1-v1.1/` also match. Total duration is 634 seconds for 3,018 notes. The original pilot report in `music/astra-2026-12-20/k1/README.md` records 10 of 12 in-game combinations. Daytime combat and nighttime threat on the road remain open.

On 2026-12-20 the user requested installation of K1 v1.1. All six WAV files and `music.d/k1.json` were installed under the normal Mac content root and registered as `music-k1` with status `installed_under_review`. The stage remains available for comparison. [Installation record](../../../docs/content-delivery.md#log).

On 2026-12-20 the user selected the full S01 v1. The first installation of `music/GAMESTART.WAV` matched `music/compositions/start-v1/master/S01.wav` and the copy in `content-staging/music-s01-v1/`. The 8-second arrangement and the early crossfade in `master/into-road.wav` remain listening examples. To check the actual handoff, start recording on the first bench command, change areas and time during S01 and record past its end. Check both the mix and the log with `JIVAT_SOUND_LOG=1` to catch a second copy on the effects channel.

S02 v1 is a listening candidate at `music/compositions/menu-v1/master/`. Its first sixteen bars span one 43.584-second menu cycle. The horn and flute trade a new melody before the orchestral return. This version was never installed.

The v1.1 listening edit in `music/compositions/menu-v1.1/master/` leaves the S01 horn exposed until the choir enters in bar five. The harp now carries the handoff into S02. The menu's opening gong is gone and the double bass waits until bar eight. Both versions remain available for comparison.

On 2026-12-20 the user requested installation of S01 and S02 v1.1. Both masters were reproduced byte for byte from the scores. The [manifest](../../../data/content/manifest.json) tracks the new startup recording as `music-s01` and the loop and its binding as `music-s02`. Both are `installed_under_review`. The previous startup recording remains in `content-staging/music-s01-v1/`.

On 2026-12-20 the user requested installation of S01 and S02 v2. The [manifest](../../../data/content/manifest.json) records both as `installed_under_review`. Open `music/compositions/start-menu-g2-v2/index.html` for the level-matched comparison with v1.1, the full recordings, MIDI, the handoff and the 32-bar menu loop.

On 2026-12-21 the project adopted [FLAC masters and 128 kbps VBR Opus game copies](#music-formats). The existing recordings and bindings were unchanged.

On 2026-12-22 the project Mac switched to [Memory v1](../../../docs/content-delivery.md#log) for review. The installation has 100 Opus files and one overlay with 248 theme entries, including the menu and loading screen. The local selection journal is under `music/astra-2026-12-20/`. The overlay uses 503 reference positions, including five sector bounds from the room data. It covers the four imported worlds and the Ashvale demo when that world loads the overlay. The 40 situation descriptions in the journal guide composition and reuse. Only area, time, threat and combat drive playback.

On 2026-12-22 [Memory v1.1](../../../docs/content-delivery.md#log) added 1,909 exits. The 248 assignments and 348 area volumes stayed unchanged. On the walk from the tower to Lobart's farm, the first audible daytime entrance moved from 7.87 s to 2.62 s after crossing. The delay depends on the position in the music at the crossing.
