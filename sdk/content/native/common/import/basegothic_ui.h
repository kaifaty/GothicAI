#pragma once

#include <filesystem>

namespace MenuDefinitions { struct Catalog; }

namespace BaseGothicUi {

// Exports MenuDefinitions::Catalog (when present) and canonical Gothic II system UI
// screens/themes into `<out>/ui/*.json`, and patches `<out>/mod.json` `"ui"` list.
void exportUi(const std::filesystem::path& out);

// Verifies `<base>/mod.json` `"ui"` entries and `<base>/ui/*.json` structural & catalog parity.
void verifyUi(const std::filesystem::path& base,
              const MenuDefinitions::Catalog* expectedCatalog = nullptr);

} // namespace BaseGothicUi
