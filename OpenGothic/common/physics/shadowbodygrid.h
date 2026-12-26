#pragma once

#include <Jolt/Jolt.h>
#include <Jolt/Geometry/AABox.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

struct ShadowBodyGridContractAccess;

// Flat open-addressed 2D XZ spatial hash + dense intrusive doubly-linked cell lists.
// Body slots mirror CollisionWorld::Impl::shadowBodies, including O(1) swap-with-last removals.
class ShadowBodyGrid final {
  public:
    static constexpr float    CellSizeM        = 2.0f;
    static constexpr float    InvCellSizeM     = 0.5f;
    static constexpr size_t   MinTableCapacity = 64;
    static constexpr int64_t  MaxBodyCells     = 64;
    static constexpr int64_t  MaxQueryCells    = 256;
    static constexpr float    CoordLimitM      = 1.0e7f;
    static constexpr uint32_t Invalid          = UINT32_MAX;

    struct CellBucket final {
      uint64_t key  = 0;
      uint32_t head = Invalid;
      uint32_t pad  = 0;
      };
    static_assert(sizeof(CellBucket) == 16 && std::is_trivially_copyable_v<CellBucket>,
                  "CellBucket must stay 16 bytes and trivially copyable");

    struct GridNode final {
      uint64_t cellKey  = 0;
      uint32_t bodySlot = Invalid;
      uint32_t cellPrev = Invalid;
      uint32_t cellNext = Invalid;
      uint32_t bodyNext = Invalid;
      };
    static_assert(sizeof(GridNode) == 24 && std::is_trivially_copyable_v<GridNode>,
                  "GridNode must stay 24 bytes and trivially copyable");

    struct CellSpan final {
      int32_t x0       = 0;
      int32_t x1       = -1;
      int32_t z0       = 0;
      int32_t z1       = -1;
      bool    valid    = false;
      bool    overflow = false;

      bool operator==(const CellSpan&) const noexcept = default;
      };

    struct BodyRecord final {
      CellSpan         span;
      uint32_t         gridHead     = Invalid;
      uint32_t         overflowSlot = Invalid;
      mutable uint32_t queryStamp   = 0;
      };

    static CellSpan computeSpan(const JPH::AABox& bounds) noexcept {
      return computeSpan(bounds.mMin.GetX(), bounds.mMin.GetY(), bounds.mMin.GetZ(),
                         bounds.mMax.GetX(), bounds.mMax.GetY(), bounds.mMax.GetZ());
      }

    static CellSpan computeSpan(float minX, float minY, float minZ,
                                float maxX, float maxY, float maxZ) noexcept {
      if(!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(minZ) ||
         !std::isfinite(maxX) || !std::isfinite(maxY) || !std::isfinite(maxZ))
        return CellSpan{};
      if(minX > maxX || minY > maxY || minZ > maxZ)
        return CellSpan{};
      if(minX < -CoordLimitM || maxX > CoordLimitM || minZ < -CoordLimitM || maxZ > CoordLimitM) {
        CellSpan span;
        span.valid    = true;
        span.overflow = true;
        return span;
        }
      const int64_t x0 = static_cast<int64_t>(std::floor(static_cast<double>(minX) * static_cast<double>(InvCellSizeM)));
      const int64_t x1 = static_cast<int64_t>(std::floor(static_cast<double>(maxX) * static_cast<double>(InvCellSizeM)));
      const int64_t z0 = static_cast<int64_t>(std::floor(static_cast<double>(minZ) * static_cast<double>(InvCellSizeM)));
      const int64_t z1 = static_cast<int64_t>(std::floor(static_cast<double>(maxZ) * static_cast<double>(InvCellSizeM)));
      const int64_t nx = x1 - x0 + 1;
      const int64_t nz = z1 - z0 + 1;
      if(nx <= 0 || nz <= 0 || nx > MaxBodyCells || nz > MaxBodyCells || (nx * nz) > MaxBodyCells) {
        CellSpan span;
        span.valid    = true;
        span.overflow = true;
        return span;
        }
      CellSpan span;
      span.x0       = static_cast<int32_t>(x0);
      span.x1       = static_cast<int32_t>(x1);
      span.z0       = static_cast<int32_t>(z0);
      span.z1       = static_cast<int32_t>(z1);
      span.valid    = true;
      span.overflow = false;
      return span;
      }

    void addEmpty() {
      records.push_back(BodyRecord{});
      }

    bool update(size_t slot, const JPH::AABox& bounds) {
      return update(slot,
                    bounds.mMin.GetX(), bounds.mMin.GetY(), bounds.mMin.GetZ(),
                    bounds.mMax.GetX(), bounds.mMax.GetY(), bounds.mMax.GetZ());
      }

    bool update(size_t slot, float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
      const CellSpan newSpan = computeSpan(minX, minY, minZ, maxX, maxY, maxZ);
      BodyRecord&    rec     = records[slot];
      if(newSpan == rec.span)
        return false;

      const uint32_t s = static_cast<uint32_t>(slot);
      unlinkRecord(s);
      rec.span = newSpan;
      if(newSpan.valid) {
        if(newSpan.overflow)
          addToOverflow(s);
        else
          linkSpan(s, newSpan);
        }
      return true;
      }

    void eraseSwap(size_t slot) {
      const uint32_t s    = static_cast<uint32_t>(slot);
      const uint32_t last = static_cast<uint32_t>(records.size() - 1u);
      unlinkRecord(s);
      if(s != last) {
        records[s] = records[last];
        for(uint32_t cur = records[s].gridHead; cur != Invalid; cur = nodes[cur].bodyNext)
          nodes[cur].bodySlot = s;
        if(records[s].overflowSlot != Invalid)
          overflowSlots[records[s].overflowSlot] = s;
        }
      records.pop_back();
      }

    template<class Accept>
    bool query(const JPH::AABox& bounds, std::vector<size_t>& out, Accept&& accept,
               uint64_t* slotVisitsOut = nullptr) const {
      return query(bounds.mMin.GetX(), bounds.mMin.GetY(), bounds.mMin.GetZ(),
                   bounds.mMax.GetX(), bounds.mMax.GetY(), bounds.mMax.GetZ(),
                   out, std::forward<Accept>(accept), slotVisitsOut);
      }

    template<class Accept>
    bool query(float minX, float minY, float minZ, float maxX, float maxY, float maxZ,
               std::vector<size_t>& out, Accept&& accept, uint64_t* slotVisitsOut = nullptr) const {
      out.clear();
      if(!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(minZ) ||
         !std::isfinite(maxX) || !std::isfinite(maxY) || !std::isfinite(maxZ))
        return true;
      if(minX > maxX || minY > maxY || minZ > maxZ)
        return true;
      if(records.empty() || (occupied == 0 && overflowSlots.empty()))
        return true;
      if(minX < -CoordLimitM || maxX > CoordLimitM || minZ < -CoordLimitM || maxZ > CoordLimitM)
        return false;

      const int64_t x0 = static_cast<int64_t>(std::floor(static_cast<double>(minX) * static_cast<double>(InvCellSizeM)));
      const int64_t x1 = static_cast<int64_t>(std::floor(static_cast<double>(maxX) * static_cast<double>(InvCellSizeM)));
      const int64_t z0 = static_cast<int64_t>(std::floor(static_cast<double>(minZ) * static_cast<double>(InvCellSizeM)));
      const int64_t z1 = static_cast<int64_t>(std::floor(static_cast<double>(maxZ) * static_cast<double>(InvCellSizeM)));
      const int64_t nx = x1 - x0 + 1;
      const int64_t nz = z1 - z0 + 1;
      if(nx <= 0 || nz <= 0 || nx > MaxQueryCells || nz > MaxQueryCells)
        return false;
      const int64_t cellCount = nx * nz;
      if(cellCount > MaxQueryCells || static_cast<size_t>(cellCount) > records.size())
        return false;

      const uint32_t stamp = nextQueryStamp();
      if(occupied != 0) {
        const size_t  mask = table.size() - 1u;
        const int32_t ix0  = static_cast<int32_t>(x0);
        const int32_t ix1  = static_cast<int32_t>(x1);
        const int32_t iz0  = static_cast<int32_t>(z0);
        const int32_t iz1  = static_cast<int32_t>(z1);
        for(int32_t iz = iz0; iz <= iz1; ++iz) {
          for(int32_t ix = ix0; ix <= ix1; ++ix) {
            const uint64_t k   = key(ix, iz);
            size_t         idx = static_cast<size_t>(hashKey(k)) & mask;
            while(table[idx].head != Invalid) {
              if(table[idx].key == k) {
                for(uint32_t cur = table[idx].head; cur != Invalid; cur = nodes[cur].cellNext) {
                  const uint32_t s = nodes[cur].bodySlot;
                  if(slotVisitsOut != nullptr)
                    ++(*slotVisitsOut);
                  if(records[s].queryStamp == stamp)
                    continue;
                  records[s].queryStamp = stamp;
                  if(accept(static_cast<size_t>(s)))
                    out.push_back(static_cast<size_t>(s));
                  }
                break;
                }
              idx = (idx + 1u) & mask;
              }
            }
          }
        }
      for(const uint32_t s : overflowSlots) {
        if(slotVisitsOut != nullptr)
          ++(*slotVisitsOut);
        if(records[s].queryStamp == stamp)
          continue;
        records[s].queryStamp = stamp;
        if(accept(static_cast<size_t>(s)))
          out.push_back(static_cast<size_t>(s));
        }
      return true;
      }

    size_t size() const noexcept { return records.size(); }
    size_t occupiedCells() const noexcept { return occupied; }
    size_t tableCapacity() const noexcept { return table.size(); }
    size_t nodeCount() const noexcept { return nodes.size(); }
    size_t overflowCount() const noexcept { return overflowSlots.size(); }

  private:
    friend struct ShadowBodyGridContractAccess;

    static uint64_t key(int32_t x, int32_t z) noexcept {
      return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(z));
      }

    static uint64_t hashKey(uint64_t k) noexcept {
      k ^= k >> 30;
      k *= 0xbf58476d1ce4e5b9ull;
      k ^= k >> 27;
      k *= 0x94d049bb133111ebull;
      k ^= k >> 31;
      return k;
      }

    uint32_t nextQueryStamp() const noexcept {
      if(++currentQueryStamp == 0u) {
        currentQueryStamp = 1u;
        for(const auto& r : records)
          r.queryStamp = 0u;
        }
      return currentQueryStamp;
      }

    size_t findBucket(uint64_t k) const noexcept {
      if(table.empty())
        return size_t(-1);
      const size_t mask = table.size() - 1u;
      size_t       idx  = static_cast<size_t>(hashKey(k)) & mask;
      while(table[idx].head != Invalid) {
        if(table[idx].key == k)
          return idx;
        idx = (idx + 1u) & mask;
        }
      return size_t(-1);
      }

    void rehash(size_t newCap) {
      std::vector<CellBucket> next(newCap);
      const size_t            mask = newCap - 1u;
      for(const auto& b : table) {
        if(b.head == Invalid)
          continue;
        size_t idx = static_cast<size_t>(hashKey(b.key)) & mask;
        while(next[idx].head != Invalid)
          idx = (idx + 1u) & mask;
        next[idx] = b;
        }
      table.swap(next);
      }

    uint32_t allocNode() {
      if(freeHead != Invalid) {
        const uint32_t idx = freeHead;
        freeHead = nodes[idx].bodyNext;
        nodes[idx] = GridNode{};
        return idx;
        }
      const uint32_t idx = static_cast<uint32_t>(nodes.size());
      nodes.push_back(GridNode{});
      return idx;
      }

    void freeNode(uint32_t idx) noexcept {
      nodes[idx]          = GridNode{};
      nodes[idx].bodyNext = freeHead;
      freeHead            = idx;
      }

    void linkNodeToCell(uint32_t nodeIdx, uint32_t s, uint64_t k) {
      if(table.empty())
        rehash(MinTableCapacity);
      size_t mask = table.size() - 1u;
      size_t idx  = static_cast<size_t>(hashKey(k)) & mask;
      while(table[idx].head != Invalid) {
        if(table[idx].key == k) {
          const uint32_t oldHead = table[idx].head;
          nodes[nodeIdx].cellKey  = k;
          nodes[nodeIdx].bodySlot = s;
          nodes[nodeIdx].cellPrev = Invalid;
          nodes[nodeIdx].cellNext = oldHead;
          nodes[oldHead].cellPrev = nodeIdx;
          table[idx].head         = nodeIdx;
          return;
          }
        idx = (idx + 1u) & mask;
        }
      if((occupied + 1u) * 2u > table.size()) {
        rehash(table.size() * 2u);
        mask = table.size() - 1u;
        idx  = static_cast<size_t>(hashKey(k)) & mask;
        while(table[idx].head != Invalid)
          idx = (idx + 1u) & mask;
        }
      table[idx].key          = k;
      table[idx].head         = nodeIdx;
      nodes[nodeIdx].cellKey  = k;
      nodes[nodeIdx].bodySlot = s;
      nodes[nodeIdx].cellPrev = Invalid;
      nodes[nodeIdx].cellNext = Invalid;
      ++occupied;
      }

    void eraseBucketAt(size_t hole) noexcept {
      const size_t mask = table.size() - 1u;
      --occupied;
      size_t cur = (hole + 1u) & mask;
      while(table[cur].head != Invalid) {
        const size_t natural = static_cast<size_t>(hashKey(table[cur].key)) & mask;
        if(((hole - natural) & mask) < ((cur - natural) & mask)) {
          table[hole] = table[cur];
          hole        = cur;
          }
        cur = (cur + 1u) & mask;
        }
      table[hole].head = Invalid;
      table[hole].key  = 0;
      }

    void unlinkNodeFromCell(uint32_t nodeIdx) noexcept {
      const GridNode& n = nodes[nodeIdx];
      if(n.cellNext != Invalid)
        nodes[n.cellNext].cellPrev = n.cellPrev;
      if(n.cellPrev != Invalid) {
        nodes[n.cellPrev].cellNext = n.cellNext;
        } else {
        const size_t bIdx = findBucket(n.cellKey);
        if(bIdx != size_t(-1)) {
          if(n.cellNext != Invalid)
            table[bIdx].head = n.cellNext;
          else
            eraseBucketAt(bIdx);
          }
        }
      }

    void linkSpan(uint32_t s, const CellSpan& span) {
      for(int32_t iz = span.z0; iz <= span.z1; ++iz) {
        for(int32_t ix = span.x0; ix <= span.x1; ++ix) {
          const uint32_t nodeIdx = allocNode();
          linkNodeToCell(nodeIdx, s, key(ix, iz));
          nodes[nodeIdx].bodyNext = records[s].gridHead;
          records[s].gridHead     = nodeIdx;
          }
        }
      }

    void addToOverflow(uint32_t s) {
      records[s].overflowSlot = static_cast<uint32_t>(overflowSlots.size());
      overflowSlots.push_back(s);
      }

    void unlinkRecord(uint32_t s) noexcept {
      const uint32_t ovSlot = records[s].overflowSlot;
      if(ovSlot != Invalid) {
        const uint32_t lastOv = static_cast<uint32_t>(overflowSlots.size() - 1u);
        if(ovSlot != lastOv) {
          const uint32_t movedBody = overflowSlots[lastOv];
          overflowSlots[ovSlot]           = movedBody;
          records[movedBody].overflowSlot = ovSlot;
          }
        overflowSlots.pop_back();
        records[s].overflowSlot = Invalid;
        }

      uint32_t nodeIdx = records[s].gridHead;
      while(nodeIdx != Invalid) {
        const uint32_t nextBodyNode = nodes[nodeIdx].bodyNext;
        unlinkNodeFromCell(nodeIdx);
        freeNode(nodeIdx);
        nodeIdx = nextBodyNode;
        }
      records[s].gridHead = Invalid;
      }

    std::vector<CellBucket> table;
    std::vector<GridNode>   nodes;
    std::vector<BodyRecord> records;
    std::vector<uint32_t>   overflowSlots;
    size_t                  occupied          = 0;
    uint32_t                freeHead          = Invalid;
    mutable uint32_t        currentQueryStamp = 0;
  };
