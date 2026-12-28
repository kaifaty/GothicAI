#pragma once

#include <Tempest/Point>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

class RiverState;
class RiverStateLoad;

// The solver's water (graphics/watersolver.h) as bodies and characters meet it, and what they do to it.
//   - the WaterMap stays the base. Here is only how far the visible water stands from it and how fast it runs, for the
//     blocks of 8x8 solver cells around those who ask. They come from the GPU a few frames late
//   - without a solver (far away, no rendering) the rivers run as RiverState has them, over the WaterMap
//   - the level never leaps: a new block starts from there, a lost one returns to it at MaxRise
//   - bodies and characters in the water go the other way: the water they displace and their velocity
// Nothing here is saved. Between two calls of advance() everything but ask() is constant, so any thread may read.
class LiveWater final {
  public:
    static constexpr int32_t BlockCells = 8;
    static constexpr float   CellCm     = 25.f;
    static constexpr float   BlockCm    = float(BlockCells)*CellCm;
    static constexpr int32_t Slots      = 64;         // blocks along a side that differ in their address
    static constexpr float   ReachCm    = float(Slots)*0.5f*BlockCm; // of the solver's window from the camera
    static constexpr size_t  MaxBlocks  = 256;
    static constexpr size_t  MaxBodies  = 64;
    static constexpr float   MaxRise    = 100.f;      // cm/s
    static constexpr float   NoWater    = -1e5f;      // rests below hold no water
    static constexpr float   SheetCm    = 100.f;      // levels this close are of one water

    struct Block {
      int32_t x = 0, z = 0;                           // of the world, in blocks
      bool operator==(const Block&) const = default;
      };
    static constexpr size_t  BlockSize  = size_t(BlockCells)*size_t(BlockCells);
    // What the GPU writes for a block (water_live.comp), a plane after a plane so that the CPU takes many cells at once.
    struct Cells {
      std::array<float,BlockSize> offset;             // cm, of the visible water over the map's
      std::array<float,BlockSize> rest;               // cm, the map's water
      std::array<float,BlockSize> speedX, speedZ;     // m/s
      };
    static_assert(sizeof(Cells)==16*BlockSize);

    // What the GPU takes of a body (water_bodies.comp): a round column of water it stands in for.
    struct Body {
      float x = 0.f, z = 0.f;                         // m
      float radius = 0.f, height = 0.f;               // m, the height in the middle
      float speedX = 0.f, speedZ = 0.f;               // m/s
      float drag = 0.f;                               // 1/s
      float level = 0.f;                              // m, of the water it is in: sheets over and under it do not feel it
      bool operator==(const Body&) const = default;
      };
    static_assert(sizeof(Body)==32);

    struct Sample {
      float         rest = 0.f;                       // cm, the map's water this belongs to
      float         calm = 0.f;                       // cm, of the level over it, without waves
      float         wave = 0.f;                       // cm, of the water over the calm level
      Tempest::Vec3 speed;                            // m/s
      bool          flows = false;                    // the speed is the solver's; else only the map knows the current
      // Whether a level of the map is this water and not another one over or below it.
      bool covers(float levelCm) const { return levelCm>rest-SheetCm && levelCm<rest+SheetCm; }
      };

    // How the rivers run where no solver tells, set while the world loads.
    void setRivers(std::shared_ptr<const RiverStateLoad> state);
    // Asks for the water around the point from the next frames on. Any thread.
    void ask(float x, float z) const;
    std::optional<Sample> at(float x, float z) const;
    // Changes when at() may.
    uint32_t revision(float x, float z) const;

    // How hard a swimmer holds on to the water around, 1/s. What floats goes with the water and leaves its current alone.
    static constexpr float SwimDrag = 6.f;
    // Displaced water at levelCm. Volumes in m3; a body as wide as radiusCm across.
    static Body body(const Tempest::Vec3& centerCm, float levelCm, float radiusCm, float volume, const Tempest::Vec3& speedMs, float drag = 0.f);
    // The volume the water holds for a body, 0 at first. A body hears of its own wave some frames late, so its bobbing
    // would feed itself for ever: the water follows only a fall or a surfacing.
    static float held(float before, float volume);

    // A heavy fall into the water: sleeping things nearby feel its waves.
    void splash(const Tempest::Vec3& posCm);
    bool stirred(const Tempest::Vec3& posCm) const;

    // Once a frame, while nobody reads: takes what the GPU has answered since, moves the levels on and gathers the blocks
    // to ask for, the nearest to the camera first.
    void advance(const Tempest::Vec3& cameraCm, uint64_t tickCount, std::vector<Body>&& bodies);
    // The renderer's side, never at the same time as advance().
    std::span<const Block> wanted()   const { return asked; }
    std::span<const Body>  displaced() const { return bodies; }
    // Leaves the emptied vectors of the last answer for the next one.
    void answer(std::vector<Block>& blocks, std::vector<Cells>& cells);

    size_t blocksHeld() const { return blocks.size(); }

  private:
    static constexpr float    CalmSec     = 1.f;
    static constexpr float    Ripple      = 0.5f;     // cm, of a wave that moves nobody, so that things fall asleep
    static constexpr float    Creep       = 0.05f;    // m/s, of a current that carries nobody, twice as much carries fully
    static constexpr float    Settled     = 0.002f;   // cm left to go
    static constexpr uint32_t ForgetAfter = 60;       // frames without anyone asking
    static constexpr uint64_t LostAfterMs = 150;      // of game time without an answer

    struct Held {
      Block                        at;
      uint32_t                     askedOn = 0;
      uint64_t                     answeredAt = 0;
      bool                         lost = false;    // the target is the map
      bool                         settled = false; // the levels are where they go
      Cells                        target = {}, calmly = {}; // calmly: without the solver, as RiverState has it
      bool                         river = false;   // which knows this block
      std::array<float, BlockSize> offset = {}, calm = {};
      };
    struct Splash {
      Tempest::Vec3 pos;
      uint64_t      time = 0;
      };

    static size_t slotOf(Block b) { return size_t(b.z & (Slots-1))*size_t(Slots) + size_t(b.x & (Slots-1)); }
    static Block  blockOf(float x, float z);
    const Held*   find(Block b) const;
    void          drop(size_t i);
    void          takeRivers(Held& h) const;

    std::shared_ptr<const RiverStateLoad>   rivers;
    const RiverState*                       running = nullptr; // of rivers, once it is there
    std::vector<std::unique_ptr<Held>>      blocks;
    std::array<int32_t, size_t(Slots)*size_t(Slots)> slots = [] { std::array<int32_t, size_t(Slots)*size_t(Slots)> s; s.fill(-1); return s; }();
    // Who asked since the last advance(): the block's coordinates, with a bit set.
    mutable std::array<std::atomic<uint64_t>, size_t(Slots)*size_t(Slots)> requests = {};
    std::vector<Block>  asked, missing;
    std::vector<Body>   bodies;
    std::vector<Block>  answeredBlocks;
    std::vector<Cells>  answeredCells;
    std::vector<Splash> splashes;
    uint64_t            now   = 0;
    uint32_t            frame = 0;
  };
