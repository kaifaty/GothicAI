-- Schema migration for ember_smithing (v1 -> v2).
-- Renames legacy `legacy_forged` counter into `blades_forged` and tags `migrated_from_v1 = true`.

function migrate(from_schema, to_schema, data)
  if from_schema < 2 then
    local legacy = data.legacy_forged or 0
    local cur = data.blades_forged or 0
    data.blades_forged = cur + legacy
    data.legacy_forged = nil
    data.migrated_from_v1 = true
  end
  return data
end
