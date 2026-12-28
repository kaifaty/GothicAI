#pragma once

#include "modkit/entityid.h"
#include "session.h"

#include <array>
#include <span>

namespace Jivat::Network {

// Public transform only. No inventory, account or connection data crosses this boundary.
struct Pose {
  modkit::EntityId id;
  int32_t x,y,z,yaw;
  bool operator==(const Pose&) const = default;
};

namespace detail {
struct Frame {
  uint32_t sequence = 0;
  std::array<Pose,24> rows{};
  size_t count = 0;
  std::span<const Pose> poses() const { return {rows.data(),count}; }
};

using History = std::array<Frame,16>;
}

// Keep a separate publisher and replica per connection. Never reuse IDs within a world.
class Publisher final {
  public:
    Packet snapshot(std::span<const Pose> world,const Pose& viewer,uint32_t radius);
    void acknowledge(uint32_t sequence);

  private:
    detail::History history{};
    uint32_t sent = 0;
    uint32_t confirmed = 0;
};

class Replica final {
  public:
    bool apply(const Packet& packet);
    uint32_t acknowledgement() const { return needFull ? 0 : latest; }
    std::span<const Pose> poses() const;
    // Forget the baseline while keeping the sequence fence on this connection.
    void reset();

  private:
    detail::History history{};
    uint32_t latest = 0;
    bool needFull = true;
};

}
