#pragma once

#include "utils/codepage.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace daedalus { class DaedalusScript; }

namespace BaseGothicEffects {

struct ExportContext final {
  const std::filesystem::path*                     outDir        = nullptr;
  const daedalus::DaedalusScript*                  script        = nullptr;
  GothicText::Codepage                             textEncoding  = GothicText::Codepage::Windows1251;
  std::string                                      sha;
  const std::unordered_map<uint32_t, std::string>* itemByIdx     = nullptr;
  std::unordered_set<std::string>*                 exportedItems = nullptr;
  };

void exportItemsAndEffects(const ExportContext& ctx);
void exportSpellsAndEffects(const ExportContext& ctx);
void exportStatuses(const ExportContext& ctx);

// Generates deterministic `scripts/items.luau` and `scripts/spells.luau` when stock
// Daedalus definitions are loaded (`ctx.script != nullptr`). Returns true if scripts exist.
bool exportEffectScripts(const ExportContext& ctx);

} // namespace BaseGothicEffects
