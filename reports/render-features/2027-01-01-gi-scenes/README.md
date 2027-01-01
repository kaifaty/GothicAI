# Indirect light in 24 game views

[Issue #3145](https://github.com/kaifaty/GothicAI/issues/3145) asks which probe errors remain visible after game postprocessing. The sample deliberately includes known problems. Its frequencies describe these views only.

## Reproduction

Use `f09390fd6` with Q and the [slab fix](../2026-12-29-gi-leaks/motion.md#slab-corner-on-production-q). Apply [receiver.patch](receiver.patch) in a disposable checkout and build Gothic2Notr for benchmarks. The patch repurposes the diagnostic PT pipeline. Do not use `toggle pathtrace` with it. The stock toggle exits before part of the normal postprocessing.

Run [scenes.bench](scenes.bench) twice with Gothic II, NEWWORLD.ZEN, seed 73013, Vulkan, RTX 3080, Windows, 1280×720 and no content overlay. Use these settings in both processes.

```text
JIVAT_RT=1
JIVAT_GI=1
JIVAT_GI_JUMP_RESET=1
JIVAT_LIGHT_FREEZE=1
JIVAT_EYE=0
JIVAT_RENDER_PIPELINE=0
```

Leave `JIVAT_SCENE_PT` unset for GI and set it to 1 for PT. Each view settles for 6.5 seconds and holds for 2.5 more before the first shot. Repeat after 500 ms of bench time. The cameras come from [GI reference](../../../scripts/bench/gi-reference.bench), [sunset](../2026-12-29-gi-response/sunset.bench), [low sun](../../../scripts/bench/streaming-shots-low-sun.bench) and [fields](../../../scripts/bench/crop-fields.bench). Both processes log frame, game time, PT shot index, listener position, forward vector and rain intensity. Require all 48 records to match except for the expected PT index. Position in the output CSV is the camera's listener point in cm. Time is the first shot's engine day clock, with the requested hour in the bench.

On each PT shot trace 32 independent cosine-weighted paths per opaque pixel from its rasterized position and normal, starting at bounce one. Replace only the diffuse probe term including its contact AO. Keep primary albedo, direct lighting, material and reflection handling, fog and the normal game screenshot pipeline on both sides. Eye adaptation is off. Exposure still follows the sky. Lamp animation is frozen. This estimates indirect light on a common visible surface. Secondary rays still depend on TLAS coverage, sampled materials, a small normal offset and PT's sky model. Dynamic geometry and transmission can differ. This is neither a complete path-traced image nor a measurement of temporal stability in play.

The PNGs measure a single-frame substitution with normal TAA (sharpness 0.75, mip bias −0.5). TAA inherits GI history from the preceding frames. This can hide differences relative to a continuously path-traced sequence. Check the linear pass before concluding that similar screenshots imply similar lighting.

The first PT run was discarded. Reusing the probe renderer did not populate the separate stochastic lamp tree required by PT. The corrected patch builds both structures on PT shots in `prepareLightsBvh`. GI shots follow the original path.

## Scoring

Run `python compare.py GI_DIR PT_DIR OUTPUT_DIR` with NumPy and Pillow. Each input contains the game log (`log.txt`), `bench.log`, shot PNGs and `run/indirect-N.rgba16f` saved before postprocessing. Keep the full captures and inspection sheets outside Git. Each overview shows GI on the left and PT on the right. Crops show both GI samples followed by both PT samples.

Apply Rec. 709 luma weights to the display codes. Average 32×32 cells over the two repeats per mode. The grid covers 1280×704, excluding the last 16 rows. A cell counts if the absolute GI minus PT difference exceeds both three display levels and three times the sum of the two within-mode absolute repeat differences. Large cells also reach ten levels. The CSV gives counts out of 880, coordinates and signed difference for the strongest passing cell (largest absolute difference if none pass), repeat noise and corresponding linear ambient pass values. That pass can also include shared material terms. Two repeats screen out obvious changes but cannot guarantee convergence. Check the visible extent and linear response before attributing a difference to GI.
