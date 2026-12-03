# Живая ткань окружения на полную дистанцию и автоматическое марево/искры на всех очагах

Дата: 2026-12-03  
Связанные документы: [`docs/world-detail-plan.md`](../../../docs/world-detail-plan.md), [`docs/graphics-plan.md`](../../../docs/graphics-plan.md), [`docs/physics-fx-architecture.md`](../../../docs/physics-fx-architecture.md), [`reports/render-features/2026-11-16-heat-haze/README.md`](../2026-11-16-heat-haze/README.md).

## 1. Цель и проблема

1. **Ткань окружения (флаги и паруса корабля паладинов в порту Хориниса + стихийный отклик `ElementalField`):**
   - В [`docs/world-detail-plan.md`](../../../docs/world-detail-plan.md#как-работает-сейчас) зафиксирован пробел: `Cloth::radiusCm = 4000 см` (40 м) одинаков для всей ткани мира. Из-за этого флаги корабля паладинов (`NW_SHIP_FLAG_01`, `NW_SHIP_FLAG_02`) и оба верхних паруса (`NW_SHIP_SAIL_02`) с набережной и дороги порта (50–115 м) **всегда остаются замороженными** (`targetWeight == 0`).
   - Кроме того, ткань окружения (`Cloth`) не реагирует на активные очаги `ElementalField` (пожар под знаменем или обледенение ткани морозом).
2. **Автоматическое тепловое марево и усиленные GPU-искры/угли на всех открытых огнях без внешнего контент-пака:**
   - Проход рефракции горячего воздуха `Renderer::drawHaze` (`main.frag:mainGhost`) и GPU-частицы (`GpuParticles::emitFireSparks`) уже есть в движке, но марево включалось **только** при явном поле `"haze"` в пользовательском контент-паке `particles.d`. В чистой/базовой `NEWWORLD.ZEN` (и в `ElementalField`-пожарах) `hasHaze()` всегда ложен: ни один костёр, факел, жаровня или камин не даёт теплового марева.

## 2. Эталон и чужие ловушки

- **Корабельная ткань на дистанции:** на набережной порта Хориниса корабль паладинов читается как главный ориентир на расстоянии `45–125 м`. В *The Witcher 3* / *Assassin's Creed* крупные флаги и паруса имеют увеличенный радиус симуляции (`120–150 м`) при сохранении узкого `40 м` радиуса для мелких интерьеров/стягов, и отсекаются по фрустуму камеры (в нашем `Cloth` `body.visible` уже отсекает невидимые тела!).
- **Ловушка контрактов:** менять глобальную константу `Cloth::radiusCm = 4000.f` нельзя — на неё завязаны стенд `testbench_cloth.cpp` и контракты. Нужно добавить **поэкземплярный радиус** `Cloth::Instance::setActiveRadius(radiusCm, blendStartCm)` с умолчанием `4000 / 3500 см` и включать `13500 / 11500 см` (135 м) только для крупных корабельных/ориентирных полотен (`NW_SHIP_FLAG_*`, `NW_SHIP_SAIL_*`, `boundsRadius >= 180 см`).
- **Марево над огнём (эталон из `2026-11-16-heat-haze`):**
  - Размер ячейки шума `5 см`, сдвиг `2,0–3,0 см` (на расстоянии падает пропорционально `cmPerPx`), скорость подъёма `0,9 м/с`, защита переднего плана по `gbufferDepth`, подъём `outReactive` под TAA/TAAU.
  - **Ловушка дублирования:** если загружен контент-пак с собственным `"haze"` (`particles.d`), автоматическое марево НЕ должно накладываться вторым слоем на тот же очаг (проверка близости `≤ 140 см` к любому внешнему haze-эмиттеру).
  - **Ловушка цены:** при отсутствии огня в `16 м` от камеры пул слотов должен полностью засыпать → `hasHaze() == false` → `Renderer::drawHaze` не делает копию кадра (`0,000 мс` GPU и `0` VRAM).

## 3. Способ реализации

1. **Ткань окружения (`OpenGothic/common/physics/cloth.{h,cpp}`, `OpenGothic/common/graphics/clothvisual.cpp`, `OpenGothic/common/physics/dynamicworld_elemental.cpp`):**
   - `Cloth::Instance::setActiveRadius(float radiusCm, float blendStartCm)`: по умолчанию `4000 / 3500 см`; для `NW_SHIP_FLAG_01`, `NW_SHIP_FLAG_02`, `NW_SHIP_SAIL_02` и любых мировых полотен с `boundsRadius >= 180 см` выставляется `13500 / 11500 см` (135 м).
   - `Cloth::applyElementalField(const ElementalField&)` (вызывается из `DynamicWorld::tickElemental` только при `!field.empty()` — `0 мкс` в покое): при `temp >= 0,25` добавляет восходящую тепловую тягу `+Y` и порывистость к ветру полотна, при `frost >= 0,25` гасит ветер множителем `(1 - 0,85 * frost)`.
2. **Автоматическое марево и усиленные GPU-искры (`OpenGothic/common/graphics/pfx/firehaze.{h,cpp}`, `pfxobjects.{h,cpp}`, `pfxbucket.cpp`, `gpuparticles.{h,cpp}`, `worldview.cpp`, `settings.cpp`):**
   - Новый модуль `FireHaze` (`[INTERNAL] fireHaze=1`, `OPENGOTHIC_FIRE_HAZE=0|1`, команда стенда `firehaze on|off|default|stats`).
   - В `PfxObjects` создаются 2 синтетических `ParticleFx` (малый `Small` — факелы `34 см`, `shift = 2,2 см`, `1,2 с`; крупный `Large` — костры/жаровни/камины/пожары `ElementalField` `70 см`, `shift = 3,0 см`, `1,7 с`, используя `Resources::fallbackWhite()`, так как `mainGhost` рисует процедурный шум без выборки текстуры).
   - Пул до **16** ближайших активных очагов в радиусе `16 м` (`PfxBucket` огни + `ElementalField::collectFireLights`), с автоматическим пропуском очагов, рядом с которыми (`≤ 140 см`) уже стоит явный `"haze"` из `particles.d`.
   - Улучшен классификатор `GpuPfx::isFireEmitterName` (`FIRE`, `TORCH`, `FLAME`, `PYRO`, `HEARTH`, `FORGE`, `BRAZIER`, `BURN`, `CAMP`, `LAVA`, `MAGMA`) и масштаб шлейфа GPU-искр/углей по размеру пламени (`visSizeStart`).

## 4. Способ приёмки

1. **Контракты:**
   - `gothic-cloth-contract`: проверка `setActiveRadius` (по умолчанию 40 м не сломан; при `135 м` полотно на `80 м` активно и движется) + `applyElementalField` (огонь усиливает тягу вверх, мороз гасит движение).
   - `gothic-gpuparticles-test`: классификация очагов (`FireHaze::classifyFireScale` — факел/жаровня/костёр/камин/исключения дыма и свечей), переключатель `FireHaze`, дедупликация с явным `particles.d` haze, потолок 16 слотов.
2. **Живая проверка в `NEWWORLD.ZEN` (Mac Metal):**
   - Порт Хориниса с видом на корабль паладинов (60–110 м): клип / пара кадров с дельтой — флаги и верхние паруса корабля активно движутся на ветру (`active` в `Cloth` вырос на корабельные полотна).
   - Огонь (костёр / жаровня / факел + `ElementalField` пожар): `firehaze stats` показывает активные слоты марева и `has_haze = true`, A/B-пара кадров (или дельта соседних кадров) подтверждает живое марево и GPU-искры/угли; при `firehaze off` или вдали от огня `active_slots = 0`, `has_haze = false`.
3. **Интеграция:** `engine-platform-link`, `engine-rpg-link`, `scripts/check.py run`, `debt.py check`, `engine_layers.py check`, `scripts/island.sh` на Ryzen, `SCENARIO=load_rewind` на Mac, зелёный CI `tests`.

## 5. Результаты проверок (2026-12-03)

- `gothic-gpuparticles-test`: **160 checks passed** (включая классификатор `FireHaze::classifyFireScale`, дедупликацию с явным `particles.d` haze, слияние близких очагов, потолок 16 слотов и приоритет переключателей).
- `gothic-cloth-contract`: **passed** (включая поэкземплярный радиус 135 м против базовых 40 м на 80 м и отклик ткани на тепловую тягу огня `ElementalField` при нулевом базовом ветре).
- `gothic-elemental-test`: **96 passed, 0 failed**; `engine-platform-link`, `engine-rpg-link` (26/26), Engine layer guard (`505 platform / 319 RPG`): чисто.
- Живой бенч в `NEWWORLD.ZEN` (Mac Metal, `.bench/world-cloth-fire-20261203-132653/`):
  - **Порт Хориниса (набережная `NW_CITY_WAY_TO_SHIP_FISCHER_06`, 60–110 м до корабля паладинов):** все **10 из 10** корабельных полотен активны и движутся на ветру (`NW_SHIP_FLAG_01:1`, `NW_SHIP_FLAG_02:1..3` до `651 см/с`, все 6 парусов `NW_SHIP_SAIL_02:1..6`, включая верхние реи на высоте `45–47 м`, `weight = 0,54..1,0`, `anchor_error = 0`, `recoveries = 0`), при этом дальние городские знамёна `NW_CITY_FLAG_01:1..7` остаются спящими (`active = false`, `0` шагов).
  - **Кузница Харада + пожар `ElementalField` (`22:00`):** при наличии внешнего контент-пака с явным `"haze"` (`explicit_hazes = 24`) `AutoFireHaze` активировал **0** дублирующих слотов; после поджога `elemental fire 280 220 0 1.0` мгновенно поднялись **4** слота автоматического марева (`active_slots = 4`, `has_haze = true`) вместе с динамическим светом огня и GPU-искрами/углями.

![Порт Хориниса, корабль паладинов (t0) — все 10 корабельных флагов и парусов активны с набережной](01_harbour_ship_t0.jpg)

![Порт Хориниса, корабль паладинов (t0 + 1,2 с) — живое развевание флагов на мачтах и верхних парусов](02_harbour_ship_t1.jpg)

![Кузница Харада ночью с очагом ElementalField — 4 автоматических слота марева, GPU-искры/угли и динамический свет огня](03_elemental_fire_haze.jpg)

