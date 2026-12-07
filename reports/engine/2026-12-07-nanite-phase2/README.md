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
