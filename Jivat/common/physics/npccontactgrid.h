#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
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

    bool sameCell(size_t slot, float x, float z) const noexcept {
      return nodes[slot].key==key(cell(x),cell(z));
      }

    static bool tryCellBounds(double loX, double hiX, double loZ, double hiZ,
                              int& x0, int& x1, int& z0, int& z1) noexcept {
      const double cs  = static_cast<double>(CellSize);
      const double dx0 = std::floor(loX/cs);
      const double dx1 = std::floor(hiX/cs);
      const double dz0 = std::floor(loZ/cs);
      const double dz1 = std::floor(hiZ/cs);
      const auto inRange = [](double v) noexcept {
        return std::isfinite(v) && v>=-2147483647.0 && v<=2147483646.0;
        };
      if(!inRange(dx0) || !inRange(dx1) || !inRange(dz0) || !inRange(dz1))
        return false;
      x0 = static_cast<int>(dx0);
      x1 = static_cast<int>(dx1);
      z0 = static_cast<int>(dz0);
      z1 = static_cast<int>(dz1);
      return true;
      }

    void candidatesBox(float loX, float hiX, float loZ, float hiZ, std::vector<size_t>& out) const {
      out.clear();
      if(occupied==0 || !std::isfinite(loX) || !std::isfinite(hiX) || !std::isfinite(loZ) || !std::isfinite(hiZ))
        return;
      // Include the boundary even when the pair distance rounds down at the radius.
      int x0 = 0, x1 = 0, z0 = 0, z1 = 0;
      if(!tryCellBounds(static_cast<double>(loX)-1.0,static_cast<double>(hiX)+1.0,
                        static_cast<double>(loZ)-1.0,static_cast<double>(hiZ)+1.0,x0,x1,z0,z1)) {
        emitAllSlots(out);
        return;
        }
      collectBoxCells(x0,x1,z0,z1,out);
      }

    static size_t estimateSegmentCells(float sx, float sz, float ex, float ez, float pad) noexcept {
      if(!std::isfinite(sx) || !std::isfinite(sz) || !std::isfinite(ex) || !std::isfinite(ez) ||
         !std::isfinite(pad) || pad<0.f)
        return 0;
      const double dp = static_cast<double>(pad)+2.5;
      int x0 = 0, x1 = 0, z0 = 0, z1 = 0;
      if(!tryCellBounds(std::min(static_cast<double>(sx),static_cast<double>(ex))-dp,
                        std::max(static_cast<double>(sx),static_cast<double>(ex))+dp,
                        std::min(static_cast<double>(sz),static_cast<double>(ez))-dp,
                        std::max(static_cast<double>(sz),static_cast<double>(ez))+dp,
                        x0,x1,z0,z1))
        return std::numeric_limits<size_t>::max();
      const int64_t nx = static_cast<int64_t>(x1)-static_cast<int64_t>(x0)+1;
      const int64_t nz = static_cast<int64_t>(z1)-static_cast<int64_t>(z0)+1;
      if(nx<=0 || nz<=0)
        return 0;
      const double dnx = static_cast<double>(nx);
      const double dnz = static_cast<double>(nz);
      const double dx  = static_cast<double>(ex)-static_cast<double>(sx);
      const double dz  = static_cast<double>(ez)-static_cast<double>(sz);
      const double maxSizeD = static_cast<double>(std::numeric_limits<size_t>::max());
      if((nx<=32 && nz<=32 && nx*nz<=32) ||
         ((nx<=4 || nz<=4) && dnx*dnz<=static_cast<double>(std::numeric_limits<size_t>::max()/2u)) ||
         std::abs(dz)<1.0) {
        const double prod = dnx*dnz;
        if(prod>=maxSizeD)
          return std::numeric_limits<size_t>::max();
        return static_cast<size_t>(std::ceil(prod));
        }
      const double cs = static_cast<double>(CellSize);
      const double rowEstD = std::min(
          dnx,
          std::ceil((cs+2.0*dp)*std::abs(dx)/(std::abs(dz)*cs)+(2.0*dp)/cs)+2.0);
      if(dnz*rowEstD>=maxSizeD)
        return std::numeric_limits<size_t>::max();
      return static_cast<size_t>(nz)*static_cast<size_t>(rowEstD);
      }

    void candidatesSegment(float sx, float sz, float ex, float ez, float pad, std::vector<size_t>& out) const {
      out.clear();
      if(occupied==0 || !std::isfinite(sx) || !std::isfinite(sz) || !std::isfinite(ex) || !std::isfinite(ez) ||
         !std::isfinite(pad) || pad<0.f)
        return;
      const double dp = static_cast<double>(pad)+2.5;
      int x0 = 0, x1 = 0, z0 = 0, z1 = 0;
      if(!tryCellBounds(std::min(static_cast<double>(sx),static_cast<double>(ex))-dp,
                        std::max(static_cast<double>(sx),static_cast<double>(ex))+dp,
                        std::min(static_cast<double>(sz),static_cast<double>(ez))-dp,
                        std::max(static_cast<double>(sz),static_cast<double>(ez))+dp,
                        x0,x1,z0,z1)) {
        emitAllSlots(out);
        return;
        }
      const int64_t nx = static_cast<int64_t>(x1)-static_cast<int64_t>(x0)+1;
      const int64_t nz = static_cast<int64_t>(z1)-static_cast<int64_t>(z0)+1;
      if(nx<=0 || nz<=0)
        return;
      const double dx = static_cast<double>(ex)-static_cast<double>(sx);
      const double dz = static_cast<double>(ez)-static_cast<double>(sz);
      if((nx<=32 && nz<=32 && nx*nz<=32) || nx<=4 || nz<=4 || std::abs(dz)<1.0) {
        collectBoxCells(x0,x1,z0,z1,out);
        return;
        }
      const size_t mask = table.size()-1;
      const double cs   = static_cast<double>(CellSize);
      for(int iz=z0;iz<=z1;++iz) {
        const double rowZ0 = static_cast<double>(iz)*cs-dp;
        const double rowZ1 = static_cast<double>(iz+1)*cs+dp;
        const double tA    = (rowZ0-static_cast<double>(sz))/dz;
        const double tB    = (rowZ1-static_cast<double>(sz))/dz;
        const double tLo   = std::max(0.0,std::min(tA,tB));
        const double tHi   = std::min(1.0,std::max(tA,tB));
        if(tLo>tHi)
          continue;
        const double xA    = static_cast<double>(sx)+tLo*dx;
        const double xB    = static_cast<double>(sx)+tHi*dx;
        const int    rowX0 = std::max(x0,cellDouble(std::min(xA,xB)-dp));
        const int    rowX1 = std::min(x1,cellDouble(std::max(xA,xB)+dp));
        for(int ix=rowX0;ix<=rowX1;++ix) {
          const uint64_t k = key(ix,iz);
          size_t idx = static_cast<size_t>(hashKey(k)) & mask;
          while(table[idx].head!=Invalid) {
            if(table[idx].key==k) {
              for(uint32_t s=table[idx].head;s!=Invalid;s=nodes[s].next)
                out.push_back(static_cast<size_t>(s));
              break;
              }
            idx = (idx+1) & mask;
            }
          }
        }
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

    static int cell(float cm) noexcept { return static_cast<int>(std::floor(cm/static_cast<float>(CellSize))); }
    static int cellDouble(double cm) noexcept { return static_cast<int>(std::floor(cm/static_cast<double>(CellSize))); }
    static uint64_t key(int x, int z) noexcept { return (uint64_t(uint32_t(x))<<32) | uint32_t(z); }

    void emitAllSlots(std::vector<size_t>& out) const {
      out.reserve(nodes.size());
      for(size_t s=0;s<nodes.size();++s)
        out.push_back(s);
      }

    void collectBoxCells(int x0, int x1, int z0, int z1, std::vector<size_t>& out) const {
      if(x0>x1 || z0>z1)
        return;
      const size_t mask = table.size()-1;
      for(int iz=z0;iz<=z1;++iz) {
        for(int ix=x0;ix<=x1;++ix) {
          const uint64_t k = key(ix,iz);
          size_t idx = static_cast<size_t>(hashKey(k)) & mask;
          while(table[idx].head!=Invalid) {
            if(table[idx].key==k) {
              for(uint32_t s=table[idx].head;s!=Invalid;s=nodes[s].next)
                out.push_back(static_cast<size_t>(s));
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
