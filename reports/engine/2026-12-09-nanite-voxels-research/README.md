# Исследование и архитектура Nanite Voxels для деревьев (`.clod` v5)

Дата: 2026-12-09 · Решение пользователя: **Вариант A — Nanite Voxels** · Связанные документы: [план Фазы 7](../../../docs/render-opt-phase7-plan.md), [кластерный рендер деревьев](../../../docs/trees-nanite-plan.md), [этап 2 непрозрачной ели](../2026-11-16-modern-trees/tree-nanite-step2.md), [отчёт Фазы 7.1](../2026-12-08-nanite-phase7/README.md).

## 1. Цель и постановка задачи

Текущие деревья в `perf-trees.bench` (`1 024` ели, `2560×1440` RTX 3080, Vulkan `RT+GI+VSM`, базовая линия после этапа 7.1 — `9b0ed5669`) страдают от двух системных проблем одновременно:

1. **Цена рендера (`12,4–17,1 мс` GPU P50):**
   - `VisBuffer-HW-AlphaTest` занимает **`2,49–4,98 мс`** (`20–29 %` всего кадра) из-за **`41,6 %` прозрачных текселей** на карточках хвои, 15–30 слоёв перекрытия и отключённого аппаратного Early-Z. Эксперимент 7.1a доказал, что сортировка Front-to-Back поверх карточек даёт обратный эффект (`+3,5…+4,1 %`).
   - `GI-Trace` (`0,92 мс`) + `GI-Lighting` (`1,24–1,37 мс`) тратят **`~2,29 мс`** на трассировку `45 167` карточечных треугольников с `any-hit` альфа-тестом.
   - `VSM-rendering` тратит **`1,12–1,37 мс`** на многократную подачу и альфа-тест карточек в страницы теней.
2. **Визуальный потолок и тупик чисто треугольного LOD:**
   - Плоские `AlphaTest`-карточки дают бумажные края, мерцание альфы и плоское освещение без объёма кроны.
   - В опыте `tree-nanite-step2.md` 100 % непрозрачные 3D-иглы (`480 289` треуг. на ель) дали живой ближний объём, но классическое упрощение рёбрами (edge collapse) упёрлось в потолок **`249 926` треугольников** (`−47,96 %` на 50 px) из-за разъединённых побегов и общих границ срезов.

**Цель программы Nanite Voxels:** построить сквозную трёхступенчатую архитектуру растительности без единого `AlphaTest`-треугольника:

- **Ближний план (`0–25 м`, проекция вокселя `> 1,2 px`):** 100 % непрозрачные 3D-иглы/листья в стандартном треугольном кластерном DAG (полный Early-Z, микро-тени, **Crown Normal Transfer** + запечённый внутрикронный AO).
- **Средний план (`25–150 м`, проекция вокселя `≤ 1,2 px`):** **Nanite Voxel Bricks (`4×4×4`, 64-битная маска)** внутри общего формата `.clod` v5, `ClusterPagePool`, 2-Pass Hi-Z `VisBuffer`, костяного ветра (`tree_pose.comp`) и `VsmCache`.
- **Дальний план (`> 150 м`):** существующий октаэдральный импостор D6.6 (`6,97 мс` на `1 024` дерева).

---

## 2. Отраслевой эталон (UE 5.6/5.7 Nanite Foliage / The Witcher 4) и ловушки

По материалам Epic Games / CD Projekt Red (*Unreal Fest 2025 / SIGGRAPH 2025: Nanite Foliage*, *The Witcher 4 Tech Demo*, UE 5.6–5.7):

### Эталонные числа и принципы

| Параметр | Отраслевой эталон (UE 5.6/5.7 Nanite Foliage) | Адаптация для OpenGothic (`.clod` v5) |
|---|---|---|
| Базовая ячейка | Кирпич **`4×4×4`** вокселей с **`uint64` битовой маской** (`64` бита = `8 Б`) | Точно **`4×4×4`**, `uvec2 occMask` (`64` бита = `8 Б`) |
| Гранулярность кластера | Кластер объединяет множество `4×4×4` кирпичей (единая BVH/страничная единица) | **До `64` кирпичей на кластер** (`≤ 4 096` вокселей/кластер) — идеально ложится в 6-битный `primId (0..63)` нашего `VisBuffer` |
| Порог перехода Треугольники → Воксели | Когда размер вокселя проецируется в **`~1–1,5 px`** экрана | Общая метрика `Group::errorCm` / `pagedProjectError <= lodPx` (`voxelSize ≈ 4 см` → переход `~22–26 м` при `1440p`) |
| Сохранение силуэта | Офлайн-агрегация покрытия (Shape Preservation / Coverage) без истончения и раздувания | 3-осевая проекционная оценка покрытия + Beer-Lambert свёртка `V0→V1→V2→V3` + контроль просвета кроны (`≤ 1,0 п.п.`) |
| Растеризация | Программный compute-растеризатор в `VisBuffer` с ранним отсевом по глубине (Front-to-Back / Hi-Z) | Compute `vis_voxel_raster.comp` (Vulkan `64-bit atomicMax` + Metal 2-pass `32-bit`) с 2-Pass Hi-Z и 10-шаговым 3D DDA в регистрах |
| Ветер | Костяная иерархия (Nanite Foliage Skeleton / Assembly bones) вместо хрупкого WPO | Штатный костяной риг `ClusterPages::TreeBone` + `tree_pose.comp` (`1` матрица `TreePose` на кирпич) |

### Шесть известных ловушек UE 5.6/5.7 и защита от них с первого дня

1. **Смешивание коры и листвы в одном воксельном кластере** → «мыльные» пятна зелёного на стволе и коричневого на иглах.
   - *Защита:* жёсткая изоляция по `material` (`Triangle::locked` / флаг `materialIsFoliage`). Ствол и скелетные ветви (`6 422` треуг. у ели) остаются обычными непрозрачными треугольными кластерами на всех дистанциях до импостора; вокселизируются **только материалы листвы/хвои**.
2. **«Кубическое» освещение и скачок яркости/блика на стыке `3D-иглы ↔ Воксели`.**
   - *Защита:* **никогда не использовать грань куба** в качестве нормали освещения. Каждый занятый воксель хранит **взвешенную по площади нормаль исходных игл** (уже с **Crown Normal Transfer**), **линейное альбедо** (допуск сдвига тона `≤ 0,5 %`), **Crown Openness (`AO`)** в конвенции [`crown_light.glsl`](../../../OpenGothic/shader/lighting/crown_light.glsl) (`CrownShadeFloor = 0,25`) и **дисперсию нормалей (Toksvig)**, добавляемую в `roughness` кирпича, чтобы дальние воксели не мерцали спекулярно.
3. **«Облысение» (дыры) или «раздувание» (ватные комья) при вокселизации тонких игл.**
   - *Защита:* вместо точечного сэмплинга (теряет 80 % игл) или слепой дилатации (раздувает на 16–32 см) считаем **непрерывное 3-осевое покрытие `cov ∈ [0, 1]`** для каждого вокселя. При свёртке `2×2×2 → 1` объединяем покрытие по оптическому закону пропускания $c_{\text{parent}} = 1 - \prod (1 - c_{\text{child}})$ вдоль осей и бинаризуем `4×4×4` кирпич с сохранением суммарного проекционного покрытия (просвет в допуске `≤ 1,0 п.п.`, методика из [`tree-nanite-step2.md`](../2026-11-16-modern-trees/tree-nanite-step2.md)).
4. **Разрыв между ветром кроны и ветками / ложный отсев по границам.**
   - *Защита:* OpenGothic уже имеет костяной ветер (`274` кости у ели, `tree_pose.comp`) и офлайн-раздувание сфер `offlineWindBounds` (`computeTreeWindTravel`). Каждый `4×4×4` кирпич привязывается к доминирующей кости `boneId` (`12 бит`) и поворачивается/смещается целиком одной матрицей `TreePose` — нулевой разрыв с ветками, точные `motionVectors` через `meta.y` (прошлый кадр) и строгая консервативность границ Hi-Z и VSM.
5. **Деградация VSM-теней на воксельной листве** (ключевая жалоба на UE 5.7).
   - *Защита:* в OpenGothic `vsm.pageData` — аппаратный Z-буфер (`D16/D32F`, [`renderer_vsm.cpp:131`](../../../OpenGothic/common/graphics/renderer_vsm.cpp#L131)). Воксельные кластеры в `-DVSM` направляются в выделенную очередь `vsmVoxelClusters[]` (по готовому шаблону `vsmDispClusters[]`) с **`2×` более грубым порогом `lodPx` на `mip >= 2`** и рисуются аппаратным пайплайном `vsm_voxel_raster.{mesh,vert,frag}`: для кирпичей `≤ 2×2` текселя VSM выводится плотная глубина без DDA (`0` выборок текстур, чистый Early-Z), а 10-шаговый DDA включается только на крупных ближних кирпичах `mip 0`. Полностью сохраняется `VsmCache` (`mip >= 2` статика).
6. **Плохие или дорогие RT-тени / GI-лучи на вокселях и карточках.**
   - *Защита:* [`ClusterPagePool::decodeRootProxyGraph`](../../../OpenGothic/common/graphics/clusterpagepool.cpp#L117) строит RT Proxy-BLAS из корневых страниц `.clod`. Для воксельных корневых кластеров он детерминированно генерирует **100 % непрозрачную greedy-meshed оболочку (`~400–600` треуг. на крону + ствол)** без единого `any-hit` альфа-теста. Это автоматически закрывает цель **7.2b** (`GI-Trace` + `GI-Lighting`).

---

## 3. Аудит возможностей и пробелов OpenGothic

Анализ кодовой базы (`origin/main`, `d52c5d211`) показал, что ядро Nanite в OpenGothic **структурно готово** к Nanite Voxels — без переделки буферов видимости, BVH и стриминга страниц:

### Что уже есть и переиспользуется без смены контрактов

| Подсистема | Файлы | Готовность к Nanite Voxels |
|---|---|---|
| **Свободный флаг кластера** | [`clusterpages.h:22-24`](../../../OpenGothic/common/graphics/mesh/clusterpages.h#L22-L24), [`cluster_page_decode.glsl:16-18`](../../../OpenGothic/shader/materials/cluster_page_decode.glsl#L16-L18) | В 4-битном `clusterFlags` (`colorBitsAndStride[31:28]`) заняты биты `1`, `2`, `4`. **Бит `3` (`ClusterFlagVoxel = 8u`) свободен!** |
| **64-бит Vulkan и 32-бит Metal `VisBuffer`** | [`vis_sw_raster.comp`](../../../OpenGothic/shader/materials/vis_sw_raster.comp), [`vis_resolve.frag:350-440`](../../../OpenGothic/shader/materials/vis_resolve.frag#L350-L440) | `visId = ((visClusterIdx + 1) << 7) \| (bit6 << 6) \| (primId & 0x3F)`. 6-битный `primId (0..63)` адресует **`brickIdx (0..63)`** напрямую при **`+0 Б` на пиксель** и **0 изменениях форматов** `visBuf64` / `visDepth32` / `visSwId32` / `visIdTex`! |
| **64 KiB страницы, 4-арный BVH и LRU** | [`clusterpages.h`](../../../OpenGothic/common/graphics/mesh/clusterpages.h), [`cluster_bvh_eval.comp`](../../../OpenGothic/shader/materials/cluster_bvh_eval.comp), [`cluster_page_cull.comp`](../../../OpenGothic/shader/materials/cluster_page_cull.comp) | `InPageCluster` фиксирован на 64 Б (1 кэш-линия). `ClusterBVH`, префиксный LRU, 2-Pass Hi-Z (`vis_hiz_retest.comp`) и `selectCutBvh` работают строго по `bounds` и `InPageGroup::errorCm` и не зависят от типа примитива внутри кластера. |
| **Костяной ветер и `motionVectors`** | [`tree_pose.comp`](../../../OpenGothic/shader/materials/tree_pose.comp), [`vis_tree_deform.glsl`](../../../OpenGothic/shader/materials/vis_tree_deform.glsl) | `treePoseMeta[rigIdx]` хранит указатели на палитры `TreePose` текущего (`meta.x`) и прошлого (`meta.y`) кадров. |
| **Корзина `VIS_RESOLVE_FOLIAGE` и свет кроны** | [`vis_tile_classify.comp:134-138`](../../../OpenGothic/shader/materials/vis_tile_classify.comp#L134-L138), [`vis_resolve.frag:878-897`](../../../OpenGothic/shader/materials/vis_resolve.frag#L878-L897), [`crown_light.glsl`](../../../OpenGothic/shader/lighting/crown_light.glsl) | Bin 3 уже маршрутизирует все объекты с `rigPoseRef != 0` / `BK_FOLIAGE` / `BK_CROWN` и выставляет `GBufFoliageBit`, `GBufCrownBit`, `outOrm.{b,a}`. |
| **Очередь VSM-спецгеометрии** | [`clusterpagepool.cpp:856-872`](../../../OpenGothic/common/graphics/clusterpagepool.cpp#L856-L872), [`renderer_vsm.cpp:480-520`](../../../OpenGothic/common/graphics/renderer_vsm.cpp#L480-L520), [`vsm_disp_raster.vert`](../../../OpenGothic/shader/virtual_shadow/vsm_disp_raster.vert) | Готовый паттерн отдельной очереди `vsmDispClusters[]` + `vsmDispInd[]` + `vsm_page_prepare.comp` + графический Z-проход для Vulkan и Metal (`MS=1/0`). |
| **Генератор непрозрачной ели и костяного рига** | [`scripts/content/mesh3d/blender/fir_nanite.py`](../../../scripts/content/mesh3d/blender/fir_nanite.py), [`scripts/convert/convert.cpp:1414`](../../../scripts/convert/convert.cpp#L1414) | Уже умеет собирать 480k непрозрачную ель с 274-костным ригом и паковать её через `content-convert cook-tree-clod`. |

### Конкретные пробелы (что нужно реализовать)

1. **Офлайн-построитель воксельных уровней DAG (`ClusterLod` + `ClusterPages` + `MeshClusterLod` v5):**
   - `ClusterLod::buildFoliage` останавливает упрощение на `~250k` треуг. Нужна вторая фаза: продолжение DAG от терминальных треугольных групп листвы к 4-уровневой пирамиде воксельных кластеров (`V0 → V1 → V2 → V3`), упаковка `ClusterFlagVoxel` в 64 KiB страницы и сериализация `.clod` **v5** (с обратной совместимостью чтения `v2/v3/v4`).
2. **Маршрутизация `ClusterFlagVoxel` в `VisBuffer` и `VSM`:**
   - В `cluster_bvh_eval.comp`, `cluster_page_cull.comp` и `vis_hiz_retest.comp` добавить проверку `(cFlags & CLUSTER_FLAG_VOXEL) != 0u` и выделенный срез очереди `VisBuffer-Voxel` (в `visIndexLists[]` + `visDrawIndirect[]`), а в `-DVSM` — очередь `vsmVoxelClusters[]` / `vsmVoxelInd[]`.
3. **Compute-растеризатор `vis_voxel_raster.comp` (Vulkan 64-бит + Metal 2-pass 32-бит):**
   - Новый шейдер с `VISBUF_64`, `VISBUF_32_DEPTH`, `VISBUF_32_ID` (полный паритет с `vis_sw_raster.comp`).
4. **Воксельная ветка в `vis_resolve.frag` (внутри `VIS_RESOLVE_FOLIAGE` / `VIS_RESOLVE_HEAVY` / fallback):**
   - Ранний `if ((cFlags & CLUSTER_FLAG_VOXEL) != 0u)` до `pagedProcessPrimitive`: восстановление `(x, y, z)` внутри `brickIdx` по лучу камеры + глубине, декодирование per-voxel атрибутов через `bitCount`, запись `outDiffuse`, `outNormal`, `outOrm` (с Toksvig-roughness, `crownShade`, `foliageTranslucency`) и `outMotion` (через `meta.y`).
5. **VSM-растеризатор `vsm_voxel_raster.{mesh,vert,frag}` и greedy-meshed RT Proxy-BLAS в `decodeRootProxyGraph`.**
6. **Визуальный апгрейд исходной 3D-ели (V4):** добавление **Crown Normal Transfer**, запечённого глубинного `COLOR_0.a` (crown openness), вариативности цвета хвои и сухих нижних веток в генератор ели, чтобы и ближний 3D-план, и воксельный средний план выглядели на современном AAA-уровне.

---

## 4. Техническая спецификация `.clod` v5 и GPU-конвейера

### 4.1. Версия формата `.clod` v5 и заголовок `InPageCluster` (64 байта)

- В [`OpenGothic/common/meshclusterlod.h`](../../../OpenGothic/common/meshclusterlod.h) добавляется `constexpr uint32_t VoxelVersion = 5u;` (чтение `v2/v3/v4` сохраняется без изменений; ассеты без воксельных кластеров могут оставаться `v4`, с вокселями пишутся как `v5`).
- В `ClusterPages`:
  - `constexpr uint32_t PageFlagVoxels    = 8u;` (в `PageHeader::flags` / `InPageHeader::flags`).
  - `constexpr uint32_t ClusterFlagVoxel  = 8u;` (бит 3 в `InPageCluster::colorBitsAndStride[31:28]`).
- **`InPageCluster` сохраняет ровно 64 байта (`static_assert(sizeof(InPageCluster) == 64)`).** Когда `(clusterFlags() & ClusterFlagVoxel) != 0u`, поля интерпретируются так:

| Слова (`clWord + N`) | Поле `InPageCluster` | Смысл для воксельного кластера (`ClusterFlagVoxel = 8u`) |
|---|---|---|
| `0..3` | `bounds` (`vec4`) | Консервативная сфера видимости в локальных координатах (уже с учётом `offlineWindBounds`!) |
| `4..6` | `qOrigin[3]` (`ivec3`) | Начало локальной сетки кластера в квантах `positionStep` (см) |
| `7` | `materialAndCounts` | `material:16` \| `brickCount:8` (`1..64`) \| `voxelFormat:8` (`0` = `4×4×4` compact 16b/vox) |
| `8` | `groupRefs` | `localRefinedGroup:16` \| `localParentGroup:16` (идентично треугольным кластерам!) |
| `9` | `bitCounts` | `gridOriginBitsX:5` \| `Y:5` \| `Z:5` \| `reserved:10` \| `level:7` (бит-позиция `level` неизменна!) |
| `10` | `colorBitsAndStride` | `reserved:16` \| `brickHeaderWords:8` (`6` слов = 24 Б) \| `reserved:4` \| `flags:4` (`bit 3 = 1`, `bit 2 = TreeSkin`) |
| `11` | `baseColor` | Средний цвет кластера `RGBA8` (диагностика / fallback) |
| `12..13` | `qUvOrigin[2]` | `voxelPayloadWords:32` (общий размер данных вокселей) \| `totalOccupiedVoxels:32` |
| `14` | `uvStep` (`float`) | **`voxelSizeCm`** — размер ребра одного вокселя в сантиметрах (например `4.0`, `8.0`, `16.0`, `32.0`) |
| `15` | `dataOffsets` | `brickTableWordOffset:16` (начало массива заголовков кирпичей) \| `voxelAttrWordOffset:16` (начало сжатого массива атрибутов занятых вокселей) |

> **Инвариант:** `bounds` (`0..3`), `material` (`7[15:0]`), `groupRefs` (`8`), `level` (`9[31:25]`) и `cFlags` (`10[31:28]`) находятся на **тех же смещениях**, что и у треугольных кластеров! `cluster_bvh_traverse`, `cluster_bvh_eval`, `cluster_page_cull`, `vis_hiz_retest` и `selectCutBvh` читают метаданные **без единого ветвления**.

### 4.2. Компактная раскладка `4×4×4` кирпича (24 Б + 2 Б / занятый воксель)

Каждый воксельный кластер содержит `brickCount ∈ [1..64]` кирпичей.

**Заголовок одного кирпича (`6 × uint32 = 24 байта`, `brickTableWordOffset + brickIdx * 6u`, выравнивание 8 Б):**

| Слово | Биты и содержимое |
|---|---|
| `w0` | `occMask.x` — младшие 32 бита маски `4×4×4` (`voxelIdx = x \| (y << 2) \| (z << 4)`, `z ∈ {0, 1}`) |
| `w1` | `occMask.y` — старшие 32 бита маски `4×4×4` (`z ∈ {2, 3}`) |
| `w2` | `bx:6` \| `by:6` \| `bz:6` (координаты угла кирпича в шагах `voxelSizeCm` от `qOrigin`, диапазон `0..63` вокселей = `2,56 м` при `4 см`) \| `boneId:12` (`0..4095`, индекс кости `TreeBone`, `0xFFF` = без скина) \| `flags:2` |
| `w3` | `baseAlbedoR:8` \| `baseAlbedoG:8` \| `baseAlbedoB:8` (среднее альбедо кирпича) \| `baseOpenness:8` (`UNORM8` Crown Openness / AO) |
| `w4` | `baseNormalOct8x2:16` (средняя нормаль кирпича) \| `roughnessToksvig:8` (`UNORM8`, базовый roughness + дисперсия нормалей) \| `albedoSpread:8` (масштаб дельты яркости внутри кирпича) |
| `w5` | `voxelAttrStart:16` (индекс первого занятого вокселя этого кирпича в массиве 16-битных атрибутов кластера, до `4 096` < `65 535`) \| `meanCoverage:8` (`UNORM8`, для RT proxy / отладки) \| `reserved:8` |

**Атрибут каждого занятого вокселя (`16 бит = 2 байта`, хранятся парами в `uint32` по адресу `voxelAttrWordOffset`):**
- `normalOct4x2:8` — локальная/абсолютная октаэдральная нормаль `4×2` бита (достаточно на расстоянии `≤ 1,2 px/воксель`, где кирпич всего `4×4 px`, при этом сохраняет контраст освещённой и теневой стороны ветки!).
- `lumaDelta:4` — знаковая поправка яркости/оттенка относительно `baseAlbedo` (`±albedoSpread`), сохраняет фактуру кончиков и глубины хвои без полосатости.
- `openness4:4` — локальный `Crown Openness (AO)` (`0..15`), плавно переходит в `baseOpenness` на дальних уровнях.

**Адресация в шейдере (`2` инструкции GPU, `0` пустых ячеек в памяти):**
```glsl
uint voxelRank(uvec2 mask, uint vIdx) {
  if (vIdx < 32u)
    return bitCount(mask.x & ((1u << vIdx) - 1u));
  return bitCount(mask.x) + bitCount(mask.y & ((1u << (vIdx - 32u)) - 1u));
}
```

**Оценка объёма памяти на 18-метровую ель (4 уровня вокселей):**
- Средняя заполненность поверхностного `4×4×4` кирпича кроны: `~16` занятых вокселей → `24 + 16 × 2 = 56 Б/кирпич`.
- `V0 (4 см, ~22–45 м)`: `~8 000` кирпичей ≈ `160` кластеров (`~50` кирпичей/кластер) ≈ `448 КиБ`.
- `V1 (8 см, ~45–90 м)`: `~1 100` кирпичей ≈ `22` кластера ≈ `62 КиБ`.
- `V2 (16 см, ~90–130 м)`: `~150` кирпичей ≈ `4` кластера ≈ `9 КиБ`.
- `V3 (32 см, ~130–150 м, Root Page)`: `~25` кирпичей = **`1` корневой кластер** ≈ `1,5 КиБ`.
- **Итого вся 4-уровневая воксельная пирамида ели: `~520 КиБ` (~9 сжатых страниц 64 KiB)**!

### 4.3. Офлайн-построитель DAG и бесшовный переход `3D ↔ Voxels`

1. **Изоляция коры и листвы:** `buildFoliage` (этап 1) упрощает треугольные кластеры обычным способом (ствол/ветви — треугольный DAG до грубых уровней; листва — до естественного порога остановки edge-collapse, когда дальнейшее слияние рёбер ломает границы/площадь).
2. **Генерация `V0` из исходной L0-геометрии листвы** (не из упрощённой, чтобы не накапливать ошибку!):
   - Разбиваем объём кроны на решётку `voxelSize0 = 4 см` (настраивается параметром `VoxelBuildOptions::baseVoxelSizeCm`, по умолчанию `4 см` для хвойных и `5–6 см` для широколиственных).
   - Для каждого треугольника листвы (L0) сэмплируем поверхность (или консервативно растеризуем в 3 ортогональных проекциях на подсетку `4×4×4` внутри вокселя), накапливая на воксель:
     - `areaSum`, 3-осевые проекции покрытия `(covX, covY, covZ)` по формуле Beer-Lambert,
     - взвешенное линейное альбедо (с выборкой текстуры материала в UV, включая UV-тайлинг и вершинный цвет),
     - взвешенную нормаль (с учётом Crown Normal Transfer) и суммарную длину нормали `|Σ area·N|` для **Toksvig-дисперсии** $\sigma^2 = \max(0, \frac{1 - \|\bar{N}\|}{\|\bar{N}\|})$,
     - взвешенный `Crown Openness` (`COLOR_0.a`),
     - гистограмму весов костей `Skin` → выбор `boneId` кирпича по максимальному суммарному весу площади.
   - Бинаризация `4×4×4` кирпича: сортируем воксели кирпича по `cov` и активируем топ-$K$ вокселей так, чтобы проекционное покрытие кирпича совпадало с эталонным покрытием L0-треугольников (исключает и дыры, и раздувание).
3. **Иерархическая свёртка `V0 → V1 (8 см) → V2 (16 см) → V3 (32 см)`:**
   - Группируем кирпичи по Morton-коду (пространственно компактные блоки до `64` кирпичей, стараемся держать единую ветку/кость в одном кластере для локальности кэша `treePosesRaw[]`).
   - В `ClusterLod::Group`:
     - Терминальные треугольные группы листвы больше не имеют `errorCm = +∞` — вместо этого они переходят в `parentGroup` с `errorCm = voxelSize0 * kVoxelErrorFactor` (калибровка `kVoxelErrorFactor ≈ 1.0`, чтобы переключение на `V0` происходило строго когда `1 воксель ≈ 1,0–1,2 px`!).
     - Аналогично `V0 → V1` при `errorCm = voxelSize1`, `V1 → V2` при `voxelSize2`, `V2 → V3` при `voxelSize3`, и `V3` завершается терминальной группой `errorCm = +∞` (лежит в Root Page вместе с грубым стволом).
   - **Монотонность DAG (`parent.errorCm > refined.errorCm`) и покрытие 100 % объёма:** на стыке с треугольными кластерами группа `G_tr_to_v0` объединяет пространственно-соответствующий блок треугольных кластеров и заменяющие их кирпичи `V0` с общей сферой `Group::bounds` — поэтому **в любой точке обзора нет ни дыр, ни двойной отрисовки**!

### 4.4. Вычислительный растеризатор `vis_voxel_raster.comp` (Vulkan + Metal)

- **Вход:** очередь `VisBuffer-Voxel` (новый срез в `visIndexLists[]`, счётчики и `dispatchIndirect` в `visDrawIndirect[]`, заполняемый из `cluster_bvh_eval.comp`, `cluster_page_cull.comp` и `vis_hiz_retest.comp` при `(cFlags & CLUSTER_FLAG_VOXEL) != 0u`).
- **Организация workgroup:** `local_size_x = 64` — **1 workgroup = 1 воксельный кластер (`<= 64` кирпичей)**, 1 поток обрабатывает 1 кирпич (`brickIdx = gl_LocalInvocationID.x`).
- **Пошаговый алгоритм (для каждого кирпича):**
  1. Декодировать заголовок кирпича (`occMask`, `bx/by/bz`, `boneId`). Если `occMask == uvec2(0)`, выход.
  2. Собрать матрицу кирпича в мировых координатах:
     - Если `rigPoseRef != 0 && boneId != 0xFFF`, прочитать `TreePose` один раз (`visPullTreePose(meta.x + boneId)`) и получить `M_world = instMat * poseMat`.
     - Перевести `M_world` в пространство кирпича `[0..4]^3` (единичный воксель = `1.0`, сдвиг = `brickOriginCm`, масштаб = `voxelSizeCm`).
  3. Спроецировать 8 углов OBB кирпича `[0..4]^3` в экранные координаты `[minX, maxX] × [minY, maxY]` и `minZ`.
  4. **Отсев на уровне кирпича:** frustum, `minZ > 1.0`, и быстрый тест против `zbufferTex` (для малых кирпичей).
  5. **Выбор ветки растеризации по экранному размеру кирпича (`wPx × hPx`):**
     - **Fast Path A (`wPx <= 2 && hPx <= 2`, ~70 % дальних/средних кирпичей):**
       - Проецируем центр тяжести занятых вокселей (или проверяем `1..4` покрытых пикселя одним лучом); если луч попадает в занятый воксель (или при `<= 1 px` берём `minZ` ближайшего занятого угла), пишем `visId = ((visClusterIdx + 1u) << 7u) | (1u << 6u) | (brickIdx & 0x3Fu)` через `atomicMax(visBuf64)` (Vulkan) или 2-pass `visDepth32`/`visSwId32` (Metal).
     - **Fast Path B (`2 < max(wPx, hPx) <= 12 px`, основной средний план):**
       - Инвертируем аффинную `3×3` матрицу кирпича (ортонормальный поворот + равномерный масштаб `voxelSizeCm` → инверсия стоит `1` транспонирование + `1` умножение на `invVoxelSize`!).
       - Для каждого пикселя `(px, py)` в `[minX..maxX] × [minY..maxY]`:
         - Сначала ранний тест глубины `minZ <= zbufferTex[px, py]` и `minDepthKey > (visBuf64[pixIdx] >> 32)` (экономит 100 % DDA за уже нарисованными стволами/кронами!).
         - Вычисляем луч камеры в локальном пространстве кирпича `[0..4]^3`, пересекаем со слэбом `[0, 4]^3` (`tEnter, tExit`).
         - Запускаем **безусловный Amanatides-Woo 3D DDA** (максимум **`10` шагов** по решётке `4×4×4`, проверка бита в регистрах `occMask.x / occMask.y`, **`0` обращений в память**!).
         - При первом попадании в установленный бит: вычисляем точный `hitWorldPos` на входе в воксель → `hitDepth = clipZ / clipW`, пишем `(depthKey << 32) | visId` через `atomicMax`.
     - **Fallback Path C (`max(wPx, hPx) > 12 px`, редкий случай: стриминг не успел подгрузить 3D-страницу вблизи):**
       - Складываем индекс крупного кирпича в `shared uint sBigBricks[64]` и после `barrier()` обрабатываем его **кооперативно всей workgroup (64 потока по пикселям AABB)**, чтобы исключить warp-divergence на одном потоке!
- **Паритет Apple Metal:** точно как `vis_sw_raster.comp`, шейдер компилируется в 3 варианта: `-DVISBUF_64` (Vulkan), `-DVISBUF_32_DEPTH` и `-DVISBUF_32_ID` (Metal). При `VISBUF_32_ID` пиксели, не совпавшие по `visDepth32[pixIdx]`, пропускаются до DDA!

### 4.5. Материальный resolve в `vis_resolve.frag` (0 текстурных выборок!)

В `vis_resolve.frag` (ветка активна в `VIS_RESOLVE_FOLIAGE`, `VIS_RESOLVE_HEAVY` и fullscreen fallback):
1. После чтения `visPayload[visClusterIdx]` читаем `cFlags` из заголовка кластера (`clusterPageWords[clWord + 10u] >> 28u`).
2. Если `(cFlags & CLUSTER_FLAG_VOXEL) != 0u`:
   - `brickIdx = primId` (`0..63`).
   - Читаем 6 слов заголовка кирпича (`occMask`, `bx/by/bz`, `boneId`, `baseAlbedo`, `baseOpenness`, `baseNormalOct`, `roughnessToksvig`, `albedoSpread`, `voxelAttrStart`).
   - Восстанавливаем `worldPos` из `(gl_FragCoord.xy, gl_FragDepth)` через `scene.viewProjectInv` (или `invViewProj`), переводим в локальное пространство кирпича `[0..4]^3` и сдвигаем на `+0.015 * localRayDir` вдоль луча внутрь вокселя → `(ix, iy, iz) = clamp(ivec3(floor(pLocal)), 0, 3)`, `vIdx = ix | (iy << 2) | (iz << 4)`.
   - Если бит `vIdx` установлен в `occMask`: читаем 16-битный атрибут по `rank = voxelRank(occMask, vIdx)` → получаем точные `voxelNormal`, `voxelAlbedo`, `voxelOpenness`. Если на касательном ребре случился 1-ULP промах — берём `baseNormal / baseAlbedo / baseOpenness` кирпича (0 артефактов, 0 чёрных пикселей!).
   - Трансформируем `voxelNormal` в мировые координаты через `instMat * curBonePose`.
   - Записываем G-Buffer:
     - `outDiffuse.rgb = voxelAlbedo` (линейный/sRGB согласно конвенции `vis_resolve.frag`),
     - `outNormal = encodeNormal(worldNormal)`,
     - `outOrm = vec4(1.0, roughnessToksvig, translucency, gbufCrownShadeCode(crownShade(voxelOpenness)))`,
     - флаги `GBufFoliageBit` и `GBufCrownBit` в `outDiffuse.a` (идентично треугольным деревьям!),
     - `outMotion`: вычисляем `prevWorldPos = prevInstMat * prevBonePose * localPos` (1 матрица `meta.y + boneId`) → точные векторы движения для TAA и Motion Blur!
   - **Количество текстурных чтений в resolve для воксельных пикселей: `0`!**

### 4.6. Тени VSM (`vsm_voxel_raster.{mesh,vert,frag}`) и RT Proxy-BLAS

- **VSM (`vsm.pageData` — аппаратный Z-буфер):**
  - В `cluster_bvh_eval.comp` / `cluster_page_cull.comp` (`-DVSM`):
    - Для `ClusterFlagVoxel` кластеров на `sunMip >= 2` используем удвоенный порог `lodPx * 2.0`, чтобы дальние страницы VSM получали только `1–5` грубых воксельных кластеров на дерево.
    - Выжившие пары `(instanceId, pagedMeshletId, bucketId, vsmEntry)` пишутся в `vsmVoxelClusters[]` / `vsmVoxelInd[]` (и учитываются в `vsm_page_prepare.comp`, чтобы грязные динамические страницы очищались/восстанавливались так же, как для `vsmDispClusters`).
  - Графический проход `vsm_voxel_raster.{mesh,vert}` + `vsm_voxel_raster.frag` выполняется внутри существующего render pass `pageData` (для `MS=1` — mesh shader, 1 WG = 1 кластер, 1 биллборд-квад / 2 треуг. на кирпич; для `MS=0` — vertex shader, `brickCount * 6` вершин, идентично `vsm_disp_raster`):
    - Если размер проекции кирпича в VSM-текселях `<= 2×2` → фрагментный шейдер не запускает DDA и пишет глубину передней поверхности кирпича (`0` ветвлений, аппаратный Z-тест).
    - Если `> 2×2` текселей (ближние `mip 0` страницы) → 10-шаговый ортографический 3D DDA по `uvec2 occMask` в регистрах, `discard` при промахе, `gl_FragDepth = hitDepth` при попадании.
- **RT Proxy-BLAS (`decodeRootProxyGraph`):**
  - При декодировании корневых страниц в [`clusterpagepool.cpp:117`](../../../OpenGothic/common/graphics/clusterpagepool.cpp#L117):
    - Обычные треугольные кластеры (ствол и главные ветви) декодируются как раньше.
    - Для корневых воксельных кластеров (`V3`, `voxelSize = 32 см`, `~25` кирпичей на ель) выполняется детерминированный **greedy meshing** внешних граней занятых вокселей (`32 см` или укрупнённых `2×2×2` блоков `64 см`) → `~400–600` **100 % непрозрачных** треугольников с усреднённым цветом/нормалью кроны.
    - Материал прокси-кроны помечается **непрозрачным** в RT-сцене (`0` `any-hit` шейдеров в `GI-Trace`, `GI-Lighting` и `Reflections`!).

### 4.7. Откатный флаг и совместимость

- Единый переключатель **`OPENGOTHIC_NANITE_VOXELS=0|1`** / `[INTERNAL] naniteVoxels=1` (`env > ini`, по умолчанию `1` после приёмки V4).
- При `naniteVoxels=0` кукер и рантайм работают на чистом треугольном пути `.clod` v4 / штатном контенте без изменения существующих сцен и ассетов.

---

## 5. Расчётный бюджет производительности (`1 024` ели, RTX 3080, `2560×1440`)

| Проход GPU (`perf-trees.bench`, `view-1/2/5`) | Текущая база (`45k AlphaTest`, `9b0ed5669`) | Прогноз **Nanite Voxels** (`3D + Voxels + D6.6`) | За счёт чего |
|---|---:|---:|---|
| `VisBuffer-HW-AlphaTest` | **2,49–4,98 мс** | **0,00 мс** | Полный отказ от `AlphaTest` на деревьях |
| `VisBuffer-HW` + `SW` (3D иглы `< 25 м` + стволы) | 0,40–0,60 мс | ~1,0–1,4 мс | Ближние 15–20 деревьев в 3D (100 % Early-Z + Hi-Z) |
| **`VisBuffer-Voxel`** (кирпичи `25–150 м`) | — | **~0,4–0,7 мс** | ~12–15k воксельных кластеров, 10-шаговый DDA в регистрах, 0 текстур |
| `VisBuffer-Resolve` | 1,07–1,08 мс | **~0,7–0,8 мс** | 0 текстурных выборок для воксельных пикселей |
| `VSM-rendering` | 1,12–1,37 мс | **~0,5–0,8 мс** | 0 `AlphaTest`, `2×` грубый VSM LOD на `mip ≥ 2`, `VsmCache` |
| `GI-Trace` + `GI-Lighting` | 2,16–2,29 мс | **~1,2–1,5 мс** | Непрозрачный greedy-meshed RT Proxy-BLAS (`~500` треуг., 0 `any-hit`) |
| Прочие проходы (`DirectSun`, `Grass`, `Post`, `Ambient`...) | ~5,0–6,5 мс | ~5,0–6,0 мс | Неизменны (часть уже ускорена в 7.1) |
| **Итого GPU P50 (`2560×1440` натив)** | **12,4–17,1 мс** | **~8,5–10,5 мс** *(~7,5–9,0 мс с 7.3a Async)* | **`−4,5…−7,0 мс`** и качественный скачок картинки! |
| **Итого GPU P50 (`TAAU 0.5 → 1440p`)** | ~6,0–7,0 мс | **~4,5–5,5 мс** (`> 180 FPS`) | Запас под 120 FPS даже в самом густом лесу |
| **VRAM** | `5 584 МиБ` | **≤ `5 584 МиБ`** (`~+0,5 МиБ`/породу в pool) | Меньше BLAS-памяти в RT-сцене перекрывает `+0,5 МиБ` страниц |

---

## 6. Критерии приёмки и поэтапный план (V1–V5)

### Критерии приёмки (Acceptance Gates)

1. **Корректность формата и детерминизм (V1):**
   - Побитовый детерминизм `.clod` v5 (`ClusterPages::digest64` идентичен на ARM64 и x86-64).
   - 0 дыр и 0 двойной отрисовки на всех срезах `selectCutBvh` (треугольники ↔ `V0 ↔ V1 ↔ V2 ↔ V3`), 100 % соблюдение `parent.errorCm > refined.errorCm`.
   - Офлайн-отклонение просвета кроны `V0..V3` от эталонной 3D-ели: **`≤ 1,0 п.п.`**, сдвиг линейного альбедо: **`≤ 0,5 %`**.
2. **Паритет Vulkan и Apple Silicon Metal (V2–V3):**
   - Синтетический GPU-контракт (`gothic-mesh-impostor-test --gpu` / новый тест вокселей): `vis_voxel_raster` (Vulkan 64-bit vs Metal 32-bit 2-pass) и `vis_resolve` (voxel vs reference CPU raycast) — **`MAE ≤ 0,5/255`**, `0` потерянных пикселей на швах кирпичей, `OPENGOTHIC_MS=1` и `=0` PASS.
   - `scripts/engine_layers.py check --base origin/main --strict` = `0` нарушений; `scripts/debt.py check` = PASS; `TAA=0` паритет на существующих невоксельных сценах (`highpoly-nanite`) **`MAE = 0`**.
3. **Ветер, VSM и RT-GI (V3):**
   - При максимальном ветре (`84,75 см` отклонения у ели) 0 разрывов между стволом и воксельной кроной, 0 клиппинга Hi-Z/VSM-границ, точные `motionVectors` (`0` двоения TAA).
   - Нет световых/теневых провалов в `VSM` и `RT-GI` под кроной; `GI-Trace + GI-Lighting` ниже карточечной базы минимум на **`−0,5 мс`**.
4. **Пилот 1 024 елей и приёмка вида пользователем (V4):**
   - `perf-trees.bench` (`2560×1440` RTX 3080, натив): **`VisBuffer-HW-AlphaTest = 0,00 мс`**, суммарный GPU P50 на `view-1/2/5` ниже карточечной базы (`17,1 мс`) минимум на **`−4,5 мс`** (цель `≤ 10,5 мс` натив / `≤ 5,5 мс` при TAAU `0.5`).
   - Визуальная приёмка пользователем по серии кадров и короткому клипу облёта/отхода:
     - ближний план (`3–15 м`, 3D-иглы + Crown Normal Transfer + AO),
     - зона перехода (`20–35 м`, стык `3D ↔ V0` без скачка цвета/просвета/нормали),
     - средний план (`50–120 м`, объёмная воксельная крона в ветре и тенях VSM),
     - стык с импостором (`140–170 м`, `V3 ↔ D6.6`).

### Поэтапный план и бюджет прогонов

| Этап | Содержание | Проверки и бюджет `ryzen-win` / `gq` |
|---|---|---|
| **V0. Исследование и спецификация** *(текущий PR)* | Эталоны UE 5.6/5.7, аудит OpenGothic, бинарный формат `.clod` v5, алгоритмы GPU и критерии приёмки | **0 прогонов / 0 мин** (только документы) |
| **V1. Офлайн-вокселизатор и `.clod` v5** | `ClusterLod::buildFoliageVoxels`, `ClusterFlagVoxel` в `ClusterPages`, `.clod` v5 в `MeshClusterLod`, `decodeRootProxyGraph` (greedy-meshed RT proxy), `content-convert cook-tree-clod --voxels`, CPU-тесты покрытия/тона/детерминизма | **0 прогонов Ryzen / 0 мин** (сборка и unit-тесты на Mac + CI) |
| **V2. `VisBuffer` Voxel Rasterizer + Resolve** | Маршрутизация `VisBuffer-Voxel` (`cluster_bvh_eval`, `cluster_page_cull`, `vis_hiz_retest`), `vis_voxel_raster.comp` (`VISBUF_64` + Metal `32_DEPTH/32_ID`), воксельная ветка в `vis_resolve.frag`, `OPENGOTHIC_NANITE_VOXELS=0\|1`, синтетический GPU-тест на Metal и Vulkan | **1 прогон Ryzen / ≤ 3 мин** (валидация Vulkan 64-bit на RTX 3080; Metal тесты на Mac) |
| **V3. Костяной ветер, `VSM` и RT Proxy-BLAS** | `TreePose` + `motionVectors` в `vis_voxel_raster`/`vis_resolve`, очередь `vsmVoxelClusters[]` + `vsm_voxel_raster.{mesh,vert,frag}` + `vsm_page_prepare.comp`, непрозрачный RT Proxy-BLAS, проверка `VsmCache` и `GI-Trace` | **2 прогона Ryzen / ≤ 6 мин** (сверка теней/ветра/GI на RTX 3080; паритет Metal на Mac) |
| **V4. Пилот AAA-ели и бенч `perf-trees` (1 024 ели)** | Апгрейд генератора ели (3D-иглы + Crown Normal Transfer + запечённое глубинное AO + per-instance тон), сборка `fir-a.clod` v5, A/B-замер `perf-trees.bench` (`45k AlphaTest` vs `3D+Voxels+D6.6`), съёмка ближних/средних/дальних кадров и клипа переходов для приёмки пользователем | **4 прогона Ryzen / ≤ 12 мин** (2× A/B таймингов + 1× `TAA=0` паритет + 1× клип/кадры) |
| **V5. Тиражирование на 7 оставшихся пород** *(после приёмки V4)* | Высокая ель, группы елей, дуб (широколиственная калибровка `voxelSize`), малое лиственное, полуголое, мёртвое, саженец | Отдельный бюджет после приёмки пилотной ели |
