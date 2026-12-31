#pragma once

#include <Tempest/Vec>
#include "worlddata.h"
#include <cstddef>
#include <vector>

namespace PortalRooms {

// BSP leaves can extend from an indoor floor to the sky outside a tower or
// ship. Room surfaces (is_sector) and portal caps bound the actual room volume;
// ordinary landscape polygons such as a ship's yard are not room ceilings.
class Volumes final {
  public:
    void reset(asset::BspTreeType mode,const std::vector<WorldData::Room>& volumes) {
      index.reset(mode,volumes);
      }

    bool isIndoor(const Tempest::Vec3& point) const {
      return index.isIndoor(asset::Vec3{point.x,point.y,point.z});
      }

    size_t roomCount() const noexcept { return index.roomCount(); }
    size_t triangleCount() const noexcept { return index.triangleCount(); }
    size_t memoryBytes() const noexcept { return index.memoryBytes(); }

  private:
    WorldData::RoomVolumes index;
  };
}
