# GothicAI Modkit SDK v4.0.0

Auto-generated from `Jivat/common/modkit/sdkschema.h`.

## Mod Layout

```text
<mod_id>/
  mod.json                # manifest: id, version, kind ("mod"|"game"), game?, sdk_api ("^4.0"; required), state_schema, dependencies, load_after, conflicts, data, ui, patches, scripts
  data/*.json             # Data Stage Pass 1: items, recipes, quests, dialogs, factions (+ guild_config, guilds, attitudes, monster_attitudes), worlds, npcs, mobs, spells, statuses, rules (combat_formula, progression, trade, crime, transfer), routines, chapters, triggers, strings
  ui/*.json               # Declarative HUD and system-screen layouts (load-order overlay)
  patches/*.json          # Data Stage Pass 2: merge/set/remove/array_add/array_remove/add_ingredient/remove_ingredient patches across all domains
  scripts/items.luau      # Optional item use_effect/equip/unequip handlers (loaded before main.luau unless overridden by "scripts")
  scripts/spells.luau     # Optional spell mana/cast/execute handlers (loaded before main.luau unless overridden by "scripts")
  scripts/main.luau       # Runtime hooks, event listeners, timers (sandboxed Luau)
  scripts/migrations.luau # Optional: migrate(from_schema, to_schema, state) -> state
```

## Runtime Sandbox & Budgets

- **Isolation:** Each mod runs in its own sandboxed `lua_State` (`luaL_sandbox` + `luaL_sandboxthread`). File I/O, OS, `package`, `debug`, `loadfile`, and `dofile` are removed.
- **Memory limit:** Bounded custom allocator (`8 MiB` default per mod). OOM aborts only the offending mod.
- **CPU budget:** External watchdog (`2.0 ms` default per callback; `0.25 ms` strict budget for synchronous read-only hooks `trade.quote`, `damage.calculate`, `combat.formula`, `level.up`, `spell.cast`, `spell.mana`, `item.tooltip`, `dialog.can_show`, `dialog.choices`). Infinite loops are interrupted and rolled back without affecting neighboring mods or the frame.
- **Fault isolation:** Exceptions, budget aborts, or attempting `world.transaction`/`state.set`/`status.register`/`status.apply`/`status.remove`/`status.dispel`/`timers.*`/`bridge.set_int` inside a read-only synchronous hook roll back any active plan and increment the mod's fault counter.

## Global API

### `components.define(id, schema)`

An SDK 4 entity in `data/placements.json` declares `kind = "entity"`, a durable package-local `id` such as `ashvale_demo:forge_crate`, `world_id`, `pos` in cm and `components`. Model and collision assets are independent. Set `mass_kg` on a collision to request a dynamic body with an absolute mass. Omit mass for a static shape. Classification rules in `physics_rules` use a multiplier only for automatically classified shapes.

Component simulation packages declare types at script initialization. The ID must be unique and belong to the package. A positive integer `version` identifies the schema. Keys in `placements` resolve against the world catalogue. A component instance receives its own mutable state and immutable settings. Defaults define the field types (integer, fractional number, boolean or UTF-8 string).

```luau
components.define("ruins:rune_lock", {
  version = 1,
  config = { code = "231" },
  state = { progress = 0 },
  commands = { open_door = true, after = true },
  placements = { ["KEEP/fixture/leaf"] = {code = "312"}, ["KEEP/fixture/south"] = {} },
  events = {
    rune = function(ctx)
      local n = ctx.state.progress + 1
      if string.sub(ctx.config.code, n, n) ~= ctx.value then return end
      world.transaction(function(tx)
        tx:set_field("progress", n)
        if n == #ctx.config.code then tx:open_door() end
      end)
    end,
  },
})
```

The event carries an exact decimal `entity` ID, `component`, `event`, string `value`, `emitter`, `reverse`, game `time_ms`, `config` and `state`. During the callback, use at most one `world.transaction` with at most 64 commands. It stages changes until the handler returns successfully within budget. Only `tx:set_field(name, value)`, `tx:open_door()` and `tx:after(event, delay_ms, value?)` are available. The latter two require declared permissions. The door and any named timer belong to the receiving entity. Timer delays are positive 32-bit milliseconds. Strings and payloads are limited to 4096 bytes. Saving records the event name, deadline and ordering. Removing the entity cancels its timers.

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
- `tx:apply_status(entity, status_id [, opts]) -> boolean` — applies a declarative status effect to `entity` (`opts?: { source?, duration_ms?, magnitude? }`)
- `tx:remove_status(entity, status_id) -> boolean` — removes a status effect from `entity`
- `tx:dispel_status(entity, tags) -> boolean` — dispels all active status effects on `entity` matching a tag name, tag list, or bitmask
- `tx:show_document(doc_spec_or_item_id) -> boolean` — opens a native document/map view from a canonical item ID or inline document spec
- `tx:modify_talent(entity, talent_name, delta) -> boolean` — adjusts an actor's combat/skill talent (`"1h"`, `"2h"`, `"bow"`, `"crossbow"`, `"mage"`, or numeric talent ID)
- `tx:play_vfx(vfx_name [, origin [, target [, level [, damage [, damage_type [, is_projectile]]]]]]) -> boolean` — plays a visual FX from `origin` to `target`
- `tx:play_ani(entity, ani_name) -> boolean` — plays an animation on `entity` (alias: `tx:play_anim`)
- `tx:standup(entity [, force_quick]) -> boolean` — returns `entity` to standing state
- `tx:print_screen(msg [, pos_x [, pos_y [, font [, time_sec]]]]) -> boolean` — displays on-screen text
- `tx:print_notice(text) -> boolean` — displays a standard game notice message
- `tx:transform_npc(entity, npc_symbol) -> boolean` — transforms `entity` into `npc_symbol`
- `tx:transform_back(entity) -> boolean` — reverts a transformed entity back to its original form
- `tx:set_flag(flag_name, value) -> boolean` — sets a persistent integer/boolean story flag (`ModState` story store)
- `tx:add_flag(flag_name, delta) -> boolean` — increments a persistent story flag by `delta`
- `tx:set_chapter(chapter) -> boolean` — advances the active story chapter and runs declarative chapter rules / `chapter.enter` hooks
- `tx:mark_dialog_known(npc_symbol, dialog_id) -> boolean` — records a dialog as known for `npc_symbol`
- `tx:fire_trigger(key) -> boolean` — selects one canonical trigger ID or all targets of a bare handler name in registration order
- `tx:play_dialog_line(player, npc, text [, hero [, audio [, anim]]]) -> boolean` — queues a spoken/subtitled dialog line between `player` and `npc`
- `tx:spawn_item_at(item_id, waypoint [, count]) -> boolean` — spawns a ground item stack at a named waypoint
- `tx:play_video(video_name) -> boolean` — plays a named cutscene video
- `tx:call_story_ir(steps_json [, npc_symbol]) -> boolean` — executes a declarative StoryIR JSON step array against the unified `ModStateStore` story state
- `tx:kill_npc(entity) -> boolean` — kills a non-hero NPC cleanly through the world adapter
- `tx:set_water_level(body_id, level [, opts]) -> boolean` — sets a water body's surface level in cm (`opts?: { persistent?, world? } | boolean`); targeting an inactive `world` requires `persistent = true`, and out-of-range levels fail cleanly without clamping
- `tx:set_water_flow(body_id, flow [, opts]) -> boolean` — sets ambient flow `{ x, y, z }` in cm/s on a water body (`opts?: { persistent?, world? } | boolean`)
- `tx:set_water_viscosity(body_id, viscosity [, opts]) -> boolean` — sets non-negative viscosity scalar on a water body (`opts?: { persistent?, world? } | boolean`)
- `tx:set_water_source(source_id, opts) -> boolean` — configures a water flow/level source port (`opts: { enabled?, rate?, flow?, radius?, persistent?, world? } | boolean`)
- `tx:set_water_sink(sink_id, opts) -> boolean` — configures a water drain/suction sink port (`opts: { enabled?, rate?, flow?, radius?, persistent?, world? } | boolean`)
- `tx:reset_water_body(body_id [, world]) -> boolean` — clears persistent overrides and restores data defaults so the body relaxes back toward `default_level` (or resets immediately when targeting an inactive `world`)

### `events.on(event_name, handler)`
Subscribes to engine events:
- Modkit lifecycle & UI: `modkit:item_crafted`, `modkit:dialog_chosen`, `modkit:quest_changed`, `modkit:reputation_changed`, `modkit:fact_recorded`, `modkit:combat_hit`, `modkit:spell_cast`, `modkit:open_panel`, `modkit:panel_action`, `modkit:panel_change`, `modkit:setting_changed`, `modkit:hotkey`, `modkit:world_loaded`, `modkit:zone_enter`, `modkit:zone_exit`, `modkit:region_exit`, `modkit:region_enter`, `modkit:npc_spawned`, `modkit:npc_death`, `modkit:interact`, `modkit:level_up`, `modkit:chapter_changed`, `modkit:tick`.
- Simulation & narrative buses: `quest.changed`, `status.changed` (`{ target, source, status_id, tags, stacks, kind, tick }`), `sim.damage` (`{ victim, attacker, amount, spell_id, critical, killed, unconscious, tick }`), `sim.npc_lifecycle` (`{ npc, kind, tick }`).
- Custom mod events: `<mod_id>:<event>`. Interactive v1.2 controls emit `modkit:panel_change` with `{ panel_id, control_id, kind, value, player }`.

### `hooks.register(hook_name, [filter_id,] fn)`
- `"trade.quote"` *(read-only, <=0.25 ms)*: `fn(ctx: TradeQuoteCtx) -> number?` — returns a non-negative adjusted price (`>= 0`, invoked for `base_price >= 0`) or `nil` to keep `ctx.current_price` (read-only; `world.transaction` / `state.set` forbidden).
- `"item.use"`: `fn(ctx: ItemUseCtx) -> boolean?` — pre-animation intercept; return `true` if handled (suppresses default stock use).
- `"item.use_effect"`: `fn(ctx: ItemUseEffectCtx) -> boolean?` — post-animation item effect hook executed inside `onUseItem` (preserves animation, food pool, and auto-consume; supports optional per-ID filter).
- `"item.equip"`: `fn(ctx: ItemEquipCtx) -> boolean?` — invoked when equipping an item (supports optional per-ID filter).
- `"item.equip_rejected"`: `fn(ctx: ItemEquipRejectedCtx) -> boolean?` — once on a failed attribute check before slot assignment. Supports an item ID filter and transactions. The context includes `actor`, `item_id`, `is_player`, `reason = "attribute"`, numeric attribute index and `required` value. Return true to suppress the default notice. The rejection stands. Forced equips, successful equips and magic circle checks skip this hook.
- `"item.unequip"`: `fn(ctx: ItemEquipCtx) -> boolean?` — invoked when unequipping an item (supports optional per-ID filter).
- `"item.tooltip"` *(read-only, <=0.25 ms)*: `fn(ctx: TooltipHookCtx) -> { { label: string, value: string? } }?` — appends dynamic rows to `InventoryMenu` item tooltips.
- `"recipe.can_craft"`: `fn(ctx: CraftHookCtx) -> (boolean, string?)` — return `false, reason` to block crafting.
- `"recipe.compute_props"`: `fn(ctx: CraftHookCtx) -> ItemInstanceProps?` — returns per-instance properties for crafted output.
- `"dialog.can_show"` *(read-only, <=0.25 ms)*: `fn(ctx: DialogCanShowCtx) -> boolean?` — return `false` to hide a dialog option on an NPC (supports `dialog_id` or `npc_symbol` filter).
- `"dialog.choices"` *(read-only, <=0.25 ms)*: `fn(ctx: DialogChoicesCtx) -> { DialogSubChoiceItem }?` — appends dynamic sub-choices (`id`, `title`, `nr?`, `is_trade?`) inside a dialog.
- `"dialog.exec"`: `fn(ctx: DialogExecCtx) -> boolean | DialogExecResult?` — executes transactional dialog logic (`handled?`, `open_trade?`, `end_dialog?`).
- `"chapter.enter"`: `fn(ctx: ChapterEnterCtx) -> boolean | ChapterEnterResult?` — runs when entering a story chapter (supports `chapter_id` or chapter number filter; return `false` or `{ cancel = true }` to cancel).
- `"trigger.fire"`: `fn(ctx: TriggerFireCtx) -> boolean | TriggerFireResult?` — runs when a world trigger fires (supports `trigger_id` or `handler` filter. A canonical target ID selects one receiver, a bare handler key selects its group. Return `false` or `{ cancel = true }` to cancel).
- `"world.enter"`: `fn(ctx: WorldEnterCtx) -> boolean | WorldEnterResult?` — transactional hook invoked when entering a world (supports `world` filter; replaces hardcoded world-transition logic).
- `"world.leave"`: `fn(ctx: WorldLeaveCtx) -> ()` — transactional hook invoked before leaving a world (supports `world` filter).
- `"perception.assess"` *(read-only, <=0.25 ms)*: `fn(ctx: PerceptionAssessCtx) -> boolean | PerceptionAssessResult?` — fast-flag gated perception intercept (supports `perception` or `npc_symbol` filter).
- `"ai_state.enter"` / `"ai_state.exit"`: `fn(ctx: AiStateCtx) -> boolean | AiStateResult?` — fast-flag gated AI state lifecycle hooks (supports `state_name` or `npc_symbol` filter).
- `"crime.report"` *(read-only, <=0.25 ms)*: `fn(ctx: CrimeReportCtx) -> boolean | CrimeReportResult?` — fast-flag gated crime witness intercept (return `false`/`{ cancel = true }` or `{ crime = N }`).
- `"combat.dodge"` *(read-only, <=0.25 ms)*: `fn(ctx: CombatDodgeCtx) -> boolean | CombatDodgeResult?` — fast-flag gated dodge intercept (return `false`/`{ cancel = true }`, `{ stamina_cost = N }`, or `{ iframe_end_ms = N }`).
- `"ai.tool_call"`: `fn(ctx: AiToolCallCtx) -> boolean | string | AiToolCallResult?` — handles active AI-NPC tool calls declared in `ai/tools.json` (`ModDesk v2`, supports `tool` or `npc_symbol` filter).
- `"routine.enter"`: `fn(ctx: RoutineLifecycleCtx) -> boolean | RoutineLifecycleResult?` — runs when an NPC enters a routine state (supports `state_id` filter; return `false` / `{ cancel = true }` or `{ next_state = "..." }`).
- `"routine.exit"`: `fn(ctx: RoutineLifecycleCtx) -> RoutineLifecycleResult?` — runs when an NPC exits a routine state (supports `state_id` filter; optional `{ next_state = "..." }`).
- `"damage.calculate"` *(read-only, <=0.25 ms)*: `fn(ctx: DamageHookCtx) -> number | { damage: number?, critical: boolean? }?` — adjusts synchronous combat hit damage (clamped `>= 0`).
- `"combat.formula"` *(read-only, <=0.25 ms)*: `fn(ctx: CombatFormulaCtx) -> number | { damage: number?, critical: boolean? }?` — alternative Action-RPG combat damage formula used by `ModGameRules`.
- `"level.up"` *(read-only, <=0.25 ms)*: `fn(ctx: LevelUpCtx) -> { lp_gained: number?, hp_gained: number? }?` — customizes level-up bonuses when XP crosses a `data/rules.json` threshold.
- `"spell.mana"` *(read-only, <=0.25 ms)*: `fn(ctx: SpellManaHookCtx) -> SpellManaHookResult?` — overrides spell mana cost or cast readiness without mutating world state (`ctx.release` indicates key release; `status` accepts `"continue"`, `"cast"`, `"stop"`, `"next_level"`, `"dont_invest"`, `"no_manadec"`, or numeric status).
- `"spell.cast"` *(read-only, <=0.25 ms)*: `fn(ctx: SpellCastHookCtx) -> boolean | { cancel: boolean?, damage_scale: number?, bonus_damage: number? }?` — cancels or scales spell casts.
- `"spell.execute"`: `fn(ctx: SpellExecuteCtx) -> boolean?` — transactional cast-time spell script handler (`<= 2.0 ms`; supports optional per-ID filter).
- `"loot.roll"` *(read-only)*: `fn(ctx: LootRollCtx) -> { { item: string, count: number, props: ItemInstanceProps? } }?` — spawns bonus loot items on NPC death.

### `status.*`
Runtime status-effect API (backed by `StatusEffectSystem` and declarative `data/statuses.json`):
- `status.register(spec: StatusSpec) -> (boolean, string?)` — registers or updates a status definition at runtime (forbidden in read-only hooks)
- `status.apply(entity, status_id [, opts]) -> (boolean, StatusApplyOutcome)` — applies a status (`opts?: { source?, duration_ms?, magnitude? }`, forbidden in read-only hooks)
- `status.remove(entity, status_id) -> boolean` — removes a status from `entity` (forbidden in read-only hooks)
- `status.dispel(entity, tags) -> number` — dispels statuses matching a tag name, tag list, or bitmask and returns removed count (forbidden in read-only hooks)
- `status.has(entity, status_id) -> boolean` — read-only check whether `entity` has `status_id`
- `status.has_tag(entity, tags) -> boolean` — read-only check whether `entity` has any active status matching `tags`
- `status.stacks(entity, status_id) -> number` — read-only stack count for `status_id`
- `status.modifiers(entity) -> StatusModSummary` — read-only aggregated combat/movement modifiers (`damage_outgoing_scale`, `damage_incoming_scale`, `move_speed_scale`, `stamina_regen_scale`, `armor_flat`)

### `state.get(key)` / `state.set(key, value)`
Reads/writes persistent scalar mod state saved under `mods/state/<mod_id>.json` in component saves.

### `query.*`
A server handler can call `query.participant()` for a fresh table with `player`, optional `party`, controlled `actor` and optional target `object`. Ordinary events, including nested broadcasts, return nil. Only the host binds a live input source to the actor, group and authorized target. Ignore identity fields in the payload.

Crossing a region emits `modkit:region_exit` then `modkit:region_enter` with the same `prev_region`, `next_region` and `entity`. Region names are graph IDs or joined story world names. On a server use `query.participant().actor` for the crossing character. These automatic events have no target object or notification route for `tx:notify`. In single player use `query.hero_id()`. See `sdk/v4/regions.md` for first observations and repeat visits.

Use `state.get_scoped(scope, key)` and `tx:set_scoped(scope, key, scalar)` inside participant handlers. The only scopes are `world` (shared in the save), `party`, `player` and `object`. Missing values return nil. An unavailable context, absent group or target, or explicit ID in the scope raises an error. Legacy keys remain separate and `tx:once` remains save-wide per package. Old saves start with empty scopes. Older engines do not preserve scoped data when resaving.

`tx:notify(player, event, scalar)` delivers an event with a `value` field to the sender or a connected member of the same party after commit. Other recipients raise an error. This uses the host delivery callback, never the global event bus.

```luau
events.on("example:activate", function()
  local c = assert(query.participant())
  if c.object and not state.get_scoped("object", "used") then
    assert(world.transaction(function(tx)
      tx:set_scoped("object", "used", true)
      tx:set_scoped("player", "discovered", true)
      tx:notify(c.player, "example:notice", "Discovered")
    end))
  end
end)
```

`query.hero_id()` returns the sole controlled actor’s entity ID, or 0 if no actor or multiple actors are controlled. It does not identify the sender of a command.

For compatibility with imported Gothic rules, `query.rules().crime.beliar_penalty` exposes the patched `hp_num`, `hp_den`, `min_hp` and `vfx` settings.

Read-only queries: `query.hero_id()`, `query.item_count(entity, item_id)`, `query.gold(entity)`, `query.attr(entity, attr_name)`, `query.item_props(entity, item_uid)`, `query.item_id(entity, item_uid)`, `query.active_weapon(entity)`, `query.quest_status(quest_id)`, `query.reputation(faction_id)`, `query.has_fact(fact_id)`, `query.npc_by_symbol(symbol)`, `query.npc_symbol(entity)`, `query.entity_pos(entity)`, `query.entities_in_radius(x, y, z, radius)`, `query.time_of_day()`, `query.world_id()`, `query.level(entity)`, `query.rules()`, `query.spell(id)`, `query.npc_archetype(id)`, `query.guild(entity)`, `query.is_player(entity)`, `query.is_dead(entity)`, `query.is_unconscious(entity)`, `query.talent(entity, talent_name)`, `query.npc_flag(entity [, flag_name])` (`boolean` for named flag, integer bitmask if omitted), `query.has_transform(entity)`, `query.chapter()`, `query.flag(flag_name)`, `query.knows_dialog([npc_symbol,] dialog_id)`, `query.string(id)`, `query.story_const(name)`, `query.npc_alive(symbol)`, `query.water_at(pos | x, y, z)`, `query.water_body(body_id)`, `query.water_source(source_id)`, `query.water_sink(sink_id)`.

### `bridge.*` (Optional G2 Coexistence Bridge)
`bridge.get_int(symbol)`, `bridge.set_int(symbol, value)`, and `bridge.get_text(symbol)` read/write G2 legacy symbol state when running with `base_gothic` (no-op / `nil` in standalone games).

### `timers.*`
- `timers.after(delay_ms, fn) -> timer_id` — schedules a one-shot callback after `delay_ms` of game time
- `timers.every(interval_ms, fn) -> timer_id` — schedules a repeating callback every `interval_ms` (`>= 1 ms`) of game time
- `timers.cancel(timer_id) -> boolean` — cancels an active one-shot or repeating timer

### `ui.register_panel(spec)`
Registers a user-facing panel entry in the built-in **In-Game Mod Hub** (`F11` / `Alt+M`, up to `8` panels per mod / `48` total). Optional `icon_item` renders a live rotating 3D item preview in the Mod Hub detail card. Selecting the entry and pressing **Open Panel** emits `modkit:open_panel` with `{ panel_id, player }`.

### `ui.register_setting(spec)` & `ui.get_setting(id)`
Registers a persistent per-mod setting (`toggle`, `slider`, or `choice`, up to `16` per mod / `96` total) stored in `ModState` (`cfg:<id>`) across component saves and hot reloads. Edited in the **Settings & Keys** tab of Mod Hub; changes emit `modkit:setting_changed` (`{ mod_id, setting_id, key, value }`).

### `ui.register_hotkey(spec)`
Registers a user-rebindable hotkey (`F6`–`F10`, `Alt+1`–`Alt+9`, or conflict-free `Alt+<letter>`, up to `6` per mod / `24` total) persisted in `ModState` (`hotkey:<id>`). Pressing the key emits `modkit:hotkey` (`{ hotkey_id, mod_id, key, player }`) and automatically toggles `panel_id` if provided.

### `scripts/migrations.luau`
When loading a save whose `state_schema` is lower than the active mod's `mod.json` `state_schema`, `ModHost` invokes `migrate(from_schema, to_schema, state_table)` and persists the returned table.

The migration is also what keeps old saves valid after an update. A save is refused once the data or scripts of a package differ, unless the update keeps the major version, raises `state_schema` and ships this file. World geometry and collisions must stay the same in any case. If `migrate` fails, the save is not loaded and the file stays as it was.

`dependencies` may name the version a mod relies on: `{ "core_lib": "^1.2" }`. Allowed are `"*"`, `"1.2.3"` (exactly this one), `"^1.2"` (up to the next breaking version) and `">=1.2"`.

## Console & CLI Commands

- In-game hotkeys: `F11` or `Alt+M` opens the built-in **Mod Hub** (`gothic:mod_hub`) when mods are loaded.
- In-game Marvin console: `mod list`, `mod reload`, `mod reload --check`, `mod disable <id>`, `mod enable <id>`, `mod craft <recipe_id>`, `mod panel <panel_id>`, `mod hub`.
- `mod reload --check` lists every changed file with the loader's decision and the reason, and marks the edits that block `mod reload --data`. It changes nothing. See [the example](../../docs/modding.md#preview-a-reload).
- CLI: `python3 scripts/gothic_mod.py new|validate|check|test|make-save|check-upgrade|build-world|sdk-export|pack|pack-catalog`.
