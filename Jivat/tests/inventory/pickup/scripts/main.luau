-- One shared chest, one named sword and a fixed-price offer between two players.
-- Entity handles and positions come from the host, never from a guest packet.
local sword = "gothic:itmw_1h_sword_01"
local price = 20
local opened = {}
local offer = nil

local function transfer(tx, source, destination, serial)
  tx:consume_item(source, sword, 1)
  tx:give_item(destination, sword, 1, {unique = true, custom = {serial = serial}})
end

local function resolve(tx, c)
  if not c.alive then return "inactive" end
  if c.distance2 > 200 * 200 then return "far" end
  if not c.access then return "denied" end
  if c.action == "open" or c.action == "take" then
    if c.locked then return "locked" end
    if c.action == "open" then return "opened" end
    if not opened[c.participant] then return "closed" end
    if query.item_count(c.chest, sword) ~= 1 then return "empty" end
    if c.serial == "" then return "invalid" end
    transfer(tx, c.chest, c.actor, c.serial)
    return "taken"
  end
  if not c.peer_online then return "offline" end
  if c.action == "offer" then
    if offer then return "busy" end
    if query.item_count(c.actor, sword) ~= 1 then return "missing" end
    if c.serial == "" then return "invalid" end
    return "reserved"
  end
  if not offer or offer.seller ~= c.peer or offer.buyer ~= c.actor
      or c.action ~= "buy:" .. offer.sequence then return "expired" end
  if query.item_count(c.peer, sword) ~= 1 then return "missing" end
  if c.serial ~= offer.serial then return "changed" end
  if query.gold(c.actor) < price then return "poor" end
  transfer(tx, c.peer, c.actor, c.serial)
  tx:modify_gold(c.actor, -price)
  tx:modify_gold(c.peer, price)
  return "sold"
end

events.on("pickup:leave", function(c)
  opened[c.participant] = nil
  if offer and (offer.seller == c.actor or offer.buyer == c.actor) then offer = nil end
end)

events.on("pickup:command", function(c)
  -- A sequence is unique per participant across the save, even across reconnects.
  local key = "inventory/" .. c.participant .. "/" .. c.sequence
  local result
  assert(world.transaction(function(tx)
    tx:once(key, function()
      result = resolve(tx, c)
      tx:set_state(key .. "/action", c.action)
      tx:set_state(key, result)
    end)
  end))
  -- A receipt replay must never restore a cancelled lease or reopen a chest.
  if result == "opened" then opened[c.participant] = true end
  if result == "reserved" then
    offer = {seller = c.actor, buyer = c.peer, sequence = c.sequence, serial = c.serial}
  elseif result == "sold" then
    offer = nil
  end
  if state.get(key .. "/action") ~= c.action then
    state.set("reply", "conflict")
  else
    state.set("reply", state.get(key))
  end
end)

events.on("pickup:inspect", function()
  state.set("seller", offer and offer.seller or 0)
end)
