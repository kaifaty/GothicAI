# In-Game Mod Hub and panel registration (`ui.register_panel`, SDK v1.3)

Date: 2026-11-30
Area: `Jivat/common/modkit/` ( `rpg`), `Jivat/common/ui/` (layer `gothic`), `sdk/v1/`, `mods/examples/{ember_combat,guild_renown}/`

## 1. Goal and quantitative reference

After Mod-UI v1.1/v1.2 (`PR #1899`, `PR #1900`) mods are able to build full multi-tape screens with 3DPreview and interactive controls, but the player **can't open them without a cheat console Marvin** (`F2` → `mod panel <id>`). Also, the game itself does not review downloaded mods, their errors, memory, on/off and fast reboot scripts.

**Goal:** give players a single **In-Game Mod Hub (`gothic:mod_hub`)** opened by `F11` (or `Alt+M`, and a noticeable `Mods (F11)` button in the pause menu for active mods), and mods a declarative registration of their `ui.register_panel(...)` panels in the modes SDK `v1.3.0`.

**Reference numbers and limitations:**
- Maximum `8` of registered panels per mod and `48` panels in the catalog `ModHost::registeredPanels()`.
-  namespace: `ui.register_panel` automatically adds `<mod_id>:` prefix to short `id` and rejects registration in someone else’s namespace.
- In `mod reload`, the catalog of registered panels is reassembled purely from fresh `lua_State` without hanging entries; at `mod disable <id>`, the panels of the disabled mod are hidden from the tab **Panels**.
- Zero duplication of UI code: `ModHub` collects ordinary `modkit::PanelSpec` (`id = "gothic:mod_hub"`) and renders the same `ModPanelMenu` v1.2!

## 2. How Others Solve It and Their Traps

| System system | Approach | Trap | Our solution |
|---|---|---|---|
| **Skyrim MCM (Mod Configuration Menu)** | Mods register menu in the general list in the pause menu | Slow Papyrus poll, points delayed after save load | Synchronous registration of `ui.register_panel(...)` at the stage of loading the mod script - the list is ready instantly on the frame 1 |
| **Factorio / Minecraft Mod Menu** | A separate screen of the mod list + individual buttons / desires for each mod | Hot key conflicts between mods and game binds | One Guaranteed Free Global Hotckey (`F11` / `Alt+M`) + the pause menu button (`Esc`) opens a single directory of all searchable panels |
| **Editing `MENU.DAT` pauses** | Injection of a new item directly into the binary `MENU_MAIN` | Breaks geometry in Russian/English/German localizations and third-party fonts | Don't touch `MENU_MAIN`; draw a neat native `Mods (F11)` button in the lower right corner of the pause only when `world && modHost->hasMods()` |

## 3. Opportunities and gaps of our engine (by code)

- **What's there:** `ModPanelMenu` v1.2  `tabs`, `input`, `list`, `card`, `badge`, `button`, `kv`, `bar`, plus `ModHost::statuses()`, `ModHost::setModEnabled()`, `ModHost::reloadScripts()`, `ModHost::dispatchOpenPanel()`.
- **The gaps that we close:**
  1. Add `RegisteredPanelDef` in `common/modkit/modui.h` and global `ui.register_panel(spec)` in `ModHost` (`modhost.h`, `modhost.cpp`, `modhost_phase4.cpp`), with method `ModHost::registeredPanels()`.
  2. Create a lightweight `common/modkit/modhub.{h,cpp}` controller ( `rpg` layer – you can test directly in headless C++ contracts!) which builds `PanelSpec` for `gothic:mod_hub` (2 tabs: **Panels** with search, list, card and button **Open Panel**; **Loaded Mods** with a list of modes, memory, errors, **Enable/Disable** and **Reload Scripts**) and processes `panel_change` / `panel_action` for `gothic:mod_hub`.
  3. Connect `F11` / `Alt+M` to `MainWindow::keyDownEvent`,  `Mods (F11)` button in `GameMenu` (with open `MENU_MAIN` in the game with mods) and `modui hub-open` test bench command in the game `testbench_exec.cpp`.
  4. Register panels in `mods/examples/ember_combat` (`Forgemaster Codex`) and `mods/examples/guild_renown` (`Smiths Guild Ledger`), regenerate `sdk/v1/` (`v1.3.0`).

## 4. Acceptance criteria

1. **C++-contract (`gothic-modkit-phase2/4/5-contract`)**:
   - `ui.register_panel`:  namespace auto prefix, namespace failure, `8` panel limit on mod, `setModEnabled(id, false)` hiding, update when `reloadScripts`.
   - Headless `ModHub`: build `gothic:mod_hub` with 2 tabs, filter search switch to the mod panel (`open_selected_panel` → opens `ember_combat:smith_codex`), switch to the tab `mods`, `toggle_mod` and `reload_scripts`.
   - Parity `sdk/v1/` (`ApiVersion = "1.3.0"`).
2. **Visual screenshots (`python3 scripts/check_modkit_ui.py`)**:
   - `mod_hub_panels.png` — open via `modui hub-open` Mod Hub on the tab **Panels** with 2 panels (`Forgemaster Codex` and `Smiths Guild Ledger`), description card and button **Open Panel**.
   - `mod_hub_mods.png` —  **Loaded Mods** tab with list of all 4 downloaded mods, `[ON]` statuses, memory, selected mode card and buttons **Disable Mod** / **Reload Scripts**.
   - Transition from Mod Hub (`modui panel-action open_selected`) directly to `Forgemaster Codex` + all previous 8 screenshots without regression.
3. **Layers and techdebt**: `0` new violations of `engine_layers.py` and `debt.py`.
