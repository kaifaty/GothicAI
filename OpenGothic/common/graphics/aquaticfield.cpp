#include "aquaticfield.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <unordered_map>

#include "graphics/aquaticflora.h"
#include "graphics/waterfalls.h"
#include "graphics/watershore.h"
#include "resources.h"

namespace {

constexpr float kPi        = 3.14159265358979323846f;
constexpr float kTwoPi     = 2.f * kPi;
constexpr float kRadToDeg  = 180.f / kPi;
constexpr float kGoldenAng = 2.39996322972865332f;
constexpr float kCellSize  = 200.f; // 2.0 m spatial-hash grid cell

struct Rng final {
  uint64_t state = 0x9e3779b97f4a7c15ull;

  explicit Rng(uint64_t seed) {
    state = seed ^ 0x9e3779b97f4a7c15ull;
    if(state == 0u)
      state = 0x517cc1b727220a95ull;
    }

  uint64_t nextU64() {
    uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30u)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27u)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31u);
    }

  float next01() {
    return float((nextU64() >> 40u) & 0xFFFFFFu) / float(0x1000000u);
    }

  float range(float lo, float hi) {
    return lo + (hi - lo) * next01();
    }
  };

struct Disk final {
  float   x     = 0.f;
  float   z     = 0.f;
  float   r     = 0.f;
  uint8_t layer = 1u;
  };

class SpatialHash final {
  public:
    void insert(const Disk& d) {
      const size_t idx = disks.size();
      disks.push_back(d);
      const int ix0 = cellCoord(d.x - d.r);
      const int ix1 = cellCoord(d.x + d.r);
      const int iz0 = cellCoord(d.z - d.r);
      const int iz1 = cellCoord(d.z + d.r);
      for(int iz = iz0; iz <= iz1; ++iz)
        for(int ix = ix0; ix <= ix1; ++ix)
          cells[cellKey(ix, iz)].push_back(idx);
      }

    bool canPlace(float x, float z, float r, uint8_t layer) const {
      constexpr float maxGap = 16.f;
      const float queryPad   = r + maxGap;
      const int ix0 = cellCoord(x - queryPad);
      const int ix1 = cellCoord(x + queryPad);
      const int iz0 = cellCoord(z - queryPad);
      const int iz1 = cellCoord(z + queryPad);
      for(int iz = iz0; iz <= iz1; ++iz) {
        for(int ix = ix0; ix <= ix1; ++ix) {
          const auto it = cells.find(cellKey(ix, iz));
          if(it == cells.end())
            continue;
          for(size_t idx : it->second) {
            const Disk& d = disks[idx];
            const float gap = clearanceGap(layer, d.layer);
            const float minDist = r + d.r + gap;
            const float dx = x - d.x;
            const float dz = z - d.z;
            if(dx * dx + dz * dz < minDist * minDist)
              return false;
            }
          }
        }
      return true;
      }

  private:
    static int cellCoord(float v) {
      return int(std::floor(v / kCellSize));
      }

    static uint64_t cellKey(int ix, int iz) {
      return (uint64_t(uint32_t(ix)) << 32u) | uint64_t(uint32_t(iz));
      }

    static float clearanceGap(uint8_t candLayer, uint8_t existingLayer) {
      if(candLayer == 2u) {
        return existingLayer == 1u ? AquaticField::GapEmergentToObstacleCm
                                   : AquaticField::GapEmergentToEmergentCm;
        }
      if(existingLayer == 1u)
        return AquaticField::GapFloatingToObstacleCm;
      if(existingLayer == 2u)
        return AquaticField::GapFloatingToEmergentCm;
      return AquaticField::GapFloatingToFloatingCm;
      }

    std::vector<Disk>                                 disks;
    std::unordered_map<uint64_t, std::vector<size_t>> cells;
  };

uint64_t makeHabitatSeed(const Tempest::Vec3& pos, AquaticField::HabitatKind kind) {
  const int64_t qx = int64_t(std::llround(double(pos.x)));
  const int64_t qz = int64_t(std::llround(double(pos.z)));
  uint64_t h = uint64_t(qx) * 0x9e3779b97f4a7c15ull;
  h ^= uint64_t(qz) * 0xbf58476d1ce4e5b9ull;
  h ^= uint64_t(kind) * 0x94d049bb133111ebull;
  return h;
  }

float extractHorizontalScale(const Tempest::Matrix4x4& m) {
  const float sx = std::hypot(m.at(0, 0), m.at(0, 2));
  const float sz = std::hypot(m.at(2, 0), m.at(2, 2));
  const float avg = 0.5f * (sx + sz);
  if(!std::isfinite(avg) || avg < 0.1f)
    return 1.f;
  return std::clamp(avg, 0.5f, 2.2f);
  }

float extractYawRad(const Tempest::Matrix4x4& m) {
  return std::atan2(m.at(0, 2), m.at(0, 0));
  }

bool checkFloatingWaterAndBed(float x, float z, float reachCm, float fallbackY,
                              const AquaticField::WaterQueryFn& waterQuery,
                              const AquaticField::BedQueryFn& bedQuery,
                              bool regionHasWater,
                              float& outSeatY) {
  float waterY = fallbackY;
  float distCm = 0.f;
  const bool hasWater = waterQuery && waterQuery(x, z, 24.f, waterY, distCm);
  if(regionHasWater) {
    if(!hasWater || distCm > 1.f)
      return false;
    }

  if(bedQuery) {
    float bedY = 0.f;
    if(bedQuery(x, z, waterY, bedY) && bedY > waterY - 8.f)
      return false;
    }

  // Verify 4 cardinal rim points stay over water and clear of protruding rocks / steep banks.
  const float rimR = std::max(reachCm * 0.90f, 12.f);
  static constexpr float kDirs[4][2] = {{1.f, 0.f}, {-1.f, 0.f}, {0.f, 1.f}, {0.f, -1.f}};
  for(const auto& d : kDirs) {
    const float rx = x + d[0] * rimR;
    const float rz = z + d[1] * rimR;
    if(regionHasWater && waterQuery) {
      float rWy = 0.f, rDist = 0.f;
      if(!waterQuery(rx, rz, 12.f, rWy, rDist) || rDist > 3.5f)
        return false;
      }
    if(bedQuery) {
      float rBed = 0.f;
      if(bedQuery(rx, rz, waterY, rBed) && rBed > waterY - 3.f)
        return false;
      }
    }

  outSeatY = waterY + AquaticField::FloatingSeatOffsetCm;
  return true;
  }

} // namespace

AquaticField::~AquaticField() {
  clear();
  }

AquaticField::HabitatKind AquaticField::classifyHabitat(std::string_view visualName) {
  const std::string s = AquaticFlora::detail::toUpperStem(visualName);
  if(s == "NW_NATURE_WATERLILI_WHITE_32P")
    return HabitatKind::WhiteLilySmall;
  if(s == "NW_NATURE_WATERLILI_WHITE_64P")
    return HabitatKind::WhiteLilyLarge;
  if(s == "NW_NATURE_WATERLILI_RED_32P")
    return HabitatKind::RedLily;
  if(s == "NW_NATURE_WATERGRASS_02_100P")
    return HabitatKind::WaterGrassLarge;
  if(s == "NW_NATURE_WATERGRASS_56P")
    return HabitatKind::WaterGrassSmall;
  if(s == "OW_LOB_BUSH_REED_V1")
    return HabitatKind::CattailReed;
  if(s == "OW_LOB_BUSH_WATER_V1")
    return HabitatKind::WaterBush;
  return HabitatKind::None;
  }

bool AquaticField::isDuckweedVisual(std::string_view visualName) {
  const std::string s = AquaticFlora::detail::toUpperStem(visualName);
  return s == "NW_NATURE_DUCKWEED_72P" || s == "NW_NATURE_DUCKWEED_144P";
  }

float AquaticField::classifyObstacleRadius(std::string_view visualName) {
  const std::string s = AquaticFlora::detail::toUpperStem(visualName);
  if(s == "NW_NATURE_PLANT_02")
    return 122.f; // actual sword-iris reach 109 cm + 13 cm wind sway margin
  return 0.f;
  }

bool AquaticField::isEmergent(HabitatKind kind) {
  switch(kind) {
    case HabitatKind::WaterGrassLarge:
    case HabitatKind::WaterGrassSmall:
    case HabitatKind::CattailReed:
    case HabitatKind::WaterBush:
      return true;
    case HabitatKind::None:
    case HabitatKind::WhiteLilySmall:
    case HabitatKind::WhiteLilyLarge:
    case HabitatKind::RedLily:
      return false;
    }
  return false;
  }

float AquaticField::habitatRadiusCm(HabitatKind kind) {
  switch(kind) {
    case HabitatKind::WhiteLilySmall:  return 470.f;
    case HabitatKind::WhiteLilyLarge:  return 690.f;
    case HabitatKind::RedLily:         return 455.f;
    case HabitatKind::WaterGrassLarge: return 430.f;
    case HabitatKind::WaterGrassSmall: return 295.f;
    case HabitatKind::CattailReed:     return 340.f;
    case HabitatKind::WaterBush:       return 320.f;
    case HabitatKind::None:            return 0.f;
    }
  return 0.f;
  }

float AquaticField::speciesReachCm(Species sp) {
  // Exact upper bound of horizontal geometry reach at scale=1.0 (verified by aquatic_flora_content.py).
  switch(sp) {
    case Species::LilyPadA:      return 100.f;
    case Species::LilyPadB:      return 100.f;
    case Species::LilyPadC:      return 100.f;
    case Species::LotusWhite:    return 32.f;
    case Species::LotusRed:      return 32.f;
    case Species::LotusBudWhite: return 14.f;
    case Species::LotusBudRed:   return 14.f;
    case Species::SedgeTussock:  return 65.f;
    case Species::CattailClump:  return 68.f;
    case Species::WaterBush:     return 78.f;
    case Species::Count:         return 0.f;
    }
  return 0.f;
  }

const char* AquaticField::speciesMeshName(Species sp) {
  switch(sp) {
    case Species::LilyPadA:      return "OWN_AQ_LILYPAD_A.3DS";
    case Species::LilyPadB:      return "OWN_AQ_LILYPAD_B.3DS";
    case Species::LilyPadC:      return "OWN_AQ_LILYPAD_C.3DS";
    case Species::LotusWhite:    return "OWN_AQ_LOTUS_WHITE.3DS";
    case Species::LotusRed:      return "OWN_AQ_LOTUS_RED.3DS";
    case Species::LotusBudWhite: return "OWN_AQ_LOTUS_BUD_WHITE.3DS";
    case Species::LotusBudRed:   return "OWN_AQ_LOTUS_BUD_RED.3DS";
    case Species::SedgeTussock:  return "OWN_AQ_SEDGE_TUSSOCK.3DS";
    case Species::CattailClump:  return "OWN_AQ_CATTAIL_CLUMP.3DS";
    case Species::WaterBush:     return "OWN_AQ_WATER_BUSH.3DS";
    case Species::Count:         return "";
    }
  return "";
  }

bool AquaticField::envFieldEnabled() {
  const char* e = std::getenv("OPENGOTHIC_AQUATIC_FIELD");
  if(e == nullptr || e[0] == '\0')
    return true;
  bool on = true;
  if(AquaticFlora::parseBool(e, on))
    return on;
  return true;
  }

bool AquaticField::hasSingleSpeciesPack() {
  const auto files = Resources::meshReplacementFiles();
  static constexpr const char* kRequired[] = {
    "OWN_AQ_LILYPAD_A",
    "OWN_AQ_LILYPAD_B",
    "OWN_AQ_LILYPAD_C",
    "OWN_AQ_LOTUS_WHITE",
    "OWN_AQ_LOTUS_RED",
    "OWN_AQ_LOTUS_BUD_WHITE",
    "OWN_AQ_LOTUS_BUD_RED",
    "OWN_AQ_SEDGE_TUSSOCK",
    "OWN_AQ_CATTAIL_CLUMP",
    "OWN_AQ_WATER_BUSH",
    };
  for(const char* key : kRequired)
    if(files.find(key) == files.end())
      return false;
  return true;
  }

std::vector<AquaticField::Placement> AquaticField::plan(const std::vector<HabitatInput>& rawHabitats,
                                                        const std::vector<ObstacleInput>& obstacles,
                                                        const WaterQueryFn& waterQuery,
                                                        const BedQueryFn& bedQuery) {
  std::vector<Placement> out;
  if(rawHabitats.empty())
    return out;

  // Deterministic order independent of vob / chunk streaming order.
  std::vector<HabitatInput> sorted = rawHabitats;
  std::sort(sorted.begin(), sorted.end(), [](const HabitatInput& a, const HabitatInput& b) {
    const int64_t ax = int64_t(std::llround(double(a.pos.x)));
    const int64_t bx = int64_t(std::llround(double(b.pos.x)));
    if(ax != bx) return ax < bx;
    const int64_t az = int64_t(std::llround(double(a.pos.z)));
    const int64_t bz = int64_t(std::llround(double(b.pos.z)));
    if(az != bz) return az < bz;
    return uint8_t(a.kind) < uint8_t(b.kind);
    });

  // Pass 1: Hard obstacles (waterfall plunges + standalone NW_NATURE_PLANT_02 rosettes).
  SpatialHash hash;
  for(const auto& o : obstacles) {
    if(o.radiusCm <= 0.f)
      continue;
    hash.insert(Disk{o.x, o.z, o.radiusCm, o.layer});
    }

  // Pass 2: Emergent vertical clumps (sedge tussocks, cattail clumps, water bushes).
  // Placed before floating pads so floating pads naturally populate open water outside blade reach.
  for(const auto& h : sorted) {
    if(!isEmergent(h.kind))
      continue;

    Species sp = Species::SedgeTussock;
    int targetCount = 5;
    float sMin = 0.84f, sMax = 1.14f;
    switch(h.kind) {
      case HabitatKind::WaterGrassLarge:
        sp = Species::SedgeTussock;
        targetCount = 5;
        sMin = 0.84f; sMax = 1.12f;
        break;
      case HabitatKind::WaterGrassSmall:
        sp = Species::SedgeTussock;
        targetCount = 3;
        sMin = 0.80f; sMax = 1.06f;
        break;
      case HabitatKind::CattailReed:
        sp = Species::CattailClump;
        targetCount = 4;
        sMin = 0.86f; sMax = 1.12f;
        break;
      case HabitatKind::WaterBush:
        sp = Species::WaterBush;
        targetCount = 3;
        sMin = 0.84f; sMax = 1.10f;
        break;
      default:
        continue;
      }

    const float hRad = habitatRadiusCm(h.kind) * std::clamp(h.scale, 0.5f, 2.0f);
    Rng rng(h.seed != 0u ? h.seed : makeHabitatSeed(h.pos, h.kind));

    int placed = 0;
    const int maxAttempts = targetCount * 14;
    for(int attempt = 0; attempt < maxAttempts && placed < targetCount; ++attempt) {
      const float frac = (float(attempt) + 0.5f) / float(maxAttempts);
      const float ang  = h.yawRad + float(attempt) * kGoldenAng + rng.range(-0.35f, 0.35f);
      const float r    = hRad * std::sqrt(std::clamp(frac * 0.92f + rng.range(0.02f, 0.10f), 0.01f, 1.0f));
      const float cx   = h.pos.x + std::cos(ang) * r;
      const float cz   = h.pos.z + std::sin(ang) * r;
      const float sc   = rng.range(sMin, sMax);
      const float reach    = speciesReachCm(sp) * sc;
      const float reserved = reach + EmergentSwayMarginCm;

      if(!hash.canPlace(cx, cz, reserved, 2u))
        continue;

      float waterY = h.pos.y;
      float waterDist = 0.f;
      const bool hasWater = waterQuery && waterQuery(cx, cz, 280.f, waterY, waterDist);
      float bedY = h.pos.y;
      const bool hasBed = bedQuery && bedQuery(cx, cz, hasWater ? waterY : h.pos.y, bedY);

      if(hasWater && hasBed && bedY > waterY + 38.f)
        continue; // too high on a dry cliff / boulder

      float seatY = h.pos.y;
      if(hasWater) {
        if(waterDist <= 8.f && (!hasBed || bedY <= waterY))
          seatY = waterY - 2.f; // roots descend cleanly into lakebed; foliage emerges through meniscus
        else if(hasBed)
          seatY = std::min(bedY - 3.f, waterY + 32.f);
        else
          seatY = waterY - 2.f;
        } else if(hasBed) {
        seatY = bedY - 3.f;
        }

      hash.insert(Disk{cx, cz, reserved, 2u});
      Placement p;
      p.species    = sp;
      p.pos        = Tempest::Vec3(cx, seatY, cz);
      p.yawRad     = rng.range(0.f, kTwoPi);
      p.pitchRad   = rng.range(-0.045f, 0.045f);
      p.rollRad    = rng.range(-0.045f, 0.045f);
      p.scale      = sc;
      p.reachCm    = reach;
      p.reservedCm = reserved;
      p.layer      = 2u;
      out.push_back(p);
      ++placed;
      }
    }

  // Pass 3: Floating lotus blossoms, buds & sculpted lily pads.
  for(const auto& h : sorted) {
    if(isEmergent(h.kind) || h.kind == HabitatKind::None)
      continue;

    const bool isRed   = (h.kind == HabitatKind::RedLily);
    const bool isLarge = (h.kind == HabitatKind::WhiteLilyLarge);
    const int targetBlossoms = isLarge ? 7 : 4;
    const int targetBuds     = isLarge ? 3 : 2;
    const int targetPads     = isLarge ? 30 : 18;

    const float hRad = habitatRadiusCm(h.kind) * std::clamp(h.scale, 0.5f, 2.0f) * 1.06f;
    const float fallbackY = h.pos.y - 32.f;
    Rng rng(h.seed != 0u ? h.seed : makeHabitatSeed(h.pos, h.kind));

    // Determine whether this habitat sits in a region with loaded WaterShore geometry.
    float probeY = 0.f, probeDist = 0.f;
    const bool regionHasWater = waterQuery && waterQuery(h.pos.x, h.pos.z, hRad + 150.f, probeY, probeDist);

    // 3a. Open lotus blossoms (focal points, spaced generously apart).
    std::vector<Tempest::Vec3> blossomCenters;
    const Species blossomSp = isRed ? Species::LotusRed : Species::LotusWhite;
    const Species budSp     = isRed ? Species::LotusBudRed : Species::LotusBudWhite;

    int placedBlossoms = 0;
    for(int attempt = 0; attempt < targetBlossoms * 24 && placedBlossoms < targetBlossoms; ++attempt) {
      const float ang = h.yawRad + float(attempt) * kGoldenAng + rng.range(-0.4f, 0.4f);
      const float r   = hRad * 0.80f * std::sqrt(rng.range(0.04f, 1.0f));
      const float cx  = h.pos.x + std::cos(ang) * r;
      const float cz  = h.pos.z + std::sin(ang) * r;

      // Keep focal blossoms pleasantly spaced (~115 cm) so flowers form natural accents rather than a pile.
      bool tooCloseFlower = false;
      for(const auto& bc : blossomCenters) {
        const float dx = cx - bc.x;
        const float dz = cz - bc.z;
        if(dx * dx + dz * dz < 115.f * 115.f) {
          tooCloseFlower = true;
          break;
          }
        }
      if(tooCloseFlower)
        continue;

      const float sc       = rng.range(0.92f, 1.18f);
      const float reach    = speciesReachCm(blossomSp) * sc;
      const float reserved = reach + FloatingPadMarginCm;
      if(!hash.canPlace(cx, cz, reserved, 3u))
        continue;

      float seatY = 0.f;
      if(!checkFloatingWaterAndBed(cx, cz, reach, fallbackY, waterQuery, bedQuery, regionHasWater, seatY))
        continue;

      hash.insert(Disk{cx, cz, reserved, 3u});
      Placement p;
      p.species    = blossomSp;
      p.pos        = Tempest::Vec3(cx, seatY, cz);
      p.yawRad     = rng.range(0.f, kTwoPi);
      p.pitchRad   = rng.range(-0.025f, 0.025f);
      p.rollRad    = rng.range(-0.025f, 0.025f);
      p.scale      = sc;
      p.reachCm    = reach;
      p.reservedCm = reserved;
      p.layer      = 3u;
      out.push_back(p);
      blossomCenters.push_back(p.pos);
      ++placedBlossoms;
      }

    // 3b. Half-open lotus buds (often nestled near an open blossom).
    int placedBuds = 0;
    for(int attempt = 0; attempt < targetBuds * 24 && placedBuds < targetBuds; ++attempt) {
      float cx = 0.f, cz = 0.f;
      if(!blossomCenters.empty() && attempt < targetBuds * 12) {
        const auto& anchor = blossomCenters[size_t(attempt) % blossomCenters.size()];
        const float a = rng.range(0.f, kTwoPi);
        const float d = rng.range(64.f, 118.f);
        cx = anchor.x + std::cos(a) * d;
        cz = anchor.z + std::sin(a) * d;
        } else {
        const float a = rng.range(0.f, kTwoPi);
        const float r = hRad * 0.84f * std::sqrt(rng.range(0.05f, 1.0f));
        cx = h.pos.x + std::cos(a) * r;
        cz = h.pos.z + std::sin(a) * r;
        }

      const float sc       = rng.range(0.88f, 1.15f);
      const float reach    = speciesReachCm(budSp) * sc;
      const float reserved = reach + FloatingPadMarginCm;
      if(!hash.canPlace(cx, cz, reserved, 3u))
        continue;

      float seatY = 0.f;
      if(!checkFloatingWaterAndBed(cx, cz, reach, fallbackY, waterQuery, bedQuery, regionHasWater, seatY))
        continue;

      hash.insert(Disk{cx, cz, reserved, 3u});
      Placement p;
      p.species    = budSp;
      p.pos        = Tempest::Vec3(cx, seatY, cz);
      p.yawRad     = rng.range(0.f, kTwoPi);
      p.pitchRad   = rng.range(-0.04f, 0.04f);
      p.rollRad    = rng.range(-0.04f, 0.04f);
      p.scale      = sc;
      p.reachCm    = reach;
      p.reservedCm = reserved;
      p.layer      = 3u;
      out.push_back(p);
      ++placedBuds;
      }

    // 3c. Sculpted lily pads (large mature pads first, then medium & young pads filling organic pockets).
    static constexpr Species kPadVariants[3] = {Species::LilyPadA, Species::LilyPadB, Species::LilyPadC};
    int placedPads = 0;
    const int maxPadAttempts = targetPads * 22;
    for(int attempt = 0; attempt < maxPadAttempts && placedPads < targetPads; ++attempt) {
      const float progress = float(placedPads) / float(std::max(targetPads, 1));
      float sc = 0.56f;
      if(progress < 0.35f)
        sc = rng.range(0.60f, 0.76f); // mature hero pads
      else if(progress < 0.75f)
        sc = rng.range(0.46f, 0.62f); // mid-sized companion pads
      else
        sc = rng.range(0.35f, 0.48f); // young peripheral pads

      // Bias early pads closer to focal blossoms for natural lily-colony grouping, then spread across habitat.
      float cx = 0.f, cz = 0.f;
      if(!blossomCenters.empty() && attempt % 3 != 0) {
        const auto& anchor = blossomCenters[size_t(attempt) % blossomCenters.size()];
        const float a = rng.range(0.f, kTwoPi);
        const float d = rng.range(85.f, 260.f);
        cx = anchor.x + std::cos(a) * d;
        cz = anchor.z + std::sin(a) * d;
        } else {
        const float a = h.yawRad + float(attempt) * kGoldenAng + rng.range(-0.3f, 0.3f);
        const float r = hRad * std::sqrt(rng.range(0.02f, 1.0f));
        cx = h.pos.x + std::cos(a) * r;
        cz = h.pos.z + std::sin(a) * r;
        }

      // Stay inside the habitat's extended footprint so lilies don't drift into unrelated ponds.
      const float hx = cx - h.pos.x;
      const float hz = cz - h.pos.z;
      if(hx * hx + hz * hz > hRad * hRad)
        continue;

      const Species padSp  = kPadVariants[rng.nextU64() % 3u];
      const float reach    = speciesReachCm(padSp) * sc;
      const float reserved = reach + FloatingPadMarginCm;
      if(!hash.canPlace(cx, cz, reserved, 3u))
        continue;

      float seatY = 0.f;
      if(!checkFloatingWaterAndBed(cx, cz, reach, fallbackY, waterQuery, bedQuery, regionHasWater, seatY))
        continue;

      hash.insert(Disk{cx, cz, reserved, 3u});
      Placement p;
      p.species    = padSp;
      p.pos        = Tempest::Vec3(cx, seatY, cz);
      p.yawRad     = rng.range(0.f, kTwoPi);
      p.pitchRad   = rng.range(-0.02f, 0.02f);
      p.rollRad    = rng.range(-0.02f, 0.02f);
      p.scale      = sc;
      p.reachCm    = reach;
      p.reservedCm = reserved;
      p.layer      = 3u;
      out.push_back(p);
      ++placedPads;
      }
    }

  return out;
  }

bool AquaticField::adoptHabitat(const void* owner, std::string_view visualName, const Tempest::Matrix4x4& transform,
                                std::function<void(bool)> showOriginal) {
  const HabitatKind kind = classifyHabitat(visualName);
  if(kind == HabitatKind::None)
    return false;

  std::lock_guard<std::mutex> guard(sync);
  AdoptedHabitat h;
  h.owner          = owner;
  h.input.pos      = Tempest::Vec3(transform.at(3, 0), transform.at(3, 1), transform.at(3, 2));
  h.input.yawRad   = extractYawRad(transform);
  h.input.scale    = extractHorizontalScale(transform);
  h.input.kind     = kind;
  h.input.seed     = makeHabitatSeed(h.input.pos, kind);
  h.showOriginal   = std::move(showOriginal);
  h.originalVisible = true;
  habitats.push_back(std::move(h));
  ++dataEpoch;
  return true;
  }

void AquaticField::dropHabitat(const void* owner) {
  std::lock_guard<std::mutex> guard(sync);
  const auto it = std::remove_if(habitats.begin(), habitats.end(),
                                 [&](const AdoptedHabitat& h) { return h.owner == owner; });
  if(it == habitats.end())
    return;
  habitats.erase(it, habitats.end());
  ++dataEpoch;
  }

bool AquaticField::addObstacle(const void* owner, std::string_view visualName, const Tempest::Vec3& pos) {
  const float r = classifyObstacleRadius(visualName);
  if(r <= 0.f)
    return false;
  std::lock_guard<std::mutex> guard(sync);
  AdoptedObstacle o;
  o.owner          = owner;
  o.input.x        = pos.x;
  o.input.z        = pos.z;
  o.input.radiusCm = r;
  o.input.layer    = 1u;
  obstacles.push_back(o);
  ++dataEpoch;
  return true;
  }

void AquaticField::dropObstacle(const void* owner) {
  std::lock_guard<std::mutex> guard(sync);
  const auto it = std::remove_if(obstacles.begin(), obstacles.end(),
                                 [&](const AdoptedObstacle& o) { return o.owner == owner; });
  if(it == obstacles.end())
    return;
  obstacles.erase(it, obstacles.end());
  ++dataEpoch;
  }

bool AquaticField::adoptDuckweed(const void* owner, std::string_view visualName, const Tempest::Vec3& pos,
                                 std::function<void(bool, float)> setOverrideY) {
  if(!isDuckweedVisual(visualName))
    return false;
  std::lock_guard<std::mutex> guard(sync);
  AdoptedDuckweed dw;
  dw.owner        = owner;
  dw.pos          = pos;
  dw.setOverrideY = std::move(setOverrideY);
  duckweeds.push_back(std::move(dw));
  ++dataEpoch;
  return true;
  }

void AquaticField::dropDuckweed(const void* owner) {
  std::lock_guard<std::mutex> guard(sync);
  const auto it = std::remove_if(duckweeds.begin(), duckweeds.end(),
                                 [&](const AdoptedDuckweed& d) { return d.owner == owner; });
  if(it == duckweeds.end())
    return;
  duckweeds.erase(it, duckweeds.end());
  ++dataEpoch;
  }

void AquaticField::resetAllDuckweedY() {
  std::vector<std::function<void(bool, float)>> callbacks;
  {
    std::lock_guard<std::mutex> guard(sync);
    for(auto& d : duckweeds) {
      if(d.overridden) {
        d.overridden = false;
        if(d.setOverrideY)
          callbacks.push_back(d.setOverrideY);
        }
      }
  }
  for(const auto& cb : callbacks)
    cb(false, 0.f);
  }

void AquaticField::setAllOriginalsVisible(bool visible) {
  std::vector<std::function<void(bool)>> callbacks;
  {
    std::lock_guard<std::mutex> guard(sync);
    for(auto& h : habitats) {
      if(h.originalVisible != visible) {
        h.originalVisible = visible;
        if(h.showOriginal)
          callbacks.push_back(h.showOriginal);
        }
      }
  }
  for(const auto& cb : callbacks)
    cb(visible);
  }

void AquaticField::update(const WaterShore& shore, WaterfallSystem& waterfalls, MeshObjects& objGroup,
                          const BedQueryFn& bedQuery, bool aquaticEnabled) {
  if(Resources::isHeadless())
    return;

  if(!packChecked) {
    packAvailable = hasSingleSpeciesPack();
    packChecked   = true;
    }

  const bool active = aquaticEnabled && envFieldEnabled() && packAvailable;
  if(!active) {
    if(builtActive || !spawned.empty()) {
      spawned.clear();
      setAllOriginalsVisible(true);
      resetAllDuckweedY();
      builtActive  = false;
      builtGeomSig = 0u;
      }
    return;
    }

  uint64_t curEpoch = 0u;
  bool emptyWork = false;
  {
    std::lock_guard<std::mutex> guard(sync);
    curEpoch  = dataEpoch;
    emptyWork = habitats.empty() && duckweeds.empty();
  }

  if(emptyWork) {
    if(!spawned.empty())
      spawned.clear();
    builtEpoch  = curEpoch;
    builtActive = true;
    return;
    }

  const uint64_t shoreVer = shore.dataVersion();
  const uint64_t wfVer    = waterfalls.dataVersion();
  if(builtActive && builtEpoch == curEpoch && builtShoreVer == shoreVer && builtWfVer == wfVer)
    return;

  // Snapshot inputs under lock, then run planning & mesh creation lock-free on the main thread.
  std::vector<HabitatInput>  habInputs;
  std::vector<ObstacleInput> obsInputs;
  std::vector<Tempest::Vec3> dwPositions;
  {
    std::lock_guard<std::mutex> guard(sync);
    habInputs.reserve(habitats.size());
    for(const auto& h : habitats)
      habInputs.push_back(h.input);
    obsInputs.reserve(obstacles.size());
    for(const auto& o : obstacles)
      obsInputs.push_back(o.input);
    dwPositions.reserve(duckweeds.size());
    for(const auto& d : duckweeds)
      dwPositions.push_back(d.pos);
    curEpoch = dataEpoch;
  }

  const auto plunges = waterfalls.plungeCircles();
  for(const auto& pl : plunges) {
    if(pl.w > 1.f)
      obsInputs.push_back(ObstacleInput{pl.x, pl.z, pl.w, 1u});
    }

  // Gather union AABB of all habitats & duckweed mats to copy only relevant WaterShore triangles once.
  float minX =  std::numeric_limits<float>::infinity();
  float maxX = -std::numeric_limits<float>::infinity();
  float minZ =  std::numeric_limits<float>::infinity();
  float maxZ = -std::numeric_limits<float>::infinity();
  for(const auto& h : habInputs) {
    const float r = habitatRadiusCm(h.kind) * std::clamp(h.scale, 0.5f, 2.0f) + 400.f;
    minX = std::min(minX, h.pos.x - r);
    maxX = std::max(maxX, h.pos.x + r);
    minZ = std::min(minZ, h.pos.z - r);
    maxZ = std::max(maxZ, h.pos.z + r);
    }
  for(const auto& dp : dwPositions) {
    minX = std::min(minX, dp.x - 400.f);
    maxX = std::max(maxX, dp.x + 400.f);
    minZ = std::min(minZ, dp.z - 400.f);
    maxZ = std::max(maxZ, dp.z + 400.f);
    }

  std::vector<WaterShore::Tri> waterTris;
  if(std::isfinite(minX))
    shore.collectTris(minX, maxX, minZ, maxZ, waterTris);

  // Skip re-spawning when a distant chunk changed WaterShore/Waterfalls outside all aquatic AABBs.
  uint64_t geomSig = curEpoch * 0x9e3779b97f4a7c15ull ^ uint64_t(waterTris.size()) * 0xbf58476d1ce4e5b9ull
                     ^ uint64_t(plunges.size()) * 0x94d049bb133111ebull;
  for(const auto& t : waterTris)
    geomSig = (geomSig * 1099511628211ull) ^ uint64_t(std::llround(double(t.y[0]) * 10.0));
  if(builtActive && builtEpoch == curEpoch && builtGeomSig == geomSig) {
    builtShoreVer = shoreVer;
    builtWfVer    = wfVer;
    return;
    }

  // Seat every duckweed mat onto exact local WaterShore waterY + DuckweedSeatOffsetCm (strictly below lily pads!).
  {
    std::vector<std::pair<std::function<void(bool, float)>, float>> updates;
    {
      std::lock_guard<std::mutex> guard(sync);
      for(auto& d : duckweeds) {
        float wy = 0.f, wd = 0.f;
        const bool hasW = !waterTris.empty() && WaterShore::sampleFromTris(waterTris, d.pos.x, d.pos.z, 350.f, wy, wd);
        const float targetY = hasW ? (wy + DuckweedSeatOffsetCm) : (d.pos.y - 10.7f);
        if(!d.overridden || std::abs(d.appliedY - targetY) > 0.1f) {
          d.overridden = true;
          d.appliedY   = targetY;
          if(d.setOverrideY)
            updates.emplace_back(d.setOverrideY, targetY);
          }
        }
    }
    for(const auto& [cb, yVal] : updates)
      cb(true, yVal);
  }

  WaterQueryFn waterQuery;
  if(!waterTris.empty()) {
    waterQuery = [&waterTris](float x, float z, float maxDistCm, float& outWaterY, float& outDistCm) {
      return WaterShore::sampleFromTris(waterTris, x, z, maxDistCm, outWaterY, outDistCm);
      };
    }

  const auto placements = plan(habInputs, obsInputs, waterQuery, bedQuery);

  // Load each single-species ProtoMesh once (all already verified present in meshes.json).
  std::array<const ProtoMesh*, size_t(Species::Count)> protos{};
  for(size_t i = 0; i < size_t(Species::Count); ++i)
    protos[i] = Resources::loadMesh(speciesMeshName(static_cast<Species>(i)));

  // Hide legacy compound habitat vobs and materialize instanced single-species meshes.
  setAllOriginalsVisible(false);

  std::vector<MeshObjects::Mesh> nextSpawned;
  nextSpawned.reserve(placements.size());
  size_t emergentCount = 0u;
  size_t floatingCount = 0u;

  for(const auto& pl : placements) {
    const ProtoMesh* proto = protos[size_t(pl.species)];
    if(proto == nullptr)
      continue;

    MeshObjects::Mesh view(objGroup, *proto, 0, 0, 0, true);
    Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
    m.translate(pl.pos.x, pl.pos.y, pl.pos.z);
    m.rotateOY(pl.yawRad * kRadToDeg);
    if(std::abs(pl.pitchRad) > 1e-4f)
      m.rotateOX(pl.pitchRad * kRadToDeg);
    if(std::abs(pl.rollRad) > 1e-4f)
      m.rotateOZ(pl.rollRad * kRadToDeg);
    if(std::abs(pl.scale - 1.f) > 1e-4f)
      m.scale(pl.scale);

    view.setObjMatrix(m);
    view.setTextureCategory(Resources::TextureCategory::Static);
    view.setTexturePosition(pl.pos);
    nextSpawned.push_back(std::move(view));
    if(pl.layer == 2u)
      ++emergentCount;
    else
      ++floatingCount;
    }

  spawned       = std::move(nextSpawned);
  builtEpoch    = curEpoch;
  builtShoreVer = shoreVer;
  builtWfVer    = wfVer;
  builtGeomSig  = geomSig;
  builtActive   = true;

  Tempest::Log::i("aquatic-field: planned ", spawned.size(), " instances (", emergentCount, " emergent, ",
                  floatingCount, " floating) across ", habInputs.size(), " habitats");
  }

void AquaticField::clear() {
  spawned.clear();
  std::lock_guard<std::mutex> guard(sync);
  habitats.clear();
  obstacles.clear();
  duckweeds.clear();
  builtActive  = false;
  builtGeomSig = 0u;
  ++dataEpoch;
  }
