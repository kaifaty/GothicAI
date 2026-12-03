#include "elementalfield.h"

#include "savearchive.h"
#include <Tempest/Log>

#include <chrono>

namespace {

uint32_t hashCellStep(int32_t ix, int32_t iz, uint32_t step) {
  uint32_t h = uint32_t(ix) * 73856093u ^ uint32_t(iz) * 19349663u ^ (step * 83492791u);
  h ^= h >> 16u;
  h *= 0x7FEB352Du;
  h ^= h >> 15u;
  return h;
  }

} // namespace

int32_t ElementalField::worldToCell(float cm) {
  return int32_t(std::floor(cm / ElementalCfg::CellSizeCm));
  }

uint64_t ElementalField::packKey(int32_t ix, int32_t iz) {
  return (uint64_t(uint32_t(ix)) << 32u) | uint64_t(uint32_t(iz));
  }

void ElementalField::unpackKey(uint64_t key, int32_t& outIx, int32_t& outIz) {
  outIx = int32_t(uint32_t(key >> 32u));
  outIz = int32_t(uint32_t(key & 0xFFFFFFFFu));
  }

void ElementalField::addFire(const Tempest::Vec3& pos, float radiusCm, float intensity, float fuel) {
  if(!ElementalCfg::enabled())
    return;
  std::lock_guard<std::mutex> guard(sync);
  const float rad = std::clamp(radiusCm, 50.f, 2000.f);
  const float str = std::clamp(intensity, 0.05f, 1.f);
  const float fl  = std::clamp(fuel, 0.f, 1.f);

  const int32_t ix0 = worldToCell(pos.x - rad);
  const int32_t ix1 = worldToCell(pos.x + rad);
  const int32_t iz0 = worldToCell(pos.z - rad);
  const int32_t iz1 = worldToCell(pos.z + rad);

  for(int32_t iz = iz0; iz <= iz1; ++iz) {
    const float cz = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
    for(int32_t ix = ix0; ix <= ix1; ++ix) {
      const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
      const float d  = std::hypot(cx - pos.x, cz - pos.z);
      if(d > rad)
        continue;
      const float w   = 1.f - (d / rad) * (d / rad);
      const uint64_t k = packKey(ix, iz);
      auto it = cells.find(k);
      if(it == cells.end()) {
        if(cells.size() >= ElementalCfg::MaxCells)
          continue;
        it = cells.emplace(k, Cell{}).first;
        it->second.groundY = pos.y;
        }
      Cell& c   = it->second;
      c.temp    = std::max(c.temp, str * (0.45f + 0.55f * w));
      c.fuel    = std::max(c.fuel, fl * (0.40f + 0.60f * w));
      c.burn    = std::max(c.burn, str * w * 0.65f);
      c.updraft = std::max(c.updraft, str * w);
      c.frost   = std::max(0.f, c.frost - str * w * 0.65f);
      c.wet     = std::max(0.f, c.wet - str * w * 0.5f);
      c.groundY = pos.y;
      }
    }
  ++stateEpoch;
  }

void ElementalField::addFrost(const Tempest::Vec3& pos, float radiusCm, float intensity) {
  if(!ElementalCfg::enabled())
    return;
  std::lock_guard<std::mutex> guard(sync);
  const float rad = std::clamp(radiusCm, 50.f, 2000.f);
  const float str = std::clamp(intensity, 0.05f, 1.f);

  const int32_t ix0 = worldToCell(pos.x - rad);
  const int32_t ix1 = worldToCell(pos.x + rad);
  const int32_t iz0 = worldToCell(pos.z - rad);
  const int32_t iz1 = worldToCell(pos.z + rad);

  for(int32_t iz = iz0; iz <= iz1; ++iz) {
    const float cz = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
    for(int32_t ix = ix0; ix <= ix1; ++ix) {
      const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
      const float d  = std::hypot(cx - pos.x, cz - pos.z);
      if(d > rad)
        continue;
      const float w    = 1.f - (d / rad) * (d / rad);
      const uint64_t k = packKey(ix, iz);
      auto it = cells.find(k);
      if(it == cells.end()) {
        if(cells.size() >= ElementalCfg::MaxCells)
          continue;
        it = cells.emplace(k, Cell{}).first;
        it->second.groundY = pos.y;
        }
      Cell& c    = it->second;
      const float wetBoost = 1.f + 1.4f * c.wet;
      c.temp     = std::clamp(c.temp - str * (0.65f + 0.60f * w), -1.f, 1.f);
      c.frost    = std::min(1.f, c.frost + str * (0.45f + 0.55f * w) * wetBoost);
      c.updraft  = std::max(0.f, c.updraft - str * w * 0.5f);
      c.groundY  = pos.y;
      }
    }
  ++stateEpoch;
  }

void ElementalField::addWater(const Tempest::Vec3& pos, float radiusCm, float wetness) {
  if(!ElementalCfg::enabled())
    return;
  std::lock_guard<std::mutex> guard(sync);
  const float rad = std::clamp(radiusCm, 50.f, 2000.f);
  const float str = std::clamp(wetness, 0.05f, 1.f);

  const int32_t ix0 = worldToCell(pos.x - rad);
  const int32_t ix1 = worldToCell(pos.x + rad);
  const int32_t iz0 = worldToCell(pos.z - rad);
  const int32_t iz1 = worldToCell(pos.z + rad);

  for(int32_t iz = iz0; iz <= iz1; ++iz) {
    const float cz = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
    for(int32_t ix = ix0; ix <= ix1; ++ix) {
      const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
      const float d  = std::hypot(cx - pos.x, cz - pos.z);
      if(d > rad)
        continue;
      const float w    = 1.f - (d / rad) * (d / rad);
      const uint64_t k = packKey(ix, iz);
      auto it = cells.find(k);
      if(it == cells.end()) {
        if(cells.size() >= ElementalCfg::MaxCells)
          continue;
        it = cells.emplace(k, Cell{}).first;
        it->second.groundY = pos.y;
        }
      Cell& c   = it->second;
      c.wet     = std::min(1.f, c.wet + str * (0.50f + 0.50f * w));
      c.groundY = pos.y;
      }
    }
  ++stateEpoch;
  }

void ElementalField::setGlobalRain(float rainIntensity01) {
  std::lock_guard<std::mutex> guard(sync);
  globalRain = std::clamp(rainIntensity01, 0.f, 1.f);
  }

void ElementalField::clear() {
  std::lock_guard<std::mutex> guard(sync);
  if(!cells.empty()) {
    cells.clear();
    ++stateEpoch;
    }
  lastStats.activeCells  = 0u;
  lastStats.burningCells = 0u;
  lastStats.frozenCells  = 0u;
  lastStats.burnedCells  = 0u;
  lastStats.tickUs       = 0u;
  }

void ElementalField::tick(float dtSec, const Tempest::Vec3& windMs, std::vector<VfxEvent>* outVfx) {
  std::lock_guard<std::mutex> guard(sync);
  lastStats.enabled = ElementalCfg::enabled();
  if(!lastStats.enabled || cells.empty() || dtSec <= 0.f) {
    lastStats.activeCells  = uint32_t(cells.size());
    lastStats.burningCells = 0u;
    lastStats.frozenCells  = 0u;
    lastStats.burnedCells  = 0u;
    lastStats.tickUs       = 0u;
    return;
    }

  const auto  t0 = std::chrono::steady_clock::now();
  const float dt = std::clamp(dtSec, 0.f, 0.05f);
  ++stepCounter;

  const float windSpeed = std::hypot(windMs.x, windMs.z);
  const float windDx    = (windSpeed > 0.05f) ? (windMs.x / windSpeed) : 0.f;
  const float windDz    = (windSpeed > 0.05f) ? (windMs.z / windSpeed) : 0.f;
  const float windGain  = std::clamp(0.45f + windSpeed * 0.28f, 0.45f, 2.4f);

  struct HeatTransfer final {
    uint64_t key     = 0u;
    float    deltaT  = 0.f;
    float    groundY = 0.f;
    };
  std::vector<HeatTransfer> transfers;
  transfers.reserve(cells.size() * 2u);

  std::vector<uint64_t> toErase;
  uint32_t burningCnt = 0u;
  uint32_t frozenCnt  = 0u;
  uint32_t burnedCnt  = 0u;
  uint32_t vfxBudget  = 16u;

  static constexpr int32_t kOffX[8] = { 1, -1,  0,  0,  1,  1, -1, -1 };
  static constexpr int32_t kOffZ[8] = { 0,  0,  1, -1,  1, -1,  1, -1 };
  static constexpr float   kInvL[8] = { 1.f, 1.f, 1.f, 1.f, 0.7071f, 0.7071f, 0.7071f, 0.7071f };

  for(auto& [key, c] : cells) {
    int32_t ix = 0, iz = 0;
    unpackKey(key, ix, iz);
    const Tempest::Vec3 cellPos((float(ix) + 0.5f) * ElementalCfg::CellSizeCm,
                                c.groundY,
                                (float(iz) + 0.5f) * ElementalCfg::CellSizeCm);

    if(globalRain > 0.01f)
      c.wet = std::min(1.f, c.wet + globalRain * 0.25f * dt);

    bool spawnedSteam = false;

    // 1. Fire melts ice crust -> water + steam
    if(c.temp > 0.15f && c.frost > 0.01f) {
      const float dMelt = std::min(c.frost, c.temp * 0.85f * dt);
      c.frost -= dMelt;
      c.wet    = std::min(1.f, c.wet + dMelt * 0.85f);
      c.temp  -= dMelt * 0.65f;
      spawnedSteam = true;
      }

    // 2. Water / rain suppresses fire -> steam
    if(c.temp > 0.12f && c.wet > 0.05f) {
      const float dEvap = std::min(c.wet, c.temp * 0.55f * dt);
      c.wet  -= dEvap;
      c.temp  = std::max(0.f, c.temp - (0.35f + c.wet * 1.45f) * dt);
      spawnedSteam = true;
      }

    // 3. Active fire combustion + wind-driven spread
    if(c.temp > 0.25f && c.fuel > 0.01f && c.wet < 0.55f) {
      c.fuel    = std::max(0.f, c.fuel - 0.055f * c.temp * dt);
      c.temp    = std::min(1.f, c.temp + 0.22f * c.fuel * dt);
      c.burn    = std::min(1.f, c.burn + 0.42f * c.temp * dt);
      c.updraft = std::max(c.updraft, c.temp);

      if(c.temp > 0.42f && c.fuel > 0.10f && c.wet < 0.35f) {
        for(int n = 0; n < 8; ++n) {
          const float dx    = float(kOffX[n]) * kInvL[n];
          const float dz    = float(kOffZ[n]) * kInvL[n];
          const float align = dx * windDx + dz * windDz;
          // Strong directional fire spread along WorldWind: upwind 0.12x, crosswind 0.42x, downwind 1.65x
          const float dirBias = (windSpeed > 0.05f)
            ? std::clamp(0.42f + (align >= 0.f ? align * 1.23f : align * 0.30f), 0.12f, 1.65f)
            : 0.48f;
          const float dT = c.temp * 0.38f * dirBias * windGain * kInvL[n] * dt;
          if(dT > 0.0005f)
            transfers.push_back({packKey(ix + kOffX[n], iz + kOffZ[n]), dT, c.groundY});
          }
        }

      if(outVfx != nullptr && vfxBudget > 0u && (hashCellStep(ix, iz, stepCounter) & 7u) == 0u) {
        outVfx->push_back({VfxEvent::Kind::FireSparks, cellPos, c.temp});
        --vfxBudget;
        }
      } else if(c.temp > 0.f) {
      // Cooling when fuel exhausted or wet
      c.temp = std::max(0.f, c.temp - 0.35f * dt);
      }

    // 4. Frost / Ice accumulation (wet surfaces freeze 2.4x faster!)
    if(c.temp < -0.18f) {
      const float cold     = -c.temp;
      const float wetBoost = 1.f + 1.4f * c.wet;
      c.frost = std::min(1.f, c.frost + cold * 0.48f * wetBoost * dt);
      c.wet   = std::max(0.f, c.wet - cold * 0.25f * dt);
      // Cold slowly relaxes toward ambient
      c.temp  = std::min(0.f, c.temp + 0.08f * dt);

      if(outVfx != nullptr && vfxBudget > 0u && (hashCellStep(ix, iz, stepCounter) & 15u) == 0u) {
        outVfx->push_back({VfxEvent::Kind::FrostMist, cellPos, c.frost});
        --vfxBudget;
        }
      } else {
      if(c.temp < 0.f)
        c.temp = std::min(0.f, c.temp + 0.18f * dt);
      if(c.frost > 0.f)
        c.frost = std::max(0.f, c.frost - (0.025f + std::max(0.f, c.temp) * 0.35f) * dt);
      }

    if(spawnedSteam && outVfx != nullptr && vfxBudget > 0u && (hashCellStep(ix, iz, stepCounter) & 3u) == 0u) {
      outVfx->push_back({VfxEvent::Kind::Steam, cellPos, 0.85f});
      --vfxBudget;
      }

    // 5. Passive decay of updraft, burn scar (very slow), and wetness
    c.updraft = std::max(0.f, c.updraft - 1.8f * dt);
    if(c.temp <= 0.15f && c.burn > 0.f)
      c.burn = std::max(0.f, c.burn - 0.004f * dt);
    if(globalRain <= 0.01f && c.wet > 0.f)
      c.wet = std::max(0.f, c.wet - 0.035f * dt);

    if(c.temp > 0.20f)
      ++burningCnt;
    if(c.frost > 0.15f)
      ++frozenCnt;
    if(c.burn > 0.15f)
      ++burnedCnt;

    if(std::fabs(c.temp) < 0.004f && c.burn < 0.004f && c.frost < 0.004f &&
       c.wet < 0.004f && c.updraft < 0.004f)
      toErase.push_back(key);
    }

  // Apply wind-driven neighbor heat transfers
  for(const auto& tr : transfers) {
    auto it = cells.find(tr.key);
    if(it == cells.end()) {
      if(cells.size() >= ElementalCfg::MaxCells)
        continue;
      Cell nc;
      nc.fuel    = 0.85f; // default dry meadow / brush fuel
      nc.temp    = tr.deltaT;
      nc.groundY = tr.groundY;
      cells.emplace(tr.key, nc);
      } else {
      Cell& nc = it->second;
      if(nc.wet < 0.65f)
        nc.temp = std::min(1.f, nc.temp + tr.deltaT);
      }
    }

  for(uint64_t k : toErase)
    cells.erase(k);

  ++stateEpoch;
  lastStats.activeCells  = uint32_t(cells.size());
  lastStats.burningCells = burningCnt;
  lastStats.frozenCells  = frozenCnt;
  lastStats.burnedCells  = burnedCnt;
  lastStats.tickUs       = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now() - t0).count());
  }

ElementalField::Sample ElementalField::sample(const Tempest::Vec3& worldPos) const {
  std::lock_guard<std::mutex> guard(sync);
  Sample out;
  if(cells.empty())
    return out;

  const float fx = worldPos.x / ElementalCfg::CellSizeCm - 0.5f;
  const float fz = worldPos.z / ElementalCfg::CellSizeCm - 0.5f;
  const int32_t x0 = int32_t(std::floor(fx));
  const int32_t z0 = int32_t(std::floor(fz));
  const float tx = fx - float(x0);
  const float tz = fz - float(z0);

  const int32_t xs[2] = {x0, x0 + 1};
  const int32_t zs[2] = {z0, z0 + 1};
  const float   wx[2] = {1.f - tx, tx};
  const float   wz[2] = {1.f - tz, tz};

  for(int j = 0; j < 2; ++j) {
    for(int i = 0; i < 2; ++i) {
      const auto it = cells.find(packKey(xs[i], zs[j]));
      if(it == cells.end())
        continue;
      const float w = wx[i] * wz[j];
      const Cell& c = it->second;
      out.temp    += c.temp    * w;
      out.burn    += c.burn    * w;
      out.frost   += c.frost   * w;
      out.wet     += c.wet     * w;
      out.updraft += c.updraft * w;
      }
    }
  return out;
  }

bool ElementalField::isSlippery(const Tempest::Vec3& worldPos) const {
  return sample(worldPos).frost >= 0.45f;
  }

bool ElementalField::empty() const {
  std::lock_guard<std::mutex> guard(sync);
  return cells.empty();
  }

uint64_t ElementalField::epoch() const {
  std::lock_guard<std::mutex> guard(sync);
  return stateEpoch;
  }

void ElementalField::collectSnapshot(std::vector<CellSnapshot>& out) const {
  std::lock_guard<std::mutex> guard(sync);
  out.clear();
  out.reserve(cells.size());
  for(const auto& [key, c] : cells) {
    int32_t ix = 0, iz = 0;
    unpackKey(key, ix, iz);
    out.push_back({ix, iz, std::max(0.f, c.temp), c.burn, c.frost, c.updraft});
    }
  }

void ElementalField::collectFrozenCells(std::vector<FrozenCell>& out, float minFrost) const {
  std::lock_guard<std::mutex> guard(sync);
  out.clear();
  if(cells.empty())
    return;
  out.reserve(cells.size());
  for(const auto& [key, c] : cells) {
    if(c.frost < minFrost)
      continue;
    int32_t ix = 0, iz = 0;
    unpackKey(key, ix, iz);
    out.push_back({ix, iz, c.frost, c.groundY});
    }
  }

void ElementalField::collectFireLights(std::vector<FireLight>& out, float timeSec, uint32_t maxLights) const {
  std::lock_guard<std::mutex> guard(sync);
  out.clear();
  if(cells.empty() || maxLights == 0u)
    return;

  struct HotCell final {
    Tempest::Vec3 pos  = {};
    float         heat = 0.f;
    };
  std::vector<HotCell> hot;
  hot.reserve(cells.size());
  for(const auto& [key, c] : cells) {
    if(c.temp < 0.35f)
      continue;
    int32_t ix = 0, iz = 0;
    unpackKey(key, ix, iz);
    hot.push_back({Tempest::Vec3((float(ix) + 0.5f) * ElementalCfg::CellSizeCm,
                                 c.groundY,
                                 (float(iz) + 0.5f) * ElementalCfg::CellSizeCm),
                   std::clamp(c.temp, 0.f, 1.f)});
    }
  if(hot.empty())
    return;

  std::sort(hot.begin(), hot.end(), [](const HotCell& a, const HotCell& b) {
    return a.heat > b.heat;
    });

  struct Cluster final {
    Tempest::Vec3 seedPos = {};
    Tempest::Vec3 sumPos  = {};
    float         sumW    = 0.f;
    float         maxHeat = 0.f;
    uint32_t      count   = 0u;
    };
  constexpr float kClusterRadCm = 450.f;
  constexpr float kClusterRadSq = kClusterRadCm * kClusterRadCm;
  std::vector<Cluster> clusters;
  clusters.reserve(std::min<size_t>(maxLights, hot.size()));

  for(const auto& hc : hot) {
    Cluster* best = nullptr;
    float    bestD2 = kClusterRadSq;
    for(auto& cl : clusters) {
      const float dx = hc.pos.x - cl.seedPos.x;
      const float dz = hc.pos.z - cl.seedPos.z;
      const float d2 = dx * dx + dz * dz;
      if(d2 < bestD2) {
        bestD2 = d2;
        best   = &cl;
        }
      }
    if(best == nullptr) {
      if(clusters.size() >= maxLights)
        continue;
      clusters.push_back({hc.pos, hc.pos * hc.heat, hc.heat, hc.heat, 1u});
      } else {
      best->sumPos += hc.pos * hc.heat;
      best->sumW   += hc.heat;
      best->maxHeat = std::max(best->maxHeat, hc.heat);
      ++best->count;
      }
    }

  out.reserve(clusters.size());
  for(const auto& cl : clusters) {
    const Tempest::Vec3 centroid = cl.sumPos / std::max(cl.sumW, 1e-4f);
    const float phase   = std::fmod(std::fabs(centroid.x * 0.017f + centroid.z * 0.031f), 6.283185f);
    const float flicker = 0.84f
                        + 0.10f * std::sin(timeSec * 7.3f  + phase)
                        + 0.06f * std::sin(timeSec * 13.1f + phase * 2.1f);
    const float intensity = std::clamp(cl.maxHeat, 0.35f, 1.f) * flicker;
    const float spread    = std::sqrt(float(std::min<uint32_t>(cl.count, 24u)));
    const float rangeCm   = std::clamp(380.f + 105.f * spread * std::clamp(cl.maxHeat, 0.4f, 1.f), 380.f, 860.f);
    const Tempest::Vec3 color(1.00f * intensity, 0.46f * intensity, 0.12f * intensity);
    out.push_back({centroid + Tempest::Vec3(0.f, 68.f, 0.f), rangeCm, color, intensity});
    }
  }

ElementalField::Stats ElementalField::stats() const {
  std::lock_guard<std::mutex> guard(sync);
  Stats s   = lastStats;
  s.enabled = ElementalCfg::enabled();
  return s;
  }

void ElementalField::save(SaveArchive& fout) const {
  std::lock_guard<std::mutex> guard(sync);
  if(cells.empty())
    return;
  // Separate optional archive entry ("ELF1", schema 1): older saves without this entry load unchanged.
  fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
  fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(cells.size()));
  for(const auto& [key, c] : cells) {
    int32_t ix = 0, iz = 0;
    unpackKey(key, ix, iz);
    fout.write(ix, iz, c.temp, c.fuel, c.burn, c.frost, c.wet, c.updraft, c.groundY);
    }
  }

void ElementalField::load(SaveArchive& fin) {
  clear();
  if(!fin.setEntry("worlds/", fin.worldName(), "/elemental-field"))
    return;
  try {
    uint32_t magic = 0u, count = 0u;
    uint16_t schema = 0u;
    std::string worldName;
    fin.read(magic, schema, worldName, count);
    if(magic != 0x31464C45u || schema != 1u || worldName != fin.worldName() || count > ElementalCfg::MaxCells)
      return;

    std::unordered_map<uint64_t, Cell> loaded;
    loaded.reserve(count);
    uint32_t burningCnt = 0u;
    uint32_t frozenCnt  = 0u;
    uint32_t burnedCnt  = 0u;
    for(uint32_t i = 0; i < count; ++i) {
      int32_t ix = 0, iz = 0;
      Cell c;
      fin.read(ix, iz, c.temp, c.fuel, c.burn, c.frost, c.wet, c.updraft, c.groundY);
      if(!std::isfinite(c.temp) || !std::isfinite(c.fuel) || !std::isfinite(c.burn) ||
         !std::isfinite(c.frost) || !std::isfinite(c.wet) || !std::isfinite(c.updraft) ||
         !std::isfinite(c.groundY))
        continue;
      c.temp    = std::clamp(c.temp,    -1.f, 1.f);
      c.fuel    = std::clamp(c.fuel,     0.f, 1.f);
      c.burn    = std::clamp(c.burn,     0.f, 1.f);
      c.frost   = std::clamp(c.frost,    0.f, 1.f);
      c.wet     = std::clamp(c.wet,      0.f, 1.f);
      c.updraft = std::clamp(c.updraft,  0.f, 1.f);
      if(c.temp > 0.25f)  ++burningCnt;
      if(c.frost > 0.15f) ++frozenCnt;
      if(c.burn > 0.20f)  ++burnedCnt;
      loaded[packKey(ix, iz)] = c;
      }

    std::lock_guard<std::mutex> guard(sync);
    cells                  = std::move(loaded);
    lastStats.activeCells  = uint32_t(cells.size());
    lastStats.burningCells = burningCnt;
    lastStats.frozenCells  = frozenCnt;
    lastStats.burnedCells  = burnedCnt;
    lastStats.tickUs       = 0u;
    ++stateEpoch;
    }
  catch(const std::exception& e) {
    Tempest::Log::e("elemental field load: ", e.what());
    clear();
    }
  }
