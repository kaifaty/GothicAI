// Headless CPU-only contract test, white-box invariant audit, 10k-op differential fuzzing,
// global operator new zero-alloc steady-state invariants, N=2000/B=32 bit-identical
// CollisionWorld::stepShadowBlades parity vs verbatim brute-force oracle (including
// equal-time/equal-bone tie-breaking after swap-removes, multi-substep swings, world wall
// stops, wind-up pass-through, mid-swing removals, slot hints/serials & shadowBladeSlots),
// and O(1) probe-counter complexity proofs for ShadowBodyGrid & CollisionWorld melee shadow
// operations (zero Gothic II assets, zero GPU/window, platform-layer only).

#include "physics/shadowbodygrid.h"
#include "physics/collisionworld.h"
#include "physics/collisionworld_internal.h"
#include "physics/dynamicworld.h"
#include "physics/physics.h"

#include <Jolt/Jolt.h>
#include <Jolt/Geometry/AABox.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <random>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

static_assert(sizeof(ShadowBodyGrid::CellBucket) == 16,
              "ShadowBodyGrid::CellBucket must stay 16 bytes");
static_assert(sizeof(ShadowBodyGrid::GridNode) == 24,
              "ShadowBodyGrid::GridNode must stay 24 bytes");
static_assert(std::is_trivially_copyable_v<ShadowBodyGrid::CellBucket>,
              "ShadowBodyGrid::CellBucket must be trivially copyable");
static_assert(std::is_trivially_copyable_v<ShadowBodyGrid::GridNode>,
              "ShadowBodyGrid::GridNode must be trivially copyable");

class ClothContractDriver final {
  public:
    static JPH::PhysicsSystem& system(CollisionWorld& world) {
      return world.physicsSystem();
      }
  };

namespace {

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_MELEESHADOW_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_MELEESHADOW_HAS_ASAN 1
#  else
#    define GOTHIC_MELEESHADOW_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_MELEESHADOW_HAS_ASAN 0
#endif

constexpr bool kAllocCountingEnabled = (GOTHIC_MELEESHADOW_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_MELEESHADOW_HAS_ASAN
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

} // namespace

#if !GOTHIC_MELEESHADOW_HAS_ASAN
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

// White-box invariant verifier via `friend struct ShadowBodyGridContractAccess;`.
struct ShadowBodyGridContractAccess final {
  static void setQueryStamp(ShadowBodyGrid& g, uint32_t stamp) noexcept {
    g.currentQueryStamp = stamp;
    }

  static void verifyInvariants(const ShadowBodyGrid& g, const char* context) {
    auto fail = [&](const char* detail) {
      std::fprintf(stderr,
                   "INVARIANT FAIL [%s]: %s (records=%zu, occupied=%zu, table=%zu, nodes=%zu, overflow=%zu)\n",
                   context, detail, g.records.size(), g.occupied, g.table.size(), g.nodes.size(), g.overflowSlots.size());
      ++g_failCount;
      };

    const size_t cap = g.table.size();
    if(g.occupied == 0) {
      if(cap != 0 && (cap < ShadowBodyGrid::MinTableCapacity || (cap & (cap - 1u)) != 0u)) {
        fail("table.size() must be 0 or power of 2 >= 64");
        return;
        }
      for(const auto& b : g.table) {
        if(b.head != ShadowBodyGrid::Invalid) {
          fail("occupied == 0 must have all table buckets Invalid");
          return;
          }
        }
      } else {
      if(cap < ShadowBodyGrid::MinTableCapacity || (cap & (cap - 1u)) != 0u) {
        fail("non-empty grid table.size() must be power of 2 >= 64");
        return;
        }
      if(g.occupied * 2u > cap) {
        fail("occupied must satisfy load factor <= 0.50");
        return;
        }
      }

    std::vector<uint8_t> seenNode(g.nodes.size(), 0u);
    size_t               visitedCellNodes = 0;

    if(g.occupied != 0) {
      const size_t                 mask        = cap - 1u;
      size_t                       bucketCount = 0;
      std::unordered_set<uint64_t> seenKeys;
      seenKeys.reserve(g.occupied);

      for(size_t idx = 0; idx < cap; ++idx) {
        const auto& b = g.table[idx];
        if(b.head == ShadowBodyGrid::Invalid)
          continue;
        ++bucketCount;
        if(!seenKeys.insert(b.key).second) {
          fail("duplicate cell key in open-addressed table");
          return;
          }
        if(g.findBucket(b.key) != idx) {
          fail("bucket key not reachable at its own slot via linear probe (Knuth-R violation)");
          return;
          }
        size_t probe = static_cast<size_t>(ShadowBodyGrid::hashKey(b.key)) & mask;
        size_t steps = 0;
        while(probe != idx) {
          if(g.table[probe].head == ShadowBodyGrid::Invalid) {
            fail("Invalid hole along probe chain before bucket");
            return;
            }
          probe = (probe + 1u) & mask;
          if(++steps > cap) {
            fail("probe loop exceeded table capacity");
            return;
            }
          }

        uint32_t prev     = ShadowBodyGrid::Invalid;
        uint32_t cur      = b.head;
        size_t   chainLen = 0;
        while(cur != ShadowBodyGrid::Invalid) {
          if(static_cast<size_t>(cur) >= g.nodes.size()) {
            fail("node index in cell chain out of range");
            return;
            }
          if(seenNode[cur] != 0u) {
            fail("node visited more than once across cell lists");
            return;
            }
          const auto& node = g.nodes[cur];
          if(node.cellKey != b.key) {
            fail("GridNode::cellKey disagrees with CellBucket::key");
            return;
            }
          if(node.cellPrev != prev) {
            fail("doubly-linked cellPrev pointer mismatch");
            return;
            }
          if(static_cast<size_t>(node.bodySlot) >= g.records.size()) {
            fail("GridNode::bodySlot out of range");
            return;
            }
          seenNode[cur] = 1u;
          ++visitedCellNodes;
          ++chainLen;
          if(chainLen > g.nodes.size()) {
            fail("cell chain cycle detected");
            return;
            }
          prev = cur;
          cur  = node.cellNext;
          }
        }
      if(bucketCount != g.occupied) {
        fail("actual non-empty bucket count != occupied");
        return;
        }
      }

    // Walk freeHead pool and verify partition of nodes = active cell nodes + free nodes.
    size_t   freeNodes = 0;
    uint32_t freeCur   = g.freeHead;
    while(freeCur != ShadowBodyGrid::Invalid) {
      if(static_cast<size_t>(freeCur) >= g.nodes.size()) {
        fail("freeHead node index out of range");
        return;
        }
      if(seenNode[freeCur] != 0u) {
        fail("node appears in both cell list and free list (or cycle in free list)");
        return;
        }
      seenNode[freeCur] = 2u;
      ++freeNodes;
      if(freeNodes > g.nodes.size()) {
        fail("free list cycle detected");
        return;
        }
      freeCur = g.nodes[freeCur].bodyNext;
      }
    if(visitedCellNodes + freeNodes != g.nodes.size()) {
      fail("leaked nodes not reachable from buckets or freeHead");
      return;
      }

    // Walk overflowSlots bijection.
    std::vector<uint8_t> seenOverflowBody(g.records.size(), 0u);
    for(size_t ovIdx = 0; ovIdx < g.overflowSlots.size(); ++ovIdx) {
      const uint32_t bodySlot = g.overflowSlots[ovIdx];
      if(static_cast<size_t>(bodySlot) >= g.records.size()) {
        fail("overflowSlots entry out of range");
        return;
        }
      if(seenOverflowBody[bodySlot] != 0u) {
        fail("duplicate body slot in overflowSlots");
        return;
        }
      seenOverflowBody[bodySlot] = 1u;
      const auto& rec            = g.records[bodySlot];
      if(!rec.span.valid || !rec.span.overflow || rec.overflowSlot != static_cast<uint32_t>(ovIdx)) {
        fail("overflowSlots bijection mismatch with BodyRecord");
        return;
        }
      }

    // Walk bodyNext chains for every record and check exact cell span coverage.
    size_t bodyNodesTotal = 0;
    for(size_t s = 0; s < g.records.size(); ++s) {
      const auto& rec = g.records[s];
      if(!rec.span.valid) {
        if(rec.gridHead != ShadowBodyGrid::Invalid || rec.overflowSlot != ShadowBodyGrid::Invalid) {
          fail("invalid span record must have Invalid gridHead and overflowSlot");
          return;
          }
        continue;
        }
      if(rec.span.overflow) {
        if(rec.gridHead != ShadowBodyGrid::Invalid ||
           static_cast<size_t>(rec.overflowSlot) >= g.overflowSlots.size() ||
           g.overflowSlots[rec.overflowSlot] != static_cast<uint32_t>(s)) {
          fail("overflow record must have Invalid gridHead and valid overflowSlots back-pointer");
          return;
          }
        continue;
        }
      if(rec.overflowSlot != ShadowBodyGrid::Invalid) {
        fail("non-overflow grid record must have Invalid overflowSlot");
        return;
        }
      const int64_t expectedCells =
          static_cast<int64_t>(rec.span.x1 - rec.span.x0 + 1) *
          static_cast<int64_t>(rec.span.z1 - rec.span.z0 + 1);
      std::unordered_set<uint64_t> seenCells;
      seenCells.reserve(static_cast<size_t>(expectedCells));
      uint32_t cur = rec.gridHead;
      while(cur != ShadowBodyGrid::Invalid) {
        if(static_cast<size_t>(cur) >= g.nodes.size() || seenNode[cur] != 1u) {
          fail("bodyNext points to invalid or unlinked node");
          return;
          }
        const auto& node = g.nodes[cur];
        if(node.bodySlot != static_cast<uint32_t>(s)) {
          fail("bodyNext node has wrong bodySlot");
          return;
          }
        const int32_t ix = static_cast<int32_t>(static_cast<uint32_t>(node.cellKey >> 32));
        const int32_t iz = static_cast<int32_t>(static_cast<uint32_t>(node.cellKey & 0xFFFFFFFFu));
        if(ix < rec.span.x0 || ix > rec.span.x1 || iz < rec.span.z0 || iz > rec.span.z1) {
          fail("bodyNext node cellKey outside record CellSpan");
          return;
          }
        if(!seenCells.insert(node.cellKey).second) {
          fail("duplicate cellKey in bodyNext chain");
          return;
          }
        ++bodyNodesTotal;
        if(bodyNodesTotal > visitedCellNodes) {
          fail("bodyNext chains exceed active cell nodes");
          return;
          }
        cur = node.bodyNext;
        }
      if(static_cast<int64_t>(seenCells.size()) != expectedCells) {
        fail("bodyNext chain does not cover every cell of BodyRecord::span");
        return;
        }
      }
    if(bodyNodesTotal != visitedCellNodes) {
      fail("sum of bodyNext nodes != visitedCellNodes");
      return;
      }
    }
  };

namespace {

// ============================================================================
// Part 1: ShadowBodyGrid Brute-Force Oracle, Edge Cases, Fuzz & Zero-Alloc
// ============================================================================

struct BoxBounds final {
  float minX = 1.f, minY = 1.f, minZ = 1.f;
  float maxX = -1.f, maxY = -1.f, maxZ = -1.f;

  JPH::AABox toAABox() const noexcept {
    return JPH::AABox(JPH::Vec3(minX, minY, minZ), JPH::Vec3(maxX, maxY, maxZ));
    }

  bool overlaps(const BoxBounds& o) const noexcept {
    if(!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(minZ) ||
       !std::isfinite(maxX) || !std::isfinite(maxY) || !std::isfinite(maxZ) ||
       !std::isfinite(o.minX) || !std::isfinite(o.minY) || !std::isfinite(o.minZ) ||
       !std::isfinite(o.maxX) || !std::isfinite(o.maxY) || !std::isfinite(o.maxZ))
      return false;
    if(minX > maxX || minY > maxY || minZ > maxZ ||
       o.minX > o.maxX || o.minY > o.maxY || o.minZ > o.maxZ)
      return false;
    return minX <= o.maxX && maxX >= o.minX &&
           minY <= o.maxY && maxY >= o.minY &&
           minZ <= o.maxZ && maxZ >= o.minZ;
    }
  };

class BaselineShadowBodyGrid final {
  public:
    void addEmpty() {
      records.push_back(ShadowBodyGrid::CellSpan{});
      boxes.push_back(BoxBounds{});
      }

    bool update(size_t slot, const BoxBounds& b) {
      boxes[slot] = b;
      const auto next = ShadowBodyGrid::computeSpan(b.minX, b.minY, b.minZ, b.maxX, b.maxY, b.maxZ);
      if(next == records[slot])
        return false;
      records[slot] = next;
      return true;
      }

    void eraseSwap(size_t slot) {
      records[slot] = records.back();
      boxes[slot]   = boxes.back();
      records.pop_back();
      boxes.pop_back();
      }

    template<class Accept>
    bool query(const BoxBounds& q, std::vector<size_t>& out, Accept&& accept) const {
      out.clear();
      if(!std::isfinite(q.minX) || !std::isfinite(q.minY) || !std::isfinite(q.minZ) ||
         !std::isfinite(q.maxX) || !std::isfinite(q.maxY) || !std::isfinite(q.maxZ))
        return true;
      if(q.minX > q.maxX || q.minY > q.maxY || q.minZ > q.maxZ)
        return true;
      if(records.empty())
        return true;
      bool anyValid = false;
      for(const auto& r : records) {
        if(r.valid) {
          anyValid = true;
          break;
          }
        }
      if(!anyValid)
        return true;
      if(q.minX < -ShadowBodyGrid::CoordLimitM || q.maxX > ShadowBodyGrid::CoordLimitM ||
         q.minZ < -ShadowBodyGrid::CoordLimitM || q.maxZ > ShadowBodyGrid::CoordLimitM)
        return false;
      const int64_t x0 = static_cast<int64_t>(std::floor(static_cast<double>(q.minX) * 0.5));
      const int64_t x1 = static_cast<int64_t>(std::floor(static_cast<double>(q.maxX) * 0.5));
      const int64_t z0 = static_cast<int64_t>(std::floor(static_cast<double>(q.minZ) * 0.5));
      const int64_t z1 = static_cast<int64_t>(std::floor(static_cast<double>(q.maxZ) * 0.5));
      const int64_t nx = x1 - x0 + 1;
      const int64_t nz = z1 - z0 + 1;
      if(nx <= 0 || nz <= 0 || nx > ShadowBodyGrid::MaxQueryCells || nz > ShadowBodyGrid::MaxQueryCells)
        return false;
      const int64_t cellCount = nx * nz;
      if(cellCount > ShadowBodyGrid::MaxQueryCells || static_cast<size_t>(cellCount) > records.size())
        return false;

      const int32_t ix0 = static_cast<int32_t>(x0);
      const int32_t ix1 = static_cast<int32_t>(x1);
      const int32_t iz0 = static_cast<int32_t>(z0);
      const int32_t iz1 = static_cast<int32_t>(z1);
      for(size_t s = 0; s < records.size(); ++s) {
        const auto& r = records[s];
        if(!r.valid)
          continue;
        const bool spanHit = r.overflow || (r.x0 <= ix1 && r.x1 >= ix0 && r.z0 <= iz1 && r.z1 >= iz0);
        if(spanHit && accept(s))
          out.push_back(s);
        }
      return true;
      }

    size_t size() const noexcept { return records.size(); }
    const BoxBounds& box(size_t s) const noexcept { return boxes[s]; }

  private:
    std::vector<ShadowBodyGrid::CellSpan> records;
    std::vector<BoxBounds>                boxes;
  };

template<class Accept>
void checkGridQueryParity(const ShadowBodyGrid& fast, const BaselineShadowBodyGrid& base,
                          const BoxBounds& q, std::vector<size_t>& outF, std::vector<size_t>& outB,
                          Accept&& accept) {
  uint64_t   probes  = 0;
  const bool fastOk  = fast.query(q.minX, q.minY, q.minZ, q.maxX, q.maxY, q.maxZ, outF, accept, &probes);
  const bool baseOk  = base.query(q, outB, accept);
  CHECK(fastOk == baseOk);
  if(fastOk) {
    std::sort(outF.begin(), outF.end());
    std::sort(outB.begin(), outB.end());
    CHECK(outF == outB);
    // Every returned slot must be unique (no multi-cell duplicates).
    for(size_t i = 1; i < outF.size(); ++i)
      CHECK(outF[i - 1] < outF[i]);
    // Every body whose exact float AABB overlaps `q` and passes `accept` must be in `outF`.
    for(size_t s = 0; s < base.size(); ++s) {
      if(base.box(s).overlaps(q) && accept(s))
        CHECK(std::binary_search(outF.begin(), outF.end(), s));
      }
    }
  }

void testShadowGridBoundariesAndFallbacks() {
  ShadowBodyGrid         fast;
  BaselineShadowBodyGrid base;
  std::vector<size_t>    outF, outB;
  auto                   acceptAll = [](size_t) { return true; };

  ShadowBodyGridContractAccess::verifyInvariants(fast, "grid-initial-empty");
  CHECK(fast.size() == 0);
  CHECK(fast.occupiedCells() == 0);
  CHECK(fast.tableCapacity() == 0);

  // Empty grid query and non-finite / inverted query bounds must return true with 0 allocs.
  const float nanV = std::numeric_limits<float>::quiet_NaN();
  const float infV = std::numeric_limits<float>::infinity();
  if(kAllocCountingEnabled) {
    ScopedAllocCounter ac;
    checkGridQueryParity(fast, base, {-10.f, -10.f, -10.f, 10.f, 10.f, 10.f}, outF, outB, acceptAll);
    checkGridQueryParity(fast, base, {nanV, 0.f, 0.f, 1.f, 1.f, 1.f}, outF, outB, acceptAll);
    checkGridQueryParity(fast, base, {5.f, 0.f, 0.f, 1.f, 1.f, 1.f}, outF, outB, acceptAll);
    CHECK(ac.count() == 0);
    }

  // Empty/inverted/NaN/Inf body bounds must stay invalid and never enter table or overflow.
  const BoxBounds invalidBoxes[] = {
    {1.f, 1.f, 1.f, -1.f, -1.f, -1.f},
    {nanV, 0.f, 0.f, 1.f, 1.f, 1.f},
    {0.f, 0.f, 0.f, infV, 1.f, 1.f},
    {0.f, -infV, 0.f, 1.f, 1.f, 1.f},
    {0.f, 2.f, 0.f, 1.f, 1.f, 1.f},
    {0.f, 0.f, 2.f, 1.f, 1.f, 1.f},
    };
  for(size_t i = 0; i < std::size(invalidBoxes); ++i) {
    fast.addEmpty();
    base.addEmpty();
    CHECK(!fast.update(i, invalidBoxes[i].toAABox()));
    CHECK(!base.update(i, invalidBoxes[i]));
    ShadowBodyGridContractAccess::verifyInvariants(fast, "invalid-body-bounds");
    }
  CHECK(fast.occupiedCells() == 0);
  CHECK(fast.overflowCount() == 0);

  // Boundary coordinates at +/-2.0 m cell edges (touching boxes must share cells).
  const BoxBounds validBoxes[] = {
    {-4.0f, 0.f, -4.0f, -2.0f, 2.f, -2.0f},   // touches -2.0f
    {-2.0f, 0.f, -2.0f, -0.001f, 2.f, -0.001f},
    {0.0f, 0.f, 0.0f, 1.999f, 2.f, 1.999f},
    {2.0f, 0.f, 2.0f, 3.999f, 2.f, 3.999f},   // touches 2.0f
    {-0.1f, 0.f, -0.1f, 2.1f, 2.f, 2.1f},     // multi-cell 2x2
    };
  for(size_t i = 0; i < std::size(validBoxes); ++i) {
    const size_t slot = fast.size();
    fast.addEmpty();
    base.addEmpty();
    CHECK(fast.update(slot, validBoxes[i].toAABox()));
    CHECK(base.update(slot, validBoxes[i]));
    ShadowBodyGridContractAccess::verifyInvariants(fast, "boundary-body-insert");
    }

  // Query touching -2.0 and +2.0 exact boundaries.
  const BoxBounds boundaryQueries[] = {
    {-2.0f, 0.f, -2.0f, -2.0f, 1.f, -2.0f},
    {2.0f, 0.f, 2.0f, 2.0f, 1.f, 2.0f},
    {1.999f, 0.f, 1.999f, 2.0f, 1.f, 2.0f},
    {-2.001f, 0.f, -2.001f, -2.0f, 1.f, -2.0f},
    {-0.5f, 0.f, -0.5f, 2.5f, 2.f, 2.5f},
    {nanV, 0.f, 0.f, 1.f, 1.f, 1.f},
    {10.f, 0.f, 0.f, 5.f, 1.f, 1.f},
    };
  for(const auto& q : boundaryQueries)
    checkGridQueryParity(fast, base, q, outF, outB, acceptAll);

  // Oversized body (> MaxBodyCells = 64 -> 11x11 = 121 cells) and extreme coord (> CoordLimitM) -> overflowSlots.
  const size_t ov1 = fast.size();
  fast.addEmpty();
  base.addEmpty();
  CHECK(fast.update(ov1, BoxBounds{0.f, 0.f, 0.f, 20.f, 2.f, 20.f}.toAABox()));
  CHECK(base.update(ov1, BoxBounds{0.f, 0.f, 0.f, 20.f, 2.f, 20.f}));
  CHECK(fast.overflowCount() == 1);
  ShadowBodyGridContractAccess::verifyInvariants(fast, "overflow-large-span");

  const size_t ov2 = fast.size();
  fast.addEmpty();
  base.addEmpty();
  CHECK(fast.update(ov2, BoxBounds{1.5e7f, 0.f, 0.f, 1.5e7f + 1.f, 2.f, 1.f}.toAABox()));
  CHECK(base.update(ov2, BoxBounds{1.5e7f, 0.f, 0.f, 1.5e7f + 1.f, 2.f, 1.f}));
  CHECK(fast.overflowCount() == 2);
  ShadowBodyGridContractAccess::verifyInvariants(fast, "overflow-coord-limit");

  // Querying near (0,0) still returns overflow slots, and filters via accept predicate.
  checkGridQueryParity(fast, base, {-1.f, 0.f, -1.f, 1.f, 2.f, 1.f}, outF, outB, acceptAll);
  checkGridQueryParity(fast, base, {-1.f, 0.f, -1.f, 1.f, 2.f, 1.f}, outF, outB,
                       [](size_t s) { return (s & 1u) == 0u; });

  // Oversized query (> MaxQueryCells = 256) and nx*nz > records.size() must return false.
  CHECK(!fast.query(-100.f, 0.f, -100.f, 100.f, 2.f, 100.f, outF, acceptAll));
  CHECK(!fast.query(-1.5e7f, 0.f, 0.f, -1.5e7f + 1.f, 2.f, 1.f, outF, acceptAll));
  CHECK(!fast.query(0.f, 0.f, 0.f, 10.f, 2.f, 10.f, outF, acceptAll)); // 6x6=36 > 13 records

  // Query stamp wraparound at UINT32_MAX - 1.
  ShadowBodyGridContractAccess::setQueryStamp(fast, UINT32_MAX - 1u);
  for(int w = 0; w < 5; ++w)
    checkGridQueryParity(fast, base, {-1.f, 0.f, -1.f, 1.f, 2.f, 1.f}, outF, outB, acceptAll);
  ShadowBodyGridContractAccess::verifyInvariants(fast, "query-stamp-wrap");

  // Drain all elements including overflow & invalid records down to empty.
  while(fast.size() > 0) {
    fast.eraseSwap(0);
    base.eraseSwap(0);
    ShadowBodyGridContractAccess::verifyInvariants(fast, "drain-grid");
    }
  CHECK(fast.occupiedCells() == 0);
  CHECK(fast.overflowCount() == 0);
  }

void testShadowGridEraseSwapTopologies() {
  std::vector<size_t> outF, outB;
  auto                acceptAll = [](size_t) { return true; };

  // 1. Sole element.
  {
    ShadowBodyGrid         fast;
    BaselineShadowBodyGrid base;
    fast.addEmpty();
    base.addEmpty();
    fast.update(0, BoxBounds{0.5f, 0.f, 0.5f, 1.5f, 2.f, 1.5f}.toAABox());
    base.update(0, BoxBounds{0.5f, 0.f, 0.5f, 1.5f, 2.f, 1.5f});
    fast.eraseSwap(0);
    base.eraseSwap(0);
    ShadowBodyGridContractAccess::verifyInvariants(fast, "erase-sole");
    checkGridQueryParity(fast, base, {0.f, 0.f, 0.f, 2.f, 2.f, 2.f}, outF, outB, acceptAll);
  }

  // 2. Same-cell chains (head -> last -> s, head -> s -> last, head -> mid -> tail) for 4 elements.
  for(size_t eraseIdx = 0; eraseIdx < 4; ++eraseIdx) {
    ShadowBodyGrid         fast;
    BaselineShadowBodyGrid base;
    for(size_t i = 0; i < 4; ++i) {
      fast.addEmpty();
      base.addEmpty();
      const BoxBounds b{0.2f + 0.05f * static_cast<float>(i), 0.f, 0.2f, 1.0f, 2.f, 1.0f};
      fast.update(i, b.toAABox());
      base.update(i, b);
      }
    fast.eraseSwap(eraseIdx);
    base.eraseSwap(eraseIdx);
    ShadowBodyGridContractAccess::verifyInvariants(fast, "erase-same-cell-4");
    checkGridQueryParity(fast, base, {0.f, 0.f, 0.f, 1.5f, 2.f, 1.5f}, outF, outB, acceptAll);
    }

  // 3. Multi-cell cross-cell eraseSwap topologies + overflow/invalid swap permutations.
  {
    ShadowBodyGrid         fast;
    BaselineShadowBodyGrid base;
    const BoxBounds        boxes[] = {
      {0.1f, 0.f, 0.1f, 2.5f, 2.f, 2.5f},   // 0: 2x2 cells (0..1, 0..1)
      {0.2f, 0.f, 0.2f, 0.8f, 2.f, 0.8f},   // 1: 1x1 cell (0, 0)
      {1.f, 0.f, 1.f, -1.f, -1.f, -1.f},    // 2: invalid
      {0.f, 0.f, 0.f, 20.f, 2.f, 20.f},     // 3: overflow
      {2.2f, 0.f, 2.2f, 5.5f, 2.f, 5.5f},   // 4: 2x2 cells (1..2, 1..2)
      {10.f, 0.f, 10.f, 30.f, 2.f, 30.f},   // 5: overflow (last)
      };
    for(size_t i = 0; i < std::size(boxes); ++i) {
      fast.addEmpty();
      base.addEmpty();
      fast.update(i, boxes[i].toAABox());
      base.update(i, boxes[i]);
      }
    // Erase overflow slot 3 when last=5 is also overflow.
    fast.eraseSwap(3);
    base.eraseSwap(3);
    ShadowBodyGridContractAccess::verifyInvariants(fast, "erase-ov-with-ov-last");
    // Erase multi-cell slot 0 when last=4 is multi-cell.
    fast.eraseSwap(0);
    base.eraseSwap(0);
    ShadowBodyGridContractAccess::verifyInvariants(fast, "erase-grid-with-grid-last");
    // Erase invalid slot 2 when last=3 is overflow.
    fast.eraseSwap(2);
    base.eraseSwap(2);
    ShadowBodyGridContractAccess::verifyInvariants(fast, "erase-invalid-with-ov-last");
    // Erase overflow slot 2 when last=2 (tail).
    fast.eraseSwap(2);
    base.eraseSwap(2);
    ShadowBodyGridContractAccess::verifyInvariants(fast, "erase-ov-tail");
    checkGridQueryParity(fast, base, {0.f, 0.f, 0.f, 6.f, 2.f, 6.f}, outF, outB, acceptAll);
  }
  }

void testShadowGridDifferentialFuzz10k() {
  ShadowBodyGrid         fast;
  BaselineShadowBodyGrid base;
  std::mt19937           rng(0x2671F022u);
  std::uniform_real_distribution<float> centerDist(-35.f, 35.f);
  std::uniform_real_distribution<float> halfDist(0.05f, 3.2f);
  std::uniform_real_distribution<float> bigHalfDist(8.f, 14.f);
  std::vector<size_t> outF, outB;

  auto makeBox = [&](uint32_t kind) -> BoxBounds {
    if(kind < 5u)
      return BoxBounds{1.f, 1.f, 1.f, -1.f, -1.f, -1.f}; // inverted/empty
    const float cx = centerDist(rng);
    const float cz = centerDist(rng);
    const float h  = (kind < 10u) ? bigHalfDist(rng) : halfDist(rng);
    return BoxBounds{cx - h, 0.f, cz - h, cx + h, 2.f, cz + h};
    };

  constexpr int kOps = 10000;
  for(int op = 0; op < kOps; ++op) {
    const uint32_t roll = static_cast<uint32_t>(rng() % 100u);
    if(fast.size() == 0 || (roll < 30u && fast.size() < 320u)) {
      const size_t    s = fast.size();
      const BoxBounds b = makeBox(static_cast<uint32_t>(rng() % 100u));
      fast.addEmpty();
      base.addEmpty();
      const bool uf = fast.update(s, b.toAABox());
      const bool ub = base.update(s, b);
      CHECK(uf == ub);
      } else if(roll < 62u) {
      const size_t s = static_cast<size_t>(rng() % fast.size());
      BoxBounds    b = makeBox(static_cast<uint32_t>(rng() % 100u));
      if((rng() % 3u) == 0u) {
        // Frequent tiny perturbation inside the same cell span.
        b = base.box(s);
        b.minX += 0.01f;
        b.maxX += 0.01f;
        }
      const bool uf = fast.update(s, b.toAABox());
      const bool ub = base.update(s, b);
      CHECK(uf == ub);
      } else if(roll < 80u) {
      const size_t s = static_cast<size_t>(rng() % fast.size());
      fast.eraseSwap(s);
      base.eraseSwap(s);
      } else {
      const float     cx = centerDist(rng);
      const float     cz = centerDist(rng);
      const float     h  = halfDist(rng) * 2.f;
      const BoxBounds q{cx - h, -1.f, cz - h, cx + h, 3.f, cz + h};
      const uint32_t  filterSeed = static_cast<uint32_t>(rng());
      auto            accept     = [filterSeed](size_t s) {
        return ((static_cast<uint32_t>(s) ^ filterSeed) & 3u) != 0u;
        };
      checkGridQueryParity(fast, base, q, outF, outB, accept);
      }
    if((op & 511) == 511)
      ShadowBodyGridContractAccess::verifyInvariants(fast, "fuzz-checkpoint");
    }
  ShadowBodyGridContractAccess::verifyInvariants(fast, "fuzz-final");
  }

void testShadowGridZeroAllocSteadyState() {
  if(!kAllocCountingEnabled)
    return;
  ShadowBodyGrid      grid;
  std::vector<size_t> out;
  out.reserve(256);

  // Warm up 1 overflow body (slot 0) + 64 bodies across a 4x4 grid of 2m cells (0..8m) at slots 1..64.
  grid.addEmpty();
  grid.update(0, BoxBounds{0.f, 0.f, 0.f, 20.f, 2.f, 20.f}.toAABox());
  for(size_t i = 1; i <= 64; ++i) {
    const size_t k = i - 1;
    grid.addEmpty();
    const float x = static_cast<float>(k % 4u) * 2.0f + 0.5f;
    const float z = static_cast<float>((k / 4u) % 4u) * 2.0f + 0.5f;
    grid.update(i, BoxBounds{x, 0.f, z, x + 0.4f, 1.8f, z + 0.4f}.toAABox());
    }

  // Move several bodies to a second cell once and back so freeHead & all cell buckets are warm.
  for(size_t i = 1; i <= 16; ++i) {
    const size_t k = i - 1;
    const float  x = static_cast<float>(k % 4u) * 2.0f + 0.5f;
    const float  z = static_cast<float>((k / 4u) % 4u) * 2.0f + 0.5f;
    grid.update(i, BoxBounds{x + 2.0f, 0.f, z, x + 2.4f, 1.8f, z + 0.4f}.toAABox());
    grid.update(i, BoxBounds{x, 0.f, z, x + 0.4f, 1.8f, z + 0.4f}.toAABox());
    }

  ScopedAllocCounter ac;
  // 1. Same-cell updates must do 0 allocations (and return false).
  for(size_t i = 1; i <= 64; ++i) {
    const size_t k = i - 1;
    const float  x = static_cast<float>(k % 4u) * 2.0f + 0.6f;
    const float  z = static_cast<float>((k / 4u) % 4u) * 2.0f + 0.6f;
    CHECK(!grid.update(i, BoxBounds{x, 0.f, z, x + 0.3f, 1.8f, z + 0.3f}.toAABox()));
    }
  // 2. Cross-cell updates into warm buckets using freeHead nodes must do 0 allocations.
  for(int rep = 0; rep < 20; ++rep) {
    const float ox = (rep % 2 == 0) ? 2.0f : 0.0f;
    CHECK(grid.update(1, BoxBounds{0.5f + ox, 0.f, 0.5f, 0.9f + ox, 1.8f, 0.9f}.toAABox()));
    }
  // 3. eraseSwap + addEmpty + update within reserved capacities must do 0 allocations.
  for(int rep = 0; rep < 20; ++rep) {
    grid.eraseSwap(10);
    grid.addEmpty();
    CHECK(grid.update(64, BoxBounds{2.5f, 0.f, 2.5f, 2.9f, 1.8f, 2.9f}.toAABox()));
    }
  // 4. Repeated queries must do 0 allocations.
  for(int rep = 0; rep < 50; ++rep) {
    uint64_t visits = 0;
    CHECK(grid.query(0.f, 0.f, 0.f, 7.9f, 2.f, 7.9f, out, [](size_t) { return true; }, &visits));
    CHECK(out.size() == 65);
    }
  CHECK(ac.count() == 0);
  ShadowBodyGridContractAccess::verifyInvariants(grid, "zero-alloc-steady-state");
  }

// ============================================================================
// Part 2: Verbatim Brute-Force CollisionWorld Shadow Oracle & Bitwise Parity
// ============================================================================

struct RefBladePose final {
  JPH::Vec3 center;
  JPH::Vec3 edge;
  JPH::Quat rotation;
  float     halfLength = 0.f;
  float     radius     = 0.f;
  };

RefBladePose refBladePose(const MeleeBladeSegment& segment) {
  const auto from = CollisionWorld::toMeters(segment.from);
  const auto to   = CollisionWorld::toMeters(segment.to);
  const auto axis = to - from;
  return RefBladePose{
      (from + to) * 0.5f,
      JPH::Vec3(segment.edgeNormal.x, segment.edgeNormal.y, segment.edgeNormal.z),
      JPH::Quat::sFromTo(JPH::Vec3::sAxisY(), axis.NormalizedOr(JPH::Vec3::sAxisY())),
      axis.Length() * 0.5f,
      segment.radiusCm * 0.01f};
  }

RefBladePose refBladePoseAt(const RefBladePose& from, const RefBladePose& to, float t) {
  const auto  delta    = JPH::Quat::sFromTo(from.rotation * JPH::Vec3::sAxisY(), to.rotation * JPH::Vec3::sAxisY());
  const auto  rotation = JPH::Quat::sIdentity().SLERP(delta, t) * from.rotation;
  const float length   = from.halfLength + (to.halfLength - from.halfLength) * t;
  const auto  a        = from.center - from.rotation * JPH::Vec3(0, from.halfLength, 0);
  const auto  b        = to.center - to.rotation * JPH::Vec3(0, to.halfLength, 0);
  return RefBladePose{
      a + (b - a) * t + rotation * JPH::Vec3(0, length, 0),
      from.edge + (to.edge - from.edge) * t,
      rotation,
      length,
      from.radius + (to.radius - from.radius) * t};
  }

class ReferenceShadowWorld final {
  public:
    struct ShadowBody final {
      Npc*                          owner = nullptr;
      std::vector<MeleeBodyCapsule> capsules;
      JPH::AABox                    bounds;
      uint64_t                      serial = 0;
      };

    struct ShadowBlade final {
      const Npc*                     owner          = nullptr;
      uint64_t                       swing          = 0;
      bool                           blocked        = false;
      bool                           groundRecorded = false;
      float                          walkableCos    = 0.7f;
      double                         poseTimeMs     = 0.0;
      double                         targetTimeMs   = 0.0;
      double                         activeBeginMs  = 0.0;
      double                         activeEndMs    = 0.0;
      Tempest::Vec3                  forward;
      MeleeImpact::Weapon            weapon         = MeleeImpact::Weapon::OneHand;
      std::vector<MeleeBladeSegment> pose, target;
      std::vector<Npc*>              hit;
      std::vector<JPH::BodyID>       hitItems;
      std::vector<MeleeBladeContact> contacts;
      };

    void updateShadowBody(Npc* owner, const std::vector<MeleeBodyCapsule>& capsules) {
      MeleeShadowBody body;
      body.capsules = capsules;
      CollisionWorld::boundShadowBody(body);
      updateShadowBody(owner, body);
      }

    void updateShadowBody(Npc* owner, const MeleeShadowBody& body) {
      auto it = std::find_if(bodies.begin(), bodies.end(),
                             [owner](const auto& item) { return item.owner == owner; });
      if(it == bodies.end()) {
        bodies.push_back({owner, {}, {}, 0});
        it = bodies.end() - 1;
        }
      if(body.serial != 0 && it->serial == body.serial)
        return;
      it->capsules = body.capsules;
      it->bounds   = JPH::AABox(JPH::Vec3(body.boundsMin.x, body.boundsMin.y, body.boundsMin.z),
                                JPH::Vec3(body.boundsMax.x, body.boundsMax.y, body.boundsMax.z));
      it->serial   = body.serial;
      }

    void removeShadowBody(const Npc* owner) {
      const auto it = std::find_if(bodies.begin(), bodies.end(),
                                   [owner](const auto& item) { return item.owner == owner; });
      if(it != bodies.end())
        bodies.erase(it);
      for(auto& blade : blades) {
        std::erase(blade.hit, owner);
        std::erase_if(blade.contacts, [owner](const auto& c) { return c.npc == owner; });
        }
      }

    bool shadowBody(const Npc* owner, MeleeShadowBody& out) const {
      const auto it = std::find_if(bodies.begin(), bodies.end(),
                                   [owner](const auto& item) { return item.owner == owner; });
      if(it == bodies.end())
        return false;
      out.capsules  = it->capsules;
      out.boundsMin = {it->bounds.mMin.GetX(), it->bounds.mMin.GetY(), it->bounds.mMin.GetZ()};
      out.boundsMax = {it->bounds.mMax.GetX(), it->bounds.mMax.GetY(), it->bounds.mMax.GetZ()};
      out.valid     = true;
      return true;
      }

    std::vector<std::pair<const Npc*, MeleeShadowBody>> shadowBodies() const {
      std::vector<std::pair<const Npc*, MeleeShadowBody>> out;
      out.reserve(bodies.size());
      for(const auto& b : bodies) {
        MeleeShadowBody item;
        item.capsules  = b.capsules;
        item.boundsMin = {b.bounds.mMin.GetX(), b.bounds.mMin.GetY(), b.bounds.mMin.GetZ()};
        item.boundsMax = {b.bounds.mMax.GetX(), b.bounds.mMax.GetY(), b.bounds.mMax.GetZ()};
        item.valid     = true;
        out.emplace_back(b.owner, std::move(item));
        }
      return out;
      }

    void updateShadowBlade(const Npc* owner, uint64_t swingId,
                           const std::vector<MeleeBladeSegment>& segments, uint64_t timeMs,
                           double activeBeginMs, double activeEndMs, float walkableCos = 0.7f,
                           Tempest::Vec3 forward = {},
                           MeleeImpact::Weapon weapon = MeleeImpact::Weapon::OneHand) {
      auto it = std::find_if(blades.begin(), blades.end(),
                             [owner](const auto& b) { return b.owner == owner; });
      if(it == blades.end()) {
        ShadowBlade blade;
        blade.owner      = owner;
        blade.swing      = swingId;
        blade.pose       = segments;
        blade.poseTimeMs = static_cast<double>(timeMs);
        blades.push_back(std::move(blade));
        it = blades.end() - 1;
        }
      if(it->swing != swingId) {
        it->swing          = swingId;
        it->blocked        = false;
        it->groundRecorded = false;
        it->hit.clear();
        it->hitItems.clear();
        it->contacts.clear();
        }
      if(it->pose.size() != segments.size() || static_cast<double>(timeMs) <= it->poseTimeMs) {
        it->pose       = segments;
        it->poseTimeMs = static_cast<double>(timeMs);
        }
      it->target        = segments;
      it->targetTimeMs  = static_cast<double>(timeMs);
      it->activeBeginMs = activeBeginMs;
      it->activeEndMs   = activeEndMs;
      it->forward       = forward;
      it->weapon        = weapon;
      it->walkableCos   = walkableCos;
      }

    std::vector<MeleeBladeContact> takeShadowBladeContacts(const Npc* owner) {
      const auto it = std::find_if(blades.begin(), blades.end(),
                                   [owner](const auto& b) { return b.owner == owner; });
      if(it != blades.end()) {
        std::vector<MeleeBladeContact> result;
        result.swap(it->contacts);
        return result;
        }
      return {};
      }

    void removeShadowBlade(const Npc* owner) {
      const auto it = std::find_if(blades.begin(), blades.end(),
                                   [owner](const auto& b) { return b.owner == owner; });
      if(it != blades.end())
        blades.erase(it);
      }

    void stepShadowBlades(const JPH::PhysicsSystem& system, uint64_t simulationStep, float fraction) {
      if(blades.empty())
        return;
      constexpr uint32_t mask = (1u << DynamicWorld::C_Landscape) | (1u << DynamicWorld::C_Object) |
                                (1u << DynamicWorld::C_Item) | (1u << DynamicWorld::C_MovableVob) |
                                DynamicWorld::fragmentMask;
      const CollisionWorldInternal::QueryLayerFilter      layers(mask);
      const CollisionWorldInternal::QueryBroadPhaseFilter broad(mask);
      JPH::ShapeCastSettings                              settings;
      settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
      settings.mReturnDeepestPoint = true;
      settings.mActiveEdgeMode     = JPH::EActiveEdgeMode::CollideWithAll;
      const auto& query            = system.GetNarrowPhaseQuery();
      auto        endpoints        = [](const RefBladePose& value, float bladeFraction) {
        return value.center + value.rotation * JPH::Vec3(0, (2.f * bladeFraction - 1.f) * value.halfLength, 0);
        };

      for(auto& blade : blades) {
        struct TimedContact final {
          float             time = 0.f;
          MeleeBladeContact contact;
          JPH::BodyID       item;
          JPH::Vec3         impulse  = JPH::Vec3::sZero();
          bool              itemOnly = false;
          };
        std::vector<TimedContact> contacts;
        const double endTime  = blade.poseTimeMs + (blade.targetTimeMs - blade.poseTimeMs) * static_cast<double>(fraction);
        const double duration = endTime - blade.poseTimeMs;
        const float  first    = duration > 0 ? static_cast<float>(std::clamp((blade.activeBeginMs - blade.poseTimeMs) / duration, 0., 1.)) : 0.f;
        const float  last     = duration > 0 ? static_cast<float>(std::clamp((blade.activeEndMs - blade.poseTimeMs) / duration, 0., 1.)) : 0.f;
        const float  seconds  = static_cast<float>(duration * 0.001) * (last - first);

        for(size_t capsule = 0; capsule < blade.pose.size(); ++capsule) {
          const auto previous = refBladePose(blade.pose[capsule]);
          const auto target   = refBladePose(blade.target[capsule]);
          const auto current  = refBladePoseAt(previous, target, fraction);
          if(last > first && !blade.blocked) {
            const auto  start        = refBladePoseAt(previous, current, first);
            const auto  end          = refBladePoseAt(previous, current, last);
            const float angle        = 2.f * std::acos(std::clamp(std::abs(start.rotation.Dot(end.rotation)), 0.f, 1.f));
            const int   subdivisions = std::max(1, static_cast<int>(std::ceil(angle / (5.f * JPH::JPH_PI / 180.f))));
            for(int sub = 0; sub < subdivisions; ++sub) {
              const float t0         = static_cast<float>(sub) / static_cast<float>(subdivisions);
              const float t1         = static_cast<float>(sub + 1) / static_cast<float>(subdivisions);
              const auto  from       = refBladePoseAt(start, end, t0);
              const auto  to         = refBladePoseAt(start, end, t1);
              const auto  middle     = refBladePoseAt(start, end, (t0 + t1) * 0.5f);
              const float halfLength = std::max(from.halfLength, to.halfLength);
              const float halfAngle  = angle / (2.f * static_cast<float>(subdivisions));
              const float radius     = std::max(from.radius, to.radius) + halfLength * (std::sin(halfAngle) + 1.f - std::cos(halfAngle));
              const JPH::CapsuleShape sweep(std::max(halfLength, 0.00001f), radius);
              const auto              transform = JPH::RMat44::sRotationTranslation(middle.rotation, JPH::RVec3(from.center));
              const JPH::RShapeCast   cast(&sweep, JPH::Vec3::sOne(), transform, to.center - from.center);

              auto record = [&](const JPH::ShapeCastResult& hit, JPH::Vec3Arg base, Npc* npc, size_t bone, uint8_t zone) {
                const float local    = std::clamp(hit.mFraction, 0.f, 1.f);
                const float time     = t0 + (t1 - t0) * local;
                const auto  at       = refBladePoseAt(start, end, time);
                const auto  point    = base + hit.mContactPointOn2;
                const auto  axis     = at.rotation * JPH::Vec3::sAxisY();
                const float location = at.halfLength > 0.f ? std::clamp((point - at.center).Dot(axis) / (2.f * at.halfLength) + 0.5f, 0.f, 1.f) : 0.5f;
                const auto  normal   = -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY());
                const auto  edge     = at.edge.NormalizedOr(JPH::Vec3::sAxisY());
                MeleeBladeContact contact;
                contact.npc             = npc;
                contact.bone            = bone;
                contact.zone            = zone;
                contact.point           = CollisionWorld::toCentimeters(point);
                contact.normal          = {normal.GetX(), normal.GetY(), normal.GetZ()};
                contact.bladeFraction   = location;
                const auto velocity     = seconds > 0.f ? (endpoints(to, location) - endpoints(from, location)) * 100.f / (seconds * (t1 - t0)) : JPH::Vec3::sZero();
                contact.velocityCmS     = {velocity.GetX(), velocity.GetY(), velocity.GetZ()};
                contact.speedCmS        = seconds > 0.f ? (endpoints(to, location) - endpoints(from, location)).Length() * 100.f / (seconds * (t1 - t0)) : 0.f;
                contact.surfaceAngleDeg = std::acos(std::clamp(std::abs(edge.Dot(normal)), 0.f, 1.f)) * 180.f / JPH::JPH_PI;
                contact.world           = (npc == nullptr);
                contact.step            = simulationStep;
                contacts.push_back({time, contact});
                };

              JPH::AllHitCollisionCollector<JPH::CastShapeCollector> worldHits;
              query.CastShape(cast, settings, JPH::RVec3(from.center), worldHits, broad, layers);
              for(const auto& hit : worldHits.mHits) {
                JPH::BodyLockRead lock(system.GetBodyLockInterface(), hit.mBodyID2);
                if(!lock.Succeeded())
                  continue;
                const auto& nativeBody = lock.GetBody();
                const auto  layer      = nativeBody.GetObjectLayer();
                const auto  extent     = nativeBody.GetWorldSpaceBounds().GetSize();
                record(hit, from.center, nullptr, size_t(-1), 0);
                auto& contact = contacts.back().contact;
                if((layer == DynamicWorld::C_Item || DynamicWorld::isFragment(layer) || layer == DynamicWorld::C_MovableVob) &&
                   std::max({extent.GetX(), extent.GetY(), extent.GetZ()}) < CollisionWorld::fragmentBlockSize) {
                  contacts.pop_back();
                  continue;
                  }
                const auto normal = nativeBody.GetWorldSpaceSurfaceNormal(
                    hit.mSubShapeID2,
                    JPH::RVec3(contact.point.x * 0.01f, contact.point.y * 0.01f, contact.point.z * 0.01f));
                contact.normal     = {normal.GetX(), normal.GetY(), normal.GetZ()};
                contact.stopsSwing = normal.GetY() < blade.walkableCos || layer == DynamicWorld::C_Item ||
                                     DynamicWorld::isFragment(layer) || layer == DynamicWorld::C_MovableVob;
                const auto& v      = contact.velocityCmS;
                const bool  back   = v.x * blade.forward.x + v.z * blade.forward.z < 0.f;
                const bool  lifted = v.y > 0.5f * contact.speedCmS;
                if(contact.stopsSwing && blade.forward.quadLength() > 0.f && (back || lifted)) {
                  contact.stopsSwing = false;
                  contact.windup     = true;
                  }
                auto* object = reinterpret_cast<CollisionWorld::CollisionBody*>(nativeBody.GetUserData());
                if(object != nullptr) {
                  contact.material = asset::MaterialGroup::STONE;
                  if(object->ptrType() == DynamicWorld::P_MovableVob)
                    contact.movableVob = reinterpret_cast<uintptr_t>(object->payload());
                  else if(object->ptrType() == DynamicWorld::P_Fragment)
                    contact.fragment = reinterpret_cast<uintptr_t>(object);
                  }
                }

              auto bounds = cast.mShapeWorldBounds;
              bounds.Encapsulate(JPH::AABox(bounds.mMin + cast.mDirection, bounds.mMax + cast.mDirection));
              for(const auto& body : bodies) {
                if(body.owner == blade.owner || !bounds.Overlaps(body.bounds))
                  continue;
                if(std::find(blade.hit.begin(), blade.hit.end(), body.owner) != blade.hit.end())
                  continue;
                for(const auto& targetCapsule : body.capsules) {
                  const auto a      = CollisionWorld::toMeters(targetCapsule.from);
                  const auto b      = CollisionWorld::toMeters(targetCapsule.to);
                  const auto axis   = b - a;
                  const auto center = (a + b) * 0.5f;
                  const auto extent = JPH::Vec3::sReplicate(targetCapsule.radiusCm * 0.01f);
                  if(!bounds.Overlaps(JPH::AABox(JPH::Vec3::sMin(a, b) - extent, JPH::Vec3::sMax(a, b) + extent)))
                    continue;
                  const JPH::CapsuleShape shape(std::max(axis.Length() * 0.5f, 0.00001f), targetCapsule.radiusCm * 0.01f);
                  const auto              rotation = JPH::Quat::sFromTo(JPH::Vec3::sAxisY(), axis.NormalizedOr(JPH::Vec3::sAxisY()));
                  const JPH::ShapeCast    localCast(&sweep, JPH::Vec3::sOne(),
                                                    JPH::Mat44::sRotationTranslation(middle.rotation, from.center - center),
                                                    cast.mDirection);
                  JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> hit;
                  JPH::CollisionDispatch::sCastShapeVsShapeWorldSpace(
                      localCast, settings, &shape, JPH::Vec3::sOne(), {},
                      JPH::Mat44::sRotation(rotation), {}, {}, hit);
                  if(hit.HadHit())
                    record(hit.mHit, center, body.owner, targetCapsule.bone, targetCapsule.zone);
                  }
                }
              }
            }
          const auto axis = current.rotation * JPH::Vec3(0, current.halfLength, 0);
          blade.pose[capsule] = {
              CollisionWorld::toCentimeters(current.center - axis),
              CollisionWorld::toCentimeters(current.center + axis),
              {current.edge.GetX(), current.edge.GetY(), current.edge.GetZ()},
              current.radius * 100.f};
          }
        blade.poseTimeMs = endTime;
        std::stable_sort(contacts.begin(), contacts.end(), [](const auto& a, const auto& b) {
          if(a.time != b.time)
            return a.time < b.time;
          if(a.contact.world != b.contact.world)
            return a.contact.world;
          return a.contact.bone < b.contact.bone;
          });
        for(auto& value : contacts) {
          auto& contact = value.contact;
          if(contact.world) {
            if(contact.stopsSwing) {
              blade.contacts.push_back(contact);
              blade.blocked = true;
              break;
              }
            if(!blade.groundRecorded) {
              blade.contacts.push_back(contact);
              blade.groundRecorded = true;
              }
            continue;
            }
          if(std::find(blade.hit.begin(), blade.hit.end(), contact.npc) != blade.hit.end())
            continue;
          blade.hit.push_back(contact.npc);
          blade.contacts.push_back(contact);
          }
        }
      }

    const ShadowBlade* findBlade(const Npc* owner) const {
      const auto it = std::find_if(blades.begin(), blades.end(),
                                   [owner](const auto& b) { return b.owner == owner; });
      return it != blades.end() ? &(*it) : nullptr;
      }

  private:
    std::vector<ShadowBody>  bodies;
    std::vector<ShadowBlade> blades;
  };

bool sameFloatBits(float a, float b) noexcept {
  return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b);
  }

bool sameVec3Bits(const Tempest::Vec3& a, const Tempest::Vec3& b) noexcept {
  return sameFloatBits(a.x, b.x) && sameFloatBits(a.y, b.y) && sameFloatBits(a.z, b.z);
  }

bool sameContactBitwise(const MeleeBladeContact& a, const MeleeBladeContact& b) noexcept {
  return a.npc == b.npc &&
         a.bone == b.bone &&
         a.zone == b.zone &&
         sameVec3Bits(a.point, b.point) &&
         sameVec3Bits(a.normal, b.normal) &&
         sameVec3Bits(a.velocityCmS, b.velocityCmS) &&
         a.material == b.material &&
         sameFloatBits(a.bladeFraction, b.bladeFraction) &&
         sameFloatBits(a.speedCmS, b.speedCmS) &&
         sameFloatBits(a.surfaceAngleDeg, b.surfaceAngleDeg) &&
         a.world == b.world &&
         a.stopsSwing == b.stopsSwing &&
         a.windup == b.windup &&
         a.movableVob == b.movableVob &&
         a.fragment == b.fragment &&
         a.step == b.step;
  }

bool sameShadowBodyBitwise(const MeleeShadowBody& a, const MeleeShadowBody& b) noexcept {
  if(a.valid != b.valid ||
     !sameVec3Bits(a.boundsMin, b.boundsMin) ||
     !sameVec3Bits(a.boundsMax, b.boundsMax) ||
     a.capsules.size() != b.capsules.size())
    return false;
  for(size_t i = 0; i < a.capsules.size(); ++i) {
    const auto& ca = a.capsules[i];
    const auto& cb = b.capsules[i];
    if(!sameVec3Bits(ca.from, cb.from) || !sameVec3Bits(ca.to, cb.to) ||
       !sameFloatBits(ca.radiusCm, cb.radiusCm) || ca.bone != cb.bone || ca.zone != cb.zone)
      return false;
    }
  return true;
  }

Tempest::Matrix4x4 makePos(float xCm, float yCm, float zCm) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(xCm, yCm, zCm);
  return m;
  }

void verifyWorldParity(const CollisionWorld& world, const ReferenceShadowWorld& ref,
                       const std::vector<Npc*>& owners, const char* context) {
  ShadowBodyGridContractAccess::verifyInvariants(MeleeShadowContractAccess::shadowBodyGrid(world), context);

  const auto fastBodies = world.shadowBodies();
  const auto refBodies  = ref.shadowBodies();
  CHECK(fastBodies.size() == refBodies.size());
  if(fastBodies.size() == refBodies.size()) {
    for(size_t i = 0; i < fastBodies.size(); ++i) {
      CHECK(fastBodies[i].first == refBodies[i].first);
      CHECK(sameShadowBodyBitwise(fastBodies[i].second, refBodies[i].second));
      }
    }

  const auto& slots      = MeleeShadowContractAccess::shadowBodySlots(world);
  const auto& implBodies = MeleeShadowContractAccess::shadowBodies(world);
  CHECK(slots.size() == implBodies.size());
  CHECK(MeleeShadowContractAccess::shadowBodyGrid(world).size() == implBodies.size());
  for(size_t i = 0; i < implBodies.size(); ++i) {
    const auto it = slots.find(implBodies[i].owner);
    CHECK(it != slots.end() && it->second == i);
    }

  for(size_t i = 0; i < owners.size(); i += 13) {
    MeleeShadowBody fb, rb;
    const bool      fh = world.shadowBody(owners[i], fb);
    const bool      rh = ref.shadowBody(owners[i], rb);
    CHECK(fh == rh);
    if(fh && rh)
      CHECK(sameShadowBodyBitwise(fb, rb));
    }
  }

void verifyBladeParity(CollisionWorld& world, ReferenceShadowWorld& ref,
                       const std::vector<Npc*>& attackers, const char* context) {
  const auto& bladeSlots = MeleeShadowContractAccess::shadowBladeSlots(world);
  const auto& implBlades = MeleeShadowContractAccess::shadowBlades(world);
  CHECK(bladeSlots.size() == implBlades.size());
  for(size_t i = 0; i < implBlades.size(); ++i) {
    const auto it = bladeSlots.find(implBlades[i].owner);
    CHECK(it != bladeSlots.end() && it->second == i);
    }

  for(Npc* attacker : attackers) {
    const auto bladeIt = bladeSlots.find(attacker);
    const bool hasFast = (bladeIt != bladeSlots.end());
    const auto* refBlade = ref.findBlade(attacker);
    CHECK(hasFast == (refBlade != nullptr));
    if(hasFast && refBlade != nullptr) {
      const auto& fastBlade = implBlades[bladeIt->second];
      CHECK(fastBlade.blocked == refBlade->blocked);
      CHECK(fastBlade.groundRecorded == refBlade->groundRecorded);
      CHECK(fastBlade.hit == refBlade->hit);
      CHECK(fastBlade.hitItems == refBlade->hitItems);
      }

    const auto fastContacts = world.takeShadowBladeContacts(attacker);
    const auto refContacts  = ref.takeShadowBladeContacts(attacker);
    if(fastContacts.size() != refContacts.size()) {
      std::fprintf(stderr, "BLADE PARITY FAIL [%s]: fastContacts=%zu refContacts=%zu\n",
                   context, fastContacts.size(), refContacts.size());
      ++g_failCount;
      continue;
      }
    for(size_t c = 0; c < fastContacts.size(); ++c) {
      if(!sameContactBitwise(fastContacts[c], refContacts[c])) {
        std::fprintf(stderr, "CONTACT BITWISE MISMATCH [%s] idx=%zu (fast npc=%p bone=%zu world=%d, ref npc=%p bone=%zu world=%d)\n",
                     context, c,
                     static_cast<const void*>(fastContacts[c].npc), fastContacts[c].bone, static_cast<int>(fastContacts[c].world),
                     static_cast<const void*>(refContacts[c].npc), refContacts[c].bone, static_cast<int>(refContacts[c].world));
        ++g_failCount;
        }
      }
    }
  }

std::vector<MeleeBladeSegment> makeSwingingBlade(float centerXCm, float centerYCm, float centerZCm,
                                                 float angleDeg0, float angleDeg1, float lengthCm,
                                                 float radiusCm, int capsules, float t) {
  const float rad = (angleDeg0 + (angleDeg1 - angleDeg0) * t) * JPH::JPH_PI / 180.f;
  const float dx  = std::cos(rad);
  const float dz  = std::sin(rad);
  std::vector<MeleeBladeSegment> segs;
  for(int c = 0; c < capsules; ++c) {
    const float offY = static_cast<float>(c) * 28.f;
    const Tempest::Vec3 grip{centerXCm, centerYCm + offY, centerZCm};
    const Tempest::Vec3 tip{centerXCm + dx * lengthCm, centerYCm + offY, centerZCm + dz * lengthCm};
    const Tempest::Vec3 edge{-dz, 0.f, dx};
    segs.push_back({grip, tip, edge, radiusCm});
    }
  return segs;
  }

void testCollisionWorldParityN2000B32() {
  CollisionWorld       world;
  ReferenceShadowWorld ref;
  world.setItemWakeEnabled(false);

  // Add static C_Object walls and a walkable floor in the melee arena to test
  // worldHits, stopsSwing, walkableCos groundRecorded, and wind-up pass-through.
  auto wallEast  = world.addCollisionBody(new JPH::BoxShape({0.05f, 2.0f, 4.0f}, 0.001f),
                                          makePos(150.f, 100.f, 0.f), 0.7f, DynamicWorld::C_Object);
  auto wallWest  = world.addCollisionBody(new JPH::BoxShape({0.05f, 2.0f, 4.0f}, 0.001f),
                                          makePos(-150.f, 100.f, 0.f), 0.7f, DynamicWorld::C_Object);
  auto floorSlab = world.addCollisionBody(new JPH::BoxShape({8.0f, 0.1f, 8.0f}, 0.001f),
                                          makePos(0.f, 35.f, 0.f), 0.7f, DynamicWorld::C_Object);
  (void)wallEast;
  (void)wallWest;
  (void)floorSlab;

  constexpr size_t N = 2000;
  constexpr size_t B = 32;
  std::vector<uint8_t> storage(N, 0u);
  std::vector<Npc*>    owners(N, nullptr);
  for(size_t i = 0; i < N; ++i)
    owners[i] = reinterpret_cast<Npc*>(&storage[i]);

  std::mt19937 rng(0x2671B320u);
  std::uniform_real_distribution<float> spreadDist(-12000.f, 12000.f);
  std::uniform_real_distribution<float> clusterDist(-600.f, 600.f);

  std::vector<MeleeShadowBody> posed(N);
  std::vector<size_t>          hints(N, size_t(-1));
  uint64_t                     nextSerial = 0;

  auto buildBody = [&](size_t i, uint32_t frame) {
    posed[i].capsules.clear();
    if(i >= N - 20u) {
      // Empty-capsule bodies (valid = true, empty bounds).
      CollisionWorld::boundShadowBody(posed[i]);
      posed[i].serial = ++nextSerial;
      return;
      }
    const bool  inCluster = (i < 160u);
    const float jitter    = static_cast<float>((frame + i) % 5u) * 6.f;
    const float bx        = inCluster ? (clusterDist(rng) + jitter) : spreadDist(rng);
    const float bz        = inCluster ? (clusterDist(rng) - jitter) : spreadDist(rng);
    const size_t capCount = (i < 40u) ? 4u : ((i % 3u) + 1u);
    for(size_t c = 0; c < capCount; ++c) {
      const float dx = static_cast<float>(c) * 16.f;
      posed[i].capsules.push_back({
          {bx + dx, 40.f + static_cast<float>(c) * 15.f, bz},
          {bx + dx + 8.f, 145.f + static_cast<float>(c) * 10.f, bz + 4.f},
          18.f + static_cast<float>(c) * 2.f,
          c + 1u,
          static_cast<uint8_t>(1u + (c % 3u))});
      }
    CollisionWorld::boundShadowBody(posed[i]);
    posed[i].serial = ++nextSerial;
    };

  for(size_t i = 0; i < N; ++i) {
    buildBody(i, 0u);
    world.updateShadowBody(owners[i], posed[i], &hints[i]);
    ref.updateShadowBody(owners[i], posed[i]);
    }
  verifyWorldParity(world, ref, owners, "N2000-initial");

  // Configure B = 32 attackers among cluster bodies: 1-capsule 1H/2H, 2-capsule Fist,
  // wall-stopping swings, walkable-floor grazing swings, and wind-up pass-through swings.
  std::vector<Npc*> attackers(owners.begin(), owners.begin() + static_cast<std::ptrdiff_t>(B));
  uint64_t          timeMs = 100u;

  auto publishBlade = [&](size_t idx, uint64_t swingId, float t, double activeBegin, double activeEnd,
                          Tempest::Vec3 forward, MeleeImpact::Weapon weapon) {
    const float cx = (idx < 4u) ? 105.f : (static_cast<float>(idx % 8u) - 3.5f) * 130.f;
    const float cy = (idx == 4u || idx == 5u) ? 45.f : 90.f;
    const float cz = (static_cast<float>(idx / 8u) - 1.5f) * 140.f;
    const float a0 = -55.f + static_cast<float>(idx % 5u) * 8.f;
    const float a1 = 55.f + static_cast<float>(idx % 5u) * 8.f;
    const int   caps = (weapon == MeleeImpact::Weapon::Fist) ? 2 : 1;
    const float len  = (weapon == MeleeImpact::Weapon::Fist) ? 35.f : 115.f;
    const auto  segs = makeSwingingBlade(cx, cy, cz, a0, a1, len, 6.f, caps, t);
    world.updateShadowBlade(attackers[idx], swingId, segs, timeMs, activeBegin, activeEnd, 0.7f, forward, weapon);
    ref.updateShadowBlade(attackers[idx], swingId, segs, timeMs, activeBegin, activeEnd, 0.7f, forward, weapon);
    };

  for(size_t b = 0; b < B; ++b) {
    const auto weapon  = (b % 4u == 0u) ? MeleeImpact::Weapon::Fist
                       : ((b % 3u == 0u) ? MeleeImpact::Weapon::TwoHand : MeleeImpact::Weapon::OneHand);
    // Blade 2 tests wind-up pass-through against wallEast (+X forward opposing blade? Wait:
    // sweeping from -55 to +55 deg around +X moves primarily along +Z, while at idx=0..3
    // with a0=-55..+55 it hits wallEast at x=150; set forward={0,0,-1} on blade 2 for wind-up!).
    const Tempest::Vec3 fwd = (b == 2u) ? Tempest::Vec3{0.f, 0.f, -1.f} : Tempest::Vec3{1.f, 0.f, 0.f};
    publishBlade(b, 1u, 0.0f, 100.0, 220.0, fwd, weapon);
    }

  // Frame 1: multi-substep swing at partial fraction 0.5f, then remaining 1.0f.
  timeMs = 200u;
  for(size_t b = 0; b < B; ++b) {
    const auto          weapon = (b % 4u == 0u) ? MeleeImpact::Weapon::Fist
                               : ((b % 3u == 0u) ? MeleeImpact::Weapon::TwoHand : MeleeImpact::Weapon::OneHand);
    const Tempest::Vec3 fwd    = (b == 2u) ? Tempest::Vec3{0.f, 0.f, -1.f} : Tempest::Vec3{1.f, 0.f, 0.f};
    publishBlade(b, 1u, 1.0f, 100.0, 220.0, fwd, weapon);
    }
  MeleeShadowContractAccess::stepShadowBlades(world, 0.5f);
  ref.stepShadowBlades(ClothContractDriver::system(world), world.simulationStep(), 0.5f);
  verifyBladeParity(world, ref, attackers, "N2000B32-frame1-half");

  // Mid-swing removal of head (slot 0? Wait: attacker 0 has slot 0; remove non-attacker targets from
  // head/mid/tail and mid-swing victims!)
  for(const size_t rm : {size_t(33), size_t(45), size_t(1000), size_t(N - 1u)}) {
    world.removeShadowBody(owners[rm]);
    ref.removeShadowBody(owners[rm]);
    }
  MeleeShadowContractAccess::stepShadowBlades(world, 1.0f);
  ref.stepShadowBlades(ClothContractDriver::system(world), world.simulationStep(), 1.0f);
  verifyWorldParity(world, ref, owners, "N2000B32-frame1-end-bodies");
  verifyBladeParity(world, ref, attackers, "N2000B32-frame1-end-blades");

  // Frame 2..4: heavy interleaved removals, re-publications (publishOrder monotonicity),
  // unchanged-serial fast skips, slotHint corrections, and shadowBladeSlots churn.
  for(uint32_t frame = 1; frame <= 3; ++frame) {
    // Remove 120 scattered targets (including slot 0, middle, and tail).
    world.removeShadowBody(owners[0]);
    ref.removeShadowBody(owners[0]);
    for(size_t k = 0; k < 120; ++k) {
      const size_t rm = (k * 17u + frame * 31u) % N;
      world.removeShadowBody(owners[rm]);
      ref.removeShadowBody(owners[rm]);
      }

    // Republish 60 previously removed targets + unchanged-serial re-publishes + moved bodies.
    for(size_t i = 0; i < N; i += 3) {
      if((i % 9u) != 0u)
        buildBody(i, frame); // new pose & serial
      // else: keep exact same serial (tests fast skip)
      world.updateShadowBody(owners[i], posed[i], &hints[i]);
      ref.updateShadowBody(owners[i], posed[i]);
      }
    world.updateShadowBody(owners[0], posed[0], &hints[0]);
    ref.updateShadowBody(owners[0], posed[0]);

    // Churn shadowBladeSlots: remove 4 blades, re-add 4 blades, start new swingId on the rest.
    for(size_t r = 0; r < 4; ++r) {
      const size_t idx = (frame * 5u + r * 3u) % B;
      world.removeShadowBlade(attackers[idx]);
      ref.removeShadowBlade(attackers[idx]);
      }
    timeMs += 50u;
    for(size_t b = 0; b < B; ++b) {
      const auto          weapon = (b % 4u == 0u) ? MeleeImpact::Weapon::Fist
                                 : ((b % 3u == 0u) ? MeleeImpact::Weapon::TwoHand : MeleeImpact::Weapon::OneHand);
      const Tempest::Vec3 fwd    = (b == 2u) ? Tempest::Vec3{0.f, 0.f, -1.f} : Tempest::Vec3{1.f, 0.f, 0.f};
      publishBlade(b, frame + 2u, 0.0f, static_cast<double>(timeMs), static_cast<double>(timeMs + 120u), fwd, weapon);
      }
    timeMs += 100u;
    for(size_t b = 0; b < B; ++b) {
      const auto          weapon = (b % 4u == 0u) ? MeleeImpact::Weapon::Fist
                                 : ((b % 3u == 0u) ? MeleeImpact::Weapon::TwoHand : MeleeImpact::Weapon::OneHand);
      const Tempest::Vec3 fwd    = (b == 2u) ? Tempest::Vec3{0.f, 0.f, -1.f} : Tempest::Vec3{1.f, 0.f, 0.f};
      publishBlade(b, frame + 2u, 1.0f, static_cast<double>(timeMs - 100u), static_cast<double>(timeMs + 20u), fwd, weapon);
      }
    world.flushShadowBlades();
    ref.stepShadowBlades(ClothContractDriver::system(world), world.simulationStep(), 1.0f);
    verifyWorldParity(world, ref, owners, "N2000B32-churn-bodies");
    verifyBladeParity(world, ref, attackers, "N2000B32-churn-blades");
    }
  }

void testEqualTimeBoneTieBreakingAfterSwapRemoves() {
  CollisionWorld       world;
  ReferenceShadowWorld ref;
  world.setItemWakeEnabled(false);

  std::array<uint8_t, 8> storage{};
  std::vector<Npc*>      owners;
  for(auto& s : storage)
    owners.push_back(reinterpret_cast<Npc*>(&s));

  // Publish 6 bodies [0..5] in ascending publishOrder.
  for(size_t i = 0; i < 6; ++i) {
    const float z = -300.f - static_cast<float>(i) * 50.f;
    world.updateShadowBody(owners[i], {{{0.f, 80.f, z}, {0.f, 120.f, z}, 5.f, 7u, 2u}});
    ref.updateShadowBody(owners[i], {{{0.f, 80.f, z}, {0.f, 120.f, z}, 5.f, 7u, 2u}});
    }

  // Scramble internal vector slot indices via head/mid swap-removes and re-publications:
  // remove 0 (5 moves to slot 0), remove 2 (4 moves to slot 2), add 6, republish 0 & 2.
  // Resulting publishOrder is: 1 < 3 < 4 < 5 < 6 < 0 < 2, while internal vector indices differ.
  world.removeShadowBody(owners[0]);
  ref.removeShadowBody(owners[0]);
  world.removeShadowBody(owners[2]);
  ref.removeShadowBody(owners[2]);
  world.updateShadowBody(owners[6], {{{0.f, 80.f, -700.f}, {0.f, 120.f, -700.f}, 5.f, 7u, 2u}});
  ref.updateShadowBody(owners[6], {{{0.f, 80.f, -700.f}, {0.f, 120.f, -700.f}, 5.f, 7u, 2u}});
  world.updateShadowBody(owners[0], {{{0.f, 80.f, -800.f}, {0.f, 120.f, -800.f}, 5.f, 7u, 2u}});
  ref.updateShadowBody(owners[0], {{{0.f, 80.f, -800.f}, {0.f, 120.f, -800.f}, 5.f, 7u, 2u}});
  world.updateShadowBody(owners[2], {{{0.f, 80.f, -900.f}, {0.f, 120.f, -900.f}, 5.f, 7u, 2u}});
  ref.updateShadowBody(owners[2], {{{0.f, 80.f, -900.f}, {0.f, 120.f, -900.f}, 5.f, 7u, 2u}});

  // Place symmetric targets (owners[5], owners[1], owners[2], owners[0]) at identical X=0
  // along the blade's vertical capsule so a pure +X translation hits ALL four at exact equal time
  // and exact equal bone=7 in the same substep!
  // Make sure vector slot order != publishOrder: slot[5]=0, slot[1]=1, slot[0]=5, slot[2]=6,
  // whereas publishOrder is 1 < 5 < 0 < 2!
  const std::array<size_t, 4> symTargets = {5u, 1u, 2u, 0u};
  for(size_t idx = 0; idx < symTargets.size(); ++idx) {
    const size_t t = symTargets[idx];
    const float  y = 60.f + static_cast<float>(idx) * 20.f;
    world.updateShadowBody(owners[t], {{{0.f, y, 0.f}, {0.f, y + 10.f, 0.f}, 5.f, 7u, 2u}});
    ref.updateShadowBody(owners[t], {{{0.f, y, 0.f}, {0.f, y + 10.f, 0.f}, 5.f, 7u, 2u}});
    }

  Npc* attacker = owners[7];
  // Vertical blade translating along +X from x=-50 to x=+50 covering y=40..160.
  const MeleeBladeSegment segStart{{-50.f, 40.f, 0.f}, {-50.f, 160.f, 0.f}, {1.f, 0.f, 0.f}, 4.f};
  const MeleeBladeSegment segEnd{{50.f, 40.f, 0.f}, {50.f, 160.f, 0.f}, {1.f, 0.f, 0.f}, 4.f};
  world.updateShadowBlade(attacker, 1u, {segStart}, 0u, 0.0, 100.0);
  ref.updateShadowBlade(attacker, 1u, {segStart}, 0u, 0.0, 100.0);
  world.updateShadowBlade(attacker, 1u, {segEnd}, 100u, 0.0, 100.0);
  ref.updateShadowBlade(attacker, 1u, {segEnd}, 100u, 0.0, 100.0);

  world.flushShadowBlades();
  ref.stepShadowBlades(ClothContractDriver::system(world), world.simulationStep(), 1.0f);

  const auto fastHits = world.takeShadowBladeContacts(attacker);
  const auto refHits  = ref.takeShadowBladeContacts(attacker);
  CHECK(fastHits.size() == 4);
  CHECK(fastHits.size() == refHits.size());
  if(fastHits.size() == 4 && refHits.size() == 4) {
    // Must strictly follow publishOrder: owners[1], owners[5], owners[0], owners[2].
    CHECK(fastHits[0].npc == owners[1]);
    CHECK(fastHits[1].npc == owners[5]);
    CHECK(fastHits[2].npc == owners[0]);
    CHECK(fastHits[3].npc == owners[2]);
    for(size_t i = 0; i < 4; ++i)
      CHECK(sameContactBitwise(fastHits[i], refHits[i]));
    }
  verifyWorldParity(world, ref, owners, "equal-time-bone-tie-break");
  }

// Two attackers may use the same local swing number against one target.
// Drain contacts between passes as the RPG resolver does after each flush.
void testSimultaneousSwingsAtOneTarget() {
  CollisionWorld world;
  uint8_t tags[3]{};
  auto* left   = reinterpret_cast<Npc*>(&tags[0]);
  auto* right  = reinterpret_cast<Npc*>(&tags[1]);
  auto* target = reinterpret_cast<Npc*>(&tags[2]);
  world.updateShadowBody(target, {{{0.f, 80.f, 0.f}, {0.f, 120.f, 0.f}, 5.f, 7u, 2u}});
  const auto publish = [&](uint64_t swing, uint64_t ms, float x) {
    const auto blade = [](float at) {
      return MeleeBladeSegment{{at, 40.f, 0.f}, {at, 160.f, 0.f}, {1.f, 0.f, 0.f}, 4.f};
      };
    world.updateShadowBlade(left,  swing, {blade(x)},  ms, 0.0, 300.0);
    world.updateShadowBlade(right, swing, {blade(-x)}, ms, 0.0, 300.0);
    };

  publish(1, 0, -50.f);
  publish(1, 100, 50.f);
  world.flushShadowBlades();
  const auto a = world.takeShadowBladeContacts(left);
  const auto b = world.takeShadowBladeContacts(right);
  CHECK(a.size() == 1 && a.front().npc == target);
  CHECK(b.size() == 1 && b.front().npc == target);
  CHECK(!a.empty() && !b.empty() && a.front().step == b.front().step);

  // The return stroke crosses the same body again within the active window.
  publish(1, 200, -50.f);
  world.flushShadowBlades();
  CHECK(world.takeShadowBladeContacts(left).empty());
  CHECK(world.takeShadowBladeContacts(right).empty());

  // A new swing can hit again. Only the left approach is obstructed.
  auto wall = world.addCollisionBody(new JPH::BoxShape({0.025f, 2.f, 1.f}, 0.001f),
                                     makePos(-25.f, 100.f, 0.f), 0.7f, DynamicWorld::C_Object);
  (void)wall;
  publish(2, 300, 10.f);
  world.flushShadowBlades();
  const auto blocked = world.takeShadowBladeContacts(left);
  const auto clear = world.takeShadowBladeContacts(right);
  CHECK(blocked.size() == 1 && blocked.front().world && blocked.front().stopsSwing);
  CHECK(clear.size() == 1 && clear.front().npc == target);
  }

// ============================================================================
// Part 3: Probe Counter O(1) Complexity Proofs
// ============================================================================

void testProbeCountersO1Proof() {
  constexpr size_t LocalN  = 64;
  constexpr size_t TotalN  = 2000;
  std::vector<uint8_t> storage(TotalN + 1u, 0u);
  std::vector<Npc*>    owners(TotalN + 1u, nullptr);
  for(size_t i = 0; i <= TotalN; ++i)
    owners[i] = reinterpret_cast<Npc*>(&storage[i]);
  Npc* attacker = owners[TotalN];

  auto runScenario = [&](size_t bodyCount, uint64_t& visitsOut, uint64_t& checksOut) {
    CollisionWorld world;
    world.setItemWakeEnabled(false);

    // 64 local bodies inside [-3 m, +3 m], some overlapping the blade sweep near (100, 100, 100) cm.
    for(size_t i = 0; i < LocalN; ++i) {
      const float x = -250.f + static_cast<float>(i % 8u) * 70.f;
      const float z = -250.f + static_cast<float>(i / 8u) * 70.f;
      world.updateShadowBody(owners[i], {{{x, 60.f, z}, {x, 140.f, z}, 18.f, 1u, 1u}});
      }
    // 1936 distant bodies outside [-20 m, +20 m] (outside bladeSweepBounds cell span).
    for(size_t i = LocalN; i < bodyCount; ++i) {
      const float x = 2500.f + static_cast<float>((i - LocalN) % 44u) * 250.f;
      const float z = 2500.f + static_cast<float>((i - LocalN) / 44u) * 250.f;
      world.updateShadowBody(owners[i], {{{x, 60.f, z}, {x, 140.f, z}, 18.f, 1u, 1u}});
      }

    // 1H blade at (100, 100, 100) cm sweeping 60 degrees (12 substeps); bladeSweepBounds spans <= 9 XZ cells (<= 64).
    const auto seg0 = makeSwingingBlade(100.f, 100.f, 100.f, -30.f, 30.f, 100.f, 5.f, 1, 0.0f);
    const auto seg1 = makeSwingingBlade(100.f, 100.f, 100.f, -30.f, 30.f, 100.f, 5.f, 1, 1.0f);
    world.updateShadowBlade(attacker, 1u, seg0, 0u, 0.0, 100.0);
    world.updateShadowBlade(attacker, 1u, seg1, 100u, 0.0, 100.0);

    MeleeShadowContractAccess::resetCounters(world);
    MeleeShadowContractAccess::stepShadowBlades(world, 1.0f);
    visitsOut = MeleeShadowContractAccess::shadowGridSlotVisits(world);
    checksOut = MeleeShadowContractAccess::shadowSubstepCandidateChecks(world);
    return world.takeShadowBladeContacts(attacker);
    };

  uint64_t visits64 = 0, checks64 = 0;
  uint64_t visits2000 = 0, checks2000 = 0;
  const auto contacts64   = runScenario(LocalN, visits64, checks64);
  const auto contacts2000 = runScenario(TotalN, visits2000, checks2000);

  CHECK(visits64 > 0);
  CHECK(checks64 > 0);
  CHECK(visits64 == visits2000);
  CHECK(checks64 == checks2000);
  CHECK(contacts64.size() == contacts2000.size());
  for(size_t i = 0; i < std::min(contacts64.size(), contacts2000.size()); ++i)
    CHECK(sameContactBitwise(contacts64[i], contacts2000[i]));

  // Same-cell-span updateShadowBody -> shadowGridUpdates == 0 (even with changed serial).
  {
    CollisionWorld world;
    constexpr size_t SpanN = 256;
    std::vector<MeleeShadowBody> bodies(SpanN);
    std::vector<size_t>          hints(SpanN, size_t(-1));
    uint64_t                     serial = 0;
    for(size_t i = 0; i < SpanN; ++i) {
      const float cx = static_cast<float>(i % 16u) * 200.f + 100.f; // strictly interior of [2k, 2k+2) m
      const float cz = static_cast<float>(i / 16u) * 200.f + 100.f;
      bodies[i].capsules = {{{cx - 10.f, 50.f, cz - 10.f}, {cx + 10.f, 150.f, cz + 10.f}, 10.f, 1u, 1u}};
      CollisionWorld::boundShadowBody(bodies[i]);
      bodies[i].serial = ++serial;
      world.updateShadowBody(owners[i], bodies[i], &hints[i]);
      }

    MeleeShadowContractAccess::resetCounters(world);
    for(size_t i = 0; i < SpanN; ++i) {
      const float cx = static_cast<float>(i % 16u) * 200.f + 115.f; // shifted 15 cm, same cell
      const float cz = static_cast<float>(i / 16u) * 200.f + 115.f;
      bodies[i].capsules = {{{cx - 10.f, 50.f, cz - 10.f}, {cx + 10.f, 150.f, cz + 10.f}, 10.f, 1u, 1u}};
      CollisionWorld::boundShadowBody(bodies[i]);
      bodies[i].serial = ++serial;
      world.updateShadowBody(owners[i], bodies[i], &hints[i]);
      }
    CHECK(MeleeShadowContractAccess::shadowGridUpdates(world) == 0);

    // Move 10 bodies across a 2 m cell boundary -> exactly 10 grid updates.
    for(size_t i = 0; i < 10; ++i) {
      const float cx = static_cast<float>(i % 16u) * 200.f + 315.f; // crossed into next cell
      const float cz = static_cast<float>(i / 16u) * 200.f + 115.f;
      bodies[i].capsules = {{{cx - 10.f, 50.f, cz - 10.f}, {cx + 10.f, 150.f, cz + 10.f}, 10.f, 1u, 1u}};
      CollisionWorld::boundShadowBody(bodies[i]);
      bodies[i].serial = ++serial;
      world.updateShadowBody(owners[i], bodies[i], &hints[i]);
      }
    CHECK(MeleeShadowContractAccess::shadowGridUpdates(world) == 10);
  }

  // removeShadowBody at N = 2000 -> shadowRemoveReindexSteps <= 1 per removal.
  {
    CollisionWorld world;
    for(size_t i = 0; i < TotalN; ++i) {
      const float cx = static_cast<float>(i % 50u) * 250.f + 50.f;
      const float cz = static_cast<float>(i / 50u) * 250.f + 50.f;
      world.updateShadowBody(owners[i], {{{cx, 50.f, cz}, {cx, 150.f, cz}, 15.f, 1u, 1u}});
      }

    // Removing the tail element requires 0 reindex steps; removing slot 0 requires 1.
    MeleeShadowContractAccess::resetCounters(world);
    world.removeShadowBody(owners[TotalN - 1u]);
    CHECK(MeleeShadowContractAccess::shadowRemoveReindexSteps(world) == 0);

    MeleeShadowContractAccess::resetCounters(world);
    world.removeShadowBody(owners[0]);
    CHECK(MeleeShadowContractAccess::shadowRemoveReindexSteps(world) == 1);

    // Removing 500 more bodies (head/mid/tail mix) must average/bound <= 1 step per removal.
    MeleeShadowContractAccess::resetCounters(world);
    for(size_t k = 1; k <= 500; ++k) {
      const size_t idx = (k % 3u == 0u) ? k : ((k % 3u == 1u) ? (500u + k) : (TotalN - 1u - k));
      world.removeShadowBody(owners[idx]);
      }
    CHECK(MeleeShadowContractAccess::shadowRemoveReindexSteps(world) <= 500);
    ShadowBodyGridContractAccess::verifyInvariants(MeleeShadowContractAccess::shadowBodyGrid(world), "O1-remove-500");
  }
  }

} // namespace

int main() {
  testShadowGridBoundariesAndFallbacks();
  testShadowGridEraseSwapTopologies();
  testShadowGridDifferentialFuzz10k();
  testShadowGridZeroAllocSteadyState();
  testCollisionWorldParityN2000B32();
  testEqualTimeBoneTieBreakingAfterSwapRemoves();
  testSimultaneousSwingsAtOneTarget();
  testProbeCountersO1Proof();

  if(g_failCount != 0) {
    std::fprintf(stderr, "FAILED: %d check(s) failed\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::puts("melee-shadow contract passed");
  return EXIT_SUCCESS;
  }
