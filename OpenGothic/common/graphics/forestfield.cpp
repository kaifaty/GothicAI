#include "forestfield.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <unordered_map>

#include "graphics/aquaticflora.h"
#include "graphics/grass/grassflora.h"
#include "graphics/watershore.h"
#include "resources.h"

namespace {

constexpr float kPi        = 3.14159265358979323846f;
constexpr float kTwoPi     = 2.f * kPi;
constexpr float kRadToDeg  = 180.f / kPi;
constexpr float kGoldenAng = 2.39996322972865332f;
constexpr float kCellSize  = 240.f; // 2.4 m spatial-hash grid cell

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
      constexpr float maxGap = 14.f;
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
            const float gap     = clearanceGap(layer, d.layer);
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
        return existingLayer == 1u ? ForestField::GapBushToObstacleCm
                                   : ForestField::GapBushToBushCm;
        }
      if(existingLayer == 1u)
        return ForestField::GapGroundToObstacleCm;
      if(existingLayer == 2u)
        return ForestField::GapGroundToBushCm;
      return ForestField::GapGroundToGroundCm;
      }

    std::vector<Disk>                                 disks;
    std::unordered_map<uint64_t, std::vector<size_t>> cells;
  };

struct WaterTriGrid final {
  static constexpr float kCell = 800.f; // 8 m cells
  const std::vector<WaterShore::Tri>*               tris = nullptr;
  std::unordered_map<uint64_t, std::vector<size_t>> cells;

  void build(const std::vector<WaterShore::Tri>& src) {
    tris = &src;
    cells.clear();
    for(size_t i = 0; i < src.size(); ++i) {
      const auto& t = src[i];
      const int ix0 = cellCoord(t.minX);
      const int ix1 = cellCoord(t.maxX);
      const int iz0 = cellCoord(t.minZ);
      const int iz1 = cellCoord(t.maxZ);
      for(int iz = iz0; iz <= iz1; ++iz)
        for(int ix = ix0; ix <= ix1; ++ix)
          cells[cellKey(ix, iz)].push_back(i);
      }
    }

  bool sample(float x, float z, float maxDistCm, float& outWaterY, float& outDistCm) const {
    if(tris == nullptr || tris->empty())
      return false;
    const int ix0 = cellCoord(x - maxDistCm);
    const int ix1 = cellCoord(x + maxDistCm);
    const int iz0 = cellCoord(z - maxDistCm);
    const int iz1 = cellCoord(z + maxDistCm);
    float bestDist = maxDistCm + 1.f;
    float bestY    = 0.f;
    for(int iz = iz0; iz <= iz1; ++iz) {
      for(int ix = ix0; ix <= ix1; ++ix) {
        const auto it = cells.find(cellKey(ix, iz));
        if(it == cells.end())
          continue;
        for(size_t idx : it->second) {
          const auto& t = (*tris)[idx];
          if(x < t.minX - maxDistCm || x > t.maxX + maxDistCm ||
             z < t.minZ - maxDistCm || z > t.maxZ + maxDistCm)
            continue;
          float ty = 0.f;
          const float d = WaterShore::pointToTriDist2D(x, z, t, ty);
          if(d < bestDist) {
            bestDist = d;
            bestY    = ty;
            if(bestDist <= 0.01f) {
              outWaterY = bestY;
              outDistCm = 0.f;
              return true;
              }
            }
          }
        }
      }
    if(bestDist <= maxDistCm) {
      outWaterY = bestY;
      outDistCm = bestDist;
      return true;
      }
    return false;
    }

  static int cellCoord(float v) { return int(std::floor(v / kCell)); }
  static uint64_t cellKey(int ix, int iz) {
    return (uint64_t(uint32_t(ix)) << 32u) | uint64_t(uint32_t(iz));
    }
  };

uint64_t makeHabitatSeed(const Tempest::Vec3& pos, ForestField::HabitatKind kind) {
  const int64_t qx = int64_t(std::llround(double(pos.x)));
  const int64_t qz = int64_t(std::llround(double(pos.z)));
  uint64_t h = uint64_t(qx) * 0x9e3779b97f4a7c15ull;
  h ^= uint64_t(qz) * 0xbf58476d1ce4e5b9ull;
  h ^= uint64_t(kind) * 0x94d049bb133111ebull;
  return h;
  }

float extractHorizontalScale(const Tempest::Matrix4x4& m) {
  const float sx  = std::hypot(m.at(0, 0), m.at(0, 2));
  const float sz  = std::hypot(m.at(2, 0), m.at(2, 2));
  const float avg = 0.5f * (sx + sz);
  if(!std::isfinite(avg) || avg < 0.1f)
    return 1.f;
  return std::clamp(avg, 0.55f, 1.85f);
  }

float extractYawRad(const Tempest::Matrix4x4& m) {
  return std::atan2(m.at(0, 2), m.at(0, 0));
  }

bool sampleOrientedEllipse(const ForestField::HabitatInput& h, float rx, float rz,
                           int attempt, int maxAttempts, Rng& rng,
                           float& outX, float& outZ) {
  const float frac = (float(attempt) + 0.5f) / float(std::max(maxAttempts, 1));
  const float ang  = float(attempt) * kGoldenAng + rng.range(-0.38f, 0.38f);
  const float rad  = std::sqrt(std::clamp(frac * 0.94f + rng.range(0.01f, 0.08f), 0.01f, 1.0f));
  const float lx   = std::cos(ang) * rad * rx;
  const float lz   = std::sin(ang) * rad * rz;
  const float cy   = std::cos(h.yawRad);
  const float sy   = std::sin(h.yawRad);
  outX = h.pos.x + lx * cy - lz * sy;
  outZ = h.pos.z + lx * sy + lz * cy;
  return true;
  }

bool seatOnTerrain(float x, float z, float refY, float reachCm, bool isGround,
                   float slopeWeight, float maxTiltRad,
                   const ForestField::GroundQueryFn& groundQuery,
                   const ForestField::WaterQueryFn& waterQuery,
                   float& outY, float& outPitchRad, float& outRollRad) {
  float gy = refY;
  Tempest::Vec3 n(0.f, 1.f, 0.f);
  const float minNormalY = isGround ? 0.68f : ForestField::MinGroundNormalY;
  if(groundQuery) {
    if(!groundQuery(x, z, refY, gy, n))
      return false;
    if(n.y < minNormalY)
      return false;
    if(std::abs(gy - refY) > ForestField::MaxHeightJumpCm)
      return false;
    }

  if(waterQuery) {
    float wy = 0.f, wd = 0.f;
    if(waterQuery(x, z, 20.f, wy, wd) && wd <= 15.f && gy <= wy + 12.f)
      return false;
    }

  // Ground rosettes (ferns/herbs) lift slightly on slopes so uphill fronds never slice into the terrain
  // while their central root collar (-18 cm) stays firmly anchored underground.
  if(isGround)
    outY = gy + 2.f + reachCm * std::max(0.f, 1.f - n.y) * 0.28f;
  else
    outY = gy - 2.f;

  const float pitch = std::clamp(std::asin(std::clamp(n.z, -0.75f, 0.75f)) * slopeWeight, -maxTiltRad, maxTiltRad);
  const float roll  = std::clamp(-std::asin(std::clamp(n.x, -0.75f, 0.75f)) * slopeWeight, -maxTiltRad, maxTiltRad);
  outPitchRad = pitch;
  outRollRad  = roll;
  return true;
  }

int habitatPriority(ForestField::HabitatKind kind) {
  // Taller/larger archetypes place FIRST so a low foreground bush never kills an adjacent 4-5 m shrub.
  switch(kind) {
    case ForestField::HabitatKind::BushSapling:     return 100; // NW_NATURE_BUSH_25P (5.38 m tall!)
    case ForestField::HabitatKind::BushHedgerow:    return 90;  // NW_NATURE_LONG_BUSH_360P (4.23 m)
    case ForestField::HabitatKind::BushBelt:        return 85;  // NW_NATURE_BUSH_120P (4.23 m)
    case ForestField::HabitatKind::BushSprawling:   return 70;
    case ForestField::HabitatKind::BushDense:       return 60;  // NW_NATURE_BUSH_300P (1.47 m)
    case ForestField::HabitatKind::BushMedium:      return 55;
    case ForestField::HabitatKind::BushCompact:     return 50;
    case ForestField::HabitatKind::FernBracken:     return 45;  // NW_NATURE_FARN_BIG_01 (2.33 m)
    case ForestField::HabitatKind::FernCarpetLarge: return 40;
    case ForestField::HabitatKind::FernCarpet:      return 35;
    case ForestField::HabitatKind::FernCluster:     return 30;
    case ForestField::HabitatKind::FernSmall:       return 25;
    case ForestField::HabitatKind::FernCreeping:    return 20;
    case ForestField::HabitatKind::GrassGroup:      return 15;
    case ForestField::HabitatKind::None:            return 0;
    }
  return 0;
  }

ForestField::Species pickWoodySpecies(ForestField::HabitatKind kind, Rng& rng) {
  const float u = rng.next01();
  switch(kind) {
    case ForestField::HabitatKind::BushSapling:
      return ForestField::Species::BushSapling;
    case ForestField::HabitatKind::BushDense:
      return ForestField::Species::BushHazel;
    case ForestField::HabitatKind::BushSprawling:
      return u < 0.58f ? ForestField::Species::BushBramble : ForestField::Species::BushHazel;
    case ForestField::HabitatKind::BushCompact:
      return ForestField::Species::BushLow;
    case ForestField::HabitatKind::BushMedium:
      return u < 0.65f ? ForestField::Species::BushLow : ForestField::Species::BushHazel;
    case ForestField::HabitatKind::BushBelt:
      return u < 0.65f ? ForestField::Species::BushSapling : ForestField::Species::BushHazel;
    case ForestField::HabitatKind::BushHedgerow:
      if(u < 0.55f) return ForestField::Species::BushSapling;
      if(u < 0.90f) return ForestField::Species::BushHazel;
      return ForestField::Species::BushConifer;
    default:
      return ForestField::Species::BushHazel;
    }
  }

ForestField::Species pickGroundSpecies(ForestField::HabitatKind kind, Rng& rng) {
  const float u = rng.next01();
  switch(kind) {
    case ForestField::HabitatKind::FernSmall:
      return ForestField::Species::FernSmall;
    case ForestField::HabitatKind::FernBracken:
      return ForestField::Species::FernBracken;
    case ForestField::HabitatKind::FernCreeping:
      return ForestField::Species::FernCreeping;
    case ForestField::HabitatKind::FernCluster:
      return u < 0.78f ? ForestField::Species::FernWoodland : ForestField::Species::FernSmall;
    case ForestField::HabitatKind::FernCarpet:
    case ForestField::HabitatKind::FernCarpetLarge:
      if(u < 0.62f) return ForestField::Species::FernWoodland;
      if(u < 0.86f) return ForestField::Species::FernSmall;
      return ForestField::Species::FernBracken;
    case ForestField::HabitatKind::GrassGroup:
      if(u < 0.52f) return ForestField::Species::GrassTuftA;
      if(u < 0.92f) return ForestField::Species::GrassTuftB;
      return ForestField::Species::HerbClump;
    default:
      return ForestField::Species::FernWoodland;
    }
  }

} // namespace

ForestField::~ForestField() {
  clear();
  }

ForestField::HabitatKind ForestField::classifyHabitat(std::string_view visualName) {
  const std::string s = AquaticFlora::detail::toUpperStem(visualName);
  if(s == "NW_NATURE_LONG_BUSH_360P")
    return HabitatKind::BushHedgerow;
  if(s == "NW_NATURE_BUSH_120P")
    return HabitatKind::BushBelt;
  if(s == "NW_NATURE_BUSH_300P")
    return HabitatKind::BushDense;
  if(s == "NW_NATURE_BUSH_56P")
    return HabitatKind::BushMedium;
  if(s == "NW_NATURE_BUSH_60P" || s == "NW_NATURE_BUSH_01" ||
     s == "OW_LOB_BUSH_V5" || s == "OW_LOB_BUSH_V4")
    return HabitatKind::BushCompact;
  if(s == "NW_NATURE_BUSH_25P" || s == "OW_NATURE_BUSH_01")
    return HabitatKind::BushSapling;
  if(s == "OW_NATURE_BUSH_02" || s == "OW_LOB_BUSH_V7")
    return HabitatKind::BushSprawling;
  if(s == "NW_NATURE_FARNTEPPICH_306P")
    return HabitatKind::FernCarpet;
  if(s == "NW_NATURE_FARNTEPPICH_612P")
    return HabitatKind::FernCarpetLarge;
  if(s == "NW_NATURE_FARN_102P")
    return HabitatKind::FernCluster;
  if(s == "NW_NATURE_FARN_SMALL_102P")
    return HabitatKind::FernSmall;
  if(s == "NW_NATURE_FARN_BIG_01")
    return HabitatKind::FernBracken;
  if(s == "OW_LOB_BUSH_V8")
    return HabitatKind::FernCreeping;
  if(s == "NW_NATURE_GRASSGROUP_01")
    return HabitatKind::GrassGroup;
  return HabitatKind::None;
  }

float ForestField::classifyObstacleRadius(std::string_view visualName) {
  const std::string s = AquaticFlora::detail::toUpperStem(visualName);
  if(s.empty())
    return 0.f;
  if(s.find("BAUMSTAMM") != std::string::npos ||
     s.find("STAMM") != std::string::npos) {
    // Fallen logs are already excluded on top by floorRay + rayStatic cover check; keep a modest core disk
    // so forest ferns can still grow right beside the log instead of being pushed 2 m away.
    return 45.f;
    }
  if(s.find("TREE") != std::string::npos ||
     s.find("TANNE") != std::string::npos ||
     s.find("PALM") != std::string::npos) {
    if(s.find("STUMP") != std::string::npos)
      return 65.f;
    return 75.f;
    }
  if(s.find("BOULDER") != std::string::npos ||
     s.find("ROCK") != std::string::npos ||
     s.find("FELS") != std::string::npos ||
     s.find("STONE") != std::string::npos) {
    if(s.find("WALL") == std::string::npos && s.find("HOUSE") == std::string::npos)
      return 85.f;
    }
  return 0.f;
  }

bool ForestField::isWoodyHabitat(HabitatKind kind) {
  switch(kind) {
    case HabitatKind::BushHedgerow:
    case HabitatKind::BushBelt:
    case HabitatKind::BushDense:
    case HabitatKind::BushMedium:
    case HabitatKind::BushCompact:
    case HabitatKind::BushSapling:
    case HabitatKind::BushSprawling:
      return true;
    default:
      return false;
    }
  }

void ForestField::habitatExtentsCm(HabitatKind kind, float& outRx, float& outRz) {
  // Real 90%-tile outer half-extents of the original Gothic 2 meshes (cm).
  switch(kind) {
    case HabitatKind::BushHedgerow:    outRx = 230.f; outRz = 640.f; return; // NW_NATURE_LONG_BUSH_360P (4.62 x 12.77 m)
    case HabitatKind::BushBelt:        outRx = 135.f; outRz = 296.f; return; // NW_NATURE_BUSH_120P (2.70 x 5.93 m)
    case HabitatKind::BushDense:       outRx = 140.f; outRz = 140.f; return; // NW_NATURE_BUSH_300P (wide drooping mound)
    case HabitatKind::BushMedium:      outRx = 105.f; outRz = 140.f; return; // NW_NATURE_BUSH_56P (2.08 x 2.80 m)
    case HabitatKind::BushCompact:     outRx = 85.f;  outRz = 85.f;  return; // NW_NATURE_BUSH_60P/01, OW_LOB_V4/V5
    case HabitatKind::BushSapling:     outRx = 175.f; outRz = 160.f; return; // NW_NATURE_BUSH_25P (tall airy thicket)
    case HabitatKind::BushSprawling:   outRx = 210.f; outRz = 180.f; return; // OW_NATURE_BUSH_02, OW_LOB_BUSH_V7
    case HabitatKind::FernCarpet:      outRx = 385.f; outRz = 550.f; return; // NW_NATURE_FARNTEPPICH_306P (7.5 x 11.0 m)
    case HabitatKind::FernCarpetLarge: outRx = 365.f; outRz = 550.f; return; // NW_NATURE_FARNTEPPICH_612P (7.0 x 10.8 m)
    case HabitatKind::FernCluster:     outRx = 175.f; outRz = 175.f; return; // NW_NATURE_FARN_102P
    case HabitatKind::FernSmall:       outRx = 160.f; outRz = 160.f; return; // NW_NATURE_FARN_SMALL_102P
    case HabitatKind::FernBracken:     outRx = 200.f; outRz = 200.f; return; // NW_NATURE_FARN_BIG_01
    case HabitatKind::FernCreeping:    outRx = 145.f; outRz = 95.f;  return; // OW_LOB_BUSH_V8
    case HabitatKind::GrassGroup:      outRx = 315.f; outRz = 295.f; return; // NW_NATURE_GRASSGROUP_01 (6.5 x 6.2 m)
    case HabitatKind::None:            outRx = 0.f;   outRz = 0.f;   return;
    }
  outRx = 0.f;
  outRz = 0.f;
  }

float ForestField::speciesReachCm(Species sp) {
  switch(sp) {
    case Species::FernWoodland: return 148.f;
    case Species::FernSmall:    return 125.f;
    case Species::FernBracken:  return 165.f;
    case Species::FernCreeping: return 86.f;
    case Species::BushHazel:    return 145.f;
    case Species::BushLow:      return 100.f;
    case Species::BushBramble:  return 126.f;
    case Species::BushSapling:  return 155.f;
    case Species::BushConifer:  return 98.f;
    case Species::GrassTuftA:   return 80.f;
    case Species::GrassTuftB:   return 84.f;
    case Species::HerbClump:    return 62.f;
    case Species::Count:        return 0.f;
    }
  return 0.f;
  }

const char* ForestField::speciesMeshName(Species sp) {
  switch(sp) {
    case Species::FernWoodland: return "OWN_FF_FERN_WOODLAND.3DS";
    case Species::FernSmall:    return "OWN_FF_FERN_SMALL.3DS";
    case Species::FernBracken:  return "OWN_FF_FERN_BRACKEN.3DS";
    case Species::FernCreeping: return "OWN_FF_FERN_CREEPING.3DS";
    case Species::BushHazel:    return "OWN_FF_BUSH_HAZEL.3DS";
    case Species::BushLow:      return "OWN_FF_BUSH_LOW.3DS";
    case Species::BushBramble:  return "OWN_FF_BUSH_BRAMBLE.3DS";
    case Species::BushSapling:  return "OWN_FF_BUSH_SAPLING.3DS";
    case Species::BushConifer:  return "OWN_FF_BUSH_CONIFER.3DS";
    case Species::GrassTuftA:   return "OWN_FF_GRASS_TUFT_A.3DS";
    case Species::GrassTuftB:   return "OWN_FF_GRASS_TUFT_B.3DS";
    case Species::HerbClump:    return "OWN_FF_HERB_CLUMP.3DS";
    case Species::Count:        return "";
    }
  return "";
  }

bool ForestField::envFieldEnabled() {
  const char* e = std::getenv("OPENGOTHIC_FOREST_FIELD");
  if(e == nullptr || e[0] == '\0')
    return true;
  bool on = true;
  if(AquaticFlora::parseBool(e, on))
    return on;
  return true;
  }

bool ForestField::hasSingleSpeciesPack() {
  const auto files = Resources::meshReplacementFiles();
  static constexpr const char* kRequired[] = {
    "OWN_FF_FERN_WOODLAND",
    "OWN_FF_FERN_SMALL",
    "OWN_FF_FERN_BRACKEN",
    "OWN_FF_FERN_CREEPING",
    "OWN_FF_BUSH_HAZEL",
    "OWN_FF_BUSH_LOW",
    "OWN_FF_BUSH_BRAMBLE",
    "OWN_FF_BUSH_SAPLING",
    "OWN_FF_BUSH_CONIFER",
    "OWN_FF_GRASS_TUFT_A",
    "OWN_FF_GRASS_TUFT_B",
    "OWN_FF_HERB_CLUMP",
    };
  for(const char* key : kRequired)
    if(files.find(key) == files.end())
      return false;
  return true;
  }

std::vector<ForestField::Placement> ForestField::plan(const std::vector<HabitatInput>& rawHabitats,
                                                      const std::vector<ObstacleInput>& obstacles,
                                                      const GroundQueryFn& groundQuery,
                                                      const WaterQueryFn& waterQuery) {
  std::vector<Placement> out;
  if(rawHabitats.empty())
    return out;

  std::vector<HabitatInput> sorted = rawHabitats;
  std::sort(sorted.begin(), sorted.end(), [](const HabitatInput& a, const HabitatInput& b) {
    const int pa = habitatPriority(a.kind);
    const int pb = habitatPriority(b.kind);
    if(pa != pb) return pa > pb;
    const int64_t ax = int64_t(std::llround(double(a.pos.x)));
    const int64_t bx = int64_t(std::llround(double(b.pos.x)));
    if(ax != bx) return ax < bx;
    const int64_t az = int64_t(std::llround(double(a.pos.z)));
    const int64_t bz = int64_t(std::llround(double(b.pos.z)));
    if(az != bz) return az < bz;
    return uint8_t(a.kind) < uint8_t(b.kind);
    });

  // Pass 1: Hard obstacles (tree trunks & stumps).
  SpatialHash hash;
  for(const auto& o : obstacles) {
    if(o.radiusCm <= 0.f)
      continue;
    hash.insert(Disk{o.x, o.z, o.radiusCm, o.layer});
    }

  // Pass 2: Woody shrubs & saplings (1-to-1 size & footprint preservation).
  for(const auto& h : sorted) {
    if(!isWoodyHabitat(h.kind))
      continue;

    int targetShrubs = 1;
    bool isSingleBush = true;
    float baseScaleLo = 0.94f, baseScaleHi = 1.08f;
    switch(h.kind) {
      case HabitatKind::BushHedgerow:  targetShrubs = 6; isSingleBush = false; baseScaleLo = 0.95f; baseScaleHi = 1.12f; break;
      case HabitatKind::BushBelt:      targetShrubs = 3; isSingleBush = false; baseScaleLo = 0.95f; baseScaleHi = 1.10f; break;
      case HabitatKind::BushSprawling: targetShrubs = 2; isSingleBush = false; baseScaleLo = 0.94f; baseScaleHi = 1.10f; break;
      case HabitatKind::BushDense:     targetShrubs = 1; isSingleBush = true;  baseScaleLo = 0.95f; baseScaleHi = 1.08f; break;
      case HabitatKind::BushMedium:    targetShrubs = 1; isSingleBush = true;  baseScaleLo = 0.96f; baseScaleHi = 1.10f; break;
      case HabitatKind::BushSapling:   targetShrubs = 1; isSingleBush = true;  baseScaleLo = 1.12f; baseScaleHi = 1.24f; break;
      case HabitatKind::BushCompact:   targetShrubs = 1; isSingleBush = true;  baseScaleLo = 0.90f; baseScaleHi = 1.05f; break;
      default: continue;
      }

    float rx = 0.f, rz = 0.f;
    habitatExtentsCm(h.kind, rx, rz);
    const float scMul = std::clamp(h.scale, 0.55f, 1.85f);
    rx *= scMul;
    rz *= scMul;

    Rng rng(h.seed != 0u ? h.seed : makeHabitatSeed(h.pos, h.kind));
    int placed = 0;
    const int maxAttempts = isSingleBush ? 8 : targetShrubs * 14;
    for(int attempt = 0; attempt < maxAttempts && placed < targetShrubs; ++attempt) {
      const Species sp = pickWoodySpecies(h.kind, rng);
      const float sc   = std::clamp(scMul * rng.range(baseScaleLo, baseScaleHi), 0.55f, 1.85f);
      const float reach    = speciesReachCm(sp) * sc;
      const float core     = reach * BushCoreRatio;
      const float reserved = core + BushSwayMarginCm;

      float cx = h.pos.x, cz = h.pos.z;
      if(attempt == 0) {
        // Anchor primary bush directly at Gothic's authored bush position.
        cx = h.pos.x;
        cz = h.pos.z;
        } else if(isSingleBush) {
        // Tiny local fallback jitter (<= 55 cm) if exact center hits a boulder/slope; never drift onto roads.
        const float jRx = std::min(55.f, rx * 0.40f);
        const float jRz = std::min(55.f, rz * 0.40f);
        sampleOrientedEllipse(h, jRx, jRz, attempt, maxAttempts, rng, cx, cz);
        } else {
        // Inset multi-bush belt/hedgerow centers by plant reach so outer foliage stays inside original bounds.
        const float cRx = std::max(15.f, rx - reach * 0.80f);
        const float cRz = std::max(35.f, rz - reach * 0.80f);
        sampleOrientedEllipse(h, cRx, cRz, attempt, maxAttempts, rng, cx, cz);
        }

      if(!hash.canPlace(cx, cz, reserved, 2u))
        continue;

      float seatY = h.pos.y, pitch = 0.f, roll = 0.f;
      if(!seatOnTerrain(cx, cz, h.pos.y, reach, false, 0.35f, 0.30f, groundQuery, waterQuery, seatY, pitch, roll))
        continue;

      hash.insert(Disk{cx, cz, reserved, 2u});
      Placement p;
      p.species    = sp;
      p.pos        = Tempest::Vec3(cx, seatY, cz);
      p.yawRad     = rng.range(0.f, kTwoPi);
      p.pitchRad   = pitch + rng.range(-0.04f, 0.04f);
      p.rollRad    = roll  + rng.range(-0.04f, 0.04f);
      p.scale      = sc;
      p.reachCm    = reach;
      p.coreCm     = core;
      p.reservedCm = reserved;
      p.layer      = 2u;
      out.push_back(p);
      ++placed;
      }
    }

  // Pass 3: Ferns, bracken & woodland grass groups (strictly from fern/grass habitats — no invented ferns under bushes).
  for(const auto& h : sorted) {
    if(h.kind == HabitatKind::None || isWoodyHabitat(h.kind))
      continue;

    int targetGround = 0;
    bool anchorCenter = false;
    switch(h.kind) {
      case HabitatKind::FernCarpetLarge: targetGround = 18; break;
      case HabitatKind::FernCarpet:      targetGround = 16; break;
      case HabitatKind::GrassGroup:      targetGround = 8;  break;
      case HabitatKind::FernCluster:     targetGround = 4; anchorCenter = true; break;
      case HabitatKind::FernSmall:       targetGround = 4; anchorCenter = true; break;
      case HabitatKind::FernBracken:     targetGround = 4; anchorCenter = true; break;
      case HabitatKind::FernCreeping:    targetGround = 3; anchorCenter = true; break;
      default: break;
      }
    if(targetGround <= 0)
      continue;

    float rx = 0.f, rz = 0.f;
    habitatExtentsCm(h.kind, rx, rz);
    const float scMul = std::clamp(h.scale, 0.55f, 1.85f);
    rx *= scMul;
    rz *= scMul;

    Rng rng((h.seed != 0u ? h.seed : makeHabitatSeed(h.pos, h.kind)) ^ 0xa0761d6478bd642full);
    int placed = 0;
    const int maxAttempts = targetGround * 14;
    for(int attempt = 0; attempt < maxAttempts && placed < targetGround; ++attempt) {
      const Species sp = pickGroundSpecies(h.kind, rng);
      const float sc   = std::clamp(scMul * rng.range(0.92f, 1.12f), 0.55f, 1.85f);
      const float reach    = speciesReachCm(sp) * sc;
      const float core     = reach * GroundCoreRatio;
      const float reserved = core + GroundSwayMarginCm;

      float cx = h.pos.x, cz = h.pos.z;
      if(attempt == 0 && anchorCenter) {
        cx = h.pos.x;
        cz = h.pos.z;
        } else {
        const float cRx = std::max(25.f, rx - core * 0.70f);
        const float cRz = std::max(25.f, rz - core * 0.70f);
        sampleOrientedEllipse(h, cRx, cRz, attempt, maxAttempts, rng, cx, cz);
        }

      if(!hash.canPlace(cx, cz, reserved, 3u))
        continue;

      float seatY = h.pos.y, pitch = 0.f, roll = 0.f;
      if(!seatOnTerrain(cx, cz, h.pos.y, reach, true, 0.88f, 0.55f, groundQuery, waterQuery, seatY, pitch, roll))
        continue;

      hash.insert(Disk{cx, cz, reserved, 3u});
      Placement p;
      p.species    = sp;
      p.pos        = Tempest::Vec3(cx, seatY, cz);
      p.yawRad     = rng.range(0.f, kTwoPi);
      p.pitchRad   = pitch + rng.range(-0.05f, 0.05f);
      p.rollRad    = roll  + rng.range(-0.05f, 0.05f);
      p.scale      = sc;
      p.reachCm    = reach;
      p.coreCm     = core;
      p.reservedCm = reserved;
      p.layer      = 3u;
      out.push_back(p);
      ++placed;
      }
    }

  return out;
  }

bool ForestField::adoptHabitat(const void* owner, std::string_view visualName, const Tempest::Matrix4x4& transform,
                               std::function<void(bool)> showOriginal) {
  const HabitatKind kind = classifyHabitat(visualName);
  if(kind == HabitatKind::None)
    return false;

  std::lock_guard<std::mutex> guard(sync);
  AdoptedHabitat h;
  h.owner           = owner;
  h.input.pos       = Tempest::Vec3(transform.at(3, 0), transform.at(3, 1), transform.at(3, 2));
  h.input.yawRad    = extractYawRad(transform);
  h.input.scale     = extractHorizontalScale(transform);
  h.input.kind      = kind;
  h.input.seed      = makeHabitatSeed(h.input.pos, kind);
  h.showOriginal    = std::move(showOriginal);
  h.originalVisible = true;
  habitats.push_back(std::move(h));
  ++dataEpoch;
  return true;
  }

void ForestField::dropHabitat(const void* owner) {
  std::lock_guard<std::mutex> guard(sync);
  const auto it = std::remove_if(habitats.begin(), habitats.end(),
                                 [&](const AdoptedHabitat& h) { return h.owner == owner; });
  if(it == habitats.end())
    return;
  habitats.erase(it, habitats.end());
  ++dataEpoch;
  }

bool ForestField::addObstacle(const void* owner, std::string_view visualName, const Tempest::Vec3& pos) {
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

void ForestField::dropObstacle(const void* owner) {
  std::lock_guard<std::mutex> guard(sync);
  const auto it = std::remove_if(obstacles.begin(), obstacles.end(),
                                 [&](const AdoptedObstacle& o) { return o.owner == owner; });
  if(it == obstacles.end())
    return;
  obstacles.erase(it, obstacles.end());
  ++dataEpoch;
  }

void ForestField::setAllOriginalsVisible(bool visible) {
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

void ForestField::update(const WaterShore& shore, MeshObjects& objGroup,
                         const GroundQueryFn& groundQuery, bool foliageAutoEnabled) {
  if(Resources::isHeadless())
    return;

  if(!packChecked) {
    packAvailable = hasSingleSpeciesPack();
    packChecked   = true;
    }

  const bool active = foliageAutoEnabled && envFieldEnabled() && packAvailable;
  Grass::setForestFernsSuppressed(active);
  if(!active) {
    if(builtActive || !spawned.empty()) {
      spawned.clear();
      setAllOriginalsVisible(true);
      builtActive  = false;
      builtGeomSig = 0u;
      }
    return;
    }

  uint64_t curEpoch = 0u;
  bool emptyHabitats = false;
  {
    std::lock_guard<std::mutex> guard(sync);
    curEpoch      = dataEpoch;
    emptyHabitats = habitats.empty();
  }

  if(emptyHabitats) {
    if(!spawned.empty())
      spawned.clear();
    builtEpoch  = curEpoch;
    builtActive = true;
    return;
    }

  const uint64_t shoreVer = shore.dataVersion();
  if(builtActive && builtEpoch == curEpoch && (builtShoreVer == shoreVer || builtGeomSig != 0u))
    return;

  std::vector<HabitatInput>  habInputs;
  std::vector<ObstacleInput> obsInputs;
  {
    std::lock_guard<std::mutex> guard(sync);
    habInputs.reserve(habitats.size());
    for(const auto& h : habitats)
      habInputs.push_back(h.input);
    obsInputs.reserve(obstacles.size());
    for(const auto& o : obstacles)
      obsInputs.push_back(o.input);
    curEpoch = dataEpoch;
  }

  float minX =  std::numeric_limits<float>::infinity();
  float maxX = -std::numeric_limits<float>::infinity();
  float minZ =  std::numeric_limits<float>::infinity();
  float maxZ = -std::numeric_limits<float>::infinity();
  for(const auto& h : habInputs) {
    float rx = 0.f, rz = 0.f;
    habitatExtentsCm(h.kind, rx, rz);
    const float r = std::max(rx, rz) * std::clamp(h.scale, 0.55f, 1.85f) + 200.f;
    minX = std::min(minX, h.pos.x - r);
    maxX = std::max(maxX, h.pos.x + r);
    minZ = std::min(minZ, h.pos.z - r);
    maxZ = std::max(maxZ, h.pos.z + r);
    }

  std::vector<WaterShore::Tri> waterTris;
  if(std::isfinite(minX))
    shore.collectTris(minX, maxX, minZ, maxZ, waterTris);

  WaterTriGrid waterGrid;
  WaterQueryFn waterQuery;
  if(!waterTris.empty()) {
    waterGrid.build(waterTris);
    waterQuery = [&waterGrid](float x, float z, float maxDistCm, float& outWaterY, float& outDistCm) {
      return waterGrid.sample(x, z, maxDistCm, outWaterY, outDistCm);
      };
    }

  const auto placements = plan(habInputs, obsInputs, groundQuery, waterQuery);

  std::array<const ProtoMesh*, size_t(Species::Count)> protos{};
  for(size_t i = 0; i < size_t(Species::Count); ++i)
    protos[i] = Resources::loadMesh(speciesMeshName(static_cast<Species>(i)));

  setAllOriginalsVisible(false);

  std::vector<MeshObjects::Mesh> nextSpawned;
  nextSpawned.reserve(placements.size());
  size_t bushCount   = 0u;
  size_t groundCount = 0u;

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
      ++bushCount;
    else
      ++groundCount;
    }

  spawned       = std::move(nextSpawned);
  builtEpoch    = curEpoch;
  builtShoreVer = shoreVer;
  builtGeomSig  = curEpoch ^ 1ull;
  builtActive   = true;

  Tempest::Log::i("forest-field: planned ", spawned.size(), " instances (", bushCount, " shrubs, ",
                  groundCount, " ferns/grass) across ", habInputs.size(), " habitats");
  }

void ForestField::clear() {
  spawned.clear();
  std::lock_guard<std::mutex> guard(sync);
  habitats.clear();
  obstacles.clear();
  builtActive  = false;
  builtGeomSig = 0u;
  ++dataEpoch;
  }
