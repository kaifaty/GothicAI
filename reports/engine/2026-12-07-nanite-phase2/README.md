# Nanite Фаза 2 — Общий Visibility Buffer, гибридный HW/SW-растеризатор и Deferred Material Resolve

План: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md#фаза-2--общий-visibility-buffer-и-гибридный-hwsw-растеризатор)  
Предыдущая фаза: [`reports/engine/2026-12-06-nanite-phase1/README.md`](../2026-12-06-nanite-phase1/README.md)

## Цель и критерии приёмки

- **Архитектурная цель игры:** 1 000 000 индивидуальных NPC при 120 FPS (8,33 мс на полный кадр) без видимых упрощений.
- **Бюджет подсистемы геометрии статики (отдельно от цели игры):** `VisBuffer + Resolve ≤ 1,75 мс` в `2560×1440` на RTX 3080, `GBuffer` без деградации от 2×2 quad overdraw на субпиксельных треугольниках.
- **Паритет:** `OPENGOTHIC_VISBUFFER=1` против `=0` на одинаковой геометрии — `MAE ≤ 0,5/255` (на статических кадрах с `deterministic on`), идентичные векторы движения TAA, корректные декали, мокрота, GI, VSM, SSR, AgX и 0 дыр/трещин на стыках HW и SW кластеров.
- **Кроссплатформенность:** Vulkan RTX 3080 (64-битный SSBO VisBuffer `atomicMax` + Mesh Shaders + Compute SW-растер) и Apple Silicon Metal (нативный `R32U` + `Depth32F` HW-путь и 32-битный SW-растер, поскольку встроенный SPIRV-Cross `spirv_msl.cpp:10470` не поддерживает 64-бит атомики в MSL).

## Архитектурные выводы исследования кода движка

1. **Стандартный Z (не reverse-Z):** `zbuffer` (`Depth32F`) очищается в `1.0` (`renderer.cpp:1260`), ближе к камере — меньшее `z` (`LEqual`). Для единого 64-битного буфера `visBuf64` (`uint64_t` SSBO, `W×H×8` байт = `29,5 МиБ` в `2560×1440`) используем безпотерьный ключ глубины `depthKey = 0xFFFFFFFFu - floatBitsToUint(clamp(z, 0.0, 1.0))` в старших 32 битах и `visPayload = ((visClusterIdx + 1u) << 7u) | (frontFace << 6u) | (primId & 0x3Fu)` в младших 32 битах; фон = `0ull`, ближайший треугольник всегда побеждает одной инструкцией `atomicMax` (`ATOM.E.MAX.U64` на Ampere).
2. **Порядок композиции с существующим G-Buffer:**
   - `drawHiZ` предварительно заполняет `zbuffer` глубиной окклюдеров (включая `V_HiZ` страниц).
   - `VisBuffer` растеризует непрозрачные статические кластеры (`Material::Solid`, `DrawCommands::Static`, без `BK_HAIR|BK_STRAND|BK_EYE|BK_SKIN|BK_MORPH|BK_FOLIAGE|BK_CROWN|BK_WATERFALL|BK_WRINKLE`) с ранним тестом глубины `LEqual` по `zbuffer`.
   - В начале `drawGBuffer` выполняется `vis_resolve.frag` с аналитическими экранными производными (`visInterpolation` / `visQuadDerivative` по мотивам `tree_nanite_resolve.frag`) и `specularAaRoughness(roughness, dnDx, dnDy, ...)` из `specular_aa.glsl`, записывая в штатный G-Buffer (`gbufDiffuse`, `gbufNormal`, `gbufOrm`, `gbufMotion`) и обновляя `zbuffer` (на 64-бит пути через `gl_FragDepth` + `LEqual`).
   - Следом штатный `view.drawGBuffer` рисует всю остальную геометрию (ландшафт, NPC, альфа-тест листву, траву, волосы, ткань, импостеры, переполнение VisBuffer-очереди) с `LEqual`, не меняя ни один последующий проход освещения и постобработки.
3. **Защита от переполнения очереди видимых кластеров:** если число видимых VisBuffer-кластеров превышает ёмкость `visPayloadGpu_`, излишек бесшовно падает в обычный `DrawCommands` (`main_obj_g`), не теряя ни одного треугольника.

---

## Шаг 2.1 — 64-бит VisBuffer (HW Mesh/Vertex Raster) + Deferred Material Resolve

### Реализация
- **Tempest Vulkan (`abstractgraphicsapi.h`, `vdevice.cpp`):** добавлен флаг `Props::bufferInt64Atomics` с включением `VK_KHR_SHADER_ATOMIC_INT64_EXTENSION_NAME`, `shaderInt64` и `VkPhysicalDeviceShaderAtomicInt64FeaturesKHR::shaderBufferInt64Atomics`. На Metal флаг всегда `false`, поэтому 64-бит шейдеры не подаются в SPIRV-Cross MSL.
- **Модуль `OpenGothic/common/graphics/visbuffer.{h,cpp}` (`platform`):** управляет `OPENGOTHIC_VISBUFFER` / `[INTERNAL] visBuffer` (в шаге 2.1 по умолчанию `0`), лениво выделяет `visBuf64_` (`W×H×8` байт на Vulkan64) или `visIdTex_` (`R32U` Attachment на Metal/fallback), запускает `vis_clear.comp` + `vis_hw_raster.{mesh,vert,frag}` до G-Buffer и `vis_resolve*.frag` первым проходом внутри `Renderer::drawGBuffer` (включая варианты `-DHISTORY_OWNER` для совместимости с `treeHistory`).
- **Маршрутизация `ClusterPagePool` (`clusterpagepool.{h,cpp}`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `visualobjects.cpp`):** бит `3` (`8u`) в `GpuInstance::flags` помечает подходящие непрозрачные статические инстансы (`Static`, `Solid`, не ghost, не two-sided, без `deform`/hair/eye/skin/foliage/crown/waterfall/wrinkle). В `V_Main` при активном VisBuffer кластеры пишутся в `visPayloadGpu_` (`visDrawIndirectGpu_` с ограничением по `meshlets.maxGroups.x`); при переполнении очереди излишек бесшовно падает в штатный `DrawCommands` (0 потерянных треугольников).

### Замеры и проверки (2026-12-07)

**1. Apple M1 Pro Metal (`gothic-mesh-impostor-test --gpu`, `r32u-att`):**
- `VISBUFFER=1` vs `VISBUFFER=0` на `.clod` v3 (`OWN_PROP`, совмещённые тики и `resetTemporal`): **`maeAll = 0.0000/255` (`max = 0`), `maeObj = 0.0000/255` (`max = 0`)**.
- Импостерный флаг `shadowOnly` под `VISBUFFER=1`: `forceImpGreen = 9216` (PASS).
- Всего `2 959` проверок PASS (+ `gothic-cluster-lod-test`, `gothic-island-content-test` `42 588` пров., `gothic-island-program-test` `835` пров., `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py run` `12/12`).

**2. `ryzen-win` RTX 3080 (`2560×1440`, Vulkan 64-bit SSBO `atomicMax` + Mesh Shaders):**
- **Детерминированный визуальный паритет (`highpoly-shots-det.bench`, `deterministic on`, `view-1-closeup`, 84M+ треуг., PBR normal/ORM/POM):**
  - Полный кадр `2560×1440`: **`MAE = 0,1671/255`** (критерий `≤ 0,5/255` — **в `3,0×` лучше порога**), `p99 = 3,0`, `px(>5) = 0,312%`.
  - По зонам: небо `MAE = 0,0000`, город Хоринис `MAE = 0,0025`, кирпичная стена с POM `MAE = 0,3689` (`vis0=[141.5,139.3,136.5]` vs `vis1=[141.6,139.4,136.6]`). Визуальная приёмка по кропам `crop_wall_vis0_vs_vis1.png` / `crop_tile_vis0_vs_vis1.png` (`.bench-out/phase2-1/`): 0 дыр, 0 артефактов, чёткие POM-швы и тени VSM.
- **Производительность `highpoly-84m` (`2560×1440`, одна и та же сборка, `VISBUFFER=0` против `VISBUFFER=1`):**

| Сцена (`2560×1440`) | Режим | `VisBuffer-HW` p50 | `VisBuffer-Resolve` p50 | `GBuffer` p50 | `Vis+Res+GBuf` | **GPU Total p50** | Кадров (окно) |
|---|---|---:|---:|---:|---:|---:|---:|
| `view-1-closeup` | `VISBUFFER=0` | — | — | `2,718 мс` | `2,718 мс` | `10,409 мс` | `762` |
| `view-1-closeup` | `VISBUFFER=1` | `0,148 мс` | `0,810 мс` | `0,381 мс` | **`1,339 мс` (`2,03×`)** | **`9,055 мс` (`−1,354 мс`)** | **`878` (`+15,2%`)** |
| `view-2-flythrough` | `VISBUFFER=0` | — | — | `2,349 мс` | `2,349 мс` | `13,008 мс` | `770` |
| `view-2-flythrough` | `VISBUFFER=1` | `0,614 мс` | `0,275 мс` | `1,155 мс` | **`2,044 мс`** | **`12,517 мс` (`−0,491 мс`)** | **`796` (`+3,4%`)** |
| `view-3-dense-city` | `VISBUFFER=0` | — | — | `3,175 мс` | `3,175 мс` | `13,954 мс` | `575` |
| `view-3-dense-city` | `VISBUFFER=1` | `1,142 мс` | `0,274 мс` | `1,521 мс` | **`2,937 мс`** | **`13,408 мс` (`−0,546 мс`)** | **`596` (`+3,7%`)** |

- **Итог шага 2.1:** `VisBuffer-HW + Resolve` уже укладывается в бюджет `≤ 1,75 мс` на всех трёх ракурсах (`0,958 / 0,889 / 1,416 мс`), суммарные кадры `+7,7%` (`2 107 → 2 270`), пик VRAM `4 422 → 4 678 МиБ` (включая `29,5 МиБ` 64-бит VisBuffer + `8 МиБ` очередь кластеров). На `view-3-dense-city` видно главное узкое место для шага 2.2: `VisBuffer-HW = 1,142 мс` на субпиксельных микротреугольниках при `VisBuffer-Resolve = 0,274 мс` — compute SW-растеризатор снизит это время ещё кратно.
- **Совместимость `NEWWORLD g16` (`2560×1440`, `VISBUFFER=1`, `treeHistory` вкл.):** `run p50 = 7,724 мс` (`129,5 FPS`), `fly p50 = 8,573 мс` (`116,6 FPS`), `VisBuffer-HW = 0,000 мс`, `VisBuffer-Resolve = 0,000 мс`, VRAM `4 640 МиБ`.
- Локальные артефакты прогонов и кропы: `.bench-out/phase2-1/`.

---

## Шаг 2.2 — Compute Software Rasterizer (`vis_sw_raster.comp`) + гибридная маршрутизация

### Реализация
- **Compute SW-растеризатор (`OpenGothic/shader/materials/vis_sw_raster.comp`, компилируется в `vis_sw_raster64.comp.sprv` с `-DVISBUF_64 --target-env vulkan1.2`):**
  - 1 рабочая группа (64 потока) на SW-кластер: кооперативное декодирование и трансформация до 64 вершин в shared `sClip[64]` (с учётом `applyWorldWind` и `fatness`), затем 1 поток на треугольник (до 64 примитивов).
  - Точное совпадение отсечения граней с Vulkan (`VK_FRONT_FACE_CLOCKWISE` + `VK_CULL_MODE_FRONT_BIT` → видимы треугольники с `areaSub < 0` в экранном пространстве Y-down).
  - Консервативный субпиксельный empty-bbox cull (`±0.5/256`), единая постоянная 8-битная целочисленная субпиксельная сетка (`SUB = 256`, совпадает с HW-сеткой NVIDIA Ampere на всех размерах треугольников: быстрый 32-бит `int` при `span ≤ 64 пкс`, точный 64-бит `int64_t` для крупных треугольников без трещин на общих рёбрах и без переполнения), точное правило **top-left fill** (`(e.y > 0) || (e.y == 0 && e.x < 0)` → bias `0`, иначе `-1`), безветвистый тест `(c01 | c12 | c20) >= 0`, дельта-форма аффинной глубины `z`, prepass-безопасный early-Z против `zbufferTex` и одна 64-бит `atomicMax` в общий `visBuf64[]`.
- **Единый аллокатор `visPayload[]` + раздельные списки `visIndexLists[]` (`clusterpagepool.{h,cpp}`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hw_raster.vert`):**
  - Общий счётчик `visDrawIndirect[12]` гарантирует `hwCount + swCount ≤ visCap` без коллизий; `vis_resolve.frag` не требует изменений, так как оба растеризатора пишут единый `visClusterIdx`.
  - Кластер направляется в SW-очередь (`visIndexLists[visCap + swIdx]`, indirect-диспатч `visDrawIndirect[8..10]` с grid-stride циклом сверх `maxGroupsX`), если `clDepthMin > 0.0` (строго перед ближней плоскостью) и `max(pxSize.x, pxSize.y) ≤ swThresholdPx`; крупные и near-clipped кластеры идут в HW-очередь (`visIndexLists[hwIdx]`); переполнение `visCap` по-прежнему бесшовно падает в `DrawCommands`.
  - Порог настраивается флагом `OPENGOTHIC_VISBUFFER_SW_PX` / `[INTERNAL] visBufferSwPx` (по умолчанию `32.0` пкс; `0` отключает SW-ветку и оставляет 100% HW).

### Замеры и проверки (2026-12-07)

**1. Apple M1 Pro Metal:**
- `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu` (`maeAll = 0.0000/255`, `max = 0`, `2 959` пров.), `gothic-island-content-test` (`42 588` пров.), `gothic-island-program-test` (`835` пров.), `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py run` (`6/6`) — все PASS.

**2. `ryzen-win` RTX 3080 (`2560×1440`, Vulkan 64-bit SSBO `atomicMax` + Mesh Shaders):**
- **Детерминированный визуальный паритет HW vs гибрид SW+HW vs 100% SW (`highpoly-shots-det-p22.bench`, `deterministic on`, 84M+ треуг.):**
  - `view-1-closeup`: `SW_PX=32` против `SW_PX=0` — **`MAE = 0,0679/255`** (`p99 = 1,0`, `px(>5) = 0,0057%`); принудительный 100% SW (`SW_PX=10000`) против `SW_PX=0` — **`MAE = 0,2354/255`** (`p99 = 2,0`).
  - `view-2-flythrough` (>90% кластеров в SW): `SW_PX=32` против `SW_PX=0` — **`MAE = 0,0538/255`** (`p99 = 1,0`, `px(>5) = 0,0485%`); 100% SW (`SW_PX=10000`) против `SW_PX=0` — **`MAE = 0,1307/255`** (`p99 = 2,0`).
  - Визуальная приёмка кропов с 16× диффом (`crop_v1_sw0_vs_sw32.jpg`, `crop_v2_sw0_vs_sw32.jpg`, `crop_v1_sw0_vs_sw10000.jpg`, `crop_v2_sw0_vs_sw10000.jpg` в `.bench-out/phase2-2/`): 0 дыр, 0 трещин на стыках HW/SW кластеров, 0 перевёрнутых граней.
- **Калибровка порога `OPENGOTHIC_VISBUFFER_SW_PX` на `highpoly-84m` (`2560×1440`, RTX 3080):**

| Порог `SW_PX` | `view-1` SW / HW / Res (**Vis**) | `view-2` SW / HW / Res (**Vis**) | `view-3` SW / HW / Res (**Vis**) | Ускорение растера `v3` | Частота GPU (mid) |
|---|---:|---:|---:|---:|---:|
| `0` (100% HW) | `0,000 / 0,150 / 0,836` (**`0,985 мс`**) | `0,000 / 0,686 / 0,316` (**`1,002 мс`**) | `0,000 / 1,134 / 0,305` (**`1,439 мс`**) | `1,00×` | `1890 МГц` |
| `16` | `0,008 / 0,147 / 0,853` (**`1,009 мс`**) | `0,395 / 0,069 / 0,317` (**`0,781 мс`**) | `0,487 / 0,057 / 0,310` (**`0,855 мс`**) | `2,08×` | `1860 МГц` |
| **`32` (default)** | `0,026 / 0,141 / 0,827` (**`0,994 мс`**) | `0,414 / 0,049 / 0,314` (**`0,777 мс`**) | `0,489 / 0,045 / 0,290` (**`0,824 мс`**) | **`2,12×`** (`1,134 → 0,534 мс`) | `1860 МГц` |
| `64` | `0,112 / 0,100 / 0,844` (**`1,056 мс`**) | `0,468 / 0,052 / 0,328` (**`0,848 мс`**) | `0,719 / 0,051 / 0,295` (**`1,065 мс`**) | `1,47×` | `1770 МГц` |
| `128` | `0,745 / 0,068 / 0,848` (**`1,661 мс`**) | `0,537 / 0,050 / 0,312` (**`0,900 мс`**) | `0,731 / 0,045 / 0,290` (**`1,066 мс`**) | `1,46×` | `1755 МГц` |

- **Итог шага 2.2:** оптимум `SW_PX = 32` ускорил растеризацию субпиксельной геометрии в `view-3-dense-city` в **`2,12×`** (`1,134 → 0,534 мс`), снизив суммарный `VisBuffer (SW + HW + Resolve)` до **`0,994 / 0,777 / 0,824 мс`** по всем трём ракурсам (менее половины бюджета `≤ 1,75 мс`, и в **`3,85×`** быстрее исходного прямого G-Buffer `3,175 мс` на `view-3-dense-city`). Пик VRAM `4 661–4 721 МиБ` (0 OOM). Локальные артефакты и кропы: `.bench-out/phase2-2/`.

---

## Шаг 2.3 — 2-Pass Hi-Z из глубины VisBuffer, 32-бит SW-паритет на Mac Metal и включение по умолчанию

### Реализация
- **Прямой Hi-Z из глубины VisBuffer (`OpenGothic/shader/hiz/hiz_pot.comp`, `renderer.{h,cpp}`, `shaders.{h,cpp}`):** добавлены варианты `hiz_pot_vis{64,32}` и `hiz_history_pot_vis{64,32}`, сворачивающие `min(zbuffer, visDepth)` напрямую из старших 32 бит `visBuf64[]` (Vulkan) или `visDepth32[]` (Metal) без дополнительного прохода копирования глубины.
- **2-проходный окклюжн-куллинг VisBuffer (`visbuffer.{h,cpp}`, `clusterpagepool.{h,cpp}`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`, `drawcommands.{h,cpp}`):**
  - Включение по умолчанию флагом `OPENGOTHIC_VISBUFFER_HIZ` / `[INTERNAL] visBufferHiZ` (default `1`).
  - Pass 1 (`cullVisBufferPass1`) отсекает статические кластеры по `prevHiZ` (8-угловая консервативная репроекция через `scene.reprojectClip * scene.viewProject`), откладывая закрытые кандидаты в `visDisoccluded[]`, и растеризует видимые в `VisBuffer-SW` + `VisBuffer-HW` до `visibilityPass(1)` и `drawGBuffer`.
  - Обогащённый `hiz.hiZ` строится из `min(zbuffer, visDepth)` и сразу используется `vis_hiz_retest.comp` (Pass 2: повторный тест `visDisoccluded[]` + дорастеризация открывшихся кластеров), `visibilityPass(1)` (отсечение остальных vob’ов/деревьев/травы за VisBuffer-окклюдерами) и `drawTreeHistory`. После Pass 2 сохраняется `prevHiZ_` для следующего кадра.
- **Портативный 32-битный Compute SW-растеризатор для Apple Silicon Metal (`!uses64BitAtomics()`):**
  - `vis_sw_raster.comp` компилируется в два 32-битных варианта: `-DVISBUF_32_DEPTH` (`atomicMax(visDepth32[idx], depthKey)`) и `-DVISBUF_32_ID` (`if(depthKey == visDepth32[idx]) atomicMax(visSwId32[idx], payload)`). Порог на 32-бит пути ограничен `64.0` пкс (`effectiveSwThresholdPx()`).
  - `vis_resolve.frag` под `-DVISBUF_ATT` композитирует `visDepth32` + `visSwId32` поверх `visIdTex` и записывает `gl_FragDepth` (`ZWriteEnabled(true)` на обоих путях).
- **Исправление порядка барьеров `dispatchIndirect` в Tempest (`vcommandbuffer.cpp`, `dxcommandbuffer.cpp`):**
  - В `VCommandBuffer::dispatchIndirect` и `DxCommandBuffer::dispatchIndirect` запись `S_Compute` стояла до `S_Indirect`, из-за чего потребление предыдущих `S_Compute → S_Indirect` зависимостей (`clusterBvhTraverseHiZ → bvhIndirectGpu_`) очищало `uavWrite[S_Indirect].depend[S_Compute]` и стирало только что записанную зависимость `visDrawIndirectGpu_` / `visDrawIndirectPass2Gpu_`. Перестановка `S_Indirect` перед `S_Compute` полностью устранила гонку `ComputeWrite → DrawIndirect` (на `view-1-closeup`: `767/782` пропусков → **`0/856`**).
- **Включение по умолчанию:** `OPENGOTHIC_VISBUFFER` / `[INTERNAL] visBuffer` переведены в `true` (откат одной переменной `OPENGOTHIC_VISBUFFER=0` / `[INTERNAL] visBuffer=0`).

### Замеры и проверки (2026-12-07)

**1. Apple M1 Pro Metal (`gothic-mesh-impostor-test --gpu`, `r32u-att + sw32`):**
- Живой паритет `VISBUFFER=0` против `VISBUFFER=1 SW_PX=0` (HW) и `VISBUFFER=1 SW_PX=64` (32-бит Compute SW) на `.clod` v3:
  - `hw: maeAll = 2.543e-05/255 (max=1), maeObj = 0.00018/255 (max=1)`
  - `sw64: maeAll = 2.543e-05/255 (max=1), maeObj = 0.00018/255 (max=1)`
- Все проверки: `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu` (`2 960` пров.), `gothic-island-content-test` (`42 588` пров.), `gothic-island-program-test` (`835` пров.), `scripts/engine_layers.py`, `scripts/debt.py check --base origin/main`, `scripts/check.py run` (`12/12`) — PASS.

**2. `ryzen-win` RTX 3080 (`2560×1440`, Vulkan 64-bit SSBO + 2-Pass Hi-Z, включено по умолчанию):**
- **Детерминированный визуальный паритет (`highpoly-shots-det-p22.bench`, `Default ON` против `OPENGOTHIC_VISBUFFER=0`):**
  - `view-1-closeup`: **`MAE = 0,1702/255`** (`px(>2) = 0,909%`).
  - `view-2-flythrough`: **`MAE = 0,1867/255`** (`px(>2) = 1,559%`).
  - Визуальная приёмка кропов с 16× диффом (`crop_v1_vis0_vs_default.jpg`, `crop_v2_vis0_vs_default.jpg` в `.bench-out/phase2-3b/`): 0 дыр, 0 артефактов, чистая граница кирпичной стены и булыжника.
- **Производительность `highpoly-84m` (`2560×1440`, одна сборка, `VISBUFFER=0` vs `HIZ=0` vs `Default ON`):**

| Сцена (`2560×1440`) | Режим | `Vis` (SW / HW / Res) | `HiZ` | `GBuffer` | **GPU Total p50** | Кадров (окно) | Пропусков |
|---|---|---:|---:|---:|---:|---:|---:|
| `view-1-closeup` | `VISBUFFER=0` | `0,000 мс` | `0,089` | `2,626` | `10,858 мс` | `737` | — |
| `view-1-closeup` | `VIS=1, HIZ=0` | `1,017` (`0,027 / 0,125 / 0,865`) | `0,088` | `0,376` | `9,384 мс` | `849` | `0/849` |
| `view-1-closeup` | **`Default ON`** | **`1,006`** (`0,031 / 0,127 / 0,848`) | `0,582` | **`0,342`** | **`9,294 мс` (`−1,564 мс`)** | **`856` (`+16,1%`)** | **`0/856`** |
| `view-2-flythrough` | `VISBUFFER=0` | `0,000 мс` | `0,124` | `2,481` | `13,450 мс` | `735` | — |
| `view-2-flythrough` | `VIS=1, HIZ=0` | `0,878` (`0,520 / 0,015 / 0,319`) | `0,121` | `1,206` | `12,833 мс` | `775` | `0/775` |
| `view-2-flythrough` | **`Default ON`** | **`0,785`** (`0,455 / 0,020 / 0,323`) | `0,399` | **`1,160`** | **`12,655 мс` (`−0,795 мс`)** | **`789` (`+7,3%`)** | **`0/789`** |
| `view-3-dense-city` | `VISBUFFER=0` | `0,000 мс` | `0,132` | `3,271` | `14,498 мс` | `551` | — |
| `view-3-dense-city` | `VIS=1, HIZ=0` | `1,058` (`0,735 / 0,012 / 0,313`) | `0,132` | `1,609` | `13,783 мс` | `583` | `0/583` |
| `view-3-dense-city` | **`Default ON`** | **`1,094`** (`0,771 / 0,016 / 0,317`) | `0,402` | `1,742` | **`13,558 мс` (`−0,940 мс`)** | **`587` (`+6,5%`)** | **`0/587`** |

- **Итоги шага 2.3 и всей Фазы 2:**
  - `Default ON` (`OPENGOTHIC_VISBUFFER=1`, `OPENGOTHIC_VISBUFFER_HIZ=1`, `SW_PX=32`) быстрее и `VISBUFFER=0`, и `HIZ=0` на **всех трёх ракурсах** (`2 232` кадра против `2 023` для `VISBUFFER=0`, **`+10,3%`** суммарной пропускной способности; пик VRAM `4 610 МиБ` против `4 673 МиБ`, 0 OOM).
  - Подсистемный бюджет `VisBuffer (SW + HW + Resolve) ≤ 1,75 мс` выполнен с запасом: **`1,006 / 0,785 / 1,094 мс`** (замеры подсистемы приводятся отдельно от целевого бюджета 8,33 мс на полный кадр игры).
  - Совместимость `NEWWORLD g16` (`streaming-flythrough.bench`, `2560×1440`, `Default ON`): `run p50 = 8,521 мс` (`117,4 FPS`), `fly p50 = 9,238 мс` (`108,3 FPS`), `VisBuffer = 0,000 мс`, `17 670` сегментных кадров (`20 372` всего), пик VRAM `4 898 МиБ`, 0 OOM.
  - Симуляция и логика NPC не затрагивались (изменения строго в `common/graphics/`, `shader/` и `Tempest/Engine/gapi/`). Локальные артефакты и кропы: `.bench-out/phase2-3b/`.
