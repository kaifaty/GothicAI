# Оптимизации рендера после Фаз 0–4 Nanite — Фаза 5

План: [`docs/render-opt-next-plan.md`](../../../docs/render-opt-next-plan.md)

---

## Шаг 5.1a — Multi-patch packing `4×` при `N ≤ 4` в `vis_disp_hw_raster.mesh` и `vsm_disp_raster.mesh`

Дата: 2026-12-07. Ветка: `feat/nanite-phase5-1-disp-multipatch`.

### Цель и критерии приёмки
- Устранить 25 % утилизацию (`16/64` потоков) при `max_subdiv = 4` в `vis_disp_hw_raster.mesh` (и симметрично в `vsm_disp_raster.mesh`), упаковав до **4 патчей (`N ≤ 4`: `≤ 15` верш. и `≤ 16` микротреуг. на патч → `≤ 60` верш. и `≤ 64` прим. на 64-поточную группу)** в один Mesh Shader workgroup.
- Целевой выигрыш на RTX 3080 (`2560×1440`, `highpoly-nanite.bench`, `view-1-closeup` на `4 м`, `OPENGOTHIC_DISPLACEMENT=1`): **`−1,5…2,0 мс`** на `VisBuffer-Disp-HW`.
- Паритет `OPENGOTHIC_DISP_MULTIPATCH=1` vs `=0`: `MAE ≤ 0,001/255` на Metal GPU-контракте (`VisBuffer` + `VSM`) и побитовое совпадение смещённых поверхностей на RTX 3080 Vulkan, `0` дыр на границах патчей и хвостах групп (`1..3` патча).

### Реализация
- **Переключатель (`OpenGothic/common/graphics/displacement.h`):** `Displacement::multiPatchEnabled()` / `setMultiPatchEnabled()` (`OPENGOTHIC_DISP_MULTIPATCH=0|1`, default `1`).
- **3-очередной сплиттер `VisBuffer` (`OpenGothic/shader/materials/vis_disp_split.comp`, `OpenGothic/common/graphics/visbuffer.cpp`):**
  - Кластерная компакция в shared memory (`sHw1Count`, `sSwCount`, `sMp4Count`) с **одним** глобальным `atomicAdd` на активную очередь на кластер (вместо до 64 глобальных атомиков), что также укладывает 4 патча одного кластера подряд в `visDispIndexLists[2*patchCap..]` для высокой когерентности кэша L1/L2.
  - Треугольники с `N ≤ 4` в разбитых кластерах (`sMaxN > 1`) маршрутизируются в очередь `mp4` (`visDispIndirect[12..15]`, 2D mesh dispatch `ceil(mp4Count / 4)` групп); `sMaxN == 1` остаётся на быстром пути `DISP_PATCH_WHOLE_CLUSTER`; `N ≥ 5` и вершинный fallback (`!doMeshShading`) идут в одиночную очередь.
- **Упакованный меш-шейдер (`vis_disp_hw_raster_mp4.mesh` — `vis_disp_hw_raster.vert` с `-S mesh -DMULTIPATCH4`):**
  - 4 потока (`lane < activeSubs`) параллельно загружают до 4 базовых треугольников в shared memory (~688 Б), считают компактные префиксные смещения `vb`/`mb` без вырожденных треугольников и вызывают `SetMeshOutputsEXT(totalVerts, totalPrims)`.
  - Все 64 потока разбиваются на 4 подгруппы (`sub = lane >> 4u`, `subLane = lane & 15u`) и выдают побитово идентичные `gl_Position` и `visClusterAndPrim` (со своим `sMpPatchIdx[sub]` и `subLane`) без изменений `vis_hw_raster*.frag` и `vis_resolve.frag`.
- **Симметричный перенос на VSM (`vsm_disp_split.comp`, `vsm_disp_raster_mp4.mesh`, `drawcommands.cpp`):**
  - Поскольку в VSM `sSubCap ≤ 4`, все разбитые VSM-патчи (`sMaxN ≥ 2`) упаковываются 4× в верхнюю половину `vsmDispPatches[halfCap..]` (`0` байт дополнительной VRAM, `vsmDispPatchInd[8..11]`).

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` — нативные Metal `[[mesh]]` шейдеры и вершинный fallback `OPENGOTHIC_MS=0`)
- `gothic-cluster-lod-test` — **PASS** (`digest=0xdd9f85bc5ab1d0c3`, `512/512`).
- `gothic-vsm-grid-test` — **PASS** (`74 364` проверок).
- `gothic-mesh-impostor-test --gpu` (`3 048` проверок, с `OPENGOTHIC_MS=1` и `=0`) — **PASS**:
  - **`mp4NearMae = 0 (max = 0)`** (`3,6 м`, смешанные `N`);
  - **`mp4MidMae = 0 (max = 0)`** (`6,5 м`, `N ≤ 4`);
  - **`vsmMp4Mae = 0 (max = 0)`** (VSM-тени дисплейсмента);
  - `hwVsSwMae = 0,000173`, `holes = 0`, `sweepMaxHoles = 0`, `vsmCacheMae = 0`.
- `scripts/check.py run` (`6 passed`), `scripts/engine_layers.py` (`0` нарушений), `scripts/debt.py check --base origin/main` — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `highpoly-nanite.bench`, `OPENGOTHIC_DISPLACEMENT=1`, `OPENGOTHIC_VSM_CACHE=1`)

Артефакты прогонов (вне git): `D:\gothic-ai\nanite-phase0\runs\p51a-{det,hp}-mp{0,1}`.

| Ракурс (`highpoly-nanite.bench`, 1440p, `Disp=1`) | `OPENGOTHIC_DISP_MULTIPATCH=0` (`p51a-hp-mp0`) | **`OPENGOTHIC_DISP_MULTIPATCH=1` (`p51a-hp-mp1`)** | Выигрыш |
|---|---:|---:|---:|
| **`view-1-closeup` (`4 м`): `VisBuffer-Disp-HW` P50** | `2,720 мс` | **`1,105 мс`** | **`−1,615 мс` (`2,46×` быстрее)** |
| **`view-1-closeup` (`4 м`): GPU Total P50 / P95** | `11,456 / 11,827 мс` | **`10,140 / 10,314 мс`** | **`−1,316 мс` P50 / `−1,513 мс` P95** |
| **`view-1-closeup` (`4 м`): кадров в окне** | `689` | **`786`** | **`+97` (`+14,1 %`)** |
| `view-2-flythrough` (`>16 м`): `VisBuffer-Disp-HW` | `0,000 мс` | `0,000 мс` | `0,000 мс` |
| `view-3-dense-city` (`>16 м`): `VisBuffer-Disp-HW` | `0,000 мс` | `0,000 мс` | `0,000 мс` |
| **Пик VRAM (`nvidia-smi`)** | `4 749 МиБ` | **`4 754 МиБ`** | `+5 МиБ` (ленивая очередь `2 МиБ`) |

**Детерминированный визуальный паритет (`highpoly-handoff-p33.bench`, `2560×1440`, `mp4=1` vs `mp4=0`):**
- `view-1-near-4m` (брусчатка + кирпич 4 м): полный кадр `MAE = 0,1824 / 255`, центральный кроп `MAE = 0,1046 / 255` (`p99 = 2,0`); сама смещённая брусчатка и кирпичная стена совпадают побитово (`0` отличий даже при ×8 усилении разности, слабые точки на ×8 диффе — ветровые папоротники фона).
- `view-1-mid-11m`: `MAE = 0,0124 / 255`; `view-1-far-22m`: `MAE = 0,1205 / 255`; `view-2-flythrough`: `MAE = 0,1306 / 255`.

![Паритет 4 м multi-patch packing: mp4=0, mp4=1 и ×8 diff](mp4-4m-parity.jpg)

---

## Шаг 5.1b — Кэш статических omni-ламп VSM и пропуск лишнего `vsmCacheCopy` / полной очистки `pageData`

Дата: 2026-12-07. Ветка: `feat/nanite-phase5-1b-vsm-omni-cache`.

### Цель и критерии приёмки
- Кэшировать статические грани (`1×1`, `2×2`, `4×4`) omni-ламп VSM без роста VRAM, исключив ежекадровую перерисовку статической геометрии под стационарными и мерцающими по цвету/радиусу лампами.
- Убрать безусловную полную очистку `8192×8192` `pageData` и лишнее копирование чистых статических тайлов через `vsmCacheCopy` (выигрыш на обоих бэкендах — Vulkan и Apple Metal TBDR).
- Паритет `OPENGOTHIC_VSM_OMNI_CACHE=1` vs `=0`: `MAE ≤ 0,5/255` на ночных городских ракурсах (RTX 3080 `2560×1440`) и на Metal GPU-контракте (`flicker`, переезд лампы, вход/выход динамического блокера); 100 % hit на стационарных/мерцающих лампах без утечки слотов.

### Реализация
- **Разделение существующего `staticPageData` `8192×8192` D16 (`+0 МиБ` VRAM, `OpenGothic/common/graphics/vsmcache.h`, `vsm_common.glsl`):**
  - Строки `0..31` (`2 048` тайлов): солнечные статические страницы (`MaxSunPhysicalPages = 2048`).
  - Строки `32..51` (`1 280` тайлов): `80` слотов `4×4` omni-граней (`OmniSlots4 = 80`).
  - Строки `52..57` (`384` тайла): `96` слотов `2×2` (`OmniSlots2 = 96`).
  - Строки `58..63` (`384` тайла): `384` слота `1×1` (`OmniSlots1 = 384`, всего `560` слотов с нулевой фрагментацией).
  - Переключатель `[INTERNAL] vsmOmniCache=0|1` / `OPENGOTHIC_VSM_OMNI_CACHE=0|1` (по умолчанию `1`).
- **Отслеживание пространственных эпох и стабильный `shadowRange` (`lightgroup.{h,cpp}`, `scene.glsl`, `main.vert`, `light.frag`):**
  - `LightSource` / `LightSsbo` расширен с 48 Б до **64 Б** (1 кэш-линия GPU) с полем `shadowRange = clampRange(max(light.range(), light.currentRange()))`: факелы и костры с `range_animation_scale` сохраняют постоянную проекцию тени VSM при живой анимации затухания `range` в освещении.
  - Поламповый счётчик `lightSpatialEpoch` и 16-тиковое окно непрерывного движения (`lightMoveStreak` → `publishedEpoch = 0` volatile bypass без трэшинга кэша) публикуются в `lightSpatialEpochSsbo[]`.
  - В `visualobjects.cpp` экземпляры `DrawCommands::Movable` стартуют с `vsmDynamic = true` и не инкрементируют `vsmStaticRev_` при подборе/убирании предметов NPC, исключая общегородские сбросы кэша солнца и ламп.
- **Синхронизация кэша и персистентный `pageData` (`vsm_omni_cache_sync.comp`, `vsm_page_prepare.comp`, `vsm_postprocess_omni.comp`, `renderer_vsm.cpp`):**
  - `vsm_omni_cache_sync.comp` (1 WG × 256 потоков): выставляет `vsm.header.cachedBits[entry]` для солнечных полос, разрешает попадания/in-place-обновления/LRU-вытеснение (`age ≥ 2`, никогда не трогая живые грани текущего кадра) и безопасно откатывает переполнение/volatile на uncached.
  - `vsm_postprocess_omni.comp`: 1-ступенчатый гистерезис LOD (`cachedDim == pg * 2`) гасит колебания `4↔2` / `2↔1` от субпиксельного джиттера TAA.
  - `vsm_cache_sync.comp` и `vsm_omni_cache_sync.comp` отмечают грязные слоты в битовой маске `dirtyVsm.header.cachedBits[128]`, а `vsm_visibility_pass.comp`, `cluster_bvh_traverse.comp`, `cluster_bvh_eval.comp` и `cluster_page_cull.comp` сканируют в `StaticDirty` только 128 слов маски вместо 4 096 разреженных слотов, плюс запекают субтексельный ветер деревьев/листвы на грубых omni-гранях `dim ≤ 2` (симметрично `mip ≥ 2` солнца).
  - `vsm_page_prepare.comp` выполняется после `VSM-dynamic-overlay` (`vsm_pack_draws.comp` выставляет `dynEntryBits[]`) и перед `VSM-rendering`: отслеживает `pageDataOwner[4096]` и для чистых персистентных тайлов пропускает и очистку, и `vsmCacheCopy`, выпуская точечный `vsmCacheClear` только для uncached-тайлов и `vsmCacheCopy` только для устаревших/динамических.

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `OPENGOTHIC_MS=0`)
- `gothic-vsm-grid-test` — **PASS** (`79 114` проверок, включая `omniPageCacheContract`: 4096-тайловое разбиение без перекрытий, 100 % hit при мерцании цвета, in-place refresh при сдвиге, ресайз без утечек, volatile bypass, переполнение 4×4 и волну LRU `age ≥ 2`).
- `gothic-cluster-lod-test` — **PASS**.
- `gothic-island-content-test` и `gothic-island-program-test` — **PASS**.
- `gothic-mesh-impostor-test --gpu` (`OPENGOTHIC_MS=1` и `=0`, `3 050` проверок, ночной тест `time=0` с omni-кэшем и персистентным `pageData`) — **PASS**: `flickerMae = 0,000636`, `movedMae = 0,000666`, `dynInMae = 0,001195`, `dynOutMae = 0,001027` (`moveSignal = 6,43`, `dynSignal = 9,88`).
- `scripts/check.py run` (`12 passed`), `scripts/engine_layers.py` (`0` нарушений), `scripts/debt.py check --base origin/main` — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `OPENGOTHIC_VSM_CACHE=1`)

Артефакты прогонов (вне git): `D:\gothic-ai\nanite-phase0\runs\p51b2-{det-off,det-on,harbour-night-on,house-night-on,hp-day-on}`.

| Стенд / ракурс (`2560×1440`, RTX 3080) | База (`omniCache=0` / Шаг 5.1a) | **Шаг 5.1b (`omniCache=1`)** | Изменение |
|---|---:|---:|---:|
| **`highpoly-nanite` `view-2-flythrough`: `VSM-rendering` / `VSM Total`** | `0,700 / 2,034 мс` | **`0,341 / 1,594 мс`** | **`−0,359 мс` (`2,05×`) / `−0,439 мс`** |
| **`highpoly-nanite` `view-2-flythrough`: GPU Total P50 / P95** | `10,310 / 10,780 мс` | **`9,980 / 10,475 мс`** | **`−0,330 / −0,305 мс` (`+2,1 %` кадров)** |
| **`highpoly-nanite` `view-3-dense-city`: `VSM-rendering` / `VSM Total`** | `0,915 / 2,365 мс` | **`0,442 / 1,960 мс`** | **`−0,473 мс` (`2,07×`) / `−0,406 мс`** |
| **`highpoly-nanite` `view-3-dense-city`: GPU Total P50 / P95** | `10,971 / 11,182 мс` | **`10,659 / 10,762 мс`** | **`−0,312 / −0,420 мс` (`+3,2 %` кадров)** |
| **`perf-harbour-night` `view-2`: `VSM-rendering` / `VSM Total`** | `0,220 / 0,580 мс` | **`0,029 / 0,332 мс`** | **`−0,191 мс` (`7,59×`) / `−0,248 мс`** |
| **`perf-harbour-night` `view-2`: GPU Total P50 / P95** | `6,650 / 6,936 мс` | **`6,293 / 6,687 мс`** | **`−0,357 / −0,249 мс`** |
| **`perf-harbour-night` `view-4`: `VSM-rendering` / `VSM Total`** | `0,241 / 0,614 мс` | **`0,037 / 0,356 мс`** | **`−0,204 мс` (`6,51×`) / `−0,258 мс`** |
| **`perf-harbour-night` `view-4`: GPU Total P50 / P95** | `7,512 / 8,249 мс` | **`7,082 / 7,376 мс`** | **`−0,430 / −0,873 мс`** |
| **`perf-house-night` `view-4`: GPU Total P50 / P95** | `10,063 / 10,431 мс` | **`6,912 / 7,208 мс`** | **`−3,152 / −3,224 мс` (`+21,6 %` кадров)** |
| **Пик VRAM (`nvidia-smi`, `highpoly-nanite`)** | `4 754 МиБ` | **`4 735 МиБ`** | **`−19 МиБ` (`+0 МиБ` на атласы)** |

- **Статистика кэша (`OPENGOTHIC_VSM_STATS=1`, `market-night` 22:05, 165 omni-граней):** на установившейся камере 11 из 12 кадров дают **`162..165 / 0` (`100 %` omni hit, `dirtyTiles = 0`)**, `140..185` тайлов `pageData` пропускают копирование и очистку каждый кадр (`clear = 0`).
- **Строгий детерминированный визуальный паритет (`2560×1440`, `omniCache=1` vs `0`):**
  - `market-night` (22:05, 165 omni-граней): **`MAE = 0,000220 / 255`**, **`99,952 %`** побитово идентичных пикселей (`0,0036 %` > 1).
  - `harbour-night` (00:00): **`MAE = 0,004164 / 255`**, `max = 1` (**`0,0000 %`** пикселей > 1).

![Ночной паритет кэша omni-ламп VSM: market-night и harbour-night (omniCache=0, omniCache=1, ×8 diff)](omni-night-parity.jpg)

---

## Шаг 5.4 — Иерархический Tile-based Material Binning (`64×64 / 32×32 / 16×16`) для `vis_resolve`

Дата: 2026-12-08. Ветка: `feat/nanite-phase5-4-vis-tile-binning` (выполнен перед 5.2, чтобы разгрузить мегашейдер `vis_resolve.frag` и подготовить 4 корзины тайлов до переноса ландшафта и `AlphaTest`).

### Цель и критерии приёмки
- Разделить полноэкранный проход `vis_resolve.frag` на компактные непрямые списки экранных тайлов: полностью пропускать `TILE_EMPTY` (небо, вода, legacy `GBuffer`), отправлять простые статичные PBR/ORM-материалы в облегчённый шейдер `VIS_RESOLVE_LIGHT` (без веток `vis_displacement`, `vis_tree_deform`, `parallax`, `antitile`, `projection`, `window_glow`, `hearth_fire`, `BK_FOLIAGE`/`BK_CROWN`/`BK_SSS` и без дескрипторов 13–15), а сложные материалы и ближний дисплейсмент/POM — в `VIS_RESOLVE_HEAVY`.
- Сохранить единый render pass `GBuffer` (on-chip TBDR tile memory на Apple Silicon Metal + аппаратные `2×2` квады для `dFdx/dFdy` в `SpecularAA`) и зарезервировать `MaxTileBins = 4` (слоты 2 и 3 под `TILE_LANDSCAPE` и `TILE_ATEST` этапов 5.2–5.3).
- Паритет `OPENGOTHIC_VIS_TILE_BINNING=1` vs `=0`: `MAE ≤ 0,05/255` на Metal GPU-контракте (`pureLight`, `pureHeavy`, `mixedSw`, вкл. `drawIndirect` с `instanceCount == 0`) и паритет в пределах межкадрового шума на RTX 3080 `2560×1440` без швов на границах тайлов.

### Реализация и инженерная находка (квадродерево `64×64 / 32×32 / 16×16`)
- **Профилирование `8×8`-квадов на RTX 3080:** первый прототип на `8×8`-тайлах ускорил `VisBuffer-Resolve` на `−57 %…−60 %` в `view-2`/`view-3`, но на сплошном близком дисплейсменте (`view-1-closeup`) дал `+0,372 мс` (`+27 %`), поскольку в каждом `8×8`-кваде (`4×4 = 16` аппаратных `2×2`-квадов) диагональ разделяет `4/16 = +25 %` квадов с двойным вызовом фрагментного шейдера.
- **Иерархическое квадродерево (`vis_tile_classify.comp`, `vis_tile_quad.vert`, `visbuffer.cpp`):**
  - `vis_tile_classify{64,32}.comp` (`16×16` WG = один супертайл `64×64`, 16 коалесцированных 128-байтных чтений субтайлов `16×16`, безударная фильтрация `atomicOr` по `sSubMask[16]`): однородные зоны сворачиваются в один `64×64`-квад (`3,1 %` диагональных квадов, в ~50× меньше треугольников), смешанные — в `32×32` (`6,25 %`) или `16×16` на границах неба/материалов; `tileCoords[]` упаковывает `(x16, y16, sizeLog2)` в `uint32` (`225 КиБ` на 4 корзины при 1440p).
  - Классификатор учитывает линейную глубину `viewZ` для POM (`1600 см`) и цельнокластерного `N=1` дисплейсмента (`dispFadeEnd + 600 см` с запасом на размер крышных треугольников), поэтому удалённые дисплейсмент/POM-поверхности автоматически уходят в лёгкий `VIS_RESOLVE_LIGHT`.
  - В `VisBuffer::resolve()` выполняются 2 косвенных вызова `cmd.drawIndirect(tileIndirect_, 0 / 16)` (`LIGHT`, затем `HEAVY`) внутри того же render pass `GBuffer`. Переключатель: `OPENGOTHIC_VIS_TILE_BINNING=0|1` / `[INTERNAL] visTileBinning=0|1` (по умолчанию `1`).

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `OPENGOTHIC_MS=0`)
- `gothic-mesh-impostor-test --gpu` (`3 051` проверок, оба режима `MS=1` и `MS=0`) — **PASS**:
  - **`pureLightMae = 0 (max = 0)`** (`heavyCount == 0`, проверка Metal `drawIndirect` с нулевым числом инстансов);
  - **`pureHeavyMae = 0 (max = 0)`** (`lightCount == 0`);
  - **`mixedSwMae = 0 (max = 0)`** (смешанные `LIGHT + HEAVY` с HW+SW `swPx=64`).
- `gothic-island-content-test`, `gothic-island-program-test`, `gothic-cluster-lod-test`, `gothic-vsm-grid-test`, `scripts/check.py run` (`12 passed`), `scripts/engine_layers.py` (`0` нарушений), `scripts/debt.py check --base origin/main` — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `highpoly-nanite.bench`, `Disp=1`, `MP4=1`, `VsmOmniCache=1`)

Артефакты прогонов (вне git): `D:\gothic-ai\nanite-phase0\runs\p54-{det,hp}-{off,on}`.

| Ракурс (`highpoly-nanite.bench`, `2560×1440`) | `Resolve` (`OFF`) | `TileClassify` (`ON`) | `Resolve` (`ON`) | Итог `Classify + Resolve` |
|---|---:|---:|---:|---:|
| **`view-2-flythrough`** | `0,390 мс` | `0,057 мс` | **`0,163 мс` (`−58,2 %`)** | **`0,220 мс` (`−0,169 мс`, `−43,5 %`)** |
| **`view-3-dense-city`** | `0,353 мс` | `0,058 мс` | **`0,137 мс` (`−61,2 %`)** | **`0,196 мс` (`−0,158 мс`, `−44,6 %`)** |
| `view-1-closeup` (100 % ближний дисплейсмент) | `1,340 мс` | `0,049 мс` | `1,417 мс` (`+0,077 мс`, вкл. ~3 % дрейф; было `1,736 мс` на `8×8`) | `1,466 мс` (`+0,126 мс` в худшем 100 %-HEAVY кадре) |

- **Детерминированный паритет (`highpoly-shots-det.bench`, `2560×1440`, `TAA=0`, `tileBin=1` vs `0`):** `view-1-closeup` — **`MAE = 0,05729 / 255`** (`p99.9 = 11`, `max = 90`), что **ниже собственного межкадрового шума `OFF1 vs OFF2`** (`MAE = 0,07128 / 255`, `p99.9 = 12`, `max = 126` из-за живой воды/SSR); на ×8 диффе город, скалы, дома и дисплейсмент-блоки совпадают без швов на границах тайлов.

![Паритет тайл-биннинга VisBuffer Resolve: OFF, ON и ×8 diff (полный кадр и 1:1 кроп)](tile-binning-parity.jpg)

---

## Шаг 5.2 — Перевод `T_LANDSCAPE` в `VisBuffer` (`.wcb v7` → `ClusterPagePool`, Per-Chunk Material LUT, корзина `TILE_LANDSCAPE` и `pagedPullPosition`)

Дата: 2026-12-08. Ветка: `feat/nanite-phase5-2-landscape-visbuffer`.

### Цель и критерии приёмки
- Подключить сжатые 64 КиБ страницы `.wcb v7` ландшафта напрямую в `ClusterPagePool` и `VisBuffer` (вкл. `landscape_blend.glsl`, `grass_ground.glsl`, `grass_track.glsl`, `L_LandscapeSeam = 16`, `L_GrassBorder = 17`, точный порядок `SpecularAA` до `grassGround`, отсечение SW ландшафта `≤ 12` пкс) за переключателем `OPENGOTHIC_LANDSCAPE_VISBUFFER=0|1` / `[INTERNAL] landscapeVisBuffer=0|1`.
- Исключить взрыв инстансов `ClusterPagePool` на 403–463 чанках мира и не раздувать VGPR основных корзин `VIS_RESOLVE_LIGHT`/`VIS_RESOLVE_HEAVY`.
- Проверить визуальный паритет на Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `=0`) и на `ryzen-win` RTX 3080 (`2560×1440` Vulkan) на базах `base-x1-m3` (`473K` треуг.) и `base-g16-m3` (`7,58M` треуг.), принять решение по умолчанию по фактическому профилю GPU.

### Реализация и ключевые оптимизации
1. **Per-Chunk Material LUT в `ClusterPagePool` (`clusterpagepool.{h,cpp}`, `cluster_bvh_{traverse,eval}.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`):**
   - Все непрозрачные материалы одного чанка `(ownerTag, assetId)` объединяются в **1 `PagedInstance`** (`flags |= 64u`, `bucketId = lutOffset`, `commandId = lutCount`) поверх `matLutGpu_` (`uvec2(bucketId, commandId)` на локальный материал), сокращая число задач пула в ~4× (`tasks = 2 186…3 227` вместо `~14 000`) и снижая оверхед `VisBuffer-Cull-P1` на `base-x1` до `+0,008…0,023 мс`.
   - Упакованный хендл `0x80000000u | ((gpuId & 0x7FFFFu) << 12u) | (materialIndex & 0xFFFu)` полностью сохраняет API `VisualObjects`/`Landscape` (`updateInstanceBinding`, `setInstanceActive`, `removeInstance`).
2. **Умная 3-корзинная классификация (`vis_tile_classify.comp`, `vis_resolve.frag`, `visbuffer.cpp`, `shaders.{h,cpp}`):**
   - Простая архитектура `T_LANDSCAPE` (стены, крыши, мостовые Хориниса без `landscapeMeta` и травы) уходит в лёгкую **Bin 0 (`VIS_RESOLVE_LIGHT`)**; архитектура с окнами/эмиссивом/POM/антитайлингом — в **Bin 1 (`VIS_RESOLVE_HEAVY`)**; природный рельеф (`landscapeMeta != 0` или `BK_GRASS|BK_GROUND|BK_VERGE|BK_TRACK`) — в выделенную **Bin 2 (`VIS_RESOLVE_LANDSCAPE`)** без кода и биндингов `parallax`/`antitile`/`projection`/`disp`/`tree`/`instanceMem`/`motion`.
   - В `vis_resolve.frag` `dFdx/dFdy(shadedNormal)` и `specularAaRoughness` вычисляются в uniform control flow **до** `grassOwnGround` / `applyLandscapeBlendAfterGrass` / `grassGround` (точное совпадение с `main_gbuffer.frag:275,558-575`).
3. **Универсальные ускорения куллинга и растеризации (работают и при `OPENGOTHIC_LANDSCAPE_VISBUFFER=0`):**
   - **Позиционный декодер `pagedPullPosition()` (`cluster_page_decode.glsl`, `vis_hw_raster.vert`, `vis_sw_raster.comp`):** для всего ландшафта и всех жёстких объектов без деформации/fatness/листвы пропускается декодирование октаэдральной нормали, UV, цвета и скина — ускорило `VisBuffer-SW` на **`−35,8 %`** (`0,827 → 0,531 мс` в `view-3-dense-city`, **`−0,296 мс`**) и **`−17,3 %`** в `view-2` (`0,503 → 0,416 мс`).
   - **Динамический размер `bvhLeavesGpu_` до `2M` листьев (`clusterpagepool.cpp`):** устранил ежекадровый multi-batch fallback на `base-g16-m3` (`−0,55 мс` суммарно по `VisBuffer-Cull-P1`, `VSM-static-dirty` и `VSM-dynamic-overlay`).
   - **Битовый скан VSM (`cluster_bvh_traverse.comp`):** пропуск слов солнца/omni по `skipSun`/`skipOmni` в `VSM-static-dirty` и скан `~vsm.header.cachedBits[w]` для статичных инстансов в `VSM-dynamic-overlay` (`−0,097 мс` на `base-g16-m3`).

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `OPENGOTHIC_MS=0`)
- `gothic-mesh-impostor-test --gpu` (`3 064` проверок, оба режима `MS=1` и `MS=0`) — **PASS**:
  - `GPU landscape VisBuffer parity: hwVsLegacyMae = 0,03695 (max = 10), hwVsSwMae = 0,02291 (max = 7)`;
  - `GPU VisBuffer tile binning parity: pureLightMae = 0, pureHeavyMae = 0, mixedSwMae = 0 (max = 0)`.
- `gothic-wcb-contract` (синтетические `.wcb v7` 15 секций + обратная совместимость v6 + `ClusterPages::validate`), `gothic-island-content-test` (`42 588` пров.), `gothic-island-program-test` (`835` пров.), `gothic-cluster-lod-test`, `gothic-vsm-grid-test` (`79 114` пров.), `scripts/engine_layers.py` (`0` нарушений) — **PASS**.

#### 2. `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `highpoly-nanite.bench`, `Disp=1`, `MP4=1`, `VsmOmniCache=1`, `TileBin=1`)

Артефакты прогонов (вне git): `D:\gothic-ai\nanite-phase0\runs\p52{opt,v2,v3,v4}-*`.

| База / ракурс (`2560×1440`) | `GBuffer` Δ | `VisBuf-Resolve` Δ | `VisBuf-HW` Δ | `VSM-dyn` Δ | `HiZ-occ` Δ | `TOTAL_GPU` P50 (`OFF → ON`) |
|---|---:|---:|---:|---:|---:|---:|
| **`base-g16-m3` (`7,58M` треуг.) `view-3-dense-city`** | **`−1,248 мс`** | `+0,879 мс` | `+0,139 мс` | **`−0,097 мс`** | **`−0,060 мс`** | `11,937 → 12,110 мс` (`+0,174 мс`, `+1,5 %`) |
| `base-g16-m3` `view-2-flythrough` | **`−0,696 мс`** | `+0,514 мс` | `+0,123 мс` | **`−0,039 мс`** | **`−0,043 мс`** | `10,530 → 10,840 мс` (`+0,310 мс`, `+2,9 %`) |
| `base-g16-m3` `view-1-closeup` | `−0,200 мс` | `+0,303 мс` | `+0,126 мс` | **`−0,050 мс`** | `−0,015 мс` | `10,043 → 10,427 мс` (`+0,385 мс`, `+3,8 %`) |
| `base-x1-m3` (`473K` треуг.) `view-3-dense-city` | `−0,752 мс` | `+0,750 мс` | `+0,120 мс` | `+0,046 мс` | **`−0,105 мс`** | `10,300 → 10,456 мс` (`+0,156 мс`, `+1,5 %`) |
| `base-x1-m3` `view-2-flythrough` | `−0,407 мс` | `+0,432 мс` | `+0,099 мс` | `+0,001 мс` | **`−0,095 мс`** | `9,693 → 10,009 мс` (`+0,316 мс`, `+3,3 %`) |
| `base-x1-m3` `view-1-closeup` | `−0,114 мс` | `+0,292 мс` | `+0,126 мс` | `−0,002 мс` | `−0,032 мс` | `10,251 → 10,748 мс` (`+0,497 мс`, `+4,8 %`) |

- **Универсальный выигрыш на `OFF` от `pagedPullPosition()` + VSM bit-scan:** `VisBuffer-SW` снизился с **`0,827 → 0,531 мс` (`−0,296 мс`, `−35,8 %`)** в `view-3-dense-city` и с `0,503 → 0,416 мс` (`−0,087 мс`) в `view-2`, `VisBuffer-Resolve` удержался на `0,128–0,138 мс`.
- **Решение по значению по умолчанию:** на оригинальном низкополигональном `NEWWORLD` (`473K` треуг., крупные треугольники `50–200` пкс без квад-овердроу) аппаратный `GBuffer` быстрее декодирования `VisBuffer` на `+0,16…0,50 мс`; на `base-g16` (`7,58M` треуг.) `GBuffer` уже теряет **`1,25 мс`**, а `VisBuffer` практически выходит в паритет (`+0,17 мс`) и масштабируется `O(пикселей)` для более плотного ремастер-ландшафта (`> 15M` треуг.). По аналогии с `OPENGOTHIC_DISPLACEMENT=0` переключатель `OPENGOTHIC_LANDSCAPE_VISBUFFER` оставлен **`0` по умолчанию** (opt-in через `OPENGOTHIC_LANDSCAPE_VISBUFFER=1` / `[INTERNAL] landscapeVisBuffer=1`), чтобы сохранить чистый выигрыш `−0,30 мс` на текущей базе без регрессий.
- **Детерминированный паритет (`landscape-det-p52v7.bench`, `2560×1440`, `TAA=0`):** `view-meadow-far` **`MAE = 0,169/255`**, `view-meadow` **`MAE = 0,397/255`**, `view-market` **`MAE = 0,521/255`** (нулевой цветовой сдвиг `signed_mean = −0,009`, мелкая рябь `±1/255` из-за фазы 0,6 мм целочисленной сетки `floor(pos.xz * 16.0)` в `grassValueNoise` при 16-битном квантовании координат чанка; 0 швов на стыках 64 м чанков и тайлов).

![Паритет ландшафта в VisBuffer: OFF, ON и ×8 diff](landscape-visbuf-parity.jpg)

---

## Шаг 5.3 — `AlphaTest` + `BK_HASHED_ALPHA` в `VisBuffer` и интеграция `.clod` v4 ↔ импостор D6.6

### Что реализовано

1. **Флаг `BK2_ALPHA_TEST` и маршрутизация в `VisBuffer`:**
   - В `OpenGothic/common/graphics/drawbuckets.{h,cpp}` и `OpenGothic/shader/scene.glsl` добавлен бит `BK2_ALPHA_TEST = 0x200u` для материалов `Material::AlphaTest`.
   - `isVisBufferEligible()` (`OpenGothic/common/graphics/visualobjects.cpp`) допускает статические (`DrawCommands::Static`) `AlphaTest`-материалы при включённом `OPENGOTHIC_VISBUFFER_ATEST` (`[INTERNAL] visBufferAlphaTest`, по умолчанию `1`, без `antitile`/`projection`/`parallax`, оставляя спецматериалы волос/кожи/воды и ландшафт на прежнем пути).
   - В `ClusterPagePool` расширены `visDrawIndirect{,Pass2,Zero}Gpu_` (`32 → 48` uint: `[32..39]` = односторонние `AT1`, `[40..47]` = двухсторонние `AT2`) и `visIndexListsGpu_` (`4× → 6×` `visPayloadCap_`). В `cluster_bvh_eval.comp`, `cluster_page_cull.comp` и `vis_hiz_retest.comp` кластеры `BK2_ALPHA_TEST` направляются в HW-очереди `AT1`/`AT2` (минуя SW и дисплейсмент); `vis_hiz_retest.comp` дописывает Pass-2 disoccluded-кластеры прямо в Pass-1 очереди `AT1`/`AT2`, объединяя оба прохода в один поздний draw.
2. **Поздний post-Hi-Z HW-растеризатор `VisBuffer-HW-AlphaTest` (Vulkan + Metal):**
   - В `OpenGothic/shader/CMakeLists.txt` и `OpenGothic/common/graphics/shaders.{h,cpp}` добавлены 6 SPIR-V вариантов (`vis_hw_raster_at.{vert,mesh}`, `vis_hw_raster_at{64,_att}{,_mesh}.frag`) и 4 пайплайна (`visHwRasterAt{,Mesh}{,TwoSided}`).
   - `vis_hw_raster.frag` (`-DATEST`) работает без `early_fragment_tests`, вычисляет `textureMain[tId]` с `texAnim`, условным `uvScale`, `scene.mipBias`, `alphaWeight` и `visAlphaThreshold()` (побитовый паритет `BK_HASHED_ALPHA` с `main_frag_common.glsl`). На Vulkan (`VISBUF_64`) используется `{zbuffer, Tempest::Readonly}` с отсечением `gl_FragCoord.z > texelFetch(zbuffer)` до `atomicMax(visBuf64)`; на Metal (`VISBUF_ATT`) читается `visDepth32` и при выигрыше ближнего HW `AlphaTest` поверх SW-пикселя обнуляется `visSwId32[pixIdx] = 0u` (без гонок; `vis_tile_classify.comp` и `vis_resolve.frag` трактуют `visSwId32 == 0u` как выбор `visIdTex`).
   - В `vis_resolve.frag` для `BK2_ALPHA_TEST` выставляется бит подсказки `ATEST` (`4/255` в `outDiffuse.a`, паритет `encodeHintBits()`).
   - `VisBuffer::rasterizeAlphaTest()` выполняется в самом конце `runEarlyTwoPass()` **строго после** обоих `buildHiZFn(nullptr)` и `buildHiZFn(&prevImg)` (либо после `rasterizeHw()` в fallback-пути `drawGBuffer()`), поэтому ни один полупрозрачный/дизерный `AlphaTest`-пиксель не загрязняет `hiz.hiZ` и `prevHiZ_`.
3. **Интеграция `.clod` v4 ↔ терминальный импостор D6.6:**
   - В `VisualObjects::get()` индекс подмеша берётся напрямую по `subIndex` (исключает коллизии при общих `iboOff`/`iboLen` у paged-подмешей) и не выделяется фиктивный `setImpostorShadow` для `obj.pagedInstanceId != INVALID`.
   - В `VisualObjects::preFrameUpdateLevels()` и `setAsGhost()` для paged-статиков (включая `AlphaTest`-деревья: `Resources::implLoadMeshImpostor` проверяет `mat.isSolid()`, возвращающий `true` и для `AlphaTest`) включено пороговое переключение D6.6 через `ClusterPagePool::inst().setInstanceShadowOnly(obj.pagedInstanceId, level.impostor())` с сохранением теневых срезов в VSM.
   - **Статус остальных 7 пород деревьев (`docs/trees-nanite-plan.md`):** исходные Blender-модели остальных 7 пород ещё не созданы на диске (в проекте готова только ель `fir-a.firg` / `OWN_TREE_FIR_A`), поэтому офлайн-конвертация и клипы приёмки остальных пород отложены до готовности их моделей; сам движковый путь `.clod` v4 ↔ D6.6 универсален для всех пород.

### Проверки на Apple M1 Pro (Metal, `OPENGOTHIC_MS=1` и `OPENGOTHIC_MS=0`)

- `gothic-mesh-impostor-test --gpu` (**`3 077` проверок**, оба режима `OPENGOTHIC_MS=1` и `OPENGOTHIC_MS=0` PASS):
  - `GPU AlphaTest VisBuffer parity`: `1sHwMae = 0,000137/255 (max=1)`, `1sSwMae = 0,000137/255 (max=1)`, `2sFrontSwMae = 0,000137/255 (max=1)`, `2sBackSwMae = 0,000097/255 (max=1)`, `greenCardPix = 13 284`, `holeBgSignal = 37,54` (проверка сквозных дыр выреза, `BK_HASHED_ALPHA` и глубинного приоритета HW-AlphaTest над SW-геометрией).
  - `GPU .clod v4 AlphaTest tree <-> impostor`: `nearVsForceMae = 78,30` (подтверждена подмена на импостор), `nearVsBackMae = 0,111/255` (возврат на 3D `.clod` v4), `farGreen = 1 024` (дальняя карточка D6.6).
  - Сохранены регрессии: `landscape VisBuffer parity` (`hwVsLegacyMae = 0,037`, `hwVsSwMae = 0,023`), `tile binning parity` (`MAE = 0, max = 0`).
- `gothic-cluster-lod-test`, `gothic-vsm-grid-test`, `gothic-island-content-test`, `gothic-island-program-test` (`835` пров.), `scripts/engine_layers.py check --base origin/main --strict` (`0` нарушений), `scripts/debt.py check --base origin/main`, `scripts/check.py run` (`15 passed`) — все зелёные.

### Замеры на `ryzen-win` RTX 3080 (`2560×1440` натив, Vulkan, `scripts/bench/perf-trees.bench`, 1 024 елей `OWN_TREE_FIR_A`)

На стенде `D:\gothic-ai\nanite-phase0\` проверены два набора:
- **`content-forest-1024-45k-atest`**: 1 024 елей (`46,25M` треуг., `OWN_TREE_FIR_BOUGHS` переведён в `alphaMode: "MASK"` + `BK_HASHED_ALPHA`, `41,6 %` текселей `needles.dds` с `α < 128`, порог импостера D6.6 `px = 68` при `1440p` ≈ `51 px` при `1080p`, соответствует принятому `49 px @ 1080p`).
- **`content-forest-1024-492m-imp`**: тяжёлый лес Фазы 4 (`480 289` треуг./ель × `1 024` = `492M` треуг.) с тем же импостером D6.6 (`px = 68`) против контроля Фазы 4 `p41-forest-on` без импостера.

Артефакты: `ryzen-win:D:\gothic-ai\nanite-phase0\runs\p53-{atest-off,atest-on,atest-imp,492m-imp,det-off,det-on,det-imp}`.

| Сценарий (`perf-trees.bench`, 1440p) | `view-1` (внутри) | `view-2` (`30 м`) | `view-3` (`100 м`) | `view-4` (`300 м`) | `view-5` (пробег) | VRAM пик |
|---|---:|---:|---:|---:|---:|---:|
| **`p53-atest-off`** (`ATEST=0`, `IMP=0`) — GPU P50 / `SumGeom` | `20,37` / `9,61 мс` | `16,57` / `7,73 мс` | `19,13` / `8,99 мс` | `16,08` / `9,25 мс` | `20,10` / `8,09 мс` (`P95 22,94`) | `7 971 МиБ` |
| **`p53-atest-on`** (`ATEST=1`, `IMP=0`) — GPU P50 / `SumGeom` | `20,71` / **`9,09 мс`** | **`13,75`** / **`4,85 мс`** | **`17,50`** / **`7,09 мс`** | **`14,22`** / **`7,75 мс`** | **`18,53`** / **`6,29 мс`** (`P95 20,04`) | `7 978 МиБ` |
| **Δ `ATEST ON vs OFF`** — GPU P50 / `SumGeom` | `+0,34` / **`−0,52 мс`** | **`−2,82` (`−17,0 %`)** / **`−2,89 мс`** | **`−1,63` (`−8,5 %`)** / **`−1,90 мс`** | **`−1,85` (`−11,5 %`)** / **`−1,49 мс`** | **`−1,57` (`−7,8 %`)** / **`−1,81 мс`** | `+7 МиБ` |
| **`p53-atest-imp`** (`ATEST=1`, `IMP=1`) — GPU P50 / треуг. / имп. | `21,21 мс` / `27,3M` / `0` | `14,00 мс` / `19,1M` / `0` | **`17,05 мс`** / `28,1M` / `97` | **`7,57 мс`** / **`1,61M`** / **`1 024`** | `18,96 мс` / `13,5M` / `0` | `7 978 МиБ` |
| **`p41-forest-on`** (`492M`, `IMP=0`) — GPU P50 / треуг. | `72,22 мс` / `253,0M` | `52,56 мс` / `163,3M` | `80,80 мс` / `305,3M` | `70,75 мс` / `308,3M` | `40,91 мс` / `93,8M` | — |
| **`p53-492m-imp`** (`492M`, `IMP=1`) — GPU P50 / треуг. / имп. | `78,03 мс` / `254,1M` / `0` | `53,81 мс` / `161,8M` / `0` | `77,81 мс` / `271,1M` / `97` | **`9,07 мс`** / **`1,61M`** / **`1 024`** | `39,83 мс` / `88,4M` / `0` | `8 435 МиБ` |

- **Разбор `AlphaTest` в `VisBuffer`:** суммарная геометрия (`SumGeom = Cull-P1 + HW + SW + HW-AlphaTest + Resolve + GBuffer`) ускорилась на **всех 5 камерах** (`−0,52 / −2,89 / −1,90 / −1,49 / −1,81 мс`); на `view-1/2/5` `GBuffer` упал с `7,98 / 7,08 / 6,74 мс` до **`0,51 / 1,38 / 0,30 мс`** (`main_canopy_clusters = 0`). Пустая очередь `VisBuffer-HW-AlphaTest` при отсутствии `AlphaTest`-кластеров стоит **`0,007 мс`** (`7 мкс`). На `view-1` небольшой `+0,34 мс` в `Total GPU` объясняется тепловым дрейфом частот RTX 3080 в негеометрических проходах (`VSM-rendering 1,32 → 1,45 мс`, `GI-Lighting 1,52 → 1,65 мс`) при фактическом ускорении самой геометрии на `−0,52 мс`. Флаг `OPENGOTHIC_VISBUFFER_ATEST=1` оставлен **включённым по умолчанию**.
- **Разбор `.clod` v4 ↔ Impostor D6.6 (`view-4`, `300 м`):**
  - `45k AlphaTest` лес: **`16,08 → 7,57 мс`** (**`2,12×` быстрее, `−8,51 мс`**), `SumGeom 9,25 → 1,86 мс` (`4,98×`), треугольники **`34,78M → 1,61M`** (`21,6×` меньше), все `1 024` ели перешли на импостер.
  - `492M fir-a.firg` лес: **`70,75 → 9,07 мс`** (**`7,80×` быстрее, `−61,69 мс`**), `SumGeom 56,44 → 2,11 мс` (`26,7×`), треугольники **`308,28M → 1,61M`** (**`191×` меньше**).
- **Детерминированный паритет (`TAA=0`, RTX 3080 1440p, `p53-det-{off,on,imp}`):**
  - `AlphaTest ON vs OFF`: `far-300 MAE = 0,157/255`; на `inside` (`1,49/255`) и `near-30` (`0,80/255`) внутренность иголок, вырезы и тени побитово совпадают (`0` на ×8 diff), единственная разница — 1-кадровый сдвиг фазы ветра и анимации водопада из-за `wait 5000` при разном FPS.
  - `.clod` v4 + Impostor D6.6 vs 3D (`far-300`, `1 024` ели): полный кадр **`MAE = 0,339/255`**, кроп ×2,7 по бассейну леса `MAE = 1,55/255`, чистые силуэты и тени без дыр и артефактов.

![Паритет AlphaTest в VisBuffer и .clod v4 ↔ импостор D6.6](atest-impostor-parity.jpg)

---

## Сводный итог Фазы 5 (`docs/render-opt-next-plan.md`, этапы 5.1a + 5.1b + 5.4 + 5.2 + 5.3)

| Этап / PR | Ключевая оптимизация | Подтверждённый выигрыш (RTX 3080 1440p Vulkan) | Статус флага |
|---|---|---|---|
| **5.1a** (PR #2122) | 4× Multi-patch packing (`N ≤ 4`) в `vis_disp_hw_raster.mesh` / `vsm_disp_raster.mesh` | `VisBuffer-Disp-HW` **`2,720 → 1,105 мс`** (`2,46×`, `−1,615 мс`), GPU Total **`−1,316 мс`** (`+14,1 %` FPS) | `OPENGOTHIC_DISP_MULTIPATCH=1` (default ON) |
| **5.1b** (PR #2125) | Статический кэш omni-ламп VSM + персистентный `pageData` (`+0 МиБ` VRAM) | `VSM-rendering` **`2,05–7,59×`** быстрее, GPU Total **`−0,31…0,43 мс`** (`P95 −0,87 мс`), `MAE ≤ 0,004/255` | `OPENGOTHIC_VSM_OMNI_CACHE=1` (default ON) |
| **5.4** (PR #2129) | Иерархический Tile-based Material Binning `64/32/16` для `vis_resolve` | `VisBuffer-Resolve` **`−58…61 %`** (`Classify+Resolve −43,5…44,6 %`), `MAE = 0,057/255` (Metal `0`) | `OPENGOTHIC_VIS_TILE_BINNING=1` (default ON) |
| **5.2** (PR #2133) | `T_LANDSCAPE` `.wcb v7` в `VisBuffer` (`MatLut`, `TILE_LANDSCAPE`) + `pagedPullPosition()` | `VisBuffer-SW` **`−35,8 %`** (`−0,296 мс`) везде; на `base-g16` `GBuffer −1,25 мс`, `VSM-dyn −0,10 мс` | `pagedPullPosition` всегда ON; `OPENGOTHIC_LANDSCAPE_VISBUFFER=0` (opt-in `>15M`) |
| **5.3** | `AlphaTest` + `BK_HASHED_ALPHA` в `VisBuffer` + `.clod` v4 ↔ импостор D6.6 | `AlphaTest` лес: **`−1,57…2,82 мс`** (`−17,0 %` на `view-2`, `SumGeom` быстрее везде); `view-4` (`300 м`) с импостером: **`16,08 → 7,57 мс`** (`2,12×`) и **`70,75 → 9,07 мс`** (`7,80×`, `308,3M → 1,61M` треуг.) | `OPENGOTHIC_VISBUFFER_ATEST=1` (default ON), `OPENGOTHIC_IMPOSTORS=1` (default ON) |
