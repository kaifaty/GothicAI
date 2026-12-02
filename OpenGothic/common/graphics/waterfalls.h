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

// GPU instance struct shared verbatim with shader/water/waterfall_mist.{vert,frag} (64 bytes, std430).
struct MistQuad {
  float posRadius[4] = {}; // xyz: base emitter world pos (cm), w: billboard/ring half-size (cm)
  float dirParams[4] = {}; // xyz: outward/upward drift velocity (cm/s), w: cycle speed (1/s)
  float anim[4]      = {}; // x: phase [0..1), y: seed, z: base opacity [0..1], w: soft depth fade (cm)
  uint32_t mode      = 0u; // 0 = rolling mist, 1 = plunge foam collar, 2 = ballistic spray, 3 = boiling 3D cauldron, 4 = falling cascade veil
  float pad[3]       = {}; // pad[0]: aspect ratio (Y/X) for stretched veils (0 -> 1.0), pad[1]: baseWaterY (cm)
  };
static_assert(sizeof(MistQuad)==64, "Waterfalls::MistQuad must be 64 bytes to match std430");

// Clustered waterfall basin extracted automatically from world geometry.
struct Basin {
  Tempest::Vec3 baseCenter   = {}; // plunge-pool waterline center (cm)
  Tempest::Vec3 topCenter    = {}; // cliff crest center (cm)
  Tempest::Vec3 outDir       = {0.f, 0.f, 1.f}; // horizontal outward normal away from cliff
  float         halfWidthCm  = 180.f;
  float         heightCm     = 600.f;
  };

// Lightweight triangle sample collected during chunk/mesh loading.
struct TriSample {
  Tempest::Vec3 center  = {};
  Tempest::Vec3 normal  = {};
  float         minY    = 0.f;
  float         maxY    = 0.f;
  float         area    = 0.f;
  Kind          kind    = Kind::None;
  };

struct SprayCapsule {
  float bottom[4] = {}; // xyz: plunge base (cm), w: horizontal spray radius (cm; 0 = inactive)
  float top[4]    = {}; // xyz: cliff crest (cm), w: wetness strength [0..1]
  };

} // namespace Waterfalls

class WaterfallSystem final {
  public:
    static constexpr float    ActiveDistCm  = 14000.f; // 140 m visibility range for mist & plunge rings
    static constexpr float    SprayDistCm   = 9500.f;  // 95 m range for wet cliff spray capsule
    static constexpr uint32_t MaxQuads      = 384u;
    static constexpr size_t   MaxPlunges    = 4u;
    static constexpr size_t   MaxFrames     = 3u;

    WaterfallSystem() = default;
    ~WaterfallSystem();

    WaterfallSystem(const WaterfallSystem&) = delete;
    WaterfallSystem& operator=(const WaterfallSystem&) = delete;

    // Pure CPU clustering & emitter synthesis (unit-tested without GPU device).
    static std::vector<Waterfalls::Basin> buildBasins(const std::vector<Waterfalls::TriSample>& samples);
    static void buildMistQuads(const std::vector<Waterfalls::Basin>& basins, const Tempest::Vec3& camPos,
                               std::vector<Waterfalls::MistQuad>& outQuads);
    static Waterfalls::SprayCapsule nearestSprayCapsule(const std::vector<Waterfalls::Basin>& basins,
                                                        const Tempest::Vec3& camPos);
    static void nearestPlunges(const std::vector<Waterfalls::Basin>& basins, const Tempest::Vec3& camPos,
                               std::array<Tempest::Vec4, MaxPlunges>& outPlunges,
                               std::array<Tempest::Vec4, MaxPlunges>& outDirs);

    // Thread-safe chunk / mesh triangle registration (called alongside WaterShore in WorldView).
    void addChunk     (ChunkId id, const asset::WorldMesh& mesh);
    void dropChunk    (ChunkId id);
    void addPackedMesh(const PackedMesh& mesh);
    void clear        ();

    // Per-frame update: refreshes active basins, nearest wet spray capsule, lake plunge zones, and mist SSBO.
    void update(uint8_t fId, const Tempest::Vec3& camPos, bool enabled);

    bool                          hasMist()      const { return curQuadCount > 0u && !mistSsbo[curSlot].isEmpty(); }
    uint32_t                      quadCount()    const { return curQuadCount; }
    const Tempest::StorageBuffer& quadBuffer()   const { return mistSsbo[curSlot]; }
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

    uint64_t                              builtEpoch   = 0;
    std::vector<Waterfalls::Basin>        basins;
    std::vector<Waterfalls::MistQuad>     quadsCpu;
    Waterfalls::SprayCapsule              curSpray;
    std::array<Tempest::Vec4, MaxPlunges> curPlunges    = {};
    std::array<Tempest::Vec4, MaxPlunges> curPlungeDirs = {};
    uint32_t                              curQuadCount  = 0u;
    uint8_t                            curSlot      = 0u;
    std::array<Tempest::StorageBuffer, MaxFrames> mistSsbo;
    std::array<uint64_t, MaxFrames>               uploadedKey = {};
  };
