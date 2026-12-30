// Headless CPU-only contract test, allocation/footprint audit, copy/move & 8-thread
// concurrency checks, bit-for-bit matrix parity vs recursive O(B^2) reference, and
// paired A/B/B/A microbenchmarks for:
//   - Skeleton::findNode() O(1) open-addressed nodeNameIndex + mutation fallbacks
//   - Skeleton::mkSkeleton() O(B) ordered & stack-buffered BFS unordered evaluation
// (zero Gothic II assets, zero GPU/window).

#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/clipcache.h"
#include "resources.h"

#include <Tempest/Matrix4x4>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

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
  const std::size_t padded = ((size + align - 1u) / align) * align;
#if defined(_WIN32)
  void* p = _aligned_malloc(padded, align);
#else
  void* p = std::aligned_alloc(align, padded);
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
    g_allocTracker.count  = 0;
    g_allocTracker.bytes  = 0;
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

} // namespace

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

struct SkeletonLookupContract final {
  using NameHashSlot = Skeleton::NameHashSlot;

  static size_t indexSize(const Skeleton& sk) noexcept { return sk.nodeNameIndex.size(); }
  static size_t indexCapacity(const Skeleton& sk) noexcept { return sk.nodeNameIndex.capacity(); }
  static size_t indexNodeCount(const Skeleton& sk) noexcept { return sk.nodeNameIndexCount; }
  static bool   indexValid(const Skeleton& sk) noexcept { return sk.nodeNameIndexValid; }

  static void runMkSkeleton(Skeleton& sk) {
    for(auto& m : sk.tr)
      m.identity();
    sk.mkSkeleton();
    }
  };

static_assert(sizeof(SkeletonLookupContract::NameHashSlot) == 8, "NameHashSlot must stay 8 bytes");

namespace {

using Clock = std::chrono::steady_clock;

int failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

size_t baselineFindNode(const Skeleton& sk, std::string_view name, size_t def = size_t(-1)) noexcept {
  if(name.empty())
    return def;
  for(size_t i = 0; i < sk.nodes.size(); ++i)
    if(sk.nodes[i].name == name)
      return i;
  return def;
  }

void baselineMkSkeletonRec(const std::vector<Skeleton::Node>& nodes,
                           std::vector<Tempest::Matrix4x4>& tr,
                           const Tempest::Matrix4x4& mt,
                           size_t parent) {
  for(size_t i = 0; i < nodes.size(); ++i) {
    if(nodes[i].parent != parent)
      continue;
    tr[i] = mt;
    tr[i].mul(nodes[i].tr);
    baselineMkSkeletonRec(nodes, tr, tr[i], i);
    }
  }

void baselineMkSkeleton(const std::vector<Skeleton::Node>& nodes, std::vector<Tempest::Matrix4x4>& tr) {
  tr.resize(nodes.size());
  for(auto& m : tr)
    m.identity();
  Tempest::Matrix4x4 id;
  id.identity();
  baselineMkSkeletonRec(nodes, tr, id, size_t(-1));
  }

bool matricesBitEqual(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) noexcept {
  return std::memcmp(a.data(), b.data(), sizeof(Tempest::Matrix4x4)) == 0;
  }

asset::Mat4 makeNodeMat(size_t seed) {
  Tempest::Matrix4x4 m;
  m.identity();
  m.translate(float((seed % 11) * 3) - 15.f, float((seed % 7) * 5) + 1.f, float((seed % 13) * 2) - 10.f);
  m.rotateOX(float((seed * 19) % 45) - 22.f);
  m.rotateOY(float((seed * 29) % 60) - 30.f);
  m.rotateOZ(float((seed * 13) % 30) - 15.f);
  asset::Mat4 out{};
  std::memcpy(reinterpret_cast<void*>(&out), reinterpret_cast<const void*>(m.data()), sizeof(out));
  return out;
  }

asset::ModelHierarchy buildOrderedHierarchy(size_t count, bool withDuplicates = false) {
  asset::ModelHierarchy h{};
  h.bbox           = {{-50.f, 0.f, -50.f}, {50.f, 180.f, 50.f}};
  h.collision_bbox = h.bbox;
  h.root_translation = {1.5f, 92.f, -0.75f};
  h.nodes.reserve(count);

  const char* gothicNames[] = {
    "BIP01", "BIP01 PELVIS", "BIP01 SPINE", "BIP01 SPINE1", "BIP01 SPINE2",
    "BIP01 NECK", "BIP01 HEAD", "BIP01 L CLAVICLE", "BIP01 L UPPERARM",
    "BIP01 L FOREARM", "BIP01 L HAND", "ZS_LEFTHAND", "BIP01 R CLAVICLE",
    "BIP01 R UPPERARM", "BIP01 R FOREARM", "BIP01 R HAND", "ZS_RIGHTHAND",
    "BIP01 L THIGH", "BIP01 L CALF", "BIP01 L FOOT", "BIP01 R THIGH",
    "BIP01 R CALF", "BIP01 R FOOT", "ZS_SWORD", "ZS_LONGSWORD", "ZS_BOW",
    "ZS_CROSSBOW", "ZS_SHIELD", "ZS_HELMET", "ZS_TORSO",
    };
  constexpr size_t kNamed = sizeof(gothicNames) / sizeof(gothicNames[0]);

  for(size_t i = 0; i < count; ++i) {
    asset::ModelHierarchyNode n{};
    n.parent_index = (i == 0) ? int16_t(-1) : int16_t((i - 1) / 2);
    if(i < kNamed)
      n.name = gothicNames[i];
    else
      n.name = "BONE_EXTRA_" + std::to_string(i);
    n.transform = makeNodeMat(i + 1);
    h.nodes.push_back(std::move(n));
    }

  if(withDuplicates && count >= 32) {
    h.nodes[4].name  = "DUP_BONE";
    h.nodes[15].name = "DUP_BONE";
    h.nodes[29].name = "DUP_BONE";
    h.nodes[7].name  = "";
    h.nodes[20].name = "";
    }
  return h;
  }

// Permutes an ordered hierarchy so children appear before their parents (ordered == false).
asset::ModelHierarchy permuteHierarchy(const asset::ModelHierarchy& src) {
  const size_t n = src.nodes.size();
  asset::ModelHierarchy out = src;
  out.nodes.clear();
  out.nodes.resize(n);

  // Reverse order guarantees every child has index < parent (worst-case out-of-order).
  for(size_t oldIdx = 0; oldIdx < n; ++oldIdx) {
    const size_t newIdx = (n - 1) - oldIdx;
    out.nodes[newIdx] = src.nodes[oldIdx];
    const int16_t p   = src.nodes[oldIdx].parent_index;
    out.nodes[newIdx].parent_index = (p == -1) ? int16_t(-1) : int16_t((n - 1) - size_t(p));
    }
  return out;
  }

struct TimingStats final {
  double medianUs = 0.0;
  double p95Us    = 0.0;
  };

TimingStats summarizeTimingsUs(std::vector<double>& samplesUs) {
  TimingStats stats;
  if(samplesUs.empty())
    return stats;
  std::sort(samplesUs.begin(), samplesUs.end());
  const size_t n = samplesUs.size();
  stats.medianUs = (n % 2 == 1) ? samplesUs[n / 2] : 0.5 * (samplesUs[n / 2 - 1] + samplesUs[n / 2]);
  stats.p95Us    = samplesUs[std::min((n * 95) / 100, n - 1)];
  return stats;
  }

void testColdClipTiming() {
  asset::ModelScript script{};
  auto& header=script.animations.emplace_back();
  header.name="T_START";
  header.last_frame=2;
  header.flags=asset::AnimationFlags::MOVE;
  header.events.emplace_back().frame=1;
  asset::ModelAnimation source{};
  source.name=header.name;
  source.node_indices={0,2};
  source.node_count=2;
  source.frame_count=3;
  source.fps=25;
  source.samples.resize(6);
  source.samples[0].position={1,2,3};
  source.samples[2].position={3,4,8};
  source.samples[4].position={6,5,11};
  ClipArchive::Clip clip;
  clip.bytes=source.samples.size()*sizeof(asset::AnimationSample);
  clip.nodeIndex=source.node_indices;
  for(size_t i=0;i<source.samples.size();i+=2)
    clip.roots.push_back(source.samples[i].position);
  Animation library(script,"TEST",std::vector<asset::ModelAnimation>{source});
  Skeleton sk(buildOrderedHierarchy(3),&library,"TEST.MDH");
  auto* seq=sk.sequence("T_START");
  CHECK(seq!=nullptr);
  if(!seq) return;
  auto& data=*seq->data;
  CHECK(data.nodeIndex.back()==sk.findNode("BIP01 SPINE"));
  const auto duration=seq->totalTime();
  const auto stamp=seq->logicTag(0).time;
  const auto travel=seq->translateXZ(40);
  const auto displacement=data.moveTr;
  data.samples.clear();
  data.tr.clear();
  data.moveTr={};
  data.hasMoveTr=false;
  data.clip=&clip;
  data.cache=std::make_shared<ClipCache>(nullptr,0);
  data.setupMoveTr();
  CHECK(data.hasMoveTr && data.moveTr==displacement);
  CHECK(seq->totalTime()==duration && seq->logicTag(0).time==stamp);
  CHECK(seq->translateXZ(40)==travel);
  CHECK(data.cache->stats().reads==0 && data.cache->stats().misses==0);
  }

// 1. Exhaustive findNode parity, duplicates, empty/all-empty, mutation fallback, copy/move & 0-allocs.
void testFindNodeParityAndMutations() {
  // Empty skeleton (0 nodes).
  {
    asset::ModelHierarchy emptyH{};
    Skeleton sk(emptyH, nullptr, "EMPTY.MDH");
    CHECK(SkeletonLookupContract::indexSize(sk) == 0u);
    CHECK(SkeletonLookupContract::indexCapacity(sk) == 0u);
    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter ac(allocs, bytes);
      CHECK(sk.findNode("") == size_t(-1));
      CHECK(sk.findNode("BIP01", 77u) == 77u);
    }
    CHECK(allocs == 0u && bytes == 0u);
  }

  // All-empty bone names (16 nodes with "").
  {
    asset::ModelHierarchy h{};
    for(int i = 0; i < 16; ++i) {
      asset::ModelHierarchyNode n{};
      n.parent_index = (i == 0) ? int16_t(-1) : int16_t(i - 1);
      n.name         = "";
      n.transform    = makeNodeMat(size_t(i + 1));
      h.nodes.push_back(std::move(n));
      }
    Skeleton sk(h, nullptr, "UNNAMED.MDH");
    CHECK(SkeletonLookupContract::indexSize(sk) == 0u);
    CHECK(sk.findNode("", 42u) == 42u);
    CHECK(sk.findNode("BIP01", 42u) == 42u);
    // In-place rename on initially all-empty skeleton still falls back cleanly.
    sk.nodes[9].name = "LATE_NAMED";
    CHECK(sk.findNode("LATE_NAMED") == 9u);
    sk.rebuildNodeIndex();
    CHECK(SkeletonLookupContract::indexSize(sk) >= 16u);
    CHECK(sk.findNode("LATE_NAMED") == 9u);
  }

  // 45, 110, 255-bone rigs with duplicates and empty entries.
  for(const size_t count : {size_t(45), size_t(110), Resources::MAX_NUM_SKELETAL_NODES}) {
    const auto h = buildOrderedHierarchy(count, true);
    Skeleton   sk(h, nullptr, "TEST_RIG.MDH");

    CHECK(SkeletonLookupContract::indexNodeCount(sk) == count);
    CHECK(SkeletonLookupContract::indexSize(sk) == SkeletonLookupContract::indexCapacity(sk));
    CHECK(sk.findNode("", 123u) == 123u);
    CHECK(sk.findNode("DUP_BONE") == 4u); // first match wins

    for(size_t i = 0; i < count; ++i) {
      const auto& nm = sk.nodes[i].name;
      CHECK(sk.findNode(nm, 999u) == baselineFindNode(sk, nm, 999u));
      }
    for(int m = 0; m < 32; ++m) {
      const std::string miss = "NO_SUCH_BONE_" + std::to_string(m);
      CHECK(sk.findNode(miss, 555u) == 555u);
      }

    // Zero-alloc steady-state lookups.
    const std::string lastBone = "BONE_EXTRA_" + std::to_string(count - 1);
    uint64_t allocs = 0, bytes = 0;
    size_t   sink   = 0;
    {
      ScopedAllocCounter ac(allocs, bytes);
      for(int rep = 0; rep < 200; ++rep) {
        sink += sk.findNode("BIP01 HEAD");
        sink += sk.findNode("ZS_RIGHTHAND");
        sink += sk.findNode("DUP_BONE");
        sink += sk.findNode(lastBone);
        sink += sk.findNode("MISSING_BONE_XYZ", 0u);
        sink += sk.findNode("", 0u);
        }
    }
    CHECK(sink > 0u);
    CHECK(allocs == 0u && bytes == 0u);
    }

    // Post-construction mutation API: setNodeName(), invalidateNodeIndex(), rebuildNodeIndex().
    // Scenario A: rename a node to a brand-new name without changing nodes.size() -> findNode(newName) must NOT return def.
    {
      Skeleton sk(buildOrderedHierarchy(45, true), nullptr, "RENAME_NEW_NAME.MDH");
      CHECK(SkeletonLookupContract::indexValid(sk));
      CHECK(sk.findNode("ZS_CUSTOM_RENAMED_SLOT", 777u) == 777u);
      const std::string oldName12 = sk.nodes[12].name;
      CHECK(sk.findNode(oldName12) == 12u);

      sk.setNodeName(12u, "ZS_CUSTOM_RENAMED_SLOT");
      CHECK(sk.nodes.size() == 45u);
      CHECK(!SkeletonLookupContract::indexValid(sk));
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter ac(allocs, bytes);
        CHECK(sk.findNode("ZS_CUSTOM_RENAMED_SLOT", 777u) == 12u);
        CHECK(sk.findNode(oldName12, 777u) == 777u);
      }
      CHECK(allocs == 0u && bytes == 0u);

      sk.rebuildNodeIndex();
      CHECK(SkeletonLookupContract::indexValid(sk));
      {
        ScopedAllocCounter ac(allocs, bytes);
        CHECK(sk.findNode("ZS_CUSTOM_RENAMED_SLOT", 777u) == 12u);
        CHECK(sk.findNode(oldName12, 777u) == 777u);
      }
      CHECK(allocs == 0u && bytes == 0u);
    }

    // Scenario B: rename an earlier node (j < k) to an already-existing name nodes[k].name without changing nodes.size()
    // -> findNode(existingName) must preserve first-match semantics (returning j, not stale k).
    {
      Skeleton sk(buildOrderedHierarchy(45, true), nullptr, "RENAME_FIRST_MATCH.MDH");
      CHECK(SkeletonLookupContract::indexValid(sk));
      const size_t existingIdx = sk.findNode("BIP01 R CALF");
      CHECK(existingIdx == 21u);
      CHECK(3u < existingIdx);

      sk.setNodeName(3u, "BIP01 R CALF");
      CHECK(sk.nodes.size() == 45u);
      CHECK(!SkeletonLookupContract::indexValid(sk));
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter ac(allocs, bytes);
        CHECK(sk.findNode("BIP01 R CALF") == 3u);
        CHECK(sk.findNode("BIP01 R CALF") == baselineFindNode(sk, "BIP01 R CALF"));
      }
      CHECK(allocs == 0u && bytes == 0u);

      sk.rebuildNodeIndex();
      CHECK(SkeletonLookupContract::indexValid(sk));
      {
        ScopedAllocCounter ac(allocs, bytes);
        CHECK(sk.findNode("BIP01 R CALF") == 3u);
        CHECK(sk.findNode("BIP01 R CALF") == baselineFindNode(sk, "BIP01 R CALF"));
      }
      CHECK(allocs == 0u && bytes == 0u);

      // Bulk direct mutation followed by explicit invalidateNodeIndex() preserves both new-name and first-match lookup.
      sk.nodes[1].name = "BIP01 R CALF";
      sk.nodes[2].name = "BULK_MUTATED_BONE";
      sk.invalidateNodeIndex();
      CHECK(!SkeletonLookupContract::indexValid(sk));
      {
        ScopedAllocCounter ac(allocs, bytes);
        CHECK(sk.findNode("BIP01 R CALF") == 1u);
        CHECK(sk.findNode("BULK_MUTATED_BONE") == 2u);
      }
      CHECK(allocs == 0u && bytes == 0u);

      sk.rebuildNodeIndex();
      CHECK(SkeletonLookupContract::indexValid(sk));
      CHECK(sk.findNode("BIP01 R CALF") == 1u);
      CHECK(sk.findNode("BULK_MUTATED_BONE") == 2u);
    }

    // Defensive fallback when raw nodes[] are mutated without calling setNodeName()/invalidateNodeIndex():
    {
      Skeleton sk(buildOrderedHierarchy(45, true), nullptr, "MUTATED.MDH");
      CHECK(sk.findNode("DUP_BONE") == 4u);
      CHECK(sk.findNode("BIP01 R UPPERARM") == 13u);

      // Rename first duplicate -> findNode("DUP_BONE") must fall back and return second duplicate (15) with 0 allocs.
      sk.nodes[4].name  = "MISSING";
      sk.nodes[13].name = "MISSING";
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter ac(allocs, bytes);
        CHECK(sk.findNode("DUP_BONE") == 15u);
        CHECK(sk.findNode("BIP01 R UPPERARM", 888u) == 888u);
      }
      CHECK(allocs == 0u && bytes == 0u);

      // Push a new node (changes nodes.size()) -> automatic fallback finds it with 0 allocs.
      Skeleton::Node extra{};
      extra.parent = 0;
      extra.tr.identity();
      extra.name = "DYNAMICALLY_PUSHED_BONE";
      sk.nodes.push_back(std::move(extra));
      {
        ScopedAllocCounter ac(allocs, bytes);
        CHECK(sk.findNode("DYNAMICALLY_PUSHED_BONE") == 45u);
        CHECK(sk.findNode("MISSING") == 4u);
      }
      CHECK(allocs == 0u && bytes == 0u);

      // rebuildNodeIndex() re-indexes all current names.
      sk.rebuildNodeIndex();
      CHECK(SkeletonLookupContract::indexNodeCount(sk) == 46u);
      CHECK(sk.findNode("DYNAMICALLY_PUSHED_BONE") == 45u);
      CHECK(sk.findNode("DUP_BONE") == 15u);
      CHECK(sk.findNode("MISSING") == 4u);
    }

  // Copy/move lifetime & probeCpuBytes() parity.
  {
    Skeleton     src(buildOrderedHierarchy(65, true), nullptr, "COPY_SRC.MDH");
    const size_t baseBytes = src.probeCpuBytes();
    CHECK(baseBytes >= sizeof(Skeleton) + SkeletonLookupContract::indexCapacity(src) * sizeof(SkeletonLookupContract::NameHashSlot));

    Skeleton copyCtor(src);
    CHECK(copyCtor.probeCpuBytes() == baseBytes);
    CHECK(copyCtor.findNode("BIP01 HEAD") == src.findNode("BIP01 HEAD"));
    CHECK(copyCtor.findNode("DUP_BONE") == 4u);

    Skeleton copyAssign(buildOrderedHierarchy(65, true), nullptr, "COPY_ASSIGN.MDH");
    copyAssign = src;
    CHECK(copyAssign.probeCpuBytes() == baseBytes);
    CHECK(copyAssign.findNode("ZS_RIGHTHAND") == src.findNode("ZS_RIGHTHAND"));

    Skeleton moved(std::move(src));
    CHECK(moved.probeCpuBytes() == baseBytes);
    CHECK(moved.findNode("BIP01 HEAD") == copyCtor.findNode("BIP01 HEAD"));
    CHECK(moved.findNode("DUP_BONE") == 4u);
  }

  // 8-thread concurrent read safety on shared const Skeleton.
  {
    const Skeleton sk(buildOrderedHierarchy(110, true), nullptr, "CONCURRENT.MDH");
    std::atomic<int> errors{0};
    std::vector<std::thread> threads;
    for(int t = 0; t < 8; ++t) {
      threads.emplace_back([&, t]() {
        for(int iter = 0; iter < 500; ++iter) {
          const size_t idx = size_t((t * 37 + iter) % int(sk.nodes.size()));
          const auto&  nm  = sk.nodes[idx].name;
          if(sk.findNode(nm, 999u) != baselineFindNode(sk, nm, 999u))
            ++errors;
          if(sk.findNode("ABSENT_THREAD_BONE", 404u) != 404u)
            ++errors;
          }
        });
      }
    for(auto& th : threads)
      th.join();
    CHECK(errors.load() == 0);
  }
  }

// 2. Bit-for-bit mkSkeleton() parity across ordered, unordered, multi-root, disconnected, cyclic & >256 nodes.
void testMkSkeletonBitExactParity() {
  auto verifyHierarchy = [&](const asset::ModelHierarchy& h, bool expectOrdered) {
    Skeleton sk(h, nullptr, "MKSKEL.MDH");
    CHECK(sk.ordered == expectOrdered);
    std::vector<Tempest::Matrix4x4> refTr;
    baselineMkSkeleton(sk.nodes, refTr);
    CHECK(sk.tr.size() == refTr.size());
    for(size_t i = 0; i < sk.tr.size(); ++i)
      CHECK(matricesBitEqual(sk.tr[i], refTr[i]));

    // Re-running mkSkeleton() on <= 256 nodes must perform 0 heap allocations.
    if(sk.nodes.size() <= 256u) {
      uint64_t allocs = 0, bytes = 0;
      {
        ScopedAllocCounter ac(allocs, bytes);
        SkeletonLookupContract::runMkSkeleton(sk);
      }
      CHECK(allocs == 0u && bytes == 0u);
      for(size_t i = 0; i < sk.tr.size(); ++i)
        CHECK(matricesBitEqual(sk.tr[i], refTr[i]));
      }
    };

  // Ordered single-root rigs (45, 110, 255).
  verifyHierarchy(buildOrderedHierarchy(45), true);
  verifyHierarchy(buildOrderedHierarchy(110), true);
  verifyHierarchy(buildOrderedHierarchy(Resources::MAX_NUM_SKELETAL_NODES), true);

  // Unordered (reversed) hierarchies (45, 110, 255).
  verifyHierarchy(permuteHierarchy(buildOrderedHierarchy(45)), false);
  verifyHierarchy(permuteHierarchy(buildOrderedHierarchy(110)), false);
  verifyHierarchy(permuteHierarchy(buildOrderedHierarchy(Resources::MAX_NUM_SKELETAL_NODES)), false);

  // Multi-root ordered forest.
  {
    auto h = buildOrderedHierarchy(30);
    h.nodes[10].parent_index = -1;
    h.nodes[20].parent_index = -1;
    verifyHierarchy(h, true);
    verifyHierarchy(permuteHierarchy(h), false);
  }

  // Disconnected invalid parents & cycles mixed with a valid root subtree.
  {
    auto h = buildOrderedHierarchy(24);
    // Out-of-bounds & negative invalid parents:
    h.nodes[18].parent_index = 999;
    h.nodes[19].parent_index = -2;
    // 2-cycle (20 <-> 21) and self-cycle (22 -> 22):
    h.nodes[20].parent_index = 21;
    h.nodes[21].parent_index = 20;
    h.nodes[22].parent_index = 22;
    // Child of cycle node (23 -> 20): also unreachable from any root.
    h.nodes[23].parent_index = 20;

    Skeleton sk(h, nullptr, "CYCLIC_DISCONNECTED.MDH");
    CHECK(!sk.ordered);
    std::vector<Tempest::Matrix4x4> refTr;
    baselineMkSkeleton(sk.nodes, refTr);
    for(size_t i = 0; i < sk.tr.size(); ++i)
      CHECK(matricesBitEqual(sk.tr[i], refTr[i]));

    Tempest::Matrix4x4 id;
    id.identity();
    for(size_t i = 18; i < 24; ++i)
      CHECK(matricesBitEqual(sk.tr[i], id));
  }

  // Heap fallback (> 256 nodes, unordered) tested directly via SkeletonLookupContract::runMkSkeleton.
  {
    Skeleton sk(buildOrderedHierarchy(16), nullptr, "BIG_UNORDERED.MDH");
    const size_t total = 320;
    sk.nodes.resize(total);
    sk.tr.resize(total);
    // Reverse chain: node 319 is root, node i has parent i+1.
    for(size_t i = 0; i < total; ++i) {
      sk.nodes[i].name   = "CHAIN_" + std::to_string(i);
      sk.nodes[i].parent = (i + 1 < total) ? (i + 1) : size_t(-1);
      auto mat = makeNodeMat(i + 7);
      std::memcpy(reinterpret_cast<void*>(&sk.nodes[i].tr), reinterpret_cast<const void*>(&mat), sizeof(mat));
      }
    sk.ordered = false;
    SkeletonLookupContract::runMkSkeleton(sk);
    std::vector<Tempest::Matrix4x4> refTr;
    baselineMkSkeleton(sk.nodes, refTr);
    for(size_t i = 0; i < total; ++i)
      CHECK(matricesBitEqual(sk.tr[i], refTr[i]));
  }
  }

// 3. Paired A/B/B/A microbenchmarks for findNode and mkSkeleton.
void runPairedBenchmarks() {
  // Benchmark 1: Skeleton::findNode vs linear baseline on 45, 110, 255 bones.
  for(const size_t count : {size_t(45), size_t(110), Resources::MAX_NUM_SKELETAL_NODES}) {
    const Skeleton sk(buildOrderedHierarchy(count), nullptr, "BENCH_FIND.MDH");
    std::vector<std::string> queries;
    queries.reserve(32);
    for(size_t i = 0; i < 24; ++i)
      queries.push_back(sk.nodes[(i * count) / 24].name);
    for(size_t i = 0; i < 8; ++i)
      queries.push_back("MISSING_BENCH_BONE_" + std::to_string(i));

    std::vector<double> optUs, baseUs;
    size_t sink = 0;
    auto runOpt = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 200; ++rep)
        for(const auto& q : queries)
          sink += sk.findNode(q);
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    auto runBase = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 200; ++rep)
        for(const auto& q : queries)
          sink += baselineFindNode(sk, q);
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runBase());
      optUs.push_back(runOpt());
      optUs.push_back(runOpt());
      baseUs.push_back(runBase());
      }
    CHECK(sink > 0u);
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    std::printf("BENCH findNode(B=%zu,6400q) baseline_p50=%.1fus p95=%.1fus | opt_p50=%.1fus p95=%.1fus | speedup=%.2fx\n",
                count, b.medianUs, b.p95Us, o.medianUs, o.p95Us,
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
    }

  // Benchmark 2: Skeleton::mkSkeleton vs recursive O(B^2) baseline on 110 & 255 bones (ordered & unordered).
  struct MkCase final {
    const char* label;
    size_t      count;
    bool        unordered;
    };
  const MkCase cases[] = {
    {"ordered_110",   110, false},
    {"unordered_110", 110, true},
    {"ordered_255",   Resources::MAX_NUM_SKELETAL_NODES, false},
    {"unordered_255", Resources::MAX_NUM_SKELETAL_NODES, true},
    };
  for(const auto& c : cases) {
    const auto h = c.unordered ? permuteHierarchy(buildOrderedHierarchy(c.count))
                               : buildOrderedHierarchy(c.count);
    Skeleton sk(h, nullptr, "BENCH_MKSKEL.MDH");
    std::vector<Tempest::Matrix4x4> refTr(c.count);
    std::vector<double> optUs, baseUs;
    float sink = 0.f;

    auto runOpt = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 100; ++rep) {
        SkeletonLookupContract::runMkSkeleton(sk);
        sink += sk.tr.back().at(3, 0);
        }
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    auto runBase = [&]() {
      const auto t0 = Clock::now();
      for(int rep = 0; rep < 100; ++rep) {
        baselineMkSkeleton(sk.nodes, refTr);
        sink += refTr.back().at(3, 0);
        }
      const auto t1 = Clock::now();
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    for(int r = 0; r < 5; ++r) {
      baseUs.push_back(runBase());
      optUs.push_back(runOpt());
      optUs.push_back(runOpt());
      baseUs.push_back(runBase());
      }
    CHECK(std::isfinite(sink));
    const auto b = summarizeTimingsUs(baseUs);
    const auto o = summarizeTimingsUs(optUs);
    std::printf("BENCH mkSkeleton(%s,100x) baseline_p50=%.1fus p95=%.1fus | opt_p50=%.1fus p95=%.1fus | speedup=%.2fx\n",
                c.label, b.medianUs, b.p95Us, o.medianUs, o.p95Us,
                o.medianUs > 0.0 ? b.medianUs / o.medianUs : 0.0);
    }
  std::fflush(stdout);
  }

} // namespace

int main() {
  testColdClipTiming();
  testFindNodeParityAndMutations();
  testMkSkeletonBitExactParity();
  runPairedBenchmarks();

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-skeleton-lookup-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::printf("gothic-skeleton-lookup-contract: ALL PASSED\n");
  return 0;
  }
