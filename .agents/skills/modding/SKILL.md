---
name: modding
description: Разработка и проверка модов GothicAI на Luau, включая данные, патчи, HUD и панели. Сборка .gmod и ведение каталога модов.
---

# Создание и проверка модов GothicAI (SDK v1.4)

Начни с [правил модов](../../../mods/AGENTS.md). Возможности SDK сверяй по [справочнику](../../../docs/modding.md) и [типам Luau](../../../sdk/v1/gothic_sdk.d.luau). Для работы только с каталогом перейди к разделу 5 и проверкам каталога.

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

Если SDK не поддерживает механику, укажи недостающий хук или API и согласуй расширение до правок движка. Заверши независимые части мода.

## 2. Каркас и состояние

Для нового мода выполни `python3 scripts/gothic_mod.py new <mod_id> --dir <parent_dir>`. Формат `mod_id` — `^[a-z][a-z0-9_]{0,63}$`. Соблюдай правила префиксов, регистрации при `mod reload` и хранения состояния из `mods/AGENTS.md`.

Меняй мир только в `world.transaction(function(tx) ... end)`. При смене формата сохраняемых ключей повысь `state_schema` в `mod.json` и добавь `scripts/migrations.luau`. Бюджеты песочницы — 8 МиБ на мод, 2 мс на обычный коллбэк, 0,25 мс на синхронный [read-only хук](../../../docs/modding.md#жёсткие-бюджеты-безопасности-modhostconfig).

## 3. Проверенные шаблоны (из `mods/examples/`)

Перед написанием с нуля сверяйся с рабочими эталонами в репозитории:
- Крафт, патчи, свойства экземпляров и `migrations.luau`: [`mods/examples/ember_smithing/`](../../../mods/examples/ember_smithing/)
- Межмодовое взаимодействие и `trade.quote`: [`mods/examples/guild_renown/`](../../../mods/examples/guild_renown/)
- Квесты, диалоги NPC, репутация и факты для ИИ-NPC: [`mods/examples/forge_trial/`](../../../mods/examples/forge_trial/)
- Боевые/магические хуки, тултипы, 3-вкладочная панель Mod-UI v1.4, HUD, настройки и хоткей: [`mods/examples/ember_combat/`](../../../mods/examples/ember_combat/)

## 4. Обязательная проверка перед сдачей

1. Запусти `python3 scripts/gothic_mod.py validate <mods_dir>` и `python3 scripts/gothic_mod.py check <mods_dir>`. Проверь загрузку, пространства имён и конфликты.
2. Убедись, что отработал `gothic-mod-runner`. Строка `static manifest/data check` означает, что C++-проверку пропустили даже при коде 0. Укажи готовый бинарник через `GOTHIC_MOD_RUNNER` или собери цель `gothic-mod-runner` и повтори проверку. `check` также запускает `luau-analyze` при наличии анализатора, типов и скриптов.
3. **Проверка в живой игре и скриншоты (для любого мода с UI, крафтом или ассетами):**
   - Для изменений встроенных примеров или Mod-UI прогони `python3 scripts/check_modkit_ui.py --host local --no-build` и **глазами проверь полученные PNG** в `.bench-out/modkit-ui/` (читаемость текста, отображение знаков UTF-8, верстка, 3D-превью, отсутствие перекрытий).
   - Для нового мода проверь загрузку в игре с `--mods <mods_dir>`, открытие панели через Mod Hub (`F11` / `Alt+M`) и `mod reload` без ошибок в логе.
4. **Проверка упаковки `.gmod`:**
   ```bash
   python3 scripts/gothic_mod.py pack <mods_dir>/<mod_id> /tmp/<mod_id>-<version>.gmod
   python3 scripts/gothic_mod.py verify /tmp/<mod_id>-<version>.gmod
   ```

## 5. Каталог и публикация в GitHub Mod Store

Публикуй релиз только по явной просьбе. Для обновления каталога используй данные проверенного пакета.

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
