#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "worldchunksruntime.h"
#include "graphics/texturelookahead.h"

struct ChunkResidencyContractAccess;

// Desired presentation residency. World logic remains loaded independently.
class ChunkResidency {
  public:
    enum class State : uint8_t { Outside, Far, Near };

    struct Stats {
      size_t   near = 0;
      size_t   far = 0;
      size_t   outside = 0;
      size_t   transitionsLastSecond = 0;
      uint64_t transitionsNear = 0;
      uint64_t transitionsFar = 0;
      uint64_t totalTransitions = 0;
      uint64_t peakNear = 0;
      double   updateMs = 0;
      double   workMs = 0;
      std::vector<double> publicationTimesMs;
      std::vector<double> farPublicationTimesMs;
      uint64_t published = 0;
      uint64_t released = 0;
      size_t   pending = 0;
      size_t   landscapePageUsedBytes = 0;
      size_t   landscapePageFreeBytes = 0;
      size_t   landscapePageRetiredBytes = 0;
      size_t   landscapePageCount = 0;
      size_t   vobNear = 0, vobFar = 0, vobOutside = 0;
      uint64_t vobCreated = 0, vobReleased = 0, vobDrawInstances = 0;
      size_t   vobPending = 0, vobNearMissing = 0;
      double   vobPublicationMs = 0, vobCreateMs = 0;
      double   vobNearMissingSeconds = 0, vobReadyMs = -1;
      std::string vobProbeFields() const;
      };

    using Clock = std::chrono::steady_clock;
    using Listener = std::function<void(ChunkId,State,State)>;
    using FocusListener = std::function<void()>;
    // A job performs a cooperative slice before deadline and returns true
    // when complete. Consumers must yield by the deadline (no blocking I/O).
    using Work = std::function<bool(Clock::time_point deadline)>;

    // Constants will be tuned with the flythrough measurements. Distances
    // are centimetres; Chebyshev radii are in 64 m cells.
    static constexpr int32_t NearRadius = 2;
    static constexpr int32_t NearExitRadius = 3;
    static constexpr float FarExitMargin = float(ChunkId::Size);
    static constexpr auto WorkBudget = std::chrono::milliseconds(2);
    // A larger move of the hero or the camera in one update is a jump (a teleport): metres
    static constexpr double JumpDistance = 50;

    explicit ChunkResidency(const ChunkTable& table);
    static std::unique_ptr<ChunkResidency> create(const ChunkTable& table);
    // false with JIVAT_STREAMING=0: create gives no residency.
    static bool enabled();

    void update(const Tempest::Vec3& hero, const Tempest::Vec3& camera, float zFar);
    // The same at `now` (tests).
    void update(const Tempest::Vec3& hero, const Tempest::Vec3& camera, float zFar, Clock::time_point now);
    State desired(size_t index) const { return states.at(index); }
    State desired(ChunkId id) const;
    State desired(ChunkId id, State previous) const;
    State cameraDesired(ChunkId id, State previous) const;
    // Camera window projected along movement, or around the cast destination.
    // No residency changes or exit margins for speculative demand.
    void predictArrival(const std::optional<Tempest::Vec3>& position) {
      if(position) arrival=ChunkId::fromPosition(position->x,position->z);
      else arrival.reset();
      }
    bool predicts(ChunkId id, bool casting) const;
    // Returns size_t(-1) for cells without a landscape entry.
    size_t indexOf(ChunkId id) const;
    uint32_t textureDistance(ChunkId id) const;
    bool actualLoaded(size_t index) const { return index<chunks.entries.size(); }
    const ChunkTable& table() const { return chunks; }
    const Stats& stats() const { return counters; }
    bool idle() const { return work.empty(); }

    // The hero's and camera's positions of the last update (centimetres) and the odometer: how far, in metres, the
    // nearer of them may have come to anything since the first update (the larger of their two moves, summed). An
    // owner's demand by distance holds until the odometer passes the margin it was evaluated with. With the look-ahead
    // each move adds how far its path's end moved too, so the closest point of a path is covered as the points are.
    bool viewKnown() const { return focused; }
    const Tempest::Vec3& viewHero() const { return heroPosition; }
    const Tempest::Vec3& viewCamera() const { return cameraPosition; }
    float viewDistance() const { return farDistance; }
    double viewOdometer() const { return odometer; }
    // The larger of the hero's and the camera's moves in the last update, metres; a jump past JumpDistance
    double viewMove() const { return lastMove; }
    bool   viewJumped() const { return lastMove>JumpDistance; }
    // Step 4 (texturelookahead.h): the horizon in seconds the next updates look ahead by (0: off), and where the hero
    // and the camera will be within it, as offsets in centimetres - their velocities over the last
    // TextureLookAhead::Window times the horizon; a jump resets the velocities.
    void   setLookAhead(double seconds) { lookAhead = seconds>0 ? seconds : 0; }
    const Tempest::Vec3& viewHeroAhead() const { return heroAhead; }
    const Tempest::Vec3& viewCameraAhead() const { return cameraAhead; }

    uint64_t subscribe(Listener listener);
    uint64_t subscribeFocus(FocusListener listener);
    // Called at every update, after the chunk and focus listeners.
    uint64_t subscribeView(FocusListener listener);
    void unsubscribe(uint64_t subscription);
    void enqueue(Work work);
    void recordPublication(double ms, bool far);
    void recordRelease() { ++counters.released; }
    void setPending(size_t count) { counters.pending=count; }
    Stats& vobStats() { return counters; }
    void setLandscapePages(size_t used, size_t free, size_t retired, size_t count) {
      counters.landscapePageUsedBytes=used;
      counters.landscapePageFreeBytes=free;
      counters.landscapePageRetiredBytes=retired;
      counters.landscapePageCount=count;
      }

  private:
    friend struct ChunkResidencyContractAccess;

    struct IndexSlot final {
      uint64_t key   = 0;
      size_t   value = size_t(-1);
      };
    static_assert(sizeof(IndexSlot) == 16, "IndexSlot must stay 16 bytes");

    struct ChunkGeom final {
      int32_t x    = 0;
      int32_t z    = 0;
      float   minX = 0.f;
      float   minY = 0.f;
      float   minZ = 0.f;
      float   maxX = 0.f;
      float   maxY = 0.f;
      float   maxZ = 0.f;
      };
    static_assert(sizeof(ChunkGeom) == 32, "ChunkGeom must stay 32 bytes");

    // Zero-alloc steady-state listener registry preserving ascending ID order,
    // snapshot-at-dispatch semantics, re-entrancy, and exception safety.
    template <class Fn>
    struct ListenerList final {
      struct Entry final {
        uint64_t            id     = 0;
        std::unique_ptr<Fn> fn;
        bool                active = true;
        };

      std::vector<Entry> entries;
      uint32_t           dispatchDepth = 0;
      bool               needsCompact  = false;
      size_t             activeCount   = 0;

      void add(uint64_t id, Fn fn) {
        entries.push_back(Entry{id, std::make_unique<Fn>(std::move(fn)), true});
        ++activeCount;
        }

      bool remove(uint64_t id) {
        auto it = std::lower_bound(entries.begin(), entries.end(), id,
                                   [](const Entry& e, uint64_t target) { return e.id < target; });
        if(it == entries.end() || it->id != id || !it->active)
          return false;
        it->active = false;
        --activeCount;
        if(dispatchDepth == 0) {
          entries.erase(it);
          } else {
          needsCompact = true;
          }
        return true;
        }

      bool empty() const noexcept { return activeCount == 0; }

      void compactIfNeeded() noexcept {
        if(dispatchDepth == 0 && needsCompact) {
          entries.erase(std::remove_if(entries.begin(), entries.end(),
                                       [](const Entry& e) { return !e.active; }),
                        entries.end());
          needsCompact = false;
          }
        }

      struct DispatchScope final {
        ListenerList& list;
        size_t        snapshotCount = 0;

        explicit DispatchScope(ListenerList& l) noexcept
          : list(l), snapshotCount(l.entries.size()) {
          ++list.dispatchDepth;
          }

        ~DispatchScope() noexcept {
          --list.dispatchDepth;
          list.compactIfNeeded();
          }

        DispatchScope(const DispatchScope&)            = delete;
        DispatchScope& operator=(const DispatchScope&) = delete;
        };
      };

    // Power-of-2 ring buffer eliminating std::deque block churn in steady-state sliding windows.
    template <class T>
    class RingBuffer final {
      public:
        explicit RingBuffer(size_t initialCap = 0) {
          if(initialCap > 0u)
            reservePowerOfTwo(initialCap);
          }

        bool empty() const noexcept { return count == 0u; }
        size_t size() const noexcept { return count; }
        const T& front() const noexcept { return buf[head]; }
        const T& back() const noexcept { return buf[(head + count - 1u) & mask()]; }
        const T& operator[](size_t i) const noexcept { return buf[(head + i) & mask()]; }

        void clear() noexcept {
          head  = 0u;
          count = 0u;
          }

        template <class... Args>
        void emplaceBack(Args&&... args) {
          if(count == buf.size())
            grow();
          buf[(head + count) & mask()] = T(std::forward<Args>(args)...);
          ++count;
          }

        void popFront() noexcept {
          head = (head + 1u) & mask();
          --count;
          }

      private:
        size_t mask() const noexcept { return buf.size() - 1u; }

        void reservePowerOfTwo(size_t minCap) {
          size_t cap = 16u;
          while(cap < minCap)
            cap <<= 1u;
          buf.resize(cap);
          }

        void grow() {
          const size_t oldCap = buf.size();
          const size_t newCap = oldCap == 0u ? 64u : oldCap * 2u;
          std::vector<T> next(newCap);
          if(count > 0u) {
            const size_t m = oldCap - 1u;
            for(size_t i = 0; i < count; ++i)
              next[i] = std::move(buf[(head + i) & m]);
            }
          buf.swap(next);
          head = 0u;
          }

        std::vector<T> buf;
        size_t         head  = 0u;
        size_t         count = 0u;
      };

    class VelocityWindow final {
      public:
        VelocityWindow() : history(64u) {}

        void add(const Tempest::Vec3& position, double seconds) {
          if(!history.empty() && seconds < history.back().first)
            history.clear();
          history.emplaceBack(seconds, position);
          while(history.size() > 2u && seconds - history[1].first >= TextureLookAhead::Window)
            history.popFront();
          }

        void reset() noexcept { history.clear(); }

        Tempest::Vec3 velocity() const noexcept {
          if(history.size() < 2u)
            return {};
          const auto& [t0, p0] = history.front();
          const auto& [t1, p1] = history.back();
          const double span = t1 - t0;
          if(!(span >= 0.001))
            return {};
          return Tempest::Vec3(float((double(p1.x) - p0.x) / span),
                               float((double(p1.y) - p0.y) / span),
                               float((double(p1.z) - p0.z) / span));
          }

      private:
        RingBuffer<std::pair<double, Tempest::Vec3>> history;
      };

    bool inFarRange(ChunkId id, size_t index, const Tempest::Vec3& eye, float far) const;
    State cameraDesiredAt(ChunkId id, State previous, size_t index) const;

    const ChunkTable& chunks;
    std::vector<IndexSlot> indexSlots;
    std::vector<ChunkGeom> geoms;
    std::vector<uint8_t>   hasGeometry;
    bool                   hasNanGeom = false;
    std::vector<State> states;
    Stats counters;
    uint64_t nextSubscription = 0;
    ListenerList<Listener>      listeners;
    ListenerList<FocusListener> focusListeners;
    ListenerList<FocusListener> viewListeners;
    ChunkId heroCell{}, cameraCell{};
    bool focused = false;
    Tempest::Vec3 heroPosition;
    Tempest::Vec3 cameraPosition;
    double odometer = 0;
    double lastMove = 0;
    double lookAhead = 0;
    VelocityWindow heroVelocity, cameraVelocity;
    Tempest::Vec3 heroAhead, cameraAhead, predictedEye;
    std::optional<ChunkId> arrival;
    bool predicting=false;
    float farDistance = 0;
    // Cached 1-Lipschitz safety margin for O(1) chunk-scan fast path when hero/camera cells stay unchanged.
    Tempest::Vec3 safeCameraPos;
    float         safeZFar         = 0.f;
    double        safeFarMargin    = 0.0;
    bool          safeValid        = false;
    bool          lastScanComplete = false;
    uint32_t      chunkScanDepth   = 0;
    uint64_t      scanGeneration   = 0;
    std::deque<Work> work;
    RingBuffer<std::pair<Clock::time_point, size_t>> recentTransitions{256u};
  };
