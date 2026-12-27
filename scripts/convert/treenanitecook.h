#pragma once

#include <filesystem>
#include <string_view>

void cookTreeNanite(const std::filesystem::path& geometry, const std::filesystem::path& materials,
                    const std::filesystem::path& output, const std::filesystem::path& rig = {});

void cookTreeClod(const std::filesystem::path& geometry, const std::filesystem::path& materials,
                  const std::filesystem::path& targetGlb, const std::filesystem::path& rig = {},
                  bool enableVoxels = false, float baseVoxelSizeCm = 4.0f, float transitionErrorMult = 1.f,
                  const std::filesystem::path& voxelSource = {}, const std::filesystem::path& shootSource = {},
                  std::string_view crownMotion = {}, float crownLevelMult = 0.f, bool orientedCrown = false);
