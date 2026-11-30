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

local function build_ember_hud(player)
  local rep = query.reputation("gothic:blacksmiths")
  local w   = query.active_weapon(player)
  local temp    = 25
  local dur     = 100
  local max_dur = 100
  local bonus   = 0
  local equipped = (w ~= nil and w.item_id == "ember_smithing:ember_blade")
  if equipped then
    temp    = math.floor((w.props ~= nil and w.props.temperature) or 100)
    dur     = math.floor((w.props ~= nil and w.props.durability) or 100)
    max_dur = math.floor((w.props ~= nil and w.props.max_durability) or 100)
    bonus   = compute_ember_bonus(w.props)
  end
  local badge_text = equipped and (bonus > 0 and ("+" .. tostring(bonus) .. " Fire Dmg") or "Blade Cold")
                     or "Ember Blade Sheathed"
  local badge_tone = (equipped and bonus > 0) and "accent" or (equipped and "warn" or "muted")
  return {
    id     = "ember_combat:ember_hud",
    anchor = "top_right",
    order  = 10,
    width  = 250,
    title  = "Ember Forge HUD",
    body   = {
      {
        type    = "bar",
        label   = "Blade Heat",
        current = temp,
        max     = 800,
        text    = tostring(temp) .. " C",
        tone    = temp >= 400 and "accent" or "warn",
      },
      {
        type    = "bar",
        label   = "Durability",
        current = dur,
        max     = max_dur,
        text    = tostring(dur) .. " / " .. tostring(max_dur),
        tone    = dur >= 50 and "good" or "warn",
      },
      { type = "badge", text = badge_text, tone = badge_tone, align = "center" },
      { type = "divider" },
      { type = "kv", label = "Smiths Renown", value = tostring(rep), tone = rep >= 20 and "good" or "normal" },
    },
  }
end

local function is_hud_enabled()
  local v = state.get("hud_visible")
  if v == nil then
    return true
  end
  return v == true
end

local function build_codex_panel(player)
  local rep   = query.reputation("gothic:blacksmiths")
  local qstat = query.quest_status("forge_trial:trial_of_embers")
  local w     = query.active_weapon(player)
  local blade_info = "None equipped"
  local can_reheat = false
  local temp       = 25
  local dur        = 100
  local max_dur    = 100
  local bonus      = 0
  if w ~= nil and w.item_id == "ember_smithing:ember_blade" then
    temp    = math.floor((w.props ~= nil and w.props.temperature) or 100)
    dur     = math.floor((w.props ~= nil and w.props.durability) or 100)
    max_dur = math.floor((w.props ~= nil and w.props.max_durability) or 100)
    bonus   = compute_ember_bonus(w.props)
    blade_info = tostring(temp) .. " deg (+" .. tostring(bonus) .. " dmg)"
    can_reheat = temp < 720
  end
  local hud_on = is_hud_enabled()
  return {
    id       = "ember_combat:smith_codex",
    title    = "Forgemaster Codex",
    subtitle = "Smiths Guild & Ember Blade Telemetry",
    width    = 780,
    height   = 580,
    rows     = {
      { label = "Smiths Guild Reputation", value = tostring(rep), tone = rep >= 20 and "good" or "normal" },
      { label = "Trial of Embers",         value = qstat,         tone = qstat == "success" and "accent" or "normal" },
      { label = "Active Ember Blade",      value = blade_info,    tone = can_reheat and "warn" or "good" },
    },
    body     = {
      {
        type     = "hstack",
        gap      = 12,
        children = {
          {
            type     = "card",
            title    = "Ember Blade Telemetry",
            tone     = can_reheat and "warn" or "accent",
            flex     = 1.7,
            children = {
              { type = "kv", label = "Equipped Status", value = blade_info, tone = can_reheat and "warn" or "good" },
              {
                type    = "bar",
                label   = "Forge Heat",
                current = temp,
                max     = 800,
                text    = tostring(temp) .. " / 800 C",
                tone    = temp >= 400 and "accent" or "warn",
              },
              {
                type    = "bar",
                label   = "Blade Durability",
                current = dur,
                max     = max_dur,
                text    = tostring(dur) .. " / " .. tostring(max_dur),
                tone    = dur >= 50 and "good" or "warn",
              },
              {
                type  = "badge",
                text  = bonus > 0 and ("Active Bonus: +" .. tostring(bonus) .. " Fire") or "Stoke blade above 400 C for fire bonus",
                tone  = bonus > 0 and "accent" or "muted",
                align = "left",
              },
            },
          },
          {
            type     = "vstack",
            gap      = 8,
            flex     = 0.8,
            children = {
              { type = "item_preview", item_id = "ember_smithing:ember_blade", size = 132, spin = true },
              { type = "badge", text = hud_on and "HUD Active" or "HUD Hidden", tone = hud_on and "good" or "muted", align = "center" },
              { type = "button", id = "toggle_hud", label = hud_on and "Hide HUD" or "Show HUD", enabled = true, tone = "accent" },
            },
          },
        },
      },
      {
        type     = "card",
        title    = "Smiths Guild Standing",
        tone     = rep >= 20 and "good" or "normal",
        children = {
          { type = "kv", label = "Trial of Embers", value = qstat, tone = qstat == "success" and "accent" or "normal" },
          {
            type    = "bar",
            label   = "Guild Reputation",
            current = math.max(0, rep),
            max     = 100,
            text    = tostring(rep) .. " / 100",
            tone    = rep >= 20 and "good" or "normal",
          },
          { type = "divider" },
          {
            type = "text",
            text = "Hot Ember Blades deal bonus fire damage on melee hits and cool by 20 C per strike. Stoke the blade here or forge anew at Harad's anvil.",
            tone = "muted",
            wrap = true,
          },
        },
      },
    },
    actions  = {
      { id = "reheat_blade", label = "Stoke Embers", enabled = can_reheat },
      { id = "close",        label = "Close",        enabled = true },
    },
  }
end

events.on("modkit:item_crafted", function(payload)
  if payload.recipe_id ~= "ember_smithing:forge_ember_blade" then
    return
  end
  if not is_hud_enabled() then
    return
  end
  local player = payload.actor or query.hero_id()
  world.transaction(function(tx)
    tx:set_hud(build_ember_hud(player))
  end)
end)

events.on("modkit:open_panel", function(payload)
  if payload.panel_id ~= "ember_combat:smith_codex" then
    return
  end
  local player = payload.player or query.hero_id()
  world.transaction(function(tx)
    tx:show_panel(build_codex_panel(player))
    if is_hud_enabled() then
      tx:set_hud(build_ember_hud(player))
    end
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
  if payload.action_id == "toggle_hud" then
    local player = payload.player or query.hero_id()
    local next_on = not is_hud_enabled()
    world.transaction(function(tx)
      tx:set_state("hud_visible", next_on)
      if next_on then
        tx:set_hud(build_ember_hud(player))
      else
        tx:remove_hud("ember_combat:ember_hud")
      end
    end)
    world.transaction(function(tx)
      tx:show_panel(build_codex_panel(player))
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
        if is_hud_enabled() then
          tx:set_hud(build_ember_hud(player))
        end
      end)
    end
  end
end)
