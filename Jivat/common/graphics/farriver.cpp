#include "farriver.h"
#include "resources.h"

#include "graphics/dynamic/frustrum.h"
#include "graphics/shaders.h"
#include "graphics/watermap.h"
#include "graphics/watersolver.h"

#include <Tempest/Device>
#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>

using namespace Tempest;

namespace {

constexpr int32_t N = FarRiver::TileCells;

// As in water_surface.comp.
constexpr float   Dry   = 1e-3f, FilmM = 0.03f, FallM = 0.5f, DropM = 0.4f;
constexpr int32_t Reach = 3; // cells under the bank

int16_t part(float v, float range) { return int16_t(std::lround(std::clamp(v / range, -1.f, 1.f) * 32767.f)); }

} // namespace

FarRiver::FarRiver() = default;

FarRiver::~FarRiver() {
  clear();
  }

void FarRiver::clear() {
  if(job.valid())
    (void)job.get();
  if(!gpu.isEmpty())
    Resources::recycle(std::move(gpu));
  tiles.clear();
  done = shown = false;
  }

void FarRiver::setWater(std::shared_ptr<const WaterMap> water, std::shared_ptr<const std::vector<float>> l, std::shared_ptr<const RiverStateLoad> rivers) {
  clear();
  map   = std::move(water);
  looks = std::move(l);
  state = std::move(rivers);
  }

void FarRiver::update(bool needed) {
  shown = false;
  if(none.isEmpty()) {
    const Header empty;
    none = Resources::device().ssbo(&empty, sizeof(empty));
    }
  if(!needed || map == nullptr || state == nullptr)
    return;
  if(!done && !job.valid()) {
    const auto* rivers = state->get();
    if(rivers == nullptr)
      return;
    job = std::async(std::launch::async, [map = map, looks = looks, state = state, rivers] { return bake(*map, *looks, *rivers); });
    }
  if(!done && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto baked = job.get();
    done  = true;
    tiles = std::move(baked.tiles);
    if(!tiles.empty())
      gpu = Resources::device().ssbo(baked.bytes);
    Log::i("[far-river] ", tiles.size(), " tiles, ", baked.bytes.size(), " bytes");
    }
  shown = done && !tiles.empty();
  }

FarRiver::Baked FarRiver::bake(const WaterMap& map, std::span<const float> looks, const RiverState& state) {
  Baked out;
  if(state.tiles().empty())
    return out;
  Header head;
  int32_t x1 = INT32_MIN, z1 = INT32_MIN;
  head.x = head.z = INT32_MAX;
  for(const auto& t : state.tiles()) {
    head.x = std::min(head.x, t.x);
    head.z = std::min(head.z, t.z);
    x1     = std::max(x1, t.x + 1);
    z1     = std::max(z1, t.z + 1);
    }
  head.w = x1 - head.x;
  head.h = z1 - head.z;
  const size_t table = (size_t(head.w) * size_t(head.h) + 3u) / 4u * 4u;
  head.first = uint32_t(sizeof(Header) / 4u + table);
  std::vector<uint32_t> numbers(table, 0u);
  out.bytes.resize(size_t(head.first) * 4u + state.tiles().size() * sizeof(Tile));

  // A cell of the tile with as many around it as the surface reads.
  constexpr int32_t Edge = Reach + 1, Side = N + 2 * Edge + 1;
  struct Column {
    float height = 0.f, map = 0.f, look = 0.f, bed = 0.f, depth = 0.f, vx = 0.f, vz = 0.f, foam = 0.f;
    bool  wet = false, mapped = false;
    };
  std::vector<WaterMap::Column> columns(size_t(Side) * size_t(Side));
  std::vector<Column>           cells(columns.size());
  const auto at = [&](int32_t x, int32_t z) -> Column& { return cells[size_t(z + Edge) * size_t(Side) + size_t(x + Edge)]; };

  for(size_t n = 0; n < state.tiles().size(); ++n) {
    const auto& from = state.tiles()[n];
    numbers[size_t(from.z - head.z) * size_t(head.w) + size_t(from.x - head.x)] = uint32_t(n + 1u);
    const int32_t x0 = from.x * N, z0 = from.z * N;
    map.columns(x0 - Edge, z0 - Edge, Side, Side, RiverState::CellCm, columns.data());
    for(int32_t z = -Edge; z <= N + Edge; ++z)
      for(int32_t x = -Edge; x <= N + Edge; ++x) {
        const auto& c = columns[size_t(z + Edge) * size_t(Side) + size_t(x + Edge)];
        Column      o;
        o.bed    = c.bed;
        o.look   = c.look < 0 ? 0.f : looks[size_t(c.look)];
        o.mapped = c.depth > Dry;
        o.map    = c.bed + c.depth;
        o.depth  = c.depth;
        o.vx     = c.currentX;
        o.vz     = c.currentZ;
        if(const auto* r = state.cell(x0 + x, z0 + z)) {
          o.depth = float(r->depth) * 0.001f;
          o.vx    = float(r->speedX) * 0.001f;
          o.vz    = float(r->speedZ) * 0.001f;
          o.foam  = float(r->foam) / 65535.f;
          }
        o.wet    = o.depth > Dry;
        o.height = o.bed + o.depth - 2.f * std::max(FilmM - o.depth, 0.f);
        at(x, z) = o;
        }

    Tile   tile;
    Bounds bounds = {from.x, from.z, 1e9f, -1e9f};
    tile.base = from.base;
    tile.x    = from.x;
    tile.z    = from.z;
    // Marks the squares that hold a cell and the one dx, dz further. Squares share the cells of their border.
    const auto fallsAt = [&](int32_t x, int32_t z, int32_t dx, int32_t dz) {
      for(int32_t sz = std::max(z + dz - 1, 0) / FallCells; sz <= std::min(z, N - 1) / FallCells; ++sz)
        for(int32_t sx = std::max(x + dx - 1, 0) / FallCells; sx <= std::min(x, N - 1) / FallCells; ++sx)
          tile.falls |= 1u << uint32_t(sz * (N / FallCells) + sx);
      };
    const auto level = [&](float m) { return int16_t(std::clamp(std::lround((m * 100.f - tile.base) / LevelCm), -32767l, 32767l)); };
    for(int32_t z = -1; z <= N; ++z)
      for(int32_t x = -1; x <= N; ++x) {
        const Column& here = at(x, z);
        Cell&         o    = tile.cells[size_t(z + 1) * size_t(Row) + size_t(x + 1)];
        float sum[3] = {}, count[3] = {}; // height, the map's height, wave
        bool  kept = here.look == WaterSolver::KeepsSheet;
        for(int32_t ring = 1; ring <= Reach && !kept; ++ring) {
          const bool levels = !here.wet && count[0] == 0.f, maps = !here.mapped && count[1] == 0.f;
          if(!levels && !maps && here.look != 0.f)
            break;
          for(int32_t dz = -ring; dz <= ring; ++dz)
            for(int32_t dx = -ring; dx <= ring; dx += std::abs(dz) == ring ? 1 : 2 * ring) {
              const Column& c = at(x + dx, z + dz);
              if(c.look == WaterSolver::KeepsSheet) {
                kept = kept || !here.wet || here.look == 0.f;
                continue;
                }
              if(levels && c.wet)    { sum[0] += c.height;     count[0] += 1.f; }
              if(maps   && c.mapped) { sum[1] += c.map;        count[1] += 1.f; }
              if(c.look > 0.f)       { sum[2] += c.look - 1.f; count[2] += 1.f; }
              }
          }
        for(int i = 0; i < 3; ++i)
          sum[i] /= std::max(count[i], 1.f);
        const float wave = here.look > 0.f ? here.look - 1.f : sum[2];
        o.wave = uint8_t(std::clamp(std::lround(wave), 0l, 255l));
        if(kept)
          continue;
        if(here.wet) {
          const auto slope = [&](const Column& behind, const Column& ahead) {
            const bool b = behind.wet && std::abs(here.height - behind.height) < FallM, a = ahead.wet && std::abs(ahead.height - here.height) < FallM;
            const float d = a && b ? 0.5f * (ahead.height - behind.height) : a ? ahead.height - here.height : b ? here.height - behind.height : 0.f;
            return part(d / (RiverState::CellCm * 0.01f), Range);
            };
          o.height = level(here.height);
          o.depth  = uint16_t(std::clamp(std::lround((here.height - here.bed) * 1000.f), 0l, 65535l));
          o.foam   = uint8_t(std::lround(here.foam * 255.f));
          o.slopeX = slope(at(x - 1, z), at(x + 1, z));
          o.slopeZ = slope(at(x, z - 1), at(x, z + 1));
          o.speedX = part(0.5f * (here.vx + at(x + 1, z).vx), Range);
          o.speedZ = part(0.5f * (here.vz + at(x, z + 1).vz), Range);
          }
        else if(count[0] > 0.f) {
          const float under = sum[0] > here.bed ? here.bed - 0.05f : sum[0];
          o.height = level(under);
          if(sum[0] - under > DropM)
            fallsAt(x, z, 0, 0);
          }
        if(here.mapped)
          o.map = level(here.map);
        else if(count[1] > 0.f)
          o.map = level(sum[1]);
        if(o.height != NoLevel) {
          const float h = tile.base + float(o.height) * LevelCm;
          bounds.low  = std::min(bounds.low,  h - 2.f * wave);
          bounds.high = std::max(bounds.high, h + 2.f * wave);
          }
        }
    // The surface may end only where the water drops between two cells or over a dry one. A steep river runs on.
    for(int32_t z = 0; z <= N; ++z)
      for(int32_t x = 0; x <= N; ++x)
        for(const auto& [dx, dz] : {std::pair(1, 0), std::pair(0, 1)}) {
          const Column &a = at(x, z), &b = at(x + dx, z + dz);
          if(x + dx > N || z + dz > N || !a.wet || !b.wet || std::abs(a.height - b.height) < DropM)
            continue;
          fallsAt(x, z, dx, dz);
          }
    out.tiles.push_back(bounds);
    std::memcpy(out.bytes.data() + size_t(head.first) * 4u + n * sizeof(Tile), &tile, sizeof(tile));
    }
  std::memcpy(out.bytes.data(), &head, sizeof(head));
  std::memcpy(out.bytes.data() + sizeof(head), numbers.data(), numbers.size() * 4u);
  return out;
  }

void FarRiver::draw(Encoder<CommandBuffer>& cmd, const Shaders& shaders, const Frustrum& view, bool window, int32_t windowX, int32_t windowZ) const {
  if(!shown)
    return;
  constexpr float   side   = float(N) * RiverState::CellCm;
  constexpr int32_t Window = WaterSolver::TileCount * WaterSolver::TileCells;
  struct {
    int32_t  windowX, windowZ, window;
    uint32_t tile;
    } push = {windowX, windowZ, window ? Window : 0, 0};
  cmd.setPipeline(shaders.waterFar);
  for(size_t i = 0; i < tiles.size(); ++i) {
    const auto& t = tiles[i];
    if(t.low > t.high)
      continue;
    const int32_t x = t.x * N, z = t.z * N;
    if(window && x >= windowX && z >= windowZ && x + N <= windowX + Window && z + N <= windowZ + Window)
      continue;
    const Vec3 low = {float(t.x) * side, t.low, float(t.z) * side};
    if(view.testBbox(low, Vec3(low.x + side + RiverState::CellCm, t.high, low.z + side + RiverState::CellCm)) == Frustrum::T_Invisible)
      continue;
    push.tile = uint32_t(i);
    cmd.setPushData(push);
    cmd.draw(nullptr, 0, size_t(N / QuadCells) * size_t(N / QuadCells) * 6u);
    }
  }
