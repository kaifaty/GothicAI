# Архитектура физики, ткани, частиц и стихий (CPU + GPU)

Статус: целевая архитектура зафиксирована 2026-12-02; **все 4 этапа реализованы** (`GpuParticles`, `ClothGpu`, `ElementalField + EnvField`, стихийная разрушаемость + ледяные мосты Jolt + заклинания/сейвы/`ai_bridge`). [План и журнал](#план-и-журнал).

## Как работает сейчас

Фундамент в движке собран на единой шине `ElementalField → EnvField` без readback:

- **Ветер:** аналитический [`WorldWind::sample`](../OpenGothic/common/physics/worldwind.h) и бегущий фронт порыва [`FoliageFront`](../OpenGothic/common/graphics/foliagefront.h) передаются на GPU в глобальный UBO сцены. Трава (`GrassField`, [`grass.vert`](../OpenGothic/shader/grass/grass.vert)), живая листва/деревья (`BK_FOLIAGE`), волосы ([`hair_sim.comp`](../OpenGothic/shader/hair/hair_sim.comp)), массовые частицы (`GpuParticles`), массовая ткань (`ClothGpu`) и распространение огня (`ElementalField`) используют единый ветер.
- **Стихии (Этапы 3–4.5 завершены):** разреженная CPU-сетка [`ElementalField`](../OpenGothic/common/physics/elementalfield.h) (`1,0 м`, `0 мкс` в покое; огонь по `WorldWind`, плавление льда → вода + пар, тушение водой, 2,4× заморозка мокрого, сейв `worlds/<WORLD>/elemental-field`, кластеризация до 8 мерцающих источников света `collectFireLights`) обновляет GPU-клипмап [`EnvField`](../OpenGothic/common/graphics/envfield.h) (`128×128 RGBA8`, `0 Б` / `192 КиБ`), пул динамических огней `LightGroup` (освещают мир, дым и объёмный туман) и 5 визуальных подсистем без readback (`wet_surface.frag`, `grass.*`, `mainWater`/`L_EnvField=26`, `ClothGpu`, `GpuParticles`). В физике [`dynamicworld_elemental.cpp`](../OpenGothic/common/physics/dynamicworld_elemental.cpp) создаёт временные Jolt-плиты льда над водой (`C_Object`, до 256 плит, верх `waterY + 2 см`, трение `0,08`, сброс `CacheLand::epoch`) и ведёт стихийное разрушение `FractureMesh` v3. В RPG [`world_elemental.cpp`](../OpenGothic/common/world/world_elemental.cpp) связывает заклинания (`Effect::onCollide`), выброс GPU-осколков `DebrisIce`/`Embers`, встроенные статусы `elemental.burn`/`elemental.chill`/`elemental.wet` в `StatusEffectSystem`, сохранения и восприятие `ai_bridge` (`NpcObserver` v36). Выключатели: `[INTERNAL] elementalField=0|1`, `OPENGOTHIC_ELEMENTAL_FIELD=0|1`, стенд `elemental`. Проверка: `gothic-elemental-test` (93), [этап 3](../reports/render-features/2026-12-02-elemental-env-field/README.md), [этап 4](../reports/physics/2026-12-03-stage4-elemental-destruction/README.md), [свет и статусы](../reports/physics/2026-12-03-elemental-lights-statuses/README.md).
- **Ткань (гибрид, Этап 2 + авто-привязка в мире завершены):** [`ClothGpu`](../OpenGothic/common/graphics/clothgpu.h) на GPU (до 512 полотен / 65 536 вершин, 3,0 МиБ VRAM, 0 Б / 0 мс в покое, 1 workgroup = 1 полотно в shared memory, 4 подшага XPBD на Vulkan и Metal, `WorldWind + FoliageFront`, до 8 капсул скелета/опор, vertex-pulling в G-буфер и тени солнца, точные `prevFramePos`, плавный переход 55–75 м, живой отклик на `EnvField`) автоматически крепит плащи к 9 фракционным профилям доспехов и роб NPC и героя в радиусе 75 м ([`clothgpu_armor.h`](../OpenGothic/common/graphics/clothgpu_armor.h), [`world_clothgpu.cpp`](../OpenGothic/common/world/world_clothgpu.cpp)); узкий Jolt-слой [`Cloth`](../OpenGothic/common/physics/cloth.h) (40 м) остаётся для флагов/парусов мира (`data/cloth-world.csv`). Выключатели: `[INTERNAL] clothGpu=0|1`, `OPENGOTHIC_CLOTH_GPU=0|1`, стенд `clothgpu`, `[GAME] cloth=0`. Проверка: `gothic-clothgpu-test` (147), [отчёт этапа 2](../reports/render-features/2026-12-02-cloth-gpu/README.md), [живые плащи](../reports/render-features/2026-12-03-clothgpu-live-world/README.md).
- **Частицы (гибрид, Этап 1 завершён):** [`PfxObjects`](../OpenGothic/common/graphics/pfx/pfxobjects.h) на CPU обслуживает `particles.d`, `shelter`, `land` и `light`; рядом работает [`GpuParticles`](../OpenGothic/common/graphics/pfx/gpuparticles.h) (65 536 частиц, 5,25 МБ VRAM, 0 мс в покое, `dispatchIndirect` + `drawIndirect` на Vulkan и Metal, `WorldWind + FoliageFront`, curl-noise, тепловая конвекция `EnvField`, depth-коллизии, `taa.reactive`, искры огня, пар/снег стихий и микро-щепки/ледяные осколки разрушений). Выключатель: `[INTERNAL] gpuParticles=0|1`, `OPENGOTHIC_GPU_PARTICLES=0|1`, стенд `gpupfx`. Проверка: `gothic-gpuparticles-test`, [отчёт](../reports/render-features/2026-12-02-gpu-particles/README.md).
- **Разрушаемость:** [`FractureMesh`](../OpenGothic/common/physics/fracture.h) v3 (до 64 кусков и связи `Bond`, прогорание горючих пропов огнём до самопроизвольного распада и охрупчивание замороженных пропов до `2,2×` урона / `1,8×` радиуса разрыва) + составные Jolt-тела обломков ([`dynamicworld_fragments.cpp`](../OpenGothic/common/physics/dynamicworld_fragments.cpp)), `C_Fragment` / `C_FragmentSmall`, выброс микро-щепок/углей/ледяных осколков в `GpuParticles` и сохранение в сейвах. Выключатели: `[GAME] destruction=0`, `OPENGOTHIC_FRACTURE_BONDS`.
- **Локальные поля и рендер-отклик:** клипмап берега [`WaterShore`](../OpenGothic/common/graphics/watershore.h) (`128×128 RG32F`), намокание [`Wetness`](../OpenGothic/common/graphics/wetness.h), проекционные PBR-декали [`WorldDecals`](../OpenGothic/common/graphics/worlddecals.h), объёмный свет [`VolumetricLights`](../OpenGothic/common/graphics/volumetriclights.h), проход теплового марева `drawHaze` и биомная GPU-трава с приминанием ([`grassauto.h`](../OpenGothic/common/graphics/grass/grassauto.h)).
- **Ограничения:** `ai_bridge` использует существующий протокол v68 (`npc_event noise` v36 и `traces` v37/v40) без бронирования нового номера; сводный профильный замер 1440p всех подсистем вместе на RTX 3080 (Ryzen `quiet`) выполняется отдельно при необходимости.

Подробные списки модулей и проверок текущих систем: [физика](physics.md#как-работает-сейчас), [карта физики](map/engine-physics.md), [карта рендера](map/engine-render.md).

---

## Целевая архитектура

Цель — современная интерактивная физика (массовая ткань в окружении и на толпе NPC, разрушаемость, механики огня, льда и воды) и плотная графика **в рамках бюджета цели проекта: миллион индивидуальных NPC при 120 FPS (8,33 мс на кадр)** и требования **невидимости оптимизаций для игрока**.

### Базовый принцип: «Шина полей + Zero Readback»

1. **CPU владеет правдой мира и геймплейной топологией:** активные очаги стихий, граф разрушаемости и крупные физические тела Jolt, контакты персонажей, восприятие ИИ-NPC, детерминизм headless-симуляции и сохранения.
2. **GPU владеет плотностью и вторичным движением:** ткань толпы и окружения, десятки и сотни тысяч частиц/микро-осколков, миллионы травинок, деформация материалов, воды и света.
3. **Строго однонаправленный поток `CPU → GPU` в горячем кадре.** Никакого CPU-readback из compute-шейдеров: обратное чтение срывает конвейер кадра, ломает паритет headless-раннера и не видно Jolt/ИИ.

```mermaid
flowchart TD
  subgraph CPU["CPU — правда мира, физика, ИИ, сейвы"]
    EF["ElementalField (разреженные активные очаги огня/льда/влаги)"]
    JOLT["Jolt Physics (жёсткие тела, FractureMesh v3, ледяная корка, редкая геймплейная ткань)"]
    PFX_CPU["PfxObjects (particles.d, raycast land, свет, геймплейные снаряды)"]
    AI["RPG и ai_bridge (урон, статусы NPC, восприятие пожара/льда, сейвы)"]
    EF <--> JOLT
    EF --> AI
    JOLT --> AI
    PFX_CPU --> EF
  end

  subgraph BUS["Мост CPU -> GPU (1 раз/кадр, Zero Readback)"]
    ENV["EnvField (clipmap 128x128..256x256: температура, гарь/иней, импульс ветра)"]
    SSBO["Буферы кадра (WorldWind + FoliageFront, капсулы ближних NPC, spawn-команды)"]
  end

  subgraph GPU["GPU — плотность и визуальный отклик (Vulkan + Metal)"]
    CLOTH["ClothGpu (XPBD compute: плащи/робы толпы + флаги/навесы)"]
    PART["GpuParticles (compute-пул 65k-262k: искры, пепел, снег, пар, микро-осколки)"]
    WORLD["GrassField + WaterShore + Landscape + Wetness + WorldDecals"]
    LIGHT["LightGroup + VolumetricLights + drawHaze"]
  end

  EF --> ENV
  JOLT --> SSBO
  PFX_CPU --> SSBO
  ENV --> CLOTH
  ENV --> PART
  ENV --> WORLD
  ENV --> LIGHT
  SSBO --> CLOTH
  SSBO --> PART
```

---

### 1. Массовая ткань везде (`ClothGpu` + узкий Jolt-слой)

Ткань планируется широко: флаги, знамёна, навесы, шторы и верёвки в окружении, а также плащи, полы роб и ленты на толпе NPC.

- **Единый GPU XPBD Compute-солвер (`cloth_sim.comp`)** по проверенному в движке образцу [`hair_sim.comp`](../OpenGothic/shader/hair/hair_sim.comp) (одинаковое исполнение на Vulkan и Apple Metal):
  - **1 workgroup = 1 полотно/плащ** (64–256 вершин в `shared memory`, XPBD + подшаги, без глобальной синхронизации между полотнами).
  - **Векторы движения:** в SSBO хранятся `currPos` и `prevFramePos` (как в `hair_sim.comp` и `GrassBend`), поэтому TAA/TAAU и Motion Blur работают без гостинга и размазывания.
- **Коллизии без readback:**
  - Для одежды NPC — 6–10 аналитических капсул костей скелета (торс, таз, бёдра, плечи) в локальном пространстве персонажа (аналог `HairCapsuleGpu`).
  - Для ткани окружения — капсулы древка/опор + выборка `WorldWind`/`FoliageFront` и `EnvField`.
- **Масштабирование под толпу без видимых переключений:**
  - Полный XPBD-проход запускается только для прошедших frustum + HiZ полотен в зоне читаемых складок (~50–60 м); дальше амплитуда плавно переходит к лёгкой аналитической волне в вершинном шейдере (по принципу `treeWindFade`), без видимого порога LOD.
- **Роль Jolt `Cloth`:** остаётся узким слоем для редких геймплейных полотен, которые должны давать физическую опору или контакт с телами Jolt.
- **Отклик на стихии:** `EnvField` меняет жёсткость ткани (обледенение → `stiffness → 1`) и маску прогорания (`burn` прожигает край в фрагментном шейдере и отпускает сгоревшие связи в `cloth_sim.comp`).

---

### 2. Гибридные частицы (`PfxObjects` CPU + `GpuParticles` Compute)

Два взаимодополняющих слоя без дублирования ответственности:

| Слой | Где считается | Что делает |
|---|---|---|
| **Геймплейный и legacy PFX** (`PfxObjects`) | **CPU** | Все оригинальные `particles.d`, экранирование ветром (`shelter`), точные Jolt-raycast удары (`land`), запуск дочерних эффектов, привязка света (`light`), передача триггеров поджога/заморозки в `ElementalField` |
| **Массовый визуальный пул** (`GpuParticles`) | **GPU Compute + Indirect Draw** | 65k–262k частиц без нагрузки на CPU: искры, угольки, пепел, снежная пыль, пар, ледяная крошка и микро-щепки разрушений |

- **Подача с CPU:** кольцевой буфер компактных spawn-команд (точка, конус, профиль материала/стихии — десятки байт на событие).
- **Симуляция на GPU:** `WorldWind + FoliageFront` + тепловая конвекция и порывы из `EnvField` + curl-noise + отскок от экрана глубины (HiZ/depth + GBuffer normals).
- **Отрисовка:** `vkCmdDrawIndirect` / Metal indirect без возврата на CPU, с вкладом в `drawHaze` и `VolumetricLights`.

---

### 3. Трёхуровневая разрушаемость поверх `FractureMesh` v3

Опирается на существующий формат `.fracture` v3 ([`fracture.h`](../OpenGothic/common/physics/fracture.h)) и составные тела Jolt ([`dynamicworld_fragments.cpp`](../OpenGothic/common/physics/dynamicworld_fragments.cpp)):

- **Уровень A — Структурный граф связей (CPU, событийно, 0 мс в покое):**
  - Связи `Bond` (`Nail`, `Hoop`, `Groove`, `Dowel`, `Along`, `Across`) получают стихийные модификаторы:
    - **Огонь:** постепенная деградация деревянных и верёвочных связей — горящая бочка, забор или опора разваливаются сами при прогорании.
    - **Мороз:** охрупчивание материала — замороженный объект или ледяная преграда теряет вязкость и раскалывается от меньшего импульса.
  - При разрыве пересчитываются компоненты связности на CPU (микросекунды), отделившиеся группы уходят на Уровень B.
- **Уровень B — Крупные физические обломки (Jolt CPU, жёсткий пул):**
  - Тела, которые блокируют проход и клинок (`C_Fragment`), плавают/тонут, видны ИИ-NPC и сохраняются в сейвах.
  - Жёсткий бюджет бодрствующих тел в кадре (ориентир 128–256), быстрое засыпание Jolt и перевод остывших/неподвижных групп в статический/спящий режим.
- **Уровень C — Микро-осколки, щепки, ледяная крошка (< 10–15 см, GPU):**
  - Не создают Jolt-тел. Разрыв связей отправляет одну spawn-команду в `GpuParticles` / GPU-инстансы микро-осколков с вращением и depth-коллизиями.

---

### 4. Стихийная симуляция (Огонь / Лёд / Вода / Ветер)

#### CPU — разреженный `ElementalField`
- Хранится как разреженная hash-сетка активных ячеек (шаг `0,5–1,0 м`) + стихийное состояние на разрушаемых объектах и NPC. В спокойном мире нагрузка равна **0 мс**.
- Модель ячейки/объекта строится на двух связанных параметрах: **температура `T`** и **топливо/влага `F/W`**:
  - **Огонь:** расходует топливо (трава, дерево, ткань, масло), распространяется по вектору `WorldWind`, сушит влагу, плавит лёд (`T > 0` → вода + спавн пара), ослабляет горючие связи `FractureMesh::Bond`.
  - **Мороз / лёд:** охлаждает зону, гасит слабый огонь, замораживает влажные поверхности (интеграция с [`Wetness`](../OpenGothic/common/graphics/wetness.h)) и мелководье (интеграция с [`WaterShore`](../OpenGothic/common/graphics/watershore.h)): на суше переключает трение Jolt на скользкое, на воде создаёт временный Jolt-коллайдер ледяной корки, по которой проходят герой и NPC.
  - **Вода / дождь:** гасит открытое пламя и ускоряет обледенение (мокрые поверхности и цели замерзают быстрее).
- **ИИ и сохранения:** значимые события (очаг пожара, ледяной мост, подожжённый объект) публикуются в `ai_bridge` для осознанной реакции NPC; активные очаги и выгоревшие/замёрзшие области сериализуются в сейвы.

#### GPU — клипмап `EnvField`
- Текстура `128×128` или `256×256` вокруг камеры (по шаблону [`WaterShore`](../OpenGothic/common/graphics/watershore.h)), обновляется раз в кадр с CPU (`< 0,05 мс`).
- Единые каналы: температура/жар, обугленность/иней, локальный векторный импульс ветра (взрывы, тяга пламени).
- **Согласованный отклик всей сцены без отдельных костылей на ассет:**
  - **Трава (`grass.vert` / `grass.frag`):** при `burn` пригибается, темнеет и укорачивается до выжженной стерни; при `frost` белеет инеем и перестаёт качаться на ветру (`windAmp *= 1 - frost`).
  - **Земля, камни, стены (`main.frag`, `wet_surface.frag`, `world_decal`):** гарь, тлеющая кромка (`emissive`), корка инея/льда с бликом.
  - **Вода (`water_shore.glsl`):** промерзает ледяной коркой с трещинами и гашением волн.
  - **Свет и атмосфера:** активные очаги кластеризуются в пул динамического света (`LightGroup` + [`VolumetricLights`](../OpenGothic/common/graphics/volumetriclights.h)) и питают `drawHaze` и `GpuParticles`.

---

### Границы слоёв (`platform` vs `rpg`)

| Слой | Владение и модули |
|---|---|
| **`platform`** (`OpenGothic/common/physics/`, `common/graphics/`, `shader/`) | `ElementalField` (чистая физика очагов и сетки без правил урона/квестов), `EnvField` (GPU clipmap), `ClothGpu` (`cloth_sim.comp`), `GpuParticles`, стихийная деградация `FractureMesh::Bond`, ледяной коллайдер Jolt, отклик шейдеров травы/воды/материалов/света |
| **`rpg`** (`OpenGothic/common/game/`, `common/world/`, `ai_bridge/`, `server/`) | Заклинания огня и льда, таблицы урона и статусов NPC (горение, обморожение, скольжение), привязка к `World`, события и восприятие в `ai_bridge` / `server`, сохранение активных очагов и следов |

Все новые подсистемы обязаны иметь независимые выключатели (`[INTERNAL]` / `[GAME]` + `OPENGOTHIC_*=0`) и отдельные контракты + A/B-стенды.

---

### Целевой бюджет кадра (120 FPS = 8,33 мс)

| Подсистема | CPU | GPU (1440p) | Целевой масштаб |
|---|---|---|---|
| `ElementalField` + загрузка `EnvField` | `0,05–0,25 мс` (`0 мс` в покое) | `< 0,05 мс` | сотни активных ячеек/очагов |
| `ClothGpu` (XPBD compute) | `< 0,15 мс` (упаковка капсул ближних NPC) | `0,25–0,50 мс` | 100–300 видимых полотен в кадре |
| `GpuParticles` + depth-коллизии | `< 0,05 мс` (spawn-команды) | `0,20–0,45 мс` | 65k–262k частиц и микро-осколков |
| `FractureMesh` v3 + Jolt обломки | `0,15–0,40 мс` (пик при разломе) | стандартный `GBuffer` | пул 128–256 активных тел |
| **Итого прирост бюджета** | **`~0,4–0,85 мс`** | **`~0,5–1,0 мс`** | укладывается в `8,33 мс` |

---

## План и журнал

### Этапы внедрения

1. **Этап 1 — `GpuParticles` (compute-пул частиц и микро-осколков):**
   - Ring-buffer spawn с CPU, compute-шаг с `WorldWind`/`FoliageFront`, curl-noise и depth-коллизиями, indirect draw (Vulkan + Metal).
   - Приёмка: тест-контракт, 65k частиц в `newworld.zen` на Mac и Ryzen в пределах бюджета (`≤ 0,45 мс` GPU), чистые векторы/без артефактов под TAAU.
2. **Этап 2 — `ClothGpu` (XPBD compute-солвер ткани окружения и толпы):**
   - `cloth_sim.comp` по образцу `hair_sim.comp`, аналитические капсулы скелета NPC и опор флагов, `prevFramePos` для TAAU/Motion Blur, плавное затухание вдали.
   - Приёмка: контракт паритета Vulkan/Metal, стенд с флагами + плащами толпы (100+ полотен в кадре ≤ 0,5 мс GPU, 0 видимых щелчков LOD).
3. **Этап 3 — `ElementalField` + `EnvField` (огонь, лёд, вода):**
   - CPU hash-сетка активных очагов + GPU clipmap `EnvField`, отклик `GrassField`, `WaterShore`, `Wetness`, `main.frag`, `ClothGpu` и `GpuParticles`.
   - Приёмка: 0 мс CPU в покое, headless-контракт распространения огня по ветру и таяния льда, A/B-клипы выгорания и промерзания луга/берега/ткани.
4. **Этап 4 — Стихийная разрушаемость + RPG/ИИ:**
   - Деградация деревянных/верёвочных связей `FractureMesh` огнём, охрупчивание льдом, ледяная корка воды в Jolt, выброс микро-осколков в `GpuParticles`, заклинания, статусы NPC, события `ai_bridge` и сохранение в сейвах.
   - Приёмка: физические контракты, `scripts/island.sh`, сценарный e2e реакции NPC на пожар/лёд, проверка загрузки сейва.

### Журнал

- **2026-12-03 — Этап 4.5 (динамический свет очагов `ElementalField` и статусы NPC).** Добавлена пространственная кластеризация горящих ячеек (`ElementalField::collectFireLights`, до 8 мерцающих огней в `WorldView`/`LightGroup` с `volScale = 1,35` для освещения мира, дыма и объёмного тумана, `0` ламп в покое) и 3 встроенных статуса `StatusEffectSystem` (`elemental.burn`, `elemental.chill`, `elemental.wet` в `world_elemental.cpp` с DoT `-6 HP/с`, замедлением `0,68×` и взаимным снятием огонь ↔ лёд/вода; `0 мкс` в покое). Проверено `gothic-elemental-test` (93) и ночным бенчем `23:00` на рынке Хориниса (Mac Metal: 3 динамических огня, `burning_npcs=1` → `chilled_npcs=1` + обледенение плаща паладина). [Отчёт и кадры](../reports/physics/2026-12-03-elemental-lights-statuses/README.md).
- **2026-12-03 — Живая авто-привязка плащей `ClothGpu` в мире.** Добавлена декларативная таблица 9 фракционных профилей доспехов/роб ([`clothgpu_armor.h`](../OpenGothic/common/graphics/clothgpu_armor.h): паладины, маги Огня и Воды, Ксардас/Ищущие, офицеры ополчения, охотники на драконов, стражи Кольца Воды, знать, тяжёлые наёмники; крестьяне/горожане/бандиты/послушники без плаща) и автоматический менеджер [`world_clothgpu.cpp`](../OpenGothic/common/world/world_clothgpu.cpp) (до 128 плащей в радиусе 75 м по `npcNearList()`, 8 капсул скелета с выравниванием по плечам, передача `frost`/`burn` из `ElementalField`, автоматическое снятие при смерти/плавании/снятии брони/выключении `clothGpu`). Проверено `gothic-clothgpu-test` (147) и в `NEWWORLD.ZEN` на Mac Metal (Ксардас, герой в `ITAR_PAL_H`/`ITAR_KDF_H`/`ITAR_KDW_H`/`ITAR_BAU_L`, 14 одновременных плащей у Лорда Хагена за `5–6 мкс` CPU). [Отчёт и кадры](../reports/render-features/2026-12-03-clothgpu-live-world/README.md).
- **2026-12-03 — Этап 4 (стихийная разрушаемость, ледяные мосты Jolt, заклинания, сейвы и `ai_bridge`) завершён.** Реализованы: деградация горючих `FractureMesh` v3 пропов (`crate`, `barrel`, `fence`, `table`, `WOOD`) огнём до самопроизвольного обрушения на Jolt-обломки + GPU-угли (`Embers`) и охрупчивание морозом (`frost >= 0,35` → до `2,2×` урона, `1,8×` радиуса разрыва связей + `DebrisIce` осколки); пул временных Jolt-плит льда над водой (`common/physics/dynamicworld_elemental.cpp`, до 256 плит `110×16×110 см`, верх `waterY + 2 см`, трение `0,08`, гистерезис `0,55/0,35`, сброс `MoveAlgo::CacheLand::epoch` при таянии, `0 мкс` в покое); связка огненных/ледяных/водных заклинаний Gothic через `GameRules::spellTag` + `Effect::onCollide` → `World::applySpellElemental` (`common/world/world_elemental.cpp`); опциональное сохранение/загрузка `worlds/<WORLD>/elemental-field` (`ELF1` v1, 100% обратная совместимость, пропуск при пустом поле) и восприятие `ai_bridge` (`NpcObserver` через `PhysicsNoise` v36 без смены версии протокола). Проверено `gothic-elemental-test` (72 проверки) и живым бенчем в `NEWWORLD.ZEN` на Mac Metal (самопроизвольное обрушение 2 пропов, поджиг реальным Огненным шаром, 231 Jolt-плита в гавани, сухой переход героя по ледяному мосту и провал в плавание при таянии). [Отчёт и кадры](../reports/physics/2026-12-03-stage4-elemental-destruction/README.md).
- **2026-12-03 — Этап 3 (`ElementalField` + `EnvField`) завершён.** Реализованы разреженная CPU-сетка стихий (`common/physics/elementalfield.*`, шаг `1,0 м`, `0 мкс` в покое; распространение огня по `WorldWind`, плавление льда → вода + пар, тушение водой, 2,4× ускоренное обледенение мокрых поверхностей, подача искр/углей/пара/снега в `GpuParticles`) и тройной GPU-клипмап `EnvField` (`common/graphics/envfield.*`, `128×128 RGBA8`, `0 Б` в покое / `192 КиБ` при активности; `R=fireHeat, G=burn, B=frost, A=updraft`, `SceneDesc::envField`). Через единый модуль `shader/common/env_field.glsl` подключены все 5 подсистем сцены без readback и без лишних проходов: поверхности мира (`wet_surface.frag` binding 12 — гарь, тлеющие трещины углей через `emissiveMeshGlow`, глянцевый иней/лёд, исключение кожи/скал/навесов), GPU-трава (`grass.{vert,frag}` binding 6 — выгорание стерни, обледенение и точные векторы движения), вода (`mainWater` + `water_reflection_apply.frag`, `L_EnvField=26` — плоская потрескавшаяся ледяная корка), ткань `ClothGpu` (живая жёсткость льда, тяга огня и гарь) и частицы `GpuParticles` (тепловая конвекция). Добавлены стенд `elemental` (`testbench_elemental.cpp`) и контракт `gothic-elemental-test` (30 проверок). Проверено на Mac (Metal, `NEWWORLD.ZEN`): луг (огонь/пар/мороз + плащ `ClothGpu`), ночной рынок Хориниса (угли + искры) и гавань Хориниса (ледяная корка на воде, 804 ячейки за `11 мкс` CPU). [Исследование и отчёт](../reports/render-features/2026-12-02-elemental-env-field/README.md).
- **2026-12-02 — Этап 2 (`ClothGpu`) завершён.** Реализован GPU XPBD compute-солвер и vertex-pulling рендерер массовой ткани без readback (`common/graphics/clothgpu.*`, `shader/cloth/cloth_gpu*`, до 512 полотен / 65 536 вершин, 3,0 МиБ VRAM, 0 Б / 0 мс в покое, 1 workgroup = 1 полотно в shared memory, 4 подшага красно-чёрного XPBD на Vulkan и Metal, `WorldWind + FoliageFront` + квадратичная аэродинамика, до 8 аналитических капсул + пол, все 4 варианта G-буфера + каскады теней солнца, `prevFramePos` для TAAU/Motion Blur, плавный переход 55–75 м, задел `frostStiffness`/`burnMask`). Добавлены стенд `clothgpu` с привязкой к костям скелета NPC и контракт `gothic-clothgpu-test` (105 проверок). Проверено на Mac (Metal, площадь рынка `NEWWORLD.ZEN`): A/B, 16-кадровый клип бега героя с плащом, обледенение (`frost 0.85`) и стресс 160 полотен (21 024 вершины, 34 816 треугольников, `sim_us = 10 мкс` CPU). [Исследование и отчёт](../reports/render-features/2026-12-02-cloth-gpu/README.md).
- **2026-12-02 — Этап 1 (`GpuParticles`) завершён.** Реализован compute-пул массовых частиц и микро-осколков без readback (`common/graphics/pfx/gpuparticles.*`, `shader/particles/gpu_particles*`, 65 536 частиц, 5,25 МБ VRAM, `dispatchIndirect` + `drawIndirect` на Vulkan и Metal, 7 профилей, `WorldWind + FoliageFront`, 6-волновой curl-noise, экранные коллизии по `sceneDepth`/`gbufNormal`, мягкие частицы, туман и `taa.reactive`). Подключены автоматические искры от огня (`PfxBucket`) и выброс микро-щепок/пыли при разрушении (`World::emitPhysicsNoise`), добавлены стенд `gpupfx` и контракт `gothic-gpuparticles-test` (142 проверки). Проверено на Mac (Metal, 2560×1440 TAAU): A/B день/ночь, 16-кадровые клипы отскока и стресс 65 536 частиц (`sim_us = 9–12 мкс` CPU). [Исследование и отчёт](../reports/render-features/2026-12-02-gpu-particles/README.md).
- **2026-12-02.** Зафиксирована целевая архитектура физики, массовой ткани (окружение + толпа NPC), гибридных частиц, трёхуровневой разрушаемости и механик огня/льда на единой шине `ElementalField` → `EnvField` без GPU-readback, в рамках бюджета 120 FPS (8,33 мс) и границ слоёв `platform`/`rpg`.
