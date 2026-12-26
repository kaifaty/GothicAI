#pragma once

#include "graphics/riverflow.h"
#include "graphics/watershore.h"

#include <Tempest/Vec>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace asset {
struct WorldMesh;
}

struct ChunkTable;
class  WaterVelocityField;

// The water of a whole world: one immutable record of height and flow for rendering, physics and headless runs
// (reports/engine/2026-12-26-fluid-simulation-research/README.md, stage 1).
//   - exact water triangles with a grid index: swimming, buoyancy and plants ask them for the height
//   - 1 m tiles of level and distance to water: WaterShore copies its window from them
//   - 0.75 m tiles of flow, rapids, open water and level: RiverSystem copies its window from them
// It is built once from the landscape after WorldCloth::extract and kept in the derived cache beside the collision
// (<cache root>/derived/<base>/<WORLD>.water), so nothing depends on which chunks are loaded.
class WaterMap final {
  public:
    // Bump when the classification, the rasterisers or the file layout change.
    static constexpr uint32_t Version  = 1;
    static constexpr int      TileSize = 64; // cells per side, for both grids

    // What a triangle takes part in. One classification for every consumer.
    enum Use : uint32_t {
      Swim  = 1u << 0, // C_Water of the static collision: the WATER group without disable_collision
      Shore = 1u << 1, // the WATER group without near-vertical sheets
      Below = 1u << 2, // seen by an upward ray; the river's single-sided faces are not
      };

    struct Cache {
      std::filesystem::path root; // empty: no cache
      std::string           base, world, content;
      };

    struct Stats {
      bool   cacheHit = false;
      size_t triangles = 0, shoreTiles = 0, shoreBlocks = 0, flowTiles = 0, flowBlocks = 0, bytes = 0;
      };

    struct Current {
      float vx = 0.f, vz = 0.f; // m/s
      float rapids    = 0.f;    // [0..1]
      float openWater = 0.f;    // [0..1], 0 on land and boulders
      };

    // Gathers one landscape cell. Obstacles are the solid triangles near this cell's own water.
    class Cell final {
      public:
        // triangles selects polygons of mesh; without it all are taken.
        void add(const asset::WorldMesh& mesh, const std::span<const uint32_t>* triangles = nullptr);
        const std::vector<RiverFlow::Tri>&         flowTriangles() const { return flow; }
        const std::vector<RiverFlow::ObstacleTri>& flowObstacles() const { return obstacles; }

      private:
        friend class WaterMap;
        std::vector<WaterShore::Tri>        surface;
        std::vector<uint32_t>               uses;
        std::vector<RiverFlow::Tri>         flow;
        std::vector<RiverFlow::ObstacleTri> obstacles;
      };

    // The world load: the derived cache, else every cell of the loaded table. Call before the table's triangle
    // lists are released. Throws when a cell cannot be read.
    static std::shared_ptr<const WaterMap> load(std::string_view world, const ChunkTable& chunks,
                                                const asset::WorldMesh& landscape, const WaterVelocityField* currents);
    static std::shared_ptr<const WaterMap> build(std::span<const Cell> cells, const WaterVelocityField* currents);

    // null on a miss; a damaged or foreign file is a miss with one log line.
    static std::shared_ptr<const WaterMap> read(const Cache& cache);
    void                                   save(const Cache& cache) const;

    // The lowest swimmable surface over (x,z) between the two heights. backfaces also takes the faces an upward ray
    // passes through.
    std::optional<float> above(float x, float z, float minY, float maxY, bool backfaces) const;
    // False when no swimmable surface near (x,z) reaches minY.
    bool                 mayMeet(float x, float z, float minY) const;
    // The nearest water within maxDistCm in plan; overlapping surfaces give the higher one.
    bool                 nearest(float x, float z, float maxDistCm, float& waterY, float& distCm) const;

    // The flow grid's cell under (x,z). height is RiverFlow::EmptyWaterY without water.
    float                height (float x, float z) const;
    Current              current(float x, float z) const;

    // Windows of the two grids at a snapped origin. False when the window has no water.
    bool shoreWindow(float originX, float originZ, std::vector<float>& rg32f) const;
    bool flowWindow (float originX, float originZ, std::vector<uint8_t>& rgba8, std::vector<float>& waterY) const;

    const Stats& stats() const { return info; }
    const std::vector<WaterShore::Tri>& triangles() const { return surface; }
    const std::vector<uint32_t>&        triangleUses() const { return uses; }

  private:
    static constexpr size_t TileCells = size_t(TileSize) * size_t(TileSize);

    // Tiles with equal contents, such as the open sea, share one block.
    struct Tile {
      int32_t  x = 0, z = 0;
      uint32_t block = 0;
      };
    struct ShoreBlock {
      std::array<float, TileCells * 2u> levelDist;
      };
    struct FlowBlock {
      std::array<float,   TileCells>      waterY;
      std::array<uint8_t, TileCells * 4u> rgba;
      };
    static_assert(sizeof(ShoreBlock) == TileCells * 8u && sizeof(FlowBlock) == TileCells * 8u);

    void bakeShore(std::span<const Cell> cells);
    void bakeFlow (std::span<const Cell> cells, const WaterVelocityField* currents);
    void finish();
    static const Tile* find(const std::vector<Tile>& tiles, int32_t x, int32_t z);
    template<class F>
    void visitCells(float minX, float maxX, float minZ, float maxZ, const F& f) const;
    template<class F>
    void visit(float minX, float maxX, float minZ, float maxZ, const F& f) const;

    std::vector<WaterShore::Tri> surface;
    std::vector<uint32_t>        uses;
    std::vector<Tile>            shoreTiles, flowTiles; // sorted by z, then x
    std::vector<ShoreBlock>      shoreBlocks;
    std::vector<FlowBlock>       flowBlocks;

    // Triangle ids by index cell, ascending in each.
    float                 indexX = 0.f, indexZ = 0.f, indexCell = 800.f;
    int32_t               indexW = 0, indexH = 0;
    std::vector<uint32_t> indexStart, indexIds;
    std::vector<float>    indexTop; // the highest swimmable point of the cell
    Stats                 info;
  };
