-- 1.1.0 counts all orders together.
events.on("modkit:world_loaded", function()
  if state.get("orders") == nil then
    state.set("orders", 0)
  end
end)
