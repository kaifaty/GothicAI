-- "migrations" shows how often the conversion ran on this save.
function migrate(from_schema, to_schema, data)
  if from_schema < 2 then
    data.orders = (data.orders_small or 0) + (data.orders_large or 0)
    data.orders_small = nil
    data.orders_large = nil
  end
  data.migrations = (data.migrations or 0) + 1
  return data
end
