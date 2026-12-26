#include "waterbed.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace {

constexpr float Inf = std::numeric_limits<float>::infinity();
constexpr float MaxCells  = 4.0e6f; // of one sheet's working grid; a larger sheet gets larger cells
constexpr float FlatCm    = 5.f;
constexpr float FootCm    = 20.f;   // a support may end this high above the bed
constexpr float SameCm    = 1.f;    // two faces of one surface

// Ground whose material belongs to no group. Every other bed material is in the stone, earth, snow or clay group.
// Full names only: parts of names once took water lilies for ground and lost real soil.
constexpr std::string_view UngroupedBed[] = {
  "NW_NATURE_DARKWOOD_FELS_VAR_01",
  "OW_FIREDRAGON_VOLCANO_01",
  "OW_SURFACE_DRYGROUND_01A",
  "OW_SURFACE_TRANS_DRYGROUND_01_TO_01A",
  "OW_VOLCANO_GROUND_01",
  };

struct Point {
  float x = Inf, z = Inf;
  float far2(int32_t cx, int32_t cz) const {
    const float dx = x - float(cx), dz = z - float(cz);
    return dx * dx + dz * dz;
    }
  };

struct Grid {
  int32_t x0 = 0, z0 = 0; // world cell of the first grid cell
  int32_t w  = 0, h  = 0;
  float   cell = 0.f;

  size_t size() const { return size_t(w) * size_t(h); }
  size_t at(int32_t x, int32_t z) const { return size_t(z) * size_t(w) + size_t(x); }
  size_t at(const Point& p) const { return at(int32_t(p.x), int32_t(p.z)); }

  // Calls f(cell, y) for every cell whose centre lies under or over the triangle.
  template<class F>
  void raster(const WaterShore::Tri& t, const F& f) const {
    const auto first = [&](float v, int32_t origin) { return int32_t(std::ceil(double(v) / double(cell) - 0.5 - 1e-6)) - origin; };
    const auto last  = [&](float v, int32_t origin) { return int32_t(std::floor(double(v) / double(cell) - 0.5 + 1e-6)) - origin; };
    const int32_t ax = std::max(first(t.minX, x0), 0), bx = std::min(last(t.maxX, x0), w - 1);
    const int32_t az = std::max(first(t.minZ, z0), 0), bz = std::min(last(t.maxZ, z0), h - 1);
    if(ax > bx || az > bz)
      return;
    const double ex = double(t.x[1]) - double(t.x[0]), ez = double(t.z[1]) - double(t.z[0]);
    const double gx = double(t.x[2]) - double(t.x[0]), gz = double(t.z[2]) - double(t.z[0]);
    const double det = ex * gz - ez * gx;
    if(std::abs(det) < 1e-3)
      return;
    const double ey = double(t.y[1]) - double(t.y[0]), gy = double(t.y[2]) - double(t.y[0]);
    for(int32_t z = az; z <= bz; ++z) {
      const double pz = (double(z + z0) + 0.5) * double(cell) - double(t.z[0]);
      for(int32_t x = ax; x <= bx; ++x) {
        const double px = (double(x + x0) + 0.5) * double(cell) - double(t.x[0]);
        const double u = (px * gz - pz * gx) / det, v = (ex * pz - ez * px) / det;
        if(u >= -1e-6 && v >= -1e-6 && u + v <= 1.0 + 1e-6)
          f(at(x, z), float(double(t.y[0]) + u * ey + v * gy));
        }
      }
    }

  // Spreads the nearest point over the grid. Points are in cells, a cell's centre has whole coordinates.
  void nearest(std::vector<Point>& points) const {
    std::vector<float> best(size());
    for(int32_t z = 0; z < h; ++z)
      for(int32_t x = 0; x < w; ++x)
        best[at(x, z)] = points[at(x, z)].far2(x, z);
    const auto take = [&](int32_t x, int32_t z, int32_t dx, int32_t dz) {
      if(x + dx < 0 || x + dx >= w || z + dz < 0 || z + dz >= h)
        return;
      const Point p = points[at(x + dx, z + dz)];
      const float d = p.far2(x, z);
      if(d < best[at(x, z)]) {
        best[at(x, z)]   = d;
        points[at(x, z)] = p;
        }
      };
    const auto rows = [&](int32_t z, int32_t dz) {
      for(int32_t x = 0; x < w; ++x) {
        take(x, z, -1, 0); take(x, z, -1, dz); take(x, z, 0, dz); take(x, z, 1, dz);
        }
      for(int32_t x = w - 1; x >= 0; --x)
        take(x, z, 1, 0);
      };
    for(int32_t z = 0; z < h; ++z)
      rows(z, -1);
    for(int32_t z = h - 1; z >= 0; --z)
      rows(z, 1);
    }
  };

// A normal that points down belongs to a face seen from above, see WaterMap::Below.
bool facesUp(const WaterShore::Tri& t) {
  return (t.z[1] - t.z[0]) * (t.x[2] - t.x[0]) - (t.x[1] - t.x[0]) * (t.z[2] - t.z[0]) < 0.f;
  }

int16_t encode(float y, float base) {
  return int16_t(std::clamp(std::lround((y - base) / WaterBed::HeightCm), long(INT16_MIN + 1), long(INT16_MAX)));
  }

} // namespace

WaterBed::Ground WaterBed::classify(asset::MaterialGroup group, std::string_view material) {
  using asset::MaterialGroup;
  switch(group) {
    case MaterialGroup::STONE:
    case MaterialGroup::EARTH:
    case MaterialGroup::SNOW:
    case MaterialGroup::CLAY:
      return Ground::Bed;
    case MaterialGroup::WOOD:
    case MaterialGroup::METAL:
      return Ground::Support;
    case MaterialGroup::UNDEFINED:
    case MaterialGroup::WATER:
    case MaterialGroup::NONE:
      break;
    }
  if(group != MaterialGroup::WATER && std::find(std::begin(UngroupedBed), std::end(UngroupedBed), material) != std::end(UngroupedBed))
    return Ground::Bed;
  return Ground::Ignored;
  }

std::vector<std::vector<uint32_t>> WaterBed::split(std::span<const WaterShore::Tri> tris, std::span<const uint32_t> use) {
  std::vector<uint32_t> parent(use.size());
  for(size_t i = 0; i < parent.size(); ++i)
    parent[i] = uint32_t(i);
  const auto root = [&](uint32_t i) {
    while(parent[i] != i)
      i = parent[i] = parent[parent[i]];
    return i;
    };
  // Two lattices of 4 cm, half a step apart, weld vertices that differ by rounding.
  std::unordered_map<std::string, uint32_t> owner;
  for(size_t i = 0; i < use.size(); ++i) {
    const auto& t = tris[use[i]];
    for(size_t k = 0; k < 3; ++k)
      for(int lattice = 0; lattice < 2; ++lattice) {
        const auto cell = [&](float v) { return int32_t(std::floor((v + float(lattice) * 2.f) / 4.f)); };
        const int32_t key[4] = {cell(t.x[k]), cell(t.y[k]), cell(t.z[k]), lattice};
        const auto [it, fresh] = owner.try_emplace(std::string(reinterpret_cast<const char*>(key), sizeof(key)), uint32_t(i));
        const auto a = root(it->second), b = root(uint32_t(i));
        parent[std::max(a, b)] = std::min(a, b);
        }
    }
  std::vector<std::vector<uint32_t>> out;
  std::vector<uint32_t>              index(use.size());
  for(size_t i = 0; i < use.size(); ++i) {
    const auto r = root(uint32_t(i));
    if(r == i) {
      index[i] = uint32_t(out.size());
      out.emplace_back();
      }
    out[index[r]].push_back(use[i]);
    }
  return out;
  }

WaterBed::Sheet WaterBed::bake(std::span<const WaterShore::Tri> water, std::span<const Solid> solids, bool ocean) {
  Sheet out;
  float lo[3] = {Inf, Inf, Inf}, hi[3] = {-Inf, -Inf, -Inf}, plan[2] = {};
  for(const auto& t : water) {
    lo[0] = std::min(lo[0], t.minX); hi[0] = std::max(hi[0], t.maxX);
    lo[2] = std::min(lo[2], t.minZ); hi[2] = std::max(hi[2], t.maxZ);
    for(float y : t.y) {
      lo[1] = std::min(lo[1], y);
      hi[1] = std::max(hi[1], y);
      }
    plan[facesUp(t)] += 0.5e-4f * std::abs((t.x[1] - t.x[0]) * (t.z[2] - t.z[0]) - (t.z[1] - t.z[0]) * (t.x[2] - t.x[0]));
    }
  if(water.empty())
    return out;

  // Water often has a face for each side.
  if(hi[1] - lo[1] <= FlatCm && std::max(plan[0], plan[1]) > CoarseM2)
    out.cellCm = CoarseCm;
  while((hi[0] - lo[0] + 2.f * BankCm) / out.cellCm * ((hi[2] - lo[2] + 2.f * BankCm) / out.cellCm) > MaxCells)
    out.cellCm *= 2.f;

  Grid g;
  g.cell = out.cellCm;
  g.x0 = int32_t(std::floor((lo[0] - BankCm) / g.cell)) - 1;
  g.z0 = int32_t(std::floor((lo[2] - BankCm) / g.cell)) - 1;
  g.w  = int32_t(std::floor((hi[0] + BankCm) / g.cell)) + 2 - g.x0;
  g.h  = int32_t(std::floor((hi[2] + BankCm) / g.cell)) + 2 - g.z0;
  const size_t count = g.size();
  const float  cellM2 = g.cell * g.cell * 1e-4f;
  const auto   column = [&](size_t c) { return int32_t(c % size_t(g.w)); };
  const auto   row    = [&](size_t c) { return int32_t(c / size_t(g.w)); };
  const auto   centre = [&](size_t c) { return Point{float(column(c)), float(row(c))}; };
  const float bankCells2 = (BankCm / g.cell) * (BankCm / g.cell);

  // The sheet, then its level carried on over the ground around it.
  std::vector<float> level(count, -Inf);
  for(const auto& t : water)
    g.raster(t, [&](size_t c, float y) { level[c] = std::max(level[c], y); });
  std::vector<Point> sheetCell(count);
  size_t covered = 0;
  for(size_t c = 0; c < count; ++c)
    if(level[c] > -Inf) {
      sheetCell[c] = centre(c);
      ++covered;
      }
  out.area = float(covered) * cellM2;
  if(covered == 0)
    return out;
  g.nearest(sheetCell);
  std::vector<float> around(count);
  for(int32_t z = 0; z < g.h; ++z)
    for(int32_t x = 0; x < g.w; ++x) {
      const Point p = sheetCell[g.at(x, z)];
      around[g.at(x, z)] = p.far2(x, z) <= bankCells2 ? level[g.at(p)] : -Inf;
      }

  // The first surface over the level says whether the water is open: a face seen from above is ground that buries
  // it, the underside of a bridge or a cave's roof is not. The bed is the highest ground below the level.
  std::vector<float> over(count, Inf), bed(count, -Inf);
  std::vector<bool>  buried(count, false);
  for(const auto& s : solids) {
    if(s.support || s.tri.maxX < lo[0] - BankCm || s.tri.minX > hi[0] + BankCm ||
       s.tri.maxZ < lo[2] - BankCm || s.tri.minZ > hi[2] + BankCm)
      continue;
    const bool up = facesUp(s.tri);
    g.raster(s.tri, [&](size_t c, float y) {
      if(y < around[c]) {
        if(up)
          bed[c] = std::max(bed[c], y);
        return;
        }
      if(y < over[c] - SameCm)
        buried[c] = up;
      else if(y <= over[c] + SameCm)
        buried[c] = buried[c] || up;
      over[c] = std::min(over[c], y);
      });
    }
  for(size_t c = 0; c < count; ++c)
    if(buried[c])
      bed[c] = over[c];

  // Upright walls of wood and metal that cross the level and reach the bed: bridge piers and posts. A log on the
  // bottom of a ford reaches it too, but lies along the water and lets it through.
  for(const auto& s : solids) {
    const auto& t = s.tri;
    if(!s.support || t.maxX < lo[0] || t.minX > hi[0] || t.maxZ < lo[2] || t.minZ > hi[2])
      continue;
    const float bottom = std::min({t.y[0], t.y[1], t.y[2]}), top = std::max({t.y[0], t.y[1], t.y[2]});
    if(top <= lo[1] || bottom >= hi[1] || top - bottom <= std::hypot(t.maxX - t.minX, t.maxZ - t.minZ))
      continue;
    const auto cellAt = [&](float x, float z) {
      const int32_t cx = int32_t(std::floor(x / g.cell)) - g.x0, cz = int32_t(std::floor(z / g.cell)) - g.z0;
      return cx < 0 || cz < 0 || cx >= g.w || cz >= g.h ? count : g.at(cx, cz);
      };
    const size_t middle = cellAt((t.x[0] + t.x[1] + t.x[2]) / 3.f, (t.z[0] + t.z[1] + t.z[2]) / 3.f);
    if(middle >= count || around[middle] == -Inf)
      continue;
    const float y = around[middle];
    float px[3] = {}, pz[3] = {};
    int   n = 0;
    for(size_t k = 0; k < 3; ++k) {
      const size_t m = (k + 1u) % 3u;
      if((t.y[k] < y) == (t.y[m] < y))
        continue;
      const float f = (y - t.y[k]) / (t.y[m] - t.y[k]);
      px[n] = t.x[k] + (t.x[m] - t.x[k]) * f;
      pz[n] = t.z[k] + (t.z[m] - t.z[k]) * f;
      ++n;
      }
    if(n != 2)
      continue;
    const int steps = int(std::max(std::abs(px[1] - px[0]), std::abs(pz[1] - pz[0])) / (g.cell * 0.5f)) + 1;
    for(int i = 0; i <= steps; ++i) {
      const float  f = float(i) / float(steps);
      const size_t c = cellAt(px[0] + (px[1] - px[0]) * f, pz[0] + (pz[1] - pz[0]) * f);
      if(c < count && level[c] > -Inf && bed[c] > -Inf && bottom <= bed[c] + FootCm)
        bed[c] = std::max(bed[c], top);
      }
    }

  // Bodies: open cells joined side by side without a step.
  const auto open = [&](size_t c) { return level[c] > -Inf && bed[c] < level[c]; };
  const auto neighbours = [&](size_t c, const auto& f) {
    const int32_t x = column(c), z = row(c);
    if(x > 0)       f(c - 1u);
    if(x + 1 < g.w) f(c + 1u);
    if(z > 0)       f(c - size_t(g.w));
    if(z + 1 < g.h) f(c + size_t(g.w));
    };
  std::vector<uint32_t> body(count, 0);
  std::vector<uint32_t> cells;
  for(size_t start = 0; start < count; ++start) {
    if(body[start] != 0 || !open(start))
      continue;
    const auto id = uint32_t(out.bodies.size() + 1u);
    cells.assign(1, uint32_t(start));
    body[start] = id;
    Body b;
    b.lowest  = Inf;
    b.highest = -Inf;
    double depth  = 0;
    size_t bottom = 0;
    for(size_t i = 0; i < cells.size(); ++i) {
      const size_t c = cells[i];
      b.lowest  = std::min(b.lowest,  level[c]);
      b.highest = std::max(b.highest, level[c]);
      if(bed[c] > -Inf) {
        depth += double(level[c]) - double(bed[c]);
        ++bottom;
        }
      neighbours(c, [&](size_t o) {
        if(body[o] == 0 && open(o) && std::abs(level[o] - level[c]) <= g.cell) {
          body[o] = id;
          cells.push_back(uint32_t(o));
          }
        });
      }
    b.area    = float(cells.size()) * cellM2;
    b.openSea = float(cells.size() - bottom) * cellM2;
    b.depth   = bottom != 0 ? float(depth / double(bottom)) : 0.f;
    // Water without ground is the open sea. Elsewhere it is a gap between the shells of a rock.
    if(!ocean || b.area <= CoarseM2) {
      for(uint32_t c : cells)
        if(bed[c] == -Inf) {
          body[c]  = 0;
          level[c] = -Inf;
          }
      b.area   -= b.openSea;
      b.openSea = 0.f;
      if(bottom == 0)
        continue;
      }
    out.bodies.push_back(b);
    }

  // The shoreline runs where the sheet meets the ground, between the centre of a wet cell and of a dry one. The rim
  // of a fall is not a shore: the ground beyond it lies below the water. Nor is the edge of the open sea.
  std::vector<Point> shore(count), wet(count);
  for(size_t c = 0; c < count; ++c) {
    if(body[c] == 0)
      continue;
    wet[c] = centre(c);
    neighbours(c, [&](size_t o) {
      if(body[o] != 0 || (bed[o] > -Inf ? bed[o] < around[o] : bed[c] == -Inf))
        return;
      const float down = bed[c] > -Inf ? level[c] - bed[c] : 0.f, up = bed[o] > -Inf ? bed[o] - around[o] : 0.f;
      const float f    = down > 0.f && up > 0.f ? down / (down + up) : 0.5f;
      const Point a = centre(c), b = centre(o), p = {a.x + (b.x - a.x) * f, a.z + (b.z - a.z) * f};
      for(size_t at : {c, o})
        if(p.far2(column(at), row(at)) < shore[at].far2(column(at), row(at)))
          shore[at] = p;
      });
    }
  if(out.bodies.empty())
    return out;
  g.nearest(wet);
  g.nearest(shore);

  const auto tileOf = [](int32_t v) { return v >= 0 ? v / TileSize : -((TileSize - 1 - v) / TileSize); };
  for(int32_t tz = tileOf(g.z0); tz <= tileOf(g.z0 + g.h - 1); ++tz)
    for(int32_t tx = tileOf(g.x0); tx <= tileOf(g.x0 + g.w - 1); ++tx) {
      const int32_t x0 = std::max(tx * TileSize - g.x0, 0), x1 = std::min((tx + 1) * TileSize - g.x0, g.w);
      const int32_t z0 = std::max(tz * TileSize - g.z0, 0), z1 = std::min((tz + 1) * TileSize - g.z0, g.h);
      const auto known = [&](int32_t x, int32_t z) { return wet[g.at(x, z)].far2(x, z) <= bankCells2; };
      float base = Inf;
      for(int32_t z = z0; z < z1; ++z)
        for(int32_t x = x0; x < x1; ++x)
          if(known(x, z))
            base = std::min(base, level[g.at(wet[g.at(x, z)])]);
      if(base == Inf)
        continue;
      Tile& tile = out.tiles.emplace_back();
      tile.x    = tx;
      tile.z    = tz;
      tile.base = base;
      for(int32_t z = z0; z < z1; ++z)
        for(int32_t x = x0; x < x1; ++x) {
          const size_t c = g.at(x, z);
          if(!known(x, z))
            continue;
          Cell& v = tile.block.cells[size_t(z + g.z0 - tz * TileSize) * size_t(TileSize) + size_t(x + g.x0 - tx * TileSize)];
          if(level[c] > -Inf)
            v.level = encode(level[c], base);
          if(bed[c] > -Inf)
            v.bed = encode(bed[c], base);
          const uint32_t id = body[g.at(wet[c])];
          if(id > UINT16_MAX)
            throw std::runtime_error("a water sheet has too many separate bodies");
          v.body = uint16_t(id);
          float dist = ReachCm;
          if(const float cells = std::sqrt(shore[c].far2(x, z)); cells * g.cell < ReachCm) {
            dist = cells * g.cell;
            if(cells > 1e-3f) {
              v.dirX = int8_t(std::lround((shore[c].x - float(x)) / cells * 127.f));
              v.dirZ = int8_t(std::lround((shore[c].z - float(z)) / cells * 127.f));
              }
            }
          v.shore = int16_t(body[c] != 0 ? std::max(std::lround(dist), 1l) : -std::lround(dist)); // the sign tells wet from dry
          }
      }
  return out;
  }
