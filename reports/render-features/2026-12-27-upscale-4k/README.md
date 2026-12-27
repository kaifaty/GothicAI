# Reconstruction at 3840×2160 with ray tracing

> **Timing correction (#2726).** The original #2724 and #2725 whole-GPU
> costs, percentiles, overrun rates and cost matches are unreliable. The
> recording thread could charge the GPU span to a different attempt from
> its wait marker. This does not invalidate the image comparisons or CPU
> start intervals. See the [corrected queue trace](#queue-trace-at-fixed-input-2726).

Baseline for #2724, part of #2723. Compare output at equal input size first.
Then match TAAU to the nearest DLSS mode by the median cost of the entire GPU frame.
Use 0.40 ms (about 5% of the 120 Hz budget) as the tolerance for a near match.
Report the gap even when it exceeds this tolerance. The median alone does not establish 120 FPS.

## Reproduce

Engine `f1a8579a709e6b2b4d8b5f4537fa57f4c8cf5668`, Windows Vulkan, RTX 3080,
driver 621.47. Use the same game base and content throughout. Build RelWithDebInfo with
`OPENGOTHIC_ENABLE_FRAME_PROFILE=ON`, `OPENGOTHIC_ENABLE_APP_CADENCE=ON`
and `TEMPEST_BUILD_DLSS=ON` as in the [DLSS setup](../2026-12-22-dlss/README.md).
No frame generation or dynamic resolution. Ray queries, RT reflections, GI and
full motion blur at strength 1 on, VSM and async compute off. Keep the desktop
free for the whole series. The [launcher](../../../scripts/windows/upscale-4k.ps1)
calls the [Windows runner](../../../scripts/windows/run_perf_1440p.ps1)
in a fresh process for each tag. Use absolute paths and an empty output folder.
FFmpeg and ffprobe must be on PATH. The analysis uses Python 3.12, NumPy and Pillow.

```powershell
$tags = 'ataa','adlaa','ataau','adlss','ahalf','aperf',
        'bperf','bhalf','bdlss','btaau','bdlaa','btaa',
        'vtaa','vdlaa','vtaau','vdlss','vhalf','vperf'
foreach ($tag in $tags) {
    powershell.exe -NoProfile -File scripts/windows/upscale-4k.ps1 -Tag $tag -ExePath $exe -GothicDir $game -BaseDir $base -ContentDir $content -OutputRoot $out
    if ($LASTEXITCODE) { throw "Failed $tag" }
}
python scripts/bench/upscale_timing.py $out
python scripts/bench/upscale_quality.py $out
```

The [route](../../../scripts/bench/upscale-4k.bench) keeps seed 73013, dry weather,
fixed viewpoints and `ui on` for the final post-reconstruction image, following
[upscale-clips](../../../scripts/bench/upscale-clips.bench) and the movement/stop
control in [upscale-stop](../../../scripts/bench/upscale-stop.bench). Warm up for
10 seconds at the ship and 8 seconds at each other viewpoint. Each 5.5 second
sample starts with 0.7 seconds at rest. The ship camera travels for 4 seconds
and stops for 0.8 seconds. The forest and night port use camera turns, the market
uses a tracking camera on the walking hero. A turn blocks for its duration,
so its final four seconds of extra settling time are outside the sample. A named waypoint path can vary with
NPCs. Do not equate frames from ordinary cadence with individual lockstep frames.

| Tag suffix | Algorithm | Input |
|---|---|---|
| taa | TAA | 3840×2160 |
| dlaa | DLAA K | 3840×2160 |
| taau | TAAU | 2560×1440 |
| dlss | DLSS Quality K | 2560×1440 |
| half | TAAU | 1920×1080 |
| perf | DLSS Performance K | 1920×1080 |

## Timing method

`a` and `b` run in opposite order at normal cadence, with `perf sample` instead
of capture. [Timing analysis](../../../scripts/bench/upscale_timing.py) checks
exit, drawable, settings, input size and algorithm against the logs. Inspect the
NGX mode and preset 11 (K) and reject fallbacks. TAA uses the native render scale
and the TAA pass. Sum TAA markers including TAAU foliage, preparation and resolve
where applicable, or Upscale markers including motion, transitions, NGX and restore.
These are timestamp spans, including dependencies. Shared post-processing stays
in the total. Subtract `Swapchain-wait` once from the complete graphics span in
`frameprofile.csv`. The separate dynamic-scale timer already removes this wait.

Start intervals use consecutive submitted `begin_ns` values within each scene.
Fence polls consume time but do not count as new frames. Compare both the GPU
cost and the actual start intervals against 1000/120 ms. These are CPU frame
starts, not screen presentation timestamps. Use linearly interpolated P50 and
P95 per run and scene. Average statistics with equal weights. Spread is the
absolute difference between the two runs, not a confidence interval.

## Quality method

`v` records separately at 30 Hz. [Quality analysis](../../../scripts/bench/upscale_quality.py)
uses decoded RGB converted to Pillow L (0–255) before encoding the 1:1 motion grids.
Rows pair the two native modes, the two 1440p inputs and the two 1080p inputs.
Use common frames 26–135 inclusive, zero-based. Reject the frame for every mode
if any mode loses the feature. Per-frame results, joint acceptance and reasons
are in `quality/frames.csv`. Inspect the PNG overlays. Report coverage with each
metric. Use the median across accepted frames except for rope jitter.

- **Rigging.** On each of 201 rows (y 214–414), search x from y+2551 to y+2783.
  Locate the darkest pixel within 12 pixels of the median offset. The background
  is the mean of the two flank medians 10–15 pixels away. Report the median
  background minus peak contrast. Compute the centre weighted by positive luma
  deficit within ±6 pixels. Fit a straight line to x(y) per frame. Jitter is the
  mean absolute change of residuals over rows and adjacent accepted frame pairs.
  Break pairs at gaps. Reject offsets outside 12–220, contrast below 8, P95
  absolute fit residual above 3 px or median position difference from TAA above 3 px.
- **Tracking.** Search around the predicted horizontal turn using normalized
  cross-correlation with the TAA template from frame 70, sampled every sixth
  pixel. Reject a maximum on the search boundary (±40 horizontally, ±24 vertically)
  or a score below 0.55. Require correlation of at least 0.80 with the current
  TAA patch at the same coordinates in each mode.
- **Market.** Sample 22 vertical profiles across the right shoulder. Linearly
  interpolate 20%, 50% and 80% crossings. Report the mean absolute deviation of
  the midpoint from its two neighbours' average and the median vertical 20–80%
  transition width, in pixels. Reject weak (<20 levels), incomplete or displaced
  edges (>3 px) and require at least ten common adjacent triples.
- **Foliage and hair.** Report RMS of luma minus the four-neighbour mean,
  and correlation of that residual with TAA for the forest patch and the hair
  inset in the night port. Noise, compression and misregistration can affect
  both scores. TAA is a reference for correspondence, not ground truth.

## Comparison gates for changes

Keep the same preset, route, cadence and output. Compare the intersection of valid
frames and inspect rejected frames. Require a second unchanged capture before
claiming a quality gain. Demand a reduction in shoulder steps or rope jitter
larger than both 5% and the control repeat difference. Reject increased edge
width above 0.15 px, a drop in rope contrast or detail RMS over 5%, or a drop in
detail correlation over 0.05. Inspect halos, ghosting and recovery after the
camera stops even when the numbers pass. Flag GPU P50 or P95 regressions over
0.10 ms or the corresponding repeat spread, whichever is larger. Check interval
tails separately. Repeat inconclusive comparisons before choosing a default.

## Results on 2026-12-27

All 18 accepted processes exited 0 at 3840×2160. One earlier attempt stopped
before rendering on an obsolete base. Regenerate the base with the matching
`content-convert resolve` before the series. The game used local simulation, the
same fixed content and a 120 Hz cap. In all three passes the logs showed TAA
enabled, native scale 1 or the sizes above, TAAU with 18/32 phases, or DLSS
with 8/18/32 phases, the expected mode and preset 11. No NGX fallback appeared.
The NGX setting is a preset hint. The game log does not measure neural inference
in isolation. A pause before the first capture in `vperf` increased process
duration to 377 s. Each mode recorded 165/166/165/166 frames in scene order.

The earlier 0.325 ms match between TAAU 1440p and Performance K 1080p
is withdrawn. No equal-cost claim survives the timing correction. Even
TAAU 1080p has CPU start intervals on both sides of 8.33 ms under the cap.
This does not demonstrate stable 120 FPS.

### Motion

| Mode | Ship jitter px / contrast | Shoulder step / width px | Forest RMS / correlation | Night hair RMS / correlation |
|---|---|---|---|---|
| TAA | 0.151 / 22.75 | 0.134 / 1.320 | 1.609 / 1.000 | 8.648 / 1.000 |
| DLAA K | 0.273 / 24.00 | 0.109 / 1.178 | 1.612 / 0.534 | 2.904 / 0.591 |
| TAAU 1440p | 0.244 / 24.50 | 0.249 / 1.180 | 1.587 / 0.432 | 3.300 / 0.330 |
| Quality K | 0.284 / 24.25 | 0.120 / 1.204 | 1.553 / 0.439 | 2.833 / 0.408 |
| TAAU 1080p | 0.295 / 24.25 | 0.269 / 1.503 | 1.560 / 0.398 | 1.906 / 0.159 |
| Performance K | 0.333 / 24.75 | 0.110 / 1.300 | 1.508 / 0.395 | 2.420 / 0.308 |

Rigging, forest and hair retained 110/110 frames (109 consecutive rope pairs).
The shoulder retained 36/110 on the common mask. Changing background contrast
and occlusion limit this result to those visible edges.
Performance K reduces the step metric but moves the rope more than TAAU 1440p
at similar contrast. TAAU 1440p has higher fine contrast in foliage and hair.
Native TAA has a particularly strong hair residual. Do not equate this with
a proportional detail gain. These are single captures per mode.

Keep the raw profiles and source recordings outside Git. The local evidence
folder `.bench-out/aa2723/2724/quality/` contains the common frame list, overlay
checks and four motion grids named after the scenes. The Windows run folder
retains the input files under the tags above.

### Frame timing

**Historical data only.** Disregard whole-GPU columns and nearest counterparts.

Equal-weight means of per-run, per-scene statistics. Budget = 1000/120 ms. Intervals span consecutive submitted frame starts. GPU excludes Swapchain-wait.

SM clock, range of run medians including warm-up: 1695-1875 MHz.

|Scene|Mode|GPU / submitted a, b|Recon P50/P95 ms|GPU P50/P95 ms|Interval P50/P95 ms|GPU > budget %|Intervals > budget %|GPU P50 a/b ms|Spread P50 recon/GPU/interval, GPU P95 ms|Nearest counterpart (GPU P50 gap ms)|
|---|---|---|---|---|---|---|---|---|---|---|
|ship|taa|552/552, 559/561|0.377/0.380|9.179/10.728|9.665/11.289|100.00|99.73|9.007/9.351|0.014/0.343/0.279/1.872|dlaa (2.651)|
|ship|dlaa|440/440, 434/434|2.514/3.317|11.830/13.350|12.338/14.023|100.00|100.00|11.447/12.213|0.044/0.766/0.741/1.505|taa (2.651)|
|ship|taau|660/660, 660/660|0.527/0.531|5.679/7.058|8.336/8.870|0.00|50.15|5.691/5.667|0.001/0.024/0.008/2.248|perf (0.664)|
|ship|dlss|652/652, 621/621|2.399/2.638|8.189/8.609|8.651/9.582|35.99|69.51|8.000/8.379|0.030/0.380/0.407/0.334|taau (2.511)|
|ship|half|660/660, 660/660|0.428/0.431|4.445/4.699|8.332/8.761|0.00|49.85|4.431/4.458|0.000/0.027/0.004/0.031|perf (1.898)|
|ship|perf|660/660, 660/660|2.315/2.367|6.343/6.646|8.334/8.840|0.00|50.15|6.336/6.350|0.001/0.014/0.014/0.001|taau (0.664)|
|forest|taa|398/398, 401/401|0.397/0.529|13.100/14.619|13.621/15.261|100.00|100.00|12.814/13.387|0.018/0.574/0.319/1.442|dlaa (2.591)|
|forest|dlaa|336/336, 331/331|2.604/3.328|15.691/17.349|16.236/17.988|100.00|100.00|15.189/16.194|0.047/1.006/0.789/1.204|taa (2.591)|
|forest|taau|583/583, 605/605|0.574/0.718|8.567/10.078|9.105/10.822|78.71|93.10|8.439/8.695|0.002/0.256/0.002/2.016|perf (0.074)|
|forest|dlss|512/512, 485/485|2.474/2.718|10.646/11.062|11.056/12.141|100.00|100.00|10.365/10.928|0.031/0.563/0.617/0.791|taau (2.079)|
|forest|half|661/661, 661/661|0.457/0.465|6.233/6.550|8.328/8.857|0.00|48.86|6.179/6.288|0.002/0.109/0.016/0.151|perf (2.408)|
|forest|perf|607/607, 603/603|2.409/2.468|8.641/9.060|9.112/9.861|93.96|95.86|8.599/8.683|0.005/0.084/0.034/0.090|taau (0.074)|
|market|taa|426/426, 436/436|0.392/0.789|12.006/13.812|12.475/14.444|100.00|100.00|11.811/12.201|0.015/0.389/0.305/1.412|dlaa (2.751)|
|market|dlaa|357/357, 352/352|2.606/3.719|14.757/16.826|15.217/17.407|100.00|100.00|14.374/15.139|0.040/0.764/0.734/0.857|taa (2.751)|
|market|taau|613/613, 633/633|0.579/0.723|8.110/9.884|8.648/10.551|32.21|67.81|8.064/8.157|0.005/0.093/0.014/1.615|perf (0.141)|
|market|dlss|533/533, 505/505|2.496/2.736|10.146/10.741|10.600/11.802|100.00|99.70|9.892/10.401|0.029/0.509/0.591/0.538|taau (2.036)|
|market|half|660/660, 660/660|0.457/0.462|5.748/6.353|8.339/9.056|0.00|50.08|5.722/5.774|0.001/0.052/0.096/0.249|perf (2.504)|
|market|perf|633/633, 633/633|2.427/2.478|8.251/8.835|8.686/9.609|35.23|72.78|8.250/8.253|0.005/0.003/0.003/0.015|taau (0.141)|
|torch|taa|480/480, 490/490|0.384/0.513|10.689/12.156|11.117/12.814|100.00|100.00|10.493/10.884|0.018/0.391/0.253/2.018|dlaa (3.038)|
|torch|dlaa|389/389, 373/373|2.551/3.212|13.727/15.302|14.236/15.995|100.00|100.00|13.036/14.418|0.077/1.382/1.213/1.035|taa (3.038)|
|torch|taau|663/663, 661/661|0.537/0.714|6.696/7.835|8.275/9.413|7.01|46.15|6.733/6.659|0.001/0.074/0.117/1.684|perf (0.420)|
|torch|dlss|590/590, 562/562|2.468/2.695|9.150/9.569|9.594/10.364|100.00|99.47|8.965/9.336|0.015/0.371/0.461/0.394|taau (2.454)|
|torch|half|661/661, 662/662|0.427/0.435|4.906/5.183|8.330/8.774|0.00|49.81|4.907/4.906|0.001/0.001/0.007/0.013|perf (2.209)|
|torch|perf|661/661, 661/661|2.390/2.452|7.115/7.386|8.343/8.736|0.00|51.29|7.115/7.116|0.000/0.000/0.009/0.023|taau (0.420)|
|all|taa|1856/1856, 1886/1888|0.388/0.553|11.243/12.829|11.719/13.452|100.00|99.93|11.031/11.456|0.017/0.424/0.289/1.686|dlaa (2.758)|
|all|dlaa|1522/1522, 1490/1490|2.569/3.394|14.001/15.707|14.507/16.353|100.00|100.00|13.511/14.491|0.052/0.979/0.869/1.150|taa (2.758)|
|all|taau|2519/2519, 2559/2559|0.554/0.672|7.263/8.714|8.591/9.914|29.48|64.30|7.232/7.294|0.001/0.063/0.034/1.890|perf (0.325)|
|all|dlss|2287/2287, 2173/2173|2.459/2.696|9.533/9.995|9.975/10.972|84.00|92.17|9.305/9.761|0.026/0.456/0.519/0.514|taau (2.270)|
|all|half|2642/2642, 2643/2643|0.442/0.449|5.333/5.696|8.332/8.862|0.00|49.65|5.310/5.356|0.001/0.047/0.021/0.096|perf (2.255)|
|all|perf|2561/2561, 2557/2557|2.385/2.441|7.588/7.982|8.619/9.262|32.30|67.52|7.575/7.600|0.003/0.025/0.010/0.013|taau (0.325)|

## TAAU silhouette experiment (#2725)

**Keep the original resolve.** Interpolating the history clipping bounds gave
a small shoulder improvement at 1080p input. It did not clear the repeat spread
at 1440p or improve rigging stability at either size. Fine foliage contrast
fell at both sizes. The experimental changes have been removed.

### What changed in the test

At engine `727054fb1e94e6ea6562c4fd2e1cfe598b07dc53`,
[prepare](../../../OpenGothic/shader/upscale/taau_prepare.frag) chooses motion
at the nearest depth in a 3×3 input patch and estimates visibility and a YCoCg
colour box. [Resolve](../../../OpenGothic/shader/antialiasing/temporal_resolve.glsl)
maps the jittered input position to a texel by flooring each coordinate.
That groups 1, 2 or 4 output pixels at 1.5× and four at 2× away from the border.
They share the same clipping bounds, motion and depth rejection even though
the history coordinates and current sample weights can differ.

For the comparison only, use bilinear clamp-to-edge for bindings 1 and 2
in [drawTaau](../../../OpenGothic/common/graphics/renderer_post.cpp). Read
the YCoCg box centre and half extent from the `.rgb` channels at
`pos/inSize` with `textureLod` at LOD 0
for clipping, before the existing extent multiplier. Keep point loads for
the packed motion, contrast and flags. This isolates the box contribution
without blending vectors across the silhouette or accepting rejected history.
Fully rejected history cannot benefit from smoother clipping. The change costs
two filtered reads per output pixel with valid reprojection, zero additional
render-target bytes and no new pass.

Use the same RTX 3080, RT settings and four viewpoints as above. Run TAA,
TAAU 1440p and TAAU 1080p, alternating stock and experiment within each mode,
then reverse both orders. Record separately with normal RCAS (0.75) and
repeat the stock TAAU captures. For the two TAAU sizes also record both builds
with `OPENGOTHIC_TAA_SHARPNESS=0`. This is a final-output control with sharpening
disabled. Blur and tonemapping remain active. Use one common mask across all
12 captures, including the same shoulder columns. The 1:1 motion grids and
paired measurements are in `.bench-out/aa2723/2725/compare/` outside Git.

### Motion results

Arrows run from stock to experiment. The repeat is a second stock capture.
33/110 market frames and all 110 frames elsewhere matched across the set.

| Input | Shoulder step px | Repeat px | Step without RCAS px | Width px | Width without RCAS px |
|---|---|---|---|---|---|
| 1440p | 0.2508 → 0.2333 | 0.2253 | 0.2207 → 0.2210 | 1.176 → 1.180 | 1.230 → 1.251 |
| 1080p | 0.2979 → 0.2816 | 0.2858 | 0.2717 → 0.2630 | 1.478 → 1.448 | 1.553 → 1.540 |

At 1440p the reduction of 0.0175 px is smaller than the 0.0254 px repeat
spread. At 1080p the 0.0163 px reduction just clears both 5% and 0.0121 px.
Without RCAS the 1080p change is only 0.0087 px and steps remain visible.
The 1:1 views of frames 71 and 118 still show a broken diagonal at the neck.
Only three frames had at least six common columns with flat flanks on both sides
(range ≤8 luma, contrast ≥30). Median peak overshoot relative to those flanks
went from 13.7 to 13.9% and 12.3 to 12.9%. No obvious new halo was visible,
but that sample is too small to exclude one.

| Input | Rope jitter px (repeat) | Mean absolute offset from TAA px | Contrast | Forest RMS / correlation | Hair RMS / correlation |
|---|---|---|---|---|---|
| 1440p | 0.2463 → 0.2464 (0.2432) | 0.424 → 0.418 | 24.50 → 24.50 | 1.579 / 0.436 → 1.540 / 0.452 | 3.319 / 0.332 → 3.306 / 0.325 |
| 1080p | 0.2943 → 0.2940 (0.2973) | 0.690 → 0.686 | 24.25 → 24.00 | 1.564 / 0.400 → 1.521 / 0.414 | 1.921 / 0.159 → 1.941 / 0.154 |

Offset is the median of frame means over the 201 rope rows. Changes in jitter
are smaller than the repeat differences. Foliage RMS fell by 2.5–2.7% while
correlation rose slightly. This is within the 5% limit but consistent with
some smoothing. There is no comparable loss in the hair sample.

### Stop and reveal controls

For #2390 regression coverage, append two shots to the capture route. Use
`motionblur off`, noon and the initial ship pose after a cut and the same
warm-up. Record 700 ms still, `cloth camera-turn 40 400`, then
`cloth camera-turn -40 400` without a cut and wait 2200 ms. For the second
shot cut to [mv-a-walk](../../../scripts/bench/motion-vectors-clips.bench)
with `walkmode run`, UI on and 3200 ms of recording. Compare against native
scale with `OPENGOTHIC_TAA=0` and upscale off (CMAA2, no temporal history).

The camera returned at frame 46. No rope losses in the next 67 samples.
Compare a fixed 31-pixel profile around each row's reference rope centre
with its own last-15-frame median. Count frames to three consecutive RMS
errors within the last 15 frames' P95 plus one luma level. At 30 Hz, TAAU
1440p took 16 → 16 frames, 1080p took 24 → 25, native TAA took 4 → 3 and
CMAA2 took one. There is no faster recovery.

In the pass, sample alternate rows and columns in the 2560×1120 patch at
(640,560). Select reference pixels changing by >20 luma levels in one frame
and staying within 12 of their new value for six more. On 50 usable frames
project the signed output error onto the old-minus-new reference contrast,
dividing the dot product by the squared contrast norm. Take the median
percentage per offset. The initial values were 11.2 → 10.3% at 1440p and
10.2 → 10.7% at 1080p. All were below 10% at offsets 1–6. The boot crops
(frames 56–63) still show local patterned remnants on revealed ground.
The aggregate cannot rule out local trails. This comparison does not resolve
the visibility and motion-vector investigation in #2390.

### Frame cost

**Historical data only.** Disregard whole-GPU columns and deltas. The decision
to reject the change stands on the motion and contrast results above.

Milliseconds, equal weights and opposite orders as above. Scene rows show
experiment minus stock. Repeat variation and the unchanged native control
limit interpretation of whole-frame deltas.

| Input and scene | Reconstruction Δ P50 / P95 | GPU Δ P50 / P95 |
|---|---|---|
| 1440p ship | +0.017 / +0.018 | +0.035 / −0.408 |
| 1440p forest | +0.023 / +0.020 | +0.112 / +0.124 |
| 1440p market | +0.017 / +0.017 | +0.008 / +0.081 |
| 1440p night | +0.021 / +0.171 | +0.373 / +0.388 |
| 1080p ship | +0.012 / +0.013 | +0.026 / +0.038 |
| 1080p forest | +0.012 / +0.009 | +0.086 / +0.198 |
| 1080p market | +0.013 / +0.013 | −0.071 / −0.128 |
| 1080p night | +0.014 / +0.015 | +0.014 / −0.141 |

| Input | Reconstruction P50 / P95 | GPU P50 / P95 | GPU Δ P50 / P95 | Stock repeat spread GPU P50 / P95 |
|---|---|---|---|---|
| 1440p | 0.552 / 0.566 → 0.572 / 0.623 | 7.188 / 7.793 → 7.320 / 7.840 | +0.132 / +0.046 | 0.288 / 0.292 |
| 1080p | 0.444 / 0.490 → 0.457 / 0.502 | 5.439 / 6.179 → 5.453 / 6.170 | +0.014 / −0.008 | 0.250 / 0.569 |
| Native TAA | 0.389 / 0.392 → 0.386 / 0.389 | 11.423 / 11.922 → 11.143 / 11.659 | −0.280 / −0.263 | 0.033 / 0.041 |

The 1440p night reconstruction P95 moved by 0.171 ms with 0.355 ms
between the experimental runs. Native TAA also moved by 0.280 ms on the
whole GPU despite identical FP16 and FP32 native resolve SPIR-V on Linux.
Both TAAU binaries differed. Both builds passed 244,850 assertions in
`gothic-taa-test`. The control images are not bit-identical. Native mean
absolute luma differences across the 110 frames were 0.51, 1.02, 1.26 and
1.91 for ship, forest, market and night. Do not attribute the full GPU change
or small image differences to the clipping change alone.

## Queue trace at fixed input (#2726)

Apply the #2726 profiler fix to `f516b48120954a53cd33e1352ceea365a6a2ccdf`.
Repeat the normal-cadence route above once per tag in order
`ataau`, `adlss`, `ahalf`, `aperf`. Use the
same GPU, driver and settings. Capture Windows DxgKrnl events (Base, Resource
and HardwareSchedulingLog, mask `0x4000041`, level 5, performance counter clock)
from before each process starts until it exits. Filter devices by process ID,
then follow device → context → hardware queue where available. Packet events
may be emitted by another process. These four traced runs are diagnostic. There is no corrected untraced repeat here.

The measurement build added two graphics markers around `newChunk()` in
[`upscaleTemporal`](../../../OpenGothic/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.cpp).
`Upscale-restore` ends before the switch, `Upscale-chunk` spans the switch
and `Upscale-next` ends at the next normal marker. To reproduce the alignment,
enable `VK_EXT_calibrated_timestamps` and sample
[device and QPC clocks](https://docs.vulkan.org/refpages/latest/refpages/source/VkTimeDomainKHR.html)
together in `VFrameProfileQueries::completeTimes` after reading the graphics
queries. Join on the attempt's CPU `begin_ns`. Add the GPU offset from
`frameprofile.csv.gpu.csv` to
`100 × QPC + (ticks[0] − calibratedDevice) × timestampPeriod` in ns
(10 MHz QPC). Check the full tick span against `gpu_ns` before using the pair.

### Resource dependencies

- [Motion preparation](../../../OpenGothic/common/graphics/renderer_post.cpp)
  draws a low-resolution motion field from depth and object motion.
  `Upscale-temporal` includes the pending resource-state flush and depth
  transition to shader read. The output stays in general layout.
- [NGX](../../../OpenGothic/lib/Tempest/Engine/gapi/vulkan/vdlss.cpp) wraps
  existing image views and records one evaluation in the current buffer.
  The fallback blit is only on failure. Returning depth to its normal layout
  orders subsequent depth reads. The feature is reused while input stays
  in range with the same output, mode and depth convention. The device idle
  wait in `ensureFeature` is on replacement. History reset alone sets `InReset`.
- Starting a fresh command buffer invalidates cached bindings after NGX.
  The allocator reuses retired buffers. The switch records no CPU wait or
  queue submission. With async compute off the [submit path](../../../OpenGothic/lib/Tempest/Engine/gapi/vulkan/vdevice.cpp)
  groups the buffers before the first swapchain use separately from the
  acquire-dependent group in one graphics submit call.

### What the trace establishes

**Keep the synchronization.** No extra submission, image copy, feature
recreation or host wait was found at the NGX boundary in steady state.
Each DLSS process logged a single creation (127 ms Quality, 56 ms Performance).
SDK initialization itself took 2.00–2.59 seconds at startup across all four
processes, including TAAU. It is outside the sample.

The first four traces exposed a profiler bug. On TAAU attempt 2232 the
swapchain marker alone ended 8.071 ms from the start, beyond the reported
7.866 ms total. Passes used the recording thread's adopted attempt while
the total used the main thread's current attempt. The [recorder](../../../OpenGothic/common/frameprofile.cpp)
now uses the same context for both. The delayed submission check in
`gothic-frame-profile-test` failed before the fix and passed afterwards.
The 4K analysis rejected all four original traces and accepted the four
replacements. The numbers below use only the replacements.

GPU P50 / P95 in ms after removing `Swapchain-wait`, including auxiliary
submissions counted by the profiler. Each cell represents one run.
Use these to locate costs, not to choose a default or claim a repeatable gain.

| Input | Ship | Forest | Market | Night |
|---|---|---|---|---|
| TAAU 1440p | 5.808 / 5.949 | 8.351 / 8.695 | 7.989 / 8.497 | 6.801 / 7.005 |
| Quality K 1440p | 7.529 / 8.085 | 9.886 / 10.236 | 9.548 / 10.283 | 8.629 / 9.071 |
| TAAU 1080p | 4.399 / 4.620 | 6.198 / 6.792 | 5.668 / 6.216 | 4.932 / 5.447 |
| Performance K 1080p | 6.244 / 6.430 | 8.478 / 8.849 | 8.073 / 8.735 | 6.947 / 7.193 |

For queue alignment require a single timed graphics submission. This leaves
9,792 of 9,959 attempts. No ETW events or buffers were lost. Select the
node-zero hardware queue with the most type-zero DMA packets from the game.
Match the two non-present packets (event 178) during each `pipe_submit` to
events 450 and 451 by hardware queue and progress fence. Check that the first
packet's time window contains preparation of the final resolve through the
start of the first HDR consumer even allowing the reported clock deviation
(P95 at most 5.1 µs per mode). All 9,792 matched. These are scheduling windows.
They do not measure shader occupancy.

Mean of four scene medians in ms on this subset. Preparation includes the
earlier foliage pass on TAAU. Resolve is TAAU or the NGX marker. The tail
runs from the end of reconstruction to GPU end excluding swapchain wait.
Compute each sum per frame before taking medians.

| Mode | Matched / submitted | Prep | Resolve | Restore | Buffer switch | Next marker span | Reconstruction | Tail |
|---|---|---|---|---|---|---|---|---|
| TAAU 1440p | 2569 / 2604 | 0.226 | 0.326 | — | — | — | 0.553 | 0.820 |
| Quality K | 2186 / 2224 | 0.031 | 2.337 | 0.0027 | 0.0028 | 0.0041 | 2.378 | 0.718 |
| TAAU 1080p | 2480 / 2543 | 0.129 | 0.307 | — | — | — | 0.436 | 0.774 |
| Performance K | 2557 / 2588 | 0.020 | 2.320 | 0.0025 | 0.0028 | 0.0031 | 2.349 | 0.707 |

- Motion blur builds velocity and tile maxima before `MotionBlur-gather`
  reads the reconstructed image. This took 0.057–0.075 ms between reconstruction
  and gather. The resolve therefore gates gather and the remaining post chain.
  Async compute was off. The CPU submit interval of the next matched frame
  in the same scene can overlap this resolve (1.050 ms median for Performance K,
  zero for Quality K). Count the last sample of each scene as zero overlap.
  This interval includes possible CPU waiting.
- The median gap between the first packet's completion and the second
  packet's start, floored at zero, was 2.107 / 0 / 3.352 / 1.672 ms at the
  ship in table order. On the market all four medians were zero. The gap
  follows reconstruction, at the swapchain boundary. A longer resolve can
  consume time that otherwise falls inside the capped frame's wait window.
- [End-of-pipe timestamps](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdWriteTimestamp.html)
  include dependencies. The pre-NGX transition marker had zero median at both
  sizes. This cannot exclude a barrier cost inside the next marker. Neither
  queue packets nor these timestamps separate NGX kernels, intra-packet stalls
  and GPU pipeline overlap. Determining their shares requires a finer GPU
  trace. No removal or performance change is justified by this evidence.

## Choosing reconstruction at 1440p and 4K (#2730)

Windows Vulkan, RTX 3080, driver 621.47, commit
`ed437ee9aa6cd5865d13f249f4a29114ce46536e`. All five preceding changes
are present. Use the same build flags, RT reflections, ray queries, GI,
motion blur and [four shots](../../../scripts/bench/upscale-4k.bench)
as above. Fixed sizes, no dynamic resolution, VSM, async compute or frame
generation. The 26 processes ran in one exclusive session and exited normally.

- For each of the 12 SDK-enabled rows, run [the Windows runner](../../../scripts/windows/run_perf_1440p.ps1)
  twice with the indicated output width and height. For timing add
  `cadence normal` after `cheat god`, replace `rec NAME` with
  `perf sample aa/NAME` and `stop` with `perf stop`. For capture leave
  the route intact. This gives 12 timing runs and 48 separate 30 Hz clips.
  One sample per configuration supports a comparison on this card.
  It cannot establish a repeatable gain under the [change criteria](#comparison-gates-for-changes).
- Set `OPENGOTHIC_TAA=1`. For TAA and TAAU use `OPENGOTHIC_UPSCALE=off`
  and `taau` with `OPENGOTHIC_RENDER_SCALE=1` and `0.6667` respectively.
  For `dlaa`, `dlss`, `dlss-performance` and `dlss-ultra` leave scale unset.
  Use `OPENGOTHIC_DLSS_PRESET=K` or `0` for the library choice.
  With `OPENGOTHIC_DLSS_LOG=1` the Super Resolution log confirmed M for
  Performance and L for Ultra Performance on this installation. Zero
  requests the library default and does not guarantee a particular model.
- Run each timing-only control once from the same source with `TEMPEST_BUILD_DLSS=OFF`.
  Request native TAA at 1440p and plain `dlss` with the fixed 0.6667
  override at 4K. The latter preserves a reduced input for the fallback.
  Check the selected backend, actual input and drawable in the log.
  A fallback alone does not force a particular scale.

### Frame delivery

Use the [corrected timing method](#queue-trace-at-fixed-input-2726).
Subtract `Swapchain-wait` once from total GPU time. Count the resolve
markers inside that total. The native TAA marker excludes work fused into
tonemapping. Inspect each submitted frame for one reconstruction path,
including the preparation and restore passes where applicable.
Report the arithmetic mean of four scene percentiles, in ms, with
linear interpolation within each scene. The 120 Hz budget is 8.33 ms.

Record [PresentMon 2.6.1](https://github.com/GameTechDev/PresentMon/releases/tag/v2.6.1)
alongside timing runs only. Filter to the game process and use
`--v1_metrics --qpc_time --no_track_input --no_track_gpu`.
Convert QPC at 10 MHz and select events between the first and last
CPU present call starts per scene. Drop the first interval at each boundary.

Present uses consecutive event timestamps. Display uses
`msBetweenDisplayChange` for displayed frames. Each scene had a single
process and swap chain. The first and last calls only approximate the
capture boundaries. For example, 4K TAAU had 2,606 submissions and 2,604
in-window events. No in-window event had the dropped flag. A long display
interval can still occur. Count intervals over 12.5 ms (1.5 refresh periods)
across all scenes to expose missed refreshes hidden by P95. This diagnostic
threshold leaves the GPU target at 8.33 ms.

| Output | Mode | Input | Resolve P50 | GPU P50/P95 | Present P50/P95 | Display P50/P95 | Long / intervals |
|---|---|---|---:|---|---|---|---:|
| 2560×1440 | TAA | 2560×1440 | 0.175 | 7.098/7.415 | 8.332/8.431 | 8.334/8.379 | 16/2617 |
| 2560×1440 | DLAA K | 2560×1440 | 1.302 | 8.321/8.657 | 8.338/14.584 | 8.336/14.579 | 197/2439 |
| 2560×1440 | TAAU | 1706×960 | 0.260 | 4.771/4.966 | 8.332/8.424 | 8.333/8.373 | 0/2634 |
| 2560×1440 | Quality K | 1707×960 | 1.219 | 5.744/6.054 | 8.331/8.425 | 8.334/8.374 | 0/2634 |
| 3840×2160 | TAA | 3840×2160 | 0.377 | 10.878/11.361 | 10.428/16.750 | 10.422/16.706 | 676/1961 |
| 3840×2160 | DLAA K | 3840×2160 | 2.558 | 13.677/14.229 | 14.577/16.775 | 14.580/16.720 | 1061/1573 |
| 3840×2160 | TAAU | 2560×1440 | 0.547 | 7.113/7.469 | 8.333/8.442 | 8.334/8.381 | 33/2600 |
| 3840×2160 | Quality K | 2560×1440 | 2.433 | 9.355/9.818 | 8.349/14.652 | 8.340/14.614 | 374/2257 |
| 3840×2160 | Performance K | 1920×1080 | 2.385 | 7.942/8.363 | 8.336/12.554 | 8.336/12.517 | 124/2511 |
| 3840×2160 | Performance M (SDK) | 1920×1080 | 5.013 | 10.486/10.960 | 8.375/16.748 | 8.349/16.702 | 631/2000 |
| 3840×2160 | Ultra Performance K | 1280×720 | 2.280 | 6.092/6.450 | 8.332/8.420 | 8.333/8.368 | 0/2634 |
| 3840×2160 | Ultra Performance L (SDK) | 1280×720 | 3.546 | 7.593/8.204 | 8.530/14.071 | 8.337/14.637 | 293/2343 |
| 2560×1440 | TAA, SDK-free | 2560×1440 | 0.175 | 7.048/7.414 | 8.332/8.440 | 8.333/8.384 | 21/2613 |
| 3840×2160 | TAAU fallback, SDK-free | 2560×1440 | 0.555 | 7.355/7.731 | 8.335/10.502 | 8.334/10.451 | 86/2549 |

The timing profiles contained exactly one resolve family per submitted frame.
Both SDK-free controls completed without NGX initialization. The reduced
case logged the missing capability and used TAAU. These controls check
functionality. They cannot isolate the cost of linking the SDK.

**At the same 2560×1440 input for 4K output**, Quality K cost 2.242 ms more GPU
time at P50 than TAAU. The reconstruction markers account for a 1.886 ms
difference in medians. At 1440p the SDK rounded the input one pixel wider
than the fixed scale and Quality K cost 0.973 ms more.

**Matching frame cost.** No tested DLSS mode matched TAAU within 0.40 ms.
The nearest at 4K was Ultra Performance L (+0.480 ms), or Performance K
(+0.829 ms) if holding the preset fixed. The latter was slower in all four
scenes. TAAU GPU P95 reached 8.657 ms in the forest and 8.531 ms on the
market. Those two scenes accounted for 29 and 4 long display intervals.
The forest peaked at 25.05 ms between displayed frames. At 1440p native
TAA missed 16 refresh opportunities in the forest. Even a clean short
sample cannot establish sustained 120 FPS.

### Motion at the selected sizes

Use the [quality method](#quality-method) at each output independently.
Scale the 4K crop, tracking coordinates and travel by 2/3 for 1440p, rounding
crop origins to even pixels. Use 134 rows, a ±4 px rope centroid, 15 shoulder
columns and a 14×15 hair patch there. Keep the ten-triple minimum.
The ship, forest and night port each retained 110/110 frames per mode,
including 109 adjacent rope pairs. Lower jitter means less wobble.
Higher luma residual RMS can also mean more noise. The second value in the
last two columns measures correlation with native TAA.

| Output | Mode | Rope jitter px | Rope contrast | Foliage RMS / correlation | Hair RMS / correlation |
|---|---|---:|---:|---|---|
| 1440p | TAA | 0.115 | 23.50 | 2.94 / 1 | 9.69 / 1 |
| 1440p | DLAA K | 0.175 | 22.25 | 2.80 / 0.75 | 3.07 / 0.63 |
| 1440p | TAAU | 0.243 | 22.94 | 3.11 / 0.69 | 3.11 / 0.32 |
| 1440p | Quality K | 0.246 | 22.50 | 2.86 / 0.69 | 2.84 / 0.47 |
| 4K | TAA | 0.149 | 22.75 | 1.70 / 1 | 9.93 / 1 |
| 4K | DLAA K | 0.271 | 23.88 | 1.78 / 0.64 | 3.10 / 0.61 |
| 4K | TAAU | 0.245 | 24.75 | 1.72 / 0.58 | 3.31 / 0.30 |
| 4K | Quality K | 0.286 | 24.25 | 1.73 / 0.57 | 2.79 / −0.07 |
| 4K | Performance K | 0.331 | 24.75 | 1.68 / 0.53 | 2.37 / −0.03 |
| 4K | Ultra Performance K | 0.472 | 23.88 | 1.57 / 0.45 | 1.62 / 0.05 |
| 4K | Performance M | 0.122 | 26.25 | 1.86 / 0.56 | 1.93 / 0.00 |
| 4K | Ultra Performance L | 0.113 | 26.50 | 1.90 / 0.50 | 1.30 / 0.04 |

At 4K compare frame 70 in motion with 143 and 160 after the stop. The
rope remains continuous in the stopped samples, including Ultra Performance K
despite its motion jitter. Foliage shows fine speckling with TAAU, while
the smallest inputs soften the edges. At night the head tracks across modes
but the background differs between the native and reduced DLSS runs.
The hair inset passes the larger face match yet individual strands can
shift. Treat low hair correlations as inconclusive about reconstruction
alone. Native TAA shows distinct strands even after the stop.

The market walk varied between processes. At 1440p, 23/110 frames passed
for all four modes. Median shoulder step / width in pixels was 0.118/1.270
for TAA, 0.098/1.140 for DLAA, 0.234/1.177 for TAAU and 0.115/1.192 for
Quality. At 4K only 3/110 passed together. Even pairwise comparisons
retained just 3–4 frames. For example the Quality patch scored 0.566
against TAA at frame 70, below the 0.80 threshold. Leave the 4K shoulder
ranking open. The [earlier controlled experiment](#taau-silhouette-experiment-2725)
still gives no reason to adopt the proposed clipping change.

### Decision for this card

- **Detail at either size.** Keep native TAA. It held the rope better than
  the K modes and retained fine hair, although some high-frequency energy
  can be shimmer. Accept the 4K frame-time cost only with a lower frame-rate
  target. DLAA is an optional native alternative for smoother edges with
  headroom. It softened hair and cost more in both resolutions.
- **1440p with a tight budget.** Use TAAU for the most headroom. Quality K
  is a reasonable RTX option for a smoother moving shoulder at roughly
  one extra millisecond. Both showed more rigging motion than native TAA.
- **4K with a tight budget.** Start with TAAU at 1440p input. Expect softer
  hair and occasional long intervals. Quality K saves GPU time over native
  TAA, but misses the budget at this input. Performance K trades input
  detail for time relative to Quality and still loses to TAAU on cost and
  rope stability. Reserve Ultra Performance K for severe pressure where
  lost foliage and hair detail and a wavering rope are acceptable. Balanced
  remains an intermediate SDK size without a fresh measurement here.
- **Model choice.** Keep K as the existing hint. M and L held the diagonal
  better at the same respective inputs but raised median GPU cost by
  2.544 and 1.501 ms. Neither justifies a global switch. RTX 40 and 50
  were unavailable. Keep DLSS opt-in there and repeat both preset pairs
  on each target before changing policy.

Keep the [settings](../../../OpenGothic/common/graphics/renderer_settings.cpp)
and defaults unchanged. Choose native detail or reduced resolution for
performance. The built-in temporal paths work without a vendor SDK.
At reduced size enable `[INTERNAL] temporalUpscale=1` for TAAU where
it is not already enabled. On a capable build and device the existing
`dlss` choice replaces that resolve or native TAA. Keep model hints on
the bench. No new player controls or SDK distribution are needed.
Keep [dynamic scale](../2026-12-22-dynamic-scale/README.md) off by
default. Recovery improved but some transitions still exceed the 1.5×
interval limit. Use the [standalone and game checks](../2026-12-22-dlss/README.md)
separately for isolation and NGX shutdown.
