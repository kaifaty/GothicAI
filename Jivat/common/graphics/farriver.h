#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/StorageBuffer>

#include "graphics/riverstate.h"

#include <cstdint>
#include <future>
#include <memory>
#include <span>
#include <vector>

class Frustrum;
class Shaders;
class WaterMap;

// The rivers of a world beyond the solver's window, drawn from their settled flow (graphics/riverstate.h).
//   - a tile of 16 m has the surface as water_surface.comp makes it near the camera: height, slope, velocity, foam and
//     waves by cell. One buffer holds all tiles, and a table by which the world's own sheets find the ones to give way to
//   - a grid with a vertex per metre, the density of the solver's own grid where its window ends, so both have one edge
//   - the same shading as near the camera (main_water.frag)
class FarRiver final {
  public:
    static constexpr int32_t TileCells = RiverState::TileSize;
    static constexpr int32_t QuadCells = 4;             // along a side of the grid's squares
    static constexpr int32_t FallCells = 16;            // as the solver's tiles
    static constexpr int32_t Row       = TileCells + 2; // with the cells around the tile
    static constexpr float   LevelCm   = 0.25f;         // a unit of Cell::height and map
    static constexpr float   Range     = 8.f;           // of slopes and of speeds in m/s
    static constexpr int16_t NoLevel   = INT16_MIN;

    // water_far.glsl reads these as words.
    struct Cell {
      int16_t  height = NoLevel, map = NoLevel; // of the water and of the map's water, over the tile's base
      uint16_t depth  = 0;                      // mm
      uint8_t  wave   = 0, foam = 0;            // amplitude in cm; of 255
      int16_t  slopeX = 0, slopeZ = 0, speedX = 0, speedZ = 0; // of 32767, times Range
      };
    static_assert(sizeof(Cell) == 16);
    struct Header {
      int32_t  x = 0, z = 0, w = 0, h = 0; // the table's rectangle in tiles; no tiles: w is 0
      uint32_t first = 0;                  // word of the first tile
      uint32_t pad[3] = {};
      };
    static_assert(sizeof(Header) == 32);
    struct Tile {
      float   base = 0.f; // cm
      int32_t x = 0, z = 0;
      uint32_t falls = 0; // by square of FallCells: whether water falls in it, by x and then z
      Cell    cells[size_t(Row) * size_t(Row)];
      };
    struct Bounds {
      int32_t x = 0, z = 0;
      float   low = 0.f, high = 0.f; // cm, with the waves
      };
    struct Baked {
      std::vector<uint8_t> bytes; // header, table of tile numbers (0: none, else from 1), tiles
      std::vector<Bounds>  tiles;
      };

    FarRiver();
    ~FarRiver();
    FarRiver(const FarRiver&) = delete;
    FarRiver& operator=(const FarRiver&) = delete;

    // The world's water, set once while the world loads. looks: WaterSolver::looksOf.
    void setWater(std::shared_ptr<const WaterMap> map, std::shared_ptr<const std::vector<float>> looks, std::shared_ptr<const RiverStateLoad> state);
    // Prepares the tiles once their state is there.
    void update(bool needed);
    bool active() const { return shown; }
    // The tiles for the shaders, an empty table while there are none to show.
    const Tempest::StorageBuffer& buffer() const { return shown ? gpu : none; }
    // After DrawCommands::bindWaterSurface. windowX, windowZ: the first cell of the solver's surface, which takes the place of the tiles there.
    void draw(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders, const Frustrum& view,
              bool window, int32_t windowX, int32_t windowZ) const;

    static Baked bake(const WaterMap& map, std::span<const float> looks, const RiverState& state);

  private:
    void clear();

    std::shared_ptr<const WaterMap>           map;
    std::shared_ptr<const std::vector<float>> looks;
    std::shared_ptr<const RiverStateLoad>     state;
    std::future<Baked>                        job;
    std::vector<Bounds>                       tiles;
    Tempest::StorageBuffer                    gpu, none;
    bool                                      done = false, shown = false;
  };
