# Optimization of rendering - Phase 6

Plan: [`docs/render-opt-phase6-plan.md`](../../../docs/render-opt-phase6-plan.md)

---

##  6.1 — VisBuffer-AlphaTest and 4 basket VIS_RESOLVE_FOLIAGE

Date: 2026-12-08. Branch: `feat/nanite-phase6-1-atest-foliage`.

### Goal and acceptance criteria
- **6.1a (Pre-texture reject + lineage `visPayloadCap_`):** transfer the `zbuffer` test and add an early `depthKey <= uint(visBuf64[pixIdx] >> 32ul)` (Vulkan) / `visDepth32[pixIdx]` (Metal) in `vis_hw_raster.frag` (`-DATEST`) strictly prior to reading `bucket[visBucketId]` and texture sampling and increase `visPayloadCap_` (`524 288 → 1 048 576` at `clusterPoolMb ≥ 256`) to eliminate the overflow of `view-3/4` forest back into the forest `GBuffer`.
- **6.1b (SW Compute AlphaTest):** implement compute rasterizer `vis_sw_raster_at64.comp` / `vis_sw_raster_at32_{depth,id}.comp` with analytical derivatives `uv` (`textureGrad`), `BK_HASHED_ALPHA` and early depth test prior to texture sampling; switcher `JIVAT_VISBUFFER_ATEST_SW=0|1` / `[INTERNAL] visBufferAlphaTestSw` (`JIVAT_VISBUFFER_ATEST_SW_PX=16`).
- **6.1c (4-I'm a basket `VIS_RESOLVE_FOLIAGE`):** to extract the pixels of leaves/trees /SSS/`AlphaTest` (`rigPoseRef != 0`, `BK_FOLIAGE`, `BK_CROWN`, `BK_SSS`, `BK2_ALPHA_TEST`) without severe surface effects in lightweight `VIS_RESOLVE_FOLIAGE` (`TILE_FOLIAGE_BIT = 8u`, `LIGHT < FOLIAGE < HEAVY` fusion lattice) with switch `JIVAT_VIS_FOLIAGE_BIN=0|1` / `[INTERNAL] visFoliageBin`.

### Implementation
- **6.1a (`Jivat/shader/materials/vis_hw_raster.frag`, `visbuffer.{h,cpp}`, `clusterpagepool.cpp`):**
  -  `JIVAT_VISBUFFER_ATEST_EARLY_REJECT=0|1` / `[INTERNAL] visBufferAlphaTestEarlyReject` (default `1`), `1024u` bit in `push.clusterCount`.  Metal `visSwId32[pixIdx] = 0u` is performed strictly after alpha testing and validation `swDepthKey`.
  -  `ClusterPagePool::ensureVisBufferQueues()` `visPayloadCap_` is the default `1 048 576` at `poolBudgetMb() >= 256u` (redefinition of `JIVAT_VIS_PAYLOAD_CAP` / `[INTERNAL] visPayloadCap`, range `[65 536; 2 097 152]`), `visDrawIndirect*` extended to `52` `uint` (`[48..51]` for `SW_AT`), `visIndexListsGpu_` - up to `7 × cap`.
- **6.1b (`Jivat/shader/materials/{vis_sw_raster.comp,cluster_bvh_common.glsl,cluster_bvh_eval.comp,cluster_page_cull.comp,vis_hiz_retest.comp}`, `visbuffer.{h,cpp}`, `clusterpagepool.cpp`, `shaders.{h,cpp}`, `shader/CMakeLists.txt`):**
  - Added lists `vis_sw_raster_at64.comp`, `vis_sw_raster_at32_depth.comp`, `vis_sw_raster_at32_id.comp` post-HW-AT launch `VisBuffer::rasterizeAlphaTest()` closing render pass (`cmd.setFramebuffer({})`) and automatic rollback in `AT1`/`AT2` with an empty shader or `atSwPx == 0`.
  - Based on measurements on `ryzen-win` RTX 3080 (see para below) switch **`JIVAT_VISBUFFER_ATEST_SW` / `[INTERNAL] visBufferAlphaTestSw` left with `0` (opt-in by default)**whole code 6.1b and tests saved.
- **6.1c (`Jivat/shader/materials/{vis_tile_classify.comp,vis_resolve.frag}`, `visbuffer.{h,cpp}`, `shaders.{h,cpp}`, `shader/CMakeLists.txt`):**
  -  8 permutations of `vis_resolve_foliage{,_att}{,_orm}{,_hist}.frag` (`VIS_HAS_TREE_DEFORM` without Q `VIS_HAS_OBJ_HEAVY` / `VIS_HAS_SURFACE_MAPS` / `VIS_HAS_LANDSCAPE_BLEND` / `VIS_HAS_GRASS`).
  -  `JIVAT_VIS_FOLIAGE_BIN=0|1` / `[INTERNAL] visFoliageBin` (default `1`) switch, with a recoil to 3 basket `HEAVY` (`flags & 4u == 0`).

### Measurements and checks

#### 1. Apple M1 Pro Metal (`JIVAT_MS=1` and `JIVAT_MS=0`)
- `gothic-mesh-impostor-test --gpu` (`3 097` checks `JIVAT_MS=1` and `=0`) — **PASS**:
  - **6.1a early-reject:** `MAE = 0` (`max = 0`);
  - **6.1b opt-in SW-AT (`atSwPx=64`, `cap=1 048 576`):** against HW-AT `MAE = 0` (`max = 0`, including oblique multi-mip comparison front/back) against legacy GBuffer `MAE <= 0,000387` (`max = 1`);
  - **6.1c `VIS_RESOLVE_FOLIAGE`:** `MAE = 0` (`max = 0`) against unbinned and 3-bin fallback.
- `gothic-cluster-lod-test` — **PASS**.
- `gothic-vsm-grid-test` (`79 114` check-up) — **PASS**.
- `gothic-island-content-test` (`42 588` check-up) — **PASS**.
- `gothic-island-program-test` (`835` check-up) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`2560×1440` native)

**empirical result 6.1b (`JIVAT_VISBUFFER_ATEST_SW` on `perf-trees.bench` `content-forest-1024-45k-atest`):**
- Comparison `p61-trees-61a` (`early=1, atSw=0, fol=0`, `84,8 °C / 1710 MHz`) vs `p61-trees-on` (`early=1, atSw=1, fol=1`, `85,3 °C / 1680 MHz`):
  - 6.1b reduced `VisBuffer-HW-AlphaTest` to **`−0,227 / −0,344 / −1,696 мс`** to `view-1/2/3`,  `VisBuffer-SW-AlphaTest` added **`+0,360 / +0,485 / +2,139 мс`** (**net-deceleration `+0,133 / +0,141 / +0,443 мс`** to the pass divergent `textureGrad` in compute against  Mesh Shaders + TMU quad units RTX 3080).
  - By user decision (similar to `JIVAT_LANDSCAPE_VISBUFFER=0` in 5.2) `JIVAT_VISBUFFER_ATEST_SW` is converted to **`0` (opt-in default)** with code and GPU tests saved 6.1b.

**Final Defaults Stage 6.1 (`p61-trees-off` `1815 MHz` vs `p61-trees-final` `1845 MHz`, `6.1a + 6.1c, atSw=0, cap=1 048 576`):**

| Racource (`perf-trees.bench`, 1440p) | `off` P50 | `final` P50 | Delta | Key passages GPU P50 |
|---|---:|---:|---:|---|
| `view-1` (forest) | `19,591 мс` | **`17,917 мс`** | **`−1,674 мс` (`−8,5 %`, `+38` staff)** | `VisBuffer-HW-AlphaTest`: `6,087 → 4,832 мс` (`−1,254 мс`, `−20,6 %`), `VisBuffer-Resolve`: `1,296 → 1,035 мс` (`−0,261 мс`, `−20,1 %`) |
| `view-2` | `13,057 мс` | **`12,825 мс`** | **`−0,233 мс` (`−1,8 %`)** | `VisBuffer-Resolve`: `0,282 → 0,220 мс` (`−0,061 мс`, `−21,6 %`) |
| `view-3` (smear-out) | `16,047 мс` | **`15,387 мс`** | **`−0,660 мс` (`−4,1 %`, `+22` frame)** | `GBuffer`: `2,203 → 1,478 мс` (`−0,725 мс`, `visPayloadCap_=1 048 576` clear out), `VisBuffer-Resolve`: `0,164 → 0,127 мс` (`−0,037 мс`, `−22,6 %`) |
| `view-4` (`300 м`, imposture) | `7,155 мс` | **`7,153 мс`** | `−0,002 мс` (`0` regression) | — |
| `view-5` (run) | `18,088 мс` | **`16,620 мс`** | **`−1,467 мс` (`−8,1 %`, `+40` staff)** | `VisBuffer-HW-AlphaTest`: `4,149 → 3,286 мс` (`−0,863 мс`, `−20,8 %`), `VisBuffer-Resolve`: `1,302 → 1,054 мс` (`−0,248 мс`, `−19,0 %`) |
| **Peak VRAM** | `4 392 МиБ` | **`4 475 МиБ`** | `+83 МиБ` | `visPayloadCap_=1M` + `7×` index-list |

**`highpoly-nanite.bench` (`p61-hp-final`, `DISP=1`, `ATEST_SW=0`):**
- `view-1-closeup`: **`10,011 мс`** (`P95 10,354 мс`, `VisBuffer-Resolve 1,422 мс`, `VisBuffer-Disp-HW 1,093 мс`);
- `view-2-flythrough`: **`9,460 мс`** (`P95 9,837 мс`);
- `view-3-dense-city`: **`10,122 мс`** (`P95 10,300 мс`);
- Peak VRAM: **`4 709 МиБ`** (`0` regression relative to the Phase Base 6 `10,63 / 10,08 / 10,80 мс`).

**Deterministic parity `TAA=0` (`p61-det-off` vs `p61-det-on`):**
- `far-300`: `MAE = 0,100/255`;
- `inside` (`1,45/255`) and `near-30` (`1,16/255`): the trunks and inner needles have zero divergence (`0`-diff), differences at crown edges grass and waterfall are associated solely with wind/waterfall phase shift on 1 frame at `wait 5000` (consistent with baseline Phase assessment 5.3 `1,49/255`).

![Parity Stage 6.1](p61-atest-foliage-parity.jpg)

---

##  6.2 — Half-Res probe_ambient and joint double-sided apsemble

Date: 2026-12-08. Branch: `feat/nanite-phase6-2-halfres-probe-ambient`.

### The negative experiment `OpaqueLighting` (`DirectSunLight-VSM` + `AmbientLight`)
- The original hypothesis is to combine `DirectSunLight-VSM` and `AmbientLight` into a single uber shader for the `opaque_lighting_vsm_probes_orm`  elimination of the second reading of the G buffer checked on `ryzen-win` RTX 3080 (`2560×1440` native).
- The combined shader slowed down the lighting in all 8 angles (**`+5,7…+13,2 %`**, `+0,043…+0,178 мс`;  `perf-trees/view-1` with equal `1710 MHz` — **`1,346 → 1,523 мс`**, `GPU Total 18,739 → 19,426 мс`) due to increased VGPR pressure (SH array `sh[7]` + VSM) and SM occupancy, while the second reading G-buffers in a separate `AmbientLight` already hitting L2-cache.
-  `OpaqueLighting` experiment rejected in favor Half-Res `probe_ambient` + joint bilateral upsample.

### Implementation Half-Res `probe_ambient` + Joint Bilateral Upsample
- Switch with priority `override > env > ini`: `JIVAT_GI_AMBIENT_HALF_RES=0|1` / `[INTERNAL] giAmbientHalfRes=0|1` (by default `1`; `=0` returns full-time `probe_ambient.frag`).
- **Modules:** `Jivat/common/graphics/giambienthalfres.h`, `Jivat/common/graphics/{renderer.h,renderer_settings.cpp,renderer_gi.cpp,renderer.cpp,shaders.{h,cpp}}`, `Jivat/common/settings.cpp`, `Jivat/shader/lighting/rt/{probe_ambient_common.glsl,probe_ambient_half.comp,probe_ambient_apply.frag,probe_ambient.frag}`, `Jivat/shader/CMakeLists.txt`.
- **`probe_ambient_half.comp` (`ceil(W/2) × ceil(H/2)`, marker `GI-Ambient-Half`):** runs in `LightingPrep` after `prepareGi` at `cmd.setFramebuffer({})` (without unnecessary render pass), selects the nearest non-celestial pixel (`bestZ < 1.0`) in the `2×2` quad stores the result in units of `probeStoreScale` (excluding overflow FP16 at brightness `> 65504`), certainly calculates `skyVisibilitySum` and writes `halfDiffSky` (`RGBA16F`), `halfDepth` (`R32F`), `halfNormal` (`R32U`), `halfFolCrown` (`RGBA16F`).
- **`probe_ambient_apply.frag` (`AmbientLight` existent `sceneLinear` `Tempest::Readonly` render pass):** perform 4-tap depth (`sigma = 6 %`) + normal (`ndot^8`) joint bilateral upsample with `bestTap`-Followback multiply by `1 / probeStoreScale` strictly after the apsemplate and evaluate the full-permitted BRDF (`contactAo`, `hair`, `eye`, `skin`, `ownMaterial`, `wetCoat`, `cloth`, `crownThrough`, `emissive`).

### Measurements and checks

#### 1. Apple M1 Pro Metal (`JIVAT_MS=1` and `=0`)
- `gothic-mesh-impostor-test --gpu`: `51 510` (`JIVAT_MS=1` and `=0` — **PASS**; synthetic `65×65` test `MATERIAL_MAPS` and non-`MATERIAL_MAPS`: `flatMae = 0,000326`, `bgEdgeMaxErr = 0,000977`, `foliageEdgeMaxErr = 0,000977`, `maxHalfDiffSky = 1598`, `0` NaN/Inf; live RT-GI test for `JIVAT_RT=1`: `51 511` prov., `MAE = 0` with `JIVAT_RAIN_WETNESS=1`).
- `gothic-cluster-lod-test` — **PASS**.
- `gothic-vsm-grid-test` (`79 114` check-up) — **PASS**.
- `gothic-island-content-test` (`42 588` check-up) — **PASS**.
- `gothic-island-program-test` (`835` check-up) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`2560×1440` native, `JIVAT_GI_AMBIENT_HALF_RES=0` vs `1`)

| Scene and perspective (`1440p` nativity) | `off` Ambient | `on` (`Half + Apply`) | Delta Ambient | Acceleration Ambient | GPU P50 (`off → on`) |
|---|---:|---:|---:|---:|---|
| `highpoly-nanite` `view-1-closeup` (`DISP=1`) | `0,583 мс` | `0,154 + 0,247 = 0,400 мс` | **`−0,182 мс` (`−31,3 %`)** | **`1,46×`** | `9,669 → 9,755 мс` (heat-drift `65 °C / 1905 MHz → 78 °C / 1860 MHz`) |
| `highpoly-nanite` `view-2-flythrough` (`DISP=1`) | `0,385 мс` | `0,122 + 0,151 = 0,272 мс` | **`−0,113 мс` (`−29,3 %`)** | **`1,41×`** | `9,183 → 9,214 мс` |
| `highpoly-nanite` `view-3-dense-city` (`DISP=1`) | `0,450 мс` | `0,135 + 0,173 = 0,308 мс` | **`−0,141 мс` (`−31,4 %`)** | **`1,46×`** | `9,674 → 9,707 мс` |
| `perf-trees` `view-1` | `0,625 мс` | `0,162 + 0,227 = 0,389 мс` | **`−0,236 мс` (`−37,7 %`)** | **`1,61×`** | — |
| `perf-trees` `view-2` | `0,593 мс` | `0,159 + 0,217 = 0,376 мс` | **`−0,217 мс` (`−36,6 %`)** | **`1,58×`** | — |
| `perf-trees` `view-3` | `0,532 мс` | `0,147 + 0,205 = 0,352 мс` | **`−0,180 мс` (`−33,8 %`)** | **`1,51×`** | — |
| `perf-trees` `view-4` (`300 м`) | `0,370 мс` | `0,118 + 0,135 = 0,253 мс` | **`−0,117 мс` (`−31,6 %`)** | **`1,46×`** | `7,563 → 7,504 мс` (`−0,059 мс`) |
| `perf-trees` `view-5` | `0,645 мс` | `0,159 + 0,238 = 0,396 мс` | **`−0,249 мс` (`−38,6 %`)** | **`1,63×`** | — |

- *Heat mode running:* `p62hr-trees-on` it was launched right after the heated `p62hr-hp-on`, reaching `87,1 °C` with a decrease in SM frequency from `1710 → 1665 / 1509 MHz`, which caused the thermal shift of `+3,1 %` of the rest the total P50 masked the passageways on heavy forest species with net acceleration of the Ambient passage itself on **`−29,3…−38,6 %`** (`−0,113…−0,249 мс`) in all 8 angles.
- **Peak VRAM:** `4 815 → 4 782 МиБ` (`highpoly-nanite`), `4 417 → 4 426 МиБ` (`perf-trees`).
- **Deterministic parity `TAA=0` (`highpoly-shots-det.bench`, `view-1-closeup`):** **`MAE = 0,383/255`** (`<= 0,5/255`),  `inside` and `near-30` (`1440p`) zero halo along the contours of needles/walls and zero light leakage across the depth boundaries.

![Parity Stage 6.2](p62-halfres-probe-ambient-parity.jpg)

---

##  6.3 – Optimize RT-GI (`GI-Alloc` + `GI-Lighting` + stable `relitPeriod`)

Date: 2026-12-08. Branch: `feat/nanite-phase6-3-rtgi`.

### Implementation
- **Switches (`override > env > ini`, all enabled by default):**
  - `JIVAT_GI_ALLOC_STRIDE=1|2` / `[INTERNAL] giAllocStride=2`
  - `JIVAT_GI_ACTIVE_DISPATCH=0|1` / `[INTERNAL] giActiveDispatch=1`
  - `JIVAT_GI_STABLE_RELIT=0|1` / `[INTERNAL] giStableRelit=1`
- **Modules:** `Jivat/common/graphics/{giopt.h,renderer.h,renderer_settings.cpp,renderer_gi.cpp}`, `Jivat/common/settings.cpp`, `Jivat/shader/lighting/rt/{probe_common.glsl,probe_allocation.comp,probe_aux.comp,probe_lighting.comp}`.
- **6.3a — 2×2 Jittered `GI-Alloc` (`probeVote` + `probeAlocation`):** both compute passes are launched on `ceil(W/2) × ceil(H/2)` with `ivec2(frameId & 1u, (frameId >> 1u) & 1u)` shift and `if(tidSh == 0xFFFFFFFFu) return;` protection after the second `barrier()` for tiles outside the odd boundary;  `restart || lightReset || !camHistory.continuous` is performed automatic 1-frame full-permit warming up.
- **6.3b — Active-probe `dispatchIndirect` + stable `relitPeriod`:**
  - `probeClear` headline-setting 3 indirect-team `{0, 1, 1, 0}` in `gi.activeProbes`; `probeMakeHash` / `probeMakeHashOrdered` still insert all living traced probes into `hashTable` while condensing `lightingCmd`, `relightCmd` and `relightNewCmd` (with `<= 65535u` group limitation by X and uniform grid/workgroup-stride cycles with final `barrier()` in `probeLighting`).
  - `GiOpt::computeRelitPeriod` keeps the minimum `8u` period (does not double the number of rays to 64 when FPS falls below 43) and keeps the exact number of rays `alpha = 1 - exp(-dt / giTau)`.

### Measurements and checks

#### 1. Apple M1 Pro Metal (`JIVAT_MS=1` and `=0`)
- `gothic-mesh-impostor-test --gpu`: `53 147` checks (**PASS** with `JIVAT_MS=1` and `=0`; 4-staffing `stride=2` `GI-Alloc` + `1×1` edge guard `probes=649`, compaction + `ORDERED` + zero-probe `dispatchIndirect(0/16/32)`).
- Empirical Verification of Borders Borders (`1 808` checks Metal `MS=1/0`): `giProbeHashRecords`, odd size `65×33`/`33×17`, `count==0`, `newCount > maxProbes`, 65 536 probes with stride-wrapping, `ORDERED` zero-probe `dispatchIndirect` — **PASS**.
- `gothic-cluster-lod-test`, `gothic-vsm-grid-test` (`79 114`), `gothic-island-content-test` (`42 588`), `gothic-island-program-test` (`835`) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`2560×1440` native, `off` vs `on`)

| Scene and perspective (`1440p` nativity) | `GI-Alloc` (`off → on`) | `GI-Lighting` (`off → on`) | Others GI (`Trace + Hash`) | GPU P50 (`off → on`) |
|---|---:|---:|---:|---|
| `highpoly-nanite` `view-1-closeup` | `0,243 → 0,113 мс` (**`−53,6 %`**) | `0,600 → 0,545 мс` (`−9,2 %`) | `0,046 → 0,047 мс` | `9,537 → 9,534 мс` (`59,6→77,1 °C`) |
| `highpoly-nanite` `view-2-flythrough` | `0,234 → 0,121 мс` (**`−48,5 %`**) | `0,656 → 0,600 мс` (`−8,6 %`) | `0,130 → 0,130 мс` | `9,085 → 9,099 мс` |
| `highpoly-nanite` `view-3-dense-city` | `0,261 → 0,133 мс` (**`−49,0 %`**) | `0,424 → 0,327 мс` (**`−22,9 %`**) | `0,040 → 0,040 мс` | `9,555 → 9,502 мс` (`−0,053 мс`) |
| `perf-harbour-night` `view-1` | `0,212 → 0,100 мс` (**`−52,7 %`**) | `0,512 → 0,421 мс` (**`−17,8 %`**) | `0,043 → 0,043 мс` | `5,692 → 5,489 мс` (**`−0,203 мс`, `−3,6 %`**) |
| `perf-harbour-night` `view-2` | `0,227 → 0,108 мс` (**`−52,7 %`**) | `0,557 → 0,441 мс` (**`−20,8 %`**) | `0,045 → 0,045 мс` | `6,098 → 5,859 мс` (**`−0,239 мс`, `−3,9 %`**) |
| `perf-harbour-night` `view-3` | `0,232 → 0,105 мс` (**`−54,6 %`**) | `0,556 → 0,501 мс` (`−9,9 %`) | `0,045 → 0,047 мс` | `6,118 → 5,919 мс` (**`−0,199 мс`, `−3,2 %`**) |
| `perf-harbour-night` `view-4` | `0,221 → 0,099 мс` (**`−55,1 %`**) | `0,618 → 0,540 мс` (`−12,7 %`) | `0,048 → 0,048 мс` | `6,943 → 6,769 мс` (**`−0,174 мс`, `−2,5 %`**) |
| `perf-trees` `view-1` | `0,282 → 0,121 мс` (**`−57,1 %`**) | `1,552 → 1,282 мс` (**`−17,4 %`**) | `0,477 → 0,351 мс` (`−26,4 %`) | `18,575 → 18,620 мс` (summarily GI **`−0,558 мс`**) |
| `perf-trees` `view-2` | `0,308 → 0,145 мс` (**`−52,8 %`**) | `0,594 → 0,516 мс` (`−13,1 %`) | `0,039 → 0,034 мс` | `13,334 → 13,336 мс` (GI `−0,246 мс`) |
| `perf-trees` `view-3` | `0,279 → 0,129 мс` (**`−53,7 %`**) | `0,856 → 0,739 мс` (`−13,6 %`) | `0,049 → 0,041 мс` | `16,155 → 16,326 мс` (GI `−0,275 мс`) |
| `perf-trees` `view-4` (`300 м`) | `0,257 → 0,131 мс` (**`−49,0 %`**) | `0,393 → 0,325 мс` (`−17,4 %`) | `0,037 → 0,038 мс` | `7,483 → 7,306 мс` (**`−0,177 мс`, `−2,4 %`**) |
| `perf-trees` `view-5` | `0,289 → 0,126 мс` (**`−56,4 %`**) | `1,689 → 1,414 мс` (`−16,3 %`) | `1,668 → 1,001 мс` (**`GI-Trace −40,7 %`**) | `17,697 → 16,984 мс` (**`−0,713 мс`, `−4,0 %`**; GI **`−1,104 мс`**) |

- **Deterministic parity `TAA=0` (`highpoly-shots-det.bench`, `view-1-closeup`):** **`MAE = 0,228/255`** (`<= 0,3/255`), 99- `4/255` percentile, without artifacts on geometry/folio.
- **Convergence of day by night (`JIVAT_GI_JUMP_RESET=0`):**  `60 FPS` contract (`dt = 16,67 мс`, `relitPeriod = 8u`, `0,133 с` cycle) is in the `<= 1,1 с`; in `30 FPS`-recording of the test bench (`dt = 33 мс`, `p63-gi-decay-shots`) hut and cave fade to night equilibrium for `~1,9–2,0 с` (adopted by the user in favor of protection against drawdowns on the ground `<43 FPS`). The `60 FPS` contract of this date stopped at 20:10, before the sunset, and could not see GI; since 2026-12-30 it goes over the sunset ([log](../../../docs/render-opt-phase6-plan.md#log), [#3148](https://github.com/kaifaty/GothicAI/issues/3148)).

![Parity Stage 6.3](p63-rtgi-parity.jpg)

---

##  6.4 — Half-res reflection, GPU-skip VSM and batching `Update globals`

Date: 2026-12-08. Branch: `feat/nanite-phase6-4`.

### Implementation
- **Switches (`override > env > ini`):**
  - `JIVAT_REFL_HALF_RES=0|1` / `[INTERNAL] reflectionsHalfRes=1`
  - `JIVAT_VSM_EMPTY_SKIP=0|1` / `[INTERNAL] vsmEmptySkip=1`
  - `JIVAT_GLOBALS_BATCH=0|1` / `[INTERNAL] globalsBatch=1`
  - `JIVAT_GLOBALS_PROFILE_MARKERS=0|1` / `[INTERNAL] globalsProfileMarkers=0`
- **6.4a — Half-res 2×2 rotating:** `SurfaceRefl-trace`  `Reflections-trace` (`-DHALF_RES` for `JIVAT_MS=1` and `=0`) rendered in shifted `ceil(W/2) × ceil(H/2)`  phases on `frame` (`TAA=0`-safe); `Pass 2` (`*_taa.frag`) retains `history[0/1]`perform 4-tap depth/normal bilateral recovery with `resolveRepPx` leakless water/material edges and soft blend-clamp on static mirrors (`roughness < 0.10`), and `water_reflection_apply.frag` adapts the `rayT` sample to the `rawSz != fullSz`. Savings on semi-permissible `RGBA16F` `raw` buffers `1440p`: `−21,1 МиБ` on active pass.
- **6.4b — GPU-skip empty `VSM-static-dirty` and conditional `copyVsmFrame`:** `vsm_omni_cache_sync.comp` (after `memoryBarrierBuffer(); barrier();`) fills the 28-word `vsm.cacheDraw` indirect buffer;  `dirty == 0` `vsmVisibilityPass`, `vsmCullMeshlets` and single-battle `ClusterPagePool::cullVsm` (BVH  flat `JIVAT_CLUSTER_BVH=0`) is executed by zero groups `vsmPackDraw0` definitely resets `vsmIndirectCmd`, and both `copyVsmFrame` calls are limited `settings.vsmStatsFrames`.
- **6.4c — Batching and profiling `Update globals`:** `copy_globals.comp` join 5 `copyBuf`- Dispatchy `uboGlobal[0..4]` one-way 5-specific compute;  `ClusterPagePool::prepareFrame` removed quarter-frame CPU zero-upload `pagePriorityGpu_` via PCIe  GPU `visClear` (plus reuse `feedbackScratch_`); in `DrawCommands::commit` single-point `staging`- Buffer for all kinds; optional markers added `Globals-{ubo,lights,clusters,instances,drawcmd,buckets,clusterpool,visibility0}`.

### Measurements and checks

#### 1. Apple M1 Pro Metal (`JIVAT_MS=1` and `=0`)
- `gothic-mesh-impostor-test --gpu` (`71 616`  **PASS** at `MS=1` and `=0`): Water `65×33 → 33×17` `mae = 0,022/255`, PBR `SurfaceRefl` (`r=0.05` & `0.25`) `mae = 0,275/255`, VSM `empty->0 / miss->non-zero / hit->0` + `0`-group `dispatchIndirect`, `copy_globals.comp` 0-bit parity × 5 UBO + `visClear` (`n=13`).
- Empirical boundary tests Challenger (`MS=1/0`, `1×1`, `65×33` 4-phase shoreline, mirror `r=0.05`, VSM `BVH=1/0` + multi-chunk, canary `visClear` on `1`/`13`/`65537`) — **PASS**.
- `gothic-vsm-grid-test` (`79 159` prairie.), `gothic-cluster-lod-test`, `gothic-island-content-test` (`42 588`), `gothic-island-program-test` (`835`) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`2560×1440` native, `off` vs `on`)

| Scene and perspective (`1440p` nativity) | `SurfaceRefl` (trace+taa) | `Reflections` (trace+taa) | `VSM-static-dirty` | `Update globals` | GPU P50 (`off → on`) |
|---|---:|---:|---:|---:|---|
| `highpoly-nanite` `view-1-closeup` | `0,149 → 0,116 мс` (`trace −41,9 %`) | `0,141 → 0,093 мс` (`trace −69,0 %`) | `0,036 → 0,030 мс` (`−17,1 %`) | `0,141 → 0,125 мс` (`−11,6 %`) | `9,339 → 9,409 мс` (`62,4→75,9 °C`) |
| `highpoly-nanite` `view-2-flythrough` | `0,189 → 0,165 мс` (`trace −31,2 %`) | `0,213 → 0,140 мс` (`trace −56,5 %`) | `0,171 → 0,176 мс` (mover.) | `0,281 → 0,287 мс` | `8,912 → 8,925 мс` |
| `highpoly-nanite` `view-3-dense-city` | `0,149 → 0,115 мс` (`trace −43,2 %`) | `0,300 → 0,186 мс` (`trace −57,9 %`) | `0,217 → 0,222 мс` | `0,231 → 0,250 мс` | `9,342 → 9,315 мс` (`−0,027 мс`) |
| `perf-harbour-night` `view-1` | `0,148 → 0,113 мс` (`trace −43,8 %`) | `0,141 → 0,091 мс` (`trace −70,4 %`) | `0,036 → 0,029 мс` (`−20,0 %`) | `0,051 → 0,044 мс` (`−14,0 %`) | `5,474 → 5,394 мс` (`−0,080 мс`) |
| `perf-harbour-night` `view-2` | `0,148 → 0,113 мс` (`trace −45,9 %`) | `0,141 → 0,091 мс` (`trace −70,4 %`) | `0,036 → 0,029 мс` (`−20,0 %`) | `0,060 → 0,053 мс` (`−11,9 %`) | `5,820 → 5,822 мс` |
| `perf-harbour-night` `view-3` | `0,149 → 0,114 мс` (`trace −44,6 %`) | `0,143 → 0,091 мс` (`trace −70,8 %`) | `0,036 → 0,030 мс` (`−17,1 %`) | `0,210 → 0,200 мс` (`−4,9 %`) | `5,917 → 5,839 мс` (`−0,078 мс`) |
| `perf-harbour-night` `view-4` | `0,149 → 0,113 мс` (`trace −44,6 %`) | `0,143 → 0,091 мс` (`trace −70,8 %`) | `0,036 → 0,030 мс` (`−17,1 %`) | `0,110 → 0,099 мс` (`−9,3 %`) | `6,711 → 6,862 мс` |
| `perf-trees` `view-1` | `0,159 → 0,112 мс` (`trace −58,2 %`) | `0,151 → 0,099 мс` (`trace −69,7 %`) | `0,161 → 0,168 мс` | `0,084 → 0,074 мс` (`−12,2 %`) | `18,006 → 18,289 мс` |
| `perf-trees` `view-2` | `0,316 → 0,263 мс` (`trace −36,4 %`) | `0,451 → 0,264 мс` (`trace −55,4 %`) | `0,209 → 0,212 мс` | `0,089 → 0,077 мс` (`−13,8 %`) | `13,086 → 12,986 мс` (`−0,100 мс`) |
| **`perf-trees` `view-3` (water)** | `0,724 → 0,517 мс` (`trace −47,3 %`) | **`1,171 → 0,548 мс` (`trace −63,3 %`)** | `0,038 → 0,031 мс` (`−18,9 %`) | `0,103 → 0,098 мс` (`−5,0 %`) | **`15,858 → 15,084 мс` (`−0,773 мс`, `−4,9 %`)** |
| `perf-trees` `view-4` (`300 м`) | `0,199 → 0,177 мс` (`trace −28,0 %`) | `0,229 → 0,171 мс` (`trace −37,7 %`) | `0,171 → 0,174 мс` | `0,139 → 0,133 мс` (`−4,4 %`) | `7,277 → 7,178 мс` (`−0,099 мс`) |
| `perf-trees` `view-5` | `0,166 → 0,118 мс` (`trace −57,8 %`) | `0,159 → 0,104 мс` (`trace −71,2 %`) | `0,203 → 0,202 мс` | `0,133 → 0,126 мс` (`−5,4 %`) | `16,606 → 16,776 мс` |

- **Profile of submarkers `Update globals` (`p64-det-on`, `JIVAT_GLOBALS_PROFILE_MARKERS=1`):** `Globals-ubo = 0,0031 мс` (`mean 0,0034 мс`), `Globals-clusters = 0,0051 мс`, `Globals-lights = 0,0215 мс`, `Globals-clusterpool = 0,0000 мс` med (`mean 0,0048 мс`), `Globals-drawcmd`/`buckets` `< 0,001 мс`, `Globals-instances = 0,0000 мс` med (`mean 0,0619 мс`).
- **Deterministic parity `TAA=0` (`highpoly-shots-det.bench`, `view-1-closeup`):** **`MAE = 0,114/255`** (`<= 0,5/255`), 99-i percentile `3/255`; on the water and foliage `perf-trees/near-30` zero halo on the coastline and no flickering of mirror glare.

![Parity Stage 6.4](p64-stage64-parity.jpg)

---

##  6.5 Stage – Optimization of CPU `encode_record` and Vulkan command recording

Date: 2026-12-08. Branch: `feat/nanite-phase6-5`.

### Area and deferred elements
-  R2 phase 6.5 is limited to CPU optimization of command recording (`encode_record_ns`): the repository check confirmed the presence of source codes Blender for spruce A only (`scripts/content/mesh3d/blender/fir*`), so the 7 of the remaining tree species is postponed until the original models are ready.

### Implementation (6.5a + 6.5b)
- **Switches (`override > env > ini`):**
  - `JIVAT_ENCODE_BATCH=0|1` / `[INTERNAL] encodeBatch=1`
  - `JIVAT_ENCODE_PROFILE_MARKERS=0|1` / `[INTERNAL] encodeProfileMarkers=0`
  - `JIVAT_VK_ENCODE_BATCH=0|1` (env, default `1`, layer Vulkan in `Tempest`)
- **6.5a —  `DrawCommands` / `PFX` Batching and Subzone `Encode*`:** `encodebatch.h` with pre-baked `BakedDrawTable`/`historySlices[3][2]` tables, determined by `pipeSortKey` (order `Ghost`/`AdditiveLight`/`Transparent` strictly preserved) `PassBindState` (with correct transitions `bindless ↔ !bindless` and `sharesImpl`) and `PfxObjects`/`PfxBucket` per-`fId` workers lists + `PfxBindState` without `L_Pfx`/`pushData`, omission of empty `"Grass"` markers and 8 optional CPU zones `FrameProfile::Zone::Encode*`.
- **6.5b — Removing Real Hot Spots `p65-hp-prof`:**
  1. **`ClusterPagePool::prepareFrame`:**  6 constant scratch vectors are promoted, 64-bit scan `feedbackScratch_` (with tail scalar cycle) is added `std::upper_bound` by `assetPageRanges_` (`O(log N)` with protection against 0-page and unloaded assets)  `uploadStaging_[fi]`/`uploadSlotStaging_[fi]` persistent buffers, single-pass `groupActiveInstances` and single-pass buffers `cullBindingsSnapshot()`.
  2. **`VisBuffer`, `VSM` and `Reactive-clear`:**  2 Elysis of Dead compute Dispatches with `VisBuffer-Disp-SW`  `dispSwPx <= 0.f` (saving `visDispIndirect_`/`visDispAlloc_` resets for `VisBuffer-Disp-HW`), merger 4–5 squash `VSM-cache-sync` one-way `Jivat/shader/virtual_shadow/vsm_cache_reset.comp`, a single-passage convolution `Reactive-clear` in `HairOIT-Resolve` / `Translucent`.
  3. **`Tempest` Vulkan (`JIVAT_VK_ENCODE_BATCH=1`):** L1  bindless descriptor cache on `VCommandBuffer` (save via `newChunk()`,  `VPoolCache::epoch` check on each search), inline `labelBuf[48]` + `reserve(128)` in `VFrameProfileQueries::Region`, elimination of stack zeroing in `VPushDescriptor::pushDirect`/`write()`, lock-free cache `VTexture::mipViews` (default `ComponentMapping` and `is3D == this->is3D`) and per-target stage mask in `ResourceState::onUavUsage`.

### Measurements and checks

#### 1. Apple M1 Pro Metal and CPU-contracts (`JIVAT_MS=1` and `=0`)
- `gothic-mesh-impostor-test` (`548` CPU checks: matrix `EncodeBatchOpt`, `PipeSortKey`/`buildBakedDrawTable`, `DrawBindStateModel`, `PfxBindStateModel`, `assetPageRanges_` + 64-bit scan `feedbackScratch_`) — **PASS**.
- `gothic-mesh-impostor-test --gpu` (`71 884`  **PASS** for `MS=1` and `=0`): `EncodeBatch`, 5-pass `PfxObjects`, `Reactive-clear` (`hasOitHair=false/true`, `MAE = 0/0`), `VisBuffer-Disp-SW` (`sw0/sw64 MAE = 0/0`), `vsm_cache_reset.comp` bit-equality.
- `gothic-settings-test` (`29`), `gothic-cluster-lod-test`, `gothic-vsm-grid-test` (`79 159`), `gothic-island-content-test` (`42 588`), `gothic-island-program-test` (`835`), Challenger (`1M` op. `ResourceState`, 12 matrix `vsm_cache_reset`, `ClusterPagePool`, `VFrameProfileQueries::Region`), `engine_layers.py --strict` (`0`), `debt.py check --base origin/main`, `check.py run` (`15 passed`) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`highpoly-nanite` TAAU `0.5` `1280×720 → 2560×1440` + chilled `perf-trees`)
- **Sub-zones profiling `p65-hp-prof` (`ENCODE_PROFILE_MARKERS=1`, `encode_record_ns = 1,518 мс` med):** `EncodeVsm 0,219 мс` (`0,294` mean), `EncodeVisBuffer 0,210 мс`, `EncodeLightingInner 0,184 мс`, `EncodePost 0,167 мс`, `EncodeWater 0,131 мс`, `VisibilityCpu 0,113 мс` (`view-2 0,266 мс` mean), `SkyPrepare 0,066 мс`, `EncodeHiZ 0,052 мс`, `EncodeGBufferDraws 0,048 мс`, `EncodePreShadow 0,036 мс`, `EncodePfxDraw 0,012 мс`. (Showed that 6.5a `DrawCommands`+`PFX` occupied everything `0,060 мс` gave `−0,019 мс` `1,360 → 1,341 мс`which launched 6.5b.)

| Scene/foresight (`ryzen-win` Vulkan) | `encode_record` OFF (`0/0`) | `encode_record` ON (`1/1`) | Additional metrics / GPU P50 |
|---|---:|---:|---|
| `highpoly-nanite` TAAU `0.5` `view-1-closeup` | `1,438 мс` (P95 `1,543`) | **`1,404 мс` (`−0,034 мс`)** | P95 `1,543 → 1,497 мс`, `dt = 8,0 мс` |
| `highpoly-nanite` TAAU `0.5` `view-2-flythrough` | `1,354 мс` (P95 **`2,439`**) | **`1,329 мс` (`−0,025 мс`)** | **P95 `2,439 → 2,137 мс` (`−0,302 мс`)**, `vis_cpu` mean `0,213 → 0,176 мс` (`−17,4 %`) |
| `highpoly-nanite` TAAU `0.5` `view-3-dense-city` | `1,325 мс` (P95 `1,421`) | **`1,284 мс` (`−0,041 мс`)** | `Reactive-clear`  `VisBuffer-Disp-SW` ×2 is completely eliminated |
| `perf-trees` (`p64-trees-on → p65b-trees-11` cooling.) | `1,252 / 1,494 / 1,521 / 0,966 / 1,565 мс` (`6.4`) | `1,305 / 1,569 / 1,562 / 1,026 / 1,620 мс` | **GPU P50 better in all 5 species:** `18,29→17,54`, `12,99→12,37`, `15,08→14,56`, `7,18→6,93`, `16,77→16,20 мс` (`−0,25…−0,75 мс`) |

- For the Phases 6.4+6.5 `encode_record_ns` on `highpoly-nanite` down with **`1,902 мс`** (`p64-hp-off` native) and `1,625 мс` (`p64-hp-on`) up to **`1,284–1,404 мс`** (`dt = 8,0 мс` = `125 FPS`, GPU `4,82–4,92 мс`). Isolated 6.5b A/B shows that, in ~`180` passageways/dispatch on Vulkan `bindless=1` on the modern 8 nuclear CPU, the remaining `~1,33 мс` are conditioned in the the main driver call `vkCmd*`, so software caching removes the peaks of streaming (`−0,302 мс` P95 in `view-2`), but does not give a further reduction in the median by the `−0,6…1,0 мс`.

![Parity Stage 6.5](p65-encode-batch-parity.jpg)
