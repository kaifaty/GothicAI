#pragma once

#include <string>
#include <string_view>

namespace modkit {

// Single source of truth for the public GothicAI Modkit SDK v4 contract.
// `gothic-mod-runner --export-sdk <dir>` emits `gothic_sdk.d.luau` and `api.md`
// from these definitions so C++ bindings, Luau types, and docs stay in lockstep.
struct SdkSchema final {
  static constexpr std::string_view ApiVersion = "4.0.0";

  static std::string generateLuauDefinitions() {
    std::string out = R"(--!strict
-- GothicAI Modkit SDK v4.0.0 (auto-generated from Jivat/common/modkit/sdkschema.h)

export type EntityId = number
export type ItemUid = number
export type PlacementComponents = { model: string?, collision: string?, mass_kg: number? }
export type EntityPlacement = { id: string, kind: "entity", world_id: string, pos: { number }, components: PlacementComponents }
export type StateScope = "world" | "party" | "player" | "object"
export type ParticipantContext = { player: number, party: number?, actor: EntityId, object: EntityId? }
export type PropScalar = number | boolean | string
export type Vec3 = { x: number, y: number, z: number }
export type EntityPose = { x: number, y: number, z: number, yaw: number }
export type TimeOfDay = { day: number, hour: number, minute: number }

export type WaterSample = {
  submerged: boolean,
  surface_y: number?,
  depth: number,
  flow: Vec3,
  viscosity: number,
  body_id: string?,
}

export type WaterBodyState = {
  id: string,
  shape: "box" | "cylinder" | "sphere",
  level: number,
  default_level: number,
  min_level: number,
  max_level: number,
  viscosity: number,
  recovery_rate: number,
  flow: Vec3,
  persistent: boolean,
}

export type WaterPortState = {
  id: string,
  body_id: string,
  pos: Vec3,
  radius: number,
  rate: number,
  flow: Vec3,
  enabled: boolean,
  persistent: boolean,
}

export type WaterLevelOptions = {
  persistent: boolean?,
  world: string?,
}

export type WaterFlowOptions = {
  persistent: boolean?,
  world: string?,
}

export type WaterViscosityOptions = {
  persistent: boolean?,
  world: string?,
}

export type WaterPortOptions = {
  enabled: boolean?,
  rate: number?,
  flow: Vec3?,
  radius: number?,
  persistent: boolean?,
  world: string?,
}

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

export type StatusTagName =
  "buff" | "debuff" | "fire" | "frost" | "poison" | "bleed" |
  "wet" | "electric" | "stun" | "slow" | "haste" | "shield" |
  "dot" | "hot" | "magic" | "alchemy"

export type StatusTagArg = StatusTagName | { StatusTagName } | number

export type StatusModifiers = {
  damage_outgoing_scale: number?,
  damage_incoming_scale: number?,
  move_speed_scale: number?,
  stamina_regen_scale: number?,
  armor_flat: number?,
  hp_tick_delta: number?,
  mana_tick_delta: number?,
}

export type StatusModSummary = {
  damage_outgoing_scale: number,
  damage_incoming_scale: number,
  move_speed_scale: number,
  stamina_regen_scale: number,
  armor_flat: number,
}

export type StatusSpec = {
  id: string,
  tags: StatusTagArg?,
  dispels_tags: StatusTagArg?,
  blocked_by_tags: StatusTagArg?,
  stack_policy: ("refresh" | "stack" | "replace_strongest" | "independent")?,
  max_stacks: number?,
  duration_ms: number?,
  tick_interval_ms: number?,
  magnitude: number?,
  modifiers: StatusModifiers?,
}

export type StatusApplyOptions = {
  source: EntityId?,
  duration_ms: number?,
  magnitude: number?,
}

export type StatusApplyOutcome =
  "applied" | "refreshed" | "stacked" | "replaced" |
  "blocked" | "unknown_def" | "invalid_target" | "no_world"

export type ComponentEvent = {
  entity: string, -- exact decimal entity ID
  component: string,
  event: string,
  value: string,
  emitter: string,
  reverse: boolean,
  time_ms: number,
  config: { [string]: PropScalar },
  state: { [string]: PropScalar },
}

declare components: {
  define: (id: string, schema: {
    version: number,
    config: { [string]: PropScalar }?,
    state: { [string]: PropScalar }?,
    commands: { open_door: boolean?, after: boolean? }?,
    events: { [string]: (ctx: ComponentEvent) -> () },
    placements: { [string]: { [string]: PropScalar } },
  }) -> (),
}

export type ComponentTxContext = {
  -- Only these three methods are available during a component event.
  set_field: (self: ComponentTxContext, field: string, value: PropScalar) -> (),
  open_door: (self: ComponentTxContext) -> (),
  after: (self: ComponentTxContext, event: string, delay_ms: number, value: string?) -> (),
}

export type TxContext = {
  consume_item: (self: TxContext, entity: EntityId, item_id: string, count: number, min_quality: number?, min_temperature: number?) -> boolean,
  give_item: (self: TxContext, entity: EntityId, item_id: string, count: number, props: ItemInstanceProps?) -> boolean,
  set_item_props: (self: TxContext, entity: EntityId, item_uid: ItemUid, props: ItemInstanceProps) -> boolean,
  modify_gold: (self: TxContext, entity: EntityId, delta: number) -> boolean,
  add_xp: (self: TxContext, entity: EntityId, amount: number) -> boolean,
  modify_attr: (self: TxContext, entity: EntityId, attr: string, delta: number) -> boolean,
  set_scoped: (self: TxContext, scope: StateScope, key: string, value: PropScalar) -> (),
  notify: (self: TxContext, player: number, event: string, value: PropScalar) -> (),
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
  apply_status: (self: TxContext, entity: EntityId, status_id: string, opts: StatusApplyOptions?) -> boolean,
  remove_status: (self: TxContext, entity: EntityId, status_id: string) -> boolean,
  dispel_status: (self: TxContext, entity: EntityId, tags: StatusTagArg) -> boolean,
  show_document: (self: TxContext, doc_spec_or_item_id: string | { [string]: any }) -> boolean,
  modify_talent: (self: TxContext, entity: EntityId, talent_name: string | number, delta: number) -> boolean,
  play_vfx: (self: TxContext, vfx_name: string, origin: EntityId?, target: EntityId?, level: number?, damage: number?, damage_type: number?, is_projectile: boolean?) -> boolean,
  play_ani: (self: TxContext, entity: EntityId, ani_name: string) -> boolean,
  play_anim: (self: TxContext, entity: EntityId, ani_name: string) -> boolean,
  standup: (self: TxContext, entity: EntityId, force_quick: boolean?) -> boolean,
  print_screen: (self: TxContext, msg: string, pos_x: number?, pos_y: number?, font: string?, time_sec: number?) -> boolean,
  print_notice: (self: TxContext, text: string) -> boolean,
  transform_npc: (self: TxContext, entity: EntityId, npc_symbol: string) -> boolean,
  transform_back: (self: TxContext, entity: EntityId) -> boolean,
  set_flag: (self: TxContext, flag_name: string, value: number | boolean) -> boolean,
  add_flag: (self: TxContext, flag_name: string, delta: number) -> boolean,
  set_chapter: (self: TxContext, chapter: number) -> boolean,
  mark_dialog_known: (self: TxContext, npc_symbol: string, dialog_id: string) -> boolean,
  fire_trigger: (self: TxContext, key: string) -> boolean,
  play_dialog_line: (self: TxContext, player: EntityId, npc: EntityId, text: string, hero: boolean?, audio: string?, anim: string?) -> boolean,
  spawn_item_at: (self: TxContext, item_id: string, waypoint: string, count: number?) -> boolean,
  play_video: (self: TxContext, video_name: string) -> boolean,
  call_story_ir: (self: TxContext, steps_json_or_fn: string, npc_symbol_or_self: (string | EntityId)?, other: EntityId?, int_args: { number }?) -> boolean,
  kill_npc: (self: TxContext, entity: EntityId) -> boolean,
  set_water_level: (self: TxContext, body_id: string, level: number, opts: (WaterLevelOptions | boolean)?) -> boolean,
  set_water_flow: (self: TxContext, body_id: string, flow: Vec3, opts: (WaterFlowOptions | boolean)?) -> boolean,
  set_water_viscosity: (self: TxContext, body_id: string, viscosity: number, opts: (WaterViscosityOptions | boolean)?) -> boolean,
  set_water_source: (self: TxContext, source_id: string, opts: WaterPortOptions | boolean) -> boolean,
  set_water_sink: (self: TxContext, sink_id: string, opts: WaterPortOptions | boolean) -> boolean,
  reset_water_body: (self: TxContext, body_id: string, world: string?) -> boolean,
}

-- Read-only synchronous hook (<= 0.25 ms CPU budget; world.transaction / state.set forbidden).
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

export type ItemUseEffectCtx = {
  actor: EntityId,
  item_id: string,
  script_fn: string?,
  state_index: number,
  is_player: boolean,
}

export type ItemEquipRejectedCtx = {
  actor: EntityId,
  item_id: string,
  is_player: boolean,
  reason: "attribute",
  attribute: number,
  required: number,
}

export type ItemEquipCtx = {
  actor: EntityId,
  item_uid: ItemUid?,
  item_id: string,
  slot: string?,
  props: ItemInstanceProps?,
  script_fn: string?,
  equip: boolean?,
  is_player: boolean?,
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
)";
    out += R"(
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

export type SpellManaHookCtx = {
  caster: EntityId,
  target: EntityId,
  spell_id: number,
  canonical_id: string,
  script_fn: string?,
  mana_invested: number,
  mana_cost: number,
  spell_level: number,
  is_scroll: boolean,
  target_selected: boolean,
  release: boolean,
}

export type SpellManaHookResult = {
  handled: boolean?,
  status: ("continue" | "cast" | "stop" | "next_level" | number)?, -- also "dont_invest" | "no_manadec"
  mana_cost: number?,
  next_level: number?,
  fx_name: string?,
}

export type SpellExecuteCtx = {
  caster: EntityId,
  target: EntityId,
  spell_id: number,
  canonical_id: string,
  script_fn: string?,
  mana_invested: number,
  spell_level: number,
  is_scroll: boolean,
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

export type RoutineLifecycleCtx = {
  entity: EntityId,
  npc_symbol: string,
  state_id: string,
  waypoint: string,
  hour: number,
  minute: number,
}

export type RoutineLifecycleResult = {
  cancel: boolean?,
  next_state: string?,
}

export type DialogCanShowCtx = {
  dialog_id: string,
  npc: EntityId,
  npc_symbol: string,
  player: EntityId,
  important: boolean,
}

export type DialogChoicesCtx = {
  dialog_id: string,
  npc: EntityId,
  npc_symbol: string,
  player: EntityId,
}

export type DialogSubChoiceItem = {
  id: string,
  title: string,
  nr: number?,
  is_trade: boolean?,
}

export type DialogExecCtx = {
  dialog_id: string,
  choice_id: string,
  npc: EntityId,
  npc_symbol: string,
  player: EntityId,
}

export type DialogExecResult = {
  handled: boolean?,
  open_trade: boolean?,
  end_dialog: boolean?,
}

export type ChapterEnterCtx = {
  hero: EntityId,
  chapter: number,
  chapter_id: string,
  hero_guild: number,
}

export type ChapterEnterResult = {
  handled: boolean?,
  cancel: boolean?,
}

export type TriggerFireCtx = {
  hero: EntityId,
  trigger_id: string,
  handler: string,
  world: string,
}

export type TriggerFireResult = {
  handled: boolean?,
  cancel: boolean?,
}

export type WorldEnterCtx = {
  world: string,
  world_id: string,
  world_stem: string,
  prev_world: string,
  waypoint: string,
  hero: EntityId,
  chapter: number,
  hero_guild: number,
  first_enter: boolean,
  first_time: boolean,
}

export type WorldEnterResult = {
  handled: boolean?,
  cancel: boolean?,
}

export type WorldLeaveCtx = {
  world: string,
  world_id: string,
  world_stem: string,
  next_world: string,
  waypoint: string,
  hero: EntityId,
}

export type PerceptionAssessCtx = {
  npc: EntityId,
  npc_symbol: string,
  other: EntityId,
  other_symbol: string,
  perception: string,
  guild: number,
  other_guild: number,
}

export type PerceptionAssessResult = {
  handled: boolean?,
  cancel: boolean?,
  next_state: string?,
}

export type AiStateCtx = {
  npc: EntityId,
  npc_symbol: string,
  other: EntityId,
  state_name: string,
}

export type AiStateResult = {
  handled: boolean?,
  cancel: boolean?,
}

export type CrimeReportCtx = {
  witness: EntityId,
  witness_symbol: string,
  offender: EntityId,
  crime: number,
  day: number,
}

export type CrimeReportResult = {
  cancel: boolean?,
  crime: number?,
}

export type CombatDodgeCtx = {
  actor: EntityId,
  actor_symbol: string,
  kind: "dash" | "roll" | "heavy_roll" | string,
  direction: "back" | "left" | "right" | "forward" | string,
  stamina_cost: number,
  iframe_end_ms: number,
}

export type CombatDodgeResult = {
  cancel: boolean?,
  stamina_cost: number?,
  iframe_end_ms: number?,
}

export type AiToolCallCtx = {
  tool: string,
  npc_symbol: string,
  npc: EntityId,
  player: EntityId,
  args_json: string,
}

export type AiToolCallResult = {
  handled: boolean?,
  ok: boolean?,
  message: string?,
}

declare events: {
  on: (event_name: string, handler: (payload: { [string]: PropScalar }) -> ()) -> (),
}

declare hooks: {
  register: ((hook_name: "trade.quote" | "item.use" | "item.use_effect" | "item.equip" | "item.equip_rejected" | "item.unequip" | "item.tooltip" | "recipe.can_craft" | "recipe.compute_props" | "loot.roll" | "dialog.can_show" | "dialog.choices" | "dialog.exec" | "chapter.enter" | "trigger.fire" | "world.enter" | "world.leave" | "perception.assess" | "ai_state.enter" | "ai_state.exit" | "crime.report" | "combat.dodge" | "ai.tool_call" | "damage.calculate" | "spell.mana" | "spell.cast" | "spell.execute" | "combat.formula" | "level.up" | "routine.enter" | "routine.exit", fn: (...any) -> ...any, filter_id: string?) -> ()) & ((hook_name: "trade.quote" | "item.use" | "item.use_effect" | "item.equip" | "item.equip_rejected" | "item.unequip" | "item.tooltip" | "recipe.can_craft" | "recipe.compute_props" | "loot.roll" | "dialog.can_show" | "dialog.choices" | "dialog.exec" | "chapter.enter" | "trigger.fire" | "world.enter" | "world.leave" | "perception.assess" | "ai_state.enter" | "ai_state.exit" | "crime.report" | "combat.dodge" | "ai.tool_call" | "damage.calculate" | "spell.mana" | "spell.cast" | "spell.execute" | "combat.formula" | "level.up" | "routine.enter" | "routine.exit", filter_id: string, fn: (...any) -> ...any) -> ()),
}

declare timers: {
  after: (delay_ms: number, fn: () -> ()) -> number,
  every: (interval_ms: number, fn: () -> ()) -> number,
  cancel: (timer_id: number) -> boolean,
}

declare status: {
  register: (spec: StatusSpec) -> (boolean, string?),
  apply: (entity: EntityId, status_id: string, opts: StatusApplyOptions?) -> (boolean, StatusApplyOutcome),
  remove: (entity: EntityId, status_id: string) -> boolean,
  dispel: (entity: EntityId, tags: StatusTagArg) -> number,
  has: (entity: EntityId, status_id: string) -> boolean,
  has_tag: (entity: EntityId, tags: StatusTagArg) -> boolean,
  stacks: (entity: EntityId, status_id: string) -> number,
  modifiers: (entity: EntityId) -> StatusModSummary,
}

declare world: {
  transaction: ((fn: (tx: TxContext) -> ()) -> (boolean, string?)) & ((fn: (tx: ComponentTxContext) -> ()) -> (boolean, string?)),
}

declare state: {
  get_scoped: (scope: StateScope, key: string) -> PropScalar?,
  get: (key: string) -> PropScalar?,
  set: (key: string, value: PropScalar) -> (),
}

declare query: {
  participant: () -> ParticipantContext?,
  -- Zero unless exactly one actor is controlled. Never use as sender identity.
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
  guild: (entity: EntityId) -> number,
  is_player: (entity: EntityId) -> boolean,
  is_dead: (entity: EntityId) -> boolean,
  is_unconscious: (entity: EntityId) -> boolean,
  talent: (entity: EntityId, talent_name: string | number) -> number,
  npc_flag: ((entity: EntityId) -> number) & ((entity: EntityId, flag_name: string | number) -> boolean),
  has_transform: (entity: EntityId) -> boolean,
  chapter: () -> number,
  flag: (flag_name: string) -> number,
  knows_dialog: ((dialog_id: string) -> boolean) & ((npc_symbol: string, dialog_id: string) -> boolean),
  string: (id: string) -> string,
  story_const: (name: string) -> number?,
  npc_alive: (symbol: string) -> boolean,
  water_at: ((pos: Vec3) -> WaterSample) & ((x: number, y: number, z: number) -> WaterSample),
  water_body: (body_id: string) -> WaterBodyState?,
  water_source: (source_id: string) -> WaterPortState?,
  water_sink: (sink_id: string) -> WaterPortState?,
}

declare bridge: {
  get_int: (symbol: string) -> number?,
  set_int: (symbol: string, value: number) -> boolean,
  get_text: (symbol: string) -> string?,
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
    return out;
    }

  static std::string generateMarkdownReference() {
    std::string out = R"(# GothicAI Modkit SDK v4.0.0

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
)";
    out += R"(- `tx:set_camera_mode(mode) -> boolean` — sets camera mode (`"normal"`, `"first_person"`, `"dialog"`, `"free"`)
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
)";
    return out;
    }
  };

} // namespace modkit
