# Short visual memory NPC

2026-10-16. Just the test bench `gothic-body-runner`, [phase 4 navigation](../../../docs/navigation.md). Engine source: `94c2e5a4`.

**The memory keeps the fence seen behind your back:** after turning on 180° - in 1,666 m, when wetting - in 0,745 m; all six reference hits found with an error no greater than 24,1 cm in coordinate. The current eye doesn't get in. Two long-range hits on 55,9 and 96,4 m remain, too. Ryzen: memory update and two card issuance costs **313/482 µs** on NPC, median /p95 for 20 participants; **306/458 µs** for 50. Eye price excluded.

Minute Forgetting checked with neutral keys: **0,772924 → 0,096816**. Completely stationary standing on this slope did not work: the regular movement shifted NPC to **2,282 m**, the path was **2,339 m**. Memory takes that path into account; clean attenuation only in time separately verified by synthetic contract. Walking and physics haven't changed.

## Device and channels

[NavigationMemory](../../../Jivat/common/game/navigationmemory.h) he only takes `NavigationEye::samples()` and his own body posture: legs, direction, playing time. The module does not have access to the world, physics, navigation grid or path network. [Implementation](../../../Jivat/common/game/navigationmemory.cpp) stores world coordinates in two ring windows:

| Scope | Size | cell | Rastrest |
|---|---:|---:|---:|
| Nearby | 16×16 m | 25 cm | 64×64 |
| far | 200×200 m | 2 m | 100×100 |

The windows move when walking; left-window cells are removed. The turn does not rotate the saved raster. `view()` transfers the centers of the world cells in the form of the current body: forward - the direction of the body, to the right - its right side. When combined, the maximum of evidence is retained, without blurring. The result reuses the allocated arrays.

Before hitting, the beam marks only the crossed cells as free space; free beam - to its actually observed end. Nothing is built between the rays. An incomplete near ray does not fill the unseen distance. The cached far beam uses its own world posture and `sampledAtMs`; re-receiving and fresh `nearSampledAtMs` doesn't refresh it. The path is considered at every tic of the body, including the intervals between decisions.

The channels are provided in 0–1:

- `confidence`: maximum certainty of available evidence; 0 signifies.
- `free`: visible free segment or ground within a step of the current legs.
- `wall`: hit near-vertical.
- `ledge`: the ground is above the current legs and above the current height of the step.
- `drop`: the ground below the legs by more than a step, or the air seen below the expected ground level without proof of support.
- `water`: water; `movable`: movable NPC.

The height of the ground is kept absolute and is recalculated relative to the current legs when issuing. The sloped surface outside the ground/wall thresholds retains confidence without a fictional category. Different heights can give `free` and `wall` in the same projection: free air above the fence does not allow you to pass through it. New free observation erases old hit only when passing within **25 cm from its real 3D point**. The coincidence of a two-meter cage and height is not enough – it is separately verified by the contract.

For each testimony:

`confidence = exp(-age_seconds / tau) × exp(-traveled_cm_after_observation / lambda_cm)`.

All settings are collected in `NavigationMemory::Constants`: **τ fixed = 30 with**, **τ mobile = 5 with**, **λ = 30 m**, **step = 50 cm**, earth at `normalY ≥ 0,7`, wall at `|normalY| ≤ 0,3`, admission of denial of hit **25 cm**. These are the starting numbers for subsequent adjustment. The grids occupy about **2,37 MiB/NPC**, two arrays are issued - another **0,43 MiB/NPC**, without small time buffers and rays.

[Stand teams](../../../Jivat/common/game/navigationmemorybench.cpp): `memory on|off <actor>`, `memory snapshot <tag> <actor>`, `memory measure begin <tag>` / `memory measure end`. Number indicates participant `eye setup`;  `id:<текущий world ID>` and instance name are also available. `all` includes the entire pool prepared. After `off → on`, memory begins again. `memory keys` it only transmits the command to the existing `keys` on the current one ID; the keyboardist himself hasn't changed. Images - `memory-snapshots.jsonl`, measurements - `memory-spans.jsonl` and `memory-timing.jsonl`. The bridge hasn't changed.

## Table 1. Contract without Assets

Goal **`check-navigation-memory`**, [synthetic](../../../Jivat/tests/navigation_memory_contract.cpp), [check-out](raw/contract.txt).  Ryzen went all-in on.

| Verification | Result |
|---|---|
| Stone in 5 m, turn 180° | In the form of **5,125 m**, **12,5 cm** error in the 25 cm |
| Non-ray interference |  **0** confidence, the gaps between the beams unknown |
| Before hitting | Crossed cells are free |
| Forgetting by time |  5 with fixed **1 → 0,846482**, mobile **1 → 0,367879** |
| Forgetting along the way | At 10/20/30 m, it decreases strictly monotonously; after 5 with and 30 m **0,311403** |
| Object in 50 m and window shift to 30 m | Long-range scale keeps it ahead in **21 m**, expected 20 m, tolerance 2 m |

Additionally passed: old long-range cache after a new near hit, own times / cache postures, incomplete beam relative heights of the ledge / failure, lack of support on a low beam, preservation of a low surface under a high beam denial of hit by a passing beam, two parallel lines in one distant cell with a difference of 150 cm, a full round-trip path between solutions, late observation and non-recoverability of displaced cells.

## Table 2. Lobart's fence on runner

[Scenario](fence.bench), spot `lobart-fence`. After preparing NPC, one second looks at the fence, the existing keys behind 2 with the rotated exactly on 180°, then five times on 250 ms. TTL  2100 ms rotation, explicit release through 2000 ms: the last key does not expire until the last turn step.  `turned` shot – after 300 ms animation completion.

Comparison support – six close almost vertical hits to a static wob before turning. Distance: The median longitudinal coordinate of these points relative to the current body; minus sign means "back". Error: The maximum difference between the coordinates of the cell center and the initial hit by X/Z, not the estimate by the PNG. **Each image shows all 6/6 points within a single cell.**

| Photo | Time from `front`, with | Fence relative to the body, m | Wall confidence, average | Max. error X/Z, see | Current hits at strongholds |
|---|---:|---:|---:|---:|---:|
| `front` | 0 | +1,785 | 0,997632 | 16,2 | 6 |
| `turned` | 2,300 | −1,666 | 0,962994 | 22,5 | **0** |
| `unseen` | 2,600 | −1,650 | 0,954521 | 24,1 | **0** |
| `back-1` | 2,867 | −1,198 | 0,930419 | 19,0 | **0** |
| `back-2` | 3,133 | **−0,745** | **0,908025** | 18,6 | **0** |
| `stopped` | 3,633 | −0,719 | 0,892103 | 20,3 | **0** |
| `stand-start` | 6,133 | −2,457 | 0,772924 | 18,4 | **0** |
| `aged` | 66,133 | −0,522 | **0,096816** | 23,5 | **0** |

So, when weeping, NPC still "knows" about the fence in **74,5 behind**, with confidence 0,908. Memory is passive: it does not make the decision to stop.

**Honesty:** after turning the test bench adds a new NPC at the rear, at 150 cm back and 175 cm sideways, out of the path of whipping. In the `unseen` image of current **0** hits, the maximum `movable` within a radius of 60 cm from the new body **0**. Its coordinates are available only for test bench preparation and verification, they are not transmitted to `NavigationMemory`.

**60 seconds:** after waving NPC keys moves forward from the fence and releases them. This leaves a margin for native drift on the slope: near the fence in a minute, the pillar began to fall into peripheral rays, which refreshed the memory.  `stand-start` and `aged` are exactly **60 000 playfulms**, no new reference hits are available. Passed 233,902 cm: formula predicts **0,125184** multiplier, measured from an average of six **0,125259** (cells small difference from cell selection when issuing). Confidence is also lower in a minute than immediately after the turn: **0,962994 → 0,096816**. There is no strictly fixed natural measurement here; walking error was not corrected.

**Dahl:** two true vertical hits on **55,902  96,400 m** before the turn remain in the far map after it. Maximum X/Z **119,0  106,9 cm** errors, both smaller than 2 m; wall-surveillance **0,906686**. The shape and name of the object are not guessed by the rays.

## Maps PNG

Up the body, right, right; NPC — triangle. Blue dotted shows **scalp-eye**, including central 120° to 100 m and periphery to 30 m. Brightness – confidence of the channel shown; dark-skinned. White cell contours mark preserved fence hits. When free air and obstacles coincide, the drawing shows an obstacle; all numerical channels are stored separately.

Right after the turn:

![Close memory immediately after the turn](turned-near.png)

![Distant memory immediately after the turn](turned-far.png)

After a minute of neutral keys (`aged`; body movement on the slope is accounted for):

![Near Memory in 60 Seconds](aged-near.png)

![Long-distance memory in 60 seconds](aged-far.png)

## Table 3. The price of memory apart from the eye

RelWithDebInfo, `gothic-body-runner --mode lockstep`, real **238 rays** observations, 10 Hz solutions, eyes: near 10 Hz / far 2 Hz. Pool - Lobart field. For each configuration, one run: 2 with after memory is turned on, another 2 with the meter warm-up and **8 measured**. Update timer includes all updates of your own posture between solutions; issue price - both cards. Receiving rays, searching for a fixture participant and writing JSONL in a timer are not included. Buffers warmed up, pictures outside the measured window.

| The machine | NPC | Decisions | Update, median /p95, μx | View, median /p95, μx | Together, median /p95, μx | One core per all, 10 Hz |
|---|---:|---:|---:|---:|---:|---:|
| Ryzen 3950X | 20 | 1600 | 64,6 / 238,3 | 242,3 / 368,9 | **313,4 / 481,9** | **7,15%** |
| Ryzen 3950X | 50 | 4000 | 64,5 / 228,1 | 232,9 / 354,6 | **306,4 / 458,2** | **16,46%** |
| Mac M1 Pro | 20 | 1600 | 46,3 / 162,3 | 96,4 / 142,6 | **148,4 / 282,2** | **3,51%** |

Median /p95 sum is calculated by sums of each solution, not by adding quantiles. Core Share – at the average price of the sum: 357,466 / 329,293 / 175,557 μs, respectively. The small difference between 20 and 50 pools should not be considered an acceleration from NPC numbers: these are short, individual windows.

Mac: one short run for 20 NPC, immediately in front of it `pgrep -f '^[^ ]*Gothic2Notr -g'` is empty. Every one runner `graphics_device_created`, `window_created`, `audio_device_created` — `false`. All the hard work of Ryzen was under the common `~/gothic-ai/body-simulation.lock`; assembly was divided into packs up to 90 s, the test bench and each pool size took the lock separately.

## Verifications, data and repetition

-  Ryzen collected **Gothic2Notr and gothic-body-runner**, passed **check-navigation-memory**, a full-scale script and both pools of price.
- The final compilation of **Gothic2Notr and gothic-body-runner on Mac** was completed. Full pytest, e2e, LLM and models not launched.
- [Compact measurements](raw/measurements.json) they contain reference points, matched cells, confidences, and aggregates of all three windows. [Log of the contract](raw/contract.txt) — check-out. Collectively less than 50 KB.
- Full images (4 058 631 bytes), all individual timers and logs are left on Ryzen: **`~/gothic-ai/nav-memory/runs/fence-v5/`**, **`~/gothic-ai/nav-memory/runs/perf20-v2/`**, **`~/gothic-ai/nav-memory/runs/perf50-v2/`**. The short Mac run is also copied to **`~/gothic-ai/nav-memory/runs/mac/`**.  Git does not include full images.

[run.sh](run.sh) performs one pack: `build`, `fence`, `perf20`, `perf50` or `mac`. On Ryzen, the source codes are located in `~/gothic-ai/nav-memory/source/`, the build is `build/`, save — `save_slot_1.sav`, game data is common `~/gothic-ai/game`. Every `OUT` must be a new absolute path. With the code 124, the assembly is started with the next pack after the lock is released;  75 code means that the lock is not received.

```sh
TASK="$HOME/gothic-ai/nav-memory"
bash "$TASK/source/reports/navigation/2026-10-16-memory/run.sh" build
OUT="$TASK/runs/fence-repeat" bash "$TASK/source/reports/navigation/2026-10-16-memory/run.sh" fence
OUT="$TASK/runs/perf20-repeat" bash "$TASK/source/reports/navigation/2026-10-16-memory/run.sh" perf20
OUT="$TASK/runs/perf50-repeat" bash "$TASK/source/reports/navigation/2026-10-16-memory/run.sh" perf50
```

For PNG and compact sum, collect local subdirectories `fence/`, `perf20/`, `perf50/`, if you have `mac/`, then:

```sh
uv run --with matplotlib python reports/navigation/2026-10-16-memory/render.py \
  /absolute/path/to/results reports/navigation/2026-10-16-memory/raw
```

[render.py](render.py) checks rotation, six support cells, no current hits, invisible NPC, minute interval and retention of the far mark; four-strong PNG numbered. For a short Mac run, `run.sh mac` requires absolute `BUILD`, `SAVE`, `GOTHIC_DIR`, `OUT`; before launch, he checks himself `pgrep`.

Open: Strictly stationary standing on a slope with neutral keys; selection of constants and the quality of future walking policy. The two-dimensional projection combines heights, and the rotating view is limited by a preserved world window; it's not the complete geometry of the passageway. **Familiar roads and connecting memory to learned politics remain next steps.**
