# Vulkan graphics pipelines on first use (#3307)

## How it works now

The [catalogue](../../../Jivat/common/graphics/shaders_warmup.cpp) is compiled into the engine. A recipe references a pipeline from the current shader build or calls the normal material factory with a specific key. This keeps the SPIR-V version, reflected vertex and resource layouts, topology, depth test and blending together with the code that owns them. Vulkan uses `main`, no specialization constants and one sample here. Changing any of these inputs builds a new pipeline object. No native handle or driver cache is part of the package.

The renderer snapshots its depth, motion, sky LUT and HDR formats and selected light passes. History, material maps and clouds further narrow the set. The list covers four sky tables, the opaque object history pass with individual texture slots, direct lighting, point lighting, two cloud passes, translucent objects with individual slots and three vegetation history passes. These are first uses observed in the city and on the way out. Ordinary material lookup covers other combinations including mods.

With `JIVAT_PIPELINE_WARMUP=1`, one worker waits for required compilation, then starts at most 16 native creations over a two-second admission window. A driver call in flight can finish after the deadline. The worker holds no world, descriptor array or framebuffer. It stops submitting on shader shutdown and joins before shader destruction. The draw path never joins the worker. A request for a pipeline being built may wait on that pipeline's mutex. First-use lookup rechecks the instance after locking. The key within the pipeline includes the pipeline layout, vertex stride, view mask, color formats, depth and stencil. The four-entry read path still uses release/acquire publication.

## Method

The control used `38cbe6a76`. Both versions ran `streaming-flythrough` on Linux Vulkan with the same seven material overrides as [21.7](../2026-12-30-material-inputs/README.md), 640 × 480 offscreen and the shared queue's 15 FPS ceiling. Each pair started with separate empty Vulkan and NVIDIA shader cache directories. The second launch used the files from the first. The launcher recorded peak process RSS. Time to control uses process start from the Linux process table and the first submitted in-game frame in the idle loading state. This precedes some first-use work.

The predeclared limits are 5% additional time to control and 64 MiB additional peak RSS per cache state. Frame statistics here describe the two sampled routes after initial streaming settles. The shared host and frame cap preclude a performance comparison. The release decision requires the isolated comparison in #3309.

`JIVAT_LOADPROBE=1` separates shader compilation and compiler wait from native creation. The shutdown graphics total covers the full process. The draw slow path counts the wait to acquire the instance mutex and synchronous builds. It excludes cache hits on the lock-free path. Worker time overlaps the draw thread. The private control trace identified shaders by stage sizes matched against the build's SPIR-V files and confirmed the selected passes in the renderer. The production trace includes stage identifiers and target formats.

## Observations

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

## Decision and limitations

Keep warmup opt-in until [#3399](https://github.com/kaifaty/GothicAI/issues/3399). The native count stayed at 105 and the catalogue moved work off the draw path. A reduction in pauses was not established. The largest cold draw build was still about 1.78 seconds for a landscape shader whose pipeline layout depends on descriptor arrays. The warm catalogue run had a 36.97 ms particle build and a 27.17 ms landscape build. The warm control's largest build was 20.09 ms for the opaque object with individual texture slots.

Warmup targets Vulkan dynamic rendering with a fixed layout or descriptor heap. A legacy render pass and layouts selected from runtime array sizes or split descriptor sets require real bindings. They stay lazy. The creation cap bounds instance count. The driver owns native allocation sizes and cannot guarantee a byte cap. Metal and DirectX were not tested. Their existing draw and cache paths remain in place.

## Verification

- Cold and warm traces matched their respective control multisets of stage sizes, color and depth formats, strides, layout modes and material keys. The signatures check the recorded workload. They are not cache keys.
- Four matched snapshots used the deterministic market, harbour, forest and market revisit route. Of 1,228,800 pixels, 1,062 differed in RGBA, three exceeded two channel levels and one market pixel differed by 65. The 99th percentile absolute error was zero in each pair. The side-by-side and amplified difference views showed no visible scene change.
- A separate run used a mismatched device ID in a private cache header. Vulkan reported `other device`, started empty and saved a replacement. A test-only barrier held the worker before its first request through the `NEWWORLD → ADDONWORLD → OLDWORLD → NEWWORLD` route. All four world assertions passed. The pending worker observed cancellation at shutdown and the process exited normally. This exercises an outstanding job across worlds. It does not force a driver call to span a transition.
- The GPU material test races two callers, repeats an instance request, changes attachment format, fragment shader and vertex layout and reads back a pixel after drawing. Existing material layer tests cover reuse and a change of alpha mode. Unsupported graphics backends can decline warmup.
