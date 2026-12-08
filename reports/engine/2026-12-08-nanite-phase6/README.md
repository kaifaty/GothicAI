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
