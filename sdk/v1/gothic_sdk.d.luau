--!strict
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
  apply_status: (self: TxContext, entity: EntityId, status_id: string, source_entity: EntityId?) -> boolean,
  remove_status: (self: TxContext, entity: EntityId, status_id: string) -> boolean,
  show_document: (self: TxContext, doc_spec_or_item_id: string | { [string]: any }) -> boolean,
  modify_talent: (self: TxContext, entity: EntityId, talent_name: string, delta: number) -> boolean,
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
  fire_trigger: (self: TxContext, trigger_fn: string) -> boolean,
  play_dialog_line: (self: TxContext, player: EntityId, npc: EntityId, text: string, hero: boolean?, audio: string?, anim: string?) -> boolean,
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

export type ItemEquipCtx = {
  actor: EntityId,
  item_uid: ItemUid,
  item_id: string,
  slot: string,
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

export type TriggerFireCtx = {
  hero: EntityId,
  trigger_id: string,
  vob_function: string,
  world: string,
}

declare events: {
  on: (event_name: string, handler: (payload: { [string]: PropScalar }) -> ()) -> (),
}

declare hooks: {
  register: ((hook_name: "trade.quote" | "item.use" | "item.use_effect" | "item.equip" | "item.unequip" | "item.tooltip" | "recipe.can_craft" | "recipe.compute_props" | "loot.roll" | "dialog.can_show" | "dialog.choices" | "dialog.exec" | "chapter.enter" | "trigger.fire" | "damage.calculate" | "spell.mana" | "spell.cast" | "spell.execute" | "combat.formula" | "level.up" | "routine.enter" | "routine.exit", fn: (...any) -> ...any, filter_id: string?) -> ()) & ((hook_name: "trade.quote" | "item.use" | "item.use_effect" | "item.equip" | "item.unequip" | "item.tooltip" | "recipe.can_craft" | "recipe.compute_props" | "loot.roll" | "dialog.can_show" | "dialog.choices" | "dialog.exec" | "chapter.enter" | "trigger.fire" | "damage.calculate" | "spell.mana" | "spell.cast" | "spell.execute" | "combat.formula" | "level.up" | "routine.enter" | "routine.exit", filter_id: string, fn: (...any) -> ...any) -> ()),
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
  guild: (entity: EntityId) -> number,
  is_player: (entity: EntityId) -> boolean,
  is_dead: (entity: EntityId) -> boolean,
  is_unconscious: (entity: EntityId) -> boolean,
  talent: (entity: EntityId, talent_name: string) -> number,
  npc_flag: ((entity: EntityId) -> number) & ((entity: EntityId, flag_name: string | number) -> boolean),
  has_transform: (entity: EntityId) -> boolean,
  chapter: () -> number,
  flag: (flag_name: string) -> number,
  knows_dialog: ((dialog_id: string) -> boolean) & ((npc_symbol: string, dialog_id: string) -> boolean),
  string: (id: string) -> string,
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
