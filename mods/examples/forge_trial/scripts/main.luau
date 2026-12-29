-- Forge Trial: Phase 3 quest campaign mod (0 C++ edits).
-- Demonstrates native mod dialogs (works at GOTHIC_AI=0), QuestLog sync,
-- faction reputation, cross-mod event listeners, and AI-NPC fact projection.

local trial = "forge_trial:trial_of_embers"

hooks.register("dialog.can_show", function(ctx)
  if ctx.dialog_id == "forge_trial:harad_turnin" then
    return not state.get("shipment") and query.item_count(ctx.player, "ember_smithing:ember_blade") > 0
  end
  return true
end)

events.on("modkit:dialog_chosen", function(payload)
  local hero = query.hero_id()
  if payload.dialog_id == "forge_trial:harad_offer" and query.quest_status(trial) == "none" then
    world.transaction(function(tx)
      tx:quest_start("forge_trial:trial_of_embers")
      tx:set_state("speaker", payload.player)
      tx:emit_fact(
        "forge_trial:accepted",
        "Harad challenged the hero to forge an Ember Blade at Khorinis smithy.",
        { scope = "npc", subject = "VLK_412_HARAD", tags = { "quest", "smithing" } }
      )
      tx:toast("New Quest: Trial of Embers")
    end)
  elseif payload.dialog_id == "forge_trial:harad_turnin" and not state.get("shipment") then
    world.transaction(function(tx)
      tx:once("forge_trial_reward", function()
        tx:quest_entry("forge_trial:trial_of_embers", "Harad praised my Ember Blade and welcomed me among the smiths.")
        tx:quest_status("forge_trial:trial_of_embers", "success")
        tx:add_xp(hero, 350)
        tx:modify_gold(hero, 150)
        tx:modify_reputation("gothic:blacksmiths", 25)
        tx:modify_reputation("gothic:citizens", 10)
        tx:emit_fact(
          "forge_trial:completed",
          "The hero passed Harad's Trial of Embers by forging an Ember Blade and earned the respect of the Smiths Guild.",
          { scope = "global", subject = "VLK_412_HARAD", tags = { "quest", "smithing", "ember_blade" } }
        )
        tx:toast("Quest Completed: Trial of Embers (+350 XP)")
      end)
    end)
  end
end)

events.on("ember_smithing:blade_forged", function(_payload)
  if not state.get("shipment") and query.quest_status(trial) == "running" then
    world.transaction(function(tx)
      tx:once("forge_trial_forged_entry", function()
        tx:quest_entry("forge_trial:trial_of_embers", "I forged the Ember Blade. I should show it to Harad.")
        tx:emit_fact(
          "forge_trial:blade_ready",
          "The hero forged a glowing Ember Blade at Harad's anvil.",
          { scope = "npc", subject = "VLK_412_HARAD", tags = { "ember_blade", "smithing" } }
        )
      end)
    end)
  end
end)

local function distance2(a, b)
  local p, q = query.entity_pos(a), query.entity_pos(b)
  if not p or not q then return nil end
  return (p.x-q.x)^2 + (p.y-q.y)^2 + (p.z-q.z)^2
end

local function participant()
  local c = query.participant()
  if not c or not c.party or not c.object or query.is_dead(c.actor) or query.is_unconscious(c.actor) then return nil end
  return c
end

local function atHarad(allowCompleted)
  local c = participant()
  if not c or query.npc_symbol(c.object) ~= "VLK_412_HARAD" or query.is_dead(c.object)
    or (distance2(c.actor, c.object) or math.huge) > 800^2 then return nil end
  if query.quest_status(trial) ~= "running" and not (allowCompleted and state.get_scoped("world", "crossed")) then return nil end
  return c
end

local function shared(key)
  return state.get_scoped("world", key)
end

events.on("forge_trial:lead", function()
  local c = atHarad()
  if not c or shared("leader") or c.actor ~= state.get("speaker") then return end
  assert(world.transaction(function(tx)
    tx:set_state("shipment", true)
    tx:quest_entry(trial, "Harad accepted protection of his shipment in place of the blade.")
    tx:set_scoped("world", "leader", c.player)
    tx:set_scoped("world", "company", c.party)
    tx:set_scoped("world", "origin", query.world_id())
    local pos = query.entity_pos(c.object)
    tx:set_scoped("world", "forgeX", pos.x)
    tx:set_scoped("world", "forgeZ", pos.z)
  end))
end)

local plans = {
  escort = "We will escort the shipment and drive off the wolf following the cart.",
  intercept = "We will intercept the scavenger before it reaches Harad's steel shipment.",
}

events.on("forge_trial:plan", function(request)
  local c = atHarad()
  if not c or shared("company") ~= c.party then return end
  local entry = plans[request.plan]
  if not entry or shared("plan") or state.get_scoped("player", "proposal") then return end
  assert(world.transaction(function(tx)
    tx:set_scoped("player", "proposal", request.plan)
    tx:set_scoped("player", "journal", entry)
    if shared("leader") == c.player then
      tx:set_scoped("world", "plan", request.plan)
      tx:quest_entry(trial, entry)
    end
  end))
end)

local function leader()
  local c = participant()
  if not c or c.party ~= shared("company") or c.player ~= shared("leader")
    or query.world_id() ~= shared("origin") or query.quest_status(trial) ~= "running" then return nil end
  return c
end

events.on("forge_trial:hunt", function()
  local c = leader()
  if not c or not shared("plan") or state.get("kill") or query.is_dead(c.object)
    or (distance2(c.actor, c.object) or math.huge) > 800^2 then return end
  local enemy = shared("plan") == "escort" and "WOLF" or "SCAVENGER"
  if string.upper(query.npc_symbol(c.object)) ~= enemy then return end
  assert(world.transaction(function(tx)
    tx:set_state("quarry", c.object)
  end))
end)

-- Native combat and lifecycle events have no participant scope.
events.on("modkit:combat_hit", function(hit)
  if hit.killed and hit.damage > 0 and not state.get("kill") and hit.victim == state.get("quarry")
    and hit.attacker == state.get("speaker") and query.quest_status(trial) == "running" then
    assert(world.transaction(function(tx)
      tx:set_state("kill", true)
      tx:quest_entry(trial, "The shipment is safe. Recover Harad's seal.")
    end))
  end
end)

events.on("forge_trial:loot", function()
  local c = leader()
  if not c or shared("owner") or not state.get("kill") or c.object ~= state.get("quarry")
    or not query.is_dead(c.object) or (distance2(c.actor, c.object) or math.huge) > 800^2 then return end
  assert(world.transaction(function(tx)
    tx:give_item(c.actor, "forge_trial:seal", 1)
    tx:set_scoped("world", "owner", c.player)
    tx:quest_entry(trial, "Return the shipment seal to Harad for payment.")
  end))
end)

events.on("forge_trial:reward", function()
  local c = atHarad(true)
  if not c or c.party ~= shared("company") or not shared("owner") or state.get_scoped("player", "paid") then return end
  local proposal = state.get_scoped("player", "proposal")
  if not proposal then return end
  local bearer = c.player == shared("owner")
  if bearer then
    if query.item_count(c.actor, "forge_trial:seal") ~= 1 then return end
  elseif not shared("shown") then return end
  local trust = proposal == shared("plan") and 10 or 5
  assert(world.transaction(function(tx)
    tx:modify_gold(c.actor, 150)
    if bearer then tx:set_scoped("world", "shown", true) end
    tx:set_scoped("player", "paid", true)
    tx:set_scoped("player", "trust", trust)
    tx:set_scoped("player", "journal", trust == 10 and "Harad backed my plan and paid me." or "Harad paid me despite our disagreement.")
  end))
end)

events.on("forge_trial:cross", function()
  local c = leader()
  if not c or not state.get_scoped("player", "paid") or query.npc_symbol(c.object) ~= "VLK_412_HARAD"
    or query.is_dead(c.object) then return end
  local pos = query.entity_pos(c.actor)
  if not pos or (pos.x-shared("forgeX"))^2 + (pos.z-shared("forgeZ"))^2 <= 3000^2 then return end
  assert(world.transaction(function(tx)
    tx:set_scoped("world", "crossed", true)
    tx:quest_entry(trial, "We left the smithy with the shipment secured.")
    tx:quest_status(trial, "success")
  end))
end)

events.on("modkit:npc_death", function(event)
  if event.victim_symbol == "VLK_412_HARAD" and state.get("shipment") and query.quest_status(trial) == "running" then
    assert(world.transaction(function(tx)
      tx:quest_entry(trial, "Harad is dead. No further payments can be collected.")
      tx:quest_status(trial, "failed")
    end))
  end
end)
