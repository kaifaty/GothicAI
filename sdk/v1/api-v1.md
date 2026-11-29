# GothicAI Modkit SDK v1.0.0

Auto-generated from `OpenGothic/common/modkit/sdkschema.h`.

## Mod Layout

```text
<mod_id>/
  mod.json                # manifest: id, version, sdk_api, state_schema, dependencies, load_after, conflicts, data, patches
  data/*.json             # Data Stage Pass 1: items & recipes (owned namespace only)
  patches/*.json          # Data Stage Pass 2: merge/add_ingredient/remove_ingredient patches
  scripts/main.luau       # Runtime hooks, event listeners, timers (sandboxed Luau)
  scripts/migrations.luau # Optional: migrate(from_schema, to_schema, state) -> state
```

## Runtime Sandbox & Budgets

- **Isolation:** Each mod runs in its own sandboxed `lua_State` (`luaL_sandbox` + `luaL_sandboxthread`). File I/O, OS, `package`, `debug`, `loadfile`, and `dofile` are removed.
- **Memory limit:** Bounded custom allocator (`8 MiB` default per mod). OOM aborts only the offending mod.
- **CPU budget:** External watchdog (`2.0 ms` default per callback). Infinite loops are interrupted and rolled back without affecting neighboring mods or the frame.
- **Fault isolation:** Exceptions and budget aborts roll back any active `world.transaction(...)` and increment the mod's fault counter.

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

### `events.on(event_name, handler)`
Subscribes to engine events (`modkit:item_crafted`) or custom mod events (`<mod_id>:<event>`).

### `hooks.register(hook_name, fn)`
- `"trade.quote"`: `fn(ctx: TradeQuoteCtx) -> number?` — returns an adjusted price or `nil` to keep `ctx.current_price`.
- `"item.use"`: `fn(ctx: ItemUseCtx) -> boolean?` — return `true` if handled (suppresses default stock use).
- `"recipe.can_craft"`: `fn(ctx: CraftHookCtx) -> (boolean, string?)` — return `false, reason` to block crafting.
- `"recipe.compute_props"`: `fn(ctx: CraftHookCtx) -> ItemInstanceProps?` — returns per-instance properties for crafted output.
- `"loot.roll"`: `fn(ctx) -> { { item: string, count: number, props: ItemInstanceProps? } }?`.

### `state.get(key)` / `state.set(key, value)`
Reads/writes persistent scalar mod state saved under `mods/state/<mod_id>.json` in v58 saves.

### `query.*`
Read-only queries: `query.hero_id()`, `query.item_count(entity, item_id)`, `query.gold(entity)`, `query.attr(entity, attr_name)`, `query.item_props(entity, item_uid)`.

### `timers.after(delay_ms, fn)`
Schedules a one-shot callback after `delay_ms` of game time.

### `scripts/migrations.luau`
When loading a save whose `state_schema` is lower than the active mod's `mod.json` `state_schema`, `ModHost` invokes `migrate(from_schema, to_schema, state_table)` and persists the returned table.

## Console & CLI Commands

- In-game Marvin console: `mod list`, `mod reload`, `mod disable <id>`, `mod enable <id>`, `mod craft <recipe_id>`.
- CLI: `python3 scripts/gothic_mod.py new|validate|test|sdk-export|pack`.
