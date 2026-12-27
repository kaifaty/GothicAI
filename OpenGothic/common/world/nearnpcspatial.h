#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

struct NearestQueryProbe final {
  uint64_t enemyCalls           = 0;
  uint64_t enemyCandidateVisits = 0;
  uint64_t enemyNpcDerefs       = 0;
  uint64_t bodyCalls            = 0;
  uint64_t bodyCandidateVisits  = 0;
  uint64_t bodyNpcDerefs        = 0;
  uint64_t spatialBuilds        = 0;
  };

struct NearNpcSpatial final {
  static constexpr float    CellSize        = 512.f;
  static constexpr float    InvCellSize     = 1.f / CellSize;
  static constexpr float    CoordLimit      = 1.0e7f;
  static constexpr size_t   SmallThreshold  = 32;
  static constexpr size_t   DeadLinearLimit = 32;
  static constexpr int64_t  MaxQueryCells   = 256;
  static constexpr uint32_t EmptyBucket     = UINT32_MAX;
  static constexpr uint32_t DeadSlotBit     = uint32_t(1) << 31;

  struct Entry final {
    float    x       = 0.f;
    float    y       = 0.f;
    float    z       = 0.f;
    uint32_t nearIdx = 0; // exact index in WorldObjects::npcNear
    };
  static_assert(sizeof(Entry) == 16 && std::is_trivially_copyable_v<Entry>);

  struct Bucket final {
    uint64_t key       = 0;
    uint32_t begin     = 0;
    uint32_t deadBegin = 0; // [begin .. deadBegin) alive (!isDead), [deadBegin .. end) dead (isDead)
    uint32_t end       = 0;
    uint32_t pad       = 0;
    };
  static_assert(sizeof(Bucket) == 24 && std::is_trivially_copyable_v<Bucket>);

  std::vector<Entry>    entries;
  std::vector<Entry>    deadEntries;
  std::vector<Bucket>   buckets;
  std::vector<uint32_t> scratchCellSlot;
  std::vector<uint32_t> slotToEntry;
  bool                  useGrid         = false;
  bool                  hasWalkInterval = false;
  uint64_t              walkFrame       = 0;
  size_t                walkPassed      = 0;

  static bool isFiniteCoord(float v) noexcept {
    return std::isfinite(v) && std::abs(v) <= CoordLimit;
    }

  static int32_t cell(double cm) noexcept {
    return static_cast<int32_t>(std::floor(cm * (1.0 / double(CellSize))));
    }

  static uint64_t packKey(int32_t cx, int32_t cz) noexcept {
    return (uint64_t(uint32_t(cx)) << 32) | uint64_t(uint32_t(cz));
    }

  static uint64_t hashKey(uint64_t k) noexcept {
    k ^= k >> 30;
    k *= 0xbf58476d1ce4e5b9ull;
    k ^= k >> 27;
    k *= 0x94d049bb133111ebull;
    k ^= k >> 31;
    return k;
    }

  void clear() noexcept {
    entries.clear();
    deadEntries.clear();
    buckets.clear();
    scratchCellSlot.clear();
    slotToEntry.clear();
    useGrid         = false;
    hasWalkInterval = false;
    walkFrame       = 0;
    walkPassed      = 0;
    }

  bool matchesSlotPosition(uint32_t slot, float x, float y, float z) const noexcept {
    if(slot >= slotToEntry.size())
      return false;
    const uint32_t idx = slotToEntry[slot];
    if(idx >= entries.size())
      return false;
    const Entry& e = entries[idx];
    return e.x == x && e.y == y && e.z == z;
    }

  bool canQueryGrid(float x, float z, float reach, size_t candidateCount) const noexcept {
    int32_t x0 = 0, x1 = 0, z0 = 0, z1 = 0;
    return tryQueryBounds(x, z, reach, candidateCount, x0, x1, z0, z1);
    }

  bool tryQueryBounds(float x, float z, float reach, size_t candidateCount,
                      int32_t& outX0, int32_t& outX1, int32_t& outZ0, int32_t& outZ1) const noexcept {
    if(!useGrid)
      return false;
    if(!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(reach) ||
       std::abs(x) > CoordLimit || std::abs(z) > CoordLimit || reach < 0.f || reach > CoordLimit)
      return false;
    const int32_t x0 = cell(double(x) - double(reach));
    const int32_t x1 = cell(double(x) + double(reach));
    const int32_t z0 = cell(double(z) - double(reach));
    const int32_t z1 = cell(double(z) + double(reach));
    const int64_t nx = int64_t(x1) - int64_t(x0) + 1;
    const int64_t nz = int64_t(z1) - int64_t(z0) + 1;
    if(nx <= 0 || nz <= 0 || nx > MaxQueryCells || nz > MaxQueryCells)
      return false;
    const int64_t totalCells = nx * nz;
    if(totalCells > MaxQueryCells || size_t(totalCells) >= candidateCount)
      return false;
    outX0 = x0;
    outX1 = x1;
    outZ0 = z0;
    outZ1 = z1;
    return true;
    }

  const Bucket* findBucket(int32_t cx, int32_t cz) const noexcept {
    if(!useGrid || buckets.empty())
      return nullptr;
    const uint64_t k    = packKey(cx, cz);
    const size_t   mask = buckets.size() - 1u;
    size_t         pos  = size_t(hashKey(k)) & mask;
    for(;;) {
      const Bucket& b = buckets[pos];
      if(b.end == 0)
        return nullptr;
      if(b.key == k)
        return &b;
      pos = (pos + 1u) & mask;
      }
    }

  template<class ReadEntryFn>
  void rebuild(size_t count, size_t nearMemberCount, ReadEntryFn&& readEntry, uint64_t frame, size_t passed) {
    assert(count < size_t(DeadSlotBit));
    entries.clear();
    deadEntries.clear();
    slotToEntry.assign(nearMemberCount, EmptyBucket);
    useGrid         = false;
    hasWalkInterval = false;
    walkFrame       = frame;
    walkPassed      = passed;

    if(count == 0)
      return;

    auto buildLinear = [&]() {
      entries.clear();
      deadEntries.clear();
      hasWalkInterval = false;
      entries.reserve(count);
      for(size_t i = 0; i < count; ++i) {
        float    x = 0.f, y = 0.f, z = 0.f;
        bool     dead = false, walk = false;
        uint32_t slot = EmptyBucket;
        if(!readEntry(i, x, y, z, dead, walk, slot))
          continue;
        hasWalkInterval |= walk;
        const Entry    e{x, y, z, uint32_t(i)};
        const uint32_t dstIdx = static_cast<uint32_t>(entries.size());
        entries.push_back(e);
        if(slot < slotToEntry.size())
          slotToEntry[slot] = dstIdx;
        if(dead)
          deadEntries.push_back(e);
        }
      useGrid = false;
      };

    if(count <= SmallThreshold) {
      buildLinear();
      return;
      }

    size_t targetCap = 64;
    while(targetCap < count * 2u)
      targetCap <<= 1;
    assert(targetCap < size_t(DeadSlotBit));

    buckets.resize(targetCap);
    std::fill(buckets.begin(), buckets.end(), Bucket{});
    scratchCellSlot.resize(count);

    const size_t mask      = targetCap - 1u;
    uint32_t     liveCount = 0;
    bool         allFinite = true;

    for(size_t i = 0; i < count; ++i) {
      float    x = 0.f, y = 0.f, z = 0.f;
      bool     dead = false, walk = false;
      uint32_t slot = EmptyBucket;
      if(!readEntry(i, x, y, z, dead, walk, slot)) {
        scratchCellSlot[i] = EmptyBucket;
        continue;
        }
      if(!isFiniteCoord(x) || !isFiniteCoord(z)) {
        allFinite = false;
        break;
        }
      hasWalkInterval |= walk;
      if(dead)
        deadEntries.push_back(Entry{x, y, z, uint32_t(i)});

      const uint64_t k   = packKey(cell(double(x)), cell(double(z)));
      size_t         pos = size_t(hashKey(k)) & mask;
      for(;;) {
        Bucket& b = buckets[pos];
        if(b.end == 0) {
          b.key = k;
          b.end = 1;
          if(!dead)
            b.deadBegin = 1;
          break;
          }
        if(b.key == k) {
          ++b.end;
          if(!dead)
            ++b.deadBegin;
          break;
          }
        pos = (pos + 1u) & mask;
        }
      scratchCellSlot[i] = static_cast<uint32_t>(pos) | (dead ? DeadSlotBit : 0u);
      ++liveCount;
      }

    if(!allFinite || liveCount <= SmallThreshold) {
      buildLinear();
      return;
      }

    uint32_t offset = 0;
    for(auto& b : buckets) {
      if(b.end == 0)
        continue;
      const uint32_t total = b.end;
      const uint32_t alive = b.deadBegin;
      b.begin     = offset;
      b.deadBegin = offset + alive;
      b.end       = offset + alive;
      b.pad       = offset;
      offset     += total;
      }
    assert(offset == liveCount);

    entries.resize(size_t(liveCount));
    for(size_t i = 0; i < count; ++i) {
      const uint32_t slot = scratchCellSlot[i];
      if(slot == EmptyBucket)
        continue;
      const bool     dead      = (slot & DeadSlotBit) != 0u;
      const uint32_t bucketIdx = slot & ~DeadSlotBit;
      float    x = 0.f, y = 0.f, z = 0.f;
      bool     unusedDead = false, unusedWalk = false;
      uint32_t memberSlot = EmptyBucket;
      if(!readEntry(i, x, y, z, unusedDead, unusedWalk, memberSlot)) {
        assert(false);
        continue;
        }
      const Entry e{x, y, z, uint32_t(i)};
      auto& b = buckets[bucketIdx];
      const uint32_t dstIdx = dead ? b.end++ : b.pad++;
      entries[dstIdx] = e;
      if(memberSlot < slotToEntry.size())
        slotToEntry[memberSlot] = dstIdx;
      }

    useGrid = true;
    }
  };
