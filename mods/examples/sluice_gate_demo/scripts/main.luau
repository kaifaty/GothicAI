--!strict
-- Sluice Gate Demo: zero-engine-code water control package (SDK v4.0).
-- Demonstrates:
--   * Declarative water body, inflow source, and drain sink in data/worlds.json
--   * Read-only water inspection via query.water_at / query.water_body / query.water_source
--   * Atomic water mutations via world.transaction (tx:set_water_source, tx:set_water_level, tx:reset_water_body)
--   * Idempotent trigger.fire hook, ui.register_hotkey, scalar state, and sluice_demo:flooded event

local CANAL_BODY_ID: string = "sluice_demo:canal_basin"
local INFLOW_SOURCE_ID: string = "sluice_demo:upper_inflow"
local PASSAGE_PROBE_POS: Vec3 = { x = 0, y = 30, z = 200 }
local OPEN_TRIGGER_ID: string = "sluice_demo:open_sluice_trigger"
local RESET_TRIGGER_ID: string = "sluice_demo:reset_sluice_trigger"
local HOTKEY_ID: string = "sluice_demo:toggle_sluice"

local function open_sluice(): boolean
  local body: WaterBodyState? = query.water_body(CANAL_BODY_ID)
  local inflow: WaterPortState? = query.water_source(INFLOW_SOURCE_ID)
  local before: WaterSample = query.water_at(PASSAGE_PROBE_POS)
  if body ~= nil and inflow ~= nil and not before.submerged then
    log.info("sluice_demo: opening sluice from level=" .. tostring(body.level) .. ", inflow_enabled=" .. tostring(inflow.enabled))
  end

  local ok: boolean, err: string? = world.transaction(function(tx: TxContext)
    tx:set_water_source(INFLOW_SOURCE_ID, {
      enabled = true,
      rate = 80,
      flow = { x = 0, y = 0, z = 350 },
      persistent = true,
    })
    tx:set_water_level(CANAL_BODY_ID, 180, {
      persistent = true,
    })
    tx:set_state("sluice_opened", true)
    tx:emit_event("sluice_demo:flooded", {
      body = CANAL_BODY_ID,
    })
  end)

  if not ok then
    log.warn("sluice_demo: open transaction failed: " .. tostring(err))
    return false
  end

  local after: WaterSample = query.water_at(PASSAGE_PROBE_POS)
  if after.submerged then
    log.info("sluice_demo: passage flooded (depth=" .. tostring(after.depth) .. ", flow_z=" .. tostring(after.flow.z) .. ")")
  end
  return true
end

local function reset_sluice(): boolean
  local ok: boolean, err: string? = world.transaction(function(tx: TxContext)
    tx:set_water_source(INFLOW_SOURCE_ID, {
      enabled = false,
      persistent = false,
    })
    tx:reset_water_body(CANAL_BODY_ID)
    tx:set_state("sluice_opened", false)
  end)

  if not ok then
    log.warn("sluice_demo: reset transaction failed: " .. tostring(err))
    return false
  end
  return true
end

local function is_sluice_opened(): boolean
  if state.get("sluice_opened") == true then
    return true
  end
  local inflow: WaterPortState? = query.water_source(INFLOW_SOURCE_ID)
  if inflow ~= nil and inflow.enabled then
    return true
  end
  local body: WaterBodyState? = query.water_body(CANAL_BODY_ID)
  if body ~= nil and body.persistent and body.level > body.default_level then
    return true
  end
  return false
end

hooks.register("trigger.fire", function(ctx: TriggerFireCtx): TriggerFireResult?
  if ctx.trigger_id == OPEN_TRIGGER_ID or ctx.handler == "open_sluice_trigger" then
    open_sluice()
    return { handled = true }
  elseif ctx.trigger_id == RESET_TRIGGER_ID or ctx.handler == "reset_sluice_trigger" then
    reset_sluice()
    return { handled = true }
  end
  return nil
end)

ui.register_hotkey({
  id = HOTKEY_ID,
  label = "Toggle Sluice Gate",
  description = "Open or reset the canal sluice gate.",
  default_key = "F8",
})

events.on("modkit:hotkey", function(payload: { [string]: PropScalar })
  if payload.hotkey_id ~= HOTKEY_ID then
    return
  end
  if is_sluice_opened() then
    reset_sluice()
  else
    open_sluice()
  end
end)
