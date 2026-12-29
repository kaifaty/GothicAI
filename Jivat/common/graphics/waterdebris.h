#pragma once

#include <Tempest/Vec>

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

class RiverStateLoad;

// Leaves and twigs that rivers carry past the camera: where new ones come into view. GpuParticles moves them with the
// solver's water (gpu_particles_sim.comp), and there they end as well.
//   - they appear anywhere on a river that runs, so many a square metre, and fade in and out
//   - standing water and the sea have none
class WaterDebris final {
  public:
    static constexpr float    ReachCm   = 3000.f; // from the camera along x and z
    static constexpr float    PerM2     = 0.1f;   // of a river
    static constexpr float    LifeSec   = 30.f;   // on average
    static constexpr float    SlowestMs = 0.2f;   // water that carries any
    static constexpr float    LevelCm   = 1500.f; // over or under the camera

    struct Piece {
      Tempest::Vec3 pos;                          // cm, on the water
      float         life = 0.f;                   // s
      bool          twig = false;
      };

    void setRivers(std::shared_ptr<const RiverStateLoad> state) { rivers = std::move(state); lastTick = 0; }
    // The pieces that come with this frame. After a jump all that would be there by now.
    std::span<const Piece> update(const Tempest::Vec3& camera, uint64_t tickCount, bool on);

  private:
    float random();

    std::shared_ptr<const RiverStateLoad> rivers;
    std::vector<Piece>                    pieces;
    Tempest::Vec3                         last;
    uint64_t                              lastTick = 0; // 0: nothing floats yet
    float                                 due = 0.f;    // places to look at
    uint32_t                              seed = 1;
  };
