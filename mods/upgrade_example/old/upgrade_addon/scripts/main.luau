-- 1.0.0 counts small and large orders apart.
events.on("modkit:world_loaded", function()
  if state.get("orders_small") == nil then
    state.set("orders_small", 5)
    state.set("orders_large", 2)
  end
end)
