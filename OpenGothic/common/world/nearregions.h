#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// The regions of a resident district that may have somebody in the area around the hero, in the order of their
// numbers. While the hero stays in the area, only the regions whose occupancy has moved are asked again, so a tick
// out in the wild does not go through all of them. Main thread only; checked by gothic-interest-cells-contract.
class NearRegions final {
  public:
    struct Area final {
      int32_t loX = 0, hiX = 0, loZ = 0, hiZ = 0;
      bool operator == (const Area&) const = default;
      };

    void reset(size_t count) {
      valid = false;
      near_.clear();
      moved.clear();
      moved.reserve(count);
      isMoved.assign(count,0u);
      }

    // the occupancy of one region has changed
    void noteMoved(uint32_t region) {
      if(isMoved[region]!=0)
        return;
      isMoved[region] = 1;
      moved.push_back(region);
      }

    // the occupancy of any region may have changed
    void noteAllMoved() { valid = false; }

    // overlaps(region): whether it may have somebody in the area
    template<class F>
    const std::vector<uint32_t>& update(const Area& at, F&& overlaps) {
      if(!valid || !(area==at)) {
        near_.clear();
        for(uint32_t r=0; r<uint32_t(isMoved.size()); ++r)
          if(overlaps(r))
            near_.push_back(r);
        area  = at;
        valid = true;
        } else {
        for(const uint32_t r:moved) {
          const auto it  = std::lower_bound(near_.begin(),near_.end(),r);
          const bool was = it!=near_.end() && *it==r;
          const bool is  = overlaps(r);
          if(is && !was)
            near_.insert(it,r);
          else if(was && !is)
            near_.erase(it);
          }
        }
      for(const uint32_t r:moved)
        isMoved[r] = 0;
      moved.clear();
      return near_;
      }

  private:
    std::vector<uint32_t> near_, moved;
    std::vector<uint8_t>  isMoved;
    Area                  area;
    bool                  valid = false;
  };
