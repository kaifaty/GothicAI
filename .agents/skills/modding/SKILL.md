---
name: modding
description: Develop and test GothicAI Luau mods, including data, patches, HUD and panels. Build .gmod packages and maintain the mod catalog.
---

# Creating and verifying GothicAI mods & standalone games (SDK v4.0)

Start with [mod rules](../../../mods/AGENTS.md). Verify SDK v4.0 capabilities against [modding.md](../../../docs/modding.md), [sdk/v4/llms.txt](../../../sdk/v4/llms.txt), [sdk/v4/gothic_sdk.d.luau](../../../sdk/v4/gothic_sdk.d.luau), and the 51 JSON Schemas in [sdk/v4/schemas/index.json](../../../sdk/v4/schemas/index.json). For catalog-only work, jump to section 5.

## 1. Map the task to SDK v4.0 layers

Before writing code, check which declarative or Luau layer solves the task with zero C++/Python edits:

- **Items, recipes, spells, statuses, rules, factions/guilds, routines/activities, quests/dialogs/chapters/triggers:** `data/*.json` (21+ Pass 1 domains) validated against `sdk/v4/schemas/data/*.schema.json`.
- **Balance or cross-mod overrides:** `patches/*.json` (`merge`, `set`, `remove`, `disable`, `array_add`, `array_remove`, `add_ingredient`, `remove_ingredient` across 27 domains — Pass 2) + `dependencies`/`load_after` in `mod.json`. Conflicts are surfaced in Mod Hub (`Patches & Conflicts`) and Launcher (`ModsPanel.svelte`).
- **System screens & themes (`ui/*.json`) + Mod-UI:**
  - declarative system layouts/themes: `ui/*.json` (`ui_screens`, `ui_themes`);
  - modal panels: `tx:show_panel` (17 `UiNode` types, `tabs`/`list`/`toggle`/`slider`/`input`, <= 96 nodes, depth <= 6);
  - persistent HUD: `tx:set_hud` / `tx:remove_hud` (8 anchors, <= 24 nodes/widget, <= 4/mod);
  - **In-Game Mod Hub (`F11` / `Alt+M`)**: `ui.register_panel` (3D `icon_item`), `ui.register_setting`, `ui.register_hotkey` (24 conflict-free keys).
- **Gameplay hooks, statuses, timers & AI WorldPack:** `hooks.register` (including `combat.formula`, `level.up`, `item.use_effect`/`equip`/`unequip`, `spell.mana`/`execute`, `dialog.{can_show,choices,exec}`, `chapter.enter`, `trigger.fire`, `routine.{enter,exit}`), `status.*`, `timers.{after,every,cancel}`, and `ai/*.json` (`WorldPack` overlays).
- **Open-format VFS overlay (`content/`):** `.dds`/`.png`, `materials.json`, `.glb` (24-bone `humanoid_base.json` or opt-in 65-bone UE/MPFB `humanoid_ue65.json` with 37 CC0 clips), `.wav`/`.ogg`, `sfx.d/`, `music.d/`, `vfx.d/`, `particles.d/`, `.ttf`, `.gvideo`. Proprietary Gothic formats (`.vdf`, `.zen`, `.dat`, `.mrm`, `.tex`, `.sav`, `.blend`) are forbidden.

If SDK v4.0 lacks a hook or domain, identify the gap and check whether the subsystem already supplies the operation. If so, extend the Mod Kit. Otherwise explain why the SDK alone cannot work in an [engine issue and linked PR](../../../CONTRIBUTING.md#propose-an-sdk-or-engine-change). Expose the reusable capability through the SDK and keep gameplay in the package. See [architecture](../../../docs/architecture.md).

## 2. Scaffold, state & hot reload

Scaffold with `python3 scripts/gothic_mod.py new <mod_id> --dir <parent_dir>` (`mod_id`: `^[a-z][a-z0-9_]{0,63}$`, `sdk_api: "^4.0"`). Follow namespace, idempotency, and scalar-state rules in `mods/AGENTS.md`.

Mutate world state only inside `world.transaction(function(tx) ... end)`. Bump `state_schema` and provide `scripts/migrations.luau` when changing saved keys, and in every update that must keep saves. Check it with `gothic_mod.py check-upgrade` ([guide](../../../docs/modding.md#update-a-mod-without-losing-saves)). Sandbox budgets: `8 MiB` RAM/mod, `2.0 ms` callback, `0.25 ms` sync read-only hooks ([modding.md](../../../docs/modding.md#tight-security-budgets-modhostconfig)). Preview the edits with `mod reload --check`. Use `mod reload` (`mod reload --data`) in-game for state-preserving data/UI/script hot reload, and `mod reload --full` for structural/content/`ai/*.json` changes.

## 3. Reference templates (`mods/examples/`)

- Craft, patches, instance properties, `migrations.luau`: [`mods/examples/ember_smithing/`](../../../mods/examples/ember_smithing/)
- Cross-mod events & `trade.quote`: [`mods/examples/guild_renown/`](../../../mods/examples/guild_renown/)
- Quests, dialogs, reputation & AI facts: [`mods/examples/forge_trial/`](../../../mods/examples/forge_trial/)
- Combat/magic hooks, tooltips, Mod-UI panel, HUD, settings & hotkey: [`mods/examples/ember_combat/`](../../../mods/examples/ember_combat/)
- Standalone RPG (`kind: "game"`): [`mods/examples/empty_game/`](../../../mods/examples/empty_game/) and [`mods/examples/ashvale_demo/`](../../../mods/examples/ashvale_demo/)

## 4. Mandatory pre-delivery checks

1. Run `python3 scripts/gothic_mod.py validate <mods_dir>` (all 51 schemas in `sdk/v4/schemas/`) and `python3 scripts/gothic_mod.py check <mods_dir>`.
2. Ensure `gothic-mod-runner` actually executed (a `static manifest/data check` fallback means C++ runtime check was skipped; point `GOTHIC_MOD_RUNNER` or build `gothic-mod-runner`). `check` also runs `luau-analyze --defs=sdk/v4/gothic_sdk.d.luau` when installed.
3. **Live game & screenshots (for any mod with UI, craft, or assets):**
   - For built-in examples or Mod-UI edits, run `python3 scripts/check_modkit_ui.py --host local --no-build` and visually inspect PNGs in `.bench-out/modkit-ui/`.
   - For a new mod, verify `--mods <mods_dir>`, Mod Hub (`F11` / `Alt+M`, including `Patches & Conflicts`), and `mod reload --data` cleanly in-game.
4. **Package verification (`.gmod`):**
   ```bash
   python3 scripts/gothic_mod.py pack <mods_dir>/<mod_id> /tmp/<mod_id>-<version>.gmod
   python3 scripts/gothic_mod.py verify /tmp/<mod_id>-<version>.gmod
   ```

## 5. Catalogue and publication in GitHub Mod Store

Publish the release only upon explicit request. To update the catalog, use the data of the verified package.

1. Get `sha256` and size in bytes from output `gothic-mod pack` / `verify`.
2. If you publish a third-party mod in the official GothicAI, add an object to [`mods/community-catalog.json`](../../../mods/community-catalog.json) with direct `https://` reference to GitHub Release `.gmod`, `sha256`, `size_bytes`, `dependencies` and check:
   ```bash
   python3 scripts/gothic_mod.py validate-catalog mods/community-catalog.json
   ```
3. If you are collecting a separate page in another repository:
   ```bash
   python3 scripts/gothic_mod.py pack-catalog <mods_dir> dist \
     --base-url "https://github.com/<owner>/<repo>/releases/download/mods-catalog"
   python3 scripts/gothic_mod.py validate-catalog dist/catalog.json
   ```
   After downloading `dist/*.gmod` and `dist/catalog.json` to the `mods-catalog` release, the store is connected to the launcher by the address `github:<owner>/<repo>`.
