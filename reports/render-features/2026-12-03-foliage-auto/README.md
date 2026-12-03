# Живой лес и растительность по всему миру (`FoliageAuto`)

Дата: 2026-12-03  
Связанные документы: [`docs/graphics-plan.md`](../../../docs/graphics-plan.md#порядок-по-отдаче) (пункт 5 «Земля и лес»), [`docs/landscape-plan.md`](../../../docs/landscape-plan.md) (шаг В5), [`reports/engine/2026-11-14-living-foliage/README.md`](../../engine/2026-11-14-living-foliage/README.md), [`reports/render-features/2026-12-02-worldwide-grass/README.md`](../2026-12-02-worldwide-grass/README.md), [`reports/render-features/2026-12-02-landscape-blend/README.md`](../2026-12-02-landscape-blend/README.md).

## 1. Цель и проблема

По всему миру Хориниса (5 774 объекта деревьев/кустов/папоротников и 38 % треугольников меша мира — лесные кроны) современные подсистемы уже работают автоматически без ручной переразметки каждой текстуры: `GrassAuto` (трава 5 биомов), `LandscapeBlend` (швы земли и скалы), `SkinSss` (кожа NPC) и `RainWetness` (мокрые поверхности).  
При этом живой ветер и просвет листвы (`BK_FOLIAGE`: `WorldWind + FoliageFront`, векторы движения `prevDelta` и подповерхностный просвет солнца `GBufFoliageBit` / `foliageThrough`) в `drawbuckets.cpp:517` и `direct_light.frag:288` были закрыты условием `i.mat.foliage.on && i.mat.hasMaterialMaps()` и `orm.a > 0.5`. В результате **100 % оригинальных и HD-деревьев, сосен, кустов, папоротников, плюща и крон леса** стояли без современного GPU-ветра по фронту порыва и без золотисто-зелёного просвета листвы на контровом солнце.

## 2. Эталон и чужие ловушки

- **Как выглядит в жизни:** крона и ветви качаются с запаздыванием по фронту порыва ветра (`WorldWind + FoliageFront`), концы веток и кусты колеблются сильнее (`6–14 см`), а листья на свободном крае дрожат на частотах `1,3–2,6 Гц` (`2–3,5 см`). На контровом солнце сквозь лист проходит тёплый желтовато-зелёный просвет (`FoliageThroughTint = (0.75, 1.15, 0.32)`, `translucency = 0.42–0.64`).
- **Ловушка 1 — ложные совпадения имён в базе Gothic II (выявлено аудитом всех 2 769 текстур базы):**
  - `OBJ_CITY_STREETLAMP_01/02` содержит подстроку `TREE` (`S-TREE-TLAMP`);
  - `NW_NATURE_DARKWOOD_TREE_QUAD_01` — лесная земля (по `world_classes.py:104`), а не крона;
  - `FIRE*` содержит `FIR`, а `PFLASTERSTEIN`/`MONASTERY`/`BEAST` содержат `AST`;
  - `LEAF_A0..A13` — анимированные спрайты падающих листьев; `NW_MISC_DUCKWEED_01` — ряска на воде; `NW_NATURE_GRASS_01` / `SWEETGRASS` / `OWODFLGRASS*` — земля под `GrassAuto`.
  - *Решение:* строгий белый + чёрный классификатор `FoliageAuto::classify` по 4 ботаническим классам (`TreeLeaf`, `Conifer`, `Bush`, `Ivy`) с полным покрытием юнит-тестами по реальным именам базы.
- **Ловушка 2 — отрыв веток от неподвижного ствола и отрыв плюща от стен:**
  - У оригинальных `.3DS`-деревьев ствол (`TREEBARK`) и листва (`BRANCH`/`LEAVE`/`NEEDLE`) — отдельные субмеши без вершинного `COLOR_0`. Сдвиг всего меша листвы оторвал бы ветки от ствола, а сильный ветер на плюще оторвал бы его от каменных стен.
  - *Решение:* для `FoliageAnchorAuto` амплитуда ветра умножается на радиальный вес от оси ствола `rTip = smoothstep(10 см, 0.38*reach, length(p.xz))` и высотный вес `uH` (стволовое ядро `r ≈ 0` и основание куста стоят жёстко), а класс `Ivy` получает минимальный крен (`wind = 0.30`) и только лёгкое дрожание листа.
- **Ловушка 3 — гостинг под TAA/TAAU на меше ландшафта (`T_LANDSCAPE`):**
  - В `vertex_process.glsl:391` вектор движения `shOut.prevDelta` существует только для `LVL_OBJECT` (`T_OBJ`), а `T_LANDSCAPE` его не выводит.
  - *Решение:* все 5 774 `T_OBJ`-дерева/куста/папоротника получают полный GPU-ветер с **точным `prevDelta`** (ноль гостинга под TAAU и Motion Blur) + движущиеся тени солнца + просвет `GBufFoliageBit`; лесные кроны в `T_LANDSCAPE` остаются статичными по геометрии и получают просвет листвы `GBufFoliageBit` без размытия TAAU.
- **Ловушка 4 — поломка Lambert-освещения ванильных текстур:**
  - Запись `outOrm.a = 1.0` переключила бы ванильную текстуру на PBR GGX.
  - *Решение:* в `main.frag` пишем только `outOrm.b = through` и флаг `GBufFoliageBit` в `outDiffuse.a`, не трогая `outOrm.a`; в `direct_light.frag` разрешаем `foliageThrough` при `(orm.a > 0.5 || (scene.viewFlags2 & VF2_FOLIAGE_AUTO) != 0u) && isGBufFoliage(diff.a)`.

## 3. Архитектура и переключатели

- Новый заголовок слоя `platform`: [`OpenGothic/common/graphics/foliageauto.h`](../../../OpenGothic/common/graphics/foliageauto.h) (`Class::{None, TreeLeaf, Conifer, Bush, Ivy}`, `classify`, `autoParams`, переключатель).
- `FoliageWind::AnchorAuto = 3`, `SceneDesc::viewFlags2` бит `VF2_FOLIAGE_AUTO = 0x40` (живое переключение без пересборки мира!).
- `shader/materials/foliage_tree.glsl`: `foliageAutoBend` с плавным затуханием `75–120 м`, общим фронтом порыва `foliageFrontAt` и точным `prevDelta` в `vertex_process.glsl`.
- `shader/materials/main.frag` и `shader/lighting/direct_light.frag`: просвет листвы `GBufFoliageBit` для ванильных, HD- и PBR-материалов.
- Переключатели: `[INTERNAL] foliageAuto=1` (по умолчанию `1`), `OPENGOTHIC_FOLIAGE_AUTO=0|1`, команда стенда `foliage auto on|off|default`.

## 4. Способ приёмки

1. **Контракты (`gothic-taa-test`):** проверка `FoliageAuto::classify` и `autoParams` на всех реальных именах листвы, хвои, кустов, папоротников, плюща и всех ловушках (`OBJ_CITY_STREETLAMP_01`, `NW_NATURE_DARKWOOD_TREE_QUAD_01`, `NW_NATURE_TREEBARK_01`, `NW_NATURE_WALDBODEN_03`, `FIRE_COMPLETE_A0`, `NW_CITY_PFLASTERSTEIN_01`, `NW_MISC_DUCKWEED_01`), проверка `FoliageTree::travel` и приоритета переключателей.
2. **Живые A/B-кадры и клип в `NEWWORLD.ZEN` (Mac Metal):**
   - Лес/луг на контровом солнце (`foliage auto off` vs `on`): видимый золотисто-зелёный просвет крон и кустов, живое движение листвы между кадрами `t0` и `t0 + 600 мс` без отрыва от стволов и без гостинга TAAU.
   - Город Хоринис (контроль архитектуры): стены, дома, фонари `STREETLAMP` и брусчатка `PFLASTERSTEIN` не задеты.
3. **Интеграция:** `engine-platform-link`, `engine-rpg-link`, `scripts/check.py run`, `debt.py check`, `engine_layers.py check`, `scripts/island.sh` на Ryzen, `SCENARIO=load_rewind` на Mac, зелёный CI `tests`.

## Результаты проверки (2026-12-03)

- **Юнит-тесты и сборка (Mac Metal):** `gothic-taa-test` (`foliageAutoMath` + все тесты TAA/движения) — **13 222/13 222** проверок зелёные; `engine-platform-link` (25 объектов) и `engine-rpg-link` (26 объектов) без нарушений слоёв.
- **Живой ветер крон и привязка стволов (`NEWWORLD.ZEN`, `16:30`, `foliage wait-gust 400`, пара кадров `t0` и `t0 + 700 мс`):**
  - Внешние ветви дуба и хвойной ели колышутся синхронно с луговой травой по общему `WorldWind + FoliageFront` (`50,22 %` изменённых пикселей на кромке кроны дуба и `39,70 %` на кончиках ели за 700 мс порыва; амплитуда 2–6 px без «резинового» раскачивания).
  - Стволы деревьев (радиальный якорь), таверна, дорога, скалы и камни — **0 px** паразитного смещения.
- **Просвечивание крон на контровом солнце и небе (`8:30`, A/B `foliage auto off` vs `on`):**
  - Подсвечиваются обращённые к камере подсвеченные листья и лесной гребень за таверной через `foliageThrough` (`direct_light.frag`) и `crownSkyThrough` (`ambient_light.frag`) с тёплым жёлто-зелёным тоном `FoliageThroughTint`, без засвета силуэтов и без ломки legacy-ламберта.
- **Контроль города (рынок Хориниса `NW_CITY_MERCHANT_TRADE_04`, `15:00`):**
  - Оба городских фонаря (`OBJ_CITY_STREETLAMP_*`), каменные ворота, башни, фахверк, торговые прилавки и брусчатка — **0 ложных срабатываний** (нижние 70 % кадра неизменны — `1,60 %` приходится только на дыхание героя и сдвиг тени за 500 мс).

![Кроны и луг на утреннем солнце с FoliageAuto](forest-backlit-on.jpg)

![Разница кадров за 700 мс порыва ветра: ветви крон и трава в движении, стволы и таверна неподвижны](forest-wind-motion-diff.jpg)

![Контроль рынка Хориниса: фонари, стены и прилавки без ложных срабатываний](city-control-on.jpg)
