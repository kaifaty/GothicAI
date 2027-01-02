#include "watermap.h"

#include "asset/worldmesh.h"
#include "basestore.h"
#include "graphics/waterfalls.h"
#include "physics/collisioncache.h"
#include "physics/staticcollision.h"
#include "resources.h"
#include "sha256.h"
#include "utils/workers.h"
#include "worldchunkcookedsource.h"
#include "worldchunksruntime.h"

#include <Tempest/Log>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace fs = std::filesystem;

namespace {

constexpr std::string_view Magic = "GOTHIC-WATERMAP-4\n";
constexpr size_t IdentityAt = 24, ChecksumAt = 88, SizesAt = 96, Sizes = 10, HeaderSize = SizesAt + Sizes * 8;

constexpr float FlowTileCm  = float(WaterMap::TileSize) * RiverFlow::FlowCellSizeCm;
// The flow of a cell depends on its neighbours through three erosion and ten diffusion steps. A tile is the
// middle of a rasteriser window, so its cells never see the window's edge.
constexpr int   FlowMargin  = (RiverFlow::FlowGridSize - WaterMap::TileSize) / 2;
static_assert(FlowMargin >= 14 && WaterShore::GridSize == 2 * WaterMap::TileSize);

// Slack of a point query against the index cells.
constexpr float EdgeCm = 1.f;

using TileKey = std::pair<int32_t,int32_t>; // z, x

struct StoredTri {
  float    p[9];
  uint32_t uses;
  };
static_assert(sizeof(StoredTri) == 40);

int32_t floorDiv(int32_t a, int32_t b) {
  const int32_t q = a / b;
  return a % b < 0 ? q - 1 : q;
  }

int32_t tileOf(float v, float size) {
  return int32_t(std::floor(v / size));
  }

// Runs task for every index on the worker pool and rethrows the first failure.
void forEach(size_t count, const std::function<void(size_t)>& task) {
  std::vector<std::exception_ptr> errors(count);
  const auto guarded = [&](size_t i) {
    try { task(i); }
    catch(...) { errors[i] = std::current_exception(); }
    };
  if(count > 1u && !Workers::serialExecution())
    Workers::parallelTasks(count, guarded);
  else
    for(size_t i = 0; i < count; ++i)
      guarded(i);
  for(const auto& error : errors)
    if(error)
      std::rethrow_exception(error);
  }

// Moves each result into blocks, once per distinct content.
template<class Block>
class BlockStore final {
  public:
    explicit BlockStore(std::vector<Block>& blocks) : blocks(blocks) {}
    uint32_t add(const Block& block) {
      const auto hash = CollisionCache::checksum(&block, sizeof(Block));
      auto [it, end] = known.equal_range(hash);
      for(; it != end; ++it)
        if(std::memcmp(&blocks[it->second], &block, sizeof(Block)) == 0)
          return it->second;
      const auto id = uint32_t(blocks.size());
      blocks.push_back(block);
      known.emplace(hash, id);
      return id;
      }

  private:
    std::vector<Block>&                          blocks;
    std::unordered_multimap<uint64_t, uint32_t> known;
  };

bool hidden(const asset::PolygonFlagSet& f) {
  return f.is_portal!=0 || f.is_sector!=0 || f.is_lod!=0 || f.is_ghost_occluder!=0;
  }

// Vertical-ray containment. The tolerance matches the collision ray's edge tolerance.
bool surfaceAt(const WaterShore::Tri& t, float x, float z, float& y) {
  const double ax = double(t.x[1]) - double(t.x[0]), az = double(t.z[1]) - double(t.z[0]);
  const double bx = double(t.x[2]) - double(t.x[0]), bz = double(t.z[2]) - double(t.z[0]);
  const double det = ax * bz - az * bx;
  if(std::abs(det) < 1e-3)
    return false;
  const double px = double(x) - double(t.x[0]), pz = double(z) - double(t.z[0]);
  const double u = (px * bz - pz * bx) / det;
  const double v = (ax * pz - az * px) / det;
  constexpr double eps = -1e-4;
  if(u < eps || v < eps || 1.0 - u - v < eps)
    return false;
  y = float((1.0 - u - v) * double(t.y[0]) + u * double(t.y[1]) + v * double(t.y[2]));
  return true;
  }

} // namespace

std::string WaterMap::identity(const Cache& cache, uint32_t version) {
  return Sha256::hash(cache.base + "\n" + cache.world + "\n" + cache.content + "\n" +
                      std::to_string(Version) + (version == 0u ? "" : "." + std::to_string(version)) + "\n" +
                      (std::endian::native == std::endian::little ? "le" : "be"));
  }

fs::path WaterMap::cachePath(const Cache& cache, std::string_view extension) {
  if(cache.root.empty() || cache.base.empty() || cache.content.empty() || cache.world.empty() ||
     cache.base.find_first_not_of("0123456789abcdef") != std::string::npos ||
     cache.world.find_first_of("/\\") != std::string::npos || cache.world == "..")
    return {};
  return cache.root / "derived" / cache.base / (cache.world + std::string(extension));
  }

WaterMap::Cache WaterMap::gameCache(std::string_view world, std::span<const std::string_view> ungroupedGround) {
  WaterMap::Cache out;
  if(Resources::isStandaloneMode())
    return out;
  try {
    out.root = BaseStore::cacheRoot();
    }
  catch(const std::exception&) {
    return out; // an unavailable cache only costs a rebuild
    }
  // The content fingerprint covers the chunks of the content directories.
  const auto inputs = Resources::wayHeightInputs(world);
  out.base    = inputs.baseFingerprint;
  out.world   = fs::path(world).stem().string();
  out.content = inputs.contentFingerprint;
  if(!out.content.empty()) {
    out.content += "\n" + StaticCollision::clothRules();
    for(auto name : ungroupedGround)
      out.content += "\n" + std::string(name);
    }
  return out;
  }

void WaterMap::Cell::add(const asset::WorldMesh& mesh, const std::span<const uint32_t>* triangles,
                         std::span<const std::string_view> ungroupedGround) {
  using namespace RiverFlow;
  const auto& p = mesh.polygons;

  enum class Kind : uint8_t { Solid, Water, Waterfall };
  std::vector<Kind> kinds(mesh.materials.size(), Kind::Solid);
  std::vector<bool> ocean(mesh.materials.size(), false);
  std::vector<WaterBed::Ground> grounds(mesh.materials.size(), WaterBed::Ground::Ignored);
  const auto firstLook = uint32_t(looks.size());
  for(const auto& mat : mesh.materials) {
    auto& look = looks.emplace_back();
    if(mat.wave_mode != asset::WaveMode::NONE)
      look.waveCm = std::max(mat.wave_max_amplitude, 0.f);
    std::copy_n(mat.texture.data(), std::min(mat.texture.size(), look.texture.size() - 1u), look.texture.data());
    }
  for(size_t i = 0; i < mesh.materials.size(); ++i) {
    const auto& mat     = mesh.materials[i];
    const bool  isWater = mat.group == asset::MaterialGroup::WATER;
    if(Waterfalls::classify(mat.name, mat.texture) == Waterfalls::Kind::Body)
      kinds[i] = Kind::Waterfall;
    else if(isWater) {
      kinds[i] = Kind::Water;
      ocean[i] = isOceanWater(mat.name, mat.texture, uint8_t(mat.wave_mode));
      }
    if(kinds[i] == Kind::Solid)
      grounds[i] = WaterBed::classify(mat, ungroupedGround);
    }

  const size_t count = triangles != nullptr ? triangles->size() : p.material_indices.size();
  const auto   polygon = [&](size_t i) { return triangles != nullptr ? size_t((*triangles)[i]) : i; };
  const auto   corner  = [&](size_t i, size_t k) {
    const auto& v = mesh.vertices[p.vertex_indices[i * 3u + k]];
    return Tempest::Vec3(v.x, v.y, v.z);
    };
  const auto   isHidden = [&](size_t i) { return i < p.flags.size() && hidden(p.flags[i]); };

  float lo[3] = { 1e9f,  1e9f,  1e9f};
  float hi[3] = {-1e9f, -1e9f, -1e9f};
  const size_t firstFlow = flow.size();
  for(size_t n = 0; n < count; ++n) {
    const size_t   i = polygon(n);
    const uint32_t m = p.material_indices[i];
    if(m >= kinds.size())
      continue;
    const auto& mat     = mesh.materials[m];
    const bool  isWater = mat.group == asset::MaterialGroup::WATER;
    const auto a = corner(i, 0), b = corner(i, 1), c = corner(i, 2);
    if(!isWater && kinds[m] == Kind::Solid) {
      // The bed of this cell's water can lie in another cell, so all the ground is kept until the world is known.
      if(grounds[m] != WaterBed::Ground::Ignored && !isHidden(i))
        solids.push_back({WaterShore::makeTri(a, b, c), grounds[m] == WaterBed::Ground::Support});
      continue;
      }

    if(isWater) {
      const auto  normal = Tempest::Vec3::crossProduct(b - a, c - a);
      const float len    = normal.length();
      uint32_t use = 0;
      if(!mat.disable_collision)
        use |= Swim;
      if(!isHidden(i) && len >= 1e-4f && std::abs(normal.y) >= 0.45f * len)
        use |= Shore;
      if(normal.y > 0.f)
        use |= Below;
      if(ocean[m])
        use |= Ocean;
      if((use & (Swim | Shore)) != 0u) {
        surface.push_back(WaterShore::makeTri(a, b, c));
        uses.push_back(use);
        lookOf.push_back(firstLook + m);
        }
      }

    if(isHidden(i))
      continue;
    Tempest::Vec2 uv[3];
    if(i * 3u + 2u < p.feature_indices.size()) {
      const uint32_t f[3] = {p.feature_indices[i * 3u], p.feature_indices[i * 3u + 1u], p.feature_indices[i * 3u + 2u]};
      if(f[0] < mesh.features.size() && f[1] < mesh.features.size() && f[2] < mesh.features.size())
        for(size_t k = 0; k < 3; ++k)
          uv[k] = Tempest::Vec2(mesh.features[f[k]].texture.x, mesh.features[f[k]].texture.y);
      }
    const Tempest::Vec2 ani(mat.texture_anim_map_dir.x, mat.texture_anim_map_dir.y);
    const auto t = makeWaterTri(a, b, c, uv[0], uv[1], uv[2], ani, ocean[m], kinds[m] == Kind::Waterfall);
    lo[0] = std::min(lo[0], t.minX); hi[0] = std::max(hi[0], t.maxX);
    lo[1] = std::min(lo[1], t.minY); hi[1] = std::max(hi[1], t.maxY);
    lo[2] = std::min(lo[2], t.minZ); hi[2] = std::max(hi[2], t.maxZ);
    flow.push_back(t);
    }
  if(flow.size() == firstFlow)
    return;

  // Rocks, bridge piers and steep banks that cross the height band of this cell's water.
  for(size_t n = 0; n < count; ++n) {
    const size_t   i = polygon(n);
    const uint32_t m = p.material_indices[i];
    if(m >= kinds.size() || kinds[m] != Kind::Solid || isHidden(i))
      continue;
    ObstacleTri o;
    for(size_t k = 0; k < 3; ++k) {
      const auto v = corner(i, k);
      o.x[k] = v.x; o.y[k] = v.y; o.z[k] = v.z;
      }
    o.minX = std::min({o.x[0], o.x[1], o.x[2]}); o.maxX = std::max({o.x[0], o.x[1], o.x[2]});
    o.minY = std::min({o.y[0], o.y[1], o.y[2]}); o.maxY = std::max({o.y[0], o.y[1], o.y[2]});
    o.minZ = std::min({o.z[0], o.z[1], o.z[2]}); o.maxZ = std::max({o.z[0], o.z[1], o.z[2]});
    if(o.maxX < lo[0] || o.minX > hi[0] || o.maxZ < lo[2] || o.minZ > hi[2] ||
       o.maxY < lo[1] + 10.f || o.minY > hi[1] + 240.f)
      continue;
    obstacles.push_back(o);
    }
  }

std::shared_ptr<const WaterMap> WaterMap::load(std::string_view world, const ChunkTable& chunks,
                                               const asset::WorldMesh& landscape, const Cache& cache,
                                               std::span<const std::string_view> ungroupedGround) {
  using Clock = std::chrono::steady_clock;
  const auto started = Clock::now();
  std::shared_ptr<const WaterMap> map = read(cache);
  if(map == nullptr) {
    std::vector<Cell> cells;
    if(chunks.source && chunks.source->catalogue()) {
      cells.resize(chunks.entries.size());
      forEach(cells.size(), [&](size_t i) {
        WorldChunkMesh chunk;
        try {
          chunk = chunks.source->readLandscape(i, false);
          }
        catch(const std::exception&) {
          chunk = chunks.source->readLandscape(i, true);
          }
        cells[i].add(chunk.mesh, nullptr, ungroupedGround);
        });
      }
    else if(!chunks.entries.empty() && chunks.triangleChunks.size() == landscape.polygons.material_indices.size()) {
      const auto lists = chunkTriangleLists(landscape, chunks);
      cells.resize(lists.size());
      forEach(cells.size(), [&](size_t i) {
        const std::span<const uint32_t> list(lists[i]);
        cells[i].add(landscape, &list, ungroupedGround);
        });
      }
    else {
      cells.resize(1);
      cells[0].add(landscape, nullptr, ungroupedGround);
      }
    map = build(cells);
    map->save(cache);
    }
  const auto& s  = map->stats();
  const auto  ms = std::chrono::duration<double,std::milli>(Clock::now() - started).count();
  char line[320];
  std::snprintf(line, sizeof(line),
                "[water-map] %.*s %s: %zu triangles, shore %zu tiles in %zu blocks, flow %zu tiles in %zu blocks, "
                "bed %zu sheets, %zu bodies, %zu tiles in %zu blocks, %.1f MB, %.0f ms",
                int(world.size()), world.data(), s.cacheHit ? "cache" : "built", s.triangles,
                s.shoreTiles, s.shoreBlocks, s.flowTiles, s.flowBlocks, s.sheets, s.bodies, s.bedTiles, s.bedBlocks,
                double(s.bytes) / 1048576.0, ms);
  Tempest::Log::i(line);
  return map;
  }

std::shared_ptr<const WaterMap> WaterMap::build(std::span<const Cell> cells) {
  auto map = std::make_shared<WaterMap>();
  std::map<std::pair<std::array<char,64>, float>, uint32_t> looks;
  for(const auto& cell : cells) {
    map->surface.insert(map->surface.end(), cell.surface.begin(), cell.surface.end());
    for(size_t i = 0; i < cell.surface.size(); ++i) {
      const auto& look = cell.looks[cell.lookOf[i]];
      const auto [it, added] = looks.try_emplace({look.texture, look.waveCm}, uint32_t(map->materials.size()));
      if(added)
        map->materials.push_back(look);
      map->uses.push_back(cell.uses[i] | (it->second << LookShift));
      }
    }
  map->bakeShore(cells);
  map->bakeFlow(cells);
  map->bakeBed(cells);
  map->finish();
  return map;
  }

void WaterMap::bakeShore(std::span<const Cell> cells) {
  // A window is two tiles wide.
  std::map<TileKey, std::vector<WaterShore::Tri>> windows;
  constexpr float reach = WaterShore::MaxDistCm;
  for(const auto& cell : cells)
    for(size_t i = 0; i < cell.surface.size(); ++i) {
      if((cell.uses[i] & Shore) == 0u)
        continue;
      const auto& t = cell.surface[i];
      for(int32_t z = tileOf(t.minZ - reach, WaterShore::ExtentCm); z <= tileOf(t.maxZ + reach, WaterShore::ExtentCm); ++z)
        for(int32_t x = tileOf(t.minX - reach, WaterShore::ExtentCm); x <= tileOf(t.maxX + reach, WaterShore::ExtentCm); ++x)
          windows[{z, x}].push_back(t);
      }

  std::vector<std::pair<TileKey, const std::vector<WaterShore::Tri>*>> jobs;
  for(const auto& [key, tris] : windows)
    jobs.emplace_back(key, &tris);
  std::vector<std::vector<std::pair<TileKey, ShoreBlock>>> done(jobs.size());
  forEach(jobs.size(), [&](size_t n) {
    const auto [wz, wx] = jobs[n].first;
    std::vector<float> rg;
    if(!WaterShore::rasterize(*jobs[n].second, float(wx) * WaterShore::ExtentCm, float(wz) * WaterShore::ExtentCm, rg))
      return;
    for(int tz = 0; tz < 2; ++tz)
      for(int tx = 0; tx < 2; ++tx) {
        ShoreBlock block;
        bool       any = false;
        for(int z = 0; z < TileSize; ++z) {
          const float* row = rg.data() + (size_t(tz * TileSize + z) * size_t(WaterShore::GridSize) + size_t(tx * TileSize)) * 2u;
          std::copy_n(row, size_t(TileSize) * 2u, block.levelDist.data() + size_t(z) * size_t(TileSize) * 2u);
          for(int x = 0; x < TileSize; ++x)
            any |= row[x * 2 + 1] < WaterShore::EmptyDistCm;
          }
        if(any)
          done[n].emplace_back(TileKey{wz * 2 + tz, wx * 2 + tx}, block);
        }
    });

  BlockStore store(shoreBlocks);
  for(const auto& tiles : done)
    for(const auto& [key, block] : tiles)
      shoreTiles.push_back({key.second, key.first, store.add(block)});
  }

void WaterMap::bakeFlow(std::span<const Cell> cells) {
  using namespace RiverFlow;
  struct Window {
    std::vector<Tri>         water;
    std::vector<ObstacleTri> obstacles;
    };
  std::map<TileKey, Window> windows;
  constexpr float margin = float(FlowMargin) * FlowCellSizeCm;
  // Tiles whose rasteriser window the triangle can reach.
  const auto covered = [&](const auto& t, const auto& f) {
    for(int32_t z = tileOf(t.minZ - margin, FlowTileCm); z <= tileOf(t.maxZ + margin, FlowTileCm); ++z)
      for(int32_t x = tileOf(t.minX - margin, FlowTileCm); x <= tileOf(t.maxX + margin, FlowTileCm); ++x)
        f(TileKey{z, x});
    };
  for(const auto& cell : cells)
    for(const auto& t : cell.flow)
      covered(t, [&](TileKey key) { windows[key].water.push_back(t); });
  for(const auto& cell : cells)
    for(const auto& o : cell.obstacles)
      covered(o, [&](TileKey key) {
        if(const auto it = windows.find(key); it != windows.end())
          it->second.obstacles.push_back(o);
        });

  std::vector<std::pair<TileKey, const Window*>> jobs;
  for(const auto& [key, window] : windows)
    jobs.emplace_back(key, &window);
  std::vector<std::unique_ptr<FlowBlock>> done(jobs.size());
  forEach(jobs.size(), [&](size_t n) {
    const auto [tz, tx] = jobs[n].first;
    std::vector<uint8_t> rgba;
    std::vector<float>   heights;
    if(!rasterizeFlowField(jobs[n].second->water, jobs[n].second->obstacles, float(tx) * FlowTileCm - margin,
                           float(tz) * FlowTileCm - margin, rgba, heights))
      return;
    auto block = std::make_unique<FlowBlock>();
    bool any   = false;
    for(int z = 0; z < TileSize; ++z) {
      const size_t from = size_t(z + FlowMargin) * size_t(FlowGridSize) + size_t(FlowMargin);
      const size_t to   = size_t(z) * size_t(TileSize);
      std::copy_n(heights.data() + from, size_t(TileSize), block->waterY.data() + to);
      std::copy_n(rgba.data() + from * 4u, size_t(TileSize) * 4u, block->rgba.data() + to * 4u);
      for(int x = 0; x < TileSize; ++x)
        any |= heights[from + size_t(x)] > EmptyWaterY;
      }
    if(any)
      done[n] = std::move(block);
    });

  BlockStore store(flowBlocks);
  for(size_t n = 0; n < jobs.size(); ++n)
    if(done[n])
      flowTiles.push_back({jobs[n].first.second, jobs[n].first.first, store.add(*done[n])});
  }

void WaterMap::bakeBed(std::span<const Cell> cells) {
  std::vector<uint32_t> swim;
  for(size_t i = 0; i < surface.size(); ++i)
    if((uses[i] & (Swim | Shore)) == (Swim | Shore))
      swim.push_back(uint32_t(i));
  const auto groups = WaterBed::split(surface, swim);

  std::vector<WaterBed::Solid> solids;
  for(const auto& cell : cells)
    solids.insert(solids.end(), cell.solids.begin(), cell.solids.end());
  std::vector<WaterBed::Sheet> done(groups.size());
  std::vector<uint32_t>        mostly(groups.size(), 0u);
  forEach(groups.size(), [&](size_t n) {
    std::vector<WaterShore::Tri> water;
    std::vector<double> areas(materials.size(), 0.0);
    double most  = -1;
    bool   ocean = false;
    for(uint32_t id : groups[n]) {
      const auto& t = surface[id];
      water.push_back(t);
      ocean |= (uses[id] & Ocean) != 0u;
      double& area = areas[uses[id] >> LookShift];
      area += std::abs((double(t.x[1]) - double(t.x[0])) * (double(t.z[2]) - double(t.z[0])) -
                       (double(t.z[1]) - double(t.z[0])) * (double(t.x[2]) - double(t.x[0])));
      if(area > most) {
        most      = area;
        mostly[n] = uses[id] >> LookShift;
        }
      }
    for(uint32_t id : groups[n])
      if((uses[id] >> LookShift) != mostly[n])
        uses[id] |= Patch;
    done[n] = WaterBed::bake(water, solids, ocean);
    });

  BlockStore store(bedBlocks);
  for(size_t n = 0; n < done.size(); ++n) {
    const auto& sheet = done[n];
    const auto  id    = uint32_t(sheets.size());
    sheets.push_back({sheet.cellCm, sheet.area, uint32_t(bedTiles.size()), uint32_t(sheet.tiles.size()),
                      uint32_t(bodies.size()), uint32_t(sheet.bodies.size()), mostly[n]});
    for(const auto& tile : sheet.tiles)
      bedTiles.push_back({tile.x, tile.z, tile.base, store.add(tile.block)});
    for(auto body : sheet.bodies) {
      body.sheet = id;
      bodies.push_back(body);
      }
    }
  }

void WaterMap::finish() {
  const auto order = [](const Tile& a, const Tile& b) { return std::tie(a.z, a.x) < std::tie(b.z, b.x); };
  std::sort(shoreTiles.begin(), shoreTiles.end(), order);
  std::sort(flowTiles .begin(), flowTiles .end(), order);

  indexW = indexH = 0;
  if(!surface.empty()) {
    float lo[2] = { std::numeric_limits<float>::infinity(),  std::numeric_limits<float>::infinity()};
    float hi[2] = {-std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
    for(const auto& t : surface) {
      lo[0] = std::min(lo[0], t.minX); hi[0] = std::max(hi[0], t.maxX);
      lo[1] = std::min(lo[1], t.minZ); hi[1] = std::max(hi[1], t.maxZ);
      }
    indexX    = lo[0];
    indexZ    = lo[1];
    indexCell = std::max(800.f, std::max(hi[0] - lo[0], hi[1] - lo[1]) / 512.f); // 8 m, at most about 512 cells a side
    indexW    = int32_t((hi[0] - lo[0]) / indexCell) + 1;
    indexH    = int32_t((hi[1] - lo[1]) / indexCell) + 1;
    const size_t cells = size_t(indexW) * size_t(indexH);
    indexStart.assign(cells + 1u, 0u);
    indexTop.assign(cells, -std::numeric_limits<float>::infinity());
    const auto each = [&](const WaterShore::Tri& t, const auto& f) {
      const auto clampX = [&](float v) { return std::clamp(int32_t((v - indexX) / indexCell), 0, indexW - 1); };
      const auto clampZ = [&](float v) { return std::clamp(int32_t((v - indexZ) / indexCell), 0, indexH - 1); };
      for(int32_t z = clampZ(t.minZ); z <= clampZ(t.maxZ); ++z)
        for(int32_t x = clampX(t.minX); x <= clampX(t.maxX); ++x)
          f(size_t(z) * size_t(indexW) + size_t(x));
      };
    for(size_t i = 0; i < surface.size(); ++i) {
      const float top = std::max({surface[i].y[0], surface[i].y[1], surface[i].y[2]});
      each(surface[i], [&](size_t c) {
        ++indexStart[c + 1u];
        if((uses[i] & Swim) != 0u)
          indexTop[c] = std::max(indexTop[c], top);
        });
      }
    for(size_t c = 0; c < cells; ++c)
      indexStart[c + 1u] += indexStart[c];
    indexIds.resize(indexStart.back());
    auto next = indexStart;
    for(size_t i = 0; i < surface.size(); ++i)
      each(surface[i], [&](size_t c) { indexIds[next[c]++] = uint32_t(i); });
    }

  info.triangles   = surface.size();
  info.shoreTiles  = shoreTiles.size();
  info.shoreBlocks = shoreBlocks.size();
  info.flowTiles   = flowTiles.size();
  info.flowBlocks  = flowBlocks.size();
  info.sheets      = sheets.size();
  info.bodies      = bodies.size();
  info.bedTiles    = bedTiles.size();
  info.bedBlocks   = bedBlocks.size();
  info.bedBytes    = sheets.size() * sizeof(Sheet) + bodies.size() * sizeof(WaterBed::Body) +
                     bedTiles.size() * sizeof(BedTile) + bedBlocks.size() * sizeof(WaterBed::Block);
  info.bytes       = info.bedBytes + surface.size() * (sizeof(surface[0]) + sizeof(uses[0])) +
                     (shoreTiles.size() + flowTiles.size()) * sizeof(Tile) +
                     shoreBlocks.size() * sizeof(ShoreBlock) + flowBlocks.size() * sizeof(FlowBlock) +
                     (indexStart.size() + indexIds.size()) * sizeof(uint32_t) + indexTop.size() * sizeof(float);
  }

template<class F>
void WaterMap::visitCells(float minX, float maxX, float minZ, float maxZ, const F& f) const {
  if(indexW == 0)
    return;
  const float spanX = float(indexW) * indexCell, spanZ = float(indexH) * indexCell;
  if(!(maxX >= indexX && minX <= indexX + spanX && maxZ >= indexZ && minZ <= indexZ + spanZ))
    return;
  const auto cell = [&](float v, float origin, int32_t count) {
    return int32_t(std::clamp((v - origin) / indexCell, 0.f, float(count - 1)));
    };
  const int32_t x1 = cell(maxX, indexX, indexW), z1 = cell(maxZ, indexZ, indexH);
  for(int32_t z = cell(minZ, indexZ, indexH); z <= z1; ++z)
    for(int32_t x = cell(minX, indexX, indexW); x <= x1; ++x)
      f(size_t(z) * size_t(indexW) + size_t(x));
  }

template<class F>
void WaterMap::visit(float minX, float maxX, float minZ, float maxZ, const F& f) const {
  visitCells(minX, maxX, minZ, maxZ, [&](size_t c) {
    for(uint32_t i = indexStart[c]; i < indexStart[c + 1u]; ++i)
      f(indexIds[i]);
    });
  }

std::optional<float> WaterMap::above(float x, float z, float minY, float maxY, bool backfaces) const {
  std::optional<float> best;
  // A point on the border of two index cells can belong to a triangle listed only in the neighbour.
  visit(x - EdgeCm, x + EdgeCm, z - EdgeCm, z + EdgeCm, [&](uint32_t id) {
    const uint32_t use = uses[id];
    float y = 0.f;
    if((use & Swim) == 0u || ((use & Below) == 0u && !backfaces) || !surfaceAt(surface[id], x, z, y))
      return;
    if(y >= minY && y <= maxY && (!best || y < *best))
      best = y;
    });
  return best;
  }

bool WaterMap::mayMeet(float x, float z, float minY) const {
  bool found = false;
  visitCells(x - EdgeCm, x + EdgeCm, z - EdgeCm, z + EdgeCm, [&](size_t c) { found |= indexTop[c] >= minY; });
  return found;
  }

bool WaterMap::nearest(float x, float z, float maxDistCm, float& waterY, float& distCm) const {
  float bestDist = maxDistCm + 1.f, bestY = WaterShore::EmptyY;
  bool  found    = false;
  visit(x - maxDistCm, x + maxDistCm, z - maxDistCm, z + maxDistCm, [&](uint32_t id) {
    const auto& t = surface[id];
    if((uses[id] & Shore) == 0u || x < t.minX - maxDistCm || x > t.maxX + maxDistCm ||
       z < t.minZ - maxDistCm || z > t.maxZ + maxDistCm)
      return;
    float       y    = 0.f;
    const float dist = WaterShore::pointToTriDist2D(x, z, t, y);
    if(dist > maxDistCm)
      return;
    if(!found || dist + 0.25f < bestDist || (std::abs(dist - bestDist) <= 0.25f && y > bestY)) {
      bestDist = dist;
      bestY    = y;
      found    = true;
      }
    });
  if(!found)
    return false;
  waterY = bestY;
  distCm = bestDist;
  return true;
  }

const WaterMap::Tile* WaterMap::find(const std::vector<Tile>& tiles, int32_t x, int32_t z) {
  const auto it = std::lower_bound(tiles.begin(), tiles.end(), std::pair(z, x), [](const Tile& t, const auto& key) {
    return std::pair(t.z, t.x) < key;
    });
  return it != tiles.end() && it->x == x && it->z == z ? &*it : nullptr;
  }

float WaterMap::height(float x, float z) const {
  const int32_t cx = tileOf(x, RiverFlow::FlowCellSizeCm), cz = tileOf(z, RiverFlow::FlowCellSizeCm);
  const int32_t tx = floorDiv(cx, TileSize), tz = floorDiv(cz, TileSize);
  const auto*   t  = find(flowTiles, tx, tz);
  return t == nullptr ? RiverFlow::EmptyWaterY :
         flowBlocks[t->block].waterY[size_t(cz - tz * TileSize) * size_t(TileSize) + size_t(cx - tx * TileSize)];
  }

WaterMap::Current WaterMap::current(float x, float z) const {
  const int32_t cx = tileOf(x, RiverFlow::FlowCellSizeCm), cz = tileOf(z, RiverFlow::FlowCellSizeCm);
  const int32_t tx = floorDiv(cx, TileSize), tz = floorDiv(cz, TileSize);
  const auto*   t  = find(flowTiles, tx, tz);
  if(t == nullptr)
    return {};
  const auto* p = flowBlocks[t->block].rgba.data() +
                  (size_t(cz - tz * TileSize) * size_t(TileSize) + size_t(cx - tx * TileSize)) * 4u;
  return {RiverFlow::decodeVel(p[0]), RiverFlow::decodeVel(p[1]), float(p[2]) / 255.f, float(p[3]) / 255.f};
  }

std::optional<WaterMap::Ground> WaterMap::ground(float x, float z, float y) const {
  std::optional<Ground> best;
  float                 bestOff = std::numeric_limits<float>::infinity();
  for(const auto& sheet : sheets) {
    const int32_t cx = tileOf(x, sheet.cellCm), cz = tileOf(z, sheet.cellCm);
    const int32_t tx = floorDiv(cx, TileSize), tz = floorDiv(cz, TileSize);
    const auto first = bedTiles.begin() + sheet.firstTile, last = first + sheet.tiles;
    const auto t = std::lower_bound(first, last, std::pair(tz, tx), [](const BedTile& a, const auto& key) {
      return std::pair(a.z, a.x) < key;
      });
    if(t == last || t->x != tx || t->z != tz)
      continue;
    const auto& v = bedBlocks[t->block].cells[size_t(cz - tz * TileSize) * size_t(TileSize) + size_t(cx - tx * TileSize)];
    if(v.body == 0)
      continue;
    Ground g;
    g.body = sheet.firstBody + v.body - 1u;
    g.level = t->base + float(v.level) * WaterBed::HeightCm;
    if(v.bed != WaterBed::None)
      g.bed = t->base + float(v.bed) * WaterBed::HeightCm;
    g.shoreCm = float(v.shore);
    g.dirX    = float(v.dirX) / 127.f;
    g.dirZ    = float(v.dirZ) / 127.f;
    const float off = std::abs(g.level - y);
    if(!best || off < bestOff) {
      best    = g;
      bestOff = off;
      }
    }
  return best;
  }

namespace {

// Calls copy(tile, tile cell, window cell, count) for every row of every tile the window touches.
template<class Find, class Copy>
bool copyWindow(float originX, float originZ, float cellCm, int size, const Find& find, const Copy& copy) {
  constexpr int32_t tile = WaterMap::TileSize;
  const int32_t x0 = int32_t(std::lround(originX / cellCm)), z0 = int32_t(std::lround(originZ / cellCm));
  bool any = false;
  for(int32_t tz = floorDiv(z0, tile); tz <= floorDiv(z0 + size - 1, tile); ++tz)
    for(int32_t tx = floorDiv(x0, tile); tx <= floorDiv(x0 + size - 1, tile); ++tx) {
      const auto* t = find(tx, tz);
      if(t == nullptr)
        continue;
      const int32_t cx0 = std::max(x0, tx * tile), cx1 = std::min(x0 + size, (tx + 1) * tile);
      const int32_t cz0 = std::max(z0, tz * tile), cz1 = std::min(z0 + size, (tz + 1) * tile);
      for(int32_t z = cz0; z < cz1; ++z)
        any |= copy(*t, size_t(z - tz * tile) * size_t(tile) + size_t(cx0 - tx * tile),
                    size_t(z - z0) * size_t(size) + size_t(cx0 - x0), size_t(cx1 - cx0));
      }
  return any;
  }

} // namespace

bool WaterMap::shoreWindow(float originX, float originZ, std::vector<float>& rg32f) const {
  constexpr size_t N = size_t(WaterShore::GridSize) * size_t(WaterShore::GridSize);
  rg32f.resize(N * 2u);
  for(size_t i = 0; i < N; ++i) {
    rg32f[i * 2u + 0u] = WaterShore::EmptyY;
    rg32f[i * 2u + 1u] = WaterShore::EmptyDistCm;
    }
  return copyWindow(originX, originZ, WaterShore::CellSizeCm, WaterShore::GridSize,
    [&](int32_t x, int32_t z) { return find(shoreTiles, x, z); },
    [&](const Tile& t, size_t from, size_t to, size_t count) {
      const float* src = shoreBlocks[t.block].levelDist.data() + from * 2u;
      std::copy_n(src, count * 2u, rg32f.data() + to * 2u);
      bool any = false;
      for(size_t i = 0; i < count; ++i)
        any |= src[i * 2u + 1u] < WaterShore::EmptyDistCm;
      return any;
      });
  }

bool WaterMap::flowWindow(float originX, float originZ, std::vector<uint8_t>& rgba8, std::vector<float>& waterY) const {
  using namespace RiverFlow;
  constexpr size_t N = size_t(FlowGridSize) * size_t(FlowGridSize);
  waterY.assign(N, EmptyWaterY);
  rgba8.resize(N * 4u);
  const uint8_t still[4] = {encodeVel(0.f), encodeVel(0.f), 0u, 0u};
  for(size_t i = 0; i < N; ++i)
    std::copy_n(still, 4, rgba8.data() + i * 4u);
  return copyWindow(originX, originZ, FlowCellSizeCm, FlowGridSize,
    [&](int32_t x, int32_t z) { return find(flowTiles, x, z); },
    [&](const Tile& t, size_t from, size_t to, size_t count) {
      const auto& block = flowBlocks[t.block];
      std::copy_n(block.waterY.data() + from, count, waterY.data() + to);
      std::copy_n(block.rgba.data() + from * 4u, count * 4u, rgba8.data() + to * 4u);
      return std::any_of(block.waterY.begin() + std::ptrdiff_t(from), block.waterY.begin() + std::ptrdiff_t(from + count),
                         [](float y) { return y > EmptyWaterY; });
      });
  }

void WaterMap::columns(int32_t x0, int32_t z0, int32_t w, int32_t h, float cellCm, Column* out) const {
  constexpr float StillM2 = 400.f;                // smaller waters are no reservoirs
  constexpr float StillCm = 2.f, AroundCm = 400.f; // standing water: so flat this far around, and without a current.
  constexpr float StillSpeed = 0.3f;              // A lake and the river that leaves it are one body
  constexpr float OpenCm  = 300.f;                // from the shoreline
  constexpr float SeaBed  = 2000.f;               // below the level of a sea without ground
  // Too small to be a reservoir and yet running down: a spring. Nothing feeds it, so it keeps its water as the map has it.
  constexpr float SpringM2 = 10.f, SpringCm = 50.f;
  const size_t count = size_t(w) * size_t(h);
  std::fill_n(out, count, Column());
  std::vector<uint8_t> state(count, 0u); // 1: a bank, 2: water
  std::vector<float>   top(count, 0.f);

  for(const auto& sheet : sheets) {
    const auto first = bedTiles.begin() + sheet.firstTile, last = first + sheet.tiles;
    const BedTile* tile = nullptr;
    int32_t        tileX = 0, tileZ = 0;
    bool           looked = false;
    const auto cellAt = [&](int32_t cx, int32_t cz) -> const WaterBed::Cell* {
      const int32_t tx = floorDiv(cx, TileSize), tz = floorDiv(cz, TileSize);
      if(!looked || tx != tileX || tz != tileZ) {
        const auto t = std::lower_bound(first, last, std::pair(tz, tx), [](const BedTile& a, const auto& key) {
          return std::pair(a.z, a.x) < key;
          });
        tile   = t != last && t->x == tx && t->z == tz ? &*t : nullptr;
        tileX  = tx;
        tileZ  = tz;
        looked = true;
        }
      if(tile == nullptr)
        return nullptr;
      const auto& c = bedBlocks[tile->block].cells[size_t(cz - tz * TileSize) * size_t(TileSize) + size_t(cx - tx * TileSize)];
      return c.body != 0 ? &c : nullptr;
      };

    for(int32_t z = 0; z < h; ++z)
      for(int32_t x = 0; x < w; ++x) {
        const float   gx = (float(x0 + x) + 0.5f) * cellCm / sheet.cellCm - 0.5f;
        const float   gz = (float(z0 + z) + 0.5f) * cellCm / sheet.cellCm - 0.5f;
        const int32_t ix = int32_t(std::floor(gx)), iz = int32_t(std::floor(gz));
        const float   fx = gx - float(ix), fz = gz - float(iz);
        const int     own = (fx >= 0.5f ? 1 : 0) + (fz >= 0.5f ? 2 : 0); // the cell that holds this point
        if(cellAt(ix + (own & 1), iz + (own >> 1)) == nullptr)
          continue;
        float bed = 0.f, beds = 0.f, level = 0.f, wets = 0.f, ownLevel = 0.f, lowBank = std::numeric_limits<float>::infinity();
        const WaterBed::Cell* here = nullptr;
        for(int i = 0; i < 4; ++i) {
          const auto* c = cellAt(ix + (i & 1), iz + (i >> 1));
          if(c == nullptr)
            continue;
          const float k = ((i & 1) != 0 ? fx : 1.f - fx) * ((i >> 1) != 0 ? fz : 1.f - fz);
          const float l = tile->base + float(c->level) * WaterBed::HeightCm;
          const float g = c->bed != WaterBed::None ? tile->base + float(c->bed) * WaterBed::HeightCm : l - SeaBed;
          bed  += g * k;
          beds += k;
          if(c->shore > 0) {
            level += l * k;
            wets  += k;
            }
          else
            lowBank = std::min(lowBank, g);
          if(i == own) {
            here     = c;
            ownLevel = l;
            }
          }
        bed  /= beds;
        level = wets > 0.f ? level / wets : ownLevel;
        // Ground above the level cuts the water off between two cells. A rim does not, so there the cell decides.
        const bool wet = wets > 0.f && bed < level && (lowBank >= level || here->shore > 0);
        const auto at  = size_t(z) * size_t(w) + size_t(x);
        const float height = wet ? level : bed;
        const auto  kind   = uint8_t(wet ? 2 : 1);
        if(kind < state[at] || (kind == state[at] && height <= top[at]))
          continue;
        state[at] = kind;
        top[at]   = height;
        Column& o = out[at];
        o = Column();
        o.bed = bed * 0.01f;
        if(!wet)
          continue;
        o.depth = (level - bed) * 0.01f;
        o.look  = int32_t(sheet.look);
        o.body  = int32_t(sheet.firstBody + here->body) - 1;
        const auto v = current((float(x0 + x) + 0.5f) * cellCm, (float(z0 + z) + 0.5f) * cellCm);
        o.currentX = v.vx;
        o.currentZ = v.vz;
        const auto& water = bodies[sheet.firstBody + here->body - 1u];
        if(water.area >= SpringM2 && water.area < StillM2 && water.highest - water.lowest > SpringCm) {
          o.hold = -1.f;
          continue;
          }
        if(water.area < StillM2 || float(here->shore) < OpenCm ||
           std::hypot(v.vx, v.vz) >= StillSpeed)
          continue;
        const auto around = int32_t(AroundCm / sheet.cellCm);
        bool still = true;
        for(const auto& [sx, sz] : {std::pair(-around, 0), std::pair(around, 0), std::pair(0, -around), std::pair(0, around)}) {
          const auto* c = cellAt(ix + (own & 1) + sx, iz + (own >> 1) + sz);
          still = still && (c == nullptr || std::abs(tile->base + float(c->level) * WaterBed::HeightCm - ownLevel) <= StillCm);
          }
        o.hold = still ? 1.f : 0.f;
        }
    }

  // Parts of a sheet that have a material of their own.
  constexpr float NearM = 0.5f;
  const auto at = [&](int32_t cell) { return (float(cell) + 0.5f) * cellCm; };
  visit(at(x0), at(x0 + w - 1), at(z0), at(z0 + h - 1), [&](uint32_t id) {
    if((uses[id] & Patch) == 0u)
      return;
    const auto& t = surface[id];
    const auto  from = [&](float v, int32_t origin) { return std::max(int32_t(std::ceil(v / cellCm - 0.5f)) - origin, 0); };
    const auto  to   = [&](float v, int32_t origin, int32_t n) { return std::min(int32_t(std::floor(v / cellCm - 0.5f)) - origin, n - 1); };
    for(int32_t z = from(t.minZ, z0); z <= to(t.maxZ, z0, h); ++z)
      for(int32_t x = from(t.minX, x0); x <= to(t.maxX, x0, w); ++x) {
        Column& o = out[size_t(z) * size_t(w) + size_t(x)];
        float   y = 0.f;
        if(o.look >= 0 && surfaceAt(t, at(x0 + x), at(z0 + z), y) && std::abs(y * 0.01f - o.bed - o.depth) < NearM)
          o.look = int32_t(uses[id] >> LookShift);
        }
    });
  }

std::vector<std::pair<int32_t,int32_t>> WaterMap::flowing(float extentCm) const {
  constexpr float Still = 0.05f; // m/s, water_solver.comp has the same
  std::set<std::pair<int32_t,int32_t>> out;
  for(const auto& t : flowTiles) {
    const auto& block = flowBlocks[t.block];
    for(int32_t i = 0; i < int32_t(TileCells); ++i) {
      const auto* p = &block.rgba[size_t(i) * 4u];
      if(block.waterY[size_t(i)] <= RiverFlow::EmptyWaterY || std::hypot(RiverFlow::decodeVel(p[0]), RiverFlow::decodeVel(p[1])) <= Still)
        continue;
      out.emplace(tileOf((float(t.x * TileSize + i % TileSize) + 0.5f) * RiverFlow::FlowCellSizeCm, extentCm),
                  tileOf((float(t.z * TileSize + i / TileSize) + 0.5f) * RiverFlow::FlowCellSizeCm, extentCm));
      }
    }
  return {out.begin(), out.end()};
  }

bool WaterMap::hasWater(float originX, float originZ, float extentCm) const {
  for(const auto& sheet : sheets) {
    const int32_t tx0 = floorDiv(tileOf(originX, sheet.cellCm), TileSize), tx1 = floorDiv(tileOf(originX + extentCm, sheet.cellCm), TileSize);
    const int32_t tz0 = floorDiv(tileOf(originZ, sheet.cellCm), TileSize), tz1 = floorDiv(tileOf(originZ + extentCm, sheet.cellCm), TileSize);
    for(uint32_t i = sheet.firstTile; i < sheet.firstTile + sheet.tiles; ++i) {
      const auto& t = bedTiles[i];
      if(t.x < tx0 || t.x > tx1 || t.z < tz0 || t.z > tz1)
        continue;
      const auto& cells = bedBlocks[t.block].cells;
      for(size_t c = 0; c < cells.size(); ++c) {
        if(cells[c].shore <= 0 || cells[c].body == 0)
          continue;
        const float x = float(t.x * TileSize + int32_t(c % size_t(TileSize))) * sheet.cellCm;
        const float z = float(t.z * TileSize + int32_t(c / size_t(TileSize))) * sheet.cellCm;
        if(x >= originX && x < originX + extentCm && z >= originZ && z < originZ + extentCm)
          return true;
        }
      }
    }
  return false;
  }

std::shared_ptr<const WaterMap> WaterMap::read(const Cache& cache) {
  const auto file = cachePath(cache, ".water");
  std::error_code error;
  if(file.empty() || !fs::is_regular_file(file, error))
    return nullptr;
  try {
    const auto fail = [](const char* reason) { throw std::runtime_error(reason); };
    std::vector<uint8_t> bytes(size_t(fs::file_size(file)));
    std::ifstream in(file, std::ios::binary);
    if(bytes.size() < HeaderSize || !in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())))
      fail("truncated");
    if(std::memcmp(bytes.data(), Magic.data(), Magic.size()) != 0)
      fail("another format");
    const auto id = identity(cache, 0);
    if(std::memcmp(bytes.data() + IdentityAt, id.data(), 64) != 0)
      fail("another key");
    uint64_t checksum = 0, size[Sizes] = {};
    std::memcpy(&checksum, bytes.data() + ChecksumAt, 8);
    std::memcpy(size, bytes.data() + SizesAt, sizeof(size));
    constexpr uint64_t each[Sizes] = {sizeof(StoredTri), sizeof(Tile), sizeof(ShoreBlock), sizeof(Tile), sizeof(FlowBlock),
                                        sizeof(Sheet), sizeof(WaterBed::Body), sizeof(BedTile), sizeof(WaterBed::Block),
                                        sizeof(Look)};
    uint64_t expected = HeaderSize;
    for(size_t i = 0; i < Sizes; ++i) {
      if(size[i] > bytes.size() / each[i])
        fail("damaged sizes");
      expected += size[i] * each[i];
      }
    if(expected != bytes.size())
      fail("damaged sizes");
    if(CollisionCache::checksum(bytes.data() + HeaderSize, bytes.size() - HeaderSize) != checksum)
      fail("checksum mismatch");

    const uint8_t* at = bytes.data() + HeaderSize;
    const auto take = [&](auto& out, uint64_t count) {
      out.resize(size_t(count));
      if(count > 0)
        std::memcpy(out.data(), at, out.size() * sizeof(out[0]));
      at += out.size() * sizeof(out[0]);
      };
    auto map = std::make_shared<WaterMap>();
    std::vector<StoredTri> stored;
    take(stored,           size[0]);
    take(map->shoreTiles,  size[1]);
    take(map->shoreBlocks, size[2]);
    take(map->flowTiles,   size[3]);
    take(map->flowBlocks,  size[4]);
    take(map->sheets,      size[5]);
    take(map->bodies,      size[6]);
    take(map->bedTiles,    size[7]);
    take(map->bedBlocks,   size[8]);
    take(map->materials,   size[9]);
    for(const auto& t : map->shoreTiles)
      if(t.block >= map->shoreBlocks.size())
        fail("a tile names a missing block");
    for(const auto& t : map->flowTiles)
      if(t.block >= map->flowBlocks.size())
        fail("a tile names a missing block");
    for(const auto& t : map->bedTiles)
      if(t.block >= map->bedBlocks.size())
        fail("a tile names a missing block");
    for(const auto& s : map->sheets)
      if(uint64_t(s.firstTile) + s.tiles > map->bedTiles.size() || uint64_t(s.firstBody) + s.bodies > map->bodies.size())
        fail("a sheet names missing tiles");
    for(const auto& s : map->sheets)
      if(s.look >= map->materials.size())
        fail("a sheet names a missing material");
    map->surface.reserve(stored.size());
    map->uses.reserve(stored.size());
    for(const auto& t : stored) {
      if((t.uses >> LookShift) >= map->materials.size())
        fail("a triangle names a missing material");
      map->surface.push_back(WaterShore::makeTri({t.p[0], t.p[1], t.p[2]}, {t.p[3], t.p[4], t.p[5]}, {t.p[6], t.p[7], t.p[8]}));
      map->uses.push_back(t.uses);
      }
    map->finish();
    map->info.cacheHit = true;
    return map;
    }
  catch(const std::exception& e) {
    Tempest::Log::i("[water-map] ", file.filename().string(), ": ", e.what(), "; rebuilding");
    }
  return nullptr;
  }

void WaterMap::save(const Cache& cache) const {
  const auto file = cachePath(cache, ".water");
  if(file.empty())
    return;
  fs::path temporary = file;
  temporary += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
               std::to_string(std::random_device{}());
  try {
    std::vector<StoredTri> stored(surface.size());
    for(size_t i = 0; i < stored.size(); ++i) {
      const auto& t = surface[i];
      stored[i] = {{t.x[0], t.y[0], t.z[0], t.x[1], t.y[1], t.z[1], t.x[2], t.y[2], t.z[2]}, uses[i]};
      }
    std::vector<uint8_t> bytes(HeaderSize, uint8_t(0));
    const auto put = [&](const auto& data) {
      const auto* raw = reinterpret_cast<const uint8_t*>(data.data());
      bytes.insert(bytes.end(), raw, raw + data.size() * sizeof(data[0]));
      };
    put(stored);
    put(shoreTiles);
    put(shoreBlocks);
    put(flowTiles);
    put(flowBlocks);
    put(sheets);
    put(bodies);
    put(bedTiles);
    put(bedBlocks);
    put(materials);
    const auto     id       = identity(cache, 0);
    const uint64_t checksum = CollisionCache::checksum(bytes.data() + HeaderSize, bytes.size() - HeaderSize);
    const uint64_t size[Sizes] = {stored.size(), shoreTiles.size(), shoreBlocks.size(), flowTiles.size(), flowBlocks.size(),
                                  sheets.size(), bodies.size(), bedTiles.size(), bedBlocks.size(), materials.size()};
    std::memcpy(bytes.data(), Magic.data(), Magic.size());
    std::memcpy(bytes.data() + IdentityAt, id.data(), 64);
    std::memcpy(bytes.data() + ChecksumAt, &checksum, 8);
    std::memcpy(bytes.data() + SizesAt, size, sizeof(size));

    fs::create_directories(file.parent_path());
    {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    out.close();
    if(!out)
      throw std::runtime_error("cannot write the file");
    }
    fs::rename(temporary, file);
    }
  catch(const std::exception& e) {
    std::error_code ignored;
    fs::remove(temporary, ignored);
    Tempest::Log::e("[water-map] cache write failed: ", e.what());
    }
  }
