-- Only server-dispatched events have a participant. A vote lives for one roster.
local parties = {}
local serial = 0

local function broadcast(group, event, id)
  assert(world.transaction(function(tx)
    for player in pairs(group.members) do
      tx:notify(player, event, id)
    end
  end))
end

local function cancel(group)
  local vote = group.vote
  if vote then
    group.vote = nil
    broadcast(group, "empty_game:travel_cancelled", vote.id)
  end
end

local function size(group)
  local count = 0
  for _ in pairs(group.members) do count += 1 end
  return count
end

local function prune(group)
  local changed = false
  for player, actor in pairs(group.members) do
    if not query.is_player(actor) then
      group.members[player] = nil
      changed = true
    end
  end
  if changed then cancel(group) end
end

events.on("empty_game:party_join", function()
  local c = query.participant()
  if not c or not c.party then return end
  -- A reconnect can reuse the same actor before the next simulation tick.
  for id, group in pairs(parties) do
    if id ~= c.party and group.members[c.player] then
      group.members[c.player] = nil
      group.vote = nil
      if not next(group.members) then parties[id] = nil end
    end
  end
  local group = parties[c.party] or {members = {}}
  prune(group)
  if not group.members[c.player] and size(group) >= 4 then return end
  cancel(group)
  group.members[c.player] = c.actor
  parties[c.party] = group
end)

local function current(c)
  local group = c and c.party and parties[c.party]
  if not group or group.members[c.player] ~= c.actor then return nil end
  prune(group)
  return group
end

events.on("empty_game:party_leave", function()
  local c = query.participant()
  local group = current(c)
  if not group then return end
  cancel(group)
  group.members[c.player] = nil
  if not next(group.members) then parties[c.party] = nil end
end)

events.on("empty_game:propose_travel", function()
  local c = query.participant()
  local group = current(c)
  if not group or not c.object or group.vote then return end
  if size(group) < 2 then return end
  serial += 1
  group.vote = {id = serial, destination = c.object, agreed = {[c.player] = true}}
  broadcast(group, "empty_game:travel_vote", serial)
end)

events.on("empty_game:answer_travel", function(answer)
  local c = query.participant()
  local group = current(c)
  local vote = group and group.vote
  if not vote or vote.id ~= answer.id or vote.destination ~= c.object then return end
  if answer.accept == false then
    cancel(group)
    return
  end
  if answer.accept ~= true then return end
  vote.agreed[c.player] = true
  for player in pairs(group.members) do
    if not vote.agreed[player] then return end
  end
  group.vote = nil
  broadcast(group, "empty_game:travel_ready", vote.id)
end)
