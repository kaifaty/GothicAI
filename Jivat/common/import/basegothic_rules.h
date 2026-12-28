#pragma once

#include "utils/codepage.h"

#include <filesystem>
#include <string>
#include <unordered_set>

namespace daedalus {
class DaedalusScript;
}

namespace BaseGothicRules {

struct ExportContext final {
  const std::filesystem::path*     outDir = nullptr;
  daedalus::DaedalusScript*        script = nullptr;
  GothicText::Codepage             textEncoding = GothicText::Codepage::Windows1251;
  std::string                      sha;
  std::unordered_set<std::string>* exportedFactions = nullptr;
  };

void exportRules(const ExportContext& ctx);
void exportFactionsAndGuilds(const ExportContext& ctx);

} // namespace BaseGothicRules
