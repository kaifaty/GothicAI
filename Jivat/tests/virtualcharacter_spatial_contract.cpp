// Headless CPU-only contract test for #2712 (Local Spatial VirtualCharacter Rest Tracking &
// Face-Polygon FloorHitCache Walking Raycast Elimination):
//   - Large-scale active rigid bodies (48 > 32 and 300 > 256) in Zone A + 64 distant stationary
//     VirtualCharacters in Zone B + 8 walking NpcItems in Zone C:
//       * Zone B characters keep staticRestValid == true, 0 global characterStaticEpoch bumps,
//         virtualExtendedUpdates == 0 (all hits via virtualRestHits), and bit-identical
//         (std::bit_cast<uint32_t>) position/groundNormal/grounded vs full ExtendedUpdate oracle
//       * Dynamic C_Item / C_Fragment / C_Ragdoll spawn & removal in Zone A preserves Zone B rest
//   - Local invalidation & throttled character edge cases:
//       * Active body overlapping staticRestBounds invalidates ONLY that character, bit-identical to oracle
//       * Throttled character skipping 10 ticks while body crosses its bounds and sleeps
//         (activeRigidBodyCount == 0) catches crossing via MovedCellGrid
//       * Vertical separation (+10 m in same XZ cell) does NOT falsely invalidate character at Y = 0
//       * Teleport (setObjMatrix > 4 m & setPosition) and active C_Ragdoll parts invalidate only
//         overlapping characters without wiping distant or intermediate-chord ones
//       * MaxMovedCells (> 4096) pruning reclaims old cells cleanly when staticRestSeq advances,
//         and falls back safely when unrefreshed characters pin > 3072 cells
//   - Global operator new ScopedAllocCounter 0-alloc steady-state invariants during tick() with
//     72 (>= 64) active rigid bodies, stationary VirtualCharacter::move(), and walking NpcItem::moveVirtual()
//   - Walking implMoveVirtual() raycast reduction (>= 90% vs 120 baseline) & bit-identical parity
//     vs completely uncached ExtendedUpdate + fresh-FloorHitCache CastRay oracle across:
//       * Flat & 30 deg / 44 deg multi-triangle sloped terrain
//       * Steep slope & cliff edge (preFall triggers on exact same frame with bit-identical safe feet)
//       * Translating & rotating kinematic C_Object platform + walking off edge
//       * Dynamic C_MovableVob crate over abyss vs over static floor
//       * FloorHitCache epoch, shape pointer, and body pose invalidation
// (zero Gothic II assets, zero GPU/window, platform-layer only).

#include "asset/modeltypes.h"
#include "asset/staticmesh.h"
#include "asset/worldmesh.h"
#include "graphics/bounds.h"
#include "graphics/mesh/hitzones.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/characterstaticgrid.h"
#include "physics/collisionworld.h"
#include "physics/collisionworld_internal.h"
#include "physics/dynamicworld.h"
#include "physics/ragdoll.h"
#include "resources.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace {

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_VCSPATIAL_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_VCSPATIAL_HAS_ASAN 1
#  else
#    define GOTHIC_VCSPATIAL_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_VCSPATIAL_HAS_ASAN 0
#endif

constexpr bool kAllocCountingEnabled = (GOTHIC_VCSPATIAL_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_VCSPATIAL_HAS_ASAN
void* trackedMallocNoThrow(std::size_t size) noexcept {
  if(size == 0)
    size = 1;
  void* p = std::malloc(size);
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += static_cast<uint64_t>(size);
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
  void* p = nullptr;
#if defined(_WIN32)
  p = _aligned_malloc(size, align);
#else
  const std::size_t rounded = ((size + align - 1u) / align) * align;
  p = std::aligned_alloc(align, rounded);
#endif
  if(p != nullptr && g_allocTracker.active) {
    ++g_allocTracker.count;
    g_allocTracker.bytes += static_cast<uint64_t>(size);
    }
  return p;
  }

void* trackedAlignedMalloc(std::size_t size, std::align_val_t al) {
  void* p = trackedAlignedMallocNoThrow(size, al);
  if(p == nullptr)
    throw std::bad_alloc();
  return p;
  }

void trackedFree(void* p) noexcept {
  std::free(p);
  }

void trackedAlignedFree(void* p) noexcept {
#if defined(_WIN32)
  _aligned_free(p);
#else
  std::free(p);
#endif
  }
#endif

struct ScopedAllocCounter final {
  bool     prevActive = false;
  uint64_t prevCount  = 0;
  uint64_t prevBytes  = 0;

  ScopedAllocCounter() noexcept {
    prevActive = g_allocTracker.active;
    prevCount  = g_allocTracker.count;
    prevBytes  = g_allocTracker.bytes;
    g_allocTracker.active = true;
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
    }

  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = prevActive;
    g_allocTracker.count  = prevCount;
    g_allocTracker.bytes  = prevBytes;
    }

  uint64_t count() const noexcept { return g_allocTracker.count; }
  };

int g_failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

constexpr float kRadians      = 0.01745329252f;
constexpr float kMaxSlope     = 50.f * kRadians;
constexpr float kWorldHeight  = 20000.f;
constexpr uint32_t kLandscapeMask =
    (1u << DynamicWorld::C_Landscape) | (1u << DynamicWorld::C_Object) | (1u << DynamicWorld::C_MovableQuery);

uint32_t bits(float v) noexcept {
  return std::bit_cast<uint32_t>(v);
  }

bool bitEqual(float a, float b) noexcept {
  return bits(a) == bits(b);
  }

bool bitEqual(const Tempest::Vec3& a, const Tempest::Vec3& b) noexcept {
  return bitEqual(a.x, b.x) && bitEqual(a.y, b.y) && bitEqual(a.z, b.z);
  }

void checkCharacterRestBitEqual(const CollisionWorld::CharacterMoveResult& opt,
                                const CollisionWorld::CharacterMoveResult& oracle,
                                int line) {
  if(opt.grounded != oracle.grounded || !bitEqual(opt.position, oracle.position) ||
     !bitEqual(opt.groundNormal, oracle.groundNormal)) {
    std::fprintf(stderr,
                 "FAIL line %d: CharacterMoveResult mismatch grounded %d vs %d, "
                 "pos (%.9g,%.9g,%.9g) vs (%.9g,%.9g,%.9g), nrm (%.9g,%.9g,%.9g) vs (%.9g,%.9g,%.9g)\n",
                 line, int(opt.grounded), int(oracle.grounded),
                 double(opt.position.x), double(opt.position.y), double(opt.position.z),
                 double(oracle.position.x), double(oracle.position.y), double(oracle.position.z),
                 double(opt.groundNormal.x), double(opt.groundNormal.y), double(opt.groundNormal.z),
                 double(oracle.groundNormal.x), double(oracle.groundNormal.y), double(oracle.groundNormal.z));
    ++g_failCount;
    }
  }

void checkVirtualMoveBitEqual(const DynamicWorld::NpcItem::VirtualMoveResult& opt,
                              const DynamicWorld::NpcItem::VirtualMoveResult& oracle,
                              int line) {
  if(opt.grounded != oracle.grounded || opt.steep != oracle.steep ||
     opt.blocked != oracle.blocked || opt.collision.preFall != oracle.collision.preFall ||
     opt.supportMoved != oracle.supportMoved ||
     !bitEqual(opt.position, oracle.position) || !bitEqual(opt.velocity, oracle.velocity) ||
     !bitEqual(opt.groundNormal, oracle.groundNormal)) {
    std::fprintf(stderr,
                 "FAIL line %d: VirtualMoveResult mismatch g=%d/%d s=%d/%d b=%d/%d pf=%d/%d sm=%d/%d "
                 "pos=(%.9g,%.9g,%.9g)/(%.9g,%.9g,%.9g) vel=(%.9g,%.9g,%.9g)/(%.9g,%.9g,%.9g) "
                 "nrm=(%.9g,%.9g,%.9g)/(%.9g,%.9g,%.9g)\n",
                 line, int(opt.grounded), int(oracle.grounded), int(opt.steep), int(oracle.steep),
                 int(opt.blocked), int(oracle.blocked), int(opt.collision.preFall), int(oracle.collision.preFall),
                 int(opt.supportMoved), int(oracle.supportMoved),
                 double(opt.position.x), double(opt.position.y), double(opt.position.z),
                 double(oracle.position.x), double(oracle.position.y), double(oracle.position.z),
                 double(opt.velocity.x), double(opt.velocity.y), double(opt.velocity.z),
                 double(oracle.velocity.x), double(oracle.velocity.y), double(oracle.velocity.z),
                 double(opt.groundNormal.x), double(opt.groundNormal.y), double(opt.groundNormal.z),
                 double(oracle.groundNormal.x), double(oracle.groundNormal.y), double(oracle.groundNormal.z));
    ++g_failCount;
    }
  }

Tempest::Matrix4x4 at(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  return m;
  }

asset::StaticMesh makeBoxStaticMesh(const Tempest::Vec3& dimensionsCm) {
  asset::StaticMesh mesh;
  const float hx = 0.5f * dimensionsCm.x;
  const float hy = 0.5f * dimensionsCm.y;
  const float hz = 0.5f * dimensionsCm.z;
  mesh.positions = {
    {-hx, -hy, -hz}, {hx, -hy, -hz}, {hx, hy, -hz}, {-hx, hy, -hz},
    {-hx, -hy,  hz}, {hx, -hy,  hz}, {hx, hy,  hz}, {-hx, hy,  hz},
    };
  mesh.bbox = {{-hx, -hy, -hz}, {hx, hy, hz}};
  mesh.sub_meshes.resize(1);
  auto& part = mesh.sub_meshes[0];
  part.mat.group = asset::MaterialGroup::WOOD;
  for(size_t i = 0; i < mesh.positions.size(); ++i)
    part.wedges.push_back({{0.f, 1.f, 0.f}, {0.f, 0.f}, uint16_t(i)});
  part.triangles = {
    {{0, 2, 1}}, {{0, 3, 2}}, {{4, 5, 6}}, {{4, 6, 7}},
    {{0, 4, 7}}, {{0, 7, 3}}, {{1, 2, 6}}, {{1, 6, 5}},
    {{0, 1, 5}}, {{0, 5, 4}}, {{3, 7, 6}}, {{3, 6, 2}},
    };
  return mesh;
  }

asset::WorldMesh makeFlatWorldMesh(float minX, float maxX, float minZ, float maxZ, float y = 0.f) {
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].group = asset::MaterialGroup::STONE;
  mesh.vertices = {
    {minX, y, minZ}, {minX, y, maxZ}, {maxX, y, maxZ}, {maxX, y, minZ},
    };
  // Gothic CW winding (PhysicVbo swaps 1<->2 to Jolt CCW).
  mesh.polygons.vertex_indices   = {0u, 2u, 1u, 0u, 3u, 2u};
  mesh.polygons.material_indices = {0u, 0u};
  return mesh;
  }

void appendQuadToWorldMesh(asset::WorldMesh& mesh,
                           const asset::Vec3& p00, const asset::Vec3& p01,
                           const asset::Vec3& p11, const asset::Vec3& p10) {
  const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
  mesh.vertices.push_back(p00);
  mesh.vertices.push_back(p01);
  mesh.vertices.push_back(p11);
  mesh.vertices.push_back(p10);
  mesh.polygons.vertex_indices.insert(mesh.polygons.vertex_indices.end(),
                                      {base + 0u, base + 2u, base + 1u, base + 0u, base + 3u, base + 2u});
  mesh.polygons.material_indices.insert(mesh.polygons.material_indices.end(), {0u, 0u});
  }

asset::Mat4 makeTranslationMat4(float tx, float ty, float tz) {
  asset::Mat4 m;
  m.columns[0] = {1.f, 0.f, 0.f, 0.f};
  m.columns[1] = {0.f, 1.f, 0.f, 0.f};
  m.columns[2] = {0.f, 0.f, 1.f, 0.f};
  m.columns[3] = {tx, ty, tz, 1.f};
  return m;
  }

struct HumanoidRigFixture final {
  std::unique_ptr<Skeleton> skeleton;
  HitZones                  zones;

  HumanoidRigFixture() {
    asset::ModelHierarchy h{};
    h.collision_bbox = {{-25.f, 0.f, -25.f}, {25.f, 180.f, 25.f}};
    h.bbox           = h.collision_bbox;
    h.nodes = {
      {-1, "BIP01",        makeTranslationMat4(0.f, 0.f, 0.f)},
      { 0, "BIP01 PELVIS", makeTranslationMat4(0.f, 90.f, 0.f)},
      { 1, "BIP01 SPINE",  makeTranslationMat4(0.f, 35.f, 0.f)},
      { 2, "BIP01 HEAD",   makeTranslationMat4(0.f, 35.f, 0.f)},
      };
    skeleton = std::make_unique<Skeleton>(h, nullptr, "VCSPATIAL_HUMANOID");
    zones.setSkeleton(skeleton.get());
    }
  };

// Uncached oracle mirroring DynamicWorld::NpcItem::implMoveVirtual (no staticRestValid,
// fresh FloorHitCache per call -> always full ExtendedUpdate + full CastRay).
struct OracleWalker final {
  DynamicWorld&                                    world;
  std::unique_ptr<CollisionWorld::VirtualCharacter> vc;
  Tempest::Vec3                                    pos          = {};
  float                                            radius       = 25.f;
  float                                            height       = 180.f;
  float                                            groundOffset = 150.f;

  OracleWalker(DynamicWorld& w, const Tempest::Vec3& start, float r = 25.f, float h = 180.f, float gOff = 150.f)
    : world(w), pos(start), radius(r), height(h), groundOffset(gOff) {
    vc = world.collision().createVirtualCharacter(radius, height, start);
    vc->setDiagnosticsEnabled(true);
    }

  DynamicWorld::NpcItem::VirtualMoveResult step(const Tempest::Vec3& displacement, uint64_t dt,
                                                float stepHeight, float maxSlope, float mass,
                                                bool carry = false, bool limitStairAdvance = false,
                                                bool bounceOnSteepContact = false, bool standing = false) {
    DynamicWorld::NpcItem::VirtualMoveResult result;
    result.position = pos;
    const auto initial = pos;
    const Tempest::Vec3 requested = carry ? displacement : ((initial + displacement) - initial);
    auto moved = carry
        ? vc->carry(dt)
        : vc->move(requested, dt, stepHeight, maxSlope, mass, nullptr, limitStairAdvance, standing);
    if(carry && !moved.supportMoved)
      return result;
    const auto candidate = moved.position;
    const Tempest::Vec3 floorFrom(candidate.x, std::max(initial.y, candidate.y) + groundOffset + 1.f, candidate.z);
    CollisionWorld::FloorHitCache freshCache{};
    const bool preFall = !world.collision().hasFloorBelowCached(floorFrom, kWorldHeight, kLandscapeMask, freshCache);
    const auto accepted = preFall ? initial : candidate;
    if(preFall) {
      result.collision.preFall = true;
      result.collision.normal  = displacement;
      vc->setPosition(accepted);
      if(!carry) {
        const auto support = vc->move({}, 0, stepHeight, maxSlope, mass, nullptr);
        moved.groundNormal   = support.groundNormal;
        moved.groundVelocity = support.groundVelocity;
        moved.grounded       = support.grounded;
        moved.steep          = support.steep;
        }
      }
    pos = accepted;
    result.position = accepted;
    result.velocity = moved.velocity;
    const auto blocked = moved.position - accepted;
    if(blocked.quadLength() > 0.0001f) {
      const auto normal = Tempest::Vec3::normalize(blocked);
      const float into = Tempest::Vec3::dotProduct(result.velocity, normal);
      if(into > 0.f)
        result.velocity -= normal * into;
      }
    result.groundNormal       = moved.groundNormal;
    result.groundVelocity     = moved.groundVelocity;
    result.grounded           = moved.grounded;
    result.steep              = moved.steep;
    result.steepContact       = moved.steepContact;
    result.steepContactNormal = moved.steepContactNormal;
    if(Tempest::Vec3::dotProduct(moved.obstacleNormal, displacement) <
       Tempest::Vec3::dotProduct(result.obstacleNormal, displacement)) {
      result.obstacleNormal  = moved.obstacleNormal;
      result.obstacleDynamic = moved.obstacleDynamic;
      result.obstacleNpc     = nullptr;
      }
    result.blocked      = preFall;
    result.supportMoved = moved.supportMoved;
    const Tempest::Vec3 horizontal(displacement.x, 0.f, displacement.z);
    const float desiredLength = horizontal.length();
    const bool moveSkipped = std::abs(displacement.x) < 2.f && std::abs(displacement.y) < 2.f && std::abs(displacement.z) < 2.f;
    if(!moveSkipped && desiredLength > 0.1f) {
      const float advancement = Tempest::Vec3::dotProduct(accepted - initial, horizontal) / desiredLength;
      result.advancementRatio = advancement / desiredLength;
      result.blocked |= advancement <= std::max(0.1f, desiredLength * 0.1f);
      const bool steepBlocked = bounceOnSteepContact && moved.grounded && moved.steepContact &&
                                !preFall && result.advancementRatio < 0.6f;
      result.blocked |= steepBlocked;
      if(result.blocked && !preFall) {
        result.collision.landCol = true;
        result.collision.normal  = steepBlocked
            ? moved.steepContactNormal
            : Tempest::Vec3::normalize(accepted - initial - horizontal);
        }
      }
    return result;
    }
  };

} // namespace

#if !GOTHIC_VCSPATIAL_HAS_ASAN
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

void operator delete(void* p) noexcept { trackedFree(p); }
void operator delete[](void* p) noexcept { trackedFree(p); }
void operator delete(void* p, std::size_t) noexcept { trackedFree(p); }
void operator delete[](void* p, std::size_t) noexcept { trackedFree(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { trackedFree(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { trackedFree(p); }
void operator delete(void* p, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { trackedAlignedFree(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { trackedAlignedFree(p); }
#endif

namespace {

// ============================================================================
// 1. Scale Test: 48 (>32) & 300 (>256) Active Rigid Bodies + 64 Stationary + 8 Walking
// ============================================================================
void testScaleActiveBodiesAndDistantCharacters(const HumanoidRigFixture& rig, size_t activeTarget) {
  using Access = VirtualCharacterContractAccess;

  // Build synthetic multi-zone terrain:
  //   Zone A: x in [-2000, 2000], z in [-2000, 2000], y = 0 (active rigid bodies)
  //   Zone C: x in [3000, 5400],  z in [-2000, 2000] (flat + 30 deg slope + terrace for walking)
  //   Zone B: x in [7000, 11000], z in [-2000, 2000], y = 0 (64 distant stationary characters)
  asset::WorldMesh terrain;
  terrain.materials.resize(1);
  terrain.materials[0].group = asset::MaterialGroup::STONE;

  auto addGridPatch = [&](float x0, float x1, float z0, float z1, int nx, int nz, float y0, float y1) {
    const float dx = (x1 - x0) / static_cast<float>(nx);
    const float dz = (z1 - z0) / static_cast<float>(nz);
    for(int iz = 0; iz < nz; ++iz) {
      const float za = z0 + static_cast<float>(iz) * dz;
      const float zb = z0 + static_cast<float>(iz + 1) * dz;
      for(int ix = 0; ix < nx; ++ix) {
        const float xa = x0 + static_cast<float>(ix) * dx;
        const float xb = x0 + static_cast<float>(ix + 1) * dx;
        const float ya = y0 + (y1 - y0) * (static_cast<float>(ix) / static_cast<float>(nx));
        const float yb = y0 + (y1 - y0) * (static_cast<float>(ix + 1) / static_cast<float>(nx));
        appendQuadToWorldMesh(terrain, {xa, ya, za}, {xa, ya, zb}, {xb, yb, zb}, {xb, yb, za});
        }
      }
    };

  addGridPatch(-2000.f, 2000.f, -2000.f, 2000.f, 4, 4, 0.f, 0.f);
  addGridPatch(3000.f,  3800.f, -2000.f, 2000.f, 2, 4, 0.f, 0.f);
  const float slopeHeight = 800.f * std::tan(30.f * kRadians);
  addGridPatch(3800.f,  4600.f, -2000.f, 2000.f, 4, 4, 0.f, slopeHeight);
  addGridPatch(4600.f,  5400.f, -2000.f, 2000.f, 2, 4, slopeHeight, slopeHeight);
  addGridPatch(7000.f, 11000.f, -2000.f, 2000.f, 8, 8, 0.f, 0.f);

  DynamicWorld optWorld(nullptr, terrain);
  DynamicWorld oracleWorld(nullptr, terrain);

  // Spawn activeTarget rigid bodies in Zone A across C_Item, C_MovableVob, and C_Fragment.
  ProtoMesh crateProto(PackedMesh(makeBoxStaticMesh({40.f, 40.f, 40.f}), PackedMesh::PK_Visual),
                       "VCSPATIAL_CRATE.MRM");
  Bounds itemBounds;
  itemBounds.assign(std::pair(Tempest::Vec3(-15.f, -15.f, -15.f), Tempest::Vec3(15.f, 15.f, 15.f)));
  const JPH::ShapeRefC fragShape = new JPH::BoxShape(JPH::Vec3(0.3f, 0.3f, 0.3f));

  std::vector<DynamicWorld::Item>                         optItems;
  std::vector<DynamicWorld::Item>                         oracleItems;
  std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> optFrags;
  std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> oracleFrags;
  optItems.reserve(activeTarget);
  oracleItems.reserve(activeTarget);

  for(size_t i = 0; i < activeTarget; ++i) {
    const float fx = -1400.f + static_cast<float>(i % 20u) * 140.f;
    const float fz = -1400.f + static_cast<float>((i / 20u) % 20u) * 140.f;
    const float fy = 220.f + static_cast<float>(i / 400u) * 120.f;
    const auto  pose = at(fx, fy, fz);
    if(i % 3u == 0u) {
      optItems.push_back(optWorld.addDynamicObj(pose, itemBounds, asset::MaterialGroup::WOOD));
      oracleItems.push_back(oracleWorld.addDynamicObj(pose, itemBounds, asset::MaterialGroup::WOOD));
      } else if(i % 3u == 1u) {
      optItems.push_back(optWorld.addMovableVob(crateProto, "VCSPATIAL_CRATE.MRM", pose, 0.5f, true, "crate", true,
                                                static_cast<uint32_t>(1000u + i)));
      oracleItems.push_back(oracleWorld.addMovableVob(crateProto, "VCSPATIAL_CRATE.MRM", pose, 0.5f, true, "crate", true,
                                                      static_cast<uint32_t>(1000u + i)));
      } else {
      optFrags.push_back(optWorld.collision().addDynamicBody(fragShape, pose, 0.5f, 15.f, DynamicWorld::C_Fragment));
      oracleFrags.push_back(oracleWorld.collision().addDynamicBody(fragShape, pose, 0.5f, 15.f, DynamicWorld::C_Fragment));
      }
    }

  auto keepZoneAActive = [&]() {
    for(auto& item : optItems) {
      if(item.isSleeping())
        item.addImpulse({0.02f * item.mass(), 1.5f * item.mass(), 0.02f * item.mass()});
      }
    for(auto& item : oracleItems) {
      if(item.isSleeping())
        item.addImpulse({0.02f * item.mass(), 1.5f * item.mass(), 0.02f * item.mass()});
      }
    for(auto& frag : optFrags) {
      if(frag->isSleeping())
        frag->addImpulse({0.02f * frag->mass(), 1.5f * frag->mass(), 0.02f * frag->mass()});
      }
    for(auto& frag : oracleFrags) {
      if(frag->isSleeping())
        frag->addImpulse({0.02f * frag->mass(), 1.5f * frag->mass(), 0.02f * frag->mass()});
      }
    };

  // 64 distant stationary VirtualCharacters in Zone B + 8 stationary NpcItems in Zone B.
  constexpr size_t kStationaryCount = 64;
  std::vector<std::unique_ptr<CollisionWorld::VirtualCharacter>> optStationary;
  std::vector<std::unique_ptr<CollisionWorld::VirtualCharacter>> oracleStationary;
  optStationary.reserve(kStationaryCount);
  oracleStationary.reserve(kStationaryCount);

  for(size_t i = 0; i < kStationaryCount; ++i) {
    const float sx = 7600.f + static_cast<float>(i % 8u) * 320.f;
    const float sz = -1050.f + static_cast<float>(i / 8u) * 300.f;
    optStationary.push_back(optWorld.collision().createVirtualCharacter(25.f, 180.f, {sx, 0.f, sz}));
    auto refVc = oracleWorld.collision().createVirtualCharacter(25.f, 180.f, {sx, 0.f, sz});
    refVc->setDiagnosticsEnabled(true); // bypasses staticRestValid -> always full ExtendedUpdate
    oracleStationary.push_back(std::move(refVc));
    }

  constexpr size_t kWalkingCount = 8;
  std::vector<DynamicWorld::NpcItem> walkingNpcs;
  walkingNpcs.reserve(kWalkingCount);
  for(size_t i = 0; i < kWalkingCount; ++i) {
    auto npc = optWorld.addGhostObj(rig.skeleton.get());
    npc.setPosition({3500.f, 0.f, -1050.f + static_cast<float>(i) * 300.f});
    walkingNpcs.push_back(std::move(npc));
    }

  // Initial settle: establish staticRestValid on all 64 Zone B characters and initialize Zone C walkers.
  for(int settle = 0; settle < 3; ++settle) {
    keepZoneAActive();
    optWorld.tick(17);
    oracleWorld.tick(17);
    for(size_t i = 0; i < kStationaryCount; ++i) {
      optStationary[i]->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      oracleStationary[i]->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      }
    for(auto& npc : walkingNpcs)
      npc.moveVirtual({}, 17, 50.f, kMaxSlope, 80.f);
    }

  const uint64_t epochBefore = Access::characterStaticEpoch(optWorld.collision());
  for(const auto& vc : optStationary) {
    CHECK(Access::staticRestValid(*vc));
    CHECK(Access::staticRestEpoch(*vc) == epochBefore);
    }

  uint64_t totalWalkingRays  = 0;
  uint64_t totalWalkingHits  = 0;

  // Run 60 simulation ticks with >= activeTarget active rigid bodies in Zone A.
  for(int tick = 0; tick < 60; ++tick) {
    keepZoneAActive();
    optWorld.tick(17);
    oracleWorld.tick(17);

    CHECK(optWorld.collision().activeRigidBodyCount() >= activeTarget);
    CHECK(Access::characterStaticEpoch(optWorld.collision()) == epochBefore);

    Access::resetContractCounters(optWorld.collision());
    for(size_t i = 0; i < kStationaryCount; ++i) {
      const auto optRes = optStationary[i]->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      const auto refRes = oracleStationary[i]->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      CHECK(Access::staticRestValid(*optStationary[i]));
      CHECK(Access::staticRestEpoch(*optStationary[i]) == epochBefore);
      checkCharacterRestBitEqual(optRes, refRes, __LINE__);
      }
    CHECK(Access::virtualExtendedUpdates(optWorld.collision()) == 0u);
    CHECK(Access::virtualRestHits(optWorld.collision()) == kStationaryCount);

    Access::resetContractCounters(optWorld.collision());
    for(auto& npc : walkingNpcs) {
      const auto wRes = npc.moveVirtual({12.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
      CHECK(wRes.grounded);
      CHECK(!wRes.collision.preFall);
      }
    totalWalkingRays += Access::floorBelowRayCasts(optWorld.collision());
    totalWalkingHits += Access::floorBelowCacheHits(optWorld.collision());
    }

  // Walking across 60 ticks * 8 NPCs = 480 steps should have massive cache hits & huge ray reduction.
  CHECK(totalWalkingHits > totalWalkingRays * 2u);
  CHECK(totalWalkingRays <= 160u);

  // Dynamic C_Item, C_Fragment, and C_Ragdoll spawn & removal in Zone A must preserve Zone B rest.
  {
    std::vector<DynamicWorld::Item>                         spawnedItems;
    std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> spawnedFrags;
    for(int k = 0; k < 8; ++k) {
      const float x = -400.f + static_cast<float>(k) * 100.f;
      spawnedItems.push_back(optWorld.addDynamicObj(at(x, 120.f, 0.f), itemBounds, asset::MaterialGroup::WOOD));
      spawnedFrags.push_back(optWorld.collision().addDynamicBody(fragShape, at(x, 160.f, 200.f), 0.5f, 12.f,
                                                                 DynamicWorld::C_Fragment));
      }
    auto ragdoll = optWorld.createRagdoll(*rig.skeleton, rig.zones, rig.skeleton->tr.data(),
                                          rig.skeleton->nodes.size(), at(0.f, 100.f, -300.f));
    CHECK(ragdoll != nullptr && ragdoll->valid());

    for(int t = 0; t < 4; ++t) {
      optWorld.tick(17);
      CHECK(Access::characterStaticEpoch(optWorld.collision()) == epochBefore);
      Access::resetContractCounters(optWorld.collision());
      for(const auto& vc : optStationary) {
        vc->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
        CHECK(Access::staticRestValid(*vc));
        }
      CHECK(Access::virtualExtendedUpdates(optWorld.collision()) == 0u);
      CHECK(Access::virtualRestHits(optWorld.collision()) == kStationaryCount);
      }

    // Remove all dynamically spawned bodies in Zone A.
    ragdoll.reset();
    spawnedFrags.clear();
    spawnedItems.clear();
    optWorld.tick(17);

    CHECK(Access::characterStaticEpoch(optWorld.collision()) == epochBefore);
    Access::resetContractCounters(optWorld.collision());
    for(const auto& vc : optStationary) {
      vc->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      CHECK(Access::staticRestValid(*vc));
      }
    CHECK(Access::virtualExtendedUpdates(optWorld.collision()) == 0u);
    CHECK(Access::virtualRestHits(optWorld.collision()) == kStationaryCount);
  }

  std::printf("Scale active=%zu: 60 ticks Zone B restHits=64/64 (0 ExtendedUpdates), "
              "Zone C walking rays=%llu hits=%llu\n",
              activeTarget, static_cast<unsigned long long>(totalWalkingRays),
              static_cast<unsigned long long>(totalWalkingHits));
  }

// ============================================================================
// 2. Local Invalidation & Throttled Character Edge Cases
// ============================================================================
void testLocalInvalidationAndThrottledEdgeCases(const HumanoidRigFixture& rig) {
  using Access = VirtualCharacterContractAccess;
  const auto mesh = makeFlatWorldMesh(-4000.f, 40000.f, -2000.f, 12000.f, 0.f);

  // 2a. Active body entering/overlapping staticRestBounds invalidates ONLY that character, bit-identical to oracle.
  {
    DynamicWorld optWorld(nullptr, mesh);
    DynamicWorld oracleWorld(nullptr, mesh);

    auto optTarget  = optWorld.collision().createVirtualCharacter(25.f, 180.f, {0.f, 0.f, 0.f});
    auto optDistant = optWorld.collision().createVirtualCharacter(25.f, 180.f, {3000.f, 0.f, 0.f});

    auto refTarget  = oracleWorld.collision().createVirtualCharacter(25.f, 180.f, {0.f, 0.f, 0.f});
    auto refDistant = oracleWorld.collision().createVirtualCharacter(25.f, 180.f, {3000.f, 0.f, 0.f});
    refTarget->setDiagnosticsEnabled(true);
    refDistant->setDiagnosticsEnabled(true);

    for(int s = 0; s < 3; ++s) {
      optWorld.tick(17);
      oracleWorld.tick(17);
      optTarget->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      optDistant->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      refTarget->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      refDistant->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      }
    CHECK(Access::staticRestValid(*optTarget));
    CHECK(Access::staticRestValid(*optDistant));

    const JPH::ShapeRefC box = new JPH::BoxShape(JPH::Vec3(0.3f, 0.3f, 0.3f));
    auto optMover = optWorld.collision().addDynamicBody(box, at(-120.f, 30.f, 0.f), 0.1f, 80.f, DynamicWorld::C_MovableVob);
    auto refMover = oracleWorld.collision().addDynamicBody(box, at(-120.f, 30.f, 0.f), 0.1f, 80.f, DynamicWorld::C_MovableVob);
    optMover->setVelocity({350.f, 0.f, 0.f}, {});
    refMover->setVelocity({350.f, 0.f, 0.f}, {});

    bool observedTargetInvalidated = false;
    for(int t = 0; t < 35; ++t) {
      optWorld.tick(17);
      oracleWorld.tick(17);

      Access::resetContractCounters(optWorld.collision());
      const auto optDRes = optDistant->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      const auto refDRes = refDistant->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      CHECK(Access::staticRestValid(*optDistant));
      CHECK(Access::virtualExtendedUpdates(optWorld.collision()) == 0u);
      CHECK(Access::virtualRestHits(optWorld.collision()) == 1u);
      checkCharacterRestBitEqual(optDRes, refDRes, __LINE__);

      Access::resetContractCounters(optWorld.collision());
      const auto optTRes = optTarget->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      const auto refTRes = refTarget->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      if(Access::virtualExtendedUpdates(optWorld.collision()) > 0u)
        observedTargetInvalidated = true;
      checkCharacterRestBitEqual(optTRes, refTRes, __LINE__);
      }
    CHECK(observedTargetInvalidated);
  }

  // 2b. Throttled character (skips 10 ticks while dynamic body traverses its bounds and goes to sleep so activeCount == 0).
  {
    CollisionWorld world;
    auto floor = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(40.f, 0.5f, 40.f)),
                                        at(0.f, -50.f, 0.f), 0.7f, DynamicWorld::C_Landscape);
    auto throttled = world.createVirtualCharacter(25.f, 180.f, {0.f, 0.f, 0.f});
    auto distant   = world.createVirtualCharacter(25.f, 180.f, {3000.f, 0.f, 0.f});
    for(int s = 0; s < 3; ++s) {
      world.tick(17);
      throttled->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      distant->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      }
    CHECK(Access::staticRestValid(*throttled));
    CHECK(Access::staticRestValid(*distant));
    const uint64_t epochBefore = Access::characterStaticEpoch(world);

    auto mover = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.3f, 0.3f, 0.3f)),
                                      at(-150.f, 30.f, 0.f), 0.1f, 40.f, DynamicWorld::C_Item);
    mover->setVelocity({220.f, 0.f, 0.f}, {});
    // Throttled character skips 10 ticks while mover crosses (0, 30, 0).
    for(int t = 0; t < 10; ++t)
      world.tick(17);
    // Put mover to sleep away from (0, 0, 0) so activeRigidBodyCount == 0 when throttled wakes up.
    mover->restoreTransform(at(400.f, 30.f, 0.f), true);
    world.tick(17);
    CHECK(world.activeRigidBodyCount() == 0u);
    CHECK(Access::characterStaticEpoch(world) == epochBefore);

    Access::resetContractCounters(world);
    distant->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::staticRestValid(*distant));
    CHECK(Access::virtualRestHits(world) == 1u && Access::virtualExtendedUpdates(world) == 0u);

    Access::resetContractCounters(world);
    throttled->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::virtualExtendedUpdates(world) == 1u);
    CHECK(Access::virtualRestHits(world) == 0u);
  }

  // 2c. Vertical separation (+10 m in same XZ cell) does NOT falsely invalidate character at Y = 0.
  {
    CollisionWorld world;
    auto floor = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(20.f, 0.5f, 20.f)),
                                        at(0.f, -50.f, 0.f), 0.7f, DynamicWorld::C_Landscape);
    auto shelf = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(3.f, 0.1f, 3.f)),
                                        at(0.f, 980.f, 0.f), 0.7f, DynamicWorld::C_Object);
    auto vc    = world.createVirtualCharacter(25.f, 180.f, {0.f, 0.f, 0.f});
    for(int s = 0; s < 3; ++s) {
      world.tick(17);
      vc->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      }
    CHECK(Access::staticRestValid(*vc));

    auto upperBody = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.3f, 0.3f, 0.3f)),
                                          at(0.f, 1060.f, 0.f), 0.7f, 20.f, DynamicWorld::C_Item);
    for(int t = 0; t < 20; ++t) {
      world.tick(17);
      Access::resetContractCounters(world);
      vc->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      CHECK(Access::staticRestValid(*vc));
      CHECK(Access::virtualExtendedUpdates(world) == 0u);
      CHECK(Access::virtualRestHits(world) == 1u);
      }
    CHECK(upperBody->position().y > 990.f);
  }

  // 2d. Teleport (setObjMatrix > 4 m & setPosition) & active C_Ragdoll parts.
  {
    CollisionWorld world;
    auto floor = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(80.f, 0.5f, 20.f)),
                                        at(0.f, -50.f, 0.f), 0.7f, DynamicWorld::C_Landscape);
    auto charA   = world.createVirtualCharacter(25.f, 180.f, {0.f, 0.f, 0.f});
    auto charMid = world.createVirtualCharacter(25.f, 180.f, {-1000.f, 0.f, 0.f});
    auto charFar = world.createVirtualCharacter(25.f, 180.f, {3000.f, 0.f, 0.f});

    auto mover = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(0.4f, 0.4f, 0.4f)),
                                        at(-2000.f, 50.f, 0.f), 0.7f, DynamicWorld::C_Object, true);
    for(int s = 0; s < 3; ++s) {
      world.tick(17);
      charA->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      charMid->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      charFar->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      }
    CHECK(Access::staticRestValid(*charA));
    CHECK(Access::staticRestValid(*charMid));
    CHECK(Access::staticRestValid(*charFar));

    // Teleport 20 m from x=-2000 to x=0 across charMid (-1000) onto charA (0).
    mover->setObjMatrix(at(0.f, 50.f, 0.f));
    Access::resetContractCounters(world);
    charFar->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    charMid->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::staticRestValid(*charFar));
    CHECK(Access::staticRestValid(*charMid));
    CHECK(Access::virtualExtendedUpdates(world) == 0u);
    CHECK(Access::virtualRestHits(world) == 2u);

    Access::resetContractCounters(world);
    charA->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::virtualExtendedUpdates(world) == 1u);

    // Move mover away and re-settle charA, then test setPosition() teleport onto charA.
    mover->setObjMatrix(at(5000.f, 50.f, 0.f));
    for(int s = 0; s < 2; ++s)
      charA->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::staticRestValid(*charA));

    mover->setPosition({0.f, 50.f, 0.f});
    Access::resetContractCounters(world);
    charFar->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::staticRestValid(*charFar));
    CHECK(Access::virtualExtendedUpdates(world) == 0u);
    Access::resetContractCounters(world);
    charA->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::virtualExtendedUpdates(world) == 1u);

    // Move mover away, re-settle charA, then spawn an active C_Ragdoll overlapping charA.
    mover->setPosition({5000.f, 50.f, 0.f});
    for(int s = 0; s < 2; ++s)
      charA->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::staticRestValid(*charA));
    CHECK(Access::staticRestValid(*charFar));
    const uint64_t epochBefore = Access::characterStaticEpoch(world);

    auto ragdoll = world.createRagdoll(*rig.skeleton, rig.zones, rig.skeleton->tr.data(),
                                       rig.skeleton->nodes.size(), at(0.f, 100.f, 0.f));
    CHECK(ragdoll != nullptr && ragdoll->valid());
    world.tick(17);
    CHECK(Access::characterStaticEpoch(world) == epochBefore);

    Access::resetContractCounters(world);
    charFar->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::staticRestValid(*charFar));
    CHECK(Access::virtualExtendedUpdates(world) == 0u);
    Access::resetContractCounters(world);
    charA->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::virtualExtendedUpdates(world) == 1u);
  }

  // 2e. MaxMovedCells (> 4096) pruning & overflow fallback.
  {
    CollisionWorld world;
    auto floor = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(300.f, 0.5f, 300.f)),
                                        at(15000.f, -50.f, 5000.f), 0.7f, DynamicWorld::C_Landscape);
    auto charRest = world.createVirtualCharacter(25.f, 180.f, {0.f, 0.f, 0.f});
    for(int s = 0; s < 3; ++s) {
      world.tick(17);
      charRest->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      }
    CHECK(Access::staticRestValid(*charRest));

    auto mover = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(0.4f, 0.4f, 0.4f)),
                                        at(2000.f, 50.f, 0.f), 0.7f, DynamicWorld::C_Object, true);
    const uint64_t epochStart = Access::characterStaticEpoch(world);

    // Phase A: tick charRest on its stationary fast path every 1000 cell moves so
    // staticRestSeq advances via fast-path hit and prune(minLiveSeq) reclaims old cells
    // cleanly below MaxMovedCells without bumping characterStaticEpoch.
    for(int step = 0; step < 6000; ++step) {
      const float x = 2000.f + static_cast<float>(step % 150) * 220.f;
      const float z = static_cast<float>(step / 150) * 220.f;
      mover->setObjMatrix(at(x, 50.f, z));
      CHECK(Access::movedGridCells(world) <= MovedCellGrid::MaxMovedCells);
      if(step > 0 && (step % 1000) == 0) {
        Access::resetContractCounters(world);
        charRest->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
        CHECK(Access::staticRestValid(*charRest));
        CHECK(Access::virtualRestHits(world) == 1u);
        CHECK(Access::virtualExtendedUpdates(world) == 0u);
        }
      }
    CHECK(Access::characterStaticEpoch(world) == epochStart);

    // Phase B: leave charRest's staticRestSeq unrefreshed across > 4096 new cells ->
    // pruning leaves > 3072 live cells, triggering safe epoch fallback & clearing movedGridCells.
    for(int step = 0; step < 5000; ++step) {
      const float x = 2000.f + static_cast<float>(step % 150) * 220.f;
      const float z = 10000.f + static_cast<float>(step / 150) * 220.f;
      mover->setObjMatrix(at(x, 50.f, z));
      }
    CHECK(Access::characterStaticEpoch(world) > epochStart);
    CHECK(Access::movedGridCells(world) <= MovedCellGrid::MaxMovedCells);
    charRest->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    CHECK(Access::staticRestValid(*charRest));
  }

  std::puts("Local invalidation, throttled crossing, vertical separation, teleports, ragdoll, and pruning passed");
  }

// ============================================================================
// 3. Zero Steady-State Heap Allocations (ScopedAllocCounter)
// ============================================================================
void testZeroSteadyStateHeapAllocs(const HumanoidRigFixture& rig) {
  using Access = VirtualCharacterContractAccess;
  const auto mesh = makeFlatWorldMesh(-2000.f, 10000.f, -2000.f, 2000.f, 0.f);
  DynamicWorld world(nullptr, mesh);

  // 72 (>= 64) active rigid bodies falling in Zone A free air (high Y -> zero contact/noise allocs).
  constexpr size_t kActiveCount = 72;
  Bounds itemBounds;
  itemBounds.assign(std::pair(Tempest::Vec3(-15.f, -15.f, -15.f), Tempest::Vec3(15.f, 15.f, 15.f)));
  std::vector<DynamicWorld::Item> activeItems;
  activeItems.reserve(kActiveCount);
  for(size_t i = 0; i < kActiveCount; ++i) {
    const float fx = -1000.f + static_cast<float>(i % 12u) * 160.f;
    const float fz = -600.f + static_cast<float>(i / 12u) * 200.f;
    activeItems.push_back(world.addDynamicObj(at(fx, 15000.f, fz), itemBounds, asset::MaterialGroup::WOOD));
    }

  // 16 stationary VirtualCharacters in Zone B.
  constexpr size_t kStatCount = 16;
  std::vector<std::unique_ptr<CollisionWorld::VirtualCharacter>> statChars;
  statChars.reserve(kStatCount);
  for(size_t i = 0; i < kStatCount; ++i)
    statChars.push_back(world.collision().createVirtualCharacter(25.f, 180.f, {7000.f + static_cast<float>(i) * 150.f, 0.f, 0.f}));

  // 4 walking NpcItems in Zone C.
  constexpr size_t kWalkCount = 4;
  std::vector<DynamicWorld::NpcItem> walkNpcs;
  walkNpcs.reserve(kWalkCount);
  for(size_t i = 0; i < kWalkCount; ++i) {
    auto npc = world.addGhostObj(rig.skeleton.get());
    npc.setPosition({3000.f, 0.f, -450.f + static_cast<float>(i) * 300.f});
    walkNpcs.push_back(std::move(npc));
    }

  // Warmup: let stationary characters settle, walkers create VirtualCharacters & FloorHitCache,
  // and CollisionWorld scratch buffers + spatial grids reach steady capacity.
  for(int w = 0; w < 15; ++w) {
    world.tick(17);
    for(auto& vc : statChars)
      vc->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
    for(auto& npc : walkNpcs)
      npc.moveVirtual({4.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
    }

  CHECK(world.collision().activeRigidBodyCount() >= 64u);
  for(const auto& vc : statChars)
    CHECK(Access::staticRestValid(*vc));

  Access::resetContractCounters(world.collision());
  if(kAllocCountingEnabled) {
    ScopedAllocCounter ac;
    for(int step = 0; step < 10; ++step) {
      world.tick(17);
      for(auto& vc : statChars)
        vc->move({}, 17, 50.f, kMaxSlope, 80.f, nullptr);
      for(auto& npc : walkNpcs)
        npc.moveVirtual({4.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
      }
    CHECK(ac.count() == 0u);
    }
  CHECK(world.collision().activeRigidBodyCount() >= 64u);
  CHECK(Access::virtualRestHits(world.collision()) == 10u * kStatCount);
  CHECK(Access::floorBelowRayCasts(world.collision()) <= 4u);
  std::puts("Steady-state 0-alloc invariant (tick + stationary VirtualCharacter + walking NpcItem) passed");
  }

// ============================================================================
// 4. Walking implMoveVirtual() Raycast Reduction & Zero Behavioral Divergence
// ============================================================================
void testWalkingFlatAndSlopes(const HumanoidRigFixture& rig) {
  using Access = VirtualCharacterContractAccess;

  // Multi-triangle terrain: flat entry, 30 deg slope, flat terrace, 44 deg slope, flat landing.
  asset::WorldMesh terrain;
  terrain.materials.resize(1);
  terrain.materials[0].group = asset::MaterialGroup::STONE;

  auto addSubdividedStrip = [&](float x0, float x1, float y0, float y1, int nx, int nz) {
    const float dx = (x1 - x0) / static_cast<float>(nx);
    const float dz = 2000.f / static_cast<float>(nz);
    for(int iz = 0; iz < nz; ++iz) {
      const float za = -1000.f + static_cast<float>(iz) * dz;
      const float zb = -1000.f + static_cast<float>(iz + 1) * dz;
      for(int ix = 0; ix < nx; ++ix) {
        const float xa = x0 + static_cast<float>(ix) * dx;
        const float xb = x0 + static_cast<float>(ix + 1) * dx;
        const float ya = y0 + (y1 - y0) * (static_cast<float>(ix) / static_cast<float>(nx));
        const float yb = y0 + (y1 - y0) * (static_cast<float>(ix + 1) / static_cast<float>(nx));
        appendQuadToWorldMesh(terrain, {xa, ya, za}, {xa, ya, zb}, {xb, yb, zb}, {xb, yb, za});
        }
      }
    };

  const float y30 = 400.f * std::tan(30.f * kRadians);
  const float y44 = y30 + 400.f * std::tan(44.f * kRadians);
  addSubdividedStrip(-400.f,  100.f, 0.f, 0.f,  4, 4);
  addSubdividedStrip( 100.f,  500.f, 0.f, y30,  4, 4);
  addSubdividedStrip( 500.f,  800.f, y30, y30,  3, 4);
  addSubdividedStrip( 800.f, 1200.f, y30, y44,  4, 4);
  addSubdividedStrip(1200.f, 1800.f, y44, y44,  4, 4);

  DynamicWorld optWorld(nullptr, terrain);
  DynamicWorld oracleWorld(nullptr, terrain);

  const Tempest::Vec3 start{-300.f, 0.f, -200.f};
  auto optNpc = optWorld.addGhostObj(rig.skeleton.get());
  optNpc.setPosition(start);
  CHECK(std::abs(optNpc.capsuleRadius() - 25.f) < 1e-4f);
  CHECK(std::abs(optNpc.groundOffset() - 150.f) < 1e-4f);

  OracleWalker oracle(oracleWorld, start);

  // Settle step 0.
  checkVirtualMoveBitEqual(optNpc.moveVirtual({}, 17, 50.f, kMaxSlope, 80.f),
                           oracle.step({}, 17, 50.f, kMaxSlope, 80.f), __LINE__);

  Access::resetContractCounters(optWorld.collision());
  constexpr int kSteps = 120;
  for(int step = 0; step < kSteps; ++step) {
    const Tempest::Vec3 disp{13.f, 0.f, 3.f};
    const auto optRes = optNpc.moveVirtual(disp, 17, 50.f, kMaxSlope, 80.f);
    const auto refRes = oracle.step(disp, 17, 50.f, kMaxSlope, 80.f);
    checkVirtualMoveBitEqual(optRes, refRes, __LINE__);
    CHECK(optRes.grounded);
    CHECK(!optRes.collision.preFall);
    }
  const uint64_t rays = Access::floorBelowRayCasts(optWorld.collision());
  const uint64_t hits = Access::floorBelowCacheHits(optWorld.collision());
  CHECK(rays <= 24u); // >= 80% reduction across subdivided multi-triangle slopes
  CHECK(hits >= 96u);
  CHECK(optNpc.position().x > 900.f && optNpc.position().y > y30);
  std::printf("Walking flat + 30/44 deg multi-tri (120 steps): floorBelowRayCasts=%llu (hits=%llu)\n",
              static_cast<unsigned long long>(rays), static_cast<unsigned long long>(hits));
  }

void testWalkingSteepAndCliffEdge(const HumanoidRigFixture& rig) {
  // Ledge at x = 0 (solid x <= 0, abyss x > 0) + a steep 55 deg slope leading to cliff edge.
  for(bool steepApproach : {false, true}) {
    asset::WorldMesh terrain;
    terrain.materials.resize(1);
    terrain.materials[0].group = asset::MaterialGroup::STONE;
    if(!steepApproach) {
      appendQuadToWorldMesh(terrain, {-2000.f, 0.f, -2000.f}, {-2000.f, 0.f, 2000.f},
                            {0.f, 0.f, 2000.f}, {0.f, 0.f, -2000.f});
      } else {
      const float slopeY = 200.f * std::tan(55.f * kRadians);
      appendQuadToWorldMesh(terrain, {-2000.f, 0.f, -2000.f}, {-2000.f, 0.f, 2000.f},
                            {-200.f, 0.f, 2000.f}, {-200.f, 0.f, -2000.f});
      appendQuadToWorldMesh(terrain, {-200.f, 0.f, -2000.f}, {-200.f, 0.f, 2000.f},
                            {0.f, -slopeY, 2000.f}, {0.f, -slopeY, -2000.f});
      }

    DynamicWorld optWorld(nullptr, terrain);
    DynamicWorld oracleWorld(nullptr, terrain);
    const Tempest::Vec3 start{-120.f, 0.f, 0.f};
    auto optNpc = optWorld.addGhostObj(rig.skeleton.get());
    optNpc.setPosition(start);
    OracleWalker oracle(oracleWorld, start);

    checkVirtualMoveBitEqual(optNpc.moveVirtual({}, 17, 50.f, kMaxSlope, 80.f),
                             oracle.step({}, 17, 50.f, kMaxSlope, 80.f), __LINE__);

    int optPreFallStep    = -1;
    int oraclePreFallStep = -1;
    for(int step = 0; step < 80; ++step) {
      const auto optRes = optNpc.moveVirtual({4.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
      const auto refRes = oracle.step({4.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
      checkVirtualMoveBitEqual(optRes, refRes, __LINE__);
      if(optRes.collision.preFall && optPreFallStep < 0)
        optPreFallStep = step;
      if(refRes.collision.preFall && oraclePreFallStep < 0)
        oraclePreFallStep = step;
      }
    CHECK(optPreFallStep >= 0);
    CHECK(optPreFallStep == oraclePreFallStep);
    CHECK(optNpc.position().x <= 0.f);
    }
  std::puts("Walking steep/cliff edge preFall parity passed");
  }

void testWalkingMovingKinematicPlatform(const HumanoidRigFixture& rig) {
  using Access = VirtualCharacterContractAccess;
  const asset::WorldMesh emptyTerrain;
  DynamicWorld optWorld(nullptr, emptyTerrain);
  DynamicWorld oracleWorld(nullptr, emptyTerrain);

  // Moving kinematic C_Object platform (kKinematicObjectLayer): 6 m x 0.4 m x 6 m box, top at y = 100 cm.
  const JPH::ShapeRefC platShape = new JPH::BoxShape(JPH::Vec3(3.f, 0.2f, 3.f));
  auto optPlat    = optWorld.collision().addCollisionBody(platShape, at(0.f, 80.f, 0.f), 0.7f,
                                                          DynamicWorld::C_Object, true);
  auto oraclePlat = oracleWorld.collision().addCollisionBody(platShape, at(0.f, 80.f, 0.f), 0.7f,
                                                             DynamicWorld::C_Object, true);

  const Tempest::Vec3 start{-100.f, 100.f, 0.f};
  auto optNpc = optWorld.addGhostObj(rig.skeleton.get());
  optNpc.setPosition(start);
  OracleWalker oracle(oracleWorld, start);

  checkVirtualMoveBitEqual(optNpc.moveVirtual({}, 17, 50.f, kMaxSlope, 80.f),
                           oracle.step({}, 17, 50.f, kMaxSlope, 80.f), __LINE__);

  Access::resetContractCounters(optWorld.collision());
  uint64_t elapsed = 0;

  // Phase 1: walk strictly inside the translating + rotating platform face for 40 frames.
  for(int step = 0; step < 40; ++step) {
    const auto optRes = optNpc.moveVirtual({2.5f, 0.f, 0.5f}, 17, 50.f, kMaxSlope, 80.f);
    const auto refRes = oracle.step({2.5f, 0.f, 0.5f}, 17, 50.f, kMaxSlope, 80.f);
    checkVirtualMoveBitEqual(optRes, refRes, __LINE__);
    CHECK(optRes.grounded && !optRes.collision.preFall);

    elapsed += 17;
    auto mat = at(0.05f * static_cast<float>(elapsed), 80.f, 0.f);
    mat.rotateOY(0.02f * static_cast<float>(elapsed));
    optPlat->setObjMatrix(mat);
    oraclePlat->setObjMatrix(mat);
    optWorld.tick(17);
    oracleWorld.tick(17);

    const auto optCarry = optNpc.carryVirtual(17);
    const auto refCarry = oracle.step({}, 17, 0.f, 0.f, 0.f, true);
    checkVirtualMoveBitEqual(optCarry, refCarry, __LINE__);
    CHECK(optCarry.supportMoved && optCarry.grounded && !optCarry.collision.preFall);
    }

  // With support-contact seeding, walking + carrying inside a moving platform uses minimal rays.
  const uint64_t rideRays = Access::floorBelowRayCasts(optWorld.collision());
  const uint64_t rideHits = Access::floorBelowCacheHits(optWorld.collision());
  CHECK(rideRays <= 8u);
  CHECK(rideHits >= 72u);

  // Phase 2: stop platform and walk off its edge over the abyss -> preFall triggers on exact same frame.
  int optEdgeStep    = -1;
  int oracleEdgeStep = -1;
  for(int step = 0; step < 100; ++step) {
    const auto optRes = optNpc.moveVirtual({6.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
    const auto refRes = oracle.step({6.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
    checkVirtualMoveBitEqual(optRes, refRes, __LINE__);
    if(optRes.collision.preFall && optEdgeStep < 0)
      optEdgeStep = step;
    if(refRes.collision.preFall && oracleEdgeStep < 0)
      oracleEdgeStep = step;
    }
  CHECK(optEdgeStep >= 0);
  CHECK(optEdgeStep == oracleEdgeStep);
  std::printf("Moving kinematic platform: ride rays=%llu hits=%llu, edge preFall frame=%d\n",
              static_cast<unsigned long long>(rideRays), static_cast<unsigned long long>(rideHits), optEdgeStep);
  }

void testWalkingDynamicCrateOverAbyssAndFloor(const HumanoidRigFixture& rig) {
  ProtoMesh crateProto(PackedMesh(makeBoxStaticMesh({240.f, 40.f, 240.f}), PackedMesh::PK_Visual),
                       "VCSPATIAL_BRIDGE_CRATE.MRM");
  for(bool hasStaticFloor : {false, true}) {
    const asset::WorldMesh terrain = hasStaticFloor
        ? makeFlatWorldMesh(-2000.f, 2000.f, -2000.f, 2000.f, -40.f)
        : asset::WorldMesh{};
    DynamicWorld optWorld(nullptr, terrain);
    DynamicWorld oracleWorld(nullptr, terrain);

    const auto cratePose = at(0.f, -20.f, 0.f);
    // legacyCollision = false keeps only the dynamic C_MovableVob hull (characterMask), without
    // adding a C_MovableQuery body in landscapeMask, so hasFloorBelow tests the floor below it.
    auto optCrate    = optWorld.addMovableVob(crateProto, "VCSPATIAL_BRIDGE_CRATE.MRM", cratePose,
                                              1.f, true, "crate", false, 501);
    auto oracleCrate = oracleWorld.addMovableVob(crateProto, "VCSPATIAL_BRIDGE_CRATE.MRM", cratePose,
                                                 1.f, true, "crate", false, 501);
    CHECK(!optCrate.isEmpty() && optCrate.mass() >= 10.f);
    CHECK(!oracleCrate.isEmpty() && oracleCrate.mass() >= 10.f);

    const Tempest::Vec3 start{0.f, 0.f, 0.f};
    auto optNpc = optWorld.addGhostObj(rig.skeleton.get());
    optNpc.setPosition(start);
    OracleWalker oracle(oracleWorld, start);

    const auto optSettle = optNpc.moveVirtual({}, 17, 50.f, kMaxSlope, 80.f);
    const auto refSettle = oracle.step({}, 17, 50.f, kMaxSlope, 80.f);
    checkVirtualMoveBitEqual(optSettle, refSettle, __LINE__);
    CHECK(optSettle.grounded);
    CHECK(optSettle.collision.preFall == !hasStaticFloor);

    for(int step = 0; step < 12; ++step) {
      const auto optRes = optNpc.moveVirtual({4.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
      const auto refRes = oracle.step({4.f, 0.f, 0.f}, 17, 50.f, kMaxSlope, 80.f);
      checkVirtualMoveBitEqual(optRes, refRes, __LINE__);
      CHECK(optRes.collision.preFall == !hasStaticFloor);
      }
    }
  std::puts("Dynamic crate over abyss vs static floor parity passed");
  }

void testFloorHitCacheInvalidation() {
  using Access = VirtualCharacterContractAccess;
  CollisionWorld world;

  const JPH::ShapeRefC wideBox   = new JPH::BoxShape(JPH::Vec3(2.f, 0.2f, 2.f));
  const JPH::ShapeRefC narrowBox = new JPH::BoxShape(JPH::Vec3(0.2f, 0.2f, 0.2f));
  auto floorObj = world.addCollisionBody(wideBox, at(0.f, -20.f, 0.f), 0.7f, DynamicWorld::C_Object, true);

  CollisionWorld::FloorHitCache cache{};
  Access::resetContractCounters(world);
  CHECK(world.hasFloorBelowCached({0.f, 150.f, 0.f}, kWorldHeight, kLandscapeMask, cache));
  CHECK(cache.valid && cache.faceEdgeCount >= 3u);
  CHECK(Access::floorBelowRayCasts(world) == 1u);

  // Moving within the same face hits the cache with 0 additional raycasts.
  CHECK(world.hasFloorBelowCached({50.f, 150.f, 40.f}, kWorldHeight, kLandscapeMask, cache));
  CHECK(Access::floorBelowRayCasts(world) == 1u);
  CHECK(Access::floorBelowCacheHits(world) == 1u);

  // Pose change (bodyPos) invalidates cache and triggers a fresh raycast.
  floorObj->setPosition({500.f, -20.f, 0.f});
  CHECK(!world.hasFloorBelowCached({50.f, 150.f, 40.f}, kWorldHeight, kLandscapeMask, cache));
  CHECK(Access::floorBelowRayCasts(world) == 2u);

  // Re-seed at new pose.
  CHECK(world.hasFloorBelowCached({500.f, 150.f, 0.f}, kWorldHeight, kLandscapeMask, cache));
  CHECK(Access::floorBelowRayCasts(world) == 3u);

  // Landscape epoch change (adding another C_Landscape body) invalidates cache.
  auto extraLand = world.addCollisionBody(wideBox, at(3000.f, -20.f, 0.f), 0.7f, DynamicWorld::C_Landscape);
  CHECK(world.hasFloorBelowCached({520.f, 150.f, 10.f}, kWorldHeight, kLandscapeMask, cache));
  CHECK(Access::floorBelowRayCasts(world) == 4u);

  // Shape change invalidates cache even when pose & epoch match.
  floorObj->setShape(narrowBox);
  CHECK(!world.hasFloorBelowCached({600.f, 150.f, 0.f}, kWorldHeight, kLandscapeMask, cache));
  CHECK(Access::floorBelowRayCasts(world) == 5u);
  std::puts("FloorHitCache epoch/shape/pose invalidation passed");
  }

} // namespace

int main() {
  Resources resources;
  HumanoidRigFixture rig;

  testScaleActiveBodiesAndDistantCharacters(rig, 48u);
  testScaleActiveBodiesAndDistantCharacters(rig, 300u);
  testLocalInvalidationAndThrottledEdgeCases(rig);
  testZeroSteadyStateHeapAllocs(rig);
  testWalkingFlatAndSlopes(rig);
  testWalkingSteepAndCliffEdge(rig);
  testWalkingMovingKinematicPlatform(rig);
  testWalkingDynamicCrateOverAbyssAndFloor(rig);
  testFloorHitCacheInvalidation();

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-virtualcharacter-spatial-contract: %d failure(s)\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::puts("PASS gothic-virtualcharacter-spatial-contract");
  return EXIT_SUCCESS;
  }
