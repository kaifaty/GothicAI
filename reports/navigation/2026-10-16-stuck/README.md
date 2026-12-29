# Getting stuck in NPC in a regular game

2026-10-16, stage 1 [navigation](../../../docs/navigation.md).

**In eight local hourly observations – 0 stuck behind 8,0008 of the game hour.**
Each window had NPC for the purpose of the course: total 90 observations of NPC walking, summed up by windows.
It’s not the 90 of different characters: one NPC can count in the morning and evening.

## How did you think

- The detector is only activated through `JIVAT_STUCK_LOG=<абсолютный путь>`. It works with
  `GOTHIC_AI=0`, serverless. Without a variable, there is no instance, subscriptions to beats and bypasses NPC.
  Bridge protocol hasn't changed.
- There is an active goal of movement or a ready go-to in the head of the queue, but a shift over the sliding
  3 with less than 50 cm - the beginning of getting stuck. End: shifting more 100 cm from the beginning of the episode,
  termination/change of purpose or interruption. All three-dimensional distances. Thresholds are constants
  `StuckProgress`; observation no more than once in 250 ms, rounded to the stroke of the engine.
- Hero, dead, unconscious, fighting, dialogue and classes at fixed objects are excluded.
  Walking to the place of study is taken into account; standing in it, no. The NPC counter includes animals.
- Episode duration: Seconds of simulation, including the first 3 from the detection window, not
  seconds of the Wall Clock and the Unaccelerated Clock of the World. Observation break marked `censored`.
- A regular game writes all the suitable NPC world. For this comparison, `stuck begin` fixes
  field **30 m from a still hero**. This is the realm of complete AI; long-range NPC, too
  updated, but not included in the table. Number of walkers - unique NPC purposefully
  motions detected by a detector inside a particular window.

## Eight observations

Ryzen 9 3950X, Linux, own assembly of `Gothic2Notr` and `gothic-body-runner` from
`002033a0`. Runner worked sequentially, `nice 10`, lockstep, without window, graphics
and audio device, models and server, under the common `~/gothic-ai/body-simulation.lock`.
Clean process and one original saved game of the first chapter per window
(SHA-256 `c2852f4c009f23225e1c9c70f564ca36b4c12e8220736d1c72a1dbfce8d3372f`).

 06:59 or 19:59 is placed in front of the window, the hero is transferred to the point, then the world lives
4 simulated. In the measured interval there are no NPC commands and hero input. Every window:
**248 300  = 3 600 350 ms  = 1,000097 game hour**,
with 06:59:58,000 up to 07:59:58,350 either with 19:59:58,000 up to 20:59:58,350.
The coordinates of the hero before and after each window matched in the test environment magazine.

| Hero's place and point | Window | Shushed NPC | Stuck | Game hour | Median / maximum duration |
|---|---|---:|---:|---:|---|
| Khorinis Market, `NW_CITY_MERCHANT_PATH_20` | morning | 12 | 0 | 0 | — / — |
| Khorinis Market, `NW_CITY_MERCHANT_PATH_20` | evening | 21 | 0 | 0 | — / — |
| harbor, `NW_CITY_HABOUR_06_B` | morning | 1 | 0 | 0 | — / — |
| harbor, `NW_CITY_HABOUR_06_B` | evening | 2 | 0 | 0 | — / — |
| Onara Farm, `NW_BIGFARM_HOUSE_OUT_04` | morning | 20 | 0 | 0 | — / — |
| Onara Farm, `NW_BIGFARM_HOUSE_OUT_04` | evening | 8 | 0 | 0 | — / — |
| Lobart Farm, `NW_FARM1_ENTRANCE_01` | morning | 14 | 0 | 0 | — / — |
| Lobart Farm, `NW_FARM1_ENTRANCE_01` | evening | 12 | 0 | 0 | — / — |

Median and maximum are not defined: there are no episodes in the measured windows, including
border-line. Only 1–2 NPC went out the window in the harbor, so there is a sample
particularly small. Eight simulations took 369,329 from wall time, no worlds loaded.

### Top-10 place

**Empty:** there are no stuck spots in normal hourly observations, so there are no places to rank
near-waypoint. Place names are matched precisely through `points[waypoint]`
in [places.json](../../../server/src/gothic_ai/gamedata/places.json), without prefix guessing.
The control episode below is not included in this statistic.

## Checking for intentional sticking

[Scenario](intentional.bench) puts Malet on the ground at `NW_FARM1_ENTRANCE_03`, at the entrance
into the barn, and sends the usual `npcgo` to `FP_ROAM_FARM1_SHEEP_09` to pasture.
This is a direct free point request, without server replacement `Place.waynet`.
While walking, NPC is not fixed in place or teleported.

It runs from `(14926, 1739, -15914)` to the `(14112, 1800, -15989)` barrier, about
8,2 and then there's 20 s, but the goal is **12,48 m**. V
[JSONL](raw/intentional.jsonl) exactly one control episode:

| NPC | Nearest vapoint | Book place | Duration | What's the end of it |
|---|---|---|---:|---|
| mallet, `BAU_954_MALETH` | `NW_FARM1_PATH_01` | lobart | 28,867 s | `movement_ended`: stand-up |

The beginning of the episode is 27 927 ms, detection is 30 927 ms: exactly 3 from the window.
The record contains the window’s starting point, target, NPC, nearest vapoint, world time, and cause
completion. This is the end of the episode, `censored=false`.

## Conclusion

The usual routines go through a network of paths and in these windows are not stuck ever. Stuck straight
passage to the free (point control test bench). So the measurement does not answer whether you need to learn to walk:
it shows where to measure it next - straight moves, chases, server commands (orders,
conductor). The first measure for them is a navigation grid without training (stage 2);
new goals and obstacles are not covered by this local measurement.

## Data and repetition

Raw JSONL is stored without filtration and takes up **6097 byte**; near-in `.summary.json`:

- [morning](raw/market-7.jsonl), [evening](raw/market-20.jsonl);
- [harbour, morning](raw/harbour-7.jsonl), [evening](raw/harbour-20.jsonl);
- [Morning, Nalar](raw/onar-7.jsonl), [evening](raw/onar-20.jsonl);
- [Lobart, morning](raw/lobart-7.jsonl), [evening](raw/lobart-20.jsonl);
- [check-post](raw/intentional.jsonl).

**You need a filter for the table `sample == <имя окна>`** (`market-7` etc.). In every ordinary
JSONL there's another line of `sample=gameplay`: faraway blood fly before local swelling
windows closed when they are started. These eight recordings of training outside the observation area
saved as is, but in the table and top-10 not included.  `unique_walkers` numbers and exact numbers
the window boundaries are in the adjacent `<имя>.summary.json`, in the element of the same name `observations`.

[run.sh](run.sh) creates eight scripts and runs them under a common lock, one at a time
play. Run on Ryzen from this repository copy; path `RUNNER`, `SAVE`,
`GOTHIC_DIR`, `OUT` it should be absolute, `OUT` is a new folder. For the ordinary life:

```sh
RUNNER=/absolute/build/jivat/gothic-body-runner \
SAVE=/absolute/save_slot_1.sav GOTHIC_DIR=/absolute/game OUT=/absolute/stuck-rerun \
  bash reports/navigation/2026-10-16-stuck/run.sh
```

Same variables with `fixture` argument trigger intentional stuckness.
Verified: assembling both executable files, control test bench, all eight windows;
 `StuckProgress` — 62 Threshold Checking, Sliding Windows and Recovery Contract.
 JSON checked, the number of records matched with the summaries, the duration of each window,
immobility of the hero and the absence of errors of the team test bench.  Python server has not changed;
 pytest and e2e regression did not start.
