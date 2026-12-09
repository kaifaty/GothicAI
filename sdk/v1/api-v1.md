# GothicAI Modkit SDK v2.0.0

Auto-generated from `OpenGothic/common/modkit/sdkschema.h`.

## Mod Layout

```text
<mod_id>/
  mod.json                # manifest: id, version, kind ("mod"|"game"), game?, sdk_api, state_schema, dependencies, load_after, conflicts, data, patches, scripts
  data/*.json             # Data Stage Pass 1: items, recipes, quests, dialogs, factions (+ guild_config, guilds, attitudes, monster_attitudes) + SDK v2.0 worlds, npcs, mobs, spells, statuses, rules (combat_formula, progression, trade, crime, transfer)
  patches/*.json          # Data Stage Pass 2: merge/set/remove/array_add/array_remove/add_ingredient/remove_ingredient patches (domains include rules, factions, guilds, etc.)
  scripts/items.luau      # Optional item use_effect/equip/unequip handlers (loaded before main.luau unless overridden by "scripts")
  scripts/spells.luau     # Optional spell mana/cast/execute handlers (loaded before main.luau unless overridden by "scripts")
  scripts/main.luau       # Runtime hooks, event listeners, timers (sandboxed Luau)
  scripts/migrations.luau # Optional: migrate(from_schema, to_schema, state) -> state
```

## Runtime Sandbox & Budgets

- **Isolation:** Each mod runs in its own sandboxed `lua_State` (`luaL_sandbox` + `luaL_sandboxthread`). File I/O, OS, `package`, `debug`, `loadfile`, and `dofile` are removed.
- **Memory limit:** Bounded custom allocator (`8 MiB` default per mod). OOM aborts only the offending mod.
- **CPU budget:** External watchdog (`2.0 ms` default per callback; `0.25 ms` strict budget for synchronous read-only hooks `trade.quote`, `damage.calculate`, `combat.formula`, `level.up`, `spell.cast`, `spell.mana`, `item.tooltip`). Infinite loops are interrupted and rolled back without affecting neighboring mods or the frame.
- **Fault isolation:** Exceptions, budget aborts, or attempting `world.transaction`/`state.set` inside a read-only synchronous hook roll back any active plan and increment the mod's fault counter.

## Global API

### `world.transaction(fn)`
Executes an atomic world mutation plan (`TxContext`). All checks run before commit; if any step fails or `fn` errors/times out, **nothing** is committed (no items consumed, no XP granted, no `state` changed, no events emitted).

- `tx:consume_item(entity, item_id, count [, min_quality [, min_temperature]]) -> boolean`
- `tx:give_item(entity, item_id, count [, props]) -> boolean`
- `tx:set_item_props(entity, item_uid, props) -> boolean`
- `tx:modify_gold(entity, delta) -> boolean`
- `tx:add_xp(entity, amount) -> boolean`
- `tx:modify_attr(entity, attr, delta) -> boolean` (`"hp"`, `"hp_max"`, `"mana"`, `"mana_max"`, `"str"`, `"dex"`)
- `tx:set_state(key, value)` — transactional mod state write (scalar: number, boolean, string)
- `tx:once(key, fn) -> boolean` — idempotent guard persisted in `mods/once.json`; runs `fn()` at most once per save
- `tx:emit_event(event_name, payload)` — buffered until commit; delivered to all subscribed mods in load order
- `tx:toast(message)` — buffered UI notification shown on commit
- `tx:quest_start(quest_id [, title [, section]]) -> boolean` — starts a mod quest in `ModState` and the native `QuestLog` (`"mission"` or `"note"`)
- `tx:quest_entry(quest_id, entry) -> boolean` — appends a journal entry to a started mod quest
- `tx:quest_status(quest_id, status) -> boolean` — updates quest status (`"running"`, `"success"`, `"failed"`, `"obsolete"`)
- `tx:modify_reputation(faction_id, delta) -> boolean` — adjusts persistent faction reputation (e.g. `gothic:blacksmiths`, `gothic:citizens`)
- `tx:set_routine(entity, routine_name) -> boolean` — switches an NPC's active routine via `GameScript::exchangeNpcRoutine`
- `tx:emit_fact(fact_id, text [, { scope, subject, tags }]) -> boolean` — records a persistent fact (`mods/facts.json`) and projects it to AI-NPCs (`mod_fact`) when `ai_bridge` is connected (safe no-op when `GOTHIC_AI=0`)
- `tx:show_panel(spec: PanelSpec) -> boolean` — opens or updates a native declarative Gothic UI panel (`ModPanelMenu`), supporting v1.0 flat `rows`, v1.1 composable `body` widget trees (`vstack`, `hstack`, `card`, `text`, `kv`, `bar`, `badge`, `button`, `item_preview`, `image`, `divider`, `spacer`), and v1.2 interactive controls (`tabs`, `list`, `toggle`, `slider`, `input`; max depth 6, max 96 nodes) plus optional bottom `actions`
- `tx:close_panel() -> boolean` — closes the active declarative mod panel
- `tx:set_hud(spec: HudSpec) -> boolean` — creates or updates a non-interactive persistent HUD widget owned by the calling mod (anchored in one of 8 safe zones: `top_left`, `top_center`, `top_right`, `middle_left`, `middle_right`, `bottom_left`, `bottom_center`, `bottom_right`; max 24 nodes per widget, max 4 widgets per mod, max 12 total)
- `tx:remove_hud(hud_id: string) -> boolean` — removes a persistent HUD widget owned by the calling mod
- `tx:spawn_npc(archetype_id, pos_or_waypoint) -> boolean` — spawns an NPC archetype (`data/npcs.json` or stock symbol) at `{ x, y, z }` or waypoint name
- `tx:despawn_npc(entity) -> boolean` — removes a non-hero NPC from the world
- `tx:spawn_item(item_id, pos [, count]) -> boolean` — spawns a ground item stack at `{ x, y, z }`
- `tx:teleport(entity, pos_or_waypoint [, yaw]) -> boolean` — moves an entity to `{ x, y, z }` or a named waypoint
- `tx:set_time(hour [, minute]) -> boolean` — sets world time of day (`0..23`, `0..59`)
- `tx:set_weather(weather) -> boolean` — sets weather preset (`"clear"`, `"rain"`, `"snow"`)
- `tx:set_camera_mode(mode) -> boolean` — sets camera mode (`"normal"`, `"first_person"`, `"dialog"`, `"free"`)
- `tx:play_sound(sound_name [, pos]) -> boolean` — plays a global or positional sound effect
- `tx:apply_status(entity, status_id [, source_entity]) -> boolean` — applies a declarative status effect to `entity`
- `tx:remove_status(entity, status_id) -> boolean` — removes a status effect from `entity`
- `tx:show_document(doc_spec_or_item_id) -> boolean` — opens a native document/map view from a canonical item ID or inline document spec
- `tx:modify_talent(entity, talent_name, delta) -> boolean` — adjusts an actor's combat/skill talent (`"1h"`, `"2h"`, `"bow"`, `"crossbow"`, `"mage"`, etc.)
- `tx:play_vfx(vfx_name [, origin [, target [, level [, damage [, damage_type [, is_projectile]]]]]]) -> boolean` — plays a visual FX from `origin` to `target`
- `tx:play_ani(entity, ani_name) -> boolean` — plays an animation on `entity` (alias: `tx:play_anim`)
- `tx:standup(entity [, force_quick]) -> boolean` — returns `entity` to standing state
- `tx:print_screen(msg [, pos_x [, pos_y [, font [, time_sec]]]]) -> boolean` — displays on-screen text
- `tx:print_notice(text) -> boolean` — displays a standard game notice message
- `tx:transform_npc(entity, npc_symbol) -> boolean` — transforms `entity` into `npc_symbol`
- `tx:transform_back(entity) -> boolean` — reverts a transformed entity back to its original form

### `events.on(event_name, handler)`
Subscribes to engine events (`modkit:item_crafted`, `modkit:dialog_chosen`, `modkit:quest_changed`, `modkit:reputation_changed`, `modkit:fact_recorded`, `modkit:combat_hit`, `modkit:spell_cast`, `modkit:open_panel`, `modkit:panel_action`, `modkit:panel_change`, `modkit:world_loaded`, `modkit:zone_enter`, `modkit:zone_exit`, `modkit:npc_death`, `modkit:interact`, `modkit:level_up`, `modkit:tick`) or custom mod events (`<mod_id>:<event>`). Interactive v1.2 controls emit `modkit:panel_change` with `{ panel_id, control_id, kind, value, player }`.

### `hooks.register(hook_name, [filter_id,] fn)`
- `"trade.quote"` *(read-only, <=0.25 ms)*: `fn(ctx: TradeQuoteCtx) -> number?` — returns a non-negative adjusted price (`>= 0`, invoked for `base_price >= 0`) or `nil` to keep `ctx.current_price` (read-only; `world.transaction` / `state.set` forbidden).
- `"item.use"`: `fn(ctx: ItemUseCtx) -> boolean?` — pre-animation intercept; return `true` if handled (suppresses default stock use).
- `"item.use_effect"`: `fn(ctx: ItemUseCtx) -> boolean?` — post-animation item effect hook executed inside `onUseItem` (preserves animation, food pool, and auto-consume; supports optional per-ID filter).
- `"item.equip"`: `fn(ctx: ItemEquipCtx) -> boolean?` — invoked when equipping an item (supports optional per-ID filter).
- `"item.unequip"`: `fn(ctx: ItemEquipCtx) -> boolean?` — invoked when unequipping an item (supports optional per-ID filter).
- `"item.tooltip"` *(read-only, <=0.25 ms)*: `fn(ctx: TooltipHookCtx) -> { { label: string, value: string? } }?` — appends dynamic rows to `InventoryMenu` item tooltips.
- `"recipe.can_craft"`: `fn(ctx: CraftHookCtx) -> (boolean, string?)` — return `false, reason` to block crafting.
- `"recipe.compute_props"`: `fn(ctx: CraftHookCtx) -> ItemInstanceProps?` — returns per-instance properties for crafted output.
- `"dialog.can_show"`: `fn(ctx: DialogHookCtx) -> boolean?` — return `false` to hide a mod dialog choice on an NPC.
- `"damage.calculate"` *(read-only, <=0.25 ms)*: `fn(ctx: DamageHookCtx) -> number | { damage: number?, critical: boolean? }?` — adjusts synchronous combat hit damage (clamped `>= 0`).
- `"combat.formula"` *(read-only, <=0.25 ms)*: `fn(ctx: CombatFormulaCtx) -> number | { damage: number?, critical: boolean? }?` — alternative Action-RPG combat damage formula used by `ModGameRules`.
- `"level.up"` *(read-only, <=0.25 ms)*: `fn(ctx: LevelUpCtx) -> { lp_gained: number?, hp_gained: number? }?` — customizes level-up bonuses when XP crosses a `data/rules.json` threshold.
- `"spell.mana"` *(read-only, <=0.25 ms)*: `fn(ctx: SpellManaHookCtx) -> { status: ("continue" | "cast" | "stop" | "next_level" | number)?, mana_cost: number?, next_level: number?, fx_name: string?, handled: boolean? }?` — overrides spell mana cost or cast readiness without mutating world state (`ctx.release` indicates key release; `status` also accepts `"dont_invest"` and `"no_manadec"`).
- `"spell.cast"` *(read-only, <=0.25 ms)*: `fn(ctx: SpellCastHookCtx) -> boolean | { cancel: boolean?, damage_scale: number?, bonus_damage: number? }?` — cancels or scales spell casts.
- `"spell.execute"`: `fn(ctx: SpellExecuteCtx) -> boolean?` — transactional cast-time spell script handler (`<= 2.0 ms`; supports optional per-ID filter).
- `"loot.roll"` *(read-only)*: `fn(ctx: LootRollCtx) -> { { item: string, count: number, props: ItemInstanceProps? } }?` — spawns bonus loot items on NPC death.
- `"routine.enter"` *(discrete lifecycle, optional per-state filter)*: `fn(ctx: RoutineLifecycleCtx) -> boolean | { cancel: boolean?, next_state: string? }?` — invoked on state `Init` (never per-tick; zero overhead via `FastFlag` when unhooked).
- `"routine.exit"` *(discrete lifecycle, optional per-state filter)*: `fn(ctx: RoutineLifecycleCtx) -> { next_state: string? }?` — invoked on state `End`.
- `"dialog.can_show"` *(read-only, <=0.25 ms, optional dialog/NPC filter)*: `fn(ctx: DialogCanShowCtx) -> boolean?` — shows or hides a dialog entry (both mod-added and stock G2 `base_gothic:*` dialogs).
- `"dialog.choices"` *(read-only, <=0.25 ms, optional dialog/NPC filter)*: `fn(ctx: DialogChoicesCtx) -> { DialogSubChoiceItem }?` — appends dynamic nested sub-choices to a dialog.
- `"dialog.exec"` *(transactional, optional dialog/NPC filter)*: `fn(ctx: DialogExecCtx) -> boolean | DialogExecResult?` — executes or overrides dialog / sub-choice logic (`ctx.choice_id` is empty for top-level dialogs).
- `"chapter.enter"` *(transactional, optional chapter ID/number filter)*: `fn(ctx: ChapterEnterCtx) -> boolean | { handled: boolean?, cancel: boolean? }?` — invoked on chapter transitions.
- `"trigger.fire"` *(transactional, optional trigger ID/vob_function filter)*: `fn(ctx: TriggerFireCtx) -> boolean | { handled: boolean?, cancel: boolean? }?` — invoked on world `oCTriggerScript` triggers.
- Event `"quest.changed"`: emitted on quest start, entry addition, and status updates (`{ quest_id, title, status, section, entry, owner_mod }`) in both standalone games and stock G2 `log_*`.

### `state.get(key)` / `state.set(key, value)`
Reads/writes persistent scalar mod state saved under `mods/state/<mod_id>.json` in v58 saves.

### `query.*`
Read-only queries: `query.hero_id()`, `query.item_count(entity, item_id)`, `query.gold(entity)`, `query.attr(entity, attr_name)`, `query.item_props(entity, item_uid)`, `query.item_id(entity, item_uid)`, `query.active_weapon(entity)`, `query.quest_status(quest_id)`, `query.reputation(faction_id)`, `query.has_fact(fact_id)`, `query.npc_by_symbol(symbol)`, `query.npc_symbol(entity)`, `query.entity_pos(entity)`, `query.entities_in_radius(x, y, z, radius)`, `query.time_of_day()`, `query.world_id()`, `query.level(entity)`, `query.rules()`, `query.spell(id)`, `query.npc_archetype(id)`, `query.guild(entity)`, `query.is_player(entity)`, `query.is_dead(entity)`, `query.is_unconscious(entity)`, `query.talent(entity, talent_name)`, `query.npc_flag(entity [, flag_name])` (`boolean` for named flag, integer bitmask if omitted), `query.has_transform(entity)`, `query.chapter()`, `query.flag(flag_name)`, `query.knows_dialog([npc_symbol,] dialog_id)`, `query.string(id)`. Story transaction helpers: `tx:set_flag`, `tx:add_flag`, `tx:set_chapter`, `tx:mark_dialog_known`, `tx:fire_trigger`, `tx:play_dialog_line`.

### `bridge.*` (Optional G2 Coexistence Bridge)
`bridge.get_int(symbol)`, `bridge.set_int(symbol, value)`, and `bridge.get_text(symbol)` read/write G2 legacy symbol state when running with `base_gothic` (no-op / `nil` in standalone games).

### `timers.after(delay_ms, fn)`
Schedules a one-shot callback after `delay_ms` of game time.

### `ui.register_panel(spec)`
Registers a user-facing panel entry in the built-in **In-Game Mod Hub** (`F11` / `Alt+M`, up to `8` panels per mod / `48` total). Optional `icon_item` renders a live rotating 3D item preview in the Mod Hub detail card. Selecting the entry and pressing **Open Panel** emits `modkit:open_panel` with `{ panel_id, player }`.

### `ui.register_setting(spec)` & `ui.get_setting(id)`
Registers a persistent per-mod setting (`toggle`, `slider`, or `choice`, up to `16` per mod / `96` total) stored in `ModState` (`cfg:<id>`) across v58 saves and hot reloads. Edited in the **Settings & Keys** tab of Mod Hub; changes emit `modkit:setting_changed` (`{ mod_id, setting_id, key, value }`).

### `ui.register_hotkey(spec)`
Registers a user-rebindable hotkey (`F6`–`F10`, `Alt+1`–`Alt+9`, or conflict-free `Alt+<letter>`, up to `6` per mod / `24` total) persisted in `ModState` (`hotkey:<id>`). Pressing the key emits `modkit:hotkey` (`{ hotkey_id, mod_id, key, player }`) and automatically toggles `panel_id` if provided.

### `scripts/migrations.luau`
When loading a save whose `state_schema` is lower than the active mod's `mod.json` `state_schema`, `ModHost` invokes `migrate(from_schema, to_schema, state_table)` and persists the returned table.

## Console & CLI Commands

- In-game hotkeys: `F11` or `Alt+M` opens the built-in **Mod Hub** (`gothic:mod_hub`) when mods are loaded.
- In-game Marvin console: `mod list`, `mod reload`, `mod disable <id>`, `mod enable <id>`, `mod craft <recipe_id>`, `mod panel <panel_id>`, `mod hub`.
- CLI: `python3 scripts/gothic_mod.py new|validate|check|test|build-world|sdk-export|pack|pack-catalog`.
