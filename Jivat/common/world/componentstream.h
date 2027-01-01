#pragma once

#include "asset/staticmesh.h"
#include "componentqueue.h"
#include "entitysimulation.h"

#include <array>
#include <chrono>
#include <functional>
#include <span>

class ProtoMesh;
class PackedMesh;
class ChunkResidency;
class TerrainWindow;
struct TerrainDemand;

namespace WorldEntities {

// One stream per simulation. All calls and owner callbacks run at the owner's
// frame boundary. The simulation outlives the stream. Only the immutable
// catalogue and the read token cross threads.
class ComponentStream final : public ComponentQueue {
  public:
    enum class Status { Missing, Pending, Resident, Failed };

    struct Demand {
      Reason reason;
      uint64_t consumer=0;
      int priority=0;
      Time deadline=Time::max();
      };
    struct Limits {
      size_t consumers;
      uint64_t bytes, requiredReserve;
      };
    struct Frame {
      uint64_t readBytes, publishBytes;
      Time until;
      bool completeNear=false;
      };
    struct Resource {
      EntityId entity;
      Kind kind;
      uint64_t generation;
      // Retain a copy through device completion. The block stays charged until
      // the last such reference is dropped, including after a world switch.
      std::shared_ptr<const Component> data;
      };
    struct Owner {
      // Throw on failure without retaining a partial representation.
      std::function<void(const Resource&,const Instance&)> publish;
      // Write back before releasing the representation. Null means the entity
      // or its world no longer exists. Never throw or call back into the stream.
      std::function<void(const Resource&,Simulation*)> release;
      };
    struct Metrics {
      uint64_t reads=0, published=0, released=0, cancelled=0, discarded=0, failed=0, missed=0;
      Clock::duration queueTime{}, readTime{}, publishTime{}, releaseTime{}, latency{};
      };
    struct Stats {
      std::array<Metrics,std::variant_size_v<Component>> kinds{};
      size_t consumers=0, pending=0, peakConsumers=0;
      uint64_t bytes=0, peakBytes=0, deferred=0, stalls=0;
      uint64_t meshBytes=0, meshReused=0, meshDiscarded=0, packsReused=0;
      uint64_t retainedGeometryBytes=0;
      uint64_t modelsPrepared=0, modelsReleased=0, modelsCancelled=0;
      uint64_t predicted=0, predictionHits=0, predictionDrops=0;
      uint64_t ioRequests=0, ioBlocks=0, ioReads=0, ioBytes=0, ioExtraBytes=0;
      uint64_t bufferBytes=0, bufferPeak=0, bufferReuses=0, poolBytes=0, poolPeak=0, openHandles=0;
      bool reading=false;
      };
    using Read=std::function<std::vector<Entry>(const Catalogue&,const Block&,const std::atomic_bool&)>;

    ComponentStream(Simulation& game, Limits limits, Owner owner, Read read={});
    ~ComponentStream();
    ComponentStream(const ComponentStream&)=delete;
    ComponentStream& operator=(const ComponentStream&)=delete;

    // Repeating a reason for the same consumer updates its priority and deadline.
    Ticket request(EntityId id, Kind kind, Demand demand);
    Ticket schedule(Kind kind,Reason reason,int priority,Work work) override;
    void commitCollision(std::function<void()> commit) override;
    void cancel(Ticket ticket) override;
    // A one-way handoff from collision registration to the first visual.
    // Catalogue reads may reclaim this space before publication.
    struct PreparedMesh {
      asset::StaticMeshSource source;
      std::unique_ptr<PackedMesh> packed;
      };
    void retainMesh(std::string_view name,asset::StaticMeshSource&& source,std::unique_ptr<PackedMesh> packed={});
    std::unique_ptr<PreparedMesh> takeMesh(std::string_view name);
    // A null result keeps the cell queued. Required publication waits for
    // CPU preparation, but only the owner can publish or retire a GPU mesh.
    void predictModels(std::span<const std::string_view> names);
    const ProtoMesh* acquireModel(std::string_view name,bool required);
    // Reserve unique vertex/index buffers while a placement is hidden.
    bool retainModel(std::string_view name);
    void resumeModel(std::string_view name);
    std::shared_ptr<ProtoMesh> releaseModel(std::string_view name);
    void adoptOwnerThread();
    Status status(Ticket ticket) const;
    std::string error(Ticket ticket) const;
    void pump(Frame budget);
    Stats stats() const;

    struct SoundLocation {
      EntityId id;
      asset::Vec3 position;
      float radius;
      uint32_t order;
      };
    // One listener index. A new world returns a complete set, then only
    // moved, created or removed sources (negative radius means removed).
    bool soundChanges(std::vector<SoundLocation>& changes);

    // Called for affected cells or moving instances. Other systems drive their
    // own demand independently of camera residency.
    void updateView(Ticket& ticket, EntityId id, Kind kind, const ChunkResidency& view);
    // Independent predictions share the read until the last cancellation or promotion.
    Ticket prefetch(EntityId id, Kind kind, double distanceCm, double approachCmPerSec, uint64_t consumer=0);
    // Keep ownership of the old support until all required coverage is ready.
    bool advance(Ticket& held, Ticket next);
    bool advance(Ticket& held, Ticket next, TerrainWindow& terrain, const TerrainDemand& demand);

    static uint64_t reservation(const Block& block);
  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
  };

}
