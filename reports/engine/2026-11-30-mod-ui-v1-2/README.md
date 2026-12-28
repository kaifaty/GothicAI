# Mod-UI v1.2: interactive (`tabs`, `list`, `toggle`, `slider`, `input`)

Date: 2026-11-30
Area: `Jivat/common/modkit/` ( `rpg`), `Jivat/common/ui/` (layer `gothic`), `sdk/v1/`, `mods/examples/ember_combat/`

## 1. Goal and quantitative reference

V Mod-UI v1.1 (`PR #1899`) the mods received a declarative display tree (`vstack`, `hstack`, `card`, `text`, `kv`, `bar`, `badge`, `button`, `item_preview`, `image`, `divider`, `spacer`) and constant `ModHudOverlay`. But only buttons (`button` / `actions`) remained of interactivity, so mods could not make tabs, selection lists, switches, settings sliders and text search/signatures.

**Goal Mod-UI v1.2:** add 5 typical interactive controls to `UiNode` and a single `modkit:panel_change` change event – with full mouse and keyboard controls, tight quotas and 100% backwards compatible with scenarios v1.0/v1.1.

**Reference numbers and limits:**
- **New controls**: `tabs` (`≤ 8` tabs), `list` (`≤ 48` strings, visible window `1..12`), `toggle` (`boolean`), `slider` ( `step` quantization, `[min, max]`), `input` (`max_length` `1..128`, by default `64`).
- **Protection against spam Luau**:
  - `input` keeps the draft in `ModPanelMenu` and sends `modkit:panel_change` only to `Enter` or loss of focus (not to every character).
  - `slider` quantizes drag and drop `step` and sends `modkit:panel_change` only when the quantized value is actually changed.
- **Isolation HUD**: `sanitizeHudSpec` discards all 5 new controls in HUD widgets (HUD remains strictly non-interactive).

## 2. How Others Solve It and Their Traps

| System system | Approach | Trap | Our decision is in Mod-UI v1.2 |
|---|---|---|---|
| **Factorio `LuaGuiElement`** | Selected developments `on_gui_checked_state_changed`, `on_gui_value_changed`, `on_gui_text_changed`, `on_gui_selection_state_changed` | Blows up API and generates races if the mod changes text at each keystroke | A single event `modkit:panel_change` with `{ panel_id, control_id, kind, value, player }`; commit `Enter`/blurquantization `slider` |
| **Dear ImGui / SkyUI MCM** | Text focus intercept and conflict with `Esc` /game keys (`W/A/S/D`, `I`) | Pressing `W` or `I` in the input field moves the hero or opens inventory; `Esc` closes the entire window instead of leaving the input | In editing mode `input` `ModPanelMenu` absorbs all printed characters (`e.code`), the first `Esc` removes focus from the field (committee/cancel), the second `Esc` closes the panel |
| **OpenMW UI** | Manually collected scroll bars and hitbox coordinates | Distinction between the drawn geometry and hit-test in the scroll panel | `ModUiRenderer` assembling `ControlHit` directly into `paintNode` with `clipTop..clipBottom` — hit-test on 100% matches what is drawn |

## 3. Opportunities and gaps of our engine (by code)

- **What's there:**
  - `Tempest::KeyEvent` gives `e.code` (Unicode codepoint), `K_Back`, `K_Delete`, `K_Return`, `K_ESCAPE`, `K_Left`/`K_Right`/`K_Up`/`K_Down`, and `ModPanelMenu` already intercepts `keyDownEvent`/`keyRepeatEvent`/`mouseDownEvent`/`mouseMoveEvent`/`mouseWheelEvent`.
  - `ModUiRenderer` it already does two-pass layout and collects `ButtonHit` when rendered.
  - `ItemPropValue` (`int64_t | double | bool | std::string`) already used in `ModEvent::payload`therefore `modkit:panel_change` new-type transmission `string`, `boolean` and `number`.
- **The gaps that we close:**
  1. Expand `UiNodeKind` and `UiNode` to `common/modkit/modui.h` ( `options`, `selected`, `checked`, `minVal`, `maxVal`, `step`, `numValue`, `unit`, `placeholder`, `maxLength`, `maxVisible`) + sanitation.
  2. Add `ModHost::dispatchPanelChange(...)` and parsing new fields to `modhost_phase4.cpp`.
  3. Generalize `ButtonHit` -> `ControlHit` to `ModUiRenderer`, add rendering `tabs`, `list`, `toggle`, `slider`, `input` and drag/click/typing processing `ModPanelMenu` (`mouseDragEvent`/`mouseUpEvent`, `editingInputId`, `draftInputText`, `draggingSliderId`).
  4. Add `modui panel-change <control_id> <value>` bench command and extend `ember_combat:smith_codex` to 3 tab (`Telemetry` / `Forge Tuning` / `Codex Index`).

## 4. Acceptance criteria

1. **C++-contract (`gothic-modkit-phase2/4/5-contract`)**:
   -  `UiNode` v1.2 Sanitizer: `tabs` (`≤ 8`), `list` (`≤ 48`), `input` (`maxLength ≤ 128`), clump `slider` `[min, max]`,cutting out everyone 5 junction HUD.
   - End-to-end `ModHost::dispatchPanelChange` for `tabs` (string), `list` (string), `toggle` (bool), `slider` (double), `input` (string) with Mode and Panel Status Update.
   - Parity `sdk/v1/` (`ApiVersion = "1.2.0"`).
2. **Visual screenshots (`python3 scripts/check_modkit_ui.py`)**:
   - `mod_panel_v11.png` —  `Telemetry` tab (top band `tabs` + 2 column layout + 3D sword + cards/bars/badges).
   - `mod_panel_v12_tuning.png` — tab `Forge Tuning` (`toggle` ON/OFF, `slider` on `760 C`, `input` with text `"Dragonfire"`).
   - `mod_panel_v12_list.png` —  `Codex Index` tab ( `input` search string, selected item in `list`, detail card on the right).
   - `mod_hud_v11.png`, `craft_*.png`, `save_mismatch_banner.png` — regressionless.
3. **Layers and techdebt**: `0` new violations of `engine_layers.py` and `debt.py`.
