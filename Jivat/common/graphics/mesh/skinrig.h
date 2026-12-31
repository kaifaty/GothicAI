#pragma once

#include "asset/modeltypes.h"
#include "skeletonprofile.h"

#include <Tempest/Matrix4x4>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace SkinRig {
// All tables use the original node indices shared by animation tracks and skin weights.
struct Rig final {
  asset::ModelHierarchy hierarchy{};
  std::string fingerprint;
  std::vector<Tempest::Matrix4x4> bind;
  std::vector<Tempest::Matrix4x4> inverseBind;
  SkeletonProfile profile;
  };

// Shared by the compiler and by runtime hierarchies without a prepared rig.
Tempest::Matrix4x4 localTransform(const asset::ModelHierarchyNode& node, const asset::Vec3& offset);
SkeletonProfile detectProfile(const asset::ModelHierarchy& src);

std::string fingerprint(const asset::ModelHierarchy& src);
std::vector<uint8_t> encode(const asset::ModelHierarchy& src);
Rig decode(std::span<const uint8_t> bytes);
}
