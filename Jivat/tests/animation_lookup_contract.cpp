#include "asset/modeltypes.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/bowdraw.h"
#include "graphics/mesh/clipcache.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "utils/ascii.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <limits>
#include <new>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(sizeof(Animation) <= 240, "sizeof(Animation) must stay <= 240 B");
static_assert(sizeof(AnimationSolver) <= 104, "sizeof(AnimationSolver) must stay <= 104 B");

struct AnimationLookupContract final {
  static auto cache(size_t bytes, ClipCache::Reader read) {
    return std::shared_ptr<ClipCache>(new ClipCache({}, bytes, std::move(read)));
    }

  static_assert(sizeof(Animation::HashSlot) == 8, "HashSlot must be 8 B");
  static_assert(std::is_trivially_copyable_v<Animation::HashSlot>,
                "HashSlot must be trivially copyable");

  static constexpr uint32_t emptyIndex() noexcept { return Animation::EmptyIndex; }
  static constexpr size_t maxHashProbe() noexcept { return Animation::MaxHashProbe; }
  static constexpr size_t maxIndexedSequences() noexcept { return Animation::MaxIndexedSequences; }
  static size_t hashTableCapacity(size_t count) noexcept { return Animation::hashTableCapacity(count); }
  static size_t hashSlotBytes() noexcept { return sizeof(Animation::HashSlot); }
  static size_t aliasEntryBytes() noexcept { return sizeof(Animation::AliasEntry); }

  static uint64_t hashSeed(const Animation& a) noexcept { return a.hashSeed; }
  static size_t seqIndexSize(const Animation& a) noexcept { return a.seqIndex.size(); }
  static size_t seqIndexCapacity(const Animation& a) noexcept { return a.seqIndex.capacity(); }
  static size_t askIndexSize(const Animation& a) noexcept { return a.askIndex.size(); }
  static size_t askIndexCapacity(const Animation& a) noexcept { return a.askIndex.capacity(); }
  static const std::vector<uint32_t>& askSorted(const Animation& a) noexcept { return a.askSorted; }
  static void buildHashIndices(Animation& a, uint64_t seed, size_t maxProbe) {
    a.buildHashIndices(seed, maxProbe);
    }
  static size_t aliasTargetsSize(const Animation& a) noexcept { return a.aliasTargets.size(); }
  static size_t aliasTargetsCapacity(const Animation& a) noexcept { return a.aliasTargets.capacity(); }
  static size_t refCapacity(const Animation& a) noexcept { return a.ref.capacity(); }
  static size_t meshCapacity(const Animation& a) noexcept { return a.mesh.capacity(); }

  static const std::vector<Animation::Sequence>& sequences(const Animation& a) noexcept {
    return a.sequences;
    }
  static const std::vector<Animation::AliasEntry>& aliasTargets(const Animation& a) noexcept {
    return a.aliasTargets;
    }
  static const Animation::Sequence* solveFrmWs(const AnimationSolver& s, std::string_view fmt,
                                               WeaponState st) {
    return s.solveFrm(fmt, st);
    }
  static const Animation::Sequence* solveMag(const AnimationSolver& s, std::string_view fmt,
                                             std::string_view spell) {
    return s.solveMag(fmt, spell);
    }
  };

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_ANIM_LOOKUP_HAS_ASAN 1
#  endif
#endif
#if !defined(GOTHIC_ANIM_LOOKUP_HAS_ASAN) && defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_ANIM_LOOKUP_HAS_ASAN 1
#endif
#if !defined(GOTHIC_ANIM_LOOKUP_HAS_ASAN)
#  define GOTHIC_ANIM_LOOKUP_HAS_ASAN 0
#endif

namespace {

constexpr bool kCanCountAllocs = (GOTHIC_ANIM_LOOKUP_HAS_ASAN == 0);

#if !GOTHIC_ANIM_LOOKUP_HAS_ASAN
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

#if !GOTHIC_ANIM_LOOKUP_HAS_ASAN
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

void require(bool cond, const char* msg) {
  if(cond)
    return;
  std::fprintf(stderr, "FAIL: [animation-lookup-contract] %s\n", msg);
  std::exit(EXIT_FAILURE);
  }

void testClipCache() {
  using namespace std::chrono_literals;
  constexpr auto bytes=sizeof(asset::AnimationSample);
  ClipCache::Clip current;
  current.name="current";
  current.frameCount=1;
  current.nodeIndex={0};
  current.bytes=bytes;
  auto next=current, broken=current, oversized=current;
  next.name="next";
  broken.name="broken";
  oversized.bytes=2*bytes;
  oversized.frameCount=2;
  std::promise<void> started[2],release[2];
  unsigned reads=0;
  auto owner=AnimationLookupContract::cache(bytes,[&](const ClipCache::Clip& clip) {
    if(++reads<=2) {
      started[reads-1].set_value();
      if(release[reads-1].get_future().wait_for(5s)!=std::future_status::ready)
        throw std::runtime_error("blocked on the reader");
      }
    if(&clip==&broken) throw std::runtime_error("invalid pose block");
    ClipCache::Samples data(1);
    data.front().position.x=float(reads);
    return data;
    });
  auto& cache=*owner;
  cache.probeLibraryBytes(0);
  const auto emptyBytes=cache.stats().animationBytes;
  auto drain=[&] {
    const auto deadline=std::chrono::steady_clock::now()+5s;
    while(cache.stats().pending!=0) {
      require(std::chrono::steady_clock::now()<deadline,"pose request did not complete");
      std::this_thread::sleep_for(1ms);
      }
    };

  ClipCache::Clip empty;
  require(cache.acquire(empty)->empty() && cache.stats().reads==0,"empty track requested poses");
  require(!cache.acquire(current),"cold request waited for the reader");
  require(started[0].get_future().wait_for(5s)==std::future_status::ready,"pose reader did not start");
  std::thread consumer([&] { require(!cache.acquire(current),"pending pose visible to another thread"); });
  consumer.join();
  require(cache.stats().pending==1 && cache.stats().reads==1,"duplicate read of a cold pose");
  require(!cache.acquire(next),"queued transition published before reading");
  cache.reset();
  cache.probeLibraryBytes(2048);
  require(!cache.acquire(current),"cache retained a cancelled pose");
  const auto queued=cache.stats().animationBytes;
  release[0].set_value();
  require(started[1].get_future().wait_for(5s)==std::future_status::ready,"replacement reader did not start");
  require(cache.stats().peakAnimationBytes==queued && cache.stats().peakBytes==0,
          "cancelled decode charged the replacement library");
  release[1].set_value();
  drain();
  require(cache.stats().peakAnimationBytes==queued+bytes,"published sample missing from owner peak");
  cache.probeLibraryBytes(0);
  auto first=cache.acquire(current), second=cache.acquire(current);
  require(first && first==second && first->front().position.x==2.f,"stale pose or duplicate storage");
  require(cache.stats().cancellations==2 && cache.stats().reads==2,"reset left obsolete requests");
  first.reset();
  require(!cache.acquire(next),"cold transition unexpectedly available");
  drain();
  require(cache.budgetBlocked(next) && !cache.failed(next) && cache.stats().budgetMisses==1 && cache.stats().reads==2,
          "pinned block was evicted or overcommitted");
  second.reset();
  cache.acquire(next);
  drain();
  auto lease=cache.acquire(next);
  require(lease && !cache.budgetBlocked(next) && lease->front().position.x==3.f && cache.stats().evictions==1,"budget retry failed");
  cache.probeLibraryBytes(4096);
  const auto full=cache.stats();
  require(full.animationBytes>emptyBytes+4096+bytes && full.peakAnimationBytes==full.animationBytes,
          "owner peak missed simultaneous library, sample and cache storage");
  cache.reset();
  cache.probeLibraryBytes(0);
  require(cache.stats().animationBytes==emptyBytes+bytes,"reset dropped pinned memory or retained metadata");
  require(cache.stats().residentBytes==bytes && lease->front().position.x==3.f,"reset invalidated a lease");
  lease.reset();
  require(cache.stats().residentBytes==0 && cache.stats().peakBytes==bytes,"incorrect pose accounting");
  require(cache.stats().animationBytes==emptyBytes && cache.stats().peakAnimationBytes==full.animationBytes,
          "releasing a lease changed the owner peak or retained samples");
  require(!cache.acquire(oversized) && cache.failed(oversized),"oversized block was queued");
  cache.acquire(broken);
  drain();
  require(cache.failed(broken) && !cache.acquire(broken) && cache.stats().pending==0,
          "corrupt block silently retried");
  cache.acquire(current);
  drain();
  const auto stats=cache.stats();
  require(cache.acquire(current) && stats.failures==1 && stats.reads==5 && stats.decodes==4 &&
          stats.bytesRead==4*bytes,"reader failed to recover after a bad block");
  }

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  // A fence alone lets MSVC discard a pure lookup whose result is unused.
  [[maybe_unused]] T volatile sink=value;
  std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
  }

asset::Mat4 identityAssetMat4() {
  Tempest::Matrix4x4 m;
  m.identity();
  asset::Mat4 out;
  for(unsigned c = 0; c < 4; ++c) {
    out[c].x = m.at(int(c), 0);
    out[c].y = m.at(int(c), 1);
    out[c].z = m.at(int(c), 2);
    out[c].w = m.at(int(c), 3);
    }
  return out;
  }

asset::ModelHierarchy makeSimpleHierarchy() {
  asset::ModelHierarchy h;
  auto add = [&](const char* name, int16_t parent) {
    asset::ModelHierarchyNode n;
    n.name         = name;
    n.parent_index = parent;
    n.transform    = identityAssetMat4();
    h.nodes.push_back(std::move(n));
    };
  add("BIP01", -1);
  add("BIP01 PELVIS", 0);
  add("BIP01 SPINE", 1);
  add("BIP01 SPINE2", 2);
  add("BIP01 HEAD", 3);
  add("BIP01 L UPPERARM", 3);
  add("BIP01 R UPPERARM", 3);
  add("BIP01 L FOOT", 1);
  return h;
  }

struct SyntheticFixture final {
  asset::ModelScript                script;
  std::vector<asset::ModelAnimation> preloaded;
  };

void appendAnim(SyntheticFixture& fx, std::string name, std::string next = {},
                asset::AnimationFlags flags = asset::AnimationFlags::NONE,
                uint32_t frames = 10, uint32_t layer = 1) {
  asset::MdsAnimation hdr{};
  hdr.name        = name;
  hdr.layer       = layer;
  hdr.next        = next;
  hdr.blend_in    = 0.1f;
  hdr.blend_out   = 0.1f;
  hdr.flags       = flags;
  hdr.direction   = asset::AnimationDirection::FORWARD;
  hdr.first_frame = 0;
  hdr.last_frame  = int32_t(frames > 0 ? frames - 1 : 0);
  hdr.fps         = 25.f;
  hdr.speed       = 0.f;

  asset::ModelAnimation ani{};
  ani.name        = std::move(name);
  ani.next        = std::move(next);
  ani.layer       = layer;
  ani.frame_count = frames;
  ani.node_count  = 1;
  ani.fps         = 25.f;
  ani.node_indices = {0};
  ani.samples.resize(frames);
  for(uint32_t i = 0; i < frames; ++i)
    ani.samples[i] = asset::AnimationSample{asset::Vec3{0.f, 0.f, 0.f}, asset::Quat{1.f, 0.f, 0.f, 0.f}};

  fx.script.animations.push_back(std::move(hdr));
  fx.preloaded.push_back(std::move(ani));
  }

void appendComb(SyntheticFixture& fx, std::string name, std::string model, int32_t lastFrame,
                std::string next = {}, asset::AnimationFlags flags = asset::AnimationFlags::NONE) {
  asset::MdsAnimationCombine c{};
  c.name       = std::move(name);
  c.layer      = 1;
  c.next       = std::move(next);
  c.blend_in   = 0.1f;
  c.blend_out  = 0.1f;
  c.flags      = flags;
  c.model      = std::move(model);
  c.last_frame = lastFrame;
  fx.script.combinations.push_back(std::move(c));
  }

void appendAlias(SyntheticFixture& fx, std::string name, std::string alias,
                 std::string next = {}, asset::AnimationFlags flags = asset::AnimationFlags::NONE) {
  asset::MdsAnimationAlias a{};
  a.name      = std::move(name);
  a.layer     = 1;
  a.next      = std::move(next);
  a.blend_in  = 0.1f;
  a.blend_out = 0.1f;
  a.flags     = flags;
  a.alias     = std::move(alias);
  a.direction = asset::AnimationDirection::FORWARD;
  fx.script.aliases.push_back(std::move(a));
  }

SyntheticFixture buildHumansLikeFixture() {
  SyntheticFixture fx;
  fx.script.skeleton.name = "HUM_BODY_NAKED0";
  fx.script.meshes        = {"HUM_BODY_NAKED0.ASC"};

  // Core locomotion & idle across weapon states
  appendAnim(fx, "S_RUN", "S_RUN", asset::AnimationFlags::MOVE | asset::AnimationFlags::IDLE);
  appendAnim(fx, "S_RUNL", "S_RUNL", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_WALK", "S_WALK", asset::AnimationFlags::MOVE | asset::AnimationFlags::IDLE);
  appendAnim(fx, "S_WALKL", "S_WALKL", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_WALKWL", "S_WALKWL", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_SNEAK", "S_SNEAK", asset::AnimationFlags::MOVE | asset::AnimationFlags::IDLE);
  appendAnim(fx, "S_SNEAKL", "S_SNEAKL", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_SWIM", "S_SWIM", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_SWIMF", "S_SWIMF", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_SWIMB", "S_SWIMB", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_DIVE", "S_DIVE", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_DIVEF", "S_DIVEF", asset::AnimationFlags::MOVE);
  appendAnim(fx, "S_JUMP", "");
  appendAnim(fx, "S_JUMPUPLOW", "");
  appendAnim(fx, "S_JUMPUPMID", "");
  appendAnim(fx, "S_JUMPUP", "");
  appendAnim(fx, "T_JUMPUP_2_HANG", "");
  appendAnim(fx, "T_HANG_2_STAND", "");
  appendAnim(fx, "S_FALLDN", "S_FALLDN");
  appendAnim(fx, "S_FALL", "S_FALL");
  appendAnim(fx, "S_FALLB", "S_FALLB");
  appendAnim(fx, "S_FALLEN", "");
  appendAnim(fx, "S_FALLENB", "");
  appendAnim(fx, "S_SLIDE", "S_SLIDE");
  appendAnim(fx, "S_SLIDEB", "S_SLIDEB");
  appendAnim(fx, "T_STUMBLE", "");
  appendAnim(fx, "T_STUMBLEB", "");
  appendAnim(fx, "S_DROWNED", "S_DROWNED");
  appendAnim(fx, "T_DEAD", "S_DEAD");
  appendAnim(fx, "T_DEADB", "S_DEADB");
  appendAnim(fx, "S_DEAD", "S_DEAD");
  appendAnim(fx, "S_DEADB", "S_DEADB");
  appendAnim(fx, "T_WOUNDED_2_DEAD", "S_DEAD");
  appendAnim(fx, "T_WOUNDEDB_2_DEADB", "S_DEADB");
  appendAnim(fx, "T_STAND_2_WOUNDED", "S_WOUNDED");
  appendAnim(fx, "T_STAND_2_WOUNDEDB", "S_WOUNDEDB");
  appendAnim(fx, "S_WOUNDED", "S_WOUNDED");
  appendAnim(fx, "S_WOUNDEDB", "S_WOUNDEDB");
  appendAnim(fx, "S_IGET", "");
  appendAnim(fx, "S_IDROP", "");
  appendAnim(fx, "T_POINT", "");
  appendAnim(fx, "T_CASTFAIL", "");
  appendAnim(fx, "T_SURPRISE_CCW", "");
  appendAnim(fx, "T_SURPRISE_CW", "");
  appendAnim(fx, "T_DIVETURNL", "");
  appendAnim(fx, "T_DIVETURNR", "");
  appendAnim(fx, "T_SWIMTURNL", "");
  appendAnim(fx, "T_SWIMTURNR", "");
  appendAnim(fx, "T_SNEAKTURNL", "");
  appendAnim(fx, "T_SNEAKTURNR", "");
  appendAnim(fx, "T_RUNTURNL", "");
  appendAnim(fx, "T_RUNTURNR", "");
  appendAnim(fx, "T_WALKTURNL", "");
  appendAnim(fx, "T_WALKTURNR", "");
  appendAnim(fx, "T_WALKWTURNL", "");
  appendAnim(fx, "T_WALKWTURNR", "");
  appendAnim(fx, "T_RUNSTRAFEL", "");
  appendAnim(fx, "T_RUNSTRAFER", "");
  appendAnim(fx, "T_SNEAKSTRAFEL", "");
  appendAnim(fx, "T_SNEAKSTRAFER", "");
  appendAnim(fx, "T_WALKWSTRAFEL", "");
  appendAnim(fx, "T_WALKWSTRAFER", "");
  appendAnim(fx, "T_JUMPB", "");
  appendAnim(fx, "S_WALKBL", "S_WALKBL");
  appendAnim(fx, "S_SNEAKBL", "S_SNEAKBL");

  static constexpr const char* kWeapons[] = {"FIST", "1H", "2H", "BOW", "CBOW", "MAG"};
  for(const char* w : kWeapons) {
    const std::string ws(w);
    appendAnim(fx, "S_" + ws, "S_" + ws, asset::AnimationFlags::IDLE);
    appendAnim(fx, "S_" + ws + "RUN", "S_" + ws + "RUN", asset::AnimationFlags::MOVE);
    appendAnim(fx, "S_" + ws + "RUNL", "S_" + ws + "RUNL", asset::AnimationFlags::MOVE);
    appendAnim(fx, "S_" + ws + "WALK", "S_" + ws + "WALK", asset::AnimationFlags::MOVE);
    appendAnim(fx, "S_" + ws + "WALKL", "S_" + ws + "WALKL", asset::AnimationFlags::MOVE);
    appendAnim(fx, "S_" + ws + "WALKWL", "S_" + ws + "WALKWL", asset::AnimationFlags::MOVE);
    appendAnim(fx, "S_" + ws + "SNEAK", "S_" + ws + "SNEAK", asset::AnimationFlags::MOVE);
    appendAnim(fx, "S_" + ws + "SNEAKL", "S_" + ws + "SNEAKL", asset::AnimationFlags::MOVE);
    appendAnim(fx, "S_" + ws + "SNEAKBL", "S_" + ws + "SNEAKBL", asset::AnimationFlags::MOVE);
    appendAnim(fx, "T_" + ws + "RUNTURNL", "");
    appendAnim(fx, "T_" + ws + "RUNTURNR", "");
    appendAnim(fx, "T_" + ws + "WALKTURNL", "");
    appendAnim(fx, "T_" + ws + "WALKTURNR", "");
    appendAnim(fx, "T_" + ws + "WALKWTURNL", "");
    appendAnim(fx, "T_" + ws + "WALKWTURNR", "");
    appendAnim(fx, "T_" + ws + "RUNSTRAFEL", "");
    appendAnim(fx, "T_" + ws + "RUNSTRAFER", "");
    appendAnim(fx, "T_" + ws + "SNEAKSTRAFEL", "");
    appendAnim(fx, "T_" + ws + "SNEAKSTRAFER", "");
    appendAnim(fx, "T_" + ws + "WALKWSTRAFEL", "");
    appendAnim(fx, "T_" + ws + "WALKWSTRAFER", "");
    appendAnim(fx, "T_" + ws + "JUMPB", "");
    appendAnim(fx, "T_MOVE_2_" + ws + "MOVE", "S_" + ws + "RUN");
    appendAnim(fx, "T_" + ws + "_2_" + ws + "RUN", "S_" + ws + "RUN");
    appendAnim(fx, "T_" + ws + "MOVE_2_MOVE", "S_RUN");
    appendAnim(fx, "T_" + ws + "RUN_2_" + ws, "S_" + ws);
    }

  // Combat & archery sequences
  appendAnim(fx, "S_FISTATTACK", "");
  appendAnim(fx, "T_FISTATTACKMOVE", "");
  appendAnim(fx, "T_FISTPARADE_0", "");
  appendAnim(fx, "T_FISTPARADEJUMPB", "");
  appendAnim(fx, "S_1HATTACK", "");
  appendAnim(fx, "T_1HATTACKMOVE", "");
  appendAnim(fx, "T_1HATTACKL", "");
  appendAnim(fx, "T_1HATTACKR", "");
  appendAnim(fx, "T_1HPARADE_0", "");
  appendAnim(fx, "T_1HPARADE_0_A2", "");
  appendAnim(fx, "T_1HPARADE_0_A3", "");
  appendAnim(fx, "T_1HSFINISH", "");
  appendAnim(fx, "S_2HATTACK", "");
  appendAnim(fx, "T_2HATTACKMOVE", "");
  appendAnim(fx, "T_2HATTACKL", "");
  appendAnim(fx, "T_2HATTACKR", "");
  appendAnim(fx, "T_2HPARADE_0", "");
  appendAnim(fx, "T_2HSFINISH", "");
  appendAnim(fx, "S_BOWAIM", "S_BOWAIM");
  appendAnim(fx, "S_BOWSHOOT", "T_BOWRELOAD");
  appendAnim(fx, "T_BOWRELOAD", "S_BOWAIM");
  appendAnim(fx, "T_BOWRELOADQ", "S_BOWAIM");
  appendAnim(fx, "S_CBOWAIM", "S_CBOWAIM");
  appendAnim(fx, "S_CBOWSHOOT", "T_CBOWRELOAD");
  appendAnim(fx, "T_CBOWRELOAD", "S_CBOWAIM");

  // Next chains
  appendAnim(fx, "T_STAND_2_1H", "S_1H");
  appendAnim(fx, "T_1H_2_1HRUN", "S_1HRUN");

  // Magic spells (short, >=24-char non-SSO, and truncated >=128-char)
  appendAnim(fx, "T_MAGRUN_2_FBTSHOOT", "S_FBTSHOOT");
  appendAnim(fx, "S_FBTSHOOT", "T_MAGRUN_2_FBTCAST");
  appendAnim(fx, "T_MAGRUN_2_FBTCAST", "");
  appendAnim(fx, "T_CAST", "");
  appendAnim(fx, "T_MAGRUN_2_FIREBOLT_EXTENDED_SPELL_NAMESHOOT", "S_FIREBOLT_EXTENDED_SPELL_NAMESHOOT");
  appendAnim(fx, "S_FIREBOLT_EXTENDED_SPELL_NAMESHOOT", "");
  // Exact 127-char sequence for solveFrm truncation test (>128-char formatted output)
  std::string longFmtTarget = "T_1H_";
  while(longFmtTarget.size() < 127)
    longFmtTarget.push_back(char('A' + (longFmtTarget.size() % 26)));
  appendAnim(fx, longFmtTarget, "");

  // Exact 127-char truncated sequence for solveMag (>128-char formatted output)
  const std::string magLongSpell =
    "FIREBOLT_EXTENDED_SPELL_NAME_WITH_VERY_LONG_SUFFIX_TO_REACH_ONE_HUNDRED_AND_TWENTY_SEVEN_CHARS_EXACTLY_0123456789ABCDEFGH";
  appendAnim(fx, ("T_MAGRUN_2_" + magLongSpell).substr(0, 127), "");

  // Non-%s format test target (literal '%' produced by "S_%%_%s")
  appendAnim(fx, "S_%_1H", "");
  appendAnim(fx, "S_%_RUN", "");

  // Duplicate name and duplicate askName edge cases
  appendAnim(fx, "S_DUP_NAME", "S_RUN");
  appendAnim(fx, "S_DUP_NAME", "S_WALK");

  // Combinations
  for(int c = 0; c < 12; ++c) {
    const std::string base = "T_COMB_SRC_" + std::to_string(c) + "_";
    for(int k = 1; k <= 5; ++k)
      appendAnim(fx, base + std::to_string(k), "");
    appendComb(fx, "C_SYNTH_COMB_" + std::to_string(c), base, 5, "");
    }
  // Duplicate askName with distinct names
  appendComb(fx, "C_DUP_ASK_Z", "T_COMB_SRC_1_", 5, "");
  appendComb(fx, "C_DUP_ASK_A", "T_COMB_SRC_1_", 5, "");

  // Long (>64-char) sequence name
  appendAnim(fx, "T_HUMANS_SUPER_LONG_SEQUENCE_NAME_OVER_SIXTY_FOUR_CHARACTERS_0001", "");

  // Synthetic filler sequences to reach 640+ total sequences
  int idx = 0;
  while(fx.script.animations.size() + fx.script.combinations.size() < 565) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "T_Synth_Fill_%03d", idx++);
    appendAnim(fx, buf, (idx % 3 == 0) ? "S_RUN" : "");
    }

  // Aliases: short SSO, duplicate alias (last wins), >=24-char non-SSO, 256-char exact, >256-char
  appendAlias(fx, "T_ALIAS_SHORT", "S_RUN");
  appendAlias(fx, "S_ALIAS_1", "S_1H");
  appendAlias(fx, "T_ALIAS_DUP", "S_RUN");
  appendAlias(fx, "T_ALIAS_DUP", "S_WALK");
  appendAlias(fx, "T_ALIAS_NONSSO_TARGET_LONG_NAME_24PLUS", "T_1HRUN_2_1H");
  for(int a = 0; a < 72; ++a) {
    char aliasBuf[64];
    std::snprintf(aliasBuf, sizeof(aliasBuf), "T_HUMANS_LONG_ALIAS_BENCH_%03d", a);
    appendAlias(fx, aliasBuf, (a % 2 == 0) ? "S_1HRUN" : "S_2HRUN");
    }
  appendAlias(fx, std::string(256, 'K'), "S_1H");
  appendAlias(fx, std::string(300, 'Z'), "S_2H");
  appendAlias(fx, "T_ALIAS_BROKEN_TARGET", "NO_SUCH_ASC_ANIMATION");

  return fx;
  }

// ============================================================================
// Exact Pre-Change Baseline Oracles
// ============================================================================

std::unordered_map<std::string, std::string> buildBaselineAliasMap(const asset::ModelScript& script) {
  std::vector<std::pair<std::string, std::string>> seqNames;
  seqNames.reserve(script.animations.size() + script.combinations.size() + script.aliases.size());
  for(const auto& ani : script.animations)
    seqNames.emplace_back(ani.name, ani.name);
  for(const auto& co : script.combinations)
    seqNames.emplace_back(co.name, co.model);

  std::unordered_map<std::string, std::string> map;
  for(const auto& r : script.aliases) {
    bool found = false;
    std::string targetName;
    for(const auto& s : seqNames) {
      if(s.second == r.alias) {
        found = true;
        targetName = !s.first.empty() ? s.first : s.second;
        }
      }
    if(!found)
      continue;
    if(!targetName.empty()) {
      std::string upperAlias = r.name;
      for(char& c : upperAlias)
        c = GothicText::asciiUpper(c);
      std::string upperTarget = targetName;
      for(char& c : upperTarget)
        c = GothicText::asciiUpper(c);
      map[upperAlias] = std::move(upperTarget);
      }
    seqNames.emplace_back(r.name, std::string{});
    }
  return map;
  }

const Animation::Sequence* baselineLowerBound(const std::vector<Animation::Sequence>& seqs,
                                              std::string_view name) {
  if(name.empty())
    return nullptr;
  auto it = std::lower_bound(seqs.begin(), seqs.end(), name,
                             [](const Animation::Sequence& s, std::string_view n) {
                               return s.name < n;
                               });
  if(it != seqs.end() && it->name == name)
    return &(*it);
  return nullptr;
  }

const Animation::Sequence* baselineLinearScanAsk(const std::vector<Animation::Sequence>& seqs,
                                                 std::string_view name) {
  for(const auto& s : seqs) {
    if(s.askName == name)
      return &s;
    }
  return nullptr;
  }

std::string_view baselineAliasLookup(const std::unordered_map<std::string, std::string>& map,
                                     std::string_view aliasName) {
  if(aliasName.empty())
    return {};
  std::string upper(aliasName);
  for(char& c : upper)
    c = GothicText::asciiUpper(c);
  auto it = map.find(upper);
  if(it == map.end())
    return {};
  return it->second;
  }

const Animation::Sequence* baselineSnprintfSolveFrm(const AnimationSolver& solver,
                                                    std::string_view fview, WeaponState st) {
  static constexpr const char* weapon[] = {
    "", "FIST", "1H", "2H", "BOW", "CBOW", "MAG"
    };
  char format[256] = {};
  std::snprintf(format, sizeof(format), "%.*s",
                int(std::min<size_t>(fview.size(), sizeof(format) - 1)),
                fview.empty() ? "" : fview.data());
  const size_t wi = size_t(st);
  const char* w   = wi < std::size(weapon) ? weapon[wi] : "";
  char name[128]  = {};
  std::snprintf(name, sizeof(name), format, w, w);
  if(auto ret = solver.solveFrm(name))
    return ret;
  std::snprintf(name, sizeof(name), format, "", "");
  if(auto ret = solver.solveFrm(name))
    return ret;
  std::snprintf(name, sizeof(name), format, "FIST", "");
  return solver.solveFrm(name);
  }

const Animation::Sequence* baselineSnprintfSolveMag(const AnimationSolver& solver,
                                                    std::string_view fview, std::string_view spell) {
  char format[256] = {};
  std::snprintf(format, sizeof(format), "%.*s",
                int(std::min<size_t>(fview.size(), sizeof(format) - 1)),
                fview.empty() ? "" : fview.data());
  std::string s(spell);
  char name[128] = {};
  std::snprintf(name, sizeof(name), format, s.c_str());
  return solver.solveFrm(name);
  }

const Animation::Sequence* baselineLowerBoundSolveFrm(const std::vector<Animation::Sequence>& seqs,
                                                      std::string_view fview, WeaponState st) {
  static constexpr const char* weapon[] = {
    "", "FIST", "1H", "2H", "BOW", "CBOW", "MAG"
    };
  char format[256] = {};
  std::snprintf(format, sizeof(format), "%.*s",
                int(std::min<size_t>(fview.size(), sizeof(format) - 1)),
                fview.empty() ? "" : fview.data());
  const size_t wi = size_t(st);
  const char* w   = wi < std::size(weapon) ? weapon[wi] : "";
  char name[128]  = {};
  std::snprintf(name, sizeof(name), format, w, w);
  if(auto ret = baselineLowerBound(seqs, name))
    return ret;
  std::snprintf(name, sizeof(name), format, "", "");
  if(auto ret = baselineLowerBound(seqs, name))
    return ret;
  std::snprintf(name, sizeof(name), format, "FIST", "");
  return baselineLowerBound(seqs, name);
  }

const Animation::Sequence* baselineLowerBoundSolveMag(const std::vector<Animation::Sequence>& seqs,
                                                      std::string_view fview, std::string_view spell) {
  char format[256] = {};
  std::snprintf(format, sizeof(format), "%.*s",
                int(std::min<size_t>(fview.size(), sizeof(format) - 1)),
                fview.empty() ? "" : fview.data());
  std::string s(spell);
  char name[128] = {};
  std::snprintf(name, sizeof(name), format, s.c_str());
  return baselineLowerBound(seqs, name);
  }

// ============================================================================
// 1. Footprint, Traits & probeCpuBytes()
// ============================================================================

void testLayoutAndFootprint() {
  require(AnimationLookupContract::hashSlotBytes() == 8, "HashSlot size must be 8 B");

  // Empty Animation footprint
  {
    asset::ModelScript emptyScript;
    Animation emptyAnim(emptyScript, "EMPTY", true, {});
    require(AnimationLookupContract::sequences(emptyAnim).empty(), "empty Animation has 0 sequences");
    require(AnimationLookupContract::seqIndexSize(emptyAnim) == 0, "empty Animation has 0 seqIndex");
    require(AnimationLookupContract::askIndexSize(emptyAnim) == 0, "empty Animation has 0 askIndex");
    require(AnimationLookupContract::aliasTargetsSize(emptyAnim) == 0, "empty Animation has 0 aliasTargets");
    require(emptyAnim.probeCpuBytes() >= sizeof(Animation), "empty probeCpuBytes >= sizeof(Animation)");
  }

  // Populated Animation probeCpuBytes accounting
  SyntheticFixture fx = buildHumansLikeFixture();
  Animation anim(fx.script, "HUMANS", true, fx.preloaded);
  const auto& seqs = AnimationLookupContract::sequences(anim);
  require(seqs.size() >= 640, "synthetic HUMANS-like fixture must have >= 640 sequences");

  const size_t seqIdxCap   = AnimationLookupContract::seqIndexCapacity(anim);
  const size_t askIdxCap   = AnimationLookupContract::askIndexCapacity(anim);
  const size_t aliasCap    = AnimationLookupContract::aliasTargetsCapacity(anim);
  require(seqIdxCap >= seqs.size() * 2, "seqIndex load factor <= 0.5");
  require(askIdxCap >= seqs.size() * 2, "askIndex load factor <= 0.5");
  require((AnimationLookupContract::seqIndexSize(anim) & (AnimationLookupContract::seqIndexSize(anim) - 1)) == 0,
          "seqIndex size must be power of 2");
  require((AnimationLookupContract::askIndexSize(anim) & (AnimationLookupContract::askIndexSize(anim) - 1)) == 0,
          "askIndex size must be power of 2");
  require(AnimationLookupContract::refCapacity(anim) == 0 ||
          AnimationLookupContract::aliasTargetsSize(anim) > 0,
          "aliasTargets built");

  static const size_t ssoCap = std::string().capacity();
  size_t minExpectedBytes = sizeof(Animation) +
                            seqs.capacity() * sizeof(Animation::Sequence) +
                            seqIdxCap * AnimationLookupContract::hashSlotBytes() +
                            askIdxCap * AnimationLookupContract::hashSlotBytes() +
                            aliasCap * AnimationLookupContract::aliasEntryBytes() +
                            AnimationLookupContract::refCapacity(anim) * sizeof(asset::MdsAnimationAlias) +
                            AnimationLookupContract::meshCapacity(anim) * sizeof(std::string);
  for(const auto& ae : AnimationLookupContract::aliasTargets(anim)) {
    if(ae.alias.capacity() > ssoCap)
      minExpectedBytes += ae.alias.capacity() + 1;
    if(ae.target.capacity() > ssoCap)
      minExpectedBytes += ae.target.capacity() + 1;
    }
  const size_t probed = anim.probeCpuBytes();
  require(probed >= minExpectedBytes, "probeCpuBytes must include seqIndex, askIndex, and aliasTargets");
  std::printf("PASS: layout_and_footprint (sizeof(Animation)=%zu, sizeof(AnimationSolver)=%zu, seqs=%zu, probeCpuBytes=%zu)\n",
              sizeof(Animation), sizeof(AnimationSolver), seqs.size(), probed);
  }

// ============================================================================
// 2. Zero-Allocation Proofs (Scoped Global operator new)
// ============================================================================

void testZeroAllocInvariants() {
  SyntheticFixture fx = buildHumansLikeFixture();
  Animation anim(fx.script, "HUMANS", true, fx.preloaded);
  const auto hierarchy = makeSimpleHierarchy();
  Skeleton skel(hierarchy, &anim, "HUMANS");

  AnimationSolver solver;
  solver.setSkeleton(&skel);

  Pose pose;
  pose.setSkeleton(&skel);

  const Animation::Sequence* seqRun = anim.sequence("S_RUN");
  const Animation::Sequence* seqStand2_1H = anim.sequence("T_STAND_2_1H");
  require(seqRun != nullptr && seqStand2_1H != nullptr, "expected sequences present");

  uint64_t allocCount = 0;
  uint64_t allocBytes = 0;

  // 2a. Animation::sequence()
  {
    ScopedAllocCounter c(allocCount, allocBytes);
    doNotOptimize(anim.sequence(""));
    doNotOptimize(anim.sequence("S_RUN"));
    doNotOptimize(anim.sequence("C_SYNTH_COMB_0"));
    doNotOptimize(anim.sequence("T_ALIAS_SHORT"));
    doNotOptimize(anim.sequence("T_BOWRELOAD"));
    doNotOptimize(anim.sequence("T_1HRUN_2_1H"));
    doNotOptimize(anim.sequence("T_HUMANS_SUPER_LONG_SEQUENCE_NAME_OVER_SIXTY_FOUR_CHARACTERS_0001"));
    doNotOptimize(anim.sequence("T_NONEXISTENT_SUPER_LONG_ANIMATION_NAME_THAT_EXCEEDS_SSO_THRESHOLD_XYZ"));
  }
  if(kCanCountAllocs)
    require(allocCount == 0 && allocBytes == 0, "Animation::sequence() must perform 0 heap allocations");

  // 2b. Animation::sequenceAsc()
  {
    ScopedAllocCounter c(allocCount, allocBytes);
    doNotOptimize(anim.sequenceAsc(""));
    doNotOptimize(anim.sequenceAsc("S_RUN"));
    doNotOptimize(anim.sequenceAsc("T_COMB_SRC_0_"));
    doNotOptimize(anim.sequenceAsc("T_HUMANS_SUPER_LONG_SEQUENCE_NAME_OVER_SIXTY_FOUR_CHARACTERS_0001"));
    doNotOptimize(anim.sequenceAsc("NONEXISTENT_ASC_SUPER_LONG_NAME_OVER_SSO_THRESHOLD_ABCDEF"));
  }
  if(kCanCountAllocs)
    require(allocCount == 0 && allocBytes == 0, "Animation::sequenceAsc() must perform 0 heap allocations");

  // 2c. Animation::aliasTarget() (empty, SSO <=15, non-SSO 16..256, hit & miss)
  {
    const std::string exact256(256, 'k');
    const std::string miss256(256, 'm');
    ScopedAllocCounter c(allocCount, allocBytes);
    doNotOptimize(anim.aliasTarget(""));
    doNotOptimize(anim.aliasTarget("t_Alias_Short"));
    doNotOptimize(anim.aliasTarget("s_AlIaS_1"));
    doNotOptimize(anim.aliasTarget("t_Miss_Sso"));
    doNotOptimize(anim.aliasTarget("t_Humans_Long_Alias_Bench_017"));
    doNotOptimize(anim.aliasTarget("t_Alias_NonSso_Target_Long_Name_24Plus"));
    doNotOptimize(anim.aliasTarget("t_Miss_Non_Sso_Long_Alias_Query_That_Exceeds_TwentyFour_Chars"));
    doNotOptimize(anim.aliasTarget(exact256));
    doNotOptimize(anim.aliasTarget(miss256));
  }
  if(kCanCountAllocs)
    require(allocCount == 0 && allocBytes == 0, "Animation::aliasTarget() <=256 chars must perform 0 heap allocations");

  // 2d. AnimationSolver::solveFrm(fview, WeaponState) across all 7 WeaponStates
  {
    static constexpr WeaponState kStates[] = {
      WeaponState::NoWeapon, WeaponState::Fist, WeaponState::W1H,
      WeaponState::W2H,      WeaponState::Bow,  WeaponState::CBow, WeaponState::Mage
      };
    const std::string longFmt(300, 'X');
    ScopedAllocCounter c(allocCount, allocBytes);
    for(WeaponState st : kStates) {
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "S_%sRUN", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "S_%sRUNL", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "T_%sMOVE_2_MOVE", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "T_%sRUN_2_%s", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "T_MOVE_2_%sMOVE", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "S_JUMP", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "T_FIST_OR_FALLBACK_%s", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "S_%sATTACK", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, "S_%%_%s", st));
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, longFmt, st));
      }
  }
  if(kCanCountAllocs)
    require(allocCount == 0 && allocBytes == 0, "AnimationSolver::solveFrm() must perform 0 heap allocations");

  // 2e. AnimationSolver::solveMag(fview, spell)
  {
    const std::string longSpell150(150, 'Z');
    const std::string spellNonSso = "FIREBOLT_EXTENDED_SPELL_NAME";
    ScopedAllocCounter c(allocCount, allocBytes);
    doNotOptimize(AnimationLookupContract::solveMag(solver, "T_MAGRUN_2_%sSHOOT", "FBT"));
    doNotOptimize(AnimationLookupContract::solveMag(solver, "S_%sSHOOT", "FBT"));
    doNotOptimize(AnimationLookupContract::solveMag(solver, "T_MAGRUN_2_%sSHOOT", spellNonSso));
    doNotOptimize(AnimationLookupContract::solveMag(solver, "S_%sSHOOT", spellNonSso));
    doNotOptimize(AnimationLookupContract::solveMag(solver, "T_MAGRUN_2_%s", longSpell150));
    doNotOptimize(AnimationLookupContract::solveMag(solver, "S_%%_%s", "RUN"));
    doNotOptimize(AnimationLookupContract::solveMag(solver, "T_NONEXISTENT_%s", spellNonSso));
  }
  if(kCanCountAllocs)
    require(allocCount == 0 && allocBytes == 0, "AnimationSolver::solveMag() must perform 0 heap allocations");

  // 2f. AnimationSolver::solveAnim & solveNext
  {
    static constexpr WeaponState kStates[] = {
      WeaponState::NoWeapon, WeaponState::Fist, WeaponState::W1H,
      WeaponState::W2H,      WeaponState::Bow,  WeaponState::CBow, WeaponState::Mage
      };
    static constexpr WalkBit kWalks[] = {
      WalkBit::WM_Run, WalkBit::WM_Walk, WalkBit::WM_Sneak, WalkBit::WM_Water, WalkBit::WM_Swim, WalkBit::WM_Dive
      };
    static constexpr AnimationSolver::Anim kAnims[] = {
      AnimationSolver::Idle,    AnimationSolver::Move,     AnimationSolver::MoveBack,
      AnimationSolver::MoveL,   AnimationSolver::MoveR,    AnimationSolver::RotL,
      AnimationSolver::RotR,    AnimationSolver::WhirlL,   AnimationSolver::WhirlR,
      AnimationSolver::Jump,    AnimationSolver::Fall,     AnimationSolver::Attack,
      AnimationSolver::AimBow,  AnimationSolver::ReloadBow
      };
    ScopedAllocCounter c(allocCount, allocBytes);
    for(WeaponState st : kStates) {
      for(WalkBit wb : kWalks) {
        for(AnimationSolver::Anim a : kAnims)
          doNotOptimize(solver.solveAnim(a, st, wb, pose));
        }
      for(WeaponState cur : kStates) {
        doNotOptimize(solver.solveAnim(st, cur, false));
        doNotOptimize(solver.solveAnim(st, cur, true));
        }
      }
    doNotOptimize(solver.solveNext(*seqStand2_1H));
    doNotOptimize(solver.solveNext(*seqRun));
  }
  if(kCanCountAllocs)
    require(allocCount == 0 && allocBytes == 0, "AnimationSolver::solveAnim/solveNext must perform 0 heap allocations");

  std::printf("PASS: zero_alloc_invariants (kCanCountAllocs=%d)\n", kCanCountAllocs ? 1 : 0);
  }

// ============================================================================
// 3. 1-to-1 Parity Against Exact Pre-Change Baseline Oracles & Edge Cases
// ============================================================================

void testParityAndEdgeCases() {
  SyntheticFixture fx = buildHumansLikeFixture();
  const auto baselineAliases = buildBaselineAliasMap(fx.script);
  Animation anim(fx.script, "HUMANS", true, fx.preloaded);
  const auto hierarchy = makeSimpleHierarchy();
  Skeleton skel(hierarchy, &anim, "HUMANS");

  AnimationSolver solver;
  solver.setSkeleton(&skel);

  const auto& seqs = AnimationLookupContract::sequences(anim);

  // 3a. Exhaustive parity for sequence(), sequenceAsc(), aliasTarget() across every sequence & alias
  for(const auto& sq : seqs) {
    require(anim.sequence(sq.name) == baselineLowerBound(seqs, sq.name),
            "sequence() parity on sequence name");
    require(anim.sequenceAsc(sq.askName) == baselineLinearScanAsk(seqs, sq.askName),
            "sequenceAsc() parity on askName");
    }

  // Duplicate name, duplicate askName (empty), misses, embedded NULs
  {
    const std::string embeddedNulName("S_RUN\0EXTRA", 11);
    const std::string embeddedNulAlias("T_ALIAS_SHORT\0EXTRA", 19);
    const std::vector<std::string> queries = {
      "",
      "S_RUN",
      "S_DUP_NAME",
      "T_BOWRELOAD",
      "T_BOWRELOADQ",
      "T_1HRUN_2_1H",
      "T_COMB_SRC_0_",
      "C_SYNTH_COMB_0",
      "T_ALIAS_SHORT",
      "t_alias_short",
      "T_ALIAS_DUP",
      "t_Alias_Dup",
      "T_ALIAS_NONSSO_TARGET_LONG_NAME_24PLUS",
      "t_alias_nonsso_target_long_name_24plus",
      "T_HUMANS_LONG_ALIAS_BENCH_000",
      "t_humans_long_alias_bench_042",
      "T_ALIAS_BROKEN_TARGET",
      std::string(256, 'k'),
      std::string(300, 'z'),
      std::string(300, 'q'),
      "S_NONEXISTENT",
      embeddedNulName,
      embeddedNulAlias
      };
    for(const auto& q : queries) {
      require(anim.sequence(q) == baselineLowerBound(seqs, q), "sequence() edge query parity");
      require(anim.sequenceAsc(q) == baselineLinearScanAsk(seqs, q), "sequenceAsc() edge query parity");
      require(anim.aliasTarget(q) == baselineAliasLookup(baselineAliases, q), "aliasTarget() edge query parity");
      }
  }

  // Verify duplicate alias resolved to last-wins target ("S_WALK")
  require(anim.aliasTarget("T_ALIAS_DUP") == "S_WALK", "duplicate alias must keep last-wins semantics");
  require(anim.aliasTarget(std::string(300, 'z')) == "S_2H", ">256-char aliasTarget hit must work");
  require(anim.aliasTarget(std::string(300, 'q')).empty(), ">256-char aliasTarget miss must be empty");

  // Verify comb pointers resolved via sequenceAsc in setupIndex()
  const Animation::Sequence* combSeq = anim.sequence("C_SYNTH_COMB_0");
  require(combSeq != nullptr && combSeq->comb.size() == 5, "comb sequence must have 5 resolved slots");
  for(size_t i = 0; i < combSeq->comb.size(); ++i)
    require(combSeq->comb[i] == anim.sequenceAsc("T_COMB_SRC_0_" + std::to_string(i + 1)),
            "comb slot must match sequenceAsc");

  // Verify T_1HRUN_2_1H next clearing & nextPtr chains
  const Animation::Sequence* seq1HRunTo1H = anim.sequence("T_1HRUN_2_1H");
  require(seq1HRunTo1H != nullptr && seq1HRunTo1H->next.empty() && seq1HRunTo1H->nextPtr == nullptr,
          "T_1HRUN_2_1H must clear next and nextPtr");
  const Animation::Sequence* seqStand2_1H = anim.sequence("T_STAND_2_1H");
  require(seqStand2_1H != nullptr && seqStand2_1H->nextPtr == anim.sequence("S_1H"),
          "T_STAND_2_1H nextPtr must point to S_1H");

  // 3b. solveFrm parity across all 7 WeaponStates, 0/1/2 %s, misses, >=256 fview, >=128 truncation, non-%s, embedded NUL
  {
    static constexpr WeaponState kStates[] = {
      WeaponState::NoWeapon, WeaponState::Fist, WeaponState::W1H,
      WeaponState::W2H,      WeaponState::Bow,  WeaponState::CBow, WeaponState::Mage
      };
    const std::string long127Fmt = []() {
      std::string s = "T_%s_";
      while(s.size() < 135)
        s.push_back(char('A' + (s.size() % 26)));
      return s;
      }();
    const std::string fviewOver256 = std::string("S_RUN") + std::string(260, 'X');
    const std::string fviewExact255Run(255, 'Q');
    const std::string fviewEmbeddedNul("S_RUN\0_GARBAGE", 14);
    const std::string fviewNulBeforeSpec("S_WALK\0%s", 9);

    const std::vector<std::string> fmts = {
      "",
      "S_RUN",
      "S_%s",
      "S_%sRUN",
      "S_%sRUNL",
      "S_%sWALK",
      "S_%sATTACK",
      "T_%sMOVE_2_MOVE",
      "T_%sRUN_2_%s",
      "T_MOVE_2_%sMOVE",
      "T_%s_2_%sRUN",
      "T_%sPARADEJUMPB",
      "T_%sRELOAD",
      "S_%s_MISSING_ANIM",
      "S_%%_%s",
      "S_%%_RUN",
      long127Fmt,
      fviewOver256,
      fviewExact255Run,
      fviewEmbeddedNul,
      fviewNulBeforeSpec
      };

    for(WeaponState st : kStates) {
      for(const auto& f : fmts) {
        const auto* got      = AnimationLookupContract::solveFrmWs(solver, f, st);
        const auto* expected = baselineSnprintfSolveFrm(solver, f, st);
        require(got == expected, "solveFrm() parity vs baseline snprintf");
        }
      }
    require(AnimationLookupContract::solveFrmWs(solver, long127Fmt, WeaponState::W1H) != nullptr,
            "truncated 127-char solveFrm() must hit exact 127-char sequence");

    // Out-of-range WeaponState bounds guard (wi < std::size(weapon))
    const auto oobSt = static_cast<WeaponState>(99);
    require(AnimationLookupContract::solveFrmWs(solver, "S_%sRUN", oobSt) ==
            AnimationLookupContract::solveFrmWs(solver, "S_%sRUN", WeaponState::NoWeapon),
            "out-of-range WeaponState must fall back safely like NoWeapon");
    require(AnimationLookupContract::solveFrmWs(solver, "S_%%_%s", oobSt) ==
            AnimationLookupContract::solveFrmWs(solver, "S_%%_%s", WeaponState::NoWeapon),
            "out-of-range WeaponState snprintf fallback must be bounds-safe");
  }

  // 3c. solveMag parity including >15-char, >128-char, embedded NUL, non-%s
  {
    const std::string spellOver128(150, 'S');
    const std::string spellEmbeddedNul("FBT\0TRAILING", 12);
    const std::string fmtOver256 = std::string("T_MAGRUN_2_%sSHOOT") + std::string(250, 'Z');
    const std::string magLongSpell =
      "FIREBOLT_EXTENDED_SPELL_NAME_WITH_VERY_LONG_SUFFIX_TO_REACH_ONE_HUNDRED_AND_TWENTY_SEVEN_CHARS_EXACTLY_0123456789ABCDEFGH";

    const std::vector<std::pair<std::string, std::string>> magCases = {
      {"T_MAGRUN_2_%sSHOOT", "FBT"},
      {"S_%sSHOOT", "FBT"},
      {"T_MAGRUN_2_%sSHOOT", "FIREBOLT_EXTENDED_SPELL_NAME"},
      {"S_%sSHOOT", "FIREBOLT_EXTENDED_SPELL_NAME"},
      {"T_MAGRUN_2_%sSHOOT", spellOver128},
      {"T_MAGRUN_2_%s", magLongSpell},
      {"T_MAGRUN_2_%sSHOOT", spellEmbeddedNul},
      {"S_%%_%s", "RUN"},
      {"S_%s_NONE", "UNKNOWN_LONG_SPELL_NAME_24PLUS"},
      {fmtOver256, "FBT"},
      {"", "FBT"}
      };
    for(const auto& [f, sp] : magCases) {
      const auto* got      = AnimationLookupContract::solveMag(solver, f, sp);
      const auto* expected = baselineSnprintfSolveMag(solver, f, sp);
      require(got == expected, "solveMag() parity vs baseline snprintf");
      }
    require(AnimationLookupContract::solveMag(solver, "T_MAGRUN_2_%s", magLongSpell) != nullptr,
            "truncated 127-char solveMag() must hit exact 127-char sequence");
  }

  // 3d. Empty Animation & Single-Sequence Animation
  {
    asset::ModelScript emptyScript;
    Animation emptyAnim(emptyScript, "EMPTY", true, {});
    require(emptyAnim.sequence("S_RUN") == nullptr, "empty Animation sequence() == nullptr");
    require(emptyAnim.sequenceAsc("S_RUN") == nullptr, "empty Animation sequenceAsc() == nullptr");
    require(emptyAnim.sequenceAsc("") == nullptr, "empty Animation sequenceAsc(\"\") == nullptr");
    require(emptyAnim.aliasTarget("T_ALIAS").empty(), "empty Animation aliasTarget() empty");

    SyntheticFixture singleFx;
    appendAnim(singleFx, "S_ONLY_ONE", "S_ONLY_ONE", asset::AnimationFlags::IDLE);
    Animation singleAnim(singleFx.script, "SINGLE", true, singleFx.preloaded);
    require(singleAnim.sequence("S_ONLY_ONE") != nullptr, "single Animation sequence() hit");
    require(singleAnim.sequence("S_MISSING") == nullptr, "single Animation sequence() miss");
    require(singleAnim.sequenceAsc("S_ONLY_ONE") != nullptr, "single Animation sequenceAsc() hit");
    require(singleAnim.aliasTarget("ANY").empty(), "single Animation aliasTarget() miss");
  }

  // The first request for a ranged transition must precede the aim input.
  {
    SyntheticFixture ranged;
    const char* names[] = {"T_BOWRUN_2_BOWAIM","T_CBOWWALK_2_CBOWAIM"};
    for(auto name:names)
      appendAnim(ranged,name);
    ClipCache::Clip clips[std::size(names)];
    Animation actions(ranged.script, "RANGED", true, ranged.preloaded);
    Skeleton rig(hierarchy, &actions, "RANGED");
    AnimationSolver rangedSolver;
    rangedSolver.setSkeleton(&rig);
    Pose standing;
    auto cache=AnimationLookupContract::cache(1024,[](const ClipCache::Clip& clip) {
      return ClipCache::Samples(clip.frameCount);
      });
    for(size_t i=0;i<std::size(names);++i) {
      const auto* seq=actions.sequence(names[i]);
      require(seq && seq->data,"missing ranged transition");
      auto& data=*seq->data;
      clips[i].frameCount=data.numFrames;
      clips[i].bytes=data.samples.size()*sizeof(asset::AnimationSample);
      clips[i].nodeIndex=data.nodeIndex;
      data.samples.clear();
      data.clip=&clips[i];
      data.cache=cache;
      }
    rangedSolver.prefetchWeapon(WeaponState::Bow,standing);
    require(cache->stats().misses==1,"bow draw must request just the bow transition");
    rangedSolver.prefetchWeapon(WeaponState::CBow,standing);
    require(cache->stats().misses==2,"crossbow draw must request the walking transition");
  }

  // 3e. Overlay priority & solveNext with baseSk == nullptr
  {
    SyntheticFixture ov1Fx, ov2Fx;
    appendAnim(ov1Fx, "S_RUN", "S_RUN", asset::AnimationFlags::MOVE | asset::AnimationFlags::IDLE);
    appendAnim(ov1Fx, "T_STAND_2_1H", "S_1H", asset::AnimationFlags::NONE);
    appendAnim(ov1Fx, "S_1H", "S_1H", asset::AnimationFlags::IDLE);

    appendAnim(ov2Fx, "S_RUN", "S_RUN", asset::AnimationFlags::MOVE | asset::AnimationFlags::IDLE);
    appendAnim(ov2Fx, "S_1H", "S_1H", asset::AnimationFlags::IDLE);

    Animation ov1Anim(ov1Fx.script, "OV1", true, ov1Fx.preloaded);
    Animation ov2Anim(ov2Fx.script, "OV2", true, ov2Fx.preloaded);
    Skeleton ov1Skel(hierarchy, &ov1Anim, "OV1");
    Skeleton ov2Skel(hierarchy, &ov2Anim, "OV2");

    // solveNext on fresh solver with baseSk == nullptr
    AnimationSolver nullSolver;
    require(nullSolver.solveNext(*seqStand2_1H) == nullptr, "solveNext with baseSk == nullptr must return nullptr");
    require(nullSolver.solveFrm("S_RUN") == nullptr, "solveFrm with baseSk == nullptr must return nullptr");

    // Overlay priority: base < ov1 < ov2
    AnimationSolver ovSolver;
    ovSolver.setSkeleton(&skel);
    ovSolver.addOverlay(&ov1Skel, 0);
    ovSolver.addOverlay(&ov2Skel, 0);

    require(ovSolver.solveFrm("S_RUN") == ov2Anim.sequence("S_RUN"),
            "later overlay2 must override overlay1 and baseSk");
    require(ovSolver.solveFrm("T_STAND_2_1H") == ov1Anim.sequence("T_STAND_2_1H"),
            "overlay1 must override baseSk when overlay2 lacks sequence");
    require(ovSolver.solveFrm("S_2HRUN") == anim.sequence("S_2HRUN"),
            "baseSk must serve sequences absent from overlays");
    require(ovSolver.solveNext(*seqStand2_1H) == ov2Anim.sequence("S_1H"),
            "solveNext must resolve next through highest-priority overlay2");

    // setSkeleton(nullptr) with non-empty overlay list: baseSk == nullptr path in solveNext
    ovSolver.setSkeleton(nullptr);
    const Animation::Sequence* ov1Stand = ov1Anim.sequence("T_STAND_2_1H");
    require(ov1Stand != nullptr && ovSolver.solveNext(*ov1Stand) == ov2Anim.sequence("S_1H"),
            "solveNext with [ov1, ov2] and baseSk == nullptr resolves through highest-priority ov2");
    ovSolver.delOverlay(&ov2Skel);
    require(ovSolver.solveNext(*ov1Stand) == ov1Stand->nextPtr,
            "solveNext with [ov1] and baseSk == nullptr returns ov1 fast-forward");
    const Animation::Sequence* baseOnlyChain = anim.sequence("T_1H_2_1HRUN");
    require(baseOnlyChain != nullptr && ovSolver.solveNext(*baseOnlyChain) == nullptr,
            "solveNext missing from overlays with baseSk == nullptr must return nullptr");
  }

  std::printf("PASS: parity_and_edge_cases\n");
  }

// ============================================================================
// 3b. Bounded-Collision Keyed Hash & O(log N) Sorted Fallback
// ============================================================================

void testBoundedCollisionFallback() {
  static_assert(AnimationLookupContract::maxHashProbe() == 64, "MaxHashProbe must be 64");

  require(AnimationLookupContract::hashTableCapacity(0) == 0,
          "hashTableCapacity(0) must return 0");
  require(AnimationLookupContract::hashTableCapacity(AnimationLookupContract::maxIndexedSequences() + 1) == 0,
          "hashTableCapacity(MaxIndexedSequences + 1) must return 0");
  require(AnimationLookupContract::hashTableCapacity(std::numeric_limits<size_t>::max()) == 0,
          "hashTableCapacity(SIZE_MAX) must return 0");

  SyntheticFixture fx1 = buildHumansLikeFixture();
  SyntheticFixture fx2 = fx1;
  Animation anim(fx1.script, "HUMANS", true, fx1.preloaded);
  Animation anim2(fx2.script, "HUMANS", true, fx2.preloaded);

  const uint64_t seed1 = AnimationLookupContract::hashSeed(anim);
  const uint64_t seed2 = AnimationLookupContract::hashSeed(anim2);
  require(seed1 != 0 && seed2 != 0 && seed1 != seed2,
          "Animation instances built from the same ModelScript must get non-zero distinct hashSeeds");
  require(AnimationLookupContract::askSorted(anim).empty() && AnimationLookupContract::askSorted(anim2).empty(),
          "normal build must leave askSorted empty");
  require(AnimationLookupContract::seqIndexSize(anim) > 0 && AnimationLookupContract::askIndexSize(anim) > 0,
          "normal build must populate seqIndex and askIndex");

  const size_t seqCapBefore       = AnimationLookupContract::seqIndexCapacity(anim);
  const size_t askCapBefore       = AnimationLookupContract::askIndexCapacity(anim);
  const size_t askSortedCapBefore = AnimationLookupContract::askSorted(anim).capacity();
  const size_t probedBefore       = anim.probeCpuBytes();

  // Force collision-chain overflow (maxProbe = 1)
  AnimationLookupContract::buildHashIndices(anim, uint64_t(0x123456789abcdef0ULL), 1);

  require(AnimationLookupContract::seqIndexSize(anim) == 0,
          "maxProbe = 1 must clear seqIndex");
  require(AnimationLookupContract::askIndexSize(anim) == 0,
          "maxProbe = 1 must clear askIndex");
  require(!AnimationLookupContract::askSorted(anim).empty(),
          "maxProbe = 1 must populate askSorted fallback");

  const size_t baseBytes = probedBefore -
                           (seqCapBefore + askCapBefore) * AnimationLookupContract::hashSlotBytes() -
                           askSortedCapBefore * sizeof(uint32_t);
  const size_t expectedFallbackBytes =
    baseBytes +
    (AnimationLookupContract::seqIndexCapacity(anim) + AnimationLookupContract::askIndexCapacity(anim)) *
      AnimationLookupContract::hashSlotBytes() +
    AnimationLookupContract::askSorted(anim).capacity() * sizeof(uint32_t);
  require(AnimationLookupContract::askSorted(anim).capacity() > 0 &&
          anim.probeCpuBytes() == expectedFallbackBytes,
          "probeCpuBytes must include askSorted.capacity() * sizeof(uint32_t)");

  const auto& seqs = AnimationLookupContract::sequences(anim);
  for(const auto& sq : seqs) {
    require(anim.sequence(sq.name) == baselineLowerBound(seqs, sq.name),
            "fallback sequence() parity on sequence name");
    require(anim.sequenceAsc(sq.askName) == baselineLinearScanAsk(seqs, sq.askName),
            "fallback sequenceAsc() parity on askName");
    }

  {
    const std::string embeddedNul("S_RUN\0EXTRA", 11);
    const std::vector<std::string> edgeQueries = {
      "",
      "S_RUN",
      "S_DUP_NAME",
      "T_COMB_SRC_0_",
      "T_COMB_SRC_1_",
      "C_SYNTH_COMB_0",
      "C_DUP_ASK_A",
      "C_DUP_ASK_Z",
      "T_ALIAS_SHORT",
      "T_HUMANS_SUPER_LONG_SEQUENCE_NAME_OVER_SIXTY_FOUR_CHARACTERS_0001",
      "S_NONEXISTENT",
      "NONEXISTENT_ASC_SUPER_LONG_NAME_OVER_SSO_THRESHOLD_ABCDEF",
      embeddedNul
      };
    for(const auto& q : edgeQueries) {
      require(anim.sequence(q) == baselineLowerBound(seqs, q),
              "fallback sequence() edge query parity");
      require(anim.sequenceAsc(q) == baselineLinearScanAsk(seqs, q),
              "fallback sequenceAsc() edge query parity");
      }
  }

  uint64_t allocCount = 0;
  uint64_t allocBytes = 0;
  {
    ScopedAllocCounter c(allocCount, allocBytes);
    doNotOptimize(anim.sequence(""));
    doNotOptimize(anim.sequence("S_RUN"));
    doNotOptimize(anim.sequence("S_DUP_NAME"));
    doNotOptimize(anim.sequence("C_SYNTH_COMB_0"));
    doNotOptimize(anim.sequence("T_ALIAS_SHORT"));
    doNotOptimize(anim.sequence("T_HUMANS_SUPER_LONG_SEQUENCE_NAME_OVER_SIXTY_FOUR_CHARACTERS_0001"));
    doNotOptimize(anim.sequence("T_NONEXISTENT_SUPER_LONG_ANIMATION_NAME_THAT_EXCEEDS_SSO_THRESHOLD_XYZ"));
  }
  if(kCanCountAllocs)
    require(allocCount == 0 && allocBytes == 0,
            "fallback Animation::sequence() must perform 0 heap allocations");

  {
    ScopedAllocCounter c(allocCount, allocBytes);
    doNotOptimize(anim.sequenceAsc(""));
    doNotOptimize(anim.sequenceAsc("S_RUN"));
    doNotOptimize(anim.sequenceAsc("T_COMB_SRC_0_"));
    doNotOptimize(anim.sequenceAsc("T_COMB_SRC_1_"));
    doNotOptimize(anim.sequenceAsc("C_DUP_ASK_A"));
    doNotOptimize(anim.sequenceAsc("T_HUMANS_SUPER_LONG_SEQUENCE_NAME_OVER_SIXTY_FOUR_CHARACTERS_0001"));
    doNotOptimize(anim.sequenceAsc("NONEXISTENT_ASC_SUPER_LONG_NAME_OVER_SSO_THRESHOLD_ABCDEF"));
  }
  if(kCanCountAllocs)
    require(allocCount == 0 && allocBytes == 0,
            "fallback Animation::sequenceAsc() must perform 0 heap allocations");

  // Restore O(1) hash indices with maxProbe = 64
  AnimationLookupContract::buildHashIndices(anim, seed1, 64);
  require(AnimationLookupContract::hashSeed(anim) == seed1,
          "restored hashSeed must match");
  require(AnimationLookupContract::seqIndexSize(anim) > 0,
          "buildHashIndices(..., 64) must restore seqIndex");
  require(AnimationLookupContract::askIndexSize(anim) > 0,
          "buildHashIndices(..., 64) must restore askIndex");
  require(AnimationLookupContract::askSorted(anim).empty(),
          "buildHashIndices(..., 64) must clear askSorted");
  for(const auto& sq : seqs) {
    require(anim.sequence(sq.name) == baselineLowerBound(seqs, sq.name),
            "restored sequence() parity on sequence name");
    require(anim.sequenceAsc(sq.askName) == baselineLinearScanAsk(seqs, sq.askName),
            "restored sequenceAsc() parity on askName");
    }

  std::printf("PASS: bounded_collision_fallback (askSorted_cap=%zu)\n",
              AnimationLookupContract::askSorted(anim).capacity());
  }

// ============================================================================
// 4. 8-Thread Concurrent Read Stress
// ============================================================================

void testConcurrentReadStress() {
  SyntheticFixture fx = buildHumansLikeFixture();
  Animation anim(fx.script, "HUMANS", true, fx.preloaded);
  const auto hierarchy = makeSimpleHierarchy();
  Skeleton skel(hierarchy, &anim, "HUMANS");

  static constexpr size_t kThreads    = 8;
  static constexpr size_t kIterations = 4000;

  static constexpr const char* kSeqQueries[] = {
    "S_RUN", "S_1HRUN", "S_2HRUN", "T_BOWRELOAD", "C_SYNTH_COMB_3",
    "T_ALIAS_SHORT", "T_Synth_Fill_010", "S_MISSING_ANIM", ""
    };
  static constexpr const char* kAskQueries[] = {
    "S_RUN", "S_1HRUN", "T_COMB_SRC_0_1", "T_COMB_SRC_5_2", "", "MISSING_ASK"
    };
  static constexpr const char* kAliasQueries[] = {
    "t_Alias_Short", "T_ALIAS_DUP", "t_Humans_Long_Alias_Bench_021",
    "t_Alias_NonSso_Target_Long_Name_24Plus", "T_MISSING_ALIAS", ""
    };

  std::array<const Animation::Sequence*, std::size(kSeqQueries)> expectedSeq{};
  for(size_t i = 0; i < std::size(kSeqQueries); ++i)
    expectedSeq[i] = anim.sequence(kSeqQueries[i]);

  std::array<const Animation::Sequence*, std::size(kAskQueries)> expectedAsk{};
  for(size_t i = 0; i < std::size(kAskQueries); ++i)
    expectedAsk[i] = anim.sequenceAsc(kAskQueries[i]);

  std::array<std::string_view, std::size(kAliasQueries)> expectedAlias{};
  for(size_t i = 0; i < std::size(kAliasQueries); ++i)
    expectedAlias[i] = anim.aliasTarget(kAliasQueries[i]);

  const Animation::Sequence* expected1HRunL = anim.sequence("S_1HRUNL");
  const Animation::Sequence* expectedNext   = anim.sequence("T_STAND_2_1H");
  require(expected1HRunL != nullptr && expectedNext != nullptr && expectedNext->nextPtr != nullptr,
          "concurrent stress chain valid");

  std::atomic<size_t> ready{0};
  std::atomic<bool>   go{false};
  std::atomic<size_t> mismatches{0};

  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for(size_t t = 0; t < kThreads; ++t) {
    threads.emplace_back([&, t]() {
      AnimationSolver localSolver;
      localSolver.setSkeleton(&skel);
      Pose localPose;
      localPose.setSkeleton(&skel);

      ready.fetch_add(1, std::memory_order_release);
      while(!go.load(std::memory_order_acquire))
        std::this_thread::yield();

      size_t localErr = 0;
      for(size_t it = 0; it < kIterations; ++it) {
        const size_t idx = (it + t * 13u);
        const size_t si  = idx % std::size(kSeqQueries);
        const size_t ai  = idx % std::size(kAskQueries);
        const size_t ali = idx % std::size(kAliasQueries);

        if(anim.sequence(kSeqQueries[si]) != expectedSeq[si])
          ++localErr;
        if(anim.sequenceAsc(kAskQueries[ai]) != expectedAsk[ai])
          ++localErr;
        if(anim.aliasTarget(kAliasQueries[ali]) != expectedAlias[ali])
          ++localErr;
        if(localSolver.solveNext(*expectedNext) != expectedNext->nextPtr)
          ++localErr;
        if(localSolver.solveAnim(AnimationSolver::Move, WeaponState::W1H, WalkBit::WM_Run, localPose) != expected1HRunL)
          ++localErr;
        if(localSolver.solveAnim(AnimationSolver::Idle, WeaponState::W1H, WalkBit::WM_Run, localPose) != expectedSeq[1])
          ++localErr;
        if(AnimationLookupContract::solveMag(localSolver, "T_MAGRUN_2_%sSHOOT", "FIREBOLT_EXTENDED_SPELL_NAME") !=
           anim.sequence("T_MAGRUN_2_FIREBOLT_EXTENDED_SPELL_NAMESHOOT"))
          ++localErr;
        }
      if(localErr != 0)
        mismatches.fetch_add(localErr, std::memory_order_relaxed);
      });
    }

  while(ready.load(std::memory_order_acquire) < kThreads)
    std::this_thread::yield();
  go.store(true, std::memory_order_release);
  for(auto& th : threads)
    th.join();

  require(mismatches.load() == 0, "8-thread concurrent read stress must have 0 mismatches");
  std::printf("PASS: concurrent_read_stress (threads=%zu, iters_per_thread=%zu)\n", kThreads, kIterations);
  }

// ============================================================================
// 5. Paired A/B/B/A Microbenchmarks
// ============================================================================

struct BenchStats final {
  double p50Ns  = 0.0;
  double meanNs = 0.0;
  };

BenchStats computeBenchStats(std::vector<double> samples) {
  BenchStats s{};
  if(samples.empty())
    return s;
  const double sum = std::accumulate(samples.begin(), samples.end(), 0.0);
  s.meanNs = sum / static_cast<double>(samples.size());
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  s.p50Ns = (n % 2 == 1) ? samples[n / 2] : 0.5 * (samples[n / 2 - 1] + samples[n / 2]);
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
  return std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(batch);
  }

void testPairedMicrobenchmarks() {
  SyntheticFixture fx = buildHumansLikeFixture();
  const auto baselineAliases = buildBaselineAliasMap(fx.script);
  Animation anim(fx.script, "HUMANS", true, fx.preloaded);
  const auto hierarchy = makeSimpleHierarchy();
  Skeleton skel(hierarchy, &anim, "HUMANS");
  AnimationSolver solver;
  solver.setSkeleton(&skel);

  const auto& seqs = AnimationLookupContract::sequences(anim);
  require(seqs.size() >= 640, "benchmark fixture must have >= 640 sequences");

  constexpr size_t kRounds = 21;
  constexpr size_t kBatch  = 256;

  // Query pools
  std::vector<std::string> seqQueries;
  seqQueries.reserve(128);
  for(size_t i = 0; i < 96; ++i)
    seqQueries.push_back(seqs[(i * 7u) % seqs.size()].name);
  for(size_t i = 0; i < 32; ++i)
    seqQueries.push_back("T_MISSING_BENCH_" + std::to_string(i));

  std::vector<std::string> askQueries;
  askQueries.reserve(128);
  for(size_t i = 0; i < 96; ++i) {
    const size_t idx = seqs.size() - 1u - ((i * 5u) % seqs.size());
    if(!seqs[idx].askName.empty())
      askQueries.push_back(seqs[idx].askName);
    else
      askQueries.push_back("T_COMB_SRC_0_3");
    }
  for(size_t i = 0; i < 32; ++i)
    askQueries.push_back("MISSING_ASK_BENCH_" + std::to_string(i));

  // >= 24-char alias queries to exceed both libstdc++ (15 B) and libc++ (22 B) SSO thresholds
  std::vector<std::string> aliasQueries;
  aliasQueries.reserve(64);
  for(size_t i = 0; i < 48; ++i) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "t_Humans_Long_Alias_Bench_%03zu", i);
    aliasQueries.emplace_back(buf);
    }
  for(size_t i = 0; i < 16; ++i) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "t_Missing_Long_Alias_Bench_%03zu", i);
    aliasQueries.emplace_back(buf);
    }

  struct FrmQuery final {
    const char* fmt;
    WeaponState st;
    };
  static constexpr FrmQuery kFrmQueries[] = {
    {"S_%sRUN", WeaponState::W1H},
    {"S_%sRUNL", WeaponState::W2H},
    {"T_%sMOVE_2_MOVE", WeaponState::Bow},
    {"T_%sRUN_2_%s", WeaponState::CBow},
    {"T_MOVE_2_%sMOVE", WeaponState::Mage},
    {"S_%sATTACK", WeaponState::Fist},
    {"T_%sPARADEJUMPB", WeaponState::Fist},
    {"S_JUMP", WeaponState::NoWeapon},
    {"T_%s_MISSING_BENCH", WeaponState::W1H},
    {"T_%sWALKWTURNR", WeaponState::W2H}
    };

  // >= 24-char spell queries to exceed both libstdc++ and libc++ SSO thresholds
  struct MagQuery final {
    const char* fmt;
    const char* spell;
    };
  static constexpr MagQuery kMagQueries[] = {
    {"T_MAGRUN_2_%sSHOOT", "FIREBOLT_EXTENDED_SPELL_NAME"},
    {"S_%sSHOOT",          "FIREBOLT_EXTENDED_SPELL_NAME"},
    {"T_MAGRUN_2_%sSHOOT", "ICEBOLT_EXTENDED_SPELL_MISS_01"},
    {"S_%sSHOOT",          "LIGHTNING_EXTENDED_SPELL_MISS2"}
    };

  // Allocation checks on one batch
  uint64_t seqBA = 0, seqBB = 0, seqAA = 0, seqAB = 0;
  uint64_t askBA = 0, askBB = 0, askAA = 0, askAB = 0;
  uint64_t aliBA = 0, aliBB = 0, aliAA = 0, aliAB = 0;
  uint64_t frmBA = 0, frmBB = 0, frmAA = 0, frmAB = 0;
  uint64_t magBA = 0, magBB = 0, magAA = 0, magAB = 0;

  auto runSeqB = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      doNotOptimize(baselineLowerBound(seqs, seqQueries[i % seqQueries.size()]));
      });
    };
  auto runSeqA = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      doNotOptimize(anim.sequence(seqQueries[i % seqQueries.size()]));
      });
    };

  auto runAskB = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      doNotOptimize(baselineLinearScanAsk(seqs, askQueries[i % askQueries.size()]));
      });
    };
  auto runAskA = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      doNotOptimize(anim.sequenceAsc(askQueries[i % askQueries.size()]));
      });
    };

  auto runAliB = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      doNotOptimize(baselineAliasLookup(baselineAliases, aliasQueries[i % aliasQueries.size()]));
      });
    };
  auto runAliA = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      doNotOptimize(anim.aliasTarget(aliasQueries[i % aliasQueries.size()]));
      });
    };

  auto runFrmB = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      const auto& q = kFrmQueries[i % std::size(kFrmQueries)];
      doNotOptimize(baselineLowerBoundSolveFrm(seqs, q.fmt, q.st));
      });
    };
  auto runFrmA = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      const auto& q = kFrmQueries[i % std::size(kFrmQueries)];
      doNotOptimize(AnimationLookupContract::solveFrmWs(solver, q.fmt, q.st));
      });
    };

  auto runMagB = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      const auto& q = kMagQueries[i % std::size(kMagQueries)];
      doNotOptimize(baselineLowerBoundSolveMag(seqs, q.fmt, q.spell));
      });
    };
  auto runMagA = [&]() {
    return measureBatchNs(kBatch, [&](size_t i) {
      const auto& q = kMagQueries[i % std::size(kMagQueries)];
      doNotOptimize(AnimationLookupContract::solveMag(solver, q.fmt, q.spell));
      });
    };

  { ScopedAllocCounter c(seqBA, seqBB); doNotOptimize(runSeqB()); }
  { ScopedAllocCounter c(seqAA, seqAB); doNotOptimize(runSeqA()); }
  { ScopedAllocCounter c(askBA, askBB); doNotOptimize(runAskB()); }
  { ScopedAllocCounter c(askAA, askAB); doNotOptimize(runAskA()); }
  { ScopedAllocCounter c(aliBA, aliBB); doNotOptimize(runAliB()); }
  { ScopedAllocCounter c(aliAA, aliAB); doNotOptimize(runAliA()); }
  { ScopedAllocCounter c(frmBA, frmBB); doNotOptimize(runFrmB()); }
  { ScopedAllocCounter c(frmAA, frmAB); doNotOptimize(runFrmA()); }
  { ScopedAllocCounter c(magBA, magBB); doNotOptimize(runMagB()); }
  { ScopedAllocCounter c(magAA, magAB); doNotOptimize(runMagA()); }

  if(kCanCountAllocs) {
    require(seqAA == 0 && askAA == 0 && aliAA == 0 && frmAA == 0 && magAA == 0,
            "all optimized lookup paths must perform 0 heap allocations in benchmark batch");
    require(aliBA > 0 && aliAA == 0, "aliasTarget must eliminate baseline heap allocations on >=24-char aliases");
    require(magBA > 0 && magAA == 0, "solveMag must eliminate baseline heap allocations on >=24-char spells");
    }

  // Warmup
  doNotOptimize(runSeqB()); doNotOptimize(runSeqA());
  doNotOptimize(runAskB()); doNotOptimize(runAskA());
  doNotOptimize(runAliB()); doNotOptimize(runAliA());
  doNotOptimize(runFrmB()); doNotOptimize(runFrmA());
  doNotOptimize(runMagB()); doNotOptimize(runMagA());

  std::vector<double> seqB(kRounds), seqA(kRounds);
  std::vector<double> askB(kRounds), askA(kRounds);
  std::vector<double> aliB(kRounds), aliA(kRounds);
  std::vector<double> frmB(kRounds), frmA(kRounds);
  std::vector<double> magB(kRounds), magA(kRounds);

  // Interleaved A/B/B/A rounds
  for(size_t r = 0; r < kRounds; ++r) {
    if((r % 2) == 0) {
      seqA[r] = runSeqA(); seqB[r] = runSeqB();
      askA[r] = runAskA(); askB[r] = runAskB();
      aliA[r] = runAliA(); aliB[r] = runAliB();
      frmA[r] = runFrmA(); frmB[r] = runFrmB();
      magA[r] = runMagA(); magB[r] = runMagB();
      } else {
      seqB[r] = runSeqB(); seqA[r] = runSeqA();
      askB[r] = runAskB(); askA[r] = runAskA();
      aliB[r] = runAliB(); aliA[r] = runAliA();
      frmB[r] = runFrmB(); frmA[r] = runFrmA();
      magB[r] = runMagB(); magA[r] = runMagA();
      }
    }

  const BenchStats sSeqB = computeBenchStats(seqB), sSeqA = computeBenchStats(seqA);
  const BenchStats sAskB = computeBenchStats(askB), sAskA = computeBenchStats(askA);
  const BenchStats sAliB = computeBenchStats(aliB), sAliA = computeBenchStats(aliA);
  const BenchStats sFrmB = computeBenchStats(frmB), sFrmA = computeBenchStats(frmA);
  const BenchStats sMagB = computeBenchStats(magB), sMagA = computeBenchStats(magA);

  const auto printRow = [](const char* op, const BenchStats& b, uint64_t bA,
                           const BenchStats& a, uint64_t aA) {
    const double speedup = (a.p50Ns > 0.0) ? (b.p50Ns / a.p50Ns) : 0.0;
    std::printf("  %-18s before p50=%8.2f ns (mean=%8.2f ns, allocs=%4llu) | "
                "after p50=%8.2f ns (mean=%8.2f ns, allocs=%4llu) | speedup=%6.2fx\n",
                op, b.p50Ns, b.meanNs, static_cast<unsigned long long>(bA),
                a.p50Ns, a.meanNs, static_cast<unsigned long long>(aA), speedup);
    };

  std::printf("[bench animation_lookup (%zu sequences, %zu interleaved rounds, batch=%zu)]:\n",
              seqs.size(), kRounds, kBatch);
  printRow("sequence()",    sSeqB, seqBA, sSeqA, seqAA);
  printRow("sequenceAsc()", sAskB, askBA, sAskA, askAA);
  printRow("aliasTarget()", sAliB, aliBA, sAliA, aliAA);
  printRow("solveFrm()",    sFrmB, frmBA, sFrmA, frmAA);
  printRow("solveMag()",    sMagB, magBA, sMagA, magAA);

  const double askSpeedup = (sAskA.p50Ns > 0.0) ? (sAskB.p50Ns / sAskA.p50Ns) : 0.0;
  require(askSpeedup >= 5.0, "sequenceAsc() O(1) askIndex speedup must be >= 5.0x vs linear scan");
  }

} // namespace

int main() {
  testClipCache();
  testLayoutAndFootprint();
  testZeroAllocInvariants();
  testParityAndEdgeCases();
  testBoundedCollisionFallback();
  testConcurrentReadStress();
  testPairedMicrobenchmarks();
  std::printf("Animation lookup & AnimationSolver zero-alloc contract: all checks passed\n");
  return EXIT_SUCCESS;
  }
