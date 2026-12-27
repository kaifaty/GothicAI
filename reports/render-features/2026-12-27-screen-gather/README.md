# Screen probe experiment

[Spatial test #2664](https://github.com/kaifaty/GothicAI/issues/2664) on `042ea60f8a1c4dce7e716f6b76e61feed15ea39d` follows the [frozen protocol](../2026-12-26-gi-baseline/README.md). The [integration experiment](../2026-12-27-gi-updates/README.md) is absent.

## Reproduction

Apply [pilot.patch](pilot.patch) to the specified commit in a test checkout. Keep the default half-resolution probe ambient, contact AO and async compute. Only that ambient path changes. End the opaque direct pass after sunlight and local lights. The compute pass samples the exposed direct scene color before ambient and sky, never its own output. Resume the framebuffer with preserved contents and add ambient once. The existing depth pyramid is useful for large jumps, but this test uses full depth at each of eight short steps to check the first crossing on thin shelves.

One RGBA16F texel per 4×4 block stores the sum of incoming radiances divided by eight in probe units and the fraction of accepted rays. At 1920×1080 this adds 1,036,800 bytes of image payload, excluding allocation padding, driver costs and diagnostics. There is no history. The representative is pixel (2,2), clamped at the image boundary. Trace eight fixed cosine-weighted directions from half a centimetre above each surface within 12 m. Stop at 45 cm, the screen boundary or the first depth crossing. Reject excessive penetration, back faces and incompatible half-depth. A single visible layer can miss a thin occluder between steps.

Estimate reflected light from the hit's direct output divided by exposure plus albedo times the existing half-resolution diffuse GI. As in the probe integration, cosine sampling cancels the Lambert normalization. The direct buffer can include view-dependent highlights and the second term inherits any probe bias. This is an approximation on diffuse surfaces. Limit each channel to four times the receiver's ambient times the hit fraction. Replace that fraction of the diffuse estimate only for compatible normals and depths. This replaces a share of the hemispherical average, without decomposing the original probes into directional radiance. A miss retains all of its original contribution.

For static measurements apply [capture.patch](capture.patch) on top and set `OPENGOTHIC_LINEAR_SHOT=1`, `OPENGOTHIC_RENDER_PIPELINE=0`. Use the baseline scenes, seed, camera waits and PT references. At each shot draw three isolated ambient outputs on the same buffers before normal composition. A is the original diffuse calculation. B applies contact AO to the retained part. C applies contact AO to both parts. These simultaneous controls share the reordered direct pass. The fourth comparison D rescales A per pixel to B's luminance, keeping A's chromaticity for nonblack pixels. Compare B and D to separate tint from brightness. Use `python3 compare.py red <shot-directory>`, repeat for `white` and `game` with NumPy. [The script](compare.py) includes mean reference RGB for the two 481-frame room captures and the first game PT sequence. Only the four matched game regions enter the median.

## Standalone room

RTX 3090, offscreen 640×480. Both lamp positions yielded 3.263% accepted rays across all grid cells including empty cells. 13.202% of pixels changed, 6.284% in the outer 16 pixels. In B, all pixels in cells with no accepted ray matched A exactly. One shot per endpoint per variant limits these observations to exploratory controls.

| Nearby wall | Region | A Y / RGB error % | B | C | D |
|---|---|---:|---:|---:|---:|
| Red | Narrow | 180.43 / 199.57 | 191.30 / 210.74 | 187.81 / 207.08 | 191.30 / 211.27 |
| Red | Wide | 112.27 / 129.87 | 113.42 / 131.01 | 113.29 / 130.88 | 113.42 / 131.11 |
| Red | Back | 131.68 / 156.15 | 132.05 / 156.53 | 132.05 / 156.53 | 132.05 / 156.56 |
| White | Narrow | 472.40 / 533.06 | 491.57 / 553.41 | 484.71 / 545.97 | 491.57 / 554.04 |
| White | Wide | 312.48 / 360.04 | 313.42 / 361.07 | 313.25 / 360.88 | 313.42 / 361.09 |
| White | Back | 187.67 / 217.98 | 188.13 / 218.46 | 188.13 / 218.46 | 188.13 / 218.48 |

With the white lamp by the red wall, the lower corner (190,335,20,16) brightened from 0.07084 to 0.08462. The top shelf edge (220,180,160,12) went from 0.14115 to 0.14447, with a 99th percentile absolute pixel change of 0.12020. The left 16 columns changed from 0.08309 to 0.08333. The corresponding means with the lamp by the white wall were 0.05272 → 0.06125, 0.09451 → 0.09567 and 0.07616 → 0.07626. The red wall showed a visible four-pixel pattern at the corners. The thin shelf still had large local changes despite its similar mean.

To isolate the feedback from the spatial cache, repeat with [direct.patch](direct.patch) over the pilot and capture patches. This removes reflected probe light from the hit estimate, retaining direct light alone. On the narrow gap by each lamp position B's Y error fell from 180.45 to 173.05% and 472.09 to 451.00%, respectively. But D reproduced the brightness benefit and differed from B by only 0.26 and 0.20 percentage points in RGB error. Across the two wide gaps, only 3.06% of pixels changed and the Y error fell by less than 1.6 points. Dropping higher bounces trades the original bias for lost light.

The blue ceiling patches predate B. In two further direct-only runs, replace `res.colorSum.rgb = probeShEval(sh0, norm);` in the zero-weight fallback in probe_ambient_common.glsl with `res.colorSum.rgb = vec3(0);`. The isolated A output for the blue rectangle moved from 0.08166 to 0.08167 with the lamp by the red wall, and from 0.09216 to 0.09215 with the lamp by the white wall. This argues against that fallback as the main cause. The sky contribution inside valid probes remains untested. See [#2693](https://github.com/kaifaty/GothicAI/issues/2693).

## Game captures

RTX 3080, 1920×1080. The order below is the original camera order. Columns A–C give Y / RGB errors in percent for the pilot with probe light at the hit. D shows RGB error alone. The detail is a subset of the wheel.

| Region | Changed pixels % | A | B | C | D RGB |
|---|---:|---:|---:|---:|---:|
| Shelf | 24.96 | 34.32 / 30.49 | 30.00 / 26.41 | 29.91 / 26.31 | 26.37 |
| Wheel | 16.85 | 41.85 / 42.46 | 39.56 / 40.16 | 39.51 / 40.11 | 40.11 |
| Detail | 60.87 | 81.32 / 82.29 | 68.64 / 69.62 | 68.62 / 69.60 | 69.52 |
| Upper board | 5.86 | 44.57 / 45.11 | 44.04 / 44.58 | 44.04 / 44.58 | 44.58 |
| Lower board | 63.72 | 38.17 / 38.21 | 24.99 / 24.90 | 23.71 / 23.63 | 24.99 |
| Median | | 40.01 / 40.33 | 34.78 / 33.29 | 34.71 / 33.21 | 33.24 |

Accepted ray fractions were 3.712%, 2.022% and 2.097%. The outer 16 pixels changed at rates of 7.526%, 7.027% and 8.198%. B matched A on every complete miss in both tests. Partial offscreen coverage still depends on the view. The upper board benefit was smaller than its 0.77 point baseline Y spread. On the lower board, restoring AO on the hit reduced Y error by another 1.28 points. Even there the gain from changing hue in B versus D was only 0.09 points in RGB.

With direct light alone at the hit, Y error went from 33.02 to 28.13% on the shelf, 42.08 to 39.49% on the wheel, 44.22 to 43.62% on the upper board and 38.54 to 18.22% on the lower board. Median Y error went from 40.31 to 33.81% (33.79% with AO on both). Median RGB error was 32.47%, compared to 32.46% for D. Each variant has one simultaneous triplet per view. A varies between launches, so compare each B against its own A.

## GPU measurements

Run the [baseline route](../2026-12-26-gi-baseline/perf.bench) on RTX 3080 in one quiet reservation at 1920×1080 with the same launcher sizing correction and settings. Use separate builds of stock (S) and pilot with the bounce (P), without the capture patch. Order S P P S S P. All six drawables verified. Loaded median SM clocks in order were 1860, 1785, 1785, 1755, 1770 and 1755 MHz. Peak temperature reached 85.88 °C. Process-external peak GPU usage was 2978 MiB on the first run and 2992 MiB on the rest. The counter cannot resolve the size of one attachment.

Use samples_from_profile in [perf_report.py](../../../scripts/perf_report.py). Sum Point lights, GI-ScreenGather (zero for stock) and AmbientLight on graphics per frame before computing percentiles. This includes the framebuffer break and resume within those markers. GI-Ambient-Half stayed on async. The [per-run statistics](costs.csv) give the median of three run percentiles in milliseconds. Spread is the range of stock runs. Do not sum queue timings with full GPU time.

| View | Gather P50 / P95 | Changed passes Δ P50 / P95 | GPU P50 S → P | GPU P95 S → P | P95 spread this test / original |
|---|---:|---:|---:|---:|---:|
| Interior | .116 / .119 | +.131 / +.103 | 5.437 → 5.574 | 5.834 → 6.070 | .147 / .591 |
| Hut | .119 / .121 | +.133 / +.135 | 4.349 → 4.494 | 4.774 → 4.913 | .105 / .399 |
| Leak | .121 / .123 | +.140 / +.141 | 4.279 → 4.591 | 4.685 → 4.847 | .156 / .398 |
| Market | .086 / .089 | +.090 / +.091 | 3.527 → 3.618 | 3.932 → 4.036 | .157 / .335 |
| Forest | .083 / .108 | +.097 / +.141 | 4.752 → 4.826 | 5.345 → 5.455 | .159 / .448 |

The changed passes fit 0.30 ms P50. Full GPU P50 rose by 0.311 ms in the leak view. Full GPU P95 deltas were within the original ranges but exceeded the tighter concurrent stock spread in the first three views. Clocks varied, so these deltas cannot all be assigned to the new shader. Fourteen launches comprise six room captures, two static game sequences and six routes.

## Decision

Stop before temporal accumulation. The median Y error reduction was 13.07% with the bounce and 16.12% without it. Neither meets the 20% requirement, including when AO covers both terms. The narrow gap got brighter with the bounce, and the same-luminance controls show little color benefit. History cannot correct this measured static bias on its own. The patches stay outside the build. GI off, IrrC, full-resolution ambient and non-RT selection remain unchanged. No motion stability or combined scheduler gain is claimed.
