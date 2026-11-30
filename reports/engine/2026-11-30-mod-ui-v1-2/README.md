# Mod-UI v1.2: интерактивные контролы (`tabs`, `list`, `toggle`, `slider`, `input`)

Дата: 2026-11-30
Область: `OpenGothic/common/modkit/` (слой `rpg`), `OpenGothic/common/ui/` (слой `gothic`), `sdk/v1/`, `mods/examples/ember_combat/`

## 1. Цель и эталон с числами

В Mod-UI v1.1 (`PR #1899`) моды получили декларативное дерево отображения (`vstack`, `hstack`, `card`, `text`, `kv`, `bar`, `badge`, `button`, `item_preview`, `image`, `divider`, `spacer`) и постоянный `ModHudOverlay`. Но из интерактивности оставались только кнопки (`button` / `actions`), поэтому моды не могли делать вкладки, списки с выбором, переключатели, ползунки настроек и текстовый поиск/подпись.

**Цель Mod-UI v1.2:** добавить 5 типовых интерактивных контролов в `UiNode` и единое событие изменения значения `modkit:panel_change` — с полным управлением мышью и клавиатурой, жёсткими квотами и 100% обратной совместимостью со сценариями v1.0/v1.1.

**Эталонные числа и лимиты:**
- **Новые контролы**: `tabs` (`≤ 8` вкладок), `list` (`≤ 48` строк, видимое окно `1..12`), `toggle` (`boolean`), `slider` (квантование по `step`, кламп `[min, max]`), `input` (`max_length` `1..128`, по умолчанию `64`).
- **Защита от спама Luau**:
  - `input` держит черновик в `ModPanelMenu` и отправляет `modkit:panel_change` только на `Enter` или потерю фокуса (а не на каждый символ).
  - `slider` квантует перетаскивание по `step` и отправляет `modkit:panel_change` только при фактической смене квантованного значения.
- **Изоляция HUD**: `sanitizeHudSpec` отбрасывает все 5 новых контролов в HUD-виджетах (HUD остаётся строго неинтерактивным).

## 2. Как это решают другие и их ловушки

| Система | Подход | Ловушка | Наше решение в Mod-UI v1.2 |
|---|---|---|---|
| **Factorio `LuaGuiElement`** | Отдельные события `on_gui_checked_state_changed`, `on_gui_value_changed`, `on_gui_text_changed`, `on_gui_selection_state_changed` | Раздувает API и порождает гонки, если мод меняет текст на каждом нажатии клавиши | Единое событие `modkit:panel_change` с `{ panel_id, control_id, kind, value, player }`; коммит текста на `Enter`/blur, квантование `slider` |
| **Dear ImGui / SkyUI MCM** | Перехват фокуса текста и конфликт с `Esc` / игровыми клавишами (`W/A/S/D`, `I`) | Нажатие `W` или `I` в поле ввода двигает героя или открывает инвентарь; `Esc` закрывает всё окно вместо выхода из ввода | В режиме редактирования `input` `ModPanelMenu` поглощает все печатные символы (`e.code`), первый `Esc` снимает фокус с поля (коммитит/отменяет), второй `Esc` закрывает панель |
| **OpenMW UI** | Вручную собранные полосы прокрутки и координаты хитбоксов | Расхождение между отрисованной геометрией и hit-test при скролле панели | `ModUiRenderer` собирает `ControlHit` прямо в `paintNode` с учётом `clipTop..clipBottom` — hit-test на 100% совпадает с тем, что нарисовано |

## 3. Возможности и пробелы нашего движка (по коду)

- **Что уже есть:**
  - `Tempest::KeyEvent` отдаёт `e.code` (Unicode codepoint), `K_Back`, `K_Delete`, `K_Return`, `K_ESCAPE`, `K_Left`/`K_Right`/`K_Up`/`K_Down`, а `ModPanelMenu` уже перехватывает `keyDownEvent`/`keyRepeatEvent`/`mouseDownEvent`/`mouseMoveEvent`/`mouseWheelEvent`.
  - `ModUiRenderer` уже делает двухпроходную вёрстку и собирает `ButtonHit` при отрисовке.
  - `ItemPropValue` (`int64_t | double | bool | std::string`) уже используется в `ModEvent::payload`, поэтому `modkit:panel_change` без новых типов передаёт `string`, `boolean` и `number`.
- **Пробелы, которые закрываем:**
  1. Расширить `UiNodeKind` и `UiNode` в `common/modkit/modui.h` (поля `options`, `selected`, `checked`, `minVal`, `maxVal`, `step`, `numValue`, `unit`, `placeholder`, `maxLength`, `maxVisible`) + санитайзер.
  2. Добавить `ModHost::dispatchPanelChange(...)` и парсинг новых полей в `modhost_phase4.cpp`.
  3. Обобщить `ButtonHit` -> `ControlHit` в `ModUiRenderer`, добавить отрисовку `tabs`, `list`, `toggle`, `slider`, `input` и обработку drag/click/typing в `ModPanelMenu` (`mouseDragEvent`/`mouseUpEvent`, `editingInputId`, `draftInputText`, `draggingSliderId`).
  4. Добавить стендовую команду `modui panel-change <control_id> <value>` и расширить `ember_combat:smith_codex` до 3-вкладочной панели (`Telemetry` / `Forge Tuning` / `Codex Index`).

## 4. Критерии приёмки

1. **C++-контракты (`gothic-modkit-phase2/4/5-contract`)**:
   - Санитайзер `UiNode` v1.2: лимиты `tabs` (`≤ 8`), `list` (`≤ 48`), `input` (`maxLength ≤ 128`), кламп `slider` `[min, max]`, вырезание всех 5 интерактивных узлов из HUD.
   - End-to-end `ModHost::dispatchPanelChange` для `tabs` (string), `list` (string), `toggle` (bool), `slider` (double), `input` (string) с обновлением состояния мода и панели.
   - Паритет `sdk/v1/` (`ApiVersion = "1.2.0"`).
2. **Визуальные скриншоты (`python3 scripts/check_modkit_ui.py`)**:
   - `mod_panel_v11.png` — вкладка `Telemetry` (верхняя полоса `tabs` + 2-колоночный макет + 3D-меч + карточки/бары/бейджи).
   - `mod_panel_v12_tuning.png` — вкладка `Forge Tuning` (`toggle` ON/OFF, `slider` на `760 C`, `input` с текстом `"Dragonfire"`).
   - `mod_panel_v12_list.png` — вкладка `Codex Index` (строка поиска `input`, выбранный элемент в `list`, карточка подробностей справа).
   - `mod_hud_v11.png`, `craft_*.png`, `save_mismatch_banner.png` — без регрессий.
3. **Слои и техдолг**: `0` новых нарушений в `engine_layers.py` и `debt.py`.
