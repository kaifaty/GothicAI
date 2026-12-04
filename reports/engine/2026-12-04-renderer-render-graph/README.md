# Разгрузка `Renderer`, пул временных вложений (`TransientPool`) и облегчённый `FrameGraph`

- **Дата:** 2026-12-04
- **Ветка:** `refactor/renderer-render-graph`
- **Цель:** закрыть горячий файл техдолга `OpenGothic/common/graphics/renderer.cpp` (2 512 строк при пороге 2 500), убрать дублирование ~18 однокадровых временных `Tempest::Attachment` через переиспользование по непересекающимся интервалам жизни (`TransientPool`) и ввести декларативный учёт проходов кадра (`FrameGraph`) без изменений `lib/Tempest` и без потери производительности.

## 1. Аудит текущего `Renderer`

Измерения на `origin/main` (2026-12-04):

- **Размер ключевых файлов:**
  - `OpenGothic/common/graphics/renderer.cpp`: **2 512 строк** (превышает порог открытия `hotspot` `2 500` строк в `scripts/debt.toml`, блокируя правки).
  - `OpenGothic/common/graphics/renderer_post.cpp`: **1 087 строк**.
  - `OpenGothic/common/graphics/renderer.h`: **721 строка**, около **100** ручных GPU-ресурсов (`Attachment`, `StorageImage`, `StorageBuffer`, `ZBuffer`).
- **Непересекающиеся однокадровые `Tempest::Attachment` (кандидаты на алиасинг):**
  1. **Полноэкранные `R11G11B10UF` (`14,75 МБ` в 1440p каждый):**
     - `sss.temp` — жив только внутри `drawSkinSss` (до `stashSceneAux`);
     - `sceneHaze` — жив только внутри `drawHaze` (после `drawReflections`);
     - `dof.output` (при `fullSz == internalSz`) — жив от `drawDof` до `drawMotionBlur`/`drawBloom`/`drawTonemapping`.
     *Без пула:* 3 отдельных вложения (`44,2 МБ`). *С пулом:* 1 общее вложение (`14,75 МБ`, экономия `29,5 МБ`).
  2. **Полноэкранные `RGBA16F` (`29,5 МБ` в 1440p каждый):**
     - `waterRefl.raw` — жив в `drawSurfaceReflections` и затем отдельно в `drawReflections`;
     - `hairOit.accum` — жив только внутри `drawHairOit` (после `drawReflections`, до `drawLightFog`);
     - `motionBlur.output` (при `fullSz == internalSz`) — жив от `drawMotionBlur` до `drawTonemapping`.
     *Без пула:* 3 отдельных вложения (`88,5 МБ`). *С пулом:* 1 общее вложение (`29,5 МБ`, экономия `59,0 МБ`).
  3. **Полноэкранные `RG16F` (`14,75 МБ` в 1440p каждый):**
     - `hairOit.tau` — жив только внутри `drawHairOit`;
     - `motionBlur.velocity` — жив только внутри `drawMotionBlur`.
     *Без пула:* 2 отдельных вложения (`29,5 МБ`). *С пулом:* 1 общее вложение (`14,75 МБ`, экономия `14,75 МБ`).
  4. **Половинные `RGBA16F` (`7,37 МБ` в 1440p каждый):**
     - `sky.cloudRaw` — жив только внутри `prepareClouds`;
     - внутри `drawDof`: `halfColor` (умирает после `Bokeh`), `farRaw`/`nearRaw` (умирают после `Fill`), `farFill`/`nearFill` (живы до `Composite`).
     *Без пула:* 6 вложений (`44,2 МБ`). *С пулом:* 4 вложения (`cloudRaw` → `halfColor` → `farFill`, экономия `14,75 МБ`).
  5. **Половинные `RG16F` внутри `drawDof` (`halfCoc`, `dilA`, `dilB`)** и **тайловые `motionBlur` (`tileMaxH`, `tileMax`, `neighborMax`)**, а также **четвертной `sky.volLight` (`RGBA16F`)**:
     - Все выделяются лениво (0 Б VRAM, когда фича выключена) и автоматически выгружаются обратно драйверу через `IdleEvictFrames = 120` неактивных кадров (например, после выхода из диалога с DoF).
  6. **Исключения (сознательно остаются постоянными полями `Renderer`):**
     - `sceneOpaque` / `sceneDepth` (`WorldView::setSceneImages` кэширует ссылки в `SceneGlobals` на весь кадр);
     - `taa.history[2]`, `waterRefl.history[2]`, `surfaceRefl.history[2]`, `sky.cloudHistory[2]`, `ssao.history[2]` (межкадровые истории);
     - `gbufDiffuse`, `gbufNormal`, `gbufOrm`, `gbufMotion`, `sceneLinear`, `zbuffer` (базовые вложения кадра).

## 2. Архитектура и ловушки

1. **Совместимость с Tempest (Vulkan, Metal, DX12) без правки `lib/Tempest`:**
   - Внутри одного командного буфера `Tempest::Encoder<CommandBuffer>` отслеживает layout каждого `Tempest::Attachment` и сам вставляет барьеры `ShaderRead → ColorAttachmentWrite` при повторном использовании того же `Attachment&` с `Tempest::Discard`.
   - `TransientPool` хранит слоты в `std::deque<Slot>` (стабильность ссылок и указателей при росте пула), выдаёт RAII-хендлы `ScopedAttachment` (невозможна утечка слота при раннем `return`) и в `endFrame()` проверяет `inUse == 0` и статистику алиасинга.
   - Выгрузка неиспользуемых слотов (`IdleEvictFrames = 120`) происходит безопасно через `Resources::recycle(...)`, заведомо позже `Resources::MaxFramesInFlight` (≤ 3 кадра).
2. **Облегчённый `FrameGraph` (`common/graphics/rendergraph.{h,cpp}`, чистый слой `platform`):**
   - Регистрирует выполняемые проходы кадра (`beginFrame` / `recordPass` / `endFrame`), отслеживает чтение/запись символических ресурсов и по флагу `OPENGOTHIC_RG_DUMP=1` печатает в лог разовую сводку графа проходов и точные цифры VRAM-алиасинга (`requestedBytes`, `poolBytes`, `savedBytes`, `reuses`).
   - Включает чистую CPU-модель `RenderGraph::PoolModel` для юнит-тестов без GPU (`gothic-taa-test::renderGraphMath`).
3. **Декомпозиция `renderer.cpp` (`2 512 → ~1 400` строк, ниже порога закрытия `debt.py` `< 2 000`):**
   - `common/graphics/renderer_settings.cpp` — `setupSettings`, `toggleVsm`, `togglePathtrace`, параметры разрешений/апскейла и `bench*`-переменные (~520 строк).
   - `common/graphics/renderer_reflections.cpp` — `drawGWater`, `drawSurfaceReflections`, `drawReflections`, `drawUnderwater`, `stashSceneAux`, `drawHaze` (~310 строк).
   - `common/graphics/renderer_lighting.cpp` — `drawShadowMap`, `drawShadowResolve`, `drawLights`, `prepareSSAO`, `prepareIrradiance`, `readGiStats` (~260 строк).

## 3. Критерии приёмки

1. Юнит-тесты `renderGraphMath()` в `gothic-taa-test`: алиасинг непересекающихся слотов, изоляция пересекающихся слотов и разных форматов/размеров, RAII-освобождение, выгрузка после `IdleEvictFrames`, подсчёт экономии байт и проверка зависимостей `FrameGraph`.
2. `renderer.cpp` опускается ниже `2 000` строк (`debt.py check` и `engine_layers.py check` зелёные, `engine-platform-link` и `engine-rpg-link` чисты).
3. Живой прогон на Mac Metal с `OPENGOTHIC_RG_DUMP=1` (полный ремастер-контент: диалог с DoF + MotionBlur + SSS + отражения + облака + свет в тумане + `haze`) подтверждает реальный алиасинг VRAM и нулевые визуальные регрессии.
4. `scripts/island.sh` на Ryzen (`passed: true`, 835/835, 900 кадров), `SCENARIO=load_rewind` на Mac и зелёный CI.

## 4. Результаты и замеры

- **Декомпозиция `Renderer` (чистый слой `platform`, проверено `engine_layers.py`, `engine-platform-link`, `engine-rpg-link`):**
  - `OpenGothic/common/graphics/renderer.cpp`: **2 512 → 1 460 строк** (−1 052 строки, −41,9 %, заметно ниже порога закрытия техдолга `2 000`).
  - `OpenGothic/common/graphics/renderer_settings.cpp`: **565 строк** (`setupSettings`, `toggleVsm`, `togglePathtrace`, параметры разрешений/апскейла и `bench*`).
  - `OpenGothic/common/graphics/renderer_reflections.cpp`: **329 строк** (`drawHaze`, `stashSceneAux`, `drawGWater`, `drawSurfaceReflections`, `drawReflections`, `drawUnderwater`).
  - `OpenGothic/common/graphics/renderer_lighting.cpp`: **256 строк** (`drawShadowMap`, `drawShadowResolve`, `drawLights`, `prepareSSAO`, `prepareIrradiance`, `readGiStats`).
  - `OpenGothic/common/graphics/rendergraph.{h,cpp}`: **224 + 214 строк** (`PoolModel`, `TransientPool`, RAII `ScopedAttachment`, `FrameGraph`).
- **Удалено 21 постоянное однокадровое `Tempest::Attachment`-поле `Renderer`:** `sceneHaze`, `waterRefl.{raw,mip[0..1]}`, `sky.{volLight,cloudRaw}`, `sss.temp`, `hairOit.{accum,tau}`, `dof.{halfColor,halfCoc,nearDilateA,nearDilateB,farRaw,nearRaw,farFill,nearFill,output}`, `motionBlur.{velocity,tileMaxH,tileMax,neighborMax,output}`.
- **Юнит-тесты:** `gothic-taa-test` (`13 481` проверка, включая `renderGraphMath`: алиасинг, изоляция пересекающихся слотов и форматов/размеров, `IdleEvictFrames = 120`, `reset`, граф проходов и `missingDependencyCount`) и `gothic-gpuparticles-test` (`167` проверок) — зелёные.
- **Живой замер на Mac Metal (`Apple M1 Pro`, `OPENGOTHIC_RG_DUMP=1`, `1280×720` Retina → `2560×1440` internal):**
  - Обычный кадр (`18` проходов, `missingDeps=0`): `12` временных запросов уложены в `8` GPU-слотов (`sameFrameAlias=4`), пул **`65,6 MiB`** вместо **`116,6 MiB`** — экономия **`51,0 MiB` (−43,7 %)**.
  - Полный кадр с DoF + MotionBlur (`19` проходов, `missingDeps=0`): `21` запрос уложен в `14` GPU-слотов (`sameFrameAlias=7`), пул **`97,2 MiB`** вместо **`176,3 MiB`** — экономия **`79,1 MiB` (−44,9 %)**.
  - Визуальная проверка снимков (помещение с DoF и открытый вид Хориниса): без артефактов барьеров, мигания и регрессий.
