# Optimize rendering after 0–4 Nanite phase 5

Plan: [`docs/render-opt-next-plan.md`](../../../docs/render-opt-next-plan.md)

---

## Step 5.1a — Multi-patch packing `4×` at `N ≤ 4` in `vis_disp_hw_raster.mesh` and `vsm_disp_raster.mesh`

Date: 2026-12-07. Branch: `feat/nanite-phase5-1-disp-multipatch`.

### Goal and acceptance criteria
- Eliminate 25 % recycling (`16/64` streams) at `max_subdiv = 4` in `vis_disp_hw_raster.mesh` (and symmetrical in `vsm_disp_raster.mesh`), packing up to **4 patches (`N ≤ 4`: `≤ 15` versh. and `≤ 16` microtriuges  `≤ 60` versh. and `≤ 64` approx. on the 64 streaming group)** into one Mesh Shader workgroup.
- Target winnings on RTX 3080 (`2560×1440`, `highpoly-nanite.bench`, `view-1-closeup` on `4 м`, `JIVAT_DISPLACEMENT=1`): **`−1,5…2,0 мс`** on `VisBuffer-Disp-HW`.
-  `JIVAT_DISP_MULTIPATCH=1` vs `=0`: `MAE ≤ 0,001/255` on Metal GPU contract (`VisBuffer` + `VSM`) and bitwise matching of offset surfaces on RTX 3080 Vulkan, `0` holes at patch boundaries and group tails (`1..3` patch).

### Implementation
- **Switcher (`Jivat/common/graphics/displacement.h`):** `Displacement::multiPatchEnabled()` / `setMultiPatchEnabled()` (`JIVAT_DISP_MULTIPATCH=0|1`, default `1`).
- **3-jockey `VisBuffer` (`Jivat/shader/materials/vis_disp_split.comp`, `Jivat/common/graphics/visbuffer.cpp`):**
  - Cluster Composite in shared memory (`sHw1Count`, `sSwCount`, `sMp4Count`) with **single-handed** global `atomicAdd` active queue per cluster (instead of the 64 of global atomists) which also stacks the 4 patch of one cluster in a row in `visDispIndexLists[2*patchCap..]` for high cache coherence L1/L2.
  - Triangles with `N ≤ 4` in broken clusters (`sMaxN > 1`) routed in line `mp4` (`visDispIndirect[12..15]`, 2D mesh dispatch `ceil(mp4Count / 4)` ); `sMaxN == 1` stays on the fast track `DISP_PATCH_WHOLE_CLUSTER`; `N ≥ 5` and top fallback (`!doMeshShading`) are in single queue.
- **Packaged mesh shader (`vis_disp_hw_raster_mp4.mesh` — `vis_disp_hw_raster.vert` with `-S mesh -DMULTIPATCH4`):**
  - 4 the flow (`lane < activeSubs`) is concurrently loaded to the 4 base triangles in shared memory (~688 B) consider compact prefix displacements of `vb`/`mb` without degenerate triangles and cause `SetMeshOutputsEXT(totalVerts, totalPrims)`.
  - All 64 streams are broken down into 4 subgroups (`sub = lane >> 4u`, `subLane = lane & 15u`) and give bitwise identical `gl_Position` and `visClusterAndPrim` (with its `sMpPatchIdx[sub]` and `subLane`), unchanged from `vis_hw_raster*.frag` and `vis_resolve.frag`.
- **Symmetrical transfer to VSM (`vsm_disp_split.comp`, `vsm_disp_raster_mp4.mesh`, `drawcommands.cpp`):**
  - Since VSM `sSubCap ≤ 4`, all broken VSM patches (`sMaxN ≥ 2`) are packaged 4× to the upper half of `vsmDispPatches[halfCap..]` (`0` byte extra VRAM, `vsmDispPatchInd[8..11]`).

### Measurements and checks

#### 1. Apple M1 Pro Metal (`JIVAT_MS=1` — native Metal `[[mesh]]` shaders and vertex fallback `JIVAT_MS=0`)
- `gothic-cluster-lod-test` — **PASS** (`digest=0xdd9f85bc5ab1d0c3`, `512/512`).
- `gothic-vsm-grid-test` — **PASS** (`74 364` check-up).
- `gothic-mesh-impostor-test --gpu` (`3 048` with `JIVAT_MS=1`, and `=0`) — **PASS**:
  - **`mp4NearMae = 0 (max = 0)`** (`3,6 м`, mixed `N`);
  - **`mp4MidMae = 0 (max = 0)`** (`6,5 м`, `N ≤ 4`);
  - **`vsmMp4Mae = 0 (max = 0)`** (VSM-shadow);
  - `hwVsSwMae = 0,000173`, `holes = 0`, `sweepMaxHoles = 0`, `vsmCacheMae = 0`.
- `scripts/check.py run` (`6 passed`), `scripts/engine_layers.py` (`0` breach), `scripts/debt.py check --base origin/main` — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `highpoly-nanite.bench`, `JIVAT_DISPLACEMENT=1`, `JIVAT_VSM_CACHE=1`)

Artifacts of runs (outside git): `D:\gothic-ai\nanite-phase0\runs\p51a-{det,hp}-mp{0,1}`.

| Racource (`highpoly-nanite.bench`, 1440p, `Disp=1`) | `JIVAT_DISP_MULTIPATCH=0` (`p51a-hp-mp0`) | **`JIVAT_DISP_MULTIPATCH=1` (`p51a-hp-mp1`)** | Winning |
|---|---:|---:|---:|
| **`view-1-closeup` (`4 м`): `VisBuffer-Disp-HW` P50** | `2,720 мс` | **`1,105 мс`** | **`−1,615 мс` (`2,46×` faster)** |
| **`view-1-closeup` (`4 м`): GPU Total P50 / P95** | `11,456 / 11,827 мс` | **`10,140 / 10,314 мс`** | **`−1,316 мс` P50 / `−1,513 мс` P95** |
| **`view-1-closeup` (`4 м`): window-frame** | `689` | **`786`** | **`+97` (`+14,1 %`)** |
| `view-2-flythrough` (`>16 м`): `VisBuffer-Disp-HW` | `0,000 мс` | `0,000 мс` | `0,000 мс` |
| `view-3-dense-city` (`>16 м`): `VisBuffer-Disp-HW` | `0,000 мс` | `0,000 мс` | `0,000 мс` |
| **Peak VRAM (`nvidia-smi`)** | `4 749 МиБ` | **`4 754 МиБ`** | `+5 МиБ` (queue `2 МиБ`) |

**Deterministic visual parity (`highpoly-handoff-p33.bench`, `2560×1440`, `mp4=1` vs `mp4=0`):**
- `view-1-near-4m` (pavers + brick 4)m: full frame `MAE = 0,1824 / 255`, central crop `MAE = 0,1046 / 255` (`p99 = 2,0`); the offset pavers and the brick wall coincide bitwise (`0` differences even with ×8 increase in the difference, weak points on ×8 diffe - wind ferns of the background).
- `view-1-mid-11m`: `MAE = 0,0124 / 255`; `view-1-far-22m`: `MAE = 0,1205 / 255`; `view-2-flythrough`: `MAE = 0,1306 / 255`.

![ 4 parity m multi-patch packing: mp4=0, mp4=1 and ×8 diff](mp4-4m-parity.jpg)

---

## Step 5.1b - Static cache omni-lamp VSM and a pass `vsmCacheCopy` // full cleaning `pageData`

Date: 2026-12-07. Branch: `feat/nanite-phase5-1b-vsm-omni-cache`.

### Goal and acceptance criteria
- Caching static faces (`1×1`, `2×2`, `4×4`) omni-lamp VSM growthless VRAM, eliminating the quarterly redrawing of static geometry under stationary and flickering in color / radius lamps.
- Remove the unconditional complete cleaning of `8192×8192` `pageData` and excessive copying of pure static tiles through `vsmCacheCopy` (winning on both backends - Vulkan and the second one Apple Metal TBDR).
-  `JIVAT_VSM_OMNI_CACHE=1` vs `=0`: `MAE ≤ 0,5/255` at night urban angles (RTX 3080 `2560×1440`) and on a Metal GPU contract (`flicker`, lamp movement, input/output of dynamic blocker); 100 % hit on fixed/shimmering lamps without leakage of slots.

### Implementation
- **Separation of existing `staticPageData` `8192×8192` D16 (`+0 МиБ` VRAM, `Jivat/common/graphics/vsmcache.h`, `vsm_common.glsl`):**
  -  `0..31` (`2 048` ) lines: Solar static pages (`MaxSunPhysicalPages = 2048`).
  -  `32..51` (`1 280` ) lines: `80` `4×4` omni edge slots (`OmniSlots4 = 80`).
  -  `52..57` (`384` ) strings: `96` slots `2×2` (`OmniSlots2 = 96`).
  -  `58..63` (`384` ) lines: `384` of the `1×1` (`OmniSlots1 = 384`,  `560` slots with zero fragmentation).
  -  `[INTERNAL] vsmOmniCache=0|1` / `JIVAT_VSM_OMNI_CACHE=0|1` (switch by default `1`).
- **Tracking of spatial epochs and stable `shadowRange` (`lightgroup.{h,cpp}`, `scene.glsl`, `main.vert`, `light.frag`):**
  - `LightSource` / `LightSsbo` extended from 48 B to **64 B** (1 cache line GPU) with `shadowRange = clampRange(max(light.range(), light.currentRange()))`:  `range_animation_scale` torches and fires keep a constant shadow projection of VSM while live `range` attenuation animation in lighting.
  -  `lightSpatialEpoch` half-amp counter and 16 continuous tick window movements (`lightMoveStreak` → `publishedEpoch = 0` volatile bypass without cache thrashing) are published in the `lightSpatialEpochSsbo[]`.
  - V `visualobjects.cpp` copy `DrawCommands::Movable` start off `vsmDynamic = true` and not incremental `vsmStaticRev_` picking up/removing NPCexcluding citywide discharges of sun and lamp cache.
- **Cache synchronization and persistent `pageData` (`vsm_omni_cache_sync.comp`, `vsm_page_prepare.comp`, `vsm_postprocess_omni.comp`, `renderer_vsm.cpp`):**
  - `vsm_omni_cache_sync.comp` (1 WG × 256 streams:)exposes `vsm.header.cachedBits[entry]` to sun stripes, allows /in-place updates to hit /LRU crowding (`age ≥ 2`, never touching the live facets of the current frame) and safely rolls back /volatile overflows on the uncached.
  - `vsm_postprocess_omni.comp`: 1-stepped hysteresis LOD (`cachedDim == pg * 2`) extinguishes `4↔2` / `2↔1` fluctuations from subpixel jitter TAA.
  - `vsm_cache_sync.comp`  `vsm_omni_cache_sync.comp` notes dirty slots in the `dirtyVsm.header.cachedBits[128]` bitmask, and `vsm_visibility_pass.comp`, `cluster_bvh_traverse.comp`, `cluster_bvh_eval.comp` and `cluster_page_cull.comp` scan `StaticDirty` only 128 word-word masks instead of 4 096 rarefied slots plus bake subtexel tree wind/leaf on coarse omni faces `dim ≤ 2` (symmetrical to the `mip ≥ 2` of the sun).
  - `vsm_page_prepare.comp` executes after `VSM-dynamic-overlay` (`vsm_pack_draws.comp` exposes `dynEntryBits[]`) and before `VSM-rendering`: tracks `pageDataOwner[4096]` and skips cleaning for clean persistent tiles  `vsmCacheCopy`, releasing point `vsmCacheClear` only for uncached tiles and `vsmCacheCopy` only for outdated/dynamic tiles.

### Measurements and checks

#### 1. Apple M1 Pro Metal (`JIVAT_MS=1` and `JIVAT_MS=0`)
- `gothic-vsm-grid-test` — **PASS** (`79 114` checks including `omniPageCacheContract`: 4096 tiled partition without overlaps, 100 % hit with color flickering in-place refresh shift, leak-free resize, volatile bypass, 4×4 overflow and wave LRU `age ≥ 2`).
- `gothic-cluster-lod-test` — **PASS**.
- `gothic-island-content-test` and `gothic-island-program-test` — **PASS**.
- `gothic-mesh-impostor-test --gpu` (`JIVAT_MS=1`  `=0`, `3 050` checks, `time=0` night test with omni cache and persistence `pageData`) — **PASS**: `flickerMae = 0,000636`, `movedMae = 0,000666`, `dynInMae = 0,001195`, `dynOutMae = 0,001027` (`moveSignal = 6,43`, `dynSignal = 9,88`).
- `scripts/check.py run` (`12 passed`), `scripts/engine_layers.py` (`0` breach), `scripts/debt.py check --base origin/main` — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `JIVAT_VSM_CACHE=1`)

Artifacts of runs (outside git): `D:\gothic-ai\nanite-phase0\runs\p51b2-{det-off,det-on,harbour-night-on,house-night-on,hp-day-on}`.

| Stand/forward (`2560×1440`, RTX 3080) | Base (`omniCache=0` /Step 5.1a) | **Step 5.1b (`omniCache=1`)** | Change of change |
|---|---:|---:|---:|
| **`highpoly-nanite` `view-2-flythrough`: `VSM-rendering` / `VSM Total`** | `0,700 / 2,034 мс` | **`0,341 / 1,594 мс`** | **`−0,359 мс` (`2,05×`) / `−0,439 мс`** |
| **`highpoly-nanite` `view-2-flythrough`: GPU Total P50 / P95** | `10,310 / 10,780 мс` | **`9,980 / 10,475 мс`** | **`−0,330 / −0,305 мс` (`+2,1 %` staff)** |
| **`highpoly-nanite` `view-3-dense-city`: `VSM-rendering` / `VSM Total`** | `0,915 / 2,365 мс` | **`0,442 / 1,960 мс`** | **`−0,473 мс` (`2,07×`) / `−0,406 мс`** |
| **`highpoly-nanite` `view-3-dense-city`: GPU Total P50 / P95** | `10,971 / 11,182 мс` | **`10,659 / 10,762 мс`** | **`−0,312 / −0,420 мс` (`+3,2 %` staff)** |
| **`perf-harbour-night` `view-2`: `VSM-rendering` / `VSM Total`** | `0,220 / 0,580 мс` | **`0,029 / 0,332 мс`** | **`−0,191 мс` (`7,59×`) / `−0,248 мс`** |
| **`perf-harbour-night` `view-2`: GPU Total P50 / P95** | `6,650 / 6,936 мс` | **`6,293 / 6,687 мс`** | **`−0,357 / −0,249 мс`** |
| **`perf-harbour-night` `view-4`: `VSM-rendering` / `VSM Total`** | `0,241 / 0,614 мс` | **`0,037 / 0,356 мс`** | **`−0,204 мс` (`6,51×`) / `−0,258 мс`** |
| **`perf-harbour-night` `view-4`: GPU Total P50 / P95** | `7,512 / 8,249 мс` | **`7,082 / 7,376 мс`** | **`−0,430 / −0,873 мс`** |
| **`perf-house-night` `view-4`: GPU Total P50 / P95** | `10,063 / 10,431 мс` | **`6,912 / 7,208 мс`** | **`−3,152 / −3,224 мс` (`+21,6 %` staff)** |
| **Peak VRAM (`nvidia-smi`, `highpoly-nanite`)** | `4 754 МиБ` | **`4 735 МиБ`** | **`−19 МиБ` (`+0 МиБ` satin)** |

- **Cache statistics (`JIVAT_VSM_STATS=1`, `market-night` 22:05, 165 omni facets):** on an installed 11 camera from 12 frames give **`162..165 / 0` (`100 %` omni hit, `dirtyTiles = 0`)**, `140..185` tiles `pageData` skip copying and cleaning each frame (`clear = 0`).
- **Strictly deterministic visual parity (`2560×1440`, `omniCache=1` vs `0`):**
  - `market-night` (22:05, 165 omni-) **`MAE = 0,000220 / 255`**, **`99,952 %`** are bitwise identical pixels (`0,0036 %` > 1).
  - `harbour-night` (00:00): **`MAE = 0,004164 / 255`**, `max = 1` (**`0,0000 %`** pixel > 1).

![Night parity of omni-lamp VSM: market-night and harbour-night (omniCache=0, omniCache=1, ×8 diff)](omni-night-parity.jpg)

---

##  5.4 step – Hierarchical Tile-based Material Binning (`64×64 / 32×32 / 16×16`) `vis_resolve`

Date: 2026-12-08. Branch: `feat/nanite-phase5-4-vis-tile-binning` (executed before 5.2 to unload the `vis_resolve.frag` megashader and prepare the 4 basket of tiles before the landscape transfer and `AlphaTest`).

### Goal and acceptance criteria
- Divide the full-screen `vis_resolve.frag` passageway into compact indirect lists of screen tiles: completely skip `TILE_EMPTY` (sky, water, legacy `GBuffer`), send simple static PBR/ORM materials c the lightweight shader `VIS_RESOLVE_LIGHT` (without the `vis_displacement`, `vis_tree_deform`, `parallax`, `antitile`, `projection`, `window_glow`, `hearth_fire`, `BK_FOLIAGE`/`BK_CROWN`/`BK_SSS` and without 13–15)descriptors, and complex materials and the /POM near-displayment are in the `VIS_RESOLVE_HEAVY`.
- Keeping a single render pass `GBuffer` (on-chip TBDR tile memory on Apple Silicon Metal + hardware `2×2` quads for `dFdx/dFdy` in `SpecularAA`) and reserve `MaxTileBins = 4` (2 and 3 slots under `TILE_LANDSCAPE` and `TILE_ATEST` stages 5.2–5.3).
-  `JIVAT_VIS_TILE_BINNING=1` vs `=0`: `MAE ≤ 0,05/255` on a Metal GPU contract (`pureLight`, `pureHeavy`, `mixedSw`, incl. `drawIndirect` with `instanceCount == 0`) and parity within the frame noise on RTX 3080 `2560×1440` without seams at the boundaries of the tiles.

### Implementation and engineering (find quadrotree `64×64 / 32×32 / 16×16`)
- **Profiling of `8×8` Quads on RTX 3080:** the first prototype on `8×8`-tiles accelerated `VisBuffer-Resolve` on `−57 %…−60 %` in `view-2`/`view-3`, but on a solid close display (`view-1-closeup`) gave `+0,372 мс` (`+27 %`), because in each `8×8` quad (`4×4 = 16` hardware `2×2` quads) the diagonal divides the `4/16 = +25 %` quads with a double-call fragmentary shader.
- **Hierarchical quadrotree (`vis_tile_classify.comp`, `vis_tile_quad.vert`, `visbuffer.cpp`):**
  - `vis_tile_classify{64,32}.comp` (`16×16` WG = one `64×64`, 16 coalesced 128 byte readings of `16×16`,  `atomicOr` non-impact filtering over `sSubMask[16]`): homogeneous zones fold one-way `64×64`-quad (`3,1 %` diagonal quads, in ~50× fewer triangles) mixed - in `32×32` (`6,25 %`) or `16×16` at the boundaries of the sky/materials; `tileCoords[]` packs `(x16, y16, sizeLog2)` into `uint32` (`225 КиБ` per 4 basket 1440p).
  - The classifier takes into account the linear depth of `viewZ` for POM (`1600 см`) and all-cluster `N=1` display (`dispFadeEnd + 600 см` with margin by the size of the roof triangles), so the remote display /POM-surfaces automatically go into the lightweight `VIS_RESOLVE_LIGHT`.
  - V `VisBuffer::resolve()` carry out 2 call-in `cmd.drawIndirect(tileIndirect_, 0 / 16)` (`LIGHT`then `HEAVY`) inside the same render pass `GBuffer`. Switch: `JIVAT_VIS_TILE_BINNING=0|1` / `[INTERNAL] visTileBinning=0|1` (default `1`).

### Measurements and checks

#### 1. Apple M1 Pro Metal (`JIVAT_MS=1` and `JIVAT_MS=0`)
- `gothic-mesh-impostor-test --gpu` (`3 051` both `MS=1` modes and `MS=0`) — **PASS**:
  - **`pureLightMae = 0 (max = 0)`** (`heavyCount == 0`,  Metal `drawIndirect` with zero instances);
  - **`pureHeavyMae = 0 (max = 0)`** (`lightCount == 0`);
  - **`mixedSwMae = 0 (max = 0)`** (mixed- `LIGHT + HEAVY` with HW+SW `swPx=64`).
- `gothic-island-content-test`, `gothic-island-program-test`, `gothic-cluster-lod-test`, `gothic-vsm-grid-test`, `scripts/check.py run` (`12 passed`), `scripts/engine_layers.py` (`0` breach), `scripts/debt.py check --base origin/main` — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `highpoly-nanite.bench`, `Disp=1`, `MP4=1`, `VsmOmniCache=1`)

Artifacts of runs (outside git): `D:\gothic-ai\nanite-phase0\runs\p54-{det,hp}-{off,on}`.

| Racource (`highpoly-nanite.bench`, `2560×1440`) | `Resolve` (`OFF`) | `TileClassify` (`ON`) | `Resolve` (`ON`) | Outcome `Classify + Resolve` |
|---|---:|---:|---:|---:|
| **`view-2-flythrough`** | `0,390 мс` | `0,057 мс` | **`0,163 мс` (`−58,2 %`)** | **`0,220 мс` (`−0,169 мс`, `−43,5 %`)** |
| **`view-3-dense-city`** | `0,353 мс` | `0,058 мс` | **`0,137 мс` (`−61,2 %`)** | **`0,196 мс` (`−0,158 мс`, `−44,6 %`)** |
| `view-1-closeup` (100 % near-display) | `1,340 мс` | `0,049 мс` | `1,417 мс` (`+0,077 мс`, on. ~3 % drift; was `1,736 мс` on `8×8`) | `1,466 мс` (`+0,126 мс` worst 100 %-HEAVY frame) |

- **Deterministic parity (`highpoly-shots-det.bench`, `2560×1440`, `TAA=0`, `tileBin=1` vs `0`):** `view-1-closeup` — **`MAE = 0,05729 / 255`** (`p99.9 = 11`, `max = 90`),  **below its own interframe noise `OFF1 vs OFF2`** (`MAE = 0,07128 / 255`, `p99.9 = 12`, `max = 126` is due to living water/SSR); ×8 diffe city, rocks, houses and display blocks match without seams at the boundaries of tiles.

![ VisBuffer Resolve tile binning parity: OFF, ON and ×8 diff (full frame and 1:1 crop)](tile-binning-parity.jpg)

---

##  5.2 - Transfer `T_LANDSCAPE` to `VisBuffer` (`.wcb v7` → `ClusterPagePool`, Per-Chunk Material LUT, `TILE_LANDSCAPE` basket and `pagedPullPosition`)

Date: 2026-12-08. Branch: `feat/nanite-phase5-2-landscape-visbuffer`.

### Goal and acceptance criteria
- Connect 64 KIB compressed pages of the `.wcb v7` landscape directly to `ClusterPagePool` and `VisBuffer` (on-board. `landscape_blend.glsl`, `grass_ground.glsl`, `grass_track.glsl`, `L_LandscapeSeam = 16`, `L_GrassBorder = 17`, exact order of `SpecularAA` to `grassGround`, cut off SW landscape `≤ 12` px) behind the switch `JIVAT_LANDSCAPE_VISBUFFER=0|1` / `[INTERNAL] landscapeVisBuffer=0|1`.
- Eliminate the explosion of `ClusterPagePool` instances on the 403–463 buckets of the world and do not inflate the VGPR main baskets `VIS_RESOLVE_LIGHT`/`VIS_RESOLVE_HEAVY`.
- Check the visual parity on Apple M1 Pro Metal (`JIVAT_MS=1` and `=0`) and on `ryzen-win` RTX 3080 (`2560×1440` Vulkan) on the base `base-x1-m3` (`473K` triug.) and `base-g16-m3` (`7,58M` triug.), make the default decision on the actual profile GPU.

### Implementation and Key Optimizations
1. **Per-Chunk Material LUT in `ClusterPagePool` (`clusterpagepool.{h,cpp}`, `cluster_bvh_{traverse,eval}.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`):**
   - All opaque materials of a single `(ownerTag, assetId)` chak are combined into **1 `PagedInstance`** (`flags |= 64u`, `bucketId = lutOffset`, `commandId = lutCount`) over `matLutGpu_` (`uvec2(bucketId, commandId)` per local material) reducing the number of pool tasks in ~4× (`tasks = 2 186…3 227` instead of `~14 000`) and reducing the overhead of `VisBuffer-Cull-P1` on `base-x1` to `+0,008…0,023 мс`.
   - The `0x80000000u | ((gpuId & 0x7FFFFu) << 12u) | (materialIndex & 0xFFFu)` packaged handl retains its full value API `VisualObjects`/`Landscape` (`updateInstanceBinding`, `setInstanceActive`, `removeInstance`).
2. **Smart 3 basket classification (`vis_tile_classify.comp`, `vis_resolve.frag`, `visbuffer.cpp`, `shaders.{h,cpp}`):**
   - Simple `T_LANDSCAPE` architecture (walls, roofs, pavements of Khorinis without `landscapeMeta` and grass) goes into the lightweight **Bin 0 (`VIS_RESOLVE_LIGHT`)**; architecture with windows//POM/anti-tyling **Bin 1 (`VIS_RESOLVE_HEAVY`)**; natural relief (`landscapeMeta != 0` or `BK_GRASS|BK_GROUND|BK_VERGE|BK_TRACK`) – in a dedicated **Bin 2 (`VIS_RESOLVE_LANDSCAPE`)** without code and billings `parallax`/`antitile`/`projection`/`disp`/`tree`/`instanceMem`/`motion`.
   -  `vis_resolve.frag` `dFdx/dFdy(shadedNormal)` and `specularAaRoughness` computed in uniform control flow **up to** `grassOwnGround` / `applyLandscapeBlendAfterGrass` / `grassGround` (exact coincidence with the `main_gbuffer.frag:275,558-575`).
3. **Universal acceleration of culling and rasterization working (and at the same time `JIVAT_LANDSCAPE_VISBUFFER=0`):**
   - **Position decoder `pagedPullPosition()` (`cluster_page_decode.glsl`, `vis_hw_raster.vert`, `vis_sw_raster.comp`):** for the entire landscape and all rigid objects without deformation /fatness/leaf, decoding of the octahedral normal is skipped UV, Colors and Skin – Accelerated `VisBuffer-SW` to **`−35,8 %`** (`0,827 → 0,531 мс` to `view-3-dense-city`, **`−0,296 мс`**) and **`−17,3 %`** in `view-2` (`0,503 → 0,416 мс`).
   - **Dynamic size of `bvhLeavesGpu_` to `2M` leaves (`clusterpagepool.cpp`):** eliminated the multi-batch fallback quarter-frame on `base-g16-m3` (`−0,55 мс` total of `VisBuffer-Cull-P1`, `VSM-static-dirty` and QQ `VSM-dynamic-overlay`).
   - **Bit scan VSM (`cluster_bvh_traverse.comp`):** /omni sun words pass over `skipSun`/`skipOmni` in `VSM-static-dirty` and scan `~vsm.header.cachedBits[w]` for static instances in `VSM-dynamic-overlay` (`−0,097 мс` on `base-g16-m3`).

### Measurements and checks

#### 1. Apple M1 Pro Metal (`JIVAT_MS=1` and `JIVAT_MS=0`)
- `gothic-mesh-impostor-test --gpu` (`3 064` both `MS=1` modes and `MS=0`) — **PASS**:
  - `GPU landscape VisBuffer parity: hwVsLegacyMae = 0,03695 (max = 10), hwVsSwMae = 0,02291 (max = 7)`;
  - `GPU VisBuffer tile binning parity: pureLightMae = 0, pureHeavyMae = 0, mixedSwMae = 0 (max = 0)`.
- `gothic-wcb-contract` (synthetic `.wcb v7` 15 sections + backward compatibility v6 + `ClusterPages::validate`), `gothic-island-content-test` (`42 588` prov.), `gothic-island-program-test` (`835` prov.), `gothic-cluster-lod-test`, `gothic-vsm-grid-test` (`79 114` probation), `scripts/engine_layers.py` (`0` violations) — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `highpoly-nanite.bench`, `Disp=1`, `MP4=1`, `VsmOmniCache=1`, `TileBin=1`)

Artifacts of runs (outside git): `D:\gothic-ai\nanite-phase0\runs\p52{opt,v2,v3,v4}-*`.

| Base/foresight (`2560×1440`) | `GBuffer` Δ | `VisBuf-Resolve` Δ | `VisBuf-HW` Δ | `VSM-dyn` Δ | `HiZ-occ` Δ | `TOTAL_GPU` P50 (`OFF → ON`) |
|---|---:|---:|---:|---:|---:|---:|
| **`base-g16-m3` (`7,58M` trio.) `view-3-dense-city`** | **`−1,248 мс`** | `+0,879 мс` | `+0,139 мс` | **`−0,097 мс`** | **`−0,060 мс`** | `11,937 → 12,110 мс` (`+0,174 мс`, `+1,5 %`) |
| `base-g16-m3` `view-2-flythrough` | **`−0,696 мс`** | `+0,514 мс` | `+0,123 мс` | **`−0,039 мс`** | **`−0,043 мс`** | `10,530 → 10,840 мс` (`+0,310 мс`, `+2,9 %`) |
| `base-g16-m3` `view-1-closeup` | `−0,200 мс` | `+0,303 мс` | `+0,126 мс` | **`−0,050 мс`** | `−0,015 мс` | `10,043 → 10,427 мс` (`+0,385 мс`, `+3,8 %`) |
| `base-x1-m3` (`473K` trio.) `view-3-dense-city` | `−0,752 мс` | `+0,750 мс` | `+0,120 мс` | `+0,046 мс` | **`−0,105 мс`** | `10,300 → 10,456 мс` (`+0,156 мс`, `+1,5 %`) |
| `base-x1-m3` `view-2-flythrough` | `−0,407 мс` | `+0,432 мс` | `+0,099 мс` | `+0,001 мс` | **`−0,095 мс`** | `9,693 → 10,009 мс` (`+0,316 мс`, `+3,3 %`) |
| `base-x1-m3` `view-1-closeup` | `−0,114 мс` | `+0,292 мс` | `+0,126 мс` | `−0,002 мс` | `−0,032 мс` | `10,251 → 10,748 мс` (`+0,497 мс`, `+4,8 %`) |

- **Universal Winning on `OFF` from `pagedPullPosition()` + VSM bit-scan:** `VisBuffer-SW` decreased from **`0,827 → 0,531 мс` (`−0,296 мс`, `−35,8 %`)** in `view-3-dense-city` and from `0,503 → 0,416 мс` (`−0,087 мс`) in `view-2`, `VisBuffer-Resolve` held on `0,128–0,138 мс`.
- **Default value decision:** on the original low-poly `NEWWORLD` (`473K` triug., large triangles `50–200` px without quad overdrow) hardware `GBuffer` is faster than decoding `VisBuffer` on the `+0,16…0,50 мс`;  `base-g16` (`7,58M` triug.) `GBuffer` already loses **`1,25 мс`**, and `VisBuffer` almost reaches parity (`+0,17 мс`) and scales `O(пикселей)` for a denser remaster landscape (`> 15M` triug.). Similar to the `JIVAT_DISPLACEMENT=0` switch, the `JIVAT_LANDSCAPE_VISBUFFER`  **`0` default** (opt-in via `JIVAT_LANDSCAPE_VISBUFFER=1` / `[INTERNAL] landscapeVisBuffer=1`), to keep net `−0,30 мс` gains on the current base without regression.
- **Deterministic parity (`landscape-det-p52v7.bench`, `2560×1440`, `TAA=0`):** `view-meadow-far` **`MAE = 0,169/255`**, `view-meadow` **`MAE = 0,397/255`**, `view-market` **`MAE = 0,521/255`** (zero color shift `signed_mean = −0,009`, fine ripples `±1/255` due to 0,6 mm  `floor(pos.xz * 16.0)` integer grid in `grassValueNoise` with 16-bit quantization of the Chunk coordinates; 0 seams at the junctions of 64 m chunks and tiles).

![Landscape parity in VisBuffer: OFF, ON and ×8 diff](landscape-visbuf-parity.jpg)

---

## Step 5.3 — `AlphaTest` + `BK_HASHED_ALPHA` in `VisBuffer` and  `.clod` v4 integration   impostor D6.6

### Implemented features

1. ** `BK2_ALPHA_TEST` flag and routing to `VisBuffer`:**
   -  `Jivat/common/graphics/drawbuckets.{h,cpp}` and `Jivat/shader/scene.glsl` add `BK2_ALPHA_TEST = 0x200u` bits to materials `Material::AlphaTest`.
   - `isVisBufferEligible()` (`Jivat/common/graphics/visualobjects.cpp`) allows static (`DrawCommands::Static`) `AlphaTest` materials when `JIVAT_VISBUFFER_ATEST` (`[INTERNAL] visBufferAlphaTest`, default `1`, without `antitile`/`projection`/`parallax`, leaving hair/skin/water and landscapes on track).
   -  `ClusterPagePool` is extended to `visDrawIndirect{,Pass2,Zero}Gpu_` (`32 → 48` uint: `[32..39]` = Unilateral `AT1`, `[40..47]` = double-sided `AT2`) and `visIndexListsGpu_` (`4× → 6×` `visPayloadCap_`). V `cluster_bvh_eval.comp`, `cluster_page_cull.comp` and `vis_hiz_retest.comp` cluster `BK2_ALPHA_TEST` march HW `AT1`/`AT2` (bypassing SW and display); `vis_hiz_retest.comp` filler Pass-2 disoccluded-clusters right into Pass-1 line `AT1`/`AT2`combining both passages into one late passage draw.
2. **Late post-Hi-Z HW rasterizer `VisBuffer-HW-AlphaTest` (Vulkan + Metal):**
   -  `Jivat/shader/CMakeLists.txt` and `Jivat/common/graphics/shaders.{h,cpp}` have been added to the 6 SPIR-V variants (`vis_hw_raster_at.{vert,mesh}`, `vis_hw_raster_at{64,_att}{,_mesh}.frag`) and 4 pipeline (`visHwRasterAt{,Mesh}{,TwoSided}`).
   - `vis_hw_raster.frag` (`-DATEST`) works without `early_fragment_tests`, computes `textureMain[tId]` with `texAnim`, conditional `uvScale`, `scene.mipBias`, `alphaWeight` and `visAlphaThreshold()` (bit parity `BK_HASHED_ALPHA` with `main_frag_common.glsl`).  Vulkan (`VISBUF_64`) uses `{zbuffer, Tempest::Readonly}` with `gl_FragCoord.z > texelFetch(zbuffer)` cut-off to `atomicMax(visBuf64)`;  Metal (`VISBUF_ATT`) is read `visDepth32` and if you win a close HW `AlphaTest` over SW pixel resets `visSwId32[pixIdx] = 0u` (no races; `vis_tile_classify.comp`  `vis_resolve.frag` is a choice for `visSwId32 == 0u`  `visIdTex`).
   -  `vis_resolve.frag` for `BK2_ALPHA_TEST` is a `ATEST` (`4/255` in `outDiffuse.a`, parity `encodeHintBits()`).
   - `VisBuffer::rasterizeAlphaTest()` it is executed at the very end of `runEarlyTwoPass()` **strictly**  `buildHiZFn(nullptr)` and `buildHiZFn(&prevImg)` (or after `rasterizeHw()` in fallback-ways `drawGBuffer()`), therefore, no translucent/diser `AlphaTest` pixel contaminates `hiz.hiZ`  `prevHiZ_`.
3. **Integration `.clod` v4 terminal impostor D6.6:**
   - In `VisualObjects::get()`, the mixing index is taken directly from `subIndex` (excludes collisions with general `iboOff`/`iboLen` in paged-submixtures) and no fictitious `setImpostorShadow` is allocated for `obj.pagedInstanceId != INVALID`.
   -  `VisualObjects::preFrameUpdateLevels()` and `setAsGhost()` for paged statics (including `AlphaTest` trees `Resources::implLoadMeshImpostor` checks for `mat.isSolid()`, return `true` and for `AlphaTest`) enabled threshold switching of D6.6 over `ClusterPagePool::inst().setInstanceShadowOnly(obj.pagedInstanceId, level.impostor())` while saving shadow slices in VSM.
   - **The status of the remaining 7 tree species (`docs/trees-nanite-plan.md`):** the original Blender models of the remaining 7 breeds have not yet been created on the disk (only the `fir-a.firg` / `OWN_TREE_FIR_A` spruce is ready in the project), so offline conversion and acceptance clips of the remaining breeds are postponed until their models are ready; driveway `.clod` v4 ↔ D6.6 versatile.

###  Apple M1 Pro (Metal, `JIVAT_MS=1` and QQ `JIVAT_MS=0`)

- `gothic-mesh-impostor-test --gpu` (**`3 077` check-up**, both `JIVAT_MS=1` modes and `JIVAT_MS=0` PASS):
  - `GPU AlphaTest VisBuffer parity`: `1sHwMae = 0,000137/255 (max=1)`, `1sSwMae = 0,000137/255 (max=1)`, `2sFrontSwMae = 0,000137/255 (max=1)`, `2sBackSwMae = 0,000097/255 (max=1)`, `greenCardPix = 13 284`, `holeBgSignal = 37,54` (checking through holes of cutout, `BK_HASHED_ALPHA` and deep priority of HW-AlphaTest over SW geometry).
  - `GPU .clod v4 AlphaTest tree <-> impostor`: `nearVsForceMae = 78,30` (confirmed substitution for impostor,) `nearVsBackMae = 0,111/255` (return to 3D `.clod` v4), `farGreen = 1 024` (distant card D6.6).
  - Regressions retained: `landscape VisBuffer parity` (`hwVsLegacyMae = 0,037`, `hwVsSwMae = 0,023`), `tile binning parity` (`MAE = 0, max = 0`).
- `gothic-cluster-lod-test`, `gothic-vsm-grid-test`, `gothic-island-content-test`, `gothic-island-program-test` (`835` ) `scripts/engine_layers.py check --base origin/main --strict` (`0` violations), `scripts/debt.py check --base origin/main`, `scripts/check.py run` (`15 passed`) – all green.

### Measurements on `ryzen-win` RTX 3080 (`2560×1440` native Vulkan, `scripts/bench/perf-trees.bench`, 1 024 firs `OWN_TREE_FIR_A`)

Two sets tested at `D:\gothic-ai\nanite-phase0\` test bench:
- **`content-forest-1024-45k-atest`**: 1 024 oil (`46,25M` triug., `OWN_TREE_FIR_BOUGHS` translated into `alphaMode: "MASK"` + `BK_HASHED_ALPHA`, `41,6 %` Texes `needles.dds` with `α < 128`, the threshold of the D6.6 `px = 68` imposter at `1440p` ≈ `51 px` at `1080p` corresponds to the accepted threshold `49 px @ 1080p`).
- **`content-forest-1024-492m-imp`**: heavy forest of 4 (`480 289` triug./ spruce × `1 024` = `492M` triug.)  D6.6 (`px = 68`) imposter against 4 `p41-forest-on` phase control without imposter.

Artifacts: `ryzen-win:D:\gothic-ai\nanite-phase0\runs\p53-{atest-off,atest-on,atest-imp,492m-imp,det-off,det-on,det-imp}`.

| Scenario (`perf-trees.bench`, 1440p) | `view-1` (inside) | `view-2` (`30 м`) | `view-3` (`100 м`) | `view-4` (`300 м`) | `view-5` (run) | VRAM peak |
|---|---:|---:|---:|---:|---:|---:|
| **`p53-atest-off`** (`ATEST=0`, `IMP=0`) — GPU P50 / `SumGeom` | `20,37` / `9,61 мс` | `16,57` / `7,73 мс` | `19,13` / `8,99 мс` | `16,08` / `9,25 мс` | `20,10` / `8,09 мс` (`P95 22,94`) | `7 971 МиБ` |
| **`p53-atest-on`** (`ATEST=1`, `IMP=0`) — GPU P50 / `SumGeom` | `20,71` / **`9,09 мс`** | **`13,75`** / **`4,85 мс`** | **`17,50`** / **`7,09 мс`** | **`14,22`** / **`7,75 мс`** | **`18,53`** / **`6,29 мс`** (`P95 20,04`) | `7 978 МиБ` |
| **Δ `ATEST ON vs OFF`** — GPU P50 / `SumGeom` | `+0,34` / **`−0,52 мс`** | **`−2,82` (`−17,0 %`)** / **`−2,89 мс`** | **`−1,63` (`−8,5 %`)** / **`−1,90 мс`** | **`−1,85` (`−11,5 %`)** / **`−1,49 мс`** | **`−1,57` (`−7,8 %`)** / **`−1,81 мс`** | `+7 МиБ` |
| **`p53-atest-imp`** (`ATEST=1`, `IMP=1`) — GPU P50 / triuge. | `21,21 мс` / `27,3M` / `0` | `14,00 мс` / `19,1M` / `0` | **`17,05 мс`** / `28,1M` / `97` | **`7,57 мс`** / **`1,61M`** / **`1 024`** | `18,96 мс` / `13,5M` / `0` | `7 978 МиБ` |
| **`p41-forest-on`** (`492M`, `IMP=0`) — GPU P50 / trio. | `72,22 мс` / `253,0M` | `52,56 мс` / `163,3M` | `80,80 мс` / `305,3M` | `70,75 мс` / `308,3M` | `40,91 мс` / `93,8M` | — |
| **`p53-492m-imp`** (`492M`, `IMP=1`) — GPU P50 / triuge. | `78,03 мс` / `254,1M` / `0` | `53,81 мс` / `161,8M` / `0` | `77,81 мс` / `271,1M` / `97` | **`9,07 мс`** / **`1,61M`** / **`1 024`** | `39,83 мс` / `88,4M` / `0` | `8 435 МиБ` |

- **Disassembly of `AlphaTest` in `VisBuffer`:** the total geometry (`SumGeom = Cull-P1 + HW + SW + HW-AlphaTest + Resolve + GBuffer`) has accelerated to **all 5 cameras** (`−0,52 / −2,89 / −1,90 / −1,49 / −1,81 мс`); on `view-1/2/5` `GBuffer` fell `7,98 / 7,08 / 6,74 мс` up to **`0,51 / 1,38 / 0,30 мс`** (`main_canopy_clusters = 0`). Empty `VisBuffer-HW-AlphaTest` queue in the absence of `AlphaTest` clusters is worth it **`0,007 мс`** (`7 мкс`). On `view-1` small `+0,34 мс` in `Total GPU` due to thermal frequency drift RTX 3080 in non-geometric passages (`VSM-rendering 1,32 → 1,45 мс`, `GI-Lighting 1,52 → 1,65 мс`) with actual acceleration of the geometry itself `−0,52 мс`.  `JIVAT_VISBUFFER_ATEST=1` flag left behind **defaulted**.
- **Discussion `.clod` v4 ↔ Impostor D6.6 (`view-4`, `300 м`):**
  - `45k AlphaTest` forest: **`16,08 → 7,57 мс`** (**`2,12×` faster, `−8,51 мс`**), `SumGeom 9,25 → 1,86 мс` (`4,98×`),  **`34,78M → 1,61M`** (`21,6×` less) all `1 024` ate switched to imposter.
  - `492M fir-a.firg` forest: **`70,75 → 9,07 мс`** (**`7,80×` faster, `−61,69 мс`**), `SumGeom 56,44 → 2,11 мс` (`26,7×`), triangles **`308,28M → 1,61M`** (**`191×` less**).
- **Deterministic parity (`TAA=0`, RTX 3080 1440p, `p53-det-{off,on,imp}`):**
  - `AlphaTest ON vs OFF`: `far-300 MAE = 0,157/255`;  `inside` (`1,49/255`) and `near-30` (`0,80/255`) needle interiors the cuts and shadows are bitwise matched (`0` to ×8 diff), the only difference is the 1-frame wind phase shift and the waterfall animation due to `wait 5000` at different times FPS.
  - `.clod` v4 + Impostor D6.6 vs 3D (`far-300`, `1 024` )spruce: full frame **`MAE = 0,339/255`**, crop ×2,7 on the forest basin `MAE = 1,55/255`, clean silhouettes and shadows without holes and artifacts.

![Parity AlphaTest in VisBuffer and .clod v4 impostore D6.6](atest-impostor-parity.jpg)

---

## Summary of the 5 (`docs/render-opt-next-plan.md`, steps 5.1a + 5.1b + 5.4 + 5.2 + 5.3)

| Stage / PR | Key optimization | Confirmed winnings (RTX 3080 1440p Vulkan) | Flag status |
|---|---|---|---|
| **5.1a** (PR #2122) | 4× Multi-patch packing (`N ≤ 4`) in `vis_disp_hw_raster.mesh` / `vsm_disp_raster.mesh` | `VisBuffer-Disp-HW` **`2,720 → 1,105 мс`** (`2,46×`, `−1,615 мс`), GPU Total **`−1,316 мс`** (`+14,1 %` FPS) | `JIVAT_DISP_MULTIPATCH=1` (default ON) |
| **5.1b** (PR #2125) | Static omni Lamp Cache VSM + Persistent `pageData` (`+0 МиБ` VRAM) | `VSM-rendering` **`2,05–7,59×`** faster, GPU Total **`−0,31…0,43 мс`** (`P95 −0,87 мс`), `MAE ≤ 0,004/255` | `JIVAT_VSM_OMNI_CACHE=1` (default ON) |
| **5.4** (PR #2129) | Hierarchical Tile-based Material Binning `64/32/16`  `vis_resolve` | `VisBuffer-Resolve` **`−58…61 %`** (`Classify+Resolve −43,5…44,6 %`), `MAE = 0,057/255` (Metal `0`) | `JIVAT_VIS_TILE_BINNING=1` (default ON) |
| **5.2** (PR #2133) | `T_LANDSCAPE` `.wcb v7` in `VisBuffer` (`MatLut`, `TILE_LANDSCAPE`) + `pagedPullPosition()` | `VisBuffer-SW` **`−35,8 %`** (`−0,296 мс`) everywhere; on `base-g16` `GBuffer −1,25 мс`, `VSM-dyn −0,10 мс` | `pagedPullPosition` always; `JIVAT_LANDSCAPE_VISBUFFER=0` (opt-in `>15M`) |
| **5.3** | `AlphaTest` + `BK_HASHED_ALPHA`  `VisBuffer` + `.clod` v4   impostor D6.6 | `AlphaTest`  **`−1,57…2,82 мс`** (`−17,0 %` on `view-2`, `SumGeom` faster everywhere); `view-4` (`300 м`) with an imposter: **`16,08 → 7,57 мс`** (`2,12×`) and **`70,75 → 9,07 мс`** (`7,80×`, `308,3M → 1,61M` triugue.) | `JIVAT_VISBUFFER_ATEST=1` (default ON), `JIVAT_IMPOSTORS=1` (default ON) |
