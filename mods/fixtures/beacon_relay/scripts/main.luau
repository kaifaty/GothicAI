-- Each switch flips all lamps wired to it. A new round advances the signal.
local wiring = { { 1, 2 }, { 2, 3 }, { 3 } }
local targets = { "101", "010", "111" }

local function lamps(bits)
  local words = {}
  for i = 1, 3 do
    words[i] = string.sub(bits, i, i) == "1" and "ON" or "OFF"
  end
  return table.concat(words, "   /   ")
end

for i, group in ipairs(wiring) do
  ui.register_hotkey({
    id = "switch_" .. i,
    label = "Flip " .. table.concat(group, " + "),
    default_key = "F" .. (5 + i),
  })
end
ui.register_hotkey({ id = "send", label = "Send signal", default_key = "F9" })
ui.register_hotkey({ id = "start", label = "Start / play again", default_key = "F10" })

events.on("modkit:hotkey", function(event)
  if event.mod_id ~= "beacon_relay" then
    return
  end
  local id = event.hotkey_id
  local round = state.get("round") or 1
  local signal = state.get("signal") or "000"
  local moves = state.get("moves") or 0
  local won = state.get("won") or false
  local heading = "Match the target, then send"
  if id == "beacon_relay:start" then
    if won then
      round = round % #targets + 1
    end
    signal, moves, won = "000", 0, false
  elseif won then
    return
  elseif id == "beacon_relay:send" then
    won = signal == targets[round]
    heading = won and "Signal received!  F10 to play again" or "No reply. Adjust the lamps."
  else
    for i, group in ipairs(wiring) do
      if id == "beacon_relay:switch_" .. i then
        local bits = string.split(signal, "")
        for _, lamp in ipairs(group) do
          bits[lamp] = bits[lamp] == "1" and "0" or "1"
        end
        signal = table.concat(bits)
        moves += 1
      end
    end
  end

  world.transaction(function(tx)
    tx:set_time(won and 12 or 21, 0)
    tx:set_state("round", round)
    tx:set_state("moves", moves)
    tx:set_state("signal", signal)
    tx:set_state("won", won)
    tx:set_hud({
      id = "relay",
      title = heading,
      body = {
        { type = "text", text = "Target    " .. lamps(targets[round]) },
        { type = "text", text = "Lamps    " .. lamps(signal) },
        { type = "text", text = "Round " .. round .. "     /     " .. moves .. (moves == 1 and " move" or " moves") },
      },
    })
  end)
end)
