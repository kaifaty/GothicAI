# Cheap PCSS lamps: a study (4.11.2026)

 2 [schedule](../../../docs/graphics-plan.md) step, 2 step. Continues [lamp-light](../2026-11-03-lamp-shadows/README.md) and [step 2](../2026-11-03-lamp-shadows/step-2a.md). Cash pages ([step 2](../2026-11-04-vsm-cache/step-2b.md)) showed that the main price VSM on Mac Not pages, but a filter of lamp shadows in the `light.frag` ([analysis](../2026-11-04-vsm-cache/why-slower.md)).

## Goal

Soft shadows of lamps are three times smaller on Mac, and look like now. After that, VSM can be enabled on Mac by default a (separate step).

Price now - interior, M1 Pro, 2560×1440, `-vsm 1`, encoder intervals Metal ([step 2](../2026-11-04-vsm-cache/step-2b.md#price-for-mac)):
- lighting encoder (VSM sun and spot lamps) – 21,4 ms;
- when the pages are empty and PCSS comes out on the first check, 13,8 ms.

The difference ≈7,6 ms is the lower estimate of the filter price: even with empty pages, each lamp pixel makes a 4 sample. The exact price is compared with "a hard" shadow in one sample see ("Measurement first").

## The standard: what it looks like in life

- The shadow from the flame is soft, and softness grows with distance from the valve: the edge of the table at the leg is sharp, at the edge of the shadow from the table on the floor is blurred. Penumbra width w = S·(d₂ − d₁)/d₁: S is the size of the flame (candle ≈6 cm brazier50)cm d₁ distance from fire to damper d₂ — surface.
- The edges of shadows in life are flat, without grain. Grain, ripples and "boiling" penumbra when moving - a defect, not a sight.
- The flames sway, and the shadow with it (this is already there: Gothic lamps have animated radius). Trembling the penumbra itself with the fire is a separate task, not this one.

## How other projects handle this

- **Call of Duty: Advanced Warfare** (Jimenez, SIGGRAPH 2014). 8 poisson's disk samples with a turn to a pixel were poorly kept in motion. Solution: interleaved gradient noise (IGN): The pattern rotates pixels so that TAA averages neighbors. To each pixel in a few frames dialed different samples, IGN shifted to 5,588238 pixel per frame ([analysis IGN](https://blog.demofox.org/2022/01/01/interleaved-gradient-noise-a-different-kind-of-low-discrepancy-sequence/)).
- **Unreal Engine 5, VSM** ([documentation](https://dev.epicgames.com/documentation/unreal-engine/virtual-shadow-maps-in-unreal-engine)). Soft shadows – ray tracing on the shadow map (SMRT), at the Epic 8 rays per pixel, 4–8 samples per ray. Less rays - visible noise in the penumbra; it is then temporarily squandered and TSR. Zero rays: a hard shadow in one sample.
- **Godot 4.** Soft shadows of spot lamps - also samples with trembling. According to user complaints ([forum](https://forum.godotengine.org/t/how-to-get-clean-soft-shadows-in-godot-without-dithering-grain/120689)): with a wide penumbra and a small number of samples, grain is visible; TAA he hides it, but he washes it in motion.

The traps that follow from this:
- **TAA noise.** Smoothing on frames cuts off the story by the scattering of neighbors 3×3. Noisy penumbra inflates this scatter: in motion remains a plume, and on the newly opened pixels, the first frames show raw noise.
- **Wide penumbra.** The wider the penumbra in the teksels, the more samples you need for the same noise. Narrow takes one or four.
- **Without TAA, the pattern of personnel is impossible.** At `-taa 0` (CMAA2), the noise in frames is seen as flickering; I need the current fixed pattern.

## Current implementation in code

`shader/lighting/light.frag`, `omniShadow`:
- **Samples.** Up to 20 `textureGather` samples over 4 Texel: first 4 sample search for dampers, and if all 16 Texels agree (all illuminated or all in the shadow), the answer is ready.  4 search and 12 filter samples.
- **Price of one sample.** Each texel is compared to the receiver plane along its beam (`omniGatherFace`): division, `clamp` and displacement by 4 of the texel. The sample at the edge of the edge reads the neighboring edge: more reading `pageTblOmni` and recalculation `omniFace`.
- **Pattern.** Rotated in pixels IGN and still from frame to frame. No frame number in `SceneDesc`: `tickCount32` - milliseconds. The number of the frame should be added, for example, in free `mipPad0` / `mipPad1`.
- **Weak light** (`faint`, less than white 1/500 before tonmapping) solved by one sample.
- **How lamps are drawn.** Each lamp is a cube volume (`light.vert`, instances). The pixels outside the sphere are thrown to PCSS, so the filter is only counted for the illuminated pixels within the radius of the lamp, but for each lamp that touches them.
- **TAA.** It is on by default everywhere and on Mac too (`settings.taaEnabled`). Resolution - `shader/antialiasing/taa_resolve.frag`: cut-off by the spread of 3×3 in YCoCg, Catmull-Rom.
- **No maps on the pages of lamps**, lamp face – from 4×4 to 1×1 pages on 128 texels.

## Frozen first

Before changing the filter, spread its price on Mac, interior and night harbor, at intervals of encoders (`JIVAT_GPU_PASSES=1`), two runs per option mixed:
- **three-way:** current PCSS; "hard" shadow (one sample of `textureGather` in the center); `-vsm 0`. The price of the filter is the difference between the first and second;
- **counter** (measuring-switch vicariously):
  - the proportion of lamp pixels that come out after 4 samples;
  - average number of samples per pixel;
  - average number of lamps per illuminated pixel;
  - neighbouring-sided sample;
- **focus:** texture sampling or plane arithmetic. Verification – an option with the same sample without comparison with the plane (comparison with the depth of the receiver).

Without these numbers, it is not clear what the main lever is.

## Method: levers in order

1. **Number of samples by penumbra width.**  `filterR` is already known in Texels. If it is not wider than ≈1,5 texel, enough 1–4 samples: bilinear sample `textureGather` itself smooths the edge. Wide, bigger. The view does not change: in a narrow penumbra, 12 samples give the same as 4.
2. **Pattern by personnel under TAA.** Only when it's on TAA:
   - IGN with a shift to 5,588238 of the pixel per frame (frame number - a new field of the scene);
   - fewer samples: 4–6 search, 4–8 filter - pick up by clips.

   Without TAA – current fixed pattern and current sample number.
3. **Cheaper than the sample itself**, if the measurement shows an emphasis on arithmetic:
   - searching for flaps requires only the average depth of the flaps, not the exact bilinear weight;
   - do not read the table of the neighboring edge when the kernel is entirely on its (`homeOnly`).
4. **Early exit** — pick up the counters: for example, first 2 sample instead of 4, if this does not give errors at the edges.

Not in this step: the shadow of the lamps in half resolution (changes the device of the lighting passage), page mips, penumbral tremor with the flame.

## Acceptance

- **View is decided by the user** —  1920×1080 's "Now | is Cheap". In the clips:
  - hero walks past the candle (`walk-candle`) and past the brazier (`walk-brazier`);
  - turning the camera in the house with a candle (`interior-pan`) and the night harbor at the brazier (`harbour-brazier`);
  - plus still footage `interior-1..4`.

  See: the edges of the shadows are even in motion, without grain and plume; the edge of the valve is sharp, in the distance soft, as now.
- **Numbers are fences, not the goal:**
  - the price of the filter (the difference with the "hard" shadow) in the interior on Mac is not more than a third of the current;
  - the harbour and the market are no more expensive than they are now;
  - on a still camera after the descent of TAA, the frame differs from the current one no more than the noise of TAA, and the difference in neighboring frames in the penumbra is no more than the current one +10 %;
  -  Ryzen frame time within noise (test bench rests on the processor);
  -  TAA (`-taa 0`) picture and price – as it is now.
