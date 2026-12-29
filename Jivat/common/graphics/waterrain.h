#pragma once

#include <Tempest/Vec>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

class LiveWater;
class WaterMap;

// Rain on water: its strength, where a roof or a bridge keeps it off, and where drops splash near the camera
// (water_rain.glsl draws the rings).
//   - the strength follows the weather over a few seconds, so rings thin out and do not vanish
//   - a cell of the shelter map is asked for once when it comes near, by a ray from the water up, a few a frame; then
//     the map is gone over again slowly, for what streams in or breaks
// Without rain it casts no ray and holds nothing.
class WaterRain final {
  public:
    static constexpr int32_t  Side       = 64;     // cells; water_rain.glsl has both
    static constexpr float    CellCm     = 75.f;
    static constexpr float    FadeSec    = 2.5f;   // from none to full rain
    static constexpr float    SkyCm      = 4500.f; // a roof higher than this keeps no rain off
    static constexpr float    OverCm     = 30.f;   // the ray starts over the waves
    static constexpr uint32_t RaysAFrame = 96, LooksAFrame = 512, AgainAFrame = 8;
    static constexpr float    SplashCm   = 600.f;  // splashes stay this near
    static constexpr float    SplashRate = 260.f;  // 1/s in full rain
    static constexpr uint32_t MaxSplashes = 12;    // a frame

    // Whether something stands between two points; nothing while the ground there is not loaded.
    using Blocked = std::function<std::optional<bool>(const Tempest::Vec3& from, const Tempest::Vec3& to)>;
    using Words   = std::array<uint32_t, size_t(Side)*size_t(Side)/32u>; // a bit a cell, by its address

    // live: the solver's water, which has the true level; without it the map's counts.
    void setWater(std::shared_ptr<const WaterMap> map, std::shared_ptr<const LiveWater> live);
    void update(const Tempest::Vec3& camera, uint64_t tickCount, float rain, const Blocked& blocked);

    float        strength() const { return strong; }
    // World cell of the map's corner.
    int32_t      cornerX() const { return x0; }
    int32_t      cornerZ() const { return z0; }
    const Words& roof()    const { return bits; }
    bool         roofAt(float x, float z) const;
    // Of this frame, on the water's surface, cm.
    std::span<const Tempest::Vec3> splashes() const { return drops; }
    uint32_t     raysCast() const { return rays; } // this frame

  private:
    struct Cell {
      int32_t x = 0, z = 0;
      bool    known = false;
      };

    static size_t slotOf(int32_t x, int32_t z) { return size_t(z & (Side-1))*size_t(Side) + size_t(x & (Side-1)); }
    void  follow(const Tempest::Vec3& camera);
    bool  look  (int32_t x, int32_t z, float cameraY, const Blocked& blocked);
    void  splash(const Tempest::Vec3& camera, float passed);
    float random();

    std::shared_ptr<const WaterMap>  map;
    std::shared_ptr<const LiveWater> live;
    float                            strong = 0.f;
    uint64_t                         lastTick = 0;
    int32_t                          x0 = 0, z0 = 0;
    std::vector<Cell>                cells; // by slot
    Words                            bits = {};
    size_t                           unknown = 0, again = 0;
    uint32_t                         rays = 0;
    float                            due = 0.f; // splashes
    uint32_t                         seed = 1;
    std::vector<Tempest::Vec3>       drops;
  };
