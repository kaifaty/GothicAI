#pragma once

#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <cstdint>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "worldchunkmanifest.h"

namespace asset {
struct WorldMesh;
}

class PackedMesh;

// Water shoreline system (Stage 6 / B8; reports/render-features/2026-12-02-water-shoreline/README.md):
//   - soft shoreline feathering, contact foam collar, lapping swash waves & wave-crest whitecaps
//   - animated underwater sunlight caustics with chromatic dispersion (main.frag + water_shore.glsl)
//   - world-aligned 128x128 RG32F water height/proximity map driving the wet shoreline band in wet_surface.frag
// Toggle: [INTERNAL] waterShore=1, OPENGOTHIC_WATER_SHORE=0|1, bench `shore on|off|default`.
class WaterShore final {
  public:
    static constexpr int   GridSize      = 128;
    static constexpr float CellSizeCm    = 100.f; // 1.0 m per texel -> 128 x 128 m world-snapped window
    static constexpr float ExtentCm      = float(GridSize) * CellSizeCm;
    static constexpr float MaxDistCm     = 400.f; // 4.0 m horizontal proximity margin beyond water edges
    static constexpr float RecenterCm    = 1200.f;
    static constexpr float EmptyY        = -1.0e5f;
    static constexpr float EmptyDistCm   = 1.0e4f;

    struct Tri {
      float x[3] = {};
      float y[3] = {};
      float z[3] = {};
      float minX = 0.f, maxX = 0.f;
      float minZ = 0.f, maxZ = 0.f;
      };

    struct Params {
      bool  active    = false;
      float originX   = 0.f;
      float originZ   = 0.f;
      float invExtent = 1.f / ExtentCm;
      };

    WaterShore() = default;
    ~WaterShore();

    WaterShore(const WaterShore&) = delete;
    WaterShore& operator=(const WaterShore&) = delete;

    static bool parseSwitch(std::string_view s, bool& out);
    static int  envOverride(); // -1 unset, 0 off, 1 on
    static bool resolveEnabled(bool iniSetting, int benchOverride = -1);

    // Pure CPU geometry & rasterization helpers (unit-tested without a GPU device).
    static Tri   makeTri(const Tempest::Vec3& a, const Tempest::Vec3& b, const Tempest::Vec3& c);
    static float pointToTriDist2D(float px, float pz, const Tri& t, float& outY);
    static void  snapOrigin(float camX, float camZ, float& outOriginX, float& outOriginZ);
    static bool  rasterize(const std::vector<Tri>& tris, float originX, float originZ,
                           std::vector<float>& outRg32f);
    // Pure CPU water surface query over a triangle list: returns true when water exists within maxSearchCm.
    static bool  sampleFromTris(const std::vector<Tri>& tris, float x, float z, float maxSearchCm,
                                float& outWaterY, float& outDistCm);

    // Thread-safe chunk / mesh water triangle registration (called from WorldView streaming & static paths).
    void     addChunk     (ChunkId id, const asset::WorldMesh& mesh);
    void     dropChunk    (ChunkId id);
    void     addPackedMesh(const PackedMesh& mesh);
    void     clear        ();
    uint64_t dataVersion  () const;
    void     collectTris  (float minX, float maxX, float minZ, float maxZ, std::vector<Tri>& out) const;

    // Update world-snapped RG32F GPU map if enabled and camera moved >= RecenterCm or chunks changed.
    void update(const Tempest::Vec3& camPos, bool enabled);

    bool                      active()  const { return curParams.active && !mapTexRing[texSlot].isEmpty(); }
    const Params&             params()  const { return curParams; }
    const Tempest::Texture2d& texture() const { return mapTexRing[texSlot]; }

  private:
    static uint64_t chunkKey(ChunkId id);

    mutable std::mutex                             sync;
    std::unordered_map<uint64_t, std::vector<Tri>> chunkTris;
    std::vector<Tri>                               staticTris;
    uint64_t                                       dataEpoch = 0;

    uint64_t           builtEpoch  = 0;
    bool               hasBuilt    = false;
    float              lastCamX    = 0.f;
    float              lastCamZ    = 0.f;
    Params             curParams;
    std::vector<float> stagingRg;
    Tempest::Texture2d mapTexRing[3];
    uint32_t           texSlot     = 0;
  };
