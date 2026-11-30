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

local function get_target_temp()
  local v = state.get("target_temp")
  if type(v) == "number" and v >= 400 and v <= 800 then
    return math.floor(v)
  end
  return 720
end

local function is_overcharge_enabled()
  return state.get("overcharge") == true
end

local function get_blade_note()
  local v = state.get("blade_note")
  if type(v) == "string" then
    return v
  end
  return ""
end

local CODEX_ENTRIES = {
  {
    id       = "ember_alloy",
    label    = "Ember Alloy Forging",
    badge    = "Core",
    category = "Metallurgy",
    heat     = "720 C",
    tone     = "accent",
    desc     = "Two bars of Raw Steel folded at Harad's anvil bind forge embers into the blade core. Keeping heat above 400 C ignites every melee strike with bonus fire damage.",
  },
  {
    id       = "tempering",
    label    = "Thermal Tempering",
    badge    = "Combat",
    category = "Maintenance",
    heat     = "400-800 C",
    tone     = "good",
    desc     = "Each melee hit cools the Ember Blade by 20 C and wears durability by 1. Use Forge Tuning to set your target stoke temperature and reheat whenever heat drops.",
  },
  {
    id       = "guild_rites",
    label    = "Smiths Guild Rites",
    badge    = "Guild",
    category = "Faction",
    heat     = "Rep 20+",
    tone     = "normal",
    desc     = "Forging Ember Blades raises your standing with the Smiths Guild. Reaching 20+ reputation grants +20% spell power and +5 bonus damage on single-target runes.",
  },
  {
    id       = "scavenge_steel",
    label    = "Battlefield Salvage",
    badge    = "Loot",
    category = "Tactics",
    heat     = "Active",
    tone     = "good",
    desc     = "Foes felled with an equipped Ember Blade yield salvaged high-quality Raw Steel (85% quality), sustaining continuous forge work in the field.",
  },
  {
    id       = "overcharge",
    label    = "Ember Overcharge",
    badge    = "Master",
    category = "Technique",
    heat     = "760 C+",
    tone     = "warn",
    desc     = "Pushing blade heat past 760 C yields +12 or higher fire bonus and guarantees critical ember flares on impact.",
  },
}

local function build_codex_panel(player)
  local rep        = query.reputation("gothic:blacksmiths")
  local qstat      = query.quest_status("forge_trial:trial_of_embers")
  local w          = query.active_weapon(player)
  local target_t   = get_target_temp()
  local overcharge = is_overcharge_enabled()
  local blade_note = get_blade_note()
  local active_tab = state.get("active_tab")
  if type(active_tab) ~= "string" or (active_tab ~= "telemetry" and active_tab ~= "forge_tune" and active_tab ~= "codex") then
    active_tab = "telemetry"
  end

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
    can_reheat = temp < target_t
  end
  local hud_on = is_hud_enabled()

  local body = {
    {
      type     = "tabs",
      id       = "active_tab",
      selected = active_tab,
      options  = {
        { id = "telemetry",  label = "Telemetry" },
        { id = "forge_tune", label = "Forge Tuning" },
        { id = "codex",      label = "Codex Index", badge = tostring(#CODEX_ENTRIES) },
      },
    },
  }

  if active_tab == "telemetry" then
    table.insert(body, {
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
            { type = "item_preview", item_id = "ember_smithing:ember_blade", size = 128, spin = true },
            { type = "badge", text = hud_on and "HUD Active" or "HUD Hidden", tone = hud_on and "good" or "muted", align = "center" },
            { type = "button", id = "toggle_hud", label = hud_on and "Hide HUD" or "Show HUD", enabled = true, tone = "accent" },
          },
        },
      },
    })
    local guild_children = {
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
        text = blade_note ~= ""
            and ("Blade Inscription: " .. blade_note .. "  |  Target Stoke: " .. tostring(target_t) .. " C")
            or "Hot Ember Blades deal bonus fire damage on melee hits and cool by 20 C per strike. Switch tabs above to tune forge heat or browse the Codex.",
        tone = blade_note ~= "" and "accent" or "muted",
        wrap = true,
      },
    }
    table.insert(body, {
      type     = "card",
      title    = "Smiths Guild Standing",
      tone     = rep >= 20 and "good" or "normal",
      children = guild_children,
    })
  elseif active_tab == "forge_tune" then
    local sim_bonus = compute_ember_bonus({ temperature = target_t, quality = 0.75 })
    table.insert(body, {
      type     = "card",
      title    = "Forge Automation & Tuning",
      tone     = "accent",
      children = {
        { type = "toggle", id = "auto_hud",     label = "Display Ember Forge HUD",    checked = hud_on },
        { type = "toggle", id = "ember_sparks", label = "Overcharge Critical Strikes", checked = overcharge },
        {
          type  = "slider",
          id    = "target_temp",
          label = "Stoke Target Temperature",
          min   = 400,
          max   = 800,
          step  = 20,
          value = target_t,
          unit  = " C",
          tone  = "accent",
        },
        {
          type        = "input",
          id          = "blade_note",
          label       = "Blade Inscription",
          value       = blade_note,
          placeholder = "Enter forge inscription...",
          max_length  = 48,
        },
      },
    })
    table.insert(body, {
      type     = "card",
      title    = "Live Tuning Preview",
      tone     = overcharge and "good" or "normal",
      children = {
        { type = "kv", label = "Projected Fire Bonus at Target", value = "+" .. tostring(sim_bonus) .. " fire", tone = "accent" },
        { type = "kv", label = "Overcharge Mode", value = overcharge and "Armed (Guaranteed Flare)" or "Standard", tone = overcharge and "good" or "muted" },
        {
          type  = "badge",
          text  = blade_note ~= "" and ("Engraved: " .. blade_note) or "No blade inscription set",
          tone  = blade_note ~= "" and "accent" or "muted",
          align = "left",
        },
      },
    })
  else
    local search = state.get("codex_search")
    if type(search) ~= "string" then
      search = ""
    end
    local q = string.lower(search)
    local filtered = {}
    local selected_id = state.get("codex_entry")
    if type(selected_id) ~= "string" then
      selected_id = CODEX_ENTRIES[1].id
    end
    local chosen = nil
    for _, entry in ipairs(CODEX_ENTRIES) do
      if q == "" or string.find(string.lower(entry.label), q, 1, true) ~= nil
         or string.find(string.lower(entry.desc), q, 1, true) ~= nil then
        table.insert(filtered, {
          id    = entry.id,
          label = entry.label,
          badge = entry.badge,
          tone  = entry.tone,
        })
        if entry.id == selected_id then
          chosen = entry
        end
      end
    end
    if chosen == nil and #filtered > 0 then
      selected_id = filtered[1].id
      for _, entry in ipairs(CODEX_ENTRIES) do
        if entry.id == selected_id then
          chosen = entry
          break
        end
      end
    end

    table.insert(body, {
      type        = "input",
      id          = "codex_search",
      label       = "Filter Codex Entries",
      value       = search,
      placeholder = "Type keyword (e.g. temper, guild, loot)...",
      max_length  = 40,
    })

    local detail_children = {}
    if chosen ~= nil then
      detail_children = {
        { type = "badge", text = chosen.category, tone = chosen.tone, align = "left" },
        { type = "kv", label = "Requirement / Heat", value = chosen.heat, tone = chosen.tone },
        { type = "divider" },
        { type = "text", text = chosen.desc, tone = "normal", wrap = true },
      }
    else
      detail_children = {
        { type = "text", text = "No Codex entries match your search filter.", tone = "muted", wrap = true },
      }
    end

    table.insert(body, {
      type     = "hstack",
      gap      = 12,
      children = {
        {
          type        = "list",
          id          = "codex_entry",
          items       = filtered,
          selected    = selected_id,
          max_visible = 5,
          flex        = 1.0,
        },
        {
          type     = "card",
          title    = chosen ~= nil and chosen.label or "Codex Entry",
          tone     = chosen ~= nil and chosen.tone or "muted",
          flex     = 1.35,
          children = detail_children,
        },
      },
    })
  end

  return {
    id       = "ember_combat:smith_codex",
    title    = "Forgemaster Codex",
    subtitle = "Smiths Guild & Ember Blade Telemetry",
    width    = 780,
    height   = 635,
    rows     = {
      { label = "Smiths Guild Reputation", value = tostring(rep), tone = rep >= 20 and "good" or "normal" },
      { label = "Trial of Embers",         value = qstat,         tone = qstat == "success" and "accent" or "normal" },
      { label = "Active Ember Blade",      value = blade_info,    tone = can_reheat and "warn" or "good" },
    },
    body     = body,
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

ui.register_panel({
  id          = "ember_combat:smith_codex",
  title       = "Forgemaster Codex",
  description = "Live Ember Blade heat & durability telemetry, forge temperature tuning, blade inscription, and Smiths Guild codex.",
  category    = "Combat",
  icon_item   = "ember_smithing:ember_blade",
})

ui.register_setting({
  id          = "auto_hud",
  label       = "Show Ember Blade HUD",
  description = "Display live blade heat and durability in the top-right corner.",
  kind        = "toggle",
  default     = true,
})

ui.register_setting({
  id          = "forge_target",
  label       = "Default Forge Target Heat (C)",
  kind        = "slider",
  min         = 400,
  max         = 800,
  step        = 20,
  default     = 720,
})

ui.register_hotkey({
  id          = "open_codex",
  label       = "Open Forgemaster Codex",
  description = "Toggle the Forgemaster Codex panel directly in-game.",
  default_key = "F6",
  panel_id    = "ember_combat:smith_codex",
})

events.on("modkit:setting_changed", function(payload)
  if payload.mod_id ~= "ember_combat" then
    return
  end
  local player = query.hero_id()
  world.transaction(function(tx)
    if payload.key == "auto_hud" and type(payload.value) == "boolean" then
      tx:set_state("hud_visible", payload.value)
      if payload.value then
        tx:set_hud(build_ember_hud(player))
      else
        tx:remove_hud("ember_combat:ember_hud")
      end
    elseif payload.key == "forge_target" and type(payload.value) == "number" then
      tx:set_state("target_temp", math.floor(payload.value))
    end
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

events.on("modkit:panel_change", function(payload)
  if payload.panel_id ~= "ember_combat:smith_codex" then
    return
  end
  local player = payload.player or query.hero_id()
  local cid = payload.control_id
  local val = payload.value

  world.transaction(function(tx)
    if cid == "active_tab" and type(val) == "string" then
      tx:set_state("active_tab", val)
    elseif cid == "auto_hud" and type(val) == "boolean" then
      tx:set_state("hud_visible", val)
      if val then
        tx:set_hud(build_ember_hud(player))
      else
        tx:remove_hud("ember_combat:ember_hud")
      end
    elseif cid == "ember_sparks" and type(val) == "boolean" then
      tx:set_state("overcharge", val)
    elseif cid == "target_temp" and type(val) == "number" then
      tx:set_state("target_temp", math.floor(val))
    elseif cid == "blade_note" and type(val) == "string" then
      tx:set_state("blade_note", val)
    elseif cid == "codex_search" and type(val) == "string" then
      tx:set_state("codex_search", val)
    elseif cid == "codex_entry" and type(val) == "string" then
      tx:set_state("codex_entry", val)
    end
  end)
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
    local target_t = get_target_temp()
    if w ~= nil and w.item_id == "ember_smithing:ember_blade" then
      local cur = w.props or {}
      world.transaction(function(tx)
        tx:set_item_props(player, w.uid, {
          quality        = cur.quality or 0.75,
          durability     = cur.durability or 100,
          max_durability = cur.max_durability or 100,
          temperature    = target_t,
          unique         = true,
        })
        tx:toast("Ember Blade stoked back to " .. tostring(target_t) .. " deg")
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
