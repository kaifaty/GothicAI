-- Долина Эшвейл (Ashvale Demo RPG) — standalone vertical-slice game script (SDK v2.0).
-- Zero Gothic II files, zero hardcoded Khorinis assumptions.
-- Showcases:
--   * Action-RPG combat.formula & level.up hooks (<= 0.25 ms read-only)
--   * Witcher-style Ember Spark sign (spell.cast hook)
--   * Anvil smithing (recipe.compute_props + modkit:item_crafted)
--   * Consumable vitality elixir (item.use hook)
--   * Two-ending quest "Пепельный тракт" (combat_victory OR peaceful_accord) with AI-NPC facts
--   * Persistent custom HUD + In-Game Codex panel in Mod Hub (F11) / hotkey F7

local QUEST_ID = "ashvale_demo:ashen_road"
local SWORD_ID = "ashvale_demo:ember_sword"
local ELIXIR_ID = "ashvale_demo:vitality_elixir"
local TOKEN_ID = "ashvale_demo:bandit_token"
local SIGN_ID = "ashvale_demo:igni_spark"
local HUD_ID = "ashvale_demo:hud"
local CODEX_ID = "ashvale_demo:codex"

-- ---------------------------------------------------------------------------
-- UI registration (Mod Hub F11, setting, hotkey)
-- ---------------------------------------------------------------------------
if ui and ui.register_panel then
  ui.register_panel({
    id          = CODEX_ID,
    title       = "Кодекс долины Эшвейл",
    description = "Хроника долины, статус задания «Пепельный тракт», репутация и боевые умения.",
    category    = "Game",
  })
end

if ui and ui.register_setting then
  ui.register_setting({
    id          = "show_zone_toasts",
    label       = "Уведомления о зонах долины",
    description = "Показывать название локации при входе в новую зону Эшвейла.",
    kind        = "toggle",
    default     = true,
  })
end

if ui and ui.register_hotkey then
  ui.register_hotkey({
    id          = "open_codex",
    label       = "Открыть Кодекс Эшвейла",
    description = "Открыть или закрыть Кодекс долины Эшвейл.",
    default_key = "F7",
    panel_id    = CODEX_ID,
  })
end

-- ---------------------------------------------------------------------------
-- Helper: refresh minimalist custom HUD
-- ---------------------------------------------------------------------------
local function current_objective()
  local status = query.quest_status(QUEST_ID)
  local ending = state.get("ending") or "none"
  if status == "success" then
    if ending == "peaceful_accord" then
      return "Тракт открыт миром (перемирие)"
    end
    return "Тракт расчищен в бою"
  end
  if status == "running" then
    if (state.get("sword_forged") or 0) > 0 then
      return "Опушка: бой с лазутчиком или мир через Кейла"
    end
    return "Выковать Клинок Углей у Брана или поговорить с Кейлом"
  end
  return "Поговорите со стражником Вардом у башни"
end

local function refresh_hud(tx)
  local zoneName = state.get("current_zone") or "Долина Эшвейл"
  local rep = query.reputation("ashvale_demo:villagers")
  local level = query.attr(query.hero_id(), "level")
  if level <= 0 then level = 1 end

  tx:set_hud({
    id     = HUD_ID,
    anchor = "top_right",
    width  = 290,
    title  = "Эшвейл — " .. zoneName,
    body   = {
      { type = "kv", label = "Цель", value = current_objective(), tone = "accent" },
      { type = "kv", label = "Репутация", value = tostring(math.floor(rep)), tone = rep >= 0 and "good" or "warn" },
      { type = "kv", label = "Уровень", value = tostring(math.floor(level)), tone = "normal" },
      { type = "text", text = "F7: Кодекс | F11: Mod Hub", tone = "muted" },
    },
  })
end

local function show_codex(tx)
  local status = query.quest_status(QUEST_ID)
  local ending = state.get("ending") or "в процессе"
  local villagersRep = query.reputation("ashvale_demo:villagers")
  local raidersRep = query.reputation("ashvale_demo:raiders")
  local forged = state.get("sword_forged") or 0
  local kills = state.get("hostiles_defeated") or 0

  tx:show_panel({
    id       = CODEX_ID,
    title    = "Кодекс долины Эшвейл",
    subtitle = "Standalone Action-RPG (Modkit SDK v2.0 + WorldPack)",
    width    = 580,
    height   = 420,
    body     = {
      {
        type     = "card",
        title    = "Задание: Пепельный тракт",
        tone     = status == "success" and "good" or "accent",
        children = {
          { type = "kv", label = "Статус", value = status, tone = "accent" },
          { type = "kv", label = "Исход", value = tostring(ending), tone = "good" },
          { type = "kv", label = "Текущая цель", value = current_objective() },
        },
      },
      {
        type     = "card",
        title    = "Показатели странника",
        children = {
          { type = "kv", label = "Жители Эшвейла", value = tostring(math.floor(villagersRep)), tone = "good" },
          { type = "kv", label = "Люди с перевала", value = tostring(math.floor(raidersRep)), tone = "normal" },
          { type = "kv", label = "Выковано клинков", value = tostring(math.floor(forged)) },
          { type = "kv", label = "Повержено врагов", value = tostring(math.floor(kills)) },
          { type = "divider" },
          {
            type = "text",
            text = "Долина работает целиком на открытых ассетах engine-core, процедурной карте 100x100 м и WorldPack ИИ-сервера без файлов Gothic II.",
            tone = "muted",
            wrap = true,
          },
        },
      },
    },
    actions  = {
      { id = "close", label = "Закрыть", enabled = true },
    },
  })
end

-- ---------------------------------------------------------------------------
-- Read-only synchronous hooks (<= 0.25 ms)
-- ---------------------------------------------------------------------------
hooks.register("combat.formula", function(ctx)
  local weaponDmg = ctx.weapon_damage or 0
  local str = ctx.attacker_str or 10
  local prot = ctx.victim_protection or 0
  local dmg = weaponDmg + math.floor(str * 1.35) - prot
  local crit = (str >= 35)
  if crit then
    dmg = math.floor(dmg * 1.4)
  end
  if dmg < 6 then
    dmg = 6
  end
  return { damage = dmg, critical = crit }
end)

hooks.register("level.up", function(ctx)
  local newLevel = ctx.new_level or 2
  local bonusHp = 15 + math.min(10, newLevel * 2)
  return { lp_gained = 10, hp_gained = bonusHp }
end)

hooks.register("spell.cast", function(ctx)
  -- Ember Spark sign scales slightly when the caster already forged an Ember Sword.
  local sp = query.spell(SIGN_ID)
  local isSign = (ctx.spell_item_id == SIGN_ID)
    or (sp ~= nil and ctx.spell_id == sp.runtime_id)
  if isSign and (state.get("sword_forged") or 0) > 0 then
    return { cancel = false, damage_scale = 1.25, bonus_damage = 8 }
  end
  return { cancel = false, damage_scale = 1.0, bonus_damage = 0 }
end)

-- ---------------------------------------------------------------------------
-- Crafting, consumables, and dialog guards
-- ---------------------------------------------------------------------------
hooks.register("recipe.compute_props", function(ctx)
  if ctx.recipe_id ~= "ashvale_demo:forge_ember_sword" then
    return nil
  end
  local str = query.attr(ctx.actor, "str")
  local quality = math.min(1.0, 0.65 + str * 0.005)
  return {
    quality        = quality,
    durability     = 100.0,
    max_durability = 100.0,
    temperature    = 680.0,
    unique         = true,
    custom         = {
      forged_in = "ashvale_demo:bran_forge",
    },
  }
end)

hooks.register("item.use", function(ctx)
  if ctx.item_id ~= ELIXIR_ID then
    return false
  end
  local hp = query.attr(ctx.actor, "hp")
  local hpMax = query.attr(ctx.actor, "hp_max")
  if hpMax > 0 and hp >= hpMax then
    return false
  end
  local heal = hpMax > 0 and math.min(55, hpMax - hp) or 55
  world.transaction(function(tx)
    tx:consume_item(ctx.actor, ELIXIR_ID, 1)
    tx:modify_attr(ctx.actor, "hp", heal)
    tx:set_state("elixirs_used", (state.get("elixirs_used") or 0) + 1)
    tx:toast("Эликсир бодрости восстановил здоровье (+" .. tostring(heal) .. " HP)")
  end)
  return true
end)

hooks.register("dialog.can_show", function(ctx)
  if ctx.dialog_id == "ashvale_demo:vard_combat_turnin" then
    local hasToken = query.item_count(ctx.player, TOKEN_ID) > 0
    local defeated = (state.get("raider_defeated") or 0) > 0
    return hasToken or defeated
  end
  if ctx.dialog_id == "ashvale_demo:kale_peaceful_accord" then
    return (state.get("raider_defeated") or 0) == 0
  end
  return true
end)

-- ---------------------------------------------------------------------------
-- World & Gameplay Events
-- ---------------------------------------------------------------------------
events.on("modkit:world_loaded", function(ev)
  world.transaction(function(tx)
    tx:set_state("loaded_world", ev.world_id or "ASHVALE.ZEN")
    tx:set_state("current_zone", "Южный въезд")
    tx:set_time(9, 15)
    refresh_hud(tx)
    tx:toast("Добро пожаловать в долину Эшвейл")
  end)
end)

local ZONE_TITLES = {
  village_square = "Площадь Эшвейла",
  bran_forge     = "Кузница Брана",
  forest_edge    = "Северная опушка",
}

events.on("modkit:zone_enter", function(ev)
  local title = ZONE_TITLES[ev.zone_id] or ev.zone_id or "Долина Эшвейл"
  world.transaction(function(tx)
    tx:set_state("current_zone", title)
    tx:set_state("last_zone_enter", ev.zone_id)
    refresh_hud(tx)
    tx:toast("Локация: " .. title)
  end)
end)

events.on("modkit:zone_exit", function(ev)
  world.transaction(function(tx)
    tx:set_state("last_zone_exit", ev.zone_id)
  end)
end)

events.on("modkit:interact", function(ev)
  local hero = query.hero_id()
  world.transaction(function(tx)
    tx:set_state("last_interact_mob", ev.mob_id)
    if ev.mob_id == "ashvale_demo:watchtower_chest" then
      tx:once("ashvale_watchtower_chest_loot", function()
        tx:give_item(hero, "ashvale_demo:iron_ingot", 2)
        tx:give_item(hero, "ashvale_demo:ash_charcoal", 2)
        tx:give_item(hero, "ashvale_demo:ember_herb", 2)
        tx:toast("В сундуке башни найдены слитки, уголь и тлеющая трава")
      end)
    elseif ev.mob_id == "ashvale_demo:valley_signpost" then
      tx:toast("Указатель: Запад — Кузница | Восток — Трактир | Север — Башня и Опушка")
    elseif ev.mob_id == "ashvale_demo:inn_hearth" then
      tx:toast("Тёплый очаг трактира согревает путника")
    end
  end)
end)

events.on("modkit:item_crafted", function(ev)
  if ev.recipe_id ~= "ashvale_demo:forge_ember_sword" then
    return
  end
  local crafter = ev.crafter or query.hero_id()
  local prev = state.get("sword_forged") or 0
  world.transaction(function(tx)
    tx:set_state("sword_forged", prev + 1)
    tx:once("ashvale_first_ember_sword", function()
      tx:add_xp(crafter, 120)
      if query.quest_status(QUEST_ID) == "running" then
        tx:quest_entry(QUEST_ID, "На наковальне Брана я выковал Клинок Углей. Теперь можно выйти на северную опушку.")
      end
      tx:emit_fact(
        "ashvale_demo:ember_sword_forged",
        "Странник выковал Клинок Углей на наковальне Брана в Эшвейле.",
        { scope = "global", subject = "ASH_BRAN", tags = { "ashvale", "smithing", "ember_sword" } }
      )
      tx:toast("Выкован Клинок Углей (+120 XP)")
    end)
    refresh_hud(tx)
  end)
end)

events.on("modkit:npc_death", function(ev)
  local killer = ev.killer or query.hero_id()
  local victimArchetype = ev.archetype_id or ev.victim_symbol or ""
  local prevKills = state.get("hostiles_defeated") or 0
  world.transaction(function(tx)
    tx:set_state("hostiles_defeated", prevKills + 1)
    tx:set_state("last_killed", victimArchetype)
    if killer ~= 0 then
      tx:add_xp(killer, 140)
    end
    if victimArchetype == "ashvale_demo:raider_scout" or victimArchetype == "ASH_RAIDER" then
      tx:set_state("raider_defeated", 1)
      if killer ~= 0 then
        tx:give_item(killer, TOKEN_ID, 1)
      end
      if query.quest_status(QUEST_ID) == "running" then
        tx:quest_entry(QUEST_ID, "Лазутчик с перевала повержен. Нужно отнести его жетон Варду.")
      end
      tx:emit_fact(
        "ashvale_demo:raider_defeated",
        "Странник победил лазутчика с перевала у северной опушки Эшвейла.",
        { scope = "global", subject = "ASH_VARD", tags = { "ashvale", "combat", "raiders" } }
      )
      tx:toast("Лазутчик повержен! Получен жетон перевала (+140 XP)")
    else
      if killer ~= 0 then
        tx:give_item(killer, "ashvale_demo:wolf_pelt", 1)
      end
      tx:toast("Пепельный волк повержен (+140 XP)")
    end
    refresh_hud(tx)
  end)
end)

events.on("modkit:dialog_chosen", function(ev)
  local hero = query.hero_id()
  if ev.dialog_id == "ashvale_demo:vard_offer" then
    world.transaction(function(tx)
      tx:quest_start(QUEST_ID)
      tx:emit_fact(
        "ashvale_demo:quest_started",
        "Вард поручил страннику разобраться с угрозой на северном тракте Эшвейла.",
        { scope = "global", subject = "ASH_VARD", tags = { "ashvale", "quest", "ashen_road" } }
      )
      tx:toast("Новое задание: Пепельный тракт")
      refresh_hud(tx)
    end)
  elseif ev.dialog_id == "ashvale_demo:vard_combat_turnin" then
    world.transaction(function(tx)
      tx:once("ashvale_ashen_road_done", function()
        tx:set_state("ending", "combat_victory")
        if query.item_count(hero, TOKEN_ID) > 0 then
          tx:consume_item(hero, TOKEN_ID, 1)
        end
        tx:quest_entry(QUEST_ID, "Вард принял жетон лазутчика. Северный тракт Эшвейла открыт силой оружия.")
        tx:quest_status(QUEST_ID, "success")
        tx:add_xp(hero, 300)
        tx:modify_gold(hero, 180)
        tx:modify_reputation("ashvale_demo:villagers", 35)
        tx:modify_reputation("ashvale_demo:raiders", -20)
        tx:emit_fact(
          "ashvale_demo:road_cleared_combat",
          "Странник силой расчистил северный тракт от лазутчиков с перевала, и стража Варда вновь открыла дорогу.",
          { scope = "global", subject = "ASH_VARD", tags = { "ashvale", "quest", "combat_victory" } }
        )
        tx:toast("Задание выполнено (силовой исход): +300 XP")
      end)
      refresh_hud(tx)
    end)
  elseif ev.dialog_id == "ashvale_demo:kale_peaceful_accord" then
    world.transaction(function(tx)
      tx:once("ashvale_ashen_road_done", function()
        tx:set_state("ending", "peaceful_accord")
        tx:quest_entry(QUEST_ID, "Через следопыта Кейла заключено перемирие с людьми с перевала. Северный тракт открыт без кровопролития.")
        tx:quest_status(QUEST_ID, "success")
        tx:add_xp(hero, 280)
        tx:modify_gold(hero, 120)
        tx:modify_reputation("ashvale_demo:villagers", 25)
        tx:modify_reputation("ashvale_demo:raiders", 30)
        tx:emit_fact(
          "ashvale_demo:road_cleared_peace",
          "Странник и следопыт Кейл заключили перемирие с людьми с перевала, открыв северный тракт Эшвейла без боя.",
          { scope = "global", subject = "ASH_KALE", tags = { "ashvale", "quest", "peaceful_accord" } }
        )
        tx:toast("Задание выполнено (перемирие): +280 XP")
      end)
      refresh_hud(tx)
    end)
  end
end)

events.on("modkit:level_up", function(ev)
  world.transaction(function(tx)
    tx:set_state("last_level_up", ev.new_level or 2)
    tx:toast("Новый уровень: " .. tostring(ev.new_level or 2) .. "!")
    refresh_hud(tx)
  end)
end)

events.on("modkit:open_panel", function(ev)
  if ev.panel_id ~= CODEX_ID then
    return
  end
  world.transaction(function(tx)
    show_codex(tx)
  end)
end)

events.on("modkit:panel_action", function(ev)
  if ev.panel_id == CODEX_ID and ev.action_id == "close" then
    world.transaction(function(tx)
      tx:close_panel()
    end)
  end
end)
