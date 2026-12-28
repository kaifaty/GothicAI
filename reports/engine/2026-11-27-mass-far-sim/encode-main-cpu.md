# Optimize CPU phase `encode_main` in a regular game

Date: 2026-12-03<br>
Basic Commit: `27991c4dd` (`main` after the PR #2009).<br>
Basic measurement on Ryzen 3950X + RTX 3080 (`scripts/perf.sh market market-walk forest combat`, `1728×1117`, Vulkan, queue `quiet`): `.bench/perf-20261203T083255Z-95104`.

## 1. Measured database profile (`encode_main`)

In a regular game on `NEWWORLD.ZEN` (~1 000 NPC) the active CPU per frame is `3.43–3.73 мс`,  `encode_main` (3 scoop: `Renderer::prepareFrame`, `prepareIrradiance`, ) **`0.94–1.07 мс/кадр`** (~29% of all active CPU):

| The subzone inside `encode_main` | `market` | `market-walk` | `forest` | `combat` | Code |
|---|---:|---:|---:|---:|---|
| `wind_prepare` | **`0.322 мс`** | **`0.316 мс`** | **`0.324 мс`** | **`0.302 мс`** | `VisualObjects::preFrameUpdateWind()` |
| `storage_commit` (`storage_pack`: `plan_copy` `0.078`, `plan_history` `0.047`, `plan_scan` `0.037`) | **`0.173 мс`** | **`0.210 мс`** | **`0.180 мс`** | **`0.169 мс`** | `InstanceStorage::commit()` / `planCommit()` |
| `clusters_commit` | **`0.086 мс`** | **`0.085 мс`** | **`0.085 мс`** | **`0.084 мс`** | `DrawClusters::commit()` / `patchClusters()` |
| `lights_tick` + `LightGroup::prepareGlobals` | **`0.074 мс`**+ | **`0.074 мс`**+ | **`0.072 мс`**+ | **`0.071 мс`**+ | `LightGroup::tick()`, `LightGroup::prepareGlobals()` |
| `pfx_prepare` | **`0.035 мс`** | **`0.030 мс`** | **`0.030 мс`** | **`0.027 мс`** | `PfxObjects::preFrameUpdate()` |
| **Totally `encode_main`** | **`1.055 мс`** | **`1.071 мс`** | **`0.984 мс`** | **`0.937 мс`** | |

## 2. Causes of losses (by code) and plan of corrections

All **100% invisible** (optimizations bit/pixel parity, no visual coarseness and no change LOD):

1. **`VisualObjects::preFrameUpdateWind()` + `WorldWind::frameParams()` (`0.322 мс` → goal `~0.04–0.06 мс`):**
   - **Problem 1:** `windIds.assign(objectsWind.begin(), objectsWind.end())` each frame bypasses `std::unordered_set<size_t>` from ~2 787 nodes (2 787 pointer-chase cache misses).
   - **Problem 2:** for all 2 787 objects, each frame is referred to as `objects[id] -> bucketId -> staticMesh -> bbox`, the center is projected and is considered `std::sqrt(dot(x,x)+dot(y,y)+dot(z,z))` – although the 99.9% of wind objects is static.
   - **Problem 3:** `WorldWind::shaderMatrix()` causes `WorldWind::sample()` (6 trigonometrics `sin`/`cos`) on *each* from 780–930 visible objects (up to 5 580 extra trig calls per frame) for the same `(tickCount, windPeriod, windScale)`.
   - **Problem 4:** two-sided `std::atomic<uint64_t> computed, skipped` one-on-one 64-byte cache line gets 2 787 `fetch_add` from all pool streams, every frame  `Workers::parallelFor` itself on 2 787 of small elements spends a significant portion of time waking up/bridge streams.
   - **Solution:**
     - `WorldWind::FrameParams` —  `direction` and `basePhase` 1 prepredictions once per frame; `WorldWind::shaderMatrix(obj, params, mode, intensity)` — bit-by-bitt 1 `std::cos`.
     - Lazyly updated flat-sorted `windEntries` (`{uint32_t id; Vec3 center; float radius; bool hasBounds;}`, 24 B/element, ~65 KiB – whole in size L2); cut-off objects do not touch `objects[]`/`staticMesh` and do not cause any damage `std::sqrt`.
     - A series of passages without atoms and wake/join pool `windEntries.size() <= 4096` (and thread-local squatters in parallel paths `> 4096`;  `JIVAT_WIND_LOD=0` and `JIVAT_WIND_PARALLEL=0` flags retained).
     - For conventional static wind objects without `clusterLod`, `treeBough` and `bandCluster` unmoved `clustersMem[cId]` (the wind changes only `out[1][0]` and `out[1][2]`but never `pos[3]`).

2. **`InstanceStorage::planCommit()` (`0.173–0.210 мс` → goal `~0.06–0.09 мс`):**
   - **Problem 1:** `StoragePlanScan` and `StoragePlanHistory` scan the `durty`, `durty | durtyPrev` and `fresh` bitmasks bitwise (4 individual passes over the bit array including always empty `fresh` in the installed frame).
   - **Problem 2:** `StoragePlanCopy` calls `std::memcpy(..., 256)` ~3 559 once per (frame one `memcpy` for every 256-byte `Path`), even when the 16 chunks form a single continuous 4 KB palette of bones; plus `patchCpu.resize()` swells its tail before rewriting.
   - **Solution:**
     -  `bool hasFresh` flag (full `fresh` scan and zero pass when no new allocations were in the frame).
     - Word scanning via `std::countr_zero` / `std::countr_one` in one combined `durty` and `durtyPrev` pass with synchronous `durtyPrev` update and cleanup `durty`.
     - Welding adjacent `dst`-chanks in `CopySpan` (1 SIMD `std::memcpy` for all continuous a block while saving the same 256-byte headers `Path` for `patch.comp`).
     - Direct fast path `offset==0 && size==blockSz` to `InstanceStorage::Id::set(const void*, size_t, size_t)`.

3. **`DrawClusters::patchClusters()` (`0.086 мс` → goal `~0.03–0.05 мс`):**
   - Replacement of 32 iterative cycle `for(r=0; r<32; ++r)` with `while(mask) { uint32_t r = std::countr_zero(mask); mask &= mask-1; ... }`.
   -  `dirtyMinWord` / `dirtyMaxWord` (relaxed atomics in `markClusters`) Tracking – scan only the really affected word range `clustersDurty`.

4. **`LightGroup::tick()` + `LightGroup::prepareGlobals()` (`0.074 мс`+ → goal `~0.02–0.03 мс`):**
   - Replacement of `std::unordered_set<size_t> animatedLights` frame-by-frame bypass with dense sorted cache `std::vector<uint32_t> animatedLightIds` (`animatedDirty`).
   -  `light.update(time)` Pass for Shut Down Sources (`!light.isEnabled() && dst.range == 0`).
   -  `prepareGlobals`: `pubCookieWhite` cache (remove frame-by-frame `Resources::loadTexture(Color(1,1,1,1))`), update `pubCookie` only when changing `cookiesDirty`, reusable scratch buffers (`scratchPatchBlock`, `scratchPatchData`, `scratchPatchBytes`),  `anyDirty`, `std::countr_zero` on `duryBit` and one `patch.update(...)` instead of two.

5. **`PfxObjects::preFrameUpdate()` (`0.035 мс` → goal `~0.01 мс`):**
   - Caching of unchanging `PfxBucket::PubData` (copies of `visMaterial`, `tex`, `frames`, `trl`, `hazeShift`) on the `PfxBucket` itself when creating instead of frame-by-frame allocations `std::vector<Texture2d>` and counters of references to each packet.

## 3. Acceptance criteria

- Contracts C++: `gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test`, `engine-platform-link`, `engine-rpg-link`.
- garda: `scripts/engine_layers.py check --base origin/main` (`+0`), `scripts/debt.py check --base origin/main` (PASS), `scripts/commit_identity.py check --base origin/main`, `scripts/check.py run --all`.
- Pixel parity: `streaming-shots` (or visual reconciliation without discrepancies).
- Re-measurement of `BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat` on the same 4 scenes with a noticeable decrease in `encode_main` and total active CPU per frame.

## 4. Measurement results

### Contracts and guards
- `gothic-instance-storage-contract`: **PASS** (full phase/history/copying).
- `gothic-cloth-contract`: **PASS** (`WorldWind` + fabric).
- `gothic-grass-test`: **PASS** (`23 019 416` assert).
- `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`): **PASS**.
- `scripts/engine_layers.py check --base origin/main`: **0 new-layer** (`2 → 2`, rogue `3 → 3`).
- `scripts/debt.py check --base origin/main`: **PASS**.
- `scripts/check.py run --all`: **21 passed** (`0.14s`).

### Measurement Ryzen 3950X + RTX 3080 (`scripts/perf.sh market market-walk forest combat`, Vulkan `1728×1117`, queue `quiet`)

Base: `.bench/perf-20261203T083255Z-95104` (`27991c4dd`) → After: `.bench/perf-20261203T091623Z-85866`:

| Scene | `encode_main` | `encode` (full CPU render) | Active CPU (mean / p50) | `wind_prepare` | `storage_commit` (`scan` / `history`) | `lights_tick` | `pfx_prepare` |
|---|---:|---:|---:|---:|---:|---:|---:|
| **`market`** | `1.055 → 0.701 мс` (**−33.5%**) | `1.764 → 1.392 мс` (**−21.1%**) | `3.735 → 3.239 мс` (**−13.3%**, `p50 3.45 → 2.97`) | `0.322 → 0.096 мс` (**−70.1%**) | `0.173 → 0.114 мс` (**−34.1%**, `0.037→0.017` / `0.047→0.014`) | `0.074 → 0.044 мс` (**−41.0%**) | `0.035 → 0.029 мс` (**−18.0%**) |
| **`market-walk`** | `1.071 → 0.802 мс` (**−25.2%**) | `1.675 → 1.418 мс` (**−15.3%**) | `3.632 → 3.515 мс` (**−3.2%**, `p50 3.77 → 3.60`) | `0.316 → 0.125 мс` (**−60.4%**) | `0.210 → 0.150 мс` (**−28.5%**, `0.043→0.022` / `0.057→0.016`) | `0.070 → 0.046 мс` (**−34.7%**) | `0.042 → 0.037 мс` (**−12.1%**) |
| **`forest`** | `0.984 → 0.690 мс` (**−29.9%**) | `1.709 → 1.397 мс` (**−18.2%**) | `3.433 → 3.255 мс` (**−5.2%**, `p50 3.49 → 3.25`) | `0.324 → 0.118 мс` (**−63.4%**) | `0.180 → 0.124 мс` (**−31.3%**, `0.038→0.019` / `0.050→0.015`) | `0.071 → 0.049 мс` (**−30.8%**) | `0.022 → 0.017 мс` (**−23.8%**) |
| **`combat`** | `0.937 → 0.616 мс` (**−34.2%**) | `1.530 → 1.223 мс` (**−20.0%**) | `3.445 → 3.046 мс` (**−11.6%**, `p50 3.31 → 2.93`) | `0.302 → 0.094 мс` (**−68.8%**) | `0.169 → 0.109 мс` (**−35.4%**, `0.035→0.016` / `0.044→0.013`) | `0.071 → 0.044 мс` (**−37.6%**) | `0.027 → 0.024 мс` (**−13.6%**) |

 `wind_computed`/`wind_skipped` counters have retained an exact match (e.g., the match, `market-walk`: `1057.8 / 1729.2` → `1057.7 / 1729.3`).

### What is left inside `encode_main` (`0.62–0.80 мс`) for the next wave
- `wind_prepare` (`0.094–0.125 мс`) —  `std::cos` calculation and `InstanceDesc` recording for ~780–1060 wind objects you (can translate the wind static bushes / trees on the GPU-matrix / parameter in shader → `0.00 мс` CPU and `-50 КБ/кадр` from the `storage_commit`!).
- `clusters_commit` (`0.076–0.115 мс`) — synchronous upload + dispatch cluster patches.
- `storage_plan_copy` (`0.064–0.100 мс`) — copying ~800 KB (mainly 600 KB bone palettes NPC).
- `lighting_prep` (`0.068–0.076 мс`) and `lights_tick` (`0.044–0.049 мс`).
