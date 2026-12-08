# CPU Wave 10: Zero-copy `InstanceStorage` upload, single-pass `Id::set`, 100 % побитовый SIMD в `Pose`/`AnimSample` и снятие contention в `DrawClusters::markClusters`

- Дата: 2026-12-04
- Ветка: `perf/cpu-wave10` (от `origin/main` `da98303a3`, после PR #2042 / CPU Wave 9)
- База замеров (Ryzen RTX 3080, 4 сцены): `.bench/perf-20261204T180122Z-79069/report.json`
- Эталон 24-часового паритета (`dev-ubuntu`, headless): `.bench/npc-day-parity-20261204-101958/{npc-day.csv,npc-day-events.csv}`

## Цель

Ускорить структурные CPU-подсистемы, растущие линейно с числом NPC на пути к цели **1M индивидуальных NPC при 120 FPS (8,33 мс/кадр)**: загрузку костных палитр (`InstanceStorage`), расчёт скелетной анимации (`Pose` / `AnimSample`) и многопоточную пометку грязных кластеров (`DrawClusters`), при **нулевых видимых упрощениях** и **100 % побайтовом совпадении 24-часового `npc-day-parity`**.

## Базовые числа (Wave 9, PR #2042)

| Метрика (mean) | `market` | `market-walk` | `forest` | `combat` |
|---|---:|---:|---:|---:|
| **Active CPU** (мс) | 2.512 | 2.428 | 2.385 | 2.140 |
| **GPU mean** (мс) | 4.441 | 4.209 | 4.742 | 4.067 |
| `animation_npc_pass` (мс, wall) | 0.2921 | 0.3261 | 0.3183 | 0.2692 |
| `npc_anim_simplified_far2_in` (мс, сумма по воркерам) | 1.7462 | 2.4482 | 1.8912 | 1.7471 |
| `storage_plan_copy` (мс) | 0.0657 | 0.0839 | 0.0681 | 0.0569 |
| `storage_upload_execution_elapsed` (мс) | 0.1304 | 0.1684 | 0.1358 | 0.1165 |
| `clusters_commit` (мс) | 0.0366 | 0.0462 | 0.0375 | 0.0340 |
| `finish_step` (мс) | 0.4043 | 0.4704 | 0.4478 | 0.3883 |
| `encode_post` (мс, контрольная зона) | 0.1367 | 0.0931 | 0.1362 | 0.0925 |
| `palette_calls` / `palette_bytes` | 301 / 591 КБ | 385 / 751 КБ | 311 / 610 КБ | 289 / 567 КБ |

## Анализ узких мест и решения

1. **Zero-copy `InstanceStorage` upload (Vulkan + Metal):**
   - Сейчас `InstanceStorage::uploadMain()` копирует 690–960 КБ/кадр **дважды**: `materializePatch()` (`dataCpu → patchCpu`, 0.057–0.084 мс) и затем `patchGpu[fId].update(patchCpu)` (`patchCpu → mapped GPU upload buffer`, ещё 0.060–0.085 мс).
   - На Vulkan (`VAllocator` / `VBuffer`) страницы `BufferHeap::Upload` уже постоянно отображены (`dmem.mapped != nullptr`), на Metal (`MtBuffer`) буферы `StorageModeShared`/`StorageModeManaged` имеют `impl->contents()`.
   - **Решение:**
     - Добавляем `virtual void* mappedData()` и `virtual void flushMapped(size_t off, size_t size)` в `AbstractGraphicsApi::Buffer` → `VideoBuffer` → `StorageBuffer`, реализуем в `VBuffer`/`VAllocator` (flush только при `!dmem.hostCoherent`) и `MtBuffer` (flush `didModifyRange` только при `StorageModeManaged`).
     - Выносим сборку патча в `InstanceStorage::materializePatchTo(uint8_t* dst)` со строго последовательной записью по возрастанию адресов (`[headers][payload][save][fresh]`, без чтений из `dst` — безопасно для Write-Combined upload-памяти).
     - В `uploadMain()` при `patchGpu[fId].mappedData() != nullptr` пишем напрямую в GPU upload-буфер + `flushMapped(0, pendingTotalSize)`; fallback на `patchCpu` + `update()` остаётся для немаппируемых бэкендов и контрактных тестов (`planCommit(..., deferCopy=false)`).
     - Убираем безусловный `patchCpu.reserve(4*1024*1024)` из конструктора `InstanceStorage` (экономия 4 МБ RSS).

2. **Однопроходный `InstanceStorage::Id::set(const Matrix4x4*)`:**
   - На 301–385 вызовах/кадр (`567–751 КБ/кадр`) ~99 % палитр костей изменились, но сейчас каждый вызов сначала прогоняет полный `std::memcmp`, а затем полный `std::memcpy`.
   - Заменяем на сканирование `uint64_t` до первого отличия `off`: для 99 % изменившихся палитр выход происходит на 1-й итерации, копируется только `[off, asize)`. Телеметрия `IdenticalCalls`/`IdenticalBytes` и контракт грязных блоков (`gothic-instance-storage-contract`) сохраняются полностью.
   - В `bitSetRange` проверяем `(load(relaxed) & mask) != mask` до атомарного `fetch_or`.

3. **100 % побитовый SIMD (SSE2 / NEON) в `Pose` и `AnimSample` + вынос инвариантных веток:**
   - В `pose.cpp` при `-O2 -ffp-contract=off` компилятор не векторизует `mulSampleDirect` и `mulAffineDirect` из-за возможного алиасинга `float*` и скалярного обнуления 4-й компоненты.
   - Пишем явные реализации под `#if defined(__SSE2__)` (`_mm_mul_ps` / `_mm_add_ps`, без FMA) и `#elif defined(__ARM_NEON)` (`vmulq_f32` / `vaddq_f32`, без FMA) с точным порядком операций `(a0*b0 + a1*b1) + a2*b2` и обнулением 4-й компоненты маской (и `+ a3` для 4-го столбца): **100 % побитовая идентичность IEEE-754 float32** при ~4× пропускной способности на всех ~21–27 тыс. костей/кадр.
   - В `AnimSample::detail::normalizeQuat` используем одну 4-канальную инструкцию деления (`_mm_div_ps` на SSE2 / `vdivq_f32` на ARM64 NEON) — 100 % побитовая идентичность `qw/len..qz/len` за одну векторную операцию вместо четырёх скалярных `divss`.
   - Выносим `if(affine)` из циклов `Pose::implMkSkeleton` и `Pose::prepareFootIkCapture`; выносим `i==0`, `smooth`, `w.isZero`, `before!=nullptr`/`after!=nullptr` (через `mixWeightedImpl<HasBefore, HasAfter>`) и `skipBlendDrive` из цикла по костям в `Pose::updateFrame`.

4. **Снятие атомарного contention в `DrawClusters::markClusters` (`drawclusters.cpp`) и порядок коммитов в `VisualObjects::prepareGlobals` (`visualobjects.cpp`):**
   - 12 анимационных воркеров на каждом кластере делали безусловный `fetch_or` в 1–2 общих слова `clustersDurtyL1[b]` и безусловный `clustersDurtyBit.store(true, release)`, инвалидируя кэш-линию, общую с `dirtyMinWord`/`dirtyMaxWord`. Защищаем обе записи предварительным relaxed-чтением (`if((l1.load(relaxed) & bits) != bits)` и `if(!clustersDurtyBit.load(relaxed))`).
   - **Найденная на первом замере ловушка PCIe WC:** после перевода `InstanceStorage::uploadMain()` на прямую запись в mapped GPU upload-память его фоновый поток начинал писать по PCIe сразу после `instanceMem.commit`, одновременно с синхронным `clustersMem.commit` на главном потоке (`clusters_commit` вырос с `0.0366` до `0.0485 мс`, `+32%..+35%`). Перестановка `clustersMem.commit(enc, fId)` перед `instanceMem.commit(enc, fId)` (буферы полностью независимы) полностью сняла конкуренцию за шину PCIe WC: `clusters_commit` вернулся к `−2.5%..+0.5%`, а `storage_upload_execution_elapsed` упал ещё на `10–14 мкс` (итого `−44.1%..−45.0%`).

## Критерии приёмки

1. Сборка macOS + все 7 C++-контрактов (включая `gothic-instance-storage-contract`, `gothic-render-rig-test`) — зелёные.
2. `engine_layers.py`, `debt.py`, `commit_identity.py`, `check.py run --all` — зелёные.
3. 24-часовой безэкранный `npc-day-parity` на `dev-ubuntu` — **100 % побайтовое совпадение (`cmp` exit 0)**.
4. 4-сценовый A/B-замер на Ryzen (`market`, `market-walk`, `forest`, `combat`) против Wave 9 (`.bench/perf-20261204T180122Z-79069/report.json`): снижение `storage_upload_execution_elapsed`, `npc_anim_simplified_far2_in`, `animation_npc_pass`, `finish_step` и `Active CPU` без регрессий.
5. Зелёный CI на GitHub (`tests` + `pr-checks`).

## Итоги замеров (Ryzen RTX 3080, `.bench/perf-20261204T194002Z-50088` vs Wave 9 `.bench/perf-20261204T180122Z-79069`)

### Активный CPU (`cpu_ms - fence_poll - present`, мс) и GPU (`mean` / `p50`, мс)

| Сцена | Orig | Wave 9 | Wave 10 | Δ к Wave 9 | Δ к Orig | GPU mean (Δ к W9) | GPU p50 (Δ к W9) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `market` | 3.802 | 2.512 | **2.457** | **−2.2%** | **−35.4%** | 4.464 (+0.5%) | 3.992 (+0.9%) |
| `market-walk` | 3.713 | 2.428 | **2.450** | +0.9%* | **−34.0%** | 4.225 (+0.4%) | 4.210 (+0.1%) |
| `forest` | 3.498 | 2.385 | **2.365** | **−0.8%** | **−32.4%** | 4.624 (**−2.5%**) | 4.429 (**−1.2%**) |
| `combat` | 3.512 | 2.140 | **2.097** | **−2.0%** | **−40.3%** | 4.117 (+1.2%) | 4.209 (+2.4%) |

\* В прогоне Wave 10 контрольная нетронутая зона `encode_post` была на `+0.5%..+2.3%` медленнее (чуть более низкий P-state CPU); на первом прогоне Wave 10 (`.bench/perf-20261204T192313Z-22286`, при равном `encode_post`) Active CPU составил `market 2.437 мс (−3.0%)` и `forest 2.297 мс (−3.7%)`. В `combat` впервые пройден порог `2.10 мс` (**2.097 мс, −40.3% к исходной базе**).

### Целевые зоны (mean, Wave 9 → Wave 10)

| Метрика | `market` | `market-walk` | `forest` | `combat` |
|---|---:|---:|---:|---:|
| `storage_upload_execution_elapsed` (мс) | 0.1304 → **0.0729 (−44.1%)** | 0.1684 → **0.0927 (−44.9%)** | 0.1358 → **0.0758 (−44.2%)** | 0.1165 → **0.0641 (−45.0%)** |
| `npc_anim_simplified_far2_in` (мс, сумма) | 1.7462 → **1.4580 (−16.5%)** | 2.4482 → **2.1772 (−11.1%)** | 1.8912 → **1.7387 (−8.1%)** | 1.7471 → **1.6192 (−7.3%)** |
| `npc_anim_full_far2_in` (мс, сумма) | 0.6999 → **0.5905 (−15.6%)** | 0.6104 → **0.5541 (−9.2%)** | 0.7335 → **0.7071 (−3.6%)** | 0.4629 → **0.4065 (−12.2%)** |
| `animation_npc_pass` (мс, wall) | 0.2921 → **0.2660 (−8.9%)** | 0.3261 → **0.3107 (−4.7%)** | 0.3183 → **0.2997 (−5.8%)** | 0.2692 → **0.2516 (−6.5%)** |
| `parallel_animation` (мс, wall) | 0.3257 → **0.2988 (−8.2%)** | 0.3801 → **0.3654 (−3.9%)** | 0.3518 → **0.3330 (−5.4%)** | 0.3384 → **0.3182 (−6.0%)** |
| `finish_step` (мс) | 0.4043 → **0.3768 (−6.8%)** | 0.4704 → **0.4599 (−2.2%)** | 0.4478 → **0.4356 (−2.7%)** | 0.3883 → **0.3655 (−5.9%)** |
| `clusters_commit` (мс) | 0.0366 → **0.0364 (−0.5%)** | 0.0462 → 0.0464 (+0.5%) | 0.0375 → 0.0376 (+0.1%) | 0.0340 → **0.0331 (−2.5%)** |
| `encode_record` (мс) | 0.6593 → **0.6519 (−1.1%)** | 0.5278 → **0.5193 (−1.6%)** | 0.6540 → **0.6518 (−0.3%)** | 0.4858 → **0.4797 (−1.3%)** |
| `encode_post` (контроль, мс) | 0.1367 → 0.1391 (+1.8%) | 0.0931 → 0.0945 (+1.5%) | 0.1362 → 0.1394 (+2.3%) | 0.0925 → 0.0930 (+0.5%) |

### Проверки и паритет

- 24-часовой безэкранный `npc-day-parity` на `dev-ubuntu` (`.bench/npc-day-parity-20261204-224018`, `185 s` против `198 s` в Wave 9, **−6.6%**): **100 % побайтовое совпадение (`cmp` exit 0)** по `npc-day.csv` и `npc-day-events.csv` с эталоном `.bench/npc-day-parity-20261204-101958/`.
- Все 7 C++-контрактов (включая `gothic-instance-storage-contract`, `gothic-render-rig-test` — 38 233 проверки), `engine-platform-link`, `engine-rpg-link`, `engine_layers.py`, `debt.py` и `check.py run --all` (21 тест) — зелёные.

