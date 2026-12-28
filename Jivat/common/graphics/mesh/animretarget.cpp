#include "animretarget.h"
#include "gltfskin_internal.h"

#include "resources.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

using gltf_skin_internal::Mat4f;
using gltf_skin_internal::decodedString;
using gltf_skin_internal::gltfTrsToSample;
using gltf_skin_internal::quatFromGltfMatrix;
using gltf_skin_internal::slerpGltfQuat;
using gltf_skin_internal::toAssetMat4;
using gltf_skin_internal::toUpperAscii;

constexpr const char* ErrPrefix = "anim retarget: ";
constexpr float DefaultBakeFps = 30.f;
constexpr float MaxClipDurationSec = 3600.f;
constexpr uint32_t MaxClipFrameCount = 240000u;

std::atomic<bool>& enabledFlag() {
  static std::atomic<bool> flag{[]() {
    const char* env = std::getenv("JIVAT_ANIM_RETARGET");
    return env == nullptr || env[0] != '0';
    }()};
  return flag;
  }

[[noreturn]] void reject(const std::string& reason) {
  throw std::runtime_error(std::string(ErrPrefix) + reason);
  }

// ---------------------------------------------------------------------------
// Double-precision 3D math in Jivat's column-major left-handed cm space.
// ---------------------------------------------------------------------------

struct Vec3d {
  double x = 0.0, y = 0.0, z = 0.0;
  };

Vec3d operator+(const Vec3d& a, const Vec3d& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3d operator-(const Vec3d& a, const Vec3d& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3d operator*(const Vec3d& a, double s)       { return {a.x * s, a.y * s, a.z * s}; }

double dot(const Vec3d& a, const Vec3d& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
  }

Vec3d cross(const Vec3d& a, const Vec3d& b) {
  return {
    a.y * b.z - a.z * b.y,
    a.z * b.x - a.x * b.z,
    a.x * b.y - a.y * b.x,
    };
  }

double length(const Vec3d& v) {
  return std::sqrt(dot(v, v));
  }

// Column-major 3x3 rotation matrix: m[col][row].
struct Mat3d {
  double m[3][3] = {
    {1.0, 0.0, 0.0},
    {0.0, 1.0, 0.0},
    {0.0, 0.0, 1.0},
    };
  };

Mat3d mat3Identity() {
  return Mat3d{};
  }

Mat3d mat3Mul(const Mat3d& a, const Mat3d& b) {
  Mat3d out{};
  for(int col = 0; col < 3; ++col) {
    for(int row = 0; row < 3; ++row) {
      out.m[col][row] = a.m[0][row] * b.m[col][0] +
                        a.m[1][row] * b.m[col][1] +
                        a.m[2][row] * b.m[col][2];
      }
    }
  return out;
  }

Mat3d mat3Transpose(const Mat3d& a) {
  Mat3d out{};
  for(int col = 0; col < 3; ++col)
    for(int row = 0; row < 3; ++row)
      out.m[col][row] = a.m[row][col];
  return out;
  }

Vec3d mat3MulVec(const Mat3d& a, const Vec3d& v) {
  return {
    a.m[0][0] * v.x + a.m[1][0] * v.y + a.m[2][0] * v.z,
    a.m[0][1] * v.x + a.m[1][1] * v.y + a.m[2][1] * v.z,
    a.m[0][2] * v.x + a.m[1][2] * v.y + a.m[2][2] * v.z,
    };
  }

bool mat3IsNearIdentity(const Mat3d& a, double eps = 1e-4) {
  for(int c = 0; c < 3; ++c)
    for(int r = 0; r < 3; ++r) {
      const double want = (c == r) ? 1.0 : 0.0;
      if(std::fabs(a.m[c][r] - want) > eps)
        return false;
      }
  return true;
  }

// Extract normalized rotation & translation from column-major asset::Mat4.
void decomposeAssetMat4(const asset::Mat4& src, Mat3d& outRot, Vec3d& outPos) {
  outPos = {double(src.columns[3].x), double(src.columns[3].y), double(src.columns[3].z)};
  for(int c = 0; c < 3; ++c) {
    const double lx = double(src.columns[c].x);
    const double ly = double(src.columns[c].y);
    const double lz = double(src.columns[c].z);
    const double len = std::sqrt(lx * lx + ly * ly + lz * lz);
    if(len < 1e-12) {
      outRot = mat3Identity();
      return;
      }
    outRot.m[c][0] = lx / len;
    outRot.m[c][1] = ly / len;
    outRot.m[c][2] = lz / len;
    }
  }

// Matches animmath.cpp mkMatrix(s.rotation.x, y, z, w): column-major R_std(-x, -y, -z, w).
Mat3d sampleQuatToMat3(const asset::Quat& q) {
  const double len = std::sqrt(double(q.x) * q.x + double(q.y) * q.y + double(q.z) * q.z + double(q.w) * q.w);
  if(len < 1e-12)
    return mat3Identity();
  const double x = double(q.x) / len;
  const double y = double(q.y) / len;
  const double z = double(q.z) / len;
  const double w = double(q.w) / len;

  Mat3d r{};
  r.m[0][0] = w * w + x * x - y * y - z * z;
  r.m[0][1] = 2.0 * (x * y - w * z);
  r.m[0][2] = 2.0 * (x * z + w * y);
  r.m[1][0] = 2.0 * (x * y + w * z);
  r.m[1][1] = w * w - x * x + y * y - z * z;
  r.m[1][2] = 2.0 * (y * z - w * x);
  r.m[2][0] = 2.0 * (x * z - w * y);
  r.m[2][1] = 2.0 * (y * z + w * x);
  r.m[2][2] = w * w - x * x - y * y + z * z;
  return r;
  }

// Extract standard unit quaternion (x, y, z, w) with w >= 0 from column-major Mat3d.
struct Quatd {
  double x = 0.0, y = 0.0, z = 0.0, w = 1.0;
  };

Quatd mat3ToStandardQuat(const Mat3d& rot) {
  // r[row][col] = rot.m[col][row]
  const double r00 = rot.m[0][0], r01 = rot.m[1][0], r02 = rot.m[2][0];
  const double r10 = rot.m[0][1], r11 = rot.m[1][1], r12 = rot.m[2][1];
  const double r20 = rot.m[0][2], r21 = rot.m[1][2], r22 = rot.m[2][2];

  const double trace = r00 + r11 + r22;
  Quatd q{};
  if(trace > 0.0) {
    const double s = std::sqrt(trace + 1.0) * 2.0;
    q.w = 0.25 * s;
    q.x = (r21 - r12) / s;
    q.y = (r02 - r20) / s;
    q.z = (r10 - r01) / s;
    }
  else if(r00 > r11 && r00 > r22) {
    const double s = std::sqrt(std::max(0.0, 1.0 + r00 - r11 - r22)) * 2.0;
    q.w = (r21 - r12) / s;
    q.x = 0.25 * s;
    q.y = (r01 + r10) / s;
    q.z = (r02 + r20) / s;
    }
  else if(r11 > r22) {
    const double s = std::sqrt(std::max(0.0, 1.0 + r11 - r00 - r22)) * 2.0;
    q.w = (r02 - r20) / s;
    q.x = (r01 + r10) / s;
    q.y = 0.25 * s;
    q.z = (r12 + r21) / s;
    }
  else {
    const double s = std::sqrt(std::max(0.0, 1.0 + r22 - r00 - r11)) * 2.0;
    q.w = (r10 - r01) / s;
    q.x = (r02 + r20) / s;
    q.y = (r12 + r21) / s;
    q.z = 0.25 * s;
    }

  const double len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if(len > 1e-12) {
    q.x /= len; q.y /= len; q.z /= len; q.w /= len;
    } else {
    q = {0.0, 0.0, 0.0, 1.0};
    }
  if(q.w < 0.0) {
    q.x = -q.x; q.y = -q.y; q.z = -q.z; q.w = -q.w;
    }
  return q;
  }

// Column-major 3x3 rotation matrix around unitAxis by angleRad (Rodrigues formula).
Mat3d axisAngleMat3(const Vec3d& unitAxis, double angleRad) {
  const double c = std::cos(angleRad);
  const double s = std::sin(angleRad);
  const double t = 1.0 - c;
  const double x = unitAxis.x, y = unitAxis.y, z = unitAxis.z;
  Mat3d r{};
  // col 0
  r.m[0][0] = c + x * x * t;
  r.m[0][1] = y * x * t + z * s;
  r.m[0][2] = z * x * t - y * s;
  // col 1
  r.m[1][0] = x * y * t - z * s;
  r.m[1][1] = c + y * y * t;
  r.m[1][2] = z * y * t + x * s;
  // col 2
  r.m[2][0] = x * z * t + y * s;
  r.m[2][1] = y * z * t - x * s;
  r.m[2][2] = c + z * z * t;
  return r;
  }

// Extract standard column-vector unit quaternion (x, y, z, w) from column-major Mat3d,
// then negate (x, y, z) to match animmath.cpp mkMatrix's conjugate convention.
asset::AnimationSample gothicTrToSample(const Vec3d& posCm, const Mat3d& rot) {
  const Quatd q = mat3ToStandardQuat(rot);
  asset::AnimationSample sample;
  sample.position = asset::Vec3(float(posCm.x), float(posCm.y), float(posCm.z));
  sample.rotation = asset::Quat(float(q.w), float(-q.x), float(-q.y), float(-q.z));
  return sample;
  }

// Shortest-arc 3x3 rotation mapping unit vector `from` onto unit vector `to`.
Mat3d shortestArcMat3(const Vec3d& from, const Vec3d& to) {
  const double d = std::clamp(dot(from, to), -1.0, 1.0);
  if(d > 0.999999)
    return mat3Identity();
  if(d < -0.1) // guard against near-180° flips on malformed rigs
    return mat3Identity();

  const Vec3d v = cross(from, to);
  const double c = d;
  const double k = 1.0 / (1.0 + c);

  // Rodrigues formula: R = I + [v]_x + [v]_x^2 / (1 + c)
  const double vx = v.x, vy = v.y, vz = v.z;
  Mat3d r{};
  // col 0
  r.m[0][0] = 1.0 + k * (-vy * vy - vz * vz);
  r.m[0][1] = vz + k * (vx * vy);
  r.m[0][2] = -vy + k * (vx * vz);
  // col 1
  r.m[1][0] = -vz + k * (vx * vy);
  r.m[1][1] = 1.0 + k * (-vx * vx - vz * vz);
  r.m[1][2] = vx + k * (vy * vz);
  // col 2
  r.m[2][0] = vy + k * (vx * vz);
  r.m[2][1] = -vx + k * (vy * vz);
  r.m[2][2] = 1.0 + k * (-vx * vx - vy * vy);
  return r;
  }

// ---------------------------------------------------------------------------
// glTF (RH metres, xyzw quat) -> Jivat (LH cm, conjugate quat) helpers.
// ---------------------------------------------------------------------------

Mat4f gltfTrsToMatrix(const std::array<float, 3>& t, const std::array<float, 4>& q) {
  const double len = std::sqrt(double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3]);
  double x = 0.0, y = 0.0, z = 0.0, w = 1.0;
  if(len > 1e-12) {
    x = q[0] / len; y = q[1] / len; z = q[2] / len; w = q[3] / len;
    }
  return {
    float(1.0 - 2.0 * (y * y + z * z)), float(2.0 * (x * y + w * z)),       float(2.0 * (x * z - w * y)),       0.f,
    float(2.0 * (x * y - w * z)),       float(1.0 - 2.0 * (x * x + z * z)), float(2.0 * (y * z + w * x)),       0.f,
    float(2.0 * (x * z + w * y)),       float(2.0 * (y * z - w * x)),       float(1.0 - 2.0 * (x * x + y * y)), 0.f,
    t[0],                               t[1],                               t[2],                               1.f,
    };
  }

asset::MdsAnimation defaultHeaderForClip(const std::string& clipName, uint32_t frameCount) {
  const bool isGesture = clipName.rfind("T_DIALOGGESTURE_", 0) == 0;
  const bool isDead    = (clipName == "S_DEAD" || clipName == "S_DEADB" || clipName == "DEAD");
  const bool isDie     = (clipName == "T_DEAD" || clipName == "T_DEADB" || clipName == "DEATH");
  const bool isFall    = (clipName == "S_FALLDN" || clipName == "FALL");
  const bool isJump    = (clipName == "S_JUMP" || clipName == "JUMP");
  const bool isLoop    = isDead || isFall ||
                         ((clipName.rfind("S_", 0) == 0) && !isJump &&
                          clipName.find("ATTACK") == std::string::npos) ||
                         clipName == "IDLE" || clipName == "WALK" || clipName == "RUN";
  const bool isMove    = isJump ||
                         clipName.find("RUNL") != std::string::npos ||
                         clipName.find("WALKL") != std::string::npos ||
                         clipName.find("WALKBL") != std::string::npos ||
                         clipName.find("STRAFE") != std::string::npos ||
                         clipName.find("JUMPB") != std::string::npos ||
                         clipName.find("DASH") != std::string::npos ||
                         clipName == "WALK" || clipName == "RUN";

  asset::MdsAnimation hdr{};
  hdr.name        = clipName;
  hdr.layer       = isGesture ? 2u : 1u;
  hdr.next        = isDie ? "S_DEAD" : (isLoop ? clipName : (isGesture ? "" : "S_RUN"));
  hdr.blend_in    = 0.1f;
  hdr.blend_out   = 0.1f;
  hdr.flags       = isFall ? asset::AnimationFlags::FLY
                           : (isMove ? asset::AnimationFlags::MOVE
                                     : (isLoop ? asset::AnimationFlags::IDLE : asset::AnimationFlags::NONE));
  hdr.direction   = asset::AnimationDirection::FORWARD;
  hdr.first_frame = 0;
  hdr.last_frame  = int32_t(frameCount > 0 ? frameCount - 1 : 0);
  return hdr;
  }

struct BindPoseCache {
  std::vector<Mat3d>  localR;
  std::vector<Vec3d>  localT;
  std::vector<Mat3d>  worldR;
  std::vector<Vec3d>  worldP;
  std::vector<size_t> topoOrder;
  };

BindPoseCache buildBindPoseCache(const asset::ModelHierarchy& h) {
  const size_t n = h.nodes.size();
  BindPoseCache cache;
  cache.localR.resize(n);
  cache.localT.resize(n);
  cache.worldR.resize(n);
  cache.worldP.resize(n);
  cache.topoOrder.reserve(n);

  for(size_t i = 0; i < n; ++i)
    decomposeAssetMat4(h.nodes[i].transform, cache.localR[i], cache.localT[i]);

  std::vector<uint8_t> state(n, 0); // 0=unvisited, 1=visiting, 2=done
  auto visit = [&](auto&& self, size_t idx) -> void {
    if(state[idx] == 2)
      return;
    if(state[idx] == 1)
      reject("cycle in skeleton hierarchy");
    state[idx] = 1;
    const int16_t p = h.nodes[idx].parent_index;
    if(p >= 0 && size_t(p) < n) {
      self(self, size_t(p));
      cache.worldR[idx] = mat3Mul(cache.worldR[size_t(p)], cache.localR[idx]);
      cache.worldP[idx] = cache.worldP[size_t(p)] + mat3MulVec(cache.worldR[size_t(p)], cache.localT[idx]);
      } else {
      cache.worldR[idx] = cache.localR[idx];
      cache.worldP[idx] = cache.localT[idx];
      }
    state[idx] = 2;
    cache.topoOrder.push_back(idx);
    };
  for(size_t i = 0; i < n; ++i)
    visit(visit, i);

  return cache;
  }

// Evaluate piecewise-linear / slerp track in glTF space.
std::array<float, 3> evalVec3Keys(const std::vector<float>& times,
                                  const std::vector<std::array<float, 3>>& vals,
                                  float t) {
  if(times.size() == 1 || t <= times.front())
    return vals.front();
  if(t >= times.back())
    return vals.back();
  size_t lo = 0, hi = times.size() - 1;
  while(lo + 1 < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    if(times[mid] <= t) lo = mid; else hi = mid;
    }
  const float dt = times[hi] - times[lo];
  if(dt <= 1e-7f)
    return vals[lo];
  const float u = std::clamp((t - times[lo]) / dt, 0.f, 1.f);
  return {
    vals[lo][0] + (vals[hi][0] - vals[lo][0]) * u,
    vals[lo][1] + (vals[hi][1] - vals[lo][1]) * u,
    vals[lo][2] + (vals[hi][2] - vals[lo][2]) * u,
    };
  }

std::array<float, 4> evalQuatKeys(const std::vector<float>& times,
                                  const std::vector<std::array<float, 4>>& vals,
                                  float t) {
  if(times.size() == 1 || t <= times.front())
    return vals.front();
  if(t >= times.back())
    return vals.back();
  size_t lo = 0, hi = times.size() - 1;
  while(lo + 1 < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    if(times[mid] <= t) lo = mid; else hi = mid;
    }
  const float dt = times[hi] - times[lo];
  if(dt <= 1e-7f)
    return vals[lo];
  const float u = std::clamp((t - times[lo]) / dt, 0.f, 1.f);
  return slerpGltfQuat(vals[lo], vals[hi], u);
  }

template<size_t N>
std::array<float, N> readJsonFloatArray(const rapidjson::Value& v, const char* label) {
  if(!v.IsArray() || v.Size() != N)
    reject(std::string("expected array of ") + std::to_string(N) + " floats for " + label);
  std::array<float, N> out{};
  for(size_t i = 0; i < N; ++i) {
    if(!v[rapidjson::SizeType(i)].IsNumber())
      reject(std::string("non-numeric element in ") + label);
    const double d = v[rapidjson::SizeType(i)].GetDouble();
    if(!std::isfinite(d))
      reject(std::string("non-finite element in ") + label);
    out[i] = float(d);
    }
  return out;
  }

void readJsonIntList(const rapidjson::Value& v, const char* label, std::vector<int32_t>& out) {
  if(!v.IsArray() || v.Empty())
    reject(std::string("expected non-empty integer array for ") + label);
  out.reserve(v.Size());
  for(rapidjson::SizeType i = 0; i < v.Size(); ++i) {
    if(!v[i].IsInt())
      reject(std::string("non-integer frame in ") + label);
    const int32_t frame = v[i].GetInt();
    if(frame < 0)
      reject(std::string("negative frame in ") + label);
    out.push_back(frame);
    }
  }

} // namespace

namespace AnimRetarget {

bool enabled() {
  return enabledFlag().load(std::memory_order_relaxed);
  }

void setEnabled(bool e) {
  enabledFlag().store(e, std::memory_order_relaxed);
  }

SkeletonProfile detectProfileForHierarchy(const asset::ModelHierarchy& hierarchy) {
  std::vector<std::string> names;
  std::vector<size_t>      parents;
  names.reserve(hierarchy.nodes.size());
  parents.reserve(hierarchy.nodes.size());
  for(const auto& n : hierarchy.nodes) {
    names.push_back(n.name);
    parents.push_back(n.parent_index < 0 ? SkeletonProfile::Invalid : size_t(n.parent_index));
    }
  return SkeletonProfile::detect(names, parents);
  }

void scaleMdsEventsForClip(asset::MdsAnimation& hdr, uint32_t oldFrames, uint32_t newFrames, float newFps) {
  if(newFrames == 0)
    return;
  const int32_t oldFirst = hdr.first_frame;
  const int32_t newLast  = int32_t(newFrames - 1);
  const uint32_t denom   = std::max(1u, oldFrames);
  const double ratio     = double(newFrames) / double(denom);

  auto scaleLocal = [&](int32_t local) -> int32_t {
    const int64_t scaled = std::llround(double(local) * ratio);
    return int32_t(std::clamp<int64_t>(scaled, 0, int64_t(newLast)));
    };

  for(auto& tag : hdr.events) {
    if(tag.type == asset::MdsEventType::HIT_END ||
       tag.type == asset::MdsEventType::PARRY_FRAME ||
       tag.type == asset::MdsEventType::COMBO_WINDOW) {
      for(int32_t& f : tag.frames)
        f = scaleLocal(f);
      tag.frame = tag.frames.empty() ? scaleLocal(tag.frame - oldFirst) : tag.frames.front();
      } else if(tag.type == asset::MdsEventType::OPTIMAL_FRAME) {
      for(int32_t& f : tag.frames) {
        const int32_t local = (f < oldFirst) ? (f - 1) : (f - oldFirst);
        f = scaleLocal(local);
        }
      tag.frame = tag.frames.empty() ? scaleLocal(tag.frame - oldFirst) : tag.frames.front();
      } else {
      tag.frame = scaleLocal(tag.frame - oldFirst);
      for(int32_t& f : tag.frames)
        f = scaleLocal(f - oldFirst);
      }
    }

  for(auto& s : hdr.sfx)
    s.frame = scaleLocal(s.frame - oldFirst);
  for(auto& g : hdr.sfx_ground)
    g.frame = scaleLocal(g.frame - oldFirst);
  for(auto& p : hdr.pfx)
    p.frame = scaleLocal(p.frame - oldFirst);
  for(auto& p : hdr.pfx_stop)
    p.frame = scaleLocal(p.frame - oldFirst);
  for(auto& m : hdr.morph)
    m.frame = scaleLocal(m.frame - oldFirst);
  for(auto& t : hdr.tremors)
    t.frame = scaleLocal(t.frame - oldFirst);

  hdr.first_frame = 0;
  hdr.last_frame  = newLast;
  if(newFps > 0.f)
    hdr.fps = newFps;
  }

GltfAnimationLibrary loadLibraryJson(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if(!file)
    reject("cannot open " + path.string());
  const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  if(text.empty())
    reject("empty animation library JSON: " + path.string());

  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(), text.size());
  if(doc.HasParseError() || !doc.IsObject())
    reject("invalid JSON in " + path.string());

  if(!doc.HasMember("format") || !doc["format"].IsInt() || doc["format"].GetInt() != 1)
    reject("unsupported animation library format (expected 1): " + path.string());

  float defaultFps = DefaultBakeFps;
  if(doc.HasMember("fps")) {
    if(!doc["fps"].IsNumber() || doc["fps"].GetDouble() <= 0.0 || doc["fps"].GetDouble() > 240.0)
      reject("invalid default fps in " + path.string());
    defaultFps = float(doc["fps"].GetDouble());
    }

  if(!doc.HasMember("skeleton") || !doc["skeleton"].IsArray() || doc["skeleton"].Empty())
    reject("missing skeleton array in " + path.string());
  const auto& skelArr = doc["skeleton"];
  if(skelArr.Size() > Resources::MAX_NUM_SKELETAL_NODES)
    reject("skeleton exceeds MAX_NUM_SKELETAL_NODES");

  GltfAnimationLibrary lib;
  if((doc.HasMember("overrideClips") && doc["overrideClips"].IsBool() && doc["overrideClips"].GetBool()) ||
     (doc.HasMember("replace") && doc["replace"].IsBool() && doc["replace"].GetBool()))
    lib.overrideClips = true;
  const size_t numBones = skelArr.Size();
  lib.hierarchy.nodes.resize(numBones);
  std::vector<std::array<float, 3>> bindT(numBones, {0.f, 0.f, 0.f});
  std::vector<std::array<float, 4>> bindQ(numBones, {0.f, 0.f, 0.f, 1.f});
  std::unordered_map<std::string, size_t> boneByName;
  boneByName.reserve(numBones);

  for(size_t i = 0; i < numBones; ++i) {
    const auto& bn = skelArr[rapidjson::SizeType(i)];
    if(!bn.IsObject() || !bn.HasMember("name") || !bn["name"].IsString())
      reject("skeleton bone missing name at index " + std::to_string(i));
    const std::string bname(bn["name"].GetString(), bn["name"].GetStringLength());
    if(bname.empty() || !boneByName.emplace(bname, i).second)
      reject("empty or duplicate bone name \"" + bname + "\"");

    int16_t parentIdx = -1;
    if(bn.HasMember("parent")) {
      if(!bn["parent"].IsInt())
        reject("invalid parent index on bone \"" + bname + "\"");
      const int p = bn["parent"].GetInt();
      if(p < -1 || p >= int(numBones) || p == int(i))
        reject("out-of-range parent index on bone \"" + bname + "\"");
      parentIdx = int16_t(p);
      }
    if(bn.HasMember("translation"))
      bindT[i] = readJsonFloatArray<3>(bn["translation"], "bone translation");
    if(bn.HasMember("rotation"))
      bindQ[i] = readJsonFloatArray<4>(bn["rotation"], "bone rotation");

    const Mat4f localGltf   = gltfTrsToMatrix(bindT[i], bindQ[i]);
    const Mat4f localGothic = gltf_skin_internal::gltfMatrixToGothic(localGltf, ErrPrefix);

    auto& dst = lib.hierarchy.nodes[i];
    dst.parent_index = parentIdx;
    dst.name         = bname;
    dst.transform    = toAssetMat4(localGothic);
    }

  // Validate acyclicity immediately via buildBindPoseCache.
  (void)buildBindPoseCache(lib.hierarchy);
  lib.profile = detectProfileForHierarchy(lib.hierarchy);

  if(doc.HasMember("role_overrides")) {
    if(!doc["role_overrides"].IsObject())
      reject("role_overrides must be an object");
    std::unordered_map<std::string, std::string> overrides;
    std::vector<std::string> names;
    names.reserve(numBones);
    for(const auto& n : lib.hierarchy.nodes)
      names.push_back(n.name);
    for(const auto& m : doc["role_overrides"].GetObject()) {
      if(!m.value.IsString())
        reject("role_overrides values must be strings");
      overrides.emplace(std::string(m.name.GetString(), m.name.GetStringLength()),
                        std::string(m.value.GetString(), m.value.GetStringLength()));
      }
    lib.profile.applyOverrides(overrides, names);
    }

  if(!doc.HasMember("clips") || !doc["clips"].IsArray() || doc["clips"].Empty())
    reject("missing clips array in " + path.string());

  std::unordered_set<std::string> seenClips;
  for(rapidjson::SizeType ci = 0; ci < doc["clips"].Size(); ++ci) {
    const auto& jc = doc["clips"][ci];
    if(!jc.IsObject() || !jc.HasMember("name") || !jc["name"].IsString())
      reject("clip missing name at index " + std::to_string(ci));
    const std::string clipName = toUpperAscii(std::string_view(jc["name"].GetString(), jc["name"].GetStringLength()));
    if(clipName.empty() || !seenClips.insert(clipName).second)
      reject("empty or duplicate clip name \"" + clipName + "\"");

    float fps = defaultFps;
    if(jc.HasMember("fps")) {
      if(!jc["fps"].IsNumber() || jc["fps"].GetDouble() <= 0.0 || jc["fps"].GetDouble() > 240.0)
        reject("invalid clip fps on \"" + clipName + "\"");
      fps = float(jc["fps"].GetDouble());
      }

    if(!jc.HasMember("tracks") || !jc["tracks"].IsArray() || jc["tracks"].Empty())
      reject("clip \"" + clipName + "\" has no tracks");

    struct JsonTrack {
      std::vector<float>                timesT;
      std::vector<std::array<float, 3>> pos;
      std::vector<float>                timesR;
      std::vector<std::array<float, 4>> rot;
      };
    std::unordered_map<size_t, JsonTrack> tracks;
    float duration = 0.f;

    for(rapidjson::SizeType ti = 0; ti < jc["tracks"].Size(); ++ti) {
      const auto& jt = jc["tracks"][ti];
      if(!jt.IsObject() || !jt.HasMember("bone") || !jt["bone"].IsString() ||
         !jt.HasMember("times") || !jt["times"].IsArray() || jt["times"].Empty())
        reject("invalid track in clip \"" + clipName + "\"");
      const std::string bname(jt["bone"].GetString(), jt["bone"].GetStringLength());
      auto bit = boneByName.find(bname);
      if(bit == boneByName.end())
        reject("unknown bone \"" + bname + "\" in clip \"" + clipName + "\"");

      const size_t kCount = jt["times"].Size();
      std::vector<float> times;
      times.reserve(kCount);
      for(rapidjson::SizeType k = 0; k < kCount; ++k) {
        if(!jt["times"][k].IsNumber())
          reject("non-numeric keyframe time in clip \"" + clipName + "\"");
        const float tv = float(jt["times"][k].GetDouble());
        if(!std::isfinite(tv) || tv < 0.f || tv > MaxClipDurationSec || (!times.empty() && tv < times.back()))
          reject("invalid or non-monotonic keyframe time in clip \"" + clipName + "\"");
        times.push_back(tv);
        }
      duration = std::max(duration, times.back());

      auto& dstTrack = tracks[bit->second];
      bool hasAnyChannel = false;
      if(jt.HasMember("translation")) {
        const auto& arr = jt["translation"];
        if(!arr.IsArray() || arr.Size() != kCount)
          reject("translation key count mismatch in clip \"" + clipName + "\"");
        dstTrack.timesT = times;
        dstTrack.pos.reserve(kCount);
        for(rapidjson::SizeType k = 0; k < kCount; ++k)
          dstTrack.pos.push_back(readJsonFloatArray<3>(arr[k], "track translation"));
        hasAnyChannel = true;
        }
      if(jt.HasMember("rotation")) {
        const auto& arr = jt["rotation"];
        if(!arr.IsArray() || arr.Size() != kCount)
          reject("rotation key count mismatch in clip \"" + clipName + "\"");
        dstTrack.timesR = times;
        dstTrack.rot.reserve(kCount);
        for(rapidjson::SizeType k = 0; k < kCount; ++k)
          dstTrack.rot.push_back(readJsonFloatArray<4>(arr[k], "track rotation"));
        hasAnyChannel = true;
        }
      if(!hasAnyChannel)
        reject("track for bone \"" + bname + "\" in clip \"" + clipName + "\" has neither translation nor rotation");
      }

    std::vector<uint32_t> animNodes;
    animNodes.reserve(tracks.size());
    for(const auto& [idx, _] : tracks)
      animNodes.push_back(uint32_t(idx));
    std::sort(animNodes.begin(), animNodes.end());

    const double rawFramesD = duration <= 1e-5f ? 1.0 : std::max(2.0, std::ceil(double(duration) * double(fps)) + 1.0);
    if(!std::isfinite(rawFramesD) || rawFramesD > double(MaxClipFrameCount))
      reject("frame count exceeds limit in clip \"" + clipName + "\"");
    const uint32_t frameCount = uint32_t(rawFramesD);

    auto hdr = defaultHeaderForClip(clipName, frameCount);
    if(jc.HasMember("layer")) {
      if(!jc["layer"].IsUint() || jc["layer"].GetUint() == 0)
        reject("invalid layer in clip \"" + clipName + "\"");
      hdr.layer = jc["layer"].GetUint();
      }
    if(jc.HasMember("blend_in")) {
      if(!jc["blend_in"].IsNumber() || jc["blend_in"].GetDouble() < 0.0)
        reject("invalid blend_in in clip \"" + clipName + "\"");
      hdr.blend_in = float(jc["blend_in"].GetDouble());
      }
    if(jc.HasMember("blend_out")) {
      if(!jc["blend_out"].IsNumber() || jc["blend_out"].GetDouble() < 0.0)
        reject("invalid blend_out in clip \"" + clipName + "\"");
      hdr.blend_out = float(jc["blend_out"].GetDouble());
      }
    if(jc.HasMember("loop") || jc.HasMember("move") || jc.HasMember("fly")) {
      const bool loop = jc.HasMember("loop") && jc["loop"].IsBool() && jc["loop"].GetBool();
      const bool move = jc.HasMember("move") && jc["move"].IsBool() && jc["move"].GetBool();
      const bool fly  = jc.HasMember("fly")  && jc["fly"].IsBool()  && jc["fly"].GetBool();
      hdr.flags = fly ? asset::AnimationFlags::FLY
                      : (move ? asset::AnimationFlags::MOVE
                              : (loop ? asset::AnimationFlags::IDLE : asset::AnimationFlags::NONE));
      if(!jc.HasMember("next"))
        hdr.next = loop ? clipName : (hdr.layer == 1u ? "S_RUN" : "");
      }
    if(jc.HasMember("next")) {
      if(!jc["next"].IsString())
        reject("invalid next in clip \"" + clipName + "\"");
      hdr.next = toUpperAscii(std::string_view(jc["next"].GetString(), jc["next"].GetStringLength()));
      }
    if(jc.HasMember("events")) {
      const auto& ev = jc["events"];
      if(!ev.IsObject())
        reject("events must be an object in clip \"" + clipName + "\"");
      auto addTag = [&](const char* key, asset::MdsEventType type) {
        if(!ev.HasMember(key))
          return;
        asset::MdsEventTag tag{};
        tag.type = type;
        readJsonIntList(ev[key], key, tag.frames);
        tag.frame = tag.frames.front();
        hdr.events.push_back(std::move(tag));
        };
      addTag("opt_frame",      asset::MdsEventType::OPTIMAL_FRAME);
      addTag("hit_end",        asset::MdsEventType::HIT_END);
      addTag("parry_frame",    asset::MdsEventType::PARRY_FRAME);
      addTag("combo_window",   asset::MdsEventType::COMBO_WINDOW);
      if(ev.HasMember("munition_place")) {
        asset::MdsEventTag tag{};
        tag.type = asset::MdsEventType::MUNITION_PLACE;
        tag.slot = "ZS_RIGHTHAND";
        readJsonIntList(ev["munition_place"], "munition_place", tag.frames);
        tag.frame = tag.frames.front();
        hdr.events.push_back(std::move(tag));
        }
      }

    asset::ModelAnimation man{};
    man.name         = clipName;
    man.layer        = hdr.layer;
    man.frame_count  = frameCount;
    man.node_count   = uint32_t(animNodes.size());
    man.fps          = fps;
    man.node_indices = animNodes;
    man.samples.resize(size_t(frameCount) * animNodes.size());

    for(uint32_t f = 0; f < frameCount; ++f) {
      const float time = frameCount <= 1u ? 0.f : std::min(duration, float(f) / fps);
      for(size_t n = 0; n < animNodes.size(); ++n) {
        const size_t boneIdx = animNodes[n];
        const auto& tr = tracks[boneIdx];
        const auto t = tr.pos.empty() ? bindT[boneIdx] : evalVec3Keys(tr.timesT, tr.pos, time);
        const auto q = tr.rot.empty() ? bindQ[boneIdx] : evalQuatKeys(tr.timesR, tr.rot, time);
        man.samples[size_t(f) * animNodes.size() + n] = gltfTrsToSample(t, q);
        }
      }

    const bool clipReplace = jc.HasMember("replace") && jc["replace"].IsBool() && jc["replace"].GetBool();
    lib.headers.push_back(std::move(hdr));
    lib.clips.push_back(std::move(man));
    lib.clipReplace.push_back(clipReplace);
    }

  return lib;
  }

GltfAnimationLibrary loadLibraryGlb(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if(!file)
    reject("cannot open " + path.string());
  const auto end = file.tellg();
  if(end <= 0)
    reject("empty GLB animation library: " + path.string());
  std::vector<uint8_t> bytes(static_cast<size_t>(end));
  file.seekg(0);
  if(!file.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())))
    reject("cannot read " + path.string());

  cgltf_options options = {};
  options.type = cgltf_file_type_glb;
  cgltf_data* parsed = nullptr;
  if(cgltf_parse(&options, bytes.data(), bytes.size(), &parsed) != cgltf_result_success || parsed == nullptr)
    reject("failed to parse GLB animation library: " + path.string());
  const std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(parsed, cgltf_free);

  if(data->file_type != cgltf_file_type_glb || data->asset.version == nullptr || std::strcmp(data->asset.version, "2.0") != 0)
    reject("expected glTF 2.0 GLB: " + path.string());
  if(data->buffers_count != 1 || data->buffers[0].uri != nullptr || data->bin == nullptr)
    reject("expected single embedded BIN buffer: " + path.string());
  if(data->buffers[0].size > data->bin_size || data->bin_size - data->buffers[0].size > 3)
    reject("BIN chunk length mismatch: " + path.string());
  if(data->scene == nullptr)
    reject("GLB animation library requires a default scene: " + path.string());
  if(data->animations_count == 0)
    reject("GLB animation library contains zero animations: " + path.string());

  data->buffers[0].data = const_cast<void*>(data->bin);
  if(cgltf_validate(data.get()) != cgltf_result_success)
    reject("cgltf_validate failed on " + path.string());

  // Collect all skeleton/animation nodes: skin joints (if present) + all animation targets + ancestors.
  std::unordered_set<const cgltf_node*> needed;
  if(data->skins_count > 0) {
    const auto& skin = data->skins[0];
    for(size_t j = 0; j < skin.joints_count; ++j) {
      const cgltf_node* cur = skin.joints[j];
      while(cur != nullptr && needed.insert(cur).second)
        cur = cur->parent;
      }
    }
  for(size_t a = 0; a < data->animations_count; ++a) {
    const auto& ganim = data->animations[a];
    for(size_t c = 0; c < ganim.channels_count; ++c) {
      const cgltf_node* cur = ganim.channels[c].target_node;
      while(cur != nullptr && needed.insert(cur).second)
        cur = cur->parent;
      }
    }
  // Also include non-mesh child bones under needed nodes so limb child directions (e.g. hand/foot/ball) exist.
  std::vector<const cgltf_node*> queue(needed.begin(), needed.end());
  while(!queue.empty()) {
    const cgltf_node* cur = queue.back();
    queue.pop_back();
    for(size_t c = 0; c < cur->children_count; ++c) {
      const cgltf_node* ch = cur->children[c];
      if(ch != nullptr && ch->mesh == nullptr && ch->skin == nullptr && needed.insert(ch).second)
        queue.push_back(ch);
      }
    }

  std::vector<const cgltf_node*> orderedNodes;
  std::unordered_map<const cgltf_node*, size_t> nodeToIndex;
  std::vector<bool> visited(data->nodes_count, false);
  auto visit = [&](auto&& self, const cgltf_node* node) -> void {
    const size_t rawIdx = size_t(node - data->nodes);
    if(visited[rawIdx])
      reject("scene node referenced more than once");
    visited[rawIdx] = true;
    if(needed.count(node) != 0) {
      nodeToIndex[node] = orderedNodes.size();
      orderedNodes.push_back(node);
      }
    for(size_t c = 0; c < node->children_count; ++c)
      self(self, node->children[c]);
    };
  for(size_t i = 0; i < data->scene->nodes_count; ++i)
    visit(visit, data->scene->nodes[i]);

  if(orderedNodes.empty())
    reject("GLB animation nodes are not attached to the default scene");
  if(orderedNodes.size() > Resources::MAX_NUM_SKELETAL_NODES)
    reject("GLB animation hierarchy exceeds MAX_NUM_SKELETAL_NODES");

  GltfAnimationLibrary lib;
  lib.hierarchy.nodes.resize(orderedNodes.size());
  std::vector<std::array<float, 3>> bindT(orderedNodes.size(), {0.f, 0.f, 0.f});
  std::vector<std::array<float, 4>> bindQ(orderedNodes.size(), {0.f, 0.f, 0.f, 1.f});

  for(size_t i = 0; i < orderedNodes.size(); ++i) {
    const cgltf_node* node = orderedNodes[i];
    if(node->has_matrix) {
      Mat4f m{};
      std::memcpy(m.data(), node->matrix, sizeof(m));
      bindT[i] = {m[12], m[13], m[14]};
      bindQ[i] = quatFromGltfMatrix(m);
      } else {
      if(node->has_translation)
        bindT[i] = {node->translation[0], node->translation[1], node->translation[2]};
      if(node->has_rotation)
        bindQ[i] = {node->rotation[0], node->rotation[1], node->rotation[2], node->rotation[3]};
      }
    Mat4f localGltf{};
    cgltf_node_transform_local(node, localGltf.data());
    const Mat4f localGothic = gltf_skin_internal::gltfMatrixToGothic(localGltf, ErrPrefix);

    int16_t parentIdx = -1;
    if(node->parent != nullptr) {
      auto pit = nodeToIndex.find(node->parent);
      if(pit != nodeToIndex.end())
        parentIdx = int16_t(pit->second);
      }

    auto& dst = lib.hierarchy.nodes[i];
    dst.parent_index = parentIdx;
    dst.name         = node->name != nullptr ? decodedString(node->name) : ("bone_" + std::to_string(i));
    dst.transform    = toAssetMat4(localGothic);
    }

  lib.profile = detectProfileForHierarchy(lib.hierarchy);

  std::unordered_set<std::string> usedNames;
  for(size_t a = 0; a < data->animations_count; ++a) {
    const auto& ganim = data->animations[a];
    struct NodeChannels {
      const cgltf_animation_sampler* translation = nullptr;
      const cgltf_animation_sampler* rotation    = nullptr;
      };
    std::unordered_map<size_t, NodeChannels> targeted;
    float duration = 0.f;

    for(size_t c = 0; c < ganim.channels_count; ++c) {
      const auto& ch = ganim.channels[c];
      if(ch.target_node == nullptr || ch.sampler == nullptr || ch.sampler->input == nullptr)
        continue;
      auto it = nodeToIndex.find(ch.target_node);
      if(it == nodeToIndex.end())
        continue;
      if(ch.target_path != cgltf_animation_path_type_translation &&
         ch.target_path != cgltf_animation_path_type_rotation)
        continue;
      auto& nc = targeted[it->second];
      if(ch.target_path == cgltf_animation_path_type_translation)
        nc.translation = ch.sampler;
      else
        nc.rotation = ch.sampler;
      const size_t cnt = ch.sampler->input->count;
      if(cnt > 0) {
        float prevT = 0.f;
        for(size_t ti = 0; ti < cnt; ++ti) {
          float curT = 0.f;
          if(!cgltf_accessor_read_float(ch.sampler->input, ti, &curT, 1) ||
             !std::isfinite(curT) || curT < 0.f || curT > MaxClipDurationSec ||
             (ti > 0 && curT < prevT))
            reject("invalid keyframe timestamp in GLB: " + path.string());
          prevT = curT;
          }
        duration = std::max(duration, prevT);
        }
      }
    if(targeted.empty())
      continue;

    std::vector<uint32_t> animNodes;
    animNodes.reserve(targeted.size());
    for(const auto& [idx, _] : targeted)
      animNodes.push_back(uint32_t(idx));
    std::sort(animNodes.begin(), animNodes.end());

    const float fps = DefaultBakeFps;
    const double rawFramesD = duration <= 1e-5f ? 1.0 : std::max(2.0, std::ceil(double(duration) * double(fps)) + 1.0);
    if(!std::isfinite(rawFramesD) || rawFramesD > double(MaxClipFrameCount))
      reject("frame count exceeds limit in GLB: " + path.string());
    const uint32_t frameCount = uint32_t(rawFramesD);

    std::string clipName = (ganim.name != nullptr && ganim.name[0] != '\0')
                               ? toUpperAscii(decodedString(ganim.name))
                               : ("ANIM_" + std::to_string(a));
    if(!usedNames.insert(clipName).second)
      clipName += "_" + std::to_string(a);

    auto hdr = defaultHeaderForClip(clipName, frameCount);
    asset::ModelAnimation man{};
    man.name         = clipName;
    man.layer        = hdr.layer;
    man.frame_count  = frameCount;
    man.node_count   = uint32_t(animNodes.size());
    man.fps          = fps;
    man.node_indices = animNodes;
    man.samples.resize(size_t(frameCount) * animNodes.size());

    for(uint32_t f = 0; f < frameCount; ++f) {
      const float time = frameCount <= 1u ? 0.f : std::min(duration, float(f) / fps);
      for(size_t n = 0; n < animNodes.size(); ++n) {
        const size_t boneIdx = animNodes[n];
        const auto& nc = targeted[boneIdx];
        const auto t = nc.translation != nullptr ? gltf_skin_internal::evalCgltfSampler<3>(*nc.translation, time, false, ErrPrefix) : bindT[boneIdx];
        const auto q = nc.rotation    != nullptr ? gltf_skin_internal::evalCgltfSampler<4>(*nc.rotation,    time, true,  ErrPrefix) : bindQ[boneIdx];
        man.samples[size_t(f) * animNodes.size() + n] = gltfTrsToSample(t, q);
        }
      }

    lib.headers.push_back(std::move(hdr));
    lib.clips.push_back(std::move(man));
    lib.clipReplace.push_back(false);
    }

  if(lib.clips.empty())
    reject("GLB animation library has no usable translation/rotation channels: " + path.string());
  return lib;
  }

GltfAnimationLibrary loadLibrary(const std::filesystem::path& path) {
  const std::string ext = toUpperAscii(path.extension().string());
  if(ext == ".JSON")
    return loadLibraryJson(path);
  if(ext == ".GLB")
    return loadLibraryGlb(path);
  reject("unsupported animation library extension \"" + ext + "\" (expected .json or .glb)");
  }

std::optional<asset::ModelAnimation> retargetClip(const GltfAnimationLibrary& src,
                                                  size_t clipIndex,
                                                  const asset::ModelHierarchy& dstHierarchy,
                                                  const SkeletonProfile& dstProfile) {
  if(clipIndex >= src.clips.size() || src.hierarchy.nodes.empty() || dstHierarchy.nodes.empty())
    return std::nullopt;
  const auto& srcClip = src.clips[clipIndex];
  if(srcClip.frame_count == 0 || srcClip.node_indices.empty())
    return std::nullopt;

  const size_t srcN = src.hierarchy.nodes.size();
  const size_t dstN = dstHierarchy.nodes.size();
  const auto srcBind = buildBindPoseCache(src.hierarchy);
  const auto dstBind = buildBindPoseCache(dstHierarchy);

  // Analytical 12 UE/MPFB twist bone table matching character-tool/src/character_tool/body/rig_parts.py TWISTS.
  struct TwistSpec {
    BoneRole twist;
    BoneRole parent;
    BoneRole of;
    BoneRole against;
    BoneRole axisChild;
    double   share;
    };
  static constexpr TwistSpec TwistSpecs[] = {
    {BoneRole::LeftUpperArmTwist01,  BoneRole::LeftUpperArm,  BoneRole::LeftUpperArm,  BoneRole::LeftClavicle,  BoneRole::LeftLowerArm,  -1.0},
    {BoneRole::LeftUpperArmTwist02,  BoneRole::LeftUpperArm,  BoneRole::LeftUpperArm,  BoneRole::LeftClavicle,  BoneRole::LeftLowerArm,  -0.5},
    {BoneRole::LeftLowerArmTwist02,  BoneRole::LeftLowerArm,  BoneRole::LeftHand,      BoneRole::LeftLowerArm,  BoneRole::LeftHand,       0.5},
    {BoneRole::LeftLowerArmTwist01,  BoneRole::LeftLowerArm,  BoneRole::LeftHand,      BoneRole::LeftLowerArm,  BoneRole::LeftHand,       1.0},
    {BoneRole::LeftThighTwist01,     BoneRole::LeftThigh,     BoneRole::LeftThigh,     BoneRole::Pelvis,        BoneRole::LeftCalf,      -1.0},
    {BoneRole::LeftThighTwist02,     BoneRole::LeftThigh,     BoneRole::LeftThigh,     BoneRole::Pelvis,        BoneRole::LeftCalf,      -0.5},
    {BoneRole::RightUpperArmTwist01, BoneRole::RightUpperArm, BoneRole::RightUpperArm, BoneRole::RightClavicle, BoneRole::RightLowerArm, -1.0},
    {BoneRole::RightUpperArmTwist02, BoneRole::RightUpperArm, BoneRole::RightUpperArm, BoneRole::RightClavicle, BoneRole::RightLowerArm, -0.5},
    {BoneRole::RightLowerArmTwist02, BoneRole::RightLowerArm, BoneRole::RightHand,     BoneRole::RightLowerArm, BoneRole::RightHand,      0.5},
    {BoneRole::RightLowerArmTwist01, BoneRole::RightLowerArm, BoneRole::RightHand,     BoneRole::RightLowerArm, BoneRole::RightHand,      1.0},
    {BoneRole::RightThighTwist01,    BoneRole::RightThigh,    BoneRole::RightThigh,    BoneRole::Pelvis,        BoneRole::RightCalf,     -1.0},
    {BoneRole::RightThighTwist02,    BoneRole::RightThigh,    BoneRole::RightThigh,    BoneRole::Pelvis,        BoneRole::RightCalf,     -0.5},
    };

  // Determine which source nodes are directly animated in srcClip (used by both fast-path twist check and full retarget).
  std::vector<int32_t> srcNodeSlot(srcN, -1);
  for(size_t k = 0; k < srcClip.node_indices.size(); ++k) {
    const uint32_t si = srcClip.node_indices[k];
    if(si < srcN)
      srcNodeSlot[si] = int32_t(k);
    }

  bool clipNeedsAnalyticalTwist = false;
  if(dstProfile.hasTwistBones()) {
    const size_t inv = SkeletonProfile::Invalid;
    auto srcRoleAnimated = [&](BoneRole role) {
      const size_t si = src.profile.find(role);
      return si != inv && si < srcN && srcNodeSlot[si] >= 0;
      };
    for(const auto& spec : TwistSpecs) {
      const size_t dBone      = dstProfile.find(spec.twist);
      const size_t dParent    = dstProfile.find(spec.parent);
      const size_t dOf        = dstProfile.find(spec.of);
      const size_t dAgainst   = dstProfile.find(spec.against);
      const size_t dAxisChild = dstProfile.find(spec.axisChild);
      if(dBone == inv || dParent == inv || dOf == inv || dAgainst == inv || dAxisChild == inv)
        continue;
      if(srcRoleAnimated(spec.twist))
        continue;
      if(srcRoleAnimated(spec.of) || srcRoleAnimated(spec.against) || srcRoleAnimated(spec.parent)) {
        clipNeedsAnalyticalTwist = true;
        break;
        }
      }
    }

  // Fast-path: if source and destination skeletons share exact/case-insensitive bone names,
  // parent names, and bind-pose transforms (< 1e-3), remap tracks directly without role loss
  // (preserving custom attachment bones and exact translations). If destination has twist bones
  // whose driving limb is animated in srcClip without an explicit twist track, append only the
  // missing analytical twist tracks on top of the direct-mapped tracks.
  {
    std::unordered_map<std::string, size_t> dstByUpper;
    dstByUpper.reserve(dstN);
    for(size_t d = 0; d < dstN; ++d)
      dstByUpper.try_emplace(toUpperAscii(dstHierarchy.nodes[d].name), d);

    auto sameVec = [](const Vec3d& a, const Vec3d& b) {
      return std::fabs(a.x - b.x) < 1e-2 && std::fabs(a.y - b.y) < 1e-2 && std::fabs(a.z - b.z) < 1e-2;
      };
    auto sameRot = [](const Mat3d& a, const Mat3d& b) {
      for(int c = 0; c < 3; ++c)
        for(int r = 0; r < 3; ++r)
          if(std::fabs(a.m[c][r] - b.m[c][r]) > 1e-3)
            return false;
      return true;
      };

    std::vector<std::pair<uint32_t, size_t>> directMap;
    directMap.reserve(srcClip.node_indices.size());
    bool directOk = true;
    auto checkChainMatches = [&](size_t si, size_t di) -> bool {
      size_t curS = si, curD = di;
      for(size_t depth = 0; depth <= srcN; ++depth) {
        if(toUpperAscii(src.hierarchy.nodes[curS].name) != toUpperAscii(dstHierarchy.nodes[curD].name) ||
           !sameVec(srcBind.localT[curS], dstBind.localT[curD]) ||
           !sameRot(srcBind.localR[curS], dstBind.localR[curD]))
          return false;
        const int16_t sp = src.hierarchy.nodes[curS].parent_index;
        const int16_t dp = dstHierarchy.nodes[curD].parent_index;
        if(sp < 0 && dp < 0)
          return true;
        if(sp < 0 || dp < 0 || size_t(sp) >= srcN || size_t(dp) >= dstN)
          return false;
        curS = size_t(sp);
        curD = size_t(dp);
        }
      return false;
      };
    for(size_t k = 0; k < srcClip.node_indices.size(); ++k) {
      const uint32_t si = srcClip.node_indices[k];
      if(si >= srcN) {
        directOk = false;
        break;
        }
      const auto it = dstByUpper.find(toUpperAscii(src.hierarchy.nodes[si].name));
      if(it == dstByUpper.end()) {
        directOk = false;
        break;
        }
      const size_t di = it->second;
      if(!checkChainMatches(si, di)) {
        directOk = false;
        break;
        }
      directMap.emplace_back(uint32_t(di), k);
      }

    if(directOk && !directMap.empty()) {
      std::sort(directMap.begin(), directMap.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
        });
      bool uniqueDst = true;
      for(size_t m = 1; m < directMap.size(); ++m)
        if(directMap[m].first == directMap[m - 1].first) {
          uniqueDst = false;
          break;
          }
      if(uniqueDst) {
        std::vector<int32_t> fastDstSlot(dstN, -1);
        std::vector<uint32_t> fastOutNodes;
        fastOutNodes.reserve(directMap.size() + 12);
        for(size_t m = 0; m < directMap.size(); ++m) {
          fastDstSlot[directMap[m].first] = int32_t(fastOutNodes.size());
          fastOutNodes.push_back(directMap[m].first);
          }

        struct FastTwist {
          size_t bone    = 0;
          size_t of      = 0;
          size_t against = 0;
          double share   = 0.0;
          Mat3d  bindRel;
          Vec3d  axisAgainst;
          Vec3d  axisParent;
          };
        std::vector<FastTwist> fastTwists;
        if(clipNeedsAnalyticalTwist) {
          const size_t inv = SkeletonProfile::Invalid;
          for(const auto& spec : TwistSpecs) {
            const size_t dBone      = dstProfile.find(spec.twist);
            const size_t dParent    = dstProfile.find(spec.parent);
            const size_t dOf        = dstProfile.find(spec.of);
            const size_t dAgainst   = dstProfile.find(spec.against);
            const size_t dAxisChild = dstProfile.find(spec.axisChild);
            if(dBone == inv || dParent == inv || dOf == inv || dAgainst == inv || dAxisChild == inv)
              continue;
            if(fastDstSlot[dBone] >= 0)
              continue;
            if(fastDstSlot[dOf] < 0 && fastDstSlot[dAgainst] < 0 && fastDstSlot[dParent] < 0)
              continue;
            const int16_t actualParent = dstHierarchy.nodes[dBone].parent_index;
            if(actualParent < 0 || size_t(actualParent) >= dstN)
              continue;
            const size_t dActualParent = size_t(actualParent);
            const Vec3d rawAxis = dstBind.worldP[dAxisChild] - dstBind.worldP[dParent];
            const double axisLen = length(rawAxis);
            if(axisLen < 1e-6)
              continue;
            const Vec3d axisWorld    = rawAxis * (1.0 / axisLen);
            const Vec3d axAgainstRaw = mat3MulVec(mat3Transpose(dstBind.worldR[dAgainst]), axisWorld);
            const Vec3d axParentRaw  = mat3MulVec(mat3Transpose(dstBind.worldR[dActualParent]), axisWorld);
            const double axAgainstLen = length(axAgainstRaw);
            const double axParentLen  = length(axParentRaw);
            if(axAgainstLen < 1e-6 || axParentLen < 1e-6)
              continue;
            FastTwist ft{};
            ft.bone        = dBone;
            ft.of          = dOf;
            ft.against     = dAgainst;
            ft.share       = spec.share;
            ft.bindRel     = mat3Mul(mat3Transpose(dstBind.worldR[dAgainst]), dstBind.worldR[dOf]);
            ft.axisAgainst = axAgainstRaw * (1.0 / axAgainstLen);
            ft.axisParent  = axParentRaw  * (1.0 / axParentLen);
            fastTwists.push_back(ft);
            fastDstSlot[dBone] = int32_t(fastOutNodes.size());
            fastOutNodes.push_back(uint32_t(dBone));
            }
          }

        asset::ModelAnimation out{};
        out.name         = srcClip.name;
        out.layer        = srcClip.layer;
        out.frame_count  = srcClip.frame_count;
        out.node_count   = uint32_t(fastOutNodes.size());
        out.fps          = srcClip.fps;
        out.node_indices = fastOutNodes;
        out.samples.resize(size_t(out.frame_count) * fastOutNodes.size());
        const size_t srcNodeCount = srcClip.node_indices.size();

        std::vector<Mat3d> fastLocalR;
        std::vector<Mat3d> fastWorldR;
        if(!fastTwists.empty()) {
          fastLocalR.resize(dstN);
          fastWorldR.resize(dstN);
          }

        for(uint32_t f = 0; f < out.frame_count; ++f) {
          const size_t srcBase = size_t(f) * srcNodeCount;
          const size_t dstBase = size_t(f) * fastOutNodes.size();
          if(!fastTwists.empty())
            fastLocalR = dstBind.localR;
          for(size_t m = 0; m < directMap.size(); ++m) {
            const size_t srcK = directMap[m].second;
            if(srcBase + srcK < srcClip.samples.size()) {
              const auto& smp = srcClip.samples[srcBase + srcK];
              out.samples[dstBase + m] = smp;
              if(!fastTwists.empty())
                fastLocalR[directMap[m].first] = sampleQuatToMat3(smp.rotation);
              }
            }
          if(!fastTwists.empty()) {
            for(size_t di : dstBind.topoOrder) {
              const int16_t p = dstHierarchy.nodes[di].parent_index;
              fastWorldR[di] = (p >= 0 && size_t(p) < dstN)
                ? mat3Mul(fastWorldR[size_t(p)], fastLocalR[di])
                : fastLocalR[di];
              }
            for(const auto& tw : fastTwists) {
              const Mat3d rel = mat3Mul(mat3Mul(mat3Transpose(fastWorldR[tw.against]), fastWorldR[tw.of]),
                                        mat3Transpose(tw.bindRel));
              const Quatd q = mat3ToStandardQuat(rel);
              const double along = q.x * tw.axisAgainst.x + q.y * tw.axisAgainst.y + q.z * tw.axisAgainst.z;
              const double twistAngle = 2.0 * std::atan2(along, q.w);
              const Mat3d localR = mat3Mul(axisAngleMat3(tw.axisParent, tw.share * twistAngle), dstBind.localR[tw.bone]);
              out.samples[dstBase + size_t(fastDstSlot[tw.bone])] = gothicTrToSample(dstBind.localT[tw.bone], localR);
              }
            }
          }
        return out;
        }
      }
  }

  // Ordered role list: Pelvis before Root (when Root==Pelvis on rootless rigs), Chest before Spine1
  // (so 2-spine <-> 3-spine rigs map chest-to-chest without double bending), and detailed 30 UE/MPFB
  // finger phalanges before LeftFinger/RightFinger so 65->65 maps 1:1 while 65<->BIP01 falls back cleanly.
  static constexpr BoneRole HumanoidRoles[] = {
    BoneRole::Pelvis, BoneRole::Root,
    BoneRole::Spine, BoneRole::Chest, BoneRole::Spine1, BoneRole::UpperChest,
    BoneRole::Neck, BoneRole::Head, BoneRole::Jaw, BoneRole::LeftEye, BoneRole::RightEye,
    BoneRole::LeftClavicle, BoneRole::LeftUpperArm, BoneRole::LeftLowerArm, BoneRole::LeftHand,
    BoneRole::LeftThumb01,  BoneRole::LeftThumb02,  BoneRole::LeftThumb03,
    BoneRole::LeftIndex01,  BoneRole::LeftIndex02,  BoneRole::LeftIndex03,
    BoneRole::LeftMiddle01, BoneRole::LeftMiddle02, BoneRole::LeftMiddle03,
    BoneRole::LeftRing01,   BoneRole::LeftRing02,   BoneRole::LeftRing03,
    BoneRole::LeftPinky01,  BoneRole::LeftPinky02,  BoneRole::LeftPinky03,
    BoneRole::LeftFinger,
    BoneRole::RightClavicle, BoneRole::RightUpperArm, BoneRole::RightLowerArm, BoneRole::RightHand,
    BoneRole::RightThumb01,  BoneRole::RightThumb02,  BoneRole::RightThumb03,
    BoneRole::RightIndex01,  BoneRole::RightIndex02,  BoneRole::RightIndex03,
    BoneRole::RightMiddle01, BoneRole::RightMiddle02, BoneRole::RightMiddle03,
    BoneRole::RightRing01,   BoneRole::RightRing02,   BoneRole::RightRing03,
    BoneRole::RightPinky01,  BoneRole::RightPinky02,  BoneRole::RightPinky03,
    BoneRole::RightFinger,
    BoneRole::LeftThigh, BoneRole::LeftCalf, BoneRole::LeftFoot, BoneRole::LeftToe,
    BoneRole::RightThigh, BoneRole::RightCalf, BoneRole::RightFoot, BoneRole::RightToe,
    BoneRole::LeftUpperArmTwist01,  BoneRole::LeftUpperArmTwist02,
    BoneRole::LeftLowerArmTwist01,  BoneRole::LeftLowerArmTwist02,
    BoneRole::LeftThighTwist01,     BoneRole::LeftThighTwist02,
    BoneRole::RightUpperArmTwist01, BoneRole::RightUpperArmTwist02,
    BoneRole::RightLowerArmTwist01, BoneRole::RightLowerArmTwist02,
    BoneRole::RightThighTwist01,    BoneRole::RightThighTwist02,
    BoneRole::Tail,
    };
  static constexpr BoneRole QuadrupedExtraRoles[] = {
    BoneRole::FrontLeftUpper, BoneRole::FrontLeftLower, BoneRole::FrontLeftPaw, BoneRole::FrontLeftToe,
    BoneRole::FrontRightUpper, BoneRole::FrontRightLower, BoneRole::FrontRightPaw, BoneRole::FrontRightToe,
    };

  const size_t Invalid = SkeletonProfile::Invalid;
  std::vector<size_t> dstToSrc(dstN, Invalid);
  std::vector<BoneRole> dstRole(dstN, BoneRole::Count);
  std::vector<bool> srcUsed(srcN, false);

  auto tryMapRole = [&](BoneRole role) {
    const size_t sIdx = src.profile.find(role);
    const size_t dIdx = dstProfile.find(role);
    if(sIdx == Invalid || dIdx == Invalid || sIdx >= srcN || dIdx >= dstN)
      return;
    if(dstToSrc[dIdx] != Invalid || srcUsed[sIdx])
      return;
    dstToSrc[dIdx] = sIdx;
    dstRole[dIdx]  = role;
    srcUsed[sIdx]  = true;
    };

  for(BoneRole r : HumanoidRoles)
    tryMapRole(r);
  if(!src.profile.isHumanoid() && !dstProfile.isHumanoid()) {
    for(BoneRole r : QuadrupedExtraRoles)
      tryMapRole(r);
    }

  // Fallback for non-humanoid / custom-bone skeletons: map matching bone names when no roles matched.
  bool anyRoleMapped = false;
  for(size_t d = 0; d < dstN; ++d) {
    if(dstToSrc[d] != Invalid) {
      anyRoleMapped = true;
      break;
      }
    }
  if(!anyRoleMapped) {
    std::unordered_map<std::string, size_t> srcByUpper;
    srcByUpper.reserve(srcN);
    for(size_t s = 0; s < srcN; ++s)
      srcByUpper.try_emplace(toUpperAscii(src.hierarchy.nodes[s].name), s);
    for(size_t d = 0; d < dstN; ++d) {
      const auto it = srcByUpper.find(toUpperAscii(dstHierarchy.nodes[d].name));
      if(it != srcByUpper.end() && !srcUsed[it->second]) {
        dstToSrc[d] = it->second;
        srcUsed[it->second] = true;
        }
      }
    }

  const size_t srcRoot   = src.profile.find(BoneRole::Root);
  const size_t srcPelvis = src.profile.find(BoneRole::Pelvis);
  const size_t dstRoot   = dstProfile.find(BoneRole::Root);
  const size_t dstPelvis = dstProfile.find(BoneRole::Pelvis);

  // Special case: rootless source (e.g. Mixamo Hips where srcRoot==srcPelvis) -> UE/MPFB target (dstRoot != dstPelvis).
  const bool splitRootFromPelvis =
      (srcRoot != Invalid && srcRoot == srcPelvis) &&
      (dstRoot != Invalid && dstPelvis != Invalid && dstRoot != dstPelvis);

  // Compute pelvis height proportion ratio s_leg = dstPelvisY / srcPelvisY.
  double legScale = 1.0;
  if(srcPelvis != Invalid && dstPelvis != Invalid && srcPelvis < srcN && dstPelvis < dstN) {
    const double srcBaseY = (srcRoot != Invalid && srcRoot < srcN && srcRoot != srcPelvis) ? srcBind.worldP[srcRoot].y : 0.0;
    const double dstBaseY = (dstRoot != Invalid && dstRoot < dstN && dstRoot != dstPelvis) ? dstBind.worldP[dstRoot].y : 0.0;
    const double srcH = srcBind.worldP[srcPelvis].y - srcBaseY;
    const double dstH = dstBind.worldP[dstPelvis].y - dstBaseY;
    if(srcH > 5.0 && dstH > 5.0)
      legScale = std::clamp(dstH / srcH, 0.4, 2.5);
    }

  // Compute limb rest-pose alignment A[dIdx] (T-pose <-> A-pose).
  std::vector<Mat3d> alignR(dstN, mat3Identity());
  struct LimbPair { BoneRole parent; BoneRole child; };
  static constexpr LimbPair LimbPairs[] = {
    {BoneRole::LeftUpperArm,  BoneRole::LeftLowerArm},
    {BoneRole::LeftLowerArm,  BoneRole::LeftHand},
    {BoneRole::RightUpperArm, BoneRole::RightLowerArm},
    {BoneRole::RightLowerArm, BoneRole::RightHand},
    {BoneRole::LeftThigh,     BoneRole::LeftCalf},
    {BoneRole::LeftCalf,      BoneRole::LeftFoot},
    {BoneRole::RightThigh,    BoneRole::RightCalf},
    {BoneRole::RightCalf,     BoneRole::RightFoot},
    };
  for(const auto& lp : LimbPairs) {
    const size_t dPar = dstProfile.find(lp.parent);
    const size_t dCh  = dstProfile.find(lp.child);
    const size_t sPar = src.profile.find(lp.parent);
    const size_t sCh  = src.profile.find(lp.child);
    if(dPar == Invalid || dCh == Invalid || sPar == Invalid || sCh == Invalid)
      continue;
    if(dstToSrc[dPar] != sPar)
      continue;
    const Vec3d dVec = dstBind.worldP[dCh] - dstBind.worldP[dPar];
    const Vec3d sVec = srcBind.worldP[sCh] - srcBind.worldP[sPar];
    const double dLen = length(dVec);
    const double sLen = length(sVec);
    if(dLen > 1.0 && sLen > 1.0)
      alignR[dPar] = shortestArcMat3(dVec * (1.0 / dLen), sVec * (1.0 / sLen));
    }
  // Hands and feet inherit forearm/calf alignment so wrists/ankles do not twist across T-pose <-> A-pose.
  auto inheritAlign = [&](BoneRole parentRole, BoneRole childRole) {
    const size_t dPar = dstProfile.find(parentRole);
    const size_t dCh  = dstProfile.find(childRole);
    if(dPar != Invalid && dCh != Invalid && dstToSrc[dCh] != Invalid)
      alignR[dCh] = alignR[dPar];
    };
  inheritAlign(BoneRole::LeftLowerArm,  BoneRole::LeftHand);
  inheritAlign(BoneRole::RightLowerArm, BoneRole::RightHand);
  inheritAlign(BoneRole::LeftCalf,      BoneRole::LeftFoot);
  inheritAlign(BoneRole::RightCalf,     BoneRole::RightFoot);
  // Finger phalanges inherit hand alignment so T-pose <-> A-pose rest differences do not twist curled fingers.
  static constexpr BoneRole LeftFingerRoles[] = {
    BoneRole::LeftFinger,
    BoneRole::LeftThumb01,  BoneRole::LeftThumb02,  BoneRole::LeftThumb03,
    BoneRole::LeftIndex01,  BoneRole::LeftIndex02,  BoneRole::LeftIndex03,
    BoneRole::LeftMiddle01, BoneRole::LeftMiddle02, BoneRole::LeftMiddle03,
    BoneRole::LeftRing01,   BoneRole::LeftRing02,   BoneRole::LeftRing03,
    BoneRole::LeftPinky01,  BoneRole::LeftPinky02,  BoneRole::LeftPinky03,
    };
  static constexpr BoneRole RightFingerRoles[] = {
    BoneRole::RightFinger,
    BoneRole::RightThumb01,  BoneRole::RightThumb02,  BoneRole::RightThumb03,
    BoneRole::RightIndex01,  BoneRole::RightIndex02,  BoneRole::RightIndex03,
    BoneRole::RightMiddle01, BoneRole::RightMiddle02, BoneRole::RightMiddle03,
    BoneRole::RightRing01,   BoneRole::RightRing02,   BoneRole::RightRing03,
    BoneRole::RightPinky01,  BoneRole::RightPinky02,  BoneRole::RightPinky03,
    };
  for(BoneRole r : LeftFingerRoles)
    inheritAlign(BoneRole::LeftHand, r);
  for(BoneRole r : RightFingerRoles)
    inheritAlign(BoneRole::RightHand, r);
  // Explicitly mapped twist bones inherit their driving limb's rest-pose alignment so T-pose <-> A-pose
  // differences do not inject an inverse rest rotation into authored twist tracks.
  inheritAlign(BoneRole::LeftUpperArm,  BoneRole::LeftUpperArmTwist01);
  inheritAlign(BoneRole::LeftUpperArm,  BoneRole::LeftUpperArmTwist02);
  inheritAlign(BoneRole::LeftLowerArm,  BoneRole::LeftLowerArmTwist01);
  inheritAlign(BoneRole::LeftLowerArm,  BoneRole::LeftLowerArmTwist02);
  inheritAlign(BoneRole::LeftThigh,     BoneRole::LeftThighTwist01);
  inheritAlign(BoneRole::LeftThigh,     BoneRole::LeftThighTwist02);
  inheritAlign(BoneRole::RightUpperArm, BoneRole::RightUpperArmTwist01);
  inheritAlign(BoneRole::RightUpperArm, BoneRole::RightUpperArmTwist02);
  inheritAlign(BoneRole::RightLowerArm, BoneRole::RightLowerArmTwist01);
  inheritAlign(BoneRole::RightLowerArm, BoneRole::RightLowerArmTwist02);
  inheritAlign(BoneRole::RightThigh,    BoneRole::RightThighTwist01);
  inheritAlign(BoneRole::RightThigh,    BoneRole::RightThighTwist02);

  // Determine which target nodes should be emitted into the retargeted clip.
  // For layer > 1 (upper-body gestures), only emit mapped nodes that are driven by animated source bones
  // (or absorb an animated unmapped source intermediate ancestor) so lower-body stance is untouched.
  auto hasAnimatedUnmappedSourceAncestor = [&](size_t dIdx) -> bool {
    const size_t sIdx = dstToSrc[dIdx];
    if(sIdx == Invalid)
      return false;
    // Find nearest mapped target ancestor's source node.
    size_t stopSrc = Invalid;
    int16_t dp = dstHierarchy.nodes[dIdx].parent_index;
    while(dp >= 0 && size_t(dp) < dstN) {
      if(dstToSrc[size_t(dp)] != Invalid) {
        stopSrc = dstToSrc[size_t(dp)];
        break;
        }
      dp = dstHierarchy.nodes[size_t(dp)].parent_index;
      }
    int16_t sp = src.hierarchy.nodes[sIdx].parent_index;
    while(sp >= 0 && size_t(sp) < srcN && size_t(sp) != stopSrc) {
      if(srcNodeSlot[size_t(sp)] >= 0)
        return true;
      sp = src.hierarchy.nodes[size_t(sp)].parent_index;
      }
    return false;
    };

  std::vector<uint32_t> outNodes;
  std::vector<int32_t> dstOutSlot(dstN, -1);
  for(size_t d = 0; d < dstN; ++d) {
    bool emit = false;
    if(splitRootFromPelvis && d == dstRoot && srcPelvis < srcN && srcNodeSlot[srcPelvis] >= 0) {
      emit = true;
      } else if(dstToSrc[d] != Invalid) {
      const size_t s = dstToSrc[d];
      if(srcNodeSlot[s] >= 0 || hasAnimatedUnmappedSourceAncestor(d))
        emit = true;
      else if(srcClip.layer == 1u && !mat3IsNearIdentity(alignR[d]))
        emit = true;
      }
    if(emit) {
      dstOutSlot[d] = int32_t(outNodes.size());
      outNodes.push_back(uint32_t(d));
      }
    }

  // Analytical 12 UE/MPFB twist bones matching character-tool/src/character_tool/body/rig_parts.py TWISTS
  // and RenderRig::solveTwist(). Applied only when the target twist bone is not directly animated by the source clip.
  struct ActiveTwist {
    size_t bone = Invalid;
    size_t parent = Invalid;
    size_t of = Invalid;
    size_t against = Invalid;
    double share = 0.0;
    Mat3d  bindRel{};
    Vec3d  axisAgainst{};
    Vec3d  axisParent{};
    };
  std::vector<ActiveTwist> activeTwists;
  if(dstProfile.hasTwistBones()) {
    for(const auto& spec : TwistSpecs) {
      const size_t dBone      = dstProfile.find(spec.twist);
      const size_t dParent    = dstProfile.find(spec.parent);
      const size_t dOf        = dstProfile.find(spec.of);
      const size_t dAgainst   = dstProfile.find(spec.against);
      const size_t dAxisChild = dstProfile.find(spec.axisChild);
      if(dBone == Invalid || dParent == Invalid || dOf == Invalid || dAgainst == Invalid || dAxisChild == Invalid)
        continue;
      if(dBone >= dstN || dParent >= dstN || dOf >= dstN || dAgainst >= dstN || dAxisChild >= dstN)
        continue;
      // Preserve explicit twist tracks when the source clip directly animates this twist bone.
      if(dstToSrc[dBone] != Invalid && srcNodeSlot[dstToSrc[dBone]] >= 0)
        continue;
      // Only emit twist tracks when the driving limb bones are emitted on this clip (keeps layer > 1 upper-body isolated).
      if(dstOutSlot[dOf] < 0 && dstOutSlot[dAgainst] < 0 && dstOutSlot[dParent] < 0)
        continue;
      const int16_t actualParentIdx = dstHierarchy.nodes[dBone].parent_index;
      if(actualParentIdx < 0 || size_t(actualParentIdx) >= dstN)
        continue;
      const size_t dActualParent = size_t(actualParentIdx);
      const Vec3d rawAxis = dstBind.worldP[dAxisChild] - dstBind.worldP[dParent];
      const double axisLen = length(rawAxis);
      if(axisLen < 1e-6)
        continue;
      const Vec3d axisWorld = rawAxis * (1.0 / axisLen);
      const Vec3d axAgainstRaw = mat3MulVec(mat3Transpose(dstBind.worldR[dAgainst]),     axisWorld);
      const Vec3d axParentRaw  = mat3MulVec(mat3Transpose(dstBind.worldR[dActualParent]), axisWorld);
      const double axAgainstLen = length(axAgainstRaw);
      const double axParentLen  = length(axParentRaw);
      if(axAgainstLen < 1e-6 || axParentLen < 1e-6)
        continue;

      ActiveTwist at{};
      at.bone        = dBone;
      at.parent      = dParent;
      at.of          = dOf;
      at.against     = dAgainst;
      at.share       = spec.share;
      at.bindRel     = mat3Mul(mat3Transpose(dstBind.worldR[dAgainst]), dstBind.worldR[dOf]);
      at.axisAgainst = axAgainstRaw * (1.0 / axAgainstLen);
      at.axisParent  = axParentRaw  * (1.0 / axParentLen);
      activeTwists.push_back(at);

      if(dstOutSlot[dBone] < 0) {
        dstOutSlot[dBone] = int32_t(outNodes.size());
        outNodes.push_back(uint32_t(dBone));
        }
      }
    }

  if(outNodes.empty())
    return std::nullopt;

  asset::ModelAnimation out{};
  out.name         = srcClip.name;
  out.layer        = srcClip.layer;
  out.frame_count  = srcClip.frame_count;
  out.node_count   = uint32_t(outNodes.size());
  out.fps          = srcClip.fps;
  out.node_indices = outNodes;
  out.samples.resize(size_t(out.frame_count) * outNodes.size());

  std::vector<Mat3d> srcLocalR(srcN);
  std::vector<Vec3d> srcLocalT(srcN);
  std::vector<Mat3d> srcWorldR(srcN);
  std::vector<Vec3d> srcWorldP(srcN);
  std::vector<Mat3d> dstWorldR(dstN);
  std::vector<Vec3d> dstWorldP(dstN);

  const size_t srcNodeCount = srcClip.node_indices.size();

  for(uint32_t f = 0; f < srcClip.frame_count; ++f) {
    // 1. Assemble source frame local + world transforms.
    srcLocalR = srcBind.localR;
    srcLocalT = srcBind.localT;
    const size_t frameBase = size_t(f) * srcNodeCount;
    for(size_t k = 0; k < srcNodeCount; ++k) {
      const uint32_t si = srcClip.node_indices[k];
      if(si >= srcN || frameBase + k >= srcClip.samples.size())
        continue;
      const auto& smp = srcClip.samples[frameBase + k];
      srcLocalR[si] = sampleQuatToMat3(smp.rotation);
      srcLocalT[si] = {double(smp.position.x), double(smp.position.y), double(smp.position.z)};
      }
    for(size_t si : srcBind.topoOrder) {
      const int16_t p = src.hierarchy.nodes[si].parent_index;
      if(p >= 0 && size_t(p) < srcN) {
        srcWorldR[si] = mat3Mul(srcWorldR[size_t(p)], srcLocalR[si]);
        srcWorldP[si] = srcWorldP[size_t(p)] + mat3MulVec(srcWorldR[size_t(p)], srcLocalT[si]);
        } else {
        srcWorldR[si] = srcLocalR[si];
        srcWorldP[si] = srcLocalT[si];
        }
      }

    // 2. Compute retargeted target transforms in topological order.
    for(size_t di : dstBind.topoOrder) {
      const int16_t p = dstHierarchy.nodes[di].parent_index;
      const bool hasParent = (p >= 0 && size_t(p) < dstN);
      const Mat3d parentR = hasParent ? dstWorldR[size_t(p)] : mat3Identity();
      const Vec3d parentP = hasParent ? dstWorldP[size_t(p)] : Vec3d{};

      Mat3d localR = dstBind.localR[di];
      Vec3d localT = dstBind.localT[di];

      if(splitRootFromPelvis && di == dstRoot && srcPelvis < srcN) {
        const Vec3d dPelvis = (srcWorldP[srcPelvis] - srcBind.worldP[srcPelvis]) * legScale;
        const Vec3d desiredP = {dstBind.worldP[di].x + dPelvis.x, dstBind.worldP[di].y, dstBind.worldP[di].z + dPelvis.z};
        localT = hasParent ? mat3MulVec(mat3Transpose(parentR), desiredP - parentP) : desiredP;
        }
      else if(dstToSrc[di] != Invalid) {
        const size_t si = dstToSrc[di];
        const Mat3d deltaW = mat3Mul(srcWorldR[si], mat3Transpose(srcBind.worldR[si]));
        const Mat3d targetWorldR = mat3Mul(deltaW, mat3Mul(alignR[di], dstBind.worldR[di]));
        localR = mat3Mul(mat3Transpose(parentR), targetWorldR);

        if(di == dstRoot || di == dstPelvis) {
          const Vec3d deltaP   = (srcWorldP[si] - srcBind.worldP[si]) * legScale;
          const Vec3d desiredP = dstBind.worldP[di] + deltaP;
          localT = hasParent ? mat3MulVec(mat3Transpose(parentR), desiredP - parentP) : desiredP;
          }
        }

      dstWorldR[di] = mat3Mul(parentR, localR);
      dstWorldP[di] = parentP + mat3MulVec(parentR, localT);

      if(dstOutSlot[di] >= 0) {
        out.samples[size_t(f) * outNodes.size() + size_t(dstOutSlot[di])] = gothicTrToSample(localT, localR);
        }
      }

    // 3. Analytical twist pass for UE/MPFB twist bones not directly driven by the source clip.
    for(const auto& tw : activeTwists) {
      const Mat3d rel = mat3Mul(mat3Mul(mat3Transpose(dstWorldR[tw.against]), dstWorldR[tw.of]),
                                mat3Transpose(tw.bindRel));
      const Quatd q = mat3ToStandardQuat(rel);
      const double along = q.x * tw.axisAgainst.x + q.y * tw.axisAgainst.y + q.z * tw.axisAgainst.z;
      const double twistAngle = 2.0 * std::atan2(along, q.w);
      const Mat3d localR = mat3Mul(axisAngleMat3(tw.axisParent, tw.share * twistAngle), dstBind.localR[tw.bone]);
      const Vec3d localT = dstBind.localT[tw.bone];
      const int16_t p = dstHierarchy.nodes[tw.bone].parent_index;
      const bool hasParent = (p >= 0 && size_t(p) < dstN);
      const Mat3d parentR = hasParent ? dstWorldR[size_t(p)] : mat3Identity();
      const Vec3d parentP = hasParent ? dstWorldP[size_t(p)] : Vec3d{};
      dstWorldR[tw.bone] = mat3Mul(parentR, localR);
      dstWorldP[tw.bone] = parentP + mat3MulVec(parentR, localT);
      if(dstOutSlot[tw.bone] >= 0) {
        out.samples[size_t(f) * outNodes.size() + size_t(dstOutSlot[tw.bone])] = gothicTrToSample(localT, localR);
        }
      }
    }

  return out;
  }

size_t mergeLibrary(GltfSkinnedModel& targetModel,
                    const GltfAnimationLibrary& library,
                    bool replaceExisting) {
  if(!enabled() || library.clips.empty() || targetModel.hierarchy.nodes.empty())
    return 0;

  const auto dstProfile = detectProfileForHierarchy(targetModel.hierarchy);

  // If the target GLB had 0 embedded clips and only a synthesized 1-frame S_RUN placeholder,
  // allow the library's S_RUN (or IDLE) to replace it cleanly.
  bool replacedSynth = false;
  std::unordered_map<std::string, size_t> presentHeaderIdx;
  if(!targetModel.synthesizedIdleOnly) {
    for(size_t h = 0; h < targetModel.script.animations.size(); ++h)
      presentHeaderIdx.try_emplace(targetModel.script.animations[h].name, h);
    }

  size_t added = 0;
  for(size_t i = 0; i < library.clips.size() && i < library.headers.size(); ++i) {
    const auto& clipName = library.headers[i].name;
    const bool shouldReplace = replaceExisting || library.overrideClips ||
                               (i < library.clipReplace.size() && library.clipReplace[i]);
    const auto existingIt = presentHeaderIdx.find(clipName);
    if(existingIt != presentHeaderIdx.end() && !shouldReplace)
      continue;

    auto retargeted = retargetClip(library, i, targetModel.hierarchy, dstProfile);
    if(!retargeted.has_value())
      continue;

    if(existingIt != presentHeaderIdx.end()) {
      auto& dstHdr = targetModel.script.animations[existingIt->second];
      const uint32_t oldFrames = dstHdr.last_frame >= dstHdr.first_frame
                                     ? uint32_t(dstHdr.last_frame - dstHdr.first_frame + 1)
                                     : 1u;
      if(!library.headers[i].events.empty()) {
        std::vector<asset::MdsEventTag> overrideEvents = library.headers[i].events;
        const int32_t newLast = int32_t(retargeted->frame_count > 0 ? retargeted->frame_count - 1 : 0);
        for(auto& tag : overrideEvents) {
          tag.frame = std::clamp<int32_t>(tag.frame, 0, newLast);
          for(int32_t& f : tag.frames)
            f = std::clamp<int32_t>(f, 0, newLast);
          if(!tag.frames.empty())
            tag.frame = tag.frames.front();
          }
        dstHdr.events.clear();
        scaleMdsEventsForClip(dstHdr, oldFrames, retargeted->frame_count, retargeted->fps);
        dstHdr.events = std::move(overrideEvents);
        } else {
        scaleMdsEventsForClip(dstHdr, oldFrames, retargeted->frame_count, retargeted->fps);
        }
      retargeted->name  = dstHdr.name;
      retargeted->layer = dstHdr.layer;

      auto animIt = std::find_if(targetModel.animations.begin(), targetModel.animations.end(),
                                 [&](const asset::ModelAnimation& m) { return m.name == clipName; });
      if(animIt != targetModel.animations.end())
        *animIt = std::move(*retargeted);
      else
        targetModel.animations.push_back(std::move(*retargeted));
      ++added;
      continue;
      }

    if(targetModel.synthesizedIdleOnly && !replacedSynth && (clipName == "S_RUN" || clipName == "IDLE")) {
      if(!targetModel.script.animations.empty() && targetModel.script.animations.front().name == "S_RUN")
        targetModel.script.animations.erase(targetModel.script.animations.begin());
      if(!targetModel.animations.empty() && targetModel.animations.front().name == "S_RUN")
        targetModel.animations.erase(targetModel.animations.begin());
      targetModel.script.aliases.clear();
      targetModel.synthesizedIdleOnly = false;
      replacedSynth = true;
      }

    presentHeaderIdx[clipName] = targetModel.script.animations.size();
    targetModel.script.animations.push_back(library.headers[i]);
    targetModel.animations.push_back(std::move(*retargeted));
    ++added;
    }

  if(added > 0)
    addDefaultGltfAliases(targetModel.script);
  return added;
  }

} // namespace AnimRetarget
