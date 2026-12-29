# `encode_main` —  2: GPU static wind, `LightGroup::nearLights` Spatial Grid and Dedicated Page Vulkan upload

**Date:** 2026-12-03
**Branch:** `perf/encode-main-wave2`
**Basis for comparison:**
- Up to wave 1 (up to wave PR #2012): `.bench/perf-20261203T083255Z-95104`
- After the wave 1 (PR #2012): `.bench/perf-20261203T091623Z-85866` ( `27991c4dd`, till PR #2011 `ClothGpu` and PR #2013 `elemental-lights-statuses`)
-  2 wave (total): `.bench/perf-20261203T102650Z-27939` (4 scene) and control run `market` `.bench/perf-20261203T105038Z-72556`

---

## 1. Standard with numbers (base after wave 1, Ryzen 3950X + RTX 3080, Vulkan `1728×1117`, `quiet`)

| Scene | Active CPU | `encode` | `encode_main` | `world_pre_frame` | `wind_prepare` | `storage_commit` | `clusters_commit` | `encode_record` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 3.239 ms | 1.392 ms | **0.701 ms** | 0.305 ms (unacc. 0.125 ms) | 0.096 ms | 0.114 ms (`plan_copy` 0.071) | 0.087 ms | 0.712 ms |
| `market-walk` | 3.748 ms | 1.545 ms | **0.802 ms** | 0.343 ms (unacc. 0.143 ms) | 0.125 ms | 0.150 ms (`plan_copy` 0.100) | 0.115 ms | 0.768 ms |
| `forest` | 3.204 ms | 1.430 ms | **0.690 ms** | 0.289 ms | 0.118 ms | 0.124 ms | 0.095 ms | 0.761 ms |
| `combat` | 3.046 ms | 1.246 ms | **0.616 ms** | 0.251 ms | 0.094 ms | 0.109 ms | 0.076 ms | 0.651 ms |

The three largest remaining CPU sources in the `encode_main`:
1. **`wind_prepare` (`0.094–0.125 ms`) + cascade `storage_commit` (`0.109–0.150 ms`):** `VisualObjects::preFrameUpdateWind()` each frame is counted to CPU `WorldWind::shaderMatrix` for ~780–1,060 static/movable objects quotes and rewrites their 64-bytes `InstanceDesc` in `InstanceStorage` (~50–68 KB and ~800–1,060 `patch_blocks` each frame).
2. **Unaccounted for part `world_pre_frame` (`0.125–0.143 ms`):** `pfxGroup.tick(tickCount)` it didn't have its own profiler area; inside it, `PfxBucket::buildSsbo()` for each active unit of transparent particles (smoke/vapor) causes `LightGroup::nearLights(p.pos, 300.f, lights)`, which each frame makes **full linear passage through all ~1,500 light sources `NEWWORLD.ZEN`** (plus local allocation of `std::vector<LightGroup::Near>` for each packet).
3. **Competition for `mmapSync` in Tempest Vulkan (`clusters_commit` `0.076–0.115 ms`):** `InstanceStorage::patchGpu` (up to 4 MB, updated by `uploadMain` background stream) shared a total 128 MB `BufferHeap::Upload` page and its `mmapSync` with small main stream buffers (`DrawClusters::patch`, `uboGlobalPf`, `pfxGpu`). During `prepareGlobals`, the main stream in `clusters_commit` immediately after `instanceMem.commit` was waiting for `mmapSync` to be occupied by the stream `uploadMain`.

---

## 2. How to decide and what traps

1. **GPU static wind (`WorldWind`):**
   - The classic approach is to shift `mat[1].xz` in the top shader according to the general parameters of the wind from the top shader `SceneDesc` (`worldWind`, `worldWindPrev`).
   - ** 1 Trap – Bit collisions in `InstanceDesc`:**
     - `animPtr`  `vsm_rendering.comp:128` checks `if(obj.animPtr == 0)` as a sign of a static object; and there's `BoughJointTag`, too `CanopyVertexNormal`.
     - `deformPtr`  `deformCount == 0` is free for `Static`/`Movable` objects without `bandCluster`: `tree_bough_dissolve.glsl` check out **bit 31** (`BoughBandTag = 0x80000000u`), and skin wrinkles (`wrinkleBits`) written for `Animated` (`BK_SKIN`).
     - Solution: **bit 30** (`GpuWindTag = 0x40000000u`, `0xC0000000u == 0x40000000u` mask) with `deformCount == 0`,  `0..23` (`0x00FFFFFFu`) bits store `magnitude / 0.1f` with an accurate 24-bit mantissa float32 (`~6e-9`).
   - **Trap 2 — TAA motion vectors and culling:**
     - `vertex_process.glsl` applies `worldWind` to `obj.mat` before `foliageMove`, `normal` and `pos`, a in `MAT_MOTION` applies `worldWindPrev` to `prevMat` – at pause/first frame/jump of the clock `worldWindPrev == worldWind` and `prevDelta == 0` is bitwise.
     - `visibility_pass.comp`  `vsm_cull_meshlets.comp` ( `BK_SKIN|BK_MORPH|BK_STRAND == 0`) also uses `applyWorldWind` to match the rendering of the culling box.
   - ** 3 Trap – Dynamic Flag Change:** change `setWind` (including `intensity`) or `setDeformation` (`deformCount` `0 <-> >0`) the object between the GPU wind and the CPU Folback `objectsWind`  `syncWindState()`.
   - **Disable switch:** `JIVAT_WIND_GPU=0` returns the previous CPU path `objectsWind`.

2. **2D spatial net `LightGroup::nearLights()`:**
   - Lazy 2D-grid over XZ (`CellCm = 1024.f`) with `FlickerPadCm = 16.f` (flicker lamps shifts position to `<= 5 cm`, so the tics of the **non-disable** flicker grid!).
   - Disability only on `alloc`, `free`, `setPosition`, `setEnabled`, `setRange`, `setFlicker` (and protected if in `tick` real position/radius will be over the reserve – insurance `maxRange` and `paddedRadius`).
   - Deduplication through `spatialStamp` generation `spatialStampGen` (without `memset` for each request) and accurate 3D-checking `(l.pos - at).quadLength() < (l.range + reach)^2` guarantee **battered**.
   - Reused `scratchNearLights` in `PfxBucket` removes the local allocation of the vector.
   - Add a `FrameProfile::Zone::PfxTick` zone around the `pfxGroup.tick(tickCount)`.

3. **Dedicated page for large `BufferHeap::Upload` SSBO in Tempest Vulkan (`VAllocator::alloc`):**
   - ** 1 (experience rejected by measurement):**  `vkMapMemory(0, VK_WHOLE_SIZE)` constant on 128 MB page `DEVICE_LOCAL | HOST_VISIBLE` (BAR1) doubled `clusters_commit` (`0.087 → 0.043 ms`), but on RTX 3080 (256 MB BAR1) slowed down `storage_upload_execution_elapsed` to **4.3×** (`0.070 → 0.298 ms`, a drop in write speed from `~11 GB/s` to `~2.5 GB/s`) and worsened `encode_record` (`0.712 → 0.859 ms`) due to pressure on the BAR1.
   - **Final decision:** for `BufferHeap::Upload` `StorageBuffer` of size `>= 512 КБ` (`UploadDedicatedSize`,  `InstanceStorage::patchGpu`) is first set to `memRq.dedicated = true` – the buffer gets its own `VkDeviceMemory` and its `mmapSync`, completely eliminating `clusters_commit` blockage by `uploadMain` stream while maintaining the original `storage_upload` (`0.076 ms`) speed; and `encode_record` (`0.625–0.755 ms`).

---

## 3. Acceptance criteria

- Zero visual simplifications: geometry, shadows, HiZ, TAA motion vectors and light on particles coincide with the reference.
- All C++ contracts (`gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test`, `gothic-wcb-contract`, `engine-platform-link`, `engine-rpg-link`) are all passed.
- `engine_layers.py check --base origin/main` (`+0`), `debt.py check --base origin/main` (`PASS`), `check.py run --all` green.
-  Ryzen (`scripts/perf.sh market market-walk forest combat`) Measurable decrease in `encode_main` and `Active CPU`  1 (`.bench/perf-20261203T091623Z-85866`) wave without regression GPU frame time.

---

## 4. Measurement results

Freeze on Ryzen 3950X + RTX 3080 (Vulkan `1728×1117`, `quiet`, `scripts/perf.sh market market-walk forest combat`).
*Note:* between the 1 (`27991c4dd`) wave measurement and the 2 (`7930bfdaf`) wave branch in `main` also infused PR #2011 (`ClothGpu` cloaks `+5..6` draw calls in `market`/`market-walk`) and PR #2013 (`elemental-lights-statuses`).

### Summary of `encode_main` and key sub-zone (MS/frame, average for submitted-frames)

| Scene | Metric | To the wave 1 | Wave 1 | Wave 2 | Δ to wave 1 | Δ to base |
|---|---|---:|---:|---:|---:|---:|
| **`market`** | `encode_main` | 1.055 | 0.701 | **0.641** | **-8.7%** | **-39.3%** |
| | `world_pre_frame` | 0.577 | 0.305 | **0.247** | **-18.9%** | **-57.2%** |
| | `wind_prepare` | 0.322 | 0.096 | **0.000** | **-100.0%** | **-100.0%** |
| | `clusters_commit` | 0.086 | 0.087 | **0.057** | **-35.0%** | **-34.1%** |
| | `pfx_tick` (new-zone) | — | — | **0.089** | — | — |
| | `encode` | 1.764 | 1.392 | **1.373** | **-1.4%** | **-22.2%** |
| **`market-walk`** | `encode_main` | 1.071 | 0.802 | **0.697** | **-13.0%** | **-34.9%** |
| | `world_pre_frame` | 0.576 | 0.363 | **0.295** | **-18.8%** | **-48.8%** |
| | `wind_prepare` | 0.316 | 0.125 | **0.000** | **-100.0%** | **-100.0%** |
| | `clusters_commit` | 0.106 | 0.115 | **0.072** | **-37.8%** | **-32.2%** |
| | `encode` | 1.675 | 1.418 | **1.327** | **-6.4%** | **-20.8%** |
| | `Active CPU` (mean / p50) | 3.713 / 3.853 | 3.600 / 3.690 | **3.444 / 3.503** | **-4.3% / -5.1%** | **-7.2% / -9.1%** |
| **`forest`** | `encode_main` | 0.984 | 0.690 | **0.536** | **-22.3%** | **-45.5%** |
| | `world_pre_frame` | 0.483 | 0.253 | **0.139** | **-45.1%** | **-71.2%** |
| | `wind_prepare` | 0.324 | 0.118 | **0.000** | **-100.0%** | **-100.0%** |
| | `clusters_commit` | 0.089 | 0.095 | **0.061** | **-36.1%** | **-31.7%** |
| | `storage_commit` | 0.181 | 0.124 | **0.110** | **-11.6%** | **-39.3%** |
| | `encode` | 1.709 | 1.397 | **1.239** | **-11.3%** | **-27.5%** |
| | `Active CPU` (mean / p50) | 3.498 / 3.554 | 3.322 / 3.312 | **3.065 / 3.085** | **-7.8% / -6.9%** | **-12.4% / -13.2%** |
| **`combat`** | `encode_main` | 0.937 | 0.616 | **0.526** | **-14.7%** | **-43.9%** |
| | `world_pre_frame` | 0.495 | 0.251 | **0.174** | **-30.8%** | **-64.9%** |
| | `wind_prepare` | 0.302 | 0.094 | **0.000** | **-100.0%** | **-100.0%** |
| | `clusters_commit` | 0.084 | 0.076 | **0.054** | **-29.2%** | **-35.8%** |
| | `encode` | 1.530 | 1.223 | **1.127** | **-7.9%** | **-26.3%** |

###  `InstanceStorage` counters and `WorldWind`

| Scene | `wind_computed` (w1 → w2) | `patch_bytes` (w1 → w2) | `patch_blocks` (w1 → w2) |
|---|---:|---:|---:|
| `market` | 774.7 → **0.0** | 797.8 KB → **764.3 KB** | 3514.6 → **3364.8** |
| `market-walk` | 1057.7 → **0.0** | 1088.6 KB → **976.9 KB** | 4757.6 → **4250.6** |
| `forest` | 933.8 → **0.0** | 859.2 KB → **801.1 KB** | 3769.9 → **3498.4** |
| `combat` | 734.8 → **0.0** | 677.8 KB → **719.3 KB** | 2978.2 → **3151.7** |

### Observations for the next wave
- `encode_main` wave-by-wave 1+2 downgraded **35%–46%** (`1.055 → 0.641`, `1.071 → 0.697`, `0.984 → 0.536`, `0.937 → 0.526 ms`).
- The next big goals inside `encode`: `encode_record` (`0.625–0.755 ms`), `storage_plan_copy` (`0.071–0.093 ms`), `pfx_tick` (`0.041–0.098 ms`) and diagnosis of `pfx_prepare`/`commit_ubo` growth after  `ClothGpu`/Distribution of BAR1 Pages.
