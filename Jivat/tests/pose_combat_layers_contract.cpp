// Headless asset-free contract tests and paired before/after microbenchmark
// for zero-allocation Pose::combatLayerCount() / Pose::combatLayer(index, tickCount)
// and hot caller equivalents (NpcMelee, syncMeleeShadowSwing, X-SOMA layer classification).

#include "asset/modeltypes.h"
#include "game/meleedodge.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/animsample.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"
#include "graphics/mesh/xsoma_sidecar.h"
#include "world/objects/npc.h"
#include "world/objects/npc_melee.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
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
#include <optional>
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
              "Pose must preserve nothrow move semantics");
static_assert(sizeof(Pose) <= 2048, "sizeof(Pose) must stay <= 2048 B");

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_POSE_COMBAT_LAYERS_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_POSE_COMBAT_LAYERS_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_POSE_COMBAT_LAYERS_HAS_ASAN 1
#endif
#if !defined(GOTHIC_POSE_COMBAT_LAYERS_HAS_ASAN)
#  define GOTHIC_POSE_COMBAT_LAYERS_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_POSE_COMBAT_LAYERS_HAS_ASAN == 0);

#if !GOTHIC_POSE_COMBAT_LAYERS_HAS_ASAN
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

#if !GOTHIC_POSE_COMBAT_LAYERS_HAS_ASAN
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

Skeleton makeSkeleton(size_t totalBones, std::string_view name) {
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
  const int16_t spine1 = add("BIP01 SPINE1", spine, makeOffset(0.f, 14.f, 0.f));
  const int16_t chest  = add("BIP01 SPINE2", spine1, makeOffset(0.f, 16.f, 0.f));
  const int16_t neck   = add("BIP01 NECK", chest, makeOffset(0.f, 15.f, 0.f));
  (void)add("BIP01 HEAD", neck, makeOffset(0.f, 12.f, 0.f));
  const int16_t rClav  = add("BIP01 R CLAVICLE", neck, makeOffset(-6.f, -2.f, 0.f));
  const int16_t rUpper = add("BIP01 R UPPERARM", rClav, makeOffset(-14.f, 0.f, 0.f));
  const int16_t rFore  = add("BIP01 R FOREARM", rUpper, makeOffset(-25.f, 0.f, 0.f));
  const int16_t rHand  = add("BIP01 R HAND", rFore, makeOffset(-23.f, 0.f, 0.f));
  (void)add("ZS_RIGHTHAND", rHand, makeOffset(0.f, 2.f, 0.f, 180.f));
  const int16_t lClav  = add("BIP01 L CLAVICLE", neck, makeOffset(6.f, -2.f, 0.f));
  const int16_t lUpper = add("BIP01 L UPPERARM", lClav, makeOffset(14.f, 0.f, 0.f));
  const int16_t lFore  = add("BIP01 L FOREARM", lUpper, makeOffset(25.f, 0.f, 0.f));
  const int16_t lHand  = add("BIP01 L HAND", lFore, makeOffset(23.f, 0.f, 0.f));
  (void)add("ZS_LEFTHAND", lHand, makeOffset(0.f, 1.f, 0.f));

  while(src.nodes.size() < totalBones) {
    const std::string extraName = "BONE_" + std::to_string(src.nodes.size());
    (void)add(extraName.c_str(), chest, makeOffset(float(src.nodes.size() % 5), 1.f, 0.f));
    }

  src.bbox.min       = {-80.f, 0.f, -30.f};
  src.bbox.max       = {80.f, 190.f, 30.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

Animation::Sequence makeSyntheticSequence(const Skeleton& skel,
                                          std::string name,
                                          uint32_t layer,
                                          Animation::AnimClass cls,
                                          uint32_t numFrames,
                                          float fpsRate,
                                          float phaseBias,
                                          bool attack = false,
                                          std::vector<uint64_t> defWindow = {},
                                          std::vector<uint64_t> defHitEnd = {}) {
  Animation::Sequence seq{};
  seq.name       = std::move(name);
  seq.layer      = layer;
  seq.animCls    = cls;
  seq.blendIn    = 120;
  seq.blendOut   = 150;
  seq.attackAnim = attack ? int8_t(1) : int8_t(0);

  seq.data       = std::make_shared<Animation::AnimData>();
  auto& d        = *seq.data;
  d.numFrames    = numFrames;
  d.fpsRate      = fpsRate;
  d.sparse       = AnimSample::sparse(fpsRate, numFrames);
  d.defWindow    = std::move(defWindow);
  d.defHitEnd    = std::move(defHitEnd);

  const size_t n = skel.nodes.size();
  d.nodeIndex.reserve(n);
  for(size_t b = 0; b < n; ++b)
    d.nodeIndex.push_back(uint32_t(b));

  d.samples.reserve(size_t(numFrames) * n);
  for(uint32_t f = 0; f < numFrames; ++f) {
    const float u = numFrames > 1 ? float(f) / float(numFrames - 1) : 0.f;
    for(size_t b = 0; b < n; ++b) {
      asset::AnimationSample smp{};
      smp.position = {
        skel.nodes[b].tr.at(3, 0) + 1.5f * std::sin(2.f * kPi * u + phaseBias + float(b) * 0.13f),
        skel.nodes[b].tr.at(3, 1) + 1.0f * std::cos(2.f * kPi * u + phaseBias),
        skel.nodes[b].tr.at(3, 2) + 2.0f * std::sin(kPi * u + phaseBias * 0.5f)
        };
      const float ax = 0.18f * std::sin(2.f * kPi * u + phaseBias + float(b) * 0.09f);
      const float ay = 0.14f * std::cos(2.f * kPi * u + phaseBias * 0.6f);
      const asset::Quat q{std::cos(ax * 0.5f) * std::cos(ay * 0.5f),
                          std::sin(ax * 0.5f) * std::cos(ay * 0.5f),
                          std::cos(ax * 0.5f) * std::sin(ay * 0.5f),
                          std::sin(ax * 0.5f) * std::sin(ay * 0.5f)};
      const float qlen = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
      smp.rotation = {q.w / qlen, q.x / qlen, q.y / qlen, q.z / qlen};
      d.samples.push_back(smp);
      }
    }
  d.setupMoveTr();
  return seq;
  }

std::shared_ptr<Animation::XsomaClipData> makeXsomaClip(std::string key,
                                                        std::string skeletonName,
                                                        Animation::XsomaClipData::LayerMask mask,
                                                        bool loop,
                                                        uint32_t numFrames,
                                                        float fpsRate,
                                                        std::vector<uint64_t> defWindow = {},
                                                        std::vector<uint64_t> defHitEnd = {}) {
  auto clip = std::make_shared<Animation::XsomaClipData>();
  clip->key          = std::move(key);
  clip->skeletonName = std::move(skeletonName);
  clip->layerMask    = mask;
  clip->loop         = loop;
  clip->blendInMs    = 100;
  clip->blendOutMs   = 100;
  clip->timing.numFrames = numFrames;
  clip->timing.fpsRate   = fpsRate;
  clip->timing.defWindow = std::move(defWindow);
  clip->timing.defHitEnd = std::move(defHitEnd);
  return clip;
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

bool optionalCombatLayerExact(const std::optional<Pose::CombatLayer>& a,
                              const std::optional<Pose::CombatLayer>& b) {
  if(a.has_value() != b.has_value())
    return false;
  if(!a.has_value())
    return true;
  return combatLayerExact(*a, *b);
  }

bool isDefaultCombatLayer(const Pose::CombatLayer& l) {
  const Pose::CombatLayer def{};
  return combatLayerExact(l, def);
  }

void checkCombatLayersParity(const Pose& pose, uint64_t tickCount, const char* context) {
  const auto   oracle = pose.combatLayers(tickCount);
  const size_t count  = pose.combatLayerCount();
  require(count == oracle.size(), context);
  for(size_t i = 0; i < count; ++i) {
    const Pose::CombatLayer got = pose.combatLayer(i, tickCount);
    require(combatLayerExact(got, oracle[i]), context);
    }
  require(isDefaultCombatLayer(pose.combatLayer(count, tickCount)),
          "out-of-range combatLayer(count) must return default CombatLayer{}");
  require(isDefaultCombatLayer(pose.combatLayer(count + 5, tickCount)),
          "out-of-range combatLayer(count+5) must return default CombatLayer{}");
  require(isDefaultCombatLayer(pose.combatLayer(std::numeric_limits<size_t>::max(), tickCount)),
          "out-of-range combatLayer(SIZE_MAX) must return default CombatLayer{}");
  }

// ============================================================================
// 1. Bit-for-Bit Parity vs Pose::combatLayers(tickCount)
// ============================================================================

void testBitForBitParityAndBounds() {
  const Skeleton skel = makeSkeleton(32, "POSE_CLAYER_PARITY.MDS");
  AnimationSolver solver;
  solver.setSkeleton(&skel);

  // Unbound and bound empty poses (0 layers)
  {
    Pose unbound;
    require(unbound.combatLayerCount() == 0, "unbound Pose must report 0 combat layers");
    checkCombatLayersParity(unbound, 0, "unbound Pose parity at tick 0");
    checkCombatLayersParity(unbound, 1234, "unbound Pose parity at tick 1234");

    Pose boundEmpty;
    boundEmpty.setSkeleton(&skel);
    require(boundEmpty.combatLayerCount() == 0, "bound empty Pose must report 0 combat layers");
    checkCombatLayersParity(boundEmpty, 0, "bound empty Pose parity at tick 0");
    checkCombatLayersParity(boundEmpty, 5000, "bound empty Pose parity at tick 5000");
  }

  const Animation::Sequence seqC1 = makeSyntheticSequence(
      skel, "S_RUN_C1", 1, Animation::Loop, 12, 25.f, 0.4f);
  const Animation::Sequence seqC2 = makeSyntheticSequence(
      skel, "S_RUN_C2", 1, Animation::Loop, 12, 25.f, 0.9f);

  Animation::Sequence seqBase = makeSyntheticSequence(
      skel, "S_FISTRUN", 1, Animation::Loop, 10, 25.f, 0.1f);
  seqBase.comb = {&seqC1, &seqC2};
  seqBase.xsoma = makeXsomaClip("TEST:S_FISTRUN", "HUM_RIG_SOMA.MDH",
                                Animation::XsomaClipData::LayerMask::FullBody,
                                true, 20, 60.f);

  Animation::Sequence seqAttack = makeSyntheticSequence(
      skel, "S_1HATTACK", 2, Animation::Transition, 15, 25.f, 0.3f, true,
      {80, 420}, {480});
  seqAttack.xsoma = makeXsomaClip("TEST:S_1HATTACK", "HUM_RIG_SOMA.MDH",
                                  Animation::XsomaClipData::LayerMask::FullBody,
                                  false, 30, 50.f, {100, 460}, {500});

  Animation::Sequence seqParade = makeSyntheticSequence(
      skel, "T_1HPARADE_0", 5, Animation::Transition, 10, 25.f, 0.6f, false,
      {0, 350});

  Animation::Sequence seqUpper = makeSyntheticSequence(
      skel, "T_TORCH", 21, Animation::Loop, 8, 20.f, 1.1f);
  seqUpper.xsoma = makeXsomaClip("TEST:T_TORCH", "HUM_RIG_SOMA.MDH",
                                 Animation::XsomaClipData::LayerMask::UpperBody,
                                 true, 16, 40.f);

  const Animation::Sequence seqNone = makeSyntheticSequence(
      skel, "T_IDLE_ACCENT", 30, Animation::Loop, 6, 15.f, 1.4f);

  // 1..5 layers with distinct layer numbers, BodyStates, comb = 0/1/2, tickCount < / == / > sAnim
  for(const uint8_t combVal : {uint8_t(0), uint8_t(1), uint8_t(2)}) {
    Pose pose;
    pose.setSkeleton(&skel);

    require(pose.startAnim(solver, &seqBase, combVal, BS_RUN, Pose::Force, 1000), "start layer 1");
    require(pose.combatLayerCount() == 1, "1 layer count");
    checkCombatLayersParity(pose, 900, "1 layer tick < sAnim");
    checkCombatLayersParity(pose, 1000, "1 layer tick == sAnim");
    checkCombatLayersParity(pose, 1120, "1 layer tick > sAnim");

    require(pose.startAnim(solver, &seqAttack, 0, BS_HIT, Pose::Force, 1050), "start layer 2");
    require(pose.combatLayerCount() == 2, "2 layers count");
    checkCombatLayersParity(pose, 1020, "2 layers tick between sAnims");

    require(pose.startAnim(solver, &seqParade, 0, BS_PARADE, Pose::Force, 1075), "start layer 5");
    require(pose.startAnim(solver, &seqUpper, 0, BS_ITEMINTERACT, Pose::Force, 1100), "start layer 21");
    require(pose.startAnim(solver, &seqNone, 0, BS_NONE, Pose::Force, 1110), "start layer 30");
    require(pose.combatLayerCount() == 5, "5 layers count");

    for(const uint64_t t : {uint64_t(0), uint64_t(999), uint64_t(1000), uint64_t(1050),
                            uint64_t(1100), uint64_t(1110), uint64_t(1300), uint64_t(5000)}) {
      checkCombatLayersParity(pose, t, "5-layer multi-BodyState parity");
      }

    // setLayerSpeed + hitStop before, during, and after hitStop until
    pose.update(1120, true);
    checkCombatLayersParity(pose, 1120, "after initial update parity");

    pose.setLayerSpeed(&seqBase, 1.75f, 1130);
    pose.setLayerSpeed(&seqAttack, 0.5f, 1130);
    checkCombatLayersParity(pose, 1100, "setLayerSpeed tick < sAnim parity");
    checkCombatLayersParity(pose, 1130, "setLayerSpeed tick == now parity");
    checkCombatLayersParity(pose, 1200, "setLayerSpeed tick > now parity");

    pose.update(1150, true);
    pose.hitStop(1300, 0.2f);
    for(size_t i = 0, n = pose.combatLayerCount(); i < n; ++i) {
      const auto layer = pose.combatLayer(i, 1200);
      if(layer.sequence == &seqBase)
        require(layer.origin == 1000, "hitStop must preserve sOrigin on seqBase");
      if(layer.sequence == &seqAttack)
        require(layer.origin == 1050, "hitStop must preserve sOrigin on seqAttack");
      }
    for(const uint64_t t : {uint64_t(1100), uint64_t(1150), uint64_t(1200), uint64_t(1299)}) {
      checkCombatLayersParity(pose, t, "during hitStop parity");
      }

    // Advance past hitStop until -> triggers endHitStop() catch-up speed
    pose.update(1310, true);
    checkCombatLayersParity(pose, 1310, "right after hitStop until parity");
    checkCombatLayersParity(pose, 1450, "post-hitStop catch-up parity");

    // Toggle useXsomaSidecars false -> true -> false with FullBody & UpperBody sidecars
    pose.setUseXsomaSidecars(true);
    pose.update(1326, true);
    checkCombatLayersParity(pose, 1326, "useXsomaSidecars=true parity");
    pose.hitStop(1420, 0.25f);
    checkCombatLayersParity(pose, 1380, "useXsomaSidecars=true during hitStop parity");
    pose.update(1430, true);
    checkCombatLayersParity(pose, 1430, "useXsomaSidecars=true post-hitStop parity");

    pose.setUseXsomaSidecars(false);
    pose.update(1446, true);
    checkCombatLayersParity(pose, 1446, "useXsomaSidecars=false after toggle parity");
    }
  }

// ============================================================================
// 2. Caller Equivalence & Edge Cases
// ============================================================================

std::optional<Pose::CombatLayer> oracleMeleeParadeLayer(const Pose& pose, uint64_t now) {
  for(const auto& layer : pose.combatLayers(now))
    if(layer.state == BS_PARADE && !pose.seqData(layer.sequence).defWindow.empty() &&
       !MeleeDodge::parseAnimation(layer.sequence->name))
      return layer;
  return std::nullopt;
  }

std::string oracleMeleeStaminaIdentity(const Pose& pose, uint64_t now) {
  auto result = std::to_string(pose.comboLength());
  for(const auto& layer : pose.combatLayers(now))
    result += "|" + layer.sequence->name + ":" + std::to_string(layer.origin) + ":" +
              std::to_string(layer.combination);
  return result;
  }

std::optional<Pose::CombatLayer> oracleSelectShadowAttack(const Pose& pose, uint64_t now, bool meleeDownStrike) {
  std::optional<Pose::CombatLayer> attack;
  for(const auto& layer : pose.combatLayers(now))
    if(layer.sequence->isAttackAnim() || (meleeDownStrike && Npc::isFinishSequence(*layer.sequence)))
      attack = layer;
  return attack;
  }

std::optional<Pose::CombatLayer> indexedSelectShadowAttack(const Pose& pose, uint64_t now, bool meleeDownStrike) {
  if(!meleeDownStrike && !pose.isAttackAnim())
    return std::nullopt;
  std::optional<Pose::CombatLayer> attack;
  for(size_t i = 0, n = pose.combatLayerCount(); i < n; ++i) {
    const auto layer = pose.combatLayer(i, now);
    if(layer.sequence->isAttackAnim() || (meleeDownStrike && Npc::isFinishSequence(*layer.sequence)))
      attack = layer;
    }
  return attack;
  }

bool ieqAscii(std::string_view a, std::string_view b) {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i) {
    if(std::toupper(static_cast<unsigned char>(a[i])) !=
       std::toupper(static_cast<unsigned char>(b[i])))
      return false;
    }
  return true;
  }

const Animation::Sequence* resolveEffectiveSeq(const Pose::CombatLayer& l) {
  const Animation::Sequence* seq = l.sequence;
  if(seq != nullptr && 0 < l.combination && l.combination <= seq->comb.size()) {
    if(const auto* sx = seq->comb[size_t(l.combination - 1)])
      seq = sx;
    }
  return seq;
  }

bool clipMatchesBoundSkeleton(const Animation::XsomaClipData& clip,
                              const Skeleton* xsomaSkel,
                              bool isDefaultSomaRig) {
  if(xsomaSkel == nullptr)
    return false;
  if(clip.skeletonName.empty())
    return true;
  if(ieqAscii(clip.skeletonName, xsomaSkel->name()))
    return true;
  return isDefaultSomaRig && ieqAscii(clip.skeletonName, "HUM_RIG_SOMA.MDH");
  }

struct XsomaClassification final {
  bool                                                      hasBase = false;
  Pose::CombatLayer                                         baseLayer{};
  const Animation::Sequence*                                baseSeq = nullptr;
  bool                                                      hasFullBodyLayerOverride = false;
  std::array<XsomaPose::OverlayInput, XsomaPose::MaxOverlaySlots> ovInputs{};
  size_t                                                    ovCount = 0;
  bool                                                      allOverlaysXsomaUpperBody = true;
  };

XsomaClassification oracleClassifyXsoma(const Pose& pose,
                                        uint64_t tickCount,
                                        bool sidecars,
                                        const Skeleton* xsomaSkel,
                                        bool defaultSoma) {
  XsomaClassification out{};
  const auto activeLayers = pose.combatLayers(tickCount);
  const Pose::CombatLayer* baseLayerPtr = nullptr;

  for(const auto& l : activeLayers) {
    const auto* seq = resolveEffectiveSeq(l);
    if(seq == nullptr)
      continue;
    const bool isFullBodyOverride =
        sidecars && seq->layer > 1 && seq->xsoma != nullptr &&
        seq->xsoma->layerMask == Animation::XsomaClipData::LayerMask::FullBody &&
        clipMatchesBoundSkeleton(*seq->xsoma, xsomaSkel, defaultSoma);
    if(seq->layer <= 1 || isFullBodyOverride) {
      if(out.baseSeq == nullptr || seq->layer >= out.baseSeq->layer) {
        baseLayerPtr = &l;
        out.baseSeq  = seq;
        }
      } else {
      const bool validOv = sidecars &&
                           seq->xsoma != nullptr &&
                           seq->xsoma->layerMask == Animation::XsomaClipData::LayerMask::UpperBody &&
                           clipMatchesBoundSkeleton(*seq->xsoma, xsomaSkel, defaultSoma);
      if(validOv) {
        if(out.ovCount < XsomaPose::MaxOverlaySlots) {
          const uint64_t localMs = (l.time >= l.start) ? (l.time - l.start) : 0;
          out.ovInputs[out.ovCount++] = {seq, seq->xsoma.get(), l.origin, localMs, 1.f};
          }
        } else {
        out.allOverlaysXsomaUpperBody = false;
        }
      }
    }
  if(baseLayerPtr != nullptr) {
    out.hasBase   = true;
    out.baseLayer = *baseLayerPtr;
    }
  out.hasFullBodyLayerOverride = (out.baseSeq != nullptr && out.baseSeq->layer > 1);
  return out;
  }

XsomaClassification indexedClassifyXsoma(const Pose& pose,
                                         uint64_t tickCount,
                                         bool sidecars,
                                         const Skeleton* xsomaSkel,
                                         bool defaultSoma) {
  XsomaClassification out{};
  const size_t activeLayerCount = pose.combatLayerCount();

  for(size_t i = 0; i < activeLayerCount; ++i) {
    const auto l = pose.combatLayer(i, tickCount);
    const auto* seq = resolveEffectiveSeq(l);
    if(seq == nullptr)
      continue;
    const bool isFullBodyOverride =
        sidecars && seq->layer > 1 && seq->xsoma != nullptr &&
        seq->xsoma->layerMask == Animation::XsomaClipData::LayerMask::FullBody &&
        clipMatchesBoundSkeleton(*seq->xsoma, xsomaSkel, defaultSoma);
    if(seq->layer <= 1 || isFullBodyOverride) {
      if(out.baseSeq == nullptr || seq->layer >= out.baseSeq->layer) {
        out.baseLayer = l;
        out.baseSeq   = seq;
        out.hasBase   = true;
        }
      } else {
      const bool validOv = sidecars &&
                           seq->xsoma != nullptr &&
                           seq->xsoma->layerMask == Animation::XsomaClipData::LayerMask::UpperBody &&
                           clipMatchesBoundSkeleton(*seq->xsoma, xsomaSkel, defaultSoma);
      if(validOv) {
        if(out.ovCount < XsomaPose::MaxOverlaySlots) {
          const uint64_t localMs = (l.time >= l.start) ? (l.time - l.start) : 0;
          out.ovInputs[out.ovCount++] = {seq, seq->xsoma.get(), l.origin, localMs, 1.f};
          }
        } else {
        out.allOverlaysXsomaUpperBody = false;
        }
      }
    }
  out.hasFullBodyLayerOverride = (out.baseSeq != nullptr && out.baseSeq->layer > 1);
  return out;
  }

bool xsomaClassificationExact(const XsomaClassification& a, const XsomaClassification& b) {
  if(a.hasBase != b.hasBase ||
     a.baseSeq != b.baseSeq ||
     a.hasFullBodyLayerOverride != b.hasFullBodyLayerOverride ||
     a.ovCount != b.ovCount ||
     a.allOverlaysXsomaUpperBody != b.allOverlaysXsomaUpperBody)
    return false;
  if(a.hasBase && !combatLayerExact(a.baseLayer, b.baseLayer))
    return false;
  for(size_t i = 0; i < a.ovCount; ++i) {
    if(a.ovInputs[i].seq != b.ovInputs[i].seq ||
       a.ovInputs[i].clip != b.ovInputs[i].clip ||
       a.ovInputs[i].origin != b.ovInputs[i].origin ||
       a.ovInputs[i].localTimeMs != b.ovInputs[i].localTimeMs ||
       std::bit_cast<uint32_t>(a.ovInputs[i].weight) != std::bit_cast<uint32_t>(b.ovInputs[i].weight))
      return false;
    }
  return true;
  }

void testCallerEquivalence() {
  const Skeleton skel      = makeSkeleton(32, "POSE_CLAYER_CALLERS.MDS");
  const Skeleton xsomaSkel = makeSkeleton(40, "HUM_RIG_SOMA.MDH");
  AnimationSolver solver;
  solver.setSkeleton(&skel);

  const Animation::Sequence seqRun = makeSyntheticSequence(
      skel, "S_1HRUN", 1, Animation::Loop, 10, 25.f, 0.2f);
  const Animation::Sequence seqDodge = makeSyntheticSequence(
      skel, "T_1HROLLF", 2, Animation::Transition, 12, 25.f, 0.4f, false, {40, 470});
  const Animation::Sequence seqParadeNoWin = makeSyntheticSequence(
      skel, "T_1HPARADE_NOWIN", 4, Animation::Transition, 8, 25.f, 0.5f);
  Animation::Sequence seqParade = makeSyntheticSequence(
      skel, "T_1HPARADE_0", 6, Animation::Transition, 10, 25.f, 0.7f, false, {0, 320});
  seqParade.xsoma = makeXsomaClip("TEST:T_1HPARADE_0", "HUM_RIG_SOMA.MDH",
                                  Animation::XsomaClipData::LayerMask::FullBody,
                                  false, 20, 50.f, {});

  // 1) NpcMelee::meleeParadeLayer parity & edge cases
  {
    Pose pose;
    pose.setSkeleton(&skel);
    require(!pose.hasState(BS_PARADE), "empty pose must not have BS_PARADE");
    require(optionalCombatLayerExact(NpcMelee::meleeParadeLayer(pose, 1000),
                                     oracleMeleeParadeLayer(pose, 1000)),
            "empty pose meleeParadeLayer parity");

    // Non-parade state even with defWindow present -> std::nullopt
    require(pose.startAnim(solver, &seqParade, 0, BS_HIT, Pose::Force, 1000), "start parade seq as BS_HIT");
    require(!pose.hasState(BS_PARADE), "BS_HIT must not trigger BS_PARADE");
    require(optionalCombatLayerExact(NpcMelee::meleeParadeLayer(pose, 1050),
                                     oracleMeleeParadeLayer(pose, 1050)),
            "non-BS_PARADE with defWindow meleeParadeLayer parity");

    // Dodge T_1HROLLF in BS_PARADE with defWindow -> must be skipped
    pose.stopAllAnim();
    require(pose.startAnim(solver, &seqRun, 0, BS_RUN, Pose::Force, 1000), "start run");
    require(pose.startAnim(solver, &seqDodge, 0, BS_PARADE, Pose::Force, 1020), "start T_1HROLLF under BS_PARADE");
    require(pose.hasState(BS_PARADE), "T_1HROLLF under BS_PARADE sets StateParade");
    require(!NpcMelee::meleeParadeLayer(pose, 1100).has_value(),
            "meleeParadeLayer must skip dodge T_1HROLLF even under BS_PARADE with defWindow");
    require(optionalCombatLayerExact(NpcMelee::meleeParadeLayer(pose, 1100),
                                     oracleMeleeParadeLayer(pose, 1100)),
            "dodge skip meleeParadeLayer parity");

    // Add parade without defWindow -> still nullopt
    require(pose.startAnim(solver, &seqParadeNoWin, 0, BS_PARADE, Pose::Force, 1030), "start parade no-win");
    require(!NpcMelee::meleeParadeLayer(pose, 1100).has_value(),
            "meleeParadeLayer must skip parade without defWindow");

    // Add genuine parade with defWindow -> selected and matches oracle bit-for-bit
    require(pose.startAnim(solver, &seqParade, 0, BS_PARADE, Pose::Force, 1040), "start genuine parade");
    pose.update(1060, true);
    pose.setLayerSpeed(&seqParade, 1.5f, 1060);
    pose.hitStop(1160, 0.25f);
    for(const uint64_t t : {uint64_t(1030), uint64_t(1060), uint64_t(1100), uint64_t(1200)}) {
      const auto got    = NpcMelee::meleeParadeLayer(pose, t);
      const auto oracle = oracleMeleeParadeLayer(pose, t);
      require(got.has_value(), "genuine parade must be selected");
      require(got->sequence == &seqParade, "selected parade sequence mismatch");
      require(optionalCombatLayerExact(got, oracle), "active meleeParadeLayer bit-for-bit parity");
      }

    // Sidecar toggle where xsoma timing has empty defWindow
    pose.setUseXsomaSidecars(true);
    require(!NpcMelee::meleeParadeLayer(pose, 1100).has_value(),
            "sidecar with empty defWindow must yield nullopt");
    require(optionalCombatLayerExact(NpcMelee::meleeParadeLayer(pose, 1100),
                                     oracleMeleeParadeLayer(pose, 1100)),
            "sidecar empty defWindow meleeParadeLayer parity");
    pose.setUseXsomaSidecars(false);
  }

  // 2) NpcMelee::meleeStaminaIdentity parity
  {
    const Animation::Sequence seqC1 = makeSyntheticSequence(skel, "S_1HRUN_C1", 1, Animation::Loop, 8, 25.f, 0.1f);
    const Animation::Sequence seqC2 = makeSyntheticSequence(skel, "S_1HRUN_C2", 1, Animation::Loop, 8, 25.f, 0.3f);
    Animation::Sequence seqComb = makeSyntheticSequence(skel, "S_1HRUN_BASE", 1, Animation::Loop, 8, 25.f, 0.2f);
    seqComb.comb = {&seqC1, &seqC2};

    Pose pose;
    pose.setSkeleton(&skel);
    require(NpcMelee::meleeStaminaIdentity(pose, 1000) == oracleMeleeStaminaIdentity(pose, 1000),
            "empty meleeStaminaIdentity parity");

    require(pose.startAnim(solver, &seqComb, 2, BS_RUN, Pose::Force, 1000), "start comb layer");
    require(pose.startAnim(solver, &seqDodge, 0, BS_PARADE, Pose::Force, 1016), "start dodge layer");
    require(pose.startAnim(solver, &seqParade, 0, BS_PARADE, Pose::Force, 1032), "start parade layer");
    pose.update(1048, true);
    pose.setLayerSpeed(&seqComb, 2.0f, 1048);
    pose.hitStop(1120, 0.3f);

    for(const uint64_t t : {uint64_t(1000), uint64_t(1048), uint64_t(1090), uint64_t(1200)}) {
      const std::string got    = NpcMelee::meleeStaminaIdentity(pose, t);
      const std::string oracle = oracleMeleeStaminaIdentity(pose, t);
      require(got == oracle, "multi-layer meleeStaminaIdentity parity");
      }
  }

  // 3) syncMeleeShadowSwing selection & !meleeDownStrike && !pose.isAttackAnim() fast-skip parity
  {
    Animation::Sequence seqAtk1 = makeSyntheticSequence(
        skel, "S_1HATTACK", 1, Animation::Transition, 12, 25.f, 0.2f, true);
    Animation::Sequence seqAtk2 = makeSyntheticSequence(
        skel, "T_1HATTACKL", 2, Animation::Transition, 10, 25.f, 0.5f, true);
    seqAtk2.xsoma = makeXsomaClip("TEST:T_1HATTACKL", "HUM_RIG_SOMA.MDH",
                                  Animation::XsomaClipData::LayerMask::FullBody,
                                  false, 20, 50.f);
    const Animation::Sequence seqFinish1H = makeSyntheticSequence(
        skel, "T_1HSFINISH", 3, Animation::Transition, 12, 25.f, 0.3f, false);
    const Animation::Sequence seqFinish2H = makeSyntheticSequence(
        skel, "T_2HSFINISH", 4, Animation::Transition, 12, 25.f, 0.6f, false);
    const Animation::Sequence seqNotFinish = makeSyntheticSequence(
        skel, "T_1HSFINISH_OTHER", 5, Animation::Transition, 10, 25.f, 0.8f, false);

    require(Npc::isFinishSequence(seqFinish1H), "T_1HSFINISH must be finish sequence");
    require(Npc::isFinishSequence(seqFinish2H), "T_2HSFINISH must be finish sequence");
    require(!Npc::isFinishSequence(seqNotFinish), "T_1HSFINISH_OTHER must not be finish sequence");

    Pose pose;
    pose.setSkeleton(&skel);
    require(!pose.isAttackAnim(), "empty pose must report !isAttackAnim()");
    require(optionalCombatLayerExact(indexedSelectShadowAttack(pose, 1000, false),
                                     oracleSelectShadowAttack(pose, 1000, false)),
            "empty shadow selection parity (downStrike=false)");
    require(optionalCombatLayerExact(indexedSelectShadowAttack(pose, 1000, true),
                                     oracleSelectShadowAttack(pose, 1000, true)),
            "empty shadow selection parity (downStrike=true)");

    require(pose.startAnim(solver, &seqRun, 0, BS_RUN, Pose::Force, 1000), "start run");
    require(!pose.isAttackAnim(), "non-attack run must report !isAttackAnim()");
    require(pose.startAnim(solver, &seqAtk1, 0, BS_HIT, Pose::Force, 1010), "start atk1");
    require(pose.isAttackAnim(), "attack anim must report isAttackAnim()");
    require(pose.startAnim(solver, &seqAtk2, 0, BS_HIT, Pose::Force, 1020), "start atk2");
    require(pose.isAttackAnim(), "2 attack anims must report isAttackAnim()");

    // Last matching layer wins
    {
      const auto got    = indexedSelectShadowAttack(pose, 1040, false);
      const auto oracle = oracleSelectShadowAttack(pose, 1040, false);
      require(got.has_value() && got->sequence == &seqAtk2, "last matching attack layer must win");
      require(optionalCombatLayerExact(got, oracle), "multi-attack shadow selection parity");
    }

    // setUseXsomaSidecars preserves cachedAttackAnim
    pose.setUseXsomaSidecars(true);
    require(pose.isAttackAnim(), "isAttackAnim() preserved on setUseXsomaSidecars(true)");
    require(optionalCombatLayerExact(indexedSelectShadowAttack(pose, 1040, false),
                                     oracleSelectShadowAttack(pose, 1040, false)),
            "sidecar on shadow selection parity");
    pose.setUseXsomaSidecars(false);
    require(pose.isAttackAnim(), "isAttackAnim() preserved on setUseXsomaSidecars(false)");

    // stopAnim clears isAttackAnim when last attack stops
    require(pose.stopAnim("T_1HATTACKL", false), "stop atk2");
    require(pose.isAttackAnim(), "isAttackAnim() stays true while atk1 remains");
    require(pose.stopAnim("S_1HATTACK", false), "stop atk1");
    require(!pose.isAttackAnim(), "isAttackAnim() false after stopping all attacks");

    // interrupt() clears BS_HIT (BS_FLAG_INTERRUPTABLE) attack
    require(pose.startAnim(solver, &seqAtk1, 0, BS_HIT, Pose::Force, 1060), "restart interruptable atk1");
    require(pose.isAttackAnim(), "isAttackAnim() true before interrupt");
    pose.interrupt();
    require(!pose.isAttackAnim(), "isAttackAnim() false after interrupt");

    // stopAllAnim() clears isAttackAnim()
    require(pose.startAnim(solver, &seqAtk1, 0, BS_NONE, Pose::Force, 1070), "start non-interruptable atk1");
    require(pose.isAttackAnim(), "isAttackAnim() true before stopAllAnim");
    pose.stopAllAnim();
    require(!pose.isAttackAnim(), "isAttackAnim() false after stopAllAnim");

    // Fast-skip parity with finish sequence when meleeDownStrike == false vs true
    require(pose.startAnim(solver, &seqRun, 0, BS_RUN, Pose::Force, 1100), "start run");
    require(pose.startAnim(solver, &seqFinish1H, 0, BS_NONE, Pose::Force, 1110), "start T_1HSFINISH");
    require(pose.startAnim(solver, &seqNotFinish, 0, BS_NONE, Pose::Force, 1115), "start non-finish");
    require(!pose.isAttackAnim(), "finish sequence without OPTIMAL_FRAME has !isAttackAnim()");
    require(!indexedSelectShadowAttack(pose, 1120, false).has_value(),
            "fast-skip must return nullopt when !meleeDownStrike && !isAttackAnim()");
    require(optionalCombatLayerExact(indexedSelectShadowAttack(pose, 1120, false),
                                     oracleSelectShadowAttack(pose, 1120, false)),
            "fast-skip parity vs oracle");
    {
      const auto got    = indexedSelectShadowAttack(pose, 1120, true);
      const auto oracle = oracleSelectShadowAttack(pose, 1120, true);
      require(got.has_value() && got->sequence == &seqFinish1H, "downStrike selects T_1HSFINISH");
      require(optionalCombatLayerExact(got, oracle), "T_1HSFINISH downStrike parity");
    }
    require(pose.startAnim(solver, &seqFinish2H, 0, BS_NONE, Pose::Force, 1125), "start T_2HSFINISH");
    {
      const auto got    = indexedSelectShadowAttack(pose, 1140, true);
      const auto oracle = oracleSelectShadowAttack(pose, 1140, true);
      require(got.has_value() && got->sequence == &seqFinish2H, "downStrike selects T_2HSFINISH");
      require(optionalCombatLayerExact(got, oracle), "T_2HSFINISH downStrike parity");
    }
  }

  // 4) X-SOMA updateXsomaAnimation layer classification & baseLayer value-copy parity
  {
    const Animation::Sequence seqC1 = makeSyntheticSequence(skel, "S_XS_C1", 1, Animation::Loop, 8, 25.f, 0.1f);
    Animation::Sequence seqBase = makeSyntheticSequence(skel, "S_XS_BASE", 1, Animation::Loop, 10, 25.f, 0.2f);
    seqBase.xsoma = makeXsomaClip("TEST:S_XS_BASE", "HUM_RIG_SOMA.MDH",
                                  Animation::XsomaClipData::LayerMask::FullBody, true, 16, 30.f);
    seqBase.comb = {&seqC1};

    Animation::Sequence seqFullOverride = makeSyntheticSequence(skel, "T_XS_VAULT", 3, Animation::Transition, 10, 25.f, 0.4f);
    seqFullOverride.xsoma = makeXsomaClip("TEST:T_XS_VAULT", "HUM_RIG_SOMA.MDH",
                                          Animation::XsomaClipData::LayerMask::FullBody, false, 20, 40.f);

    Animation::Sequence seqOv1 = makeSyntheticSequence(skel, "T_XS_OV1", 5, Animation::Loop, 8, 25.f, 0.5f);
    seqOv1.xsoma = makeXsomaClip("TEST:T_XS_OV1", "HUM_RIG_SOMA.MDH",
                                 Animation::XsomaClipData::LayerMask::UpperBody, true, 16, 30.f);

    Animation::Sequence seqOv2 = makeSyntheticSequence(skel, "T_XS_OV2", 10, Animation::Loop, 8, 25.f, 0.6f);
    seqOv2.xsoma = makeXsomaClip("TEST:T_XS_OV2", "HUM_RIG_SOMA.MDH",
                                 Animation::XsomaClipData::LayerMask::UpperBody, true, 16, 30.f);

    const Animation::Sequence seqOvLegacy = makeSyntheticSequence(
        skel, "T_LEGACY_OV", 21, Animation::Loop, 8, 25.f, 0.7f);

    // Base-only
    {
      Pose p;
      p.setSkeleton(&skel);
      p.setUseXsomaSidecars(true);
      require(p.startAnim(solver, &seqBase, 0, BS_RUN, Pose::Force, 1000), "xsoma base");
      const auto got    = indexedClassifyXsoma(p, 1050, true, &xsomaSkel, true);
      const auto oracle = oracleClassifyXsoma(p, 1050, true, &xsomaSkel, true);
      require(got.hasBase && got.baseSeq == &seqBase && !got.hasFullBodyLayerOverride && got.ovCount == 0,
              "base-only X-SOMA classification check");
      require(xsomaClassificationExact(got, oracle), "base-only X-SOMA parity");
    }

    // layer > 1 FullBody override + value-copy lifetime check
    {
      Pose p;
      p.setSkeleton(&skel);
      p.setUseXsomaSidecars(true);
      require(p.startAnim(solver, &seqBase, 0, BS_RUN, Pose::Force, 1000), "xsoma base");
      require(p.startAnim(solver, &seqFullOverride, 0, BS_CLIMB, Pose::Force, 1020), "xsoma full override");
      const auto got    = indexedClassifyXsoma(p, 1080, true, &xsomaSkel, true);
      const auto oracle = oracleClassifyXsoma(p, 1080, true, &xsomaSkel, true);
      require(got.hasBase && got.baseSeq == &seqFullOverride && got.hasFullBodyLayerOverride,
              "layer > 1 FullBody override must select seqFullOverride");
      require(got.baseLayer.sequence == &seqFullOverride && got.baseLayer.origin == 1020 &&
              got.baseLayer.time == 1080 && got.baseLayer.state == BS_CLIMB,
              "value-copied baseLayer must retain exact layer 3 fields after loop");
      require(xsomaClassificationExact(got, oracle), "FullBody override X-SOMA parity");
    }

    // Multiple UpperBody overlays + comb=1 base + mixed legacy overlay
    {
      Pose p;
      p.setSkeleton(&skel);
      p.setUseXsomaSidecars(true);
      require(p.startAnim(solver, &seqBase, 1, BS_RUN, Pose::Force, 1000), "xsoma comb base");
      require(p.startAnim(solver, &seqOv1, 0, BS_NONE, Pose::Force, 1010), "xsoma ov1");
      require(p.startAnim(solver, &seqOv2, 0, BS_HIT, Pose::Force, 1020), "xsoma ov2");
      const auto got    = indexedClassifyXsoma(p, 1100, true, &xsomaSkel, true);
      const auto oracle = oracleClassifyXsoma(p, 1100, true, &xsomaSkel, true);
      require(got.hasBase && got.baseSeq == &seqC1 && got.ovCount == 2 && got.allOverlaysXsomaUpperBody,
              "multiple UpperBody overlays classification check");
      require(xsomaClassificationExact(got, oracle), "multiple UpperBody overlays X-SOMA parity");

      // Add unmigrated legacy overlay -> allOverlaysXsomaUpperBody becomes false
      require(p.startAnim(solver, &seqOvLegacy, 0, BS_ITEMINTERACT, Pose::Force, 1030), "legacy ov");
      const auto gotMix    = indexedClassifyXsoma(p, 1100, true, &xsomaSkel, true);
      const auto oracleMix = oracleClassifyXsoma(p, 1100, true, &xsomaSkel, true);
      require(!gotMix.allOverlaysXsomaUpperBody && gotMix.ovCount == 2,
              "legacy overlay must flip allOverlaysXsomaUpperBody to false");
      require(xsomaClassificationExact(gotMix, oracleMix), "mixed overlay X-SOMA parity");
    }
  }
  }

// ============================================================================
// 3. Zero-Allocation Assertions
// ============================================================================

void testZeroAllocations() {
  const Skeleton skel      = makeSkeleton(32, "POSE_CLAYER_ZEROALLOC.MDS");
  const Skeleton xsomaSkel = makeSkeleton(40, "HUM_RIG_SOMA.MDH");
  AnimationSolver solver;
  solver.setSkeleton(&skel);

  Animation::Sequence seqBase = makeSyntheticSequence(skel, "S_ZA_BASE", 1, Animation::Loop, 10, 25.f, 0.1f);
  seqBase.xsoma = makeXsomaClip("TEST:S_ZA_BASE", "HUM_RIG_SOMA.MDH",
                                Animation::XsomaClipData::LayerMask::FullBody, true, 16, 30.f);
  const Animation::Sequence seqAtk = makeSyntheticSequence(skel, "S_ZA_ATK", 2, Animation::Transition, 10, 25.f, 0.2f, true);
  Animation::Sequence seqOv = makeSyntheticSequence(skel, "T_ZA_OV", 3, Animation::Loop, 8, 25.f, 0.3f);
  seqOv.xsoma = makeXsomaClip("TEST:T_ZA_OV", "HUM_RIG_SOMA.MDH",
                              Animation::XsomaClipData::LayerMask::UpperBody, true, 16, 30.f);
  const Animation::Sequence seqParade = makeSyntheticSequence(
      skel, "T_1HPARADE_0", 4, Animation::Transition, 10, 25.f, 0.4f, false, {0, 350});

  // 0, 1, 2, 4 layers combatLayerCount + combatLayer + out-of-range -> 0 allocs
  {
    Pose pose;
    pose.setSkeleton(&skel);
    pose.setUseXsomaSidecars(true);

    auto assertZeroScan = [&](const char* msg) {
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter c(allocs, bytes);
        const size_t n = pose.combatLayerCount();
        for(size_t i = 0; i < n; ++i)
          doNotOptimize(pose.combatLayer(i, 1200));
        doNotOptimize(pose.combatLayer(n, 1200));
        doNotOptimize(pose.combatLayer(std::numeric_limits<size_t>::max(), 1200));
      }
      if(kCanCountAllocs)
        require(allocs == 0 && bytes == 0, msg);
      };

    assertZeroScan("0-layer combatLayer scan must do 0 allocs");
    require(pose.startAnim(solver, &seqBase, 0, BS_RUN, Pose::Force, 1000), "start 1");
    assertZeroScan("1-layer combatLayer scan must do 0 allocs");
    require(pose.startAnim(solver, &seqAtk, 0, BS_HIT, Pose::Force, 1010), "start 2");
    assertZeroScan("2-layer combatLayer scan must do 0 allocs");
    require(pose.startAnim(solver, &seqOv, 0, BS_NONE, Pose::Force, 1020), "start 3");
    require(pose.startAnim(solver, &seqParade, 0, BS_PARADE, Pose::Force, 1030), "start 4");
    assertZeroScan("4-layer combatLayer scan must do 0 allocs");
  }

  // NpcMelee::meleeParadeLayer idle fast-skip & active parade -> 0 allocs
  {
    Pose idlePose;
    idlePose.setSkeleton(&skel);
    require(idlePose.startAnim(solver, &seqBase, 0, BS_RUN, Pose::Force, 1000), "idle run");

    uint64_t skipAllocs = 0, skipBytes = 0;
    {
      ScopedAllocCounter c(skipAllocs, skipBytes);
      const auto res = NpcMelee::meleeParadeLayer(idlePose, 1100);
      doNotOptimize(res);
      require(!res.has_value(), "idle meleeParadeLayer must return nullopt");
    }
    if(kCanCountAllocs)
      require(skipAllocs == 0 && skipBytes == 0, "meleeParadeLayer idle fast-skip must do 0 allocs");

    Pose paradePose;
    paradePose.setSkeleton(&skel);
    require(paradePose.startAnim(solver, &seqBase, 0, BS_RUN, Pose::Force, 1000), "parade base");
    require(paradePose.startAnim(solver, &seqParade, 0, BS_PARADE, Pose::Force, 1020), "parade layer");

    uint64_t actAllocs = 0, actBytes = 0;
    {
      ScopedAllocCounter c(actAllocs, actBytes);
      const auto res = NpcMelee::meleeParadeLayer(paradePose, 1100);
      doNotOptimize(res);
      require(res.has_value() && res->sequence == &seqParade, "active meleeParadeLayer must find parade");
    }
    if(kCanCountAllocs)
      require(actAllocs == 0 && actBytes == 0, "meleeParadeLayer active scan must do 0 allocs");
  }

  // Attack/finish selection scan & !meleeDownStrike && !pose.isAttackAnim() fast-skip -> 0 allocs
  {
    Pose idlePose;
    idlePose.setSkeleton(&skel);
    require(idlePose.startAnim(solver, &seqBase, 0, BS_RUN, Pose::Force, 1000), "shadow idle run");

    uint64_t skipAllocs = 0, skipBytes = 0;
    {
      ScopedAllocCounter c(skipAllocs, skipBytes);
      const auto res = indexedSelectShadowAttack(idlePose, 1100, false);
      doNotOptimize(res);
      require(!res.has_value(), "shadow fast-skip must return nullopt");
    }
    if(kCanCountAllocs)
      require(skipAllocs == 0 && skipBytes == 0, "shadow fast-skip must do 0 allocs");

    Pose atkPose;
    atkPose.setSkeleton(&skel);
    require(atkPose.startAnim(solver, &seqBase, 0, BS_RUN, Pose::Force, 1000), "shadow atk base");
    require(atkPose.startAnim(solver, &seqAtk, 0, BS_HIT, Pose::Force, 1020), "shadow atk");

    uint64_t scanAllocs = 0, scanBytes = 0;
    {
      ScopedAllocCounter c(scanAllocs, scanBytes);
      const auto res = indexedSelectShadowAttack(atkPose, 1100, true);
      doNotOptimize(res);
      require(res.has_value() && res->sequence == &seqAtk, "shadow scan must find attack");
    }
    if(kCanCountAllocs)
      require(scanAllocs == 0 && scanBytes == 0, "shadow selection scan must do 0 allocs");
  }

  // X-SOMA classification loop -> 0 allocs
  {
    Pose xsPose;
    xsPose.setSkeleton(&skel);
    xsPose.setUseXsomaSidecars(true);
    require(xsPose.startAnim(solver, &seqBase, 0, BS_RUN, Pose::Force, 1000), "xs base");
    require(xsPose.startAnim(solver, &seqOv, 0, BS_NONE, Pose::Force, 1010), "xs ov");

    uint64_t xsAllocs = 0, xsBytes = 0;
    {
      ScopedAllocCounter c(xsAllocs, xsBytes);
      const auto res = indexedClassifyXsoma(xsPose, 1100, true, &xsomaSkel, true);
      doNotOptimize(res);
      require(res.hasBase && res.ovCount == 1, "xs classification must find base and overlay");
    }
    if(kCanCountAllocs)
      require(xsAllocs == 0 && xsBytes == 0, "X-SOMA classification loop must do 0 allocs");
  }
  }

// ============================================================================
// 4. Paired Before/After Allocation & Latency Microbenchmark
// ============================================================================

struct Stats final {
  double p50Ns = 0.0;
  double p95Ns = 0.0;
  };

Stats computeStats(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  Stats s{};
  if(n == 0)
    return s;
  s.p50Ns = (n % 2 == 1) ? samples[n / 2] : 0.5 * (samples[n / 2 - 1] + samples[n / 2]);
  const size_t idx95 = std::min(n - 1, size_t(double(n - 1) * 0.95));
  s.p95Ns = samples[idx95];
  return s;
  }

template <class Fn>
double measureBatchNs(size_t batch, Fn&& fn) {
  using Clock = std::chrono::steady_clock;
  const auto t0 = Clock::now();
  for(size_t i = 0; i < batch; ++i)
    fn(i);
  std::atomic_signal_fence(std::memory_order_seq_cst);
  const auto t1 = Clock::now();
  return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(batch);
  }

void testPairedBeforeAfterBenchmark() {
  constexpr size_t Rounds = 21;
  constexpr size_t Batch  = 512;

  const Skeleton skel = makeSkeleton(32, "POSE_CLAYER_BENCH.MDS");
  AnimationSolver solver;
  solver.setSkeleton(&skel);

  const Animation::Sequence seq1 = makeSyntheticSequence(skel, "S_B1", 1, Animation::Loop, 8, 25.f, 0.1f);
  const Animation::Sequence seq2 = makeSyntheticSequence(skel, "S_B2", 2, Animation::Loop, 8, 25.f, 0.3f);
  const Animation::Sequence seq3 = makeSyntheticSequence(skel, "S_B3", 3, Animation::Loop, 8, 25.f, 0.5f);

  Pose pose1;
  pose1.setSkeleton(&skel);
  require(pose1.startAnim(solver, &seq1, 0, BS_RUN, Pose::Force, 1000), "bench pose1");

  Pose pose3;
  pose3.setSkeleton(&skel);
  require(pose3.startAnim(solver, &seq1, 0, BS_RUN, Pose::Force, 1000), "bench pose3 layer 1");
  require(pose3.startAnim(solver, &seq2, 0, BS_HIT, Pose::Force, 1016), "bench pose3 layer 2");
  require(pose3.startAnim(solver, &seq3, 0, BS_ITEMINTERACT, Pose::Force, 1032), "bench pose3 layer 3");

  auto scanBefore = [](const Pose& p, uint64_t tick) {
    uint64_t acc = 0;
    for(const auto& l : p.combatLayers(tick))
      acc += l.time ^ l.origin;
    doNotOptimize(acc);
    };
  auto scanAfter = [](const Pose& p, uint64_t tick) {
    uint64_t acc = 0;
    for(size_t i = 0, n = p.combatLayerCount(); i < n; ++i) {
      const auto l = p.combatLayer(i, tick);
      acc += l.time ^ l.origin;
      }
    doNotOptimize(acc);
    };

  uint64_t scan1BA = 0, scan1BB = 0, scan1AA = 0, scan1AB = 0;
  uint64_t scan3BA = 0, scan3BB = 0, scan3AA = 0, scan3AB = 0;
  uint64_t paradeBA = 0, paradeBB = 0, paradeAA = 0, paradeAB = 0;

  {
    ScopedAllocCounter c(scan1BA, scan1BB);
    scanBefore(pose1, 1200);
  }
  {
    ScopedAllocCounter c(scan1AA, scan1AB);
    scanAfter(pose1, 1200);
  }
  {
    ScopedAllocCounter c(scan3BA, scan3BB);
    scanBefore(pose3, 1200);
  }
  {
    ScopedAllocCounter c(scan3AA, scan3AB);
    scanAfter(pose3, 1200);
  }
  {
    ScopedAllocCounter c(paradeBA, paradeBB);
    const auto r = oracleMeleeParadeLayer(pose1, 1200);
    doNotOptimize(r);
  }
  {
    ScopedAllocCounter c(paradeAA, paradeAB);
    const auto r = NpcMelee::meleeParadeLayer(pose1, 1200);
    doNotOptimize(r);
  }

  if(kCanCountAllocs) {
    require(scan1BA >= 1 && scan1AA == 0 && scan1AB == 0,
            "scan_1_layer must eliminate heap allocations (before >= 1, after == 0)");
    require(scan3BA >= 1 && scan3AA == 0 && scan3AB == 0,
            "scan_3_layers must eliminate heap allocations (before >= 1, after == 0)");
    require(paradeBA >= 1 && paradeAA == 0 && paradeAB == 0,
            "parade_idle_skip must eliminate heap allocations (before >= 1, after == 0)");
    }

  std::vector<double> scan1B(Rounds), scan1A(Rounds);
  std::vector<double> scan3B(Rounds), scan3A(Rounds);
  std::vector<double> paradeB(Rounds), paradeA(Rounds);

  auto runScan1B = [&]() {
    return measureBatchNs(Batch, [&](size_t i) { scanBefore(pose1, 1200u + uint64_t(i)); });
    };
  auto runScan1A = [&]() {
    return measureBatchNs(Batch, [&](size_t i) { scanAfter(pose1, 1200u + uint64_t(i)); });
    };
  auto runScan3B = [&]() {
    return measureBatchNs(Batch, [&](size_t i) { scanBefore(pose3, 1200u + uint64_t(i)); });
    };
  auto runScan3A = [&]() {
    return measureBatchNs(Batch, [&](size_t i) { scanAfter(pose3, 1200u + uint64_t(i)); });
    };
  auto runParadeB = [&]() {
    return measureBatchNs(Batch, [&](size_t i) {
      const auto r = oracleMeleeParadeLayer(pose1, 1200u + uint64_t(i));
      doNotOptimize(r);
      });
    };
  auto runParadeA = [&]() {
    return measureBatchNs(Batch, [&](size_t i) {
      const auto r = NpcMelee::meleeParadeLayer(pose1, 1200u + uint64_t(i));
      doNotOptimize(r);
      });
    };

  // Warmup
  doNotOptimize(runScan1B()); doNotOptimize(runScan1A());
  doNotOptimize(runScan3B()); doNotOptimize(runScan3A());
  doNotOptimize(runParadeB()); doNotOptimize(runParadeA());

  for(size_t r = 0; r < Rounds; ++r) {
    if((r % 2) == 0) {
      scan1A[r]  = runScan1A();  scan1B[r]  = runScan1B();
      scan3A[r]  = runScan3A();  scan3B[r]  = runScan3B();
      paradeA[r] = runParadeA(); paradeB[r] = runParadeB();
      } else {
      scan1B[r]  = runScan1B();  scan1A[r]  = runScan1A();
      scan3B[r]  = runScan3B();  scan3A[r]  = runScan3A();
      paradeB[r] = runParadeB(); paradeA[r] = runParadeA();
      }
    }

  const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a,
                            uint64_t bA, uint64_t bB, uint64_t aA, uint64_t aB) {
    const Stats sb = computeStats(b);
    const Stats sa = computeStats(a);
    std::printf("  %-18s before p50=%7.1f ns (p95=%7.1f ns, %llu allocs/%llu B) | "
                "after p50=%7.1f ns (p95=%7.1f ns, %llu allocs/%llu B)\n",
                op, sb.p50Ns, sb.p95Ns,
                static_cast<unsigned long long>(bA), static_cast<unsigned long long>(bB),
                sa.p50Ns, sa.p95Ns,
                static_cast<unsigned long long>(aA), static_cast<unsigned long long>(aB));
    };

  std::printf("[bench pose_combat_layers] (%zu interleaved rounds, batch=%zu):\n", Rounds, Batch);
  printRow("scan_1_layer",     scan1B,  scan1A,  scan1BA,  scan1BB,  scan1AA,  scan1AB);
  printRow("scan_3_layers",    scan3B,  scan3A,  scan3BA,  scan3BB,  scan3AA,  scan3AB);
  printRow("parade_idle_skip", paradeB, paradeA, paradeBA, paradeBB, paradeAA, paradeAB);
  std::printf("Scope note: metrics apply strictly to isolated Pose combat-layer traversal and "
              "parade idle-skip microbenchmarks; do not extrapolate to full-game FPS or total engine RSS.\n");
  }

} // namespace

int main() {
  testBitForBitParityAndBounds();
  testCallerEquivalence();
  testZeroAllocations();
  testPairedBeforeAfterBenchmark();
  std::printf("Pose combat layers contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
