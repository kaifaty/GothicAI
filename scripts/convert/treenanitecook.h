#pragma once

#include <filesystem>

void cookTreeNanite(const std::filesystem::path& geometry, const std::filesystem::path& materials,
                    const std::filesystem::path& output, const std::filesystem::path& rig = {});

void cookTreeClod(const std::filesystem::path& geometry, const std::filesystem::path& materials,
                  const std::filesystem::path& targetGlb, const std::filesystem::path& rig = {},
                  bool enableVoxels = false, float baseVoxelSizeCm = 4.0f);
