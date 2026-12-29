-- Existing trials have no co-op leader. Keep their solo quest and reward state.
function migrate(_from, _to, data)
  return data
end
