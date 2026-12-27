#pragma once

#include "asset/material.h"
#include "graphics/watershore.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

// The ground under one water sheet: bed, separate bodies of water and the shore between them
// (reports/engine/2026-12-26-fluid-simulation-research/README.md, stage 2). WaterMap bakes every sheet once and
// keeps the tiles; nothing here knows about the cache or the world.
namespace WaterBed {

static constexpr int   TileSize  = 64;       // cells per side
static constexpr float FineCm    = 50.f;     // rivers and small water
static constexpr float CoarseCm  = 100.f;    // flat water over CoarseM2
static constexpr float CoarseM2  = 10000.f;
static constexpr float BankCm    = 800.f;    // ground kept around the water
static constexpr float ReachCm   = 10000.f;  // the distance to the shore stops here
static constexpr float HeightCm  = 0.25f;    // step of the stored heights
static constexpr int16_t None    = INT16_MIN;

enum class Ground : uint8_t {
  Ignored, // plants, decals, glass
  Bed,     // holds water
  Support, // wood and metal: holds water back only where it stands on the bed
  };
// Geometry without collision holds no water. ungrouped: full names of the game's ground materials without a group.
Ground classify(const asset::Material& material, std::span<const std::string_view> ungrouped = {});

struct Solid {
  WaterShore::Tri tri;
  bool            support = false;
  };

// Heights count HeightCm steps from the tile's base. bed is None where there is no ground (the open sea). A bed more
// than 81 m below the base reads as 8191.75 cm below it. Beside the sheet level is that of the nearest water; the sign
// of shore tells whether water stands here.
struct Cell {
  int16_t  level = None;
  int16_t  bed   = None;
  uint16_t body  = 0;  // of the water here, on a bank of the nearest water; 0: nothing is known about the cell
  int16_t  shore = 0;  // cm to the shoreline, above 0 in water, 0 or less on land; +-ReachCm: no shoreline that near
  int8_t   dirX  = 0, dirZ = 0; // towards the shoreline, 127 is one
  };
static_assert(sizeof(Cell) == 10);

struct Block {
  std::array<Cell, size_t(TileSize) * size_t(TileSize)> cells;
  };
static_assert(sizeof(Block) == size_t(TileSize) * size_t(TileSize) * sizeof(Cell));

struct Body {
  float    lowest = 0.f, highest = 0.f; // cm
  float    area   = 0.f;                // m2
  float    depth  = 0.f;                // mean over the cells with a bed, cm
  float    openSea = 0.f;               // m2 without any ground below
  uint32_t sheet  = 0;
  };

struct Tile {
  int32_t x = 0, z = 0;
  float   base = 0.f;
  Block   block;
  };

struct Sheet {
  float             cellCm = FineCm;
  float             area   = 0.f; // m2 of the whole sheet, buried parts included
  std::vector<Tile> tiles;        // sorted by z, then x
  std::vector<Body> bodies;       // Cell::body counts from 1
  };

// Groups triangles that share vertices, in the order of their first triangle.
std::vector<std::vector<uint32_t>> split(std::span<const WaterShore::Tri> tris, std::span<const uint32_t> use);
Sheet bake(std::span<const WaterShore::Tri> water, std::span<const Solid> solids, bool ocean);

} // namespace WaterBed
