#pragma once

#include <Jolt/Jolt.h>
#include <Jolt/Geometry/AABox.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

// Compact 2D XZ spatial index for active character-category rigid bodies.
// Rebuilt lazily only when activeCharacterGridDirty is set; retains all heap
// buffers across clear()/rebuild() so steady-state ticks perform 0 allocations.
class ActiveCharacterGrid final {
  public:
    static constexpr float    CellSizeM        = 2.0f;
    static constexpr float    InvCellSizeM     = 0.5f;
    static constexpr size_t   MinTableCapacity = 1024;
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
      uint32_t cellNext = Invalid;
      };
    static_assert(sizeof(GridNode) == 16 && std::is_trivially_copyable_v<GridNode>,
                  "GridNode must stay 16 bytes and trivially copyable");

    struct BodyRecord final {
      mutable uint32_t queryStamp = 0;
      };

    void ensureInitialized() {
      if(table.empty()) {
        table.resize(MinTableCapacity);
        usedBuckets.reserve(MinTableCapacity);
        nodes.reserve(MinTableCapacity);
        records.reserve(256);
        boxes.reserve(256);
        overflowSlots.reserve(64);
        }
      }

    void clear() noexcept {
      boxes.clear();
      records.clear();
      overflowSlots.clear();
      nodes.clear();
      if(occupied != 0) {
        if(usedBuckets.size() * 4u < table.size()) {
          for(const size_t idx : usedBuckets)
            table[idx] = CellBucket{};
          } else {
          std::fill(table.begin(), table.end(), CellBucket{});
          }
        occupied = 0;
        }
      usedBuckets.clear();
      }

    void beginRebuild() noexcept {
      clear();
      }

    void addBox(const JPH::AABox& bounds) {
      boxes.push_back(bounds);
      }

    void endRebuild() {
      if(boxes.size() <= 8u)
        return;

      ensureCapacityFor(boxes.size());
      records.assign(boxes.size(), BodyRecord{});

      for(size_t s = 0; s < boxes.size(); ++s) {
        const JPH::AABox& b = boxes[s];
        const float minX = b.mMin.GetX(), minY = b.mMin.GetY(), minZ = b.mMin.GetZ();
        const float maxX = b.mMax.GetX(), maxY = b.mMax.GetY(), maxZ = b.mMax.GetZ();
        if(!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(minZ) ||
           !std::isfinite(maxX) || !std::isfinite(maxY) || !std::isfinite(maxZ))
          continue;
        if(minX > maxX || minY > maxY || minZ > maxZ)
          continue;
        if(minX < -CoordLimitM || maxX > CoordLimitM || minZ < -CoordLimitM || maxZ > CoordLimitM) {
          overflowSlots.push_back(static_cast<uint32_t>(s));
          continue;
          }
        const int64_t x0 = static_cast<int64_t>(std::floor(static_cast<double>(minX) * static_cast<double>(InvCellSizeM)));
        const int64_t x1 = static_cast<int64_t>(std::floor(static_cast<double>(maxX) * static_cast<double>(InvCellSizeM)));
        const int64_t z0 = static_cast<int64_t>(std::floor(static_cast<double>(minZ) * static_cast<double>(InvCellSizeM)));
        const int64_t z1 = static_cast<int64_t>(std::floor(static_cast<double>(maxZ) * static_cast<double>(InvCellSizeM)));
        const int64_t nx = x1 - x0 + 1;
        const int64_t nz = z1 - z0 + 1;
        if(nx <= 0 || nz <= 0 || nx > MaxBodyCells || nz > MaxBodyCells || (nx * nz) > MaxBodyCells) {
          overflowSlots.push_back(static_cast<uint32_t>(s));
          continue;
          }
        const int32_t ix0 = static_cast<int32_t>(x0);
        const int32_t ix1 = static_cast<int32_t>(x1);
        const int32_t iz0 = static_cast<int32_t>(z0);
        const int32_t iz1 = static_cast<int32_t>(z1);
        for(int32_t iz = iz0; iz <= iz1; ++iz) {
          for(int32_t ix = ix0; ix <= ix1; ++ix)
            insertCell(static_cast<uint32_t>(s), key(ix, iz));
          }
        }
      }

    bool query(const JPH::AABox& bounds) const noexcept {
      if(boxes.empty())
        return false;
      if(boxes.size() <= 8u) {
        for(const auto& b : boxes) {
          if(b.Overlaps(bounds))
            return true;
          }
        return false;
        }
      const float minX = bounds.mMin.GetX(), minY = bounds.mMin.GetY(), minZ = bounds.mMin.GetZ();
      const float maxX = bounds.mMax.GetX(), maxY = bounds.mMax.GetY(), maxZ = bounds.mMax.GetZ();
      if(!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(minZ) ||
         !std::isfinite(maxX) || !std::isfinite(maxY) || !std::isfinite(maxZ))
        return false;
      if(minX > maxX || minY > maxY || minZ > maxZ)
        return false;
      if(minX < -CoordLimitM || maxX > CoordLimitM || minZ < -CoordLimitM || maxZ > CoordLimitM) {
        for(const auto& b : boxes) {
          if(b.Overlaps(bounds))
            return true;
          }
        return false;
        }
      const int64_t x0 = static_cast<int64_t>(std::floor(static_cast<double>(minX) * static_cast<double>(InvCellSizeM)));
      const int64_t x1 = static_cast<int64_t>(std::floor(static_cast<double>(maxX) * static_cast<double>(InvCellSizeM)));
      const int64_t z0 = static_cast<int64_t>(std::floor(static_cast<double>(minZ) * static_cast<double>(InvCellSizeM)));
      const int64_t z1 = static_cast<int64_t>(std::floor(static_cast<double>(maxZ) * static_cast<double>(InvCellSizeM)));
      const int64_t nx = x1 - x0 + 1;
      const int64_t nz = z1 - z0 + 1;
      if(nx <= 0 || nz <= 0 || nx > MaxQueryCells || nz > MaxQueryCells || (nx * nz) > MaxQueryCells) {
        for(const auto& b : boxes) {
          if(b.Overlaps(bounds))
            return true;
          }
        return false;
        }

      for(const uint32_t s : overflowSlots) {
        if(boxes[s].Overlaps(bounds))
          return true;
        }

      if(occupied != 0 && !table.empty()) {
        const uint32_t stamp = nextQueryStamp();
        const size_t   mask  = table.size() - 1u;
        const int32_t  ix0   = static_cast<int32_t>(x0);
        const int32_t  ix1   = static_cast<int32_t>(x1);
        const int32_t  iz0   = static_cast<int32_t>(z0);
        const int32_t  iz1   = static_cast<int32_t>(z1);
        for(int32_t iz = iz0; iz <= iz1; ++iz) {
          for(int32_t ix = ix0; ix <= ix1; ++ix) {
            const uint64_t k   = key(ix, iz);
            size_t         idx = static_cast<size_t>(hashKey(k)) & mask;
            while(table[idx].head != Invalid) {
              if(table[idx].key == k) {
                for(uint32_t cur = table[idx].head; cur != Invalid; cur = nodes[cur].cellNext) {
                  const uint32_t s = nodes[cur].bodySlot;
                  if(records[s].queryStamp == stamp)
                    continue;
                  records[s].queryStamp = stamp;
                  if(boxes[s].Overlaps(bounds))
                    return true;
                  }
                break;
                }
              idx = (idx + 1u) & mask;
              }
            }
          }
        }
      return false;
      }

    size_t occupiedCells() const noexcept { return occupied; }
    size_t boxCount() const noexcept { return boxes.size(); }

  private:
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

    void ensureCapacityFor(size_t count) {
      size_t targetTable = MinTableCapacity;
      const size_t desired = count * 16u;
      while(targetTable < desired)
        targetTable *= 2u;
      if(table.size() < targetTable) {
        table.assign(targetTable, CellBucket{});
        usedBuckets.reserve(targetTable);
        }
      if(nodes.capacity() < count * 8u)
        nodes.reserve(std::max(MinTableCapacity, count * 8u));
      if(records.capacity() < count)
        records.reserve(count);
      if(overflowSlots.capacity() < 64u)
        overflowSlots.reserve(64u);
      }

    void rehash(size_t newCap) {
      std::vector<CellBucket> next(newCap);
      const size_t            mask = newCap - 1u;
      usedBuckets.clear();
      if(usedBuckets.capacity() < newCap)
        usedBuckets.reserve(newCap);
      for(const auto& b : table) {
        if(b.head == Invalid)
          continue;
        size_t idx = static_cast<size_t>(hashKey(b.key)) & mask;
        while(next[idx].head != Invalid)
          idx = (idx + 1u) & mask;
        next[idx] = b;
        usedBuckets.push_back(idx);
        }
      table.swap(next);
      }

    void insertCell(uint32_t bodySlot, uint64_t k) {
      if(table.empty())
        ensureInitialized();
      size_t mask = table.size() - 1u;
      size_t idx  = static_cast<size_t>(hashKey(k)) & mask;
      while(table[idx].head != Invalid) {
        if(table[idx].key == k) {
          const uint32_t nodeIdx = static_cast<uint32_t>(nodes.size());
          nodes.push_back(GridNode{k, bodySlot, table[idx].head});
          table[idx].head = nodeIdx;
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
      const uint32_t nodeIdx = static_cast<uint32_t>(nodes.size());
      nodes.push_back(GridNode{k, bodySlot, Invalid});
      table[idx].key  = k;
      table[idx].head = nodeIdx;
      usedBuckets.push_back(idx);
      ++occupied;
      }

    std::vector<JPH::AABox> boxes;
    std::vector<CellBucket> table;
    std::vector<GridNode>   nodes;
    std::vector<BodyRecord> records;
    std::vector<uint32_t>   overflowSlots;
    std::vector<size_t>     usedBuckets;
    size_t                  occupied          = 0;
    mutable uint32_t        currentQueryStamp = 0;
  };

// Fixed-capacity 2D XZ spatial history grid for moved/spawned/removed character-category bodies.
// Pre-allocates 8192 slots once on first use (or first VirtualCharacter creation) and never
// reallocates or rehashes during CollisionWorld::tick() or VirtualCharacter::move().
class MovedCellGrid final {
  public:
    static constexpr float   CellSizeM        = 2.0f;
    static constexpr float   InvCellSizeM     = 0.5f;
    static constexpr float   CoordLimitM      = 1.0e7f;
    static constexpr int64_t MaxBodyCells     = 64;
    static constexpr int64_t MaxQueryCells    = 256;
    static constexpr size_t  MaxMovedCells    = 4096;
    static constexpr size_t  TableCapacity    = MaxMovedCells * 2u; // 8192
    static constexpr size_t  MaxMovedOverflow = 16;

    struct CellEntry final {
      uint64_t key  = 0;
      uint64_t seq  = 0; // 0 == empty slot
      float    minY = 0.f;
      float    maxY = 0.f;
      };
    static_assert(sizeof(CellEntry) == 24 && std::is_trivially_copyable_v<CellEntry>,
                  "CellEntry must stay 24 bytes and trivially copyable");

    struct MovedOverflowEntry final {
      uint64_t   seq = 0;
      JPH::AABox bounds;
      };

    void ensureInitialized() {
      if(table.empty())
        table.resize(TableCapacity);
      if(overflowBoxes.capacity() < MaxMovedOverflow)
        overflowBoxes.reserve(MaxMovedOverflow);
      }

    void clear() noexcept {
      if(occupied != 0 && !table.empty()) {
        std::fill(table.begin(), table.end(), CellEntry{});
        occupied = 0;
        }
      overflowBoxes.clear();
      }

    template<class MinLiveSeqFn, class OverflowFn>
    void recordBox(const JPH::AABox& expandedBounds, uint64_t seq,
                   MinLiveSeqFn&& minLiveSeqFn, OverflowFn&& onOverflowFallbackFn) {
      if(seq == 0u)
        return;
      const float minX = expandedBounds.mMin.GetX(), minY = expandedBounds.mMin.GetY(), minZ = expandedBounds.mMin.GetZ();
      const float maxX = expandedBounds.mMax.GetX(), maxY = expandedBounds.mMax.GetY(), maxZ = expandedBounds.mMax.GetZ();
      if(!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(minZ) ||
         !std::isfinite(maxX) || !std::isfinite(maxY) || !std::isfinite(maxZ))
        return;
      if(minX > maxX || minY > maxY || minZ > maxZ)
        return;

      ensureInitialized();

      const bool outOfCoordLimit =
          (minX < -CoordLimitM || maxX > CoordLimitM || minZ < -CoordLimitM || maxZ > CoordLimitM);
      int64_t x0 = 0, x1 = -1, z0 = 0, z1 = -1, nx = 0, nz = 0;
      if(!outOfCoordLimit) {
        x0 = static_cast<int64_t>(std::floor(static_cast<double>(minX) * static_cast<double>(InvCellSizeM)));
        x1 = static_cast<int64_t>(std::floor(static_cast<double>(maxX) * static_cast<double>(InvCellSizeM)));
        z0 = static_cast<int64_t>(std::floor(static_cast<double>(minZ) * static_cast<double>(InvCellSizeM)));
        z1 = static_cast<int64_t>(std::floor(static_cast<double>(maxZ) * static_cast<double>(InvCellSizeM)));
        nx = x1 - x0 + 1;
        nz = z1 - z0 + 1;
        }
      if(outOfCoordLimit || nx <= 0 || nz <= 0 || nx > MaxBodyCells || nz > MaxBodyCells || (nx * nz) > MaxBodyCells) {
        for(auto& entry : overflowBoxes) {
          if(entry.bounds.Overlaps(expandedBounds)) {
            entry.seq = std::max(entry.seq, seq);
            entry.bounds.Encapsulate(expandedBounds);
            return;
            }
          }
        if(overflowBoxes.size() >= MaxMovedOverflow) {
          prune(minLiveSeqFn());
          if(overflowBoxes.size() >= MaxMovedOverflow) {
            onOverflowFallbackFn();
            return;
            }
          }
        overflowBoxes.push_back(MovedOverflowEntry{seq, expandedBounds});
        return;
        }

      const size_t  mask = table.size() - 1u;
      const int32_t ix0  = static_cast<int32_t>(x0);
      const int32_t ix1  = static_cast<int32_t>(x1);
      const int32_t iz0  = static_cast<int32_t>(z0);
      const int32_t iz1  = static_cast<int32_t>(z1);
      for(int32_t iz = iz0; iz <= iz1; ++iz) {
        for(int32_t ix = ix0; ix <= ix1; ++ix) {
          const uint64_t k   = key(ix, iz);
          size_t         idx = static_cast<size_t>(hashKey(k)) & mask;
          while(table[idx].seq != 0u && table[idx].key != k)
            idx = (idx + 1u) & mask;
          if(table[idx].seq != 0u) {
            table[idx].seq  = std::max(table[idx].seq, seq);
            table[idx].minY = std::min(table[idx].minY, minY);
            table[idx].maxY = std::max(table[idx].maxY, maxY);
            continue;
            }
          if(occupied >= MaxMovedCells) {
            prune(minLiveSeqFn());
            if(occupied > (MaxMovedCells * 3u) / 4u) {
              onOverflowFallbackFn();
              return;
              }
            idx = static_cast<size_t>(hashKey(k)) & mask;
            while(table[idx].seq != 0u && table[idx].key != k)
              idx = (idx + 1u) & mask;
            if(table[idx].seq != 0u) {
              table[idx].seq  = std::max(table[idx].seq, seq);
              table[idx].minY = std::min(table[idx].minY, minY);
              table[idx].maxY = std::max(table[idx].maxY, maxY);
              continue;
              }
            }
          table[idx] = CellEntry{k, seq, minY, maxY};
          ++occupied;
          }
        }
      }

    bool overlaps(const JPH::AABox& bounds, uint64_t sinceSeq) const noexcept {
      for(const auto& entry : overflowBoxes) {
        if(entry.seq > sinceSeq && entry.bounds.Overlaps(bounds))
          return true;
        }
      if(occupied == 0u || table.empty())
        return false;
      const float minX = bounds.mMin.GetX(), minY = bounds.mMin.GetY(), minZ = bounds.mMin.GetZ();
      const float maxX = bounds.mMax.GetX(), maxY = bounds.mMax.GetY(), maxZ = bounds.mMax.GetZ();
      if(!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(minZ) ||
         !std::isfinite(maxX) || !std::isfinite(maxY) || !std::isfinite(maxZ))
        return false;
      if(minX > maxX || minY > maxY || minZ > maxZ)
        return false;
      if(minX < -CoordLimitM || maxX > CoordLimitM || minZ < -CoordLimitM || maxZ > CoordLimitM)
        return true;

      const int64_t x0 = static_cast<int64_t>(std::floor(static_cast<double>(minX) * static_cast<double>(InvCellSizeM)));
      const int64_t x1 = static_cast<int64_t>(std::floor(static_cast<double>(maxX) * static_cast<double>(InvCellSizeM)));
      const int64_t z0 = static_cast<int64_t>(std::floor(static_cast<double>(minZ) * static_cast<double>(InvCellSizeM)));
      const int64_t z1 = static_cast<int64_t>(std::floor(static_cast<double>(maxZ) * static_cast<double>(InvCellSizeM)));
      const int64_t nx = x1 - x0 + 1;
      const int64_t nz = z1 - z0 + 1;
      if(nx <= 0 || nz <= 0 || nx > MaxQueryCells || nz > MaxQueryCells || (nx * nz) > MaxQueryCells)
        return true;

      const size_t  mask = table.size() - 1u;
      const int32_t ix0  = static_cast<int32_t>(x0);
      const int32_t ix1  = static_cast<int32_t>(x1);
      const int32_t iz0  = static_cast<int32_t>(z0);
      const int32_t iz1  = static_cast<int32_t>(z1);
      for(int32_t iz = iz0; iz <= iz1; ++iz) {
        for(int32_t ix = ix0; ix <= ix1; ++ix) {
          const uint64_t k   = key(ix, iz);
          size_t         idx = static_cast<size_t>(hashKey(k)) & mask;
          while(table[idx].seq != 0u) {
            if(table[idx].key == k) {
              if(table[idx].seq > sinceSeq && table[idx].maxY >= minY && table[idx].minY <= maxY)
                return true;
              break;
              }
            idx = (idx + 1u) & mask;
            }
          }
        }
      return false;
      }

    size_t occupiedCells() const noexcept { return occupied; }
    size_t overflowCount() const noexcept { return overflowBoxes.size(); }

  private:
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

    void eraseAt(size_t hole) noexcept {
      const size_t mask = table.size() - 1u;
      --occupied;
      size_t cur = (hole + 1u) & mask;
      while(table[cur].seq != 0u) {
        const size_t natural = static_cast<size_t>(hashKey(table[cur].key)) & mask;
        if(((hole - natural) & mask) < ((cur - natural) & mask)) {
          table[hole] = table[cur];
          hole        = cur;
          }
        cur = (cur + 1u) & mask;
        }
      table[hole] = CellEntry{};
      }

    void prune(uint64_t minKeep) noexcept {
      overflowBoxes.erase(
          std::remove_if(overflowBoxes.begin(), overflowBoxes.end(),
                         [minKeep](const MovedOverflowEntry& e) { return e.seq <= minKeep; }),
          overflowBoxes.end());
      if(table.empty() || occupied == 0u)
        return;
      for(size_t i = 0; i < table.size();) {
        if(table[i].seq != 0u && table[i].seq <= minKeep) {
          eraseAt(i);
          continue;
          }
        ++i;
        }
      }

    std::vector<CellEntry>          table;
    std::vector<MovedOverflowEntry> overflowBoxes;
    size_t                          occupied = 0;
  };
