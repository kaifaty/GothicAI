--!strict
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

export type QuestStatus = "none" | "running" | "success" | "failed" | "obsolete"

export type FactOptions = {
  scope: ("global" | "npc" | "faction")?,
  subject: string?,
  tags: { string }?,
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

declare events: {
  on: (event_name: string, handler: (payload: { [string]: PropScalar }) -> ()) -> (),
}

declare hooks: {
  register: (hook_name: "trade.quote" | "item.use" | "recipe.can_craft" | "recipe.compute_props" | "loot.roll" | "dialog.can_show", fn: (...any) -> ...any) -> (),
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
}

declare log: {
  info: (msg: string) -> (),
  warn: (msg: string) -> (),
}
