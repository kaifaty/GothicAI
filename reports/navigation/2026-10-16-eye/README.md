# Navigation Eye NPC: Calibration and price

2026-10-16, [layer 3 navigation](../../../docs/navigation.md#layer-3-what-npc-sees-and-remembers).

**For the first training take 238 rays and center 100 m:**  Ryzen 20 NPC requires a 14,1–15,5% core, 50 NPC — 37,7–39,4%.  500 and 1036 layouts are approximately 2,1 and 4,2 times more expensive;  1036 50 NPC rays no longer support real time Ryzen. The limit for playing Mac remains open: a short meter is missed due to running the game.

## What does the eye count

Separate [NavigationEye](../../../Jivat/common/game/navigationeye.cpp), without changes to 16 rays of the body of combat, walking and bridge protocol. The rays begin in the applied scalp bone after animation, gaze and posture corrections; direction is taken from the same bone. The eye does not address the network of paths or the map: the points of the world use only the test bench to accommodate participants.

Jolt checks physical forms of the world, static and mobile wobs, objects, bodies NPC and the surface of water. Visual duplicates of collisions are excluded;  NPC body is excluded by filter. A door or lift is defined as a movable wob by the actual type of physical body.

| Choices in the team | Rays | Azimuths: centre + edges | Vertical rows | Centre/Edge Step | Vertical step |
|---|---:|---:|---:|---:|---:|
| 250 | **238** = 182 + 56 | 13 + 4 | 14 | 10° / 20° | 10° |
| 500 | **500** = 420 + 80 | 21 + 4 | 20 | 6° / 20° | 6,842° |
| 1000 | **1036** = 812 + 224 | 29 + 8 | 28 | 4,286° / 10° | 4,815° |

Center – from −60° to +60° inclusive, edges – to ±100°. The 160° back sector is empty. All rows cover from −70° to +60° relative to the head. Inside each section, the angle step is constant at any distance: the points on a distant object are less.

Center reaches 100 m, edge - 30 m. In the center variant, 20 m edges are also limited to 20 m;  50 and 100 m remain at the centre of the edges 30 m. **Frequency boundary - 10 m:** this segment of each beam is updated on each solution, 10 Hz; free continuation updated by 2 Hz. If a nearby obstacle blocked the beam, a long-distance request is not required. The first update is complete, after it the stored distance stores the initial position of the head and the time of its measurement. This is an old observation that can be transferred to a future memory card.

For the beam, the distance, `world / static_vob / movable_vob / npc / water / none`, the normalized sign vertical component of the normal, the beginning, direction, point of hit and the times of near and far measurements are stored. `none` means free ray to its limit. **Maximum range multiplier one, `rangeMultiplier=1`; night and fog are not modelled.** The frequency boundary of 10 m does not depend on it.

## Sizing

Both PNG - fresh, full eye from **500 rays**, with a view from above, side and enlargement of the near area. Points are real hits; pale lines without dots - free rays. Angles and distances not derived from the game's picture.

**Khorinis Market**, `NW_CITY_MERCHANT_PATH_01`: 357 infections, including 2 in NPC, 17 in static and 6 in mobile. Six hits to vertical surfaces further than 30 m; furthest — **54,4 m**.

![Market: cone and points of hits from above and side](market.png)

**Lobart Farm, outside the pasture fence:** reference point about `(14385, 1730, −15968)` cm, a look at `FP_ROAM_FARM1_SHEEP_09`. It is located on the side of the barn, about 2,5 m in front of the confirmed Malet stuck place;  `NW_FARM1_PATH_01` is already inside the pasture and is only used for field measurement. The eye gives **13 near hits to the almost vertical surface of a static poop** in the central 120°; nearest - **2,39 m**, the fence marked on the increase. Nine vertical hits further than 30 m, the geometry of the world visible up to **95,8 m**.

![Lobart Farm: Close Fence and Long-Range Geometry](lobart.png)

[Full beams of both calibrations and wall checks](raw/snapshots.jsonl) they also contain normal, head posture and time. This is the geometry control of the sensor; the quality of trained walking with 238 rays was not checked by this.

## The wall at the back

In the real world, around `DOWNTOWN`, one NPC stays on one reference point and unfolds in front of one wall. Distance from head to plane: **98,83 back-to-back**, **101,17 face-on**. At 1036 rays **behind 0 hits, front 652**. The hits are considered on the actual plane of the wall with a tolerance of 8 cm, and not on the conditional small rectangle. The `wall-back` images are saved and `wall-front`, [result and coordinates](raw/events.jsonl).

End wall tested. In the field 200° extreme 10° on each side go behind the side plane of the head: a sufficiently wide wall is able to reach the periphery. The central rear 160° rays do not contain.

## Cost

Ryzen 9 3950X, RelWithDebInfo,  `gothic-body-runner`, `--mode lockstep`, without window, graphics and audio. For each NPC location and number, one base without an eye and nine windows with an eye: 3 layout × 3 range. Totally **54 configuration, 144 000 Updates**. In fact, everywhere **10 Hz game time**, the full updates were made **20%**. All 10/20/50 observers had existing Jolt forms.

Downtown 100 m. Price of one NPC combined by participants and window updates; median and p95 include near- and full updates. The percentage of the core is calculated at **middle-class** price, including dal: `сумма eye_us / игровые секунды / 10000`. 100% it means a second of operation of one core per second of play. `Runner ×` — the ratio of window time to base time NPC; more than one means slowing down.

| Place | NPC | Rays | Median, Mx | p95, µs | % kernel-on-all | Runner × |
|---|---:|---:|---:|---:|---:|---:|
| Market | 20 | 238 | 749,3 | 911,4 | 15,47 | 1,77 |
| Market | 20 | 500 | 1556,4 | 1894,6 | 31,99 | 2,60 |
| Market | 20 | 1036 | 3185,7 | 3838,4 | 65,42 | 4,26 |
| Market | 50 | 238 | 772,3 | 957,7 | 39,44 | 2,80 |
| Market | 50 | 500 | 1591,1 | 2003,9 | 81,56 | 4,73 |
| Market | 50 | 1036 | 3268,3 | 4086,2 | 167,12 | 8,66 |
| Lobart's field | 20 | 238 | 673,0 | 920,3 | 14,12 | 1,71 |
| Lobart's field | 20 | 500 | 1396,1 | 1912,6 | 29,17 | 2,48 |
| Lobart's field | 20 | 1036 | 2845,0 | 3930,2 | 59,65 | 4,01 |
| Lobart's field | 50 | 238 | 743,0 | 939,0 | 37,70 | 2,75 |
| Lobart's field | 50 | 500 | 1533,3 | 1955,4 | 77,93 | 4,61 |
| Lobart's field | 50 | 1036 | 3128,1 | 3981,3 | 159,55 | 8,37 |

**Full matrix including 10 NPC and ranges 20/50/100 m:** [table of all 54 windows](raw/cost-table.md), [CSV](raw/cost.csv), [JSONL base-wise](raw/spans.jsonl).  JSONL has separate statistics for near and full updates, the number of real requests, process time and frequency.

The increase in the center from 20 to 100 m changed the average price of just **+0,35…1,34%** over 18 comparable pairs; median +0,61%. In these scenes, the main price is determined by the number of short-term requests, and the reduction of range almost does not save. This is one run with 10-second windows, so small differences should not be considered an accurate estimate of the causal effect of beam length.

With 238 rays, 50 NPC gives **1,64–1,68 playtime** a Ryzen; with 500 — 0,97–1,00, with 1036 — 0,53–0,55. It’s runner with full world and eyes, no graphics and no politics. Synchronous package of 50 eyes on 238 rays takes on average about 38–39 ms: when included in the live game updates NPC should be distributed by frames.

## Conditions and inspections

- All the heavy Ryzen action was under `~/gothic-ai/body-simulation.lock`, in its own folder `~/gothic-ai/nav-eye/`; paths of withdrawal. Waiting for the castle is excluded from the figures. Sources of the measured eye — `6f43c618`; subsequent refinement of the calibration position did not change the eye calculation or measured scenes.
- Noon, `NW_CITY_MERCHANT_PATH_01` Market and Field `NW_FARM1_PATH_01`. Different real ones NPC they are on the right foot, within 18,5 from the hero, with different directions of the body. Nearby residents are frozen equally for base and eye, far-flung parts of the world work normally.
- Each window: 2 with warming and 10 with measuring. The renewal of the eye itself is measured, including obtaining a head posture and cache work. Timers accumulate in memory, JSONL is recorded after the timer stops; photos are called separately. Extra battle logs off `JIVAT_BODY_TRACE=0`; body-observations off.
- **The engine and runner were built on Ryzen and Mac.** `check-navigation-eye` passed on both machines: 238/500/1036 rays, geometry of angles and distances, multiplier, water, static / mobile wob, wall in front of 105/256/508 hits and behind 0 in all layouts. The real wall is further inspected above.  pytest and e2e are not fully operational; `server/` unchanged.
- After combining with `main` (`b9d7da98`, nav-mesh and NPC CharacterVirtual), the assembly of both executable files and the contract were re-passed on the project Mac.  Ryzen replay cancelled after more than 9 minutes of waiting for a busy lock;  Ryzen assembly and matrix are among the above measurement source. The calculation of the eye during the combination did not change, the conflicting commands and the reset of the test benchs were saved together.
- **Mac M1 Pro, 32 GB:** this problem is missed: Mac was a game of another task. Separately filmed on the same day, below.

## Mac M1 Pro

Post-merger, 2026-10-16. `gothic-body-runner` from `main` (`8db330df`) to Mac, `--mode lockstep`, without window. Conservation is the same as on Ryzen (SHA-256 `c2852f…3372f`). Market, center 100 m, near 10 Hz, far 2 Hz. There was no game on Mac before it was launched pytest. [Scripts](raw/mac-market-20.bench) and [window-pieces](raw/mac-spans.jsonl).

| NPC | Rays | Median, Mx | p95, µs | % kernel-on-all | Runner × |
|---:|---:|---:|---:|---:|---:|
| 20 | 238 | 599,0 | 755,5 | 12,5 | 1,32 |
| 20 | 500 | 1254,1 | 1684,0 | 26,2 | 1,72 |
| 50 | 238 | 609,9 | 793,0 | 31,9 | 1,51 |
| 50 | 500 | 1282,5 | 1953,7 | 71,8 | 2,47 |

One eye upgrade to M1 Pro is about 20% cheaper  Ryzen (market, 238 rays: 599 vs. 749 µs). In the game with 60 frames per second and updates dispersed by frame 20 NPC with an eye are about 2 ms frame, 50 - about 5 ms. It's on the same stream;  Jolt rays only read the world, so the eye can be taken out of the main stream.
- Ordinary NPC outside the realm of existing living Jolt forms (approximately 20 m from the hero) will not be hit by a beam like this NPC. The geometry of the world and wobs is checked at full range. No new physical proxies and walking controls were added to this task.

## Repeat

[`run.sh`](run.sh) holds a common lock throughout assembly, short preparation check, matrix and separate fence calibration. You need the source of this branch in `~/gothic-ai/nav-eye/source/`, the general game data and a copy of the original `save_slot_1.sav` in the task folder. Existing results directories are not overwritten.

On Ryzen:

```sh
TASK="$HOME/gothic-ai/nav-eye"
OUT="$TASK/runs/eye-$(date +%Y%m%d-%H%M%S)" \
  SAVE="$TASK/save_slot_1.sav" GOTHIC_DIR="$HOME/gothic-ai/game" \
  bash "$TASK/source/reports/navigation/2026-10-16-eye/run.sh" all
```

`build`, `matrix`, `calibrate` perform the stages separately. The full matrix is forbidden by the script on Mac. For a short Mac measurement from the root worktree, absolute `BUILD`, `SAVE`, `GOTHIC_DIR` and `OUT`,  `run.sh mac` is then called: it checks `pgrep` itself and skips the launch with a blank result.

After copying the results catalogue in `RESULTS`:

```sh
uv run --with matplotlib python reports/navigation/2026-10-16-eye/render.py \
  "$RESULTS" reports/navigation/2026-10-16-eye/raw
```

[`render.py`](render.py) checks the completeness of the matrix, frequency, NPC shape, the absence of devices and the result of the wall, then collects tables, JSONL and PNG. Individual strings of all updates remain in the `eye-timing.jsonl` of each launch; the repository includes the aggregates of each window and the full calibration beams.
