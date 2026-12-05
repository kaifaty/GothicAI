#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <cstdint>
#include <functional>
#include <mutex>
#include <string_view>
#include <vector>

#include "graphics/meshobjects.h"

class WaterShore;

// World-space forest undergrowth planner & spatial deconfliction (platform layer).
//
// Legacy 2002 terrestrial bush, fern, and tall-grass vobs (NW_NATURE_BUSH_*, NW_NATURE_FARN*,
// NW_NATURE_GRASSGROUP_01, OW_NATURE_BUSH_*, OW_LOB_BUSH_V*) frequently overlap in world space
// (712 overlapping pairs <2.2 m in NEWWORLD alone, up to 29 stacked BUSH_300P copies near Xardas's road)
// and float over sloped hillsides when authored as wide 10-16 m flat-card carpets.
//
// When the compact single-species 3D pack (`OWN_FF_*`) is installed in OPENGOTHIC_CONTENT, ForestField
// adopts non-colliding (`!cd_static`) legacy undergrowth vobs as oriented-ellipse habitat zones, hides
// their legacy flat-card meshes, and scatters individual 3D bushes, ferns, and meadow clumps across all
// neighboring habitats simultaneously using a 3-layer world-space 2D spatial-hash circle packer:
//   - Layer 1: hard obstacles (tree trunks & stumps, water bodies from WaterShore, steep cliffs)
//   - Layer 2: woody shrubs & saplings reserving full branch reach + FoliageAuto wind sway margin
//   - Layer 3: woodland ferns, bracken & meadow grass/herb tufts grounded to exact terrain slope
//
// Switches:
//   Follows FoliageAuto::enabled() ([INTERNAL] foliageAuto, OPENGOTHIC_FOLIAGE_AUTO, bench `foliage auto on|off`)
//   plus independent OPENGOTHIC_FOREST_FIELD=0|1 override (default 1).
class ForestField final {
  public:
    enum class HabitatKind : uint8_t {
      None            = 0,
      BushHedgerow    = 1,  // NW_NATURE_LONG_BUSH_360P (elongated roadside/cliff hedgerow)
      BushBelt        = 2,  // NW_NATURE_BUSH_120P (elongated broadleaf shrub belt)
      BushDense       = 3,  // NW_NATURE_BUSH_300P (dense rounded broadleaf shrub)
      BushMedium      = 4,  // NW_NATURE_BUSH_56P
      BushCompact     = 5,  // NW_NATURE_BUSH_60P, NW_NATURE_BUSH_01, OW_LOB_BUSH_V5, OW_LOB_BUSH_V4
      BushSapling     = 6,  // NW_NATURE_BUSH_25P, OW_NATURE_BUSH_01 (tall woodland sapling/hazel)
      BushSprawling   = 7,  // OW_NATURE_BUSH_02, OW_LOB_BUSH_V7 (spreading bramble/woodland shrub)
      FernCarpet      = 8,  // NW_NATURE_FARNTEPPICH_306P (wide forest fern carpet)
      FernCarpetLarge = 9,  // NW_NATURE_FARNTEPPICH_612P
      FernCluster     = 10, // NW_NATURE_FARN_102P
      FernSmall       = 11, // NW_NATURE_FARN_SMALL_102P
      FernBracken     = 12, // NW_NATURE_FARN_BIG_01 (giant woodland bracken)
      FernCreeping    = 13, // OW_LOB_BUSH_V8
      GrassGroup      = 14, // NW_NATURE_GRASSGROUP_01 (tall forest grass + woodland herbs)
      };

    enum class Species : uint8_t {
      FernWoodland = 0,
      FernSmall    = 1,
      FernBracken  = 2,
      FernCreeping = 3,
      BushHazel    = 4,
      BushLow      = 5,
      BushBramble  = 6,
      BushSapling  = 7,
      BushConifer  = 8,
      GrassTuftA   = 9,
      GrassTuftB   = 10,
      HerbClump    = 11,
      Count        = 12,
      };

    struct HabitatInput final {
      Tempest::Vec3 pos;
      float         yawRad = 0.f;
      float         scale  = 1.f;
      HabitatKind   kind   = HabitatKind::None;
      uint64_t      seed   = 0u;
      };

    struct ObstacleInput final {
      float   x        = 0.f;
      float   z        = 0.f;
      float   radiusCm = 0.f;
      uint8_t layer    = 1u;
      };

    struct Placement final {
      Species       species    = Species::BushHazel;
      Tempest::Vec3 pos;
      float         yawRad     = 0.f;
      float         pitchRad   = 0.f;
      float         rollRad    = 0.f;
      float         scale      = 1.f;
      float         reachCm    = 0.f; // physical leaf/branch tip horizontal radius (cm)
      float         coreCm     = 0.f; // dense trunk/crown core horizontal radius (cm)
      float         reservedCm = 0.f; // coreCm + wind-sway safety buffer (cm)
      uint8_t       layer      = 3u;  // 2 = woody shrub/sapling, 3 = fern/grass/herb
      };

    using GroundQueryFn = std::function<bool(float x, float z, float refY, float& outGroundY, Tempest::Vec3& outNormal)>;
    using WaterQueryFn  = std::function<bool(float x, float z, float maxDistCm, float& outWaterY, float& outDistCm)>;

    // Minimum clearance margins (cm) enforced between layers in addition to each disk's reservedCm (coreCm + sway).
    // Separating dense core radius from outer leaf tips prevents trunk/stem overlap while preserving lush full-volume canopies.
    static constexpr float BushCoreRatio         = 0.64f;
    static constexpr float GroundCoreRatio       = 0.56f;
    static constexpr float BushSwayMarginCm      = 6.f;
    static constexpr float GroundSwayMarginCm    = 3.f;
    static constexpr float GapBushToObstacleCm   = 8.f;
    static constexpr float GapBushToBushCm       = 4.f;
    static constexpr float GapGroundToObstacleCm = 6.f;
    static constexpr float GapGroundToBushCm     = 4.f;
    static constexpr float GapGroundToGroundCm   = 2.f;
    static constexpr float MinGroundNormalY      = 0.55f; // reject steep cliffs / walls (> 56 deg)
    static constexpr float MaxHeightJumpCm       = 260.f; // prevent jumping onto roofs / cliff tops

    ForestField() = default;
    ~ForestField();

    ForestField(const ForestField&) = delete;
    ForestField& operator=(const ForestField&) = delete;

    // Pure CPU classifiers & single-species metadata (unit-tested without GPU).
    static HabitatKind classifyHabitat(std::string_view visualName);
    static float       classifyObstacleRadius(std::string_view visualName);
    static bool        isWoodyHabitat(HabitatKind kind);
    static void        habitatExtentsCm(HabitatKind kind, float& outRx, float& outRz);
    static float       speciesReachCm(Species sp);
    static const char* speciesMeshName(Species sp);
    static bool        envFieldEnabled();
    static bool        hasSingleSpeciesPack();

    // Pure deterministic world-space planner (unit-tested without GPU/physics).
    static std::vector<Placement> plan(const std::vector<HabitatInput>& habitats,
                                       const std::vector<ObstacleInput>& obstacles,
                                       const GroundQueryFn& groundQuery,
                                       const WaterQueryFn& waterQuery);

    // Thread-safe adoption/removal from StaticObj (mirrors HouseLamps / AquaticField pattern).
    bool adoptHabitat(const void* owner, std::string_view visualName, const Tempest::Matrix4x4& transform,
                      std::function<void(bool)> showOriginal);
    void dropHabitat (const void* owner);
    bool addObstacle (const void* owner, std::string_view visualName, const Tempest::Vec3& pos);
    void dropObstacle(const void* owner);

    // Main-thread synchronization: reconciles original visibility & spawned instances when dirty.
    void update(const WaterShore& shore, MeshObjects& objGroup,
                const GroundQueryFn& groundQuery, bool foliageAutoEnabled);
    void clear();

    size_t instanceCount() const { return spawned.size(); }

  private:
    struct AdoptedHabitat final {
      const void*               owner = nullptr;
      HabitatInput              input;
      std::function<void(bool)> showOriginal;
      bool                      originalVisible = true;
      };

    struct AdoptedObstacle final {
      const void*   owner = nullptr;
      ObstacleInput input;
      };

    void setAllOriginalsVisible(bool visible);

    mutable std::mutex           sync;
    std::vector<AdoptedHabitat>  habitats;
    std::vector<AdoptedObstacle> obstacles;
    uint64_t                     dataEpoch = 0u;

    uint64_t                     builtEpoch    = 0u;
    uint64_t                     builtShoreVer = uint64_t(-1);
    uint64_t                     builtGeomSig  = 0u;
    bool                         builtActive   = false;
    bool                         packChecked   = false;
    bool                         packAvailable = false;

    std::vector<MeshObjects::Mesh> spawned;
  };
