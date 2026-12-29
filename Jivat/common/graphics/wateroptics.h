#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class WaterMap;

// The colour of a world's water from worlds/<WORLD>/water.d/*.json:
//   {"format": 1, "waters": [{"at": [x,y,z] | "texture": "NAME.TGA", "absorption": [r,g,b], "scattering": [r,g,b],
//                             "foam": [r,g,b], "blend_m": 8}]}
// "at" (cm) picks the body of water at that point, "texture" every water of a material; a point is stronger. Absorption
// and scattering are in 1/m, foam is a tint. What a water does not name it has like all others.
// The world gets one grid of these values. Every reader takes them from it: the solver's surface, the rivers beyond it,
// the world's sheets and the view from below. Where two waters meet they change over blend_m along the water.
namespace WaterOptics {

struct Water {
  std::array<float,3> absorption = {0.2f, 0.1f, 0.05f};
  std::array<float,3> scattering = {0.f, 0.f, 0.f};
  std::array<float,3> foam       = {1.f, 1.f, 1.f};
  float               blendM     = 8.f;
  bool operator==(const Water&) const = default;
  };

struct Entry {
  std::string                        from; // file and place in it, for messages
  std::string                        texture;
  std::optional<std::array<float,3>> at;
  Water                              water;
  };

static constexpr float CellCm    = 400.f;
static constexpr float MaxBlendM = 32.f;
static constexpr int   BankCells = 3; // how far the colour of a water goes over the bank

// water_optics.glsl reads these as words.
struct Cell {
  std::array<uint16_t,6> medium = {}; // half floats: absorption and scattering, 1/m
  std::array<uint8_t,4>  foam   = {}; // of 255; the last one is 255 where the cell has water, 1 on the bank beside it
  };
static_assert(sizeof(Cell) == 16);
struct Header {
  int32_t x = 0, z = 0, w = 0, h = 0; // the grid's rectangle in cells; w is 0 where all water is alike
  };
static_assert(sizeof(Header) == 16);

struct Baked {
  std::vector<uint8_t> bytes; // header, then cells by z and x
  size_t               waters = 0;
  };

// One file. A water with an error is left out, and the error names the file and the field.
void parse(std::string_view json, const std::string& file, std::vector<Entry>& out, std::vector<std::string>& errors);
// All files of a world in the order of their names.
std::vector<Entry> load(const std::filesystem::path& worldContentDir, std::vector<std::string>& errors);
Baked bake(const WaterMap& map, std::span<const Entry> entries, std::vector<std::string>& errors);

uint16_t half(float v);

}
