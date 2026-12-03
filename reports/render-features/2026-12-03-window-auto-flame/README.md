# Автоматические ночные окна по всему миру (`WindowGlowAuto`) и дыхание полутени пламени VSM

Дата: 2026-12-03  
Связанные документы: [`docs/graphics-plan.md`](../../../docs/graphics-plan.md) (строка VSM и пункт 1 «Ночь и интерьеры»), [`reports/render-features/2026-11-15-night-interiors/README.md`](../2026-11-15-night-interiors/README.md).

## 1. Цель и проблема

1. **Ночные окна (`WindowGlowAuto`):** `window_glow.glsl` и `GBufWindowBit` уже работают для единичных домов с ручными ORM-масками в `materials.json` (`market-15-nw-city-window-03` и пара цоколей). Остальные **десятки окон Хориниса, Верхнего квартала, порта, корабля паладинов, монастыря и Старого лагеря** ночью остаются чёрными прямоугольниками.
2. **Дрожание полутени пламени (`VSM`):** в `docs/graphics-plan.md` отмечен остаток — *«мягкость пламени не дрожит вместе с огнём»*: `LightGroup::tick` обновляет позицию, цвет и радиус мерцающих огней (`LightSource::update`), но `LightSsbo::sourceSize` (радиус пламени в см для PCSS `omniShadow` и ядра объёмного света `light_vol.frag`) оставался константой.

## 2. Аудит всех 24 оконных текстур базы и чужие ловушки

Визуальный разбор всех текстур с `WINDOW`/`FENSTER` в базе Gothic II (`/Users/kaifat/.cache/gothic-ai/base/.../textures/`):

- **Закрытые деревянные ставни (щели по центру и периметру рамы, НЕ светящееся дерево!):**
  - `NW_CITY_WINDOW_01` (каменная стена, ставни `u ∈ [0.38, 0.67]`, `v ∈ [0.20, 0.55]`, центральная щель `u = 0.525`);
  - `NW_CITY_WINDOW_02`, `NW_CITY_WINDOW_03` (фахверк, ставни `u ∈ [0.23, 0.75]`, `v ∈ [0.17, 0.63]`, щель `u = 0.485`; если `materials.json` уже дал `window.on`, автослой не вмешивается);
  - `NW_CITY_STONEWALL_WINDOW_01` (одна ставня в каменной стене `u ∈ [0.405, 0.58]`, `v ∈ [0.32, 0.61]`, узкий контур щелей по периметру).
- **Свинцовые и витражные стёкла (светятся сами стёкла, тёмный свинцовый переплёт вырезается по яркости текселя):**
  - `NW_CITY_RICH_WINDOW_01` (Верхний квартал: открытая ставня справа, витражное окно `u ∈ [0.355, 0.635]`, `v ∈ [0.215, 0.610]`);
  - `OBJ_CITY_WINDOWSTONE_01` (ромбовидное свинцовое стекло на весь UV), `NW_MONASTERY_WINDOW_09` (матовое стекло монастыря с вертикальным импостом);
  - `NW_MONASTERY_WINDOW_01`, `_10` (стрельчатые витражи монастыря — чёрный фон и переплёт отсекаются по яркости);
  - `NW_MONASTERY_WINDOW_06`, `_11` (круглое окно и готическая витражная роза монастыря внутри `r < 0.39`).
- **Каюты корабля паладинов (`NW_SHIP_WALLWINDOWS_01`):** 4 окна в верхней полосе борта (`v ∈ [0.19, 0.285]`, шаг `fract(u * 4.0) ∈ [0.27, 0.72]`), кованая решётка сохраняется силуэтом, вахтенные фонари горят до рассвета (`until = 28.75`).
- **Подвалы и Старый лагерь:** `NW_CITY_FACHWERKBASEMENT_WINDOW_01` (квадратный проём `u ∈ [0.415, 0.525], v ∈ [0.36, 0.475]`), `NW_CITY_WINDOW_SMALL_01` (ромбовидный проём), `NW_CITY_WINDOW_SMALL_02` (заколоченные доски — свет только сквозь тёмные щели между досками), `OW_OLDCAMP_WINDOW_01..03` и `OCODWATORFENSTER` (тёмные проёмы `maxCh < 0.08` в центральной полосе стены).
- **Строгие исключения (ловушки аудита):**
  - `NW_MISC_WINDOW_01`, `NW_MISC_WINDOW_02` — деревянные рамы с альфа-вырезом (просвет наружу в настоящую 3D-комнату);
  - `OBJ_CITY_WINDOWOODIN_01` — тканевая занавеска, а не стекло;
  - `*INSIDE*` (`OCIDWASTONEINSIDEWINDOWS`, `OW_OLDCAMP_WINDOWINSIDE_01`) — внутренние стены;
  - `*WINDFIST*`, `*WINDMILL*`, `*WHIRLWIND*`, `*WINGS*`.

## 3. Архитектура и переключатели

- Новый заголовок слоя `platform`: [`OpenGothic/common/graphics/windowauto.h`](../../../OpenGothic/common/graphics/windowauto.h) (`Style` 0..12, `classify`, `autoParams`, переключатель).
- `WindowGlow::Params::autoStyle` пакуется в свободные биты `16..23` поля `Bucket::foliage` (без изменения размера структур `BucketGpu` / `UboGlobal`).
- Живой флаг `VF2_WINDOW_AUTO = 0x80` в `SceneDesc::viewFlags2` (`[INTERNAL] windowAuto=1`, `OPENGOTHIC_WINDOW_AUTO=0|1`, команда стенда `window auto on|off|default`).
- Днём `windowLight(...)` выходит по первому сравнению часа (`0,000 мс`); ночью `windowAutoMask` в `shader/materials/window_glow.glsl` отдаёт маску проёма/щелей/витража, а `main.frag` выставляет `outOrm.a = 1 - EmissiveOrmCode * share` и `GBufWindowBit` (учитывая и дома `houses.d` через `windowHouse`, и `emissiveMeshGlow` в `ambient_light.frag` и `probe_ambient.frag`).
- `LightSource::baseSourceSize` / `currentSourceSize()` в `common/graphics/lightsource.{h,cpp}` + `lightgroup.cpp`: для динамических мерцающих огней `sourceSize` плавно дышит в диапазоне `[0,72× .. 1,38×]` синхронно с энергией мерцания пламени, уважая `OPENGOTHIC_LIGHT_FREEZE=1`.

## 4. Способ приёмки

1. **Контракты (`gothic-taa-test`):** проверка всех 12 стилей `WindowAuto::classify` и всех исключений (`NW_MISC_WINDOW_01/02`, `OBJ_CITY_WINDOWOODIN_01`, `*INSIDE*`, `WINDMILL`), упаковки `WindowGlow::pack`/`packedAutoStyle`, приоритета переключателей и `LightSource::currentSourceSize()` (статика неизменна, динамический огонь дышит в пределах `[0,72..1,38]`).
2. **Живые A/B-кадры в `NEWWORLD.ZEN` (Mac Metal):**
   - Ночь `22:30` в Верхнем квартале (`NW_CITY_RICH_WINDOW_01`), на рынке/нижнем городе (`NW_CITY_WINDOW_01/02`), в гавани на корабле паладинов (`NW_SHIP_WALLWINDOWS_01`) и в монастыре (`NW_MONASTERY_WINDOW_01/11`): `window auto off` vs `on`.
   - День `12:00` контроль: 0 светящихся окон (побитовое совпадение off vs on).
3. **Интеграция:** `engine-platform-link`, `engine-rpg-link`, `scripts/check.py run`, 4 гарда, Ryzen `scripts/island.sh`, Mac `load_rewind`, зелёный CI.

## Результаты проверки (2026-12-03)

- **Юнит-тесты и сборка (Mac Metal):** `gothic-taa-test` (`windowAutoAndFlameMath` + TAA/движение) — **13 257/13 257** проверок зелёные (все 12 стилей окон, исключения, упаковка `WindowGlow::pack`/`packedAutoStyle`, приоритет переключателей и дыхание `LightSource::currentSourceSize()` в пределах `[0,72× .. 1,38×]` при неизменной статике); `engine-platform-link` (25 объектов) и `engine-rpg-link` (26 объектов) чистые.
- **Живые A/B-кадры `NEWWORLD.ZEN` (Mac Metal):**
  - **Верхний квартал, `22:30` (`NW_CITY_UPTOWN_PATH_11`):** тёплым свечным светом зажигаются витражные окна `NW_CITY_RICH_WINDOW_01` с чётким тёмным свинцовым переплётом, слуховое окно мансарды и дальний особняк (`43 451` подсвеченных пикселей, `max ΔR = +248`), при этом соседние окна по индивидуальному расписанию остаются тёмными, а ставни и фахверк — без засветов.
  - **Дневной контроль, `12:00`:** окна полностью выключены (естественное тёмное стекло днём, ранний выход в `windowLight`).
  - **Рынок Хориниса, `22:30`:** ручные записи `materials.json` (`market-15-nw-city-window-03` и цоколи) сохраняют приоритет и не ломаются при `window auto off`.

![Верхний квартал ночью 22:30 — WindowGlowAuto выключен](uptown-night-off.jpg)

![Верхний квартал ночью 22:30 — WindowGlowAuto включён: тёплый свечной свет витражей и мансарды](uptown-night-on.jpg)

![Дневной контроль 12:00 — окна полностью выключены днём](uptown-day-control.jpg)
