# Этап 2: `ClothGpu` — GPU XPBD compute-солвер ткани для толпы NPC и окружения

Дата: 2026-12-02  
Архитектурная основа: [docs/physics-fx-architecture.md](../../../docs/physics-fx-architecture.md#1-массовая-ткань-везде-clothgpu--узкий-jolt-слой)

## 1. Цель

Добавить в слой `platform` единый GPU XPBD compute-солвер и рендерер ткани (`ClothGpu`), способный одновременно симулировать ткань окружения (флаги, знамёна, навесы, шторы) и плащи/полы одежды толпы NPC без readback и без нагрузки на CPU/Jolt:
- **0 байт VRAM и 0 мс GPU в покое** (ленивое выделение SSBO, 0 команд при отсутствии активных полотен);
- **1 workgroup = 1 полотно** (до `16 × 16 = 256` вершин в `shared memory`), один `cmd.dispatch(activeCloths, 1, 1)` решает до 512 полотен (~65k вершин) за кадр в бюджете `≤ 0,50 мс` GPU и `< 0,15 мс` CPU;
- **XPBD (4 подшага)** со structural, shear и bending ограничениями (red-black раскраска, без гонок), аэродинамикой по нормали (`WorldWind + FoliageFront` + вихревой флаттер) и аналитическими коллизиями (до 8 капсул скелета NPC / опор древка + пол `floorY`);
- **полная интеграция с рендером:** G-буфер с 4 вариантами (`MATERIAL_MAPS` × `HISTORY_OWNER`), точные векторы движения (`prevFramePos` → `gbufMotion`) для TAA/TAAU и Motion Blur, динамические каскадные тени (`drawShadow`), двустороннее PBR-затенение с микро-переплетением ткани и заготовка под стихии (`frostStiffness`, `burnMask`) для Этапа 3;
- **бесшовное затухание вдали** (55–75 м) от XPBD к лёгкой аналитической волне без видимого щелчка LOD;
- **идентичное исполнение на Vulkan (RTX) и Apple Metal (M1 Pro)** без bindless-расширений и без VBO/IBO (vertex-pulling по образцу `HairRenderer`).

## 2. Эталоны с числами и ловушки

### Отраслевые ориентиры (Unreal Chaos Cloth GPU, Havok Cloth, Frostbite XPBD Cloth, Macklin et al. 2016)
- **Сетка полотна:** 80–256 вершин на элемент (плащ NPC `9 × 12 = 108` вершин / 176 треугольников; знамя `10 × 14 = 140` вершин; тент/навес `12 × 10 = 120` вершин). Помещается целиком в 9 КБ threadgroup/shared memory (`256 × (vec4 pos + vec4 prev + float invMass)`), что позволяет держать высокую occupancy на Apple M1 Pro (32 КБ TG mem) и RTX 3080/3090.
- **Стабильность XPBD:** при 4 подшагах (`subDt ≤ 8,33 мс`) и red-black Gauss-Seidel (structural `compliance ≈ 1e-6`, shear `2e-5`, bending `0,002–0,04` в зависимости от типа ткани — сукно/шерсть/шёлк/обледеневшая ткань) растяжение под гравитацией `-980 см/с²` остаётся `< 1,5%`, а резкий разворот NPC не взрывает сетку.
- **Аэродинамика ткани:** в отличие от точечных частиц, полотно получает основной импульс по **нормали к поверхности**: `F_aero = ρ · dot(v_air - v, n) · n + c_drag · (v_air - v)`. При ветре 2,2–5,65 м/с (`WorldWind + FoliageFront`) плюс слабый поперечный флаттер (`8–14 Гц`) возникают живые бегущие складки от древка/плеч к свободному краю.
- **Капсулы персонажа:** 6–8 аналитических капсул по `BoneRole` (`Chest`, `Pelvis`, `LeftThigh`, `RightThigh`, `LeftCalf`, `RightCalf`, `LeftUpperArm`, `RightUpperArm`) с запасом радиуса `1,5–2,5 см` гарантируют отсутствие протыкания спины и ног при беге и поворотах без дорогих triangle-mesh коллизий.

### Известные ловушки и наши решения
1. **Взрыв ткани при телепорте, спавне или загрузке кадра:** при мгновенном переносе NPC на 5+ м старые `prevPos` дают огромную скорость.  
   *Решение:* CPU-сторона отслеживает смещение якоря между кадрами; при `|Δpos| > 150 см` или первом кадре выставляет `FlagReset`, и шейдер инициализирует все вершины в точную мировую позу покоя (`curr = prev = prevFrame = restWorld`).
2. **Гостинг и смазывание краёв плащей/флагов под TAAU и Motion Blur:** без `gbufMotion` TAA воспринимает колеблющийся край как статику.  
   *Решение:* `cloth_gpu_sim.comp` сохраняет `prevFramePos` перед подшагами, а `cloth_gpu.vert` / `cloth_gpu.frag` пишут точный `outMotion` той же формулой `reprojectClip + viewProjectPrev`, что и `hair_strand.vert` / `grass.vert`.
3. **Разные наборы G-буфера (`doMaterialMaps` и `HISTORY_OWNER`):** на острове (`scripts/island.sh`) и без PBR-карт `gbufOrm` отсутствует, а при `hizHistory` добавляется `outHistoryOwner`.  
   *Решение:* 4 варианта фрагментного шейдера `cloth_gpu.frag` (`MATERIAL_MAPS` × `HISTORY_OWNER`), как в `main.frag`, плюс пустой `cloth_gpu_shadow.frag` для теней.
4. **Проблема «слипшейся доски» на двусторонних треугольниках:** на обратной стороне полотна нормаль должна переворачиваться, иначе одна сторона ткани чёрная.  
   *Решение:* `RenderState::CullMode::NoCull`, гладкие нормали из креста соседей сетки в `cloth_gpu.vert`, и разворот нормали к камере (`dot(n, vDir) < 0.0 -> n = -n`) в `cloth_gpu.frag` (инвариантно к Vulkan/Metal Y-flip и зеркальным якорям).
5. **Гонки записи при ограничениях в `shared memory`:** параллельное решение соседних рёбер портит позиции.  
   *Решение:* строгая двухцветная (red-black) раскраска по чётности индекса строки/столбца с `barrier()` между цветами (8 барьеров × 4 подшага в shared memory — доли микросекунды!).

## 3. Способ реализации в движке

- **Новые файлы слоя `platform`:**
  - `OpenGothic/common/graphics/clothgpu.h` — типы (`Preset`: `HeroCape`, `Banner`, `Flag`, `Awning`, `Curtain`; `Desc`, `Capsule`, `Stats`), выключатель `[INTERNAL] clothGpu=1` / `OPENGOTHIC_CLOTH_GPU=0|1` / стенд `clothgpu`, чистые CPU-зеркала сетки/затухания/интеграции и капсул (для контракта).
  - `OpenGothic/common/graphics/clothgpu.cpp` — менеджер пула (`MaxCloths = 512`, `MaxVerts = 65536`), `Shaders::compileClothGpuShaders(historySupported)`, `simulate(cmd, fId)`, `drawGBuffer(cmd, fId, historyOwner)`, `drawShadow(cmd, fId, layer)`.
  - Шейдеры в `OpenGothic/shader/cloth/`:
    - `cloth_gpu_common.glsl` (структуры, пресеты жёсткости, проекция капсул);
    - `cloth_gpu_sim.comp` (1 workgroup = 1 полотно, `local_size_x = 128`, `shared memory` 256 вершин, 4 подшага XPBD red-black, аэродинамика `WorldWind + FoliageFront`, 8 капсул + `floorY`, плавный distance fade 55–75 м);
    - `cloth_gpu.vert` (vertex-pulling из SSBO, гладкие нормали из соседей сетки, `outPrevStatic`/`outPrevDelta`);
    - `cloth_gpu.frag` (4 варианта: `MATERIAL_MAPS` × `HISTORY_OWNER`, двусторонняя нормаль, микро-переплетение ткани, декоративная кайма, sheen, `outMotion`);
    - `cloth_gpu_shadow.vert`, `cloth_gpu_shadow.frag` (динамические тени ткани в каскадах солнца).
- **Минимальные точки подключения:**
  - `Shaders` (`shaders.h`, `shaders.cpp`): пайплайны `clothGpuSim`, `clothGpuDraw[4]`, `clothGpuShadow`.
  - `WorldView` (`worldview.h`, `worldview.cpp`): владение `std::unique_ptr<ClothGpu>`, проброс `simulateClothGpu`, `drawGBuffer`, `drawShadow`.
  - `Renderer` (`renderer.cpp`, `settings.cpp`): дефолт `[INTERNAL] clothGpu=1`, вызов `wview.simulateClothGpu(cmd, fId)` рядом с `simulateHair(cmd, fId)` (до `GBuffer` и теней).
  - Стенд `clothgpu` в `OpenGothic/common/testbench_clothgpu.cpp`:
    - `clothgpu on|off|default|clear|stats`
    - `clothgpu hero [cape|silk|heavy]` — живой физический плащ на спине героя с привязкой к плечам и 8 капсулами скелета (`BoneRole`), обновляется каждый тик!
    - `clothgpu banner <banner|flag|awning|curtain> [fwdCm upCm rightCm]` — знамя/флаг/навес/штора окружения;
    - `clothgpu crowd <count>` — живые плащи на ближайших NPC + добор полотнами в поле зрения (для стресс-теста 150–200 полотен в кадре!).

## 4. Критерии приёмки

1. **Сборка и слои:** 0 ошибок `Gothic2Notr`, `gothic-clothgpu-test`, `engine-platform-link`, `engine-rpg-link`, 0 новых нарушений `scripts/engine_layers.py`, пройден `scripts/debt.py check`.
2. **Юнит-контракт (`gothic-clothgpu-test`):** размеры/выравнивание GPU-структур (`static_assert`), генерация сетки и пинов для всех 5 пресетов, бесшовное затухание `fadeWeight(distM)` (0..55..75 м), защита телепорта, капсульная проекция, классификатор и приоритет выключателей.
3. **Визуальная приёмка в `newworld.zen` (2560×1440 TAAU, Mac Metal):**
   - A/B-кадры (`clothGpu=0` vs `1`): плащ на герое, знамёна/флаг/навес в Хоринисе с живыми тенями на мостовой;
   - **клип бега героя в плаще** (пачка кадров под TAAU): плащ развевается за спиной, мягко огибает плечи/бёдра без протыкания тела, без гостинга и с живой тенью на земле;
   - **стресс-тест толпы (150+ полотен в кадре, ~18 000 вершин / 30 000 треугольников):** стабильный FPS, `sim_us` CPU `< 0,15 мс`, 0 артефактов.
4. **Обязательные проверки PR:** `scripts/island.sh` на Ryzen (`passed: true`, `forbidden_paths: []`), e2e `SCENARIO=load_rewind`, `pytest` по плану `check.py` и зелёный CI `tests`.

---

## 5. Результаты проверки (Mac Metal, `NEWWORLD.ZEN`, площадь рынка `NW_CITY_MERCHANT_TRADE_04`)

Полные кадры и логи прогона лежат вне git в `.bench-out/cloth-gpu-check/run2`.

### Метрики (`clothgpu_stats` + контракты)

| Сценарий | `enabled` | `initialized` | Полотен | Вершин | Треугольников | CPU `sim_us` | VRAM |
|---|---|---|---|---|---|---|---|
| Выкл / простой (`clothgpu off`) | `false` | `false` | `0` | `0` | `0` | `0 мкс` | `0 Б` |
| Герой + знамя + флаг + навес | `true` | `true` | `4` | `504` | `832` | `4–7 мкс` | `3,0 МиБ` |
| **Стресс толпы (`clothgpu crowd 160`)** | `true` | `true` | **`160`** | **`21 024`** | **`34 816`** | **`10 мкс`** | **`3,0 МиБ`** |
| После очистки (`clothgpu clear`) | `true` | `true` | `0` | `0` | `0` | `0 мкс` | `3,0 МиБ` |

- `gothic-clothgpu-test`: **105 passed, 0 failed** (размеры GPU-структур 32 / 432 Б, генерация сеток, все 3 режима пинов, кривая затухания 55–75 м, защита от телепорта 150 см, аналитическая проекция на капсулу, пресеты и приоритет переключателей).
- `engine-platform-link` (25 объектов) и `engine-rpg-link` (26 объектов): чисто, 0 нарушений слоёв (`scripts/engine_layers.py check`), 0 роста техдолга (`scripts/debt.py check`), 40/40 выбранных `pytest`-контрактов.

### Визуальная проверка A/B, бег с плащом, обледенение и 160 полотен

| База (`clothgpu off`, 0 VRAM) | Вкл (`hero cape` + `banner` + `flag` + `awning`) |
|---|---|
| ![База OFF](cloth_off.jpg) | ![Сцена ON](cloth_on_scene.jpg) |

- **Клип бега героя (16 кадров, `hero_cape_run`)** — плащ плавно развевается за бегущим героем, 8 аналитических капсул костей удерживают полотно от проникновения в торс/ноги, анимированная тень плаща и флага падает на брусчатку, под TAAU нет гостинга и двоения:

![Клип бега героя с плащом](hero_cape_run_sheet.jpg)

| Готовность к Этапу 3: обледенение (`clothgpu frost 0.85`) | Стресс-тест толпы: 160 GPU XPBD-полотен (`sim_us = 10 мкс`) |
|---|---|
| ![Обледеневший плащ](cloth_frosted.jpg) | ![160 тканей на площади](cloth_crowd_160.jpg) |

