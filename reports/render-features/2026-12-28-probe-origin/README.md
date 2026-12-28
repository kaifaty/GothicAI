# Where the probe estimate diverges from one-bounce PT

[Study #2837](https://github.com/kaifaty/GothicAI/issues/2837), revision `4f4b7e4e768269f5e731e4d9f9b7f12761bb8e40`. On the four [matched receivers](../2026-12-26-gi-baseline/README.md#matched-geometry-rtx-3080), the excess persists when integrating the **same 256 rays directly** instead of fitting spherical harmonics. No evidence supports changing SH normalization, filtering out more probes or lowering the global GI intensity. Keep the renderer unchanged.

## Reconstruction

[Grid statistics](grid.csv) include both repeats. At each full-resolution pixel use the actual four bilateral weights, including the best-tap rule. For each half-resolution receiver, replay its eight hash lookups with the selected depth, normal, LOD and biased cell. Compare normalized front-facing weights before and after the validity test and BAD penalty. Aggregate with the full-resolution weights. [Example corners](nodes.csv) give all eight positions in cm, IDs, flags and both sets of normalized weights at the half pixel with the largest aggregate weight per mask. ID −1 would indicate an absent probe. The lookup records the actual slot position on a hit.

| Mask | Mean weighted distance, cm | Weight moved, % | Final BAD weight, % | Largest weight, mean |
|---|---:|---:|---:|---:|
| Shelf | 21.94 | 3.44 | 0.00021 | 0.626 |
| Wheel | 21.14 | 14.56 | 0.427 | 0.573 |
| Upper | 20.86 | 5.41 | 0.00071 | 0.556 |
| Lower | 21.71 | 10.84 | 0.00096 | 0.543 |

First run. Weight moved is half the L1 distance between the two normalized weight vectors. Both runs used LOD 0 throughout. No front-facing weight was missing, no sky fallback or best-tap substitution fired. BAD suppression redistributes weight even where little BAD weight survives. These statistics cannot bound its radiometric effect without individual corner intensities.

## Paired light estimates

[Linear RGB and Y](light.csv) use the same material, exposure, contact AO and upsampling weights for each reconstruction. In each probe let x be the cosine between the half-pixel normal and sample direction. Divide by the number of valid samples, skipping NoSample. The cosine integral weights radiance by 4 max(x,0). The equivalent L2 convolution uses 1 + 2x + 5(3x²−1)/8 from the addition theorem, with a nonnegative clamp per channel after summing each probe. Both read the very same packed RGB9E5 samples before temporal blending. The script checks the weighted stored result against the shader's ambient value with relative tolerance 0.002 and absolute tolerance 0.00002.

- **sh** is L2 minus cosine. **rear** isolates the signed L2 contribution from x ≤ 0 before clamping. **history** compares the stored coefficients with fresh L2, including precision differences.
- **sky** is the cosine contribution of misses. **renorm** compares the cosine mean with the same sum divided by 256.
- **spot** compares the cosine mean with a point-light estimate on the same hits, setting both ellipse radii to zero. This also changes reservoir probabilities and potentially the selected lamp. **sun_bias** isolates the 0.5 cm shadow-origin offset for sunlight with the point estimate held fixed.
- **ao** measures contact attenuation. **material** compares the final attachment with exposed diffuse times AO, including half-float rounding. These controls overlap and must not be added as independent causes.

Signed linear Y differences in millionths. The two numbers in each cell are the short and long reference pairings. GI also ran twice.

| Mask | Applied − PT | Cosine − PT | L2 − cosine | Spot − point |
|---|---:|---:|---:|---:|
| Shelf | +1087 / +1094 | +1122 / +1129 | −13 / −13 | +247 / +247 |
| Wheel | +1890 / +1838 | +2154 / +2100 | −224 / −223 | −593 / −592 |
| Upper | +3056 / +3319 | +2778 / +3041 | +285 / +285 | −3233 / −3233 |
| Lower | +1228 / +1316 | +1148 / +1237 | +83 / +83 | −821 / −812 |

L2 brightens the boards and darkens the shelf and wheel. In the first upper-board capture, the direct cosine estimate of 0.008964 already exceeds surface PT at 0.006186 and the [earlier ideal-grid PT](../2026-12-27-gather-repeat/README.md#paired-origins) at 0.006429. The corresponding lower values are 0.004139, 0.002991 and 0.003226. For shelf and wheel the cosine estimates were 0.003686 and 0.006408 versus surface PT at 0.002565 and 0.004255 and ideal-grid PT at 0.003417 and 0.005613 respectively. Ideal-grid PT used a different estimator, geometry sampling and revision. It gives scale only. In both upper captures the valid sky-miss contribution to the cosine integral is zero. Changing the sun offset moves Y by less than 0.000001. The point estimate increases the upper discrepancy substantially. Removing spot integration would make it worse.

The data rule out L2 as the main explanation on these masks. They do not distinguish deterministic angular sampling from differences in visibility, materials and light sampling at secondary hits or quantify the light displaced by BAD suppression. [Follow-up #2849](https://github.com/kaifaty/GothicAI/issues/2849) covers those controls. No production candidate emerged, so the room, motion and quiet performance gates were not rerun. The diagnostic build is unsuitable for timing.

## Reproduction

Apply [audit.patch](audit.patch) alone at the revision above. It includes the capture changes, limits PT to two intersections and omits the probe feedback term. Use the [Windows protocol](../2026-12-26-gi-baseline/README.md#windows-performance-rtx-3080) and [quality route](../2026-12-26-gi-baseline/quality.bench) with RT enabled, eye adaptation off, pipeline recording off and OPENGOTHIC_LINEAR_SHOT=1. Use the stock Russian installation and empty content. All six game runs completed on RTX 3080 at native 1920×1080 with half-resolution ambient and contact AO enabled for GI.

Run each in a fresh process. Keep the files in a run/ subdirectory for each name below. Use Python with NumPy and run `python measure.py one two` from their parent with [measure.py](measure.py) at its repository path. The script imports the frozen game masks and excludes the nested wheel detail.

1. **one**, **two** use GI on. Alternate with **pt**, **ptlong** using GI off and inserting `toggle pathtrace` before the first time command. Double each 12000 ms wait for ptlong. PT accumulated 370/370/1275 and 730/730/1992 frames.
2. **ptlate**, **ptlatelong** move that toggle immediately after the final cam hold. Only the last shot is used, at 716 and 1436 frames. Upper Y was 0.006172 and 0.006079, lower 0.002988 and 0.002977. The longest normal run drifted down to 0.005935 and 0.002888. This changes the size of the residual but preserves its sign. The controls change both history and sample count. Do not treat either series as an exact converged reference.
