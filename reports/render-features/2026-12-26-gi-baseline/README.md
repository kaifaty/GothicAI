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

## Plan and log

### Closed room, RTX 3090

Source `433d1dd43`, Linux, 640×480 offscreen at 5 FPS with a fixed 30 Hz bench clock. Use the same [camera](room.bench) for both builds. Set `OPENGOTHIC_RT=1`, `OPENGOTHIC_EYE=0`, `OPENGOTHIC_RENDER_PIPELINE=0`. Use `OPENGOTHIC_GI=1` for probes. For the reference set GI to 0, insert `toggle pathtrace` before the camera settles and wait 16000 ms instead of 10000. Both reference shots accumulated 481 frames. Each package passed the mod runner. The world manifests differed only in lamp X. Standalone runs reported missing base light presets and no connected AI service.

For quality only, apply [the capture patch](linear.patch) and set `OPENGOTHIC_LINEAR_SHOT=1`. The patch records the ambient pass in a cleared attachment or reads the accumulated PT target after skipping direct light at bounce zero. Files are little-endian RGBA16F in the working directory. Compare diffuse surfaces only. The regular GI screenshot still includes direct lighting, so do not compare PNG brightness. Restore the normal build before timing.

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
