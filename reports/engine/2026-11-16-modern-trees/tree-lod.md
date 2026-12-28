# Levels of tree detailing

Date: 2026-11-18. The engine supports four rough levels. The fourth level of spruce added to [step 2 of the tree plan](../../../docs/trees-plan.md#plan). The initial experience with three levels is described in sections 3–5. This is the 4 [measure](tree-optimization.md#3-procedures) step and the task 5 [engine-plan](engine-plan.md).

Why: [price-test](tree-cost.md) showed that a spruce in 50 pixels costs as much triangles as a spruce in the full screen. A forest of 1 024 fir trees cost a 17–29 ms frame against 7,4 ms without fir trees, of which 8–12 ms — `GBuffer`. The same sample found where a simplified spruce can not be distinguished from a full: 1/2 - up to 200 pixels height, 1/4 - up to 100, 1/8 - on the top of the top 50.

## Summary

- **Your mesh announces up to four rougher levels.** The engine once per frame selects the level by the height of the object on the main view screen. The subject draws only this level - in the main passage, shadows and screens. In the sample with random levels, spruce A below 50 pixels switched from 5 639 to 1 408 triangles.
- **In the initial measurement with three levels, the price of the forest from 1 024 fir fell by 4,1–6,0 ms of the frame** (RTX 3080, 2560×1440, one-run):

  | Type | was | became |
  |---|---|---|
  | inside | 25,1 | 20,2 |
  | with 30 m | 19,4 | 15,3 |
  |  100 m | 20,2 | 14,8 |
  | with 300 m | 17,5 | 11,5 |
  | passageway | 27,0 | 22,3 |

  `GBuffer` forest without control 100 and 300 m- 2,6 and 2,0 opportunistic 8,8 and 7,0. This is close to the calculation of the sample: 2,6 and 1,6 ms. Radiation rays on the rough level twice cheaper `GI-Lighting` inside and in the aisle: 4,6 → 2,4 ms.
- **Click on the clip.** The 400 pixel threshold (full → 1/2) metering finds: the difference between neighboring frames in the spruce frame is 2,66 vs. 1,8–2,2 in neighboring frames and 2,10 in the same frame without levels. On the eye a couple of frames changes a small picture of the crown, the silhouette of the same. Thresholds 200 and 100 pixels measured from noise does not distinguish, on the frames of the shift is not visible.
- **Tone.** The frame ate at levels 2 and 3 darkened 1,6–1,7 % of the average brightness, at the level 1 - on 0,5 %. The difference between two runs on a full snag — 0,1 %. The density and silhouette of the crown on the eye do not change.
- **Shadow on shift doesn't jump.**
- **Light under the crown from inside the forest** with 1/8 rays is almost the same: average brightness of the frame +1,0 %, lower half +0,7 %. There's no eye difference.
- **The unexpected - shadows.** `VSM-rendering` with levels grew by 0,4–0,7 ms on three types. On the frames without levels, black pages of shadows are visible (pond with 100 m, hill with 300 m), with levels they are not. This is [shadow-blinking](shadow-flicker.md) when the mashlet-page limit "is overflowing:"it was fixed in `main` after these runs. The shadow draws the level of the subject, the pair per spruce is less, and the limit is overflowed less often. The pair counter in these runs is not removed - this is the conclusion on the frames.

## 1. Project

The decisions of the leader and how they are executed.

1. **Announcement.** Recording `meshes/meshes.json` receives an optional field `"levels"`: list to four `{"glb": "<путь>", "px": <число>}` descendingly `px`. The level enters when the object on the main view screen is below the `px` pixels. Recording without a field works as before. The wrong field deviates with the cause in the journal, the mesh loads without levels - all, not just the bad. The infidel is considered:
   - no list, more than four levels, not an object or without `glb`, and `px`;
   - the path is not to `.glb`, absolute or `..`; no file;
   - `px` not a positive number or less than the previous;
   - GLB readless;
   - other material or material without triangles;
   - `COLOR_0` the level is, but the main one is not, or vice versa.

   The last item added over the brief: without it, the level of spruce would swing the rule of the tops without wind markings.
2. **Levels - same materials.** The level is drawn by baskets of the main mix: material, wind, crown light and bilaterality are the same. They are only at the tops, their `COLOR_0` and UV. The height of the tree for wind (`foliageReach`) is taken on the box of the main mesh.
3. **The choice is on the processor, once per frame, according to the main view** (`VisualObjects::preFrameUpdateLevels`).
   - **Height on the screen:** the height of the box of the main mesh × the scale of the object along the axis Y × `0,5·H·|P[1][1]|` / the distance to the middle of the box, as the stroke size in wind attenuation.
   - **hysteresis 10 %.** Level k step in `px[k−1]` and is more detailed in the `1,1·px[k−1]`. Jumping through several rapids goes in one frame.
   - **Level change** — this is a new range of blocklets of the cluster of the subject. It is read by all passages: the main, the walls and the shadows. `visibility_pass.comp` and the VSM code hasn't changed.
   - **Deformed object** (cloth) holds the main smack.
4. **Shift is hard,** non-dissolving.
5. **Rays.** BLAS each mix is built once from the roughest level; his triangles read the alpha test. There is no change in distance in the rays.
6. **Collision, points of impact, shell of the object and fragments** take the main bag: levels are cut off from the packaged bag before building the mold (`PackedMesh::dropLevels`). The footprint of the track heights does not take them into account: the collision levels do not affect.
7. **Disable switch** — `JIVAT_MESH_LEVELS=0` or `[INTERNAL] meshLevels=0`. Off – levels do not load at all, the mesh is drawn and traced as without a field.

**Cut-off takes box of all levels** (`StaticMesh::drawn`): cluster sphere and basket box hold and levels. The cards of simplified spruce are larger and go beyond the box full by tens of centimeters. The box of the mesh (`bbox`) remained the main one.

**Levels only for static visuals** (path `.3DS`/`.MRM`).  MOB models, emitters and fabric field not read.

## 2. What was built

| File | What |
|---|---|
| `Jivat/common/graphics/meshlevels.h` | switch, height on the screen, level selection with hysteresis |
| `Jivat/common/resources_base.cpp` | parsing of the `levels` field in the index of disturbances |
| `Jivat/common/resources.{h,cpp}` | `implLoadMeshLevels`: reading GLB levels, matching materials and `COLOR_0`, the order of mixing as the main |
| `Jivat/common/graphics/mesh/submesh/packedmesh.*` | `addLevel` — level in the same buffers after the interference, `dropLevels` - a mix without levels |
| `Jivat/common/graphics/mesh/submesh/staticmesh.*` | levels, cut-off box `drawn`, BLAS at the roughest level, `rtSlice`, level bars `levelMeshlets` |
| `Jivat/common/graphics/mesh/protomesh.cpp` | shape, shell and points of contact - no levels |
| `Jivat/common/graphics/visualobjects.*` | `preFrameUpdateLevels`, cluster-range, ray-slice |
| `Jivat/common/graphics/drawclusters.cpp`, `drawbuckets.cpp` | sphere cut-off `drawn` |
| `Jivat/common/frameprofile.*` | counter `mesh_level0`…`mesh_level4` |
| `Jivat/common/testbench_camera.cpp` | stand-up `cam fly` |
| `Jivat/tests/mesh_gltf_test.cpp` | `levelCases` |
| `scripts/content/fir_set.py` | `--levels` for `probe` and `forest` |
| `scripts/bench/fir-lod.bench` | camera-flying through four rapids |
| [`tree-lod/run.sh`](tree-lod/run.sh), [`tree-lod/tables.py`](tree-lod/tables.py) | initial bid price of three levels and its table |

**Profile counters** `mesh_level0`…`mesh_level4` counting objects with levels at each level per frame. The item is considered once, according to the first mixing; in the `perf_report.py` report, this is `per_frame`. Nothing is written in the frame. The download writes a line to the journal on the mesh, for example `meshes: "OWN_TREE_FIR_A_4" levels of detail: 22570 triangles under 400 px, 11262 …, 5639 …, 1408 triangles under 50 px`.

**Tests** — `gothic-mesh-gltf-test`, `levelCases`:
- switch - in its test process because it is read once: both `JIVAT_MESH_LEVELS=0` and `[INTERNAL] meshLevels=0` give the main impediment in drawing and in the rays;
- height;
- selecting the level on four thresholds in both directions, including hysteresis 50–55 pixels;
- a field with four levels: the cuts after the mesh, the cluster mellets at each level (`StaticMesh::levelMeshlets`), the rays take the roughest level, the cutoff box is wider, the collision and the shell without the tops of the levels;
- 18 the incorrect fields leave only the main obstacle, including a list of five records with the cause `5 levels, at most 4`.

`scripts/content/test_fir_set.py` checks the field that the generator writes.

**Generator.** `fir_set.py probe|forest … --levels` writes next to each spruce `<VISUAL>_L1…L4.glb` with 400, 200, 100 and 50 pixel thresholds. The builder selects open cards by projections, enlarges them by clusters, paws and tiers and saves the `COLOR_0` of the original cards. `--random-levels` reproduces `thin()` with 1/2, 1/4, 1/8 and 1/32 shares for comparison. Without flags, the collector writes a full spruce. [Methodology and numbers](../../content/2026-11-trees/fir/README.md#levels-of-detail).

**Sets** (outside git, `~/.local/share/gothic-ai/remaster/trees-fir/`):
- **`lod4/fir-probe-4`** — `fir-probe-4` four-level. The basic GLB, the first three levels, the layer, materials and DDS are all aligned with `fir-probe-4-lod` by byte.
- **`fir-probe-4-lod`** — `fir-probe-4` leveled. Basic GLB, layer and materials match bytes to bytes;
- **`tree-lod-1024`** — `tree-cost-1024` leveled `95b3827d…`. The basic GLB and layer are the same. The binary parts of the levels coincide with the firs of the 1/2, 1/4 and 1/8 sets of price samples;
- on Ryzen the forest lies in `~/gothic-ai/tree-lod/content/`.

| Spruce A in the sample `thin()` | Threshold, pix. | Triangles |
|---|---:|---:|
| full-fledged | — | 45 167 |
| level 1 (1/2) | 400 | 22 570 |
| level 2 (1/4) | 200 | 11 262 |
| level 3 (1/8) | 100 | 5 639 |
| level 4 (1/32) | 50 | 1 408 |

**Step 4 of tree plan.** For the new levels A, the same thresholds were obtained 15 052, 5 645,
2 257 and 1 406 triangles. After CI correction, both numerical tolerances are met
on 400, 100 and 50 pixels. The host took the level on 200 pixels as an approximation
with deviation of the lumen 1,05 p. p. and tone −0,65 %. Compared to the random level
lumen deviation decreased from 1,41 p.p., and the number of triangles decreased from 11 262 to 5 645.
[Comparison table](../../content/2026-11-trees/fir/README.md#levels-of-detail).

## Clip of the 2 step

One run of `fir-lod.bench` on Ryzen, 1920×1080, `lod4/fir-probe-4`, `JIVAT_MESH_LEVELS=1`. The camera flies from 25 to 400 m from the middle of the box of spruce A. At the end of the design height is 37,3 pixel.  `~/.local/share/gothic-ai/remaster/trees-fir/lod4/lod-fly.mp4` clip contains 1 440 frames in 48 seconds. In `game.log`, four levels are loaded for all five firs.

Calculation by straight `cam fly` segments and a box of full GLB height 18,474 m. Vertical angle of the camera - 67,5°, frame height - 1080 pixels, the first segment begins with 1,0 with a clip. Human resources indices are counted from scratch at 30 frames / s.

| Transition | Threshold, pix. | Distance, m | Time, with | First frame below the threshold, calculation |
|---|---:|---:|---:|---:|
| 0 → 1 | 400 | 37,32 | 5,327 | 160 |
| 1 → 2 | 200 | 74,65 | 12,885 | 387 |
| 2 → 3 | 100 | 149,30 | 24,967 | 750 |
| 3 → 4 | 50 | 298,59 | 39,385 | 1182 |

Footage lies next to the clip in `frames/`: `frame-0160.png`, `frame-0387.png`, `frame-0750.png`, `frame-1182.png`.

## 3. Video: Fly through three rapids

**Original test bench.** `fir-lod.bench`: Ryzen, 1920×1080, noon, `fir-probe-4-lod` set, two runs - with and without `JIVAT_MESH_LEVELS=0`. The camera flies 30 from the line of sight `fir-wind-fade.bench` from 25 to 187 m to the middle of spruce A, the `cam fly` team without resetting TAA.

**Thresholds.** A spruce with a height of 18,5 m becomes below 400, 200 and 100 pixels in 37, 75 and 149 m. Along the way, the camera is frames of 159, 386 and 749 (5,3, 12,9 and 25,0 s) – path and projection calculation.

**Files.**
- Slug "off | on" 1920×540 — `~/.local/share/gothic-ai/remaster/trees-fir/lod/fir-lod-off-on.mp4`, original clips - in `lod/runs/{off,on}/`.
- List - [`shots/tree-lod-fly.jpg`](shots/tree-lod-fly.jpg): on each doorstep two frames before the shift and two frames after, without levels and with them. The cutout around the spruce, on 200 and 100 pixels increased without smoothing.

**Clicking.** The average difference of neighboring frames in the frame of spruce, from 255:

| Threshold | Shift frame, with levels | Same frame without levels | Neighboring personnel with levels |
|---|---|---|---|
| 400 px., 0 → 1 | 2,66 | 2,10 | 1,82–2,24 |
| 200 px., 1 → 2 | 0,98 | 0,75 | 0,68–1,03 |
| 100 px., 2 → 3 | 2,92 | 2,99 | 0,39–0,65 |

On the frame 749, both clips give the same jump: in front of him in both recorded repeat frame (0,13 difference), it is a recording failure, not a change in level. The difference per frame in the strip of land under spruce on shifts - within the noise of grass and movement: 8,25 vs. 8,55 without levels and 7,8–8,6 near.

**Tone.** Average brightness of the frame spruce, with levels minus without, on clip segments:

| Level y of fir with levels | Footage | Height, pix. | Difference in tone | Average difference between the two runs |
|---|---|---|---|---|
| 0 | 0–158 | 593–401 | −0,1 % | 2,50 |
| 1 | 159–385 | 400–200 | −0,5 % | 3,76 |
| 2 | 386–748 | 200–100 | −1,7 % | 3,94 |
| 3 | 749–959 | 100–80 | −1,6 % | 4,13 |

**What do you see.** Watched a couple of frames at each doorstep in full size and with magnification, the clip in real time did not watch.
- **400 pixel.** There is a click, weak: the meter finds it, a small picture of the crown changes on a couple of frames - the cards are larger, the edge is softer. The silhouette, height and width of the crown are the same.
- **200 and 100 pixels.** I don't see any changes in the footage, the measurement doesn't distinguish it from the noise.
- **Tone.** Crohn at 2–3 levels is darker at 1,6–1,7 % on the frame. It's not visible on the sheet. The light of the silhouette at these levels on the sample price - 11,4–11,6 % against 10,6 % at full, that is, the crown is not less often. Darker, probably the big cards themselves; reason not cleared.
- **Shadow.** Does not jump on any threshold: measuring the strip of land and a couple of frames. The shadow paints the same level as the picture.
- **Dissolution** no need to change these clips. If on 400 pixels click is noticed in a live game, first it is necessary to raise the threshold of the 1 level to 600–800 pixels: on the sample 1/2 is distinguishable only by a nearby.

## 4. Cost

**Test setup.**  1 024 forest (cost 1 007) with levels, `perf-trees.bench`, Ryzen, RTX 3080, 2560×1440, default tracing, `JIVAT_GPU_PASSES=1`. One `gq quiet` application, two runs: `L-off` (`JIVAT_MESH_LEVELS=0`) and `L-on`. Engine – branch on `65a0ef89c`: `main` on `2e99469ef` with steps 1 and 3, yet [shadow-blinking](shadow-flicker.md) (#1557 poured in). Runs are in storage: `/mnt/shared/gothic-ai/tree-lod/runs/tree-lod-20261118T150336Z`.

**Video card time, MS,** levelless; triangles per frame in all passages; eating at 0/1/2/3 (levels along with single spruce A on the hill):

| Type | frame | `GBuffer` | `VSM-rendering` | `GI-Lighting` | three, million | squirrel 0/1/2/3 |
|---|---|---|---|---|---|---|
| inside | 25,08 → 20,24 | 10,46 → 6,96 | 4,63 → 5,07 | 4,57 → 2,42 | 59,2 → 39,3 | 136/244/528/100 |
| 30 m | 19,40 → 15,33 | 9,40 → 4,53 | 4,60 → 5,22 | 0,93 → 0,90 | 57,6 → 34,6 | 3/162/580/263 |
| 100 m | 20,19 → 14,78 | 9,51 → 3,29 | 4,85 → 5,57 | 1,16 → 1,16 | 64,8 → 33,1 | 0/17/431/560 |
| 300 m | 17,48 → 11,49 | 7,91 → 2,90 | 4,89 → 4,33 | 0,53 → 0,42 | 70,4 → 25,5 | 0/0/0/1008 |
| passageway | 26,98 → 22,30 | 9,65 → 7,68 | 5,06 → 5,21 | 4,89 → 2,43 | 43,5 → 34,3 | 120/194/522/172 |

**Forest minus control.** Control without oils - from [price-test](tree-cost.md#video-card-time):  4,90 / 4,88 / 5,15 / 4,80 / 6,93 ms. `GBuffer`  1,16 / 0,85 / 0,69 / 0,94 ms  1–4 (1 series, two circles).

| Type | level-frame | level-frame | `GBuffer` levelless | `GBuffer` leveled | sample-work `GBuffer` |
|---|---|---|---|---|---|
| inside | 20,2 | 15,3 | 9,3 | 5,8 | — |
| 30 m | 14,5 | 10,5 | 8,6 | 3,7 | 3,2 |
| 100 m | 15,0 | 9,6 | 8,8 | 2,6 | 2,6 |
| 300 m | 12,7 | 6,7 | 7,0 | 2,0 | 1,6 |
| passageway | 20,1 | 15,4 | — | — | — |

**Noise.** On the sample price, the spread of two runs of one code - 0,03–1,2 ms on the frame on views with 30–300 m, up to 2,9 ms from the inside;  `GBuffer` — 0,02–0,2 ms. All differences are higher except `GI-Lighting` on species 2–4.

**Common measurement reconciliation.** [The total measurement of 1 steps and 3](tree-optimization.md#the-total-measurement-of-1-steps-and-3) gave 28,60 / 21,25 / 20,56 / 17,19 / 27,59 ms. `L-off` it converges with 100 m, with 300 m and in the aisle. Inside and with 30 m `L-off` cheaper on 3,5 and 1,9 ms – more noise sample. Without levels, the branch code draws the same thing as `main`; the reason for the difference is not cleared, so I consider the winning levels only within this application.

**What does this mean.**
- **Triangles.** `GBuffer` and the triangles fall as the test predicted. With 300 m, everyone ate at 3, and the frame is 11,5 ms below the simplified 1/8 forest from the sample (12,21 ms without 1 steps and 3).
- **Residue with 300 m** — 6,7 ms Forest: 3,7 ms `VSM-rendering` over control (0,64 ms) 2,0 ms `GBuffer`, about 1 ms other passes. Then it lowers its level for shadows and imposter.
- **Rays.** `GI-Lighting` from the inside and in the aisle fell to 2,2–2,5 ms: the probes trace the spruce 1/8 instead of the full. With 30–300 m, the difference is within 0,1 ms: there the probe rays reach the forest almost not.
- **Shadows.** `VSM-rendering` grew at 0,44–0,72 ms on 1–3 species and fell at 0,56 ms with 300 m. The shadow draws the same level as the picture, so the pair "meshlet – page" on spruce is less.  [`shots/tree-lod-views.jpg`](shots/tree-lod-views.jpg) sheet: without levels with 100 m, the pond under the fir trees of the original is covered with black shadow, with 300 m the hill with single spruce is dark, with a rectangular edge of the page; level-lighted. This is [shadow-blinking](shadow-flicker.md) when the pair limit is overflowing: alien pairs of the past frame flooded the pages.  `main` fixed it after these runs, pairs above the limit are now just not drawn. With levels, the shadow draws the level of the subject, the pair per spruce is less, the limit is overflowed less often, and more pages are drawn - hence, probably, the growth `VSM-rendering`. The pair counter (`JIVAT_VSM_STATS=1`) in these runs is not removed, so this is the output of one frame in view, not the measurement. The price of shadows with levels must be removed again on `main` with repair.

## 5. Rays and light under the crown

 `inside` frame from price runs - [`shots/tree-lod-views.jpg`](shots/tree-lod-views.jpg), top row. Inside the 64 block, spruces stand at 0–3 levels, in the rays - the 3 (1/8) level in all. Average brightness of the frame with +1,0 %, lower half levels +0,7 %; average difference of 1,46 frames from 255. The light under the crown and on the trunks is the same.  1/8 cards cover the same area as the full crown: the lumen of the silhouette on the sample - 11,4 % vs 10,6 %. So the probes see almost the same canopy. One frame per variant: the difference in 1 % from wind and TAA cannot be separated.

## 6. Limitations

- **One-way runs.** Clip - one per option, price - one run, according to the rule measurements "on the budget". Noise and control taken from price sample.
- ** VSM pair counter not removed.** The price of shadows with levels remains unknown until the blinking is repaired (`tree-shadow-flicker`).
- **The video in real time is not viewed.** Conclusion about clicking - by pairs of frames and measuring the difference in frames. The slug is lying down for viewing.
- **Thresholds are designed for 1080p and 1440p.** At a lower resolution, the same pixels come closer: it is embedded in pixels, not meters.
- **Levels - test bench `thin()`.** Their kind was not selected or accepted.  2–3 levels are 1,6–1,7 % darker.
- **Your level for shadows, dissolution, cut-off by size, division of the tree into parts and imposter** — tasks. Now the shadow paints the same level as the main passageway; the rougher shadow level is recorded in [debt #1556](https://github.com/kaifaty/GothicAI/issues/1556) and remains open.
- **Mac flat-out.** Without the mesh shaders, the subject is drawn by the same cluster, the level selection is the same; price.
- **Collision and fragmentation** — main nuisance as before. The rays always see the grossest level: the GI probes and the sun's ray shadow where it's turned on.

## How to reproduce

The 2 step clip uses DDS from the `fir-probe-4/materials/trees_fir`. In the texture directory, you need `textures.json` with the contents of the `textures` field from `fir-probe-4/fir-probe.json`.

```sh
S=~/.local/share/gothic-ai/remaster/trees-fir
uv run --offline --no-project --with numpy --with pillow --with scipy python \
  scripts/content/fir_set.py probe lod4/fir-probe-4 --textures "$S/lod4/textures" --from working-28 --levels
WORLD=NEWWORLD.ZEN JIVAT_CONTENT="$S/lod4/fir-probe-4" JIVAT_MESH_LEVELS=1 \
  TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen scripts/bench.sh fir-lod "$S/lod4"
```

The initial runs of the three levels use the assembler version and the test bench from `c4afcb1dc`.

```sh
U="uv run --no-project --with numpy --with pillow --with scipy python"
T=~/.local/share/gothic-ai/remaster/trees-fir/fir-probe-4/materials/trees_fir
# textures.json near DDS need probe: its copy lies in fir-probe-4/fir-probe.jsonfield textures
$U scripts/content/fir_set.py probe fir-probe-4-lod --textures <папка DDS и textures.json> --from working-28 --levels
$U scripts/content/fir_set.py forest tree-lod-1024 --textures $T --from working-34 --count 1024 --levels \
  --base ~/.cache/gothic-ai/base/95b3827d5c2d6e588b2398018d7a749cfd242df8eebf76a2c8c455f9113c03d2
S=~/.local/share/gothic-ai/remaster/trees-fir
JIVAT_CONTENT=$S/fir-probe-4-lod JIVAT_MESH_LEVELS=0 TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen \
  scripts/bench.sh fir-lod $S/lod/runs/off
JIVAT_CONTENT=$S/fir-probe-4-lod TEMPEST_WINDOW_SIZE=1920x1080 BENCH_HOST=ryzen scripts/bench.sh fir-lod $S/lod/runs/on
reports/engine/2026-11-16-modern-trees/tree-lod/run.sh $S/lod/price      # одна тихая заявка, два прогона
python3 reports/engine/2026-11-16-modern-trees/tree-lod/tables.py $S/lod/price
```
