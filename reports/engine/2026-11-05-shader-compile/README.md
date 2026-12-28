# Shader compilation: SPIR-V optimizer and half accuracy — 2026-11-05

The user question: how modern and correct we collect shaders, and whether we lose frame speed on how they compile. Note – research before the first (experiments "new – first research rule" in `AGENTS.md`): neither SPIR-V nor fp16 optimizer has been tried in the project.

## Outcome 2026-11-07

The main gain was not in the optimizer. Shaders announce bindings that are not used: 280 from 406 modules, including arrays of all VBO and IBO in fragmentary shaders of materials (`materials_common.glsl`).  Tempest reflects all the announced.  `getBindings` reads only what the entry point reaches (`get_active_interface_variables`).

Mac, M1 Pro, Metal, quiet machine (LA1 4–7), medium frame, MS:

| Place | Current | With editing | Difference | `-O` further | p95 now edited |
|---|---:|---:|---:|---:|---:|
| market | 21,11 | 16,81 | −20 % | 16,64 | 23,68 → 18,62 |
| interior | 25,67 | 20,94 | −18 % | 20,71 | 26,59 → 21,47 |
| forest | 21,55 | 20,50 | −5 % | 20,37 | 24,23 → 22,36 |

"Now" - four runs, order A B B A. "With editing" in the market and in the forest - two runs of `active`, in the interior - four runs of `dead`: the same bindings and the same pixels, and one of the two runs of `active` there was knocked down by an extraneous load (22,39 ms at 20,90 in net). `-O` — two-run.

- **Causality:**  `dead` (`spirv-opt --eliminate-dead-variables`, shader code does not change) and the reflection edit give the same.  `-g` removal does not change speed: 21,24 → 21,23 market, interior 25,68 → 25,74.
- **`-O` needless:** it adds 0,1–0,2 ms, but changes the numbers in shaders to 5,9 % of the pixels of the frame, individual points to 51 from the frame 255.
- **View Mac:**  `dead` and editing are the same at all seven locations. Two different from the old build: forest - 68 pixels, no more than 2 units, island panorama - 3726 pixels, no more than 3 units, almost all in the clouds. The other five are 0 pixels. The difference repeats from launch to launch; cause not found. The same 68 pixels in the forest have already been seen as the external state of the test bench ([note](../2026-11-03-streaming-optimisation/deterministic-shots.md)).
- **Vulkan, Ryzen, RTX 3080:** one run, the speed is unchanged  11,50 → 11,45, 10,82 → 10,86,  11,13 → 10,95 ms. Footage: 0–191 pixels, no more than 9 units, on the panorama. Were filmed with a pause 25 s: `streaming wait` on Ryzen falls on timeout and with the old code, so the frames here are not deterministic.
- **It's not clear why it's faster.** The work of passes on meters did not fall, in places slightly increased, and `GPU mean` fell on 3–5 ms in the market and in the interior. Assumption: Metal backend causes `useResources` to an array with regard to stages, and the fragmentary stage wasted all the buffers. It's not verified.

Comparison of runs — [`compare.py`](compare.py).

## fp16 and packaging SSAO: the result of 2026-11-07

 GPU meters on the market showed that F32 is occupied at 20–35 %, F16 is about 2 % and the compute block is only occupied 28 %. Two passes changed:

| Passage, Ms | market | forest | interior |
|---|---:|---:|---:|
|  compute block with SSAO: base → packaging | 5,17 → 4,84 | 7,27 → 6,55 | 7,60 → 6,84 |
| TAA: float → `half` | 1,96 → 1,63 | 1,95 → 1,62 | 1,94 → 1,60 |

Mac, M1 Pro, Metal, A B B A, scattering within 0,01–0,05 ms. On the market for TAA taken one clean run: the second shot down by extraneous load (all frame 17,41 ms vs 16,30).

- **SSAO (`ssao.comp`):** the grid cells lie two in a word via `packHalf2x16`, shared memory of 6400 → 3328 B. It also works on Vulkan, the new features of the device does not require. Why is faster, counters are not confirmed: the assumption is more groups per core. Base frames: 1–1653 pixel from 480 000, all but two places no more than 3 units; teleport market – 87 pixels, one 18 unit.
- **TAA (`taa_resolve.frag -DFP16`, module `taa_resolve_h`):**  Mac, `#if defined(__APPLE__)` in `shaders.cpp`.  `half` – Color, Catmull-Rom, YCoCg, cropping.  float has depth, coordinates, re-projection, moments and final mixing.  M1 speed ALU in fp16 is the same, the gain from registers.
- **Moments in `half` are not allowed.** `E[c²] − mean²` — subtracting close numbers: the first version gave in frames up to 43 units and overflowed the sum of squares on a bright. Transferring `m1`, `m2` and `sigma` to float reduced the difference to 16 units pixel-plus 4 became 3,6–22 it's a little smaller, and the passage is even faster 1,67 → 1,60–1,63 ms.
- **Type:** on stop frames the difference from float is noise, 7–40 % pixels on 1–2 unit, there are no bands in the sky and in dark places. Clips `taa-clips.bench`, 1920×1080: clarity of 1,00–1,04 from the previous, the difference in neighboring frames 0,97–1,01. The user took a look at the clip 2026-11-07.
- **Vulkan, Ryzen, RTX 3080:**  SSAO, TAA is still in use float. Runs with `PERF_REPEAT=2`, run first a new one, then `main`, once.  `main` numbers → new: 11,35 → 11,21,  10,85 → 10,78 interior 11,08 → 10,90 ms. Footage: 15–203 pixel from 480 000, no larger than 11 units, almost all of them 1. Without `FP16`, TAA is the same as `main`: SPIR-V is different only by multiplying the weights by 1,0 and empty type-driven.
- **Outcome of two passes on Mac:** work aisles less on 0,66 ms on the market, 1,05 in the forest and 1,10 in the interior.
- **The lighting was unaffected.**  `light.frag` uses the positions and depths of shadows, but they do not live in `half`.

Market pass limiters (`m2.trace`, recording itself inflates time):

| Passage | ms | ALU, % | sample, % | employment, % |
|---|---:|---:|---:|---:|
| block compute (Irradiance…SSAO) | 5,84 | 59 | 17 | 28 |
| lightning | 2,62 | 67,5 | 29 | 39 |
| TAA | 2,10 | 80 | 49 | 37 |
| GBuffer, fragment | 1,63 | 43,5 | 25 | 25 |
| Multiply | 1,11 | 72,5 | 38 | 66 |
| Bloom | 0,87 | 37 | 58,5 | 59 |
| TAA-sharpen | 0,69 | 77 | 32 | 55 |
| Tonemapping | 0,27 | 78,5 | 20 | 85 |

## Goal

Find out how much GPU frame time on Mac (M1 Pro, Metal) is given:
1. `spirv-opt -O` after glslang and release without `-g`;
2. half-accuracy (`float16_t` → `half` in MSL) in two or three most expensive passes.

Ryzen (Vulkan, RTX 3080) — control: we expect zero on it.

## How it works now (by code)

- GLSL → SPIR-V when assembled: `glslangValidator -V` in [`Jivat/shader/CMakeLists.txt`](../../../Jivat/shader/CMakeLists.txt), about 224 variants via `#define`, bytecode sewn into binary ([`link_shaders.cmake`](../../../Jivat/shader/link_shaders.cmake)).
- **No SPIR-V optimizer:** glslang it does not cause it, `spirv-opt` in the assembly is not worth it.
- **`-g` stand-in both branch**  Debug/Release conditions: debugging information is also available.
- Mac: SPIRV-Cross translates SPIR-V to MSL at startup (`gapi/metal/mtshader.cpp`), `newLibrary` with `MTL::CompileOptions` by default (fast math enabled), MSL ≤ 3.1. Translation cached on disk ([cache MSL](../2026-11-03-streaming-optimisation/msl-cache.md)).
- **fp16 nowhere.** `mediump` it won't help SPIRV-Cross for MSL decoration `RelaxedPrecision` not reading (in `spirv_msl.cpp` it's)gone `float` remains `float`. You need clear `GL_EXT_shader_explicit_arithmetic_types_float16` types – they give you a MSL `half`.
- The same SPIR-V goes into Vulkan.  `float16_t` in arithmetic Vulkan requires a feature `shaderFloat16` (Vulkan 1.2 / `VK_KHR_shader_float16_int8`); Tempest it doesn't include it now. So fp16 is either behind a macro with separate variants for Metal, or with the inclusion of a feature on the Vulkan.

## What we know about the case

**Optimizer SPIR-V on desktop GPU.** Driver (NVIDIA, AMD, Apple) optimizes SPIR-V/MSL completely: embedding, dead code, registers. Experience of others: on desktop platforms `spirv-opt` does not give a noticeable increase in speed, but greatly reduces modules and accelerates the creation of piplins when cache misses ([Fuchsia, assembly-book GLSL](https://fuchsia.googlesource.com/fuchsia/+/main/src/graphics/lib/compute/gn/glsl_shader_rules.gni); [LunarG oo `spirv-opt`](https://www.lunarg.com/simplify-spir-v-size-reduction-with-os-option/)). Trap: the optimizer sometimes makes coding errors, so you need to reconcile frames. We're interested in the way Mac: at the entrance SPIRV-Cross cleaner SPIR-V - So, and MSLwhich receives the compiler Apple. Waiting – 0–2 % GPU, plus less cache MSL.

**fp16 on M1.**  M1 speeds ALU in fp16 and fp32 are the same ([metal-benchmarks, Philip Turner](https://github.com/philipturner/metal-benchmarks)); the double speed of fp16 was only available in the M5 (WWDC25). The win on M1 is not in arithmetic, but in registers: the 16-bit value occupies half the register, and the number of simultaneous streams on the core falls in stages with an increase in the number of registers - according to measurements of reverse engineering 896 flows at 112 registers and 384 at 240–256 ([Asahi, part III](https://rosenzweig.io/blog/asahi-gpu-part-3.html)). Another gain is the interpolants between the vertex and fragmentary shader and shared memory compute. Hence the rule: **fp16 it only gives something to a pass that is limited by the busyness (occupancy) or throughput of registers/memory**. A passage limited to texture sampling or rasterization will yield nothing. Traps: positions, depth, drives (sums of many samples, exposure) and anything that is larger than 65 504 or requires accuracy better than 1/1024 relative, in fp16 breaks - stripes, flickering, NaN.  SIMD group reductions in fp16 on M1 are slower fp32.

**How other projects handle this.** Unreal  Metal and mobile holds `half` in materials and post-processing, except positions and depth; transfers via macros (`half`/`float` ). The same technique we have is the macro in the general header, which on Metal gives `float16_t`, and on Vulkan so far `float`.

## Where we got frame time on Mac

From [ VSM measurements Mac](../../render-features/2026-11-05-vsm-mac-hard/README.md): `GPU mean` 20–28 ms per frame but lighting - only 1,2–3,5 ms, VSM — 3,8–5,4, cascades — 3–4. More than half of the frame is not taken apart by the aisles. The first thing is to have a complete breakdown of the encoders (`JIVAT_GPU_PASSES=1`) and **limiter** of each pass from the GPU (`xctrace`,  `Metal GPU Counters` tool: ALU, F16/F32, texture sampling, employment). Candidates for fp16 will only be passes that are restricted to ALU or employment.

## Procedure of experiments

1. **Base.** Quiet Mac (no other people's play LA1 ≲ 8), `scripts/perf.sh` with `JIVAT_GPU_PASSES=1` on `market`, `forest`, `interior`; one record of GPU meters on the market. The result is the table of passes: time and limiter.
2. **`spirv-opt -O`, without `-g`.** One flag in CMake. Convergence of `streaming-shots` (`deterministic on`) frames with main,  `perf.sh` A B B A in the same places.
3. **fp16  2–3 aisles**, step-by-step 1. Each pass is a separate measurement, option behind the macro, on Vulkan the former `float`.

## Acceptance

- **Speed:**  `GPU mean` and pass interval difference, A B B A threshold above noise ( `GPU mean` noise on divided Mac - up to 2,5 ms so only on quiet Mac and only on pass intervals).
- **Type:** `spirv-opt` must give the same shots (`streaming-shots`, byte or within the noise of the scene). fp16 — a pair of "up to | after" frames at each location and the difference in channels; stripes on the gradients of the sky, fog and dark interiors we look for with our eyes on the cuttings 1:1. Receives the user by a couple of frames.
- **Ryzen:** `spirv-opt` — reconciling frames and `perf.sh` once to make sure Vulkan doesn't get worse.

## Plan and log

- 2026-11-05 — note; Mac is busy playing other people's games and Blender (LA1 ≈ 150), the measurements are waiting for a quiet Mac.
- 2026-11-07 —  `JIVAT_SHADER_OPT` switch (empty, `strip`, `O`) in `shader/CMakeLists.txt`, default build former.  406 size of SPIR-V modules and game binary:

  | Variant | SPIR-V, byte | Binary, byte |
  |---|---:|---:|
  | like (`-g`) | 25 168 484 | 52 906 616 |
  | `--strip-debug` | 6 615 016 | 34 215 032 |
  | `-O --strip-debug` | 5 243 492 | 32 828 024 |

  A separate `-O` without debugging information leaves 23,1 MB: almost the entire volume is debugging information, not code.  `-O` removes 21 percent of the code. All modules pass `spirv-val`.
- 2026-11-07 — A/B quiet Mac: `none`, `strip`, `O`,  `dead`, then `active` (reflection correction). The win was not in the aisles, but in the score of the frame as a whole: the first check of the frames showed that nothing was missing, the second - that it is enough to remove unused bindings.  Ryzen Vulkan SDK does not have `spirv-opt`, and this is another reason for editing in reflection, not for the build step. The `JIVAT_SHADER_OPT` switch was only for experiments and did not enter PR: the assembly of shaders is the same.
- 2026-11-07 —  GPU meters on the market (`Metal System Trace` + `Metal GPU Counters`, 6 s: longer exports go into gigabytes).  SSAO and TAA Packaging in `half`: A/B, frames, clips. Subtraction of passes knocked down someone else's load (LA ≈ 265), its numbers are not used.
