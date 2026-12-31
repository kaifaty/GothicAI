# Static vertex layout pilot (#3304)

## Decision

Keep the 36-byte static vertex for shipping GPA1 and the pipeline catalogue in #3307. The 28-byte candidate saved 306,688 bytes across the pilot's device buffers (6.54%) and passed image checks. A small isolated scene on a shared GPU cannot establish the pass budget for the game. The candidate stays in this standalone reproducer. The converter, runtime, cache keys, SDK, WCB, distant tiles and skins are unchanged. There is no runtime switch or migration.

The baseline was engine revision `e71a0c9c6` and a Gothic II base with fingerprint `5a3a54125bf0bc6a4dfa29c573ede3b885dce129fda9cd03e344c6fe25b558e8`. Measurements used Linux, GCC 15.2, a Release probe and Vulkan on an RTX 3090. The gates set before measurement were

- Preserve position, UV, color, indices, bounds, camera depth and shadow depth bit for bit. Allow at most 0.005° normal error, unit length within 0.0001 or an explicit zero and at most one RGB code step per pixel in RGBA8. Reject new cracks, flicker or lighting artifacts.
- Reduce total device buffer allocation, including acceleration structures. Use one vertex buffer per layout for both raster and ray access and release each layout before the next.
- On a reserved machine allow at most the larger of 3% or 20 µs extra per pass for main, depth, shadow and rays. Keep the existing layout until this is demonstrated.

## Storage and preparation

[archive.cpp](archive.cpp) checked the GPA1 index and block checksums and re-encoded the control vertex streams byte for byte with the vendored meshoptimizer. It wrote a separate GPAX file with GPMX identifying a seven-word vertex. Ineligible GPM1 records and all 510 DDS tails (7,727,568 bytes) stayed intact. The pilot never installs this file. Keep the working directory private and separate from any cache.

1,062 of 1,351 models (78.6%) qualified, covering 289,280 of 434,752 vertex slots (66.5%). Every submesh must have DEFAULT or NONE blending, full color alpha, no water group, waves or animated texture, and either a solid color or a matching DXT1 base texture. This is a source selection for the experiment. Overrides, forced alpha testing, special passes and per-instance deformations require a fresh compatibility decision in the renderer.

| Bytes | 36 B | 28 B where eligible |
|---|---:|---:|
| Whole archive | 21,735,702 | 20,332,092 |
| Index and footer included above | 126,560 | 126,560 |
| Eligible records | 9,130,995 | 7,727,385 |
| Their compressed vertex streams | 5,906,653 | 4,503,043 |
| Their decoded vertex arrays | 10,414,080 | 8,099,840 |
| Records read for the 16-model scene | 1,219,946 | 997,476 |

The physical file shrank by 6.46%. Reads count requested record bytes after opening the index. They exclude filesystem readahead and the separate inspection of texture headers. Meshoptimizer compression applies to both layouts. The 22.22% reduction describes only decoded vertex bytes.

The 16 largest eligible models by slot count, with ties broken by digest, supply 38,336 slots. [scene.h](scene.h) applies identical uniform placement transforms to a 4×4 grid after the archive checks, rebases indices and retains meshlet padding. The CPU scene arrays and the four corresponding GPU uploads have the same byte counts.

| Scene allocations in bytes | 36 B | 28 B |
|---|---:|---:|
| Vertex storage | 1,380,096 | 1,073,408 |
| 32-bit indices | 460,032 | 460,032 |
| Meshlet-local indices | 153,344 | 153,344 |
| Meshlet spheres | 9,584 | 9,584 |
| **Geometry transfer** | **2,003,056** | **1,696,368** |
| BLAS and TLAS | 2,689,024 | 2,689,024 |
| **Retained device buffers** | **4,692,080** | **4,385,392** |
| Temporary build scratch and instance | 814,080 | 814,080 |
| Largest host staging allocation | 1,380,096 | 1,073,408 |
| Host readback | 4,194,304 | 4,194,304 |
| Render images | 4,194,304 | 4,194,304 |

[pilot.cpp](pilot.cpp) binds dedicated device-local allocations using Vulkan memory requirements. The totals cover allocations made by the probe. Driver internals, process residency and game allocator fragmentation are outside the measurement. Build scratch is released before rendering. The common TLAS instance upload adds 64 bytes to each transfer. The pilot builds one BLAS for the grid and one TLAS. The game builds per-submesh structures, so the percentage depends on the scene. The auxiliary meshlet buffers are uploaded for accounting. Indexed rasterization uses the 32-bit indices.

## Vertex contract and images

| Field | GPM1 offset | GPMX offset | Encoding |
|---|---:|---:|---|
| Position | 0 | 0 | float32 × 3 |
| Normal | 12 | 12 | float32 × 3 or octahedral SNORM16 × 2 |
| UV | 24 | 16 | float32 × 2 |
| Color | 32 | 24 | same 32 bits |
| Stride | 36 | 28 | bytes |

[vertex.h](vertex.h) folds the lower hemisphere with nonnegative signed zero and rounds to ±32767, X in the low half. `0x80008000` is reserved for zero. Nonfinite inputs and nonzero lengths outside tolerance exclude the model before conversion. The codec alone also returns the sentinel for nonfinite input. Among eligible models, 58,554 zero normals belonged to padding and none to referenced vertices. The largest measured direction error was 0.003659° on the archive and 0.003675° on 1,591,332 synthetic samples including axes, signed zero, cube faces and seams. These are sample bounds. Maximum length change in the archive was below 1.5 × 10⁻⁷. The decoded records passed exact position, UV, color, index and bounds checks.

[vertex.glsl](vertex.glsl) reads a storage buffer at binding 1 with specialization constant 0 set to nine or seven words when creating pipelines. Camera and shadow depth use the same vertex shader as shaded raster. [ray.h](ray.h) sets the corresponding byte stride for the shared position stream. [ray.comp](ray.comp) reconstructs attributes from the hit triangle with the same reader. The ray query uses primary rays without shadowing. Raster uses a moving shadow map. Both use a diagnostic UV pattern, vertex color and diffuse and specular light. Compare layouts within each path.

[compare.py](compare.py) checked 16 paired 512×512 images per path during a camera pan and tilt with a moving light. Of 4,194,304 samples, depth and shadow each differed at zero pixels. Shaded raster differed at 721 pixels and ray queries at 783. Maximum RGB error was 1/255 for each, also for the difference between adjacent frame deltas across all 15 steps. Inspection of paired frames 0 and 8 showed no new discontinuities. The first fixed-pitch sweep had the same depth and color bounds. The second sweep exposes more of the horizontal surfaces.

## Timing diagnostics

The table records a single functional invocation. Shared-host timings cannot establish a speedup or qualify the release. Thread CPU covers alternating warm record reads with CRC and decoding with JSON parsing. The offline packing loop took 2.879 ms for all eligible vertices, excluding meshoptimizer and verification. GPU timestamps give medians after four warmup frames per layout, excluding readback. The control ran first. The times do not cover the full renderer, frame pacing or material creation.

| Work | 36 B | 28 B |
|---|---:|---:|
| Scene read and CRC, CPU ms | 0.266 | 0.282 |
| Scene decode, CPU ms | 0.631 | 0.536 |
| Camera depth, GPU µs | 8.352 | 8.624 |
| Shadow depth, GPU µs | 10.240 | 10.608 |
| Shaded main, GPU µs | 7.104 | 7.168 |
| Ray query, GPU µs | 21.504 | 22.528 |

## Reproduce

Use a trusted local GPA1 and matching converted content on a little-endian Linux host with C++20, CMake 3.21+, zlib, a Vulkan SDK with glslangValidator, Python, NumPy and Pillow. Select a single Vulkan 1.3 device with a graphics/compute queue, 64-bit timestamps, dynamic rendering, buffer addresses, acceleration structures and ray queries. Unsupported configurations fail the probe. Run the following Bash commands inside the queued Linux job with `RYZEN_HOST` set to the selected host. Set `GPA` and `CONTENT` to absolute paths. Start at the repository root with an empty private output directory.

```bash
set -e
source scripts/ryzen-build.sh
report="$PWD/reports/engine/2026-12-30-static-vertices"
out="$PWD/.bench-out/static-vertices"
ryzen_cmake -S "$report" -B "$out" -G Ninja -DCMAKE_BUILD_TYPE=Release
ryzen_cmake --build "$out" --parallel 2
cd "$out"
./codec
./archive "$GPA" "$CONTENT" data
./pilot
python3 "$report/compare.py"
```

The separate engine checks used RelWithDebInfo. `gothic-mesh-gltf-test` passed 54,454 assertions. `gothic-wcb-contract --gpu` needs the combined base with program records. Its history fixture previously omitted descriptors required by the compiled slot shaders and used a stale 144-byte bucket. With complete bindings and the 176-byte stride, it passed 7,726 comparisons across 403 NEWWORLD cells, three GPU visibility cuts with 22 comparisons per pipeline per cell, and exact depth and owner checks for landscape, solid mesh and alpha-tested canopy. Those contracts exercise the shipping layout.

## Rollout boundary

The current [GPM1 reader](../../../Jivat/common/graphics/mesh/submesh/packedmeshcache.cpp) feeds [StaticMesh](../../../Jivat/common/graphics/mesh/submesh/staticmesh.cpp), whose typed VBO also supplies BLAS input. The [material shader](../../../Jivat/shader/materials/vertex_process.glsl) and [RT readers](../../../Jivat/shader/lighting/rt/rt_common.glsl) depend on the layout. A future rollout must carry the layout through the cook profile, block validation, vertex and mesh pipelines, hit descriptors and actual retained-byte accounting. Keep WCB, distant tiles, tree pages, morphs and skins separate.

For the dedicated comparison in #3309, preserve the paired inputs and budgets, alternate layout order and exercise the real material, shadow and ray consumers before reconsidering the shipping decision. A new candidate must retain the measured allocation savings and pass the same image checks.
