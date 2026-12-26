#pragma once

#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <array>
#include <cstdint>
#include <future>
#include <mutex>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "worldchunkmanifest.h"

namespace asset {
struct WorldMesh;
}

class PackedMesh;
class WaterVelocityField;

// Stage 2: Rivers, mountain streams & progressive 2.5D GPU flow solver around the player
// (reports/render-features/2026-12-03-river-flow/README.md).
//   - LOD 1 (128x128 RGBA8, 96x96 m, 0.75 m/texel): automatic downhill flow velocity (vx, vz),
//     rapids intensity & open-water/obstacle mask with tangential boulder deflection.
//   - LOD 0 (256x256 RGBA16F, 32x32 m, 12.5 cm/texel): real-time 2.5D wave + flow advection GPU solver
//     with reflective rock/bank boundaries, bow waves, and live Hero + NPC wakes.
//   - Zero cost away from water (skips GPU sim dispatch & lazy-allocates ping-pong textures only near water).
// Toggle: [INTERNAL] riverFlow=1, OPENGOTHIC_RIVER_FLOW=0|1, bench `river on|off|default`.
namespace RiverFlow {
  static constexpr int      FlowGridSize       = 128;
  static constexpr float    FlowCellSizeCm     = 75.f;   // 0.75 m/texel -> 96x96 m crisp narrow-river window
  static constexpr float    FlowExtentCm       = float(FlowGridSize) * FlowCellSizeCm;
  static constexpr float    FlowRecenterCm     = 900.f;

  static constexpr int      SimGridSize        = 256;
  static constexpr float    SimCellSizeCm      = 12.5f;  // 12.5 cm/texel -> 32x32 m window around player
  static constexpr float    SimExtentCm        = float(SimGridSize) * SimCellSizeCm;
  static constexpr float    SimActiveRadiusCm  = 4000.f; // 40 m activation radius (0 ms away from water)
  static constexpr float    SimWaveSpeedCms    = 135.f;  // shallow-water gravity wave phase speed (1.35 m/s)
  static constexpr float    SimMaxSubstepSec   = 0.008f; // CFL ~ 0.086 << 0.707

  static constexpr float    MaxFlowSpeedMs     = 6.0f;   // encoded into RGBA8 RG with 128 == 0.0 m/s
  static constexpr uint32_t MaxActors          = 16u;
  static constexpr uint32_t MaxPlunges         = 4u;
  static constexpr uint32_t MaxSimSources      = MaxActors + MaxPlunges;
  static constexpr float    ActorQueryRadiusCm = 2400.f; // 24 m actor wake capture radius
  static constexpr float    EmptyWaterY        = -1.0e5f;

  struct Tri {
    bool operator==(const Tri&) const = default;
    float x[3] = {};
    float y[3] = {};
    float z[3] = {};
    float minX = 0.f, maxX = 0.f;
    float minY = 0.f, maxY = 0.f;
    float minZ = 0.f, maxZ = 0.f;
    float flowVx = 0.f; // m/s
    float flowVz = 0.f; // m/s
    float rapids = 0.f; // [0..1]
    bool  isOcean = false;
    bool  isWaterfall = false;
    };

  struct ObstacleTri {
    bool operator==(const ObstacleTri&) const = default;
    float x[3] = {};
    float y[3] = {};
    float z[3] = {};
    float minX = 0.f, maxX = 0.f;
    float minY = 0.f, maxY = 0.f;
    float minZ = 0.f, maxZ = 0.f;
    };

  struct ActorInput {
    uint64_t      id       = 0;
    Tempest::Vec3 pos;
    float         radiusCm = 38.f;
    };

  struct alignas(16) ActorGpu {
    float posX     = 0.f;
    float posZ     = 0.f;
    float radiusCm = 0.f;
    float splash   = 0.f;
    float velX     = 0.f;
    float velZ     = 0.f;
    float speedCms = 0.f;
    float active   = 0.f;
    };
  static_assert(sizeof(ActorGpu) == 32, "RiverFlow::ActorGpu must match std430 32-byte stride");

  struct alignas(16) SimPush {
    float    dt            = 0.f;
    float    timeSec       = 0.f;
    float    simOriginX    = 0.f;
    float    simOriginZ    = 0.f;
    int32_t  shiftX        = 0;
    int32_t  shiftZ        = 0;
    float    flowOriginX   = 0.f;
    float    flowOriginZ   = 0.f;
    float    flowInvExtent = 0.f;
    uint32_t actorCount    = 0u;
    uint32_t reset         = 0u;
    uint32_t hasFlow       = 0u;
    };
  static_assert(sizeof(SimPush) == 48, "RiverFlow::SimPush must stay compact and 16-byte aligned");

  bool  parseSwitch(std::string_view s, bool& out);
  int   envOverride(); // -1 unset, 0 off, 1 on
  bool  resolveEnabled(bool iniSetting, int benchOverride = -1);

  bool  isOceanWater(std::string_view matName, std::string_view texName, uint8_t waveMode);
  bool  isStreamBed(std::string_view matName, std::string_view texName);

  uint8_t encodeVel(float vMs);
  float   decodeVel(uint8_t encoded);
  float   cflNumber(float waveSpeedCms, float dtSec, float cellSizeCm);

  void  snapFlowOrigin(float camX, float camZ, float& outOriginX, float& outOriginZ);
  void  snapSimOrigin(float camX, float camZ, float& outOriginX, float& outOriginZ);

  // Extract downhill flow velocity & rapids from a triangle (plus optional UV ani direction).
  Tri   makeWaterTri(const Tempest::Vec3& a, const Tempest::Vec3& b, const Tempest::Vec3& c,
                     const Tempest::Vec2& uvA, const Tempest::Vec2& uvB, const Tempest::Vec2& uvC,
                     const Tempest::Vec2& aniDir, bool isOcean, bool isWaterfall);

  // Rasterize LOD 1 128x128 RGBA8 flow/rapids/open-water map and 128x128 waterY height grid.
  // Returns true if any water texel was covered inside the 96x96 m window.
  bool  rasterizeFlowField(const std::vector<Tri>& waterTris,
                           const std::vector<ObstacleTri>& obstacleTris,
                           float originX, float originZ,
                           std::vector<uint8_t>& outRgba8,
                           std::vector<float>& outWaterY,
                           const WaterVelocityField* currents=nullptr);

  // Filter actor height against water surface elevation (prevents wakes from bridges above rivers).
  bool  isActorInWaterBand(float actorY, float waterY);
  }

class RiverSystem final {
  public:
    struct FlowParams {
      bool  active    = false;
      float originX   = 0.f;
      float originZ   = 0.f;
      float invExtent = 1.f / RiverFlow::FlowExtentCm;
      };

    struct SimParams {
      bool    active        = false;
      float   originX       = 0.f;
      float   originZ       = 0.f;
      float   invExtent     = 1.f / RiverFlow::SimExtentCm;
      int32_t pendingShiftX = 0;
      int32_t pendingShiftZ = 0;
      bool    pendingReset  = false;
      uint32_t actorCount   = 0u;
      };

    RiverSystem() = default;
    // Assigned during world construction, before the first map request.
    void setCurrents(std::shared_ptr<const WaterVelocityField> field) { currents=std::move(field); }
    ~RiverSystem();

    RiverSystem(const RiverSystem&) = delete;
    RiverSystem& operator=(const RiverSystem&) = delete;

    // Thread-safe chunk / static mesh registration (mirrors WaterShore / WaterfallSystem).
    void addChunk     (ChunkId id, const asset::WorldMesh& mesh);
    void dropChunk    (ChunkId id);
    void addPackedMesh(const PackedMesh& mesh);
    void clear        ();

    // Update nearby moving actors (Hero + nearby NPCs); called from World::updateLandscape.
    void setActors(const RiverFlow::ActorInput* actors, size_t count);

    // Update nearby active waterfall plunge pools (pos.xyz + radius, outDir.xz + topY + weight)
    // so the 2.5D GPU wave solver simulates real radiating plunge waves & radial foam outflow.
    void setPlunges(const Tempest::Vec4* plungePosRad, const Tempest::Vec4* plungeDirWeight);

    // Per-frame CPU update: rebuilds LOD 1 flow map on recenter/chunk change, updates LOD 0 window & actor SSBO.
    void update(const Tempest::Vec3& camPos, uint64_t tickCount, bool enabled);

    bool                      flowActive() const { return curFlow.active && !flowTexRing[flowTexSlot].isEmpty(); }
    const FlowParams&         flowParams() const { return curFlow; }
    const Tempest::Texture2d& flowTexture() const { return flowTexRing[flowTexSlot]; }

    bool                        simActive() const { return curSim.active && !simImg[0].isEmpty() && !simImg[1].isEmpty(); }
    const SimParams&            simParams() const { return curSim; }
    const Tempest::StorageImage& simReadImage() const { return simImg[simCur]; }
    Tempest::StorageImage&      simWriteImage() { return simImg[simCur ^ 1u]; }
    const Tempest::StorageBuffer& actorBuffer() const { return actorSsbo; }

    // Called by Renderer::prepareRivers after each compute substep to swap ping-pong buffers & clear one-shot shifts.
    void flipSimBuffer();
    void consumeSimStepFlags();

    // CPU water height query in the active 96x96 m window (returns EmptyWaterY outside water).
    float sampleWaterY(float worldX, float worldZ) const;

  private:
    struct ChunkData {
      std::vector<RiverFlow::Tri>         water;
      std::vector<RiverFlow::ObstacleTri> obstacles;
      };

    struct PrevActor {
      Tempest::Vec3 pos;
      bool          inWater = false;
      uint64_t      lastSeenFrame = 0;
      };

    static uint64_t chunkKey(ChunkId id);
    void ensureSimResources();
    void releaseSimResources();

    mutable std::mutex                      sync;
    std::unordered_map<uint64_t, ChunkData> chunkData;
    ChunkData                               staticData;
    uint64_t                                dataEpoch = 0;

    std::shared_ptr<const WaterVelocityField> currents;

    // LOD 1 CPU -> GPU flow map
    uint64_t             builtEpoch   = 0;
    bool                 hasBuilt     = false;
    float                lastFlowCamX = 0.f;
    float                lastFlowCamZ = 0.f;
    FlowParams           curFlow;
    struct FlowMap {
      float ox=0,oz=0;
      uint64_t epoch=0;
      ChunkData geometry;
      std::vector<uint8_t> pixels;
      std::vector<float> heights;
      bool active=false;
      };
    FlowMap built;
    std::future<FlowMap> pending;
    std::vector<float>   waterYGrid;
    Tempest::Texture2d   flowTexRing[3];
    uint32_t             flowTexSlot  = 0;

    // LOD 0 2.5D GPU simulation state
    SimParams            curSim;
    bool                 simHasOrigin = false;
    float                simPrevOriginX = 0.f;
    float                simPrevOriginZ = 0.f;
    Tempest::StorageImage simImg[2];
    uint32_t             simCur       = 0;
    Tempest::StorageBuffer actorSsbo;

    // Actor & waterfall plunge source tracking (game-agnostic: keyed by caller-provided uint64_t id)
    std::vector<RiverFlow::ActorInput>                       pendingActors;
    std::unordered_map<uint64_t, PrevActor>                  prevActors;
    std::array<Tempest::Vec4, RiverFlow::MaxPlunges>         pendingPlungePos = {};
    std::array<Tempest::Vec4, RiverFlow::MaxPlunges>         pendingPlungeDir = {};
    std::array<RiverFlow::ActorGpu, RiverFlow::MaxSimSources> gpuActors       = {};
    uint64_t                                     actorFrame = 0;
    uint64_t                                     lastTick   = 0;
  };
