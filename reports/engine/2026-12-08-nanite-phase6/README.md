# Оптимизации рендера — Фаза 6

План: [`docs/render-opt-phase6-plan.md`](../../../docs/render-opt-phase6-plan.md)

---

## Этап 6.1 — VisBuffer-AlphaTest и 4-я корзина VIS_RESOLVE_FOLIAGE

Дата: 2026-12-08. Ветка: `feat/nanite-phase6-1-atest-foliage`.

### Цель и критерии приёмки
- **6.1a (Pre-texture reject + размер очередей `visPayloadCap_`):** перенести проверку `zbuffer` и добавить раннюю проверку `depthKey <= uint(visBuf64[pixIdx] >> 32ul)` (Vulkan) / `visDepth32[pixIdx]` (Metal) в `vis_hw_raster.frag` (`-DATEST`) строго до чтения `bucket[visBucketId]` и выборки текстуры, а также увеличить `visPayloadCap_` (`524 288 → 1 048 576` при `clusterPoolMb ≥ 256`) для устранения перелива `view-3/4` леса обратно в `GBuffer`.
- **6.1b (SW Compute AlphaTest):** реализовать compute-растеризатор `vis_sw_raster_at64.comp` / `vis_sw_raster_at32_{depth,id}.comp` с аналитическими производными `uv` (`textureGrad`), `BK_HASHED_ALPHA` и ранним тестом глубины до выборки текстуры; переключатель `OPENGOTHIC_VISBUFFER_ATEST_SW=0|1` / `[INTERNAL] visBufferAlphaTestSw` (`OPENGOTHIC_VISBUFFER_ATEST_SW_PX=16`).
- **6.1c (4-я корзина `VIS_RESOLVE_FOLIAGE`):** выделить пиксели листвы/деревьев/SSS/`AlphaTest` (`rigPoseRef != 0`, `BK_FOLIAGE`, `BK_CROWN`, `BK_SSS`, `BK2_ALPHA_TEST`) без тяжёлых поверхностных эффектов в облегчённую пермутацию `VIS_RESOLVE_FOLIAGE` (`TILE_FOLIAGE_BIT = 8u`, решётка слияния `LIGHT < FOLIAGE < HEAVY`) с переключателем `OPENGOTHIC_VIS_FOLIAGE_BIN=0|1` / `[INTERNAL] visFoliageBin`.

### Реализация
- **6.1a (`OpenGothic/shader/materials/vis_hw_raster.frag`, `visbuffer.{h,cpp}`, `clusterpagepool.cpp`):**
  - Флаг `OPENGOTHIC_VISBUFFER_ATEST_EARLY_REJECT=0|1` / `[INTERNAL] visBufferAlphaTestEarlyReject` (default `1`), бит `1024u` в `push.clusterCount`. На Metal `visSwId32[pixIdx] = 0u` выполняется строго после альфа-теста и проверки `swDepthKey`.
  - В `ClusterPagePool::ensureVisBufferQueues()` `visPayloadCap_` по умолчанию равен `1 048 576` при `poolBudgetMb() >= 256u` (переопределение `OPENGOTHIC_VIS_PAYLOAD_CAP` / `[INTERNAL] visPayloadCap`, диапазон `[65 536; 2 097 152]`), `visDrawIndirect*` расширены до `52` `uint` (`[48..51]` для `SW_AT`), `visIndexListsGpu_` — до `7 × cap`.
- **6.1b (`OpenGothic/shader/materials/{vis_sw_raster.comp,cluster_bvh_common.glsl,cluster_bvh_eval.comp,cluster_page_cull.comp,vis_hiz_retest.comp}`, `visbuffer.{h,cpp}`, `clusterpagepool.cpp`, `shaders.{h,cpp}`, `shader/CMakeLists.txt`):**
  - Добавлены списки `vis_sw_raster_at64.comp`, `vis_sw_raster_at32_depth.comp`, `vis_sw_raster_at32_id.comp` с пост-HW-AT запуском в `VisBuffer::rasterizeAlphaTest()` после закрытия render pass (`cmd.setFramebuffer({})`) и автоматическим откатом в `AT1`/`AT2` при пустом шейдере или `atSwPx == 0`.
  - По итогам замеров на `ryzen-win` RTX 3080 (см. ниже) переключатель **`OPENGOTHIC_VISBUFFER_ATEST_SW` / `[INTERNAL] visBufferAlphaTestSw` оставлен в `0` (opt-in по умолчанию)**, весь код 6.1b и тесты сохранены.
- **6.1c (`OpenGothic/shader/materials/{vis_tile_classify.comp,vis_resolve.frag}`, `visbuffer.{h,cpp}`, `shaders.{h,cpp}`, `shader/CMakeLists.txt`):**
  - Собраны 8 пермутаций `vis_resolve_foliage{,_att}{,_orm}{,_hist}.frag` (`VIS_HAS_TREE_DEFORM` без `VIS_HAS_OBJ_HEAVY` / `VIS_HAS_SURFACE_MAPS` / `VIS_HAS_LANDSCAPE_BLEND` / `VIS_HAS_GRASS`).
  - Переключатель `OPENGOTHIC_VIS_FOLIAGE_BIN=0|1` / `[INTERNAL] visFoliageBin` (default `1`), с откатом в 3-корзинный `HEAVY` (`flags & 4u == 0`).

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `OPENGOTHIC_MS=0`)
- `gothic-mesh-impostor-test --gpu` (`3 097` проверок, `OPENGOTHIC_MS=1` и `=0`) — **PASS**:
  - **6.1a early-reject:** `MAE = 0` (`max = 0`);
  - **6.1b opt-in SW-AT (`atSwPx=64`, `cap=1 048 576`):** против HW-AT `MAE = 0` (`max = 0`, включая косое multi-mip сравнение front/back), против legacy GBuffer `MAE <= 0,000387` (`max = 1`);
  - **6.1c `VIS_RESOLVE_FOLIAGE`:** `MAE = 0` (`max = 0`) против unbinned и 3-bin fallback.
- `gothic-cluster-lod-test` — **PASS**.
- `gothic-vsm-grid-test` (`79 114` проверок) — **PASS**.
- `gothic-island-content-test` (`42 588` проверок) — **PASS**.
- `gothic-island-program-test` (`835` проверок) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`2560×1440` натив)

**Эмпирический результат 6.1b (`OPENGOTHIC_VISBUFFER_ATEST_SW` на `perf-trees.bench` `content-forest-1024-45k-atest`):**
- Сравнение `p61-trees-61a` (`early=1, atSw=0, fol=0`, `84,8 °C / 1710 MHz`) vs `p61-trees-on` (`early=1, atSw=1, fol=1`, `85,3 °C / 1680 MHz`):
  - 6.1b сократил `VisBuffer-HW-AlphaTest` на **`−0,227 / −0,344 / −1,696 мс`** на `view-1/2/3`, но проход `VisBuffer-SW-AlphaTest` добавил **`+0,360 / +0,485 / +2,139 мс`** (**чистое замедление `+0,133 / +0,141 / +0,443 мс`** из-за дивергентных `textureGrad` в compute против аппаратных Mesh Shaders + TMU quad-юнитов RTX 3080).
  - По решению пользователя (аналогично `OPENGOTHIC_LANDSCAPE_VISBUFFER=0` в Фазе 5.2) `OPENGOTHIC_VISBUFFER_ATEST_SW` переведён в **`0` (opt-in по умолчанию)** с сохранением кода и GPU-тестов 6.1b.

**Итоговые дефолты Этапа 6.1 (`p61-trees-off` `1815 MHz` vs `p61-trees-final` `1845 MHz`, `6.1a + 6.1c, atSw=0, cap=1 048 576`):**

| Ракурс (`perf-trees.bench`, 1440p) | `off` P50 | `final` P50 | Дельта | Ключевые проходы GPU P50 |
|---|---:|---:|---:|---|
| `view-1` (лес) | `19,591 мс` | **`17,917 мс`** | **`−1,674 мс` (`−8,5 %`, `+38` кадров)** | `VisBuffer-HW-AlphaTest`: `6,087 → 4,832 мс` (`−1,254 мс`, `−20,6 %`), `VisBuffer-Resolve`: `1,296 → 1,035 мс` (`−0,261 мс`, `−20,1 %`) |
| `view-2` | `13,057 мс` | **`12,825 мс`** | **`−0,233 мс` (`−1,8 %`)** | `VisBuffer-Resolve`: `0,282 → 0,220 мс` (`−0,061 мс`, `−21,6 %`) |
| `view-3` (обзор без импосторов) | `16,047 мс` | **`15,387 мс`** | **`−0,660 мс` (`−4,1 %`, `+22` кадра)** | `GBuffer`: `2,203 → 1,478 мс` (`−0,725 мс`, `visPayloadCap_=1 048 576` убрал перелив), `VisBuffer-Resolve`: `0,164 → 0,127 мс` (`−0,037 мс`, `−22,6 %`) |
| `view-4` (`300 м`, импосторы) | `7,155 мс` | **`7,153 мс`** | `−0,002 мс` (`0` регрессии) | — |
| `view-5` (бег) | `18,088 мс` | **`16,620 мс`** | **`−1,467 мс` (`−8,1 %`, `+40` кадров)** | `VisBuffer-HW-AlphaTest`: `4,149 → 3,286 мс` (`−0,863 мс`, `−20,8 %`), `VisBuffer-Resolve`: `1,302 → 1,054 мс` (`−0,248 мс`, `−19,0 %`) |
| **Пик VRAM** | `4 392 МиБ` | **`4 475 МиБ`** | `+83 МиБ` | `visPayloadCap_=1M` + `7×` списки индексов |

**`highpoly-nanite.bench` (`p61-hp-final`, `DISP=1`, `ATEST_SW=0`):**
- `view-1-closeup`: **`10,011 мс`** (`P95 10,354 мс`, `VisBuffer-Resolve 1,422 мс`, `VisBuffer-Disp-HW 1,093 мс`);
- `view-2-flythrough`: **`9,460 мс`** (`P95 9,837 мс`);
- `view-3-dense-city`: **`10,122 мс`** (`P95 10,300 мс`);
- Пик VRAM: **`4 709 МиБ`** (`0` регрессий относительно базы Фазы 6 `10,63 / 10,08 / 10,80 мс`).

**Детерминированный паритет `TAA=0` (`p61-det-off` vs `p61-det-on`):**
- `far-300`: `MAE = 0,100/255`;
- `inside` (`1,45/255`) и `near-30` (`1,16/255`): стволы и внутренняя хвоя имеют нулевое расхождение (`0`-diff), различия на краях крон, траве и водопаде связаны исключительно со сдвигом фазы ветра/водопада на 1 кадр при `wait 5000` (согласуется с базовой оценкой Фазы 5.3 `1,49/255`).

![Паритет Stage 6.1](p61-atest-foliage-parity.jpg)

---

## Этап 6.2 — Half-Res probe_ambient и совместный двусторонний апсемпл

Дата: 2026-12-08. Ветка: `feat/nanite-phase6-2-halfres-probe-ambient`.

### Отрицательный эксперимент `OpaqueLighting` (`DirectSunLight-VSM` + `AmbientLight`)
- Изначальная гипотеза объединить `DirectSunLight-VSM` и `AmbientLight` в единый uber-шейдер `opaque_lighting_vsm_probes_orm` для устранения второго чтения G-буфера проверена на `ryzen-win` RTX 3080 (`2560×1440` натив).
- Объединённый шейдер замедлил освещение во всех 8 ракурсах (**`+5,7…+13,2 %`**, `+0,043…+0,178 мс`; на `perf-trees/view-1` при равных `1710 MHz` — **`1,346 → 1,523 мс`**, `GPU Total 18,739 → 19,426 мс`) из-за роста VGPR-давления (SH-массивы `sh[7]` + VSM) и падения SM occupancy, тогда как второе чтение G-буфера в отдельном `AmbientLight` уже попадает в L2-кэш.
- Эксперимент `OpaqueLighting` отброшен в пользу Half-Res `probe_ambient` + joint bilateral upsample.

### Реализация Half-Res `probe_ambient` + Joint Bilateral Upsample
- Переключатель с приоритетом `override > env > ini`: `OPENGOTHIC_GI_AMBIENT_HALF_RES=0|1` / `[INTERNAL] giAmbientHalfRes=0|1` (по умолчанию `1`; `=0` возвращает штатный полноразрешённый `probe_ambient.frag`).
- **Модули:** `OpenGothic/common/graphics/giambienthalfres.h`, `OpenGothic/common/graphics/{renderer.h,renderer_settings.cpp,renderer_gi.cpp,renderer.cpp,shaders.{h,cpp}}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/lighting/rt/{probe_ambient_common.glsl,probe_ambient_half.comp,probe_ambient_apply.frag,probe_ambient.frag}`, `OpenGothic/shader/CMakeLists.txt`.
- **`probe_ambient_half.comp` (`ceil(W/2) × ceil(H/2)`, маркер `GI-Ambient-Half`):** запускается в `LightingPrep` после `prepareGi` при `cmd.setFramebuffer({})` (без лишних переходов render pass), выбирает ближайший не-небесный пиксель (`bestZ < 1.0`) в `2×2`-кваде, хранит результат в единицах `probeStoreScale` (исключая переполнение FP16 при яркости `> 65504`), безусловно вычисляет `skyVisibilitySum` и записывает `halfDiffSky` (`RGBA16F`), `halfDepth` (`R32F`), `halfNormal` (`R32U`), `halfFolCrown` (`RGBA16F`).
- **`probe_ambient_apply.frag` (`AmbientLight` внутри существующего `sceneLinear` `Tempest::Readonly` render pass):** выполняет 4-tap depth (`sigma = 6 %`) + normal (`ndot^8`) joint bilateral upsample с `bestTap`-фоллбеком, умножает на `1 / probeStoreScale` строго после апсемпла и оценивает полноразрешённые BRDF (`contactAo`, `hair`, `eye`, `skin`, `ownMaterial`, `wetCoat`, `cloth`, `crownThrough`, `emissive`).

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `=0`)
- `gothic-mesh-impostor-test --gpu`: `51 510` проверок (`OPENGOTHIC_MS=1` и `=0` — **PASS**; синтетический `65×65` тест `MATERIAL_MAPS` и non-`MATERIAL_MAPS`: `flatMae = 0,000326`, `bgEdgeMaxErr = 0,000977`, `foliageEdgeMaxErr = 0,000977`, `maxHalfDiffSky = 1598`, `0` NaN/Inf; живой RT-GI тест при `OPENGOTHIC_RT=1`: `51 511` пров., `MAE = 0` с `OPENGOTHIC_RAIN_WETNESS=1`).
- `gothic-cluster-lod-test` — **PASS**.
- `gothic-vsm-grid-test` (`79 114` проверок) — **PASS**.
- `gothic-island-content-test` (`42 588` проверок) — **PASS**.
- `gothic-island-program-test` (`835` проверок) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`2560×1440` натив, `OPENGOTHIC_GI_AMBIENT_HALF_RES=0` vs `1`)

| Сцена и ракурс (`1440p` натив) | `off` Ambient | `on` (`Half + Apply`) | Дельта Ambient | Ускорение Ambient | GPU P50 (`off → on`) |
|---|---:|---:|---:|---:|---|
| `highpoly-nanite` `view-1-closeup` (`DISP=1`) | `0,583 мс` | `0,154 + 0,247 = 0,400 мс` | **`−0,182 мс` (`−31,3 %`)** | **`1,46×`** | `9,669 → 9,755 мс` (тепловой дрейф `65 °C / 1905 MHz → 78 °C / 1860 MHz`) |
| `highpoly-nanite` `view-2-flythrough` (`DISP=1`) | `0,385 мс` | `0,122 + 0,151 = 0,272 мс` | **`−0,113 мс` (`−29,3 %`)** | **`1,41×`** | `9,183 → 9,214 мс` |
| `highpoly-nanite` `view-3-dense-city` (`DISP=1`) | `0,450 мс` | `0,135 + 0,173 = 0,308 мс` | **`−0,141 мс` (`−31,4 %`)** | **`1,46×`** | `9,674 → 9,707 мс` |
| `perf-trees` `view-1` | `0,625 мс` | `0,162 + 0,227 = 0,389 мс` | **`−0,236 мс` (`−37,7 %`)** | **`1,61×`** | — |
| `perf-trees` `view-2` | `0,593 мс` | `0,159 + 0,217 = 0,376 мс` | **`−0,217 мс` (`−36,6 %`)** | **`1,58×`** | — |
| `perf-trees` `view-3` | `0,532 мс` | `0,147 + 0,205 = 0,352 мс` | **`−0,180 мс` (`−33,8 %`)** | **`1,51×`** | — |
| `perf-trees` `view-4` (`300 м`) | `0,370 мс` | `0,118 + 0,135 = 0,253 мс` | **`−0,117 мс` (`−31,6 %`)** | **`1,46×`** | `7,563 → 7,504 мс` (`−0,059 мс`) |
| `perf-trees` `view-5` | `0,645 мс` | `0,159 + 0,238 = 0,396 мс` | **`−0,249 мс` (`−38,6 %`)** | **`1,63×`** | — |

- *Тепловой режим прогона:* `p62hr-trees-on` запускался вплотную после прогретого `p62hr-hp-on`, доходя до `87,1 °C` со снижением SM-частоты с `1710 → 1665 / 1509 MHz`, из-за чего тепловой сдвиг `+3,1 %` остальных проходов маскировал суммарный P50 на тяжёлых видах леса при чистом ускорении самого Ambient-прохода на **`−29,3…−38,6 %`** (`−0,113…−0,249 мс`) во всех 8 ракурсах.
- **Пик VRAM:** `4 815 → 4 782 МиБ` (`highpoly-nanite`), `4 417 → 4 426 МиБ` (`perf-trees`).
- **Детерминированный паритет `TAA=0` (`highpoly-shots-det.bench`, `view-1-closeup`):** **`MAE = 0,383/255`** (`<= 0,5/255`), на `inside` и `near-30` (`1440p`) нулевой ореол по контурам хвои/стен и ноль протечек света через границы глубины.

![Паритет Stage 6.2](p62-halfres-probe-ambient-parity.jpg)

---

## Этап 6.3 — Оптимизация RT-GI (`GI-Alloc` + `GI-Lighting` + стабильный `relitPeriod`)

Дата: 2026-12-08. Ветка: `feat/nanite-phase6-3-rtgi`.

### Реализация
- **Переключатели (`override > env > ini`, все по умолчанию включены):**
  - `OPENGOTHIC_GI_ALLOC_STRIDE=1|2` / `[INTERNAL] giAllocStride=2`
  - `OPENGOTHIC_GI_ACTIVE_DISPATCH=0|1` / `[INTERNAL] giActiveDispatch=1`
  - `OPENGOTHIC_GI_STABLE_RELIT=0|1` / `[INTERNAL] giStableRelit=1`
- **Модули:** `OpenGothic/common/graphics/{giopt.h,renderer.h,renderer_settings.cpp,renderer_gi.cpp}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/lighting/rt/{probe_common.glsl,probe_allocation.comp,probe_aux.comp,probe_lighting.comp}`.
- **6.3a — 2×2 Jittered `GI-Alloc` (`probeVote` + `probeAlocation`):** оба compute-прохода запускаются на `ceil(W/2) × ceil(H/2)` со сдвигом `ivec2(frameId & 1u, (frameId >> 1u) & 1u)` и защитой `if(tidSh == 0xFFFFFFFFu) return;` после второго `barrier()` для тайлов вне нечётной границы; при `restart || lightReset || !camHistory.continuous` выполняется автоматический 1-кадровый полноразрешённый прогрев.
- **6.3b — Active-probe `dispatchIndirect` + стабильный `relitPeriod`:**
  - `probeClear` обнуляет заголовки 3 indirect-команд `{0, 1, 1, 0}` в `gi.activeProbes`; `probeMakeHash` / `probeMakeHashOrdered` по-прежнему вставляют все живые трассированные зонды в `hashTable`, одновременно уплотняя `lightingCmd`, `relightCmd` и `relightNewCmd` (с ограничением `<= 65535u` групп по X и равномерными grid/workgroup-stride циклами с финальным `barrier()` в `probeLighting`).
  - `GiOpt::computeRelitPeriod` держит минимальный период `8u` (не удваивает число лучей до 64 при падении FPS ниже 43) и сохраняет точный `alpha = 1 - exp(-dt / giTau)`.

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `=0`)
- `gothic-mesh-impostor-test --gpu`: `53 147` проверок (**PASS** при `OPENGOTHIC_MS=1` и `=0`; 4-кадровый `stride=2` `GI-Alloc` + `1×1` edge guard `probes=649`, compaction + `ORDERED` + zero-probe `dispatchIndirect(0/16/32)`).
- Эмпирическая верификация границ (`1 808` проверок, Metal `MS=1/0`): `giProbeHashRecords`, нечётные размеры `65×33`/`33×17`, `count==0`, `newCount > maxProbes`, 65 536 зондов со stride-wrapping, `ORDERED` zero-probe `dispatchIndirect` — **PASS**.
- `gothic-cluster-lod-test`, `gothic-vsm-grid-test` (`79 114`), `gothic-island-content-test` (`42 588`), `gothic-island-program-test` (`835`) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`2560×1440` натив, `off` vs `on`)

| Сцена и ракурс (`1440p` натив) | `GI-Alloc` (`off → on`) | `GI-Lighting` (`off → on`) | Прочие GI (`Trace + Hash`) | GPU P50 (`off → on`) |
|---|---:|---:|---:|---|
| `highpoly-nanite` `view-1-closeup` | `0,243 → 0,113 мс` (**`−53,6 %`**) | `0,600 → 0,545 мс` (`−9,2 %`) | `0,046 → 0,047 мс` | `9,537 → 9,534 мс` (`59,6→77,1 °C`) |
| `highpoly-nanite` `view-2-flythrough` | `0,234 → 0,121 мс` (**`−48,5 %`**) | `0,656 → 0,600 мс` (`−8,6 %`) | `0,130 → 0,130 мс` | `9,085 → 9,099 мс` |
| `highpoly-nanite` `view-3-dense-city` | `0,261 → 0,133 мс` (**`−49,0 %`**) | `0,424 → 0,327 мс` (**`−22,9 %`**) | `0,040 → 0,040 мс` | `9,555 → 9,502 мс` (`−0,053 мс`) |
| `perf-harbour-night` `view-1` | `0,212 → 0,100 мс` (**`−52,7 %`**) | `0,512 → 0,421 мс` (**`−17,8 %`**) | `0,043 → 0,043 мс` | `5,692 → 5,489 мс` (**`−0,203 мс`, `−3,6 %`**) |
| `perf-harbour-night` `view-2` | `0,227 → 0,108 мс` (**`−52,7 %`**) | `0,557 → 0,441 мс` (**`−20,8 %`**) | `0,045 → 0,045 мс` | `6,098 → 5,859 мс` (**`−0,239 мс`, `−3,9 %`**) |
| `perf-harbour-night` `view-3` | `0,232 → 0,105 мс` (**`−54,6 %`**) | `0,556 → 0,501 мс` (`−9,9 %`) | `0,045 → 0,047 мс` | `6,118 → 5,919 мс` (**`−0,199 мс`, `−3,2 %`**) |
| `perf-harbour-night` `view-4` | `0,221 → 0,099 мс` (**`−55,1 %`**) | `0,618 → 0,540 мс` (`−12,7 %`) | `0,048 → 0,048 мс` | `6,943 → 6,769 мс` (**`−0,174 мс`, `−2,5 %`**) |
| `perf-trees` `view-1` | `0,282 → 0,121 мс` (**`−57,1 %`**) | `1,552 → 1,282 мс` (**`−17,4 %`**) | `0,477 → 0,351 мс` (`−26,4 %`) | `18,575 → 18,620 мс` (суммарно GI **`−0,558 мс`**) |
| `perf-trees` `view-2` | `0,308 → 0,145 мс` (**`−52,8 %`**) | `0,594 → 0,516 мс` (`−13,1 %`) | `0,039 → 0,034 мс` | `13,334 → 13,336 мс` (GI `−0,246 мс`) |
| `perf-trees` `view-3` | `0,279 → 0,129 мс` (**`−53,7 %`**) | `0,856 → 0,739 мс` (`−13,6 %`) | `0,049 → 0,041 мс` | `16,155 → 16,326 мс` (GI `−0,275 мс`) |
| `perf-trees` `view-4` (`300 м`) | `0,257 → 0,131 мс` (**`−49,0 %`**) | `0,393 → 0,325 мс` (`−17,4 %`) | `0,037 → 0,038 мс` | `7,483 → 7,306 мс` (**`−0,177 мс`, `−2,4 %`**) |
| `perf-trees` `view-5` | `0,289 → 0,126 мс` (**`−56,4 %`**) | `1,689 → 1,414 мс` (`−16,3 %`) | `1,668 → 1,001 мс` (**`GI-Trace −40,7 %`**) | `17,697 → 16,984 мс` (**`−0,713 мс`, `−4,0 %`**; GI **`−1,104 мс`**) |

- **Детерминированный паритет `TAA=0` (`highpoly-shots-det.bench`, `view-1-closeup`):** **`MAE = 0,228/255`** (`<= 0,3/255`), 99-й перцентиль `4/255`, без артефактов на геометрии/листве.
- **Сходимость день→ночь (`OPENGOTHIC_GI_JUMP_RESET=0`):** в `60 FPS`-контракте (`dt = 16,67 мс`, `relitPeriod = 8u`, цикл `0,133 с`) укладывается в `<= 1,1 с`; в `30 FPS`-записи стенда (`dt = 33 мс`, `p63-gi-decay-shots`) хижина и пещера затухают до ночного равновесия за `~1,9–2,0 с` (принято пользователем в пользу защиты от просадок на `<43 FPS`).

![Паритет Stage 6.3](p63-rtgi-parity.jpg)

---

## Этап 6.4 — Half-res отражения, GPU-skip VSM и батчинг `Update globals`

Дата: 2026-12-08. Ветка: `feat/nanite-phase6-4`.

### Реализация
- **Переключатели (`override > env > ini`):**
  - `OPENGOTHIC_REFL_HALF_RES=0|1` / `[INTERNAL] reflectionsHalfRes=1`
  - `OPENGOTHIC_VSM_EMPTY_SKIP=0|1` / `[INTERNAL] vsmEmptySkip=1`
  - `OPENGOTHIC_GLOBALS_BATCH=0|1` / `[INTERNAL] globalsBatch=1`
  - `OPENGOTHIC_GLOBALS_PROFILE_MARKERS=0|1` / `[INTERNAL] globalsProfileMarkers=0`
- **6.4a — Half-res 2×2 вращающиеся отражения:** `SurfaceRefl-trace` и `Reflections-trace` (`-DHALF_RES` для `OPENGOTHIC_MS=1` и `=0`) рендерятся в `ceil(W/2) × ceil(H/2)` со сдвигом фазы по пер-проходным счётчикам `frame` (`TAA=0`-безопасно); `Pass 2` (`*_taa.frag`) сохраняет полноразрешённый `history[0/1]`, выполняет 4-tap depth/normal билатеральное восстановление с `resolveRepPx` без утечек через края воды/материалов и мягким blend-клэмпом на статических зеркалах (`roughness < 0.10`), а `water_reflection_apply.frag` адаптирует выборку `rayT` по `rawSz != fullSz`. Экономия на полуразрешённых `RGBA16F` `raw`-буферах `1440p`: `−21,1 МиБ` на активный проход.
- **6.4b — GPU-skip пустого `VSM-static-dirty` и условный `copyVsmFrame`:** `vsm_omni_cache_sync.comp` (после `memoryBarrierBuffer(); barrier();`) заполняет 28-словный `vsm.cacheDraw` indirect-буфер; при `dirty == 0` `vsmVisibilityPass`, `vsmCullMeshlets` и однобатчевый `ClusterPagePool::cullVsm` (BVH и flat `OPENGOTHIC_CLUSTER_BVH=0`) выполняются нулевыми группами, `vsmPackDraw0` безусловно сбрасывает `vsmIndirectCmd`, а оба вызова `copyVsmFrame` ограничены `settings.vsmStatsFrames`.
- **6.4c — Батчинг и профилирование `Update globals`:** `copy_globals.comp` объединяет 5 `copyBuf`-диспатчей `uboGlobal[0..4]` в один 5-видовой compute; в `ClusterPagePool::prepareFrame` убран ежекадровый CPU zero-upload `pagePriorityGpu_` через PCIe в пользу GPU `visClear` (плюс переиспользование `feedbackScratch_`); в `DrawCommands::commit` выделяется один общий `staging`-буфер на все виды; добавлены опциональные маркеры `Globals-{ubo,lights,clusters,instances,drawcmd,buckets,clusterpool,visibility0}`.

### Замеры и проверки

#### 1. Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `=0`)
- `gothic-mesh-impostor-test --gpu` (`71 616` проверок — **PASS** при `MS=1` и `=0`): вода `65×33 → 33×17` `mae = 0,022/255`, PBR `SurfaceRefl` (`r=0.05` & `0.25`) `mae = 0,275/255`, VSM `empty->0 / miss->non-zero / hit->0` + `0`-group `dispatchIndirect`, `copy_globals.comp` 0-bit parity × 5 UBO + `visClear` (`n=13`).
- Эмпирические граничные пробы Challenger (`MS=1/0`, `1×1`, `65×33` 4-phase shoreline, mirror `r=0.05`, VSM `BVH=1/0` + multi-chunk, canary `visClear` на `1`/`13`/`65537`) — **PASS**.
- `gothic-vsm-grid-test` (`79 159` пров.), `gothic-cluster-lod-test`, `gothic-island-content-test` (`42 588`), `gothic-island-program-test` (`835`) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`2560×1440` натив, `off` vs `on`)

| Сцена и ракурс (`1440p` натив) | `SurfaceRefl` (trace+taa) | `Reflections` (trace+taa) | `VSM-static-dirty` | `Update globals` | GPU P50 (`off → on`) |
|---|---:|---:|---:|---:|---|
| `highpoly-nanite` `view-1-closeup` | `0,149 → 0,116 мс` (`trace −41,9 %`) | `0,141 → 0,093 мс` (`trace −69,0 %`) | `0,036 → 0,030 мс` (`−17,1 %`) | `0,141 → 0,125 мс` (`−11,6 %`) | `9,339 → 9,409 мс` (`62,4→75,9 °C`) |
| `highpoly-nanite` `view-2-flythrough` | `0,189 → 0,165 мс` (`trace −31,2 %`) | `0,213 → 0,140 мс` (`trace −56,5 %`) | `0,171 → 0,176 мс` (движ.) | `0,281 → 0,287 мс` | `8,912 → 8,925 мс` |
| `highpoly-nanite` `view-3-dense-city` | `0,149 → 0,115 мс` (`trace −43,2 %`) | `0,300 → 0,186 мс` (`trace −57,9 %`) | `0,217 → 0,222 мс` | `0,231 → 0,250 мс` | `9,342 → 9,315 мс` (`−0,027 мс`) |
| `perf-harbour-night` `view-1` | `0,148 → 0,113 мс` (`trace −43,8 %`) | `0,141 → 0,091 мс` (`trace −70,4 %`) | `0,036 → 0,029 мс` (`−20,0 %`) | `0,051 → 0,044 мс` (`−14,0 %`) | `5,474 → 5,394 мс` (`−0,080 мс`) |
| `perf-harbour-night` `view-2` | `0,148 → 0,113 мс` (`trace −45,9 %`) | `0,141 → 0,091 мс` (`trace −70,4 %`) | `0,036 → 0,029 мс` (`−20,0 %`) | `0,060 → 0,053 мс` (`−11,9 %`) | `5,820 → 5,822 мс` |
| `perf-harbour-night` `view-3` | `0,149 → 0,114 мс` (`trace −44,6 %`) | `0,143 → 0,091 мс` (`trace −70,8 %`) | `0,036 → 0,030 мс` (`−17,1 %`) | `0,210 → 0,200 мс` (`−4,9 %`) | `5,917 → 5,839 мс` (`−0,078 мс`) |
| `perf-harbour-night` `view-4` | `0,149 → 0,113 мс` (`trace −44,6 %`) | `0,143 → 0,091 мс` (`trace −70,8 %`) | `0,036 → 0,030 мс` (`−17,1 %`) | `0,110 → 0,099 мс` (`−9,3 %`) | `6,711 → 6,862 мс` |
| `perf-trees` `view-1` | `0,159 → 0,112 мс` (`trace −58,2 %`) | `0,151 → 0,099 мс` (`trace −69,7 %`) | `0,161 → 0,168 мс` | `0,084 → 0,074 мс` (`−12,2 %`) | `18,006 → 18,289 мс` |
| `perf-trees` `view-2` | `0,316 → 0,263 мс` (`trace −36,4 %`) | `0,451 → 0,264 мс` (`trace −55,4 %`) | `0,209 → 0,212 мс` | `0,089 → 0,077 мс` (`−13,8 %`) | `13,086 → 12,986 мс` (`−0,100 мс`) |
| **`perf-trees` `view-3` (вода)** | `0,724 → 0,517 мс` (`trace −47,3 %`) | **`1,171 → 0,548 мс` (`trace −63,3 %`)** | `0,038 → 0,031 мс` (`−18,9 %`) | `0,103 → 0,098 мс` (`−5,0 %`) | **`15,858 → 15,084 мс` (`−0,773 мс`, `−4,9 %`)** |
| `perf-trees` `view-4` (`300 м`) | `0,199 → 0,177 мс` (`trace −28,0 %`) | `0,229 → 0,171 мс` (`trace −37,7 %`) | `0,171 → 0,174 мс` | `0,139 → 0,133 мс` (`−4,4 %`) | `7,277 → 7,178 мс` (`−0,099 мс`) |
| `perf-trees` `view-5` | `0,166 → 0,118 мс` (`trace −57,8 %`) | `0,159 → 0,104 мс` (`trace −71,2 %`) | `0,203 → 0,202 мс` | `0,133 → 0,126 мс` (`−5,4 %`) | `16,606 → 16,776 мс` |

- **Профиль подмаркеров `Update globals` (`p64-det-on`, `OPENGOTHIC_GLOBALS_PROFILE_MARKERS=1`):** `Globals-ubo = 0,0031 мс` (`mean 0,0034 мс`), `Globals-clusters = 0,0051 мс`, `Globals-lights = 0,0215 мс`, `Globals-clusterpool = 0,0000 мс` med (`mean 0,0048 мс`), `Globals-drawcmd`/`buckets` `< 0,001 мс`, `Globals-instances = 0,0000 мс` med (`mean 0,0619 мс`).
- **Детерминированный паритет `TAA=0` (`highpoly-shots-det.bench`, `view-1-closeup`):** **`MAE = 0,114/255`** (`<= 0,5/255`), 99-й перцентиль `3/255`; на воде и листве `perf-trees/near-30` нулевой ореол на береговой линии и отсутствие мерцания зеркальных бликов.

![Паритет Stage 6.4](p64-stage64-parity.jpg)

---

## Этап 6.5 — Оптимизация CPU `encode_record` и Vulkan-записи команд

Дата: 2026-12-08. Ветка: `feat/nanite-phase6-5`.

### Область и отложенные элементы
- По R2 этап 6.5 ограничен CPU-оптимизацией записи команд (`encode_record_ns`): проверка репозитория подтвердила наличие исходников Blender только для ели А (`scripts/content/mesh3d/blender/fir*`), поэтому 7 остальных пород деревьев отложены до готовности исходных моделей.

### Реализация (6.5a + 6.5b)
- **Переключатели (`override > env > ini`):**
  - `OPENGOTHIC_ENCODE_BATCH=0|1` / `[INTERNAL] encodeBatch=1`
  - `OPENGOTHIC_ENCODE_PROFILE_MARKERS=0|1` / `[INTERNAL] encodeProfileMarkers=0`
  - `OPENGOTHIC_VK_ENCODE_BATCH=0|1` (env, default `1`, слой Vulkan в `Tempest`)
- **6.5a — Батчинг `DrawCommands` / `PFX` и подзоны `Encode*`:** `encodebatch.h` с предзапечёнными таблицами `BakedDrawTable`/`historySlices[3][2]`, детерминированный `pipeSortKey` (порядок `Ghost`/`AdditiveLight`/`Transparent` строго сохранён), `PassBindState` (с корректными переходами `bindless ↔ !bindless` и `sharesImpl`) и `PfxObjects`/`PfxBucket` per-`fId` рабочие списки + `PfxBindState` без кэширования `L_Pfx`/`pushData`, пропуск пустых `"Grass"`-маркеров и 8 опциональных CPU-зон `FrameProfile::Zone::Encode*`.
- **6.5b — Устранение реальных горячих точек `p65-hp-prof`:**
  1. **`ClusterPagePool::prepareFrame`:** промотированы 6 постоянных scratch-векторов, добавлен 64-битный скан `feedbackScratch_` (с хвостовым скалярным циклом), `std::upper_bound` по `assetPageRanges_` (`O(log N)` с защитой от 0-страничных и выгруженных ассетов), персистентные буферы `uploadStaging_[fi]`/`uploadSlotStaging_[fi]`, однопроходная `groupActiveInstances` и единый `cullBindingsSnapshot()`.
  2. **`VisBuffer`, `VSM` и `Reactive-clear`:** элизия 2 мёртвых compute-диспатчей `VisBuffer-Disp-SW` при `dispSwPx <= 0.f` (сохраняя сбросы `visDispIndirect_`/`visDispAlloc_` для `VisBuffer-Disp-HW`), слияние 4–5 мелких сбросов `VSM-cache-sync` в один `OpenGothic/shader/virtual_shadow/vsm_cache_reset.comp`, свёртка отдельного прохода `Reactive-clear` в `HairOIT-Resolve` / `Translucent`.
  3. **`Tempest` Vulkan (`OPENGOTHIC_VK_ENCODE_BATCH=1`):** L1 кэш bindless-дескрипторов на `VCommandBuffer` (сохранён через `newChunk()`, проверка `VPoolCache::epoch` на каждом поиске), inline `labelBuf[48]` + `reserve(128)` в `VFrameProfileQueries::Region`, устранение обнуления стека в `VPushDescriptor::pushDirect`/`write()`, lock-free кэш `VTexture::mipViews` (только default `ComponentMapping` и `is3D == this->is3D`) и per-target маска стадий в `ResourceState::onUavUsage`.

### Замеры и проверки

#### 1. Apple M1 Pro Metal и CPU-контракты (`OPENGOTHIC_MS=1` и `=0`)
- `gothic-mesh-impostor-test` (`548` CPU проверок: матрица `EncodeBatchOpt`, `PipeSortKey`/`buildBakedDrawTable`, `DrawBindStateModel`, `PfxBindStateModel`, `assetPageRanges_` + 64-битный скан `feedbackScratch_`) — **PASS**.
- `gothic-mesh-impostor-test --gpu` (`71 884` проверок — **PASS** при `MS=1` и `=0`): `EncodeBatch`, 5-проходный `PfxObjects`, `Reactive-clear` (`hasOitHair=false/true`, `MAE = 0/0`), `VisBuffer-Disp-SW` (`sw0/sw64 MAE = 0/0`), `vsm_cache_reset.comp` побитовое равенство.
- `gothic-settings-test` (`29`), `gothic-cluster-lod-test`, `gothic-vsm-grid-test` (`79 159`), `gothic-island-content-test` (`42 588`), `gothic-island-program-test` (`835`), Challenger (`1M` оп. `ResourceState`, 12 матриц `vsm_cache_reset`, `ClusterPagePool`, `VFrameProfileQueries::Region`), `engine_layers.py --strict` (`0`), `debt.py check --base origin/main`, `check.py run` (`15 passed`) — **PASS**.

#### 2. `ryzen-win` RTX 3080 Vulkan (`highpoly-nanite` TAAU `0.5` `1280×720 → 2560×1440` + охлаждённый `perf-trees`)
- **Профилирование подзон `p65-hp-prof` (`ENCODE_PROFILE_MARKERS=1`, `encode_record_ns = 1,518 мс` med):** `EncodeVsm 0,219 мс` (`0,294` mean), `EncodeVisBuffer 0,210 мс`, `EncodeLightingInner 0,184 мс`, `EncodePost 0,167 мс`, `EncodeWater 0,131 мс`, `VisibilityCpu 0,113 мс` (`view-2 0,266 мс` mean), `SkyPrepare 0,066 мс`, `EncodeHiZ 0,052 мс`, `EncodeGBufferDraws 0,048 мс`, `EncodePreShadow 0,036 мс`, `EncodePfxDraw 0,012 мс`. (Показало, что 6.5a `DrawCommands`+`PFX` занимали всего `0,060 мс` и дали `−0,019 мс` `1,360 → 1,341 мс`, что и запустило 6.5b.)

| Сцена / ракурс (`ryzen-win` Vulkan) | `encode_record` OFF (`0/0`) | `encode_record` ON (`1/1`) | Доп. метрика / GPU P50 |
|---|---:|---:|---|
| `highpoly-nanite` TAAU `0.5` `view-1-closeup` | `1,438 мс` (P95 `1,543`) | **`1,404 мс` (`−0,034 мс`)** | P95 `1,543 → 1,497 мс`, `dt = 8,0 мс` |
| `highpoly-nanite` TAAU `0.5` `view-2-flythrough` | `1,354 мс` (P95 **`2,439`**) | **`1,329 мс` (`−0,025 мс`)** | **P95 `2,439 → 2,137 мс` (`−0,302 мс`)**, `vis_cpu` mean `0,213 → 0,176 мс` (`−17,4 %`) |
| `highpoly-nanite` TAAU `0.5` `view-3-dense-city` | `1,325 мс` (P95 `1,421`) | **`1,284 мс` (`−0,041 мс`)** | `Reactive-clear` и `VisBuffer-Disp-SW` ×2 полностью элидированы |
| `perf-trees` (`p64-trees-on → p65b-trees-11` охлажд.) | `1,252 / 1,494 / 1,521 / 0,966 / 1,565 мс` (`6.4`) | `1,305 / 1,569 / 1,562 / 1,026 / 1,620 мс` | **GPU P50 лучше во всех 5 видах:** `18,29→17,54`, `12,99→12,37`, `15,08→14,56`, `7,18→6,93`, `16,77→16,20 мс` (`−0,25…−0,75 мс`) |

- За Фазы 6.4+6.5 `encode_record_ns` на `highpoly-nanite` снизился с **`1,902 мс`** (`p64-hp-off` натив) и `1,625 мс` (`p64-hp-on`) до **`1,284–1,404 мс`** (`dt = 8,0 мс` = `125 FPS`, GPU `4,82–4,92 мс`). Изолированный 6.5b A/B показывает, что при ~`180` проходах/диспатчах на Vulkan `bindless=1` на современном 8-ядерном CPU оставшиеся `~1,33 мс` обусловлены в основном самим драйверным вызовом `vkCmd*`, поэтому программное кэширование снимает пики стриминга (`−0,302 мс` P95 в `view-2`), но не даёт дальнейшего сокращения медианы на `−0,6…1,0 мс`.

![Паритет Stage 6.5](p65-encode-batch-parity.jpg)
