-- Ember Combat: Phase 4 combat, spell, loot, tooltip & declarative UI panel mod (0 C++ edits).
-- Demonstrates:
--   - Synchronous `damage.calculate` (<= 0.25 ms read-only): hot Ember Blade adds bonus fire damage.
--   - Post-hit `modkit:combat_hit`: cools blade -20 deg and wears durability -1 atomically.
--   - Synchronous `spell.cast` (<= 0.25 ms read-only): Smiths Guild bonus scales spells +20%; cancels spell 999.
--   - Death `loot.roll`: slain monsters/enemies drop bonus Raw Steel when killed by an Ember Blade.
--   - Dynamic `item.tooltip` (<= 0.25 ms read-only): shows live Ember Bonus row in InventoryMenu.
--   - Declarative UI panel (`tx:show_panel` / `modkit:panel_action` / `tx:close_panel`).

local function compute_ember_bonus(props)
  if props == nil or props.temperature == nil then
    return 0
  end
  local temp = props.temperature
  if temp < 400 then
    return 0
  end
  local qual = props.quality or 0.5
  return math.floor(((temp - 300) / 40) * (0.5 + qual) + 1e-6)
end

hooks.register("damage.calculate", function(ctx)
  if ctx.invincible or ctx.kind ~= "melee" then
    return nil
  end
  if ctx.weapon_id ~= "ember_smithing:ember_blade" then
    return nil
  end
  local bonus = compute_ember_bonus(ctx.weapon_props)
  if bonus <= 0 then
    return nil
  end
  return {
    damage = ctx.current_damage + bonus,
    critical = ctx.critical or (bonus >= 12),
  }
end)

events.on("modkit:combat_hit", function(payload)
  if payload.kind ~= "melee" or payload.weapon_id ~= "ember_smithing:ember_blade" then
    return
  end
  local uid = payload.weapon_uid
  if uid == nil or uid == 0 then
    return
  end
  local props = query.item_props(payload.attacker, uid)
  if props == nil then
    return
  end
  local next_temp = math.max(100, (props.temperature or 100) - 20)
  local next_dur  = math.max(1, (props.durability or 100) - 1)
  world.transaction(function(tx)
    tx:set_item_props(payload.attacker, uid, {
      quality        = props.quality,
      durability     = next_dur,
      max_durability = props.max_durability or 100,
      temperature    = next_temp,
      unique         = true,
    })
  end)
end)

hooks.register("spell.cast", function(ctx)
  -- Sentinel spell ID 999 is reserved for cancellation contract tests.
  if ctx.spell_id == 999 then
    return { cancel = true }
  end
  local rep = query.reputation("gothic:blacksmiths")
  local w   = query.active_weapon(ctx.caster)
  local has_ember = (w ~= nil and w.item_id == "ember_smithing:ember_blade")
  if rep >= 20 or has_ember then
    return { damage_scale = 1.2, bonus_damage = 5 }
  end
  return nil
end)

hooks.register("loot.roll", function(ctx)
  local w = query.active_weapon(ctx.killer)
  if ctx.is_monster or (w ~= nil and w.item_id == "ember_smithing:ember_blade") then
    return {
      {
        item  = "gothic:itmiswordraw",
        count = 1,
        props = { quality = 0.85 },
      },
    }
  end
  return nil
end)

hooks.register("item.tooltip", function(ctx)
  if ctx.item_id ~= "ember_smithing:ember_blade" then
    return nil
  end
  local bonus = compute_ember_bonus(ctx.props)
  if bonus > 0 then
    return {
      { label = "Ember Bonus", value = "+" .. tostring(bonus) .. " fire" },
    }
  end
  return {
    { label = "Ember Bonus", value = "Cold (0)" },
  }
end)

local function build_codex_panel(player)
  local rep   = query.reputation("gothic:blacksmiths")
  local qstat = query.quest_status("forge_trial:trial_of_embers")
  local w     = query.active_weapon(player)
  local blade_info = "None equipped"
  local can_reheat = false
  if w ~= nil and w.item_id == "ember_smithing:ember_blade" then
    local temp = (w.props ~= nil and w.props.temperature) or 100
    local bonus = compute_ember_bonus(w.props)
    blade_info = tostring(math.floor(temp)) .. " deg (+" .. tostring(bonus) .. " dmg)"
    can_reheat = temp < 720
  end
  return {
    id       = "ember_combat:smith_codex",
    title    = "Forgemaster Codex",
    subtitle = "Smiths Guild & Ember Blade Telemetry",
    rows     = {
      { label = "Smiths Guild Reputation", value = tostring(rep), tone = rep >= 20 and "good" or "normal" },
      { label = "Trial of Embers",         value = qstat,         tone = qstat == "success" and "accent" or "normal" },
      { label = "Active Ember Blade",      value = blade_info,    tone = can_reheat and "warn" or "good" },
    },
    actions  = {
      { id = "reheat_blade", label = "Stoke Embers", enabled = can_reheat },
      { id = "close",        label = "Close",        enabled = true },
    },
  }
end

events.on("modkit:open_panel", function(payload)
  if payload.panel_id ~= "ember_combat:smith_codex" then
    return
  end
  local player = payload.player or query.hero_id()
  world.transaction(function(tx)
    tx:show_panel(build_codex_panel(player))
  end)
end)

events.on("modkit:panel_action", function(payload)
  if payload.panel_id ~= "ember_combat:smith_codex" then
    return
  end
  if payload.action_id == "close" then
    world.transaction(function(tx)
      tx:close_panel()
    end)
    return
  end
  if payload.action_id == "reheat_blade" then
    local player = payload.player or query.hero_id()
    local w = query.active_weapon(player)
    if w ~= nil and w.item_id == "ember_smithing:ember_blade" then
      local cur = w.props or {}
      world.transaction(function(tx)
        tx:set_item_props(player, w.uid, {
          quality        = cur.quality or 0.75,
          durability     = cur.durability or 100,
          max_durability = cur.max_durability or 100,
          temperature    = 720,
          unique         = true,
        })
        tx:toast("Ember Blade stoked back to 720 deg")
      end)
      world.transaction(function(tx)
        tx:show_panel(build_codex_panel(player))
      end)
    end
  end
end)
