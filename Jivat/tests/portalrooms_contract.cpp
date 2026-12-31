// Headless CPU-only contract for PortalRooms::Volumes, WorldData::RoomVolumes,
// WorldData::isIndoor, and WorldData::compare (zero Gothic II files, zero GPU/window).
// Verifies exact boolean parity against the verbatim pre-#3337 legacy implementation,
// 0-allocation steady queries, edge/degenerate/overflow/NaN cases, and paired A/B/B/A benchmarks.

#include "world/portalrooms.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_PORTALROOMS_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_PORTALROOMS_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_PORTALROOMS_HAS_ASAN 1
#endif
#if !defined(GOTHIC_PORTALROOMS_HAS_ASAN)
#  define GOTHIC_PORTALROOMS_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_PORTALROOMS_HAS_ASAN == 0);

#if !GOTHIC_PORTALROOMS_HAS_ASAN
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

void trackedFree(void* ptr) noexcept {
  std::free(ptr);
  }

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

#if !GOTHIC_PORTALROOMS_HAS_ASAN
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

void require(bool ok, const std::string& msg) {
  if(!ok) {
    std::fprintf(stderr, "portalrooms-contract FAIL: %s\n", msg.c_str());
    std::abort();
    }
  }

// Verbatim pre-#3337 legacy implementation for exact parity oracle.
namespace Baseline {
double intersect(const asset::Vec3& from, const asset::Vec3& direction, const WorldData::Triangle& triangle) {
  struct Double3 {
    double x, y, z;
    explicit Double3(const asset::Vec3& v) : x(v.x), y(v.y), z(v.z) {}
    Double3(double x, double y, double z) : x(x), y(y), z(z) {}
    Double3 operator-(const Double3& b) const { return {x - b.x, y - b.y, z - b.z}; }
    double dot(const Double3& b) const { return x * b.x + y * b.y + z * b.z; }
    Double3 cross(const Double3& b) const { return {y * b.z - z * b.y, z * b.x - x * b.z, x * b.y - y * b.x}; }
    };
  const Double3 start(from), ray(direction), a(triangle.point[0]), b(triangle.point[1]), c(triangle.point[2]);
  const auto edge1 = b - a, edge2 = c - a, p = ray.cross(edge2);
  const double determinant = edge1.dot(p);
  if(std::abs(determinant) < 1.e-9) return -1.;
  const auto offset = start - a;
  const double u = offset.dot(p) / determinant;
  if(u < -.0000001 || u > 1.0000001) return -1.;
  const auto q = offset.cross(edge1);
  const double v = ray.dot(q) / determinant;
  if(v < -.0000001 || u + v > 1.0000001) return -1.;
  const double distance = edge2.dot(q) / determinant;
  return distance >= 0. ? distance : -1.;
  }

bool isIndoor(asset::BspTreeType mode, const std::vector<WorldData::Room>& rooms, const asset::Vec3& point) {
  if(mode == asset::BspTreeType::INDOOR) return true;
  for(const auto& room : rooms) {
    if(point.x < room.min.x || point.x > room.max.x ||
       point.y < room.min.y || point.y > room.max.y ||
       point.z < room.min.z || point.z > room.max.z) continue;
    const std::array<asset::Vec3, 3> directions = {
      asset::Vec3(.371f, .529f, .763f),
      asset::Vec3(-.683f, .413f, .601f),
      asset::Vec3(.227f, .851f, -.473f)
    };
    unsigned inside = 0;
    for(const auto& direction : directions) {
      std::vector<double> intersections;
      for(const auto& triangle : room.triangles) {
        const double distance = intersect(point, direction, triangle);
        if(distance >= 0.) intersections.push_back(distance);
        }
      std::sort(intersections.begin(), intersections.end());
      size_t crossings = 0;
      double previous = -1.;
      for(const auto distance : intersections) {
        if(previous < 0. || distance - previous > .01) ++crossings;
        previous = distance;
        }
      inside += static_cast<unsigned>(crossings & size_t(1));
      }
    if(inside >= 2) return true;
    }
  return false;
  }
} // namespace Baseline

WorldData::Triangle makeTri(const asset::Vec3& a, const asset::Vec3& b, const asset::Vec3& c) {
  return WorldData::Triangle{{a, b, c}};
  }

void addQuad(std::vector<WorldData::Triangle>& out,
             const asset::Vec3& p00, const asset::Vec3& p10,
             const asset::Vec3& p11, const asset::Vec3& p01) {
  out.push_back(makeTri(p00, p10, p11));
  out.push_back(makeTri(p00, p11, p01));
  }

// Builds a closed axis-aligned box room with `subdiv x subdiv` quads per face (12 * subdiv^2 triangles).
WorldData::Room makeBoxRoom(const asset::Vec3& lo, const asset::Vec3& hi, unsigned subdiv = 1) {
  WorldData::Room room;
  room.min = lo;
  room.max = hi;
  room.triangles.reserve(size_t(12) * subdiv * subdiv);
  auto lerp = [](float a, float b, unsigned i, unsigned n) {
    return a + (b - a) * (float(i) / float(n));
    };
  for(unsigned i = 0; i < subdiv; ++i) {
    for(unsigned j = 0; j < subdiv; ++j) {
      const float x0 = lerp(lo.x, hi.x, i, subdiv), x1 = lerp(lo.x, hi.x, i + 1, subdiv);
      const float y0 = lerp(lo.y, hi.y, j, subdiv), y1 = lerp(lo.y, hi.y, j + 1, subdiv);
      // -Z and +Z faces
      addQuad(room.triangles, {x0, y0, lo.z}, {x1, y0, lo.z}, {x1, y1, lo.z}, {x0, y1, lo.z});
      addQuad(room.triangles, {x0, y0, hi.z}, {x1, y0, hi.z}, {x1, y1, hi.z}, {x0, y1, hi.z});
      const float z0 = lerp(lo.z, hi.z, i, subdiv), z1 = lerp(lo.z, hi.z, i + 1, subdiv);
      // -X and +X faces
      addQuad(room.triangles, {lo.x, y0, z0}, {lo.x, y0, z1}, {lo.x, y1, z1}, {lo.x, y1, z0});
      addQuad(room.triangles, {hi.x, y0, z0}, {hi.x, y0, z1}, {hi.x, y1, z1}, {hi.x, y1, z0});
      // -Y and +Y faces
      const float z2 = lerp(lo.z, hi.z, j, subdiv), z3 = lerp(lo.z, hi.z, j + 1, subdiv);
      addQuad(room.triangles, {x0, lo.y, z2}, {x1, lo.y, z2}, {x1, lo.y, z3}, {x0, lo.y, z3});
      addQuad(room.triangles, {x0, hi.y, z2}, {x1, hi.y, z2}, {x1, hi.y, z3}, {x0, hi.y, z3});
      }
    }
  return room;
  }

struct SplitMix64 {
  uint64_t state;
  explicit SplitMix64(uint64_t seed) : state(seed) {}
  uint64_t next() {
    uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
    }
  float uniform(float lo, float hi) {
    const double u = double(next() >> 11) * (1.0 / double(1ULL << 53));
    return float(double(lo) + (double(hi) - double(lo)) * u);
    }
  };

void checkAllEqual(asset::BspTreeType mode,
                   const std::vector<WorldData::Room>& rawRooms,
                   const PortalRooms::Volumes& portal,
                   const WorldData::RoomVolumes& indexed,
                   const asset::Vec3& p,
                   const char* label) {
  const bool base = Baseline::isIndoor(mode, rawRooms, p);
  const bool actPortal = portal.isIndoor(Tempest::Vec3{p.x, p.y, p.z});
  const bool actIndexed = indexed.isIndoor(p);
  const bool actStateless = WorldData::isIndoor(mode, rawRooms, p);
  if(actPortal != base || actIndexed != base || actStateless != base) {
    require(false, std::string(label) + " mismatch at (" + std::to_string(p.x) + "," +
            std::to_string(p.y) + "," + std::to_string(p.z) + "): base=" + std::to_string(base) +
            " portal=" + std::to_string(actPortal) + " indexed=" + std::to_string(actIndexed) +
            " stateless=" + std::to_string(actStateless));
    }
  }

void testEdgeAndDegenerateCases() {
  // 1. Default-constructed empty volumes & INDOOR mode short-circuit (including NaN / inf).
  {
    PortalRooms::Volumes emptyPortal;
    WorldData::RoomVolumes emptyIndexed;
    require(!emptyPortal.isIndoor({0.f, 0.f, 0.f}), "default PortalRooms is outdoor");
    require(!emptyIndexed.isIndoor({0.f, 0.f, 0.f}), "default RoomVolumes is outdoor");
    require(emptyPortal.roomCount() == 0 && emptyPortal.triangleCount() == 0, "default counts are zero");

    const std::vector<WorldData::Room> noRooms;
    PortalRooms::Volumes indoorPortal;
    indoorPortal.reset(asset::BspTreeType::INDOOR, noRooms);
    WorldData::RoomVolumes indoorIndexed(asset::BspTreeType::INDOOR, noRooms);
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float pinf = std::numeric_limits<float>::infinity();
    for(const asset::Vec3& p : {asset::Vec3{0.f, 0.f, 0.f}, asset::Vec3{qnan, 0.f, 0.f},
                                asset::Vec3{pinf, -pinf, 0.f}}) {
      checkAllEqual(asset::BspTreeType::INDOOR, noRooms, indoorPortal, indoorIndexed, p, "INDOOR");
      require(indoorPortal.isIndoor({p.x, p.y, p.z}), "INDOOR must return true");
      }
  }

  // 2. Empty rooms, inverted AABB, degenerate zero-area triangles, NaN vertices, and reset lifecycle.
  {
    std::vector<WorldData::Room> weird;
    weird.push_back({{0.f, 0.f, 0.f}, {100.f, 100.f, 100.f}, {}}); // 0 triangles
    WorldData::Room inverted = makeBoxRoom({0.f, 0.f, 0.f}, {100.f, 100.f, 100.f});
    inverted.min = {100.f, 0.f, 0.f};
    inverted.max = {0.f, 100.f, 100.f};
    weird.push_back(inverted);
    WorldData::Room degen;
    degen.min = {-50.f, -50.f, -50.f};
    degen.max = {50.f, 50.f, 50.f};
    degen.triangles.push_back(makeTri({0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}));
    degen.triangles.push_back(makeTri({std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f},
                                      {10.f, 0.f, 0.f}, {0.f, 10.f, 0.f}));
    weird.push_back(degen);
    weird.push_back(makeBoxRoom({200.f, 0.f, 200.f}, {400.f, 200.f, 400.f}, 1)); // single valid box

    PortalRooms::Volumes portal;
    portal.reset(asset::BspTreeType::OUTDOOR, weird);
    WorldData::RoomVolumes indexed(asset::BspTreeType::OUTDOOR, weird);
    require(portal.roomCount() == 1, "empty/inverted/degenerate rooms dropped on reset");
    require(portal.triangleCount() == 12, "only valid box triangles retained");

    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float pinf = std::numeric_limits<float>::infinity();
    for(const asset::Vec3& p : {
          asset::Vec3{300.f, 100.f, 300.f},
          asset::Vec3{200.f, 0.f, 200.f},
          asset::Vec3{400.f, 200.f, 400.f},
          asset::Vec3{199.9f, 100.f, 300.f},
          asset::Vec3{50.f, 50.f, 50.f},
          asset::Vec3{qnan, 100.f, 300.f},
          asset::Vec3{300.f, pinf, 300.f},
          asset::Vec3{-pinf, 100.f, 300.f},
        }) {
      checkAllEqual(asset::BspTreeType::OUTDOOR, weird, portal, indexed, p, "weird");
      }
    require(portal.isIndoor({300.f, 100.f, 300.f}), "valid box interior is indoor");
    require(!portal.isIndoor({qnan, 100.f, 300.f}), "NaN point is outdoor");

    // Reset lifecycle: OUTDOOR -> INDOOR -> OUTDOOR(empty) -> OUTDOOR(box)
    portal.reset(asset::BspTreeType::INDOOR, {});
    require(portal.isIndoor({-9999.f, 0.f, 0.f}), "reset to INDOOR");
    portal.reset(asset::BspTreeType::OUTDOOR, {});
    require(!portal.isIndoor({300.f, 100.f, 300.f}), "reset to empty OUTDOOR clears prior rooms");
    portal.reset(asset::BspTreeType::OUTDOOR, {makeBoxRoom({0.f, 0.f, 0.f}, {100.f, 100.f, 100.f})});
    require(portal.isIndoor({50.f, 50.f, 50.f}) && !portal.isIndoor({300.f, 100.f, 300.f}),
            "reset to new room works cleanly");
  }

  // 3. Coincident triangles & distance - previous > 0.01 chaining + >64 HitBuffer overflow.
  {
    WorldData::Room stacked;
    stacked.min = {-100.f, -100.f, -100.f};
    stacked.max = {2000.f, 2000.f, 2000.f};
    // Build 80 nested concentric closed shells around the origin -> 80 * 12 = 960 triangles,
    // causing > 64 hits along every ray from the origin (exercising HitBuffer::overflow).
    for(unsigned s = 0; s < 80; ++s) {
      const float r = 50.f + float(s) * 10.f;
      const auto shell = makeBoxRoom({-r, -r, -r}, {r, r, r}, 1);
      stacked.triangles.insert(stacked.triangles.end(), shell.triangles.begin(), shell.triangles.end());
      }
    // Add duplicate sheets within 0.005 cm to test exact `distance - previous > .01` chaining.
    const auto dup1 = makeBoxRoom({-50.f, -50.f, -50.f}, {50.004f, 50.004f, 50.004f}, 1);
    const auto dup2 = makeBoxRoom({-50.f, -50.f, -50.f}, {50.008f, 50.008f, 50.008f}, 1);
    stacked.triangles.insert(stacked.triangles.end(), dup1.triangles.begin(), dup1.triangles.end());
    stacked.triangles.insert(stacked.triangles.end(), dup2.triangles.begin(), dup2.triangles.end());

    const std::vector<WorldData::Room> rooms{stacked};
    PortalRooms::Volumes portal;
    portal.reset(asset::BspTreeType::OUTDOOR, rooms);
    WorldData::RoomVolumes indexed(asset::BspTreeType::OUTDOOR, rooms);

    // Sample points inside 80 shells (even), 79 shells (odd), ..., 1 shell (odd), 0 shells (even).
    for(unsigned k = 0; k < 82; ++k) {
      const float coord = (k == 0) ? 0.f : (45.f + float(k) * 10.f);
      checkAllEqual(asset::BspTreeType::OUTDOOR, rooms, portal, indexed, {coord, 1.f, 2.f}, "overflow-shells");
      }
  }

  // 4. Overlapping & nested rooms (first overlapping AABB gives false, second gives true).
  {
    std::vector<WorldData::Room> overlapping;
    // Large AABB wrapping a small closed cube in the corner: point at (300,300,300) is in room 0's AABB
    // but OUTSIDE room 0's closed cube, and INSIDE room 1's closed cube.
    WorldData::Room r0 = makeBoxRoom({0.f, 0.f, 0.f}, {100.f, 100.f, 100.f}, 2);
    r0.max = {500.f, 500.f, 500.f};
    overlapping.push_back(r0);
    overlapping.push_back(makeBoxRoom({200.f, 200.f, 200.f}, {400.f, 400.f, 400.f}, 3));
    // Add 8 more nearby overlapping rooms to exercise Room BVH (>4 rooms).
    for(unsigned i = 0; i < 8; ++i) {
      const float off = float(i) * 40.f;
      overlapping.push_back(makeBoxRoom({off, off, off}, {off + 80.f, off + 80.f, off + 80.f}, 2));
      }

    PortalRooms::Volumes portal;
    portal.reset(asset::BspTreeType::OUTDOOR, overlapping);
    WorldData::RoomVolumes indexed(asset::BspTreeType::OUTDOOR, overlapping);
    require(portal.isIndoor({300.f, 300.f, 300.f}), "second overlapping room still found");
    SplitMix64 rng(0x12345678ULL);
    for(int i = 0; i < 500; ++i) {
      const asset::Vec3 p{rng.uniform(-20.f, 520.f), rng.uniform(-20.f, 520.f), rng.uniform(-20.f, 520.f)};
      checkAllEqual(asset::BspTreeType::OUTDOOR, overlapping, portal, indexed, p, "overlapping");
      }
  }

  // 5. Adversarial identical-centroid rooms (64) & identical-centroid triangles (128): bounded BVH depth.
  {
    std::vector<WorldData::Room> sameCenter;
    for(unsigned i = 0; i < 64; ++i) {
      const float half = 50.f + float(i) * 2.f;
      WorldData::Room r = makeBoxRoom({-half, -half, -half}, {half, half, half}, 1);
      if(i == 0) {
        // Add 32 triangles with literally identical centroid (0, 0, 0) to stress triBvh degenerate splits.
        for(unsigned t = 0; t < 32; ++t) {
          const float s = 10.f + float(t) * 0.5f;
          r.triangles.push_back(makeTri({-s, -s, 0.f}, {s, 0.f, -s}, {0.f, s, s}));
          }
        }
      sameCenter.push_back(std::move(r));
      }
    PortalRooms::Volumes portal;
    portal.reset(asset::BspTreeType::OUTDOOR, sameCenter);
    WorldData::RoomVolumes indexed(asset::BspTreeType::OUTDOOR, sameCenter);
    for(const float c : {0.f, 41.f, 45.f, 100.f, 175.f, 250.f}) {
      checkAllEqual(asset::BspTreeType::OUTDOOR, sameCenter, portal, indexed, {c, 3.f, -2.f}, "same-centroid");
      }
  }

  // 6. NaN / +/-Inf room bounds legacy semantics (never feed NaN into std::nth_element / roomBvh).
  {
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float pinf = std::numeric_limits<float>::infinity();
    std::vector<WorldData::Room> nonFiniteBounds;
    WorldData::Room nanMin = makeBoxRoom({0.f, 0.f, 0.f}, {100.f, 100.f, 100.f}, 2);
    nanMin.min.x = qnan; // legacy: point.x < NaN is false -> still tests room!
    nonFiniteBounds.push_back(nanMin);
    WorldData::Room infBounds = makeBoxRoom({300.f, 0.f, 0.f}, {400.f, 100.f, 100.f}, 2);
    infBounds.min = {-pinf, -pinf, -pinf};
    infBounds.max = {pinf, pinf, pinf};
    nonFiniteBounds.push_back(infBounds);
    for(unsigned i = 0; i < 6; ++i) {
      const float off = 1000.f + float(i) * 300.f;
      nonFiniteBounds.push_back(makeBoxRoom({off, 0.f, 0.f}, {off + 100.f, 100.f, 100.f}, 1));
      }

    PortalRooms::Volumes portal;
    portal.reset(asset::BspTreeType::OUTDOOR, nonFiniteBounds);
    WorldData::RoomVolumes indexed(asset::BspTreeType::OUTDOOR, nonFiniteBounds);
    for(const asset::Vec3& p : {
          asset::Vec3{50.f, 50.f, 50.f},
          asset::Vec3{-20.f, 50.f, 50.f},
          asset::Vec3{350.f, 50.f, 50.f},
          asset::Vec3{500.f, 50.f, 50.f},
          asset::Vec3{1050.f, 50.f, 50.f},
        }) {
      checkAllEqual(asset::BspTreeType::OUTDOOR, nonFiniteBounds, portal, indexed, p, "nan-inf-bounds");
      }
    require(portal.isIndoor({50.f, 50.f, 50.f}), "NaN min.x room still matches legacy interior");
    require(portal.isIndoor({350.f, 50.f, 50.f}), "+/-Inf bounds room still matches legacy interior");
    require(!portal.isIndoor({-20.f, 50.f, 50.f}), "outside NaN-bound room triangles stays outdoor");
  }

  // 7. Conservative triangle BVH parity: 1e-7 edge grazing outside geometric AABB, large coords, ray-2 tie.
  {
    // Build a BVH room (>16 tris) with a triangle on x=1000, y in [0,1000], z in [0,1000] plus a backing
    // box so ray 1 hits too; shoot ray 0 at (1000, -5e-5, 500) where u = -5e-8 > -1e-7 (strictly outside
    // the triangle's geometric vertex AABB y>=0, accepted by Möller–Trumbore).
    WorldData::Room grazeSheet;
    grazeSheet.min = {-200.f, -200.f, -200.f};
    grazeSheet.max = {1200.f, 1200.f, 1200.f};
    grazeSheet.triangles.push_back(makeTri({1000.f, 0.f, 400.f}, {1000.f, 1000.f, 400.f}, {1000.f, 0.f, 1000.f}));
    // Add a subdivided patch (>16 tris total -> triBvh active) that ray 1 hits from grazeOrigin,
    // while ray 2 misses both (so indoor==true iff triBvh preserves the u=-5e-8 hit outside y>=0).
    for(unsigned i = 0; i < 3; ++i) {
      for(unsigned j = 0; j < 3; ++j) {
        const float y0 = -150.f + float(i) * 200.f, y1 = y0 + 200.f;
        const float z0 = 200.f + float(j) * 200.f, z1 = z0 + 200.f;
        addQuad(grazeSheet.triangles, {800.f, y0, z0}, {800.f, y1, z0}, {800.f, y1, z1}, {800.f, y0, z1});
        }
      }
    const asset::Vec3 grazeOrigin{1000.f - 100.f * .371f, -5.e-5f - 100.f * .529f, 500.f - 100.f * .763f};

    // Large-coordinate rooms (1e6–3e6 cm) with subdivided BVH faces (>16 tris).
    WorldData::Room big = makeBoxRoom({1000000.f, 2000000.f, -3000000.f},
                                      {1002000.f, 2002000.f, -2998000.f}, 3);
    WorldData::Room grazeBox = makeBoxRoom({0.f, 0.f, 0.f}, {1000.f, 1000.f, 1000.f}, 2);
    const std::vector<WorldData::Room> edgeRooms{grazeSheet, big, grazeBox};
    PortalRooms::Volumes portal;
    portal.reset(asset::BspTreeType::OUTDOOR, edgeRooms);
    WorldData::RoomVolumes indexed(asset::BspTreeType::OUTDOOR, edgeRooms);

    checkAllEqual(asset::BspTreeType::OUTDOOR, edgeRooms, portal, indexed, grazeOrigin, "bvh-1e-7-graze");
    require(portal.isIndoor({grazeOrigin.x, grazeOrigin.y, grazeOrigin.z}),
            "conservative triBvh preserves u=-5e-8 grazing hit outside geometric AABB");
    for(const float eps : {-1.e-4f, -1.e-5f, 0.f, 1.e-5f, 1.e-4f, 1.f}) {
      checkAllEqual(asset::BspTreeType::OUTDOOR, edgeRooms, portal, indexed,
                    {500.f + eps, 500.f + eps, 500.f}, "edge-graze");
      checkAllEqual(asset::BspTreeType::OUTDOOR, edgeRooms, portal, indexed,
                    {1000.f + eps, 500.f, 500.f}, "face-graze");
      checkAllEqual(asset::BspTreeType::OUTDOOR, edgeRooms, portal, indexed,
                    {1001000.f + eps, 2001000.f, -2999000.f}, "large-coord-mid");
      checkAllEqual(asset::BspTreeType::OUTDOOR, edgeRooms, portal, indexed,
                    {1000000.f + eps, 2000000.f + eps, -3000000.f + eps}, "large-coord-corner");
      }
    SplitMix64 rng(0x55AA3311ULL);
    for(int i = 0; i < 400; ++i) {
      const asset::Vec3 p{
        rng.uniform(999900.f, 1002100.f),
        rng.uniform(1999900.f, 2002100.f),
        rng.uniform(-3000100.f, -2997900.f)
      };
      checkAllEqual(asset::BspTreeType::OUTDOOR, edgeRooms, portal, indexed, p, "large-coord-rand");
      }

    // Ray-2 tie-breaker path through triBvh: +X wall hit by ray 0 (+0.371) and ray 2 (+0.227), missed by ray 1.
    WorldData::Room tieRoom;
    tieRoom.min = {-200.f, -200.f, -200.f};
    tieRoom.max = {200.f, 200.f, 200.f};
    for(unsigned i = 0; i < 3; ++i) {
      for(unsigned j = 0; j < 3; ++j) {
        const float y0 = -200.f + float(i) * (400.f / 3.f), y1 = -200.f + float(i + 1) * (400.f / 3.f);
        const float z0 = -200.f + float(j) * (400.f / 3.f), z1 = -200.f + float(j + 1) * (400.f / 3.f);
        addQuad(tieRoom.triangles, {40.f, y0, z0}, {40.f, y1, z0}, {40.f, y1, z1}, {40.f, y0, z1});
        }
      }
    const std::vector<WorldData::Room> tieRooms{tieRoom};
    PortalRooms::Volumes tiePortal;
    tiePortal.reset(asset::BspTreeType::OUTDOOR, tieRooms);
    WorldData::RoomVolumes tieIndexed(asset::BspTreeType::OUTDOOR, tieRooms);
    checkAllEqual(asset::BspTreeType::OUTDOOR, tieRooms, tiePortal, tieIndexed, {0.f, 0.f, 0.f}, "ray2-tie-hit");
    checkAllEqual(asset::BspTreeType::OUTDOOR, tieRooms, tiePortal, tieIndexed, {0.f, 0.f, -150.f}, "ray2-tie-miss");
    require(tiePortal.isIndoor({0.f, 0.f, 0.f}), "ray-2 tie-breaker resolves inside==2 via BVH");
    require(!tiePortal.isIndoor({0.f, 0.f, -150.f}), "ray-2 tie-breaker resolves inside==1 (false) via BVH");
  }
  }

std::vector<WorldData::Room> makeCityRooms(size_t count) {
  std::vector<WorldData::Room> rooms;
  rooms.reserve(count);
  SplitMix64 rng(0xC0FFEE1234ULL);
  for(size_t i = 0; i < count; ++i) {
    if(i % 13 == 0) {
      // Interleave empty sectors like real Gothic BSP trees.
      rooms.push_back({{0.f, 0.f, 0.f}, {100.f, 100.f, 100.f}, {}});
      continue;
      }
    const float gx = float(i % 16) * 900.f;
    const float gz = float((i / 16) % 16) * 900.f;
    const float gy = float(i / 256) * 400.f + rng.uniform(0.f, 250.f);
    const float sx = rng.uniform(220.f, 520.f);
    const float sy = rng.uniform(200.f, 360.f);
    const float sz = rng.uniform(220.f, 520.f);
    const unsigned subdiv = (i % 3 == 0) ? 3u : 1u; // mix of 108-tri BVH rooms and 12-tri linear rooms
    rooms.push_back(makeBoxRoom({gx, gy, gz}, {gx + sx, gy + sy, gz + sz}, subdiv));
    }
  return rooms;
  }

void testCityParityAndZeroAllocs() {
  const auto rooms = makeCityRooms(120);
  PortalRooms::Volumes portal;
  portal.reset(asset::BspTreeType::OUTDOOR, rooms);
  WorldData::RoomVolumes indexed(asset::BspTreeType::OUTDOOR, rooms);

  // Build 3,000 queries: indoor centers, AABB boundaries, grazing edges, and outdoor gaps.
  std::vector<asset::Vec3> queries;
  queries.reserve(3000);
  SplitMix64 rng(0xBEEF42ULL);
  for(const auto& r : rooms) {
    if(r.triangles.empty()) continue;
    const asset::Vec3 mid{(r.min.x + r.max.x) * 0.5f, (r.min.y + r.max.y) * 0.5f, (r.min.z + r.max.z) * 0.5f};
    queries.push_back(mid);
    queries.push_back(r.min);
    queries.push_back(r.max);
    queries.push_back({r.min.x + 1.f, mid.y, mid.z});
    queries.push_back({r.max.x + 1.f, mid.y, mid.z});
    queries.push_back({mid.x, r.max.y + 50.f, mid.z}); // above roof
    }
  while(queries.size() < 3000) {
    queries.push_back({rng.uniform(-200.f, 15000.f), rng.uniform(-100.f, 700.f), rng.uniform(-200.f, 15000.f)});
    }

  size_t indoorHits = 0;
  for(const auto& p : queries) {
    checkAllEqual(asset::BspTreeType::OUTDOOR, rooms, portal, indexed, p, "city");
    if(portal.isIndoor({p.x, p.y, p.z}))
      ++indoorHits;
    }
  require(indoorHits > 100 && indoorHits < queries.size(), "city query set mixes indoor and outdoor points");

  // 0-allocation steady-query invariant on PortalRooms::Volumes::isIndoor and WorldData::isIndoor.
  if(kCanCountAllocs) {
    uint64_t allocs = 0, bytes = 0;
    size_t acc = 0;
    {
      ScopedAllocCounter counter(allocs, bytes);
      for(const auto& p : queries)
        acc += portal.isIndoor({p.x, p.y, p.z}) ? 1u : 0u;
    }
    require(acc == indoorHits, "steady query indoor count matches");
    require(allocs == 0 && bytes == 0,
            "PortalRooms::Volumes::isIndoor must perform 0 heap allocs (got " +
            std::to_string(allocs) + " allocs, " + std::to_string(bytes) + " bytes)");

    uint64_t statelessAllocs = 0, statelessBytes = 0;
    size_t statelessAcc = 0;
    {
      ScopedAllocCounter counter(statelessAllocs, statelessBytes);
      for(size_t i = 0; i < 300; ++i)
        statelessAcc += WorldData::isIndoor(asset::BspTreeType::OUTDOOR, rooms, queries[i]) ? 1u : 0u;
    }
    require(statelessAcc > 0, "stateless sample includes indoor hits");
    require(statelessAllocs == 0 && statelessBytes == 0,
            "WorldData::isIndoor must perform 0 heap allocs for <=64 hits (got " +
            std::to_string(statelessAllocs) + ")");
    }
  }

void testWorldDataCompare() {
  WorldData::Data a;
  a.source = {"SYNTH_ROOMS.ZEN", 1234, 5678};
  a.name = "SYNTH_ROOMS.ZEN";
  a.bbox = {{-500.f, -100.f, -500.f}, {2500.f, 600.f, 2500.f}};
  a.waynet = std::make_shared<asset::WayNet>();
  a.bsp.mode = asset::BspTreeType::OUTDOOR;
  for(unsigned i = 0; i < 6; ++i) {
    asset::BspSector s;
    s.name = "ROOM_" + std::to_string(i);
    a.bsp.sectors.push_back(std::move(s));
    const float off = float(i) * 350.f;
    a.rooms.push_back(makeBoxRoom({off, 0.f, off}, {off + 250.f, 300.f, off + 250.f}, 2));
    }
  const WorldData::Data b = a;
  require(WorldData::compare(a, b).empty(), "identical WorldData::Data compares equal via RoomVolumes");
  }

void runBenchmark() {
  const auto rooms = makeCityRooms(200);
  using Clock = std::chrono::steady_clock;
  PortalRooms::Volumes portal;
  const auto buildT0 = Clock::now();
  portal.reset(asset::BspTreeType::OUTDOOR, rooms);
  const double buildMs = std::chrono::duration<double, std::milli>(Clock::now() - buildT0).count();

  std::vector<asset::Vec3> queries;
  queries.reserve(10000);
  SplitMix64 rng(0x987654321ULL);
  for(size_t i = 0; i < 10000; ++i) {
    if(i % 2 == 0) {
      const auto& r = rooms[(i / 2) % rooms.size()];
      if(!r.triangles.empty()) {
        queries.push_back({
          rng.uniform(r.min.x - 10.f, r.max.x + 10.f),
          rng.uniform(r.min.y - 10.f, r.max.y + 10.f),
          rng.uniform(r.min.z - 10.f, r.max.z + 10.f)
        });
        continue;
        }
      }
    queries.push_back({rng.uniform(-200.f, 15000.f), rng.uniform(-100.f, 700.f), rng.uniform(-200.f, 15000.f)});
    }

  auto benchBase = [&]() -> std::pair<double, size_t> {
    const auto t0 = Clock::now();
    size_t hits = 0;
    for(const auto& p : queries)
      hits += Baseline::isIndoor(asset::BspTreeType::OUTDOOR, rooms, p) ? 1u : 0u;
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    return {ms, hits};
    };
  auto benchOpt = [&]() -> std::pair<double, size_t> {
    const auto t0 = Clock::now();
    size_t hits = 0;
    for(const auto& p : queries)
      hits += portal.isIndoor({p.x, p.y, p.z}) ? 1u : 0u;
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    return {ms, hits};
    };

  // Paired A/B/B/A measurement
  const auto [a1, ha1] = benchBase();
  const auto [b1, hb1] = benchOpt();
  const auto [b2, hb2] = benchOpt();
  const auto [a2, ha2] = benchBase();
  require(ha1 == hb1 && hb1 == hb2 && hb2 == ha2, "benchmark indoor hit counts match exactly");
  const double baseMs = 0.5 * (a1 + a2);
  const double optMs = 0.5 * (b1 + b2);
  const size_t memBytes = portal.memoryBytes();
  const double bytesPerTri = portal.triangleCount() > 0
                               ? double(memBytes) / double(portal.triangleCount())
                               : 0.;
  std::printf("portalrooms-contract: 200 rooms (%zu active, %zu tris), build=%.2f ms, "
              "mem=%zu B (%.1f B/tri) | %zu queries (%zu indoor): baseline=%.2f ms, opt=%.2f ms (%.1fx)\n",
              portal.roomCount(), portal.triangleCount(), buildMs, memBytes, bytesPerTri,
              queries.size(), ha1, baseMs, optMs, optMs > 0. ? (baseMs / optMs) : 0.);
  }

} // namespace

int main() {
  testEdgeAndDegenerateCases();
  testCityParityAndZeroAllocs();
  testWorldDataCompare();
  runBenchmark();
  std::printf("portalrooms-contract: PASS\n");
  return 0;
  }
