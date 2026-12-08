#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

// Slots mirror the active body array, including its swap-with-last removals.
class NpcContactGrid {
  public:
    static constexpr int CellSize = 512;
    void add(float x, float z) {
      const auto k=key(cell(x),cell(z));
      buckets[k].push_back(keys.size());
      keys.push_back(k);
      }

    void move(size_t slot, float x, float z) {
      const auto k=key(cell(x),cell(z));
      if(keys[slot]==k)
        return;
      remove(slot);
      buckets[k].push_back(slot);
      keys[slot]=k;
      }

    void eraseSwap(size_t slot) {
      remove(slot);
      const size_t last=keys.size()-1;
      if(slot!=last) {
        auto& bucket=buckets.at(keys[last]);
        *std::find(bucket.begin(),bucket.end(),last)=slot;
        keys[slot]=keys[last];
        }
      keys.pop_back();
      }

    void candidates(float x, float z, float radius, std::vector<size_t>& out) const {
      candidatesBox(x-radius,x+radius,z-radius,z+radius,out);
      }

    void candidatesBox(float loX, float hiX, float loZ, float hiZ, std::vector<size_t>& out) const {
      out.clear();
      // Include the boundary even when the pair distance rounds down at the radius.
      const int x0=cell(loX-1.f), x1=cell(hiX+1.f), z0=cell(loZ-1.f), z1=cell(hiZ+1.f);
      for(int iz=z0;iz<=z1;++iz)
        for(int ix=x0;ix<=x1;++ix)
          if(auto it=buckets.find(key(ix,iz));it!=buckets.end())
            out.insert(out.end(),it->second.begin(),it->second.end());
      // Normal accumulation and the last contacting NPC depend on native slot order.
      std::sort(out.begin(),out.end());
      }

  private:
    static int cell(float cm) { return int(std::floor(cm/CellSize)); }
    static uint64_t key(int x, int z) { return (uint64_t(uint32_t(x))<<32) | uint32_t(z); }

    void remove(size_t slot) {
      const auto it=buckets.find(keys[slot]);
      auto& bucket=it->second;
      *std::find(bucket.begin(),bucket.end(),slot)=bucket.back();
      bucket.pop_back();
      if(bucket.empty())
        buckets.erase(it);
      }

    std::unordered_map<uint64_t,std::vector<size_t>> buckets;
    std::vector<uint64_t> keys;
  };
