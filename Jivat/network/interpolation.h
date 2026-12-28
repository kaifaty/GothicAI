#pragma once

#include "replication.h"

#include <cmath>
#include <optional>

namespace Jivat::Network {

// One timeline per remote player. Advance the epoch on teleport, body
// replacement or history loss. Neither epoch nor tick wraps in a session.
class Interpolation final {
  public:
    bool push(uint32_t epoch,uint32_t tick,const Pose& pose) {
      if(!pose.id || epoch<current)
        return false;
      if(epoch>current) {
        current = epoch;
        count = 0;
        }
      if(count!=0) {
        const auto& last = at(count-1);
        if(tick<=last.tick || pose.id!=last.pose.id)
          return false;
        }
      history[next] = {tick,pose};
      next = (next+1)%history.size();
      if(count<history.size())
        ++count;
      return true;
      }

    // Render time is in server ticks. Hold the nearest endpoint outside
    // the buffered interval instead of predicting remote movement.
    std::optional<Pose> sample(double tick) const {
      if(count==0 || !std::isfinite(tick))
        return {};
      if(tick<=at(0).tick)
        return at(0).pose;
      for(size_t i=1;i<count;++i) {
        const auto& b = at(i);
        if(tick>b.tick)
          continue;
        if(tick==b.tick)
          return b.pose;
        const auto& a = at(i-1);
        const double t = (tick-a.tick)/(b.tick-a.tick);
        const auto blend = [t](double from,double to) {
          return int32_t(std::round(std::lerp(from,to,t)));
          };
        const auto& p = a.pose;
        const auto& q = b.pose;
        const double turn = std::remainder(double(q.yaw)-p.yaw,360.);
        const auto yaw = int32_t(std::round(std::remainder(p.yaw+t*turn,360.)));
        return Pose{p.id,blend(p.x,q.x),blend(p.y,q.y),blend(p.z,q.z),yaw};
        }
      return at(count-1).pose;
      }

  private:
    struct Sample {
      uint32_t tick;
      Pose pose;
    };

    const Sample& at(size_t index) const {
      return history[(next+history.size()-count+index)%history.size()];
      }

    std::array<Sample,16> history{};
    size_t next = 0;
    size_t count = 0;
    uint32_t current = 0;
};

}
