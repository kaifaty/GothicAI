#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace daedalus {
class DaedalusScript;
}

namespace BaseGothicRoutines {

struct ExportContext final {
  const std::filesystem::path*                 outDir    = nullptr;
  daedalus::DaedalusScript*                    script    = nullptr;
  std::string                                  sha;
  const std::unordered_map<uint32_t, std::string>* itemByIdx = nullptr;
  };

void exportRoutines(const ExportContext& ctx);
void exportActivities(const ExportContext& ctx);

} // namespace BaseGothicRoutines
