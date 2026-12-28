#pragma once

#include "modkit/entityid.h"
#include "playercommand.h"

#include <array>
#include <cstdint>

namespace Jivat::Network {

// One stream per owner. Epochs and input numbers do not wrap within a session.
class Prediction final {
  public:
    // Start from an authoritative state after join, teleport, body change or a gap.
    template<class Body>
    bool reset(uint32_t epoch,modkit::EntityId id,uint32_t tick,uint32_t ack,Body& body,const typename Body::State& state) {
      if(!id || (owner && epoch<=current))
        return false;
      current = epoch;
      owner = id;
      latest = tick;
      confirmed = sent = ack;
      body.restore(state);
      return true;
      }

    // Stop predicting when full. Never evict an unconfirmed step.
    bool record(uint32_t sequence,const PlayerCommand& command,uint64_t dt) {
      if(!owner || sequence==0 || sequence!=sent+1 || sent-confirmed==history.size() || dt==0)
        return false;
      history[sequence%history.size()] = {command,dt};
      sent = sequence;
      return true;
      }

    // The host may keep moving on the same input while newer commands are in flight.
    // Only replay the movement controller. Input handlers and presentation
    // events belong to the live step and must not run again.
    template<class Body>
    bool reconcile(uint32_t epoch,modkit::EntityId id,uint32_t tick,uint32_t ack,Body& body,const typename Body::State& state) {
      if(!owner || epoch!=current || id!=owner || tick<=latest || ack<confirmed || ack>sent)
        return false;
      latest = tick;
      confirmed = ack;
      body.restore(state);
      for(auto i=confirmed;i<sent;) {
        const auto& step = history[++i%history.size()];
        body.tick(step.command,step.dt);
        }
      return true;
      }

  private:
    struct Step {
      PlayerCommand command;
      uint64_t dt;
    };
    std::array<Step,64> history{};
    modkit::EntityId owner{};
    uint32_t current = 0;
    uint32_t latest = 0;
    uint32_t confirmed = 0;
    uint32_t sent = 0;
};

}
