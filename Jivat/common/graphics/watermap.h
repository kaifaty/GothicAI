#pragma once

#include "graphics/riverflow.h"
#include "graphics/waterbed.h"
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
#include <utility>
#include <vector>

namespace asset {
struct WorldMesh;
}

struct ChunkTable;

// The water of a whole world: one immutable record of height and flow for rendering, physics and headless runs
// (reports/engine/2026-12-26-fluid-simulation-research/README.md, stage 1).
//   - exact water triangles with a grid index: swimming, buoyancy and plants ask them for the height
//   - 1 m tiles of level and distance to water: WaterShore copies its window from them
//   - 0.75 m tiles of flow, rapids, open water and level: RiverSystem copies its window from them
//   - 0.5-1 m tiles of level, bed, body of water and distance to the shoreline for every sheet (WaterBed): the
//     ground a flow solver and the sea need. Sheets above one another keep their own tiles
// It is built once from the landscape after WorldCloth::extract and kept in the derived cache beside the collision
// (<cache root>/derived/<base>/<WORLD>.water), so nothing depends on which chunks are loaded.
class WaterMap final {
  public:
    // Bump when the classification, the rasterisers or the file layout change.
    static constexpr uint32_t Version  = 4;
    static constexpr int      TileSize = 64; // cells per side, for both grids

    // What a triangle takes part in. One classification for every consumer.
    enum Use : uint32_t {
      Swim  = 1u << 0, // C_Water of the static collision: the WATER group without disable_collision
      Shore = 1u << 1, // the WATER group without near-vertical sheets
      Below = 1u << 2, // seen by an upward ray; the river's single-sided faces are not
      Ocean = 1u << 3, // the sea: may have no ground below
      Patch = 1u << 4, // of another material than most of its sheet
      };
    static constexpr uint32_t LookShift = 8; // the bits above are the triangle's index into looks()

    struct Cache {
      std::filesystem::path root; // empty: no cache
      std::string           base, world, content;
      };
    // The key of a world of the game.
    static Cache                 gameCache(std::string_view world, std::span<const std::string_view> ungroupedGround);
    // Of a file made from the map, empty without a cache. version: of what is in the file, 0 for the map itself.
    static std::filesystem::path cachePath(const Cache& cache, std::string_view extension);
    static std::string           identity (const Cache& cache, uint32_t version);

    struct Stats {
      bool   cacheHit = false;
      size_t triangles = 0, shoreTiles = 0, shoreBlocks = 0, flowTiles = 0, flowBlocks = 0, bytes = 0;
      size_t sheets = 0, bodies = 0, bedTiles = 0, bedBlocks = 0, bedBytes = 0;
      };

    struct Current {
      float vx = 0.f, vz = 0.f; // m/s
      float rapids    = 0.f;    // [0..1]
      float openWater = 0.f;    // [0..1], 0 on land and boulders
      };

    // A water material.
    struct Look {
      float               waveCm  = 0.f; // amplitude, 0 without waves
      std::array<char,64> texture = {};  // the name, cut to fit
      };

    // One connected surface that bodies can swim in. Falling sheets have no collision and are not among them.
    struct Sheet {
      float    cellCm    = 0.f;
      float    area      = 0.f; // m2, buried parts included
      uint32_t firstTile = 0, tiles = 0;
      uint32_t firstBody = 0, bodies = 0;
      uint32_t look = 0; // of the material that covers most of the sheet
      };

    // The bed grid's cell under (x,z).
    struct Ground {
      uint32_t             body = 0;       // index of the water here, on a bank of the nearest water
      float                level = 0.f;    // cm, on a bank that of the nearest water
      std::optional<float> bed;            // cm, none in the open sea
      float                shoreCm = 0.f;  // to the shoreline, negative on land; +-WaterBed::ReachCm: none that near
      float                dirX = 0.f, dirZ = 0.f; // towards the shoreline
      };

    // The water over the ground in one cell of a flow solver, metres.
    static constexpr float Wall = 1000.f; // the bed where the map knows no ground
    struct Column {
      float bed      = Wall;
      float depth    = 0.f;                // at rest
      float currentX = 0.f, currentZ = 0.f; // m/s
      float hold     = 0.f;                // 1 in the open part of standing water, which keeps its level; -1 in a spring, which keeps its slope and current too
      int32_t look   = -1;                 // of the water at rest here
      int32_t body   = -1;                 // its index
      };

    // Gathers one landscape cell. Obstacles are the solid triangles near this cell's own water.
    class Cell final {
      public:
        // triangles selects polygons of mesh; without it all are taken.
        void add(const asset::WorldMesh& mesh, const std::span<const uint32_t>* triangles = nullptr,
                 std::span<const std::string_view> ungroupedGround = {});
        const std::vector<RiverFlow::Tri>&         flowTriangles() const { return flow; }
        const std::vector<RiverFlow::ObstacleTri>& flowObstacles() const { return obstacles; }

      private:
        friend class WaterMap;
        std::vector<WaterShore::Tri>        surface;
        std::vector<uint32_t>               uses;
        std::vector<Look>                   looks;
        std::vector<uint32_t>               lookOf; // by surface triangle
        std::vector<RiverFlow::Tri>         flow;
        std::vector<RiverFlow::ObstacleTri> obstacles;
        std::vector<WaterBed::Solid>        solids;
      };

    // The world load: the derived cache, else every cell of the loaded table. Call before the table's triangle
    // lists are released. Throws when a cell cannot be read.
    static std::shared_ptr<const WaterMap> load(std::string_view world, const ChunkTable& chunks,
                                                const asset::WorldMesh& landscape, const Cache& cache,
                                                std::span<const std::string_view> ungroupedGround);
    static std::shared_ptr<const WaterMap> build(std::span<const Cell> cells);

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

    // Of the sheets that cover or border (x,z) the one whose water is nearest to height y.
    std::optional<Ground> ground (float x, float z, float y) const;

    // Windows of the shore and flow grids at a snapped origin. False when the window has no water.
    bool shoreWindow(float originX, float originZ, std::vector<float>& rg32f) const;
    bool flowWindow (float originX, float originZ, std::vector<uint8_t>& rgba8, std::vector<float>& waterY) const;

    // Columns of w x h cells from the world cell (x0,z0), row by row. Where sheets overlap open water wins over a bank
    // and the higher water over the lower one.
    void columns (int32_t x0, int32_t z0, int32_t w, int32_t h, float cellCm, Column* out) const;
    // The squares of this size with a current, by their x and z in whole sizes.
    std::vector<std::pair<int32_t,int32_t>> flowing(float extentCm) const;
    // Whether any water stands in the square.
    bool hasWater(float originX, float originZ, float extentCm) const;

    const Stats& stats() const { return info; }
    const std::vector<WaterShore::Tri>& triangles() const { return surface; }
    const std::vector<uint32_t>&        triangleUses() const { return uses; }
    const std::vector<Look>&            looks() const { return materials; }
    const std::vector<Sheet>&           waterSheets() const { return sheets; }
    const std::vector<WaterBed::Body>&  waterBodies() const { return bodies; }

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
    struct BedTile {
      int32_t  x = 0, z = 0;
      float    base = 0.f;
      uint32_t block = 0;
      };
    static_assert(sizeof(ShoreBlock) == TileCells * 8u && sizeof(FlowBlock) == TileCells * 8u);

    void bakeShore(std::span<const Cell> cells);
    void bakeFlow (std::span<const Cell> cells);
    void bakeBed  (std::span<const Cell> cells);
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
    std::vector<Look>            materials;
    std::vector<Sheet>           sheets;
    std::vector<WaterBed::Body>  bodies;
    std::vector<BedTile>         bedTiles; // by sheet, then z, then x
    std::vector<WaterBed::Block> bedBlocks;

    // Triangle ids by index cell, ascending in each.
    float                 indexX = 0.f, indexZ = 0.f, indexCell = 800.f;
    int32_t               indexW = 0, indexH = 0;
    std::vector<uint32_t> indexStart, indexIds;
    std::vector<float>    indexTop; // the highest swimmable point of the cell
    Stats                 info;
  };
