#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Vec>

#include "resourcetypes.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

class Shaders;
class WaterMap;

// Shallow water around the camera on the GPU
// (reports/engine/2026-12-26-fluid-simulation-research/README.md, stage 2).
//   - 512x512 cells of 25 cm: depth R32F, velocity RG16F on the cell faces, one step per 1/60 s of game time
//   - the window follows the camera by whole cells. New strips and a jump are filled from the WaterMap, and towards
//     the edge the water returns to the map
//   - standing water holds the map's level: it feeds the rivers that leave it and swallows those that enter
// It holds no memory and records no pass until something needs it and the map has water in the window.
class WaterSolver final {
  public:
    static constexpr int32_t GridSize  = 512;
    static constexpr float   CellCm    = 25.f;
    static constexpr float   StepSec   = 1.f/60.f;
    static constexpr int32_t SnapCells = 8;
    static constexpr int     MaxSteps  = 4; // per frame; a longer frame slows the water down

    struct Tuning {
      float manning = 0.045f; // bed roughness
      float guide   = 0.3f;   // 1/s, pull of a river's velocity to the map's current
      float hold    = 1.f;    // 1/s, pull of standing water to the map's level
      float level   = 0.1f;   // 1/s, the same for a river
      };

    // The solver's state against the map, read back from the GPU for the bench and the tests.
    struct Report {
      size_t   wet = 0, notFinite = 0;
      double   volume = 0;                                  // m3
      float    lowest = 0.f;                                // m, the smallest depth
      float    fastest = 0.f;                               // m/s
      float    edgeStep = 0.f;                              // m, largest level difference to the map on the window's rim
      std::array<float,3> lake = {}, river = {};            // m over the map's level, p5, median, p95
      float    lakeSpeed = 0.f;                             // m/s, p95
      std::array<float,2> riverSpeed = {}, mapSpeed = {};   // m/s, median and p90
      size_t   lakeCells = 0, riverCells = 0;
      size_t   spilled = 0, dried = 0;                      // cells wet only in the solver or only in the map
      };

    WaterSolver();
    ~WaterSolver();

    // The world's water, set once while the world loads.
    void setMap(std::shared_ptr<const WaterMap> water);

    // Follows the camera, gathers the cells to fill and the steps of game time to take. Without a need or water in the
    // window it lets its memory go.
    void update(const Tempest::Vec3& camera, uint64_t tickCount, bool needed);
    void record(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId);

    bool active() const { return running; }
    // World cell of the window's corner.
    int32_t originX() const { return x0; }
    int32_t originZ() const { return z0; }

    const Tempest::StorageImage& depth()    const { return depthImg[depthCur]; }       // m
    const Tempest::StorageImage& velocity() const { return velocityImg[velocityCur]; } // m/s
    const Tempest::StorageImage& bed()      const { return bedImg; }                   // m
    const Tempest::StorageImage& rest()     const { return restImg; }

    // Share of the solver in the visible level this far from the camera along x or z, whichever is more. The rest is
    // the map, so that neither the rim nor a strip that has just come in shows (water_solver_view.glsl has the same).
    static float share(float distanceCm);

    // Waits for the GPU.
    Report report() const;

    Tuning tuning;

  private:
    struct Push {
      int32_t  originX = 0, originZ = 0;
      int32_t  sizeX = 0, sizeZ = 0;
      uint32_t offset = 0;
      float    drag = 0.f, guide = 0.f, hold = 0.f, level = 0.f;
      };
    static_assert(sizeof(Push) == 36);

    struct Fill {
      int32_t  x = 0, z = 0, w = 0, h = 0;
      uint32_t offset = 0;
      };

    void fill(int32_t x, int32_t z, int32_t w, int32_t h);
    void release();

    std::shared_ptr<const WaterMap> map;
    bool                            running = false;
    int32_t                         x0 = 0, z0 = 0;
    bool                            dry = false; // no water in the window at (dryX,dryZ)
    int32_t                         dryX = 0, dryZ = 0;
    uint64_t                        lastTick = 0;
    double                          pending = 0; // s
    int                             steps = 0;
    std::vector<Fill>               fills;
    std::vector<float>              columns; // WaterMap::Column of every fill

    Tempest::StorageImage           depthImg[2], velocityImg[2], bedImg, restImg, limitImg;
    uint32_t                        depthCur = 0, velocityCur = 0;
    Tempest::StorageBuffer          upload[ResourceTypes::MaxFramesInFlight];
    size_t                          uploadSize[ResourceTypes::MaxFramesInFlight] = {};
  };
