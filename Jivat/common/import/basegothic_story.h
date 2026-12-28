#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace daedalus {
class DaedalusScript;
}

namespace NativeBaseCatalog {
struct Profile;
}

namespace BaseGothicStory {

struct ExportContext final {
  const std::filesystem::path*                     outDir      = nullptr;
  daedalus::DaedalusScript*                        script      = nullptr;
  const NativeBaseCatalog::Profile*                profile     = nullptr;
  std::string                                      sha;
  const std::unordered_map<uint32_t, std::string>* npcByIdx    = nullptr;
  const std::unordered_map<uint32_t, std::string>* itemByIdx   = nullptr;
  const std::unordered_map<uint32_t, std::string>* dialogByIdx = nullptr;
  };

void exportQuests(const ExportContext& ctx);
void exportDialogs(const ExportContext& ctx);
void exportAmbientDialogs(const ExportContext& ctx);
void exportChapters(const ExportContext& ctx);
void exportTriggers(const ExportContext& ctx);
std::string generateStoryHooksLuau();
bool exportStoryHooks(const ExportContext& ctx);
std::string generateWorldTransitionsLuau(const ExportContext& ctx);
bool exportWorldTransitions(const ExportContext& ctx);

} // namespace BaseGothicStory
