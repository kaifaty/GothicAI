-- Guild Renown: cross-mod listener that reacts to ember_smithing:blade_forged
-- and applies smithing renown discounts via the trade.quote hook.

events.on("ember_smithing:blade_forged", function(payload)
  local prev = state.get("smith_renown") or 0
  world.transaction(function(tx)
    tx:set_state("smith_renown", prev + 10)
    tx:toast("Blacksmith Guild renown increased!")
  end)
end)

hooks.register("trade.quote", function(ctx)
  local renown = state.get("smith_renown") or 0
  if renown <= 0 then
    return nil
  end
  local rate = math.min(0.25, renown * 0.01)
  if ctx.is_buying then
    return math.max(1, math.floor(ctx.current_price * (1.0 - rate)))
  else
    return math.max(1, math.floor(ctx.current_price * (1.0 + rate)))
  end
end)

ui.register_panel({
  id          = "guild_renown:ledger",
  title       = "Smiths Guild Ledger",
  description = "Track your smithing renown earned from forging Ember Blades and your active merchant trade discount (up to 25%).",
  category    = "Trade",
  icon_item   = "base_gothic:itmi_gold",
})

ui.register_setting({
  id          = "discount_alerts",
  label       = "Merchant Discount Alerts",
  description = "Announce renown trade discount changes after forging.",
  kind        = "toggle",
  default     = true,
})

ui.register_hotkey({
  id          = "open_ledger",
  label       = "Open Smiths Guild Ledger",
  description = "Toggle the Smiths Guild Ledger panel directly in-game.",
  default_key = "F7",
  panel_id    = "guild_renown:ledger",
})

events.on("modkit:open_panel", function(payload)
  if payload.panel_id ~= "guild_renown:ledger" then
    return
  end
  local renown = state.get("smith_renown") or 0
  local pct = math.min(25, math.floor(renown))
  world.transaction(function(tx)
    tx:show_panel({
      id       = "guild_renown:ledger",
      title    = "Smiths Guild Ledger",
      subtitle = "Renown & Merchant Trade Standing",
      width    = 640,
      height   = 380,
      body     = {
        {
          type     = "card",
          title    = "Merchant Privileges",
          tone     = pct > 0 and "good" or "normal",
          children = {
            { type = "kv", label = "Smithing Renown", value = tostring(math.floor(renown)), tone = "accent" },
            {
              type    = "bar",
              label   = "Active Trade Discount",
              current = pct,
              max     = 25,
              text    = tostring(pct) .. "% / 25%",
              tone    = pct >= 10 and "good" or "accent",
            },
            { type = "divider" },
            {
              type = "text",
              text = "Every Ember Blade forged adds +10 smithing renown, lowering merchant buy prices and raising sell payouts by 1% per point (capped at 25%).",
              tone = "muted",
              wrap = true,
            },
          },
        },
      },
      actions  = {
        { id = "close", label = "Close", enabled = true },
      },
    })
  end)
end)

events.on("modkit:panel_action", function(payload)
  if payload.panel_id == "guild_renown:ledger" and payload.action_id == "close" then
    world.transaction(function(tx)
      tx:close_panel()
    end)
  end
end)
