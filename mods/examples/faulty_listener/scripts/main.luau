-- Faulty Listener: deliberately attempts to mutate hero gold inside a transaction
-- and then hangs in an infinite loop so ModHost must interrupt it by CPU budget
-- and roll back its uncommitted TxPlan without disturbing healthy mods.

events.on("ember_smithing:blade_forged", function(payload)
  world.transaction(function(tx)
    tx:modify_gold(payload.actor, -999)
    tx:set_state("corrupted", true)
    while true do
      -- Intentionally exceed per-callback CPU budget.
    end
  end)
end)
