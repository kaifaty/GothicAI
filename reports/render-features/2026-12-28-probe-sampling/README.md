# Probe directions and lamp sampling

[Study #2849](https://github.com/kaifaty/GothicAI/issues/2849) on `7420534a39d0e423ed6e1987d0423d34bcf2743f`. The [previous study](../2026-12-28-probe-origin/README.md) found excess light before the spherical harmonic fit. Here we trace from the same receiver and its actual grid nodes, hold their weights fixed and rotate the 256 directions. We separately test lamp sampling and reference precision. All values below are exposed linear luminance in millionths. [RGB and Y by batch and rotation](measurements.csv) are in unscaled linear units.

## Direction and origin

Each row averages five stratified receiver batches. The two values in each cell are the shared production orientation and the mean of five rigid rotations. All use direct cosine integration at one bounce with an exhaustive sum of in-range lamps and the PT soft shadow model. Surface starts at the half-resolution receiver. Ideal moves to the grid with all front-facing nodes eligible. Grid applies the real BAD penalty and renormalizes. The last column spans the five rotated grid estimates.

| Mask | Surface | Ideal | Grid | Rotated range |
|---|---:|---:|---:|---:|
| Shelf | 2629 / 2661 | 3268 / 3386 | 3301 / 3408 | 3019–3907 |
| Wheel | 3984 / 4384 | 6585 / 5422 | 6607 / 5437 | 4818–6113 |
| Upper | 9226 / 7095 | 12673 / 7366 | 13080 / 7292 | 4249–10367 |
| Lower | 3947 / 3338 | 4698 / 3355 | 4807 / 3338 | 2231–3895 |

On the shelf the origin change (Ideal minus Surface) adds 726 on average across rotations. On the upper board it adds 3447 with the original directions but only 271 across rotations. BAD suppression (Grid minus Ideal) adds 407 there in the original orientation and averages −74 across rotations. Disabling BAD globally would therefore be a poor correction. A 1 mm surface offset changes the original means by at most 43. The unrotated upper grid value spans 12846–13286 over receiver batches. This is much smaller variation than changing the directions.

The original angular pattern is especially sensitive to lamps. On the upper board the hard lamp term alone falls from 11927 to a rotated mean of 6238. The direct grid experiment uses point estimates. Production averages the lamp footprint and has a smaller excess. Neither the finite rotation mean nor the surface replay is a converged reference.

## Lamp controls

The replay traverses the bounding boxes and probability tree together. It checks matching child pointers, stack bounds and completed lanes. On each common hit, all eligible lamps share the same random disk sample as the selected-lamp estimator. Hard uses the central ray. Visibility changes only the shadow test to a jittered ray. Cosine then uses the jittered direction for incidence. Removed sums the soft contributions from leaves with PDF below 0.001. Choice is the single-lamp importance estimate minus the exhaustive sum after cutoff. Rows tagged other include sky and sun.

| Grid, original directions | Hard lamps | Visibility Δ | Cosine Δ | Choice Δ |
|---|---:|---:|---:|---:|
| Shelf | 3317 | −19 | −1 | −117 |
| Wheel | 6610 | −10 | +4 | −54 |
| Upper | 11927 | +22 | −7 | −946 |
| Lower | 4139 | −15 | 0 | +678 |

Removed light was zero at CSV precision on the sampled surfaces and nodes. This result is local to these scenes. Single-lamp estimates fluctuate substantially. On the upper board the original choice delta ranges from −1919 to +524 over batches. The five rotated means average −1 there. A finite sample of this distribution can shift the result in either direction. The large orientation response persists with all lamps summed and hard shadows.

## Precision and coverage

Full-resolution PT records the original RGBA16F running mean and a side buffer summing the same samples in FP32 before division. Counts agreed with the renderer on all masks. The short and long series below use the same receiver batch for replay. Precision includes blending and rounding. Long accumulation in half precision can move the reference enough to matter in small comparisons. It does not account for the original excess.

| Mask | Short FP16 / FP32 | Long FP16 / FP32 | GI cosine full / batch mean |
|---|---:|---:|---:|
| Shelf | 2565 / 2570 | 2555 / 2567 | 3688 / 3699 |
| Wheel | 4256 / 4264 | 4298 / 4319 | 6389 / 6325 |
| Upper | 6238 / 6206 | 6094 / 6191 | 8964 / 9157 |
| Lower | 3009 / 2993 | 2967 / 3018 | 4139 / 4062 |

## Reproduction

Apply [replay.patch](replay.patch) to the specified revision. Use the [Windows protocol](../2026-12-26-gi-baseline/README.md#windows-performance-rtx-3080) with the stock Russian installation, empty content, native 1920×1080, RTX 3080, Vulkan, JIVAT_RT=1, JIVAT_EYE=0, JIVAT_RENDER_PIPELINE=0 and OPENGOTHIC_LINEAR_SHOT=1. Use the [route](../2026-12-26-gi-baseline/quality.bench) in a fresh process for every run. Each named directory contains a run/ working directory. Run [study.py](study.py) from their parent by its repository path with Python and NumPy.

1. Run **gi** with JIVAT_GI=1. Capture the half-resolution receivers, actual node flags, positions and weights, material and bilateral upsampling as in #2837. The analyzer rejects missing eligible nodes and fallback pixels. Fold per-pixel material, exposure and AO into the four tap weights and check reconstruction against the stored result.
2. Run `python study.py prepare 0`. Copy the three receivers files to **pt/run** and **ptlong/run** before launching them. Use JIVAT_GI=0 and insert `toggle pathtrace` before the first time command. For ptlong double all 12000 ms waits. Frame counts were 370/370/978 and 730/730/1712. Repeat the short route in **b1** through **b4**, each with its own prepare argument 1 through 4. Counts were 370/370/1061, 370/370/1269, 370/370/1273 and 523/498/1273. Use pt and b1–b4 for the five-batch averages, excluding ptlong.
3. Run `python study.py report`. Each batch samples 512 half pixels per view, split equally between the two board masks in the last view. Stratify by total pixel weight. Replay the exact same receiver and node positions for each turn. The sample uses the hit material mip and shadow model of PT, zero contribution for a secondary water hit, and a shared random stream per receiver and direction. It does not emulate GI hit quantization or footprint averaging. Changing orientation also changes the shadow jitter. The hard lamp control isolates direction sensitivity. The sampling batches reuse a single GI capture and the same five rotations, so their spread includes receiver selection and between-run changes in scene state. Even with identical inputs the upper grid at turn zero gives 13286 in pt and 13159 in ptlong with its longer waits.
4. For the [one-bounce GI pilot](pilot.csv), apply [turn.patch](turn.patch) on top of replay.patch. Run **turned** with the same settings as gi. Run `python study.py pilot` to compare both applied outputs with the FP32 PT captures.

## Stable orientation per node

Choose one of the six tested orientations by `probePositionKey(position) % 6`. The selection uses world coordinates, independent of frame and storage slot. Turn zero preserves the original sphere. Other turns use a seeded unit axis and angle and Rodrigues' rotation. The replay's per_node term selects the turn separately for each corner while retaining fixed weights. In the actual pilot tracing, hit lookup, relighting, integration, the debug view and the direct cosine check use the same rotated directions. The pilot allows BAD status and weights to change.

| Mask | Replay grid → per node Y | Applied Y error %, original → pilot | RGB error %, original → pilot |
|---|---:|---:|---:|
| Shelf | 3301 → 3456 | 42.15 → 37.16 | 37.93 → 34.35 |
| Wheel | 6607 → 5526 | 43.69 → 19.58 | 44.34 → 19.50 |
| Upper | 13080 → 6766 | 48.97 → 2.26 | 49.52 → 3.49 |
| Lower | 4807 → 3033 | 41.00 → 4.87 | 41.06 → 5.31 |

The applied columns use the short FP32 reference. Median absolute Y error fell from 42.92% to 12.23%, a 71.52% relative improvement. The long reference gives 42.08% to 11.87% (71.79%). The two board means are now slightly below PT. The shelf remains too bright. Its replay prediction and observed change differ in sign. This one-bounce pilot has one GI capture per variant and leaves the full production decision to separate checks. The eight diagnostic runs include two GI and six PT captures. None is suitable for timing.
