# Моддинг GothicAI (SDK v1.4)

Руководство для авторов модов и разработчиков движка. Для быстрой работы ИИ-агентов есть короткие правила [`mods/AGENTS.md`](../mods/AGENTS.md), скилл [`.agents/skills/modding/SKILL.md`](../.agents/skills/modding/SKILL.md) и самодостаточный английский справочник для внешних агентов [`sdk/v1/llms.txt`](../sdk/v1/llms.txt) вместе с [`sdk/v1/gothic_sdk.d.luau`](../sdk/v1/gothic_sdk.d.luau) и [`sdk/v1/api-v1.md`](../sdk/v1/api-v1.md).

## Как работает сейчас

- **Назначение:** безопасный модкит без правки C++ и Daedalus: декларативные данные (`items`, `recipes`, `quests`, `dialogs`, `chapters`, `triggers`, `factions` / `guilds`, `rules`, `patches`, `ui_screens`, `ui_themes` — 21+ домен включая `base_gothic` `kind: "game"`, а также медиа/системные таблицы `sfx`, `music`, `visualfx`, `cameras`, `fight_ai`), декларативные схемы экранов `ui/*.json` (HUD, меню, инвентарь, дневник, диалоги, документы, сейвы) с перенастройкой без C++, изолированные скрипты на **Luau** (`SDK v1.4.0` / `v2.0`), нативные интерфейсы (`CraftingMenu`, `ModPanelMenu`, `ModHudOverlay`, встроенный In-Game Mod Hub `gothic:mod_hub`), стек ассетов `content/` (`sounds/`, `music/`, `sfx.d/`, `music.d/`, `vfx.d/`, `particles.d/`, `fonts/` `.ttf`/UTF-8, `video/` `.gvideo`, `animations/`), сохранения v59 с миграциями `ModState` и совместимостью v57–v58, детерминированные пакеты `.gmod` и бесплатный каталог-стор на GitHub Releases (`mods-catalog`).
- **Модули:** движок — `OpenGothic/common/modkit/*` (`modv2_domains.h`, `modui_screens.h`, `modnarrative.h`, `contentregistry_{domains,patch,patch_effects,patch_story,remap,story,ui}.cpp`, `modhost_{effects,story}.cpp`, `rpg_effects.{h,cpp}`, `rpg_rules.{h,cpp}`, `rpg_story.{h,cpp}`, `rpg_story_host.cpp`), `OpenGothic/common/import/{basegothicexport,basegothic_effects,basegothic_rules,basegothic_story,basegothic_ui}.*`, `OpenGothic/common/ui/{craftingmenu,modpanelmenu,modhudoverlay,moduirenderer,moduirenderer_system,systemscreens,systemhud}.*`, `assets/engine-core/ui/*.json`, `OpenGothic/common/resources_{base,media,font,video,anim}.cpp`, `OpenGothic/common/gamemusic.*`, `OpenGothic/common/game/definitions/*`, `OpenGothic/tools/mod_runner.cpp`; CLI и упаковка — `scripts/gothic_mod.py`, `scripts/check_modkit_ui.py`; реестр и CI каталога — `mods/community-catalog.json`, `.github/workflows/mods-catalog.yml`; лаунчер — `launcher/core/src/gothic_launcher/{mods,catalog}.py`, `launcher/app/src/components/ModsPanel.svelte`; эталонные примеры — `mods/examples/{ember_smithing,guild_renown,forge_trial,ember_combat}`.
- **Выключатели:**
  - Движок: `--mods <папка>` или `OPENGOTHIC_MODS=<папка>` (без пути модкит неактивен); `OPENGOTHIC_MODS_DISABLED=id1,id2` отключает выбранные моды; `--game <папка_или_id>` (или `OPENGOTHIC_GAME`) + `--engine-core <папка>` запускают самостоятельную RPG (`kind: "game"`) без установки Gothic II и `OPENGOTHIC_BASE`.
  - Лаунчер: `mods.enabled` (`--no-mods` при отключении), `mods.dir`, `mods.disabled`, `mods.catalog_url` (по умолчанию `github:kaifaty/GothicAI`).
  - В игре: `F11` / `Alt+M` открывает Mod Hub; консоль Marvin: `mod list`, `mod reload`, `mod disable <id>`, `mod enable <id>`, `mod craft <id>`, `mod panel <id>`, `mod hub`.
- **Проверки:** `python3 scripts/gothic_mod.py validate|check|test`, `gothic-mod-runner`, C++ контракты `gothic-modkit-phase1..5-contract`, `gothic-modkit-assets-contract`, `gothic-modkit-patches-contract` (`check-modkit-patches`), `gothic-modkit-ui-contract` (`check-modkit-ui`), `gothic-modkit-m5a-contract` (`check-modkit-m5a`), `gothic-modkit-m5b-contract` (`check-modkit-m5b`), `gothic-modkit-m5c-contract` (`check-modkit-m5c`), `gothic-modkit-m5d-contract` (`check-modkit-m5d`), `gothic-modkit-v2-contract`, визуальная скриншотная приёмка `scripts/check_modkit_ui.py`, Python-тесты `scripts/tests/test_gothic_mod.py`, `launcher/core/tests/{test_mods,test_catalog}.py`.
- **Ограничения:** нет произвольных шейдеров/C++-плагинов; каждый мод ограничен `8 МиБ` RAM и CPU-бюджетом (`2.0 мс` на коллбэк, `0.25 мс` на синхронные read-only хуки `trade.quote`/`damage.calculate`/`combat.formula`/`level.up`/`spell.cast`/`spell.mana`/`item.tooltip`/`dialog.can_show`/`dialog.choices`); рекурсия вложенных мировых триггеров ограничена глубиной `8`; текст интерфейса хранится в UTF-8, покрытие знаков зависит от основного и запасного атласов.

---

## Быстрый старт (5 минут)

### 1. Создайте скелет мода

```bash
python3 scripts/gothic_mod.py new my_alchemy --dir ./my_mods
```

Создастся стандартная структура каталога:

```text
my_mods/my_alchemy/
  mod.json                # манифест, зависимости, список data/ и patches/
  data/
    items.json            # Data Stage Pass 1: предметы (только в namespace my_alchemy:*)
    recipes.json          # рецепты крафта (station_scheme: BSANVIL, ALCHEMY, ...)
    quests.json           # (опционально) определения квестов
    dialogs.json          # (опционально) нативные реплики диалогов NPC
  patches/
    balance.json          # (опционально) Data Stage Pass 2: патчи чужих/своих записей
  scripts/
    main.luau             # хуки, события, таймеры, UI-панели и настройки (песочница Luau)
    migrations.luau       # (опционально) миграция ModState между версиями state_schema
  content/                # (опционально) визуальные ассеты поверх VFS (текстуры, GLB, звуки)
```

### 2. Проверьте мод локально без запуска игры

```bash
python3 scripts/gothic_mod.py validate ./my_mods
python3 scripts/gothic_mod.py check ./my_mods
```

Если движок собран локально (`OpenGothic/build`), `check` дополнительно прогонит C++ headless-раннер `gothic-mod-runner` (загрузит манифесты, проверит Pass 1 + Pass 2, скомпилирует и запустит Luau в песочнице).

### 3. Запустите в игре или через лаунчер

- Через движок напрямую: передайте `--mods /абсолютный/путь/к/my_mods` (или `OPENGOTHIC_MODS=...`).
- Через лаунчер: скопируйте папку в `~/.local/share/gothic-ai/mods/` или упакуйте в `.gmod` и нажмите **Настройки → Моды → Установить .gmod…**.
- Во время игры правьте `scripts/main.luau` и перезагружайте скрипты без перезапуска мира через **Mod Hub (`F11` / `Alt+M`) → Reload Scripts** или команду Marvin `mod reload`.

---

## Манифест `mod.json` и порядок загрузки

```json
{
  "id": "ember_smithing",
  "version": "1.0.0",
  "sdk_api": "^1.4",
  "title": "Ember Smithing",
  "description": "Ковка раскалённого клинка на наковальне и разогрев углём",
  "author": "YourName",
  "state_schema": 2,
  "dependencies": ["core_lib"],
  "load_after": ["optional_pack"],
  "conflicts": ["incompatible_mod"],
  "data": ["data/items.json", "data/recipes.json"],
  "patches": ["patches/balance.json"]
}
```

Правила:
- **`id`**: `^[a-z][a-z0-9_]{0,63}$`. Все создаваемые модом сущности обязаны использовать префикс `<mod_id>:` (например, `ember_smithing:ember_blade`). Префикс `gothic:` зарезервирован за базовой игрой.
- **`sdk_api`**: версия SDK (`"1.0.0"`, `"^1.4"`). Несовместимая мажорная версия отклоняется при загрузке.
- **Детерминированный порядок загрузки:** топологическая сортировка по `dependencies` (жёсткая зависимость) и `load_after` (мягкая, если мод установлен), при равенстве — лексикографически по `id`. Циклы и активные `conflicts` отклоняются.
- **`state_schema`**: целое число `>= 1`. Если в сохранении версия меньше текущей, движок вызовет `migrate(from_schema, to_schema, state)` из `scripts/migrations.luau`.
- **`scripts`** *(опционально)*: массив относительных путей Luau-скриптов (например, `["scripts/items.luau", "scripts/spells.luau"]`; пути с `..` или абсолютные отклоняются). Если поле не задано, движок последовательно подключает найденные `scripts/items.luau`, `scripts/spells.luau` и `scripts/main.luau` в один изолированный `lua_State` мода.
- **`kind`** *(опционально)*: `"mod"` (по умолчанию — аддон поверх игры) или `"game"` (самостоятельная RPG, запускаемая флагом `--game <папка_или_id>` без файлов Gothic II). Для `kind: "game"` обязателен объект `"game": { "entry_world": "ASHVALE.ZEN", "title": "...", "start_waypoint": "WP_ASH_START", "player_archetype": "ashvale_demo:hero", "ai_pack": "ai" }`, а в сохранениях v58+ записывается `"game_id"`. Примеры — [`mods/examples/empty_game/`](../mods/examples/empty_game/README.md) и полноценный вертикальный срез [`mods/examples/ashvale_demo/`](../mods/examples/ashvale_demo/README.md).

---

## Этап данных (Data Stage)

Движок загружает данные в два строго разделённых прохода, после чего `ContentRegistry` замораживается (read-only во время игры):

1. **Pass 1 (`data/*.json`):** регистрация новых сущностей только в собственном пространстве имён `<mod_id>:*`:
   - `items`: `id`, `name`, `description`, `visual` (напр. `"ItMw_045_1h_Sword_Smith_02.3DS"`), `category` (`weapon_1h`, `weapon_2h`, `armor`, `potion`, `food`, `misc`, ...), `base_value`, `damage` (`edge`, `blunt`, `point`, `fire`, `magic`), `protection`, `cond_atr`/`cond_value`, `change_atr`/`change_value`, `flags`/`main_flag`/`material`/`spell`/`munition`/`mag_circle`/`scheme_name`/`text`/`count`, `stackable`, `ai_tags`, `default_props` (`quality`, `durability`, `max_durability`, `temperature`, `unique`, `custom`), а также декларативные `effects` (или корневые поля): `use_effects` (`restore`, `full_restore`, `permanent_attr` + `refill_stat`, `apply_status`, `remove_status`, `dispel_tag`, `script`), `equip_effects`/`unequip_effects` (`stat_delta`, `protection_delta`, `talent_delta`, `set_flag`, `script`), `armor_set` (`role`, `set_id`, `armor_flag`, `belt_flag`, `base_effects`, `bonus_effects`), `document` (`is_map`, `calls`), `map_preset` (`level_name`, `world_id`, `player_var`), `hotkey_group`/`hotkey_priority` и `on_use_script`/`on_equip_script`/`on_unequip_script`.
   - `spells`: `id`, `runtime_id`, `name`, `cost_mana`, `scroll_mana_cost`, `mana_per_level`, `is_charge`, `payment_mode` (`"scroll_or_rune"`, `"charge_step"`, `"scroll_or_drain"`, `"custom"`), `pre_cast_mode`, `spell_type` (`"bad"`, `"good"`, `"neutral"`), `target_collect_algo`/`type`/`azi`/`elev`, `time_per_mana`, `is_multi_effect`, `damage`, `damage_type` (строка, массив или битовая маска), `range`, `cast_anim`, `vfx`/`sfx`, `effect_kind` (`"damage"`, `"heal"`, `"summon"`, `"transform"`, `"teleport"`, `"light"`, `"fear"`, `"status"`, `"custom"`), `heal_amount`, `summon`, `transform_npc`, `teleport_waypoint`/`world_id`, `light_preset`, `apply_status`/`victim_status`, `collision` (`mode`, `base_mask`, `dont_kill`, `elemental_modifier`, `exclude_guilds`, `caster_exception_guilds`, `max_target_hp_max`, `max_distance_cm`, `skip_gate_guards`, `wet_or_down_only`, `lightning_wet_probe`), `on_cast_hook`, `on_mana_script`, `on_execute_script`.
   - `statuses`: `id`, `tags`, `dispels_tags`, `blocked_by_tags`, `stack_policy`, `max_stacks`, `duration_ms`, `tick_interval_ms`, `magnitude`, `move_speed_scale`, `damage_outgoing_scale`, `damage_incoming_scale`, `stamina_regen_scale`, `armor_flat`, `hp_tick_delta`, `mana_tick_delta`, `vfx`, `sfx`, `ai_state_hint`, `control_flag` (`"none"`, `"freeze"`, `"sleep"`, `"flee"`, `"whirlwind"`, `"shrink"`, `"inflate"`, `"root"`), `damage_type`, `immune_guilds`.
   - `recipes`: `id`, `title`, `station_scheme` (схема MOBSI в мире: `"BSANVIL"`, `"HERBPSI"`, `"LAB"`, `"STOVE"` и т.д.), `ingredients` (`[{ "item": "gothic:itmiswordraw", "count": 2 }]`), `outputs`, опциональные `hooks`.
   - `quests`: `id`, `title`, `section` (`"mission"` или `"note"`), `summary`, `initial_entry`, `ai_tags`, плюс поля M5d: `topic_symbol`, `close_on_chapter`, `close_status` (`"obsolete"`/`"failed"`/`"success"`), `close_exclude_guilds`, `on_start_hook`, `on_complete_hook`.
   - `dialogs`: `id`, `npc` (символ/ID NPC, напр. `"VLK_412_HARAD"`), `title`, `nr`, `important`, `permanent`, `trade`, `requires_quest`, `requires_quest_status` (`"none"`, `"running"`, `"success"`, `"failed"`, `"obsolete"`), `requires_chapter_min`/`requires_chapter_max`, `requires_flags`, `requires_known_dialogs`, `lines` (`[{ "speaker": "hero"|"npc", "text": "...", "audio"?, "anim"? }]`), `actions` (`quest_start`, `quest_entry`, `quest_status`, `set_flag`, `add_flag`, `give_item`, `take_item`, `give_xp`, `set_chapter`, `trigger`, `set_routine`, `open_trade`, `end_dialog`, `emit_fact`), вложенные подвыборы `choices` (`[{ "id", "title", "nr", "requires_flags", "lines", "actions", "end_dialog" }]`), `exec_hook`, `choices_hook`, `condition_symbol`, `info_symbol`.
   - `chapters` (M5d): `id`, `chapter` (`>= 1`), `title`, `subtitle`, `image`, `sound`, `duration_ms`, `close_quests`, `on_enter_hook`, `disabled`.
   - `triggers` (M5d): `id`, `vob_function`, `world`, `once`, `requires_chapter_min`, `requires_flags`, `actions` (те же 14 видов, что и в `dialogs`), `stock_program`, `on_fire_hook`, `disabled`.
   - `factions`: `id`, `name`, `description` (плюс опциональная конфигурация гильдий M5b: `guild_config`, `guilds` с `traits`/`is_tough_guy`/`calls_guards`/`jurisdiction`/`bothered_by_weapon`/`values`, разрежённая матрица `attitudes` и `monster_attitudes`, где `GIL_PUBLIC` при `freeze()` наследует неопределённые поля `values` от `GIL_HUMAN`).
   - `rules` (расширено в M5b): `start_attrs`, `max_attrs`, `xp_thresholds`, `xp_base`/`xp_step`, `lp_per_level`, `hp_per_level`, `trade_multiplier` (синхронизируется в обе стороны с `trade.sell_multiplier`), `fall_damage_threshold`, `combat`, `combat_formula` (`mode`, `min_damage`, `non_crit_divisor`, `ranged_chance_*`, `attack_finish_distance`, `default_fall_gravity`), `progression` (`mode`, `allow_level_zero`, `xp_per_victory`, `xp_per_level_step`, `attr_learn_brackets`, `combat_talent_learn_brackets`, `fixed_talent_costs`), `trade` (`buy_multiplier`, `sell_multiplier`, `currency_item`), `crime` (`perception_distances`, `crime_expire_days`, `witness_exempt_guilds`, `jurisdictions`, `disguises`, `empty_loot_thresholds`, `beliar_penalty`) и `transfer` (`*_y`, `default_lockpick_item`, `notice_keys`).
2. **Pass 2 (`patches/*.json`):** совместимые правки уже зарегистрированных записей (своих или чужих модов из `dependencies`/`load_after`) без перезаписи файлов целиком:
   - `"op": "merge"` / `"set"` с объектом `"set": { ... }` или `"field"` + `"value"`, `"remove"`, `"disable"`, `"array_add"` / `"array_remove"`; домен `"rules"` покрывает все подсекции (`combat_formula.*`, `progression.*`, `trade.*`, `crime.*`, `transfer.*`), домен `"guilds"` патчит `guild_config`, гильдии по `id` или символу (`"GIL_PAL"`, `values.*`) и пары `attitudes` (`"1->7"` или `{from, to, attitude}`, сохраняя приоритет над `B_INITMONSTERATTITUDES`), сюжетные домены `"quests"`, `"dialogs"`, `"chapters"`, `"triggers"` поддерживают правку всех декларативных полей (включая `close_on_chapter`, `trade`, `choices`, `actions`, `requires_*`, баннеры глав и `once`/`world` триггеров);
   - `"op": "add_ingredient"` / `"op": "remove_ingredient"` для рецептов.

Эталонные примеры лежат в [`mods/examples/`](../mods/examples/):
- [`ember_smithing`](../mods/examples/ember_smithing/) — предметы, рецепты на наковальне, патчи, `recipe.compute_props`, `item.use`, `tx:once`, `migrations.luau`, `content/`;
- [`guild_renown`](../mods/examples/guild_renown/) — межмодовая подписка на `ember_smithing:blade_forged` и хук торговли `trade.quote`;
- [`forge_trial`](../mods/examples/forge_trial/) — нативные квесты, диалоги Харада, репутация фракции и факты `tx:emit_fact` для ИИ-NPC;
- [`ember_combat`](../mods/examples/ember_combat/) — хуки боя/заклинаний/лута/тултипов + полный пример Mod-UI v1.4 (3-вкладочный `Forgemaster Codex`, HUD, 3D-превью, настройки и хоткей).

---

## Скрипты на Luau, песочница и транзакции

Каждый мод исполняется в отдельном `lua_State` (`luaL_sandbox` + `luaL_sandboxthread`). Файловый ввод-вывод, ОС, `package`, `debug`, `loadfile` и `dofile` удалены.

### Жёсткие бюджеты безопасности (`ModHostConfig`)

| Параметр | Лимит | Что происходит при превышении |
|---|---|---|
| Память на один мод | `8 МиБ` | OOM прерывает только этот мод |
| Инициализация / `mod reload` / миграции | `50 мс` | Прерывание watchdog, откат |
| Обычный коллбэк (событие, таймер, `item.use`, `item.use_effect`, `item.equip`, `item.unequip`, `spell.execute`, `dialog.exec`, `chapter.enter`, `trigger.fire`) | `2.0 мс` | Откат активной транзакции, +1 к счётчику сбоев |
| Синхронные read-only хуки (`trade.quote`, `damage.calculate`, `combat.formula`, `level.up`, `spell.cast`, `spell.mana`, `item.tooltip`, `dialog.can_show`, `dialog.choices`) | `0.25 мс` | Прерывание watchdog; вызов `world.transaction`/`state.set` запрещён |
| Глубина вложенности событий | `8` | Дальнейшая рекурсия событий отбрасывается |
| Карантин по сбоям подряд | `5` | Мод автоматически отключается до `mod enable` / перезагрузки |

### Атомарные изменения через `world.transaction(fn)`

Все мутации мира выполняются только внутри `world.transaction(function(tx) ... end)`. Сначала проверяются предусловия, и только если весь коллбэк завершился без ошибок и не вышел за бюджет, план фиксируется целиком:

- Инвентарь и параметры: `tx:consume_item`, `tx:give_item`, `tx:set_item_props`, `tx:modify_gold`, `tx:add_xp`, `tx:modify_attr` (`"hp"`, `"hp_max"`, `"mana"`, `"mana_max"`, `"str"`, `"dex"`, `"lp"`).
- Состояние и события: `tx:set_state(key, scalar)`, `tx:once(key, fn)` (сработает не более одного раза на сохранение, хранится в `mods/once.json`), `tx:emit_event(name, payload)`, `tx:toast(message)`.
- Сюжет, главы, триггеры, репутация и ИИ-NPC: `tx:quest_start`, `tx:quest_entry`, `tx:quest_status`, `tx:set_flag`, `tx:add_flag`, `tx:set_chapter` (проходит через единый переход главы с `chapter.enter`, закрытием квестов и баннером), `tx:mark_dialog_known`, `tx:fire_trigger`, `tx:play_dialog_line`, `tx:modify_reputation`, `tx:set_routine`, `tx:emit_fact(fact_id, text, opts)` (пишет факт в `mods/facts.json` и проецирует `mod_fact` в ИИ-сервер при подключённом `ai_bridge`; безопасно работает и при `GOTHIC_AI=0`). Запросы сюжета: `query.chapter()`, `query.flag(name)`, `query.knows_dialog([npc,] dialog_id)`, `query.string(key)`; хуки `dialog.can_show`, `dialog.choices`, `dialog.exec`, `chapter.enter`, `trigger.fire` и событие `quest.changed`. Состояние сюжета сохраняется в `ModStateStore` (`mods/state/__story.json`, `mods/once.json`, `mods/quests.json`) без изменения бинарного формата v59.
- UI и документы: `tx:show_panel(spec)`, `tx:close_panel()`, `tx:set_hud(spec)`, `tx:remove_hud(hud_id)`, `tx:show_document(doc_spec)`, `tx:print_screen(msg, x, y, font, sec)` (`tx:print_notice`), `tx:toast(msg)`.
- Статусы, визуал и превращения (M5a): `tx:apply_status(ent, status_id, src?)`, `tx:remove_status(ent, status_id)`, `tx:modify_talent(ent, talent, delta)`, `tx:play_vfx(fx, origin, target?, ...)`, `tx:play_ani(ent, ani)`, `tx:standup(ent, quick?)`, `tx:transform_npc(ent, npc_sym)`, `tx:transform_back(ent)`.
- Пер-ID хуки эффектов и запросы (M5a): `hooks.register("item.use_effect" | "item.equip" | "item.unequip" | "spell.mana" | "spell.execute", "mod:id", fn)` регистрируются в индексе по каноническому ID (нехукнутые декларативные записи не будят watchdog); `query.{guild,is_player,is_dead,is_unconscious,talent,npc_flag,has_transform}`, мост совместимости G2 `bridge.{get_int,set_int,get_text}`.

Полный список хуков (`hooks.register`), событий (`events.on`), запросов (`query.*`) и типов описан в [`sdk/v1/api-v1.md`](../sdk/v1/api-v1.md) и [`sdk/v1/gothic_sdk.d.luau`](../sdk/v1/gothic_sdk.d.luau).

---

## Интерфейс модов (Mod-UI v1.4) и In-Game Mod Hub

Движок предоставляет четыре нативных UI-слоя в стиле Gothic (без HTML и без доступа к GPU из Luau):

1. **`CraftingMenu`** — автоматически открывается на станциях крафта (например, наковальня `BSANVIL`) для всех рецептов этой станции, рисует список рецептов, ингредиенты и вращающееся 3D-превью результата.
2. **`ModPanelMenu` (`tx:show_panel`)** — модальные декларативные окна (`360..980 × 240..680 px`, максимум `96` узлов, глубина дерева до `6`):
   - Раскладка и вывод (v1.1): `vstack`, `hstack`, `card`, `text`, `kv`, `bar`, `badge`, `button`, `item_preview` (3D-меш предмета), `image` (текстура из VFS/`content/`), `divider`, `spacer`.
   - Интерактивные контролы (v1.2): `tabs` (до 8 вкладок), `list` (до 48 строк, `1..12` видимых), `toggle`, `slider`, `input` (до 128 символов). Изменение любого контрола шлёт событие `modkit:panel_change` (`{ panel_id, control_id, kind, value, player }`), нажатие кнопки/действия — `modkit:panel_action` (`{ panel_id, action_id, player }`).
3. **`ModHudOverlay` (`tx:set_hud` / `tx:remove_hud`)** — постоянные неблокирующие HUD-виджеты в 8 безопасных якорях (`top_left`, `top_center`, `top_right`, `middle_left`, `middle_right`, `bottom_left`, `bottom_center`, `bottom_right`), ширина `120..420 px`, до `24` узлов на виджет, до `4` виджетов на мод и `12` всего.
4. **In-Game Mod Hub (`gothic:mod_hub`, `F11` / `Alt+M`)** и глобальный `ui.*`:
   - `ui.register_panel({ id, title, description?, category?, icon_item? })` — добавляет панель в каталог Mod Hub с живым 3D-превью предмета `icon_item` (до `8` на мод / `48` всего).
   - `ui.register_setting({ id, label, kind = "toggle"|"slider"|"choice", default, min?, max?, step?, options? })` и `ui.get_setting(id)` — декларативные настройки в вкладке **Settings & Keys** Mod Hub, сохраняются в `ModState` под ключом `cfg:<id>` без изменения формата сейва (до `16` на мод / `96` всего; при смене шлют `modkit:setting_changed`).
   - `ui.register_hotkey({ id, label, default_key?, panel_id? })` — переназначаемая клавиша в `ModState` (`hotkey:<id>`, до `6` на мод / `24` всего). При нажатии шлёт `modkit:hotkey` и, если задан `panel_id`, сама открывает/закрывает панель.
   - **Разрешённый пул из 24 бесконфликтных клавиш:** `F6`–`F10`, `Alt+1`–`Alt+9`, `Alt+G`, `Alt+H`, `Alt+J`, `Alt+K`, `Alt+L`, `Alt+N`, `Alt+P`, `Alt+R`, `Alt+U`, `Alt+Y`.

> Пишите строки UI в UTF-8. Движок рисует знакомые буквы оригинальным шрифтом Gothic и использует запасной атлас для недостающих, включая `Ёё«»—…№`. Редкий символ вне обоих атласов получит глиф замены. Значение строки в скрипте сохраняется.

---

## Визуальные ассеты (`content/`)

Необязательная папка `<mod_id>/content/` автоматически монтируется поверх базовой VFS в порядке загрузки модов (более поздний мод перекрывает более ранний). Поддерживаются современные открытые форматы:
- `content/textures/*.dds` / `.png` / `materials.json` (PBR albedo/normal/ORM);
- `content/meshes/*.glb`;
- `content/models/`, `content/audio/`.

Оригинальные проприетарные форматы Gothic (`.vdf`, `.zen`, `.dat`, `.bik`, `.mrm`, `.mdm`, `.man`, `.mdh`, `.mms`, `.tex`, `.sgt`, `.dls`), а также `.sav` и `.blend` **запрещены** к упаковке в `.gmod` (и проверяются `gothic-mod pack` / `verify`).

---

## Отладка, тестирование и приёмка

1. **Статическая проверка и headless-тест:**
   ```bash
   python3 scripts/gothic_mod.py validate ./my_mods
   python3 scripts/gothic_mod.py check ./my_mods
   python3 scripts/gothic_mod.py test ./my_mods
   ```
2. **Инспекция сохранений с данными модов:**
   ```bash
   python3 scripts/gothic_mod.py inspect-save ~/.local/share/OpenGothic/save_slot_1.sav --json
   ```
3. **Горячая перезагрузка в игре:**
   - Консоль Marvin (`B` → `MARVIN` → `B`, затем `F2`): `mod list`, `mod reload`, `mod panel <id>`, `mod craft <recipe_id>`, `mod hub`, `mod disable <id>`, `mod enable <id>`.
4. **Автоматическая визуальная приёмка со скриншотами:**
   ```bash
   python3 scripts/check_modkit_ui.py --host local --no-build
   ```
   Скрипт прогоняет детерминированные стенды (`modkit-crafting-ui`, `modkit-save-mismatch-ui`, `modkit-ui-v11`, `modkit-ui-v12`, `modkit-mod-hub`) и сохраняет PNG-скриншоты в `.bench-out/modkit-ui/`.

---

## Упаковка `.gmod` и публикация в GitHub Mod Store

### 1. Соберите и проверьте детерминированный `.gmod`

```bash
python3 scripts/gothic_mod.py pack ./my_mods/my_alchemy ./dist/my_alchemy-1.0.0.gmod
python3 scripts/gothic_mod.py verify ./dist/my_alchemy-1.0.0.gmod
```

Команда выведет SHA-256 и размер в байтах. Повторная упаковка тех же исходников даёт побайтно идентичный архив и тот же `sha256`.

### 2. Опубликуйте релиз в своём репозитории на GitHub

Загрузите `my_alchemy-1.0.0.gmod` в GitHub Release вашего репозитория (например, тег `v1.0.0`) — получится прямая HTTPS-ссылка вида:
`https://github.com/<user>/<repo>/releases/download/v1.0.0/my_alchemy-1.0.0.gmod`.

### 3. Добавьте мод в официальный каталог GothicAI (через PR)

Откройте Pull Request в `kaifaty/GothicAI`, добавив запись в [`mods/community-catalog.json`](../mods/community-catalog.json):

```json
{
  "schema_version": 1,
  "mods": [
    {
      "id": "my_alchemy",
      "version": "1.0.0",
      "sdk_api": "^1.4",
      "title": "My Alchemy",
      "description": "Короткое описание мода для карточки в лаунчере.",
      "author": "YourName",
      "tags": ["alchemy", "crafting"],
      "dependencies": [],
      "load_after": [],
      "conflicts": [],
      "homepage": "https://github.com/<user>/<repo>",
      "url": "https://github.com/<user>/<repo>/releases/download/v1.0.0/my_alchemy-1.0.0.gmod",
      "sha256": "<64 lowercase hex chars>",
      "size_bytes": 12345
    }
  ]
}
```

Перед PR проверьте файл локально:

```bash
python3 scripts/gothic_mod.py validate-catalog mods/community-catalog.json
```

После слияния PR workflow [`.github/workflows/mods-catalog.yml`](../.github/workflows/mods-catalog.yml) автоматически пересоберёт и опубликует обновлённый `catalog.json` в скользящем релизе [`mods-catalog`](https://github.com/kaifaty/GothicAI/releases/tag/mods-catalog). Мод сразу появится у всех игроков в лаунчере во вкладке **Моды → Каталог (GitHub)** с проверкой SHA-256 и автоустановкой зависимостей.

### Свой альтернативный каталог на GitHub

Любой автор или сообщество может вести свой стор в отдельном репозитории: соберите релиз командой `python3 scripts/gothic_mod.py pack-catalog <папка_модов> dist --base-url "https://github.com/<owner>/<repo>/releases/download/mods-catalog"`, залейте `*.gmod` и `catalog.json` в релиз `mods-catalog` и укажите в настройке лаунчера `mods.catalog_url` адрес `github:<owner>/<repo>` (или `github:<owner>/<repo>@<tag>`).

---

## План и журнал

- **2026-11-28 — Phase 0–5 (ядро модкита):** архитектура на Luau, `ContentRegistry`, `ModHost` с песочницей и watchdog, атомарные транзакции, крафт `CraftingMenu`, квесты/диалоги/репутация/факты ИИ-NPC, хуки боя/заклинаний/лута/тултипов, стек `content/`, сейвы v58 + миграции, CLI `gothic_mod.py` ([архитектурный отчёт](../reports/engine/2026-11-28-modkit-architecture/README.md)).
- **2026-11-30 — Mod-UI v1.1–v1.4, In-Game Mod Hub, дистрибуция и GitHub Mod Store:**
  - Дерево виджетов `UiNode` (12 базовых + 5 интерактивных контролов) и постоянный `ModHudOverlay` ([v1.1](../reports/engine/2026-11-30-mod-ui-v1-1/README.md), [v1.2](../reports/engine/2026-11-30-mod-ui-v1-2/README.md)).
  - Встроенный Mod Hub (`gothic:mod_hub`, `F11` / `Alt+M`) и `ui.register_panel` ([v1.3](../reports/engine/2026-11-30-in-game-mod-hub/README.md)).
  - Настройки `ui.register_setting`, 24 бесконфликтных хоткея `ui.register_hotkey` в `ModState` и 3D `icon_item` в Mod Hub ([v1.4](../reports/engine/2026-11-30-mod-settings-hotkeys-hub-preview/README.md)).
  - Детерминированный `.gmod`, SHA-256, установка по URL, пересборка лаунчера ([дистрибуция](../reports/engine/2026-11-30-modkit-distribution/README.md)) и GitHub Mod Store ([стор](../reports/engine/2026-11-30-github-mod-store/README.md)).
- **2026-11-30 — SDK v2.0 и сборщик миров (`gothic-mod build-world`, Phase R2):**
  - Декларативные схемы `data/{worlds,npcs,mobs,spells,rules}.json`, транзакционные `tx:spawn_npc`/`despawn_npc`/`spawn_item`/`teleport`/`set_time`/`set_weather`/`set_camera_mode`/`play_sound`, запросы `query.entity_pos`/`entities_in_radius`/`time_of_day`/`world_id`/`level`/`rules`/`spell`/`npc_archetype`, события `modkit:world_loaded`/`zone_enter`/`zone_exit`/`npc_death`/`interact`/`level_up`/`tick` и read-only хуки `combat.formula` и `level.up`.
  - Конвейер `python3 scripts/gothic_mod.py build-world <scene.glb> --out <dir>` (`gothic-mod-runner --build-world` + запасной Python-режим): нарезка чанков `.glb`, проверка коллизий Jolt, запекание `navmesh.bin` через Recast/Detour, извлечение маркеров `START`/`WP_*`/`FP_*`/`ZONE_*`/`SPAWN_*`/`MOB_*`/`LIGHT_*` и генерация `data/worlds.json` ([план RPG-движка](../reports/engine/2026-11-30-standalone-rpg-engine/README.md)).
- **2026-11-30 — Полная защита границ host → Luau (#1881):** `ModHost::invokeProtected` оборачивает в один защищённый `lua_pcall` с watchdog подготовку аргументов, вызов коллбэка и raw-декодирование результатов (`lua_rawgetfield`/`lua_rawsetfield`/`lua_rawgeti`, строгие проверки `lua_type`), изолируя OOM при передаче данных и вредоносные `__index`-метаметоды.
- **2026-12-06 — Phase M2 (`base_gothic` как единый игровой пакет и `patches/*.json`):** `content-convert` выгружает `base_gothic` (`mod.json` `kind: "game"`, 19 `data/*.json`, единый `content/*` без симлинков и лишних копий); `ContentRegistry` расширен на все 17 доменов, канонические алиасы `gothic:*` ↔ `base_gothic:*`, патчи `patches/*.json` с учётом конфликтов в `ModHub`, рантайм-хуки на `Item`/`Npc`/`TradeDef`/`LootDef`/`Interactive`/`OU`/`SVM` и миграцию корневых модов при загрузке сохранений v57–v59 (`gothic-modkit-patches-contract`).
- **2026-12-07 — Phase M3 (декларативный системный UI `ui/*.json` и удаление `MENU.DAT` из рантайма):** `gothic-base-import` выгружает `base_gothic/ui/*.json`, `assets/engine-core/ui/*.json` задают слой 0, `ContentRegistry` и `ModUiRenderer` поддерживают `ui_screens`/`ui_themes`, `ItemGrid`, `SaveSlotList`, `DocumentView`, `DialogChoices`, `KeyBind` и UI-патчи `patches/*.json` без C++; все системные экраны и HUD переведены на `uiRegistry()`, `menudefinitions.cpp` исключён из `gothic-base-runtime` (`gothic-modkit-ui-contract`).
- **2026-12-08 — Phase M5a (декомпозиция предметов, рун и заклинаний `GameScript` → `rpg` + `scripts/{items,spells}.luau`):** `base_gothic` выгружает `data/{items,spells,statuses}.json` и `scripts/{items,spells}.luau` (`basegothic_effects.*`), `ModHost` поддерживает `"scripts"` и пер-ID хуки `item.{use_effect,equip,unequip}` / `spell.{mana,execute}` (`0` пробуждений watchdog на нехукнутых записях, `spell.mana ≤ 0.25 мс`), `ItemEffectRuntime` и `SpellRuntime` (`rpg_effects.*`) исполняют эффекты для `ModGameRules` и `GameScript` (`gothic-modkit-m5a-contract`).
- **2026-12-08 — Phase M5b (декларативные формулы боя, прогрессия, торговля, преступления и гильдии в `rpg`):** `base_gothic` выгружает полные `data/rules.json` и `data/factions.json` (`basegothic_rules.*`: `combat_formula`, `progression`, `trade`, `crime`, `transfer`, `guild_config`, 66 `guilds`, `attitudes`, `monster_attitudes`), добавлен домен патчей `"guilds"` с сохранением `modAttitudeOverrides` поверх `B_INITMONSTERATTITUDES` и наследованием `GIL_PUBLIC` от `GIL_HUMAN` на `freeze()`, `trade.quote` переведён на строгий read-only бюджет `≤ 0.25 мс` (`FlagTradeQuoteHook`), а `ModGameRules`, `DamageCalculator` и `GameScript` делегируют вычисления в общий слой `RpgRules` (`rpg_rules.*`, `gothic-modkit-m5b-contract`).
- **2026-12-09 — Phase M5c (декларативные распорядки, восприятия и бытовые активности в `rpg`):** `base_gothic` выгружает `data/activities.json` и расширенные `data/routines.json`, `ContentRegistry` валидирует и патчит `activities`/`routines`, `ModHost` добавляет пер-состояния хуки `routine.enter`/`routine.exit`, а `RpgRoutineRuntime` (`rpg_routines.*`) обслуживает автономный ИИ NPC и распорядки без `GameScript` (`gothic-modkit-m5c-contract`).
- **2026-12-09 — Phase M5d (декларативный сюжет, квесты, диалоги, главы и триггеры в `rpg`):** `base_gothic` выгружает `data/{quests,dialogs,chapters,triggers}.json` (`basegothic_story.*`, включая `close_on_chapter`/`close_exclude_guilds`, `trade`, главы 1–6 и `StockStoryPrograms` + триггеры первого входа), `ContentRegistry` добавляет домены и Pass 2 патчи `chapters`/`triggers` и расширенные `quests`/`dialogs` (`contentregistry_{story,patch_story}.cpp`), чистый `rpg`-рантайм `RpgStoryRuntime` (`rpg_story.*`, `rpg_story_host.cpp`) хранит состояние сюжета в `ModStateStore` (`mods/state/__story.json`, `mods/once.json`, `mods/quests.json`) без смены формата v59, `ModHost` добавляет `dialog.{can_show,choices,exec}`, `chapter.enter`, `trigger.fire`, `quest.changed`, `query.{chapter,flag,knows_dialog,string}` и `tx:{set_flag,add_flag,set_chapter,mark_dialog_known,fire_trigger,play_dialog_line}`, а `GameSession`/`GameScript`/`DialogMenu` подключают хуки, подвыборы, `openTrade`/`endDialog`, синхронизацию `KAPITEL` и отмену `chapter.enter` до мутации (`gothic-modkit-m5d-contract`).
- **2026-12-05.** Сохранения v59 записывают игровой текст в UTF-8. При чтении v57 и v58 движок сверяет заголовки и строки журнала с сохранёнными квестами модов, чтобы сохранить их исходный UTF-8. Остальной текст штатного журнала декодируется из Windows-1251. [Устройство сохранений](map/engine-streaming.md)
