#pragma once

#include "worldview.h"

#include "componentqueue.h"
#include "graphics/landscapefartiles.h"
#include "graphics/landscapeseamfield.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/streamedvisual.h"
#include "loadprobe.h"
#include "world/chunkresidency.h"
#include "worldchunkcookedsource.h"

#include <atomic>
#include <compare>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

struct WorldView::VisualStreaming : std::enable_shared_from_this<VisualStreaming> {
  using Queue = WorldEntities::ComponentQueue;
  Queue* runtime = nullptr;
  LoadProbe::Publication publication;
  struct Chunk {
    Queue::Ticket ticket = 0;
    // A component cell queues immutable keys. Resolve the current instance
    // only when the camera actually publishes or releases it.
    std::vector<std::string_view> components;
    std::vector<StreamedVisual*> visuals;
    size_t size() const { return components.size() + visuals.size(); }
    ChunkResidency::State state = ChunkResidency::State::Outside;
    size_t cursor = 0;
    size_t unpublished = 0, missing = 0;
    bool queued = false, keepModels = false, predicted = false;
    };
  struct Key {
    int32_t first, second;
    bool component = false;
    auto operator<=>(const Key&) const = default;
    };
  static Key key(ChunkId id, const StreamedVisual& visual) {
    return {id.x, id.z, !visual.entityKey.empty()};
    }
  ChunkResidency& residency;
  VisualObjects& visuals;
  std::map<Key, Chunk> chunks;
  std::unordered_map<std::string_view, StreamedVisual*> entities;
  StreamedVisual& resolve(const Chunk& chunk, size_t i) const {
    return chunk.components.empty() ? *chunk.visuals[i] : *entities.at(chunk.components[i]);
    }
  std::vector<std::string_view> forecast;
  uint64_t subscription = 0, cameraSubscription = 0;
  bool started = false;
  bool preparingArrival = false;
  ChunkResidency::Clock::time_point firstUpdateTime, previousUpdate;

  VisualStreaming(ChunkResidency& residency, VisualObjects& visuals, Queue& queue);
  ~VisualStreaming();

  ChunkResidency::State desired(Key id, ChunkResidency::State previous) const;
  void watchCamera();
  bool keepModels(Key id, ChunkResidency::State next) const;
  bool publish(Chunk& chunk, StreamedVisual& visual, bool required = true);
  void release(Chunk& chunk, StreamedVisual& visual, bool keepModel = false);
  bool publishCell(Chunk& chunk, Queue::Time deadline);
  bool advanceCell(Chunk& chunk, Queue::Time deadline);
  void submit(Key id, Chunk& chunk);
  void queue(Key id, Chunk& chunk);
  void transition(Key id, Chunk& chunk, ChunkResidency::State next);
  void prepare();
  void finish();
  size_t waiting() const;
  bool ready() const;
  std::string waitState() const;
  };

struct WorldView::LandscapeStreaming {
  static constexpr size_t MaxReadyPacks = 8;
  struct PackedChunk {
    std::unique_ptr<PackedMesh>  mesh;
    LandscapeSeamField::RawChunk seams;
    };
  struct Job {
    size_t   index            = 0;
    uint64_t generation       = 0;
    bool     nearPriority     = false;
    bool     retryCurrentFile = false;
    bool     isFarTile        = false;
    // A Far cell of a live far tile in Detail mode: its tile waits for it, so it is packed with Near
    // priority, but a failure does not mark it nearFailed.
    bool     swapPriority     = false;
    };
  struct Chunk {
    std::unique_ptr<Landscape>   gpu;
    std::unique_ptr<PackedChunk> ready;
    size_t meshlets = 0, legacyMeshlets = 0;
    std::exception_ptr error;
    bool failed = false;
    bool nearFailed = false;
    bool failureReported = false;
    bool queued = false;
    bool queuedRelease = false;
    bool hiddenForSwap = false;
    uint64_t generation = 0;
    };
  WorldView& view;
  const Tempest::Vec3 shift;
  const bool translated;
  bool workQueued=false;
  ChunkResidency& residency;
  std::shared_ptr<const ChunkMeshSource> source;
  std::vector<std::vector<uint32_t>> triangles;
  std::vector<uint32_t> materials;
  LandscapePages pages;
  std::vector<Chunk> chunks;
  std::unique_ptr<LandscapeFarTiles> farTiles;
  std::mutex mutex;
  std::condition_variable wake;
  std::vector<Job> jobs;
  std::vector<size_t> syncNearBatch;
  std::deque<size_t> pendingReleases;
  std::deque<size_t> pendingTileReleases;
  size_t readyCount = 0;
  size_t activePackers = 0;
  size_t releasedSourceBytes = 0;
  bool stopping = false;
  bool firstUpdate = true, preparingArrival = false;
  bool wasPending = true;
  double preloadMs = 0;
  double initialPackMs = 0;
  double initialReadMs = 0; // the Near cells' reads within initialPackMs
  double initialUploadMs = 0;
  uint64_t subscription = 0;
  uint64_t viewSubscription = 0;
  std::atomic<int32_t> focusHeroX{0}, focusHeroZ{0}, focusCamX{0}, focusCamZ{0};
  std::vector<std::thread> workers;
  uint64_t publishedBefore = 0;

  LandscapeStreaming(WorldView& view, asset::WorldMesh&& mesh, ChunkResidency& residency, double preloadMs, Tempest::Vec3 shift={});
  ~LandscapeStreaming();

  void updateFocusCells();
  uint32_t cellDistAtomic(ChunkId id) const;
  bool cellManagedByFarTile(size_t i) const;
  bool cellWantedAsDetail(size_t i) const;
  // A Far cell its live far tile is waiting for before it can give way (see farTileSwapReady).
  bool swapCritical(size_t i) const;
  void releaseTile(size_t ti, bool immediateSeamCommit);
  std::unique_ptr<LandscapeFarTiles::PackedTile> takeReadyTile(LandscapeFarTiles::Tile& tile);
  void enqueueCellJobLocked(size_t i, bool nearPriority, bool retry, bool swapPriority = false);
  void enqueueTileJobLocked(size_t ti);
  void revealTileCells(size_t ti);
  void tryCompleteDetailSwap(size_t ti);
  void reconcileFarTiles();
  void releaseChunk(size_t i, bool immediateSeamCommit);
  void flushSyncNearBatch();
  bool hasNearJobLocked() const;
  Job popBestJobLocked();
  void run();
  // Called with mutex held. Waking workers keeps up to MaxReadyPacks ready off-thread.
  std::unique_ptr<PackedChunk> takeReady(Chunk& chunk);
  size_t countPendingLocked() const;
  std::string waitState();
  bool ready();
  void reportTileFailure(size_t ti, std::exception_ptr error);
  void reportFailure(size_t i, std::exception_ptr error);
  std::unique_ptr<PackedChunk> pack(size_t i, bool currentFile = false, double* readMs = nullptr) const;
  void publish(size_t i, const PackedChunk& packed, bool immediateSeamCommit);
  void publishTile(size_t ti, const LandscapeFarTiles::PackedTile& packed);
  void prepare(ChunkResidency& budget);
  void finish();
  };

// Two local grids share one camera, publication budget and GPU scene. Keep
// the secondary table alive until its last worker and subscription have gone.
struct WorldView::Neighbour {
  ChunkTable table;
  ChunkResidency cells;
  LandscapeStreaming stream;
  ChunkResidency& primary;
  uint64_t subscription;

  Neighbour(WorldView& view,asset::WorldMesh&& mesh,ChunkTable&& chunks,Tempest::Vec3 shift);
  ~Neighbour();
  };
