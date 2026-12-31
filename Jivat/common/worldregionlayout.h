#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace WorldRegionLayout {

// Runtime frames preserve fractional offsets. Authored cell grids use exact cm.
template<class Position,class Name>
struct Frame {
  Name world;
  Position origin;

  Position toGlobal(const Position& point) const { return point+origin; }
  Position toLocal(const Position& point) const { return point-origin; }
  };

// Exact centimetres in the local or shared frame. Only translations are supported.
struct Point {
  int32_t x=0,y=0,z=0;
  bool operator==(const Point&) const = default;
  Point operator+(Point other) const;
  Point operator-(Point other) const;
  };

struct Region : Frame<Point,std::string> {
  std::string id;
  };

struct Endpoint {
  std::string region;
  Point position;
  };

struct Link {
  std::string id,kind;
  Endpoint from,to;
  };

struct Layout {
  std::vector<Region> regions;
  std::vector<Link> links;
  const Region* find(std::string_view id) const;
  };

using Cell = std::pair<int32_t,int32_t>;
using Cells = std::map<std::string,std::set<Cell>>; // region ID -> local XZ indices

Layout parse(std::string_view json,std::string_view source);
void validateCells(const Layout& layout,const Cells& cells,std::string_view source);
// Single-map packages omit regions.json. Read only catalogue metadata of peers.
std::unique_ptr<const Layout> open(const std::filesystem::path& entryDir);

}
