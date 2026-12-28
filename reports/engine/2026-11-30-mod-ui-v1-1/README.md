# Mod-UI v1.1: declarative widget tree and permanent HUD layer for mods

Date: 2026-11-30
Area: `Jivat/common/modkit/` ( `rpg`), `Jivat/common/ui/` (layer `gothic`), `sdk/v1/`, `mods/examples/ember_combat/`

## 1. Goal and quantitative reference

 Phase 4 (`Mod-UI v1.0`) mods received `tx:show_panel` / `tx:close_panel` - flat  `rows` (`label`/`value`/`tone`) + lower row `actions`. This is enough for simple references, but not for full-fledged RPG interfaces (progress bars, cards, columns, 3D-preview of subjects, etc. custom icons/textures and permanent HUD widgets – blade heat indicator, guild status, hunger/survival scale, quest tracker).

**Goal Mod-UI v1.1:** give mods a secure declarative interface designer and a permanent non-blocking HUD layer over native 2 Gothic render, without C++ edits and without leaking manual window controls.

**Reference numbers and strict safety limits:**
- **Widget tree (`UiNode`)**: maximum nesting depth of `6`, maximum `96` nodes per modal panel and `24` node per HUD widget.
- **HUD-layer**: maximum `4` active HUD widget per mod and `12` HUD widgets in total for all modes; the logical width of the widget is limited to `120..420 px` (scales through the `Gothic::interfaceScale`).
- **Cost of frame**: rendering of the 2D tree via `Tempest::Painter` — `< 0,15 мс` CPU per frame (cached textures `Resources::loadTexture` and `GthFont`, 3D Preview of Items via General `InventoryRenderer` Only if There Is a Node `item_preview`).
- **Backward compatibility**: 100%  `PanelSpec` v1.0 (`rows` + `actions` Continues to Work Unchanged; new `body` field optionally).

## 2. How Others Solve It and Their Traps

| System system | Approach | The main trap | Our decision is in Mod-UI v1.1 |
|---|---|---|---|
| **Factorio `LuaGuiElement`** | Imperative retained tree (`add`/`destroy`) with set `flow`, `frame`, `label`, `progressbar`, `button`, `sprite`, `line` | Hanging links to widgets in hot-reload, save download and script errors | **Clean declarative pictures** (`tx:show_panel(spec)`, `tx:set_hud(spec)`) according to canonical `id`: a re-call replaces the whole picture, and when you unload / turn off the mod or change the world, the widgets are automatically cleared |
| **OpenMW `openmw.ui`** | Free coordinates / `relativePosition` + flex containers | Under different permits (720p/1080p/1440p/Retina) widgets run into the regular lanes HP/mans/endurances | **8 anchorage** (`top_left`, `top_center`, `top_right`, `middle_left`, `middle_right`, `bottom_left`, `bottom_center`, `bottom_right`) + auto-stacking widgets in one anchor across the field `order` |
| **Skyrim SkyUI / Scaleform** | Arbitrary SWF/render scripts | High crash surface, incompatible visual, binding to engine version | Native skin Gothic 2 (`DLG_CHOICE.TGA`, `INV_SLOT.TGA`, fonts `Normal`/`Hi`/`Red`), safe Mode Textures via `Resources::loadTexture` (from the Stack `mods/<id>/content/`) |

**The confirmed trap of our engine (from the PR #1897):**
- `GthFont::drawText` (both single-line and multi-line with portability) accepts `by` as **first-line** (`y = by - pixelSize()`), and the Russian raster Gothic 2 does not contain `[` glyphs and `]`. The layout of the widget tree always transmits `topY + fnt.pixelSize()` and does not use square brackets in service tags.

## 3. Opportunities and gaps of our engine (by code)

- **What's there:**
  - `Tempest::Painter` + `Resources::loadTexture` (it already supports the `mods/<id>/content/` stack from Phase 5A).
  - `Item::drawInventoryRecord(InventoryRenderer&, const ItemRecord&, ...)` (brought out PR #1897) - allows rendering 3DPreview of any object inside the widget `item_preview`.
  - `ModPanelMenu` (`Jivat/common/ui/modpanelmenu.*`) it is already built into `MainWindow` and routing `modkit:panel_action`.
- **The gaps that we close:**
  1. `PanelSpec` contains only flat `rows`/`actions` – add a typed `UiNode` (`vstack`, `hstack`, `card`, `text`, `kv`, `bar`, `badge`, `button`, `item_preview`, `image`, `divider`, `spacer`) and optional panel sizes `width`/`height` in the new `Jivat/common/modkit/modui.h` module ( `rpg` layer without inflating `modcombat.h`).
  2. There is no permanent HUD layer for mods – add `HudWidgetSpec`, `tx:set_hud(spec)` / `tx:remove_hud(id)` transactional operations (with namespace owner verification)  `Gothic::onSetModHud` / `onRemoveModHud` / `onClearModHud` signals and `ModHudOverlay` (`Jivat/common/ui/modhudoverlay.*`,  `gothic`), which does not intercept input and is hidden when hidden HUD / download / main menu.
  3. There is no common widget tree layout engine – we take out a common two-pass folder/renderer `Jivat/common/ui/moduirenderer.{h,cpp}` (measure → layout → paint + hit-test buttons + 3D `item_preview`),  `ModPanelMenu` and `ModHudOverlay` are used simultaneously without duplication of code.
  4. `ModPanelMenu` did not participate in `drawGameFrame` (for 3D previews) and did not have deterministic hooks for visual test bench – connect `modPanel.draw(cmd)` to `drawGameFrame`, `onWorldChanged()` to `MainWindow`, and expand the test environment commands `modui` (`panel-open`, `panel-action`, `panel-status`, `panel-close`, `hud-status`).

## 4. Acceptance criteria

1. **Contracts C++ (`gothic-modkit-phase5-contract` + `phase2..4`)**:
   -  `UiNode` parsing and sanitizer: all 12 node types, pruning on the depth of `<= 6` and number of nodes (`<= 96` / `<= 24`), progress pressure `[0, 1]`.
   - Transaction `tx:set_hud` / `tx:remove_hud`: rollback in case of transaction error, prohibition of changing someone else's namespace, automatic cleaning of HUD when disabling / unloading mode.
   -  `PanelSpec` v1.0 (`rows` + `actions`) backward compatibility and parity `sdk/v1/gothic_sdk.d.luau` + `sdk/v1/api-v1.md` (`ApiVersion = "1.1.0"`).
2. **Visual reception with screenshots (`python3 scripts/check_modkit_ui.py`)**:
   - Check the screenshot of `mod_panel_v11.png` (`ember_combat:smith_codex`: 2 column card, progress bars of heat/strength/reputation, badge, rotating 3D preview `Ember Blade`, action buttons - without overlays of text and beyond).
   - Check the screenshot of `mod_hud_v11.png` (active HUD widget `ember_combat:ember_hud` in the upper right corner during the game after the panel is closed - readable text, heat scale, badge, without conflicts with the staff HUD).
   - Keep all previous screenshots green (`craft_ready.png`, `craft_after_1.png`, `craft_empty.png`, `save_mismatch_banner.png`).
3. **Layer and tech debt boundaries**:
   - `scripts/engine_layers.py check --base origin/main` — `0` newer.
   - `scripts/debt.py check --base origin/main` — file-free.
