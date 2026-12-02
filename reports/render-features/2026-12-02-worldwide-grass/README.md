# Трава и подлесок на GPU по всему миру и приминание героем (`GrassAuto` + `GrassBend`)

Заметка исследования и проектирования к шагу В5 ([план ландшафта](../../../docs/landscape-plan.md), [план травы](../../../docs/grass-plan.md), пункт 5 [порядка по отдаче](../../../docs/graphics-plan.md#порядок-по-отдаче)).

## Цель

Расширить готовую и принятую систему геометрической GPU-травы (`GrassField`, 16 байт/травинка, квадраты 2 м, пачки ×4, звенья 4→3→2→1, фронт порыва, солнечный контактный луч, векторы движения) с единственной прописанной текстуры `NW_NATURE_WALDBODEN_03.TGA` на **все природные луга, лесные подстилки, переходные полосы, болота и сухие долины** Хориниса (`NEWWORLD`), Долины Рудников (`OLDWORLD`) и Яркендара (`ADDONWORLD`) — автоматически, с профилями под каждый биом, без засорения дорог, пашен, пляжей, скал, пещер и городской архитектуры — и добавить **интерактивное расхождение травы под ногами героя** с точными векторами движения для TAA/TAAU/Motion Blur.

## 1. Эталон и числа

Источники: [перепись мира NEWWORLD/OLDWORLD/ADDONWORLD](../../engine/2026-11-12-world-detail/research/world_census.md), [система травы](../../engine/2026-11-14-grass-system/README.md), [замер на больших полях живой игры](../../engine/2026-11-18-grass-volume/README.md), практики AAA open-world (Witcher 3, Kingdom Come: Deliverance, Ghost of Tsushima, RDR2).

### Что сейчас без травы по переписи миров
- Сейчас в `materials.json` поле `"grass"` есть только у `NW_NATURE_WALDBODEN_03.TGA` (`196 077 м²` в `NEWWORLD`) и заплат ржи `OWN_CROP_STAND.TGA`.
- За пределами `WALDBODEN_03` остаются полностью плоскими огромные природные территории:
  - **Хоринис (`NEWWORLD`):** `NW_NATURE_DARKWOOD_BODEN_01` (`111 110 м²` — весь Тёмный и Восточный лес), `NW_NATURE_WBODEN_VAR_02/03/04` (`12 332+ м²`), `NW_NATURE_WALDBODEN_TRANS_01` (`12 280 м²`), `NW_NATURE_SWEETGRASS_01` (`10 030 м²` — сочные луга у фермы Лобарта, монастыря и предместий), а также переходные полосы (`TRANS_KIES_WALDBODEN`, `SEESTRAND_TRANS_BODEN`, `WALDBODEN_TRANS_ACKER`, `PATH_5_TO_GROUND_TRANS`, `PATH_TO_DARKW_TRANS`).
  - **Долина Рудников (`OLDWORLD`):** `OW_SURFACE_GRASSSTONES_02/06` (`218 827 м²`), `OW_SURFACE_DRYGROUND_01/01A` (`25 981 м²`), `OW_FOREST_FORESTGROUND_00` (`9 841 м²`), `OW_FOREST_TRANS_*`, `OWODFLGRASS*`, `OW_SURFACE_PATHGREENSTONES_01` (`5 935 м²`), `PCODFLSWAMP01`.
  - **Яркендар (`ADDONWORLD`):** `NW_SEQ_GROUND_01/02/04_XL` (`87 580+ м²`), `NW_SEQ_NATURE_SWAMPGROUND_01_XL` (`76 525 м²`), `NW_SEQ_NATURE_GROUNDTRANS_*`.

### Профили биомов (`Grass::Biome`)

| Биом | Примеры текстур | `density` | `height` | `clumps` | `slope` | `edge` | `wind` | `translucency` | Характер |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| `Meadow` | `SWEETGRASS`, `WALDBODEN_03` (запасной), `OWODFLGRASS*`, `NW_SEQ_GROUND_01/02` | `1,00` | `22 см` | `1,00` | `35°` | `150 см` | `1,05` | `0,62` | Пышный луг с кочками |
| `Forest` | `DARKWOOD_BODEN*`, `DARKWOOD_TREE_QUAD`, `WBODEN_VAR*`, `OW_FOREST_FORESTGROUND*` | `0,72` | `17 см` | `0,90` | `32°` | `130 см` | `0,75` | `0,50` | Лесной подлесок: сквозь траву читаются корни, хвоя и папоротники; ветер тише под кронами |
| `Transition` | `WALDBODEN_TRANS_*`, `TRANS_KIES_WALDBODEN*`, `SEESTRAND_TRANS_BODEN*`, `PATH_*_TRANS*`, `OW_FOREST_TRANS*`, `NW_SEQ_NATURE_GROUNDTRANS*` | `0,55` | `14 см` | `0,72` | `30°` | `110 см` | `0,90` | `0,55` | Мягкие переходные кромки к дорогам, гальке, пашне и берегу |
| `Swamp` | `SWAMPGROUND*`, `PCODFLSWAMP*`, `WATERFALL_MOSS*` | `0,92` | `28 см` | `1,00` | `30°` | `120 см` | `1,15` | `0,58` | Высокая болотная осока и сырой мох |
| `Dry` | `OW_SURFACE_GRASSSTONES*`, `OW_SURFACE_DRYGROUND*`, `OW_SURFACE_PATHGREENSTONES*`, `NW_SEQ_GROUND_04*`, `OWODWAGRASSMISLOP` | `0,45` | `14 см` | `0,95` | `28°` | `120 см` | `0,95` | `0,48` | Редкие жёсткие кочки на сухих каменистых склонах Долины Рудников и каньона |
| `None` | Дороги (`PATH_*`, `DARKWOOD_PATH_*`, `GRASSPATH`, `GRAVELPATH`), пашни (`ACKER_*`), песок/галька/дно (`SAND`, `WHITESAND`, `KIES_01`, `SEEBODEN`, `SEESTRAND_01`, `STREAM_GROUND`), гарь/снег/вулкан/пустошь (`BURNED`, `SNOW`, `ICE`, `VOLCANO`, `WASTELAND`), скалы (`STEIN`, `FELS`, `MOUNTAIN`, `CANYONWALL`), вода, оболочки леса (`TREE`, `BRANCH`, `BUSH`, `BARK`, `LEAVE`, `GRASS_DECAL`, `GRASS_SPITZEN`), архитектура (`CITY`, `HARBOUR`, `MONASTERY`, `MAYA`, `HOUSE`, `WALL`, `ROOF`), **пещеры и помещения** (`S:*CAVE*`, `S:*HAUS*`, `S:*KRYPTA*`, `S:*MINE*`, `S:*DUNGEON*`, `S:*TOWER*`, `S:*CELLAR*`, `S:*TAVERNE*`, `S:*TEMPLE*`) | — | — | — | — | — | — | — | Строго без травы |

### Интерактивное приминание героем (`GrassBend`)
- Радиус воздействия: `75 см` по XZ (`falloff = 1 - smoothstep(14, 75, dist)`), вертикальный допуск `|dy| <= 130 см` (чтобы герой на мосту или уступе не гнул траву внизу).
- Радиальный наклон от позиции героя: `dir * (falloff * 1.95)` добавляется к `tilt.b` в `grass.vert` (общая длина `tilt` ограничена `2,4` в `bladeDir`, поэтому травинка сохраняет длину и не растягивается).
- В `SceneDesc` передаются `grassBender` и `grassBenderPrev` (с обнулением скачка при телепорте `> 4 м`): `grass.vert` считает прошлую позу с `grassBenderPrev`, поэтому TAA/TAAU и Motion Blur получают точные векторы движения без шлейфов.
- Цена на GPU: ~5 ALU-инструкций в `grass.vert`, `0` дополнительных вызовов отрисовки и `0` текстур.

### Бюджет GPU
- По замеру [больших полей](../../engine/2026-11-18-grass-volume/README.md#время) даже равномерная `density = 1,0` на всех 17 текстурах суши (`349 тыс. м²`) уложилась в `+0,83…1,45 мс` на RTX 3080 1440p (ограждение `#1480` — `1,5 мс`).
- С биомными плотностями (`Forest = 0,72`, `Transition = 0,55`, `Dry = 0,45`) и без пашен (`ACKER`) нагрузка в лесах и на переходах ниже, при более выразительной картинке.

## 2. Ловушки и как их обходим

1. **Трава в пещерах и домах, переиспользующих текстуры земли (`S:TROLLCAVE04_NW_NATURE_WALDBODEN_03`):**
   - *Решение:* `Grass::isExcludedRoom(material.name)` проверяется **до** кэша по имени текстуры в `GrassField::slotOf` (чтобы пещерный материал не отравил `slotByTexture` и не получил траву сам) и в `Landscape::init`.
2. **Несовпадение травинок и подложки `BK_GRASS` (`grass_ground.glsl`) — резкое кольцо на 48–64 м:**
   - *Решение:* один общий классификатор `Grass::autoParams(const asset::Material&)` вызывается и в `GrassField::slotOf` (травинки), и в `Landscape::init` (выставление `material.grass` → `BK_GRASS` для `grass_ground.glsl`, строго только на ландшафте, никогда на vob'ах/NPC).
3. **Поломка явных записей `materials.json` и тестов (`gothic-material-texture-test` `grassRecords`):**
   - *Решение:* `Resources::grassParams(name)` не меняется — он по-прежнему возвращает только явную запись `materials.json`. `Grass::autoParams` срабатывает только когда явной записи нет (`!params.on`). `NW_NATURE_WALDBODEN_03.TGA` и `OWN_CROP_STAND.TGA` сохраняют свои принятые настройки из `materials.json` на 100 %.
4. **Прямые стыки между разными биомами травы (`WALDBODEN_03` ↔ `DARKWOOD_BODEN_01` ↔ `WALDBODEN_TRANS_01`):**
   - *Проверено по коду (`grassborder.cpp:69-155`):* `openEdges` проверяет `onGrass(px, pz)` по всем травяным треугольникам вне зависимости от `slot`, поэтому трава перетекает из луга в лес непрерывно без зазора, а на стыках с дорогами (`PATH_*`, `DARKWOOD_PATH_*`) и скалами формирует мягкую кромку (`edge` + `PastEdge = 35 см`) поверх шва `LandscapeBlend`.
5. **Чистота слоёв (`engine_layers.py`) и горячие файлы (`debt.py`):**
   - *Решение:* классификатор и переключатели живут в новом заголовке `OpenGothic/common/graphics/grass/grassauto.h` (слой `platform`); позицию героя в `WorldView::setGrassBender` передаёт `World::updateLandscape` (слой `rpg` → `platform`).

## 3. Переключатели

- `[INTERNAL] grass=0|1|2`, `OPENGOTHIC_GRASS=0|1|2|ground` — общий выключатель травы (как раньше).
- `[INTERNAL] grassAuto=1`, `OPENGOTHIC_GRASS_AUTO=0|1` — автоматическая биомная трава по всему миру (по умолчанию `1`).
- `[INTERNAL] grassBend=1`, `OPENGOTHIC_GRASS_BEND=0|1`, команда стенда `grass bend on|off|default` — интерактивное расхождение травы вокруг героя (по умолчанию `1`).

## 4. Критерии приёмки

1. **CPU-тесты (`gothic-grass-test`):** классификация всех ключевых материалов `NEWWORLD`, `OLDWORLD`, `ADDONWORLD` по 5 биомам; строгий отсев дорог, пашен `ACKER`, песка, гравия, гари, снега, скал, воды, растительности, города, монастыря и комнат `S:*CAVE*` / `S:*HAUS*`; работа `OPENGOTHIC_GRASS_AUTO` и `OPENGOTHIC_GRASS_BEND`.
2. **Визуальные A/B-пары (`OPENGOTHIC_GRASS_AUTO=0` vs `1`, и `grass bend off` vs `on`) + клип ходьбы в `newworld.zen` (`2560×1440` TAAU):**
   - **Тёмный лес (`DARKWOOD_BODEN_01` + лесная тропа):** лесная подстилка ожила естественным подлеском, корни и тропа читаются, нет травы на дороге и скалах.
   - **Луг `SWEETGRASS_01` / переход `WALDBODEN_TRANS_01` / `WBODEN_VAR_03`:** плоская ранее земля покрылась сочной травой в тон своей текстуры без шва с `WALDBODEN_03`.
   - **Контроль:** пашня Онара (`ACKER`), город Хоринис (`NW_CITY_*`) и пещера (`S:*CAVE*`) — 0 лишних травинок.
   - **Приминание героем (`grass bend` + клип ходьбы):** при шаге сквозь высокую траву травинки плавно расступаются вокруг ног героя без клиппинга и без хвостов TAAU.
3. **Платформа, e2e и CI:** `gothic-grass-test`, `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh` на Ryzen, `SCENARIO=load_rewind`, `debt.py check`, `engine_layers.py check`, зелёный CI.

## Что вышло

Реализовано в слое `platform` (`OpenGothic/common/graphics/grass/grassauto.h`, подключение в `grassfield.cpp`, `mesh/landscape.cpp`, `sceneglobals.*`, `shader/grass/grass.vert`, подача позиции героя из `world.cpp`).

### Круги проверки и правки
1. **Круг 1:** в `.zen`-данных Готики у наземных материалов (`WALDBODEN_03`, `DARKWOOD_BODEN_01`, `SWEETGRASS_01`, `WBODEN_VAR_03`) в поле `wave_max_amplitude` лежат мусорные остатки редактора Spacer (`1589`, `30`) при `wave_mode == NONE`. Переход проверки в `Grass::autoParams` на `m.wave_mode != asset::WaveMode::NONE` сразу включил авто-траву на всех природных биомах (закреплено отдельным тестом в `gothic-grass-test`).
2. **Круг 2 (принят):** проверено в `newworld.zen` (`2560×1440` TAAU на Metal, `failures=0`, 6 A/B-сцен + парный снимок `grass bend off/on` + клип ходьбы `walk_sweetgrass` 96 кадров):

| Сцена (точка) | Биом | Травинок `AUTO=0` → `AUTO=1` | Треугольников `AUTO=1` | Наблюдение |
|---|---|---:|---:|---|
| `darkwood` (`NW_CRYPT_01`) | `Forest` (`DARKWOOD_BODEN_01`) | `0` → `267 461` | `823 397` | Мрачный подлесок вокруг склепа, надгробий и корней; каменные ступени, склеп и скелет чистые |
| `sweetgrass` (`NW_TROLLAREA_PATH_48`) | `Meadow` (`SWEETGRASS_01`) | `123 632` → `290 789` | `849 571` | Плоский склон покрылся сочным лугом в тон текстуры, дорога и её колеи чистые, трава-предмет читается |
| `monastery_wood` (`NW_PATH_TO_MONASTERY_06`) | `Forest` (`WBODEN_VAR_03`) | `32 851` → `197 406` | `678 208` | Воздушный лесной подлесок у дороги к монастырю, камни и грунтовая дорога нетронуты |
| `bigfarm_trans` (`NW_BIGFARM_ALLEE_04`) | `Transition` (`WALDBODEN_TRANS_01`) | `287 516` → `354 322` | `779 074` | Оба откоса вдоль дороги мягко заросли переходной травой, плавно стыкуясь с лугом `WALDBODEN_03` |
| `ctrl_plowed` (`NW_FARM1_FIELD_01`) | Контроль (`ACKER_02`) | `407 076` → `428 340` | `1 085 314` | Пашня справа осталась полностью чистой вспаханной землёй |
| `ctrl_city` (`NW_CITY_MERCHANT_PATH_09`) | Контроль (`NW_CITY_*`) | `100 189` → `100 189` | `100 209` | Ровно `0` новых травинок на брусчатке, стенах и переулках Хориниса |
| `hero_bend` + `walk_sweetgrass` (96 кадров) | `GrassBend` | — | — | Высокие пучки у сапог героя заметно расступаются наружу; в движении по лугу под TAAU нет мерцания и шлейфов |

![Луг SWEETGRASS_01 в долине Троллей (sweetgrass)](sweetgrass_ab.jpg)
![Тёмный лес у Восточного склепа (darkwood)](darkwood_ab.jpg)
![Лесной подлесок у дороги к монастырю (monastery_wood)](monastery_wood_ab.jpg)
![Переходная кромка дороги у фермы Онара (bigfarm_trans)](bigfarm_trans_ab.jpg)
![Крупный план приминания травы под сапогами героя (hero_bend_crop)](hero_bend_crop.jpg)

Полные кадры PNG и клип `walk_sweetgrass.mp4` лежат вне git в `.bench-out/worldwide-grass-check/`.

### Проверки
- `gothic-grass-test`: `23 019 416` проверок (`autoBiomes`: 5 биомов, 39 строгих исключений, комнаты `S:*CAVE*`/`S:*HAUS*`, мусорный `wave_max_amplitude=1589` при `wave_mode=NONE`, переключатели и `benchBend`).
- `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`), `Engine layer guard` (`0` нарушений).

