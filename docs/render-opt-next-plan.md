# План следующих оптимизаций рендера

Статус: план сформирован после завершения Фаз 0–4 Nanite-геометрии (включая PR #2116), 2026-12-07.  
Связанные документы: [план виртуальной геометрии (Nanite)](nanite-geometry-plan.md), [кластерный рендер деревьев (`tree_nanite`)](trees-nanite-plan.md), [графика современного уровня](graphics-plan.md), [отчёт Фазы 2](../reports/engine/2026-12-07-nanite-phase2/README.md), [отчёт Фазы 3](../reports/engine/2026-12-07-nanite-phase3/README.md), [отчёт Фазы 4](../reports/engine/2026-12-07-nanite-phase4/README.md).

---

## Как работает сейчас

После завершения Фаз 0–4 виртуальной геометрии (подробное описание текущей архитектуры и журналы этапов см. в [`nanite-geometry-plan.md`](nanite-geometry-plan.md#как-работает-сейчас), [`trees-nanite-plan.md`](trees-nanite-plan.md#как-работает-сейчас) и отчётах Фаз 2–4) на `main` работают сжатый пул страниц 64 КБ (`ClusterPagePool`), 2-проходный GPU `ClusterBVH`, гибридный SW/HW `VisBuffer` + 2-Pass Hi-Z (`OPENGOTHIC_VISBUFFER=1`), кэш статических страниц VSM солнца (`OPENGOTHIC_VSM_CACHE=1`), микротесселяционный дисплейсмент (`OPENGOTHIC_DISPLACEMENT=0`) и ветровые деревья `.clod` v4 (`OPENGOTHIC_TREE_VISBUFFER=1`) на обоих бэкендах — Vulkan и Apple Silicon Metal.

На текущем основном пути остаются пять измеренных узких мест:

1. **Ландшафт (`T_LANDSCAPE`) идёт мимо `VisBuffer`:** `.wcb` v7 уже содержит 64 КБ страницы и 4-арный BVH (`CookedChunk::toClusterPagesAsset()`), но `VisualObjects::get` и `isVisBufferEligible()` отправляют весь `DrawCommands::Landscape` в штатный `GBuffer` (`1,25–1,80 мс` на `highpoly-84m`), порождая 2×2 quad overdraw и закрывая путь к геометрическому дисплейсменту дорог и брусчатки.
2. **Omni-лампы VSM не кэшируются, а `vsmCacheCopy` копирует все страницы солнца:** `VsmCache` обслуживает только солнечные страницы, проход `VSM-static-dirty` пропускает omni (`casterMask == 1u`), все `pageOmniCount` граней строятся заново каждый кадр в `VSM-dynamic-overlay` (`1,55–1,78 мс` `VSM Total` в городе), а `renderer_vsm.cpp` безусловно очищает `pageData` и копирует все активные солнечные страницы через `vsmCacheCopy`.
3. **Низкая загрузка `vis_disp_hw_raster.mesh` при `max_subdiv = 4`:** меш-шейдер обрабатывает ровно 1 патч (`≤ 15` вершин, `≤ 16` примитивов) на 64-поточную группу, загружая лишь 25 % потоков (`2,67 мс` в `view-1-closeup` при `OPENGOTHIC_DISPLACEMENT=1`), что блокирует включение дисплейсмента по умолчанию.
4. **Единый мегашейдер `vis_resolve.frag`:** полноэкранный проход выполняет ветки POM, дисплейсмента, антитайлинга, окон, проекций, листвы и крон для каждого пикселя экрана (повышенное давление на VGPR/occupancy в нативном 1440p и на близких видах).
5. **Геометрия `AlphaTest` и остальные породы деревьев:** маскированные материалы (`Material::AlphaTest`) отклоняются в `isVisBufferEligible()` и остаются в `GBuffer`; на `.clod` v4 доведена только ель `fir-a.firg` без интеграции с терминальным импостором D6.6 (отсюда `256M` треуг. на дальнем виде `300 м` в `perf-trees.bench`).

---

## Сводный бюджет и ожидаемый эффект

### Базовая линия (по отчётам Фаз 2–4 на RTX 3080 Vulkan)

| Сцена / стенд | Разрешение и режим | Текущий результат (после Фаз 2–4) | Остаточное узкое место | Источник |
|---|---|---|---|---|
| `scripts/bench/highpoly-nanite.bench` (`view-1-closeup` / `view-2-flythrough` / `view-3-dense-city`) | `2560×1440` TAAU | Полный кадр: **9,294 / 12,655 / 13,558 мс**; `GBuffer` (`T_LANDSCAPE` + `AlphaTest`): **0,342 / 1,160 / 1,742 мс**; `VSM Total`: **0,564 / 1,549 / 1,780 мс** (`VSM-static-dirty` `0,050 / 0,190 / 0,049 мс`, `VSM-dynamic-overlay` `0,52–0,61 мс`, `VSM-rendering` `0,67–0,89 мс`) | `T_LANDSCAPE` и `AlphaTest` дают 2×2 overdraw в `GBuffer`; omni-лампы и `vsmCacheCopy` выполняются на каждом кадре | [Фаза 2](../reports/engine/2026-12-07-nanite-phase2/README.md), [Фаза 3](../reports/engine/2026-12-07-nanite-phase3/README.md) |
| `highpoly-nanite` `view-1-closeup` (`4 м`, `OPENGOTHIC_DISPLACEMENT=1`) | `2560×1440` TAAU, `max_subdiv = 4` | **+2,966 мс** на `Disp` (`2,67 мс` `VisBuffer-Disp-HW` + `0,21 мс` `Resolve`) | `1` патч на 64-поточную группу (`16/64` загрузка) в `vis_disp_hw_raster.mesh` | [Фаза 3](../reports/engine/2026-12-07-nanite-phase3/README.md) |
| `scripts/bench/perf-trees.bench` (`view-1..5`, 1 024 `fir-a.firg`, `480 289` треуг.) | `1280×720→1440p` TAAU / натив `1440p` | TAAU: **5,94 / 6,99 / 9,33 / 9,70 / 6,00 мс**; Натив `1440p`: **11,24 / 13,22 / 15,88 / 13,50 / 11,38 мс** | На `view-4` (`300 м`) срез `249 926` треуг./дерево (`256M` треуг.) без импостора; остальные породы не на `.clod` v4; натив `1440p` упирается в мегашейдер `vis_resolve.frag` | [Фаза 4](../reports/engine/2026-12-07-nanite-phase4/README.md) |

### Целевой эффект пяти оптимизаций

| № | Оптимизация | Ожидаемый эффект GPU | Целевые сцены и стенды | Переключатели / откат |
|---:|---|---:|---|---|
| **1** | Перевод ландшафта (`T_LANDSCAPE`) в `VisBuffer` | **−0,6…1,2 мс** (и доступ к дисплейсменту дорог/брусчатки) | Хоринис, `NEWWORLD`, `highpoly-nanite.bench` (`view-2`, `view-3`) | `OPENGOTHIC_LANDSCAPE_VISBUFFER=0\|1` / `[INTERNAL] landscapeVisBuffer` + откат `OPENGOTHIC_VISBUFFER=0` |
| **2** | Кэш статических omni-ламп VSM + пропуск лишнего `vsmCacheCopy` | **−0,6…1,1 мс** в городе | Город (`view-2`, `view-3`), `perf-harbour-night.bench`, `perf-house-night.bench`, `perf-market.bench` | `OPENGOTHIC_VSM_OMNI_CACHE=0\|1` / `OPENGOTHIC_VSM_CACHE=0` |
| **3** | Multi-patch packing в `vis_disp_hw_raster.mesh` (`4×` при `N ≤ 4`) | **−1,5…2,0 мс** (ускорение `VisBuffer-Disp-HW` в `3–4×`, путь к default ON) | `highpoly-nanite.bench` (`view-1-closeup`, `4 м`, `OPENGOTHIC_DISPLACEMENT=1`), VSM-дисплейсмент | `OPENGOTHIC_DISP_MULTIPATCH=0\|1` + `OPENGOTHIC_DISPLACEMENT=0\|1` |
| **4** | Tile-based Material Binning для `vis_resolve` (`8×8` тайлы: empty / light / heavy) | **−0,3…0,6 мс** | Нативный `2560×1440` и близкие виды (`perf-trees.bench`, `highpoly-nanite.bench` `view-1`) | `OPENGOTHIC_VIS_TILE_BINNING=0\|1` |
| **5** | Masked (`AlphaTest`) в `VisBuffer` + остальные породы деревьев на `.clod` v4 с импостерами | **−0,3…0,6 мс** в природе + снятие всплеска **256M треуг.** на `300 м` | Леса и природа `NEWWORLD`, `perf-trees.bench` (`view-4`), `perf-forest.bench`, `perf-meadow.bench` | `OPENGOTHIC_VISBUFFER_ATEST=0\|1` + `OPENGOTHIC_IMPOSTORS=0\|1` + `OPENGOTHIC_TREE_VISBUFFER=0\|1` |

---

## Зависимости и порядок реализации

### Граф зависимостей

```text
  [3. Multi-patch packing в vis_disp_hw_raster.mesh]  (изолирована в дисплейсменте VisBuffer/VSM)
  [2. Кэш статических omni VSM + skip vsmCacheCopy]   (изолирована в VSM / LightGroup)
  [5b. Офлайн-конвертация пород деревьев .clod v4]   (контент и импосторы, параллельно с кодом)

  [1. T_LANDSCAPE -> VisBuffer]
         │
         ├──(расширяет vis_resolve: landscape_blend, grass_ground/track, новые слоты)
         ▼
  [5a. AlphaTest -> VisBuffer]  +  [5c. Интеграция .clod v4 <-> Impostor D6.6]
         │
         ▼
  [4. Tile-based Material Binning для vis_resolve]  (классифицирует итоговую матрицу материалов)
```

### Рекомендуемая очерёдность (этапы 5.1–5.4)

1. **Этап 5.1 (параллельный старт): Оптимизация 3 (Multi-patch packing), Оптимизация 2 (кэш статических omni-ламп VSM + пропуск `vsmCacheCopy`) и офлайн-подготовка Оптимизации 5 (конвертация пород деревьев в `.clod` v4 с атласами импосторов).**
   - *Обоснование:* эти три направления практически не пересекаются по файлам (`vis_disp_*` vs `vsm_*`/`lightgroup.*` vs контент-конвертер `cook-tree-clod` / `impostor_bake.py`), дают наибольший изолированный выигрыш в миллисекундах при `OPENGOTHIC_DISPLACEMENT=1` и в ночном городе с лампами, а паттерн 4-патчевой упаковки сразу переносится в `vsm_disp_raster.vert` (`.mesh`). Удешевление `OPENGOTHIC_DISPLACEMENT=1` также снимает риск регрессии при последующем переносе ландшафта в `VisBuffer`.
2. **Этап 5.2: Оптимизация 1 (`T_LANDSCAPE` в `VisBuffer`).**
   - *Обоснование:* перенос `landscape_blend.glsl`, `grass_layers.glsl` и `grass_ground`/`grass_track` в `vis_resolve.frag` меняет раскладку дескрипторов и добавляет тяжёлые ветки материала. Выполнять tile-binning до завершения этого шага нецелесообразно — классификатор тайлов и тяжёлый вариант `vis_resolve` пришлось бы перепроектировать дважды.
3. **Этап 5.3: Оптимизация 5 (`AlphaTest` в `VisBuffer` + финализация остальных пород деревьев `.clod` v4 с терминальными импостерами D6.6).**
   - *Обоснование:* переводит кусты, папоротники, заборы и маскированную листву из `GBuffer` в `VisBuffer`, замыкая полную номенклатуру материалов для `vis_resolve` (включая `BK_HASHED_ALPHA`, `BK_FOLIAGE`, `BK_CROWN`), а интеграция `.clod` v4 ↔ импостор снимает дальний потолок `256M` треугольников на `300 м`.
4. **Этап 5.4: Оптимизация 4 (`Tile-based Material Binning` для `vis_resolve`).**
   - *Обоснование:* выполняется последней по уже итоговой матрице материалов (включая ландшафтный height-blend, дорожную колею, альфа-тест и ветровой скин деревьев), обеспечивая максимальное снижение VGPR-давления и рост occupancy в `VIS_RESOLVE_LIGHT` на Vulkan и Apple Metal.

---

## 1. Перевод ландшафта (`T_LANDSCAPE`) в `VisBuffer`

### Текущее состояние (проверено в коде)

- **Формат `.wcb` v7 уже подготовлен, но не подключён к `ClusterPagePool`:**
  - `CookedChunk` (`OpenGothic/common/worldchunkbinary.h:346`, `OpenGothic/common/worldchunkbinary.cpp:777`) хранит секции 13–15 (`bvhNodes`, `pageHeaders`, `pageData`, 64 КБ страницы + 4-арный BVH) и метод `CookedChunk::toClusterPagesAsset()`, который сейчас вызывается **только для валидации** в `worldchunkbinary.cpp:716`.
  - `CookedChunkSource` (`OpenGothic/common/worldchunkcookedsource.cpp`) читает `.wcb` ради `mesh.clusterHierarchy` при сборке CPU-мешлетов в `PackedMesh` (`OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp:499-532`) с учётом исключённых треугольников (`clusterTriangleSources`; `chunkTriangleLists` определена в `common/worldchunksruntime.{h,cpp}`).
- **Путь рендера ландшафта сейчас:**
  - `Landscape::init` (`OpenGothic/common/graphics/mesh/landscape.cpp:26-102`) упаковывает `material.landscapeMeta` (`LandscapeBlend::packMeta`) и `material.grass` (`Grass::autoParams`), регистрируя чанк через `visual.get(mesh, material, ..., DrawCommands::Landscape, texturePosition, &sub.texel, levels)`.
  - `VisualObjects::get(const StaticMesh&, ... DrawCommands::Type type ...)` (`OpenGothic/common/graphics/visualobjects.cpp:774-822`) жёстко задаёт `obj.type = DrawCommands::Type::Landscape`, игнорирует `mesh.pagedAsset` и аллоцирует мешлеты через `DrawClusters`.
  - `isVisBufferEligible()` (`OpenGothic/common/graphics/visualobjects.cpp:47-56`) требует `type == DrawCommands::Static && mat.alpha == Material::Solid && !isGhost && deformCount == 0u`. Весь `Landscape` уходит в `DrawCommands` → `GBuffer` (`main_lnd_{g,orm}*` из `main.vert` + `main_gbuffer.frag` с `-DFLAT_NORMAL`, `T_LANDSCAPE`), а также в `WorldView::drawHiZ` (`renderer.cpp:913`) и VSM через `DrawClusters`.
  - `Renderer::recordFrame` (`OpenGothic/common/graphics/renderer.cpp:880-886`) включает `visActive` только при `((DrawCommands::hiddenTypes >> DrawCommands::Static) & 1u) == 0u && wview.hasPagedVisBufferInstances()`. При захвате `captureLandscapeDepth` (`hiddenTypes = ~(1u << DrawCommands::Landscape)`) тип `Static` скрыт, и весь `VisBuffer` отключается.
  - В шейдерах `VisBuffer` (`cluster_page_decode.glsl`, `vis_hw_raster.vert`, `vis_sw_raster.comp`, `vis_resolve.frag`) уже частично поддержан `instanceId == 0xFFFFFFFFu` (мировые координаты без матрицы экземпляра, нулевой `motion` при `!hasInst`).
  - `LandscapeFarTiles` (`OpenGothic/common/graphics/landscapefartiles.h`, `fartiles.wft`) управляет 4×4 дальними плитками ландшафта за порогом `enterDetailCm = 192 м` / `exitDetailCm = 256 м` через `Landscape` и `PackedMesh` без `.wcb` BVH.
- **Пробелы в `vis_resolve.frag` и конфликт дескрипторных слотов:**
  - В `vis_resolve.frag` отсутствуют `landscape_blend.glsl` (`applyLandscapeBlend`, `applyLandscapeBlendAfterGrass`, `LS_GROUND`/`PATH`/`ROCK`/`ROCK_STRIP`/`ROCK_STRIP_BOTH`, буфер `LandscapeSeamBuf` на `L_LandscapeSeam = 27`), `grass/grass_layers.glsl` (`grassOwnLayers`, `grassOwnGround`, `GRASS_PAINT_PROBE`, см. `main_gbuffer.frag:488-498, 558-569`), `grass/grass_border.glsl:9` (`L_GrassBorder = 26`), `grass/grass_track.glsl` и `grass/grass_ground.glsl` (`BK_GROUND | BK_VERGE | BK_TRACK`, `BK_GRASS`).
  - В `OpenGothic/shader/materials/materials_common.glsl:51-65` слоты `16..18` заняты (`L_Orm = 16`, `L_FogLut = 17`, `L_FogLutMs = 18`), слот `27` разделяется между `L_TreePoses` (`T_OBJ`) и `L_LandscapeSeam` (`T_LANDSCAPE`), а слот `26` — между `L_EnvField` (`WATER`/`FORWARD`) и `L_GrassBorder` (`GBUFFER`). В то же время `VisBuffer::resolve()` (`OpenGothic/common/graphics/visbuffer.cpp:623-676`) использует компактную раскладку `0..15` (`L_TreePoses` на слоте `15`, а `L_Orm` / `L_FogLut` не используются).

### Технический дизайн изменений

1. **Подключение `.wcb` v7 к `ClusterPagePool` и обработка исключённых треугольников:**
   - Передавать `ClusterPages::Asset` из `CookedChunk::toClusterPagesAsset()` в `PackedMesh` / `Landscape` для чанков без вырезанных треугольников (`excluded` пуст) либо с перестройкой/потриангулярной битовой маской исключения, если чанк модифицирован водой или правками мира.
   - Прокинуть `pagedAsset` в `VisualObjects::get(Landscape)` и регистрировать чанки в `ClusterPagePool` с `instanceId = 0xFFFFFFFFu` и типом категории `Landscape`. Сохранить fallback на `DrawCommands::Landscape` для GLB-чанков без `.wcb` v7, нестандартных модифицированных чанков и `LandscapeFarTiles` (пока для `fartiles.wft` не появятся собственные страницы/BVH).
2. **Жизненный цикл `drawHiZ`, VSM и `hiddenTypes`:**
   - Добавить в `GpuInstance` (или в `Bucket` / push-константу маски видимости) признак категории `Static` vs `Landscape` для `cluster_bvh_traverse.comp` и `cluster_bvh_eval.comp`.
   - Обновить условие `visActive` в `Renderer::recordFrame`: проход должен быть активен, если включён хотя бы один из слоёв (`Static` или `Landscape`), а скрытие слоя через `DrawCommands::hiddenTypes` (включая `captureLandscapeDepth`) должно фильтровать только соответствующую категорию при обходе BVH.
   - Обеспечить участие перенесённого из `DrawClusters` ландшафта в `WorldView::drawHiZ` (`renderer.cpp:913`, через порядок с 2-Pass Hi-Z `VisBuffer` или ранний BVH-HiZ проход) и в теневом кастинге VSM (`V_Vsm` в `cluster_bvh_eval.comp`, включая `VsmCache` `StaticDirty`/`DynamicOverlay`).
3. **Портирование материала ландшафта и разводка биндингов в `vis_resolve.frag`:**
   - Явно отличать пиксели ландшафта (`instanceId == 0xFFFFFFFFu` или бит `Bucket::flags`) для активации `FLAT_NORMAL` (`isFlat()`), `encodeHintBits()`, нулевых `outMotion = vec2(0)` при `!hasInst`, а также вызова `applyLandscapeBlend`, `grassOwnLayers` / `grassOwnGround` (`GRASS_PAINT_PROBE`) и `grassGround` (`applyLandscapeBlendAfterGrass`).
   - Подключить `landscape_blend.glsl`, `grass/grass_layers.glsl`, `grass/grass_ground.glsl` и `grass/grass_track.glsl` с передачей аналитических барицентрических производных `dpdx/dpdy`, `duvdx/duvdy` вместо `dFdx/dFdy`.
   - Развести конфликт слотов `26` и `27` безопасно для обоих потребителей (`main_gbuffer.frag` и `vis_resolve.frag`): добавить `#ifndef L_LandscapeSeam` / `#ifndef L_GrassBorder` в `landscape_blend.glsl:29` и `grass_border.glsl:9` и переопределить их в `vis_resolve.frag` на свободные слоты компактной раскладки `VisBuffer::resolve()` (например `16` и `17`, не занятые в `vis_resolve.frag`), либо выделить непересекающиеся слоты во всей таблице `materials_common.glsl` + `drawcommands.{h,cpp}` + `visbuffer.cpp`.
   - Зафиксировать границу для `BK2_STREAM_BED` (`isStreamBed`): на первом шаге оставлять такие бакеты на штатном пути `GBuffer` через `isVisBufferEligible`, либо отдельно портировать `applyStreamBedFlow` в `vis_resolve.frag`.
4. **Бюджет пула страниц (`OPENGOTHIC_CLUSTER_POOL_MB=384`):**
   - При активном стриминге Near/Far чанков `NEWWORLD` учесть рост числа резидентных root-страниц ландшафта и их долю в общем лимите пула, бюджете `TextureBudget` (`OpenGothic/common/texturebudget.{h,cpp}`) и `ChunkResidency` (`VisualObjects::setTextureResidency`).

### Особенности Vulkan и Apple Metal

- **Vulkan:** использует `visBuf64` (`uint64_t` SSBO с `atomicMax`), `hiz_pot_vis64` и 2-Pass ретест `vis_hiz_retest.comp` (`OPENGOTHIC_VISBUFFER_HIZ=1`). Крупные треугольники ландшафта вблизи камеры пойдут в HW Mesh Shader (`vis_hw_raster.mesh`), а мелкие и далёкие чанки — в SW-растеризатор (`vis_sw_raster.comp`) без штрафа 2×2 квадов и с усилением 2-Pass Hi-Z.
- **Apple Metal (`!use64`):** использует `visIdTex_` (`visbuffer.h:92`, `R32U` color attachment) + `Depth32F` для HW и 2-проходный `vis_sw_raster.comp` (`VISBUF_32_DEPTH` → `visDepth32_` и `VISBUF_32_ID` → `visSwId32_`) + `hiz_pot_vis32`. На обоих бэкендах `vis_resolve.frag` исполняется по одной схеме (`VISBUF_ATT` + `gl_FragDepth = resolvedDepth` на Metal); при добавлении `LandscapeSeamBuf` и `GrassBorderBuf` требуется проверить лимит числа buffer/texture аргументов fragment-стадии на Metal (лимит `31` слот в MSL).

### Затрагиваемые файлы и символы

- `OpenGothic/common/worldchunkbinary.{h,cpp}` (`CookedChunk::toClusterPagesAsset`), `worldchunkcookedsource.{h,cpp}`
- `OpenGothic/common/graphics/mesh/landscape.{h,cpp}`, `landscapefartiles.{h,cpp}`
- `OpenGothic/common/graphics/visualobjects.cpp` (`isVisBufferEligible`, `VisualObjects::get`), `clusterpagepool.{h,cpp}`, `visbuffer.{h,cpp}`, `drawcommands.{h,cpp}`, `renderer.cpp` (`visActive`, `drawHiZ`), `OpenGothic/common/texturebudget.cpp`
- `OpenGothic/shader/materials/cluster_bvh_{traverse,eval}.comp`, `vis_resolve.frag`, `materials_common.glsl`, `landscape_blend.glsl`, `OpenGothic/shader/grass/{grass_layers,grass_border,grass_track,grass_ground}.glsl`

### Критерии и сценарии проверки

- **Стенды:** `scripts/bench/highpoly-nanite.bench` (`view-2-flythrough`, `view-3-dense-city`) и `NEWWORLD ×1` / `g16` (`streaming-flythrough`); целевой выигрыш **−0,6…1,2 мс** суммарно за счёт разгрузки `GBuffer` и лучшего Hi-Z-отсечения.
- **Паритет и контракты:** парное сравнение `OPENGOTHIC_LANDSCAPE_VISBUFFER=1` vs `0` (`MAE ≤ 0,5/255`), проверка отсутствия швов на стыках чанков 64 м, корректность `captureLandscapeDepth`, границ дороги/травы и `BK2_STREAM_BED`; `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu`, `gothic-fartiles-contract`, 24ч `npc-day-parity` (побитовое совпадение симуляции).

---

## 2. Кэш статических omni-ламп VSM и пропуск лишнего `vsmCacheCopy`

### Текущее состояние (проверено в коде)

- **Кэш VSM (`VsmCache`, `OpenGothic/common/graphics/vsmcache.h`, `OpenGothic/common/graphics/renderer_vsm.cpp:239-337`):**
  - `VsmCache` хранит `staticPageData` (`8192×8192`, `MaxPhysicalPages = 4096`, `TableDim = 32`, `TableMips = 16`, `DispMaxMip = 2u`), `cacheTags` (`32×32×16` `ivec4`), `cacheAlloc`, `cacheDraw`, `dirtyVsm`, `dirtySlots`, `copyPairs`.
  - В `vsm_cache_sync.comp:39-41` (`if(pageD == 0u || (pageD & 0xFFFEu) != 0u) return;` — `vsm_alloc_pages.comp:41` пишет `(pageId << 16u) | prime`, а omni-страницы лежат в `pageTblOmni[]`) кэшируются только `1×1` солнечные страницы.
  - В `vsm_visibility_pass.comp:415-416` (`if(push.casterMask == 1u) return;`) и `cluster_bvh_eval.comp:280, 485` (`skipOmni = (casterMask == 1u)`) при `casterMask == 1u` (`VSM-static-dirty`) omni-страницы целиком пропускаются. Все `pageOmniCount` активных граней ламп строятся заново на каждом кадре в проходе `VSM-dynamic-overlay` (`casterMask == 2u`, `renderer_vsm.cpp:315, 327-335`).
- **Отслеживание движения и мерцания в `LightGroup` (`OpenGothic/common/graphics/lightgroup.{h,cpp}`):**
  - `LightGroup` уже разделяет мутации цвета/мерцания (`setColor`, вызывает только `markAsDurty(id)`) и пространственные изменения (`setPosition`, `setEnabled`, `setRange`), которые вызывают `noteSpatialChangeLocked(id)` (`lightgroup.cpp:462-482`). Городские факелы и костры мерцают цветом, не меняя позицию и `maxRange`.
- **Лишний `vsmCacheCopy` и полная очистка `pageData` (`renderer_vsm.cpp:315-326`, `vsm_cache_sync.comp:86-90`, `vsm_cache_copy.frag`):**
  - На каждом кадре `renderer_vsm.cpp:321` безусловно очищает весь `pageData` (`8192×8192` D16) в `0.f` (`cmd.setFramebuffer({}, {pageData, 0.f, Tempest::Preserve})`), а `vsm_cache_sync.comp` добавляет в `copyPairs[]` каждую активную солнечную страницу из кэша (`cacheDraw[5]` = `vsmCacheCopy` instanceCount) — даже для чистых страниц без единого динамического объекта.
  - Текущие потребители `vsm.pageData` (`vsmPageAtlas`): `lighting/direct_light.frag` (`direct_light_vsm*`, `shaders.cpp:620`, `renderer_lighting.cpp:48-52`; тогда как `vsm_direct_light.frag` компилируется лишь как отладочный `vsm_dbg.frag`, `OpenGothic/shader/CMakeLists.txt:733`), `lighting/light.frag`, `lighting/light_vol.frag` (`renderer_sky.cpp:371`), `virtual_shadow/vsm_fog_shadow.comp` (`renderer_sky.cpp:518`), `sky/fog.frag:57`, `water/waterfall_mist.frag:20`, `water/waterfall_particles.frag:32`, `hair/hair_oit.frag:37`, `materials/main_water.frag` / `main_translucent.frag` (`drawcommands.cpp:284`) и `pfxbucket.cpp:1298`.

### Технический дизайн изменений

1. **Кэш статических граней omni-ламп (`VsmOmniCache`):**
   - Добавить в `LightGroup` счётчик пространственной ревизии на лампу (`spatialEpoch` / `staticShadowRev`), который инкрементируется в `noteSpatialChangeLocked` при изменении позиции, радиуса или активности, но **не** при `setColor`.
   - Ввести в `VsmCache` кэш-таблицу omni-граней `MaxLights × 6` с тегом `(spatialEpoch, worldStaticRev, faceSize, staticSlot)` и физическим аллокатором прямоугольных блоков (`1×1`, `1×2`, `2×2`, `1×4`, `4×4` по схеме `vsm_alloc_pages.comp:183-187`) в общем `staticPageData` (через buddy/ladder-аллокатор) или в выделенном статическом omni-атласе.
   - В `vsm_cache_sync.comp` (или выделенном `vsm_omni_cache_sync.comp`) проверять `pageTblOmni[lightId * 6 + face]`: при попадании в кэш грань не попадает в `StaticDirty`, а при промахе или смене `faceSize` / `spatialEpoch` / `worldStaticRev` ставится в `dirtyVsm` (`casterMask == 1u`).
   - Разрешить `runClusterOmni` в `vsm_visibility_pass.comp` и `cluster_bvh_eval.comp` при `casterMask == 1u` (`StaticDirty`, только статические кластеры `!isDynamicCluster` и только по граням из `dirtyVsm`), а в `VSM-dynamic-overlay` (`casterMask == 2u`) проверять в omni-цикле только динамические кластеры (`isDynamicCluster`), передавая флаг наличия динамического оверлея на грань.
2. **Устранение лишнего `vsmCacheCopy` и точечная очистка `pageData`:**
   - Поскольку `wview.visibilityVsm(..., VsmPassMode::DynamicOverlay)` в `renderer_vsm.cpp:315` **уже выполняется до `vsmCacheCopy`** (`lines 321-325`), перестановка фаз кадра не требуется. Допустимы два варианта реализации (выбор фиксируется по замеру памяти и сложности правки потребителей):
     - **Вариант А (прямое чтение `staticPageData` для чистых страниц):** помечать в `pageTbl` / `pageTblOmni` битом `VSM_PAGE_STATIC_BIT` все чистые страницы без динамических кастеров (`hasDynamicOverlay == 0`). Чистым страницам не выделяется слот в `pageData` и не формируется `copyPairs[]`; `pageData` очищается точечно только для динамических слотов (через `vsm_cache_clear`), а `vsmCacheCopy` копирует лишь страницы с `hasDynamicOverlay == 1`. Требует добавить чтение `staticPageData` по биту `VSM_PAGE_STATIC_BIT` во всех потребителей `vsm.pageData`, но экономит и копирования, и слоты `pageData`.
     - **Вариант Б (условный `vsmCacheCopy` в едином `pageData`):** `DynamicOverlay` выставляет `hasDynamicOverlay`, а `vsm_cache_copy` копирует только задетые страницы (вместе с точечной очисткой динамических слотов через `vsm_cache_clear` вместо полного `Clear 0.f`, если слот сохранил статическое содержимое). Не затрагивает 10+ шейдеров-потребителей, но расходует слоты `pageData` под активные страницы.

### Особенности Vulkan и Apple Metal

- **Vulkan:** `vsm_cache_clear` / `vsm_cache_copy` выполняются как быстрые фрагментные проходы в `pageData` / `staticPageData`; в `light.frag` по умолчанию работает PCSS (`omniShadowTaa`), читающий `pageTblOmni` и `omniGatherFace`.
- **Apple Metal (TBDR):** безусловный `cmd.setFramebuffer({}, {pageData, 0.f, Tempest::Preserve})` по цели `8192×8192` D16 особенно дорог на плиточной памяти TBDR (лишние store/load циклы), поэтому отказ от слепой полной очистки `pageData` и пропуск лишних `vsmCacheCopy` на Metal дают двойной выигрыш. При обновлении `vsm_list_pages.comp` / `vsm_alloc_pages.comp` необходимо избегать лишних `barrier()` в shared memory (в `vsm_list_pages.comp:63` уже зафиксировано `//NOTE: very slow on mac`). На Metal в `light.frag` используется `VSM_LAMP_HARD` (`vsmLampSoft=0`), но адресация `pageTblOmni` идентична Vulkan — логика кэша едина.

### Затрагиваемые файлы и символы

- `OpenGothic/common/graphics/vsmcache.h`, `renderer_vsm.cpp`, `renderer.h`, `lightgroup.{h,cpp}` (`noteSpatialChangeLocked`)
- `OpenGothic/shader/virtual_shadow/{vsm_common.glsl,vsm_cache_sync.comp,vsm_cache_copy.vert,vsm_cache_copy.frag,vsm_list_pages.comp,vsm_alloc_pages.comp,vsm_visibility_pass.comp,vsm_cull_meshlets.comp}`
- `OpenGothic/shader/materials/cluster_bvh_eval.comp`
- При выборе Варианта А также: `vsm_sun_shadow.glsl`, `direct_light.frag`, `light.frag`, `light_vol.frag`, `vsm_fog_shadow.comp`, `fog.frag`, `waterfall_{mist,particles}.frag`, `hair_oit.frag`, `main_{water,translucent}.frag`, `renderer_{lighting,sky}.cpp`, `drawcommands.cpp`, `pfxbucket.cpp`

### Критерии и сценарии проверки

- **Стенды:** `scripts/bench/highpoly-nanite.bench` (`view-2`, `view-3`), `scripts/bench/perf-harbour-night.bench`, `scripts/bench/perf-house-night.bench`, `scripts/bench/perf-market.bench` с `OPENGOTHIC_VSM_STATS=1`; целевой выигрыш **−0,6…1,1 мс** в городе.
- **Корректность и контракты:** обязательная проверка мерцающих факелов/костров (100 % cache hit без перерисовки статики), прохождения движущегося NPC/героя в радиусе лампы (мгновенный переход грани в `DynamicOverlay` без остаточных теней или мерцания), смены `faceSize` при приближении камеры и ресайзе/сбросе кэша; `gothic-vsm-grid-test`, `gothic-mesh-impostor-test --gpu` (`vsmCacheMae == 0`).

---

## 3. Multi-patch packing в `vis_disp_hw_raster.mesh`

### Текущее состояние (проверено в коде)

- `OpenGothic/shader/materials/vis_disp_hw_raster.vert` (`lines 1–309`) компилируется дуально как `-S vert` и `-S mesh` (`OpenGothic/shader/CMakeLists.txt`). В `.mesh`-варианте задано `layout(local_size_x = 64) in;` и `layout(triangles, max_vertices = 64, max_primitives = 64) out;`, при этом один workgroup обрабатывает ровно один патч (`hwIdx = gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x`).
- `OpenGothic/shader/materials/vis_disp_split.comp` (`lines 1–282`):
  - Для кластеров с `sMaxN <= 1u` использует быстрый путь `DISP_PATCH_WHOLE_CLUSTER`.
  - Для `sMaxN > 1u` пишет каждый видимый базовый треугольник в `visDispPatches[]` в виде `uvec2(visClusterIdx, primId | ((e01 - 1) << 6) | ((e12 - 1) << 9) | ((e20 - 1) << 12))`, где `e01, e12, e20` ∈ `[1..8]`, `N = max(e01, e12, e20)`.
  - `visDispIndirect_` (`visbuffer.cpp:210-218, 300-320`) содержит одну команду `VkDrawMeshTasksIndirectCommandEXT` (`[4..7]`), а `vis_disp_hw_raster.vert:208` читает `gl_NumWorkGroups.x`.
- При рабочем пресете `max_subdiv = 4` (`N ≤ 4`):
  - вершин в патче: `(4 + 1) * (4 + 2) / 2 = 15`;
  - микротреугольников в патче: `4 * 4 = 16`.
  - В итоге из 64 потоков (и бюджета 64/64 на выходе меш-шейдера) работают только **16 потоков (25 %)**, а число workgroup завышено в **4×** (`2,67 мс` на `highpoly-84m` `view-1-closeup`).
- Аналогичный паттерн используется в теневом дисплейсменте VSM: `OpenGothic/shader/virtual_shadow/vsm_disp_split.comp` и `vsm_disp_raster.vert` (`.mesh`, `local_size_x = 64`, `max_vertices = 64, max_primitives = 64`).

### Технический дизайн изменений

1. **Биннинг патчей по очередям в `vis_disp_split.comp`:**
   - Разделить поток `visDispPatches` на три очереди/диапазона (или две уплотнённые + whole-cluster):
     - **Очередь A (`N ≤ 1`):** `DISP_PATCH_WHOLE_CLUSTER` (целый кластер, 1 на workgroup, без изменений);
     - **Очередь B (`2 ≤ N ≤ 4`):** **Multi-patch 4×** — до 4 патчей на 1 workgroup (`4 × 15 = 60 ≤ 64` вершин, `4 × 16 = 64 ≤ 64` примитивов);
     - **Очередь C (`5 ≤ N ≤ 8`):** `Single-patch` — 1 патч на workgroup (`≤ 45` вершин, `≤ 64` примитивов).
   - Формировать уплотнённый буфер индексов/групп для очереди B в `vis_disp_split.comp` с косвенными аргументами `ceil(cntN4 / 4)` workgroups (учитывая хвост `1..3` патча в последней группе через проверку границы или sentinel `0xFFFFFFFFu`). Расширить `visDispIndirect_` под раздельные indirect-команды и запускать соответствующие `drawIndirect` в `VisBuffer::rasterizeHw` (`visbuffer.cpp`).
2. **Упакованный меш-шейдер (`vis_disp_hw_raster.mesh`):**
   - В multi-patch варианте (`N ≤ 4`) разбить 64 потока workgroup на 4 подгруппы по 16 потоков: `subPatch = lane >> 4u` (`0..3`), `subLane = lane & 15u` (`0..15`).
   - Выделить `shared`-массивы на 4 базовых треугольника (позиции, нормали, гладкие нормали смещения, UV, параметры материала `Displacement`, `patchIdx`, рёберные факторы `e01/e12/e20`). Каждый подпатч декодирует свой базовый треугольник, после чего `SetMeshOutputsEXT(totalVerts, totalPrims)` эмитирует суммарно до `60` вершин и `64` примитивов.
   - `vis_disp_hw_raster.mesh` делит фрагментный шейдер с `vis_hw_raster*.frag` (`shaders.cpp:1042`, `vis_hw_raster.frag:15`), принимающим единственный `perprimitiveEXT flat in uint visClusterAndPrim` (`VIS_ID_DISPLACED_BIT | ((patchIdx + 1u) << 7u) | localMicroId`). Каждый подпатч `subPatch` обязан записывать в `visClusterAndPrim` **собственный `patchIdx`** и локальный `localMicroId` в `[0..15]`, чтобы `vis_resolve.frag` декодировал правильный исходный патч.
   - **Инвариант водонепроницаемости:** формула сшивки рёбер (`vis_displacement.glsl`, каноническое упорядочивание `dispLessPos`) внутри подгруппы `subPatch` должна оставаться побитово тождественной single-patch пути.
3. **Симметричный перенос на VSM:**
   - Применить ту же 4-патчевую упаковку (`N ≤ 4`) в `vsm_disp_split.comp` и `vsm_disp_raster.vert` (`.mesh`).

### Особенности Vulkan и Apple Metal

- **Vulkan:** использует `vkCmdDrawMeshTasksIndirectEXT` с 2D-сеткой `(gx, gy)` из `visDispIndirect_`; при `max_subdiv = 4` число меш-групп падает в `4×`, а загрузка подгрупп (32 потока на NVIDIA) вырастает с 50 % (или 25 % на 64-волновых GPU) до 100 %.
- **Apple Metal (`Opts::doMeshShading = true`):** в `OpenGothic/lib/Tempest/Engine/gapi/metal/mtdevice.mm:576-583` и `mtpipeline.cpp:176-206` устройства Apple7+ (`M1` и новее) уже компилируют `vis_disp_hw_raster.mesh` в MSL `[[mesh]]` через `MTL::MeshRenderPipelineDescriptor` (`MaxTotalThreadsPerMeshThreadgroup = 64`). На Apple Silicon ширина SIMD равна **32** (`64` потока = 2 SIMD-группы), поэтому 4 патча по 16 потоков укладываются ровно по 2 патча на SIMD-группу без перекрёстной дивергенции при расчёте вершин; при этом `barrier()` перед `SetMeshOutputsEXT` остаётся обязательным, а `threadgroup`-память на 4 базовых треугольника (`< 2 КиБ`) свободно помещается в лимит `32 КиБ`. Непрямой запуск в `OpenGothic/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp` должен корректно обрабатывать 0-е и малые indirect-счётчики при раздельных командах `visDispIndirect_`. Вертексный (`vis_disp_hw_raster.vert` `-S vert`) и compute SW (`vis_disp_sw_raster.comp`) fallback-пути остаются без изменений.

### Затрагиваемые файлы и символы

- `OpenGothic/common/graphics/visbuffer.{h,cpp}` (`VisBuffer::rasterizeHw`, `visDispIndirect_`), `shaders.{h,cpp}`, `OpenGothic/shader/CMakeLists.txt`
- `OpenGothic/shader/materials/{vis_disp_split.comp,vis_disp_hw_raster.vert,vis_displacement.glsl}`
- `OpenGothic/shader/virtual_shadow/{vsm_disp_split.comp,vsm_disp_raster.vert}`
- `OpenGothic/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp` (проверка indirect mesh dispatch при нескольких очередях)

### Критерии и сценарии проверки

- **Стенды:** `scripts/bench/highpoly-nanite.bench` (`view-1-closeup` на `4 м` с `OPENGOTHIC_DISPLACEMENT=1`, `max_subdiv = 4`); целевой выигрыш **−1,5…2,0 мс** (`VisBuffer-Disp-HW` с `2,67 мс` до `~0,7–0,9 мс`, суммарная доплата `Disp` в границах включения по умолчанию).
- **Инвариантность и контракты:** побитовый или `MAE ≤ 0,001/255` паритет между `OPENGOTHIC_DISP_MULTIPATCH=1` и `=0` на `view-1-closeup` и на VSM-тенях дисплейсмента, `0` дыр на стыках патчей (`sweepMaxHoles == 0`), хвост группы из 1/2/3 патчей без мусорных треугольников; `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu` (проверка на Apple Metal).

---

## 4. Tile-based Material Binning для `vis_resolve`

### Текущее состояние (проверено в коде)

- `VisBuffer::resolve()` (`OpenGothic/common/graphics/visbuffer.cpp:623-676`) выполняет один полноэкранный проход `cmd.draw(nullptr, 0, 3)` единым фрагментным шейдером `vis_resolve.frag` (`819` строк).
- В этом одном модуле скомпилированы все ветки материалов: `vis_tree_deform.glsl`, `lighting/crown_light.glsl` (`BK_CROWN`), `vis_displacement.glsl` + height-градиенты нормали, `material_projection.glsl` (`visProjectionPlanes`), `parallax.glsl` (6–20 шагов raymarch POM), hex-антитайлинг (`antitileCell`/`Slope`/`Orm`), `window_glow.glsl` (`BK_WINDOW`), `hearth_fire.glsl` (`emberBreath`), `specular_aa.glsl` (`VF_SPECULAR_AA`), `BK_FOLIAGE`, `BK_SSS` (`BK2_SHEEN` в `drawbuckets.h:141` сейчас исключается через `sheen > 0` в `isVisBufferEligible` и в `vis_resolve.frag` не исполняется). После Оптимизации 1 туда добавятся `landscape_blend.glsl` и `grass_ground`/`grass_track`, а после Оптимизации 5 — ветки `AlphaTest` / `BK_HASHED_ALPHA`.
- Единый мегашейдер вынуждает драйвер резервировать VGPR под самый тяжёлый путь для каждого пикселя (в `view-1-closeup` `Resolve` уже занимает `~0,85 мс` с учётом дисплейсмента), хотя значительная часть тайлов либо пуста (небо/вода — `discard` на строке `818`), либо содержит только простой `albedo + normal + ORM + SpecularAA`.
- **Критическая деталь `vis_resolve.frag:803-811`:** хотя текстуры сэмплируются через аналитические производные `textureGrad`, функция `specularAaRoughness` в uniform control flow вызывает **`dFdx(shadedNormal)`, `dFdy(shadedNormal)`, `dFdx(clusterTag)`, `dFdy(clusterTag)`** по аппаратному 2×2 пиксельному кваду.

### Технический дизайн изменений

1. **Проход 1 — Compute-классификация `8×8` тайлов (`vis_tile_classify.comp`):**
   - Размер рабочей группы `8×8` (`64` потока на тайл; в `2560×1440` это `320×180 = 57 600` тайлов).
   - Каждый поток читает победителя своего пикселя: на Vulkan из `visBuf64_` (`VISBUF_64`), на Apple Metal (`VISBUF_ATT`, `visbuffer.cpp:498-574`, `vis_resolve.frag:281-294`) — из `visIdTex_` (`R32U`) и при активном `swActive32` из `visDepth32_` + `visSwId32_`, сопоставляя `visPayload[]`, `bucket[]` и `visDispPatches[]` для определения флагов материала.
   - Через `shared uint sTileMask` (`atomicOr`) тайл классифицируется на три корзины:
     - **`TILE_EMPTY`:** ни одного валидного пикселя `VisBuffer` в `8×8` → тайл полностью пропускается (экономия на небе, воде и прозрачности);
     - **`TILE_LIGHT`:** только базовый PBR/ORM + `SpecularAA` + простая листва/ветровой цвет + `motion vectors` (без дорогих процедурных циклов и слоёв);
     - **`TILE_HEAVY`:** в тайле есть хотя бы один пиксель с **POM (`parallax > 0`), геометрическим дисплейсментом (`isDisplaced`), `antitile`, `BK_PROJECTION`, `landscape_blend` / `grass_ground`, `BK_WINDOW`, `emberBreath` или `vis_tree_deform`**. (При подтверждённой выгоде по VGPR возможен третий промежуточный бин, например отдельно под `vis_tree_deform` или `landscape_blend`).
   - Пишет компактные списки координат `tileCoords[]` (`uint16 x, uint16 y` в `uint`) и два непрямых аргумента `VkDrawIndirectCommand` (`vertexCount = 6`, `instanceCount = lightTileCount / heavyTileCount`).
2. **Проход 2 — Инстансированные фрагментные `8×8` тайл-квады (`vis_tile_quad.vert` + варианты `vis_resolve.frag`):**
   - Вершинный шейдер `vis_tile_quad.vert` по `gl_InstanceIndex` / `gl_VertexIndex` разворачивает `8×8` пиксельный квад нужного тайла.
   - `vis_resolve.frag` расщепляется через препроцессор на два компилируемых варианта:
     - **`VIS_RESOLVE_LIGHT` (`vis_resolve_light*.frag`):** вырезаны код и биндинги POM, `vis_displacement` микротесселяции, `antitile`, `projection`, `landscape_blend`, `window_glow`, `hearth_fire` — минимальный расход VGPR и максимальная GPU occupancy;
     - **`VIS_RESOLVE_HEAVY` (`vis_resolve_heavy*.frag`):** полный набор веток (плюс `HISTORY_OWNER`-пермутации, где требуется).
   - **Почему фрагментные `drawIndirect` квады `8×8`, а не compute `imageStore`:**
     1. Размер `8×8` кратен `2×2`, поэтому сохраняются аппаратные пиксельные квады и `dFdx/dFdy` в `specularAaRoughness` (`vis_resolve.frag:803-811`) без переписывания на subgroup quad-swaps / shared LDS;
     2. Сохраняются `VISBUF_ATT` (`gl_FragDepth = resolvedDepth`) и запись в `gbufDiffuse`/`Normal`/`Orm`/`Motion` внутри того же render pass перед `view.drawGBuffer`!

### Особенности Vulkan и Apple Metal

- **Vulkan:** compute-классификатор `vis_tile_classify.comp` выполняется перед `GBuffer` render pass с барьером `ComputeWrite → IndirectRead | Vertex/FragmentRead`; два вызова `cmd.drawIndirect` (`LIGHT` и `HEAVY`) в одном render pass используют существующий `visBuf64_` и записывают `GBuffer` вложения.
- **Apple Metal (TBDR, критическое архитектурное требование):** на Apple Silicon tile-based deferred renderer удерживает `gbufDiffuse`, `gbufNormal`, `gbufOrm`, `gbufMotion` и `Depth32F` в сверхбыстрой on-chip **tile memory** внутри единого `MTLRenderCommandEncoder`. Перевод `vis_resolve` в compute `imageStore` принудительно выгрузил бы G-Buffer в DRAM и разрушил бы TBDR-слияние с последующим `view.drawGBuffer`. Выбранная схема **инстансированных `8×8` фрагментных квадов через `drawIndirect` внутри того же render pass** полностью сохраняет TBDR-кэширование, совместима с `gl_FragDepth = resolvedDepth` на `!use64`, отсекает пустые тайлы и снижает пик регистров на 32-поточную SIMD-группу Apple GPU. Необходимо проверить корректную обработку `cmd.drawIndirect` с `instanceCount == 0` в `OpenGothic/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp`.

### Затрагиваемые файлы и символы

- `OpenGothic/common/graphics/visbuffer.{h,cpp}` (`VisBuffer::resolve`, буферы списков тайлов и indirect-команд, чтение `visIdTex_`/`visDepth32_`/`visSwId32_`), `shaders.{h,cpp}`, `renderer.cpp` (`drawGBuffer`)
- `OpenGothic/shader/CMakeLists.txt`
- `OpenGothic/shader/materials/vis_tile_classify.comp` (новый), `vis_tile_quad.vert` (новый), `vis_resolve.frag` (пермутации `VIS_RESOLVE_LIGHT` / `VIS_RESOLVE_HEAVY`)

### Критерии и сценарии проверки

- **Стенды:** `scripts/bench/perf-trees.bench` в нативном `2560×1440`, `scripts/bench/highpoly-nanite.bench` (`view-1-closeup`, `view-3-dense-city`); целевой выигрыш **−0,3…0,6 мс** на проходе `VisBuffer-Resolve`.
- **Побитовый паритет и границы тайлов:** `OPENGOTHIC_VIS_TILE_BINNING=1` vs `0` (`MAE == 0` или `≤ 0,05/255`), отсутствие швов по краям `8×8` тайлов для `SpecularAA` (`dFdx`/`dFdy`), корректность при `lightTileCount == 0` или `heavyTileCount == 0`, прохождение `gothic-mesh-impostor-test --gpu` на Metal.

---

## 5. Masked (`AlphaTest`) в `VisBuffer` и остальные породы деревьев на `.clod` v4 с импостерами

### Текущее состояние (проверено в коде)

- **`AlphaTest` полностью исключён из `VisBuffer`:**
  - `isVisBufferEligible()` (`OpenGothic/common/graphics/visualobjects.cpp:47-56`) требует `mat.alpha == Material::Solid`. Все кусты, папоротники, живые изгороди, заборы, `BK_HASHED_ALPHA` glTF `MASK` и карточечная листва идут в `DrawCommands` → `GBuffer` (`main_obj_g_at_orm*`).
  - В `vis_hw_raster.frag` задан `layout(early_fragment_tests) in;`, а ни `vis_hw_raster`, ни `vis_sw_raster.comp` не биндят `textureMain[]` / `samplerMain` и не выполняют `alphaThreshold()` (`main_frag_common.glsl:167-185`).
  - В `OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp:521` `material.alpha == Material::AlphaTest` блокирует упрощение родительской группы (`blocked[c.parentGroup] = 1`).
- **Деревья `.clod` v4 и терминальные импосторы:**
  - Упаковка `content-convert cook-tree-clod <glb|firg> <materials.json> <target.glb> [rig.json]` (`scripts/convert/convert.cpp:1245`, `.clod` v4 в `OpenGothic/common/graphics/mesh/clusterpages.h`) и 32-битный скин ветра (`ClusterFlagTreeSkin`, `TreeBone`, `tree_pose.comp`, `vis_tree_deform.glsl`) уже работают, но доведены только для ели `fir-a.firg` ([отчёт Фазы 4](../reports/engine/2026-12-07-nanite-phase4/README.md)).
  - В `OpenGothic/common/resources.cpp:844-905` `.clod` v4 с `hasTreeRig()` уже загружается как `multiLevel`; импостор (`impostor.vert`/`.frag`, контракт `OpenGothic/tests/mesh_impostor_test.cpp` / `gothic-mesh-impostor-test --gpu`) загружается при `source->impostor.px > 0.f && MeshLevels::impostorsEnabled()`. Однако в `Resources::implLoadMeshImpostor` (`OpenGothic/common/resources.cpp:606`) стоит запрет `if(!mat.isSolid() ...)` (хотя `scripts/content/impostor_bake.py:197` уже запекает `AlphaTest` листву). В Фазе 4 замер `perf-trees.bench` на `fir-a.firg` выполнялся **без** терминального импостора, из-за чего на `view-4` (`300 м`) неразреживаемый срез `249 926` треуг. × `1 024` дерева дал **256M треуг.** в кадре.
  - Остальные породы деревьев из [`trees-nanite-plan.md`](trees-nanite-plan.md#порядок-пород-и-приёмка-вида) (высокая ель и группы елей, дуб, малые лиственные, полуоголённые/сухие, молодняк) ещё не переведены на `.clod` v4 с импосторами.

### Технический дизайн изменений

1. **Часть А — Поддержка `AlphaTest` в `VisBuffer`:**
   - Разрешить `mat.alpha == Material::AlphaTest` в `isVisBufferEligible()` (`visualobjects.cpp`), сохраняя в `DrawCommands` специальные материалы (`hair`, `strand`, `eye`, `skin`, `wrinkle`, `detailNormal`, `sheen > 0`, `isStreamBed`, `aquaticFlora != 0`, `waterfallKind != None`).
   - Выделить в `ClusterPagePool` / `cluster_bvh_eval.comp` / `vis_hiz_retest.comp` отдельные indirect-очереди для `AlphaTest` кластеров (по аналогии с 1-sided и 2-sided очередями `visDrawIndirectGpu_`, с поддержкой `BK_TWO_SIDED` при `AlphaTest`).
   - Добавить пермутацию HW-растеризатора `vis_hw_raster_at.{vert,mesh,frag}` (или `-DATEST`):
     - Расширить `vis_hw_raster.{vert,mesh}` передачей `uv` (с `uvScale` / `texAnim`), `bucketId` (для `diffuseFrames`) и `color`.
     - В `vis_hw_raster_at.frag` убрать `layout(early_fragment_tests) in;`, привязать `textureMain[]` + `samplerMain`, сэмплировать альфу (с умножением на `vertexColor.a` при `VT_COLOR`) и выполнять `discard` по `alphaThreshold()` (включая `BK_HASHED_ALPHA` TAA dither по `gl_FragCoord.xy` и кадру) **до** любой записи глубины/идентификатора.
     - **Изоляция `BK_HASHED_ALPHA` от раннего Hi-Z:** в `main_frag_common.glsl:185-186` стохастическая альфа исключается из `drawHiZ` порогом `1.0 - 0.5/255.0`, чтобы полупрозрачные края не заслоняли объекты позади. В `VisBuffer` кластеры `BK_HASHED_ALPHA` не должны попадать в раннюю пирамиду Hi-Z (их следует направлять в позднюю очередь после `hiz_pot_vis*` / `vis_hiz_retest.comp`).
   - **Маршрутизация мелких `AlphaTest` кластеров (HW vs SW):** в базовом варианте направлять `AlphaTest` целиком в `vis_hw_raster_at` (избегая альфа-алиасинга без аппаратных `dFdx/dFdy` в compute); если профилирование покажет высокую стоимость HW-setup на плотной мелкой листве, добавить `vis_sw_raster_at.comp` с аналитическими градиентами `duvdx/duvdy` по экранным координатам вершин `sClip[3]` и `textureGrad`.
   - Поддержать `BK_HASHED_ALPHA` / `AlphaTest` hint-биты в `vis_resolve.frag` (`encodeHintBits()`), сохранив паритет с `main_gbuffer.frag` (`T_OBJ` + `ATEST`) и `VSM` (`T_Vsm`).
2. **Часть Б — Перевод остальных пород деревьев на `.clod` v4 и сопряжение с импосторами D6.6:**
   - Снять ограничение `!mat.isSolid()` в `Resources::implLoadMeshImpostor` (`OpenGothic/common/resources.cpp:606`) для `Material::AlphaTest`.
   - Связать `ClusterPagePool` cut и LOD-переключение импостора в `VisualObjects::preFrameUpdateLevels()` (`visualobjects.cpp:1451-1458`): для `.clod` v4 `treeBough == nullptr`, поэтому на первом шаге использовать проверенное пороговое переключение D6.6 через `setInstanceShadowOnly` (`visualobjects.cpp:684, 1564`) при падении экранного размера ниже `impostor.px` (с гистерезисом, до упора в неразреживаемый корень `.clod` на `fir-a`), сохранив грубые теневые срезы (`SunCaster` / `setImpostorShadow`) в `vsm_visibility_pass.comp`. При необходимости плавного перехода дополнительно перенести `boughJointFade` / `boughBandCovers` в `VisBuffer` + `impostor.frag`.
   - Провести пакетную конвертацию остальных пород из [`trees-nanite-plan.md`](trees-nanite-plan.md#порядок-пород-и-приёмка-вида) (высокая ель, группы елей, дуб, малое лиственное, полуоголённые/сухие, молодняк) через `content-convert cook-tree-clod` и `scripts/content/impostor_bake.py` (12×12 атласы) с парной визуальной приёмкой клипами для каждой породы.

### Особенности Vulkan и Apple Metal

- **Vulkan (`visBuf64`):** `visHwRaster` настроен с `ZTestMode::LEqual` и `ZWriteEnabled(false)` (`shaders.cpp:1013-1014`). Отключение `early_fragment_tests` в `vis_hw_raster_at.frag` переносит аппаратный depth test на этап *после* фрагментного шейдера — то есть **после** выполнения `atomicMax(visBuf64[...], packed)`. Поскольку `zbuffer` уже содержит глубину `drawHiZ` и не-VisBuffer геометрии, `vis_hw_raster_at.frag` на Vulkan **обязан** биндить `{zbuffer, Tempest::Readonly}` + `texelFetch` (по аналогии с `vis_sw_raster.comp:100-104`) и отбрасывать закрытые по глубине фрагменты **до** `atomicMax`.
- **Apple Metal (`!use64`, `VISBUF_ATT`):** `vis_hw_raster_at.frag` пишет в `visIdTex_` (`R32U`) и `Depth32F` (`ZWriteEnabled(true)`, без SSBO `atomicMax`). На Metal TBDR `discard_fragment()` штатно отменяет запись как цвета (`visIdTex_`), так и глубины (`Depth32F`), что исключает необходимость ручного чтения `zbuffer` в фрагментном шейдере; необходимо лишь проверить совместимость дополнительных varyings (`uv`, `bucketId`, `color`) с лимитами stage-in/out и аргументов `textureMain[]` в MSL.

### Затрагиваемые файлы и символы

- `OpenGothic/common/graphics/visualobjects.cpp` (`isVisBufferEligible`, `preFrameUpdateLevels`, `setInstanceShadowOnly`), `clusterpagepool.{h,cpp}`, `visbuffer.{h,cpp}`, `shaders.{h,cpp}`
- `OpenGothic/common/resources.cpp` (`implLoadMeshImpostor`, `implLoadMeshMain`), `OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp`
- `OpenGothic/shader/CMakeLists.txt`, `OpenGothic/shader/materials/{vis_hw_raster.vert,vis_hw_raster.frag,vis_hiz_retest.comp,cluster_bvh_eval.comp,vis_resolve.frag,impostor.vert,impostor.frag}`
- `scripts/convert/convert.cpp` (`cook-tree-clod`), `scripts/content/impostor_bake.py` и ассеты пород деревьев

### Критерии и сценарии проверки

- **Стенды:** `scripts/bench/perf-trees.bench` (`view-4` на `300 м`: исчезновение всплеска `256M` треуг. и падение времени кадра), `scripts/bench/perf-forest.bench`, `scripts/bench/perf-meadow.bench`; целевой выигрыш **−0,3…0,6 мс** в лесах и природе `NEWWORLD`.
- **Контракты и визуальная приёмка:** `OPENGOTHIC_VISBUFFER_ATEST=1` vs `0` (`MAE ≤ 0,5/255` на кустах, папоротниках, заборах и `BK_HASHED_ALPHA`), отсутствие ложного заслонения в 2-Pass Hi-Z при `BK_HASHED_ALPHA`, отсутствие поппинга и скачка яркости на пороге `.clod` v4 ↔ импостор (клип наезда и облёта для каждой новой породы дерева); `gothic-mesh-impostor-test`, `gothic-mesh-impostor-test --gpu`, `gothic-cluster-lod-test`, `gothic-vsm-grid-test`.

---

## Верификация, стенды и критерии приёмки

### Стенды и команды замеров (`scripts/bench/`)

Замеры для последующих PR реализации выполняются на `ryzen` / `dev-ubuntu` (`RTX 3080`, `2560×1440` Vulkan, через `scripts/bench.sh` / `scripts/gq`) с телеметрией `OPENGOTHIC_GPU_PASSES=1` и `OPENGOTHIC_VSM_STATS=1`, а также контрольным прогоном на MacBook (Apple Silicon Metal):

- `scripts/bench/highpoly-nanite.bench` (`view-1-closeup`, `view-2-flythrough`, `view-3-dense-city`) — проверка Оптимизаций 1, 2, 3 (включая `OPENGOTHIC_DISPLACEMENT=1`) и 4;
- `scripts/bench/perf-harbour-night.bench`, `scripts/bench/perf-house-night.bench`, `scripts/bench/perf-market.bench` — ночные городские сцены с мерцающими лампами и NPC для Оптимизации 2;
- `scripts/bench/perf-trees.bench` (`view-1..5`, нативный `2560×1440` + `1280×720→1440p` TAAU), `scripts/bench/perf-forest.bench`, `scripts/bench/perf-meadow.bench` — проверка Оптимизаций 4 и 5.

### Существующие C++ / GPU контракты (`OpenGothic/tests/`)

- `gothic-cluster-lod-test` (`OpenGothic/tests/cluster_lod_test.cpp`)
- `gothic-vsm-grid-test` (`OpenGothic/tests/vsm_grid_test.cpp`)
- `gothic-mesh-impostor-test` и `gothic-mesh-impostor-test --gpu` (`OpenGothic/tests/mesh_impostor_test.cpp`)
- `gothic-fartiles-contract` (`OpenGothic/tests/fartiles_contract.cpp`)
- `gothic-platform-draw-test` (`OpenGothic/tests/platform_draw_test.cpp`)

### Общие критерии приёмки по всему плану

1. **Визуальный паритет:** `MAE ≤ 0,5/255` относительно базового пути (`OFF`) на всех целевых камерах; `0` швов на стыках 64 м чанков ландшафта; `0` дыр на границах патчей при `N ≤ 4` и `0` пропавших теней от мерцающих ламп/движущихся NPC; отсутствие поппинга при переходе `.clod` v4 ↔ импостор и артефактов `SpecularAA`/`AlphaTest` на границах `8×8` тайлов.
2. **Подтверждение бюджета GPU:** достижение целевых выигрышей всех 5 пунктов на RTX 3080 (Vulkan) и отсутствие регрессий на Apple Silicon Metal (`p99` кадра и `VisBuffer`).
3. **Сохранение откатных флагов и памяти:** полная работоспособность `OPENGOTHIC_VISBUFFER=0`, `OPENGOTHIC_DISPLACEMENT=0`, `OPENGOTHIC_VSM_CACHE=0`, `OPENGOTHIC_IMPOSTORS=0`, а также новых переключателей каждой оптимизации, при удержании `ClusterPagePool` и текстур в лимите `OPENGOTHIC_CLUSTER_POOL_MB=384` и `OPENGOTHIC_TEXTURE_TARGET_MB`.
4. **Инвариант симуляции:** сохранение 100 % побитового паритета 24ч `npc-day-parity` (все изменения остаются в слое `platform`).

---

## План и журнал

| Этап | Содержание | Зависимости | Ожидаемый эффект и ворота |
|---|---|---|---|
| **5.1** | Оптимизация 3 (`Multi-patch packing` 4× при `N ≤ 4` в `vis_disp_hw_raster.mesh` и `vsm_disp_raster.mesh`, **завершено 5.1a**, PR #2122) + Оптимизация 2 (`VsmOmniCache` + персистентный `pageData` и пропуск лишнего `vsmCacheCopy`, **завершено 5.1b**) + офлайн-конвертация пород деревьев в `.clod` v4 с атласами импосторов | Независимые ветки, старт параллельно | `−1,5…2,0 мс` при `OPENGOTHIC_DISPLACEMENT=1` (`4 м`, подтверждено **`−1,615 мс`**); в городе и ночью: `VSM-rendering` **`2,05–7,59×`** быстрее (`−0,406…0,439 мс` `VSM Total` на `highpoly-nanite`, `−0,248…0,258 мс` в ночной гавани, `−0,31…0,43 мс` GPU P50); `MAE ≤ 0,004/255`, `+0 МиБ` VRAM, контракты Metal + Vulkan |
| **5.2** | Оптимизация 1 (перевод `T_LANDSCAPE` в `VisBuffer`: `.wcb` v7 → `ClusterPagePool` с Per-Chunk Material LUT, корзина `TILE_LANDSCAPE`, `landscape_blend` + `grass_ground/track`, `pagedPullPosition` + `bvhLeavesGpu_` + VSM bit-scan, **завершено**, opt-in `OPENGOTHIC_LANDSCAPE_VISBUFFER=1`) | Выполнено после 5.4 | На `OFF`: **`−0,296 мс`** (`−35,8 %`) в `VisBuffer-SW` (`pagedPullPosition`); на `ON` `base-g16` (`7,58M` треуг.) `GBuffer −1,25 мс`, `VSM-dyn −0,10 мс`, `HiZ −0,06 мс`, `TOTAL_GPU +0,17 мс` (точка перегиба `> 15M` треуг. → оставлен `default=0`); 0 швов 64 м чанков; Metal + Vulkan PASS |
| **5.3** | Оптимизация 5 (`AlphaTest` + `BK_HASHED_ALPHA` в `VisBuffer` + интеграция `.clod` v4 ↔ импостор D6.6, **завершено**, default ON; остальные 7 пород ждут исходных Blender-моделей) | Выполнено после 5.2 | Лес `AlphaTest` (`1 024` елей): **`−1,57…2,82 мс`** (`−17,0 %` на `view-2`, `SumGeom −0,52…2,89 мс` на всех 5 видах); `view-4` (`300 м`) с импостером D6.6: **`16,08 → 7,57 мс`** (`2,12×`) на 45k и **`70,75 → 9,07 мс`** (`7,80×`, **`308,3M → 1,61M` треуг.**) на 492M; Metal + Vulkan PASS |
| **5.4** | Оптимизация 4 (иерархический `Tile-based Material Binning` `64×64 / 32×32 / 16×16` для `vis_resolve`: `vis_tile_classify.comp` + `vis_tile_quad.vert` + `VIS_RESOLVE_LIGHT` / `VIS_RESOLVE_HEAVY`, **завершено перед 5.2**, 4 корзины с резервом под `LANDSCAPE`/`ATEST`) | Выполнен до 5.2 (разгружает `vis_resolve` перед переносом ландшафта и `AlphaTest`) | **`−43,5…44,6 %`** суммарно на `Classify+Resolve` (`−58…61 %` на `Resolve` в `view-2`/`view-3`, `0,05–0,06 мс` классификатор); сохранение TBDR render pass на Metal (`MAE=0`) |

### Журнал

- **2026-12-07 (постановка плана после PR #2116):** по итогам завершения Фаз 0–4 Nanite-геометрии и замеров в отчётах Фаз 2–4 зафиксирован план пяти следующих оптимизаций рендера (`T_LANDSCAPE` и `AlphaTest` в `VisBuffer`, кэш статических omni-ламп VSM и пропуск лишнего `vsmCacheCopy`, multi-patch packing `vis_disp_hw_raster.mesh`, tile-based material binning `vis_resolve`, перевод остальных пород деревьев на `.clod` v4 с импостерами) для Vulkan и Apple Metal с графом зависимостей, порядком этапов 5.1–5.4 и критериями приёмки.
- **2026-12-07 (Этап 5.1a — Multi-patch packing 4× при `N ≤ 4` в `vis_disp_hw_raster.mesh` и `vsm_disp_raster.mesh`, PR #2122):** реализован 3-очередной кластерный сплиттер (`vis_disp_split.comp`, `vsm_disp_split.comp`), упакованные меш-шейдеры `vis_disp_hw_raster_mp4.mesh` / `vsm_disp_raster_mp4.mesh` (`≤ 60` верш. и `≤ 64` прим. на 64-поточную группу, 0 Б лишней VRAM для VSM) и выключатель `OPENGOTHIC_DISP_MULTIPATCH=1`. На `ryzen-win` RTX 3080 (`2560×1440`, `highpoly-nanite.bench`, `view-1-closeup` 4 м, `OPENGOTHIC_DISPLACEMENT=1`): `VisBuffer-Disp-HW` ускорен в **`2,46×`** (**`2,720 → 1,105 мс`**, **`−1,615 мс`**), GPU Total **`11,456 → 10,140 мс`** (`P95 −1,513 мс`, **`+14,1 %` кадров**), побитовое совпадение брусчатки и кирпича (`0` расхождений на ×8 diff). На Apple M1 Pro Metal (`OPENGOTHIC_MS=1`): `gothic-mesh-impostor-test --gpu` (**`3 048` проверок**, `mp4NearMae=0`, `mp4MidMae=0`, `vsmMp4Mae=0`). [Отчёт Фазы 5](../reports/engine/2026-12-07-nanite-phase5/README.md#шаг-51a--multi-patch-packing-4-при-n--4-в-vis_disp_hw_rastermesh-и-vsm_disp_rastermesh).
- **2026-12-07 (Этап 5.1b — Кэш статических omni-ламп VSM и персистентный `pageData`, PR #2125):** существующий `staticPageData` (`8192×8192` D16, `+0 МиБ` VRAM) разделён на `2 048` солнечных тайлов и `560` omni-слотов (`80×4×4`, `96×2×2`, `384×1×1`) с `LightSource::shadowRange` (64 Б), поламповыми `lightSpatialEpoch` и volatile-обходом, `vsm_omni_cache_sync.comp` (LRU `age ≥ 2`), 1-ступенчатым гистерезисом `vsm_postprocess_omni.comp`, битовой маской `dirtyVsm.header.cachedBits[128]` и `vsm_page_prepare.comp` (пропуск полной очистки и лишних `vsmCacheCopy`). На `ryzen-win` RTX 3080 (`2560×1440`): `highpoly-nanite` `view-2`/`view-3` — `VSM-rendering` **`0,700 → 0,341 мс`** (`2,05×`) / **`0,915 → 0,442 мс`** (`2,07×`), `VSM Total` **`−0,439 / −0,406 мс`**, GPU Total **`−0,330 / −0,312 мс`** (`P95 −0,305 / −0,420 мс`); `perf-harbour-night` `view-2`/`view-4` — `VSM-rendering` **`7,59× / 6,51×`** быстрее, GPU Total **`−0,357 / −0,430 мс`** (`P95 −0,873 мс`); паритет `market-night` **`MAE = 0,00022/255`** (`100 %` hit на установившейся камере), `harbour-night` **`MAE = 0,00416/255`** (`max = 1`); Metal `gothic-vsm-grid-test` (`79 114` пров.) + `gothic-mesh-impostor-test --gpu` (`3 050` пров.) PASS. [Отчёт Фазы 5](../reports/engine/2026-12-07-nanite-phase5/README.md#шаг-51b--кэш-статических-omni-ламп-vsm-и-пропуск-лишнего-vsmcachecopy--полной-очистки-pagedata).
- **2026-12-08 (Этап 5.4 — Иерархический Tile-based Material Binning `64×64 / 32×32 / 16×16` для `vis_resolve`):** выполнен перед 5.2, чтобы устранить давление VGPR в монолитном `vis_resolve.frag` и подготовить 4 корзины (`LIGHT`, `HEAVY`, резерв под `LANDSCAPE`/`ATEST`). Реализован классификатор `vis_tile_classify{64,32}.comp` (`16×16` WG с коалесцированным проходом 4×4 субтайлов `16×16` и квадродеревом `64/32/16`, снизившим диагональный овердроу с `25 %` до `3,1 %`), инстансированный `vis_tile_quad.vert`, облегчённые пермутации `VIS_RESOLVE_LIGHT` (без дисплейсмента, POM, антитайлинга, проекций, окон, листвы/крон/SSS и слотов 13–15) и выключатель `OPENGOTHIC_VIS_TILE_BINNING=1` внутри единого render pass `GBuffer`. На `ryzen-win` RTX 3080 (`2560×1440`, `highpoly-nanite.bench`): `view-2-flythrough` — `Resolve` **`0,390 → 0,163 мс`** (`−58,2 %`, `Classify+Resolve −0,169 мс / −43,5 %`), `view-3-dense-city` — **`0,353 → 0,137 мс`** (`−61,2 %`, `Classify+Resolve −0,158 мс / −44,6 %`), паритет `MAE = 0,057/255` (ниже собственного шума `OFF1 vs OFF2 = 0,071/255`). На Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `=0`): `gothic-mesh-impostor-test --gpu` (**`3 051` проверок**, `pureLightMae=0`, `pureHeavyMae=0`, `mixedSwMae=0`, `max=0`). [Отчёт Фазы 5](../reports/engine/2026-12-07-nanite-phase5/README.md#шаг-54--иерархический-tile-based-material-binning-6464--3232--1616-для-vis_resolve).
- **2026-12-08 (Этап 5.2 — Перевод `T_LANDSCAPE` в `VisBuffer` + `pagedPullPosition` и VSM bit-scan, PR #2133):** подключён `.wcb v7` ландшафт в `ClusterPagePool` через Per-Chunk Material LUT (`1 PagedInstance` на чанк, `matLutGpu_`), добавлена 3-я корзина `VIS_RESOLVE_LANDSCAPE` (только природный рельеф `landscape_blend` + `grass_ground/track` без `parallax`/`antitile`/`projection`, тогда как архитектура `T_LANDSCAPE` идёт в `VIS_RESOLVE_LIGHT`/`HEAVY`), точный порядок `SpecularAA` до `grassGround`, порог SW `≤ 12` пкс для ландшафта, быстрый позиционный декодер `pagedPullPosition()` в `vis_hw_raster.vert` / `vis_sw_raster.comp`, рост `bvhLeavesGpu_` до `2M` листьев и битовый скан VSM. На `ryzen-win` RTX 3080 (`2560×1440`): универсальный выигрыш `pagedPullPosition()` на `OFF` — `VisBuffer-SW` **`0,827 → 0,531 мс`** (`−35,8 %`, `−0,296 мс` в `view-3`); при `OPENGOTHIC_LANDSCAPE_VISBUFFER=1` на `base-g16-m3` (`7,58M` треуг.) `GBuffer −1,248 мс`, `VSM-dynamic-overlay −0,097 мс`, `HiZ −0,060 мс` при `TOTAL_GPU +0,174 мс`, на `base-x1-m3` (`473K` треуг.) `+0,156…0,497 мс` — по аналогии с `OPENGOTHIC_DISPLACEMENT=0` флаг оставлен `0` по умолчанию (opt-in под плотный ремастер-ландшафт `> 15M` треуг.). Паритет: Metal `gothic-mesh-impostor-test --gpu` (`3 064` пров., `hwVsLegacyMae=0,037`, `hwVsSwMae=0,023`, `tileBin MAE=0`), RTX 3080 `MAE = 0,169…0,521/255` (0 швов). [Отчёт Фазы 5](../reports/engine/2026-12-07-nanite-phase5/README.md#шаг-52--перевод-t_landscape-в-visbuffer-wcb-v7--clusterpagepool-per-chunk-material-lut-корзина-tile_landscape-и-pagedpullposition).
- **2026-12-08 (Этап 5.3 — `AlphaTest` + `BK_HASHED_ALPHA` в `VisBuffer` и `.clod` v4 ↔ импостор D6.6 — Фаза 5 ЗАВЕРШЕНА):** добавлен флаг `BK2_ALPHA_TEST = 0x200u`, расширены очереди `visDrawIndirect` (`48` uint) и `visIndexLists` (`6×` `AT1`/`AT2`) с объединением Pass-1 и Pass-2 disoccluded-кластеров, добавлены 6 SPIR-V вариантов `vis_hw_raster_at*` и поздний post-Hi-Z проход `VisBuffer::rasterizeAlphaTest()` (строго после обоих `buildHiZ`, без загрязнения `hiz.hiZ`/`prevHiZ_`; на Vulkan — readonly `zbuffer` до `atomicMax(visBuf64)`, на Metal — `visDepth32` + инвалидация `visSwId32=0u`; в `vis_resolve.frag` — бит подсказки `ATEST` `4/255`; выключатель `OPENGOTHIC_VISBUFFER_ATEST=1`, default ON). В `VisualObjects` интегрировано пороговое переключение `.clod` v4 ↔ импостор D6.6 (включая `AlphaTest`-деревья) через `setInstanceShadowOnly()` без лишнего `setImpostorShadow`. На `ryzen-win` RTX 3080 (`2560×1440`, `perf-trees.bench`, `1 024` елей): `AlphaTest` в `VisBuffer` ускорил `SumGeom` на всех 5 видах (`−0,52…2,89 мс`), GPU P50 **`−2,82 мс` (`−17,0 %`)** на `view-2`, **`−1,63 мс`** на `view-3`, **`−1,85 мс`** на `view-4` и **`−1,57 мс`** (`P95 −2,90 мс`) на `view-5` (пустая очередь `7 мкс`); подключение импостера D6.6 на `view-4` (`300 м`) снизило время кадра **`16,08 → 7,57 мс`** (`2,12×`, `34,8M → 1,61M` треуг.) на 45k-`AlphaTest` лесе и **`70,75 → 9,07 мс`** (**`7,80×`**, **`308,3M → 1,61M` треуг., `191×` меньше**) на 492M-лесе `fir-a.firg`. Паритет: Metal `gothic-mesh-impostor-test --gpu` (`3 077` пров., `OPENGOTHIC_MS=1` и `=0`, `AlphaTest MAE ≤ 0,00014/255 max=1`, `.clod v4 ↔ imp nearVsBackMae=0,111`), RTX 3080 `far-300` `ATEST MAE=0,157/255`, `IMP MAE=0,339/255`. Остальные 7 пород деревьев (`docs/trees-nanite-plan.md`) ждут готовности исходных Blender-моделей. [Отчёт Фазы 5](../reports/engine/2026-12-07-nanite-phase5/README.md#шаг-53--alphatest--bk_hashed_alpha-в-visbuffer-и-интеграция-clod-v4--импостор-d66).
