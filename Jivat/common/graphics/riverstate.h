#pragma once

#include "graphics/watermap.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

// The rivers of a world as they run when nobody disturbs them: the steady state of the solver around the camera
// (graphics/watersolver.h), found once for the whole world on the CPU. It needs no GPU, so that a world without
// rendering has the same currents (reports/engine/2026-12-26-fluid-simulation-research/README.md).
//   - tiles of 16 m that hold a river of the WaterMap, and those around them with its banks and the lakes it joins
//   - the equations of water_solver.comp and water_foam.comp, the same step and cells
//   - the mean of the last seconds, since a stream in its bed never stands quite still
// The result does not depend on the number of threads. It is kept in the derived cache beside the water map.
class RiverState final {
  public:
    static constexpr int32_t TileSize = 64; // cells along a side
    static constexpr float   CellCm   = 25.f;
    static constexpr float   LevelCm  = 0.25f; // a unit of Cell::level
    static constexpr uint32_t Version = 2;     // raise it when the equations, WaterSolver::Tuning or the format change
    static constexpr int16_t NoMap    = INT16_MIN;

    struct Cell {
      uint16_t depth = 0;            // mm, 0 is dry
      int16_t  level = 0;            // of the water over the tile's base; on dry ground of the ground
      int16_t  speedX = 0, speedZ = 0; // mm/s through the faces towards -x and -z, as the solver keeps them
      uint16_t foam = 0;             // of 65535
      int16_t  over = NoMap;         // the level over the map's water; NoMap: the map has none here
      };
    static_assert(sizeof(Cell) == 12);

    struct Tile {
      int32_t x = 0, z = 0; // of the world, in tiles
      float   base = 0.f;   // cm
      std::array<Cell, size_t(TileSize) * size_t(TileSize)> cells;
      };

    struct Stats {
      size_t tiles = 0, solved = 0;    // kept, and taken into the calculation
      float  seconds = 0.f;            // of the water's time
      float  drift = 0.f;              // cm, p99 of the change of the mean level over the last period
      float  speedDrift = 0.f;         // share, of the median speed over the last period
      float  speed = 0.f;              // m/s, median in the rivers
      double ms = 0;
      bool   cacheHit = false;
      };

    // Without tiles for a world without a river; null when told to stop.
    static std::shared_ptr<const RiverState> solve(const WaterMap& map, uint32_t threads, const std::atomic_bool& stop);

    // null on a miss; a damaged or foreign file is a miss with one log line.
    static std::shared_ptr<const RiverState> read(const WaterMap::Cache& cache);
    void                                     save(const WaterMap::Cache& cache) const;

    // The water of a cell for those in it.
    struct Water {
      float rest = 0.f;                // cm, the map's level; below LiveWater::NoWater without water of the map
      float over = 0.f;                // cm, of the river over it
      float speedX = 0.f, speedZ = 0.f; // m/s in the middle
      };
    // false where nothing is known: there the water stands as the map has it.
    bool                     water(int32_t cellX, int32_t cellZ, Water& out) const;
    // null where nothing is known.
    const Cell*              cell(int32_t cellX, int32_t cellZ) const;
    const std::vector<Tile>& tiles() const { return all; }
    const Stats&             stats() const { return info; }

  private:
    const Tile* tile(int32_t cellX, int32_t cellZ) const;

    std::vector<Tile> all; // sorted by z, then x
    Stats             info;
  };

// The state of a world's rivers from the cache, or from a calculation in the background that takes its time. Until it is
// there the rivers run as the map has them.
class RiverStateLoad final {
  public:
    // wait: returns only with the state. Without rendering a world runs ahead of the clock, and what happens in it must
    // not depend on when a calculation beside it ends.
    RiverStateLoad(std::shared_ptr<const WaterMap> map, const WaterMap::Cache& cache, bool wait = false);
    ~RiverStateLoad(); // gives an unfinished calculation up
    // null until then. Any thread; it changes once.
    const RiverState* get() const { return ready.load(std::memory_order_acquire); }

  private:
    void calculate(const WaterMap& map, const WaterMap::Cache& cache, uint32_t threads);

    std::shared_ptr<const RiverState> state;
    std::atomic<const RiverState*>    ready = nullptr;
    std::atomic_bool                  stop  = false;
    std::thread                       thread;
  };
