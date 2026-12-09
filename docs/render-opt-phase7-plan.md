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

### Этап 7.1 — Быстрые точечные GPU-победы (`DirectSunLight-VSM`, `MotionBlur-gather`, `Grass` VS; эксперимент `AlphaTest` FTB) — **ЗАВЕРШЁН**

- **Цель:** снизить стоимость `DirectSunLight-VSM`, `MotionBlur-gather`, `Grass` и проверить 4-уровневый Front-to-Back для `VisBuffer-HW-AlphaTest` при нулевом росте VRAM (`+0 МиБ`) и паритете `TAA=0` `MAE ≤ 0,5/255`.
- **Реализация и решения по подшагам:**
  1. **7.1a — `VisBuffer-HW-AlphaTest` 4-tier Front-to-Back (ОТБРОШЕНО):** проверено на `ryzen-win` RTX 3080 (`perf-trees.bench`); после устранения переполнения Tier 3 (`AT2 cap/2`, 0 перелива в `GBuffer`) разбиение одного `dispatchMeshIndirect` на 4 последовательных вызова дало **`+3,5…+4,1 %` замедления** на `view-1/5` (после нормировки по частоте SM) из-за wave-drain пузырей и разрыва пространственной локальности крон. Ветка 7.1a откачена целиком.
  2. **7.1b — Оптимизация вершинного конвейера `Grass` (`OPENGOTHIC_GRASS_OPT=0|1`, `[INTERNAL] grassOpt=1`, `VF2_GRASS_OPT = 0x1000`):** в `grass.vert` и `grass_mesh.vert` — побитовый пропуск `motionVectors` на корневых вершинах (`k == 0`) и в штиль/неизменный bend, пропуск `2× sin()` флаттера при `still <= 0`, 2-точечная разностная квадратура `stemPrev - stem` в ветер и 3-точечная квадратура Гаусса-Лежандра для `bladePoint` при `k >= 5` (`< 0,01 см` на гладких / `0,115 см` на макс. droop). На RTX 3080 `view-1-closeup` нейтрально (`0,687 → 0,685 мс`, `−0,3 %` при `1890 MHz`, `0` регрессий), экономит VS ALU на ближних макро-пучках и iGPU/Metal.
  3. **7.1c — `DirectSunLight-VSM`: same-page fast-path + 5-tap penumbra early-out (`OPENGOTHIC_VSM_SUN_EARLY_OUT=0|1`, `[INTERNAL] vsmSunEarlyOut=1`, `VF2_VSM_SUN_EARLY_OUT = 0x800`):** в `vsm_sun_shadow.glsl` (и всех 5 потребителях: `direct_light`, вода/полупрозрачные, волосы, водопады) повторное использование `centerPageD` на 95,4 % пикселей (`−16` 3D-чтений `pageTbl`) и 5-выборочный ранний выход (4 угла + центр `lc`, `−11` чтений `pageData`).
  4. **7.1d — `MotionBlur-gather`: адаптивное `tapPairs` (`OPENGOTHIC_MOTION_BLUR_ADAPTIVE=0|1`, `[INTERNAL] motionBlurAdaptive=1`):** в `motion_blur_gather.frag` и `MotionBlur::GatherPush::flags` (`bit 0`) масштабирование `tapPairs = clamp(int(ceil(maxSpeed * 0.5)), 2, 8)` при сохранении `>= 2×` Найквиста и точного раннего выхода на неподвижных пикселях.
- **Модули:** `OpenGothic/common/graphics/{phase7opt.h,motionblur.h,sceneglobals.{h,cpp},renderer_post.cpp,renderer_settings.cpp}`, `OpenGothic/shader/{scene.glsl,virtual_shadow/vsm_sun_shadow.glsl,lighting/direct_light.frag,materials/main_frag_common.glsl,hair/hair_oit.frag,water/waterfall_{mist,particles}.frag,motionblur/motion_blur_gather.frag,grass/grass.vert,grass/grass_mesh.vert}`, `OpenGothic/tests/mesh_impostor_test.cpp`.
- **Итоги приёмки ([подробный отчёт](../reports/engine/2026-12-08-nanite-phase7/README.md)):**
  - `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `+0 МиБ` VRAM): `DirectSunLight-VSM` **`−20,8…−29,1 %`** во всех 11 ракурсах (плюс `Translucent −25 %`, `WaterfallMist −22 %`); `MotionBlur-gather` **`−52,3…−53,3 %`** (`−0,186…−0,208 мс`) на облётах города (натив и TAAU `0.5`) и `−43,5 %` на `perf-trees/view-1`; общий GPU P50 снижен на **`−0,13…−0,32 мс`** в городе натив (`view-2: 9,222 → 8,903 мс`), **`−0,186 мс` (`−3,7 %`)** при TAAU `0.5` (`view-2: 4,998 → 4,813 мс`) и **`−0,41…−0,57 мс`** в плотном лесу (`view-1: 17,668 → 17,100 мс`, `view-5: 16,426 → 16,013 мс`).
  - Детерминированный `TAA=0` паритет (`view-1-closeup` `2560×1440`): **`MAE = 0,0854/255`** (`<= 0,5/255`).
  - Apple M1 Pro Metal (`OPENGOTHIC_MS=1/0`): `gothic-mesh-impostor-test --gpu` (`Stage 7.1c MAE=0/255`, `Stage 7.1d stillMax=0 / slowMae=0,098/255 / fastMax=0`), `gothic-{vsm-grid,grass,island-content,island-program}-test`, `engine_layers.py --strict` (`0` нарушений), `debt.py check` — **PASS**.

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

**Принятое решение (2026-12-09):** выбран **Вариант A — Nanite Voxels** (`3D непрозрачные иглы/листья 0–25 м → 4×4×4 Nanite Voxel Bricks 25–150 м → штатный импостор D6.6 > 150 м`). Подробное исследование эталонов UE 5.6/5.7, аудит конвейера OpenGothic, спецификация бинарного формата `.clod` v5, алгоритмы `vis_voxel_raster` / `vis_resolve` / `vsm_voxel_raster` / greedy-meshed RT Proxy-BLAS, критерии приёмки и поэтапная дорожная карта **V1–V5** зафиксированы в [исследовании и спецификации Nanite Voxels](../reports/engine/2026-12-09-nanite-voxels-research/README.md). Генерация оставшихся 7 пород остаётся на паузе до визуальной и скоростной приёмки пилотной ели на этапе **V4**.

---

## Журнал

- **2026-12-08:** Снята свежая базовая линия `main` (`b54fe6347`) на `ryzen-win` RTX 3080 (`2560×1440`) по 4 сценариям (`highpoly-nanite` native и TAAU `0.5`, `perf-harbour-night`, `perf-trees`), зафиксированы план Фазы 7 (акцент на этап 7.1) и стратегическое сравнение архитектур деревьев (Nanite Voxels vs Tight-Cutout AAA).
- **2026-12-08 (этап 7.1):** Приняты **7.1c** (`DirectSunLight-VSM` same-page + 5-tap early-out: `−20,8…−29,1 %` во всех 11 ракурсах + `Translucent −25 %`, `WaterfallMist −22 %`), **7.1d** (`MotionBlur-gather` адаптивный `tapPairs`: `−52,3…−53,3 %` на облётах города и `−43,5 %` на `perf-trees/view-1`) и **7.1b** (`Grass` VS fast-paths: нейтрально на RTX 3080, `0` регрессий); эксперимент **7.1a** (4-tier Front-to-Back `VisBuffer-HW-AlphaTest`) показал `+3,5…+4,1 %` замедления на `view-1/5` без перелива и откачен. Паритет `TAA=0` `MAE = 0,0854/255`, Metal `MS=1/0` PASS. [Отчёт 7.1](../reports/engine/2026-12-08-nanite-phase7/README.md).
- **2026-12-09 (архитектура деревьев — V0):** Пользователь выбрал **Вариант A (Nanite Voxels)**. Выполнено исследование эталонов UE 5.6/5.7 и аудит кода OpenGothic, оформлена [спецификация `.clod` v5 и план V1–V5](../reports/engine/2026-12-09-nanite-voxels-research/README.md) (`ClusterFlagVoxel = 8u`, `4×4×4` кирпичи до `64` на кластер под 6-битный `primId`, `vis_voxel_raster.comp` Vulkan+Metal, `vsm_voxel_raster` + `VsmCache`, непрозрачный greedy-meshed RT Proxy-BLAS).
- **2026-12-09 (Nanite Voxels — этап V1):** Реализован офлайн-вокселизатор [`ClusterVoxels`](../OpenGothic/common/graphics/mesh/clustervoxels.h) (3-осевая Beer-Lambert вокселизация с сохранением просвета на уровне кирпича, Toksvig-roughness, отсечение грубых треугольников листвы на пороге `V0` для точного перехода `errorCm = voxelSize0`, 4-уровневый DAG `V0..V3` с изоляцией коры и greedy-meshed непрозрачным RT Proxy-BLAS), кодек `ClusterFlagVoxel` / `PageFlagVoxels` в `ClusterPages`, формат `.clod` v5 (`VoxelVersion = 5`, `PagedFlagVoxels`) в `MeshClusterLod`, интеграция в `ClusterPagePool::decodeRootProxyGraph` и `content-convert cook-tree-clod --voxels`. Пройдены `gothic-cluster-voxels-test` (`185` кластеров, `1` Root Page, `V0 toneDiff = 0,078 %`, побитовый детерминизм, `0` дыр на root-only fallback), `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu`, `gothic-island-{content,program}-test`, `engine_layers.py --strict` и `debt.py check`.
- **2026-12-09 (Nanite Voxels — этап V2):** Реализован GPU-конвейер `VisBuffer-Voxel` (декодер [`cluster_voxel_decode.glsl`](../OpenGothic/shader/materials/cluster_voxel_decode.glsl), compute-растеризатор [`vis_voxel_raster.comp`](../OpenGothic/shader/materials/vis_voxel_raster.comp) для Vulkan 64-бит `atomicMax` и Apple Metal 32-бит 2-проходного пути с быстрым + кооперативным 64-поточным разбором `> 64 px²` и 12-шаговым 3D DDA по `uvec2 occMask`, маршрутизация `(cFlags & 8u)` в `visDrawIndirect[52..55]` / срез `7`, `VIS_ID_VOXEL_BIT = 0x40000000u` → корзина `VIS_RESOLVE_FOLIAGE`, zero-texture-fetch декодер с `TreePose`-ветром и `outMotion` в `vis_resolve.frag`, флаг отката `OPENGOTHIC_NANITE_VOXELS=0|1` / `[INTERNAL] naniteVoxels=1`). Пройдены `gothic-vis-voxel-gpu-test` на Apple M1 Pro Metal (`MS=1/0`, `--check-switch sw-off`, `--check-switch voxels-off`, `63/51/44` пров.: L0→V0..V3 переход, паритет зелёного канала `91 vs 92`, кооперативные большие кирпичи `2 926 px`, строгий порядок глубины воксель↔воксель и HW-стена↔воксель, скелетный ветер), `spirv-val --target-env vulkan1.2` (вкл. `vis_voxel_raster64.comp.sprv`), `gothic-mesh-impostor-test --gpu` (`84 179` пров.), `gothic-cluster-{voxels,lod}-test`, `gothic-island-{content,program}-test`, `engine_layers.py --strict` (`0` нарушений) и `debt.py check`.
- **2026-12-09 (Nanite Voxels — этап V3):** Реализованы тени `VSM-Voxel` + интеграция с `VsmCache` и гарантированно непрозрачный RT Proxy-BLAS: очередь `vsmVoxelClusters[]` / `vsmVoxelInd[]` в `ClusterPagePool`, перенос флага вокселей на бит 16 (`65536u`) без коллизии с `vsmCasterMask` (биты 12..13), маршрутизация в `cluster_bvh_eval.comp` и `cluster_page_cull.comp`, растер [`vsm_voxel_raster.{vert,mesh,frag}`](../OpenGothic/shader/virtual_shadow/vsm_voxel_raster.vert) (`MS=1` mesh-шейдер `4` WG/кластер и `MS=0` VS-откат, Sun ortho + Omni projective, `layout(depth_less)` с Early-Z, fast-path `<= 2,2` текселя и 12-шаговый 3D DDA), учёт динамических тайлов в [`vsm_page_prepare.comp`](../OpenGothic/shader/virtual_shadow/vsm_page_prepare.comp) и `renderer_vsm.cpp`, а также принудительный `Material::Solid` / `CM_Opaque` (`0` any-hit) для `pagedAsset->hasVoxels` в `RtScene::setSlot`. Пройдена полная 5-режимная матрица `gothic-vis-voxel-gpu-test` (`MS=1`, `MS=0`, `CLUSTER_BVH=0`, `sw-off`, `voxels-off`) на **обоих стендах** — **RTX 3080 Vulkan 64-бит** (`80/62/54` пров., `VsmCache` `521 → 0` дин. пар статики и `521 → 132` ветра, паритет `MS=1/0/BVH=0`) и **Apple M1 Pro Metal** (`80/62/54` пров., `169 → 1..5` статики и `169 → 47` ветра), `spirv-val` Vulkan 1.2, `gothic-mesh-impostor-test --gpu` (`84 179`), `gothic-cluster-{voxels,lod}-test`, `gothic-island-{content,program}-test`, `engine_layers.py --strict` (`0` нарушений) и `debt.py check`.
