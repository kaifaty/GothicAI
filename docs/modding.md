# Modding GothicAI (SDK v4.0)

Guide for Mod Authors and Engine Developers. Short rules for coding agents live in [`mods/AGENTS.md`](../mods/AGENTS.md), the step-by-step skill in [`.agents/skills/modding/SKILL.md`](../.agents/skills/modding/SKILL.md), and the self-contained English specification for external agents in [`sdk/v4/llms.txt`](../sdk/v4/llms.txt) alongside [`sdk/v4/gothic_sdk.d.luau`](../sdk/v4/gothic_sdk.d.luau), [`sdk/v4/api.md`](../sdk/v4/api.md), and the 51 Draft 2020-12 JSON Schemas in [`sdk/v4/schemas/`](../sdk/v4/schemas/index.json).

## Choosing the right layer

Use `kind: "mod"` to extend Gothic II or another game. Use `kind: "game"` for your own project. Both use the same public SDK as `base_gothic`. Start with package data, components and Luau. If the SDK lacks a way to use an existing subsystem, extend the Mod Kit first. Only a missing subsystem capability calls for an [engine issue and linked PR](../CONTRIBUTING.md#propose-an-sdk-or-engine-change). See [layer responsibilities and examples](architecture.md).

## How it works now

With a [distribution profile](#prepared-game-and-mod-packages), Mod Kit builds a source-free model package and the launcher activates a verified generation.

Use [`gothic-mod build-meshes`](asset-migration-converter.md#incremental-resource-compilation) to compile static GLBs into a checked development archive without installing Gothic. Keep the output outside the mod.

Use `tx:set_chapter` and `query.chapter()` in any game. StoryIR uses `CHAPTER`.
Transactions, declarative actions, world triggers and imported introductions share
`ModHost::enterChapter`. A successful change produces one `modkit:chapter_changed`
event. Transactions deliver it after commit. A nested introduction shares the
approval and can present the banner once.

The Gothic II importer links each editable dialog ID to its source record and
exports chapter and training bindings in `definitions/story-bindings.json`.
Keeping these outside package data preserves the hashes recorded by older slots.
These links are private to the imported base. Mods patch the existing dialog ID
or progression rules. A dialog with the same local name in another package
has its own conditions. Without a progression patch the imported program sets
the price. Standalone games need none of these links. The base reader adapts
catalogs v8/v9 in memory. SDK v4 and save keys are unchanged.

Gothic II asks `chapter.enter` before the world entry script runs `B_KAPITELWECHSEL`.
Return `false` or `{ cancel = true }` to veto it. The next eligible world entry can
retry the transition. The stock script and its nested banner share one decision.
`base_gothic` sets its one-time chapter flags on `modkit:chapter_changed` after success.
On Dragon Island a retry skips the first-arrival sequence.

For a direct `INTRODUCECHAPTER` call, `RpgStoryProgramRunner` remembers the chapter
before a script writes `KAPITEL`. A veto restores the number in the game and mod store
and suppresses the banner. Repeated writes preserve the previous number. A completed
introduction or loading a save clears it. Unrelated script effects are not rolled back.
Run `gothic-modkit-m5d-contract --g2 <native-base>` and `gothic-modkit-m8a-contract`
with the current build to check cancellation, retry and one-time flags.

- **Purpose:** safe modkit without editing C++ or Daedalus: declarative data (`items`, `recipes`, `quests`, `dialogs`, `chapters`, `triggers`, `factions` / `guilds`, `rules` including `aivar_slots`/`guild_ecology`/`routine_behavior`/`combat_melee`/`combat_archery`, `worlds` including `initial_dead_bonus_items`/`nav_tolerances`/`water`, `vob_physics`, `routines`, `activities`, `patches`, `ui_screens`, `ui_themes` — 22+ domains including `base_gothic` `kind: "game"`, plus media/system tables `sfx`, `music`, `visualfx`, `cameras`, `fight_ai` and `ai/*.json` `WorldPack` including `wraths.json`, `tools.json`, `story_policy.json`), unified `StoryIR` (`condition_ir`/`steps_ir`/`prepend_steps_ir`/`append_steps_ir`) backed by `ModStateStore`, declarative `ui/*.json` screens without C++, sandboxed **Luau** (`SDK v4.0.0`, backwards-compatible with `1.x`/`2.x`, with M8 hooks `world.{enter,leave}`, `perception.assess`, `ai_state.{enter,exit}`, `crime.report`, `combat.dodge`, `ai.tool_call`), native interfaces (`CraftingMenu`, `ModPanelMenu`, `ModHudOverlay`, 4-tab In-Game Mod Hub `gothic:mod_hub`), VFS `content/` overlay, v65 saves (`SaveArchive::Current = 65`) with `ModState` migrations, 51 JSON Schemas (`sdk/v4/schemas/`), deterministic `.gmod` packages, and GitHub Releases Mod Store (`mods-catalog`).
- **Modules:** engine — `Jivat/common/modkit/*` (`sdkschema.h`, `modv2_domains.h`, `modui_screens.h`, `modnarrative.h`, `contentregistry_*.cpp`, `modhost_*.cpp`, `modhub.cpp`, `rpg_{effects,rules,routines,story,story_programs,perceptions,crime,combat_fsm}.*`), `Jivat/common/import/basegothic_*.*`, `Jivat/common/ui/{craftingmenu,modpanelmenu,modhudoverlay,moduirenderer,moduirenderer_system,systemscreens,systemhud}.*`, `assets/engine-core/{ui,animations}/*.json`, `Jivat/common/resources_{base,media,font,video,anim}.cpp`, `Jivat/tools/mod_runner.cpp`; AI server — `server/src/gothic_ai/{worldpack,wrath,modkit}.py`, `server/src/gothic_ai/gamedata/{wraths,story_policy}.json`; SDK & CLI — `sdk/v4/{llms.txt,api.md,gothic_sdk.d.luau,schemas/}`, `scripts/{gothic_mod.py,gothic_mod_schemas.py,check_modkit_ui.py,new-worktree.sh,check-worktree-freshness.sh}`; catalog & CI — `mods/community-catalog.json`, `.github/workflows/mods-catalog.yml`; launcher — `launcher/core/src/gothic_launcher/{mods,catalog}.py`, `launcher/app/src/components/ModsPanel.svelte`; reference — `mods/examples/{ember_smithing,guild_renown,forge_trial,ember_combat,empty_game,ashvale_demo,sluice_gate_demo}`.
- **Switches:**
  - Engine: `--mods <dir>` or `JIVAT_MODS=<dir>` (inactive without path); `JIVAT_MODS_DISABLED=id1,id2` disables selected mods; `--game <dir_or_id>` (`JIVAT_GAME`) + `--engine-core <dir>` runs standalone RPG (`kind: "game"`) without Gothic II / `JIVAT_BASE`.
  - Launcher: `mods.enabled` (`--no-mods` when disabled), `mods.dir`, `mods.disabled`, `mods.catalog_url` (default `github:kaifaty/GothicAI`); `ModsPanel.svelte` shows pre-launch `patchProvenance` conflicts.
  - In-game: `F11` / `Alt+M` opens 4-tab Mod Hub (`Panels`, `Settings & Keys`, `Mods`, `Patches & Conflicts` with `"Reload Data & Scripts"`); Marvin console: `mod list`, `mod reload` (alias for `--data`), `mod reload --data`, `mod reload --full`, `mod reload --check` ([preview](#preview-a-reload)), `mod disable <id>`, `mod enable <id>`, `mod craft <id>`, `mod panel <id>`, `mod hub`.
- **Protected animals.** In `rules.crime`, set `"protected_animals":{"guilds":[38],"exempt_aivar":54,"crime":1,"attack_reason":25}`. A nonzero value in the optional victim slot exempts an owned animal. Human witnesses use the specified crime code for local memory and the attack reason for combat. Omit the rule or use empty guilds to disable it. Mods can replace the whole object with `op: "set"` on `rules`, field `crime.protected_animals`. The AI bridge uses the existing sheep category for this single group. Prey and flee lists in `guild_ecology` do not imply protection. Reimport older Gothic bases to populate the rule.
- **NPC spell selection.** The game supplies ordered [`rules.combat_spells`](../sdk/v4/schemas/data/rules.schema.json). The first matching group grants missing items and tries its actions in order. For example, `{"profile":"warden","grants":["my_game:rune"],"actions":[{"spell":"my_game:heal","hp_below":50},{"spell":"my_game:bolt"}]}` matches NPCs with `combat_profile: "warden"`. Patch that NPC field to reuse the group. Omit groups for weapon-only selection. Use `replenish_ammo` to allow ten-round refills and `finishing_weapon` for a fallback weapon. Both default to none. `spell.cast` and `spell.execute` run after selection.
- **Rotations.** The saved `aivar_slots.select_spell` counter is tested by `at` (exact) and `before` (exclusive). `start_roll` adds a random value below the bound when the counter is nonpositive. `reset_at` with `reset_to` wraps before selection at or above the threshold. Alone it resets to zero on an exact match with no action. `max_roll` compares a shared 0–99 draw inclusively. `next` sets the counter before casting. `hold` suppresses weapon fallback on a miss. `keep_drawn` keeps a drawn scroll (a stackable spell item). Actions without a matching rune or scroll after grants are skipped. `through_chapter` and `min_distance` (cm) are inclusive. `magic` matches the value in the magic-user slot. `player_below_guild` requires a player target below the supplied guild number.
- **Control effects.** Configure `victim_status` with `immune_guilds` and optional `ai_state_hint` for sleep, inflation, fear or shrink. Direct single-target controls check eligibility before charging mana. A resolved hint queues the state, otherwise the status system applies the effect. Projectiles defer to impact. Use `target_mode: "area"` for area fear. `charm_restore_attitude` retains the target and queue, while `charm_clear_aggro` clears them. Set creature properties with `guild_ecology` guild and species lists. Reimport older Gothic bases for the combat profiles, ecology and spell settings.
- **Trade batches.** In `trades[].batches[]`, use `condition: {"fact":"my_game:market_open"}` to gate a batch and `bonus_condition: {"hero_guilds":["WARDENS"]}` to gate its bonus. Either field accepts either form. A qualified fact reads ModState, a bare name reads an imported story flag. Guild symbols match any listed group. After `minimum_chapter` and the condition pass, the trader gets `grants`, eligible `bonus_grants`, then `following_grants`. Give the batch a stable `id` to apply it once across saves, or set `once: false` for repeat visits. Standalone games trigger this on a trade dialog. Imported games retain their story calls. Patch a whole condition or set it to null to clear it. SDK v4 also accepts `requires_old_world` instead of `condition` and the legacy bonus strings `secret_sign` and `hero_guild`.
- **Routine items.** In `rules.routine_behavior`, map activity names to item IDs or symbols in `props` (for example `{"ZS_PRACTICE_SWORD":"my_game:foil"}`). For `ZS_STAND_EATING`, list `foods` with `item`, `gesture` and optional `enter_gesture`. Keep their order stable because saves store the index. Set `food_end_gesture` for the exit. For `ZS_PRACTICE_MAGIC`, list `practice_gestures` with increasing inclusive `max_roll` (0–99) and `gesture`. Omit these lists and props to opt out. Reimport Gothic to populate them in older bases.
- **Equipment rejection.** Register `item.equip_rejected` to handle a failed attribute requirement before an item enters a slot. See [SDK v4](../sdk/v4/api.md) for the context. Returning true replaces the notice only. Forced and successful equips skip this hook. The Gothic importer writes the curse handler to `scripts/items.luau`. Reimport older packages to get the handler. Games without a handler keep the standard message.
- **Item references.** Short symbols such as `COIN` resolve to `<active_game>:coin`. Use a qualified ID to reference another package. Both `rules.trade.currency_item` and `rules.transfer.default_lockpick_item` are optional. Without a currency, NPCs cannot buy or sell. Without a default pick, the game supplies no implicit tool. Unknown or disabled references fail validation after patches. A failed data reload keeps the previous rules.
- **Faction isolation.** A game package supplies its own factions on startup and on `mod reload --data`. Only a mod directory loaded without a root game gets the built-in Gothic factions. A failed reload keeps the previous registry, runtime IDs and mod state.
- **Component placements.** [SDK 4](../sdk/v4/schemas/data/placements.schema.json) identifies an entity by world, package and a durable local key. [Ashvale](../mods/examples/ashvale_demo/data/placements.json) supplies its forge crate through the package registry. [SceneComponents](../Jivat/common/world/scenecomponents.cpp) creates the collision even when graphics are absent.
- **Save checks.** [GameSession](../Jivat/common/game/gamesession.cpp) records requirements in `mods/requirements`. [MainWindow](../Jivat/common/mainwindow.cpp) validates them before releasing the live session. The constructor also checks direct loads before initializing scripts. A package that raises `state_schema` within its major version and ships `scripts/migrations.luau` may change its data and scripts: the session [converts its state](#update-a-mod-without-losing-saves). Otherwise restore the required versions or start a new game. There is no override. A failed migration stops the load, so a half converted state is never saved over the slot. The [slot contract](../Jivat/common/world/entityslot.cpp) checks major and state schema versions, effective collisions, gameplay inputs, scripts, patch files and geometry across worlds. A version-only compatible upgrade and texture overlays are safe. Without a migration, changes to script or data bytes, including whitespace, reject a slot.
- **Object behavior.** In standalone component scenes, [`components.define`](../sdk/v4/api.md#componentsdefineid-schema) binds event handlers to placement keys. Omit the package and corresponding scene bindings to run the base mechanisms. The [world data contract](../Jivat/tests/worlddata_contract.cpp) checks delayed delivery and rollback. RPG story triggers use a canonical `id` to select one target or a bare `handler` to select its group in registration order. A hook can cancel each target separately.
- **Checks:** `python3 scripts/gothic_mod.py validate|check|test`, `gothic-mod-runner`, C++ `gothic-modkit-phase1..5-contract`, `gothic-modkit-assets-contract`, `gothic-modkit-patches-contract` (`check-modkit-patches`), `gothic-modkit-ui-contract` (`check-modkit-ui`), `gothic-modkit-m5{a,b,c,d}-contract`, `gothic-modkit-m6{a,c,e}-contract` (`check-modkit-m6{a,c,e}`), `gothic-modkit-water-contract` (`check-modkit-water`), `gothic-modkit-v2-contract`, `gothic-modkit-upgrade-contract` (`check-modkit-upgrade`), `gothic-gltf-skin-test`, visual acceptance `scripts/check_modkit_ui.py`, Python tests `scripts/tests/{test_gothic_mod,test_mod_schemas}.py`, `launcher/core/tests/{test_mods,test_catalog}.py`, `server/tests/test_worldpack.py`.
- **Memory of residents.** Archetypes that share one `ai_persona` share its card, voice and community, and each remembers on his own under his archetype id. List a character placed as several archetypes in `ai/people.json` to give him one memory. See [npc-identity.md](npc-identity.md).
- **Limitations:** no arbitrary shaders or C++ plugins; per-mod limits `8 MiB` RAM and CPU budgets (`2.0 ms` callback, `0.25 ms` sync read-only hooks `trade.quote`/`damage.calculate`/`combat.formula`/`level.up`/`spell.cast`/`spell.mana`/`item.tooltip`/`dialog.can_show`/`dialog.choices`), max trigger/event nesting `8`; `mod reload --data` (default) preserves `runtimeId`s, `ModState`, and active session (rolling back on script error and rejecting structural world/archetype/`state_schema` or item `equip_effects`/`unequip_effects`/`armor_set`/`on_equip_script`/`on_unequip_script` changes with a `--full` hint; `ai/*.json` `WorldPack` changes need AI reconnect or `--full`); `mod reload --full` starts a fresh session without preserving unsaved in-memory state; UI text is UTF-8 covered by main + fallback atlases.
- **Development worktrees.** Use `scripts/new-worktree.sh <path> <branch>` or run `scripts/check-worktree-freshness.sh --sync` before editing. Both fetch `origin/main` and fast-forward or rebase clean branches. A conflict aborts the rebase and leaves the worktree for inspection. Check without `--sync` to avoid moving HEAD. Use `--no-fetch` only to check a cached ref. To automate initial checkout, including detached HEAD, copy the executable `scripts/check-worktree-freshness.sh` to `$(git rev-parse --git-path hooks)/post-checkout` in a trusted clone with no existing hook. Refresh the copy after script updates. Git skips this hook with `--no-checkout`. Set `GOTHIC_SKIP_WORKTREE_SYNC=1` for a pinned benchmark checkout.

---

### A standalone quest across a client restart

Build `Gothic2Notr`, `gothic-standalone-game-contract` and `gothic-mod-runner`.
Use a fresh destination outside the source tree. The [client check](../scripts/check_meadow_story.py)
asks the contract to stage `empty_game` and its generated meadow. It adds a guide, a quest,
two conditional replies and a Luau handler to that copy only. Omit the command to skip it.

```sh
set -eu
bin="$PWD/Jivat/build/jivat"
tmp="$(mktemp -d)"
run="$tmp/story"
python3 scripts/check_meadow_story.py "$bin" "$run"
export GOTHIC_MOD_RUNNER="$bin/gothic-mod-runner"
python3 scripts/gothic_mod.py validate "$run/game"
python3 scripts/gothic_mod.py check "$run/game"
```

The RPG client uses a fresh working directory and an explicit game and engine core.
On Linux the check also redirects HOME and the XDG data and config directories.
The first process creates the hero, selects the guide's only available reply, checks
the inventory change from zero to one and saves to slot 7. A second process loads
that slot, checks the herb is still present, selects the new reply and returns it.
The choice goes through the client's dialogue executor. This checks game state
and persistence, without testing pointer input, actor art or spoken audio.

On 2 January 2027 the Linux Vulkan client loaded the synthetic package generated
on Windows and repeated the full check with a package generated on Linux.
Both processes selected one reply from the same guide. Inventory counts
were 0 then 1 before saving, 1 then 0 after loading. Both Mod Kit validation commands
passed. File tracing showed no reads of Gothic II archives or its prepared base.
The client checked for an absent package-local `base.json`. A separate Windows
run over SSH reached the meadow but timed out before the first choice. Desktop
input and Windows save recovery remain unverified.

#### Campaign verification plan

Use the public RPG host for actor and inventory services. The script-only host
does not provide them. M5a–d and M7 in this guide and the [Gothic II contracts](map/tests.md)
supply examples of focused checks. Use M5a–c for item effects, rules and routines,
M5d for dialogue and chapter state, and M7 for standalone rules. The Gothic II
native story contract checks selected branches with stock data. The meadow uses
only public quest, inventory and dialogue operations and requires no SDK extension.
For a missing operation, first reproduce it in an independent package. The package
owns rules and balance, the Mod Kit owns public bindings and the engine owns shared
mechanisms. Follow the [architecture](architecture.md) for a documented extension
and retain the independent reproduction as its test.

| Campaign area | Package responsibility | Check on the converted game |
| --- | --- | --- |
| [Five worlds](https://github.com/kaifaty/GothicAI/issues/3519) | Surface, old and free mines, graveyard and temple | Check arrival, departure and persistent changes on return where possible. |
| [Six chapters](https://github.com/kaifaty/GothicAI/issues/3525) | Progression and chapter gates | Continue through admission, invocation, focus search, mine rescue, temple and finale. Reload before and after each gate. |
| [Three camps](https://github.com/kaifaty/GothicAI/issues/3532) | Membership and rival reactions | Start separate Old, New and Swamp Camp campaigns and finish each without debug state changes. |
| [Quests](https://github.com/kaifaty/GothicAI/issues/3531) | Conditions, journal, choices, rewards and failure | Compare each reachable outcome with the original. Check mutually exclusive paths separately and reject duplicate rewards. |

These are acceptance targets for [#3515](https://github.com/kaifaty/GothicAI/issues/3515).
The meadow exercises the shared package path only.

### A standalone scene without a player

[Solar Clock](../mods/fixtures/solar_clock/) uses the existing SDK v4 manifest. Set `"kind": "game"` and set `game.player_archetype` to the reserved value `"@none"`. An omitted or empty field still selects `PC_HERO`. Supply a player archetype to use the normal RPG path. Keep an existing game's choice consistent across saves.

The first blocked operation was starting a session without creating an actor. A Luau callback runs too late to cancel that step. The manifest reader now recognizes the explicit opt-out, `ModGameRules` skips the hero alias and `GameSession` starts the free camera 200 cm above the world start point. Without a player the free camera drives landscape residency. The package uses `ui.register_hotkey`, `modkit:hotkey`, `tx:set_time` and `tx:set_state` for the clock. It needs no NPCs, inventory, guild data or chapters.

From a configured build, use a fresh output directory. The generator adds the procedural meadow to the fixture. The source fixture alone has no terrain and is excluded from the store.

```sh
cmake --build Jivat/build --target gothic-standalone-game-contract Gothic2Notr
root="$PWD"
bin="$root/Jivat/build/jivat"
mkdir -p .bench-out
run=$(mktemp -d "$root/.bench-out/solar-clock.XXXXXX") || exit 1
"$bin/gothic-standalone-game-contract" &&
"$bin/gothic-standalone-game-contract" --write-solar-clock "$run/game" &&
(cd "$run" && "$bin/Gothic2Notr" --game "$run/game" --engine-core "$root/assets/engine-core" -nomenu -nointro)
```

Move the camera with the forward/back controls. Alt+7 selects midnight, then noon. After the first press use **Esc → Quick Save**, then **Esc → Load Quick Save** and press Alt+7 again. Keep the separate working directory so the quick slot cannot overwrite another game’s save. Expect noon and the saved viewpoint. The contract also checks full restart, data reload, absence of stock factions, session exit and the existing RPG template. A full reload starts a fresh game. This Gothic2Notr launch still links the RPG library and does not provide a general camera scripting API.

#### Running without the RPG library

Build the game first. Preparing the meadow is a separate step. From the repository root with a configured build, run

```sh
cmake --build Jivat/build --target engine-game
cmake --build Jivat/build --target gothic-scene-contract
root="$PWD"
bin="$root/Jivat/build/jivat"
mkdir -p .bench-out
run=$(mktemp -d "$root/.bench-out/game.XXXXXX") || exit 1
"$bin/gothic-scene-contract" --prepare mods/fixtures/solar_clock "$run/game" &&
(cd "$run" && "$bin/engine-game" --game game --engine-core "$root/assets/engine-core")
```

Move with WASD. Turn with Q/E or drag with the left mouse button. Alt+7 switches the clock. F2 reloads scripts and retains state. F3 starts a new session from the package on disk. F4 saves camera, clock and package state in `game-slots/<id>.sav` under the working directory. F5 loads it. Esc exits. These slots are separate from RPG saves.

Append `--script "$root/Jivat/tests/solar_clock.route"` to replay the checks in the window. Add `--headless` to run the same route without a graphics device. Scripted runs use a separate temporary slot.

The application accepts one script-only SDK v4 game with `@none` and a prepared world under `content/worlds/<lowercase world stem>`. It supports no actor, inventory, dependency or quest services. Use the full application for RPG packages. The meadow generator is a test fixture, independent of the runtime.

#### Beacon Relay

[Beacon Relay](../mods/fixtures/beacon_relay/scripts/main.luau) is a three-lamp puzzle. Press **F10** to start. F6 flips lamps 1 and 2, F7 flips 2 and 3, F8 flips 3. Match the target and press **F9** to send. A wrong signal keeps the current lamps. A correct signal brings back daylight and locks the switches. F10 starts the next round after a win or resets an unfinished round. F4 and F5 save and load progress, including the displayed message.

On Linux with the [build prerequisites](../README.md), use a fresh build directory. No Gothic installation, RPG library or game importer is needed to play.

```sh
root="$PWD"
mkdir -p .bench-out
run=$(mktemp -d "$root/.bench-out/relay.XXXXXX") || exit 1
cmake -S Jivat -B "$run/build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$run/build" --target engine-game
cmake --build "$run/build" --target gothic-scene-contract
bin="$run/build/jivat"
"$bin/gothic-scene-contract" --prepare mods/fixtures/beacon_relay "$run/game" &&
(cd "$run" && "$bin/engine-game" --game game --engine-core "$root/assets/engine-core")
```

Append `--script "$root/Jivat/tests/beacon_relay.route"` to replay the first two rounds. The window saves numbered PNGs in the working directory on `capture`. Add `--headless` for state checks only. Edit `wiring` and `targets` in the prepared package's `scripts/main.luau` and press F3 to test new rules.

The package uses `ui.register_hotkey`, `modkit:hotkey`, `state.get` and transactions with `set_state`, `set_time` and `set_hud`. The standalone host shows key labels and supports one HUD ID with an optional title and one to four `{type="text", text=...}` nodes. Text is single-line UTF-8 up to 256 bytes per field. Additional widget types, custom anchors and interactive nodes are unsupported. The HUD commits with the transaction and persists in an optional slot entry. Earlier slots open without a widget.

For package tooling, build `gothic-mod-runner` separately. Set `GOTHIC_MOD_RUNNER` to that executable, then run

```sh
pkg=mods/fixtures/beacon_relay
python3 scripts/gothic_mod.py validate "$pkg"
python3 scripts/gothic_mod.py check "$pkg"
python3 scripts/gothic_mod.py pack "$pkg" "$run/beacon_relay.gmod"
python3 scripts/gothic_mod.py verify "$run/beacon_relay.gmod"
```

The archive contains the source package. Prepare the meadow after unpacking.

## Quick start (5 minutes)

### 1. Create a fashion skeleton

```bash
python3 scripts/gothic_mod.py new my_alchemy --dir ./my_mods
```

A standard catalog structure will be created:

```text
my_mods/my_alchemy/
  mod.json                # manifesto, dependencies, list data/ and patches/
  data/
    items.json            # Data Stage Pass 1: articles (only in namespace my_alchemy:*)
    recipes.json          # crafting (station_scheme: BSANVIL, ALCHEMY, ...)
    quests.json           # (optionally) quest definitions
    dialogs.json          # (optionally) native dialogues NPC
  patches/
    balance.json          # (optional) Data Stage Pass 2: patches of other people's/your own records
  scripts/
    main.luau             # hooks, events, timers, UI panels and settings (sandbox Luau)
    migrations.luau       # (optional) ModState migration between versions state_schema
  content/                # (optional) visual assets over VFS (textures, GLB, sounds)
```

### 2. Check the mod locally without running the game

```bash
python3 scripts/gothic_mod.py validate ./my_mods
python3 scripts/gothic_mod.py check ./my_mods
```

If the engine is built locally (`Jivat/build`), `check` will additionally run the C++ headless runner `gothic-mod-runner` (download manifests check Pass 1 + Pass 2, compile and run Luau in the sandbox).

### 3. Launch in the game or through the launcher

- Directly via the engine: Transmit `--mods /абсолютный/путь/к/my_mods` (or `JIVAT_MODS=...`).
- Through Launcher: copy the folder to `~/.local/share/gothic-ai/mods/` or pack it into `.gmod` and click **Settings → Mods → Install .gmod…**.
- While playing, edit `data/*.json`, `patches/*.json`, `ui/*.json`, `strings.json`, or `scripts/*.luau` and hot-reload without restarting the world via **Mod Hub (`F11` / `Alt+M`) → Reload Data & Scripts** or Marvin `mod reload` (`mod reload --data`, state-preserving and transactional). For structural edits (adding/removing worlds, removing active item/NPC/spell archetypes, changing `state_schema`, changing an item's `equip_effects`/`unequip_effects`/`armor_set`/`on_equip_script`/`on_unequip_script`, or reloading `content/` assets), save first if needed and run `mod reload --full` — note that `--full` tears down the active session and starts a fresh session without preserving unsaved in-memory progress.

---

### Update a mod without losing saves

A save remembers the data and scripts of every package it was made with. To let players go on after an update of a mod:

1. Keep the major version and raise the minor one or the patch.
2. Raise `state_schema`, even when the saved keys stay the same.
3. Ship `scripts/migrations.luau` with `migrate(from_schema, to_schema, state)`. Return `state` unchanged if there is nothing to convert.
4. Leave world geometry and the collisions of placements as they were. A change there still needs a new game.
5. If another mod relies on the update, raise the version in its `dependencies`.

Check it before publishing, on a save made with the previous versions. The save may come from the game or from `make-save`, which starts the mods in an empty world:

```bash
python3 scripts/gothic_mod.py make-save ./old_mods ./old.sav
python3 scripts/gothic_mod.py check-upgrade ./old.sav ./new_mods
```

`check-upgrade` needs the built `gothic-mod-runner`. For a save made in the game, name the standalone game or the prepared base with `--game <dir>`: a save does not say whose geometry it uses, and without the game a resource missing from the mods gives only a warning. It loads a copy of the save by the same rules as the game, prints what each migration changed, loads the converted copy once more to see that nothing is converted twice, and verifies that the save file is still the same. An update must keep `components.define` declarations of worlds the player has visited: version, config, state, events, commands and placements have no migration. It must also keep the number, ids and order of the `mobs` of such worlds. The same holds for a placement with a collision: its mesh, mass, `pos` and `yaw` stay, or saved characters could end up inside it or without a floor. A migration starts from `state_schema` 1 or higher. `--out <new.sav>` keeps the converted `mods/*` sections for `inspect-save`, not for playing. The exit code is 1 if the game would refuse the save.

[`mods/upgrade_example/`](../mods/upgrade_example/README.md) is a pair of dependent mods with a compatible and an incompatible update.

Limitations: only mods are checked, not a standalone game package or the base game. The stock items of Gothic are not known to the check, so a patch of one is not verified. An item that the update removed is only a warning: the player loses it.

##  `mod.json` Manifest and Loading Procedure

```json
{
  "id": "ember_smithing",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "title": "Ember Smithing",
  "description": "Ковка раскалённого клинка на наковальне и разогрев углём",
  "author": "YourName",
  "state_schema": 2,
  "dependencies": { "core_lib": "^1.2" },
  "load_after": ["optional_pack"],
  "conflicts": ["incompatible_mod"],
  "data": ["data/items.json", "data/recipes.json"],
  "patches": ["patches/balance.json"]
}
```

Rules:
- **`id`**: `^[a-z][a-z0-9_]{0,63}$`. All entities created by the mode must use the prefix `<mod_id>:` (for example, the prefix, `ember_smithing:ember_blade`).  `gothic:` Prefix Reserved Behind Basic Game.
- `sdk_api` is mandatory for each game, add-on, core package and catalogue entry. The runtime, packer and launcher accept `4.0`, `^4.0`, `4.0.0` and `^4.0.0`. Resolve the entire enabled dependency set before running scripts. Use `JIVAT_MODS_DISABLED` to exclude an unused package. An enabled dependent still requires it.
- **Deterministic loading order:** topological sorting by `dependencies` (hard dependence) and `load_after` (soft if the mod is installed), with equality - lexicographically `id`. Cycles and active `conflicts` veer away. The active game counts as an installed package, so a mod may name it in `dependencies` (`base_gothic` for Gothic II). The engine and the launcher are checked on the same cases, [`mod_rules.json`](../Jivat/tests/mod_rules.json).
- **`dependencies`**: a list of ids, or an object that also names the required version: `"*"` (any), `"1.2.3"` (exactly this one), `"^1.2"` (from 1.2.0 up to the next breaking version; in `0.x` every minor version is a breaking one) or `">=1.2"`. Missing parts are zero and a suffix such as `-beta` is not compared. With a wrong version the engine and the launcher load no mods and name both packages, the required and the installed version.
- **`state_schema`**: whole `>= 1`. If the save version is smaller than the current one, the engine will call `migrate(from_schema, to_schema, state)` from the `scripts/migrations.luau`.
- **`scripts`** *(optionally)*: an array of Luau scripts relative paths (e.g, `["scripts/items.luau", "scripts/spells.luau"]`;  `..` paths or absolute deviations). If the field is not specified, the engine sequentially connects the found `scripts/items.luau`, `scripts/spells.luau` and `scripts/main.luau` to one isolated `lua_State` mode.
- **`kind`** *(optionally)*: `"mod"` (default: addon over the game) or `"game"` (standalone game launched with `--game <directory_or_id>` without Gothic II files).  `kind: "game"` requires `"game": { "entry_world": "ASHVALE.ZEN", "title": "...", "start_waypoint": "WP_ASH_START", "player_archetype": "ashvale_demo:hero", "ai_pack": "ai" }`, and v58+ saves are written `"game_id"`. Examples: [`mods/examples/empty_game/`](../mods/examples/empty_game/README.md) and full vertical slice [`mods/examples/ashvale_demo/`](../mods/examples/ashvale_demo/README.md).

---

## Data phase (Data Stage)

The engine loads the data into two strictly separated passes, after which `ContentRegistry` is frozen (read-only during the game):

1. **Pass 1 (`data/*.json`):** registration of new entities only in the own namespace `<mod_id>:*`:
   - `items`: `id`, `name`, `description`, `visual` (squirrell. `"ItMw_045_1h_Sword_Smith_02.3DS"`), `category` (`weapon_1h`, `weapon_2h`, `armor`, `potion`, `food`, `misc`, ...), `base_value`, `damage` (`edge`, `blunt`, `point`, `fire`, `magic`), `protection`, `cond_atr`/`cond_value`, `change_atr`/`change_value`, `flags`/`main_flag`/`material`/`spell`/`munition`/`mag_circle`/`scheme_name`/`text`/`count`, `stackable`, `ai_tags`, `default_props` (`quality`, `durability`, `max_durability`, `temperature`, `unique`, `custom`), and declarative `effects` (or root fields): `use_effects` (`restore`, `full_restore`, `permanent_attr` + `refill_stat`, `apply_status`, `remove_status`, `dispel_tag`, `script`), `equip_effects`/`unequip_effects` (`stat_delta`, `protection_delta`, `talent_delta`, `set_flag`, `script`), `armor_set` (`role`, `set_id`, `armor_flag`, `belt_flag`, `base_effects`, `bonus_effects`), `document` (`is_map`, `calls`), `map_preset` (`level_name`, `world_id`, `player_var`), `hotkey_group`/`hotkey_priority` and `on_use_script`/`on_equip_script`/`on_unequip_script`.
   - `spells`: `id`, `runtime_id`, `name`, `cost_mana`, `scroll_mana_cost`, `mana_per_level`, `is_charge`, `payment_mode` (`"scroll_or_rune"`, `"charge_step"`, `"scroll_or_drain"`, `"custom"`), `pre_cast_mode`, `spell_type` (`"bad"`, `"good"`, `"neutral"`), `target_collect_algo`/`type`/`azi`/`elev`, `time_per_mana`, `is_multi_effect`, `damage`, `damage_type` (string, array or bitmask), `range`, `cast_anim`, `vfx`/`sfx`, `effect_kind` (`"damage"`, `"heal"`, `"summon"`, `"transform"`, `"teleport"`, `"light"`, `"fear"`, `"shrink"`, `"status"`, `"custom"`), `heal_amount`, `summon`, `transform_npc`, `teleport_waypoint`/`world_id`, `light_preset`, `apply_status`/`victim_status`, `collision` (`mode`, `base_mask`, `dont_kill`, `elemental_modifier`, `exclude_guilds`, `caster_exception_guilds`, `max_target_hp_max`, `max_distance_cm`, `skip_gate_guards`, `wet_or_down_only`, `lightning_wet_probe`), `on_cast_hook`, `on_mana_script`, `on_execute_script`.
   - `statuses`: `id`, `tags`, `dispels_tags`, `blocked_by_tags`, `stack_policy`, `max_stacks`, `duration_ms`, `tick_interval_ms`, `magnitude`, `move_speed_scale`, `damage_outgoing_scale`, `damage_incoming_scale`, `stamina_regen_scale`, `armor_flat`, `hp_tick_delta`, `mana_tick_delta`, `vfx`, `sfx`, `ai_state_hint`, `control_flag` (`"none"`, `"freeze"`, `"sleep"`, `"flee"`, `"whirlwind"`, `"shrink"`, `"inflate"`, `"root"`), `damage_type`, `immune_guilds`.
   - `recipes`: `id`, `title`, `station_scheme` (MOBSI scheme in the world: `"BSANVIL"`, `"HERBPSI"`, `"LAB"`, `"STOVE"`, etc.,) `ingredients` (`[{ "item": "gothic:itmiswordraw", "count": 2 }]`), `outputs`, optional `hooks`.
   - `quests`: `id`, `title`, `section` (`"mission"`  `"note"`), `summary`, `initial_entry`, `ai_tags`, plus fields M5d: `topic_symbol`, `close_on_chapter`, `close_status` (`"obsolete"`/`"failed"`/`"success"`), `close_exclude_guilds`, `on_start_hook`, `on_complete_hook`.
   - `dialogs`: `id`, `npc` (symbol /ID NPC, e.g. `"VLK_412_HARAD"`), `title`, `nr`, `important`, `permanent`, `trade`, `requires_quest`, `requires_quest_status` (`"none"`, `"running"`, `"success"`, `"failed"`, `"obsolete"`), `requires_chapter_min`/`requires_chapter_max`, `requires_flags`, `requires_known_dialogs`, `lines` (`[{ "speaker": "hero"|"npc", "text": "...", "audio"?, "anim"? }]`), `actions` (`quest_start`, `quest_entry`, `quest_status`, `set_flag`, `add_flag`, `give_item`, `take_item`, `give_xp`, `set_chapter`, `trigger`, `set_routine`, `open_trade`, `end_dialog`, `emit_fact`), sub-election `choices` (`[{ "id", "title", "nr", "requires_flags", "lines", "actions", "end_dialog" }]`), `exec_hook`, `choices_hook`, `condition_symbol`, `info_symbol`.
   - `chapters` (M5d): `id`, `chapter` (`>= 1`), `title`, `subtitle`, `image`, `sound`, `duration_ms`, `close_quests`, `on_enter_hook`, `disabled`.
   - `triggers` (M5d): `id`, `handler`, `world`, `once`, `requires_chapter_min`, `requires_flags`, `actions` (the same 14 species as in `dialogs`), `stock_program`, `on_fire_hook`, `disabled`.
   - `factions`: `id`, `name`, `description` (plus optional configuration of the M5b: `guild_config`, `guilds`  `traits`/`is_tough_guy`/`calls_guards`/`jurisdiction`/`bothered_by_weapon`/`values`, a sparse matrix of `attitudes` and `monster_attitudes`, where `GIL_PUBLIC` in `freeze()` inherits undefined `values` fields from the `GIL_HUMAN`).
   - `rules` (expanded to M5b): `start_attrs`, `max_attrs`, `xp_thresholds`, `xp_base`/`xp_step`, `lp_per_level`, `hp_per_level`, `trade_multiplier` (synchronized in both directions with `trade.sell_multiplier`), `fall_damage_threshold`, `combat`, `combat_formula` (`mode`, `min_damage`, `non_crit_divisor`, `ranged_chance_*`, `attack_finish_distance`, `default_fall_gravity`), `progression` (`mode`, `allow_level_zero`, `xp_per_victory`, `xp_per_level_step`, `attr_learn_brackets`, `combat_talent_learn_brackets`, `fixed_talent_costs`), `trade` (`buy_multiplier`, `sell_multiplier`, `currency_item`), `crime` (`perception_distances`, `crime_expire_days`, `witness_exempt_guilds`, `jurisdictions`, `disguises`, `empty_loot_thresholds`, `beliar_penalty`), and `transfer` (`*_y`, `default_lockpick_item`, `notice_keys`).
2. **Pass 2 (`patches/*.json`):** compatible edits to already registered records (either your own or someone else’s modes from `dependencies`/`load_after`) without overwriting files in their entirety:
   - `"op": "merge"` / `"set"`  `"set": { ... }` object or `"field"` + `"value"`, `"remove"`, `"disable"`, `"array_add"` / `"array_remove"`; domain `"rules"` covers all subsections (`combat_formula.*`, `progression.*`, `trade.*`, `crime.*`, `transfer.*`), `"guilds"` domain patches `guild_config`, guilds by `id` or symbol (`"GIL_PAL"`, `values.*`) and `attitudes` (`"1->7"` or `{from, to, attitude}`, maintaining priority over `B_INITMONSTERATTITUDES`), the story domains `"quests"`, `"dialogs"`, `"chapters"`, `"triggers"` support editing all declarative fields (including `close_on_chapter`, `trade`, `choices`, `actions`, `requires_*`, chapter banners and `once`/`world` triggers);
   - `"op": "add_ingredient"` / `"op": "remove_ingredient"` recipe-box.

Examples of references are in [`mods/examples/`](../mods/examples/):
- [`ember_smithing`](../mods/examples/ember_smithing/) — items, recipes on the anvil, patches, `recipe.compute_props`, `item.use`, `tx:once`, `migrations.luau`, `content/`;
- [`guild_renown`](../mods/examples/guild_renown/) — intermode subscription to `ember_smithing:blade_forged` and hook trade `trade.quote`;
- [`forge_trial`](../mods/examples/forge_trial/) — native quests, Harad dialogues, faction reputation and `tx:emit_fact` facts for AI-NPC;
- [`ember_combat`](../mods/examples/ember_combat/) — battle hooks/spells/loot/tultips + full Mod-UI v1.4 (3 tab `Forgemaster Codex`, HUD, 3D preview, settings and hotcake);
- [`sluice_gate_demo`](../mods/examples/sluice_gate_demo/) — zero-engine-code `worlds[].water` canal basin, inflow source, drain sink, trigger/hotkey sluice control, and persistent flooding in pure JSON + Luau.

### Harad's shared decision

**How it works now.** Forge Trial 1.0.1 offers a shipment assignment
through the existing Harad dialogue. With no participant events the
original solo smithing quest remains available. To play the shipment
alone, bind one participant to a party. The server drives these
`forge_trial:` events through `GameSession::dispatchModEvent`.

1. After `harad_offer`, send `lead` with Harad as the target. Only
   the actor who accepted the offer can bind the persistent HERO and
   party IDs. This replaces the blade turn-in for this playthrough.
2. Send `plan` at Harad with `{plan = "escort"}` or `{plan = "intercept"}`.
   Each first proposal goes into that player's private journal. HERO's
   answer locks the shared quest entry. Anyone joining after that can
   accompany the group but cannot change the route or collect payment.
3. HERO targets the wolf (escort) or scavenger (intercept) with `hunt`.
   The native lethal combat hit by HERO unlocks `loot` on that corpse.
   One shipment seal goes to HERO. Reconnecting keeps the same actor.
4. Send `reward` at Harad. HERO must show the seal first. Each proposer
   can collect 150 gold once. The same transaction records the payment,
   a personal note and Harad's trust (+10 for agreement, +5 otherwise).
   Harad's death during the mission fails it and stops further payments.
5. Send `cross` when HERO leaves the 30 m radius around the original
   meeting point in the same world. Completion preserves the seal and
   lets unpaid proposers return to the living smith.

**Checks.** Build `check-modkit-phase3` for the legacy solo trial,
speaker identity, conflicting proposals and Harad's death. With prepared
Gothic II data, run `gothic-modkit-phase3-contract --episode GAME_DIR`.
It runs the same NEWWORLD.ZEN shipment with one, two and four players,
including one late arrival in the four-player group. Check the eight
`M11B` rows per run. After save/load expect one seal and 1, 2 and 3
payments respectively, unchanged on replay.

**Limits.** This is one scripted server episode in the example package.
The host supplies the encounter, proposals and action timing. Personal
notes and trust live in package state. There is no new client UI,
network transport test or general conversion of campaign scripts.
The scenario advances HERO's position in one-metre steps. The boundary
is a quest trigger within one loaded world. This does not measure asset
streaming, locomotion or frame continuity.

---

### Component placement in SDK 4

For an existing interaction use `placement_key` from the compiled world's `scene.json`. Copy the complete key unchanged. Source object names and transient row numbers cannot identify a placement. New saves require v65. Rebuild the base and start a new game after changing formats.

Add `data/placements.json` to the manifest's `data` array. This [example](../mods/examples/ashvale_demo/data/placements.json) produces `ASHVALE.ZEN/ashvale_demo/forge_crate`.

```json
{
  "placements": [{
    "id": "ashvale_demo:forge_crate", "kind": "entity",
    "world_id": "ashvale_demo:valley", "pos": [-1040, 45, 490],
    "components": {"model": "ASH_CRATE", "collision": "ASH_CRATE", "mass_kg": 18}
  }]
}
```

Positions use centimetres. The independent model and collision keys resolve in `content/meshes/meshes.json`. Omit mass for a static collision. A dynamic body needs a collision and a positive absolute mass. Patch `components.mass_kg` or `components.collision` through the `placements` domain. Placement kind is immutable. Use [physics rules](../sdk/v4/schemas/data/physics_rules.schema.json) for classification by asset name. The multiplier there only scales computed mass.

Build a standalone game with `python3 scripts/build_ashvale_world.py --stage-game .bench-out/ashvale_demo`. The world builders write a provider and keys for authored lights. Use `python3 scripts/check_ashvale_visual.py --skip-stage --stage .bench-out/ashvale_demo` to check the staged game. `gothic-ashvale-demo-contract --staged-dir .bench-out/ashvale_demo` also checks the physical crate across a save and reload.

### Water bodies, sources, sinks and flow

Declare dynamic volumetric water in `data/worlds.json` under `worlds[].water` (validated against [`sdk/v4/schemas/data/worlds.schema.json`](../sdk/v4/schemas/data/worlds.schema.json) and patchable in `patches/*.json` via `water.bodies`, `water.sources`, and `water.sinks`):

- **`bodies[]`**: `id` (unique per world), `shape` (`"box"`, `"cylinder"`, or `"sphere"`), `center` (`[x,y,z]` or `{x,y,z}` in cm), shape dimensions (`half_extents` for `"box"`, `radius` + `half_height` for `"cylinder"`, `radius` for `"sphere"`), `default_level` and/or `level` (at least one required; cm), `min_level` / `max_level`, `viscosity` (`>= 0`, `1.0` default), `recovery_rate` (`>= 0`, cm/s back toward `default_level`, `25.0` default), `flow` (`vec3` cm/s ambient current), and `persistent` (`false` default).
- **`sources[]` / `sinks[]`**: `id`, `body_id` (must resolve to a body in the same world), `pos` (`vec3` cm), `radius` (`> 0` cm), `rate` (`>= 0` cm/s), optional `flow` (`vec3` cm/s directional stream; `[0,0,0]` applies outward radial flow for sources and inward suction for sinks scaled by `rate`), and `enabled` (`true` default).
- **Validation**: both `scripts/gothic_mod_schemas.py` and C++ `ContentRegistry` (including post-patch `freeze()`) report `<file_path>: <field_path>: <reason>` on invalid shapes, out-of-range bounds/viscosity/rates, duplicate IDs, or dangling `body_id` references.
- **Luau queries (read-only safe)**: `query.water_at(pos | x, y, z)` returns `WaterSample` (`{ submerged, surface_y, depth, flow, viscosity, body_id }`; overlapping bodies pick highest `level`, and points below `floorY` fall back to static world water), `query.water_body(body_id)`, `query.water_source(source_id)`, and `query.water_sink(sink_id)`.
- **Transactional mutations (`world.transaction`)**: `tx:set_water_level(body_id, level, opts?)`, `tx:set_water_flow(body_id, flow, opts?)`, `tx:set_water_viscosity(body_id, viscosity, opts?)`, `tx:set_water_source(source_id, opts)`, `tx:set_water_sink(sink_id, opts)`, and `tx:reset_water_body(body_id, world?)`. Read-only hooks block water mutations with rollback and fault counting. Out-of-range domain errors (e.g., `level` outside `[min_level, max_level]`, negative `viscosity`/`rate`, `radius <= 0`, or targeting an inactive `world` with `persistent = false`) roll back and return `(false, err)` cleanly without silent clamping or script faults.
- **Persistence**: transient edits (`persistent = false`) relax toward `default_level` at `recovery_rate` and do not survive saves; `persistent = true` bodies/ports save per world in `"worlds/<w>/water-state"` (`SaveArchive::Current == 65` unchanged) and across world transitions/resets in `"game/water-overrides"` (keyed by `canonicalWorldKey`), applied as an authoritative post-load overlay (including `reset_water_body` tombstones) over parked `WorldStateStorage` snapshots.
- **Limitations & example**: `WaterVolumes` is a CPU physics/query/flow/viscosity primitive only (zero game-specific sluice or quest logic in C++); GPU `WaterSolver` / `WaterMap` surface mesh rendering is separate and not updated by `WaterVolumes`. See [`mods/examples/sluice_gate_demo/`](../mods/examples/sluice_gate_demo/) for a zero-engine-code sluice gate package (`F8` hotkey / triggers).

##  Luau scripts, sandbox and transactions

Each mode is performed in a separate `lua_State` (`luaL_sandbox` + `luaL_sandboxthread`). File I/O, OS, `package`, `debug`, `loadfile` and `dofile` removed.

### Tight security budgets (`ModHostConfig`)

| Parameter | Limit | What happens when you exceed |
|---|---|---|
| Memory in one fashion | `8 МиБ` | OOM it's only this fashion that interrupts |
| Initialization / `mod reload` / migration | `50 мс` | Interrupt watchdog, rollback |
| Ordinary callback (event, timer, `item.use`, `item.use_effect`, `item.equip`, `item.unequip`, `spell.execute`, `dialog.exec`, `chapter.enter`, `trigger.fire`) | `2.0 мс` | Recoiling of active transaction, +1 to the failure counter |
| Synchronous read-only hooks (`trade.quote`, `damage.calculate`, `combat.formula`, `level.up`, `spell.cast`, `spell.mana`, `item.tooltip`, `dialog.can_show`, `dialog.choices`) | `0.25 мс` | Interruption watchdog;  `world.transaction`/`state.set` is prohibited |
| Depth of nesting events | `8` | Further recursion of events is discarded |
| Quarantine for successive failures | `5` | The mod automatically shuts down until `mod enable` /reboot |

### Atomic changes through `world.transaction(fn)`

All mutations in the world are performed only inside `world.transaction(function(tx) ... end)`. First, the preconditions are checked, and only if the entire callback ended without errors and did not go beyond the budget, the plan is fixed entirely:

- Inventory and parameters: `tx:consume_item`, `tx:give_item`, `tx:set_item_props`, `tx:modify_gold`, `tx:add_xp`, `tx:modify_attr` (`"hp"`, `"hp_max"`, `"mana"`, `"mana_max"`, `"str"`, `"dex"`, `"lp"`).
- Condition and Events: `tx:set_state(key, scalar)`, `tx:once(key, fn)` (will work no more than once on preservation, stored in the `mods/once.json`), `tx:emit_event(name, payload)`, `tx:toast(message)`.
- Story, chapters, triggers, reputation and AI-NPC: `tx:quest_start`, `tx:quest_entry`, `tx:quest_status`, `tx:set_flag`, `tx:add_flag`, `tx:set_chapter` (Subject to the single chapter of C `chapter.enter`, closing quests and banners), `tx:mark_dialog_known`, `tx:fire_trigger`, `tx:play_dialog_line`, `tx:modify_reputation`, `tx:set_routine`, `tx:emit_fact(fact_id, text, opts)` (writes fact in `mods/facts.json` and projects `mod_fact` into an AI server when connected `ai_bridge`; it works safely and safely `GOTHIC_AI=0`). Story requests: `query.chapter()`, `query.flag(name)`, `query.knows_dialog([npc,] dialog_id)`, `query.string(key)`;  `dialog.can_show`, `dialog.choices`, `dialog.exec`, `chapter.enter`, `trigger.fire` and Event Hooks `quest.changed`. The story state is saved in `ModStateStore` (`mods/state/__story.json`, `mods/once.json`, `mods/quests.json`) without changing the binary format v59.
- UI documents: `tx:show_panel(spec)`, `tx:close_panel()`, `tx:set_hud(spec)`, `tx:remove_hud(hud_id)`, `tx:show_document(doc_spec)`, `tx:print_screen(msg, x, y, font, sec)` (`tx:print_notice`), `tx:toast(msg)`.
- Statuses, visuals and transformations (M5a): `tx:apply_status(ent, status_id, src?)`, `tx:remove_status(ent, status_id)`, `tx:modify_talent(ent, talent, delta)`, `tx:play_vfx(fx, origin, target?, ...)`, `tx:play_ani(ent, ani)`, `tx:standup(ent, quick?)`, `tx:transform_npc(ent, npc_sym)`, `tx:transform_back(ent)`.
- Water volumes, flow & viscosity (#2626): `tx:set_water_level`, `tx:set_water_flow`, `tx:set_water_viscosity`, `tx:set_water_source`, `tx:set_water_sink`, `tx:reset_water_body` (paired with `query.water_at`, `query.water_body`, `query.water_source`, `query.water_sink`).
- Per-ID effects hooks and queries (M5a): `hooks.register("item.use_effect" | "item.equip" | "item.unequip" | "spell.mana" | "spell.execute", "mod:id", fn)` it is recorded in the Canonical Index ID (Not a bad declarative record is being written watchdog); `query.{guild,is_player,is_dead,is_unconscious,talent,npc_flag,has_transform}`, bridge-of-compatibility G2 `bridge.{get_int,set_int,get_text}`.

The full list of hooks (`hooks.register`), events (`events.on`), queries (`query.*`), status/timer/bridge APIs, and types is described in [`sdk/v4/api.md`](../sdk/v4/api.md), [`sdk/v4/gothic_sdk.d.luau`](../sdk/v4/gothic_sdk.d.luau), [`sdk/v4/llms.txt`](../sdk/v4/llms.txt), and the 51 Draft 2020-12 schemas under [`sdk/v4/schemas/`](../sdk/v4/schemas/index.json).

---

## Mod interface (Mod-UI v1.4) and In-Game Mod Hub

The engine provides four native UI layers in the style of Gothic (without HTML and without access to GPU from the engine Luau):

1. **`CraftingMenu`** — automatically opens at crafting stations (e.g., the `BSANVIL` anvil) for all recipes of that station, draws a recipe list, ingredients and a rotating 3D preview of the result.
2. **`ModPanelMenu` (`tx:show_panel`)** — modal declarative windows (`360..980 × 240..680 px`, maximum `96` nodes, depth of wood up to `6`):
   - Explanation and output (v1.1): `vstack`, `hstack`, `card`, `text`, `kv`, `bar`, `badge`, `button`, `item_preview` (3D-mesh of the subject), `image` (text from the subject VFS/`content/`), `divider`, `spacer`.
   - Interactive Controls (v1.2): `tabs` (up to 8 tabs) `list` (up to 48 lines, `1..12` visible) `toggle`, `slider`, `input` (up to 128 characters). Change of any control sends an event `modkit:panel_change` (`{ panel_id, control_id, kind, value, player }`), pressing a button/action — `modkit:panel_action` (`{ panel_id, action_id, player }`).
3. **`ModHudOverlay` (`tx:set_hud` / `tx:remove_hud`)** — permanent non-blocking HUD widgets in 8 safe anchors (`top_left`, `top_center`, `top_right`, `middle_left`, `middle_right`, `bottom_left`, `bottom_center`, `bottom_right`), width `120..420 px`, up to `24` nodes per widget  `4` mod widgets and `12` total.
4. **In-Game Mod Hub (`gothic:mod_hub`, `F11` / `Alt+M`)** global `ui.*`:
   - `ui.register_panel({ id, title, description?, category?, icon_item? })` — adds a panel to the Mod Hub directory with live 3D preview of `icon_item` subject (up to `8` on mod / `48` total).
   - `ui.register_setting({ id, label, kind = "toggle"|"slider"|"choice", default, min?, max?, step?, options? })`  `ui.get_setting(id)` is the declarative settings in the **Settings & Keys** Mod Hub, saved in `ModState` under the key `cfg:<id>` without changing the save format (up to `16` on mod / `96` total; shift-over `modkit:setting_changed`).
   - `ui.register_hotkey({ id, label, default_key?, panel_id? })` — reassignable key to `ModState` (`hotkey:<id>`, up to `6` on mod/ `24` of all). When pressed, `modkit:hotkey` sends and, if given `panel_id`, opens / closes the panel itself.
   - **Allowed pool of 24 conflict-free keys:** `F6`–`F10`, `Alt+1`–`Alt+9`, `Alt+G`, `Alt+H`, `Alt+J`, `Alt+K`, `Alt+L`, `Alt+N`, `Alt+P`, `Alt+R`, `Alt+U`, `Alt+Y`.

> Write UI lines in UTF-8. The engine draws familiar letters in the original font Gothic and uses a spare atlas for those missing, including `Ёё«»—…№`. Rare symbol outside both atlases gets replacement glyph. The value of the string in the script is retained.

---

## Visual assets (`content/`)

The optional `<mod_id>/content/` folder is automatically mounted over the base VFS in order of mod loading (the later mod overrides the earlier mod). Modern open formats are supported:
- `content/textures/*.dds` / `.png` / `materials.json` (PBR albedo/normal/ORM);
- `content/meshes/*.glb` + `meshes.json` (24-bone `humanoid_base.json` and opt-in 65-bone UE/MPFB `humanoid_ue65.json` with 37 CC0 clips, auto-selected for 65-bone rigs or via `"animations": "ue65"`);
- `content/models/`, `content/audio/`.

Original proprietary formats Gothic (`.vdf`, `.zen`, `.dat`, `.bik`, `.mrm`, `.mdm`, `.man`, `.mdh`, `.mms`, `.tex`, `.sgt`, `.dls`),  `.sav` and `.blend` **forbidden** for `.gmod` (packaging and checked `gothic-mod pack` / `verify`).

---

### Paired world NPC identities

A paired terrain package can replace the game’s NPC identity groups with
`worlds/oretrail/regional-npcs.json` in the selected content root. This is
world content loaded at session start. Use an array of groups, for example
`[{"variants":["example:scout","example:guide"],"routine":"requested"}]`.
Each group lists at least two distinct canonical NPC IDs in lookup order.
An ID may appear only once. Inserting a living variant reuses its actor and
takes the requested archetype’s daily routine with `requested`, or retains
the current routine with `keep`. Dead actors stay dead. An empty array
disables aliasing. Omit the file to inherit the game's groups.

### Paired world routes

The selected content root may replace the [game routes](../Jivat/data/base_gothic/regional-routes.json)
with `worlds/oretrail/regional-routes.json`. This replaces the complete file.
Include both `portals` routes to join Jharkendar and the `ocean` section for
swimming. Omitting either section disables that feature. Set `southWorld` to the map on
the negative Z side of `boundaryZ`. The current story region remains active
within `margin` centimetres on either side. Each entry in `routes` connects existing
`start` and `end` waypoints through `points` in global integer centimetres
(`[x,y,z]`, ground height). Generated names use `prefix` followed by a
one-based index and must be unique. Set `requiresMine` to true for links
that need the tunnel. An empty route array leaves the two waynets disconnected.

The first enabled route within `halfWidth` of `centerX` and `halfDepth` of
`boundaryZ` supplies the destination's `northEntry` or `southEntry` waypoint.
Otherwise the closest waypoint is used. Pair each entry with the corresponding
`northTrigger` or `southTrigger` on the departing side to replace that
specific level change with a walkable passage. Distances are in centimetres.

## Debugging, testing and acceptance

1. **Static Testing and headless Testing:**
   ```bash
   python3 scripts/gothic_mod.py validate ./my_mods
   python3 scripts/gothic_mod.py check ./my_mods
   python3 scripts/gothic_mod.py test ./my_mods
   ```
2. **Inspection of preservations with mod data:**
   ```bash
   python3 scripts/gothic_mod.py inspect-save ~/.local/share/Jivat/save_slot_1.sav --json
   ```
3. **Hot reboot in the game:**
   - Marvin (`B` → `MARVIN` → `B`, `F2`): `mod list`, `mod reload` (defaults to `--data`: state-preserving transactional reload of data, patches, UI, global tables, and Luau scripts), `mod reload --check` (says what `--data` would do with your edits, [changes nothing](#preview-a-reload)), `mod reload --data`, `mod reload --full` (destructive fresh-session restart that reloads `content/` layers and structural changes without preserving unsaved in-memory progress), `mod panel <id>`, `mod craft <recipe_id>`, `mod hub`, `mod disable <id>`, `mod enable <id>`.
4. **Automatic visual reception with screenshots:**
   ```bash
   python3 scripts/check_modkit_ui.py --host local --no-build
   ```
   The script runs deterministic test benchs (`modkit-crafting-ui`, `modkit-save-mismatch-ui`, `modkit-ui-v11`, `modkit-ui-v12`, `modkit-mod-hub`) and saves PNG screenshots to the screen `.bench-out/modkit-ui/`.

### Preview a reload

Run `mod reload --check` in the console after editing a package. It takes the same steps as `mod reload --data`, stops before applying them and lists every changed file. Data, object IDs, saved mod state, scripts and logs stay as they were.

For example, an author raised the price of an item, added a world and bumped `state_schema` of an addon:

```text
> mod reload --check
Preview: 'mod reload --data' would be rejected. Nothing was changed. Use 'mod reload --full' or undo the blocking edits.
[blocks] migrate: my_addon/mod.json (changed) - state_schema 1 -> 2 needs a migration, a hot reload does not run it. Save, then load that save: scripts/migrations.luau converts the state. 'mod reload --full' starts a new session instead
[blocks] full: my_game/data/worlds.json (changed) - Structural world change detected (added world 'my_game:cavern'); run 'mod reload --full' to rebuild worlds.
data: my_game/data/items.json (changed) - records are replaced, object ids stay, once the blocking edits are resolved
Loader: Reload data rejected: Structural world change detected (added world 'my_game:cavern'); run 'mod reload --full' to rebuild worlds.
```

With only the price changed, the same command answers:

```text
> mod reload --check
Preview: 'mod reload --data' would be accepted. Nothing was changed.
data: my_game/data/items.json (changed) - records are replaced, object ids stay
```

| Decision | Meaning |
|---|---|
| `data` | `mod reload --data` applies the edit |
| `full` | The edit needs `mod reload --full`. Without `[blocks]` the hot reload is accepted and leaves this file for later, as with `content/` assets and `ai/*.json` |
| `migrate` | `state_schema` changed. Load a save so that `scripts/migrations.luau` runs |
| `fix` | The loader rejects the file. The reason is its error |
| `unchecked` | The loader stopped at an error before it reached this file |
| `unused` | The reload does not read this file. It may be missing from `mod.json` |

`[blocks]` marks the edits that make the whole hot reload fail. The last line repeats the message of the real command.

**Limitations.** The preview needs a running game, because it compares the disk with the session. Files the reload does not read, such as assets, count as changed when they were written after the session started. A deleted asset or one copied with an older date is not listed. The trial runs the top level of your scripts and undoes their `state.set` calls. If two edited files changed the equip effects of one item, both are marked.

---

##  `.gmod` packaging and publication in GitHub Mod Store

### Prepared game and mod packages

Use this profile for a standalone SDK game with one entry world and authored skinned models. Start with `build-world` and place its runtime output in `content/worlds/meadow` for `meadow.zen`. Keep the authoring scene outside that directory. Use an exact three-part version. Add this object to the project's `mod.json` only if you have redistribution rights to every selected asset.

```json
{
  "distribution": {
    "profile": "jivat-1",
    "redistributable": true,
    "models": ["HERO"],
    "script_models": ["HERO"]
  }
}
```

The example shows the distribution field only. Keep the usual game or mod fields. Use uppercase keys in `content/meshes/meshes.json`, for example `{"HERO":{"glb":"hero.glb"}}`. Give each primitive a material name. For `CLOTH`, add `{"CLOTH.TGA":{"albedo":"cloth.dds"}}` to `content/materials/materials.json`. The two catalogs resolve files relative to their own directories.

```sh
python3 scripts/gothic_mod.py pack project dist/game.gmod --converter /path/to/content-convert
python3 scripts/gothic_mod.py verify dist/game.gmod --json
python3 scripts/gothic_mod.py install dist/game.gmod installed
python3 scripts/gothic_mod.py pack overlay dist/overlay.gmod --converter /path/to/content-convert
python3 scripts/gothic_mod.py install dist/overlay.gmod installed
python3 scripts/gothic_mod.py check installed
Gothic2Notr --mods installed --game sample_game --engine-core assets/engine-core
```

Use the engine build of the converter. Set `GOTHIC_MOD_RUNNER` to the built runner for native validation. The player needs the installed directories, engine and engine-core. The launcher can install the same archive. Use `--sha256` with a trusted archive digest when receiving a package. `pack-catalog` accepts the same converter option. The JSON line from `pack` lists individual sizes, dependencies, excluded source paths, archive bytes and elapsed milliseconds. Source exclusions include files replaced by prepared blocks.

**What ships**

| Input | Data in the package |
|---|---|
| Declared data, game rules, patches, UI, Luau and migrations | Runtime JSON and scripts. Model fields and logical GLB names become roots alongside `models`. Declare all models selected by scripts in `script_models`. Quoted GLB literals are checked. Computed names require author coverage. |
| Entry world from `build-world` | `world.json`, its unreferenced table, optional navigation mesh and only the generated GLB cells it lists. The Blender file and input scene stay outside. |
| Skinned GLB with embedded clips | [JSK1](asset-migration-converter.md#prepared-skeletons-and-skins) with rig, skin and clips. Each unique model gets one file. Logical names can alias that file. `prepared.clips[filename][clip]` gives a byte offset, size and digest inside the uncompressed JSK1 member. The current engine decodes the whole selected JSK1 when creating a model. |
| Named materials | Only referenced albedo and optional normal and ORM DDS maps. Use flat DXT1, DXT3, DXT5, ATI2 or BC5U textures. The catalog addresses identical bytes once per package. |
| Static GPA1/GPM1, imported JCA1, JSA2, JMP1, world collision and cloth caches | Keep [prepared base files](asset-migration-converter.md#incremental-resource-compilation) local. Standalone static GLB projects can use the existing loose SDK workflow. The development GPA1 output has no standalone package reader in this profile. |
| Pipeline variants | Ship the engine shaders. Pipeline warmup and driver caches belong to the target device. |

**Updates and recovery**

A prepared overlay sets `"dependencies":{"sample_game":"1.0.0"}` and lists the models it supplies. To replace a model, its embedded clips and materials, reuse its logical key. The game files stay in the game package. Order overlays with `load_after`. The last loaded definition wins. Disable the overlay in the launcher or set `JIVAT_MODS_DISABLED=mod_a,mod_b` and restart. The installed base stays intact.

Install a new archive with the same ID to update. The installer checks the profile, exact game version, references, sizes and digests, writes a new directory and switches `current` atomically. An incompatible game upgrade is refused while dependent packages require the old version. Remove those overlays first and install compatible versions after updating the game. A failed stage leaves the previous pointer intact. Correct the reported resource or free space and retry. To roll back, reinstall a verified previous archive. Old generations remain until package removal so readers can keep using their paths. Export includes only the active generation.

The [shared package reader](../launcher/core/src/gothic_launcher/prepared.py) checks JSK1 clip metadata during packing, verification and installation. Tracks must reference distinct bones in increasing order within the skeleton's palette of 1–255 nodes. A synthesized idle must be a single `S_RUN` frame on node 0. For a clip error, rebuild the model and its embedded tracks together. The [runtime decoder](../Jivat/common/graphics/mesh/cookedglb.cpp) checks the mesh, rig and individual pose values when loading the selected model.

**Limits and checks**

The 512 MiB expanded archive limit still applies. This profile covers one game per installation with its overlays. External animation libraries, AI packs, additional worlds, custom landscape textures and custom material properties are outside this profile. Omit `distribution` to use ordinary SDK packaging for other content. Keep a separate installation for loose packages. Never redistribute original game data or its derivatives.

For the [prepared package release check](../reports/engine/2026-12-31-prepared-resources/README.md#installation), install into an empty directory on a machine without the source tree. Check both the material and the clip length after changing overlay order. Reject a damaged update and verify that the active generation still starts. Disable the overlays and repeat the check against the game alone.

To reproduce the test, run `gothic-standalone-game-contract --write-world <new-directory>`, set `GOTHIC_TEST_MEADOW` to its `content/worlds/meadow` and `GOTHIC_CONTENT_CONVERT` to the engine converter. Run `pytest scripts/tests/test_gothic_mod.py::test_prepared_packages` and use its installed `mods` in a clean directory with the engine-core files. Run `gothic-modkit-assets-contract --prepared-scene MODS ENGINE_CORE 46 BLUE.TGA`. Install `mod_a_last.gmod` and expect `31 RED.TGA`. Disable both overlays and expect `16 CLOTH.TGA`. The contract loads the player in a headless game session, calls Luau and checks the actual GPU texture in a second resource session.

### 1. Collect and verify deterministic `.gmod`

```bash
python3 scripts/gothic_mod.py pack ./my_mods/my_alchemy ./dist/my_alchemy-1.0.0.gmod
python3 scripts/gothic_mod.py verify ./dist/my_alchemy-1.0.0.gmod
```

The command will output SHA-256 and size in bytes. Repackaging the same source gives a byte-identical archive and the same `sha256`.

### 2. Publish the release in your repository on GitHub

Upload `my_alchemy-1.0.0.gmod` to your repository’s GitHub Release (e.g., `v1.0.0` tag) and you’ll get a direct HTTPS link of the kind:
`https://github.com/<user>/<repo>/releases/download/v1.0.0/my_alchemy-1.0.0.gmod`.

### 3. Add the mod to the official GothicAI directory (via the PR)

Open up Pull Request in `kaifaty/GothicAI`adding a record in [`mods/community-catalog.json`](../mods/community-catalog.json):

```json
{
  "schema_version": 1,
  "mods": [
    {
      "id": "my_alchemy",
      "version": "1.0.0",
      "sdk_api": "^4.0",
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

Before PR, check the file locally:

```bash
python3 scripts/gothic_mod.py validate-catalog mods/community-catalog.json
```

After the merger, PR workflow [`.github/workflows/mods-catalog.yml`](../.github/workflows/mods-catalog.yml) will automatically reassemble and publish the updated `catalog.json` in a rolling release [`mods-catalog`](https://github.com/kaifaty/GothicAI/releases/tag/mods-catalog). The mod will immediately appear in all players in the launcher in the **Fashions → Catalogue (GitHub)** tab with SHA-256 check and dependency autoset.

### Alternative catalogue of the GitHub

Any author or community can keep their page in a separate repository: compile a release with the `python3 scripts/gothic_mod.py pack-catalog <папка_модов> dist --base-url "https://github.com/<owner>/<repo>/releases/download/mods-catalog"`, pour in `*.gmod` and `catalog.json` release `mods-catalog` and specify in the launcher setting `mods.catalog_url` address `github:<owner>/<repo>` (or `github:<owner>/<repo>@<tag>`).

---

## Plan and log

- #3298 checks JSK1 track bindings and synthesized idle metadata before [activating an update](#prepared-game-and-mod-packages).

- #3308 added prepared game and overlay packages, clip offsets and atomic generation selection. See [the workflow](#prepared-game-and-mod-packages).

- #2805 added the [shipment episode](#harads-shared-decision) to Forge Trial 1.0.1. Schema 2 preserves existing solo state.

2026-12-26 — [#2290](https://github.com/kaifaty/GothicAI/issues/2290). `mod reload --check` [previews a reload](#preview-a-reload). The reload and the preview share one preparation step in `common/modkit/modhost_reload.cpp`. The M6c contract compares each preview with a real reload of a copy.

2026-12-26 — [Solar Clock](#a-standalone-scene-without-a-player) exercises playerless startup, camera input, hot reload and slot persistence (#2494).

2026-12-25 — [#2492](https://github.com/kaifaty/GothicAI/issues/2492). M5d checks
veto, nested presentation, source dialog patches and chapter persistence. M5b checks
training prices and M7 uses a custom chapter global. The importer validates campaign
group sizes. The placement reader preserves group order and the native world reader
checks resolved spawns against the raw lists.

2026-12-25 — [#2490](https://github.com/kaifaty/GothicAI/issues/2490). NPC spell choice now uses package rules without a per-tick Luau call. M5a checks the imported Seeker rotation, profiles, standalone control effects and impact timing. M5c compares identical spells across owners.

2026-12-25 — [#2489](https://github.com/kaifaty/GothicAI/issues/2489). M5c covers standalone trade and routine items plus Kardif’s bonus and saved food choice in Gothic II. The patches contract checks SDK v4 aliases. Removed the unreachable Cornelius and Diego routine branches after checking that no caller supplies their actor and route callbacks. Imported story programs are unchanged.

2026-12-25 — [#2488](https://github.com/kaifaty/GothicAI/issues/2488). M5a checks rejected equipment and the imported Beliar handler. The handler reads patched crime rules and applies HP and visual effects in one transaction.

2026-12-25 — [#2487](https://github.com/kaifaty/GothicAI/issues/2487). The active game now owns short item symbols, currency and lockpick selection. The M5b contract covers standalone trade, reload and imported Gothic IDs.

2026-12-25 — [#2486](https://github.com/kaifaty/GothicAI/issues/2486). GameSession now reloads the package selected at startup. The M6c and world mob state contracts check faction isolation and the directory-only fallback.

2026-12-22 — [Stage 12](../reports/engine/2026-12-20-world-components/implementation.md#12-доказать-что-vob-остался-только-в-импортёре) moved world edits and saved interactions to placement keys.

- **2026-12-22.** SDK 4 introduced component placements, package checks before load and an Ashvale mass contract. See [stage 11](../reports/engine/2026-12-20-world-components/implementation.md#11-перевести-собственные-игры-моды-и-инструменты).

2026-12-21 — [Object behavior](../reports/engine/2026-12-20-world-components/stage-7.md). Reimport the base and rename `vob_function` to `handler` in trigger data and hook contexts. The stock game and component simulation keep separate save formats.

- 2026-12-22 — Restored chapter cancellation after immediate mirroring of script writes
  started overwriting the previous chapter. Moved the world entry check ahead of
  chapter-specific effects and verified a retry in the live M5d contract.

- **2026-11-28 — Phase 0–5 (modquita):** architecture on Luau, `ContentRegistry`, `ModHost` with sandbox and watchdog, atomic transactions, `CraftingMenu`, quests/dialogues/reputation/AI facts-NPC, fight hooks/spells/loot/tultips, stacks `content/`saves v58 + migrations, CLI `gothic_mod.py` ([architectural report](../reports/engine/2026-11-28-modkit-architecture/README.md)).
- **2026-11-30 — Mod-UI v1.1–v1.4, In-Game Mod Hub, distribution and GitHub Mod Store:**
  -  `UiNode` (12 base + 5 interactive controls) and permanent widgets `ModHudOverlay` ([v1.1](../reports/engine/2026-11-30-mod-ui-v1-1/README.md), [v1.2](../reports/engine/2026-11-30-mod-ui-v1-2/README.md)).
  - Built-in Mod Hub (`gothic:mod_hub`, `F11` / `Alt+M`) and `ui.register_panel` ([v1.3](../reports/engine/2026-11-30-in-game-mod-hub/README.md)).
  -  `ui.register_setting`, 24 conflict-free hotkey `ui.register_hotkey` in `ModState` and 3D `icon_item` in Mod Hub ([v1.4](../reports/engine/2026-11-30-mod-settings-hotkeys-hub-preview/README.md)).
  - Deterministic `.gmod`, SHA-256, URL installation, launcher reassembly ([distribution](../reports/engine/2026-11-30-modkit-distribution/README.md)) and GitHub Mod Store ([pole](../reports/engine/2026-11-30-github-mod-store/README.md)).
- **2026-11-30 — SDK v2.0 world-gatherer (`gothic-mod build-world`, Phase R2):**
  - Declarative `data/{worlds,npcs,mobs,spells,rules}.json`, transactional `tx:spawn_npc`/`despawn_npc`/`spawn_item`/`teleport`/`set_time`/`set_weather`/`set_camera_mode`/`play_sound`, request `query.entity_pos`/`entities_in_radius`/`time_of_day`/`world_id`/`level`/`rules`/`spell`/`npc_archetype`, events `modkit:world_loaded`/`zone_enter`/`zone_exit`/`npc_death`/`interact`/`level_up`/`tick` and read-only hooks `combat.formula` and `level.up`.
  - Pipeline `python3 scripts/gothic_mod.py build-world <scene.glb> --out <dir>` (`gothic-mod-runner --build-world` + spare Python-mode): cutting chunks `.glb`, check collisions Jolt, baking `navmesh.bin` via Recast/Detour, marker-extraction `START`/`WP_*`/`FP_*`/`ZONE_*`/`SPAWN_*`/`MOB_*`/`LIGHT_*` generation `data/worlds.json` ([plan RPG-engine](../reports/engine/2026-11-30-standalone-rpg-engine/README.md)).
- **2026-11-30 — Full border protection host → Luau (#1881):** `ModHost::invokeProtected` turns into one protected `lua_pcall` with watchdog argument preparation callback call and raw decoding of results (`lua_rawgetfield`/`lua_rawsetfield`/`lua_rawgeti`, strict `lua_type`)checks, isolating OOM during data transfer and harmful `__index` metamethamethodes.
- **2026-12-06 — Phase M2 (`base_gothic` as a single game package and `patches/*.json`):** `content-convert` unloads `base_gothic` (`mod.json` `kind: "game"`, 19 `data/*.json`, a single `content/*` without simlinks and superfluous copies); `ContentRegistry` full-on 17 domains, canonical aliases `gothic:*` ↔ `base_gothic:*`, patches `patches/*.json` conflict-based `ModHub`, hop-hook `Item`/`Npc`/`TradeDef`/`LootDef`/`Interactive`/`OU`/`SVM` and migration of root modes when loading saves v57–v59 (`gothic-modkit-patches-contract`).
- **2026-12-07 — Phase M3 (UI `ui/*.json` system declarative and `MENU.DAT` removal from the runtime):** `gothic-base-import` it unloads `base_gothic/ui/*.json`, `assets/engine-core/ui/*.json` sets the 0, `ContentRegistry` and `ModUiRenderer` support `ui_screens`/`ui_themes`, `ItemGrid`, `SaveSlotList`, `DocumentView`, `DialogChoices`, `KeyBind` and UI patches without `patches/*.json`  C++; all system screens and HUD transferred `uiRegistry()`, `menudefinitions.cpp` excluded `gothic-base-runtime` (`gothic-modkit-ui-contract`).
- **2026-12-08 — Phase M5a (decomposition `GameScript` → `rpg` + `scripts/{items,spells}.luau`):** `base_gothic` it discharges `data/{items,spells,statuses}.json` and `scripts/{items,spells}.luau` (`basegothic_effects.*`), `ModHost` supportive `"scripts"` quilt-ID  `item.{use_effect,equip,unequip}` / `spell.{mana,execute}` (`0` awakenings watchdog on non-hooky records, `spell.mana ≤ 0.25 мс`), `ItemEffectRuntime` and `SpellRuntime` (`rpg_effects.*`) perform effects for `ModGameRules` and `GameScript` (`gothic-modkit-m5a-contract`).
- **2026-12-08 — Phase M5b (declarative formulae of combat, progression, trade, crime and guild in `rpg`):** `base_gothic` unloads full `data/rules.json` and `data/factions.json` (`basegothic_rules.*`: `combat_formula`, `progression`, `trade`, `crime`, `transfer`, `guild_config`, 66 `guilds`, `attitudes`, `monster_attitudes`), added `"guilds"` patch domain with `modAttitudeOverrides` saved over `B_INITMONSTERATTITUDES` and the `GIL_PUBLIC` inheritance from `GIL_HUMAN` to `freeze()`, `trade.quote` is switched to a strict read-only budget `≤ 0.25 мс` (`FlagTradeQuoteHook`),  `ModGameRules`, `DamageCalculator` and `GameScript` delegate computation to a common layer `RpgRules` (`rpg_rules.*`, `gothic-modkit-m5b-contract`).
- **2026-12-09 — Phase M5c (declarative routines, perceptions and household activities in `rpg`):** `base_gothic` uploads `data/activities.json` and extended `data/routines.json`, `ContentRegistry` validates and patches `activities`/`routines`, `ModHost` adds the per-state of the hook `routine.enter`/`routine.exit`,  `RpgRoutineRuntime` (`rpg_routines.*`) supports autonomous NPC AI and routines without `GameScript` (`gothic-modkit-m5c-contract`).
- **2026-12-09 — Phase M5d (declarative plot, quests, dialogues, chapters and triggers in `rpg`):** `base_gothic` unloads `data/{quests,dialogs,chapters,triggers}.json` (`basegothic_story.*`, including `close_on_chapter`/`close_exclude_guilds`, `trade`,  1–6 and `StockStoryPrograms` + First-Input Triggers) `ContentRegistry` Adds Domains and Pass 2 Patches `chapters`/`triggers` and Extended `quests`/`dialogs` (`contentregistry_{story,patch_story}.cpp`),  `rpg` net-runtime `RpgStoryRuntime` (`rpg_story.*`, `rpg_story_host.cpp`) stores the story state in `ModStateStore` (`mods/state/__story.json`, `mods/once.json`, `mods/quests.json`) without changing the v59, `ModHost` adds `dialog.{can_show,choices,exec}`, `chapter.enter`, `trigger.fire`, `quest.changed`, `query.{chapter,flag,knows_dialog,string}` and `tx:{set_flag,add_flag,set_chapter,mark_dialog_known,fire_trigger,play_dialog_line}`,  `GameSession`/`GameScript`/`DialogMenu` connect hooks, sub-choices `openTrade`/`endDialog`, `KAPITEL` synchronization and `chapter.enter` cancellation before mutation (`gothic-modkit-m5d-contract`).
- **2026-12-05.**  v59 saves write game text to UTF-8. When reading v57 and v58, the engine compares the magazine titles and lines with the saved mod quests to save their original content UTF-8. The rest of the log is decoded from Windows-1251. [Conservation device](map/engine-streaming.md)
- **2026-12-13 — Phase M6 (`M6a–M6e`, SDK v3.0.0 consolidation):** unified SDK v3.0.0 SSOT (`sdk/v3/{gothic_sdk.d.luau,api.md,llms.txt}`, `sdk/v1/` retired), 47 Draft 2020-12 JSON Schemas in `sdk/v3/schemas/` enforced by `gothic-mod validate` and `mods-catalog.yml`, 4-tab Mod Hub `"Patches & Conflicts"` + Launcher `ModsPanel.svelte` conflict diagnostics + transactional `mod reload --data`/`--full`, optional 65-bone UE/MPFB rig `humanoid_ue65.json` with analytical 12-twist pass and 37 CC0 clips, and permanent E2E contract `gothic-modkit-m6e-contract` (`check-modkit-m6e`).
- **2026-12-13 — Phase M7a-1 (M6 debt closure & zero runtime Daedalus VM includes):** closed `#2189` (legacy schema aliases), `#2191` (`mod reload --data` now prunes removed status defs, restores legacy base fallback, caps launcher patch scans, and rejects item `equip_effects`/`unequip_effects`/`armor_set`/`on_equip_script`/`on_unequip_script` edits with a `--full` recommendation), `#2193` (removed non-melee `opt_frame`, added `T_BOWRELOAD` `MUNITION_PLACE`, preserved fast-path tracks with appended analytical twists), and `#2195` (`llms.txt` fixes); eliminated all 26 direct and 91 transitive Daedalus VM includes from the runtime `gothic` layer.
- **2026-12-14 — Phase M8 (`M8.0` + `M8a–M8f`, complete engine/modkit/AI decoupling):**
  - `M8.0`: added `scripts/new-worktree.sh` and `scripts/check-worktree-freshness.sh` so new worktrees always start on latest `origin/main`.
  - `M8a`: unified `RpgStoryProgramRunner` + `RpgStoryRuntime` on declarative `StoryIR` (`condition_ir`, `steps_ir`, `prepend_steps_ir`, `append_steps_ir`) backed by `ModStateStore`; moved G2 world transitions into `base_gothic/scripts/world_transitions.luau` (`world.enter`/`world.leave`, `tx:{spawn_item_at,play_video,call_story_ir,kill_npc}`, `query.{story_const,npc_alive}`); removed `bennetOreMission`/`bennetOreTeaching`/`game/bennet` and bumped save format cleanly to `v60` (`MinVersion = 60`, `gothic-modkit-m8a-contract`).
  - `M8b`: externalized `aivar_slots`, `guild_ecology`, `routine_behavior`, and `use_legacy_hit_scaling` into `data/rules.json`, added `ContentRegistry::activeGameNamespace()`, and wired fast-flag gated Luau AI hooks `perception.assess`, `ai_state.{enter,exit}`, `crime.report` (`gothic-modkit-m8b-contract`).
  - `M8c`: parameterized melee dodge (`rules.combat_melee`), archery (`rules.combat_archery`), navigation tolerances (`worlds[].nav_tolerances`), declarative `data/vob_physics.json` (`movable`, `destructible`, `cloth`), and fast-flag gated `combat.dodge` hook (`gothic-modkit-m8c-contract`).
  - `M8d`: retired the residual runtime `gothic` layer (`30 -> 0` files in `scripts/engine_layers.py`, invariant locked in `test_engine_layers.py`) and unified `GameSession::initMods()` so `base_gothic` and standalone `--game` use the same `loadGamePackage(...)` bootstrap.
  - `M8e`: generalized `wrath.py` (`PatronWrathService`) onto `WorldPack` (`ai/wraths.json`), moved all remaining G2 server domain literals into `gamedata/story_policy.json` (enforced by `server/tests/test_worldpack_hygiene.py`), implemented active **ModDesk v2** (`ai/tools.json` + save-branched declarative effects + C++ `ai.tool_call` hook, verified by `test_m8e_wrath_and_moddesk_v2.py`).
  - `M8f`: updated `sdkschema.h` + exported `sdk/v4/{gothic_sdk.d.luau,api.md}`, updated `sdk/v4/llms.txt` and `sdk/v4/schemas/` (51 schemas), showcased M8 features in `mods/examples/ashvale_demo/`, and updated docs/registries.
- **2026-12-15 — Worktree freshness.** Handle divergent branches in both helpers, fail on fetch errors and keep navigation benchmarks pinned to their recorded revision.
- **2026-12-26 — Updates of dependent mods ([#2291](https://github.com/kaifaty/GothicAI/issues/2291)).** The versions in `dependencies` were read and dropped, now they are checked. Since the component saves any change of a script rejected the slot before `migrations.luau` could run, so no update of a mod could keep a save. A package that raises `state_schema` within its major version and ships a migration is now let through, everything else stays as strict as before. A failed migration stops the load instead of leaving a warning in the log. Added `make-save`, `check-upgrade` and `mods/upgrade_example/`. Not run in the game.
- **2026-12-31 — Shared cases for mod versions and load order ([#2896](https://github.com/kaifaty/GothicAI/issues/2896)).** The engine and the launcher repeat these rules in C++ and Python, now both read `mod_rules.json`. The launcher no longer calls the active game a missing dependency and refuses three rare sets that the engine refuses. A common Rust library was [declined](../reports/infra/2026-12-31-mod-rules/README.md).

- #2600 added the [standalone application](#running-without-the-rpg-library) and separated its slots from those of the full RPG application.
- #2601 added [Beacon Relay](#beacon-relay) and text HUD support for standalone games.
- **2026-12-29 — [#2626](https://github.com/kaifaty/GothicAI/issues/2626) (Mod Kit volumetric water, flow, viscosity & persistence):** added `platform` `WaterVolumes` + `WaterVelocityField::Sample::viscosity` (`CollisionWorld` viscous drag and sleeping-body wake-up on flood/flow, `DynamicWorld::implWaterRay` cave vs flooded-chamber ray semantics, `MoveAlgo` calm/flowing viscosity damping and `waterRevision` invalidation), declarative `worlds[].water` (`bodies`, `sources`, `sinks`) with Pass-2 patches and file+field validation, SDK v4 `query.water_*` and transactional `tx:*_water_*` bindings, Save/Load (`worlds/<w>/water-state`) + cross-world `game/water-overrides` tombstones (`SaveArchive::Current == 65`), zero-engine-code [`mods/examples/sluice_gate_demo/`](../mods/examples/sluice_gate_demo/), and [`gothic-modkit-water-contract`](../Jivat/tests/modkit_water_contract.cpp) (`check-modkit-water`).
