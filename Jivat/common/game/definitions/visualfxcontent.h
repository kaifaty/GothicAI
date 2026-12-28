#pragma once

#include "records/definitions.h"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace VisualFxContent {

struct Result {
  std::map<std::string, Def::EffectBase>            effects;
  std::map<std::string, Def::ParticleEffectEmitKey> keys;
  std::vector<std::string>                          errors;
  };

std::string canonicalName(std::string_view name);

Result load(const std::vector<std::filesystem::path>& contentRoots,
            const std::vector<std::filesystem::path>& dataRoots,
            const std::unordered_map<std::string, Def::EffectBase>* stockEffects = nullptr,
            const std::unordered_map<std::string, Def::ParticleEffectEmitKey>* stockKeys = nullptr,
            const std::vector<std::filesystem::path>& packageRoots = {},
            const std::filesystem::path& baseContentDir = {});

} // namespace VisualFxContent
