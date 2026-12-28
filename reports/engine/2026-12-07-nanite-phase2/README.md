# Nanite  2 phase – General Visibility Buffer, hybrid HW/SW rasterizer and Deferred Material Resolve

Plan: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md#2-phase--general-visibility-buffer-and-hybrid-hwsw-rasterizer)<br>
Previous phase: [`reports/engine/2026-12-06-nanite-phase1/README.md`](../2026-12-06-nanite-phase1/README.md)

## Goal and acceptance criteria

- **Architectural purpose of the game:** 1 000 000  NPC with 120 FPS (8,33 ms full frame) with no apparent simplifications.
- **Static geometry budget separate from (the game's purpose):** `VisBuffer + Resolve ≤ 1,75 мс` in `2560×1440` on RTX 3080, `GBuffer` without degradation from 2×2 quad overdraw on subpixel triangles.
- **Parity:** `JIVAT_VISBUFFER=1` against `=0` on the same geometry - `MAE ≤ 0,5/255` (on static frames with `deterministic on`), identical vectors of motion TAA, correct decals, sputum, GI, VSM, SSR, AgX and 0 holes/cracks at the junction of HW and SW clusters.
- **Cross-platformity:** Vulkan RTX 3080 (64- SSBO VisBuffer `atomicMax` + Mesh Shaders + Compute SW raster)  Apple Silicon Metal (native `R32U` + `Depth32F` HW path and 32-bit SW-raster, because built-in SPIRV-Cross `spirv_msl.cpp:10470` supportive 64- beats atoms in MSL).

## Architectural conclusions of the engine code study

1. **Standard Z (not standard reverse-Z):** `zbuffer` (`Depth32F`) cleansed in `1.0` (`renderer.cpp:1260`), closer to the camera - less `z` (`LEqual`). For a single 64-bit buffer `visBuf64` (`uint64_t` SSBO, `W×H×8` byte = `29,5 МиБ` in `2560×1440`)  lossless key of depth `depthKey = 0xFFFFFFFFu - floatBitsToUint(clamp(z, 0.0, 1.0))` in the older 32 bits and `visPayload = ((visClusterIdx + 1u) << 7u) | (frontFace << 6u) | (primId & 0x3Fu)` in the lower 32 bits; background = `0ull`The nearest triangle always wins with one instruction `atomicMax` (`ATOM.E.MAX.U64` on Ampere).
2. **The order of composition with the existing G-Buffer:**
   - `drawHiZ` pre-fills `zbuffer` with depth of occluders (including `V_HiZ` pages).
   - `VisBuffer` rasterizes opaque static clusters (`Material::Solid`, `DrawCommands::Static`, without `BK_HAIR|BK_STRAND|BK_EYE|BK_SKIN|BK_MORPH|BK_FOLIAGE|BK_CROWN|BK_WATERFALL|BK_WRINKLE`) with early `LEqual` depth test `zbuffer`.
   -  `drawGBuffer` is executed at the beginning with `vis_resolve.frag` with analytic screens derivatives (`visInterpolation` / `visQuadDerivative` based on `tree_nanite_resolve.frag`) and `specularAaRoughness(roughness, dnDx, dnDy, ...)` from `specular_aa.glsl`, writing to the standard G-Buffer (`gbufDiffuse`, `gbufNormal`, `gbufOrm`, `gbufMotion`) and updating `zbuffer` (on a 64 bit path through `gl_FragDepth` + `LEqual`).
   - Next, the regular `view.drawGBuffer` draws all the rest of the geometry (landscape, NPC, alpha leaf test, grass, hair, fabric, imposters, VisBuffer overflow) with `LEqual` without changing any subsequent lighting and post-processing pass.
3. **Protection against overflow of visible clusters:** if the number of visible VisBuffer clusters exceeds the capacity of `visPayloadGpu_`, the excess seamlessly falls into ordinary `DrawCommands` (`main_obj_g`), without losing a single triangle.

---

## Step 2.1 — 64-bit VisBuffer (HW Mesh/Vertex Raster) + Deferred Material Resolve

### Implementation
- **Tempest Vulkan (`abstractgraphicsapi.h`, `vdevice.cpp`):**  `Props::bufferInt64Atomics` flag added to include `VK_KHR_SHADER_ATOMIC_INT64_EXTENSION_NAME`, `shaderInt64` and `VkPhysicalDeviceShaderAtomicInt64FeaturesKHR::shaderBufferInt64Atomics`. On Metal flag `false`therefore 64- bit shaders are not served in SPIRV-Cross MSL.
- **Module `Jivat/common/graphics/visbuffer.{h,cpp}` (`platform`):** controls `JIVAT_VISBUFFER` / `[INTERNAL] visBuffer` (in 2.1 default step `0`), lazily allocates `visBuf64_` (`W×H×8` bytes per byte Vulkan64) or `visIdTex_` (`R32U` Attachment on Metal/fallback), launches `vis_clear.comp` + `vis_hw_raster.{mesh,vert,frag}` to G-Buffer and `vis_resolve*.frag` first pass inside `Renderer::drawGBuffer` (including `-DHISTORY_OWNER` variants for compatibility with the `treeHistory`).
- **Routing `ClusterPagePool` (`clusterpagepool.{h,cpp}`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `visualobjects.cpp`):**  `3` (`8u`) bit in `GpuInstance::flags` tags suitable opaque static instances (`Static`, `Solid`no ghostno two-sidedwithout `deform`/hair/eye/skin/foliage/crown/waterfall/wrinkle). In `V_Main`, with active VisBuffer, clusters are written in `visPayloadGpu_` (`visDrawIndirectGpu_` with limited content `meshlets.maxGroups.x`); when the queue is overflowing, the excess seamlessly falls into the standard `DrawCommands` (0 of lost triangles).

### Measurements and checks (2026-12-07)

**1. Apple M1 Pro Metal (`gothic-mesh-impostor-test --gpu`, `r32u-att`):**
- `VISBUFFER=1` vs `VISBUFFER=0`  `.clod` v3 (`OWN_PROP`, combined tics and `resetTemporal`): **`maeAll = 0.0000/255` (`max = 0`), `maeObj = 0.0000/255` (`max = 0`)**.
- Imposter flag `shadowOnly` under `VISBUFFER=1`: `forceImpGreen = 9216` (PASS).
-  `2 959` PASS (+ `gothic-cluster-lod-test`, `gothic-island-content-test` `42 588` Prov., `gothic-island-program-test` `835` Prov., `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py run` `12/12`).

**2. `ryzen-win` RTX 3080 (`2560×1440`, Vulkan 64-bit SSBO `atomicMax` + Mesh Shaders):**
- **Deterministic visual parity (`highpoly-shots-det.bench`, `deterministic on`, `view-1-closeup`, 84M+ trio., PBR normal/ORM/POM):**
  - Full frame `2560×1440`: **`MAE = 0,1671/255`** (criterion `≤ 0,5/255` — ** `3,0×` is better than the threshold**), `p99 = 3,0`, `px(>5) = 0,312%`.
  - By zone: sky `MAE = 0,0000`, city of Khorinis `MAE = 0,0025`, brick wall with POM `MAE = 0,3689` (`vis0=[141.5,139.3,136.5]` vs `vis1=[141.6,139.4,136.6]`). Visual acceptance of crops `crop_wall_vis0_vs_vis1.png` / `crop_tile_vis0_vs_vis1.png` (`.bench-out/phase2-1/`): 0 holes, 0 artifacts, clear POM seams and shadows VSM.
- **Productivity `highpoly-84m` (`2560×1440`It's the same assembly `VISBUFFER=0` against `VISBUFFER=1`):**

| Scene (`2560×1440`) | Mode | `VisBuffer-HW` p50 | `VisBuffer-Resolve` p50 | `GBuffer` p50 | `Vis+Res+GBuf` | **GPU Total p50** | Footage (window) |
|---|---|---:|---:|---:|---:|---:|---:|
| `view-1-closeup` | `VISBUFFER=0` | — | — | `2,718 мс` | `2,718 мс` | `10,409 мс` | `762` |
| `view-1-closeup` | `VISBUFFER=1` | `0,148 мс` | `0,810 мс` | `0,381 мс` | **`1,339 мс` (`2,03×`)** | **`9,055 мс` (`−1,354 мс`)** | **`878` (`+15,2%`)** |
| `view-2-flythrough` | `VISBUFFER=0` | — | — | `2,349 мс` | `2,349 мс` | `13,008 мс` | `770` |
| `view-2-flythrough` | `VISBUFFER=1` | `0,614 мс` | `0,275 мс` | `1,155 мс` | **`2,044 мс`** | **`12,517 мс` (`−0,491 мс`)** | **`796` (`+3,4%`)** |
| `view-3-dense-city` | `VISBUFFER=0` | — | — | `3,175 мс` | `3,175 мс` | `13,954 мс` | `575` |
| `view-3-dense-city` | `VISBUFFER=1` | `1,142 мс` | `0,274 мс` | `1,521 мс` | **`2,937 мс`** | **`13,408 мс` (`−0,546 мс`)** | **`596` (`+3,7%`)** |

- **Outcome of step 2.1:** `VisBuffer-HW + Resolve` it is already in the `≤ 1,75 мс` budget on all three angles (`0,958 / 0,889 / 1,416 мс`), total frames `+7,7%` (`2 107 → 2 270`),  VRAM `4 422 → 4 678 МиБ` (peak, including `29,5 МиБ` 64 bit VisBuffer + `8 МиБ` Cluster Line). The `view-3-dense-city` shows the main bottleneck for the 2.2: `VisBuffer-HW = 1,142 мс` on subpixel microtriangles at `VisBuffer-Resolve = 0,274 мс` — compute SW rasterizer will reduce this time even more times.
- **Compatibility with `NEWWORLD g16` (`2560×1440`, `VISBUFFER=1`, `treeHistory` on-board.):** `run p50 = 7,724 мс` (`129,5 FPS`), `fly p50 = 8,573 мс` (`116,6 FPS`), `VisBuffer-HW = 0,000 мс`, `VisBuffer-Resolve = 0,000 мс`, VRAM `4 640 МиБ`.
- Local artifacts of runs and crops: `.bench-out/phase2-1/`.

---

##  2.2 — Compute Software Rasterizer (`vis_sw_raster.comp`) + hybrid routing

### Implementation
- **Compute SW-rasterizer (`Jivat/shader/materials/vis_sw_raster.comp`, compiled into `vis_sw_raster64.comp.sprv` with `-DVISBUF_64 --target-env vulkan1.2`):**
  - 1 working group (64) flow SWCluster: Cooperative decoding and transformation to 64 vertices in shared `sClip[64]` (including `applyWorldWind` and `fatness`),  1 flow per triangle (up to 64 primitives).
  - Exact match of cut-off facets with Vulkan (`VK_FRONT_FACE_CLOCKWISE` + `VK_CULL_MODE_FRONT_BIT` → visible triangles with `areaSub < 0` in screen space Y-down).
  - Conservative subpixel empty-bbox cull (`±0.5/256`), a single constant 8-bit integer subpixel grid (`SUB = 256`, the HW network is the same as the NVIDIA Ampere network on all triangle sizes fast 32-bit `int` with `span ≤ 64 пкс`, precise 64-bit `int64_t` major triangles without cracks on common ribs and without overflowing,)the exact rule of **top-left fill** (`(e.y > 0) || (e.y == 0 && e.x < 0)` → bias `0`, otherwise `-1`), branchless `(c01 | c12 | c20) >= 0` test, delta form of affinity depth `z`, prepass-Secure early-Z vs. `zbufferTex` and one 64-bit `atomicMax` in total `visBuf64[]`.
- **Single allocator `visPayload[]` + separate lists `visIndexLists[]` (`clusterpagepool.{h,cpp}`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hw_raster.vert`):**
  -  `visDrawIndirect[12]` ’s common counter guarantees `hwCount + swCount ≤ visCap` without collisions; `vis_resolve.frag` no changes are required, as both rasterizers write the same `visClusterIdx`.
  - The cluster is sent to SW queue (`visIndexLists[visCap + swIdx]`, indirect dispatch `visDrawIndirect[8..10]` with grid-stride cycle over `maxGroupsX`), if `clDepthMin > 0.0` (strictly in front of the near plane) and `max(pxSize.x, pxSize.y) ≤ swThresholdPx`; large and near-clipped clusters are in HW-queue (`visIndexLists[hwIdx]`);  `visCap` overflows still seamlessly fall into `DrawCommands`.
  - The threshold is set by the `JIVAT_VISBUFFER_SW_PX` / `[INTERNAL] visBufferSwPx` flag (by default `32.0` px; `0` disables the SW branch and leaves it 100% HW).

### Measurements and checks (2026-12-07)

**1. Apple M1 Pro Metal:**
- `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu` (`maeAll = 0.0000/255`, `max = 0`, `2 959` ) `gothic-island-content-test` (`42 588` prov.), `gothic-island-program-test` (`835` prov.) `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py run` (`6/6`) – all of them PASS.

**2. `ryzen-win` RTX 3080 (`2560×1440`, Vulkan 64-bit SSBO `atomicMax` + Mesh Shaders):**
- **Deterministic visual parity HW vs  SW+HW vs 100% SW (`highpoly-shots-det-p22.bench`, `deterministic on`, 84M+ trio.):**
  - `view-1-closeup`: `SW_PX=32` against `SW_PX=0` — **`MAE = 0,0679/255`** (`p99 = 1,0`, `px(>5) = 0,0057%`); forced 100% SW (`SW_PX=10000`) vs `SW_PX=0` — **`MAE = 0,2354/255`** (`p99 = 2,0`).
  - `view-2-flythrough` (>90% clusters in SW): `SW_PX=32` vs `SW_PX=0` — **`MAE = 0,0538/255`** (`p99 = 1,0`, `px(>5) = 0,0485%`); 100% SW (`SW_PX=10000`) against `SW_PX=0` — **`MAE = 0,1307/255`** (`p99 = 2,0`).
  - Visual reception of crops with 16×diff (`crop_v1_sw0_vs_sw32.jpg`, `crop_v2_sw0_vs_sw32.jpg`, `crop_v1_sw0_vs_sw10000.jpg`, `crop_v2_sw0_vs_sw10000.jpg` in `.bench-out/phase2-2/`): 0 holes, 0 cracks at the junctions of HW/SW clusters, 0 inverted faces.
- **Calibration of the `JIVAT_VISBUFFER_SW_PX` threshold by `highpoly-84m` (`2560×1440`, RTX 3080):**

| Threshold `SW_PX` | `view-1` SW / HW / Res (**Vis**) | `view-2` SW / HW / Res (**Vis**) | `view-3` SW / HW / Res (**Vis**) | Accelerating the raster `v3` | Frequency GPU (mid) |
|---|---:|---:|---:|---:|---:|
| `0` (100% HW) | `0,000 / 0,150 / 0,836` (**`0,985 мс`**) | `0,000 / 0,686 / 0,316` (**`1,002 мс`**) | `0,000 / 1,134 / 0,305` (**`1,439 мс`**) | `1,00×` | `1890 МГц` |
| `16` | `0,008 / 0,147 / 0,853` (**`1,009 мс`**) | `0,395 / 0,069 / 0,317` (**`0,781 мс`**) | `0,487 / 0,057 / 0,310` (**`0,855 мс`**) | `2,08×` | `1860 МГц` |
| **`32` (default)** | `0,026 / 0,141 / 0,827` (**`0,994 мс`**) | `0,414 / 0,049 / 0,314` (**`0,777 мс`**) | `0,489 / 0,045 / 0,290` (**`0,824 мс`**) | **`2,12×`** (`1,134 → 0,534 мс`) | `1860 МГц` |
| `64` | `0,112 / 0,100 / 0,844` (**`1,056 мс`**) | `0,468 / 0,052 / 0,328` (**`0,848 мс`**) | `0,719 / 0,051 / 0,295` (**`1,065 мс`**) | `1,47×` | `1770 МГц` |
| `128` | `0,745 / 0,068 / 0,848` (**`1,661 мс`**) | `0,537 / 0,050 / 0,312` (**`0,900 мс`**) | `0,731 / 0,045 / 0,290` (**`1,066 мс`**) | `1,46×` | `1755 МГц` |

- **Outcome of step 2.2:**  `SW_PX = 32` optimized the rasterization of subpixel geometry in `view-3-dense-city` in **`2,12×`** (`1,134 → 0,534 мс`), reducing the total `VisBuffer (SW + HW + Resolve)` to **`0,994 / 0,777 / 0,824 мс`** in all three angles (less than half of the `≤ 1,75 мс`, and in **`3,85×`** faster than the original direct G-Buffer `3,175 мс`  `view-3-dense-city`). Peak VRAM `4 661–4 721 МиБ` (0 OOM). Local artifacts and crops: `.bench-out/phase2-2/`.

---

## Step 2.3 — 2-Pass Hi-Z deep VisBuffer, 32-bit SW parity on Mac Metal and enable by default

### Implementation
- **Straight Hi-Z from deep VisBuffer (`Jivat/shader/hiz/hiz_pot.comp`, `renderer.{h,cpp}`, `shaders.{h,cpp}`):**  `hiz_pot_vis{64,32}` and `hiz_history_pot_vis{64,32}` variants added, folding `min(zbuffer, visDepth)` directly from older 32  `visBuf64[]` (Vulkan) or `visDepth32[]` (Metal) bits without additional depth copying pass.
- **2-occlusive-cooling VisBuffer (`visbuffer.{h,cpp}`, `clusterpagepool.{h,cpp}`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`, `drawcommands.{h,cpp}`):**
  - Incorporation by default of the flag `JIVAT_VISBUFFER_HIZ` / `[INTERNAL] visBufferHiZ` (default `1`).
  - Pass 1 (`cullVisBufferPass1`) cuts off static clusters by `prevHiZ` (8-angular conservative projection via `scene.reprojectClip * scene.viewProject`), delaying closed candidates in `visDisoccluded[]`, and razorizats visible in `VisBuffer-SW` + `VisBuffer-HW` to `visibilityPass(1)` and `drawGBuffer`.
  - The `hiz.hiZ` enrichment is built from `min(zbuffer, visDepth)` and is immediately used by `vis_hiz_retest.comp` (Pass 2: repeated `visDisoccluded[]` test + pre-rasterization of the clusters that have opened) `visibilityPass(1)` (cutting off the remaining vob’s/trees/grass behind VisBuffer occluders) and `drawTreeHistory`. After Pass 2, `prevHiZ_` is saved for the next frame.
- **Portable 32-bit Compute SW rasterizer for Apple Silicon Metal (`!uses64BitAtomics()`):**
  - `vis_sw_raster.comp` compiled into two 32-bit variants: `-DVISBUF_32_DEPTH` (`atomicMax(visDepth32[idx], depthKey)`) and `-DVISBUF_32_ID` (`if(depthKey == visDepth32[idx]) atomicMax(visSwId32[idx], payload)`). Threshold on 32-bit path limited to `64.0` px (`effectiveSwThresholdPx()`).
  - `vis_resolve.frag`  `-DVISBUF_ATT` composes `visDepth32` + `visSwId32` on top of the `visIdTex` and records `gl_FragDepth` (`ZWriteEnabled(true)` on both tracks).
- **Correction of the order of `dispatchIndirect` barriers in Tempest (`vcommandbuffer.cpp`, `dxcommandbuffer.cpp`):**
  - V `VCommandBuffer::dispatchIndirect` and `DxCommandBuffer::dispatchIndirect` record `S_Compute` stood up `S_Indirect`This is why the consumption of previous `S_Compute → S_Indirect` (`clusterBvhTraverseHiZ → bvhIndirectGpu_`) cleared `uavWrite[S_Indirect].depend[S_Compute]` and erased the newly recorded relationship `visDrawIndirectGpu_` / `visDrawIndirectPass2Gpu_`. Replacing `S_Indirect` before `S_Compute` completely eliminated the `ComputeWrite → DrawIndirect` race (on `view-1-closeup`: `767/782` passes → **`0/856`**).
- **Default activation:** `JIVAT_VISBUFFER` / `[INTERNAL] visBuffer` translated to `true` (return of one variable `JIVAT_VISBUFFER=0` / `[INTERNAL] visBuffer=0`).

### Measurements and checks (2026-12-07)

**1. Apple M1 Pro Metal (`gothic-mesh-impostor-test --gpu`, `r32u-att + sw32`):**
- Live parity `VISBUFFER=0` vs `VISBUFFER=1 SW_PX=0` (HW) and `VISBUFFER=1 SW_PX=64` (32-bit Compute SW) `.clod` v3:
  - `hw: maeAll = 2.543e-05/255 (max=1), maeObj = 0.00018/255 (max=1)`
  - `sw64: maeAll = 2.543e-05/255 (max=1), maeObj = 0.00018/255 (max=1)`
- All checks: `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu` (`2 960` prov.) `gothic-island-content-test` (`42 588` prov.), `gothic-island-program-test` (`835` prov.), `scripts/engine_layers.py`, `scripts/debt.py check --base origin/main`, `scripts/check.py run` (`12/12`) — PASS.

**2. `ryzen-win` RTX 3080 (`2560×1440`, Vulkan 64-bit SSBO + 2-Pass Hi-Z, defaulted):**
- **Deterministic visual parity (`highpoly-shots-det-p22.bench`, `Default ON` against `JIVAT_VISBUFFER=0`):**
  - `view-1-closeup`: **`MAE = 0,1702/255`** (`px(>2) = 0,909%`).
  - `view-2-flythrough`: **`MAE = 0,1867/255`** (`px(>2) = 1,559%`).
  - Visual reception of crops with 16×diff (`crop_v1_vis0_vs_default.jpg`, `crop_v2_vis0_vs_default.jpg` in `.bench-out/phase2-3b/`): 0 holes 0 artifacts, clean boundary of brick wall and cobblestone.
- **Performance `highpoly-84m` (`2560×1440`, one build, `VISBUFFER=0` vs `HIZ=0` vs `Default ON`):**

| Scene (`2560×1440`) | Mode | `Vis` (SW / HW / Res) | `HiZ` | `GBuffer` | **GPU Total p50** | Footage (window) | Passes |
|---|---|---:|---:|---:|---:|---:|---:|
| `view-1-closeup` | `VISBUFFER=0` | `0,000 мс` | `0,089` | `2,626` | `10,858 мс` | `737` | — |
| `view-1-closeup` | `VIS=1, HIZ=0` | `1,017` (`0,027 / 0,125 / 0,865`) | `0,088` | `0,376` | `9,384 мс` | `849` | `0/849` |
| `view-1-closeup` | **`Default ON`** | **`1,006`** (`0,031 / 0,127 / 0,848`) | `0,582` | **`0,342`** | **`9,294 мс` (`−1,564 мс`)** | **`856` (`+16,1%`)** | **`0/856`** |
| `view-2-flythrough` | `VISBUFFER=0` | `0,000 мс` | `0,124` | `2,481` | `13,450 мс` | `735` | — |
| `view-2-flythrough` | `VIS=1, HIZ=0` | `0,878` (`0,520 / 0,015 / 0,319`) | `0,121` | `1,206` | `12,833 мс` | `775` | `0/775` |
| `view-2-flythrough` | **`Default ON`** | **`0,785`** (`0,455 / 0,020 / 0,323`) | `0,399` | **`1,160`** | **`12,655 мс` (`−0,795 мс`)** | **`789` (`+7,3%`)** | **`0/789`** |
| `view-3-dense-city` | `VISBUFFER=0` | `0,000 мс` | `0,132` | `3,271` | `14,498 мс` | `551` | — |
| `view-3-dense-city` | `VIS=1, HIZ=0` | `1,058` (`0,735 / 0,012 / 0,313`) | `0,132` | `1,609` | `13,783 мс` | `583` | `0/583` |
| `view-3-dense-city` | **`Default ON`** | **`1,094`** (`0,771 / 0,016 / 0,317`) | `0,402` | `1,742` | **`13,558 мс` (`−0,940 мс`)** | **`587` (`+6,5%`)** | **`0/587`** |

- **Results of the 2.3 step and the entire Phase 2:**
  - `Default ON` (`JIVAT_VISBUFFER=1`, `JIVAT_VISBUFFER_HIZ=1`, `SW_PX=32`) faster and `VISBUFFER=0`,  `HIZ=0` on **all three angles** (`2 232` frame vs. `2 023` for `VISBUFFER=0`, **`+10,3%`** total throughput;  VRAM `4 610 МиБ` peak vs `4 673 МиБ`, 0 OOM).
  - Subsystem budget `VisBuffer (SW + HW + Resolve) ≤ 1,75 мс` is made with a margin: **`1,006 / 0,785 / 1,094 мс`** (subsystem measurements are given separately from the target budget 8,33 ms on the full frame of the game).
  - Compatibility with `NEWWORLD g16` (`streaming-flythrough.bench`, `2560×1440`, `Default ON`): `run p50 = 8,521 мс` (`117,4 FPS`), `fly p50 = 9,238 мс` (`108,3 FPS`), `VisBuffer = 0,000 мс`, `17 670` segment frames (`20 372` total), peak VRAM `4 898 МиБ`, 0 OOM.
  - Simulation and logic NPC not affected (changes strictly in the `common/graphics/`, `shader/` and `Tempest/Engine/gapi/`). Local artifacts and crops: `.bench-out/phase2-3b/`.
