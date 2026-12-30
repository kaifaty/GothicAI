#pragma once

#include <Tempest/Vec>

#include <cstdint>
#include <vector>

class Npc;
class WayPoint;
class World;

// The way of a companion after its leader (docs/npc-agent.md): straight at him while that brings it nearer, else by the
// waynet past the places found closed; it waits for somebody who stands in the way, and where there is no way at all it
// stays and goes on as soon as a passage is open again.
class FollowWay final {
  public:
    enum class State : uint8_t { Straight, Around, Waiting, Closed };

    void        reset() { *this = FollowWay(); }
    // Every tick; `dist` to the leader, cm. Within `near` and with no wall in between it stays where it is.
    void        update(World& world, Npc& npc, Npc& leader, float dist, float near, uint64_t now);
    State       state() const { return st; }
    const char* text() const;

  private:
    // Where it could not go on.
    struct Spot final {
      Tempest::Vec3 at;
      Tempest::Vec3 from, to; // the passage it closes: open again when nothing is in between
      float         radius = 0;
      uint64_t      until  = 0;
      bool          person = false;
      bool          seen   = false; // something solid was found there: worth looking again
      };

    bool        go(World& world, Npc& npc, const Npc& leader, uint64_t now, float longest=1e9f);
    float       findWay(World& world, const Npc& npc, const Npc& leader);
    void        straight(Npc& npc, const Npc& leader, float dist, uint64_t now);
    void        stop(Npc& npc, uint64_t now);
    void        stuck(World& world, const Npc& npc, const Npc& leader, bool still, uint64_t now);
    bool        forgetOpen(World& world, const Npc& npc, const Npc& leader, uint64_t now);
    bool        isClosed(const Tempest::Vec3& a, const Tempest::Vec3& b, bool start) const;

    State                        st = State::Straight;
    std::vector<const WayPoint*> way;
    std::vector<Spot>            spots;
    Tempest::Vec3                movedFrom, spotFrom; // a step away; a few steps away
    Tempest::Vec3                leaderAt;            // when the way was looked for
    const WayPoint*              next     = nullptr; // on the way it goes to this point now
    float                        nearest  = 0, nextNearest = 0;
    uint64_t                     movedAt  = 0, nearerAt = 0, seenAt = 0, lookAt = 0, waitUntil = 0, nextAt = 0, spotAt = 0;
  };
