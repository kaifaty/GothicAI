#pragma once

#include <rapidjson/document.h>
#include <Tempest/Vec>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "game/rpgvocabulary.h"
#include "game/scripttypes.h"
#include "modkit/entityid.h"
#include "npcsteal.h"

class Npc;
class WayPoint;
class World;
struct PhysicsNoise;
struct HeroDeed;

// NPCs that follow their routine, as seen by the AI server's planner (protocol v5):
// - npc_roster: npc's around the player, twice a second;
// - npc_event:  what they notice about the player, and threats from others: monsters near or attacking,
//               armed npc's (from the engine's own perceptions, which still run); a monster killed
//               (`monster_killed`: the danger is over);
// - npc_act:    "soft" actions put into the npc's AI queue the way scripts do it (AI_OutputSVM,
//               AI_TurnToNpc, ...): when the queue runs empty, the engine resumes the routine itself;
// - npc_idle:   such an action is done.
// Npc's under NpcController or in a conversation are reported but never acted upon.
class NpcObserver final {
  public:
    using Emit = std::function<void(std::string&&)>;
    // "attached" / "body" / "dialog" for npc's somebody else drives, empty otherwise
    using Owner = std::function<std::string_view(const Npc& npc, std::string_view symbol)>;

    NpcObserver(Emit emit, Owner owner);

    void tick(World& world);
    void perception(World& world, Npc& self, Npc& other, Npc* victim, PercType perc);
    void physicsNoise(World& world, Npc& self, const PhysicsNoise& noise);
    void act(World& world, const rapidjson::Value& msg);
    // threats, hero deeds and room entry are held from free npc's scripts for the server;
    // it answers with a verdict, or the scripts get them after HoldMs
    bool intercept(World& world, Npc& self, Npc& other, Npc* victim, PercType perc,
                   const HeroDeed* deed = nullptr, std::string_view deedId = {});
    void verdict(World& world, const rapidjson::Value& msg);
    void setHoldThreats(bool on) { holdThreats = on; }
    void setHoldDeeds(bool on) { holdDeeds = on; }
    void setHoldBandits(World* world, bool on);
    // the server is gone: every held threat goes to the scripts now
    void releaseAll(World& world);
    // `routine`: an npc's daily routine, its routine variants and current state (v6)
    void routine(World& world, const rapidjson::Value& msg);
    void clear();
    void cancelDeeds(World& world);
    // A running soft act already owns movement/queues; a body lease must not overlap it.
    bool isActing(std::string_view symbol) const;

    struct RosterProbe final {
      uint64_t dijkstraRuns      = 0;
      uint64_t dijkstraPops      = 0;
      uint64_t wayInSightCalls   = 0;
      uint64_t armedPairsChecked = 0;
      };
    void setProbe(RosterProbe* probe) noexcept { rosterProbe = probe; }

  private:
    struct Running final {
      std::string      id;
      std::string      symbol;
      modkit::EntityId npcId;
      size_t           instance = 0;
      uint64_t    start    = 0;
      ScriptFn    state;            // fight/flee: done when the npc leaves this script state
      bool        entered  = false;
      uint64_t    maxMs    = 0;
      // give (v15): the item changes hands once the walk and the turn are done
      size_t      item     = 0;
      size_t      count    = 0;
      size_t      giveTo   = size_t(-1);  // the receiver's instance
      // start_activity with `arrive` (v15): "arrived" once it does the activity within `radius` of `at`
      bool          arrival = false;
      Tempest::Vec3 at;
      float         radius  = 0;
      bool          investigate = false;
      NpcSteal::Active theft;
      bool          deed = false;
      size_t        fightTarget = size_t(-1);
      bool          nonlethal = false;
      };

    // `kind` must have static storage duration (string literal), as stored in `lastEvent`.
    struct ThrottleKey final {
      modkit::EntityId npc;
      modkit::EntityId other;
      std::string_view kind; // static string literal event kind
      bool operator==(const ThrottleKey& o) const noexcept {
        return npc==o.npc && other==o.other && kind==o.kind;
        }
      };
    struct ThrottleHash final {
      size_t operator()(const ThrottleKey& k) const noexcept {
        size_t h = std::hash<modkit::EntityId>{}(k.npc);
        h ^= std::hash<modkit::EntityId>{}(k.other) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2);
        h ^= std::hash<std::string_view>{}(k.kind) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2);
        return h;
        }
      };
    struct ThrottleEntry final {
      uint64_t at    = 0;
      uint64_t until = 0;
      };
    enum class VerdictScope : uint8_t { Pair = 0, Bandit = 1, Room = 2, Deed = 3 };
    struct VerdictKey final {
      modkit::EntityId selfId;
      modkit::EntityId otherId;
      VerdictScope     scope = VerdictScope::Pair;
      std::string      deedId; // empty unless scope == VerdictScope::Deed
      };
    struct VerdictKeyView final {
      modkit::EntityId selfId;
      modkit::EntityId otherId;
      VerdictScope     scope = VerdictScope::Pair;
      std::string_view deedId;
      };
    struct VerdictHash final {
      using is_transparent = void;
      static size_t combine(modkit::EntityId s, modkit::EntityId o, VerdictScope sc, std::string_view d) noexcept {
        size_t h = std::hash<modkit::EntityId>{}(s);
        h ^= std::hash<modkit::EntityId>{}(o) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2);
        h ^= std::hash<uint8_t>{}(uint8_t(sc)) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2);
        if(!d.empty())
          h ^= std::hash<std::string_view>{}(d) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2);
        return h;
        }
      size_t operator()(const VerdictKey& k) const noexcept { return combine(k.selfId,k.otherId,k.scope,k.deedId); }
      size_t operator()(const VerdictKeyView& k) const noexcept { return combine(k.selfId,k.otherId,k.scope,k.deedId); }
      };
    struct VerdictEqual final {
      using is_transparent = void;
      bool operator()(const VerdictKey& a, const VerdictKey& b) const noexcept {
        return a.selfId==b.selfId && a.otherId==b.otherId && a.scope==b.scope && a.deedId==b.deedId;
        }
      bool operator()(const VerdictKey& a, const VerdictKeyView& b) const noexcept {
        return a.selfId==b.selfId && a.otherId==b.otherId && a.scope==b.scope && a.deedId==b.deedId;
        }
      bool operator()(const VerdictKeyView& a, const VerdictKey& b) const noexcept {
        return a.selfId==b.selfId && a.otherId==b.otherId && a.scope==b.scope && a.deedId==b.deedId;
        }
      };

    struct NearNpc final {
      std::string symbol;
      float       dist = 0.f;
      };
    struct RosterPerson final {
      Npc*        npc = nullptr;
      std::string symbol;
      };
    struct ArmedMover final {
      Npc*          npc = nullptr;
      Tempest::Vec3 prevPos;
      std::string   symbol;
      };

    void emitRoster(World& world);
    void runSharedDijkstra(const WayPoint* from, const Tempest::Vec3& head, float limit);
    void armedApproach(World& world, Npc& self, std::string_view symbol);
    // true when the player just came close: the caller emits player_near after the roster
    bool trackProximity(World& world, Npc& npc, std::string_view symbol, float dist);
    void checkRunning(World& world, uint64_t now);
    void emitEvent(std::string_view npc, std::string_view kind, std::string_view other,
                   double distance, std::string_view detail, std::string_view otherName,
                   std::string_view victim = {});
    bool throttled(modkit::EntityId npc, std::string_view kind, modkit::EntityId other,
                   uint64_t now, uint64_t periodMs);
    bool throttled(modkit::EntityId npc, std::string_view kind, uint64_t now, uint64_t periodMs) {
      return throttled(npc,kind,{},now,periodMs);
      }
    void reply(std::string_view id, std::string_view npc, std::string_view status, std::string_view detail,
               std::string_view action = {});

    Emit                                  emit;
    Owner                                 owner;
    uint64_t                              nextRoster = 0;
    std::unordered_map<modkit::EntityId,bool>                         close; // npc -> the player is within reach
    std::unordered_map<ThrottleKey,ThrottleEntry,ThrottleHash>        lastEvent;
    std::unordered_map<modkit::EntityId,Tempest::Vec3>                previousPositions;
    std::unordered_map<modkit::EntityId,Tempest::Vec3>                positionsScratch;
    std::vector<NearNpc>                                              cameCloseScratch;
    std::vector<RosterPerson>                                         peopleScratch;
    std::vector<ArmedMover>                                           armedMoversScratch;
    std::unordered_map<const WayPoint*,float>                         dijkstraBest;
    std::vector<std::pair<float,const WayPoint*>>                     dijkstraHeap;
    RosterProbe*                                                      rosterProbe = nullptr;
    std::vector<Running>                          running;

    struct Held final {
      std::string      id;
      VerdictKey       key;     // actor pair, with separate deed/room/bandit scopes
      std::string      item;    // restore the theft's ITEM before a late script delivery
      std::string      deed;    // hero_deed id: rules may consume it without taking the body
      bool             room   = false;  // entry rules may warn or grant time to leave without taking the body
      bool             bandit = false;  // sight of a hostile bandit or its prospective party target
      modkit::EntityId selfId;
      modkit::EntityId otherId;
      modkit::EntityId victimId;
      PercType         perc   = PERC_None;
      uint64_t         at     = 0;
      };
    enum class HoldTo : uint8_t { Scripts, Server, Parley };
    struct Verdict final {
      HoldTo   to     = HoldTo::Scripts;
      uint64_t until  = 0;
      bool     bandit = false;
      };
    void releaseHeld(World& world, Held& h);

    bool                                     holdThreats = false;
    bool                                     holdDeeds = false;
    bool                                     holdBandits = false;
    uint64_t                                 nextHold    = 1;
    std::vector<Held>                        held;
    std::unordered_map<VerdictKey,Verdict,VerdictHash,VerdictEqual> verdicts;
  };
