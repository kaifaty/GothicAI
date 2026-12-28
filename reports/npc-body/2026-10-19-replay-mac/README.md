# P30: eight repetitions on Mac for the roller

19 october 2026. ** 8/8 takes ready:** seeds 100000–100003 open-air,
100004–100007 wall. Everyone passed the shooting criteria: `identical_commands=1`,
`same_outcome=1`,  0 teams rejected, same HP and battle time.

The 138 of the received commands and 414/414 of the events of their execution coincided. `same_outcome`
the script only compares the reason for completion, so the presence is separately checked
terminal,  HP of both participants, signs of completion and `elapsed_game_ms` — 8/8.
Everywhere `opponent_down`; HP 300/0, except for 100003, the same 294/0. The time of the fight coincided
for each seed: 7233 to 12733 ms.

The solutions are the same, but the physics of Mac and Ryzen are numerically different. Finals coordinates
diverge by fractions of a millimeter: the maximum delta of one coordinate is 0,869 mm.
Maximum spatial displacement of the actor - 1,077 mm, rotation — 0,001198°.
**Strict tick-to-tic equivalence is not met (0/8).** For the roller, these numbers
differences are permissible according to the accepted criterion; the engine and the comparator have not changed.

| Seed | `identical_commands` | `same_outcome` | First different step | Max. Δ position, cm | Max. Δ of turn, ° |
|---|---:|---:|---:|---:|---:|
| 100000 | 1 | 1 | 7 | 0.107663 | 0.00116000 |
| 100001 | 1 | 1 | 10 | 0.061105 | 0.00000000 |
| 100002 | 1 | 1 | 181 | 0.009849 | 0.00000000 |
| 100003 | 1 | 1 | 49 | 0.007879 | 0.00033665 |
| 100004 | 1 | 1 | 106 | 0.011702 | 0.00028300 |
| 100005 | 1 | 1 | 76 | 0.029189 | 0.00000000 |
| 100006 | 1 | 1 | 214 | 0.004029 | 0.00000000 |
| 100007 | 1 | 1 | 8 | 0.004866 | 0.00119800 |

The first different step is the first difference in observations, considering the reset (`sim_step=16`).
Δ position is the maximum Euclidean distance XYZ between the final positions of two actors,
Δ of rotation is the maximum of the shortest angular difference, taking into account ±180°.

Copies: `~/.local/share/gothic-ai/explain/combat-ai/footage/p30-<seed>/duel.mp4`
and `duel.wav`, all eight seed. Checked out 8 MP4 **1920×1080, H.264, 30 personnel**
 8 WAV **PCM 16 bit, stereo, 48000 Hz**, with non-zero sound; copy
source-based SHA-256. Total duration of video - 105,43 s

Both engines – `main` at the beginning of recording, `9e4dcae0`. Records T=0 magazine-bound
on Ryzen through `gq`, Jolt x86-64-v3; Mac — arm64, M1 Pro, Metal. Save copied
 Ryzen, Assets and HD Textures – Standard for Mac Stands. Jolt work-in
background streams, RNG animations and scripts isolated. Before each launch
performed `pgrep -fl Gothic2Notr || echo "no game"`; play-in.

Shooting from the root worktree, separately for each seed:

```bash
SOUND=1 MUSIC=0 WORLD_SOUNDS=0 \
JIVAT_FOOTIK_WATCHED_ONLY=1 JIVAT_ANIM_SKIP_FAR=1 JIVAT_FREEZE_WORLD=1 \
python3 scripts/body_replay_film.py render .bench/replay-mac/film/p30-$seed \
  --game Jivat/build/jivat/Gothic2Notr \
  --assets '/Volumes/DevSSD/Dev/games/Gothic II' \
  --save .bench/replay-mac/save_slot_1.sav --size 1920x1080 \
  --textures /Users/kaifat/.local/share/gothic-ai/hd-textures/textures
```

Each take is compared with `scripts/body_schedule_equivalence.py --realtime` with its
directory in `.bench/replay-mac/film/` and `--lockstep` with the original episode in
`.bench/replay-mac/recordings/`. Results — `.bench/replay-mac/equivalence-<seed>.json`.
 2 in all eight comparisons means a discrepancy between strict physics and the; metrics
the acceptances in each result are equal 1. The original journals remain on Ryzen in the
`~/gothic-ai/replay-mac/recordings/`.

Verification: `cd body-service && uv run pytest -q ../scripts/tests/test_body_replay_film.py ../scripts/tests/test_body_schedule_equivalence.py`
— **12 passed in 0.42s**, code 0.  macOS 1×/2×, sound, mandatory WAV and Linux.
