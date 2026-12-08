# План Фазы 6: оптимизации рендера после завершения Nanite Фаз 0–5

Связанные документы: [план Nanite-геометрии](nanite-geometry-plan.md), [план Фазы 5](render-opt-next-plan.md), [отчёт Фазы 5](../reports/engine/2026-12-07-nanite-phase5/README.md), [план графики современного уровня](graphics-plan.md), [кластерный рендер деревьев](trees-nanite-plan.md), [карта рендера](map/engine-render.md).

## Как работает сейчас

### Базовая линия после завершения Фазы 5 (`main`, PR #2122, #2125, #2129, #2133, #2134)

После завершения Фаз 0–5 (2-pass Hi-Z `VisBuffer` HW/SW + `pagedPullPosition()`, 4× multi-patch дисплейсмент, кэш статических солнечных и omni-ламп VSM с персистентным `pageData`, иерархический `64/32/16` tile binning `vis_resolve`, `T_LANDSCAPE` в `VisBuffer` opt-in, `AlphaTest` + `BK_HASHED_ALPHA` в `VisBuffer` и `.clod` v4 ↔ импостор D6.6) базовая геометрия перестала быть главным узким местом в городе и на дальних планах.

Профилирование на `ryzen-win` (RTX 3080, нативные `2560×1440`, Vulkan, полные GPU-таймеры `frameprofile.csv.gpu.csv` и CPU-зоны `frameprofile.csv`) выявляет 5 новых доминирующих статей бюджета кадра:

| Сцена (`2560×1440` натив, RTX 3080) | GPU P50 | Главные оставшиеся проходы GPU (P50) | CPU (`tick` + `encode`) |
|---|---:|---|---:|
| `highpoly-nanite` `view-1-closeup` (`4 м`, `DISP=1`) | **10,63 мс** | `VisBuffer-Resolve` **1,42 мс** (13,3 %), `VisBuffer-Disp-HW` **1,07 мс** (10,1 %), `Grass` **0,70 мс**, `GI-Lighting` **0,64 мс**, `AmbientLight` **0,62 мс**, `DirectSunLight-VSM` **0,58 мс**, `GI-Alloc` **0,26 мс** | `~5,3 мс` (`encode 3,08 мс`) |
| `highpoly-nanite` `view-2/3` (город / облёт) | **10,08 / 10,80 мс** | `GBuffer` **1,12 / 1,66 мс**, `VisBuffer-SW` **0,54 / 0,81 мс**, `GI-Lighting+Alloc` **0,97 / 0,73 мс**, `DirectSunLight-VSM` **0,42 / 0,50 мс**, `AmbientLight` **0,41 / 0,48 мс**, `Update globals` **0,47 / 0,50 мс**, `VSM-dynamic-overlay` **0,33 / 0,44 мс**, `VSM-static-dirty` **0,22 / 0,28 мс** | `tick 2,58 мс` + `encode 2,69 мс` (`encode_record 2,03 мс`, `parallel_animation 0,82 мс`) |
| `perf-harbour-night` `view-1..4` (ночная гавань) | **5,88…7,08 мс** | `VisBuffer-Resolve` **0,61…0,96 мс** (10–16 %), `GI-Lighting+Alloc` **0,72…0,93 мс** (12–15 %), `AmbientLight` **0,43…0,48 мс**, `VisBuffer-Disp-HW` **0,14…1,02 мс**, `WetSurfaces` **0,12 мс**, `LightFog-apply` **0,11 мс** | `tick 1,3…2,1 мс` + `encode 2,0…2,3 мс` |
| `perf-trees.bench` `view-1/2/3/5` (`1 024` елей `AlphaTest`) | **14,00…21,21 мс** (`view-4`: **7,57 мс**) | `VisBuffer-HW-AlphaTest` **2,68…6,48 мс** (**19–31 %**), `GI-Lighting+Trace+Alloc` **0,96…3,11 мс** (**13–16 %**), `VisBuffer-Resolve` **0,31…1,43 мс**, `Reflections+SurfaceRefl-trace` **1,70 мс** (`view-3`), `DirectSunLight+Ambient` **1,02…1,45 мс**, `VSM-dynamic-overlay` **0,26…0,55 мс** | `encode ~2,4 мс` |

### Ключевые узкие места в коде

1. **`VisBuffer-HW-AlphaTest` и `VIS_RESOLVE_HEAVY`:**
   - В `OpenGothic/shader/materials/vis_hw_raster.frag` (`-DATEST`) сначала выполняется анизотропный `texture(sampler2D(textureMain[tId], ...))`, и лишь потом проверяется `zbuffer`, а текущий `depthKey` в `visBuf64[pixIdx]` не проверяется до выборки текстуры вообще. В хвое с 15–30 слоями овердроу 70–85 % текстурных чтений уходят впустую за уже записанной ближней иглой.
   - Мелкие (`1–4 px`) треугольники `AlphaTest` идут целиком через HW-меш-шейдер с `2×2` quad overdraw (`4×` лишних сэмплов), а при `> 524 288` кластеров (`DefaultVisPayloadCap`) на `view-3/4` без импосторов возникает перелив в `GBuffer`.
   - В `OpenGothic/shader/materials/vis_tile_classify.comp` 4-я (уже выделенная в `visTileCounts`/`visTileLists`) корзина не занята: листва (`rigPoseRef != 0`, `BK_FOLIAGE`, `BK_CROWN`) и дисплейсмент/POM свалены в один тяжёлый uber-шейдер `VIS_RESOLVE_HEAVY` (`1,42 мс` в `view-1-closeup` и лесу).
2. **Двойное чтение G-буфера в `DirectSunLight-VSM` + `AmbientLight`:**
   - В `OpenGothic/common/graphics/renderer.cpp:1037-1044` `drawShadowResolve()` и `drawAmbient()` уже идут подряд внутри **одного** `Tempest` render pass (`sceneLinear`, `{zbuffer, Tempest::Readonly}`), но как два отдельных fullscreen-треугольника (`renderer_lighting.cpp`, `renderer_gi.cpp`). Оба с нуля читают `gbufDiffuse`, `gbufNormal`, `gbufOrm`, `zbuffer` (`~150 МБ` лишнего трафика VRAM на 1440p), дважды распаковывают нормаль/позицию/wetness и выполняют RMW-блендинг в `sceneLinear`.
3. **Избыточная работа RT-GI (`GI-Alloc` + `GI-Lighting`):**
   - В `OpenGothic/common/graphics/renderer_gi.cpp:524, 547` оба прохода `probeVote` и `probeAlocation` запускаются на **полное разрешение экрана `sceneDepth.size()`** (`3,69M × 2 = 7,37M` потоков каждый кадр на 1440p) ради разреженной сетки зондов шагом `25 см…8 м`.
   - В `renderer_gi.cpp:611-644` `probeRelight` диспатчит лучи по всем `gi.maxProbes` слотам (включая неактивные/вышедшие из вида), а формула `relitPeriod` уменьшает период с `8 → 4` при просадке FPS — удваивая нагрузку RT-GI именно в тяжёлых кадрах леса.
4. **Полноразрешённые отражения, пустые проходы VSM и `Update globals`:**
   - В `OpenGothic/common/graphics/renderer_reflections.cpp:80-119, 205-250` `SurfaceRefl-trace` (`0,63 мс`) и `Reflections-trace` (`1,07 мс`) трассируют 1 луч на каждый полноразрешённый пиксель `2560×1440` в полноразрешённые `RGBA16F` буферы, хотя сразу за ними уже работает temporal-аккумуляция (`Pass 2`).
   - В `OpenGothic/common/graphics/renderer_vsm.cpp:391-407` `VSM-static-dirty` (`0,17–0,28 мс`) запускает `visibilityVsm` + `drawVsm` даже при нуле грязных страниц, а `copyVsmFrame` выполняется независимо от `vsmStatsFrames`.
   - В `OpenGothic/common/graphics/sceneglobals.cpp:489-501` и `visualobjects.cpp:1208-1215` под маркером `Update globals` (`0,47–0,50 мс` в городе) выполняется серия мелких `copyBuf` compute-диспатчей и `commit()` с барьерами в начале кадра.
5. **CPU `encode_record` (`2,0–2,6 мс`) под `120+ FPS` / TAAU:**
   - При включённом TAAU (`6–8 мс` GPU) и на GPU класса RTX 4080+ запись команд рендера (`encode_record`) и оставшиеся не-indirect draw-вызовы становятся потолком FPS в городе.

### Принципы плана

- **Паритет Vulkan + Apple Silicon Metal:** каждая оптимизация сохраняет рабочие пути на обеих платформах и не ломает TBDR render pass на Metal.
- **Строгие откатные флаги:** каждая новая оптимизация имеет `OPENGOTHIC_*` / `[INTERNAL]` переключатель с приоритетом `env > ini` и автоматический откат.
- **Инвариант симуляции:** все изменения остаются в слое `platform` (`scripts/engine_layers.py --strict` = `0` нарушений), сохраняя 100 % побитовый паритет симуляции.
- **Бюджет замеров:** 3–5 вариантов на этап по 1 прогону на `ryzen-win` (RTX 3080, 1440p) + детерминированный паритет (`TAA=0`, `MAE ≤ 0,5/255`) + `gothic-mesh-impostor-test --gpu` на Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `=0`).

---

## Оптимизации Фазы 6

### Этап 6.1 — `VisBuffer-AlphaTest` (pre-texture reject + SW Compute AlphaTest) и 4-я корзина `VIS_RESOLVE_FOLIAGE` — **ЗАВЕРШЁН**

- **Цель:** срезать `VisBuffer-HW-AlphaTest` в лесах (`2,68…6,48 мс`) и разгрузить `VisBuffer-Resolve` (`1,42 мс` в `view-1` леса и `view-1-closeup`).
- **Модули:** `OpenGothic/shader/materials/{vis_hw_raster.frag,vis_sw_raster.comp,vis_tile_classify.comp,vis_resolve.frag,cluster_bvh_common.glsl,cluster_bvh_eval.comp,cluster_page_cull.comp,vis_hiz_retest.comp}`, `OpenGothic/common/graphics/{visbuffer.*,clusterpagepool.*,shaders.*,renderer_settings.cpp}`, `OpenGothic/shader/CMakeLists.txt`.
- **Реализация и решение по подшагам:**
  1. **6.1a — Pre-texture depth/VisBuf64 reject (`OPENGOTHIC_VISBUFFER_ATEST_EARLY_REJECT=1`) + размер очередей (`visPayloadCap_`):** в `vis_hw_raster.frag` (`-DATEST`) ранняя проверка `zbuffer` + `visBuf64` (Vulkan) / `visDepth32` (Metal) до выборки текстуры; `visPayloadCap_` увеличен до `1 048 576` при `clusterPoolMb ≥ 256` (`OPENGOTHIC_VIS_PAYLOAD_CAP`), что убрало перелив `view-3/4` леса обратно в `GBuffer`.
  2. **6.1b — SW Compute AlphaTest (`vis_sw_raster_at64.comp` / `vis_sw_raster_at32_{depth,id}.comp`, `OPENGOTHIC_VISBUFFER_ATEST_SW=0` opt-in, `_PX=16`):** код и GPU-тесты реализованы и верифицированы (`MAE = 0` на Metal/Vulkan), но замер на RTX 3080 (`perf-trees.bench`) показал чистое замедление `+0,133…+0,443 мс` против HW Mesh Shaders + TMU с 6.1a, поэтому переключатель по умолчанию установлен в **`0` (opt-in)**.
  3. **6.1c — 4-я корзина `VIS_RESOLVE_FOLIAGE` (`OPENGOTHIC_VIS_FOLIAGE_BIN=1`):** задействован `TILE_FOLIAGE_BIT = 8u` в `vis_tile_classify.comp` и собрана облегчённая пермутация `VIS_RESOLVE_FOLIAGE` в `vis_resolve.frag`.
- **Итоги приёмки ([подробный отчёт](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-61--visbuffer-alphatest-и-4-я-корзина-vis_resolve_foliage)):** на `ryzen-win` RTX 3080 `perf-trees.bench` (`1440p`) — `−1,674 мс` (`−8,5 %`, `view-1`) и `−1,467 мс` (`−8,1 %`, `view-5`), `VisBuffer-HW-AlphaTest` `−20,6…−20,8 %`, `VisBuffer-Resolve` `−19,0…−22,6 %`, `GBuffer` `view-3` `−0,725 мс` (0 перелива); `highpoly-nanite.bench` — `0` регрессий (`10,011 / 9,460 / 10,122 мс`); Metal `gothic-mesh-impostor-test --gpu` (`MS=1/0`, `3 097` пров.) — PASS.

---

### Этап 6.2 — Half-Res `probe_ambient` и совместный двусторонний апсемпл (поворот после эксперимента `OpaqueLighting`) — **ЗАВЕРШЁН**

- **Цель:** снизить стоимость диффузной выборки GI-зондов в `AmbientLight` (`0,37–0,65 мс` в `1440p`) на `29–39 %` без потерь качества на границах глубины/нормалей и без регрессии SM occupancy.
- **Отрицательный результат исходной идеи `OpaqueLighting` (`DirectSunLight-VSM` + `AmbientLight`):** на `ryzen-win` RTX 3080 (`1440p`) объединённый uber-шейдер `opaque_lighting_vsm_probes_orm` замедлил освещение во всех 8 ракурсах (`+5,7…+13,2 %`, `+0,043…+0,178 мс`; `perf-trees/view-1` при `1710 MHz`: `1,346 → 1,523 мс`, `GPU Total 18,739 → 19,426 мс`) из-за роста VGPR-давления (SH-массивы `sh[7]` + VSM) и падения occupancy, тогда как второе чтение G-буфера в отдельном `AmbientLight` уже попадает в L2-кэш. Ветка `OpaqueLighting` отброшена в пользу Half-Res `probe_ambient`.
- **Модули:** `OpenGothic/common/graphics/{giambienthalfres.h,renderer.h,renderer_settings.cpp,renderer_gi.cpp,renderer.cpp,shaders.{h,cpp}}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/lighting/rt/{probe_ambient_common.glsl,probe_ambient_half.comp,probe_ambient_apply.frag,probe_ambient.frag}`, `OpenGothic/shader/CMakeLists.txt`.
- **Реализация:**
  - `probe_ambient_half.comp` (`ceil(W/2) × ceil(H/2)`, `GI-Ambient-Half` в `LightingPrep` при `cmd.setFramebuffer({})`) выбирает ближайший не-небесный пиксель `2×2`-квада, хранит значения в единицах `probeStoreScale` внутри `RGBA16F` (исключая FP16-переполнение при яркости `> 65504`), безусловно считает `skyVisibilitySum` и пишет `halfDiffSky` (`RGBA16F`), `halfDepth` (`R32F`), `halfNormal` (`R32U`), `halfFolCrown` (`RGBA16F`).
  - `probe_ambient_apply.frag` (в существующем `sceneLinear` `Tempest::Readonly` render pass) делает 4-tap depth (`sigma = 6 %`) + normal (`ndot^8`) joint bilateral upsample с `bestTap`-фоллбеком, умножает на `1 / probeStoreScale` строго после апсемпла и оценивает полноразрешённые BRDF (`contactAo`, `hair`, `eye`, `skin`, `ownMaterial`, `wetCoat`, `cloth`, `crownThrough`, `emissive`).
  - Переключатель: `OPENGOTHIC_GI_AMBIENT_HALF_RES=0|1` / `[INTERNAL] giAmbientHalfRes=0|1` (default `1`, `override > env > ini`; `=0` возвращает полноразрешённый `probe_ambient.frag`).
- **Итоги приёмки ([отчёт 6.2](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-62--half-res-probe_ambient-и-совместный-двусторонний-апсемпл)):** на `ryzen-win` RTX 3080 (`1440p`) ускорение Ambient-прохода составило **`−29,3…−38,6 %`** (**`−0,113…−0,249 мс`**, `1,41×…1,63×`) во всех 8 ракурсах (`highpoly-nanite`: `0,583 → 0,400 / 0,385 → 0,272 / 0,450 → 0,308 мс`; `perf-trees`: `0,625 → 0,389 / … / 0,645 → 0,396 мс`); детерминированный паритет `TAA=0` (`view-1-closeup`): **`MAE = 0,383/255`** (`<= 0,5/255`), нулевой ореол на хвое/стенах; Apple M1 Pro Metal (`OPENGOTHIC_MS=1/0`) `gothic-mesh-impostor-test --gpu` (`51 510` пров., `flatMae = 0,000326`, `edgeMaxErr = 0,000977`, `0` NaN/Inf) и все юнит-тесты — PASS.
---

### Этап 6.3 — Оптимизация RT-GI (`GI-Alloc` + `GI-Lighting` + стабильный бюджет лучей) — **ЗАВЕРШЁН**

- **Цель:** сократить суммарную стоимость `GI-Alloc + GI-Trace + GI-Lighting` (`0,73…3,11 мс`) на **`−0,5…1,4 мс`** во всех сценах (особенно в лесах и ночной гавани).
- **Модули:** `OpenGothic/common/graphics/{giopt.h,renderer.h,renderer_settings.cpp,renderer_gi.cpp}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/lighting/rt/{probe_common.glsl,probe_allocation.comp,probe_aux.comp,probe_lighting.comp}`.
- **Реализация:**
  1. **6.3a — Шашечный (2×2 jittered) `GI-Alloc` (`OPENGOTHIC_GI_ALLOC_STRIDE=1|2` / `[INTERNAL] giAllocStride=2`, `env > ini`):** `probeVote` и `probeAlocation` запускаются на `ceil(W/2) × ceil(H/2)` со сдвигом `(frameId & 1u, (frameId >> 1u) & 1u)` (`tidSh == 0xFFFFFFFFu` guard на тайлах вне нечётного края) и автоматическим полноэкранным прогревом при `restart || lightReset || !camHistory.continuous`.
  2. **6.3b — Active-probe indirect `GI-Lighting` и стабильный `relitPeriod` (`OPENGOTHIC_GI_ACTIVE_DISPATCH=0|1`, `OPENGOTHIC_GI_STABLE_RELIT=0|1`, default `1`):** `probeMakeHash` / `probeMakeHashOrdered` вставляют все живые зонды в `hashTable` и одновременно формируют компактный `gi.activeProbes` с 3 indirect-командами (`relightCmd`, `relightNewCmd`, `lightingCmd`, cap `65535u` + stride-циклы с равномерным `barrier()`), а `computeRelitPeriod` держит пол `8u` без удвоения лучей при просадке FPS с точным `alpha = 1 - exp(-dt / giTau)`.
- **Итоги приёмки ([отчёт 6.3](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-63--оптимизация-rt-gi-gi-alloc--gi-lighting--стабильный-relitperiod)):**
  - На `ryzen-win` RTX 3080 (`1440p` натив): `GI-Alloc` ускорен на **`−48,5…−57,1 %`** (`−0,112…−0,163 мс`) во всех 12 ракурсах; `GI-Lighting` на **`−8,6…−22,9 %`** (`−0,055…−0,274 мс`); в `perf-harbour-night` GPU Total снижен во всех 4 видах на **`−0,174…−0,239 мс`** (`−2,5…−3,9 %`); в `perf-trees` `view-5` суммарный GI **`−1,104 мс`** (`GI-Trace −40,7 %` / `−0,657 мс`), GPU Total **`17,697 → 16,984 мс` (`−0,713 мс`, `−4,0 %`)**; детерминированный `TAA=0` (`view-1-closeup`): **`MAE = 0,228/255`** (`<= 0,3/255`).
  - Сходимость день→ночь (`OPENGOTHIC_GI_JUMP_RESET=0`): контракт `60 FPS` (`dt = 16,67 мс`, `<= 1,1 с`) и визуальная последовательность `hut`/`cave` (`30 FPS` `dt = 33 мс`, ~`1,9–2,0 с` при поле `relitPeriod = 8u`).
  - Apple M1 Pro Metal (`OPENGOTHIC_MS=1/0`): `gothic-mesh-impostor-test --gpu` (`53 147` пров.), `gothic-{cluster-lod,vsm-grid,island-content,island-program}-test`, и `1 808` boundary-проб Challenger — **PASS**.

---

### Этап 6.4 — Half-res / Checkerboard отражения (`Reflections-trace` + `SurfaceRefl-trace`), GPU-skip пустого VSM и `Update globals` — **ЗАВЕРШЁН**

- **Цель:** срезать **`−0,7…1,5 мс`** в сценах с водой/мокрыми поверхностями (`view-3` леса, гавань, дождь) и ускорить `VSM-static-dirty` / `Update globals`.
- **Модули:** `OpenGothic/common/graphics/{globalsopt.h,reflections.h,vsmcache.h,renderer.{h,cpp},renderer_settings.cpp,renderer_reflections.cpp,renderer_vsm.cpp,shaders.{h,cpp},sceneglobals.cpp,lightgroup.cpp,clusterpagepool.{h,cpp},drawcommands.{h,cpp},visualobjects.{h,cpp},worldview.{h,cpp}}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/CMakeLists.txt`, `OpenGothic/shader/copy_globals.comp`, `OpenGothic/shader/lighting/rt/surface_reflection*`, `OpenGothic/shader/water/water_reflection*`, `OpenGothic/shader/virtual_shadow/vsm_omni_cache_sync.comp`.
- **Реализация:**
  1. **6.4a — Half-Res 2×2 вращающиеся отражения (`OPENGOTHIC_REFL_HALF_RES=0|1` / `[INTERNAL] reflectionsHalfRes=1`):** `SurfaceRefl-trace` и `Reflections-trace` (варианты `-DHALF_RES` для `MS=1` и `MS=0`) трассируются на `ceil(W/2) × ceil(H/2)` со сдвигом фазы по счётчикам `surfaceRefl.frame` / `waterRefl.frame` (`TAA=0`-независимо); `Pass 2` (`*_taa.frag`) хранит полноразрешённый `history[0/1]`, восстанавливает пропущенные пиксели 4-tap depth/normal билатеральным фильтром с `resolveRepPx` без протечек на берегах/краях материалов и смягчает variance clamp на статических зеркалах (`roughness < 0.10`), а `water_reflection_apply.frag` масштабирует `rayT` по `rawSz != fullSz`.
  2. **6.4b — GPU-skip пустого `VSM-static-dirty` + условный `copyVsmFrame` (`OPENGOTHIC_VSM_EMPTY_SKIP=0|1` / `[INTERNAL] vsmEmptySkip=1`):** `vsm_omni_cache_sync.comp` (после `memoryBarrierBuffer(); barrier();`) заполняет 28-словный `vsm.cacheDraw` indirect-командами `{0, 1, 1, 0}` при `dirtyVsm.header.pageCount == 0`, переводя `vsmVisibilityPass`, `vsmCullMeshlets` и однобатчевый `ClusterPagePool::cullVsm` (BVH и flat `CBVH=0`) на `dispatchIndirect` при безусловном `vsmPackDraw0`; оба вызова `copyVsmFrame` защищены `if(settings.vsmStatsFrames)`.
  3. **6.4c — Батчинг и профилирование `Update globals` (`OPENGOTHIC_GLOBALS_BATCH=0|1`, `OPENGOTHIC_GLOBALS_PROFILE_MARKERS=0|1`):** объединение 5× `copyBuf` для `uboGlobal[0..4]` в один compute `copy_globals.comp`, замена ежекадрового PCIe CPU zero-upload `pagePriorityGpu_` в `ClusterPagePool::prepareFrame` на GPU `visClear` (`alignedClearBytes` + `feedbackScratch_` reuse), единый staging-буфер в `DrawCommands::commit` и опциональные маркеры `Globals-{ubo,lights,clusters,instances,drawcmd,buckets,clusterpool,visibility0}`.
- **Итоги приёмки ([отчёт 6.4](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-64--half-res-отражения-gpu-skip-vsm-и-батчинг-update-globals)):**
  - `ryzen-win` RTX 3080 (`1440p` натив): на водно-лесной сцене `perf-trees/view-3` `Reflections-trace` **`1,059 → 0,388 мс` (`−63,3 %`)**, `SurfaceRefl-trace` **`0,620 → 0,327 мс` (`−47,3 %`)**, суммарно отражения **`−0,830 мс` (`−43,8 %`)**, **GPU Total `15,858 → 15,084 мс` (`−0,773 мс`, `−4,9 %`)**; в `highpoly-nanite/view-3` `Reflections-trace −57,9 %`, `SurfaceRefl-trace −43,2 %`; в `perf-harbour-night` `Reflections-trace −70,4…−70,8 %`, `VSM-static-dirty −17,1…−20,0 %`, `Update globals −4,9…−14,0 %` (`Globals-ubo = 0,0031 мс`, `Globals-clusterpool = 0,0000 мс` med); экономия на полуразрешённых `RGBA16F` `raw`-буферах `−21,1 МиБ` на проход.
  - Детерминированный паритет `TAA=0` (`view-1-closeup`): **`MAE = 0,114/255`** (`<= 0,5/255`).
  - Apple M1 Pro Metal (`OPENGOTHIC_MS=1/0`): `gothic-mesh-impostor-test --gpu` (`71 616` пров.), `gothic-vsm-grid-test` (`79 159` пров.), `gothic-{cluster-lod,island-content,island-program}-test`, Challenger (`MS=1/0` odd `65×33`/`1×1` + stationary/multi-chunk VSM + canary `visClear`) — **PASS**.

---

### Этап 6.5 — CPU `encode_record` (`1,28–1,40 мс` при TAAU `0.5`) и перенос хвоста пород деревьев

- **Статус:** **завершён (CPU `encode_record`, 6.5a+6.5b); 7 оставшихся пород деревьев отложены (исходных Blender-моделей в репозитории нет, кроме ели А `fir`).**
- **Переключатели (`override > env > ini`, все по умолчанию ВКЛ кроме маркеров):**
  - `OPENGOTHIC_ENCODE_BATCH=0|1` / `[INTERNAL] encodeBatch=1`
  - `OPENGOTHIC_ENCODE_PROFILE_MARKERS=0|1` / `[INTERNAL] encodeProfileMarkers=0`
  - `OPENGOTHIC_VK_ENCODE_BATCH=0|1` (env, default `1`, слой Vulkan в `Tempest`)
- **Модули:** `OpenGothic/common/graphics/{encodebatch.h,drawcommands.{h,cpp},treeboughrender.cpp,clusterpagepool.{h,cpp},visbuffer.{h,cpp},renderer.{h,cpp},renderer_settings.cpp,renderer_vsm.cpp,renderer_post.cpp,shaders.{h,cpp},worldview.cpp}`, `OpenGothic/common/graphics/pfx/{pfxobjects.{h,cpp},pfxbucket.{h,cpp}}`, `OpenGothic/common/graphics/grass/grassfield.h`, `OpenGothic/common/{settings.cpp,frameprofile.{h,cpp}}`, `OpenGothic/shader/{CMakeLists.txt,virtual_shadow/vsm_cache_reset.comp}`, `OpenGothic/lib/Tempest/Engine/gapi/{resourcestate.{h,cpp},vulkan/{vpoolcache.{h,cpp},vcommandbuffer.{h,cpp},vpushdescriptor.cpp,vtexture.{h,cpp}}}`.
- **Реализация:**
  1. **6.5a (CPU-батчинг команд и профилирование):** `EncodeBatchOpt` + предзапечённые таблицы `BakedDrawTable`/`historySlices[3][2]`, детерминированный `pipeSortKey` с сохранением порядка для `Ghost`/`AdditiveLight`/`Transparent`, дедупликация `PassBindState` (с корректными переходами `bindless ↔ !bindless` и `sharesImpl`) и `PfxObjects`/`PfxBucket` (`PfxBindState` без кэширования `L_Pfx`/`pushData`), пропуск пустых `"Grass"`-маркеров и 8 опциональных CPU-зон `Encode{HiZ,Vsm,VisBuffer,GBufferDraws,GrassDraw,PfxDraw,PreShadow,LightingInner}`.
  2. **6.5b (глубокая оптимизация измеренных горячих точек `p65-hp-prof`):** диагностика по 8 подзонам показала, что `DrawCommands`+`PFX` занимают лишь `0,060 мс` при `encode_record_ns = 1,518 мс`, поэтому оптимизированы реальные источники: `ClusterPagePool::prepareFrame` (постоянные scratch-векторы, 64-битный скан `feedbackScratch_`, `O(log N)` `assetPageRanges_`, персистентные `uploadStaging_[fi]`/`uploadSlotStaging_[fi]`, линейная `groupActiveInstances` и единый `cullBindingsSnapshot`), пропуск мёртвых `VisBuffer-Disp-SW` ×2 при `dispSwPx <= 0.f`, слияние `VSM-cache-sync` в `vsm_cache_reset.comp`, свёртка пустого `Reactive-clear` в `HairOIT-Resolve`/`Translucent`, и Vulkan fast-paths в `Tempest` (`VCommandBuffer` L1 кэш bindless-дескрипторов с `VPoolCache::epoch`, inline `labelBuf[48]` в `VFrameProfileQueries::Region`, `VPushDescriptor::write()` без обнуления стека, lock-free `VTexture::mipViews` и per-target маска стадий в `ResourceState::onUavUsage`).
  3. **Породы деревьев:** проверено, что в репозитории присутствуют только исходники ели А (`scripts/content/mesh3d/blender/fir*`); остальные 7 пород отложены до появления исходных Blender-моделей.
- **Итоги приёмки ([отчёт 6.5](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-65--оптимизация-cpu-encode_record-и-vulkan-записи-команд)):**
  - На `ryzen-win` RTX 3080 (`highpoly-nanite.bench`, TAAU `0.5`, `1280×720 → 2560×1440`) траектория `encode_record_ns` за Фазы 6.4+6.5 снижена с **`1,902 мс`** (`p64-hp-off` натив) и `1,625 мс` (`p64-hp-on`) до **`1,284–1,404 мс`** (`p65b-hp-11`, `dt = 8,0 мс` ≈ `125 FPS`, GPU `4,82–4,92 мс`), а изолированный 6.5b A/B (`0/0 → 1/1`) дал **`−0,302 мс`** в P95 `view-2-flythrough` (`2,439 → 2,137 мс`, `visibility_cpu_ns` mean `0,213 → 0,176 мс`, `−17,4 %`) и `−0,025…−0,041 мс` медианы по ракурсам; на охлаждённом `perf-trees` (`p65b-trees-11`) нулевая регрессия GPU и быстрее `p64-trees-on` на всех 5 видах (`−0,25…−0,75 мс`, `view-1` `18,29 → 17,54 мс`, `view-4` `7,18 → 6,93 мс`).
  - Apple M1 Pro Metal (`OPENGOTHIC_MS=1/0`): `gothic-mesh-impostor-test` (`548` CPU, `71 884` GPU `MAE = 0, max = 0` на `EncodeBatch`, `PfxObjects`, `Reactive-clear`, `VisBuffer-Disp-SW`, `vsm_cache_reset.comp`), Challenger (`1M` оп. `ResourceState`, `ClusterPagePool`, `vsm_cache_reset`), `engine_layers.py --strict` = `0`, `debt.py` = `0`, `check.py run` (`15/15`) — **PASS**.

---

## Граф зависимостей и порядок выполнения

```mermaid
flowchart LR
    P61a["6.1a Pre-texture reject ATEST<br/>(быстрая победа)"] --> P61b["6.1b SW Compute AlphaTest"]
    P61a --> P61c["6.1c VIS_RESOLVE_FOLIAGE<br/>(4-я корзина)"]
    P62["6.2 Half-Res probe_ambient<br/>(Joint Bilateral Upsample)"]
    P63["6.3 RT-GI<br/>(2x2 Alloc + Active Relight)"]
    P64["6.4 Reflections half-res<br/>+ VSM skip + Update globals"]
    P65["6.5 CPU encode_record<br/>(+ 7 пород по готовности)"]

    P61c --> P62
    P62 --> P63
    P63 --> P64
    P64 --> P65
```

- Этапы **6.1**, **6.2**, **6.3**, **6.4**, **6.5** архитектурно слабо связаны и могут сдаваться отдельными чистыми PR в `main` строго по порядку с накопительной проверкой бюджета.
- Каждый этап сдаёт: код + откатной флаг + GPU-контракт в `gothic-mesh-impostor-test --gpu` (Apple M1 Pro Metal, `OPENGOTHIC_MS=1` и `=0`) + замеры на RTX 3080 (`2560×1440` Vulkan) + детерминированный паритет (`TAA=0`) и сжатый пруф-лист в `reports/engine/2026-12-08-nanite-phase6/README.md` + обновление `docs/features/engine-streaming.md` и данного плана.

---

## Сводная таблица этапов и ожидаемого эффекта (RTX 3080 `2560×1440` натив)

| Этап | Содержание | Ожидаемый выигрыш | Стенды и ворота приёмки |
|---|---|---|---|
| **6.1** | `VisBuffer-AlphaTest`: pre-texture `zbuffer`/`visBuf64` reject + SW Compute AlphaTest + 4-я корзина `VIS_RESOLVE_FOLIAGE` | **`−2,0…4,0 мс`** в лесах (`perf-trees`), **`−0,2…0,4 мс`** в `VisBuffer-Resolve` | `perf-trees.bench`, `highpoly-nanite`, Metal `gothic-mesh-impostor-test --gpu`, `MAE ≤ 0,5/255` |
| **6.2** | Half-Res `probe_ambient` + 4-tap depth/normal joint bilateral upsample (**завершён**; `OpaqueLighting` отброшен после регрессии `+5,7…13,2 %` VGPR) | **`−29,3…−38,6 %` Ambient** (**`−0,113…−0,249 мс`** на RTX 3080 `1440p` во всех 8 ракурсах) | `highpoly-nanite`, `perf-trees`, `MAE = 0,383/255` (`TAA=0`), Metal `gothic-mesh-impostor-test --gpu` (`51 510` пров.) |
| **6.3** | `GI-Alloc` 2×2 jitter + `GI-Lighting` active-probe `dispatchIndirect` + стабильный `relitPeriod` (**завершён**) | **`GI-Alloc −48,5…−57,1 %`**, **`GI-Lighting −8,6…−22,9 %`**, **`−1,10 мс` GI в лесу** (`−0,71 мс` GPU `view-5`, `−0,17…0,24 мс` ночью) | `highpoly-nanite`, `perf-harbour-night`, `perf-trees`, `MAE = 0,228/255` (`TAA=0`), Metal `gothic-mesh-impostor-test --gpu` (`53 147` пров.) |
| **6.4** | Half-res/2×2 отражения + GPU-skip пустого `VSM-static-dirty` + батчинг `Update globals` (**завершён**) | **`−0,83 мс` отражений в `perf-trees/view-3`** (`GPU −0,77 мс / −4,9 %`), **`Reflections-trace −57…71 %`**, **`VSM-dirty −17…20 %`**, **`Update globals −4,4…14 %`**, `−21,1 МиБ` на `RGBA16F` | `highpoly-nanite`, `perf-harbour-night`, `perf-trees` (`view-3`), `MAE = 0,114/255` (`TAA=0`), Metal `71 616` + VSM `79 159` |
| **6.5** | CPU `encode_record` (`DrawCommands`/`PFX`/`ClusterPagePool`/`VisBuffer`/`VSM`/`Reactive-clear` + `Tempest` Vulkan L1) (**завершён**; 7 пород отложены до исходников Blender) | **`1,90 → 1,28–1,40 мс`** CPU `encode_record_ns` (Фазы 6.4+6.5, `dt=8,0 мс` = `125 FPS` TAAU `0.5`), **`view-2 P95 −0,302 мс`**, `perf-trees GPU −0,25…−0,75 мс` | `highpoly-nanite` (TAAU `0.5`), `perf-trees`, Metal `71 884` (`MAE=0`), `engine_layers --strict`, `debt.py` |

### Оценочный кумулятивный эффект Фазы 6 (нативные `2560×1440`, RTX 3080)

- **Город (`highpoly-nanite`, `view-2/3`):** `10,1–10,8 мс` → **`~7,8–8,5 мс`** (**`−2,0…2,5 мс`**, **`+25…30 %` FPS** в нативном `1440p` без апскейла!).
- **Ночная гавань (`perf-harbour-night`):** `5,9–7,1 мс` → **`~4,7–5,6 мс`** (**`−1,2…1,5 мс`**, **`180–210 FPS`**).
- **Плотный лес `AlphaTest` (`perf-trees.bench`, `1 024` елей):** `14,0–21,2 мс` → **`~9,5–14,5 мс`** (**`−4,5…6,5 мс`**, **`+45…55 %` FPS**; на `view-4` `300 м` с импостерами — `7,57 → ~6,0 мс`).

---

## Журнал

- **2026-12-08 (постановка плана Фазы 6 после PR #2134):** по результатам профилирования `ryzen-win` RTX 3080 (`2560×1440`) на `highpoly-nanite`, `perf-harbour-night` и `perf-trees.bench` зафиксирован 5-этапный план следующих оптимизаций рендера (`6.1` AlphaTest pre-texture reject / SW / `VIS_RESOLVE_FOLIAGE`, `6.2` объединённый `OpaqueLighting`, `6.3` `GI-Alloc` 2×2 + active-probe `GI-Lighting`, `6.4` half-res отражения + VSM zero-skip + `Update globals`, `6.5` CPU `encode_record`).
- **2026-12-08 (Этап 6.1 завершён):** реализованы 6.1a (`OPENGOTHIC_VISBUFFER_ATEST_EARLY_REJECT=1` + `visPayloadCap_=1 048 576`), 6.1b (`OPENGOTHIC_VISBUFFER_ATEST_SW=0` opt-in по результатам замера на RTX 3080: `+0,133…+0,443 мс` из-за дивергентного `textureGrad` в compute против HW Mesh Shaders) и 6.1c (`OPENGOTHIC_VIS_FOLIAGE_BIN=1`, 4-я корзина `VIS_RESOLVE_FOLIAGE`). На `ryzen-win` `perf-trees.bench` (1440p) получено **`−1,67 мс`** (`view-1`, `−8,5 %`) и **`−1,47 мс`** (`view-5`, `−8,1 %`), `VisBuffer-Resolve` ускорен на **`−19,0…22,6 %`**, `highpoly-nanite` без регрессий (`10,011 / 9,460 / 10,122 мс`), Metal `gothic-mesh-impostor-test --gpu` (`MS=1/0`, `3 097` пров.) пройден. [Отчёт 6.1](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-61--visbuffer-alphatest-и-4-я-корзина-vis_resolve_foliage).
- **2026-12-08 (Этап 6.2 завершён):** первоначальный uber-шейдер `OpaqueLighting` (`DirectSunLight-VSM` + `AmbientLight`) отброшен после замера на RTX 3080 (`+5,7…13,2 %` регрессия из-за VGPR-давления / падения SM occupancy против L2-кэшированного 2-го чтения G-буфера). Этап переделан на Half-Res `probe_ambient` (`OPENGOTHIC_GI_AMBIENT_HALF_RES=1` / `[INTERNAL] giAmbientHalfRes=1`, `probe_ambient_half.comp` в единицах `probeStoreScale` + 4-tap depth/normal joint bilateral upsample в `probe_ambient_apply.frag`): получено **`−29,3…−38,6 %`** (**`−0,113…−0,249 мс`**) на Ambient во всех 8 ракурсах `highpoly-nanite` и `perf-trees` (`1440p`), `MAE = 0,383/255` (`TAA=0`, `view-1-closeup`), Metal `gothic-mesh-impostor-test --gpu` (`51 510` пров., `OPENGOTHIC_MS=1/0`) и все юнит-тесты пройдены. [Отчёт 6.2](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-62--half-res-probe_ambient-и-совместный-двусторонний-апсемпл).
- **2026-12-08 (Этап 6.3 завершён):** реализованы 2×2 jittered `GI-Alloc` (`OPENGOTHIC_GI_ALLOC_STRIDE=2` + прогрев при телепорте/сбросе света), компактный indirect-диспатч активных зондов (`OPENGOTHIC_GI_ACTIVE_DISPATCH=1`, `gi.activeProbes`) и стабильный `relitPeriod` (`OPENGOTHIC_GI_STABLE_RELIT=1`, пол `8u`). На `ryzen-win` RTX 3080 (`1440p`): `GI-Alloc −48,5…−57,1 %`, `GI-Lighting −8,6…−22,9 %`, `perf-harbour-night` GPU Total **`−0,174…−0,239 мс`** (`−2,5…−3,9 %`), `perf-trees/view-5` GI **`−1,104 мс`** (GPU Total **`−0,713 мс` / `−4,0 %`**), `MAE = 0,228/255` (`TAA=0`), Metal `gothic-mesh-impostor-test --gpu` (`53 147` пров., `OPENGOTHIC_MS=1/0`) и `1 808` boundary-проб пройдены. [Отчёт 6.3](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-63--оптимизация-rt-gi-gi-alloc--gi-lighting--стабильный-relitperiod).
- **2026-12-08 (Этап 6.4 завершён):** реализованы half-res 2×2 отражения (`OPENGOTHIC_REFL_HALF_RES=1`), GPU-skip пустого `VSM-static-dirty` + условный `copyVsmFrame` (`OPENGOTHIC_VSM_EMPTY_SKIP=1`), батчинг `Update globals` (`copy_globals.comp`, `visClear` вместо CPU zero-upload `pagePriorityGpu_`, единый staging в `DrawCommands::commit`, `OPENGOTHIC_GLOBALS_BATCH=1` + `OPENGOTHIC_GLOBALS_PROFILE_MARKERS=0`). На `ryzen-win` RTX 3080 (`1440p`): `perf-trees/view-3` отражения **`−0,830 мс` (`−43,8 %`)**, GPU Total **`−0,773 мс` (`−4,9 %`)**; `Reflections-trace −55…71 %`, `SurfaceRefl-trace −28…58 %`, `VSM-static-dirty −17…20 %` при кэше, `Update globals −4,4…14,0 %` (`Globals-ubo = 0,0031 мс`); `MAE = 0,114/255` (`TAA=0`), Metal `71 616` + VSM `79 159` пров. пройдены. [Отчёт 6.4](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-64--half-res-отражения-gpu-skip-vsm-и-батчинг-update-globals).
- **2026-12-08 (Этап 6.5 завершён, 7 пород отложены):** реализованы батчинг команд и инлайновые подмаркеры `Encode*` (`EncodeBatchOpt`, `BakedDrawTable`, `PassBindState`/`PfxBindState`, `Grass` marker skip), глубокие оптимизации по замерам `p65-hp-prof` в `ClusterPagePool::prepareFrame`, элизия `VisBuffer-Disp-SW` ×2 при `dispSwPx <= 0`, слияние `VSM-cache-sync` (`vsm_cache_reset.comp`), свёртка `Reactive-clear` и Vulkan fast-paths в `Tempest` (`OPENGOTHIC_VK_ENCODE_BATCH=1`: L1 bindless-кэш + `VPoolCache::epoch`, inline `labelBuf[48]`, `VPushDescriptor::write()`, lock-free `VTexture::mipViews`, `ResourceState` bitmask). На `ryzen-win` `highpoly-nanite` TAAU `0.5`: `encode_record_ns` **`1,284–1,404 мс`** (`dt = 8,0 мс`, **`view-2 P95 −0,302 мс`**), на охлаждённом `perf-trees` GPU **`−0,25…−0,75 мс`** во всех 5 ракурсах; Metal `548` CPU + `71 884` GPU (`MS=1/0`, `MAE=0`), Challenger (`1M` оп. `ResourceState`) и все проверки пройдены. [Отчёт 6.5](../reports/engine/2026-12-08-nanite-phase6/README.md#этап-65--оптимизация-cpu-encode_record-и-vulkan-записи-команд).
