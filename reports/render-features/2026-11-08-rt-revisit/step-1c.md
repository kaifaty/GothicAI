# Step 1c: loading the landscape with the rays (design, 13.11.2026)

Part part [tracing](README.md#steps). The user took GI step 2 (2026-11-12) and chose the order: first loading the landscape with rays, then silence `-rt 1`. This has not been done in the project, so first note.

## Goal

With `-rt 1`, the landscape is loaded in pieces just as it is without rays. Shadow and GI are the same as with a solid landscape.  `-rt 1` silence does not affect this step.

## Like now (by code, `main` bb6e17d25)

- **The loading is off completely.** `World::World` he said that `streamLandscape = … && !isRayQuery() && !doRtScene` and "Landscape streaming disabled: RT or GI requires a whole-world BVH". The world packs the entire landscape at once.
- **The landscape in the scene of the rays - two glued together BLAS** (alpha and Alpha Testing) for the World. These are instances of 0 and 1 TLAS, their `rtDesc` records being the prefix of the table, by writing to geometry (`RtScene::beginLandscape` / `addLandscape` / `buildLandscape`). Any change in the visible piece of landscape puts `rtLandscape`and BLAS they are rebuilt from all visible objects (`VisualObjects::updateRtScene`). Landscape water holds a regular slot.
- **Slot of the ray scene - one copy and one recording `rtDesc`** numbered `prefix + слот`. Shaders look for a `instanceCustomIndex + geometryIndex` (`rt_common.glsl`) hit description, so a BLAS with multiple geometries needs a sequence of records.
- **Buckets "of texture, vbo, ibo"are not exempt** (`RtScene::bucketId`): I think the squatters live the whole session. New bucket recreates three arrays of descriptors – 0,2–2 ms CPU ([step 1](step-1.md#what-the-1-move-didnt-do)).
- **A piece on GPU is in the general pages** (`LandscapePages`, `StaticMesh(packed, pages)`): page - 4096 smacklets, the smackle has a place under the 64 vertex and the 64 triangle with 8-bit indices. Page addresses are constant, segments of pieces are reused. This type of `vbo`/`ibo` is not built, BLAS is not built, the designer is not built `assert(!doRtScene)`.
- **Shader hit** reads 32-bit indexes `ibo[ведро]` and tops `vbo[ведро]` on 9 float.
- **Publication of the pieces** (`WorldView::LandscapeStreaming`): Near — synchronously, Far - packaging in the working stream and no more than one publication per frame, the queue receives up to 2 ms per frame; when leaving Outside, the piece is released.

## Standard with numbers

| What | Number | Wherefore |
|---|---|---|
| Kuskov in Khorinis | 403  64 m;  25 Near, after warming up 384 | [streaming](../../../docs/world-streaming-measurements.md) |
| Publication of the piece without rays | p99 0,79 ms, maximum 1,19 ms | there |
| Packaging at loading | whole 225 ms, in pieces 25 ms | there |
| Build TLAS on 21 thousand copies | 0,27 ms GPU | [step 1](step-1.md) |
| All right GI in 1440p on 3080 | 0,97–1,12 budget 1,5 | [shadow-scanning](step-2-shade.md) |
| Length of beam of sample | 200 m | `probe_common.glsl` |
| Range Far | `zFar`, 1 km | `chunkresidency.h` |

The samples are five times shorter than the Far range, so they don’t need pieces outside Far. Only the ray of the sun’s shadow from the point of contact is longer: at low sun, the mountain beyond 1 km will cease to shade. It's being checked by the frame.

## How other projects handle this

- **NVIDIA, [best practices](https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/).** BLAS merge when the frames of the instances overlap strongly: otherwise the beam bypasses several structures in one place. The price of the beam from the number of geometries in BLAS does not depend, the materials of the geometries remain their own. Divide when there is a lot of emptiness in the frame. Static BLAS – with `PREFER_FAST_TRACE` and compression (up to ≈50 % of memory). TLAS — just reassembly. Assemblies are distributed by frames, many assemblies in one frame give a jerk.
- **Unreal, [ray tracing performance guide](https://dev.epicgames.com/documentation/en-us/unreal-engine/ray-tracing-performance-guide-in-unreal-engine).** Interference overlap is the main cost of bypassing: the usual scene is 50–100 steps per beam, more 1000 is a sign of trouble. The specimens are cut off by distance (by default 300 m) and body angle, then Far Field works to ≈1 km on simplified bags. Dynamics assembly is limited to triangle budget per frame (10–30 thousand.).
- **Pitfalls:** BLAS the material inside the piece is completely covered;  BLAS build in the publication frame; compressionless; descriptors that are recreated for each new buffer.

## What Engines and Tools Can Do

- Slots of the ray scene, buffer patches and TLAS build in the frame are (there step 1).  BLAS release via `Resources::recycle` after frame is available (`Landscape::~Landscape`).
- **Gaps:**
  1. `Device::blas` takes `VertexBuffer` and `IndexBuffer`, and pages – `StorageBuffer` with 8-bit indexes of slugs. Need a "BLAS from page path" to Tempest or indexes for rays in a page.
  2. The slot doesn't have a record cut `rtDesc`.
  3. Buckets are not freed: a buffer per piece would give a new bucket for each publication.
  4. The flyby test bench (`streaming-flythrough`) and `streaming-shots` were not removed under the beams.
  5.  BLAS compression in Tempest is not.

## Approach

**A piece in the ray scene - up to two BLAS: solid and alpha test, on geometry on the mix.** So the frames do not overlap (except for the edges of neighboring pieces), no more 806 is added to the instances, and changing the piece only touches it.

1. **`RtScene`: record-line.** The slot recording is taken from the `rtDesc` segment allocator, not by number `prefix + слот`. The whole landscape (`JIVAT_STREAMING=0`, `-benchmark`) remains: either the former prefix, or two of the same slots - to choose from the artist, the picture is the same.
2. **Geometry for rays in pages.** Two candidates, meter and code selection, with a record in the report:
   - **And.** In the third page buffer - 32-bit indexes of the slug in the coordinates of the page (768 bytes per meglet, about +27 % to the memory of the pages). He's only in the ray scene. Buckets "are texture, page: few"are, and they are permanent.
   - **B.** Indices for the BLAS build are temporary, and the hit shader reads the 8-bit indices of the damper by bit in the `rtDesc`. Memory does not add, but all shaders of hitting have a second reading path.
3. **BLAS build up** and released through `Resources::recycle` when the piece is removed. Flag is a fast track. Compression is not in this step: memory is measured and recorded.
4. **`World::World`:**  `streamLandscape` ray condition goes away; `-benchmark` and `JIVAT_STREAMING=0` keeps the whole path.

**Rejected in advance:**
- BLAS for each mix with a regular slot - the easiest, but the mixing of one piece overlaps entirely; this is the case that NVIDIA warns against Unreal.
- Whole BLAS for rays next to loading rasterization – leaves a full package at loading and a second copy of geometry, is not suitable for local landscape editing (destruction, SDF) and seamless world.

## Acceptance

The view does not change, so acceptance - numbers and frame comparisons; the user's eye has nothing to take here. Ryzen, 3080, 2560×1440, `-rt 1`.

- **Picture.**
  - `gi-eye-check.sh` it is a fast-paced, the previous sills.
  - Four `streaming-shots` locations with loading and with `JIVAT_STREAMING=0`: `scripts/gi_compare.py` cells at least 95 % of cells within the range ±5 %. The frames under GI between runs are bitwise not the same, so the tolerance.
  - Open place at low sun (rise or sunset): a couple of frames and a number - catches mountains outside Far.
- **Frame.**
  - `streaming-flythrough` under the beams: p99 frame is not worse than a single path under the beams than on 1 ms.
  - Publication of the piece with BLAS: p99 no greater than 1,5 ms, maximum no greater than 2 ms.
  - `RT-TLAS` no more than 0,3 ms GPU; `rt_scene` on frames without publications no more than 0,1 ms CPU.
  - All GI in five places test bench: no more than one-way path + 0,1 ms and no more than 1,5 ms.
- **Loading and memory** —  `landscape_pack` and `landscape_view` under the beams (whole | by chunks), the sum of bytes of the BLAS landscape after warming up against two glued. More than +30 % – the number in "the Limitations".
- **Life cycle.** Teleport, leave of the piece in Outside and return: the number of active specimens of the landscape equals the number of published pieces, live buffers GPU return to the original number.
- **No rays** nothing changes: there is no third page buffer, the frame is the same within the noise (up to 300 pixels, up to 3 levels - as in a habituation watchman).
- **Mac:**  Metal assembly and short run without rays and with `-rt 1`. Makes the lead after the task, one game at a time.

Not agreed – analysis and stop with numbers, not selection.

## What a step not to take

 `-rt 1` silence, the rule "which graphics cards to give beams", new window benches databases, BLAS compression, simplified geometry of distant pieces, objects and people in the ray scene, DX12.

## Step 1c: done

13.11.2026, branch `codex/rt-landscape-chunks`.

### Selection of method (before the main job)

**Geometry of the ray piece - Candidate A:** third page buffer with 32-bit indices of slugs at the tops of the page, only when the ray scene. Code reasons:

- **B does not do without a temporary index buffer.** BLAS  Vulkan and Metal are not based on 8-bit indices `VkAccelerationStructureGeometryTrianglesDataKHR` accepts `UINT16`, `UINT32`, or `NONE`, `MTLIndexType` is only 16 and 32 bits. So B writes the same 32-bit indexes as A on each publication, and also starts and releases a separate buffer. A writes them in a permanent buffer page, the same segment as the tops.
- **B changes all shaders of hits.** `pullTrinagleIds`  `rt_common.glsl` reads `probe_trace`, `fog_sky_vis`, `rt_dbg`, track tracer and shadows `light_rq_at`. The second reading path (bytes of the smacklet by bit in `rtDesc`) will branch each hit, and the received image of GI is held by them. And shaders do not touch: `ibo[ведро]` - page buffer, `vbo[ведро]` - page tops, the first triangle in `rtDesc` - in page coordinates.
- **Price A is memory, and it is known in advance.** Mashlet in page – 2304 byte of vertices and 256 bytes of 8-bit indices; the third buffer adds 768 bytes, which is **+30 %** to pages and only with `-rt 1`. On warming up, the pages are occupied at 34,34 MB ([streaming](../../../docs/world-streaming-measurements.md)), which means about +10 MiB. The whole path holds 32-bit indexes all over the world, so that in pieces there are no more than there.
- **Buckets of "text, page" are permanent.** The page doesn’t move and lives until the end of the world, so the bucket isn’t freed or recreated: a new one only appears when the texture first hits the page.

**Slot with a segment `rtDesc`.** Slot recording is taken from the segment allocator (the least suitable free, freed merge with neighbors), `instanceCustomIndex` is the first entry. **Whole landscape** (`JIVAT_STREAMING=0`, `-benchmark`) — the same slots, not the prefix `Landscape` the whole world gives the same two BLAS (Same geometry in the same order, mask `0xFF`flags), only in slot instances, not 0 and 1. One code path instead of two.

**BLAS build-up `Landscape`** when creating, that is, when publishing a piece, and gives to `Resources::recycle` when leaving. Slot takes the next frame in `VisualObjects::updateRtScene`, like objects. Water as before: its BLAS mix and regular slot, now from page buffers.

### Frozen to the edges

`main` `23b3f8bcd`, Ryzen, RTX 3080, Vulkan, 2560×1440, `-rt 1 -gi 1`. Numbers about the pieces collected a temporary code, which was not included in the branch: when loading it packed everything 403 a piece of Khorinis and spread them out on the material as well as `Landscape` (without `AdditiveLight`).

| A piece | median | maximum | world-size |
|---|---:|---:|---:|
| smacklet | 5 | 412 | 13 908 |
| mixer | 4 | 79 | 3699 |
| — solid | 2 | 75 | 2915 |
| — alpha-test | 1 | 10 | 585 |
| — water-water | 0 | 2 | 192 |
| — others not (included in the rays) | 0 | 2 | 7 |
| triangle | 120 | 15 754 | 472 200 |
| — solid | 87 | 14 897 | 352 084 |
| — alpha-test | 6 | 2827 | 108 844 |
| — water-water | 0 | 392 | 10 530 |
| triangles with finishing of the meslets to 64 (so much gets BLAS) | 320 | 26 368 | 890 112 |

It's all in 387 chunks, alpha test -- in 224water, in 189. Many pieces are the sea at the edge of the world: one meslet and two triangles of water.

- **Two glued together BLAS:**
  - solid – 300 geometries, 544 448 triangles with finishing, 42,44 MB;
  - alpha test – 29 geometries, 189 696 triangles, 13,28 MB;
  - together **55,72 MB**.
- **TLAS** after flying - 7,99 MB on 20 846 instances.
- **The whole path also built a BLAS on every mix of landscape** (≈ enough byte). They didn't enter TLAS and lay idle.
- **Flying `streaming-flythrough`** sub-light:
  -  GPU: p99 Run/Flight 12,52 / 12,93 ms;
  - with timers, three runs - in the acceptance table.
- **Five seats in the test environment** — in the acceptance table, the "column whole".
- **Downloading:** `landscape_pack` 234 / 231 ms, `landscape_view` 1579 ms with cold pipeline cache and 470 ms with warm.

### Work completed

- **Tempest** (`lib/Tempest`, Vulkan and Metal):
  - `RtGeometry` from storage buffers: tops with step, `i32` class indexes, segment. On Vulkan, storage buffers at ray query have already received the assembly input flag, on Metal you need only an index shift multiple of 32 bytes the (page has a multiple of it 768).
  -  `tempestProbeAccelerationStructureCount()` living structure counter for test.
  - DX12 untouched.
- **Landscape pages** (`staticmesh.cpp`). With the ray scene at the page, the third buffer is the 32-bit indices of the slugs at the tops of the page. When publishing to the indexes of the piece, the first top of its segment is added. The streaming `StaticMesh` at the scene of the rays has sections of mixing: on them the water finds its own BLAS. New methods `rtIbo`, `rtFirstIndex`, `rtGeometry`. No ray scene, old page.
- **`Landscape`** builds up to two BLAS solid and alpha test, geometry for mixing - from your page or from your buffers whole (world, fabric of the original). Registers them in `VisualObjects::addRtLandscape`, releases them (`freeRtLandscape`) and gives them BLAS in the care of the employee `Resources::recycle`. `setVisible` (fabric of the original) puts on a mask 0. BLAS the stain is now only built by water.
- **`RtScene`:**
  - the slot has a segment of `rtDesc` records from the distributor;
  - `setLandscapeSlot` —  BLAS slot with multiple geometries;
  - glued prefix, landscape circumference and `rtLandscape` flag removed;
  - buckets are supplemented to 1024 records (below - why);
  -  `render: rt landscape` log line (no more than once per second) and landscape fields in `render: rt scene`.
- **`World::World`**: condition about the rays left `streamLandscape`, the line of the journal remained only about `-benchmark`.
- **Checks:**
  - life cycle - `landscapeRtLifetime` in `gothic-mesh-gltf-test`;
  - scripture `streaming-shots-low-sun.bench`;
  - `scripts/gi_compare.py --tolerance`.

**Buckets arrays - found along the way.** Tempest builds a layout of a set of descriptors from the exact size of the bindless array if it has fewer 1024 records. Each new bucket of the ray scene gave a new layout, and all the ray pipelines (`probe_trace`, `fog_sky_vis`, shadows `*_rq`) were compiled anew. `DrawBuckets` this trap is already bypassed ([streaming-book, 2026-11-02](../../../docs/world-streaming.md#twisting-frame-on-vulkan-from-the-growth-of-bindless-arrays-2026-11-02)), `RtScene` - no.

With chunks of new buckets, "text, page" on warming up is more: 102 reassembly arrays vs 25. So there's more jerks:

| Warming up the flyby | `main` | pieceless | chunks |
|---|---:|---:|---:|
|  `encode_main` > 20 ms, cold pipeline cache | 25 (18,6 s) | 57 (39 s) | 2 (0,17 s) |
| same, warm cache | 6 (1,6 s) | 8 (2,3 s) | 2 (0,12–0,13 s) |
| computational pipelines for 10 after loading of (them after loading) | 178 (96) | 310 (228) | 86 (4) |
| `first_frame`, warm cache, ms | 300 | 968 | 194–202 |

With the addition of the layout one, until the buckets are no more than 8192, and the reassembly of pipelines goes away completely, including the one that was on the bucket `main`. Supplement - up to 1024 records, not up to multiples 1024. The texture array reassembles with each change in texture level, and a long array would make it more expensive.

### Acceptance

Ryzen, RTX 3080, Vulkan, 2560×1440, `-rt 1 -gi 1`.

- **A whole path** — `main` `23b3f8bcd`: three flybys with GPU timers and test bench in five seats.
- **By bits:**
  - flyover - two runs of the final code `cdd0447b5`, in brackets the spread of all six runs of the branch;
  - test bench – run from `gi-eye-check.sh` to `7e69dd6f5` and run to `1fe8b9ef9`. The branches differ only in the length of the addition of the arrays of buckets, and the work of GPU in the passages it does not change.

Data - `/mnt/shared/gothic-ai/rt-1c/2026-11-13/`: `before/`, `after/`, `perf/`, `gi-eye-check/`, parsing scripts — `tools/`.

**Picture**

| Verification | Outcome |
|---|---|
| `gi-eye-check.sh` loaded, the thresholds are the same | passed. `gi-clips`: 77 % ±15 % of cells, dark interiors 80 %. Outside the box, the same cells as `main` (in one frame 5 → 4). Rotation - 1,6 %, attenuation - 900 ms, watchman of addiction - ok, GI in places ≤1,13 ms |
| `streaming-shots`, snippets against `JIVAT_STREAMING=0`, cells ±5 % (`gi_compare.py --tolerance 5`) | **100 %  96 cells**, deviation ≤1 %. Before the addition of arrays and after - the same |
| Low sun low sun (`streaming-shots-low-sun`four places in 20:30The island is also in 6:00) | **100 %  103 cells** ±5 %, harbor 0,97–1,00. Pairs indistinguishable (`view/low-sun-*-pair.png`) |

Pairs differ most in the harbor: in 38 % of pixels are greater than in 2 level, the average difference is the difference 3,3. The phase correlation is a shift of the frame to (0,09; −0,06) pixel, the sharpness of the frames is the same. The camera looks from the hero, and the hero after `goto pos` settles down in physics in a different number of frames, as the loading waits for pieces. Light does not change: the cells converge 1 %.

**Frame**

| | solid (`main`) | piecewise |
|---|---:|---:|
| flyby, p99 run, MS | 11,93–12,14 | 11,82–12,34 (11,82–12,34) |
| fly, p99 flight, MS | 12,34–12,75 | 12,27–12,63 (12,27–13,05) |
| flying, GPU frame on the run, MS | 3,85–3,92 | 3,82–3,83 |
| publication of the piece, p99 /max, MS (warming up, 359 Far) | rayless 0,75 / 0,97 | **0,98–1,02 / 1,11–1,18** (0,93–1,06 / 1,11–1,23) |
| `RT-TLAS` on the flyby, ms GPU | 0,262–0,265 (p95 ≤0,281) | 0,277–0,278 (p95 ≤0,297) |
| `RT-TLAS` in the interior of the test bench, ms GPU | 0,267 (p95 0,284) | 0,274 / 0,281 (p95 0,292 / 0,305) |
| `rt_scene` on the run without publications: p99 / maximum, MS | 0,068–0,070 / 0,13–0,16 | **0,077 / 0,15–0,26** |
| the same frames are more expensive 0,1 ms from ≈13 300 | 5–8 | 22–24 (16–51) |
| `rt_scene` on flight: p99 /maximum, MS | 0,0015 / 0,015 | 0,0015 / 0,008–0,016 |

There are no publications on the flyby routes: all pieces are published on warming up.

| All GI, MS GPU ( `GI*`, `LightsTree`, `ShadowMap #1`, `AmbientLight` over and above 0,075) | solid | piecewise |
|---|---:|---:|
| market | 1,059 | 1,043 / 1,057 |
| harbor | 1,131 | 1,133 / 1,118 |
| forest | 1,070 | 1,055 / 1,064 |
| interior | 0,975 | 0,961 / 0,984 |
| fight | 1,079 | 1,058 / 1,092 |

**Loading and memory**

| | solid | piecewise |
|---|---:|---:|
| `landscape_pack`, ms | 226–232 | 94–99 |
| `landscape_view`, MS, warm pipeline cache | 470–489 | 210–234 |
| `landscape_view`, MS, first run of the binary | 1579 | 1565 |
| BLAS post-heating | 2 BLAS, 734 144 triangle, **55,72 MB** | 613 BLAS, 869 952 triangle, **62,18 MB (+11,6 %)** |
| landscape pages: occupied / capacity, MIB | rayless 33,96 / 40 | 44,14 / 52 (+30 %) |
| TLAS, copy | 7,99 MB, 20 846 | 7,95–8,06 MB, 21 736 |
| ray-stage | 977 | 1269 |

Triangles in BLAS are more by 18 %: the piece cuts the mestles along its border, they come out less complete, and the finishing of the meslet to 64 triangles goes to BLAS with degenerate triangles, as well as in the integral path. Bytes are only greater by 11,6 %, the threshold of +30 % is not exceeded.

**Life cycle.**  `landscapeRtLifetime` `gothic-mesh-gltf-test` (Ryzen, 9825 statements, QQ statements, passed):
- two pieces with `-rt 1`, two circles "Near → teleporter per 10 km → Near";
- after publication - two active copies of the landscape, after leaving - none;
- page is occupied with third buffer;
- the second piece of the page reads its triangles: its 32-bit indexes (read from the page buffer) lie at the tops of its meshlet, and the geometry for the rays begins with its first meshlet;
- BLAS the missing pieces live in `Resources::recycle` until the footage passes in flight;
-  `rtDesc` segments are reused;
- the living structures and buffers between the circles do not grow, and after world return to the original number.

Both new protections are tested by breakdown: without shifting the indexes to the first top of the segment (`+base` in `LandscapePages::allocate`), the test falls on the indices, and with `part.blas = Tempest::AccelerationStructure()` instead of `Resources::recycle` in `~Landscape` – on the number of living structures.

**No rays.** `streaming-shots` branches vs. `main` - bytes the same frames, except for the 2 pixels of the frame after the teleport (up to 10 levels). Pages same: 4 on 10 MB, occupied by 6,34 MB, third buffer no.

**Mac** (lead-run). M1 Pro, Metal,  800×600 window, `streaming-shots` script, branch binar `d5e487961`. During the run Mac was loaded with other people's processes (load average 180–400).

| Running | Outcome |
|---|---|
| rayless, loading | script completed, 5 frames, 109 s |
| `-rt 1`, without GI, loading | completed, 5 frames, 48 s; `ray query = 1`, `streaming=1` |
| `-rt 1 -gi 1`, solid (`JIVAT_STREAMING=0`) | completed, 140 s |
| `-rt 1 -gi 1`, loading, three launches | two completed (145 and 156 s), one lost the device at 82 second |

-  `-rt 1 -gi 1` frames on pieces vs. whole (`gi_compare.py --tolerance 5`): 100 % of 120 cells in ±5 %, median 1,00 on all five frames.
- Loss of the device – `DeviceLostException`, `MTLCommandBufferErrorDomain Code=1 "Impacting Interactivity"`, immediately after `goto NW_FOREST_PATH_16`.  GPU macOS watchdog breaks command buffer that takes too long for graphics card.
- On this teleport, the old pieces are gone Near new (square 5×5 around the hero and another around the camera, if it is in another piece) are published synchronously in one frame: up to two BLAS by a piece, that is, before ≈50 BLAS.  GI samples also glow again.
- On Metal, each BLAS is assembled with its own command buffer in the frame queue (`MtAccelerationStructure`, `submitBuild`), so that one long BLAS build buffer is not given, but all their work gets in line before the frame. A single path with GI on the same teleport passed once out of one, loading - two out of three; three launches on a loaded Mac reason not to share.

### What didn't fit

- **`rt_scene` on the run without publications: p99 at the limit, individual frames – no.** p99 — 0,077 ms limiting 0,1. But 22–24 frames from 13 300 are more expensive than 0,1 ms, `main` such 5–8; maximum 0,26 ms vs 0,16. 50 from 51 such frames lie within two frames of the change in texture level. The reason is `RtScene::refreshTextures`: it recreates the entire array of textures of the ray scene as the generation of textures changes. The array is longer in chunks (1269 buckets vs. 977), and texture levels change more often (304 frame with a change against 233): the textures of the landscape are now also loaded along the rings of the pieces. The same mechanism as the `main`; this step is not correct. How to repay: change in the array only changed textures, banks on personnel in flight, as it does `DrawBuckets`. Debt is recorded - [#1281](https://github.com/kaifaty/GothicAI/issues/1281) (**closed 2026-11-30**: on `streaming-flythrough` 1440p `-rt 1 -gi 1` staff `rt_scene > 0,1 мс` — **0** from 17 269, p99 **0,0080 ms**, maximum **0,0738 ms**; `streaming-shots` 100 %  120 cells ±5 %).
- **`RT-TLAS` interior:** p95 one run - 0,305 ms, average 0,274–0,281 at the limit 0,3. More copies on 890.
- **`gi-eye-check.sh` passed on `7e69dd6f5`, up to two commits about the length of the arrays of buckets.** These commits do not change the picture: they change the layout of the descriptor set, and shaders index only real buckets.  `streaming-shots` and low sun shots on `cdd0447b5` re-shot: same 100 percent of cells.
- **`gothic-worldbase-contract`  `GOTHIC_DIR` without `Data/` drops to check.** Error: "No `~/gothic-ai/game-settings/Data`": A validation environment, not a code. With `REMOTE_ENV=GOTHIC_DIR=~/gothic-ai/game`, the contract passed.

### Limitations

- **Pieces beyond `Far` (1 km) in the scene are not rays.** The ray of the sun's shadow is longer, so the mountain beyond 1 km may stop shaded. Five low sun shots show no loss, but other locations may.
- **Memory.** BLAS  +11,6 % landscape, pages with rays +30 %.  BLAS is not compressed, it is the next step.
- **Buckets "Text, page".** The texture, which lies in four pages, occupies four buckets. The new bucket recreates the arrays of descriptors in its frame (for warming up the flyby - 105 times), but the layout of the pipelines no longer changes.
- **Water** —  BLAS on the mix and slot, as in the whole path.
- **DX12** the tracing in the frame still can not.
- **Mac  `-rt 1 -gi 1` and loaded:** one of the three launches lost the device on the teleport (examination above). GI on Mac not accepted or included plan (- baking, baking, etc. 2in); `-rt 1` without GI.
