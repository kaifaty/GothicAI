# Этап 1: `GpuParticles` — compute-пул частиц и микро-осколков

Дата: 2026-12-02  
Архитектурная основа: [docs/physics-fx-architecture.md](../../../docs/physics-fx-architecture.md#2-гибридные-частицы-pfxobjects-cpu--gpuparticles-compute)

## 1. Цель

Добавить в слой `platform` высокопроизводительный GPU compute-пул массовых визуальных частиц и микро-осколков (`GpuParticles`), работающий рядом с CPU `PfxObjects` без readback:
- ёмкость до **65 536** одновременных частиц (~4 МБ VRAM для основного пула);
- **0 мс** CPU/GPU в покое, целевой бюджет при активной сцене — `≤ 0,05 мс` CPU и `≤ 0,45 мс` GPU (1440p);
- единая физика ветра (`WorldWind + FoliageFront`), 6-волновой дивергентно-свободный curl-noise (зеркало `PfxMotion::curl`) и **экранные столкновения с глубиной и нормалями G-буфера** (`zbuffer` + `gbufNormal`);
- одинаковая работа на **Vulkan (RTX)** и **Apple Metal (M1 Pro)** через `Tempest::Encoder::dispatchIndirect` / `drawIndirect`;
- чистая интеграция с **TAA/TAAU** (`taa.reactive` + минимальный экранный размер с сохранением энергии) и **туманом своей глубины** (`fogLut`);
- реальное подключение в игре уже на этапе 1: искры/угольки от активного огня (`PfxObjects`) и микро-щепки/крошка при разрушении объектов (`DynamicWorld::emitBreakNoise` → `World::emitPhysicsNoise`), а также готовый API для будущих `ElementalField` и `ClothGpu`.

## 2. Эталоны с числами и ловушки

### Отраслевые ориентиры (Unreal Niagara GPU, Frostbite GPU Particles, AMD GPU Particles)
- **Память:** 64 байта на частицу (`4 × vec4`: `posLife`, `velMaxLife`, `color`, `meta`). При `Capacity = 65 536` основной пул занимает `4,0 МБ`, вспомогательные списки (`deadList`, `aliveA`, `aliveB`, `drawAdd`, `drawAlpha`) — `5 × 256 КБ = 1,25 МБ`, итого `~5,3 МБ` device-local VRAM.
- **Профили частиц (единицы движка — см и с):**
  - `Sparks` (искры): скорость `180–520 см/с`, гравитация `-680 см/с²`, drag `1,4 /с`, жизнь `0,45–1,35 с`, размер `0,8–1,8 см` с вытягиванием по скорости (`stretch`), отскок `restitution = 0,48`, трение `0,28`, HDR emissive (`Additive`).
  - `Embers` (угольки/пепел): скорость `35–130 см/с`, плавучая тяга `+45 см/с²`, drag `2,2 /с`, сильный подхват `WorldWind` и curl-noise, жизнь `1,6–4,0 с`, размер `1,0–2,6 см`, `Additive`.
  - `Snow` / `FrostDust` (снег и ледяная пыль): скорость `25–110 см/с`, гравитация `-55 см/с²`, drag `2,6 /с`, высокий curl-noise и ветер, жизнь `2,2–5,5 с`, размер `1,6–4,0 см`, мягкое затухание при касании поверхности, `Alpha` (освещён солнцем/небом).
  - `Steam` / `Smoke` (пар/дым): скорость `25–90 см/с`, тяга `+55 см/с²`, drag `1,8 /с`, рост размера ×2,6 за жизнь, soft-particle depth fade по `sceneDepth`, `Alpha`.
  - `Debris` (щепки дерева / крошка камня и льда): скорость `160–460 см/с`, гравитация `-980 см/с²`, drag `0,45 /с`, вращение `±14 рад/с`, отскок `restitution = 0,34`, трение `0,55`, размер `2,5–6,5 см`, `Alpha` (освещён солнцем/небом).

### Известные ловушки и наши решения
1. **«Воздушные стены» в depth-buffer collisions:** наивное сравнение `z_part > z_scene` останавливает частицы за колоннами и передними персонажами.  
   *Решение:* сравниваем линейную глубину (`linearDepth(d, scene.clipInfo)`) в тонком контактном слое `0 < (partDepth - sceneDepth) < thickness` (`thickness = clamp(speed*dt + radius + 12 см, 16 см, 55 см)`) и требуем сближения с поверхностью `dot(vel, normal) < 0` (где `normal = normalFetch(gbufNormal, px)`).
2. **Гонки и уход `deadCount` в минус при параллельном спавне:** при `atomicAdd(deadCount, -1)` в `emit.comp` во время переполнения счётчик временно становится отрицательным.  
   *Решение:* отдельный 1-поточный проход `gpu_particles_prepare.comp` вычисляет детерминированную квоту `granted = min(totalRequested, deadCount)`, декрементирует `deadCount -= granted`, фиксирует `deadBase = deadCount` и `aliveBase = aliveCountIn`, и только после этого `emit.comp` читает `deadList[deadBase + g]` без единой гонки.
3. **Depth-attachment hazard в `Translucent` pass (Vulkan + Metal):** в `Renderer` проход `Translucent` держит `zbuffer` как depth attachment (`Preserve, Preserve`), поэтому читать `zbuffer` как sampler внутри `Translucent` нельзя.  
   *Решение:* compute-симуляция выполняется **до** `Translucent` (на `cmd.setFramebuffer({})`), где `zbuffer` и `gbufNormal` свободны для чтения; мягкие частицы в `gpu_particles.frag` читают `sceneDepth` из `stashSceneAux`.
4. **Мерцание и гостинг под TAA/TAAU:** мелкие яркие искры без ограничения минимального размера пропадают в субпикселях, а без `taa.reactive` тянут тёмные следы.  
   *Решение:* зажим экранного размера `≥ 1,35 px` с сохранением энергии (как `minPixels` в `pfx.vert`) и запись `outReactive` в `location = 1` (`taa.reactive`) с той же формулой `EmissiveSunRatio`/`reactiveLrefInv`, что и в `main.frag`.
5. **Кроссплатформенность Vulkan/Metal:** никаких bindless массивов и нестандартных расширений; строгое выравнивание SSBO (`std430`, 16-байтные `vec4`/`uvec4`), 6 вершин на инстанс из `gl_VertexIndex` (без VBO/IBO).

## 3. Способ реализации в движке

- **Новые файлы слоя `platform`:**
  - `OpenGothic/common/graphics/pfx/gpuparticles.h` — публичные типы (`Kind`, `SpawnParams`, `Stats`), выключатели `[INTERNAL] gpuParticles=0|1` / `OPENGOTHIC_GPU_PARTICLES=0|1`, CPU-зеркало упаковки команд и детерминированной квоты спавна (для юнит-контракта).
  - `OpenGothic/common/graphics/pfx/gpuparticles.cpp` — менеджер SSBO-пула, кольцевой буфер spawn-команд, `Shaders::compileGpuParticlesShaders()`, `simulate(...)` (5 компактных compute-шагов с `dispatchIndirect`) и `drawTranslucent(...)` (2 `drawIndirect`: Additive и Alpha).
  - Шейдеры в `OpenGothic/shader/particles/`:
    - `gpu_particles_common.glsl` (структуры, curl-noise, профили, хеши);
    - `gpu_particles_init.comp` (первичная инициализация `deadList`);
    - `gpu_particles_prepare.comp` (квота спавна + `dispatchIndirect`);
    - `gpu_particles_emit.comp` (генерация частиц из `SpawnCmd` на GPU);
    - `gpu_particles_sim.comp` (интеграция `WorldWind + FoliageFront` + curl + drag + depth/normal collisions + frustum culling + разделение на `drawListAdd`/`drawListAlpha`);
    - `gpu_particles_finalize.comp` (обновление `aliveCountIn` и обеих `DrawIndirectCommand`);
    - `gpu_particles.vert` / `gpu_particles.frag` (billboard / velocity-stretch / вращающиеся осколки / soft-particle / fog / `outReactive`).
- **Минимальные точки подключения:**
  - `Shaders` (`shaders.h`, `shaders.cpp`): поля пайплайнов + вызов `compileGpuParticlesShaders()`.
  - `WorldView` (`worldview.h`, `worldview.cpp`): владение `std::unique_ptr<GpuParticles>`, проброс `prepareGpuParticles`, `simulateGpuParticles`, `drawTranslucent`.
  - `Renderer` (`renderer.cpp`, `settings.cpp`): настройка `[INTERNAL] gpuParticles=1`, вызов `wview.simulateGpuParticles(cmd, fId, zbuffer, gbufNormal)` перед `Translucent`.
  - Живые источники в игре:
    - `PfxBucket` / `PfxObjects`: аккуратный поток искр/угольков от активных огненных эмиттеров в радиусе 35 м от камеры;
    - `World::emitPhysicsNoise`: выброс микро-щепок/каменной крошки при разрушении объектов (`break`).
  - Команда стенда `gpupfx` в `OpenGothic/common/testbench_gpupfx.cpp` (`on|off|default|clear|burst|emitter|stats`).

## 4. Критерии приёмки

1. **Сборка и слои:** 0 ошибок сборки `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, 0 новых нарушений в `scripts/engine_layers.py`, пройден `scripts/debt.py check`.
2. **Юнит-контракт (`gothic-gpuparticles-test`):** проверка размеров/выравнивания GPU-структур (`static_assert`), выключателей `ini`/`env`/стенда, детерминированного планировщика квот спавна (включая переполнение и сброс), классификатора огненных эмиттеров и профилей разрушения (`WOOD`/`STONE`/лёд).
3. **Визуальная приёмка в `newworld.zen` (2560×1440 TAAU):**
   - A/B-кадры (`gpuParticles=0` vs `1`): искры и угольки у огня/костра, все 5 профилей (`Sparks`, `Embers`, `Snow`, `Steam`, `Debris`), отскок искр и щепок от реального пола и стен;
   - **клип движения** (пачка кадров под TAAU): плавный полёт по ветру и curl-noise, видимый отскок от земли/стен, отсутствие гостинга и субпиксельного мерцания;
   - **стресс-тест 65 536 частиц** (`gpupfx burst` / `emitter`): стабильный FPS, `alive <= 65536`, 0 артефактов и 0 ошибок GPU/валидации.
4. **Обязательные проверки PR:** `scripts/island.sh` на Ryzen (`passed: true`, `forbidden_paths: []`), e2e `SCENARIO=load_rewind`, `pytest` по плану `check.py` и зелёный CI `tests`.

## 5. Результаты проверки

### Сборка, слои и контракты
- `Gothic2Notr`, `gothic-gpuparticles-test`, `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`) и все 7 новых SPIR-V шейдеров собрались без ошибок.
- `gothic-gpuparticles-test`: **142 проверки пройдены** (размеры/выравнивание структур, квоты переполнения `planQuota`, упаковка всех 7 пресетов, классификатор огня `isFireEmitterName`, маппинг обломков `debrisKindForSurface`, приоритет выключателей).
- `scripts/engine_layers.py check --base origin/main`: **0 новых нарушений, 0 новых чужих определений**.
- `scripts/debt.py check --base origin/main`: пройден (горячие файлы и большие разделы не выросли).
- `pytest` по плану `check.py` (`test_engine_layer_guard.py`, `test_engine_layers.py`, `test_engine_link_census.py`): **36 passed**.

### Визуальная проверка и числа (`newworld.zen`, Apple M1 Pro Metal, TAAU)
Полные кадры и клипы (`night_sparks_bounce.mp4` 54 кадра, `day_debris_bounce.mp4` 45 кадров): `.bench-out/gpu-particles-check/run2/` (вне git).

- **Память пула:** `5 505 120` байт (`5,25 МБ` device-local VRAM для `Capacity = 65 536`).
- **Время CPU-кодирования compute-шагов (`sim_us`):** `9–12 мкс` (`0,009–0,012 мс` даже при 65 536 частицах); при `gpuParticles=0` или простое compute/draw не диспатчатся.
- **Ночной Хоринис (искры + угольки + отскок от брусчатки и навеса + автоматические искры у фонаря):** ![Night sparks A/B](night_sparks_ab.jpg)
- **Дневной Хоринис (все 5 профилей одновременно: искры, щепки дерева, ледяные осколки, снег, мягкий пар):** ![Day showcase A/B](day_showcase_ab.jpg)
- **Динамика движения (16 кадров: ветер, curl-noise, мягкий пар, разлёт и отскок от мостовой без гостинга под TAAU):** ![Debris motion sheet](debris_motion_sheet.jpg)
- **Стресс-тест 65 536 частиц одновременно (`Sparks 32k + Snow 16k + DebrisIce 16k`, столкновения со стенами переулка):** ![65k stress test](stress_65k.jpg)

