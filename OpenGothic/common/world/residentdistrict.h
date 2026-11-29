#pragma once

#include "society/society.h"

#include <memory>
#include <atomic>
#include <future>
#include <map>
#include <set>
#include <tuple>

class World;
class Serialize;
class Npc;

// Additional residents with their own identities, not a projection of native NPCs.
// The logical clock owns the action until the selected walker is handed to the world.
class ResidentDistrict final {
  public:
    ResidentDistrict(const World& owner, std::string source, const std::filesystem::path& config, std::string_view checkpoint={});
    ResidentDistrict(const ResidentDistrict&) = delete; // Sim refers to data.
    ~ResidentDistrict();
    void advance(Society::Time now);
    void save(Serialize& out, const World& owner);
    static std::unique_ptr<ResidentDistrict> load(Serialize& in, World& owner);
    // First encounter pilot: one selected walking resident, one-way native ownership.
    void selectWalker(uint32_t id);
    void tick(World& owner);
    Npc* body(uint32_t id) const { return id==selected ? actor : nullptr; }
    void forget(const Npc& npc) { if(actor==&npc) actor=nullptr; }

    struct Resident {
      std::string_view key, state, from, to, edgeFrom, edgeTo;
      Society::Time began, ends, depart, arrive;
      uint32_t routinePlace;
      bool waiting;
      std::array<float,3> position, feet;
      };
    Resident resident(const World& owner, uint32_t id);
    struct Interest {
      uint32_t nearest = Society::NoNpc;
      size_t residents = 0, testedGroups = 0;
      };
    Interest nearby(const World& owner, const std::array<float,3>& center, float radius);
    size_t size() const { return rows.key.size(); }
    size_t clocks() const { return data.npcs.size(); }
    double clockRate() const { return data.clockRate; }
    struct Publication {
      Society::Time at = 0;
      uint64_t elapsedNs = 0, events = 0;
      uint64_t prepareNs = 0, batchNs = 0, waitNs = 0;
      bool prepared = false, ready = false;
      };
    const Publication& lastPublication() const { return last; }

  private:
    using Journey = std::tuple<uint32_t,uint32_t,Society::Time,Society::Time,uint32_t>;
    using Cell = std::pair<int32_t,int32_t>;
    struct Group {
      std::set<uint32_t> ids;
      size_t residents = 0;
      std::set<Cell> footprint;
      };
    using Groups = std::map<Journey,Group>;
    // Each version owns its caches as well as the state and index: even a read of
    // a route can populate Paths. The maps contain pointers/iterators into this version.
    struct Timeline {
      Timeline(const Society::DistrictResidents& rows, Society::Sim sim);
      Timeline(const Timeline&)=delete;
      void advance(Society::Time now);
      void updateLocation(uint32_t id);
      void collectMassArrivals();
      const Society::DistrictResidents& rows;
      Society::Sim sim;
      Society::DecisionBatch batch;
      std::vector<Society::Choice> choices;
      Groups groups;
      std::map<Cell,std::set<const Group*>> cells;
      std::vector<Groups::iterator> membership;
      std::vector<Society::Time> massArrivals;
      uint64_t prepareNs=0, batchNs=0;
      };
    void prepare(std::unique_ptr<Timeline> spare, Society::Time now);
    void transfer(Npc* npc);
    float support(const World& owner, const Society::Paths::Sample& sample, uint32_t guild) const;
    std::string            source;
    Society::DistrictResidents rows;
    Society::World         data;
    std::unique_ptr<Timeline> front;
    std::vector<Society::Time> shifts;
    Society::Time due = 0;
    std::atomic_bool stopping = false;
    std::future<std::unique_ptr<Timeline>> prepared;
    Publication last;
    uint32_t selected = Society::NoNpc;
    uint32_t nextInClock = Society::NoNpc;
    bool transferred = false;
    Npc* actor = nullptr;
  };
