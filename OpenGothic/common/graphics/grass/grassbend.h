#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

class SceneGlobals;

// Multi-actor elastic GPU grass bending & trample trail field (GrassAuto v2,
// reports/render-features/2026-12-04-grass-auto-v2/README.md).
//
// Maintains a camera-centered integer-snapped 256x256 RGBA16F ping-pong grid (32x32 m, 12.5 cm/texel):
//   R, G : horizontal bend vector (world XZ tangent added to grass.vert Tilt::b)
//   B    : elastic squash [0..1] (slight vertical compression under footsteps)
//   A    : last actor foot height Y (cm), used in grass.vert to reject bridges/ledges (|root.y - footY| > 130 cm)
//
// Two-phase frame contract (matches RiverSystem):
//   1) prepare(scene, camPos, tickCount, active) before commitUbo: updates UboGlobal grassBendGrid/Prev & actor SSBO.
//   2) dispatch(cmd) before drawGBuffer (inside WorldView::prepareGrass): runs grass_bend.comp into curIdx.
namespace GrassBend {

constexpr uint32_t GridSize       = 256u;
constexpr float    ExtentCm       = 3200.f;                         // 32 x 32 m around camera
constexpr float    CellSizeCm     = ExtentCm / float(GridSize);     // 12.5 cm / texel
constexpr float    InvExtentCm    = 1.f / ExtentCm;
constexpr uint32_t MaxActors      = 16u;                            // hero + up to 15 nearby NPCs/monsters
constexpr float    HeightBandCm   = 130.f;                          // vertical bridge/ledge isolation
constexpr float    RecoveryTauSec = 1.9f;                           // elastic spring-back time constant (s)
constexpr float    SquashTauSec   = 2.3f;                           // trample squash spring-back (s)

struct ActorInput final {
  uint64_t id       = 0;
  float    x        = 0.f;
  float    y        = 0.f;
  float    z        = 0.f;
  float    radiusCm = 75.f;
  };

struct ActorGpu final {
  float posRad[4] = {}; // xyz: world pos (cm), w: bend radius (cm)
  float velPad[4] = {}; // x: vx (cm/s), y: speed (cm/s), z: vz (cm/s), w: active (1 or 0)
  };
static_assert(sizeof(ActorGpu) == 32u, "GrassBend::ActorGpu std430 stride");

struct Push final {
  float    originX      = 0.f;
  float    originZ      = 0.f;
  float    cellSizeCm   = CellSizeCm;
  float    bendDecay    = 1.f;
  float    squashDecay  = 1.f;
  int32_t  shiftX       = 0;
  int32_t  shiftZ       = 0;
  uint32_t actorCount   = 0;
  uint32_t clearAll     = 0;
  uint32_t pad[3]       = {};
  };
static_assert(sizeof(Push) == 48u, "GrassBend::Push stride");

inline void snapGridOrigin(float camX, float camZ, int32_t& cellX, int32_t& cellZ, float& originX, float& originZ) {
  cellX   = int32_t(std::floor((camX - 0.5f * ExtentCm) / CellSizeCm + 0.5f));
  cellZ   = int32_t(std::floor((camZ - 0.5f * ExtentCm) / CellSizeCm + 0.5f));
  originX = float(cellX) * CellSizeCm;
  originZ = float(cellZ) * CellSizeCm;
  }

inline float decayFactor(float dtSec, float tauSec) {
  if(dtSec <= 0.f)
    return 1.f;
  return std::exp(-std::clamp(dtSec, 0.f, 0.25f) / std::max(tauSec, 0.05f));
  }

// Where the actors stood at the last tick, for their velocity: the blades part along it.
class ActorTrack final {
  public:
    void clear() { count = 0; }

    // Fills all MaxActors records of `out`, the ones past n empty. An actor without an id, a new one and one that has
    // gone over 4 m in the tick (a teleport) stand still. A paused game (dtSec 0) keeps the last places.
    void update(const ActorInput* in, uint32_t n, float dtSec, ActorGpu* out) {
      std::array<Place, MaxActors> next;
      uint32_t                     nextCount = 0;
      for(uint32_t i = 0; i < n; ++i) {
        const ActorInput& src = in[i];
        ActorGpu&         dst = out[i];
        dst = {{src.x, src.y, src.z, std::clamp(src.radiusCm, 35.f, 160.f)}, {0.f, 0.f, 0.f, 1.f}};
        if(src.id == 0u)
          continue;
        if(const Place* was = dtSec > 1e-4f ? find(src.id) : nullptr) {
          const float dx = src.x - was->x, dz = src.z - was->z, dist = std::hypot(dx, dz);
          if(dist < 400.f) {
            dst.velPad[0] = dx / dtSec;
            dst.velPad[1] = dist / dtSec;
            dst.velPad[2] = dz / dtSec;
            }
          }
        next[nextCount++] = {src.id, src.x, src.z};
        }
      for(uint32_t i = n; i < MaxActors; ++i)
        out[i] = {};
      if(dtSec > 0.f || count == 0u) {
        prev  = next;
        count = nextCount;
        }
      }

  private:
    struct Place final {
      uint64_t id = 0;
      float    x  = 0.f, z = 0.f;
      };
    // the last of the places with this id
    const Place* find(uint64_t id) const {
      for(uint32_t i = count; i-- > 0;)
        if(prev[i].id == id)
          return &prev[i];
      return nullptr;
      }

    std::array<Place, MaxActors> prev  = {};
    uint32_t                     count = 0;
  };

inline bool isWithinHeightBand(float rootY, float actorFootY) {
  return std::fabs(rootY - actorFootY) <= HeightBandCm;
  }

} // namespace GrassBend

class GrassBendField final {
  public:
    GrassBendField() = default;
    ~GrassBendField();

    void setActors(const GrassBend::ActorInput* actors, size_t count);
    void reset();

    void prepare(SceneGlobals& scene, const Tempest::Vec3& camPos, uint64_t tickCount, bool active);
    void dispatch(Tempest::Encoder<Tempest::CommandBuffer>& cmd);

    const Tempest::StorageImage* currentTex() const { return activeNow && allocated ? &tex[curIdx] : nullptr; }
    const Tempest::StorageImage* prevTex()    const { return activeNow && allocated ? &tex[prevIdx] : nullptr; }
    bool                         isActive()   const { return activeNow && allocated; }

  private:
    void ensureResources();

    std::array<GrassBend::ActorInput, GrassBend::MaxActors> rawActors = {};
    std::array<GrassBend::ActorGpu,   GrassBend::MaxActors> actorsCpu = {};
    GrassBend::ActorTrack                                   track;
    uint32_t               actorCount      = 0;

    bool                   allocated       = false;
    bool                   primed          = false;
    bool                   activeNow       = false;
    bool                   pendingDispatch = false;
    uint8_t                readIdx         = 0;
    uint8_t                curIdx          = 0;
    uint8_t                prevIdx         = 0;
    int32_t                gridCellX       = 0;
    int32_t                gridCellZ       = 0;
    uint64_t               lastTick        = uint64_t(-1);
    Tempest::Vec4          curGrid         = {};
    Tempest::Vec4          prevGrid        = {};
    GrassBend::Push        pendingPush     = {};

    Tempest::StorageImage  tex[2];
    Tempest::StorageBuffer actorSsbo;
  };
