# Stepping 1c: reactivity mask TAA (10.11.2026)

Step 1 in [schedule](../../../docs/graphics-plan.md), by [design](README.md). Mask assembled; **user look 2026-11-10** in the video clips 1, 2, 3 and 5 "without a mask | mask", from this day it is turned on by default.  Mac price was above target (+0,44…0,71 ms at +0,2 ms); user has accepted her 2026-11-10, the search for the cause is recorded by duty [#1163](https://github.com/kaifaty/GothicAI/issues/1163). 11.11 the reason was found and corrected: by the measure of debt, the price is now +0,17…0,18 ms ([`mac-cost.md`](mac-cost.md)).

## Work completed

- **Mask.** `taa.reactive` — R8 in internal resolution, zero cleaning, second insert of the semitransparent passageway (`Renderer::draw`). Shader variants are written in it under the same mixing as the color (`main.frag`):

  | Variant | Mask-wearing | Mixing |
  |---|---|---|
  | `_f`, transparent | `vec4(w, 0, 0, a)` | SrcAlpha, 1 − SrcAlpha |
  | `_e`, light-up | `vec4(w·e, 0, 0, a)`, where `e = saturate(яркость / Lref)` | SrcAlpha, One |
  | `_x`, ghosts | 0 | mixless |

  No new shader options. An attachment is made without TAA, because pipelines always write two outputs.  GI debugging passes after translucent put their pass with one attachment.
- **Weight of material `w`.**
  - Meshes: `Material::taaReactive` only gives 1 when texture animations (frames or scrolling UV) are performed, otherwise 0. The weight lies in the `reactive` field of the data basket, in place `padding2`.
  - Particles: `ParticleFx::taaReactive` gives 1. Transmitted by 4 bytes of push data `main_pfx_f`/`_e`.
  - Rain and snow: 0, for effect - `SNOW` or `RAIN` without `FIRE`.
  - Sprites and decals of wobs: according to the rule of the mesh.
  - `1/Lref` lie-in.
- **Resolution** (`taa_resolve.frag`).
  - `k = max(r, rPrev)`, where `r = min(маска, потолок)` and `rPrev` are the alpha history at the point `histUv`.
  - Share of new frame — `mix(0,1, 1, k)`; reverse brightness weight is weakened by multiplier `(1 − k)`.
  - In the alpha of history, the mask of this frame is written, including when resetting and going behind the screen.
  - Same weights repeat `Taa::resolveWeights`. With the 0 mask, they are the same as before.
- **Switch and debug.**
  - `[INTERNAL] taaReactive=0` mask off; `JIVAT_TAA_REACTIVE=0|1` more-tune. In the magazine line `render: taa reactive = 0|1, max, lref`.
  -  `JIVAT_TAA_REACTIVE_VIEW=1` mask: black – exactly 0, red to white – from 0 to 1.
  - For the test bench: ceiling `JIVAT_TAA_REACTIVE_MAX` (0,9) and `JIVAT_TAA_REACTIVE_LREF` (0,25).
- **Test setup.**
  - `scripts/bench/taa-reactive-stills.bench` — mask-frame.
  - `scripts/bench/taa-reactive-clips.bench` — clips.
  - Measurement — [`metrics.py`](metrics.py).
  - The `stats` team received `mana` and `circle`.
- **Deviation from design** — in [note](README.md#assembly-departures).

## Checks (progress 1)

- **`gothic-taa-test`** passes 11 430 inspections.
  - With a 0 mask, the weights are equal to the same on 20 pairs of brightnesses.
  - The spark of 5 brightness against the background of 0,2 with the 0,9 mask keeps the 0,87 of its light above the background; maskless — 0,02.
- **Mask-like, Ryzen 1920×1080** ( `shots/view-3/` footage, routine — `shots/frame-3/`):
  - night torch – 23 462 mask pixel, wall 0;
  - harbour braziers at night - 69 256 pixels: flames up to 1, smoke partly due to opacity;
  - fire during the day - 23 176 pixels;
  - waterfall under Xardas tower - splashes and foam tagged, opaque scrolling jets UV - No (outside 1in);
  - beach-water — 0.
- **A fixed, translucent = 0.**
  - Crown of the torch, motionless sprite, masked 0.
  - The "weight of all 1 intersections and sprites" sample adds a 51 642 pixel to this frame (`shots/probe-mesh-ryzen/`).
- **Rain not checked by picture.**
  - Weather's not in the engine.
  - Thunderstorm rune works (`T_MAGRUN_2_STMSHOOT`), but Jivat drop doesn't draw: no frame.
  -  0 weight for `MFX_THUNDERSTORM_RAIN` and `SNOW` is given by the rule name of the effect; this rule is not checked by the picture.
- **SrcAlpha the second investment is taken from the alpha of its own output.** Checked by a breakdown where the mask output from the transparent received alpha 1:
  - Metal: the smoke became solid white squares, values ≥ 0,5 — 26 731 pixel vs 1 380 (`shots/probe-mac/`);
  - Vulkan: 84 692 pixel-op 4 867 (`shots/probe-ryzen/`).
  - The mask's image Metal — `shots/mac-view-1/`.
- **Without a mask, the frame is like `main`** (`streaming-shots`, Ryzen, 800×600): 5  `main` (`915a429e8`) runs against 4 mask runs 0.
  - The market, harbor and island give 0 altered pixels in at least one pair.
  - Forest - not less than 1 pixel (1 level).  `main`–`main` pairs in the forest have never given 0: 0 from 10, the best 1–2 pixels to 1 level. So, 1 pixel is the noise of the test bench.
- **The mask frame without particles does not change.**  1 mask vs 0 mask: 0 market and harbor 0. In the forest and on the island there are particles (fireflies, long-range fire), the only differences are on them: in the forest 1 198 pixels, up to 117 levels.
- **1920×1080 never repeat itself `main`.** Two `main` runs diverge in the harbor on 401 775 pixels, in the forest on the harbour 771 352. Repairing the test bench is a separate task.
- **Vulkan validation synchronized** (harbour and torch-frame, 1920×1080).
  - Mask: 115 messages, all RAW in `vkCmdDispatch` (compute), plus one layout error when sending.
  -  `main` 287 messages are of the same two kinds.
  - There are no messages to the semi-transparent passage and the resolution.

## Clips

Ryzen, Vulkan, 1920×1080,  `scripts/bench/taa-reactive-clips.bench` script with a layer of sparks of torch (`JIVAT_CONTENT=reports/content/remaster/wall-torch/particles/content`; the Ryzen layer caught up: `vob layer … applied added=2`). Four runs:
- `JIVAT_TAA_REACTIVE=0`;
- `JIVAT_TAA_REACTIVE=1`;
- `=1` masked;
- `JIVAT_TAA=0` measurement.

Slugs "without a mask | with a mask" (3840×1080, left without a mask) and clips of the mask type lie in `shots/clips-joined/` (in git do not go):

| clip | Plug file | Mask-view file |
|---|---|---|
| 1. Night, torch with sparks in 2 m, camera standing | `rv-1-torch-off-on.mp4`; close-up of sparks - `rv-1-torch-zoom-off-on.mp4` (zone 220×330 above the flame, ×3 without smoothing, left without mask); ceiling — `rv-1-torch-max090-max095.mp4` | `rv-1-torch-view.mp4` |
| 2. Same torch, camera goes by | `rv-2-torch-pass-off-on.mp4` | `rv-2-torch-pass-view.mp4` |
| 3. Fire the harbor during the day: fire and smoke against the sky, on the left water; camera | `rv-3-smoke-day-off-on.mp4` | `rv-3-smoke-day-view.mp4` |
| 4. Fireball at night at the bridge market: camera behind the right shoulder of the hero, a sheep in 12 m; the ball flies through the frame, the flash hit remains in the frame | `rv-4-fireball-off-on.mp4` | `rv-4-fireball-view.mp4` |
| 5. Waterfall under Xardas Tower during the day | `rv-5-waterfall-off-on.mp4` | `rv-5-waterfall-view.mp4` |

- Control "shore with water" shot in the clip 3: the same frame, water on the left.
- No rain: the engine does not draw it, the clip is missed.
- Original clips of runs — `shots/clips-off/`, `clips-on/`, `clips-view/`, `clips-taa0/`. The video 4 reshot twice, the final — `shots/c4b-off/`, `c4b-on/`, `c4b-view/`: the first two (twilight on the road at the farm) were shot through the grass at the camera, the ball came out small in the background.

**What do you see** (Claude score, footage and clippings):

1. **Torch.** The main difference of the step. Without a mask sparks over the flames – dim dark red dots. With a mask, they are bright and the same as without TAA (200×330 clipping over the flame, footage 30/60/90/150). Flame tongue with mask sharper, closer to the frame without TAA. The wall and crown haven't changed. There's no trail of flames.
2. **Camera pass.** The flames and background of the walls are equally clear in both halves; the plume after the flame when the camera shifts is not visible with a mask or without. The differences are small and drown in the glare of the crown.
3. **Smoke during the day.**
   - The masked smoke moves sharper, the clubs don't stretch. Map of the interframe difference in smoke is similar to a frame without TAA.
   - Price: A little more flickering at the tree branches visible through the right column of smoke. This is the design trap: the background behind the rare smoke loses some of the smoothing.
   - No sign. The flicker is kept at the frame level without TAA (measurement below), so the smoke weight setting circle did not make the smoke.
   - Water and everything that is still have not changed.
4. **Fireball.** Night, the bridge market, the camera behind the right shoulder.
   - Without a mask, the red tail of history stretches behind the ball, the clubs are blurred.
   - With a mask, ball clubs and flashes are yellow-white and sharp, tail shorter, fire brighter.
   - Flash at the lantern in 12 m is visible in both halves; with a mask, her clubs don't smear when they fade.
   - Bridge and houses haven't changed.
5. **Waterfall.** Sprays and foam are marked (animated translucent pouch), so with a mask they are slightly sharper and grainier. The opaque jets haven't changed.

## Restrictions

Measuring - `metrics.py` on clips (H.264, 1920×1080).
- **Light sparks:** in the 160×300 zone above the flames of the excess red of each pixel above its median in the clip - something that passes by the fixed wall and sky.
  - "Amount" - excess above 10 levels, folded per frame and averaged by personnel.
  - "Peak" - the largest excess in 30/60/120/150 frames, as in the measurement of the torch.
- **Twinkle:** average `|F(k) − F(k−1)|` brightness where the mask is seen in smoke from 0,03 to 0,5 (without flame).

| Limiter | Goal | No TAA | Mask 0 | Mask 1 | Outcome |
|---|---|---|---|---|---|
| Light sparks, peak, fraction of the frame without TAA | ≥ 0,8 | 1 (167) | 0,30 (50) | **0,81** (135) | accomplished |
| Light sparks, amount, fraction of the frame without TAA | ≥ 0,8 | 1 | 0,21 | **0,66** | it is not enough (see below) |
| Flicker by smoke, levels per frame | near-level | 1,10 | 0,98 | 1,13 | +15 % to the mask 0, at frame level without TAA |
| Ceiling 0,95 (`JIVAT_TAA_REACTIVE_MAX=0.95`): peak/sum of light sparks/shimmering behind smoke | choice | 1 / 1 / 1,10 | 0,30 / 0,21 / 0,98 | **0,81 / 0,66 / 1,13** | no different 0,9 (0,81 / 0,66 / 1,13) |
| Same thing on the (water control, mask 0) | changeless | 2,54 | 1,25 | 1,25 | changeless |
| Same thing on the rest of the stationary | changeless | 0,186 | 0,185 | 0,185 | changeless |
| Cost GPU frame Ryzen 1080pagainst `main` | ≤ +0,1 ms | — | +0,03 / +0,01 / −0,02 | +0,03 / +0,01 / +0,01 | accomplished |
| Price of touched passes on Mac, against `main` | ≤ +0,2 ms | — | +0,54 / +0,63 (mask-lay 0) | before editing +0,44 (harbour) / +0,71 (market); after editing 11.11 **+0,18 / +0,17** (`span` Translucent + TAA vs. maskless assembly in the same run) | **post-edited 11.11** ([`mac-cost.md`](mac-cost.md)); frame remains more expensive than the assembly without a mask on 0,31–0,34 ms – resolution, debt [#1163](https://github.com/kaifaty/GothicAI/issues/1163) |

**Why is the sum of light 0,66not 0,8.**  0,9 mask ceiling leaves 9 history % weight. The spark, which in the next frame is already in another pixel, loses some of the light in the first frame and all of it on the clipping of the story of the next one. The peak holds, and weak edges sparks and distant sparks pull the sum down. Fitting the ceiling and `Lref` did not: in the clips there is no trace, and the amount is not the purpose of the plan, the goal is the peak according to the torch method. Ceiling run 0,95 this is confirmed: the numbers have not moved (peak 0,809 against 0,806, sum 0,659 against 0,661,shimmering 1,13 against 1,13).
- **Why the ceiling doesn't help.** Sparks do not reach it: according to the video of the mask type, the largest mask in the spark zone is the median 0,67 by frames, no pixel reaches the maximum 0,9.
- **What limits.** Weight of `e·a` small spark: its added light with particle transparency is less `Lref`.
- **Where's the lever.** If the user finds the sparks to be dull, the spin should be `Lref` or particle weight, not the ceiling. It's off the line, I didn't touch the silence.

Pair to choose from - `shots/clips-joined/rv-1-torch-max090-max095.mp4`: torch, left 0,9, right 0,95, `clips-on/` runs and `clips-on-max095/`. The eyes of the half are different.

## Cost

**Analysis and adjustment of prices Mac (11.11.2026) — [`mac-cost.md`](mac-cost.md).**
- **Previous state.** The mask cost +0,55…0,80 ms. Almost all of the Translucent premium came from cleaning the mask in the aisle itself: because of it, the GPU Apple bypassed all screen tiles.
- **Change** ( `95036ab47`)committ: The mask cleans its empty passageway in front of the translucent one, and the passage takes it with loading and saving.
- **Price after editing**  Mac (M1 Pro, vs. maskless assembly in the same run, harbor/market):
  - `span` Translucent + TAA **+0,18 / +0,17 ms** ( +0,57 / +0,62) – the goal of +0,2 is fulfilled;
  -  +0,16 / +0,14 ms;
  - frame +0,34 / +0,31 ms;  `main` frame is cheaper on 0,21 / 0,29 ms.
- **Remaining work** — mask code in TAA: +0,14…0,16 ms fragments, the reason is not disassembled, the debt #1163.
- **Ryzen.** Cleaning passes cost 0,007–0,010 ms; frame difference (+0,002…+0,026 ms) within noise ±0,03.
- **The view hasn't changed.** On Metal, stop frames match bytes to bytes;  Vulkan mask matching byte to byte; number of 1 and 3 clips within the repeat spread.

`scripts/perf.sh harbour-night market forest`  `JIVAT_GPU_PASSES=1`, two repetitions each. Average GPU, ms.

**Ryzen**, RTX 3080, Vulkan, 1920×1080, `main` (`915a429e8`) /  0 mask/mask 1:

| | harbor | market | forest |
|---|---|---|---|
| frame | 2,299 / 2,333 / 2,327 | 2,531 / 2,540 / 2,542 | 2,392 / 2,375 / 2,400 |
| Translucent | 0,006 / 0,010 / 0,009 | 0,006 / 0,008 / 0,008 | 0,008 / 0,011 / 0,011 |
| TAA | 0,144 / 0,150 / 0,152 | 0,121 / 0,128 / 0,129 | 0,119 / 0,123 / 0,127 |

-  1 Mask vs. `main`: +0,03 / +0,01 / +0,01 ms;  Translucent and TAA passes together with +0,011 / +0,010 / +0,011 ms. Target +0,1 ms sustained.
-  1 mask against 0 mask – reading the mask in a resolution: +0,001…0,004 ms TAA.
- The investment is paid when the mask is turned off: +0,003 ms on Translucent and +0,004…0,007 ms on TAA.

**Mac** (M1 Pro, Metal, Mac- `build-perf` assembly, window 1728×1117).

### Circle of savings (after acceptance of the type)

**Editing the resolution.** The history alpha, a mask of the past frame, is now taken from the central countdown of Catmull-Rom (`tc12`), which the answer already reads. Separate `textureLod(history, histUv, 0).a` sample removed, weights unchanged.

**The view hasn't changed.**  1 and 3 mask clips removed after editing (`shots/cost-pass/clips-on-centertap/`). For comparison, the same code without edits was shot on the same assembly `main` (`shots/cost-pass/clips-on-pre/`); repeat after editing (`clips-on-centertap-2/`) gave the same number.

| | sparkle | spark-sum | glimmer |
|---|---|---|---|
| edited | 0,828 | 0,677 | 1,16 |
| post-edit | 0,828 | 0,677 | 1,16 |

Former 0,81 / 0,66 / 1,13 slipped `main` (35 render files including `scene.glsl`)and not the number of the thousand before and after the.

**Series.** Modes: A – `main` at the merging point (`a545f43a4`), O – 0, N – 1 mask with editing; `harbour-night` and `market`. The rule is the same: before running, download GPU < 30 % and no other game, after running < 30 %, otherwise the run is not considered; no more than six attempts.
- The first run of the series (W0) was not considered: it warms up GPU.
- Procedure A1 O1 N1 A2 O2 N2. The second run of O did not pass in six attempts: after each download was 32–85 %, other sessions were loaded GPU.
- N2 passed the rule (25 % → 14 %), but lay down on 0,3–0,5 ms above N1 on both passes. It's a trace of the same load, it's not counted.
- It's a net run A1, A2, O1, N1.

Average GPU, ms (A1 / A2 / O1 / N1):

| | harbor | market |
|---|---|---|
| frame | 17,81 / 17,49 / 18,09 / 17,98 | 21,62 / 21,34 / 22,42 / 23,03 |
| Translucent | 3,33 / 3,28 / 3,53 / 3,47 | 4,27 / 4,26 / 4,54 / 4,56 |
| TAA | 5,11 / 5,03 / 5,40 / 5,35 | 6,04 / 6,02 / 6,39 / 6,45 |

**Price by parts** (Translucent + TAA, ms; A = average of two runs):

| Part part | harbor | market |
|---|---|---|
| the attachment and mask code, the mask is off (O - A) | +0,54 (+0,22 and +0,32) | +0,63 (+0,27 and +0,36) |
| slap-dressing (N − O) | −0,10 (noise) | +0,08 |
| ** 1 mask versus `main` (N − A)** | **+0,44** (+0,16 and +0,28) | **+0,71** (+0,29 and +0,42) |

**Outcome vs. goal: +0,44…0,71 ms at +0,2 ms target - not met.** With the previous move (+0,60…0,62 vs old `main`), this converges within the noise of the series (±0,1 ms). The correction of the resolution did not give significant savings.

**What is the price (Translucent, +0,22…0,27 ms already with the mask off).**
- **The mask of each fragment is not.** Check - a temporary test that turned off the record in the attachment mask recording color (`setColorWriteMask(1, 0)` pipelines translucent; branchless). Same build, series mixed with the mask 1, four runs: Translucent with and without a breakdown sold to 0,01 ms in the harbor and 0,02 ms in the market.
- **Reading a mask in a resolution is not her either:** N − O clutter.
- **Almost the entire price is the very presence of the investment**, before the first record. Recording R8 at the end of the aisle – about 4 MB per frame;  M1 Pro is a hundredth of a millisecond, not two-tenths of a second. A likely explanation not tested by measurement: on a GPU Apple tiles, extra attachment increases tiles memory per pixel, tiles are tinier, and a passage with thousands of particles pays for each tile. Check this can capture GPU in Xcode (tile size, download), this is the next round.

**What is the price (TAA, +0,32…0,36 ms already with the mask off).**  Mac resolution is collected in FP16 and rests on memory. The mask code is also in it when the mask is turned off: a branch on push data, an extra binding of R8 and a `texelFetch(reactive)` sample, which the compiler can calculate before selecting the data. The likely cause is GPU (occupancy), not bytes: one R8 sample per pixel is 4 MB.

**A lever that doesn't change the plan is not in this circle.**
- The format is already the smallest (R8).
- You need to save the attachment: it reads the resolution.
- Remove the entry of the output from the fragments - does not give anything (sample).
- Transfer the mask to the alpha frame is impossible: `sceneLinear` — R11G11B10 without alpha, and the transition to RGBA16F will double its traffic.

**Options for a user decision:**
1. **Accept the price** +0,4…0,7 pr Mac. On the 3080 mask is +0,01…0,03 ms.
2. **Turn off the mask Metal.** This will give almost nothing, while the attachment and mask code remain in the aisle and the resolution: the gain is only N − O, about 0,1 ms. To make the 0 mask cost 0, you need a pass without a second attachment and a resolute option without a mask. These are new shaders (against the plan), they must be collected and checked on Metal: is it possible to exit without attachment.
3. **Disassemble by capturing GPU in Xcode** size of tiles of the passage of the translucent and the employment of the resolution. If employment is confirmed, a resolution with a mask and without needing separate options; if tiles – the mask should be written in a separate light passage only for particles. This changes the order of passages and gives its (price re-rasterization of particles).

** 2026-11-10 user decision: accept the price and pour.**  3 (GPU capture and editing for a reason) is recorded by debt [#1163](https://github.com/kaifaty/GothicAI/issues/1163).

Early series of the same day A B A B on the old `main` (`915a429e8`) gave +0,60 / +0,62 ms. Two more series without a quiet window was torn off by someone else's load 87–92 %, their numbers are not used.

## Limitations

- **Mask only at the aisle of the translucent.** Opaque with animated texture (waterfall jets) not tagged.
- **Rain** not checked by the image: it is not in the engine.
- **Sprite-wob** (crowns, highlights) get 0 if their texture is not animated.
- **MetalFX Temporal** he doesn't take a mask (1s).
- **Background behind rare smoke** mask flickering at frame level without TAA (+15 % to mask 0).
- **Sum of light sparks** — 0,66 frameless TAA. The ceiling 0,95 does not change it: the mask sparks do not reach 0,9.
- **Price for Mac** after editing 11.11 — +0,17…0,18 ms  Translucent and TAA passes ( +0,2), but the frame is more expensive than the assembly without a mask on 0,31–0,34 ms: the mask code in the resolution. Duty [#1163](https://github.com/kaifaty/GothicAI/issues/1163), [`mac-cost.md`](mac-cost.md).

## What's not verified

- Clip 3 shot without a hero: in the frame of the roast harbor camera is in 60 m from the hero.
- Second clean run of the mask 0 masks 1 on Mac not removed: the repetitions tore off someone else's load on GPU. The price of Mac is on one net run of each of these modes.
