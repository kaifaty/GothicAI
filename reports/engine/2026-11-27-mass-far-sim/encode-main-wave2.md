# `encode_main` — волна 2: GPU static wind, пространственная сетка `LightGroup::nearLights` и выделенная страница Vulkan upload

**Дата:** 2026-12-03
**Ветка:** `perf/encode-main-wave2`
**База для сравнения:**
- До волны 1 (до PR #2012): `.bench/perf-20261203T083255Z-95104`
- После волны 1 (PR #2012): `.bench/perf-20261203T091623Z-85866` (база `27991c4dd`, до влития PR #2011 `ClothGpu` и PR #2013 `elemental-lights-statuses`)
- Волна 2 (итог): `.bench/perf-20261203T102650Z-27939` (4 сцены) и контрольный прогон `market` `.bench/perf-20261203T105038Z-72556`

---

## 1. Эталон с числами (база после волны 1, Ryzen 3950X + RTX 3080, Vulkan `1728×1117`, `quiet`)

| Сцена | Active CPU | `encode` | `encode_main` | `world_pre_frame` | `wind_prepare` | `storage_commit` | `clusters_commit` | `encode_record` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `market` | 3.239 ms | 1.392 ms | **0.701 ms** | 0.305 ms (unacc. 0.125 ms) | 0.096 ms | 0.114 ms (`plan_copy` 0.071) | 0.087 ms | 0.712 ms |
| `market-walk` | 3.748 ms | 1.545 ms | **0.802 ms** | 0.343 ms (unacc. 0.143 ms) | 0.125 ms | 0.150 ms (`plan_copy` 0.100) | 0.115 ms | 0.768 ms |
| `forest` | 3.204 ms | 1.430 ms | **0.690 ms** | 0.289 ms | 0.118 ms | 0.124 ms | 0.095 ms | 0.761 ms |
| `combat` | 3.046 ms | 1.246 ms | **0.616 ms** | 0.251 ms | 0.094 ms | 0.109 ms | 0.076 ms | 0.651 ms |

Три крупнейших оставшихся источника CPU в `encode_main`:
1. **`wind_prepare` (`0.094–0.125 ms`) + каскад в `storage_commit` (`0.109–0.150 ms`):** `VisualObjects::preFrameUpdateWind()` каждый кадр пересчитывает на CPU `WorldWind::shaderMatrix` для ~780–1,060 статических/подвижных объектов растительности и перезаписывает их 64-байтные `InstanceDesc` в `InstanceStorage` (~50–68 КБ и ~800–1,060 `patch_blocks` каждый кадр).
2. **Неучтённая часть `world_pre_frame` (`0.125–0.143 ms`):** `pfxGroup.tick(tickCount)` не имел собственной зоны профайлера; внутри него `PfxBucket::buildSsbo()` для каждого активного блока прозрачных частиц (дым/пар) вызывает `LightGroup::nearLights(p.pos, 300.f, lights)`, который каждый кадр делает **полный линейный проход по всем ~1,500 источникам света `NEWWORLD.ZEN`** (плюс локальная аллокация `std::vector<LightGroup::Near>` на каждый бакет).
3. **Конкуренция за `mmapSync` в Tempest Vulkan (`clusters_commit` `0.076–0.115 ms`):** `InstanceStorage::patchGpu` (до 4 МБ, обновляется фоновым потоком `uploadMain`) делил общую 128 МБ `BufferHeap::Upload` страницу и её `mmapSync` с маленькими буферами главного потока (`DrawClusters::patch`, `uboGlobalPf`, `pfxGpu`). Во время `prepareGlobals` главный поток в `clusters_commit` сразу после `instanceMem.commit` вставал в ожидание `mmapSync`, занятого потоком `uploadMain`.

---

## 2. Как решают и какие ловушки

1. **GPU static wind (`WorldWind`):**
   - Классический подход — сдвигать `mat[1].xz` в вершинном шейдере по общим параметрам ветра из `SceneDesc` (`worldWind`, `worldWindPrev`).
   - **Ловушка 1 — битовые коллизии в `InstanceDesc`:**
     - `animPtr` нельзя трогать: `vsm_rendering.comp:128` проверяет `if(obj.animPtr == 0)` как признак статического объекта; также там лежат `BoughJointTag` и `CanopyVertexNormal`.
     - `deformPtr` при `deformCount == 0` свободен для `Static`/`Movable` объектов без `bandCluster`: `tree_bough_dissolve.glsl` проверяет исключительно **бит 31** (`BoughBandTag = 0x80000000u`), а скин-морщины (`wrinkleBits`) пишутся только для `Animated` (`BK_SKIN`).
     - Решение: **бит 30** (`GpuWindTag = 0x40000000u`, маска `0xC0000000u == 0x40000000u`) при `deformCount == 0`, биты `0..23` (`0x00FFFFFFu`) хранят `magnitude / 0.1f` с точной 24-битной мантиссой float32 (`~6e-9`).
   - **Ловушка 2 — TAA motion vectors и culling:**
     - `vertex_process.glsl` применяет `worldWind` к `obj.mat` ДО `foliageMove`, `normal` и `pos`, а в `MAT_MOTION` применяет `worldWindPrev` к `prevMat` — при паузе/первом кадре/скачке часов `worldWindPrev == worldWind` и `prevDelta == 0` побитово.
     - `visibility_pass.comp` и `vsm_cull_meshlets.comp` (при `BK_SKIN|BK_MORPH|BK_STRAND == 0`) также применяют `applyWorldWind`, чтобы culling-бокс совпадал с рендером.
   - **Ловушка 3 — динамическая смена флагов:** при смене `setWind` (включая `intensity`) или `setDeformation` (`deformCount` `0 <-> >0`) переводим объект между GPU-ветром и CPU-фолбэком `objectsWind` через `syncWindState()`.
   - **Выключатель:** `OPENGOTHIC_WIND_GPU=0` возвращает прежний CPU-путь `objectsWind`.

2. **2D пространственная сетка `LightGroup::nearLights()`:**
   - Ленивая 2D-сетка по XZ (`CellCm = 1024.f`) с запасом `FlickerPadCm = 16.f` (фликер ламп сдвигает позицию на `<= 5 cm`, поэтому тики фликера **не инвалидируют** сетку!).
   - Инвалидация только на `alloc`, `free`, `setPosition`, `setEnabled`, `setRange`, `setFlicker` (и под защитой если в `tick` реальная позиция/радиус выйдут за запас — страховка `maxRange` и `paddedRadius`).
   - Дедупликация через `spatialStamp` + поколение `spatialStampGen` (без `memset` на каждый запрос) и точная 3D-проверка `(l.pos - at).quadLength() < (l.range + reach)^2` гарантирует **побитово тот же набор огней**.
   - Переиспользуемый `scratchNearLights` в `PfxBucket` убирает локальную аллокацию вектора.
   - Добавляется зона `FrameProfile::Zone::PfxTick` вокруг `pfxGroup.tick(tickCount)`.

3. **Выделенная страница для крупных `BufferHeap::Upload` SSBO в Tempest Vulkan (`VAllocator::alloc`):**
   - **Опыт 1 (отвергнут по замеру):** постоянный `vkMapMemory(0, VK_WHOLE_SIZE)` на 128 МБ странице `DEVICE_LOCAL | HOST_VISIBLE` (BAR1) ускорил `clusters_commit` вдвое (`0.087 → 0.043 ms`), но на RTX 3080 (256 МБ BAR1) замедлил `storage_upload_execution_elapsed` в **4.3×** (`0.070 → 0.298 ms`, падение скорости записи с `~11 GB/s` до `~2.5 GB/s`) и ухудшил `encode_record` (`0.712 → 0.859 ms`) из-за давления на BAR1.
   - **Итоговое решение:** для `BufferHeap::Upload` `StorageBuffer` размером `>= 512 КБ` (`UploadDedicatedSize`, в первую очередь `InstanceStorage::patchGpu`) выставляется `memRq.dedicated = true` — буфер получает собственный `VkDeviceMemory` и свой `mmapSync`, полностью устраняя блокировку `clusters_commit` потоком `uploadMain` при сохранении исходной скорости `storage_upload` (`0.076 ms`) и `encode_record` (`0.625–0.755 ms`).

---

## 3. Критерии приёмки

- Нулевые визуальные упрощения: геометрия, тени, HiZ, TAA motion vectors и свет на частицах совпадают с эталоном.
- Все C++ контракты (`gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test`, `gothic-wcb-contract`, `engine-platform-link`, `engine-rpg-link`) проходят.
- `engine_layers.py check --base origin/main` (`+0`), `debt.py check --base origin/main` (`PASS`), `check.py run --all` зелёные.
- На Ryzen (`scripts/perf.sh market market-walk forest combat`) измеримое снижение `encode_main` и `Active CPU` относительно волны 1 (`.bench/perf-20261203T091623Z-85866`) без регрессии GPU frame time.

---

## 4. Результаты замеров

Замер на Ryzen 3950X + RTX 3080 (Vulkan `1728×1117`, `quiet`, `scripts/perf.sh market market-walk forest combat`).
*Примечание:* между замером волны 1 (`27991c4dd`) и веткой волны 2 (`7930bfdaf`) в `main` также влились PR #2011 (`ClothGpu` плащи, `+5..6` draw calls в `market`/`market-walk`) и PR #2013 (`elemental-lights-statuses`).

### Сводка `encode_main` и ключевых подзон (мс/кадр, среднее по submitted-кадрам)

| Сцена | Метрика | До волны 1 | Волна 1 | Волна 2 | Δ к волне 1 | Δ к базе |
|---|---|---:|---:|---:|---:|---:|
| **`market`** | `encode_main` | 1.055 | 0.701 | **0.641** | **-8.7%** | **-39.3%** |
| | `world_pre_frame` | 0.577 | 0.305 | **0.247** | **-18.9%** | **-57.2%** |
| | `wind_prepare` | 0.322 | 0.096 | **0.000** | **-100.0%** | **-100.0%** |
| | `clusters_commit` | 0.086 | 0.087 | **0.057** | **-35.0%** | **-34.1%** |
| | `pfx_tick` (новая зона) | — | — | **0.089** | — | — |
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

### Счётчики `InstanceStorage` и `WorldWind`

| Сцена | `wind_computed` (w1 → w2) | `patch_bytes` (w1 → w2) | `patch_blocks` (w1 → w2) |
|---|---:|---:|---:|
| `market` | 774.7 → **0.0** | 797.8 KB → **764.3 KB** | 3514.6 → **3364.8** |
| `market-walk` | 1057.7 → **0.0** | 1088.6 KB → **976.9 KB** | 4757.6 → **4250.6** |
| `forest` | 933.8 → **0.0** | 859.2 KB → **801.1 KB** | 3769.9 → **3498.4** |
| `combat` | 734.8 → **0.0** | 677.8 KB → **719.3 KB** | 2978.2 → **3151.7** |

### Наблюдения для следующей волны
- `encode_main` суммарно за волны 1+2 снижен на **35%–46%** (`1.055 → 0.641`, `1.071 → 0.697`, `0.984 → 0.536`, `0.937 → 0.526 ms`).
- Следующие крупные цели внутри `encode`: `encode_record` (`0.625–0.755 ms`), `storage_plan_copy` (`0.071–0.093 ms`), `pfx_tick` (`0.041–0.098 ms`) и диагностика роста `pfx_prepare`/`commit_ubo` после влития `ClothGpu`/выяснения распределения BAR1-страниц.
