-- One shared clock, one co-op party. Only the server binds players to actors.
local partyId
local members = {}
local vote
local serial = 0
local combatMs = 0
local woundHP = 2 -- At 1 HP a non-hostile melee hit can trigger native unconsciousness.

local function standing(actor)
  return query.is_player(actor) and query.attr(actor, "hp") > woundHP
    and not query.is_dead(actor) and not query.is_unconscious(actor)
end

local function nearby(a, b, radius)
  local p, q = query.entity_pos(a), query.entity_pos(b)
  return p and q and (p.x-q.x)^2 + (p.y-q.y)^2 + (p.z-q.z)^2 <= radius^2
end

local function notify(tx, event, id)
  for player, actor in pairs(members) do
    if query.attr(actor, "hp") > 0 and not query.is_dead(actor) and not query.is_unconscious(actor) then
      tx:notify(player, event, id)
    end
  end
end

local function cancel()
  if not vote then return end
  local id = vote.id
  vote = nil
  assert(world.transaction(function(tx) notify(tx, "empty_game:sleep_cancelled", id) end))
end

local function roster(c)
  local count, changed = 0, false
  for player, actor in pairs(members) do
    if query.is_player(actor) then
      count += 1
    else
      members[player] = nil
      changed = true
    end
  end
  if count == 0 then
    partyId, vote, combatMs = nil, nil, 0
  elseif changed then
    if c.party == partyId then cancel() else vote = nil end
  end
  return count
end

events.on("empty_game:party_join", function()
  local c = query.participant()
  if not c then return end
  local count = roster(c)
  if partyId and partyId ~= c.party then
    -- A new binding cannot send notifications on behalf of the previous party.
    if members[c.player] then
      members[c.player] = nil
      vote = nil
      if not next(members) then partyId = nil end
    end
    return
  end
  if not c.party then return end
  if count >= 4 and not members[c.player] then return end
  cancel() -- A returning player can reclaim the same actor before the next tick.
  partyId = c.party
  members[c.player] = c.actor
end)

local function current()
  local c = query.participant()
  if not c or c.party ~= partyId or members[c.player] ~= c.actor then return nil end
  return c
end

events.on("empty_game:party_leave", function()
  local c = current()
  if not c then return end
  roster(c)
  cancel()
  members[c.player] = nil
  if not next(members) then partyId = nil end
end)

local function canSleep(c)
  if roster(c) < 2 or combatMs > 0 then return false end
  for _, actor in pairs(members) do
    if not standing(actor) then return false end
  end
  return true
end

events.on("empty_game:propose_sleep", function()
  local c = current()
  if not c or not canSleep(c) or vote then return end
  serial += 1
  vote = {id = serial, agreed = {[c.player] = true}}
  assert(world.transaction(function(tx) notify(tx, "empty_game:sleep_vote", serial) end))
end)

events.on("empty_game:answer_sleep", function(answer)
  local c = current()
  if not c or not vote or vote.id ~= answer.id then return end
  if not canSleep(c) or not vote or answer.accept == false then
    cancel()
    return
  end
  if answer.accept ~= true then return end
  vote.agreed[c.player] = true
  for player in pairs(members) do
    if not vote.agreed[player] then return end
  end
  local time = query.time_of_day()
  vote = nil
  assert(world.transaction(function(tx)
    tx:set_time((time.hour + 8) % 24, time.minute)
    notify(tx, "empty_game:slept", answer.id)
  end))
end)

local function member(actor)
  for _, id in pairs(members) do
    if actor == id then return query.is_player(id) end
  end
  return false
end

hooks.register("damage.calculate", function(hit)
  if not member(hit.victim) then return end
  if hit.attacker ~= hit.victim and member(hit.attacker) then return 0 end
  -- Last chance for an ally to help. A second hit can finish the wounded.
  local hp = query.attr(hit.victim, "hp")
  if hp > woundHP and hit.current_damage >= hp - woundHP then
    for _, actor in pairs(members) do
      if actor ~= hit.victim and standing(actor) then return hp - woundHP end
    end
  end
end)

events.on("empty_game:assist", function()
  local c = current()
  if not c or not standing(c.actor) or not member(c.object) then return end
  local target = c.object
  if query.attr(target, "hp") ~= woundHP or query.is_dead(target) or not nearby(c.actor, target, 250) then return end
  assert(world.transaction(function(tx)
    tx:modify_attr(target, "hp", math.max(1, math.floor(query.attr(target, "hp_max") / 2) - woundHP))
  end))
end)

events.on("modkit:tick", function(tick)
  combatMs = math.max(0, combatMs - tick.dt_ms)
end)

events.on("modkit:combat_hit", function(hit)
  if hit.damage <= 0 or not (member(hit.attacker) or member(hit.victim)) then return end
  combatMs = 5000
  -- Combat events have no participant notification route.
  vote = nil
  if member(hit.victim) then
    for _, actor in pairs(members) do
      if standing(actor) then return end
    end
    assert(world.transaction(function(tx)
      for _, actor in pairs(members) do
        local hp = query.attr(actor, "hp")
        if query.is_player(actor) and hp > 0 and hp <= woundHP then
          tx:modify_attr(actor, "hp", -hp)
        end
      end
      tx:emit_event("empty_game:party_defeated", {})
    end))
  elseif hit.killed and member(hit.attacker) and not query.is_player(hit.victim) then
    local eligible = {}
    for _, actor in pairs(members) do
      if standing(actor) and nearby(hit.attacker, actor, 3000) then
        table.insert(eligible, actor)
      end
    end
    assert(world.transaction(function(tx)
      for _, actor in ipairs(eligible) do tx:add_xp(actor, 120 / #eligible) end
    end))
  end
end)
