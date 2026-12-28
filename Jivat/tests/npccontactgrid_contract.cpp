// Headless CPU-only contract test, white-box invariant audit, 1-to-1 differential
// parity vs BaselineNpcContactGrid (std::unordered_map<uint64_t, std::vector<size_t>>),
// global operator new zero-alloc invariants, live DynamicWorld / NpcBodyList::del
// integration (with and without JIVAT_NPC_PAIR_BOUNDS_FIRST=0), and paired
// A/B/B/A microbenchmarks for:
//   - NpcContactGrid flat power-of-2 open-addressed CellBucket table + intrusive SlotNode lists
//   - NpcContactGrid::candidatesSegment / estimateSegmentCells 2D segment traversal
//   - DynamicWorld::NpcBodyList::frozenCells 2D XZ spatial hash & O(1) swap-tail erase
//   - NpcBodyList::visitFrozen, clipNpc, rayTest / rayTestAll, and hasCollision parity
//   - 5k-20k frozen NPC paired A/B/B/A microbenchmarks vs Baseline1DFrozenNpcIndex
// (zero Gothic II assets, zero GPU/window).

#include "physics/npccontactgrid.h"
#include "physics/dynamicworld_internal.h"
#include "physics/physicshost.h"
#include "graphics/mesh/skeleton.h"
#include "asset/modeltypes.h"
#include "asset/worldmesh.h"
#include "settings.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Tempest/Matrix4x4>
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
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

static_assert(sizeof(NpcContactGrid::CellBucket) == 16,
              "NpcContactGrid::CellBucket must stay 16 bytes");
static_assert(sizeof(NpcContactGrid::SlotNode) == 16,
              "NpcContactGrid::SlotNode must stay 16 bytes");
static_assert(std::is_trivially_copyable_v<NpcContactGrid::CellBucket>,
              "NpcContactGrid::CellBucket must be trivially copyable");
static_assert(std::is_trivially_copyable_v<NpcContactGrid::SlotNode>,
              "NpcContactGrid::SlotNode must be trivially copyable");

// The rays of NpcBodyList and the scan of every body they replaced.
struct NpcBodyRayContract final {
  using List = DynamicWorld::NpcBodyList;
  using Body = DynamicWorld::NpcBody;
  using Hits = std::vector<std::pair<float, const Npc*>>;

  static List&  list(DynamicWorld& w)         { return *w.npcList; }
  // The pair test asks the host. The constructor and tick would want a whole game behind it, so neither sees it.
  static void setHost(DynamicWorld& w, PhysicsHost& h) { w.host = &h; }
  static void tick(DynamicWorld& w) {
    auto* h = std::exchange(w.host, nullptr);
    w.tick(0);
    w.host = h;
    }
  static void tickWithHost(DynamicWorld& w, uint64_t dt) { w.tick(dt); }
  static std::vector<const Npc*> order(DynamicWorld& w) {
    std::vector<const Npc*> ret;
    for(const auto* records : {&w.npcList->body, &w.npcList->frozen})
      for(const auto& i : *records)
        if(i.body != nullptr)
          ret.push_back(i.body->toNpc());
    return ret;
    }
  static size_t active(DynamicWorld& w)       { return w.npcList->body.size(); }
  static size_t frozen(DynamicWorld& w)       { return w.npcList->frozen.size(); }
  static const NpcContactGrid& frozenGrid(DynamicWorld& w) { return w.npcList->frozenCells; }

  static size_t visitedFrozen(DynamicWorld& w, float loX, float hiX, float loZ, float hiZ) {
    size_t n = 0;
    w.npcList->visitFrozen(loX, hiX, loZ, hiZ, [&](Body&) { ++n; });
    return n;
    }

  static void visitFrozenOrder(DynamicWorld& w, float loX, float hiX, float loZ, float hiZ,
                               std::vector<const Body*>& out) {
    out.clear();
    w.npcList->visitFrozen(loX, hiX, loZ, hiZ, [&](Body& b) { out.push_back(&b); });
    }

  static void visitFrozenScan(DynamicWorld& w, float loX, float hiX, float loZ, float hiZ,
                              std::vector<const Body*>& out) {
    out.clear();
    const auto& frozen = w.npcList->frozen;
    if(frozen.empty() || !std::isfinite(loX) || !std::isfinite(hiX) || !std::isfinite(loZ) || !std::isfinite(hiZ) ||
       static_cast<double>(hiX) + 2.0 < static_cast<double>(loX) ||
       static_cast<double>(hiZ) + 2.0 < static_cast<double>(loZ))
      return;
    const double cs     = static_cast<double>(NpcContactGrid::CellSize);
    const double cellsX = (static_cast<double>(hiX) - static_cast<double>(loX)) / cs + 2.0;
    const double cellsZ = (static_cast<double>(hiZ) - static_cast<double>(loZ)) / cs + 2.0;
    int x0 = 0, x1 = 0, z0 = 0, z1 = 0;
    const bool useBox = NpcContactGrid::tryCellBounds(
                            static_cast<double>(loX) - 1.0, static_cast<double>(hiX) + 1.0,
                            static_cast<double>(loZ) - 1.0, static_cast<double>(hiZ) + 1.0,
                            x0, x1, z0, z1) &&
                        cellsX * cellsZ < static_cast<double>(frozen.size());
    for(const auto& r : frozen) {
      if(r.body == nullptr)
        continue;
      if(useBox) {
        const int cx = static_cast<int>(std::floor(r.body->pos.x / static_cast<float>(NpcContactGrid::CellSize)));
        const int cz = static_cast<int>(std::floor(r.body->pos.z / static_cast<float>(NpcContactGrid::CellSize)));
        if(cx < x0 || cx > x1 || cz < z0 || cz > z1)
          continue;
        }
      out.push_back(r.body);
      }
    }

  static void tickAabbs(DynamicWorld& w) { w.npcList->tickAabbs(); }

  static bool hasCollisionPair(const DynamicWorld& w, const Body& a, const Body& b,
                               Tempest::Vec3& normal, float& depth) {
    return w.npcList->hasCollision(a, b, normal, depth);
    }

  static bool rayTestBody(DynamicWorld& w, Body& b, const Tempest::Vec3& s, const Tempest::Vec3& dir,
                          float tMax, float extR, float& proj) {
    return w.npcList->rayTest(b, s, dir, tMax, extR, proj);
    }

  static const Body* lastActiveBody(DynamicWorld& w) {
    return w.npcList->body.empty() ? nullptr : w.npcList->body.back().body;
    }

  static const void* frozenTokenAt(DynamicWorld& w, size_t slot) {
    return (slot < w.npcList->frozen.size() && w.npcList->frozen[slot].body != nullptr)
               ? w.npcList->frozen[slot].body->userPointer
               : nullptr;
    }

  static void buildLinearTwin(DynamicWorld& src, DynamicWorld& dst,
                              const std::vector<const Skeleton*>& shapePool,
                              std::vector<DynamicWorld::NpcItem>& dstItems,
                              std::vector<const Body*>& srcBodies) {
    dst.npcList->cells.reset();
    dstItems.clear();
    srcBodies.clear();
    const size_t total = src.npcList->body.size() + src.npcList->frozen.size();
    dstItems.reserve(total);
    srcBodies.reserve(total);
    auto append = [&](const Body* b) {
      if(b == nullptr)
        return;
      const Skeleton* sk = shapePool[0];
      for(const auto* cand : shapePool) {
        if(std::abs((cand->bboxCol[1].y - cand->bboxCol[0].y) - b->h) < 1.f) {
          sk = cand;
          break;
          }
        }
      dstItems.push_back(dst.addGhostObj(sk));
      srcBodies.push_back(b);
      auto& item = dstItems.back();
      item.setUserPointer(b->userPointer);
      item.setPosition(b->pos);
      if(!b->enable)
        item.setEnable(false);
      if(b->walk != nullptr)
        item.setWalkCursor(b->walk);
      if(!dst.npcList->body.empty() && dst.npcList->body.back().body != nullptr)
        dst.npcList->body.back().body->angle = b->angle;
      };
    for(const auto& r : src.npcList->body)
      append(r.body);
    for(const auto& r : src.npcList->frozen)
      append(r.body);
    }

  static size_t visited(DynamicWorld& w, const Tempest::Vec3& s, const Tempest::Vec3& e, float extR) {
    size_t n = 0;
    w.npcList->visitRay(s, e, extR, [&](Body&) { ++n; });
    return n;
    }

  static const Npc* one(DynamicWorld& w, const Tempest::Vec3& s, const Tempest::Vec3& e, float extR, const Npc* except,
                        float& distance) {
    const Body* b = w.npcList->rayTest(s, e, extR, except, &distance);
    return b != nullptr ? b->toNpc() : nullptr;
    }

  static const Npc* oneScan(DynamicWorld& w, const Tempest::Vec3& s, const Tempest::Vec3& e, float extR, const Npc* except,
                            float& distance) {
    const auto  dir  = Tempest::Vec3::normalize(e - s);
    const float tMax = (e - s).length();
    const Npc*  ret  = nullptr;
    distance = tMax;
    for(const auto* records : {&w.npcList->body, &w.npcList->frozen})
      for(const auto& i : *records) {
        float proj = 0;
        if(i.body != nullptr && i.body->toNpc() != except && w.npcList->rayTest(*i.body, s, dir, tMax, extR, proj) &&
           proj < distance) {
          ret      = i.body->toNpc();
          distance = proj;
          }
        }
    return ret;
    }

  struct Contact final {
    bool          hit    = false;
    const Npc*    npc    = nullptr;
    float         depth  = 0;
    Tempest::Vec3 normal = {};
    bool operator==(const Contact& c) const {
      return hit == c.hit && npc == c.npc && depth == c.depth && normal == c.normal;
      }
    };

  // The body of an NPC by its user pointer.
  static const Body* find(DynamicWorld& w, const void* npc) {
    for(const auto* records : {&w.npcList->frozen, &w.npcList->body})
      for(const auto& i : *records)
        if(i.body != nullptr && i.body->userPointer == npc)
          return i.body;
    return nullptr;
    }

  static Contact contact(DynamicWorld& w, const DynamicWorld::NpcItem& it) {
    Contact c;
    Npc*    npc = nullptr;
    c.hit = w.npcList->hasCollision(it, c.normal, npc, c.depth);
    c.npc = npc;
    return c;
    }

  // Among the frozen first; the active ones only when none of those touches.
  static Contact contactScan(DynamicWorld& w, const void* npc) {
    Contact c;
    const Body* self = find(w, npc);
    if(self == nullptr)
      return c;
    for(const auto* records : {&w.npcList->frozen, &w.npcList->body}) {
      for(const auto& i : *records)
        if(i.body != nullptr && i.body->enable && w.npcList->hasCollision(*self, *i.body, c.normal, c.depth)) {
          c.hit = true;
          c.npc = i.body->toNpc();
          }
      if(c.hit)
        break;
      }
    return c;
    }

  // Every body near the ray, at one distance: the order is that of their middles.
  static bool everyBody(Npc&, float&) { return true; }

  static void all(DynamicWorld& w, const Tempest::Vec3& s, const Tempest::Vec3& e, float extR, std::vector<const Npc*>& out) {
    out.clear();
    w.npcList->rayTestAll(s, e, extR, everyBody, [&](Npc& npc, float) { out.push_back(&npc); return false; });
    }

  static void allScan(DynamicWorld& w, const Tempest::Vec3& s, const Tempest::Vec3& e, float extR, std::vector<const Npc*>& out) {
    const auto  dir  = Tempest::Vec3::normalize(e - s);
    const float tMax = (e - s).length();
    Hits hits;
    for(const auto* records : {&w.npcList->body, &w.npcList->frozen})
      for(const auto& i : *records) {
        float proj = 0;
        if(i.body != nullptr && w.npcList->nearTest(*i.body, s, dir, tMax, extR, proj))
          hits.emplace_back(proj, i.body->toNpc());
        }
    std::sort(hits.begin(), hits.end(), [](auto& a, auto& b) { return a.first < b.first; });
    out.clear();
    for(const auto& i : hits)
      out.push_back(i.second);
    }
  };

namespace {

#if defined(__SANITIZE_ADDRESS__)
#  define GOTHIC_NPCCONTACTGRID_HAS_ASAN 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define GOTHIC_NPCCONTACTGRID_HAS_ASAN 1
#  else
#    define GOTHIC_NPCCONTACTGRID_HAS_ASAN 0
#  endif
#else
#  define GOTHIC_NPCCONTACTGRID_HAS_ASAN 0
#endif

constexpr bool kAllocCountingEnabled = (GOTHIC_NPCCONTACTGRID_HAS_ASAN == 0);

struct AllocTrackerState final {
  bool     active = false;
  uint64_t count  = 0;
  uint64_t bytes  = 0;
  };

thread_local AllocTrackerState g_allocTracker{};

#if !GOTHIC_NPCCONTACTGRID_HAS_ASAN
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
  const std::size_t rounded = ((size + align - 1) / align) * align;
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
  bool prevActive = false;
  uint64_t prevCount = 0;
  uint64_t prevBytes = 0;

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
  uint64_t bytes() const noexcept { return g_allocTracker.bytes; }
  };

int g_failCount = 0;

void expect(bool cond, const char* what, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

using Clock = std::chrono::steady_clock;

} // namespace

#if !GOTHIC_NPCCONTACTGRID_HAS_ASAN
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

// White-box invariant verifier via `friend struct NpcContactGridContractAccess;`.
struct NpcContactGridContractAccess final {
  static void verifyInvariants(const NpcContactGrid& g, const char* context) {
    auto fail = [&](const char* detail) {
      std::fprintf(stderr, "INVARIANT FAIL [%s]: %s (nodes=%zu, occupied=%zu, table=%zu)\n",
                   context, detail, g.nodes.size(), g.occupied, g.table.size());
      ++g_failCount;
      };

    if(g.nodes.empty()) {
      if(g.occupied != 0)
        fail("nodes.empty() must imply occupied == 0");
      for(const auto& b : g.table) {
        if(b.head != NpcContactGrid::Invalid) {
          fail("nodes.empty() must have all table buckets Invalid");
          break;
          }
        }
      return;
      }

    const size_t cap = g.table.size();
    if(cap < NpcContactGrid::MinTableCapacity || (cap & (cap - 1u)) != 0u) {
      fail("non-empty grid table.size() must be power of 2 >= 64");
      return;
      }
    if(g.occupied == 0 || g.occupied * 2u > cap) {
      fail("occupied must be in [1, table.size()/2]");
      return;
      }

    const size_t mask = cap - 1u;
    size_t bucketCount = 0;
    std::unordered_set<uint64_t> seenKeys;
    seenKeys.reserve(g.occupied);
    std::vector<uint8_t> seenSlot(g.nodes.size(), 0u);
    size_t totalVisitedSlots = 0;

    for(size_t idx = 0; idx < cap; ++idx) {
      const auto& b = g.table[idx];
      if(b.head == NpcContactGrid::Invalid)
        continue;
      ++bucketCount;
      if(!seenKeys.insert(b.key).second) {
        fail("duplicate cell key in open-addressed table");
        return;
        }
      // Verify Knuth Algorithm R: key must be reachable from its natural slot with zero Invalid holes.
      const size_t found = g.findBucket(b.key);
      if(found != idx) {
        fail("bucket key not reachable at its own slot via linear probe (Knuth-R violation)");
        return;
        }
      size_t probe = static_cast<size_t>(NpcContactGrid::hashKey(b.key)) & mask;
      size_t steps = 0;
      while(probe != idx) {
        if(g.table[probe].head == NpcContactGrid::Invalid) {
          fail("Invalid hole along probe chain before bucket");
          return;
          }
        probe = (probe + 1u) & mask;
        if(++steps > cap) {
          fail("probe loop exceeded table capacity");
          return;
          }
        }

      // Walk intrusive doubly-linked list for this cell.
      uint32_t prev = NpcContactGrid::Invalid;
      uint32_t cur  = b.head;
      size_t chainLen = 0;
      while(cur != NpcContactGrid::Invalid) {
        if(size_t(cur) >= g.nodes.size()) {
          fail("slot index in cell chain out of range");
          return;
          }
        if(seenSlot[cur] != 0u) {
          fail("slot visited more than once (cycle or multi-cell membership)");
          return;
          }
        const auto& node = g.nodes[cur];
        if(node.key != b.key) {
          fail("SlotNode::key disagrees with owning CellBucket::key");
          return;
          }
        if(node.prev != prev) {
          fail("doubly-linked prev pointer mismatch");
          return;
          }
        seenSlot[cur] = 1u;
        ++totalVisitedSlots;
        ++chainLen;
        if(chainLen > g.nodes.size()) {
          fail("chain length exceeds nodes.size()");
          return;
          }
        prev = cur;
        cur  = node.next;
        }
      }

    if(bucketCount != g.occupied)
      fail("actual non-empty bucket count != occupied");
    if(totalVisitedSlots != g.nodes.size())
      fail("total slots reachable from buckets != nodes.size()");
    }
  };

namespace {

// Exact pre-optimization baseline oracle (verbatim original NpcContactGrid).
class BaselineNpcContactGrid final {
  public:
    static constexpr int CellSize = 512;

    void add(float x, float z) {
      const auto k = key(cell(x), cell(z));
      buckets[k].push_back(keys.size());
      keys.push_back(k);
      }

    void move(size_t slot, float x, float z) {
      const auto k = key(cell(x), cell(z));
      if(keys[slot] == k)
        return;
      remove(slot);
      buckets[k].push_back(slot);
      keys[slot] = k;
      }

    void eraseSwap(size_t slot) {
      remove(slot);
      const size_t last = keys.size() - 1;
      if(slot != last) {
        auto& bucket = buckets.at(keys[last]);
        *std::find(bucket.begin(), bucket.end(), last) = slot;
        keys[slot] = keys[last];
        }
      keys.pop_back();
      }

    void candidates(float x, float z, float radius, std::vector<size_t>& out) const {
      candidatesBox(x - radius, x + radius, z - radius, z + radius, out);
      }

    void candidatesBox(float loX, float hiX, float loZ, float hiZ, std::vector<size_t>& out) const {
      out.clear();
      const int x0 = cell(loX - 1.f), x1 = cell(hiX + 1.f), z0 = cell(loZ - 1.f), z1 = cell(hiZ + 1.f);
      for(int iz = z0; iz <= z1; ++iz)
        for(int ix = x0; ix <= x1; ++ix)
          if(auto it = buckets.find(key(ix, iz)); it != buckets.end())
            out.insert(out.end(), it->second.begin(), it->second.end());
      std::sort(out.begin(), out.end());
      }

    size_t estimatedMemoryBytes() const noexcept {
      // Conservative estimate on 64-bit libstdc++/libc++:
      // unordered_map bucket pointer array + per-node (~48 B: next ptr + hash + key + vector{24B})
      // + each vector's heap buffer + keys vector.
      size_t bytes = keys.capacity() * sizeof(uint64_t);
      bytes += buckets.bucket_count() * sizeof(void*);
      for(const auto& kv : buckets)
        bytes += 48u + kv.second.capacity() * sizeof(size_t);
      return bytes;
      }

  private:
    static int cell(float cm) { return int(std::floor(cm / CellSize)); }
    static uint64_t key(int x, int z) { return (uint64_t(uint32_t(x)) << 32) | uint32_t(z); }

    void remove(size_t slot) {
      const auto it = buckets.find(keys[slot]);
      auto& bucket = it->second;
      *std::find(bucket.begin(), bucket.end(), slot) = bucket.back();
      bucket.pop_back();
      if(bucket.empty())
        buckets.erase(it);
      }

    std::unordered_map<uint64_t, std::vector<size_t>> buckets;
    std::vector<uint64_t> keys;
  };

void checkCandidatesParity(const NpcContactGrid& fast, const BaselineNpcContactGrid& base,
                           float loX, float hiX, float loZ, float hiZ,
                           std::vector<size_t>& outFast, std::vector<size_t>& outBase) {
  fast.candidatesBox(loX, hiX, loZ, hiZ, outFast);
  base.candidatesBox(loX, hiX, loZ, hiZ, outBase);
  CHECK(outFast == outBase);
  for(size_t i = 1; i < outFast.size(); ++i)
    CHECK(outFast[i - 1] < outFast[i]);
  }

void testEmptyAndBoundaries() {
  NpcContactGrid fast;
  BaselineNpcContactGrid base;
  std::vector<size_t> outF, outB;

  NpcContactGridContractAccess::verifyInvariants(fast, "initial-empty");
  CHECK(fast.size() == 0);
  CHECK(fast.occupiedCells() == 0);
  CHECK(fast.tableCapacity() == 0);
  CHECK(fast.memoryBytes() == 0);

  if(kAllocCountingEnabled) {
    ScopedAllocCounter ac;
    fast.candidates(0.f, 0.f, 1000.f, outF);
    fast.candidatesBox(-5000.f, 5000.f, -5000.f, 5000.f, outF);
    CHECK(ac.count() == 0);
    }
  checkCandidatesParity(fast, base, -5000.f, 5000.f, -5000.f, 5000.f, outF, outB);

  // Boundary coordinates around 0, +/-512, +/-1024, large +/- coordinates.
  const float coords[][2] = {
    {0.f, 0.f},
    {-0.001f, -0.001f},
    {511.999f, 511.999f},
    {512.f, 512.f},
    {-512.f, -512.f},
    {-512.001f, -512.001f},
    {1024.f, -1024.f},
    {-500000.f, 500000.f},
    {500000.f, -500000.f},
    };
  for(const auto& c : coords) {
    fast.add(c[0], c[1]);
    base.add(c[0], c[1]);
    NpcContactGridContractAccess::verifyInvariants(fast, "boundary-add");
    }

  // Exact +/-1 cm boundary expansion checks.
  checkCandidatesParity(fast, base, 512.5f, 512.5f, 512.5f, 512.5f, outF, outB);
  checkCandidatesParity(fast, base, 513.0f, 513.0f, 513.0f, 513.0f, outF, outB);
  checkCandidatesParity(fast, base, 511.0f, 511.0f, 511.0f, 511.0f, outF, outB);
  checkCandidatesParity(fast, base, 510.9f, 510.9f, 510.9f, 510.9f, outF, outB);
  checkCandidatesParity(fast, base, -1.f, 1.f, -1.f, 1.f, outF, outB);
  checkCandidatesParity(fast, base, -513.f, -511.f, -513.f, -511.f, outF, outB);
  checkCandidatesParity(fast, base, 100.f, -100.f, 100.f, -100.f, outF, outB); // inverted box
  checkCandidatesParity(fast, base, 100.5f, 100.0f, 100.5f, 100.0f, outF, outB); // slightly inverted, +/-1 overlaps
  checkCandidatesParity(fast, base, -600000.f, 600000.f, -600000.f, 600000.f, outF, outB);

  // Move to same cell (no-op) and across cells including key == 0 (cell 0,0).
  fast.move(0, 100.f, 100.f);
  base.move(0, 100.f, 100.f);
  NpcContactGridContractAccess::verifyInvariants(fast, "same-cell-move");
  fast.move(0, -100.f, -100.f);
  base.move(0, -100.f, -100.f);
  NpcContactGridContractAccess::verifyInvariants(fast, "cross-cell-move-from-zero");
  checkCandidatesParity(fast, base, -1000.f, 1000.f, -1000.f, 1000.f, outF, outB);

  // Erase every element down to empty and re-insert.
  while(fast.size() > 0) {
    fast.eraseSwap(0);
    base.eraseSwap(0);
    NpcContactGridContractAccess::verifyInvariants(fast, "drain-to-empty");
    checkCandidatesParity(fast, base, -600000.f, 600000.f, -600000.f, 600000.f, outF, outB);
    }
  CHECK(fast.occupiedCells() == 0);
  fast.add(0.f, 0.f);
  base.add(0.f, 0.f);
  NpcContactGridContractAccess::verifyInvariants(fast, "reinsert-after-drain");
  checkCandidatesParity(fast, base, -10.f, 10.f, -10.f, 10.f, outF, outB);
  }

void testAllEraseSwapTopologies() {
  std::vector<size_t> outF, outB;

  // Topology 1: sole element (s == last == 0).
  {
    NpcContactGrid fast;
    BaselineNpcContactGrid base;
    fast.add(10.f, 10.f);
    base.add(10.f, 10.f);
    fast.eraseSwap(0);
    base.eraseSwap(0);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo1-sole");
    checkCandidatesParity(fast, base, -600.f, 600.f, -600.f, 600.f, outF, outB);
  }

  // Topology 2: 2 elements in SAME cell — both orders: head->s->last and head->last->s.
  // Remember add() prepends to head, so adding 0 then 1 yields chain: head -> 1 -> 0.
  {
    // Case 2a: erase slot 0 (tail), last=1 is head (head -> last -> s).
    NpcContactGrid fast;
    BaselineNpcContactGrid base;
    fast.add(10.f, 10.f); base.add(10.f, 10.f); // slot 0
    fast.add(20.f, 20.f); base.add(20.f, 20.f); // slot 1 (head)
    fast.eraseSwap(0);
    base.eraseSwap(0);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo2a-head-last-s");
    checkCandidatesParity(fast, base, -600.f, 600.f, -600.f, 600.f, outF, outB);
    fast.eraseSwap(0);
    base.eraseSwap(0);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo2a-drain");
  }
  {
    // Case 2b: make chain head -> 0 -> 1 (by moving 0 out & back), then erase slot 0 (head -> s -> last).
    NpcContactGrid fast;
    BaselineNpcContactGrid base;
    fast.add(10.f, 10.f); base.add(10.f, 10.f); // slot 0
    fast.add(20.f, 20.f); base.add(20.f, 20.f); // slot 1 (head)
    fast.move(0, 1000.f, 1000.f); base.move(0, 1000.f, 1000.f);
    fast.move(0, 10.f, 10.f);     base.move(0, 10.f, 10.f); // now head -> 0 -> 1
    fast.eraseSwap(0);
    base.eraseSwap(0);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo2b-head-s-last");
    checkCandidatesParity(fast, base, -600.f, 600.f, -600.f, 600.f, outF, outB);
  }

  // Topology 3 & 4: 4 elements in SAME cell, s & last adjacent in both directions, plus non-adjacent.
  // Adding 0, 1, 2, 3 in same cell produces chain: head -> 3 -> 2 -> 1 -> 0.
  for(size_t eraseIdx = 0; eraseIdx < 4; ++eraseIdx) {
    NpcContactGrid fast;
    BaselineNpcContactGrid base;
    for(int i = 0; i < 4; ++i) {
      fast.add(10.f + float(i), 10.f);
      base.add(10.f + float(i), 10.f);
      }
    fast.eraseSwap(eraseIdx);
    base.eraseSwap(eraseIdx);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo3-same-cell-4");
    checkCandidatesParity(fast, base, -600.f, 600.f, -600.f, 600.f, outF, outB);
    }

  // Topology 5: 5 elements in SAME cell, move slot 2 to head -> head -> 2 -> 4 -> 3 -> 1 -> 0,
  // erase slot 2 (head -> s -> last -> tail).
  {
    NpcContactGrid fast;
    BaselineNpcContactGrid base;
    for(int i = 0; i < 5; ++i) {
      fast.add(10.f, 10.f);
      base.add(10.f, 10.f);
      }
    fast.move(2, 2000.f, 2000.f); base.move(2, 2000.f, 2000.f);
    fast.move(2, 10.f, 10.f);     base.move(2, 10.f, 10.f); // head -> 2 -> 4 -> 3 -> 1 -> 0
    fast.eraseSwap(2);
    base.eraseSwap(2);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo5-head-s-last-tail");
    checkCandidatesParity(fast, base, -600.f, 600.f, -600.f, 600.f, outF, outB);
  }

  // Topology 6: s and last in DIFFERENT cells (head/mid/tail/sole combinations).
  {
    NpcContactGrid fast;
    BaselineNpcContactGrid base;
    // Cell A: slots 0, 1, 2 (head -> 2 -> 1 -> 0)
    // Cell B: slots 3, 4, 5 (head -> 5 -> 4 -> 3)
    for(int i = 0; i < 3; ++i) { fast.add(10.f, 10.f); base.add(10.f, 10.f); }
    for(int i = 0; i < 3; ++i) { fast.add(1000.f, 1000.f); base.add(1000.f, 1000.f); }
    // Erase mid of A (slot 1), last=5 is head of B.
    fast.eraseSwap(1); base.eraseSwap(1);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo6-diff-cells-1");
    checkCandidatesParity(fast, base, -600.f, 2000.f, -600.f, 2000.f, outF, outB);
    // Erase head of A (slot 2), last=4 is head of B.
    fast.eraseSwap(2); base.eraseSwap(2);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo6-diff-cells-2");
    checkCandidatesParity(fast, base, -600.f, 2000.f, -600.f, 2000.f, outF, outB);
    // Erase tail of A (slot 0), last=3 is sole of B (now moved to slot 0).
    fast.eraseSwap(0); base.eraseSwap(0);
    NpcContactGridContractAccess::verifyInvariants(fast, "topo6-diff-cells-3");
    checkCandidatesParity(fast, base, -600.f, 2000.f, -600.f, 2000.f, outF, outB);
  }
  }

void testKnuthRChurnAndDifferentialFuzz() {
  // Part 1: Heavy single-occupancy cell churn (forces dense Knuth-R backward shifts & wrap-around).
  {
    NpcContactGrid fast;
    BaselineNpcContactGrid base;
    std::vector<size_t> outF, outB;
    for(int i = 0; i < 1000; ++i) {
      const float x = float(i % 40) * 512.f + 10.f;
      const float z = float(i / 40) * 512.f + 10.f;
      fast.add(x, z);
      base.add(x, z);
      }
    NpcContactGridContractAccess::verifyInvariants(fast, "knuth-r-fill-1000");

    // Erase every even slot from high to low.
    for(int i = 998; i >= 0; i -= 2) {
      fast.eraseSwap(size_t(i));
      base.eraseSwap(size_t(i));
      }
    NpcContactGridContractAccess::verifyInvariants(fast, "knuth-r-erase-half");
    checkCandidatesParity(fast, base, 0.f, 25000.f, 0.f, 25000.f, outF, outB);

    // Move remaining 500 slots into completely disjoint negative cells, then erase 480.
    for(size_t i = 0; i < fast.size(); ++i) {
      const float x = -float((i % 25) + 1) * 512.f - 5.f;
      const float z = -float((i / 25) + 1) * 512.f - 5.f;
      fast.move(i, x, z);
      base.move(i, x, z);
      }
    NpcContactGridContractAccess::verifyInvariants(fast, "knuth-r-move-500");
    checkCandidatesParity(fast, base, -20000.f, 25000.f, -20000.f, 25000.f, outF, outB);

    for(int i = 0; i < 480; ++i) {
      fast.eraseSwap(0);
      base.eraseSwap(0);
      }
    NpcContactGridContractAccess::verifyInvariants(fast, "knuth-r-drain-480");
    checkCandidatesParity(fast, base, -20000.f, 25000.f, -20000.f, 25000.f, outF, outB);
  }

  // Part 2: 100,000-op randomized differential fuzz vs BaselineNpcContactGrid.
  {
    NpcContactGrid fast;
    BaselineNpcContactGrid base;
    std::mt19937 rng(0x5A17C0DEu);
    std::uniform_real_distribution<float> posDist(-6000.f, 6000.f);
    std::uniform_real_distribution<float> smallStep(-300.f, 300.f);
    std::uniform_real_distribution<float> radDist(0.f, 1100.f);
    std::vector<std::pair<float, float>> coords;
    std::vector<size_t> outF, outB;

    constexpr int kOps = 100000;
    for(int op = 0; op < kOps; ++op) {
      const uint32_t roll = static_cast<uint32_t>(rng() % 100u);
      if(coords.empty() || (roll < 30u && coords.size() < 400u)) {
        const float x = posDist(rng);
        const float z = posDist(rng);
        fast.add(x, z);
        base.add(x, z);
        coords.emplace_back(x, z);
        }
      else if(roll < 60u) {
        const size_t s = rng() % coords.size();
        // Mix small (often same-cell) and large (cross-cell) moves.
        const bool big = (rng() % 3u) == 0u;
        const float x = big ? posDist(rng) : (coords[s].first + smallStep(rng));
        const float z = big ? posDist(rng) : (coords[s].second + smallStep(rng));
        fast.move(s, x, z);
        base.move(s, x, z);
        coords[s] = {x, z};
        }
      else if(roll < 82u) {
        const size_t s = rng() % coords.size();
        fast.eraseSwap(s);
        base.eraseSwap(s);
        coords[s] = coords.back();
        coords.pop_back();
        }
      else {
        const float cx = posDist(rng);
        const float cz = posDist(rng);
        const float r  = radDist(rng);
        fast.candidates(cx, cz, r, outF);
        base.candidates(cx, cz, r, outB);
        if(outF != outB) {
          std::fprintf(stderr, "FUZZ FAIL at op=%d: fast.size=%zu base.size=%zu\n",
                       op, outF.size(), outB.size());
          ++g_failCount;
          return;
          }
        }
      if((op & 4095) == 4095)
        NpcContactGridContractAccess::verifyInvariants(fast, "fuzz-checkpoint");
      }
    NpcContactGridContractAccess::verifyInvariants(fast, "fuzz-final");
  }
  }

void testZeroAllocAndCrowdedTableCap() {
  // 1. Crowded square: 10,000 NPCs in 32 cells must keep tableCapacity() == 64 (1 KB in L1!).
  {
    NpcContactGrid grid;
    for(int i = 0; i < 10000; ++i) {
      const int cellIdx = i & 31;
      const float x = float(cellIdx & 7) * 512.f + float(i % 500);
      const float z = float(cellIdx >> 3) * 512.f + float((i * 7) % 500);
      grid.add(x, z);
      }
    NpcContactGridContractAccess::verifyInvariants(grid, "crowded-10k-32cells");
    CHECK(grid.size() == 10000);
    CHECK(grid.occupiedCells() == 32);
    CHECK(grid.tableCapacity() == 64);

    // Steady-state moves (same-cell & cross-cell within the 32 cells), eraseSwap+add churn,
    // and candidatesBox with reused output buffer must do ZERO heap allocations.
    std::vector<size_t> out;
    out.reserve(10000);
    grid.candidatesBox(0.f, 4096.f, 0.f, 2048.f, out);
    CHECK(out.size() == 10000);

    if(kAllocCountingEnabled) {
      ScopedAllocCounter ac;
      for(int i = 0; i < 2000; ++i) {
        const size_t s = size_t((i * 13) % 10000);
        const int targetCell = (i * 5) & 31;
        const float x = float(targetCell & 7) * 512.f + 123.f;
        const float z = float(targetCell >> 3) * 512.f + 456.f;
        grid.move(s, x, z);
        }
      for(int i = 0; i < 1000; ++i) {
        const size_t s = size_t((i * 29) % 10000);
        grid.eraseSwap(s);
        const int targetCell = (i * 11) & 31;
        grid.add(float(targetCell & 7) * 512.f + 200.f,
                 float(targetCell >> 3) * 512.f + 200.f);
        }
      for(int i = 0; i < 50; ++i) {
        const float x = float(i & 7) * 512.f + 250.f;
        const float z = float((i >> 3) & 3) * 512.f + 250.f;
        grid.candidates(x, z, 250.f, out);
        }
      CHECK(ac.count() == 0);
      if(ac.count() != 0) {
        std::fprintf(stderr, "Expected 0 allocs in steady-state NpcContactGrid, got %llu (%llu B)\n",
                     static_cast<unsigned long long>(ac.count()),
                     static_cast<unsigned long long>(ac.bytes()));
        }
      }
    NpcContactGridContractAccess::verifyInvariants(grid, "crowded-10k-post-churn");
  }
  }

// Live DynamicWorld + NpcBodyList::del integration test (both cells enabled and disabled).
void testDynamicWorldNpcBodyList(bool cellsEnabled) {
  using R = NpcBodyRayContract;
  asset::ModelHierarchy hierarchy{};
  hierarchy.collision_bbox.min = {-25.f, 0.f, -25.f};
  hierarchy.collision_bbox.max = {25.f, 180.f, 25.f};
  Skeleton shape(hierarchy, nullptr, "NPCCONTACTGRID_CONTRACT_SHAPE");

  DynamicWorld world(nullptr, asset::WorldMesh{});

  // 1. Exact frozen NPC replacement scenario (mirrors physics_contract_npc.cpp).
  {
    auto first  = world.addGhostObj(&shape);
    auto middle = world.addGhostObj(&shape);
    auto last   = world.addGhostObj(&shape);
    first.setPosition({0.f, 0.f, 0.f});
    middle.setPosition({200.f, 0.f, 0.f});
    last.setPosition({400.f, 0.f, 0.f});
    int idFirst = 1, idMid = 2, idLast = 3;
    auto* npcFirst = reinterpret_cast<Npc*>(&idFirst);
    auto* npcMid   = reinterpret_cast<Npc*>(&idMid);
    auto* npcLast  = reinterpret_cast<Npc*>(&idLast);
    first.setUserPointer(npcFirst);
    middle.setUserPointer(npcMid);
    last.setUserPointer(npcLast);

    world.tick(0);
    world.tick(0); // freeze all three

    // Replace first (calls del on frozen[0]), then move last.
    first = world.addGhostObj(&shape);
    first.setUserPointer(npcFirst);
    first.setPosition({-600.f, 0.f, 0.f});
    last.setPosition({1000.f, 0.f, 0.f});

    CHECK(world.rayNpc({900.f, 90.f, 0.f}, {1100.f, 90.f, 0.f}, nullptr).npcHit == npcLast);
    CHECK(world.rayNpc({100.f, 90.f, 0.f}, {300.f, 90.f, 0.f}, nullptr).npcHit == npcMid);
    CHECK(world.rayNpc({-700.f, 90.f, 0.f}, {-500.f, 90.f, 0.f}, nullptr).npcHit == npcFirst);
    CHECK(world.rayNpc({-50.f, 90.f, 0.f}, {50.f, 90.f, 0.f}, nullptr).npcHit == nullptr);
  }

  // 2. Active & frozen suspendBody / resumeBody / setPosition / ~NpcItem lifecycle.
  {
    constexpr int kCount = 24;
    std::vector<DynamicWorld::NpcItem> items;
    std::vector<int> tokens(kCount, 0);
    items.reserve(kCount);
    for(int i = 0; i < kCount; ++i) {
      items.push_back(world.addGhostObj(&shape));
      items.back().setUserPointer(reinterpret_cast<Npc*>(&tokens[size_t(i)]));
      items.back().setPosition({float(i) * 300.f, 0.f, float(i % 5) * 300.f});
      }
    // Move active items (exercises implSetPosition with cells!=nullptr and cells==nullptr).
    for(int i = 0; i < kCount; ++i)
      items[size_t(i)].setPosition({float(i) * 300.f + 600.f, 0.f, float(i % 5) * 300.f + 600.f});

    // Suspend half while active, resume quarter.
    for(int i = 0; i < kCount; i += 2)
      items[size_t(i)].suspendBody();
    for(int i = 0; i < kCount; i += 4)
      items[size_t(i)].resumeBody();

    // Freeze everything.
    world.tick(0);
    world.tick(0);
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "lifecycle-all-frozen");

    // Move one frozen NPC across a cell boundary (promotes to active), then delete neighbors.
    items[3].setPosition({10000.f, 0.f, 0.f});
    items[1].suspendBody();
    items[5].suspendBody();
    items[7].setLogical(true);
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "lifecycle-promote-and-suspend");
    CHECK(!items[7].hasBody() && items[7].isLogical());
    CHECK(world.rayNpc({9900.f, 90.f, 0.f}, {10100.f, 90.f, 0.f}, nullptr).npcHit ==
          reinterpret_cast<Npc*>(&tokens[3]));
    world.tick(0);
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "lifecycle-post-tick");
    CHECK(world.rayNpc({9900.f, 90.f, 0.f}, {10100.f, 90.f, 0.f}, nullptr).npcHit ==
          reinterpret_cast<Npc*>(&tokens[3]));
  }

  // 3. Mass freeze-then-delete (2,000 frozen NPCs): exercises O(1) swap-tail eraseSwap
  //    on frozenCells and full drain to empty.
  {
    constexpr int kMass = 2000;
    std::vector<DynamicWorld::NpcItem> crowd;
    std::vector<int> tokens(kMass, 0);
    crowd.reserve(kMass);
    for(int i = 0; i < kMass; ++i) {
      crowd.push_back(world.addGhostObj(&shape));
      crowd.back().setUserPointer(reinterpret_cast<Npc*>(&tokens[size_t(i)]));
      crowd.back().setPosition({float(i) * 150.f, 0.f, 0.f});
      }
    world.tick(0);
    world.tick(0); // all 2,000 now frozen in frozenCells
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "mass-all-frozen");

    // Delete first 1,800 frozen NPCs via O(1) swap-tail erase.
    const auto t0 = Clock::now();
    for(int i = 0; i < 1800; ++i)
      crowd[size_t(i)].suspendBody();
    const double usMassDel = std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "mass-after-1800-del");

    // Survivors [1800..1999] must remain intact and queryable (including moving a survivor).
    const float survX = float(1900) * 150.f;
    CHECK(world.rayNpc({survX - 60.f, 90.f, 0.f}, {survX + 60.f, 90.f, 0.f}, nullptr).npcHit ==
          reinterpret_cast<Npc*>(&tokens[1900]));
    // Deleted NPC must not be hit.
    const float delX = float(500) * 150.f;
    CHECK(world.rayNpc({delX - 60.f, 90.f, 0.f}, {delX + 60.f, 90.f, 0.f}, nullptr).npcHit == nullptr);

    // Move a surviving frozen NPC after swap-tail erase to confirm its cached body->frozen index is exact.
    crowd[1900].setPosition({-2500.f, 0.f, 0.f});
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "mass-after-survivor-move");
    CHECK(world.rayNpc({-2560.f, 90.f, 0.f}, {-2440.f, 90.f, 0.f}, nullptr).npcHit ==
          reinterpret_cast<Npc*>(&tokens[1900]));

    // Delete remaining 200 to drain frozen completely.
    for(int i = 1800; i < kMass; ++i)
      crowd[size_t(i)].suspendBody();
    world.tick(0);
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "mass-after-drain");

    // Re-add one NPC after full drain to ensure clean state.
    crowd[0].resumeBody();
    crowd[0].setPosition({4200.f, 0.f, 0.f});
    CHECK(world.rayNpc({4140.f, 90.f, 0.f}, {4260.f, 90.f, 0.f}, nullptr).npcHit ==
          reinterpret_cast<Npc*>(&tokens[0]));

    std::printf("DynamicWorld NpcBodyList::del (%s): 1800/2000 frozen suspendBody in %.1f us (%.2f us/npc)\n",
                cellsEnabled ? "cells=ON" : "cells=OFF", usMassDel, usMassDel / 1800.0);
  }
  }

// A crowd with people, wide creatures, walkers between two steps and disabled bodies.
struct RayCrowd final {
  // people: nobody larger, whose reach would widen every query and hide a missing margin.
  RayCrowd(DynamicWorld& world, size_t count, float span, uint32_t seed, bool people = false) : world(world), span(span), rng(seed) {
    for(size_t i = 0; i < 3; ++i) {
      static constexpr float half[3] = {25.f, 90.f, 260.f}, height[3] = {180.f, 130.f, 420.f};
      asset::ModelHierarchy h{};
      // off centre: the middle of the box turns with the body
      h.collision_bbox.min = {-half[i], 0.f, -half[i] * 0.5f};
      h.collision_bbox.max = {half[i] * 0.6f, height[i], half[i]};
      shapes[i] = std::make_unique<Skeleton>(h, nullptr, "NPC_RAY_CONTRACT_SHAPE");
      }
    tokens.resize(count);
    cursors.resize(count);
    items.reserve(count);
    for(size_t i = 0; i < count; ++i) {
      items.push_back(world.addGhostObj(shapes[people ? 0 : (i % 50 == 0 ? 2 : (i % 7 == 0 ? 1 : 0))].get()));
      items[i].setUserPointer(&tokens[i]);
      items[i].setPosition(point());
      items[i].setRotation(coord(0.f, 360.f));
      }
    }

  float coord(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); }
  Tempest::Vec3 point() { return {coord(-span, span), coord(-150.f, 150.f), coord(-span, span)}; }

  void walk(size_t i) {
    auto c = std::make_unique<NpcWalkCursor>();
    const auto at    = items[i].position();
    const float yaw  = coord(0.f, 6.28f);
    c->epoch  = &epoch;
    c->start  = epoch.frame;
    c->anchor = {at, 0.f, 0, 0};
    c->target = at + Tempest::Vec3{std::cos(yaw), 0.f, std::sin(yaw)} * 230.f;
    c->from   = at;
    c->lo     = at - Tempest::Vec3{240.f, 30.f, 240.f};
    c->hi     = at + Tempest::Vec3{240.f, 30.f, 240.f};
    c->advance = [](const NpcWalkCursor& w, const NpcWalkCursor::Pose& p, NpcWalkCursor::Step) {
      auto next = p;
      next.position += (w.target - w.from) * (1.f / float(NpcWalkCursor::Capacity));
      next.degrees  += 7.f;
      return next;
      };
    cursors[i] = std::move(c);
    items[i].setWalkCursor(cursors[i].get());
    }

  void stopWalks() {
    for(size_t i = 0; i < items.size(); ++i)
      if(cursors[i] != nullptr) {
        items[i].setWalkCursor(nullptr);
        cursors[i].reset();
        }
    }

  DynamicWorld&                              world;
  float                                      span;
  std::mt19937                               rng;
  NpcWalkCursor::Epoch                       epoch;
  std::unique_ptr<Skeleton>                  shapes[3];
  std::vector<int>                           tokens;
  std::vector<std::unique_ptr<NpcWalkCursor>> cursors;
  std::vector<DynamicWorld::NpcItem>         items;
  };

// Answers only what a pair of NPCs asks: who of them walks on the graph.
struct ContactHost final : PhysicsHost {
  std::unordered_set<const Npc*> graph;
  std::vector<const Npc*>        finished;
  std::vector<const Item*>       disabled;

  std::string_view name() const override { return "contacts"; }
  uint64_t tickCount() const override { return 0; }
  void setOriginalClothVisible(bool) override {}
  PhysicalSpell physicalSpell(int32_t) const override { return PhysicalSpell::None; }
  std::weak_ptr<void> npcHandle(Npc&) const override { return {}; }
  Npc* resolveNpc(const std::shared_ptr<void>&) const override { return nullptr; }
  std::string npcTraceName(const Npc&) const override { return {}; }
  std::string_view npcSymbolName(const Npc*) const override { return {}; }
  Tempest::Vec3 npcPosition(const Npc&) const override { return {}; }
  uint64_t npcTickCount(const Npc&) const override { return 0; }
  bool npcUsesSimplifiedMovement(const Npc& npc) const override { return graph.contains(&npc); }
  uint32_t npcCreationSeq(const Npc&) const override { return 0; }
  void finishNpcSupport(Npc& npc, uint64_t) override { finished.push_back(&npc); }
  bool npcBodySinks(const Npc&) const override { return false; }
  ItemMaterial itemMaterial(const Item&) const override { return ItemMaterial(0); }
  std::string_view itemVisual(const Item&) const override { return {}; }
  bool isPlacedItem(const Item&) const override { return false; }
  uint32_t placedItemZenId(const Item&) const override { return uint32_t(-1); }
  void setPhysicsMatrix(Item&, const Tempest::Matrix4x4&) override {}
  void setPhysicsDisable(Item& item) override { disabled.push_back(&item); }
  size_t wakeItems(const Tempest::Vec3&, const Tempest::Vec3&, std::span<const ItemWakeStroke>, size_t) override { return 0; }
  void itemHit(Item&, asset::MaterialGroup, float, float) override {}
  };

// #2543: after the physics step exactly the NPCs on a body able to move finish their step, in the order of the lists.
void testRidersOfMovingSupports() {
  using R = NpcBodyRayContract;
  constexpr float slope = .785398163f;
  asset::ModelHierarchy h{};
  h.collision_bbox.min = {-20.f, -90.f, -20.f};
  h.collision_bbox.max = {20.f, 90.f, 20.f};
  Skeleton     shape(h, nullptr, "NPC_RIDER_CONTRACT_SHAPE");
  Settings     settings; // a tick with a host reads them: the defaults, there are no such files
  settings.load(u"no-such-folder/system.ini", u"no-such-folder/user.ini");
  settings.refreshPhysicsFlags();
  ContactHost  host;
  DynamicWorld world(nullptr, asset::WorldMesh{});
  R::setHost(world, host);

  const auto at = [](float x, float y, float z) {
    Tempest::Matrix4x4 m;
    m.identity();
    m.translate(x, y, z);
    return m;
    };
  auto floor = world.collision().addCollisionBody(new JPH::BoxShape(JPH::Vec3(100, .5f, 100)), at(0, -50, 0), .7f,
                                                  DynamicWorld::C_Landscape);
  auto platform = world.collision().addCollisionBody(new JPH::BoxShape(JPH::Vec3(20, .1f, 2)), at(0, 90, 0), .7f,
                                                     DynamicWorld::C_Object, true);

  constexpr int Count = 12;
  int  ids[Count] = {};
  const auto npc = [&](int i) { return reinterpret_cast<Npc*>(&ids[i]); };
  std::vector<DynamicWorld::NpcItem> items;
  for(int i = 0; i < Count; ++i) {
    items.push_back(world.addGhostObj(&shape));
    items.back().setUserPointer(npc(i));
    // The odd ones stand on the ground beside the platform.
    const bool rides = i % 2 == 0;
    items.back().setPosition({float(i) * 150.f - 900.f, rides ? 100.f : 0.f, rides ? 0.f : 1000.f});
    }
  const auto stand = [&](int i) {
    return items[size_t(i)].moveVirtual({}, 17, 50.f, slope, 80.f, nullptr).grounded;
    };
  // The support list fills in another order than the NPC lists.
  for(int i = Count - 1; i >= 0; --i)
    CHECK(stand(i));

  std::unordered_set<const Npc*> riders;
  for(int i = 0; i < Count; i += 2)
    riders.insert(npc(i));
  const auto check = [&]() {
    host.finished.clear();
    R::tickWithHost(world, 17);
    // The tick first freezes those who rest: the order is the one it leaves.
    std::vector<const Npc*> expected;
    for(const auto* i : R::order(world))
      if(riders.contains(i) && !host.graph.contains(i))
        expected.push_back(i);
    CHECK(host.finished == expected);
    return expected.size();
    };
  CHECK(check() == 6);
  // Some keep moving and stay active, the rest freeze.
  for(int i = 0; i < 3; ++i) {
    CHECK(stand(4) && stand(10));
    items[10].setPosition(items[10].position());
    CHECK(stand(10));
    CHECK(check() == 6);
    }
  CHECK(R::active(world) != 0 && R::frozen(world) != 0);

  host.graph.insert(npc(2)); // walks on the graph
  CHECK(check() == 5);
  items[6].suspendBody();
  riders.erase(npc(6));
  CHECK(check() == 4);
  items[8] = DynamicWorld::NpcItem();
  riders.erase(npc(8));
  CHECK(check() == 3);
  items[0].setPosition({0.f, 0.f, -1000.f}); // teleported to the ground
  riders.erase(npc(0));
  CHECK(check() == 2 && stand(0) && check() == 2);
  items[1].setPosition({300.f, 100.f, 0.f}); // and one up from it
  riders.insert(npc(1));
  CHECK(stand(1) && check() == 3);
  }

// #2543: a sleeping item keeps its body while any character is within reach, judged by where they stand now.
void testSleepingItemsNearCharacters() {
  constexpr float reach = DynamicWorld::characterItemRange;
  ContactHost    host;
  CollisionWorld world(&host);
  int            ids[3] = {};
  std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> bodies;
  const auto item = [&](int i) { return reinterpret_cast<Item*>(&ids[i]); };
  for(int i = 0; i < 3; ++i) {
    Tempest::Matrix4x4 m;
    m.identity();
    m.translate(float(i) * 1000.f, 0.f, 0.f);
    bodies.push_back(world.addDynamicBody(new JPH::BoxShape(JPH::Vec3(.1f, .1f, .1f)), m, .7f, 1.f,
                                          DynamicWorld::C_Item, true));
    bodies.back()->setPayload(item(i), DynamicWorld::P_Item);
    }
  const auto dropped = [&] {
    host.disabled.clear();
    world.tick(17);
    std::sort(host.disabled.begin(), host.disabled.end());
    return host.disabled;
    };
  using Items = std::vector<const Item*>;

  std::vector<std::unique_ptr<CollisionWorld::VirtualCharacter>> walkers;
  for(int i = 0; i < 3; ++i)
    walkers.push_back(world.createVirtualCharacter(25, 180, {float(i) * 1000.f, 0.f, reach - 1.f}));
  CHECK(dropped() == Items());
  walkers[1]->setPosition({1000.f, 0.f, reach + 1.f});
  CHECK(dropped() == Items({item(1)}));
  walkers[1]->setPosition({1000.f, 0.f, 0.f});
  CHECK(dropped() == Items());
  walkers[0].reset(); // the last one takes its slot
  CHECK(dropped() == Items({item(0)}));
  walkers[2].reset();
  CHECK(dropped() == Items({item(0), item(2)}));
  walkers[1].reset();
  CHECK(dropped() == Items({item(0), item(1), item(2)}));
  }

// #2398: an active NPC next to the only frozen one.
void testLoneFrozenNeighbour() {
  using R = NpcBodyRayContract;
  asset::ModelHierarchy h{};
  h.collision_bbox.min = {-20.f, -50.f, -20.f};
  h.collision_bbox.max = {20.f, 50.f, 20.f};
  Skeleton     shape(h, nullptr, "NPC_CONTACT_CONTRACT_SHAPE");
  ContactHost  host;
  DynamicWorld world(nullptr, asset::WorldMesh{});
  NpcBodyRayContract::setHost(world, host);
  int          ids[3] = {};
  const auto   npc = [&](int i) { return reinterpret_cast<Npc*>(&ids[i]); };

  auto a = world.addGhostObj(&shape);
  a.setUserPointer(npc(0));
  a.setPosition({0.f, 0.f, 0.f});
  CHECK(!R::contact(world, a).hit); // alone, in the active list
  NpcBodyRayContract::tick(world);
  NpcBodyRayContract::tick(world);
  CHECK(a.isWalkFrozen() && !R::contact(world, a).hit); // alone, in the frozen list
  a.suspendBody();

  auto b = world.addGhostObj(&shape);
  b.setUserPointer(npc(1));
  b.setPosition({30.f, 0.f, 0.f});
  NpcBodyRayContract::tick(world);
  NpcBodyRayContract::tick(world);
  a.resumeBody();
  CHECK(!a.isWalkFrozen() && b.isWalkFrozen());
  const auto lone = R::contact(world, a);
  CHECK(lone.hit && lone.npc == npc(1) && std::abs(lone.depth - 5.f) < 0.001f && lone.normal.x < 0.f);
  CHECK(lone == R::contactScan(world, npc(0)));

  // Another one far away along Z changes nothing.
  a.suspendBody();
  auto c = world.addGhostObj(&shape);
  c.setUserPointer(npc(2));
  c.setPosition({35.f, 0.f, 1000.f});
  NpcBodyRayContract::tick(world);
  NpcBodyRayContract::tick(world);
  a.resumeBody();
  CHECK(b.isWalkFrozen() && c.isWalkFrozen());
  CHECK(R::contact(world, a) == lone);
  c.suspendBody();

  // Disabled bodies and walkers of the graph stay out of it.
  b.setEnable(false);
  CHECK(!R::contact(world, a).hit);
  b.setEnable(true);
  host.graph = {npc(1)};
  CHECK(!R::contact(world, a).hit);
  host.graph = {npc(0)};
  CHECK(!R::contact(world, a).hit);
  host.graph.clear();
  CHECK(R::contact(world, a) == lone);

  // The neighbour starts moving: a step in place, a long one, a teleport that wakes it.
  b.setPosition({28.f, 0.f, 0.f});
  CHECK(R::contact(world, a).hit && R::contact(world, a).npc == npc(1) && R::contact(world, a) == R::contactScan(world, npc(0)));
  b.setPosition({228.f, 0.f, 0.f});
  CHECK(b.isWalkFrozen() && !R::contact(world, a).hit);
  b.setPosition({828.f, 0.f, 0.f});
  CHECK(!b.isWalkFrozen() && !R::contact(world, a).hit);
  b.setPosition({30.f, 0.f, 0.f});
  CHECK(R::contact(world, a) == lone);
  }

// A passage one NPC wide with somebody standing in it, walked from both ends.
void testNarrowPassage() {
  asset::ModelHierarchy h{};
  h.collision_bbox.min = {-25.f, 0.f, -25.f};
  h.collision_bbox.max = {25.f, 180.f, 25.f};
  Skeleton shape(h, nullptr, "NPC_PASSAGE_CONTRACT_SHAPE");

  // Floor and two walls 90 cm apart, both faces of each.
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].group = asset::MaterialGroup::STONE;
  const auto quad = [&](Tempest::Vec3 p0, Tempest::Vec3 p1, Tempest::Vec3 p2, Tempest::Vec3 p3) {
    const uint32_t at = uint32_t(mesh.vertices.size());
    for(const auto& p : {p0, p1, p2, p3})
      mesh.vertices.push_back({p.x, p.y, p.z});
    for(uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u, 0u, 2u, 1u, 0u, 3u, 2u})
      mesh.polygons.vertex_indices.push_back(at + i);
    mesh.polygons.material_indices.insert(mesh.polygons.material_indices.end(), 4, 0);
    };
  quad({-1000, 0, -1000}, {-1000, 0, 1000}, {1000, 0, 1000}, {1000, 0, -1000});
  for(float z : {-45.f, 45.f})
    quad({-300, 0, z}, {-300, 400, z}, {300, 400, z}, {300, 0, z});

  for(const bool blocked : {false, true})
    for(const bool native : {false, true})
      for(const float side : {-1.f, 1.f}) {
        ContactHost  host;
        DynamicWorld world(nullptr, mesh);
        NpcBodyRayContract::setHost(world, host);
        int          ids[2] = {};
        auto standing = world.addGhostObj(&shape);
        standing.setUserPointer(reinterpret_cast<Npc*>(&ids[0]));
        standing.setPosition({0.f, 0.f, 0.f});
        if(!blocked)
          standing.suspendBody();
        NpcBodyRayContract::tick(world);
        NpcBodyRayContract::tick(world);
        auto walker = world.addGhostObj(&shape);
        walker.setUserPointer(reinterpret_cast<Npc*>(&ids[1]));
        walker.setPosition({200.f * side, 0.f, 0.f});
        CHECK(!blocked || standing.isWalkFrozen());
        const Npc* met = nullptr;
        for(int i = 0; i < 80; ++i) {
          const Tempest::Vec3 step{-5.f * side, 0.f, 0.f};
          if(native) {
            const auto moved = walker.moveVirtual(step, 17, 50.f, 0.785f, 80.f);
            if(moved.collision.npc != nullptr)
              met = moved.collision.npc;
            } else {
            DynamicWorld::CollisionTest hit;
            walker.tryMove(walker.position() + step, hit);
            if(hit.npc != nullptr)
              met = hit.npc;
            }
          }
        const float x = walker.position().x * side;
        std::printf("Passage %s, %s, from %s: stopped at %.1f cm\n", blocked ? "with a standing NPC" : "empty",
                    native ? "CharacterVirtual" : "tryMove", side < 0 ? "the left" : "the right", double(x));
        if(blocked)
          CHECK(x > 35.f && x < 60.f && met == reinterpret_cast<const Npc*>(&ids[0]));
        else
          CHECK(x < -150.f && met == nullptr);
        }
  }

void checkContactParity(RayCrowd& crowd, size_t& hits, int line) {
  using R = NpcBodyRayContract;
  size_t wrong = 0;
  for(size_t i = 0; i < crowd.items.size(); ++i) {
    const auto& it   = crowd.items[i];
    const auto  want = R::contactScan(crowd.world, &crowd.tokens[i]);
    hits  += want.hit ? 1u : 0u;
    wrong += (R::contact(crowd.world, it) == want) ? 0u : 1u;
    }
  if(wrong != 0)
    std::fprintf(stderr, "FAIL line %d: contacts of %zu NPCs differ from the scan\n", line, wrong);
  g_failCount += int(wrong != 0);
  }

void testNpcContacts() {
  using R = NpcBodyRayContract;
  ContactHost  host;
  DynamicWorld world(nullptr, asset::WorldMesh{});
  NpcBodyRayContract::setHost(world, host);
  RayCrowd     crowd(world, 1200, 3000.f, 0x2398u);
  size_t       hits = 0;
  checkContactParity(crowd, hits, __LINE__);
  NpcBodyRayContract::tick(world);
  NpcBodyRayContract::tick(world);
  for(size_t i = 0; i < crowd.items.size(); i += 9)
    host.graph.insert(reinterpret_cast<const Npc*>(&crowd.tokens[i]));
  checkContactParity(crowd, hits, __LINE__);
  // Steps in place and teleports across 2D frozenCells.
  for(int round = 0; round < 3; ++round) {
    for(size_t i = size_t(round); i < crowd.items.size(); i += 2)
      crowd.items[i].setPosition(crowd.items[i].position() + Tempest::Vec3{crowd.coord(-25.f, 25.f), 0.f, crowd.coord(-25.f, 25.f)});
    CHECK(R::frozen(world) > 600);
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "contacts-step-in-place");
    checkContactParity(crowd, hits, __LINE__);
    }
  for(size_t i = 0; i < crowd.items.size(); i += 5)
    crowd.items[i].setPosition(crowd.point());
  NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "contacts-teleport");
  checkContactParity(crowd, hits, __LINE__);
  CHECK(hits > 1000);
  }

struct RayParity final {
  size_t rays = 0, ones = 0, alls = 0, visited = 0, scanned = 0;
  };

void checkRayParity(RayCrowd& crowd, RayParity& sum, int line) {
  using R = NpcBodyRayContract;
  std::vector<const Npc*> got, want;
  size_t wrong = 0;
  for(int i = 0; i < 600; ++i) {
    // arrow steps, aimed shots, rays across the world, straight down and of no length
    static constexpr float reach[6] = {60.f, 400.f, 2500.f, 10000.f, 0.f, 0.f};
    const size_t kind = size_t(i % 6);
    // half of the rays start by a body, so that short ones meet something
    const auto  s     = (i & 1) ? crowd.items[size_t(crowd.rng() % crowd.items.size())].position() +
                                  Tempest::Vec3{crowd.coord(-150.f, 150.f), crowd.coord(0.f, 200.f), crowd.coord(-150.f, 150.f)}
                                : crowd.point();
    const float yaw   = crowd.coord(0.f, 6.28f);
    auto        e     = s + Tempest::Vec3{std::cos(yaw), crowd.coord(-0.3f, 0.3f), std::sin(yaw)} * reach[kind];
    if(kind == 4)
      e.y -= 500.f;
    const float extR   = (i % 5 == 0) ? 120.f : ((i % 5 == 1) ? 0.f : 1.f);
    const Npc*  except = (i % 3 == 0) ? reinterpret_cast<const Npc*>(&crowd.tokens[size_t(crowd.rng() % crowd.tokens.size())]) : nullptr;

    float gotAt = 0, wantAt = 0;
    const Npc* one     = R::one(crowd.world, s, e, extR, except, gotAt);
    const Npc* oneWant = R::oneScan(crowd.world, s, e, extR, except, wantAt);
    R::all(crowd.world, s, e, extR, got);
    R::allScan(crowd.world, s, e, extR, want);
    if(one != oneWant || gotAt != wantAt || got != want)
      ++wrong;
    ++sum.rays;
    sum.ones    += (oneWant != nullptr) ? 1u : 0u;
    sum.alls    += want.size();
    sum.visited += R::visited(crowd.world, s, e, extR);
    sum.scanned += R::active(crowd.world) + R::frozen(crowd.world);
    }
  if(wrong != 0)
    std::fprintf(stderr, "FAIL line %d: %zu of 600 rays differ from the scan\n", line, wrong);
  g_failCount += int(wrong != 0);
  }

void testNpcRays(bool cellsEnabled, bool people) {
  using R = NpcBodyRayContract;
  DynamicWorld world(nullptr, asset::WorldMesh{});
  RayCrowd     crowd(world, 1500, 9000.f, 0x2532u, people);
  RayParity    sum;
  CHECK((R::list(world).cells != nullptr) == cellsEnabled);

  // Everyone active.
  CHECK(R::active(world) == 1500 && R::frozen(world) == 0);
  checkRayParity(crowd, sum, __LINE__);

  // Disabled, suspended and removed bodies.
  for(size_t i = 0; i < 1500; i += 11)
    crowd.items[i].setEnable(false);
  for(size_t i = 3; i < 1500; i += 13)
    crowd.items[i].suspendBody();
  checkRayParity(crowd, sum, __LINE__);

  // Walkers seen up to a whole interval away from the point the grid knows.
  for(size_t i = 1; i < 1500; i += 3)
    if(crowd.items[i].hasBody())
      crowd.walk(i);
  CHECK(R::list(world).maxWalkXZ >= 240.f);
  for(uint64_t frame : {1u, 16u, 32u}) {
    crowd.epoch.frame = frame;
    checkRayParity(crowd, sum, __LINE__);
    }
  // Put at a corner of its interval, a walker is up to the whole width of it away from its pose.
  for(size_t i = 1; i < 1500; i += 3)
    if(crowd.items[i].hasBody())
      crowd.items[i].setPosition(crowd.cursors[i]->lo);
  CHECK(R::list(world).maxWalkXZ >= 479.f);
  checkRayParity(crowd, sum, __LINE__);
  crowd.stopWalks();
  checkRayParity(crowd, sum, __LINE__);

  // Everyone frozen in frozenCells, walkers too.
  world.tick(0);
  world.tick(0);
  CHECK(R::active(world) == 0 && R::frozen(world) > 1000);
  NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "rays-all-frozen");
  checkRayParity(crowd, sum, __LINE__);
  for(size_t i = 1; i < 1500; i += 3)
    if(crowd.items[i].hasBody())
      crowd.walk(i);
  crowd.epoch.frame += 31;
  checkRayParity(crowd, sum, __LINE__);
  for(size_t i = 1; i < 1500; i += 6)
    if(crowd.items[i].hasBody())
      crowd.items[i].publishWalkIndex();
  NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "rays-publish-walk");
  checkRayParity(crowd, sum, __LINE__);
  crowd.stopWalks();

  // Frozen bodies that stepped in place (cross-cell movers promote to active).
  world.tick(0);
  for(size_t i = 0; i < 1500; i += 4)
    if(crowd.items[i].hasBody())
      crowd.items[i].setPosition(crowd.items[i].position() + Tempest::Vec3{crowd.coord(-90.f, 90.f), 0.f, crowd.coord(-90.f, 90.f)});
  CHECK(R::frozen(world) > 700);
  NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "rays-step-in-place");
  checkRayParity(crowd, sum, __LINE__);
  {
    const Tempest::Vec3 at = crowd.items[1].position();
    CHECK(R::visited(world, at, at, 0.f) < 700); // still a part of them
  }

  // Half thawed: remaining frozen NPCs stay packed in frozenCells while movers enter body.
  for(size_t i = 0; i < 1500; i += 2)
    crowd.items[i].setPosition(crowd.point());
  CHECK(R::active(world) > 100 && R::frozen(world) > 100);
  NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "rays-half-thawed");
  checkRayParity(crowd, sum, __LINE__);
  world.tick(0);
  checkRayParity(crowd, sum, __LINE__);

  // The rays met bodies, and most bodies were not looked at.
  CHECK(sum.ones > sum.rays / 10 && sum.alls > sum.rays);
  if(cellsEnabled)
    CHECK(sum.visited * 3 < sum.scanned);
  std::printf("NpcBodyList rays (%s, %s): %zu rays, %zu first hits, %zu near, bodies looked at %zu of %zu\n",
              cellsEnabled ? "cells=ON" : "cells=OFF", people ? "people" : "all sizes", sum.rays, sum.ones, sum.alls, sum.visited, sum.scanned);

  // A ray inside the callback of another one, and no allocation once the buffers are warm.
  const Tempest::Vec3 a{-9000.f, 90.f, 0.f}, b{9000.f, 90.f, 300.f};
  std::vector<const Npc*> want, wantBack, inner, outer;
  R::allScan(world, a, b, 50.f, want);
  R::allScan(world, b, a, 0.f, wantBack);
  const auto around = [&](Npc&, float&) { // the bones may ask for a ray as well
    R::all(world, b, a, 0.f, inner);
    CHECK(inner == wantBack);
    return true;
    };
  R::list(world).rayTestAll(a, b, 50.f, around, [&](Npc& npc, float) {
    outer.push_back(&npc);
    R::all(world, b, a, 0.f, inner);
    CHECK(inner == wantBack);
    return false;
    });
  CHECK(want.size() > 5 && wantBack.size() > 5 && want != wantBack && outer == want);
  size_t met = 0;
  const auto sweep = [&] {
    for(int i = 0; i < 32; ++i)
      R::list(world).rayTestAll(a, b, float(i), R::everyBody, [&](Npc&, float) { ++met; return false; });
    };
  sweep();
  ScopedAllocCounter ac;
  sweep();
  CHECK(ac.count() == 0);
  CHECK(met > 0);
  }

// ============================================================================
// candidatesSegment & estimateSegmentCells Differential Parity
// ============================================================================
bool pointWithinChebyshevSegment(double px, double pz, double sx, double sz, double ex, double ez, double r) {
  const double dx = ex - sx;
  const double dz = ez - sz;
  double tLo = 0.0, tHi = 1.0;
  auto clipAxis = [&](double s, double d, double p) -> bool {
    if(d == 0.0)
      return std::abs(s - p) <= r;
    const double a = (p - r - s) / d;
    const double b = (p + r - s) / d;
    tLo = std::max(tLo, std::min(a, b));
    tHi = std::min(tHi, std::max(a, b));
    return tLo <= tHi;
    };
  return clipAxis(sx, dx, px) && clipAxis(sz, dz, pz);
  }

void testCandidatesSegmentParity() {
  std::vector<size_t> segOut, boxOut;

  // 1. Empty grid + non-finite / negative-pad inputs.
  {
    NpcContactGrid emptyGrid;
    emptyGrid.candidatesSegment(0.f, 0.f, 1000.f, 1000.f, 50.f, segOut);
    CHECK(segOut.empty());
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float pinf = std::numeric_limits<float>::infinity();
    const float ninf = -std::numeric_limits<float>::infinity();
    CHECK(NpcContactGrid::estimateSegmentCells(qnan, 0.f, 10.f, 10.f, 5.f) == 0u);
    CHECK(NpcContactGrid::estimateSegmentCells(0.f, pinf, 10.f, 10.f, 5.f) == 0u);
    CHECK(NpcContactGrid::estimateSegmentCells(0.f, 0.f, ninf, 10.f, 5.f) == 0u);
    CHECK(NpcContactGrid::estimateSegmentCells(0.f, 0.f, 10.f, qnan, 5.f) == 0u);
    CHECK(NpcContactGrid::estimateSegmentCells(0.f, 0.f, 10.f, 10.f, qnan) == 0u);
    CHECK(NpcContactGrid::estimateSegmentCells(0.f, 0.f, 10.f, 10.f, pinf) == 0u);
    CHECK(NpcContactGrid::estimateSegmentCells(0.f, 0.f, 10.f, 10.f, -0.01f) == 0u);
    CHECK(NpcContactGrid::estimateSegmentCells(-1e15f, -1e15f, 1e15f, 1e15f, 10.f) ==
          std::numeric_limits<size_t>::max());
  }

  // 2. Boundary +/-512, large finite coords, zero-length, axis-aligned, steep, shallow, diagonal.
  {
    NpcContactGrid grid;
    std::vector<std::pair<float, float>> pts;
    const float edgeCoords[] = {
      -5120.f, -512.01f, -512.f, -511.99f, -0.01f, 0.f, 0.01f,
      511.99f, 512.f, 512.01f, 5120.f, 900000.f, 900512.f, -900000.f
      };
    for(float x : edgeCoords) {
      for(float z : edgeCoords) {
        pts.emplace_back(x, z);
        grid.add(x, z);
        }
      }
    // Dense 2D cloud across [-10000, 10000]^2.
    std::mt19937 rng(0x5E63E47u);
    std::uniform_real_distribution<float> posDist(-10000.f, 10000.f);
    for(int i = 0; i < 4000; ++i) {
      const float x = posDist(rng);
      const float z = posDist(rng);
      pts.emplace_back(x, z);
      grid.add(x, z);
      }
    NpcContactGridContractAccess::verifyInvariants(grid, "segment-parity-grid");

    // Non-finite / negative pad must return empty on non-empty grid too.
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float pinf = std::numeric_limits<float>::infinity();
    grid.candidatesSegment(qnan, 0.f, 100.f, 100.f, 10.f, segOut);
    CHECK(segOut.empty());
    grid.candidatesSegment(0.f, 0.f, 100.f, 100.f, -1.f, segOut);
    CHECK(segOut.empty());
    grid.candidatesSegment(0.f, 0.f, 100.f, pinf, 10.f, segOut);
    CHECK(segOut.empty());

    // Huge finite coords overflow int cells -> SIZE_MAX + emitAllSlots.
    grid.candidatesSegment(-1e15f, -1e15f, 1e15f, 1e15f, 10.f, segOut);
    CHECK(segOut.size() == pts.size());
    for(size_t i = 0; i < segOut.size(); ++i)
      CHECK(segOut[i] == i);

    struct SegCase { float sx, sz, ex, ez, pad; };
    std::vector<SegCase> cases = {
      {0.f, 0.f, 0.f, 0.f, 0.f},                               // zero-length at origin
      {512.f, -512.f, 512.f, -512.f, 1.f},                     // zero-length on cell corner
      {-512.f, 0.f, 512.f, 0.f, 0.f},                          // horizontal on z=0
      {0.f, -5120.f, 0.f, 5120.f, 10.f},                       // vertical on x=0
      {-5000.f, 512.f, 5000.f, 512.5f, 5.f},                   // near-horizontal (|dz| < 1)
      {512.f, -5000.f, 512.5f, 5000.f, 5.f},                   // near-vertical (|dx| < 1)
      {-5000.f, -5000.f, 5000.f, 5000.f, 50.f},                // 14142 cm 45-deg diagonal
      {-8000.f, 1000.f, 8000.f, -1500.f, 75.f},                // shallow diagonal
      {1000.f, -8000.f, -1500.f, 8000.f, 75.f},                // steep diagonal
      {899000.f, 899000.f, 901000.f, 901000.f, 20.f},          // large finite coordinates
      {-901000.f, -5000.f, -899000.f, 5000.f, 20.f}
      };
    const float pads[] = {0.f, 10.f, 64.f, 300.f};
    for(int i = 0; i < 400; ++i) {
      const float sx = posDist(rng);
      const float sz = posDist(rng);
      float ex = posDist(rng);
      float ez = posDist(rng);
      if(i % 10 == 0) {
        ex = sx; ez = sz; // zero-length
        } else if(i % 10 == 1) {
        ez = sz + 0.25f; // shallow near-horizontal
        } else if(i % 10 == 2) {
        ex = sx + 0.25f; // steep near-vertical
        }
      cases.push_back({sx, sz, ex, ez, pads[static_cast<size_t>(i % 4)]});
      }

    std::vector<uint8_t> inBox(pts.size(), 0u);
    std::vector<uint8_t> inSeg(pts.size(), 0u);
    for(const auto& sc : cases) {
      grid.candidatesSegment(sc.sx, sc.sz, sc.ex, sc.ez, sc.pad, segOut);
      const float loX = std::min(sc.sx, sc.ex) - sc.pad - 2.f;
      const float hiX = std::max(sc.sx, sc.ex) + sc.pad + 2.f;
      const float loZ = std::min(sc.sz, sc.ez) - sc.pad - 2.f;
      const float hiZ = std::max(sc.sz, sc.ez) + sc.pad + 2.f;
      grid.candidatesBox(loX, hiX, loZ, hiZ, boxOut);

      for(size_t i = 1; i < segOut.size(); ++i)
        CHECK(segOut[i - 1] < segOut[i]);

      std::fill(inBox.begin(), inBox.end(), 0u);
      std::fill(inSeg.begin(), inSeg.end(), 0u);
      for(size_t s : boxOut)
        inBox[s] = 1u;
      for(size_t s : segOut) {
        CHECK(s < pts.size());
        CHECK(inBox[s] != 0u);
        inSeg[s] = 1u;
        }
      for(size_t s = 0; s < pts.size(); ++s) {
        if(pointWithinChebyshevSegment(static_cast<double>(pts[s].first), static_cast<double>(pts[s].second),
                                       static_cast<double>(sc.sx), static_cast<double>(sc.sz),
                                       static_cast<double>(sc.ex), static_cast<double>(sc.ez),
                                       static_cast<double>(sc.pad) + 1.0)) {
          CHECK(inSeg[s] != 0u);
          }
        }
      }

    // Diagonal 10,000 cm ray locality vs full box: estimate and candidates must be O(L / CellSize).
    const size_t estDiag = NpcContactGrid::estimateSegmentCells(-3500.f, -3500.f, 3571.f, 3571.f, 50.f);
    CHECK(estDiag > 0u && estDiag < 200u);
    grid.candidatesSegment(-3500.f, -3500.f, 3571.f, 3571.f, 50.f, segOut);
    grid.candidatesBox(-3552.f, 3623.f, -3552.f, 3623.f, boxOut);
    CHECK(segOut.size() * 3u < boxOut.size());
  }
  std::puts("candidatesSegment & estimateSegmentCells differential parity passed");
  }

// ============================================================================
// Multi-Band XZ Parity (visitFrozen, hasCollision, clipNpc/moveVirtual, visitRay)
// ============================================================================
asset::WorldMesh makeTiledFloorMesh(float halfSpan, int tilesPerAxis) {
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].group = asset::MaterialGroup::STONE;
  const float step = (2.f * halfSpan) / static_cast<float>(tilesPerAxis);
  for(int iz = 0; iz < tilesPerAxis; ++iz) {
    for(int ix = 0; ix < tilesPerAxis; ++ix) {
      const float x0 = -halfSpan + static_cast<float>(ix) * step;
      const float x1 = x0 + step;
      const float z0 = -halfSpan + static_cast<float>(iz) * step;
      const float z1 = z0 + step;
      const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
      mesh.vertices.push_back({x0, 0.f, z0});
      mesh.vertices.push_back({x0, 0.f, z1});
      mesh.vertices.push_back({x1, 0.f, z1});
      mesh.vertices.push_back({x1, 0.f, z0});
      for(uint32_t idx : {0u, 1u, 2u, 0u, 2u, 3u})
        mesh.polygons.vertex_indices.push_back(base + idx);
      mesh.polygons.material_indices.insert(mesh.polygons.material_indices.end(), 2u, 0u);
      }
    }
  return mesh;
  }

void checkMultiBandFrozenAndRayParity(DynamicWorld& world, std::vector<DynamicWorld::NpcItem>& items,
                                      std::vector<int>& tokens, const std::vector<const Skeleton*>& shapePool,
                                      const std::vector<DynamicWorld::NpcItem>& probes,
                                      const std::vector<int>& probeTokens,
                                      const asset::WorldMesh& floorMesh, std::mt19937& rng, const char* tag) {
  using R = NpcBodyRayContract;
  NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), tag);

  // 1. visitFrozen parity across 120 Z-bands, multi-band spans, +/-512 edges, and huge bounds.
  std::vector<const R::Body*> gotF, wantF;
  for(int b = 0; b < 120; b += 3) {
    const float zMid = static_cast<float>(b - 60) * 600.f;
    R::visitFrozenOrder(world, -900.f, 900.f, zMid - 120.f, zMid + 120.f, gotF);
    R::visitFrozenScan(world, -900.f, 900.f, zMid - 120.f, zMid + 120.f, wantF);
    CHECK(gotF == wantF);
    }
  // Exact boundary, inverted, NaN, and huge finite fallback boxes.
  R::visitFrozenOrder(world, -512.f, 512.f, -512.f, 512.f, gotF);
  R::visitFrozenScan(world, -512.f, 512.f, -512.f, 512.f, wantF);
  CHECK(gotF == wantF);
  R::visitFrozenOrder(world, 100.f, -100.f, 100.f, -100.f, gotF);
  CHECK(gotF.empty());
  R::visitFrozenOrder(world, std::numeric_limits<float>::quiet_NaN(), 100.f, 0.f, 100.f, gotF);
  CHECK(gotF.empty());
  R::visitFrozenOrder(world, -1e15f, 1e15f, -1e15f, 1e15f, gotF);
  R::visitFrozenScan(world, -1e15f, 1e15f, -1e15f, 1e15f, wantF);
  CHECK(gotF == wantF);

  // 2. hasCollision parity (including normal accumulation and tie-breaking in dense clusters).
  for(size_t i = 0; i < items.size(); i += 3) {
    if(!items[i].hasBody())
      continue;
    CHECK(R::contact(world, items[i]) == R::contactScan(world, &tokens[i]));
    }
  for(size_t pi = 0; pi < probes.size(); ++pi)
    CHECK(R::contact(world, probes[pi]) == R::contactScan(world, &probeTokens[pi]));

  // 3. visitRay / rayTest / rayTestAll parity across Z bands.
  std::uniform_real_distribution<float> xDist(-1400.f, 1400.f);
  std::uniform_real_distribution<float> zDist(-37000.f, 37000.f);
  std::uniform_real_distribution<float> yawDist(0.f, 6.283185f);
  std::vector<const Npc*> gotR, wantR;
  for(int r = 0; r < 180; ++r) {
    const size_t bandIdx = static_cast<size_t>((r * 7) % static_cast<int>(items.size()));
    const bool useBandPos = (r & 1) != 0 && items[bandIdx].hasBody();
    const auto s = useBandPos
                       ? items[bandIdx].position() + Tempest::Vec3{xDist(rng) * 0.1f, 90.f, xDist(rng) * 0.1f}
                       : Tempest::Vec3{xDist(rng), 90.f, zDist(rng)};
    const float yaw = yawDist(rng);
    static constexpr float kReaches[4] = {60.f, 600.f, 3000.f, 10000.f};
    const float reach = kReaches[static_cast<size_t>(r % 4)];
    const auto e = s + Tempest::Vec3{std::cos(yaw), 0.f, std::sin(yaw)} * reach;
    const float extR = (r % 3 == 0) ? 40.f : 1.f;
    const Npc* except = (r % 4 == 0) ? reinterpret_cast<const Npc*>(&tokens[bandIdx]) : nullptr;
    float gotAt = 0.f, wantAt = 0.f;
    const Npc* one = R::one(world, s, e, extR, except, gotAt);
    const Npc* oneW = R::oneScan(world, s, e, extR, except, wantAt);
    CHECK(one == oneW && gotAt == wantAt);
    R::all(world, s, e, extR, gotR);
    R::allScan(world, s, e, extR, wantR);
    CHECK(gotR == wantR);
    }

  // 4. clipNpc (moveVirtual on floor mesh) parity vs zero-grid linear-scan twin DynamicWorld.
  ContactHost twinHost;
  DynamicWorld twin(nullptr, floorMesh);
  R::setHost(twin, twinHost);
  std::vector<DynamicWorld::NpcItem> twinItems;
  std::vector<const R::Body*> srcBodies;
  R::buildLinearTwin(world, twin, shapePool, twinItems, srcBodies);

  for(size_t pi = 0; pi < probes.size(); ++pi) {
    // Locate matching twin probe by body pointer via userPointer token.
    const R::Body* srcProbeBody = R::find(world, &probeTokens[pi]);
    size_t twinIdx = size_t(-1);
    for(size_t k = 0; k < srcBodies.size(); ++k) {
      if(srcBodies[k] == srcProbeBody) {
        twinIdx = k;
        break;
        }
      }
    CHECK(twinIdx != size_t(-1));
    if(twinIdx == size_t(-1))
      continue;

    auto& fastProbe = const_cast<DynamicWorld::NpcItem&>(probes[pi]);
    fastProbe.resetVirtual();
    auto& slowProbe = twinItems[twinIdx];
    const Tempest::Vec3 disp{(pi % 2 == 0) ? 45.f : -45.f, 0.f, (pi % 3 == 0) ? 20.f : -20.f};
    const auto rFast = fastProbe.moveVirtual(disp, 17, 50.f, 0.785398f, 80.f, nullptr);
    const auto rSlow = slowProbe.moveVirtual(disp, 17, 50.f, 0.785398f, 80.f, nullptr);
    CHECK(rFast.position == rSlow.position);
    CHECK(rFast.blocked == rSlow.blocked);
    CHECK(rFast.collision.npc == rSlow.collision.npc);
    CHECK(rFast.collision.npcCol == rSlow.collision.npcCol);
    CHECK(rFast.collision.normal == rSlow.collision.normal);
    CHECK(rFast.obstacleNpc == rSlow.obstacleNpc);
    CHECK(rFast.obstacleNormal == rSlow.obstacleNormal);
    }
  }

void testMultiBandXZParity(bool cellsEnabled) {
  using R = NpcBodyRayContract;
  const asset::WorldMesh floorMesh = makeTiledFloorMesh(40000.f, 16);
  ContactHost host;
  DynamicWorld world(nullptr, floorMesh);
  R::setHost(world, host);
  CHECK((R::list(world).cells != nullptr) == cellsEnabled);

  std::unique_ptr<Skeleton> shapes[3];
  static constexpr float half[3] = {25.f, 70.f, 180.f};
  static constexpr float height[3] = {180.f, 130.f, 420.f};
  for(size_t i = 0; i < 3; ++i) {
    asset::ModelHierarchy h{};
    h.collision_bbox.min = {-half[i], 0.f, -half[i]};
    h.collision_bbox.max = {half[i], height[i], half[i]};
    shapes[i] = std::make_unique<Skeleton>(h, nullptr, "MULTIBAND_CONTRACT_SHAPE");
    }
  const std::vector<const Skeleton*> shapePool = {shapes[0].get(), shapes[1].get(), shapes[2].get()};

  // 120 Z bands ([-36000, +35400]), 10 NPCs/band = 1,200 NPCs at overlapping X in [-800, 800].
  constexpr int kBands = 120;
  constexpr int kPerBand = 10;
  constexpr size_t kTotal = size_t(kBands * kPerBand);
  std::mt19937 rng(0x2956B4D1u);
  std::uniform_real_distribution<float> xDist(-800.f, 800.f);
  std::uniform_real_distribution<float> jitter(-40.f, 40.f);
  std::vector<DynamicWorld::NpcItem> items;
  std::vector<int> tokens(kTotal, 0);
  items.reserve(kTotal);

  for(int b = 0; b < kBands; ++b) {
    const float zBand = static_cast<float>(b - 60) * 600.f;
    for(int j = 0; j < kPerBand; ++j) {
      const size_t idx = static_cast<size_t>(b * kPerBand + j);
      const size_t skIdx = (idx % 37 == 0) ? 2u : ((idx % 9 == 0) ? 1u : 0u);
      items.push_back(world.addGhostObj(shapes[skIdx].get()));
      items.back().setUserPointer(reinterpret_cast<Npc*>(&tokens[idx]));
      // Dense overlapping clusters in bands 10, 40, 75, 110 for normal accumulation & tie-breaking.
      if((b == 10 || b == 40 || b == 75 || b == 110) && j < 5) {
        items.back().setPosition({100.f + static_cast<float>(j) * 8.f, 0.f, zBand + static_cast<float>(j) * 4.f});
        } else {
        items.back().setPosition({xDist(rng), 0.f, zBand + jitter(rng)});
        }
      items.back().setRotation(static_cast<float>((idx * 37u) % 360u));
      }
    }

  // Disabled, suspended, and logical NPCs across bands.
  for(size_t i = 2; i < kTotal; i += 29)
    items[i].setEnable(false);
  for(size_t i = 5; i < kTotal; i += 41)
    items[i].suspendBody();
  for(size_t i = 7; i < kTotal; i += 53)
    items[i].setLogical(true);

  // 8 active probe movers in distinct Z bands separated by > 3,600 cm so they never interact.
  constexpr int kProbeBands[8] = {10, 22, 40, 52, 75, 88, 102, 110};
  std::vector<DynamicWorld::NpcItem> probes;
  std::vector<int> probeTokens(8, 0);
  probes.reserve(8);
  for(int p = 0; p < 8; ++p) {
    const float zBand = static_cast<float>(kProbeBands[p] - 60) * 600.f;
    probes.push_back(world.addGhostObj(shapes[0].get()));
    probes.back().setUserPointer(reinterpret_cast<Npc*>(&probeTokens[static_cast<size_t>(p)]));
    probes.back().setPosition({80.f, 0.f, zBand});
    }

  // Phase 1: Freeze all 1,200 band NPCs (keep probes active via fresh position touch).
  R::tick(world);
  R::tick(world);
  for(int p = 0; p < 8; ++p) {
    const float zBand = static_cast<float>(kProbeBands[p] - 60) * 600.f;
    probes[static_cast<size_t>(p)].setPosition({65.f, 0.f, zBand});
    }
  CHECK(R::frozen(world) > 1000);
  checkMultiBandFrozenAndRayParity(world, items, tokens, shapePool, probes, probeTokens,
                                   floorMesh, rng, "multiband-all-frozen");

  // Phase 2: Same-cell frozen walk publication vs cross-cell promotion.
  NpcWalkCursor::Epoch walkEpoch{10, 8};
  walkEpoch.steps[11 % NpcWalkCursor::Capacity] = {10, 10};
  walkEpoch.steps[12 % NpcWalkCursor::Capacity] = {20, 30};
  std::vector<std::unique_ptr<NpcWalkCursor>> walkCursors;
  std::vector<size_t> sameCellWalkIdx, promoteWalkIdx;
  for(size_t i = 0; i < kTotal; i += 25) {
    if(!items[i].hasBody() || !items[i].isWalkFrozen())
      continue;
    auto c = std::make_unique<NpcWalkCursor>();
    const auto p = items[i].position();
    const bool promote = (promoteWalkIdx.size() < 20);
    // Align start to stay in cell or cross +512 cell boundary on step 11.
    const float cellStart = std::floor(p.x / 512.f) * 512.f;
    const auto startPos = promote ? Tempest::Vec3{cellStart + 490.f, 0.f, p.z}
                                  : Tempest::Vec3{cellStart + 100.f, 0.f, p.z};
    items[i].setPosition(startPos);
    c->epoch = &walkEpoch;
    c->start = 10;
    c->slot = 7;
    c->anchor = {items[i].position(), 0.f, 0, 10};
    c->lo = c->anchor.position;
    c->hi = c->anchor.position + Tempest::Vec3{150.f, 0.f, 0.f};
    c->advance = [](const NpcWalkCursor&, const NpcWalkCursor::Pose& pose, NpcWalkCursor::Step s) {
      return NpcWalkCursor::Pose{pose.position + Tempest::Vec3{5.f, 0.f, 0.f} * static_cast<float>(s.dt),
                                 pose.degrees, s.dt, s.tick};
      };
    if(items[i].isWalkFrozen()) {
      items[i].setWalkCursor(c.get());
      if(std::floor((c->anchor.position.x + 50.f) / 512.f) != std::floor(c->anchor.position.x / 512.f))
        promoteWalkIdx.push_back(i);
      else
        sameCellWalkIdx.push_back(i);
      walkCursors.push_back(std::move(c));
      }
    }
  walkEpoch.frame = 11;
  CHECK(!sameCellWalkIdx.empty() && !promoteWalkIdx.empty());
  for(size_t idx : sameCellWalkIdx) {
    CHECK(items[idx].publishWalkIndex());
    CHECK(items[idx].isWalkFrozen());
    }
  for(size_t idx : promoteWalkIdx) {
    CHECK(items[idx].publishWalkIndex());
    CHECK(!items[idx].isWalkFrozen());
    }
  for(size_t i = 0; i < kTotal; ++i)
    if(items[i].hasBody())
      items[i].setWalkCursor(nullptr);
  checkMultiBandFrozenAndRayParity(world, items, tokens, shapePool, probes, probeTokens,
                                   floorMesh, rng, "multiband-walk-publish");

  // Phase 3: Cross-band teleports + active<->frozen tick transitions.
  for(size_t i = 0; i < kTotal; i += 8) {
    if(!items[i].hasBody())
      continue;
    const float zNew = static_cast<float>(((static_cast<int>(i) * 17) % kBands) - 60) * 600.f;
    items[i].setPosition({xDist(rng), 0.f, zNew});
    }
  R::tick(world); // freezes previous active movers that did not move this tick
  for(int p = 0; p < 8; ++p) {
    const float zBand = static_cast<float>(kProbeBands[p] - 60) * 600.f;
    probes[static_cast<size_t>(p)].setPosition({72.f, 0.f, zBand});
    }
  checkMultiBandFrozenAndRayParity(world, items, tokens, shapePool, probes, probeTokens,
                                   floorMesh, rng, "multiband-teleport-tick");

  // Phase 4: Head, middle, and tail deletions from frozen (via both suspendBody and ~NpcItem).
  R::tick(world);
  R::tick(world);
  for(int p = 0; p < 8; ++p) {
    const float zBand = static_cast<float>(kProbeBands[p] - 60) * 600.f;
    probes[static_cast<size_t>(p)].setPosition({76.f, 0.f, zBand});
    }
  const auto removeFrozenAtSlot = [&](size_t targetSlot, bool destroyItem) {
    if(targetSlot >= R::frozen(world))
      return;
    const void* targetToken = R::frozenTokenAt(world, targetSlot);
    for(size_t idx = 0; idx < items.size(); ++idx) {
      if(&tokens[idx] == targetToken) {
        if(destroyItem)
          items[idx] = DynamicWorld::NpcItem();
        else
          items[idx].suspendBody();
        break;
        }
      }
    };
  removeFrozenAtSlot(0u, false); // head
  NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "multiband-del-head");
  removeFrozenAtSlot(R::frozen(world) / 2u, true); // middle (~NpcItem / del)
  NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "multiband-del-mid");
  if(R::frozen(world) > 0u) {
    removeFrozenAtSlot(R::frozen(world) - 1u, false); // tail
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "multiband-del-tail");
    }
  checkMultiBandFrozenAndRayParity(world, items, tokens, shapePool, probes, probeTokens,
                                   floorMesh, rng, "multiband-head-mid-tail");
  std::puts(cellsEnabled ? "Multi-band XZ parity (cells=ON) passed" : "Multi-band XZ parity (cells=OFF) passed");
  }

// ============================================================================
// O(1) Local Candidate Count in visitFrozen & O(L / CellSize) Ray Locality
// ============================================================================
void testFrozenVisitO1AndRayLocality() {
  using R = NpcBodyRayContract;
  asset::ModelHierarchy h{};
  h.collision_bbox.min = {-25.f, 0.f, -25.f};
  h.collision_bbox.max = {25.f, 180.f, 25.f};
  Skeleton shape(h, nullptr, "O1_LOCALITY_SHAPE");

  // 1. visitFrozen target-band candidate count must stay constant across N = 100, 5000, 20000
  //    when off-band frozen NPCs share the exact same X coordinate in distant Z bands.
  for(const size_t totalN : {size_t(100), size_t(5000), size_t(20000)}) {
    DynamicWorld world(nullptr, asset::WorldMesh{});
    std::vector<DynamicWorld::NpcItem> items;
    items.reserve(totalN);
    constexpr size_t kLocalCount = 8;
    for(size_t i = 0; i < kLocalCount; ++i) {
      items.push_back(world.addGhostObj(&shape));
      items.back().setPosition({120.f + static_cast<float>(i) * 35.f, 0.f, 150.f + static_cast<float>(i) * 30.f});
      }
    for(size_t i = kLocalCount; i < totalN; ++i) {
      items.push_back(world.addGhostObj(&shape));
      // Exact same X range [120..365] inside cell ix=0, separated along Z in distant bands!
      const float xSame = 120.f + static_cast<float>(i % kLocalCount) * 35.f;
      const float zFar  = 2000.f + static_cast<float>(i - kLocalCount) * 600.f;
      items.back().setPosition({xSame, 0.f, zFar});
      }
    world.tick(0);
    world.tick(0);
    CHECK(R::active(world) == 0u && R::frozen(world) == totalN);
    NpcContactGridContractAccess::verifyInvariants(R::frozenGrid(world), "o1-frozen-visit");

    // Box stays strictly within cell (0, 0) even with +/-1 cm padding.
    const size_t visitedLocal = R::visitedFrozen(world, 50.f, 450.f, 50.f, 450.f);
    CHECK(visitedLocal == kLocalCount);
    // Box spanning two cells (0, 0) and (0, 1) where (0, 1) is empty also sees only kLocalCount.
    const size_t visitedTwoCell = R::visitedFrozen(world, 50.f, 450.f, 50.f, 700.f);
    CHECK(visitedTwoCell == kLocalCount);
    }

  // 2. Ray locality: 10,000 cm diagonal ray visits O(L / CellSize) bodies regardless of total N.
  std::vector<size_t> diagCounts;
  for(const int zHalfRows : {50, 100}) {
    DynamicWorld world(nullptr, asset::WorldMesh{});
    const size_t total = static_cast<size_t>(100 * (2 * zHalfRows)); // 10,000 vs 20,000
    std::vector<DynamicWorld::NpcItem> items;
    std::vector<int> tokens(total, 0);
    items.reserve(total);
    for(int iz = -zHalfRows; iz < zHalfRows; ++iz) {
      for(int ix = -50; ix < 50; ++ix) {
        const size_t idx = items.size();
        items.push_back(world.addGhostObj(&shape));
        items.back().setUserPointer(reinterpret_cast<Npc*>(&tokens[idx]));
        items.back().setPosition({static_cast<float>(ix) * 256.f + 64.f, 0.f,
                                  static_cast<float>(iz) * 256.f + 64.f});
        }
      }
    world.tick(0);
    world.tick(0);
    CHECK(R::frozen(world) == total);

    const Tempest::Vec3 s{-3500.f, 90.f, -3500.f};
    const Tempest::Vec3 e{3571.f, 90.f, 3571.f}; // length ~= 10,000 cm
    const size_t visited = R::visited(world, s, e, 1.f);
    CHECK(visited > 0u && visited < 450u); // O(L/CellSize) << O((L/CellSize)^2) (~1000+ in box)
    diagCounts.push_back(visited);

    float gotAt = 0.f, wantAt = 0.f;
    CHECK(R::one(world, s, e, 1.f, nullptr, gotAt) == R::oneScan(world, s, e, 1.f, nullptr, wantAt));
    CHECK(gotAt == wantAt);
    std::vector<const Npc*> gotAll, wantAll;
    R::all(world, s, e, 1.f, gotAll);
    R::allScan(world, s, e, 1.f, wantAll);
    CHECK(gotAll == wantAll);
    }
  CHECK(diagCounts[0] == diagCounts[1]);
  std::puts("O(1) local visitFrozen candidate count and O(L/CellSize) ray locality passed");
  }

// ============================================================================
// Zero Steady-State Heap Allocations across Queries, Walks & Transitions
// ============================================================================
void testZeroAllocSteadyState() {
  using R = NpcBodyRayContract;
  const asset::WorldMesh floorMesh = makeTiledFloorMesh(20000.f, 8);
  ContactHost host;
  DynamicWorld world(nullptr, floorMesh);
  R::setHost(world, host);

  asset::ModelHierarchy h{};
  h.collision_bbox.min = {-25.f, 0.f, -25.f};
  h.collision_bbox.max = {25.f, 180.f, 25.f};
  Skeleton shape(h, nullptr, "ZERO_ALLOC_CONTRACT_SHAPE");

  // Populate 200 frozen background NPCs across 40 cells so both cells and frozenCells
  // reach steady table capacity (128+) with no rehash during steady-state churn.
  std::vector<DynamicWorld::NpcItem> bg;
  std::vector<int> bgTokens(210, 0);
  bg.reserve(210);
  for(int i = 0; i < 200; ++i) {
    bg.push_back(world.addGhostObj(&shape));
    bg.back().setUserPointer(reinterpret_cast<Npc*>(&bgTokens[static_cast<size_t>(i)]));
    const float x = static_cast<float>(i % 10) * 512.f + 250.f;
    const float z = static_cast<float>((i / 10) % 4) * 512.f + 250.f;
    bg.back().setPosition({x, 0.f, z});
    }
  // Keep anchors in cells (10..13, 0) so those buckets never empty/re-allocate.
  for(int c = 10; c <= 13; ++c) {
    bg.push_back(world.addGhostObj(&shape));
    bg.back().setUserPointer(reinterpret_cast<Npc*>(&bgTokens[static_cast<size_t>(200 + c - 10)]));
    bg.back().setPosition({static_cast<float>(c) * 512.f + 250.f, 0.f, 250.f});
    }

  int actorTokens[8] = {};
  auto colProbe       = world.addGhostObj(&shape);
  auto mover          = world.addGhostObj(&shape);
  auto sameCellFrozen = world.addGhostObj(&shape);
  auto walkSame       = world.addGhostObj(&shape);
  auto walkPromote    = world.addGhostObj(&shape);
  auto toFreeze       = world.addGhostObj(&shape);
  auto suspender      = world.addGhostObj(&shape);

  colProbe.setUserPointer(reinterpret_cast<Npc*>(&actorTokens[0]));
  mover.setUserPointer(reinterpret_cast<Npc*>(&actorTokens[1]));
  sameCellFrozen.setUserPointer(reinterpret_cast<Npc*>(&actorTokens[2]));
  walkSame.setUserPointer(reinterpret_cast<Npc*>(&actorTokens[3]));
  walkPromote.setUserPointer(reinterpret_cast<Npc*>(&actorTokens[4]));
  toFreeze.setUserPointer(reinterpret_cast<Npc*>(&actorTokens[5]));
  suspender.setUserPointer(reinterpret_cast<Npc*>(&actorTokens[6]));

  colProbe.setPosition({250.f, 0.f, 250.f});
  mover.setPosition({10.f * 512.f + 200.f, 0.f, 250.f});
  sameCellFrozen.setPosition({750.f, 0.f, 250.f});
  walkSame.setPosition({1200.f, 0.f, 250.f});
  walkPromote.setPosition({1950.f, 0.f, 250.f});
  toFreeze.setPosition({2750.f, 0.f, 250.f});
  suspender.setPosition({3250.f, 0.f, 250.f});

  NpcWalkCursor::Epoch clockSame{10, 8}, clockPromote{10, 8};
  clockSame.steps[11 % NpcWalkCursor::Capacity] = {10, 10};
  clockPromote.steps[11 % NpcWalkCursor::Capacity] = {15, 15};

  NpcWalkCursor walkSameCur, walkPromoteCur;
  walkSameCur.epoch = &clockSame;
  walkSameCur.start = 10;
  walkSameCur.slot  = 7;
  walkSameCur.anchor = {{1200.f, 0.f, 250.f}, 0.f, 0, 10};
  walkSameCur.lo = walkSameCur.anchor.position;
  walkSameCur.hi = {1350.f, 0.f, 250.f};
  walkSameCur.advance = [](const NpcWalkCursor&, const NpcWalkCursor::Pose& p, NpcWalkCursor::Step s) {
    return NpcWalkCursor::Pose{p.position + Tempest::Vec3{10.f, 0.f, 0.f} * static_cast<float>(s.dt),
                               p.degrees, s.dt, s.tick};
    };

  walkPromoteCur.epoch = &clockPromote;
  walkPromoteCur.start = 10;
  walkPromoteCur.slot  = 7;
  walkPromoteCur.anchor = {{1950.f, 0.f, 250.f}, 0.f, 0, 10};
  walkPromoteCur.lo = walkPromoteCur.anchor.position;
  walkPromoteCur.hi = {2150.f, 0.f, 250.f};
  walkPromoteCur.advance = walkSameCur.advance;

  std::vector<const Npc*> rayOut;
  rayOut.reserve(256);

  // Warmup all scratch buffers, VirtualCharacter, FloorHitCache, cells, frozenCells, and transitions.
  for(int i = 0; i < 15; ++i) {
    const float dx = (i % 2 == 0) ? 4.f : -4.f;
    mover.moveVirtual({dx, 0.f, 0.f}, 17, 50.f, 0.785398f, 80.f, nullptr);
    R::tick(world);
    }
  mover.setPosition({10.f * 512.f + 200.f, 0.f, 250.f});
  mover.moveVirtual({}, 17, 50.f, 0.785398f, 80.f, nullptr);

  R::tick(world);
  R::tick(world); // freeze all
  CHECK(R::visitedFrozen(world, 0.f, 4000.f, 0.f, 1000.f) > 0u);
  CHECK(colProbe.hasCollision());
  float dummyDist = 0.f;
  (void)R::visited(world, {0.f, 90.f, 250.f}, {5500.f, 90.f, 250.f}, 1.f);
  (void)R::one(world, {0.f, 90.f, 250.f}, {5500.f, 90.f, 250.f}, 1.f, nullptr, dummyDist);
  R::all(world, {0.f, 90.f, 250.f}, {5500.f, 90.f, 250.f}, 1.f, rayOut);
  suspender.suspendBody();
  suspender.resumeBody();

  // Warmup walk cursors and promotion once.
  walkSame.setPosition({1200.f, 0.f, 250.f});
  walkPromote.setPosition({1950.f, 0.f, 250.f});
  R::tick(world);
  R::tick(world);
  walkSame.setWalkCursor(&walkSameCur);
  walkPromote.setWalkCursor(&walkPromoteCur);
  clockSame.frame = 11;
  clockPromote.frame = 11;
  CHECK(walkSame.publishWalkIndex());
  CHECK(walkPromote.publishWalkIndex());
  walkSame.setWalkCursor(nullptr);
  walkPromote.setWalkCursor(nullptr);

  // Reset exact pre-measurement state:
  // - sameCellFrozen, walkSame, walkPromote frozen in cells (1,0), (2,0), (3,0)
  // - colProbe, mover, toFreeze, suspender active in body; after 1 tick toFreeze has lastMove == tick - 1.
  sameCellFrozen.setPosition({750.f, 0.f, 250.f});
  walkSame.setPosition({1200.f, 0.f, 250.f});
  walkPromote.setPosition({1950.f, 0.f, 250.f});
  R::tick(world);
  R::tick(world);
  clockSame.frame = 10;
  clockPromote.frame = 10;
  walkSame.setWalkCursor(&walkSameCur);
  walkPromote.setWalkCursor(&walkPromoteCur);
  clockSame.frame = 11;
  clockPromote.frame = 11;

  // Promote colProbe, mover, toFreeze, suspender into active body via cross-cell move + restore.
  colProbe.setPosition({800.f, 0.f, 250.f});
  colProbe.setPosition({250.f, 0.f, 250.f});
  mover.setPosition({11.f * 512.f + 200.f, 0.f, 250.f});
  mover.setPosition({10.f * 512.f + 200.f, 0.f, 250.f});
  for(int i = 0; i < 4; ++i)
    mover.moveVirtual({(i % 2 == 0) ? 2.f : -2.f, 0.f, 0.f}, 17, 50.f, 0.785398f, 80.f, nullptr);
  mover.setPosition({10.f * 512.f + 200.f, 0.f, 250.f});
  mover.moveVirtual({}, 17, 50.f, 0.785398f, 80.f, nullptr);
  toFreeze.setPosition({3300.f, 0.f, 250.f});
  toFreeze.setPosition({2750.f, 0.f, 250.f});
  suspender.setPosition({3800.f, 0.f, 250.f});
  suspender.setPosition({3250.f, 0.f, 250.f});
  R::tick(world); // increments tick; active items now have lastMove == tick - 1 so next tick freezes them

  if(kAllocCountingEnabled) {
    ScopedAllocCounter ac;
    const size_t vf = R::visitedFrozen(world, 0.f, 1600.f, 0.f, 600.f);
    CHECK(vf > 0u);
    CHECK(colProbe.hasCollision());
    const auto moved = mover.moveVirtual({2.f, 0.f, 0.f}, 17, 50.f, 0.785398f, 80.f, nullptr);
    CHECK(moved.position.x >= 10.f * 512.f + 200.f);
    CHECK(R::visited(world, {0.f, 90.f, 250.f}, {5500.f, 90.f, 250.f}, 1.f) > 0u);
    CHECK(R::one(world, {0.f, 90.f, 250.f}, {5500.f, 90.f, 250.f}, 1.f, nullptr, dummyDist) != nullptr);
    R::all(world, {0.f, 90.f, 250.f}, {5500.f, 90.f, 250.f}, 1.f, rayOut);
    CHECK(!rayOut.empty());
    sameCellFrozen.setPosition({760.f, 0.f, 250.f});
    CHECK(sameCellFrozen.isWalkFrozen());
    CHECK(walkSame.publishWalkIndex() && walkSame.isWalkFrozen());
    CHECK(walkPromote.publishWalkIndex() && !walkPromote.isWalkFrozen());
    suspender.suspendBody();
    suspender.resumeBody();
    R::tick(world); // tickAabbs() freezes toFreeze & colProbe with 0 allocs
    CHECK(toFreeze.isWalkFrozen());
    CHECK(ac.count() == 0u);
    if(ac.count() != 0u) {
      std::fprintf(stderr, "Expected 0 allocs in steady-state DynamicWorld queries/transitions, got %llu (%llu B)\n",
                   static_cast<unsigned long long>(ac.count()),
                   static_cast<unsigned long long>(ac.bytes()));
      }
    }
  walkSame.setWalkCursor(nullptr);
  walkPromote.setWalkCursor(nullptr);
  std::puts("Steady-state 0-alloc queries, moveVirtual, walks, suspend/resume, and transitions passed");
  }

// Self-contained model of the pre-change 1D X-sorted NpcBodyList::frozen + adjustSort()
// + frozenShift + tombstones baseline for paired A/B/B/A microbenchmarks.
class Baseline1DFrozenNpcIndex final {
  public:
    struct Actor final {
      const NpcBodyRayContract::Body* body = nullptr;
      float    x        = 0.f;
      float    y        = 0.f;
      float    z        = 0.f;
      float    maxRXZ   = 25.f;
      float    maxRY    = 180.f;
      float    maxR     = 180.f;
      bool     enable   = true;
      size_t   frozen   = size_t(-1);
      size_t   active   = size_t(-1);
      uint64_t lastMove = 0;
      };

    struct Record final {
      uint32_t id    = UINT32_MAX;
      float    x     = 0.f;
      float    sortX = 0.f;
      };

    void init(const std::vector<Tempest::Vec3>& positions, const std::vector<const NpcBodyRayContract::Body*>& bodies,
              float maxRXZIn, float maxRYIn) {
      actors.clear();
      actors.resize(positions.size());
      body.clear();
      body.reserve(positions.size());
      frozen.clear();
      frozen.reserve(positions.size());
      cells = NpcContactGrid{};
      maxRXZ = maxRXZIn;
      maxRY  = maxRYIn;
      tick   = 0;
      frozenShift = 0.f;
      frozenTombstones = 0;
      frozenSorted = true;
      frozenDirty  = false;
      for(size_t i = 0; i < positions.size(); ++i) {
        auto& a = actors[i];
        a.body = (i < bodies.size()) ? bodies[i] : nullptr;
        a.x = positions[i].x;
        a.y = positions[i].y;
        a.z = positions[i].z;
        a.maxRXZ = maxRXZIn;
        a.maxRY  = maxRYIn;
        a.maxR   = std::max(maxRXZIn, maxRYIn);
        addActive(static_cast<uint32_t>(i));
        }
      }

    void addActive(uint32_t id) {
      auto& a = actors[id];
      a.active = body.size();
      cells.add(a.x, a.z);
      body.push_back(id);
      }

    void removeActive(size_t i) {
      cells.eraseSwap(i);
      const uint32_t moved = body.back();
      actors[moved].active = i;
      actors[body[i]].active = size_t(-1);
      body[i] = moved;
      body.pop_back();
      }

    void setPosition(uint32_t id, float x, float y, float z) {
      auto& a = actors[id];
      if(a.active != size_t(-1))
        cells.move(a.active, x, z);
      a.x = x;
      a.y = y;
      a.z = z;
      onMove(id);
      }

    void onMove(uint32_t id) {
      auto& a = actors[id];
      if(a.frozen == size_t(-1)) {
        a.lastMove = tick;
        return;
        }
      static constexpr float MaxFrozenShift = 512.f;
      auto& fr = frozen[a.frozen];
      const float x = fr.x;
      if(std::abs(a.x - fr.sortX) <= MaxFrozenShift &&
         (a.frozen == 0u || frozen[a.frozen - 1u].x < x) &&
         (a.frozen + 1u == frozen.size() || x < frozen[a.frozen + 1u].x)) {
        fr.x = a.x;
        frozenShift = std::max(frozenShift, std::abs(a.x - fr.sortX));
        if((a.frozen > 0u && fr.x < frozen[a.frozen - 1u].x) ||
           (a.frozen + 1u < frozen.size() && fr.x > frozen[a.frozen + 1u].x)) {
          frozenSorted = false;
          frozenDirty  = true;
          }
        return;
        }
      fr.id = UINT32_MAX;
      ++frozenTombstones;
      frozenDirty = true;
      addActive(id);
      a.lastMove = tick;
      a.frozen   = size_t(-1);
      }

    void adjustSort() {
      std::sort(frozen.begin(), frozen.end(), [](const Record& a, const Record& b) {
        return a.x < b.x;
        });
      for(size_t i = 0; i < frozen.size(); ++i) {
        actors[frozen[i].id].frozen = i;
        frozen[i].sortX = frozen[i].x;
        }
      frozenShift  = 0.f;
      frozenSorted = true;
      frozenDirty  = false;
      }

    void tickAabbs() {
      for(size_t i = 0; i < body.size();) {
        const uint32_t id = body[i];
        if(actors[id].lastMove != tick) {
          const float ax = actors[id].x;
          removeActive(i);
          frozen.push_back(Record{id, ax, ax});
          frozenDirty = true;
          } else {
          ++i;
          }
        }
      if(frozenTombstones != 0u) {
        for(size_t i = 0; i < frozen.size();) {
          const uint32_t id = frozen[i].id;
          if(id == UINT32_MAX) {
            frozen[i] = frozen.back();
            frozen.pop_back();
            frozenDirty = true;
            }
          else if(actors[id].lastMove == tick) {
            actors[id].frozen = size_t(-1);
            addActive(id);
            frozen[i] = frozen.back();
            frozen.pop_back();
            frozenDirty = true;
            }
          else {
            ++i;
            }
          }
        frozenTombstones = 0u;
        }
      if(frozenDirty)
        adjustSort();
      ++tick;
      }

    template<class F>
    void visitFrozen(float loX, float hiX, F&& visit) const {
      auto l = std::lower_bound(frozen.begin(), frozen.end(), loX - frozenShift,
                                [](const Record& b, float x) { return b.sortX < x; });
      auto r = std::upper_bound(l, frozen.end(), hiX + frozenShift,
                                [](float x, const Record& b) { return x < b.sortX; });
      for(; l != r; ++l)
        if(l->id != UINT32_MAX)
          visit(actors[l->id]);
      }

    size_t queryLocalBox(float loX, float hiX, float loZ, float hiZ) const {
      size_t hits = 0;
      visitFrozen(loX, hiX, [&](const Actor& a) {
        if(a.z >= loZ && a.z <= hiZ)
          ++hits;
        });
      return hits;
      }

    bool hasCollision(const DynamicWorld& wrld, const NpcBodyRayContract::Body& probe,
                      Tempest::Vec3& normal, float& colDepth) const {
      bool ret = false;
      const float reach = maxRXZ + probe.maxRXZ;
      visitFrozen(probe.pos.x - reach, probe.pos.x + reach, [&](const Actor& a) {
        if(a.body != nullptr && a.enable &&
           NpcBodyRayContract::hasCollisionPair(wrld, probe, *a.body, normal, colDepth)) {
          ret = true;
          }
        });
      return ret;
      }

    const NpcBodyRayContract::Body* rayTestFirst(DynamicWorld& wrld, const Tempest::Vec3& s,
                                                 const Tempest::Vec3& e, float extR, float& outDist) {
      const auto diff = e - s;
      const float tMax = diff.length();
      if(tMax <= 0.f) {
        outDist = 0.f;
        return nullptr;
        }
      const auto dir = diff / tMax;
      const float pad = 1.5f * maxRXZ + 2.f * std::max(maxRXZ, maxRY) + extR + 8.f;
      const float loX = std::min(s.x, e.x) - pad;
      const float hiX = std::max(s.x, e.x) + pad;
      const float loZ = std::min(s.z, e.z) - pad;
      const float hiZ = std::max(s.z, e.z) + pad;
      const float cellsX = (hiX - loX) / static_cast<float>(NpcContactGrid::CellSize) + 2.f;
      const float cellsZ = (hiZ - loZ) / static_cast<float>(NpcContactGrid::CellSize) + 2.f;

      const NpcBodyRayContract::Body* best = nullptr;
      float bestT = tMax;
      auto consider = [&](const Actor& a) {
        if(a.body == nullptr)
          return;
        float proj = 0.f;
        if(NpcBodyRayContract::rayTestBody(wrld, *const_cast<NpcBodyRayContract::Body*>(a.body),
                                           s, dir, tMax, extR, proj) && proj < bestT) {
          best  = a.body;
          bestT = proj;
          }
        };
      if(cellsX * cellsZ < static_cast<float>(body.size())) {
        cells.candidatesBox(loX, hiX, loZ, hiZ, querySlots);
        for(auto slot : querySlots)
          consider(actors[body[slot]]);
        } else {
        for(uint32_t id : body)
          consider(actors[id]);
        }
      visitFrozen(loX, hiX, consider);
      outDist = bestT;
      return best;
      }

  private:
    std::vector<Actor>   actors;
    std::vector<uint32_t> body;
    std::vector<Record>  frozen;
    NpcContactGrid       cells;
    mutable std::vector<size_t> querySlots;
    float    maxRXZ = 0.f;
    float    maxRY  = 0.f;
    uint64_t tick   = 0;
    float    frozenShift = 0.f;
    size_t   frozenTombstones = 0;
    bool     frozenSorted = true;
    bool     frozenDirty  = false;
  };

struct BenchStats final {
  double p50 = 0.0;
  double p95 = 0.0;
  };

BenchStats summarize(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  BenchStats s;
  s.p50 = samples[n / 2];
  s.p95 = samples[(n * 95) / 100];
  return s;
  }

volatile uint64_t g_sink = 0;

inline void mixSink(uint64_t v) noexcept {
  g_sink = g_sink ^ v;
  }

template <class FnA, class FnB>
void runPairedABBA(const char* label, int rounds, FnA&& runBase, FnB&& runFast) {
  // Warmup
  mixSink(runBase());
  mixSink(runFast());

  std::vector<double> baseUs, fastUs;
  baseUs.reserve(size_t(rounds) * 2u);
  fastUs.reserve(size_t(rounds) * 2u);

  for(int r = 0; r < rounds; ++r) {
    auto measure = [](auto&& fn) {
      const auto t0 = Clock::now();
      const uint64_t acc = fn();
      const auto t1 = Clock::now();
      mixSink(acc);
      return std::chrono::duration<double, std::micro>(t1 - t0).count();
      };
    // A B B A
    baseUs.push_back(measure(runBase));
    fastUs.push_back(measure(runFast));
    fastUs.push_back(measure(runFast));
    baseUs.push_back(measure(runBase));
    }

  const auto bs = summarize(std::move(baseUs));
  const auto fs = summarize(std::move(fastUs));
  const double ratio = (fs.p50 > 0.0) ? (bs.p50 / fs.p50) : 0.0;
  std::printf("BENCH %-34s base p50=%8.1f us (p95=%8.1f) | opt p50=%8.1f us (p95=%8.1f) | speedup=%5.2fx\n",
              label, bs.p50, bs.p95, fs.p50, fs.p95, ratio);
  }

void runBenchmarks() {
  std::puts("=== Synthetic paired A/B/B/A microbenchmarks (isolated NpcContactGrid, not full-frame) ===");

  // Footprint comparison at N=10,000 spread (50x50 cells) & crowded (32 cells).
  {
    std::mt19937 rng(0x12345678u);
    std::uniform_real_distribution<float> spreadDist(0.f, 25600.f);
    NpcContactGrid fastSpread, fastCrowded;
    BaselineNpcContactGrid baseSpread, baseCrowded;
    for(int i = 0; i < 10000; ++i) {
      const float sx = spreadDist(rng), sz = spreadDist(rng);
      fastSpread.add(sx, sz);
      baseSpread.add(sx, sz);
      const int c = i & 31;
      const float cx = float(c & 7) * 512.f + float(i % 500);
      const float cz = float(c >> 3) * 512.f + float((i * 7) % 500);
      fastCrowded.add(cx, cz);
      baseCrowded.add(cx, cz);
      }
    std::printf("MEMORY spread_10k  (cells=%zu): base~=%zu B (%.1f B/npc) | opt=%zu B (%.1f B/npc)\n",
                fastSpread.occupiedCells(),
                baseSpread.estimatedMemoryBytes(), double(baseSpread.estimatedMemoryBytes()) / 10000.0,
                fastSpread.memoryBytes(), double(fastSpread.memoryBytes()) / 10000.0);
    std::printf("MEMORY crowded_10k (cells=%zu, table=%zu): base~=%zu B (%.1f B/npc) | opt=%zu B (%.1f B/npc)\n",
                fastCrowded.occupiedCells(), fastCrowded.tableCapacity(),
                baseCrowded.estimatedMemoryBytes(), double(baseCrowded.estimatedMemoryBytes()) / 10000.0,
                fastCrowded.memoryBytes(), double(fastCrowded.memoryBytes()) / 10000.0);
  }

  for(const int n : {1000, 10000, 50000}) {
    std::mt19937 rng(0xBEEF0000u + uint32_t(n));
    const float span = (n == 1000) ? 12000.f : (n == 10000 ? 32000.f : 64000.f);
    std::uniform_real_distribution<float> dist(0.f, span);

    std::vector<std::pair<float, float>> initPos(static_cast<size_t>(n));
    NpcContactGrid fastGrid;
    BaselineNpcContactGrid baseGrid;
    for(int i = 0; i < n; ++i) {
      initPos[size_t(i)] = {dist(rng), dist(rng)};
      fastGrid.add(initPos[size_t(i)].first, initPos[size_t(i)].second);
      baseGrid.add(initPos[size_t(i)].first, initPos[size_t(i)].second);
      }

    // 1. candidatesBox_spread: 500 radius=120cm queries.
    constexpr int kQueries = 500;
    std::vector<std::pair<float, float>> qPos(kQueries);
    for(int i = 0; i < kQueries; ++i)
      qPos[size_t(i)] = initPos[size_t(rng() % uint32_t(n))];
    std::vector<size_t> scratch;
    scratch.reserve(1024);

    char label[64];
    std::snprintf(label, sizeof(label), "candidatesBox_spread_N%d", n);
    runPairedABBA(label, 8,
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(const auto& q : qPos) {
          baseGrid.candidates(q.first, q.second, 120.f, scratch);
          acc += scratch.size();
          }
        return acc;
        },
      [&]() -> uint64_t {
        uint64_t acc = 0;
        for(const auto& q : qPos) {
          fastGrid.candidates(q.first, q.second, 120.f, scratch);
          acc += scratch.size();
          }
        return acc;
        });

    // 2. move_cross_cell_churn: 10% of NPCs cross cell boundaries per tick (toggling +/-600 cm).
    const int kMoveCount = std::max(100, n / 10);
    std::vector<size_t> moveSlots(static_cast<size_t>(kMoveCount));
    for(int i = 0; i < kMoveCount; ++i)
      moveSlots[size_t(i)] = size_t((uint64_t(i) * 2654435761ull) % uint64_t(n));
    int phaseBase = 0, phaseFast = 0;

    std::snprintf(label, sizeof(label), "move_cross_cell_N%d", n);
    runPairedABBA(label, 8,
      [&]() -> uint64_t {
        const float shift = (phaseBase++ & 1) ? 0.f : 600.f;
        for(size_t s : moveSlots)
          baseGrid.move(s, initPos[s].first + shift, initPos[s].second + shift);
        return uint64_t(moveSlots.size());
        },
      [&]() -> uint64_t {
        const float shift = (phaseFast++ & 1) ? 0.f : 600.f;
        for(size_t s : moveSlots)
          fastGrid.move(s, initPos[s].first + shift, initPos[s].second + shift);
        return uint64_t(moveSlots.size());
        });
    }

  // 3. NpcBodyList rays among 10,000 NPCs, a tenth of them moving: an arrow's step and an aimed shot.
  {
    using R = NpcBodyRayContract;
    DynamicWorld world(nullptr, asset::WorldMesh{});
    RayCrowd     crowd(world, 10000, 32000.f, 0xA110u);
    world.tick(0);
    world.tick(0);
    for(size_t i = 0; i < 10000; i += 10)
      crowd.items[i].setPosition(crowd.items[i].position() + Tempest::Vec3{5.f, 0.f, 5.f});
    std::printf("npc rays: %zu active, %zu frozen (frozenCells=%zu)\n",
                R::active(world), R::frozen(world), R::frozenGrid(world).occupiedCells());
    std::vector<std::pair<Tempest::Vec3, float>> rays(200);
    for(auto& r : rays)
      r = {crowd.point() + Tempest::Vec3{0.f, 90.f, 0.f}, crowd.coord(0.f, 6.28f)};
    for(const float reach : {60.f, 10000.f}) {
      const auto end = [&](const auto& r) { return r.first + Tempest::Vec3{std::cos(r.second), 0.f, std::sin(r.second)} * reach; };
      std::vector<const Npc*> out;
      char label[64];
      std::snprintf(label, sizeof(label), "npc_ray_first_%dcm_N10000", int(reach));
      runPairedABBA(label, 4,
        [&]() -> uint64_t { uint64_t n = 0; float t = 0; for(const auto& r : rays) n += R::oneScan(world, r.first, end(r), 1.f, nullptr, t) != nullptr; return n; },
        [&]() -> uint64_t { uint64_t n = 0; float t = 0; for(const auto& r : rays) n += R::one(world, r.first, end(r), 1.f, nullptr, t) != nullptr; return n; });
      std::snprintf(label, sizeof(label), "npc_ray_all_%dcm_N10000", int(reach));
      runPairedABBA(label, 4,
        [&]() -> uint64_t { uint64_t n = 0; for(const auto& r : rays) { R::allScan(world, r.first, end(r), 1.f, out); n += out.size(); } return n; },
        [&]() -> uint64_t { uint64_t n = 0; for(const auto& r : rays) { R::all(world, r.first, end(r), 1.f, out); n += out.size(); } return n; });
      }
  }

  // 4. Crowded market square (2,048 NPCs in 4 cells = 512/cell): 512 freeze/thaw eraseSwap+add churn.
  //    Highlights O(K^2) std::find in std::vector buckets vs O(K) intrusive unlink.
  {
    constexpr int kCrowd = 2048;
    constexpr int kChurn = 512;
    NpcContactGrid fastCrowd;
    BaselineNpcContactGrid baseCrowd;
    for(int i = 0; i < kCrowd; ++i) {
      const float x = float(i & 1) * 512.f + float(i % 400);
      const float z = float((i >> 1) & 1) * 512.f + float((i * 3) % 400);
      fastCrowd.add(x, z);
      baseCrowd.add(x, z);
      }

    runPairedABBA("eraseSwap_add_crowded_2048_4cells", 8,
      [&]() -> uint64_t {
        for(int i = 0; i < kChurn; ++i) {
          const size_t s = size_t((i * 7) % kCrowd);
          baseCrowd.eraseSwap(s);
          baseCrowd.add(float(i & 1) * 512.f + 100.f, float((i >> 1) & 1) * 512.f + 100.f);
          }
        return kChurn;
        },
      [&]() -> uint64_t {
        for(int i = 0; i < kChurn; ++i) {
          const size_t s = size_t((i * 7) % kCrowd);
          fastCrowd.eraseSwap(s);
          fastCrowd.add(float(i & 1) * 512.f + 100.f, float((i >> 1) & 1) * 512.f + 100.f);
          }
        return kChurn;
        });
  }

  // 5. 5k-20k multi-band XZ frozen NPCs + active movers: paired A/B/B/A comparison against
  //    Baseline1DFrozenNpcIndex (1D X-sorted frozen + sortX/frozenShift + adjustSort + tombstones).
  std::puts("=== Paired A/B/B/A: 1D X-sorted Baseline vs 2D frozenCells (5k-20k multi-band XZ) ===");
  {
    using R = NpcBodyRayContract;
    asset::ModelHierarchy h{};
    h.collision_bbox.min = {-25.f, 0.f, -25.f};
    h.collision_bbox.max = {25.f, 180.f, 25.f};
    Skeleton shape(h, nullptr, "FROZEN_BENCH_SHAPE");

    for(const int frozenN : {5000, 20000}) {
      constexpr int kChurnPerGroup = 100;
      constexpr int kMovers = 2 * kChurnPerGroup;
      const int totalN = frozenN + kMovers;

      ContactHost host;
      DynamicWorld world(nullptr, asset::WorldMesh{});
      R::setHost(world, host);
      std::mt19937 rng(0x29560000u + static_cast<uint32_t>(frozenN));
      std::uniform_real_distribution<float> xDist(-8000.f, 8000.f);
      std::vector<DynamicWorld::NpcItem> items;
      std::vector<int> tokens(static_cast<size_t>(totalN), 0);
      std::vector<Tempest::Vec3> initPos(static_cast<size_t>(totalN));
      std::vector<const R::Body*> bodies(static_cast<size_t>(totalN), nullptr);
      items.reserve(static_cast<size_t>(totalN));

      // Distribute across 100 Z bands sharing overlapping X in [-8000, 8000].
      for(int i = 0; i < totalN; ++i) {
        const int band = i % 100;
        const float x = xDist(rng);
        const float z = static_cast<float>(band - 50) * 600.f + static_cast<float>((i * 13) % 100);
        initPos[static_cast<size_t>(i)] = {x, 0.f, z};
        items.push_back(world.addGhostObj(&shape));
        items.back().setUserPointer(reinterpret_cast<Npc*>(&tokens[static_cast<size_t>(i)]));
        items.back().setPosition(initPos[static_cast<size_t>(i)]);
        bodies[static_cast<size_t>(i)] = R::lastActiveBody(world);
        }

      Baseline1DFrozenNpcIndex baseIdx;
      baseIdx.init(initPos, bodies, 25.f, 180.f);

      R::tick(world);
      R::tick(world);
      baseIdx.tickAabbs();
      baseIdx.tickAabbs();

      // Local query & hasCollision benchmarks (200 probes in random Z bands).
      constexpr int kProbes = 200;
      std::vector<Tempest::Vec3> qPts(kProbes);
      std::vector<DynamicWorld::NpcItem> probeItems;
      std::vector<int> probeTokens(kProbes, 0);
      std::vector<const R::Body*> probeBodies(kProbes, nullptr);
      probeItems.reserve(kProbes);
      for(int i = 0; i < kProbes; ++i) {
        qPts[static_cast<size_t>(i)] = initPos[static_cast<size_t>(i * (frozenN / kProbes))];
        probeItems.push_back(world.addGhostObj(&shape));
        probeItems.back().setUserPointer(reinterpret_cast<Npc*>(&probeTokens[static_cast<size_t>(i)]));
        probeItems.back().setPosition(qPts[static_cast<size_t>(i)]);
        probeBodies[static_cast<size_t>(i)] = R::lastActiveBody(world);
        }

      char label[64];
      std::snprintf(label, sizeof(label), "frozen_visit_local_N%d", frozenN);
      runPairedABBA(label, 6,
        [&]() -> uint64_t {
          uint64_t acc = 0;
          for(const auto& q : qPts)
            acc += baseIdx.queryLocalBox(q.x - 50.f, q.x + 50.f, q.z - 50.f, q.z + 50.f);
          return acc;
          },
        [&]() -> uint64_t {
          uint64_t acc = 0;
          for(const auto& q : qPts)
            acc += R::visitedFrozen(world, q.x - 50.f, q.x + 50.f, q.z - 50.f, q.z + 50.f);
          return acc;
          });

      std::snprintf(label, sizeof(label), "frozen_hasCollision_N%d", frozenN);
      runPairedABBA(label, 6,
        [&]() -> uint64_t {
          uint64_t acc = 0;
          Tempest::Vec3 nrm;
          float depth = 0.f;
          for(const R::Body* pb : probeBodies)
            acc += baseIdx.hasCollision(world, *pb, nrm, depth) ? 1u : 0u;
          return acc;
          },
        [&]() -> uint64_t {
          uint64_t acc = 0;
          for(const auto& p : probeItems)
            acc += R::contact(world, p).hit ? 1u : 0u;
          return acc;
          });

      // Remove probes before tickAabbs churn so probes don't join frozen.
      probeItems.clear();

      // Active<->frozen tickAabbs churn: 100 active movers freeze while 100 frozen thaw/promote.
      // Group 0 = [frozenN .. frozenN+99], Group 1 = [frozenN+100 .. frozenN+199].
      int stepBase = 0, stepFast = 0;
      for(int i = 0; i < kChurnPerGroup; ++i) {
        const size_t idx = static_cast<size_t>(frozenN + i);
        const auto p = initPos[idx] + Tempest::Vec3{600.f, 0.f, 0.f};
        items[idx].setPosition(p);
        baseIdx.setPosition(static_cast<uint32_t>(idx), p.x, p.y, p.z);
        }
      R::tickAabbs(world);
      baseIdx.tickAabbs();
      constexpr float kChurnDx[4] = {600.f, 1200.f, 0.f, 600.f};
      std::snprintf(label, sizeof(label), "frozen_tick_churn_N%d", frozenN);
      runPairedABBA(label, 6,
        [&]() -> uint64_t {
          const int s = stepBase++;
          const int grp = (s & 1) ? 0 : 1;
          const float dx = kChurnDx[static_cast<size_t>(s & 3)];
          for(int i = 0; i < kChurnPerGroup; ++i) {
            const size_t idx = static_cast<size_t>(frozenN + grp * kChurnPerGroup + i);
            const auto& baseP = initPos[idx];
            baseIdx.setPosition(static_cast<uint32_t>(idx), baseP.x + dx, baseP.y, baseP.z);
            }
          baseIdx.tickAabbs();
          return static_cast<uint64_t>(kChurnPerGroup);
          },
        [&]() -> uint64_t {
          const int s = stepFast++;
          const int grp = (s & 1) ? 0 : 1;
          const float dx = kChurnDx[static_cast<size_t>(s & 3)];
          for(int i = 0; i < kChurnPerGroup; ++i) {
            const size_t idx = static_cast<size_t>(frozenN + grp * kChurnPerGroup + i);
            const auto& baseP = initPos[idx];
            items[idx].setPosition({baseP.x + dx, baseP.y, baseP.z});
            }
          R::tickAabbs(world);
          return static_cast<uint64_t>(kChurnPerGroup);
          });
      }

    // Ray benchmarks (60 cm and 10,000 cm) at N = 10,000 and N = 20,000 frozen NPCs.
    for(const int rayN : {10000, 20000}) {
      DynamicWorld world(nullptr, asset::WorldMesh{});
      std::mt19937 rng(0x2956A110u + static_cast<uint32_t>(rayN));
      std::uniform_real_distribution<float> xDist(-16000.f, 16000.f);
      std::uniform_real_distribution<float> zDist(-32000.f, 32000.f);
      std::uniform_real_distribution<float> yawDist(0.f, 6.283185f);
      std::vector<DynamicWorld::NpcItem> items;
      std::vector<int> tokens(static_cast<size_t>(rayN), 0);
      std::vector<Tempest::Vec3> initPos(static_cast<size_t>(rayN));
      std::vector<const R::Body*> bodies(static_cast<size_t>(rayN), nullptr);
      items.reserve(static_cast<size_t>(rayN));

      for(int i = 0; i < rayN; ++i) {
        initPos[static_cast<size_t>(i)] = {xDist(rng), 0.f, zDist(rng)};
        items.push_back(world.addGhostObj(&shape));
        items.back().setUserPointer(reinterpret_cast<Npc*>(&tokens[static_cast<size_t>(i)]));
        items.back().setPosition(initPos[static_cast<size_t>(i)]);
        bodies[static_cast<size_t>(i)] = R::lastActiveBody(world);
        }
      Baseline1DFrozenNpcIndex baseIdx;
      baseIdx.init(initPos, bodies, 25.f, 180.f);
      R::tick(world);
      R::tick(world);
      baseIdx.tickAabbs();
      baseIdx.tickAabbs();

      std::vector<std::pair<Tempest::Vec3, float>> rays(200);
      for(auto& r : rays)
        r = {{xDist(rng), 90.f, zDist(rng)}, yawDist(rng)};
      for(const float reach : {60.f, 10000.f}) {
        const auto endAt = [&](const auto& r) {
          return r.first + Tempest::Vec3{std::cos(r.second), 0.f, std::sin(r.second)} * reach;
          };
        char label[64];
        std::snprintf(label, sizeof(label), "frozen_ray_1d_vs_2d_%dcm_N%d", static_cast<int>(reach), rayN);
        runPairedABBA(label, 4,
          [&]() -> uint64_t {
            uint64_t acc = 0;
            float t = 0.f;
            for(const auto& r : rays)
              acc += baseIdx.rayTestFirst(world, r.first, endAt(r), 1.f, t) != nullptr ? 1u : 0u;
            return acc;
            },
          [&]() -> uint64_t {
            uint64_t acc = 0;
            float t = 0.f;
            for(const auto& r : rays)
              acc += R::one(world, r.first, endAt(r), 1.f, nullptr, t) != nullptr ? 1u : 0u;
            return acc;
            });
        }
      }
  }
  }

} // namespace

int main(int argc, char** argv) {
  if(argc >= 2 && std::string_view(argv[1]) == "--no-cells-smoke") {
    testDynamicWorldNpcBodyList(false);
    testNpcRays(false, false);
    testNpcRays(false, true);
    testMultiBandXZParity(false);
    testRidersOfMovingSupports();
    testSleepingItemsNearCharacters();
    testLoneFrozenNeighbour();
    testNarrowPassage();
    testNpcContacts();
    if(g_failCount != 0) {
      std::fprintf(stderr, "gothic-npccontactgrid-contract (--no-cells-smoke): %d failure(s)\n", g_failCount);
      return EXIT_FAILURE;
      }
    std::puts("PASS gothic-npccontactgrid-contract (--no-cells-smoke)");
    return EXIT_SUCCESS;
    }

#if !defined(_WIN32)
  // Spawn isolated re-exec child at the top of main() before any DynamicWorld/Jolt threads
  // are created so static-init npcPairBoundsFirst sees JIVAT_NPC_PAIR_BOUNDS_FIRST=0.
  if(argv != nullptr && argv[0] != nullptr) {
    std::fflush(nullptr);
    const pid_t pid = fork();
    CHECK(pid >= 0);
    if(pid == 0) {
      setenv("JIVAT_NPC_PAIR_BOUNDS_FIRST", "0", 1);
      char arg1[] = "--no-cells-smoke";
      char* childArgv[] = { argv[0], arg1, nullptr };
      execv(argv[0], childArgv);
      _exit(127);
      }
    if(pid > 0) {
      int status = 0;
      CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
      }
    }
#endif

  testEmptyAndBoundaries();
  testAllEraseSwapTopologies();
  testKnuthRChurnAndDifferentialFuzz();
  testZeroAllocAndCrowdedTableCap();
  testCandidatesSegmentParity();
  testDynamicWorldNpcBodyList(true);
  testNpcRays(true, false);
  testNpcRays(true, true);
  testMultiBandXZParity(true);
  testFrozenVisitO1AndRayLocality();
  testZeroAllocSteadyState();
  testRidersOfMovingSupports();
  testSleepingItemsNearCharacters();
  testLoneFrozenNeighbour();
  testNarrowPassage();
  testNpcContacts();

  runBenchmarks();

  if(g_failCount != 0) {
    std::fprintf(stderr, "gothic-npccontactgrid-contract: %d failure(s)\n", g_failCount);
    return EXIT_FAILURE;
    }
  std::puts("PASS gothic-npccontactgrid-contract");
  return EXIT_SUCCESS;
  }
