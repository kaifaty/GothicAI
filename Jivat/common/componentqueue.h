#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

namespace WorldEntities {

enum class Kind : uint8_t;

// Platform owners already have immutable prototypes. Share admission, order
// and publication time with catalogue reads without importing the RPG session.
class ComponentQueue {
  public:
    using Clock=std::chrono::steady_clock;
    using Time=Clock::time_point;
    using Ticket=uint64_t;
    enum class Reason { Support, Collision, NearView, View, Listener, Animation, Prefetch };
    // Return false to resume at the next frame boundary. Zero means retry admission.
    using Work=std::function<bool(Time)>;
    virtual Ticket schedule(Kind kind,Reason reason,int priority,Work work)=0;
    virtual void cancel(Ticket ticket)=0;
    // The terrain transaction is mandatory and must finish before the next query.
    virtual void commitCollision(std::function<void()> commit)=0;

  protected:
    ~ComponentQueue()=default;
  };

}
