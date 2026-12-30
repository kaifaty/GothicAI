#pragma once
#include <array>
#include <cmath>
#include <cstdint>
namespace Pilot {
struct Vertex28 {
  float pos[3];
  uint32_t normal;
  float uv[2];
  uint32_t color;
};
inline uint32_t encode(float x, float y, float z) {
  const float d = std::abs(x) + std::abs(y) + std::abs(z);
  if (!std::isfinite(d) || d == 0)
    return 0x80008000u;
  x /= d;
  y /= d;
  if (z < 0) {
    float a = (1 - std::abs(y)) * (x >= 0 ? 1 : -1);
    y = (1 - std::abs(x)) * (y >= 0 ? 1 : -1);
    x = a;
  }
  auto q = [](float f) { return uint32_t(uint16_t(std::lround(32767 * f))); };
  return q(x) | (q(y) << 16);
}
inline std::array<float, 3> decode(uint32_t n) {
  if (n == 0x80008000u)
    return {};
  float x = int16_t(n) / 32767.f, y = int16_t(n >> 16) / 32767.f, z = 1 - std::abs(x) - std::abs(y);
  if (z < 0) {
    x += x >= 0 ? z : -z;
    y += y >= 0 ? z : -z;
  }
  float d = std::sqrt(x * x + y * y + z * z);
  return {x / d, y / d, z / d};
}
} // namespace Pilot
