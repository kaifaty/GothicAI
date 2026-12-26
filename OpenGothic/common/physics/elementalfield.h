#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <vector>

class SaveArchive;

// Stage 3 of docs/physics-fx-architecture.md: sparse CPU elemental simulation (Fire / Frost / Water / Wind).
// Zero cost when idle (0 active cells = 0.000 ms CPU). Drives GPU EnvField clipmap and GpuParticles VFX.
namespace ElementalCfg {

inline constexpr float    CellSizeCm = 100.f; // 1.0 m per sparse cell
inline constexpr uint32_t MaxCells   = 2048u; // hard safety cap for unbounded wildfire spread

inline int& iniSwitchStorage()   { static int v = 1;  return v; }
inline int& benchSwitchStorage() { static int v = -1; return v; }

inline void setSwitch(bool on)     { iniSwitchStorage()   = on ? 1 : 0; }
inline void setBenchSwitch(int sw) { benchSwitchStorage() = sw; }

inline bool enabled() {
  if(const int b = benchSwitchStorage(); b >= 0)
    return b != 0;
  static const int env = []() {
    const char* e = std::getenv("OPENGOTHIC_ELEMENTAL_FIELD");
    if(e == nullptr || *e == '\0')
      return -1;
    return std::string_view(e) != "0" ? 1 : 0;
    }();
  if(env >= 0)
    return env != 0;
  return iniSwitchStorage() != 0;
  }

} // namespace ElementalCfg

class ElementalField final {
  public:
    struct Cell final {
      float temp    = 0.f; // [-1..+1]: <0 frost cold, >0 active fire heat
      float fuel    = 0.f; // [0..1]: combustible fuel remaining
      float burn    = 0.f; // [0..1]: scorched/charred scar
      float frost   = 0.f; // [0..1]: accumulated rime/ice crust
      float wet     = 0.f; // [0..1]: moisture (extinguishes fire, speeds freezing 2.4x)
      float updraft = 0.f; // [0..1]: thermal updraft / radial blast impulse
      float groundY = 0.f; // world Y elevation (cm)
      };

    struct Sample final {
      float temp    = 0.f;
      float burn    = 0.f;
      float frost   = 0.f;
      float wet     = 0.f;
      float updraft = 0.f;
      };

    struct CellSnapshot final {
      int32_t ix      = 0;
      int32_t iz      = 0;
      float   heat    = 0.f; // max(0, temp)
      float   burn    = 0.f;
      float   frost   = 0.f;
      float   updraft = 0.f;
      };

    struct FrozenCell final {
      int32_t ix      = 0;
      int32_t iz      = 0;
      float   frost   = 0.f;
      float   groundY = 0.f;
      };

    struct FireLight final {
      Tempest::Vec3 pos       = {};
      float         rangeCm   = 0.f;
      Tempest::Vec3 color     = {};
      float         intensity = 0.f;
      };

    struct VfxEvent final {
      enum class Kind : uint8_t { FireSparks, Steam, FrostMist };
      Kind          kind      = Kind::FireSparks;
      Tempest::Vec3 pos       = {};
      float         intensity = 0.f;
      };

    struct Stats final {
      bool     enabled      = true;
      uint32_t activeCells  = 0u;
      uint32_t burningCells = 0u;
      uint32_t frozenCells  = 0u;
      uint32_t burnedCells  = 0u;
      uint64_t tickUs       = 0u;
      };

    ElementalField() = default;

    void addFire (const Tempest::Vec3& pos, float radiusCm, float intensity = 1.f, float fuel = 1.f);
    void addFrost(const Tempest::Vec3& pos, float radiusCm, float intensity = 1.f);
    void addWater(const Tempest::Vec3& pos, float radiusCm, float wetness = 1.f);
    void setGlobalRain(float rainIntensity01);
    void clear();

    // Pure CPU simulation step. Safe to call in headless tests without GPU.
    void tick(float dtSec, const Tempest::Vec3& windMs, std::vector<VfxEvent>* outVfx = nullptr);

    Sample sample(const Tempest::Vec3& worldPos) const;
    bool   isSlippery(const Tempest::Vec3& worldPos) const;
    bool   empty() const;
    uint64_t epoch() const;
    void   collectSnapshot(std::vector<CellSnapshot>& out) const;
    void   collectFrozenCells(std::vector<FrozenCell>& out, float minFrost = 0.30f) const;
    // The cells' box in world XZ. sample() is zero farther than half a cell from it. False when empty.
    bool   boundsXZ(Tempest::Vec2& lo, Tempest::Vec2& hi) const;
    void   collectFireLights(std::vector<FireLight>& out, float timeSec, uint32_t maxLights = 8u) const;
    Stats  stats() const;

    // Optional save archive entry `worlds/<WORLD>/elemental-field` (skipped when empty).
    void   save(SaveArchive& fout) const;
    void   load(SaveArchive& fin);

    static int32_t  worldToCell(float cm);
    static uint64_t packKey(int32_t ix, int32_t iz);
    static void     unpackKey(uint64_t key, int32_t& outIx, int32_t& outIz);

  private:
    friend struct ElementalFieldPerfContract;

    struct Entry final {
      uint64_t key = 0u;
      Cell     cell{};
      };

    struct HeatTransfer final {
      uint64_t key     = 0u;
      float    deltaT  = 0.f;
      float    groundY = 0.f;
      };

    struct HotCell final {
      Tempest::Vec3 pos  = {};
      float         heat = 0.f;
      };

    struct Cluster final {
      Tempest::Vec3 seedPos = {};
      Tempest::Vec3 sumPos  = {};
      float         sumW    = 0.f;
      float         maxHeat = 0.f;
      uint32_t      count   = 0u;
      };

    static constexpr uint32_t EmptySlot = 0xFFFFFFFFu;

    static uint64_t hashKey64(uint64_t k) noexcept;
    void            rehash(size_t newBucketCount);
    const Cell*     findCell(uint64_t key) const noexcept;
    Cell*           findOrInsertCell(uint64_t key, bool& outInserted);
    bool            eraseKey(uint64_t key) noexcept;

    mutable std::mutex           sync;
    std::vector<Entry>           entries;
    std::vector<uint32_t>        buckets;
    std::vector<HeatTransfer>    scratchTransfers;
    std::vector<uint64_t>        scratchToErase;
    mutable std::vector<HotCell> scratchHot;
    mutable std::vector<Cluster> scratchClusters;
    uint64_t                     stateEpoch    = 0u;
    float                        globalRain    = 0.f;
    uint32_t                     stepCounter   = 0u;
    Stats                        lastStats;
  };
