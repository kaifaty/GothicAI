function migrate(from_schema, to_schema, data)
  if from_schema < 2 then
    data.standing = data.rep or 0
    data.rep = nil
  end
  return data
end
