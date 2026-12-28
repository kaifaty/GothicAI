#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

struct NpcContactGridContractAccess;

// Flat open-addressed spatial hash + dense intrusive doubly-linked slot lists.
// Slots mirror the active body array, including its swap-with-last removals.
class NpcContactGrid {
  public:
    static constexpr int      CellSize = 512;
    static constexpr uint32_t Invalid  = UINT32_MAX;

    struct CellBucket final {
      uint64_t key  = 0;
      uint32_t head = Invalid;
      uint32_t pad  = 0;
      };
    static_assert(sizeof(CellBucket) == 16, "CellBucket must stay 16 bytes");

    struct SlotNode final {
      uint64_t key  = 0;
      uint32_t prev = Invalid;
      uint32_t next = Invalid;
      };
    static_assert(sizeof(SlotNode) == 16, "SlotNode must stay 16 bytes");

    void add(float x, float z) {
      const uint64_t k = key(cell(x),cell(z));
      const uint32_t s = static_cast<uint32_t>(nodes.size());
      nodes.push_back(SlotNode{k,Invalid,Invalid});
      linkSlot(s,k);
      }

    void move(size_t slot, float x, float z) {
      const uint64_t k = key(cell(x),cell(z));
      const uint32_t s = static_cast<uint32_t>(slot);
      if(nodes[s].key==k)
        return;
      unlinkSlot(s);
      linkSlot(s,k);
      }

    void eraseSwap(size_t slot) {
      const uint32_t s    = static_cast<uint32_t>(slot);
      const uint32_t last = static_cast<uint32_t>(nodes.size()-1);
      unlinkSlot(s);
      if(s!=last) {
        const SlotNode moved = nodes[last];
        nodes[s] = moved;
        if(moved.next!=Invalid)
          nodes[moved.next].prev = s;
        if(moved.prev!=Invalid) {
          nodes[moved.prev].next = s;
          } else {
          const size_t bIdx = findBucket(moved.key);
          if(bIdx!=size_t(-1))
            table[bIdx].head = s;
          }
        }
      nodes.pop_back();
      }

    void candidates(float x, float z, float radius, std::vector<size_t>& out) const {
      candidatesBox(x-radius,x+radius,z-radius,z+radius,out);
      }

    void candidatesBox(float loX, float hiX, float loZ, float hiZ, std::vector<size_t>& out) const {
      out.clear();
      if(occupied==0)
        return;
      // Include the boundary even when the pair distance rounds down at the radius.
      const int x0=cell(loX-1.f), x1=cell(hiX+1.f), z0=cell(loZ-1.f), z1=cell(hiZ+1.f);
      const size_t mask = table.size()-1;
      for(int iz=z0;iz<=z1;++iz) {
        for(int ix=x0;ix<=x1;++ix) {
          const uint64_t k = key(ix,iz);
          size_t idx = static_cast<size_t>(hashKey(k)) & mask;
          while(table[idx].head!=Invalid) {
            if(table[idx].key==k) {
              for(uint32_t s=table[idx].head;s!=Invalid;s=nodes[s].next)
                out.push_back(size_t(s));
              break;
              }
            idx = (idx+1) & mask;
            }
          }
        }
      // Normal accumulation and the last contacting NPC depend on native slot order.
      if(out.size()>1)
        std::sort(out.begin(),out.end());
      }

    size_t size() const noexcept { return nodes.size(); }
    size_t occupiedCells() const noexcept { return occupied; }
    size_t tableCapacity() const noexcept { return table.size(); }
    size_t memoryBytes() const noexcept {
      return table.capacity()*sizeof(CellBucket) + nodes.capacity()*sizeof(SlotNode);
      }

  private:
    friend struct NpcContactGridContractAccess;

    static constexpr size_t MinTableCapacity = 64;

    static int cell(float cm) { return int(std::floor(cm/CellSize)); }
    static uint64_t key(int x, int z) noexcept { return (uint64_t(uint32_t(x))<<32) | uint32_t(z); }

    static uint64_t hashKey(uint64_t k) noexcept {
      // SplitMix64 finalizer eliminates row/column clustering from (ix << 32) | iz.
      k ^= k >> 30;
      k *= 0xbf58476d1ce4e5b9ull;
      k ^= k >> 27;
      k *= 0x94d049bb133111ebull;
      k ^= k >> 31;
      return k;
      }

    size_t findBucket(uint64_t k) const noexcept {
      if(table.empty())
        return size_t(-1);
      const size_t mask = table.size()-1;
      size_t idx = static_cast<size_t>(hashKey(k)) & mask;
      while(table[idx].head!=Invalid) {
        if(table[idx].key==k)
          return idx;
        idx = (idx+1) & mask;
        }
      return size_t(-1);
      }

    void rehash(size_t newCap) {
      std::vector<CellBucket> next(newCap);
      const size_t mask = newCap-1;
      for(const auto& b:table) {
        if(b.head==Invalid)
          continue;
        size_t idx = static_cast<size_t>(hashKey(b.key)) & mask;
        while(next[idx].head!=Invalid)
          idx = (idx+1) & mask;
        next[idx] = b;
        }
      table.swap(next);
      }

    void linkSlot(uint32_t s, uint64_t k) {
      if(table.empty())
        rehash(MinTableCapacity);
      size_t mask = table.size()-1;
      size_t idx  = static_cast<size_t>(hashKey(k)) & mask;
      while(table[idx].head!=Invalid) {
        if(table[idx].key==k) {
          const uint32_t oldHead = table[idx].head;
          nodes[s] = SlotNode{k,Invalid,oldHead};
          nodes[oldHead].prev = s;
          table[idx].head = s;
          return;
          }
        idx = (idx+1) & mask;
        }
      if((occupied+1)*2>table.size()) {
        rehash(table.size()*2);
        mask = table.size()-1;
        idx  = static_cast<size_t>(hashKey(k)) & mask;
        while(table[idx].head!=Invalid)
          idx = (idx+1) & mask;
        }
      table[idx].key  = k;
      table[idx].head = s;
      nodes[s]        = SlotNode{k,Invalid,Invalid};
      ++occupied;
      }

    void eraseBucketAt(size_t hole) noexcept {
      const size_t mask = table.size()-1;
      --occupied;
      size_t cur = (hole+1) & mask;
      while(table[cur].head!=Invalid) {
        const size_t natural = static_cast<size_t>(hashKey(table[cur].key)) & mask;
        if(((hole-natural) & mask) < ((cur-natural) & mask)) {
          table[hole] = table[cur];
          hole = cur;
          }
        cur = (cur+1) & mask;
        }
      table[hole].head = Invalid;
      table[hole].key  = 0;
      }

    void unlinkSlot(uint32_t s) noexcept {
      const uint32_t p = nodes[s].prev;
      const uint32_t n = nodes[s].next;
      if(n!=Invalid)
        nodes[n].prev = p;
      if(p!=Invalid) {
        nodes[p].next = n;
        } else {
        const size_t bIdx = findBucket(nodes[s].key);
        if(bIdx!=size_t(-1)) {
          if(n!=Invalid)
            table[bIdx].head = n;
          else
            eraseBucketAt(bIdx);
          }
        }
      nodes[s].prev = Invalid;
      nodes[s].next = Invalid;
      }

    std::vector<CellBucket> table;
    std::vector<SlotNode>   nodes;
    size_t                  occupied = 0;
  };
