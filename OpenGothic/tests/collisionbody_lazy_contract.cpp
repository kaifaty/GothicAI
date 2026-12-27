// Headless CPU-only contract test for #2673 (`CollisionWorld::CollisionBody` lazy-boxing):
//   - Compile-time sizeof(CollisionBody) <= 176 B and non-copyable/non-movable traits
//   - 2,500 static addCollisionBody + addChunkedLandscape instances with 0 DynamicsAux allocations
//   - Global operator new ScopedAllocCounter 0-alloc invariants on static getters, static
//     setNoiseProfile, no-op setters, and unchanged setObjMatrix (zero-COM & non-zero-COM shapes)
//   - Lazy debugLabel & lastTransform lifecycle (allocation, repeat 0-alloc, setPosition sync,
//     setLabel("") clear, suspend/resume reset)
//   - Dynamic & movable body contracts: buoyancy & water (buoyancyShape, buoyancyFraction, water
//     surface & WaterVelocityField, snapshot, splash PhysicsNoise + 45-step cooldown, runtime
//     buoyancy toggle, restoreTransform asleep in water), noise (dynamic & static meshless C_Object,
//     material/surface/what/culprit, 30-step cooldown), item-wake & itemRestTransform (8-step window,
//     keepSleepingItem, underworld & tunneled recovery, restoreTransform + suspend/resume),
//     setTraceCulprit/traceCulprit (incl. non-dynamic fence sensor & VirtualCharacter push),
//     setSupport/restsOn/history/restoreHistory round-trip, and multi-threaded tick() +
//     concurrent setReadOnlyQueries(true, true) rayCast workers.
// (zero Gothic II assets, zero GPU/window, platform-layer only).

#include "physics/collisionworld.h"
#include "physics/collisionworld_internal.h"
#include "physics/dynamicworld.h"
#include "physics/physics.h"
#include "physics/physicshost.h"
#include "physics/physicvbo.h"
#include "physics/watervelocityfield.h"
#include "graphics/watermaterial.h"
#include "settings.h"

#include <functional>

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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

static_assert(sizeof(CollisionWorld::CollisionBody) <= 176,
              "CollisionWorld::CollisionBody must stay <= 176 bytes");
static_assert(!std::is_copy_constructible_v<CollisionWorld::CollisionBody>,
              "CollisionBody must remain non-copyable");
static_assert(!std::is_copy_assignable_v<CollisionWorld::CollisionBody>,
              "CollisionBody must remain non-copy-assignable");
static_assert(!std::is_move_constructible_v<CollisionWorld::CollisionBody>,
              "CollisionBody must remain non-movable");
static_assert(!std::is_move_assignable_v<CollisionWorld::CollisionBody>,
              "CollisionBody must remain non-move-assignable");
static_assert(!std::is_copy_constructible_v<CollisionWorld::DynamicBody>,
              "DynamicBody must remain non-copyable");
static_assert(!std::is_copy_assignable_v<CollisionWorld::DynamicBody>,
              "DynamicBody must remain non-copy-assignable");
static_assert(!std::is_move_constructible_v<CollisionWorld::DynamicBody>,
              "DynamicBody must remain non-movable");
static_assert(!std::is_move_assignable_v<CollisionWorld::DynamicBody>,
              "DynamicBody must remain non-move-assignable");

namespace {

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_CBLAZY_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_CBLAZY_HAS_ASAN 1
#  else
#    define GOTHIC_CBLAZY_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_CBLAZY_HAS_ASAN 0
#endif

constexpr bool kAllocCountingEnabled = (GOTHIC_CBLAZY_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_CBLAZY_HAS_ASAN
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

void expectNear(float actual, float expected, float tol, const char* what, int line) {
  if(!std::isfinite(actual) || std::abs(actual - expected) > tol) {
    std::fprintf(stderr, "FAIL line %d: %s (actual=%.9g expected=%.9g +/- %.9g)\n",
                 line, what, double(actual), double(expected), double(tol));
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)
#define CHECK_NEAR(a, e, t) expectNear((a), (e), (t), #a " ~= " #e, __LINE__)

Tempest::Matrix4x4 at(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  return m;
  }

void checkMatrix(const Tempest::Matrix4x4& actual, const Tempest::Matrix4x4& expected, int line) {
  for(int c = 0; c < 4; ++c) {
    for(int r = 0; r < 4; ++r) {
      const float tol = (c == 3) ? 0.01f : 0.0001f;
      if(!std::isfinite(actual.at(c, r)) || std::abs(actual.at(c, r) - expected.at(c, r)) > tol) {
        std::fprintf(stderr, "FAIL line %d: matrix[%d,%d] actual=%.9g expected=%.9g\n",
                     line, c, r, double(actual.at(c, r)), double(expected.at(c, r)));
        ++g_failCount;
        return;
        }
      }
    }
  }

#define CHECK_MATRIX(a, e) checkMatrix((a), (e), __LINE__)

} // namespace

#if !GOTHIC_CBLAZY_HAS_ASAN
void* operator new(std::size_t size) { return trackedMalloc(size); }
void* operator new[](std::size_t size) { return trackedMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return trackedMallocNoThrow(size); }
void* operator new(std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new[](std::size_t size, std::align_val_t al) { return trackedAlignedMalloc(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return trackedAlignedMallocNoThrow(size, al); }
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return trackedAlignedMallocNoThrow(size, al); }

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

class MockPhysicsHost final : public PhysicsHost {
  public:
    struct NpcRecord {
      Npc*                 ptr = nullptr;
      std::shared_ptr<int> token;
      std::string          traceName;
      };

    Npc* addNpc(int* storage, std::string traceName) {
      auto* npc = reinterpret_cast<Npc*>(storage);
      records.push_back({npc, std::make_shared<int>(1), std::move(traceName)});
      return npc;
      }

    void destroyNpc(const Npc* npc) {
      for(auto& r : records) {
        if(r.ptr == npc) {
          r.token.reset();
          r.ptr = nullptr;
          }
        }
      }

    std::string_view name() const override { return "mock-lazy-host"; }
    uint64_t tickCount() const override { return ticks; }
    void setOriginalClothVisible(bool) override {}
    PhysicalSpell physicalSpell(int32_t) const override { return PhysicalSpell::None; }

    std::weak_ptr<void> npcHandle(Npc& npc) const override {
      for(const auto& r : records) {
        if(r.ptr == &npc && r.token)
          return r.token;
        }
      return {};
      }

    Npc* resolveNpc(const std::shared_ptr<void>& handle) const override {
      for(const auto& r : records) {
        if(r.token && r.token.get() == handle.get())
          return r.ptr;
        }
      return nullptr;
      }

    std::string npcTraceName(const Npc& npc) const override {
      for(const auto& r : records) {
        if(r.ptr == &npc)
          return r.traceName;
        }
      return "unknown";
      }

    std::string_view npcSymbolName(const Npc*) const override { return "MOCK_NPC"; }
    Tempest::Vec3 npcPosition(const Npc&) const override { return {}; }
    uint64_t npcTickCount(const Npc&) const override { return ticks; }
    bool npcUsesSimplifiedMovement(const Npc&) const override { return false; }
    uint32_t npcCreationSeq(const Npc&) const override { return 0; }
    void finishNpcSupport(Npc&, uint64_t) override {}
    bool npcBodySinks(const Npc&) const override { return false; }

    ItemMaterial itemMaterial(const Item&) const override { return MAT_WOOD; }
    std::string_view itemVisual(const Item&) const override { return "MOCK_ITEM.3DS"; }
    bool isPlacedItem(const Item& item) const override {
      return isPlacedItemFn ? isPlacedItemFn(item) : false;
      }
    uint32_t placedItemZenId(const Item&) const override { return uint32_t(-1); }
    void setPhysicsMatrix(Item& item, const Tempest::Matrix4x4& m) override {
      if(setPhysicsMatrixFn)
        setPhysicsMatrixFn(item, m);
      }
    void setPhysicsDisable(Item& item) override {
      if(setPhysicsDisableFn)
        setPhysicsDisableFn(item);
      }
    size_t wakeItems(const Tempest::Vec3&, const Tempest::Vec3&, std::span<const ItemWakeStroke>, size_t) override { return 0; }
    void itemHit(Item&, asset::MaterialGroup, float, float) override {}

    uint64_t ticks = 0;
    std::vector<NpcRecord> records;
    std::function<bool(const Item&)> isPlacedItemFn;
    std::function<void(Item&, const Tempest::Matrix4x4&)> setPhysicsMatrixFn;
    std::function<void(Item&)> setPhysicsDisableFn;
  };

JPH::ShapeRefC makeNonZeroComRotatedShape() {
  return new JPH::RotatedTranslatedShape(
      JPH::Vec3(0.45f, -0.25f, 0.35f),
      JPH::Quat::sRotation(JPH::Vec3::sAxisY(), 0.4f),
      new JPH::BoxShape(JPH::Vec3(0.3f, 0.2f, 0.4f)));
  }

JPH::ShapeRefC makeNonZeroComCompoundShape() {
  JPH::StaticCompoundShapeSettings settings;
  settings.AddShape(JPH::Vec3(0.3f, 0.2f, -0.1f), JPH::Quat::sIdentity(),
                    new JPH::BoxShape(JPH::Vec3(0.25f, 0.25f, 0.25f)));
  settings.AddShape(JPH::Vec3(-0.15f, 0.55f, 0.45f), JPH::Quat::sRotation(JPH::Vec3::sAxisZ(), 0.3f),
                    new JPH::BoxShape(JPH::Vec3(0.2f, 0.3f, 0.2f)));
  const auto res = settings.Create();
  CHECK(!res.HasError());
  return res.Get();
  }

std::shared_ptr<const WaterVelocityField> makeTestWaterVelocityField(const std::filesystem::path& tmpRoot) {
  std::error_code ec;
  std::filesystem::remove_all(tmpRoot, ec);
  const auto dir = tmpRoot / "water-fields.d";
  std::filesystem::create_directories(dir);

  const uint32_t nx = 2, ny = 2, nz = 2;
  const float maxSpeed = 10.f;
  std::vector<uint8_t> raw(size_t(nx) * ny * nz * 3u * 2u, 0);
  auto putI16 = [&](size_t idx, float vMs) {
    const int32_t q = static_cast<int32_t>(std::lround(std::clamp(vMs / maxSpeed, -1.f, 1.f) * 32767.f));
    const uint16_t u = static_cast<uint16_t>(static_cast<int16_t>(q));
    raw[idx * 2 + 0] = static_cast<uint8_t>(u & 0xFFu);
    raw[idx * 2 + 1] = static_cast<uint8_t>((u >> 8) & 0xFFu);
    };
  for(uint32_t iz = 0; iz < nz; ++iz)
    for(uint32_t iy = 0; iy < ny; ++iy)
      for(uint32_t ix = 0; ix < nx; ++ix) {
        const size_t base = ((size_t(iz) * ny + iy) * nx + ix) * 3u;
        putI16(base + 0, 2.5f);
        putI16(base + 1, 0.0f);
        putI16(base + 2, 0.0f);
        }
  {
    std::ofstream bin(dir / "flow.wvf", std::ios::binary);
    bin.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
  }
  {
    std::ofstream js(dir / "flow.json", std::ios::binary);
    js << R"({
      "format": 1,
      "volumes": [
        {
          "name": "channel",
          "surface_current": true,
          "min_cm": [-500, -500, -500],
          "max_cm": [500, 500, 500],
          "dims": [2, 2, 2],
          "max_speed_m_s": 10.0,
          "strength": 1.0,
          "npc_scale": 0.75,
          "air_drag": 0.85,
          "data": "flow.wvf"
        }
      ]
    })";
  }
  WaterMaterial::setEnabled(true);
  auto field = WaterVelocityField::load(tmpRoot);
  WaterMaterial::clearOverride();
  return field;
  }

// ============================================================================
// 1. Static Bodies: 2500 static instances -> 0 DynamicsAux allocations & 0-alloc ops
// ============================================================================
void testStaticZeroDynamicsAuxAndZeroAlloc() {
  using Access = CollisionBodyLazyContractAccess;
  CHECK(Access::dynamicsAuxSize() > 0);

  // Build PhysicVbo before CollisionWorld so it outlives the chunked landscape body.
  std::vector<JPH::Vec3> chunkVerts = {
    {-10.f, 0.f, -10.f}, {-10.f, 0.f, 10.f}, {10.f, 0.f, 10.f}, {10.f, 0.f, -10.f}
    };
  std::vector<uint32_t> chunkIdx = {0u, 2u, 1u, 0u, 3u, 2u};
  PhysicVbo chunkVbo(&chunkVerts);
  chunkVbo.addIndex(chunkIdx, 0u, chunkIdx.size(), asset::MaterialGroup::STONE, "sector-static");

  std::vector<JPH::Vec3> objVerts = {
    {-1.f, 0.f, -1.f}, {-1.f, 0.f, 1.f}, {1.f, 0.f, 1.f}, {1.f, 0.f, -1.f}
    };
  std::vector<uint32_t> objIdx = {0u, 2u, 1u, 0u, 3u, 2u};
  PhysicVbo objVbo(&objVerts);
  objVbo.addIndex(objIdx, 0u, objIdx.size(), asset::MaterialGroup::WOOD, "vob-wood");

  const uint64_t auxBefore = Access::dynamicsAuxAllocations();
  MockPhysicsHost host;
  CollisionWorld world(&host);

  const std::array<int, 6> categories = {
    DynamicWorld::C_Landscape,
    DynamicWorld::C_Object,
    DynamicWorld::C_Water,
    DynamicWorld::C_Ghost,
    DynamicWorld::C_MovableQuery,
    DynamicWorld::C_SmallVobQuery,
    };

  const JPH::ShapeRefC sharedBox      = new JPH::BoxShape(JPH::Vec3(0.4f, 0.4f, 0.4f));
  const JPH::ShapeRefC rotatedShape   = makeNonZeroComRotatedShape();
  const JPH::ShapeRefC compoundShape  = makeNonZeroComCompoundShape();
  const JPH::ShapeRefC sphereShape    = new JPH::SphereShape(0.45f);
  const JPH::ShapeRefC chunkShape     = chunkVbo.shape();
  const JPH::ShapeRefC objMeshShape   = objVbo.shape();

  std::vector<std::unique_ptr<CollisionWorld::CollisionBody>> staticBodies;
  staticBodies.reserve(2505);
  std::vector<Tempest::Matrix4x4> staticMatrices;
  staticMatrices.reserve(2505);

  constexpr size_t kStaticCount = 2500;
  for(size_t i = 0; i < kStaticCount; ++i) {
    const int cat = categories[i % categories.size()];
    const bool suspended = (i % 17u) == 0u;
    const bool sensor = (cat == DynamicWorld::C_Water || cat == DynamicWorld::C_Ghost ||
                         cat == DynamicWorld::C_MovableQuery || cat == DynamicWorld::C_SmallVobQuery);
    const bool movable = (cat == DynamicWorld::C_Object && (i % 11u) == 0u);
    const float fx = static_cast<float>(i % 50u) * 300.f;
    const float fz = static_cast<float>(i / 50u) * 300.f;
    auto m = at(fx, 0.f, fz);
    if((i % 5u) == 0u)
      m.rotateOY(37.f);

    const JPH::ShapeRefC shape =
      (cat == DynamicWorld::C_Object && (i % 7u) == 1u) ? rotatedShape :
      (cat == DynamicWorld::C_Object && (i % 7u) == 2u) ? compoundShape :
      (cat == DynamicWorld::C_Object && (i % 7u) == 3u) ? objMeshShape :
      sharedBox;
    const PhysicVbo* meshPtr = (cat == DynamicWorld::C_Object && (i % 7u) == 3u) ? &objVbo : nullptr;

    auto body = world.addCollisionBody(shape, m, 0.7f, cat, movable, sensor, meshPtr, suspended);
    CHECK(!Access::hasDynamicsAux(*body));
    CHECK(!Access::hasDebugLabel(*body));
    CHECK(!Access::hasLastTransform(*body));

    if(cat == DynamicWorld::C_Object) {
      body->setNoiseProfile(MAT_WOOD, asset::MaterialGroup::WOOD, "vob");
      CHECK(!Access::hasDynamicsAux(*body));
      }
    if((i % 3u) == 0u) {
      body->setLabel("static_vob");
      CHECK(Access::hasDebugLabel(*body));
      body->setLabel("");
      CHECK(!Access::hasDebugLabel(*body));
      }

    staticMatrices.push_back(m);
    staticBodies.push_back(std::move(body));
    }

  auto chunkLandscape = world.addChunkedLandscape(chunkShape, chunkVbo, 0.75f);
  CHECK(!Access::hasDynamicsAux(*chunkLandscape));
  CHECK(!Access::hasDebugLabel(*chunkLandscape));
  CHECK(!Access::hasLastTransform(*chunkLandscape));

  // Exercise setObjMatrix(sameMatrix), setPosition, setScale, setShape, setPayload,
  // suspend/resume, queries, and read-only getters across static bodies without
  // allocating DynamicsAux.
  int payloadDummy = 42;
  for(size_t i = 0; i < 60; ++i) {
    auto& b = *staticBodies[i];
    if(!b.resident()) {
      b.resume();
      CHECK(b.resident());
      }
    b.setObjMatrix(staticMatrices[i]);
    b.setPayload(&payloadDummy, DynamicWorld::P_Editor);
    CHECK(b.payload() == &payloadDummy && b.ptrType() == DynamicWorld::P_Editor);
    if((i % 10u) == 0u) {
      b.setScale(Tempest::Vec3(1.2f, 1.2f, 1.2f));
      b.setShape(sphereShape);
      b.setPosition(Tempest::Vec3(staticMatrices[i].at(3, 0), 10.f, staticMatrices[i].at(3, 2)));
      }
    b.suspend();
    CHECK(!b.resident());
    CHECK(!Access::hasLastTransform(b));
    b.resume();
    CHECK(b.resident());
    CHECK(!Access::hasDynamicsAux(b));
    }

  // Queries over static landscape, objects, and sensors.
  const auto rHit = world.rayCast({0.f, 200.f, 0.f}, {0.f, -200.f, 0.f},
                                  (1u << DynamicWorld::C_Landscape) | (1u << DynamicWorld::C_Object));
  CHECK(rHit.hasHit);
  const auto sHit = world.raySweep({0.f, 200.f, 0.f}, {0.f, -200.f, 0.f}, 20.f,
                                   1u << DynamicWorld::C_Landscape);
  CHECK(sHit.hasHit);
  const auto ov = world.overlaps(*staticBodies[1], 10.f, 1u << DynamicWorld::C_Landscape);
  (void)ov;
  Tempest::Vec3 colNorm;
  Interactive* colVob = nullptr;
  JPH::CapsuleShape npcCap(0.4f, 0.25f);
  CHECK(world.hasCollision(&npcCap, {0.f, 20.f, 0.f}, colNorm, colVob));

  // Read-only getters + bodyDigest across static bodies.
  for(size_t i = 0; i < 50; ++i) {
    const auto& b = *staticBodies[i];
    const auto h = b.history();
    CHECK(h.cause.empty() && h.wake == 0 && h.noise == 0 && h.splash == 0 && h.support.key.empty());
    CHECK(b.traceCulprit().empty());
    CHECK(b.support() == nullptr);
    CHECK(!b.keepSleepingItem({0.f, 0.f, 0.f}));
    }
  size_t expectedResident = chunkLandscape->resident() ? 1u : 0u;
  for(const auto& b : staticBodies)
    expectedResident += b->resident() ? 1u : 0u;
  CHECK(expectedResident >= 2300u);
  const auto digest = world.bodyDigest();
  CHECK(digest.bodies == expectedResident);

  CHECK(Access::dynamicsAuxAllocations() == auxBefore);

  // ScopedAllocCounter 0-alloc invariants on zero-COM and non-zero-COM static bodies.
  auto zeroComMatrix = at(9500.f, 100.f, -3200.f);
  zeroComMatrix.rotateOY(23.f);
  auto rotComMatrix = at(9800.f, 100.f, -3200.f);
  rotComMatrix.rotateOX(17.f);
  rotComMatrix.rotateOY(53.f);
  auto cmpComMatrix = at(10100.f, 100.f, -3200.f);
  cmpComMatrix.rotateOY(113.f);

  auto zeroComBody = world.addCollisionBody(sharedBox, zeroComMatrix, 0.7f, DynamicWorld::C_Object);
  auto rotComBody  = world.addCollisionBody(rotatedShape, rotComMatrix, 0.7f, DynamicWorld::C_Object);
  auto cmpComBody  = world.addCollisionBody(compoundShape, cmpComMatrix, 0.7f, DynamicWorld::C_Object);
  const std::string_view vobStr = "vob";
  const CollisionWorld::CollisionBody::History emptyHist{};
  const CollisionWorld::CollisionBody::Support emptySup{};
  const Tempest::Vec3 probePos{9500.f, 100.f, -3200.f};

  if(kAllocCountingEnabled) {
    const uint64_t epochBefore = world.geometryEpoch();
    ScopedAllocCounter ac;
    for(const auto* b : {zeroComBody.get(), rotComBody.get(), cmpComBody.get()}) {
      const auto h = b->history();
      CHECK(h.cause.empty() && h.wake == 0 && h.noise == 0 && h.splash == 0);
      CHECK(b->traceCulprit().empty());
      CHECK(b->support() == nullptr);
      CHECK(b->label().empty());
      CHECK(!b->touchedByNpc());
      CHECK(!b->keepSleepingItem(probePos));
      }
    zeroComBody->setNoiseProfile(MAT_STONE, asset::MaterialGroup::STONE, vobStr);
    rotComBody->setNoiseProfile(MAT_WOOD, asset::MaterialGroup::WOOD, vobStr);
    cmpComBody->setNoiseProfile(MAT_METAL, asset::MaterialGroup::METAL, vobStr);
    zeroComBody->setBuoyancyShape(nullptr);
    zeroComBody->setBuoyancyFraction(0.f);
    zeroComBody->setBuoyancyFraction(-5.f);
    zeroComBody->setTraceCulprit(nullptr);
    zeroComBody->setSupport(emptySup);
    zeroComBody->restoreHistory(emptyHist);
    zeroComBody->setLabel("");
    zeroComBody->setObjMatrix(zeroComMatrix);
    rotComBody->setObjMatrix(rotComMatrix);
    cmpComBody->setObjMatrix(cmpComMatrix);
    CHECK(ac.count() == 0);
    CHECK(world.geometryEpoch() == epochBefore);
    }

  CHECK(!Access::hasLastTransform(*zeroComBody));
  CHECK(!Access::hasLastTransform(*rotComBody));
  CHECK(!Access::hasLastTransform(*cmpComBody));
  CHECK(Access::dynamicsAuxAllocations() == auxBefore);
  }

// ============================================================================
// 2. Lazy debugLabel and lastTransform Lifecycle
// ============================================================================
void testLazyLabelAndLastTransform() {
  using Access = CollisionBodyLazyContractAccess;
  CollisionWorld world;
  const uint64_t auxBefore = Access::dynamicsAuxAllocations();

  const JPH::ShapeRefC box      = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
  const JPH::ShapeRefC rotShape = makeNonZeroComRotatedShape();
  const JPH::ShapeRefC cmpShape = makeNonZeroComCompoundShape();

  auto body = world.addCollisionBody(box, at(100.f, 50.f, 0.f), 0.7f, DynamicWorld::C_Object);
  auto rotB = world.addCollisionBody(rotShape, at(400.f, 50.f, 0.f), 0.7f, DynamicWorld::C_Object);
  auto cmpB = world.addCollisionBody(cmpShape, at(700.f, 50.f, 0.f), 0.7f, DynamicWorld::C_Object);

  // Null before first use.
  CHECK(!Access::hasDebugLabel(*body) && body->label().empty());
  CHECK(!Access::hasLastTransform(*body));
  CHECK(!Access::hasLastTransform(*rotB));
  CHECK(!Access::hasLastTransform(*cmpB));

  // Non-empty setLabel allocates debugLabel without DynamicsAux.
  body->setLabel("NW_DOOR_WOOD_01_LONG_LABEL_BEYOND_SSO");
  CHECK(Access::hasDebugLabel(*body));
  CHECK(body->label() == "NW_DOOR_WOOD_01_LONG_LABEL_BEYOND_SSO");
  CHECK(!Access::hasDynamicsAux(*body));

  // Clearing label resets debugLabel storage.
  body->setLabel("");
  CHECK(!Access::hasDebugLabel(*body));
  CHECK(body->label().empty());
  body->setLabel("VOB_LABEL_KEEP");
  CHECK(Access::hasDebugLabel(*body));

  // Moving via setObjMatrix lazily allocates lastTransform on static bodies.
  auto movedZero = at(150.f, 60.f, 20.f);
  movedZero.rotateOY(45.f);
  auto movedRot = at(450.f, 60.f, 20.f);
  movedRot.rotateOX(15.f);
  auto movedCmp = at(750.f, 60.f, 20.f);
  movedCmp.rotateOZ(25.f);

  body->setObjMatrix(movedZero);
  rotB->setObjMatrix(movedRot);
  cmpB->setObjMatrix(movedCmp);
  CHECK(Access::hasLastTransform(*body));
  CHECK(Access::hasLastTransform(*rotB));
  CHECK(Access::hasLastTransform(*cmpB));
  CHECK(!Access::hasDynamicsAux(*body) && !Access::hasDynamicsAux(*rotB) && !Access::hasDynamicsAux(*cmpB));

  // Repeat setObjMatrix with identical moved matrices must do 0 allocs and 0 epoch bumps.
  if(kAllocCountingEnabled) {
    const uint64_t epochBefore = world.geometryEpoch();
    ScopedAllocCounter ac;
    body->setObjMatrix(movedZero);
    rotB->setObjMatrix(movedRot);
    cmpB->setObjMatrix(movedCmp);
    CHECK(ac.count() == 0);
    CHECK(world.geometryEpoch() == epochBefore);
    }

  // setPosition + setObjMatrix synchronization:
  // 1) setPosition shifts position; returning via setObjMatrix(movedZero) MUST move it back.
  const Tempest::Vec3 shiftedPos{300.f, 200.f, -100.f};
  body->setPosition(shiftedPos);
  CHECK_NEAR(body->position().x, 300.f, 0.01f);
  CHECK_NEAR(body->position().y, 200.f, 0.01f);
  CHECK_NEAR(body->position().z, -100.f, 0.01f);
  body->setObjMatrix(movedZero);
  CHECK_MATRIX(body->matrix(), movedZero);

  // 2) setPosition followed by setObjMatrix at the exact same position & old rotation
  //    must be treated as unchanged (0 allocs, 0 epoch bumps) because setPosition synced lastTransform.
  body->setPosition({310.f, 210.f, -110.f});
  auto syncedMatrix = movedZero;
  syncedMatrix.set(3, 0, 310.f);
  syncedMatrix.set(3, 1, 210.f);
  syncedMatrix.set(3, 2, -110.f);
  if(kAllocCountingEnabled) {
    const uint64_t epochBefore = world.geometryEpoch();
    ScopedAllocCounter ac;
    body->setObjMatrix(syncedMatrix);
    CHECK(ac.count() == 0);
    CHECK(world.geometryEpoch() == epochBefore);
    }
  CHECK_MATRIX(body->matrix(), syncedMatrix);

  // suspend() clears lastTransform while keeping debugLabel; resume() starts with null lastTransform.
  body->suspend();
  CHECK(!body->resident());
  CHECK(!Access::hasLastTransform(*body));
  CHECK(Access::hasDebugLabel(*body) && body->label() == "VOB_LABEL_KEEP");
  body->resume();
  CHECK(body->resident());
  CHECK(!Access::hasLastTransform(*body));
  CHECK_MATRIX(body->matrix(), syncedMatrix);

  if(kAllocCountingEnabled) {
    const uint64_t epochBefore = world.geometryEpoch();
    ScopedAllocCounter ac;
    body->setObjMatrix(syncedMatrix);
    CHECK(ac.count() == 0);
    CHECK(world.geometryEpoch() == epochBefore);
    }
  CHECK(!Access::hasLastTransform(*body));
  CHECK(Access::dynamicsAuxAllocations() == auxBefore);
  }

// ============================================================================
// 3. Dynamic / Movable Bodies: Buoyancy, Water, VelocityField & Splash Cooldown
// ============================================================================
void testDynamicBuoyancyAndWater() {
  using Access = CollisionBodyLazyContractAccess;
  MockPhysicsHost host;
  int culpritStorage = 0;
  Npc* culprit = host.addNpc(&culpritStorage, "HERO_WATER");

  const std::filesystem::path tmpFieldDir =
      std::filesystem::temp_directory_path() / "gothic_cblazy_water_field_test";
  auto waterField = makeTestWaterVelocityField(tmpFieldDir);
  CHECK(waterField != nullptr);

  {
    CollisionWorld world(&host);
    CHECK(world.buoyancyEnabled());

    // Floor at y = -400 cm; water surface at y = 0 cm.
    auto floor = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(30.f, 0.5f, 30.f)),
                                        at(0.f, -450.f, 0.f), 0.7f, DynamicWorld::C_Landscape);
    CHECK(!Access::hasDynamicsAux(*floor));

    world.setWaterSurfaceCallback([](const Tempest::Vec3&, float, float& surface) {
      surface = 0.f;
      return true;
      });
    world.setWaterVelocityField(waterField);

    std::vector<PhysicsNoise> splashes;
    std::vector<uint64_t> splashSteps;
    world.setPhysicsNoiseCallback([&](const PhysicsNoise& n) {
      if(n.surface == asset::MaterialGroup::WATER) {
        splashes.push_back(n);
        splashSteps.push_back(world.simulationStep());
        }
      });

    // Dynamic crate above water at y = 120 cm.
    auto crate = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.4f, 0.4f, 0.4f)),
                                      at(0.f, 120.f, 0.f), 0.6f, 40.f, DynamicWorld::C_MovableVob);
    CHECK(Access::hasDynamicsAux(*crate));
    crate->setNoiseProfile(MAT_WOOD, asset::MaterialGroup::WOOD, "barrel");

    // Exercise setBuoyancyShape including clearing to nullptr on a scaled body, then restoring.
    crate->setScale({1.1f, 1.1f, 1.1f});
    crate->setBuoyancyShape(new JPH::BoxShape(JPH::Vec3(0.35f, 0.35f, 0.35f)));
    crate->setBuoyancyShape(nullptr);
    crate->setScale({1.f, 1.f, 1.f});
    crate->setBuoyancyShape(new JPH::BoxShape(JPH::Vec3(0.4f, 0.4f, 0.4f)));

    // Sanitize negative / NaN buoyancyFraction, then set barrel-like 0.35 target immersion.
    crate->setBuoyancyFraction(-2.f);
    crate->setBuoyancyFraction(std::numeric_limits<float>::quiet_NaN());
    crate->setBuoyancyFraction(0.35f);
    CHECK(crate->addImpulse({0.f, -2.f, 0.f}, culprit));

    // Tick until crate drops into water and emits its first splash.
    for(int i = 0; i < 60 && splashes.empty(); ++i)
      world.tick(17);

    CHECK(!splashes.empty());
    CHECK(splashes.front().what == "barrel splash");
    CHECK(splashes.front().material == MAT_WOOD);
    CHECK(splashes.front().culprit == culprit);
    const uint64_t firstSplashStep = splashSteps.front();

    // Tick 15 more steps in water so WaterVelocityField drifts crate +X while still
    // well inside the 45-step splash cooldown window.
    for(int i = 0; i < 15; ++i)
      world.tick(17);
    const float driftedX = crate->position().x;
    CHECK(driftedX > 5.f);

    const auto snap = world.waterBodySnapshot();
    CHECK(snap.size() == 1);
    CHECK(snap[0].body == crate.get());
    CHECK(snap[0].inWater);
    CHECK_NEAR(snap[0].waterY, 0.f, 0.01f);
    CHECK_NEAR(snap[0].targetFraction, 0.35f, 0.001f);
    CHECK(snap[0].submergedFraction > 0.f);

    // 45-step splash cooldown: lift out of water (keep waterInitialized=true via setPosition),
    // then plunge back before firstSplashStep + 45 -> splash must be suppressed.
    crate->setPosition({0.f, 220.f, 0.f});
    crate->setVelocity({0.f, 0.f, 0.f}, {});
    world.tick(17); // inWater becomes false while waterInitialized stays true
    const size_t beforeCooldownCount = splashes.size();
    CHECK(world.simulationStep() < firstSplashStep + 40);
    crate->setPosition({0.f, 20.f, 0.f});
    crate->setVelocity({0.f, -500.f, 0.f}, {});
    world.tick(17);
    CHECK(world.simulationStep() < firstSplashStep + 45);
    CHECK(splashes.size() == beforeCooldownCount);

    // Advance past firstSplashStep + 45 while staying high above water, then plunge again ->
    // second splash must emit.
    crate->setPosition({0.f, 500.f, 0.f});
    crate->setVelocity({0.f, 0.f, 0.f}, {});
    while(world.simulationStep() < firstSplashStep + 46)
      world.tick(17);
    crate->setPosition({0.f, 20.f, 0.f});
    crate->setVelocity({0.f, -500.f, 0.f}, {});
    world.tick(17);
    CHECK(splashes.size() > beforeCooldownCount);
    CHECK(splashSteps.back() >= firstSplashStep + 45);

    // Clear WaterVelocityField so body can settle calmly and sleep in still water.
    world.setWaterVelocityField(nullptr);
    for(int i = 0; i < 1800 && (i == 0 || !crate->isSleeping()); ++i)
      world.tick(i % 3 == 2 ? 16 : 17);
    CHECK(crate->isSleeping());
    const float floatY = crate->position().y;
    CHECK(floatY > -50.f && floatY < 50.f);

    // Runtime setBuoyancyEnabled(false) wakes sleeping float and lets it sink; (true) refloats it.
    world.setBuoyancyEnabled(false);
    CHECK(!world.buoyancyEnabled());
    for(int i = 0; i < 1800 && (i == 0 || !crate->isSleeping()); ++i)
      world.tick(i % 3 == 2 ? 16 : 17);
    CHECK(crate->position().y < -300.f);

    world.setBuoyancyEnabled(true);
    CHECK(world.buoyancyEnabled());
    for(int i = 0; i < 1800 && (i == 0 || !crate->isSleeping()); ++i)
      world.tick(i % 3 == 2 ? 16 : 17);
    CHECK(crate->position().y > -50.f);

    // restoreTransform asleep in water must stay asleep and emit no splash.
    const auto countBeforeRestore = splashes.size();
    const auto floatPose = at(0.f, floatY, 0.f);
    crate->restoreTransform(floatPose, true);
    CHECK(crate->isSleeping());
    for(int i = 0; i < 60; ++i)
      world.tick(17);
    CHECK(crate->isSleeping());
    CHECK_MATRIX(crate->matrix(), floatPose);
    CHECK(splashes.size() == countBeforeRestore);

    CHECK(!Access::hasDynamicsAux(*floor));
    }

  std::error_code ec;
  std::filesystem::remove_all(tmpFieldDir, ec);
  }

// ============================================================================
// 4. Noise: Dynamic & Static Meshless C_Object, Culprit & 30-Step Cooldown
// ============================================================================
void testNoiseAndStaticSurfaceMaterial() {
  using Access = CollisionBodyLazyContractAccess;
  MockPhysicsHost host;
  int culpritStorage = 0;
  Npc* culprit = host.addNpc(&culpritStorage, "BANDIT_NOISE");

  CollisionWorld world(&host);
  std::vector<PhysicsNoise> noises;
  std::vector<uint64_t> noiseSteps;
  world.setPhysicsNoiseCallback([&](const PhysicsNoise& n) {
    noises.push_back(n);
    noiseSteps.push_back(world.simulationStep());
    });

  // Static meshless C_Object floor with explicit WOOD surface material (0 DynamicsAux allocs).
  auto woodFloor = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(20.f, 0.5f, 20.f)),
                                          at(0.f, -50.f, 0.f), 0.7f, DynamicWorld::C_Object);
  woodFloor->setNoiseProfile(MAT_WOOD, asset::MaterialGroup::WOOD, "wood_deck");
  CHECK(!Access::hasDynamicsAux(*woodFloor));

  // Verify rayCast on static meshless C_Object without PhysicVbo or DynamicsAux.
  auto metalItem = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.08f, 0.08f, 0.08f)),
                                        at(0.f, 80.f, 0.f), 0.6f, 2.f, DynamicWorld::C_Item);
  metalItem->setNoiseProfile(MAT_METAL, asset::MaterialGroup::METAL, "dagger");
  CHECK(metalItem->addImpulse({0.f, -6.f, 0.f}, culprit));

  for(int i = 0; i < 60 && noises.empty(); ++i)
    world.tick(17);

  CHECK(!noises.empty());
  CHECK(noises[0].material == MAT_METAL);
  CHECK(noises[0].surface == asset::MaterialGroup::WOOD);
  CHECK(noises[0].what == "dagger");
  CHECK(noises[0].culprit == culprit);
  const uint64_t firstNoiseStep = noiseSteps[0];

  // RayCast against C_Item retains noiseSurface on CollisionBody.
  const auto itemRay = world.rayCast({metalItem->position().x, 100.f, metalItem->position().z},
                                     {metalItem->position().x, -50.f, metalItem->position().z},
                                     1u << DynamicWorld::C_Item);
  CHECK(itemRay.hasHit && itemRay.material == asset::MaterialGroup::METAL);

  // 30-step cooldown: immediate second hard impact must be throttled.
  const size_t afterFirst = noises.size();
  metalItem->restoreTransform(at(0.f, 20.f, 0.f), false);
  CHECK(metalItem->addImpulse({0.f, -6.f, 0.f}, culprit));
  for(int i = 0; i < 10; ++i)
    world.tick(17);
  CHECK(world.simulationStep() < firstNoiseStep + 30);
  CHECK(noises.size() == afterFirst);

  // After 30+ steps, another hard impact emits again; also verify expired weak culprit resolves to nullptr.
  while(world.simulationStep() < firstNoiseStep + 31)
    world.tick(17);
  host.destroyNpc(culprit);
  metalItem->restoreTransform(at(0.f, 25.f, 0.f), false);
  metalItem->setVelocity({0.f, -500.f, 0.f}, {});
  for(int i = 0; i < 15 && noises.size() == afterFirst; ++i)
    world.tick(17);
  CHECK(noises.size() > afterFirst);
  CHECK(noiseSteps.back() >= firstNoiseStep + 30);
  CHECK(noises.back().culprit == nullptr);
  CHECK(!Access::hasDynamicsAux(*woodFloor));
  }

// ============================================================================
// 5. Item-Wake Window & itemRestTransform Recovery + suspend/resume Preservation
// ============================================================================
void testItemWakeAndRestTransform() {
  MockPhysicsHost host;
  CollisionWorld world(&host);
  world.setBBox(JPH::Vec3(-100.f, -1.f, -100.f), JPH::Vec3(100.f, 100.f, 100.f));

  const auto initialRest = at(0.f, 150.f, 0.f);
  auto item = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.05f, 0.05f, 0.05f)),
                                   initialRest, 0.7f, 0.5f, DynamicWorld::C_Item, true);

  // Initially dry and outside 8-step wake window.
  CHECK(!item->keepSleepingItem(item->position()));
  item->retainForItemWake();
  const uint64_t retainedStep = world.simulationStep();
  CHECK(item->keepSleepingItem(item->position()));

  // Window lasts 8 simulation steps (now .. now + 8).
  for(int s = 0; s < 8; ++s) {
    world.tick(17);
    CHECK(world.simulationStep() == retainedStep + static_cast<uint64_t>(s + 1));
    CHECK(item->keepSleepingItem(item->position()));
    }
  // Step 9 expires the wake window.
  world.tick(17);
  CHECK(world.simulationStep() == retainedStep + 9);
  CHECK(!item->keepSleepingItem(item->position()));

  // Nearby VirtualCharacter keeps sleeping item alive within 300 cm.
  {
    auto walker = world.createVirtualCharacter(30.f, 180.f, {100.f, 150.f, 0.f});
    CHECK(item->keepSleepingItem(item->position()));
  }
  // Clear cached characterPositions on next tick.
  world.tick(17);
  CHECK(!item->keepSleepingItem(item->position()));

  // Underworld recovery restores initialRest.
  item->setObjMatrix(at(0.f, -10500.f, 0.f));
  world.tick(17);
  CHECK_MATRIX(item->matrix(), initialRest);
  CHECK(item->isSleeping());
  CHECK(item->velocity().quadLength() == 0.f);

  // restoreTransform updates itemRestTransform, and suspend()/resume() preserves it.
  const auto updatedRest = at(50.f, 220.f, -30.f);
  item->restoreTransform(updatedRest, true);
  item->suspend();
  CHECK(!item->resident());
  item->resume();
  CHECK(item->resident());
  item->setObjMatrix(at(50.f, -10500.f, -30.f));
  world.tick(17);
  CHECK_MATRIX(item->matrix(), updatedRest);
  CHECK(item->isSleeping());

  // Tunneled recovery across a thin static sensor mesh face at y = 0.
  JPH::VertexList vertices = {{-2.f, 0.f, -2.f}, {-2.f, 0.f, 2.f}, {2.f, 0.f, 2.f}, {2.f, 0.f, -2.f}};
  JPH::IndexedTriangleList triangles = {{0u, 1u, 2u}, {0u, 2u, 3u}};
  const auto mesh = JPH::MeshShapeSettings(vertices, triangles).Create();
  CHECK(!mesh.HasError());
  auto thinFace = world.addCollisionBody(mesh.Get(), at(0.f, 0.f, 0.f), 0.7f,
                                         DynamicWorld::C_Landscape, false, true);
  const auto tunnelStart = at(0.f, 10.f, 0.f);
  auto fastItem = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.02f, 0.02f, 0.02f), 0.005f),
                                       tunnelStart, 0.7f, 1.f, DynamicWorld::C_Item, false);
  fastItem->setVelocity({0.f, -2000.f, 0.f}, {});
  world.tick(17);
  CHECK(fastItem->isSleeping());
  CHECK_NEAR(fastItem->position().y, 10.f, 0.01f);
  (void)thinFace;
  }

// ============================================================================
// 6. Trace Culprit (incl. fence sensor), Support, restsOn & History Round-Trip
// ============================================================================
void testCulpritSupportAndHistory() {
  using Access = CollisionBodyLazyContractAccess;
  MockPhysicsHost host;
  int attackerStorage = 0, walkerStorage = 0;
  Npc* attacker = host.addNpc(&attackerStorage, "HERO_FENCE");
  Npc* walker   = host.addNpc(&walkerStorage, "NPC_PUSHER");

  CollisionWorld world(&host);
  auto floor = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(20.f, 0.5f, 20.f)),
                                      at(0.f, -50.f, 0.f), 0.7f, DynamicWorld::C_Landscape);

  // Non-dynamic fence sensor: starts without DynamicsAux; setTraceCulprit lazily allocates it.
  auto fence = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(1.f, 1.f, 0.1f)),
                                      at(500.f, 100.f, 0.f), 0.7f, DynamicWorld::C_Object, false, true);
  fence->setTraceCulprit(nullptr);
  CHECK(!Access::hasDynamicsAux(*fence));
  CHECK(fence->traceCulprit().empty());
  fence->setTraceCulprit(attacker);
  CHECK(Access::hasDynamicsAux(*fence));
  CHECK(fence->traceCulprit() == "HERO_FENCE");
  fence->setTraceCulprit(nullptr);
  CHECK(fence->traceCulprit().empty());

  // Platform + crate resting on it -> restsOn() true; separated -> false.
  auto platform = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(2.f, 0.25f, 2.f)),
                                         at(0.f, 25.f, 0.f), 0.8f, DynamicWorld::C_Object, true);
  auto crate = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.4f, 0.4f, 0.4f)),
                                    at(0.f, 90.f, 0.f), 0.7f, 20.f, DynamicWorld::C_MovableVob);
  for(int i = 0; i < 15; ++i)
    world.tick(17);
  CHECK(crate->restsOn(*platform));

  // VirtualCharacter pushing crate sets touchedByNpc and traceCulprit.
  auto ch = world.createVirtualCharacter(30.f, 180.f, {-80.f, 50.f, 0.f});
  ch->move({45.f, 0.f, 0.f}, 17, 30.f, 0.8f, 75.f, walker);
  CHECK(crate->touchedByNpc());
  CHECK(crate->traceCulprit() == "NPC_PUSHER");

  // setSupport / support / history / restoreHistory round-trip (and across suspend/resume).
  CollisionWorld::CollisionBody::Support sup;
  sup.key = "PLAT_DECK_1";
  sup.local = at(12.f, 34.f, 56.f);
  crate->setSupport(sup);
  CHECK(crate->support() != nullptr);
  CHECK(crate->support()->key == "PLAT_DECK_1");
  CHECK_MATRIX(crate->support()->local, sup.local);

  crate->retainForItemWake();
  const auto savedHist = crate->history();
  CHECK(savedHist.cause == "NPC_PUSHER");
  CHECK(savedHist.wake == 8u);
  CHECK(savedHist.touched);
  CHECK(savedHist.support.key == "PLAT_DECK_1");

  auto mirror = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.4f, 0.4f, 0.4f)),
                                     at(900.f, 90.f, 0.f), 0.7f, 20.f, DynamicWorld::C_MovableVob);
  mirror->restoreHistory(savedHist);
  const auto readBack = mirror->history();
  CHECK(readBack.cause == savedHist.cause);
  CHECK(readBack.wake == savedHist.wake);
  CHECK(readBack.noise == savedHist.noise);
  CHECK(readBack.splash == savedHist.splash);
  CHECK(readBack.touched == savedHist.touched);
  CHECK(readBack.support.key == savedHist.support.key);
  CHECK_MATRIX(readBack.support.local, savedHist.support.local);

  mirror->suspend();
  CHECK(!mirror->restsOn(*platform));
  mirror->resume();
  const auto afterResume = mirror->history();
  CHECK(afterResume.cause == "NPC_PUSHER");
  CHECK(afterResume.wake == 8u);
  CHECK(afterResume.touched);
  CHECK(afterResume.support.key == "PLAT_DECK_1");

  mirror->setSupport({});
  CHECK(mirror->support() == nullptr);
  CHECK(!Access::hasDynamicsAux(*floor));
  }

// ============================================================================
// 7. Multi-Threaded tick() + Concurrent setReadOnlyQueries(true, true) Workers
// ============================================================================
void testConcurrentReadOnlyQueries() {
  using Access = CollisionBodyLazyContractAccess;
  MockPhysicsHost host;
  CollisionWorld world(&host);

  std::vector<JPH::Vec3> verts = {{-50.f, 0.f, -50.f}, {-50.f, 0.f, 50.f}, {50.f, 0.f, 50.f}, {50.f, 0.f, -50.f}};
  std::vector<uint32_t> idx = {0u, 2u, 1u, 0u, 3u, 2u};
  PhysicVbo landVbo(&verts);
  landVbo.addIndex(idx, 0u, idx.size(), asset::MaterialGroup::STONE, "arena");
  auto land = world.addChunkedLandscape(landVbo.shape(), landVbo, 0.75f);

  const uint64_t auxBeforeStatics = Access::dynamicsAuxAllocations();
  const JPH::ShapeRefC box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
  const JPH::ShapeRefC rot = makeNonZeroComRotatedShape();
  std::vector<std::unique_ptr<CollisionWorld::CollisionBody>> statics;
  statics.reserve(1024);
  for(size_t i = 0; i < 1024; ++i) {
    const float x = static_cast<float>(i % 32u) * 200.f - 3000.f;
    const float z = static_cast<float>(i / 32u) * 200.f - 3000.f;
    auto b = world.addCollisionBody((i % 2u == 0u) ? box : rot, at(x, 50.f, z), 0.7f, DynamicWorld::C_Object);
    b->setNoiseProfile(MAT_WOOD, asset::MaterialGroup::WOOD, "static_prop");
    if((i % 8u) == 0u)
      b->setLabel("concurrent_vob");
    statics.push_back(std::move(b));
    }
  const uint64_t auxAfterStatics = Access::dynamicsAuxAllocations();
  CHECK(auxAfterStatics == auxBeforeStatics);

  std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> dynamics;
  dynamics.reserve(16);
  for(size_t i = 0; i < 16; ++i) {
    const float x = static_cast<float>(i) * 150.f - 1000.f;
    auto d = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.15f, 0.15f, 0.15f)),
                                  at(x, 250.f, 0.f), 0.6f, 1.f, DynamicWorld::C_Item);
    d->setNoiseProfile(MAT_METAL, asset::MaterialGroup::METAL, "coin");
    dynamics.push_back(std::move(d));
    }

  const uint32_t queryMask = (1u << DynamicWorld::C_Landscape) |
                             (1u << DynamicWorld::C_Object) |
                             (1u << DynamicWorld::C_Item);

  std::atomic<bool> failed{false};
  const uint64_t auxBeforeConcurrent = Access::dynamicsAuxAllocations();

  for(int step = 0; step < 20; ++step) {
    world.tick(17);

    world.setReadOnlyQueries(true, true);
    std::vector<std::thread> readers;
    readers.reserve(4);
    for(int t = 0; t < 4; ++t) {
      readers.emplace_back([&, t]() {
        for(int q = 0; q < 64; ++q) {
          const size_t idxBody = static_cast<size_t>((t * 64 + q) % statics.size());
          const auto& sb = *statics[idxBody];
          const auto p = sb.position();
          const auto hit = world.rayCast({p.x, 300.f, p.z}, {p.x, -100.f, p.z}, queryMask);
          if(!hit.hasHit)
            failed.store(true, std::memory_order_relaxed);
          if(!sb.traceCulprit().empty() || sb.support() != nullptr)
            failed.store(true, std::memory_order_relaxed);
          (void)sb.label();
          (void)sb.touchedByNpc();
          const auto h = sb.history();
          if(!h.cause.empty() || h.wake != 0)
            failed.store(true, std::memory_order_relaxed);
          }
        });
      }
    for(auto& th : readers)
      th.join();
    world.setReadOnlyQueries(false, true);
    }

  CHECK(!failed.load());
  CHECK(Access::dynamicsAuxAllocations() == auxBeforeConcurrent);
  CHECK(!Access::hasDynamicsAux(*land));
  for(const auto& sb : statics)
    CHECK(!Access::hasDynamicsAux(*sb));
  }

// ============================================================================
// 8. #2711: Sleeping Items Zero-DynamicsAux & Active-Driven Sync / Buoyancy
// ============================================================================
void testSleepingItemsActiveDrivenSyncAndBuoyancy() {
  using Access = CollisionBodyLazyContractAccess;
  Settings settings;
  CHECK(Settings::exists());
  CHECK(Settings::physicsFlags().placedItems);

  struct DummyItem {
    bool placed = true;
    uint32_t matrixSyncs = 0;
    uint32_t disableCalls = 0;
    Tempest::Matrix4x4 lastMatrix = Tempest::Matrix4x4::mkIdentity();
    std::unique_ptr<CollisionWorld::DynamicBody>* ownerBody = nullptr;
    };

  MockPhysicsHost host;
  host.isPlacedItemFn = [](const Item& item) {
    return reinterpret_cast<const DummyItem&>(item).placed;
    };
  host.setPhysicsMatrixFn = [](Item& item, const Tempest::Matrix4x4& m) {
    auto& d = reinterpret_cast<DummyItem&>(item);
    ++d.matrixSyncs;
    d.lastMatrix = m;
    };
  host.setPhysicsDisableFn = [](Item& item) {
    auto& d = reinterpret_cast<DummyItem&>(item);
    ++d.disableCalls;
    if(d.ownerBody != nullptr)
      d.ownerBody->reset();
    };

  CollisionWorld world(&host);
  world.setBBox(JPH::Vec3(-500.f, -10.f, -500.f), JPH::Vec3(500.f, 500.f, 500.f));

  // Dry plateau floor covering z in [-3000, +6000] at top y = 0 cm; deep seabed at y = -600 cm;
  // water surface at y = -200 cm so dry sleepers stay dry while z < -3500 is an open basin.
  auto dryFloor = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(100.f, 0.5f, 45.f)),
                                         at(0.f, -50.f, 1500.f), 0.7f, DynamicWorld::C_Landscape);
  auto seabed = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(100.f, 0.5f, 100.f)),
                                       at(0.f, -650.f, 0.f), 0.7f, DynamicWorld::C_Landscape);
  CHECK(!Access::hasDynamicsAux(*dryFloor));
  CHECK(!Access::hasDynamicsAux(*seabed));

  world.setWaterSurfaceCallback([](const Tempest::Vec3&, float, float& surface) {
    surface = -200.f;
    return true;
    });

  constexpr size_t kSleepingItems = 256;
  constexpr size_t kSleepingVobs = 128;
  const JPH::ShapeRefC itemShape = new JPH::BoxShape(JPH::Vec3(0.1f, 0.1f, 0.1f));
  const JPH::ShapeRefC vobShape  = new JPH::BoxShape(JPH::Vec3(0.3f, 0.3f, 0.3f));

  std::vector<DummyItem> itemPayloads(kSleepingItems);
  std::vector<Tempest::Matrix4x4> itemInitialPoses;
  std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> items;
  std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> vobs;
  itemInitialPoses.reserve(kSleepingItems);
  items.reserve(kSleepingItems);
  vobs.reserve(kSleepingVobs);

  const uint64_t auxBeforeSleepers = Access::dynamicsAuxAllocations();
  for(size_t i = 0; i < kSleepingItems; ++i) {
    const float x = static_cast<float>(i % 16u) * 200.f - 1500.f;
    const float z = static_cast<float>(i / 16u) * 200.f - 1500.f;
    const auto pose = at(x, 10.f, z);
    itemInitialPoses.push_back(pose);
    auto body = world.addDynamicBody(itemShape, pose, 0.7f, 0.5f, DynamicWorld::C_Item, true);
    itemPayloads[i].placed = true;
    body->setPayload(&itemPayloads[i], DynamicWorld::P_Item);
    items.push_back(std::move(body));
    }
  for(size_t i = 0; i < kSleepingVobs; ++i) {
    const float x = static_cast<float>(i % 16u) * 200.f + 3000.f;
    const float z = static_cast<float>(i / 16u) * 200.f - 1500.f;
    auto body = world.addDynamicBody(vobShape, at(x, 30.f, z), 0.7f, 10.f, DynamicWorld::C_MovableVob, true);
    vobs.push_back(std::move(body));
    }

  // Zero DynamicsAux allocations on creation of 384 sleeping dynamic bodies.
  CHECK(Access::dynamicsAuxAllocations() == auxBeforeSleepers);
  for(const auto& b : items)
    CHECK(!Access::hasDynamicsAux(*b));
  for(const auto& b : vobs)
    CHECK(!Access::hasDynamicsAux(*b));

  // Warm-up ticks drain initial buoyancyPending + initial placed-item sync with 0 DynamicsAux allocs.
  world.tick(17);
  world.tick(17);
  CHECK(Access::dynamicsAuxAllocations() == auxBeforeSleepers);
  for(size_t i = 0; i < kSleepingItems; ++i) {
    CHECK(!Access::hasDynamicsAux(*items[i]));
    CHECK(itemPayloads[i].matrixSyncs == 1u);
    CHECK(itemPayloads[i].disableCalls == 0u);
    }
  for(const auto& b : vobs)
    CHECK(!Access::hasDynamicsAux(*b));

  // Spawn 1 unrelated active C_MovableVob crate far from all 384 sleepers and tick 20 steps:
  // item recovery, item sweeps, and item sync must visit 0 sleepers, and buoyancy must be O(active).
  auto activeCrate = world.addDynamicBody(vobShape, at(0.f, 1500.f, 4500.f), 0.7f, 10.f,
                                          DynamicWorld::C_MovableVob, false);
  CHECK(Access::hasDynamicsAux(*activeCrate));
  const uint64_t auxBeforeSteady = Access::dynamicsAuxAllocations();
  Access::resetSyncCounters(world);
  for(int s = 0; s < 20; ++s)
    world.tick(17);
  CHECK(!activeCrate->isSleeping());
  CHECK(Access::dynamicsAuxAllocations() == auxBeforeSteady);
  CHECK(Access::recoverItemVisits(world) == 0u);
  CHECK(Access::itemSweepVisits(world) == 0u);
  CHECK(Access::itemSyncVisits(world) == 0u);
  CHECK(Access::buoyancyBodyVisits(world) <= 20u);
  activeCrate.reset();

  // A. Mid-step contact wake on items[0] via falling active striker:
  //    OnBodyActivated allocates DynamicsAux ONLY on items[0], post-step sync updates its matrix,
  //    and after settling back to sleep steady-state visit counters return to 0.
  const auto p0 = items[0]->position();
  auto striker = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.15f, 0.15f, 0.15f)),
                                      at(p0.x, p0.y + 40.f, p0.z), 0.7f, 2.f,
                                      DynamicWorld::C_MovableVob, false);
  striker->setVelocity({-120.f, -300.f, -120.f}, {});
  for(int s = 0; s < 15 && !Access::hasDynamicsAux(*items[0]); ++s)
    world.tick(17);
  CHECK(Access::hasDynamicsAux(*items[0]));
  CHECK(itemPayloads[0].matrixSyncs > 1u);
  for(size_t i = 1; i < kSleepingItems; ++i)
    CHECK(!Access::hasDynamicsAux(*items[i]));

  striker.reset();
  for(int s = 0; s < 600 && !items[0]->isSleeping(); ++s)
    world.tick(17);
  CHECK(items[0]->isSleeping());
  world.tick(17);
  world.tick(17);
  Access::resetSyncCounters(world);
  for(int s = 0; s < 10; ++s)
    world.tick(17);
  CHECK(Access::recoverItemVisits(world) == 0u);
  CHECK(Access::itemSweepVisits(world) == 0u);
  CHECK(Access::itemSyncVisits(world) == 0u);
  CHECK(Access::buoyancyBodyVisits(world) == 0u);

  // B. Mid-step woken sleeper tunneling across a thin static sensor mesh is caught via
  //    OnBodyActivated sweep handoff and recovered to its pre-wake rest pose.
  {
    JPH::VertexList verts = {{-2.f, 0.f, -2.f}, {-2.f, 0.f, 2.f}, {2.f, 0.f, 2.f}, {2.f, 0.f, -2.f}};
    JPH::IndexedTriangleList tris = {{0u, 1u, 2u}, {0u, 2u, 3u}};
    const auto mesh = JPH::MeshShapeSettings(verts, tris).Create();
    CHECK(!mesh.HasError());
    auto thinFace = world.addCollisionBody(mesh.Get(), at(5000.f, 200.f, 5000.f), 0.7f,
                                           DynamicWorld::C_Landscape, false, true);
    DummyItem tunnelPayload;
    tunnelPayload.placed = true;
    auto tunnelItem = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.02f, 0.02f, 0.02f), 0.005f),
                                           at(5000.f, 210.f, 5000.f), 0.7f, 0.2f,
                                           DynamicWorld::C_Item, true);
    tunnelItem->setPayload(&tunnelPayload, DynamicWorld::P_Item);
    CHECK(!Access::hasDynamicsAux(*tunnelItem));
    world.tick(17); // complete initial buoyancy dry probe + initial sync while still sleeping
    CHECK(!Access::hasDynamicsAux(*tunnelItem));
    const uint32_t tunnelSyncsBefore = tunnelPayload.matrixSyncs;

    auto ram = world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(0.05f, 0.05f, 0.05f)),
                                    at(5000.f, 218.f, 5000.f), 0.7f, 50.f,
                                    DynamicWorld::C_MovableVob, false);
    ram->setVelocity({0.f, -3000.f, 0.f}, {});
    world.tick(17);
    CHECK(Access::hasDynamicsAux(*tunnelItem));
    CHECK(tunnelItem->isSleeping());
    CHECK_NEAR(tunnelItem->position().y, 210.f, 0.05f);
    CHECK(tunnelPayload.matrixSyncs > tunnelSyncsBefore);
    CHECK_NEAR(tunnelPayload.lastMatrix.at(3, 1), 210.f, 0.05f);
    (void)thinFace;
    }

  // C. Underworld recovery on untouched sleeping C_Item (!hasDynamicsAux),
  //    chained setObjMatrix, and suspended (stored) sleeping C_Item mutation.
  CHECK(!Access::hasDynamicsAux(*items[1]));
  const uint32_t syncsBeforeRecover = itemPayloads[1].matrixSyncs;
  items[1]->setObjMatrix(at(itemInitialPoses[1].at(3, 0), -12000.f, itemInitialPoses[1].at(3, 2)));
  world.tick(17);
  CHECK_MATRIX(items[1]->matrix(), itemInitialPoses[1]);
  CHECK(items[1]->isSleeping());
  CHECK(itemPayloads[1].matrixSyncs > syncsBeforeRecover);

  CHECK(!Access::hasDynamicsAux(*items[2]));
  items[2]->setObjMatrix(at(itemInitialPoses[2].at(3, 0), 250.f, itemInitialPoses[2].at(3, 2)));
  items[2]->setObjMatrix(at(itemInitialPoses[2].at(3, 0), -12000.f, itemInitialPoses[2].at(3, 2)));
  world.tick(17);
  CHECK_MATRIX(items[2]->matrix(), itemInitialPoses[2]);
  CHECK(items[2]->isSleeping());

  CHECK(!Access::hasDynamicsAux(*items[3]));
  items[3]->suspend();
  CHECK(!items[3]->resident());
  CHECK(!Access::hasDynamicsAux(*items[3]));
  items[3]->setObjMatrix(at(itemInitialPoses[3].at(3, 0), -12000.f, itemInitialPoses[3].at(3, 2)));
  items[3]->resume();
  CHECK(items[3]->resident());
  world.tick(17);
  CHECK_MATRIX(items[3]->matrix(), itemInitialPoses[3]);
  CHECK(items[3]->isSleeping());

  // Suspended sleeper relocated to a valid pose must refresh aux->itemRestTransform after resume.
  CHECK(!Access::hasDynamicsAux(*items[5]));
  const auto relocatedPose = at(itemInitialPoses[5].at(3, 0), 220.f, itemInitialPoses[5].at(3, 2));
  items[5]->suspend();
  items[5]->setObjMatrix(relocatedPose);
  items[5]->resume();
  world.tick(17);
  CHECK_MATRIX(items[5]->matrix(), relocatedPose);
  CHECK(items[5]->isSleeping());
  items[5]->setObjMatrix(at(relocatedPose.at(3, 0), -12000.f, relocatedPose.at(3, 2)));
  world.tick(17);
  CHECK_MATRIX(items[5]->matrix(), relocatedPose);
  CHECK(items[5]->isSleeping());

  // D. Legacy (isPlacedItem == false) sleeping C_Item: retained during 8-step wake window
  //    and while a VirtualCharacter is nearby, then disabled via setPhysicsDisable.
  {
    DummyItem legacyWakePayload;
    legacyWakePayload.placed = false;
    auto legacyWake = world.addDynamicBody(itemShape, at(2000.f, 10.f, 2000.f), 0.7f, 0.5f,
                                           DynamicWorld::C_Item, true);
    legacyWakePayload.ownerBody = &legacyWake;
    legacyWake->setPayload(&legacyWakePayload, DynamicWorld::P_Item);
    legacyWake->retainForItemWake();
    const uint64_t retainedStep = world.simulationStep();
    while(world.simulationStep() < retainedStep + 8) {
      world.tick(16);
      CHECK(legacyWakePayload.disableCalls == 0u);
      CHECK(legacyWake != nullptr);
      }
    while(world.simulationStep() < retainedStep + 9)
      world.tick(16);
    CHECK(legacyWakePayload.disableCalls == 1u);
    CHECK(legacyWake == nullptr);

    DummyItem legacyNearPayload;
    legacyNearPayload.placed = false;
    auto legacyNear = world.addDynamicBody(itemShape, at(2400.f, 10.f, 2000.f), 0.7f, 0.5f,
                                           DynamicWorld::C_Item, true);
    legacyNearPayload.ownerBody = &legacyNear;
    legacyNear->setPayload(&legacyNearPayload, DynamicWorld::P_Item);
    {
      auto walker = world.createVirtualCharacter(30.f, 180.f, {2500.f, 10.f, 2000.f});
      for(int s = 0; s < 3; ++s) {
        world.tick(17);
        CHECK(legacyNearPayload.disableCalls == 0u);
        CHECK(legacyNear != nullptr);
        }
      }
    world.tick(17);
    CHECK(legacyNearPayload.disableCalls == 1u);
    CHECK(legacyNear == nullptr);
    }

  // E. Buoyancy init & runtime toggle on sleeping bodies:
  //    underwater sleeper allocates DynamicsAux on first buoyancy init and floats;
  //    setBuoyancyEnabled(false)/(true) sinks/refloats it without allocating DynamicsAux on dry sleepers.
  {
    auto wetSleeper = world.addDynamicBody(vobShape, at(0.f, -350.f, -5000.f), 0.7f, 20.f,
                                           DynamicWorld::C_MovableVob, true);
    CHECK(!Access::hasDynamicsAux(*wetSleeper));
    for(int s = 0; s < 1800 && (s == 0 || !wetSleeper->isSleeping()); ++s)
      world.tick(s % 3 == 2 ? 16 : 17);
    CHECK(Access::hasDynamicsAux(*wetSleeper));
    CHECK(wetSleeper->isSleeping());
    CHECK(wetSleeper->position().y > -240.f);

    const uint64_t auxBeforeToggle = Access::dynamicsAuxAllocations();
    world.setBuoyancyEnabled(false);
    for(int s = 0; s < 1800 && (s == 0 || !wetSleeper->isSleeping()); ++s)
      world.tick(s % 3 == 2 ? 16 : 17);
    CHECK(wetSleeper->position().y < -450.f);

    world.setBuoyancyEnabled(true);
    for(int s = 0; s < 1800 && (s == 0 || !wetSleeper->isSleeping()); ++s)
      world.tick(s % 3 == 2 ? 16 : 17);
    CHECK(wetSleeper->position().y > -240.f);
    CHECK(Access::dynamicsAuxAllocations() == auxBeforeToggle);
    }

  // G. Same-tick wake + sleep preserves final sleeping matrix sync & returns to 0 visits.
  {
    CHECK(!Access::hasDynamicsAux(*items[4]));
    CHECK(itemPayloads[4].matrixSyncs == 1u);
    const auto movedPose = at(itemInitialPoses[4].at(3, 0) + 15.f, 10.f, itemInitialPoses[4].at(3, 2) - 10.f);
    Access::simulateSameTickWakeAndSleep(world, *items[4], movedPose);
    world.tick(17);
    CHECK(items[4]->isSleeping());
    CHECK(itemPayloads[4].matrixSyncs == 2u);
    CHECK_MATRIX(itemPayloads[4].lastMatrix, movedPose);

    Access::resetSyncCounters(world);
    for(int s = 0; s < 5; ++s)
      world.tick(17);
    CHECK(Access::recoverItemVisits(world) == 0u);
    CHECK(Access::itemSyncVisits(world) == 0u);
    }

  // Untouched dry sleepers (items[6..255] and all 128 vobs) still have zero DynamicsAux.
  for(size_t i = 6; i < kSleepingItems; ++i)
    CHECK(!Access::hasDynamicsAux(*items[i]));
  for(const auto& b : vobs)
    CHECK(!Access::hasDynamicsAux(*b));

  // H. Sweep budget (32 rays/step) exhaustion: deterministic slot order and watermark
  //    continuation when earlier active items sleep before the next step.
  {
    CollisionWorld budgetWorld(&host);
    JPH::VertexList verts = {{-50.f, 0.f, -50.f}, {-50.f, 0.f, 50.f}, {50.f, 0.f, 50.f}, {50.f, 0.f, -50.f}};
    JPH::IndexedTriangleList tris = {{0u, 1u, 2u}, {0u, 2u, 3u}};
    const auto mesh = JPH::MeshShapeSettings(verts, tris).Create();
    CHECK(!mesh.HasError());
    auto plane1 = budgetWorld.addCollisionBody(mesh.Get(), at(0.f, 0.f, 0.f), 0.7f,
                                               DynamicWorld::C_Landscape, false, true);
    auto plane2 = budgetWorld.addCollisionBody(mesh.Get(), at(0.f, -40.f, 0.f), 0.7f,
                                               DynamicWorld::C_Landscape, false, true);
    const JPH::ShapeRefC smallBox = new JPH::BoxShape(JPH::Vec3(0.02f, 0.02f, 0.02f), 0.005f);
    constexpr size_t kBudgetItems = 48;
    std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> flyers;
    flyers.reserve(kBudgetItems);
    for(size_t i = 0; i < kBudgetItems; ++i) {
      const float x = static_cast<float>(i % 8u) * 50.f - 200.f;
      const float z = static_cast<float>(i / 8u) * 50.f - 200.f;
      auto b = budgetWorld.addDynamicBody(smallBox, at(x, 10.f, z), 0.7f, 0.5f, DynamicWorld::C_Item, false);
      b->setVelocity({0.f, -2000.f, 0.f}, {});
      flyers.push_back(std::move(b));
      }
    // Step 1: all 48 cross plane1 (y=0); deterministic slot order recovers exact first 32 [0..31].
    budgetWorld.tick(17);
    for(size_t i = 0; i < 32; ++i) {
      CHECK(flyers[i]->isSleeping());
      CHECK_NEAR(flyers[i]->position().y, 10.f, 0.05f);
      }
    for(size_t i = 32; i < kBudgetItems; ++i)
      CHECK(!flyers[i]->isSleeping());
    // Step 2: remaining [32..47] cross plane2 (y=-40) and all 16 are recovered.
    budgetWorld.tick(17);
    for(size_t i = 32; i < kBudgetItems; ++i) {
      CHECK(flyers[i]->isSleeping());
      CHECK_NEAR(flyers[i]->position().y, 10.f, 0.05f);
      }

    // Second pass: 48 flyers fall in open air on step 1 (32 rays spent on [0..31], watermark = 32),
    // then [0..9] sleep before step 2 so active list shrinks to 38 ([10..47]); watermark must still
    // start at slot 32 and recover all [32..47] on step 2 without skipping slots [32..41].
    CollisionWorld watermarkWorld(&host);
    auto lowerPlane = watermarkWorld.addCollisionBody(mesh.Get(), at(0.f, -40.f, 0.f), 0.7f,
                                                      DynamicWorld::C_Landscape, false, true);
    std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> wFlyers;
    wFlyers.reserve(kBudgetItems);
    for(size_t i = 0; i < kBudgetItems; ++i) {
      const float x = static_cast<float>(i % 8u) * 50.f - 200.f;
      const float z = static_cast<float>(i / 8u) * 50.f - 200.f;
      auto b = watermarkWorld.addDynamicBody(smallBox, at(x, 10.f, z), 0.7f, 0.5f, DynamicWorld::C_Item, false);
      b->setVelocity({0.f, -2000.f, 0.f}, {});
      wFlyers.push_back(std::move(b));
      }
    watermarkWorld.tick(17); // all 48 fall from +10 to ~-23.5 (above lowerPlane y=-40); budget spent on [0..31]
    for(size_t i = 0; i < kBudgetItems; ++i)
      CHECK(!wFlyers[i]->isSleeping());
    for(size_t i = 0; i < 10; ++i)
      wFlyers[i]->restoreTransform(at(wFlyers[i]->position().x, 10.f, wFlyers[i]->position().z), true);
    watermarkWorld.tick(17); // [10..47] cross y=-40; watermark=32 recovers all [32..47] + 16 of [10..31]
    for(size_t i = 32; i < kBudgetItems; ++i) {
      CHECK(wFlyers[i]->isSleeping());
      CHECK_NEAR(wFlyers[i]->position().y, 10.f, 0.05f);
      }
    (void)plane1;
    (void)plane2;
    (void)lowerPlane;
    }

  // F. WaterVelocityField air-drag path without waterSurface stays active-driven with 0 aux on sleepers.
  const auto tmpFieldDir = std::filesystem::temp_directory_path() / "gothic_cblazy_2711_field";
  auto waterField = makeTestWaterVelocityField(tmpFieldDir);
  CHECK(waterField != nullptr);
  {
    CollisionWorld fieldWorld(&host);
    auto fieldFloor = fieldWorld.addCollisionBody(new JPH::BoxShape(JPH::Vec3(40.f, 0.5f, 40.f)),
                                                  at(0.f, -50.f, 0.f), 0.7f, DynamicWorld::C_Landscape);
    fieldWorld.setWaterVelocityField(waterField);
    const uint64_t auxBeforeFieldSleeper = Access::dynamicsAuxAllocations();
    auto drySleeper = fieldWorld.addDynamicBody(vobShape, at(0.f, 30.f, 0.f), 0.7f, 10.f,
                                                DynamicWorld::C_MovableVob, true);
    CHECK(Access::dynamicsAuxAllocations() == auxBeforeFieldSleeper);
    auto falling = fieldWorld.addDynamicBody(vobShape, at(0.f, 400.f, 0.f), 0.7f, 10.f,
                                             DynamicWorld::C_MovableVob, false);
    Access::resetSyncCounters(fieldWorld);
    for(int s = 0; s < 10; ++s)
      fieldWorld.tick(17);
    CHECK(!Access::hasDynamicsAux(*drySleeper));
    CHECK(Access::buoyancyBodyVisits(fieldWorld) <= 10u);
    CHECK(falling->position().x > 0.f);
    (void)fieldFloor;
    }
  std::error_code ec;
  std::filesystem::remove_all(tmpFieldDir, ec);
  }

} // namespace

int main() {
  testStaticZeroDynamicsAuxAndZeroAlloc();
  testLazyLabelAndLastTransform();
  testDynamicBuoyancyAndWater();
  testNoiseAndStaticSurfaceMaterial();
  testItemWakeAndRestTransform();
  testCulpritSupportAndHistory();
  testConcurrentReadOnlyQueries();
  testSleepingItemsActiveDrivenSyncAndBuoyancy();

  if(g_failCount != 0) {
    std::fprintf(stderr, "FAIL: %d collisionbody-lazy contract check(s) failed\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::printf("PASS: collisionbody-lazy contract (sizeof(CollisionBody)=%zu <= 176, DynamicsAux=%zu)\n",
              sizeof(CollisionWorld::CollisionBody), CollisionBodyLazyContractAccess::dynamicsAuxSize());
  return EXIT_SUCCESS;
  }
