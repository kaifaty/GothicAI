#pragma once

#include <Tempest/StorageBuffer>
#include <Tempest/Vec>

#include <array>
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

// Modern procedural waterfalls, plunge-pool boiling foam, volumetric rolling mist & wet spray zone
// (reports/render-features/2026-12-02-waterfalls/README.md).
// Toggle: [INTERNAL] waterfalls=1, OPENGOTHIC_WATERFALLS=0|1, bench `waterfall on|off|default`.
namespace Waterfalls {

enum class Kind : uint8_t {
  None        = 0,
  Body        = 1, // Falling water curtain (OWODWFALL_A0, OWODWFALL_WATERFALL_01, NW_NATURE_LAKE01_WATERFALL_01)
  HitSurface  = 2, // Plunge-pool impact collar (OWODWFALL_HITSURFACE_A0)
  StoneSplash = 3, // Ledge/rock splash decals & meshes (OWODWFALL_STONE_A0)
  };

Kind classify(std::string_view matName, std::string_view texName);
bool parseSwitch(std::string_view s, bool& out);
int  envOverride(); // -1 unset, 0 off, 1 on
bool resolveEnabled(bool iniSetting, int benchOverride = -1);
int  flipbookEnvOverride(); // -1 unset, 0 off, 1 on (OPENGOTHIC_WATERFALL_FLIPBOOK)
bool resolveFlipbookEnabled(bool iniSetting, int benchOverride = -1);

// Pure 6-way volumetric directional light evaluation & cell-clamped flipbook UV mapping (unit-tested).
float         evalSixWay(const Tempest::Vec3& dirLocal, const Tempest::Vec3& pos3, const Tempest::Vec3& neg3);
Tempest::Vec2 flipbookCellUv(uint32_t frameIdx, uint32_t cols, uint32_t rows,
                             float u, float v, uint32_t cellPx = 256u);

// Push constants for shader/water/waterfall_particles.{vert,frag} (16 bytes, std430).
struct FlipbookPush {
  uint32_t enabled = 0u;       // 0 = v3.1 procedural fallback, 1 = Blender FLIP 6-way + optical flow
  float    mvScale = 0.09375f; // max flow displacement in cell UV units (24 px / 256 px)
  uint32_t cols    = 8u;
  uint32_t rows    = 8u;
  };
static_assert(sizeof(FlipbookPush)==16, "Waterfalls::FlipbookPush must be 16 bytes to match std430");

// GPU instance struct shared verbatim with shader/water/waterfall_mist.{vert,frag} (64 bytes, std430).
struct MistQuad {
  float posRadius[4] = {}; // xyz: base emitter world pos (cm), w: billboard/ring half-size (cm)
  float dirParams[4] = {}; // xyz: outward/upward drift velocity (cm/s), w: cycle speed (1/s)
  float anim[4]      = {}; // x: phase [0..1), y: seed, z: base opacity [0..1], w: soft depth fade (cm)
  uint32_t mode      = 0u; // 0 = rolling mist, 1 = plunge foam collar, 2 = ballistic spray, 3 = boiling 3D cauldron, 4 = falling cascade veil
  float pad[3]       = {}; // pad[0]: aspect ratio (Y/X) for stretched veils (0 -> 1.0), pad[1]: baseWaterY (cm)
  };
static_assert(sizeof(MistQuad)==64, "Waterfalls::MistQuad must be 64 bytes to match std430");

// Individual physical water chute inside a waterfall basin (extracted strictly from Body triangles,
// separating twin streams across rock pillars and eliminating HitSurface horizontal offset).
struct Chute {
  Tempest::Vec3 baseCenter     = {}; // bottom of this Body stream at plunge waterline (cm)
  Tempest::Vec3 topCenter      = {}; // cliff crest of this Body stream (cm)
  Tempest::Vec3 outDir         = {0.f, 0.f, 1.f}; // horizontal outward normal away from cliff
  float         halfWidthCm    = 120.f; // lower-body stream half-width (no dry rock margin)
  float         topHalfWidthCm = 100.f; // upper-crest half-width (stays strictly inside narrow top cliff gap)
  float         heightCm       = 600.f;
  };

// Clustered waterfall basin extracted automatically from world geometry.
struct Basin {
  Tempest::Vec3      baseCenter   = {}; // plunge-pool waterline center (cm)
  Tempest::Vec3      topCenter    = {}; // cliff crest center (cm)
  Tempest::Vec3      outDir       = {0.f, 0.f, 1.f}; // horizontal outward normal away from cliff
  float              halfWidthCm  = 180.f;
  float              heightCm     = 600.f;
  std::vector<Chute> chutes; // individual Body water chutes (exact emitter & plunge geometry)
  };

// Lightweight triangle sample collected during chunk/mesh loading.
struct TriSample {
  Tempest::Vec3 center  = {};
  Tempest::Vec3 normal  = {};
  float         minX    = 0.f;
  float         maxX    = 0.f;
  float         minZ    = 0.f;
  float         maxZ    = 0.f;
  float         minY    = 0.f;
  float         maxY    = 0.f;
  float         area    = 0.f;
  Kind          kind    = Kind::None;
  };

struct SprayCapsule {
  float bottom[4] = {}; // xyz: plunge base (cm), w: horizontal spray radius (cm; 0 = inactive)
  float top[4]    = {}; // xyz: cliff crest (cm), w: wetness strength [0..1]
  };

// GPU emitter span struct shared verbatim with shader/water/waterfall_sim.comp (64 bytes, std430).
struct EmitterSpan {
  float topCenterWidth[4] = {}; // xyz: cliff crest center (cm), w: stream half-width (cm)
  float baseCenterH[4]    = {}; // xyz: plunge waterline center (cm), w: fall height (cm)
  float outDirWeight[4]   = {}; // xyz: outward horizontal normal away from cliff, w: discharge weight
  float tanDirSeed[4]     = {}; // xyz: horizontal cross-stream tangent, w: deterministic basin seed
  };
static_assert(sizeof(EmitterSpan)==64, "Waterfalls::EmitterSpan must be 64 bytes to match std430");

// GPU simulated physics particle struct shared with waterfall_sim.comp & waterfall_particles.vert (64 bytes, std430).
struct Particle {
  float posAge[4]  = {}; // xyz: world pos (cm), w: age (sec)
  float velLife[4] = {}; // xyz: world velocity (cm/s), w: maxLife (sec)
  float params[4]  = {}; // x: radius (cm), y: seed, z: kind (0..3), w: waterY (cm)
  float extra[4]   = {}; // x: emitterIdx, y: baseAlpha, z: stretchScale, w: impactFlag
  };
static_assert(sizeof(Particle)==64, "Waterfalls::Particle must be 64 bytes to match std430");

// Push constants for shader/water/waterfall_sim.comp (32 bytes, std430).
struct SimPush {
  float    dt            = 0.f;
  float    timeSec       = 0.f;
  uint32_t emitterCount  = 0u;
  uint32_t particleCount = 0u;
  uint32_t reset         = 0u;
  uint32_t frameIndex    = 0u;
  float    pad0          = 0.f;
  float    pad1          = 0.f;
  };
static_assert(sizeof(SimPush)==32, "Waterfalls::SimPush must be 32 bytes to match std430");

} // namespace Waterfalls

class WaterfallSystem final {
  public:
    static constexpr float    ActiveDistCm  = 14000.f; // 140 m visibility range for mist, particles & plunge waves
    static constexpr float    SprayDistCm   = 9500.f;  // 95 m range for wet cliff spray capsule
    static constexpr uint32_t MaxQuads          = 384u;
    static constexpr uint32_t MaxEmitters       = 32u;
    static constexpr uint32_t MaxParticles      = 6144u;
    static constexpr uint32_t FlipbookParticles = 4096u;
    static constexpr size_t   MaxPlunges        = 4u;
    static constexpr size_t   MaxFrames     = 3u;

    WaterfallSystem() = default;
    ~WaterfallSystem();

    WaterfallSystem(const WaterfallSystem&) = delete;
    WaterfallSystem& operator=(const WaterfallSystem&) = delete;

    // Pure CPU clustering & emitter synthesis (unit-tested without GPU device).
    static std::vector<Waterfalls::Basin> buildBasins(const std::vector<Waterfalls::TriSample>& samples);
    static void buildMistQuads(const std::vector<Waterfalls::Basin>& basins, const Tempest::Vec3& camPos,
                               std::vector<Waterfalls::MistQuad>& outQuads);
    static void buildEmitters (const std::vector<Waterfalls::Basin>& basins, const Tempest::Vec3& camPos,
                               std::vector<Waterfalls::EmitterSpan>& outEmitters);
    static Waterfalls::SprayCapsule nearestSprayCapsule(const std::vector<Waterfalls::Basin>& basins,
                                                        const Tempest::Vec3& camPos);
    static void nearestPlunges(const std::vector<Waterfalls::Basin>& basins, const Tempest::Vec3& camPos,
                               std::array<Tempest::Vec4, MaxPlunges>& outPlunges,
                               std::array<Tempest::Vec4, MaxPlunges>& outDirs);

    // Thread-safe chunk / mesh triangle registration (called alongside WaterShore in WorldView).
    void     addChunk     (ChunkId id, const asset::WorldMesh& mesh);
    void     dropChunk    (ChunkId id);
    void     addPackedMesh(const PackedMesh& mesh);
    void     clear        ();
    uint64_t dataVersion  () const;
    // Main-thread snapshot of all plunge impact exclusion circles (xyz: baseCenter cm, w: radius cm).
    std::vector<Tempest::Vec4> plungeCircles();

    // Per-frame update: refreshes active basins, nearest wet spray capsule, lake plunge zones & GPU emitters.
    void update(uint8_t fId, const Tempest::Vec3& camPos, bool enabled);

    bool                          hasMist()      const { return curQuadCount > 0u && !mistSsbo[curSlot].isEmpty(); }
    uint32_t                      quadCount()    const { return curQuadCount; }
    const Tempest::StorageBuffer& quadBuffer()   const { return mistSsbo[curSlot]; }
    bool                          hasSim()       const { return curEmitterCount > 0u && !emitterSsbo[curSlot].isEmpty() && !particleSsbo.isEmpty(); }
    uint32_t                      emitterCount() const { return curEmitterCount; }
    uint32_t                      particleCount()const { return MaxParticles; }
    const Tempest::StorageBuffer& emitterBuffer()const { return emitterSsbo[curSlot]; }
    Tempest::StorageBuffer&       particleBuffer()     { return particleSsbo; }
    const Tempest::StorageBuffer& particleBuffer()const{ return particleSsbo; }
    bool                          consumeSimReset()    { const bool r = simResetPending; simResetPending = false; return r; }
    bool                          hasSpray()     const { return curSpray.bottom[3] > 1.f && curSpray.top[3] > 0.001f; }
    const Waterfalls::SprayCapsule& sprayCapsule() const { return curSpray; }
    const std::array<Tempest::Vec4, MaxPlunges>& plungeZones() const { return curPlunges; }
    const std::array<Tempest::Vec4, MaxPlunges>& plungeDirs()  const { return curPlungeDirs; }

  private:
    static uint64_t chunkKey(ChunkId id);
    void rebuildBasinsIfNeeded();

    mutable std::mutex                                              sync;
    std::unordered_map<uint64_t, std::vector<Waterfalls::TriSample>> chunkSamples;
    std::vector<Waterfalls::TriSample>                               staticSamples;
    uint64_t                                                         dataEpoch  = 0;

    uint64_t                              builtEpoch      = 0;
    std::vector<Waterfalls::Basin>        basins;
    std::vector<Waterfalls::MistQuad>     quadsCpu;
    std::vector<Waterfalls::EmitterSpan>  emittersCpu;
    Waterfalls::SprayCapsule              curSpray;
    std::array<Tempest::Vec4, MaxPlunges> curPlunges      = {};
    std::array<Tempest::Vec4, MaxPlunges> curPlungeDirs   = {};
    uint32_t                              curQuadCount    = 0u;
    uint32_t                              curEmitterCount = 0u;
    uint8_t                               curSlot         = 0u;
    bool                                  simResetPending = true;
    uint64_t                              lastEmitterKey  = 0u;
    std::array<Tempest::StorageBuffer, MaxFrames> mistSsbo;
    std::array<Tempest::StorageBuffer, MaxFrames> emitterSsbo;
    std::array<uint64_t, MaxFrames>               uploadedKey        = {};
    std::array<uint64_t, MaxFrames>               uploadedEmitterKey = {};
    Tempest::StorageBuffer                        particleSsbo;
  };
