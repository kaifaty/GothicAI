#pragma once

#include <cmath>
#include <cstddef>
#include <string_view>

#include "graphics/clothgpu.h"

namespace ClothGpuCfg {

inline void basisFromYaw(float yawRad, Tempest::Vec3& outFwd, Tempest::Vec3& outRight) {
  // Matches Npc::mkPositionMatrix(): rotateOY(90 - degrees) maps local +Z to (cos(yaw), 0, sin(yaw)).
  outFwd   = {std::cos(yawRad), 0.f, std::sin(yawRad)};
  outRight = {std::sin(yawRad), 0.f, -std::cos(yawRad)};
  }

} // namespace ClothGpuCfg
