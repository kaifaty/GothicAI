# Near-field indirect lighting and probe updates

[Baseline #2662](https://github.com/kaifaty/GothicAI/issues/2662) for [#2661](https://github.com/kaifaty/GothicAI/issues/2661). Reference source `e15b82ad870e251c007aa657c9649668f5508a03` plus profiling changes. No change to probe scheduling or shading in the performance build.

## How it works now

[Probe allocation](../../../OpenGothic/shader/lighting/rt/probe_aux.comp) makes two lists every frame. The first schedules a subset of directions for existing probes. The second schedules integration into spherical harmonics, including newly lit probes. Neither list counts rays. New geometry traces have a separate counter. The sky slot can contribute to the lists but is excluded from the live population. Use steady segments for comparisons because readback trails the GPU by one frame slot.

The [profile](../../../scripts/bench/README.md) reads both list sizes from the existing indirect commands. `GI-Integrate` starts after relighting and request ordering. For historical comparisons combine this time with `GI-Lighting` within each frame. Keep `GI-Trace`, `GI-Ambient-Half` when used, and `AmbientLight` separate. Never add async work to the full-frame GPU interval. Disable frame profiling for normal play.

## Plan and log

### Baseline protocol

Use Vulkan, ray queries and `-gi 1` on RTX 3080 at native 1920×1080 with eye adaptation off. Pin the content set, camera, clock and random seed for each pair. The [cost route](perf.bench) visits the lit interior, two huts, market and forest. Warm each location for 10 seconds. Sample stationary views for eight seconds and follow the forest route at 500 cm/s. Check the actual drawable and render dimensions. Keep three complete runs in a single quiet reservation, outside builds, screenshots and video recording. Report per-run P50 and P95, their median and range for each view. Compare the same segment types and check thermal drift. Use [#2395](https://github.com/kaifaty/GothicAI/issues/2395) for queue attribution when available.

Revisit the [November cells](../2026-11-08-rt-revisit/step-2b.md#L1078) in a 4-row, 8-column grid (one-based). The shelf in `interior-night-2` and wheel in `hut-day-2` occupy row 2 column 8. The board in `leak-sun-day` occupies rows 3 and 4 column 1. Lock masks on the baseline and exclude objects absent from the reference, including the shelf vial. Record both unmasked and matched results. Do not select cells based on the candidate. Compare mean RGB in linear space before postprocessing, with the direct term removed at the first hit of the path tracer and a separate raster ambient pass. Check convergence with repeated captures. Avoid specular, sky, foliage and emissive pixels.

Use [gi-turn](../../../scripts/bench/gi-turn.bench) and [gi-decay](../../../scripts/bench/gi-decay.bench) for temporal controls. Inspect paired frames as well as the first frame back, final stationary flicker and settling within 10% of the final light above the noise floor. Document whether the time jump reset is active.

### Standalone control

From the repository root, stage each variant in a new directory on a test runner.

```sh
study=reports/render-features/2026-12-26-gi-baseline
python3 "$study/room.py" .bench-out/gi-room/red red
python3 "$study/room.py" .bench-out/gi-room/white white
```

Run the generated `empty_game` directories with `Gothic2Notr -window --game <directory> -nomenu -nointro`, engine-core and [room.bench](room.bench). Set the output directory separately for each run. These standalone packages use the SDK world builder and have no imported game files. A white point light moves between two authored positions 320 cm apart in otherwise identical geometry. Compare the red tint and contact shadows inside the 16 and 36 cm shelf gaps. These two endpoints do not measure motion latency.

### Decision rules before optimization

- Use absolute relative error of mean luminance and L1 error of mean RGB divided by the sum of reference RGB. Below the reference noise floor mark a region inconclusive. Use Rec.709 linear luminance weights. Only target regions whose baseline error exceeds both 15% and the repeat spread.
- For screen gather require a reduction of at least 20% of median absolute luminance error across confirmed targets and more than the baseline repeat spread. Reject regressions in individual matched regions above the larger of 2 percentage points and repeat spread in either metric. No new trails or loss of contact in paired clips.
- For adaptive updates require a reduction beyond baseline run spread in stable-view relighting plus integration. No steady-state flicker increase beyond repeat spread or one percentage point, whichever is larger. Allow at most one extra recorded frame of response delay beyond baseline spread. Track maximum probe age in the scheduler experiment.
- Cap the incremental screen work at 0.30 ms P50 over the optimized base. Final full-frame GPU P95 must stay within the original repeat spread per view. A frame budget of 8.33 ms applies to the whole renderer. If a target is missing or improvement is indistinguishable from noise, revisit the hypothesis before changing production defaults.

### Closed room, RTX 3090

Source `433d1dd43`, Linux, 640×480 offscreen at 5 FPS with a fixed 30 Hz bench clock. Use the same [camera](room.bench) for both builds. Set `OPENGOTHIC_RT=1`, `OPENGOTHIC_EYE=0`, `OPENGOTHIC_RENDER_PIPELINE=0`. Use `OPENGOTHIC_GI=1` for probes. For the reference set GI to 0, insert `toggle pathtrace` before the camera settles and wait 16000 ms instead of 10000. Both reference shots accumulated 481 frames. Each package passed the mod runner. The world manifests differed only in lamp X. Standalone runs reported missing base light presets and no connected AI service.

For quality only, apply [the capture patch](linear.patch) and set `OPENGOTHIC_LINEAR_SHOT=1`. The patch records the ambient pass in a cleared attachment or reads the accumulated PT target after skipping direct light at bounce zero. Files are little-endian RGBA16F in the working directory. Both GPUs logged giContactAo=1 and half-resolution ambient enabled. This measures the applied ambient term including contact AO. It cannot isolate the spherical harmonic approximation alone. Compare diffuse surfaces only. The regular GI screenshot still includes direct lighting, so do not compare PNG brightness. Restore the normal build before timing.

Pixel rectangles use a top-left origin, with width and height in pixels. Short (220,192,160,7) and wide (220,216,160,18) cover the two upper gaps. Back (300,110,100,35) covers the wall above them. Blue (355,84,20,6) and near (388,84,18,6) sample the ceiling seam and a neighbouring area. One shot per condition, without an estimate of repeat spread. These are exploratory controls.

| Lamp side | Region | GI Y | PT Y | Y error % | RGB L1 % |
|---|---|---:|---:|---:|---:|
| red | short | 0.14543 | 0.05186 | 180.5 | 199.6 |
| red | wide | 0.16545 | 0.07795 | 112.3 | 129.9 |
| red | back | 0.13469 | 0.05814 | 131.7 | 156.1 |
| red | blue | 0.08166 | 0.05485 | 48.9 | 79.4 |
| red | near | 0.09869 | 0.04813 | 105.0 | 131.7 |
| white | short | 0.07349 | 0.01284 | 472.3 | 532.9 |
| white | wide | 0.10424 | 0.02527 | 312.5 | 360.0 |
| white | back | 0.14214 | 0.04941 | 187.7 | 218.0 |
| white | blue | 0.09215 | 0.05041 | 82.8 | 118.3 |
| white | near | 0.12324 | 0.05918 | 108.3 | 131.9 |

The wall itself is overlit. Divide short by back to isolate contrast. With the light near white, this gives 0.517 for GI versus 0.260 for PT. Near red the ratios are 1.080 versus 0.892. A global multiplier cannot recover the local contrast. Three blue patches appear near the ceiling in both raster views. The central patch has more blue than green in the ambient buffer in both cases. Neither reference shows this reversal. Check the [zero-weight fallback](../../../OpenGothic/shader/lighting/rt/probe_ambient_common.glsl) and visibility before attributing the difference to probe spacing.

### Windows performance, RTX 3080

Three consecutive [runs](perf.bench) under one quiet reservation at 1920×1080 with the profile changes in `433d1dd43`. Use the [Windows launcher](../../../scripts/windows/run_perf_1440p.ps1) with an empty content directory, cluster LOD and far tiles on. Set RT and GI to 1, eye adaptation to 0. TAA, meshlets, async compute, half-resolution GI ambient, allocation stride 2, active dispatch and stable relighting were on. The camera script uses normal cadence. The first 800×600 smoke test is excluded. In this SSH session the launcher could not locate the window with EnumWindows. For these measurements the launcher's local copy enumerated the game process's threads with EnumThreadWindows, matching the PID and class Tempest.Window before applying the existing popup sizing. All three final drawables passed validation.

Medians of the three run statistics in milliseconds. “Update” is the median of per-frame lighting plus integration on async. The range is maximum minus minimum across the three P50s. Full [per-run data](timings.csv) includes both percentiles of all passes and counters. Use `samples_from_profile` in [perf_report.py](../../../scripts/perf_report.py) on each frameprofile.csv with the GPU sidecar. Each row gives the metric, percentile, three runs, median and range. The five segments had 1461/1412/1341, 1805/1734/1674, 1783/1763/1680, 2161/2103/2066 and 21784/20915/21157 samples respectively.

| View | GPU P50 / P95 | Frame P50 / P95 | Lighting P50 | Integration P50 | Update P50 / range | Async wait P50 |
|---|---:|---:|---:|---:|---:|---:|
| Interior | 5.470 / 5.874 | 5.656 / 6.209 | 0.171 | 0.426 | 0.597 / 0.069 | 0.485 |
| Hut | 4.319 / 4.731 | 4.376 / 7.029 | 0.331 | 0.513 | 0.846 / 0.024 | 0.455 |
| Leak | 4.225 / 4.630 | 4.408 / 6.115 | 0.449 | 0.528 | 0.981 / 0.034 | 0.605 |
| Market | 3.491 / 3.960 | 4.311 / 5.948 | 0.309 | 0.584 | 0.893 / 0.036 | 0.449 |
| Forest | 4.837 / 5.600 | 5.138 / 7.504 | 0.470 | 0.881 | 1.370 / 0.034 | 1.219 |

GI-Trace, GI-Lighting, GI-Integrate and GI-Ambient-Half ran on async. AmbientLight ran on graphics. Async wait includes other work. It cannot be attributed entirely to GI. Do not add these costs to GPU time. Loaded median SM clocks (utilization at least 70%) were 1875, 1800 and 1785 MHz. Peak temperatures reached 85.03, 85.44 and 85.66 °C. Repeat the same warmup and order for the candidate and check clocks before interpreting small changes.

Across static views the median number of newly traced probes was zero while 18,310 to 22,186 probes still updated per frame. Integration cost more than relighting in every view. The forest had 57,144 live probes, 59 newly traced, 36,492 relit and 36,580 integrated at P50. Preserve the separate integration of new probes when throttling stable updates.

### Temporal controls, RTX 3080

Use the profiling build in a separate reservation, 1920×1080 at 30 recorded FPS, pipeline recording disabled (`OPENGOTHIC_RENDER_PIPELINE=0`), eye adaptation off, jump reset off. Run [gi_compare.py](../../../scripts/gi_compare.py) with `--turn` and `--decay`. These clip measurements include tone mapping. They do not measure raw radiance. Flicker is the standard deviation divided by the mean per cell over the last 30 unsmoothed frames, including cells with mean above 0.002. Record the median and maximum. The settling test uses the script's 15-frame median, excludes highly variable end cells and tolerates the larger of 10% or three noise estimates.

| Clip | Eligible cells for response | Flicker median / max | Settling median / slowest |
|---|---:|---:|---:|
| Hut turn | 24/24 | 0.031 / 0.344% | See return below |
| Hut decay | 19/24 | 0.023 / 0.540% | 2.933 / 3.600 s |
| Cave decay | 5/24 | 4.482 / 18.691% | 8.367 / 12.833 s |

The hut turns at frame 30 and returns at 120. Comparing frames 29 and 120 gives median 0.9% and maximum 8.4% absolute cell change. The doorway, wheel and wall remain visible on the first frame back. No frame in the next two seconds met the 5% bound in all 24 cells against frame 29. Both 450-frame decay clips change at frame 30. The room and cave appear washed out at frame 45 and the night scene is visible at frame 449. At 2 s the median cell still measures 3.41× its final value in the hut and 15.56× in the cave. The cave has a visible fire and two cells failed the flicker test. This intentionally disables the normal reset on time jumps and cannot establish lamp response or normal time-jump behaviour.

Relative to the last 30 frames' mean rather than frame 29, all cells return within 10% on the first frame and remain there. Maximum error is 4.02% on that first frame and 0.42% on the last. The stricter sustained 5% bound holds from frame four. No dedicated turn attribution was available from [#2395](https://github.com/kaifaty/GothicAI/issues/2395).

### Matched geometry, RTX 3080

Use [quality.bench](quality.bench) for two GI runs and two PT runs with the same diagnostic settings as the room, at 1920×1080 with the Windows setup above. For PT insert `toggle pathtrace` just before the first time command. For the second PT run replace each 12000 ms wait with 24000 ms. Frame counts at the three shots were 370/423/709 and 730/827/1100. Both runs use the same seed. The longer wait also advances game time, so the spread can include lighting drift. All 12 buffers were 1920×1080. The comparison uses no postprocessed images.

In the 240×270 shelf cell the red vial and a small object entering from the left were visible only in raster. Exclude (1680,348,70,84) and (1680,480,34,50) in full-frame coordinates for the matched sample of 57,220 pixels. The wheel and plank silhouettes were present in both modes. Keep both board cells intact. Also inspect the 920-pixel patch (1766,380,23,40) on the wall under the spoke. Freeze these rectangles before testing any candidate.

| Region | Y error % runs 1 / 2 | RGB L1 % runs 1 / 2 |
|---|---:|---:|
| Shelf, full | 44.71 / 46.46 | 42.61 / 43.97 |
| Shelf, matched | 32.26 / 33.78 | 28.87 / 29.99 |
| Wheel, full | 41.30 / 42.88 | 41.92 / 43.52 |
| Wheel, wall detail | 75.70 / 76.68 | 76.53 / 77.61 |
| Upper board | 44.35 / 43.58 | 44.90 / 44.12 |
| Lower board | 38.63 / 37.17 | 38.66 / 37.17 |

All four primary targets (matched shelf, full wheel, two boards) exceed both 15% and the observed spread. Do not double-count the detail patch or the unmasked shelf. Check wall contrast and the room control independently. The larger error behind the wheel and in the tight shelf gap suggests a local visibility problem, but a common bias remains possible. Keep the existing time-jump reset and make sure the scheduler does not lengthen the decay tail.

The 15 game launches include five standalone runs (one diagnostic without a usable buffer), the discarded sizing smoke, three complete timing runs, four static comparisons and two temporal runs. Conversion and builds ran outside timing. No timings from the modified capture build enter the performance table.
