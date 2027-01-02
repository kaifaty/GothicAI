#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/StorageBuffer>
#include <Tempest/StorageImage>
#include <Tempest/Vec>

#include "graphics/riverstate.h"
#include "graphics/watercascade.h"
#include "graphics/watersplash.h"
#include "physics/livewater.h"
#include "resourcetypes.h"

#include <array>
#include <cstdint>
#include <future>
#include <memory>
#include <span>
#include <utility>
#include <vector>

class Shaders;
class WaterMap;

// Shallow water around the camera on the GPU and the surface drawn from it
// (reports/engine/2026-12-26-fluid-simulation-research/README.md, stages 2 and 3).
//   - 512x512 cells of 25 cm: depth R32F, velocity RG16F on the cell faces, one step per 1/60 s of game time
//   - the window follows the camera by whole cells. New strips and a jump are filled from the WaterMap, and towards
//     the edge the water returns to the map
//   - standing water holds the map's level: it feeds the rivers that leave it and swallows those that enter
//   - another thread reads the WaterMap. A whole window goes to the GPU over several frames and shows once it is there
//   - the surface is a grid of 4 m tiles in three densities. It takes the place of the world's own water sheets inside
//     (shownX(),shownZ(),ShownCm), except for those with a water material of their own
//   - foam is born where the stream loses energy and the water carries it; the ground remembers where water was
//   - what goes over the edge of a baked fall leaves the water and comes back where the fall lands (watercascade.h)
//   - bodies push the water and learn its level and velocity through LiveWater
// It holds no memory and records no pass until something needs it and the map has water in the window.
class WaterSolver final {
  public:
    static constexpr int32_t GridSize  = 512;
    static constexpr float   CellCm    = 25.f;
    static constexpr float   StepSec   = 1.f/60.f;
    static constexpr int32_t SnapCells = 8;
    static constexpr int     MaxSteps  = 4; // per frame; a longer frame slows the water down
    static constexpr uint32_t ListSteps = 8; // between two lists of the groups in work
    static constexpr int32_t TileCells = 16;
    static constexpr int32_t EdgeCells = SnapCells;                              // of the window without a surface
    static constexpr int32_t TileCount = (GridSize - 2*EdgeCells)/TileCells;     // a side
    static constexpr uint32_t Densities = 3;                                     // of a tile's grid
    static constexpr uint32_t MaxSprays = 64;                                    // a frame
    static constexpr float   KeepsSheet = 255.f; // Cell::look of water with a material of its own, which stays its sheet
    static constexpr float   ShownCm   = float(TileCount*TileCells)*CellCm;

    struct Tuning {
      float manning = 0.045f; // bed roughness
      float haste   = 3.f;    // times steeper than it is a river runs; its own slope gives half the pace the owner chose
      float hold    = 1.f;    // 1/s, pull of standing water to the map's level
      float level   = 0.3f;   // 1/s, the same for a river that stands above it
      float feed    = 0.02f;  // 1/s, for one far below it (water_solver.comp)
      };

    // A place where water breaks up into drops.
    struct Spray {
      Tempest::Vec4 pos;      // cm; w: the head the water loses there, m/s
      Tempest::Vec4 velocity; // of the water, m/s
      };

    // The solver's state against the map, read back from the GPU for the bench and the tests.
    struct Report {
      size_t   wet = 0, notFinite = 0;
      double   volume = 0;                                  // m3
      float    lowest = 0.f;                                // m, the smallest depth
      float    fastest = 0.f;                               // m/s
      float    edgeStep = 0.f;                              // m, largest level difference to the steady river or the map on the window's rim
      std::array<float,3> lake = {}, river = {};            // m over the map's level, p5, median, p95
      float    lakeSpeed = 0.f;                             // m/s, p95
      std::array<float,2> riverSpeed = {}, mapSpeed = {};   // m/s, median and p90
      size_t   lakeCells = 0, riverCells = 0;
      size_t   spilled = 0, dried = 0;                      // cells wet only in the solver or only in the map
      };

    WaterSolver();
    ~WaterSolver();

    // Cell::look by the map's material.
    static std::shared_ptr<const std::vector<float>> looksOf(const WaterMap& map);
    // The world's water, set once while the world loads.
    void setMap(std::shared_ptr<const WaterMap> water, std::shared_ptr<const std::vector<float>> looks);
    void setLive(std::shared_ptr<LiveWater> water) { live = std::move(water); }
    // What the water of a new cell starts from and returns to at the window's rim. Without it the map.
    void setRivers(std::shared_ptr<const RiverStateLoad> state) { rivers = std::move(state); }

    // Follows the camera, gathers the cells to fill and the steps of game time to take. Without a need or water in the
    // window it lets its memory go.
    void update(const Tempest::Vec3& camera, uint64_t tickCount, bool needed);
    void record(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId,
                const Tempest::StorageBuffer& scene);
    void drawSurface(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders) const;

    // Whether this frame has the solver's water. Changes in update() alone.
    bool active() const { return shown; }
    // Nothing is on its way from the map to the GPU.
    bool settled() const { return !job.valid() && fills.empty() && (shown || !running); }
    // World position of the corner of the drawn surface, cm.
    float shownX() const { return (float(x0 + EdgeCells) + 0.5f)*CellCm; }
    float shownZ() const { return (float(z0 + EdgeCells) + 0.5f)*CellCm; }
    // World cell of the window's corner.
    int32_t originX() const { return x0; }
    int32_t originZ() const { return z0; }

    const Tempest::StorageImage& depth()    const { return depthImg[depthCur]; }       // m
    const Tempest::StorageImage& velocity() const { return velocityImg[velocityCur]; } // m/s
    const Tempest::StorageImage& bed()      const { return bedImg; }                   // m
    const Tempest::StorageImage& rest()     const { return restImg; }
    // Where nobody disturbs the water: depth over the one at rest (m), velocity (m/s), foam or -1 where only the map is known.
    const Tempest::StorageImage& steady()   const { return steadyImg; }
    // The surface: its height and that of the map's water (cm, below -1e4 where there is none), carried a little way
    // under the banks; the waves' amplitude (cm); the depth (m).
    const Tempest::StorageImage& surface()  const { return surfaceImg; }
    const Tempest::StorageImage& flow()     const { return flowImg; }                  // slope and velocity along x, z
    const Tempest::StorageImage& foam()     const { return foamImg[foamCur]; }         // 0..1
    // Per cell the height water reached (cm) and when it was last there, in seconds of now().
    const Tempest::StorageBuffer& trace()   const { return traceBuf; }
    float now() const { return float(stepId)*StepSec; }
    // Where drops fly since the last call, a few frames late.
    std::vector<Spray> takeSpray() { return std::exchange(sprayed, {}); }

    // Foam that a splash leaves, from the next step on.
    void addFoam(const WaterSplash::Foam& foam);

    // Share of the solver in the visible level this far from the camera along x or z, whichever is more. The rest is
    // the steady river, else the map, so that neither the rim nor a strip that has just come in shows
    // (water_solver_view.glsl has the same).
    static float share(float distanceCm);

    // The baked falls, set once with the map. What goes over their edges leaves the solver; takeFallen() has it by fall
    // since the last call, a few frames late, and land() brings it back.
    void setFalls(std::span<const WaterCascade::Fall> list);
    WaterCascade::Volumes takeFallen() { return std::exchange(fallen, {}); }
    void land(std::span<const WaterCascade::Arrival> list);

    // Waits for the GPU.
    Report report() const;

    Tuning tuning;

  private:
    struct Push {
      int32_t  originX = 0, originZ = 0;
      int32_t  sizeX = 0, sizeZ = 0;
      uint32_t offset = 0;
      float    drag = 0.f, haste = 1.f, hold = 0.f, level = 0.f, feed = 0.f;
      uint32_t stepId = 0;
      };
    static_assert(sizeof(Push) == 44);

    struct Fill {
      int32_t  x = 0, z = 0, w = 0, h = 0;
      uint32_t offset = 0;
      };
    // What the GPU takes from a WaterMap::Column and the river's state there.
    struct Cell {
      float bed = 0.f, depth = 0.f, currentX = 0.f, currentZ = 0.f, hold = 0.f;
      float look = 0.f;       // 0 without water, KeepsSheet, else the waves' amplitude + 1 cm; of 255
      float now  = 0.f;       // the depth of the steady river, else that at rest
      float nowX = 0.f, nowZ = 0.f;
      float foam = -1.f;      // -1: no river is known here
      };
    static_assert(sizeof(Cell) == 40);
    struct Job {
      int32_t           fromX = 0, fromZ = 0, x = 0, z = 0; // the window before and after
      bool              whole = false, dry = false;
      const RiverState* state = nullptr; // what the cells were read from
      std::vector<Fill> fills;
      std::vector<Cell> cells;
      };

    static Job read(const WaterMap& map, const std::vector<float>& looks, Job job);
    void take(Job&& done, uint64_t tickCount);
    void upload(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId);
    void step(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders);
    void pushWater(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId);
    void readLive (uint8_t fId);
    void askLive  (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId);
    void readSpray(uint8_t fId);
    void readFalls(uint8_t fId);
    struct Landing { // a block and the water that lands within reach of it
      int32_t  x = 0, z = 0;
      uint32_t first = 0, count = 0;
      };
    static constexpr size_t LandingBlocks = 9; // within reach of one arrival
    void landWater(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId);
    void moveFoam (Tempest::Encoder<Tempest::CommandBuffer>& cmd, const Shaders& shaders, uint8_t fId,
                   const Tempest::StorageBuffer& scene, float passed);
    bool fallsHere() const; // the edge of one is in the window
    bool inWindow (LiveWater::Block b) const;
    void allocate();
    void release();

    static constexpr size_t MaxSplashed = 16;
    static constexpr size_t MaxPushed = 2u*LiveWater::MaxBodies*4u*4u; // blocks the bodies of two frames reach, each 4 m wide at most

    std::shared_ptr<const WaterMap> map;
    std::shared_ptr<LiveWater>      live;
    std::shared_ptr<const RiverStateLoad> rivers;
    std::vector<LiveWater::Body>    pushed;              // the bodies the water has felt last
    bool                            pushedKnown = false; // since the window was filled
    bool                            liveDue     = false; // the water has changed since it was read last
    std::shared_ptr<const std::vector<float>> looks; // looksOf(map)
    std::future<Job>                job;
    bool                            running = false; // has its memory
    bool                            whole   = false; // the window is complete
    const RiverState*               state   = nullptr; // of rivers, that the window was filled with
    bool                            shown   = false; // since this frame's update
    Tempest::Vec3                   focus;
    int32_t                         x0 = 0, z0 = 0;
    bool                            dry = false; // no water in the window at (dryX,dryZ)
    int32_t                         dryX = 0, dryZ = 0;
    uint64_t                        lastTick = 0;
    double                          pending = 0; // s
    int                             steps = 0;
    std::vector<Fill>               fills;
    std::vector<Cell>               cells;

    Tempest::StorageImage           depthImg[2], velocityImg[2], bedImg, restImg, steadyImg, lookImg;
    Tempest::StorageImage           surfaceImg, flowImg;
    Tempest::StorageImage           foamImg[2];
    uint32_t                        foamCur = 0;
    Tempest::StorageBuffer          traceBuf, sprays;
    Tempest::StorageBuffer          tiles, draws; // visible tiles by density, and an indirect draw for each
    // By 8x8 cells: the last step with water, the surface's bounds, and the list of those in work with its dispatch.
    Tempest::StorageBuffer          wet, bounds, groups;
    uint32_t                        stepId = 0, listStep = 0;
    bool                            listed = false; // the list fits the window
    uint32_t                        depthCur = 0, velocityCur = 0;
    Tempest::StorageBuffer          uploads[ResourceTypes::MaxFramesInFlight];
    size_t                          uploadSize[ResourceTypes::MaxFramesInFlight] = {};
    struct LiveFrame {
      Tempest::StorageBuffer        bodies, reach; // displaced water and the blocks it reaches
      Tempest::StorageBuffer        asked, cells;
      std::vector<LiveWater::Block> blocks;        // on their way back in cells
      Tempest::StorageBuffer        spray, splashes;
      bool                          hasSpray = false;
      Tempest::StorageBuffer        arrivals, landing; // water that lands and the blocks it reaches
      Tempest::StorageBuffer        taken;
      bool                          hasTaken = false;
      };
    LiveFrame                       liveFrames[ResourceTypes::MaxFramesInFlight];
    std::vector<LiveWater::Cells>   answer;
    std::vector<Spray>              sprayed;
    std::vector<WaterSplash::Foam>  splashed;    // since the last step
    std::vector<WaterCascade::Fall> falls;
    std::vector<WaterCascade::Arrival> landed;   // since the last step
    Tempest::StorageBuffer          fallList, taken;
    static constexpr uint32_t TakenFrames = 3;
    uint32_t takenAge = 0;
    std::array<uint32_t, WaterCascade::MaxFalls> takenBefore = {}; // the GPU's counters go round
    WaterCascade::Volumes           fallen = {};
  };
