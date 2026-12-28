# Head Track and P30 Actions for Eight Mac Duels

 seed 100000–100007 created `actions.json` next to the already filmed videos:
`~/.local/share/gothic-ai/explain/combat-ai/footage/p30-<seed>/actions.json`.
Each file contains 30 fps, 1920×1080 size, bandit head and HP on each frame,
and the P30 commands at the moment `started`. Action names are taken from
`body-service/src/gothic_body/schema.py`. Total 3163 frame and 138 actions.

## Time-by-time reconciliation

Linux-repeats are filmed on dev-ubuntu through Xvfb + lavapipe. No Ryzen  Xvfb,
a the window in the queue is occupied by waiting tasks; used the permitted backup route.
The game on Mac did not start.  `duel.mp4` and `duel.wav` were not overwritten.

The engine is assembled from `e6d463ca15555c48fa751ebce044f26ac9a03b34` - current `main`
start-up. SHA-256 save coincident Mac. In the scenes, the original commands are retained,
`cam two arena 320 110 1` and tail 3000 ms; changed the absolute path `bodyreplay`
and a line added `track BDT_1003_BANDIT_M head`. Rendering 1920×1080,
`JIVAT_PHYSICS_THREADS=0`, isolated animation/script RNG.

| seed | Staffing Mac / Linux | Maximum discrepancy of the playing time frame | Actions on the record / actions.json |
|---|---:|---:|---:|
| 100000 | 473 / 473 | 0 ms | 22 / 22 |
| 100001 | 392 / 392 | 0 ms | 16 / 16 |
| 100002 | 392 / 392 | 0 ms | 17 / 17 |
| 100003 | 396 / 396 | 0 ms | 19 / 19 |
| 100004 | 386 / 386 | 0 ms | 17 / 17 |
| 100005 | 466 / 466 | 0 ms | 20 / 20 |
| 100006 | 308 / 308 | 0 ms | 13 / 13 |
| 100007 | 350 / 350 | 0 ms | 14 / 14 |
| **Totally** | **3163 / 3163** | **0 ms** | **138 / 138** |

For each seed, the number of frames is confirmed by `metrics.csv`, `rec_stop` and `ffprobe`
both MP4. The playing time of the frame is calculated from `body_arena_setup.arena.game_ms`,
 `rec` and frame displacement in `metrics.csv`: the beginning of all takes - 16294 ms.
For personnel 1…N−1 it is further congruent with `body_combat.physics_step.t_game`
likewise `frame`;  0 frame confirmed by arena reset shot. Checked all 3155
this is the case on each platform and eight initial frames.  `t` field itself
battle events not used: event occurs before the test bench clock advances.
Time didn't manually shift. All eight repetitions coincided with the first attempt.

`actions` compared with the initial commands of the primary actor
`recordings/`: matched 138 `command_id`actions and their order. For everyone
the actions of his frame and `t` coincided with `started.t_game_ms` Mac replay. All 3163 lines
HP coincided with the last observation of the primary actor no later than the corresponding
frame Mac. The head is in the frame on all 3163 frames; missed and out
outside frame coordinates exported as `null` (synthetically verified).
All reruns ended with `replay_end`: accepted 138, rejected 0,
observation_mismatches 0.

 Linux journals are stored locally in the
`~/.local/share/gothic-ai/explain/combat-ai/data/replay-track/film/p30-<seed>/`.
 `~/gothic-ai/replay-track/` work folders on dev-ubuntu and
`~/gothic-ai/replay-mac/`  Ryzen deleted after copying results.

## Point on the frames of the original Mac-rollers

JPG obtained from marked frames **Mac `duel.mp4`**, reduced to 960×540 and compressed with approximately quality 80. The coordinates in the table refer to the original frame 1920×1080.
Red dot 5×5 with white frame 11×11 is plotted by `ffmpeg drawbox` coordinates
Linux-track down. All six source images are viewed: the dot is on the head
P30-bandit. Staff numbers start from scratch. The yellow marker above NPC is already there
base-roll; check point - red, in a white frame.

| Scene | Frame | Time for roller | Head coordinates x, y | JPG |
|---|---:|---:|---:|---|
| Open arena, 100000 | 45 | 1,5 s | 1150,9; 478,6 | [frame 45](images/p30-100000-frame-0045.jpg) |
| Open arena, 100000 | 180 | 6 s | 1099,4; 481,3 | [frame 180](images/p30-100000-frame-0180.jpg) |
| Open arena, 100000 | 300 | 10 s | 1127,1; 467,5 | [frame 300](images/p30-100000-frame-0300.jpg) |
| The wall, 100004 | 45 | 1,5 s | 1139,6; 494,7 | [frame 45](images/p30-100004-frame-0045.jpg) |
| The wall, 100004 | 120 | 4 s | 1259,4; 507,3 | [frame 120](images/p30-100004-frame-0120.jpg) |
| The wall, 100004 | 210 | 7 s | 1143,3; 504,0 | [frame 210](images/p30-100004-frame-0210.jpg) |

For example, for the first JPG:

```sh
ffmpeg -i duel.mp4 -vf 'select=eq(n\,45),drawbox=x=1145.9:y=473.6:w=11:h=11:color=white:t=1,drawbox=x=1148.9:y=476.6:w=5:h=5:color=red:t=fill,scale=960:540:flags=lanczos' -frames:v 1 -q:v 4 -pix_fmt yuvj420p frame-0045.jpg
```

## Teams and tests

`prepare --track-head` takes the script symbol of the primary actor from the `reset_ready`
and then add a track before `rec`. `labels` read magazines without starting a game:

```sh
python3 scripts/body_replay_film.py prepare NAME=EPISODE_DIR --output FILM_DIR --track-head
python3 scripts/body_replay_film.py labels FILM_DIR/NAME --output FOOTAGE_DIR/actions.json
cd body-service
uv run pytest -q ../scripts/tests/test_body_replay_film.py ../scripts/tests/test_body_schedule_equivalence.py
```

Result: **22 passed in 1.10s**, exit 0. Tests check track option,
clockwork, HP, primary actor filtering, delay between `accepted` and
`started`, action names, `null` out of frame, output path and failure in incomplete
or controversial journals.  Linux build and all eight renders — exit 0.

Dimensions of JPG (byte): `100000/0045` — 104941; `100000/0180` — 106551; `100000/0300` — 100417; `100004/0045` — 106280; `100004/0120` — 106995; `100004/0210` — 104807. Total 629991 byte; each file is less than a 150000 byte.
