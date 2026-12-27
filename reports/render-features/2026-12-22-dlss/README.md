# NVIDIA DLSS on Vulkan

2026-12-22. Status: implemented, **off by default and not in ordinary builds**. It runs on an RTX 3080 under Windows, where it costs more than our TAAU ([results](#rtx-3080)).

## Goal

DLSS Super Resolution as an alternative to our TAAU on RTX cards, at the same internal resolution. The user chose it on 2026-12-22, knowing that it brings a closed library.

## What was already there

The MetalFX Temporal study left the whole path in the renderer: `Encoder::upscaleTemporal`, motion of the camera and objects, jitter with `8·(out/in)²` phases, mip bias `log2(in/out) − 1`, bloom and tonemapping at the screen's size. Vulkan only lacked the backend.

| Input | Ours | What DLSS wants |
|---|---|---|
| Jitter | the shift of the picture in input pixels, y down | the same: NVIDIA's Donut passes the offset it puts into the projection |
| Motion | from this point to where it was a frame ago, without jitter, in texture coordinates | the same direction, scaled to input pixels by `InMVScale` |
| Depth | 0 near, 1 far | the default, no `DepthInverted` |
| Colour | linear HDR before bloom | `IsHDR`, `AutoExposure` |
| Reactive mask | written for TAAU | not given: the guide (3.15) says not to use it with the current models |

## How it works now

Choose the mode before allocating scene buffers. On a supported Vulkan build with TAA on, `[INTERNAL] dlss` selects 0 (off, default), 1 (Quality), 2 (Balanced), 3 (Performance), 4 (Ultra Performance), or 5 (DLAA). The existing bench selector `OPENGOTHIC_UPSCALE` accepts `dlss`, `dlss-balanced`, `dlss-performance`, `dlss-ultra` and `dlaa`. Use `off` for the TAA control. A numeric scale override with plain `dlss` keeps the older diagnostic path. Named modes query NGX for their extent instead. DLAA always renders at the full size.

- [Renderer settings](../../../OpenGothic/common/graphics/renderer_settings.cpp) select the mode. [Viewport setup](../../../OpenGothic/common/graphics/renderer_scale.cpp) asks the device for the optimal and supported input sizes. Dynamic scaling keeps the existing discrete levels that fit the range in both axes. With no valid level it uses the fixed optimum. A requested mode change invalidates the NGX feature even if the old range includes the new size.
- [Scene globals](../../../OpenGothic/common/graphics/sceneglobals.cpp) select GI probe spacing from output dimensions. G-buffer sampling and HiZ still use scene dimensions. Previously dropping from 4K native to a 1080p input moved the first LOD boundary from about 6.3 m to 12.6 m, increasing the number of live probes. The native output is the reference for illumination. Check diffuse bounce, reflection lookups and light changes when evaluating a lower input.
- The GPU profile splits `Upscale-temporal` (setup), `Upscale-NGX` (evaluation), `Upscale-restore` (return to engine layouts), and `Upscale-motion` (input motion). These timestamps include GPU dependencies. They cannot attribute all the time inside NGX to inference. GI lighting also splits new probe relighting and integration. Include all three markers when comparing historical GI-Lighting costs.
- The existing [temporal tests](../../../OpenGothic/tests/taa_test.cpp) include the 24 and 72 phase sequences. Check the log for actual input size, mode, preset hint and any failure. With `OPENGOTHIC_DLSS_LOG=1` a reset also reports jitter, motion scale and pre-exposure. The shader supplies current-to-previous UV displacement without jitter. The engine's eye adaptation is already in HDR colour. There is no separate multiplier undone at tonemapping. The SDK still estimates exposure automatically.
- [`vdlss.cpp`](../../../OpenGothic/lib/Tempest/Engine/gapi/vulkan/vdlss.cpp) is the only file that includes the SDK. It asks NGX for the Vulkan extensions, creates the feature, moves the depth into the layout NGX samples and back, and evaluates.
- After the evaluation the recording goes on in a new command buffer, because NGX leaves its own pipeline and descriptors bound.
- One instance is made for the largest input that the dynamic scale may ask for. Smaller inputs then reuse its memory and history. A change of output size or an input outside the current range recreates the feature.
- Preset K is the default. The bench can override it with `OPENGOTHIC_DLSS_PRESET` for direct comparisons on the same input.
- Fallbacks. No build option, no card, an old driver or a missing extension: native TAA or our TAAU, and the reason in the log. A failed evaluation in the game: a plain enlarged frame, one line in the log.

## The proprietary SDK

NVIDIA's licence does not allow publishing the SDK outside an application, so nothing of it is in this repository. [`Dlss.cmake`](../../../OpenGothic/lib/Tempest/Engine/cmake/Dlss.cmake) downloads five headers, one static library and the 59 MB runtime from NVIDIA's repository, pinned by commit (310.9.16) and SHA-256. The option is off by default, and the packaging scripts do not ship the library.

Before a build with DLSS is given to other people, someone has to read the licence itself. As we read it, it asks for attribution and NVIDIA's marks (which need NVIDIA's approval), the notices of third-party code inside the library, user terms that protect the SDK, and a notification before a commercial release. This is not legal advice.

## Verification

Linux, software Vulkan (llvmpipe, 480×270, `OPENGOTHIC_MS=0`) with the validation layer.

- **The real SDK without an NVIDIA card:** builds, links, reports no DLSS, and TAAU draws.
- **A stand-in for NGX with the same entry points.** It checks sizes and flags, uses the images in the layouts the guide requires and enlarges the frame by a blit.
  - Six frames: sizes, motion scale, depth aspect and jitter as expected, history reset only on the first frame, everything released at exit.
  - Dynamic scale: 320×180 to 240×135 with one instance and no reset.
  - A failure at frame 3, a missing extension, a refused initialization and `OPENGOTHIC_DLSS=0`: the game goes on.
  - No synchronization or usage errors. The undefined-layout messages on the first frame also appear without DLSS.
- **Without the option:** 8 frames with TAAU at 2/3 are bit-identical to the renderer before this change.

Not checked: `VK_EXT_descriptor_heap` together with NGX.

## RTX 3080

Windows, MSVC build, real driver, 2560×1440, 2026-12-22.

- **It runs**, also with ray tracing, through world changes, saves and changes of the dynamic scale.
- **Speed.** On the market in motion at 2/3 of the frame the GPU takes 5.8 ms with TAAU and 7.1 ms with DLSS. The pass itself costs 1.65 ms. In the forest bench DLSS at 1/2 is 0.3–0.9 ms faster than TAAU at 2/3, and TAAU at 1/2 is 1.8–2.2 ms faster.
- **View.** Shadow edges and leaves are cleaner than with TAAU at 1/2, foliage is softer. Small bright details are damped: a torch flame is about 12 % darker than the reference. The cause was not found, `AutoExposure` is the first thing to check.

Open: a clip with a change of scale, and DLSS at 2/3 in motion.

## DLAA at native resolution

2026-12-26. Verify whether native reconstruction preserves thin ropes and moving foliage better than TAA within 8.33 ms. The same Vulkan DLSS selection now requests NGX DLAA for equal input and output sizes, with a fixed range. The existing preset hint also applies to DLAA. Use `OPENGOTHIC_UPSCALE=dlss` with `OPENGOTHIC_RENDER_SCALE=1` and TAA enabled. Verify `dlss: dlaa` with matching extents. At 2/3 scale the expected log is `dlss: quality`. Use `OPENGOTHIC_UPSCALE=off` at native size for the TAA control. Ordinary builds and defaults stay unchanged.

### Four-way check, 2026-12-26

Windows, RTX 3080, Vulkan, base revision `fd655729f` with the DLAA changes. Output 2560×1440, fixed inputs 2560×1440 (TAA, DLAA) and 1706×960 (TAAU, DLSS Quality), preset K, RT and asynchronous compute off. Same build and assets. The game log confirmed all input sizes, the drawable and both NGX modes in all three launches per method. No frame generation. The game used its local simulation without the AI service.

Median GPU work in ms, averaged over two passes per view. The last column gives the mean of the eight scene medians. Each scene has equal weight regardless of duration.

| Mode | Ship | Ferns | Market | Night harbour | Mean |
|---|---:|---:|---:|---:|---:|
| TAA | 4.985 | 6.897 | 6.811 | 6.833 | 6.382 |
| DLAA | 6.120 | 8.376 | 8.379 | 8.466 | 7.835 |
| TAAU | 3.564 | 4.745 | 4.598 | 4.652 | 4.390 |
| DLSS Quality | 4.528 | 5.694 | 5.571 | 5.647 | 5.360 |

The performance passes used normal cadence without video, first in table order, then reversed. Subtract Swapchain-wait from gpu_ns by attempt. Use frame start intervals for FPS. Count only the four marked samples in each run, excluding loading and warmup. The pipelines_10s load marker moved from 21.7 to 55.0 s for TAA and from 22.0 to 46.7 s for DLAA. The two runs' GPU means were 6.344 and 6.419 ms for TAA, 7.751 and 7.919 for DLAA, 4.384 and 4.396 for TAAU, 5.353 and 5.366 for DLSS Quality.

DLAA missed the 8.33 ms target in three views, averaging 113–114 FPS there and about 120 at the ship. Its market p95 reached 9.29 ms. The other three modes averaged about 120 FPS in each view. DLSS Quality saved 1.02 ms relative to TAA but cost 0.97 ms over TAAU. These numbers include the whole GPU frame. Native TAA also fuses some work into tonemapping, so the cost of separately labelled passes alone is not comparable.

Four separate fixed-step recordings used seed 73013. The comparison shows the first 165 frames per scene at 30 FPS, 936×472 crops at 1:1. The input labels indicate the height before reconstruction. TAAU showed conspicuous steps on moving ropes and shoulders. The NVIDIA modes softened hair and cloth detail while cleaning up the outline. The forest shot is close to moving ferns. The older harbourtorch command failed consistently, so the night view tests the face, crane and distant lighting only. No conclusion about a held torch or smoke.

On the right diagonal ship rope, measure frames 26–135 of each original clip. For each of 134 rows in the crop, locate the dark line, estimate sky luminance from both sides, then compute its luminance-deficit centroid over nine pixels. Fit a straight line per frame to remove camera motion. The mean absolute change in residual between adjacent frames was 0.083 px TAA, 0.151 DLAA, 0.207 TAAU and 0.232 DLSS Quality. This measures a single rope in compressed video. It is sensitive to contrast and reconstruction, and does not rank the whole frame. Retain the native TAA default. DLAA is optional for headroom, DLSS Quality trades some sharpness for GPU time, and TAAU has the lowest GPU cost.

Local evidence under `.bench-out/dlaa/` includes `video.bench`, `perf.bench`, `analyze.py`, `rope.py`, per-run logs and `analysis/{comparison.mp4,measurements.json,rope.txt}`. The isolated Windows task folder is `dlaa-e33c` under the runner root.

### Standalone validation, 2026-12-27

All 12 measured or filmed game sessions exited normally. One earlier attempt rejected an obsolete base before rendering. The island program contract passed. On the DLSS-enabled build the standalone island recorded the end of its 900-frame route twice but the process timed out during exit at 600 and 1200 seconds (124). With the same binaries and NGX loading disabled via `OPENGOTHIC_DLSS=0`, the full island check exited normally and passed (4 crossings, 14 loads, 5 unloads, no forbidden paths). This isolates an NGX-related shutdown risk in the standalone harness. There is no pre-change control for the SDK-enabled island, and the island did not request DLAA. Do not attribute this to the new resolve or claim clean standalone shutdown with NGX enabled.

### 4K with ray tracing, 2026-12-27

RTX 3080, Windows Vulkan, same revision and route as above with the mode-first changes. Output 3840×2160. RT reflections, GI and local light shadows, conventional sun shadow maps, async compute off. Fixed scale, two passes in opposite order without capture. Equal weight per scene and pass. GPU excludes swapchain wait. FPS uses measured frame intervals with a 120 FPS limit. The earlier baseline used the same route at 4K with RT and manually selected input sizes.

| Mode | Input height | Earlier GPU ms | GPU ms | FPS | Resolve ms | Rope delta px |
|---|---:|---:|---:|---:|---:|---:|
| TAA | 2160 | 11.40 | 11.35 | 85.9 | 0.39 | 0.140 |
| DLAA K | 2160 | 13.75 | 13.77 | 71.0 | 2.54 | 0.268 |
| TAAU | 1440 | 7.59 | 7.48 | 116.0 | 0.52 | 0.239 |
| Quality K | 1440 | 9.74 | 9.51 | 101.3 | 2.46 | 0.282 |
| Balanced K | 1253 | 9.03 | 8.65 | 109.0 | 2.44 | 0.289 |
| Performance K | 1080 | 8.22 | 7.79 | 114.8 | 2.41 | 0.327 |
| Performance M | 1080 | — | 10.87 | 88.8 | 5.08 | 0.116 |
| Ultra Performance K | 720 | — | 6.44 | 120.0 | 2.34 | 0.471 |
| Ultra Performance L | 720 | — | 8.15 | 113.2 | 3.65 | 0.106 |

The SDK returned the same three SR input sizes as before. Quality, Balanced and Performance K improved in both passes. TAAU varied from 7.70 to 7.25 ms with a cooler GPU in the second run. In Performance K the forest live probe count fell from about 39k to 16.5k, close to native TAA. Across the four scenes the three GI lighting markers together took 0.32 ms versus 0.63 ms previously. Grass now rotates the tangent directly and visibility rejects clusters before fetching foliage data. These stages and daytime shadows showed little consistent gain. Inactive sun maps clear once and save about 0.02 ms at night. Changes were measured together.

For Quality K, motion cost 0.032 ms, NGX 2.423 ms and restore 0.009 ms. The timestamps do not isolate inference or implicit waits. A separate dynamic Quality run switched from 1440p to 1080p once at a 7.5 ms target with one NGX feature and no immediate reset. No return transition was observed.

Nine fixed-step recordings, plus Quality K with blur off and the same control with reversed jitter. The rope measurement uses 201 rows and a 13-pixel centroid at 4K on frames 26–135. Disabling blur gave 0.281 px. Reversing jitter worsened it to 0.324 px and reduced contrast. M and L held this one diagonal well. Both 720p inputs lost detail around the moving character's shoulders and hair. Ultra Performance K reached 120 FPS on average in each view but market p95 GPU was 8.37 ms. Keep defaults unchanged.

All 30 route processes exited normally. The 900-frame standalone island passed separately with NGX loading disabled as above. Local evidence in `.bench-out/pipe4k/` includes the route files, scripts and `analysis/{measurements.json,stages.csv,details.txt,rope.txt,nine-4k.mp4,before-after.mp4}`.

### Windows island shutdown (#2728)

Reproduced at `7563386e5` on Windows Vulkan, RTX 3080, driver 621.47,
DLSS SDK 310.9.16. One RelWithDebInfo executable with frame profiling
and NGX for the paired tests. No DLAA or DLSS requested in the island.
Run the [standalone route](../../../docs/e2e.md#standalone-island) at
1280×720 with capture every two ticks and the original 600 s timeout.
For the off control set `OPENGOTHIC_DLSS=0` in the child's clean environment
after clearing inherited variables. For the on control leave it unset.
Use a fresh run directory each time.

All runs reached the end event at frame 900. Measure from the final
PNG write to process exit using UTC file and process times. The event
log finished within 10 ms of that write. Trace time below runs from
process exit to the end of parsing, including collection overhead.
The default build without the SDK is a separate control.

| Session | NGX | Last frame to exit | Exit to parsed ETW | Isolation |
|---|---|---:|---:|---|
| Service | On | Still waiting at +130 s, timeout 124 | 1.45 s from timeout | Failed |
| Service | Off | 174 ms | 3.52 s | Passed, 1079 paths |
| Service | No SDK | 144 ms | 1.12 s | Passed, 1101 paths |
| Desktop | On | 275 ms | 4.21 s | Failed |
| Desktop | Off | 179 ms | 3.84 s | Passed, 1084 paths |

At +7, +52 and +97 s the main thread was waiting in
`NvTelemetryAPI64!UninitializeTelemetry` inside the NGX Vulkan shutdown
called by `VDlss` during device destruction. At +52 s a telemetry thread
was in `WaitNamedPipeW` under `NvTelemetryBridge64!NvTelemetrySendEvent`.
The GPU idle wait had returned. No feature had to be released. The
runner was still waiting for the process and had yet to stop ETW.
No evidence justifies changing the order of device teardown, skipping
shutdown or extending the timeout.

For the desktop comparison, keep ETW in the original runner and start
only the measured process via a helper in the signed-in user's session
with ordinary user permissions. Trace the actual island PID and retain
the clean environment. This changes both the Windows session and the
launch token. The result does not identify which driver service or
permission determines availability of the pipe.

Even with zero lost ETW events, the desktop NGX run failed isolation.
The root process alone probed the system NGX model store, Windows
certificate cache and a user documents directory. The trace also
included unrelated build activity after child PID reuse. This inflates
the path count but does not explain the root process accesses.

**Acceptance uses two checks.** Run the isolated Windows island with
the default SDK-free build. An SDK build fails preflight with code 76
before launching the island. No file exceptions or timeout changes.
For DLSS, run the game on the Windows desktop. A 40 s market sample
with Quality K, RT reflections and GI logged NGX initialization, a
2560×1440 input for 3840×2160, feature creation and GPU work under
`Upscale-NGX`. The process exited with code 0 without a post-bench
exception. This verifies the supported launch contexts. It does not fix
the driver wait for a direct, unmanaged SDK run in Session 0.
