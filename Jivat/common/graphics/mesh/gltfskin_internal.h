#pragma once

#include "asset/modeltypes.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#endif
#include "../../../../sdk/content/native/lib/cgltf/cgltf.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// Private helpers shared only between gltfskin.cpp and animretarget.cpp (platform layer).
namespace gltf_skin_internal {

using Mat4f = std::array<float, 16>; // column-major: m[col*4 + row]

inline std::string decodedString(const char* raw) {
  if(raw == nullptr)
    return {};
  std::string value(raw);
  value.resize(cgltf_decode_string(value.data()));
  return value;
  }

inline std::string toUpperAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  return out;
  }

// Convert glTF right-handed metre affine matrix L to Gothic left-handed centimetre matrix:
// L_gothic = D * L_gltf * D^-1, where D = diag(-100, 100, 100).
// Rotation block conjugates by S = diag(-1, 1, 1) (preserves det = +1); translation maps by D.
inline Mat4f gltfMatrixToGothic(const Mat4f& m, const char* errPrefix) {
  for(float v : m)
    if(!std::isfinite(v))
      throw std::runtime_error(std::string(errPrefix) + "non-finite matrix element");
  if(std::abs(m[3]) > 1e-4f || std::abs(m[7]) > 1e-4f || std::abs(m[11]) > 1e-4f || std::abs(m[15] - 1.f) > 1e-4f)
    throw std::runtime_error(std::string(errPrefix) + "node matrix must be affine");
  Mat4f out = m;
  // Conjugation S * R * S negates entries (row==0) XOR (col==0) in the 3x3 block.
  out[1] = -m[1];
  out[2] = -m[2];
  out[4] = -m[4];
  out[8] = -m[8];
  // Translation scaled to cm with X mirrored.
  out[12] = -m[12] * 100.f;
  out[13] =  m[13] * 100.f;
  out[14] =  m[14] * 100.f;
  out[3] = 0.f; out[7] = 0.f; out[11] = 0.f; out[15] = 1.f;
  return out;
  }

inline asset::Mat4 toAssetMat4(const Mat4f& m) {
  asset::Mat4 out;
  for(unsigned c = 0; c < 4; ++c)
    out.columns[c] = asset::Vec4(m[c * 4 + 0], m[c * 4 + 1], m[c * 4 + 2], m[c * 4 + 3]);
  return out;
  }

// Extract unit glTF quaternion (x, y, z, w) from a 3x3 rotation matrix (column-major Mat4f).
inline std::array<float, 4> quatFromGltfMatrix(const Mat4f& m) {
  // Normalize basis columns to remove any uniform/non-uniform scale before extracting rotation.
  double r[3][3];
  for(int c = 0; c < 3; ++c) {
    const double lx = m[size_t(c) * 4 + 0];
    const double ly = m[size_t(c) * 4 + 1];
    const double lz = m[size_t(c) * 4 + 2];
    const double len = std::sqrt(lx * lx + ly * ly + lz * lz);
    if(len < 1e-12)
      return {0.f, 0.f, 0.f, 1.f};
    r[0][c] = lx / len;
    r[1][c] = ly / len;
    r[2][c] = lz / len;
    }
  const double trace = r[0][0] + r[1][1] + r[2][2];
  double x = 0, y = 0, z = 0, w = 1;
  if(trace > 0.0) {
    const double s = std::sqrt(trace + 1.0) * 2.0;
    w = 0.25 * s;
    x = (r[2][1] - r[1][2]) / s;
    y = (r[0][2] - r[2][0]) / s;
    z = (r[1][0] - r[0][1]) / s;
    }
  else if(r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
    const double s = std::sqrt(std::max(0.0, 1.0 + r[0][0] - r[1][1] - r[2][2])) * 2.0;
    w = (r[2][1] - r[1][2]) / s;
    x = 0.25 * s;
    y = (r[0][1] + r[1][0]) / s;
    z = (r[0][2] + r[2][0]) / s;
    }
  else if(r[1][1] > r[2][2]) {
    const double s = std::sqrt(std::max(0.0, 1.0 + r[1][1] - r[0][0] - r[2][2])) * 2.0;
    w = (r[0][2] - r[2][0]) / s;
    x = (r[0][1] + r[1][0]) / s;
    y = 0.25 * s;
    z = (r[1][2] + r[2][1]) / s;
    }
  else {
    const double s = std::sqrt(std::max(0.0, 1.0 + r[2][2] - r[0][0] - r[1][1])) * 2.0;
    w = (r[1][0] - r[0][1]) / s;
    x = (r[0][2] + r[2][0]) / s;
    y = (r[1][2] + r[2][1]) / s;
    z = 0.25 * s;
    }
  const double len = std::sqrt(x * x + y * y + z * z + w * w);
  if(len < 1e-12)
    return {0.f, 0.f, 0.f, 1.f};
  return {float(x / len), float(y / len), float(z / len), float(w / len)};
  }

inline std::array<float, 4> slerpGltfQuat(const std::array<float, 4>& a, std::array<float, 4> b, float u) {
  double dotv = double(a[0]) * b[0] + double(a[1]) * b[1] + double(a[2]) * b[2] + double(a[3]) * b[3];
  if(dotv < 0.0) {
    dotv = -dotv;
    for(float& v : b) v = -v;
    }
  std::array<float, 4> out;
  if(dotv > 0.9995) {
    for(size_t i = 0; i < 4; ++i)
      out[i] = a[i] + (b[i] - a[i]) * u;
    } else {
    const double theta = std::acos(std::clamp(dotv, -1.0, 1.0));
    const double sinT  = std::sin(theta);
    const double wa    = std::sin((1.0 - double(u)) * theta) / sinT;
    const double wb    = std::sin(double(u) * theta) / sinT;
    for(size_t i = 0; i < 4; ++i)
      out[i] = float(wa * a[i] + wb * b[i]);
    }
  const double len = std::sqrt(double(out[0]) * out[0] + double(out[1]) * out[1] +
                               double(out[2]) * out[2] + double(out[3]) * out[3]);
  if(len > 1e-12)
    for(float& v : out) v = float(v / len);
  else
    out = {0.f, 0.f, 0.f, 1.f};
  return out;
  }

// Convert glTF local TRS (metres, xyzw quaternion) to Jivat AnimationSample:
// - position: D * t = (-tx*100, ty*100, tz*100)
// - rotation: animmath.cpp mkMatrix(x,y,z,w) builds R_std(-x,-y,-z,w);
//   matching S * R_std(qx,qy,qz,qw) * S = R_std(qx,-qy,-qz,qw) yields asset::Quat(qw, -qx, qy, qz).
inline asset::AnimationSample gltfTrsToSample(const std::array<float, 3>& t, const std::array<float, 4>& q) {
  const double len = std::sqrt(double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3]);
  float qx = 0.f, qy = 0.f, qz = 0.f, qw = 1.f;
  if(len > 1e-12) {
    qx = float(q[0] / len);
    qy = float(q[1] / len);
    qz = float(q[2] / len);
    qw = float(q[3] / len);
    }
  asset::AnimationSample sample;
  sample.position = asset::Vec3(-t[0] * 100.f, t[1] * 100.f, t[2] * 100.f);
  sample.rotation = asset::Quat(qw, -qx, qy, qz);
  return sample;
  }

template<size_t N>
inline std::array<float, N> evalCgltfSampler(const cgltf_animation_sampler& sampler,
                                             float time,
                                             bool isQuat,
                                             const char* errPrefix) {
  const auto* inAcc  = sampler.input;
  const auto* outAcc = sampler.output;
  if(inAcc == nullptr || outAcc == nullptr || inAcc->count == 0)
    throw std::runtime_error(std::string(errPrefix) + "animation sampler missing input or output");

  const size_t keyCount = inAcc->count;
  const bool cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
  const size_t expectedOut = cubic ? keyCount * 3 : keyCount;
  if(outAcc->count < expectedOut)
    throw std::runtime_error(std::string(errPrefix) + "animation output accessor has too few elements");

  auto readTime = [&](size_t idx) -> float {
    float v = 0.f;
    if(!cgltf_accessor_read_float(inAcc, idx, &v, 1) || !std::isfinite(v))
      throw std::runtime_error(std::string(errPrefix) + "cannot read animation keyframe time");
    return v;
    };
  auto readVal = [&](size_t idx) -> std::array<float, N> {
    std::array<float, N> v{};
    if(!cgltf_accessor_read_float(outAcc, idx, v.data(), N))
      throw std::runtime_error(std::string(errPrefix) + "cannot read animation keyframe value");
    for(float f : v)
      if(!std::isfinite(f))
        throw std::runtime_error(std::string(errPrefix) + "non-finite animation keyframe value");
    return v;
    };
  auto keyVal = [&](size_t k) {
    return readVal(cubic ? (k * 3 + 1) : k);
    };

  if(keyCount == 1 || time <= readTime(0))
    return keyVal(0);
  if(time >= readTime(keyCount - 1))
    return keyVal(keyCount - 1);

  size_t lo = 0, hi = keyCount - 1;
  while(lo + 1 < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    if(readTime(mid) <= time)
      lo = mid;
    else
      hi = mid;
    }

  const float t0 = readTime(lo);
  const float t1 = readTime(hi);
  const float dt = t1 - t0;
  if(dt <= 1e-7f || sampler.interpolation == cgltf_interpolation_type_step)
    return keyVal(lo);

  const float u = std::clamp((time - t0) / dt, 0.f, 1.f);
  if(cubic) {
    const auto v0 = readVal(lo * 3 + 1);
    const auto b0 = readVal(lo * 3 + 2);
    const auto a1 = readVal(hi * 3 + 0);
    const auto v1 = readVal(hi * 3 + 1);
    const float u2 = u * u;
    const float u3 = u2 * u;
    const float h00 = 2.f * u3 - 3.f * u2 + 1.f;
    const float h10 = u3 - 2.f * u2 + u;
    const float h01 = -2.f * u3 + 3.f * u2;
    const float h11 = u3 - u2;
    std::array<float, N> out{};
    for(size_t i = 0; i < N; ++i)
      out[i] = h00 * v0[i] + h10 * dt * b0[i] + h01 * v1[i] + h11 * dt * a1[i];
    if constexpr(N == 4) {
      if(isQuat) {
        double len = 0.0;
        for(size_t i = 0; i < 4; ++i) len += double(out[i]) * out[i];
        len = std::sqrt(len);
        if(len > 1e-12)
          for(size_t i = 0; i < 4; ++i) out[i] = float(out[i] / len);
        else
          out = v0;
        }
      }
    return out;
    }

  const auto v0 = keyVal(lo);
  const auto v1 = keyVal(hi);
  if constexpr(N == 4) {
    if(isQuat)
      return slerpGltfQuat(v0, v1, u);
    }
  std::array<float, N> out{};
  for(size_t i = 0; i < N; ++i)
    out[i] = v0[i] + (v1[i] - v0[i]) * u;
  return out;
  }

} // namespace gltf_skin_internal
