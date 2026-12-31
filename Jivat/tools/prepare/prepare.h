#pragma once

#include <filesystem>

namespace ContentPrepare {
// Explicit preparation verifies the full input. Resolve already holds a lease
// on a validated runtime projection and tolerates missing graphics support.
void prepare(const std::filesystem::path& base);
void prepareResolved(const std::filesystem::path& base);
void buildSkin(const std::filesystem::path& source,const std::filesystem::path& output);
void packMeshes(const std::filesystem::path& source,const std::filesystem::path& output,bool compress);
void buildMeshes(const std::filesystem::path& source,const std::filesystem::path& output);
void selfTest(const std::filesystem::path& dir);
}
