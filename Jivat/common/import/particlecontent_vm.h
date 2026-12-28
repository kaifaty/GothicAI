#pragma once

#include "game/definitions/particlecontent.h"

#include <filesystem>
#include <vector>

namespace ParticleContentVm {
ParticleContent::Catalog openCatalog(const std::filesystem::path& baseRoot);
ParticleContent::Result check(const std::filesystem::path& baseRoot, const std::filesystem::path& contentRoot);
GameHost::ParticleNameCheck nameChecker(std::vector<std::filesystem::path> extraContentRoots = {});
}
