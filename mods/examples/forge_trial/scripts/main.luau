-- Forge Trial: Phase 3 quest campaign mod (0 C++ edits).
-- Demonstrates native mod dialogs (works at GOTHIC_AI=0), QuestLog sync,
-- faction reputation, cross-mod event listeners, and AI-NPC fact projection.

hooks.register("dialog.can_show", function(ctx)
  if ctx.dialog_id == "forge_trial:harad_turnin" then
    return query.item_count(ctx.player, "ember_smithing:ember_blade") > 0
  end
  return true
end)

events.on("modkit:dialog_chosen", function(payload)
  local hero = query.hero_id()
  if payload.dialog_id == "forge_trial:harad_offer" then
    world.transaction(function(tx)
      tx:quest_start("forge_trial:trial_of_embers")
      tx:emit_fact(
        "forge_trial:accepted",
        "Harad challenged the hero to forge an Ember Blade at Khorinis smithy.",
        { scope = "npc", subject = "VLK_412_HARAD", tags = { "quest", "smithing" } }
      )
      tx:toast("New Quest: Trial of Embers")
    end)
  elseif payload.dialog_id == "forge_trial:harad_turnin" then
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
  if query.quest_status("forge_trial:trial_of_embers") == "running" then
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

-- The host dispatches this for the speaker who accepted Harad's offer.
local trial = "forge_trial:trial_of_embers"
local function atHarad()
  local c = query.participant()
  if not c or not c.party or not c.object or query.npc_symbol(c.object) ~= "VLK_412_HARAD"
    or query.is_dead(c.object) or query.quest_status(trial) ~= "running" then return nil end
  return c
end

events.on("forge_trial:lead", function()
  local c = atHarad()
  if not c or state.get_scoped("world", "leader") then return end
  assert(world.transaction(function(tx)
    tx:set_scoped("world", "leader", c.player)
    tx:set_scoped("world", "company", c.party)
  end))
end)

local plans = {
  escort = "We will escort Harad's steel shipment through the city gate.",
  intercept = "We will intercept the thieves before they reach Harad's steel shipment.",
}

events.on("forge_trial:plan", function(request)
  local c = atHarad()
  if not c or state.get_scoped("world", "company") ~= c.party then return end
  local entry = plans[request.plan]
  if not entry or state.get_scoped("world", "plan") or state.get_scoped("player", "proposal") then return end
  assert(world.transaction(function(tx)
    tx:set_scoped("player", "proposal", request.plan)
    if state.get_scoped("world", "leader") == c.player then
      tx:set_scoped("world", "plan", request.plan)
      tx:quest_entry(trial, entry)
    end
  end))
end)
