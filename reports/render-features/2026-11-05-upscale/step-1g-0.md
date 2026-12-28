# 1 1 step: MetalFX Temporal price on our frame (5.11.2026)

Continues [ 1 study](README.md). MetalFX Temporal built-in behind the switch for measurement (`JIVAT_UPSCALE=temporal`, [register](../../../docs/features.md)), motion vectors - cameras only. Nothing changes by default.

## Outcome

- **MetalFX Temporal  M1 Pro roads.** At 50 %, it costs ≈5–6 ms per frame against the threshold ≈2 ms.
- **The picture with him is not cheaper than the current:** 21,2 js vs. 19,3–22,2 at "now" (75 %, TAA + MetalFX Spatial).
- **The frame is softer than full resolution:**  0,65 in the market and 0,88 in the interior vs. the fence 0,9. Shifting the mips almost nothing to do with: −2 / −1 / 0 give on the market 0,65 / 0,64 / 0,61. Softness gives itself MetalFX: it smoothes the fine texture of the stone.
- **The rule of the note further - his TAAU,** with Vulkan, with its measurement.
- **The rendering itself in 50 % pays off:** without MetalFX frame is 16,5 ms, ≈4 ms cheaper "now" in the interior with `-vsm 0`. This stock must be taken away TAAU.

## What's built in

- **Tempest.**
  - `Encoder::upscaleTemporal` and device-likeness `temporalUpscale`.
  -  RG16F format, only on Metal.
  - The object of the Upscaler is recreated only when changing sizes and formats.
  -  MetalFX encoders do not accept meters, so their line in the profile is the gap between adjacent passages ([performance.md](../../../docs/performance.md)).
- **Engine.** MetalFX stand-in TAA.
  - Camera vectors write `shader/upscale/motion_camera.frag`.
  - Halton (2, 3) on8·(output/input)²⌉ phase shifting log2(input/exit) − 1.
  - Bloom and tonmapping go in screen resolution; bloom mixes in tonmapping (`tonemapping.frag -DBLOOM`).
  - MetalFX accepts `sceneLinear` R11G11B10 as is, without a copy.
- **Displacement sign confirmed:** pixel-center minus sampling point. The still scene doesn't move. Three other signs shift the frame to 0,5–2 px.
- ** macOS 27 MetalFX Temporal is a neural network**: in the `_MFXTemporalScalingEffectV4`, MPSGraph stack and compiling under Neural Engine.
  - The first creation of the apskayler took more than a minute; then 0,47–0,7 s
  - Does GPU within MetalFX expect Neural Engine, unchecked: Metal System Trace will answer one frame.

## No switch, the frame is old

- **Interior:** 0 different pixels in all five frames, against main and against repetition.
- **Market:**  69 pixels, the biggest difference 4/255. This is the noise of the scene: two runs of one main gives a 0–198 pixels.

## Clarity and difference with 100 %

Still frames, `metrics.py`: clarity vs. 100 % and average difference with it.

| Variant | Market | Interior |
|---|---|---|
| MetalFX 50 % | 0,65, difference 2,58 | 0,88, difference 0,41 |
| "Current" 75 % | 1,35,  3,90 (difference over-lit sharpness RCAS + Spatial) | 1,56, difference 1,31 |
| 50 % TAA + Spatial | 0,98, difference 4,37 | 1,07, difference 1,22 |

- **Post-cut convergence.** In the market, clarity is growing slowly 0,56 → 0,55 → 0,58 → 0,63 → 0,65 for 0 / 0,1 / 0,5 / 2 / 10 s
- **Cuttings 1:1:** 100 % | " | 50 % TAA + Spatial | MetalFX via 10 c immediately after the cut, through 0,5 with and through 2 s
  -  `crops/market-{lamp,door,cobbles,arch,sign,stall}.png` files and `crops/interior-{beam,floor}.png`.
  - The cobbles in MetalFX are noticeably softer and 100 %, "and now".

## Cost

Interior, `-vsm 0`, drawable 3456×1918, `GPU mean` in MS.

| Variant | Clean runs | Runs next to other people's games |
|---|---|---|
| "Current" (75 %, TAA + Spatial) | 20,8; 22,2; 19,3 | 25,9 |
| MetalFX 50 % | 21,2 | 24,6–25,7 (five-run) |
| same 50 % without MetalFX (`JIVAT_GPU_SKIP=Upscale-temporal`) | 16,5 | 18,0 |

- **Interval MetalFX** — before the beginning of the fragments of the next pass: median 5,8 ms in the net run, 6,4–6,7 ms in the rest. Subtracting ≈4,7 ms.
- **What's out of frame:** TAA and its sharpness, 1,14 + 0,38 ms. Lighting is cheaper from 2,1 to 1,1–1,2 ms.
- **What's added:** camera vectors ≈0,1 ms.
- **What's more expensive in screen resolution:**
  - bloom - 0,61–0,71 ms fragments vs 0,40–0,43;
  - tonmapping with bloom - 0,35–0,38 ms vs. 0,13 + 0,27 at tonmapping and Spatial.

Mac the other sessions were divided: of the six MetalFX runs, only one is clean. There is no complete table on the market, forest, 67 / 75 % and `-vsm 1`: it is not necessary for a solution, MetalFX does not pass the threshold and in one place.

## Data

`/mnt/shared/gothic-ai/upscale/1g-0/`:
- `crops/` — cutting;
- `stills/` — run-up, `stills-metrics.txt`, `identity-*.txt`;
- `perf/` — 13  `perf.sh` runs, `perf1–3.log` magazines with intersection marks, `hang.sample.txt` - a sample of the long first creation of the upscaler.
