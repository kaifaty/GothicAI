-- Ember Smithing: vertical-slice crafting mod (0 C++ edits).
-- Demonstrates recipe.compute_props, atomic world.transaction, tx:once XP,
-- cross-mod events (ember_smithing:blade_forged), and item.use hook.

local BASE_QUALITY = 0.55
local BASE_TEMP = 720.0

hooks.register("recipe.compute_props", function(ctx)
  if ctx.recipe_id ~= "ember_smithing:forge_ember_blade" then
    return nil
  end
  local str = query.attr(ctx.actor, "str")
  local quality = math.min(1.0, BASE_QUALITY + str * 0.005)
  return {
    quality = quality,
    durability = 100.0,
    max_durability = 100.0,
    temperature = BASE_TEMP,
    unique = true,
    custom = {
      forged_by_mod = "ember_smithing",
    },
  }
end)

events.on("modkit:item_crafted", function(payload)
  if payload.recipe_id ~= "ember_smithing:forge_ember_blade" then
    return
  end
  local actor = payload.crafter
  local prev = state.get("blades_forged") or 0
  world.transaction(function(tx)
    tx:set_state("blades_forged", prev + 1)
    tx:once("first_ember_blade_xp", function()
      tx:add_xp(actor, 250)
      tx:toast("First Ember Blade forged! +250 XP")
    end)
    tx:emit_event("ember_smithing:blade_forged", {
      actor = actor,
      item_uid = payload.output_uid,
      quality = payload.quality or BASE_QUALITY,
    })
  end)
end)

hooks.register("item.use", function(ctx)
  if ctx.item_id == "ember_smithing:ember_coal" then
    local w = query.active_weapon(ctx.actor)
    if w == nil or w.item_id ~= "ember_smithing:ember_blade" then
      return false
    end
    local cur = w.props or {}
    if (cur.temperature or 100.0) >= BASE_TEMP then
      return false
    end
    world.transaction(function(tx)
      tx:consume_item(ctx.actor, "ember_smithing:ember_coal", 1)
      tx:set_item_props(ctx.actor, w.uid, {
        quality = cur.quality or BASE_QUALITY,
        durability = cur.durability or 100.0,
        max_durability = cur.max_durability or 100.0,
        temperature = BASE_TEMP,
        unique = true,
      })
      tx:toast("Ember Coal stokes the blade to 720 deg!")
    end)
    return true
  end
  if ctx.item_id ~= "ember_smithing:ember_blade" then
    return false
  end
  if not ctx.props or not ctx.props.temperature or ctx.props.temperature <= 100.0 then
    return false
  end
  local nextTemp = math.max(25.0, ctx.props.temperature - 50.0)
  world.transaction(function(tx)
    tx:set_item_props(ctx.actor, ctx.item_uid, {
      quality = ctx.props.quality,
      durability = ctx.props.durability,
      max_durability = ctx.props.max_durability,
      temperature = nextTemp,
      unique = true,
    })
    tx:emit_event("ember_smithing:ember_flare", {
      actor = ctx.actor,
      item_uid = ctx.item_uid,
      temperature = nextTemp,
    })
    tx:toast("Ember Blade flares with heat!")
  end)
  -- Return false so the engine proceeds to equip the blade in InventoryMenu.
  return false
end)
