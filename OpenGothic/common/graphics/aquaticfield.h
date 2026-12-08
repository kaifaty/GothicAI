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
class WaterfallSystem;

// World-space aquatic ecosystem planner & spatial deconfliction (platform layer).
//
// Legacy 2002 compound aquatic vobs (water-lily carpets, watergrass/reed clumps) often overlap each other
// in world space (e.g. a watergrass vob sitting inside a water-lily vob, or two lily vobs overlapping),
// causing blades to pierce lily pads and pads to intersect pads when replaced 1-to-1 with compound meshes.
//
// When the compact single-species 3D pack (`OWN_AQ_*`) is present in OPENGOTHIC_CONTENT, AquaticField adopts
// those compound vobs as habitat zones, suppresses their legacy compound meshes, and plans individual
// single-species instances across all neighboring habitats simultaneously using a 3-layer world-space
// 2D spatial-hash circle packer:
//   - Layer 1: hard obstacles (waterfall plunge zones, standalone NW_NATURE_PLANT_02 sword-iris rosettes)
//   - Layer 2: emergent tall clumps (sedge tussocks, cattail clumps, water bushes) reserving full blade reach + wind sway
//   - Layer 3: floating lotus blossoms, buds & sculpted lily pads seated directly on exact WaterShore `waterY`
//
// Switches:
//   Follows AquaticFlora::enabled() ([INTERNAL] aquaticFlora, OPENGOTHIC_AQUATIC_FLORA, bench `aquatic on|off|default`)
//   plus independent OPENGOTHIC_AQUATIC_FIELD=0|1 override (default 1).
class AquaticField final {
  public:
    enum class HabitatKind : uint8_t {
      None            = 0,
      WhiteLilySmall  = 1, // NW_NATURE_WATERLILI_WHITE_32P
      WhiteLilyLarge  = 2, // NW_NATURE_WATERLILI_WHITE_64P
      RedLily         = 3, // NW_NATURE_WATERLILI_RED_32P
      WaterGrassLarge = 4, // NW_NATURE_WATERGRASS_02_100P
      WaterGrassSmall = 5, // NW_NATURE_WATERGRASS_56P
      CattailReed     = 6, // OW_LOB_BUSH_REED_V1
      WaterBush       = 7, // OW_LOB_BUSH_WATER_V1
      };

    enum class Species : uint8_t {
      LilyPadA      = 0,
      LilyPadB      = 1,
      LilyPadC      = 2,
      LotusWhite    = 3,
      LotusRed      = 4,
      LotusBudWhite = 5,
      LotusBudRed   = 6,
      SedgeTussock  = 7,
      CattailClump  = 8,
      WaterBush     = 9,
      Count         = 10,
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
      Species       species    = Species::LilyPadA;
      Tempest::Vec3 pos;
      float         yawRad     = 0.f;
      float         pitchRad   = 0.f;
      float         rollRad    = 0.f;
      float         scale      = 1.f;
      float         reachCm    = 0.f; // physical leaf-tip horizontal radius (cm)
      float         reservedCm = 0.f; // reachCm + wind-sway / buoyancy safety buffer (cm)
      uint8_t       layer      = 3u;  // 2 = emergent, 3 = floating
      };

    using WaterQueryFn = std::function<bool(float x, float z, float maxDistCm, float& outWaterY, float& outDistCm)>;
    using BedQueryFn   = std::function<bool(float x, float z, float refY, float& outBedY)>;

    // Minimum clearance margins (cm) enforced between layers in addition to each disk's reservedCm.
    static constexpr float GapEmergentToObstacleCm = 6.f;
    static constexpr float GapEmergentToEmergentCm = 8.f;
    static constexpr float GapFloatingToObstacleCm = 6.f;
    static constexpr float GapFloatingToEmergentCm = 6.f;
    static constexpr float GapFloatingToFloatingCm = 2.f;
    static constexpr float EmergentSwayMarginCm    = 14.f; // exceeds peak 11.5 cm WaterReed tip sway
    static constexpr float FloatingPadMarginCm     = 3.f;
    static constexpr float FloatingSeatOffsetCm    = 2.2f; // +1.4 cm shader meniscus bias = +3.6 cm above calm water (clears wave crests & duckweed)
    static constexpr float DuckweedSeatOffsetCm    = 0.6f; // sits cleanly on water film, strictly below lily pads

    AquaticField() = default;
    ~AquaticField();

    AquaticField(const AquaticField&) = delete;
    AquaticField& operator=(const AquaticField&) = delete;

    // Pure CPU classifiers & single-species metadata (unit-tested without GPU).
    static HabitatKind classifyHabitat(std::string_view visualName);
    static bool        isDuckweedVisual(std::string_view visualName);
    static float       classifyObstacleRadius(std::string_view visualName);
    static bool        isEmergent(HabitatKind kind);
    static float       habitatRadiusCm(HabitatKind kind);
    static float       speciesReachCm(Species sp);
    static const char* speciesMeshName(Species sp);
    static bool        envFieldEnabled();
    static bool        hasSingleSpeciesPack();

    // Pure deterministic world-space planner (unit-tested without GPU/physics).
    static std::vector<Placement> plan(const std::vector<HabitatInput>& habitats,
                                       const std::vector<ObstacleInput>& obstacles,
                                       const WaterQueryFn& waterQuery,
                                       const BedQueryFn& bedQuery);

    // Thread-safe adoption/removal from StaticObj (mirrors HouseLamps::adoptFlame pattern).
    bool adoptHabitat (const void* owner, std::string_view visualName, const Tempest::Matrix4x4& transform,
                       std::function<void(bool)> showOriginal);
    void dropHabitat  (const void* owner);
    bool adoptDuckweed(const void* owner, std::string_view visualName, const Tempest::Vec3& pos,
                       std::function<void(bool, float)> setOverrideY);
    void dropDuckweed (const void* owner);
    bool addObstacle  (const void* owner, std::string_view visualName, const Tempest::Vec3& pos);
    void dropObstacle (const void* owner);

    // Main-thread synchronization: reconciles original visibility & spawned instances when dirty/epochs change.
    void update(const WaterShore& shore, WaterfallSystem& waterfalls, MeshObjects& objGroup,
                const BedQueryFn& bedQuery, bool aquaticEnabled);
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

    struct AdoptedDuckweed final {
      const void*                      owner = nullptr;
      Tempest::Vec3                    pos;
      std::function<void(bool, float)> setOverrideY;
      bool                             overridden = false;
      float                            appliedY   = 0.f;
      };

    void setAllOriginalsVisible(bool visible);
    void resetAllDuckweedY();

    mutable std::mutex           sync;
    std::vector<AdoptedHabitat>  habitats;
    std::vector<AdoptedObstacle> obstacles;
    std::vector<AdoptedDuckweed> duckweeds;
    uint64_t                     dataEpoch = 0u;

    uint64_t                     builtEpoch    = 0u;
    uint64_t                     builtShoreVer = uint64_t(-1);
    uint64_t                     builtWfVer    = uint64_t(-1);
    uint64_t                     builtGeomSig  = 0u;
    bool                         builtActive   = false;
    bool                         packChecked   = false;
    bool                         packAvailable = false;

    std::vector<MeshObjects::Mesh> spawned;
  };
