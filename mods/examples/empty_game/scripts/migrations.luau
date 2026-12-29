-- Party membership and votes are session-local. Preserve the existing save data.
function migrate(_from, _to, data)
  return data
end
