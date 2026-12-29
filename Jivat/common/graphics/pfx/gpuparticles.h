#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/StorageBuffer>
#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <vector>

#include "asset/material.h"
#include "resourcetypes.h"

class SceneGlobals;

// Stage 1 of docs/physics-fx-architecture.md: GPU compute particle & micro-debris pool (zero readback,
// Vulkan + Apple Metal via Tempest dispatchIndirect/drawIndirect, WorldWind + FoliageFront + curl-noise
// + screen-space depth/normal collisions).
namespace GpuPfx {

inline constexpr uint32_t Capacity             = 65536u;
inline constexpr uint32_t MaxSpawnCmdsPerFrame = 256u;

// Byte offsets inside GpuPfxCounters (matches shader/particles/gpu_particles_common.glsl)
inline constexpr size_t OffsetEmitDispatch = 8u * sizeof(uint32_t);  // 32
inline constexpr size_t OffsetSimDispatch  = 12u * sizeof(uint32_t); // 48
inline constexpr size_t OffsetDrawAdd      = 16u * sizeof(uint32_t); // 64
inline constexpr size_t OffsetDrawAlpha    = 20u * sizeof(uint32_t); // 80
inline constexpr size_t CountersBytes      = 24u * sizeof(uint32_t); // 96

enum class Kind : uint32_t {
  Sparks      = 0u,
  Embers      = 1u,
  Snow        = 2u,
  Steam       = 3u,
  DebrisWood  = 4u,
  DebrisStone = 5u,
  DebrisIce   = 6u,
  Water       = 7u, // drops of whitewater (WaterSolver::takeSpray)
  Leaf        = 8u, // floats on the solver's water (WaterDebris)
  Twig        = 9u, // the same
  };

enum Flags : uint32_t {
  FlagAdditive = 1u << 0u,
  FlagStretch  = 1u << 1u,
  FlagBounce   = 1u << 2u,
  FlagLit      = 1u << 3u,
  FlagSoft     = 1u << 4u,
  FlagSpin     = 1u << 5u,
  };

struct ParticleGpu final {
  Tempest::Vec4 posLife;
  Tempest::Vec4 velMaxLife;
  Tempest::Vec4 color;
  Tempest::Vec4 meta;
  };
static_assert(sizeof(ParticleGpu) == 64);

struct SpawnCmdGpu final {
  Tempest::Vec4 posRadius;
  Tempest::Vec4 dirSpread;
  Tempest::Vec4 speedLife;
  Tempest::Vec4 colorStart;
  uint32_t      prefixOffset = 0u;
  uint32_t      count        = 0u;
  uint32_t      kindFlagsMin = 0u; // kind | (flags << 8) | (sizeMin01mm << 16)
  uint32_t      seedMax      = 0u; // seed16 | (sizeMax01mm << 16)
  };
static_assert(sizeof(SpawnCmdGpu) == 80);

struct SpawnParams final {
  Kind          kind          = Kind::Sparks;
  Tempest::Vec3 pos           = {};
  float         radius        = 8.f;
  Tempest::Vec3 dir           = {0.f, 1.f, 0.f};
  float         spread        = 0.7f;
  float         speedMin      = 180.f;
  float         speedMax      = 420.f;
  float         lifeMin       = 0.45f;
  float         lifeMax       = 1.25f;
  float         sizeMin       = 0.9f;
  float         sizeMax       = 1.8f;
  uint32_t      flags         = FlagAdditive | FlagStretch | FlagBounce;
  uint32_t      count         = 16u;
  Tempest::Vec4 color         = {1.0f, 0.58f, 0.14f, 0.95f};
  };

// Deterministic CPU mirror of gpu_particles_prepare.comp quota math (tested by gothic-gpuparticles-test).
struct QuotaPlan final {
  uint32_t granted    = 0u;
  uint32_t newDead    = 0u;
  uint32_t deadBase   = 0u;
  uint32_t aliveBase  = 0u;
  uint32_t newAliveIn = 0u;
  uint32_t emitGroups = 0u;
  uint32_t simGroups  = 0u;
  };

inline QuotaPlan planQuota(uint32_t requested, uint32_t deadCount, uint32_t aliveCountIn,
                           uint32_t capacity = Capacity) {
  const uint32_t avail   = std::min(deadCount, capacity);
  const uint32_t aliveIn = std::min(aliveCountIn, capacity);
  const uint32_t space   = capacity - aliveIn;
  const uint32_t granted = std::min(requested, std::min(avail, space));
  QuotaPlan q;
  q.granted    = granted;
  q.newDead    = avail - granted;
  q.deadBase   = q.newDead;
  q.aliveBase  = aliveIn;
  q.newAliveIn = aliveIn + granted;
  q.emitGroups = (granted + 63u) / 64u;
  q.simGroups  = (q.newAliveIn + 63u) / 64u;
  return q;
  }

inline uint16_t packSize01mm(float cm) {
  const float scaled = std::clamp(cm * 100.f, 0.f, 65535.f);
  return uint16_t(std::lround(scaled));
  }

inline SpawnCmdGpu packSpawnCmd(const SpawnParams& p, uint32_t prefixOffset, uint32_t seed) {
  SpawnCmdGpu c;
  c.posRadius  = Tempest::Vec4(p.pos.x, p.pos.y, p.pos.z, std::max(0.f, p.radius));
  Tempest::Vec3 d = p.dir;
  const float len = d.length();
  if(len > 1e-5f)
    d /= len;
  else
    d = Tempest::Vec3(0.f, 1.f, 0.f);
  c.dirSpread    = Tempest::Vec4(d.x, d.y, d.z, std::clamp(p.spread, 0.f, 1.f));
  const float s0 = std::max(0.f, std::min(p.speedMin, p.speedMax));
  const float s1 = std::max(s0,  std::max(p.speedMin, p.speedMax));
  const float l0 = std::max(0.05f, std::min(p.lifeMin, p.lifeMax));
  const float l1 = std::max(l0,    std::max(p.lifeMin, p.lifeMax));
  c.speedLife    = Tempest::Vec4(s0, s1, l0, l1);
  c.colorStart   = p.color;
  c.prefixOffset = prefixOffset;
  c.count        = p.count;
  const uint32_t minPack = uint32_t(packSize01mm(std::min(p.sizeMin, p.sizeMax)));
  const uint32_t maxPack = uint32_t(packSize01mm(std::max(p.sizeMin, p.sizeMax)));
  c.kindFlagsMin = (uint32_t(p.kind) & 0xFFu) | ((p.flags & 0xFFu) << 8u) | (minPack << 16u);
  c.seedMax      = (seed & 0xFFFFu) | (maxPack << 16u);
  return c;
  }

inline SpawnParams preset(Kind kind, const Tempest::Vec3& pos, uint32_t count) {
  SpawnParams p;
  p.kind  = kind;
  p.pos   = pos;
  p.count = count;
  switch(kind) {
    case Kind::Sparks:
      p.radius   = 10.f;
      p.dir      = {0.f, 1.f, 0.f};
      p.spread   = 0.55f;
      p.speedMin = 190.f;
      p.speedMax = 460.f;
      p.lifeMin  = 0.45f;
      p.lifeMax  = 1.35f;
      p.sizeMin  = 0.9f;
      p.sizeMax  = 1.9f;
      p.flags    = FlagAdditive | FlagStretch | FlagBounce;
      p.color    = {1.0f, 0.55f, 0.14f, 0.95f};
      break;
    case Kind::Embers:
      p.radius   = 18.f;
      p.dir      = {0.f, 1.f, 0.f};
      p.spread   = 0.65f;
      p.speedMin = 35.f;
      p.speedMax = 125.f;
      p.lifeMin  = 1.6f;
      p.lifeMax  = 3.8f;
      p.sizeMin  = 1.1f;
      p.sizeMax  = 2.6f;
      p.flags    = FlagAdditive | FlagBounce;
      p.color    = {1.0f, 0.34f, 0.06f, 0.88f};
      break;
    case Kind::Snow:
      p.radius   = 180.f;
      p.dir      = {0.f, -1.f, 0.f};
      p.spread   = 0.35f;
      p.speedMin = 25.f;
      p.speedMax = 85.f;
      p.lifeMin  = 2.4f;
      p.lifeMax  = 5.2f;
      p.sizeMin  = 1.8f;
      p.sizeMax  = 4.2f;
      p.flags    = FlagBounce | FlagLit | FlagSpin;
      p.color    = {0.86f, 0.92f, 1.0f, 0.85f};
      break;
    case Kind::Steam:
      p.radius   = 16.f;
      p.dir      = {0.f, 1.f, 0.f};
      p.spread   = 0.48f;
      p.speedMin = 24.f;
      p.speedMax = 75.f;
      p.lifeMin  = 1.3f;
      p.lifeMax  = 2.8f;
      p.sizeMin  = 14.f;
      p.sizeMax  = 26.f;
      p.flags    = FlagLit | FlagSoft | FlagSpin;
      p.color    = {0.74f, 0.76f, 0.80f, 0.20f};
      break;
    case Kind::DebrisWood:
      p.radius   = 22.f;
      p.dir      = {0.f, 1.f, 0.f};
      p.spread   = 0.85f;
      p.speedMin = 170.f;
      p.speedMax = 450.f;
      p.lifeMin  = 1.1f;
      p.lifeMax  = 2.6f;
      p.sizeMin  = 2.6f;
      p.sizeMax  = 5.8f;
      p.flags    = FlagBounce | FlagLit | FlagSpin;
      p.color    = {0.36f, 0.24f, 0.13f, 0.96f};
      break;
    case Kind::DebrisStone:
      p.radius   = 20.f;
      p.dir      = {0.f, 1.f, 0.f};
      p.spread   = 0.85f;
      p.speedMin = 150.f;
      p.speedMax = 400.f;
      p.lifeMin  = 1.0f;
      p.lifeMax  = 2.4f;
      p.sizeMin  = 2.4f;
      p.sizeMax  = 5.4f;
      p.flags    = FlagBounce | FlagLit | FlagSpin;
      p.color    = {0.38f, 0.37f, 0.35f, 0.96f};
      break;
    case Kind::DebrisIce:
      p.radius   = 20.f;
      p.dir      = {0.f, 1.f, 0.f};
      p.spread   = 0.85f;
      p.speedMin = 180.f;
      p.speedMax = 460.f;
      p.lifeMin  = 1.1f;
      p.lifeMax  = 2.5f;
      p.sizeMin  = 2.4f;
      p.sizeMax  = 5.6f;
      p.flags    = FlagBounce | FlagLit | FlagSpin;
      p.color    = {0.68f, 0.88f, 1.0f, 0.82f};
      break;
    case Kind::Water:
      p.radius   = 12.f;
      p.dir      = {0.f, 1.f, 0.f};
      p.spread   = 0.45f;
      p.speedMin = 90.f;
      p.speedMax = 230.f;
      p.lifeMin  = 0.30f;
      p.lifeMax  = 0.60f;
      p.sizeMin  = 0.7f;
      p.sizeMax  = 1.9f;
      p.flags    = FlagLit | FlagStretch;
      p.color    = {0.86f, 0.91f, 0.94f, 0.55f};
      break;
    case Kind::Leaf:
    case Kind::Twig:
      p.radius   = 0.f;
      p.speedMin = p.speedMax = 0.f;
      p.lifeMin  = 20.f;
      p.lifeMax  = 40.f;
      p.sizeMin  = kind==Kind::Leaf ? 7.f : 20.f;
      p.sizeMax  = kind==Kind::Leaf ? 12.f : 40.f;
      p.flags    = FlagLit | FlagSpin;
      p.color    = kind==Kind::Leaf ? Tempest::Vec4(0.30f, 0.20f, 0.06f, 1.f) : Tempest::Vec4(0.12f, 0.085f, 0.05f, 1.f);
      break;
    }
  return p;
  }

inline Kind debrisKindForSurface(asset::MaterialGroup surface) {
  return surface == asset::MaterialGroup::WOOD ? Kind::DebrisWood : Kind::DebrisStone;
  }

// Classifies active additive PfxObjects emitters that represent open flames/fires/torches/fire spells
// (excludes candles, smoke, lights, fog, dust and water).
inline bool isFireEmitterName(std::string_view name) {
  if(name.empty())
    return false;
  auto has = [&](std::string_view needle) {
    if(needle.size() > name.size())
      return false;
    for(size_t i = 0; i + needle.size() <= name.size(); ++i) {
      bool ok = true;
      for(size_t j = 0; j < needle.size(); ++j) {
        char a = name[i + j];
        if(a >= 'a' && a <= 'z')
          a = char(a - ('a' - 'A'));
        if(a != needle[j]) {
          ok = false;
          break;
          }
        }
      if(ok)
        return true;
      }
    return false;
    };
  if(has("SMOKE") || has("CANDLE") || has("LIGHT") || has("FOG") || has("MIST") ||
     has("STEAM") || has("DUST") || has("WATER") || has("SPLASH") || has("RAIN") ||
     has("SNOW") || has("SPARK") || has("ASH") || has("HAZE") || has("LAMP") ||
     has("LANTERN"))
    return false;
  return has("FIRE") || has("TORCH") || has("FLAME") || has("PYRO") ||
         has("HEARTH") || has("FORGE") || has("BRAZIER") || has("BURN") ||
         has("CAMP") || has("LAVA") || has("MAGMA");
  }

// Automatic GPU fire embers only belong on un-remastered open wood/brazier fires:
// authored particles.d effects (OWN_CAMP_*, OWN_TORCH_*, OWN_BRAZIER_*) already carry
// their own tuned ember emitters and enclosed lamps/candles/licks must never spray sparks.
inline bool shouldEmitAutoFireEmbers(std::string_view name, bool isOwnContent, bool hasFlipbook) {
  if(isOwnContent || hasFlipbook)
    return false;
  return isFireEmitterName(name);
  }

// Global switch: [INTERNAL] gpuParticles=1, overridden by JIVAT_GPU_PARTICLES=0|1 and bench `gpupfx`.
struct SwitchState final {
  bool ini   = true;
  int  bench = -1; // -1: default, 0: off, 1: on
  };

inline SwitchState& switchState() {
  static SwitchState s;
  return s;
  }

inline bool envSwitch(bool& out) {
  const char* e = std::getenv("JIVAT_GPU_PARTICLES");
  if(e == nullptr)
    return false;
  const std::string_view v = e;
  if(v == "0" || v == "off" || v == "false") {
    out = false;
    return true;
    }
  if(v == "1" || v == "on" || v == "true") {
    out = true;
    return true;
    }
  return false;
  }

inline void setSwitch(bool ini) {
  switchState().ini = ini;
  }

inline void setBenchSwitch(int mode) {
  switchState().bench = mode;
  }

inline bool enabled() {
  const auto& s = switchState();
  if(s.bench >= 0)
    return s.bench != 0;
  bool envVal = s.ini;
  if(envSwitch(envVal))
    return envVal;
  return s.ini;
  }

inline bool parseKind(std::string_view s, Kind& out) {
  if(s == "sparks" || s == "spark")        { out = Kind::Sparks;      return true; }
  if(s == "embers" || s == "ember")        { out = Kind::Embers;      return true; }
  if(s == "snow"   || s == "frost")        { out = Kind::Snow;        return true; }
  if(s == "steam"  || s == "smoke")        { out = Kind::Steam;       return true; }
  if(s == "wood"   || s == "splinters")    { out = Kind::DebrisWood;  return true; }
  if(s == "stone"  || s == "debris")       { out = Kind::DebrisStone; return true; }
  if(s == "ice")                           { out = Kind::DebrisIce;   return true; }
  if(s == "water"  || s == "spray")        { out = Kind::Water;       return true; }
  if(s == "leaf")                          { out = Kind::Leaf;        return true; }
  if(s == "twig")                          { out = Kind::Twig;        return true; }
  return false;
  }

} // namespace GpuPfx

class GpuParticles final {
  public:
    struct Stats final {
      bool     enabled        = false;
      bool     initialized    = false;
      bool     active         = false;
      uint32_t capacity       = GpuPfx::Capacity;
      uint32_t lastFrameCmds  = 0u;
      uint32_t lastFrameSpawn = 0u;
      uint64_t totalSpawned   = 0u;
      uint64_t totalDropped   = 0u;
      uint64_t simUs          = 0u;
      size_t   vramBytes      = 0u;
      size_t   benchEmitters  = 0u;
      };

    explicit GpuParticles(const SceneGlobals& scene);
    ~GpuParticles();

    void emit(const GpuPfx::SpawnParams& params);
    void emitBreakDebris(const Tempest::Vec3& pos, asset::MaterialGroup surface, float impulse);
    void emitFireSparks(const Tempest::Vec3& pos, float rateScale, float dtSec, uint32_t emitterId, float sizeScale = 1.f);

    void addBenchEmitter(GpuPfx::Kind kind, const Tempest::Vec3& pos, float ratePerSec);
    void clearBenchEmitters();
    void clear();

    void tick(uint64_t tickCount);
    // Takes the spawns and the time of the frame; the recording after it reads only these, so a tick may go on
    void prepare(uint8_t fId);
    void simulate(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    void drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);

    const Stats& stats() const { return lastStats; }

  private:
    struct BenchEmitter {
      GpuPfx::Kind  kind    = GpuPfx::Kind::Sparks;
      Tempest::Vec3 pos     = {};
      float         rate    = 0.f;
      float         accum   = 0.f;
      uint32_t      seed    = 0u;
      };

    void ensureBuffers();
    void enqueueLocked(const GpuPfx::SpawnParams& params);

    const SceneGlobals&   scene;
    std::mutex            sync;

    bool                  buffersReady = false;
    bool                  needsInit    = true;
    uint32_t              ping         = 0u;
    uint32_t              frameCounter = 0u;
    uint64_t              lastTick     = uint64_t(-1);
    float                 pendingDtSec = 0.f;
    double                simTimeSec   = 0.0;
    double                activeUntil  = 0.0;

    std::vector<GpuPfx::SpawnCmdGpu> pendingCmds;
    uint32_t                         pendingSpawns = 0u;
    struct Frame final {
      uint32_t cmdCount = 0u;
      uint32_t spawns   = 0u;
      float    dtSec    = 0.f;
      float    timeSec  = 0.f;
      uint32_t seed     = 0u;
      bool     init     = false;
      bool     active   = false;
      };
    Frame                            frame;
    std::vector<GpuPfx::SpawnCmdGpu> frameCmds;
    std::vector<BenchEmitter>        benchEmitters;

    Tempest::StorageBuffer pool;
    Tempest::StorageBuffer deadList;
    Tempest::StorageBuffer alive[2];
    Tempest::StorageBuffer drawAdd;
    Tempest::StorageBuffer drawAlpha;
    Tempest::StorageBuffer counters;
    Tempest::StorageBuffer spawnUpload[ResourceTypes::MaxFramesInFlight];

    Stats                  lastStats;
  };
