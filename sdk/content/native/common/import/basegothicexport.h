#pragma once

#include <filesystem>

namespace BaseGothicExport {

// Writes `<out>/mod.json` (`id: "base_gothic"`, `kind: "game"`) and `<out>/data/*.json`
// directly from converted base definitions (`definitions/`, `outputunits/`, `programs/`).
// Works gracefully on both full stock Gothic II bases and minimal synthetic bases.
void write(const std::filesystem::path& out);

} // namespace BaseGothicExport
