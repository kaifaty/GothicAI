#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// On-demand per-bucket particle trail ring pool for PfxBucket (allocated only when decl.hasTrails()).
// Keeps PfxBucket::ParState <= 32 B across all buckets, reuses ring buffers across particle deaths/births
// with 0 steady-state heap allocations and O(1) head expiration, and tracks active trail slots (>= 2 points)
// so buildSsboTrails() visits only live trails in exact ascending particle-index order.
// Pure CPU, verified by gothic-pfx-perf-contract.

struct PfxTrailPoint final {
  Tempest::Vec3 pos;
  uint64_t      time = 0;
  };

class PfxTrailPool final {
  public:
    static constexpr uint32_t kInvalid = uint32_t(-1);

    struct RingView final {
      const PfxTrailPoint* data = nullptr;
      uint32_t             head = 0;
      uint32_t             len  = 0;
      uint32_t             mask = 0;

      size_t               size() const noexcept { return len; }
      const PfxTrailPoint& operator[](size_t i) const noexcept {
        return data[(head + uint32_t(i)) & mask];
        }
      };

    void resize(size_t particleCount) {
      if(particleCount < slotByParticle.size()) {
        for(size_t i = particleCount; i < slotByParticle.size(); ++i)
          clear(i);
        slotByParticle.resize(particleCount);
        } else if(particleCount > slotByParticle.size()) {
        slotByParticle.resize(particleCount, kInvalid);
        }
      }

    void clear(size_t particleIdx) noexcept {
      if(particleIdx >= slotByParticle.size())
        return;
      const uint32_t ringIdx = slotByParticle[particleIdx];
      if(ringIdx == kInvalid)
        return;
      auto& ring = pool[ringIdx];
      removeActive(ring);
      slotByParticle[particleIdx] = kInvalid;
      releaseRing(ringIdx);
      }

    // O(1) swap-tail compaction hook: releases any trail at `dst` and moves `src`'s trail ring handle to `dst`
    // without allocating or copying ring buffers. Safe for `dst == src`, inactive/1-point slots, and `src` at
    // `activeSlots.back()`.
    void moveSlot(size_t dst, size_t src) noexcept {
      if(dst == src) {
        clear(dst);
        return;
        }
      // Must clear `dst` BEFORE reading `src`'s `activePos`, because `removeActive(dst)` may swap `src`
      // from `activeSlots.back()` into `dst`'s former active slot and update `pool[srcRing].activePos`.
      clear(dst);
      if(src >= slotByParticle.size())
        return;
      if(dst >= slotByParticle.size()) {
        clear(src);
        return;
        }
      const uint32_t ringIdx = slotByParticle[src];
      if(ringIdx == kInvalid)
        return;
      slotByParticle[dst] = ringIdx;
      slotByParticle[src] = kInvalid;
      auto& ring = pool[ringIdx];
      if(ring.activePos != kInvalid) {
        activeSlots[ring.activePos] = uint32_t(dst);
        if(activeSlots.size() > 1u)
          activeSorted = false;
        }
      }

    void tick(size_t particleIdx, const Tempest::Vec3& pos, uint64_t dt, uint64_t maxTrlTime) {
      if(particleIdx >= slotByParticle.size())
        slotByParticle.resize(particleIdx + 1u, kInvalid);

      uint32_t ringIdx = slotByParticle[particleIdx];
      if(ringIdx == kInvalid) {
        if(maxTrlTime == 0)
          return;
        ringIdx = acquireRing();
        slotByParticle[particleIdx] = ringIdx;
        }

      auto& ring = pool[ringIdx];
      if(ring.count > 0) {
        const uint32_t m = ring.mask();
        for(uint32_t i = 0; i < ring.count; ++i)
          ring.buf[(ring.head + i) & m].time += dt;
        }

      const PfxTrailPoint tx{pos, 0};
      if(ring.count == 0) {
        ring.pushBack(tx);
        }
      else if(ring.back().pos != tx.pos) {
        ring.pushBack(tx);
        }
      else {
        ring.back().time = 0;
        }

      if(ring.count > 0) {
        const uint32_t m = ring.mask();
        while(ring.count > 0 && ring.buf[ring.head].time >= maxTrlTime) {
          ring.head = (ring.head + 1u) & m;
          --ring.count;
          }
        if(ring.count == 0)
          ring.head = 0;
        }

      if(ring.count >= 2u) {
        addActive(uint32_t(particleIdx), ring);
        } else {
        removeActive(ring);
        if(ring.count == 0) {
          slotByParticle[particleIdx] = kInvalid;
          releaseRing(ringIdx);
          }
        }
      }

    // Visits active trails (>= 2 points) in ascending particle-index order; `fn` must not mutate this pool.
    template<class F>
    void forEachActive(F&& fn) {
      if(activeSlots.empty())
        return;
      if(!activeSorted) {
        std::sort(activeSlots.begin(), activeSlots.end());
        for(uint32_t i = 0; i < uint32_t(activeSlots.size()); ++i) {
          const uint32_t ringIdx = slotByParticle[activeSlots[i]];
          if(ringIdx != kInvalid)
            pool[ringIdx].activePos = i;
          }
        activeSorted = true;
        }
      for(const uint32_t particleIdx : activeSlots) {
        const uint32_t ringIdx = slotByParticle[particleIdx];
        if(ringIdx == kInvalid)
          continue;
        const auto& ring = pool[ringIdx];
        if(ring.count < 2u)
          continue;
        fn(size_t(particleIdx), RingView{ring.buf.data(), ring.head, ring.count, ring.mask()});
        }
      }

    RingView view(size_t particleIdx) const noexcept {
      if(particleIdx >= slotByParticle.size())
        return {};
      const uint32_t ringIdx = slotByParticle[particleIdx];
      if(ringIdx == kInvalid)
        return {};
      const auto& ring = pool[ringIdx];
      if(ring.count == 0)
        return {};
      return RingView{ring.buf.data(), ring.head, ring.count, ring.mask()};
      }

    size_t activeCount() const noexcept { return activeSlots.size(); }
    size_t poolSize() const noexcept { return pool.size(); }
    size_t slotCount() const noexcept { return slotByParticle.size(); }

  private:
    struct Ring final {
      std::vector<PfxTrailPoint> buf;
      uint32_t                   head      = 0;
      uint32_t                   count     = 0;
      uint32_t                   activePos = kInvalid;
      uint32_t                   nextFree  = kInvalid;

      uint32_t mask() const noexcept { return uint32_t(buf.size()) - 1u; }
      PfxTrailPoint& back() noexcept { return buf[(head + count - 1u) & mask()]; }

      void pushBack(const PfxTrailPoint& pt) {
        if(count == buf.size()) {
          const size_t newCap = buf.empty() ? 8u : buf.size() * 2u;
          std::vector<PfxTrailPoint> grown(newCap);
          if(count > 0) {
            const uint32_t m = mask();
            for(uint32_t i = 0; i < count; ++i)
              grown[i] = buf[(head + i) & m];
            }
          buf.swap(grown);
          head = 0;
          }
        buf[(head + count) & mask()] = pt;
        ++count;
        }
      };

    uint32_t acquireRing() {
      if(freeHead != kInvalid) {
        const uint32_t idx = freeHead;
        freeHead = pool[idx].nextFree;
        pool[idx].nextFree = kInvalid;
        return idx;
        }
      const uint32_t idx = uint32_t(pool.size());
      pool.emplace_back();
      return idx;
      }

    void releaseRing(uint32_t ringIdx) noexcept {
      auto& ring    = pool[ringIdx];
      ring.head     = 0;
      ring.count    = 0;
      ring.nextFree = freeHead;
      freeHead      = ringIdx;
      }

    void addActive(uint32_t particleIdx, Ring& ring) {
      if(ring.activePos != kInvalid)
        return;
      if(!activeSlots.empty() && activeSlots.back() > particleIdx)
        activeSorted = false;
      ring.activePos = uint32_t(activeSlots.size());
      activeSlots.push_back(particleIdx);
      }

    void removeActive(Ring& ring) noexcept {
      const uint32_t pos = ring.activePos;
      if(pos == kInvalid)
        return;
      const uint32_t lastPos = uint32_t(activeSlots.size() - 1u);
      if(pos != lastPos) {
        const uint32_t movedParticle = activeSlots[lastPos];
        activeSlots[pos] = movedParticle;
        const uint32_t movedRing = slotByParticle[movedParticle];
        if(movedRing != kInvalid)
          pool[movedRing].activePos = pos;
        activeSorted = false;
        }
      activeSlots.pop_back();
      ring.activePos = kInvalid;
      if(activeSlots.empty())
        activeSorted = true;
      }

    std::vector<uint32_t> slotByParticle;
    std::vector<Ring>     pool;
    std::vector<uint32_t> activeSlots;
    uint32_t              freeHead     = kInvalid;
    bool                  activeSorted = true;
  };
