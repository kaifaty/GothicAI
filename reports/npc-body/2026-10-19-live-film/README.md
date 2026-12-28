#  P30 live combat on Mac — 19 October 2026

Three takes were recorded for the chapters "Live Game" and "Frankly About Weaknesses" (bits 38 and scoring 41). All the files are out Git: `~/.local/share/gothic-ai/explain/combat-ai/footage/`.

Every one of us `shot.mp4`: **1920×1080, 30 FPS, 750 staff, 25,000 with**. Every one of us `shot.wav`: **48 kHz, stereo PCM16, 1 200 000 channel counts, 25,000 with**. Music and background sounds are off: `SOUND=1 MUSIC=0 WORLD_SOUNDS=0`.

 **immortality (`immortal player on`) and 100 000 HP** is included, each bandit is given a task 1 800 HP. One-handed swords - staffed from `BDT_1002_BANDIT_L`. Scene - `NW_BIGFARM_VORPOSTEN1_01_RIGHTFIELD_02` field, noon. In single and group doubles, the hero strikes real punches through player input (7 and 8 hits in the magazine); passively — 0.

The usual `GameServer` and `BodyPilot`, P30 – the existing Ryzen service worked `[llm].body_url`. Service and weights have not changed. `LLM=ASR=TTS=fake`; no language or speech models were created. Before each launch, completed `pgrep -fl Gothic2Notr`; the exact name of the process was checked separately, other people's games were waiting for completion.

## Video and data

| Double | Video | Sound | Data |
|---|---|---|---|
| `live-takeover` | [shot.mp4](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-takeover/shot.mp4) | [shot.wav](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-takeover/shot.wav) | [`actions.json`](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-takeover/actions.json) |
| `live-group` | [shot.mp4](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-group/shot.mp4) | [shot.wav](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-group/shot.wav) | [`actions-DIR_NPC_LIVE_BANDIT_1.json`](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-group/actions-DIR_NPC_LIVE_BANDIT_1.json); [`actions-DIR_NPC_LIVE_BANDIT_2.json`](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-group/actions-DIR_NPC_LIVE_BANDIT_2.json); [`actions-DIR_NPC_LIVE_BANDIT_3.json`](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-group/actions-DIR_NPC_LIVE_BANDIT_3.json) |
| `live-passive` | [shot.mp4](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-passive/shot.mp4) | [shot.wav](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-passive/shot.wav) | [`actions.json`](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-passive/actions.json) |

## Solutions and synchronization

| Double / NPC | Decisions in `actions` | Accepted for the whole session | `neural-body end decisions=` | `fallback` |
|---|---:|---:|---:|---:|
| takeover / 1 | 63 | 65 | 65 | 0 |
| group / 1 | 67 | 67 | 67 | 0 |
| group / 2 | 47 | 48 | 48 | 0 |
| group / 3 | 37 | 38 | 38 | 0 |
| passive / 1 | 78 | 79 | 79 | 0 |

Full journals – `events.jsonl`, `metrics.csv`, `server.log` next to each take. Five lease received; no lease capture was performed correctly. The unfinished first group training option is saved separately in `~/.local/share/gothic-ai/explain/combat-ai/data/live-group-preparation-race/`: the early capture was canceled by the next staging command `fight` (`native_script_queue`). Pilot now launches after preparation and event `rec`.

`actions` it contains the P30 (`accepted`) solutions, not the promise of animation. The frame is taken directly from the engine event; `t = frame / 30`. Control events are tied to full lease from the string `neural-body start`. Prior to capture, it is allowed to renumber the entities in the setting of observation; after capture, identity is strictly checked. All five files have 750 head points and HP; heads are in the frame in all 750 frames of each track.

Five solutions after the last video frame are not included in `actions`, but accounted for in full reconciliation: 2 in takeover, 1 in group/2, group/3 and passive. Linking off-record decisions to the last frame is not forged.

In passive, the first solution is `approach` on 0,367 s `wait_200`. The longest series is **17 posture**, with **16,633 up to 21,533 **. HP the bandit remains 1 800, the hero does not attack.

## Sound

 PCM values are checked, there is no silence instead of a track. `nonzero` below is the value of both channels.

| Double | Peak PCM16 | Non-zero values | RMS, dBFS |
|---|---:|---:|---:|
| takeover | 12 917 | 1 487 362 | −29,21 |
| group | 26 832 | 2 012 543 | −26,94 |
| passive | 12 054 | 719 859 | −42,95 |

## Checking the track on the image

Points are applied to the head from the corresponding track; yellow - NPC 1, blue - NPC 2, purple — NPC 3. PNG lie out Git. All nine images were checked.

| Double | Frame 150, 5 s | Frame 375, 12,5 s | Frame 600, 20 s |
|---|---|---|---|
| `live-takeover` | [track-0150.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-takeover/track-0150.png) | [track-0375.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-takeover/track-0375.png) | [track-0600.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-takeover/track-0600.png) |
| `live-group` | [track-0150.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-group/track-0150.png) | [track-0375.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-group/track-0375.png) | [track-0600.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-group/track-0600.png) |
| `live-passive` | [track-0150.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-passive/track-0150.png) | [track-0375.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-passive/track-0375.png) | [track-0600.png](/Users/kaifat/.local/share/gothic-ai/explain/combat-ai/footage/live-passive/track-0600.png) |

## Checks

- `cmake --build Jivat/build --target Gothic2Notr -j 6` — successfully.
- `cd body-service && uv run pytest -q ../scripts/tests/test_body_replay_film.py ../scripts/tests/test_body_live_film.py ../scripts/tests/test_body_live_capture.py ../scripts/tests/test_body_live_bench_contract.py` — **80 passed**.
- All five `body_live_film.py labels` exports have passed the thresholds: active ≥10; passive ≥5 posture `wait_200`.
- `ffprobe`,  WAV and nine PNG tests successfully; three files on 25 s, without silence WAV.

The tools and method of re-shooting are described in [bench README](../../../scripts/bench/README.md#live-p30-capture-on-mac).  `footage/p30-*`, `footage/old/` and `shorts/explain/` have not changed.
