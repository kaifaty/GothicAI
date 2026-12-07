# Nanite Фаза 3 — Геометрический дисплейсмент (Nanite Tessellation) и кэш статических страниц VSM

План: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md#фаза-3--геометрический-дисплейсмент-nanite-tessellation-и-кэш-vsm)  
Предыдущая фаза: [`reports/engine/2026-12-07-nanite-phase2/README.md`](../2026-12-07-nanite-phase2/README.md)

## Цель и критерии приёмки

- **Архитектурная цель игры:** 1 000 000 индивидуальных NPC при 120 FPS (**8,33 мс** на полный кадр) без видимых упрощений и со 100 % побитовым паритетом симуляции.
- **Бюджеты подсистем Фазы 3 (отдельно от цели 8,33 мс на полный кадр, `2560×1440` на RTX 3080 Vulkan):**
  - **Доплата геометрического дисплейсмента (Шаг 3.2):** `≤ 0,45 мс` в 1440p на брусчатке и кирпичных стенах при целевом шаге микротреугольника `1,5–2,0 пкс` (укладывается в общий бюджет геометрии статики `≤ 2,10 мс` поверх `1,006 / 0,785 / 1,094 мс` VisBuffer из Фазы 2.3).
  - **VSM-тени с кэшем статических страниц (Шаг 3.3):** `≤ 0,80 мс` при неподвижном солнце (против `~3–4 мс` при перерисовке всех страниц каждый кадр на `highpoly-84m`).
  - **Память:** `0` роста `InPageCluster` (остаётся 64 Б, 1 кэш-линия), `0 %` оверхеда на гладких кластерах без разрыва нормалей, `+16 бит/верш.` только на кластерах с хард-эджами/швами.
- **Обязательные инварианты:**
  1. **0 ложных отсечений:** при `maxDisplacement = 10 см` ни один смещённый треугольник не отсекается frustum / Hi-Z / 2-pass `prevHiZ` / VSM на краях экрана, углах и у границ окклюдеров.
  2. **0 трещин на швах:** на 90° углах стен, UV-швах, стыках материалов, стыках кластеров, смешанных LOD-срезах и 64-метровых стыках чанков `.wcb` совпадающие вершины получают побитово идентичную гладкую позиционную нормаль смещения.
  3. **0 мерцания («кипения»):** симметричная функция фактора деления ребра `tessEdge(vA, vB)` (зависит только от концов ребра и камеры) + мип-выборка высоты в шаге 3.2.
  4. **Обратная совместимость:** существующие `.clod` v3 и `.wcb` v7 на диске продолжают читаться без обязательного перепекания; флаг `OPENGOTHIC_DISPLACEMENT` / `[INTERNAL] displacement` изолирует рантайм-путь.

---

## Исследование эталонов и аудит кода движка (перед реализацией)

### Эталонные решения и типовые ловушки

1. **UE 5.3–5.4 Nanite Tessellation (Karis et al., SIGGRAPH 2023–2024) и D3D12 Displacement Micro-Maps (DMM):**
   - Классическая аппаратная тесселяция (`HS/DS` / `tesc/tese`) не используется: несовместима с Mesh Shaders и SW-растеризатором, резко теряет утилизацию на микротреугольниках `< 4 пкс`. В OpenGothic `main.tesc`/`main.tese` оставлены исключительно под волны воды Герстнера.
   - **Водонепроницаемое дробление (Tessellation Table):** для каждого ребра `(A, B)` считается целочисленный фактор `1..8` как симметричная функция только от `(posA, posB, camPos, projScale)` с привязкой порядка `(min(A,B), max(A,B))`, чтобы оба смежных треугольника получали побитово одинаковое число сегментов и побитово одинаковые барицентрические узлы.
   - **Ловушка №1 — разрыв углов и UV-швов:** смещение по нормали затенения (`v.normal`) на 90° углу стены разводит две совпадающие вершины в перпендикулярных направлениях (щель `sqrt(2) * maxDisp`, т.е. `14,1 см` при `maxDisp = 10 см`). Решение — единая гладкая позиционная нормаль (angle-weighted average, Thürmer & Wüthrich 1998), инвариантная к диагональной триангуляции плоских граней.
   - **Ловушка №2 — дрейф нормали на смешанном LOD-срезе:** если считать гладкие нормали отдельно для каждого уровня DAG, то заблокированная вершина на границе между кластером L0 и кластером L1 получит слегка разные нормали. Решение — каноническая таблица по квантованной решётке L0 (`QuantPosKey` на том же `positionStep`, что и `ClusterPages`), а для новых внутренних вершин `level > 0` — накопление по их уровню; для `.wcb` — глобальный проход по сшитому миру `worldchunkcook.cpp`.
   - **Ловушка №3 — ложный frustum/Hi-Z culling на краях и углах:** нерасширенная сфера кластера (даже если вершина выезжает всего на `4–10 см`) срезается плоскостью фрустума или Hi-Z у края экрана и за углами. Расширение радиуса сферы на `maxDisplacement = scale_cm * max(center, 1 - center)` математически гарантирует включение по неравенству треугольника `|P' - C| <= |P - C| + |d| <= R + maxDisp` для любого направления нормали.
   - **Ловушка №4 — двойной рельеф со стыком POM:** одновременный геометрический дисплейсмент и `parallax.glsl` на `0..8 м` удваивают смещение. В шаге 3.3 POM плавно гасится там, где активен геометрический дисплейсмент, и подхватывает рельеф на `fade_start_cm..fade_end_cm` (`8–16 м`).
   - **Ловушка №5 — VSM-перерисовка статики:** в `renderer_vsm.cpp` сейчас `vsmClear` + `vsmAllocPages` перерисовывают все активные страницы VSM каждый кадр (`~3–4 мс` на `highpoly-84m`). Разделение на кэшируемый статический слой и динамический слой (инвалидация по сдвигу направления солнца сверх порога / смене чанка / dirty-флагу) в шаге 3.3 выводит VSM в бюджет `≤ 0,80 мс`.

### Аудит текущего состояния кода (после Фазы 2.3, PR #2108)

- **Формат сжатых страниц (`OpenGothic/common/graphics/mesh/clusterpages.{h,cpp}`, `cluster_page_decode.glsl`):**
  - `InPageCluster` занимает ровно `64` байта (1 кэш-линия); поле `colorBitsAndStride` имеет 4 бита `clusterFlags` (`bits 28..31`), из которых занят только бит 0 (`ClusterFlagGreyRgb = 1u`).
  - Бит 1 (`ClusterFlagSmoothNormal = 2u`) идеально подходит для опционального хранения 16-битной октаэдральной гладкой нормали (`oct8x2`) в хвосте битовой записи каждой вершины (`vertexBitStride += 16`):
    - **0 байт оверхеда** на гладких кластерах (когда `octSmooth == octShading` у всех вершин).
    - **Полная обратная совместимость** со всеми существующими `.clod` v3 и `.wcb` v7 файлами (`ClusterFlagSmoothNormal == 0` → `smoothNormal = shadingNormal`).
    - Короткий путь при равенстве всех нормалей затенения в `qPos` сохраняет авторские гладкие нормали без дрейфа.
- **Материалы и GPU-бакеты (`resources_textures.cpp`, `material.{h,cpp}`, `drawbuckets.{h,cpp}`, `scene.glsl`):**
  - `BucketGpu` сейчас занимает `160` байт; `extraFlags` (`BK2_*`) использует биты `0..5` (`BK2_STREAM_BED`, `BK2_AQUATIC_*`, `BK2_DETAIL_NORMAL`, `BK2_SHEEN`), биты `6..31` свободны.
  - Расширение `BucketGpu` на 16 байт (`160 → 176`, выравнивание `std140` сохранено) полями `dispScaleCm`, `dispMaxCm`, `dispParams` (упакованные `center` + `maxSubdiv`), `dispFadePacked` (упакованные `fadeStartCm` + `fadeEndCm`) + флаги `BK2_DISPLACEMENT`, `BK2_DISPLACEMENT_AO`, `BK2_DISPLACEMENT_TEX` позволяет одному материалу одновременно нести и `parallax`, и `displacement` без конфликта слотов (требование шага 3.3). При отдельной `height`-карте используется существующий bindless-слот `fringeTex` (по образцу `detail_normal`).
- **GPU-куллинг (`cluster_bvh_traverse.comp`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`, `visibility_pass.comp`, `vsm_cull_meshlets.comp`):**
  - Все 4 постраничных шейдера уже имеют `bucket[inst.bucketId]` и `fatnessPad` (добавляется к `bounds.w` после `* objScale`). Подключение `bucket[inst.bucketId].dispMaxCm` к `fatnessPad` единым образом расширяет сферы кластеров, BVH-узлов, `prevHiZOccluded`, Pass-2 retest, streaming feedback и VSM для `.clod` и `.wcb`, включая изменения `materials.json` без перепекания `.clod`.
  - Для непостраничных мешей и `visibility_pass.comp` / `vsm_cull_meshlets.comp` применяется проверенный паттерн `FoliageTree::travel`: расширение `bx.bbox[0..1]` и `cluster.r` (с сохранением базового `bx.bboxRadius`, чтобы `vsm_cull_meshlets.comp` автоматически учёл `pad = cluster.sphere.w - bboxRadius`) и `+ bucket.dispMaxCm` для ландшафтных кластеров.

---

## Разбивка по шагам Фазы 3

1. **Шаг 3.1 (завершён, PR #2111):** `Displacement::Params` (`common/graphics/displacement.h`), парсинг и строгая валидация блока `"displacement"` в `materials.json` (`orm.a`, `orm.r`, отдельная `height`-карта), `BucketGpu` (`176` Б) + `BK2_DISPLACEMENT*`, гладкие позиционные нормали смещения (`ClusterFlagSmoothNormal = 2u`) в `ClusterPages` / `.clod` / `.wcb` (включая сквозные нормали через 64 м границы чанков в `worldchunkcook.cpp`), офлайн и рантайм расширение bounds на `maxDisplacement` во всех проходах куллинга + CPU/GPU контракты (0 разрывов на углах/швах, 0 ложных отсечений при `maxDisplacement = 10 см` на краях, углах экрана и за Hi-Z).
2. **Шаг 3.2 (завершён):** Таблица watertight микротесселяции (`1..8`), симметричный `dispTessEdge(vA, vB)`, distance-driven мип выборки высоты, запись микротреугольников в VisBuffer (SW + HW Mesh/Vertex Shader) и аналитическое восстановление смещённой геометрии и производных в `vis_resolve.frag`; CPU 512/512 и Metal GPU контракты пройдены (профилирование на `ryzen-win` RTX 3080 — как только стенд вернётся в сеть).
3. **Шаг 3.3 (следующий):** Согласованный стык `displacement -> POM -> normal map` на `8–16 м`, кэш статических страниц VSM солнца (`≤ 0,80 мс` при неподвижном солнце) и depth-only растер ближнего дисплейсмента в dirty-страницы VSM.

---

## Шаг 3.1 — Метаданные материала, гладкие нормали смещения и расширение bounds

### Реализация
- **Метаданные и `materials.json` (`OpenGothic/common/graphics/displacement.h`, `material.{h,cpp}`, `resources.h`, `resources_textures.cpp`, `renderer_settings.cpp`):**
  - Добавлен чистый заголовок `Displacement::Params` (`scale_cm`, `center`, `max_subdiv` `1..8`, `fade_start_cm`, `fade_end_cm`, `source`: `OrmAlpha` / `OrmAo` / `HeightMap`) с методами расчёта консервативного радиуса `maxAbsCm()`, кривой затухания `fadeWeight(distCm)` и битовой упаковки `packParams()` / `packFade()`.
  - Выключатель `OPENGOTHIC_DISPLACEMENT` / `[INTERNAL] displacement` (в шаге 3.1 по умолчанию `0`).
  - Строгий парсинг блока `"displacement"` в `materials.json` (поддерживаются объект, число `scale_cm` и `bool`, переиспользование `orm.a`/`orm.r` или отдельная линейная карта `"height"` через `TextureKind::Orm` + слот `fringeTex`, отбраковка неизвестных ключей, выходов за диапазоны, `fade_end <= fade_start`, конфликтов с `emissive > 0` и `fringeTex`).
  - `BucketGpu` (`drawbuckets.{h,cpp}`, `shader/scene.glsl`) расширен с `160` до `176` байт (`std140`, выравнивание 16 Б): добавлены `dispScaleCm`, `dispMaxCm`, `dispParams`, `dispFadePacked` и флаги `BK2_DISPLACEMENT`, `BK2_DISPLACEMENT_AO`, `BK2_DISPLACEMENT_TEX` (совместим с одновременным `BK_PARALLAX` для шага 3.3).
- **Гладкие позиционные нормали смещения и офлайн-расширение bounds (`clusterpages.{h,cpp}`, `cluster_page_decode.glsl`, `worldchunkbinary.{h,cpp}`, `worldchunkcook.cpp`):**
  - Введён детерминированный `ClusterPages::SmoothNormalAccumulator` (взвешенное по углу треугольника среднее нормалей, инвариантное к диагональной триангуляции; ключ — квантованная решётка `positionStep` с приоритетом L0 для всех заблокированных границ LOD и коротким путём при равенстве нормалей).
  - Кодирование в `ClusterPages` через `ClusterFlagSmoothNormal = 2u` (`InPageCluster::clusterFlags`) и `PageFlagSmoothNormals = 2u` (`InPageHeader::flags`): `16` бит `oct8x2` дописываются в конец записи вершины **только** на кластерах с разрывом нормалей (`0` бит оверхеда на гладких кластерах; `sizeof(InPageCluster)` остаётся `64` байта; 100 % обратная совместимость с существующими `.clod` v3 / `.wcb` v7).
  - В `worldchunkcook.cpp` гладкие нормали считаются по сшитой сетке мира на `DefaultWorldPositionStep`, обеспечивая побитовое совпадение через 64-метровые швы чанков `.wcb`.
  - В `cluster_page_decode.glsl` добавлен `pagedPullVertexSmooth(...)` (единое чтение битового потока).
  - В `ClusterPages::BuildOptions` добавлен `materialMaxDisplacementCm`, расширяющий сферы `InPageCluster::bounds`, `PageHeader::bounds` и всех узлов 4-арного BVH.
- **Рантайм-расширение bounds во всех проходах куллинга:**
  - Постраничный куллинг (`cluster_bvh_traverse.comp`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`): `dispMaxCm` из `bucket[inst.bucketId]` добавляется к `fatnessPad` для всех проверок frustum, Hi-Z, 2-pass `prevHiZ`, Pass-2 retest, streaming feedback и VSM (и для `.clod`, и для `.wcb`).
  - Непостраничные меши и ландшафт (`drawbuckets.cpp`, `drawclusters.cpp`, `visualobjects.cpp`, `visibility_pass.comp`, `vsm_visibility_pass.comp`): расширение `bx.bbox[0..1]` и `cluster.r` (с сохранением базового `bx.bboxRadius` для автоматического `pad` в `vsm_cull_meshlets.comp`).

### Замеры и проверки (2026-12-07, Apple M1 Pro Metal)
- **`gothic-cluster-lod-test`:** PASS
  - Обратная совместимость и 0-бит оверхед на гладкой сетке: прежний побитовый `digest = 0xdd9f85bc5ab1d0c3`, `ratioWcb = 4.0364x`, `ratioClod = 4.36497x`.
  - Контракт `displacement-smooth-normals` (жёсткий 90° блок 20×20 на грань, UV-швы, 2 материала, асимметричная триангуляция, многоуровневый DAG, `maxDisplacement = 10 см`, плюс 90° стык двух чанков `.wcb`): **`smoothClusters = 136`, `zeroOverheadClusters = 27`, `corners = 168`, `maxSeamGap = 0 cm`**; все смещённые на `±10 см` вершины строго внутри сфер кластеров, страниц и листьев BVH; отбраковка битого `vertexBitStride` с `ClusterFlagSmoothNormal` — PASS.
- **`gothic-mesh-impostor-test --gpu` (`3 019` проверок, Apple M1 Pro Metal):** PASS
  - **GPU-контракт `GPU displacement bounds (maxDisp=10 cm)`:** 8 точек за границами фрустума (левый/правый/верхний/нижний края + 4 угла экрана, несмещённая сфера на `4 см` снаружи, со смещением `10 см` на `6 см` внутри) + Hi-Z окклюдер (`4,9 см` перед несмещённой сферой, `5,1 см` позади смещённой вершины) — проверено на GPU BVH и GPU Flat (`dispMaxCm = 0` → `0` кластеров, `dispMaxCm = 10` → `1` кластер во всех `18/18` случаях).
  - **Валидация `materials.json` (`materials.json displacement validation`):** `5` валидных профилей (`orm.a` + совместный `parallax`, `orm.r`, отдельная карта `height.dds`, короткая числовая запись, `false`) + `9` отбракованных невалидных записей — PASS.
  - Существующие регрессии: `GPU VisBuffer parity (r32u-att+sw32)` (`hw`/`sw64` `maeAll = 2,54e-5`), `GPU BVH cut parity` (`8` ракурсов) — PASS.
- **Смежные контракты и статические проверки:**
  - `gothic-vsm-grid-test` (`9 705` пров.), `gothic-island-content-test` (`42 588` пров.), `gothic-island-program-test` (`835` пров., `27` mixed runtime objects checked), `gothic-wcb-contract` (все безбазовые секции: `Independence`, `Second cook`, `Cluster hierarchy`, `Cross-chunk contacts`, `Rejections`, `Index rejections`), `scripts/engine_layers.py` (`0` новых нарушений), `scripts/debt.py check --base origin/main` — PASS.
  - `OpenGothic/tests/material_texture_test.cpp` (включая `vsm_pair_cap_test.h` с `BucketGpu == 176 Б`) скомпилирован без ошибок (`-Wall -Wconversion -Werror`).

---

## Шаг 3.2 — Водонепроницаемая микротесселяция в SW и HW растеризаторах + `vis_resolve.frag`

### Реализация
- **Водонепроницаемая таблица тесселяции (`OpenGothic/common/graphics/displacement.h`, `OpenGothic/shader/materials/vis_displacement.glsl`):**
  - Вместо `tesc/tese` используется замкнутая O(1)-триангуляция на треугольной решётке стороны `N = max(e01, e12, e20) ∈ [1..8]` (`≤ 45` вершин, `≤ 64` микротреугольников — 1-в-1 ложится в 64-поточную группу compute SW и в `max_vertices=64, max_primitives=64` Mesh Shader) с согласованным CCW-снаппингом периметра (`up` вдоль `v0→v1`, `up` вдоль `v1→v2`, `down` вдоль `v0→v2` = `up` вдоль `v2→v0`).
  - Каноническое упорядочивание концов ребра `dispLessPos(a, b)` гарантирует побитовую симметрию `dispTessEdge(A, B) == dispTessEdge(B, A)` (инвариантную к повороту камеры, целевой шаг `OPENGOTHIC_DISPLACEMENT_PX = 1.75` пкс, плавный спад в дальней четверти полосы `fade_start..fade_end`) и побитово идентичную интерполяцию промежуточных вершин на всех смежных рёбрах, углах, кластерах и 64 м швах чанков.
  - Мип-уровень выборки высоты (`dispSampleOffsetCm`, трилинейный `textureLod`) зависит строго от мировой позиции вершины, камеры и `uvScale` материала (не от длин рёбер треугольника), исключая трещины на общих вершинах разноразмерных треугольников.
- **Двухэтапный GPU-конвейер (`clusterpagepool.cpp`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`, `vis_disp_split.comp`, `vis_disp_sw_raster.comp`, `vis_disp_hw_raster.vert`, `visbuffer.{h,cpp}`, `shaders.{h,cpp}`, `renderer.cpp`, `renderer_settings.cpp`):**
  - Кластеры с `BK2_DISPLACEMENT` в пределах `minDist < fadeEndCm` (при активном `OPENGOTHIC_DISPLACEMENT=1`) направляются в очередь дисплейсмента `visIndexLists[2*visCap..]` (`visDrawIndirect[14]` / `[20..22]`). Вне `fadeEndCm` и при `OPENGOTHIC_DISPLACEMENT=0` накладных расходов нет (пулы патчей выделяются лениво только при включённом дисплейсменте).
  - `vis_disp_split.comp` (1 группа на кластер) считает `(e01, e12, e20)` на каждый базовый треугольник, пишет 8-байтный `uvec2(visClusterIdx, primId | e01 | e12 | e20)` в `visDispPatches[]` (до 262 144 патчей, монотонный аллокатор через Pass 1 и Pass 2 2-pass Hi-Z) и распределяет патчи между SW (`vis_disp_sw_raster{64,32_depth,32_id}.comp`) и HW (`vis_disp_hw_raster.{mesh,vert}` + прежний `vis_hw_raster*.frag` без изменений).
  - Кодирование в 32-битный `visId`: бит 31 (`VIS_ID_DISPLACED_BIT = 0x80000000u`) отличает смещённый микротреугольник от обычного, биты `7..30` несут `patchIdx + 1`, бит 6 — `frontFacing`, биты `0..5` — `microTriId ∈ [0..63]`.
- **Аналитический resolve (`OpenGothic/shader/materials/vis_resolve.frag`):**
  - На обычных пикселях (`(visId & VIS_ID_DISPLACED_BIT) == 0`) код не меняется (`0` лишней работы).
  - На смещённых пикселях (`#if defined(MATERIAL_MAPS)`) восстанавливает ровно 3 смещённые вершины микротреугольника той же `dispEvalGridAttr` + `dispSampleOffsetCm`, подаёт их в штатные `visInterpolation` / `visQuadDerivative` (точные экранные производные `dpdx`/`dpdy`/`duvdx`/`duvdy`, `gl_FragDepth`, motion vectors, SpecularAA), а для материалов без карты нормалей (`(bFlags & BK_NORMAL) == 0`) вычисляет геометрическую нормаль микротреугольника для честного освещения рельефа.

### Замеры и проверки (2026-12-07, Apple M1 Pro Metal)
- **`gothic-cluster-lod-test`:** PASS
  - Контракт `displacement-microtess-table`: точное целочисленное доказательство (знаменатель `LCM(1..8) = 840`) по **всем `512/512` комбинациям `(e01, e12, e20) ∈ [1..8]^3`** — `0` перевёрнутых треугольников, точная площадь `1/2`, 100 % многообразие внутренних рёбер, точное покрытие границ без T-стыков, `maxVerts = 45`, `maxMicroTris = 64`.
- **`gothic-mesh-impostor-test --gpu` (`3 032` проверок, Apple M1 Pro Metal):** PASS
  - **GPU-контракт `GPU displacement micro-tess (90-deg cube, scale=18 cm)`** (повёрнутый жёсткий 90° куб `.clod` v3 с `ClusterFlagSmoothNormal` и узорчатой DXT5 `disp-orm.dds` с полной цепочкой мипов):
    - Рост 3D-силуэта: `flatPix = 7 782` → **`hwPix = 9 366`, `swPix = 9 366`** (`+1 584` пкс / `+20,4 %`, строго одинаково на HW и SW).
    - Трещины / просветы неба на гранях, кластерных швах и 90° углах: **`0` на HW, `0` на SW, `0` при повороте камеры**.
    - Паритет HW vs SW микротесселяции: **`MAE = 0,000173 / 255` (`max = 1`)**.
    - Рельефное затенение смещённых микротреугольников: `lumaVar = 719,9 → 727,0` (HW и SW).
    - Спад за `fade_end_cm` (`20 м > 16 м`): **`farFadeMae = 0,000000` (`max = 0`)**.
    - Регрессия `DISPLACEMENT=0`: `GPU VisBuffer parity` (`maeAll = 2,54e-5`), `GPU BVH cut parity`, `GPU displacement bounds` — PASS.
- **Смежные контракты:** `gothic-vsm-grid-test`, `gothic-island-content-test`, `gothic-island-program-test`, `scripts/engine_layers.py`, `scripts/debt.py check --base origin/main` — PASS.
- **Ограничение замера:** на момент завершения шага 3.2 `ryzen` / `ryzen-win` недоступны по SSH, поэтому профилирование RTX 3080 1440p (`≤ 0,45 мс`) и клип движения под TAA на `highpoly-84m` выполнятся при возвращении стенда в сеть.

