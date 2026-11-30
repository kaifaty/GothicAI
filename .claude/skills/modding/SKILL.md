---
name: modding
description: Designing, building, debugging, visually verifying, and packaging GothicAI Luau mods (SDK v1.4) and GitHub Mod Store entries. Covers mod.json manifests, Data Stage Pass 1/Pass 2 (items, recipes, quests, dialogs, factions, patches), sandboxed Luau scripts (world.transaction, hooks, events, timers, ModState + migrations), Mod-UI v1.4 (CraftingMenu, ModPanelMenu, ModHudOverlay, In-Game Mod Hub panels/settings/hotkeys), content/ VFS assets, gothic-mod CLI, screenshot verification, and .gmod publishing to GitHub Releases / mods/community-catalog.json. Use whenever creating, editing, debugging, testing, or publishing a GothicAI mod — also in Russian (мод, моддинг, модкит, написать мод, создать мод, собрать gmod, каталог модов, плагин для готики, рецепты крафта, панель мода, HUD мода).
---

# Создание и проверка модов GothicAI (SDK v1.4)

Этот скилл описывает полный цикл разработки мода для GothicAI от замысла до проверенного `.gmod`-пакета и публикации в GitHub-каталог. Опирайся на актуальный справочник [`docs/modding.md`](../../../docs/modding.md), правила [`mods/AGENTS.md`](../../../mods/AGENTS.md) и типы [`sdk/v1/gothic_sdk.d.luau`](../../../sdk/v1/gothic_sdk.d.luau).

## 1. Сверка задачи с возможностями SDK v1.4

Перед написанием кода проверь, какой слой SDK решает задачу без правок C++:

- **Новые предметы, оружие, расходники, рецепты на станциях (`BSANVIL`, `ALCHEMY`, `LAB`, `STOVE`):** `data/items.json` + `data/recipes.json` (Data Stage Pass 1). `CraftingMenu` с 3D-превью подхватит рецепты автоматически.
- **Правки баланса или чужих рецептов:** `patches/*.json` (`merge`, `add_ingredient`, `remove_ingredient` — Data Stage Pass 2) + `dependencies` или `load_after` в `mod.json`.
- **Квесты, диалоги с ванильными NPC и реакция ИИ-NPC:** `data/quests.json` + `data/dialogs.json` + `tx:quest_start/entry/status`, `tx:modify_reputation`, `tx:emit_fact` (работает и с ИИ-сервером, и при `GOTHIC_AI=0`).
- **Бой, магия, лут, торговля, тултипы, использование предметов:** `hooks.register` (`damage.calculate`, `spell.cast`, `loot.roll`, `trade.quote`, `item.tooltip`, `item.use`, `recipe.can_craft`, `recipe.compute_props`, `dialog.can_show`).
- **Пользовательский интерфейс и настройки:**
  - модальные панели: `tx:show_panel` (17 типов узлов `UiNode`, `tabs`/`list`/`toggle`/`slider`/`input`, до 96 узлов, глубина до 6);
  - постоянный HUD: `tx:set_hud` / `tx:remove_hud` (8 якорей, до 24 узлов на виджет, до 4 виджетов на мод);
  - интеграция в **Mod Hub (`F11` / `Alt+M`)**: `ui.register_panel` (с 3D `icon_item`), `ui.register_setting` (`toggle`/`slider`/`choice` в `ModState`), `ui.register_hotkey` (24 бесконфликтные клавиши в `ModState`).
- **Визуальные ассеты поверх VFS:** `content/` (`.dds`/`.png`, `materials.json`, `.glb`, `.wav`/`.ogg`). Проприетарные форматы Gothic (`.vdf`, `.zen`, `.dat`, `.mrm`, `.tex`, `.sav`, `.blend`) запрещены.

Если запрошенная механика требует нового хука или API движка, которого нет в `sdk/v1/gothic_sdk.d.luau`, остановись и обсуди расширение SDK с пользователем, вместо того чтобы придумывать несуществующие вызовы.

## 2. Каркас и соглашения

1. Создай скелет или открой существующий каталог мода:
   ```bash
   python3 scripts/gothic_mod.py new <mod_id> --dir <parent_dir>
   ```
2. Соблюдай жёсткие инварианты:
   - **`<mod_id>`** — `^[a-z][a-z0-9_]{0,63}$`. Все ID сущностей, панелей, HUD, настроек, хоткеев и пользовательских событий начинай с `<mod_id>:`.
   - **Шрифт Gothic (CP1251):** никогда не пиши длинное тире `—` (`U+2014`), «умные» кавычки или эмодзи в строках, которые выводятся в игровом UI (`title`, `label`, `text`, `toast`, `description` панелей/настроек/диалогов). Используй ASCII `-`.
   - **Песочница и бюджеты:** память ≤ `8 МиБ`, обычный коллбэк ≤ `2.0 мс`, read-only хуки (`damage.calculate`, `spell.cast`, `item.tooltip`) ≤ `0.25 мс`. Внутри read-only хуков **нельзя** вызывать `world.transaction` или `state.set` — выноси мутации (охлаждение клинка, износ, счётчики, тосты) в события `modkit:combat_hit` / `modkit:spell_cast`.
   - **Транзакции и состояние:** любые изменения мира делай только внутри `world.transaction(function(tx) ... end)`. В `ModState` (`state.set`/`tx:set_state`) сохраняй только скаляры (`number | boolean | string`). Не пиши руками в ключи `cfg:*` и `hotkey:*` — ими управляет `ui.*`.
   - **Идемпотентность `mod reload`:** все вызовы `hooks.register`, `events.on`, `ui.register_panel`, `ui.register_setting`, `ui.register_hotkey` размещай на верхнем уровне `scripts/main.luau`. При изменении формата сохраняемых ключей повышай `state_schema` в `mod.json` и добавляй `scripts/migrations.luau`.

## 3. Проверенные шаблоны (из `mods/examples/`)

Перед написанием с нуля сверяйся с рабочими эталонами в репозитории:
- Крафт, патчи, свойства экземпляров и `migrations.luau`: [`mods/examples/ember_smithing/`](../../../mods/examples/ember_smithing/)
- Межмодовое взаимодействие и `trade.quote`: [`mods/examples/guild_renown/`](../../../mods/examples/guild_renown/)
- Квесты, диалоги NPC, репутация и факты для ИИ-NPC: [`mods/examples/forge_trial/`](../../../mods/examples/forge_trial/)
- Боевые/магические хуки, тултипы, 3-вкладочная панель Mod-UI v1.4, HUD, настройки и хоткей: [`mods/examples/ember_combat/`](../../../mods/examples/ember_combat/)

## 4. Обязательная проверка перед сдачей

Выполняй проверки по нарастающей — не пропускай шаги:

1. **Статическая валидация манифеста, JSON и скриптов:**
   ```bash
   python3 scripts/gothic_mod.py validate <mods_dir>
   ```
2. **Полная headless-проверка с C++ раннером (`gothic-mod-runner`):**
   ```bash
   python3 scripts/gothic_mod.py check <mods_dir>
   ```
   Проверь, что нет ошибок загрузки, конфликтов, нарушений namespace и fault'ов при старте.
3. **Проверка в живой игре и скриншоты (для любого мода с UI, крафтом или ассетами):**
   - Для изменений встроенных примеров или Mod-UI прогони `python3 scripts/check_modkit_ui.py --host local --no-build` и **глазами проверь полученные PNG** в `.bench-out/modkit-ui/` (читаемость текста, отсутствие битых глифов CP1251, верстка, 3D-превью, отсутствие перекрытий).
   - Для нового мода проверь загрузку в игре с `--mods <mods_dir>`, открытие панели через Mod Hub (`F11` / `Alt+M`) и `mod reload` без ошибок в логе.
4. **Проверка упаковки `.gmod`:**
   ```bash
   python3 scripts/gothic_mod.py pack <mods_dir>/<mod_id> /tmp/<mod_id>-<version>.gmod
   python3 scripts/gothic_mod.py verify /tmp/<mod_id>-<version>.gmod
   ```

## 5. Публикация в GitHub Mod Store (если нужно)

1. Получи `sha256` и размер в байтах из вывода `gothic-mod pack` / `verify`.
2. Если публикуешь сторонний мод в официальный каталог GothicAI, добавь объект в [`mods/community-catalog.json`](../../../mods/community-catalog.json) с прямой `https://` ссылкой на GitHub Release `.gmod`, `sha256`, `size_bytes`, `dependencies` и проверь:
   ```bash
   python3 scripts/gothic_mod.py validate-catalog mods/community-catalog.json
   ```
3. Если собираешь отдельный стор в другом репозитории:
   ```bash
   python3 scripts/gothic_mod.py pack-catalog <mods_dir> dist \
     --base-url "https://github.com/<owner>/<repo>/releases/download/mods-catalog"
   python3 scripts/gothic_mod.py validate-catalog dist/catalog.json
   ```
   После загрузки `dist/*.gmod` и `dist/catalog.json` в релиз `mods-catalog` стор подключается в лаунчере адресом `github:<owner>/<repo>`.
