# CPU Wave 4: `PfxBucket`/`PfxObjects` + Vulkan hot-path (`VCommandBuffer`/`VSamplerCache`/`VPipeline`) + `npc_animation_catchup`

- **Date:** 2026-12-04
- **Branch:** `perf/cpu-wave4` ( `origin/main` = `908cea90d`, just after the PR #2028)
- **Purpose of the project:** million NPC with 120 FPS (8,33 full frame) without any apparent simplification for the player and with a 100% bit match 24 hour `npc-day-parity`.

---

## 1. The standard before Wave 4 (Ryzen 3950X, PR #2028)

Base after PR #2028 (`.bench/perf-20261204T102105Z-87997/report.json`, 4 scenery, mean ms):

| Scene | Active CPU (`tick+finish+encode+submit`) | `encode` (`record` / `main`) | `pfx_prepare` | `tick` (`world_logic`) | `finish_step` (`parallel_animation` / `catchup`) | `submit` |
|---|---:|---:|---:|---:|---:|---:|
| `market` | 2.570 ms | 1.100 (0.635 / 0.479) | 0.074 ms | 0.966 (0.753) | 0.440 (0.355 / 0.045) | 0.063 ms |
| `market-walk` | 2.545 ms | 1.031 (0.532 / 0.508) | 0.111 ms | 0.948 (0.735) | 0.511 (0.415 / 0.037) | 0.054 ms |
| `forest` | 2.311 ms | 0.992 (0.628 / 0.392) | 0.013 ms | 0.801 (0.642) | 0.461 (0.360 / 0.038) | 0.057 ms |
| `combat` | 2.147 ms | 0.854 (0.501 / 0.369) | 0.036 ms | 0.852 (0.665) | 0.396 (0.345 / 0.037) | 0.045 ms |

The baseline before the series of optimizations (`.bench/perf-20261203T083255Z-95104/report.json`): active CPU `market` 3.734 ms, `market-walk` 3.632 ms, `forest` 3.433 ms, `combat` 3.445 ms.

After 9 waves (PR #2012–#2028) the largest remaining CPU zone is **`encode` (`0.854–1.100 ms`, ~42% everything active CPU)**:
- `encode_record`: `0.501–0.635 ms` (`encode_post` `0.093–0.134`, `encode_water` `0.075–0.118`, `gbuffer_record` `0.082–0.100`, `encode_shadows` `0.054–0.063`, `lighting_prep` `0.050–0.060`).
- `encode_main`: `0.369–0.508 ms` (`pfx_prepare` `0.013–0.111`, `lights_tick` `0.053–0.055`, `pfx_tick` `0.031–0.083`, `storage_commit` `0.035–0.044`, `clusters_commit` `0.036–0.048`).
-  `finish_step` has an extra scan `npc_animation_catchup` (`0.037–0.045 ms`).

---

## 2. Reasons in the code and analysis of the 1 round → 2

1. **`PfxBucket::preFrameUpdate` and `PfxObjects::preFrameUpdate` (`pfxbucket.cpp`, `pfxobjects.cpp`, `lightgroup.cpp`):**
   - `PfxBucket::preFrameUpdate` compared `cpuBytes != ssbo.byteSize()` and recreated `VkBuffer`/`MTLBuffer` at any ±1 change in particle numbers because `drawCommon` number of instances `itm.pfxGpu.byteSize()/sizeof(PfxState)` (in this case `pfx.vert` indexing the buffer only by `gl_InstanceIndex` never cause `.length()`).  `Draw::count` + monotonous growth of `Upload` buffers by degrees of two (from 256 B) and `updateAsync` eliminates reallocations on the main stream.
   - In the 2 round, it was further found that in `PfxObjects::preFrameUpdate`, the entire ~600-byte `Material` (`pb.d.mat = i.decl.visMaterial`, including `std::vector<const Texture2d*> frames`) and certainly performed double atomic refcount (`DSharedPtr` + `std::shared_ptr<PayloadAccounting>`) through `Texture2d::shared()` for all `tex`, `trl` and `frames[k]` (and for both `LightGroup::pubCookie`). Replacing `PubDraw::mat` with `Material::AlphaFunc alpha` + `uint64_t texAniFPSInv` and checking `Texture2d::sharesImpl()` remove unnecessary copying and atomics with an unchanged streaming handle.

2. **Vulkan hot-path (`vcommandbuffer.cpp`, `vsamplercache.cpp`, `vpipeline.cpp`):**
   - `VCommandBuffer::setPipeline` / `setComputePipeline` they dropped `boundDrawPipeline = VK_NULL_HANDLE` and always put `dirtyGraphics |= px.layout.active`,  `implSetUniforms` tested `boundDrawPipeline != VK_NULL_HANDLE && boundDrawLayout == pLay` (always `false` after `setPipeline`), completely disabling the delta cache `VK_KHR_push_descriptor` when changing the pipiline with the same `VkPipelineLayout`.
   - `vkBeginCommandBuffer` in all ~35–40 frames (`begin`, `barrier`, `newChunk`) the `flags = 0` was transmitted instead of the QQ `VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT`.
   - `drawIndexed` / `drawIndexedIndirect` caller `vkCmdBindIndexBuffer` non-caching `(curIbo, curIboCls)`.
   - `VPipeline::instance()` took `SpinLock syncInst` for each pipiline switch – added lock-free inline cache `fastDr[4]` (`std::atomic<uint32_t> fastDrCount`, acquire/release).
   - `VSamplerCache::implGet()` took `SpinLock sync` and scanned `std::vector<Entry> chunks` for each non-default sampler (>90% bind). **Important conclusion of the 1 round → 2:**  1024 Slot Array `directTable` (8 KB right inside `VDevice`) has worsened the locality of the `VDevice` cache in `market` (`encode_record +7.4%`), while a compact lock-free cache on a 32 slot (`std::array<uint16_t, 32> fastKeys` in one 64 byte cache lines + `fastVals[32]`) turned the result into a net gain on all 4 scenes (`encode_record −2.4%..−10.1%`).

3. **`WorldObjects::catchUpAnimation` and `AnimationLod::View::sameView` (`worldobjects.cpp`, `worldobjects_walk.cpp`, `animationlod.cpp`):**
   - `needBodyScan`  `!animLodPinned.empty()` tests, although fixed distant animals rarely have `bodySuspended()`.  `markPinned` is now only available for `bodyCheckDirty = true`  `n.bodySuspended()`.
   - In addition, in the 2 round, it was found that `AnimationLod::View::sameView` compared `shadowDir == other.shadowDir` beat then `wview->mainLight().dir()` it is slightly shifted on each tiki of the sun (~`1e-6` radar/frame), dropping `bodyCheckView` and `latePoseView` frame. Admission `(shadowDir - other.shadowDir).quadLength() < 1e-6f` (<1,2 sm 12 m shadows) keeps the cache stable on the still camera and periodically updates it when the sun is moving.

---

## 3. Composition of changes

- `Jivat/lib/Tempest/Engine/graphics/texture2d.h`: `Texture2d::sharesImpl(const Texture2d&)`.
- `Jivat/common/graphics/pfx/pfxbucket.{h,cpp}`, `pfxobjects.cpp`: `Draw::count`, elevation `Upload`-SSBO + `updateAsync`,  `PubDraw` (`alpha` + `texAniFPSInv`) and `shared()` pass through `sharesImpl()`.
- `Jivat/common/graphics/lightgroup.cpp`: `sharesImpl()` for `pubCookie`.
- `Jivat/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.{h,cpp}`: `VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT`, working delta cache `VK_KHR_push_descriptor` with matching `VkPipelineLayout`, cache `(curIbo, curIboCls)`.
- `Jivat/lib/Tempest/Engine/gapi/vulkan/vsamplercache.{h,cpp}`:  32 compact lock-free slot `fastKeys`/`fastVals` (1 key cache line) + fast path `tex->isFilterable`.
- `Jivat/lib/Tempest/Engine/gapi/vulkan/vpipeline.{h,cpp}`: lock-free inline- `fastDr[4]` cache in `VPipeline::instance()` with release in `cleanup()`.
- `Jivat/common/world/worldobjects_walk.cpp`, `worldobjects.cpp`, `animationlod.cpp`:  `bodyCheckDirty` point in `pinAnimationLodTargets()`, `!animLodPinned.empty()` removal from `needBodyScan`,  `1e-6f` tolerance over `shadowDir`  `AnimationLod::View::sameView`.

---

## 4. Acceptance procedure

- Build macOS (`Gothic2Notr`, `engine-platform-link`, `engine-rpg-link` and all 7 C++ contracts) + complete all 7 contracts.
- The repository guards: `engine_layers.py check --base origin/main`, `debt.py check --base origin/main`, `check.py run --all`.
- **100% bit-bited 24h `npc-day-parity`** (`scripts/bench.sh npc-day-parity` + `cmp` against `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`).
- **A/B freeze-in Ryzen 3950X** (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`) against PR #2028 (`.bench/perf-20261204T102105Z-87997/report.json`) and the baseline (`.bench/perf-20261203T083255Z-95104/report.json`).

---

## 5. Measurement results

### Contracts and guardians
- macOS build (`Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, all 7 contracts) **OK**, 0 New Warnings.
-  7 C++ Contracts (`gothic-workers-test`, `gothic-anim-tail-test`, `gothic-physics-contract`, `gothic-archery-contract`, `gothic-render-rig-test`, `gothic-cloth-contract`, `gothic-instance-storage-contract`): **PASS**.
- `engine_layers.py check --base origin/main`  `debt.py check --base origin/main`: **PASS** (`0` new infringements, tech debt not increased).
- `check.py run --all`: **21 passed**.

### 24h headless `npc-day-parity` (`dev-ubuntu`)
- Run `.bench/npc-day-parity-20261204-142527`: **187 s** (vs 191 s in PR #2028 and 205 s up to Wave 3).
- `cmp` benchmark PR #2028 (`.bench/npc-day-parity-20261204-101958`): **100% BIT-EXACT MATCH** (`304 318` `npc-day.csv` + `12 265`  `npc-day-events.csv`).

### Ryzen 3950X + RTX 3080 (`perf-20261204T112544Z-91379` vs PR #2028 `perf-20261204T102105Z-87997`)

| Scene | Active CPU (vs #2028 / vs orig) | `encode` | `encode_record` | `encode_main` | `encode_post` | `npc_animation_catchup` | Frame p99 (vs #2028) | `draw_calls` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | **2.441 ms** (**−5.0%** / **−34.6%**) | 1.100 → **1.047** (**−4.8%**) | 0.635 → **0.590** (**−7.0%**) | 0.479 → **0.466** (**−2.8%**) | 0.129 → **0.117** (**−9.3%**) | 0.045 → **0.040** (**−11.3%**) | 9.63 → **6.69 ms** | 104.3 → 104.3 |
| `market-walk` | **2.452 ms** (**−3.7%** / **−32.5%**) | 1.031 → **0.987** (**−4.3%**) | 0.532 → **0.504** (**−5.4%**) | 0.508 → **0.489** (**−3.6%**) | 0.094 → **0.091** (**−3.0%**) | 0.037 → **0.035** (**−6.7%**) | 10.03 → **6.40 ms** | 104.1 → 104.1 |
| `forest` | **2.262 ms** (**−2.2%** / **−34.1%**) | 0.992 → **0.934** (**−5.9%**) | 0.628 → **0.565** (**−10.1%**) | 0.392 → **0.386** (**−1.4%**) | 0.134 → **0.108** (**−19.7%**) | 0.038 → 0.039 (+2.3%) | 10.01 → **6.15 ms** | 95.5 → 95.5 |
| `combat` | 2.170 ms (+1.1% / **−37.0%**) | 0.854 → 0.854 (0.0%) | 0.501 → **0.489** (**−2.4%**) | 0.369 → 0.373 (+1.2%) | 0.093 → **0.092** (**−1.6%**) | 0.037 → **0.036** (**−1.9%**) | 10.43 → **5.35 ms** | 95.0 → 94.2 |

Bottom line `encode_record` fast-forward 4 scenes (**−2.4%.−10.1%**), `encode` before **−5.9%**,  active CPU reduced to **−5.0%** to PR #2028 before **−32.5%.−37.0%** to the original base of the series p99 of frame time on all 4 scenes are kept within **5.35–6.69 ms** (with the  8.33 ms budget stock for 120 FPS) with zero visual simplifications and 100% bit parity of the 24 hour run.
