-- 1.1.0 keeps the standing under "standing".
events.on("modkit:world_loaded", function()
  if state.get("standing") == nil then
    state.set("standing", 30)
  end
end)
