#pragma once

#include <string>
#include <string_view>

namespace modkit {

// Single source of truth for the public GothicAI Modkit SDK v1 contract.
// `gothic-mod-runner --export-sdk <dir>` emits `gothic_sdk.d.luau` and `api-v1.md`
// from these definitions so C++ bindings, Luau types, and docs stay in lockstep.
struct SdkSchema final {
  static constexpr std::string_view ApiVersion = "2.0.0";

  static std::string generateLuauDefinitions() {
    return R"(--!strict
-- GothicAI Modkit SDK v2.0.0 (auto-generated from OpenGothic/common/modkit/sdkschema.h)

export type EntityId = number
export type ItemUid = number
export type PropScalar = number | boolean | string
export type Vec3 = { x: number, y: number, z: number }
export type EntityPose = { x: number, y: number, z: number, yaw: number }
export type TimeOfDay = { day: number, hour: number, minute: number }

export type ItemInstanceProps = {
  quality: number?,
  durability: number?,
  max_durability: number?,
  temperature: number?,
  unique: boolean?,
  custom: { [string]: PropScalar }?,
}

export type QuestStatus = "none" | "running" | "success" | "failed" | "obsolete"

export type FactOptions = {
  scope: ("global" | "npc" | "faction")?,
  subject: string?,
  tags: { string }?,
}

export type PanelTone = "normal" | "accent" | "muted" | "good" | "warn"
export type UiAlign = "left" | "center" | "right"
export type HudAnchor =
  "top_left" | "top_center" | "top_right" |
  "middle_left" | "middle_right" |
  "bottom_left" | "bottom_center" | "bottom_right"

export type UiNodeKind =
  "vstack" | "hstack" | "card" | "text" | "kv" | "bar" |
  "badge" | "button" | "item_preview" | "image" | "divider" | "spacer" |
  "tabs" | "list" | "toggle" | "slider" | "input"

export type UiOptionItem = {
  id: string,
  label: string,
  value: string?,
  badge: string?,
  tone: PanelTone?,
  enabled: boolean?,
}

export type UiNode = {
  type: UiNodeKind,
  id: string?,
  title: string?,
  text: string?,
  label: string?,
  value: (string | number)?,
  current: number?,
  max: number?,
  min: number?,
  step: number?,
  unit: string?,
  progress: number?,
  selected: string?,
  checked: boolean?,
  placeholder: string?,
  max_length: number?,
  max_visible: number?,
  options: { UiOptionItem }?,
  items: { UiOptionItem }?,
  item_id: string?,
  texture: string?,
  tone: PanelTone?,
  align: UiAlign?,
  flex: number?,
  gap: number?,
  pad: number?,
  width: number?,
  height: number?,
  size: number?,
  wrap: boolean?,
  enabled: boolean?,
  spin: boolean?,
  children: { UiNode }?,
}

export type PanelRow = {
  label: string,
  value: string?,
  tone: PanelTone?,
}

export type PanelAction = {
  id: string,
  label: string,
  enabled: boolean?,
}

export type PanelSpec = {
  id: string,
  title: string,
  subtitle: string?,
  width: number?,
  height: number?,
  rows: { PanelRow }?,
  body: { UiNode }?,
  actions: { PanelAction }?,
}

export type HudSpec = {
  id: string,
  anchor: HudAnchor?,
  order: number?,
  width: number?,
  title: string?,
  body: { UiNode },
  visible: boolean?,
}

export type RegisteredPanelSpec = {
  id: string,
  title: string,
  description: string?,
  category: string?,
  icon_item: string?,
}

export type RegisteredSettingSpec = {
  id: string,
  label: string,
  description: string?,
  kind: "toggle" | "slider" | "choice",
  default: boolean | number | string,
  min: number?,
  max: number?,
  step: number?,
  options: { UiOptionItem | string }?,
}

export type RegisteredHotkeySpec = {
  id: string,
  label: string,
  description: string?,
  default_key: string?,
  panel_id: string?,
}

export type ActiveWeaponInfo = {
  item_id: string,
  uid: ItemUid,
  props: ItemInstanceProps?,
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
  quest_start: (self: TxContext, quest_id: string, title: string?, section: ("mission" | "note")?) -> boolean,
  quest_entry: (self: TxContext, quest_id: string, entry: string) -> boolean,
  quest_status: (self: TxContext, quest_id: string, status: "running" | "success" | "failed" | "obsolete") -> boolean,
  modify_reputation: (self: TxContext, faction_id: string, delta: number) -> boolean,
  set_routine: (self: TxContext, entity: EntityId, routine_name: string) -> boolean,
  emit_fact: (self: TxContext, fact_id: string, text: string, opts: FactOptions?) -> boolean,
  show_panel: (self: TxContext, spec: PanelSpec) -> boolean,
  close_panel: (self: TxContext) -> boolean,
  set_hud: (self: TxContext, spec: HudSpec) -> boolean,
  remove_hud: (self: TxContext, hud_id: string) -> boolean,
  spawn_npc: (self: TxContext, archetype_id: string, target: Vec3 | string) -> boolean,
  despawn_npc: (self: TxContext, entity: EntityId) -> boolean,
  spawn_item: (self: TxContext, item_id: string, pos: Vec3, count: number?) -> boolean,
  teleport: (self: TxContext, entity: EntityId, target: Vec3 | string, yaw: number?) -> boolean,
  set_time: (self: TxContext, hour: number, minute: number?) -> boolean,
  set_weather: (self: TxContext, weather: "clear" | "rain" | "snow") -> boolean,
  set_camera_mode: (self: TxContext, mode: "normal" | "first_person" | "dialog" | "free") -> boolean,
  play_sound: (self: TxContext, sound_name: string, pos: Vec3?) -> boolean,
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

export type DialogHookCtx = {
  dialog_id: string,
  npc: EntityId,
  npc_symbol: string,
  player: EntityId,
}

export type DamageHookCtx = {
  attacker: EntityId,
  attacker_symbol: string,
  victim: EntityId,
  victim_symbol: string,
  kind: "melee" | "ranged" | "spell",
  weapon_id: string,
  weapon_uid: ItemUid,
  weapon_props: ItemInstanceProps?,
  spell_id: number,
  base_damage: number,
  current_damage: number,
  critical: boolean,
  invincible: boolean,
}

export type SpellCastHookCtx = {
  caster: EntityId,
  caster_symbol: string,
  target: EntityId,
  target_symbol: string,
  spell_id: number,
  spell_item_id: string,
  spell_item_uid: ItemUid,
  is_scroll: boolean,
  cast_level: number,
  mana_cost: number,
  damage_per_level: number,
}

export type LootRollCtx = {
  victim: EntityId,
  victim_symbol: string,
  killer: EntityId,
  killer_symbol: string,
  is_monster: boolean,
}

export type TooltipHookCtx = {
  actor: EntityId,
  item_uid: ItemUid,
  item_id: string,
  props: ItemInstanceProps?,
}

export type CombatFormulaCtx = {
  attacker: EntityId,
  attacker_symbol: string,
  victim: EntityId,
  victim_symbol: string,
  kind: "melee" | "ranged" | "spell",
  attacker_str: number,
  attacker_dex: number,
  weapon_damage: number,
  victim_protection: number,
  spell_id: number,
  damage: number,
  critical: boolean,
}

export type LevelUpCtx = {
  entity: EntityId,
  old_level: number,
  new_level: number,
  total_xp: number,
  lp_gained: number,
  hp_gained: number,
}

declare events: {
  on: (event_name: string, handler: (payload: { [string]: PropScalar }) -> ()) -> (),
}

declare hooks: {
  register: (hook_name: "trade.quote" | "item.use" | "item.tooltip" | "recipe.can_craft" | "recipe.compute_props" | "loot.roll" | "dialog.can_show" | "damage.calculate" | "spell.cast" | "combat.formula" | "level.up", fn: (...any) -> ...any) -> (),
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
  quest_status: (quest_id: string) -> QuestStatus,
  reputation: (faction_id: string) -> number,
  has_fact: (fact_id: string) -> boolean,
  npc_by_symbol: (symbol: string) -> EntityId?,
  npc_symbol: (entity: EntityId) -> string,
  item_id: (entity: EntityId, item_uid: ItemUid) -> string,
  active_weapon: (entity: EntityId) -> ActiveWeaponInfo?,
  entity_pos: (entity: EntityId) -> EntityPose?,
  entities_in_radius: (x: number | Vec3, y: number, z: number?, radius: number?) -> { EntityId },
  time_of_day: () -> TimeOfDay,
  world_id: () -> string,
  level: (entity: EntityId) -> number,
  rules: () -> { [string]: any },
  spell: (id: string) -> { [string]: PropScalar }?,
  npc_archetype: (id: string) -> { [string]: PropScalar }?,
}

declare log: {
  info: (msg: string) -> (),
  warn: (msg: string) -> (),
}

declare ui: {
  register_panel: (spec: RegisteredPanelSpec) -> boolean,
  register_setting: (spec: RegisteredSettingSpec) -> boolean,
  get_setting: (id: string) -> boolean | number | string | nil,
  register_hotkey: (spec: RegisteredHotkeySpec) -> boolean,
}
)";
    }

  static std::string generateMarkdownReference() {
    return R"(# GothicAI Modkit SDK v2.0.0

Auto-generated from `OpenGothic/common/modkit/sdkschema.h`.

## Mod Layout

```text
<mod_id>/
  mod.json                # manifest: id, version, kind ("mod"|"game"), game?, sdk_api, state_schema, dependencies, load_after, conflicts, data, patches
  data/*.json             # Data Stage Pass 1: items, recipes, quests, dialogs, factions + SDK v2.0 worlds, npcs, mobs, spells, rules
  patches/*.json          # Data Stage Pass 2: merge/add_ingredient/remove_ingredient patches
  scripts/main.luau       # Runtime hooks, event listeners, timers (sandboxed Luau)
  scripts/migrations.luau # Optional: migrate(from_schema, to_schema, state) -> state
```

## Runtime Sandbox & Budgets

- **Isolation:** Each mod runs in its own sandboxed `lua_State` (`luaL_sandbox` + `luaL_sandboxthread`). File I/O, OS, `package`, `debug`, `loadfile`, and `dofile` are removed.
- **Memory limit:** Bounded custom allocator (`8 MiB` default per mod). OOM aborts only the offending mod.
- **CPU budget:** External watchdog (`2.0 ms` default per callback; `0.25 ms` strict budget for synchronous read-only hooks `damage.calculate`, `spell.cast`, `item.tooltip`). Infinite loops are interrupted and rolled back without affecting neighboring mods or the frame.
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

### `events.on(event_name, handler)`
Subscribes to engine events (`modkit:item_crafted`, `modkit:dialog_chosen`, `modkit:quest_changed`, `modkit:reputation_changed`, `modkit:fact_recorded`, `modkit:combat_hit`, `modkit:spell_cast`, `modkit:open_panel`, `modkit:panel_action`, `modkit:panel_change`, `modkit:world_loaded`, `modkit:zone_enter`, `modkit:zone_exit`, `modkit:npc_death`, `modkit:interact`, `modkit:level_up`, `modkit:tick`) or custom mod events (`<mod_id>:<event>`). Interactive v1.2 controls emit `modkit:panel_change` with `{ panel_id, control_id, kind, value, player }`.

### `hooks.register(hook_name, fn)`
- `"trade.quote"`: `fn(ctx: TradeQuoteCtx) -> number?` — returns an adjusted price or `nil` to keep `ctx.current_price`.
- `"item.use"`: `fn(ctx: ItemUseCtx) -> boolean?` — return `true` if handled (suppresses default stock use).
- `"item.tooltip"` *(read-only, <=0.25 ms)*: `fn(ctx: TooltipHookCtx) -> { { label: string, value: string? } }?` — appends dynamic rows to `InventoryMenu` item tooltips.
- `"recipe.can_craft"`: `fn(ctx: CraftHookCtx) -> (boolean, string?)` — return `false, reason` to block crafting.
- `"recipe.compute_props"`: `fn(ctx: CraftHookCtx) -> ItemInstanceProps?` — returns per-instance properties for crafted output.
- `"dialog.can_show"`: `fn(ctx: DialogHookCtx) -> boolean?` — return `false` to hide a mod dialog choice on an NPC.
- `"damage.calculate"` *(read-only, <=0.25 ms)*: `fn(ctx: DamageHookCtx) -> number | { damage: number?, critical: boolean? }?` — adjusts synchronous combat hit damage (clamped `>= 0`).
- `"combat.formula"` *(read-only, <=0.25 ms)*: `fn(ctx: CombatFormulaCtx) -> number | { damage: number?, critical: boolean? }?` — alternative Action-RPG combat damage formula used by `ModGameRules`.
- `"level.up"` *(read-only, <=0.25 ms)*: `fn(ctx: LevelUpCtx) -> { lp_gained: number?, hp_gained: number? }?` — customizes level-up bonuses when XP crosses a `data/rules.json` threshold.
- `"spell.cast"` *(read-only, <=0.25 ms)*: `fn(ctx: SpellCastHookCtx) -> boolean | { cancel: boolean?, damage_scale: number?, bonus_damage: number? }?` — cancels or scales spell casts.
- `"loot.roll"` *(read-only)*: `fn(ctx: LootRollCtx) -> { { item: string, count: number, props: ItemInstanceProps? } }?` — spawns bonus loot items on NPC death.

### `state.get(key)` / `state.set(key, value)`
Reads/writes persistent scalar mod state saved under `mods/state/<mod_id>.json` in v58 saves.

### `query.*`
Read-only queries: `query.hero_id()`, `query.item_count(entity, item_id)`, `query.gold(entity)`, `query.attr(entity, attr_name)`, `query.item_props(entity, item_uid)`, `query.item_id(entity, item_uid)`, `query.active_weapon(entity)`, `query.quest_status(quest_id)`, `query.reputation(faction_id)`, `query.has_fact(fact_id)`, `query.npc_by_symbol(symbol)`, `query.npc_symbol(entity)`, `query.entity_pos(entity)`, `query.entities_in_radius(x, y, z, radius)`, `query.time_of_day()`, `query.world_id()`, `query.level(entity)`, `query.rules()`, `query.spell(id)`, `query.npc_archetype(id)`.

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
)";
    }
  };

} // namespace modkit
