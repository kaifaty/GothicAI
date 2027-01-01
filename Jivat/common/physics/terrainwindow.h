#pragma once

#include "worldcollisionpages.h"

#include <functional>
#include <memory>
#include <span>
#include <string>

class TerrainQueries;
class PhysicVbo;

struct TerrainDemand {
  ChunkId requiredLo, requiredHi;
  ChunkId lo, hi; // includes prefetch
  // In placement cells. A request by chunk alone covers the full chunk.
  ChunkId objectsLo{INT32_MIN,INT32_MIN}, objectsHi{INT32_MAX,INT32_MAX};
  // Number of outer placement cells that walking can prefetch.
  int32_t objectReserve=0;
  ChunkId requiredObjectsLo() const { return {objectsLo.x+objectReserve,objectsLo.z+objectReserve}; }
  ChunkId requiredObjectsHi() const { return {objectsHi.x-objectReserve,objectsHi.z-objectReserve}; }
  bool samePages(const TerrainDemand& other) const { return lo==other.lo && hi==other.hi; }
  };

// Single writer between solver steps. Readers only see the last committed surface.
class TerrainWindow final {
  public:
    struct Limits {
      size_t blocks;
      uint64_t pageBytes;
      };
    struct Stats {
      size_t active=0, triangles=0, reserved=0;
      size_t waterTriangles=0;
      uint64_t pageBytes=0, reservedBytes=0, peakBytes=0;
      uint64_t reads=0, installs=0, evictions=0, cancelled=0, discarded=0;
      uint64_t prefetchReads=0, prefetchHits=0;
      size_t prefetched=0;
      uint64_t bytesRead=0, decodedBytes=0, surfaceBytes=0, peakSurfaceBytes=0;
      size_t   stalls=0, pendingMax=0;
      bool prepared=false;
      };
    enum class State { Loading, Ready, Failed };
    using Read = std::function<CollisionPages::Region(const CollisionPages&,uint32_t)>;

    TerrainWindow(TerrainQueries& owner,std::shared_ptr<const CollisionPages> pages,Limits limits,Read read,
                  const PhysicVbo* originalCloth);
    ~TerrainWindow();
    // Replace the ordered read-only forecast. An empty span drops all predictions.
    void prefetch(std::span<const TerrainDemand> forecasts);
    // Start the same read without replacing the active surface during a cast.
    void prepare(std::span<const TerrainDemand> demands);
    void prepare(const TerrainDemand& demand) { return prepare({&demand,1}); }
    void cancelPreparation();
    State update(std::span<const TerrainDemand> demands);
    State update(const TerrainDemand& demand) { return update({&demand,1}); }
    // Initial placement and explicit benchmark jumps, never a walking step.
    void prime(const TerrainDemand& demand);
    bool tryPrime(std::span<const TerrainDemand> demands);
    bool tryPrime(const TerrainDemand& demand) { return tryPrime({&demand,1}); }
    // Loading defers the step. On failure the caller may retreat on published terrain.
    State walk(std::span<const TerrainDemand> demands);
    State walk(const TerrainDemand& demand) { return walk({&demand,1}); }
    bool canAdvance(const TerrainDemand& demand) { return walk(demand)==State::Ready; }
    uint64_t installs() const; // Published on the game thread only.
    bool covers(ChunkId lo,ChunkId hi) const;
    bool coversObjects(ChunkId lo,ChunkId hi) const;
    bool coversStep(const TerrainDemand& target) const {
      return covers(target.requiredLo,target.requiredHi) &&
             coversObjects(target.requiredObjectsLo(),target.requiredObjectsHi());
      }
    uint32_t sourceTriangle(uint32_t local,bool water) const;
    void reset();
    // Terminal barrier on the owner thread. Keep published terrain for teardown.
    void stop();
    Stats stats() const;
    std::string error() const;

  private:
    State update(std::span<const TerrainDemand> demands,bool walking);
    struct Impl;
    std::unique_ptr<Impl> impl;
  };
