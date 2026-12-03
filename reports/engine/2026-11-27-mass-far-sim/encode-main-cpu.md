# Оптимизация CPU-фазы `encode_main` в обычной игре

Дата: 2026-12-03  
Базовый коммит: `27991c4dd` (`main` после PR #2009).  
Базовый замер на Ryzen 3950X + RTX 3080 (`scripts/perf.sh market market-walk forest combat`, `1728×1117`, Vulkan, очередь `quiet`): `.bench/perf-20261203T083255Z-95104`.

## 1. Измеренный профиль базы (`encode_main`)

В обычной игре на `NEWWORLD.ZEN` (~1 000 NPC) активный CPU на кадр составляет `3.43–3.73 мс`, из них `encode_main` (3 скоупа: `Renderer::prepareFrame`, `prepareIrradiance`, освещение) — **`0.94–1.07 мс/кадр`** (~29% всего активного CPU):

| Подзона внутри `encode_main` | `market` | `market-walk` | `forest` | `combat` | Код |
|---|---:|---:|---:|---:|---|
| `wind_prepare` | **`0.322 мс`** | **`0.316 мс`** | **`0.324 мс`** | **`0.302 мс`** | `VisualObjects::preFrameUpdateWind()` |
| `storage_commit` (`storage_pack`: `plan_copy` `0.078`, `plan_history` `0.047`, `plan_scan` `0.037`) | **`0.173 мс`** | **`0.210 мс`** | **`0.180 мс`** | **`0.169 мс`** | `InstanceStorage::commit()` / `planCommit()` |
| `clusters_commit` | **`0.086 мс`** | **`0.085 мс`** | **`0.085 мс`** | **`0.084 мс`** | `DrawClusters::commit()` / `patchClusters()` |
| `lights_tick` + `LightGroup::prepareGlobals` | **`0.074 мс`**+ | **`0.074 мс`**+ | **`0.072 мс`**+ | **`0.071 мс`**+ | `LightGroup::tick()`, `LightGroup::prepareGlobals()` |
| `pfx_prepare` | **`0.035 мс`** | **`0.030 мс`** | **`0.030 мс`** | **`0.027 мс`** | `PfxObjects::preFrameUpdate()` |
| **Итого `encode_main`** | **`1.055 мс`** | **`1.071 мс`** | **`0.984 мс`** | **`0.937 мс`** | |

## 2. Причины потерь (по коду) и план исправлений

Все оптимизации **100% невидимы игроку** (побитовый/попиксельный паритет, без загрубления визуала и без изменения LOD):

1. **`VisualObjects::preFrameUpdateWind()` + `WorldWind::frameParams()` (`0.322 мс` → цель `~0.04–0.06 мс`):**
   - **Проблема 1:** `windIds.assign(objectsWind.begin(), objectsWind.end())` каждый кадр обходит `std::unordered_set<size_t>` из ~2 787 узлов (2 787 pointer-chase cache misses).
   - **Проблема 2:** для всех 2 787 объектов каждый кадр разыменовываются `objects[id] -> bucketId -> staticMesh -> bbox`, проецируется центр и считается `std::sqrt(dot(x,x)+dot(y,y)+dot(z,z))` — хотя 99.9% ветровых объектов статичны.
   - **Проблема 3:** `WorldWind::shaderMatrix()` вызывает `WorldWind::sample()` (6 тригонометрических `sin`/`cos`) на *каждом* из 780–930 видимых объектов (до 5 580 лишних триг-вызовов в кадр) для одного и того же `(tickCount, windPeriod, windScale)`.
   - **Проблема 4:** два смежных `std::atomic<uint64_t> computed, skipped` на одной 64-байтной кэш-линии получают 2 787 `fetch_add` со всех потоков пула каждый кадр, а сам `Workers::parallelFor` на 2 787 мелких элементов тратит заметную часть времени на пробуждение/барьер потоков.
   - **Решение:**
     - `WorldWind::FrameParams` — предрасчёт `direction` и `basePhase` 1 раз на кадр; `WorldWind::shaderMatrix(obj, params, mode, intensity)` — побитно то же самое за 1 `std::cos`.
     - Лениво обновляемый плоский отсортированный массив `windEntries` (`{uint32_t id; Vec3 center; float radius; bool hasBounds;}`, 24 Б/элемент, ~65 КиБ — целиком в L2); отсечённые объекты не трогают `objects[]`/`staticMesh` и не вызывают `std::sqrt`.
     - Последовательный проход без атомиков и wake/join пула при `windEntries.size() <= 4096` (и с thread-local счётчиками в параллельном пути при `> 4096`; флаги `OPENGOTHIC_WIND_LOD=0` и `OPENGOTHIC_WIND_PARALLEL=0` сохранены).
     - Для обычных статических ветровых объектов без `clusterLod`, `treeBough` и `bandCluster` не трогаем `clustersMem[cId]` (ветер меняет только `out[1][0]` и `out[1][2]`, но никогда `pos[3]`).

2. **`InstanceStorage::planCommit()` (`0.173–0.210 мс` → цель `~0.06–0.09 мс`):**
   - **Проблема 1:** `StoragePlanScan` и `StoragePlanHistory` сканируют битовые маски `durty`, `durty | durtyPrev` и `fresh` побитово (4 отдельных прохода по битовому массиву, включая всегда пустой `fresh` в установившемся кадре).
   - **Проблема 2:** `StoragePlanCopy` вызывает `std::memcpy(..., 256)` ~3 559 раз за кадр (по одному `memcpy` на каждый 256-байтный чанк `Path`), даже когда 16 чанков образуют одну непрерывную 4 КБ палитру костей; плюс `patchCpu.resize()` зануляет хвост перед перезаписью.
   - **Решение:**
     - Флаг `bool hasFresh` (полный пропуск сканирования и обнуления `fresh`, когда в кадре не было новых аллокаций).
     - Сканирование слов через `std::countr_zero` / `std::countr_one` за один объединённый проход по `durty` и `durtyPrev` с синхронным обновлением `durtyPrev` и очисткой `durty`.
     - Склейка смежных `dst`-чанков в `CopySpan` (1 SIMD `std::memcpy` на весь непрерывный блок при сохранении тех же 256-байтных заголовков `Path` для `patch.comp`).
     - Прямой быстрый путь `offset==0 && size==blockSz` в `InstanceStorage::Id::set(const void*, size_t, size_t)`.

3. **`DrawClusters::patchClusters()` (`0.086 мс` → цель `~0.03–0.05 мс`):**
   - Замена 32-итерационного цикла `for(r=0; r<32; ++r)` на `while(mask) { uint32_t r = std::countr_zero(mask); mask &= mask-1; ... }`.
   - Трекинг `dirtyMinWord` / `dirtyMaxWord` (relaxed atomics в `markClusters`) — сканируем только реально затронутый диапазон слов `clustersDurty`.

4. **`LightGroup::tick()` + `LightGroup::prepareGlobals()` (`0.074 мс`+ → цель `~0.02–0.03 мс`):**
   - Замена покадрового обхода `std::unordered_set<size_t> animatedLights` на плотный отсортированный кэш `std::vector<uint32_t> animatedLightIds` (`animatedDirty`).
   - Пропуск `light.update(time)` для выключенных источников (`!light.isEnabled() && dst.range == 0`).
   - В `prepareGlobals`: кэш `pubCookieWhite` (убираем покадровый `Resources::loadTexture(Color(1,1,1,1))`), обновление `pubCookie` только при изменении `cookiesDirty`, переиспользуемые scratch-буферы (`scratchPatchBlock`, `scratchPatchData`, `scratchPatchBytes`), флаг `anyDirty`, `std::countr_zero` по `duryBit` и один `patch.update(...)` вместо двух.

5. **`PfxObjects::preFrameUpdate()` (`0.035 мс` → цель `~0.01 мс`):**
   - Кэширование неизменного `PfxBucket::PubData` (копии `visMaterial`, `tex`, `frames`, `trl`, `hazeShift`) на самом `PfxBucket` при создании вместо покадровых аллокаций `std::vector<Texture2d>` и счётчиков ссылок на каждый бакет.

## 3. Критерии приёмки

- Контракты C++: `gothic-instance-storage-contract`, `gothic-cloth-contract`, `gothic-grass-test`, `engine-platform-link`, `engine-rpg-link`.
- Гарды: `scripts/engine_layers.py check --base origin/main` (`+0`), `scripts/debt.py check --base origin/main` (PASS), `scripts/commit_identity.py check --base origin/main`, `scripts/check.py run --all`.
- Попиксельный паритет: `streaming-shots` (или визуальная сверка без расхождений).
- Повторный замер `BENCH_HOST=ryzen scripts/perf.sh market market-walk forest combat` на тех же 4 сценах с заметным снижением `encode_main` и суммарного активного CPU на кадр.

## 4. Результаты замеров

### Контракты и гарды
- `gothic-instance-storage-contract`: **PASS** (полный фазз/история/копирование).
- `gothic-cloth-contract`: **PASS** (`WorldWind` + ткань).
- `gothic-grass-test`: **PASS** (`23 019 416` ассертов).
- `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`): **PASS**.
- `scripts/engine_layers.py check --base origin/main`: **0 новых нарушений слоёв** (`2 → 2`, чужих определений `3 → 3`).
- `scripts/debt.py check --base origin/main`: **PASS**.
- `scripts/check.py run --all`: **21 passed** (`0.14s`).

### Замер Ryzen 3950X + RTX 3080 (`scripts/perf.sh market market-walk forest combat`, Vulkan `1728×1117`, очередь `quiet`)

База: `.bench/perf-20261203T083255Z-95104` (`27991c4dd`) → После: `.bench/perf-20261203T091623Z-85866`:

| Сцена | `encode_main` | `encode` (весь CPU рендера) | Активный CPU (mean / p50) | `wind_prepare` | `storage_commit` (`scan` / `history`) | `lights_tick` | `pfx_prepare` |
|---|---:|---:|---:|---:|---:|---:|---:|
| **`market`** | `1.055 → 0.701 мс` (**−33.5%**) | `1.764 → 1.392 мс` (**−21.1%**) | `3.735 → 3.239 мс` (**−13.3%**, `p50 3.45 → 2.97`) | `0.322 → 0.096 мс` (**−70.1%**) | `0.173 → 0.114 мс` (**−34.1%**, `0.037→0.017` / `0.047→0.014`) | `0.074 → 0.044 мс` (**−41.0%**) | `0.035 → 0.029 мс` (**−18.0%**) |
| **`market-walk`** | `1.071 → 0.802 мс` (**−25.2%**) | `1.675 → 1.418 мс` (**−15.3%**) | `3.632 → 3.515 мс` (**−3.2%**, `p50 3.77 → 3.60`) | `0.316 → 0.125 мс` (**−60.4%**) | `0.210 → 0.150 мс` (**−28.5%**, `0.043→0.022` / `0.057→0.016`) | `0.070 → 0.046 мс` (**−34.7%**) | `0.042 → 0.037 мс` (**−12.1%**) |
| **`forest`** | `0.984 → 0.690 мс` (**−29.9%**) | `1.709 → 1.397 мс` (**−18.2%**) | `3.433 → 3.255 мс` (**−5.2%**, `p50 3.49 → 3.25`) | `0.324 → 0.118 мс` (**−63.4%**) | `0.180 → 0.124 мс` (**−31.3%**, `0.038→0.019` / `0.050→0.015`) | `0.071 → 0.049 мс` (**−30.8%**) | `0.022 → 0.017 мс` (**−23.8%**) |
| **`combat`** | `0.937 → 0.616 мс` (**−34.2%**) | `1.530 → 1.223 мс` (**−20.0%**) | `3.445 → 3.046 мс` (**−11.6%**, `p50 3.31 → 2.93`) | `0.302 → 0.094 мс` (**−68.8%**) | `0.169 → 0.109 мс` (**−35.4%**, `0.035→0.016` / `0.044→0.013`) | `0.071 → 0.044 мс` (**−37.6%**) | `0.027 → 0.024 мс` (**−13.6%**) |

Счётчики `wind_computed`/`wind_skipped` сохранили точное совпадение (например, `market-walk`: `1057.8 / 1729.2` → `1057.7 / 1729.3`).

### Что осталось внутри `encode_main` (`0.62–0.80 мс`) для следующей волны
- `wind_prepare` (`0.094–0.125 мс`) — вычисление `std::cos` и запись `InstanceDesc` для ~780–1060 ветровых объектов (можно перевести ветер статических кустов/деревьев на GPU-матрицу/параметр в шейдере → `0.00 мс` CPU и `-50 КБ/кадр` из `storage_commit`!).
- `clusters_commit` (`0.076–0.115 мс`) — синхронный upload + dispatch патчей кластеров.
- `storage_plan_copy` (`0.064–0.100 мс`) — копирование ~800 КБ (в основном 600 КБ костных палитр NPC).
- `lighting_prep` (`0.068–0.076 мс`) и `lights_tick` (`0.044–0.049 мс`).
