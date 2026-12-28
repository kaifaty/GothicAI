// Headless asset-free contract test for MdlVisual::AuxVisualState lazy-boxing (#2700):
//   - Verifies compact sizeof(MdlVisual) (inline savings for unactivated instances) and
//     sizeof(MdlVisual::AuxVisualState), plus reports sizeof(Npc).
//   - Verifies 0-alloc cold/dormant queries, ticks, validation failures, and no-op clears
//     via global operator new counter (guarded under ASan).
//   - Verifies lazy activation, steady-state reuse, multi-field retention, and pruning back
//     to aux == nullptr across mutedPfx, ammunition (including dropAmmo bone-retention trap),
//     stateItm, item slots, physical pose (including mid-solve failure rollback), effects
//     (looped/slot/expiry/stopAnim), hnpcVisualName + inline hnpcFlagGhost, setTorch,
//     setMagicWeapon, saveStuckArrows header parity, loadStuckArrows 0-arrow no-alloc,
//     rebindAttaches across skeletons, and move semantics.
// (zero Gothic II assets, zero GPU/window).

#include "asset/modeltypes.h"
#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "graphics/mdlvisual.h"
#include "graphics/mdlvisual_internal.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "resources.h"
#include "settings.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <Tempest/Matrix4x4>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Vec>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_MDLVISUAL_AUX_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_MDLVISUAL_AUX_HAS_ASAN 1
#  else
#    define GOTHIC_MDLVISUAL_AUX_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_MDLVISUAL_AUX_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_MDLVISUAL_AUX_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_MDLVISUAL_AUX_HAS_ASAN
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
  if(size > std::numeric_limits<std::size_t>::max() - align + 1u)
    return nullptr;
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
  ScopedAllocCounter() noexcept {
    g_allocTracker.count = 0;
    g_allocTracker.bytes = 0;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    g_allocTracker.active = true;
    }
  ~ScopedAllocCounter() noexcept {
    g_allocTracker.active = false;
    std::atomic_signal_fence(std::memory_order_acq_rel);
    }
  uint64_t count() const noexcept { return g_allocTracker.count; }
  uint64_t bytes() const noexcept { return g_allocTracker.bytes; }
  ScopedAllocCounter(const ScopedAllocCounter&)            = delete;
  ScopedAllocCounter& operator=(const ScopedAllocCounter&) = delete;
  };

int g_failCount = 0;

void checkImpl(bool cond, const char* expr, int line) {
  if(cond)
    return;
  std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
  ++g_failCount;
  }

#define CHECK(expr) checkImpl(bool(expr), #expr, __LINE__)

} // namespace

#if !GOTHIC_MDLVISUAL_AUX_HAS_ASAN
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

// White-box contract access via `friend struct MdlVisualAuxLazyContract;`.
struct MdlVisualAuxLazyContract final {
  using AuxVisualState = MdlVisual::AuxVisualState;

  static_assert(!std::is_copy_constructible_v<MdlVisual> && !std::is_copy_assignable_v<MdlVisual>,
                "MdlVisual must remain non-copyable");
  static_assert(std::is_move_constructible_v<MdlVisual> && std::is_move_assignable_v<MdlVisual>,
                "MdlVisual must remain movable");
#if (defined(__LP64__) || defined(_WIN64)) && (!defined(_MSC_VER) || !defined(_DEBUG))
  static_assert(sizeof(AuxVisualState) >= 248 && sizeof(AuxVisualState) <= 272,
                "MdlVisual::AuxVisualState expected 256-264 B on 64-bit");
  static_assert(sizeof(MdlVisual) <= 816,
                "MdlVisual inline footprint must stay <= 816 B on 64-bit after AuxVisualState extraction");
#endif

  static bool hasAux(const MdlVisual& v) noexcept { return v.aux != nullptr; }
  static const AuxVisualState* auxPtr(const MdlVisual& v) noexcept { return v.aux.get(); }
  static bool hnpcFlagGhost(const MdlVisual& v) noexcept { return v.hnpcFlagGhost; }

  static size_t ammoBoneId(const MdlVisual& v) noexcept {
    return v.aux ? v.aux->ammunition.boneId : size_t(-1);
    }
  static std::string_view ammoBone(const MdlVisual& v) noexcept {
    return v.aux ? v.aux->ammunition.bone : std::string_view{};
    }
  static size_t stateItemBoneId(const MdlVisual& v) noexcept {
    return v.aux ? v.aux->stateItm.boneId : size_t(-1);
    }
  static size_t slotItemCount(const MdlVisual& v) noexcept {
    return v.aux ? v.aux->item.size() : size_t(0);
    }
  static size_t effectCount(const MdlVisual& v) noexcept {
    return v.aux ? v.aux->effects.size() : size_t(0);
    }
  static std::string_view hnpcVisualName(const MdlVisual& v) noexcept {
    return v.aux ? std::string_view(v.aux->hnpcVisualName) : std::string_view{};
    }
  static size_t renderedPoseSize(const MdlVisual& v) noexcept {
    return v.aux ? v.aux->renderedPose.size() : size_t(0);
    }
  static void rebindAttaches(MdlVisual& v, const Skeleton& sk) {
    v.rebindAttaches(sk);
    }
  static void corruptAnimatedBoneToZero(MdlVisual& v, size_t bone) {
    // Only used to exercise setPhysicalPose mid-solve failure rollback.
    auto& tr = const_cast<Tempest::Matrix4x4&>(v.pose().bone(bone));
    for(int c = 0; c < 4; ++c)
      for(int r = 0; r < 4; ++r)
        tr.set(c, r, 0.f);
    }
  };

namespace {

asset::Mat4 makeTranslation(float x, float y, float z) {
  asset::Mat4 m{};
  m[0][0] = 1.f;
  m[1][1] = 1.f;
  m[2][2] = 1.f;
  m[3][3] = 1.f;
  m[3][0] = x;
  m[3][1] = y;
  m[3][2] = z;
  return m;
  }

std::unique_ptr<Skeleton> buildSyntheticSkeleton(std::string_view name, bool alternateOrder) {
  asset::ModelHierarchy h{};
  auto addNode = [&](int16_t parent, const char* nodeName, float x, float y, float z) {
    asset::ModelHierarchyNode n{};
    n.parent_index = parent;
    n.name         = nodeName;
    n.transform    = makeTranslation(x, y, z);
    h.nodes.push_back(std::move(n));
    };

  if(!alternateOrder) {
    addNode(-1, "BIP01",        0.f,   0.f,  0.f); // 0
    addNode( 0, "BIP01 PELVIS", 0.f,  95.f,  0.f); // 1
    addNode( 1, "BIP01 SPINE",  0.f,  25.f,  0.f); // 2
    addNode( 2, "BIP01 HEAD",   0.f,  45.f,  0.f); // 3
    addNode( 2, "ZS_RIGHTHAND", 25.f, 10.f, 15.f); // 4
    addNode( 2, "ZS_LEFTHAND", -25.f, 10.f, 15.f); // 5
    addNode( 2, "ZS_BOW",        0.f, 10.f,-15.f); // 6
    addNode( 2, "ZS_SHIELD",   -15.f, 10.f,-15.f); // 7
    } else {
    addNode(-1, "BIP01",        0.f,   0.f,  0.f); // 0
    addNode( 0, "BIP01 PELVIS", 0.f,  95.f,  0.f); // 1
    addNode( 1, "BIP01 SPINE",  0.f,  25.f,  0.f); // 2
    addNode( 2, "ZS_SHIELD",   -15.f, 10.f,-15.f); // 3
    addNode( 2, "ZS_BOW",        0.f, 10.f,-15.f); // 4
    addNode( 2, "ZS_LEFTHAND", -25.f, 10.f, 15.f); // 5
    addNode( 2, "BIP01 HEAD",   0.f,  45.f,  0.f); // 6
    addNode( 2, "ZS_RIGHTHAND", 25.f, 10.f, 15.f); // 7 (shifted from 4 -> 7)
    }

  h.bbox           = {{-40.f, 0.f, -40.f}, {40.f, 180.f, 40.f}};
  h.collision_bbox = h.bbox;
  return std::make_unique<Skeleton>(h, nullptr, name);
  }

struct TempDirGuard final {
  fs::path path;
  explicit TempDirGuard(fs::path p) : path(std::move(p)) {}
  static TempDirGuard create() {
#if defined(_WIN32)
    const unsigned long pid = static_cast<unsigned long>(_getpid());
#else
    const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path p = fs::temp_directory_path() /
                 ("gothic_mdlvisual_aux_" + std::to_string(pid) + "_" + std::to_string(stamp));
    fs::create_directories(p);
    return TempDirGuard(std::move(p));
    }
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  TempDirGuard(const TempDirGuard&)            = delete;
  TempDirGuard& operator=(const TempDirGuard&) = delete;
  TempDirGuard(TempDirGuard&&)                 = default;
  TempDirGuard& operator=(TempDirGuard&&)      = default;
  };

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh;
  asset::Material mat{};
  mat.name    = "MEADOW_GRASS";
  mat.group   = asset::MaterialGroup::EARTH;
  mat.texture = "DEFAULT.TGA";
  mesh.materials.push_back(mat);

  constexpr int   N    = 8;
  constexpr float Step = 800.f;
  asset::Vec3 bmin{1e9f, 1e9f, 1e9f}, bmax{-1e9f, -1e9f, -1e9f};
  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = (float(ix) - float(N) * 0.5f) * Step;
      const float z = (float(iz) - float(N) * 0.5f) * Step;
      const float y = 0.f;
      mesh.vertices.push_back(asset::Vec3{x, y, z});
      bmin.x = std::min(bmin.x, x); bmin.y = std::min(bmin.y, y); bmin.z = std::min(bmin.z, z);
      bmax.x = std::max(bmax.x, x); bmax.y = std::max(bmax.y, y); bmax.z = std::max(bmax.z, z);
      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }
  mesh.bbox = asset::Aabb{bmin, bmax};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);
      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }
  return mesh;
  }

void prepareStandalonePackage(const fs::path& repoRoot, const fs::path& outDir) {
  const fs::path srcDir = repoRoot / "mods" / "examples" / "empty_game";
  std::error_code ec;
  fs::copy(srcDir, outDir, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
  if(ec)
    throw std::runtime_error("Failed to copy empty_game template: " + ec.message());

  const fs::path worldDir = outDir / "content" / "worlds" / "meadow";
  const auto     mesh     = buildMeadowMesh();
  const auto     manifest = writeWorldChunks(mesh, WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);
  if(manifest.chunks.empty())
    throw std::runtime_error("writeWorldChunks produced zero chunks");
  }

bool vecNear(const Tempest::Vec3& a, const Tempest::Vec3& b, float eps = 1e-3f) {
  return std::abs(a.x - b.x) <= eps && std::abs(a.y - b.y) <= eps && std::abs(a.z - b.z) <= eps;
  }

void testColdZeroAllocAndReadInvariants(const Skeleton& skel) {
  MdlVisual v;
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  v.setVisual(&skel);
  auto obj = Tempest::Matrix4x4::mkIdentity();
  obj.translate(Tempest::Vec3{100.f, 0.f, 200.f});
  v.setObjMatrix(obj, true);
  v.pose().update(1, true);
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // Prepare vectors outside the zero-alloc scope so vector setup is not counted.
  const size_t n = skel.nodes.size();
  std::vector<Tempest::Matrix4x4> validMats(n, Tempest::Matrix4x4::mkIdentity());
  std::vector<Tempest::Matrix4x4> shortMats(n - 1u, Tempest::Matrix4x4::mkIdentity());
  std::vector<size_t>             validBones = {1u};
  std::vector<size_t>             emptyBones;
  std::vector<size_t>             oobBones   = {n + 10u};

  {
    ScopedAllocCounter ac;

    CHECK(!v.hasAmmoShown());
    CHECK(v.mutedPfx().empty());
    CHECK(v.stuckArrowCount() == 0u);
    CHECK(!v.isUsingTorch());
    CHECK(v.npcEffectUnchanged("", false));
    CHECK(!v.npcEffectUnchanged("", true));
    CHECK(!v.npcEffectUnchanged("VFX_TEST", false));
    CHECK(v.canPauseAnimation());
    CHECK(v.isStaticIdle());
    CHECK(v.bodyNodesCount() == 0u);

    size_t palCount = 0;
    const auto* pal = v.skinPalette(palCount);
    CHECK(palCount == n && pal == v.pose().transform());
    CHECK(vecNear(Tempest::Vec3{v.renderedBone(1).at(3, 0), v.renderedBone(1).at(3, 1), v.renderedBone(1).at(3, 2)},
                  Tempest::Vec3{v.pose().bone(1).at(3, 0),  v.pose().bone(1).at(3, 1),  v.pose().bone(1).at(3, 2)}));

    v.setToFightMode(WeaponState::Bow, false);
    const Tempest::Vec3 bowFallback = v.mapWeaponBone();
    CHECK(vecNear(bowFallback, Tempest::Vec3{100.f, 0.f, 200.f}));
    v.setToFightMode(WeaponState::Mage, false);
    const Tempest::Vec3 mageHand = v.mapWeaponBone();
    const auto& rh = v.pose().bone(skel.findNode("ZS_RIGHTHAND"));
    CHECK(vecNear(mageHand, Tempest::Vec3{rh.at(3, 0), rh.at(3, 1), rh.at(3, 2)}));
    v.setToFightMode(WeaponState::NoWeapon, false);

    Tempest::Vec3 rayPos, rayDir;
    CHECK(v.arrowRay(rayPos, rayDir));
    Tempest::Matrix4x4 aimMat;
    Tempest::Vec3      aimBounds[2];
    CHECK(!v.aimAttachmentBounds(true, aimMat, aimBounds));

    // No-op mutators & validation failures must never allocate aux.
    v.dropAmmo();
    v.setAmmoItem(ItemView(), "");
    v.setStateItem(ItemView(), "");
    v.clearSlotItem("ZS_RIGHTHAND");
    v.clearStuckArrows();
    MdlVisual::ArrowPinProbe pinProbe{};
    CHECK(!v.stuckArrowProbe(0, pinProbe));
    v.stopEffect(0);
    v.stopLoopedEffects();
    v.setMutedPfx("");
    CHECK(!v.clearPhysicalPose());
    v.syncAttaches();
    MdlVisualAuxLazyContract::rebindAttaches(v, skel);
    v.setTextureOwner(Tempest::Vec3{100.f, 0.f, 200.f}, true);
    v.interrupt();
    v.clearVisualBody();

    v.setSlotItem(ItemView(), "");
    v.setSlotItem(ItemView(), "NO_SUCH_BONE");
    CHECK(!v.setPhysicalPose(shortMats, validBones, 1.f));
    CHECK(!v.setPhysicalPose(validMats, emptyBones, 1.f));
    CHECK(!v.setPhysicalPose(validMats, validBones, 0.f));
    CHECK(!v.setPhysicalPose(validMats, validBones, std::numeric_limits<float>::quiet_NaN()));
    CHECK(!v.setPhysicalPose(validMats, oobBones,   1.f));
    CHECK(!v.stickArrow(ItemView(), 1u, Tempest::Matrix4x4::mkIdentity(), "ARROW.3DS"));

    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // bowDump allocates a std::string return value, so check aux remains null afterwards.
  (void)v.bowDump();
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  }

void testMutedPfxLifecycle(const Skeleton& skel) {
  MdlVisual v;
  v.setVisual(&skel);
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  {
    ScopedAllocCounter ac;
    v.setMutedPfx("PEE");
    if(kCanCountAllocs)
      CHECK(ac.count() == 1u);
  }
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(v.mutedPfx() == "PEE");
  const auto* ptr = MdlVisualAuxLazyContract::auxPtr(v);

  // Overwriting mutedPfx reuses the same aux block with 0 allocations.
  {
    ScopedAllocCounter ac;
    v.setMutedPfx("PEE_ALT");
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  CHECK(MdlVisualAuxLazyContract::auxPtr(v) == ptr);
  CHECK(v.mutedPfx() == "PEE_ALT");

  // Clearing mutedPfx prunes aux back to nullptr; repeated clear allocates nothing.
  v.setMutedPfx("");
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  CHECK(v.mutedPfx().empty());
  {
    ScopedAllocCounter ac;
    v.setMutedPfx("");
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  }

void testAmmoDropTrapStateItemAndRebind(const Skeleton& skelA, const Skeleton& skelB) {
  const size_t rhA = skelA.findNode("ZS_RIGHTHAND");
  const size_t rhB = skelB.findNode("ZS_RIGHTHAND");
  const size_t lhA = skelA.findNode("ZS_LEFTHAND");
  CHECK(rhA != size_t(-1) && rhB != size_t(-1) && rhA != rhB);
  CHECK(lhA != size_t(-1));

  MdlVisual v;
  v.setVisual(&skelA);
  v.pose().update(1, true);
  v.setToFightMode(WeaponState::Bow, false);

  // Binding ammo bone (even with empty view) must allocate aux and retain bone/boneId.
  v.setAmmoItem(ItemView(), "ZS_RIGHTHAND");
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(!v.hasAmmoShown());
  CHECK(MdlVisualAuxLazyContract::ammoBone(v) == "ZS_RIGHTHAND");
  CHECK(MdlVisualAuxLazyContract::ammoBoneId(v) == rhA);

  const auto& rhMatA = v.pose().bone(rhA);
  CHECK(vecNear(v.mapWeaponBone(), Tempest::Vec3{rhMatA.at(3, 0), rhMatA.at(3, 1), rhMatA.at(3, 2)}));

  // Critical trap: dropAmmo() clears view ONLY and MUST retain ammunition.bone & boneId.
  const auto* auxBeforeDrop = MdlVisualAuxLazyContract::auxPtr(v);
  v.dropAmmo();
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::auxPtr(v) == auxBeforeDrop);
  CHECK(MdlVisualAuxLazyContract::ammoBone(v) == "ZS_RIGHTHAND");
  CHECK(MdlVisualAuxLazyContract::ammoBoneId(v) == rhA);

  // Rebinding to another skeleton must re-resolve aux->ammunition.boneId to the new index.
  v.setVisual(&skelB);
  v.pose().update(1, true);
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::ammoBone(v) == "ZS_RIGHTHAND");
  CHECK(MdlVisualAuxLazyContract::ammoBoneId(v) == rhB);

  // Clearing ammo bone clears bone/boneId and prunes aux.
  v.setAmmoItem(ItemView(), "");
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::ammoBoneId(v) == size_t(-1));

  // stateItm lifecycle + interrupt() pruning.
  v.setVisual(&skelA);
  v.setStateItem(ItemView(), "ZS_LEFTHAND");
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::stateItemBoneId(v) == lhA);
  v.interrupt();
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::stateItemBoneId(v) == size_t(-1));
  }

void testPhysicalPoseLifecycleAndRollback(const Skeleton& skel) {
  MdlVisual v;
  v.setVisual(&skel);
  v.pose().update(1, true);
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  const size_t n      = skel.nodes.size();
  const size_t pelvis = skel.findNode("BIP01 PELVIS");
  const size_t spine  = skel.findNode("BIP01 SPINE");
  CHECK(pelvis < n && spine < n);

  std::vector<Tempest::Matrix4x4> physical(n);
  for(size_t i = 0; i < n; ++i)
    physical[i] = v.pose().bone(i);
  // Shift pelvis by +20 cm in Y; weight = 0.5 -> +10 cm on pelvis AND child spine.
  physical[pelvis].set(3, 1, physical[pelvis].at(3, 1) + 20.f);

  const float animPelvisY = v.pose().bone(pelvis).at(3, 1);
  const float animSpineY  = v.pose().bone(spine).at(3, 1);

  CHECK(v.setPhysicalPose(physical, {pelvis}, 0.5f));
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::renderedPoseSize(v) == n);
  const auto* firstAux = MdlVisualAuxLazyContract::auxPtr(v);

  CHECK(std::abs(v.renderedBone(pelvis).at(3, 1) - (animPelvisY + 10.f)) < 1e-2f);
  CHECK(std::abs(v.renderedBone(spine).at(3, 1)  - (animSpineY  + 10.f)) < 1e-2f);

  size_t palCount = 0;
  const auto* pal = v.skinPalette(palCount);
  CHECK(palCount == n && pal != nullptr && pal != v.pose().transform());
  CHECK(std::abs(pal[pelvis].at(3, 1) - (animPelvisY + 10.f)) < 1e-2f);

  // Second setPhysicalPose reuses aux and vector buffers with 0 heap allocations.
  std::vector<size_t> pelvisSel = {pelvis};
  {
    ScopedAllocCounter ac;
    CHECK(v.setPhysicalPose(physical, pelvisSel, 1.0f));
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  CHECK(MdlVisualAuxLazyContract::auxPtr(v) == firstAux);
  CHECK(std::abs(v.renderedBone(pelvis).at(3, 1) - (animPelvisY + 20.f)) < 1e-2f);

  // clearPhysicalPose() restores animated pose and prunes aux.
  CHECK(v.clearPhysicalPose());
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  CHECK(std::abs(v.renderedBone(pelvis).at(3, 1) - animPelvisY) < 1e-3f);
  CHECK(v.skinPalette(palCount) == v.pose().transform());
  {
    ScopedAllocCounter ac;
    CHECK(!v.clearPhysicalPose());
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }

  // Mid-solve failure rollback: singular animated bone matrix causes blendPhysicalBone()
  // to fail after ensureAux(), triggering clearPhysicalPose() and pruning aux cleanly.
  MdlVisual vSingular;
  vSingular.setVisual(&skel);
  vSingular.pose().update(1, true);
  MdlVisualAuxLazyContract::corruptAnimatedBoneToZero(vSingular, pelvis);
  // clearPhysicalPose() returns true because renderedPose was assigned before failure.
  CHECK(vSingular.setPhysicalPose(physical, pelvisSel, 0.5f));
  CHECK(!MdlVisualAuxLazyContract::hasAux(vSingular));
  CHECK(MdlVisualAuxLazyContract::renderedPoseSize(vSingular) == 0u);
  }

struct ArrowStickingGuard final {
  int prev = 0;
  ArrowStickingGuard() {
    prev = Settings::getI("GAME", "arrow_sticking");
    Settings::setI("GAME", "arrow_sticking", 1);
    Settings::inst().refreshPhysicsFlags();
    }
  ~ArrowStickingGuard() {
    Settings::setI("GAME", "arrow_sticking", prev);
    Settings::inst().refreshPhysicsFlags();
    }
  ArrowStickingGuard(const ArrowStickingGuard&)            = delete;
  ArrowStickingGuard& operator=(const ArrowStickingGuard&) = delete;
  };

void testStuckArrowsBinaryHeaderParity(const Skeleton& skel, const Skeleton& skelOther, World& world) {
  ArrowStickingGuard guard;
  CHECK(Settings::physicsFlags().arrowSticking);

  MdlVisual v;
  v.setVisual(&skel);
  v.pose().update(1, true);
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter wr(bytes);
    Serialize fout(wr);
    fout.setContext(&world);
    fout.setEntry("arrows");
    v.saveStuckArrows(fout);
  }
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // Verify exact APR1 header format written when aux == nullptr.
  {
    Tempest::MemReader rd(bytes.data(), bytes.size());
    Serialize fin(rd);
    fin.setContext(&world);
    CHECK(fin.setEntry("arrows"));
    uint32_t    magic   = 0;
    uint16_t    version = 0;
    std::string skName;
    uint32_t    count   = 99u;
    fin.read(magic, version, skName, count);
    CHECK(magic == 0x31525041u);
    CHECK(version == 1u);
    CHECK(skName == skel.name());
    CHECK(count == 0u);
  }

  // Loading the 0-arrow stream with arrowSticking enabled must parse, succeed, and leave aux == nullptr.
  {
    Tempest::MemReader rd(bytes.data(), bytes.size());
    Serialize fin(rd);
    fin.setContext(&world);
    CHECK(fin.setEntry("arrows"));
    CHECK(v.loadStuckArrows(fin, world));
  }
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  CHECK(v.stuckArrowCount() == 0u);

  // Mismatched skeleton name must fail cleanly and leave aux == nullptr.
  MdlVisual vOther;
  vOther.setVisual(&skelOther);
  vOther.pose().update(1, true);
  {
    Tempest::MemReader rd(bytes.data(), bytes.size());
    Serialize fin(rd);
    fin.setContext(&world);
    CHECK(fin.setEntry("arrows"));
    CHECK(!vOther.loadStuckArrows(fin, world));
  }
  CHECK(!MdlVisualAuxLazyContract::hasAux(vOther));
  }

void testWorldIntegratedAuxLifecycles(const Skeleton& skel, GameSession& session, World& world, Npc& npc) {
  MdlVisual v;
  v.setVisual(&skel);
  v.pose().update(1, true);
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // 1) hnpcFlagGhost stays inline: toggling GHOST with empty effect name must NOT allocate aux.
  {
    ScopedAllocCounter ac;
    v.setNpcEffect(world, npc, "", NpcFlag::GHOST);
    CHECK(MdlVisualAuxLazyContract::hnpcFlagGhost(v));
    CHECK(v.npcEffectUnchanged("", true));
    CHECK(!v.npcEffectUnchanged("", false));
    v.setNpcEffect(world, npc, "", NpcFlag::NONE);
    CHECK(!MdlVisualAuxLazyContract::hnpcFlagGhost(v));
    CHECK(v.npcEffectUnchanged("", false));
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // Non-empty unknown effect name caches hnpcVisualName in aux so npcEffectUnchanged stays true.
  v.setNpcEffect(world, npc, "VFX_UNKNOWN_CONTRACT_SENTINEL", NpcFlag::NONE);
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::hnpcVisualName(v) == "VFX_UNKNOWN_CONTRACT_SENTINEL");
  CHECK(v.npcEffectUnchanged("VFX_UNKNOWN_CONTRACT_SENTINEL", false));
  // Clearing effect name back to "" clears hnpcVisualName and prunes aux.
  v.setNpcEffect(world, npc, "", NpcFlag::NONE);
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  CHECK(v.npcEffectUnchanged("", false));

  // 2) setTorch & setMagicWeapon dormant paths allocate nothing.
  {
    ScopedAllocCounter ac;
    v.setTorch(false, world);
    v.setMagicWeapon(Effect(), world);
    v.setMagicWeaponKey(world, SpellFxKey::Init, 0);
    if(kCanCountAllocs)
      CHECK(ac.count() == 0u);
  }
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  // In empty_game "ItLsTorchburning" does not exist; setTorch(true) must return BEFORE ensureAux().
  v.setTorch(true, world);
  CHECK(!v.isUsingTorch());
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // 3) startEffect -> stopLoopedEffects -> prune.
  v.startEffect(world, Effect(), 7, false, true);
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::effectCount(v) == 1u);
  CHECK(!v.canPauseAnimation());
  v.stopLoopedEffects();
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  CHECK(v.canPauseAnimation());

  // 4) startEffect(slot) -> stopEffect(slot) -> prune.
  v.startEffect(world, Effect(), 11, false, true);
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  v.stopEffect(11);
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // 5) Timed effect expiration inside updateAnimation() -> prune.
  CHECK(world.tickCount() > 0u);
  v.startEffect(world, Effect(), 13, false, false); // timeUntil = 0 < world.tickCount()
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  v.updateAnimation(&npc, nullptr, world, 16, false, true);
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::effectCount(v) == 0u);

  // 6) stopAnim(npc, "") clears effects and prunes aux.
  v.startEffect(world, Effect(), 17, false, true);
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  v.stopAnim(npc, "");
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // 7) setSlotItem -> clearSlotItem -> prune; setSlotItem -> interrupt -> prune.
  v.setSlotItem(ItemView(), "ZS_RIGHTHAND");
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::slotItemCount(v) == 1u);
  v.clearSlotItem("ZS_RIGHTHAND");
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  v.setSlotItem(ItemView(), "ZS_RIGHTHAND");
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  v.interrupt();
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // 8) Multi-field retention: clearing one active aux field must NOT prune while another is live.
  v.setMutedPfx("PEE");
  const auto* sharedPtr = MdlVisualAuxLazyContract::auxPtr(v);
  v.setSlotItem(ItemView(), "ZS_RIGHTHAND");
  CHECK(MdlVisualAuxLazyContract::auxPtr(v) == sharedPtr);
  v.setMutedPfx("");
  CHECK(MdlVisualAuxLazyContract::hasAux(v));
  CHECK(MdlVisualAuxLazyContract::auxPtr(v) == sharedPtr);
  CHECK(v.mutedPfx().empty());
  CHECK(MdlVisualAuxLazyContract::slotItemCount(v) == 1u);
  v.clearSlotItem("ZS_RIGHTHAND");
  CHECK(!MdlVisualAuxLazyContract::hasAux(v));

  // 9) Move construction & move assignment transfer aux cleanly.
  {
    MdlVisual src;
    src.setVisual(&skel);
    src.setMutedPfx("MOVE_TAG");
    const auto* movedPtr = MdlVisualAuxLazyContract::auxPtr(src);
    MdlVisual movedCtor(std::move(src));
    CHECK(!MdlVisualAuxLazyContract::hasAux(src));
    CHECK(MdlVisualAuxLazyContract::auxPtr(movedCtor) == movedPtr);
    CHECK(movedCtor.mutedPfx() == "MOVE_TAG");

    MdlVisual movedAssign;
    movedAssign = std::move(movedCtor);
    CHECK(!MdlVisualAuxLazyContract::hasAux(movedCtor));
    CHECK(MdlVisualAuxLazyContract::auxPtr(movedAssign) == movedPtr);
    CHECK(movedAssign.mutedPfx() == "MOVE_TAG");
    movedAssign.setMutedPfx("");
    CHECK(!MdlVisualAuxLazyContract::hasAux(movedAssign));
  }

  // 10) Save/Load round-trip on MdlVisual keeps aux == nullptr and preserves fgtMode.
  {
    Npc* dummy = world.addNpc(npc.instanceSymbol(), Tempest::Vec3{-120.f, 50.f, 0.f});
    CHECK(dummy != nullptr);
    if(dummy != nullptr) {
      MdlVisual saved;
      saved.setVisual(&skel);
      saved.setToFightMode(WeaponState::W1H, false);
      std::vector<uint8_t> bytes;
      {
        Tempest::MemWriter wr(bytes);
        Serialize fout(wr);
        fout.setContext(&world);
        fout.setEntry("visual");
        saved.save(fout, *dummy);
      }
      MdlVisual loaded;
      {
        Tempest::MemReader rd(bytes.data(), bytes.size());
        Serialize fin(rd);
        fin.setContext(&world);
        CHECK(fin.setEntry("visual"));
        loaded.load(fin, *dummy);
      }
      CHECK(loaded.fightMode() == WeaponState::W1H);
      CHECK(!MdlVisualAuxLazyContract::hasAux(loaded));
      }
  }

  // 11) Live 32-NPC tick stability smoke check on empty_game / MEADOW.ZEN (all within [-3200, 3200]).
  for(int i = 0; i < 32; ++i) {
    Npc* spawned = world.addNpc(npc.instanceSymbol(),
                                Tempest::Vec3{float(i % 8) * 120.f, 50.f, float(i / 8) * 120.f});
    CHECK(spawned != nullptr);
    }
  for(int f = 0; f < 10; ++f)
    session.tick(16);
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);

  std::printf("FOOTPRINT sizeof(MdlVisual)=%zu B | sizeof(AuxVisualState)=%zu B | "
              "sizeof(Npc)=%zu B | aux_minus_ptr=%zu B\n",
              sizeof(MdlVisual),
              sizeof(MdlVisualAuxLazyContract::AuxVisualState),
              sizeof(Npc),
              sizeof(MdlVisualAuxLazyContract::AuxVisualState) -
                  sizeof(std::unique_ptr<MdlVisualAuxLazyContract::AuxVisualState>));

  try {
    auto skelA = buildSyntheticSkeleton("TEST_SKEL_A.MDH", false);
    auto skelB = buildSyntheticSkeleton("TEST_SKEL_B.MDH", true);
    CHECK(skelA != nullptr && skelB != nullptr);

    testColdZeroAllocAndReadInvariants(*skelA);
    testMutedPfxLifecycle(*skelA);
    testAmmoDropTrapStateItemAndRebind(*skelA, *skelB);
    testPhysicalPoseLifecycleAndRollback(*skelA);

    const TempDirGuard tmpGuard = TempDirGuard::create();
    prepareStandalonePackage(repoRoot, tmpGuard.path);

    const std::string gameArg = tmpGuard.path.string();
    const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
    const char*       argv[]  = {
      "gothic-mdlvisual-aux-lazy-contract",
      "--game", gameArg.c_str(),
      "--engine-core", coreArg.c_str(),
      "-nomenu",
      "-nointro",
      };

    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(cmd.isStandaloneGame());

    Resources resources;
    Gothic    gothic;
    gothic.setupGlobalScripts();
    CHECK(gothic.isStandaloneGame());

    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    auto* world  = session->world();
    auto* hero   = session->player();
    CHECK(world != nullptr && hero != nullptr);
    if(world != nullptr && hero != nullptr) {
      session->tick(16);
      testStuckArrowsBinaryHeaderParity(*skelA, *skelB, *world);
      testWorldIntegratedAuxLifecycles(*skelA, *session, *world, *hero);
      }
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++g_failCount;
    }

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-mdlvisual-aux-lazy-contract: %d failure(s)\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::puts("PASS gothic-mdlvisual-aux-lazy-contract");
  return EXIT_SUCCESS;
  }
