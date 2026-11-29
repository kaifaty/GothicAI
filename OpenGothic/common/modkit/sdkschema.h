#pragma once

#include <string>
#include <string_view>

namespace modkit {

// Single source of truth for the public GothicAI Modkit SDK v1 contract.
// `gothic-mod-runner --export-sdk <dir>` emits `gothic_sdk.d.luau` and `api-v1.md`
// from these definitions so C++ bindings, Luau types, and docs stay in lockstep.
struct SdkSchema final {
  static constexpr std::string_view ApiVersion = "1.0.0";

  static std::string generateLuauDefinitions() {
    return R"(--!strict
-- GothicAI Modkit SDK v1.0.0 (auto-generated from OpenGothic/common/modkit/sdkschema.h)

export type EntityId = number
export type ItemUid = number
export type PropScalar = number | boolean | string

export type ItemInstanceProps = {
  quality: number?,
  durability: number?,
  max_durability: number?,
  temperature: number?,
  unique: boolean?,
  custom: { [string]: PropScalar }?,
}

export type TxContext = {
  consume_item: (self: TxContext, entity: EntityId, item_id: string, count: number, min_quality: number?, min_temperature: number?) -> boolean,
  give_item: (self: TxContext, entity: EntityId, item_id: string, count: number, props: ItemInstanceProps?) -> boolean,
  set_item_props: (self: TxContext, entity: EntityId, item_uid: ItemUid, props: ItemInstanceProps) -> boolean,
  modify_gold: (self: TxContext, entity: EntityId, delta: number) -> boolean,
  add_xp: (self: TxContext, entity: EntityId, amount: number) -> boolean,
  modify_attr: (self: TxContext, entity: EntityId, attr: string, delta: number) -> boolean,
  set_state: (self: TxContext, key: string, value: PropScalar) -> (),
  once: (self: TxContext, key: string, fn: () -> ()) -> boolean,
  emit_event: (self: TxContext, event_name: string, payload: { [string]: PropScalar }?) -> (),
  toast: (self: TxContext, message: string) -> (),
}

export type TradeQuoteCtx = {
  buyer: EntityId,
  seller: EntityId,
  item_uid: ItemUid,
  item_id: string,
  base_price: number,
  current_price: number,
  is_buying: boolean,
  props: ItemInstanceProps?,
}

export type ItemUseCtx = {
  actor: EntityId,
  item_uid: ItemUid,
  item_id: string,
  props: ItemInstanceProps?,
}

export type CraftHookCtx = {
  actor: EntityId,
  station: EntityId,
  recipe_id: string,
  station_scheme: string,
}

declare events: {
  on: (event_name: string, handler: (payload: { [string]: PropScalar }) -> ()) -> (),
}

declare hooks: {
  register: (hook_name: "trade.quote" | "item.use" | "recipe.can_craft" | "recipe.compute_props" | "loot.roll", fn: (...any) -> ...any) -> (),
}

declare timers: {
  after: (delay_ms: number, fn: () -> ()) -> number,
}

declare world: {
  transaction: (fn: (tx: TxContext) -> ()) -> (boolean, string?),
}

declare state: {
  get: (key: string) -> PropScalar?,
  set: (key: string, value: PropScalar) -> (),
}

declare query: {
  hero_id: () -> EntityId,
  item_count: (entity: EntityId, item_id: string) -> number,
  gold: (entity: EntityId) -> number,
  attr: (entity: EntityId, attr_name: string) -> number,
  item_props: (entity: EntityId, item_uid: ItemUid) -> ItemInstanceProps?,
}

declare log: {
  info: (msg: string) -> (),
  warn: (msg: string) -> (),
}
)";
    }

  static std::string generateMarkdownReference() {
    return R"(# GothicAI Modkit SDK v1.0.0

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
)";
    }
  };

} // namespace modkit
