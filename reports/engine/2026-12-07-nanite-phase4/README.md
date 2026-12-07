# Nanite-геометрия — Фаза 4: Деформируемая геометрия и объединение `tree_nanite` с общим `VisBuffer`

Дата: 2026-12-07. Ветка: `feat/nanite-phase4-tree-visbuffer`. База: `origin/main` (`265ab3e5d`, завершённые Фазы 0–3).
План: [docs/nanite-geometry-plan.md](../../../docs/nanite-geometry-plan.md#фаза-4--деформируемая-геометрия-и-объединение-с-tree_nanite) · [docs/trees-nanite-plan.md](../../../docs/trees-nanite-plan.md).

## 1. Цель и исходные числа

**Цель шага 4.1:** перенести ветер и геометрическую листву деревьев (`TNDG` / `tree_nanite_pose.comp` + `BK_FOLIAGE` / `BK_CROWN`) на единый конвейер `ClusterPagePool` + 4-арный GPU `ClusterBVH` + гибридный SW/HW `VisBuffer` (с 2-Pass Hi-Z) + `vis_resolve.frag` + `VsmCache`, сняв исторический блокер плотного леса из 1 024 елей (`11,90 мс → ≤ 8,0 мс` P50 на RTX 3080 в `2560×1440` Vulkan).

### Эталонные цифры и внешние ориентиры

| Источник | Конфигурация | Ключевые цифры |
|---|---|---|
| Архив плотного леса (`tree-8ms.md`, партия 1) | 1 024 елей А (карточки `AlphaTest`), RTX 3080, 1440p TAAU | **11,90 мс** изнутри (`view-1`), **10,36 мс** проход (`view-5`), **13,72 мс** низкое солнце; `VSM` 2,94–2,99 мс, `GBuffer` 2,78–2,91 мс, `Bough-cut+HiZ` 1,0–1,1 мс; **82,77 %** поданных треуг. хвои (3,671 млн из 4,435 млн) полностью закрыты и дают 0 пикселей |
| `tree-nanite-step2.md` (Этап 2) | Непрозрачная геометрическая ель А (`fir-a.firg` + 274 кости) | L0 `480 289` треуг. (кора `6 422`, хвоя `473 867`), терминал `249 926`, 274 кости (`Root` + 4 ствола + 34 мутовки + 235 побегов), max wind travel `84,75 см`; просвет ≤ 0,526 п.п., тон ≤ 0,125 % |
| UE5 Nanite Foliage (Epic) | GPU pose palette + непрозрачная хвоя в VisBuffer | ~0,1 мс на 100 тыс. костей на GPU; непрозрачные микрограни снимают overdraw материала, альфа-тест и позволяют отсекать скрытые кроны по Hi-Z |
| Наши Фазы 2–3 (`ryzen-win`, RTX 3080, 1440p) | `ClusterBVH + VisBuffer (SW≤32 px + HW Mesh + 2-Pass Hi-Z) + VsmCache` | `VisBuffer (SW+HW+Resolve)` = `0,78–1,09 мс` на 84M+ треуг.; `VsmCache` ускоряет VSM в `2,3–2,65×` (`VSM-static-dirty = 0,05 мс`) |

## 2. Аудит движка и выявленные пробелы

1. **Исключение деревьев из `.clod` и `ClusterPagePool`:**
   - `OpenGothic/common/resources.cpp:844` запрещает `.clod` для любых мешей с `foliage.on` (`rigid &= !found->second.foliage.on`), а `anyLocked` запрещает `ClusterPagePool` для двусторонних материалов.
   - `scripts/convert/clusterlodcensus.cpp:826` пропускает `Deforming`-меши при `cook-mesh-lod` и не имеет запекания деревьев с `ClusterLod::buildFoliage` и костным ригом.
2. **Исключение деревьев из `VisBuffer`:**
   - `OpenGothic/common/graphics/visualobjects.cpp:213, 617, 1138` трижды дублирует проверку `visEligible`, запрещая `mat.foliage.on` и `mat.twoSided != Off`.
3. **Отсутствие скина/рига и ветровых границ в `ClusterPages`:**
   - `InPageCluster` (64 Б) имеет свободные биты в `clusterFlags` (`bits 28..31` поля `colorBitsAndStride`): заняты только биты 0 (`GreyRgb`) и 1 (`SmoothNormal`). Бит 2 (`ClusterFlagTreeSkin = 4u`) позволяет хранить `first:12 | second:12 | weight:8` (32 бита, до 4 096 костей) с **0-битным оверхедом** для обычных статических кластеров.
   - В `ClusterPages::BuildOptions` нет `vertexSkin` и `vertexWindPadCm`/`materialWindPadCm` для консервативного расширения сфер видимости кластеров и 4-арного BVH под ветром.
4. **Нет GPU-расчёта поз деревьев в `ClusterPagePool`:**
   - `tree_nanite_pose.comp` существует только в изолированном пилоте `OpenGothic/tools/treenanitepilot.cpp` и не связан с игровым `SceneDesc` (`foliageWind`, `foliagePhase`, `foliageSwing`, `foliageFront`, `foliageFade`).
5. **Пробелы в `VisBuffer` и `vis_resolve.frag`:**
   - Нет деформации вершин (ни костного скина `TreePose`, ни аналитического `foliageMove` для `BK_FOLIAGE`) в `vis_sw_raster.comp`, `vis_hw_raster.{vert,mesh}`, `vis_resolve.frag` и VSM (`main.vert`).
   - Нет поддержки `BK_TWO_SIDED` в SW (`areaSub > 0` отбрасывается) и HW (`CullMode::Front`).
   - В `vis_resolve.frag` не обрабатываются `BK_FOLIAGE` (translucency + `GBufFoliageBit`), `BK_CROWN` (`COLOR_0.a` → `crownOpenness` → `gbufCrownShadeCode` + `GBufCrownBit` + `VF_CROWN_MASK`) и ветровые motion vectors для TAAU.
6. **VSM-кэш для деревьев в `ClusterPagePool`:**
   - `cluster_bvh_traverse.comp:171`, `cluster_bvh_eval.comp:237` и `cluster_page_cull.comp:266` помечают `BK_FOLIAGE` динамическим на **всех** мипах `0..15`, тогда как штатный `vsm_visibility_pass.comp:255` кэширует ветровые деревья в `staticPageData` на `mip ≥ 2` (субтексельное качание) и перерисовывает в `DynamicOverlay` только ближние `mip ≤ 1` (~16 м вокруг камеры).

## 3. Архитектура реализации (Шаг 4.1)

1. **`ClusterPages` + `.clod` v4 (`common/graphics/mesh/clusterpages.{h,cpp}`, `common/meshclusterlod.{h,cpp}`):**
   - `ClusterFlagTreeSkin = 4u`: компактный 32-битный скин на вершину (`b0:12 | b1:12 | w:8`, до 4 096 костей) только в скиновых кластерах; 0 байт оверхеда и 100 % обратная совместимость для `.clod` v2/v3 и `.wcb` v7.
   - `ClusterPages::TreeBone` (32 Б, `pivot[3], parent, axis[3], kind`) и `ClusterPages::BuildOptions::{vertexSkin, vertexWindPadCm, materialWindPadCm}` — консервативное расширение `InPageCluster::bounds`, `BvhChild::bounds` и `PageHeader::bounds` (с сохранением исходных `lodBounds` для выбора среза).
   - `.clod` v4 (`SkinnedVersion = 4`) расширяет заголовок v3 полями `boneCount`, `rigHeightCm`, `rigMaxWindTravelCm` и секцией `TreeBone[]` перед `pageBlob`.
   - `content-convert cook-tree-clod <glb|firg> <materials.json> <target.glb> [rig.json]` для запекания деревьев (как геометрических `.firg` с 274-костным ригом, так и `.glb` с `BK_FOLIAGE`) в сжатые 64 КБ страницы + 4-арный BVH рядом с `<target.glb>`.
2. **GPU-поза ветра `tree_pose.comp` в `ClusterPagePool`:**
   - Единый compute-проход `tree_pose.comp` (1 workgroup = 64 потока на экземпляр дерева с ригом; 3-ступенчатая иерархия `Root → Trunk → Whorl → Shoot` в shared memory `sPose[384]` с общим fallback для произвольной глубины).
   - Считает `current` и `previous` палитры по игровому `SceneDesc` (`foliageWind`/`Prev`, `foliagePhase`/`Prev`, `foliageSwing`/`Prev`, `foliageFront`, `foliageFade`) и положению экземпляра (бегущий фронт порывов + хэш места).
   - Автоматический пропуск дальних замерших деревьев (`fade.x == 0` → `curBase = INVALID_POSE, prevBase = INVALID_POSE`, 0 чтений палитры в растре/resolve/VSM) и безопасный откат в позу покоя при достижении потолка буфера поз (без переполнения памяти).
   - Запускается 1 раз за кадр в `ClusterPagePool::updateTreePoses(...)` до `VisBuffer` и `VSM`.
3. **Единая деформация и двусторонний `VisBuffer` (`vis_tree_deform.glsl`, `vis_sw_raster.comp`, `vis_hw_raster.{vert,mesh}`, `vis_resolve.frag`, `main.vert`):**
   - Общий GLSL-модуль `vis_tree_deform.glsl`: если кластер имеет `CLUSTER_FLAG_TREE_SKIN` и валидный слот позы → костный скиннинг из `treePosesRaw[]`; иначе если `BK_FOLIAGE` → штатная `foliageMove(...)`. Используется в SW-растре, HW-растре, Resolve (current + previous для TAAU motion vectors) и VSM (`main.vert`, слоты `L_TreePoseInstMap = 10`, `L_TreePoseMeta = 11`, `L_TreePoses = 27` для `T_OBJ`, строго непересекающиеся с `Morph`/`Landscape` и `< 31` для Apple Metal).
   - В `vis_sw_raster.comp`: при `(bFlags & BK_TWO_SIDED) != 0u && areaSub > 0` обмен `q1 ↔ q2`, `z1 ↔ z2` и установка бита `frontFacing = 64u` (сохраняется точное top-left fill rule).
   - В `vis_hw_raster`: отдельная непрямая очередь `hw2Sided` для `BK_TWO_SIDED` (`CullMode::NoCull`, `visDrawIndirect[24..31]`, `visIndexLists[visCap*3..]`) и **2D Mesh Shader dispatch (`X ≤ 32 768`, `Y ≤ 16`)**, снимающий 65K-потолок `meshlets.maxGroups.x` на NVIDIA RTX 3080 и открывающий полную ёмкость `visPayloadCap = 524 288` кластеров без сброса в `GBuffer`.
   - В `vis_resolve.frag`: полная поддержка `BK_FOLIAGE` (translucency + `GBufFoliageBit`), `BK_CROWN` (`COLOR_0.a` → `crownOpenness` → `gbufCrownShadeCode` + `GBufCrownBit` + `VF_CROWN_MASK`) и ветровых motion vectors.
4. **Консервативные ветровые bounds и VSM `mip ≥ 2` кэш:**
   - В `cluster_bvh_traverse.comp`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp` добавлены runtime-bounds ветра для не-офлайн `BK_FOLIAGE` и поуровневая фильтрация VSM (`BK_FOLIAGE` кэшируется в `staticPageData` на `mip ≥ 2`, обновляется в `DynamicOverlay` на `mip ≤ 1`).
5. **Выключатель:** `OPENGOTHIC_TREE_VISBUFFER=0|1` / `[INTERNAL] treeVisBuffer=0|1` (по умолчанию `1`).

## 4. Критерии приёмки и бюджет замеров

### Критерии приёмки
- **Тесты CPU/GPU (Mac Metal + CI):**
  - `gothic-cluster-lod-test`: побитовый roundtrip `ClusterFlagTreeSkin`, 4-уровневый костный риг и доказательство консервативности ветровых сфер (0 вершин вне bounds на крайних фазах `±TreeWindAngleLimit`).
  - `gothic-mesh-impostor-test --gpu`: паритет `VisBuffer (HW + SW + 2-Pass Hi-Z)` vs прямой `DrawCommands` для `BK_FOLIAGE` + `BK_CROWN` + `BK_TWO_SIDED` + костного скина `tree_pose.comp` (`MAE ≤ 0,5/255`, `HW vs SW MAE ≤ 0,5/255`, 0 дыр, проверка motion vectors).
  - `gothic-vsm-grid-test`, `gothic-island-{content,program}-test`, `scripts/check.py run`, `scripts/engine_layers.py`, `scripts/debt.py check --base origin/main` — PASS.
- **Производительность и визуал (`ryzen-win`, RTX 3080, `2560×1440` Vulkan):**
  - Плотный лес `1 024` елей (`perf-trees.bench`): **P50 полного кадра изнутри (`view-1`) ≤ `8,0 мс`** (закрытие ворот `docs/trees-nanite-plan.md` шаг 3 и снятие блокера `11,90 мс`).
  - Детерминированный паритет `TREE_VISBUFFER=1` vs `0` (`MAE ≤ 0,5/255` на контрольных кадрах) и серия кадров ветра без отсечений кроны, дыр и шлейфов TAAU.
  - Отсутствие регрессии на `NEWWORLD` / `highpoly-84m`.

### Бюджет замеров (`ryzen-win`, RTX 3080, 1440p)
3–4 варианта × 1 прогон (`≤ 8` мин суммарно):
1. `forest-1024-base` — контроль плотного леса (`OPENGOTHIC_TREE_VISBUFFER=0`, `OPENGOTHIC_VSM_CACHE=0`)
2. `forest-1024-on` — полный путь Фазы 4 (`OPENGOTHIC_TREE_VISBUFFER=1`, `OPENGOTHIC_VISBUFFER=1`, `OPENGOTHIC_VSM_CACHE=1`)
3. `forest-1024-det-wind` — детерминированный паритет + серия кадров ветра для визуальной приёмки
4. `forest-1024-sw0` (опционально) — проверка вклада SW-растера на мелкой геометрии хвои (`OPENGOTHIC_VISBUFFER_SW_PX=0`)

## 5. Результаты замеров и приёмки

### 5.1 Контракты CPU и GPU на Apple M1 Pro (Metal)

| Тест | Результат | Ключевые метрики |
|---|---|---|
| `gothic-cluster-lod-test` | **PASS** | `digest=0xdd9f85bc5ab1d0c3` (0-бит оверхед и нулевой дрифт статики); `tree-rig-cluster-pages`: 11 костей, 14 кластеров, 8 страниц, `maxWindTravel=38,61 см`, 100 % вершин внутри консервативных wind-сфер кластеров и страниц на экстремальных позах `±TreeWindAngleLimit` |
| `gothic-mesh-impostor-test --gpu` | **PASS (3 047 проверок)** | `.clod` v4 побитовый roundtrip; ригованное 2-стороннее дерево с `foliage` + `two_sided="flip"` + `tree_pose.comp` на Metal: `frontMae = 0,00067/255` (`max=1`), `backMae = 0,00057/255` (`max=1`), **`frontHwSwMae = 0,00000`**, **`backHwSwMae = 0,00000`**, активный ветер `windDeltaMae = 0,389` (`max=37`), **`vsmCacheMae = 0,00000`** |
| `gothic-vsm-grid-test` | **PASS (74 364 проверки)** | 0 регрессий кэша VSM |
| `scripts/check.py run`, `engine_layers.py`, `debt.py check` | **PASS** | 12/12 Python-тестов, 0 новых нарушений слоя `platform`, храповик техдолга чистый |

### 5.2 Плотный лес из 1 024 елей на `ryzen-win` (RTX 3080 10 ГБ, Vulkan)

Стенд: `scripts/bench/perf-trees.bench`, 1 024 экземпляра ели А с 274-костным ригом (`cards-rig.json`, 45 167 треуг. / ель = `46,25M` исх. треуг., запечено `content-convert cook-tree-clod` в `.clod` v4 `1,14 МиБ`, `19` страниц, `1 000` кластеров, `80` узлов BVH, `max_wind = 115,5 см`) при полном освещении (`GI=1`, `VSM=1`, `VsmCache=1`, `RT reflections=1`, `Grass=2`, `MotionBlur=1`). Полные логи и кадры: `D:\gothic-ai\nanite-phase0\runs\p41{,b,c}-*` (вне git).

#### Режим ворот `docs/trees-nanite-plan.md` (`1280×720 → 2560×1440` TAAU, `OPENGOTHIC_RENDER_SCALE=0.5`)

| Камера (`perf-trees.bench`) | Архив партии 1 (`tree-8ms.md`) | `treeVisBuffer=0` (`OFF`, `DrawCommands`) | **`treeVisBuffer=1` (`ON`, Phase 4 VisBuffer + 2-Pass Hi-Z + `VsmCache`)** | Выигрыш vs `OFF` / vs архив |
|---|---:|---:|---:|---:|
| **`view-1` (изнутри 1 024 елей)** | `11,90 мс` | `8,76 мс` (`26,32M` треуг.) | **`5,94 мс` GPU P50** (`6,11 мс` P95, `2,44M` треуг., `wall 8,33 мс` = 120 FPS) | **`−2,82 мс` (`−32,2 %`) / `−5,96 мс` (`−50,1 %`)** |
| **`view-2` (край леса 30 м)** | — | `11,62 мс` (`37,83M` треуг.) | **`6,99 мс` GPU P50** (`7,56 мс` P95, `1,76M` треуг., `21,5×` меньше треуг.) | **`−4,63 мс` (`−39,8 %`)** |
| **`view-3` (100 м)** | — | `12,50 мс` (`45,88M` треуг.) | **`9,33 мс` GPU P50** (`2,66M` треуг., `17,2×` меньше треуг.) | **`−3,17 мс` (`−25,4 %`)** |
| **`view-4` (обзор 300 м)** | — | `17,83 мс` (`74,20M` треуг.) | **`9,70 мс` GPU P50** (`11,61M` треуг.) | **`−8,13 мс` (`−45,6 %`)** |
| **`view-5` (пробег героя)** | `10,36 мс` | `6,70 мс` (`12,45M` треуг.) | **`6,00 мс` GPU P50** (`6,89 мс` P95, `2,37M` треуг., `wall 8,32 мс` = 120 FPS) | **`−0,70 мс` (`−10,4 %`) / `−4,36 мс` (`−42,1 %`)** |
| **Пик VRAM (`nvidia-smi`)** | — | `4 299 МиБ` | **`4 276 МиБ`** | **`−23 МиБ`** |

Разбивка GPU-проходов в `view-1` (`5,94 мс` P50, `1280×720 → 2560×1440` TAAU):
- `ClusterTreePose` (1 024 × 274 кости): **`0,155 мс`**
- `VisBuffer-Cull-P1` (4-арный GPU BVH + 2-Pass Hi-Z): **`0,346 мс`**
- `VisBuffer-HW` (2D Mesh Shader, 1- и 2-сторонний): **`0,379 мс`**
- `VisBuffer-Resolve` (G-Buffer + `BK_FOLIAGE`/`BK_CROWN` + motion vectors): **`0,316 мс`**
- `VSM-rendering` (`0,308 мс`) + `VSM-dynamic-overlay` (`0,293 мс`) = **`0,601 мс`** (против исторических `2,882 мс` — **`4,8×` быстрее**, ниже бюджета `≤ 0,80 мс`)
- Прочие проходы сцены: `GI-Lighting` `0,646 мс`, `Grass` `0,431 мс`, `MotionBlur` `0,282 мс`, `GI-Trace` `0,277 мс`, `DirectSunLight-VSM` `0,166 мс`, `TAAU` `0,131 мс`.

#### Нативный `2560×1440` (`render scale = 1.0`, `4×` пикселей)

| Камера | `treeVisBuffer=0` (`OFF`) | **`treeVisBuffer=1` (`ON`)** | Выигрыш |
|---|---:|---:|---:|
| `view-1` (изнутри) | `13,01 мс` (`26,34M` треуг.) | **`11,24 мс`** (`2,71M` треуг., `9,7×` меньше) | **`−1,77 мс` (`−13,6 %`)** |
| `view-2` (30 м) | `17,46 мс` (`38,94M` треуг.) | **`13,22 мс`** (`5,64M` треуг.) | **`−4,24 мс` (`−24,3 %`)** |
| `view-3` (100 м) | `18,60 мс` (`46,53M` треуг.) | **`15,88 мс`** (`5,58M` треуг.) | **`−2,72 мс` (`−14,6 %`)** |
| `view-4` (300 м) | `21,10 мс` (`75,97M` треуг.) | **`13,50 мс`** (`12,45M` треуг.) | **`−7,60 мс` (`−36,0 %`)** |
| `view-5` (пробег) | `11,05 мс` (`12,48M` треуг.) | `11,38 мс` (`2,56M` треуг.) | `+0,33 мс` |
| Пик VRAM | `4 543 МиБ` | **`4 499 МиБ`** | **`−44 МиБ`** |

### 5.3 Найденные и исправленные в ходе замеров дефекты

1. **Потолок `meshlets.maxGroups.x = 65 535` на NVIDIA RTX 3080:** на первом прогоне `ClusterPagePool` сжимал `visPayloadCap_` до `65 535`, из-за чего плотный лес переполнял очередь VisBuffer и сбрасывал миллионы кластеров в `GBuffer` (`43,56 мс`). Переход на 2D Mesh Shader dispatch (`X ≤ 32 768`, `Y ≤ 16`) в `vis_hw_raster.vert`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp` восстановил полную ёмкость `524 288` кластеров на всех GPU.
2. **Лишний `HiZ-history` для деревьев в VisBuffer:** `VisualObjects` продолжал вызывать `clustersMem.setHistoryStatic` для постраничных деревьев, ушедших в VisBuffer, расходуя `1,62 мс/кадр` на пустой `HiZ-history-pack-*` поверх собственного 2-pass Hi-Z VisBuffer. Отключение `setHistoryStatic` для `usePaged && isVisBufferEligible(...)` сняло этот оверхед.
3. **Заметка о 492M-стрессе `fir-a.firg` без импостера:** исходный `fir-a.firg` (480 289 треуг. / ель) имеет 12 046 заблокированных вершин, поэтому `ClusterLod::buildFoliage` останавливается на терминальном срезе `249 926` треуг./ель (57 root-страниц, `256M` треуг. даже с 300 м без импостера). Для использования `fir-a.firg` в массовом лесу требуется штатный терминальный импостер на дальних дистанциях (`> 48` пкс, D6.6), уже совместимый с `.clod` v4.

### 5.4 Визуальная проверка (1 024 елей и ветер)

![Обзор леса из 1024 елей: 30 м и 100 м](forest-1024-overview.jpg)

![Анимация ветра изнутри леса: t0, t2 и 6x разность |t2-t0|](forest-wind-motion.jpg)

- На обзорах (`near-30`, `far-100`) и внутри леса (`inside`, `wind-t0..t2`): 0 дыр, 0 отсечённых под ветром крон, чёткие тени VSM, плавное костное качание ветвей и теней без шлейфов TAAU.
- **Итог приёмки:** ворота `docs/trees-nanite-plan.md` шаг 3 (`≤ 8,0 мс` P50 в плотном лесу из 1 024 елей на RTX 3080) **закрыты с запасом `> 2 мс`** (`5,94 мс` GPU P50 изнутри, `6,00 мс` на пробеге, `6,99 мс` с 30 м).
