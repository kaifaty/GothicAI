#pragma once

#include <Tempest/Vec>
#include <chrono>
#include <cstdint>
#include <memory>
#include <source_location>
#include <string_view>

// Diagnostic only. Coordinates and radii at this boundary are world centimetres.
class PhysicsDemand final {
  struct State;
  struct Row;
  public:
    using Site = std::source_location;
    enum class Phase { Startup, Restore, Play };
    struct Stats {
      uint64_t queries=0, outside=0, wakes=0, elapsedNs=0, invalid=0;
      size_t cells=0, outsideCells=0;
      double reachCm=0;
      };

    PhysicsDemand();
    explicit PhysicsDemand(bool enabled);
    ~PhysicsDemand();
    bool enabled() const { return state!=nullptr; }
    void begin(Phase phase);
    void observe(const Tempest::Vec3& hero);
    Stats stats() const;

    // Measure the requested path, including the part behind a possible hit.
    // Bounds are used for box queries and the radius for swept paths.
    class Query final {
      public:
        Query(const PhysicsDemand& demand, const char* kind, const Tempest::Vec3& from,
              const Tempest::Vec3& to, float radius=0, Site site=Site::current(), bool box=false)
          :state(demand.state.get()) {
          if(state)
            start(kind,from,to,radius,site,box);
          }
        Query(const Query&)=delete;
        Query& operator=(const Query&)=delete;
        ~Query() { if(state) finish(); }
        void woke(size_t count) { if(state) wakes=count; }

      private:
        void start(const char* type, const Tempest::Vec3& a, const Tempest::Vec3& b, float r, Site src, bool box);
        void finish();
        State* state;
        Row* row;
        std::chrono::steady_clock::time_point started;
        size_t wakes;
      };

  private:
    std::unique_ptr<State> state;
  };
