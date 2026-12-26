#include "elementalfield.h"

#include "savearchive.h"
#include <Tempest/Log>

#include <chrono>
#include <string>

namespace {

uint32_t hashCellStep(int32_t ix, int32_t iz, uint32_t step) {
  uint32_t h = uint32_t(ix) * 73856093u ^ uint32_t(iz) * 19349663u ^ (step * 83492791u);
  h ^= h >> 16u;
  h *= 0x7FEB352Du;
  h ^= h >> 15u;
  return h;
  }

size_t prevPow2(size_t n) noexcept {
  if(n == 0u)
    return 0u;
  size_t p = 1u;
  while((p << 1u) <= n && (p << 1u) > p)
    p <<= 1u;
  return p;
  }

size_t nextPow2(size_t n) noexcept {
  size_t p = 1u;
  while(p < n && (p << 1u) > p)
    p <<= 1u;
  return p;
  }

} // namespace

uint64_t ElementalField::hashKey64(uint64_t k) noexcept {
  k ^= k >> 33u;
  k *= 0xff51afd7ed558ccdULL;
  k ^= k >> 33u;
  k *= 0xc4ceb9fe1a85ec53ULL;
  k ^= k >> 33u;
  return k;
  }

void ElementalField::rehash(size_t newBucketCount) {
  buckets.assign(newBucketCount, EmptySlot);
  entries.reserve(newBucketCount / 2u);
  const uint32_t mask = uint32_t(newBucketCount - 1u);
  for(uint32_t i = 0u, n = uint32_t(entries.size()); i < n; ++i) {
    uint32_t slot = uint32_t(hashKey64(entries[i].key)) & mask;
    while(buckets[slot] != EmptySlot)
      slot = (slot + 1u) & mask;
    buckets[slot] = i;
    }
  }

const ElementalField::Cell* ElementalField::findCell(uint64_t key) const noexcept {
  if(buckets.empty())
    return nullptr;
  const uint32_t mask = uint32_t(buckets.size() - 1u);
  uint32_t       slot = uint32_t(hashKey64(key)) & mask;
  while(true) {
    const uint32_t idx = buckets[slot];
    if(idx == EmptySlot)
      return nullptr;
    if(entries[idx].key == key)
      return &entries[idx].cell;
    slot = (slot + 1u) & mask;
    }
  }

ElementalField::Cell* ElementalField::findOrInsertCell(uint64_t key, bool& outInserted) {
  uint32_t slot = 0u;
  if(!buckets.empty()) {
    const uint32_t mask = uint32_t(buckets.size() - 1u);
    slot = uint32_t(hashKey64(key)) & mask;
    while(true) {
      const uint32_t idx = buckets[slot];
      if(idx == EmptySlot)
        break;
      if(entries[idx].key == key) {
        outInserted = false;
        return &entries[idx].cell;
        }
      slot = (slot + 1u) & mask;
      }
    }

  if(entries.size() >= size_t(ElementalCfg::MaxCells)) {
    outInserted = false;
    return nullptr;
    }

  constexpr size_t maxBuckets = size_t(ElementalCfg::MaxCells) * 2u;
  if(buckets.empty() || (entries.size() + 1u) * 2u > buckets.size()) {
    const size_t targetSize = buckets.empty()
      ? std::min<size_t>(maxBuckets, std::max<size_t>(64u, prevPow2(buckets.capacity())))
      : std::min<size_t>(maxBuckets, buckets.size() * 2u);
    rehash(targetSize);
    const uint32_t mask = uint32_t(buckets.size() - 1u);
    slot = uint32_t(hashKey64(key)) & mask;
    while(buckets[slot] != EmptySlot)
      slot = (slot + 1u) & mask;
    }

  const uint32_t newIdx = uint32_t(entries.size());
  entries.push_back(Entry{key, Cell{}});
  buckets[slot] = newIdx;
  outInserted   = true;
  return &entries.back().cell;
  }

bool ElementalField::eraseKey(uint64_t key) noexcept {
  if(buckets.empty())
    return false;
  const uint32_t mask = uint32_t(buckets.size() - 1u);
  uint32_t       slot = uint32_t(hashKey64(key)) & mask;
  while(true) {
    const uint32_t idx = buckets[slot];
    if(idx == EmptySlot)
      return false;
    if(entries[idx].key == key)
      break;
    slot = (slot + 1u) & mask;
    }

  const uint32_t deadIdx = buckets[slot];

  // Step 1: Knuth Algorithm R backward-shift on buckets (while entries still holds original keys)
  uint32_t hole = slot;
  uint32_t cur  = (hole + 1u) & mask;
  while(buckets[cur] != EmptySlot) {
    const uint32_t moveIdx = buckets[cur];
    const uint32_t home    = uint32_t(hashKey64(entries[moveIdx].key)) & mask;
    if(((hole - home) & mask) < ((cur - home) & mask)) {
      buckets[hole] = moveIdx;
      hole = cur;
      }
    cur = (cur + 1u) & mask;
    }
  buckets[hole] = EmptySlot;

  // Step 2: Dense swap-remove on entries & single bucket index fixup
  const uint32_t lastIdx = uint32_t(entries.size() - 1u);
  if(deadIdx != lastIdx) {
    entries[deadIdx] = entries[lastIdx];
    uint32_t s = uint32_t(hashKey64(entries[deadIdx].key)) & mask;
    while(buckets[s] != lastIdx)
      s = (s + 1u) & mask;
    buckets[s] = deadIdx;
    }
  entries.pop_back();
  if(entries.empty())
    buckets.clear();
  return true;
  }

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
  const float rad   = std::clamp(radiusCm, 50.f, 2000.f);
  const float radSq = rad * rad;
  const float str   = std::clamp(intensity, 0.05f, 1.f);
  const float fl    = std::clamp(fuel, 0.f, 1.f);

  const int32_t ix0 = worldToCell(pos.x - rad);
  const int32_t ix1 = worldToCell(pos.x + rad);
  const int32_t iz0 = worldToCell(pos.z - rad);
  const int32_t iz1 = worldToCell(pos.z + rad);

  for(int32_t iz = iz0; iz <= iz1; ++iz) {
    const float cz  = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
    const float dz  = cz - pos.z;
    const float dz2 = dz * dz;
    for(int32_t ix = ix0; ix <= ix1; ++ix) {
      const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
      const float dx = cx - pos.x;
      const float d2 = dx * dx + dz2;
      if(d2 > radSq)
        continue;
      const float d = std::sqrt(d2);
      if(d > rad)
        continue;
      const float    w        = 1.f - (d / rad) * (d / rad);
      const uint64_t k        = packKey(ix, iz);
      bool           inserted = false;
      Cell*          cp       = findOrInsertCell(k, inserted);
      if(cp == nullptr)
        continue;
      if(inserted)
        cp->groundY = pos.y;
      Cell& c   = *cp;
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
  const float rad   = std::clamp(radiusCm, 50.f, 2000.f);
  const float radSq = rad * rad;
  const float str   = std::clamp(intensity, 0.05f, 1.f);

  const int32_t ix0 = worldToCell(pos.x - rad);
  const int32_t ix1 = worldToCell(pos.x + rad);
  const int32_t iz0 = worldToCell(pos.z - rad);
  const int32_t iz1 = worldToCell(pos.z + rad);

  for(int32_t iz = iz0; iz <= iz1; ++iz) {
    const float cz  = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
    const float dz  = cz - pos.z;
    const float dz2 = dz * dz;
    for(int32_t ix = ix0; ix <= ix1; ++ix) {
      const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
      const float dx = cx - pos.x;
      const float d2 = dx * dx + dz2;
      if(d2 > radSq)
        continue;
      const float d = std::sqrt(d2);
      if(d > rad)
        continue;
      const float    w        = 1.f - (d / rad) * (d / rad);
      const uint64_t k        = packKey(ix, iz);
      bool           inserted = false;
      Cell*          cp       = findOrInsertCell(k, inserted);
      if(cp == nullptr)
        continue;
      if(inserted)
        cp->groundY = pos.y;
      Cell&       c        = *cp;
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
  const float rad   = std::clamp(radiusCm, 50.f, 2000.f);
  const float radSq = rad * rad;
  const float str   = std::clamp(wetness, 0.05f, 1.f);

  const int32_t ix0 = worldToCell(pos.x - rad);
  const int32_t ix1 = worldToCell(pos.x + rad);
  const int32_t iz0 = worldToCell(pos.z - rad);
  const int32_t iz1 = worldToCell(pos.z + rad);

  for(int32_t iz = iz0; iz <= iz1; ++iz) {
    const float cz  = (float(iz) + 0.5f) * ElementalCfg::CellSizeCm;
    const float dz  = cz - pos.z;
    const float dz2 = dz * dz;
    for(int32_t ix = ix0; ix <= ix1; ++ix) {
      const float cx = (float(ix) + 0.5f) * ElementalCfg::CellSizeCm;
      const float dx = cx - pos.x;
      const float d2 = dx * dx + dz2;
      if(d2 > radSq)
        continue;
      const float d = std::sqrt(d2);
      if(d > rad)
        continue;
      const float    w        = 1.f - (d / rad) * (d / rad);
      const uint64_t k        = packKey(ix, iz);
      bool           inserted = false;
      Cell*          cp       = findOrInsertCell(k, inserted);
      if(cp == nullptr)
        continue;
      if(inserted)
        cp->groundY = pos.y;
      Cell& c   = *cp;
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
  if(!entries.empty()) {
    entries.clear();
    buckets.clear();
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
  if(!lastStats.enabled || entries.empty() || dtSec <= 0.f) {
    lastStats.activeCells  = uint32_t(entries.size());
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

  scratchTransfers.clear();
  scratchTransfers.reserve(entries.size() * 2u);
  scratchToErase.clear();

  uint32_t burningCnt = 0u;
  uint32_t frozenCnt  = 0u;
  uint32_t burnedCnt  = 0u;
  uint32_t vfxBudget  = 16u;

  static constexpr int32_t kOffX[8] = { 1, -1,  0,  0,  1,  1, -1, -1 };
  static constexpr int32_t kOffZ[8] = { 0,  0,  1, -1,  1, -1,  1, -1 };
  static constexpr float   kInvL[8] = { 1.f, 1.f, 1.f, 1.f, 0.7071f, 0.7071f, 0.7071f, 0.7071f };

  for(Entry& e : entries) {
    const uint64_t key = e.key;
    Cell&          c   = e.cell;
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
            scratchTransfers.push_back({packKey(ix + kOffX[n], iz + kOffZ[n]), dT, c.groundY});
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
      scratchToErase.push_back(key);
    }

  // Apply wind-driven neighbor heat transfers
  for(const HeatTransfer& tr : scratchTransfers) {
    bool  inserted = false;
    Cell* cp       = findOrInsertCell(tr.key, inserted);
    if(cp == nullptr)
      continue;
    Cell& nc = *cp;
    if(inserted) {
      nc.fuel    = 0.85f; // default dry meadow / brush fuel
      nc.temp    = tr.deltaT;
      nc.groundY = tr.groundY;
      } else if(nc.wet < 0.65f) {
      nc.temp = std::min(1.f, nc.temp + tr.deltaT);
      }
    }

  for(uint64_t k : scratchToErase)
    eraseKey(k);

  ++stateEpoch;
  lastStats.activeCells  = uint32_t(entries.size());
  lastStats.burningCells = burningCnt;
  lastStats.frozenCells  = frozenCnt;
  lastStats.burnedCells  = burnedCnt;
  lastStats.tickUs       = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now() - t0).count());
  }

ElementalField::Sample ElementalField::sample(const Tempest::Vec3& worldPos) const {
  std::lock_guard<std::mutex> guard(sync);
  Sample out;
  if(entries.empty())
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
      const Cell* cp = findCell(packKey(xs[i], zs[j]));
      if(cp == nullptr)
        continue;
      const float w = wx[i] * wz[j];
      const Cell& c = *cp;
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
  return entries.empty();
  }

uint64_t ElementalField::epoch() const {
  std::lock_guard<std::mutex> guard(sync);
  return stateEpoch;
  }

void ElementalField::collectSnapshot(std::vector<CellSnapshot>& out) const {
  std::lock_guard<std::mutex> guard(sync);
  out.clear();
  if(entries.empty())
    return;
  out.reserve(entries.size());
  for(const Entry& e : entries) {
    int32_t ix = 0, iz = 0;
    unpackKey(e.key, ix, iz);
    out.push_back({ix, iz, std::max(0.f, e.cell.temp), e.cell.burn, e.cell.frost, e.cell.updraft});
    }
  }

void ElementalField::collectFrozenCells(std::vector<FrozenCell>& out, float minFrost) const {
  std::lock_guard<std::mutex> guard(sync);
  out.clear();
  if(entries.empty())
    return;
  out.reserve(entries.size());
  for(const Entry& e : entries) {
    if(e.cell.frost < minFrost)
      continue;
    int32_t ix = 0, iz = 0;
    unpackKey(e.key, ix, iz);
    out.push_back({ix, iz, e.cell.frost, e.cell.groundY});
    }
  }

bool ElementalField::boundsXZ(Tempest::Vec2& lo, Tempest::Vec2& hi) const {
  std::lock_guard<std::mutex> guard(sync);
  if(entries.empty())
    return false;
  int32_t x0 = INT32_MAX, z0 = INT32_MAX, x1 = INT32_MIN, z1 = INT32_MIN;
  for(const Entry& e : entries) {
    int32_t ix = 0, iz = 0;
    unpackKey(e.key, ix, iz);
    x0 = std::min(x0, ix); x1 = std::max(x1, ix);
    z0 = std::min(z0, iz); z1 = std::max(z1, iz);
    }
  lo = Tempest::Vec2(float(x0), float(z0)) * ElementalCfg::CellSizeCm;
  hi = Tempest::Vec2(float(x1) + 1.f, float(z1) + 1.f) * ElementalCfg::CellSizeCm;
  return true;
  }

void ElementalField::collectFireLights(std::vector<FireLight>& out, float timeSec, uint32_t maxLights) const {
  std::lock_guard<std::mutex> guard(sync);
  out.clear();
  if(entries.empty() || maxLights == 0u)
    return;

  scratchHot.clear();
  scratchHot.reserve(entries.size());
  for(const Entry& e : entries) {
    if(e.cell.temp < 0.35f)
      continue;
    int32_t ix = 0, iz = 0;
    unpackKey(e.key, ix, iz);
    scratchHot.push_back({Tempest::Vec3((float(ix) + 0.5f) * ElementalCfg::CellSizeCm,
                                        e.cell.groundY,
                                        (float(iz) + 0.5f) * ElementalCfg::CellSizeCm),
                          std::clamp(e.cell.temp, 0.f, 1.f)});
    }
  if(scratchHot.empty())
    return;

  std::sort(scratchHot.begin(), scratchHot.end(), [](const HotCell& a, const HotCell& b) {
    return a.heat > b.heat;
    });

  constexpr float kClusterRadCm = 450.f;
  constexpr float kClusterRadSq = kClusterRadCm * kClusterRadCm;
  scratchClusters.clear();
  scratchClusters.reserve(std::min<size_t>(size_t(maxLights), scratchHot.size()));

  for(const HotCell& hc : scratchHot) {
    Cluster* best   = nullptr;
    float    bestD2 = kClusterRadSq;
    for(Cluster& cl : scratchClusters) {
      const float dx = hc.pos.x - cl.seedPos.x;
      const float dz = hc.pos.z - cl.seedPos.z;
      const float d2 = dx * dx + dz * dz;
      if(d2 < bestD2) {
        bestD2 = d2;
        best   = &cl;
        }
      }
    if(best == nullptr) {
      if(scratchClusters.size() >= size_t(maxLights))
        continue;
      scratchClusters.push_back({hc.pos, hc.pos * hc.heat, hc.heat, hc.heat, 1u});
      } else {
      best->sumPos += hc.pos * hc.heat;
      best->sumW   += hc.heat;
      best->maxHeat = std::max(best->maxHeat, hc.heat);
      ++best->count;
      }
    }

  out.reserve(scratchClusters.size());
  for(const Cluster& cl : scratchClusters) {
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
  if(entries.empty())
    return;
  // Separate optional archive entry ("ELF1", schema 1): older saves without this entry load unchanged.
  fout.setEntry("worlds/", fout.worldName(), "/elemental-field");
  fout.write(uint32_t(0x31464C45u), uint16_t(1u), fout.worldName(), uint32_t(entries.size()));
  for(const Entry& e : entries) {
    int32_t ix = 0, iz = 0;
    unpackKey(e.key, ix, iz);
    const Cell& c = e.cell;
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

    std::vector<Entry> staged;
    if(count > 0u)
      staged.reserve(count);
    for(uint32_t i = 0u; i < count; ++i) {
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
      staged.push_back(Entry{packKey(ix, iz), c});
      }

    std::lock_guard<std::mutex> guard(sync);
    entries.clear();
    buckets.clear();
    if(staged.empty()) {
      lastStats.activeCells  = 0u;
      lastStats.burningCells = 0u;
      lastStats.frozenCells  = 0u;
      lastStats.burnedCells  = 0u;
      lastStats.tickUs       = 0u;
      ++stateEpoch;
      return;
      }

    constexpr size_t maxBuckets = size_t(ElementalCfg::MaxCells) * 2u;
    const size_t targetSize = std::min<size_t>(
        maxBuckets,
        std::max<size_t>(64u, std::max<size_t>(nextPow2(staged.size() * 2u), prevPow2(buckets.capacity()))));
    buckets.assign(targetSize, EmptySlot);
    entries.reserve(staged.size());

    const uint32_t mask = uint32_t(targetSize - 1u);
    for(const Entry& e : staged) {
      uint32_t slot = uint32_t(hashKey64(e.key)) & mask;
      while(true) {
        const uint32_t idx = buckets[slot];
        if(idx == EmptySlot) {
          buckets[slot] = uint32_t(entries.size());
          entries.push_back(e);
          break;
          }
        if(entries[idx].key == e.key) {
          entries[idx].cell = e.cell;
          break;
          }
        slot = (slot + 1u) & mask;
        }
      }

    uint32_t burningCnt = 0u;
    uint32_t frozenCnt  = 0u;
    uint32_t burnedCnt  = 0u;
    for(const Entry& e : entries) {
      if(e.cell.temp  > 0.25f) ++burningCnt;
      if(e.cell.frost > 0.15f) ++frozenCnt;
      if(e.cell.burn  > 0.20f) ++burnedCnt;
      }
    lastStats.activeCells  = uint32_t(entries.size());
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
