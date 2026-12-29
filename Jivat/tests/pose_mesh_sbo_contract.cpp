// Headless asset-free contract test and paired A/B/B/A microbenchmarks for #2710:
//   - Pose 1-slot LayerVec SBO (eliminates eager Pose::lay.reserve(4))
//   - Pose lazy-boxed speeds & logicalInputQueue (LazyBox<T>)
//   - MeshObjects::Mesh 1-Item inlineSub SBO, lazy cpuSub, and empty-submeshId bindMesh guard
// (zero Gothic II assets, zero GPU/window).

#include "asset/modeltypes.h"
#include "asset/staticmesh.h"
#include "graphics/bounds.h"
#include "graphics/material.h"
#include "graphics/mdlvisual.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/animsample.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/mesh/xsoma_sidecar.h"
#include "graphics/meshobjects.h"
#include "graphics/objvisual.h"
#include "graphics/visualobjects.h"
#include "resources.h"
#include "savearchive.h"
#include "world/objects/itemtorchburning.h"

#include <Tempest/Matrix4x4>
#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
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
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must support nothrow move semantics");
static_assert(std::is_move_constructible_v<MeshObjects::Mesh> && std::is_move_assignable_v<MeshObjects::Mesh>,
              "MeshObjects::Mesh must remain movable");
static_assert(!std::is_copy_constructible_v<MeshObjects::Mesh> && !std::is_copy_assignable_v<MeshObjects::Mesh>,
              "MeshObjects::Mesh must remain non-copyable");

#if defined(__x86_64__) && defined(__LP64__) && !defined(_GLIBCXX_DEBUG) && !defined(_DEBUG)
static_assert(sizeof(Pose) <= 512,
              "Pose must stay <= 512 B with 1-slot LayerVec SBO and lazy speeds/logicalInputQueue");
static_assert(sizeof(MeshObjects::Mesh) == 120,
              "MeshObjects::Mesh must remain 120 B on x86_64 LP64 with inlineSub and lazy cpuSub");
static_assert(sizeof(ObjVisual) == 336,
              "ObjVisual must remain 336 B on x86_64 LP64");
static_assert(sizeof(ItemTorchBurning) == 648,
              "ItemTorchBurning must remain 648 B on x86_64 LP64");
static_assert(sizeof(MdlVisual) <= 816,
              "MdlVisual must stay <= 816 B on x86_64 LP64");
#endif

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#  define GOTHIC_POSE_MESH_SBO_HAS_SANITIZER 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#    define GOTHIC_POSE_MESH_SBO_HAS_SANITIZER 1
#  else
#    define GOTHIC_POSE_MESH_SBO_HAS_SANITIZER 0
#  endif
#else
#  define GOTHIC_POSE_MESH_SBO_HAS_SANITIZER 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_POSE_MESH_SBO_HAS_SANITIZER == 0);

#if !GOTHIC_POSE_MESH_SBO_HAS_SANITIZER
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

#if !GOTHIC_POSE_MESH_SBO_HAS_SANITIZER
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

struct PoseMeshSboContract final {
  // Pose inspection
  static size_t layCapacity(const Pose& p) noexcept { return p.lay.capacity(); }
  static size_t laySize(const Pose& p) noexcept { return p.lay.size(); }
  static const void* layData(const Pose& p) noexcept { return p.lay.data(); }
  static bool layIsInline(const Pose& p) noexcept {
    return p.lay.capacity() == 1 && p.lay.data() == &p.lay.storage.inlineLayer;
    }
  static void layResize(Pose& p, size_t n) { p.lay.resize(n); }
  static void layClear(Pose& p) noexcept { p.lay.clear(); }
  static void layPushDummy(Pose& p, const Animation::Sequence* seq, BodyState bs, uint64_t sAnim) {
    Pose::Layer l{};
    l.seq     = seq;
    l.sAnim   = sAnim;
    l.sOrigin = sAnim;
    l.bs      = bs;
    p.lay.push_back(l);
    }
  static void layPushBackSelf(Pose& p, size_t idx) { p.lay.push_back(p.lay[idx]); }
  static bool layEraseEndReturnsEnd(Pose& p) noexcept { return p.lay.erase(p.lay.end()) == p.lay.end(); }
  static bool layEraseForeignReturnsEnd(Pose& p) noexcept {
    const Pose::Layer foreign{};
    return p.lay.erase(&foreign) == p.lay.end();
    }
  static ptrdiff_t layEraseAtIndex(Pose& p, size_t idx) noexcept {
    const Pose::Layer* ret = p.lay.erase(p.lay.begin() + ptrdiff_t(idx));
    return ret - p.lay.begin();
    }
  static const Animation::Sequence* laySeqAt(const Pose& p, size_t i) noexcept { return p.lay[i].seq; }
  static uint64_t layStartAt(const Pose& p, size_t i) noexcept { return p.lay[i].sAnim; }
  static float laySpeedAt(const Pose& p, size_t i) noexcept { return p.lay[i].speed; }

  static const void* speedsPtr(const Pose& p) noexcept { return p.speeds.get(); }
  static const void* logicalInputQueuePtr(const Pose& p) noexcept { return p.logicalInputQueue.get(); }
  static size_t logicalInputQueueCapacity(const Pose& p) noexcept {
    return p.logicalInputQueue ? p.logicalInputQueue->capacity() : 0u;
    }
  static float callSpeedOf(const Pose& p, const Animation::Sequence* seq) { return p.speedOf(seq); }
  static Pose makeOriginReplay(const Pose& src) { return Pose(src, Pose::OriginReplayTag{}); }
  static void copyOriginReplay(Pose& dst, const Pose& src) { dst.copyOriginReplayFrom(src); }
  static void warmBlend(Pose& p) { (void)p.ensureBlend(); }

  // MeshObjects::Mesh inspection
  static const VisualObjects::Item* inlineSubPtr(const MeshObjects::Mesh& m) noexcept { return &m.inlineSub; }
  static const VisualObjects::Item* subPtr(const MeshObjects::Mesh& m) noexcept { return m.sub.get(); }
  static const VisualObjects::Item* subDataPtr(const MeshObjects::Mesh& m) noexcept { return m.subData(); }
  static size_t subCount(const MeshObjects::Mesh& m) noexcept { return m.subCount; }
  static const void* cpuSubPtr(const MeshObjects::Mesh& m) noexcept { return m.cpuSub.get(); }
  static const AttachBinder* binderPtr(const MeshObjects::Mesh& m) noexcept { return m.binder; }
  static bool cpuOnly(const MeshObjects::Mesh& m) noexcept { return m.cpuOnly; }
  static void appendSub(MeshObjects::Mesh& m, VisualObjects::Item&& it, size_t maxReserve) {
    m.appendSub(std::move(it), maxReserve);
    }
  static void setProto(MeshObjects::Mesh& m, const ProtoMesh* p) noexcept { m.proto = p; }
  };

namespace {

constexpr float kPi = 3.14159265358979323846f;

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
  (void)value;
#endif
  }

template <class T>
void assignCopy(T& dst, const T& src) {
  dst = src;
  }

template <class T>
void assignMove(T& dst, T& src) {
  dst = std::move(src);
  }

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4  out{};
  const float* d = m.data();
  for(unsigned col = 0; col < 4; ++col)
    out.columns[col] = {d[col * 4 + 0], d[col * 4 + 1], d[col * 4 + 2], d[col * 4 + 3]};
  return out;
  }

Tempest::Matrix4x4 makeOffset(float x, float y, float z, float yawDeg = 0.f) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  if(yawDeg != 0.f)
    m.rotateOY(yawDeg);
  return m;
  }

bool matricesExact(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  return std::memcmp(a.data(), b.data(), 16 * sizeof(float)) == 0;
  }

bool combatLayerExact(const Pose::CombatLayer& a, const Pose::CombatLayer& b) {
  return a.sequence == b.sequence &&
         a.start == b.start &&
         a.origin == b.origin &&
         a.time == b.time &&
         std::bit_cast<uint32_t>(a.speed) == std::bit_cast<uint32_t>(b.speed) &&
         a.combination == b.combination &&
         a.state == b.state;
  }

asset::ModelHierarchy makeHumanoidHierarchy(size_t totalBones) {
  asset::ModelHierarchy src{};
  auto add = [&](const char* boneName, int16_t parent, const Tempest::Matrix4x4& local) -> int16_t {
    asset::ModelHierarchyNode node{};
    node.name         = boneName;
    node.parent_index = parent;
    node.transform    = toAssetMat4(local);
    src.nodes.push_back(std::move(node));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root   = add("BIP01", -1, makeOffset(0.f, 0.f, 0.f));
  const int16_t pelvis = add("BIP01 PELVIS", root, makeOffset(0.f, 95.f, 0.f));
  const int16_t spine  = add("BIP01 SPINE", pelvis, makeOffset(0.f, 12.f, 0.f));
  const int16_t neck   = add("BIP01 NECK", spine, makeOffset(0.f, 40.f, 0.f));
  (void)add("BIP01 HEAD", neck, makeOffset(0.f, 15.f, 0.f));
  const int16_t rHand  = add("BIP01 R HAND", neck, makeOffset(-35.f, -5.f, 0.f));
  (void)add("ZS_RIGHTHAND", rHand, makeOffset(0.f, 2.f, 0.f, 180.f));
  const int16_t lHand  = add("BIP01 L HAND", neck, makeOffset(35.f, -5.f, 0.f));
  (void)add("ZS_LEFTHAND", lHand, makeOffset(0.f, 1.f, 0.f));

  while(src.nodes.size() < totalBones) {
    const std::string extraName = "BONE_" + std::to_string(src.nodes.size());
    (void)add(extraName.c_str(), spine, makeOffset(float(src.nodes.size() % 5), 1.f, 0.f));
    }
  src.bbox.min       = {-50.f, 0.f, -30.f};
  src.bbox.max       = { 50.f, 180.f, 30.f};
  src.collision_bbox = src.bbox;
  return src;
  }

asset::ModelAnimation makeModelAnimation(const asset::ModelHierarchy& h,
                                         std::string name,
                                         uint32_t layer,
                                         uint32_t numFrames,
                                         float fps,
                                         float phaseBias) {
  asset::ModelAnimation anim{};
  anim.name        = std::move(name);
  anim.layer       = layer;
  anim.fps         = fps;
  anim.frame_count = numFrames;

  const size_t n = h.nodes.size();
  anim.node_indices.reserve(n);
  for(size_t b = 0; b < n; ++b)
    anim.node_indices.push_back(uint32_t(b));

  anim.samples.reserve(size_t(numFrames) * n);
  for(uint32_t f = 0; f < numFrames; ++f) {
    const float u = numFrames > 1 ? float(f) / float(numFrames - 1) : 0.f;
    for(size_t b = 0; b < n; ++b) {
      asset::AnimationSample smp{};
      smp.position = {
        h.nodes[b].transform.columns[3].x + 1.5f * std::sin(2.f * kPi * u + phaseBias + float(b) * 0.13f),
        h.nodes[b].transform.columns[3].y + 1.0f * std::cos(2.f * kPi * u + phaseBias),
        h.nodes[b].transform.columns[3].z + 2.0f * std::sin(kPi * u + phaseBias * 0.5f)
        };
      const float ax = 0.2f * std::sin(2.f * kPi * u + phaseBias + float(b) * 0.09f);
      const float ay = 0.15f * std::cos(2.f * kPi * u + phaseBias * 0.7f);
      const asset::Quat q{std::cos(ax * 0.5f) * std::cos(ay * 0.5f),
                          std::sin(ax * 0.5f) * std::cos(ay * 0.5f),
                          std::cos(ax * 0.5f) * std::sin(ay * 0.5f),
                          std::sin(ax * 0.5f) * std::sin(ay * 0.5f)};
      const float qlen = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
      smp.rotation = {q.w / qlen, q.x / qlen, q.y / qlen, q.z / qlen};
      anim.samples.push_back(smp);
      }
    }
  return anim;
  }

struct AnimRigFixture final {
  asset::ModelHierarchy             hierarchy;
  std::unique_ptr<Animation>        animation;
  std::unique_ptr<Skeleton>         skeleton;
  AnimationSolver                   solver;
  const Animation::Sequence*        seqRun      = nullptr;
  const Animation::Sequence*        seqMobsi    = nullptr;
  const Animation::Sequence*        seqWalk     = nullptr;
  const Animation::Sequence*        seqAttack   = nullptr;
  const Animation::Sequence*        seqParade   = nullptr;
  const Animation::Sequence*        seqItemIn   = nullptr;
  const Animation::Sequence*        seqItemLoop = nullptr;
  const Animation::Sequence*        seqItemOut  = nullptr;
  const Animation::Sequence*        seqTrans    = nullptr;
  const Animation::Sequence*        seqNext     = nullptr;
  const Animation::Sequence*        seqAccent   = nullptr;
  };

AnimRigFixture makeAnimRigFixture(size_t totalBones, std::string_view name) {
  AnimRigFixture fx;
  fx.hierarchy = makeHumanoidHierarchy(totalBones);

  asset::ModelScript script{};
  std::vector<asset::ModelAnimation> preloaded;

  auto addAni = [&](std::string aniName, uint32_t layer, uint32_t frames, float fps, float phase,
                    std::string next = "", asset::AnimationFlags flags = asset::AnimationFlags::MOVE,
                    std::vector<int32_t> defWindow = {}, std::vector<int32_t> defHitEnd = {},
                    std::vector<asset::MdsEventTag> events = {}) {
    asset::MdsAnimation hdr{};
    hdr.name       = aniName;
    hdr.layer      = layer;
    hdr.flags      = flags;
    hdr.next       = std::move(next);
    hdr.blend_in   = 0.1f;
    hdr.blend_out  = 0.15f;
    hdr.direction  = asset::AnimationDirection::FORWARD;
    hdr.first_frame = 0;
    hdr.last_frame  = int32_t(frames > 0 ? frames - 1 : 0);
    hdr.fps        = fps;
    hdr.speed      = 1.f;
    hdr.collision_volume_scale = 1.f;
    hdr.events      = std::move(events);

    if(!defWindow.empty()) {
      asset::MdsEventTag ev{};
      ev.type   = asset::MdsEventType::COMBO_WINDOW;
      ev.frames = std::move(defWindow);
      hdr.events.push_back(std::move(ev));
      }
    if(!defHitEnd.empty()) {
      asset::MdsEventTag ev{};
      ev.type   = asset::MdsEventType::HIT_END;
      ev.frames = std::move(defHitEnd);
      hdr.events.push_back(std::move(ev));
      }
    script.animations.push_back(std::move(hdr));
    preloaded.push_back(makeModelAnimation(fx.hierarchy, std::move(aniName), layer, frames, fps, phase));
    };

  addAni("S_RUN",         1,  10, 25.f, 0.1f, "S_RUN");
  addAni("S_MOBSI1",      1,  1,  25.f, 0.2f, "S_MOBSI1", asset::AnimationFlags::IDLE);
  addAni("S_WALK",        1,  10, 25.f, 0.3f, "S_WALK");
  addAni("S_1HATTACK",    2,  16, 25.f, 0.4f, "", asset::AnimationFlags::MOVE, {2, 10}, {12});
  addAni("T_1HPARADE_0",  5,  8,  25.f, 0.5f, "", asset::AnimationFlags::MOVE, {0, 6});
  addAni("T_POTION_STAND_2_S0", 12, 4, 25.f, 0.6f, "S_POTION_S0");
  addAni("S_POTION_S0",   12, 6,  25.f, 0.7f, "S_POTION_S0");
  addAni("T_POTION_S0_2_STAND", 12, 4, 25.f, 0.8f, "");
  addAni("T_TRANS_A",     18, 4,  25.f, 0.9f, "S_NEXT_B");
  addAni("S_NEXT_B",      25, 8,  25.f, 1.0f, "S_NEXT_B");
  addAni("S_ACCENT",      30, 6,  25.f, 1.1f, "S_ACCENT");

  fx.animation = std::make_unique<Animation>(script, name, preloaded);
  fx.skeleton  = std::make_unique<Skeleton>(fx.hierarchy, fx.animation.get(), name);
  fx.solver.setSkeleton(fx.skeleton.get());

  fx.seqRun      = fx.skeleton->sequence("S_RUN");
  fx.seqMobsi    = fx.skeleton->sequence("S_MOBSI1");
  fx.seqWalk     = fx.skeleton->sequence("S_WALK");
  fx.seqAttack   = fx.skeleton->sequence("S_1HATTACK");
  fx.seqParade   = fx.skeleton->sequence("T_1HPARADE_0");
  fx.seqItemIn   = fx.skeleton->sequence("T_POTION_STAND_2_S0");
  fx.seqItemLoop = fx.skeleton->sequence("S_POTION_S0");
  fx.seqItemOut  = fx.skeleton->sequence("T_POTION_S0_2_STAND");
  fx.seqTrans    = fx.skeleton->sequence("T_TRANS_A");
  fx.seqNext     = fx.skeleton->sequence("S_NEXT_B");
  fx.seqAccent   = fx.skeleton->sequence("S_ACCENT");

  require(fx.seqRun && fx.seqMobsi && fx.seqWalk && fx.seqAttack && fx.seqParade &&
          fx.seqItemIn && fx.seqItemLoop && fx.seqItemOut && fx.seqTrans && fx.seqNext && fx.seqAccent,
          "synthetic Animation sequences must all resolve");
  return fx;
  }

Animation::Sequence makeXsomaOnlySequence(std::string name, uint32_t numFrames = 8, float fpsRate = 25.f) {
  Animation::Sequence seq{};
  seq.name     = std::move(name);
  seq.layer    = 1;
  seq.animCls  = Animation::Loop;
  auto clip    = std::make_shared<Animation::XsomaClipData>();
  clip->key              = "TEST:" + seq.name;
  clip->skeletonName     = "HUM_RIG_SOMA.MDH";
  clip->layerMask        = Animation::XsomaClipData::LayerMask::FullBody;
  clip->loop             = true;
  clip->timing.numFrames = numFrames;
  clip->timing.fpsRate   = fpsRate;
  clip->timing.hasMoveTr = true;
  clip->timing.moveTr    = {0.f, 0.f, 80.f};
  for(uint32_t f = 0; f + 1 < numFrames; ++f)
    clip->timing.tr.push_back({0.f, 0.f, 80.f * float(f) / float(numFrames - 1)});
  seq.xsoma = std::move(clip);
  return seq;
  }

asset::StaticMesh makeSyntheticAssetStaticMesh(std::initializer_list<const char*> texNames) {
  asset::StaticMesh sm{};
  sm.bbox = {{-10.f, -10.f, -10.f}, {10.f, 10.f, 10.f}};

  const std::array<Tempest::Vec3, 4> pts = {{
    {-5.f, 0.f, -5.f}, {5.f, 0.f, -5.f}, {5.f, 5.f, 5.f}, {-5.f, 5.f, 5.f},
    }};
  for(const auto& p : pts)
    sm.positions.push_back({p.x, p.y, p.z});

  sm.sub_meshes.resize(texNames.size());
  size_t idx = 0;
  for(const char* tex : texNames) {
    auto& sub = sm.sub_meshes[idx];
    sub.mat.texture = tex;
    sub.mat.group   = asset::MaterialGroup::WOOD;
    for(uint16_t v = 0; v < 4; ++v)
      sub.wedges.push_back({{0.f, 1.f, 0.f}, {float(v) * 0.25f, float(idx) * 0.25f}, v});
    sub.triangles.push_back({{0, 1, 2}});
    sub.triangles.push_back({{0, 2, 3}});
    ++idx;
    }
  return sm;
  }

// ============================================================================
// 1. Pose 0-Alloc Invariants (Construction, Lazy Boxes, OriginReplay, 0/1-Layer)
// ============================================================================

void testPoseZeroAllocInvariants() {
  const AnimRigFixture fx = makeAnimRigFixture(32, "POSE_SBO_ZERO_ALLOC.MDS");
  const Animation::Sequence xsomaOnly = makeXsomaOnlySequence("S_XSOMA_ONLY", 8, 25.f);

  // 1a) Default Pose construction & dormant operations -> 0 heap allocations.
  {
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ac(allocs, bytes);
      Pose p;
      require(PoseMeshSboContract::layCapacity(p) == 1u, "fresh Pose must have LayerVec capacity == 1");
      require(PoseMeshSboContract::laySize(p) == 0u, "fresh Pose must have 0 layers");
      require(PoseMeshSboContract::layIsInline(p), "fresh Pose must point to inlineLayer");
      require(PoseMeshSboContract::speedsPtr(p) == nullptr, "fresh Pose speeds must be null");
      require(PoseMeshSboContract::logicalInputQueuePtr(p) == nullptr, "fresh Pose logicalInputQueue must be null");

      require(p.logicalDefaultSpeeds().empty(), "readOrEmpty speeds must be empty");
      require(p.logicalInputs().empty(), "readOrEmpty logicalInputs must be empty");
      require(PoseMeshSboContract::callSpeedOf(p, fx.seqRun) == 1.f, "default speedOf must be 1.f");
      require(PoseMeshSboContract::callSpeedOf(p, nullptr) == 1.f, "null seq speedOf must be 1.f");

      p.setAnimSpeed("S_RUN", 1.f);
      p.recordLogicalWeapon(WeaponState::W1H, false);
      p.clearLogicalInputs();
      p.disableLogicalInputs();

      require(PoseMeshSboContract::speedsPtr(p) == nullptr, "no-op setAnimSpeed(..., 1.f) must keep speeds null");
      require(PoseMeshSboContract::logicalInputQueuePtr(p) == nullptr,
              "disabled recordLogicalWeapon must keep logicalInputQueue null");
    }
    if(kCanCountAllocs && (allocs != 0 || bytes != 0)) {
      std::fprintf(stderr, "FAIL: dormant Pose construction/queries allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(bytes));
      std::exit(EXIT_FAILURE);
      }
  }

  // 1b) Unbound single-layer startAnim + update + stopAnim / stopAllAnim + LayerVec::resize(0/1) -> 0 allocs.
  {
    Pose p;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ac(allocs, bytes);
      require(p.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1000), "unbound startAnim");
      require(PoseMeshSboContract::laySize(p) == 1u && PoseMeshSboContract::layIsInline(p),
              "1st layer must use inlineLayer");
      (void)p.update(1016, true);
      require(p.stopAnim("S_RUN"), "unbound stopAnim");
      require(PoseMeshSboContract::laySize(p) == 0u && PoseMeshSboContract::layIsInline(p),
              "stopAnim must keep inline capacity == 1");

      require(p.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1032), "unbound startAnim 2");
      (void)p.update(1048, true);
      p.stopAllAnim();

      PoseMeshSboContract::layResize(p, 1u);
      require(PoseMeshSboContract::laySize(p) == 1u && PoseMeshSboContract::layIsInline(p) &&
              PoseMeshSboContract::laySeqAt(p, 0) == nullptr,
              "resize(1) must zero-initialize inlineLayer without allocating");
      PoseMeshSboContract::layResize(p, 0u);
      require(PoseMeshSboContract::laySize(p) == 0u && PoseMeshSboContract::layIsInline(p),
              "resize(0) must stay inline");

      // 0-layer & 1-layer copy/move on unbound Pose
      require(p.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1064), "unbound startAnim 3");
      Pose copy1(p);
      Pose copy0;
      copy0 = copy1;
      Pose moved1(std::move(copy1));
      Pose moveAssigned;
      moveAssigned = std::move(moved1);
      require(PoseMeshSboContract::laySize(copy0) == 1u && PoseMeshSboContract::layIsInline(copy0),
              "copied 1-layer Pose must remain inline");
      require(PoseMeshSboContract::laySize(moveAssigned) == 1u && PoseMeshSboContract::layIsInline(moveAssigned),
              "moved 1-layer Pose must remain inline");
      require(PoseMeshSboContract::laySize(moved1) == 0u && PoseMeshSboContract::layIsInline(moved1),
              "moved-from 1-layer Pose must be empty inline");
    }
    if(kCanCountAllocs && (allocs != 0 || bytes != 0)) {
      std::fprintf(stderr, "FAIL: unbound 1-layer Pose ops allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(bytes));
      std::exit(EXIT_FAILURE);
      }
  }

  // 1c) Bound 1-frame mobsi steady update -> 0 allocs; X-SOMA-only startAnim + 16 updates + stopAnim/stopAllAnim -> 0 allocs.
  {
    Pose pMobsi;
    pMobsi.setSkeleton(fx.skeleton.get());
    require(pMobsi.startAnim(fx.solver, fx.seqMobsi, 0, BS_MOBINTERACT, Pose::Force, 1000), "startAnim mobsi");
    pMobsi.update(1000, true);
    require(PoseMeshSboContract::layIsInline(pMobsi), "mobsi 1-layer must stay inline");

    uint64_t mAllocs = 0, mBytes = 0;
    {
      ScopedAllocCounter ac(mAllocs, mBytes);
      for(uint64_t f = 1; f <= 8; ++f)
        pMobsi.update(1000u + f * 16u, false);
      require(pMobsi.stopAnim("S_MOBSI1"), "stopAnim mobsi");
      require(pMobsi.startAnim(fx.solver, fx.seqMobsi, 0, BS_MOBINTERACT, Pose::Force, 1200), "restart mobsi");
      pMobsi.stopAllAnim();
    }
    if(kCanCountAllocs && (mAllocs != 0 || mBytes != 0)) {
      std::fprintf(stderr, "FAIL: 1-frame mobsi Pose allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(mAllocs), static_cast<unsigned long long>(mBytes));
      std::exit(EXIT_FAILURE);
      }

    // Warm AnimBlend's first-ever transition (lazy pend/off allocation), then verify restart + update allocates 0 B.
    require(pMobsi.startAnim(fx.solver, fx.seqMobsi, 0, BS_MOBINTERACT, Pose::Force, 1200), "warm mobsi switch");
    pMobsi.update(1200, true);
    uint64_t mRestartAllocs = 0, mRestartBytes = 0;
    {
      ScopedAllocCounter ac(mRestartAllocs, mRestartBytes);
      require(pMobsi.stopAnim("S_MOBSI1"), "stopAnim mobsi 2");
      require(pMobsi.startAnim(fx.solver, fx.seqMobsi, 0, BS_MOBINTERACT, Pose::Force, 1400), "restart mobsi 2");
      pMobsi.update(1400, true);
      pMobsi.stopAllAnim();
    }
    if(kCanCountAllocs && (mRestartAllocs != 0 || mRestartBytes != 0)) {
      std::fprintf(stderr, "FAIL: warmed 1-frame mobsi restart allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(mRestartAllocs), static_cast<unsigned long long>(mRestartBytes));
      std::exit(EXIT_FAILURE);
      }

    Pose pXsoma;
    pXsoma.setSkeleton(fx.skeleton.get());
    pXsoma.setUseXsomaSidecars(true);
    uint64_t xAllocs = 0, xBytes = 0;
    {
      ScopedAllocCounter ac(xAllocs, xBytes);
      require(pXsoma.startAnim(fx.solver, &xsomaOnly, 0, BS_RUN, Pose::Force, 1000), "startAnim xsomaOnly");
      for(uint64_t f = 0; f < 16; ++f)
        pXsoma.update(1000u + f * 16u, true);
      require(pXsoma.stopAnim("S_XSOMA_ONLY"), "stopAnim xsomaOnly");
      require(pXsoma.startAnim(fx.solver, &xsomaOnly, 0, BS_RUN, Pose::Force, 1500), "restart xsomaOnly");
      pXsoma.update(1500, true);
      pXsoma.stopAllAnim();
    }
    if(kCanCountAllocs && (xAllocs != 0 || xBytes != 0)) {
      std::fprintf(stderr, "FAIL: X-SOMA-only 1-layer Pose allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(xAllocs), static_cast<unsigned long long>(xBytes));
      std::exit(EXIT_FAILURE);
      }
    require(!pXsoma.hasBlendAllocated() && PoseMeshSboContract::layIsInline(pXsoma),
            "X-SOMA-only Pose must stay inline without AnimBlend allocation");
  }

  // 1d) Warmed BoneSlab + AnimBlend: single-layer startAnim + update + stopAnim/stopAllAnim -> 0 allocs.
  {
    Pose pWarm;
    pWarm.setSkeleton(fx.skeleton.get());
    PoseMeshSboContract::warmBlend(pWarm);
    require(pWarm.boneSlabBytes() > 0 && pWarm.hasBlendAllocated() && pWarm.isBlendPrepared(),
            "warmed Pose must have BoneSlab and prepared AnimBlend");

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ac(allocs, bytes);
      require(pWarm.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1000), "warm startAnim");
      for(uint64_t f = 0; f < 6; ++f)
        (void)pWarm.update(1000u + f * 16u, true);
      require(pWarm.stopAnim("S_RUN"), "warm stopAnim");
      pWarm.stopAllAnim();
    }
    if(kCanCountAllocs && (allocs != 0 || bytes != 0)) {
      std::fprintf(stderr, "FAIL: warmed BoneSlab+AnimBlend 1-layer Pose allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(bytes));
      std::exit(EXIT_FAILURE);
      }
    require(PoseMeshSboContract::layIsInline(pWarm) &&
            PoseMeshSboContract::speedsPtr(pWarm) == nullptr &&
            PoseMeshSboContract::logicalInputQueuePtr(pWarm) == nullptr,
            "warmed 1-layer Pose must keep inline LayerVec and null LazyBoxes");
  }

  // 1e) OriginReplay copy & copy-from-shrunk-to-1-layer -> 0 allocs & inline capacity == 1.
  {
    Pose rich;
    rich.enableLogicalInputs();
    rich.setAnimSpeed("S_RUN", 1.25f);
    require(rich.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1000), "rich layer 1");
    require(rich.startAnim(fx.solver, fx.seqAttack, 0, BS_HIT, Pose::Force, 1016), "rich layer 2");
    require(rich.startAnim(fx.solver, fx.seqParade, 0, BS_PARADE, Pose::Force, 1032), "rich layer 3");
    require(PoseMeshSboContract::layCapacity(rich) >= 4u && !PoseMeshSboContract::layIsInline(rich),
            "3-layer Pose must overflow to heap LayerVec");
    require(PoseMeshSboContract::speedsPtr(rich) != nullptr &&
            PoseMeshSboContract::logicalInputQueuePtr(rich) != nullptr,
            "rich Pose must have allocated speeds and logicalInputQueue");

    // OriginReplay ignores layers, speeds, logicalInputQueue -> 0 allocs when bones.count == 0.
    Pose replayDst;
    uint64_t rAllocs = 0, rBytes = 0;
    {
      ScopedAllocCounter ac(rAllocs, rBytes);
      Pose replay(PoseMeshSboContract::makeOriginReplay(rich));
      PoseMeshSboContract::copyOriginReplay(replayDst, rich);
      require(PoseMeshSboContract::layIsInline(replay) && PoseMeshSboContract::laySize(replay) == 0u,
              "OriginReplay must leave lay inline and empty");
      require(PoseMeshSboContract::speedsPtr(replay) == nullptr &&
              PoseMeshSboContract::logicalInputQueuePtr(replay) == nullptr,
              "OriginReplay must leave speeds and logicalInputQueue null");
    }
    if(kCanCountAllocs && (rAllocs != 0 || rBytes != 0)) {
      std::fprintf(stderr, "FAIL: OriginReplay copy allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(rAllocs), static_cast<unsigned long long>(rBytes));
      std::exit(EXIT_FAILURE);
      }

    // Shrink rich back to 1 layer and clear speeds/logicalInputs -> copying it does 0 allocs & stays inline!
    require(rich.stopAnim("S_1HATTACK") && rich.stopAnim("T_1HPARADE_0"), "shrink rich to 1 layer");
    rich.setAnimSpeed("S_RUN", 1.f);
    rich.disableLogicalInputs();
    require(rich.combatLayerCount() == 1u, "shrunk rich must have 1 layer");
    require(PoseMeshSboContract::layCapacity(rich) >= 4u, "shrunk source retains heap capacity");

    Pose populatedDst;
    populatedDst.setAnimSpeed("S_WALK", 0.8f);
    populatedDst.enableLogicalInputs();
    populatedDst.recordLogicalWeapon(WeaponState::Bow, true);

    uint64_t sAllocs = 0, sBytes = 0;
    {
      ScopedAllocCounter ac(sAllocs, sBytes);
      Pose copyShrunk(rich);
      require(PoseMeshSboContract::layIsInline(copyShrunk) && PoseMeshSboContract::laySize(copyShrunk) == 1u,
              "copying shrunk-to-1-layer Pose must stay inline with 0 heap allocs");
      require(PoseMeshSboContract::speedsPtr(copyShrunk) == nullptr &&
              PoseMeshSboContract::logicalInputQueuePtr(copyShrunk) == nullptr,
              "copying empty-LazyBox Pose must keep LazyBoxes null");

      // Copy-assign from empty LazyBox Pose must free destination's boxes.
      populatedDst = rich;
      require(PoseMeshSboContract::speedsPtr(populatedDst) == nullptr &&
              PoseMeshSboContract::logicalInputQueuePtr(populatedDst) == nullptr,
              "copy-assigning empty LazyBox Pose must free destination boxes");
      require(populatedDst.combatLayerCount() == 1u &&
              PoseMeshSboContract::laySeqAt(populatedDst, 0) == fx.seqRun,
              "copy-assigning shrunk-to-1-layer Pose must preserve layer 0");
    }
    if(kCanCountAllocs && (sAllocs != 0 || sBytes != 0)) {
      std::fprintf(stderr, "FAIL: copy-from-shrunk-to-1-layer allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(sAllocs), static_cast<unsigned long long>(sBytes));
      std::exit(EXIT_FAILURE);
      }
  }
  }

// ============================================================================
// 2. Multi-Layer Pose Parity, Lifecycle, Save/Load, LazyBox Parity
// ============================================================================

void testPoseMultiLayerAndLazyBoxParity() {
  AnimRigFixture fx = makeAnimRigFixture(32, "POSE_SBO_PARITY.MDS");

  // 2a) 2..5 layers: startAnim, sorting, processLayers, AnimBlend transitions, hitStop, setLayerSpeed,
  //     continueCombo, stopWalkAnim, interrupt, interruptItemUse, save/load round-trip, move/copy.
  {
    Pose p;
    p.setSkeleton(fx.skeleton.get());

    require(p.startAnim(fx.solver, fx.seqAccent, 0, BS_NONE, Pose::Force, 1000), "start layer 30");
    require(p.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1000), "start layer 1");
    require(PoseMeshSboContract::layCapacity(p) >= 4u && !PoseMeshSboContract::layIsInline(p),
            "2 layers must promote LayerVec to heap");
    require(p.startAnim(fx.solver, fx.seqAttack, 0, BS_HIT, Pose::Force, 1016), "start layer 2");
    require(p.startAnim(fx.solver, fx.seqParade, 0, BS_PARADE, Pose::Force, 1032), "start layer 5");
    require(p.startAnim(fx.solver, fx.seqTrans, 0, BodyState(BS_NONE | BS_FLAG_INTERRUPTABLE), Pose::Force, 1048),
            "start layer 18");
    require(p.combatLayerCount() == 5u && p.logicalLayerCount() == 5u, "5 layers active");

    // Verify sorted order by Sequence::layer: 1, 2, 5, 18, 30
    const uint32_t expectedOrder[5] = {1u, 2u, 5u, 18u, 30u};
    for(size_t i = 0; i < 5; ++i) {
      const auto cl = p.combatLayer(i, 1064);
      const auto ll = p.logicalLayer(i);
      require(cl.sequence->layer == expectedOrder[i], "layers must stay sorted by layer index");
      require(ll.sequence == cl.sequence && ll.origin == cl.origin, "logicalLayer parity");
      }
    const auto allLayers = p.combatLayers(1064);
    require(allLayers.size() == 5u, "combatLayers size must equal 5");
    for(size_t i = 0; i < 5; ++i)
      require(combatLayerExact(p.combatLayer(i, 1064), allLayers[i]), "combatLayer parity");

    // Drive AnimBlend across multiple frames & transitions
    p.update(1064, true);
    p.setLayerSpeed(fx.seqRun, 1.5f, 1080);
    p.hitStop(1200, 0.25f);
    p.update(1120, true);
    p.update(1220, true); // ends hitStop

    // processLayers transitions T_TRANS_A (layer 18) -> S_NEXT_B (layer 25) and re-sorts
    p.processLayers(fx.solver, 1250);
    require(p.isInAnim("S_NEXT_B") && !p.isInAnim("T_TRANS_A"), "processLayers must advance transition");
    for(size_t i = 1; i < p.combatLayerCount(); ++i)
      require(p.combatLayer(i - 1, 1250).sequence->layer <= p.combatLayer(i, 1250).sequence->layer,
              "processLayers must re-sort layers when layer index changes");

    // continueCombo on attack layer (250 ms elapsed is inside COMBO_WINDOW [80..400] ms)
    p.update(1266, true);
    require(p.continueCombo(fx.solver, fx.seqAttack, BS_HIT, 1266) == fx.seqAttack,
            "continueCombo must advance within COMBO_WINDOW");
    require(p.comboLength() == 1u, "comboLength must increment to 1");

    // Save / Load round-trip of multi-layer Pose (including bone transforms and layers)
    std::vector<uint8_t> archiveBytes;
    {
      Tempest::MemWriter wr(archiveBytes);
      SaveArchive out(wr);
      out.setEntry("pose");
      p.save(out);
    }

    Pose loaded;
    loaded.setSkeleton(fx.skeleton.get());
    // Pre-grow loaded to heap first so shrinking via load() is also exercised
    PoseMeshSboContract::layPushDummy(loaded, fx.seqRun, BS_RUN, 1);
    PoseMeshSboContract::layPushDummy(loaded, fx.seqWalk, BS_WALK, 2);
    {
      Tempest::MemReader rd(archiveBytes);
      SaveArchive in(rd);
      require(in.setEntry("pose"), "pose archive entry must exist");
      loaded.load(in, fx.solver);
    }
    require(loaded.combatLayerCount() == p.combatLayerCount(), "loaded Pose must preserve layer count");
    for(size_t i = 0; i < p.combatLayerCount(); ++i)
      require(loaded.combatLayer(i, 1266).sequence == p.combatLayer(i, 1266).sequence,
              "loaded Pose must preserve layer sequences");
    for(size_t b = 0; b < p.boneCount(); ++b)
      require(matricesExact(loaded.bone(b), p.bone(b)), "loaded Pose bones must match saved Pose");

    // Copy & move of heap-backed LayerVec (>1 layers)
    Pose heapCopy(p);
    require(heapCopy.combatLayerCount() == p.combatLayerCount(), "heap LayerVec copy ctor count");
    for(size_t i = 0; i < p.combatLayerCount(); ++i)
      require(combatLayerExact(heapCopy.combatLayer(i, 1266), p.combatLayer(i, 1266)),
              "heap LayerVec copy ctor parity");

    Pose heapAssign;
    heapAssign = heapCopy;
    require(heapAssign.combatLayerCount() == p.combatLayerCount(), "heap LayerVec copy assign count");

    // Move heap -> inline destination, then inline -> heap destination
    Pose inlineDst;
    inlineDst = std::move(heapCopy);
    require(inlineDst.combatLayerCount() == p.combatLayerCount(), "move heap->inline count");
    require(PoseMeshSboContract::laySize(heapCopy) == 0u && PoseMeshSboContract::layIsInline(heapCopy),
            "moved-from heap LayerVec must reset to empty inline");

    // heapAssign has heap storage; move-assign empty inline into it -> frees heap & becomes inline
    Pose emptyInline;
    heapAssign = std::move(emptyInline);
    require(PoseMeshSboContract::laySize(heapAssign) == 0u && PoseMeshSboContract::layIsInline(heapAssign),
            "move-assign inline into heap Pose must reset to empty inline");

    // Move-construct heap -> new Pose, then move-assign heap -> heap
    Pose movedHeapCtor(std::move(inlineDst));
    Pose heapDst2;
    PoseMeshSboContract::layPushDummy(heapDst2, fx.seqRun, BS_RUN, 10);
    PoseMeshSboContract::layPushDummy(heapDst2, fx.seqWalk, BS_WALK, 20);
    heapDst2 = std::move(movedHeapCtor);
    require(heapDst2.combatLayerCount() == p.combatLayerCount(), "move-assign heap->heap count");
    require(PoseMeshSboContract::laySize(movedHeapCtor) == 0u && PoseMeshSboContract::layIsInline(movedHeapCtor),
            "moved-from heap Pose must be empty inline");

    // stopWalkAnim & interrupt
    require(p.stopWalkAnim(), "stopWalkAnim must remove BS_RUN layer");
    require(!p.isInAnim("S_RUN"), "S_RUN must be removed by stopWalkAnim");
    p.interrupt();
  }

  // 2b) interruptItemUse() (exercises LayerVec::erase at head, middle, and tail) & resize() zero-init
  {
    Pose p;
    p.setSkeleton(fx.skeleton.get());
    require(p.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1000), "layer 1");
    require(p.setAnimItem(fx.solver, 1000, "POTION", 1) == fx.seqItemIn, "item layer 12");
    require(p.startAnim(fx.solver, fx.seqAccent, 0, BS_NONE, Pose::Force, 1000), "layer 30");
    require(p.combatLayerCount() == 3u, "3 layers before interruptItemUse");
    p.interruptItemUse();
    require(p.combatLayerCount() == 2u, "interruptItemUse must erase middle BS_ITEMINTERACT layer");
    require(p.combatLayer(0, 1000).sequence == fx.seqRun && p.combatLayer(1, 1000).sequence == fx.seqAccent,
            "remaining layers must shift cleanly after LayerVec::erase");

    // Head and tail erase via interruptItemUse
    Pose pHead;
    PoseMeshSboContract::layPushDummy(pHead, fx.seqItemIn, BS_ITEMINTERACT, 10);
    PoseMeshSboContract::layPushDummy(pHead, fx.seqAccent, BS_NONE, 20);
    pHead.interruptItemUse();
    require(pHead.combatLayerCount() == 1u && PoseMeshSboContract::laySeqAt(pHead, 0) == fx.seqAccent,
            "head LayerVec::erase must leave tail element");

    Pose pTail;
    PoseMeshSboContract::layPushDummy(pTail, fx.seqRun, BS_RUN, 10);
    PoseMeshSboContract::layPushDummy(pTail, fx.seqItemIn, BS_ITEMINTERACT, 20);
    pTail.interruptItemUse();
    require(pTail.combatLayerCount() == 1u && PoseMeshSboContract::laySeqAt(pTail, 0) == fx.seqRun,
            "tail LayerVec::erase must leave head element");

    // clear() + resize() and resize(4) -> resize(1) -> resize(4) must never expose stale Layer fields
    PoseMeshSboContract::layClear(p);
    PoseMeshSboContract::layResize(p, 3u);
    for(size_t i = 0; i < 3u; ++i)
      require(PoseMeshSboContract::laySeqAt(p, i) == nullptr &&
              PoseMeshSboContract::layStartAt(p, i) == 0u &&
              PoseMeshSboContract::laySpeedAt(p, i) == 1.f,
              "resize after clear on heap LayerVec must zero-init fresh slots");

    // LayerVec::push_back self-aliasing: inline (1->2) and heap reallocation (4->5)
    Pose pSelf;
    PoseMeshSboContract::layPushDummy(pSelf, fx.seqRun, BS_RUN, 777u);
    require(PoseMeshSboContract::layIsInline(pSelf) && PoseMeshSboContract::laySize(pSelf) == 1u,
            "precondition: 1 inline layer before self-alias push_back");
    PoseMeshSboContract::layPushBackSelf(pSelf, 0u);
    require(!PoseMeshSboContract::layIsInline(pSelf) && PoseMeshSboContract::layCapacity(pSelf) >= 4u &&
            PoseMeshSboContract::laySize(pSelf) == 2u,
            "inline self-alias push_back must promote to heap");
    require(PoseMeshSboContract::laySeqAt(pSelf, 0) == fx.seqRun &&
            PoseMeshSboContract::laySeqAt(pSelf, 1) == fx.seqRun &&
            PoseMeshSboContract::layStartAt(pSelf, 1) == 777u,
            "inline self-alias push_back must copy element before reallocating");

    PoseMeshSboContract::layPushDummy(pSelf, fx.seqWalk, BS_WALK, 888u);
    PoseMeshSboContract::layPushDummy(pSelf, fx.seqAccent, BS_NONE, 999u);
    require(PoseMeshSboContract::laySize(pSelf) == 4u && PoseMeshSboContract::layCapacity(pSelf) == 4u,
            "precondition: count == cap == 4 before heap growth self-alias push_back");
    PoseMeshSboContract::layPushBackSelf(pSelf, 2u);
    require(PoseMeshSboContract::laySize(pSelf) == 5u && PoseMeshSboContract::layCapacity(pSelf) >= 8u &&
            PoseMeshSboContract::laySeqAt(pSelf, 4) == fx.seqWalk &&
            PoseMeshSboContract::layStartAt(pSelf, 4) == 888u,
            "heap growth self-alias push_back must preserve copied element");

    // Heap LayerVec::resize(4) -> resize(1) -> resize(4) zero-initializes regrown slots [1..3]
    PoseMeshSboContract::layResize(pSelf, 1u);
    require(PoseMeshSboContract::laySize(pSelf) == 1u &&
            PoseMeshSboContract::laySeqAt(pSelf, 0) == fx.seqRun &&
            PoseMeshSboContract::layStartAt(pSelf, 0) == 777u,
            "resize(1) must preserve slot 0");
    PoseMeshSboContract::layResize(pSelf, 4u);
    require(PoseMeshSboContract::laySize(pSelf) == 4u &&
            PoseMeshSboContract::laySeqAt(pSelf, 0) == fx.seqRun,
            "resize(4) after resize(1) must keep slot 0");
    for(size_t i = 1; i < 4u; ++i)
      require(PoseMeshSboContract::laySeqAt(pSelf, i) == nullptr &&
              PoseMeshSboContract::layStartAt(pSelf, i) == 0u &&
              PoseMeshSboContract::laySpeedAt(pSelf, i) == 1.f,
              "resize(4) after resize(1) must zero-init regrown slots [1..3]");

    // LayerVec::erase bounds, return value & 1-element inline erase
    Pose pEraseInline;
    PoseMeshSboContract::layPushDummy(pEraseInline, fx.seqRun, BS_RUN, 111u);
    require(PoseMeshSboContract::layEraseEndReturnsEnd(pEraseInline) && PoseMeshSboContract::laySize(pEraseInline) == 1u,
            "erase(end()) on inline LayerVec must be a no-op returning end()");
    require(PoseMeshSboContract::layEraseForeignReturnsEnd(pEraseInline) && PoseMeshSboContract::laySize(pEraseInline) == 1u,
            "erase(out-of-range) on inline LayerVec must be a no-op returning end()");
    require(PoseMeshSboContract::layEraseAtIndex(pEraseInline, 0u) == 0 &&
            PoseMeshSboContract::laySize(pEraseInline) == 0u &&
            PoseMeshSboContract::layIsInline(pEraseInline),
            "erase(begin()) on 1-element inline LayerVec must return end() (index 0) and empty");

    Pose pEraseHeap;
    PoseMeshSboContract::layPushDummy(pEraseHeap, fx.seqRun, BS_RUN, 1u);
    PoseMeshSboContract::layPushDummy(pEraseHeap, fx.seqWalk, BS_WALK, 2u);
    PoseMeshSboContract::layPushDummy(pEraseHeap, fx.seqAccent, BS_NONE, 3u);
    require(PoseMeshSboContract::layEraseEndReturnsEnd(pEraseHeap) && PoseMeshSboContract::laySize(pEraseHeap) == 3u,
            "erase(end()) on heap LayerVec must be a no-op returning end()");
    require(PoseMeshSboContract::layEraseForeignReturnsEnd(pEraseHeap) && PoseMeshSboContract::laySize(pEraseHeap) == 3u,
            "erase(out-of-range) on heap LayerVec must be a no-op returning end()");
    require(PoseMeshSboContract::layEraseAtIndex(pEraseHeap, 1u) == 1 &&
            PoseMeshSboContract::laySize(pEraseHeap) == 2u &&
            PoseMeshSboContract::laySeqAt(pEraseHeap, 0) == fx.seqRun &&
            PoseMeshSboContract::laySeqAt(pEraseHeap, 1) == fx.seqAccent,
            "erase(begin()+1) on heap LayerVec must return shifted index 1");

    // Self-copy and self-move on inline & heap Pose
    Pose pSelfInline;
    require(pSelfInline.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 500u), "inline self-assign setup");
    assignCopy(pSelfInline, pSelfInline);
    assignMove(pSelfInline, pSelfInline);
    require(PoseMeshSboContract::layIsInline(pSelfInline) && PoseMeshSboContract::laySize(pSelfInline) == 1u &&
            PoseMeshSboContract::laySeqAt(pSelfInline, 0) == fx.seqRun,
            "self-copy and self-move on inline Pose must preserve layer");

    Pose pSelfHeap;
    require(pSelfHeap.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 500u) &&
            pSelfHeap.startAnim(fx.solver, fx.seqAttack, 0, BS_HIT, Pose::Force, 516u) &&
            pSelfHeap.startAnim(fx.solver, fx.seqAccent, 0, BS_NONE, Pose::Force, 532u),
            "heap self-assign setup");
    assignCopy(pSelfHeap, pSelfHeap);
    assignMove(pSelfHeap, pSelfHeap);
    require(!PoseMeshSboContract::layIsInline(pSelfHeap) && pSelfHeap.combatLayerCount() == 3u &&
            pSelfHeap.combatLayer(0, 532u).sequence == fx.seqRun &&
            pSelfHeap.combatLayer(2, 532u).sequence == fx.seqAccent,
            "self-copy and self-move on heap Pose must preserve all layers");
  }

  // 2c) Save / Load round-trip shrinking a multi-layer Pose back to 0 layers
  {
    Pose emptyPose;
    emptyPose.setSkeleton(fx.skeleton.get());
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter wr(bytes);
      SaveArchive out(wr);
      out.setEntry("pose");
      emptyPose.save(out);
    }

    Pose loaded;
    loaded.setSkeleton(fx.skeleton.get());
    require(loaded.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 100), "pre-fill 1");
    require(loaded.startAnim(fx.solver, fx.seqAttack, 0, BS_HIT, Pose::Force, 100), "pre-fill 2");
    require(loaded.combatLayerCount() == 2u, "pre-fill 2 layers");
    {
      Tempest::MemReader rd(bytes);
      SaveArchive in(rd);
      require(in.setEntry("pose"), "empty pose entry");
      loaded.load(in, fx.solver);
    }
    require(loaded.combatLayerCount() == 0u && !loaded.hasAnim(), "load of 0-layer Pose must clear layers");
  }

  // 2d) speeds & logicalInputQueue parity, capacity reuse on clearLogicalInputs, free on disableLogicalInputs
  {
    Pose p;
    p.setSkeleton(fx.skeleton.get());

    p.setAnimSpeed("S_RUN", 1.75f);
    p.setAnimSpeed("S_WALK", 0.6f);
    require(PoseMeshSboContract::speedsPtr(p) != nullptr, "non-1.f setAnimSpeed must allocate speeds");
    require(p.logicalDefaultSpeeds().size() == 2u, "2 speeds stored");
    require(PoseMeshSboContract::callSpeedOf(p, fx.seqRun) == 1.75f, "speedOf S_RUN == 1.75");
    require(PoseMeshSboContract::callSpeedOf(p, fx.seqWalk) == 0.6f, "speedOf S_WALK == 0.6");
    require(PoseMeshSboContract::callSpeedOf(p, fx.seqAttack) == 1.f, "unlisted speedOf == 1.0");

    // Update & erase back to 1.f
    p.setAnimSpeed("S_RUN", 2.0f);
    require(PoseMeshSboContract::callSpeedOf(p, fx.seqRun) == 2.0f, "updated speedOf S_RUN == 2.0");
    p.setAnimSpeed("S_RUN", 1.f);
    require(PoseMeshSboContract::callSpeedOf(p, fx.seqRun) == 1.f && p.logicalDefaultSpeeds().size() == 1u,
            "setting speed back to 1.f erases entry");

    // logicalInputQueue lifecycle
    p.enableLogicalInputs();
    p.recordLogicalWeapon(WeaponState::W1H, false);
    require(p.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1000), "recorded startAnim");
    p.setAnimSpeed("S_ACCENT", 1.2f);
    p.setLayerSpeed(fx.seqRun, 1.3f, 1016);
    p.hitStop(1100, 0.5f);
    require(p.stopAnim("S_RUN"), "recorded stopAnim");
    require(PoseMeshSboContract::logicalInputQueuePtr(p) != nullptr && p.logicalInputs().size() >= 5u,
            "enabled logicalInputQueue must record events");

    const size_t capBeforeClear = PoseMeshSboContract::logicalInputQueueCapacity(p);
    const void*  boxBeforeClear = PoseMeshSboContract::logicalInputQueuePtr(p);
    p.clearLogicalInputs();
    require(p.logicalInputs().empty() &&
            PoseMeshSboContract::logicalInputQueuePtr(p) == boxBeforeClear &&
            PoseMeshSboContract::logicalInputQueueCapacity(p) == capBeforeClear,
            "clearLogicalInputs must retain LazyBox and vector capacity");

    // Re-recording up to capBeforeClear must allocate 0 times on logicalInputQueue
    uint64_t qAllocs = 0, qBytes = 0;
    {
      ScopedAllocCounter ac(qAllocs, qBytes);
      p.recordLogicalWeapon(WeaponState::Bow, true);
      p.recordLogicalWeapon(WeaponState::NoWeapon, false);
      require(p.logicalInputs().size() == 2u, "re-recorded 2 weapon inputs");
    }
    if(kCanCountAllocs && (qAllocs != 0 || qBytes != 0)) {
      std::fprintf(stderr, "FAIL: clearLogicalInputs capacity reuse allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(qAllocs), static_cast<unsigned long long>(qBytes));
      std::exit(EXIT_FAILURE);
      }

    // Deep copy of populated LazyBoxes -> independent boxes
    Pose pCopy(p);
    require(PoseMeshSboContract::speedsPtr(pCopy) != nullptr &&
            PoseMeshSboContract::speedsPtr(pCopy) != PoseMeshSboContract::speedsPtr(p),
            "copied Pose must allocate independent speeds box");
    require(PoseMeshSboContract::logicalInputQueuePtr(pCopy) != nullptr &&
            PoseMeshSboContract::logicalInputQueuePtr(pCopy) != PoseMeshSboContract::logicalInputQueuePtr(p),
            "copied Pose must allocate independent logicalInputQueue box");
    require(pCopy.logicalDefaultSpeeds().size() == p.logicalDefaultSpeeds().size() &&
            pCopy.logicalInputs().size() == p.logicalInputs().size(),
            "copied LazyBox contents must match");

    p.disableLogicalInputs();
    require(PoseMeshSboContract::logicalInputQueuePtr(p) == nullptr && p.logicalInputs().empty(),
            "disableLogicalInputs must free logicalInputQueue box");
    require(pCopy.logicalInputs().size() == 2u, "disabling original must not affect copy");
  }
  }

// ============================================================================
// 3. MeshObjects::Mesh SBO, Lazy cpuSub, Lifecycle & bindMesh Guard
// ============================================================================

void testMeshObjectsSboAndBindGuard() {
  const AnimRigFixture fx = makeAnimRigFixture(16, "MESH_SBO_SKEL.MDS");

  // 3a) Default MeshObjects::Mesh: 0 allocs on construct/move/teardown, subCount == 0, sub == nullptr, cpuSub == nullptr.
  {
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ac(allocs, bytes);
      MeshObjects::Mesh m;
      require(PoseMeshSboContract::subCount(m) == 0u, "default Mesh subCount == 0");
      require(PoseMeshSboContract::subPtr(m) == nullptr, "default Mesh sub == nullptr");
      require(PoseMeshSboContract::cpuSubPtr(m) == nullptr, "default Mesh cpuSub == nullptr");
      require(PoseMeshSboContract::subDataPtr(m) == PoseMeshSboContract::inlineSubPtr(m),
              "default Mesh subData() == &inlineSub");
      require(PoseMeshSboContract::inlineSubPtr(m)->isEmpty(), "default Mesh inlineSub isEmpty()");
      require(m.isEmpty() && m.nodesCount() == 0u, "default Mesh isEmpty()");

      MeshObjects::Mesh moved(std::move(m));
      MeshObjects::Mesh moveAssigned;
      moveAssigned = std::move(moved);
      require(PoseMeshSboContract::subCount(moveAssigned) == 0u &&
              PoseMeshSboContract::subPtr(moveAssigned) == nullptr &&
              PoseMeshSboContract::cpuSubPtr(moveAssigned) == nullptr,
              "moved empty Mesh keeps zero counts and null pointers");
    }
    if(kCanCountAllocs && (allocs != 0 || bytes != 0)) {
      std::fprintf(stderr, "FAIL: default Mesh construct/move/teardown allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(bytes));
      std::exit(EXIT_FAILURE);
      }
  }

  // 3b) cpuOnly 0-node Mesh: 0 allocs on construct/setObjMatrix/move/teardown (cpuSub == nullptr).
  //     Scoped Resources is required by StaticMesh::initSubMeshes -> Material::Material when sub_meshes is non-empty,
  //     and is destroyed before 3c so 3c verifies Resources::inst == nullptr skip behavior.
  {
    Resources resources;

    const asset::StaticMesh emptyAssetSm = makeSyntheticAssetStaticMesh({});
    const PackedMesh        emptyPacked(emptyAssetSm, PackedMesh::PK_Visual);
    const StaticMesh        emptySm(emptyPacked);

    const asset::StaticMesh filteredAssetSm = makeSyntheticAssetStaticMesh({"WALL_A.TGA", "FLOOR_B.TGA"});
    const PackedMesh        filteredPacked(filteredAssetSm, PackedMesh::PK_Visual);
    const StaticMesh        filteredSm(filteredPacked);

    const ProtoMesh emptyProto(fx.hierarchy, nullptr, "EMPTY_CPU_PROTO.MDH");

    MeshObjects cpuOwner;
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ac(allocs, bytes);
      MeshObjects::Mesh m0(cpuOwner, emptySm, 0, false);
      MeshObjects::Mesh mFilt(cpuOwner, filteredSm, 1, false); // version != 0 filters out texNames without 'V'/'C'
      MeshObjects::Mesh mProto(cpuOwner, emptyProto, 0, 0, 0, false);

      require(PoseMeshSboContract::cpuOnly(m0) && PoseMeshSboContract::cpuSubPtr(m0) == nullptr && m0.nodesCount() == 0u,
              "cpuOnly 0-submesh StaticMesh must keep cpuSub == nullptr");
      require(PoseMeshSboContract::cpuOnly(mFilt) && PoseMeshSboContract::cpuSubPtr(mFilt) == nullptr && mFilt.nodesCount() == 0u,
              "cpuOnly version-filtered 0-node StaticMesh must keep cpuSub == nullptr");
      require(PoseMeshSboContract::cpuOnly(mProto) && PoseMeshSboContract::cpuSubPtr(mProto) == nullptr && mProto.nodesCount() == 0u,
              "cpuOnly 0-submesh ProtoMesh must keep cpuSub == nullptr");

      m0.setObjMatrix(makeOffset(10.f, 20.f, 30.f));
      mFilt.setObjMatrix(makeOffset(1.f, 2.f, 3.f));
      mProto.setObjMatrix(makeOffset(4.f, 5.f, 6.f));

      assignMove(m0, m0); // self-move on empty cpuOnly Mesh
      MeshObjects::Mesh moved(std::move(mFilt));
      require(PoseMeshSboContract::cpuSubPtr(moved) == nullptr && moved.nodesCount() == 0u,
              "moved 0-node cpuOnly Mesh keeps cpuSub == nullptr");
    }
    if(kCanCountAllocs && (allocs != 0 || bytes != 0)) {
      std::fprintf(stderr, "FAIL: cpuOnly 0-node Mesh allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(bytes));
      std::exit(EXIT_FAILURE);
      }
  }

  // 3c) subCount == 1 via PoseMeshSboContract::appendSub: 0 allocs on construct/append/mutators/move/teardown,
  //     and setSkeleton(&skel) with empty proto->submeshId skips Resources::bindMesh (provable since Resources::inst == nullptr).
  {
    const ProtoMesh emptySubProto(fx.hierarchy, nullptr, "GUARD_EMPTY_SUBMESH.MDH");
    require(emptySubProto.submeshId.empty(), "emptySubProto must have empty submeshId");

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ac(allocs, bytes);
      MeshObjects::Mesh m;
      PoseMeshSboContract::appendSub(m, VisualObjects::Item{}, 1u);

      require(PoseMeshSboContract::subCount(m) == 1u, "subCount == 1 after 1st appendSub");
      require(PoseMeshSboContract::subPtr(m) == nullptr, "subCount == 1 must keep sub == nullptr");
      require(PoseMeshSboContract::cpuSubPtr(m) == nullptr, "non-cpuOnly must keep cpuSub == nullptr");
      require(PoseMeshSboContract::subDataPtr(m) == PoseMeshSboContract::inlineSubPtr(m),
              "subCount == 1 must use inlineSub");
      require(m.nodesCount() == 1u, "nodesCount() == 1");

      // Null-owner Item{} mutators (never call setStaticActive or Item::material/bounds/position/mesh/meshSlice/vertexRange!)
      m.setVisible(true);
      m.setAsGhost(false);
      m.setFatness(0.5f);
      m.setWind(asset::AnimationType::NONE, 0.f);
      m.setRootSlope(0u);
      m.setWrinkles({0.f, 0.f, 0.f, 0.f});
      m.setTexturePosition({10.f, 0.f, 10.f});
      m.setTextureCategory(ResourceTypes::TextureCategory::Dynamic);
      m.setObjMatrix(makeOffset(10.f, 20.f, 30.f));
      m.startMMAnim("NONE", 1.f, 1000u, false);
      m.setMMShape("NONE", 0u, 1u, 0.5f, 1.f);
      require(m.morphWeight("NONE") == 0.f, "null-owner morphWeight must return 0");
      require(m.morphSample("NONE", 1000u).intensity == 0.f, "null-owner morphSample must return zero intensity");

      // Guard proof: Resources::inst is nullptr in this test executable; entering bindMesh would crash.
      PoseMeshSboContract::setProto(m, &emptySubProto);
      m.setSkeleton(fx.skeleton.get());
      require(PoseMeshSboContract::binderPtr(m) == nullptr,
              "setSkeleton with empty proto->submeshId must skip bindMesh and leave binder == nullptr");
      m.setSkeleton(nullptr);
      require(PoseMeshSboContract::binderPtr(m) == nullptr, "setSkeleton(nullptr) clears binder");

      MeshObjects::Mesh moved(std::move(m));
      require(PoseMeshSboContract::subCount(moved) == 1u &&
              PoseMeshSboContract::subPtr(moved) == nullptr &&
              PoseMeshSboContract::subDataPtr(moved) == PoseMeshSboContract::inlineSubPtr(moved),
              "move ctor preserves 1-item inlineSub without heap allocation");
      require(PoseMeshSboContract::subCount(m) == 0u && PoseMeshSboContract::subPtr(m) == nullptr,
              "moved-from 1-item Mesh resets subCount to 0");

      MeshObjects::Mesh moveAssigned;
      assignMove(moveAssigned, moveAssigned); // self-move on empty Mesh
      moveAssigned = std::move(moved);
      assignMove(moveAssigned, moveAssigned); // self-move on 1-item inlineSub Mesh
      require(PoseMeshSboContract::subCount(moveAssigned) == 1u &&
              PoseMeshSboContract::subPtr(moveAssigned) == nullptr,
              "move assign preserves 1-item inlineSub without heap allocation");
    }
    if(kCanCountAllocs && (allocs != 0 || bytes != 0)) {
      std::fprintf(stderr, "FAIL: 1-Item inlineSub Mesh allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(bytes));
      std::exit(EXIT_FAILURE);
      }
  }

  // 3d) subCount == 3 via PoseMeshSboContract::appendSub: 1 -> 2 promotion clears inlineSub, sets sub != nullptr,
  //     2 -> 3 reuses sub[cap=3] with 0 extra allocs, move ctor/assign & teardown work cleanly.
  {
    MeshObjects::Mesh m;
    PoseMeshSboContract::appendSub(m, VisualObjects::Item{}, 3u);
    require(PoseMeshSboContract::subCount(m) == 1u && PoseMeshSboContract::subPtr(m) == nullptr,
            "step 1: inlineSub active");

    PoseMeshSboContract::appendSub(m, VisualObjects::Item{}, 3u);
    const VisualObjects::Item* heapBuf = PoseMeshSboContract::subPtr(m);
    require(heapBuf != nullptr, "step 2 (1->2 promotion): sub must be non-null");
    require(PoseMeshSboContract::subDataPtr(m) == heapBuf, "subData() must point to heap sub");
    require(PoseMeshSboContract::inlineSubPtr(m)->isEmpty(), "1->2 promotion must clear inlineSub");
    require(PoseMeshSboContract::subCount(m) == 2u, "step 2: subCount == 2");

    uint64_t step3Allocs = 0, step3Bytes = 0;
    {
      ScopedAllocCounter ac(step3Allocs, step3Bytes);
      PoseMeshSboContract::appendSub(m, VisualObjects::Item{}, 3u);
    }
    if(kCanCountAllocs && (step3Allocs != 0 || step3Bytes != 0)) {
      std::fprintf(stderr, "FAIL: 2->3 appendSub reallocated (%llu allocs, %llu B)\n",
                   static_cast<unsigned long long>(step3Allocs), static_cast<unsigned long long>(step3Bytes));
      std::exit(EXIT_FAILURE);
      }
    require(PoseMeshSboContract::subPtr(m) == heapBuf && PoseMeshSboContract::subCount(m) == 3u,
            "step 3: sub pointer unchanged and subCount == 3");

    m.setVisible(false);
    m.setObjMatrix(makeOffset(5.f, 6.f, 7.f));

    MeshObjects::Mesh moved(std::move(m));
    require(PoseMeshSboContract::subPtr(moved) == heapBuf && PoseMeshSboContract::subCount(moved) == 3u,
            "move ctor transfers heap sub buffer and subCount == 3");
    require(PoseMeshSboContract::subPtr(m) == nullptr && PoseMeshSboContract::subCount(m) == 0u &&
            PoseMeshSboContract::inlineSubPtr(m)->isEmpty(),
            "moved-from 3-item Mesh is cleanly empty");

    MeshObjects::Mesh moveAssigned;
    PoseMeshSboContract::appendSub(moveAssigned, VisualObjects::Item{}, 1u);
    moveAssigned = std::move(moved);
    assignMove(moveAssigned, moveAssigned); // self-move on 3-item heap Mesh
    require(PoseMeshSboContract::subPtr(moveAssigned) == heapBuf && PoseMeshSboContract::subCount(moveAssigned) == 3u,
            "move assign transfers heap sub buffer");
    require(PoseMeshSboContract::subCount(moved) == 1u && PoseMeshSboContract::subPtr(moved) == nullptr,
            "swap-based move assign returns prior inlineSub safely to source");
  }

  // 3e) cpuOnly multi-submesh & version-filtered StaticMesh + ProtoMesh lifecycle (nodesCount, node, bounds, setObjMatrix, move, setSkeleton)
  {
    Resources resources;

    const asset::StaticMesh sm3Asset = makeSyntheticAssetStaticMesh({"ARMOR_V0.TGA", "BELT.TGA", "BOOTS.TGA"});
    const PackedMesh        pm3(sm3Asset, PackedMesh::PK_Visual);
    const StaticMesh        sm3(pm3);
    require(sm3.sub.size() == 3u, "synthetic StaticMesh must have 3 submeshes");

    MeshObjects cpuOwner;
    MeshObjects::Mesh cpuAll(cpuOwner, sm3, 0, false);
    MeshObjects::Mesh cpuFilt1(cpuOwner, sm3, 1, false); // version != 0 keeps only ARMOR_V0.TGA

    require(PoseMeshSboContract::cpuOnly(cpuAll) && PoseMeshSboContract::subPtr(cpuAll) == nullptr &&
            PoseMeshSboContract::subCount(cpuAll) == 0u,
            "cpuOnly 3-submesh StaticMesh uses cpuSub, not sub");
    require(cpuAll.nodesCount() == 3u, "cpuAll must have 3 CpuNodes");
    require(cpuFilt1.nodesCount() == 1u, "version-filtered cpuOnly StaticMesh must have 1 CpuNode");

    const auto mt = makeOffset(100.f, 50.f, -25.f, 0.f);
    cpuAll.setObjMatrix(mt);
    for(size_t i = 0; i < cpuAll.nodesCount(); ++i) {
      const auto nd = cpuAll.node(i);
      require(nd.mesh() == &sm3, "CpuNode::mesh() must match StaticMesh");
      require(nd.material().tex == nullptr, "headless synthetic CpuNode material");
      require(matricesExact(nd.position(), mt), "setObjMatrix must update every CpuNode position");
      require(nd.meshSlice().second > 0u, "CpuNode meshSlice length must be non-zero");
      require(nd.bounds().rConservative > 0.f, "CpuNode bounds must be populated");
      }
    require(cpuAll.bounds().rConservative > 0.f, "cpuAll cachedBounds must be populated");

    // ProtoMesh cpuOnly with populated submeshId (via headless Resources) & empty-submeshId binder clear test
    ProtoMesh proto3(PackedMesh(sm3Asset, PackedMesh::PK_Visual), "SYNTH_PROTO3.MRM", false);
    require(proto3.submeshId.size() == 3u, "proto3 submeshId size == 3 in headless Resources");
    const ProtoMesh emptySubProto(fx.hierarchy, nullptr, "SWITCH_EMPTY_SUBMESH.MDH");
    require(emptySubProto.submeshId.empty(), "emptySubProto must have empty submeshId");

    MeshObjects::Mesh cpuProto(cpuOwner, proto3, 0, 0, 0, false);
    require(cpuProto.nodesCount() == 3u && cpuProto.protoMesh() == &proto3,
            "cpuOnly ProtoMesh must expose 3 nodes and protoMesh()");
    cpuProto.setObjMatrix(mt);
    for(size_t i = 0; i < cpuProto.nodesCount(); ++i)
      require(matricesExact(cpuProto.node(i).position(), mt), "cpuProto node position updated");

    // Non-empty -> empty submeshId switch must clear binder instead of retaining stale pointer
    cpuProto.setSkeleton(fx.skeleton.get());
    require(PoseMeshSboContract::binderPtr(cpuProto) != nullptr,
            "non-empty submeshId ProtoMesh must bind AttachBinder");
    PoseMeshSboContract::setProto(cpuProto, &emptySubProto);
    cpuProto.setSkeleton(fx.skeleton.get());
    require(PoseMeshSboContract::binderPtr(cpuProto) == nullptr,
            "switching from non-empty to empty submeshId must clear binder to nullptr");

    // Move & self-move on cpuOnly multi-node Mesh + setSkeleton(nullptr)
    assignMove(cpuProto, cpuProto);
    MeshObjects::Mesh movedCpu(std::move(cpuProto));
    require(movedCpu.nodesCount() == 3u && cpuProto.nodesCount() == 0u, "move transfers cpuSub cleanly");
    movedCpu.setSkeleton(nullptr);
    require(PoseMeshSboContract::binderPtr(movedCpu) == nullptr, "setSkeleton(nullptr) clears binder");
  }
  }

// ============================================================================
// 4. Paired A/B/B/A Telemetry Microbenchmarks (No Brittle Thresholds)
// ============================================================================

struct BenchStats final {
  double p50Us = 0.0;
  double p95Us = 0.0;
  uint64_t allocs = 0;
  uint64_t bytes  = 0;
  };

BenchStats summarizeBench(std::vector<double>& samplesUs, uint64_t allocs, uint64_t bytes) {
  BenchStats s;
  s.allocs = allocs;
  s.bytes  = bytes;
  if(samplesUs.empty())
    return s;
  std::sort(samplesUs.begin(), samplesUs.end());
  s.p50Us = samplesUs[samplesUs.size() / 2u];
  const size_t idx95 = std::min(samplesUs.size() - 1u, (samplesUs.size() * 95u) / 100u);
  s.p95Us = samplesUs[idx95];
  return s;
  }

// Pre-PR Pose::lay baseline proxy (eager vector reserve(4) + 2 eager vectors on every Pose)
struct BaselinePoseLayProxy final {
  struct Layer final {
    const Animation::Sequence* seq = nullptr;
    uint64_t sAnim = 0, sOrigin = 0;
    float speed = 1.f, stopFrom = 0.f, catchFrom = 0.f;
    uint64_t dueStart = 0;
    uint8_t comb = 0;
    BodyState bs = BS_NONE;
    };
  std::vector<Layer> lay;
  std::vector<std::pair<std::string, float>> speeds;
  std::vector<Pose::LogicalInput> logicalInputQueue;
  BaselinePoseLayProxy() { lay.reserve(4); }
  };

// Pre-PR MeshObjects::Mesh 1-Item baseline proxy (heap-allocated Item[1])
struct BaselineMesh1SubProxy final {
  std::unique_ptr<VisualObjects::Item[]> sub;
  size_t subCount = 0;
  std::vector<Bounds> cpuSub;
  explicit BaselineMesh1SubProxy(size_t n)
    : sub(n > 0 ? new VisualObjects::Item[n] : nullptr), subCount(n) {}
  };

void runPairedMicrobenchmarks() {
  using Clock = std::chrono::steady_clock;
  const AnimRigFixture fx = makeAnimRigFixture(16, "BENCH_SBO.MDS");

  constexpr size_t kBlocks = 10;
  constexpr size_t kIters  = 1000;

  // Benchmark 1: Pose construct + 1-layer startAnim + stopAllAnim + destruct
  {
    std::vector<double> baseUs, optUs;
    baseUs.reserve(kBlocks * 2u);
    optUs.reserve(kBlocks * 2u);
    uint64_t baseAllocs = 0, baseBytes = 0, optAllocs = 0, optBytes = 0;

    auto runBaseline = [&]() {
      uint64_t a = 0, b = 0;
      const auto t0 = Clock::now();
      {
        ScopedAllocCounter ac(a, b);
        for(size_t i = 0; i < kIters; ++i) {
          BaselinePoseLayProxy p;
          p.lay.push_back({fx.seqRun, 1000u + i, 1000u + i, 1.f, 0.f, 0.f, 0u, 0u, BS_RUN});
          doNotOptimize(p.lay.data());
          p.lay.clear();
          }
      }
      const auto t1 = Clock::now();
      baseAllocs += a;
      baseBytes  += b;
      baseUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };

    auto runOptimized = [&]() {
      uint64_t a = 0, b = 0;
      const auto t0 = Clock::now();
      {
        ScopedAllocCounter ac(a, b);
        for(size_t i = 0; i < kIters; ++i) {
          Pose p;
          (void)p.startAnim(fx.solver, fx.seqRun, 0, BS_RUN, Pose::Force, 1000u + i);
          doNotOptimize(PoseMeshSboContract::layData(p));
          p.stopAllAnim();
          }
      }
      const auto t1 = Clock::now();
      optAllocs += a;
      optBytes  += b;
      optUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };

    for(size_t blk = 0; blk < kBlocks; ++blk) {
      runBaseline();
      runOptimized();
      runOptimized();
      runBaseline();
      }
    const auto bs = summarizeBench(baseUs, baseAllocs, baseBytes);
    const auto os = summarizeBench(optUs, optAllocs, optBytes);
    std::printf("[bench] pose_construct_1layer (1000x): baseline p50=%.1f us p95=%.1f us allocs=%llu (%llu B) | "
                "sbo p50=%.1f us p95=%.1f us allocs=%llu (%llu B)\n",
                bs.p50Us, bs.p95Us, static_cast<unsigned long long>(bs.allocs), static_cast<unsigned long long>(bs.bytes),
                os.p50Us, os.p95Us, static_cast<unsigned long long>(os.allocs), static_cast<unsigned long long>(os.bytes));
    if(kCanCountAllocs)
      require(os.allocs == 0u && bs.allocs > 0u, "Pose 1-layer SBO bench must perform 0 heap allocs");
  }

  // Benchmark 2: MeshObjects::Mesh 1-submesh construct + appendSub(1) + destruct
  {
    std::vector<double> baseUs, optUs;
    baseUs.reserve(kBlocks * 2u);
    optUs.reserve(kBlocks * 2u);
    uint64_t baseAllocs = 0, baseBytes = 0, optAllocs = 0, optBytes = 0;

    auto runBaseline = [&]() {
      uint64_t a = 0, b = 0;
      const auto t0 = Clock::now();
      {
        ScopedAllocCounter ac(a, b);
        for(size_t i = 0; i < kIters; ++i) {
          BaselineMesh1SubProxy m(1u);
          m.sub[0] = VisualObjects::Item{};
          doNotOptimize(m.sub.get());
          }
      }
      const auto t1 = Clock::now();
      baseAllocs += a;
      baseBytes  += b;
      baseUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };

    auto runOptimized = [&]() {
      uint64_t a = 0, b = 0;
      const auto t0 = Clock::now();
      {
        ScopedAllocCounter ac(a, b);
        for(size_t i = 0; i < kIters; ++i) {
          MeshObjects::Mesh m;
          PoseMeshSboContract::appendSub(m, VisualObjects::Item{}, 1u);
          doNotOptimize(PoseMeshSboContract::subDataPtr(m));
          }
      }
      const auto t1 = Clock::now();
      optAllocs += a;
      optBytes  += b;
      optUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
      };

    for(size_t blk = 0; blk < kBlocks; ++blk) {
      runBaseline();
      runOptimized();
      runOptimized();
      runBaseline();
      }
    const auto bs = summarizeBench(baseUs, baseAllocs, baseBytes);
    const auto os = summarizeBench(optUs, optAllocs, optBytes);
    std::printf("[bench] mesh_1sub_sbo (1000x): baseline p50=%.1f us p95=%.1f us allocs=%llu (%llu B) | "
                "sbo p50=%.1f us p95=%.1f us allocs=%llu (%llu B)\n",
                bs.p50Us, bs.p95Us, static_cast<unsigned long long>(bs.allocs), static_cast<unsigned long long>(bs.bytes),
                os.p50Us, os.p95Us, static_cast<unsigned long long>(os.allocs), static_cast<unsigned long long>(os.bytes));
    if(kCanCountAllocs)
      require(os.allocs == 0u && bs.allocs > 0u, "Mesh 1-submesh SBO bench must perform 0 heap allocs");
  }
  }

} // namespace

int main() {
  testPoseZeroAllocInvariants();
  testPoseMultiLayerAndLazyBoxParity();
  testMeshObjectsSboAndBindGuard();
  runPairedMicrobenchmarks();
  std::printf("PASS gothic-pose-mesh-sbo-contract (sizeof(Pose)=%zu B, sizeof(MeshObjects::Mesh)=%zu B, "
              "sizeof(ObjVisual)=%zu B, sizeof(ItemTorchBurning)=%zu B, sizeof(MdlVisual)=%zu B)\n",
              sizeof(Pose), sizeof(MeshObjects::Mesh), sizeof(ObjVisual),
              sizeof(ItemTorchBurning), sizeof(MdlVisual));
  return 0;
  }
