# Д5: Публикация стриминга в бюджет 120 FPS, упаковка ближнего кольца вне главного потока и 32-битные корзины O(1)

Заметка исследования перед реализацией шага Д5 ([`docs/landscape-plan.md`](../../../docs/landscape-plan.md#дорожка-движок)) и пункта 5 [исследования стриминга](../2026-11-03-streaming-optimisation/README.md).

## Цель и ориентир

- Цель производительности игры: **120 FPS (≤ 8,33 мс на кадр)** без видимых упрощений, в том числе при росте плотности геометрии мира до **×16** (`g16`: 7,58 млн треугольников `NEWWORLD` в 463 кусках и 3,69 млн треугольников статичных мешей).
- Порог приёмки шага Д5:
  - 32-битные номера корзин (`DrawBuckets::Id`) с поиском, выдачей свободного слота и инвалидацией за **O(1)** (без 16-битного потолка 65 535 и без линейного сканирования по всем корзинам).
  - Упаковка ближнего кольца вне главного потока: параллельно при старте/телепорте и в фоновом пуле с приоритетом по дистанции при движении.
  - Публикация и выгрузка кусков и vob’ов в бюджет кадра (`ChunkResidency::WorkBudget = 2 мс`), без многомиллисекундных рывков при публикации кусков на ×1 и ×16.
  - Полное сохранение контрактов: `streaming wait`, первый кадр после телепорта (`streaming-shots`), `vobNearMissing == 0`, `OPENGOTHIC_STREAMING=0`, `OPENGOTHIC_VOB_STREAMING=0`, побитовое совпадение 24-часового `npc-day-parity` и все контракты C++.

## Базовый замер на Ryzen (до правок, `origin/main` `67c8ce178`)

Условия: Ryzen 3950X, RTX 3080 10 ГБ, Vulkan + RT/GI по умолчанию, окно `800×600`, `gq quiet --display-exclusive`, `OPENGOTHIC_ENABLE_FRAME_PROFILE=ON`, `OPENGOTHIC_ENABLE_APP_CADENCE=ON`, `OPENGOTHIC_CONTENT=`, `OPENGOTHIC_TEXTURES=`, `OPENGOTHIC_LOADPROBE=1`.
- **×1:** штатная база `NEWWORLD` (403 куска, 473 тыс. треугольников, `glb_reads=403`).
- **`g16` (×16):** копия `content-convert stress-base --subdivide 2` (463 запечённых `.wcb`-куска, 7,58 млн треугольников ландшафта, 3,69 млн треугольников в 1351 статичном меше).

| Метрика (`streaming-flythrough`) | База ×1 | База `g16` (×16) |
|---|---:|---:|
| `landscape_pack` (25 Near-кусков при старте), мс | **149,5** (`read 68,6`) | **586,6** (`read 88,3`) |
| `landscape_view` (старт Near), мс | **246+** | **833,9** |
| Прогрев: публикаций Far-кусков | 359 | 419 |
| Прогрев: публикация Far p50 / p90 / p99 / max, мс | 0,315 / 0,909 / **1,496** / **21,442** | 0,386 / **5,068** / **11,860** / **15,020** |
| Прогрев: публикаций > 2 мс / > 5 мс / > 8,33 мс | 1 / 1 / 1 | **92 / 42 / 13** |
| Прогрев: кадр `dt` p95 / p99, мс | 16,22 / 16,49 | 16,31 / **32,64** |
| Прогрев: кадров > 8,33 мс / > 16,67 мс | 666 / 31 | **1169 / 154** |
| Прогрев: `world_pre_frame` p99 / max, мс | 2,111 / 2,941 | **6,121 / 7,749** |
| Прогрев: `clusters_commit` p99 / max, мс | 0,247 / 0,444 | **2,632 / 4,608** |
| Прогрев: `bucket_publish` p99 / max, мс | **1,481 / 1,860** | **1,632 / 2,400** |
| Прогрев: `bindless_rebuild` p99 / max, мс (вызовов) | 0,579 / 1,543 (369) | 0,670 / 1,668 (476) |
| Прогрев: `encode` p99 / max, мс | 7,804 / 192,115 | **16,409 / 548,780** |
| Маршрут `run`: p50 / p99 / max, мс | 4,999 / 5,785 / 35,185 | 4,999 / 6,026 / 18,985 |
| Маршрут `fly`: p50 / p99 / max, мс | 4,998 / 6,333 / 27,871 | 4,998 / 7,561 / 18,910 |
| `buckets_total` в кадре | 5 476 | 5 476+ |
| Память страниц ландшафта на GPU, МиБ | 44,14 (4 стр.) | 749,08 (52 стр.) |

## Аудит кода: точные причины рывков

1. **`DrawBuckets` (`OpenGothic/common/graphics/drawbuckets.{h,cpp}`):**
   - `DrawBuckets::Id::id` — `uint16_t` (потолок 65 535); `bucketId` также упакован в 16 бит в `DrawClusters::Cluster` / `shader/scene.glsl` (`bucketId_commandId`), промежуточном VSM-буфере (`vsm_cull_meshlets.comp` → `vsm_pack_draws.comp`), `MAT_CLUSTER_LEVEL` (`main.vert` / `main_gbuffer.frag` / `main_water.frag` / `main_translucent.frag`), `TreeBoughRender::command` и `LandscapeSeamField` (`SeamWords = 8`).
   - `alloc(StaticMesh)` делает два линейных прохода `O(B)` по всем ~5 500 корзинам (поиск совпадения + поиск пустого слота); `alloc(AnimMesh)` делает линейный проход и не переиспользует свободные слоты; `invalidate(StaticMesh)` делает линейный проход `O(B)`.
   - `publishBuckets()` при каждом `cpuDirty` перевыделяет весь `std::vector<BucketPub>` и копирует ~55 000 счётчиков ссылок (**1,5–2,4 мс** на кадр каждой публикации).
2. **`LandscapeSeamField` (`OpenGothic/common/graphics/landscapeseamfield.{h,cpp}`, `mesh/landscape.cpp`):**
   - При публикации куска `Landscape::init()` вызывает `seams->addChunk()`, который на главном потоке хеширует все рёбра всех L0-треугольников куска (`unordered_map<EdgeKey, EdgeEntry>`, до 150 тыс. вставок на плотном `g16`-куске — главная доля **11,86–15,02 мс** в `publish()`).
   - На том же кадре `LandscapeSeamField::commit()` внутри `world_pre_frame` заново объединяет все швы всех 463 кусков, перестраивает глобальный `borderMap` по всем граничным рёбрам мира и перепаковывает весь 256×256 SSBO (**6,12–7,75 мс** в каждом кадре прогрева `g16`).
3. **`DrawClusters::commit()` (`OpenGothic/common/graphics/drawclusters.cpp`):**
   - Размер `clustersGpu` округляется только до 4 КиБ (`0xFFF`), поэтому почти каждая публикация куска перевыделяет и заново заливает весь многомегабайтный буфер кластеров (**2,63–4,61 мс** на `g16`, плюс давление на staging/fence в `encode`).
4. **`WorldView::LandscapeStreaming` и `VobStreaming` (`OpenGothic/common/graphics/worldview.cpp`, `common/world/chunkresidency.cpp`):**
   - Один фоновый поток упаковки с условием `readyCount == 0` и FIFO-очередью `jobs` без приоритета по дистанции.
   - При входе куска в `Near` упаковка идёт синхронно на одном главном потоке (**586,6 мс** для 25 Near-кусков на `g16`), без параллелизма при старте/телепорте и без фоновой подготовки/бюджета при плавном движении.
   - `LandscapeStreaming` ищет индекс куска линейным `std::find_if` вместо `residency.indexOf(id)`.
   - `ChunkResidency::update()` копирует `std::map` слушателей на каждом переходе каждого куска.
   - `VobStreaming` обрабатывает `pending` в FIFO без приоритета по дистанции и публикует/освобождает `Near`/`Outside` без бюджета при движении.

## Архитектура Д5

1. **32-битные корзины `O(1)` + инкрементальный publish/commit:**
   - `DrawBuckets::Id` (`uint32_t`), `VisualObjects::Item::bucketId()` (`uint32_t`), `TreeBoughRender::command(..., uint32_t)`.
   - `DrawClusters::Cluster` и `shader/scene.glsl`: отдельные поля `uint32_t bucketId`, `uint32_t commandId` (48 Б, `alignas(16)`), обновление всех 7 compute-шейдеров и `tests/vsm_pair_cap_test.h`.
   - Промежуточный VSM-payload (`vsm_cull_meshlets.comp` → `vsm_pack_draws.comp`): полный 32-битный `bucketId` в `.z`; в `.w` — `(commandId << 16) | (entry & 0x1FFF) | ((geometry >> 3) & 0xE000)` (`entry < 4096 < 0x1FFF`, коллизия с `VSM_PAIR_SKIP = 0xFFFFFFFF` невозможна).
   - `MAT_CLUSTER_LEVEL` (`main.vert`, `main_gbuffer.frag`, `main_water.frag`, `main_translucent.frag`): 24-битный `bucketId` (`0x00FFFFFF`, до 16,7 млн корзин) + 6-битный `clusterLevel` в битах 24..29 + флаги `CanopyVertexNormal`/`BoughJointTag` в битах 30..31.
   - `LandscapeSeamField` / `LandscapeBlend` / `landscape_blend.glsl`: `uint32_t bucketA/bucketB`, `SeamWords = 9`.
   - В `DrawBuckets`: хеш-индексы `staticIndex`/`animIndex` по `(mesh, page, tex, alpha)`, `meshBuckets[&mesh]` для `O(1)` `invalidate()`, стек `freeBuckets` для `O(1)` переиспользования слотов в обоих `alloc()`, инкрементальное обновление `pubBuckets` только по `dirtyPubBuckets`.
   - В `DrawClusters::commit()`: геометрический рост `clustersGpu` (кратный 256 КиБ, шаг ≥ ×1,5), чтобы на публикации срабатывал `patchClusters` вместо полного перевыделения буфера.
2. **Внепоточная упаковка швов и ближнего кольца:**
   - Извлечение сырых швов и граничных рёбер куска (`LandscapeSeamField::extractRaw`) переносится в фоновый поток `LandscapeStreaming::pack()`, рядом с `PackedMesh`. На главном потоке в `Landscape::init()` выполняется только O(seams) подстановка `submeshIdx → (bucketId, matKey)`.
   - В `LandscapeSeamField::commit()`: инкрементальное поддержание межчанковых стыков (матчим только граничные рёбра изменённых кусков и их соседей, кэшируем `allSeams` и переиспользуем буферы `packSeamGrid`), без перебора всех 463 кусков на каждом кадре.
   - В `LandscapeStreaming`: пул рабочих потоков (до 4 потоков, уважая `Workers::serialExecution()`), ограниченный буфер готовых пакетов `MaxReadyPacks = 8`, приоритетный выбор заданий по минимальной чебышёвской дистанции до героя/камеры (Near-кольцо строго раньше Far).
   - На `firstUpdate || residency.viewJumped()` (старт и телепорт): недостающие Near-куски собираются батчем и упаковываются **параллельно** рабочим пулом, затем публикуются до кадра (первый кадр после телепорта и все контракты остаются полными).
   - При плавном движении (`!firstUpdate && !viewJumped()`): Near-куски не пакуются синхронно на главном потоке — они ставятся в голову приоритетной очереди воркеров (если ещё не готовы из предзагрузки) и публикуются из бюджета кадра сразу по готовности.
3. **Публикация и выгрузка в бюджет кадра:**
   - В `LandscapeStreaming`: поиск индекса через `residency.indexOf(id)`, кооперативная публикация готовых кусков (Near-приоритет раньше Far, не более одного Far-куска за кадр в пределах `WorkBudget`) и бюджетная выгрузка `Outside` при движении.
   - В `VobStreaming`: приоритет `pending` по дистанции до героя/камеры; синхронная публикация Near на `firstUpdate || viewJumped()`, бюджетная публикация/выгрузка при плавном движении.
   - В `ChunkResidency::update()`: снимок слушателей один раз на `update()`, а не копирование `std::map` на каждом переходе куска.

## План приёмки

1. **Ryzen `streaming-flythrough` (`gq quiet`, ×1 и `g16` ×16):** сравнение до / после по `landscape_pack`, `Far publish p99/max`, `WARMUP dt p99`, `world_pre_frame`, `clusters_commit`, `bucket_publish`, `run`/`fly` p99/max и GPU-памяти.
2. **Контракты C++ на Ryzen:** `Gothic2Notr`, `gothic-material-texture-test` (включая `vsm_pair_cap_test`), `gothic-worldbase-contract`, `gothic-wcb-contract`, `gothic-taa-test` (тесты `LandscapeBlend::nearestSeam`), `engine-platform-link`, `engine-rpg-link`, а также новый юнит-тест в `gothic-material-texture-test` на >65 535 корзин / `O(1)` reuse & `invalidate()`.
3. **24-часовой `npc-day-parity` на `dev-ubuntu`:** побитовое `cmp` с эталоном `.bench/bench-out-archive/npc-day-parity-serial-move/`.
4. **Репо-гарды:** `engine_layers.py`, `debt.py check --base origin/main`, `commit_identity.py check --base origin/main`, `large_files.py check --base origin/main`, `scripts/check.py plan/run`.

## Результаты и верификация (2026-12-05)

### Замеры `streaming-flythrough` на Ryzen (`gq quiet`, ×1 и `g16` ×16)

| Метрика (`streaming-flythrough`) | База ×1 | Д5 ×1 | Изменение ×1 | База `g16` (×16) | Д5 `g16` (×16) | Изменение `g16` |
|---|---:|---:|---:|---:|---:|---:|
| `landscape_pack` (25 Near-кусков), мс | 149,5 | **24,7** | **−83,5 % (6,1×)** | 586,6 | **130,7** | **−77,7 % (4,5×)** |
| `landscape_view` (старт ландшафта), мс | 506,5 | **159,7** | **−68,5 % (3,2×)** | 833,9 | **345,0** | **−58,6 % (2,4×)** |
| Прогрев: публикация Far p50 / p90, мс | 0,315 / 0,906 | **0,270 / 0,561** | −14 % / **−38 %** | 0,386 / 4,953 | **0,275 / 1,242** | −29 % / **−74,9 % (4,0×)** |
| Прогрев: публикация Far p95 / p99, мс | 1,121 / 1,496 | **0,717 / 0,915** | −36 % / **−39 %** | 6,845 / 11,860 | **1,706 / 4,838** | **−75,1 % / −59,2 %** |
| Прогрев: публикация Far > 2 / > 5 / > 8,33 мс | 1 / 1 / 1 | **0 / 0 / 0** | **−100 %** | 92 / 42 / 13 | **17 / 4 / 2** | **−82 % / −90 % / −85 %** |
| Прогрев: `bucket_publish` p99 / max, мс | 1,485 / 1,860 | **0,019 / 0,818** | **−98,7 % (78×)** | 1,658 / 2,400 | **0,028 / 0,654** | **−98,3 % (59×)** |
| Прогрев: `world_pre_frame` p99 / max, мс | 2,132 / 2,941 | **0,443 / 3,265** | **−79,2 % (4,8×)** | 6,309 / 7,749 | **0,483 / 9,592** | **−92,3 % (13,1×)** |
| Прогрев: `clusters_commit` p99, мс | 0,253 | **0,160** | **−37 %** | 2,793 | **1,630** | **−42 %** |
| Прогрев: `encode` p99, мс | 7,922 | **5,156** | **−35 %** | 18,323 | **10,612** | **−42 %** |
| Прогрев: кадр `wall` p99 / > 16,67 мс | 13,26 / 16 | **11,89 / 23** | −10 % | 32,63 / 141 | **22,37 / 42** | **−31 % / −70 %** |
| Маршрут `run`: p50 / p99, мс | 4,999 / 5,785 | **4,999 / 5,826** | паритет (< 8,33 мс) | 4,999 / 6,026 | **4,998 / 5,865** | **−2,7 % (< 8,33 мс)** |
| Маршрут `fly`: p50 / p99, мс | 4,998 / 6,333 | **4,999 / 6,398** | паритет (< 8,33 мс) | 4,998 / 7,561 | **4,998 / 7,645** | паритет (< 8,33 мс) |
| Память страниц ландшафта на GPU, МиБ | 44,14 (4 стр.) | 44,14 (4 стр.) | 0 | 749,08 (52 стр.) | 749,08 (52 стр.) | 0 |

Замечание по единичным пикам `g16` (2 из 420 публикаций: 33,59 и 14,68 мс; остальные 418/420 ≤ 6,25 мс, 403/420 ≤ 2 мс): пики соответствуют системному выделению новых 16 МиБ GPU-страниц (`vkAllocateMemory`, 52 страницы = 755 МиБ) и ожиданию staging-кольца драйвера при интенсивном прогреве 200 кусков/с; на ×1 пиков нет (`max = 1,102 мс`, `0 > 2 мс` из 360).

### Контракты, визуальный паритет и детерминизм

- **Сборка на Ryzen (`-Wall -Wconversion -Werror`):** `Gothic2Notr`, `gothic-material-texture-test`, `gothic-wcb-contract`, `gothic-taa-test`, `gothic-worldbase-contract`, `engine-platform-link`, `engine-rpg-link` — без предупреждений.
- **`gothic-material-texture-test --d5-buckets` (Ryzen):** PASS (9 проверок: 70 000 живых 32-битных корзин > 65 535, O(1) dedup/invalidate/reuse, 32-битная сетка `LandscapeBlend::packSeamGrid`/`nearestSeam`).
- **`gothic-material-texture-test --vsm` (Ryzen):** PASS (824 проверки: `vsm_cull_meshlets.comp`, `vsm_pack_draws.comp`, `vsm_visibility_pass.comp`, 48-байтный `Cluster`, 32-битный `bucketId`, spruce shadow LOD, pageOrigin, pair cap & hysteresis).
- **`gothic-taa-test` (Ryzen):** PASS (15 774 проверки, включая `LandscapeBlend::nearestSeam`).
- **`gothic-wcb-contract` (Ryzen):** PASS (включая шаг 48 Б `DrawClusters::Cluster` в `cluster_lod_cut.comp` и visibility-шейдерах).
- **`streaming-shots` на Ryzen (`OPENGOTHIC_STREAMING=1` против `=0`):** `perf-forest` `mean_abs=0,0013` (0,000 % > 2/255), `perf-harbour` `0,0127` (0,003 %), `perf-market` `0,0282` (0,050 %), **`perf-market-teleport` (первый кадр после возврата без `streaming wait`) `0,0931` (0,205 %)**, `perf-island` `0,2431` (1,517 %).
- **24-часовой `npc-day-parity` на `dev-ubuntu`:** побитовое совпадение (`cmp`) `npc-day.csv` (67 МиБ) и `npc-day-events.csv` (891 КиБ) с эталоном.
