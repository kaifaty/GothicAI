# Stepping 1b: vectors of movement of objects (10.11.2026)

Stepping 1b [schedule](../../../docs/graphics-plan.md)ok [design](README.md). The user took the view of the clips "without vectors | with vectors" 10.11.2026; from that day on, the vectors are turned on by default.

## Work completed

- **Past copy of object buffer** (`common/graphics/instancestorage.*`, `shader/patch_copy.comp`).  `instanceMem` has a second buffer, a condition after the last frame. Each `commit` frame of N runs in three steps:
  1. Before patching, blocks modified in N or N−1copied `cur → prev`.
  2. The patch, as before.
  3. After patching, blocks highlighted in the N frame are also copied by `cur → prev`: the new Id has a past equal to the present.

  As the buffer grows, both are created from a CPU copy. Lists of ranges go by headings in the patch buffer of the same frame. No copies are needed by other buffers (`clustersMem`, `bucketsMem`). The rule checks `gothic-instance-storage-contract`: two page models using the scheduler code, eight scripts and random run on 400 frames.
- **The last peak** (`shader/materials/vertex_process.glsl`, `materials_common.glsl`, `main.vert`). Top versions of the passage of the G buffer are their own: `main_obj_g`, `main_ani_g`, `main_mph_g` and their `_orm`. Normal `main_obj`/`ani`/`mph` they divide the passages of light, multiplication, and ghosts, and they do not count the past peak.
  - The shift of the vertex per frame is taken from the past buffer (`L_InstancePrev`) by current pointers: bones, matrix (wind, physics), descriptions of morphs, tissue vertexes.
  - Displacement is considered the difference of the inputs, not the two world positions: `(prev.mat − mat)·local′ + mat·(local′ − local)`. The stationary has it exactly 0.
  - The path of the mesh shaders (bypassing the AMD), slot and bindless.
- **Remainder in G buffer** (`shader/materials/main.frag`, `Renderer::drawGBuffer`). Fourth attachment `gbufMotion` RG16F, cleanup zero. The remainder to the camera vector is written in texture coordinates, from the current position to the past, according to the formula of the design under one denominator. Landscape and particles write 0. RG16F in Tempest, only Metal;  Vulkan and DX12 added (`lib/VENDORED.md`).
- **Camera** (`Renderer::camHistory`, `Taa::motionCamera`). One pair of "this frame is past" without bias in TAA, SSAO history and vectors. Slice and jump her tear. The scene gets `reprojectClip` and `viewProjectPrev` with this frame's jitter; on the cut - single and current camera. Vectors are only in the main species.
- **Consumers.**  TAA (`taa_resolve.frag`, both builds) adds the remainder to the nearest pixel depth of the 3×3 window, where the camera vector is already taken.  SSAO (`ssao.comp`) history adds it to the point of depth from which the texel traces.  MetalFX Temporal (`motion_camera.frag`) input adds it to the camera vector. Trimming, weights, depth test and ±0,1 clamping did not change.
- **Debugging view.** `JIVAT_MOTION_VIEW=1` it shows vectors instead of frames: tone is direction, brightness is length, black is exactly 0. `JIVAT_MOTION_VIEW_PX` sets the length of the total brightness (2 px/frame).
- **Tests.** `gothic-taa-test`: the remaining balance against the direct projection of the `p` and `p+d` point by the previous camera - 270 cases, the worst 0,0002 px;  `d = 0` is exactly 0; jitter doesn't get left over (0,00002 px); on the cut the remainder - the proper movement of the point.

## How to disable

By default, enabled. Turn off `-mv 0` or `[INTERNAL] motionVectors=0`; `JIVAT_MOTION_VECTORS=0|1` more important than both. In the log line `render: motion vectors = 0|1`.  `-mv 0` has an attachment and it is cleaned, but it is zero, and all three consumers read exactly what they used to.

## Sign and direction

The residue is considered in the same clip system as the camera vector for each consumer TAA and MetalFX build NDC from `gl_FragCoord` as `uv·2 − 1`, SSAO is also from a pixel depth and everywhere the vector "is the past minus the current one."·0,5. The remainder is also "past minus current" · 0,5 in the same NDC. In SSAO, it goes to NDC multiplied by 2.

Image check: clip a collected with a reverse sign in the TAA (resolution temporary build). With a correct sign, the face and hand of the hero are clear, with the opposite - double ([crop](shots/crops/a-walk-f60-sign.png), frame 60, ×2).  2's step also checked the magnitude: Lothar's walking 5 px residue, a shift between neighboring frames 4–5 px.

## Checks

- **`-mv 0` frameless** (Ryzen, `streaming-shots`, deterministic frame, pairs according to the rule of the test bench). Against the parent of this task (`82cb98400`, three runs), three new runs give pairs with 0 altered pixels in the market, in the harbor and in the forest; the harbor coincided in the third new run, the first two laid down in the second state of the point, which is also the case with one binary. The island is not repeated in one binary: seven runs gave seven different pictures, ≈5000 px, up to 5 levels. Step by step 2? `-mv 0` against `9858722b9`market 0harbour 0forest 1 px.
- **`-mv 1` motionless** (`motion-vectors.bench`, room, creatures hidden, camera moving)  `-mv 0` 1 px (1 level) in the corner frame  24 px (up to 4 levels) in the shift frame; two `-mv 0` runs between each other — 0. The remainder in these frames is exactly 0 (Mac and Ryzen, scale 0,01 px). It's the noise of the test bench, not the vectors. Debugging view recorded by the clip after the last second of waiting and both camera movements (95 frames), black in each frame: the remainder is zero all the time. Repeated runs of the same mode diverge in the same way: two runs of `-mv 1` between each other and the new `-mv 0` against the previous one - on the 1–2 level; the first pair of `-mv 0` was a coincidence.
- **Mac,  `mv-still-move` frame after editing the denominator:** 0 non-zero pixels on 0,01 px scale – measured maximum exactly 0.
- **Vectors in place** (step 2ah Ryzen 1080p): Lothar's moving median (4,85; −1,37) px, shifting −4 / +1 px; runaway hero median |6,9| px; motionless — 0.
- **Trail and clarity** (`metrics.py`, video clips Ryzen 1920×1080, video footage; plume band – pixels where the figure was 6 frames back and now through 6 frames background;  20 level):

| clip | What | without TAA | TAA, `-mv 0` | TAA, `-mv 1` |
|---|---|---|---|---|
| a, the hero is coming, the camera is standing (107 frames) | plume: middle \|TAA - without TAA\| striped | — | 5,45 | 5,13 |
| | the same is true for fixed pixels (price of the same TAA) | — | 2,38 | 2,38 |
| | figure clarity (medium gradient module) | 9,46 | 8,13 (0,86) | 8,17 (0,86) |
| b, hero runs, camera follows (135 frames) | legibility | 6,06 | 5,74 (0,95) | 5,88 (0,97) |

  The plume with vectors falls by 6 % (above the level of fixed pixels - by 10 %). The clarity of the walking figure is the same: it is cut by resampling history and cropping, not by vectors. The eye difference is visible more than in numbers: without vectors, the figure has a translucent torso and a blurred face and hand, the running hero has a wall through his back, the bandit has a blade disappearing ([crops](#clips)).

- **SSAO** (" AO"only view, temporary sample, clip a, three frames). Differences only on the coming hero: 1300–2900 px is greater than 8 levels. With AO vectors on the body smoother, without them on the body block noise of discarded history. There is no dark trail on the ground behind the hero in any version ([crop](shots/crops/ssao-walk.png), [second](shots/crops/ssao-walk-2.png)).
- **MetalFX Temporal** (Mac, `JIVAT_UPSCALE=temporal`, bench 50 %). It works with `-mv 0` and `-mv 1`. Lothar walking without vectors is blurred, the sword is not visible; vector-shaped ([crop](shots/crops/metalfx-npc.png)).
- **Vulkan validation** (2 step, Ryzen, synchronization check: no messages)are sent to copies of history, past buffer and its reading in the G buffer. RAW tethered #4 (67–91 for running) and one error layout of the image is `9858722b9`.
- **Tests:** `gothic-taa-test`, `gothic-instance-storage-contract`, `scripts/check.py run` — pass.

## Clips

Ryzen, Vulkan, 1920×1080, one `scripts/bench/motion-vectors-clips.bench` scenario with `JIVAT_MOTION_VECTORS=0` and `=1` (and `JIVAT_TAA=0` for measurement). Sluices "without | vectors with vectors":

- `.bench/mv-clips-joined/` working tree: `mv-a-walk.mp4`, `mv-b-run.mp4`, `mv-c-fight.mp4`, `mv-d-banner.mp4`, `mv-d-tree.mp4`, `mv-e-market.mp4` (3840×1080, left without vectors, right with vectors);
- source clips and sheets on 16 frames - `.bench/mv-clips-mv0/`, `.bench/mv-clips-mv1/`, without TAA — `.bench/mv-clips-taa0/` (in it the video e was still standing after d and shot incorrectly: the camera remained on the road; only a is required for measurement and b).

Single frame crops (×2, next door:) `reports/render-features/2026-11-10-motion-vectors/shots/crops/` (not in git): `a-walk-f60.png`, `b-run-f60.png`, `c-fight-f34.png`, sign — `a-walk-f60-sign.png`, SSAO — `ssao-walk.png`, `ssao-walk-2.png`, MetalFX — `metalfx-npc.png`. Frame debugging - `shots/ryzen-view/`, `shots/ryzen-view-16px/`, normal — `shots/ryzen-normal/`.

## Cost

GPU frames and passages, MS. `perf.sh market forest interior`  `JIVAT_GPU_PASSES=1`, two repeats in a row on the same machine.

**Ryzen**, RTX 3080, Vulkan, 1920×1080, smacklets:

| | market | forest | interior |
|---|---|---|---|
| frame: `9858722b9` / `-mv 0` / `-mv 1` | 2,460 / 2,493 / 2,506 | 2,309 / 2,329 / 2,352 | 2,416 / 2,433 / 2,476 |
| G-buffer | 0,093 / 0,116 / 0,120 | 0,164 / 0,200 / 0,202 | 0,074 / 0,108 / 0,109 |
| TAA | 0,121 / 0,120 / 0,123 | 0,123 / 0,122 / 0,124 | 0,100 / 0,105 / 0,107 |
| SSAO (blurlessly) | 0,082 / 0,081 / 0,084 | 0,080 / 0,081 / 0,082 | 0,069 / 0,074 / 0,075 |
| Update globals (copy) | 0,014 / 0,015 / 0,027 (step 2) | 0,015 / 0,014 / 0,028 | 0,011 / 0,013 / 0,024 |

`-mv 1` against the parent: frame +0,04…0,06 ms, reference 0,2 ms sustained. Almost everything is an attachment (G buffer +0,03…0,04 ms already at `-mv 0`).

**Mac**, M1 Pro, Metal, game resolution (75 % of the game 3456×1918). Before each run, GPU waited for < 30 % (`ioreg`, Device Utilization), but other sessions loaded it during runs. Therefore, the first series diverged on 1–5 ms between repetitions and were not included in the table. In the table - series with a repeat spread no more than 0,3 ms:

| | market | forest | interior |
|---|---|---|---|
| frame: `9858722b9` / `-mv 0` / `-mv 1` | 15,03 / 15,85 / 15,82 | 18,42 / 18,73 / 18,86 | 12,85 / 13,11 / 13,10 |
| repetition-spread | 14,92–15,14 / 15,83–15,88 / 15,80–15,84 | 18,34–18,50 / 18,63–18,84 / 18,85–18,87 | 12,79–12,91 / 13,03–13,19 / 13,02–13,17 |
| G-buffer | 1,152 / 1,220 / 1,244 | 1,681 / 1,761 / 1,777 | 0,764 / 0,784 / 0,790 |
| TAA | 3,54 / 3,65 / 3,65 | 3,19 / 3,32 / 3,30 | 3,85 / 3,98 / 3,98 |
| SSAO (deep and blurred) | 1,87 / 1,96 / 1,93 | 2,10 / 2,16 / 2,16 | 1,33 / 1,34 / 1,34 |

- `-mv 1` vs. `-mv 0` – within noise: −0,03 / +0,13 / −0,01 ms.
- `-mv 1` v parent: +0,79 / +0,44 / +0,25 ms. In the market, it is above the benchmark 0,5 ms.
- Where does time go on the aisles: G buffer +0,09 / +0,10 / +0,03, TAA +0,11 / +0,12 / +0,13, SSAO +0,06 / +0,06 / +0,01. The sum is 0,26 / 0,28 / 0,17 ms, the rest is not decomposed into the aisles.
- The parent was shot in another series, and the previous episodes of the same evening diverged between runs on 1–2 ms. Therefore, the difference in frame above 0,3 ms I do not consider established. A B A B series will give a reliable price on a quiet Mac.
-  TAA and SSAO measurements for `-mv 0` grew from one extra sample that reads 0.
- Step by step 2a. to consumers G- buffer +0,04…0,10 ms frame +0,2…0,47 ms (single runs under load).

## Limitations

- **Semi-transparent, water, particles** vectors do not write: they do not have depth or their record in the G buffer. This is 1, the reactivity mask.
- **The investment is paid for and `-mv 0`**: cleaning and recording RG16F, +0,03–0,08 ms on the passage of the G buffer.
- **Opening background** the moving object has no history; he is still holding the slack as before. There is no cutting off of history by the difference in speeds - first clips.
- **TAA still softens the moving figure** against a frame without TAA (0,86 clarity in the walking hero with and without vectors): vectors remove double and translucent, but not resampling the history Catmull-Rom.

**A series in a row after admission** (10.11, )morning: parent, `-mv 0`, `-mv 1`, two laps of one repeat, before each run GPU waited for download < 30 %. The assemblies are the same as in the table above.

| first-round | market | forest | interior |
|---|---|---|---|
| frame: `9858722b9` / `-mv 0` / `-mv 1` | 14,94 / 15,03 / 15,00 | 17,53 / 18,35 / 18,23 | 11,27 / 12,80 / 12,78 |
| G-buffer | 1,162 / 1,226 / 1,236 | 1,673 / 1,761 / 1,781 | 0,765 / 0,795 / 0,801 |
| TAA | 3,414 / 3,531 / 3,514 | 3,109 / 3,154 / 3,185 | 3,751 / 3,823 / 3,835 |
| SSAO (deep-and-blurred) | 1,806 / 1,791 / 1,801 | 1,935 / 1,928 / 1,963 | 1,333 / 1,361 / 1,360 |
| Update globals (copy) | 0,142 / 0,137 / 0,166 | 0,117 / 0,118 / 0,149 | 0,126 / 0,131 / 0,153 |

- **Passages affected** (G-buffer, TAA, SSAO, copies of history) `-mv 1` vs. parent: +0,19 / +0,24 / +0,17 ms. Guideline 0,5 ms sustained.
- **`-mv 1` against `-mv 0`:** −0,03 / −0,12 / −0,02 ms frame - noise.
- **The entire frame against the parent is not set and this series.** In the second round, the other session loaded GPU again (after running 94–99 %): the same mode dispersed between the circles on 0,4–2,3 ms. The difference in frame in the interior (+1,5 ms) sits in the aisles which the edit does not concern (Sky LUT 1,5 → 5,7 ms HiZ-occluders 0,4 → 2,4 ms); the same aisles in the second round grew as well (4,4 and 1,7 ms). It's an expectation of GPU, not a job.

## Remaining work

Nothing mandatory. The price of the whole frame on Mac should be measured when the machine is free from other sessions.
