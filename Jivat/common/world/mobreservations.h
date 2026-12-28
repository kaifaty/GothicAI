#pragma once

#include "game/gametime.h"

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Interactive;
class Npc;
class World;
struct MobReservationsContract;

// Places of world objects for routine activities (step E1, world/activityevents.h). A place is
// free, reserved (its NPC walks from the routine point to the object) or occupied (an NPC is
// attached: Interactive's own state, saved with the object). This table owns the reservations and
// the NPCs that wait for an object of a scheme. A reservation leaves only through release() and
// drop(); a freed place wakes the waiting NPCs near it. Nothing here is saved: after a load the
// occupied places are the restored attachments and there are no reservations yet.
class MobReservations final {
  public:
    explicit MobReservations(World& world);
    MobReservations(const MobReservations&)            = delete;
    MobReservations& operator=(const MobReservations&) = delete;
    MobReservations(MobReservations&&)                 = delete;
    MobReservations& operator=(MobReservations&&)      = delete;

    // `npc` may take `mob`: nobody is attached and no other NPC holds its reservation.
    bool         isFree(const Interactive& mob, const Npc& npc) const;
    Interactive* reserved(const Npc& npc) const;
    // Replaces the NPC's previous reservation; false when the place is not free for it.
    bool         reserve(Npc& npc, Interactive& mob);
    // The one way an owner gives its reservation up: the end of its activity, a reset queue, removal.
    void         release(const Npc& npc);

    // Npc::setInteraction and Npc::quitInteraction: every attach and detach of every NPC.
    void         attached(Npc& npc, Interactive& mob);
    void         detached(Npc& npc, Interactive& mob);

    void         wait(Npc& npc, std::string_view scheme);
    void         unwait(const Npc& npc);

    // Every world tick: expired reservations and reservations without a living owner.
    void         tick();
    // Counts and drops reservations without a living owner. `final` (the end of a journal) only
    // counts, and checks first that every owner is still in the world.
    void         audit(bool final);

  private:
    friend struct MobReservationsContract;

    struct Reservation {
      Npc*         owner = nullptr;
      Interactive* mob   = nullptr;
      gtime        until;
      };
    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
      size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
      };
    struct WaiterLoc final {
      const std::string* schemeKey = nullptr;
      std::vector<Npc*>* bucket    = nullptr;
      size_t             slot      = 0;
      };
    static constexpr size_t MaxRetainedEmptyWaiterBuckets = 64;

    void         eraseAt(size_t i);
    void         drop(size_t i);
    void         freed(const Interactive& mob);

    World&                                        world;
    std::vector<Reservation>                      reservations;
    std::unordered_map<const Npc*, size_t>        byOwner;
    std::unordered_map<const Interactive*, size_t> byMob;
    std::unordered_map<std::string, std::vector<Npc*>, TransparentStringHash, std::equal_to<>> waitersByScheme;
    std::unordered_map<const Npc*, WaiterLoc>     waiterByNpc;
  };
