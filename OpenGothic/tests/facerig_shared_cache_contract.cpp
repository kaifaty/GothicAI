#include "asset/modeltypes.h"
#include "gltfmesh.h"
#include "graphics/eyeshader.h"
#include "graphics/mesh/facerig.h"
#include "graphics/mesh/headskin.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/skeleton.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(std::is_copy_constructible_v<FaceRig> && std::is_copy_assignable_v<FaceRig>,
              "FaceRig must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<FaceRig> && std::is_nothrow_move_assignable_v<FaceRig>,
              "FaceRig must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<HeadSkin> && std::is_copy_assignable_v<HeadSkin>,
              "HeadSkin must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<HeadSkin> && std::is_nothrow_move_assignable_v<HeadSkin>,
              "HeadSkin must support nothrow move semantics");
static_assert(std::is_copy_constructible_v<GltfHeadMesh> && std::is_move_constructible_v<GltfHeadMesh>,
              "GltfHeadMesh must remain copyable and movable");
static_assert(std::is_copy_constructible_v<FaceProfile> && std::is_move_constructible_v<FaceProfile>,
              "FaceProfile must remain copyable and movable");

struct FaceRigSharedCacheContract final {
  static const void* preparedPtr(const FaceRig& r) noexcept { return r.prepared.get(); }
  static const void* preparedLidsPtr(const FaceRig& r) noexcept { return r.preparedLids.get(); }
  static const void* headSkinSharedPtr(const FaceRig& r) noexcept { return r.skin.shared.get(); }
  static const void* headSkinSharedPtr(const HeadSkin& s) noexcept { return s.shared.get(); }
  static void callMix(FaceRig& r, uint64_t now, std::vector<float>& out) { r.mix(now, out); }
  static size_t correctiveScratchCapacity(const FaceRig& r) noexcept { return r.correctiveScratch.capacity(); }
  static HeadSkin& skinMut(FaceRig& r) noexcept { return r.skin; }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_FACERIG_CACHE_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_FACERIG_CACHE_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_FACERIG_CACHE_HAS_ASAN 1
#endif
#if !defined(GOTHIC_FACERIG_CACHE_HAS_ASAN)
#  define GOTHIC_FACERIG_CACHE_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_FACERIG_CACHE_HAS_ASAN == 0);

#if !GOTHIC_FACERIG_CACHE_HAS_ASAN
struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedMalloc(std::size_t size) {
  void* p = trackedMallocNoThrow(size);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void* trackedAlignedMallocNoThrow(std::size_t size, std::align_val_t al) noexcept {
  if(size == 0)
    size = 1;
  const std::size_t align = std::max(static_cast<std::size_t>(al), sizeof(void*));
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += uint64_t(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* ptr) noexcept { std::free(ptr); }

void trackedAlignedFree(void* ptr) noexcept {
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  std::free(ptr);
#endif
  }

struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    outCount = g_allocTracker.count;
    outBytes = g_allocTracker.bytes;
    }

  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#else
struct ScopedAllocCounter final {
  uint64_t& outCount;
  uint64_t& outBytes;

  ScopedAllocCounter(uint64_t& countDst, uint64_t& bytesDst) noexcept
    : outCount(countDst), outBytes(bytesDst) {
    outCount = 0;
    outBytes = 0;
    }

  ~ScopedAllocCounter() noexcept = default;
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };
#endif

} // namespace

#if !GOTHIC_FACERIG_CACHE_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
  return trackedAlignedMallocNoThrow(size, al);
  }

void operator delete(void* ptr) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { trackedFree(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(ptr); }
#endif

namespace {

using namespace Tempest;

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

bool floatBitsEqual(float a, float b) noexcept {
  uint32_t ua = 0, ub = 0;
  std::memcpy(&ua, &a, sizeof(ua));
  std::memcpy(&ub, &b, sizeof(ub));
  return ua == ub;
  }

bool vec3BitsEqual(const Vec3& a, const Vec3& b) noexcept {
  return floatBitsEqual(a.x, b.x) && floatBitsEqual(a.y, b.y) && floatBitsEqual(a.z, b.z);
  }

bool vec4BitsEqual(const Vec4& a, const Vec4& b) noexcept {
  return floatBitsEqual(a.x, b.x) && floatBitsEqual(a.y, b.y) &&
         floatBitsEqual(a.z, b.z) && floatBitsEqual(a.w, b.w);
  }

bool vec4ArrayBitsEqual(const std::vector<Vec4>& a, const std::vector<Vec4>& b) noexcept {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i)
    if(!vec4BitsEqual(a[i], b[i]))
      return false;
  return true;
  }

bool vec3ArrayBitsEqual(const std::vector<Vec3>& a, const std::vector<Vec3>& b) noexcept {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i)
    if(!vec3BitsEqual(a[i], b[i]))
      return false;
  return true;
  }

bool floatArrayBitsEqual(const std::vector<float>& a, const std::vector<float>& b) noexcept {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i)
    if(!floatBitsEqual(a[i], b[i]))
      return false;
  return true;
  }

Matrix4x4 makeRotMat(Vec3 axis, float deg) {
  const auto r = IkMath::axisAngle(IkMath::normalize(axis), deg * float(M_PI) / 180.f);
  Matrix4x4  m = Matrix4x4::mkIdentity();
  for(int row = 0; row < 3; ++row)
    for(int col = 0; col < 3; ++col)
      m.set(col, row, r.m[row][col]);
  return m;
  }

Matrix4x4 makeTransMat(float x, float y, float z) {
  Matrix4x4 m = Matrix4x4::mkIdentity();
  m.set(3, 0, x);
  m.set(3, 1, y);
  m.set(3, 2, z);
  return m;
  }

Skeleton makeNeckSkeleton(size_t extraJoints = 0) {
  asset::ModelHierarchy hier;
  auto addNode = [&](std::string name, int16_t parent, float tx, float ty, float tz) {
    asset::ModelHierarchyNode n{};
    n.name         = std::move(name);
    n.parent_index = parent;
    n.transform[0] = {1, 0, 0, 0};
    n.transform[1] = {0, 1, 0, 0};
    n.transform[2] = {0, 0, 1, 0};
    n.transform[3] = {tx, ty, tz, 1};
    hier.nodes.push_back(std::move(n));
    };
  addNode("Neck1", -1, 0.f, 150.f, 0.f);
  addNode("Neck2",  0, 0.f,   6.f, 0.f);
  addNode("Head",   1, 0.f,   6.f, 0.f);
  for(size_t i = 0; i < extraJoints; ++i)
    addNode("Extra_" + std::to_string(i), 1, float(i) * 0.25f, 1.f, -0.5f);
  return Skeleton(hier, nullptr, "TEST_NECK");
  }

// Build a synthetic head with skinning, eyeballs, lid sheets (for lid_shade), correctives, squint, noise/OOB deltas,
// seam duplicate renderVertexIds, and UINT32_MAX meshlet padding.
GltfHeadMesh makeRichHead(float posOffset = 0.f, size_t extraJoints = 0) {
  constexpr float Deg = float(M_PI) / 180.f;
  GltfHeadMesh head;

  // Part 0 ("skin"): 4 facial vertices (0..3) + lid sheets around left & right eyeballs
  head.mesh.sub_meshes.emplace_back();
  auto& sub = head.mesh.sub_meshes.back();
  const auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
    asset::MeshTriangle t{};
    const uint32_t ids[3] = {a, b, c};
    for(uint32_t k = 0; k < 3; ++k) {
      t.wedges[k] = uint16_t(sub.wedges.size());
      asset::MeshWedge w{};
      w.index = uint16_t(ids[k]);
      sub.wedges.push_back(w);
      }
    sub.triangles.push_back(t);
    };
  const auto addVert = [&](float x, float y, float z, float nx, float ny, float nz) {
    head.mesh.positions.push_back({x + posOffset, y, z});
    head.mesh.normals.push_back({nx, ny, nz});
    };
  addVert( 5.f, -6.f, 4.f,  0.6f, 0.f, 0.8f);  // 0: neck seam (skinned)
  addVert( 0.f, -2.f, 8.f,  0.0f, 0.f, 1.0f);  // 1: jaw (morph + skinned)
  addVert( 0.f,  5.f, 9.f,  0.0f, 0.f, 1.0f);  // 2: rigid face (100% Head)
  addVert(-3.f,  3.f, 8.f,  0.0f, 0.f, 1.0f);  // 3: cheek/corrective target

  // Lid geometry for both eyes (matches lid_shade acceptance criteria)
  auto addLids = [&](float cy) {
    const float R = 1.3f;
    for(int band = 0; band < 2; ++band) {
      const float p0 = band == 0 ?  15.f * Deg : -15.f * Deg;
      const float p1 = band == 0 ?  45.f * Deg : -45.f * Deg;
      for(int k = 0; k < 12; ++k) {
        const float y0 = (-60.f + float(k) * 10.f) * Deg;
        const float y1 = (-60.f + float(k + 1) * 10.f) * Deg;
        const uint32_t base = uint32_t(head.mesh.positions.size());
        auto pt = [&](float yaw, float pitch) {
          const float cp = std::cos(pitch), sp = std::sin(pitch);
          const float cyw = std::cos(yaw), syw = std::sin(yaw);
          addVert(R * sp, cy + R * cp * syw, R * cp * cyw, sp, cp * syw, cp * cyw);
          };
        pt(y0, p0); pt(y1, p0); pt(y1, p1); pt(y0, p1);
        addTri(base, base + 1, base + 2);
        addTri(base, base + 2, base + 3);
        }
      }
    };
  addLids( 3.2f);
  addLids(-3.2f);
  const size_t skinCount = head.mesh.positions.size();
  head.parts.push_back({"skin", 0, skinCount});

  auto addBall = [&](const char* name, float cy) {
    const size_t first = head.mesh.positions.size();
    const float  r     = 1.2f;
    for(int t = 0; t <= 6; ++t) {
      const float th = float(t) * 30.f * Deg;
      const float st = std::sin(th), ct = std::cos(th);
      const int   segs = (t == 0 || t == 6) ? 1 : 12;
      for(int s = 0; s < segs; ++s) {
        const float ph = float(s) * 30.f * Deg;
        const float vx = st * std::sin(ph);
        const float vy = st * std::cos(ph);
        const float vz = ct;
        addVert(r * vx, cy + r * vy, r * vz, vx, vy, vz);
        }
      }
    head.parts.push_back({name, first, head.mesh.positions.size() - first});
    };
  addBall("eye_L",  3.2f);
  addBall("eye_R", -3.2f);

  const uint32_t totalVerts = uint32_t(head.mesh.positions.size());

  // Targets: include noise-only deltas, OOB vertex delta, empty target, squint targets, and corrective targets
  std::vector<GltfHeadMesh::Delta> blinkDeltas;
  for(uint32_t v = 4; v < uint32_t(skinCount); ++v)
    blinkDeltas.push_back({v, {-0.35f, 0.f, 0.f}, {0.f, 0.f, 0.02f}});

  head.targets.push_back({"jawOpen",  {{1, {0.f, -3.f, 1.f}, {0.f, -0.3f, 0.f}},
                                       {totalVerts + 5u, {1.f, 1.f, 1.f}, {0.f, 0.f, 0.f}}}}); // OOB filtered out
  head.targets.push_back({"mouthClose", {{1, {0.f, 1.2f, 0.f}, {0.f, 0.1f, 0.f}}}});
  head.targets.push_back({"browDown",   {{2, {0.f, -0.5f, 0.f}, {0.f, 0.f, 0.f}},
                                         {3, {1e-5f, 0.f, 0.f}, {5e-4f, 0.f, 0.f}}}}); // noise filtered out
  head.targets.push_back({"emptyTarget", {}}); // 0 deltas CSR boundary test
  head.targets.push_back({"eyeBlink",    std::move(blinkDeltas)});
  head.targets.push_back({"eyeSquintLeft",   {{3, {0.f, 0.4f, 0.2f}, {0.1f, 0.f, 0.f}}}});
  head.targets.push_back({"cheekSquintLeft", {{3, {0.f, 0.2f, -0.1f}, {0.f, 0.1f, 0.f}}}});
  head.targets.push_back({"mouthSmileLeft",  {{2, {0.5f, 0.3f, 0.f}, {0.05f, 0.f, 0.f}}}});
  head.targets.push_back({"corr_jawOpen_mouthClose", {{3, {0.f, 2.f, 0.5f}, {0.f, 0.2f, 0.f}}}});
  head.targets.push_back({"corr_smile_squint",       {{3, {1.5f, 0.f, 0.f}, {0.2f, 0.f, 0.f}}}});

  // renderVertexIds with seam duplicates (0, 1 repeated) and UINT32_MAX meshlet padding
  head.renderVertexIds.reserve(totalVerts + 4);
  head.renderVertexIds.push_back(UINT32_MAX);
  for(uint32_t i = 0; i < totalVerts; ++i)
    head.renderVertexIds.push_back(i);
  head.renderVertexIds.push_back(0);
  head.renderVertexIds.push_back(UINT32_MAX);
  head.renderVertexIds.push_back(1);

  // Skin weights
  head.skin.jointNames = {"Neck1", "Neck2", "Head"};
  for(size_t i = 0; i < extraJoints; ++i)
    head.skin.jointNames.push_back("Extra_" + std::to_string(i));
  head.skin.vertices.resize(totalVerts);
  head.skin.vertices[0] = {{1, 0, 2, 0}, {0.50f, 0.25f, 0.25f, 0.f}};
  head.skin.vertices[1] = {{2, 1, 0, 0}, {0.70f, 0.30f, 0.f,   0.f}};
  head.skin.vertices[2] = {{2, 0, 0, 0}, {1.00f, 0.f,   0.f,   0.f}}; // rigid 100% Head -> skipped
  if(extraJoints > 0)
    head.skin.vertices[3] = {{uint16_t(3 + extraJoints - 1), 2, 0, 0}, {0.40f, 0.60f, 0.f, 0.f}};
  for(size_t v = 4; v < totalVerts; ++v)
    head.skin.vertices[v] = {{2, 0, 0, 0}, {1.00f, 0.f, 0.f, 0.f}};

  return head;
  }

std::string makeRichProfileJson(bool withLidShade, bool withEyes = true) {
  std::string json = R"({
    "version": 1,
    "mouth": ["mouth", "jaw"],
    "anims": {
      "S_COMBO": {
        "layer": 1, "blend_in_ms": 0, "blend_out_ms": 0, "duration_ms": -1, "frame_ms": 100,
        "frames": [
          {"jawOpen": 0.8, "mouthClose": 0.5, "mouthSmileLeft": 0.8, "eyeSquintLeft": 0.6, "cheekSquintLeft": 0.4, "browDown": 0.7, "eyeBlink": 0.5},
          {"jawOpen": 0.4, "mouthClose": 0.6, "mouthSmileLeft": 0.9, "eyeSquintLeft": 0.5, "cheekSquintLeft": 0.2, "browDown": 0.3, "eyeBlink": 0.9}
        ]
      }
    },)";
  if(withEyes) {
    json += R"(
    "eyes": {
      "parts": {"left": "eye_L", "right": "eye_R"},
      "limits_deg": {"down": 25, "up": 20, "in": 30, "out": 30},
      "lids": {})";
    if(withLidShade) {
      json += R"(,
      "lid_shade": {"part": "skin", "upper_cm": 0.6, "lower_cm": 0.2, "upper_edge": 0.2, "lower_edge": 0.5})";
      }
    json += R"(
    },)";
    }
  json += R"(
    "correctives": [
      {"target": "corr_jawOpen_mouthClose", "drivers": ["jawOpen", "mouthClose"], "mode": "mul", "weight": 1.0},
      {"target": "corr_smile_squint", "drivers": ["mouthSmileLeft", "eyeSquintLeft"], "mode": "min", "weight": 1.5, "threshold": 0.2}
    ],
    "wrinkle_zones": [
      {"name": "forehead", "drivers": {"browDown": 0.9}},
      {"name": "eyes",     "drivers": {"eyeSquintLeft": 0.75}}
    ]
  })";
  return json;
  }

// ============================================================================
// Exact pre-change baseline reference oracle (nested vector<vector<Delta>>)
// ============================================================================
struct BaselineDeformResult final {
  std::vector<Vec3> basePos;
  std::vector<Vec3> pos;
  std::vector<Vec4> deform;
  };

BaselineDeformResult runBaselineMorphAndFilter(const GltfHeadMesh& head, const std::vector<float>& applied) {
  BaselineDeformResult out;
  const size_t count = head.mesh.positions.size();
  out.basePos.resize(count);
  std::vector<Vec3> baseNrm(count);
  for(size_t i = 0; i < count; ++i) {
    const auto& p = head.mesh.positions[i];
    out.basePos[i] = Vec3(p.x, p.y, p.z);
    Vec3 n;
    if(i < head.mesh.normals.size())
      n = Vec3(head.mesh.normals[i].x, head.mesh.normals[i].y, head.mesh.normals[i].z);
    const float l = n.quadLength();
    baseNrm[i] = l > 1e-12f ? n / std::sqrt(l) : n;
    }

  struct Delta final { uint32_t v; Vec3 p, n; };
  std::vector<std::vector<Delta>> deltas(head.targets.size());
  for(size_t t = 0; t < head.targets.size(); ++t) {
    for(const auto& d : head.targets[t].vertices) {
      if(d.vertex >= count)
        continue;
      if(std::max({std::abs(d.position.x), std::abs(d.position.y), std::abs(d.position.z)}) < FaceRig::StillCm &&
         std::max({std::abs(d.normal.x), std::abs(d.normal.y), std::abs(d.normal.z)}) < FaceRig::StillNormal)
        continue;
      deltas[t].push_back({d.vertex, Vec3(d.position.x, d.position.y, d.position.z),
                           Vec3(d.normal.x, d.normal.y, d.normal.z)});
      }
    }

  out.pos = out.basePos;
  std::vector<Vec3>    nrm = baseNrm;
  std::vector<uint8_t> mark(count, 0);
  for(size_t t = 0; t < applied.size() && t < deltas.size(); ++t) {
    const float w = applied[t];
    if(w <= 0.f)
      continue;
    for(const auto& d : deltas[t]) {
      mark[d.v] = 1;
      out.pos[d.v] += d.p * w;
      nrm[d.v]     += d.n * w;
      }
    }
  for(size_t v = 0; v < count; ++v) {
    if(mark[v] != 0) {
      const float l = nrm[v].quadLength();
      if(l > 1e-12f)
        nrm[v] = nrm[v] / std::sqrt(l);
      }
    }

  out.deform.assign(head.renderVertexIds.size() * 2, Vec4());
  for(size_t i = 0; i < head.renderVertexIds.size(); ++i) {
    const uint32_t id = head.renderVertexIds[i];
    if(id >= count)
      continue;
    out.deform[i * 2 + 0] = Vec4(out.pos[id].x, out.pos[id].y, out.pos[id].z, 1.f);
    out.deform[i * 2 + 1] = Vec4(nrm[id].x, nrm[id].y, nrm[id].z, 0.f);
    }
  return out;
  }

void testSharedPointersAndParity() {
  const auto head    = makeRichHead();
  const auto prof    = FaceProfile::parse(makeRichProfileJson(true), head);
  const auto profNoL = FaceProfile::parse(makeRichProfileJson(false), head);
  const auto skel    = makeNeckSkeleton();

  require(head.cachedBytes() == 0 && prof->cachedBytes() == 0,
          "fresh GltfHeadMesh and FaceProfile must start with 0 cached bytes");

  FaceRig r1, r2;
  r1.setup(&head, prof.get());
  r2.setup(&head, prof.get());

  require(FaceRigSharedCacheContract::preparedPtr(r1) != nullptr, "r1 must acquire PreparedHead");
  require(FaceRigSharedCacheContract::preparedPtr(r1) == FaceRigSharedCacheContract::preparedPtr(r2),
          "two FaceRigs on same GltfHeadMesh must share identical PreparedHead pointer");
  require(FaceRigSharedCacheContract::preparedLidsPtr(r1) != nullptr, "r1 must acquire PreparedLids");
  require(FaceRigSharedCacheContract::preparedLidsPtr(r1) == FaceRigSharedCacheContract::preparedLidsPtr(r2),
          "two FaceRigs on same FaceProfile must share identical PreparedLids pointer");
  require(FaceRigSharedCacheContract::headSkinSharedPtr(r1) != nullptr, "r1 must acquire HeadSkin SharedTable");
  require(FaceRigSharedCacheContract::headSkinSharedPtr(r1) == FaceRigSharedCacheContract::headSkinSharedPtr(r2),
          "two FaceRigs on same skinned GltfHeadMesh must share identical HeadSkin SharedTable pointer");
  require(head.cachedBytes() > 0 && prof->cachedBytes() > 0, "cachedBytes must report shared table memory");

  // Different FaceProfile on the SAME GltfHeadMesh must still share the exact same PreparedHead & HeadSkin table
  FaceRig rNoLid;
  rNoLid.setup(&head, profNoL.get());
  require(FaceRigSharedCacheContract::preparedPtr(rNoLid) == FaceRigSharedCacheContract::preparedPtr(r1),
          "different FaceProfile on same head must still share PreparedHead");
  require(FaceRigSharedCacheContract::preparedLidsPtr(rNoLid) == nullptr,
          "profile without lid_shade must not allocate PreparedLids");
  require(profNoL->cachedBytes() == 0, "profile without lid_shade must have 0 cached lid bytes");

  // OPENGOTHIC_EYE_SHADER=0 shares PreparedHead while leaving PreparedLids null and writing no lid shade
  setEyeShaderEnabled(false);
  FaceRig rOff;
  rOff.setup(&head, prof.get());
  setEyeShaderEnabled(true);
  require(FaceRigSharedCacheContract::preparedPtr(rOff) == FaceRigSharedCacheContract::preparedPtr(r1),
          "eye shader off must still share PreparedHead");
  require(FaceRigSharedCacheContract::preparedLidsPtr(rOff) == nullptr,
          "eye shader off must not bind PreparedLids");

  // Unprofiled skinned head shares PreparedHead and HeadSkin table upon updateSkinOnly()
  FaceRig rSkinOnly;
  rSkinOnly.setup(&head, nullptr);
  require(FaceRigSharedCacheContract::headSkinSharedPtr(rSkinOnly) == FaceRigSharedCacheContract::headSkinSharedPtr(r1),
          "unprofiled skinned head must share HeadSkin table");
  rSkinOnly.bindSkin(&skel, nullptr, 2);
  rSkinOnly.setSkinBodyUsesDqs(true);

  const Matrix4x4 mN1 = makeTransMat(0.f, 150.f, 0.f);
  const Matrix4x4 mN2 = mN1 * makeTransMat(0.f, 6.f, 0.f) * makeRotMat({0, 1, 0}, 22.f);
  const Matrix4x4 mHd = mN2 * makeTransMat(0.f, 6.f, 0.f) * makeRotMat({1, 0, 0}, 15.f);
  const Matrix4x4 pal[3] = {mN1, mN2, mHd};
  rSkinOnly.setSkinPose(mHd, pal, 3);
  require(rSkinOnly.update(10) == FaceRig::Result::Deformed, "unprofiled skinned head must deform");
  require(FaceRigSharedCacheContract::preparedPtr(rSkinOnly) == FaceRigSharedCacheContract::preparedPtr(r1),
          "unprofiled skinned head prepare() must share PreparedHead");

  // Drive identical animations, posed squint cut, eyes, correctives, and DQS skinning on r1 and r2
  for(FaceRig* r : {&r1, &r2}) {
    r->bindSkin(&skel, nullptr, 2);
    r->setSkinBodyUsesDqs(true);
    r->startAnim("S_COMBO", 1.f, uint64_t(-1), 0);
    r->setEyes({0.15f, -0.10f}, {0.15f, -0.10f});
    r->setSkinPose(mHd, pal, 3);
    }
  require(r1.update(50) == FaceRig::Result::Deformed && r2.update(50) == FaceRig::Result::Deformed,
          "both rigs must deform at t=50");
  require(floatArrayBitsEqual(r1.weights(), r2.weights()), "weights must match bit-for-bit");
  require(vec4BitsEqual(r1.wrinkleWeights(), r2.wrinkleWeights()), "wrinkleWeights must match bit-for-bit");
  require(vec3ArrayBitsEqual(r1.restPositions(), r2.restPositions()), "restPositions must match bit-for-bit");
  require(vec3ArrayBitsEqual(r1.logicalPositions(), r2.logicalPositions()), "logicalPositions must match bit-for-bit");
  require(vec4ArrayBitsEqual(r1.deformation(), r2.deformation()), "deformation must match bit-for-bit");
  require(r1.changed() == r2.changed(), "changed range must match");

  // Posed smile cuts eyeSquint* and cheekSquint* via shared PreparedHead::squint
  r1.setPosed(true, 60);
  r2.setPosed(true, 60);
  require(r1.update(60) == FaceRig::Result::Deformed && r2.update(60) == FaceRig::Result::Deformed,
          "posed smile update must deform");
  require(r1.weights()[5] == 0.f && r1.weights()[6] == 0.f,
          "posed smile must zero eyeSquintLeft and cheekSquintLeft via shared squint mask");
  require(vec4ArrayBitsEqual(r1.deformation(), r2.deformation()),
          "posed smile deformation must match bit-for-bit across shared rigs");

  // Exact bitwise parity vs pre-change baseline reference oracle (morph + CSR deltas + padding + seam duplicates)
  const auto profMorphOnly = FaceProfile::parse(makeRichProfileJson(false, false), head);
  FaceRig rMorphOnly;
  rMorphOnly.setup(&head, profMorphOnly.get());
  require(FaceRigSharedCacheContract::preparedPtr(rMorphOnly) == FaceRigSharedCacheContract::preparedPtr(r1),
          "morph-only profile on same head must still share PreparedHead");
  require(FaceRigSharedCacheContract::preparedLidsPtr(rMorphOnly) == nullptr,
          "morph-only profile must not allocate PreparedLids");
  rMorphOnly.startAnim("S_COMBO", 1.f, uint64_t(-1), 0);
  require(rMorphOnly.update(50) == FaceRig::Result::Deformed, "morph-only rig must deform");
  const auto baseline = runBaselineMorphAndFilter(head, rMorphOnly.weights());
  require(vec3ArrayBitsEqual(rMorphOnly.restPositions(), baseline.basePos), "restPositions must match baseline bit-for-bit");
  require(vec3ArrayBitsEqual(rMorphOnly.logicalPositions(), baseline.pos), "logicalPositions must match baseline bit-for-bit");
  require(vec4ArrayBitsEqual(rMorphOnly.deformation(), baseline.deform),
          "CSR delta deformation (including padding & seam duplicates) must match baseline bit-for-bit");

  // Verify copy & move preserve shared pointers cleanly
  FaceRig rCopy = r1;
  require(FaceRigSharedCacheContract::preparedPtr(rCopy) == FaceRigSharedCacheContract::preparedPtr(r1),
          "FaceRig copy must preserve shared PreparedHead");
  require(vec4ArrayBitsEqual(rCopy.deformation(), r1.deformation()), "FaceRig copy deformation must match");
  FaceRig rMove = std::move(rCopy);
  require(FaceRigSharedCacheContract::preparedPtr(rMove) == FaceRigSharedCacheContract::preparedPtr(r1),
          "FaceRig move must preserve shared PreparedHead");
  require(vec4ArrayBitsEqual(rMove.deformation(), r1.deformation()), "FaceRig move deformation must match");
  }

void testLargeSharedCacheMemoryAccounting() {
  // Realistic scale: 4,000 logical vertices, 52 targets x 2,000 deltas = 104,000 deltas (~2.9 MB CSR)
  GltfHeadMesh head;
  constexpr uint32_t kVerts   = 4000;
  constexpr size_t   kTargets = 52;
  constexpr uint32_t kDeltasPerTarget = 2000;
  head.mesh.positions.resize(kVerts);
  head.mesh.normals.resize(kVerts);
  head.renderVertexIds.resize(kVerts);
  for(uint32_t v = 0; v < kVerts; ++v) {
    head.mesh.positions[v] = {float(v % 64) * 0.2f, float(v / 64) * 0.2f, 5.f};
    head.mesh.normals[v]   = {0.f, 0.f, 1.f};
    head.renderVertexIds[v] = v;
    }
  head.targets.resize(kTargets);
  for(size_t t = 0; t < kTargets; ++t) {
    head.targets[t].name = "shape_" + std::to_string(t);
    auto& dv = head.targets[t].vertices;
    dv.reserve(kDeltasPerTarget);
    for(uint32_t k = 0; k < kDeltasPerTarget; ++k) {
      const uint32_t v = (uint32_t(t * 37) + k) % kVerts;
      dv.push_back({v, {0.01f * float(t + 1), -0.02f, 0.005f}, {0.01f, 0.f, 0.f}});
      }
    }
  head.skin.jointNames = {"Neck1", "Head"};
  head.skin.vertices.resize(kVerts);
  for(uint32_t v = 0; v < kVerts; ++v)
    head.skin.vertices[v] = v < 500 ? GltfHeadMesh::Skin::Influence{{0, 1, 0, 0}, {0.5f, 0.5f, 0.f, 0.f}}
                                    : GltfHeadMesh::Skin::Influence{{1, 0, 0, 0}, {1.0f, 0.f, 0.f, 0.f}};

  const char* profJson = R"({"version":1,"mouth":[],"anims":{"A":{"layer":1,"blend_in_ms":0,"blend_out_ms":0,"duration_ms":-1,"frame_ms":100,"frames":[{"shape_0":0.5,"shape_51":0.8}]}}})";
  const auto prof = FaceProfile::parse(profJson, head);

  std::vector<FaceRig> npcs(64);
  uint64_t coldAllocs = 0, coldBytes = 0;
  {
    ScopedAllocCounter ctr(coldAllocs, coldBytes);
    npcs[0].setup(&head, prof.get());
  }
  const size_t sharedBytes = head.cachedBytes();
  require(sharedBytes >= size_t(kTargets) * kDeltasPerTarget * 28,
          "shared PreparedHead + HeadSkin cache must account for >= 2.9 MB CSR deltas");

  uint64_t warmAllocs = 0, warmBytes = 0;
  {
    ScopedAllocCounter ctr(warmAllocs, warmBytes);
    for(size_t i = 1; i < npcs.size(); ++i)
      npcs[i].setup(&head, prof.get());
  }
  for(size_t i = 1; i < npcs.size(); ++i) {
    require(FaceRigSharedCacheContract::preparedPtr(npcs[i]) == FaceRigSharedCacheContract::preparedPtr(npcs[0]),
            "all 64 NPCs must share the exact same PreparedHead");
    require(FaceRigSharedCacheContract::headSkinSharedPtr(npcs[i]) == FaceRigSharedCacheContract::headSkinSharedPtr(npcs[0]),
            "all 64 NPCs must share the exact same HeadSkin SharedTable");
    }
  if(kCanCountAllocs) {
    // 63 warm NPC setups must allocate only tiny per-NPC weight/joint vectors, NOT 63 * 3 MB (~189 MB)!
    require(warmBytes < sharedBytes / 4,
            "63 warm NPC setups must allocate far less than a single PreparedHead copy");
    }
  }

void testZeroAllocHotPaths() {
  // 1. FaceRig::mix() with non-empty correctives (mul + min + threshold) must perform 0 heap allocations
  {
    const auto head    = makeRichHead();
    const auto prof    = FaceProfile::parse(makeRichProfileJson(true), head);
    const auto profNoL = FaceProfile::parse(makeRichProfileJson(false), head);
    FaceRig rig;
    rig.setup(&head, prof.get());
    require(FaceRigSharedCacheContract::correctiveScratchCapacity(rig) >= head.targets.size(),
            "setup must pre-size correctiveScratch when profile has correctives");

    rig.startAnim("S_COMBO", 1.f, uint64_t(-1), 0);
    rig.setPosed(true, 10);
    rig.setEyes({0.1f, 0.05f}, {-0.05f, 0.05f});

    // Warm up per-NPC deformation buffers once
    require(rig.update(20) == FaceRig::Result::Deformed, "warm-up deform");

    std::vector<float> out(head.targets.size(), 0.f);
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ctr(allocs, bytes);
      for(uint64_t t = 25; t < 200; t += 17)
        FaceRigSharedCacheContract::callMix(rig, t, out);
    }
    if(kCanCountAllocs)
      require(allocs == 0, "FaceRig::mix() with non-empty correctives must perform 0 heap allocations");
    require(out[8] > 0.f && out[9] == 0.f,
            "while posed, mul corrective (jawOpen*mouthClose) is active and squint-driven corrective is zeroed");

    // Unpose and verify both mul & min+threshold correctives evaluate with 0 allocations in mix()
    rig.setPosed(false, 200);
    {
      ScopedAllocCounter ctr(allocs, bytes);
      FaceRigSharedCacheContract::callMix(rig, 600, out);
    }
    if(kCanCountAllocs)
      require(allocs == 0, "FaceRig::mix() after unposing with both correctives active must perform 0 heap allocations");
    require(out[8] > 0.f && out[9] > 0.f, "both mul and min+threshold correctives must be active after unposing");

    // Also verify steady-state FaceRig::update() after warm-up performs 0 heap allocations
    FaceRig rigNoL;
    rigNoL.setup(&head, profNoL.get());
    rigNoL.startAnim("S_COMBO", 1.f, uint64_t(-1), 0);
    rigNoL.setEyes({0.1f, 0.05f}, {-0.05f, 0.05f});
    require(rigNoL.update(50) == FaceRig::Result::Deformed, "warm-up deform on steady update rig");
    {
      ScopedAllocCounter ctr(allocs, bytes);
      for(uint64_t t = 60; t < 400; t += 16)
        (void)rigNoL.update(t);
    }
    if(kCanCountAllocs)
      require(allocs == 0, "steady-state FaceRig::update() with correctives must perform 0 heap allocations");

    // Repeated setup() with identical (head, profile) must perform 0 heap allocations
    {
      ScopedAllocCounter ctr(allocs, bytes);
      rig.setup(&head, prof.get());
    }
    if(kCanCountAllocs)
      require(allocs == 0, "repeated FaceRig::setup() with same (head, profile) must perform 0 allocations");
  }

  // 2. HeadSkin::updatePose() and setRelativePose() must perform 0 heap allocations for BOTH small (3) & large (48) rigs
  for(size_t extraJoints : {size_t(0), size_t(45)}) {
    const auto head = makeRichHead(0.f, extraJoints);
    const auto skel = makeNeckSkeleton(extraJoints);
    const size_t nJoints = head.skin.jointNames.size();

    HeadSkin hs;
    hs.setup(&head);
    hs.bindSkeleton(&skel, nullptr, 2);
    hs.setBodyUsesDqs(true);

    std::vector<Matrix4x4> pal(skel.tr.size(), Matrix4x4::mkIdentity());
    for(size_t i = 0; i < pal.size(); ++i)
      pal[i] = skel.tr[i];
    const Matrix4x4 mHd = skel.tr[2] * makeRotMat({0, 1, 0}, 18.f) * makeRotMat({1, 0, 0}, 12.f);
    pal[2] = mHd;

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ctr(allocs, bytes);
      for(int f = 0; f < 32; ++f) {
        pal[1] = skel.tr[1] * makeRotMat({0, 1, 0}, float(f));
        const bool dirty = hs.updatePose(mHd, pal.data(), pal.size());
        require(dirty, "changing pose must report dirty");
        hs.markShown();
        }
    }
    if(kCanCountAllocs)
      require(allocs == 0, "HeadSkin::updatePose() must perform 0 heap allocations for small & large joint counts");

    // setRelativePose(): count < n, count == n, count > n, and nullptr/0
    std::vector<Matrix4x4> relSmall(1, makeRotMat({0, 1, 0}, 10.f));
    std::vector<Matrix4x4> relExact(nJoints, makeRotMat({0, 0, 1}, 8.f));
    std::vector<Matrix4x4> relLarge(nJoints + 5, makeRotMat({1, 0, 0}, 6.f));
    {
      ScopedAllocCounter ctr(allocs, bytes);
      (void)hs.setRelativePose(relSmall.data(), relSmall.size());
      hs.markShown();
      (void)hs.setRelativePose(relExact.data(), relExact.size());
      hs.markShown();
      (void)hs.setRelativePose(relLarge.data(), relLarge.size());
      hs.markShown();
      (void)hs.setRelativePose(nullptr, 0);
      hs.markShown();
    }
    if(kCanCountAllocs)
      require(allocs == 0, "HeadSkin::setRelativePose() must perform 0 heap allocations across all count variants");
    require(!hs.isActive(), "nullptr/0 relative pose must return all joints to identity");
  }

  // 3. All-rigid HeadSkin caches nullptr cleanly and repeats setup() with 0 allocations
  {
    GltfHeadMesh rigidHead;
    rigidHead.mesh.positions = {{0, 0, 0}, {1, 0, 0}};
    rigidHead.mesh.normals   = {{0, 0, 1}, {0, 0, 1}};
    rigidHead.skin.jointNames = {"Head"};
    rigidHead.skin.vertices   = {{{0, 0, 0, 0}, {1.f, 0, 0, 0}}, {{0, 0, 0, 0}, {1.f, 0, 0, 0}}};
    HeadSkin s1, s2;
    s1.setup(&rigidHead);
    require(!s1.hasSkin() && rigidHead.cachedBytes() == 0, "all-rigid skin must not retain table");
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ctr(allocs, bytes);
      s2.setup(&rigidHead);
    }
    if(kCanCountAllocs)
      require(allocs == 0, "warm setup on all-rigid skin must perform 0 heap allocations");
    require(!s2.hasSkin(), "s2 must also report !hasSkin");
  }
  }

void testAbaAndLifetimeSafety() {
  // 1. Placement-new GltfHeadMesh at the exact same memory address (strict ABA safety for FaceRig & HeadSkin!)
  // Use the EXACT SAME FaceProfile* pointer across placement-new so h == head && p == profile && hid != headCacheId!
  alignas(GltfHeadMesh) std::byte headStorage[sizeof(GltfHeadMesh)];
  GltfHeadMesh* headPtr = new (headStorage) GltfHeadMesh(makeRichHead(0.f));
  const uint64_t idA = headPtr->cacheId();
  const auto sharedProf = FaceProfile::parse(makeRichProfileJson(false, false), *headPtr);

  FaceRig rigSame;
  rigSame.setup(headPtr, sharedProf.get());
  rigSame.startAnim("S_COMBO", 1.f, uint64_t(-1), 0);
  require(rigSame.update(50) == FaceRig::Result::Deformed, "head A deform");
  const auto deformA = rigSame.deformation();
  const auto restA   = rigSame.restPositions();

  // Destroy head A and placement-new a DIFFERENT head B (shifted by +25 cm) at the EXACT SAME address!
  headPtr->~GltfHeadMesh();
  headPtr = new (headStorage) GltfHeadMesh(makeRichHead(25.f));
  const uint64_t idB = headPtr->cacheId();
  require(idB != idA, "placement-new GltfHeadMesh must receive a fresh monotonic cacheId");
  require(headPtr->cachedBytes() == 0, "placement-new GltfHeadMesh must start with empty caches");

  // Reusing the SAME FaceRig with the EXACT SAME raw (headPtr, sharedProf.get()) pointers must detect ABA via headCacheId!
  rigSame.setup(headPtr, sharedProf.get());
  rigSame.startAnim("S_COMBO", 1.f, uint64_t(-1), 0);
  require(rigSame.update(50) == FaceRig::Result::Deformed, "head B deform on reused FaceRig");
  require(std::abs(rigSame.restPositions()[0].x - (restA[0].x + 25.f)) < 1e-4f,
          "ABA-safe FaceRig::setup must not reuse stale PreparedHead A when raw pointers match");
  require(!vec4ArrayBitsEqual(rigSame.deformation(), deformA),
          "ABA-safe deformation must reflect head B");

  // Brand-new FaceRig and HeadSkin on head B must also see head B, never stale head A
  FaceRig rigFresh;
  rigFresh.setup(headPtr, sharedProf.get());
  rigFresh.startAnim("S_COMBO", 1.f, uint64_t(-1), 0);
  require(rigFresh.update(50) == FaceRig::Result::Deformed, "fresh rig on head B");
  require(vec4ArrayBitsEqual(rigFresh.deformation(), rigSame.deformation()),
          "fresh and reused rigs on head B must match bit-for-bit");

  // Release FaceRig before destroying placement-new'd storage
  rigSame.setup(nullptr, nullptr);
  rigFresh.setup(nullptr, nullptr);
  headPtr->~GltfHeadMesh();

  // 2. Placement-new FaceProfile at the exact same address (ABA safety for PreparedLids!)
  const auto head = makeRichHead();
  alignas(FaceProfile) std::byte profStorage[sizeof(FaceProfile)];
  auto parsed1 = FaceProfile::parse(makeRichProfileJson(true), head);
  FaceProfile* profPtr = new (profStorage) FaceProfile(std::move(*parsed1));
  const uint64_t pid1 = profPtr->cacheId();

  FaceRig rigP;
  rigP.setup(&head, profPtr);
  require(FaceRigSharedCacheContract::preparedLidsPtr(rigP) != nullptr, "prof1 must build PreparedLids");
  require(profPtr->cachedBytes() > 0, "prof1 cachedBytes > 0");

  profPtr->~FaceProfile();
  auto parsed2 = FaceProfile::parse(makeRichProfileJson(false), head);
  profPtr = new (profStorage) FaceProfile(std::move(*parsed2));
  const uint64_t pid2 = profPtr->cacheId();
  require(pid2 != pid1, "placement-new FaceProfile must receive a fresh cacheId");
  require(profPtr->cachedBytes() == 0, "placement-new FaceProfile must start with empty lidCache");

  rigP.setup(&head, profPtr);
  require(FaceRigSharedCacheContract::preparedLidsPtr(rigP) == nullptr,
          "reused FaceRig with placement-new'd no-lid FaceProfile must not keep stale PreparedLids");
  rigP.setup(nullptr, nullptr);
  profPtr->~FaceProfile();

  // 3. Copy isolation on GltfHeadMesh (copying a cached head & mutating it must NOT hit stale cache)
  {
    GltfHeadMesh hOrig = makeRichHead(0.f);
    const auto   pOrig = FaceProfile::parse(makeRichProfileJson(false), hOrig);
    FaceRig rOrig;
    rOrig.setup(&hOrig, pOrig.get());
    require(hOrig.cachedBytes() > 0, "hOrig cache populated");

    GltfHeadMesh hCopy = hOrig;
    require(hCopy.cacheId() != hOrig.cacheId(), "copied GltfHeadMesh must get fresh cacheId");
    require(hCopy.cachedBytes() == 0, "copied GltfHeadMesh must start with empty cache");
    hCopy.mesh.positions[0].x += 100.f;
    FaceRig rCopy;
    rCopy.setup(&hCopy, pOrig.get());
    require(FaceRigSharedCacheContract::preparedPtr(rCopy) != FaceRigSharedCacheContract::preparedPtr(rOrig),
            "mutated copy must build distinct PreparedHead");
    require(std::abs(rCopy.restPositions()[0].x - (rOrig.restPositions()[0].x + 100.f)) < 1e-4f,
            "mutated copy PreparedHead must reflect mutated vertex position");

    // Move preserves cache without rebuilding
    const void* ptrBeforeMove = FaceRigSharedCacheContract::preparedPtr(rCopy);
    const uint64_t idBeforeMove = hCopy.cacheId();
    GltfHeadMesh hMoved = std::move(hCopy);
    require(hMoved.cacheId() == idBeforeMove, "moved GltfHeadMesh preserves cacheId");
    FaceRig rMoved;
    rMoved.setup(&hMoved, pOrig.get());
    require(FaceRigSharedCacheContract::preparedPtr(rMoved) == ptrBeforeMove,
            "moved GltfHeadMesh preserves cached PreparedHead");
  }

  // 4. Empty mesh / 0 targets / 0 renderVertexIds edge case
  {
    GltfHeadMesh emptyHead;
    FaceRig rEmpty;
    rEmpty.setup(&emptyHead, nullptr);
    require(!rEmpty.isActive() && !rEmpty.hasSkin() && rEmpty.restPositions().empty(),
            "empty head without profile must stay inactive");
    require(rEmpty.update(0) == FaceRig::Result::Same, "empty head update returns Same");
  }
  }

void testConcurrentFirstBuild() {
  const auto head = makeRichHead();
  const auto prof = FaceProfile::parse(makeRichProfileJson(true), head);
  const auto skel = makeNeckSkeleton();

  const Matrix4x4 mN1 = makeTransMat(0.f, 150.f, 0.f);
  const Matrix4x4 mN2 = mN1 * makeTransMat(0.f, 6.f, 0.f) * makeRotMat({0, 1, 0}, 20.f);
  const Matrix4x4 mHd = mN2 * makeTransMat(0.f, 6.f, 0.f) * makeRotMat({1, 0, 0}, 10.f);
  const Matrix4x4 pal[3] = {mN1, mN2, mHd};

  constexpr size_t kThreads = 8;
  std::atomic<size_t> ready{0};
  std::atomic<bool>   go{false};
  std::array<const void*, kThreads> prepPtrs{};
  std::array<const void*, kThreads> lidPtrs{};
  std::array<const void*, kThreads> skinPtrs{};
  std::array<std::vector<Vec4>, kThreads> deforms{};

  std::vector<std::thread> workers;
  workers.reserve(kThreads);
  for(size_t i = 0; i < kThreads; ++i) {
    workers.emplace_back([&, i]() {
      ready.fetch_add(1, std::memory_order_acq_rel);
      while(!go.load(std::memory_order_acquire))
        std::this_thread::yield();

      FaceRig rig;
      rig.setup(&head, prof.get());
      rig.bindSkin(&skel, nullptr, 2);
      rig.setSkinBodyUsesDqs(true);
      rig.startAnim("S_COMBO", 1.f, uint64_t(-1), 0);
      rig.setEyes({0.1f, -0.05f}, {0.1f, -0.05f});
      rig.setSkinPose(mHd, pal, 3);
      const auto res = rig.update(50);
      require(res == FaceRig::Result::Deformed, "concurrent thread rig must deform");
      prepPtrs[i] = FaceRigSharedCacheContract::preparedPtr(rig);
      lidPtrs[i]  = FaceRigSharedCacheContract::preparedLidsPtr(rig);
      skinPtrs[i] = FaceRigSharedCacheContract::headSkinSharedPtr(rig);
      deforms[i]  = rig.deformation();
      });
    }

  while(ready.load(std::memory_order_acquire) < kThreads)
    std::this_thread::yield();
  go.store(true, std::memory_order_release);
  for(auto& t : workers)
    t.join();

  for(size_t i = 1; i < kThreads; ++i) {
    require(prepPtrs[i] != nullptr && prepPtrs[i] == prepPtrs[0],
            "all concurrent threads must share exact same PreparedHead pointer");
    require(lidPtrs[i] != nullptr && lidPtrs[i] == lidPtrs[0],
            "all concurrent threads must share exact same PreparedLids pointer");
    require(skinPtrs[i] != nullptr && skinPtrs[i] == skinPtrs[0],
            "all concurrent threads must share exact same HeadSkin SharedTable pointer");
    require(vec4ArrayBitsEqual(deforms[i], deforms[0]),
            "all concurrent threads must produce bit-for-bit identical deformation");
    }
  }

} // namespace

int main() {
  setEyeShaderEnabled(true);
  testSharedPointersAndParity();
  testLargeSharedCacheMemoryAccounting();
  testZeroAllocHotPaths();
  testAbaAndLifetimeSafety();
  testConcurrentFirstBuild();
  std::printf("PASS gothic-facerig-shared-cache-contract\n");
  return 0;
  }
