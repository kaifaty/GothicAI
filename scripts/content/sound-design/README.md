# GothicAI sound effects

Use [sound-design](../../../.agents/skills/sound-design/SKILL.md) for creature calls, ambience, movement, combat, magic, objects and interface cues. The [music workspace](../music/README.md) handles the score. Dialogue and character voice work stay separate.

## How it works now

This directory contains the [builder](atlas.py) and [offline viewer](atlas.html). The private workspace lives under `~/.local/share/gothic-ai/` on the Mac.

| Path | Purpose |
|---|---|
| `sound-design/atlas/index.html` | Search the imported base, audition a local WAV and inspect its variants and uses |
| `sound-design/atlas/variants.tsv` | One row per preset slot, grouped by event. Includes volume, loop settings and resolution status |
| `sound-design/atlas/files.tsv` | One row per audio name. Join on `file`, group aliases by `sha256`, and compare duration, channels, rate and bit depth |
| `sound-design/atlas/sources.tsv` | One row per trigger. `events` links to event families. `request` retains direct variant calls. `unresolved` lists requests without a preset |
| `sound-design/effects/<family>/<event>/<version>/` | Editable takes, own recordings, provenance, listening notes and lossless masters |
| `content-staging/sfx-<set>-<version>/` | Candidate game files in `sfx/` and optional preset overrides in `sfx.d/<set>.json` |

### Rebuild the atlas

Use the directory from the game's `base: cache` log line, with `base.json`, `definitions/` and `content/`. Run from the repository root with Python 3.10 or later. The following example takes a local game log as input.

```sh
log=/path/to/game.log
base=$(sed -n 's/^base: cache //p' "$log" | head -1 | sed -E 's/ \([0-9]+ ms\)$//')
work="$HOME/.local/share/gothic-ai/sound-design"
mkdir -p "$work/effects"
python3 scripts/content/sound-design/atlas.py "$base" "$work/atlas"
```

Open `index.html` directly on the same machine. Rebuilding replaces the four generated files. Keep notes with the takes. The player reads the original WAVs in place. The HTML contains local paths and the tables contain imported metadata. Keep all four files private and regenerate them if the base moves. No network, server, engine switch or installation change is involved.

### Read the inventory

- The [audio index](../../../OpenGothic/common/audiodata.cpp) separates speech from effects. The builder also excludes SVM, two dialogue references, named human vocals including breaths, screams and crowd voices, and the old GAMESTART cue. See `VOCALS` in the builder. Creature calls, bodily movement, instruments played in the world and short UI signals remain. This is classification by metadata.
- [SoundFx](../../../OpenGothic/common/sound/soundfx.cpp) tries the base sample and then consecutive numbered slots. `pause` identifies the NOSOUND payload and its aliases. `muted` means a different file has zero preset volume. A missing numbered file stops the search. Later slots carry `after_gap` even if their files exist. A direct call to a variant can still succeed. A suggested spelling never changes the lookup.
- [World sources](../../../OpenGothic/common/world/worldsound.cpp) include nested objects, coordinates, radius, activation, delay and mode. The first sound applies from start inclusive to end exclusive. The second applies outside that interval. The world filter covers placed sources only.
- [Compiled model scripts](../../../OpenGothic/common/resources_anim.cpp) supply animation frames. [Ground sounds](../../../OpenGothic/common/world/objects/npc_output.cpp) take a suffix from [MaterialGroupNames](../../../OpenGothic/common/game/rpgvocabulary.h). One frame has several possible surfaces. Keep the builder's `GROUND` list in sync. The atlas also reads sound IDs on visual effects and their keys.
- Categories and Russian labels help with browsing. Use the original event ID for work. A base reference gives a place to investigate. Live overlays, direct engine calls, dynamically selected collisions, installed mods and audibility need separate verification. Missing references are leads, and unbound files may still play.

## Game checks

For a candidate, preserve the event and its numbered variants. Verify the [SFX loader](../../../OpenGothic/common/resources_media.cpp) and [preset fields](../../../OpenGothic/common/game/definitions/sounddefinitions.cpp) before choosing the delivery format. Start with a PCM WAV for comparison. Keep a versioned master independent of the runtime copy.

For an in-game check use the [bench](../../../docs/e2e.md) with `SOUND=1`, `OPENGOTHIC_SOUND_LOG=1` and `TEMPEST_AUDIO_LOOPBACK=48000`. Compare the event log to the captured audio. Check timing, repeated triggers, distance or a loop seam as appropriate. Record the world, action, settings and evidence with the take. Follow [asset-manifest](../../../.agents/skills/asset-manifest/SKILL.md) for approved installation and acceptance.

For the wolf, use the day encounter on the road from Xardas in [the wolf scenario](../../bench/wolf.bench). Run the bench command `sfx WOL_AMBIENT WOL_AMBIENT_SHORT WOL_WARN WOL_GROWL WOL_ATTACK WOL_HURT WOL_DIE` to check every slot. A session census with `OPENGOTHIC_CENSUS` distinguishes the installed paths from base audio. Only the recording confirms which of the randomly selected takes reached the mix. Compare a close recording with music and world ambience off against a fight with both on.

## Plan and log

On 2026-12-23 the project Mac received [Wolf v1.1](../../../docs/content-delivery.md#log) for listening review. The private workspace is `sound-design/effects/wolf/v1.1/`. The goal was to keep the warning distinct from the attack and soften the high hurt calls. The three revised takes use a lower, rougher voice and a shorter breath. Energy above 1 kHz dropped from 48%, 93% and 45% to 3%, 7% and 7% respectively. Each retained its duration within 1 ms and RMS level within 0.1 dB. The other 11 WAVs match v1 byte for byte. The source ledger, masters and game recordings stay outside Git.

The first Gothic II base snapshot on 2026-12-22 contains 744 event families, 1,528 slots and 1,174 audio names. Grouping by verified file hash and excluding the shared pause gives 1,139 distinct recordings. The four imported worlds, compiled animations and visual effects supply 3,920 source references. For a spot check, look up `WOL_WARN` on frame 2 of `WOLF / T_WARN`, then compare `OW_BIRD11` and `ENV_NIGHT_TONSOFINSECTS` with their proposed spellings. No game files were changed.
