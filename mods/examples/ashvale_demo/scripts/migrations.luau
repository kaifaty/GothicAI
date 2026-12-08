-- State schema migrations for ashvale_demo (schema version 1).
return {
  [1] = function(st)
    if st.ending == nil then
      st.ending = "none"
    end
    return st
  end,
}
