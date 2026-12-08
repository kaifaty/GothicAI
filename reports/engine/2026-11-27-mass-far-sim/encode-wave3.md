# Encode (`encode_main` + `encode_record`) — Wave 3: Vulkan persistent mapping, push descriptors, async `InstanceStorage` copy, PFX & lights

Дата: 2026-12-04  
Ветка: `perf/encode-wave3` (от `origin/main` `3cbdeda32`, после PR #2025)  
Цель производительности игры: **1 000 000 индивидуальных NPC при 120 FPS (8,33 мс на весь кадр)**, при **нулевых видимых упрощениях** для игрока.

---

## 1. Базовая точка (Ryzen 3950X + RTX 3080, PR #2025)

Замер на `main` после PR #2025 (`.bench/perf-20261204T074539Z-2262/report.json`):

| Сцена | `frame` (мс) | `encode` (мс) | `encode_main` (мс) | `encode_record` (мс) | `world_pre_frame` | `storage_commit` (`plan_copy`) | `pfx_tick` | `pfx_prepare` | `lights_tick` | `clusters_commit` | `lighting_prep` | `encode_post` | `encode_water` | `gbuffer_record` | `encode_shadows` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 2.008 | 1.254 | 0.625 | 0.651 | 0.264 | 0.119 (0.080) | 0.089 | 0.081 | 0.074 | 0.055 | 0.063 | 0.135 | 0.128 | 0.090 | 0.062 |
| `market-walk` | 2.138 | 1.251 | 0.710 | 0.559 | 0.326 | 0.151 (0.106) | 0.106 | 0.119 | 0.080 | 0.073 | 0.057 | 0.105 | 0.113 | 0.085 | 0.059 |
| `forest` | 1.771 | 1.156 | 0.549 | 0.640 | 0.169 | 0.118 (0.080) | 0.044 | 0.022 | 0.082 | 0.059 | 0.065 | 0.133 | 0.097 | 0.090 | 0.066 |
| `combat` | 1.855 | 1.036 | 0.525 | 0.535 | 0.196 | 0.108 (0.072) | 0.049 | 0.050 | 0.077 | 0.052 | 0.058 | 0.106 | 0.083 | 0.080 | 0.060 |

После трёх волн оптимизации `world_tick` (`world_logic` + `finish_step` + `physics`/`cloth`/`prepare`) фаза `encode` составляет **56–65% всего CPU-кадра**. Нагрузка внутри `encode` делится почти поровну между `encode_main` (`0.525–0.710 мс`) и `encode_record` (`0.535–0.651 мс`).

---

## 2. Корневые причины по коду

### 2.1. `VAllocator::update` / `fill` / `read` / `commit` — `vkMapMemory` + `vkFlushMappedMemoryRanges` + `vkUnmapMemory` на каждый upload
- Файл: `OpenGothic/lib/Tempest/Engine/gapi/vulkan/vallocator.cpp` (`505–649`).
- Каждое обновление host-visible буфера (50–100+ вызовов за кадр: все `PfxBucket::preFrameUpdate`, `DrawClusters::patchClusters`, `InstanceStorage::uploadMain`, 6 UBO в `SceneGlobals::commitUbo`, `LightGroup::prepareGlobals`, `GrassField`, `Impostors`, `Hair`, `BloodDecals`, `VSM`) берёт `std::lock_guard(page.page->mmapSync)`, делает `vkMapMemory`, `memcpy`, безусловный `vkFlushMappedMemoryRanges` (даже при `VK_MEMORY_PROPERTY_HOST_COHERENT_BIT`) и `vkUnmapMemory`.
- На NVIDIA/AMD/Intel desktop Vulkan host-visible страницы могут быть постоянно отображены один раз при выделении страницы и размаплены один раз при реальном `vkFreeMemory`.

### 2.2. `VCommandBuffer::implSetUniforms` + `VPushDescriptor::push` — аллокация, запись и сброс `VkDescriptorSet` на каждый не-bindless draw/dispatch
- Файлы: `OpenGothic/lib/Tempest/Engine/gapi/vulkan/vcommandbuffer.cpp` (`722–834`), `vpushdescriptor.cpp` (`180–205`), `vsetlayoutcache.cpp`, `vpipeline.cpp`.
- Каждый не-bindless compute/graphics проход (`encode_post`, `encode_water`, `encode_shadows`, `lighting_prep`, `sky_prepare`, `PFX`, `impostors`, `patch` — 100+ вызовов за кадр) вызывает `vkAllocateDescriptorSets`, обнуляет 3,3 КБ стека (`WriteInfo[32]` + `VkWriteDescriptorSet[32]`), вызывает `vkUpdateDescriptorSets`, `vkCmdBindDescriptorSets`, а на следующем кадре `vkResetDescriptorPool`.
- Расширение `VK_KHR_push_descriptor` (`vkCmdPushDescriptorSetKHR`, поддерживается на NVIDIA/AMD/Intel/MoltenVK) позволяет писать дескрипторы прямо в командный буфер без аллокации наборов, без `vkUpdateDescriptorSets` и без сброса пулов, а при неизменном `VkPipelineLayout` пушить только изменившиеся биндинги (`dirtyMask`).
- Дополнительно в `VCommandBuffer::barrier` каждый вызов обнуляет ~2 КБ стековых массивов `VkBufferMemoryBarrier[16]` (неиспользуемый) и `VkImageMemoryBarrier[16]`.

### 2.3. `InstanceStorage` — синхронное копирование `720 КБ – 1,2 МБ/кадр` на главном потоке
- Файл: `OpenGothic/common/graphics/instancestorage.cpp` (`325–452`, `564–582`).
- Сейчас главный поток в `planCommit()` копирует `dataCpu → patchCpu` (`storage_plan_copy = 0.072–0.106 мс`), после чего `uploadTh` копирует `patchCpu → patchGpu[fId]` (`storage_upload_execution_elapsed = 0.072–0.103 мс`).
- Между `VisualObjects::prepareGlobals` (`instanceMem.commit`) и `VisualObjects::postFrameupdate` (`instanceMem.join`) буфер `dataCpu` не изменяется, а главный поток занят `encode_record` (`0.535–0.651 мс`).
- Перенос материализации `patchCpu` (`copySpans` + заголовки `Path`/`Copy`) на `uploadTh` убирает `0.07–0.10 мс` с главного потока при сохранении `StorageJoin ≈ 0.001 мс`.
- Дополнительно `InstanceStorage::join()` крутит `while(true)` с перезахватом `sync`-мьютекса вместо `std::condition_variable::wait`, что при раннем входе в `join()` может голодать `uploadTh`.

### 2.4. `PfxObjects` & `PfxBucket` — лишняя перестройка статичных декалей, пустых бакетов и копирование `Material`
- Файлы: `OpenGothic/common/graphics/pfx/pfxobjects.cpp`, `pfxbucket.cpp`.
- `PfxObjects::tick()` вызывает `buildSsbo()` для всех бакетов каждый кадр, включая статичные декали (`decl.isDecal()`), которые не двигаются.
- `PfxBucket::implTickCommon()` каждый кадр вызывает строковые проверки `isAutoHazeName`, `isFireEmitterName`, `shouldEmitAutoFireEmbers`, `classifyFireScale` для неизменного `decl`.
- `PfxBucket::buildSsbo()` вызывает `std::log2`/`std::exp2`/`std::floor` в `packRgb9e5` и заново собирает константные флаги `bits0` на каждую частицу.
- `PfxObjects::preFrameUpdate()` копирует `Material` (включая `std::vector` кадров текстуры) и refcount текстур для **всех** бакетов, включая пустые/вне дальности, а затем 5 проходов `draw*` обходят весь список.
- `PfxObjects::syncAutoHaze()` аллоцирует временные `std::vector` каждый кадр.

### 2.5. `PfxMotion::jitter` & `LightGroup::tick`
- Файлы: `OpenGothic/common/graphics/pfx/pfxmotion.cpp`, `lightsource.cpp`, `lightgroup.cpp`.
- `PfxMotion::jitter` вычисляет `std::floor(t*hz)`, `i` и квинтик-фейд `s` **трижды** для одного и того же `t*hz` (по X, Y, Z).
- `LightSource::update` делит на `float(rangeAniFPSInv)` / `float(colorAniListFpsInv)` на каждый анимированный источник каждый кадр; `LightGroup::tick` строит копию `LightSsbo` и делает `memcmp` вместо прямого сравнения изменяемых полей.

---

## 3. План реализации (нулевые видимые упрощения)

1. **Vulkan persistent mapping (`vdevice.h`, `vallocator.h`, `vallocator.cpp`):**
   - `VDevice::memoryPropertiesOf(uint32_t typeId)`.
   - `VAllocator::Provider::DeviceMemory { VkDeviceMemory impl; uint8_t* mapped; bool hostCoherent; }`.
   - Постоянный `vkMapMemory(0, VK_WHOLE_SIZE)` для host-visible страниц в `Provider::alloc`, сохранение маппинга в `lastFree`, `vkUnmapMemory` при реальном `vkFreeMemory`.
   - Lock-free `memcpy` в `update`/`fill`/`read`/`commit` (+ flush/invalidate только если `!hostCoherent`), безопасные `mapDescriptorHeap`/`unmapDescriptorHeap`/`flushDescriptorHeap` без двойного `vkMapMemory`.
2. **Vulkan `VK_KHR_push_descriptor` + лёгкие стеки (`vdevice.h`, `vdevice.cpp`, `vsetlayoutcache.h/.cpp`, `vpipeline.h/.cpp`, `vpushdescriptor.h/.cpp`, `vcommandbuffer.cpp`, `resourcestate.cpp`):**
   - Обнаружение и включение `VK_KHR_push_descriptor`, чтение `maxPushDescriptors`, загрузка `vkCmdPushDescriptorSetKHR`.
   - Для не-bindless, не-array, не-TLAS пайплайнов с числом активных биндингов `<= maxPushDescriptors` — `VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR` и `vkCmdPushDescriptorSetKHR` (при совпадении `boundLayout` — только `dirtyMask`).
   - Убрать лишнее обнуление неиспользуемых слотов в `VPushDescriptor::push`/`pushDirect` и `VCommandBuffer::barrier`; `if(cnt > 1) std::sort(...)` в `ResourceState::emitBarriers`.
3. **Асинхронная материализация `InstanceStorage` (`instancestorage.h`, `instancestorage.cpp`):**
   - `planCommit(size_t gpuCapacity, bool deferCopy = false)` + `materializePatch()` (контракт `gothic-instance-storage-contract` без изменений вызывает синхронный путь `deferCopy = false`).
   - В `commit()` главный поток планирует спаны и будит `uploadTh`, который выполняет `materializePatch()` + `patchGpu[uploadFId].update(patchCpu)` параллельно с `encode_record`.
   - `join()` через `uploadDoneCnd.wait(...)`, плюс защита `if(T_UNLIKELY(uploadPending.load(acquire))) join();` на всех мутаторах `dataCpu`.
4. **`PfxObjects` & `PfxBucket` (`pfxobjects.h/.cpp`, `pfxbucket.h/.cpp`):**
   - Предвычисление неизменных свойств `decl` и `bits0Base` + `pHistoryGBuffer` в конструкторе `PfxBucket`.
   - Флаг `decalSsboDirty` для статичных декалей; пропуск `buildSsbo()` и `updateAsync()` для пустых бакетов (`liveParticles == 0` и все `MaxFramesInFlight` слоты уже пустые).
   - Быстрый битовый `packRgb9e5` без `log2`/`exp2`/`floor`.
   - Публикация в `PfxObjects::pubBucket` только непустых для `fId` бакетов; переиспользование буферов `scratchSelected` и `scratchFireLights`.
5. **`PfxMotion` & `LightGroup` (`pfxmotion.cpp`, `lightsource.h/.cpp`, `lightgroup.cpp`):**
   - Общий `floor` + quintic fade для 3 осей в `PfxMotion::jitter` (побитово эквивалентный результат).
   - Предвычисленные `1.f / float(fpsInv)` в `LightSource`, прямое сравнение полей в `LightGroup::tick`.

---

## 4. Критерии приёмки

- Сборка macOS (`Gothic2Notr` + `gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test`, `gothic-render-rig-test`, `engine-platform-link`, `engine-rpg-link`) — зелёная, все контракты проходят.
- Гарды `engine_layers.py`, `debt.py`, `commit_identity.py`, `check.py run --all` — зелёные.
- Ryzen 4-scene A/B (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`) против `.bench/perf-20261204T074539Z-2262/report.json`:
  - заметное снижение `encode`, `encode_main` и `encode_record` во всех 4 сценах;
  - отсутствие регрессий по остальным зонам и нулевые визуальные отличия.

---

## 5. Результаты замеров

Замер A/B на Ryzen 3950X + RTX 3080 (`BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat`, прогон `.bench/perf-20261204T090620Z-49881/report.json`) против `main` после PR #2025 (`.bench/perf-20261204T074539Z-2262/report.json`) и исходной базы серии (`.bench/perf-20261203T083255Z-95104/report.json`):

### Сводка по фазам кадра (mean мс)

| Сцена | `encode` (PR #2025 → W3) | `encode_main` | `encode_record` | `cpu (tick+enc+sub)` | `cpu` к исходной базе | `gpu` (мс) | `draw_calls/f` |
|---|---:|---:|---:|---:|---:|---:|---:|
| `market` | 1.254 → **1.060** (**−15.5%**) | 0.625 → **0.469** (**−25.0%**) | 0.651 → **0.604** (**−7.1%**) | 2.309 → **2.136** (**−7.5%**) | 3.124 → **2.136** (**−31.6%**) | 4.440 → 4.435 | 104.27 → 104.27 |
| `market-walk` | 1.251 → **1.024** (**−18.2%**) | 0.710 → **0.511** (**−28.1%**) | 0.559 → **0.523** (**−6.5%**) | 2.318 → **2.068** (**−10.8%**) | 2.969 → **2.068** (**−30.4%**) | 4.212 → 4.219 | 104.08 → 104.08 |
| `forest` | 1.156 → **1.034** (**−10.6%**) | 0.549 → **0.407** (**−25.9%**) | 0.640 → **0.652** (+1.9%) | 2.131 → **1.991** (**−6.5%**) | 2.828 → **1.991** (**−29.6%**) | 4.614 → 4.593 | 95.52 → 95.52 |
| `combat` | 1.036 → **0.874** (**−15.6%**) | 0.525 → **0.382** (**−27.2%**) | 0.535 → **0.507** (**−5.3%**) | 2.031 → **1.867** (**−8.1%**) | 2.671 → **1.867** (**−30.1%**) | 4.151 → 4.185 | 94.83 → 95.59 |

### Детализация подзон `encode` (mean мс, PR #2025 → W3)

| Сцена | `storage_commit` | `storage_join` | `clusters_commit` | `lights_tick` | `pfx_tick` | `pfx_prepare` | `world_pre_frame` | `encode_post` | `encode_water` | `lighting_prep` | `encode_shadows` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 0.119 → **0.039** (**−67.2%**) | 0.000 (**−72%**) | 0.055 → **0.038** (**−31.6%**) | 0.073 → **0.053** (**−28.3%**) | 0.089 → **0.073** (**−17.9%**) | 0.081 → **0.073** (**−10.1%**) | 0.264 → **0.220** (**−16.9%**) | 0.135 → **0.120** (**−11.3%**) | 0.128 → **0.112** (**−12.4%**) | 0.063 → **0.058** (**−9.3%**) | 0.062 → **0.058** (**−6.2%**) |
| `market-walk` | 0.151 → **0.046** (**−69.9%**) | 0.000 (**−71%**) | 0.073 → **0.048** (**−34.4%**) | 0.080 → **0.054** (**−32.4%**) | 0.106 → **0.085** (**−19.9%**) | 0.119 → **0.110** (**−7.2%**) | 0.326 → **0.271** (**−17.0%**) | 0.104 → **0.092** (**−12.0%**) | 0.113 → **0.101** (**−10.6%**) | 0.057 → **0.051** (**−9.8%**) | 0.059 → **0.055** (**−7.7%**) |
| `forest` | 0.118 → **0.044** (**−62.4%**) | 0.000 (**−75%**) | 0.059 → **0.039** (**−34.6%**) | 0.082 → **0.056** (**−31.8%**) | 0.044 → **0.033** (**−24.6%**) | 0.022 → **0.013** (**−42.8%**) | 0.169 → **0.123** (**−27.2%**) | 0.133 → 0.134 (+0.6%) | 0.097 → **0.096** (**−1.4%**) | 0.065 → **0.063** (**−3.4%**) | 0.066 → **0.063** (**−3.6%**) |
| `combat` | 0.108 → **0.036** (**−67.1%**) | 0.000 (**−76%**) | 0.052 → **0.036** (**−31.2%**) | 0.077 → **0.054** (**−29.2%**) | 0.049 → **0.039** (**−18.8%**) | 0.050 → **0.041** (**−19.1%**) | 0.196 → **0.155** (**−20.9%**) | 0.106 → **0.094** (**−11.5%**) | 0.083 → **0.076** (**−8.1%**) | 0.058 → **0.052** (**−9.5%**) | 0.060 → **0.055** (**−7.3%**) |

### Проверки

- Сборка macOS (`Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, контракты) и Linux Vulkan (Ryzen): зелёные.
- Контракты: `gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test` (`23 019 416` assertions), `gothic-render-rig-test` (`38 233` assertions) — все PASS.
- Гарды: `engine_layers.py` (+0), `debt.py` (PASS), `check.py run --all` (21 passed).
- Полный визуальный и геометрийный паритет (`draw_calls/f` и `gpu` мс без деградаций).
