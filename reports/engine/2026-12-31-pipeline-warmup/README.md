# Vulkan graphics pipelines on first use (#3307)

## How it works now

[Lighting](../../../Jivat/common/graphics/renderer_gi.cpp) can temporarily use a synthesized occlusion, roughness and metallic (ORM) buffer in a scene without material maps. Leaving that region switches the sun, ambient and point lights back to their baseline shaders in the same frame. A cold Vulkan driver can spend over a second creating those three native pipelines.

On the first continuous view with synthesized ORM, the renderer passes the selected baseline lighting pipelines and HDR and depth formats to [one worker](../../../Jivat/common/graphics/shaders_warmup.cpp). Camera cuts and the first view do not start the worker. The ambient pass supplies its own baseline variant, including the actual resolution chosen for probe lighting. The shared surfel ambient path has no alternate variant and does not trigger warmup.

[Tempest](../../../Jivat/lib/Tempest/Engine/gapi/vulkan/vpipeline.cpp) publishes each instance to the same cache used by draws. A draw can wait for its own pipeline during creation. Shutdown stops new work and joins the worker before the shaders are destroyed. The worker retains no world or framebuffer. There is no user switch. Unsupported layouts and backends, changes of settings after the first request and transitions in the opposite direction rely on normal first use.

## Plan and log

### Original catalogue experiment (#3307)

The original opt-in catalogue covered sky tables, material passes, lights, clouds and vegetation, with a two-second admission window and a limit of 16 creations. The following Linux observations apply to that experiment.

#### Method

The control used `38cbe6a76`. Both versions ran `streaming-flythrough` on Linux Vulkan with the same seven material overrides as [21.7](../2026-12-30-material-inputs/README.md), 640 × 480 offscreen and the shared queue's 15 FPS ceiling. Each pair started with separate empty Vulkan and NVIDIA shader cache directories. The second launch used the files from the first. The launcher recorded peak process RSS. Time to control uses process start from the Linux process table and the first submitted in-game frame in the idle loading state. This precedes some first-use work.

The predeclared limits are 5% additional time to control and 64 MiB additional peak RSS per cache state. Frame statistics here describe the two sampled routes after initial streaming settles. The shared host and frame cap preclude a performance comparison. The release decision required an isolated comparison.

`JIVAT_LOADPROBE=1` separates shader compilation and compiler wait from native creation. The shutdown graphics total covers the full process. The draw slow path counts the wait to acquire the instance mutex and synchronous builds. It excludes cache hits on the lock-free path. Worker time overlaps the draw thread. The private control trace identified shaders by stage sizes matched against the build's SPIR-V files and confirmed the selected passes in the renderer. The production trace includes stage identifiers and target formats.

#### Observations

| Run | Graphics creates / driver ms | Draw builds / slow ms | Worker builds / build ms | Compiler / wait ms | Control ms | Peak RSS KiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Control cold | 105 / 25,855.37 | 105 / 25,858.07 | 0 / 0 | 18,899 / 17,923 | 21,802 | 1,478,436 |
| Control warm | 105 / 89.14 | 105 / 92.08 | 0 / 0 | 182 / 0 | 5,919 | 1,455,224 |
| Catalogue cold | 105 / 25,758.93 | 95 / 23,466.55 | 10 / 2,294.07 | 19,174 / 18,138 | 22,248 | 1,533,352 |
| Catalogue warm | 105 / 119.83 | 92 / 117.95 | 13 / 4.11 | 159 / 0 | 4,864 | 1,475,840 |

| Run | 5 m/s p99 / max ms | 20 m/s p99 / max ms |
| --- | ---: | ---: |
| Control cold | 66.83 / 77.26 | 66.89 / 67.00 |
| Control warm | 67.78 / 84.31 | 66.87 / 67.00 |
| Catalogue cold | 66.87 / 75.43 | 66.84 / 68.57 |
| Catalogue warm | 66.85 / 79.74 | 66.86 / 67.00 |

The cold worker finished after 2,301 ms including its final driver call. The warm worker finished after 9.55 ms. Draw mutex acquisition took 0.017 and 0.020 ms in total respectively. The two catalogue runs had 366,474 and 366,138 graphics instance requests. Both resolved 73 unique material keys with over 128,000 material cache hits. Peak RSS stayed within the stated bound in these samples (+53.6 and +20.1 MiB). Both time-to-control observations were within the startup bound.

#### Decision and limitations

Warmup remained opt-in until [#3399](https://github.com/kaifaty/GothicAI/issues/3399). The native count stayed at 105 and the catalogue moved work off the draw path. A reduction in pauses was not established. The largest cold draw build was still about 1.78 seconds for a landscape shader whose pipeline layout depends on descriptor arrays. The warm catalogue run had a 36.97 ms particle build and a 27.17 ms landscape build. The warm control's largest build was 20.09 ms for the opaque object with individual texture slots.

Warmup targets Vulkan dynamic rendering with a fixed layout or descriptor heap. A legacy render pass and layouts selected from runtime array sizes or split descriptor sets require real bindings. They stay lazy. The creation cap bounds instance count. The driver owns native allocation sizes and cannot guarantee a byte cap. Metal and DirectX were not tested. Their existing draw and cache paths remain in place.

#### Verification

- Cold and warm traces matched their respective control multisets of stage sizes, color and depth formats, strides, layout modes and material keys. The signatures check the recorded workload. They are not cache keys.
- Four matched snapshots used the deterministic market, harbour, forest and market revisit route. Of 1,228,800 pixels, 1,062 differed in RGBA, three exceeded two channel levels and one market pixel differed by 65. The 99th percentile absolute error was zero in each pair. The side-by-side and amplified difference views showed no visible scene change.
- A separate run used a mismatched device ID in a private cache header. Vulkan reported `other device`, started empty and saved a replacement. A test-only barrier held the worker before its first request through the `NEWWORLD → ADDONWORLD → OLDWORLD → NEWWORLD` route. All four world assertions passed. The pending worker observed cancellation at shutdown and the process exited normally. This exercises an outstanding job across worlds. It does not force a driver call to span a transition.
- The GPU material test races two callers, repeats an instance request, changes attachment format, fragment shader and vertex layout and reads back a pixel after drawing. Existing material layer tests cover reuse and a change of alpha mode. Unsupported graphics backends can decline warmup.

### Lighting transition acceptance (#3399)

**Method.** Compare control A at `1fc412833` with automatic lighting warmup B on the same sources. Both Windows RelWithDebInfo builds had profiling enabled (executable SHA-256 prefixes `551368af3bff` and `bced57492886`). One exclusive reservation on an RTX 3080 with driver 621.47 covered 1A, 1B, 2B, 2A. Each arm started with an empty application pipeline cache, then loaded its own file. OS and driver caches were left intact. Both arms used the same prepared world, geometry, animation and skin archives, no mods, Vulkan at 2560 × 1440 and `JIVAT_LOADPROBE=1`.

Run [the Khorinis route](../../../scripts/bench/streaming-physics-khorinis.bench) at noon with seed 73030. After the market return repeat the same 20 m/s flight and return in the same process, as in [the earlier comparison](../2026-12-31-prepared-resources/README.md). Each accepted process passed the world check, recorded ten character snapshots and completed two 634.61 m flights without profile overflow or a crash.

Require twelve consecutive three-second idle samples below 10% CPU and 20% GPU with median CPU below 5%. Exclude competing games or builds, median background CPU at least 5% or consecutive background samples above 10%. The first cold 1A had sustained interference (12.99% peak) and was replaced using a fresh cache. Four retained runs had one isolated reading over 10%. Background below reports median and maximum. Captures used separate processes.

**Startup and process totals.** Frame is the internal first world frame marker, which can precede command recording completion. Control is the launch-to-streaming-world-check proxy sampled about every 50 ms. Peak is the Windows process peak working set. Draw build and mutex wait use separate shutdown counters. Worker build time overlaps rendering. Times in ms, memory in MiB.

| Run | Frame | Control | Peak | Draw build | Draw wait | Worker build | Background CPU % |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1A cold | 28701 | 31012 | 1346.71 | 24702.90 | 0.0135 | 0 | 4.50 / 11.96 |
| 1B cold | 28596 | 30966 | 1341.56 | 23551.80 | 0.0137 | 1308.20 | 4.44 / 9.83 |
| 2B cold | 28659 | 30951 | 1350.31 | 23903.74 | 0.0130 | 1224.44 | 4.55 / 9.17 |
| 2A cold | 28541 | 30814 | 1333.31 | 24659.57 | 0.0119 | 0 | 4.32 / 9.78 |
| 1A warm | 4542 | 6908 | 1300.73 | 925.15 | 0.0200 | 0 | 4.91 / 11.10 |
| 1B warm | 4627 | 6963 | 1306.94 | 897.94 | 0.0189 | 26.16 | 4.93 / 10.18 |
| 2B warm | 4615 | 6928 | 1311.01 | 881.94 | 0.0176 | 24.43 | 4.67 / 9.96 |
| 2A warm | 4657 | 6993 | 1316.91 | 862.48 | 0.0170 | 0 | 4.69 / 11.20 |

**Intervals between the beginnings of submitted frames.** Each cell gives p99 / maximum in ms.

| Run | On foot | First flight | Repeat flight |
| --- | ---: | ---: | ---: |
| 1A cold | 10.63 / 13.70 | 13.72 / 1184.52 | 13.53 / 17.33 |
| 1B cold | 10.68 / 13.74 | 14.06 / 17.02 | 13.95 / 17.00 |
| 2B cold | 10.65 / 14.08 | 14.05 / 21.65 | 13.65 / 17.00 |
| 2A cold | 10.58 / 13.58 | 13.75 / 1229.48 | 14.08 / 17.10 |
| 1A warm | 10.66 / 13.55 | 14.00 / 19.37 | 13.97 / 41.65 |
| 1B warm | 10.59 / 13.45 | 14.02 / 17.42 | 14.01 / 18.00 |
| 2B warm | 10.75 / 13.79 | 13.89 / 17.75 | 14.01 / 17.77 |
| 2A warm | 10.66 / 13.38 | 14.00 / 20.72 | 13.94 / 17.70 |

In the two cold controls the worst frames spent 1174.89 and 1220.18 ms waiting for command recording. Matching the recorded stage IDs to the build's SPIR-V identified `direct_light_vsm` (300 / 302 ms), `probe_ambient_apply` (35 / 36 ms) and `light_vsm` (846 / 888 ms). All three used RGBA16F and D32F. The earlier hypothesis about opaque objects with separate texture slots did not explain this transition.

All four pairs matched the full multiset of 104 graphics creation signatures, including stages, formats, stride and layout modes. A made 101 before flight and three more on first flight. B made 101 on draw and those exact three on the worker before flight. Neither version built another on the repeat. Total driver cost varied across runs. Moving first use out of the flight removed the long stall. Cold flight p99 rose by 2.50% and 2.24%, and remains above the 8.33 ms frame target.

**Image check.** The free-running forest shots ended with visibly different camera positions, so they cannot establish image parity. Repeat the first three [fixed views](../../../scripts/bench/streaming-shots.bench) with held cameras and fresh histories in A, B and one further control A′. Compare all 2560 × 1440 pixels. The values below are mean absolute RGB error / p99 of the largest channel error per pixel, in 8-bit levels.

| View | A vs B | A′ vs B | A vs A′ |
| --- | ---: | ---: | ---: |
| Market | 0.0005 / 0 | 0.0005 / 0 | 0.0001 / 0 |
| Harbour | 0.0105 / 1 | 0.0043 / 0 | 0.0096 / 1 |
| Forest | 0.6667 / 21 | 0.5006 / 13 | 0.3541 / 7 |

The fixed views showed the same scene and lighting on inspection. The forest view is close to foliage and differs even between controls. Its A/B differences exceed that one repeat. These observations cannot establish pixel identity or attribute the residual to warmup.

**Decision.** Enable the three-pipeline profile automatically and remove the experimental switch. The cold first flight maximum fell from 1185 to 17 ms and from 1229 to 22 ms. The two cold and two warm pairs changed time to control by −0.15%, +0.44%, +0.80% and −0.93%, respectively. Peak working set changed by −5.15, +17.00, +6.21 and −5.90 MiB. Every pair met the +5% startup and +64 MiB limits. This result applies to the measured Vulkan profile. Other drivers can have different compilation costs.
