#include "asset/modeltypes.h"
#include "animationsound.h"
#include "game/serialize.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/clipcache.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

struct PoseClipContract final : AnimationSound {
  unsigned sounds = 0;
  void emitSoundEffect(std::string_view, float, bool) override { ++sounds; }

  static auto cache(size_t bytes, ClipCache::Reader read) {
    return std::shared_ptr<ClipCache>(new ClipCache(nullptr,bytes,std::move(read)));
    }
  };

static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve value copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must support nothrow move semantics");
#if defined(__x86_64__) && defined(__LP64__) && !defined(_GLIBCXX_DEBUG) && !defined(_DEBUG)
static_assert(sizeof(Pose) <= 512,
              "dormant Pose must stay <= 512 B with lazy GroundIkState and ReactionIkState");
#endif

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_POSE_CONTRACT_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_POSE_CONTRACT_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_POSE_CONTRACT_HAS_ASAN 1
#endif
#if !defined(GOTHIC_POSE_CONTRACT_HAS_ASAN)
#  define GOTHIC_POSE_CONTRACT_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_POSE_CONTRACT_HAS_ASAN == 0);

#if !GOTHIC_POSE_CONTRACT_HAS_ASAN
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

#if !GOTHIC_POSE_CONTRACT_HAS_ASAN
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

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

Tempest::Matrix4x4 makeTransform(float x, float y, float z, float yawDeg = 0.f) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  if(yawDeg != 0.f)
    m.rotateOY(yawDeg);
  return m;
  }

bool matricesExact(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  return std::memcmp(a.data(), b.data(), 16 * sizeof(float)) == 0;
  }

bool matricesNear(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b, float eps = 1e-3f) {
  for(size_t i = 0; i < 16; ++i) {
    if(!std::isfinite(a.data()[i]) || !std::isfinite(b.data()[i]))
      return false;
    if(std::fabs(a.data()[i] - b.data()[i]) > eps)
      return false;
    }
  return true;
  }

Skeleton makeSkeleton(size_t boneCount, std::string_view name) {
  asset::ModelHierarchy src{};
  src.nodes.reserve(boneCount);
  for(size_t i = 0; i < boneCount; ++i) {
    asset::ModelHierarchyNode node{};
    node.parent_index = i == 0 ? int16_t(-1) : int16_t((i - 1) / 2);
    if(i == 0)
      node.name = "BIP01";
    else if(i == 1)
      node.name = "ZS_RIGHTHAND";
    else if(i == 2)
      node.name = "ZS_LEFTHAND";
    else
      node.name = "BONE_" + std::to_string(i);

    auto local = makeTransform(float(i % 5) * 4.f, float(i + 1) * 3.f, float(i % 3) * 2.f, float(i) * 5.f);
    const float* d = local.data();
    for(unsigned col = 0; col < 4; ++col)
      node.transform.columns[col] = {d[col * 4 + 0], d[col * 4 + 1], d[col * 4 + 2], d[col * 4 + 3]};
    src.nodes.push_back(std::move(node));
    }
  src.bbox.min = {-30.f, 0.f, -30.f};
  src.bbox.max = {30.f, 180.f, 30.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

void testColdPose() {
  using namespace std::chrono_literals;
  const Skeleton skeleton = makeSkeleton(3,"POSE_STREAM.MDS");
  AnimationSolver solver;
  solver.setSkeleton(&skeleton);
  ClipCache::Clip clip;
  clip.frameCount = 6;
  clip.nodeIndex = {0,1};
  clip.bytes = 12*sizeof(asset::AnimationSample);
  auto next = clip;
  ClipCache::Samples samples(12);
  for(size_t i=0; i<samples.size(); ++i) {
    samples[i].rotation.w = 1.f;
    samples[i].position.x = i%2 ? float(i) : 0.f;
    }
  std::promise<void> release;
  auto gate = release.get_future().share();
  auto cache = PoseClipContract::cache(2*clip.bytes,[&](const ClipCache::Clip&) {
    if(gate.wait_for(5s)!=std::future_status::ready)
      throw std::runtime_error("pose reader timed out");
    return samples;
    });
  auto drain = [&] {
    const auto deadline = std::chrono::steady_clock::now()+5s;
    while(cache->stats().pending!=0) {
      require(std::chrono::steady_clock::now()<deadline,"pose read did not finish");
      std::this_thread::sleep_for(1ms);
      }
    };
  Animation::Sequence seq, follow;
  seq.name = "T_STEP";
  seq.data = std::make_shared<Animation::AnimData>();
  auto& d = *seq.data;
  d.numFrames = clip.frameCount;
  d.lastFrame = d.numFrames-1;
  d.fpsRate = 10.f;
  d.nodeIndex = clip.nodeIndex;
  d.sfx.emplace_back().frame = 1;
  d.hasMoveTr = true;
  d.tr = {{0,0,0},{1,0,0},{2,0,0},{3,0,0},{4,0,0}};
  d.moveTr = {5,0,0};
  auto eager = seq;
  eager.data = std::make_shared<Animation::AnimData>(d);
  eager.data->samples = samples;
  d.cache = cache;
  d.clip = &clip;
  follow.data = std::make_shared<Animation::AnimData>(d);
  follow.data->clip = &next;
  seq.nextPtr = &follow;
  Pose pose, reference;
  pose.setSkeleton(&skeleton);
  reference.setSkeleton(&skeleton);
  pose.setObjectMatrix(Tempest::Matrix4x4::mkIdentity(),false);
  reference.setObjectMatrix(Tempest::Matrix4x4::mkIdentity(),false);
  pose.update(0,true);
  reference.update(0,true);
  require(!pose.hasSampledPose(),"empty skeleton update reported a sampled pose");
  const auto previous = pose.transform()[1];
  require(pose.startAnim(solver,&seq,0,BS_RUN,Pose::Force,0),"cold layer must start");
  require(reference.startAnim(solver,&eager,0,BS_RUN,Pose::Force,0),"reference layer must start");
  PoseClipContract probe;
  pose.processSfx(probe,250);
  require(probe.sounds==1 && pose.animMoveSpeed(100,100).x==1.f && cache->stats().pending==0,
          "logical events and root movement must not require pose reads");
  pose.update(250,false);
  require(!pose.hasSampledPose(),"pending clip reported a sampled pose");
  require(!pose.pinAttack(seq),"a pending hand trajectory must not open a physical attack window");
  require(matricesExact(previous,pose.transform()[1]),"pending pose changed before samples arrived");
  auto moved = Tempest::Matrix4x4::mkIdentity();
  moved.translate(10.f,0.f,0.f);
  pose.setObjectMatrix(moved,false);
  reference.setObjectMatrix(moved,false);
  pose.processSfx(probe,350);
  pose.update(350,false);
  require(probe.sounds==1,"pending pose replayed a sound");
  require(pose.needsLayerPoseUpdate(),"pending pose lost its retry");
  require(matricesNear(moved*previous,pose.transform()[1]),"pending layers must follow world movement");
  release.set_value();
  drain();
  require(pose.pinAttack(seq),"a ready hand trajectory must permit a physical attack");
  pose.beginSkeletonBatch();
  pose.update(400,false);
  require(!pose.hasSampledPose(),"deferred skeleton reported a sampled pose");
  pose.endSkeletonBatch();
  require(pose.hasSampledPose(),"loaded clip did not publish its sampled pose");
  reference.update(400,false);
  drain();
  pose.update(425,false);
  reference.update(425,false);
  require(!matricesNear(moved*previous,reference.transform()[1]) && matricesNear(pose.transform()[1],reference.transform()[1]),
          "late pose must resume at the current phase");
  eager.data->nodeIndex = {3,4};
  reference.update(450,true);
  require(!reference.hasSampledPose(),"track outside the skeleton reported a sampled pose");
  cache->reset();
  require(cache->stats().residentBytes==2*clip.bytes,"pose and transition must keep their leases");
  pose.releaseSamples();
  require(cache->stats().residentBytes==0,"a deferred pose must release all leases");

  // The moving layer occupies the whole budget. A one-frame layer on a
  // different bone must fall back locally and recover once the mover stops.
  ClipCache::Clip still;
  still.frameCount = 1;
  still.nodeIndex = {2};
  still.bytes = sizeof(asset::AnimationSample);
  cache = PoseClipContract::cache(clip.bytes,[&](const ClipCache::Clip& block) {
    if(&block==&clip)
      return samples;
    ClipCache::Samples result(1);
    result[0].rotation.w = 1.f;
    result[0].position.x = 50.f;
    return result;
    });
  d.cache = cache;
  seq.nextPtr = nullptr;
  d.prefetch();
  drain();
  const auto bind = pose.transform()[2];
  Animation::Sequence prior;
  prior.name = "S_PRIOR";
  prior.layer = 1;
  prior.data = std::make_shared<Animation::AnimData>();
  prior.data->numFrames = 1;
  prior.data->nodeIndex = still.nodeIndex;
  prior.data->samples = {samples[1]};
  require(pose.startAnim(solver,&prior,0,BS_RUN,Pose::Force,426),"prior layer must start");
  pose.update(426,false);
  require(!matricesNear(bind,pose.transform()[2]),"prior layer must drive a second bone");
  auto upper = prior;
  upper.name = "S_UPPER";
  upper.data = std::make_shared<Animation::AnimData>(*prior.data);
  upper.data->samples.clear();
  upper.data->cache = cache;
  upper.data->clip = &still;
  require(pose.startAnim(solver,&upper,0,BS_RUN,Pose::Force,430),"upper layer must start");
  drain();
  require(upper.data->budgetBlocked(),"pinned mover must block the upper layer");
  pose.update(440,false);
  require(!pose.hasSampledPose(),"partially sampled fallback reported a complete pose");
  const auto hand = pose.transform()[1];
  pose.update(470,false);
  require(!matricesNear(hand,pose.transform()[1]) && matricesNear(bind,pose.transform()[2]),
          "over-budget layer must use bind transforms without freezing the mover");
  require(pose.stopAnim(seq.name),"mover must stop");
  pose.update(480,false);
  drain();
  pose.update(490,false);
  drain();
  pose.update(500,false);
  pose.update(1300,false);
  require(!upper.data->budgetBlocked() && !matricesNear(bind,pose.transform()[2]),
          "one-frame layer must resume when its memory is available");
  auto oversized = still;
  oversized.bytes = 2*clip.bytes;
  auto broken = upper;
  broken.name = "S_BROKEN";
  broken.data = std::make_shared<Animation::AnimData>(*upper.data);
  broken.data->clip = &oversized;
  require(pose.startAnim(solver,&broken,0,BS_RUN,Pose::Force,1400),"failed layer must start logically");
  pose.update(1400,false);
  require(broken.data->failed() && !pose.needsLayerPoseUpdate() && matricesNear(bind,pose.transform()[2]),
          "failed layer must clear stale tracks and stop retrying");
  }

void testFootprintAndSlabSizing() {
  // Previously Pose embedded 4 fixed [255] bone arrays (~30.8 KiB) plus inline ragdoll vectors (~36 KiB total).
  require(sizeof(Pose) < 8192, "sizeof(Pose) must stay compact without inline [MaxSkeletalNodes] arrays");

  Pose pose;
  require(pose.boneCount() == 0, "empty Pose must report 0 bones");
  require(pose.boneSlabBytes() == 0, "empty Pose must allocate 0 bone slab bytes");
  require(pose.transform() == nullptr, "empty Pose transform() must be null");
  require(!pose.hasRagdollStateAllocated(), "empty Pose must not allocate ragdoll state");
  require(!pose.hasRagdollPose() && !pose.isRagdollBlending(), "empty Pose must not report ragdoll activity");
  require(matricesExact(pose.rootBone(), Tempest::Matrix4x4::mkIdentity()),
          "empty Pose rootBone() must safely return identity");
  require(matricesExact(pose.bone(0), Tempest::Matrix4x4::mkIdentity()),
          "out-of-range Pose::bone() must safely return identity");

  const Skeleton smallSkel = makeSkeleton(6, "POSE_CONTRACT_SMALL.MDS");
  pose.setSkeleton(&smallSkel);
  require(pose.boneCount() == 6, "6-bone skeleton must report 6 bones");
  require(pose.boneSlabBytes() > 0 && pose.boneSlabBytes() <= 1024,
          "6-bone slab must fit within 1 KiB");
  require(!pose.hasRagdollStateAllocated(), "ordinary skeleton setup must not allocate ragdoll state");
  require((reinterpret_cast<uintptr_t>(pose.transform()) % 16u) == 0u,
          "bone transform slab must be 16-byte aligned for SIMD");

  const Skeleton humanSkel = makeSkeleton(45, "POSE_CONTRACT_HUMAN45.MDS");
  pose.setSkeleton(&humanSkel);
  require(pose.boneCount() == 45, "45-bone skeleton must report 45 bones");
  require(pose.boneSlabBytes() > 0 && pose.boneSlabBytes() <= 6144,
          "45-bone slab must stay under 6 KiB (vs ~30.8 KiB fixed [255] arrays)");
  require(!pose.hasRagdollStateAllocated(), "45-bone skeleton setup must not allocate ragdoll state");

  // Switching to nullptr must release the slab completely.
  pose.setSkeleton(nullptr);
  require(pose.boneCount() == 0, "clearing skeleton must reset boneCount to 0");
  require(pose.boneSlabBytes() == 0, "clearing skeleton must free bone slab memory");
  require(pose.transform() == nullptr, "clearing skeleton must null transform()");

  std::printf("Pose footprint: sizeof(Pose)=%zu B, 45-bone slab=%zu B\n",
              sizeof(Pose),
              [&] {
                Pose p;
                p.setSkeleton(&humanSkel);
                return p.boneSlabBytes();
              }());
  }

void testCopyMoveSemantics() {
  const Skeleton skel = makeSkeleton(45, "POSE_CONTRACT_COPY.MDS");
  Pose orig;
  orig.setSkeleton(&skel);
  const auto objA = makeTransform(120.f, 45.f, -310.f, 37.f);
  orig.setObjectMatrix(objA, true);
  const uint64_t revA = orig.revision();
  require(revA > 0, "setObjectMatrix(sync=true) must bump revision");

  Pose copy(orig);
  require(copy.boneCount() == orig.boneCount(), "copy ctor must preserve boneCount");
  require(copy.boneSlabBytes() == orig.boneSlabBytes(), "copy ctor must preserve slab byte size");
  require(copy.transform() != orig.transform(), "copy ctor must allocate independent bone slab");
  for(size_t i = 0; i < orig.boneCount(); ++i)
    require(matricesExact(copy.bone(i), orig.bone(i)), "copy ctor must match bone transforms bit-for-bit");

  const auto objB = makeTransform(-500.f, 12.f, 820.f, 140.f);
  copy.setObjectMatrix(objB, true);
  require(!matricesExact(copy.bone(0), orig.bone(0)), "mutating copy must diverge from original");
  require(orig.revision() == revA, "mutating copy must not touch original revision");

  // Copy assignment reuses existing allocation when capacity suffices.
  const Tempest::Matrix4x4* copyPtrBefore = copy.transform();
  copy = orig;
  require(copy.transform() == copyPtrBefore, "copy assignment of same bone count must reuse slab allocation");
  for(size_t i = 0; i < orig.boneCount(); ++i)
    require(matricesExact(copy.bone(i), orig.bone(i)), "copy assignment must restore transforms bit-for-bit");

  // Move transfers ownership without reallocating.
  const Tempest::Matrix4x4* movedPtr = copy.transform();
  Pose moved(std::move(copy));
  require(moved.transform() == movedPtr, "move ctor must transfer bone slab pointer");
  require(copy.boneSlabBytes() == 0 && copy.boneCount() == 0, "moved-from Pose must hold 0 slab bytes and 0 bones");
  copy.setSkeleton(&skel);
  require(copy.boneCount() == skel.tr.size() && copy.transform() != nullptr,
          "moved-from Pose must support re-attaching the same skeleton");

  Pose moveAssigned;
  moveAssigned = std::move(moved);
  require(moveAssigned.transform() == movedPtr, "move assignment must transfer bone slab pointer");
  require(moved.boneSlabBytes() == 0, "move-assigned-from Pose must hold 0 slab bytes");
  for(size_t i = 0; i < orig.boneCount(); ++i)
    require(matricesExact(moveAssigned.bone(i), orig.bone(i)), "moved Pose must retain exact transforms");
  }

void testLazyRagdollAndZeroLeak() {
  const Skeleton skel = makeSkeleton(45, "POSE_CONTRACT_RAGDOLL.MDS");
  const Skeleton otherSkel = makeSkeleton(6, "POSE_CONTRACT_OTHER.MDS");

  Pose pose;
  pose.setSkeleton(&skel);
  const auto object = makeTransform(12400.f, 320.f, -8900.f, 65.f);
  pose.setObjectMatrix(object, true);
  pose.update(1000, true);
  require(!pose.hasRagdollStateAllocated(), "active pose without ragdoll must keep ragdoll state unallocated");

  // Invalid inputs must not allocate ragdoll state.
  std::vector<Tempest::Matrix4x4> worldBones(pose.transform(), pose.transform() + pose.boneCount());
  require(!pose.setRagdollPose(&otherSkel, worldBones, {0, 1}), "mismatched skeleton must be rejected");
  require(!pose.hasRagdollStateAllocated(), "rejected setRagdollPose must not leave ragdoll state allocated");
  require(!pose.setRagdollPose(&skel, worldBones, {}), "empty physical bone list must be rejected");
  require(!pose.hasRagdollStateAllocated(), "empty bone list must not allocate ragdoll state");
  require(!pose.setRagdollPose(&skel, worldBones, {0}, std::numeric_limits<float>::quiet_NaN()),
          "NaN weight must be rejected");
  require(!pose.hasRagdollStateAllocated(), "NaN weight must not allocate ragdoll state");

  // Shift mapped bones slightly and step multiple ragdoll frames (reusing originScratch).
  std::vector<Tempest::Matrix4x4> shifted = worldBones;
  shifted[0].translate(0.f, -25.f, 0.f);
  shifted[1].translate(12.f, -18.f, 4.f);
  shifted[3].translate(-8.f, -22.f, 10.f);

  require(pose.setRagdollPose(&skel, shifted, {0, 1, 3}, 1.f), "valid ragdoll pose must be accepted");
  require(pose.hasRagdollPose() && pose.hasRagdollStateAllocated(), "ragdoll state must be allocated while active");
  for(uint64_t tick = 1016; tick <= 1080; tick += 16) {
    pose.update(tick, true);
    require(matricesNear(pose.bone(0), shifted[0], 1e-3f), "mapped bone 0 must match physical target");
    require(matricesNear(pose.bone(1), shifted[1], 1e-3f), "mapped bone 1 must match physical target");
    require(matricesNear(pose.bone(3), shifted[3], 1e-3f), "mapped bone 3 must match physical target");
    }

  // Deep copy while ragdolled keeps independent ragdoll state.
  Pose ragCopy(pose);
  require(ragCopy.hasRagdollPose() && ragCopy.hasRagdollStateAllocated(), "copied ragdoll Pose must keep ragdoll state");
  ragCopy.clearRagdollPose(false);
  require(!ragCopy.hasRagdollPose() && !ragCopy.hasRagdollStateAllocated(),
          "clearRagdollPose(false) must immediately free ragdoll state");
  require(pose.hasRagdollPose() && pose.hasRagdollStateAllocated(),
          "clearing copied Pose ragdoll must not affect original");

  // Transition back to animation and verify ragdoll state is freed once recovery finishes.
  pose.clearRagdollPose(true, 1096);
  require(!pose.hasRagdollPose() && pose.isRagdollBlending() && pose.hasRagdollStateAllocated(),
          "blendFromPhysical must transition into ragdoll recovery");
  for(uint64_t tick = 1112; tick <= 2200 && pose.isRagdollBlending(); tick += 16)
    pose.update(tick, true);
  require(!pose.isRagdollBlending(), "ragdoll recovery must converge to completion");
  require(!pose.hasRagdollStateAllocated(), "completed ragdoll recovery must free ragdoll state");
  }

void testSaveLoadRoundTrip() {
  const Skeleton skel = makeSkeleton(45, "POSE_CONTRACT_SAVE.MDS");
  AnimationSolver solver;
  solver.setSkeleton(&skel);

  Pose orig;
  orig.setSkeleton(&skel);
  const auto object = makeTransform(420.f, 80.f, -150.f, 22.f);
  orig.setObjectMatrix(object, true);
  orig.update(2000, true);

  std::vector<Tempest::Matrix4x4> shifted(orig.transform(), orig.transform() + orig.boneCount());
  shifted[0].translate(0.f, -15.f, 0.f);
  shifted[2].translate(6.f, -10.f, -5.f);
  require(orig.setRagdollPose(&skel, shifted, {0, 2}, 1.f), "ragdoll pose for save test must succeed");
  orig.update(2016, true);
  orig.clearRagdollPose(true, 2032);
  orig.update(2048, true);
  require(orig.isRagdollBlending(), "save fixture must be mid-recovery");

  std::vector<uint8_t> bytes;
  {
    Tempest::MemWriter writer(bytes);
    Serialize out(writer);
    out.setEntry("visual");
    orig.save(out);
    out.setEntry("ragdoll-recovery");
    orig.saveRagdollRecovery(out);
    }

  Pose loaded;
  loaded.setSkeleton(&skel);
  loaded.setObjectMatrix(object, true);
  {
    Tempest::MemReader reader(bytes);
    Serialize in(reader);
    require(in.setEntry("visual"), "saved visual entry must exist");
    loaded.load(in, solver);
    require(loaded.boneCount() == orig.boneCount(), "loaded Pose must preserve bone count");
    require(loaded.boneSlabBytes() == orig.boneSlabBytes(), "loaded Pose must keep compact bone slab size");
    for(size_t i = 0; i < orig.boneCount(); ++i)
      require(matricesExact(loaded.bone(i), orig.bone(i)), "loaded Pose transforms must match saved Pose bit-for-bit");
    loaded.update(2048, true);
    require(in.setEntry("ragdoll-recovery"), "saved ragdoll-recovery entry must exist");
    loaded.loadRagdollRecovery(in);
    }

  require(loaded.isRagdollBlending() && loaded.hasRagdollStateAllocated(),
          "loaded recovery must restore ragdoll blending state");
  for(uint64_t tick = 2064; tick <= 3200; tick += 16) {
    orig.update(tick, true);
    loaded.update(tick, true);
    for(size_t i = 0; i < orig.boneCount(); ++i)
      require(matricesNear(loaded.bone(i), orig.bone(i), 1e-3f),
              "reloaded recovery must track original bone transforms");
    if(!orig.isRagdollBlending() && !loaded.isRagdollBlending())
      break;
    }
  require(!orig.isRagdollBlending() && !loaded.isRagdollBlending(), "both recoveries must finish");
  require(!orig.hasRagdollStateAllocated() && !loaded.hasRagdollStateAllocated(),
          "both poses must free ragdoll state after recovery finishes");

  // Non-returning save must not allocate ragdoll state on load.
  std::vector<uint8_t> idleBytes;
  {
    Tempest::MemWriter writer(idleBytes);
    Serialize out(writer);
    out.setEntry("ragdoll-recovery");
    loaded.saveRagdollRecovery(out);
    }
  Pose idle;
  idle.setSkeleton(&skel);
  {
    Tempest::MemReader reader(idleBytes);
    Serialize in(reader);
    require(in.setEntry("ragdoll-recovery"), "idle recovery entry must exist");
    idle.loadRagdollRecovery(in);
    }
  require(!idle.isRagdollBlending() && !idle.hasRagdollStateAllocated(),
          "loading non-returning recovery must leave ragdoll state unallocated");
  }

Skeleton makeHumanoidRigSkeleton(std::string_view name) {
  asset::ModelHierarchy src{};
  auto add = [&](const char* boneName, int16_t parent, float x, float y, float z, float yawDeg = 0.f) -> int16_t {
    asset::ModelHierarchyNode node{};
    node.name         = boneName;
    node.parent_index = parent;
    const auto local  = makeTransform(x, y, z, yawDeg);
    const float* d    = local.data();
    for(unsigned col = 0; col < 4; ++col)
      node.transform.columns[col] = {d[col * 4 + 0], d[col * 4 + 1], d[col * 4 + 2], d[col * 4 + 3]};
    src.nodes.push_back(std::move(node));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root   = add("BIP01", -1, 0.f, 0.f, 0.f);
  const int16_t pelvis = add("BIP01 PELVIS", root, 0.f, 95.f, 0.f);
  const int16_t spine  = add("BIP01 SPINE", pelvis, 0.f, 12.f, 0.f);
  const int16_t spine1 = add("BIP01 SPINE1", spine, 0.f, 14.f, 0.f);
  const int16_t chest  = add("BIP01 SPINE2", spine1, 0.f, 16.f, 0.f);
  const int16_t neck   = add("BIP01 NECK", chest, 0.f, 15.f, 0.f);
  const int16_t head   = add("BIP01 HEAD", neck, 0.f, 12.f, 0.f);
  (void)add("ZS_HELMET", head, 0.f, 16.f, 0.f);

  const int16_t rClav  = add("BIP01 R CLAVICLE", neck, -6.f, -2.f, 0.f);
  const int16_t rUpper = add("BIP01 R UPPERARM", rClav, -14.f, 0.f, 0.f);
  const int16_t rFore  = add("BIP01 R FOREARM", rUpper, -25.f, 0.f, 0.f);
  const int16_t rHand  = add("BIP01 R HAND", rFore, -23.f, 0.f, 0.f);
  (void)add("BIP01 R FINGER0", rHand, -6.f, 0.f, 0.f);
  (void)add("ZS_RIGHTHAND", rHand, 0.f, 2.f, 0.f, 180.f);

  const int16_t lClav  = add("BIP01 L CLAVICLE", neck, 6.f, -2.f, 0.f);
  const int16_t lUpper = add("BIP01 L UPPERARM", lClav, 14.f, 0.f, 0.f);
  const int16_t lFore  = add("BIP01 L FOREARM", lUpper, 25.f, 0.f, 0.f);
  const int16_t lHand  = add("BIP01 L HAND", lFore, 23.f, 0.f, 0.f);
  (void)add("BIP01 L FINGER0", lHand, 6.f, 0.f, 0.f);
  (void)add("ZS_LEFTHAND", lHand, 0.f, 1.f, 0.f);

  const int16_t lThigh = add("BIP01 L THIGH", pelvis, -11.f, -8.f, 0.f);
  const int16_t lCalf  = add("BIP01 L CALF", lThigh, 0.f, -42.f, 0.f);
  const int16_t lFoot  = add("BIP01 L FOOT", lCalf, 0.f, -40.f, 0.f);
  (void)add("BIP01 L TOE0", lFoot, 0.f, 0.f, 14.f);

  const int16_t rThigh = add("BIP01 R THIGH", pelvis, 11.f, -8.f, 0.f);
  const int16_t rCalf  = add("BIP01 R CALF", rThigh, 0.f, -42.f, 0.f);
  const int16_t rFoot  = add("BIP01 R FOOT", rCalf, 0.f, -40.f, 0.f);
  (void)add("BIP01 R TOE0", rFoot, 0.f, 0.f, 14.f);

  while(src.nodes.size() < 45) {
    const std::string extra = "AUX_BONE_" + std::to_string(src.nodes.size());
    (void)add(extra.c_str(), chest, 0.f, 1.f, 0.f);
    }
  src.bbox.min = {-30.f, 0.f, -30.f};
  src.bbox.max = { 30.f, 180.f, 30.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

struct ProbingGuard final {
  bool prev = false;
  explicit ProbingGuard(bool v) noexcept : prev(FootIk::isProbing()) { FootIk::setProbing(v); }
  ~ProbingGuard() noexcept { FootIk::setProbing(prev); }
  ProbingGuard(const ProbingGuard&)            = delete;
  ProbingGuard& operator=(const ProbingGuard&) = delete;
  };

void testLazyProceduralIkContract() {
  const Skeleton humA   = makeHumanoidRigSkeleton("POSE_LAZY_IK_HUM_A.MDS");
  const Skeleton humB   = makeHumanoidRigSkeleton("POSE_LAZY_IK_HUM_B.MDS");
  const Skeleton badSk  = makeSkeleton(12, "POSE_LAZY_IK_BAD.MDS");

  // Prime all 5 skeleton rig caches on humA and humB once outside allocation counters.
  require(FootIk::isValidFor(&humA) && !FootIk::isQuadrupedFor(&humA) &&
          Lean::isValidFor(&humA) && Gaze::isValidFor(&humA) &&
          Flinch::isValidFor(&humA) && Reach::isValidFor(&humA),
          "humanoid fixture A must validate all 5 procedural IK rigs");
  require(FootIk::isValidFor(&humB) && Lean::isValidFor(&humB) &&
          Gaze::isValidFor(&humB) && Flinch::isValidFor(&humB) && Reach::isValidFor(&humB),
          "humanoid fixture B must validate all 5 procedural IK rigs");
  // Prime Skeleton::findNode index on humB so warm cross-skeleton setSkeleton(&humB) checks 0 Pose/IK allocs.
  (void)humB.findNode("ZS_RIGHTHAND");
  require(!FootIk::isValidFor(&badSk) && !Lean::isValidFor(&badSk) &&
          !Gaze::isValidFor(&badSk) && !Flinch::isValidFor(&badSk) && !Reach::isValidFor(&badSk),
          "minimal fixture must remain invalid for all 5 procedural IK rigs");

  // 1) Dormant 0-alloc invariants across validity queries, probes, no-op updates, mkSkeleton, rebind, and idle copy-assign.
  {
    Pose p, p2;
    p.setSkeleton(&humA);
    p2.setSkeleton(&humA);
    const auto objA = makeTransform(200.f, 0.f, -150.f, 15.f);
    const auto objB = makeTransform(210.f, 0.f, -145.f, 20.f);
    p.setObjectMatrix(objA, true);
    p.update(1000, true);
    require(!p.hasGroundIkAllocated() && !p.hasReactionIkAllocated() && !p.hasArcheryIkAllocated(),
            "dormant Pose must keep all lazy IK boxes unallocated");

    FootIk refIk;   refIk.setSkeleton(&humA);
    Lean   refLean; refLean.setSkeleton(&humA);
    Gaze   refGaze; refGaze.setSkeleton(&humA);
    Flinch refFl;   refFl.setSkeleton(&humA);
    Reach  refRc;   refRc.setSkeleton(&humA);

    uint64_t allocs = 0, bytes = 0;
    {
      ProbingGuard pg(true);
      ScopedAllocCounter ac(allocs, bytes);
      require(p.isFootIkValid() && !p.isFootIkQuadruped() && p.isLeanValid() &&
              p.isGazeValid() && p.isFlinchValid() && p.isReachValid(),
              "dormant Pose validity queries must succeed");
      p.setFootIkCaptureAnkles(false);
      p.setFootIkCaptureAnkles(true);
      p.clearGaze();

      const auto rm = p.reachMetrics();
      require(rm.armLength == refRc.armLength() &&
              rm.upper[0] == refRc.upperBone(0) && rm.upper[1] == refRc.upperBone(1) &&
              rm.foot[0] == refRc.footBone(0) && rm.foot[1] == refRc.footBone(1),
              "dormant Pose::reachMetrics() must match standalone Reach");

      FootIk::Probe fp{}, fpRef{};
      Lean::Probe   lp{}, lpRef{};
      Gaze::Probe   gp{}, gpRef{}, gpFwd{}, gpFwdRef{};
      Flinch::Probe flp{}, flpRef{};
      Reach::Probe  rp{}, rpRef{};
      p.probeFootIk(fp, FootIk::Input{}); refIk.probe(fpRef, FootIk::Input{});
      p.probeLean(lp);                    refLean.probe(lpRef);
      p.probeGaze(gp);                    refGaze.probe(gpRef);
      p.probeGaze(gpFwd, {0.f, 0.f, 1.f});
      refGaze.syncFromSkeleton(p.transform(), p.boneCount());
      Gaze::Input gSync{}; gSync.forward = {0.f, 0.f, 1.f}; gSync.dt = 16;
      (void)refGaze.update(gSync);
      refGaze.probe(gpFwdRef);
      p.probeFlinch(flp);                 refFl.probe(flpRef);
      p.probeReach(rp);                   refRc.probe(rpRef);
      require(fp.valid == fpRef.valid && fp.numLegs == fpRef.numLegs && fp.weight == fpRef.weight &&
              lp.valid == lpRef.valid && lp.active == lpRef.active &&
              gp.valid == gpRef.valid && gp.active == gpRef.active &&
              gpFwd.valid == gpFwdRef.valid && gpFwd.head == gpFwdRef.head && gpFwd.hipsYaw == gpFwdRef.hipsYaw &&
              flp.valid == flpRef.valid && flp.active == flpRef.active &&
              rp.valid == rpRef.valid && rp.armLength == rpRef.armLength,
              "dormant Pose::probe*() must match standalone probes");

      // prepareFootIkCapture when !skeletonDirty must be a 0-alloc no-op.
      p.prepareFootIkCapture();

      // Dormant / no-op / invalid / NaN updates must return false and stay unallocated.
      FootIk::Input fOff{}; fOff.enable = false; fOff.dt = 16; fOff.ground[0].hasCol = true;
      FootIk::Input fNoG{}; fNoG.enable = true;  fNoG.dt = 16;
      FootIk::Input fHard{}; fHard.enable = true; fHard.hardOff = true; fHard.dt = 16; fHard.ground[0].hasCol = true;
      require(!p.updateFootIk(fOff) && !p.updateFootIk(fNoG) && !p.updateFootIk(fHard),
              "dormant updateFootIk calls must return false");

      Lean::Input lOff{};     lOff.active = false;    lOff.grounded = false; lOff.forward = {0.f, 0.f, 1.f}; lOff.dt = 16;
      Lean::Input lZeroFwd{}; lZeroFwd.active = true; lZeroFwd.grounded = true; lZeroFwd.forward = {0.f, 0.f, 0.f}; lZeroFwd.dt = 16;
      Lean::Input lZeroDt{};  lZeroDt.active = true;  lZeroDt.grounded = true;  lZeroDt.forward = {0.f, 0.f, 1.f};  lZeroDt.dt = 0;
      require(!p.updateLean(lOff) && !p.updateLean(lZeroFwd) && !p.updateLean(lZeroDt),
              "dormant updateLean calls must return false");

      Gaze::Input gOff{}; gOff.active = false; gOff.steady = false; gOff.dt = 16;
      require(!p.updateGaze(gOff), "dormant updateGaze call must return false");

      Flinch::Input flIn{}; flIn.forward = {0.f, 0.f, 1.f}; flIn.dt = 16;
      require(!p.updateFlinch(flIn), "dormant updateFlinch call must return false");
      Flinch::Bump badBump{}; badBump.normal = {1.f, 0.f, 0.f}; badBump.strength = 0.f;
      p.flinchBump(badBump, {0.f, 0.f, 1.f});
      badBump.strength = std::numeric_limits<float>::quiet_NaN();
      p.flinchBump(badBump, {0.f, 0.f, 1.f});

      Reach::Input rOff{}; rOff.active = false; rOff.dt = 16;
      require(!p.updateReach(rOff), "dormant updateReach call must return false");

      // Dormant mkSkeleton, idle copy-assign, and warm cross-skeleton rebind must all be 0-alloc.
      p.setObjectMatrix(objB, true);
      p2 = p;
      p.setSkeleton(&humB);
      p.setSkeleton(&humA);
    }
    if(kCanCountAllocs && (allocs != 0 || bytes != 0)) {
      std::fprintf(stderr, "FAIL: dormant Pose IK sequence allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(allocs), static_cast<unsigned long long>(bytes));
      std::exit(EXIT_FAILURE);
      }
    require(!p.hasGroundIkAllocated() && !p.hasReactionIkAllocated() &&
            !p2.hasGroundIkAllocated() && !p2.hasReactionIkAllocated(),
            "dormant sequence must leave GroundIkState and ReactionIkState unallocated");
  }

  // 2) Strict 2-box independence + steady-state 0-alloc reuse + copy/move/save/load/rebind lifecycle.
  {
    ProbingGuard pgOff(false);
    Pose pGround, pReact;
    pGround.setSkeleton(&humA);
    pReact.setSkeleton(&humA);
    const auto obj = makeTransform(50.f, 0.f, 30.f, 0.f);
    pGround.setObjectMatrix(obj, true);
    pReact.setObjectMatrix(obj, true);

    FootIk::Input fIn{};
    fIn.enable = true;
    fIn.floorY = 0.f;
    fIn.dt     = 100;
    fIn.ground[0] = {true, -8.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    fIn.ground[1] = {true,  2.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    require(pGround.updateFootIk(fIn), "active updateFootIk must succeed");
    require(!pGround.updateLean({true, true, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 80}) &&
            pGround.updateLean({true, true, {0.f, 4.f, 40.f}, {0.2f, 0.f, 0.98f}, 80}),
            "active updateLean must succeed");
    require(pGround.hasGroundIkAllocated() && !pGround.hasReactionIkAllocated() && !pGround.hasArcheryIkAllocated(),
            "FootIk+Lean activation must allocate only GroundIkState");

    Gaze::Input gIn{};
    gIn.active = true; gIn.source = Gaze::Source::Talk; gIn.forward = {0.f, 0.f, 1.f};
    gIn.target = {200.f, 165.f, 120.f}; gIn.dt = 100;
    require(pReact.updateGaze(gIn), "active updateGaze must succeed");
    pReact.flinchHit({{1.f, 0.f, 0.f}, 0.8f, 0.5f, 1.f}, {0.f, 0.f, 1.f});
    require(pReact.updateFlinch({{0.f, 0.f, 1.f}, false, 16}), "active updateFlinch must succeed");
    Reach::Input rIn{};
    rIn.dt = 32; rIn.active = true; rIn.toward = {0.f, 0.f, 1.f}; rIn.facing = {0.f, 0.f, 1.f};
    rIn.free = {true, true};
    rIn.target[0] = {true, true, {28.f, 130.f, 65.f}, {0.f, 0.f, -1.f}};
    rIn.target[1] = {true, true, {72.f, 130.f, 65.f}, {0.f, 0.f, -1.f}};
    require(pReact.updateReach(rIn), "active updateReach must succeed");
    require(!pReact.hasGroundIkAllocated() && pReact.hasReactionIkAllocated() && !pReact.hasArcheryIkAllocated(),
            "Gaze+Flinch+Reach activation must allocate only ReactionIkState");

    // Steady-state updates & active-to-active copy assignment reuse existing boxes with 0 allocs.
    Pose pGroundDst(pGround);
    Pose pReactDst(pReact);
    Pose pMoveDst;
    uint64_t steadyAllocs = 0, steadyBytes = 0;
    {
      ScopedAllocCounter ac(steadyAllocs, steadyBytes);
      (void)pGround.updateFootIk(fIn);
      (void)pGround.updateLean({true, true, {0.f, 6.f, 75.f}, {0.25f, 0.f, 0.97f}, 80});
      (void)pReact.updateGaze(gIn);
      (void)pReact.updateFlinch({{0.f, 0.f, 1.f}, false, 16});
      (void)pReact.updateReach(rIn);
      pGroundDst = pGround;
      pReactDst  = pReact;
      Pose pMoved(std::move(pGroundDst));
      pMoveDst = std::move(pMoved);
      require(pMoveDst.hasGroundIkAllocated() && !pGroundDst.hasGroundIkAllocated() && !pMoved.hasGroundIkAllocated(),
              "move must transfer GroundIkState without allocating");
    }
    if(kCanCountAllocs && (steadyAllocs != 0 || steadyBytes != 0)) {
      std::fprintf(stderr, "FAIL: steady-state active IK/copy/move allocated %llu times (%llu B)\n",
                   static_cast<unsigned long long>(steadyAllocs), static_cast<unsigned long long>(steadyBytes));
      std::exit(EXIT_FAILURE);
      }

    // Assigning idle Pose resets destination boxes; rebinding to incompatible/nullptr resets boxes.
    Pose pIdle;
    pIdle.setSkeleton(&humA);
    pReactDst = pIdle;
    require(!pReactDst.hasReactionIkAllocated() && !pReactDst.hasGroundIkAllocated(),
            "copying idle Pose must release ReactionIkState");
    pGround.setSkeleton(&badSk);
    require(!pGround.hasGroundIkAllocated() && !pGround.isFootIkValid(),
            "rebinding to incompatible skeleton must reset GroundIkState");
    pReact.setSkeleton(nullptr);
    require(!pReact.hasReactionIkAllocated() && !pReact.isGazeValid(),
            "rebinding to nullptr must reset ReactionIkState");
  }

  // 3) captureFootIkAnkles preservation across setSkeleton() + first-alloc bones.tr capture parity vs eager FootIk.
  {
    auto tiltedObj = makeTransform(1200.f, 0.f, -600.f, 0.f);
    tiltedObj.rotateOZ(25.f); // raises one foot relative to the other so captured animAnkle.y yields plant < 1

    Pose pNoCap;
    pNoCap.setFootIkCaptureAnkles(false);
    pNoCap.setSkeleton(&humA);
    pNoCap.setObjectMatrix(tiltedObj, true);
    require(!pNoCap.hasGroundIkAllocated(), "setObjectMatrix with captureAnkles=false must not allocate GroundIkState");
    {
      ProbingGuard pgOff(false);
      (void)pNoCap.ensureFootIk();
    }

    ProbingGuard pgOn(true);
    FootIk::Probe prNoCap{};
    pNoCap.probeFootIk(prNoCap, FootIk::Input{});
    require(prNoCap.valid && prNoCap.leg[0].plant == 1.f && prNoCap.leg[1].plant == 1.f,
            "setFootIkCaptureAnkles(false) must be preserved across setSkeleton() (no ankle capture)");

    // With captureAnkles=true, dormant mkSkeleton runs before GroundIkState exists; first activation must capture
    // bones.tr and match an eager FootIk bit-for-bit (both plant and post-IK bone transforms).
    Pose pLazy, pEager;
    pLazy.setSkeleton(&humA);
    pEager.setSkeleton(&humA);
    (void)pEager.ensureFootIk();
    pLazy.setObjectMatrix(tiltedObj, true);
    pEager.setObjectMatrix(tiltedObj, true);
    require(!pLazy.hasGroundIkAllocated() && pEager.hasGroundIkAllocated(),
            "lazy Pose must remain unallocated through dormant mkSkeleton");

    FootIk::Input fIn{};
    fIn.enable = true; fIn.floorY = 0.f; fIn.dt = 100;
    fIn.ground[0] = {true, -6.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    fIn.ground[1] = {true,  4.f, {0.f, 1.f, 0.f}, false, 0.f, -1.f};
    require(pLazy.updateFootIk(fIn) == pEager.updateFootIk(fIn),
            "first updateFootIk return value must match eager FootIk");

    FootIk::Probe prLazy{}, prEager{};
    pLazy.probeFootIk(prLazy, fIn);
    pEager.probeFootIk(prEager, fIn);
    require(prLazy.leg[0].plant != prLazy.leg[1].plant &&
            prLazy.leg[0].plant == prEager.leg[0].plant &&
            prLazy.leg[1].plant == prEager.leg[1].plant,
            "first-use lazy FootIk must capture pre-IK bones.tr matching eager FootIk");
    for(size_t b = 0; b < pLazy.boneCount(); ++b)
      require(matricesExact(pLazy.bone(b), pEager.bone(b)),
              "first-use lazy FootIk bone transforms must match eager FootIk bit-for-bit");
  }
  }

void runLazyProceduralIkBenchmarks() {
  ProbingGuard pgBench(false);
  using Clock = std::chrono::steady_clock;
  const Skeleton humA = makeHumanoidRigSkeleton("POSE_BENCH_HUM_A.MDS");
  const Skeleton humB = makeHumanoidRigSkeleton("POSE_BENCH_HUM_B.MDS");
  // Prime rig caches on both skeletons.
  (void)FootIk::isValidFor(&humA); (void)Lean::isValidFor(&humA);
  (void)Gaze::isValidFor(&humA);   (void)Flinch::isValidFor(&humA); (void)Reach::isValidFor(&humA);
  (void)FootIk::isValidFor(&humB); (void)Lean::isValidFor(&humB);
  (void)Gaze::isValidFor(&humB);   (void)Flinch::isValidFor(&humB); (void)Reach::isValidFor(&humB);

  struct Eager5IkBaseline final {
    Pose   pose;
    FootIk ik;
    Gaze   gaze;
    Lean   lean;
    Flinch flinch;
    Reach  reach;
    };

  constexpr size_t N = 512;
  constexpr size_t Rounds = 40;

  std::vector<Eager5IkBaseline> eager(N);
  std::vector<Pose>             lazy(N);
  for(size_t i = 0; i < N; ++i) {
    eager[i].pose.setSkeleton(&humA);
    eager[i].ik.setSkeleton(&humA);
    eager[i].gaze.setSkeleton(&humA);
    eager[i].lean.setSkeleton(&humA);
    eager[i].flinch.setSkeleton(&humA);
    eager[i].reach.setSkeleton(&humA);
    lazy[i].setSkeleton(&humA);
    }

  volatile uint64_t sink = 0;
  auto printStats = [](const char* label, size_t count, size_t rounds,
                       std::vector<double>& beforeUs, std::vector<double>& afterUs) {
    std::sort(beforeUs.begin(), beforeUs.end());
    std::sort(afterUs.begin(), afterUs.end());
    const double bMed = beforeUs[beforeUs.size() / 2];
    const double bP95 = beforeUs[size_t(0.95 * double(beforeUs.size() - 1))];
    const double aMed = afterUs[afterUs.size() / 2];
    const double aP95 = afterUs[size_t(0.95 * double(afterUs.size() - 1))];
    std::printf("BENCH %s N=%zu rounds=%zu before_median_us=%.3f before_p95_us=%.3f "
                "after_median_us=%.3f after_p95_us=%.3f\n",
                label, count, rounds, bMed, bP95, aMed, aP95);
    };

  // 1) Paired A/B/B/A warm cross-skeleton setSkeleton batch (N = 512)
  {
    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(Rounds);
    afterUs.reserve(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      const Skeleton* sk = ((r & 1u) == 0u) ? &humB : &humA;
      auto runBefore = [&]() {
        const auto t0 = Clock::now();
        uint64_t acc = 0;
        for(size_t i = 0; i < N; ++i) {
          eager[i].pose.setSkeleton(sk);
          eager[i].ik.setSkeleton(sk);
          eager[i].gaze.setSkeleton(sk);
          eager[i].lean.setSkeleton(sk);
          eager[i].flinch.setSkeleton(sk);
          eager[i].reach.setSkeleton(sk);
          acc += eager[i].pose.revision();
          }
        const auto t1 = Clock::now();
        sink = acc;
        beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        uint64_t acc = 0;
        for(size_t i = 0; i < N; ++i) {
          lazy[i].setSkeleton(sk);
          acc += lazy[i].revision();
          }
        const auto t1 = Clock::now();
        sink = acc;
        afterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }
    printStats("pose_dormant_setSkeleton_512", N, Rounds, beforeUs, afterUs);
  }

  // 2) Paired A/B/B/A dormant mkSkeleton batch (N = 512): eager FootIk::apply + 4 post-pass checks vs lazy Pose.
  {
    std::vector<double> beforeUs, afterUs;
    beforeUs.reserve(Rounds);
    afterUs.reserve(Rounds);
    for(size_t r = 0; r < Rounds; ++r) {
      const auto obj = makeTransform(float(r) * 10.f, 0.f, -50.f, float(r % 360));
      auto runBefore = [&]() {
        const auto t0 = Clock::now();
        uint64_t acc = 0;
        for(size_t i = 0; i < N; ++i) {
          eager[i].pose.setObjectMatrix(obj, true);
          auto* tr = const_cast<Tempest::Matrix4x4*>(eager[i].pose.transform());
          const size_t nb = eager[i].pose.boneCount();
          if(eager[i].lean.hasOffset())
            eager[i].lean.apply(tr, nb, Tempest::Vec3(obj.at(3, 0), obj.at(3, 1), obj.at(3, 2)));
          if(eager[i].ik.isValid())
            eager[i].ik.apply(tr, nb, obj.at(3, 1), Tempest::Vec3(), nullptr);
          if(!eager[i].gaze.isIdle())
            eager[i].gaze.apply(tr, nb);
          if(eager[i].flinch.isActive())
            eager[i].flinch.apply(tr, nb);
          if(eager[i].reach.needsApply())
            eager[i].reach.apply(tr, nb);
          acc += eager[i].pose.revision();
          }
        const auto t1 = Clock::now();
        sink = acc;
        beforeUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      auto runAfter = [&]() {
        const auto t0 = Clock::now();
        uint64_t acc = 0;
        for(size_t i = 0; i < N; ++i) {
          lazy[i].setObjectMatrix(obj, true);
          acc += lazy[i].revision();
          }
        const auto t1 = Clock::now();
        sink = acc;
        afterUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        };
      if((r & 1u) == 0u) {
        runBefore();
        runAfter();
        } else {
        runAfter();
        runBefore();
        }
      }
    printStats("pose_dormant_mkSkeleton_512", N, Rounds, beforeUs, afterUs);
  }
  (void)sink;
  const size_t eagerPoseBytes = sizeof(Eager5IkBaseline) - 2 * sizeof(void*);
  std::printf("Pose lazy IK footprint: sizeof(Pose)=%zu B | eager_inline_5ik=%zu B | saved=%zu B\n",
              sizeof(Pose), eagerPoseBytes, eagerPoseBytes - sizeof(Pose));
  std::fflush(stdout);
  }

} // namespace

int main() {
  testColdPose();
  testFootprintAndSlabSizing();
  testCopyMoveSemantics();
  testLazyRagdollAndZeroLeak();
  testSaveLoadRoundTrip();
  testLazyProceduralIkContract();
  runLazyProceduralIkBenchmarks();
  std::printf("Pose contract: all checks passed\n");
  return 0;
  }
