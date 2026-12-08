# Архитектурный план: RPG-движок, где игра строится поверх модкита

Дата: 2026-11-30 (`origin/main` после PR #1909)
Статус: **принят 2026-11-30; Phase R0–R3 выполнены, далее Phase R4**
Связанные документы: [Граница движка и Готики](../2026-11-10-engine-layers/README.md), [Пустой остров](../2026-11-13-empty-island/README.md), [Архитектура модкита](../2026-11-28-modkit-architecture/README.md), [Руководство по моддингу](../../../docs/modding.md), [GitHub Mod Store](../2026-11-30-github-mod-store/README.md).

---

## 1. Цель и рамки

**Цель:** превратить стек `platform` + `rpg` + `modkit` + `server` в открытый **3D Action-RPG движок с ИИ-жителями** (ориентиры по жанру — *Gothic*, *The Witcher*, *Kingdom Come*), в котором:
- движок поставляет общую платформу (рендер, стриминг мира, физика Jolt, навигация Detour, персонаж и боёвка, распорядки, песочница Luau, Mod-UI, сохранения, ИИ-мост);
- **конкретная игра** (мир, NPC, квесты, диалоги, боевые формулы, магия/знаки, UI/HUD, лор и законы для ИИ-NPC) собирается и подключается как **пакет модов** (`kind = "game"` + обычные аддоны `kind = "mod"`), в том числе вообще **без установки и файлов Gothic II**;
- сама *Gothic II: Ночь Ворона* становится одним из подключаемых игровых профилей (`base_gothic`) поверх того же каркаса.

**Осознанно вне рамок:** мы **не** делаем универсальный движок для любых жанров (шутеры, стратегии, платформеры, изометрия). Контроллер от третьего лица, ближний/дальний бой, магия, инвентарь, крафт, распорядки NPC и ИИ-диалоги остаются нативными высокопроизводительными C++/Python-системами движка, а моды настраивают и расширяют их через данные (`JSON`) и песочницу `Luau`.

---

## 2. Где мы сейчас (аудит кода)

По замерам [`scripts/engine_layers.py`](../../../scripts/engine_layers.py) и проверке исходников проект уже прошёл примерно **60–65% пути** к самостоятельной RPG-платформе:

| Слой | Файлов | Строк | Связь с VM Daedalus | Связь с `gothic` | Что уже умеет |
|---|---:|---:|---:|---:|---|
| `platform` | 448 | 112 068 | **0** | **0** | Vulkan/Metal рендер, стриминг мира чанками 64 м, Jolt-физика, Detour navmesh, звук, открытые форматы (`.glb`, `.dds`, JSON). Доказано сборкой `engine-platform-link` и запуском `engine-island` под `strace` без файлов Готики. |
| `rpg` | 285 | 81 479 | **0** | **30** (+23 `tools`) | `World`, `Npc`, `Item`, `Inventory`, `MoveAlgo`, `Melee`/`Bow`/`Dodge`/`Parry`/`Stamina`/`Posture`, `Society`, `ModHost` (Luau SDK v1.4), `ContentRegistry` (уже зарезервирован порядок `base_gothic first`), `RealWorldAdapter`, `ModUi`. Уже выделены чистые абстракции [`GameRules`](../../../OpenGothic/common/game/gamerules.h) и [`GameHost`](../../../OpenGothic/common/game/gamehost.h). |
| `gothic` | 278 | 59 047 | 27 прямых / 89 всего | — | `GameScript` (реализация `GameRules` для G2), `GameSession`, `Gothic`, `MainWindow`, меню `ui/`, триггеры, DirectMusic. |
| `bridge` + `server/` | 60 C++ + Python | — | — | 58 C++ | ИИ-жители уже читают мир почти полностью из модульных JSON в `server/src/gothic_ai/gamedata/` (`places.json`, `characters.json`, `lore.json`, `gates.json`, `quest_rewards.json`, `far_fight.json`, `svm_events.json`). Привязка к Готике — точечная (`COMMUNITIES`/`_GUARD_GUILDS` в `crimes.py`/`crime_law.py`, обязательность `story.json`/`ou.py` в части модулей). |

### Точный список оставшихся зацепок

1. **В `rpg` (`engine_layers.py`):**
   - **30 включений `rpg → gothic`** (сосредоточены в `vob.cpp` — 13, `worldobjects.cpp` — 7, `world.cpp` — 5, `npc.cpp` — 4, и по 1 в `itemdefinitionresolve.h`, `playercontrol.cpp`, `serialize.cpp`): триггеры (`abstracttrigger.h`, `movetrigger.h`, `pfxcontroller.h`, `triggerworldstart.h`), камеры кат-сцен (`cscamera.h`), `globaleffects.h`, `gamemusic.h`, `inventorymenu.h`, `savegameheader.h`, `itemdefinitionruntime.h`.
   - **23 включения `rpg → tools`**: тестовые/учебные зонды (`navdemos.h`, `bodyarena.h`, `bodytrajectory.h`, `npcdayjournal.h`, `navbench.h`), которые нужно инвертировать через интерфейс наблюдателя/хука.
   - **3 чужих определения членов** в `common/daedalus/classes.cpp` (`NpcInstance::register_`, `ItemInstance::register_`, `DialogInstance::register_`).
   - `GameSession` (`common/game/gamesession.h`) хранит конкретный `GameScript` вместо полиморфного `std::unique_ptr<GameRules>` и сам живёт в слое `gothic`.
2. **Запуск без `GOTHIC_DIR`:** `Gothic` / `MainWindow` ждут базу Готики (шрифты CP1251, UI-текстуры, курсор, стартовый `.zen`/мир), а `island` — это отдельная минимальная программа поверх `platform` без `rpg` и `modkit`.
3. **Пробелы Modkit SDK v1.4:** сейчас моды могут создавать предметы, рецепты, квесты, диалоги, фракции, UI-панели/HUD/настройки/хоткеи и хуки боя/магии/лута, но **не могут** декларативно задать:
   - карту/мир (`worlds.json` + чанки `.glb` + зоны-триггеры + свет/погода);
   - архетипы NPC и монстров (`npcs.json`: внешность/GLB, статы, инвентарь, гильдия, распорядок, боевая тактика);
   - интерактивные объекты (`mobs.json`: станции, сундуки, двери, костры) и заклинания/знаки (`spells.json`);
   - ролевые правила (`rules.json`: атрибуты, кривая уровней, пресет боёвки, раскладка базового HUD);
   - спавн и перемещение сущностей из Luau (`tx:spawn_npc`, `tx:spawn_item`, `tx:teleport`, `events.on("modkit:zone_enter")`).
4. **Пробел ИИ-сервера (`server/`):** нет абстракции подключаемого «пакета мира» (`WorldPack`), поэтому `places.json`, `characters.json`, `lore.json`, `COMMUNITIES` и `story.json` всегда читаются как Хоринис из Gothic II.

---

## 3. Как это решают другие и какие у них ловушки

| Эталон | Как устроено | Главная ловушка | Наше решение |
|---|---|---|---|
| **Factorio** | Сама базовая игра — это мод `base`, лежащий поверх движка; Data Stage Pass 1/2 + заморозка реестра + детерминированный порядок загрузки | Сложность миграции, если движок с нуля писался под одну игру | У нас `ContentRegistry` уже двухпроходный и знает порядок `base_gothic first`; переносим правила постепенно через уже существующий `GameRules`. |
| **OpenMW** | Общий движок + [Game Template](https://openmw.readthedocs.io/en/stable/reference/modding/openmw-game-template.html) (пустой остров без ассетов Morrowind) + Lua-песочница | «Независимость на бумаге»: при удалении файлов оригинала демо падало на скрытых ассетах (шрифты, иконки, дефолтные звуки) | Жёсткий гейт приёмки (как в `scripts/island.sh`): сборка `engine-rpg-link` + прогон standalone-демо в чистом окружении под `strace` с **нулевым** доступом к `GOTHIC_DIR` и `OPENGOTHIC_BASE`. |
| **Skyrim / Creation Engine** | Total Conversion (`Enderal`) заменяет мастер-файл `.esm` целиком | Скрипты без жёстких лимитов ломают FPS и сейвы при удалении/обновлении модов | Изолированные `lua_State` (`8 МиБ`, watchdog `2.0 мс` / `0.25 мс`), транзакционный SDK, сейв v58+ с `registry_map` и `migrations.luau`. |
| **REDengine (Witcher 3)** | Модульный экшен-бой (уклонение/перекат, парирование, знаки, алхимия, шкалы) + сценарные графы | Закрытый C++-монолит, сложный для моддеров | Базовая физика, анимация, парирование, уклонение и стамина уже в `rpg` на C++ (120 FPS), а параметры, знаки, алхимия, формулы и HUD настраиваются через `rules.json` + `Luau`. |

---

## 4. Целевая архитектура

```text
┌──────────────────────────────────────────────────────────────────────┐
│  Пакеты игр и модов (`.gmod` или папки, единый GitHub Mod Store)     │
│  ┌──────────────────────────────┐  ┌──────────────────────────────┐  │
│  │  Профиль `base_gothic`       │  │  Своя RPG (`kind = "game"`)  │  │
│  │  (база Gothic II + аддоны)   │  │  напр. `ashvale_demo`        │  │
│  │  реализует `GothicRules`     │  │  0 файлов Готики, `ModRules` │  │
│  └──────────────────────────────┘  └──────────────────────────────┘  │
├──────────────────────────────────────────────────────────────────────┤
│  Открытый пакет `engine-core` (CC0/MIT, поставляется с движком)      │
│  • UTF-8 шрифт (без лимита CP1251) • базовый UI-скин и курсор        │
│  • дефолтное небо/материал/звуки   • нейтральный риг (character-tool)│
├──────────────────────────────────────────────────────────────────────┤
│  Каркас RPG (`engine-rpg`, 0 зависимостей от `gothic` и `tools`)     │
│  • `World`, `Npc`, `Item`, `MoveAlgo`, `Melee/Bow/Dodge/Parry`       │
│  • `RpgSession` (владеет полиморфным `GameRules` + `ModHost`)        │
│  • `ModGameRules` (чистая data+Luau реализация `GameRules`)          │
│  • `Modkit SDK v2.0` (worlds, npcs, mobs, spells, rules, Mod-UI)     │
├──────────────────────────────────────────────────────────────────────┤
│  Платформа (`engine-platform`, уже 100% без Готики)                  │
│  • Vulkan/Metal, чанки 64 м, Jolt, Detour, Audio, GLB/DDS            │
└──────────────────────────────────────────────────────────────────────┘
                     ↕ WebSocket (`ai_bridge`, опционально)
┌──────────────────────────────────────────────────────────────────────┐
│  ИИ-сервер (`server/`) + загружаемый `WorldPack` (`ai/*.json`)       │
│  • по умолчанию: `gamedata/` (Хоринис)                               │
│  • для `--game`: `<game_mod>/ai/{places,characters,lore,laws}.json`  │
└──────────────────────────────────────────────────────────────────────┘
```

### Ключевые архитектурные принципы

1. **Единый раннер, два режима правил (`GameRules`):**
   - Режим Готики: `GothicRules` (бывший `GameScript`) читает базу Gothic II + накатывает поверх обычные моды (`kind = "mod"`). Ничего из текущего поведения Готики не ломается.
   - Режим самостоятельной игры (`--game <mod_id>`): `ModGameRules` реализует `GameRules` напрямую поверх `ContentRegistry` + `rules.json` + `Luau` вообще без `daedalus/` и без `OPENGOTHIC_BASE`.
2. **Вся физика, рендер и горячий цикл — в C++; вся логика игры — в JSON + Luau:**
   - Движение, коллизии, трассировка ударов, парирование, уклонение, поиск пути Detour и стриминг мира остаются в C++ (`platform` + `rpg`), поэтому новые RPG сразу получают 120 FPS и всю физику/анимацию.
   - Luau отвечает за контент, формулы урона/магии/прокачки, квесты, диалоги, спавн, триггеры, события мира, UI и HUD.
3. **Настоящий UTF-8 шрифт в `engine-core`:**
   - Самостоятельные игры не зависят от битовых шрифтов Gothic II (CP1251), снимая проблему с Unicode-глифами и языками.
4. **Единая дистрибуция (GitHub Mod Store):**
   - В `catalog.json` добавляется необязательное поле `"kind": "mod" | "game"` (по умолчанию `"mod"` — полная обратная совместимость). В лаунчере пользователь сможет установить целую новую RPG в 1 клик точно так же, как мод, и выбрать профиль игры перед запуском.

---

## 5. Поэтапная дорожная карта (Phase R0 – R4)

Каждая фаза самодостаточна, проверяется автоматом и не ломает существующую Gothic II.

### Phase R0 — Чистая библиотека `engine-rpg` (0 связей `rpg → gothic` и `rpg → tools`)

**Задачи:**
1. Закрыть 30 включений `rpg → gothic`:
   - вынести базовые интерфейсы триггеров (`ITrigger`, `WorldTrigger`) и камер в `rpg` (или перенести чистые триггеры без Daedalus в `rpg`);
   - пропустить `globaleffects`, `gamemusic`, `inventorymenu` и `savegameheader` через `GameHost` / `GameRules` (по образцу того, как уже сделано для `CraftingMenu` и `ModPanelMenu`);
   - устранить 3 чужих определения `*_Instance::register_` из `daedalus/classes.cpp`.
2. Закрыть 23 включения `rpg → tools`:
   - заменить прямые `#include` на `navdemos.h`, `bodyarena.h`, `bodytrajectory.h`, `npcdayjournal.h`, `navbench.h` на лёгкий интерфейс `IRpgTelemetrySink` в `rpg` (стенды регистрируют свой sink на старте).
3. Собрать `cmake/EngineRpg.cmake` и проверочную цель `engine-rpg-link` (по аналогии с `engine-platform-link`) + перевести `GameSession` на владение `std::unique_ptr<GameRules>`.

**Приёмка R0:**
- `python3 scripts/engine_layers.py` показывает **0** нарушений `rpg → gothic`, **0** нарушений `rpg → tools`, **0** чужих определений;
- `engine-rpg-link` собирается и линкуется на Mac и Linux без единого `.o` из `gothic`, `import`, `tools`;
- существующие контракты и e2e Gothic II полностью зелёные.

### Phase R1 — Пакет `engine-core` и запуск `--game <mod_id>` без `GOTHIC_DIR`

**Задачи:**
1. Собрать минимальный открытый пакет `assets/engine-core/` (CC0/MIT, вес < 3 МБ или загрузка релизом):
   - открытый UTF-8 шрифт (напр. *EB Garamond* / *PT Serif* + рендер глифов через Tempest/FreeType или предсобранный SDF/atlas с полным Latin+Cyrillic);
   - базовые рамки меню, курсор, запасная текстура (вместо `DEFAULT.TGA` из базы Готики), минимальное небо и базовые UI-звуки.
2. Расширить `mod.json` полем `"kind": "game" | "mod"` и секцией `"game": { "entry_world", "start_waypoint", "player_archetype", "rules", "ai_pack" }`.
3. Реализовать базовый каркас `ModGameRules : public GameRules` и точку входа `--game <path_or_id>`:
   - инициализирует `Resources` без `loadBase()` Готики (берёт `engine-core` + VFS-стек игры и её модов);
   - поднимает стартовое меню (`New Game / Load / Mods / Settings / Quit`) на базе `ModPanelMenu` (без Daedalus `MENU_MAIN`);
   - поддерживает сохранения v58+ с записью `game_id` в манифест сейва.

**Приёмка R1:**
- Запуск `Gothic2Notr --game <пустой_игровой_мод>` в чистом окружении под `strace` (без `GOTHIC_DIR` и `OPENGOTHIC_BASE`): открывается главное меню, загружается пустой тестовый мир, игрок может ходить/сохраняться/загружаться и открывать Mod Hub (`F11`).

### Phase R2 — Modkit SDK v2.0: миры, NPC, монстры, объекты, заклинания и `rules.json`

**Новые декларативные схемы (`data/`):**
- `data/worlds.json`: ссылка на чанки мира (`content/worlds/<id>/world.json` + `chunks/*.glb`), navmesh, стартовая точка, пресеты неба/света/погоды, именованные waypoint/freepoint и объёмы-триггеры (`zones`).
- `data/npcs.json`: архетипы людей и зверей (`id`, `name`, `model`/`glb` — совместимо с `character-tool` MPFB 2, `skeleton`, `attrs`, `protections`, `faction`, `fight_tactic`, `equipment`, `inventory`, `routine`, `loot_table`, `ai_persona`).
- `data/mobs.json`: интерактивные объекты (`scheme`, `visual`, `locked`, `key_item`, `loot`, `on_use_event`).
- `data/spells.json`: заклинания/знаки (`cost_mana`/`cost_stamina`, `cooldown_ms`, `target_mode`, `projectile_speed`, `damage`, `vfx`, `sfx`, `on_cast_hook`).
- `data/rules.json`: параметры ролевой системы (стартовые/максимальные атрибуты, кривая XP/уровней, переключатели боёвки — `stamina`, `dodge`, `parry`, `posture`, `backstab`, `charge`, пресет стандартного HUD или делегирование на `ModHudOverlay`).

**Новые примитивы Luau (`SDK v2.0`):**
- Транзакции: `tx:spawn_npc`, `tx:despawn_npc`, `tx:spawn_item`, `tx:teleport`, `tx:set_time`, `tx:set_weather`, `tx:set_camera_mode`, `tx:play_sound`.
- Запросы: `query.entity_pos`, `query.entities_in_radius`, `query.time_of_day`, `query.world_id`.
- События: `modkit:world_loaded`, `modkit:zone_enter`, `modkit:zone_exit`, `modkit:npc_death`, `modkit:interact`, `modkit:level_up`.
- Хуки: `combat.formula` (альтернатива формуле G2 с бюджетом `0.25 мс`), `level.up`.

**Инструмент сборки мира (`scripts/gothic_mod.py`):**
- Команда `gothic-mod build-world <scene.glb> --out <mod>/content/worlds/<id>`:
  - читает `.glb` из Blender вместе с пустышками-маркерами (`WP_*`, `FP_*`, `ZONE_*`, `SPAWN_*`, `MOB_*`, `LIGHT_*`);
  - режет геометрию на 64 м чанки (`writeWorldChunks`), строит кэш коллизии Jolt и navmesh Detour;
  - генерирует `world.json` и шаблон `data/worlds.json`.

**Приёмка R2:**
- C++ контракты `gothic-modkit-v2-contract` (headless + live `--world` без Готики);
- тест `gothic-mod build-world` на синтетическом `.glb` + валидация в `gothic-mod check`.

### Phase R3 — ИИ-сервер без привязки к Хоринису (`WorldPack`)

**Задачи:**
1. Ввести в `server/src/gothic_ai/worldpack.py` загрузчик `WorldPack` с единой схемой:
   - `places.json` (районы, точки, помещения, входы);
   - `characters.json` (карточки NPC, характер, род занятий, отношения, голос);
   - `lore.json` (факты мира, фракции, слухи);
   - `communities.json` (общины, гильдии стражи, законники, сроки доносов и штрафы — выносит хардкод `COMMUNITIES` и `_GUARD_GUILDS` из `crimes.py`/`crime_law.py`);
   - `story.json` — **опциональный** (если отсутствует, `server/` отключает патчи ванильных Daedalus-диалогов и работает чисто на `Chronicle` + `ModFacts` + `ModQuests` + `Director`).
2. Профиль по умолчанию — текущий `server/src/gothic_ai/gamedata/` (100% обратная совместимость с Gothic II).
3. Расширить приветствие протокола `hello` (через предварительную бронь номера в [`docs/protocol.md`](../../../docs/protocol.md#бронь-номера) отдельным маленьким PR): игра передаёт `game_id` и `ai_pack` (путь к папке `ai/` активной игры и оверлеям модов), сервер автоматически загружает этот `WorldPack`.

**Приёмка R3:**
- Python-тесты `server/tests/test_worldpack.py`: запуск сеанса `server/` на синтетическом 3-NPC `WorldPack` без `story.json` и без `OU.BIN` (диалог, память, преступление/свидетель, режиссёрский квест, откат сейва).

### Phase R4 — Вертикальный срез «Своя мини-RPG без Готики» (`ashvale_demo`)

**Зачем:** доказать всю архитектуру живой игрой, а не диаграммой (правило OpenMW).

**Состав демо-игры `ashvale_demo` (`kind = "game"`, 100% открытые ассеты, 0 файлов Gothic II):**
- **Локация:** небольшая долина/деревня (100×100 м, собрана через `gothic-mod build-world` из `.glb`): кузница, таверна, сторожевая башня, лесная опушка.
- **Население (4 ИИ-NPC + 2 врага):** кузнец, трактирщик, стражник, охотник с распорядками дня и живыми ИИ-диалогами + 2 бандита/волка в лесу.
- **Геймплей:**
  - ближний бой с выносливостью, парированием, уклонением и лутом;
  - 1 крафт на наковальне + 1 ведьмачий знак/зелье через `spells.json` и `rules.json`;
  - 1 квест с двумя развязками (бой или договорённость голосом с ИИ-NPC);
  - собственный минималистичный HUD, главное меню и интеграция в Mod Hub (`F11`).
- **Дистрибуция:** упакована как обычный `.gmod` и устанавливается через лаунчер из GitHub Mod Store (фильтр **Игры / Моды**).

**Приёмка R4:**
- Прогон `ashvale_demo` на чистой машине / под `strace` без `GOTHIC_DIR` и без `OPENGOTHIC_BASE`: 0 обращений к файлам Gothic II;
- автотест со скриншотами (главное меню, деревня с NPC, бой, крафт, диалог с ИИ-NPC, сохранение/загрузка v58+);
- установка `ashvale_demo.gmod` через лаунчер и запуск в 1 клик.

---

## 6. Риски и ловушки

| Риск | Почему опасен | Как снимаем |
|---|---|---|
| **Анимации и скелеты персонажей** | Сейчас скелеты и боевые клипы берутся из базы Готики (`HUMANS.MDS`). Без своего набора анимаций NPC в standalone-игре не смогут ходить и драться. | Стандартизируем открытый нейтральный риг на базе нашего [`character-tool`](../../../character-tool/README.md) (MPFB 2 + [`own-animations`](../../../.agents/skills/own-animations/SKILL.md)): один базовый открытый пакет анимаций (idle/walk/run/1h-attack/parry/dodge/talk/death) в `engine-core` сразу даёт анимации всем новым RPG. |
| **Размывание границы `rpg` ↔ `gothic`** | Новые фичи Готики могут снова протащить `#include` из `gothic` в `rpg`. | В R0 включаем жёсткий гейт `engine-rpg-link` и проверку в CI (как уже сделано для `engine-platform-link` и `EnginePlatformMap.cmake`). |
| **Слишком ранняя перепись всей Готики в мод** | Попытка сразу переписать 59k строк `gothic` в Luau заморозит проект на месяцы. | Идём обратным путём: оставляем `GothicRules` работать как есть, а `ModGameRules` строим чисто для новых игр (`ashvale_demo`), затем точечно переносим общие правила. |
| **Раздувание бюджета кадра от Luau** | Если перенести физику или покадровый ИИ в Luau, FPS упадёт. | В Luau — только событийные хуки, формулы (`0.25 мс`), спавн, квесты и декларативный UI. Движение, коллизии, удары и навигация остаются в C++. |

---

## 7. Принятые решения (2026-11-30, уточнены 2026-12-01)

1. **Трёхслойная архитектура скелетов и лимит 255 костей (уточнено 2026-12-01 после исследования скелетов):**
   - **Движок (`platform`/`rpg`):** не привязывается жёстко к именам MPFB 2; стандарт движка — слой ролей **`SkeletonProfile` / `BoneRole`** (по модели VRM 1.0 / Godot `SkeletonProfileHumanoid`: 15 обязательных + опциональные роли) + нативная загрузка **`glTF 2.0 skins + animations`**. Это сохраняет 100% совместимость с `BIP01` (Gothic II, P30, Ragdoll), открывает движок для любых внешних `.glb` (Blender, Quaternius, Mixamo, UE, VRM) и покрывает не-гуманоидов (звери, орки, монстры).
   - **Лимит палитры скелета:** поднят с `96` до **`255` костей** (`Resources::MAX_NUM_SKELETAL_NODES = 255`, естественный потолок `uint8_t boneId[4]` в `VertexA` без изменения формата вершин/GPU SSBO и с сохранением обратной совместимости сейвов `ragdollsave`). Снимает потолок для UE5 Manny (~89 костей + гнёзда/плащи), SOMA + twist и сложных монстров.
   - **Дефолтный гуманоид `engine-core` и реалистичные люди:** каноническая UE4/MPFB-совместимая иерархия (53 базовых + 12 twist = 65 костей, A-поза, `root` на земле, выпрямленный позвоночник и ровное колено). Для реалистичных NPC, одежды и голов остаётся MPFB 2 + [`character-tool`](../../../character-tool/README.md) (CC0); для базового набора анимаций `engine-core` — CC0 Quaternius UAL 2 + Kimodo SOMA → канонический гуманоид.
2. **Лицевая анимация — подход 2: ARKit 52 + Combo Correctives + Wrinkle Maps (принято 2026-12-01):**
   - Голова остаётся отдельным мешем (`GltfHeadMesh` + `FaceRig`, **0 костей из лимита скелета тела**, нативная совместимость с Audio2Face v3.0 и LAM Audio2Expression).
   - Поверх 52 базовых форм ARKit добавляются **комбинационные корректирующие формы** (`correctives`: `mul`/`min`, `weight`, `threshold`, устраняют линейную ломку губ в комбинациях `jawOpen + mouthClose/Pucker/Smile`) и **динамические каналы морщин кожи** (`wrinkle_zones`: до 4 каналов в `Tempest::Vec4` — лоб, межбровье, глаза, носогубки — для смешивания wrinkle-карт нормалей в шейдере кожи).
   - Для зверей и монстров в standalone-играх достаточно 2–6 обычных костей челюсти/глаз внутри их скелета (в пределах 255 костей).
3. **Единый стор и лаунчер:** самостоятельные игры (`kind = "game"`) публикуются в том же GitHub Mod Store с переключением профиля запуска в лаунчере.
4. **Порядок:** последовательный старт с **Phase R0** (R0–R4 и шаги 1–4 R5 выполнены; опционально далее — импорт эталонного UE/MPFB-рига и базового пакета анимаций в `engine-core`).

---

## 8. Журнал исполнения

- **2026-11-30 — Phase R0 (чистая библиотека `engine-rpg` + `engine-rpg-link` + полиморфный `GameRules`):**
  - Введён лёгкий реестр коллбэков стендов `OpenGothic/common/world/simhooks.{h,cpp}` (`SimHooks` для `BodyArena`, `BodyTrajectory`, `BodyReplay`, `NavDemos`, `NpcDayJournal`); убраны все 23 включения `rpg → tools` и 1 включение `gothic → tools` (`gamescript.cpp`), а также 4 мёртвых `#include` в `npc.cpp`.
  - Убраны все 30 включений `rpg → gothic`: триггеры `common/world/triggers/*`, `globaleffects` и `savegameheader` очищены и переведены в `rpg` (`touchdamage.cpp` переведён на `PROT_*`, `triggerlist.cpp`/`triggerscript.cpp` — на `GameRules`, `pfxcontroller.cpp`/`cscamera.cpp` — на `GameServices`/`GameHost`); `worldsound.{h,cpp}` переведён на `MusicTags` из `rpgvocabulary.h`; `playercontrol.cpp` переведён на `GameHost::openInventory`/`ransackInventory`/`closeInventory`.
  - 3 чужих определения `*_Instance::register_` в `common/daedalus/classes.cpp` осознанно оставлены до ближайшего планового изменения `BaseFormat.cmake` (они не вызываются из `engine-rpg` и не мешают линковке `engine-rpg-link`, но их правка меняет хеш кэша базы и вызвала бы переимпорт базы у всех игроков).
  - `GameSession` переведён на полиморфное владение `std::unique_ptr<GameRules> activeRules` (добавлен конструктор `GameSession(file, std::unique_ptr<GameRules>)`, `GameRules::tick`, `GameHost::sessionRules`).
  - Добавлен [`OpenGothic/cmake/EngineRpg.cmake`](../../../OpenGothic/cmake/EngineRpg.cmake): библиотека `engine-rpg` (зависит только от `engine-platform`, `society-core`, `Luau.VM`, `Luau.Compiler`) и линкерный гейт `engine-rpg-link` (`-force_load` / `--whole-archive` + `engine_link_map_check(engine-rpg-link "platform;rpg")`, обязательная зависимость `Gothic2Notr` и `gothic-body-runner`).
  - Проверки: `engine_layers.py` — **0** нарушений у `platform`, `rpg` и `gothic`; `engine-rpg-link` — 26 объектов смешанных рантаймов проверено, все `platform`/`rpg` (сборка и линковка проверены на macOS Apple ld64 и Linux GCC/GNU ld на Ryzen); `engine-platform-link` — 25 объектов, все `platform`; `Gothic2Notr`, `gothic-body-runner`, `gothic-mod-runner`, все 5 контрактов `gothic-modkit-phase1..5-contract`, 36 Python-тестов слоёв и e2e `SCENARIO=load_rewind` (4/4 `done`) зелёные.
- **2026-11-30 — Phase R1 выполнена (standalone-запуск `--game <path_or_id>` без файлов Gothic II):**
  - Добавлен открытый системный пакет [`assets/engine-core/`](../../../assets/engine-core/) (224 КиБ, `LICENSE.md`: SIL OFL 1.1 для PT Serif + CC0 1.0 для процедурных UI/sky-текстур; генератор [`scripts/build_engine_core_assets.py`](../../../scripts/build_engine_core_assets.py)): UTF-8 шрифтовой атлас `fonts/engine_font.{png,json}` (305 глифов: латиница, кириллица, символы) и 16 PNG-текстур интерфейса/неба.
  - В [`GthFont`](../../../OpenGothic/common/utils/gthfont.h) и [`Resources`](../../../OpenGothic/common/resources.cpp) добавлены UTF-8-отрисовка и загрузка JSON-атласа (`engine_font.json`) без изменения входов `BaseFormat.cmake`, а также режим `Resources::setStandaloneMode(bool)` (изолирует standalone-сессию от `~/.local/share/gothic-ai/content` и `~/.cache/gothic-ai/base`) и регистронезависимый поиск `content/worlds/<name>` в `Resources::worldContentDir`.
  - Расширена схема `mod.json` (`kind: "game" | "mod"`, секция `game: { title, entry_world, start_waypoint, player_archetype, rules, ai_pack }`), порядок загрузки (`kind == "game"` всегда первый, два одновременных игровых пакета отклоняются), `game_id` в `mods/manifest.json` сохранений v58, `scripts/gothic_mod.py`, `launcher/core/src/gothic_launcher/mods.py` (`include_games=False` по умолчанию) и `.github/workflows/mods-catalog.yml` (`--exclude empty_game`).
  - Реализованы чистый `rpg`-класс [`ModGameRules`](../../../OpenGothic/common/modkit/modgamerules.h) (`: public GameRules`), кинематическое движение и Jolt-капсула по умолчанию для игрока без скелета, standalone-ветка загрузки мира по чанкам в [`worldbase.cpp`](../../../OpenGothic/common/worldbase.cpp), флаги `--game` / `--engine-core` (`OPENGOTHIC_GAME` / `OPENGOTHIC_ENGINE_CORE`), системное меню [`StandaloneMenu`](../../../OpenGothic/common/ui/standalonemenu.h) на `ModPanelMenu` (без `MENU.DAT`) и шаблон [`mods/examples/empty_game/`](../../../mods/examples/empty_game/).
  - Проверки:
    - macOS Clang/ld64: `engine-platform-link` (25 объектов), `engine-rpg-link` (26 объектов), `EngineLayerGuard` (445 `platform` + 303 `rpg`), `ZenKitGuard`, `Gothic2Notr`, `gothic-standalone-game-contract` (UTF-8 шрифт, `mod.json`, `StandaloneMenu`, загрузка `empty_game` + `meadow.zen`, приземление и ходьба по Jolt-террейну, сохранение/загрузка v58 с `game_id`), `gothic-modkit-phase1/2/5-contract` — **все зелёные**.
    - Linux GCC 15/GNU ld на Ryzen: `engine-platform-link`, `engine-rpg-link`, `gothic-standalone-game-contract` под `env -i HOME=<empty> strace -f -e trace=file` — **`ALL PASSED`, 402 системных вызова, `forbidden=0`** (ни одного обращения к `Gothic II`, `.vdf`, `MENU.DAT`, `GOTHIC.DAT`, `Gothic.ini`, `SystemPack.ini`, `gothic-ai/base` или `gothic-ai/content`).
    - Остров (`scripts/island.sh` на Ryzen, обязателен при правках `platform`): **`passed: true`, 835 проверок, 1487 путей под `strace`, `forbidden_paths: []`**.
    - Python и регрессия: `scripts/tests` (44/44 passed), `launcher/core/tests` (15/15 passed), `engine_layers.py` (0 нарушений в `platform`/`rpg`/`gothic`), `debt.py check --base origin/main` (0 роста), e2e на Mac `SCENARIO=load_rewind` (**4/4 `done`, кэш базы не изменился**).
- **2026-11-30 — Phase R2 выполнена (Modkit SDK v2.0 + конвейер миров `gothic-mod build-world`):**
  - Добавлены 5 декларативных схем данных SDK v2.0 в Data Stage Pass 1 ([`modv2schemas.h`](../../../OpenGothic/common/modkit/modv2schemas.h), [`modv2data.cpp`](../../../OpenGothic/common/modkit/modv2data.cpp), [`contentregistry.*`](../../../OpenGothic/common/modkit/contentregistry.h)): `data/worlds.json` (точки старта, вейпоинты, зоны-триггеры `box`/`sphere`, стартовые спавны и объекты), `data/npcs.json` (архетипы NPC/монстров со статами, защитой, экипировкой и инвентарём), `data/mobs.json`, `data/spells.json` и `data/rules.json` (стартовые атрибуты, кривая уровней, `lp_per_level`, `hp_per_level`, коэффициенты торговли и падения) с перекрёстной проверкой на этапе `freeze()`.
  - Расширены [`ModGameRules`](../../../OpenGothic/common/modkit/modgamerules.cpp) (резолв `npcs.json`, `spells.json` + `directRuneManaCost`, `rules.json`, коллбэк `combat.formula`), [`worldbase.cpp`](../../../OpenGothic/common/worldbase.cpp) (загрузка `waypoints` из `world.json` в `WayMatrix`), [`IWorldAdapter`/`TxPlan`](../../../OpenGothic/common/modkit/modtransaction.h) и [`RealWorldAdapter`/`HeadlessWorldAdapter`](../../../OpenGothic/common/modkit/worldadapter.cpp).
  - Реализованы Luau-привязки SDK v2.0 ([`modhost_v2.cpp`](../../../OpenGothic/common/modkit/modhost_v2.cpp)): `query.{entity_pos,entities_in_radius,time_of_day,world_id,level,rules,spell,npc_archetype}`, транзакции `tx:{spawn_npc,despawn_npc,spawn_item,teleport,set_time,set_weather,set_camera_mode,play_sound}`, события `modkit:{world_loaded,zone_enter,zone_exit,npc_death,interact,level_up,tick}`, read-only `<= 0.25 мс` хуки `combat.formula` и `level.up`; схема [`sdkschema.h`](../../../OpenGothic/common/modkit/sdkschema.h) обновлена до `2.0.0`, переэкспортированы [`sdk/v1/gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau) и [`sdk/v1/api-v1.md`](../../../sdk/v1/api-v1.md), `SDK_API_RE` в лаунчере и `gothic_mod.py` принимает `1.x` и `2.x`.
  - Реализован сборщик миров `gothic-mod build-world` ([`OpenGothic/tools/mod_worldbuilder.{h,cpp}`](../../../OpenGothic/tools/mod_worldbuilder.cpp) в `gothic-mod-runner --build-world` + переносимый Python-режим [`scripts/gothic_world_builder.py`](../../../scripts/gothic_world_builder.py) в `scripts/gothic_mod.py build-world`): принимает `.glb` из Blender, нарезает чанки `gothic-world` v2 (`64 м`), проверяет статическую коллизию Jolt, запекает `navmesh.bin` через Recast/Detour, извлекает маркеры `START`/`WP_*`/`FP_*`/`ZONE_*`/`SPAWN_*`/`MOB_*`/`LIGHT_*` в `world.json` и генерирует `data/worlds.json`.
  - Проверки:
    - macOS Clang/ld64: `engine-platform-link` (25 объектов), `engine-rpg-link` (26 объектов), `EngineLayerGuard` (445 `platform` + 306 `rpg`), `ZenKitGuard`, `Gothic2Notr`, `gothic-mod-runner`, все 7 контрактов (`gothic-modkit-phase1..5-contract`, `gothic-standalone-game-contract`, новый `gothic-modkit-v2-contract` — 5 схем, freeze-валидация, headless v2, `buildWorldFromGlb` + Jolt + Recast `navmesh.bin` + живой standalone `GameSession`) — **все зелёные**.
    - Linux GCC 15/GNU ld на Ryzen (`scripts/gq quick`): `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, `gothic-mod-runner`, `gothic-modkit-v2-contract` под `env -i HOME=<empty> strace -f -e trace=file` — **`ALL PASSED`, 492 системных вызова, `forbidden=0`** (0 обращений к файлам Gothic II; слой `platform` не затронут).
    - Python, техдолг и регрессия: `launcher/core/tests` (16/16 passed), `scripts/tests` (39/39 passed, включая `test_build_world_python_and_v2_data_validation`, `test_engine_layer_guard.py`, `test_engine_link_census.py`), `engine_layers.py` (0 нарушений в `platform`/`rpg`/`gothic`), `debt.py check --base origin/main` (0 роста), e2e на Mac `SCENARIO=load_rewind` (**4/4 `done`, кэш базы не изменился**).
- **2026-11-30 (Phase R3 выполнена):**
  - Создан `WorldPack` для ИИ-сервера (`server/src/gothic_ai/worldpack.py`) и вынесены жёсткие правила общин Хориниса (`city`/`farm`/`monastery`/`oldcamp`/`bl`, гильдии стражи, задержки доносов, шкала штрафов) в декларативный [`server/src/gothic_ai/gamedata/communities.json`](../../../server/src/gothic_ai/gamedata/communities.json) с сохранением 100% паритета для Gothic II.
  - Отвязаны от Хориниса и обязательного `story.json` / `OU.BIN` подсистемы `crimes.py`, `crime_law.py`, `crime_react.py`, `npc_crime_law.py`, `console.py`, `persona.py`, `lore.py`, `session.py`, `cli.py` (`--world-pack <dir>`): для самостоятельных `WorldPack` без `story.json` отключаются патчи ванильного графа Daedalus, `freed()` и `Wrath`, а `DialogueManager`, `MemoryStore`, `Chronicle`, `Crimes`, `CrimeLaw`, `CrimeReact`, безусловные факты `Lore`, `PlaceBook`, `ModDesk` и откат по веткам сохранений работают в полном объёме.
  - Протокол поднят до **v68** (`server/src/gothic_ai/protocol.py`, `OpenGothic/ai_bridge/aibridge.cpp`, `OpenGothic/ai_bridge/modbridge.{h,cpp}`, `OpenGothic/common/modkit/modhost.{h,cpp}`, `docs/protocol.md`): `hello` передаёт `game_id`, `ai_pack` и детерминированные аддон-оверлеи `ai_overlays[]` (`<mod>/ai/`); `GameLink.peek_hello` считывает `hello` до сборки подсистем `run_session` без потери последующих `session`/`world_loaded`/`mod_catalog`.
  - Добавлен набор `server/tests/test_worldpack.py`: паритет `WorldPack.default()` с Хоринисом, v68/v67 `Hello`, синтетический 3-NPC `WorldPack` (`ashvale`) без `story.json` и `OU.BIN` + оверлей, диалог, память, `mod_fact`, закон общин со свидетелем/стражем и штрафами, откат по веткам сохранений.
  - Проверки приёмки: `server/tests/test_worldpack.py` (5/5 passed), затронутые серверные тесты (`test_crimes`, `test_crime_law`, `test_crime_law_runtime`, `test_crime_react`, `test_npc_crime_law`, `test_lore`, `test_protocol`, `test_modkit`, `test_places`, `test_characters`, `test_persona`, `test_cli`, `test_health`, `test_local_origin`, `test_dialogue`, `test_talk`, `test_tool_schemas` — 1 346 passed, 1 skipped), `scripts/tests/{test_check,test_engine_layers}.py` (61/61 passed), `ruff check` (0 ошибок), сборка `Gothic2Notr`, `engine-platform-link`, `engine-rpg-link`, `gothic-modkit-v2-contract` на macOS Clang и `Gothic2Notr` + `engine-rpg-link` на Linux GCC 15 (Ryzen `gq`), `gothic-modkit-v2-contract` (ALL PASSED), `engine_layers.py` (0 новых нарушений), `debt.py check --base origin/main` (0 роста), живой e2e на Mac `SCENARIO=load_rewind` (**4/4 `done`**, рукопожатие v68 без предупреждений и без регрессии Gothic II).
- **2026-12-01 — Phase R4 выполнена (вертикальный срез «Долина Эшвейл» `ashvale_demo` + выбор автономных игр в лаунчере и GitHub-каталоге):**
  - Создана автономная Action-RPG [`mods/examples/ashvale_demo/`](../../../mods/examples/ashvale_demo/README.md) (`kind: "game"`, `sdk_api: "^2.0"`, 100% открытые данные, 0 файлов Gothic II): 10 файлов SDK v2.0 (`items`, `recipes`, `factions`, `spells`, `rules`, `npcs`, `mobs`, `quests`, `dialogs`, `worlds`), скрипты `scripts/{main,migrations}.luau` (`combat.formula`, `level.up`, `spell.cast` для знака «Искра Углей», крафт «Клинка Углей» на `BSANVIL`, `item.use` для эликсира, две концовки квеста «Пепельный тракт» — `combat_victory` через Варда и `peaceful_accord` через Кейла с `mod_fact`, минималистичный HUD `ashvale_demo:hud` и Кодекс `F7` / Mod Hub `F11`) и полный ИИ `WorldPack` (`ai/{world,places,characters,lore,communities}.json` на 4 ИИ-NPC без `story.json` и `OU.BIN`).
  - Написан детерминированный генератор 100×100 м долины [`scripts/build_ashvale_world.py`](../../../scripts/build_ashvale_world.py) (террейн, площадь и дороги, кузница Брана, трактир «Пепельный очаг», сторожевая башня, северный лес и лагерь лазутчиков, все маркеры `WP_ASH_*`/`FP_*`/`ZONE_*`/`SPAWN_*`/`MOB_*`/`LIGHT_*`; бинарные `.glb` в git не попадают, собираются на лету в `content/worlds/ASHVALE/` через `gothic-mod build-world` — 1 416 треугольников, 4 чанка, 4 330 Jolt-треугольников, 16 тайлов / 199 полигонов `navmesh.bin`).
  - Расширены лаунчер и GitHub Mod Store:
    - `launcher/core/src/gothic_launcher/{settings,mods,catalog,commands,control,cli}.py`: настройка `game.profile` (`OPENGOTHIC_GAME`) и флаг `gothic-launcher up --game <id_or_path>`, `installed_games()` и `resolve_game_profile()`, поле `kind: "mod" | "game"` в `CatalogEntry`, запуск автономных игр без `game.dir` и `OPENGOTHIC_BASE` (`--game <dir>`, `OPENGOTHIC_ENGINE_CORE`, `--world-pack <ai_dir>`, `--no-original-voices`, пропуск `preparation()`).
    - `launcher/app/src/components/ModsPanel.svelte` + `core.ts` + `schema.mock.json`: фильтр **Все / Игры / Моды** и бейдж «Игра» в каталоге GitHub, секция «Автономные игры» с переключением в 1 клик («Выбрать игрой» / «Вернуться к Gothic II»).
    - `.github/workflows/mods-catalog.yml`: стадия `build_ashvale_world.py --stage-catalog` собирает, проверяет и публикует готовый `ashvale_demo-1.0.0.gmod` (`66 КиБ`, `kind: "game"`) в `catalog.json`.
  - Добавлен C++ контракт [`OpenGothic/tests/ashvale_demo_contract.cpp`](../../../OpenGothic/tests/ashvale_demo_contract.cpp) (`gothic-ashvale-demo-contract`): проверяет реальный пакет `mods/examples/ashvale_demo/`, обе концовки, крафт, знак, эликсир, Кодекс, `StandaloneMenu`, живую `GameSession` на `ASHVALE.ZEN`, 9 вейпоинтов, 6 NPC, зоны, `navmesh.bin` и v58 save/load с `game_id == "ashvale_demo"`.
  - Проверки приёмки:
    - macOS Clang/ld64: `gothic-ashvale-demo-contract` (**ALL PASSED**, в том числе на полном процедурном 100×100 м мире `build_ashvale_world.py`), `gothic-standalone-game-contract` (**ALL PASSED**), `gothic-modkit-v2-contract` (**ALL PASSED**), `engine-platform-link`, `engine-rpg-link` (26 объектов), `EngineLayerGuard` (445 `platform` + 306 `rpg`), `ZenKitGuard` (554 TU), `Gothic2Notr`.
    - Linux GCC 15 на Ryzen (`scripts/gq quick`): `gothic-ashvale-demo-contract` под `env -i HOME=<empty> strace -f -e trace=file` — **`ALL PASSED`, 759 системных вызовов, `forbidden=0`** (0 обращений к файлам Gothic II; регистрочувствительность Linux ext4 подтверждена для `content/worlds/ASHVALE`).
    - Python, Svelte UI, техдолг и регрессия: `server/tests/test_worldpack.py` (6/6 passed, включая реальный `mods/examples/ashvale_demo/ai/`), `launcher/core/tests/{test_catalog,test_commands,test_mods,test_settings}.py` (74/74 passed), `scripts/tests/test_gothic_mod.py` (10/10 passed), `svelte-check` (0 errors, 0 warnings) + `vite build`, `ruff check`, `engine_layers.py` (0 новых нарушений), `debt.py check --base origin/main` (0 роста), `large_files.py check`, живой e2e на Mac `SCENARIO=load_rewind` (**4/4 `done`**, 0 ошибок).
- **2026-12-01 — Phase R5 шаг 1 выполнен (живой оконный визуальный прогон `ashvale_demo` без файлов Gothic II + исправления автономного рантайма, Metal DoF и визуального автобенча):**
  - Исправлены сбои автономного режима без Daedalus `GameScript`: добавлен чистый `rpg`-предикат `World::hasScript()` и защиты в `OpenGothic/ai_bridge/{aibridge.cpp,aibridge_impl.h,storyruntime.cpp}` (`skipIntro`, `onTick`, `tickDeal`, резолв standalone NPC через `ModHost` / `aiPersona`) и в `testbench*.cpp` (`symName`/`stateName` через `w.rules().symbolName`, `seed`, `findNpc`/`choose`).
  - Исправлен баг Metal на диалоговом DoF из PR #1931 (`OpenGothic/shader/dof/dof_dilate.frag`): скалярный выход `out float` в 2-канальный буфер `RG16F` ронял `MTLRenderPipelineState` (`DeviceLostException`) при открытии любого диалога на macOS; переведено на `out vec2` (`vec2(minNear, 0.0)`).
  - Исправлен обрыв UTF-8 в `ModUiRenderer::elideText` (снимал байт-продолжение до цикла и оставлял висящий старший байт кириллицы `?...`) и расширены панели HUD/Кодекса в `mods/examples/ashvale_demo/scripts/main.luau`.
  - Дополнен `assets/engine-core/` (10 открытых UI/fallback PNG: `DEFAULT`, `DLG_CHOICE`, `DLG_AMBIENT`, `INV_BACK`, `INV_SLOT_*`, `CONSOLE`, `FOCUS_HIGHLIGHT`, `LOADING`, `U`; всего 25 PNG, 241 КиБ), а в `scripts/build_ashvale_world.py` добавлены 17 процедурных средневековых текстур (чистый stdlib `zlib`, без Pillow), 11 low-poly `.glb` моделей персонажей и станций (`content/meshes/meshes.json`), согласованные координаты `_gx(x) = -x` и динамические точечные огни (`worldbase.cpp` читает `"lights"` из `world.json`).
  - Подняты живые standalone-станции, 3D-персонажи и нативные диалоги: `spawnStandaloneWorldMobs` в `World::World`, приоритет `ContentRegistry::findMob` и синтетическая точка взаимодействия `ZS_POS0` в `Interactive`, отображение статичных `.glb` без скелета (`MdlVisual`, `Npc::bodyVisual`, защиты null-скелета в `canSeeNpc`/`mapHeadBone`/`displayPosition`), `ModGameRules::{initializeInstanceNpc,openDlgOuput,dialogChoices}`, `GameSession::dialogExec` без VM и матчинг `aiPersona` в `ModHost::collectDialogChoices`.
  - Добавлен воспроизводимый оконный визуальный бенч [`scripts/bench/ashvale-visual.bench`](../../../scripts/bench/ashvale-visual.bench) + раннер [`scripts/check_ashvale_visual.py`](../../../scripts/check_ashvale_visual.py) (9 уникальных кадров 2560×1440: стартовая дорога, обзор долины, кузница Брана, трактир Миры, башня Варда, Кодекс `F7`, Mod Hub `F11`, крафт «Клинка Пепла» на наковальне `BSANVIL`, нативный диалог с Вардом и DoF-боке) и расширен контракт `OpenGothic/tests/ashvale_demo_contract.cpp`.
  - Проверки приёмки:
    - macOS Clang + Apple Metal: `python3 scripts/check_ashvale_visual.py` (полный цикл со свежим стейджингом: **9/9 кадров `ALL PASSED`, детерминированные SHA-256**, визуальный осмотр всех кадров), `gothic-standalone-game-contract` (**ALL PASSED**), `gothic-modkit-v2-contract` (**ALL PASSED**), `gothic-ashvale-demo-contract` (**ALL PASSED**), `engine-platform-link` (25 объектов), `engine-rpg-link` (26 объектов), `EngineLayerGuard`, `ZenKitGuard`, живой e2e Gothic II `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 (`scripts/gq quick`): полная сборка `Gothic2Notr` + `engine-platform-link` + `engine-rpg-link` + `gothic-ashvale-demo-contract`, прогон `gothic-ashvale-demo-contract` под `env -i HOME=<empty> strace -f -e trace=file` (**`ALL PASSED`, 738 системных вызовов, `forbidden=0`**).
    - Python и гарды: `launcher/core/tests/{test_catalog,test_mods}.py` (17/17), `scripts/tests/{test_body_live_bench_contract,test_check,test_debt,test_engine_layer_guard,test_engine_layers,test_gothic_mod}.py` (175/175), `engine_layers.py check` (0 новых нарушений), `debt.py check` (0 роста), `large_files.py check` (0 нарушений).
- **2026-12-01 — Phase R5 шаг 2 выполнен (лимит 255 костей скелета + `FaceRig` `correctives`/`wrinkle_zones` + фиксация 3-слойной архитектуры скелетов и подхода 2 по лицу):**
  - Поднят предел скелета `Resources::MAX_NUM_SKELETAL_NODES` с `96` до **`255`** ([`resources.h`](../../../OpenGothic/common/resources.h), [`materials_common.glsl`](../../../OpenGothic/shader/materials/materials_common.glsl)): задействован естественный потолок `uint8_t boneId[4]` в `VertexA` без изменения формата вершин, SSBO `instanceMem` и обратной совместимости сейвов `ragdollsave`.
  - В [`FaceProfile`/`FaceRig`](../../../OpenGothic/common/graphics/mesh/facerig.h) реализована первая часть подхода 2 для мимики: опциональный раздел `correctives` (combo-формы `mul`/`min` с `weight` и `threshold`, применяемые после базового сложения/клампа ARKit-слоёв) и опциональный раздел `wrinkle_zones` (до 4 нормализованных каналов интенсивности морщин в `Tempest::Vec4`, доступных через `FaceRig::wrinkleWeights()` и `FaceRig::Probe::wrinkles` с обнулением в покое).
  - Зафиксированы архитектурные решения в разделе 7, [`reports/engine/2026-11-modern-skeleton/README.md`](../2026-11-modern-skeleton/README.md) и [`docs/own-content-characters.md`](../../../docs/own-content-characters.md).
  - Расширены тесты [`facerig_test.cpp`](../../../OpenGothic/tests/facerig_test.cpp) (`correctiveAndWrinkleCases`) и [`render_rig_test.cpp`](../../../OpenGothic/tests/render_rig_test.cpp) (построение и `solve` полного 255-костного рига + отказ на 256 костях).
  - Проверки приёмки:
    - macOS Clang + Apple Metal: `gothic-facerig-test` (**1 762 checks passed**), `gothic-render-rig-test` (**35 233 assertions passed**), `gothic-ragdoll-save-contract` (**passed**), `engine-platform-link`, `engine-rpg-link`, `Gothic2Notr`, `scripts/check_ashvale_visual.py` (**9/9 `ALL PASSED`**), живой e2e Gothic II `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 (`scripts/gq quick` + `scripts/island.sh`): `scripts/island.sh` (**`passed: true`, 835 проверок, 1 488 путей под `strace`, `forbidden_paths: []`**), `engine-platform-link` (25), `engine-rpg-link` (26), `gothic-facerig-test` (**1 762 passed**), `gothic-render-rig-test` (**35 220 passed**), `gothic-ragdoll-save-contract` (**passed**).
    - Гарды: `debt.py check` (0 роста), `large_files.py check` (0 нарушений), `engine_layers.py check` (0 новых нарушений).
- **2026-12-01 — Phase R5 шаг 3 выполнен (слой ролей костей `BoneRole`/`SkeletonProfile` + нативный загрузчик `glTF 2.0 skins + animations` + анимированные персонажи `ashvale_demo`):**
  - Введён слой абстракции костей `BoneRole` / `SkeletonProfile` ([`skeletonprofile.{h,cpp}`](../../../OpenGothic/common/graphics/mesh/skeletonprofile.h), слой `platform`): автодетект 46 ролей (тело, конечности, четвероногие передние лапы, хвост, челюсть, глаза, сокеты `ZS_*`) с приоритетом `BIP01` → UE/MPFB `game_engine` → Mixamo → VRM 1.0 / Godot → четвероногие + `applyOverrides`. Подключено в [`Skeleton`](../../../OpenGothic/common/graphics/mesh/skeleton.cpp) (`findRole`, `BIP01_HEAD`), [`FootIk`](../../../OpenGothic/common/graphics/mesh/footik.cpp), [`Gaze`](../../../OpenGothic/common/graphics/mesh/gaze.cpp), [`Lean`](../../../OpenGothic/common/graphics/mesh/lean.cpp), [`HitZones`](../../../OpenGothic/common/graphics/mesh/hitzones.cpp) и [`MdlVisual`](../../../OpenGothic/common/graphics/mdlvisual.cpp) с сохранением 100% паритета на Gothic II `BIP01`.
  - Реализован нативный загрузчик скиннинга и анимаций `glTF 2.0` ([`gltfskin.{h,cpp}`](../../../OpenGothic/common/graphics/mesh/gltfskin.h), слой `platform`, поверх встроенного `cgltf` без правки `BaseFormat.cmake`): разбор `skins` (до 255 узлов, топологическая сортировка, сохранение вложенных сокетов вроде `ZS_RIGHTHAND`, `JOINTS_0`/`WEIGHTS_0` с дедупликацией и нормализацией, `inverseBindMatrices`), сопряжение `D·L·D⁻¹` (зеркалирование X + перевод м → см с сохранением `det = +1`), запекание `animations` (`LINEAR`/`STEP`/`CUBICSPLINE` при 30 fps) в `asset::ModelAnimation` (`asset::Quat(qw, -qx, qy, qz)` под конвенцию `mkMatrix`), автоалиасы для `AnimationSolver` (`Idle`/`Walk`/`Run`/`Attack` ↔ `S_RUN`/`S_WALKL`/`S_RUNL`/`T_1HATTACK` + `S_FIST*`/`S_1H*`) и in-memory конструктор [`Animation`](../../../OpenGothic/common/graphics/mesh/animation.cpp).
  - Сняты ограничения на standalone-скелеты в [`Resources`](../../../OpenGothic/common/resources.cpp) / [`resources_base.cpp`](../../../OpenGothic/common/resources_base.cpp) (`implLoadMeshMain` для `.GLB`, `isSkinnedGltfVisual`, разрешение standalone `MSB`/`MDS` при `isStandaloneMode()`), [`ModGameRules::initializeInstanceNpc`](../../../OpenGothic/common/modkit/modgamerules.cpp) (для скиннинговых `.glb` вызываются `setVisual` + `setVisualBody` + `setAnim(Idle)`) и [`npc_visual.cpp`](../../../OpenGothic/common/world/objects/npc_visual.cpp) (`.GLB` в `bodyVisual()` и кинематический фолбэк для in-place glTF-клипов без root motion).
  - Обновлён [`scripts/build_ashvale_world.py`](../../../scripts/build_ashvale_world.py): все 6 гуманоидов Эшвейла (`ASH_HERO`, `ASH_BRAN`, `ASH_MIRA`, `ASH_VARD`, `ASH_KALE`, `ASH_RAIDER`) экспортируются со стандартным 24-костным UE/MPFB-скелетом (`root`..`ball_l/r` + `ZS_RIGHTHAND`) и встроенными анимациями (`S_RUN`, `S_WALKL`, `S_RUNL`, `T_1HATTACK`), а `ASH_WOLF` — с 20-костным четвероногим скелетом и клипами (`S_RUN`, `S_RUNL`).
  - Добавлен модульный тест [`OpenGothic/tests/gltf_skin_test.cpp`](../../../OpenGothic/tests/gltf_skin_test.cpp) (`gothic-gltf-skin-test` / `check-gltf-skin`) и расширен [`ashvale_demo_contract.cpp`](../../../OpenGothic/tests/ashvale_demo_contract.cpp) проверками живых скелетов и анимаций героя (24 кости) и волка (20 костей).
  - Проверки приёмки:
    - macOS Clang + Apple Metal: `gothic-gltf-skin-test` (**ALL PASSED**), `gothic-ashvale-demo-contract --staged-dir` (**ALL PASSED**), `gothic-facerig-test` (**1 762 passed**), `gothic-render-rig-test` (**35 233 passed**), `gothic-standalone-game-contract`, `gothic-modkit-v2-contract`, `gothic-ragdoll-save-contract`, `engine-platform-link` (25), `engine-rpg-link` (26), `scripts/check_ashvale_visual.py` (**9/9 2560×1440 `ALL PASSED`**, визуально проверены скиннинговые персонажи и волк, 0 ошибок в `game.log`), живой e2e Gothic II `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 (`scripts/island.sh` + `scripts/gq quick`): `scripts/island.sh` (**`passed: true`, 835 проверок, 1 488 путей под `strace`, `forbidden_paths: []`**), `gothic-gltf-skin-test` (**ALL PASSED**), `gothic-facerig-test` (**1 762 passed**), `gothic-render-rig-test` (**35 220 passed**), `gothic-ashvale-demo-contract --staged-dir` под `env -i HOME=<empty> strace` (**`ALL PASSED`, `strace_paths=507 forbidden=0`**).
    - Python и гарды: `scripts/check.py run` (40/40 passed), `engine_layers.py check` (0 новых нарушений), `large_files.py check` (0 нарушений), `debt.py check` (0 роста).
- **2026-12-01 — Phase R5 шаг 4 выполнен (динамические карты морщин кожи в скин-шейдере поверх `FaceRig::wrinkleWeights()` и Separable Skin SSS):**
  - Исследование, формулы и контракт приёмки записаны в [`reports/render-features/2026-12-01-skin-wrinkles/README.md`](../../render-features/2026-12-01-skin-wrinkles/README.md).
  - Добавлен чистый `platform`-модуль [`OpenGothic/common/graphics/skinwrinkle.h`](../../../OpenGothic/common/graphics/skinwrinkle.h): строгий парсер секции `"wrinkle": {mask, normal, orm?, strength?, cavity?}` в `materials.json` (`resources_textures.cpp` + стриминг мипов в `implTextureDemand` + `Material::Wrinkle`), выключатель `OPENGOTHIC_WRINKLE_MAPS=0` (`SkinWrinkle::setEnabled`) и упаковка 4 зон морщин по 4×7 бит в младшие 28 бит инстанса (`(bits & 0xF0000000u) == 0u`, без коллизии с `BoughJointTag`/`CanopyVertexNormal`).
  - В [`DrawBuckets`](../../../OpenGothic/common/graphics/drawbuckets.cpp) добавлен флаг `BK_WRINKLE = 0x20000000` (переиспользует `fringeMaps`/`fringeTex` и поля `fringeScale`/`fringeTop0`/`fringeTop1` на кожаных вёдрах без роста `sizeof(BucketGpu) == 144` и новых дескрипторов); поэкземплярные веса передаются через [`VisualObjects::Item::setWrinkles`](../../../OpenGothic/common/graphics/visualobjects.cpp) → [`MeshObjects::Mesh::setWrinkles`](../../../OpenGothic/common/graphics/meshobjects.cpp) ← [`MdlVisual::updateFace`](../../../OpenGothic/common/graphics/mdlvisual.cpp) (для `T_OBJ` в `InstanceDesc::animPtr`, для `T_SKINING` в `InstanceDesc::deformPtr`).
  - В [`shader/materials/skin_wrinkle.glsl`](../../../OpenGothic/shader/materials/skin_wrinkle.glsl), [`main.vert`](../../../OpenGothic/shader/materials/main.vert) (`wrinkleOut`, локация 6) и [`main.frag`](../../../OpenGothic/shader/materials/main.frag) (`wrinkleIn`) реализовано смешивание касательных нормалей морщин методом RNM (Barré-Brisebois & Hill 2012) поверх базовых пор до `specularAaScreen` и микрозатенение складок (по `wrinkle.orm` или крутизне нормали), полностью совместимое с `skin_brdf.glsl` и 2-проходным `sss_blur.frag` (0 лишних выборок при нейтральном лице).
  - Добавлены CPU-тесты `skinWrinkleShaderMathCases` в [`facerig_test.cpp`](../../../OpenGothic/tests/facerig_test.cpp) и живой GPU-контракт [`skin_wrinkle_test.cpp`](../../../OpenGothic/tests/skin_wrinkle_test.cpp) (`gothic-skin-wrinkle-test` / `check-skin-wrinkle`).
  - Проверки приёмки:
    - macOS Clang + Apple M1 Pro Metal (`meshlets=0`): `engine-platform-link` (25), `engine-rpg-link` (26), `gothic-facerig-test` (**1 793 passed**), `gothic-taa-test` (**12 761 passed**), `gothic-gltf-skin-test` (**ALL PASSED**), `gothic-platform-draw-test` (22), `gothic-skin-wrinkle-test` (**50/50 passed**, `Δluma = 115,5–117,0` в активной зоне, `≤ 0,11` в неактивных, `≤ 0,04` при выключении, визуальная склейка проверена), `scripts/check_ashvale_visual.py` (**9/9 2560×1440 `ALL PASSED`**), e2e `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 + RTX 3080 Vulkan (`meshlets=1`, `ray query=1`, `gi=1`, `vsm=1`, `skin sss=on`): `scripts/island.sh` (**`passed: true`, 835 проверок, 1 488 путей под `strace`, `forbidden_paths: []`**), `engine-platform-link`, `engine-rpg-link`, `gothic-facerig-test`, `gothic-taa-test`, `gothic-platform-draw-test` (22), `gothic-skin-wrinkle-test` (**50/50 passed**, `Δluma = 111,2–122,3` в активной зоне, `≤ 0,10` в неактивных, `diff = 0` при `OPENGOTHIC_WRINKLE_MAPS=0`).
    - Python и гарды: `scripts/check.py run` (30/30 passed), `engine_layers.py check` (0 новых нарушений), `large_files.py check` (0 нарушений), `debt.py check` (0 роста).
- **2026-12-01 — Phase R5 шаг 5 выполнен (кросс-скелетный ретаргетинг разделяемых glTF-анимаций по `BoneRole` + базовый CC0-пакет `assets/engine-core/animations/humanoid_base.json`):**
  - Исследование, математика и критерии приёмки записаны в [`reports/engine/2026-12-01-shared-gltf-animations/README.md`](../2026-12-01-shared-gltf-animations/README.md).
  - Добавлен чистый `platform`-модуль [`OpenGothic/common/graphics/mesh/animretarget.{h,cpp}`](../../../OpenGothic/common/graphics/mesh/animretarget.h): загрузчики общих библиотек `.json` (формат v1) и animation-only `.glb` (без меша/скина), кросс-скелетный ретаргетинг по `BoneRole` (мировая дельта вращений, выравнивание T↔A-поз с наследованием кистей/стоп, масштабирование `Root`/`Pelvis` по высоте таза без растяжения конечностей, расщепление корневого хода с rootless Mixamo `Hips` на `root`, изоляция нижних костей для слоя 2) и выключатель `OPENGOTHIC_ANIM_RETARGET=0`.
  - В [`SkeletonProfile`](../../../OpenGothic/common/graphics/mesh/skeletonprofile.h) добавлен предикат `isHumanoid()`, отделяющий гуманоидов от четвероногих; в [`gltfskin.{h,cpp}`](../../../OpenGothic/common/graphics/mesh/gltfskin.h) добавлены `synthesizedIdleOnly`, `buildGltfSkinnedProtoMesh` и полные алиасы (`1H`/`2H`/`FIST` удары, парирование, уклонения, пошатывание, смерть, прыжок/падение) с прямым разрешением на базовый клип; в [`Resources`](../../../OpenGothic/common/resources_base.cpp) добавлены кэш `animLibCache`, поле `"animations"` в `meshes.json` (путь, массив путей или `false`) и автоподгрузка `animations/humanoid_base.{glb,json}`.
  - В [`scripts/build_engine_core_assets.py`](../../../scripts/build_engine_core_assets.py) сгенерирован открытый пакет [`assets/engine-core/animations/humanoid_base.json`](../../../assets/engine-core/animations/humanoid_base.json) (27.7 КиБ, CC0 1.0, 24-костный канонический UE/MPFB-скелет, 19 Action-RPG клипов с боевыми окнами `opt_frame`/`hit_end`/`combo_window` и жестами речи слоя 2); все 6 гуманоидов `ashvale_demo` в [`scripts/build_ashvale_world.py`](../../../scripts/build_ashvale_world.py) переведены на наследование из `engine-core` без дублированных клипов в `.glb` (волк `ash_wolf.glb` сохраняет собственные клипы).
  - Проверки приёмки:
    - macOS Clang + Apple Metal: `engine-platform-link` (25), `engine-rpg-link` (26), `EngineLayerGuard` (457 `platform` + 306 `rpg`), `ZenKitGuard` (559 TU), `gothic-gltf-skin-test` (**ALL PASSED**: идентичность `< 1e-4`, Mixamo 0.8× с повёрнутыми осями и 2 позвонками, T↔A выравнивание, слой 2, animation-only `.glb`, `humanoid_base.json`, `OPENGOTHIC_ANIM_RETARGET=0`), `gothic-ashvale-demo-contract --staged-dir` (**ALL PASSED**: 19 клипов у героя, изоляция волка), `scripts/check_ashvale_visual.py` (**9/9 2560×1440 `ALL PASSED`**), e2e Gothic II `SCENARIO=load_rewind` (**4/4 `done`**).
    - Ryzen Linux GCC 15 (`scripts/island.sh` + `scripts/gq quick`): `scripts/island.sh` (**`passed: true`, 835 проверок, 1 488 путей под `strace`, `forbidden_paths: []`**), `engine-platform-link` (25), `engine-rpg-link` (26), `gothic-gltf-skin-test` (**ALL PASSED**), `gothic-ashvale-demo-contract --staged-dir` под `env -i HOME=<empty> strace` (**`ALL PASSED`, `strace_paths=615 forbidden=0`**).
    - Python и гарды: `scripts/check.py run` (40/40 passed), `engine_layers.py check` (0 новых нарушений), `debt.py check` (0 роста), `large_files.py check` (0 нарушений).
