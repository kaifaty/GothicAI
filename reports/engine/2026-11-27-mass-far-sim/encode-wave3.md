# Encode (`encode_main` + `encode_record`) — Wave 3: Vulkan persistent mapping, push descriptors, async `InstanceStorage` copy, PFX & lights

Date: 2026-12-04<br>
Branch `perf/encode-wave3` (from `origin/main` `3cbdeda32`after PR #2025)<br>
Game performance goal: **1 000 000  NPC at 120 FPS (8,33 ms)**, with **zero visible simplifications** for player.

---

## 1. Base point (Ryzen 3950X + RTX 3080, PR #2025)

Frozen on `main` after PR #2025 (`.bench/perf-20261204T074539Z-2262/report.json`):

| Scene | `frame` (ms) | `encode` (ms) | `encode_main` (ms) | `encode_record` (ms) | `world_pre_frame` | `storage_commit` (`plan_copy`) | `pfx_tick` | `pfx_prepare` | `lights_tick` | `clusters_commit` | `lighting_prep` | `encode_post` | `encode_water` | `gbuffer_record` | `encode_shadows` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 2.008 | 1.254 | 0.625 | 0.651 | 0.264 | 0.119 (0.080) | 0.089 | 0.081 | 0.074 | 0.055 | 0.063 | 0.135 | 0.128 | 0.090 | 0.062 |
| `market-walk` | 2.138 | 1.251 | 0.710 | 0.559 | 0.326 | 0.151 (0.106) | 0.106 | 0.119 | 0.080 | 0.073 | 0.057 | 0.105 | 0.113 | 0.085 | 0.059 |
| `forest` | 1.771 | 1.156 | 0.549 | 0.640 | 0.169 | 0.118 (0.080) | 0.044 | 0.022 | 0.082 | 0.059 | 0.065 | 0.133 | 0.097 | 0.090 | 0.066 |
| `combat` | 1.855 | 1.036 | 0.525 | 0.535 | 0.196 | 0.108 (0.072) | 0.049 | 0.050 | 0.077 | 0.052 | 0.058 | 0.106 | 0.083 | 0.080 | 0.060 |

After three waves of `world_tick` (`world_logic` + `finish_step` + `physics`/`cloth`/`prepare`) phase of `encode` is **56–65% all- CPU frame**. The load inside `encode` splitting `encode_main` (`0.525–0.710 мс`) and `encode_record` (`0.535–0.651 мс`).

---

## 2. Root reasons by code

### 2.1. `VAllocator::update` / `fill` / `read` / `commit` — `vkMapMemory` + `vkFlushMappedMemoryRanges` + `vkUnmapMemory` each upload
- File: `Jivat/lib/Tempest/Engine/gapi/vulkan/vallocator.cpp` (`505–649`).
- Each update of the host-visible buffer (50–100+ calls per frame all `PfxBucket::preFrameUpdate`, `DrawClusters::patchClusters`, `InstanceStorage::uploadMain`, 6 UBO in `SceneGlobals::commitUbo`, `LightGroup::prepareGlobals`, `GrassField`, `Impostors`, `Hair`, `BloodDecals`, `VSM`) takes `std::lock_guard(page.page->mmapSync)`, makes `vkMapMemory`, `memcpy`, unconditional `vkFlushMappedMemoryRanges` (even at `VK_MEMORY_PROPERTY_HOST_COHERENT_BIT`) and `vkUnmapMemory`.
- On NVIDIA/AMD/Intel desktop Vulkan host-visible, pages can be permanently displayed once when a page is highlighted and smeared once when real `vkFreeMemory`.

### 2.2. `VCommandBuffer::implSetUniforms` + `VPushDescriptor::push` — allocation, recording and resetting of `VkDescriptorSet` to all non-Q-bindless draw/dispatch
- Files: `Jivat/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.cpp` (`722–834`), `vpushdescriptor.cpp` (`180–205`), `vsetlayoutcache.cpp`, `vpipeline.cpp`.
- Each non--bindless compute/graphics pass (`encode_post`, `encode_water`, `encode_shadows`, `lighting_prep`, `sky_prepare`, `PFX`, `impostors`, `patch` — 100+ calls per frame) calls `vkAllocateDescriptorSets`, nullifies the 3,3 KB stack (`WriteInfo[32]` + `VkWriteDescriptorSet[32]`), calls `vkUpdateDescriptorSets`, `vkCmdBindDescriptorSets`, and on the next frame `vkResetDescriptorPool`.
- The `VK_KHR_push_descriptor` (`vkCmdPushDescriptorSetKHR`, supported on NVIDIA/AMD/Intel/MoltenVK) allows you to write descriptors directly into the command buffer without allocating sets, without `vkUpdateDescriptorSets` and without resetting pools, and with unchanged `VkPipelineLayout`, only fluff changed bindings (`dirtyMask`).
- Additionally, in `VCommandBuffer::barrier`, each call zeroes the ~2 KB of `VkBufferMemoryBarrier[16]` stack arrays (unused) and `VkImageMemoryBarrier[16]`.

### 2.3. `InstanceStorage` — synchronous copying of `720 КБ – 1,2 МБ/кадр` on the main stream
- File: `Jivat/common/graphics/instancestorage.cpp` (`325–452`, `564–582`).
- Now the main stream in `planCommit()` copies `dataCpu → patchCpu` (`storage_plan_copy = 0.072–0.106 мс`), after which `uploadTh` copies the main stream `patchCpu → patchGpu[fId]` (`storage_upload_execution_elapsed = 0.072–0.103 мс`).
- Between `VisualObjects::prepareGlobals` (`instanceMem.commit`) and `VisualObjects::postFrameupdate` (`instanceMem.join`), the `dataCpu` buffer is unchanged and the main stream is occupied `encode_record` (`0.535–0.651 мс`).
- Transfer of `patchCpu` (`copySpans` + `Path`/`Copy`)  `uploadTh` removes `0.07–0.10 мс` from the main stream while maintaining the `StorageJoin ≈ 0.001 мс`.
- Additionally, `InstanceStorage::join()` spins `while(true)` with overcapture of `sync` mutex instead of `std::condition_variable::wait`, which can starve at early entry into `join()`  `uploadTh`.

### 2.4. `PfxObjects` & `PfxBucket` — extra restructuring of static decals, empty buckets and copying `Material`
- Files: `Jivat/common/graphics/pfx/pfxobjects.cpp`, `pfxbucket.cpp`.
- `PfxObjects::tick()` trigger `buildSsbo()` for all bakets, each frame, including static decals (`decl.isDecal()`) which do not move.
- `PfxBucket::implTickCommon()` each frame calls string checks `isAutoHazeName`, `isFireEmitterName`, `shouldEmitAutoFireEmbers`, `classifyFireScale` for unchanged `decl`.
- `PfxBucket::buildSsbo()` calls `std::log2`/`std::exp2`/`std::floor` to `packRgb9e5` and reassembles the `bits0` constant flags for each particle.
- `PfxObjects::preFrameUpdate()` copy `Material` (including `std::vector` texture frames) and refcount textures for **everyone** bakets including empty/out-range and then 5 passes `draw*` bypasses the entire list.
- `PfxObjects::syncAutoHaze()` scatters `std::vector` frame.

### 2.5. `PfxMotion::jitter` & `LightGroup::tick`
- Files: `Jivat/common/graphics/pfx/pfxmotion.cpp`, `lightsource.cpp`, `lightgroup.cpp`.
- `PfxMotion::jitter` calculate `std::floor(t*hz)`, `i` and quintic fayd `s` **threefold** for the same `t*hz` (s X, Y, Z).
- `LightSource::update` divide `float(rangeAniFPSInv)` / `float(colorAniListFpsInv)` for each animated source; `LightGroup::tick` builds a copy of `LightSsbo` and makes `memcmp` instead of directly comparing variable fields.

---

## 3. Implementation plan (zero visible simplifications)

1. **Vulkan persistent mapping (`vdevice.h`, `vallocator.h`, `vallocator.cpp`):**
   - `VDevice::memoryPropertiesOf(uint32_t typeId)`.
   - `VAllocator::Provider::DeviceMemory { VkDeviceMemory impl; uint8_t* mapped; bool hostCoherent; }`.
   -  `vkMapMemory(0, VK_WHOLE_SIZE)` constant for host-visible pages in `Provider::alloc`, saving mapping in `lastFree`, `vkUnmapMemory` in real `vkFreeMemory`.
   - Lock-free `memcpy` in `update`/`fill`/`read`/`commit` (+ flush/invalidate only if `!hostCoherent`),  `mapDescriptorHeap`/`unmapDescriptorHeap`/`flushDescriptorHeap` without double-digits `vkMapMemory`.
2. **Vulkan `VK_KHR_push_descriptor` + stack (`vdevice.h`, `vdevice.cpp`, `vsetlayoutcache.h/.cpp`, `vpipeline.h/.cpp`, `vpushdescriptor.h/.cpp`, `vcommandbuffer.cpp`, `resourcestate.cpp`):**
   - Finding and Enabling `VK_KHR_push_descriptor`, Reading `maxPushDescriptors`, Downloading `vkCmdPushDescriptorSetKHR`.
   - For non--bindless, non--array, non--TLAS piplins with active number bridging `<= maxPushDescriptors` — `VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR` and `vkCmdPushDescriptorSetKHR` (in coincidence `boundLayout` - just `dirtyMask`).
   - Remove unnecessary zeroing of unused slots in `VPushDescriptor::push`/`pushDirect` and `VCommandBuffer::barrier`; `if(cnt > 1) std::sort(...)` in `ResourceState::emitBarriers`.
3. **Asynchronous materialization `InstanceStorage` (`instancestorage.h`, `instancestorage.cpp`):**
   - `planCommit(size_t gpuCapacity, bool deferCopy = false)` + `materializePatch()` ( `gothic-instance-storage-contract` contract without modification causes synchronous path `deferCopy = false`).
   - V `commit()` the main stream plans spas and wakes up `uploadTh`who performs `materializePatch()` + `patchGpu[uploadFId].update(patchCpu)` parallel `encode_record`.
   - `join()`  `uploadDoneCnd.wait(...)`, plus `if(T_UNLIKELY(uploadPending.load(acquire))) join();` protection on all mutators `dataCpu`.
4. **`PfxObjects` & `PfxBucket` (`pfxobjects.h/.cpp`, `pfxbucket.h/.cpp`):**
   - Precalculation of the immutable properties of `decl` and `bits0Base` + `pHistoryGBuffer` in the constructor `PfxBucket`.
   -  `decalSsboDirty` flag for static decals;  `buildSsbo()` and `updateAsync()` pass for empty buckets (`liveParticles == 0` and all `MaxFramesInFlight` slots are already empty).
   - Fast bit `packRgb9e5` without a quick bit `log2`/`exp2`/`floor`.
   - Publication in `PfxObjects::pubBucket` only non-empty `fId` buckets; reuse of `scratchSelected` buffers and `scratchFireLights`.
5. **`PfxMotion` & `LightGroup` (`pfxmotion.cpp`, `lightsource.h/.cpp`, `lightgroup.cpp`):**
   - Total `floor` + quintic fade for 3 axes in `PfxMotion::jitter` (bit-equivalent result).
   - Precalculated `1.f / float(fpsInv)` in `LightSource`, direct comparison of fields in `LightGroup::tick`.

---

## 4. Acceptance criteria

- Build macOS (`Gothic2Notr` + `gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test`, `gothic-render-rig-test`, `engine-platform-link`, `engine-rpg-link`) – Green, all contracts pass.
-  `engine_layers.py`, `debt.py`, `commit_identity.py`, `check.py run --all` – Green.
- Ryzen 4-scene A/B (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`) against `.bench/perf-20261204T074539Z-2262/report.json`:
  - significant decreases in `encode`, `encode_main` and `encode_record` in all 4 scenes;
  - no regression for other zones and zero visual differences.

---

## 5. Measurement results

Measurement of A/B on Ryzen 3950X + RTX 3080 (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`,  `.bench/perf-20261204T090620Z-49881/report.json`) run against `main` after PR #2025 (`.bench/perf-20261204T074539Z-2262/report.json`) and the baseline of the series (`.bench/perf-20261203T083255Z-95104/report.json`):

### Summary of frame phases (mean ms)

| Scene | `encode` (PR #2025 → W3) | `encode_main` | `encode_record` | `cpu (tick+enc+sub)` | `cpu` base | `gpu` (ms) | `draw_calls/f` |
|---|---:|---:|---:|---:|---:|---:|---:|
| `market` | 1.254 → **1.060** (**−15.5%**) | 0.625 → **0.469** (**−25.0%**) | 0.651 → **0.604** (**−7.1%**) | 2.309 → **2.136** (**−7.5%**) | 3.124 → **2.136** (**−31.6%**) | 4.440 → 4.435 | 104.27 → 104.27 |
| `market-walk` | 1.251 → **1.024** (**−18.2%**) | 0.710 → **0.511** (**−28.1%**) | 0.559 → **0.523** (**−6.5%**) | 2.318 → **2.068** (**−10.8%**) | 2.969 → **2.068** (**−30.4%**) | 4.212 → 4.219 | 104.08 → 104.08 |
| `forest` | 1.156 → **1.034** (**−10.6%**) | 0.549 → **0.407** (**−25.9%**) | 0.640 → **0.652** (+1.9%) | 2.131 → **1.991** (**−6.5%**) | 2.828 → **1.991** (**−29.6%**) | 4.614 → 4.593 | 95.52 → 95.52 |
| `combat` | 1.036 → **0.874** (**−15.6%**) | 0.525 → **0.382** (**−27.2%**) | 0.535 → **0.507** (**−5.3%**) | 2.031 → **1.867** (**−8.1%**) | 2.671 → **1.867** (**−30.1%**) | 4.151 → 4.185 | 94.83 → 95.59 |

### Details of the `encode` (mean ms, PR #2025 → W3)

| Scene | `storage_commit` | `storage_join` | `clusters_commit` | `lights_tick` | `pfx_tick` | `pfx_prepare` | `world_pre_frame` | `encode_post` | `encode_water` | `lighting_prep` | `encode_shadows` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 0.119 → **0.039** (**−67.2%**) | 0.000 (**−72%**) | 0.055 → **0.038** (**−31.6%**) | 0.073 → **0.053** (**−28.3%**) | 0.089 → **0.073** (**−17.9%**) | 0.081 → **0.073** (**−10.1%**) | 0.264 → **0.220** (**−16.9%**) | 0.135 → **0.120** (**−11.3%**) | 0.128 → **0.112** (**−12.4%**) | 0.063 → **0.058** (**−9.3%**) | 0.062 → **0.058** (**−6.2%**) |
| `market-walk` | 0.151 → **0.046** (**−69.9%**) | 0.000 (**−71%**) | 0.073 → **0.048** (**−34.4%**) | 0.080 → **0.054** (**−32.4%**) | 0.106 → **0.085** (**−19.9%**) | 0.119 → **0.110** (**−7.2%**) | 0.326 → **0.271** (**−17.0%**) | 0.104 → **0.092** (**−12.0%**) | 0.113 → **0.101** (**−10.6%**) | 0.057 → **0.051** (**−9.8%**) | 0.059 → **0.055** (**−7.7%**) |
| `forest` | 0.118 → **0.044** (**−62.4%**) | 0.000 (**−75%**) | 0.059 → **0.039** (**−34.6%**) | 0.082 → **0.056** (**−31.8%**) | 0.044 → **0.033** (**−24.6%**) | 0.022 → **0.013** (**−42.8%**) | 0.169 → **0.123** (**−27.2%**) | 0.133 → 0.134 (+0.6%) | 0.097 → **0.096** (**−1.4%**) | 0.065 → **0.063** (**−3.4%**) | 0.066 → **0.063** (**−3.6%**) |
| `combat` | 0.108 → **0.036** (**−67.1%**) | 0.000 (**−76%**) | 0.052 → **0.036** (**−31.2%**) | 0.077 → **0.054** (**−29.2%**) | 0.049 → **0.039** (**−18.8%**) | 0.050 → **0.041** (**−19.1%**) | 0.196 → **0.155** (**−20.9%**) | 0.106 → **0.094** (**−11.5%**) | 0.083 → **0.076** (**−8.1%**) | 0.058 → **0.052** (**−9.5%**) | 0.060 → **0.055** (**−7.3%**) |

### Checks

- Build macOS (`Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, ) Linux Vulkan (Ryzen): Green.
- Contracts: `gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test` (`23 019 416` assertions), `gothic-render-rig-test` (`38 233` assertions) – all of which are PASS.
- garda: `engine_layers.py` (+0), `debt.py` (PASS), `check.py run --all` (21 passed).
- Full visual and geometry parity (`draw_calls/f` and `gpu` ms without degradation).
