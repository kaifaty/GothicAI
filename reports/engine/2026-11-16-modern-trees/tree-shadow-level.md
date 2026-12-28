# Tree level for shadows

Step 1 [plan](../../../docs/trees-plan.md), debt [#1556](https://github.com/kaifaty/GothicAI/issues/1556).

## Discussion

In solar VSM, the page first gets a candidate for the entire cluster. The current `vsm_cull_meshlets.comp` tests the spheres of individual meslets against the rectangle of the sun or the face of the lamp. On `near-30` with 1 024 full firs, this selection reduced demand from 2,68–2,78 to 1,61–1,63 million from the inside of the forest, 3,2–3,6 to 1,13–1,16 million. The limit is 524 288. The enlargement of pages into three mepes gave 1,05 million before the selection. Even one page per full spruce needs about 741 thousand pairs. [Measurements and selection device](shadow-flicker.md#second-round).

Compared two rules by one archival depth of each species `perf-trees.bench` (Ryzen, `tree-hidden/runs/probe`, `tree-hidden-1`…`tree-hidden-5`). For the first rule, the next GLB was taken after the image level, with the latter being limited GLB. For the second, the thresholds 2 400, 1 400, 800 and 400 px at normalization of frame height to 1080. The archive set contains 1 007 fir trees in the forest and one separate one. In fir A, L0…L4 levels contain 882, 440, 220, 111 and 26 mellets. The GLB analysis and reprojection of depth into pages of solar VSM give the following tree score. The arrow leads from whole clusters to selection by spheres of meslets.

| Type | Picture level | Coarse step | Separate scale |
|---|---:|---:|---:|
| `inside` | 5 177 238 → 251 817 | 2 585 997 → 151 420 | 917 439 → 86 411 |
| `near-30` | 340 345 → 153 630 | 135 086 → 61 389 | 53 560 → 26 965 |
| `far-100` | 351 909 → 111 179 | 157 181 → 48 547 | 50 336 → 18 955 |
| `far-300` | 42 451 → 32 362 | 40 326 → 30 723 | 40 326 → 30 723 |
| `pass` | 2 128 864 → 111 616 | 1 063 260 → 67 644 | 429 158 → 42 458 |

The calculation thins the initial depth of 2560×1440 after transfer to 1920×1080, builds sun pages at noon, collects 2×2 records and stripes up to eight pages, then checks the depth of receivers and spheres. This is a page partitioning model where there is a risk of overflow inside the forest. Lamps, fog and other objects are included only in the counter of a live run. For an independent scale, selection takes from 23,8 to 90,6 % pairs, and inside the forest is needed to meet the limit. [Archive of the initial run](tree-hidden.md). Local out-of-town git: `~/.local/share/gothic-ai/bench-runs/tree-shadow-level/offline-replay/project.py`.

In the first version, an independent scale was chosen. At spruce A with a height of 18,47 m with a vertical field of view 67,5°, it gave L1–L2 s 5–10 m from the barrel, that is, from 9–12 m to the center of the box. The presenter returned GLB images for height from 800 px  1080p. For spruce A, it's about 18,7 m to the center of the box, so under the spruce now the shadow is taken from the L0. There is an independent scale. On this spruce, the shadow takes L3, and below 400 px, about 37,3 m, goes to the threshold L4. When returning to L3, the previous 10 % markup to the threshold is applied, with missing levels, the selection ends at the last level GLB.

The same archival depths are measured by 169 825, 26 965, 18 955, 30 723 and 85 879 solar fir pairs after being selected by spheres for `inside`, `near-30`, `far-100`, `far-300` and `pass`. Inside the forest is 169 825 pairs vs 251 817 at GLB images for all oils. The calculation outside git is in `~/.local/share/gothic-ai/bench-runs/tree-shadow-level/offline-replay/project-hybrid.py`.

V Horizon Zero Dawn at Guerrilla two separate meds for the near cascades, with alpha test and animation in the near and without them in the following. Our L4 already reduces the number of triangles from 45 167 to about 1 408.  L4 cards only retain the gaps with the alpha test. An additional solid interference would require author geometry and a separate check of the silhouette. First check the stock with available L4 and selection by page. [Slides Guerrilla, GDC 2018](https://media.gdcvault.com/gdc2018/presentations/gilbert_sanders_between_tech_and.pdf).

Geometry visibility assessment. The camera contacts add small shadows within their screen beam. Grass gives the sun beam up to 30 cm with attenuation at 6–9 m, lamps - beam up to 20 cm. The shadow of the crown outside the screen is still dependent on VSM. At 30 and 100 m, the spruce occupies approximately 498 and 149 px, a part size 5 cm - about 1,35 and 0,40 px. Large lumens can give a difference with 100 m, so check these distances and frame under the spruce. Wind attenuation operates at the previous thresholds. [Contact shadows and distance estimates](tree-optimization.md#shadows).

## What was built

`VisualObjects::preFrameUpdateLevels` counts two steps at one distance. When moving away from the tree, the shadow passes from the GLB image to its level below the 800 px height in terms of the height of the image 1080p. When approaching, the shadow returns to the GLB of the 880 px image, so a small movement of the camera at the doorstep does not change the level of each frame. In shadow passages, the cluster takes a separate range of GLB when it differs from the range of the picture. Selection in `vsm_cull_meshlets.comp` checks the projection of the sphere shell on the rectangle of the sun recording, and the lamp - the intersection with the face and range of the source. The sphere takes into account the scale, the supply of wind and the wave of material. When switched off via `JIVAT_SHADOW_LEVELS=0` or `[INTERNAL] shadowLevels=0`, the shadow takes GLB images, including the latest GLB imposter.  `shadow levels auto|off|on|full` changes only shadow selection, `full` chooses to be a test bench L0.

A separate range and command number increase the size of the cluster's total record from 32 to 48 bytes. The price in the aisles of visibility will show the general measurement. [Duty #1598](https://github.com/kaifaty/GothicAI/issues/1598).

## Acceptance

- Comparison of `meshletCount`, `demand` and `whole clusters` at the usual VSM limit on all five species `perf-trees.bench`. `demand` should fit in with background objects, and the difference with `whole clusters` will show the contribution of selection by page.
- Take pairs of full shadow level and level on your scale with one camera position, time and state of the picture under the spruce, from the edge on 30 and 100 m and at night by the fire. Numerical Difference and Paths are Noticed. The images are viewed by the host and the user.
- In the review circle, two launches Ryzen. The meter is at the state limit and the state wind, shooting uses an increased limit for full forest and a fixed crown. Price in milliseconds takes a total run.

For both scenarios, a `tree-impostor` set with L1–L4 and an imposter is taken. The `ryzen:~/gothic-ai/tree-shadow-level/content` copy removes a single spruce outside the grid and adds 17 of missing fir trees on the ground within 1–6,5 m of the missed nodes. Total 1 024 of different positions, 1 007 of them coincide with the original forest. The copy of the set and the output of the test bench are stored outside git. Both scenarios use `WORLD=NEWWORLD.ZEN`, `TEMPEST_WINDOW_SIZE=1920x1080`, `BENCH_HOST=ryzen`, `JIVAT_VSM_STATS=1` and the dial-in path `JIVAT_CONTENT`.

- `JIVAT_BENCH_REALTIME=1 scripts/bench.sh tree-shadow-level-pairs <абсолютный путь вывода>` repeats four standing views and runs from `perf-trees.bench` at the usual limit. In the journal, the sample boundaries are marked `shadow-pairs <вид> on begin|end`. In standing species, game time is stopped for sampling time.
- `JIVAT_VSM_PAIRS=4194304 JIVAT_FOLIAGE=light JIVAT_TAA=0 JIVAT_UPSCALE=off JIVAT_SSAO_HISTORY=0 JIVAT_EYE=0 JIVAT_GI=0 scripts/bench.sh tree-shadow-level <абсолютный путь вывода>` takes `full|on` on four cameras. Increased limit needed for full GLB forest. `FOLIAGE=light` leaves the crown light and turns off the deformation from the wind. Temporary smoothing and accumulation of SSAO, adaptation of exposure and GI. Before each frame, the test bench writes a game tick and time of day. Under the spruce, the test bench also retains the depth and matrix of the frame and repeats the full level for control.

### Pair counter before revue

Ryzen, RTX 3080, 1920×1080, 1 024 ate, limit 524 288. Each line contains a sample with the maximum demand in each mode. The number of entire clusters is taken from the same line as `meshletCount` for the new level.

| Type | Former shadow, demand | The old shadow, `meshletCount` | A new level, whole clusters | New level, demand and `meshletCount` |
|---|---:|---:|---:|---:|
| `inside` | 673 309 | 462 277 | 379 814 | 113 108 |
| `near-30` | 401 064 | 401 064 | 109 850 | 73 983 |
| `far-100` | 183 776 | 183 776 | 68 063 | 37 661 |
| `far-300` | 60 325 | 60 325 | 84 130 | 59 640 |
| `pass` | 419 094 | 419 094 | 350 243 | 81 911 |

The old shadow has three overflows on `inside`. With the new shadow in all 10 samples, the demand is completely drawn, `OVERFLOW`, `LOST` and `spilled` are zero.  113 108 maximum pair occupies 21,6 % limit. Inside the forest, spherical selection removed 70,2 % of pairs of the selected level, on a run — 76,6 %. This run is enough of the available GLB with alpha test. Log and script are saved in `ryzen:/mnt/shared/gothic-ai/tree-shadow-level/counters/`. The launch took 252 s

### Counter with near GLB images

This data is taken before the addition of near hysteresis. In an independent review, both directions of transition are checked in `levelCases`.

After the review, the same forest from 1 024 fir trees was tested on all five species at the 524 288 limit, with a state wind. The table shows the maximum demand and number of pairs of entire clusters from the same sample.

| Type | Entire clusters | Demand and `meshletCount` |
|---|---:|---:|
| `inside` | 824 530 | 205 401 |
| `near-30` | 103 586 | 68 805 |
| `far-100` | 69 151 | 39 407 |
| `far-300` | 86 116 | 59 816 |
| `pass` | 527 144 | 129 544 |

In all 11 samples, the demand is drawn entirely. `OVERFLOW`, `LOST` and `spilled` is zero. Maximum occupies 39,2 % limit, 318 887 pairs reserve. Without the selection of the spheres `inside` and `pass` would have gone beyond the limit. One launch, 174 s, code 0. Log and script in `ryzen:/mnt/shared/gothic-ai/tree-shadow-level/review-counters/`.

### Paired footage before the revue

The first shot ended with 1 code through 151 s, before the first shot PNG. In `deterministic on` mode, the first `streaming wait` held texture mips to the frame, and the next wait before the same frame stopped at five delayed meep drops. Log is in `ryzen:/mnt/shared/gothic-ai/tree-shadow-level/frames/game.log`. In the script, one loading wait was left immediately before each frame.

Consistent repeat on Ryzen took 159 with and ended with the code 0. Eight shot PNG 1920×1080. Sources and journals are in `ryzen:/mnt/shared/gothic-ai/tree-shadow-level/frames-retry/`. The 3840×1080 sluices lie in `~/.local/share/gothic-ai/bench-runs/tree-shadow-level/frames-retry/pairs/`. In each glue on the left is a full GLB shadow, on the right a separate level. For each pair, one fixed camera and a stopped clock of world are used. All eight frames passed `streaming_ready`.

The difference in brightness Rec.709 in the 0–255 scale is calculated for all pixels of the frame. The average difference with the sign is considered as "separate – complete", the average absolute and the fraction of pixels ≥ 2 show the change in value. The presenter discovered the shift of the foreground paws in the near pair. The 10,801 value is retained as a result of previous mixed signal shooting.

| Type | Plug file | Average difference | Average absolute | Pixels with difference ≥ 2 |
|---|---|---:|---:|---:|
| Under the spruce, 6 m | `under-6m-full-on.png` | −3,064 | 10,801 | 29,789 % |
| Apex, 30 m | `near-30-full-on.png` | −0,149 | 0,193 | 2,743 % |
| Apex, 100 m | `far-100-full-on.png` | −0,005 | 0,212 | 2,711 % |
| Night by the fire | `lamp-night-full-on.png` | −0,016 | 0,031 | 0,340 % |

In all 13 samples, the demand is drawn at the limit 4 194 304. On the view of the fire painted 22 388–23 628 pairs of lamps complete GLB and 9 379–9 556 with separate level. This is the total lamp count from the next frame. The originals are called `<вид>-full.png` and `<вид>-on.png`, where `<вид>` is the name of the gluing without the suffix `-full-on.png`.

### Coupled footage

Shooting after the review took 159 with and ended with the code 0.  1920×1080 source, buffers and journal are in `ryzen:/mnt/shared/gothic-ai/tree-shadow-level/review-frames/`. The 3840×1080 sluices lie in `~/.local/share/gothic-ai/bench-runs/tree-shadow-level/review-frames/pairs/`. On the left, full GLB shadow, on the right, new rule. The game tick and the time of day coincided within all four pairs. Download confirmed for all nine frames, including check replay.

| Type | Plug file | The average absolute difference in brightness from 255 | Pixels with a difference in brightness ≥ 2 |
|---|---|---:|---:|
| Under the spruce, 6 m | `under-6m-full-on.png` | 0,000267 | 0,00333 % |
| Apex, 30 m | `near-30-full-on.png` | 0,187201 | 2,75039 % |
| Apex, 100 m | `far-100-full-on.png` | 0,122752 | 1,65852 % |
| Night by the fire | `lamp-night-full-on.png` | 0 | 0 % |

All three frames under spruce matched the camera matrix, depth and ID geometry in all 2 073 600 pixels. The pair "full GLB | new rule" differs 211 RGB pixels. In a complete GLB repeat, one channel of one pixel is different from the 1 channel 255. This pixel is included in the 211 differences of the base pair. The reference source is called `under-6m-full-repeat.png`.

All 12 samples of VSM were within the higher limit. At night, the 19 faces of the lamps and 8 249 pairs of lamps with full GLB, 19 faces and 7 999 pairs with new rule. These are summaries of the species. RGB two night shots matched in all pixels.
