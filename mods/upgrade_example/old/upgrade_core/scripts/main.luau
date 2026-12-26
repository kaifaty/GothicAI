-- 1.0.0 keeps the standing under "rep".
events.on("modkit:world_loaded", function()
  if state.get("rep") == nil then
    state.set("rep", 30)
  end
end)
