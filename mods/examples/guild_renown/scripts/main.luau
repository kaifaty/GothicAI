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
