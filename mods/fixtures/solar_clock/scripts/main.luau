ui.register_hotkey({
  id = "switch",
  label = "Switch between noon and midnight",
  default_key = "Alt+7",
})

events.on("modkit:hotkey", function(event)
  if event.hotkey_id ~= "solar_clock:switch" then
    return
  end
  local night = not state.get("night")
  world.transaction(function(tx)
    tx:set_time(night and 0 or 12, 0)
    tx:set_state("night", night)
  end)
end)
