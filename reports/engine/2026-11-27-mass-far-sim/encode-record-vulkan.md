# Оптимизация `encode_record`: Tempest Vulkan command/descriptor/pipeline hot path

**Дата:** 2026-12-03
**Ветка:** `perf/encode-record`
**База для сравнения:** `.bench/perf-20261203T102650Z-27939` (после PR #2015, Ryzen 3950X + RTX 3080, Vulkan `1728×1117`, `quiet`)

---

## 1. Эталон с числами (база после PR #2015)

| Сцена | `encode` | `encode_record` | `encode_shadows` | `encode_water` | `encode_post` | `lighting_prep` | `visibility_cpu` | `sky_prepare` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 1.373 ms | **0.755 ms** | 0.078 ms | 0.134 ms | 0.150 ms | 0.076 ms | 0.022 ms | 0.033 ms |
| `market-walk` | 1.327 ms | **0.650 ms** | 0.072 ms | — | 0.118 ms | 0.069 ms | 0.022 ms | 0.030 ms |
| `forest` | 1.239 ms | **0.733 ms** | 0.080 ms | — | 0.144 ms | 0.077 ms | 0.023 ms | 0.034 ms |
| `combat` | 1.127 ms | **0.625 ms** | 0.073 ms | — | 0.115 ms | 0.068 ms | 0.020 ms | 0.028 ms |

`encode_record` (`0.625–0.755 ms`) — крупнейший оставшийся блок `encode` (`52%–59%` всего времени записи кадра).

### Найденные узкие места в `Tempest/Engine/gapi/vulkan/`

1. **`VCommandBuffer::reset()` / `newChunk()` (`vcommandbuffer.cpp:360-376, 1429-1449`):**
   - Каждый render pass кадра (~18–25 проходов) вызывает `newChunk()` → `vkAllocateCommandBuffers(1)`.
   - В начале следующего кадра `reset()` после `vkResetCommandPool(pool, 0)` (который уже сбросил все буферы пула) дополнительно вызывает `vkResetCommandBuffer(impl, VK_COMMAND_BUFFER_RESET_RELEASE_RESOURCES_BIT)` (сбрасывая внутренние страницы драйвера) и в цикле ~20 раз вызывает `vkFreeCommandBuffers(1)`.
2. **`VPushDescriptor::push()` (`vpushdescriptor.cpp:76-79, 178-197`):**
   - На каждом не-bindless draw/dispatch (~150+ раз/кадр) вызывает `dev.setLayouts.findLayout(lay)` — захват `std::mutex` + линейный проход по всем ~100 `VkDescriptorSetLayout` с тремя `std::memcmp` на запись — хотя `VPipeline`/`VCompPipeline` уже знают свой `VkDescriptorSetLayout` при создании.
   - И `VPushDescriptor::push`, и `VCommandBuffer::handleSync` проходят циклом `0..31` вместо битовой маски `lay.active` (`std::countr_zero`).
3. **`VPoolCache::allocBindless()` (`vpoolcache.cpp:329-346`):**
   - На каждом bindless draw (~50–60 раз/кадр) копирует `LayoutDesc`, захватывает три мьютекса (`VSetLayoutCache::syncLay`, `VPsoLayoutCache::sync`, `VPoolCache::sync`), делает два линейных поиска по ~100 layout’ам и линейно сканирует `descriptors`, где каждый `DSet` весит ~960 Б (из-за `Bindings`), сравнивая **все 32 слота** (`i.bindings != binding`), включая мусор в неактивных слотах (промахи кэша и лишние `VkDescriptorPool` / `vkUpdateDescriptorSets`).
4. **Избыточные `setBinding` / `setPipeline` / `implSetUniforms` (`vcommandbuffer.cpp:556-601, 754-788, 825-857`):**
   - `setBinding` всегда выставляет `bindings.durty = true` даже при идентичном ресурсе.
   - `setPipeline`/`setComputePipeline` всегда сбрасывают `pipelineLayout = VK_NULL_HANDLE` и `bindings.durty = true` даже при повторной привязке того же самого PSO.
5. **Мелкие накладные расходы в горячем пути:**
   - `VCommandBuffer::setDebugMarker` вызывает `memset` + `std::snprintf` на каждом маркере (~40–50 раз/кадр), даже когда `device.props.hasDebugMarker == false`.
   - `ResourceState::flush` не имеет быстрого выхода при пустом `imgState` и `uavDstBarrier == SyncStage::None`.
   - `drawTreeHistory` в `Renderer::recordFrame` не был обёрнут в `FrameProfile::Zone::GBufferRecord` (показывал `0.000 ms`).

---

## 2. Как решают и какие ловушки

1. **Пул переиспользуемых `VkCommandBuffer` (`freeChunks`) в `VCommandBuffer`:**
   - По спецификации Vulkan `vkResetCommandPool(dev, pool, 0)` переводит все command buffers пула в состояние `Initial` без освобождения внутренней памяти.
   - В `reset()` переносим `chunks[1..N-1]` в `freeChunks`, а `chunks[0]` оставляем как `impl`; в `newChunk()` и `barrier()` берём буфер из `freeChunks` без `vkAllocateCommandBuffers`. В `~VCommandBuffer()` освобождаем `impl`, `chunks` и `freeChunks`.
   - **Ловушка:** при смене чанка (`newChunk()`) и в `reset()` обязательно сбрасывать кэш привязанных `VkPipeline`/`VkPipelineLayout` и `dirtyGraphics`/`dirtyCompute`, так как новый `VkCommandBuffer` не наследует состояние предыдущего.
2. **Кэш `descSetLayout` и 1-слотовый `BindlessLayoutCache` на `VPipeline` / `VCompPipeline` + плотный `descriptorKeys` (24 Б) + active-only хеш в `VPoolCache`:**
   - Статический `descSetLayout` сохраняется на `VPipeline`/`VCompPipeline` в конструкторе; `VPushDescriptor::push(dLay, *lay, bindings)` полностью минует `VSetLayoutCache::findLayout`.
   - Для bindless (`isUpdateAfterBind()`): 1-слотовый кэш `(runtimeCapacities -> dLay, pLay)` на `VPipeline`/`VCompPipeline` под лёгким `SpinLock` — при стабильных размерах массивов (99.99% кадров) обходит `VSetLayoutCache` и `VPsoLayoutCache`.
   - В `VPoolCache`: 64-битный хеш по активным слотам `active` (`dLay`, `array & active`, `(data, offset, smp, map)`), параллельный компактный массив ключей `{hash, dLay, set}` (24 Б вместо 960 Б `DSet`) и хранение только активных слотов в `descriptors` (как уже сделано в `allocSplit`). При `notifyDestroy` поддерживаем синхронный swap-pop обоих векторов.
3. **Раздельные битовые маски `dirtyGraphics` / `dirtyCompute` и кэш `boundDrawPipeline` / `boundCompPipeline`:**
   - В Vulkan bind points `GRAPHICS` и `COMPUTE` независимы; `setBinding` выставляет бит `1u << id` в обеих масках только при фактическом изменении слота.
   - `beginRendering` сбрасывает `boundDrawPipeline`, `dirtyGraphics = ~0u`, `dirtyCompute = ~0u`, чтобы первый draw прохода всегда выполнил `handleSync` (накопление `bindings.read/write` прохода) и `vkCmdBindPipeline`, а следующий compute после прохода заново посчитал свой `handleSync`.
   - При повторном draw/dispatch с тем же PSO и `(dirtyMask & lay.active) == 0` и неизменным `split` пропускаем `implSetUniforms` целиком.
   - При смене `vboStride` в `bindVbo` сбрасываем `boundDrawPipeline = VK_NULL_HANDLE` и помечаем `dirtyGraphics |= ~0u`.
4. **`setDebugMarker` и `ResourceState::flush`:**
   - Ранний выход в `setDebugMarker` после `profileRegion(tag)` при `!device.props.hasDebugMarker`.
   - Ранний выход в `ResourceState::flush` при `imgState.empty() && uavDstBarrier == SyncStage::None`.

---

## 3. Критерии приёмки

- Ноль визуальных изменений, строгое соответствие спецификации Vulkan (включая `notifyDestroy`, `notifyUpdate`, смену `vboStride`, `splitDescriptors` и multi-chunk барьеры).
- Все C++ контракты (`gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test`, `engine-platform-link`, `engine-rpg-link`) и `engine_layers.py` (`+0`) / `debt.py` / `check.py run --all` зелёные.
- На Ryzen (`scripts/perf.sh market market-walk forest combat`) измеримое снижение `encode_record` и `encode` по всем 4 сценам без регрессии `encode_main` и GPU.

---

## 4. Результаты замеров

**Прогон после правок:** `.bench/perf-20261203T112331Z-45527` (Ryzen 3950X + RTX 3080, Vulkan `1728×1117`, `quiet`, 4 сцены).
**База после wave 2 (PR #2015):** `.bench/perf-20261203T102650Z-27939`.
**Исходная база (до wave 1):** `.bench/perf-20261203T083255Z-95104`.

### Сравнение `encode_record` и `encode` (mean / p50, мс)

| Сцена | `encode_record` w2 → rec (mean) | `encode_record` w2 → rec (p50) | `encode` w2 → rec (mean) | `encode` от базы (до w1) | `gbuffer_record` (ранее 0) | GPU mean (w2 → rec) |
|---|---:|---:|---:|---:|---:|---:|
| `market` | 0.755 → **0.677** (**−10.3%**) | 0.637 → **0.569** (**−10.7%**) | 1.373 → **1.268** (**−7.6%**) | 1.764 → 1.268 (**−28.1%**) | 0.093 | 4.408 → 4.453 |
| `market-walk` | 0.650 → **0.567** (**−12.8%**) | 0.648 → **0.572** (**−11.7%**) | 1.327 → **1.236** (**−6.8%**) | 1.675 → 1.236 (**−26.2%**) | 0.087 | 4.259 → 4.275 |
| `forest` | 0.733 → **0.687** (**−6.3%**) | 0.661 → **0.586** (**−11.3%**) | 1.239 → **1.190** (**−4.0%**) | 1.709 → 1.190 (**−30.4%**) | 0.093 | 4.539 → 4.553 |
| `combat` | 0.625 → **0.544** (**−13.0%**) | 0.626 → **0.541** (**−13.6%**) | 1.127 → **1.022** (**−9.3%**) | 1.530 → 1.022 (**−33.2%**) | 0.081 | 4.182 → 4.172 |

### Подзоны записи кадра (mean, мс, w2 → rec)

| Сцена | `encode_shadows` | `lighting_prep` | `encode_post` (p50) | `encode_water` (p50) | `visibility_cpu` | `encode_main` | `active_cpu` от базы (до w1) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `market` | 0.078 → **0.064** (**−17.6%**) | 0.076 → **0.066** (**−13.1%**) | 0.115 → **0.106** (−7.8%) | 0.116 → **0.113** (−2.6%) | 0.022 → **0.020** (−11.4%) | 0.641 → **0.612** (−4.4%) | 3.804 → **3.293** (**−13.4%**) |
| `market-walk` | 0.072 → **0.059** (**−18.0%**) | 0.069 → **0.059** (**−14.1%**) | 0.117 → **0.105** (−10.3%) | 0.118 → **0.115** (−2.5%) | 0.022 → **0.018** (−17.9%) | 0.697 → **0.687** (−1.5%) | 3.713 → **3.418** (**−7.9%**) |
| `forest` | 0.080 → **0.069** (**−14.0%**) | 0.077 → **0.069** (**−10.5%**) | 0.116 → **0.109** (−6.0%) | 0.094 → **0.086** (−8.5%) | 0.023 → **0.021** (−7.7%) | 0.536 → **0.535** (−0.2%) | 3.498 → **3.125** (**−10.7%**) |
| `combat` | 0.073 → **0.060** (**−17.4%**) | 0.068 → **0.058** (**−14.4%**) | 0.114 → **0.105** (−7.9%) | 0.095 → **0.084** (−11.6%) | 0.020 → **0.018** (−6.1%) | 0.526 → **0.502** (−4.5%) | 3.512 → **3.003** (**−14.5%**) |

Итоги:
- Все 4 сцены ускорились по `encode_record` (`−6.3%..−13.0%` mean, `−10.7%..−13.6%` p50) и по суммарному `encode` (`−4.0%..−9.3%` vs wave 2; `−26.2%..−33.2%` суммарно от исходного baseline; `combat` p50 `encode` опустился ниже 1 мс — `0.984 ms`).
- `encode_shadows` ускорился на `−14.0%..−18.0%`, `lighting_prep` на `−10.5%..−14.4%`, `encode_main` дополнительно на `−0.2%..−4.5%`.
- GPU-время не изменилось (`±0.01–0.04 ms`), подтверждая нулевые визуальные изменения; `gbuffer_record` теперь корректно учитывает HiZ-путь `drawTreeHistory` (`0.081–0.093 ms`).
