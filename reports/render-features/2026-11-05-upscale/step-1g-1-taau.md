# 1d. step 2: his TAAU (14–15.11.2026)

Continues [ 1 study](README.md) and [measurement MetalFX Temporal](step-1g-0.md).  2026-11-14 user "solution: Let's do your TAAU ". The reason was the analysis of open upscalers: Apex Neural Rendering is still without apscale source and license, FSR 4 only works on Windows  Radeon.

Your temporary upscale is built into any backend. With 2026-11-15, it runs by default on Metal, where the game draws in reduced resolution by default (Section "Inclusion by default"); on the other backends is included with the `[INTERNAL] temporalUpscale=1` key or `OPENGOTHIC_UPSCALE=taau`. Four circles were made: the first gave a picture, the second gave a price and fire, the third - sharpness in movement, the fourth closed the remains of the third: the trail of walking figures, relight at 67 %, the return of field after stopping and launching on the ground Vulkan.

## Outcome

- **A still frame at 50 % is closer to full resolution than the current one 75 %.** The average difference from 100 % in the market is 1,71 vs 3,93 at "the moment" (75 %, TAA + MetalFX Spatial).
- **Clearness with 50 %** — 0,88  100 % in the market and 0,94 in the interior 0,9;  MetalFX Temporal had 0,65 and 0,88. **Primary 67 %** — 0,98 both.
- **After the change of frame, the sharpness returns in half a second.**
- **Frame at 50 % cheaper than the current 3,4–4,5 ms** (M1 Pro, interior, market, forest; noise ±1,5 ms). Resolution costs 1,2–1,5 ms; in the first round it cost 3,1–3,5 ms, and the frame came out no cheaper than the current.
- **Fire under the mask of reactivity sharp:** the flames show tongues and sparks. In the first round, it was a stain.
- **The paving stones on the move after the third lap are closer to full resolution than the "current one".** Clarity at 50 % — 0,95 from 100 %,  100 % — 3,9 vs 5,5 ". The second round had 0,64 and 8,9, which the user called soap. Editing in motion costs nothing.
- ** 67 % on the go, 0,98–1,01 clarity from 100 %, error 2,5–3,0.** In the third round was 1,09–1,13 and 3,7: a sharp cube of history there overshadowed.
- **There is no trace of the walking figure after the fourth round.** In the third round, a dotted outline went along the leg; in 1080p on RTX 3080 it was a very noticeable touch.
- **After stopping, the clarity does not fall below 0,92** the error returns to normal 2 s In the third round, the clarity sank to 0,87.
- ** Vulkan mode works** (RTX 3080, 1080p): the picture is the same, there is no shift against 100 %.
- **View in motion accepted by the user 2026-11-15** the fourth round of the video "is now | TAAU"(").
- **On Metal, mode is enabled by default with 2/3 frame** (2026-11-15 user "solution: Yes, enable"). On GPU passes, it costs the same as the previous 75 % with MetalFX Spatial, and the picture in clarity is equal to the full resolution. 50 % cheaper on 3–5 ms on the street and softer.

## Goal

Mac draws a scene in 50–67 % resolution, the full frame collects our shader. The frame is not more expensive than the current one and looks no worse - in the eye of the user. The same code works on Vulkan: there it gives a preset for weak cards and a margin for expensive effects.

## How other projects do it

- **TAAU in Unreal Engine 4** (Karis, "High Quality Temporal Supersampling", SIGGRAPH 2014; described from memory, without reference to the source:)the story in output resolution, the contribution of the new frame is weighted by the distance from the pixel to the sample, the story is cut by the colors of the neighbors.
- **FSR 2** ([leadership AMD](https://github.com/GPUOpen-Effects/FidelityFX-FSR2)): each pixel of the story has accumulated weight, a new sample is taken in a proportion of its weight to the accumulated weight. Expanding depth and vectors at the nearest point 3×3. Individual "locks" keep details thinner than the input pixel. Sharpness (RCAS) is superimposed on the copy, the story remains slurred.
- **Common traps:** the colors of the nine input samples don't cover what the story has gathered between them, so pruning eats up the fine detail. Anything that changes without a vector of motion (shadow, light, particles) leaves a plume if the pruning is weakened.

## Work completed

- **Passage `shader/upscale/taau_prepare.frag`** permit. He considers that the same for all output pixels of one input: the vector of motion of the nearest point 3×3 and the frame of colors of neighbors 3×3 (dispersion inside the min-max). Two RGBA16F attachments: mid- and half-size frame, vector in their alphas. The third attachment RGBA16F (there are two in turn) stores for check in the next frame the nearest depth of 3×3, the depth of the Texel itself and the vector. The fourth, RG8, is the result of this test: was the dot closed back and is it standing at the edge of the alien surface. In detail - in the "section Fourth round".
- **Resolution `shader/upscale/taau_resolve.frag`** in exit resolution, on the spot of the resolution TAA.
  - The output pixel takes the nearest input sample with a weight of `exp(−6·d²)`, where `d` is the distance to it in the output pixels.
  - Alpha history stores accumulated weight, no more `wMax = 4`. Share of new frame — `вес / (вес + накопленный)`. A pixel with a fresh history takes the first close sample almost entirely, with a full history - a fifth.
  - The story that the pruning has moved loses weight.
  - Where the story has accumulated the weight of one sample, the frame is wider: three times at rest, common from 20 output pixels per frame (FSR 2 has the same threshold). The story without weight (after a change of frame, after a gone flame) is cut in the usual frame.
  - In motion, from 1 output pixel per frame, the new frame is an increase in input frame over Catmull-Rom with one weight for all pixels: vs. the full history its share 1/5. The story is read by a petal cube deeper than Catmull-Rom:  0,75 instead of 0,5 when magnified from 2 times 0,5 to 1,5 times (67 %), linearly between them. Why - in the section "Third circle".
  - History in motion stores weight no more than 1: after stopping, accurate samples replace it faster. The proportion of the new frame in the movement does not change from this.
  - The point that the frame previously covered another surface takes the enlarged frame, and its story loses weight. At such points, their neighbors and at teksels with foreign vector of motion the frame is ordinary, not triple.
  - Under the mask of reactivity (1) c frame - increase in input frame by Catmull-RomThe new frame is one for all pixels 1/5It grows to the whole with the mask. That's how the resolute acts from the mask 1/8. Accumulated weight is zeroed.
  - Without a story (change of frame, edge of the screen) the frame is the same increase in the Catmull-Rom.
- **Footage on** it goes like TAA: Bloom and tonmapping in screen resolution, RCAS in tonmapping, the story remains slurred.
- **Displacement** — Halton on8·(output/input)²⌉ phase like MetalFX. Mips shifting - `log2(вход/выход) − 0,5`: −1,5 with 50 %.
- **Displacement sign confirmed:** the still scene does not shift against 100 % (shift to 0,04 px).
- **Handle for the test bench:** `OPENGOTHIC_TAAU_ALPHA`, `_KERNEL`, `_CLIP_TRUST`, `_GAMMA`, `_BOX_STATIC`, `_BOX_MOTION`, `_MOVE_SHARE` (0 switches off the motion branch), `_MOVE_SPEED`, `_MOVE_WEIGHT`, `_HIST_SHARP`, `_DEPTH_TOL` (0 turns off the depth check), `_DEPTH_CLIP`, `_EDGE_BOX`.
- **Test** `gothic-taa-test`: selection of input sample, displacement sign, coverage of output pixels per phase cycle, accumulation formula, same share under mask and in motion, weight of history in motion, cube in scale, depth from buffer and threshold of verification.

## How numbers were selected

Market, 50 %, frame via 10 from a still camera; clear-cut 100 %.

| Variant | Clarity | Difference with 100 % |
|---|---:|---:|
| first version: 2,29 core, frame in 1 sigma | 0,66 | 2,77 |
| nucleus 6 | 0,67 | 2,91 |
| min-max frame instead of 1 sigma | 0,73 | 2,25 |
|  6 core, min-max frame | 0,76 | 2,34 |
|  6 core, without pruning | 0,86 | 1,90 |
|  12 core, without pruning | 0,86 | 2,16 |
|  6 core, fixed point frame ×3, weight accumulation | 0,88 | 1,71 |
| same, nucleus 2,29 | 0,80 | 1,94 |
| same, frame ×1 | 0,74 | 2,49 |

- **The main loss is the cropping of history.** The frame in 1 sigma erased the seams between the stones: it is already the input pixel.
- **The frame ×3 at a fixed point gives the same thing as the absence of pruning.**
- **Accumulation by weight** removed long convergence: clarity through 0 / 0,1 / 0,5 s after change of frame – 0,88 / 1,01 / 0,88 vs 0,56 / 0,57 / 0,61 in the first version. The value of 1,01 through 0,1 c is the grain of the nearest samples, it goes to 0,5 s.

## Immovable footage

Mac M1 Pro, frame 3456×1918, `upscale-stills.bench`, `stills.py metrics`.

| Variant | Market | Interior |
|---|---|---|
| "Current" 75 %, TAA + Spatial | 1,34, difference 3,93 | 1,62, difference 1,34 |
| 50 %, TAA + Spatial | 0,97, difference 4,45 | 1,10, difference 1,23 |
| MetalFX Temporal 50 % (5.11) | 0,65, difference 2,58 | 0,88, difference 0,41 |
| TAAU 50 % | 0,88, difference 1,71 | 0,94, difference 0,23 |
| TAAU 67 % | 0,98, difference 1,17 | 0,98, difference 0,17 |

Clearness higher 1 "now, the" lights are redundant RCAS and SpatialNot the details: the difference with 100 He has twice as much percent as he has TAAU.

## Second round: what has changed

- **Frame and vector – once per input pixel.** In the first round, the resolution for each output pixel reads 9 color samples, counts two exponents per sample and frame moments. Now he reads the nearest sample, two texels of the preparation aisle, a mask and a history. The picture of the still frames coincided with the first circle to the hundredths: 0,88 / 1,71 and 0,94 / 0,23.
- **Fire.** Under the mask, the frame was taken over a wide Gaussian input pixels and lost flames. Now, this is an increase in the Catmull-Rom.
- **Grid in smoke.** Enlarged frames of the first circle showed in the smoke dots with a step 2 pixel. Reason: the proportion of a new frame depends on the distance to the sample and different at the output pixels of one input, and the smoke changes each frame. The next pixels showed the new frame, the old one. Under the mask of 1/8, the share is now one for all.
- **Points on the edge of smoke.** Where the smoke left, history kept its color within a triple frame. A story without accumulated weight is now cut off in a conventional frame. Rare dots on the edge (mask less than 1/8) remain; visible when increased 4×.

Footage: `.bench/taau2/r2-fire-a.png` (now, first round, second round), `r2-fire-a-zoom.png`, `r2-fire-b-zoom.png`.

## Third Circle: Soap in motion

User about clips of the second round: "the paving stones became some soapy". Before editing, the reason is disassembled by measurement.

**Measurement method.** `scripts/bench/upscale-walk.bench`: market, hero comes, camera follows; standing, at the beginning of the step and at full speed. The test bench is walking in steps, so the frame of two runs is the same moment, and the run in 100 % serves as the truth (shift 0 px). `stills.py walk` on the paving stone to the left of the hero, the clarity against 100 % and the average square error to 100 %. The mistake is necessary because clarity can lie: it is raised by the stairs and the ringing of a sharp sample.

**What the brute-forces showed** (50 %, full-shot):

| Variant | Clarity | Mistake to 100 % |
|---|---:|---:|
| second-round | 0,64 | 8,89 |
| frame ×3 and in motion | 0,67 | 9,80 |
| historyless | 0,67 | 9,92 |
| clipped history doesn't lose weight | 0,63 | 9,16 |
| shifting of the 0 mips or −2,5 | 0,64 | 8,9 |
| RCAS full-strength | 0,80 | 8,05 |
| story (`wMax` 9) | 0,61 | 9,64 |
| less (`wMax` 1) | 0,86 | 4,79 |
| sample-core (1,5) | 0,79 | 4,94 |
| only a sharp cube of history (1,0) | 0,97 | 7,22 |
| magnified 1/5 | 0,82 | 4,46 |
| same-cube 0,75 | 0,86 | 4,42 |
| the same frame ×3 to 20 px per frame | 0,95 | 3,91 |

- **The reason is not a frame, but a re-reading of history.** In the story movement, each frame is read between its pixels, and each reading softens it. A fresh sample near the center receives one output pixel out of four; the rest took from the new frame hundredths of a share and held a blurred history of dozens of frames. At rest there is no shift, and the reading is accurate: so the still footage was sharp.
- **My second-round explanation ("normal trimming frame") was wrong:** the frame is wider and the lack of trimming at full speed does not give anything.
- **Numerical model of the resol** (the picture is traveling at a constant speed, the input - its point samples in 50 %) gave the same 0,64 on the move, and without pruning — 0,68 (`taau_motion_model.py base noclip`).
- **A sharp cube without fresh frame - false sharpness:**  0,97 clarity, and the error is almost like a soap.
- **A wide frame helps when there is a fresh frame:** it stops cutting off what history has accumulated, and the proportion of the new frame keeps it from blurring.
- **FSR 2** (`ffx_fsr2_accumulate.h`, `ffx_fsr2_upsample.h`) does the same thing: a new frame for each pixel is collected from nine samples according to Lanzos, the accumulated weight in motion falls, the frame is narrow only from 20 px per frame or where the depth showed the open background.

**Work completed.** Three edits from the last row of the table; share of movement one for all output pixels of the input. The latter removed the grid of points with a step 2 px on the legs of the walking hero: it was in the second round, I saw it only when increasing 3×.

**Measurement result**, clarity/error to 100 %:

| Variant | Stand | Starting a step | On the move |
|---|---|---|---|
| "Current" 75 %, TAA + Spatial | 1,35 / 8,06 | 1,22 / 5,70 | 1,21 / 5,52 |
| 50 %, TAA + Spatial | 1,05 / 9,52 | 0,91 / 8,02 | 0,90 / 7,79 |
| TAAU 50 %, second-round | 0,90 / 3,85 | 0,84 / 4,92 | 0,64 / 8,89 |
| TAAU 50 %, third-round | 0,90 / 3,85 | 0,91 / 4,34 | 0,95 / 3,91 |
| TAAU 67 %, second-round | 1,00 / 2,59 | 0,95 / 3,50 | 0,81 / 4,73 |
| TAAU 67 %, third-round | 1,00 / 2,59 | 1,09 / 3,70 | 1,13 / 3,74 |

- ** `upscale-stills.bench` 's still frames are the same:** 0,88 / 1,71 and 0,94 / 0,23 at 50 %, 0,99 / 1,17 and 0,98 / 0,17  67 %.
- ** 67 % on the move is clearer 100 %** (1,09–1,13), at the beginning of the step, the error slightly increased (3,50 → 3,70): the 0,75 cube there slightly overshadows. "Now" has more relights (1,21).
- **Thin footprint at the edge of the boot.** When 1,5× is increased to the right of the walking hero’s foot, a weak line is visible pixel wide: a wide frame in motion misses the rest of the old edge.  FSR 2 frame there narrows the test by depth of the past frame; we don't have the depth of the past. I don't see it in the 100 % clips.

Footage and clippings: `.bench/taau2/w-*` (combination), `w-n50`, `w-n67` (result), model - in the data below.

## Fourth circle: the remains of the third

 2026-11-15 user on "third round list" of 'what's left': "'Let's finish this one'". The list included a trail at the edge of the walking hero, relighting at 67 %, returning field after stopping, launching to Vulkan and transferring data.

### The trace of the figure

**Measurement method.** Same footage `upscale-walk.bench`; `stills.py walk` the second cut is the hero's legs with the ground around them.

**Purpose.** Not one footprint, but dark lines along the former positions of the edge of the leg, one per frame. On Mac (3456×1918) is the dotted outline in 5–15 px from the foot. On RTX 3080 in 1080p the input pixel is twice as large, and there it is the strokes to the right of the lower leg, visible without increasing.

**Wherefore.** There are two reasons:

- **Opening up the ground.** The Earth the foot just opened reads history where the frame back was the foot. Triple frame misses the dark color of the boot.
- **A strip at the edge of the figure.** The earth texel next to the leg takes the vector of movement of (the leg expansion in the nearest depth 3×3). His story is a land from another place, and the triple frame doesn't cut it off either.

**Overwhelming** (50 %, error to 100 % on leg cutting):

| Variant | Starting a step | On the move |
|---|---:|---:|
| third-round | 6,49 | 6,34 |
| just checking the depth of the previous frame | 6,31 | 6,30 |
| it's just a normal frame on a foreign vector | 6,24 | 5,69 |
| both | 6,10 | 5,67 |
| both, check the neighbors 3×3 (total) | 5,95 | 5,60 |
| "Current" 75 % | 5,79 | 5,31 |

- **My third-round assumption was half-confirmed.** I said we need to check the depth, like in the FSR 2. She gave almost nothing (6,34 → 6,30); the main thing is the frame at the edge of the figure.
- **The paving pads on the move haven't changed:** 0,91 / 4,34 and 0,95 / 3,91.

**Work completed.**

- **Deep check.** The training course stores the depth and vector of the frame. In the next frame, he compares the past depth in the place where the story is read to the depth that was at the point then. First, one reading takes the closest depth of 3×3 around this place; four readings on the trail of a story are only done if she finds something. If there was something closer to 1 % depth plus the tilt of the surface (5 % for objects with their motion), the point was closed. The resolution gives her a regular frame, sheds the weight of the story and takes a larger frame.
- **The edge of another's surface.** Closed-point neighbors (3×3) and alien vector texels receive only a regular frame. The weight of the story remains: otherwise the smoothed edge of the figure would be reassembled each frame.
- **Traffic condition.** The check works only if the surface that was closer moved differently than the point: the vector of the past frame there differs from the vector of the point by half pixel of the input and more. Without the condition, checking by neighbors worked in fixed silhouettes: due to the displacement of the frame, their edge gets into one texel, then into the neighboring one. In a fixed market, this changed 0,08 % of pixels and took them away from 100 (% 8,8 → 11,9). With the condition changes 0,025 % - are walking people.
- ** `upscale-stills.bench` 's still frames are the same:** 0,88 / 1,71 and 0,94 / 0,23 at 50 %.

**Remaining work.**

- **The edge of the walking figure at 50 % step,**  2 px in step: in motion it draws an enlarged input frame. You can see it when you zoom in 2×; "now" edge is smoother.
- **The bottom of the bottom depth test does not work:** the boot and the ground beneath it at the same depth. I don't see any trace on the footage.

"100 % | third round | fourth round": `.bench/taau2/pairs4/mac-legs-walk-a.png`, `mac-legs-walk-b.png`, `rtx3080-legs-walk-a.png`, `rtx3080-legs-walk-b.png`.

### 67 %

The history cube of 0,75 at 67 % overshadowed: the enlarged frame there itself carries more detail. With a conventional cube (0,5), the clarity on the move is exactly like that of 100 %, and the error is less by a third. Primary 50 % reverse 0,5 grant 0,87 / 3,97 against 0,95 / 3,91. Therefore, the parameter depends on the increase: 0,75 from 2 times, 0,5 to 1,5 times.

| TAAU 67 % | Stand | Starting a step | On the move |
|---|---|---|---|
| pavement, third circle | 1,00 / 2,59 | 1,09 / 3,70 | 1,13 / 3,74 |
| cliff-stone, fourth round | 1,00 / 2,59 | 0,98 / 2,95 | 1,01 / 2,47 |
| hero's legs, third circle | 1,03 / 1,88 | 1,14 / 5,45 | 1,16 / 5,29 |
| hero's legs, fourth circle | 1,03 / 1,88 | 1,05 / 4,88 | 1,06 / 4,56 |

### After a stop

**Measurement method.** `scripts/bench/upscale-stop.bench`: the same market, the hero goes on the "forward" key, the key is released. Personnel - at the time of release and through 0,1, 0,25, 0,5, 1, 2 and 4; the hero is about 0,5 s Lothar is "frozen": otherwise he comes up with a greeting and the dialogue keeps the hero in place.

Cobbles, clarity/error to 100 %:

| Variant | 0 s | 0,25 s | 0,5 s | 1 s | 2 s | 4 s |
|---|---|---|---|---|---|---|
| TAAU 50 %, the weight of history in the 4 (movement third circle) | 0,97 / 2,77 | 0,97 / 2,62 | 0,93 / 3,09 | 0,87 / 3,50 | 0,90 / 2,78 | 0,93 / 2,64 |
| TAAU 50 %, weight 1 (total) | 0,97 / 2,77 | 0,97 / 2,56 | 0,98 / 3,13 | 0,93 / 3,12 | 0,92 / 2,65 | 0,93 / 2,63 |
| TAAU 50 %, weight 0,5 | 0,95 / 2,78 | 0,96 / 2,56 | 1,04 / 3,58 | 0,95 / 3,11 | 0,93 / 2,60 | 0,94 / 2,63 |
| TAAU 67 % (final) | 1,02 / 1,65 | 1,01 / 1,55 | 1,03 / 2,11 | 0,98 / 1,68 | 1,00 / 1,64 | 1,01 / 2,00 |
| "Current" 75 % | 1,22 / 3,95 | 1,23 / 4,02 | 1,28 / 4,68 | 1,36 / 5,90 | 1,36 / 5,96 | 1,36 / 5,94 |

- **In the third round after the stop, the clarity sank to 0,87** and returned only to 4 s History in motion is the average of the enlarged frames, but she was full weight, and accurate samples replaced her slowly.
- **Now the weight of history is no more in motion 1.** The weight of the increased frame is recalculated for it, so the share of the new frame in the movement is the same 1/5 and frames on the move have not changed. Drawdown - to 0,92–0,93, error returns to normal for 2 s
- ** 0,5 weight is worse:** through 0,5 c gives grain (Clarity 1,04, error 3,58), and on the move narrows the frame.
- **Error through 0,5–1 with higher than on the go and standing** (3,1  2,6): Point samples have not yet averaged. The speed threshold of full motion (0,25–1 px per frame) does not affect this.

### Vulkan, RTX 3080

Ryzen,  1920×1080 frame without window, `upscale-walk.bench`. Clearness and average difference with 100 % throughout the frame (`stills.py metrics`):

| Variant | Stand | Starting a step | On the move |
|---|---|---|---|
| TAAU 50 % | 0,93, difference 1,53 | 0,91, difference 3,32 | 0,93, difference 3,00 |
| TAAU 67 % | 1,01, difference 1,17 | 0,99, difference 2,08 | 1,01, difference 1,91 |

- **The mode works on Vulkan without edits:** no shift against 100 % (up to 0,04 px), the picture is the same as on the Metal.
- **Trail at the foot 1080p was more visible than on Mac,** and after the fourth round, he (is not `rtx3080-legs-*.png`).
- **The Vulkan verification layer has not started.**

## Cost

Mac M1 Pro, frame 3456×1918, `scripts/perf.sh interior market forest`. Runs interspersed: "now" four times, TAAU 50 % three, TAAU 67 % two. Mac divided other sessions: one run "now" (interior 41 ms, market 95 ms) and one TAAU 50 % (interior 29 ms  16 ms market at p99 37 ms) spoiled by extraneous load and not included in the table.

Midframe, MS, by run:

| Variant | Interior | Market | Forest |
|---|---|---|---|
| "Current" 75 %, TAA + Spatial | 11,6 / 12,5 / 13,9 | 14,2 / 14,7 / 15,1 | 15,9 / 18,2 / 18,5 / 18,9 |
| TAAU 50 % | 8,8 / 9,4 | 9,8 / 11,2 | 13,6 / 13,9 / 15,8 |
| TAAU 67 % | 10,4 / 11,8 | 13,2 / 13,5 | 13,8 / 15,0 |
| TAAU 50 % against "now,"by the median | −3,4 | −4,2 | −4,5 |

Passes, tops plus fragments per frame, MS (scattering by runs and places):

| Passage | "Current" 75 % | TAAU 50 %, first-round | TAAU 50 %, second-round |
|---|---|---|---|
| solvent TAAU | — | 3,1–3,5 | 1,2–1,5 |
| preparation (frame and vectors) | — | 0,4 (vectors) | 0,5–0,7 |
| solvent TAA | 1,2–1,4 | — | — |
| tonmapping RCAS | 0,4–0,5 | 1,0–1,2 | 0,9–1,1 |
| flower-bloom | 0,4–0,5 | 0,8–0,9 | 0,7–0,9 |
| MetalFX Spatial | 0,3 | — | — |
| chain | 2,4–2,8 | 5,3–6,0 | 3,3–4,1 |

- **TAAU 50 % cheaper "now" on 3,4–4,5 ms frame.** rendering in 50 % saves more, the TAAU chain in screen resolution is more expensive than the current one at ≈1,2 ms.
- **TAAU 67 %** cheaper "now" at ≈1,3 ms in the interior and on the market and ≈4 ms in the forest.
- **Noise ±1,5 ms.** One variant runs diverge by 0,3–3,0 ms: GPU Apple changes frequency under load. The difference is less than 2 ms between the variants these numbers do not distinguish.
- **What else can I take off.** Bloom counts the chain from the screen resolution: from the input it would cost half as much (≈0,4 ms), but the radius of glow will double – this is an edit of the form. A resolution on a fixed camera reads the history of 5 in samples, one would suffice.

Data: `.bench/perf-20261114T18*` (nine runs of the second round), first round - `.bench/perf-20261114T165539Z-75830`, `…T170133Z-79341` and the next two.

**Third circle.** New `scripts/perf.sh market-walk` metering spot: hero walks around the market back and forth, camera follows. The rest of the seats keep the camera still and the branch of movement is not loaded. Mac this evening was heavily loaded with other people's assemblies (p99 frame 20–30 ms), so the frame makes more noise than in the second round;  GPU passes are not affected by this load.

| Measurement | "Current" 75 % | TAAU 50 % | TAAU 50 % branchless | TAAU 67 % |
|---|---|---|---|---|
| resolution on the move, ms | 1,31–1,36 (TAA) | 1,49–1,53 | 1,54 | 1,55 |
| slack-headed, ms | 1,23–1,32 (TAA) | 1,26–1,32 | 1,28–1,33 | 1,32 |
| frame on the move, ms | 13,4 / 14,7 | 10,2 / 13,5 | 10,9 | 13,7 |
| frame at rest: interior, MS | 12,3 / 13,8 | 9,0 / 11,9 | 12,2 | 11,2 |
| frame at rest: market, MS | 13,6 / 14,9 | 11,8 / 12,2 | 11,6 | 12,8 |
| frame at rest: forest, ms | 16,0 / 16,2 | 11,9 / 13,5 | 11,3 | 14,5 |

- **The third round is free of charge:** the solution on the move is 1,5 ms with and without it. On the go, it is more expensive at 0,2–0,3 ms than at rest, and it was so before.
- ** TAAU 50 % is still "cheaper",** on the move, too. The exact difference these runs do not give: two runs of one option diverge to 3 ms.

Data: `.bench/perf-20261114T21*` (six runs at rest and six on the go).

**Fourth lap.** The price of the depth check is removed in pairs interspersed with the check and with `_DEPTH_TOL`, `_DEPTH_CLIP`, `_EDGE_BOX` (turned off the resolution then does not read flags). Mac was loaded with other people's sessions more than in the third round (p99 frame 26–55 ms), so the frame is only for the order of magnitude.

| Passage, Ms | On the move, with a check | On the move, no | At rest, with a check | At peace, no |
|---|---|---|---|---|
| preparation | 0,75 / 0,76 / 0,80 | 0,66 / 0,68 / 0,69 | 0,69 | 0,65 |
| solvent | 1,69 / 1,72 / 1,83 | 1,50 / 1,58 / 1,77 | 1,41 | 1,46 |

- **The check is on the move 0,1 ms in preparation and up to 0,25 ms in resolution;** there's no difference. The resolution from run to run diverges on the same 0,25 ms, so its share is more accurate than these pairs do not give.
- **Against the third lap on the move:**  0,59 → 0,76 ms (two attachments and verification added), 1,53 → 1,6–1,8 ms.  67 % Preparation 0,82 → 1,13 ms.
- **First version of the inspection** read the previous depth nine times on the input pixel and cost in the preparation of 0,98 ms. The final reads once the closest depth of 3×3 recorded by the frame before, and four more only where the first reading found something. The frames of both versions coincide to the hundredth.
- **Footage on the move** in these runs TAAU 50 % — 13,6 / 14,0 / 14,5 / 14,6 ms (fifth run 19,8 ms at p99 55 ms damaged by load), "now" - 17,2 / 17,8 ms, TAAU 67 % — 13,8 ms. At rest under such a load, the frame cannot be compared: the "now" forest has 28,9 ms at p99 104 ms.
- ** RTX 3080 price not withdrawn:** test bench `scripts/perf.sh` on Ryzen divides one source folder between sessions, and while my run was in line, another session rewritten it in her (session `perf.sh` no room `market-walk`).

Data: `.bench/perf-20261115T0753*`–`T0800*` (on the go and at rest), `.bench/perf-20261115T082*`–`T084*` (pairs).

## Default activation

 2026-11-15 user "solution: Yes, enable".

**What changed.** New key `[INTERNAL] temporalUpscale`. By default, it is equal to 1 where the game by default draws in reduced resolution, that is, on the basis of the game Metal (`Settings::load`); backend — 0. With it, the reduced frame collects TAAU, and the middle stage of `vidResIndex=1` is the 2/3 frame instead of the 3/4: the view is taken at 67 % and 50 %, with 75 % it is not removed. `[INTERNAL] temporalUpscale=0`  `OPENGOTHIC_UPSCALE=off` returns to its previous path: TAA in internal resolution, 75 %, MetalFX Spatial. Without TAA (`-taa 0`), the mode does not work as before.

**Verification.** `upscale-walk.bench` the default settings give the same numbers as the fourth circle:

| Run | Input | Sticking: standing / step a / step b | Hero's legs: standing / step a / step b |
|---|---|---|---|
| `vidResIndex=1` | 2304×1278 | 1,00/2,62 · 0,98/2,96 · 1,01/2,45 | 1,03/1,93 · 1,05/4,92 · 1,06/4,49 |
| `vidResIndex=2` | 1728×959 | 0,90/3,85 · 0,91/4,34 · 0,95/3,91 | 0,93/2,49 · 0,95/5,95 · 0,97/5,60 |
| `vidResIndex=1`, `OPENGOTHIC_UPSCALE=off` | 2592×1438 | 1,35/8,06 · 1,22/5,70 · 1,21/5,52 | 1,37/5,87 · 1,23/5,79 · 1,22/5,31 |

Numbers: clarity to 100 %/error to 100 %. The last line is the previous silence: it is sharper than the full resolution by 21–35 %, and the error is twice as large as that of the previous one TAAU 67 %.

**Cost.** `scripts/perf.sh interior market forest market-walk`, three laps interspersed, window 3456×1918. Mac it was heavily loaded with other people’s sessions (average load from 25 to 370), so the frame time between runs is not comparable. Comparison of GPU pass times per frame, MS, three rounds:

| Variant | Interior | Market | Forest | The market's on the move |
|---|---|---|---|---|
| The old one: 75 %, TAA + MetalFX Spatial | 17,9 / 12,1 / 11,8 | 18,2 / 17,6 / 16,4 | 20,9 / 19,8 / 18,6 | 17,4 / 18,7 / 17,2 |
| TAAU, 2/3 frame | 11,8 / 15,3 / 14,4 | 16,4 / 17,7 / 15,9 | 17,9 / 19,0 / 20,3 | 17,4 / 18,9 / 17,0 |
| TAAU, 50 % | 12,7 / 10,4 / 12,0 | 13,4 / 13,9 / 14,6 | 14,1 / 16,2 / 14,6 | 14,0 / 13,4 / 14,7 |

- **TAAU  2/3 frame costs the same as the previous silence** — difference within the range of circles (±1,5 ms on the street, up to ±3 ms in the interior). The scene is cheaper (on the market on the run G buffer 2,9 → 2,4 ms SSAO 2,2 → 1,7, 1,6 → 1,3)light, and frame assembly is more expensive TAAU with 2,9–3,1 ms preparation vs 1,7 ms in TAA with MetalFX Spatial, tonmapping and Bloom in screen resolution – more +0,6 ms.
- **TAAU  50 % cheaper on 3–5 ms on the street.**
- **Time frame** in two runs with the least load (25–27): the previous silence - 15,4 ms market, forest 18,6; TAAU 50 % —  10,4 market, forest 11,3. TAAU  2/3 in a quiet run did not get: when the load 84 - 13,2 market, forest 15,2. It's the order of magnitude, not the measurement.

**Why 2/3 and not 50 %.** With 2/3, the player loses nothing: the price is the same, the clarity is equal to the full resolution, the error to it is half the previous one. 50 % cheaper, but less expensive than full permission 5–10 %. Whoever needs speed, he puts it `vidResIndex=2`. Test environments `scripts/bench.sh` on Mac still `vidResIndex=2` and now we're taking a picture through TAAU.

**What the meter didn't show.** There has been no quiet Mac, so whether 2/3 keeps a 60 FPS frame in the forest remains an open question.

## Clips in motion

`scripts/bench/upscale-clips.bench`, five clips on 7 s, frame 3456×1918: "now" (75 %), TAAU 50 % and TAAU 67 %. The pairs of the fourth circle - `.bench/taau2/pairs4/<клип>-now75-vs-taau50.mp4` and `…-taau67.mp4`, there is also "third circle | fourth round" for the market (`market-taau50-r3-vs-r4.mp4`). The pairs of the third circle side by side with 1:1 — `.bench/taau2/pairs3/<клип>-now75-vs-taau50.mp4` and `…-taau67.mp4` cutouts, there is also the "second circle | third circle" for the market and turn at the roofs (`…-taau50-r2-vs-r3.mp4`). The second round pairs are `.bench/taau2/pairs/`, the first round — `.bench/taau/pairs/`.

What I see in the middle of the third and fourth laps; viewpoint:

- **The paving stones are sharp on the move:** moss and texture of the stone in place, the view is close to "now", without its re-light sharpness.
- **Tile and wall when turning the camera** sharpened; in the second round, they were washed like paving stones.
- **The fire is sharp,** it's like the second round, the camera is there, and the editing doesn't touch it.
- **The edges of the hero, the lantern and the signage are clean,** the trail behind the coming hero on a scale of 100 % is not visible. The dotted contour at the legs, which was in the third circle when increased, in the fourth there is no; the edge of the legs with an increase in 2× step.

## Needles and the close uncovering test (2026-12-26)

Near spruce needles in the wind broke into dots at 2/3. The cause is the test of 2026-12-04 that finds teeth uncovered by a parting lip: a point only 0.2-0.8 % of the depth nearer in the previous frame, with a motion 0.06-0.25 px different, counts as an occluder, and so does any motion borrowed from a neighbour. Needles lie millimetres apart and each sways in its own way, so they met it in every frame and lost their history. Without wind and with a still camera the same view was whole.

The test now skips leaves, needles and grass. `taau_foliage.frag` copies their mark out of the G-buffer before the water pass clears it. A surface that is clearly nearer still hides them, as before 2026-12-04.

Clips in lockstep at 30 fps on RTX 3080, 2560x1440. Flicker is the mean change between frames relative to brightness:

| View | 100 % | 2/3 before | 2/3 now | 50 % now |
|---|---:|---:|---:|---:|
| Inside the forest, wind | 5.0 % | 6.2 % | 4.7 % | 4.5 % |
| Run through the forest | 23.9 % | 35.4 % | 29.6 % | 29.9 % |
| Forest edge | 0.7 % | 1.0 % | 0.4 % | 0.4 % |

- **Lips:** on a talking face (Xardas, 210 frames) 0.001 % of the pixels around the mouth differ from the rule before this change by more than 12 of 255. With the test removed for everything it is 0.53 %.
- **Meadow:** no trail on the grass behind the running hero. One to four frames after he has passed the grass differs from the empty meadow by 1.7-3.8 of 255, against 1.3-3.4 before and 2.9-6.5 at 100 %. The empty meadow flickers less: 0.79 against 1.28, and 0.72 at 100 %.
- **Price:** 10.1 ms of GPU inside the forest at 2/3, against 10.2 before.
- **Left:** in a run the flicker is still above 100 %, and at 50 % a grid of dots stays on the ground and at the water.

## Outstanding work

- **The edge of the moving figure with 50 %** steps with increase (section "Fourth circle"). FSR 2 gathers a new frame on Lanzos from nine samples; it would have made us a smoother edge, not checked.
- **Verification layer Vulkan** no new passageways were launched.
- **"Locks" fine details** (ropes, fences,)like in FSR 2. Whether they need them, they'll show clips.
- **Shadows and light without vectors with a still camera.** ×3 frame can leave a trail behind them longer than TAA. Watch the video with the torch and the shadow of the walking NPC.
- **Bloom from the entrance permit** (section "Price"): editing the form, separately.
- **Smooth frame measurement Mac**  2/3 and 50 % (Default "Enablement section: frame")time under someone else's load is incomparable.
- **Silence on Vulkan.** There the mode is switched on with the key: the price for RTX 3080 is not removed, the verification layer is not started.
- **VSM on Mac** — the remainder of the step "preset Mac", the tenth in [pay-off](../../../docs/graphics-plan.md#procedure-for-impact).

## Data

Storage: `/mnt/shared/gothic-ai/taau-1g/` (with Mac — `/Volumes/shared/gothic-ai/taau-1g/`), copy 2026-11-15; the same folders are in the `.bench/` working copy.

- `taau/` — first round, `taau2/` - second, third and fourth: run frames (`r1-*`, `k-*`, `b-*`, `w-*`, `f-*`, `e-*`, `e3-*`), `crops1/`, videos `c-*`, `c2-*`, `c3-*`, `c4-*` and pairs `pairs/`, `pairs3/`, `pairs4/`.
- Fourth lap in `taau2/`: `v-*` and `x-*` - brute force on the go `s-*` – brute force after stopping, `q-50`, `q-67`, `qs-50`, `qs-67`, `e6-*`, the total `rz*-*` – runs on RTX 3080 (total – `rz4-t50`, `rz4-t67`, third lap, same — `rz2-t50-r3`).
- `perf/` —  `scripts/perf.sh` runs of all rounds.
- Number model of the third circle – `taau_motion_model.py` next to the note.
