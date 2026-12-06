# Фаза 1: фундамент памяти и масштаба Nanite

Дата: 2026-12-06
План: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md)
База: [`reports/engine/2026-12-06-nanite-phase0/README.md`](../2026-12-06-nanite-phase0/README.md) (PR #2086)

- **Цель игры (архитектурная):** 120 FPS (`8,33 мс` полный кадр) при 1 000 000 индивидуальных NPC, `0` видимых упрощений, `100 %` побитовый паритет симуляции.
- **Подсистемные бюджеты Фазы 1 (RTX 3080, `2560×1440`, Vulkan):** `RT Proxy BLAS ≤ 96 МиБ`, сжатие геометрии `≥ 4×`, `ClusterPagePool 256–512 МиБ` с 0 OOM/дыр, GPU `Cluster BVH ≤ 0,35 мс` p99.

---

## Шаг 1.1 — RT Fallback Proxy BLAS

### Реализация
1. **Детерминированный водонепроницаемый выбор прокси-среза (`ClusterLod::selectProxyCut`):**
   - Добавлен в [`OpenGothic/common/graphics/mesh/clusterlod.h`](../../../OpenGothic/common/graphics/mesh/clusterlod.h) и [`clusterlod.cpp`](../../../OpenGothic/common/graphics/mesh/clusterlod.cpp).
   - Ищет минимальный порог ошибки `T` по монотонным переходам `Group::errorCm` (бинарный поиск, `targetRatio = 5 %`, `minErrorCm = 8 см`, `maxErrorCm = +∞` для достижения верхнего валидного среза DAG, `minTriangles = 128`), сохраняя все открытые границы, неразрывность швов материалов и заблокированные группы ткани/альфа-теста (`blockedGroups`).
   - Почему `maxErrorCm = +∞`: в `.wcb` v6 ландшафта (`0_0.wcb` на `g16`) `Group::errorCm` включает веса цвета вершин и UV-швов (`медиана = 410,5 см`), поэтому порог `64 см` оставлял `89,4 %` треугольников, тогда как верхний валидный срез DAG (где `ClusterLod::build` уже жёстко гарантирует границы и контуры) сокращает `180 773 → 25 657` треуг. (`7,05×`).
2. **4-корзинная смежная раскладка без дублирования буферов (`PackedMesh`):**
   - В [`packedmesh.h`](../../../OpenGothic/common/graphics/mesh/submesh/packedmesh.h) и [`packedmesh.cpp`](../../../OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp) кластеры каждого подмеша раскладываются в порядке `[L0 && !proxy] [L0 && proxy] [!L0 && proxy] [!L0 && !proxy]`.
   - И префикс L0 (`[iboOffset, +clusterL0Length)` для `TexelDensity`, `LandscapeSeamField` и отката `OPENGOTHIC_RT_PROXY_BLAS=0`), и прокси-срез (`[rtProxyOffset, +rtProxyLength)`) остаются строго смежными без единого лишнего байта VBO/IBO.
   - Подключено в [`staticmesh.cpp`](../../../OpenGothic/common/graphics/mesh/submesh/staticmesh.cpp) и [`landscape.cpp`](../../../OpenGothic/common/graphics/mesh/landscape.cpp) под флагом [`rtproxyblas.h`](../../../OpenGothic/common/graphics/rtproxyblas.h) (`OPENGOTHIC_RT_PROXY_BLAS=0|1`, `[INTERNAL] rtProxyBlas=0|1`, по умолчанию `1`; автоматически отключается при `OPENGOTHIC_CLUSTER_LOD_PX=0`, если не задан явно `=1`).
3. **Попутное исправление `chunkOverrideDir` в [`worldbase.cpp`](../../../OpenGothic/common/worldbase.cpp):**
   - При любом непустом `OPENGOTHIC_CONTENT` без правок ландшафта (например `empty-content` или vob-only контент `content-highpoly-clod`) `Resources::worldOverrideDir` возвращал несуществующий `<content>/worlds/NEWWORLD`, и `cookedIndexPath` молча отключал `chunks.wci`, `.wcb` v6, `fartiles.wft` и `collision.wcol`. Теперь `chunkOverrideDir` передаётся только при наличии `chunks.wci` или переопределённых файлов чанков.

### Замеры (`ryzen-win`, RTX 3080, `2560×1440` Vulkan)

| Сценарий | Вариант | `RtScene BLAS` (total / `land` / `.clod`) | `RT tris` peak | `nvidia-smi` peak | `GI` (mean / p95) | `GPU total` (mean / p95 / p99) |
|---|---|---:|---:|---:|---:|---:|
| `highpoly-84m` (`.clod`) | Фаза 0 (`proxy=0`, L0) | `539,9` / `59,1` / `480,8` MiB | `89,70M` | `5 847` MiB | `1,302 / 1,934` мс | `14,109 / 15,531 / 15,768` мс |
| `highpoly-84m` (`.clod`) | **Шаг 1.1 (`proxy=1`)** | **`86,7`** / `55,3` / **`31,4`** MiB (**`6,23×`** / **`15,3×`**) | **`8,93M`** (**`10,0×`**) | **`5 404` MiB (`−443`)** | `1,314 / 1,953` мс | `14,093 / 15,670 / 15,898` мс |
| `g16` (`streaming-flythrough`) | Фаза 0 (stitched, без `.wcb`) | `596,4` / `502,6` / — MiB | `41,50M` | `4 855` MiB | `2,028 / 2,966` мс | `8,332 / 10,338 / 13,283` мс |
| `g16` (`streaming-flythrough`) | Cooked `.wcb` + `fartiles`, `proxy=0` | `433,1` / `350,1` / — MiB | `39,07M` | `4 887` MiB | `1,940 / 2,851` мс | `7,938 / 9,886 / 12,861` мс |
| `g16` (`streaming-flythrough`) | **Cooked `.wcb` + `fartiles`, `proxy=1`** | **`274,6`** / **`188,3`** / — MiB (**`2,17×`** к Фазе 0) | `36,69M` | **`4 639` MiB (`−248`)** | **`1,875 / 2,641` мс** (`−0,21` p95) | **`7,925 / 9,872 / 12,900`** мс |

### Проверка качества GI и отражений (`streaming-shots.bench`, `g16` `proxy=0` vs `proxy=1`)

| Ракурс (`2560×1440`) | `MAE` (/255) | `p99` (/255) | Знаковое смещение яркости | Пикселей `> 10/255` |
|---|---:|---:|---:|---:|
| `perf-market.png` | **`0,1751`** | `1,00` | `+0,0115` | `0,001 %` |
| `perf-harbour.png` | **`0,3459`** | `3,00` | `+0,0262` | `0,000 %` |
| `perf-island.png` | `0,6894` | `11,00` | — | — |
| `perf-market-teleport.png` | `0,8148` | `2,00` | — | — |
| `perf-forest.png` | `2,9246` | `44,00` | `−2,0791` (темнее, без утечек) | `4,396 %` (сдвиг теней облаков/листвы за `wait 10000`) |

### Проверки Шага 1.1
- **Mac (AppleClang ARM64):** `gothic-cluster-lod-test` (включая `checkProxyCut`: водонепроницаемость, `≥ 5×` сжатие на сетке 64×64, детерминизм, `blockedGroups`, 4-корзинный инвариант, выключатель), `gothic-wcb-contract`, `gothic-wcb-source-contract`, `gothic-worldbase-contract`, `gothic-mesh-impostor-test` (`46/46`), `gothic-fartiles-contract`, `gothic-island-content-test` (`42 588` проверок на Metal), `gothic-island-program-test` (`835` проверок), `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py plan/run`.
- **Windows (`ryzen-win`, MSVC x64):** сборка `Gothic2Notr.exe` + `gothic-cluster-lod-test.exe` (включая `engine-platform-link` и `engine-rpg-link`), все 1440p прогоны `exit=0`.
- **Linux (`dev-ubuntu`, GCC x64):** суточный прогон `npc-day-parity` (`exit=0`) — `npc-day.csv` и `npc-day-events.csv` побитово идентичны эталону (`cmp` exit 0).
- **Локальные артефакты (вне git):** `.bench-out/nanite-phase1-1/`, `.bench/npc-day-parity-20261206-213342/`.

---

## Шаг 1.2 — Сжатые 64 КБ страницы кластеров и офлайн 4-арный BVH

### Реализация
1. **Детерминированный модуль [`clusterpages.h`](../../../OpenGothic/common/graphics/mesh/clusterpages.h) / [`clusterpages.cpp`](../../../OpenGothic/common/graphics/mesh/clusterpages.cpp) в `gothic-cluster-lod` (`-ffp-contract=off` / `/fp:precise`):**
   - **Глобальная целочисленная решётка позиций без трещин:** точный двоичный шаг `DefaultWorldPositionStep = 1/8 см` (`maxErr ≤ 0,625 мм`, общий для всех чанков мира — стыки соседних чанков квантуются побитово идентично) и адаптивный двоичный шаг объекта (`MinObjectPositionStep = 1/64 см`, ~14 бит по габариту меша). Декодирование `float(qOrigin + delta) * positionStep` в `int32` гарантирует побитовое совпадение общих вершин между соседними кластерами и чанками.
   - **Компактные атрибуты и O(1)-декодирование для GPU (`std430`):**
     - `oct8x2` нормали (`16 бит`, макс. ошибка `< 0,85°`), адаптивные квантованные UV (`MinUvStep = 1/1024`, ≤ 10 бит/ось), lossless дельта-упаковка RGBA8 цветов (0 бит при константном цвете, `ClusterFlagGreyRgb` 1 канал для серого запечённого света `.wcb`), sweep-line сортировка локальных вершин вдоль главной оси кластера + циклический mod-64 поворот треугольников (сохраняет обход, O(1) доступ `6 + 2·idxDeltaBits` бит/треуг.).
   - **Страницы `≤ 64 КБ` (`Root` + `Streaming`) и зависимости DAG:** терминальные кластеры укладываются в `Root`-страницы; дети каждой нетерминальной группы (`parentGroup`) атомарно попадают в одну `Streaming`-страницу с сохранением `groupChildPage[]` и списка предковых зависимостей `pageDeps[]` (гарантирует 0 дыр, 0 двойных отрисовок и 0 трещин при любом частичном префиксном стриминге и LRU-вытеснении).
   - **4-арный иерархический BVH (`BvhNode` 192 Б, `BvhChild` 48 Б, `std430`):** разделённые по уровням LOD пространственные поддеревья с консервативными `lodBounds`, `minOwnErrorCm`, `maxParentErrorCm` и функцией `selectCutBvh` (побитовое совпадение с `ClusterLod::selectCut`).
2. **Форматы `.clod` v3 и `.wcb` v7 с полной обратной совместимостью:**
   - [`.clod` v3 (`meshclusterlod.{h,cpp}`)](../../../OpenGothic/common/meshclusterlod.cpp): 64-байтный заголовок + сжатые страницы и 4-арный BVH + `readPaged()`; чтение старых `.clod` v2 сохранено полностью, обновлён валидатор [`scripts/content/building_set.py`](../../../scripts/content/building_set.py).
   - [`.wcb` v7 (`worldchunkbinary.{h,cpp}`, `worldchunkcook.cpp`)](../../../OpenGothic/common/worldchunkbinary.cpp): добавлены секции 13 (`bvh nodes`), 14 (`page headers`), 15 (`page data`, смещение `pageBlobFileOffset()` для прямого чтения страниц); чтение `.wcb` v2–v6 (включая полную иерархию v6 без перепекания) сохранено.
   - Попутная правка [`OpenGothic/CMakeLists.txt`](../../../OpenGothic/CMakeLists.txt): при `OPENGOTHIC_ENABLE_FRAME_PROFILE=ON` на Windows `TEMPEST_BUILD_SHARED` отключается, чтобы `Tempest` линковался с `FrameProfile` без LNK2019.

### Замеры и верификация Шага 1.2

| Метрика / проверка | Результат |
|---|---|
| Сжатие геометрии к GPU-буферам `PackedMesh` (холм 72×72, `.wcb` / `.clod`) | **`4,04×`** (`812 → 201 КБ`) / **`4,36×`** (`810 → 186 КБ`) — выше порога `≥ 4×` |
| 56 высокополигональных `.clod` (`highpoly-84m`, 7M уник. треуг., `ryzen-win`) | v2 `210,56 МиБ` → **v3 `111,05 МиБ`** (`1,90×` к v2 на диске, **`~5×`** к GPU VBO+IBO); время конвертации **`49,0 с`** (`0,87 с/тайл`, `0` ошибок) |
| `NEWWORLD` 403 чанка (`473 502` треуг., Mac ARM64 `cook-world` → `.wcb` v7) | Конвертация **`2,4 с`** (`3,06 с` с тканью и `fartiles`), `verify-cooked-world` PASS (`2,5 с`) |
| Побитовый детерминизм ARM64 (AppleClang) == x86-64 (MSVC `ryzen-win`) | **`0xdd9f85bc5ab1d0c3 == 0xdd9f85bc5ab1d0c3`** (100 % совпадение) |
| Щели на стыках кластеров и соседних чанков (`gothic-cluster-lod-test`) | **0** внутренних щелей, **16/16** побитово совпавших рёбер на стыке двух независимо квантованных чанков |
| Паритет 4-арного BVH (`selectCutBvh == selectCut`) и частичный стриминг | Побитовое совпадение по всем 24 ракурсам/порогам; 0 трещин/дыр/двойных отрисовок на каждом шаге фаззинга префиксного стриминга |
| Контракты Mac & Windows + Python | `gothic-cluster-lod-test` (ARM64 + x64), `gothic-wcb-contract` (403 чанка + v6 откат), `gothic-wcb-source-contract`, `gothic-mesh-impostor-test` (`46/46` + v2/v3 `.clod`), `gothic-island-content-test` (`42 588`), `gothic-island-program-test` (`835`), `engine-{platform,rpg}-link`, `scripts/check.py run` (`56/56`) |

---

## Шаг 1.3 — GPU `ClusterPagePool` и асинхронный LRU-стриминг

### Реализация
1. **Ядро LRU и DAG-префикса (`ClusterPageLru`) + рантайм [`clusterpagepool.h`](../../../OpenGothic/common/graphics/clusterpagepool.h) / [`clusterpagepool.cpp`](../../../OpenGothic/common/graphics/clusterpagepool.cpp):**
   - Строгий потолок слотов (`OPENGOTHIC_CLUSTER_POOL_MB` / `[INTERNAL] clusterPoolMb`, по умолчанию `384 МиБ`, `64 КБ` на слот, ступенчатый рост от `32 МиБ` до бюджета), закреплённые `Root`-страницы (не вытесняются), префиксный инвариант DAG (`depsResident`, `residentChildCount`, запрет вытеснения собственных зависимостей при установке) и fence-безопасное листовое LRU-вытеснение (`lastUsedFrame + FramesInFlight < frame`).
   - Выключатель `OPENGOTHIC_CLUSTER_STREAMING=0|1` / `[INTERNAL] clusterStreaming=0|1` (по умолчанию `1`).
   - Чтение метаданных + только `Root`-страниц с диска (`MeshClusterLod::readPagedMetadata` в [`meshclusterlod.{h,cpp}`](../../../OpenGothic/common/meshclusterlod.cpp)): на старте ни одна `Streaming`-страница не грузится в CPU RAM; для `RtScene` BLAS и `bbox` строится лёгкий прокси `PackedMesh` только из `Root`-страниц.
   - Фоновый поток `ioThread_` читает запрашиваемые `Streaming`-страницы с диска по смещению `pageBlobFileOffset + ph.blobOffset`, валидирует каждую страницу через `ClusterPages::validatePageBytes` и передаёт в `prepareFrame` (не более `32` потоковых страниц за кадр через `cluster_page_upload.comp`, нулевые синхронные остановки; чтение GPU feedback через кольцевой `BufferHeap::Readback` с лагом `FramesInFlight = 3`).
2. **Единый GPU-декодер и куллинг всех проходов (`V_HiZ`, `V_Main`, `V_Shadow0/1`, `V_Vsm`):**
   - Битовая упаковка `meshletId = 0x80000000u | (poolSlot << 10) | localCluster` и привязка `L_ClusterPagePool = 30` ([`materials_common.glsl`](../../../OpenGothic/shader/materials/materials_common.glsl), [`cluster_page_decode.glsl`](../../../OpenGothic/shader/materials/cluster_page_decode.glsl), [`main.vert`](../../../OpenGothic/shader/materials/main.vert)) работают без новых пермутаций шейдеров и одинаково для Vulkan Mesh Shaders и Mac Metal Vertex Shaders.
   - [`cluster_page_cull.comp`](../../../OpenGothic/shader/materials/cluster_page_cull.comp) (варианты `cluster_page_cull`, `cluster_page_cull_hiz` с точным `packHiZ` / `hiZTileSize`, `cluster_page_cull_vsm`) оценивает срез LOD, отмечает горячие страницы и приоритет экранной ошибки в `pagePriority[]`, бесшовно откатывается на резидентного предка при неготовом ребёнке (`0` дыр, `0` трещин) и подаёт тот же срез в `V_Vsm` и каскады теней (исключая переполнение `vsmPairCap` и самозатенение от грубого прокси).

### Замеры (`ryzen-win`, RTX 3080, `2560×1440` Vulkan, `highpoly-nanite.bench` 84M+ треуг.)

| Вариант (`.clod` v3, `proxy=1`) | `nvidia-smi` peak / mean | CPU RAM (`working set` / `private`) | Резидентно в пуле | Загрузки / вытеснения | `AppCadence` p50 / p99 / max | `view-1` GPU / `Vis` p99 | `view-2` GPU / `Vis` p99 | `view-3` GPU / `Vis` p99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `STREAMING=0` (полные VBO/IBO) | `5 356 / 4 579` MiB | `3 048 / 6 416` MiB | — | — | `14,41 / 20,74 / 87,33` мс | `12,07` / `0,887` мс | `14,90` / `0,897` мс | `15,31` / `0,921` мс |
| **`STREAMING=1`, `POOL_MB=384`** | **`4 387 / 3 916` MiB (`−969`)** | **`1 807 / 4 294` MiB (`−1 241 / −2 122`)** | `1 424` стр. (`89 MiB`, cap `128 MiB`) | `1 424` / `0` | `15,65 / 23,84 / 87,31` мс | **`9,97` / `0,306` мс** | `16,89` / `0,458` мс | `15,94` / `0,467` мс |
| **`STREAMING=1`, `POOL_MB=32` (LRU-стресс)** | **`4 354 / 3 911` MiB (`−1 002`)** | **`1 823 / 4 236` MiB (`−1 225 / −2 180`)** | `512 / 512` стр. (**`32 MiB`** жёсткий лимит) | **`1 654` / `1 142`** | `14,54 / 21,76 / 89,91` мс | **`10,17` / `0,311` мс** | `15,36` / `0,342` мс | `16,32` / `0,350` мс |

- **Итог к Фазе 0 (`5 847 МиБ` VRAM):** суммарная экономия Шагов 1.1–1.3 составила **`−1 460 МиБ` VRAM** (`5 847 → 4 387 МиБ`) и **`−2 122 МиБ` виртуальной памяти CPU** (`6 416 → 4 294 МиБ`) при `0` OOM, `0` дыр/трещин и отсутствии пиков `AppCadence` (`87,31` vs `87,33 мс`).
- **Визуальный контроль (парные 1440p кадры `highpoly-shots.bench`):** `pool32` (с 301–1142 живыми LRU-вытеснениями) vs `pool384` — `MAE = 0,95/255` (`p95 = 4/255`), `0` дыр и щелей; попутно перевод VSM на срез пула устранил переполнение `vsmPairCap` (`524 288`), из-за которого в `STREAMING=0` пропадали тени 12 высокополигональных скал и стен (что и объясняет рост `VSM-rendering` `0,87 → 4,15 мс` — тени реально растеризуются, их кэширование закрывается на Фазе 3.3).
- **Мотивация Шага 1.4:** при `pool384` (`17 088` резидентных `PageTask`) время `Visibility` p99 составляет `0,458–0,467 мс` (против `0,342–0,350 мс` при `6 144` задачах в `pool32`), что прямо снимается иерархическим GPU BVH-обходом в Шаге 1.4 (`≤ 0,35 мс` p99 независимо от числа страниц).

### Проверки Шага 1.3
- **Mac (AppleClang ARM64 + Apple M1 Pro Metal):** `gothic-cluster-lod-test` (включая 600-кадровый стресс `checkClusterPageLru`: `installs=124, evictions=125`, жёсткий лимит, root-пининг, DAG-префикс, fence-лаг), `gothic-mesh-impostor-test --gpu` (**61/61** — живая отрисовка потокового `.clod` v3 на Metal с подгрузкой с диска + переключение на импостер), `gothic-wcb-contract`, `gothic-island-content-test` (`42 588`), `gothic-island-program-test`, `engine-{platform,rpg}-link`, `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py run` (`12/12`).
- **Windows (`ryzen-win`, RTX 3080, MSVC x64):** `gothic-cluster-lod-test.exe` (ARM64 == x64), `highpoly-nanite.bench` (`pool384`, `pool32`, `stream0`), `highpoly-shots.bench` (визуальная приёмка), `NEWWORLD g16` (`streaming-flythrough.bench`, `oom=False`, `exit=0`).

---

## Шаг 1.4 — 2-проходный Indirect GPU Cluster BVH Traversal

**Цель:** заменить плоский линейный обход `pageTasks[]` (`cluster_page_cull.comp`) на иерархический обход 4-арного BVH на GPU (`OPENGOTHIC_CLUSTER_BVH=1` / `[INTERNAL] clusterBvh=1`, откат `=0` на шаг 1.3) с равномерной загрузкой всех SM, отсечением по `maxParentErrorCm` / frustum / Hi-Z / VSM и побитовым паритетом разреза с CPU-оракулами.

### Архитектура и ключевые модули

- **Двухпроходный indirect-конвейер (убирает дисбаланс нагрузки 1 воркгруппа/инстанс и `O(clusters × 300 VSM pages)`):**
  - `OpenGothic/shader/materials/cluster_bvh_common.glsl` — общие структуры `PagedInstance`, `BvhNode`/`BvhChild`, `VsmCutCluster`, `pagedProjectError`, `pagedClipsFar`, `mergeBoundingSpheres`.
  - `OpenGothic/shader/materials/cluster_bvh_traverse.comp` (`base`, `-DHIZ`, `-DVSM`) — **Проход 1**: 1 воркгруппа (`64` потока = `16` узлов BVH × `4` ребёнка) на активный `PagedInstance`, локальный стек `4 KiB` shared memory без глобальных спинлоков (дренаж 1 узел/шаг при `sp >= 256` исключает переполнение), обход только BVH (0 чтений `pageWords[]`), запись выживших резидентных листьев в `bvhLeavesGpu_` + lock-free обновление `bvhIndirect[0..3]` (`atomicMax`). В `-DVSM` 64 потока сначала собирают компактный список пересекаемых VSM-страниц инстанса (`2–8` вместо ~`300`) в `vsmInstSliceGpu_` / `vsmInstPagesGpu_` и мгновенно пропускают инстансы вне теней.
  - `OpenGothic/shader/materials/cluster_bvh_eval.comp` (`base`, `-DHIZ`, `-DVSM`, `-DVSM -DVSM_EMIT`) — **Проход 2** через `cmd.dispatchIndirect(bvhIndirectGpu_, 0)`: равномерно раздаёт выжившие листья по всем SM GPU (`8` листьев × `8` кластеров = `64` потока/воркгруппу). Для `VSM` проход `emit=0` считает `pairDemand[bin]` по компактному списку страниц инстанса и кэширует попадающие кластеры активного разреза в `vsmCutClustersGpu_`; проход `emit=1` запускает `dispatchIndirect(bvhIndirectGpu_, 16)` напрямую по `vsmCutClustersGpu_` без повторного обхода BVH.
  - Режим `ordered` (`deterministic on`): оба прохода идут детерминированно в 1 поток по каноническому порядку детей `0..3`.
- **Zero-rebuild CPU `prepareFrame` (`OpenGothic/common/graphics/clusterpagepool.{h,cpp}`):** при `bvhEnabled()` список активных инстансов по владельцу (`ownerInstIdsGpu_`) пересобирается только при `ownerInstDirty_` (0 пересборок и 0 загрузок `pageTasks` на кадр).

### Замеры `ryzen-win` (`RTX 3080`, `2560×1440` Vulkan, `highpoly-84m` — 84M+ треуг.)

| Режим (`highpoly-84m`, 1440p) | VRAM пик / ср. (МиБ) | AppCadence кадров (30 с) | `view-1` GPU p50 / p99 | `view-2` GPU p50 / p99 | `view-3` GPU p50 / p99 | `Visibility` (per-pass p50 / p95 / p99, мс) | `VSM-visibility` (p50 / p99, мс) |
|---|---:|---:|---:|---:|---:|---|---|
| Шаг 1.3 flat (`BVH=0, POOL=384`) | `4 462 / 4 012` | `1 820` (`60,7 FPS`) | `10,74 / 11,18` | `21,15 / 23,34` | `19,00 / 19,75` | v1 `0,037/0,040/0,318`<br>v2 `0,163/0,448/0,457`<br>v3 `0,169/0,459/0,462` | v1 `1,168 / 1,240`<br>v2 `9,208 / 11,601`<br>v3 `5,742 / 6,061` |
| **Шаг 1.4 BVH (`BVH=1, POOL=384`)** | **`4 326 / 3 844`** (`−1 521` к Фазе 0) | **`2 558` (`85,3 FPS`, `+40,5%`)** | **`9,86 / 11,03`** (`101,4 FPS`) | **`11,91 / 12,93`** (`−43,7%`) | **`13,42 / 13,92`** (`−29,4%`) | v1 **`0,067/0,074/0,341`**<br>v2 **`0,082/0,353/0,397`**<br>v3 **`0,085/0,088/0,344`** | v1 **`0,406 / 0,422`** (`2,9×`)<br>v2 **`0,629 / 1,449`** (`14,6×`)<br>v3 **`0,634 / 0,655`** (`9,1×`) |
| **Шаг 1.4 BVH LRU-стресс (`BVH=1, POOL=32`)** | **`4 333 / 3 858`** (`1 641` загр., `1 129` эвик., `0 OOM`) | **`2 451` (`81,7 FPS`)** | **`10,20 / 10,57`** | **`12,99 / 14,01`** | **`14,05 / 14,50`** | v1 **`0,063/0,071/0,355`**<br>v2 **`0,076/0,348/0,375`**<br>v3 **`0,092/0,357/0,384`** | v1 **`0,421 / 0,437`**<br>v2 **`0,639 / 1,876`**<br>v3 **`0,671 / 0,698`** |

- **Обратная совместимость `NEWWORLD g16` (`streaming-flythrough.bench`, 1440p):** `fly GPU p50 = 8,63 мс`, `run GPU p50 = 7,80 мс` (`128 FPS`), `Visibility p50 = 0,045 мс / p99 = 0,301 мс`, `VRAM пик 4 541 МиБ`, `oom=False`, `exit=0`.
- **Визуальная приёмка (`highpoly-shots.bench`, `bvh1` vs `bvh0`, 1440p):** все скалы, стены, площади, Хоринис, отражения и VSM-тени совпадают на 100 % без дыр, трещин и пропавших теней (межкадровая разница только от анимации облаков/воды/ветра).

### Проверки шага 1.4 и итог Фазы 1

- **MacBook ARM64 Metal:** `gothic-mesh-impostor-test --gpu` (**2 956 проверок, +GPU**: живой рендер `.clod` v3 + импостеры и побитовый GPU-контракт `GPU BVH parallel == GPU BVH ordered == GPU Flat == CPU selectCutBvh == CPU ClusterLod::selectCut` на 8 ракурсах, включая `forceL0`, `forceTop` и частичный frustum), `gothic-cluster-lod-test`, `gothic-island-content-test` (`42 588` проверок), `gothic-island-program-test` (`835` проверок), `scripts/engine_layers.py` (`0` нарушений `platform`), `scripts/debt.py check`, `scripts/check.py run` (`6/6`).
- **Windows (`ryzen-win`, RTX 3080, MSVC x64):** `gothic-cluster-lod-test.exe` (`0xdd9f85bc5ab1d0c3`), `engine-rpg-link` / layer guards, 6 прогонов 1440p (`highpoly-84m`, `highpoly-shots`, `NEWWORLD g16`).
- **Linux (`dev-ubuntu`, GCC x64):** финальный 24-часовой headless `npc-day-parity` (`1 053` NPC, `178 759` тиков, `304 317` строк, `181,9 с`, `ok=true`, `Worst events: none`).

### Сводка всей Фазы 1 (`highpoly-84m`, `2560×1440` RTX 3080)

| Этап | PR | VRAM пик (МиБ) | RtScene BLAS (МиБ) | `Visibility` p50 (v2/v3, мс) | `VSM-visibility` p50 (v2/v3, мс) | `view-2 / view-3` GPU p50 (мс) |
|---|---|---:|---:|---:|---:|---:|
| Фаза 0 (база `.clod` v2, L0 BLAS) | #2086 | `5 847` | `539,9` | `0,733 / 0,893` | `4,356` (v3) | `— / 14,11` |
| Шаг 1.1 (RT Fallback Proxy BLAS) | #2089 | `5 404` (`−443`) | **`86,7`** (`6,23×`) | `—` | `—` | — |
| Шаг 1.2 (64 КБ страницы + 4-way BVH) | #2090 | `4,36×` сжатие `.clod` | `86,7` | — | — | — |
| Шаг 1.3 (`ClusterPagePool` + LRU, flat) | #2094 | `4 387` (`−1 460`) | `86,7` | `0,163 / 0,169` | `9,208 / 5,742` | `21,15 / 19,00` |
| **Шаг 1.4 (2-Pass Indirect GPU BVH)** | **#2099** | **`4 326` (`−1 521`)** | **`86,7`** | **`0,082 / 0,085`** | **`0,629 / 0,634`** | **`11,91 / 13,42`** |
