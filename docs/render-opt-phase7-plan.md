# План Фазы 7: GPU-оптимизации рендера и архитектура деревьев после Фазы 6

Связанные документы: [план Фазы 6](render-opt-phase6-plan.md), [отчёт Фазы 6](../reports/engine/2026-12-08-nanite-phase6/README.md), [план Nanite-геометрии](nanite-geometry-plan.md), [кластерный рендер деревьев](trees-nanite-plan.md), [план травы](grass-plan.md), [карта рендера](map/engine-render.md).

## Как работает сейчас

### Базовая линия `main` после завершения Фазы 6 (`b54fe6347`, PR #2141–#2156)

После закрытия всех пяти этапов Фазы 6 (pre-texture reject `VisBuffer-HW-AlphaTest` + 4-я корзина `VIS_RESOLVE_FOLIAGE`, half-res `probe_ambient`, оптимизация RT-GI `GI-Alloc`/`GI-Lighting`, half-res отражения + VSM empty-skip + батчинг `Update globals`, CPU `encode_record`) на `ryzen-win` (RTX 3080, `2560×1440`, Vulkan, `RT + GI + VSM`, `frameprofile.csv.gpu.csv`) снята свежая базовая линия по 4 сценариям:

| Сцена (`2560×1440`, RTX 3080, `b54fe6347`) | Кадр P50 (FPS) | GPU P50 | Главные проходы GPU (P50) | VRAM |
|---|---:|---:|---|---:|
| `highpoly-nanite` `view-1-closeup` (`4 м`, `DISP=1`) | **9,36 мс** (`106,9`) | **9,30 мс** | `VisBuffer-Resolve` **1,36 мс**, `VisBuffer-Disp-HW` **1,06 мс**, `Grass` **0,674 мс**, `DirectSunLight-VSM` **0,549 мс**, `GI-Lighting` **0,541 мс**, `GBuffer` **0,379 мс**, `AmbientLight` **0,252 мс** | `4 984 МиБ` |
| `highpoly-nanite` `view-2-flythrough` (полёт) | **11,61 мс** (`86,1`) | **8,35 мс** | `VisBuffer-Resolve+GBuf` **1,141 мс**, `GI-Lighting` **0,563 мс**, `VisBuffer-SW` **0,517 мс**, `DirectSunLight-VSM` **0,393 мс**, `MotionBlur-gather` **0,335 мс**, `VSM-rendering` **0,317 мс**, `VSM-dynamic-overlay` **0,294 мс** | `4 984 МиБ` |
| `highpoly-nanite` `view-3-dense-city` (город) | **9,61 мс** (`104,1`) | **8,86 мс** | `VisBuffer-Resolve+GBuf` **1,702 мс**, `VisBuffer-SW` **0,487 мс**, `DirectSunLight-VSM` **0,455 мс**, `VSM-rendering` **0,413 мс**, `VSM-dynamic-overlay` **0,378 мс**, `GI-Lighting` **0,324 мс**, `Clouds-march` **0,260 мс** | `4 984 МиБ` |
| `highpoly-nanite` **TAAU `0.5`** (`view-1/2/3`) | **8,27–8,33 мс** (`120` cap) | **4,86–4,96 мс** (`~204 FPS`) | `Grass` **0,634 мс** (**#1 проход на `view-1`**, 12,8 %), `MotionBlur-gather` **0,341 мс** (`view-2`), `encode_record` **1,30–1,43 мс** | `5 830 МиБ` |
| `perf-harbour-night` `view-1..4` (ночная гавань) | **8,31–8,34 мс** (`120` cap) | **5,35–6,61 мс** | `VisBuffer-Resolve` **0,61…0,95 мс**, `VisBuffer-Disp-HW` **0,14…1,01 мс**, `GI-Lighting` **0,42…0,58 мс**, `AmbientLight` **0,24…0,29 мс** | `4 951 МиБ` |
| `perf-trees.bench` `view-1/2/3/5` (`1 024` ели `AlphaTest`) | **12,46–17,46 мс** (`57–80`) | **12,42–17,43 мс** (`view-4`: **6,97 мс**) | `VisBuffer-HW-AlphaTest` **2,49–4,98 мс** (**20–29 %**), `VSM-rendering` **1,12–1,37 мс**, `GI-Lighting` **1,24–1,37 мс**, `VisBuffer-Resolve` **1,07–1,08 мс**, `GI-Trace` **0,92 мс**, `DirectSunLight-VSM` **0,63–0,73 мс**, `Grass` **0,56 мс**, `MotionBlur-gather` **0,54 мс** | `5 584 МиБ` |

### Ключевые оставшиеся узкие места в коде

1. **`VisBuffer-HW-AlphaTest` без порядка по глубине (`2,49–4,98 мс` в лесу):**
   - В `OpenGothic/common/graphics/clusterpagepool.cpp` очереди `AT1` (`4*cap`) и `AT2` (`5*cap`) заполняются в произвольном порядке обхода BVH/страниц. Хотя шаг 6.1a проверяет `visBuf64` до выборки текстуры (`vis_hw_raster.frag`), дальние кластеры крон всё ещё часто растеризуются раньше ближних и тратят TMU/атомики впустую.
   - Нарезка уже выделенных срезов `AT1` и `AT2` (`visPayloadCap_ = 1 048 576` на срез) на **4 дистанционных ведра спереди назад** (`Near → Mid → Far → VeryFar`, по `cap / 4 = 262 144` кластера) стоит `+0 МиБ` VRAM и `0` дополнительных compute-проходов.
2. **`Grass` — главный проход при TAAU `0.5` (`0,674 мс` натив / `0,634 мс` TAAU, 94 % vertex-bound):**
   - В `OpenGothic/shader/grass/grass.vert` (`GRASS_PLAIN` / `GRASS_FLORA`) и `grass_mesh.vert` каждый кадр с `scene.motionVectors != 0` повторно вычисляет полную физику ветра и приминания (`foliageFrontAt`, `sampleGrassBendGrid`, `bladeTilt`, `bladePoint` / `floraWindVec`) для прошлого кадра — включая корневые вершины (`k == 0`, где `stem == stemPrev == 0`), статические кадры (когда ветер и приминание не менялись) и далёкие травинки (`still == 0`, где `flutter` всё равно считает `2× sin()` и умножает на `0`).
   - В `grass.vert` цикл `bladePoint(tilt, k, nSeg, height)` для многосегментных пучков (`Clump3MacroLink = 12` сегментов / `111` вершин на корень, `Clump3UltraLink = 7`, `Clump3NearLink = 5`) вызывает `bladeDir()` с `atan/sin/cos` до `12` раз на вершину в каждом из двух проходов.
3. **`DirectSunLight-VSM` (`0,39–0,73 мс` во всех дневных сценах):**
   - В `OpenGothic/shader/virtual_shadow/vsm_sun_shadow.glsl` (общий для `direct_light.frag`, воды, полупрозрачных, волос и водопадов) 4×4 tent PCF выполняет **17 отдельных 3D-чтений `texelFetch(pageTbl, ...)`** и **17 2D-чтений `texelFetch(pageData, ...)`** (`34` выборки на каждый освещённый пиксель).
   - Для **95,4 %** пикселей всё 4×4-окно лежит на **той же самой странице VSM `128×128`**, уже найденной для центрального текселя `zc` — 16 из 17 обращений к 3D `pageTbl` полностью избыточны (побитово `MAE = 0`).
   - Кроме того, **75–85 %** освещённых пикселей находятся целиком на свету или целиком в тени: проверка 4 углов окна `(0,0), (3,0), (0,3), (3,3)` + центра `lc` позволяет мгновенно вернуть `lc` и пропустить оставшиеся **11 чтений `pageData`** (`34 → 6` выборок).
4. **`MotionBlur-gather` (`0,34 мс` в `view-2` при нативе и TAAU `0.5`, `0,54 мс` в `perf-trees/view-5`):**
   - В `OpenGothic/shader/motionblur/motion_blur_gather.frag` работает на полном выходном разрешении `2560×1440` (даже при TAAU `0.5`) и при любом `maxSpeed >= 0.5 px` всегда делает фиксированные `TAP_PAIRS = 8` (`16` сэмплов = `32–48` текстурных чтений на пиксель), даже когда реальная скорость смаза всего `1–3 px`.
   - Адаптивное число пар `tapPairs = clamp(int(ceil(maxSpeed * 0.5)), 2, TAP_PAIRS)` сохраняет `>= 2×` Найквиста вдоль вектора смаза, сокращая выборки в `2–4×` при плавном движении камеры.

### Принципы Фазы 7

- **Паритет Vulkan + Apple Silicon Metal:** единые шейдеры и пути команд для Vulkan и Metal (`OPENGOTHIC_MS=1` и `=0`).
- **Строгие откатные флаги (`env > ini`):** каждый подшаг имеет независимый переключатель `OPENGOTHIC_*=0|1` / `[INTERNAL]` с умолчанием `1`.
- **Чистота слоя `platform` и храповика долга:** `scripts/engine_layers.py check --base origin/main --strict` = `0` нарушений, `scripts/debt.py check --base origin/main` = PASS.
- **Честные замеры по бюджету:** если подшаг не даёт чистого выигрыша на RTX 3080 или нарушает паритет `TAA=0` (`MAE > 0,5/255`), он не принимается по умолчанию без решения пользователя.

---

## Этапы Фазы 7

### Этап 7.1 — Быстрые точечные GPU-победы (`AlphaTest` Front-to-Back, `Grass` VS, `DirectSunLight-VSM`, `MotionBlur-gather`) — **В РАБОТЕ**

- **Цель:** снять **`−0,8…1,6 мс`** в городе/при TAAU и **`−1,5…2,5 мс`** в плотном лесу при нулевом росте VRAM (`+0 МиБ`) и паритете `TAA=0` `MAE ≤ 0,5/255`.
- **Подшаги:**
  1. **7.1a — 4-уровневая сортировка спереди назад (`Front-to-Back`) для `VisBuffer-HW-AlphaTest` (`OPENGOTHIC_VISBUFFER_ATEST_FTB=0|1`, `[INTERNAL] visBufferAlphaTestFtb=1`):**
     - Нарезка уже выделенных областей `AT1` (`4*cap`) и `AT2` (`5*cap`) в `visIndexListsGpu_` на 4 дистанционных ведра по `cap / 4 = 262 144` кластера (`< 14 м`, `14–32 м`, `32–70 м`, `>= 70 м`; при `FTB=0` вся запись идёт в ведро `0` с полным лимитом `cap`).
     - Расширение `visDrawIndirectGpu_` с `52` до `100` слов (`+192 Б`) под 4 пары indirect-команд `AT1[0..3]` / `AT2[0..3]`.
     - В `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp` выбор ведра по дистанции сферы кластера до камеры; при переполнении конкретного ведра — чистый откат кластера в `DrawCommands`.
     - В `VisBuffer::rasterizeAlphaTest()` — 4 упорядоченных `drawMeshTasksIndirect` (`Near → Mid → Far → VeryFar`) для `AT1` и `AT2`. Ожидаемо: побитово `MAE = 0` на `TAA=0`, усиление эффекта `6.1a` pre-texture reject.
     - **Модули:** `OpenGothic/common/graphics/{clusterpagepool.{h,cpp},visbuffer.{h,cpp},renderer_settings.cpp}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/materials/{cluster_bvh_common.glsl,cluster_bvh_eval.comp,cluster_page_cull.comp,vis_hiz_retest.comp,vis_hw_raster.mesh}`.
  2. **7.1b — Оптимизация вершинного конвейера `Grass` (`OPENGOTHIC_GRASS_OPT=0|1`, `[INTERNAL] grassOpt=1`, бит `VF2_GRASS_OPT` в `SceneDesc::viewFlags2`):**
     - В `OpenGothic/shader/grass/grass.vert`:
       - Побитовый пропуск второго прохода (`motionVectors`) на корневых вершинах (`k == 0`, где `stem == stemPrev == 0` и `offPrev == off`) и при неизменных параметрах ветра и приминания (`bendPrev == bendCur`, `squashPrev == squashCur`, совпадение фаз/фронта ветра).
       - Побитовый пропуск `2× sin()` флаттера в `bladeTilt()` при `still <= 0.0` (`d >= 30 м`).
       - При активном ветре: 2-точечная разностная квадратура для `stemPrev - stem` (`min(k, 2)` шагов интегрирования `hPrev*bladeDir(tiltP, u) - h*bladeDir(tilt, u)` — точный `0` в штиль и `< 0,005 px` в ветер).
       - 3-точечная квадратура Гаусса-Лежандра для `bladePoint(tilt, k, nSeg, height)` на `k >= 5` (`Clump3MacroLink`/`Clump3UltraLink`/`Clump3NearLink`), сокращающая цикл `atan/sin/cos` в `2–4×` при отклонении `< 0,03 см`.
     - В `OpenGothic/shader/grass/grass_mesh.vert`: побитовый пропуск `motionVectors` при `wf <= 0.001` или неизменном ветре/приминании, и пропуск `2× sin()` флаттера при `still <= 0.0`.
     - **Модули:** `OpenGothic/common/graphics/{sceneglobals.{h,cpp},renderer_settings.cpp}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/{scene.glsl,grass/grass.vert,grass/grass_mesh.vert}`.
  3. **7.1c — `DirectSunLight-VSM`: same-page fast-path + 5-tap penumbra early-out (`OPENGOTHIC_VSM_SUN_EARLY_OUT=0|1`, `[INTERNAL] vsmSunEarlyOut=1`, бит `VF2_VSM_SUN_EARLY_OUT` в `SceneDesc::viewFlags2`):**
     - В `OpenGothic/shader/virtual_shadow/vsm_sun_shadow.glsl`:
       - Same-page fast-path (`((base.x - 1) >> 7) == ((base.x + 2) >> 7)` и аналогично по `y` внутри границ клипмапа): повторное использование `pageId` центрального текселя `zc` вместо 16 повторных 3D `texelFetch(pageTbl, ...)` (побитово `MAE = 0`).
       - 5-tap penumbra early-out: проверка 4 углов окна 4×4 (`(0,0)`, `(3,0)`, `(0,3)`, `(3,3)`) и центра `lc`; при единогласии (`all 0` или `all 1`) немедленный возврат `lc` без 11 оставшихся чтений `pageData`.
     - Автоматически ускоряет всех 6 потребителей `vsm_sun_shadow.glsl` (`direct_light`, вода, полупрозрачные, волосы, водопады).
     - **Модули:** `OpenGothic/common/graphics/{sceneglobals.{h,cpp},renderer_settings.cpp}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/{scene.glsl,virtual_shadow/vsm_sun_shadow.glsl}`.
  4. **7.1d — `MotionBlur-gather`: адаптивное число пар сэмплов `tapPairs` (`OPENGOTHIC_MOTION_BLUR_ADAPTIVE=0|1`, `[INTERNAL] motionBlurAdaptive=1`):**
     - В `OpenGothic/shader/motionblur/motion_blur_gather.frag` и `OpenGothic/common/graphics/motionblur.h`: передача флага через старший бит `flags` / `Push` (без изменения размера push-констант) и масштабирование `tapPairs = clamp(int(ceil(maxSpeed * 0.5)), 2, TAP_PAIRS)` с сохранением симметричного весового суммирования.
     - **Модули:** `OpenGothic/common/graphics/{motionblur.h,renderer_post.cpp,renderer_settings.cpp}`, `OpenGothic/common/settings.cpp`, `OpenGothic/shader/motionblur/motion_blur_gather.frag`.
- **Бюджет замеров и приёмка этапа 7.1:**
  - **Apple M1 Pro Metal (`OPENGOTHIC_MS=1` и `=0`):** сборка `RelWithDebInfo`, новые GPU-контракты в `OpenGothic/tests/mesh_impostor_test.cpp` (7.1a FTB parity `MAE = 0`, 7.1c VSM same-page + 5-tap parity, 7.1d MotionBlur adaptive parity, 7.1b Grass shader build + parity), прогон `gothic-mesh-impostor-test --gpu`, `gothic-cluster-lod-test`, `gothic-vsm-grid-test`, `gothic-island-{content,program}-test`, `engine_layers.py --strict`, `debt.py check`, `check.py run`.
  - **`ryzen-win` RTX 3080 (`2560×1440` Vulkan):** 6 прогонов (~8 минут) — A/B (`off` vs `on`) на `highpoly-nanite.bench` (native + TAAU `0.5`) и `perf-trees.bench`, плюс детерминированный `TAA=0` паритет (`MAE ≤ 0,5/255`, сжатый proof JPEG `< 3 МБ` в `reports/engine/2026-12-08-nanite-phase7/`).

---

### Этап 7.2 — Геометрия дисплейсмента, `VisBuffer-Resolve` и RT/VSM леса (план)

- **7.2a — `VisBuffer-Disp-HW` flat-patch skip + выделенная корзина `VIS_RESOLVE_DISP`:** пропуск микротесселяции на плоских патчах (`maxH - minH < eps` по `orm.a`) и разгрузка `VIS_RESOLVE_HEAVY` (потенциал `−0,4…0,7 мс` в `view-1-closeup` и ночной гавани).
- **7.2b — Грубый RT Proxy-BLAS для крон деревьев (`GI-Trace` + `GI-Lighting`):** генерация/привязка упрощённого прокси-BLAS кроны без 45k-карточек `AlphaTest` (потенциал `−0,6…1,0 мс` в лесу).
- **7.2c — `VSM-rendering` + `VSM-dynamic-overlay` (лес и город):** сокращение перерисовки дальних клипмапов при неподвижной камере и оптимизация `VSM-dynamic-overlay` (`0,38 мс` город / `1,37 мс` лес).

### Этап 7.3 — Перекрытие работы GPU (`Async Compute`) и half-res эффекты (план)

- **7.3a — `Async Compute` в `Tempest` (Vulkan):** выделенная compute-очередь + timeline-семафоры для перекрытия `GI-Trace`/`GI-Lighting`, `Reflections-trace` и `Clouds-march` с графическими проходами `VisBuffer`/`VSM` (потенциал `−1,0…2,0 мс` на всём кадре).
- **7.3b — Half-res / temporal `SSAO` и `Clouds-march`:** снижение `Clouds-march` (`0,26 мс`) и `SSAO` (`~0,25 мс`) при 1440p натив.

---

## Архитектура деревьев: стратегический выбор перед производством 7 пород

Текущие ели в `perf-trees.bench` одновременно **дорогие для GPU** (`VisBuffer-HW-AlphaTest` **2,49–4,98 мс**, `VSM-rendering` **1,37 мс**, `GI-Lighting` **1,24–1,37 мс**, суммарно `12,4–17,4 мс` при `1 024` деревьях) и **визуально отстают от современного AAA-уровня**.

### Почему текущие деревья и тяжёлые, и невыразительные

1. **Проблема 45k `AlphaTest`-карточек:**
   - **Производительность:** у карт хвои **`41,6 %` прозрачных пикселей** и 15–30 слоёв перекрытия; каждый слой отключает аппаратный Early-Z, множит `2×2` quad overdraw на 1–3 px треугольниках, вынуждает RT-лучи GI/отражений выполнять `any-hit` alpha-test и перегружает `VSM-rendering`.
   - **Внешний вид:** плоские карточки дают «бумажные» края, жёсткие теневые ступеньки, отсутствие **Crown Normal Transfer** (нормали не перенесены со сферического/ярусного объёма кроны), слабое запечённое внутрикронное AO в глубине веток и однотонность без вариативности цвета/сухих веток по экземплярам.
2. **Проблема 480k непрозрачной 3D-хвои без вокселей:**
   - В опыте `tree-nanite-plan` 100 % непрозрачные 3D-иглы выглядят объёмно вблизи, но при обычном упрощении треугольников (edge collapse) упираются в порог **`~250 000` треугольников на дерево** — разъединённые микро-иглы невозможно сливать рёбрами без «облысения» кроны.

### Два современных AAA-подхода (сравнение для выбора до 7 пород)

| Критерий | Вариант A: **UE 5.6+ Nanite Foliage (3D + Voxel Bricks)** *(The Witcher 4 / UE 5.6+)* | Вариант B: **Tight-Cutout AAA 3D-лапы + Crown Normal Transfer** *(KCD2 / Horizon / Ghost of Tsushima)* |
|---|---|---|
| **Ближний план (`0–25 м`)** | 100 % непрозрачные 3D-иглы/листья через Nanite Assemblies (`0` alpha-test, полный Early-Z, микротени на каждом листе) | Объёмные изогнутые 3D-лапы с жёсткой обрезкой полигона по контуру (**`< 12 %` пустой альфы**), 0 плоских крестов |
| **Средний план (`25–150 м`)** | **Nanite Voxels (`4×4×4` / 64-бит маска вокселя на кластер)**: при `< 1–2 px` треугольники схлопываются в плотные воксельные кирпичи с нормалью и AO (решает потолок `250k` треуг. и убирает `AlphaTest` навсегда) | Чистые LOD1/LOD2 + `7.1a` Front-to-Back + грубый RT Proxy-BLAS (`7.2b`) |
| **Дальний план (`> 150 м`)** | Готовый октаэдральный импостор D6.6 (`6,97 мс` на `1 024` дерева) | Готовый октаэдральный импостор D6.6 (`6,97 мс` на `1 024` дерева) |
| **Качество картинки** | **Эталон next-gen:** нулевое мерцание альфы, живой объёмный свет и микро-тени на каждом листе вплоть до горизонта | **Уровень KCD2 / Horizon:** мягкий объём кроны за счёт Crown Normal Transfer, запечённого глубинного AO, SSS просвечивания и per-instance оттенков |
| **Оценка `1 024` дерева (RTX 3080, 1440p)** | **~7–9 мс GPU** (`110–140 FPS`, `0 мс` `AlphaTest`, дешёвый VSM и RT-GI) | **~9–11 мс GPU** (`90–110 FPS` с `7.1a` + `7.2b` и `< 12 %` пустой альфы) |
| **Сложность реализации** | **Высокая (2–3 недели R&D в движке):** офлайн-вокселизация крон в `.clod` v5 + SW/HW рендер `4×4×4` воксельных кирпичей в `VisBuffer` + VSM/RT поддержка | **Низкая (3–5 дней в Blender-конвейере):** обновление генератора деревьев (tight-cutout геометрия, Crown Normal Transfer, vertex AO, вариативность) на уже готовом `.clod` v4 + D6.6 |
| **Зависимость от 7 пород** | Требует прототипа на 1 ели и расширения формата `.clod` до генерации остальных 7 пород | Можно сразу калибровать на 1 ели (сравнение кадров + FPS) и тиражировать на все 7 пород |

**Ворота решения:** генерация остальных 7 пород деревьев остаётся на паузе до выбора стратегии (Вариант A — R&D Nanite Voxels на одной ели, либо Вариант B — быстрый визуально-производительный апгрейд Tight-Cutout + Crown Normal Transfer на одной ели, либо гибрид: Вариант B как немедленный стандарт качества и Вариант A как отдельная ветка R&D для `.clod` v5).

---

## Журнал

- **2026-12-08:** Снята свежая базовая линия `main` (`b54fe6347`) на `ryzen-win` RTX 3080 (`2560×1440`) по 4 сценариям (`highpoly-nanite` native и TAAU `0.5`, `perf-harbour-night`, `perf-trees`), зафиксированы план Фазы 7 (акцент на этап 7.1) и стратегическое сравнение архитектур деревьев (Nanite Voxels vs Tight-Cutout AAA).
