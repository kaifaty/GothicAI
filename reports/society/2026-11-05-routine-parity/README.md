# Regular parity: the core of the test bench of society against the native day of the engine

Date: 5 November 2026. Second half of step C2 [community-test bench](../../../docs/society-sim.md#construction-arrangements): day "only by schedule" at the core `society-core` day-to-day `npc-day-parity`.

- **Reference:** `/mnt/shared/gothic-ai/headless-bench/runs/day-headless-full` — worldwide Ryzen 2 November, `full`,  73106, 1440 min, mark every 5 min, 1053 NPC ([measurement](../../compute/2026-11-02-headless-bench/README.md)). The neighboring `day-window-full` is the same in ZS, order and position, checking with it gives the same numbers.
- **Unloading:** `society-world` v2 kernel assembly (`engine_commit` `c4b7201d`), base `9dbf2e57…`, Mac.
- **The core:** `gothic-society-day --world world.json --out core` (0 grain, one day).
- **Bridging:** [`scripts/society_parity.py`](../../../scripts/society_parity.py); its output is [`parity.md`](parity.md) and [`parity.json`](parity.json), JSON and all 531 transitions over time.

## Outcome

On a day around the world, by 370 people, 289 marks per person:

| Threshold | Was (core v1, unloading v1) | Stallo | Threshold |
|---|---|---|---|
| same as `ZS_*` outside the transition windows | 76,82% | **99,76%** from 104 178 | ≥ 95% |
| kernel space within 10 m of the engine outside windows, without states that go by themselves | 99,46% | **99,77%** from 94 706 | ≥ 90% |
| error of path time on transitions, median \| core - engine\| | 3,24 min | **0,37 min** (p90 2,17) | ≤ 2 min |

All three thresholds passed. With self-propelled states, the place coincides in 99,79% marks, that is, the exception to the result almost does not affect the. In the transition windows (2752 mark) the state coincides in 92,33%, the place in the 89,43%. The windows that were not closed in the engine were 1248: 89,34% and Q 85,42%.

Travel time – 531 transition, where NPC goes beyond 10 m and the engine reaches a point in the same record. In the engine, the median path 7,05 min. The core is on average faster per 0,25 min: this is the median error with the sign.

## Measurement method

The kernel and engine markings are reduced by the NPC key and a minute from the start. Only people count: `person` in unloading, no hero.

- **Transition window.** Day engine cut into episodes on the events of `ta` magazine. The episode window runs from the start of the recording to the first mark, where the NPC engine is within 10 m of the recording point. If he doesn't make it to the end of the recording, the window is open for the entire episode. If NPC was already in 10 m at the time of the shift, there is no window. There is no window without a point (`waypoint: null`).
- **Place.** Distance in 3D between NPC position in engine log and kernel position. The kernel writes it into marks: the point where NPC stands, or the place on the path is in the past tense. The position of NPC in the engine below the point on 45–54 cm (median 50), this is within the tolerance.
- **Completeness.** Day marks - from the engine magazine cap (`minutes`, `period_min`). Each mark of a person that is not in the engine log or in the kernel marks is considered missed, and checking the completeness requires their zero: the cropped journal will not come down in a short day.
- **Time to go.** For a closed-window episode, the time is taken from the start of recording until NPC is in 10 m from the point of entry. For the engine and for the kernel, it is considered the same, according to their five-minute positions: the first mark inside the 10 m is taken and the previous one, the border crossing is interpolated linearly. The first point in the series is the place at the time of the change: the engine from the `ta` event, the kernel from its `society-day.journal` log: the point where it stands after the last arrival, transfer or onset of the state, and on the way - linearly in time between the points of departure and arrival. Marks are not suitable for this: between them NPC could leave after the start of recording. Error - kernel minus engine; the transition where the nucleus never reached enters the median as an infinite error.
- **Self-propelled states** (`SELF_MOVING` in utility) – states in which the engine drives NPC itself. `ZS_PICK_FP`, `ZS_RAKE_FP`, `ZS_SWEEP_FP`  `ZS_PRAY_INNOS_FP` goes from free point to free point (`AI_GotoNextFP`), `ZS_MM_RTN_ROAM` wanders through the `FP_ROAM`. The kernel holds NPC at the record point. These states are not included in the threshold of the place, the threshold of the state is included. Outside the windows, their 9472 mark, and in fact they do not go away from the point: all within 10 m.

## What I had to repeat behind the engine

 v1 nucleus did not match every fourth state, and the journey time was three times worse than the threshold. Almost everything is explained by the six rules of the engine. The nucleus now repeats them; numbers at the beginning – the notable contribution of each rule in the first reconciliation.

1. **`start_aistate`.** This is a 13 005 mark. 45 people without a routine in the engine are not standing idle. 22 the bandit performs `ZS_BANDIT`, 23 Orc – Manager of the monsters `ZS_MM_ALLSCHEDULER`, and the magazine shows the already selected state: `ZS_MM_RTN_ROAM` (18), `ZS_MM_RTN_ORCSIT` (3), `ZS_MM_RTN_REST` (2). The controller selects the first window of the six aivar `AIV_MM_*Start/End` clocks, which is the time or window `OnlyRoutine` (-1). `Npc::tickRoutine` this gives the state a runaway end after 4 hours, so the choice is repeated every 4 hour from start. For example, in 41, the beast " 22–6 sleep, 6–22 food" sleep in a magazine begins at midnight, not in the middle of the night 22:00. That's how everyone behaves NPC with dispatcher: monsters, no dead, no change of state ZS coincidental 99,94% from 194 625 marking.  v2 unloading carries `start_aistate` and clocks `mm_schedule`. Without them, on the upload v1, the state matches only in 87,26% marks.
2. **`ZS_GOTOBED` → `ZS_SLEEP`.** That's 9967 marks. `ZS_GotoBed` leads to the bed and runs `ZS_Sleep` via `AI_StartState` at the same end of the recording. The kernel translates state through `SettleDelay` = 15 with after NPC has stood on the record point. These are the markings now 10 085.
3. **The state begins before the path.** ZS the record starts at its border and the path goes already inside it (`AI_GotoWP` in the boundary `funcIni`). So the engine log shows the new `ZS_*` on the way, and the kernel now shows it too.
4. **Start delay.** In 1552 shifts, people begin their new state through 7, 12, 19, 36 and 151 with after the change of record (p10, p25, median, p75, p90). The old state ends at the next tick of its cycle, the new begins at the next tick of the routine. `StartDelay` = 20 c. one for all.
5. **End of state – by `Npc::endTime`, not by changing the record.** The state ends at the end of his record. If there is a hole in the routine, `Npc::currentRoutine` gives the record that ended last. The engine restarts her state, and `endTime` ends it at the same hour tomorrow.  NPC does not notice the change of records for a whole day. Six people have a hole: Karras, `PAL_208`, `VLK_430`, Rupert, `VLK_475`, `VLK_482`. For example, `VLK_430_BUERGERIN` runs out of cooking in 16:00, a hole in 16:00–16:07, and it stands at the stove all day, although the 16:07 journal shows the `ZS_SMALLTALK`. Rupert urinates (`ZS_PEE`), `VLK_475` chats, and `VLK_482` sleeps all day. Seventh is Fester: his night at the bonfire 20:00–06:00 overlaps 05:00–06:00 fencing, and before 06:00 he sits by the fire, although the record is in force - fencing. The nucleus ends the state separately from the record in force (`stateEndAt`);  784 in these 7 people.
6. **Your walking speed.**  Simplified speed in humans - 84,4–168,6 cm/s, median 113,1. The v2 unloading carries it to everyone NPC. With total median of path error - 1,05 min, p90 — 13,07 min; with its own 0,37 and 2,17. The strongest difference is in patrol paladins `PAL_240`/`PAL_241`: their records change post every hour, and the path to 48 mines the core passes for 48,1 mins against 48,2–48,35 in the engine. They used to go 62 mins and once in 30 hours they missed a circle.

Another rule: the point is closer to 5 m - without a move. Scripts go to `self.wp` only if it is larger than `TA_DIST_SELFWP_MAX` = 500 cm (`NearPointCm`).  9119 lines where a person stands in 5 m from the record point, not on it. Among them are 29 people, whom the engine arrangement put on a free point near the record point: as in the engine, they do not go to it.

## Candidates who have checked and not taken

- **Running against walking.** The ratio of the engine to the core journey time on 485 transitions longer than a minute: p5 0,92, p10 0,95, median 1,04, p90 1,34. Running would give about 0,33. Less 0,6 — 4 transition, all short where the kernel path is longer than the engine path. In routine, people walk in steps.
- **Free point near the recording point.** Outside the windows, the NPC engine is within 1 m of the 20,5% marking point 3 m in 89,6%, 5 m in 98,1%, 8 m is in 99,5%, 10 m - in 99,8% (91 065 marks). The free point engine is looking for in 8 m from NPC (`WayMatrix::distanceThreshold`), so it is almost always inside the threshold. The choice of a point and its employment kernel does not model.
- **The path is horizontally versus straight 3D.** According to 912 junctions, the horizontal route length is 0,998 from 3D in the median 0,961 in p10, 0,924 in Worst. Weighing it in length 0,989. The core is already faster than the engine on 0,25 min, the horizontal would accelerate it by about a second 1%. Time is still counted by the 3D length of the edges, as summed up by the search engine path.
- **Conditions that walk themselves.** Patrol states and `ZS_WALKAROUND` people Khorinis at the start are not. The paladin patrol is their routine (see para. 6).  `ZS_*_FP` and `FP_ROAM` wandering within 10 m – higher.
- **Delay in the end as of.** The median delay is strongly dependent on the old state from the couches and from the shops 32–42 s (`ZS_SLEEP` 42, `ZS_SIT_*` 32–36), at shift after `ZS_SMALLTALK` 8 s  `ZS_PRACTICE_SWORD` 701 s Fencing cycle (Fester) ends only when animation queue is empty. The status table would improve the tail of the path time: 22 transitions Fester error −11,5 min. But we would have to pick it up on the same day, and we don't have any other days. The core holds one delay, StartDelay = 20 s, the median over all shifts.

## What's left and why

Outside the windows, there were no 250 status marks and around 220 location marks:

| Reason | Marks | Can we repeat it |
|---|---|---|
| Leicester (`PC_PSIONIC`) in 10:04 enters the fray (`ZS_ATTACK`),  10:28 to the end of the day speaks to the hero (`ZS_TALK`), 20 m from the campfire | 155 state, 155 of place;  109 is still in the open window | no: the plot with the hero, the hero in the test environment is not |
| Change of state exactly at the mark: the engine between `zs_end` and `zs_start` writes `-`. It's blacksmiths (`ZS_SMITH_*` switching to each other), changing records | near 70 | it doesn't make sense |
| `ZS_GOTOBED`  `ZS_SLEEP` on the minute you arrive at the bed | 15 |  `SettleDelay` laying time, within 5 min |
|  `VLK_487_BUERGERIN` plate in 10,6 m from the recording point | 30 place | the mobsi model is next to the point (C3) |
|  `PAL_226`–`PAL_228` ship guard: 10 mines between decks, engine on ship goes 33 m larger than 10 mines and often does not reach | 24 place; open-window 467 | no: deck geometry, core runs across ribs |

Open windows - 1248 marks. Guards on the ship — 467. Six people with a hole in the routine – 589: the event `ta` engine would send them to a new point, and the state keeps them in place. Leicester - 109, the rest - units.

## Speed and repetition

 `gothic-society-core-contract` contract for Mac M1 Pro under load passes. Worldwide Days: 1,82 ms with empty track cache and 0,60 ms with heated, 11 320 events. Before the rules were 7551 event, 1,1 and 0,27 ms. New events – starting states after a delay, going to sleep and restarting `start_aistate` every 4 hour: like the engine the kernel writes them even when the state is the same ( `BDT_1000_BANDIT_L` – 240,33, 480,67, 721,0, 961,33 and 1201,67 mines vs. 240,35–1201,73 in the engine). Repeat and image in 14:07:30 matched bytes to bytes. Seven days of utility: starting with the second, in each 9914 event. Previously there was 5986–5990: the spread was given by paladins.

## How to reproduce

```sh
scp ryzen:/mnt/shared/gothic-ai/headless-bench/runs/day-headless-full/npc-day{.csv,-events.csv,.json} ref/
gothic-body-runner -g "$GOTHIC_DIR" -g2 --world NEWWORLD.ZEN --society-export "$PWD/world.json"
gothic-society-day --world world.json --out core
python3 scripts/society_parity.py --world world.json --core core --engine ref --out parity.md --json parity.json --check
```

discharge Mac it is more convenient to shoot as well as `mac-contract.sh`: `JIVAT_BASE` from `content-convert resolve-base`hollow `JIVAT_CONTENT` and `JIVAT_TEXTURES`.
