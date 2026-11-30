# In-Game Mod Hub и регистрация панелей (`ui.register_panel`, SDK v1.3)

Дата: 2026-11-30
Область: `OpenGothic/common/modkit/` (слой `rpg`), `OpenGothic/common/ui/` (слой `gothic`), `sdk/v1/`, `mods/examples/{ember_combat,guild_renown}/`

## 1. Цель и эталон с числами

После Mod-UI v1.1/v1.2 (`PR #1899`, `PR #1900`) моды умеют строить полноценные многовкладочные экраны с 3D-превью и интерактивными контролами, но игрок **не может открыть их без чит-консоли Marvin** (`F2` → `mod panel <id>`). Также в самой игре нет обзора загруженных модов, их ошибок, памяти, включения/отключения и быстрой перезагрузки скриптов.

**Цель:** дать игрокам единый **In-Game Mod Hub (`gothic:mod_hub`)**, открываемый по `F11` (или `Alt+M`, и заметной кнопкой `Mods (F11)` в меню паузы при активных модах), а модам — декларативную регистрацию их панелей `ui.register_panel(...)` в SDK `v1.3.0`.

**Эталонные числа и ограничения:**
- Максимум `8` зарегистрированных панелей на один мод и `48` панелей всего в каталоге `ModHost::registeredPanels()`.
- Проверка namespace: `ui.register_panel` автоматически добавляет префикс `<mod_id>:` к короткому `id` и отклоняет регистрацию в чужом namespace.
- При `mod reload` каталог зарегистрированных панелей пересобирается чисто из свежих `lua_State` без висячих записей; при `mod disable <id>` панели отключённого мода скрываются из вкладки **Panels**.
- Ноль дублирования UI-кода: `ModHub` собирает обычный `modkit::PanelSpec` (`id = "gothic:mod_hub"`) и рендерится тем же `ModPanelMenu` v1.2!

## 2. Как это решают другие и их ловушки

| Система | Подход | Ловушка | Наше решение |
|---|---|---|---|
| **Skyrim MCM (Mod Configuration Menu)** | Моды регистрируют меню в общем списке в меню паузы | Медленный опрос Papyrus, задержка появления пунктов после загрузки сейва | Синхронная регистрация `ui.register_panel(...)` на этапе загрузки скрипта мода — список готов мгновенно на кадре 1 |
| **Factorio / Minecraft Mod Menu** | Отдельный экран списка модов + отдельные кнопки/хоткеи на каждый мод | Конфликты горячих клавиш между модами и с игровыми биндами | Один гарантированно свободный глобальный хоткей (`F11` / `Alt+M`) + кнопка в меню паузы (`Esc`) открывают единый каталог всех панелей с поиском |
| **Правка `MENU.DAT` паузы** | Инъекция нового пункта прямо в бинарный `MENU_MAIN` | Ломает геометрию в русской/английской/немецкой локализациях и сторонних шрифтах | Не трогаем `MENU_MAIN`; рисуем аккуратную нативную кнопку `Mods (F11)` в нижнем правом углу паузы только когда `world && modHost->hasMods()` |

## 3. Возможности и пробелы нашего движка (по коду)

- **Что уже есть:** `ModPanelMenu` v1.2 с `tabs`, `input`, `list`, `card`, `badge`, `button`, `kv`, `bar`, плюс `ModHost::statuses()`, `ModHost::setModEnabled()`, `ModHost::reloadScripts()`, `ModHost::dispatchOpenPanel()`.
- **Пробелы, которые закрываем:**
  1. Добавить `RegisteredPanelDef` в `common/modkit/modui.h` и глобал `ui.register_panel(spec)` в `ModHost` (`modhost.h`, `modhost.cpp`, `modhost_phase4.cpp`), с методом `ModHost::registeredPanels()`.
  2. Создать лёгкий контроллер `common/modkit/modhub.{h,cpp}` (слой `rpg` — можно тестировать прямо в headless C++ контрактах!), который строит `PanelSpec` для `gothic:mod_hub` (2 вкладки: **Panels** с поиском, списком, карточкой и кнопкой **Open Panel**; **Loaded Mods** со списком модов, памятью, ошибками, **Enable/Disable** и **Reload Scripts**) и обрабатывает `panel_change` / `panel_action` для `gothic:mod_hub`.
  3. Подключить `F11` / `Alt+M` в `MainWindow::keyDownEvent`, кнопку `Mods (F11)` в `GameMenu` (при открытом `MENU_MAIN` в игре с модами) и стендовую команду `modui hub-open` в `testbench_exec.cpp`.
  4. Зарегистрировать панели в `mods/examples/ember_combat` (`Forgemaster Codex`) и `mods/examples/guild_renown` (`Smiths Guild Ledger`), перегенерировать `sdk/v1/` (`v1.3.0`).

## 4. Критерии приёмки

1. **C++-контракты (`gothic-modkit-phase2/4/5-contract`)**:
   - `ui.register_panel`: авто-префикс namespace, отказ для чужого namespace, лимит `8` панелей на мод, скрытие при `setModEnabled(id, false)`, обновление при `reloadScripts`.
   - Headless `ModHub`: сборка `gothic:mod_hub` с 2 вкладками, фильтрация поиском, переход в панель мода (`open_selected_panel` → открывает `ember_combat:smith_codex`), переключение на вкладку `mods`, `toggle_mod` и `reload_scripts`.
   - Паритет `sdk/v1/` (`ApiVersion = "1.3.0"`).
2. **Визуальные скриншоты (`python3 scripts/check_modkit_ui.py`)**:
   - `mod_hub_panels.png` — открытый через `modui hub-open` Mod Hub на вкладке **Panels** с 2 панелями (`Forgemaster Codex` и `Smiths Guild Ledger`), карточкой описания и кнопкой **Open Panel**.
   - `mod_hub_mods.png` — вкладка **Loaded Mods** со списком всех 4 загруженных модов, статусами `[ON]`, памятью, карточкой выбранного мода и кнопками **Disable Mod** / **Reload Scripts**.
   - Переход из Mod Hub (`modui panel-action open_selected`) прямо в `Forgemaster Codex` + все прежние 8 скриншотов без регрессий.
3. **Слои и техдолг**: `0` новых нарушений в `engine_layers.py` и `debt.py`.
