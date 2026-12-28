# Stage 9.2: third round and video fights

15 october 2026 of the year Ryzen 9 3950X (training and evaluation) dev-ubuntu (video). Third round
self-imitation class-free weights and 2048 scores of fresh duels. **Both models self-imitation
stronger BC and that's the big thing about winning** BC lost 40 duels 2048, R2u — 11, R3u — 3
(McNemar p < 0,0001). R3u stronger than R2u (10 vs. 2, p = 0,039), but the gain is already smaller:
+13 HP after +40  R2u.  realtime R3u wins 64 duels from 64, ticks in tick with lockstep.

Fights filmed in a render game: duels recorded in lockstep are played by the test bench team
`bodyreplay` and match the tick-to-tick recording. Video — [below](#video). Style uniform: both
models win with one bundle step to "the enemy - a blow from the front". Self-imitation makes
cleaner and removes careful maneuvers. Long battles and defeats begin with a series of expectations on the ground.

## Protocol of the round 3

Like [R2u](../2026-10-15-self-imitation-v2/README.md), without class weights on its own rows:

- collection R2u with T=1, 2016 duels on seed 50000+ (seed 4), 1994 win;
- selection: Best 25% wins, 504 duels (1,46), 3163 chank;
-  R2u training: in half with BC-chanks 4 era, AdamW 1e-4, 8 minute CPU in 16 flow.

Libra R3u: `23758d61…`. Evaluation: greedy (T=0) on 2048 duels seed 100000–102047. These are seed not
intersect neither with the training rounds (30000+, 40000+, 50000+), nor with the previous postponed
sampling (90000+). Each model completed a 2048 duel in about a minute.

## 2048 duel

| Model | Victories | Defeat | HP from 300 | No damage | Duration of victories | Longest one | Dueling decisions | Account |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| BC | 2008 | 40 | 218,2 | 78 | 15,3 s | 47,2 s | 28,3 | 1,270 |
| R2u (`5b3e8c37…`) | 2037 | 11 | 257,7 | 838 | 12,3 s | 34,7 s | 22,6 | 1,377 |
| **R3u** (`23758d61…`) | **2045** | **3** | **270,8** | **1132** | **11,5 with** | 30,4 s | 21,7 | **1,410** |

"No damage" – duels, where the model did not lose any HP.

Pairs, on the same duels (95% intervals):

| A → B | Only A/only B | McNemar p | ΔHP | Δ accounts |
|---|---:|---:|---:|---:|
| BC → R2u | 9 / 38 | < 0,0001 | +39,5 ± 3,6 | +0,106 ± 0,018 |
| BC → R3u | 2 / 39 | < 0,0001 | +52,7 ± 3,5 | +0,139 ± 0,017 |
| R2u → R3u | 2 / 10 | 0,039 | +13,2 ± 2,1 | +0,033 ± 0,009 |

 R3u (336, seed 95000+):  112/112 distance, 112/112 attack, neutral block
0/112, like BC and R2u.

## Realtime

The same 64 delayed duels (seed 90000–90063) driver gate in the living world with isolated
generator:

| | BC | R2u | R3u |
|---|---:|---:|---:|
| Victories | 63/64 | 64/64 | **64/64** |
| HP from 300 | 226,6 | 266,4 | **275,3** |
| Duration of victories | 14,6 s | 12,1 s | **11,6 with** |
| Fallback / neural control | 0 / 1,0 | 0 / 1,0 | 0 / 1,0 |

Lockstep-the collector on the same duels coincided with the realtime R3u tick in the 64 from the 64.

## Style in numbers

Share of decisions in 2048 duels:

| Action | BC | R2u | R3u |
|---|---:|---:|---:|
| `approach` | 29,2% | 37,5% | 38,7% |
| `attack_front` | 28,1% | 34,2% | 33,3% |
| `attack_left` / `attack_right` | 1,6 / 3,0% | 0,9 / 3,5% | 1,2 / 4,8% |
| `wait_200` | 11,6% | 9,6% | 12,7% |
| `strafe_right` | 9,8% | 4,4% | 2,0% |
| `turn_to_target` | 5,5% | 3,8% | 2,8% |
| `block` | 5,6% | 3,9% | 2,9% |
| `strafe_left` | 2,2% | 0,7% | 0,3% |
| `jump_back` | 2,2% | 1,4% | 1,3% |
| `wait_300` | 1,1% | 0,1% | 0,0% |

Each round makes politics more straightforward: more convergences and strikes, fewer streifs, blocks
and rebound. More often, only side kicks on the right and short expectations became. Against native AI, it's
win. Whether this style will work against other adversaries, this assessment does not test.

## Video

Four duels from the Deferred (seed 90000–90063), BC on the left, R2u on the right. The yellow dot is over
participant under the control of the model, the opponent is the native AI. The signature below is the outcome, HP model and
battle-length.

| duel | BC | R2u | Why is it taken off |
|---|---|---|---|
| 90000 | winning, 230 HP, 12,7 s | winning, 300 HP, 11,3 s | duel |
| 90014 | **defeat**, 0 HP, 18,7 s | winning, 230 HP, 16,1 s | BC lose |
| 90049 | winning, 66 HP, 31,0 s | winning, 300 HP, 12,7 s | BC barely wins |
| 90058 | winning, 294 HP, 9,0 s | winning, 218 HP, 19,6 s | R2u worse BC |

Decision sequences (A - convergence, F/L/R - front, left, right, B - block,
w/W —  200/300 ms expectation, < > - streif, t - turn, J - rebound):

| duel | BC | R2u |
|---|---|---|
| 90000 | `>BAFAFAFAFAFAFAFAFAF` | `ARAwFAFAFAFAFAFAFAF` |
| 90014 | `AwR<>>>AwwwRBF<wBJJWWwwwwwwwwwwt>B>BAF` | `AwwR<>>><AwBBtAFAFAFAFAFAFAF` |
| 90049 | `>>BtAFAFAF>AR>wBJJWWwww<<BAFtFtFtAFtFBJJAw>>w>wBtAFAFAFAFAFAF` | `AFAFAFAFAFAFAFAFAFAF` |
| 90058 | `>BtAFAFAFAFAFAF` | `AR>>A>>>wRwwwwwwwwwww>>>BtAFAFAFAFAFAF` |

What do you see:

- **The same bundle wins: a step to the opponent and a strike from the front (`AF`), repeated before the attack
  ** Against native AI, this works in both models. Side impacts, blocks and
  rebounds are episodes, not style.
- BC usually starts with caution: streak, block, turn, then bundle. R2u more often
  (90049: twenty `AF` solutions in a row, damageless 12,7 fight with).
- Loss and long fights grow from pauses.  90014 BC after streaks and two rebounds is on
   12 expectations in a row under impact and falls.  90058 also has 11 expectations in a row for R2u
  three times longer than the BC. Training such pauses reduced, but not removed: the share of `wait_200` in the
  R3u again 12,7%.
- It looks like a monotonous fight, with two bandits coming "together and" cutting in front,
  that's the same tactic that a player usually uses to beat their native AI. Diversity (circumventions, impacts with
  ) self-imitation does not add, but removes.

Videos (1920×540, 30 personnel/s 94 c all four pairs) are in the dev-ubuntu in
`~/gothic-ai/body-video/out`: `bc-vs-r2u-<seed>.mp4` common `bc-vs-r2u-all-small.mp4`.

### How it's taken

Runner without rendering, so the re-recording is removed
([`scripts/body_replay_film.py`](../../../scripts/body_replay_film.py)):

1. Collector records duel in lockstep on dev-ubuntu (`--keep-journals`, T=0).
2. `prepare` pulls out of the logs arena reset settings and received commands of the main participant.
   Time of each team - the number of steps from the first shot after the reset.
3. Render game (`Gothic2Notr`, Xvfb, lavapipe) plays the beginning of the same booth scenario.
    `bodyarena` is replaced by `bodyreplay` (`Jivat/common/game/bodyreplay.cpp`): the same
   arena from the same line, then everything that runner and driver do between steps – subscription to the new arena
   observations, snapshot, body capture, start, heartbeat and commands on the same steps. Teams are coming
   conventionally `BodyController`.  `cam two arena` camera holds both participants.
4. He writes the same journals as runner. `body_schedule_equivalence.py` compares them to the record.

Check: commands, all lines of observations and the final shot of the arena matched the headless recording
in all 8 repetitions (4 duels × BC and R2u): 45–178 command lines and 413–1405 observation lines
duel. The dev-ubuntu entries also matched the Ryzen: BC 63/64 s HP 226,56 and R2u 64/64 s HP
266,41 the same 64 duels as realtime duels on Ryzen, and the same outcome for each duel shot.

### Black and white picture on lavapipe

The first frame was two-colored: white sky and illuminated places, the rest black. On the software
renderers (lavapipe, Mesa 26) in celestial LUT fall NaN. Through the brightness of the sky they do
near-exposure 10⁷, through `skyIrradiance` numb out. Which one LUT
source, undetermined. Helped zero NaN/Inf output of all celestial LUT: function
`finiteOrZero`  `shader/common.glsl` is called in six shaders. On GPU, the end values
she doesn't change. Previous lavapipe (stage 2) have checked for matching
simulations, not pictures.

## Limitations

- Opponent One: Native AI is one-on-one in an open arena. `near_wall` not included in the assessment.
-  gate (Delays, 4 NPC load) thresholds for R2u and R3u were not measured.
- The variety of activities narrows with each round (above).
- `bodyreplay` it loses only `native_duel`, where the body is guided by one side.

## Next steps

- Complete gate procedure for R3u, including `near_wall` and 4 NPC load, before moving the scales.
- The fourth round will probably give even less: defeats already 3 on the third round 2048. Next, we need opponents
  stronger than native AI (9.3: pool of past versions, self-play).

Data on Ryzen (`~/gothic-ai/body/rl`): `v2-r3u-collect`, `v2-r3u-train`, scores
`v2-big-{bc,r2u,r3u}`, `v2-tasks-r3u`, realtime `rt-duels-v2/r3u` and
`compare-{bc,r2u}-r3u.json`, check-up `v2-r3u-rtcheck`. Video on dev-ubuntu:
`~/gothic-ai/body-video/{rec,film}`.
