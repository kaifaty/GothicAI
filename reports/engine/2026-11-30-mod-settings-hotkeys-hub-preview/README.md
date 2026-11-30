# Mod-UI v1.4 (SDK v1.4.0): настройки и хоткеи модов в `ModState` + 3D-превью в Mod Hub

Дата: 2026-11-30
Область: `OpenGothic/common/modkit`, `OpenGothic/common/mainwindow.cpp`, `mods/examples`, `sdk/v1`

## 1. Цель и эталон с числами

После появления Mod Hub (`gothic:mod_hub`, `PR #1901`) игрок может открывать панели модов через `F11 / Alt+M`, но:
- каждый мод вынужден вручную собирать UI даже ради 2–3 простых настроек, а привязать панель или действие мода к своей горячей клавише вообще нельзя;
- карточка панели в Mod Hub показывает только текст без визуального якоря (3D-предмета).

**Цель:** расширить SDK до **`v1.4.0`** тремя связанными возможностями без дублирования UI-рендерера и без смены формата сейвов (`v58`):
1. **3D-превью в Mod Hub:** необязательное поле `icon_item` (канонический `item_id`, например `ember_smithing:ember_blade` или `base_gothic:itmi_gold`) в `ui.register_panel(spec)` — Mod Hub рисует вращающийся 3D-предмет (`UiNodeKind::ItemPreview`, `112×112`) прямо в карточке панели.
2. **Декларативные настройки в `ModState`:** `ui.register_setting(spec)` (`toggle`, `slider`, `choice`) и `ui.get_setting(id)`. Значения хранятся в `ModStateStore` под ключами `cfg:<id>`, автоматически сохраняются в сейве `v58` и переживают `mod reload`. При изменении в новой вкладке **Settings & Keys** Mod Hub движок шлёт событие `modkit:setting_changed`.
3. **Пользовательские хоткеи модов:** `ui.register_hotkey(spec)` (`id`, `label`, `description?`, `default_key?`, `panel_id?`) с хранением в `ModStateStore` (`hotkey:<id>`).

**Эталонные числа и лимиты:**
- `MaxSettingsPerMod = 16`, `MaxSettingsTotal = 96`; `MaxHotkeysPerMod = 6`, `MaxHotkeysTotal = 24`.
- **Безопасный пул клавиш (24 свободные клавиши, гарантированно без конфликта с управлением Gothic II, консолью Marvin, голосом `T` и Mod Hub `F11 / Alt+M`):**
  - `F6`, `F7`, `F8`, `F9`, `F10`
  - `Alt+1` .. `Alt+9`
  - `Alt+G`, `Alt+H`, `Alt+J`, `Alt+K`, `Alt+L`, `Alt+N`, `Alt+P`, `Alt+R`, `Alt+U`, `Alt+Y`
- Автозащита от коллизий: если `default_key` уже занят другим активным модом, второй мод стартует без привязки (`""`), а переключение клавиши в Mod Hub выбирает только свободные клавиши пула.
- Формат сейва остаётся `v58` (никакой поломки старых сейвов).

## 2. Как это решают другие и их ловушки

| Система | Подход | Ловушка | Наше решение |
|---|---|---|---|
| **Skyrim MCM** | Моды описывают настройки скриптом, сами хранят их и биндят любые DX-сканкоды | Конфликты биндов с инвентарём/боем и между модами; рассинхрон состояния после перезагрузки скриптов | Закрытый пул из 24 безопасных клавиш, автоматическая проверка коллизий между модами, единое хранилище `ModStateStore` (`cfg:*` / `hotkey:*`) |
| **Factorio Mod Settings** | Декларативная схема (`bool`, `int/double`, `string-setting`) с автогенерируемым экраном и кнопкой Reset | Отдельный UI-виджет для каждого экрана настроек | Вкладка **Settings & Keys** в `gothic:mod_hub` собирается из тех же узлов `ModPanelMenu` v1.2 (`Toggle`, `Slider`, `Tabs`, `Button`, `Badge`, `KeyValue`) |
| **3D-иконки в каталогах** | Предварительно отрендеренные PNG-атласы | Лишние ассеты, устаревающие при замене меша модом | Живой `UiNodeKind::ItemPreview` поверх `ContentRegistry` + `Item::drawInventoryRecord` (работает и для мод-предметов, и для `base_gothic:*`) |

## 3. Пробелы движка, которые закрываем

1. `OpenGothic/common/modkit/modui.h`: `iconItem` в `RegisteredPanelDef`, `ModSettingKind`, `RegisteredSettingDef`, `RegisteredHotkeyDef`, `allowedModHotkeys()` / `isAllowedModHotkey()` и лимиты в `UiLimits`.
2. `OpenGothic/common/modkit/modhub.cpp` + `modhost.{h,cpp}` + `modhost_internal.h`: биндинги `ui.register_setting`, `ui.get_setting`, `ui.register_hotkey`; 3-вкладочный Mod Hub (`Panels` с 3D `ItemPreview`, `Settings & Keys` с `Reset Defaults`, `Loaded Mods`); `ModHost::dispatchHotkey(...)` с поддержкой переключения панели и события `modkit:hotkey`.
3. `OpenGothic/common/mainwindow.cpp`: трансляция безопасных `Tempest::KeyEvent` в `ModHost::dispatchHotkey(...)`.
4. `OpenGothic/common/testbench_exec.cpp`: команда `modui hotkey <key>` для автопроверки запуска панели по хоткею.
5. `OpenGothic/common/modkit/sdkschema.h` (`v1.4.0`) + перегенерация `sdk/v1/` + примеры в `mods/examples/ember_combat` (`icon_item`, `auto_hud`, `forge_target`, хоткей `F6`) и `mods/examples/guild_renown` (`icon_item`, `discount_alerts`, хоткей `F7`).

## 4. Критерии приёмки

1. **C++-контракты (`gothic-modkit-phase2/4/5-contract`):**
   - `ui.register_panel` с `icon_item` (в `buildModHubPanel` появляется `UiNodeKind::ItemPreview`), лимиты и namespace для `register_setting` / `register_hotkey`.
   - Сохранение настроек и хоткеев в `ModStateStore` через `reloadScripts`, событие `modkit:setting_changed`, сброс `reset_settings`.
   - Защита от коллизии `default_key` между двумя модами, перебор свободных клавиш `hk_cycle:*` / сброс `hk_clear:*`, срабатывание `dispatchHotkey` (открытие и закрытие панели + `modkit:hotkey`).
   - Паритет `sdk/v1/` (`ApiVersion = "1.4.0"`).
2. **Визуальные скриншоты (`python3 scripts/check_modkit_ui.py`):**
   - `mod_hub_panels.png` — Mod Hub с вращающимся 3D-превью Ember Blade (`preview_draws > 0` подтверждается `modui panel-status require-preview`) и бейджем хоткея `F6`.
   - `mod_hub_settings.png` — новая вкладка **Settings & Keys** с настройками и хоткеем `ember_combat`.
   - Открытие `Forgemaster Codex` напрямую через `modui hotkey F6` (без Mod Hub и консоли) + все прежние скриншоты без регрессий (итого 11 скриншотов).
3. **Слои и техдолг:** `0` новых нарушений в `engine_layers.py` и `debt.py`.
