#  `WorldView` Boundaries in Streaming and Sky and Fog Height (2026-11-09)

## Goal

S #581 (`c079e8389`, 2026-10-31) streaming branch `World::World` built `WorldView` from `worldMesh.bbox`.
The compiled world mix has a zero box (`worlds/NEWWORLD/sectors.json`, comment in the article
`worlddata.cpp` check-up `isIndoor`). A whole path (`JIVAT_STREAMING=0`before #581 always)
takes a `PackedMesh(PK_VisualLnd)` box on top of the landscape. We need to bring back the streaming paths
it is a sign of the changes in the sky and the fog.

## Who reads the box

- `SceneGlobals::setWorld` → `plPosY = камера_y/100 + (−min.y)/100`, clamped in 0…1000 m: height
  observer over the "surface of the planet" of the atmosphere. It's read:
  - `shader/sky/sky_view_lut.frag`, `sky_view_clouds_lut.frag`, `sky.frag` — sky-light clouds;
  - `shader/sky/fog_view_lut.comp` — LUT fog smoke (over the ground);
  - `shader/virtual_shadow/vsm_fog_trace.comp` — smog shadowy VSM;
  - `sky_pathtrace.frag` — tracing standard, not in the frame.
- `testbench_item_hulls.cpp` — `below_world` lower-end `min.y`.
- `VisualObjects` it accepts the box but does not use it.

## How much does the 230 m change

Atmosphere in `sky_common.glsl`: Rayleigh's density `exp(−h/8 км)`, Mi `exp(−h/1,2 км)`. The fog
(`fog_view_lut.comp`, `vsm_fog_trace.comp`) sliding along the beam ×50
(`viewDistanceScale`), so the 300 m to the horizon in the frame is the 15 km of the atmosphere. Full-beam altitude
it shifts by the same quantity Δh, so the density is multiplied by a constant multiplier everywhere:

| | Δh = +229,7 m (relative repair main) |
|---|---|
| Mi (white haze, halo by the sun) | × 0,826,  17 % less |
| Rayleigh (blue gave) | × 0,972,  3 % less |

The sun shines through a slightly thinner layer (`transmittanceSun` at the same height): at sunset
slightly less red. Waiting: with repair, the distance is a little more transparent and blue, the halo of the low sun is weaker,
sky on the horizon is a little clearer; it's a return to the view 2026-10-31.

## Method and acceptance

 [`sky-height-shots.bench`](sky-height-shots.bench) scenario: four points of `streaming-shots` (market,
harbour, forest, lighthouse view of the city) in 12:00 and 20:00 (sun ~18°), `deterministic on`. Three runs on
Ryzen  `now` — main with streaming load, `fix` – streaming loading branch, `ref` – branch with streaming loading
`JIVAT_STREAMING=0` (whole-way). Sheets and the difference — [`pairs.py`](pairs.py).

Acceptance: in `World bounds` magazine, the streaming box matches the one-piece; `fix` is consistent with `ref`
noise-proof;  `now | fix` is received by the user on the sheets.

## Outcome

**Box.** NEWWORLD, Ryzen; lines of branch - from `World bounds` magazine, main line in the journal is not:

| path | min, cm | max, cm |
|---|---|---|
| main, stream-loading | 0; 0; 0 (`worldMesh.bbox` = `bbox` in `sectors.json`) | 0; 0; 0 |
| branch, streaming | −55 912,5; −22 965,9; −82 036,1 | 99 558,8; 17 599,2; 88 573,0 |
| branch, `JIVAT_STREAMING=0` | −55 912,5; −22 965,9; −82 036,1 | 99 558,8; 17 599,2; 88 573,0 |
| root BSP | −55 912,5; −22 965,9; −82 036,1 | 99 558,8; 17 599,2; 88 573,0 |

**Footage.** Three runs in a row on one host (`now` — main `51bcf5bc5` plus texture waiting adjustments below,
otherwise, the test bench does not reach the staff). Difference with the `ref` standard, from 255:

| frame | `now` mean | `now` > 8/255, % | `fix` mean | `fix` maximum |
|---|---|---|---|---|
| market 12:00 | 0,73 | 1,2 | 0,00 | 4 |
| market 20:00 | 0,68 | 1,3 | 0,00 | 8 |
| harbor 12:00 | 0,67 | 1,1 | 0,00 | 7 |
| harbor 20:00 | 0,66 | 1,3 | 0,00 | 5 |
| forest 12:00 | 0,30 | 0,0 | 0,00 | 1 |
| forest 20:00 | 0,28 | 0,0 | 0,00 | 3 |
| lighthouse 12:00 | 2,31 | 4,6 | 0,05 | 32 |
| lighthouse 20:00 | 2,87 | 7,0 | 0,12 | 27 |

`fix` consistent; rare differences in the view from the lighthouse - distant pieces. What you see with your eye
transition `now` → `fix`:
- the distance is darker on 1–3 from 255 (in 20:00 R −1,8, G −1,3, B −0,8 average:)less
  warm-haze town;
- the clouds are slightly closer and larger: the cloud layer is considered from the height of the observer, and it has grown by 230 m;
- horizon about 1–2 pixel below (light line on difference);
- near (market, harbor, forest) the frame is darker on 0,2–0,4 from 255 – you can not distinguish by eye.

Footage, `now | fix | ref` sheets and magazines - `/mnt/shared/gothic-ai/world-view-bounds/2026-11-09/` on Ryzen.

**Stand on the way.** On Ryzen deterministic `streaming wait` I didn't wait for the readyness mainneither
branch: chunks and vob's are ready, and `texturesReady()` at `benchTexturesSettle` waited for an empty LRU-queue of downgrade
(`demotion_lru=14`). It is disassembled only at memory pressure above the target textures, so below the target it is not
idle.  LRU hinders readiness only above target; timeout is now printing what you were waiting for.

**`item-hulls`.** `ITEM_HULLS=1`, main and branch: 6/6 surfaces `pass`, `below_world` 0 in both. Stand supports
higher y=0So the zero box didn't hurt him; editing doesn't change it.
